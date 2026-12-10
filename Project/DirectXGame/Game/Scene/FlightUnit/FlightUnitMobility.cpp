#include "FlightUnitMobility.h"

#include "Json/JsonValue.h"
#include "Json/JsonTuningIO.h"
#include "MathUtility.h"
#include "Object3DInstance.h"
#include <algorithm>
#include <string>

#ifdef _DEBUG
#include "imgui.h"
#endif

using namespace ArcanaEngine;

namespace {
	// 閉じた形で 3 枚の板を前後に重ねる間隔の初期値 [m]
	constexpr float kPlateStackGap = 0.07f;
	// 開いた形の真ん中の板の Z の回転の初期値 [rad]
	constexpr float kOpenMiddlePlateRoll = 0.8f;
	// 開いた形の手前の板の Z の回転の初期値 [rad]
	constexpr float kOpenFrontPlateRoll = 1.6f;
	// 束を背中に付けたときの大きさの初期値
	constexpr Vector3 kGroupScale = { 1.6f, 1.6f, 1.6f };
	// 束を背中に付けたときの傾き（外へ倒す）の初期値 [rad]
	constexpr Vector3 kGroupRotate = { 0.0f, 0.0f, 0.6f };
	// 束を背中に付けたときの位置（バックパックから）の初期値 [m]
	constexpr Vector3 kGroupOffset = { 0.3f, 0.6f, 0.15f };
	// smoothstep（3k² − 2k³）の 2 乗の項の係数
	constexpr float kSmoothStepSquareCoef = 3.0f;
	// smoothstep（3k² − 2k³）の 3 乗の項の係数
	constexpr float kSmoothStepCubeCoef = 2.0f;
	// World の時間の倍率がこれ未満ならほかの演出が握っているとみなす
	constexpr float kNormalTimeScale = 0.999f;
	// 時間の長さの下限 [秒]（これ以下ならすぐ終わったものとして扱う）
	constexpr float kMinSeconds = 1e-4f;

	constexpr const char* kWingDir = "Resources/Models/Weapons/FlightUnit/Mobility/Export";
	// [束][板]（板の順は FlightUnitMobility::kPlateCount の説明と同じ。右は左の左右反転）
	constexpr const char* kPlateNames[2][3] = {
		{ "MobilityOutBack", "MobilityMiddle", "MobilityOut" },
		{ "MobilityOutBackR", "MobilityMiddleR", "MobilityOutR" },
	};
	// 板のモデル（kPlateNames と同じ並び。パッケージが拾えるようファイル名は組み立てずに書く）
	constexpr const char* kPlateFiles[2][3] = {
		{ "MobilityOutBack.mesh", "MobilityMiddle.mesh", "MobilityOut.mesh" },
		{ "MobilityOutBackR.mesh", "MobilityMiddleR.mesh", "MobilityOutR.mesh" },
	};
}

FlightUnitMobility::FlightUnitMobility() {
	// 初期値（ImGui で合わせて FlightUnit.json に保存する）。
	// 閉じた形：3 枚を前後に重ねて、支点から下へ垂らす（束の傾きで外へ倒す）
	constexpr Vector3 kUnitScale{ 1.0f, 1.0f, 1.0f };
	closedPlates_[0] = { kUnitScale, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, -kPlateStackGap } };
	closedPlates_[1] = { kUnitScale, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f } };
	closedPlates_[2] = { kUnitScale, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, kPlateStackGap } };
	// 開いた形：奥はそのまま、中と手前を支点のまわりに外・上へ回す（Z の回転が大きいほど上がる）
	openPlates_[0] = closedPlates_[0];
	openPlates_[1] = { kUnitScale, { 0.0f, 0.0f, kOpenMiddlePlateRoll }, { 0.0f, 0.0f, 0.0f } };
	openPlates_[2] = { kUnitScale, { 0.0f, 0.0f, kOpenFrontPlateRoll }, { 0.0f, 0.0f, kPlateStackGap } };
	// 束：自機の左の肩の後ろ。下へ垂れる板を外へ倒す（右は鏡写し）
	groupMounts_[0] = { kGroupScale, kGroupRotate, kGroupOffset };
	groupMounts_[1] = MirroredX(groupMounts_[0]);
}

FlightUnitMobility::~FlightUnitMobility() = default;

void FlightUnitMobility::InitializeModels(Object3DManager* object3DManager, DirectXCore* dxCore) {
	for (int g = 0; g < kGroupCount; ++g) {
		for (int p = 0; p < kPlateCount; ++p) {
			auto& m = groups_[g].plates[p];
			m = std::make_unique<Object3DInstance>();
			m->Initialize(object3DManager, dxCore, kWingDir, kPlateFiles[g][p], kPlateNames[g][p]);
			m->SetCamera(camera_);
		}
	}
}

void FlightUnitMobility::UpdateModels(const Matrix4x4& backpackWorld) {
	float k = preview_ ? std::clamp(previewRatio_, 0.0f, 1.0f) : openness_;
	k = k * k * (kSmoothStepSquareCoef - kSmoothStepCubeCoef * k);
	for (int g = 0; g < kGroupCount; ++g) {
		Group& group = groups_[g];
		const Matrix4x4 groupWorld = Multiply(MakeAffineMatrix(groupMounts_[g]), backpackWorld);
		for (int p = 0; p < kPlateCount; ++p) {
			Transform local = LerpTransform(closedPlates_[p], openPlates_[p], k);
			if (g == 1) {
				local = MirroredX(local);
			}
			const Matrix4x4 w = Multiply(MakeAffineMatrix(local), groupWorld);
			if (auto& m = group.plates[p]) {
				m->SetWorldMatrixOverride(w);
				m->SetTranslate({ w.m[3][0], w.m[3][1], w.m[3][2] });
				m->Update();
			}
		}
		group.placed = true;
	}
}

void FlightUnitMobility::DrawModels(DirectXCore* dxCore, bool idPass) {
	for (const Group& g : groups_) {
		if (!g.placed) {
			continue;
		}
		for (const auto& m : g.plates) {
			if (!m) {
				continue;
			}
			if (idPass) {
				m->DrawIdPass(dxCore);
			} else {
				m->Draw(dxCore);
			}
		}
	}
}

bool FlightUnitMobility::Activate() {
	if (!host_) {
		return false;
	}
	// ほかの演出が World を握っている間は出さない（ジャスト回避・必殺技・Aim オーサリング）
	if (host_->GetTimeScale(TimeGroup::kWorld) < kNormalTimeScale) {
		return false;
	}
	active_ = true;
	timer_ = 0.0f;
	return true;
}

void FlightUnitMobility::Cancel(bool restoreTime) {
	if (!active_) {
		return;
	}
	active_ = false;
	timer_ = 0.0f;
	if (restoreTime && host_) {
		host_->SetTimeScale(TimeGroup::kWorld, 1.0f);
	}
}

float FlightUnitMobility::GetActiveRatio() const {
	const float d = slowDuration_[LevelIndex()];
	return d > kMinSeconds ? std::clamp(1.0f - timer_ / d, 0.0f, 1.0f) : 0.0f;
}

void FlightUnitMobility::Update(float dt, bool canAct) {
	(void)canAct;
	// ウィングはスローの間だけ開く（実時間で動かす）
	if (active_) {
		openness_ = openTime_ > kMinSeconds ? (std::min)(1.0f, openness_ + dt / openTime_) : 1.0f;
	} else {
		openness_ = closeTime_ > kMinSeconds ? (std::max)(0.0f, openness_ - dt / closeTime_) : 0.0f;
	}
	if (!active_ || !host_) {
		return;
	}
	timer_ += dt;
	const float d = slowDuration_[LevelIndex()];
	if (timer_ >= d) {
		Cancel(true);
		return;
	}
	// 入り・抜けを短く補間する（1.0 ⇄ slowWorld_）
	float k = 1.0f;
	if (easeIn_ > kMinSeconds && timer_ < easeIn_) {
		k = timer_ / easeIn_;
	}
	if (easeOut_ > kMinSeconds && d - timer_ < easeOut_) {
		k = (std::min)(k, (d - timer_) / easeOut_);
	}
	host_->SetTimeScale(TimeGroup::kWorld, 1.0f + (slowWorld_ - 1.0f) * k);
}

template <class Self, class Visitor>
void FlightUnitMobility::VisitTuning(Self& self, const Visitor& v) {
	v("moveSpeedScale", self.moveSpeedScale_);
	v("justDodgeGaugeBonus", self.justDodgeGaugeBonus_);
	v("justDodgeWindowBonus", self.justDodgeWindowBonus_);
	v("slowDuration", self.slowDuration_);
	v("cooldown", self.cooldown_);
	v("slowWorld", self.slowWorld_);
	v("easeIn", self.easeIn_);
	v("easeOut", self.easeOut_);
	v("color", self.color_);
	v.Elements("wingMounts", static_cast<size_t>(kGroupCount), [&self](size_t i, const auto& t) { VisitTransform(self.groupMounts_[i], t); });
	v.Elements("wingClosed", static_cast<size_t>(kPlateCount), [&self](size_t i, const auto& t) { VisitTransform(self.closedPlates_[i], t); });
	v.Elements("wingOpen", static_cast<size_t>(kPlateCount), [&self](size_t i, const auto& t) { VisitTransform(self.openPlates_[i], t); });
	v("wingOpenTime", self.openTime_);
	v("wingCloseTime", self.closeTime_);
}

void FlightUnitMobility::LoadTuning(const JsonValue& node) {
	VisitTuning(*this, JsonTuning::Reader(node));
}

void FlightUnitMobility::SaveTuning(JsonValue& node) const {
	VisitTuning(*this, JsonTuning::Writer(node));
}

void FlightUnitMobility::OnImGui() {
#ifdef _DEBUG
	DragLevels("Move Speed Scale##Mobility", moveSpeedScale_, 0.01f, 0.5f, 3.0f);
	DragLevels("JustDodge Gauge Bonus##Mobility", justDodgeGaugeBonus_, 0.1f, 0.0f, 100.0f);
	DragLevels("JustDodge Window Bonus##Mobility", justDodgeWindowBonus_, 0.001f, 0.0f, 0.2f);
	DragLevels("Slow Duration##Mobility", slowDuration_, 0.05f, 0.1f, 20.0f);
	DragLevels("Cooldown##Mobility", cooldown_, 0.1f, 0.0f, 120.0f);
	ImGui::SliderFloat("Slow World##Mobility", &slowWorld_, 0.05f, 1.0f, "%.2f");
	ImGui::DragFloat("Ease In##Mobility", &easeIn_, 0.01f, 0.0f, 2.0f, "%.2f");
	ImGui::DragFloat("Ease Out##Mobility", &easeOut_, 0.01f, 0.0f, 2.0f, "%.2f");
	ImGui::ColorEdit4("Color##Mobility", &color_.x);

	// 可変ウィング：機動系を付けているとゲームの中でそのまま見える
	ImGui::SeparatorText("Wings");
	ImGui::Checkbox("Preview##MobilityWing", &preview_);
	ImGui::SameLine();
	ImGui::SliderFloat("Open##MobilityWingPreview", &previewRatio_, 0.0f, 1.0f, "%.2f");
	ImGui::TextDisabled("0 = folded, 1 = open");
	ImGui::DragFloat("Open Time##MobilityWing", &openTime_, 0.01f, 0.0f, 2.0f, "%.2f");
	ImGui::DragFloat("Close Time##MobilityWing", &closeTime_, 0.01f, 0.0f, 2.0f, "%.2f");
	if (ImGui::TreeNode("Mounts (backpack local)##MobilityWing")) {
		ImGui::SeparatorText("Left wing");
		DragTransform("WingMountL", groupMounts_[0]);
		ImGui::SeparatorText("Right wing");
		DragTransform("WingMountR", groupMounts_[1]);
		if (ImGui::Button("Right = mirror of Left##MobilityWing")) {
			groupMounts_[1] = MirroredX(groupMounts_[0]);
		}
		ImGui::TreePop();
	}
	const char* plateNames[kPlateCount] = { "Back (body side, fixed)", "Middle", "Front (camera side)" };
	if (ImGui::TreeNode("Closed plates (left wing local, pivot = top)##MobilityWing")) {
		for (int i = 0; i < kPlateCount; ++i) {
			ImGui::SeparatorText(plateNames[i]);
			ImGui::PushID(i);
			DragTransform("WingClosed", closedPlates_[i]);
			ImGui::PopID();
		}
		ImGui::TreePop();
	}
	if (ImGui::TreeNode("Open plates (left wing local, pivot = top)##MobilityWing")) {
		for (int i = 0; i < kPlateCount; ++i) {
			ImGui::SeparatorText(plateNames[i]);
			ImGui::PushID(i);
			DragTransform("WingOpen", openPlates_[i]);
			ImGui::PopID();
		}
		ImGui::TreePop();
	}
#endif
}
