#include "BossStunBar.h"

#include <algorithm>

#include "DefaultTextures.h"
#include "MathUtility.h"
#include "SpriteInstance.h"

using namespace ArcanaEngine;

namespace {
	// これより短い時間は 0 とみなす [秒]
	constexpr float kNearZero = 1e-4f;
	// 1 フレームでこれ以上増えたら光らせる（弱点の射撃 1 発でも光る量）
	constexpr float kFlashMinGain = 0.002f;
}

BossStunBar::BossStunBar() = default;
BossStunBar::~BossStunBar() = default;

void BossStunBar::Initialize(SpriteManager* spriteManager) {
	if (!spriteManager) {
		return;
	}
	back_ = std::make_unique<SpriteInstance>();
	back_->Initialize(spriteManager, DefaultTextures::kWhite, "BossStunBarBack");
	fill_ = std::make_unique<SpriteInstance>();
	fill_->Initialize(spriteManager, DefaultTextures::kWhite, "BossStunBarFill");
}

void BossStunBar::Update(float dt, float ratio, bool down, const Vector2& topLeft, float width, const BossStunBarParams& params) {
	visible_ = params.visible;
	if (!back_ || !fill_) {
		return;
	}
	const float shown = std::clamp(ratio, 0.0f, 1.0f);
	if (!down && shown - lastRatio_ >= kFlashMinGain) {
		flashTimer_ = params.flashSeconds;
	}
	lastRatio_ = shown;
	flashTimer_ = (std::max)(0.0f, flashTimer_ - dt);

	const float flash = (params.flashSeconds > kNearZero) ? std::clamp(flashTimer_ / params.flashSeconds, 0.0f, 1.0f) : 0.0f;
	const Vector4& base = down ? params.downColor : params.fillColor;
	const Vector4 color{
		base.x + (params.flashColor.x - base.x) * flash,
		base.y + (params.flashColor.y - base.y) * flash,
		base.z + (params.flashColor.z - base.z) * flash,
		base.w + (params.flashColor.w - base.w) * flash };

	const float top = topLeft.y + params.gapPx;
	back_->SetPosition({ topLeft.x - params.framePx, top - params.framePx });
	back_->SetSize({ width + params.framePx * 2.0f, params.heightPx + params.framePx * 2.0f });
	back_->SetColor(params.backColor);
	fill_->SetPosition({ topLeft.x, top });
	fill_->SetSize({ width * shown, params.heightPx });
	fill_->SetColor(color);
	back_->Update();
	fill_->Update();
}

void BossStunBar::Draw() {
	if (!visible_ || !back_ || !fill_) {
		return;
	}
	back_->Draw();
	fill_->Draw();
}
