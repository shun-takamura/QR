#pragma once
#include "Vector2.h"
#include "Vector3.h"
#include "Vector4.h"
#include "PhysicalBinding.h"
#include <array>
#include <memory>
#include <string>
#include <vector>

namespace ArcanaEngine {
class SpriteManager;
class SpriteInstance;
class Camera;
class InputActionMap;
class JsonValue;
} // namespace ArcanaEngine

/// <summary>
/// ジャスト回避の UI（24 番 §16.2。分身を出す案 A・カメラを回す案 B の両方で使う）。
/// 成立した瞬間の閃光と「JUST」の文字・電気の音、次に選べる 4 つの行動のひし形（上＝Y 強斬り／右＝B 斬り／
/// 下＝A 回避／左＝X 回復）、受付の残り時間の輪、ボタン表示（最後に触った機器のボタン名と色）を出す。
/// 案 A は各項目から対応する分身へ電気の線を引く。
/// 板・点・線はスプライト（DrawSprites）、文字と閃光は TextRenderer に積む（DrawTexts。Flush は呼び出し側）
/// </summary>
class JustDodgeMenuPart {
public:
	/// <summary>項目の数（0＝上, 1＝右, 2＝下, 3＝左）</summary>
	static constexpr int kItemCount = 4;

	JustDodgeMenuPart();
	~JustDodgeMenuPart();

	/// <summary>スプライトを用意する</summary>
	/// <param name="spriteManager">スプライトの管理</param>
	/// <param name="actionIds">項目ごとのアクション ID（上・右・下・左。ボタン表示を引くのに使う）</param>
	void Initialize(ArcanaEngine::SpriteManager* spriteManager, const std::array<int, kItemCount>& actionIds);

	/// <summary>ジャスト回避が成立した：閃光・JUST・電気の音を出し、ひし形を開く</summary>
	/// <param name="actions">入力（ボタン表示を引く。nullptr なら表示なし）</param>
	/// <param name="drawCloneLines">各項目から分身へ電気の線を引くか（案 A）</param>
	void Begin(const ArcanaEngine::InputActionMap* actions, bool drawCloneLines);
	/// <summary>ひし形を閉じる（選んだ項目は大きくなって光り、他は消える）</summary>
	/// <param name="chosenIndex">選んだ項目（0〜3。選ばずに時間切れなら -1）</param>
	void Close(int chosenIndex);
	/// <summary>すべて消して始めの状態に戻す（リトライ・Seek）</summary>
	void Reset();

	/// <summary>時間を進め、機器が変わったらボタン表示を作り直し、スプライトを置く</summary>
	/// <param name="dt">経過時間 [秒]（スローの影響を受けない UI の時間）</param>
	/// <param name="actions">入力（nullptr ならボタン表示を作り直さない）</param>
	/// <param name="remainRatio">受付の残りの割合（1→0）</param>
	void Update(float dt, const ArcanaEngine::InputActionMap* actions, float remainRatio);

	/// <summary>ひし形の中心を決める（画面の座標 [px]）。Update の前に呼ぶ</summary>
	/// <param name="centerPx">中心</param>
	void SetCenter(ArcanaEngine::Vector2 centerPx) { centerPx_ = centerPx; }
	/// <summary>案 B のひし形の中心（画面の中央＋オフセット）</summary>
	/// <returns>中心 [px]</returns>
	ArcanaEngine::Vector2 GetScreenCenter() const;
	/// <summary>電気の線の行き先（分身の画面上の位置）を決める。Update の前に呼ぶ</summary>
	/// <param name="index">項目（0〜3）</param>
	/// <param name="targetPx">行き先 [px]（nullptr なら線を引かない）</param>
	void SetCloneTarget(int index, const ArcanaEngine::Vector2* targetPx);

	/// <summary>板・輪・電気の線を描く（SpriteManager の DrawSetting の後）</summary>
	void DrawSprites();
	/// <summary>閃光・JUST・ボタン名・項目名を TextRenderer に積む（Flush は呼び出し側）</summary>
	void DrawTexts();

	/// <summary>何か見えているか（閃光・JUST・ひし形のどれか）</summary>
	/// <returns>見えていれば true</returns>
	bool IsVisible() const;

	/// <summary>StagePlay.json の justDodge.menu を読む</summary>
	/// <param name="json">menu のオブジェクト</param>
	void LoadFromJson(const ArcanaEngine::JsonValue& json);
	/// <summary>StagePlay.json の justDodge.menu に書く物を作る</summary>
	/// <returns>menu のオブジェクト</returns>
	ArcanaEngine::JsonValue ToJson() const;
	/// <summary>調整値のキーと変数の一覧（JsonTuning::Reader で読み、Writer で書く）</summary>
	/// <param name="self">対象（読む時は書き換え可、書く時は const）</param>
	/// <param name="v">Reader か Writer</param>
	template <class Self, class Visitor>
	static void VisitTuning(Self& self, const Visitor& v);
	/// <summary>調整 UI（Debug のみ中身あり）</summary>
	/// <returns>値を変えたら true（保存のきっかけ）</returns>
	bool OnImGui();

	/// <summary>ワールドの位置を UI の画面座標へ写す</summary>
	/// <param name="world">写す位置</param>
	/// <param name="camera">カメラ</param>
	/// <param name="outPx">画面座標の書き込み先 [px]</param>
	/// <returns>カメラの前にあれば true</returns>
	static bool ProjectToScreen(const ArcanaEngine::Vector3& world, const ArcanaEngine::Camera* camera, ArcanaEngine::Vector2& outPx);

private:
	static constexpr int kRingDotCount = 48;   // 残り時間の輪の点の数
	static constexpr int kLineSegments = 6;    // 電気の線 1 本の折れ線の数
	static constexpr int kLineSpriteCount = kItemCount * kLineSegments;

	/// <summary>4 つのボタン表示を今の機器で引き直す</summary>
	/// <param name="actions">入力</param>
	void RefreshPrompts(const ArcanaEngine::InputActionMap* actions);
	/// <summary>電気の線のぎざぎざを引き直す</summary>
	void RerollLineJitter();
	/// <summary>項目 i の中心（開く動き・閉じる動き込み）</summary>
	/// <param name="i">項目</param>
	/// <returns>画面座標 [px]</returns>
	ArcanaEngine::Vector2 ItemPosition(int i) const;
	/// <summary>項目 i の大きさの倍率と不透明度（開く・閉じる・選んだ項目の光り）</summary>
	/// <param name="i">項目</param>
	/// <param name="outScale">大きさの倍率</param>
	/// <param name="outAlpha">不透明度</param>
	void ItemAppearance(int i, float& outScale, float& outAlpha) const;
	/// <summary>ひし形全体の開き具合（0〜1。閉じ終わったら 0）</summary>
	/// <returns>開き具合</returns>
	float MenuOpenAmount() const;
	/// <summary>ひし形全体の不透明度（閉じる途中は下がる）</summary>
	/// <returns>不透明度</returns>
	float MenuAlpha() const;

	// スプライト
	std::array<std::unique_ptr<ArcanaEngine::SpriteInstance>, kItemCount> itemFrame_;   // 項目の枠（45 度回した四角）
	std::array<std::unique_ptr<ArcanaEngine::SpriteInstance>, kItemCount> itemFill_;    // 項目の地（枠の内側の暗い四角）
	std::array<std::unique_ptr<ArcanaEngine::SpriteInstance>, kItemCount> buttonRound_; // パッドのボタン（色付きの丸）
	std::array<std::unique_ptr<ArcanaEngine::SpriteInstance>, kItemCount> buttonPlate_; // キーボードのキー（四角い板）
	std::array<std::unique_ptr<ArcanaEngine::SpriteInstance>, kRingDotCount> ringDots_; // 残り時間の輪
	std::array<std::unique_ptr<ArcanaEngine::SpriteInstance>, kLineSpriteCount> lineCore_; // 電気の線（芯）
	std::array<std::unique_ptr<ArcanaEngine::SpriteInstance>, kLineSpriteCount> lineGlow_; // 電気の線（にじみ）

	std::array<int, kItemCount> actionIds_{};
	std::array<ArcanaEngine::InputPromptLabel, kItemCount> prompts_{};

	// 状態
	bool    initialized_     = false;
	float   elapsed_         = -1.0f; // 成立してからの時間 [秒]（<0 は出していない）
	float   closeTime_       = -1.0f; // 閉じ始めてからの時間 [秒]（<0 は閉じていない）
	int     chosen_          = -1;    // 選んだ項目（-1＝選ばずに閉じた）
	float   remainRatio_     = 1.0f;
	bool    drawCloneLines_  = false;
	ArcanaEngine::Vector2 centerPx_        = { 0.0f, 0.0f };
	std::array<bool, kItemCount>    cloneTargetValid_{};
	std::array<ArcanaEngine::Vector2, kItemCount> cloneTargetPx_{};
	std::array<std::array<float, kLineSegments + 1>, kItemCount> lineJitter_{}; // 折れ点の横ずれ（-1〜1）
	float   lineJitterTimer_ = 0.0f;

	// ----- 調整値（StagePlay.json の justDodge.menu）-----
	// 成功の瞬間
	float   flashSeconds_     = 0.15f;  // 閃光が消えるまで [秒]
	ArcanaEngine::Vector4 flashColor_       = { 0.85f, 0.95f, 1.0f, 0.6f }; // 閃光（青白い白）
	float   justSeconds_      = 0.6f;   // JUST を出しておく時間 [秒]
	float   justPopSeconds_   = 0.12f;  // JUST が大きい所から縮み切るまで [秒]
	float   justFadeSeconds_  = 0.2f;   // JUST の消える時間（出しておく時間の最後）[秒]
	float   justStartScale_   = 1.8f;   // JUST の始めの大きさ（倍）
	float   justTextScale_    = 3.0f;   // JUST の文字の大きさ（フォントの倍率）
	ArcanaEngine::Vector2 justOffset_       = { 0.0f, -170.0f }; // ひし形の中心から JUST の中心へ [px]
	ArcanaEngine::Vector4 justColor_        = { 1.0f, 0.82f, 0.35f, 1.0f }; // JUST（自機の金）
	ArcanaEngine::Vector4 justOutlineColor_ = { 0.15f, 0.4f, 1.0f, 1.0f };  // JUST の縁（自機の青）
	float   justOutline_      = 3.0f;   // JUST の縁の太さ
	std::string seElectric_   = "se_player_thunder_charge"; // 電気の音（空なら鳴らさない）
	// ひし形
	float   menuDelay_        = 0.08f;  // 成立からひし形が開き始めるまで [秒]（閃光を先に見せる）
	float   menuOpenSeconds_  = 0.12f;  // ひし形が開き切るまで [秒]
	float   itemRadius_       = 78.0f;  // 中心から項目の中心まで [px]
	float   itemSize_         = 60.0f;  // 項目の枠の一辺 [px]（45 度回して置く）
	float   itemBorder_       = 4.0f;   // 枠の太さ [px]
	ArcanaEngine::Vector4 itemFrameColor_   = { 1.0f, 0.82f, 0.35f, 0.95f }; // 枠（金）
	ArcanaEngine::Vector4 itemFillColor_    = { 0.04f, 0.08f, 0.2f, 0.8f };  // 地（濃い青）
	float   buttonSize_       = 34.0f;  // パッドのボタンの丸の直径 [px]
	float   buttonTextScale_  = 0.75f;  // ボタン名の文字の大きさ
	float   plateHeight_      = 26.0f;  // キーボードの板の高さ [px]
	float   platePadding_     = 8.0f;   // キーボードの板の左右の余白 [px]
	ArcanaEngine::Vector4 plateColor_       = { 0.9f, 0.93f, 1.0f, 0.95f };  // キーボードの板
	ArcanaEngine::Vector4 plateTextColor_   = { 0.05f, 0.08f, 0.2f, 1.0f };  // キーボードの板の文字
	ArcanaEngine::Vector4 roundTextColor_   = { 1.0f, 1.0f, 1.0f, 1.0f };    // パッドのボタンの文字
	float   labelTextScale_   = 0.8f;   // 項目名の文字の大きさ
	float   labelGap_         = 14.0f;  // 項目の枠の外から項目名まで [px]
	ArcanaEngine::Vector4 labelColor_       = { 1.0f, 1.0f, 1.0f, 1.0f };
	ArcanaEngine::Vector4 labelOutlineColor_= { 0.05f, 0.1f, 0.3f, 1.0f };
	float   labelOutline_     = 2.0f;
	std::array<std::string, kItemCount> labels_ = { "強斬り", "斬り", "回避", "回復" }; // 項目名（仮）
	ArcanaEngine::Vector2 screenCenterOffset_ = { 0.0f, 40.0f }; // 案 B：画面の中央からひし形の中心へ [px]
	// 閉じる
	float   closeSeconds_     = 0.2f;   // 閉じ切るまで [秒]
	float   chosenScaleAdd_   = 0.5f;   // 選んだ項目が大きくなる分（倍）
	// 残り時間の輪
	float   ringRadius_       = 150.0f; // 輪の半径 [px]
	float   ringDotSize_      = 7.0f;   // 点の直径 [px]
	ArcanaEngine::Vector4 ringOnColor_      = { 0.6f, 0.85f, 1.0f, 0.95f };  // 残っている点（青白い）
	ArcanaEngine::Vector4 ringOffColor_     = { 0.6f, 0.85f, 1.0f, 0.15f };  // 使い切った点
	// 電気の線（案 A）
	float   lineThickness_    = 2.5f;   // 芯の太さ [px]
	float   lineGlowThickness_= 9.0f;   // にじみの太さ [px]
	float   lineJitterPx_     = 10.0f;  // 折れ点の横ずれの最大 [px]
	float   lineJitterInterval_ = 0.05f; // ぎざぎざを引き直す間隔 [秒]
	ArcanaEngine::Vector4 lineCoreColor_    = { 0.85f, 0.95f, 1.0f, 1.0f };
	ArcanaEngine::Vector4 lineGlowColor_    = { 0.35f, 0.65f, 1.0f, 0.35f };
};
