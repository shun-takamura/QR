#pragma once
#include "Pacing/PacingTrack.h"
#include "Pacing/PacingDirector.h"
#include "Pacing/TensionMeter.h"
#include "Pacing/TensionRecorder.h"
#include "Enemy/Commands/OffscreenApproachCommand.h"

#include <functional>
#include <string>
#include <vector>

struct WaveDef;

/// <summary>Tuning/Pacing.json のうち、緊張度（tension 欄。TensionMeter が持つ）以外の値</summary>
struct PacingTuning {
	float recordIntervalSec = 0.1f;          // 緊張度を記録する間隔 [秒]
	int   visibleRecordCount = 3;            // 最初に重ねて表示する記録の件数（新しい方から）
	DensitySettings density;                 // Wave の密度の曲線の作り方
	std::string freeEnemyPrefab = "drone";   // スプライン無しの敵のテストで出すプレハブ
	OffscreenApproachParams freeEnemy;       // スプライン無しの敵の動き
	DirectorSettings director;               // Director の段階の回し方と敵の表（S5・S7）

	/// <summary>キーと変数の一覧（JsonTuning の Reader / Writer を通す）</summary>
	/// <param name="v">Reader か Writer</param>
	template <class Visitor>
	void Visit(Visitor& v) {
		v("recordIntervalSec", recordIntervalSec);
		v("visibleRecordCount", visibleRecordCount);
		v.Section("density", [this](const auto& d) { density.Visit(d); });
		v.Section("freeEnemy", [this](const auto& e) {
			e("prefab", freeEnemyPrefab);
			freeEnemy.Visit(e);
		});
		v.Section("director", [this](const auto& d) { director.Visit(d); });
	}
};

/// <summary>PacingPart::Update に毎フレーム渡す値（StagePlayScene が集める）</summary>
struct PacingFrame {
	float dt = 0.0f;           // 経過時間 [秒]（レールと同じ時間）
	float stageSec = 0.0f;     // ステージの経過秒
	bool  active = false;      // 緊張度を測るか（レールの間で、死亡演出中でない）
	float purity = 1.0f;       // 純度（記録に残す）
	float peakScale = 1.0f;    // 純度による山の高さの倍率（34 番 GetPeakHeightScale。Director の目標に掛ける）
	int   directorAlive = 0;   // 生きている Director の敵（Wave に無い敵）の数
	TensionFrameInput tension; // 緊張度の入力
	// Director が敵を 1 体出す口（RailStagePart::SpawnFreeEnemy。出せたら true）
	std::function<bool(const std::string& prefab, const OffscreenApproachParams& params)> spawnFreeEnemy;
};

/// <summary>Pacing ウィンドウがシーンに頼むこと（Debug のみで使う）</summary>
struct PacingImGuiHost {
	float nowSec = 0.0f;                     // 今のステージの秒
	float totalSec = 180.0f;                 // ステージの長さ [秒]（横軸）
	const WaveDef* wave = nullptr;           // 今の Wave（密度の曲線に使う。読むだけ）
	float peakScale = 1.0f;                  // 純度による山の高さの倍率（34 番 GetPeakHeightScale）
	std::function<void(float)> seek;         // その秒へ Seek する
	std::function<void(const std::string& prefab, const OffscreenApproachParams& params)> spawnFreeEnemy; // スプライン無しの敵を出す
};

/// <summary>
/// 道中の緩急（33_PacingDirector.md）のまとめ役。緊張度の計算（TensionMeter）・記録（TensionRecorder）・
/// 山と解放の印（PacingTrack）・Debug の「Pacing」ウィンドウを持つ。StagePlayScene はこれ 1 つを持って配線するだけにする。
/// 段階 3 の Director（S5・S7。PacingDirector）も持ち、緊張度を進めた後に回す
/// </summary>
class PacingPart {
public:
	/// <summary>Tuning/Pacing.json・山と解放の印・区間の境界・記録を読む</summary>
	void Initialize();

	/// <summary>
	/// 1 フレーム進める。active になったら記録を始め、緊張度を進めて記録する。
	/// active でなくなった（レールの終わり・死亡演出）フレームに記録をファイルへ書き、その後は何もしない
	/// </summary>
	/// <param name="frame">このフレームの値</param>
	void Update(const PacingFrame& frame);

	/// <summary>敵を倒した（SweepDeadEntities の前に、倒れた敵ごとに呼ぶ）</summary>
	/// <param name="distanceToPlayer">自機から倒した敵までの距離 [m]</param>
	void OnEnemyKilled(float distanceToPlayer);

	/// <summary>ジャスト回避が成立した</summary>
	void OnJustDodge();

	/// <summary>Seek した（緊張度を消し、記録を飛んだ先で切る）</summary>
	/// <param name="stageSec">飛んだ先の秒</param>
	void OnSeek(float stageSec);

	/// <summary>プレイの区切り（シーンを抜ける時）。記録中ならファイルへ書く</summary>
	void FinishRun();

	/// <summary>Director の段階（Pacing ウィンドウ以外から見る時用）</summary>
	/// <returns>段階</returns>
	DirectorPhase GetDirectorPhase() const { return director_.GetPhase(); }

	/// <summary>今の緊張度</summary>
	/// <returns>0〜1</returns>
	float GetTension() const { return meter_.GetValue(); }

	/// <summary>Debug の「Pacing」ウィンドウの中身（ImGui::Begin/End なし。Game.cpp の CallbackWindow から。Debug 以外では何もしない）</summary>
	/// <param name="host">シーンに頼むこと</param>
	void OnImGui(const PacingImGuiHost& host);

private:
	/// <summary>Tuning/Pacing.json を読む</summary>
	void LoadTuning();
	/// <summary>Tuning/Pacing.json へ書く</summary>
	void SaveTuning() const;

#ifdef _DEBUG
	/// <summary>ウィンドウの上の段（今の秒・緊張度・記録・保存のボタン）</summary>
	void DrawStatusRow();
	/// <summary>記録の一覧（表示する件数・新しい方だけ表示・全部隠す・一覧）</summary>
	/// <returns>Pacing.json に保存する値を変えたら true</returns>
	bool DrawRecordSection();
	/// <summary>Wave の密度の作り方の調整（重さの表・ならす幅）</summary>
	/// <returns>値を変えたら true</returns>
	bool DrawDensitySettings();
	/// <summary>スプライン無しの敵のテスト（動きの値と、左右から出すボタン）</summary>
	/// <param name="host">シーンに頼むこと</param>
	/// <returns>値を変えたら true</returns>
	bool DrawFreeEnemySection(const PacingImGuiHost& host);
	/// <summary>山と解放の印の編集と保存</summary>
	void DrawMarkerSection();
	/// <summary>Director の状態（ON/OFF・段階・目標・出した数）と、段階の値・敵の表の編集</summary>
	/// <returns>値を変えたら true</returns>
	bool DrawDirectorSection();
	/// <summary>Director の敵の表の編集</summary>
	/// <returns>値を変えたら true</returns>
	bool DrawDirectorEnemyTable();
#endif

	TensionMeter meter_;
	PacingDirector director_;
	TensionRecorder recorder_;
	PacingTuning tuning_;
	PacingMarkers markers_;
	std::vector<PacingSectionMark> sections_;
	bool active_ = false;
	// 重みの組を変えた時に記録を区切るため、記録を始めた時の組を覚えておく
	TensionWeightSet recordingSet_ = TensionWeightSet::kKillHeavy;
	float lastStageSec_ = 0.0f;

#ifdef _DEBUG
	// 何を描くか
	bool showDensity_ = true;
	bool showTarget_ = true;
	bool showRecords_ = true;
	bool showDirector_ = true;
	// 描く曲線（ウィンドウを描く度に作り直す）
	std::vector<float> densityCurve_;
	std::vector<float> targetCurve_;
#endif
};
