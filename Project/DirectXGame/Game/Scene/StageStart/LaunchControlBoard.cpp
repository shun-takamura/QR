#include "LaunchControlBoard.h"

#include "LaunchChecklist.h"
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
#include <string>

#ifdef _DEBUG
#include "imgui.h"
#endif

using namespace ArcanaEngine;

namespace {
	/// <summary>発進の表示板の細かい配置（板の座標 [px]）・文字の大きさ・点滅（StagePlay.json の stageStart.board.layout）</summary>
	struct LaunchBoardLayout {
		float blinkMid = 0.75f; // 点滅の明るさの真ん中
		float blinkAmplitude = 0.25f; // 点滅の明るさの振れ幅
		float clearFlickerSeconds = 0.25f; // CLEAR がチカチカして出る長さ [秒]
		float checkBlinkHz = 1.2f; // CHECK の点滅の速さ [回/秒]
		float thickFrameThickness = 2.0f; // 状態の箱・ランプの太い枠の太さ [px]
		float backgroundRed = 0.01f; // 地の赤
		float backgroundGreen = 0.05f; // 地の緑
		float backgroundBlue = 0.03f; // 地の青
		float thinFrameThickness = 1.5f; // 外の枠・キーの枠・点線の細い線の太さ [px]
		float titleY = 22.0f; // LAUNCH CONTROL の上端 [px]
		float tagScale = 0.5f; // 右上の札の文字の大きさ
		float tagY = 44.0f; // 右上の札の上端 [px]
		float headerBarY = 84.0f; // 見出しの下の黄色い帯の上端 [px]
		float headerBarWidth = 150.0f; // 見出しの下の黄色い帯の幅 [px]
		float headerBarHeight = 6.0f; // 見出しの下の黄色い帯の高さ [px]
		float headerLineOffsetX = 160.0f; // 見出しの下の緑の線の左端（余白から）[px]
		float headerLineY = 86.0f; // 見出しの下の緑の線の上端 [px]
		float headerLineThickness = 2.0f; // 見出しの下の緑の線の太さ [px]
		float rowIndexOffsetY = 14.0f; // 行の番号を行の上からどれだけ下に置くか [px]
		float rowIndexScale = 0.6f; // 行の番号の文字の大きさ
		float rowLabelOffsetX = 50.0f; // 項目名・説明を余白からどれだけ右に置くか [px]
		float rowLabelOffsetY = 6.0f; // 項目名を行の上からどれだけ下に置くか [px]
		float rowHelpGap = 8.0f; // 項目名と説明の間 [px]
		float rowHelpScale = 0.55f; // 説明の文字の大きさ
		float rowHelpMix = 0.4f; // 説明の色を暗い緑から緑へ寄せる割合
		float dashPitch = 14.0f; // 行の区切りの点線の間隔 [px]
		float rowSeparatorInset = 4.0f; // 行の区切りを行の下端からどれだけ上に置くか [px]
		float dashLength = 7.0f; // 行の区切りの点線の 1 つの長さ [px]
		float keyHintScale = 0.55f; // キーの案内の文字の大きさの既定
		float keyHintPaddingX = 20.0f; // キーの案内の枠の幅に足す左右の余白の合計 [px]
		float keyHintPaddingY = 12.0f; // キーの案内の枠の高さに足す上下の余白の合計 [px]
		float keyHintTextOffsetX = 10.0f; // キーの案内の文字を枠の左からどれだけ右に置くか [px]
		float keyHintTextOffsetY = 6.0f; // キーの案内の文字を枠の上からどれだけ下に置くか [px]
		float cableFlowSpeed = 2.0f; // 給電ワイヤーのランプが流れる速さ [周期/秒]
		float cableLampPhaseStep = 0.25f; // 隣のランプとの流れのずれ
		float cableFlowPeriod = 1.5f; // 給電ワイヤーのランプの流れの周期
		float cableLampPitch = 34.0f; // 給電ワイヤーのランプの間隔 [px]
		float cableLampOffsetY = 40.0f; // 給電ワイヤーのランプを行の上からどれだけ下に置くか [px]
		float cableLampWidth = 24.0f; // 給電ワイヤーのランプの幅 [px]
		float cableLampHeight = 16.0f; // 給電ワイヤーのランプの高さ [px]
		float cableLampOnPhase = 0.5f; // 流れの周期のうちランプが点いている所
		float cableLampOffAlpha = 0.35f; // 消えているランプの不透明度
		float aimHintOffsetY = 8.0f; // MOUSE の案内を行の上からどれだけ下に置くか [px]
		float aimBarWidth = 240.0f; // 照準のゲージの幅 [px]
		float aimBarOffsetY = 62.0f; // 照準のゲージの枠を行の上からどれだけ下に置くか [px]
		float aimBarHeight = 16.0f; // 照準のゲージの枠の高さ [px]
		float aimFillInset = 3.0f; // 照準のゲージの中身の左の余白 [px]
		float aimFillOffsetY = 65.0f; // 照準のゲージの中身を行の上からどれだけ下に置くか [px]
		float aimFillWidthTrim = 6.0f; // 照準のゲージの中身を枠の幅から縮める量（左右の余白の合計）[px]
		float aimFillHeight = 10.0f; // 照準のゲージの中身の高さ [px]
		float thrusterLampPitch = 60.0f; // スラスターのランプの間隔 [px]
		float lampOffsetY = 26.0f; // スラスター・射撃のランプを行の上からどれだけ下に置くか [px]
		float thrusterLampSize = 48.0f; // スラスターのランプの一辺 [px]
		float thrusterLampTextX = 24.0f; // スラスターのランプの文字の中心（ランプの左から）[px]
		float thrusterLampTextY = 8.0f; // スラスターのランプの文字の上端（ランプの上から）[px]
		float thrusterDoneAlpha = 0.25f; // 済んだスラスターのランプの塗りの不透明度
		float shotLampGap = 16.0f; // L-CLICK と射撃のランプの間 [px]
		float shotLampSpacing = 8.0f; // 射撃のランプどうしのすき間 [px]
		float footerTextOffsetY = 18.0f; // 下の段の文字を下の段の上からどれだけ下に置くか [px]
		float footerSubLineGap = 6.0f; // SYSTEM CHECK と LAUNCH UNABLE の間 [px]
		float footerSubScale = 0.6f; // 下の段の 2 行目の文字の大きさ
		float footerFlickerSeconds = 0.3f; // 下の段がチカチカして出る長さ [秒]
		float courseClearOffsetY = 10.0f; // COURSE CLEAR を下の段の上からどれだけ下に置くか [px]
		float courseClearScale = 1.15f; // COURSE CLEAR の文字の大きさ（下の段の文字に対する倍率）
		float dotsPerSecond = 4.0f; // 流れる点が 1 秒に増える数
		float dotCycle = 4.0f; // 流れる点の数の周期（0〜3 個）
		float powerUpOffsetX = 170.0f; // POWER-UP の行を中央からどれだけ左に置くか [px]
		float powerUpGap = 8.0f; // COURSE CLEAR と POWER-UP の間 [px]
		float footerBoxInsetY = 8.0f; // 下の段の箱の上の余白 [px]
		float footerBoxHeightTrim = 16.0f; // 下の段の箱を下の段の高さから縮める量（上下の余白の合計）[px]
		float readyBoxAlpha = 0.9f; // LAUNCH READY の箱の不透明度
		float chargeBoxGap = 20.0f; // LAUNCH READY の箱と充電の箱の間 [px]
		float chargeTextScale = 0.9f; // 充電の箱の文字の大きさ（下の段の文字に対する倍率）
		float chargeBlinkHz = 1.6f; // CHARGING の点滅の速さ [回/秒]
		float pad = 40.0f; // 板の座標の割り付け 左右の余白
		float rowTop = 118.0f; // 1 行目の上
		float rowHeight = 112.0f;
		float footerGap = 10.0f; // 4 行目の下から下の段まで [px]
		float widgetX = 440.0f; // 行の真ん中（キーの表示・ゲージ・ランプ）
		float statusW = 200.0f; // 行の右の CLEAR の箱
		float statusH = 60.0f;
		float titleSize = 1.65f; // 主な文字の大きさ（2026-10-19 ユーザー指示で少し大きく） LAUNCH CONTROL
		float labelSize = 1.15f; // 項目名
		float statusSize = 1.15f; // 右の箱（ON-LINE / CHECK / CLEAR）
		float footerSize = 1.4f; // 下の段（SYSTEM CHECK など）
		Vector4 ink{ 0.02f, 0.07f, 0.04f, 1.0f }; // 白地・黄地の上の文字
		float corner = 26.0f;
		float cornerThick = 4.0f;
		float hintSize = 0.8f; // キーを大きくし、撃った数のランプはその右に横に並べる（2026-10-19 ユーザー：縦に並べると小さくて読めない）

		/// <summary>キーと変数の一覧（JsonTuning::Load / Save に通す）</summary>
		/// <param name="v">JsonTuning::Reader か Writer</param>
		template <class Visitor>
		void Visit(Visitor& v) {
			v("blinkMid", blinkMid);
			v("blinkAmplitude", blinkAmplitude);
			v("clearFlickerSeconds", clearFlickerSeconds);
			v("checkBlinkHz", checkBlinkHz);
			v("thickFrameThickness", thickFrameThickness);
			v("backgroundRed", backgroundRed);
			v("backgroundGreen", backgroundGreen);
			v("backgroundBlue", backgroundBlue);
			v("thinFrameThickness", thinFrameThickness);
			v("titleY", titleY);
			v("tagScale", tagScale);
			v("tagY", tagY);
			v("headerBarY", headerBarY);
			v("headerBarWidth", headerBarWidth);
			v("headerBarHeight", headerBarHeight);
			v("headerLineOffsetX", headerLineOffsetX);
			v("headerLineY", headerLineY);
			v("headerLineThickness", headerLineThickness);
			v("rowIndexOffsetY", rowIndexOffsetY);
			v("rowIndexScale", rowIndexScale);
			v("rowLabelOffsetX", rowLabelOffsetX);
			v("rowLabelOffsetY", rowLabelOffsetY);
			v("rowHelpGap", rowHelpGap);
			v("rowHelpScale", rowHelpScale);
			v("rowHelpMix", rowHelpMix);
			v("dashPitch", dashPitch);
			v("rowSeparatorInset", rowSeparatorInset);
			v("dashLength", dashLength);
			v("keyHintScale", keyHintScale);
			v("keyHintPaddingX", keyHintPaddingX);
			v("keyHintPaddingY", keyHintPaddingY);
			v("keyHintTextOffsetX", keyHintTextOffsetX);
			v("keyHintTextOffsetY", keyHintTextOffsetY);
			v("cableFlowSpeed", cableFlowSpeed);
			v("cableLampPhaseStep", cableLampPhaseStep);
			v("cableFlowPeriod", cableFlowPeriod);
			v("cableLampPitch", cableLampPitch);
			v("cableLampOffsetY", cableLampOffsetY);
			v("cableLampWidth", cableLampWidth);
			v("cableLampHeight", cableLampHeight);
			v("cableLampOnPhase", cableLampOnPhase);
			v("cableLampOffAlpha", cableLampOffAlpha);
			v("aimHintOffsetY", aimHintOffsetY);
			v("aimBarWidth", aimBarWidth);
			v("aimBarOffsetY", aimBarOffsetY);
			v("aimBarHeight", aimBarHeight);
			v("aimFillInset", aimFillInset);
			v("aimFillOffsetY", aimFillOffsetY);
			v("aimFillWidthTrim", aimFillWidthTrim);
			v("aimFillHeight", aimFillHeight);
			v("thrusterLampPitch", thrusterLampPitch);
			v("lampOffsetY", lampOffsetY);
			v("thrusterLampSize", thrusterLampSize);
			v("thrusterLampTextX", thrusterLampTextX);
			v("thrusterLampTextY", thrusterLampTextY);
			v("thrusterDoneAlpha", thrusterDoneAlpha);
			v("shotLampGap", shotLampGap);
			v("shotLampSpacing", shotLampSpacing);
			v("footerTextOffsetY", footerTextOffsetY);
			v("footerSubLineGap", footerSubLineGap);
			v("footerSubScale", footerSubScale);
			v("footerFlickerSeconds", footerFlickerSeconds);
			v("courseClearOffsetY", courseClearOffsetY);
			v("courseClearScale", courseClearScale);
			v("dotsPerSecond", dotsPerSecond);
			v("dotCycle", dotCycle);
			v("powerUpOffsetX", powerUpOffsetX);
			v("powerUpGap", powerUpGap);
			v("footerBoxInsetY", footerBoxInsetY);
			v("footerBoxHeightTrim", footerBoxHeightTrim);
			v("readyBoxAlpha", readyBoxAlpha);
			v("chargeBoxGap", chargeBoxGap);
			v("chargeTextScale", chargeTextScale);
			v("chargeBlinkHz", chargeBlinkHz);
			v("pad", pad);
			v("rowTop", rowTop);
			v("rowHeight", rowHeight);
			v("footerGap", footerGap);
			v("widgetX", widgetX);
			v("statusW", statusW);
			v("statusH", statusH);
			v("titleSize", titleSize);
			v("labelSize", labelSize);
			v("statusSize", statusSize);
			v("footerSize", footerSize);
			v("ink", ink);
			v("corner", corner);
			v("cornerThick", cornerThick);
			v("hintSize", hintSize);
		}
	};

	// 今の細かい配置（LoadTuning で StagePlay.json の stageStart.board.layout から読む）
	LaunchBoardLayout gLaunchBoardLayout;
	// 下の段より上にある行の数（照準・スラスター・武装・ケーブル）
	constexpr float kFooterRowCount = 4.0f;

	// 照準の行の説明とキーの枠（キーボード・マウス / パッド）
	constexpr const char* kAimHelpKeyboard = "マウスで照準を動かす";
	constexpr const char* kAimHelpGamepad = "右スティックで照準を動かす";
	constexpr const char* kAimKeyKeyboard = "MOUSE";
	constexpr const char* kAimKeyGamepad = "R STICK";
	// スラスターの行の説明（キーボード・マウス / パッド）
	constexpr const char* kThrusterHelpKeyboard = "W A S D で 4 方向";
	constexpr const char* kThrusterHelpGamepad = "左スティックで 4 方向";
	// スラスターの 4 つのランプの文字（前・左・後ろ・右の順。LaunchChecklist の向きの順）
	constexpr const char* kThrusterLampsKeyboard[LaunchChecklist::kThrusterDirCount] = { "W", "A", "S", "D" };
	constexpr const char* kThrusterLampsGamepad[LaunchChecklist::kThrusterDirCount] = { "↑", "←", "↓", "→" };
	// 武装の行の説明（射撃のキーの名前の後ろに続ける）
	constexpr const char* kWeaponHelpSuffix = " で射撃";

	// 座った目から表示板までのずれの初期値 [m]
	constexpr Vector3 kDefaultOffsetFromEye = { -0.24f, -0.15f, 0.62f };
	// 表示板の傾きの初期値 [度]
	constexpr Vector3 kDefaultRotationDegrees = { 10.0f, -14.0f, 0.0f };
	// 表示板の幅の初期値 [m]
	constexpr float kDefaultWidth = 0.62f;
	// 三人称で表示板を置く画面の位置の初期値
	constexpr Vector2 kDefaultPanelScreenAnchor = { -0.36f, 0.40f };
	// 三人称で表示板を置くカメラからの距離の初期値 [m]
	constexpr float kDefaultPanelDistance = 20.0f;
	// 三人称で表示板に足す傾きの初期値 [度]
	constexpr Vector3 kDefaultPanelAngleOffsetDegrees = { 0.0f, -10.0f, 0.0f };
	// 三人称での表示板の幅（画面に対する割合）の初期値
	constexpr float kDefaultPanelScreenWidth = 0.385f;
	// 給電ワイヤーの流れるランプの数
	constexpr int kCableLampCount = 6;

	// RenderTexture をモデルのテクスチャとして引く名前
	constexpr const char* kTextureName = "LaunchControlBoard_RenderTexture";
	// ImGui に出す中身の絵の大きさ [px]
	constexpr Vector2 kImGuiPreviewSize = { 256.0f, 180.0f };

	constexpr float kGlyphHeight = 32.0f;  // 大きさ 1 の文字の高さ [px]（TextRenderer の pixelHeight）

}

LaunchControlBoard::LaunchControlBoard()
	: CockpitScreenBoard(kWidth, kHeight, kTextureName, "LaunchControlBoard", "LaunchControlPanel", true) {
	ResetToDefaults();
}

LaunchControlBoard::~LaunchControlBoard() = default;

void LaunchControlBoard::ResetToDefaults() {
	ResetCommonTuning(kDefaultOffsetFromEye, kDefaultRotationDegrees, kDefaultWidth, kDefaultPanelScreenAnchor,
		kDefaultPanelDistance, kDefaultPanelAngleOffsetDegrees, kDefaultPanelScreenWidth);
}

void LaunchControlBoard::Initialize(Object3DManager* object3DManager, DirectXCore* dxCore, SRVManager* srvManager) {
	InitializeBoards(object3DManager, dxCore, srvManager);
	checklist_ = nullptr;
}

void LaunchControlBoard::SetState(const LaunchChecklist* checklist, Status status, float statusTime, float appearTime,
	bool cablePurged) {
	checklist_ = checklist;
	status_ = status;
	statusTime_ = statusTime;
	appearTime_ = appearTime;
	cablePurged_ = cablePurged;
}

// ---------------------------------------------------------------- 積む（RenderTexture のピクセル）

void LaunchControlBoard::DrawStatusBox(float x, float y, float w, float h, bool cleared, float sinceCleared) {
	// CLEAR になった瞬間は蛍光灯のようにチラついて白地に変わる
	const float on = cleared ? CockpitReveal::Flicker(sinceCleared, gLaunchBoardLayout.clearFlickerSeconds) : 0.0f;
	if (on > 0.0f) {
		Rect(x, y, w, h, WithAlpha({ 1.0f, 1.0f, 1.0f, 1.0f }, on));
		TextCentered("CLEAR", x + w * 0.5f, y + (h - kGlyphHeight * gLaunchBoardLayout.statusSize) * 0.5f, gLaunchBoardLayout.statusSize, WithAlpha(gLaunchBoardLayout.ink, on));
	}
	if (on < 1.0f) {
		const float blink = CosineWave(time_, gLaunchBoardLayout.checkBlinkHz, gLaunchBoardLayout.blinkMid, gLaunchBoardLayout.blinkAmplitude) * (1.0f - on);
		Frame(x, y, w, h, gLaunchBoardLayout.thickFrameThickness, WithAlpha(red_, blink));
		TextCentered("CHECK", x + w * 0.5f, y + (h - kGlyphHeight * gLaunchBoardLayout.statusSize) * 0.5f, gLaunchBoardLayout.statusSize, WithAlpha(red_, blink));
	}
}

namespace {
	/// <summary>右の余白の内側の端 [px]</summary>
	/// <returns>x [px]</returns>
	float RightEdge() {
		return LaunchControlBoard::kWidth - gLaunchBoardLayout.pad;
	}
	/// <summary>行の上端 [px]</summary>
	/// <param name="row">行の番号（0 から）</param>
	/// <returns>y [px]</returns>
	// 表示板の行の番号（0 行目＝給電ワイヤー、その下にチェックの項目を Item の順に並べる）
	constexpr int kCableRow = 0;
	constexpr int kAimRow = static_cast<int>(LaunchChecklist::Item::kAim) + 1;
	constexpr int kThrusterRow = static_cast<int>(LaunchChecklist::Item::kThruster) + 1;
	constexpr int kWeaponRow = static_cast<int>(LaunchChecklist::Item::kWeapon) + 1;

	float RowY(int row) {
		return gLaunchBoardLayout.rowTop + gLaunchBoardLayout.rowHeight * static_cast<float>(row);
	}
	/// <summary>行の右の状態の枠の左端 [px]</summary>
	/// <returns>x [px]</returns>
	float StatusX() {
		return RightEdge() - gLaunchBoardLayout.statusW;
	}
	/// <summary>行の右の状態の枠の上端 [px]（行の中で上下の真ん中）</summary>
	/// <param name="row">行の番号（0 から）</param>
	/// <returns>y [px]</returns>
	float StatusY(int row) {
		return RowY(row) + (gLaunchBoardLayout.rowHeight - gLaunchBoardLayout.rowSeparatorInset - gLaunchBoardLayout.statusH) * 0.5f;
	}
}

void LaunchControlBoard::DrawContents() {
	if (!checklist_) {
		return;
	}
	alpha_ = CockpitReveal::Flicker(appearTime_, appearSeconds_);
	if (alpha_ <= 0.0f) {
		return;
	}

	DrawFrameAndHeader();

	// 案内は最後に使った機器に合わせる（照準とスラスターは軸の入力で割り当ての表示名が無いので、機器で文を選ぶ）
	const bool gamepad = actions_ && actions_->GetLastDevice() == InputDeviceKind::kGamepad;
	DrawCableRow();
	DrawAimRow(gamepad);
	DrawThrusterRow(gamepad);
	DrawWeaponRow();
	DrawFooter();
}

void LaunchControlBoard::DrawFrameAndHeader() {
	const float right = RightEdge();
	// 地・枠・四隅の鉤
	Rect(0.0f, 0.0f, kWidth, kHeight, { gLaunchBoardLayout.backgroundRed, gLaunchBoardLayout.backgroundGreen, gLaunchBoardLayout.backgroundBlue, backgroundAlpha_ });
	Frame(0.0f, 0.0f, kWidth, kHeight, gLaunchBoardLayout.thinFrameThickness, dimGreen_);
	for (const float cx : { 0.0f, kWidth - gLaunchBoardLayout.corner }) {
		for (const float cy : { 0.0f, kHeight - gLaunchBoardLayout.cornerThick }) Rect(cx, cy, gLaunchBoardLayout.corner, gLaunchBoardLayout.cornerThick, green_);
	}
	for (const float cx : { 0.0f, kWidth - gLaunchBoardLayout.cornerThick }) {
		for (const float cy : { 0.0f, kHeight - gLaunchBoardLayout.corner }) Rect(cx, cy, gLaunchBoardLayout.cornerThick, gLaunchBoardLayout.corner, green_);
	}

	// 見出し
	Text("LAUNCH CONTROL", gLaunchBoardLayout.pad, gLaunchBoardLayout.titleY, gLaunchBoardLayout.titleSize, green_);
	const char* tag = "CATAPULT-01 // SORTIE";
	const float tagW = TextRenderer::GetInstance()->MeasureWidth(tag, gLaunchBoardLayout.tagScale);
	Text(tag, right - tagW, gLaunchBoardLayout.tagY, gLaunchBoardLayout.tagScale, dimGreen_);
	Rect(gLaunchBoardLayout.pad, gLaunchBoardLayout.headerBarY, gLaunchBoardLayout.headerBarWidth, gLaunchBoardLayout.headerBarHeight, yellow_);
	Rect(gLaunchBoardLayout.pad + gLaunchBoardLayout.headerLineOffsetX, gLaunchBoardLayout.headerLineY, right - gLaunchBoardLayout.pad - gLaunchBoardLayout.headerLineOffsetX, gLaunchBoardLayout.headerLineThickness, green_);
}

void LaunchControlBoard::DrawRowFrame(int row, const char* index, const char* label, const char* help) {
	const float right = RightEdge();
	const float y = RowY(row);
	Text(index, gLaunchBoardLayout.pad, y + gLaunchBoardLayout.rowIndexOffsetY, gLaunchBoardLayout.rowIndexScale, dimGreen_);
	Text(label, gLaunchBoardLayout.pad + gLaunchBoardLayout.rowLabelOffsetX, y + gLaunchBoardLayout.rowLabelOffsetY, gLaunchBoardLayout.labelSize, green_);
	Text(help, gLaunchBoardLayout.pad + gLaunchBoardLayout.rowLabelOffsetX, y + gLaunchBoardLayout.rowLabelOffsetY + kGlyphHeight * gLaunchBoardLayout.labelSize + gLaunchBoardLayout.rowHelpGap, gLaunchBoardLayout.rowHelpScale, Lerp(dimGreen_, green_, gLaunchBoardLayout.rowHelpMix));
	// 行の区切り（点線）
	for (float x = gLaunchBoardLayout.pad; x < right; x += gLaunchBoardLayout.dashPitch) Rect(x, y + gLaunchBoardLayout.rowHeight - gLaunchBoardLayout.rowSeparatorInset, gLaunchBoardLayout.dashLength, gLaunchBoardLayout.thinFrameThickness, dimGreen_);
}

float LaunchControlBoard::DrawKeyHint(std::string_view key, float x, float y, float size, const Vector4* textColor) {
	const float w = TextRenderer::GetInstance()->MeasureWidth(key, size) + gLaunchBoardLayout.keyHintPaddingX;
	const float h = kGlyphHeight * size + gLaunchBoardLayout.keyHintPaddingY;
	Frame(x, y, w, h, gLaunchBoardLayout.thinFrameThickness, yellow_);
	Text(key, x + gLaunchBoardLayout.keyHintTextOffsetX, y + gLaunchBoardLayout.keyHintTextOffsetY, size, textColor ? *textColor : yellow_);
	return w;
}

void LaunchControlBoard::DrawCableRow() {
	const float statusX = StatusX();
	// 0. 給電ワイヤー（操作しない。黄の ON-LINE、切り離しで赤の PURGE）
	const float y = RowY(kCableRow);
	DrawRowFrame(kCableRow, "00", "POWER CABLE", "給電ワイヤー 接続中");
	for (int i = 0; i < kCableLampCount; ++i) {
		const float phase = std::fmod(time_ * gLaunchBoardLayout.cableFlowSpeed + static_cast<float>(i) * gLaunchBoardLayout.cableLampPhaseStep, gLaunchBoardLayout.cableFlowPeriod);
		Rect(gLaunchBoardLayout.widgetX + static_cast<float>(i) * gLaunchBoardLayout.cableLampPitch, y + gLaunchBoardLayout.cableLampOffsetY, gLaunchBoardLayout.cableLampWidth, gLaunchBoardLayout.cableLampHeight,
			WithAlpha(cablePurged_ ? red_ : yellow_, phase < gLaunchBoardLayout.cableLampOnPhase && !cablePurged_ ? 1.0f : gLaunchBoardLayout.cableLampOffAlpha));
	}
	const Vector4& col = cablePurged_ ? red_ : yellow_;
	const float sy = StatusY(kCableRow);
	Frame(statusX, sy, gLaunchBoardLayout.statusW, gLaunchBoardLayout.statusH, gLaunchBoardLayout.thickFrameThickness, col);
	TextCentered(cablePurged_ ? "PURGE" : "ON-LINE", statusX + gLaunchBoardLayout.statusW * 0.5f, sy + (gLaunchBoardLayout.statusH - kGlyphHeight * gLaunchBoardLayout.statusSize) * 0.5f,
		gLaunchBoardLayout.statusSize, col);
}

void LaunchControlBoard::DrawAimRow(bool gamepad) {
	const LaunchChecklist& c = *checklist_;
	const float statusX = StatusX();
	// 1. 照準
	const float y = RowY(kAimRow);
	DrawRowFrame(kAimRow, "01", "AIM CONTROL", gamepad ? kAimHelpGamepad : kAimHelpKeyboard);
	DrawKeyHint(gamepad ? kAimKeyGamepad : kAimKeyKeyboard, gLaunchBoardLayout.widgetX, y + gLaunchBoardLayout.aimHintOffsetY, gLaunchBoardLayout.keyHintScale);
	const float barW = gLaunchBoardLayout.aimBarWidth;
	Frame(gLaunchBoardLayout.widgetX, y + gLaunchBoardLayout.aimBarOffsetY, barW, gLaunchBoardLayout.aimBarHeight, gLaunchBoardLayout.thinFrameThickness, dimGreen_);
	Rect(gLaunchBoardLayout.widgetX + gLaunchBoardLayout.aimFillInset, y + gLaunchBoardLayout.aimFillOffsetY, (barW - gLaunchBoardLayout.aimFillWidthTrim) * c.GetAimProgress(), gLaunchBoardLayout.aimFillHeight, green_);
	DrawStatusBox(statusX, StatusY(kAimRow), gLaunchBoardLayout.statusW, gLaunchBoardLayout.statusH, c.IsCleared(LaunchChecklist::Item::kAim),
		c.TimeSinceCleared(LaunchChecklist::Item::kAim));
}

void LaunchControlBoard::DrawThrusterRow(bool gamepad) {
	const LaunchChecklist& c = *checklist_;
	const float statusX = StatusX();
	// 2. スラスター（W A S D の 4 つのランプ）
	const float y = RowY(kThrusterRow);
	DrawRowFrame(kThrusterRow, "02", "THRUSTER", gamepad ? kThrusterHelpGamepad : kThrusterHelpKeyboard);
	const char* const* kKeys = gamepad ? kThrusterLampsGamepad : kThrusterLampsKeyboard;
	for (int i = 0; i < LaunchChecklist::kThrusterDirCount; ++i) {
		const float x = gLaunchBoardLayout.widgetX + static_cast<float>(i) * gLaunchBoardLayout.thrusterLampPitch;
		const float by = y + gLaunchBoardLayout.lampOffsetY;
		if (c.IsThrusterHeld(i)) {
			Rect(x, by, gLaunchBoardLayout.thrusterLampSize, gLaunchBoardLayout.thrusterLampSize, { 1.0f, 1.0f, 1.0f, 1.0f });
			TextCentered(kKeys[i], x + gLaunchBoardLayout.thrusterLampTextX, by + gLaunchBoardLayout.thrusterLampTextY, 1.0f, gLaunchBoardLayout.ink);
		} else if (c.IsThrusterDone(i)) {
			Rect(x, by, gLaunchBoardLayout.thrusterLampSize, gLaunchBoardLayout.thrusterLampSize, WithAlpha(green_, gLaunchBoardLayout.thrusterDoneAlpha));
			Frame(x, by, gLaunchBoardLayout.thrusterLampSize, gLaunchBoardLayout.thrusterLampSize, gLaunchBoardLayout.thickFrameThickness, green_);
			TextCentered(kKeys[i], x + gLaunchBoardLayout.thrusterLampTextX, by + gLaunchBoardLayout.thrusterLampTextY, 1.0f, green_);
		} else {
			Frame(x, by, gLaunchBoardLayout.thrusterLampSize, gLaunchBoardLayout.thrusterLampSize, gLaunchBoardLayout.thinFrameThickness, yellow_);
			TextCentered(kKeys[i], x + gLaunchBoardLayout.thrusterLampTextX, by + gLaunchBoardLayout.thrusterLampTextY, 1.0f, yellow_);
		}
	}
	DrawStatusBox(statusX, StatusY(kThrusterRow), gLaunchBoardLayout.statusW, gLaunchBoardLayout.statusH, c.IsCleared(LaunchChecklist::Item::kThruster),
		c.TimeSinceCleared(LaunchChecklist::Item::kThruster));
}

void LaunchControlBoard::DrawWeaponRow() {
	const LaunchChecklist& c = *checklist_;
	const float statusX = StatusX();
	// 3. 武装（射撃の回数）
	const float y = RowY(kWeaponRow);
	// Fire に割り当てたキー（最後に使った機器）
	const InputPromptLabel fire = actions_ ? actions_->GetActionPrompt(static_cast<int>(Action::kFire)) : InputPromptLabel{};
	const std::string fireHelp = fire.text + kWeaponHelpSuffix;
	DrawRowFrame(kWeaponRow, "03", "WEAPON", fireHelp.c_str());
	const float hintY = y + gLaunchBoardLayout.lampOffsetY;
	const float hintW = DrawKeyHint(fire.text, gLaunchBoardLayout.widgetX, hintY, gLaunchBoardLayout.hintSize, fire.hasColor ? &fire.color : nullptr);
	const float lampSize = kGlyphHeight * gLaunchBoardLayout.hintSize + gLaunchBoardLayout.keyHintPaddingY;
	for (int i = 0; i < c.GetWeaponShots(); ++i) {
		const float x = gLaunchBoardLayout.widgetX + hintW + gLaunchBoardLayout.shotLampGap + static_cast<float>(i) * (lampSize + gLaunchBoardLayout.shotLampSpacing);
		if (i < c.GetWeaponCount()) {
			Rect(x, hintY, lampSize, lampSize, green_);
		} else {
			Frame(x, hintY, lampSize, lampSize, gLaunchBoardLayout.thickFrameThickness, dimGreen_);
		}
	}
	DrawStatusBox(statusX, StatusY(kWeaponRow), gLaunchBoardLayout.statusW, gLaunchBoardLayout.statusH, c.IsCleared(LaunchChecklist::Item::kWeapon),
		c.TimeSinceCleared(LaunchChecklist::Item::kWeapon));
}

void LaunchControlBoard::DrawFooter() {
	const LaunchChecklist& c = *checklist_;
	const float right = RightEdge();
	// 下の段：状態
	const float fy = (gLaunchBoardLayout.rowTop + gLaunchBoardLayout.rowHeight * kFooterRowCount + gLaunchBoardLayout.footerGap);
	const float footerH = kHeight - gLaunchBoardLayout.pad * 0.5f - fy;
	switch (status_) {
	case Status::kChecking: {
		Text("SYSTEM CHECK", gLaunchBoardLayout.pad, fy + gLaunchBoardLayout.footerTextOffsetY, gLaunchBoardLayout.footerSize, yellow_);
		char count[32];
		std::snprintf(count, sizeof(count), "%d / %d", c.ClearedCount(), LaunchChecklist::kItemCount);
		const float w = TextRenderer::GetInstance()->MeasureWidth(count, gLaunchBoardLayout.footerSize);
		Text(count, right - w, fy + gLaunchBoardLayout.footerTextOffsetY, gLaunchBoardLayout.footerSize, yellow_);
		Text("LAUNCH UNABLE", gLaunchBoardLayout.pad, fy + gLaunchBoardLayout.footerTextOffsetY + kGlyphHeight * gLaunchBoardLayout.footerSize + gLaunchBoardLayout.footerSubLineGap, gLaunchBoardLayout.footerSubScale, red_);
		break;
	}
	case Status::kPowerUp: {
		const float on = CockpitReveal::Flicker(statusTime_, gLaunchBoardLayout.footerFlickerSeconds);
		TextCentered("COURSE CLEAR", kWidth * 0.5f, fy + gLaunchBoardLayout.courseClearOffsetY, gLaunchBoardLayout.footerSize * gLaunchBoardLayout.courseClearScale, WithAlpha(green_, on));
		// 点け直しの進み（流れる点）
		const int dots = static_cast<int>(std::fmod(statusTime_ * gLaunchBoardLayout.dotsPerSecond, gLaunchBoardLayout.dotCycle));
		std::string power = "CATAPULT POWER-UP";
		power.append(static_cast<size_t>(dots), '.');
		Text(power, kWidth * 0.5f - gLaunchBoardLayout.powerUpOffsetX, fy + gLaunchBoardLayout.courseClearOffsetY + kGlyphHeight * gLaunchBoardLayout.footerSize * gLaunchBoardLayout.courseClearScale + gLaunchBoardLayout.powerUpGap, gLaunchBoardLayout.footerSubScale, WithAlpha(dimGreen_, on));
		break;
	}
	case Status::kCharging:
	case Status::kReady:
	case Status::kLaunch: {
		// LAUNCH READY と、カタパルトの充電（2026-10-19 ユーザー：ゲージは出さず、済んだら CHARGED と出すだけ）。
		// SPACE の長押しはタコメーターの方に出す
		const float on = status_ == Status::kCharging ? CockpitReveal::Flicker(statusTime_, gLaunchBoardLayout.footerFlickerSeconds) : 1.0f;
		Rect(gLaunchBoardLayout.pad, fy + gLaunchBoardLayout.footerBoxInsetY, kWidth * 0.5f - gLaunchBoardLayout.pad, footerH - gLaunchBoardLayout.footerBoxHeightTrim, WithAlpha(green_, gLaunchBoardLayout.readyBoxAlpha * on));
		TextCentered("LAUNCH READY", gLaunchBoardLayout.pad + (kWidth * 0.5f - gLaunchBoardLayout.pad) * 0.5f, fy + (footerH - kGlyphHeight * gLaunchBoardLayout.footerSize) * 0.5f, gLaunchBoardLayout.footerSize,
			WithAlpha(gLaunchBoardLayout.ink, on));
		const float boxX = kWidth * 0.5f + gLaunchBoardLayout.chargeBoxGap;
		const float boxW = right - boxX;
		const float boxH = footerH - gLaunchBoardLayout.footerBoxHeightTrim;
		const float textSize = gLaunchBoardLayout.footerSize * gLaunchBoardLayout.chargeTextScale;
		const float textY = fy + (footerH - kGlyphHeight * textSize) * 0.5f;
		if (status_ == Status::kCharging) {
			// 充電中：黄の枠と文字が点滅し、点が流れる
			const float blink = CosineWave(time_, gLaunchBoardLayout.chargeBlinkHz, gLaunchBoardLayout.blinkMid, gLaunchBoardLayout.blinkAmplitude) * on;
			Frame(boxX, fy + gLaunchBoardLayout.footerBoxInsetY, boxW, boxH, gLaunchBoardLayout.thickFrameThickness, WithAlpha(yellow_, blink));
			const int dots = static_cast<int>(std::fmod(statusTime_ * gLaunchBoardLayout.dotsPerSecond, gLaunchBoardLayout.dotCycle));
			std::string charging = "CHARGING";
			charging.append(static_cast<size_t>(dots), '.');
			Text(charging, boxX + boxW * 0.5f - TextRenderer::GetInstance()->MeasureWidth("CHARGING", textSize) * 0.5f, textY,
				textSize, WithAlpha(yellow_, blink));
		} else {
			// 充電済み：チラついて黄地の CHARGED に変わる
			const float lit = status_ == Status::kReady ? CockpitReveal::Flicker(statusTime_, gLaunchBoardLayout.footerFlickerSeconds) : 1.0f;
			Rect(boxX, fy + gLaunchBoardLayout.footerBoxInsetY, boxW, boxH, WithAlpha(yellow_, lit));
			TextCentered("CHARGED", boxX + boxW * 0.5f, textY, textSize, WithAlpha(gLaunchBoardLayout.ink, lit));
		}
		break;
	}
	}
}

// ---------------------------------------------------------------- 調整値

template <class Self, class Visitor>
void LaunchControlBoard::VisitTuning(Self& self, const Visitor& v) {
	// 細かい配置（無いキーは初期値のまま）
	v.Section("layout", [](const auto& layout) { gLaunchBoardLayout.Visit(layout); });
	VisitPlacementTuning(self, v);
	VisitColorTuning(self, v);
}

void LaunchControlBoard::LoadTuning(const JsonValue& node) {
	if (!node.IsObject()) {
		return;
	}
	VisitTuning(*this, JsonTuning::Reader(node));
}

void LaunchControlBoard::SaveTuning(JsonValue& node) const {
	node = JsonValue::MakeObject();
	VisitTuning(*this, JsonTuning::Writer(node));
}

void LaunchControlBoard::OnImGui() {
#ifdef _DEBUG
	if (ImGui::Button("Reset To Defaults##board")) {
		ResetToDefaults();
	}
	OnImGuiPlacement("", "1st person (floating board)", "3rd person (panel mounted in catapult)");
	OnImGuiColorsAndPreview("", kImGuiPreviewSize);
#endif // _DEBUG
}
