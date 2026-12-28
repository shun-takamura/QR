#pragma once
#include <string>
#include "Enemy/Boss/IBossState.h"
#include "UI/BossCounterRing.h"

/// <summary>
/// 相殺（30_BossInteraction.md §3.1.6）の受付と、成立した時の手応え。BossStagePart が持つ。
/// 攻撃の状態が毎フレーム書く合図（BossCounterCue＝危なくなるまでの時間）から受付中かを決める。
/// 攻撃の判定を消すのは状態（IBossState::OnCountered）、スタンを足すのは BossStagePart、ヒットストップはシーンが行う
/// </summary>
class BossCounter {
public:
	/// <summary>調整値を JSON から読む</summary>
	BossCounter();

	/// <summary>今の行動が出した合図を受け取る（毎フレーム。ボスがいなければ初期値を渡す）</summary>
	/// <param name="cue">合図</param>
	void SetCue(const BossCounterCue& cue) { cue_ = cue; }
	/// <summary>今の合図</summary>
	/// <returns>合図</returns>
	const BossCounterCue& GetCue() const { return cue_; }
	/// <summary>受付が始まるまでの時間</summary>
	/// <returns>時間 [秒]（0 以下なら受付中。GetCue().active の時だけ意味がある）</returns>
	float GetSecondsToOpen() const { return cue_.secondsToThreat - leadSeconds_; }
	/// <summary>受付中か</summary>
	/// <returns>受付中なら true</returns>
	bool IsOpen() const { return cue_.active && GetSecondsToOpen() <= 0.0f; }
	/// <summary>成立した：合図を消し（同じ攻撃で 2 回成立しない）、火花と音を出す</summary>
	/// <param name="pos">火花を出す所（ワールド）</param>
	void Succeed(const ArcanaEngine::Vector3& pos);

	/// <summary>成立した時のヒットストップ</summary>
	/// <returns>長さ [秒]（実時間）</returns>
	float GetHitStopSeconds() const { return hitStopSeconds_; }
	/// <summary>ボスののけぞりの傾き</summary>
	/// <returns>角度 [rad]（後ろへ倒れる向きが正）</returns>
	float GetFlinchLean() const { return flinchLean_; }
	/// <summary>ボスののけぞりで腕が跳ね上がる角度</summary>
	/// <returns>角度 [rad]</returns>
	float GetFlinchArmRaise() const { return flinchArmRaise_; }
	/// <summary>ボスののけぞりの長さ（見た目だけ。攻撃・硬直の長さは変えない）</summary>
	/// <returns>長さ [秒]</returns>
	float GetFlinchSeconds() const { return flinchSeconds_; }
	/// <summary>アシストの輪の見た目</summary>
	/// <returns>調整値</returns>
	const BossCounterRingParams& GetRingParams() const { return ring_; }

	/// <summary>受付の状態と調整値を ImGui に出す（Debug だけ）</summary>
	void OnImGui();

private:
	/// <summary>調整値のキーと変数の一覧（JsonTuning::Reader / Writer の両方に通す）</summary>
	/// <param name="self">対象（読む時は書き換え可、書く時は const）</param>
	/// <param name="visitor">Reader か Writer</param>
	template <class Self, class Visitor>
	static void VisitTuning(Self& self, const Visitor& visitor);
	/// <summary>調整値を BossCounter.json から読む（無いキーは今の値のまま）</summary>
	void LoadTuning();
	/// <summary>調整値を BossCounter.json へ書く</summary>
	void SaveTuning() const;

	BossCounterCue cue_;
	int successCount_ = 0; // 成立した回数（ImGui の確認用）

	// ----- 調整値（BossCounter.json）-----
	float leadSeconds_ = 0.15f;            // 予兆が終わる何秒前から受け付けるか [秒]
	float hitStopSeconds_ = 0.16f;         // 成立した時のヒットストップ [秒]
	std::string effect_ = "GuardSpark";    // 成立した所に出すエフェクト（空なら出さない）
	std::string sound_ = "se_player_shield_attack"; // 成立した時の音（空なら鳴らさない）
	float flinchLean_ = 0.22f;             // のけぞりの傾き [rad]
	float flinchArmRaise_ = 0.7f;          // のけぞりで腕が跳ね上がる角度 [rad]
	float flinchSeconds_ = 0.45f;          // のけぞりの長さ [秒]
	BossCounterRingParams ring_;           // アシストの輪
};
