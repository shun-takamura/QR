#include "ResultScene.h"

#include "Camera.h"
#include "Object3DManager.h"
#include "SceneManager.h"
#include "InputManager.h"
#include "InputAction.h"
#include "Config/GameActions.h"
#include "Game.h"
#include "DirectXCore.h"
#include "TextRenderer.h"
#include "SpriteInstance.h"
#include "SpriteManager.h"
#include "SoundManager.h"
#include "UIPointer.h"
#include "Score/ScoreManager.h"
#include "Score/LootCatalog.h"
#include "Score/LootLedger.h"
#include "Score/EtherState.h"
#include "Score/StageClearRecord.h"
#include "Score/GameSession.h"
#include "Json/JsonTuningIO.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <string_view>
#include "Easing.h"
#include "MathUtility.h"

using namespace ArcanaEngine;

namespace {
	// リザルト画面の配置・時間・色（ファイルが無い・キーが無い時はこの初期値）
	constexpr const char* kLayoutPath = "Resources/Json/Tuning/Result.json";

	/// <summary>リザルト画面の配置（UI 座標 1600×900）・出し方の時間・色（Resources/Json/Tuning/Result.json）</summary>
	struct ResultLayout {
		// ----- 出し方（実時間 [s]） -----
		float recordAppear = 0.25f; // 左上の記録が出始める
		float panelAppear = 0.55f; // 右上の所持・右のパネルが出始める
		float appearTime = 0.35f; // 出てくる長さ（横から滑り込む）
		float slideDistance = 40.0f; // 滑り込む距離
		float slotStart = 0.9f; // 最初のマスが数え始める
		float slotStagger = 0.12f; // マスごとのずれ
		float slotCountTime = 0.35f; // 1 マスが 0 から数え上がる時間
		float etherStart = 0.9f; // 獲得エーテルが数え始める
		float etherCountTime = 1.0f;
		float zoomTime = 10.0f; // 背景が寄りきるまで
		float zoomAmount = 0.05f; // 寄る量（1.0 → 1.05 倍）
		float soldPopupTime = 1.6f; // 売ったときの「+N」を出す長さ
		// ----- 配置（UI 座標 1600×900） -----
		float recordX = 40.0f;
		float recordY = 40.0f;
		float recordW = 520.0f;
		float recordH = 300.0f;
		float earnedGap = 12.0f; // 記録の下端から獲得エーテルまで [px]
		float earnedH = 72.0f;
		float panelX = 1020.0f; // 右のパネルの左端
		float panelW = 540.0f;
		float handY = 40.0f; // 所持エーテル（右上）
		float handH = 80.0f;
		float panelY = 140.0f;
		float panelH = 650.0f;
		float slotSize = 78.0f;
		float slotGap = 8.0f;
		int slotColumns = 6;
		int stageSlotRows = 2; // ステージ報酬のマスの段（越えたら段を足す）
		int partBreakSlotRows = 1;
		float buttonH = 44.0f;
		float cameraBackZ = 10.0f; // カメラを原点から手前（−Z）へ離す距離 [m]
		float stageHeaderTopPad = 14.0f; // 右のパネルの上端から「ステージ報酬」の見出しまで [px]
		float headerToGridGap = 42.0f; // 見出しからマスの並びまで [px]
		float sectionGap = 20.0f; // マスの並びから次の見出し・説明の欄まで [px]
		float buttonBottomPad = 16.0f; // 右のパネルの下端からボタンまでの余白 [px]
		float descToButtonGap = 12.0f; // 説明の欄からボタンまでのすき間 [px]
		float sellAmountOffsetX = 90.0f; // 売る数（▲▼）を説明の欄の中心から左へずらす量 [px]
		float sellUpArrowY = 46.0f; // 説明の欄の上端から ▲ まで [px]
		float sellDownArrowY = 106.0f; // 説明の欄の上端から ▼ まで [px]
		float sellArrowHalfW = 40.0f; // ▲▼ の当たりの四角の幅の半分 [px]
		float sellArrowW = 80.0f; // ▲▼ の当たりの四角の幅 [px]
		float sellArrowH = 28.0f; // ▲▼ の当たりの四角の高さ [px]
		float sellButtonBottomPad = 16.0f; // 説明の欄の下端から [売る][やめる] までの余白 [px]
		float sellButtonH = 40.0f; // [売る][やめる] の高さ [px]
		float sellButtonW = 200.0f; // [売る][やめる] の幅 [px]
		float sellButtonHalfGap = 10.0f; // [売る] と [やめる] のすき間の半分 [px]
		float uiAlphaFollowSpeed = 12.0f; // UI の不透明度が目標へ追いつく速さ [/秒]
		float dimAlpha = 0.22f; // 文字を読みやすくする画面全体の暗がりの濃さ
		float sideShadeWidth = 720.0f; // 左右を少し濃くする帯の幅 [px]
		float sideShadeAlpha = 0.28f; // 左右を少し濃くする帯の一番濃い所の濃さ
		float fallbackBottomR = 0.03f; // 代わりの背景のグラデーション：下端の R
		float fallbackRangeR = 0.03f; // 代わりの背景のグラデーション：上端へ足す R
		float fallbackBottomG = 0.05f; // 代わりの背景のグラデーション：下端の G
		float fallbackRangeG = 0.05f; // 代わりの背景のグラデーション：上端へ足す G
		float fallbackBottomB = 0.10f; // 代わりの背景のグラデーション：下端の B
		float fallbackRangeB = 0.08f; // 代わりの背景のグラデーション：上端へ足す B
		float bandSwayPixels = 18.0f; // 代わりの背景の光の帯が上下に揺れる幅 [px]
		float accentBarWidth = 4.0f; // パネルの左端の色の帯の幅 [px]
		float accentBarAlpha = 0.8f; // パネルの左端の色の帯の不透明度
		float recordPadX = 24.0f; // 記録のパネルの左端から中身まで [px]
		float recordTitleY = 14.0f; // 記録のパネルの上端から「STAGE CLEAR」まで [px]
		float recordTitleScale = 0.55f; // 「STAGE CLEAR」の文字の大きさ
		float textOutline = 1.5f; // 文字の縁の太さ [px]
		float stageNameY = 44.0f; // 記録のパネルの上端からステージ名まで [px]
		float stageNameScale = 1.15f; // ステージ名の文字の大きさ
		float textOutlineBold = 2.0f; // 大きな文字の縁の太さ [px]
		float recordRuleY = 96.0f; // 記録のパネルの上端から区切りの線まで [px]
		float recordRuleInsetTotal = 48.0f; // 区切りの線を記録のパネルの幅より短くする量（左右の合計）[px]
		float recordRuleThickness = 2.0f; // 記録のパネルの区切りの線の太さ [px]
		float recordRuleAlpha = 0.6f; // 記録のパネルの区切りの線の不透明度
		float recordRowsTop = 112.0f; // 記録のパネルの上端から 1 行目まで [px]
		float recordRowStagger = 0.08f; // 記録の行ごとに遅らせて出す秒数 [秒]
		float recordRowFadeTime = 0.25f; // 記録の 1 行が出きるまで [秒]
		float recordRowPadX = 28.0f; // 記録の行の左右の余白 [px]
		float recordLabelOffsetY = 6.0f; // 記録の行の見出しを値より下げる量 [px]
		float labelTextR = 0.8f; // 見出しの文字色 R（薄い青灰色）
		float labelTextG = 0.85f; // 見出しの文字色 G（薄い青灰色）
		float labelTextB = 0.9f; // 見出しの文字色 B（薄い青灰色）
		float earnedAppearDelay = 0.35f; // 獲得エーテルを記録より遅らせて出す秒数 [秒]
		float earnedIconY = 18.0f; // 獲得エーテルの枠の上端からアイコンまで [px]
		float smallIconSize = 36.0f; // 小さいアイコンの大きさ [px]
		float earnedLabelX = 74.0f; // 獲得エーテルの枠の左端から見出しまで [px]
		float earnedLabelY = 22.0f; // 獲得エーテルの枠の上端から見出しまで [px]
		float smallTextScale = 0.6f; // 見出しの文字の大きさ
		float etherLabelR = 0.85f; // エーテルの見出しの文字色 R
		float etherLabelG = 0.9f; // エーテルの見出しの文字色 G
		float etherLabelB = 0.95f; // エーテルの見出しの文字色 B
		float earnedValueY = 14.0f; // 獲得エーテルの枠の上端から数まで [px]
		float earnedValueScale = 0.95f; // 獲得エーテルの数の文字の大きさ
		float handUnderlineH = 3.0f; // 所持エーテルの枠の下の線の太さ [px]
		float handUnderlineAlpha = 0.7f; // 所持エーテルの枠の下の線の不透明度
		float handIconX = 20.0f; // 所持エーテルの枠の左端からアイコンまで [px]
		float handIconY = 22.0f; // 所持エーテルの枠の上端からアイコンまで [px]
		float handLabelX = 70.0f; // 所持エーテルの枠の左端から見出しまで [px]
		float handLabelY = 26.0f; // 所持エーテルの枠の上端から見出し・「+N」まで [px]
		float handPadRight = 24.0f; // 所持エーテルの枠の右端から数まで [px]
		float handValueY = 18.0f; // 所持エーテルの枠の上端から数まで [px]
		float popupFadeStart = 0.6f; // 「+N」が消え始める進み具合
		float popupFadeSpan = 0.4f; // 「+N」が消えきるまでの進み具合の幅
		float popupFadeIn = 0.08f; // 「+N」が出きるまで [秒]
		float popupGap = 16.0f; // 所持の数から「+N」まで [px]
		float soldPopupScale = 0.7f; // 売った時の「+N」の文字の大きさ
		float popupRise = 14.0f; // 「+N」が上がる量 [px]
		float popupColorG = 0.95f; // 「+N」の色 G（薄い黄色）
		float popupColorB = 0.6f; // 「+N」の色 B（薄い黄色）
		float headerRuleY = 30.0f; // 見出しから下の線まで [px]
		float headerRuleThickness = 1.5f; // 見出しの下の線の太さ [px]
		float headerRuleAlpha = 0.5f; // 見出しの下の線の不透明度
		float emptySlotFillAlpha = 0.04f; // 空のマスの塗りの不透明度
		float emptySlotFrameAlpha = 0.12f; // 空のマスの枠の不透明度
		float slotAppearLead = 0.15f; // マスは数え始めのこの秒数前から出始める [秒]
		float slotAppearTime = 0.15f; // マスが出きるまで [秒]
		float slotFillAlpha = 0.06f; // マスの塗りの不透明度
		float slotFrameAlpha = 0.18f; // マスの枠の不透明度
		float slotPopScale = 0.25f; // マスのアイコンが出たときに大きくなっている量（1＋この値から収まる）
		float slotIconOffsetY = 10.0f; // マスのアイコンを上端から下げる量 [px]
		float slotCountPadRight = 6.0f; // マスの右端から「×N」まで [px]
		float slotCountPadBottom = 24.0f; // マスの下端から「×N」まで [px]
		float slotCountScale = 0.5f; // マスの「×N」の文字の大きさ
		float pulseMinAlpha = 0.65f; // 選んでいる枠の明滅の一番薄い不透明度
		float pulseAlphaRange = 0.35f; // 選んでいる枠の明滅の不透明度の振れ幅
		float pulseSpeed = 5.0f; // 選んでいる枠の明滅の速さ [rad/秒]
		float selectFrameOffset = 3.0f; // 選んでいる枠を外へ出す量 [px]
		float selectFrameGrow = 6.0f; // 選んでいる枠を大きくする量（左右・上下の合計）[px]
		float selectFrameThickness = 3.0f; // 選んでいる枠の太さ [px]
		float iconBaseDarken = 0.35f; // アイコンの下地を素材の色より暗くする倍率
		float iconInsetRatio = 0.18f; // アイコンの中の四角を下地から内側へ入れる量（大きさに対する割合）
		float iconGlossW = 0.45f; // アイコンの左上のつやの幅（中の四角に対する割合）
		float iconGlossH = 0.2f; // アイコンの左上のつやの高さ（中の四角に対する割合）
		float iconGlossAlpha = 0.35f; // アイコンの左上のつやの不透明度
		float descBgAlpha = 0.35f; // 説明の欄の下地の濃さ
		float descFrameAlpha = 0.15f; // 説明の欄の枠の不透明度
		float descPad = 18.0f; // 説明の欄・売る小窓の端から中身まで [px]
		float descEmptyScale = 0.55f; // 素材が無いときの案内の文字の大きさ
		float descEmptyGray = 0.8f; // 素材が無いときの案内の文字の灰色の明るさ
		float descEmptyAlpha = 0.8f; // 素材が無いときの案内の文字の不透明度
		float descIconSize = 44.0f; // 説明の欄のアイコンの大きさ [px]
		float descNameX = 76.0f; // 説明の欄の左端から素材の名前まで [px]
		float descTopRowY = 16.0f; // 説明の欄の上端から 1 行目（名前・数）まで [px]
		float descNameScale = 0.7f; // 素材の名前の文字の大きさ
		float descRarityX = 78.0f; // 説明の欄の左端からレア度まで [px]
		float descSecondRowY = 46.0f; // 説明の欄の上端から 2 行目（レア度・売値）まで [px]
		float descSmallScale = 0.5f; // 説明の欄の小さい文字の大きさ
		float descCountScale = 0.55f; // 説明の欄の「今回 ×N」の文字の大きさ
		float descCountGray = 0.9f; // 説明の欄の「今回 ×N」の文字の明るさ
		float priceR = 0.75f; // 売値の文字色 R
		float priceG = 0.85f; // 売値の文字色 G
		float priceB = 0.95f; // 売値の文字色 B
		float descRuleY = 76.0f; // 説明の欄の上端から区切りの線まで [px]
		float descRuleInsetTotal = 36.0f; // 区切りの線を説明の欄の幅より短くする量（左右の合計）[px]
		float descRuleAlpha = 0.2f; // 説明の欄の区切りの線の不透明度
		float descTextTop = 88.0f; // 説明の欄の上端から説明文まで [px]
		float descTextR = 0.88f; // 説明文の色 R
		float descTextG = 0.9f; // 説明文の色 G
		float descTextB = 0.94f; // 説明文の色 B
		float descLineHeight = 26.0f; // 説明文の行の高さ [px]
		float sellBgR = 0.02f; // 売る小窓の下地の色 R
		float sellBgG = 0.04f; // 売る小窓の下地の色 G
		float sellBgB = 0.08f; // 売る小窓の下地の色 B
		float sellBgAlpha = 0.85f; // 売る小窓の下地の不透明度
		float sellFrameThickness = 2.0f; // 売る小窓の枠の太さ [px]
		float sellFrameAlpha = 0.8f; // 売る小窓の枠の不透明度
		float sellIconY = 16.0f; // 売る小窓の上端からアイコンまで [px]
		float sellTitleX = 66.0f; // 売る小窓の左端から題まで [px]
		float sellTitleY = 18.0f; // 売る小窓の上端から題まで [px]
		float sellTitleScale = 0.62f; // 売る小窓の題の文字の大きさ
		float sellArrowScale = 0.6f; // ▲▼ の文字の大きさ
		float sellArrowGlyphY = 3.0f; // ▲▼ の当たりの四角の上端から文字まで [px]
		float sellArrowDisabledAlpha = 0.3f; // 押せない ▲▼ の不透明度
		float sellAmountScale = 0.85f; // 売る数の文字の大きさ
		float sellAmountY = 76.0f; // 説明の欄の上端から売る数まで [px]
		float sellTotalOffsetX = 100.0f; // 合計を説明の欄の中心から右へずらす量 [px]
		float sellTotalLabelScale = 0.5f; // 「合計」の文字の大きさ
		float sellTotalLabelY = 56.0f; // 説明の欄の上端から「合計」まで [px]
		float sellTotalScale = 0.7f; // 合計の数の文字の大きさ
		float sellTotalY = 84.0f; // 説明の欄の上端から合計の数まで [px]
		float focusedFillAlpha = 0.28f; // 選んでいるボタンの金の塗りの不透明度
		float buttonFillAlpha = 0.06f; // 選んでいないボタンの塗りの不透明度
		float sellButtonFrameAlpha = 0.3f; // 選んでいない [売る][やめる] の枠の不透明度
		float sellButtonTextScale = 0.6f; // [売る][やめる] の文字の大きさ
		float sellButtonTextY = 8.0f; // [売る][やめる] の上端から文字まで [px]
		float countingButtonAlpha = 0.5f; // 数え上げの間のステージ選択ボタンの不透明度
		float stageButtonFrameAlpha = 0.25f; // 選んでいないステージ選択ボタンの枠の不透明度
		float stageButtonTextScale = 0.62f; // ステージ選択ボタンの文字の大きさ
		float stageButtonTextY = 9.0f; // ステージ選択ボタンの上端から文字まで [px]
		float bgHintShowSeconds = 1.5f; // 背景を見ている間の案内を出しておく秒数 [秒]
		float bgHintFadeSeconds = 0.5f; // 背景を見ている間の案内が消えきるまで [秒]
		float bgHintBottom = 70.0f; // 画面の下端から背景を見ている間の案内まで [px]
		float bgHintAlpha = 0.75f; // 背景を見ている間の案内の不透明度
		float hintAppearTime = 0.3f; // 操作の案内が出きるまで [秒]
		float hintBarTop = 84.0f; // 画面の下端から操作の案内の帯の上端まで [px]
		float hintBarH = 50.0f; // 操作の案内の帯の高さ [px]
		float hintBarAlpha = 0.35f; // 操作の案内の帯の濃さ
		float hintTextBottom = 72.0f; // 画面の下端から操作の案内の文字まで [px]
		float hintTextAlpha = 0.85f; // 操作の案内の文字の不透明度
		float hintScale = 0.55f; // 操作の案内の文字の大きさ
		Vector4 gold{ 1.0f, 0.88f, 0.55f, 1.0f };
		Vector4 panelColor{ 0.0f, 0.02f, 0.05f, 0.55f };
		float labelScale = 0.6f;
		float valueScale = 0.8f;
		float rowH = 46.0f;

		/// <summary>キーと変数の一覧（JsonTuning::Load / Save に通す）</summary>
		/// <param name="v">JsonTuning::Reader か Writer</param>
		template <class Visitor>
		void Visit(Visitor& v) {
			v("recordAppear", recordAppear);
			v("panelAppear", panelAppear);
			v("appearTime", appearTime);
			v("slideDistance", slideDistance);
			v("slotStart", slotStart);
			v("slotStagger", slotStagger);
			v("slotCountTime", slotCountTime);
			v("etherStart", etherStart);
			v("etherCountTime", etherCountTime);
			v("zoomTime", zoomTime);
			v("zoomAmount", zoomAmount);
			v("soldPopupTime", soldPopupTime);
			v("recordX", recordX);
			v("recordY", recordY);
			v("recordW", recordW);
			v("recordH", recordH);
			v("earnedGap", earnedGap);
			v("earnedH", earnedH);
			v("panelX", panelX);
			v("panelW", panelW);
			v("handY", handY);
			v("handH", handH);
			v("panelY", panelY);
			v("panelH", panelH);
			v("slotSize", slotSize);
			v("slotGap", slotGap);
			v("slotColumns", slotColumns);
			v("stageSlotRows", stageSlotRows);
			v("partBreakSlotRows", partBreakSlotRows);
			v("buttonH", buttonH);
			v("cameraBackZ", cameraBackZ);
			v("stageHeaderTopPad", stageHeaderTopPad);
			v("headerToGridGap", headerToGridGap);
			v("sectionGap", sectionGap);
			v("buttonBottomPad", buttonBottomPad);
			v("descToButtonGap", descToButtonGap);
			v("sellAmountOffsetX", sellAmountOffsetX);
			v("sellUpArrowY", sellUpArrowY);
			v("sellDownArrowY", sellDownArrowY);
			v("sellArrowHalfW", sellArrowHalfW);
			v("sellArrowW", sellArrowW);
			v("sellArrowH", sellArrowH);
			v("sellButtonBottomPad", sellButtonBottomPad);
			v("sellButtonH", sellButtonH);
			v("sellButtonW", sellButtonW);
			v("sellButtonHalfGap", sellButtonHalfGap);
			v("uiAlphaFollowSpeed", uiAlphaFollowSpeed);
			v("dimAlpha", dimAlpha);
			v("sideShadeWidth", sideShadeWidth);
			v("sideShadeAlpha", sideShadeAlpha);
			v("fallbackBottomR", fallbackBottomR);
			v("fallbackRangeR", fallbackRangeR);
			v("fallbackBottomG", fallbackBottomG);
			v("fallbackRangeG", fallbackRangeG);
			v("fallbackBottomB", fallbackBottomB);
			v("fallbackRangeB", fallbackRangeB);
			v("bandSwayPixels", bandSwayPixels);
			v("accentBarWidth", accentBarWidth);
			v("accentBarAlpha", accentBarAlpha);
			v("recordPadX", recordPadX);
			v("recordTitleY", recordTitleY);
			v("recordTitleScale", recordTitleScale);
			v("textOutline", textOutline);
			v("stageNameY", stageNameY);
			v("stageNameScale", stageNameScale);
			v("textOutlineBold", textOutlineBold);
			v("recordRuleY", recordRuleY);
			v("recordRuleInsetTotal", recordRuleInsetTotal);
			v("recordRuleThickness", recordRuleThickness);
			v("recordRuleAlpha", recordRuleAlpha);
			v("recordRowsTop", recordRowsTop);
			v("recordRowStagger", recordRowStagger);
			v("recordRowFadeTime", recordRowFadeTime);
			v("recordRowPadX", recordRowPadX);
			v("recordLabelOffsetY", recordLabelOffsetY);
			v("labelTextR", labelTextR);
			v("labelTextG", labelTextG);
			v("labelTextB", labelTextB);
			v("earnedAppearDelay", earnedAppearDelay);
			v("earnedIconY", earnedIconY);
			v("smallIconSize", smallIconSize);
			v("earnedLabelX", earnedLabelX);
			v("earnedLabelY", earnedLabelY);
			v("smallTextScale", smallTextScale);
			v("etherLabelR", etherLabelR);
			v("etherLabelG", etherLabelG);
			v("etherLabelB", etherLabelB);
			v("earnedValueY", earnedValueY);
			v("earnedValueScale", earnedValueScale);
			v("handUnderlineH", handUnderlineH);
			v("handUnderlineAlpha", handUnderlineAlpha);
			v("handIconX", handIconX);
			v("handIconY", handIconY);
			v("handLabelX", handLabelX);
			v("handLabelY", handLabelY);
			v("handPadRight", handPadRight);
			v("handValueY", handValueY);
			v("popupFadeStart", popupFadeStart);
			v("popupFadeSpan", popupFadeSpan);
			v("popupFadeIn", popupFadeIn);
			v("popupGap", popupGap);
			v("soldPopupScale", soldPopupScale);
			v("popupRise", popupRise);
			v("popupColorG", popupColorG);
			v("popupColorB", popupColorB);
			v("headerRuleY", headerRuleY);
			v("headerRuleThickness", headerRuleThickness);
			v("headerRuleAlpha", headerRuleAlpha);
			v("emptySlotFillAlpha", emptySlotFillAlpha);
			v("emptySlotFrameAlpha", emptySlotFrameAlpha);
			v("slotAppearLead", slotAppearLead);
			v("slotAppearTime", slotAppearTime);
			v("slotFillAlpha", slotFillAlpha);
			v("slotFrameAlpha", slotFrameAlpha);
			v("slotPopScale", slotPopScale);
			v("slotIconOffsetY", slotIconOffsetY);
			v("slotCountPadRight", slotCountPadRight);
			v("slotCountPadBottom", slotCountPadBottom);
			v("slotCountScale", slotCountScale);
			v("pulseMinAlpha", pulseMinAlpha);
			v("pulseAlphaRange", pulseAlphaRange);
			v("pulseSpeed", pulseSpeed);
			v("selectFrameOffset", selectFrameOffset);
			v("selectFrameGrow", selectFrameGrow);
			v("selectFrameThickness", selectFrameThickness);
			v("iconBaseDarken", iconBaseDarken);
			v("iconInsetRatio", iconInsetRatio);
			v("iconGlossW", iconGlossW);
			v("iconGlossH", iconGlossH);
			v("iconGlossAlpha", iconGlossAlpha);
			v("descBgAlpha", descBgAlpha);
			v("descFrameAlpha", descFrameAlpha);
			v("descPad", descPad);
			v("descEmptyScale", descEmptyScale);
			v("descEmptyGray", descEmptyGray);
			v("descEmptyAlpha", descEmptyAlpha);
			v("descIconSize", descIconSize);
			v("descNameX", descNameX);
			v("descTopRowY", descTopRowY);
			v("descNameScale", descNameScale);
			v("descRarityX", descRarityX);
			v("descSecondRowY", descSecondRowY);
			v("descSmallScale", descSmallScale);
			v("descCountScale", descCountScale);
			v("descCountGray", descCountGray);
			v("priceR", priceR);
			v("priceG", priceG);
			v("priceB", priceB);
			v("descRuleY", descRuleY);
			v("descRuleInsetTotal", descRuleInsetTotal);
			v("descRuleAlpha", descRuleAlpha);
			v("descTextTop", descTextTop);
			v("descTextR", descTextR);
			v("descTextG", descTextG);
			v("descTextB", descTextB);
			v("descLineHeight", descLineHeight);
			v("sellBgR", sellBgR);
			v("sellBgG", sellBgG);
			v("sellBgB", sellBgB);
			v("sellBgAlpha", sellBgAlpha);
			v("sellFrameThickness", sellFrameThickness);
			v("sellFrameAlpha", sellFrameAlpha);
			v("sellIconY", sellIconY);
			v("sellTitleX", sellTitleX);
			v("sellTitleY", sellTitleY);
			v("sellTitleScale", sellTitleScale);
			v("sellArrowScale", sellArrowScale);
			v("sellArrowGlyphY", sellArrowGlyphY);
			v("sellArrowDisabledAlpha", sellArrowDisabledAlpha);
			v("sellAmountScale", sellAmountScale);
			v("sellAmountY", sellAmountY);
			v("sellTotalOffsetX", sellTotalOffsetX);
			v("sellTotalLabelScale", sellTotalLabelScale);
			v("sellTotalLabelY", sellTotalLabelY);
			v("sellTotalScale", sellTotalScale);
			v("sellTotalY", sellTotalY);
			v("focusedFillAlpha", focusedFillAlpha);
			v("buttonFillAlpha", buttonFillAlpha);
			v("sellButtonFrameAlpha", sellButtonFrameAlpha);
			v("sellButtonTextScale", sellButtonTextScale);
			v("sellButtonTextY", sellButtonTextY);
			v("countingButtonAlpha", countingButtonAlpha);
			v("stageButtonFrameAlpha", stageButtonFrameAlpha);
			v("stageButtonTextScale", stageButtonTextScale);
			v("stageButtonTextY", stageButtonTextY);
			v("bgHintShowSeconds", bgHintShowSeconds);
			v("bgHintFadeSeconds", bgHintFadeSeconds);
			v("bgHintBottom", bgHintBottom);
			v("bgHintAlpha", bgHintAlpha);
			v("hintAppearTime", hintAppearTime);
			v("hintBarTop", hintBarTop);
			v("hintBarH", hintBarH);
			v("hintBarAlpha", hintBarAlpha);
			v("hintTextBottom", hintTextBottom);
			v("hintTextAlpha", hintTextAlpha);
			v("hintScale", hintScale);
			v("gold", gold);
			v("panelColor", panelColor);
			v("labelScale", labelScale);
			v("valueScale", valueScale);
			v("rowH", rowH);
		}
	};

	// 今の配置（Initialize で Result.json から読む）
	ResultLayout gResultLayout;

	/// <summary>Result.json から配置を読む（無いキーは初期値のまま）</summary>
	void LoadResultLayout() {
		gResultLayout = ResultLayout{};
		JsonValue loaded;
		if (!JsonTuning::LoadFile(kLayoutPath, loaded)) {
			return;
		}
		const JsonValue& root = loaded;
		JsonTuning::Load(root, gResultLayout);
	}

	constexpr int kHandDisplayMax = 99999;   // 所持の表示の上限（賭ける画面と同じ）
	// 数字をカンマで区切る桁の数
	constexpr size_t kDigitGroupSize = 3;
	// 「+N」を出していない状態の経過時間（gResultLayout.soldPopupTime より十分大きい）[秒]
	constexpr float kSoldPopupHiddenTime = 99.0f;
	// UI の不透明度がこれより大きければ描く
	constexpr float kUiVisibleAlpha = 0.001f;
	// 1 秒あたりの 1/100 秒の数（秒 → 1/100 秒）
	constexpr float kCentisecondsPerSecondF = 100.0f;
	// 1 分あたりの 1/100 秒の数
	constexpr int kCentisecondsPerMinute = 6000;
	// クリアタイムの分の表示の上限
	constexpr int kMaxDisplayMinutes = 99;
	// 1 秒あたりの 1/100 秒の数
	constexpr int kCentisecondsPerSecond = 100;
	// 1 分あたりの秒数
	constexpr int kSecondsPerMinute = 60;

	/// <summary>マスの数を 6 列で並べた時の段の数</summary>
	/// <param name="count">マスの数</param>
	/// <param name="minRows">少なくとも並べる段の数</param>
	/// <returns>段の数</returns>
	int RowsFor(size_t count, int minRows) {
		return (std::max)(minRows, (static_cast<int>(count) + gResultLayout.slotColumns - 1) / gResultLayout.slotColumns);
	}
	/// <summary>マスを rows 段並べた時の高さ</summary>
	/// <param name="rows">段の数</param>
	/// <returns>高さ [px]</returns>
	float GridHeight(int rows) { return rows * gResultLayout.slotSize + (rows - 1) * gResultLayout.slotGap; }

	/// <summary>"\n" で行に分ける（TextRenderer は改行を扱わない）</summary>
	/// <param name="text">文</param>
	/// <returns>行の一覧（元の文を指す）</returns>
	std::vector<std::string_view> SplitLines(std::string_view text) {
		std::vector<std::string_view> lines;
		size_t begin = 0;
		while (begin <= text.size()) {
			const size_t end = text.find('\n', begin);
			if (end == std::string_view::npos) {
				lines.push_back(text.substr(begin));
				break;
			}
			lines.push_back(text.substr(begin, end - begin));
			begin = end + 1;
		}
		return lines;
	}

	/// <summary>3 桁ごとにカンマを入れた文字列にする</summary>
	/// <param name="value">値（負なら先頭に "-"）</param>
	/// <returns>カンマ入りの文字列</returns>
	std::string WithCommas(int value) {
		std::string digits = std::to_string(value < 0 ? -value : value);
		std::string out;
		for (size_t i = 0; i < digits.size(); ++i) {
			if (i > 0 && (digits.size() - i) % kDigitGroupSize == 0) {
				out.push_back(',');
			}
			out.push_back(digits[i]);
		}
		return value < 0 ? "-" + out : out;
	}

	/// <summary>アクションがこのフレームに押されたか</summary>
	/// <param name="actions">アクションの入力（nullptr 可）</param>
	/// <param name="a">アクション</param>
	/// <returns>押されたら true（actions が nullptr なら false）</returns>
	bool Triggered(InputActionMap* actions, Action a) {
		return actions && actions->IsTriggered(static_cast<int>(a));
	}
}

ResultScene::ResultScene() = default;
ResultScene::~ResultScene() = default;

void ResultScene::Initialize() {
	// 配置・時間・色（Result.json）
	LoadResultLayout();
	Game::GetPostEffect()->ResetEffects();

	camera_ = std::make_unique<Camera>();
	camera_->SetTranslate({ 0.0f, 0.0f, -gResultLayout.cameraBackZ });
	camera_->SetRotate({ 0.0f, 0.0f, 0.0f });
	GetObject3DManager()->SetDefaultCamera(camera_.get());

	const StageClearRecord* record = GetGameSession()->GetStageClearRecord();
	stageName_ = record->GetStageName();
	clearTime_ = record->GetClearTime();
	purity_ = GetGameSession()->GetEtherState()->GetDifficulty();
	score_ = GetGameSession()->GetScoreManager()->GetScore();
	killCount_ = GetGameSession()->GetScoreManager()->GetKillCount();
	earnedEther_ = GetGameSession()->GetLootLedger()->GetEther();

	BuildRewards();
	SetupCaptureSprite();

	selected_ = (SelectableCount() > 0) ? 0 : ButtonIndex();
	lastColumn_ = 0;
	sellOpen_ = false;
	sellAmount_ = 1;
	soldEtherPopup_ = 0;
	soldPopupTime_ = kSoldPopupHiddenTime;
	time_ = 0.0f;
	backgroundOnly_ = false;
	uiAlpha_ = 1.0f;
	backgroundToggleTime_ = 0.0f;
}

void ResultScene::BuildRewards() {
	// 手に入れた素材だけをマスにする（Loot.json の並び）。ステージ報酬 → 部位破壊報酬の順に数え上げる
	stageSlots_.clear();
	partBreakSlots_.clear();
	const LootCatalog* catalog = LootCatalog::GetInstance();
	const LootLedger* ledger = GetGameSession()->GetLootLedger();
	for (int i = 0; i < catalog->GetItemCount(); ++i) {
		const LootItemDef* item = catalog->GetItem(i);
		const int stageCount = ledger->GetStageItemCount(item->id);
		if (stageCount > 0) {
			stageSlots_.push_back({ item, stageCount, 0.0f });
		}
		const int partCount = ledger->GetPartBreakItemCount(item->id);
		if (partCount > 0) {
			partBreakSlots_.push_back({ item, partCount, 0.0f });
		}
	}
	float t = gResultLayout.slotStart;
	for (RewardSlot& s : stageSlots_) { s.startTime = t; t += gResultLayout.slotStagger; }
	for (RewardSlot& s : partBreakSlots_) { s.startTime = t; t += gResultLayout.slotStagger; }
}

void ResultScene::SetupCaptureSprite() {
	captureSprite_.reset();
	const StageClearRecord* record = GetGameSession()->GetStageClearRecord();
	if (!record->HasCapture() || !GetSpriteManager()) {
		return;
	}

	// B が RegisterExternalTexture で登録した名前で引く（§3）。寿命は B の持ち主
	captureSprite_ = std::make_unique<SpriteInstance>();
	captureSprite_->Initialize(GetSpriteManager(), record->GetCaptureTextureName(), "ResultCapture");
	captureSize_ = { static_cast<float>(record->GetCaptureWidth()), static_cast<float>(record->GetCaptureHeight()) };
}

float ResultScene::CountUpEndTime() const {
	float end = gResultLayout.etherStart + gResultLayout.etherCountTime;
	for (const RewardSlot& s : stageSlots_) end = (std::max)(end, s.startTime + gResultLayout.slotCountTime);
	for (const RewardSlot& s : partBreakSlots_) end = (std::max)(end, s.startTime + gResultLayout.slotCountTime);
	return end;
}

void ResultScene::Finalize() {
	captureSprite_.reset();
}

// ===== 選ぶ =====

int ResultScene::SelectableCount() const {
	return static_cast<int>(stageSlots_.size() + partBreakSlots_.size());
}

ResultScene::RewardSlot* ResultScene::SelectableAt(int index) {
	return const_cast<RewardSlot*>(static_cast<const ResultScene*>(this)->SelectableAt(index));
}

const ResultScene::RewardSlot* ResultScene::SelectableAt(int index) const {
	if (index < 0) {
		return nullptr;
	}
	const size_t i = static_cast<size_t>(index);
	if (i < stageSlots_.size()) {
		return &stageSlots_[i];
	}
	if (i - stageSlots_.size() < partBreakSlots_.size()) {
		return &partBreakSlots_[i - stageSlots_.size()];
	}
	return nullptr;
}

bool ResultScene::IsPartBreakIndex(int index) const {
	return index >= static_cast<int>(stageSlots_.size()) && index < SelectableCount();
}

void ResultScene::Select(int index, bool playSound) {
	index = std::clamp(index, 0, ButtonIndex());
	if (index == selected_) {
		return;
	}
	selected_ = index;
	if (playSound) {
		SoundManager::GetInstance()->Play2DSound("se_ui_cursor");
	}
}

void ResultScene::MoveHorizontal(int dir) {
	// マスの間を順に（ステージ報酬 → 部位破壊報酬、端で折り返す）。「ステージ選択へ」の上では動かない
	const int count = SelectableCount();
	if (count == 0 || selected_ >= count) {
		return;
	}
	const int next = (selected_ + dir + count) % count;
	const int local = IsPartBreakIndex(next) ? next - static_cast<int>(stageSlots_.size()) : next;
	lastColumn_ = local % gResultLayout.slotColumns;
	Select(next, true);
}

void ResultScene::MoveVertical(int dir) {
	// 段の一覧（中身のある段だけ）：{ 最初の選択番号, マスの数 }。最後に「ステージ選択へ」
	struct Row { int first; int count; };
	std::vector<Row> rows;
	auto addRows = [&rows](int offset, size_t size) {
		for (size_t i = 0; i < size; i += gResultLayout.slotColumns) {
			rows.push_back({ offset + static_cast<int>(i), static_cast<int>((std::min)(size - i, static_cast<size_t>(gResultLayout.slotColumns))) });
		}
	};
	addRows(0, stageSlots_.size());
	addRows(static_cast<int>(stageSlots_.size()), partBreakSlots_.size());
	rows.push_back({ ButtonIndex(), 1 });

	int current = static_cast<int>(rows.size()) - 1;
	for (int r = 0; r < static_cast<int>(rows.size()); ++r) {
		if (selected_ >= rows[r].first && selected_ < rows[r].first + rows[r].count) { current = r; break; }
	}
	const int target = current + dir;
	if (target < 0 || target >= static_cast<int>(rows.size())) {
		return;
	}
	const Row& row = rows[static_cast<size_t>(target)];
	if (row.first == ButtonIndex()) {
		Select(ButtonIndex(), true);
		return;
	}
	Select(row.first + (std::min)(lastColumn_, row.count - 1), true);
}

ResultScene::PanelLayout ResultScene::MakeLayout(float slideX) const {
	PanelLayout l;
	const float gridW = gResultLayout.slotSize * gResultLayout.slotColumns + gResultLayout.slotGap * (gResultLayout.slotColumns - 1);
	l.panelX = gResultLayout.panelX + slideX;
	l.innerX = l.panelX + (gResultLayout.panelW - gridW) * 0.5f;
	l.innerW = gridW;
	l.stageHeaderY = gResultLayout.panelY + gResultLayout.stageHeaderTopPad;
	l.stageGridY = l.stageHeaderY + gResultLayout.headerToGridGap;
	l.stageRows = RowsFor(stageSlots_.size(), gResultLayout.stageSlotRows);
	l.partHeaderY = l.stageGridY + GridHeight(l.stageRows) + gResultLayout.sectionGap;
	l.partGridY = l.partHeaderY + gResultLayout.headerToGridGap;
	l.partRows = RowsFor(partBreakSlots_.size(), gResultLayout.partBreakSlotRows);
	l.descY = l.partGridY + GridHeight(l.partRows) + gResultLayout.sectionGap;
	l.buttonY = gResultLayout.panelY + gResultLayout.panelH - gResultLayout.buttonBottomPad - gResultLayout.buttonH;
	l.descH = l.buttonY - gResultLayout.descToButtonGap - l.descY;
	return l;
}

ResultScene::Rect ResultScene::SlotRect(const PanelLayout& layout, int selectableIndex) const {
	const bool part = IsPartBreakIndex(selectableIndex);
	const int local = part ? selectableIndex - static_cast<int>(stageSlots_.size()) : selectableIndex;
	const float gridY = part ? layout.partGridY : layout.stageGridY;
	return { { layout.innerX + (local % gResultLayout.slotColumns) * (gResultLayout.slotSize + gResultLayout.slotGap), gridY + (local / gResultLayout.slotColumns) * (gResultLayout.slotSize + gResultLayout.slotGap) },
		{ gResultLayout.slotSize, gResultLayout.slotSize } };
}

ResultScene::Rect ResultScene::ButtonRect(const PanelLayout& layout) const {
	return { { layout.innerX, layout.buttonY }, { layout.innerW, gResultLayout.buttonH } };
}

// ===== 売る =====

ResultScene::Rect ResultScene::SellArrowRect(const PanelLayout& layout, int dir) const {
	// 売る数の ▲（dir > 0）と ▼（dir < 0）。数の上と下に置く（小窓は説明の欄に重ねて出す）
	const float centerX = layout.innerX + layout.innerW * 0.5f - gResultLayout.sellAmountOffsetX;
	const float y = (dir > 0) ? layout.descY + gResultLayout.sellUpArrowY : layout.descY + gResultLayout.sellDownArrowY;
	return { { centerX - gResultLayout.sellArrowHalfW, y }, { gResultLayout.sellArrowW, gResultLayout.sellArrowH } };
}

ResultScene::Rect ResultScene::SellButtonRect(const PanelLayout& layout, bool confirm) const {
	const float w = gResultLayout.sellButtonW;
	const float y = layout.descY + layout.descH - gResultLayout.sellButtonBottomPad - gResultLayout.sellButtonH;
	const float centerX = layout.innerX + layout.innerW * 0.5f;
	const float x = confirm ? centerX - w - gResultLayout.sellButtonHalfGap : centerX + gResultLayout.sellButtonHalfGap;
	return { { x, y }, { w, gResultLayout.sellButtonH } };
}

void ResultScene::OpenSell() {
	const RewardSlot* slot = SelectableAt(selected_);
	if (!slot || !slot->item || slot->count <= 0) {
		return;
	}
	if (slot->item->sellPrice <= 0) {
		SoundManager::GetInstance()->Play2DSound("se_ui_cancel");   // 売れない素材
		return;
	}
	sellOpen_ = true;
	sellAmount_ = 1;
	sellFocusCancel_ = false;
	SoundManager::GetInstance()->Play2DSound("se_ui_decide");
}

void ResultScene::UpdateSell(InputActionMap* actions, const UIPointer& pointer) {
	const RewardSlot* slot = SelectableAt(selected_);
	if (!slot || !slot->item) {
		sellOpen_ = false;
		return;
	}
	const PanelLayout layout = MakeLayout(0.0f);
	auto changeAmount = [this, slot](int delta) {
		const int next = std::clamp(sellAmount_ + delta, 1, slot->count);
		if (next == sellAmount_) {
			return;
		}
		sellAmount_ = next;
		SoundManager::GetInstance()->Play2DSound("se_ui_cursor");
	};

	auto focus = [this](bool cancelButton) {
		if (sellFocusCancel_ == cancelButton) {
			return;
		}
		sellFocusCancel_ = cancelButton;
		SoundManager::GetInstance()->Play2DSound("se_ui_cursor");
	};

	// ↑↓：売る数、←→：［売る］［やめる］
	if (Triggered(actions, Action::kMenuUp)) {
		changeAmount(+1);
	}
	if (Triggered(actions, Action::kMenuDown)) {
		changeAmount(-1);
	}
	if (Triggered(actions, Action::kMenuLeft)) {
		focus(false);
	}
	if (Triggered(actions, Action::kMenuRight)) {
		focus(true);
	}

	// 決定は選んでいるボタン。キャンセルはいつでもやめる
	bool sell = false;
	bool cancel = Triggered(actions, Action::kMenuCancel);
	if (Triggered(actions, Action::kMenuConfirm)) {
		if (sellFocusCancel_) {
			cancel = true;
		} else {
			sell = true;
		}
	}

	// マウス：ボタンに乗せたら選ぶ、クリックで実行。▲▼ のクリックで数を増減
	if (pointer.valid) {
		const bool overSell = SellButtonRect(layout, true).Contains(pointer.position);
		const bool overCancel = SellButtonRect(layout, false).Contains(pointer.position);
		if (pointer.moved || pointer.clicked) {
			if (overSell) {
				focus(false);
			} else if (overCancel) {
				focus(true);
			}
		}
		if (pointer.clicked) {
			if (SellArrowRect(layout, +1).Contains(pointer.position)) {
				changeAmount(+1);
			} else if (SellArrowRect(layout, -1).Contains(pointer.position)) {
				changeAmount(-1);
			} else if (overSell) {
				sell = true;
			} else if (overCancel) {
				cancel = true;
			}
		}
	}

	if (sell) {
		ExecuteSell();
	} else if (cancel) {
		sellOpen_ = false;
		SoundManager::GetInstance()->Play2DSound("se_ui_cancel");
	}
}

void ResultScene::ExecuteSell() {
	RewardSlot* slot = SelectableAt(selected_);
	sellOpen_ = false;
	if (!slot || !slot->item) {
		return;
	}
	const int amount = std::clamp(sellAmount_, 1, slot->count);
	const int gain = slot->item->sellPrice * amount;
	if (gain <= 0) {
		return;
	}

	// 所持へ足す（無限の扱いの間は表示は 99,999 のまま。「+N」で見せる）。素材の数はこの画面の表示だけ減らす（集計は展示用）
	GetGameSession()->GetEtherState()->AddHand(static_cast<float>(gain));
	soldEtherPopup_ = (soldPopupTime_ < gResultLayout.soldPopupTime) ? soldEtherPopup_ + gain : gain;
	soldPopupTime_ = 0.0f;
	SoundManager::GetInstance()->Play2DSound("se_ui_decide");

	slot->count -= amount;
	if (slot->count <= 0) {
		// 売りきったマスは消して詰める
		const bool part = IsPartBreakIndex(selected_);
		if (part) {
			partBreakSlots_.erase(partBreakSlots_.begin() + (selected_ - static_cast<int>(stageSlots_.size())));
		} else {
			stageSlots_.erase(stageSlots_.begin() + selected_);
		}
		if (SelectableCount() == 0) {
			selected_ = ButtonIndex();
		} else {
			selected_ = (std::min)(selected_, SelectableCount() - 1);
		}
	}
}

void ResultScene::GoToStageSelect() {
	SoundManager::GetInstance()->Play2DSound("se_ui_decide");
	// ポーズの「ステージセレクトに戻る」（⑩）と同じく、コクピットの起動から
	SceneManager::GetInstance()->ChangeScene("STAGESELECT");
}

// ===== 更新 =====

void ResultScene::Update() {
	if (SceneManager::GetInstance()->IsTransitioning()) {
		return;
	}

	const float dt = GetDxCore()->GetDeltaTime();
	time_ += dt;
	backgroundToggleTime_ += dt;
	soldPopupTime_ += dt;
	const float targetAlpha = backgroundOnly_ ? 0.0f : 1.0f;
	uiAlpha_ += (targetAlpha - uiAlpha_) * (std::min)(1.0f, dt * gResultLayout.uiAlphaFollowSpeed);

	camera_->Update();

	InputActionMap* actions = GetInput()->GetActionMap();
	const UIPointer pointer = UIPointer::FromInput(GetInput());

	// 売る小窓の間は小窓だけが入力を読む
	if (sellOpen_) {
		UpdateSell(actions, pointer);
		return;
	}

	// 背景を見る：キャンセルで UI を隠す ↔ 戻す。隠している間は決定・クリックでも戻る
	if (Triggered(actions, Action::kMenuCancel)
		|| (backgroundOnly_ && (Triggered(actions, Action::kMenuConfirm) || (pointer.valid && pointer.clicked)))) {
		backgroundOnly_ = !backgroundOnly_;
		backgroundToggleTime_ = 0.0f;
		SoundManager::GetInstance()->Play2DSound(backgroundOnly_ ? "se_ui_cursor" : "se_ui_cancel");
		return;
	}
	if (backgroundOnly_) {
		return;
	}

	const bool confirm = Triggered(actions, Action::kMenuConfirm);
	const bool leave = Triggered(actions, Action::kPause);
	const bool click = pointer.valid && pointer.clicked;

	// 数え上げの途中なら、まず最後まで飛ばす
	if (IsCounting()) {
		if (confirm || leave || click) {
			time_ = CountUpEndTime();
		}
		return;
	}

	// 十字キーで選ぶ
	if (Triggered(actions, Action::kMenuLeft)) {
		MoveHorizontal(-1);
	}
	if (Triggered(actions, Action::kMenuRight)) {
		MoveHorizontal(+1);
	}
	if (Triggered(actions, Action::kMenuUp)) {
		MoveVertical(-1);
	}
	if (Triggered(actions, Action::kMenuDown)) {
		MoveVertical(+1);
	}

	// マウス：乗せたら選ぶ、クリックで決定
	bool clickedTarget = false;
	if (pointer.valid && (pointer.moved || click)) {
		const PanelLayout layout = MakeLayout(0.0f);
		for (int i = 0; i < SelectableCount(); ++i) {
			if (!SlotRect(layout, i).Contains(pointer.position)) {
				continue;
			}
			const int local = IsPartBreakIndex(i) ? i - static_cast<int>(stageSlots_.size()) : i;
			lastColumn_ = local % gResultLayout.slotColumns;
			Select(i, true);
			clickedTarget = click;
			break;
		}
		if (ButtonRect(layout).Contains(pointer.position)) {
			Select(ButtonIndex(), true);
			clickedTarget = click;
		}
	}

	if (confirm || clickedTarget) {
		if (selected_ == ButtonIndex()) {
			GoToStageSelect();
		} else {
			OpenSell();
		}
		return;
	}
	if (leave) {
		GoToStageSelect();
		return;
	}
}

// ===== 描く =====

void ResultScene::Draw() {
	TextRenderer* tr = TextRenderer::GetInstance();
	if (!tr->IsInitialized()) {
		return;
	}

	const float screenW = static_cast<float>(GetDxCore()->GetUIWidth());
	const float screenH = static_cast<float>(GetDxCore()->GetUIHeight());

	DrawBackground(screenW, screenH);

	const float ui = Easing::Clamp01(uiAlpha_);
	if (ui > kUiVisibleAlpha) {
		DrawRecordPanel(ui);
		DrawEarnedEther(ui);
		DrawHandEther(ui);
		DrawRewardPanel(ui);
	}
	DrawHint(screenW, screenH, ui);
	tr->Flush();
}

void ResultScene::DrawBackground(float screenW, float screenH) {
	TextRenderer* tr = TextRenderer::GetInstance();
	const float zoom = 1.0f + gResultLayout.zoomAmount * Easing::EaseOutCubic01(time_ / gResultLayout.zoomTime);

	if (captureSprite_ && captureSize_.x > 0.0f && captureSize_.y > 0.0f) {
		// 画面の縦横比で切り抜いて（はみ出す側を削る）、寄る分だけ真ん中を小さく切り抜く。
		// キャプチャは描画解像度（GetRenderWidth/Height）、画面は UI 座標なので画面全体に引き伸ばす（§3）
		const float screenAspect = screenW / screenH;
		Vector2 crop = captureSize_;
		if (crop.x / crop.y > screenAspect) {
			crop.x = crop.y * screenAspect;
		} else {
			crop.y = crop.x / screenAspect;
		}
		crop = { crop.x / zoom, crop.y / zoom };
		captureSprite_->SetPosition({ 0.0f, 0.0f });
		captureSprite_->SetSize({ screenW, screenH });
		captureSprite_->SetTextureLeftTop({ (captureSize_.x - crop.x) * 0.5f, (captureSize_.y - crop.y) * 0.5f });
		captureSprite_->SetTextureSize(crop);
		captureSprite_->SetColor({ 1.0f, 1.0f, 1.0f, 1.0f });
		GetSpriteManager()->DrawSetting();
		captureSprite_->Update();
		captureSprite_->Draw();
	} else {
		DrawFallbackBackground(screenW, screenH);
	}

	// 文字を読みやすくする暗がり（背景を見る間は消す）
	const float ui = Easing::Clamp01(uiAlpha_);
	if (ui > kUiVisibleAlpha) {
		tr->DrawRect({ 0.0f, 0.0f }, { screenW, screenH }, { 0.0f, 0.0f, 0.0f, gResultLayout.dimAlpha * ui });
		// 左上と右側を少し濃く（細い帯を重ねてなめらかに）
		constexpr int kStrips = 16;
		for (int i = 0; i < kStrips; ++i) {
			const float t = static_cast<float>(i) / kStrips;
			const float w = gResultLayout.sideShadeWidth / kStrips;
			tr->DrawRect({ t * gResultLayout.sideShadeWidth, 0.0f }, { w + 1.0f, screenH }, { 0.0f, 0.0f, 0.0f, gResultLayout.sideShadeAlpha * (1.0f - t) * ui });
			tr->DrawRect({ screenW - (t + 1.0f / kStrips) * gResultLayout.sideShadeWidth, 0.0f }, { w + 1.0f, screenH },
				{ 0.0f, 0.0f, 0.0f, gResultLayout.sideShadeAlpha * (1.0f - t) * ui });
		}
	}
}

void ResultScene::DrawFallbackBackground(float screenW, float screenH) {
	// 撃破の瞬間の 1 枚が無いとき（F2 のデバッグ遷移・B が無い間）：暗い紺の縦グラデーション＋ぼかした光の帯
	TextRenderer* tr = TextRenderer::GetInstance();
	constexpr int kRows = 30;
	const float rowH = screenH / kRows;
	for (int i = 0; i < kRows; ++i) {
		const float t = static_cast<float>(i) / (kRows - 1);
		const Vector4 c{ gResultLayout.fallbackBottomR + gResultLayout.fallbackRangeR * (1.0f - t), gResultLayout.fallbackBottomG + gResultLayout.fallbackRangeG * (1.0f - t), gResultLayout.fallbackBottomB + gResultLayout.fallbackRangeB * (1.0f - t), 1.0f };
		tr->DrawRect({ 0.0f, rowH * i }, { screenW, rowH + 1.0f }, c);
	}

	// 光の帯：細い横長の矩形を中心ほど濃く重ねる。ゆっくり上下に揺れる
	struct Band { float y; float height; Vector4 color; float speed; float phase; };
	const Band bands[] = {
		{ 0.38f, 140.0f, { 0.0f, 0.641f, 1.0f, 0.10f }, 0.21f, 0.0f },   // エーテルの水色
		{ 0.62f, 90.0f, { 1.0f, 0.82f, 0.45f, 0.07f }, 0.17f, 1.7f },    // 金
		{ 0.20f, 60.0f, { 0.6f, 0.75f, 1.0f, 0.05f }, 0.27f, 3.1f },
	};
	constexpr int kLayers = 10;
	for (const Band& b : bands) {
		const float cy = screenH * b.y + std::sin(time_ * b.speed + b.phase) * gResultLayout.bandSwayPixels;
		for (int k = 0; k < kLayers; ++k) {
			const float s = 1.0f - static_cast<float>(k) / kLayers;   // 外側ほど太く薄く
			const float h = b.height * s;
			tr->DrawRect({ 0.0f, cy - h * 0.5f }, { screenW, h }, b.color);
		}
	}
}

// ----- 左上：記録 -----

void ResultScene::DrawRecordPanel(float uiAlpha) {
	TextRenderer* tr = TextRenderer::GetInstance();
	const float appear = Easing::EaseOutCubic01((time_ - gResultLayout.recordAppear) / gResultLayout.appearTime);
	if (appear <= 0.0f) {
		return;
	}
	const float a = appear * uiAlpha;
	const float x = gResultLayout.recordX - (1.0f - appear) * gResultLayout.slideDistance;
	const float y = gResultLayout.recordY;
	const Vector4 shadow{ 0.0f, 0.0f, 0.0f, a };

	tr->DrawRect({ x, y }, { gResultLayout.recordW, gResultLayout.recordH }, WithAlpha(gResultLayout.panelColor, a));
	tr->DrawRect({ x, y }, { gResultLayout.accentBarWidth, gResultLayout.recordH }, WithAlpha(gResultLayout.gold, gResultLayout.accentBarAlpha * a));

	tr->DrawText("STAGE CLEAR", { x + gResultLayout.recordPadX, y + gResultLayout.recordTitleY }, gResultLayout.recordTitleScale, WithAlpha(gResultLayout.gold, a), gResultLayout.textOutline, shadow);
	tr->DrawText(stageName_, { x + gResultLayout.recordPadX, y + gResultLayout.stageNameY }, gResultLayout.stageNameScale, { 1.0f, 1.0f, 1.0f, a }, gResultLayout.textOutlineBold, shadow);
	tr->DrawRect({ x + gResultLayout.recordPadX, y + gResultLayout.recordRuleY }, { gResultLayout.recordW - gResultLayout.recordRuleInsetTotal, gResultLayout.recordRuleThickness }, WithAlpha(gResultLayout.gold, gResultLayout.recordRuleAlpha * a));

	char purityBuf[32];
	std::snprintf(purityBuf, sizeof(purityBuf), "%.1f", purity_);
	char timeBuf[32];
	{
		const int cs = static_cast<int>(clearTime_ * kCentisecondsPerSecondF);
		const int mm = (std::min)(cs / kCentisecondsPerMinute, kMaxDisplayMinutes);
		std::snprintf(timeBuf, sizeof(timeBuf), "%02d' %02d\" %02d", mm, (cs / kCentisecondsPerSecond) % kSecondsPerMinute, cs % kCentisecondsPerSecond);
	}
	const std::string scoreText = WithCommas(score_);
	const std::string killText = WithCommas(killCount_);

	struct Row { const char* label; const char* value; };
	const Row rows[] = {
		{ "純度", purityBuf },
		{ "クリアタイム", timeBuf },
		{ "スコア", scoreText.c_str() },
		{ "撃破数", killText.c_str() },
	};
	float ry = y + gResultLayout.recordRowsTop;
	for (size_t i = 0; i < std::size(rows); ++i) {
		// 1 行ずつ少し遅れて出す
		const float rowA = a * Easing::Clamp01((time_ - gResultLayout.recordAppear - gResultLayout.recordRowStagger * static_cast<float>(i)) / gResultLayout.recordRowFadeTime);
		tr->DrawText(rows[i].label, { x + gResultLayout.recordRowPadX, ry + gResultLayout.recordLabelOffsetY }, gResultLayout.labelScale, { gResultLayout.labelTextR, gResultLayout.labelTextG, gResultLayout.labelTextB, rowA }, gResultLayout.textOutline,
			{ 0.0f, 0.0f, 0.0f, rowA });
		const float vw = tr->MeasureWidth(rows[i].value, gResultLayout.valueScale);
		tr->DrawText(rows[i].value, { x + gResultLayout.recordW - gResultLayout.recordRowPadX - vw, ry }, gResultLayout.valueScale, { 1.0f, 1.0f, 1.0f, rowA }, gResultLayout.textOutline,
			{ 0.0f, 0.0f, 0.0f, rowA });
		ry += gResultLayout.rowH;
	}
}

void ResultScene::DrawEarnedEther(float uiAlpha) {
	// 記録の下：このステージで手に入れたエーテル（数え上がる）
	TextRenderer* tr = TextRenderer::GetInstance();
	const float appear = Easing::EaseOutCubic01((time_ - gResultLayout.recordAppear - gResultLayout.earnedAppearDelay) / gResultLayout.appearTime);
	if (appear <= 0.0f) {
		return;
	}
	const float a = appear * uiAlpha;
	const float x = gResultLayout.recordX - (1.0f - appear) * gResultLayout.slideDistance;
	const LootItemDef& ether = LootCatalog::GetInstance()->GetEther();
	const Vector4 shadow{ 0.0f, 0.0f, 0.0f, a };

	tr->DrawRect({ x, (gResultLayout.recordY + gResultLayout.recordH + gResultLayout.earnedGap) }, { gResultLayout.recordW, gResultLayout.earnedH }, WithAlpha(gResultLayout.panelColor, a));
	tr->DrawRect({ x, (gResultLayout.recordY + gResultLayout.recordH + gResultLayout.earnedGap) }, { gResultLayout.accentBarWidth, gResultLayout.earnedH }, WithAlpha(ether.color, gResultLayout.accentBarAlpha * a));
	DrawItemIcon(ether, { x + gResultLayout.recordPadX, (gResultLayout.recordY + gResultLayout.recordH + gResultLayout.earnedGap) + gResultLayout.earnedIconY }, gResultLayout.smallIconSize, a);
	tr->DrawText("獲得エーテル", { x + gResultLayout.earnedLabelX, (gResultLayout.recordY + gResultLayout.recordH + gResultLayout.earnedGap) + gResultLayout.earnedLabelY }, gResultLayout.smallTextScale, { gResultLayout.etherLabelR, gResultLayout.etherLabelG, gResultLayout.etherLabelB, a }, gResultLayout.textOutline, shadow);

	const float progress = Easing::Clamp01((time_ - gResultLayout.etherStart) / gResultLayout.etherCountTime);
	const int shown = static_cast<int>(static_cast<float>(earnedEther_) * Easing::EaseOutCubic01(progress) + 0.5f);
	const std::string text = "+" + WithCommas(shown);
	const float scale = gResultLayout.earnedValueScale;
	const float w = tr->MeasureWidth(text, scale);
	tr->DrawText(text, { x + gResultLayout.recordW - gResultLayout.recordRowPadX - w, (gResultLayout.recordY + gResultLayout.recordH + gResultLayout.earnedGap) + gResultLayout.earnedValueY }, scale, WithAlpha(ether.color, a), gResultLayout.textOutlineBold, shadow);
}

// ----- 右上：所持エーテル -----

void ResultScene::DrawHandEther(float uiAlpha) {
	TextRenderer* tr = TextRenderer::GetInstance();
	const float appear = Easing::EaseOutCubic01((time_ - gResultLayout.panelAppear) / gResultLayout.appearTime);
	if (appear <= 0.0f) {
		return;
	}
	const float a = appear * uiAlpha;
	const float x = gResultLayout.panelX + (1.0f - appear) * gResultLayout.slideDistance;
	const LootItemDef& ether = LootCatalog::GetInstance()->GetEther();
	const Vector4 shadow{ 0.0f, 0.0f, 0.0f, a };

	tr->DrawRect({ x, gResultLayout.handY }, { gResultLayout.panelW, gResultLayout.handH }, WithAlpha(gResultLayout.panelColor, a));
	tr->DrawRect({ x, gResultLayout.handY + gResultLayout.handH - gResultLayout.handUnderlineH }, { gResultLayout.panelW, gResultLayout.handUnderlineH }, WithAlpha(ether.color, gResultLayout.handUnderlineAlpha * a));
	DrawItemIcon(ether, { x + gResultLayout.handIconX, gResultLayout.handY + gResultLayout.handIconY }, gResultLayout.smallIconSize, a);
	tr->DrawText("所持エーテル", { x + gResultLayout.handLabelX, gResultLayout.handY + gResultLayout.handLabelY }, gResultLayout.smallTextScale, { gResultLayout.etherLabelR, gResultLayout.etherLabelG, gResultLayout.etherLabelB, a }, gResultLayout.textOutline, shadow);

	// 所持が無限の扱いの間は 99,999（賭ける画面と同じ）
	const EtherState* state = GetGameSession()->GetEtherState();
	const int hand = state->IsInfiniteHand() ? kHandDisplayMax
		: (std::min)(static_cast<int>(std::lround(state->GetHand())), kHandDisplayMax);
	const std::string text = WithCommas(hand);
	const float scale = 1.0f;
	const float w = tr->MeasureWidth(text, scale);
	const float valueX = x + gResultLayout.panelW - gResultLayout.handPadRight - w;
	tr->DrawText(text, { valueX, gResultLayout.handY + gResultLayout.handValueY }, scale, WithAlpha(ether.color, a), gResultLayout.textOutlineBold, shadow);

	// 売った分の「+N」：数字の左に出て、少し上がりながら消える
	if (soldPopupTime_ < gResultLayout.soldPopupTime && soldEtherPopup_ > 0) {
		const float t = soldPopupTime_ / gResultLayout.soldPopupTime;
		const float pa = a * (1.0f - Easing::Clamp01((t - gResultLayout.popupFadeStart) / gResultLayout.popupFadeSpan)) * Easing::Clamp01(soldPopupTime_ / gResultLayout.popupFadeIn);
		const std::string popup = "+" + WithCommas(soldEtherPopup_);
		const float ps = gResultLayout.soldPopupScale;
		const float pw = tr->MeasureWidth(popup, ps);
		tr->DrawText(popup, { valueX - gResultLayout.popupGap - pw, gResultLayout.handY + gResultLayout.handLabelY - gResultLayout.popupRise * Easing::EaseOutCubic01(t) }, ps,
			{ 1.0f, gResultLayout.popupColorG, gResultLayout.popupColorB, pa }, gResultLayout.textOutline, { 0.0f, 0.0f, 0.0f, pa });
	}
}

// ----- 右のパネル：報酬のマスと説明 -----

void ResultScene::DrawRewardPanel(float uiAlpha) {
	TextRenderer* tr = TextRenderer::GetInstance();
	const float appear = Easing::EaseOutCubic01((time_ - gResultLayout.panelAppear) / gResultLayout.appearTime);
	if (appear <= 0.0f) {
		return;
	}
	const float a = appear * uiAlpha;
	const PanelLayout layout = MakeLayout((1.0f - appear) * gResultLayout.slideDistance);
	const Vector4 shadow{ 0.0f, 0.0f, 0.0f, a };

	tr->DrawRect({ layout.panelX, gResultLayout.panelY }, { gResultLayout.panelW, gResultLayout.panelH }, WithAlpha(gResultLayout.panelColor, a));

	auto header = [&](const char* text, float y) {
		tr->DrawText(text, { layout.innerX, y }, gResultLayout.smallTextScale, WithAlpha(gResultLayout.gold, a), gResultLayout.textOutline, shadow);
		tr->DrawRect({ layout.innerX, y + gResultLayout.headerRuleY }, { layout.innerW, gResultLayout.headerRuleThickness }, WithAlpha(gResultLayout.gold, gResultLayout.headerRuleAlpha * a));
	};

	header("ステージ報酬", layout.stageHeaderY);
	DrawSlotGrid(stageSlots_, { layout.innerX, layout.stageGridY }, gResultLayout.stageSlotRows, 0, a);

	// 部位破壊報酬（壊していなければ空のマス）
	header("部位破壊報酬", layout.partHeaderY);
	DrawSlotGrid(partBreakSlots_, { layout.innerX, layout.partGridY }, gResultLayout.partBreakSlotRows,
		static_cast<int>(stageSlots_.size()), a);

	if (sellOpen_) {
		DrawSellWindow(layout, a);
	} else {
		DrawDescription(layout, a);
	}
	DrawStageSelectButton(layout, a);
}

void ResultScene::DrawSlotGrid(const std::vector<RewardSlot>& slots, Vector2 origin, int minRows,
	int selectableOffset, float uiAlpha) {
	TextRenderer* tr = TextRenderer::GetInstance();
	const int total = RowsFor(slots.size(), minRows) * gResultLayout.slotColumns;

	for (int i = 0; i < total; ++i) {
		const Vector2 pos{ origin.x + (i % gResultLayout.slotColumns) * (gResultLayout.slotSize + gResultLayout.slotGap), origin.y + (i / gResultLayout.slotColumns) * (gResultLayout.slotSize + gResultLayout.slotGap) };
		const bool filled = i < static_cast<int>(slots.size());

		if (!filled) {
			// 空のマス
			tr->DrawRect(pos, { gResultLayout.slotSize, gResultLayout.slotSize }, { 1.0f, 1.0f, 1.0f, gResultLayout.emptySlotFillAlpha * uiAlpha });
			DrawFrame(pos, { gResultLayout.slotSize, gResultLayout.slotSize }, 1.0f, { 1.0f, 1.0f, 1.0f, gResultLayout.emptySlotFrameAlpha * uiAlpha });
			continue;
		}

		const RewardSlot& slot = slots[static_cast<size_t>(i)];
		const float appear = Easing::Clamp01((time_ - slot.startTime + gResultLayout.slotAppearLead) / gResultLayout.slotAppearTime);
		tr->DrawRect(pos, { gResultLayout.slotSize, gResultLayout.slotSize }, { 1.0f, 1.0f, 1.0f, gResultLayout.slotFillAlpha * uiAlpha });
		DrawFrame(pos, { gResultLayout.slotSize, gResultLayout.slotSize }, 1.0f, { 1.0f, 1.0f, 1.0f, gResultLayout.slotFrameAlpha * uiAlpha });
		if (appear <= 0.0f) {
			continue;
		}
		const float a = appear * uiAlpha;

		// 出たときに少し大きい所から収まる
		const float pop = 1.0f + gResultLayout.slotPopScale * (1.0f - Easing::EaseOutCubic01(appear));
		const float iconSize = gResultLayout.slotSize * 0.5f * pop;
		DrawItemIcon(*slot.item, { pos.x + (gResultLayout.slotSize - iconSize) * 0.5f, pos.y + gResultLayout.slotIconOffsetY + (gResultLayout.slotSize * 0.5f - iconSize) * 0.5f },
			iconSize, a);

		const float progress = Easing::Clamp01((time_ - slot.startTime) / gResultLayout.slotCountTime);
		const int shown = static_cast<int>(static_cast<float>(slot.count) * progress + 0.5f);
		char buf[16];
		std::snprintf(buf, sizeof(buf), "×%d", shown);
		const float cs = gResultLayout.slotCountScale;
		const float cw = tr->MeasureWidth(buf, cs);
		tr->DrawText(buf, { pos.x + gResultLayout.slotSize - gResultLayout.slotCountPadRight - cw, pos.y + gResultLayout.slotSize - gResultLayout.slotCountPadBottom }, cs, { 1.0f, 1.0f, 1.0f, a }, gResultLayout.textOutline,
			{ 0.0f, 0.0f, 0.0f, a });

		// 選んでいるマスの枠（ゆっくり明滅）
		if (selectableOffset + i == selected_) {
			const float pulse = gResultLayout.pulseMinAlpha + gResultLayout.pulseAlphaRange * std::sin(time_ * gResultLayout.pulseSpeed);
			DrawFrame({ pos.x - gResultLayout.selectFrameOffset, pos.y - gResultLayout.selectFrameOffset }, { gResultLayout.slotSize + gResultLayout.selectFrameGrow, gResultLayout.slotSize + gResultLayout.selectFrameGrow }, gResultLayout.selectFrameThickness, WithAlpha(gResultLayout.gold, pulse * a));
		}
	}
}

void ResultScene::DrawItemIcon(const LootItemDef& item, Vector2 pos, float size, float alpha) {
	// アイコンの画像はまだ無い（23 番 §2.1）。色付きの図形で代わりにする。画像ができたらここだけ差し替える
	TextRenderer* tr = TextRenderer::GetInstance();
	const Vector4& c = item.color;
	tr->DrawRect(pos, { size, size }, { c.x * gResultLayout.iconBaseDarken, c.y * gResultLayout.iconBaseDarken, c.z * gResultLayout.iconBaseDarken, alpha });
	const float inset = size * gResultLayout.iconInsetRatio;
	tr->DrawRect({ pos.x + inset, pos.y + inset }, { size - inset * 2.0f, size - inset * 2.0f }, WithAlpha(c, alpha));
	// 左上のつや
	tr->DrawRect({ pos.x + inset, pos.y + inset }, { (size - inset * 2.0f) * gResultLayout.iconGlossW, (size - inset * 2.0f) * gResultLayout.iconGlossH },
		{ 1.0f, 1.0f, 1.0f, gResultLayout.iconGlossAlpha * alpha });
}

void ResultScene::DrawDescription(const PanelLayout& layout, float uiAlpha) {
	TextRenderer* tr = TextRenderer::GetInstance();
	const Vector2 origin{ layout.innerX, layout.descY };
	const float width = layout.innerW;
	tr->DrawRect(origin, { width, layout.descH }, { 0.0f, 0.0f, 0.0f, gResultLayout.descBgAlpha * uiAlpha });
	DrawFrame(origin, { width, layout.descH }, 1.0f, { 1.0f, 1.0f, 1.0f, gResultLayout.descFrameAlpha * uiAlpha });
	const Vector4 shadow{ 0.0f, 0.0f, 0.0f, uiAlpha };

	const RewardSlot* slot = SelectableAt(selected_);
	if (!slot || !slot->item) {
		const char* text = (SelectableCount() == 0) ? "素材は手に入らなかった" : "素材を選ぶと説明が出る";
		tr->DrawText(text, { origin.x + gResultLayout.descPad, origin.y + gResultLayout.descPad }, gResultLayout.descEmptyScale, { gResultLayout.descEmptyGray, gResultLayout.descEmptyGray, gResultLayout.descEmptyGray, gResultLayout.descEmptyAlpha * uiAlpha }, gResultLayout.textOutline, shadow);
		return;
	}
	// まだ出ていないマスの説明は出さない（数え上げの順を崩さない）
	const float a = uiAlpha * Easing::Clamp01((time_ - slot->startTime + gResultLayout.slotAppearLead) / gResultLayout.slotAppearTime);
	if (a <= 0.0f) {
		return;
	}
	const Vector4 textShadow{ 0.0f, 0.0f, 0.0f, a };
	const LootItemDef& item = *slot->item;

	DrawItemIcon(item, { origin.x + gResultLayout.descPad, origin.y + gResultLayout.descPad }, gResultLayout.descIconSize, a);
	tr->DrawText(item.displayName, { origin.x + gResultLayout.descNameX, origin.y + gResultLayout.descTopRowY }, gResultLayout.descNameScale, { 1.0f, 1.0f, 1.0f, a }, gResultLayout.textOutline, textShadow);

	char rarityBuf[32];
	std::snprintf(rarityBuf, sizeof(rarityBuf), "レア度 %d", item.rarity);
	tr->DrawText(rarityBuf, { origin.x + gResultLayout.descRarityX, origin.y + gResultLayout.descSecondRowY }, gResultLayout.descSmallScale, WithAlpha(LootCatalog::GetInstance()->GetRarityColor(item.rarity), a), gResultLayout.textOutline,
		textShadow);

	char countBuf[48];
	std::snprintf(countBuf, sizeof(countBuf), "%s ×%d", IsPartBreakIndex(selected_) ? "部位破壊" : "今回", slot->count);
	const float cw = tr->MeasureWidth(countBuf, gResultLayout.descCountScale);
	tr->DrawText(countBuf, { origin.x + width - gResultLayout.descPad - cw, origin.y + gResultLayout.descTopRowY }, gResultLayout.descCountScale, { gResultLayout.descCountGray, gResultLayout.descCountGray, gResultLayout.descCountGray, a }, gResultLayout.textOutline,
		textShadow);
	if (item.sellPrice > 0) {
		const std::string price = "売値 " + WithCommas(item.sellPrice);
		const float pw = tr->MeasureWidth(price, gResultLayout.descSmallScale);
		tr->DrawText(price, { origin.x + width - gResultLayout.descPad - pw, origin.y + gResultLayout.descSecondRowY }, gResultLayout.descSmallScale, { gResultLayout.priceR, gResultLayout.priceG, gResultLayout.priceB, a }, gResultLayout.textOutline,
			textShadow);
	}

	tr->DrawRect({ origin.x + gResultLayout.descPad, origin.y + gResultLayout.descRuleY }, { width - gResultLayout.descRuleInsetTotal, 1.0f }, { 1.0f, 1.0f, 1.0f, gResultLayout.descRuleAlpha * a });
	float ly = origin.y + gResultLayout.descTextTop;
	for (std::string_view line : SplitLines(item.description)) {
		tr->DrawText(line, { origin.x + gResultLayout.descPad, ly }, gResultLayout.descSmallScale, { gResultLayout.descTextR, gResultLayout.descTextG, gResultLayout.descTextB, a }, gResultLayout.textOutline, textShadow);
		ly += gResultLayout.descLineHeight;
	}
}

void ResultScene::DrawSellWindow(const PanelLayout& layout, float uiAlpha) {
	// 売る数の小窓（説明の欄に重ねる）：素材の名前 → 左に ▲ 数 ▼・右に合計 → [売る] [やめる]
	TextRenderer* tr = TextRenderer::GetInstance();
	const RewardSlot* slot = SelectableAt(selected_);
	if (!slot || !slot->item) {
		return;
	}
	const LootItemDef& item = *slot->item;
	const Vector2 origin{ layout.innerX, layout.descY };
	const float width = layout.innerW;
	const float a = uiAlpha;
	const Vector4 shadow{ 0.0f, 0.0f, 0.0f, a };

	tr->DrawRect(origin, { width, layout.descH }, { gResultLayout.sellBgR, gResultLayout.sellBgG, gResultLayout.sellBgB, gResultLayout.sellBgAlpha * a });
	DrawFrame(origin, { width, layout.descH }, gResultLayout.sellFrameThickness, WithAlpha(gResultLayout.gold, gResultLayout.sellFrameAlpha * a));

	DrawItemIcon(item, { origin.x + gResultLayout.descPad, origin.y + gResultLayout.sellIconY }, gResultLayout.smallIconSize, a);
	const std::string title = item.displayName + " を売る";
	tr->DrawText(title, { origin.x + gResultLayout.sellTitleX, origin.y + gResultLayout.sellTitleY }, gResultLayout.sellTitleScale, { 1.0f, 1.0f, 1.0f, a }, gResultLayout.textOutline, shadow);

	// 左：▲ 数 / 持っている数 ▼（↑↓・クリックで増減）
	const Rect up = SellArrowRect(layout, +1);
	const Rect down = SellArrowRect(layout, -1);
	const bool canUp = sellAmount_ < slot->count;
	const bool canDown = sellAmount_ > 1;
	auto arrow = [&](const Rect& r, const char* glyph, bool enabled) {
		const float gw = tr->MeasureWidth(glyph, gResultLayout.sellArrowScale);
		tr->DrawText(glyph, { r.pos.x + (r.size.x - gw) * 0.5f, r.pos.y + gResultLayout.sellArrowGlyphY }, gResultLayout.sellArrowScale,
			WithAlpha(gResultLayout.gold, (enabled ? 1.0f : gResultLayout.sellArrowDisabledAlpha) * a), gResultLayout.textOutline, shadow);
	};
	arrow(up, "▲", canUp);
	arrow(down, "▼", canDown);
	char amountBuf[32];
	std::snprintf(amountBuf, sizeof(amountBuf), "%d / %d", sellAmount_, slot->count);
	const float amountCenterX = up.pos.x + up.size.x * 0.5f;
	const float aw = tr->MeasureWidth(amountBuf, gResultLayout.sellAmountScale);
	tr->DrawText(amountBuf, { amountCenterX - aw * 0.5f, layout.descY + gResultLayout.sellAmountY }, gResultLayout.sellAmountScale, { 1.0f, 1.0f, 1.0f, a }, gResultLayout.textOutline, shadow);

	// 右：合計
	const LootItemDef& ether = LootCatalog::GetInstance()->GetEther();
	const float totalCenterX = origin.x + width * 0.5f + gResultLayout.sellTotalOffsetX;
	const char* totalLabel = "合計";
	const float lw = tr->MeasureWidth(totalLabel, gResultLayout.sellTotalLabelScale);
	tr->DrawText(totalLabel, { totalCenterX - lw * 0.5f, layout.descY + gResultLayout.sellTotalLabelY }, gResultLayout.sellTotalLabelScale, { gResultLayout.labelTextR, gResultLayout.labelTextG, gResultLayout.labelTextB, a }, gResultLayout.textOutline, shadow);
	const std::string total = "エーテル +" + WithCommas(item.sellPrice * sellAmount_);
	const float tw = tr->MeasureWidth(total, gResultLayout.sellTotalScale);
	tr->DrawText(total, { totalCenterX - tw * 0.5f, layout.descY + gResultLayout.sellTotalY }, gResultLayout.sellTotalScale, WithAlpha(ether.color, a), gResultLayout.textOutline, shadow);

	// [売る] [やめる]：←→・マウスで選んだほうに明滅する枠
	auto button = [&](const Rect& r, const char* label, bool focused) {
		tr->DrawRect(r.pos, r.size, focused ? WithAlpha(gResultLayout.gold, gResultLayout.focusedFillAlpha * a) : Vector4{ 1.0f, 1.0f, 1.0f, gResultLayout.buttonFillAlpha * a });
		if (focused) {
			const float pulse = gResultLayout.pulseMinAlpha + gResultLayout.pulseAlphaRange * std::sin(time_ * gResultLayout.pulseSpeed);
			DrawFrame({ r.pos.x - gResultLayout.selectFrameOffset, r.pos.y - gResultLayout.selectFrameOffset }, { r.size.x + gResultLayout.selectFrameGrow, r.size.y + gResultLayout.selectFrameGrow }, gResultLayout.selectFrameThickness, WithAlpha(gResultLayout.gold, pulse * a));
		} else {
			DrawFrame(r.pos, r.size, 1.0f, { 1.0f, 1.0f, 1.0f, gResultLayout.sellButtonFrameAlpha * a });
		}
		const float bw = tr->MeasureWidth(label, gResultLayout.sellButtonTextScale);
		tr->DrawText(label, { r.pos.x + (r.size.x - bw) * 0.5f, r.pos.y + gResultLayout.sellButtonTextY }, gResultLayout.sellButtonTextScale, { 1.0f, 1.0f, 1.0f, a }, gResultLayout.textOutline, shadow);
	};
	button(SellButtonRect(layout, true), "売る", !sellFocusCancel_);
	button(SellButtonRect(layout, false), "やめる", sellFocusCancel_);
}

void ResultScene::DrawStageSelectButton(const PanelLayout& layout, float uiAlpha) {
	TextRenderer* tr = TextRenderer::GetInstance();
	const Rect r = ButtonRect(layout);
	const bool selected = (selected_ == ButtonIndex()) && !sellOpen_;
	const float a = uiAlpha * (IsCounting() ? gResultLayout.countingButtonAlpha : 1.0f);
	tr->DrawRect(r.pos, r.size, selected ? WithAlpha(gResultLayout.gold, gResultLayout.focusedFillAlpha * a) : Vector4{ 1.0f, 1.0f, 1.0f, gResultLayout.buttonFillAlpha * a });
	if (selected) {
		const float pulse = gResultLayout.pulseMinAlpha + gResultLayout.pulseAlphaRange * std::sin(time_ * gResultLayout.pulseSpeed);
		DrawFrame({ r.pos.x - gResultLayout.selectFrameOffset, r.pos.y - gResultLayout.selectFrameOffset }, { r.size.x + gResultLayout.selectFrameGrow, r.size.y + gResultLayout.selectFrameGrow }, gResultLayout.selectFrameThickness, WithAlpha(gResultLayout.gold, pulse * a));
	} else {
		DrawFrame(r.pos, r.size, 1.0f, { 1.0f, 1.0f, 1.0f, gResultLayout.stageButtonFrameAlpha * a });
	}
	const char* label = "ステージ選択へ";
	const float lw = tr->MeasureWidth(label, gResultLayout.stageButtonTextScale);
	tr->DrawText(label, { r.pos.x + (r.size.x - lw) * 0.5f, r.pos.y + gResultLayout.stageButtonTextY }, gResultLayout.stageButtonTextScale, { 1.0f, 1.0f, 1.0f, a }, gResultLayout.textOutline,
		{ 0.0f, 0.0f, 0.0f, a });
}

// ----- 下：操作の案内 -----

namespace {
	// 操作の案内のキーの名前のあいだ・項目のあいだに挟む文
	constexpr const char* kHintKeySeparator = " / ";
	constexpr const char* kHintItemSeparator = "　　";
	// パッドの十字キーをまとめて呼ぶ名前（4 方向の表示名を並べると長すぎるため）
	constexpr const char* kPadDpadAll = "十字キー";
	constexpr const char* kPadDpadUpDown = "十字キー上下";
	constexpr const char* kPadDpadLeftRight = "十字キー左右";

	/// <summary>操作の案内の 1 項目（キーと、その後ろの文）</summary>
	struct HintItem {
		std::vector<Action> keys;              // 割り当てを引くアクション（複数なら " / " でつなぐ）
		const char* label = "";                // キーの後ろに続ける文（「：売る」など）
		const char* padKeys = nullptr;         // パッドのときにキーの代わりに出す名前（nullptr なら割り当てを引く）
	};

	/// <summary>
	/// 操作の案内を、キーは割り当てを最後に使った機器で引いて横の中央にそろえて積む。
	/// パッドの A/B/X/Y はボタンの色、それ以外のキーと文は textColor
	/// </summary>
	/// <param name="actions">入力アクション（nullptr ならキーを出さない）</param>
	/// <param name="items">項目の並び</param>
	/// <param name="centerX">中央の x [px]</param>
	/// <param name="y">上端 [px]</param>
	/// <param name="scale">文字の大きさの倍率</param>
	/// <param name="textColor">文の色</param>
	/// <param name="outlineColor">縁取りの色</param>
	/// <param name="outline">縁取りの太さ [px]</param>
	void DrawPromptHint(const InputActionMap* actions, const std::vector<HintItem>& items, float centerX, float y, float scale,
		const Vector4& textColor, const Vector4& outlineColor, float outline) {
		struct Segment {
			std::string text;
			Vector4 color;
		};
		const bool gamepad = actions && actions->GetLastDevice() == InputDeviceKind::kGamepad;
		std::vector<Segment> segments;
		for (size_t i = 0; i < items.size(); ++i) {
			const HintItem& item = items[i];
			if (i > 0) {
				segments.push_back({ kHintItemSeparator, textColor });
			}
			if (gamepad && item.padKeys) {
				segments.push_back({ item.padKeys, textColor });
			} else if (actions) {
				for (size_t k = 0; k < item.keys.size(); ++k) {
					if (k > 0) {
						segments.push_back({ kHintKeySeparator, textColor });
					}
					const InputPromptLabel label = actions->GetActionPrompt(static_cast<int>(item.keys[k]));
					const Vector4 color = label.hasColor ? Vector4{ label.color.x, label.color.y, label.color.z, textColor.w } : textColor;
					segments.push_back({ label.text, color });
				}
			}
			segments.push_back({ item.label, textColor });
		}
		TextRenderer* tr = TextRenderer::GetInstance();
		float width = 0.0f;
		for (const Segment& segment : segments) {
			width += tr->MeasureWidth(segment.text, scale);
		}
		float x = centerX - width * 0.5f;
		for (const Segment& segment : segments) {
			tr->DrawText(segment.text, { x, y }, scale, segment.color, outline, outlineColor);
			x += tr->MeasureWidth(segment.text, scale);
		}
	}
}

void ResultScene::DrawHint(float screenW, float screenH, float uiAlpha) {
	TextRenderer* tr = TextRenderer::GetInstance();
	const float hs = gResultLayout.hintScale;
	// キーは割り当てを最後に使った機器で引く
	const InputActionMap* actions = GetInput() ? GetInput()->GetActionMap() : nullptr;

	if (backgroundOnly_) {
		// 背景を見ている間：戻り方だけ少しの間出して消す
		const float a = 1.0f - Easing::Clamp01((backgroundToggleTime_ - gResultLayout.bgHintShowSeconds) / gResultLayout.bgHintFadeSeconds);
		if (a <= 0.0f) {
			return;
		}
		DrawPromptHint(actions, std::vector<HintItem>{ HintItem{ { Action::kMenuCancel }, "：戻る" } }, screenW * 0.5f, screenH - gResultLayout.bgHintBottom, hs,
			{ 1.0f, 1.0f, 1.0f, gResultLayout.bgHintAlpha * a }, { 0.0f, 0.0f, 0.0f, a }, gResultLayout.textOutline);
		return;
	}

	const float appear = Easing::Clamp01((time_ - gResultLayout.panelAppear) / gResultLayout.hintAppearTime) * uiAlpha;
	if (appear <= 0.0f) {
		return;
	}
	const HintItem selectMaterial{ { Action::kMenuUp, Action::kMenuDown, Action::kMenuLeft, Action::kMenuRight }, "：素材を選ぶ", kPadDpadAll };
	std::vector<HintItem> hint;
	if (IsCounting()) {
		hint = { { { Action::kMenuConfirm }, "：スキップ" }, { { Action::kMenuCancel }, "：背景を見る" } };
	} else if (sellOpen_) {
		hint = {
			{ { Action::kMenuUp, Action::kMenuDown }, "：売る数", kPadDpadUpDown },
			{ { Action::kMenuLeft, Action::kMenuRight }, "：売る／やめる", kPadDpadLeftRight },
			{ { Action::kMenuConfirm }, "：選んだほう" },
			{ { Action::kMenuCancel }, "：やめる" },
		};
	} else if (selected_ == ButtonIndex()) {
		hint = { selectMaterial, { { Action::kMenuConfirm }, "：ステージ選択へ" }, { { Action::kMenuCancel }, "：背景を見る" } };
	} else {
		hint = { selectMaterial, { { Action::kMenuConfirm }, "：売る" }, { { Action::kMenuCancel }, "：背景を見る" },
			{ { Action::kPause }, "：ステージ選択へ" } };
	}
	tr->DrawRect({ 0.0f, screenH - gResultLayout.hintBarTop }, { screenW, gResultLayout.hintBarH }, { 0.0f, 0.0f, 0.0f, gResultLayout.hintBarAlpha * appear });
	DrawPromptHint(actions, hint, screenW * 0.5f, screenH - gResultLayout.hintTextBottom, hs, { 1.0f, 1.0f, 1.0f, gResultLayout.hintTextAlpha * appear },
		{ 0.0f, 0.0f, 0.0f, appear }, gResultLayout.textOutline);
}

void ResultScene::DrawFrame(Vector2 pos, Vector2 size, float thickness, const Vector4& color) {
	TextRenderer* tr = TextRenderer::GetInstance();
	tr->DrawRect(pos, { size.x, thickness }, color);
	tr->DrawRect({ pos.x, pos.y + size.y - thickness }, { size.x, thickness }, color);
	tr->DrawRect({ pos.x, pos.y }, { thickness, size.y }, color);
	tr->DrawRect({ pos.x + size.x - thickness, pos.y }, { thickness, size.y }, color);
}

Camera* ResultScene::GetCamera() {
	return camera_.get();
}
