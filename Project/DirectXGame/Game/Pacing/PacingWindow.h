#pragma once
#include <vector>

struct PacingMarkers;
struct PacingSectionMark;
struct TensionRecord;
struct DirectorPhaseMark;
enum class DirectorPhase;

/// <summary>Pacing ウィンドウのタイムラインに描く物（どれも読むだけ。null なら描かない）</summary>
struct PacingTimelineView {
	float totalSec = 180.0f;      // 横軸の長さ [秒]
	float stepSec = 0.1f;         // density / target の刻み [秒]
	float nowSec = 0.0f;          // 今の秒（縦線）
	const std::vector<float>* density = nullptr;          // Wave の密度（S1）
	const std::vector<float>* target = nullptr;           // 目標の緊張度（S2）
	const std::vector<PacingSectionMark>* sections = nullptr;  // 区間の境界
	const PacingMarkers* markers = nullptr;               // 山と解放の印
	const TensionRecord* live = nullptr;                  // 今のプレイの記録（S4）
	const std::vector<TensionRecord>* records = nullptr;  // 読んだ記録（visible の物だけ描く）
	const std::vector<float>* spawnSecs = nullptr;        // Director が敵を出した秒（S5・S7）
	const std::vector<DirectorPhaseMark>* phaseLog = nullptr; // Director の段階が変わった秒（下の帯）
};

#ifdef _DEBUG
/// <summary>
/// Debug の ImGui「Pacing」ウィンドウの中身（33_PacingDirector.md §3）。横軸がステージの秒の曲線と、印・記録の編集。
/// 曲線の描き方はエフェクトエディタの CurveEditorWidget（EffectUI::DrawCurveEditor）にそろえた（ImDrawList に直接描く）
/// </summary>
namespace PacingWindow {
	/// <summary>タイムラインを描く（区間・解放の区間・山の印・密度・目標・記録・今の秒）。クリックした所の秒を返す</summary>
	/// <param name="view">描く物</param>
	/// <returns>クリックした秒（クリックしていなければ負）</returns>
	float DrawTimeline(const PacingTimelineView& view);

	/// <summary>山と解放の印の一覧の編集（足す・消す・秒と高さ）</summary>
	/// <param name="markers">編集する印</param>
	/// <returns>値を変えたら true</returns>
	bool DrawMarkerEditor(PacingMarkers& markers);

	/// <summary>読んだ記録の一覧（表示の切り替え・使った重みの組・純度・日時）</summary>
	/// <param name="records">記録の一覧</param>
	void DrawRecordList(std::vector<TensionRecord>& records);

	/// <summary>Director の段階の色（タイムラインの帯と段階の文字で同じ色にする）</summary>
	/// <param name="phase">段階</param>
	/// <returns>色（ImU32）</returns>
	unsigned int PhaseColor(DirectorPhase phase);
}
#endif
