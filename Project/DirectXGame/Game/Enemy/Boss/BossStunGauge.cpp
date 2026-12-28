#include "BossStunGauge.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <string>

#include "Json/JsonValue.h"
#include "Json/JsonTuningIO.h"

#ifdef _DEBUG
#include "imgui.h"
#endif

using namespace ArcanaEngine;

namespace {
	constexpr const char* kTuningPath = "Resources/Json/Tuning/BossStun.json";
	// 要る量・τ がこれより小さい時はこの値で止める（0 割りを避ける）
	constexpr float kMinDivisor = 1e-3f;
	static_assert(std::size(kBossStunActionNames) == static_cast<size_t>(BossStunAction::kCount), "行動の種類とキーの数をそろえる");
}

BossStunGauge::BossStunGauge() {
	LoadTuning();
}

void BossStunGauge::Reset() {
	value_ = 0.0f;
	sinceGain_ = 0.0f;
	downCount_ = 0;
	full_ = false;
	inDown_ = false;
	history_.clear();
	events_.clear();
}

void BossStunGauge::Update(float dt) {
	events_.clear();
	if (inDown_ || full_) {
		return;
	}
	sinceGain_ += dt;
	if (sinceGain_ >= decayDelay_) {
		value_ = (std::max)(0.0f, value_ - decayPerSecond_ * dt);
	}
}

float BossStunGauge::HistoryScale(BossStunAction action) const {
	if (action == BossStunAction::kBomb) {
		return 1.0f;
	}
	const auto same = std::count(history_.begin(), history_.end(), action);
	return (std::max)(historyMinScale_, 1.0f - historyReduction_ * static_cast<float>(same));
}

float BossStunGauge::Add(BossStunAction action, float partScale) {
	if (inDown_ || full_) {
		return 0.0f;
	}
	BossStunEvent e;
	e.action = action;
	e.historyScale = HistoryScale(action);
	e.amount = amounts_[static_cast<size_t>(action)] * partScale * e.historyScale * debugGainScale_;
	if (e.amount <= 0.0f) {
		return 0.0f;
	}
	if (action != BossStunAction::kBomb) {
		history_.push_back(action);
		while (history_.size() > static_cast<size_t>((std::max)(historyCount_, 0))) {
			history_.pop_front();
		}
	}
	const float required = RequiredAmount(downCount_);
	value_ = (std::min)(required, value_ + e.amount);
	sinceGain_ = 0.0f;
	full_ = value_ >= required;
	e.filled = full_;
	events_.push_back(e);
	return e.amount;
}

void BossStunGauge::BeginDown() {
	++downCount_;
	value_ = 0.0f;
	sinceGain_ = 0.0f;
	full_ = false;
	inDown_ = true;
}

float BossStunGauge::GetRatio() const {
	return std::clamp(value_ / (std::max)(RequiredAmount(downCount_), kMinDivisor), 0.0f, 1.0f);
}

float BossStunGauge::RequiredAmount(int downCount) const {
	const float n = static_cast<float>(downCount);
	return requiredBase_ + (requiredMax_ - requiredBase_) * (1.0f - std::exp(-n / (std::max)(requiredTau_, kMinDivisor)));
}

template <class Self, class Visitor>
void BossStunGauge::VisitTuning(Self& self, const Visitor& visitor) {
	visitor.Section("amounts", [&](const auto& amounts) {
		for (size_t i = 0; i < self.amounts_.size(); ++i) {
			amounts(kBossStunActionNames[i], self.amounts_[i]);
		}
	});
	visitor("feetAlways", self.feetAlways_);
	visitor("justGuardWindow", self.justGuardWindow_);
	visitor("decayDelay", self.decayDelay_);
	visitor("decayPerSecond", self.decayPerSecond_);
	visitor.Section("history", [&](const auto& history) {
		history("count", self.historyCount_);
		history("reduction", self.historyReduction_);
		history("minScale", self.historyMinScale_);
	});
	visitor.Section("required", [&](const auto& required) {
		required("base", self.requiredBase_);
		required("max", self.requiredMax_);
		required("tau", self.requiredTau_);
	});
}

void BossStunGauge::LoadTuning() {
	JsonValue loaded;
	if (!JsonTuning::LoadFile(kTuningPath, loaded) || !loaded.IsObject()) {
		return;
	}
	VisitTuning(*this, JsonTuning::Reader(loaded));
	JsonTuning::Load(loaded["bar"], bar_);
}

void BossStunGauge::SaveTuning() const {
	JsonValue root = JsonValue::MakeObject();
	root["_comment"] = JsonValue(std::string("ボスのスタンゲージ（30_BossInteraction.md §3.1.5・§3.1.7）。amounts＝行動 1 回で溜まる量（部位の倍率は BossRig.json の parts.*.stunScale）、feetAlways＝足元は隙でない時も溜まるか、justGuardWindow＝盾を構えてから防ぐまでの秒、decay*＝時間で減る、history＝ワンパターン相殺、required＝要る量(n)=base+(max-base)*(1-e^(-n/tau))、bar＝HP バーの下のバー（visible=false で消える。px は UI の仮想解像度）"));
	VisitTuning(*this, JsonTuning::Writer(root));
	root["bar"] = JsonTuning::Save(bar_);
	JsonTuning::SaveFile(kTuningPath, root);
}

void BossStunGauge::DrawRequiredCurve() const {
#ifdef _DEBUG
	// 曲線の枠の高さ [px]
	constexpr float kCurveHeight = 120.0f;
	// 横に並べるダウンの回数（0 〜 この値）
	constexpr int kCurveDownCount = 10;
	// 曲線の太さ・点の半径 [px]
	constexpr float kCurveThickness = 2.0f;
	constexpr float kPointRadius = 3.0f;
	constexpr float kCurrentPointRadius = 5.0f;
	constexpr ImU32 kBackColor = IM_COL32(25, 25, 32, 255);
	constexpr ImU32 kLimitColor = IM_COL32(120, 120, 130, 255);
	constexpr ImU32 kCurveColor = IM_COL32(240, 190, 60, 255);
	constexpr ImU32 kCurrentColor = IM_COL32(90, 220, 255, 255);

	const ImVec2 p0 = ImGui::GetCursorScreenPos();
	const ImVec2 size{ (std::max)(ImGui::GetContentRegionAvail().x, 1.0f), kCurveHeight };
	ImDrawList* dl = ImGui::GetWindowDrawList();
	dl->AddRectFilled(p0, { p0.x + size.x, p0.y + size.y }, kBackColor);

	const float top = (std::max)({ requiredMax_, requiredBase_, kMinDivisor });
	auto toScreen = [&](int n) {
		// 上に 1 割の余白を残す
		constexpr float kUseHeightRate = 0.9f;
		const float x = p0.x + size.x * static_cast<float>(n) / static_cast<float>(kCurveDownCount);
		const float y = p0.y + size.y * (1.0f - kUseHeightRate * RequiredAmount(n) / top);
		return ImVec2{ x, y };
	};
	std::array<ImVec2, kCurveDownCount + 1> points{};
	for (int n = 0; n <= kCurveDownCount; ++n) {
		points[static_cast<size_t>(n)] = toScreen(n);
	}
	constexpr float kLimitLineRate = 0.1f;
	const float limitY = p0.y + size.y * kLimitLineRate;
	dl->AddLine({ p0.x, limitY }, { p0.x + size.x, limitY }, kLimitColor);
	dl->AddPolyline(points.data(), static_cast<int>(points.size()), kCurveColor, ImDrawFlags_None, kCurveThickness);
	for (const ImVec2& p : points) {
		dl->AddCircleFilled(p, kPointRadius, kCurveColor);
	}
	dl->AddCircleFilled(points[static_cast<size_t>((std::min)(downCount_, kCurveDownCount))], kCurrentPointRadius, kCurrentColor);
	ImGui::Dummy(size);
	ImGui::TextDisabled("横：これまでのダウンの回数 0〜%d　縦：要る量（灰色の線＝上限）　青＝今", kCurveDownCount);
#endif
}

void BossStunGauge::OnImGui() {
#ifdef _DEBUG
	ImGui::SeparatorText("Stun Gauge (スタンゲージ)");
	ImGui::ProgressBar(GetRatio());
	ImGui::Text("%.1f / %.1f  down count %d  %s", value_, RequiredAmount(downCount_), downCount_,
		inDown_ ? "[DOWN]" : (full_ ? "[FULL]" : ""));
	std::string recent;
	for (BossStunAction action : history_) {
		recent += kBossStunActionNames[static_cast<size_t>(action)];
		recent += "  ";
	}
	ImGui::Text("history: %s", recent.c_str());
	if (ImGui::Button("Fill (今すぐ満タン)") && !inDown_) {
		value_ = RequiredAmount(downCount_);
		full_ = true;
	}
	ImGui::SameLine();
	if (ImGui::Button("Reset Count")) {
		Reset();
	}
	ImGui::SliderFloat("Debug Gain (確認用の倍率)", &debugGainScale_, 1.0f, 30.0f, "x%.1f"); // 保存しない
	if (ImGui::TreeNode("Stun Tuning")) {
		for (size_t i = 0; i < amounts_.size(); ++i) {
			ImGui::DragFloat(kBossStunActionNames[i], &amounts_[i], 0.1f, 0.0f, 200.0f, "%.1f");
		}
		ImGui::Checkbox("Feet Always (足元はいつでも)", &feetAlways_);
		ImGui::DragFloat("Just Guard Window (s)", &justGuardWindow_, 0.005f, 0.0f, 1.0f, "%.3f");
		ImGui::DragFloat("Decay Delay (s)", &decayDelay_, 0.05f, 0.0f, 20.0f, "%.2f");
		ImGui::DragFloat("Decay (/s)", &decayPerSecond_, 0.05f, 0.0f, 100.0f, "%.2f");
		ImGui::DragInt("History Count", &historyCount_, 0.1f, 0, 20);
		ImGui::DragFloat("History Reduction", &historyReduction_, 0.005f, 0.0f, 1.0f, "%.3f");
		ImGui::DragFloat("History Min Scale", &historyMinScale_, 0.01f, 0.0f, 1.0f, "%.2f");
		ImGui::DragFloat("Required Base", &requiredBase_, 0.5f, 1.0f, 1000.0f, "%.1f");
		ImGui::DragFloat("Required Max", &requiredMax_, 0.5f, 1.0f, 1000.0f, "%.1f");
		ImGui::DragFloat("Required Tau", &requiredTau_, 0.05f, 0.1f, 20.0f, "%.2f");
		DrawRequiredCurve();
		ImGui::Checkbox("Bar Visible", &bar_.visible);
		ImGui::DragFloat("Bar Gap (px)", &bar_.gapPx, 0.5f, 0.0f, 200.0f, "%.0f");
		ImGui::DragFloat("Bar Height (px)", &bar_.heightPx, 0.5f, 1.0f, 60.0f, "%.0f");
		ImGui::DragFloat("Bar Flash (s)", &bar_.flashSeconds, 0.01f, 0.0f, 2.0f, "%.2f");
		ImGui::ColorEdit4("Bar Fill", &bar_.fillColor.x);
		ImGui::ColorEdit4("Bar Down", &bar_.downColor.x);
		ImGui::TreePop();
	}
	if (ImGui::Button("Save##BossStun")) {
		SaveTuning();
	}
	ImGui::SameLine();
	if (ImGui::Button("Load##BossStun")) {
		LoadTuning();
	}
#endif
}
