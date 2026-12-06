#include "Reticle.h"
#include "MathUtility.h"

#include "SpriteInstance.h"

Reticle::Reticle() = default;
Reticle::~Reticle() = default;

#include "MouseInput.h"
#include "ControllerInput.h"
#include "WindowsApplication.h"

#include <algorithm>
#include <cmath>
#include <array>

namespace {
	// 外側パーツの枚数（4 方向）
	constexpr int kOuterPartCount = 4;
	// 1 回転・半回転 [度]
	constexpr float kFullTurnDegrees = 360.0f;
	constexpr float kHalfTurnDegrees = 180.0f;

	/// <summary>2 段階目でそろう対角（右下＝1・左上＝3）のパーツか</summary>
	/// <param name="index">パーツの番号</param>
	/// <returns>2 段階目の対角なら true</returns>
	bool IsSecondPairPart(int index) {
		return index % 2 == 1;
	}
	// これより短い時間・幅は 0 とみなす
	constexpr float kNearZero = 1e-4f;
	// チャージアニメの時間が 0 以下で渡されたときの時間 [秒]
	constexpr float kDefaultChargeEasingDuration = 0.3f;
}

void Reticle::Initialize(SpriteManager* spriteManager, const std::string& texturePath) {
	sprite_ = std::make_unique<SpriteInstance>();
	sprite_->Initialize(spriteManager, texturePath, "Reticle");
	sprite_->SetAnchorPoint({ 0.5f, 0.5f });
	sprite_->SetSize({ sizePx_, sizePx_ });
	normalTexturePath_ = texturePath; // 近接レンジ解除時に戻すための通常テクスチャ

	currentSizePx_ = sizePx_;

	// 外側パーツ（4枚）を初期化
	// アンカーポイント (0.0, 1.0) = 左下基準。各パーツに 90 度ずつ回転を設定して 4 方向に配置する
	for (int i = 0; i < kOuterPartCount; ++i) {
		outerParticles_[i] = std::make_unique<SpriteInstance>();
		outerParticles_[i]->Initialize(spriteManager, "Resources/Textures/reticle_outside.dds", "ReticleOuter" + std::to_string(i));
		outerParticles_[i]->SetAnchorPoint({ 0.0f, 1.0f });
		outerParticles_[i]->SetSize({ lockOnMinPxOutside_, lockOnMinPxOutside_ });//仮で最小値で置く
		// 0°/90°/180°/270° (rad) で各パーツの向きを固定
		outerParticles_[i]->SetRotation(i * kPi * 0.5f);
	}

	ResetToCenter();
}

void Reticle::ResetToCenter() {
	position_ = {
		static_cast<float>(WindowsApplication::kUIWidth) * 0.5f,
		static_cast<float>(WindowsApplication::kUIHeight) * 0.5f,
	};
}

void Reticle::Update(bool mouseHovered, const Vector2& mouseClient, bool mouseMoved,
	ControllerInput* pad, float deltaTime)
{
	if (!sprite_) {
		return;
	}

	// マウスが Viewport の上にあり、かつこのフレームに動いた → そこへワープ
	if (mouseHovered && mouseMoved) {
		position_ = mouseClient;
	}

	// 右スティックで相対移動（傾き量 × スピード）。コントローラーは ImGui と衝突しない
	if (pad && pad->IsConnected()) {
		const auto& rs = pad->GetRightStick();
		if (rs.magnitude > 0.0f) {
			position_.x += rs.x * rs.magnitude * stickSpeed_ * deltaTime;
			// 画面 Y は下向き正のため、スティック上 (rs.y +) を画面上 (Y-) にマップ
			position_.y -= rs.y * rs.magnitude * stickSpeed_ * deltaTime;
		}
	}

	// 中心が画面外に出ないようにクランプ
	const float maxX = static_cast<float>(WindowsApplication::kUIWidth);
	const float maxY = static_cast<float>(WindowsApplication::kUIHeight);
	position_.x = std::clamp(position_.x, 0.0f, maxX);
	position_.y = std::clamp(position_.y, 0.0f, maxY);

	// サイズを通常 ↔ ロックオン時の「敵の見かけサイズ」へ Lerp 追従
	float targetSize = sizePx_;
	if (lockedOn_) {
		targetSize = std::clamp(lockOnTargetSizePx_, lockOnMinPx_, lockOnMaxPx_);
	}
	if (sizeSmoothTime_ > kNearZero) {
		const float alpha = 1.0f - std::exp(-deltaTime / sizeSmoothTime_);
		currentSizePx_ += (targetSize - currentSizePx_) * alpha;
	} else {
		currentSizePx_ = targetSize;
	}

	sprite_->SetPosition(position_);
	sprite_->SetSize({ currentSizePx_, currentSizePx_ });
	sprite_->Update();

	// ===== チャージアニメーション =====
	if (chargeLevel_ >= 0.0f) {
		// チャージ完了直後の追加広がり（startRadius → 0 へ減衰）。2 段階目の 2 つは入った時から同じように寄ってくる
		float spreadFirst = 0.0f;
		if (outerChargeEasingElapsed_ < outerChargeEasingDuration_) {
			outerChargeEasingElapsed_ += deltaTime;
			const float et = std::clamp(outerChargeEasingElapsed_ / outerChargeEasingDuration_, 0.0f, 1.0f);
			spreadFirst = outerChargeEasingStart_ * (1.0f - et);
		}
		float spreadSecond = 0.0f;
		if (outerSecondPair_ && outerSecondEasingElapsed_ < outerChargeEasingDuration_) {
			outerSecondEasingElapsed_ += deltaTime;
			const float et = std::clamp(outerSecondEasingElapsed_ / outerChargeEasingDuration_, 0.0f, 1.0f);
			spreadSecond = outerChargeEasingStart_ * (1.0f - et);
		}

		// 外枠はチャージ中ずっと回る
		outerRotation_ = std::fmod(outerRotation_ + outerRotationSpeed_ * deltaTime, kFullTurnDegrees);
		PlaceOuterParts(spreadFirst, spreadSecond);
	}
}

void Reticle::PlaceOuterParts(float spreadFirst, float spreadSecond) {
	// 内側レティクルのサイズ範囲（lockOnMinPx_ ～ lockOnMaxPx_）を 0～1 に正規化
	// 非ロックオン時 = 0、ロックオンで敵が近いほど 1 に近づく
	const float denom = (lockOnMaxPx_ - lockOnMinPx_);
	const float t = (denom > kNearZero)
		? std::clamp((currentSizePx_ - lockOnMinPx_) / denom, 0.0f, 1.0f)
		: 0.0f;
	// オフセット = min→max を拡大率で補間（＋チャージ演出の広がり）
	const float baseOffset = lockOnMinPxOutside_ + t * (lockOnMaxPxOutside_ - lockOnMinPxOutside_);
	// 4 方向（右上 / 右下 / 左下 / 左上）の向き。右上・左下が 1 段階目、右下・左上が 2 段階目
	const Vector2 corners[kOuterPartCount] = {
		{ +1.0f, -1.0f }, // パーツ 0: 中心の右上
		{ +1.0f, +1.0f }, // パーツ 1: 中心の右下
		{ -1.0f, +1.0f }, // パーツ 2: 中心の左下
		{ -1.0f, -1.0f }, // パーツ 3: 中心の左上
	};
	const float rot = outerRotation_ * kPi / kHalfTurnDegrees;
	const float c = std::cos(rot);
	const float s = std::sin(rot);
	// スプライトサイズ = min→max を拡大率で補間
	const float outerSize = outerSizeMinPx_ + t * (outerSizeMaxPx_ - outerSizeMinPx_);
	for (int i = 0; i < kOuterPartCount; ++i) {
		if (!outerParticles_[i]) {
			continue;
		}
		const float offset = baseOffset + (IsSecondPairPart(i) ? spreadSecond : spreadFirst);
		const float x = corners[i].x * offset;
		const float y = corners[i].y * offset;
		// 角の位置を中心のまわりに回し、かぎ括弧自体も同じだけ回す（角＝左下のアンカーが回転の中心）
		outerParticles_[i]->SetPosition({ position_.x + x * c - y * s, position_.y + x * s + y * c });
		outerParticles_[i]->SetRotation(static_cast<float>(i) * kPi * 0.5f + rot);
		outerParticles_[i]->SetSize({ outerSize, outerSize });
		outerParticles_[i]->SetColor(lockedOn_ ? lockOnColor_ : normalColor_);
		outerParticles_[i]->Update();
	}
}

void Reticle::Draw() {
	if (sprite_) {
		sprite_->Draw();
	}

	// チャージ中なら外側パーツも描画
	if (chargeLevel_ >= 0.0f) {
		// 1 段階目は対角の 2 つだけ、2 段階目でもう一方の対角の 2 つもそろう
		for (int i = 0; i < kOuterPartCount; ++i) {
			if (!outerParticles_[i]) {
				continue;
			}
			if (IsSecondPairPart(i) && !outerSecondPair_) {
				continue;
			}
			outerParticles_[i]->Draw();
		}
	}
}

void Reticle::SetLockOn(bool on) {
	lockedOn_ = on;
	if (sprite_) {
		sprite_->SetColor(lockedOn_ ? lockOnColor_ : normalColor_);
	}
}

void Reticle::SetMeleeInRange(bool inRange) {
	if (inRange == meleeInRange_) { // 変化時のみ差し替え
		return;
	}
	meleeInRange_ = inRange;
	if (sprite_) {
		sprite_->SetTexture(inRange ? meleeTexturePath_ : normalTexturePath_);
	}
}

void Reticle::StartChargeAnimation(float startRadius, float endRadius, float duration) {
	chargeLevel_ = 0.0f;
	outerRadius_ = startRadius;
	outerChargeEasingStart_ = startRadius;
	outerChargeEasingEnd_ = endRadius;
	outerChargeEasingDuration_ = duration > 0.0f ? duration : kDefaultChargeEasingDuration;
	outerChargeEasingElapsed_ = 0.0f;
	outerRotation_ = 0.0f;
	outerSecondPair_ = false;
	outerSecondEasingElapsed_ = 0.0f;

	// 即座に最新の position_ で各パーツの位置を反映（前回フレームの古い位置で1フレーム描画される問題を回避）
	PlaceOuterParts(startRadius, startRadius);
}

void Reticle::BeginChargeStage2(float degreesPerSec) {
	if (chargeLevel_ < 0.0f || outerSecondPair_) {
		return;
	}
	outerSecondPair_ = true;
	outerSecondEasingElapsed_ = 0.0f;
	outerRotationSpeed_ = degreesPerSec;
	PlaceOuterParts(0.0f, outerChargeEasingStart_);
}

void Reticle::EndChargeAnimation() {
	chargeLevel_ = -1.0f;
	outerChargeEasingElapsed_ = 0.0f;
	outerSecondPair_ = false;
	outerSecondEasingElapsed_ = 0.0f;
}
