#include "LaunchTachometer.h"

#include "Hub/CockpitReveal.h"
#include "TextRenderer.h"
#include "InputAction.h"
#include "Config/GameActions.h"
#include "MathUtility.h"
#include "Json/JsonValue.h"
#include "Json/JsonTuningIO.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

#ifdef _DEBUG
#include "imgui.h"
#endif

using namespace ArcanaEngine;

namespace {
	// 点滅の明るさの真ん中
	constexpr float kBlinkMid = 0.75f;
	// 点滅の明るさの振れ幅
	constexpr float kBlinkAmplitude = 0.25f;
	// 座った目からタコメーターまでのずれの初期値 [m]
	constexpr Vector3 kDefaultOffsetFromEye = { 0.27f, -0.17f, 0.62f };
	// タコメーターの傾きの初期値 [度]
	constexpr Vector3 kDefaultRotationDegrees = { 10.0f, 18.0f, 0.0f };
	// タコメーターの幅の初期値 [m]
	constexpr float kDefaultWidth = 0.36f;
	// 三人称でタコメーターを置く画面の位置の初期値
	constexpr Vector2 kDefaultPanelScreenAnchor = { 0.62f, -0.5f };
	// 三人称でタコメーターを置くカメラからの距離の初期値 [m]
	constexpr float kDefaultPanelDistance = 3.0f;
	// 三人称でタコメーターに足す傾きの初期値 [度]
	constexpr Vector3 kDefaultPanelAngleOffsetDegrees = { 0.0f, 10.0f, 0.0f };
	// 三人称でのタコメーターの幅（画面に対する割合）の初期値
	constexpr float kDefaultPanelScreenWidth = 0.2f;
	// LED のセグメントの数の初期値
	constexpr int kDefaultSegmentCount = 36;
	// 弧の広がりの初期値 [度]
	constexpr float kDefaultSweepDegrees = 270.0f;
	// 黄色になる出力の初期値
	constexpr float kDefaultYellowFrom = 0.65f;
	// 地の赤
	constexpr float kBackgroundRed = 0.01f;
	// 地の緑
	constexpr float kBackgroundGreen = 0.05f;
	// 地の青
	constexpr float kBackgroundBlue = 0.03f;
	// 外の枠の太さ [px]
	constexpr float kFrameThickness = 1.5f;
	// THRUST の上端 [px]
	constexpr float kTitleY = 18.0f;
	// THRUST の文字の大きさ
	constexpr float kTitleScale = 1.1f;
	// 単位の文字の大きさ
	constexpr float kUnitLabelScale = 0.5f;
	// 単位の文字の上端 [px]
	constexpr float kUnitLabelY = 30.0f;
	// 真上の角度 [度]（弧はここを中心に左右へ広がる）
	constexpr float kArcUpDegrees = 90.0f;
	// LED のセグメントの最小の数
	constexpr int kMinSegments = 4;
	// 点いていないセグメントの不透明度
	constexpr float kUnlitSegmentAlpha = 0.35f;
	// 弧の外側の四角まで並べるための余裕 [px]
	constexpr float kArcLoopEpsilon = 0.1f;
	// 半径方向に並べた四角どうしのすき間 [px]
	constexpr float kBlockGap = 3.0f;
	// 目盛りの数字 1 あたりの回転数 [rpm]
	constexpr float kRpmPerScaleUnit = 1000.0f;
	// 目盛りの数字を置く間隔（2000 rpm ごと）
	constexpr int kScaleLabelStep = 2;
	// 目盛りの数字を弧の内側からどれだけ内に置くか [px]
	constexpr float kScaleLabelInset = 34.0f;
	// 目盛りの数字の大きさ
	constexpr float kScaleLabelScale = 0.55f;
	// 針が振り切れる出力の上限
	constexpr float kMaxNeedleValue = 1.05f;
	// 針の点を並べ始める半径 [px]
	constexpr float kNeedleStartRadius = 26.0f;
	// 針の点を弧の内側からどれだけ手前で止めるか [px]
	constexpr float kNeedleEndInset = 58.0f;
	// 針の点の間隔 [px]
	constexpr float kNeedleDotSpacing = 9.0f;
	// この半径より内側の針の点を大きくする [px]
	constexpr float kNeedleThickRadius = 60.0f;
	// 針の内側の点の大きさ [px]
	constexpr float kNeedleThickDotSize = 8.0f;
	// 針の外側の点の大きさ [px]
	constexpr float kNeedleThinDotSize = 6.0f;
	// 中心の軸の半分の大きさ [px]
	constexpr float kHubHalfSize = 14.0f;
	// 中心の軸の大きさ [px]
	constexpr float kHubSize = 28.0f;
	// 中心の軸・下の段の枠の太さ [px]
	constexpr float kThickFrameThickness = 2.0f;
	// 回転数の数字を中心からどれだけ下に置くか [px]
	constexpr float kRpmTextOffsetY = 52.0f;
	// 回転数の数字の大きさ
	constexpr float kRpmTextScale = 1.5f;
	// 回転数の数字と r/min の間 [px]
	constexpr float kRpmUnitGap = 2.0f;
	// r/min の文字の大きさ
	constexpr float kRpmUnitScale = 0.5f;
	// 割合を百分率にする倍率
	constexpr float kPercentScale = 100.0f;
	// 出力の百分率を中心からどれだけ上に置くか [px]
	constexpr float kPercentTextOffsetY = 96.0f;
	// 出力の百分率の文字の大きさ
	constexpr float kPercentTextScale = 0.8f;
	// 下の段の SPACE の案内の高さ [px]
	constexpr float kPromptBoxHeight = 64.0f;
	// STANDBY の枠の不透明度
	constexpr float kStandbyFrameAlpha = 0.8f;
	// HOLD [SPACE] がチカチカして出る長さ [秒]
	constexpr float kReadyFlickerSeconds = 0.3f;
	// HOLD [SPACE] の点滅の速さ [回/秒]
	constexpr float kReadyBlinkHz = 1.6f;
	// 下の段の文字の大きさ
	constexpr float kPromptTextScale = 1.1f;
	// 操作の案内を下の段からどれだけ上に置くか [px]
	constexpr float kHintOffsetY = 30.0f;
	// 操作の案内の文字の大きさ
	constexpr float kHintScale = 0.5f;
	// 操作の案内の不透明度
	constexpr float kHintAlpha = 0.8f;
	// 下の段の HOLD の文字（後ろに Launch のキーの札を並べる）
	constexpr const char* kHoldLabel = "HOLD";
	// 操作の案内のキーの後ろに続ける文
	constexpr const char* kHoldHintSuffix = " 長押しで出力を上げる";
	// HOLD とキーの札のあいだ [px]
	constexpr float kKeyBadgeGap = 14.0f;
	// キーの札の文字の左右の余白 [px]
	constexpr float kKeyBadgePaddingX = 12.0f;
	// キーの札を下の段の上下からどれだけ内側に置くか [px]
	constexpr float kKeyBadgeInsetY = 8.0f;

	// RenderTexture をモデルのテクスチャとして引く名前
	constexpr const char* kTextureName = "LaunchTachometer_RenderTexture";
	// ImGui に出す中身の絵の大きさ [px]
	constexpr Vector2 kImGuiPreviewSize = { 200.0f, 200.0f };

	constexpr float kGlyphHeight = 32.0f;   // 大きさ 1 の文字の高さ [px]
	constexpr float kPad = 28.0f;
	// 弧の中心と半径（RenderTexture のピクセル。y は下向き）
	constexpr float kCenterX = LaunchTachometer::kSize * 0.5f;
	constexpr float kCenterY = 300.0f;
	constexpr float kArcInner = 196.0f;
	constexpr float kArcOuter = 236.0f;
	constexpr float kBlock = 10.0f;

	constexpr Vector4 kInk = { 0.02f, 0.07f, 0.04f, 1.0f };

}

LaunchTachometer::LaunchTachometer()
	: CockpitScreenBoard(kSize, kSize, kTextureName, "LaunchTachometerBoard", "LaunchTachometerPanel", false) {
	ResetToDefaults();
}

LaunchTachometer::~LaunchTachometer() = default;

void LaunchTachometer::ResetToDefaults() {
	ResetCommonTuning(kDefaultOffsetFromEye, kDefaultRotationDegrees, kDefaultWidth, kDefaultPanelScreenAnchor,
		kDefaultPanelDistance, kDefaultPanelAngleOffsetDegrees, kDefaultPanelScreenWidth);
	segmentCount_ = kDefaultSegmentCount;
	sweepDegrees_ = kDefaultSweepDegrees;
	yellowFrom_ = kDefaultYellowFrom;
}

void LaunchTachometer::Initialize(Object3DManager* object3DManager, DirectXCore* dxCore, SRVManager* srvManager) {
	InitializeBoards(object3DManager, dxCore, srvManager);
}

void LaunchTachometer::SetState(float thrust, float rpm, float maxRpm, float redZone, Mode mode, float modeTime, float appearTime) {
	thrust_ = std::clamp(thrust, 0.0f, 1.0f);
	rpm_ = rpm;
	maxRpm_ = (std::max)(maxRpm, 1.0f);
	redZone_ = redZone;
	mode_ = mode;
	modeTime_ = modeTime;
	appearTime_ = appearTime;
}

// ---------------------------------------------------------------- 積む（RenderTexture のピクセル）

void LaunchTachometer::DrawContents() {
	alpha_ = CockpitReveal::Flicker(appearTime_, appearSeconds_);
	if (alpha_ <= 0.0f) {
		return;
	}
	const float right = kSize - kPad;

	// 地・枠・四隅の鉤（表示板と同じ）
	Rect(0.0f, 0.0f, kSize, kSize, { kBackgroundRed, kBackgroundGreen, kBackgroundBlue, backgroundAlpha_ });
	Frame(0.0f, 0.0f, kSize, kSize, kFrameThickness, dimGreen_);
	constexpr float kCorner = 26.0f;
	constexpr float kCornerThick = 4.0f;
	for (const float cx : { 0.0f, kSize - kCorner }) {
		for (const float cy : { 0.0f, kSize - kCornerThick }) Rect(cx, cy, kCorner, kCornerThick, green_);
	}
	for (const float cx : { 0.0f, kSize - kCornerThick }) {
		for (const float cy : { 0.0f, kSize - kCorner }) Rect(cx, cy, kCornerThick, kCorner, green_);
	}
	Text("THRUST", kPad, kTitleY, kTitleScale, green_);
	{
		const char* unit = "x1000 r/min";
		Text(unit, right - TextRenderer::GetInstance()->MeasureWidth(unit, kUnitLabelScale), kUnitLabelY, kUnitLabelScale, dimGreen_);
	}

	// 出力 v（0..1）の弧の角度：左下（225°）から右下（−45°）へ時計回り。画面の y は下向き
	const float startDeg = kArcUpDegrees + sweepDegrees_ * 0.5f;
	auto pointAt = [&](float v, float radius) {
		const float a = DegToRad(startDeg - sweepDegrees_ * v);
		return Vector2{ kCenterX + std::cos(a) * radius, kCenterY - std::sin(a) * radius };
	};
	auto zoneColor = [&](float v) -> const Vector4& {
		if (v >= redZone_) {
			return red_;
		}
		if (v >= yellowFrom_) {
			return yellow_;
		}
		return green_;
	};

	// LED のセグメント（1 つ＝半径方向に並べた小さい四角）。点いていないものは暗く
	const int segments = (std::max)(segmentCount_, kMinSegments);
	for (int i = 0; i < segments; ++i) {
		const float v = (static_cast<float>(i) + 0.5f) / static_cast<float>(segments);
		const bool lit = v <= thrust_ + 0.5f / static_cast<float>(segments) && thrust_ > 0.0f;
		const Vector4& zone = zoneColor(v);
		const Vector4 color = lit ? zone : WithAlpha(v >= redZone_ ? red_ : dimGreen_, kUnlitSegmentAlpha);
		for (float r = kArcInner; r <= kArcOuter + kArcLoopEpsilon; r += kBlock + kBlockGap) {
			const Vector2 p = pointAt(v, r);
			Rect(p.x - kBlock * 0.5f, p.y - kBlock * 0.5f, kBlock, kBlock, color);
		}
	}
	// 目盛りの数字（2000 rpm ごと）
	const int maxK = static_cast<int>(maxRpm_ / kRpmPerScaleUnit + 0.5f);
	for (int k = 0; k <= maxK; k += kScaleLabelStep) {
		const float v = static_cast<float>(k) * kRpmPerScaleUnit / maxRpm_;
		const Vector2 p = pointAt(v, kArcInner - kScaleLabelInset);
		char label[8];
		std::snprintf(label, sizeof(label), "%d", k);
		TextCentered(label, p.x, p.y - kGlyphHeight * kScaleLabelScale * 0.5f, kScaleLabelScale, v >= redZone_ ? red_ : dimGreen_);
	}

	// 針（点を並べる）と中心の軸
	{
		const float v = std::clamp(rpm_ / maxRpm_, 0.0f, kMaxNeedleValue);
		const Vector4 needle = v >= redZone_ ? red_ : Vector4{ 1.0f, 1.0f, 1.0f, 1.0f };
		for (float r = kNeedleStartRadius; r <= kArcInner - kNeedleEndInset; r += kNeedleDotSpacing) {
			const Vector2 p = pointAt(v, r);
			const float s = r < kNeedleThickRadius ? kNeedleThickDotSize : kNeedleThinDotSize;
			Rect(p.x - s * 0.5f, p.y - s * 0.5f, s, s, needle);
		}
		Rect(kCenterX - kHubHalfSize, kCenterY - kHubHalfSize, kHubSize, kHubSize, dimGreen_);
		Frame(kCenterX - kHubHalfSize, kCenterY - kHubHalfSize, kHubSize, kHubSize, kThickFrameThickness, green_);
	}

	// 数字：回転数と出力
	{
		char rpm[16];
		std::snprintf(rpm, sizeof(rpm), "%5.0f", rpm_);
		const Vector4& col = thrust_ >= redZone_ ? red_ : green_;
		TextCentered(rpm, kCenterX, kCenterY + kRpmTextOffsetY, kRpmTextScale, col);
		TextCentered("r/min", kCenterX, kCenterY + kRpmTextOffsetY + kGlyphHeight * kRpmTextScale + kRpmUnitGap, kRpmUnitScale, dimGreen_);
		char percent[8];
		std::snprintf(percent, sizeof(percent), "%3d%%", static_cast<int>(thrust_ * kPercentScale + 0.5f));
		TextCentered(percent, kCenterX, kCenterY - kPercentTextOffsetY, kPercentTextScale, col);
	}

	// 下の段：SPACE の案内
	const float boxW = kSize - kPad * 2.0f;
	const float boxH = kPromptBoxHeight;
	const float boxY = kSize - kPad - boxH;
	switch (mode_) {
	case Mode::kStandby: {
		Frame(kPad, boxY, boxW, boxH, kThickFrameThickness, WithAlpha(dimGreen_, kStandbyFrameAlpha));
		TextCentered("STANDBY", kCenterX, boxY + (boxH - kGlyphHeight * 1.0f) * 0.5f, 1.0f, dimGreen_);
		break;
	}
	case Mode::kReady: {
		// 充電が済んだらチラついて出る。押している間は点滅を止める
		const float on = CockpitReveal::Flicker(modeTime_, kReadyFlickerSeconds);
		const float blink = thrust_ > 0.0f ? 1.0f : CosineWave(time_, kReadyBlinkHz, kBlinkMid, kBlinkAmplitude);
		Rect(kPad, boxY, boxW, boxH, WithAlpha(yellow_, on * blink));
		// Launch に割り当てたキー（最後に使った機器）。パッドの A/B/X/Y はボタンの色、それ以外は黄
		const InputPromptLabel key = actions_ ? actions_->GetActionPrompt(static_cast<int>(Action::kLaunch)) : InputPromptLabel{};
		const Vector4 keyColor = key.hasColor ? key.color : yellow_;
		// HOLD と、キーを入れた暗い札を中央にそろえて並べる（黄地の上でもボタンの色が読めるように）
		TextRenderer* tr = TextRenderer::GetInstance();
		const float holdW = tr->MeasureWidth(kHoldLabel, kPromptTextScale);
		const float badgeW = tr->MeasureWidth(key.text, kPromptTextScale) + kKeyBadgePaddingX * 2.0f;
		const float left = kCenterX - (holdW + kKeyBadgeGap + badgeW) * 0.5f;
		const float textY = boxY + (boxH - kGlyphHeight * kPromptTextScale) * 0.5f;
		Text(kHoldLabel, left, textY, kPromptTextScale, WithAlpha(kInk, on));
		const float badgeX = left + holdW + kKeyBadgeGap;
		Rect(badgeX, boxY + kKeyBadgeInsetY, badgeW, boxH - kKeyBadgeInsetY * 2.0f, WithAlpha(kInk, on));
		Text(key.text, badgeX + kKeyBadgePaddingX, textY, kPromptTextScale, WithAlpha(keyColor, on));
		// 操作の案内：キーの名前だけボタンの色にする
		const float hintY = boxY - kHintOffsetY;
		const Vector4 hintKeyColor = key.hasColor ? key.color : green_;
		Text(key.text, kPad, hintY, kHintScale, WithAlpha(hintKeyColor, on * kHintAlpha));
		Text(kHoldHintSuffix, kPad + tr->MeasureWidth(key.text, kHintScale), hintY, kHintScale, WithAlpha(green_, on * kHintAlpha));
		break;
	}
	case Mode::kLaunch: {
		Rect(kPad, boxY, boxW, boxH, red_);
		TextCentered("LAUNCH", kCenterX, boxY + (boxH - kGlyphHeight * kPromptTextScale) * 0.5f, kPromptTextScale, kInk);
		break;
	}
	}
}

// ---------------------------------------------------------------- 調整値

template <class Self, class Visitor>
void LaunchTachometer::VisitTuning(Self& self, const Visitor& v) {
	VisitPlacementTuning(self, v);
	v("segmentCount", self.segmentCount_);
	v("sweepDegrees", self.sweepDegrees_);
	v("yellowFrom", self.yellowFrom_);
	VisitColorTuning(self, v);
}

void LaunchTachometer::LoadTuning(const JsonValue& node) {
	if (!node.IsObject()) {
		return;
	}
	VisitTuning(*this, JsonTuning::Reader(node));
}

void LaunchTachometer::SaveTuning(JsonValue& node) const {
	node = JsonValue::MakeObject();
	VisitTuning(*this, JsonTuning::Writer(node));
}

void LaunchTachometer::OnImGui() {
#ifdef _DEBUG
	if (ImGui::Button("Reset To Defaults##tacho")) {
		ResetToDefaults();
	}
	OnImGuiPlacement("##tacho", "1st person (floating board, right of the check panel)", "3rd person (screen bottom right)");
	ImGui::SliderInt("Segments##tacho", &segmentCount_, 4, 80);
	ImGui::DragFloat("Sweep (deg)##tacho", &sweepDegrees_, 1.0f, 60.0f, 340.0f);
	ImGui::SliderFloat("Yellow From##tacho", &yellowFrom_, 0.0f, 1.0f);
	OnImGuiColorsAndPreview("##tacho", kImGuiPreviewSize);
#endif // _DEBUG
}
