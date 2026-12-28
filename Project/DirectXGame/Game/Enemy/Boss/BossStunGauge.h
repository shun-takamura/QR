#pragma once
#include <array>
#include <deque>
#include <vector>
#include "UI/BossStunBar.h"

/// <summary>スタンを溜める行動の種類（30_BossInteraction.md §3.1.5。やり取りの記録〈S19〉もこの種類で分ける）</summary>
enum class BossStunAction {
	kCounterStrong = 0, // 相殺（Y 系）
	kCounterCharge,     // 相殺（溜め攻撃）
	kWeakMelee,         // 弱点に近接
	kWeakShot,          // 弱点に射撃
	kJustDodge,         // ジャスト回避
	kJustGuard,         // ジャストガード
	kBomb,              // 打ち返した爆弾がボスに当たった（ワンパターン相殺の対象外）
	kCount,
};

/// <summary>JSON の量のキー（BossStunAction の並び順）</summary>
inline constexpr const char* kBossStunActionNames[] = { "counterStrong", "counterCharge", "weakMelee", "weakShot", "justDodge", "justGuard", "bomb" };

/// <summary>スタンを足した知らせ 1 つ（BossStunGauge::GetEvents。S19 のやり取りの記録が読む）</summary>
struct BossStunEvent {
	BossStunAction action = BossStunAction::kWeakShot; // 行動の種類
	float amount = 0.0f;       // 実際に足した量（倍率の後）
	float historyScale = 1.0f; // ワンパターン相殺の倍率
	bool  filled = false;      // この行動で満タンになったか
};

/// <summary>
/// ボスのスタンゲージ（30_BossInteraction.md §3.1.5・§3.1.7）。BossStagePart が持つ。
///   - 行動ごとの量を足し、しばらく溜めないと時間で減る。満タンになったらダウンまで満タンのまま保つ
///   - ワンパターン相殺：直近の行動を覚え、同じ種類が多いほど溜まりを減らす（ダメージには効かない）
///   - ダウンするたびに次に要る量が増える：要る量(n) = 基準 + (上限 − 基準) × (1 − e^(−n/τ))
/// ボスの状態には触らない（満タンを見てダウンさせるのは BossStagePart）
/// </summary>
class BossStunGauge {
public:
	/// <summary>調整値を JSON から読む</summary>
	BossStunGauge();

	/// <summary>溜まり・履歴・ダウンの回数を始めに戻す（ボス戦の始め・やり直し）</summary>
	void Reset();
	/// <summary>前のフレームの知らせを消し、時間で減らす</summary>
	/// <param name="dt">World の経過時間 [秒]</param>
	void Update(float dt);
	/// <summary>行動 1 回分を溜める。ダウン中・もう満タンの時は溜めない</summary>
	/// <param name="action">行動の種類</param>
	/// <param name="partScale">部位のスタンの倍率（弱点に当てた時だけ 1 以外）</param>
	/// <returns>実際に足した量</returns>
	float Add(BossStunAction action, float partScale = 1.0f);

	/// <summary>満タンか（ダウンに入るまで true のまま）</summary>
	/// <returns>満タンなら true</returns>
	bool IsFull() const { return full_; }
	/// <summary>ダウンに入った：回数を 1 つ進めて溜まりを空にし、終わるまで溜めない</summary>
	void BeginDown();
	/// <summary>ダウンが終わった：また溜まるようにする</summary>
	void EndDown() { inDown_ = false; }
	/// <summary>ダウン中か（溜めない間）</summary>
	/// <returns>ダウン中なら true</returns>
	bool IsInDown() const { return inDown_; }
	/// <summary>溜まった割合</summary>
	/// <returns>0〜1</returns>
	float GetRatio() const;
	/// <summary>ダウンに要る量</summary>
	/// <param name="downCount">これまでのダウンの回数</param>
	/// <returns>要る量</returns>
	float RequiredAmount(int downCount) const;
	/// <summary>最後の Update の後に足した知らせ（次の Update まで残る）</summary>
	/// <returns>足した順の一覧</returns>
	const std::vector<BossStunEvent>& GetEvents() const { return events_; }

	/// <summary>足元は隙でない時に当てても溜まるか（足元＝いつもあるスタン部位）</summary>
	/// <returns>溜まるなら true</returns>
	bool IsFeetAlwaysStun() const { return feetAlways_; }
	/// <summary>盾を構えてからこの時間以内に防いだらジャストガード</summary>
	/// <returns>時間 [秒]</returns>
	float GetJustGuardWindow() const { return justGuardWindow_; }
	/// <summary>バーの見た目の調整値</summary>
	/// <returns>調整値</returns>
	const BossStunBarParams& GetBarParams() const { return bar_; }

	/// <summary>今の溜まり・履歴・調整値と、要る量の曲線を ImGui に出す（Debug だけ）</summary>
	void OnImGui();

private:
	/// <summary>調整値のキーと変数の一覧（JsonTuning::Reader / Writer の両方に通す）</summary>
	/// <param name="self">対象（読む時は書き換え可、書く時は const）</param>
	/// <param name="visitor">Reader か Writer</param>
	template <class Self, class Visitor>
	static void VisitTuning(Self& self, const Visitor& visitor);
	/// <summary>調整値を BossStun.json から読む（無いキーは今の値のまま）</summary>
	void LoadTuning();
	/// <summary>調整値を BossStun.json へ書く</summary>
	void SaveTuning() const;
	/// <summary>直近の行動に同じ種類が入っている数から、溜まりの倍率を求める</summary>
	/// <param name="action">行動の種類</param>
	/// <returns>倍率（爆弾は常に 1）</returns>
	float HistoryScale(BossStunAction action) const;
	/// <summary>要る量の曲線（横＝ダウンの回数、縦＝要る量）を描く（Debug だけ）</summary>
	void DrawRequiredCurve() const;

	float value_ = 0.0f;        // 今の溜まり
	float sinceGain_ = 0.0f;    // 最後に溜めてからの時間 [秒]
	int   downCount_ = 0;       // これまでのダウンの回数
	bool  full_ = false;        // 満タンになってダウンを待っている
	bool  inDown_ = false;      // ダウン中（溜めない）
	std::deque<BossStunAction> history_; // 直近の行動（新しい物が後ろ）
	std::vector<BossStunEvent> events_;  // 最後の Update の後に足した知らせ

	// 確認用：溜まる量に掛ける倍率（ImGui だけで変える。JSON には書かない）
	float debugGainScale_ = 1.0f;

	// ----- 調整値（BossStun.json）-----
	// 行動ごとの量（BossStunAction の並び順。満タンは requiredBase_）
	std::array<float, static_cast<size_t>(BossStunAction::kCount)> amounts_{ 30.0f, 30.0f, 3.0f, 1.0f, 8.0f, 5.0f, 30.0f };
	bool  feetAlways_ = true;         // 足元は隙でない時も溜まる
	float justGuardWindow_ = 0.15f;   // ジャストガードの受付 [秒]
	float decayDelay_ = 3.0f;         // 最後に溜めてから減り始めるまで [秒]
	float decayPerSecond_ = 2.0f;     // 減る速さ [量/秒]
	int   historyCount_ = 5;          // 覚える行動の数
	float historyReduction_ = 0.15f;  // 同じ種類 1 つにつき減らす割合
	float historyMinScale_ = 0.4f;    // 倍率の下限
	float requiredBase_ = 100.0f;     // 1 回目のダウンに要る量
	float requiredMax_ = 200.0f;      // 要る量の上限
	float requiredTau_ = 2.0f;        // 上限へ近づく速さ（大きいほどゆっくり）[回]
	BossStunBarParams bar_;           // バーの見た目
};
