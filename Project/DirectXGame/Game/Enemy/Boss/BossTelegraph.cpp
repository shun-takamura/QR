#include "BossTelegraph.h"

#include <algorithm>
#include <cmath>

#include "Json/JsonTuningIO.h"
#include "Json/JsonValue.h"
#include "MathUtility.h"

#ifdef _DEBUG
#include "imgui.h"
#endif

using namespace ArcanaEngine;

namespace {
	constexpr const char* kTuningPath = "Resources/Json/Tuning/BossTelegraph.json";
	// これより短い予兆は最初から溜め終わりとみなす [秒]
	constexpr float kMinDuration = 1e-4f;
	// オーラを出す間隔の下限 [秒]（0 にされても出し続けないように）
	constexpr float kMinAuraInterval = 0.01f;
}

BossTelegraph::BossTelegraph() {
	LoadTuning();
}

void BossTelegraph::Update(float dt, const BossTelegraphCue& cue, BossRig& rig) {
	BossTelegraphCue current = cue;
#ifdef _DEBUG
	if (previewElapsed_ >= 0.0f) {
		previewElapsed_ += dt;
		if (previewElapsed_ >= previewSeconds_) {
			previewElapsed_ = -1.0f;
		} else if (!current.active) {
			current.active = true;
			current.elapsed = previewElapsed_;
			current.duration = previewSeconds_;
			current.def.response = previewResponse_;
			current.def.glow = previewGlow_;
		}
	}
#endif

	rig.ClearGlow();
	if (!current.active) {
		if (wasActive_) {
			StopAuras();
		}
		wasActive_ = false;
		return;
	}
	if (!wasActive_) {
		wasActive_ = true;
		auraTimer_ = 0.0f;
		nextTarget_ = 0;
	}

	const Style& style = styles_[static_cast<size_t>(current.def.response)];
	const float progress = (current.duration > kMinDuration) ? std::clamp(current.elapsed / current.duration, 0.0f, 1.0f) : 1.0f;
	CollectTargets(current, rig);

	// 溜めの終わりに近づくほど、光を濃く・点滅を速くする
	const float blinkHz = Lerp(blinkStartHz_, blinkEndHz_, progress);
	const float blink = 0.5f + 0.5f * std::cos(kTwoPi * blinkHz * current.elapsed);
	const Vector3 emissive = Scale(style.glowColor, style.glowStrength * Lerp(glowStart_, glowEnd_, progress) * blink);
	for (const Target& target : targets_) {
		rig.SetPartGlow(target.part, emissive);
	}

	FollowAuras();
	EmitAura(dt, progress, style.effect);
}

void BossTelegraph::Reset() {
	StopAuras();
	wasActive_ = false;
#ifdef _DEBUG
	previewElapsed_ = -1.0f;
#endif
}

void BossTelegraph::CollectTargets(const BossTelegraphCue& cue, const BossRig& rig) {
	targets_.clear();
	auto addArm = [&](BossRig::Side side) {
		if (rig.IsArmAlive(side)) {
			targets_.push_back({ side == BossRig::Side::kRight ? BossPart::kRightArm : BossPart::kLeftArm, rig.GetFistPos(side) });
		}
	};
	switch (cue.def.glow) {
	case BossTelegraphGlow::kArm:
		addArm(cue.useRightArm ? BossRig::Side::kRight : BossRig::Side::kLeft);
		break;
	case BossTelegraphGlow::kFists:
		addArm(BossRig::Side::kLeft);
		addArm(BossRig::Side::kRight);
		break;
	case BossTelegraphGlow::kFeet:
		targets_.push_back({ BossPart::kFeet, rig.GetFootPos(BossRig::Side::kLeft) });
		targets_.push_back({ BossPart::kFeet, rig.GetFootPos(BossRig::Side::kRight) });
		break;
	case BossTelegraphGlow::kChest:
		targets_.push_back({ BossPart::kCore, rig.ToWorldPoint(chestOffset_) });
		break;
	default:
		break;
	}
	// 胴を光らせる攻撃と、使う腕が 1 本も残っていない攻撃
	if (targets_.empty()) {
		targets_.push_back({ BossPart::kCore, rig.ToWorldPoint(coreOffset_) });
	}
}

void BossTelegraph::FollowAuras() {
	EffectManager* em = EffectManager::GetInstance();
	auras_.erase(std::remove_if(auras_.begin(), auras_.end(), [em](const Aura& a) { return !em->IsAlive(a.handle); }), auras_.end());
	for (const Aura& a : auras_) {
		// 途中で腕が壊れて光らせる所が減った時は、残った所へ寄せる
		const size_t index = (std::min)(a.targetIndex, targets_.size() - 1);
		em->SetPosition(a.handle, targets_[index].pos);
	}
}

void BossTelegraph::EmitAura(float dt, float progress, const std::string& effect) {
	// 時間が止まっている間は出さない
	if (dt <= 0.0f || effect.empty()) {
		return;
	}
	auraTimer_ -= dt;
	if (auraTimer_ > 0.0f) {
		return;
	}
	// 同じ粒子のグループは 1 フレームに 1 か所からしか出せないので、2 か所の時は半分の間隔で交互に出す
	const size_t index = nextTarget_ % targets_.size();
	nextTarget_ = index + 1;
	const float interval = Lerp(auraIntervalStart_, auraIntervalEnd_, progress) / static_cast<float>(targets_.size());
	auraTimer_ = (std::max)(auraTimer_ + (std::max)(interval, kMinAuraInterval), 0.0f);
	const EffectHandle handle = EffectManager::GetInstance()->Play(effect, targets_[index].pos);
	if (handle != kInvalidEffectHandle) {
		auras_.push_back({ handle, index });
	}
}

void BossTelegraph::StopAuras() {
	for (const Aura& a : auras_) {
		EffectManager::GetInstance()->Stop(a.handle);
	}
	auras_.clear();
}

template <class Self, class Visitor>
void BossTelegraph::VisitTuning(Self& self, const Visitor& visitor) {
	visitor("blinkStartHz", self.blinkStartHz_);
	visitor("blinkEndHz", self.blinkEndHz_);
	visitor("glowStart", self.glowStart_);
	visitor("glowEnd", self.glowEnd_);
	visitor("auraIntervalStart", self.auraIntervalStart_);
	visitor("auraIntervalEnd", self.auraIntervalEnd_);
	visitor("coreOffset", self.coreOffset_);
	visitor("chestOffset", self.chestOffset_);
}

void BossTelegraph::LoadTuning() {
	JsonValue loaded;
	if (!JsonTuning::LoadFile(kTuningPath, loaded) || !loaded.IsObject()) {
		return;
	}
	const JsonValue& root = loaded;
	VisitTuning(*this, JsonTuning::Reader(root));
	const JsonValue& styles = root["styles"];
	for (size_t i = 0; styles.IsObject() && i < std::size(styles_); ++i) {
		JsonTuning::Load(styles[kBossResponseNames[i]], styles_[i]);
	}
}

void BossTelegraph::SaveTuning() const {
	// _comment は今のファイルの物を SaveFile が引き継ぐ
	JsonValue root = JsonValue::MakeObject();
	VisitTuning(*this, JsonTuning::Writer(root));
	JsonValue styles = JsonValue::MakeObject();
	for (size_t i = 0; i < std::size(styles_); ++i) {
		styles[kBossResponseNames[i]] = JsonTuning::Save(styles_[i]);
	}
	root["styles"] = std::move(styles);
	JsonTuning::SaveFile(kTuningPath, root);
}

void BossTelegraph::OnImGui() {
#ifdef _DEBUG
	ImGui::SeparatorText("Telegraph (予兆)");
	ImGui::PushID("BossTelegraph");
	int response = static_cast<int>(previewResponse_);
	if (ImGui::Combo("Preview Response", &response, kBossResponseNames, static_cast<int>(std::size(kBossResponseNames)))) {
		previewResponse_ = static_cast<BossResponse>(response);
	}
	int glow = static_cast<int>(previewGlow_);
	if (ImGui::Combo("Preview Glow", &glow, kBossTelegraphGlowNames, static_cast<int>(std::size(kBossTelegraphGlowNames)))) {
		previewGlow_ = static_cast<BossTelegraphGlow>(glow);
	}
	ImGui::DragFloat("Preview Seconds", &previewSeconds_, 0.05f, 0.1f, 10.0f, "%.2f");
	if (ImGui::Button("Play Preview (試し再生。構えと音は出ない)")) {
		previewElapsed_ = 0.0f;
	}
	if (ImGui::TreeNode("Telegraph Tuning")) {
		for (size_t i = 0; i < std::size(styles_); ++i) {
			Style& style = styles_[i];
			ImGui::PushID(kBossResponseNames[i]);
			ImGui::Text("%s: %s", kBossResponseNames[i], style.effect.c_str());
			ImGui::ColorEdit3("Glow Color", &style.glowColor.x);
			ImGui::DragFloat("Glow Strength", &style.glowStrength, 0.01f, 0.0f, 10.0f, "%.2f");
			ImGui::PopID();
		}
		ImGui::DragFloat("Blink Start (Hz)", &blinkStartHz_, 0.1f, 0.0f, 30.0f, "%.1f");
		ImGui::DragFloat("Blink End (Hz)", &blinkEndHz_, 0.1f, 0.0f, 30.0f, "%.1f");
		ImGui::DragFloat("Glow Start", &glowStart_, 0.01f, 0.0f, 1.0f, "%.2f");
		ImGui::DragFloat("Glow End", &glowEnd_, 0.01f, 0.0f, 1.0f, "%.2f");
		ImGui::DragFloat("Aura Interval Start (s)", &auraIntervalStart_, 0.005f, 0.02f, 1.0f, "%.3f");
		ImGui::DragFloat("Aura Interval End (s)", &auraIntervalEnd_, 0.005f, 0.02f, 1.0f, "%.3f");
		ImGui::DragFloat3("Core Offset (m)", &coreOffset_.x, 0.05f, -10.0f, 10.0f, "%.2f");
		ImGui::DragFloat3("Chest Offset (m)", &chestOffset_.x, 0.05f, -10.0f, 10.0f, "%.2f");
		ImGui::TreePop();
	}
	if (ImGui::Button("Save")) {
		SaveTuning();
	}
	ImGui::SameLine();
	if (ImGui::Button("Load")) {
		LoadTuning();
	}
	ImGui::PopID();
#endif
}
