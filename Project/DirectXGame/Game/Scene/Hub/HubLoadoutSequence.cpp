#include "HubLoadoutSequence.h"

#include "MathUtility.h"
#include "Json/JsonValue.h"
#include "Json/JsonTuningIO.h"
#include <algorithm>
#include <cmath>
#include "Easing.h"

#ifdef _DEBUG
#include "imgui.h"
#endif

using namespace ArcanaEngine;

namespace {
	// 操作盤がたたまれる長さの初期値 [秒]
	constexpr float kDefaultConsoleCollapseSeconds = 0.35f;
	// 装備画面へ切り替わる時刻の初期値 [秒]
	constexpr float kDefaultCutTime = 0.45f;
	// 切り替えのノイズが強まる長さの初期値 [秒]
	constexpr float kDefaultCutRise = 0.2f;
	// 切り替えのノイズが弱まる長さの初期値 [秒]
	constexpr float kDefaultCutFall = 0.3f;
	// 神殿を隠す時刻の初期値 [秒]
	constexpr float kDefaultTempleHideTime = 1.05f;
	// 神殿を隠すノイズが強まる長さの初期値 [秒]
	constexpr float kDefaultTempleRise = 0.35f;
	// 神殿を隠すノイズが弱まる長さの初期値 [秒]
	constexpr float kDefaultTempleFall = 0.35f;
	// 装備画面の UI が出るまでの遅れの初期値 [秒]
	constexpr float kDefaultUiDelay = 0.25f;
	// 入力を受け付けるまでの遅れの初期値 [秒]
	constexpr float kDefaultInputDelay = 0.35f;
	// 装備画面の UI がたたまれる長さの初期値 [秒]
	constexpr float kDefaultUiCollapseSeconds = 0.3f;
	// 戻るときに神殿を見せる時刻の初期値 [秒]
	constexpr float kDefaultTempleShowTime = 0.55f;
	// 戻るときにコクピットへ切り替わる時刻の初期値 [秒]
	constexpr float kDefaultLeaveCutTime = 1.05f;
	// 操作盤が戻るまでの遅れの初期値 [秒]
	constexpr float kDefaultConsoleReturnDelay = 0.1f;
	// 装備を替えたときのノイズが一番強くなる時刻の初期値 [秒]
	constexpr float kDefaultSwapPeakTime = 0.12f;
	// 装備を替えたときのノイズが弱まる長さの初期値 [秒]
	constexpr float kDefaultSwapFall = 0.3f;
	// 装備を替えたときのノイズの強さの初期値
	constexpr float kDefaultSwapIntensity = 0.85f;
	// メイン武器（右前）・盾（左前）を見るカメラの回り込む角度 [度]
	constexpr float kSideShotYawDegrees = 35.0f;
	// 前から見るカメラの見下ろす角度 [度]
	constexpr float kFrontShotPitchDegrees = 4.0f;
	// カメラの見る点からの距離 [m]
	constexpr float kShotDistance = 30.0f;
	// 前から見るカメラの見る点の高さ [m]
	constexpr float kFrontShotHeight = 10.5f;
	// 飛行ユニット（真後ろ）を見るカメラの回り込む角度 [度]
	constexpr float kBackShotYawDegrees = 180.0f;
	// 真後ろから見るカメラの見下ろす角度 [度]
	constexpr float kBackShotPitchDegrees = 8.0f;
	// 真後ろから見るカメラの見る点の高さ [m]
	constexpr float kBackShotHeight = 11.5f;
	// カメラが次の位置へ回り込む長さの初期値 [秒]
	constexpr float kDefaultTweenSeconds = 0.6f;
	// カメラの縦の画角の初期値 [度]
	constexpr float kDefaultFovYDegrees = 40.0f;
	// スティックでカメラを回す速さの初期値 [度/秒]
	constexpr float kDefaultOrbitStickSpeed = 120.0f;
	// マウスのドラッグでカメラを回す速さの初期値 [度/px]
	constexpr float kDefaultOrbitDragSpeed = 0.3f;
	// 床の輪の半径の初期値 [m]
	constexpr float kDefaultFloorRingRadius = 7.0f;
	// 半回りの角度 [度]（差を −180..180 に詰める）
	constexpr float kHalfTurnDegrees = 180.0f;
	// 一回りの角度 [度]
	constexpr float kFullTurnDegrees = 360.0f;

}

HubLoadoutSequence::HubLoadoutSequence() {
	ResetToDefaults();
}

void HubLoadoutSequence::ResetToDefaults() {
	consoleCollapseSeconds_ = kDefaultConsoleCollapseSeconds;
	cutTime_ = kDefaultCutTime;
	cutRise_ = kDefaultCutRise;
	cutFall_ = kDefaultCutFall;
	templeHideTime_ = kDefaultTempleHideTime;
	templeRise_ = kDefaultTempleRise;
	templeFall_ = kDefaultTempleFall;
	uiDelay_ = kDefaultUiDelay;
	inputDelay_ = kDefaultInputDelay;
	uiCollapseSeconds_ = kDefaultUiCollapseSeconds;
	templeShowTime_ = kDefaultTempleShowTime;
	leaveCutTime_ = kDefaultLeaveCutTime;
	consoleReturnDelay_ = kDefaultConsoleReturnDelay;
	swapPeakTime_ = kDefaultSwapPeakTime;
	swapFall_ = kDefaultSwapFall;
	swapIntensity_ = kDefaultSwapIntensity;
	cutIntensity_ = 1.0f;
	templeIntensity_ = 1.0f;
	glitchParams_ = GlitchEffect::Params{};
	shots_[0] = { kSideShotYawDegrees, kFrontShotPitchDegrees, kShotDistance, kFrontShotHeight };    // メイン武器：右前
	shots_[1] = { -kSideShotYawDegrees, kFrontShotPitchDegrees, kShotDistance, kFrontShotHeight };   // 盾：左前
	shots_[2] = { kBackShotYawDegrees, kBackShotPitchDegrees, kShotDistance, kBackShotHeight };   // 飛行ユニット：真後ろ
	tweenSeconds_ = kDefaultTweenSeconds;
	fovYDegrees_ = kDefaultFovYDegrees;
	orbitStickSpeed_ = kDefaultOrbitStickSpeed;
	orbitDragSpeed_ = kDefaultOrbitDragSpeed;
	floorRingRadius_ = kDefaultFloorRingRadius;
}

void HubLoadoutSequence::StartEnter() {
	phase_ = Phase::kEntering;
	time_ = 0.0f;
	uiTime_ = -1.0f;
	swapTime_ = -1.0f;
	swapPeakPending_ = false;
	SetShot(0, true);
}

void HubLoadoutSequence::StartLeave() {
	if (phase_ != Phase::kBrowsing) {
		return;
	}
	phase_ = Phase::kLeaving;
	time_ = 0.0f;
}

void HubLoadoutSequence::StartSwap() {
	// 山のてっぺんの前ならそのまま（てっぺんで最新の装備に入れ替える）
	if (swapTime_ >= 0.0f && swapTime_ < swapPeakTime_) {
		return;
	}
	swapTime_ = 0.0f;
}

void HubLoadoutSequence::Stop() {
	phase_ = Phase::kIdle;
	time_ = 0.0f;
	uiTime_ = -1.0f;
	swapTime_ = -1.0f;
	swapPeakPending_ = false;
}

void HubLoadoutSequence::Update(float deltaTime) {
	if (phase_ == Phase::kIdle || phase_ == Phase::kFinished) {
		return;
	}
	time_ += deltaTime;
	glitchTime_ += deltaTime;

	switch (phase_) {
	case Phase::kEntering:
		uiTime_ = time_ - EnterUiStart();
		if (uiTime_ >= 0.0f) {
			phase_ = Phase::kBrowsing;
		}
		break;
	case Phase::kBrowsing:
		uiTime_ += deltaTime;
		break;
	case Phase::kLeaving:
		uiTime_ += deltaTime;
		if (time_ >= LeaveEnd()) {
			phase_ = Phase::kFinished;
		}
		break;
	default:
		break;
	}

	// タブのカメラへ
	if (tweenTime_ >= 0.0f) {
		tweenTime_ += deltaTime;
		const float k = tweenSeconds_ > 0.0f ? Easing::SmoothStep01(tweenTime_ / tweenSeconds_) : 1.0f;
		camera_ = LerpShot(tweenFrom_, tweenTo_, k);
		if (k >= 1.0f) {
			tweenTime_ = -1.0f;
		}
	}

	if (swapTime_ >= 0.0f) {
		const float before = swapTime_;
		swapTime_ += deltaTime;
		if (before < swapPeakTime_ && swapTime_ >= swapPeakTime_) {
			swapPeakPending_ = true;
		}
		if (swapTime_ > swapPeakTime_ + swapFall_) {
			swapTime_ = -1.0f;
		}
	}
}

bool HubLoadoutSequence::ConsumeSwapPeak() {
	const bool peak = swapPeakPending_;
	swapPeakPending_ = false;
	return peak;
}

float HubLoadoutSequence::Bump(float t, float center, float rise, float fall, float peak) {
	if (t < center) {
		if (rise <= 0.0f) {
			return 0.0f;
		}
		return peak * Easing::SmoothStep01(1.0f - (center - t) / rise);
	}
	if (fall <= 0.0f) {
		return t == center ? peak : 0.0f;
	}
	return peak * Easing::SmoothStep01(1.0f - (t - center) / fall);
}

HubLoadoutSequence::View HubLoadoutSequence::Evaluate() const {
	View v{};
	const float t = time_;
	float screenBump = 0.0f;
	float templeBump = 0.0f;

	switch (phase_) {
	case Phase::kEntering:
		v.consoleCollapse = consoleCollapseSeconds_ > 0.0f ? Easing::Clamp01(t / consoleCollapseSeconds_) : 1.0f;
		v.exterior = t >= cutTime_;
		v.templeVisible = t < templeHideTime_;
		v.uiTime = uiTime_;
		screenBump = Bump(t, cutTime_, cutRise_, cutFall_, cutIntensity_);
		templeBump = Bump(t, templeHideTime_, templeRise_, templeFall_, templeIntensity_);
		break;
	case Phase::kBrowsing:
		v.consoleCollapse = 1.0f;
		v.exterior = true;
		v.templeVisible = false;
		v.uiTime = uiTime_;
		v.inputEnabled = uiTime_ >= inputDelay_;
		break;
	case Phase::kLeaving:
		v.uiTime = uiTime_;
		v.uiCollapse = uiCollapseSeconds_ > 0.0f ? Easing::Clamp01(t / uiCollapseSeconds_) : 1.0f;
		v.templeVisible = t >= templeShowTime_;
		v.exterior = t < leaveCutTime_;
		v.consoleCollapse = consoleCollapseSeconds_ > 0.0f
			? 1.0f - Easing::Clamp01((t - leaveCutTime_ - consoleReturnDelay_) / consoleCollapseSeconds_) : 0.0f;
		screenBump = Bump(t, leaveCutTime_, cutRise_, cutFall_, cutIntensity_);
		templeBump = Bump(t, templeShowTime_, templeRise_, templeFall_, templeIntensity_);
		break;
	case Phase::kFinished:
		v.templeVisible = true;
		break;
	default:
		break;
	}

	// 切り替えの山は画面全体、神殿の山は機体を外して神殿だけに
	if (screenBump >= templeBump) {
		v.glitch = screenBump;
		v.glitchMask = GlitchEffect::MaskMode::kScreen;
	} else {
		v.glitch = templeBump;
		v.glitchMask = GlitchEffect::MaskMode::kOutside;
	}
	// 付け替えは機体だけ
	if (swapTime_ >= 0.0f) {
		const float swap = Bump(swapTime_, swapPeakTime_, swapPeakTime_, swapFall_, swapIntensity_);
		if (swap > v.glitch) {
			v.glitch = swap;
			v.glitchMask = GlitchEffect::MaskMode::kInside;
		}
	}
	return v;
}

void HubLoadoutSequence::Orbit(float yawDegrees) {
	if (yawDegrees == 0.0f) {
		return;
	}
	tweenTime_ = -1.0f;
	camera_.yawDegrees += yawDegrees;
}

void HubLoadoutSequence::SetShot(int tab, bool immediate) {
	const Shot& target = shots_[std::clamp(tab, 0, kShotCount - 1)];
	if (immediate) {
		camera_ = target;
		tweenTime_ = -1.0f;
		return;
	}
	// 回り込む角度は差を -180..180 に詰めて、近い方を回る（ドラッグで何周回っていても）
	tweenFrom_ = camera_;
	tweenTo_ = target;
	float delta = std::fmod(target.yawDegrees - camera_.yawDegrees + kHalfTurnDegrees, kFullTurnDegrees);
	if (delta < 0.0f) {
		delta += kFullTurnDegrees;
	}
	tweenTo_.yawDegrees = camera_.yawDegrees + delta - kHalfTurnDegrees;
	tweenTime_ = 0.0f;
}

HubLoadoutSequence::Shot HubLoadoutSequence::LerpShot(const Shot& a, const Shot& b, float k) {
	return { a.yawDegrees + (b.yawDegrees - a.yawDegrees) * k, a.pitchDegrees + (b.pitchDegrees - a.pitchDegrees) * k,
		a.distance + (b.distance - a.distance) * k, a.height + (b.height - a.height) * k };
}

void HubLoadoutSequence::GetCamera(const Vector3& mechOrigin, Vector3& eye, Vector3& rotate, float& fovY) const {
	// 機体の正面（+Z）から yaw だけ回り込んだ所から、見る点を向く。エンジンの向き (pitch, yaw) の前は
	// (sin yaw cos pitch, -sin pitch, cos yaw cos pitch) なので、機体の方を向くには yaw に π を足す
	const float yaw = DegToRad(camera_.yawDegrees);
	const float pitch = DegToRad(camera_.pitchDegrees);
	const float distance = camera_.distance;
	const Vector3 target = { mechOrigin.x, mechOrigin.y + camera_.height, mechOrigin.z };
	eye = { target.x + std::sin(yaw) * std::cos(pitch) * distance,
		target.y + std::sin(pitch) * distance,
		target.z + std::cos(yaw) * std::cos(pitch) * distance };
	rotate = { pitch, yaw + kPi, 0.0f };
	fovY = DegToRad(fovYDegrees_);
}

template <class Self, class Visitor>
void HubLoadoutSequence::VisitTuning(Self& self, const Visitor& v) {
	v("consoleCollapseSeconds", self.consoleCollapseSeconds_);
	v("cutTime", self.cutTime_);
	v("cutRise", self.cutRise_);
	v("cutFall", self.cutFall_);
	v("templeHideTime", self.templeHideTime_);
	v("templeRise", self.templeRise_);
	v("templeFall", self.templeFall_);
	v("uiDelay", self.uiDelay_);
	v("inputDelay", self.inputDelay_);
	v("uiCollapseSeconds", self.uiCollapseSeconds_);
	v("templeShowTime", self.templeShowTime_);
	v("leaveCutTime", self.leaveCutTime_);
	v("consoleReturnDelay", self.consoleReturnDelay_);
	v("swapPeakTime", self.swapPeakTime_);
	v("swapFall", self.swapFall_);
	v("swapIntensity", self.swapIntensity_);
	v("cutIntensity", self.cutIntensity_);
	v("templeIntensity", self.templeIntensity_);
	v("tweenSeconds", self.tweenSeconds_);
	v("fovYDegrees", self.fovYDegrees_);
	v.Elements("shots", self.shots_.size(), [&self](size_t i, const auto& shot) {
		shot("yawDegrees", self.shots_[i].yawDegrees);
		shot("pitchDegrees", self.shots_[i].pitchDegrees);
		shot("distance", self.shots_[i].distance);
		shot("height", self.shots_[i].height);
	});
	v("orbitStickSpeed", self.orbitStickSpeed_);
	v("orbitDragSpeed", self.orbitDragSpeed_);
	v("floorRingRadius", self.floorRingRadius_);
	v.Section("glitch", [&self](const auto& g) {
		auto& glitch = self.glitchParams_;
		g("bandSlope", glitch.bandSlope);
		g("bandCount", glitch.bandCount);
		g("bandChance", glitch.bandChance);
		g("maxShift", glitch.maxShift);
		g("rgbSplit", glitch.rgbSplit);
		g("blockSize", glitch.blockSize);
		g("blockChance", glitch.blockChance);
		g("tintStrength", glitch.tintStrength);
		g("jitterInterval", glitch.jitterInterval);
	});
}

void HubLoadoutSequence::LoadTuning(const JsonValue& node) {
	if (!node.IsObject()) {
		return;
	}
	VisitTuning(*this, JsonTuning::Reader(node));
}

void HubLoadoutSequence::SaveTuning(JsonValue& node) const {
	node = JsonValue::MakeObject();
	VisitTuning(*this, JsonTuning::Writer(node));
}

void HubLoadoutSequence::OnImGui() {
#ifdef _DEBUG
	static const char* kPhaseNames[] = { "Idle", "Entering", "Browsing", "Leaving", "Finished" };
	ImGui::Text("Phase: %s  t=%.2f  ui=%.2f", kPhaseNames[static_cast<int>(phase_)], time_, uiTime_);
	if (ImGui::Button("Reset To Defaults##Loadout")) {
		ResetToDefaults();
	}
	ImGui::SeparatorText("Enter");
	ImGui::DragFloat("Console Collapse (s)", &consoleCollapseSeconds_, 0.01f, 0.0f, 3.0f);
	ImGui::DragFloat("Cut Time (s)", &cutTime_, 0.01f, 0.0f, 5.0f);
	ImGui::DragFloat("Cut Rise (s)", &cutRise_, 0.01f, 0.0f, 2.0f);
	ImGui::DragFloat("Cut Fall (s)", &cutFall_, 0.01f, 0.0f, 2.0f);
	ImGui::DragFloat("Cut Intensity", &cutIntensity_, 0.01f, 0.0f, 1.0f);
	ImGui::DragFloat("Temple Hide Time (s)", &templeHideTime_, 0.01f, 0.0f, 5.0f);
	ImGui::DragFloat("Temple Rise (s)", &templeRise_, 0.01f, 0.0f, 2.0f);
	ImGui::DragFloat("Temple Fall (s)", &templeFall_, 0.01f, 0.0f, 2.0f);
	ImGui::DragFloat("Temple Intensity", &templeIntensity_, 0.01f, 0.0f, 1.0f);
	ImGui::DragFloat("UI Delay (s)", &uiDelay_, 0.01f, 0.0f, 3.0f);
	ImGui::DragFloat("Input Delay (s)", &inputDelay_, 0.01f, 0.0f, 3.0f);
	ImGui::SeparatorText("Leave");
	ImGui::DragFloat("UI Collapse (s)", &uiCollapseSeconds_, 0.01f, 0.0f, 3.0f);
	ImGui::DragFloat("Temple Show Time (s)", &templeShowTime_, 0.01f, 0.0f, 5.0f);
	ImGui::DragFloat("Leave Cut Time (s)", &leaveCutTime_, 0.01f, 0.0f, 5.0f);
	ImGui::DragFloat("Console Return Delay (s)", &consoleReturnDelay_, 0.01f, 0.0f, 3.0f);
	ImGui::SeparatorText("Swap");
	ImGui::DragFloat("Swap Peak (s)", &swapPeakTime_, 0.01f, 0.0f, 2.0f);
	ImGui::DragFloat("Swap Fall (s)", &swapFall_, 0.01f, 0.0f, 2.0f);
	ImGui::DragFloat("Swap Intensity", &swapIntensity_, 0.01f, 0.0f, 1.0f);
	ImGui::SeparatorText("Glitch Look");
	ImGui::SliderFloat("Band Slope", &glitchParams_.bandSlope, -3.0f, 3.0f);
	ImGui::SliderFloat("Band Count", &glitchParams_.bandCount, 1.0f, 80.0f);
	ImGui::SliderFloat("Band Chance", &glitchParams_.bandChance, 0.0f, 1.0f);
	ImGui::SliderFloat("Max Shift", &glitchParams_.maxShift, 0.0f, 0.3f);
	ImGui::SliderFloat("RGB Split", &glitchParams_.rgbSplit, 0.0f, 0.05f);
	ImGui::SliderFloat("Block Size", &glitchParams_.blockSize, 4.0f, 256.0f);
	ImGui::SliderFloat("Block Chance", &glitchParams_.blockChance, 0.0f, 1.0f);
	ImGui::SliderFloat("Tint", &glitchParams_.tintStrength, 0.0f, 1.0f);
	ImGui::SliderFloat("Jitter Interval", &glitchParams_.jitterInterval, 0.01f, 0.3f);
	ImGui::SeparatorText("Camera");
	ImGui::DragFloat("FovY (deg)", &fovYDegrees_, 0.5f, 10.0f, 100.0f);
	ImGui::DragFloat("Tween (s)", &tweenSeconds_, 0.01f, 0.0f, 3.0f);
	static const char* kShotNames[kShotCount] = { "Main Weapon", "Shield", "Flight Unit" };
	for (int i = 0; i < kShotCount; ++i) {
		ImGui::PushID(i);
		if (ImGui::TreeNode(kShotNames[i])) {
			// 値を変えながら見るときは View で今のカメラをこの位置にする
			if (ImGui::Button("View")) {
				SetShot(i, true);
			}
			ImGui::DragFloat("Yaw (deg)", &shots_[i].yawDegrees, 0.5f, -360.0f, 360.0f);
			ImGui::DragFloat("Pitch (deg)", &shots_[i].pitchDegrees, 0.1f, -60.0f, 60.0f);
			ImGui::DragFloat("Distance (m)", &shots_[i].distance, 0.1f, 1.0f, 200.0f);
			ImGui::DragFloat("Height (m)", &shots_[i].height, 0.1f, 0.0f, 30.0f);
			ImGui::TreePop();
		}
		ImGui::PopID();
	}
	ImGui::Text("Camera: yaw %.1f  pitch %.1f  dist %.1f  h %.1f", camera_.yawDegrees, camera_.pitchDegrees,
		camera_.distance, camera_.height);
	ImGui::DragFloat("Orbit Stick Speed (deg/s)", &orbitStickSpeed_, 1.0f, 0.0f, 720.0f);
	ImGui::DragFloat("Orbit Drag Speed (deg/px)", &orbitDragSpeed_, 0.01f, 0.0f, 3.0f);
	ImGui::DragFloat("Floor Ring Radius (m)", &floorRingRadius_, 0.1f, 0.0f, 50.0f);
#endif // _DEBUG
}
