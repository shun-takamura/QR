#pragma once
#include <string>
#include <vector>

struct WaveDef;

/// <summary>解放の区間（景色を見せる所。33_PacingDirector.md §5）</summary>
struct PacingRelease {
	float sec      = 0.0f;  // 始まる秒
	float untilSec = 0.0f;  // 終わる秒
	std::string label;      // 名前（ウィンドウに出す）
	float enemyRate = 0.0f; // この区間で Director が出す敵の量（0＝出さない。0 より大きいと楽な群れだけをこの割合で出す）
};

/// <summary>
/// 解放以外で、Director が出す敵の量を変える区間（33_PacingDirector.md §7 の 2026-12-20 決定。例：雲の中の追撃）。
/// 目標の曲線は変えず、出す間隔と同時に出す数の上限だけを enemyRate 倍にする
/// </summary>
struct PacingZone {
	float sec       = 0.0f;  // 始まる秒
	float untilSec  = 0.0f;  // 終わる秒
	std::string label;       // 名前（ウィンドウに出す）
	float enemyRate = 1.0f;  // 敵の量の倍率（1＝そのまま・0＝出さない）
};

/// <summary>山の印（その秒で目標の緊張度が height に届く）</summary>
struct PacingPeak {
	float sec    = 0.0f;
	float height = 0.0f;   // 0〜1
};

/// <summary>
/// 作り手が置く大きな山と解放の印（Resources/Json/Pacing/stage1_pacing.json）。
/// 置き方は 29_ImprovementRoadmap.md §4.4。Wave（stage1.json）とは別のファイルにして、配置の作業とぶつからないようにする
/// </summary>
struct PacingMarkers {
	std::vector<PacingRelease> releases;
	std::vector<PacingZone> zones;
	std::vector<PacingPeak> peaks;
	PacingPeak hook{ 6.0f, 0.4f };   // 最初の 1 割の小さなつかみ
	bool  hasHook      = true;
	float baseLevel    = 0.2f;       // ステージの始めの目標の高さ
	float releaseLevel = 0.05f;      // 解放の区間の目標の高さ

	/// <summary>キーと変数の一覧（JsonTuning の Reader / Writer を通す）</summary>
	/// <param name="v">Reader か Writer</param>
	template <class Visitor>
	void Visit(Visitor& v) {
		v.List("releases", releases, [](auto& r, const auto& e) {
			e("sec", r.sec);
			e("untilSec", r.untilSec);
			e("label", r.label);
			e("enemyRate", r.enemyRate);
		});
		v.List("zones", zones, [](auto& z, const auto& e) {
			e("sec", z.sec);
			e("untilSec", z.untilSec);
			e("label", z.label);
			e("enemyRate", z.enemyRate);
		});
		v.List("peaks", peaks, [](auto& p, const auto& e) {
			e("sec", p.sec);
			e("height", p.height);
		});
		v.Section("hook", [this](const auto& e) {
			e("sec", hook.sec);
			e("height", hook.height);
		});
		v("hasHook", hasHook);
		v("baseLevel", baseLevel);
		v("releaseLevel", releaseLevel);
	}
};

/// <summary>敵の種類ごとの密度の重さ（Wave の enemyType → 重さ）</summary>
struct DensityWeight {
	std::string enemyType;
	float weight = 1.0f;
};

/// <summary>Wave から密度の曲線を作る時の値（Tuning/Pacing.json の density 欄）</summary>
struct DensitySettings {
	float smoothSec      = 4.0f;   // ならす幅 [秒]（前後この秒数の平均）
	float defaultLifeSec = 10.0f;  // 退避の秒が無いエントリが画面にいるとみなす長さ [秒]
	float defaultWeight  = 1.0f;   // 表に無い敵の重さ
	float fullScale      = 8.0f;   // この密度でグラフの一番上（1.0）にする
	std::vector<DensityWeight> weights;

	/// <summary>キーと変数の一覧（JsonTuning の Reader / Writer を通す）</summary>
	/// <param name="v">Reader か Writer</param>
	template <class Visitor>
	void Visit(Visitor& v) {
		v("smoothSec", smoothSec);
		v("defaultLifeSec", defaultLifeSec);
		v("defaultWeight", defaultWeight);
		v("fullScale", fullScale);
		v.List("weights", weights, [](auto& w, const auto& e) {
			e("enemyType", w.enemyType);
			e("weight", w.weight);
		});
	}
};

/// <summary>区間の境界（Tuning/StagePlay.json の sections から読むだけ）</summary>
struct PacingSectionMark {
	std::string name;
	float startSec = 0.0f;
};

/// <summary>
/// 道中の緩急の曲線を作る関数（33_PacingDirector.md §3・§5）。曲線はどれも 0 秒から stepSec 刻みの値の並び。
/// </summary>
namespace PacingTrack {
	/// <summary>山と解放の印を読む（無い・読めない時は false で out はそのまま）</summary>
	/// <param name="path">読むファイル</param>
	/// <param name="out">読み込み先</param>
	/// <returns>読めたら true</returns>
	bool LoadMarkers(const std::string& path, PacingMarkers& out);

	/// <summary>山と解放の印を書く</summary>
	/// <param name="path">書くファイル</param>
	/// <param name="markers">書く印</param>
	/// <returns>書けたら true</returns>
	bool SaveMarkers(const std::string& path, const PacingMarkers& markers);

	/// <summary>区間の境界を StagePlay.json の sections から読む（読むだけで書かない）</summary>
	/// <param name="path">StagePlay.json のパス</param>
	/// <returns>区間の名前と始まる秒（読めなければ空）</returns>
	std::vector<PacingSectionMark> LoadSections(const std::string& path);

	/// <summary>
	/// Wave の敵の密度の曲線を作る。エントリごとに「出現〜退避（無ければ defaultLifeSec）」の間、数 × 重さを足し、smoothSec でならす。
	/// 運び屋が後から出す子は数えない（運び屋の重さで見込む）
	/// </summary>
	/// <param name="wave">Wave</param>
	/// <param name="settings">重さ・ならす幅</param>
	/// <param name="totalSec">曲線の長さ [秒]</param>
	/// <param name="stepSec">刻み [秒]</param>
	/// <returns>密度（fullScale で割った値。1 を超えることもある）</returns>
	std::vector<float> BuildDensityCurve(const WaveDef& wave, const DensitySettings& settings, float totalSec, float stepSec);

	/// <summary>
	/// 山と解放の印から目標の緊張度の曲線を作る。印を秒の順に並べて線でつなぐ
	/// （始め＝baseLevel、つかみ・山＝その高さ、解放の区間＝releaseLevel で平ら。山の後は解放へ向けて下がり、解放の後は次の山へ向けて上がる）
	/// </summary>
	/// <param name="markers">山と解放の印</param>
	/// <param name="totalSec">曲線の長さ [秒]</param>
	/// <param name="stepSec">刻み [秒]</param>
	/// <param name="peakScale">山の高さに掛ける倍率（純度。34 番の GetPeakHeightScale）</param>
	/// <returns>目標の緊張度（0〜1）</returns>
	std::vector<float> BuildTargetCurve(const PacingMarkers& markers, float totalSec, float stepSec, float peakScale);

	/// <summary>目標の緊張度を 1 つの秒で引く（BuildTargetCurve と同じ線。Director が毎フレーム使う）</summary>
	/// <param name="markers">山と解放の印</param>
	/// <param name="sec">引く秒</param>
	/// <param name="peakScale">山の高さに掛ける倍率（純度。34 番の GetPeakHeightScale）</param>
	/// <returns>目標の緊張度（0〜1）</returns>
	float SampleTarget(const PacingMarkers& markers, float sec, float peakScale);

	/// <summary>その秒を含む解放の区間</summary>
	/// <param name="markers">山と解放の印</param>
	/// <param name="sec">秒</param>
	/// <returns>解放の区間（無ければ nullptr）</returns>
	const PacingRelease* FindRelease(const PacingMarkers& markers, float sec);

	/// <summary>その秒を含む敵の量の区間</summary>
	/// <param name="markers">山と解放の印</param>
	/// <param name="sec">秒</param>
	/// <returns>区間（無ければ nullptr）</returns>
	const PacingZone* FindZone(const PacingMarkers& markers, float sec);

	/// <summary>その秒より後で一番近い山（つかみを含む）の秒</summary>
	/// <param name="markers">山と解放の印</param>
	/// <param name="sec">秒</param>
	/// <returns>山の秒（無ければ負）</returns>
	float FindNextPeakSec(const PacingMarkers& markers, float sec);
}
