#pragma once
#include "Vector3.h"
#include <memory>
#include <vector>

namespace ArcanaEngine {
class Object3DInstance;
} // namespace ArcanaEngine

/// <summary>
/// 近くの地形・置物のメッシュの面に吸着する（Turret の三脚を地面・壁に付ける。27_EnemyModels.md §4.1）。
/// メッシュの頂点は CPU 側にも残っている（ModelData）ので、三角形の最近点を探す。
/// 谷の地形は約 140 万三角形あるので、モデルごとにローカルの XZ の格子へ三角形を振り分けた索引を最初の 1 回だけ作り、使い回す。
/// 索引は Prewarm で裏のスレッドに作らせておく（砲台が初めて出た時に 2 秒止まっていた。2026-12-09）。
/// モデルは ModelManager が最後まで持っているので、敵を消しても・地形の配置を消しても索引は捨てない
/// </summary>
namespace SurfaceSnap {

	/// <summary>見つかった面</summary>
	struct Result {
		ArcanaEngine::Vector3 point{ 0.0f, 0.0f, 0.0f };  // 面の上のいちばん近い点（ワールド）
		ArcanaEngine::Vector3 normal{ 0.0f, 1.0f, 0.0f }; // 面の外向き（ワールド。単位ベクトル）
		float distance = 0.0f;               // 探した中心からの距離 [m]
	};

	/// <summary>
	/// 吸着してよい物（Terrain タグ、またはプレハブ由来でないタグなしの置物）のメッシュから、pos にいちばん近い面を探す
	/// </summary>
	/// <param name="objects">シーンの Object3D の一覧</param>
	/// <param name="pos">探す中心（ワールド）</param>
	/// <param name="maxDistance">これより遠い面は探さない [m]</param>
	/// <param name="out">見つかった面</param>
	/// <returns>見つかれば true</returns>
	bool FindNearest(const std::vector<std::unique_ptr<ArcanaEngine::Object3DInstance>>& objects, const ArcanaEngine::Vector3& pos, float maxDistance, Result& out);

	/// <summary>
	/// 吸着してよい物のうち、まだ索引の無いモデルの索引を裏のスレッドで作り始める（地形の配置を作った直後に呼ぶ）。
	/// 作り終わる前に FindNearest が来たら、そこで作り終わるのを待つ
	/// </summary>
	/// <param name="objects">シーンの Object3D の一覧</param>
	void Prewarm(const std::vector<std::unique_ptr<ArcanaEngine::Object3DInstance>>& objects);

	/// <summary>作った索引を全部捨てる（裏で作っている途中の物は終わるのを待つ。シーンの終わり）</summary>
	void ClearCache();

} // namespace SurfaceSnap
