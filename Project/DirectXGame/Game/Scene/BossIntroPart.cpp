#include "BossIntroPart.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <filesystem>

#include "Camera.h"
#include "Config/GameActions.h"
#include "InputAction.h"
#include "MathUtility.h"
#include "StageStart/StageStartSkip.h"
#include "Text/TextRenderer.h"
#include "Vector2.h"
#include "Json/JsonParser.h"
#include "Json/JsonWriter.h"
#include "Json/JsonValue.h"
#include "Json/JsonVector.h"

#ifdef _DEBUG
#include "imgui.h"
#endif

namespace {
	// なめらかな補間 3x²−2x³ の x² の係数
	constexpr float kSmoothStepCubicCoeff = 3.0f;
	// これより小さい長さ・秒数は 0 とみなす（0 割りを避ける）
	constexpr float kNearZero = 1e-3f;
	// 見る向きの長さがこれ以下なら向きを決めない
	constexpr float kLookDirEpsilon = 1e-4f;
	// カメラの揺れ：X の速さ [rad/秒]
	constexpr float kShakeFreqX = 53.0f;
	// カメラの揺れ：Y の速さ [rad/秒]
	constexpr float kShakeFreqY = 61.0f;
	// カメラの揺れ：Y の位相のずれ [rad]
	constexpr float kShakePhaseY = 1.3f;
	// カメラの揺れ：Z の速さ [rad/秒]
	constexpr float kShakeFreqZ = 47.0f;
	// カメラの揺れ：Z の位相のずれ [rad]
	constexpr float kShakePhaseZ = 2.1f;
	// 大きさ 1 の文字の高さ [px]（TextRenderer の pixelHeight）
	constexpr float kGlyphHeight = 32.0f;
	// 肩書きと名前の間 [px]
	constexpr float kEpithetGap = 4.0f;
	// 調整値の JSON を書き出すときの字下げの幅 [文字]
	constexpr int kJsonIndentWidth = 2;
	// ImGui で名前を書き換える入力欄の大きさ [byte]
	constexpr size_t kNameBufferSize = 128;

	/// <summary>0〜1 に収める</summary>
	/// <param name="x">値</param>
	/// <returns>0〜1 に収めた値</returns>
	float Clamp01(float x) { return (std::clamp)(x, 0.0f, 1.0f); }
	/// <summary>0〜1 のなめらかな補間（3x²−2x³）</summary>
	/// <param name="x">進み具合（0〜1 に収める）</param>
	/// <returns>補間した値</returns>
	float SmoothStep01(float x) {
		x = Clamp01(x);
		return x * x * (kSmoothStepCubicCoeff - 2.0f * x);
	}
	/// <summary>3 次のイーズアウト</summary>
	/// <param name="x">進み具合（0〜1 に収める）</param>
	/// <returns>補間した値</returns>
	float EaseOutCubic(float x) {
		x = Clamp01(x);
		const float u = 1.0f - x;
		return 1.0f - u * u * u;
	}
	/// <summary>区間 [start, start+length] での進み具合</summary>
	/// <param name="t">今の時刻</param>
	/// <param name="start">始まりの時刻</param>
	/// <param name="length">区間の長さ（0 以下なら始まった瞬間に 1）</param>
	/// <returns>0〜1</returns>
	float Progress(float t, float start, float length) {
		if (length <= kNearZero) {
			return t >= start ? 1.0f : 0.0f;
		}
		return Clamp01((t - start) / length);
	}
	/// <summary>a から b へ、角度の近い回りで t だけ進める</summary>
	/// <param name="a">始めの角度 [rad]</param>
	/// <param name="b">目標の角度 [rad]</param>
	/// <param name="t">進める割合（0〜1）</param>
	/// <returns>補間した角度 [rad]</returns>
	float LerpAngle(float a, float b, float t) {
		float d = std::fmod(b - a, kTwoPi);
		if (d > kPi) {
			d -= kTwoPi;
		}
		if (d < -kPi) {
			d += kTwoPi;
		}
		return a + d * t;
	}
	/// <summary>線形補間</summary>
	/// <param name="a">始めの値</param>
	/// <param name="b">終わりの値</param>
	/// <param name="t">割合（0〜1）</param>
	/// <returns>補間した値</returns>
	float Lerp(float a, float b, float t) { return a + (b - a) * t; }
	/// <summary>色の α に倍率を掛ける</summary>
	/// <param name="c">元の色</param>
	/// <param name="alpha">α に掛ける倍率</param>
	/// <returns>α だけ変えた色</returns>
	Vector4 WithAlpha(const Vector4& c, float alpha) { return { c.x, c.y, c.z, c.w * alpha }; }
}

BossIntroPart::BossIntroPart()
	: skip_(std::make_unique<StageStartSkip>()) {
	Load();
}

BossIntroPart::~BossIntroPart() = default;

void BossIntroPart::Load() {
	if (!std::filesystem::exists(kPath)) {
		return;
	}
	const auto result = JsonParser::ParseFile(kPath);
	if (!result.success) {
		return;
	}
	const JsonValue& node = result.value;
	auto read = [&node](const char* key, float& value) {
		value = static_cast<float>(node[key].AsDouble(value));
	};
	read("duration", duration_);
	read("returnStart", returnStart_);
	read("shotDistanceStart", shotDistanceStart_);
	read("shotDistanceEnd", shotDistanceEnd_);
	read("shotHeightStart", shotHeightStart_);
	read("shotHeightEnd", shotHeightEnd_);
	read("shotYawStart", shotYawStart_);
	read("shotYawEnd", shotYawEnd_);
	read("lookUp", lookUp_);
	read("minEyeAboveGround", minEyeAboveGround_);
	read("roarTime", roarTime_);
	read("roarShake", roarShake_);
	read("roarShakeTime", roarShakeTime_);
	read("flashAlpha", flashAlpha_);
	read("flashTime", flashTime_);
	read("barRatio", barRatio_);
	read("barInTime", barInTime_);
	bossEpithet_ = node["bossEpithet"].AsString(bossEpithet_);
	bossName_ = node["bossName"].AsString(bossName_);
	read("nameTime", nameTime_);
	read("nameSlideTime", nameSlideTime_);
	read("nameSlideDist", nameSlideDist_);
	read("nameAnchorX", nameAnchorX_);
	read("nameAnchorY", nameAnchorY_);
	read("epithetScale", epithetScale_);
	read("nameScale", nameScale_);
	read("nameOutline", nameOutline_);
	read("lineHeight", lineHeight_);
	read("lineGap", lineGap_);
	read("lineGrowTime", lineGrowTime_);
	epithetColor_ = ReadVector4(node["epithetColor"], epithetColor_);
	nameColor_ = ReadVector4(node["nameColor"], nameColor_);
	outlineColor_ = ReadVector4(node["outlineColor"], outlineColor_);
	lineColor_ = ReadVector4(node["lineColor"], lineColor_);
}

void BossIntroPart::Save() const {
	JsonValue node = JsonValue::MakeObject();
	auto write = [&node](const char* key, float value) {
		node[key] = JsonValue(static_cast<double>(value));
	};
	write("duration", duration_);
	write("returnStart", returnStart_);
	write("shotDistanceStart", shotDistanceStart_);
	write("shotDistanceEnd", shotDistanceEnd_);
	write("shotHeightStart", shotHeightStart_);
	write("shotHeightEnd", shotHeightEnd_);
	write("shotYawStart", shotYawStart_);
	write("shotYawEnd", shotYawEnd_);
	write("lookUp", lookUp_);
	write("minEyeAboveGround", minEyeAboveGround_);
	write("roarTime", roarTime_);
	write("roarShake", roarShake_);
	write("roarShakeTime", roarShakeTime_);
	write("flashAlpha", flashAlpha_);
	write("flashTime", flashTime_);
	write("barRatio", barRatio_);
	write("barInTime", barInTime_);
	node["bossEpithet"] = JsonValue(bossEpithet_);
	node["bossName"] = JsonValue(bossName_);
	write("nameTime", nameTime_);
	write("nameSlideTime", nameSlideTime_);
	write("nameSlideDist", nameSlideDist_);
	write("nameAnchorX", nameAnchorX_);
	write("nameAnchorY", nameAnchorY_);
	write("epithetScale", epithetScale_);
	write("nameScale", nameScale_);
	write("nameOutline", nameOutline_);
	write("lineHeight", lineHeight_);
	write("lineGap", lineGap_);
	write("lineGrowTime", lineGrowTime_);
	node["epithetColor"] = MakeVector4(epithetColor_);
	node["nameColor"] = MakeVector4(nameColor_);
	node["outlineColor"] = MakeVector4(outlineColor_);
	node["lineColor"] = MakeVector4(lineColor_);
	JsonWriter::WriteFile(kPath, node, { true, kJsonIndentWidth });
}

void BossIntroPart::Begin(const Vector3& bossCenter, const Vector3& playerPos, float groundY) {
	active_ = true;
	time_ = 0.0f;
	roarFired_ = false;
	roarEvent_ = false;
	finishedEvent_ = false;
	bossCenter_ = bossCenter;
	groundY_ = groundY;
	skip_->Reset();

	// 見上げるカメラはボスから自機の側（自機がボスを見上げる向きの正面）に置く
	float dx = playerPos.x - bossCenter_.x;
	float dz = playerPos.z - bossCenter_.z;
	const float len = std::sqrt(dx * dx + dz * dz);
	if (len < kNearZero) {
		dx = 0.0f;
		dz = -1.0f;
	} else {
		dx /= len;
		dz /= len;
	}
	shotDir_ = { dx, 0.0f, dz };
}

void BossIntroPart::Reset() {
	active_ = false;
	time_ = 0.0f;
	roarFired_ = false;
	roarEvent_ = false;
	finishedEvent_ = false;
	skip_->Reset();
}

void BossIntroPart::Update(float uiDt, const InputActionMap* actions) {
	if (!active_) {
		return;
	}
	time_ += uiDt;
	// 咆哮（音はホストが鳴らす。揺れとフラッシュは time_ から決まる）
	if (!roarFired_ && time_ >= roarTime_) {
		roarFired_ = true;
		roarEvent_ = true;
	}
	// スタート演出と同じ長押しで飛ばす（案内のキーは最後に使った機器で引く）
	skip_->SetActionMap(actions);
	const bool skipHeld = actions && actions->IsPressed(static_cast<int>(Action::SkipIntro));
	if (skip_->Update(uiDt, skipHeld)) {
		Finish();
		return;
	}
	if (time_ >= duration_) {
		Finish();
	}
}

void BossIntroPart::Finish() {
	active_ = false;
	finishedEvent_ = true;
}

bool BossIntroPart::ConsumeRoar() {
	const bool fired = roarEvent_;
	roarEvent_ = false;
	return fired;
}

bool BossIntroPart::ConsumeFinished() {
	const bool fired = finishedEvent_;
	finishedEvent_ = false;
	return fired;
}

float BossIntroPart::ReturnBlend() const {
	return SmoothStep01(Progress(time_, returnStart_, duration_ - returnStart_));
}

float BossIntroPart::ShakeAmplitude() const {
	if (!roarFired_ || roarShakeTime_ <= kNearZero) {
		return 0.0f;
	}
	const float k = 1.0f - Progress(time_, roarTime_, roarShakeTime_);
	return roarShake_ * k * k;
}

void BossIntroPart::ComputeShot(Vector3& outEye, Vector3& outLook) const {
	// 戻り始めるまでに、低い所から上がりながら少し引き、横の回り込みを戻す
	const float rise = SmoothStep01(Progress(time_, 0.0f, returnStart_));
	const float dist = Lerp(shotDistanceStart_, shotDistanceEnd_, rise);
	const float height = Lerp(shotHeightStart_, shotHeightEnd_, rise);
	const float yaw = Lerp(shotYawStart_, shotYawEnd_, rise);
	const float c = std::cos(yaw);
	const float s = std::sin(yaw);
	const Vector3 dir{ shotDir_.x * c + shotDir_.z * s, 0.0f, -shotDir_.x * s + shotDir_.z * c };
	outEye = { bossCenter_.x + dir.x * dist, groundY_ + height, bossCenter_.z + dir.z * dist };
	outEye.y = (std::max)(outEye.y, groundY_ + minEyeAboveGround_);
	outLook = { bossCenter_.x, bossCenter_.y + lookUp_, bossCenter_.z };
}

void BossIntroPart::ApplyCamera(Camera& camera) const {
	if (!active_) {
		return;
	}
	// 呼ぶ時点のカメラ＝ボス戦の操作カメラ（④ の戻り先）
	const Vector3 playEye = camera.GetTranslate();
	const Vector3 playRot = camera.GetRotate();

	Vector3 shotEye, look;
	ComputeShot(shotEye, look);
	// 見上げる目からボスを見る向き（回転の決まり：pitch=下向き＋、yaw=atan2(x,z)）
	Vector3 d{ look.x - shotEye.x, look.y - shotEye.y, look.z - shotEye.z };
	const float dl = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
	float shotPitch = playRot.x;
	float shotYaw = playRot.y;
	if (dl > kLookDirEpsilon) {
		d = { d.x / dl, d.y / dl, d.z / dl };
		shotPitch = -std::asin((std::clamp)(d.y, -1.0f, 1.0f));
		shotYaw = std::atan2(d.x, d.z);
	}

	const float blend = ReturnBlend();
	Vector3 eye{ Lerp(shotEye.x, playEye.x, blend), Lerp(shotEye.y, playEye.y, blend), Lerp(shotEye.z, playEye.z, blend) };
	const Vector3 rot{ LerpAngle(shotPitch, playRot.x, blend), LerpAngle(shotYaw, playRot.y, blend), playRot.z * blend };

	// 咆哮の揺れ（戻るにつれて弱める）
	const float amp = ShakeAmplitude() * (1.0f - blend);
	if (amp > 0.0f) {
		eye.x += amp * std::sin(time_ * kShakeFreqX);
		eye.y += amp * std::sin(time_ * kShakeFreqY + kShakePhaseY);
		eye.z += amp * std::sin(time_ * kShakeFreqZ + kShakePhaseZ);
	}

	camera.SetTranslate(eye);
	camera.SetRotate(rot);
	camera.Update();
}

void BossIntroPart::DrawOverlay(float screenW, float screenH) const {
	if (!active_) {
		return;
	}
	TextRenderer* tr = TextRenderer::GetInstance();
	if (!tr->IsInitialized()) {
		return;
	}
	const float out = ReturnBlend();   // ④ で黒帯と名前が引く割合

	// 上下の黒帯（入る時も引く時も画面の外から）
	const float barIn = EaseOutCubic(Progress(time_, 0.0f, barInTime_));
	const float barH = screenH * barRatio_ * barIn * (1.0f - out);
	if (barH > 0.0f) {
		const Vector4 black{ 0.0f, 0.0f, 0.0f, 1.0f };
		tr->DrawRect({ 0.0f, 0.0f }, { screenW, barH }, black);
		tr->DrawRect({ 0.0f, screenH - barH }, { screenW, barH }, black);
	}

	// 咆哮の白いフラッシュ
	if (roarFired_ && flashTime_ > kNearZero) {
		const float flash = flashAlpha_ * (1.0f - Progress(time_, roarTime_, flashTime_));
		if (flash > 0.0f) {
			tr->DrawRect({ 0.0f, 0.0f }, { screenW, screenH }, { 1.0f, 1.0f, 1.0f, flash });
		}
	}

	// ボスの名前のカットイン（右から滑り込む・下に線が伸びる）
	if (time_ >= nameTime_) {
		const float slide = EaseOutCubic(Progress(time_, nameTime_, nameSlideTime_));
		const float alpha = slide * (1.0f - out);
		if (alpha > 0.0f) {
			const float x = screenW * nameAnchorX_ + nameSlideDist_ * (1.0f - slide);
			const float nameY = screenH * nameAnchorY_;
			const float epithetH = kGlyphHeight * epithetScale_;
			const float nameH = kGlyphHeight * nameScale_;
			tr->DrawText(bossEpithet_, { x, nameY - epithetH - kEpithetGap }, epithetScale_,
				WithAlpha(epithetColor_, alpha), nameOutline_, WithAlpha(outlineColor_, alpha));
			tr->DrawText(bossName_, { x, nameY }, nameScale_,
				WithAlpha(nameColor_, alpha), nameOutline_, WithAlpha(outlineColor_, alpha));
			const float grow = EaseOutCubic(Progress(time_, nameTime_, lineGrowTime_));
			const float lineW = tr->MeasureWidth(bossName_, nameScale_) * grow;
			if (lineW > 0.0f) {
				tr->DrawRect({ x, nameY + nameH + lineGap_ }, { lineW, lineHeight_ }, WithAlpha(lineColor_, alpha));
			}
		}
	}

	// スキップの表示（スタート演出と同じ右上の長押し）。帯の上に重ねる
	skip_->Draw(screenW, 1.0f - out);
}

bool BossIntroPart::OnImGui() {
	bool replay = false;
#ifdef _DEBUG
	ImGui::Text("Active: %s  t=%.2f", active_ ? "yes" : "no", time_);
	if (ImGui::Button("Replay")) {
		replay = true;
	}
	ImGui::SameLine();
	if (ImGui::Button("Save")) {
		Save();
	}
	ImGui::SameLine();
	if (ImGui::Button("Load")) {
		Load();
	}
	ImGui::TextDisabled("%s", kPath);
	if (ImGui::TreeNode("Timing")) {
		ImGui::DragFloat("Duration", &duration_, 0.05f, 0.5f, 10.0f, "%.2f");
		ImGui::DragFloat("Return Start", &returnStart_, 0.05f, 0.0f, 10.0f, "%.2f");
		ImGui::DragFloat("Roar Time", &roarTime_, 0.05f, 0.0f, 10.0f, "%.2f");
		ImGui::DragFloat("Name Time", &nameTime_, 0.05f, 0.0f, 10.0f, "%.2f");
		ImGui::TreePop();
	}
	if (ImGui::TreeNode("Camera")) {
		ImGui::DragFloat("Distance Start", &shotDistanceStart_, 0.1f, 1.0f, 40.0f, "%.1f");
		ImGui::DragFloat("Distance End", &shotDistanceEnd_, 0.1f, 1.0f, 40.0f, "%.1f");
		ImGui::DragFloat("Height Start", &shotHeightStart_, 0.05f, 0.0f, 20.0f, "%.2f");
		ImGui::DragFloat("Height End", &shotHeightEnd_, 0.05f, 0.0f, 20.0f, "%.2f");
		ImGui::DragFloat("Yaw Start", &shotYawStart_, 0.01f, -kPi, kPi, "%.2f");
		ImGui::DragFloat("Yaw End", &shotYawEnd_, 0.01f, -kPi, kPi, "%.2f");
		ImGui::DragFloat("Look Up", &lookUp_, 0.05f, -5.0f, 10.0f, "%.2f");
		ImGui::DragFloat("Min Eye Above Ground", &minEyeAboveGround_, 0.05f, 0.0f, 5.0f, "%.2f");
		ImGui::TreePop();
	}
	if (ImGui::TreeNode("Roar")) {
		ImGui::DragFloat("Shake", &roarShake_, 0.01f, 0.0f, 2.0f, "%.2f");
		ImGui::DragFloat("Shake Time", &roarShakeTime_, 0.05f, 0.0f, 4.0f, "%.2f");
		ImGui::DragFloat("Flash Alpha", &flashAlpha_, 0.01f, 0.0f, 1.0f, "%.2f");
		ImGui::DragFloat("Flash Time", &flashTime_, 0.01f, 0.0f, 2.0f, "%.2f");
		ImGui::TreePop();
	}
	if (ImGui::TreeNode("Letterbox")) {
		ImGui::DragFloat("Bar Ratio", &barRatio_, 0.005f, 0.0f, 0.4f, "%.3f");
		ImGui::DragFloat("Bar In Time", &barInTime_, 0.01f, 0.0f, 2.0f, "%.2f");
		ImGui::TreePop();
	}
	if (ImGui::TreeNode("Name Cut-in")) {
		char buf[kNameBufferSize];
		std::snprintf(buf, sizeof(buf), "%s", bossEpithet_.c_str());
		if (ImGui::InputText("Epithet", buf, sizeof(buf))) {
			bossEpithet_ = buf;
		}
		std::snprintf(buf, sizeof(buf), "%s", bossName_.c_str());
		if (ImGui::InputText("Name", buf, sizeof(buf))) {
			bossName_ = buf;
		}
		ImGui::DragFloat("Slide Time", &nameSlideTime_, 0.01f, 0.0f, 2.0f, "%.2f");
		ImGui::DragFloat("Slide Dist", &nameSlideDist_, 5.0f, 0.0f, 2000.0f, "%.0f");
		ImGui::DragFloat("Anchor X", &nameAnchorX_, 0.005f, 0.0f, 1.0f, "%.3f");
		ImGui::DragFloat("Anchor Y", &nameAnchorY_, 0.005f, 0.0f, 1.0f, "%.3f");
		ImGui::DragFloat("Epithet Scale", &epithetScale_, 0.05f, 0.1f, 4.0f, "%.2f");
		ImGui::DragFloat("Name Scale", &nameScale_, 0.05f, 0.1f, 8.0f, "%.2f");
		ImGui::DragFloat("Outline", &nameOutline_, 0.1f, 0.0f, 10.0f, "%.1f");
		ImGui::DragFloat("Line Height", &lineHeight_, 0.5f, 0.0f, 30.0f, "%.1f");
		ImGui::DragFloat("Line Gap", &lineGap_, 0.5f, 0.0f, 60.0f, "%.1f");
		ImGui::DragFloat("Line Grow Time", &lineGrowTime_, 0.01f, 0.0f, 2.0f, "%.2f");
		ImGui::ColorEdit4("Epithet Color", &epithetColor_.x);
		ImGui::ColorEdit4("Name Color", &nameColor_.x);
		ImGui::ColorEdit4("Outline Color", &outlineColor_.x);
		ImGui::ColorEdit4("Line Color", &lineColor_.x);
		ImGui::TreePop();
	}
#endif
	return replay;
}
