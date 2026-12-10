#pragma once
#include <memory>
#include <string>
#include "Vector3.h"
#include "Vector4.h"

namespace ArcanaEngine {
class Camera;
class InputActionMap;
} // namespace ArcanaEngine

class StageStartSkip;

/// <summary>
/// ボス戦の始まりの登場ムービー（約 4 秒・スキップ可）。普段の流れ（着陸の後）とボス戦からのリトライの両方で、
/// Phase::kBoss に入った瞬間にホストが Begin する。時間はすべて実時間（UI 時間）で進める。
///   ① 上下の黒帯が入る・ボスの足元から見上げるカメラがゆっくり上がる
///   ② 咆哮（画面の揺れ＋白いフラッシュ。音はホストが ConsumeRoar を見て鳴らす）
///   ③ ボスの名前のカットインが右から滑り込む
///   ④ 自機の背後の操作カメラへなめらかに戻る・黒帯と名前が引く → 終わり（ホストは戦闘を始める）
/// スキップはスタート演出と同じ長押し（StageStartSkip・入力アクション SkipIntro）。
/// このクラスはシーンに触らない（BossClearSequence と同じく、知らせを Consume でホストへ渡す）。
/// </summary>
class BossIntroPart {
public:
	static constexpr const char* kPath = "Resources/Json/Tuning/BossIntro.json";

	/// <summary>調整値を読み、スキップの長押しを用意する</summary>
	BossIntroPart();
	~BossIntroPart();

	/// <summary>調整値を kPath（BossIntro.json）から読む（無ければ既定値のまま）</summary>
	void Load();
	/// <summary>調整値を kPath（BossIntro.json）へ書く</summary>
	void Save() const;

	/// <summary>登場ムービーを始める</summary>
	/// <param name="bossCenter">ボスの体の中心</param>
	/// <param name="playerPos">自機の足元（見上げるカメラはボスから自機の側に置く）</param>
	/// <param name="groundY">床の高さ [m]（カメラを潜らせない）</param>
	void Begin(const ArcanaEngine::Vector3& bossCenter, const ArcanaEngine::Vector3& playerPos, float groundY);
	/// <summary>止めて Idle に戻す（溜まった知らせも捨てる）</summary>
	void Reset();
	/// <summary>時間を進め、咆哮と終わりの知らせを立てる</summary>
	/// <param name="uiDt">実時間（UI 時間）の経過 [秒]</param>
	/// <param name="actions">入力アクション（SkipIntro の長押しを読み、スキップの案内のキーを引く。nullptr なら飛ばせない）</param>
	void Update(float uiDt, const ArcanaEngine::InputActionMap* actions);

	/// <summary>再生中か</summary>
	/// <returns>再生中なら true</returns>
	bool IsActive() const { return active_; }
	/// <summary>HUD（HP バー・レティクル・スコアなど）を描かないか</summary>
	/// <returns>再生中なら true</returns>
	bool IsHudHidden() const { return active_; }

	// ----- ホストへの知らせ（1 度だけ true）-----
	/// <summary>咆哮の始まりの知らせを受け取る（ホストが音を鳴らす）</summary>
	/// <returns>咆哮のフレームなら true（1 度だけ）</returns>
	bool ConsumeRoar();
	/// <summary>終わり（最後まで流れた・スキップした）の知らせを受け取る</summary>
	/// <returns>終わったフレームなら true（1 度だけ）</returns>
	bool ConsumeFinished();

	/// <summary>
	/// 見上げるカメラ（揺れも込み）で上書きする。ホストのカメラの上書きの最後に呼ぶ。
	/// 呼ぶ時点でカメラにはボス戦の操作カメラの姿勢が入っている前提で、④ ではそこへ向けて補間する
	/// </summary>
	/// <param name="camera">上書きするカメラ</param>
	void ApplyCamera(ArcanaEngine::Camera& camera) const;
	/// <summary>黒帯・白いフラッシュ・ボスの名前・スキップの表示を積む（TextRenderer。Flush は呼び出し側）</summary>
	/// <param name="screenW">画面の幅 [px]</param>
	/// <param name="screenH">画面の高さ [px]</param>
	void DrawOverlay(float screenW, float screenH) const;

	/// <summary>調整 UI（Debug のみ中身あり）</summary>
	/// <returns>「Replay」を押したら true（ホストが Begin し直す）</returns>
	bool OnImGui();

private:
	/// <summary>この時刻の見上げるカメラの目と見る点</summary>
	/// <param name="outEye">目の位置</param>
	/// <param name="outLook">見る点</param>
	void ComputeShot(ArcanaEngine::Vector3& outEye, ArcanaEngine::Vector3& outLook) const;
	/// <summary>④ の操作カメラへ戻す割合</summary>
	/// <returns>0（見上げるカメラのまま）〜1（操作カメラ）</returns>
	float ReturnBlend() const;
	/// <summary>今のカメラの揺れの大きさ（咆哮の直後）</summary>
	/// <returns>揺れの振幅 [m]</returns>
	float ShakeAmplitude() const;
	/// <summary>終わりにする（知らせを立てて Idle へ）</summary>
	void Finish();

	bool  active_ = false;
	float time_ = 0.0f;          // Begin からの実時間 [秒]
	bool  roarFired_ = false;
	bool  roarEvent_ = false;
	bool  finishedEvent_ = false;

	ArcanaEngine::Vector3 bossCenter_{};
	float   groundY_ = 0.0f;
	ArcanaEngine::Vector3 shotDir_{ 0.0f, 0.0f, -1.0f }; // ボスから見上げるカメラへの水平の向き

	std::unique_ptr<StageStartSkip> skip_;  // スタート演出と同じ長押しのスキップ（見た目・調整値も共通）

	// ----- 調整値（BossIntro.json）-----
	float duration_    = 4.0f;   // 全体 [秒]
	float returnStart_ = 3.0f;   // 操作カメラへ戻り始める時刻 [秒]
	// 見上げるカメラ
	float shotDistanceStart_ = 6.0f;   // ボスの中心からの水平の距離（始め）[m]
	float shotDistanceEnd_   = 9.0f;   // 同（戻り始める時）[m]
	float shotHeightStart_   = 0.4f;   // 床からの目の高さ（始め）[m]
	float shotHeightEnd_     = 1.8f;   // 同（戻り始める時）[m]
	float shotYawStart_      = 0.35f;  // 自機の側から横へ回り込む角度（始め）[rad]
	float shotYawEnd_        = 0.15f;  // 同（戻り始める時）[rad]
	float lookUp_            = 1.2f;   // 見る点をボスの中心から上げる [m]
	float minEyeAboveGround_ = 0.2f;   // 床から目までの最低の高さ [m]
	// 咆哮
	float roarTime_        = 1.2f;   // 咆哮の時刻 [秒]
	float roarShake_       = 0.25f;  // 揺れの振幅 [m]
	float roarShakeTime_   = 0.9f;   // 揺れが消えるまで [秒]
	float flashAlpha_      = 0.6f;   // 白いフラッシュの濃さ
	float flashTime_       = 0.25f;  // 白いフラッシュが消えるまで [秒]
	// 黒帯
	float barRatio_  = 0.12f;  // 帯の高さ（画面の高さに対する割合）
	float barInTime_ = 0.35f;  // 入り切るまで [秒]
	// ボスの名前のカットイン
	std::string bossEpithet_ = "GUARDIAN OF THE SEA"; // 肩書き（上の小さい文字）
	std::string bossName_    = "COLOSSUS";            // 名前（下の大きい文字）
	float nameTime_       = 1.5f;    // 滑り込み始める時刻 [秒]
	float nameSlideTime_  = 0.35f;   // 滑り込み切るまで [秒]
	float nameSlideDist_  = 600.0f;  // 右から滑り込む距離 [px]
	float nameAnchorX_    = 0.08f;   // 左端の位置（画面の幅に対する割合）
	float nameAnchorY_    = 0.64f;   // 名前の上端の位置（画面の高さに対する割合）
	float epithetScale_   = 0.8f;
	float nameScale_      = 2.6f;
	float nameOutline_    = 3.0f;
	float lineHeight_     = 4.0f;    // 名前の下の線の太さ [px]
	float lineGap_        = 8.0f;    // 名前と線の間 [px]
	float lineGrowTime_   = 0.5f;    // 線が伸び切るまで [秒]
	ArcanaEngine::Vector4 epithetColor_ = { 1.0f, 0.82f, 0.45f, 1.0f };
	ArcanaEngine::Vector4 nameColor_    = { 1.0f, 1.0f, 1.0f, 1.0f };
	ArcanaEngine::Vector4 outlineColor_ = { 0.0f, 0.0f, 0.0f, 1.0f };
	ArcanaEngine::Vector4 lineColor_    = { 0.85f, 0.15f, 0.12f, 1.0f };
};
