#include "BossFinisher.h"

#include <algorithm>
#include <cmath>

#include "Camera.h"
#include "DefaultTextures.h"
#include "Easing.h"
#include "Effect/EffectManager.h"
#include "InputAction.h"
#include "Json/JsonValue.h"
#include "Json/JsonTuningIO.h"
#include "MathUtility.h"
#include "SoundManager.h"
#include "SpriteInstance.h"
#include "TextRenderer.h"

#ifdef _DEBUG
#include "imgui.h"
#endif

using namespace ArcanaEngine;

namespace {
	constexpr const char* kTuningPath = "Resources/Json/Tuning/BossFinisher.json";
	// これより短い長さ・時間は 0 とみなす
	constexpr float kNearZero = 1e-4f;
	// 揺れの速さ [rad/秒]（向きごとに変えて規則的に見せない）
	constexpr float kShakeFreqX = 71.0f;
	constexpr float kShakeFreqY = 93.0f;
	// 案内の文字の縁取りの太さ [px]
	constexpr float kPromptOutline = 3.0f;
	// TextRenderer の文字の高さ（倍率 1 の時）[px]
	constexpr float kFontPixelHeight = 32.0f;
	constexpr const char* kCircleTexture = "Resources/Textures/circle.dds";
}

BossFinisher::BossFinisher() {
	LoadTuning();
}

BossFinisher::~BossFinisher() = default;

bool BossFinisher::IsInReach(const Vector3& playerPos, const Vector3& bossPos) const {
	const float dx = playerPos.x - bossPos.x;
	const float dz = playerPos.z - bossPos.z;
	return dx * dx + dz * dz <= reach_ * reach_;
}

void BossFinisher::Begin(const Vector3& playerPos, const Vector3& bossPos) {
	Reset();
	active_ = true;
	startPos_ = playerPos;
	bossPos_ = bossPos;
	Vector3 fromBoss{ playerPos.x - bossPos.x, 0.0f, playerPos.z - bossPos.z };
	const float len = Length(fromBoss);
	fromBoss = len > kNearZero ? Scale(fromBoss, 1.0f / len) : Vector3{ 0.0f, 0.0f, -1.0f };
	strikePos_ = { bossPos.x + fromBoss.x * strikeDistance_, playerPos.y, bossPos.z + fromBoss.z * strikeDistance_ };
	playerYaw_ = std::atan2(-fromBoss.x, -fromBoss.z);
}

void BossFinisher::Reset() {
	active_ = false;
	time_ = 0.0f;
	hitEvent_ = false;
	releaseEvent_ = false;
	finishedEvent_ = false;
}

void BossFinisher::Update(float uiDt) {
	if (!active_) {
		return;
	}
	const float before = time_;
	time_ += uiDt;
	auto passed = [&](float at) { return before < at && time_ >= at; };
	if (passed(hitTime_)) {
		hitEvent_ = true;
	}
	if (passed(ReleaseTime())) {
		releaseEvent_ = true;
	}
	if (time_ >= ReleaseTime() + returnSeconds_) {
		active_ = false;
		finishedEvent_ = true;
	}
}

float BossFinisher::ReturnRatio() const {
	return time_ < ReleaseTime() ? 0.0f : Easing::Progress01(time_ - ReleaseTime(), returnSeconds_);
}

float BossFinisher::GetWorldTimeScale() const {
	return active_ ? Easing::SmoothStep01(ReturnRatio()) : 1.0f;
}

Vector3 BossFinisher::GetPlayerPos() const {
	return Lerp(startPos_, strikePos_, Easing::EaseOutCubic01(Easing::Progress01(time_, approachSeconds_)));
}

bool BossFinisher::ConsumeHit() {
	const bool event = hitEvent_;
	hitEvent_ = false;
	return event;
}

bool BossFinisher::ConsumeRelease() {
	const bool event = releaseEvent_;
	releaseEvent_ = false;
	return event;
}

bool BossFinisher::ConsumeFinished() {
	const bool event = finishedEvent_;
	finishedEvent_ = false;
	return event;
}

void BossFinisher::PlayHitEffect() const {
	// 自機とボスの真ん中（刃が当たる所）
	Vector3 pos = Lerp(strikePos_, bossPos_, 0.5f);
	pos.y = strikePos_.y + hitHeight_;
	if (auto* em = EffectManager::GetInstance(); em && !hitEffect_.empty()) {
		em->Play(hitEffect_, pos);
	}
	if (!hitSound_.empty()) {
		SoundManager::GetInstance()->Play2DSound(hitSound_);
	}
}

void BossFinisher::ApplyCamera(Camera& camera) const {
	if (!active_) {
		return;
	}
	const float blend = Easing::SmoothStep01(Easing::Progress01(time_, approachSeconds_)) * (1.0f - Easing::SmoothStep01(ReturnRatio()));

	// 見る点は自機とボスの真ん中。目は、ボスから自機への向きを横へ回した所
	Vector3 look = Lerp(strikePos_, bossPos_, 0.5f);
	look.y = strikePos_.y + cameraLookHeight_;
	const float angle = playerYaw_ + kPi + DegToRad(cameraAngleDeg_);
	Vector3 shotEye{ look.x + std::sin(angle) * cameraDistance_, strikePos_.y + cameraHeight_, look.z + std::cos(angle) * cameraDistance_ };

	Vector3 dir = Subtract(look, shotEye);
	const float len = Length(dir);
	const Vector3 baseRot = camera.GetRotate();
	Vector3 rot = baseRot;
	if (len > kNearZero) {
		dir = Scale(dir, 1.0f / len);
		// 回転の決まり：pitch＝下向きが正、yaw＝atan2(x, z)
		rot = {
			LerpAngle(baseRot.x, -std::asin(std::clamp(dir.y, -1.0f, 1.0f)), blend),
			LerpAngle(baseRot.y, std::atan2(dir.x, dir.z), blend),
			baseRot.z * (1.0f - blend) };
	}
	Vector3 eye = Lerp(camera.GetTranslate(), shotEye, blend);

	// 当たった直後の揺れ（世界が止まっていても実時間で揺れる）
	const float sinceHit = time_ - hitTime_;
	if (sinceHit >= 0.0f && sinceHit < shakeSeconds_) {
		const float amplitude = shakeAmplitude_ * (1.0f - sinceHit / shakeSeconds_);
		eye.x += amplitude * std::sin(time_ * kShakeFreqX);
		eye.y += amplitude * std::sin(time_ * kShakeFreqY);
	}
	camera.SetTranslate(eye);
	camera.SetRotate(rot);
	camera.Update();
}

void BossFinisher::Initialize(SpriteManager* spriteManager) {
	if (!spriteManager) {
		return;
	}
	auto create = [&](const char* texture, const char* name) {
		auto sprite = std::make_unique<SpriteInstance>();
		sprite->Initialize(spriteManager, texture, name);
		sprite->SetAnchorPoint({ 0.5f, 0.5f });
		return sprite;
	};
	promptRound_[0] = create(kCircleTexture, "BossFinisherRoundBorder");
	promptRound_[1] = create(kCircleTexture, "BossFinisherRoundFace");
	promptPlate_[0] = create(DefaultTextures::kWhite, "BossFinisherPlateBorder");
	promptPlate_[1] = create(DefaultTextures::kWhite, "BossFinisherPlateFace");
}

void BossFinisher::DrawPrompt(const InputPromptLabel& label, float screenW, float screenH) {
	TextRenderer* text = TextRenderer::GetInstance();
	if (!promptVisible_ || label.text.empty() || !promptRound_[0] || !text->IsInitialized()) {
		return;
	}
	const Vector2 center{ screenW * 0.5f, screenH * promptYRate_ };
	const float textWidth = text->MeasureWidth(label.text, promptTextScale_);
	// パッドは丸のまま。キーボードの板は、長いキー名の時だけ横へ伸ばす
	const float width = label.hasColor ? promptSizePx_ : (std::max)(promptSizePx_, textWidth + promptBorderPx_ * 2.0f);
	auto draw = [&](SpriteInstance& sprite, float grow, const Vector4& color) {
		sprite.SetPosition(center);
		sprite.SetSize({ width + grow, promptSizePx_ + grow });
		sprite.SetColor(color);
		sprite.Update();
		sprite.Draw();
	};
	auto& parts = label.hasColor ? promptRound_ : promptPlate_;
	draw(*parts[0], promptBorderPx_ * 2.0f, promptBorderColor_);
	draw(*parts[1], 0.0f, label.hasColor ? label.color : promptPlateColor_);
	text->DrawText(label.text, { center.x - textWidth * 0.5f, center.y - kFontPixelHeight * promptTextScale_ * 0.5f },
		promptTextScale_, promptTextColor_, kPromptOutline, promptTextOutlineColor_);
}

template <class Self, class Visitor>
void BossFinisher::VisitTuning(Self& self, const Visitor& visitor) {
	visitor("reach", self.reach_);
	visitor("damageScale", self.damageScale_);
	visitor("endDown", self.endDown_);
	visitor("strikeDistance", self.strikeDistance_);
	visitor("approachSeconds", self.approachSeconds_);
	visitor("hitTime", self.hitTime_);
	visitor("holdSeconds", self.holdSeconds_);
	visitor("returnSeconds", self.returnSeconds_);
	visitor("clip", self.clip_);
	visitor("clipSpeed", self.clipSpeed_);
	visitor("clipFade", self.clipFade_);
	visitor("hitEffect", self.hitEffect_);
	visitor("hitSound", self.hitSound_);
	visitor("hitHeight", self.hitHeight_);
	visitor.Section("camera", [&](const auto& camera) {
		camera("angleDeg", self.cameraAngleDeg_);
		camera("distance", self.cameraDistance_);
		camera("height", self.cameraHeight_);
		camera("lookHeight", self.cameraLookHeight_);
		camera("shakeAmplitude", self.shakeAmplitude_);
		camera("shakeSeconds", self.shakeSeconds_);
	});
	visitor.Section("prompt", [&](const auto& prompt) {
		prompt("visible", self.promptVisible_);
		prompt("yRate", self.promptYRate_);
		prompt("sizePx", self.promptSizePx_);
		prompt("borderPx", self.promptBorderPx_);
		prompt("textScale", self.promptTextScale_);
		prompt("borderColor", self.promptBorderColor_);
		prompt("plateColor", self.promptPlateColor_);
		prompt("textColor", self.promptTextColor_);
		prompt("textOutlineColor", self.promptTextOutlineColor_);
	});
}

void BossFinisher::LoadTuning() {
	JsonValue loaded;
	if (!JsonTuning::LoadFile(kTuningPath, loaded) || !loaded.IsObject()) {
		return;
	}
	VisitTuning(*this, JsonTuning::Reader(loaded));
}

void BossFinisher::SaveTuning() const {
	JsonValue root = JsonValue::MakeObject();
	root["_comment"] = JsonValue(std::string("致命の一撃（30_BossInteraction.md §3.1.7）。時間は実時間 [秒]。reach＝始められる距離 [m]、damageScale＝自機の攻撃力に掛ける倍率、endDown＝終わったらボスを起き上がらせるか、strikeDistance＝斬る時の自機とボスの中心の距離 [m]、approachSeconds＝詰める、hitTime＝当たる時刻（始めから）、holdSeconds＝当たってから戻し始めるまで、returnSeconds＝カメラと世界の時間を戻す長さ。clip・hitEffect・hitSound は仮の素材。camera の angleDeg はボスから見た自機の向きから横へ回す角度、prompt は届く時に出すボタンのアイコン（visible=false で出さない。yRate＝画面の高さに対する位置、px は UI の仮想解像度）"));
	VisitTuning(*this, JsonTuning::Writer(root));
	JsonTuning::SaveFile(kTuningPath, root);
}

void BossFinisher::OnImGui() {
#ifdef _DEBUG
	ImGui::SeparatorText("Finisher (致命の一撃)");
	ImGui::Text("%s  %.2f s", active_ ? "[active]" : "[-]", time_);
	if (ImGui::TreeNode("Finisher Tuning")) {
		ImGui::DragFloat("Reach (m)", &reach_, 0.1f, 0.0f, 50.0f, "%.1f");
		ImGui::DragFloat("Damage Scale", &damageScale_, 0.1f, 0.0f, 100.0f, "%.1f");
		ImGui::Checkbox("End Down (起き上がる)", &endDown_);
		ImGui::DragFloat("Strike Distance (m)", &strikeDistance_, 0.05f, 0.5f, 20.0f, "%.2f");
		ImGui::DragFloat("Approach (s)", &approachSeconds_, 0.01f, 0.0f, 3.0f, "%.2f");
		ImGui::DragFloat("Hit Time (s)", &hitTime_, 0.01f, 0.01f, 5.0f, "%.2f");
		ImGui::DragFloat("Hold (s)", &holdSeconds_, 0.01f, 0.01f, 5.0f, "%.2f");
		ImGui::DragFloat("Return (s)", &returnSeconds_, 0.01f, 0.0f, 3.0f, "%.2f");
		ImGui::DragFloat("Clip Speed", &clipSpeed_, 0.01f, 0.1f, 5.0f, "%.2f");
		ImGui::DragFloat("Camera Angle (deg)", &cameraAngleDeg_, 0.5f, -180.0f, 180.0f, "%.1f");
		ImGui::DragFloat("Camera Distance (m)", &cameraDistance_, 0.1f, 1.0f, 50.0f, "%.1f");
		ImGui::DragFloat("Camera Height (m)", &cameraHeight_, 0.05f, 0.1f, 20.0f, "%.2f");
		ImGui::DragFloat("Camera Look Height (m)", &cameraLookHeight_, 0.05f, 0.0f, 20.0f, "%.2f");
		ImGui::DragFloat("Shake (m)", &shakeAmplitude_, 0.01f, 0.0f, 3.0f, "%.2f");
		ImGui::DragFloat("Shake Seconds", &shakeSeconds_, 0.01f, 0.0f, 3.0f, "%.2f");
		ImGui::DragFloat("Prompt Y", &promptYRate_, 0.005f, 0.0f, 1.0f, "%.3f");
		ImGui::Checkbox("Prompt Visible", &promptVisible_);
		ImGui::DragFloat("Prompt Size (px)", &promptSizePx_, 0.5f, 8.0f, 400.0f, "%.0f");
		ImGui::DragFloat("Prompt Border (px)", &promptBorderPx_, 0.1f, 0.0f, 40.0f, "%.1f");
		ImGui::DragFloat("Prompt Text Scale", &promptTextScale_, 0.01f, 0.1f, 8.0f, "%.2f");
		ImGui::ColorEdit4("Prompt Border Color", &promptBorderColor_.x);
		ImGui::ColorEdit4("Prompt Plate Color", &promptPlateColor_.x);
		ImGui::ColorEdit4("Prompt Text Color", &promptTextColor_.x);
		ImGui::ColorEdit4("Prompt Text Outline", &promptTextOutlineColor_.x);
		ImGui::TreePop();
	}
	if (ImGui::Button("Save##BossFinisher")) {
		SaveTuning();
	}
	ImGui::SameLine();
	if (ImGui::Button("Load##BossFinisher")) {
		LoadTuning();
	}
#endif
}
