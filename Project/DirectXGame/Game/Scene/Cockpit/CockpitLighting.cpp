#include "CockpitLighting.h"

#include "CockpitModel.h"
#include "Object3DInstance.h"
#include "ModelInstance.h"
#include "Material.h"
#include "LightManager.h"
#include "Json/JsonValue.h"
#include "Json/JsonTuningIO.h"
#include <algorithm>

#ifdef _DEBUG
#include "imgui.h"
#endif

using namespace ArcanaEngine;

namespace {
	// ランプの ImGui の ID の始まり（ほかの欄の ID と重ならないように離す）
	constexpr int kLampImGuiIdBase = 1000;
	// 光らせる部位の色が JSON に無い時の色（白）
	constexpr Vector3 kMissingGlowColor = { 1.0f, 1.0f, 1.0f };
	// 操縦桿の緑の輪・操作盤のボタン（CP_Glow）の発光色の初期値
	constexpr Vector3 kDefaultGlowColor = { 0.25f, 1.0f, 0.45f };
	// CP_Glow の発光の強さの初期値
	constexpr float kDefaultGlowStrength = 0.9f;
	// ペダルの光の帯（CP_Light）の発光色の初期値
	constexpr Vector3 kDefaultLightColor = { 0.3f, 1.0f, 0.6f };
	// CP_Light の発光の強さの初期値
	constexpr float kDefaultLightStrength = 0.5f;
	// 壁のモニター（CP_Screen）の発光色の初期値
	constexpr Vector3 kDefaultScreenColor = { 0.2f, 1.0f, 0.5f };
	// CP_Screen の発光の強さの初期値
	constexpr float kDefaultScreenStrength = 0.25f;
	// 足元の前のランプの位置（コクピットの軸から）[m] の初期値
	constexpr Vector3 kDefaultFootLampOffset = { 0.0f, -0.3f, 0.6f };
	// 足元の前のランプの明るさの初期値
	constexpr float kDefaultFootLampIntensity = 1.5f;
	// 足元の前のランプの届く半径 [m] の初期値
	constexpr float kDefaultLampRadius = 2.0f;
	// ランプの減衰の初期値
	constexpr float kDefaultLampDecay = 2.0f;
	// 頭の上のランプの位置（コクピットの軸から）[m] の初期値
	constexpr Vector3 kDefaultHeadLampOffset = { 0.0f, 0.7f, 0.1f };
	// 頭の上のランプの明るさの初期値
	constexpr float kDefaultHeadLampIntensity = 0.8f;
	// 頭の上のランプの届く半径 [m] の初期値
	constexpr float kDefaultHeadLampRadius = 2.5f;
	// ランプの色の初期値
	constexpr Vector3 kDefaultLampColor = { 0.3f, 1.0f, 0.55f };
	// 六角形の一つの大きさ（画面の高さ 900px のとき）[px] の初期値
	constexpr float kDefaultHexCellPixels = 42.0f;
	// 六角形の縁の帯の幅の初期値
	constexpr float kDefaultHexBand = 0.12f;
	// 六角形の現れ方のばらつきの初期値
	constexpr float kDefaultHexJitter = 0.12f;
	// 六角形の縁の色の初期値
	constexpr Vector3 kDefaultHexColor = { 0.35f, 1.0f, 0.85f };
	// ブルームの倍率の初期値
	constexpr float kDefaultBloomScale = 3.0f;
	// 六角形の大きさの基準にする画面の高さ [px]
	constexpr float kHexReferenceScreenHeight = 900.0f;

	/// <summary>パスが部位の名前のどれかを含むかを返す</summary>
	/// <param name="path">.mat のパス</param>
	/// <param name="names">部位の名前の一覧（空の名前は無視）</param>
	/// <returns>どれかを含めば true</returns>
	bool MatchesAny(const std::string& path, const std::vector<std::string>& names) {
		for (const std::string& name : names) {
			if (!name.empty() && path.find(name) != std::string::npos) {
				return true;
			}
		}
		return false;
	}
}

CockpitLighting::CockpitLighting() {
	lampSlots_.fill(kInvalidLightSlot);
	ResetToDefaults();
}

void CockpitLighting::ResetToDefaults() {
	// 操縦桿の緑の輪・操作盤のボタン（CP_Glow）、ペダルの光の帯（CP_Light）、壁のモニター（CP_Screen）
	glowParts_ = {
		{ "CP_Glow", kDefaultGlowColor, kDefaultGlowStrength, true },
		{ "CP_Light", kDefaultLightColor, kDefaultLightStrength, true },
		{ "CP_Screen", kDefaultScreenColor, kDefaultScreenStrength, true },
	};
	// 外を映す：壁のモニター・枠・開口部の内枠・ハッチと下の板（HT_*）。座席・操縦桿・ペダルは残る
	monitorParts_ = { "CP_Screen", "CP_Frame", "BZ_Navy", "HT_" };
	// 足元の前（操作盤のあたり）と頭の上
	lamps_[0] = { kDefaultFootLampOffset, kDefaultFootLampIntensity, kDefaultLampRadius, kDefaultLampDecay };
	lamps_[1] = { kDefaultHeadLampOffset, kDefaultHeadLampIntensity, kDefaultHeadLampRadius, kDefaultLampDecay };
	lampColor_ = kDefaultLampColor;
	lampFollowSign_ = true;
	hexCellPixels_ = kDefaultHexCellPixels;
	hexBand_ = kDefaultHexBand;
	hexJitter_ = kDefaultHexJitter;
	hexColor_ = kDefaultHexColor;
	bloomScale_ = kDefaultBloomScale;
}

void CockpitLighting::Initialize() {
	auto* lm = LightManager::GetInstance();
	for (uint32_t& slot : lampSlots_) {
		slot = lm->AcquirePointLight();
	}
	level_ = 0.0f;
	reveal_ = 0.0f;
}

void CockpitLighting::Finalize(CockpitModel* cockpit) {
	auto* lm = LightManager::GetInstance();
	for (uint32_t& slot : lampSlots_) {
		if (slot != kInvalidLightSlot) {
			lm->ReleasePointLight(slot);
		}
		slot = kInvalidLightSlot;
	}
	// 共有のマテリアルを他のシーンへ持ち越さない
	if (!cockpit) {
		return;
	}
	for (Object3DInstance* part : { cockpit->GetCockpit(), cockpit->GetHatch() }) {
		ModelInstance* model = part ? part->GetModelInstance() : nullptr;
		if (!model) {
			continue;
		}
		model->ClearEmissive();
		for (const RenderSubmesh& sm : model->GetSubmeshes()) {
			if (sm.material) {
				sm.material->dissolveEnable = kDissolveOff;
			}
		}
	}
}

void CockpitLighting::Apply(CockpitModel& cockpit, float level, float reveal, Vector2 screenSize,
	const Vector3& signColor) {
	level_ = (std::max)(level, 0.0f);
	reveal_ = std::clamp(reveal, 0.0f, 1.0f);

	// 緑のポイントライト
	auto* lm = LightManager::GetInstance();
	const Vector3& origin = cockpit.GetPosition();
	const Vector3 axis = CockpitModel::GetAxis();
	for (uint32_t i = 0; i < kLampCount; ++i) {
		const uint32_t slot = lampSlots_[i];
		if (slot == kInvalidLightSlot) {
			continue;
		}
		const Lamp& lamp = lamps_[i];
		const Vector3& lampColor = lampFollowSign_ ? signColor : lampColor_;
		lm->SetPointLightColor(slot, { lampColor.x, lampColor.y, lampColor.z, 1.0f });
		lm->SetPointLightPosition(slot, { origin.x + axis.x + lamp.offset.x, origin.y + axis.y + lamp.offset.y,
			origin.z + axis.z + lamp.offset.z });
		lm->SetPointLightIntensity(slot, lamp.intensity * level_);
		lm->SetPointLightRadius(slot, lamp.radius);
		lm->SetPointLightDecay(slot, lamp.decay);
	}

	// 六角形：画面の中心から、画面の高さに合わせた大きさで
	const float cellPixels = hexCellPixels_ * (std::max)(screenSize.y, 1.0f) / kHexReferenceScreenHeight;
	for (Object3DInstance* part : { cockpit.GetCockpit(), cockpit.GetHatch() }) {
		ModelInstance* model = part ? part->GetModelInstance() : nullptr;
		if (!model) {
			continue;
		}

		// 光る部位
		model->ClearEmissive();
		if (level_ > 0.0f) {
			for (const GlowPart& glow : glowParts_) {
				const float k = glow.strength * level_;
				const Vector3& c = glow.followSign ? signColor : glow.color;
				model->SetEmissiveByMaterialName(glow.material, { c.x * k, c.y * k, c.z * k });
			}
		}

		// 外を映す部位
		for (const RenderSubmesh& sm : model->GetSubmeshes()) {
			Material* m = sm.material;
			if (!m) {
				continue;
			}
			if (reveal_ <= 0.0f || !MatchesAny(sm.matFilePath, monitorParts_)) {
				m->dissolveEnable = kDissolveOff;
				continue;
			}
			m->dissolveEnable = kDissolveHexScreen;
			m->dissolveProgress = 1.0f - reveal_;
			m->dissolveNoiseScale = cellPixels;
			m->dissolveHeightMin = screenSize.x * 0.5f;
			m->dissolveHeightMax = screenSize.y * 0.5f;
			m->dissolveEdgeWidth = hexBand_;
			m->dissolveNoiseWeight = hexJitter_;
			m->dissolveEdgeColor = hexColor_;
		}
	}
}

template <class Self, class Visitor>
void CockpitLighting::VisitTuning(Self& self, const Visitor& v) {
	v.List("glowParts", self.glowParts_, [](auto& part, const auto& g) {
		// 読む時、色が無ければ白
		if constexpr (Visitor::kIsReader) {
			part.color = kMissingGlowColor;
		}
		g("material", part.material);
		g("color", part.color);
		g("strength", part.strength);
		g("followSign", part.followSign);
	});
	v("monitorParts", self.monitorParts_);
	v.Elements("lamps", self.lamps_.size(), [&self](size_t i, const auto& l) {
		auto& lamp = self.lamps_[i];
		l("offset", lamp.offset);
		l("intensity", lamp.intensity);
		l("radius", lamp.radius);
		l("decay", lamp.decay);
	});
	v("lampColor", self.lampColor_);
	v("lampFollowSign", self.lampFollowSign_);
	v("hexCellPixels", self.hexCellPixels_);
	v("hexBand", self.hexBand_);
	v("hexJitter", self.hexJitter_);
	v("hexColor", self.hexColor_);
	v("bloomScale", self.bloomScale_);
}

void CockpitLighting::LoadTuning(const JsonValue& node) {
	if (!node.IsObject()) {
		return;
	}
	VisitTuning(*this, JsonTuning::Reader(node));
}

void CockpitLighting::SaveTuning(JsonValue& node) const {
	node = JsonValue::MakeObject();
	VisitTuning(*this, JsonTuning::Writer(node));
}

void CockpitLighting::OnImGui() {
#ifdef _DEBUG
	ImGui::Text("Level %.2f  Reveal %.2f", level_, reveal_);
	if (ImGui::Button("Reset To Defaults")) {
		ResetToDefaults();
	}

	ImGui::SeparatorText("Glow Parts (material name in .mat path)");
	for (size_t i = 0; i < glowParts_.size(); ++i) {
		GlowPart& part = glowParts_[i];
		ImGui::PushID(static_cast<int>(i));
		ImGui::Text("%s", part.material.c_str());
		ImGui::Checkbox("Follow Sign Color", &part.followSign);
		if (!part.followSign) {
			ImGui::ColorEdit3("Color", &part.color.x);
		}
		ImGui::DragFloat("Strength", &part.strength, 0.01f, 0.0f, 10.0f);
		ImGui::PopID();
	}

	ImGui::SeparatorText("Lamps (from cockpit axis)");
	ImGui::Checkbox("Lamp Follows Sign Color", &lampFollowSign_);
	if (!lampFollowSign_) {
		ImGui::ColorEdit3("Lamp Color", &lampColor_.x);
	}
	for (uint32_t i = 0; i < kLampCount; ++i) {
		Lamp& lamp = lamps_[i];
		ImGui::PushID(kLampImGuiIdBase + static_cast<int>(i));
		ImGui::Text("Lamp %u", i);
		ImGui::DragFloat3("Offset", &lamp.offset.x, 0.01f);
		ImGui::DragFloat("Intensity", &lamp.intensity, 0.01f, 0.0f, 20.0f);
		ImGui::DragFloat("Radius", &lamp.radius, 0.01f, 0.1f, 20.0f);
		ImGui::DragFloat("Decay", &lamp.decay, 0.01f, 0.1f, 8.0f);
		ImGui::PopID();
	}

	ImGui::SeparatorText("Hex (outside view)");
	ImGui::DragFloat("Cell (px @900)", &hexCellPixels_, 0.5f, 8.0f, 200.0f);
	ImGui::DragFloat("Band", &hexBand_, 0.005f, 0.01f, 1.0f);
	ImGui::DragFloat("Jitter", &hexJitter_, 0.005f, 0.0f, 1.0f);
	ImGui::ColorEdit3("Hex Color", &hexColor_.x);
	ImGui::DragFloat("Bloom Scale", &bloomScale_, 0.05f, 0.0f, 20.0f);
#endif // _DEBUG
}
