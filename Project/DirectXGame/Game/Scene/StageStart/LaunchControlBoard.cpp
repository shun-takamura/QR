#include "LaunchControlBoard.h"

#include "LaunchChecklist.h"
#include "Cockpit/CockpitModel.h"
#include "Hub/CockpitReveal.h"
#include "Object3DInstance.h"
#include "ModelInstance.h"
#include "Material.h"
#include "RenderTexture.h"
#include "TextureManager.h"
#include "TextRenderer.h"
#include "InputAction.h"
#include "Config/GameActions.h"
#include "MathUtility.h"
#include "Json/JsonValue.h"
#include "Json/JsonVector.h"
#include "Json/JsonTuningIO.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#ifdef _DEBUG
#include "imgui.h"
#endif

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
	LaunchBoardLayout launchBoardLayout;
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
	// 表示板の発光の初期値
	constexpr float kDefaultEmissive = 0.06f;
	// 表示板のブルームの倍率の初期値
	constexpr float kDefaultBloomScale = 1.2f;
	// 表示板がチカチカして出る長さの初期値 [秒]
	constexpr float kDefaultAppearSeconds = 0.35f;
	// 地の不透明度の初期値
	constexpr float kDefaultBackgroundAlpha = 0.85f;
	// 緑の初期値
	constexpr Vector4 kDefaultGreen = { 0.35f, 1.0f, 0.6f, 1.0f };
	// 暗い緑の初期値
	constexpr Vector4 kDefaultDimGreen = { 0.12f, 0.45f, 0.25f, 1.0f };
	// 黄色の初期値
	constexpr Vector4 kDefaultYellow = { 1.0f, 0.82f, 0.2f, 1.0f };
	// 赤の初期値
	constexpr Vector4 kDefaultRed = { 1.0f, 0.25f, 0.38f, 1.0f };
	// 給電ワイヤーの流れるランプの数
	constexpr int kCableLampCount = 6;

	// 板ポリ（幅 2 × 高さ 1、表が -Z）。タイトルのロゴ・HUB の HatchSign と共有
	constexpr const char* kBoardModelDir = "Resources/Models/TitleLogo";
	constexpr const char* kBoardMesh = "logo_plane.mesh";
	// RenderTexture をモデルのテクスチャとして引く名前
	constexpr const char* kTextureName = "LaunchControlBoard_RenderTexture";

	constexpr float kGlyphHeight = 32.0f;  // 大きさ 1 の文字の高さ [px]（TextRenderer の pixelHeight）


	/// <summary>色の α に倍率を掛ける</summary>
	/// <param name="c">元の色</param>
	/// <param name="alpha">α に掛ける倍率</param>
	/// <returns>α だけ変えた色</returns>
	Vector4 WithAlpha(const Vector4& c, float alpha) {
		return { c.x, c.y, c.z, c.w * alpha };
	}
	/// <summary>2 つの色を t で線形補間する</summary>
	/// <param name="a">t = 0 の色</param>
	/// <param name="b">t = 1 の色</param>
	/// <param name="t">補間の割合</param>
	/// <returns>補間した色</returns>
	Vector4 Mix(const Vector4& a, const Vector4& b, float t) {
		return { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t };
	}
	/// <summary>点滅の明るさを求める（0.5〜1 を cos で行き来する）</summary>
	/// <param name="time">経過 [秒]</param>
	/// <param name="hz">点滅の速さ [回/秒]</param>
	/// <returns>明るさ 0.5〜1</returns>
	float Blink(float time, float hz) {
		return launchBoardLayout.blinkMid + launchBoardLayout.blinkAmplitude * std::cos(time * hz * 2.0f * kPi);
	}
}

LaunchControlBoard::LaunchControlBoard() {
	ResetToDefaults();
}

LaunchControlBoard::~LaunchControlBoard() = default;

void LaunchControlBoard::ResetToDefaults() {
	offsetFromEye_ = kDefaultOffsetFromEye;
	rotationDegrees_ = kDefaultRotationDegrees;
	width_ = kDefaultWidth;
	panelScreenAnchor_ = kDefaultPanelScreenAnchor;
	panelDistance_ = kDefaultPanelDistance;
	panelFaceEye_ = true;
	panelAngleOffsetDegrees_ = kDefaultPanelAngleOffsetDegrees;
	panelScreenWidth_ = kDefaultPanelScreenWidth;
	emissive_ = kDefaultEmissive;
	bloomScale_ = kDefaultBloomScale;
	appearSeconds_ = kDefaultAppearSeconds;
	backgroundAlpha_ = kDefaultBackgroundAlpha;
	green_ = kDefaultGreen;
	dimGreen_ = kDefaultDimGreen;
	yellow_ = kDefaultYellow;
	red_ = kDefaultRed;
}

void LaunchControlBoard::Initialize(Object3DManager* object3DManager, DirectXCore* dxCore, SRVManager* srvManager) {
	texture_ = std::make_unique<RenderTexture>();
	const float clear[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	texture_->Initialize(dxCore, srvManager, static_cast<uint32_t>(kWidth), static_cast<uint32_t>(kHeight),
		DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, clear);
	TextureManager::GetInstance()->RegisterExternalTexture(kTextureName, texture_->GetResource(), texture_->GetSRVIndex());

	board_ = std::make_unique<Object3DInstance>();
	board_->Initialize(object3DManager, dxCore, kBoardModelDir, kBoardMesh, "LaunchControlBoard");
	panel_ = std::make_unique<Object3DInstance>();
	panel_->Initialize(object3DManager, dxCore, kBoardModelDir, kBoardMesh, "LaunchControlPanel");
	checklist_ = nullptr;
	appearTime_ = -1.0f;
}

void LaunchControlBoard::Finalize() {
	// 板のモデルはタイトルのロゴ・HatchSign と共有なので発光を戻す（テクスチャは使う側が毎フレーム貼り直す）
	if (board_) {
		if (ModelInstance* model = board_->GetModelInstance()) {
			model->ClearEmissive();
		}
	}
	TextureManager::GetInstance()->UnregisterExternalTexture(kTextureName);
	if (texture_) {
		texture_->Finalize();
		texture_.reset();
	}
	board_.reset();
	panel_.reset();
}

void LaunchControlBoard::SetState(const LaunchChecklist* checklist, Status status, float statusTime, float appearTime,
	bool cablePurged) {
	checklist_ = checklist;
	status_ = status;
	statusTime_ = statusTime;
	appearTime_ = appearTime;
	cablePurged_ = cablePurged;
}

void LaunchControlBoard::Update(float deltaTime, const Vector3& mechOrigin, const Vector3& thirdPersonEye,
	const Vector3& thirdPersonTarget, float fovY, float aspect) {
	time_ += deltaTime;
	if (!board_ || !panel_) {
		return;
	}
	// 板ポリは 2 × 1。表示の縦横比に合わせる
	constexpr float kAspect = kHeight / kWidth;

	const Vector3 eye = CockpitModel::GetSeatedEye();
	board_->SetTranslate({ mechOrigin.x + eye.x + offsetFromEye_.x, mechOrigin.y + eye.y + offsetFromEye_.y,
		mechOrigin.z + eye.z + offsetFromEye_.z });
	board_->SetRotate({ DegToRad(rotationDegrees_.x), DegToRad(rotationDegrees_.y), DegToRad(rotationDegrees_.z) });
	board_->SetScale({ width_ * 0.5f, width_ * kAspect * 0.5f, 1.0f });
	board_->Update();

	// 据え付けたパネル：三人称のカメラの画面の panelScreenAnchor に見える所
	PlaceOnScreen(*panel_, panelScreenAnchor_, panelDistance_, panelFaceEye_, panelAngleOffsetDegrees_, panelScreenWidth_, kAspect,
		thirdPersonEye, thirdPersonTarget, fovY, aspect);
	panel_->Update();
	ApplyMaterial();
}

void LaunchControlBoard::PlaceOnScreen(Object3DInstance& panel, const Vector2& anchor, float distance, bool faceEye,
	const Vector3& angleOffsetDegrees, float screenWidth, float heightPerWidth,
	const Vector3& eye, const Vector3& target, float fovY, float aspect) {
	// カメラの基底（左手系。right = up × forward、up = forward × right）から、画面の anchor に見える向きへ distance 進んだ所
	const Vector3 f = Normalize(Vector3{ target.x - eye.x, target.y - eye.y, target.z - eye.z });
	const Vector3 r = Normalize(Vector3{ f.z, 0.0f, -f.x });
	const Vector3 u = { f.y * r.z - f.z * r.y, f.z * r.x - f.x * r.z, f.x * r.y - f.y * r.x };
	const float tanV = std::tan(fovY * 0.5f);
	const float sx = anchor.x * tanV * aspect;
	const float sy = anchor.y * tanV;
	const Vector3 dir = Normalize(Vector3{ f.x + r.x * sx + u.x * sy, f.y + r.y * sx + u.y * sy, f.z + r.z * sx + u.z * sy });
	panel.SetTranslate({ eye.x + dir.x * distance, eye.y + dir.y * distance, eye.z + dir.z * distance });
	// 板ポリの表 -Z をカメラの側へ。yaw 0 が +Z・pitch は正が下向き（StageStartPart::ApplyCamera と同じ）。
	// 目へ向けるなら板からカメラへの向き（-dir）、画面と平行ならカメラの前（f）を使う。そこから少しずらす
	const Vector3& face = faceEye ? dir : f;
	const float yaw = std::atan2(face.x, face.z);
	const float pitch = -std::atan2(face.y, std::sqrt(face.x * face.x + face.z * face.z));
	panel.SetRotate({ pitch + DegToRad(angleOffsetDegrees.x), yaw + DegToRad(angleOffsetDegrees.y), DegToRad(angleOffsetDegrees.z) });
	// 画面の幅（その距離で 2·tanH·距離）に対する割合からワールドの幅を出す
	const float width = screenWidth * 2.0f * tanV * aspect * distance;
	panel.SetScale({ width * 0.5f, width * heightPerWidth * 0.5f, 1.0f });
}

void LaunchControlBoard::ApplyMaterial() {
	ModelInstance* model = board_ ? board_->GetModelInstance() : nullptr;
	// テクスチャの差し替えは GPU の準備後（準備時に .mat のパスで上書きされるため）
	if (!model || !model->IsGPUReady()) {
		return;
	}
	if (model->GetTextureFilePath() != kTextureName) {
		model->SetTextureFilePath(kTextureName);
	}
	for (const RenderSubmesh& sm : model->GetSubmeshes()) {
		if (!sm.material) {
			continue;
		}
		// 光の当たり方で明暗が出ないよう、描いた色をそのまま出す
		sm.material->enableLighting = 0;
		sm.material->color = { 1.0f, 1.0f, 1.0f, 1.0f };
		sm.material->dissolveEnable = kDissolveOff;
	}
	// 文字の所だけ光らせる（テクスチャを掛けた発光）
	model->SetEmissiveByMaterialName("", { emissive_, emissive_, emissive_ }, 1.0f);
}

void LaunchControlBoard::RenderBoardTexture(ID3D12GraphicsCommandList* commandList) {
	TextRenderer* tr = TextRenderer::GetInstance();
	if (!texture_ || !tr->IsInitialized() || !IsShown()) {
		return;
	}
	texture_->BeginRender(commandList);   // 透明でクリア
	tr->BeginOffscreen(kWidth, kHeight);
	DrawContents();
	tr->FlushOffscreen();
	texture_->EndRender(commandList);
}

void LaunchControlBoard::Draw(DirectXCore* dxCore, bool firstPerson) {
	Object3DInstance* target = firstPerson ? board_.get() : panel_.get();
	if (!target || !IsShown()) {
		return;
	}
	// 板のモデルはタコメーターと共有なので、描く直前にこの板の絵を貼る（テクスチャは描くときに引かれる）
	if (ModelInstance* model = target->GetModelInstance(); model && model->IsGPUReady()) {
		model->SetTextureFilePath(kTextureName);
	}
	target->Draw(dxCore);
}

void LaunchControlBoard::DrawBloom(DirectXCore* dxCore, bool firstPerson) {
	Object3DInstance* target = firstPerson ? board_.get() : panel_.get();
	if (!target || !IsShown()) {
		return;
	}
	if (ModelInstance* model = target->GetModelInstance(); model && model->IsGPUReady()) {
		model->SetTextureFilePath(kTextureName);
	}
	target->DrawBloomPass(dxCore, bloomScale_);
}

// ---------------------------------------------------------------- 積む（RenderTexture のピクセル）

void LaunchControlBoard::Text(std::string_view text, float x, float y, float size, const Vector4& color) {
	TextRenderer::GetInstance()->DrawText(text, { x, y }, size, WithAlpha(color, alpha_));
}

void LaunchControlBoard::TextCentered(std::string_view text, float cx, float y, float size, const Vector4& color) {
	const float width = TextRenderer::GetInstance()->MeasureWidth(text, size);
	Text(text, cx - width * 0.5f, y, size, color);
}

void LaunchControlBoard::Rect(float x, float y, float w, float h, const Vector4& color) {
	TextRenderer::GetInstance()->DrawRect({ x, y }, { w, h }, WithAlpha(color, alpha_));
}

void LaunchControlBoard::Frame(float x, float y, float w, float h, float thickness, const Vector4& color) {
	Rect(x, y, w, thickness, color);
	Rect(x, y + h - thickness, w, thickness, color);
	Rect(x, y, thickness, h, color);
	Rect(x + w - thickness, y, thickness, h, color);
}

void LaunchControlBoard::DrawStatusBox(float x, float y, float w, float h, bool cleared, float sinceCleared) {
	// CLEAR になった瞬間は蛍光灯のようにチラついて白地に変わる
	const float on = cleared ? CockpitReveal::Flicker(sinceCleared, launchBoardLayout.clearFlickerSeconds) : 0.0f;
	if (on > 0.0f) {
		Rect(x, y, w, h, WithAlpha({ 1.0f, 1.0f, 1.0f, 1.0f }, on));
		TextCentered("CLEAR", x + w * 0.5f, y + (h - kGlyphHeight * launchBoardLayout.statusSize) * 0.5f, launchBoardLayout.statusSize, WithAlpha(launchBoardLayout.ink, on));
	}
	if (on < 1.0f) {
		const float blink = Blink(time_, launchBoardLayout.checkBlinkHz) * (1.0f - on);
		Frame(x, y, w, h, launchBoardLayout.thickFrameThickness, WithAlpha(red_, blink));
		TextCentered("CHECK", x + w * 0.5f, y + (h - kGlyphHeight * launchBoardLayout.statusSize) * 0.5f, launchBoardLayout.statusSize, WithAlpha(red_, blink));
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
	const LaunchChecklist& c = *checklist_;
	const float right = kWidth - launchBoardLayout.pad;

	// 地・枠・四隅の鉤
	Rect(0.0f, 0.0f, kWidth, kHeight, { launchBoardLayout.backgroundRed, launchBoardLayout.backgroundGreen, launchBoardLayout.backgroundBlue, backgroundAlpha_ });
	Frame(0.0f, 0.0f, kWidth, kHeight, launchBoardLayout.thinFrameThickness, dimGreen_);
	for (const float cx : { 0.0f, kWidth - launchBoardLayout.corner }) {
		for (const float cy : { 0.0f, kHeight - launchBoardLayout.cornerThick }) Rect(cx, cy, launchBoardLayout.corner, launchBoardLayout.cornerThick, green_);
	}
	for (const float cx : { 0.0f, kWidth - launchBoardLayout.cornerThick }) {
		for (const float cy : { 0.0f, kHeight - launchBoardLayout.corner }) Rect(cx, cy, launchBoardLayout.cornerThick, launchBoardLayout.corner, green_);
	}

	// 見出し
	Text("LAUNCH CONTROL", launchBoardLayout.pad, launchBoardLayout.titleY, launchBoardLayout.titleSize, green_);
	const char* tag = "CATAPULT-01 // SORTIE";
	const float tagW = TextRenderer::GetInstance()->MeasureWidth(tag, launchBoardLayout.tagScale);
	Text(tag, right - tagW, launchBoardLayout.tagY, launchBoardLayout.tagScale, dimGreen_);
	Rect(launchBoardLayout.pad, launchBoardLayout.headerBarY, launchBoardLayout.headerBarWidth, launchBoardLayout.headerBarHeight, yellow_);
	Rect(launchBoardLayout.pad + launchBoardLayout.headerLineOffsetX, launchBoardLayout.headerLineY, right - launchBoardLayout.pad - launchBoardLayout.headerLineOffsetX, launchBoardLayout.headerLineThickness, green_);

	// 行
	auto rowY = [](int row) { return launchBoardLayout.rowTop + launchBoardLayout.rowHeight * static_cast<float>(row); };
	auto rowFrame = [&](int row, const char* index, const char* label, const char* help) {
		const float y = rowY(row);
		Text(index, launchBoardLayout.pad, y + launchBoardLayout.rowIndexOffsetY, launchBoardLayout.rowIndexScale, dimGreen_);
		Text(label, launchBoardLayout.pad + launchBoardLayout.rowLabelOffsetX, y + launchBoardLayout.rowLabelOffsetY, launchBoardLayout.labelSize, green_);
		Text(help, launchBoardLayout.pad + launchBoardLayout.rowLabelOffsetX, y + launchBoardLayout.rowLabelOffsetY + kGlyphHeight * launchBoardLayout.labelSize + launchBoardLayout.rowHelpGap, launchBoardLayout.rowHelpScale, Mix(dimGreen_, green_, launchBoardLayout.rowHelpMix));
		// 行の区切り（点線）
		for (float x = launchBoardLayout.pad; x < right; x += launchBoardLayout.dashPitch) Rect(x, y + launchBoardLayout.rowHeight - launchBoardLayout.rowSeparatorInset, launchBoardLayout.dashLength, launchBoardLayout.thinFrameThickness, dimGreen_);
	};
	// キーの枠。文字の色は textColor（パッドの A/B/X/Y はボタンの色を渡す）
	auto keyHint = [&](std::string_view key, float x, float y, float size = launchBoardLayout.keyHintScale, const Vector4* textColor = nullptr) {
		const float w = TextRenderer::GetInstance()->MeasureWidth(key, size) + launchBoardLayout.keyHintPaddingX;
		const float h = kGlyphHeight * size + launchBoardLayout.keyHintPaddingY;
		Frame(x, y, w, h, launchBoardLayout.thinFrameThickness, yellow_);
		Text(key, x + launchBoardLayout.keyHintTextOffsetX, y + launchBoardLayout.keyHintTextOffsetY, size, textColor ? *textColor : yellow_);
		return w;
	};
	// 案内は最後に使った機器に合わせる（照準とスラスターは軸の入力で割り当ての表示名が無いので、機器で文を選ぶ）
	const bool gamepad = actions_ && actions_->GetLastDevice() == InputDeviceKind::Gamepad;
	const float statusX = right - launchBoardLayout.statusW;
	auto statusY = [&](int row) { return rowY(row) + (launchBoardLayout.rowHeight - launchBoardLayout.rowSeparatorInset - launchBoardLayout.statusH) * 0.5f; };

	// 0. 給電ワイヤー（操作しない。黄の ON-LINE、切り離しで赤の PURGE）
	{
		const float y = rowY(0);
		rowFrame(0, "00", "POWER CABLE", "給電ワイヤー 接続中");
		for (int i = 0; i < kCableLampCount; ++i) {
			const float phase = std::fmod(time_ * launchBoardLayout.cableFlowSpeed + static_cast<float>(i) * launchBoardLayout.cableLampPhaseStep, launchBoardLayout.cableFlowPeriod);
			Rect(launchBoardLayout.widgetX + static_cast<float>(i) * launchBoardLayout.cableLampPitch, y + launchBoardLayout.cableLampOffsetY, launchBoardLayout.cableLampWidth, launchBoardLayout.cableLampHeight,
				WithAlpha(cablePurged_ ? red_ : yellow_, phase < launchBoardLayout.cableLampOnPhase && !cablePurged_ ? 1.0f : launchBoardLayout.cableLampOffAlpha));
		}
		const Vector4& col = cablePurged_ ? red_ : yellow_;
		const float sy = statusY(0);
		Frame(statusX, sy, launchBoardLayout.statusW, launchBoardLayout.statusH, launchBoardLayout.thickFrameThickness, col);
		TextCentered(cablePurged_ ? "PURGE" : "ON-LINE", statusX + launchBoardLayout.statusW * 0.5f, sy + (launchBoardLayout.statusH - kGlyphHeight * launchBoardLayout.statusSize) * 0.5f,
			launchBoardLayout.statusSize, col);
	}

	// 1. 照準
	{
		const float y = rowY(1);
		rowFrame(1, "01", "AIM CONTROL", gamepad ? kAimHelpGamepad : kAimHelpKeyboard);
		keyHint(gamepad ? kAimKeyGamepad : kAimKeyKeyboard, launchBoardLayout.widgetX, y + launchBoardLayout.aimHintOffsetY);
		const float barW = launchBoardLayout.aimBarWidth;
		Frame(launchBoardLayout.widgetX, y + launchBoardLayout.aimBarOffsetY, barW, launchBoardLayout.aimBarHeight, launchBoardLayout.thinFrameThickness, dimGreen_);
		Rect(launchBoardLayout.widgetX + launchBoardLayout.aimFillInset, y + launchBoardLayout.aimFillOffsetY, (barW - launchBoardLayout.aimFillWidthTrim) * c.GetAimProgress(), launchBoardLayout.aimFillHeight, green_);
		DrawStatusBox(statusX, statusY(1), launchBoardLayout.statusW, launchBoardLayout.statusH, c.IsCleared(LaunchChecklist::Item::Aim),
			c.TimeSinceCleared(LaunchChecklist::Item::Aim));
	}

	// 2. スラスター（W A S D の 4 つのランプ）
	{
		const float y = rowY(2);
		rowFrame(2, "02", "THRUSTER", gamepad ? kThrusterHelpGamepad : kThrusterHelpKeyboard);
		const char* const* kKeys = gamepad ? kThrusterLampsGamepad : kThrusterLampsKeyboard;
		for (int i = 0; i < LaunchChecklist::kThrusterDirCount; ++i) {
			const float x = launchBoardLayout.widgetX + static_cast<float>(i) * launchBoardLayout.thrusterLampPitch;
			const float by = y + launchBoardLayout.lampOffsetY;
			if (c.IsThrusterHeld(i)) {
				Rect(x, by, launchBoardLayout.thrusterLampSize, launchBoardLayout.thrusterLampSize, { 1.0f, 1.0f, 1.0f, 1.0f });
				TextCentered(kKeys[i], x + launchBoardLayout.thrusterLampTextX, by + launchBoardLayout.thrusterLampTextY, 1.0f, launchBoardLayout.ink);
			} else if (c.IsThrusterDone(i)) {
				Rect(x, by, launchBoardLayout.thrusterLampSize, launchBoardLayout.thrusterLampSize, WithAlpha(green_, launchBoardLayout.thrusterDoneAlpha));
				Frame(x, by, launchBoardLayout.thrusterLampSize, launchBoardLayout.thrusterLampSize, launchBoardLayout.thickFrameThickness, green_);
				TextCentered(kKeys[i], x + launchBoardLayout.thrusterLampTextX, by + launchBoardLayout.thrusterLampTextY, 1.0f, green_);
			} else {
				Frame(x, by, launchBoardLayout.thrusterLampSize, launchBoardLayout.thrusterLampSize, launchBoardLayout.thinFrameThickness, yellow_);
				TextCentered(kKeys[i], x + launchBoardLayout.thrusterLampTextX, by + launchBoardLayout.thrusterLampTextY, 1.0f, yellow_);
			}
		}
		DrawStatusBox(statusX, statusY(2), launchBoardLayout.statusW, launchBoardLayout.statusH, c.IsCleared(LaunchChecklist::Item::Thruster),
			c.TimeSinceCleared(LaunchChecklist::Item::Thruster));
	}

	// 3. 武装（射撃の回数）
	{
		const float y = rowY(3);
		// Fire に割り当てたキー（最後に使った機器）
		const InputPromptLabel fire = actions_ ? actions_->GetActionPrompt(static_cast<int>(Action::Fire)) : InputPromptLabel{};
		const std::string fireHelp = fire.text + kWeaponHelpSuffix;
		rowFrame(3, "03", "WEAPON", fireHelp.c_str());
		const float hintY = y + launchBoardLayout.lampOffsetY;
		const float hintW = keyHint(fire.text, launchBoardLayout.widgetX, hintY, launchBoardLayout.hintSize, fire.hasColor ? &fire.color : nullptr);
		const float lampSize = kGlyphHeight * launchBoardLayout.hintSize + launchBoardLayout.keyHintPaddingY;
		for (int i = 0; i < c.GetWeaponShots(); ++i) {
			const float x = launchBoardLayout.widgetX + hintW + launchBoardLayout.shotLampGap + static_cast<float>(i) * (lampSize + launchBoardLayout.shotLampSpacing);
			if (i < c.GetWeaponCount()) {
				Rect(x, hintY, lampSize, lampSize, green_);
			} else {
				Frame(x, hintY, lampSize, lampSize, launchBoardLayout.thickFrameThickness, dimGreen_);
			}
		}
		DrawStatusBox(statusX, statusY(3), launchBoardLayout.statusW, launchBoardLayout.statusH, c.IsCleared(LaunchChecklist::Item::Weapon),
			c.TimeSinceCleared(LaunchChecklist::Item::Weapon));
	}

	// 下の段：状態
	const float fy = (launchBoardLayout.rowTop + launchBoardLayout.rowHeight * kFooterRowCount + launchBoardLayout.footerGap);
	const float footerH = kHeight - launchBoardLayout.pad * 0.5f - fy;
	switch (status_) {
	case Status::Checking: {
		Text("SYSTEM CHECK", launchBoardLayout.pad, fy + launchBoardLayout.footerTextOffsetY, launchBoardLayout.footerSize, yellow_);
		char count[32];
		std::snprintf(count, sizeof(count), "%d / %d", c.ClearedCount(), LaunchChecklist::kItemCount);
		const float w = TextRenderer::GetInstance()->MeasureWidth(count, launchBoardLayout.footerSize);
		Text(count, right - w, fy + launchBoardLayout.footerTextOffsetY, launchBoardLayout.footerSize, yellow_);
		Text("LAUNCH UNABLE", launchBoardLayout.pad, fy + launchBoardLayout.footerTextOffsetY + kGlyphHeight * launchBoardLayout.footerSize + launchBoardLayout.footerSubLineGap, launchBoardLayout.footerSubScale, red_);
		break;
	}
	case Status::PowerUp: {
		const float on = CockpitReveal::Flicker(statusTime_, launchBoardLayout.footerFlickerSeconds);
		TextCentered("COURSE CLEAR", kWidth * 0.5f, fy + launchBoardLayout.courseClearOffsetY, launchBoardLayout.footerSize * launchBoardLayout.courseClearScale, WithAlpha(green_, on));
		// 点け直しの進み（流れる点）
		const int dots = static_cast<int>(std::fmod(statusTime_ * launchBoardLayout.dotsPerSecond, launchBoardLayout.dotCycle));
		std::string power = "CATAPULT POWER-UP";
		power.append(static_cast<size_t>(dots), '.');
		Text(power, kWidth * 0.5f - launchBoardLayout.powerUpOffsetX, fy + launchBoardLayout.courseClearOffsetY + kGlyphHeight * launchBoardLayout.footerSize * launchBoardLayout.courseClearScale + launchBoardLayout.powerUpGap, launchBoardLayout.footerSubScale, WithAlpha(dimGreen_, on));
		break;
	}
	case Status::Charging:
	case Status::Ready:
	case Status::Launch: {
		// LAUNCH READY と、カタパルトの充電（2026-10-19 ユーザー：ゲージは出さず、済んだら CHARGED と出すだけ）。
		// SPACE の長押しはタコメーターの方に出す
		const float on = status_ == Status::Charging ? CockpitReveal::Flicker(statusTime_, launchBoardLayout.footerFlickerSeconds) : 1.0f;
		Rect(launchBoardLayout.pad, fy + launchBoardLayout.footerBoxInsetY, kWidth * 0.5f - launchBoardLayout.pad, footerH - launchBoardLayout.footerBoxHeightTrim, WithAlpha(green_, launchBoardLayout.readyBoxAlpha * on));
		TextCentered("LAUNCH READY", launchBoardLayout.pad + (kWidth * 0.5f - launchBoardLayout.pad) * 0.5f, fy + (footerH - kGlyphHeight * launchBoardLayout.footerSize) * 0.5f, launchBoardLayout.footerSize,
			WithAlpha(launchBoardLayout.ink, on));
		const float boxX = kWidth * 0.5f + launchBoardLayout.chargeBoxGap;
		const float boxW = right - boxX;
		const float boxH = footerH - launchBoardLayout.footerBoxHeightTrim;
		const float textSize = launchBoardLayout.footerSize * launchBoardLayout.chargeTextScale;
		const float textY = fy + (footerH - kGlyphHeight * textSize) * 0.5f;
		if (status_ == Status::Charging) {
			// 充電中：黄の枠と文字が点滅し、点が流れる
			const float blink = Blink(time_, launchBoardLayout.chargeBlinkHz) * on;
			Frame(boxX, fy + launchBoardLayout.footerBoxInsetY, boxW, boxH, launchBoardLayout.thickFrameThickness, WithAlpha(yellow_, blink));
			const int dots = static_cast<int>(std::fmod(statusTime_ * launchBoardLayout.dotsPerSecond, launchBoardLayout.dotCycle));
			std::string charging = "CHARGING";
			charging.append(static_cast<size_t>(dots), '.');
			Text(charging, boxX + boxW * 0.5f - TextRenderer::GetInstance()->MeasureWidth("CHARGING", textSize) * 0.5f, textY,
				textSize, WithAlpha(yellow_, blink));
		} else {
			// 充電済み：チラついて黄地の CHARGED に変わる
			const float lit = status_ == Status::Ready ? CockpitReveal::Flicker(statusTime_, launchBoardLayout.footerFlickerSeconds) : 1.0f;
			Rect(boxX, fy + launchBoardLayout.footerBoxInsetY, boxW, boxH, WithAlpha(yellow_, lit));
			TextCentered("CHARGED", boxX + boxW * 0.5f, textY, textSize, WithAlpha(launchBoardLayout.ink, lit));
		}
		break;
	}
	}
}

// ---------------------------------------------------------------- 調整値

void LaunchControlBoard::LoadTuning(const JsonValue& node) {
	if (!node.IsObject()) {
		return;
	}
	// 細かい配置（無いキーは初期値のまま）
	JsonTuning::Load(node["layout"], launchBoardLayout);
	auto read = [&node](const char* key, float& value) {
		value = static_cast<float>(node[key].AsDouble(value));
	};
	offsetFromEye_ = ReadVector3(node["offsetFromEye"], offsetFromEye_);
	rotationDegrees_ = ReadVector3(node["rotationDegrees"], rotationDegrees_);
	read("width", width_);
	{
		const Vector3 anchor = ReadVector3(node["panelScreenAnchor"], { panelScreenAnchor_.x, panelScreenAnchor_.y, 0.0f });
		panelScreenAnchor_ = { anchor.x, anchor.y };
	}
	read("panelDistance", panelDistance_);
	panelFaceEye_ = node["panelFaceEye"].AsBool(panelFaceEye_);
	read("panelScreenWidth", panelScreenWidth_);
	panelAngleOffsetDegrees_ = ReadVector3(node["panelAngleOffsetDegrees"], panelAngleOffsetDegrees_);
	read("emissive", emissive_);
	read("bloomScale", bloomScale_);
	read("appearSeconds", appearSeconds_);
	read("backgroundAlpha", backgroundAlpha_);
	green_ = ReadVector4(node["green"], green_);
	dimGreen_ = ReadVector4(node["dimGreen"], dimGreen_);
	yellow_ = ReadVector4(node["yellow"], yellow_);
	red_ = ReadVector4(node["red"], red_);
}

void LaunchControlBoard::SaveTuning(JsonValue& node) const {
	node = JsonValue::MakeObject();
	node["layout"] = JsonTuning::Save(launchBoardLayout);
	auto write = [&node](const char* key, float value) {
		node[key] = JsonValue(static_cast<double>(value));
	};
	node["offsetFromEye"] = MakeVector3(offsetFromEye_);
	node["rotationDegrees"] = MakeVector3(rotationDegrees_);
	write("width", width_);
	node["panelScreenAnchor"] = MakeVector3({ panelScreenAnchor_.x, panelScreenAnchor_.y, 0.0f });
	write("panelDistance", panelDistance_);
	node["panelFaceEye"] = JsonValue(panelFaceEye_);
	write("panelScreenWidth", panelScreenWidth_);
	node["panelAngleOffsetDegrees"] = MakeVector3(panelAngleOffsetDegrees_);
	write("emissive", emissive_);
	write("bloomScale", bloomScale_);
	write("appearSeconds", appearSeconds_);
	write("backgroundAlpha", backgroundAlpha_);
	node["green"] = MakeVector4(green_);
	node["dimGreen"] = MakeVector4(dimGreen_);
	node["yellow"] = MakeVector4(yellow_);
	node["red"] = MakeVector4(red_);
}

void LaunchControlBoard::OnImGui() {
#ifdef _DEBUG
	if (ImGui::Button("Reset To Defaults##board")) {
		ResetToDefaults();
	}
	ImGui::TextDisabled("1st person (floating board)");
	ImGui::DragFloat3("Offset From Eye", &offsetFromEye_.x, 0.005f);
	ImGui::DragFloat3("Rotation (deg)", &rotationDegrees_.x, 0.5f);
	ImGui::DragFloat("Width (m)", &width_, 0.005f, 0.05f, 3.0f);
	ImGui::TextDisabled("3rd person (panel mounted in catapult)");
	ImGui::DragFloat2("Panel Screen Anchor (-1..1)", &panelScreenAnchor_.x, 0.005f, -1.5f, 1.5f);
	ImGui::DragFloat("Panel Distance (m)", &panelDistance_, 0.1f, 1.0f, 200.0f);
	ImGui::Checkbox("Panel Face Eye (off = parallel to screen)", &panelFaceEye_);
	ImGui::DragFloat3("Panel Angle Offset (deg)", &panelAngleOffsetDegrees_.x, 0.5f);
	ImGui::DragFloat("Panel Screen Width (ratio)", &panelScreenWidth_, 0.005f, 0.05f, 1.0f);
	ImGui::TextDisabled("Common");
	ImGui::DragFloat("Emissive", &emissive_, 0.005f, 0.0f, 2.0f);
	ImGui::DragFloat("Bloom Scale", &bloomScale_, 0.05f, 0.0f, 50.0f);
	ImGui::DragFloat("Appear (s)", &appearSeconds_, 0.01f, 0.0f, 2.0f);
	ImGui::DragFloat("Background Alpha", &backgroundAlpha_, 0.01f, 0.0f, 1.0f);
	ImGui::ColorEdit4("Green", &green_.x);
	ImGui::ColorEdit4("Dim Green", &dimGreen_.x);
	ImGui::ColorEdit4("Yellow", &yellow_.x);
	ImGui::ColorEdit4("Red", &red_.x);
	if (texture_) {
		ImGui::Image((ImTextureID)TextureManager::GetInstance()->GetSrvHandleGPU(kTextureName).ptr, ImVec2(256.0f, 180.0f));
	}
#endif // _DEBUG
}
