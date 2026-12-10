#include "DebugDraw.h"
#include "MathUtility.h"

#include "LineRenderer.h"

#include <cmath>

namespace ArcanaEngine {

namespace {
	// スプラインを引くのに要る制御点の数の下限
	constexpr size_t kMinSplinePoints = 2;
	// 円・カプセルの分割数の下限
	constexpr int kMinSegments = 4;
	// 箱の頂点番号のうち Z の符号を決めるビット（1=X、2=Y、4=Z）
	constexpr int kCornerBitZ = 4;
	// 箱の頂点の数と辺の数
	constexpr int kBoxCornerCount = 8;
	constexpr int kBoxEdgeCount = 12;

}

namespace DebugDraw {

	void Line(const Vector3& start, const Vector3& end, const Vector4& color) {
		LineRenderer::GetInstance()->AddLine(start, end, color);
	}

	void Sphere(const Vector3& center, float radius, const Vector4& color, int segments) {
		if (segments < kMinSegments) {
			segments = kMinSegments;
		}
		auto* lr = LineRenderer::GetInstance();
		const float step = 2.0f * kPi / static_cast<float>(segments);

		// XY平面のリング
		for (int i = 0; i < segments; ++i) {
			float a0 = step * i;
			float a1 = step * (i + 1);
			Vector3 p0{ center.x + std::cos(a0) * radius, center.y + std::sin(a0) * radius, center.z };
			Vector3 p1{ center.x + std::cos(a1) * radius, center.y + std::sin(a1) * radius, center.z };
			lr->AddLine(p0, p1, color);
		}
		// XZ平面のリング
		for (int i = 0; i < segments; ++i) {
			float a0 = step * i;
			float a1 = step * (i + 1);
			Vector3 p0{ center.x + std::cos(a0) * radius, center.y, center.z + std::sin(a0) * radius };
			Vector3 p1{ center.x + std::cos(a1) * radius, center.y, center.z + std::sin(a1) * radius };
			lr->AddLine(p0, p1, color);
		}
		// YZ平面のリング
		for (int i = 0; i < segments; ++i) {
			float a0 = step * i;
			float a1 = step * (i + 1);
			Vector3 p0{ center.x, center.y + std::cos(a0) * radius, center.z + std::sin(a0) * radius };
			Vector3 p1{ center.x, center.y + std::cos(a1) * radius, center.z + std::sin(a1) * radius };
			lr->AddLine(p0, p1, color);
		}
	}

	void AABB(const Vector3& min, const Vector3& max, const Vector4& color) {
		// 8頂点
		Vector3 c[kBoxCornerCount] = {
			{min.x, min.y, min.z}, {max.x, min.y, min.z},
			{max.x, max.y, min.z}, {min.x, max.y, min.z},
			{min.x, min.y, max.z}, {max.x, min.y, max.z},
			{max.x, max.y, max.z}, {min.x, max.y, max.z},
		};
		auto* lr = LineRenderer::GetInstance();
		// 底面・上面・縦
		const int edges[kBoxEdgeCount][2] = {
			{0,1},{1,2},{2,3},{3,0}, // 底面
			{4,5},{5,6},{6,7},{7,4}, // 上面
			{0,4},{1,5},{2,6},{3,7}, // 縦
		};
		for (auto& e : edges) {
			lr->AddLine(c[e[0]], c[e[1]], color);
		}
	}

	void OBB(const Vector3& center, const Vector3 axes[3], const Vector3& halfSize, const Vector4& color) {
		Vector3 hx = Scale(axes[0], halfSize.x);
		Vector3 hy = Scale(axes[1], halfSize.y);
		Vector3 hz = Scale(axes[2], halfSize.z);

		// 8頂点を構築 (符号の組み合わせ ±hx ±hy ±hz)
		Vector3 c[kBoxCornerCount];
		for (int i = 0; i < kBoxCornerCount; ++i) {
			float sx = (i & 1) ? 1.0f : -1.0f;
			float sy = (i & 2) ? 1.0f : -1.0f;
			float sz = (i & kCornerBitZ) ? 1.0f : -1.0f;
			Vector3 p = center;
			p = Add(p, Scale(hx, sx));
			p = Add(p, Scale(hy, sy));
			p = Add(p, Scale(hz, sz));
			c[i] = p;
		}
		auto* lr = LineRenderer::GetInstance();
		// インデックスは bit パターン: 0=---, 1=+--, 2=-+-, 3=++-, 4=--+, 5=+-+, 6=-++, 7=+++
		const int edges[kBoxEdgeCount][2] = {
			{0,1},{2,3},{4,5},{6,7}, // X方向
			{0,2},{1,3},{4,6},{5,7}, // Y方向
			{0,4},{1,5},{2,6},{3,7}, // Z方向
		};
		for (auto& e : edges) {
			lr->AddLine(c[e[0]], c[e[1]], color);
		}
	}

	void Cross(const Vector3& pos, float size, const Vector4& color) {
		auto* lr = LineRenderer::GetInstance();
		lr->AddLine({ pos.x - size, pos.y, pos.z }, { pos.x + size, pos.y, pos.z }, color);
		lr->AddLine({ pos.x, pos.y - size, pos.z }, { pos.x, pos.y + size, pos.z }, color);
		lr->AddLine({ pos.x, pos.y, pos.z - size }, { pos.x, pos.y, pos.z + size }, color);
	}

	void Ray(const Vector3& origin, const Vector3& dir, float length, const Vector4& color) {
		Vector3 end = Add(origin, Scale(dir, length));
		LineRenderer::GetInstance()->AddLine(origin, end, color);
	}

	void Grid(const Vector3& center, float size, float step, const Vector4& color) {
		if (step <= 0.0f) {
			return;
		}
		auto* lr = LineRenderer::GetInstance();
		const float half = size * 0.5f;
		const int lines = static_cast<int>(size / step) + 1;
		for (int i = 0; i < lines; ++i) {
			float offset = -half + step * static_cast<float>(i);
			// X方向の線
			lr->AddLine(
				{ center.x - half, center.y, center.z + offset },
				{ center.x + half, center.y, center.z + offset },
				color);
			// Z方向の線
			lr->AddLine(
				{ center.x + offset, center.y, center.z - half },
				{ center.x + offset, center.y, center.z + half },
				color);
		}
	}

	void CatmullRomSpline(const std::vector<Vector3>& controlPoints,
		const Vector4& color, int samplesPerSegment) {
		const size_t n = controlPoints.size();
		if (n < kMinSplinePoints) {
			return;
		}
		if (samplesPerSegment < 1) {
			samplesPerSegment = 1;
		}

		// セグメントごとに 4 制御点を取り出してサンプリング。端は重複させる。
		auto At = [&](int idx) -> const Vector3& {
			if (idx < 0) {
				return controlPoints[0];
			}
			if (idx >= static_cast<int>(n)) {
				return controlPoints[n - 1];
			}
			return controlPoints[idx];
		};

		auto* lr = LineRenderer::GetInstance();
		for (size_t seg = 0; seg + 1 < n; ++seg) {
			const Vector3& p0 = At(static_cast<int>(seg) - 1);
			const Vector3& p1 = At(static_cast<int>(seg));
			const Vector3& p2 = At(static_cast<int>(seg) + 1);
			const Vector3& p3 = At(static_cast<int>(seg) + 2);

			Vector3 prev = p1;
			for (int i = 1; i <= samplesPerSegment; ++i) {
				float t = static_cast<float>(i) / static_cast<float>(samplesPerSegment);
				const Vector3 cur = CatmullRom(p0, p1, p2, p3, t);
				lr->AddLine(prev, cur, color);
				prev = cur;
			}
		}
	}

	void Capsule(const Vector3& center, const Vector3 axes[3],
		float height, float radius, const Vector4& color, int segments)
	{
		if (segments < kMinSegments) {
			segments = kMinSegments;
		}
		auto* lr = LineRenderer::GetInstance();
		const float step = 2.0f * kPi / static_cast<float>(segments);

		// 軸（X=右、Y=長手、Z=前）
		const Vector3& ax = axes[0];
		const Vector3& ay = axes[1];
		const Vector3& az = axes[2];

		const float halfH = 0.5f * height;
		const Vector3 top    = Add(center, Scale(ay, +halfH));  // 円柱上端の中心
		const Vector3 bottom = Add(center, Scale(ay, -halfH));  // 円柱下端の中心

		// 円柱端の2リング（XZ平面、軸 ay 周り）
		for (int side = 0; side < 2; ++side) {
			const Vector3& c = (side == 0) ? top : bottom;
			for (int i = 0; i < segments; ++i) {
				float a0 = step * i;
				float a1 = step * (i + 1);
				Vector3 p0 = Add(c, Add(Scale(ax, std::cos(a0) * radius), Scale(az, std::sin(a0) * radius)));
				Vector3 p1 = Add(c, Add(Scale(ax, std::cos(a1) * radius), Scale(az, std::sin(a1) * radius)));
				lr->AddLine(p0, p1, color);
			}
		}

		// 円柱の母線（4本：X+, X-, Z+, Z-）
		Vector3 axPlus  = Scale(ax,  radius);
		Vector3 axMinus = Scale(ax, -radius);
		Vector3 azPlus  = Scale(az,  radius);
		Vector3 azMinus = Scale(az, -radius);
		lr->AddLine(Add(top, axPlus),  Add(bottom, axPlus),  color);
		lr->AddLine(Add(top, axMinus), Add(bottom, axMinus), color);
		lr->AddLine(Add(top, azPlus),  Add(bottom, azPlus),  color);
		lr->AddLine(Add(top, azMinus), Add(bottom, azMinus), color);

		// 半球（上下）: XY/ZY それぞれの半円
		auto drawHalfCircle = [&](const Vector3& c, const Vector3& right, const Vector3& upDir) {
			// upDir は半球の「開いている側」と逆向き＝ドーム頂点側
			for (int i = 0; i < segments; ++i) {
				float a0 = kPi * static_cast<float>(i) / static_cast<float>(segments);
				float a1 = kPi * static_cast<float>(i + 1) / static_cast<float>(segments);
				Vector3 p0 = Add(c, Add(Scale(right, std::cos(a0) * radius), Scale(upDir, std::sin(a0) * radius)));
				Vector3 p1 = Add(c, Add(Scale(right, std::cos(a1) * radius), Scale(upDir, std::sin(a1) * radius)));
				lr->AddLine(p0, p1, color);
			}
		};
		// 上半球（ay 方向に膨らむ）
		drawHalfCircle(top, ax, ay);
		drawHalfCircle(top, az, ay);
		// 下半球（-ay 方向に膨らむ）
		drawHalfCircle(bottom, ax, Scale(ay, -1.0f));
		drawHalfCircle(bottom, az, Scale(ay, -1.0f));
	}

} // namespace DebugDraw

} // namespace ArcanaEngine
