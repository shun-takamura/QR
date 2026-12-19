#pragma once
#include <array>
#include <cstddef>
#include <iterator>

namespace ArcanaEngine {
class JsonValue;
} // namespace ArcanaEngine

/// <summary>緊張度の入力の重みの組（33_PacingDirector.md §7。撃破重めと被弾重めを作って比べる）</summary>
enum class TensionWeightSet {
	kKillHeavy,    // 撃破重め：うまく倒しきると休憩が来る（無双のテンポ）
	kDamageHeavy,  // 被弾重め：やられると休ませる（L4D 型）
	kCount,
};

/// <summary>TensionWeightSet と同じ順の名前（JSON のキー・記録・ImGui のコンボに使う）</summary>
inline constexpr const char* kTensionWeightSetNames[] = { "killHeavy", "damageHeavy" };
static_assert(std::size(kTensionWeightSetNames) == static_cast<std::size_t>(TensionWeightSet::kCount),
	"kTensionWeightSetNames と TensionWeightSet の数をそろえる");

/// <summary>緊張度の入力 1 組の重み（どれも 0〜1 の緊張度に足す量）</summary>
struct TensionWeights {
	float damage           = 1.0f;   // 被弾：最大 HP に対する受けたダメージの割合 × これ
	float lowHpPerSec      = 0.1f;   // 瀕死（HP が lowHpRatio 以下）の間、毎秒これだけ上がる
	float kill             = 0.06f;  // 近くで 1 体倒した時（遠いほど killFarRate へ下がる）
	float justDodge        = 0.03f;  // ジャスト回避 1 回
	float enemyOnScreenPerSec  = 0.01f;  // 画面内の敵 1 体につき毎秒
	float bulletOnScreenPerSec = 0.005f; // 画面内の敵弾 1 発につき毎秒

	/// <summary>キーと変数の一覧（JsonTuning の Reader / Writer を通す）</summary>
	/// <param name="v">Reader か Writer</param>
	template <class Visitor>
	void Visit(Visitor& v) {
		v("damage", damage);
		v("lowHpPerSec", lowHpPerSec);
		v("kill", kill);
		v("justDodge", justDodge);
		v("enemyOnScreenPerSec", enemyOnScreenPerSec);
		v("bulletOnScreenPerSec", bulletOnScreenPerSec);
	}
};

/// <summary>重みの組によらない緊張度の値（下がり方・交戦の判定・距離）</summary>
struct TensionSettings {
	float decayPerSec       = 0.08f;  // 交戦していない時に毎秒下がる量
	float decayDelaySec     = 2.0f;   // 最後に上がってからこの秒数は下げない
	int   engageEnemyCount  = 2;      // 画面内の敵がこの数以上なら交戦中（下げない）
	int   engageBulletCount = 3;      // 画面内の敵弾がこの数以上なら交戦中（下げない）
	int   onScreenCap       = 10;     // 画面内の数はここで止める（大群で上がりすぎない）
	float lowHpRatio        = 0.3f;   // HP がこの割合以下で瀕死
	float killNearDistance  = 20.0f;  // ここより近い撃破は重みそのまま [m]
	float killFarDistance   = 80.0f;  // ここより遠い撃破は killFarRate 倍 [m]
	float killFarRate       = 0.3f;   // 遠い撃破の倍率

	/// <summary>キーと変数の一覧（JsonTuning の Reader / Writer を通す）</summary>
	/// <param name="v">Reader か Writer</param>
	template <class Visitor>
	void Visit(Visitor& v) {
		v("decayPerSec", decayPerSec);
		v("decayDelaySec", decayDelaySec);
		v("engageEnemyCount", engageEnemyCount);
		v("engageBulletCount", engageBulletCount);
		v("onScreenCap", onScreenCap);
		v("lowHpRatio", lowHpRatio);
		v("killNearDistance", killNearDistance);
		v("killFarDistance", killFarDistance);
		v("killFarRate", killFarRate);
	}
};

/// <summary>緊張度の毎フレームの入力（StagePlayScene が集めて渡す）</summary>
struct TensionFrameInput {
	int currentHP = 0;         // 自機の今の HP（前のフレームより減った量を被弾とみなす）
	int maxHP = 0;             // 自機の最大 HP（0 なら HP の入力を見ない）
	int enemiesOnScreen = 0;   // 画面内の生きている敵の数
	int bulletsOnScreen = 0;   // 画面内の敵弾の数
};

/// <summary>
/// 緊張度（0〜1）の計算（33_PacingDirector.md §4.1。L4D の AI Director の「Survivor Intensity」を元にした）。
/// 被弾・瀕死・近くで撃破・ジャスト回避・画面内の敵と敵弾で上がり、時間で 0 へ下がる。交戦中（画面内の敵・敵弾が多い間）は下げない。
/// 入力の重みは 2 組（撃破重め・被弾重め）を持ち、切り替えて比べる。値は Tuning/Pacing.json の tension 欄
/// </summary>
class TensionMeter {
public:
	/// <summary>緊張度と、被弾を見るための前の HP を消す（ステージの始め・Seek）</summary>
	void Reset();

	/// <summary>敵を倒した（近いほど大きく上がる。次の Update でまとめて足す）</summary>
	/// <param name="distance">自機から倒した敵までの距離 [m]</param>
	void OnKill(float distance);

	/// <summary>ジャスト回避が成立した（次の Update でまとめて足す）</summary>
	void OnJustDodge();

	/// <summary>1 フレーム進める（被弾・瀕死・画面内の数・溜めた撃破とジャスト回避を足し、交戦していなければ下げる）</summary>
	/// <param name="dt">経過時間 [秒]</param>
	/// <param name="input">このフレームの入力</param>
	void Update(float dt, const TensionFrameInput& input);

	/// <summary>今の緊張度</summary>
	/// <returns>0〜1</returns>
	float GetValue() const { return value_; }

	/// <summary>今交戦中（下げない状態）か</summary>
	/// <returns>交戦中なら true</returns>
	bool IsEngaged() const { return engaged_; }

	/// <summary>使っている重みの組</summary>
	/// <returns>重みの組</returns>
	TensionWeightSet GetActiveSet() const { return activeSet_; }

	/// <summary>使っている重みの組の名前</summary>
	/// <returns>名前（"killHeavy" など）</returns>
	const char* GetActiveSetName() const;

	/// <summary>使う重みの組を変える</summary>
	/// <param name="set">重みの組</param>
	void SetActiveSet(TensionWeightSet set) { activeSet_ = set; }

	/// <summary>Pacing.json の tension 欄を読む（重みの組 2 つ・共通の値・使う組）</summary>
	/// <param name="json">tension 欄</param>
	void LoadTuning(const ArcanaEngine::JsonValue& json);

	/// <summary>Pacing.json の tension 欄へ書く</summary>
	/// <param name="json">書き込み先</param>
	void SaveTuning(ArcanaEngine::JsonValue& json) const;

	/// <summary>重みの組の切り替えと、重み・共通の値の調整（Debug のみ）</summary>
	/// <returns>値を変えたら true（呼ぶ側が保存する）</returns>
	bool OnImGui();

private:
	/// <summary>キーと変数の一覧（Reader で読み、Writer で書く）</summary>
	/// <param name="self">対象（読む時は書き換え可、書く時は const）</param>
	/// <param name="v">Reader か Writer</param>
	template <class Self, class Visitor>
	static void VisitTuning(Self& self, const Visitor& v);

	/// <summary>使っている重みの組</summary>
	/// <returns>重み</returns>
	const TensionWeights& ActiveWeights() const { return weightSets_[static_cast<std::size_t>(activeSet_)]; }

	/// <summary>撃破の距離による倍率（近い 1 → 遠い killFarRate）</summary>
	/// <param name="distance">自機からの距離 [m]</param>
	/// <returns>倍率</returns>
	float KillDistanceRate(float distance) const;

	// 並びは TensionWeightSet の順（撃破重め・被弾重め）。値は Pacing.json と同じ
	std::array<TensionWeights, static_cast<std::size_t>(TensionWeightSet::kCount)> weightSets_{
		TensionWeights{ 1.0f, 0.1f, 0.06f, 0.03f, 0.01f, 0.005f },
		TensionWeights{ 3.0f, 0.3f, 0.015f, 0.05f, 0.02f, 0.01f },
	};
	TensionSettings settings_;
	TensionWeightSet activeSet_ = TensionWeightSet::kKillHeavy;

	float value_ = 0.0f;
	float pendingGain_ = 0.0f;      // 撃破・ジャスト回避で溜めた量（次の Update で足す）
	float sinceRiseSec_ = 0.0f;     // 最後に上がってからの秒数
	int   prevHP_ = -1;             // 前のフレームの HP（-1 は未設定）
	bool  engaged_ = false;
};
