#include "LoadoutScreen.h"
#include "LoadoutTab.h"
#include "Score/GameSession.h"

#include "CockpitReveal.h"
#include "Camera.h"
#include "TextRenderer.h"
#include "SoundManager.h"
#include "UIPointer.h"
#include "InputAction.h"
#include "InputManager.h"
#include "KeyboardInput.h"
#include "ControllerInput.h"
#include "Config/GameActions.h"
#include "MathUtility.h"
#include "Components/PrefabManager.h"
#include "FlightUnit/FlightUnitPart.h"
#include "Score/MainWeaponCatalog.h"
#include "Score/ShieldCatalog.h"
#include "Score/CraftingCatalog.h"
#include "Score/LootCatalog.h"
#include "Json/JsonValue.h"
#include "Json/JsonVector.h"
#include "Json/JsonTuningIO.h"
#include <algorithm>
#include <cmath>

#ifdef _DEBUG
#include "imgui.h"
#endif

namespace {
	/// <summary>装備画面の細かい配置（UI 座標 1600×900 の [px]）・色の濃さ・回る輪の速さ（Hub.json の loadoutScreen.layout）</summary>
	struct LoadoutLayout {
		float tabGap = 4.0f; // タブどうしのすき間 [px]
		float listOffsetY = 36.0f; // 一覧をタブの下からどれだけ下に置くか [px]
		float levelDownArrowOffset = 150.0f; // 段階を下げる ◀ を行の右端からどれだけ左に置くか [px]
		float levelUpArrowOffset = 34.0f; // 段階を上げる ▶ を行の右端からどれだけ左に置くか [px]
		float backButtonBottomOffset = 78.0f; // 戻るボタンを画面の下端からどれだけ上に置くか [px]
		float backButtonWidth = 170.0f; // 戻るボタンの幅 [px]
		float backButtonHeight = 44.0f; // 戻るボタンの高さ [px]
		float rightPanelBottomMargin = 110.0f; // 右のパネルの下の余白 [px]
		float arrowTipOffsetRatio = 0.25f; // 三角の根元を中心からずらす量（大きさに対する割合）
		float scanlineAlpha = 0.025f; // 走査線の不透明度
		float scanlineSpacing = 6.0f; // 走査線の間隔 [px]
		float ringCenterY = 0.48f; // 中央の点の輪の中心の高さ（画面の高さに対する割合）
		float ringAlpha = 0.16f; // 中央の点の輪の不透明度
		float ringRadiusRatio = 0.42f; // 中央の点の輪の半径（画面の高さに対する割合）
		int ringDotsPerSegment = 36; // 中央の点の輪の 1 区切りの点の数
		int ringDotsShownPerSegment = 32; // 中央の点の輪の 1 区切りのうち描く点の数（残りが切れ目）
		float ringSpinSpeed = 0.05f; // 中央の点の輪が回る速さ [rad/秒]
		int ringMajorDotInterval = 12; // 中央の点の輪で大きい点を置く間隔 [点]
		float ringMajorDotSize = 4.0f; // 中央の点の輪の大きい点の大きさ [px]
		float ringMinorDotSize = 2.0f; // 中央の点の輪の小さい点の大きさ [px]
		float floorRingSpinSpeed = 0.1f; // 足元の輪が回る速さ [rad/秒]
		int floorRingDots = 160; // 足元の輪（真ん中）の点の数
		float floorRingAlpha = 0.55f; // 足元の輪（真ん中）の不透明度
		float floorRingDotSize = 3.0f; // 足元の輪（真ん中）の点の大きさ [px]
		float floorInnerRingRadiusRatio = 0.78f; // 足元の内の輪の半径（真ん中の輪に対する割合）
		int floorInnerRingDots = 120; // 足元の内の輪の点の数
		float floorInnerRingAlpha = 0.25f; // 足元の内の輪の不透明度
		float floorSubRingDotSize = 2.0f; // 足元の内・外の輪の点の大きさ [px]
		float floorOuterRingRadiusRatio = 1.25f; // 足元の外の輪の半径（真ん中の輪に対する割合）
		int floorOuterRingDots = 200; // 足元の外の輪の点の数
		float floorOuterRingAlpha = 0.12f; // 足元の外の輪の不透明度
		float collapseSquashEnd = 0.6f; // 切れる演出の前半（縦に潰れる）が終わる進み（0〜1）
		float collapseShrinkSpan = 0.4f; // 切れる演出の後半（横線が縮む）の長さ（進み 0〜1）
		float minCollapseScaleX = 0.002f; // 横線が縮み切ったときの横の倍率の下限
		float collapsedScaleY = 0.004f; // 縦に潰れ切ったときの縦の倍率
		float panelFlickerSeconds = 0.2f; // パネルがチカチカして出る長さ [秒]
		float titleY = 38.0f; // 見出し「機体設定」の上端 [px]
		float titleScale = 0.9f; // 見出し「機体設定」の文字の大きさ
		float messageScaleBoost = 0.05f; // 上の中央の案内の文字を小さい文字より大きくする量
		float messageY = 50.0f; // 上の中央の案内の上端 [px]
		float messageAlpha = 0.8f; // 上の中央の案内の不透明度
		float headerLineY = 90.0f; // 見出しの下の横の線の高さ [px]
		float headerLineThickness = 2.0f; // 見出しの下の横の線の太さ [px]
		float headerLineAlpha = 0.6f; // 見出しの下の横の線の不透明度
		float panelFillRed = 0.01f; // パネルの暗い塗りの赤
		float panelFillGreen = 0.05f; // パネルの暗い塗りの緑
		float panelFillBlue = 0.03f; // パネルの暗い塗りの青
		float panelFillAlpha = 0.62f; // パネルの暗い塗りの不透明度
		float selectedTabAlpha = 0.85f; // 選んだタブの塗りの不透明度
		float selectedTabGlow = 0.4f; // 選んだタブの光の強さ
		float frameThickness = 1.5f; // パネル・タブ・ボタンの枠の太さ [px]
		float darkTextGreen = 0.08f; // 明るい塗りの上に置く暗い文字の緑
		float darkTextBlue = 0.04f; // 明るい塗りの上に置く暗い文字の青
		float tabTextAlpha = 0.8f; // 選んでいないタブの文字の不透明度
		float fontPixelHeight = 32.0f; // TextRenderer のフォントの高さ（文字の大きさ 1 のとき）[px]
		float captionOffsetY = 8.0f; // 英字の見出しをタブの下からどれだけ下に置くか [px]
		float captionInsetX = 4.0f; // 英字の見出しの左の余白 [px]
		float captionAlpha = 0.6f; // 英字の見出しの不透明度
		float captionLineOffsetY = 22.0f; // 並びの線を英字の見出しからどれだけ下に置くか [px]
		float selectedItemAlpha = 0.16f; // 選んだ行の塗りの不透明度
		float selectedItemGlow = 0.12f; // 選んだ行の光の強さ
		float selectedItemFrameThickness = 2.0f; // 選んだ行の枠の太さ [px]
		float equippedBadgeWidth = 26.0f; // 付けている物の E の札の幅 [px]
		float equippedBadgeAlpha = 0.9f; // E の札の不透明度
		float equippedBadgeGlow = 0.4f; // E の札の光の強さ
		float equippedLetterOffsetX = 6.0f; // E の文字を札の左からどれだけ右に置くか [px]
		float equippedLetterOffsetY = 8.0f; // E の文字を札の上からどれだけ下に置くか [px]
		float equippedLetterScale = 0.6f; // E の文字の大きさ
		float itemTextOffsetX = 40.0f; // 行の文字を行の左からどれだけ右に置くか [px]
		float itemNameOffsetY = 12.0f; // 名前を行の上からどれだけ下に置くか [px]
		float unselectedTextAlpha = 0.8f; // 選んでいない行の名前の不透明度
		float unselectedGlowRatio = 0.3f; // 選んでいない行の名前の光の強さ（選んだ行に対する割合）
		float itemSummaryOffsetY = 52.0f; // 要約を行の上からどれだけ下に置くか [px]
		float itemSummaryAlpha = 0.55f; // 要約の不透明度
		float levelArrowSize = 18.0f; // 段階の ◀ ▶ の大きさ [px]
		float levelArrowIdleAlpha = 0.7f; // 段階の ◀ ▶ を指していないときの不透明度
		float levelArrowHoverGlow = 1.5f; // 段階の ◀ ▶ を指しているときの光の強さ
		float panelPaddingX = 16.0f; // 右のパネルの左右の余白 [px]
		float sectionBarAlpha = 0.8f; // 欄の見出しの帯の不透明度
		float sectionBarGlow = 0.35f; // 欄の見出しの帯の光の強さ
		float sectionTitleOffsetY = 3.0f; // 欄の見出しの文字を帯の上からどれだけ下に置くか [px]
		float sectionGap = 8.0f; // 欄の見出しの帯の下のすき間 [px]
		float frameLabelAlpha = 0.85f; // フレームの欄・素材の行の名前の不透明度
		float frameValueGlowRatio = 0.4f; // 変わらない値の光の強さ（文字の光に対する割合）
		float changeArrowGap = 8.0f; // 替えた後の値と「→」の間 [px]
		float oldValueAlpha = 0.6f; // 「→」と今の値の不透明度
		float oldValueGap = 16.0f; // 「→」と今の値の間 [px]
		float statRowHeight = 34.0f; // フレームの欄・性能の 1 行の高さ [px]
		float sectionExtraGap = 10.0f; // 欄と欄の間に足すすき間 [px]
		float nameScaleBoost = 0.06f; // 右のパネルの名前を一覧の名前より大きくする量
		float nameRowHeight = 46.0f; // 右のパネルの名前の行の高さ [px]
		float statIndentX = 8.0f; // 性能・素材の行の左の字下げ [px]
		float statScaleBoost = 0.04f; // 性能・素材の行の文字を小さい文字より大きくする量
		float statLabelAlpha = 0.8f; // 性能の名前・初期装備の文字の不透明度
		float statValueGlowRatio = 0.3f; // 性能の値の光の強さ（文字の光に対する割合）
		float rowUnderlineOffsetY = 27.0f; // 行の下の線を行の上からどれだけ下に置くか [px]
		float rowUnderlineAlpha = 0.7f; // 行の下の線の不透明度
		float descriptionBottomMargin = 28.0f; // 説明文を「作成／強化に必要」の欄からどれだけ離すか [px]
		float descriptionAlpha = 0.7f; // 説明文の不透明度
		float descriptionLineHeight = 25.0f; // 説明文の行の高さ [px]
		float costBottomPadding = 8.0f; // 「作成／強化に必要」の欄の下の余白 [px]
		float costMarkOffsetY = 7.0f; // 素材の色の印を行の上からどれだけ下に置くか [px]
		float costMarkSize = 12.0f; // 素材の色の印の一辺 [px]
		float costMarkGlow = 0.4f; // 素材の色の印の光の強さ
		float costLabelOffsetX = 30.0f; // 素材の名前を左からどれだけ右に置くか [px]
		float backHoverAlpha = 0.25f; // 戻るボタンを指しているときの塗りの不透明度
		float backHoverGlow = 0.3f; // 戻るボタンを指しているときの光の強さ
		float backArrowOffsetX = 24.0f; // 戻るボタンの ◀ をボタンの左からどれだけ右に置くか [px]
		float backArrowSize = 16.0f; // 戻るボタンの ◀ の大きさ [px]
		float backLabelOffsetX = 48.0f; // 「戻る」をボタンの左からどれだけ右に置くか [px]
		float backLabelGlowRatio = 0.6f; // 戻るボタンを指しているときの文字の光の強さ（文字の光に対する割合）
		float hintScale = 0.45f; // 右下の操作の案内の文字の大きさ
		float hintBottomOffset = 66.0f; // 右下の操作の案内を画面の下端からどれだけ上に置くか [px]
		float hintAlpha = 0.6f; // 右下の操作の案内の不透明度
		float nameScale = 0.72f;
		float smallScale = 0.5f;
		float labelScale = 0.58f;
		float sectionHeight = 28.0f;
		float size = 30.0f;
		float strip = 2.0f; // 縦の細い帯を並べた三角（根元が高く、先が低い）
		float row = 30.0f;

		/// <summary>キーと変数の一覧（JsonTuning::Load / Save に通す）</summary>
		/// <param name="v">JsonTuning::Reader か Writer</param>
		template <class Visitor>
		void Visit(Visitor& v) {
			v("tabGap", tabGap);
			v("listOffsetY", listOffsetY);
			v("levelDownArrowOffset", levelDownArrowOffset);
			v("levelUpArrowOffset", levelUpArrowOffset);
			v("backButtonBottomOffset", backButtonBottomOffset);
			v("backButtonWidth", backButtonWidth);
			v("backButtonHeight", backButtonHeight);
			v("rightPanelBottomMargin", rightPanelBottomMargin);
			v("arrowTipOffsetRatio", arrowTipOffsetRatio);
			v("scanlineAlpha", scanlineAlpha);
			v("scanlineSpacing", scanlineSpacing);
			v("ringCenterY", ringCenterY);
			v("ringAlpha", ringAlpha);
			v("ringRadiusRatio", ringRadiusRatio);
			v("ringDotsPerSegment", ringDotsPerSegment);
			v("ringDotsShownPerSegment", ringDotsShownPerSegment);
			v("ringSpinSpeed", ringSpinSpeed);
			v("ringMajorDotInterval", ringMajorDotInterval);
			v("ringMajorDotSize", ringMajorDotSize);
			v("ringMinorDotSize", ringMinorDotSize);
			v("floorRingSpinSpeed", floorRingSpinSpeed);
			v("floorRingDots", floorRingDots);
			v("floorRingAlpha", floorRingAlpha);
			v("floorRingDotSize", floorRingDotSize);
			v("floorInnerRingRadiusRatio", floorInnerRingRadiusRatio);
			v("floorInnerRingDots", floorInnerRingDots);
			v("floorInnerRingAlpha", floorInnerRingAlpha);
			v("floorSubRingDotSize", floorSubRingDotSize);
			v("floorOuterRingRadiusRatio", floorOuterRingRadiusRatio);
			v("floorOuterRingDots", floorOuterRingDots);
			v("floorOuterRingAlpha", floorOuterRingAlpha);
			v("collapseSquashEnd", collapseSquashEnd);
			v("collapseShrinkSpan", collapseShrinkSpan);
			v("minCollapseScaleX", minCollapseScaleX);
			v("collapsedScaleY", collapsedScaleY);
			v("panelFlickerSeconds", panelFlickerSeconds);
			v("titleY", titleY);
			v("titleScale", titleScale);
			v("messageScaleBoost", messageScaleBoost);
			v("messageY", messageY);
			v("messageAlpha", messageAlpha);
			v("headerLineY", headerLineY);
			v("headerLineThickness", headerLineThickness);
			v("headerLineAlpha", headerLineAlpha);
			v("panelFillRed", panelFillRed);
			v("panelFillGreen", panelFillGreen);
			v("panelFillBlue", panelFillBlue);
			v("panelFillAlpha", panelFillAlpha);
			v("selectedTabAlpha", selectedTabAlpha);
			v("selectedTabGlow", selectedTabGlow);
			v("frameThickness", frameThickness);
			v("darkTextGreen", darkTextGreen);
			v("darkTextBlue", darkTextBlue);
			v("tabTextAlpha", tabTextAlpha);
			v("fontPixelHeight", fontPixelHeight);
			v("captionOffsetY", captionOffsetY);
			v("captionInsetX", captionInsetX);
			v("captionAlpha", captionAlpha);
			v("captionLineOffsetY", captionLineOffsetY);
			v("selectedItemAlpha", selectedItemAlpha);
			v("selectedItemGlow", selectedItemGlow);
			v("selectedItemFrameThickness", selectedItemFrameThickness);
			v("equippedBadgeWidth", equippedBadgeWidth);
			v("equippedBadgeAlpha", equippedBadgeAlpha);
			v("equippedBadgeGlow", equippedBadgeGlow);
			v("equippedLetterOffsetX", equippedLetterOffsetX);
			v("equippedLetterOffsetY", equippedLetterOffsetY);
			v("equippedLetterScale", equippedLetterScale);
			v("itemTextOffsetX", itemTextOffsetX);
			v("itemNameOffsetY", itemNameOffsetY);
			v("unselectedTextAlpha", unselectedTextAlpha);
			v("unselectedGlowRatio", unselectedGlowRatio);
			v("itemSummaryOffsetY", itemSummaryOffsetY);
			v("itemSummaryAlpha", itemSummaryAlpha);
			v("levelArrowSize", levelArrowSize);
			v("levelArrowIdleAlpha", levelArrowIdleAlpha);
			v("levelArrowHoverGlow", levelArrowHoverGlow);
			v("panelPaddingX", panelPaddingX);
			v("sectionBarAlpha", sectionBarAlpha);
			v("sectionBarGlow", sectionBarGlow);
			v("sectionTitleOffsetY", sectionTitleOffsetY);
			v("sectionGap", sectionGap);
			v("frameLabelAlpha", frameLabelAlpha);
			v("frameValueGlowRatio", frameValueGlowRatio);
			v("changeArrowGap", changeArrowGap);
			v("oldValueAlpha", oldValueAlpha);
			v("oldValueGap", oldValueGap);
			v("statRowHeight", statRowHeight);
			v("sectionExtraGap", sectionExtraGap);
			v("nameScaleBoost", nameScaleBoost);
			v("nameRowHeight", nameRowHeight);
			v("statIndentX", statIndentX);
			v("statScaleBoost", statScaleBoost);
			v("statLabelAlpha", statLabelAlpha);
			v("statValueGlowRatio", statValueGlowRatio);
			v("rowUnderlineOffsetY", rowUnderlineOffsetY);
			v("rowUnderlineAlpha", rowUnderlineAlpha);
			v("descriptionBottomMargin", descriptionBottomMargin);
			v("descriptionAlpha", descriptionAlpha);
			v("descriptionLineHeight", descriptionLineHeight);
			v("costBottomPadding", costBottomPadding);
			v("costMarkOffsetY", costMarkOffsetY);
			v("costMarkSize", costMarkSize);
			v("costMarkGlow", costMarkGlow);
			v("costLabelOffsetX", costLabelOffsetX);
			v("backHoverAlpha", backHoverAlpha);
			v("backHoverGlow", backHoverGlow);
			v("backArrowOffsetX", backArrowOffsetX);
			v("backArrowSize", backArrowSize);
			v("backLabelOffsetX", backLabelOffsetX);
			v("backLabelGlowRatio", backLabelGlowRatio);
			v("hintScale", hintScale);
			v("hintBottomOffset", hintBottomOffset);
			v("hintAlpha", hintAlpha);
			v("nameScale", nameScale);
			v("smallScale", smallScale);
			v("labelScale", labelScale);
			v("sectionHeight", sectionHeight);
			v("size", size);
			v("strip", strip);
			v("row", row);
		}
	};

	// 今の細かい配置（LoadTuning で Hub.json の loadoutScreen.layout から読む）
	LoadoutLayout loadoutLayout;

	using LoadoutUi::Format;
	using LoadoutUi::kPercentScale;
	// この w 以下はカメラの後ろとみなす
	constexpr float kMinClipW = 1e-4f;
	// UTF-8 の 1 バイト文字の先頭のバイトの上限（これ未満）
	constexpr int kUtf8SingleByteLimit = 0x80;
	// UTF-8 の 2 バイト文字の先頭を見分けるために右へずらす量 [ビット]
	constexpr int kUtf8Lead2Shift = 5;
	// UTF-8 の 2 バイト文字の先頭のビット（110）
	constexpr int kUtf8Lead2Pattern = 0x6;
	// UTF-8 の 3 バイト文字の先頭を見分けるために右へずらす量 [ビット]
	constexpr int kUtf8Lead3Shift = 4;
	// UTF-8 の 3 バイト文字の先頭のビット（1110）
	constexpr int kUtf8Lead3Pattern = 0xE;
	// UTF-8 の 4 バイト文字の先頭を見分けるために右へずらす量 [ビット]
	constexpr int kUtf8Lead4Shift = 3;
	// UTF-8 の 4 バイト文字の先頭のビット（11110）
	constexpr int kUtf8Lead4Pattern = 0x1E;
	// 緑ネオンの色の初期値
	constexpr Vector4 kDefaultColor = { 0.35f, 1.0f, 0.6f, 1.0f };
	// 暗い緑の色の初期値
	constexpr Vector4 kDefaultDimColor = { 0.12f, 0.4f, 0.22f, 1.0f };
	// 値が上がるときの色の初期値
	constexpr Vector4 kDefaultUpColor = { 0.55f, 1.0f, 0.95f, 1.0f };
	// 値が下がるときの色の初期値
	constexpr Vector4 kDefaultDownColor = { 1.0f, 0.45f, 0.4f, 1.0f };
	// 背景の色の初期値
	constexpr Vector4 kDefaultBackdropColor = { 0.006f, 0.016f, 0.024f, 1.0f };
	// 文字の光の強さの初期値
	constexpr float kDefaultTextGlow = 1.4f;
	// 左右の余白の初期値 [px]
	constexpr float kDefaultMarginX = 48.0f;
	// パネルの上端の初期値 [px]
	constexpr float kDefaultTopY = 112.0f;
	// 左のパネルの幅の初期値 [px]
	constexpr float kDefaultLeftWidth = 430.0f;
	// 右のパネルの幅の初期値 [px]
	constexpr float kDefaultRightWidth = 450.0f;
	// タブの高さの初期値 [px]
	constexpr float kDefaultTabHeight = 54.0f;
	// 一覧の 1 行の高さの初期値 [px]
	constexpr float kDefaultItemHeight = 86.0f;
	// 一覧の行どうしのすき間の初期値 [px]
	constexpr float kDefaultItemGap = 8.0f;
	// パネルが順に出る間隔の初期値 [秒]
	constexpr float kDefaultPanelStagger = 0.08f;
	// 見出しの線を右端からどれだけ手前で止めるかの初期値 [px]
	constexpr float kDefaultHeaderLineRightInset = 400.0f;
	// 強化と呼ぶ最初の段階
	constexpr int kFirstUpgradeLevel = 2;
	// 右下の操作の案内の文（キーの名前のあいだに挟む）
	constexpr const char* kHintSeparator = " / ";
	constexpr const char* kHintTab = "：タブ   ";
	constexpr const char* kHintSelect = "：選択   ";
	constexpr const char* kHintEquip = "：装備   ";
	constexpr const char* kHintLevel = "：段階   ";
	constexpr const char* kHintBack = "：戻る   ";
	constexpr const char* kHintRotateKeyboard = "ドラッグ：回転";
	constexpr const char* kHintRotateGamepad = "右スティック：回転";

	/// <summary>右下の操作の案内の 1 区切り（キーの名前か文）</summary>
	struct HintSegment {
		std::string text;
		Vector4 color;
	};

	// 入力アクションをまだ受け取っていないときの技のキーの名前（パッドの既定の割り当て）
	constexpr const char* kFlightSkillFallbackKey = "RB";

	// 基準の値が読めないときの値（player.json の既定と同じ）
	constexpr int kFallbackAttack = 10;
	constexpr int kFallbackMaxHp = 100;

	/// <summary>0〜1 に切る</summary>
	/// <param name="t">入力</param>
	/// <returns>0〜1 の値</returns>
	float Clamp01(float t) {
		return std::clamp(t, 0.0f, 1.0f);
	}
	/// <summary>色の α に倍率を掛ける</summary>
	/// <param name="c">元の色</param>
	/// <param name="alpha">α に掛ける倍率</param>
	/// <returns>α だけ変えた色</returns>
	Vector4 WithAlpha(const Vector4& c, float alpha) {
		return { c.x, c.y, c.z, c.w * alpha };
	}

	/// <summary>ワールドの点を UI の画面の座標へ投影する</summary>
	/// <param name="camera">投影に使うカメラ</param>
	/// <param name="p">ワールドの点</param>
	/// <param name="screen">UI の画面の大きさ [px]</param>
	/// <param name="out">画面の座標 [px] の受け取り先</param>
	/// <returns>カメラの後ろなら false</returns>
	bool ProjectToScreen(const Camera& camera, const Vector3& p, const Vector2& screen, Vector2& out) {
		const Matrix4x4& vp = camera.GetViewProjectionMatrix();
		const float x = p.x * vp.m[0][0] + p.y * vp.m[1][0] + p.z * vp.m[2][0] + vp.m[3][0];
		const float y = p.x * vp.m[0][1] + p.y * vp.m[1][1] + p.z * vp.m[2][1] + vp.m[3][1];
		const float w = p.x * vp.m[0][3] + p.y * vp.m[1][3] + p.z * vp.m[2][3] + vp.m[3][3];
		if (w <= kMinClipW) {
			return false;
		}
		out = { (x / w * 0.5f + 0.5f) * screen.x, (0.5f - y / w * 0.5f) * screen.y };
		return true;
	}

	/// <summary>UTF-8 の 1 文字のバイト数を先頭のバイトから求める</summary>
	/// <param name="lead">文字の先頭のバイト</param>
	/// <returns>バイト数 1〜4（不正なバイトは 1）</returns>
	size_t CharLength(unsigned char lead) {
		if (lead < kUtf8SingleByteLimit) {
			return 1;
		}
		if ((lead >> kUtf8Lead2Shift) == kUtf8Lead2Pattern) {
			return 2;
		}
		if ((lead >> kUtf8Lead3Shift) == kUtf8Lead3Pattern) {
			return 3;
		}
		if ((lead >> kUtf8Lead4Shift) == kUtf8Lead4Pattern) {
			return 4;
		}
		return 1;
	}
}

LoadoutScreen::LoadoutScreen()
	: tabs_{ std::make_unique<MainWeaponTab>(), std::make_unique<ShieldTab>(), std::make_unique<FlightUnitTab>() } {
	ResetToDefaults();
}

void LoadoutScreen::ResetToDefaults() {
	color_ = kDefaultColor;
	dimColor_ = kDefaultDimColor;
	upColor_ = kDefaultUpColor;
	downColor_ = kDefaultDownColor;
	backdropColor_ = kDefaultBackdropColor;
	textGlow_ = kDefaultTextGlow;
	lineGlow_ = 1.0f;
	marginX_ = kDefaultMarginX;
	topY_ = kDefaultTopY;
	leftWidth_ = kDefaultLeftWidth;
	rightWidth_ = kDefaultRightWidth;
	tabHeight_ = kDefaultTabHeight;
	itemHeight_ = kDefaultItemHeight;
	itemGap_ = kDefaultItemGap;
	panelStagger_ = kDefaultPanelStagger;
	headerLineRightInset_ = kDefaultHeaderLineRightInset;
	unitTexts_[static_cast<size_t>(FlightUnitKind::Wings)] = { "初期の羽根", "",
		"最初から付いている羽根。機動力を上げるだけで、RB の技は無い。" };
	unitTexts_[static_cast<size_t>(FlightUnitKind::Assault)] = { "攻撃ユニット", "ファンネル展開",
		"背中のファンネルがレティクルの先へ自動で支援射撃する。RB でファンネル 4 基を放ち、狙った敵を優先して撃つ。" };
	unitTexts_[static_cast<size_t>(FlightUnitKind::Guard)] = { "防御ユニット", "耐久バリア",
		"一定の間隔で被ダメージを軽減する。RB で耐久力付きのバリアを張り、敵弾を消す。バリアの間はジャスト回避が起きない。" };
	unitTexts_[static_cast<size_t>(FlightUnitKind::Mobility)] = { "機動ユニット", "時間減速",
		"移動が速くなり、ジャスト回避の受付が延びる。RB で数秒だけ世界を遅くし、自分は普通の速さで動ける。" };
}

void LoadoutScreen::Open() {
	tab_ = kTabMain;
	const LoadoutState* loadout = gameSession_->GetLoadoutState();
	for (int t = 0; t < kTabCount; ++t) {
		cursor_[t] = (std::max)(tabs_[static_cast<size_t>(t)]->GetEquippedIndex(*loadout), 0);
	}
	hoverArrow_ = 0;
	hoverBack_ = false;
}

//==================== 一覧 ====================

const LoadoutTab& LoadoutScreen::CurrentTab() const {
	return *tabs_[static_cast<size_t>(tab_)];
}

LoadoutTabView LoadoutScreen::MakeTabView(const FlightUnitPart* unit) const {
	LoadoutTabView view;
	view.loadout = gameSession_->GetLoadoutState();
	view.unit = unit;
	view.unitTexts = &unitTexts_;
	view.skillKeyName = FlightSkillKeyName();
	return view;
}

bool LoadoutScreen::Equip(int index) {
	LoadoutState* loadout = gameSession_->GetLoadoutState();
	if (index == CurrentTab().GetEquippedIndex(*loadout)) {
		return false;
	}
	return CurrentTab().Equip(index, *loadout);
}

bool LoadoutScreen::ChangeLevel(int index, int delta) {
	return CurrentTab().ChangeLevel(index, delta, *gameSession_->GetLoadoutState());
}

//==================== 値 ====================

LoadoutScreen::FrameStats LoadoutScreen::ComputeFrame(int index, const FlightUnitPart* unit) const {
	// ゲームと同じ計算（StagePlayScene::ScaledPlayerAttack / UpdateFlightUnit）。index が負なら付けている物のまま
	const LoadoutState* loadout = gameSession_->GetLoadoutState();
	LoadoutPreview preview;
	preview.weapon = loadout->GetMainWeapon();
	preview.shield = loadout->GetShield();
	preview.kind = loadout->GetFlightUnit();
	if (index >= 0) {
		CurrentTab().ApplyPreview(index, preview);
	}
	const MainWeaponDef* weapon = preview.weapon;
	const ShieldDef* shield = preview.shield;
	int baseAttack = kFallbackAttack;
	int baseHp = kFallbackMaxHp;
	if (const PrefabDef* player = PrefabManager::GetInstance()->Find("player")) {
		if (player->hasAttackPower) {
			baseAttack = player->attackPower;
		}
		if (player->hasHP) {
			baseHp = player->maxHP;
		}
	}
	const FlightUnitSkill* skill = unit ? unit->GetSkill(preview.kind) : nullptr;
	const float attackScale = skill ? skill->GetAttackScale() : 1.0f;
	const float hpScale = skill ? skill->GetMaxHpScale() : 1.0f;
	const float moveScale = skill ? skill->GetMoveSpeedScale() : 1.0f;

	FrameStats s;
	const int attack = baseAttack + (weapon ? weapon->attackBonus : 0);
	s.attack = attack > 0 ? (std::max)(1, static_cast<int>(std::lround(static_cast<float>(attack) * attackScale))) : 0;
	s.maxHp = static_cast<int>(std::lround(static_cast<float>(baseHp + (shield ? shield->maxHpAdd : 0)) * hpScale));
	s.moveScale = (shield ? shield->moveSpeedScale : 1.0f) * moveScale;
	return s;
}

//==================== 配置 ====================

LoadoutScreen::Rect LoadoutScreen::TabRect(int tab) const {
	const float w = leftWidth_ / static_cast<float>(kTabCount);
	return { marginX_ + w * static_cast<float>(tab), topY_, w - loadoutLayout.tabGap, tabHeight_ };
}

LoadoutScreen::Rect LoadoutScreen::ItemRect(int index) const {
	const float y0 = topY_ + tabHeight_ + loadoutLayout.listOffsetY;
	return { marginX_, y0 + (itemHeight_ + itemGap_) * static_cast<float>(index), leftWidth_, itemHeight_ };
}

LoadoutScreen::Rect LoadoutScreen::LevelArrowRect(int index, int direction) const {
	const Rect item = ItemRect(index);
	const float cy = item.y + item.height * 0.5f;
	const float cx = direction < 0 ? item.x + item.width - loadoutLayout.levelDownArrowOffset : item.x + item.width - loadoutLayout.levelUpArrowOffset;
	return { cx - loadoutLayout.size * 0.5f, cy - loadoutLayout.size * 0.5f, loadoutLayout.size, loadoutLayout.size };
}

LoadoutScreen::Rect LoadoutScreen::BackButtonRect(const Vector2& screen) const {
	return { marginX_, screen.y - loadoutLayout.backButtonBottomOffset, loadoutLayout.backButtonWidth, loadoutLayout.backButtonHeight };
}

LoadoutScreen::Rect LoadoutScreen::LeftPanelRect() const {
	const int count = CurrentTab().GetCount();
	const Rect last = ItemRect((std::max)(count - 1, 0));
	return { marginX_, topY_, leftWidth_, last.y + last.height - topY_ };
}

LoadoutScreen::Rect LoadoutScreen::RightPanelRect(const Vector2& screen) const {
	return { screen.x - marginX_ - rightWidth_, topY_, rightWidth_, screen.y - topY_ - loadoutLayout.rightPanelBottomMargin };
}

bool LoadoutScreen::IsOverPanel(const Vector2& position, const Vector2& screen) const {
	return LeftPanelRect().Contains(position) || RightPanelRect(screen).Contains(position)
		|| BackButtonRect(screen).Contains(position);
}

//==================== 入力 ====================

LoadoutScreen::Result LoadoutScreen::Update(InputManager* input, const UIPointer& pointer, const Vector2& screen,
	bool inputEnabled) {
	hoverArrow_ = 0;
	hoverBack_ = false;
	// 操作の案内と技のキーの名前は、最後に使った機器に合わせて Draw で引く
	actions_ = input ? input->GetActionMap() : nullptr;
	if (!inputEnabled || !input) {
		return Result::None;
	}
	InputActionMap* actions = input->GetActionMap();
	KeyboardInput* keyboard = input->GetKeyboard();
	ControllerInput* pad = input->GetController();
	SoundManager* sm = SoundManager::GetInstance();
	auto triggered = [actions](Action a) { return actions && actions->IsTriggered(static_cast<int>(a)); };
	auto key = [keyboard](BYTE k) { return keyboard && keyboard->TriggerKey(k); };
	auto button = [pad](WORD b) { return pad && pad->IsConnected() && pad->IsButtonTriggered(b); };

	const int count = CurrentTab().GetCount();
	int& cursor = cursor_[tab_];
	cursor = std::clamp(cursor, 0, (std::max)(count - 1, 0));

	// マウス：タブ・一覧・段階の ◀ ▶・戻る。一覧は動かしたときだけ選択を追う（止まったカーソルがキー操作を上書きしないように）
	if (pointer.valid) {
		for (int t = 0; t < kTabCount; ++t) {
			if (pointer.clicked && t != tab_ && TabRect(t).Contains(pointer.position)) {
				tab_ = t;
				sm->Play2DSound("se_ui_cursor");
				return Result::None;
			}
		}
		for (int i = 0; i < count; ++i) {
			if (!ItemRect(i).Contains(pointer.position)) {
				continue;
			}
			if (CurrentTab().HasLevel(i)) {
				if (LevelArrowRect(i, -1).Contains(pointer.position)) {
					hoverArrow_ = -1;
				}
				if (LevelArrowRect(i, +1).Contains(pointer.position)) {
					hoverArrow_ = +1;
				}
			}
			if (pointer.moved && cursor != i) {
				cursor = i;
				sm->Play2DSound("se_ui_cursor");
			}
			if (pointer.clicked) {
				cursor = i;
				if (hoverArrow_ != 0) {
					if (ChangeLevel(i, hoverArrow_)) {
						sm->Play2DSound("se_ui_cursor");
						return Result::LevelChanged;
					}
					return Result::None;
				}
				sm->Play2DSound("se_ui_decide");
				return Equip(i) ? Result::Equipped : Result::None;
			}
		}
		if (BackButtonRect(screen).Contains(pointer.position)) {
			hoverBack_ = true;
			if (pointer.clicked) {
				sm->Play2DSound("se_ui_cancel");
				return Result::Back;
			}
		}
	}

	// タブ：LB / RB・Q / E
	if (button(XINPUT_GAMEPAD_LEFT_SHOULDER) || key(DIK_Q)) {
		tab_ = (tab_ + kTabCount - 1) % kTabCount;
		sm->Play2DSound("se_ui_cursor");
		return Result::None;
	}
	if (button(XINPUT_GAMEPAD_RIGHT_SHOULDER) || key(DIK_E)) {
		tab_ = (tab_ + 1) % kTabCount;
		sm->Play2DSound("se_ui_cursor");
		return Result::None;
	}
	// 一覧：上下・W / S（端で回り込む）
	if (count > 0 && (triggered(Action::MenuDown) || key(DIK_S))) {
		cursor = (cursor + 1) % count;
		sm->Play2DSound("se_ui_cursor");
	}
	if (count > 0 && (triggered(Action::MenuUp) || key(DIK_W))) {
		cursor = (cursor + count - 1) % count;
		sm->Play2DSound("se_ui_cursor");
	}
	// 段階：左右・A / D（段階のある物だけ）
	if (CurrentTab().HasLevel(cursor)) {
		int delta = 0;
		if (triggered(Action::MenuLeft) || key(DIK_A)) {
			delta = -1;
		}
		if (triggered(Action::MenuRight) || key(DIK_D)) {
			delta = +1;
		}
		if (delta != 0 && ChangeLevel(cursor, delta)) {
			sm->Play2DSound("se_ui_cursor");
			return Result::LevelChanged;
		}
	}
	// 付ける：A・Enter・Space
	if (count > 0 && (triggered(Action::MenuConfirm) || key(DIK_SPACE))) {
		sm->Play2DSound("se_ui_decide");
		return Equip(cursor) ? Result::Equipped : Result::None;
	}
	// 戻る：B・BackSpace・Esc
	if (triggered(Action::MenuCancel) || key(DIK_ESCAPE)) {
		sm->Play2DSound("se_ui_cancel");
		return Result::Back;
	}
	return Result::None;
}

//==================== 描く ====================

void LoadoutScreen::Text(std::string_view text, const Vector2& pos, float scale, const Vector4& color, float glowStrength) {
	TextRenderer* tr = TextRenderer::GetInstance();
	tr->DrawText(text, pos, scale, color);
	if (glow_ && glowStrength > 0.0f) {
		tr->DrawTextGlow(text, pos, scale, { color.x * glowStrength, color.y * glowStrength, color.z * glowStrength, color.w });
	}
}

void LoadoutScreen::Rect4(const Rect& r, const Vector4& color, float glowStrength) {
	TextRenderer* tr = TextRenderer::GetInstance();
	tr->DrawRect({ r.x, r.y }, { r.width, r.height }, color);
	if (glow_ && glowStrength > 0.0f) {
		tr->DrawRectGlow({ r.x, r.y }, { r.width, r.height },
			{ color.x * glowStrength, color.y * glowStrength, color.z * glowStrength, color.w });
	}
}

void LoadoutScreen::Frame(const Rect& r, const Vector4& color, float thickness) {
	Rect4({ r.x, r.y, r.width, thickness }, color, 0.0f);
	Rect4({ r.x, r.y + r.height - thickness, r.width, thickness }, color, 0.0f);
	Rect4({ r.x, r.y, thickness, r.height }, color, 0.0f);
	Rect4({ r.x + r.width - thickness, r.y, thickness, r.height }, color, 0.0f);
}

void LoadoutScreen::Arrow(const Vector2& center, float size, bool right, const Vector4& color, float glowStrength) {
	const int steps = (std::max)(static_cast<int>(size * 0.5f / loadoutLayout.strip), 1);
	for (int s = 0; s < steps; ++s) {
		const float k = static_cast<float>(s) / static_cast<float>(steps);
		const float h = size * (1.0f - k);
		const float x = right ? center.x - size * loadoutLayout.arrowTipOffsetRatio + loadoutLayout.strip * static_cast<float>(s)
			: center.x + size * loadoutLayout.arrowTipOffsetRatio - loadoutLayout.strip * static_cast<float>(s + 1);
		Rect4({ x, center.y - h * 0.5f, loadoutLayout.strip, h }, color, glowStrength);
	}
}

std::vector<std::string> LoadoutScreen::Wrap(std::string_view text, float scale, float maxWidth) const {
	TextRenderer* tr = TextRenderer::GetInstance();
	std::vector<std::string> lines;
	std::string line;
	size_t i = 0;
	while (i < text.size()) {
		const size_t len = (std::min)(CharLength(static_cast<unsigned char>(text[i])), text.size() - i);
		const std::string_view ch = text.substr(i, len);
		i += len;
		if (ch == "\n") {
			lines.push_back(line);
			line.clear();
			continue;
		}
		std::string next = line;
		next.append(ch);
		if (!line.empty() && tr->MeasureWidth(next, scale) > maxWidth) {
			lines.push_back(line);
			line.assign(ch);
		} else {
			line = std::move(next);
		}
	}
	if (!line.empty()) {
		lines.push_back(line);
	}
	return lines;
}

void LoadoutScreen::DrawBackdrop(const Vector2& screen, const Camera& camera, const Vector3& floorCenter, float radius,
	float time) {
	TextRenderer* tr = TextRenderer::GetInstance();
	if (!tr->IsInitialized()) {
		return;
	}
	tr->DrawRect({ 0.0f, 0.0f }, { screen.x, screen.y }, backdropColor_);

	// 走査線のような横の細い線
	const Vector4 scan = WithAlpha(color_, loadoutLayout.scanlineAlpha);
	for (float y = 0.0f; y < screen.y; y += loadoutLayout.scanlineSpacing) tr->DrawRect({ 0.0f, y }, { screen.x, 1.0f }, scan);

	// 中央の点の輪（ゆっくり回る。コクピットの計器と同じ形）
	const Vector2 c = { screen.x * 0.5f, screen.y * loadoutLayout.ringCenterY };
	const Vector4 faint = WithAlpha(color_, loadoutLayout.ringAlpha);
	const float ring = screen.y * loadoutLayout.ringRadiusRatio;
	constexpr int kDots = 144;
	for (int i = 0; i < kDots; ++i) {
		if (i % loadoutLayout.ringDotsPerSegment >= loadoutLayout.ringDotsShownPerSegment) {
			continue;
		}
		const float a = static_cast<float>(i) / kDots * 2.0f * kPi + time * loadoutLayout.ringSpinSpeed;
		const float size = (i % loadoutLayout.ringMajorDotInterval == 0) ? loadoutLayout.ringMajorDotSize : loadoutLayout.ringMinorDotSize;
		tr->DrawRect({ c.x + std::cos(a) * ring - size * 0.5f, c.y + std::sin(a) * ring - size * 0.5f }, { size, size }, faint);
	}

	// 足元の輪（ワールドの円を画面へ。機体の後ろに描くので、体で隠れた所は見えない）
	auto drawFloorRing = [&](float r, int dots, const Vector4& color, float size) {
		for (int i = 0; i < dots; ++i) {
			const float a = static_cast<float>(i) / static_cast<float>(dots) * 2.0f * kPi - time * loadoutLayout.floorRingSpinSpeed;
			const Vector3 p = { floorCenter.x + std::cos(a) * r, floorCenter.y, floorCenter.z + std::sin(a) * r };
			Vector2 s;
			if (!ProjectToScreen(camera, p, screen, s)) {
				continue;
			}
			tr->DrawRect({ s.x - size * 0.5f, s.y - size * 0.5f }, { size, size }, color);
		}
	};
	drawFloorRing(radius, loadoutLayout.floorRingDots, WithAlpha(color_, loadoutLayout.floorRingAlpha), loadoutLayout.floorRingDotSize);
	drawFloorRing(radius * loadoutLayout.floorInnerRingRadiusRatio, loadoutLayout.floorInnerRingDots, WithAlpha(color_, loadoutLayout.floorInnerRingAlpha), loadoutLayout.floorSubRingDotSize);
	drawFloorRing(radius * loadoutLayout.floorOuterRingRadiusRatio, loadoutLayout.floorOuterRingDots, WithAlpha(color_, loadoutLayout.floorOuterRingAlpha), loadoutLayout.floorSubRingDotSize);
}

void LoadoutScreen::Draw(const Vector2& screen, float uiTime, float collapse, const FlightUnitPart* unit, bool glow) {
	TextRenderer* tr = TextRenderer::GetInstance();
	if (!tr->IsInitialized() || uiTime < 0.0f || collapse >= 1.0f) {
		return;
	}
	glow_ = glow;

	// 戻るときはコクピットの UI と同じく、ブラウン管が切れるように縦に潰れて点になる
	const Vector2 center = { screen.x * 0.5f, screen.y * 0.5f };
	if (collapse > 0.0f) {
		const float squash = Clamp01(collapse / loadoutLayout.collapseSquashEnd);
		const float shrink = Clamp01((collapse - loadoutLayout.collapseSquashEnd) / loadoutLayout.collapseShrinkSpan);
		tr->SetTransform(center, { (std::max)(1.0f - shrink * shrink, loadoutLayout.minCollapseScaleX), 1.0f + (loadoutLayout.collapsedScaleY - 1.0f) * squash * squash });
	}

	const float leftAppear = CockpitReveal::Flicker(uiTime, loadoutLayout.panelFlickerSeconds);
	const float rightAppear = CockpitReveal::Flicker(uiTime - panelStagger_, loadoutLayout.panelFlickerSeconds);
	const float footerAppear = CockpitReveal::Flicker(uiTime - panelStagger_ * 2.0f, loadoutLayout.panelFlickerSeconds);

	// 見出し：左上に「機体設定」、上の中央に案内、下に横の線
	if (leftAppear > 0.0f) {
		Text("機体設定", { marginX_, loadoutLayout.titleY }, loadoutLayout.titleScale, WithAlpha(color_, leftAppear), textGlow_);
		const char* message = CurrentTab().GetGuide();
		const float mw = tr->MeasureWidth(message, loadoutLayout.smallScale + loadoutLayout.messageScaleBoost);
		Text(message, { (screen.x - mw) * 0.5f, loadoutLayout.messageY }, loadoutLayout.smallScale + loadoutLayout.messageScaleBoost, WithAlpha(color_, loadoutLayout.messageAlpha * leftAppear), 0.0f);
		// 右上の所持エーテルの枠（HubEtherBet::DrawHandPanel）に掛からないよう、その手前で止める
		Rect4({ marginX_, loadoutLayout.headerLineY, screen.x - marginX_ - headerLineRightInset_, loadoutLayout.headerLineThickness }, WithAlpha(color_, loadoutLayout.headerLineAlpha * leftAppear), lineGlow_);
	}
	if (leftAppear > 0.0f) {
		DrawLeft(leftAppear, unit);
	}
	if (rightAppear > 0.0f) {
		DrawRight(screen, rightAppear, unit);
	}
	if (footerAppear > 0.0f) {
		DrawFooter(screen, footerAppear);
	}

	tr->ResetTransform();
}

void LoadoutScreen::DrawLeft(float appear, const FlightUnitPart* unit) {
	TextRenderer* tr = TextRenderer::GetInstance();
	const Vector4 panelFill = { loadoutLayout.panelFillRed, loadoutLayout.panelFillGreen, loadoutLayout.panelFillBlue, loadoutLayout.panelFillAlpha * appear };

	// タブ
	for (int t = 0; t < kTabCount; ++t) {
		const Rect r = TabRect(t);
		const bool selected = (t == tab_);
		Rect4(r, selected ? WithAlpha(color_, loadoutLayout.selectedTabAlpha * appear) : panelFill, selected ? loadoutLayout.selectedTabGlow : 0.0f);
		Frame(r, WithAlpha(selected ? color_ : dimColor_, appear), loadoutLayout.frameThickness);
		const char* label = tabs_[static_cast<size_t>(t)]->GetLabel();
		const float lw = tr->MeasureWidth(label, loadoutLayout.labelScale);
		const Vector4 textColor = selected ? Vector4{ 0.0f, loadoutLayout.darkTextGreen, loadoutLayout.darkTextBlue, appear } : WithAlpha(color_, loadoutLayout.tabTextAlpha * appear);
		Text(label, { r.x + (r.width - lw) * 0.5f, r.y + (r.height - loadoutLayout.fontPixelHeight * loadoutLayout.labelScale) * 0.5f }, loadoutLayout.labelScale,
			textColor, 0.0f);
	}
	// 見出し（英字）と並びの線
	const float captionY = topY_ + tabHeight_ + loadoutLayout.captionOffsetY;
	Text(CurrentTab().GetCaption(), { marginX_ + loadoutLayout.captionInsetX, captionY }, loadoutLayout.smallScale, WithAlpha(color_, loadoutLayout.captionAlpha * appear), 0.0f);
	Rect4({ marginX_, captionY + loadoutLayout.captionLineOffsetY, leftWidth_, 1.0f }, WithAlpha(dimColor_, appear), 0.0f);

	// 一覧
	const LoadoutTab& tab = CurrentTab();
	const LoadoutTabView view = MakeTabView(unit);
	const int count = tab.GetCount();
	const int equipped = tab.GetEquippedIndex(*view.loadout);
	for (int i = 0; i < count; ++i) {
		const Rect r = ItemRect(i);
		const bool selected = (i == cursor_[tab_]);
		Rect4(r, selected ? WithAlpha(color_, loadoutLayout.selectedItemAlpha * appear) : panelFill, selected ? loadoutLayout.selectedItemGlow : 0.0f);
		Frame(r, WithAlpha(selected ? color_ : dimColor_, appear), selected ? loadoutLayout.selectedItemFrameThickness : 1.0f);
		// 付けている物に E の札
		if (i == equipped) {
			Rect4({ r.x, r.y, loadoutLayout.equippedBadgeWidth, r.height }, WithAlpha(color_, loadoutLayout.equippedBadgeAlpha * appear), loadoutLayout.equippedBadgeGlow);
			Text("E", { r.x + loadoutLayout.equippedLetterOffsetX, r.y + loadoutLayout.equippedLetterOffsetY }, loadoutLayout.equippedLetterScale, { 0.0f, loadoutLayout.darkTextGreen, loadoutLayout.darkTextBlue, appear }, 0.0f);
		}
		const float textX = r.x + loadoutLayout.itemTextOffsetX;
		Text(tab.GetName(i, view), { textX, r.y + loadoutLayout.itemNameOffsetY }, loadoutLayout.nameScale, WithAlpha(color_, (selected ? 1.0f : loadoutLayout.unselectedTextAlpha) * appear),
			selected ? textGlow_ : textGlow_ * loadoutLayout.unselectedGlowRatio);
		Text(tab.GetSummary(i, view), { textX, r.y + loadoutLayout.itemSummaryOffsetY }, loadoutLayout.smallScale, WithAlpha(color_, loadoutLayout.itemSummaryAlpha * appear), 0.0f);
		// 段階 ◀ Lv n ▶（飛行ユニット）
		if (tab.HasLevel(i)) {
			const int level = tab.GetLevel(i, *view.loadout);
			const Rect left = LevelArrowRect(i, -1);
			const Rect right = LevelArrowRect(i, +1);
			const bool hl = selected && hoverArrow_ < 0;
			const bool hr = selected && hoverArrow_ > 0;
			const bool canDown = level > 1;
			const bool canUp = level < LoadoutState::kMaxFlightUnitLevel;
			Arrow({ left.x + left.width * 0.5f, left.y + left.height * 0.5f }, loadoutLayout.levelArrowSize, false,
				WithAlpha(canDown ? color_ : dimColor_, (hl ? 1.0f : loadoutLayout.levelArrowIdleAlpha) * appear), hl ? loadoutLayout.levelArrowHoverGlow : 0.0f);
			Arrow({ right.x + right.width * 0.5f, right.y + right.height * 0.5f }, loadoutLayout.levelArrowSize, true,
				WithAlpha(canUp ? color_ : dimColor_, (hr ? 1.0f : loadoutLayout.levelArrowIdleAlpha) * appear), hr ? loadoutLayout.levelArrowHoverGlow : 0.0f);
			const std::string lv = Format("Lv %d", level);
			const float lvW = tr->MeasureWidth(lv, loadoutLayout.labelScale);
			const float midX = (left.x + left.width + right.x) * 0.5f;
			Text(lv, { midX - lvW * 0.5f, left.y + (left.height - loadoutLayout.fontPixelHeight * loadoutLayout.labelScale) * 0.5f }, loadoutLayout.labelScale,
				WithAlpha(color_, appear), selected ? textGlow_ * 0.5f : 0.0f);
		}
	}
}

void LoadoutScreen::DrawRight(const Vector2& screen, float appear, const FlightUnitPart* unit) {
	TextRenderer* tr = TextRenderer::GetInstance();
	const Rect panel = RightPanelRect(screen);
	Rect4(panel, { loadoutLayout.panelFillRed, loadoutLayout.panelFillGreen, loadoutLayout.panelFillBlue, loadoutLayout.panelFillAlpha * appear }, 0.0f);
	Frame(panel, WithAlpha(dimColor_, appear), loadoutLayout.frameThickness);
	const Vector4 dark = { 0.0f, loadoutLayout.darkTextGreen, loadoutLayout.darkTextBlue, appear };
	const float x0 = panel.x + loadoutLayout.panelPaddingX;
	const float x1 = panel.x + panel.width - loadoutLayout.panelPaddingX;
	float y = panel.y;

	auto section = [&](const char* title) {
		Rect4({ panel.x, y, panel.width, loadoutLayout.sectionHeight }, WithAlpha(color_, loadoutLayout.sectionBarAlpha * appear), loadoutLayout.sectionBarGlow);
		Text(title, { x0, y + loadoutLayout.sectionTitleOffsetY }, loadoutLayout.smallScale, dark, 0.0f);
		y += loadoutLayout.sectionHeight + loadoutLayout.sectionGap;
	};
	auto rightAligned = [&](const std::string& text, float right, float yy, float scale, const Vector4& color, float glow) {
		const float w = tr->MeasureWidth(text, scale);
		Text(text, { right - w, yy }, scale, color, glow);
		return w;
	};

	// フレームの合計：付けている物の値。カーソルの物に替えると変わるなら「今 → 替えた後」
	section("フレーム");
	const int cursor = cursor_[tab_];
	const FrameStats now = ComputeFrame(-1, unit);
	const FrameStats next = ComputeFrame(cursor, unit);
	auto frameRow = [&](const char* label, const std::string& nowText, const std::string& nextText, int compare) {
		Text(label, { x0, y }, loadoutLayout.labelScale, WithAlpha(color_, loadoutLayout.frameLabelAlpha * appear), 0.0f);
		if (compare == 0) {
			rightAligned(nowText, x1, y, loadoutLayout.labelScale, WithAlpha(color_, appear), textGlow_ * loadoutLayout.frameValueGlowRatio);
		} else {
			const Vector4 c = WithAlpha(compare > 0 ? upColor_ : downColor_, appear);
			const float w = rightAligned(nextText, x1, y, loadoutLayout.labelScale, c, textGlow_ * 0.5f);
			const float arrowW = rightAligned("→", x1 - w - loadoutLayout.changeArrowGap, y, loadoutLayout.labelScale, WithAlpha(color_, loadoutLayout.oldValueAlpha * appear), 0.0f);
			rightAligned(nowText, x1 - w - arrowW - loadoutLayout.oldValueGap, y, loadoutLayout.labelScale, WithAlpha(color_, loadoutLayout.oldValueAlpha * appear), 0.0f);
		}
		y += loadoutLayout.statRowHeight;
	};
	auto compareInt = [](int a, int b) { return b > a ? 1 : (b < a ? -1 : 0); };
	frameRow("攻撃力", Format("%d", now.attack), Format("%d", next.attack), compareInt(now.attack, next.attack));
	frameRow("HP 上限", Format("%d", now.maxHp), Format("%d", next.maxHp), compareInt(now.maxHp, next.maxHp));
	const int nowMove = static_cast<int>(std::lround(now.moveScale * kPercentScale));
	const int nextMove = static_cast<int>(std::lround(next.moveScale * kPercentScale));
	frameRow("移動速度", Format("%d%%", nowMove), Format("%d%%", nextMove), compareInt(nowMove, nextMove));
	y += loadoutLayout.sectionExtraGap;

	// カーソルの物：名前・性能・説明文
	const LoadoutTab& tab = CurrentTab();
	const LoadoutTabView view = MakeTabView(unit);
	section(tab.GetLabel());
	Text(tab.GetName(cursor, view), { x0, y }, loadoutLayout.nameScale + loadoutLayout.nameScaleBoost, WithAlpha(color_, appear), textGlow_);
	y += loadoutLayout.nameRowHeight;
	for (const LoadoutStatLine& line : tab.GetStats(cursor, view)) {
		Text(line.label, { x0 + loadoutLayout.statIndentX, y }, loadoutLayout.smallScale + loadoutLayout.statScaleBoost, WithAlpha(color_, loadoutLayout.statLabelAlpha * appear), 0.0f);
		rightAligned(line.value, x1, y, loadoutLayout.smallScale + loadoutLayout.statScaleBoost, WithAlpha(color_, appear), textGlow_ * loadoutLayout.statValueGlowRatio);
		Rect4({ x0, y + loadoutLayout.rowUnderlineOffsetY, x1 - x0, 1.0f }, WithAlpha(dimColor_, loadoutLayout.rowUnderlineAlpha * appear), 0.0f);
		y += loadoutLayout.statRowHeight;
	}
	y += loadoutLayout.sectionExtraGap;
	// 説明文は下の端の「作成／強化に必要」の欄にかからない所まで
	const float costHeight = DrawCost(panel, appear, true);
	for (const std::string& line : Wrap(tab.GetDescription(cursor, view), loadoutLayout.smallScale, x1 - x0)) {
		if (y > panel.y + panel.height - loadoutLayout.descriptionBottomMargin - costHeight) {
			break;
		}
		Text(line, { x0, y }, loadoutLayout.smallScale, WithAlpha(color_, loadoutLayout.descriptionAlpha * appear), 0.0f);
		y += loadoutLayout.descriptionLineHeight;
	}
	DrawCost(panel, appear, false);
}

float LoadoutScreen::DrawCost(const Rect& panel, float appear, bool measureOnly) {
	int level = 1;
	const CraftCost* cost = CurrentTab().FindCost(cursor_[tab_], *gameSession_->GetLoadoutState(), level);
	if (!cost) {
		return 0.0f;
	}

	const int rows = cost->initial ? 1 : static_cast<int>(cost->materials.size()) + 1;
	const float height = loadoutLayout.sectionHeight + loadoutLayout.sectionGap + loadoutLayout.row * static_cast<float>(rows) + loadoutLayout.costBottomPadding;
	if (measureOnly) {
		return height;
	}

	TextRenderer* tr = TextRenderer::GetInstance();
	const float x0 = panel.x + loadoutLayout.panelPaddingX;
	const float x1 = panel.x + panel.width - loadoutLayout.panelPaddingX;
	float y = panel.y + panel.height - height;
	const Vector4 dark = { 0.0f, loadoutLayout.darkTextGreen, loadoutLayout.darkTextBlue, appear };
	auto rightAligned = [&](const std::string& text, float yy, const Vector4& color) {
		const float w = tr->MeasureWidth(text, loadoutLayout.smallScale + loadoutLayout.statScaleBoost);
		Text(text, { x1 - w, yy }, loadoutLayout.smallScale + loadoutLayout.statScaleBoost, color, textGlow_ * loadoutLayout.statValueGlowRatio);
	};

	// 見出し：初期装備／作成に必要／Lv○ への強化に必要
	std::string title;
	if (cost->initial) {
		title = "入手";
	} else if (level >= kFirstUpgradeLevel) {
		title = Format("Lv%d への強化に必要", level);
	} else {
		title = "作成に必要";
	}
	Rect4({ panel.x, y, panel.width, loadoutLayout.sectionHeight }, WithAlpha(color_, loadoutLayout.sectionBarAlpha * appear), loadoutLayout.sectionBarGlow);
	Text(title, { x0, y + loadoutLayout.sectionTitleOffsetY }, loadoutLayout.smallScale, dark, 0.0f);
	y += loadoutLayout.sectionHeight + loadoutLayout.sectionGap;

	if (cost->initial) {
		Text("初期装備（最初から持っている）", { x0 + loadoutLayout.statIndentX, y }, loadoutLayout.smallScale + loadoutLayout.statScaleBoost, WithAlpha(color_, loadoutLayout.statLabelAlpha * appear), 0.0f);
		return height;
	}
	// 素材の行：アイテムの色の印＋名前、右に個数
	const LootCatalog* loot = LootCatalog::GetInstance();
	auto row = [&](const std::string& label, const Vector4& mark, const std::string& value) {
		Rect4({ x0 + loadoutLayout.statIndentX, y + loadoutLayout.costMarkOffsetY, loadoutLayout.costMarkSize, loadoutLayout.costMarkSize }, WithAlpha(mark, appear), loadoutLayout.costMarkGlow);
		Text(label, { x0 + loadoutLayout.costLabelOffsetX, y }, loadoutLayout.smallScale + loadoutLayout.statScaleBoost, WithAlpha(color_, loadoutLayout.frameLabelAlpha * appear), 0.0f);
		rightAligned(value, y, WithAlpha(color_, appear));
		Rect4({ x0, y + loadoutLayout.rowUnderlineOffsetY, x1 - x0, 1.0f }, WithAlpha(dimColor_, loadoutLayout.rowUnderlineAlpha * appear), 0.0f);
		y += loadoutLayout.row;
	};
	for (const CraftCost::Material& m : cost->materials) {
		const LootItemDef* item = loot->FindItem(m.itemId);
		row(item ? item->displayName : m.itemId, item ? item->color : color_, Format("×%d", m.count));
	}
	row(loot->GetEther().displayName, loot->GetEther().color, Format("%d", cost->ether));
	return height;
}

void LoadoutScreen::DrawFooter(const Vector2& screen, float appear) {
	TextRenderer* tr = TextRenderer::GetInstance();
	// 戻るボタン
	const Rect back = BackButtonRect(screen);
	Rect4(back, hoverBack_ ? WithAlpha(color_, loadoutLayout.backHoverAlpha * appear) : Vector4{ loadoutLayout.panelFillRed, loadoutLayout.panelFillGreen, loadoutLayout.panelFillBlue, loadoutLayout.panelFillAlpha * appear },
		hoverBack_ ? loadoutLayout.backHoverGlow : 0.0f);
	Frame(back, WithAlpha(hoverBack_ ? color_ : dimColor_, appear), loadoutLayout.frameThickness);
	Arrow({ back.x + loadoutLayout.backArrowOffsetX, back.y + back.height * 0.5f }, loadoutLayout.backArrowSize, false, WithAlpha(color_, appear), 0.0f);
	Text("戻る", { back.x + loadoutLayout.backLabelOffsetX, back.y + (back.height - loadoutLayout.fontPixelHeight * loadoutLayout.labelScale) * 0.5f }, loadoutLayout.labelScale,
		WithAlpha(color_, appear), hoverBack_ ? textGlow_ * loadoutLayout.backLabelGlowRatio : 0.0f);

	// 操作の案内（右下）。キーは割り当てを最後に使った機器で引く（パッドの A/B/X/Y はボタンの色、それ以外は UI の色）
	const bool gamepad = actions_ && actions_->GetLastDevice() == InputDeviceKind::Gamepad;
	const Vector4 textColor = WithAlpha(color_, loadoutLayout.hintAlpha * appear);
	std::vector<HintSegment> hint;
	auto addLabel = [&](const InputPromptLabel& label) {
		hint.push_back({ label.text, label.hasColor ? WithAlpha(label.color, appear) : textColor });
	};
	auto addKey = [&](Action action) {
		if (actions_) {
			addLabel(actions_->GetActionPrompt(static_cast<int>(action)));
		}
	};
	auto addText = [&](const char* text) { hint.push_back({ text, textColor }); };
	// タブはアクションではなく直接読むボタン・キー（Update）なので、割り当て 1 つ分の表示名を引く
	addLabel(PhysicalBinding::GetPromptLabel(gamepad ? PhysicalBinding::Gamepad(XINPUT_GAMEPAD_LEFT_SHOULDER) : PhysicalBinding::Keyboard(DIK_Q)));
	addText(kHintSeparator);
	addLabel(PhysicalBinding::GetPromptLabel(gamepad ? PhysicalBinding::Gamepad(XINPUT_GAMEPAD_RIGHT_SHOULDER) : PhysicalBinding::Keyboard(DIK_E)));
	addText(kHintTab);
	addKey(Action::MenuUp);
	addText(kHintSeparator);
	addKey(Action::MenuDown);
	addText(kHintSelect);
	addKey(Action::MenuConfirm);
	addText(kHintEquip);
	addKey(Action::MenuLeft);
	addText(kHintSeparator);
	addKey(Action::MenuRight);
	addText(kHintLevel);
	addKey(Action::MenuCancel);
	addText(kHintBack);
	addText(gamepad ? kHintRotateGamepad : kHintRotateKeyboard);
	const float scale = loadoutLayout.hintScale;
	float w = 0.0f;
	for (const HintSegment& segment : hint) {
		w += tr->MeasureWidth(segment.text, scale);
	}
	float x = screen.x - marginX_ - w;
	for (const HintSegment& segment : hint) {
		Text(segment.text, { x, screen.y - loadoutLayout.hintBottomOffset }, scale, segment.color, 0.0f);
		x += tr->MeasureWidth(segment.text, scale);
	}
}

std::string LoadoutScreen::FlightSkillKeyName() const {
	if (!actions_) {
		return kFlightSkillFallbackKey;
	}
	return actions_->GetActionDisplayName(static_cast<int>(Action::FlightSkill));
}

//==================== 調整値 ====================

void LoadoutScreen::LoadTuning(const JsonValue& node) {
	if (!node.IsObject()) {
		return;
	}
	auto read = [&node](const char* key, float& value) {
		value = static_cast<float>(node[key].AsDouble(value));
	};
	color_ = ReadVector4(node["color"], color_);
	dimColor_ = ReadVector4(node["dimColor"], dimColor_);
	upColor_ = ReadVector4(node["upColor"], upColor_);
	downColor_ = ReadVector4(node["downColor"], downColor_);
	backdropColor_ = ReadVector4(node["backdropColor"], backdropColor_);
	read("textGlow", textGlow_);
	read("lineGlow", lineGlow_);
	read("marginX", marginX_);
	read("topY", topY_);
	read("leftWidth", leftWidth_);
	read("rightWidth", rightWidth_);
	read("tabHeight", tabHeight_);
	read("itemHeight", itemHeight_);
	read("itemGap", itemGap_);
	read("panelStagger", panelStagger_);
	read("headerLineRightInset", headerLineRightInset_);
	// 細かい配置（無いキーは初期値のまま）
	JsonTuning::Load(node["layout"], loadoutLayout);
	const JsonValue& units = node["flightUnits"];
	if (units.IsArray()) {
		for (size_t i = 0; i < units.Size() && i < unitTexts_.size(); ++i) {
			const JsonValue& u = units[i];
			if (!u.IsObject()) {
				continue;
			}
			unitTexts_[i].name = u["name"].AsString(unitTexts_[i].name);
			unitTexts_[i].skillName = u["skillName"].AsString(unitTexts_[i].skillName);
			unitTexts_[i].description = u["description"].AsString(unitTexts_[i].description);
		}
	}
}

void LoadoutScreen::SaveTuning(JsonValue& node) const {
	node = JsonValue::MakeObject();
	auto write = [&node](const char* key, float value) {
		node[key] = JsonValue(static_cast<double>(value));
	};
	node["color"] = MakeVector4(color_);
	node["dimColor"] = MakeVector4(dimColor_);
	node["upColor"] = MakeVector4(upColor_);
	node["downColor"] = MakeVector4(downColor_);
	node["backdropColor"] = MakeVector4(backdropColor_);
	write("textGlow", textGlow_);
	write("lineGlow", lineGlow_);
	write("marginX", marginX_);
	write("topY", topY_);
	write("leftWidth", leftWidth_);
	write("rightWidth", rightWidth_);
	write("tabHeight", tabHeight_);
	write("itemHeight", itemHeight_);
	write("itemGap", itemGap_);
	write("panelStagger", panelStagger_);
	write("headerLineRightInset", headerLineRightInset_);
	node["layout"] = JsonTuning::Save(loadoutLayout);
	JsonValue units = JsonValue::MakeArray();
	for (const LoadoutUnitText& t : unitTexts_) {
		JsonValue u = JsonValue::MakeObject();
		u["name"] = JsonValue(t.name);
		u["skillName"] = JsonValue(t.skillName);
		u["description"] = JsonValue(t.description);
		units.Push(u);
	}
	node["flightUnits"] = units;
}

void LoadoutScreen::OnImGui() {
#ifdef _DEBUG
	if (ImGui::Button("Reset To Defaults##LoadoutScreen")) {
		ResetToDefaults();
	}
	ImGui::ColorEdit4("Color##LoadoutScreen", &color_.x);
	ImGui::ColorEdit4("Dim Color##LoadoutScreen", &dimColor_.x);
	ImGui::ColorEdit4("Up Color", &upColor_.x);
	ImGui::ColorEdit4("Down Color", &downColor_.x);
	ImGui::ColorEdit4("Backdrop Color", &backdropColor_.x);
	ImGui::DragFloat("Text Glow##LoadoutScreen", &textGlow_, 0.05f, 0.0f, 10.0f);
	ImGui::DragFloat("Line Glow##LoadoutScreen", &lineGlow_, 0.05f, 0.0f, 10.0f);
	ImGui::DragFloat("Margin X", &marginX_, 1.0f, 0.0f, 400.0f);
	ImGui::DragFloat("Top Y", &topY_, 1.0f, 0.0f, 400.0f);
	ImGui::DragFloat("Left Width", &leftWidth_, 1.0f, 100.0f, 900.0f);
	ImGui::DragFloat("Right Width", &rightWidth_, 1.0f, 100.0f, 900.0f);
	ImGui::DragFloat("Tab Height", &tabHeight_, 0.5f, 16.0f, 200.0f);
	ImGui::DragFloat("Item Height", &itemHeight_, 0.5f, 16.0f, 300.0f);
	ImGui::DragFloat("Item Gap", &itemGap_, 0.5f, 0.0f, 100.0f);
	ImGui::DragFloat("Panel Stagger (s)", &panelStagger_, 0.005f, 0.0f, 1.0f);
	ImGui::DragFloat("Header Line Right Inset", &headerLineRightInset_, 1.0f, 0.0f, 1200.0f);
	ImGui::TextDisabled("Flight unit texts: edit Hub.json \"loadoutScreen.flightUnits\"");
#endif // _DEBUG
}
