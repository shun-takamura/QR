#include "SurfaceSnap.h"

#include "Object3DInstance.h"
#include "ModelInstance.h"
#include "MathUtility.h"
#include "Transform.h"
#include "Components/Gameplay.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <exception>
#include <future>
#include <limits>
#include <unordered_map>
#include <utility>

namespace {
	// 索引の格子の 1 マスの大きさ（ローカルの XZ）[m]。谷の岩・壁の三角形が 1〜4 マスに収まるくらい
	constexpr float kCellSize = 8.0f;
	// 格子のマスの数の上限（広い地形はマスを大きくしてこの数に収める。4M マス × 4 byte = 16MB）
	constexpr size_t kMaxCellCount = size_t{ 1 } << 22;
	// マスの数が上限を超えた時に 1 マスを広げる倍率
	constexpr float kCellSizeGrowth = 2.0f;
	// 三角形の頂点の数
	constexpr uint32_t kTriangleVertexCount = 3;
	// これより短いベクトルは長さ 0 とみなす
	constexpr float kNearZeroLength = 1e-6f;

	/// <summary>
	/// モデル 1 つ分の三角形の索引（ローカルの XZ の格子）。
	/// マスごとの三角形の番号を 1 本の配列に詰め、cellStart でマスの始まりを引く（unordered_map に 1 つずつ足すと Debug で 2 秒かかった）
	/// </summary>
	struct TriangleGrid {
		float cellSize = kCellSize;
		int originX = 0; // いちばん小さい X のマスの番号
		int originZ = 0; // いちばん小さい Z のマスの番号
		int countX = 0;  // X のマスの数
		int countZ = 0;  // Z のマスの数
		std::vector<uint32_t> cellStart; // マスの通し番号 → triangles の始まり（末尾に全体の数を足して countX*countZ+1 個）
		std::vector<uint32_t> triangles; // マスの順に並べた三角形の番号

		/// <summary>座標からマスの番号を求める</summary>
		/// <param name="v">ローカルの座標</param>
		/// <returns>マスの番号</returns>
		int CellIndex(float v) const { return static_cast<int>(std::floor(v / cellSize)); }
	};
	using GridPtr = std::shared_ptr<const TriangleGrid>;

	/// <summary>モデル 1 つ分の索引の置き場（裏で作っている途中なら grid は未完了）</summary>
	struct GridEntry {
		size_t vertexCount = 0; // 作り始めた時の頂点数（読み直されて別物になっていないかの目印）
		size_t indexCount = 0;  // 作り始めた時のインデックス数
		std::shared_future<GridPtr> grid;
	};
	std::unordered_map<const ModelInstance*, GridEntry> gGrids;
	// 裏で索引を作っているタスク（ClearCache で終わるのを待つ）
	std::vector<std::future<void>> gBuildTasks;

	Vector3 Sub(const Vector3& a, const Vector3& b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
	Vector3 Add(const Vector3& a, const Vector3& b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
	Vector3 Mul(const Vector3& a, float s) { return { a.x * s, a.y * s, a.z * s }; }
	float Dot3(const Vector3& a, const Vector3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
	Vector3 Cross3(const Vector3& a, const Vector3& b) {
		return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
	}

	/// <summary>向きを行列で回す（平行移動は入れない）</summary>
	/// <param name="v">向き</param>
	/// <param name="m">行列（行ベクトル規約）</param>
	/// <returns>回した向き</returns>
	Vector3 TransformDir(const Vector3& v, const Matrix4x4& m) {
		return {
			v.x * m.m[0][0] + v.y * m.m[1][0] + v.z * m.m[2][0],
			v.x * m.m[0][1] + v.y * m.m[1][1] + v.z * m.m[2][1],
			v.x * m.m[0][2] + v.y * m.m[1][2] + v.z * m.m[2][2] };
	}

	/// <summary>頂点の位置（ローカル）</summary>
	/// <param name="vd">頂点</param>
	/// <returns>位置</returns>
	Vector3 PositionOf(const VertexData& vd) { return { vd.position.x, vd.position.y, vd.position.z }; }

	/// <summary>
	/// モデルの索引を作る（数える → 足し合わせて始まりを決める → 詰める）。
	/// ModelData を読むだけでどの表にも触らないので、裏のスレッドから呼んでよい
	/// </summary>
	/// <param name="md">モデルのデータ（作り終わるまで書き換えないこと）</param>
	/// <returns>索引</returns>
	GridPtr BuildGrid(const ModelData& md) {
		auto g = std::make_shared<TriangleGrid>();
		const uint32_t triCount = static_cast<uint32_t>(md.indices.size() / kTriangleVertexCount);
		if (triCount == 0 || md.vertices.empty()) {
			return g;
		}
		float minX = (std::numeric_limits<float>::max)(), maxX = std::numeric_limits<float>::lowest();
		float minZ = minX, maxZ = maxX;
		for (const VertexData& v : md.vertices) {
			minX = (std::min)(minX, v.position.x);
			maxX = (std::max)(maxX, v.position.x);
			minZ = (std::min)(minZ, v.position.z);
			maxZ = (std::max)(maxZ, v.position.z);
		}
		// 広い地形はマスを広げて、マスの数を上限に収める
		for (;;) {
			g->originX = g->CellIndex(minX);
			g->originZ = g->CellIndex(minZ);
			g->countX = g->CellIndex(maxX) - g->originX + 1;
			g->countZ = g->CellIndex(maxZ) - g->originZ + 1;
			if (static_cast<size_t>(g->countX) * static_cast<size_t>(g->countZ) <= kMaxCellCount) {
				break;
			}
			g->cellSize *= kCellSizeGrowth;
		}
		const size_t cellCount = static_cast<size_t>(g->countX) * static_cast<size_t>(g->countZ);

		// 三角形がかかるマスの範囲（格子の中の番号）
		auto cellRange = [&](uint32_t t, int& x0, int& x1, int& z0, int& z1) {
			const Vector3 a = PositionOf(md.vertices[md.indices[t * kTriangleVertexCount + 0]]);
			const Vector3 b = PositionOf(md.vertices[md.indices[t * kTriangleVertexCount + 1]]);
			const Vector3 c = PositionOf(md.vertices[md.indices[t * kTriangleVertexCount + 2]]);
			x0 = g->CellIndex((std::min)({ a.x, b.x, c.x })) - g->originX;
			x1 = g->CellIndex((std::max)({ a.x, b.x, c.x })) - g->originX;
			z0 = g->CellIndex((std::min)({ a.z, b.z, c.z })) - g->originZ;
			z1 = g->CellIndex((std::max)({ a.z, b.z, c.z })) - g->originZ;
		};

		// 1 回目：マスごとの数を cellStart[マス + 1] に数える
		g->cellStart.assign(cellCount + 1, 0);
		for (uint32_t t = 0; t < triCount; ++t) {
			int x0, x1, z0, z1;
			cellRange(t, x0, x1, z0, z1);
			for (int cz = z0; cz <= z1; ++cz) {
				for (int cx = x0; cx <= x1; ++cx) {
					++g->cellStart[static_cast<size_t>(cz) * g->countX + cx + 1];
				}
			}
		}
		// 足し合わせてマスの始まりにする
		for (size_t i = 1; i <= cellCount; ++i) {
			g->cellStart[i] += g->cellStart[i - 1];
		}
		// 2 回目：マスの始まりから詰める
		g->triangles.resize(g->cellStart[cellCount]);
		std::vector<uint32_t> cursor(g->cellStart.begin(), g->cellStart.end() - 1);
		for (uint32_t t = 0; t < triCount; ++t) {
			int x0, x1, z0, z1;
			cellRange(t, x0, x1, z0, z1);
			for (int cz = z0; cz <= z1; ++cz) {
				for (int cx = x0; cx <= x1; ++cx) {
					g->triangles[cursor[static_cast<size_t>(cz) * g->countX + cx]++] = t;
				}
			}
		}
		return g;
	}

	/// <summary>索引の置き場が今のモデルのデータと合っているか（読み直されていないか）</summary>
	/// <param name="e">置き場</param>
	/// <param name="md">モデルのデータ</param>
	/// <returns>合っていれば true</returns>
	bool IsEntryValid(const GridEntry& e, const ModelData& md) {
		return e.grid.valid() && e.vertexCount == md.vertices.size() && e.indexCount == md.indices.size();
	}

	/// <summary>吸着の対象として索引を作れるモデルか</summary>
	/// <param name="model">モデル（null 可）</param>
	/// <returns>三角形を持っていれば true</returns>
	bool HasTriangles(const ModelInstance* model) {
		if (!model) {
			return false;
		}
		const ModelData& md = model->GetModelData();
		return md.indices.size() >= kTriangleVertexCount && !md.vertices.empty();
	}

	/// <summary>モデルの索引を返す（無ければその場で作る。裏で作っている途中なら終わるのを待つ）</summary>
	/// <param name="model">モデル</param>
	/// <returns>索引（作れなかったら null）</returns>
	GridPtr GridOf(const ModelInstance* model) {
		const ModelData& md = model->GetModelData();
		GridEntry& e = gGrids[model];
		if (!IsEntryValid(e, md)) {
			std::promise<GridPtr> built;
			built.set_value(BuildGrid(md));
			e.vertexCount = md.vertices.size();
			e.indexCount = md.indices.size();
			e.grid = built.get_future().share();
		}
		return e.grid.get();
	}

	/// <summary>三角形の上で点 p にいちばん近い点（Ericson「Real-Time Collision Detection」5.1.5）</summary>
	/// <param name="p">点</param>
	/// <param name="a">頂点 A</param>
	/// <param name="b">頂点 B</param>
	/// <param name="c">頂点 C</param>
	/// <returns>いちばん近い点</returns>
	Vector3 ClosestPointOnTriangle(const Vector3& p, const Vector3& a, const Vector3& b, const Vector3& c) {
		const Vector3 ab = Sub(b, a), ac = Sub(c, a), ap = Sub(p, a);
		const float d1 = Dot3(ab, ap), d2 = Dot3(ac, ap);
		if (d1 <= 0.0f && d2 <= 0.0f) {
			return a;
		}
		const Vector3 bp = Sub(p, b);
		const float d3 = Dot3(ab, bp), d4 = Dot3(ac, bp);
		if (d3 >= 0.0f && d4 <= d3) {
			return b;
		}
		const float vc = d1 * d4 - d3 * d2;
		if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) {
			return Add(a, Mul(ab, d1 / (d1 - d3)));
		}
		const Vector3 cp = Sub(p, c);
		const float d5 = Dot3(ab, cp), d6 = Dot3(ac, cp);
		if (d6 >= 0.0f && d5 <= d6) {
			return c;
		}
		const float vb = d5 * d2 - d1 * d6;
		if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) {
			return Add(a, Mul(ac, d2 / (d2 - d6)));
		}
		const float va = d3 * d6 - d5 * d4;
		if (va <= 0.0f && (d4 - d3) >= 0.0f && (d5 - d6) >= 0.0f) {
			return Add(b, Mul(Sub(c, b), (d4 - d3) / ((d4 - d3) + (d5 - d6))));
		}
		const float denom = 1.0f / (va + vb + vc);
		return Add(a, Add(Mul(ab, vb * denom), Mul(ac, vc * denom)));
	}

	/// <summary>吸着してよい物か（Terrain タグ、またはプレハブ由来でないタグなしの置物）</summary>
	/// <param name="obj">Object3D</param>
	/// <returns>吸着してよければ true</returns>
	bool IsSnapTarget(const Object3DInstance* obj) {
		const GameplayComponents& g = Gameplay::Of(obj);
		if (g.GetTag() == EntityTag::Terrain) {
			return true;
		}
		// 敵の部品・球もタグなしだが、プレハブから出した物なので外す
		return g.GetTag() == EntityTag::None && g.GetPrefabName().empty();
	}
}

namespace SurfaceSnap {

	bool FindNearest(const std::vector<std::unique_ptr<Object3DInstance>>& objects, const Vector3& pos, float maxDistance, Result& out) {
		bool found = false;
		float bestDist = maxDistance;
		for (const auto& obj : objects) {
			if (!obj || !IsSnapTarget(obj.get())) {
				continue;
			}
			const ModelInstance* model = obj->GetModelInstance();
			if (!HasTriangles(model)) {
				continue;
			}
			const ModelData& md = model->GetModelData();
			// 包む球で遠い物を先に外す
			Vector3 sphereCenter{};
			float sphereRadius = 0.0f;
			if (obj->GetWorldBoundingSphere(sphereCenter, sphereRadius)) {
				const Vector3 d = Sub(pos, sphereCenter);
				if (std::sqrt(Dot3(d, d)) - sphereRadius > bestDist) {
					continue;
				}
			}

			// ローカルで探す（Object3DInstance::Update と同じ合成：rootNode の localMatrix → ワールド）
			Transform tr{ obj->GetScale(), obj->GetRotate(), obj->GetTranslate() };
			const Matrix4x4 world = Multiply(md.rootNode.localMatrix, MakeAffineMatrix(tr));
			const Matrix4x4 inv = Inverse(world);
			const Vector3 localPos = TransformCoordinate(pos, inv);
			// ローカルで探す範囲（拡大されていても取りこぼさないよう、いちばん小さい軸の拡大で割る）
			const float sx = std::sqrt(world.m[0][0] * world.m[0][0] + world.m[0][1] * world.m[0][1] + world.m[0][2] * world.m[0][2]);
			const float sy = std::sqrt(world.m[1][0] * world.m[1][0] + world.m[1][1] * world.m[1][1] + world.m[1][2] * world.m[1][2]);
			const float sz = std::sqrt(world.m[2][0] * world.m[2][0] + world.m[2][1] * world.m[2][1] + world.m[2][2] * world.m[2][2]);
			const float minScale = (std::max)((std::min)({ sx, sy, sz }), kNearZeroLength);
			const float localRange = bestDist / minScale;

			const GridPtr gridPtr = GridOf(model);
			if (!gridPtr || gridPtr->countX <= 0 || gridPtr->countZ <= 0) {
				continue;
			}
			const TriangleGrid& grid = *gridPtr;
			// 探す範囲のマス（格子の外は三角形が無いので切り詰める）
			const int x0 = (std::max)(grid.CellIndex(localPos.x - localRange) - grid.originX, 0);
			const int x1 = (std::min)(grid.CellIndex(localPos.x + localRange) - grid.originX, grid.countX - 1);
			const int z0 = (std::max)(grid.CellIndex(localPos.z - localRange) - grid.originZ, 0);
			const int z1 = (std::min)(grid.CellIndex(localPos.z + localRange) - grid.originZ, grid.countZ - 1);
			for (int cz = z0; cz <= z1; ++cz) {
				for (int cx = x0; cx <= x1; ++cx) {
					const size_t cell = static_cast<size_t>(cz) * grid.countX + cx;
					for (uint32_t k = grid.cellStart[cell]; k < grid.cellStart[cell + 1]; ++k) {
						const uint32_t t = grid.triangles[k];
						const VertexData& va = md.vertices[md.indices[t * kTriangleVertexCount + 0]];
						const VertexData& vb = md.vertices[md.indices[t * kTriangleVertexCount + 1]];
						const VertexData& vc = md.vertices[md.indices[t * kTriangleVertexCount + 2]];
						// 三角形はワールドへ移してから比べる（拡大が軸ごとに違っても距離が正しい）
						const Vector3 a = TransformCoordinate(PositionOf(va), world);
						const Vector3 b = TransformCoordinate(PositionOf(vb), world);
						const Vector3 c = TransformCoordinate(PositionOf(vc), world);
						const Vector3 q = ClosestPointOnTriangle(pos, a, b, c);
						const Vector3 d = Sub(pos, q);
						const float dist = std::sqrt(Dot3(d, d));
						if (dist >= bestDist) {
							continue;
						}
						Vector3 n = Cross3(Sub(b, a), Sub(c, a));
						const float nl = std::sqrt(Dot3(n, n));
						if (nl < kNearZeroLength) {
							continue; // つぶれた三角形
						}
						n = Mul(n, 1.0f / nl);
						// 巻き方向に頼らず、頂点の法線（外向き）にそろえる
						const Vector3 vn = TransformDir(
							{ va.normal.x + vb.normal.x + vc.normal.x, va.normal.y + vb.normal.y + vc.normal.y, va.normal.z + vb.normal.z + vc.normal.z },
							world);
						if (Dot3(n, vn) < 0.0f) {
							n = Mul(n, -1.0f);
						}
						bestDist = dist;
						out.point = q;
						out.normal = n;
						out.distance = dist;
						found = true;
					}
				}
			}
		}
		return found;
	}

	void Prewarm(const std::vector<std::unique_ptr<Object3DInstance>>& objects) {
		// 作り終わったタスクを片付ける
		std::erase_if(gBuildTasks, [](std::future<void>& f) {
			return f.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
		});

		// 作る物を集めて、裏のスレッド 1 本で順に作る（物ごとにスレッドを立てない）
		using Job = std::pair<const ModelData*, std::shared_ptr<std::promise<GridPtr>>>;
		std::vector<Job> jobs;
		for (const auto& obj : objects) {
			if (!obj || !IsSnapTarget(obj.get())) {
				continue;
			}
			const ModelInstance* model = obj->GetModelInstance();
			if (!HasTriangles(model)) {
				continue;
			}
			const ModelData& md = model->GetModelData();
			GridEntry& e = gGrids[model];
			if (IsEntryValid(e, md)) {
				continue; // 作ってある・作っている途中（同じモデルを置いた別の物も含む）
			}
			auto promise = std::make_shared<std::promise<GridPtr>>();
			e.vertexCount = md.vertices.size();
			e.indexCount = md.indices.size();
			e.grid = promise->get_future().share();
			jobs.emplace_back(&md, std::move(promise));
		}
		if (jobs.empty()) {
			return;
		}
		gBuildTasks.push_back(std::async(std::launch::async, [jobs = std::move(jobs)]() {
			for (const Job& job : jobs) {
				try {
					job.second->set_value(BuildGrid(*job.first));
				} catch (...) {
					// 作れなかった物（メモリ不足など）は索引なし＝吸着しない扱いにする
					job.second->set_value(nullptr);
				}
			}
		}));
	}

	void ClearCache() {
		// 裏で作っている途中の物が ModelData を読み終えるまで待ってから捨てる
		for (std::future<void>& f : gBuildTasks) {
			if (f.valid()) {
				f.wait();
			}
		}
		gBuildTasks.clear();
		gGrids.clear();
	}

} // namespace SurfaceSnap
