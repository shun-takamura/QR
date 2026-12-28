#include "BossCounterRing.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "BossLockOnMarker.h"
#include "DefaultTextures.h"
#include "MathUtility.h"
#include "SpriteInstance.h"

using namespace ArcanaEngine;

BossCounterRing::BossCounterRing() = default;
BossCounterRing::~BossCounterRing() = default;

void BossCounterRing::Initialize(SpriteManager* spriteManager) {
	if (!spriteManager) {
		return;
	}
	auto create = [&](Ring& ring, const std::string& name) {
		for (size_t i = 0; i < ring.size(); ++i) {
			ring[i] = std::make_unique<SpriteInstance>();
			ring[i]->Initialize(spriteManager, DefaultTextures::kWhite, name + std::to_string(i));
			ring[i]->SetAnchorPoint({ 0.5f, 0.5f });
		}
	};
	create(target_, "BossCounterRingTarget");
	create(closing_, "BossCounterRingClosing");
	initialized_ = true;
}

void BossCounterRing::PlaceRing(Ring& ring, const Vector2& center, float diameter, float thickness, const Vector4& color) {
	const float radius = diameter * 0.5f;
	const float step = 2.0f * kPi / static_cast<float>(kSegmentCount);
	// 線の外側のふちどうしがつながる長さ（すき間を作らない）
	const float length = 2.0f * (radius + thickness * 0.5f) * std::tan(step * 0.5f);
	for (size_t i = 0; i < ring.size(); ++i) {
		const float angle = step * static_cast<float>(i);
		ring[i]->SetPosition({ center.x + std::cos(angle) * radius, center.y + std::sin(angle) * radius });
		ring[i]->SetRotation(angle + kPi * 0.5f);
		ring[i]->SetSize({ length, thickness });
		ring[i]->SetColor(color);
		ring[i]->Update();
	}
}

void BossCounterRing::Update(bool active, bool open, float secondsToHit, const Vector3& worldPos, const Camera* camera, const BossCounterRingParams& params) {
	shown_ = false;
	if (!active || !params.visible || !initialized_ || !camera || secondsToHit > params.approachSeconds) {
		return;
	}
	Vector2 screen{ 0.0f, 0.0f };
	float clipW = 0.0f;
	if (!BossLockOnMarker::ProjectToScreen(worldPos, camera, screen, clipW)) {
		return;
	}
	shown_ = true;

	// 1＝出始め、0＝重なった
	const float remain = secondsToHit > 0.0f ? std::clamp(secondsToHit / params.approachSeconds, 0.0f, 1.0f) : 0.0f;
	const float closingSize = params.sizePx * (1.0f + (params.startScale - 1.0f) * remain);
	Vector4 closingColor = open ? params.openColor : params.closingColor;
	closingColor.w *= 1.0f - remain * 0.5f;

	PlaceRing(target_, screen, params.sizePx, params.thicknessPx, open ? params.openColor : params.targetColor);
	PlaceRing(closing_, screen, closingSize, params.thicknessPx, closingColor);
}

void BossCounterRing::Draw() {
	if (!shown_) {
		return;
	}
	for (const Ring* ring : { &target_, &closing_ }) {
		for (const auto& segment : *ring) {
			segment->Draw();
		}
	}
}
