#include "CollisionSystem.h"

#include "CollisionGeometry.h"
#include "IImGuiEditable.h"
#include "Primitive/DebugDraw.h"
#include "Vector4.h"

#include <algorithm>
#include <unordered_map>

namespace ArcanaEngine {

namespace {
	// このフレームに当たっているコライダーのデバッグ表示の色（赤）
	constexpr Vector4 kCollidingColor = { 1.0f, 0.15f, 0.15f, 1.0f };
	// レイヤーの色が無いときのコライダーのデバッグ表示の色（緑）
	constexpr Vector4 kDefaultColliderColor = { 0.2f, 0.9f, 0.3f, 1.0f };
	// デバッグ表示の球・カプセルの分割数
	constexpr int kDebugShapeSegments = 16;

	// エンティティポインタ → コライダー。
	// 破棄時に Unregister で除去するため dangling/ポインタ再利用のエイリアスは起きない。
	std::unordered_map<const IImGuiEditable*, Collider> gColliders;
}

CollisionHostHooks CollisionSystem::sHostHooks{};

CollisionSystem* CollisionSystem::GetInstance() {
	static CollisionSystem sInstance;
	return &sInstance;
}

void CollisionSystem::SetHostHooks(const CollisionHostHooks& hooks) {
	sHostHooks = hooks;
}

void CollisionSystem::Register(IImGuiEditable* e) {
	if (!e) {
		return;
	}
	if (std::find(entities_.begin(), entities_.end(), e) != entities_.end()) {
		return;
	}
	entities_.push_back(e);
}

void CollisionSystem::Unregister(IImGuiEditable* e) {
	auto it = std::find(entities_.begin(), entities_.end(), e);
	if (it != entities_.end()) {
		entities_.erase(it);
	}
	gColliders.erase(e);
}

Collider& CollisionSystem::ColliderOf(IImGuiEditable* e) {
	return gColliders[e];
}

bool CollisionSystem::Has(IImGuiEditable* e) const {
	return gColliders.find(e) != gColliders.end();
}

void CollisionSystem::Clear() {
	entities_.clear();
	gColliders.clear();
}

void CollisionSystem::Update() {
	for (IImGuiEditable* e : entities_) {
		if (e) {
			ColliderOf(e).isCollidingThisFrame = false;
		}
	}

	const size_t n = entities_.size();
	for (size_t i = 0; i < n; ++i) {
		IImGuiEditable* a = entities_[i];
		if (!a) {
			continue;
		}
		Collider& ca = ColliderOf(a);
		if (!ca.enabled) {
			continue;
		}

		const int layerA = sHostHooks.getLayer ? sHostHooks.getLayer(a) : 0;

		CollisionGeometry::WorldData wA;
		if (!CollisionGeometry::TryGetWorldData(a, ca, wA)) {
			continue;
		}

		for (size_t j = i + 1; j < n; ++j) {
			IImGuiEditable* b = entities_[j];
			if (!b) {
				continue;
			}
			Collider& cb = ColliderOf(b);
			if (!cb.enabled) {
				continue;
			}

			const int layerB = sHostHooks.getLayer ? sHostHooks.getLayer(b) : 0;

			// ルール未配線なら全ペアを判定する
			if (sHostHooks.shouldCollide && !sHostHooks.shouldCollide(layerA, layerB)) {
				continue;
			}

			CollisionGeometry::WorldData wB;
			if (!CollisionGeometry::TryGetWorldData(b, cb, wB)) {
				continue;
			}

			if (CollisionGeometry::TestPair(ca, wA, cb, wB)) {
				ca.isCollidingThisFrame = true;
				cb.isCollidingThisFrame = true;

				// ゲーム側の結果処理（ダメージ交換など）
				if (sHostHooks.onHit) {
					sHostHooks.onHit(a, b);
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

void CollisionSystem::DrawDebug() {
	if (!drawDebugEnabled_) {
		return;
	}

	for (IImGuiEditable* e : entities_) {
		if (!e) {
			continue;
		}
		const Collider& c = ColliderOf(e);
		if (!c.enabled || !c.showDebug) {
			continue;
		}
		CollisionGeometry::WorldData w;
		if (!CollisionGeometry::TryGetWorldData(e, c, w)) {
			continue;
		}

		Vector4 color;
		if (c.isCollidingThisFrame) {
			color = kCollidingColor;
		} else if (sHostHooks.getLayerColor) {
			const int layer = sHostHooks.getLayer ? sHostHooks.getLayer(e) : 0;
			float r, g, b, a;
			sHostHooks.getLayerColor(layer, r, g, b, a);
			color = { r, g, b, 1.0f };
		} else {
			color = kDefaultColliderColor;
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

} // namespace ArcanaEngine
