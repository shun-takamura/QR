#pragma once
#include <memory>
#include <string>
#include "Vector3.h"
#include "Vector4.h"

namespace ArcanaEngine {
class SpriteInstance;
class SpriteManager;
struct InputPromptLabel;
class Camera;
} // namespace ArcanaEngine

/// <summary>
/// 致命の一撃（30_BossInteraction.md §3.1.7）の段取りとカメラ。時間はすべて実時間（UI 時間）で進める。
///   ① 詰める：自機がボスの前へ滑り込み、カメラが横から寄る（世界は止まっている）
///   ② 斬る：hitTime に大ダメージ → holdSeconds だけ見せる
///   ③ 戻す：カメラを操作カメラへ、世界の時間を 1.0 へ戻す。ボスは起き上がる
/// ダメージ・アニメ・世界の時間・ボスの起き上がりは、ホスト（StagePlayScene）が Consume の結果を見て行う
/// </summary>
class BossFinisher {
public:
	/// <summary>調整値を JSON から読む</summary>
	BossFinisher();
	~BossFinisher();

	/// <summary>案内のアイコンのスプライトを用意する</summary>
	/// <param name="spriteManager">スプライトの管理</param>
	void Initialize(ArcanaEngine::SpriteManager* spriteManager);

	/// <summary>始められる距離か（水平）</summary>
	/// <param name="playerPos">自機の位置</param>
	/// <param name="bossPos">ボスの体の中心</param>
	/// <returns>届くなら true</returns>
	bool IsInReach(const ArcanaEngine::Vector3& playerPos, const ArcanaEngine::Vector3& bossPos) const;
	/// <summary>①から始める</summary>
	/// <param name="playerPos">自機の位置（足元）</param>
	/// <param name="bossPos">ボスの体の中心</param>
	void Begin(const ArcanaEngine::Vector3& playerPos, const ArcanaEngine::Vector3& bossPos);
	/// <summary>段取りを止める（溜まった知らせも捨てる）</summary>
	void Reset();
	/// <summary>段取りを進める</summary>
	/// <param name="uiDt">実時間の経過 [秒]</param>
	void Update(float uiDt);

	/// <summary>段取りの最中か（この間は自機の入力を止め、無敵にし、HUD を描かない）</summary>
	/// <returns>最中なら true</returns>
	bool IsActive() const { return active_; }
	/// <summary>世界（TimeGroup::kWorld）の時間の倍率</summary>
	/// <returns>②まで 0、③で 1.0 へ戻していく値</returns>
	float GetWorldTimeScale() const;
	/// <summary>自機を置く所</summary>
	/// <returns>足元の位置（①の間に寄っていく）</returns>
	ArcanaEngine::Vector3 GetPlayerPos() const;
	/// <summary>自機の向き（ボスの方）</summary>
	/// <returns>yaw [rad]</returns>
	float GetPlayerYaw() const { return playerYaw_; }

	/// <summary>当たった知らせを受け取る（ダメージと手応えを出す）</summary>
	/// <returns>当たったフレームなら true（1 度だけ）</returns>
	bool ConsumeHit();
	/// <summary>③の始まりの知らせを受け取る（ボスを起き上がらせる）</summary>
	/// <returns>始まったなら true（1 度だけ）</returns>
	bool ConsumeRelease();
	/// <summary>終わりの知らせを受け取る（世界の時間を 1.0 に戻す）</summary>
	/// <returns>終わったなら true（1 度だけ）</returns>
	bool ConsumeFinished();

	/// <summary>当たった所のエフェクトと音を出す</summary>
	void PlayHitEffect() const;
	/// <summary>横から寄るカメラ（揺れも込み）を、今の操作カメラに重ねる。カメラの上書きの最後に呼ぶ</summary>
	/// <param name="camera">上書きするカメラ</param>
	void ApplyCamera(ArcanaEngine::Camera& camera) const;
	/// <summary>
	/// 「届く」の案内として、押すボタンのアイコンを描く（パッドは色付きの丸、キーボードは四角い板）。
	/// SpriteManager の DrawSetting の後に呼ぶ。ボタン名は TextRenderer に積むだけ（Flush は呼び出し側）
	/// </summary>
	/// <param name="label">押すボタンの名前と色（最後に触った機器の物）</param>
	/// <param name="screenW">画面の幅 [px]</param>
	/// <param name="screenH">画面の高さ [px]</param>
	void DrawPrompt(const ArcanaEngine::InputPromptLabel& label, float screenW, float screenH);

	/// <summary>ダメージの倍率（自機の攻撃力に掛ける）</summary>
	/// <returns>倍率</returns>
	float GetDamageScale() const { return damageScale_; }
	/// <summary>終わったらボスを起き上がらせるか（false なら残りの時間もダウンしたまま）</summary>
	/// <returns>起き上がらせるなら true</returns>
	bool EndsDown() const { return endDown_; }
	/// <summary>自機のクリップ</summary>
	/// <returns>.anim のパス</returns>
	const std::string& GetClip() const { return clip_; }
	/// <summary>自機のクリップの速さ</summary>
	/// <returns>再生速度</returns>
	float GetClipSpeed() const { return clipSpeed_; }
	/// <summary>自機のクリップへ移るフェード</summary>
	/// <returns>時間 [秒]</returns>
	float GetClipFade() const { return clipFade_; }

	/// <summary>段取り・カメラ・ダメージの調整値を ImGui に出す（Debug だけ）</summary>
	void OnImGui();

private:
	/// <summary>調整値のキーと変数の一覧（JsonTuning::Reader / Writer の両方に通す）</summary>
	/// <param name="self">対象（読む時は書き換え可、書く時は const）</param>
	/// <param name="visitor">Reader か Writer</param>
	template <class Self, class Visitor>
	static void VisitTuning(Self& self, const Visitor& visitor);
	/// <summary>調整値を BossFinisher.json から読む（無いキーは今の値のまま）</summary>
	void LoadTuning();
	/// <summary>調整値を BossFinisher.json へ書く</summary>
	void SaveTuning() const;
	/// <summary>③が始まる時刻</summary>
	/// <returns>Begin からの時間 [秒]</returns>
	float ReleaseTime() const { return hitTime_ + holdSeconds_; }
	/// <summary>③の進み具合</summary>
	/// <returns>0（まだ）〜 1（終わり）</returns>
	float ReturnRatio() const;

	bool  active_ = false;
	float time_ = 0.0f;           // Begin からの実時間 [秒]
	bool  hitEvent_ = false;
	bool  releaseEvent_ = false;
	bool  finishedEvent_ = false;
	ArcanaEngine::Vector3 startPos_{};  // 始めた時の自機の位置
	ArcanaEngine::Vector3 strikePos_{}; // 斬る時の自機の位置
	ArcanaEngine::Vector3 bossPos_{};   // ボスの体の中心
	float playerYaw_ = 0.0f;

	// 案内のアイコン（0＝縁、1＝ボタンの面）
	std::unique_ptr<ArcanaEngine::SpriteInstance> promptRound_[2]; // パッドの丸
	std::unique_ptr<ArcanaEngine::SpriteInstance> promptPlate_[2]; // キーボードの板

	// ----- 調整値（BossFinisher.json）-----
	float reach_ = 8.0f;             // 始められる水平の距離（ボスの中心から）[m]
	float damageScale_ = 10.7f;      // 自機の攻撃力に掛ける倍率
	bool  endDown_ = true;           // 終わったらボスを起き上がらせる
	float strikeDistance_ = 4.5f;    // 斬る時の自機とボスの中心の距離 [m]
	float approachSeconds_ = 0.25f;  // ①の長さ [秒]
	float hitTime_ = 0.6f;           // 当たる時刻（Begin から）[秒]
	float holdSeconds_ = 0.55f;      // 当たってから戻し始めるまで [秒]
	float returnSeconds_ = 0.4f;     // ③の長さ [秒]
	std::string clip_ = "Resources/Models/Player/PlayerModel/PlayerModel_MeleeY4.anim"; // 自機のクリップ（仮）
	float clipSpeed_ = 1.0f;         // クリップの速さ
	float clipFade_ = 0.08f;         // クリップへのフェード [秒]
	std::string hitEffect_ = "MeleeHit_Heavy"; // 当たった所のエフェクト（仮）
	std::string hitSound_ = "se_special";      // 当たった音（仮）
	float hitHeight_ = 1.5f;         // 当たった所の高さ（自機の足元から）[m]
	float cameraAngleDeg_ = 65.0f;   // カメラを回す角度（ボスから見た自機の向きから横へ）[度]
	float cameraDistance_ = 7.0f;    // 見る点からの水平の距離 [m]
	float cameraHeight_ = 1.6f;      // 目の高さ（自機の足元から）[m]
	float cameraLookHeight_ = 2.0f;  // 見る点の高さ（自機の足元から）[m]
	float shakeAmplitude_ = 0.25f;   // 当たった時の揺れ [m]
	float shakeSeconds_ = 0.35f;     // 揺れの長さ [秒]
	bool  promptVisible_ = true;     // 届く時の案内（ボタンのアイコン）を出すか
	float promptYRate_ = 0.7f;       // アイコンの中心の高さ（画面の高さに対する割合）
	float promptSizePx_ = 80.0f;     // アイコンの直径・板の高さ [px]
	float promptBorderPx_ = 6.0f;    // 縁の太さ [px]
	float promptTextScale_ = 1.6f;   // ボタン名の文字の倍率
	ArcanaEngine::Vector4 promptBorderColor_{ 0.03f, 0.04f, 0.08f, 0.95f };   // 縁の色
	ArcanaEngine::Vector4 promptPlateColor_{ 0.9f, 0.93f, 1.0f, 1.0f };       // キーボードの板の色
	ArcanaEngine::Vector4 promptTextColor_{ 1.0f, 1.0f, 1.0f, 1.0f };         // ボタン名の色
	ArcanaEngine::Vector4 promptTextOutlineColor_{ 0.03f, 0.04f, 0.08f, 1.0f }; // ボタン名の縁取りの色
};
