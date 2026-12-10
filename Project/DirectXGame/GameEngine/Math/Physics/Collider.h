#pragma once

#include <cstddef>
#include <functional>
#include <iterator>

#include "Vector3.h"
#include "EnumNameTable.h"

namespace ArcanaEngine {

class IImGuiEditable;

/// <summary>
/// コライダー形状。Inspector の Shape コンボで切り替える。
/// </summary>
enum class ColliderShape : int {
	kSphere  = 0,
	kOBB     = 1,
	kCapsule = 2,
};

// コライダー形状の名前（添字 = ColliderShape の値）。プリファブの保存と Inspector のコンボで共通に使う
inline constexpr const char* kColliderShapeNames[] = { "Sphere", "OBB", "Capsule" };
static_assert(std::size(kColliderShapeNames) == static_cast<std::size_t>(ColliderShape::kCapsule) + 1, "kColliderShapeNames が ColliderShape と合っていない");

/// <summary>
/// 形状を選べる汎用コライダー。
/// オーナーの translate + offset を中心、rotate（GetEditableRotate）を向きに使う。
/// 保持場所は用途次第：エンジンの CollisionSystem はポインタをキーにしたサイドテーブルで持ち、
/// ゲーム側が独自のコンポーネント表に持ってもよい（本エンジンのサンプルゲームは後者）。
/// </summary>
struct Collider {
	/// 判定を行うか（レイヤーが衝突可能でも、これが false なら無効）
	bool enabled = false;

	/// デバッグ描画でコライダーを表示するか
	bool showDebug = true;

	/// 形状
	ColliderShape shape = ColliderShape::kSphere;

	/// オーナーの translate からのオフセット（ローカル空間。回転に追従させたい場合は OBB/Capsule の回転に乗る前提）
	Vector3 offset{ 0.0f, 0.0f, 0.0f };

	// ----- Sphere 用 -----
	float radius = 1.0f;

	// ----- OBB 用：ローカル X/Y/Z の半幅 -----
	Vector3 halfExtents{ 0.5f, 0.5f, 0.5f };

	// ----- Capsule 用：ローカル Y 軸沿い。height は円柱部分のみ（両端の半球は含まない） -----
	float capsuleRadius = 0.5f;
	float capsuleHeight = 1.0f;

	/// 衝突発生時に呼ばれるコールバック（相手のエンティティを受け取る）
	std::function<void(IImGuiEditable* other)> onCollision;

	/// このフレームで衝突が発生したか（判定側が毎フレ更新）。
	/// デバッグ描画で「赤くする」判定に使う。ゲームロジックからは IsPressed 的な使い方も可。
	bool isCollidingThisFrame = false;
};

} // namespace ArcanaEngine
