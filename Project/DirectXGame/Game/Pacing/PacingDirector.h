#pragma once
#include "Enemy/Commands/OffscreenApproachCommand.h"
#include "Vector3.h"

#include <functional>
#include <string>
#include <type_traits>
#include <vector>

struct PacingMarkers;

/// <summary>Director の段階（L4D の AI Director と同じ形。33_PacingDirector.md §6.1）</summary>
enum class DirectorPhase {
	kBuildUp,      // 目標まで敵を出して緊張度を上げる
	kSustainPeak,  // 目標に届いたら少しそのまま出し続ける
	kPeakFade,     // 出すのをやめ、緊張度が下がるのを待つ
	kRelax,        // 出さない（解放の区間は enemyRate の楽な群れだけ）
	kCount,
};

/// <summary>段階が変わった秒（Pacing ウィンドウのタイムラインに帯で描く）</summary>
struct DirectorPhaseMark {
	float sec = 0.0f;
	DirectorPhase phase = DirectorPhase::kBuildUp;
};

/// <summary>Director が出す敵の表の 1 行（33_PacingDirector.md §6.2・S7）</summary>
struct DirectorEnemyEntry {
	std::string name = "drone";             // 表の名前（ウィンドウに出す）
	std::string prefab = "drone";           // 敵のプレハブ名
	float weight = 1.0f;                    // 選ばれる割合（0 で出さない）
	bool  mirrorRandom = true;              // 左右どちらからも出す（x の符号をくじで決める）
	ArcanaEngine::Vector3 jitter{ 4.0f, 2.0f, 2.0f }; // 出す所・止まる所のばらつき（± この幅）[m]
	OffscreenApproachParams approach;       // 動き（位置はカメラのローカル）

	/// <summary>キーと変数の一覧（JsonTuning の Reader / Writer を通す。Writer では e が const の要素を受ける）</summary>
	/// <param name="entry">表の 1 行</param>
	/// <param name="e">Reader か Writer</param>
	template <class Entry, class Visitor>
	static void VisitEntry(Entry& entry, const Visitor& e) {
		e("name", entry.name);
		e("prefab", entry.prefab);
		e("weight", entry.weight);
		e("mirrorRandom", entry.mirrorRandom);
		e("jitter", entry.jitter);
		e.Section("approach", [&entry](const auto& a) {
			// OffscreenApproachParams::Visit は書き換え用の参照を取るので写しに通し、読む時だけ戻す
			OffscreenApproachParams copy = entry.approach;
			copy.Visit(a);
			if constexpr (std::decay_t<decltype(a)>::kIsReader) {
				entry.approach = copy;
			}
		});
	}
};

/// <summary>Director の段階の回し方と敵の表（Tuning/Pacing.json の director 欄）</summary>
struct DirectorSettings {
	bool  enabled = true;               // Director を動かすか（Pacing ウィンドウで ON/OFF）
	float spawnIntervalSec = 1.2f;      // Build Up の間、1 体出す間隔 [秒]
	float sustainIntervalRate = 1.5f;   // Sustain Peak の間の出す間隔の倍率（大きいほどゆっくり）
	int   maxAlive = 6;                 // Director の敵を同時に出しておく数の上限
	float reachMargin = 0.02f;          // 緊張度が「目標 − これ」を越えたら目標に届いたとみなす
	float sustainSec = 4.0f;            // Sustain Peak の長さ [秒]
	float fadeRatio = 0.5f;             // Peak Fade は緊張度が「目標 × これ」まで下がったら終わる
	float fadeMaxSec = 12.0f;           // Peak Fade の長さの上限 [秒]（Wave の敵で交戦が続いて下がらない時に止まらないように）
	float relaxSec = 5.0f;              // Relax の長さ [秒]
	float peakLeadSec = 8.0f;           // 次の山まであとこの秒数になったら Relax を切り上げて Build Up へ
	float minNearDepth = 14.0f;         // 止まる所の奥行きの下限 [m]（自機はカメラの z=12。敵をカメラと自機の間に置かない）
	std::vector<DirectorEnemyEntry> enemies; // 出す敵の表

	/// <summary>キーと変数の一覧（JsonTuning の Reader / Writer を通す）</summary>
	/// <param name="v">Reader か Writer</param>
	template <class Visitor>
	void Visit(Visitor& v) {
		v("enabled", enabled);
		v("spawnIntervalSec", spawnIntervalSec);
		v("sustainIntervalRate", sustainIntervalRate);
		v("maxAlive", maxAlive);
		v("reachMargin", reachMargin);
		v("sustainSec", sustainSec);
		v("fadeRatio", fadeRatio);
		v("fadeMaxSec", fadeMaxSec);
		v("relaxSec", relaxSec);
		v("peakLeadSec", peakLeadSec);
		v("minNearDepth", minNearDepth);
		v.List("enemies", enemies, [](auto& entry, const auto& e) { DirectorEnemyEntry::VisitEntry(entry, e); });
	}
};

/// <summary>Director の 1 フレームの入力（PacingPart が集める）</summary>
struct DirectorFrame {
	float dt = 0.0f;            // 経過時間 [秒]
	float stageSec = 0.0f;      // ステージの秒
	float tension = 0.0f;       // 今の緊張度（0〜1）
	float peakScale = 1.0f;     // 純度による山の高さの倍率（34 番 GetPeakHeightScale。山の位置は変えない）
	int   aliveCount = 0;       // 生きている Director の敵（Wave に無い敵）の数
	// 敵を 1 体出す（RailStagePart::SpawnFreeEnemy。出せたら true）
	std::function<bool(const std::string& prefab, const OffscreenApproachParams& params)> spawn;
};

/// <summary>
/// 道中の山と山の間の細かい波を作る Director（33_PacingDirector.md §6・S5/S7）。
/// 目標の曲線（山と解放の印 × 純度の山の高さ）と緊張度を比べて、Build Up → Sustain Peak → Peak Fade → Relax を回し、
/// 表の敵を画面の外から出す。解放の区間は必ず Relax で、区間ごとの敵の量は印の JSON（releases / zones の enemyRate）で決める。
/// 作り手が置いた敵（Wave）は数えない・変えない（34 番：Wave は配置した数のまま、Director の敵だけが山の高さで変わる）
/// </summary>
class PacingDirector {
public:
	/// <summary>段階・時計・出した記録を最初に戻す（プレイの始め）</summary>
	/// <param name="stageSec">始めた秒</param>
	void Reset(float stageSec);

	/// <summary>Seek した。段階を Build Up からやり直し、飛んだ先より後の記録を消す</summary>
	/// <param name="stageSec">飛んだ先の秒</param>
	void OnSeek(float stageSec);

	/// <summary>1 フレーム進める（段階を回し、必要なら敵を出す）</summary>
	/// <param name="frame">このフレームの入力</param>
	/// <param name="markers">山と解放の印</param>
	/// <param name="settings">段階の値と敵の表</param>
	void Update(const DirectorFrame& frame, const PacingMarkers& markers, const DirectorSettings& settings);

	/// <summary>今の段階</summary>
	/// <returns>段階</returns>
	DirectorPhase GetPhase() const { return phase_; }
	/// <summary>段階の名前（ウィンドウに出す）</summary>
	/// <param name="phase">段階</param>
	/// <returns>名前</returns>
	static const char* GetPhaseName(DirectorPhase phase);
	/// <summary>今の目標の緊張度（最後の Update の値）</summary>
	/// <returns>0〜1</returns>
	float GetTarget() const { return target_; }
	/// <summary>今の区間の敵の量の倍率（最後の Update の値）</summary>
	/// <returns>倍率</returns>
	float GetEnemyRate() const { return enemyRate_; }
	/// <summary>今いる区間の名前（解放・zone。無ければ空）</summary>
	/// <returns>名前</returns>
	const std::string& GetAreaLabel() const { return areaLabel_; }
	/// <summary>今の段階に入ってからの秒</summary>
	/// <returns>秒</returns>
	float GetPhaseElapsed() const { return phaseElapsed_; }
	/// <summary>このプレイで出した数</summary>
	/// <returns>数</returns>
	int GetSpawnedCount() const { return static_cast<int>(spawnSecs_.size()); }
	/// <summary>生きている Director の敵の数（最後の Update の値）</summary>
	/// <returns>数</returns>
	int GetAliveCount() const { return aliveCount_; }
	/// <summary>敵を出した秒の一覧（タイムラインの印）</summary>
	/// <returns>秒の一覧</returns>
	const std::vector<float>& GetSpawnSecs() const { return spawnSecs_; }
	/// <summary>段階が変わった秒の一覧（タイムラインの帯）</summary>
	/// <returns>秒と段階の一覧</returns>
	const std::vector<DirectorPhaseMark>& GetPhaseLog() const { return phaseLog_; }

private:
	/// <summary>段階を変える（同じ段階なら何もしない）</summary>
	/// <param name="next">次の段階</param>
	/// <param name="stageSec">今の秒（記録に残す）</param>
	void ChangePhase(DirectorPhase next, float stageSec);

	/// <summary>今の段階の移り先を決める（解放の区間は呼ばない）</summary>
	/// <param name="frame">このフレームの入力</param>
	/// <param name="markers">山と解放の印</param>
	/// <param name="settings">段階の値</param>
	void UpdatePhase(const DirectorFrame& frame, const PacingMarkers& markers, const DirectorSettings& settings);

	/// <summary>出す間隔を測り、時間が来て上限に余裕があれば 1 体出す</summary>
	/// <param name="frame">このフレームの入力</param>
	/// <param name="settings">段階の値と敵の表</param>
	/// <param name="intervalSec">出す間隔 [秒]</param>
	/// <param name="maxAlive">同時に出しておく数の上限</param>
	void TrySpawn(const DirectorFrame& frame, const DirectorSettings& settings, float intervalSec, int maxAlive);

	/// <summary>表から重みのくじで 1 行選ぶ</summary>
	/// <param name="settings">敵の表</param>
	/// <returns>選んだ行（出せる行が無ければ nullptr）</returns>
	static const DirectorEnemyEntry* PickEntry(const DirectorSettings& settings);

	/// <summary>表の 1 行から、この 1 体の動きの値を作る（左右・ばらつき・奥行きの下限）</summary>
	/// <param name="entry">表の 1 行</param>
	/// <param name="settings">奥行きの下限</param>
	/// <returns>動きの値</returns>
	static OffscreenApproachParams MakeSpawnParams(const DirectorEnemyEntry& entry, const DirectorSettings& settings);

	DirectorPhase phase_ = DirectorPhase::kBuildUp;
	float phaseElapsed_ = 0.0f;
	float spawnTimer_ = 0.0f;
	float target_ = 0.0f;
	bool  inRelease_ = false;
	float enemyRate_ = 1.0f;
	int   aliveCount_ = 0;
	std::string areaLabel_;
	std::vector<float> spawnSecs_;
	std::vector<DirectorPhaseMark> phaseLog_;
};
