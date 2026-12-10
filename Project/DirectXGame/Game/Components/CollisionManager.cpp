#include "CollisionManager.h"
#include "Components/Gameplay.h"

#include "IImGuiEditable.h"
#include "SphereCollider.h"
#include "CollisionMatrix.h"
#include "EntityTag.h"
#include "Primitive/DebugDraw.h"
#include "Physics/CollisionGeometry.h"  // 形状の交差判定はエンジン側に集約
#include "MathUtility.h"

#include <algorithm>

using namespace ArcanaEngine;

using CollisionGeometry::WorldData;

namespace {
	// 当たっている間のデバッグ表示の色の緑・青の成分（赤っぽく見せる）
	constexpr float kHitColorGreenBlue = 0.15f;
	// 球・カプセルのデバッグ表示の分割数
	constexpr int kDebugShapeSegments = 16;
}

CollisionManager* CollisionManager::GetInstance() {
	static CollisionManager sInstance;
	return &sInstance;
}

bool CollisionManager::GetWorldData(IImGuiEditable* e, const Collider& c, WorldData& out) {
	const GameplayComponents& g = Gameplay::Of(e);
	if (g.HasColliderPose()) {
		out.center = g.GetColliderPoseCenter();
		for (int i = 0; i < kAxisCount; ++i) out.axes[i] = g.GetColliderPoseAxes()[i];
		return true;
	}
	return CollisionGeometry::TryGetWorldData(e, c, out);
}

void CollisionManager::Register(IImGuiEditable* e) {
	if (!e) {
		return;
	}
	if (std::find(entities_.begin(), entities_.end(), e) != entities_.end()) {
		return;
	}
	entities_.push_back(e);
}

void CollisionManager::Unregister(IImGuiEditable* e) {
	auto it = std::find(entities_.begin(), entities_.end(), e);
	if (it != entities_.end()) {
		entities_.erase(it);
	}
}

void CollisionManager::Update() {
	for (IImGuiEditable* e : entities_) {
		if (e) {
			Gameplay::Of(e).GetCollider().isCollidingThisFrame = false;
		}
	}

	const size_t n = entities_.size();
	for (size_t i = 0; i < n; ++i) {
		IImGuiEditable* a = entities_[i];
		if (!a) {
			continue;
		}
		Collider& ca = Gameplay::Of(a).GetCollider();
		if (!ca.enabled) {
			continue;
		}
		EntityTag ta = Gameplay::Of(a).GetTag();
		if (!CollisionMatrix::IsCollidableTag(ta)) {
			continue;
		}

		WorldData wA;
		if (!GetWorldData(a, ca, wA)) {
			continue;
		}

		for (size_t j = i + 1; j < n; ++j) {
			IImGuiEditable* b = entities_[j];
			if (!b) {
				continue;
			}
			Collider& cb = Gameplay::Of(b).GetCollider();
			if (!cb.enabled) {
				continue;
			}
			EntityTag tb = Gameplay::Of(b).GetTag();

			if (!CollisionMatrix::ShouldCollide(ta, tb)) {
				continue;
			}

			WorldData wB;
			if (!GetWorldData(b, cb, wB)) {
				continue;
			}

			if (CollisionGeometry::TestPair(ca, wA, cb, wB)) {
				ca.isCollidingThisFrame = true;
				cb.isCollidingThisFrame = true;

				// ----- 共通ダメージ交換 -----
				// CollisionMatrix::ShouldCollide で既にフレンドリーファイア等は除外されている前提。
				// DamageDealer 側の damage を HP 側に適用する。両方向に成立しうる（突進敵がプレイヤーに突っ込み、
				// 同時にプレイヤーが近接でカウンターしているケース等）。
				// ただしプレイヤーは受け手にしない。ここは重なっている間「毎フレーム」ダメージを入れるため、
				// 被弾無敵・ジャスト回避を無視して一瞬で HP が溶ける（ボスの近接判定で即死していた）。
				// プレイヤーの被弾はシーン側（StagePlayScene::UpdatePlayerDamageAndUI）に一本化している。
				{
					DamageDealer& dda = Gameplay::Of(a).GetDamageDealer();
					HP&           hpb = Gameplay::Of(b).GetHP();
					if (dda.enabled && hpb.enabled && tb != EntityTag::kPlayer) {
						hpb.TakeDamage(dda.damage);
					}

					DamageDealer& ddb = Gameplay::Of(b).GetDamageDealer();
					HP&           hpa = Gameplay::Of(a).GetHP();
					if (ddb.enabled && hpa.enabled && ta != EntityTag::kPlayer) {
						hpa.TakeDamage(ddb.damage);
					}
				}

				if (ca.onCollision) {
					ca.onCollision(b);
				}
				if (cb.onCollision) {
					cb.onCollision(a);
				}
			}
		}
	}

#ifdef _DEBUG
	DrawDebug();
#endif
}

void CollisionManager::DrawDebug() {
	if (!drawDebugEnabled_) {
		return;
	}

	for (IImGuiEditable* e : entities_) {
		if (!e) {
			continue;
		}
		const Collider& c = Gameplay::Of(e).GetCollider();
		if (!c.enabled || !c.showDebug) {
			continue;
		}
		WorldData w;
		if (!GetWorldData(e, c, w)) {
			continue;
		}

		Vector4 color;
		if (c.isCollidingThisFrame) {
			color = { 1.0f, kHitColorGreenBlue, kHitColorGreenBlue, 1.0f };
		} else {
			float r, g, b, a;
			GetTagColor(Gameplay::Of(e).GetTag(), r, g, b, a);
			color = { r, g, b, 1.0f };
		}

		switch (c.shape) {
		case ColliderShape::kSphere:
			DebugDraw::Sphere(w.center, c.radius, color, kDebugShapeSegments);
			break;
		case ColliderShape::kOBB:
			DebugDraw::OBB(w.center, w.axes, c.halfExtents, color);
			break;
		case ColliderShape::kCapsule:
			DebugDraw::Capsule(w.center, w.axes, c.capsuleHeight, c.capsuleRadius, color, kDebugShapeSegments);
			break;
		}
	}
}
