#include "PacingWindow.h"

#ifdef _DEBUG
#include "PacingTrack.h"
#include "TensionRecorder.h"
#include "PacingDirector.h"
#include "ImGuiInputString.h"
#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <string>

namespace {
	// タイムラインの枠の高さ [px]
	constexpr float kCanvasHeight = 240.0f;
	// 枠の背景色・グリッド・枠線（CurveEditorWidget と同じ色）
	constexpr ImU32 kCanvasBgColor = IM_COL32(40, 40, 40, 255);
	constexpr ImU32 kGridLineColor = IM_COL32(70, 70, 70, 255);
	constexpr ImU32 kCanvasBorderColor = IM_COL32(120, 120, 120, 255);
	// 秒の文字の色
	constexpr ImU32 kGridTextColor = IM_COL32(130, 130, 130, 255);
	// 縦のグリッドの間隔 [秒] と、秒の文字を出す間隔（グリッドいくつごとか）
	constexpr float kGridSec = 10.0f;
	constexpr int kLabelEveryGrid = 3;
	// 秒の文字の長さの上限
	constexpr size_t kSecTextSize = 16;
	// 範囲の欄（始め / 終わり・秒 / 高さ）の幅（残りの幅に対する割合）
	constexpr float kPairFieldWidthRate = 0.4f;
	// 解放の名前の欄の幅（残りの幅に対する割合）
	constexpr float kLabelFieldWidthRate = 0.6f;
	// 足した山の初めの高さ
	constexpr float kNewPeakHeight = 0.5f;
	// 横のグリッドの数（0〜1 を 4 つに分ける）
	constexpr int kValueGridDiv = 4;
	// 解放の区間の塗り・文字
	constexpr ImU32 kReleaseFillColor = IM_COL32(60, 160, 90, 70);
	constexpr ImU32 kReleaseTextColor = IM_COL32(140, 230, 160, 255);
	// 敵の量の区間（zone）の塗り・文字
	constexpr ImU32 kZoneFillColor = IM_COL32(200, 90, 60, 60);
	constexpr ImU32 kZoneTextColor = IM_COL32(255, 160, 130, 255);
	// Director の段階の色（DirectorPhase の順）
	constexpr ImU32 kPhaseColors[] = {
		IM_COL32(255, 170, 60, 255),   // Build Up
		IM_COL32(255, 80, 80, 255),    // Sustain Peak
		IM_COL32(200, 120, 255, 255),  // Peak Fade
		IM_COL32(90, 200, 120, 255),   // Relax
	};
	static_assert(std::size(kPhaseColors) == static_cast<size_t>(DirectorPhase::kCount), "kPhaseColors と DirectorPhase の数をそろえる");
	// Director の段階の帯の高さ [px]（枠の一番下）
	constexpr float kPhaseBandHeight = 6.0f;
	// Director が敵を出した印の長さ [px]（帯のすぐ上）と色
	constexpr float kSpawnTickHeight = 8.0f;
	constexpr ImU32 kSpawnTickColor = IM_COL32(255, 230, 120, 230);
	// 敵の量の欄の上限
	constexpr float kMaxEnemyRate = 5.0f;
	// 区間の境界の線・文字
	constexpr ImU32 kSectionLineColor = IM_COL32(230, 200, 80, 200);
	constexpr ImU32 kSectionTextColor = IM_COL32(240, 220, 120, 255);
	// 山の印・つかみの印
	constexpr ImU32 kPeakColor = IM_COL32(255, 120, 200, 255);
	constexpr ImU32 kHookColor = IM_COL32(255, 180, 230, 255);
	// 密度・目標・今のプレイの記録の線
	constexpr ImU32 kDensityColor = IM_COL32(255, 150, 60, 255);
	constexpr ImU32 kTargetColor = IM_COL32(80, 200, 255, 255);
	constexpr ImU32 kLiveColor = IM_COL32(255, 255, 255, 255);
	// 今の秒の縦線
	constexpr ImU32 kNowLineColor = IM_COL32(255, 70, 70, 255);
	// マウスの位置の縦線
	constexpr ImU32 kHoverLineColor = IM_COL32(200, 200, 200, 120);
	// 読んだ記録の線の色（順に使い回す）
	constexpr ImU32 kRecordColors[] = {
		IM_COL32(170, 255, 120, 220), IM_COL32(255, 230, 90, 220), IM_COL32(200, 140, 255, 220),
		IM_COL32(120, 255, 230, 220), IM_COL32(255, 140, 140, 220), IM_COL32(150, 180, 255, 220),
	};
	// 隠している記録の色見本
	constexpr ImU32 kHiddenRecordColor = IM_COL32(90, 90, 90, 160);
	// 記録の一覧の枠の高さ [行]（件数が増えても下の項目を押し下げないようスクロールさせる）
	constexpr float kRecordListRows = 6.0f;
	// 線の太さ [px]
	constexpr float kCurveThickness = 2.0f;
	constexpr float kLiveThickness = 2.5f;
	constexpr float kRecordThickness = 1.5f;
	// 山の印の三角の大きさ [px]
	constexpr float kPeakMarkerSize = 5.0f;
	// 文字を枠の端から離す量 [px]
	constexpr float kTextPadding = 2.0f;
	// 区間の名前を縦に並べる時の 1 行の高さ [px]（隣の区間と重ならないよう交互にずらす）
	constexpr float kSectionTextStep = 14.0f;
	// 1 本の曲線を描く時の点の上限（多すぎると ImDrawList が重いので間引く）
	constexpr size_t kMaxPolylinePoints = 900;
	// 印の名前を打つ欄の文字数の上限
	constexpr size_t kLabelBufferSize = 64;

	/// <summary>タイムラインの枠（秒と値を画面の位置へ移す）</summary>
	struct Canvas {
		ImVec2 p0;
		ImVec2 p1;
		float totalSec = 1.0f;

		/// <summary>秒を画面の x へ</summary>
		/// <param name="sec">秒</param>
		/// <returns>x [px]</returns>
		float X(float sec) const { return p0.x + (p1.x - p0.x) * std::clamp(sec / totalSec, 0.0f, 1.0f); }
		/// <summary>値（0〜1）を画面の y へ（1 を超えた値は枠の上で止める）</summary>
		/// <param name="value">値</param>
		/// <returns>y [px]</returns>
		float Y(float value) const { return p1.y - (p1.y - p0.y) * std::clamp(value, 0.0f, 1.0f); }
		/// <summary>画面の x を秒へ</summary>
		/// <param name="x">x [px]</param>
		/// <returns>秒</returns>
		float Sec(float x) const { return std::clamp((x - p0.x) / (p1.x - p0.x), 0.0f, 1.0f) * totalSec; }
	};

	/// <summary>表示している記録の何番目かから線の色を決める（記録が増えても表示中の線の色が変わりにくいように）</summary>
	/// <param name="shownIndex">表示している記録の中での順番（新しい方から 0）</param>
	/// <returns>色</returns>
	ImU32 RecordColor(size_t shownIndex) {
		return kRecordColors[shownIndex % std::size(kRecordColors)];
	}

	/// <summary>値の並びを曲線として描く（多ければ間引く）</summary>
	/// <param name="dl">描く先</param>
	/// <param name="c">枠</param>
	/// <param name="values">値の並び</param>
	/// <param name="startSec">最初の値の秒</param>
	/// <param name="stepSec">刻み [秒]</param>
	/// <param name="color">色</param>
	/// <param name="thickness">太さ [px]</param>
	void DrawSeries(ImDrawList* dl, const Canvas& c, const std::vector<float>& values, float startSec, float stepSec,
		ImU32 color, float thickness) {
		if (values.size() < 2 || stepSec <= 0.0f) {
			return;
		}
		const size_t stride = (std::max)(static_cast<size_t>(1), values.size() / kMaxPolylinePoints);
		std::vector<ImVec2> points;
		points.reserve(values.size() / stride + 2);
		for (size_t i = 0; i < values.size(); i += stride) {
			points.push_back({ c.X(startSec + static_cast<float>(i) * stepSec), c.Y(values[i]) });
		}
		const size_t last = values.size() - 1;
		if (last % stride != 0) {
			points.push_back({ c.X(startSec + static_cast<float>(last) * stepSec), c.Y(values[last]) });
		}
		dl->AddPolyline(points.data(), static_cast<int>(points.size()), color, ImDrawFlags_None, thickness);
	}

	/// <summary>背景・グリッド・秒の文字を描く</summary>
	/// <param name="dl">描く先</param>
	/// <param name="c">枠</param>
	void DrawBackground(ImDrawList* dl, const Canvas& c) {
		dl->AddRectFilled(c.p0, c.p1, kCanvasBgColor);
		for (int i = 0; static_cast<float>(i) * kGridSec <= c.totalSec; ++i) {
			const float sec = static_cast<float>(i) * kGridSec;
			const float x = c.X(sec);
			dl->AddLine({ x, c.p0.y }, { x, c.p1.y }, kGridLineColor);
			if (i % kLabelEveryGrid == 0) {
				char text[kSecTextSize];
				std::snprintf(text, sizeof(text), "%.0f", sec);
				dl->AddText({ x + kTextPadding, c.p1.y - ImGui::GetTextLineHeight() }, kGridTextColor, text);
			}
		}
		for (int i = 1; i < kValueGridDiv; ++i) {
			const float y = c.Y(static_cast<float>(i) / static_cast<float>(kValueGridDiv));
			dl->AddLine({ c.p0.x, y }, { c.p1.x, y }, kGridLineColor);
		}
	}

	/// <summary>解放の区間・区間の境界・山とつかみの印を描く</summary>
	/// <param name="dl">描く先</param>
	/// <param name="c">枠</param>
	/// <param name="view">描く物</param>
	void DrawMarks(ImDrawList* dl, const Canvas& c, const PacingTimelineView& view) {
		if (view.markers) {
			for (const PacingRelease& r : view.markers->releases) {
				dl->AddRectFilled({ c.X(r.sec), c.p0.y }, { c.X(r.untilSec), c.p1.y }, kReleaseFillColor);
				dl->AddText({ c.X(r.sec) + kTextPadding, c.p0.y + kSectionTextStep * 2.0f }, kReleaseTextColor, r.label.c_str());
			}
			for (const PacingZone& z : view.markers->zones) {
				dl->AddRectFilled({ c.X(z.sec), c.p0.y }, { c.X(z.untilSec), c.p1.y }, kZoneFillColor);
				dl->AddText({ c.X(z.sec) + kTextPadding, c.p0.y + kSectionTextStep * 3.0f }, kZoneTextColor, z.label.c_str());
			}
		}
		if (view.sections) {
			for (size_t i = 0; i < view.sections->size(); ++i) {
				const PacingSectionMark& s = (*view.sections)[i];
				const float x = c.X(s.startSec);
				dl->AddLine({ x, c.p0.y }, { x, c.p1.y }, kSectionLineColor);
				const float row = static_cast<float>(i % 2) * kSectionTextStep;
				dl->AddText({ x + kTextPadding, c.p0.y + kTextPadding + row }, kSectionTextColor, s.name.c_str());
			}
		}
		if (view.markers) {
			auto drawPeak = [&](const PacingPeak& p, ImU32 color) {
				const float x = c.X(p.sec);
				const float y = c.Y(p.height);
				dl->AddTriangleFilled({ x, y - kPeakMarkerSize }, { x - kPeakMarkerSize, y + kPeakMarkerSize },
					{ x + kPeakMarkerSize, y + kPeakMarkerSize }, color);
			};
			for (const PacingPeak& p : view.markers->peaks) {
				drawPeak(p, kPeakColor);
			}
			if (view.markers->hasHook) {
				drawPeak(view.markers->hook, kHookColor);
			}
		}
	}

	/// <summary>曲線（密度・目標・読んだ記録・今のプレイ）を描く</summary>
	/// <param name="dl">描く先</param>
	/// <param name="c">枠</param>
	/// <param name="view">描く物</param>
	void DrawCurves(ImDrawList* dl, const Canvas& c, const PacingTimelineView& view) {
		if (view.density) {
			DrawSeries(dl, c, *view.density, 0.0f, view.stepSec, kDensityColor, kCurveThickness);
		}
		if (view.target) {
			DrawSeries(dl, c, *view.target, 0.0f, view.stepSec, kTargetColor, kCurveThickness);
		}
		if (view.records) {
			size_t shownIndex = 0;
			for (const TensionRecord& r : *view.records) {
				if (r.visible) {
					DrawSeries(dl, c, r.samples, r.startSec, r.intervalSec, RecordColor(shownIndex), kRecordThickness);
					++shownIndex;
				}
			}
		}
		if (view.live) {
			DrawSeries(dl, c, view.live->samples, view.live->startSec, view.live->intervalSec, kLiveColor, kLiveThickness);
		}
	}

	/// <summary>Director の段階の帯（枠の一番下）と、敵を出した印を描く</summary>
	/// <param name="dl">描く先</param>
	/// <param name="c">枠</param>
	/// <param name="view">描く物</param>
	void DrawDirector(ImDrawList* dl, const Canvas& c, const PacingTimelineView& view) {
		const float bandTop = c.p1.y - kPhaseBandHeight;
		if (view.phaseLog) {
			const std::vector<DirectorPhaseMark>& log = *view.phaseLog;
			for (size_t i = 0; i < log.size(); ++i) {
				// 最後の段階は今の秒まで
				const float endSec = (i + 1 < log.size()) ? log[i + 1].sec : (std::max)(log[i].sec, view.nowSec);
				dl->AddRectFilled({ c.X(log[i].sec), bandTop }, { c.X(endSec), c.p1.y }, PacingWindow::PhaseColor(log[i].phase));
			}
		}
		if (view.spawnSecs) {
			for (float sec : *view.spawnSecs) {
				const float x = c.X(sec);
				dl->AddLine({ x, bandTop - kSpawnTickHeight }, { x, bandTop }, kSpawnTickColor);
			}
		}
	}

	/// <summary>値の並びのある秒の値（範囲外なら負）</summary>
	/// <param name="values">値の並び</param>
	/// <param name="startSec">最初の値の秒</param>
	/// <param name="stepSec">刻み [秒]</param>
	/// <param name="sec">引く秒</param>
	/// <returns>値（範囲外なら -1）</returns>
	float SampleAt(const std::vector<float>& values, float startSec, float stepSec, float sec) {
		if (values.empty() || stepSec <= 0.0f || sec < startSec) {
			return -1.0f;
		}
		const size_t i = static_cast<size_t>((sec - startSec) / stepSec);
		return (i < values.size()) ? values[i] : -1.0f;
	}

	/// <summary>マウスが乗った秒の値をツールチップに出す</summary>
	/// <param name="view">描く物</param>
	/// <param name="sec">マウスの秒</param>
	void DrawHoverTooltip(const PacingTimelineView& view, float sec) {
		ImGui::BeginTooltip();
		ImGui::Text("%.1f 秒（クリックで Seek）", sec);
		if (view.density) {
			ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kDensityColor), "密度 %.2f", SampleAt(*view.density, 0.0f, view.stepSec, sec));
		}
		if (view.target) {
			ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kTargetColor), "目標 %.2f", SampleAt(*view.target, 0.0f, view.stepSec, sec));
		}
		if (view.live) {
			const float v = SampleAt(view.live->samples, view.live->startSec, view.live->intervalSec, sec);
			if (v >= 0.0f) {
				ImGui::Text("今のプレイ %.2f", v);
			}
		}
		ImGui::EndTooltip();
	}
}

namespace PacingWindow {

float DrawTimeline(const PacingTimelineView& view) {
	// 凡例
	ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kDensityColor), "密度(Wave)");
	ImGui::SameLine();
	ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kTargetColor), "目標");
	ImGui::SameLine();
	ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kLiveColor), "今のプレイ");
	ImGui::SameLine();
	ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kReleaseTextColor), "解放");
	ImGui::SameLine();
	ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kPeakColor), "山");
	ImGui::SameLine();
	ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kSectionTextColor), "区間");
	ImGui::SameLine();
	ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kZoneTextColor), "敵の量");
	if (view.phaseLog) {
		for (size_t i = 0; i < static_cast<size_t>(DirectorPhase::kCount); ++i) {
			const DirectorPhase phase = static_cast<DirectorPhase>(i);
			ImGui::SameLine();
			ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(PacingWindow::PhaseColor(phase)), "%s", PacingDirector::GetPhaseName(phase));
		}
	}

	const ImVec2 size = { ImGui::GetContentRegionAvail().x, kCanvasHeight };
	if (size.x <= 0.0f) {
		return -1.0f;
	}
	const ImVec2 p0 = ImGui::GetCursorScreenPos();
	ImGui::InvisibleButton("PacingTimeline", size);
	const Canvas c{ p0, { p0.x + size.x, p0.y + size.y }, (std::max)(1.0f, view.totalSec) };
	ImDrawList* dl = ImGui::GetWindowDrawList();
	dl->PushClipRect(c.p0, c.p1, true);

	DrawBackground(dl, c);
	DrawMarks(dl, c, view);
	DrawCurves(dl, c, view);
	DrawDirector(dl, c, view);

	const float nowX = c.X(view.nowSec);
	dl->AddLine({ nowX, c.p0.y }, { nowX, c.p1.y }, kNowLineColor, kCurveThickness);

	float clickedSec = -1.0f;
	if (ImGui::IsItemHovered()) {
		const float mouseX = ImGui::GetIO().MousePos.x;
		dl->AddLine({ mouseX, c.p0.y }, { mouseX, c.p1.y }, kHoverLineColor);
		DrawHoverTooltip(view, c.Sec(mouseX));
		if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
			clickedSec = c.Sec(mouseX);
		}
	}
	dl->PopClipRect();
	dl->AddRect(c.p0, c.p1, kCanvasBorderColor);
	return clickedSec;
}

bool DrawMarkerEditor(PacingMarkers& markers) {
	bool changed = false;
	auto edited = [&changed]() { changed |= ImGui::IsItemDeactivatedAfterEdit(); };

	ImGui::DragFloat("始めの高さ", &markers.baseLevel, 0.01f, 0.0f, 1.0f, "%.2f");
	edited();
	ImGui::DragFloat("解放の高さ", &markers.releaseLevel, 0.01f, 0.0f, 1.0f, "%.2f");
	edited();
	changed |= ImGui::Checkbox("つかみ", &markers.hasHook);
	if (markers.hasHook) {
		ImGui::SameLine();
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
		ImGui::DragFloat2("秒 / 高さ##hook", &markers.hook.sec, 0.1f, 0.0f, 600.0f, "%.2f");
		edited();
	}

	ImGui::SeparatorText("解放の区間");
	int removeRelease = -1;
	for (size_t i = 0; i < markers.releases.size(); ++i) {
		PacingRelease& r = markers.releases[i];
		ImGui::PushID(static_cast<int>(i));
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * kPairFieldWidthRate);
		ImGui::DragFloat2("始め / 終わり [秒]", &r.sec, 0.1f, 0.0f, 600.0f, "%.1f");
		edited();
		ImGui::SameLine();
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * kLabelFieldWidthRate);
		changed |= ArcanaEngine::ImGuiInput::InputString<kLabelBufferSize>("名前", r.label);
		ImGui::SameLine();
		if (ImGui::SmallButton("消す")) {
			removeRelease = static_cast<int>(i);
		}
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * kPairFieldWidthRate);
		ImGui::DragFloat("敵の量（0＝出さない）", &r.enemyRate, 0.01f, 0.0f, kMaxEnemyRate, "%.2f");
		edited();
		ImGui::PopID();
	}
	if (removeRelease >= 0) {
		markers.releases.erase(markers.releases.begin() + removeRelease);
		changed = true;
	}
	if (ImGui::SmallButton("解放を足す")) {
		const float sec = markers.releases.empty() ? 0.0f : markers.releases.back().untilSec;
		markers.releases.push_back({ sec, sec + kGridSec, "解放" });
		changed = true;
	}

	ImGui::SeparatorText("敵の量の区間（解放以外。Director の出す量の倍率）");
	int removeZone = -1;
	for (size_t i = 0; i < markers.zones.size(); ++i) {
		PacingZone& z = markers.zones[i];
		ImGui::PushID(static_cast<int>(i) + static_cast<int>(markers.releases.size() + markers.peaks.size()) + 2);
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * kPairFieldWidthRate);
		ImGui::DragFloat2("始め / 終わり [秒]", &z.sec, 0.1f, 0.0f, 600.0f, "%.1f");
		edited();
		ImGui::SameLine();
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * kLabelFieldWidthRate);
		changed |= ArcanaEngine::ImGuiInput::InputString<kLabelBufferSize>("名前", z.label);
		ImGui::SameLine();
		if (ImGui::SmallButton("消す")) {
			removeZone = static_cast<int>(i);
		}
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * kPairFieldWidthRate);
		ImGui::DragFloat("量の倍率", &z.enemyRate, 0.01f, 0.0f, kMaxEnemyRate, "%.2f");
		edited();
		ImGui::PopID();
	}
	if (removeZone >= 0) {
		markers.zones.erase(markers.zones.begin() + removeZone);
		changed = true;
	}
	if (ImGui::SmallButton("区間を足す")) {
		const float sec = markers.zones.empty() ? 0.0f : markers.zones.back().untilSec;
		markers.zones.push_back({ sec, sec + kGridSec, "区間", 1.0f });
		changed = true;
	}

	ImGui::SeparatorText("山");
	int removePeak = -1;
	for (size_t i = 0; i < markers.peaks.size(); ++i) {
		PacingPeak& p = markers.peaks[i];
		ImGui::PushID(static_cast<int>(i) + static_cast<int>(markers.releases.size()) + 1);
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
		ImGui::DragFloat2("秒 / 高さ", &p.sec, 0.1f, 0.0f, 600.0f, "%.2f");
		edited();
		ImGui::SameLine();
		if (ImGui::SmallButton("消す")) {
			removePeak = static_cast<int>(i);
		}
		ImGui::PopID();
	}
	if (removePeak >= 0) {
		markers.peaks.erase(markers.peaks.begin() + removePeak);
		changed = true;
	}
	if (ImGui::SmallButton("山を足す")) {
		const float sec = markers.peaks.empty() ? kGridSec : markers.peaks.back().sec + kGridSec;
		markers.peaks.push_back({ sec, kNewPeakHeight });
		changed = true;
	}
	return changed;
}

void DrawRecordList(std::vector<TensionRecord>& records) {
	if (records.empty()) {
		ImGui::TextDisabled("記録がまだ無い（%s）", TensionRecorder::GetRecordFolder());
		return;
	}
	const float listHeight = ImGui::GetFrameHeightWithSpacing() * kRecordListRows;
	if (!ImGui::BeginChild("##records", ImVec2(0.0f, listHeight), true)) {
		ImGui::EndChild();
		return;
	}
	// 色はグラフと同じく、表示している記録だけで順に振る
	size_t shownIndex = 0;
	for (size_t i = 0; i < records.size(); ++i) {
		TensionRecord& r = records[i];
		ImGui::PushID(static_cast<int>(i));
		const ImU32 color = r.visible ? RecordColor(shownIndex) : kHiddenRecordColor;
		if (r.visible) {
			++shownIndex;
		}
		ImGui::ColorButton("##color", ImGui::ColorConvertU32ToFloat4(color),
			ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoPicker);
		ImGui::SameLine();
		ImGui::Checkbox("##visible", &r.visible);
		ImGui::SameLine();
		ImGui::Text("%s  %s  純度 %.1f%s", r.dateTime.c_str(), r.weightSet.c_str(), r.purity, r.seeked ? "  (Seek あり)" : "");
		if (ImGui::IsItemHovered()) {
			ImGui::SetTooltip("%s", r.fileName.c_str());
		}
		ImGui::PopID();
	}
	ImGui::EndChild();
}

unsigned int PhaseColor(DirectorPhase phase) {
	const size_t i = static_cast<size_t>(phase);
	return (i < std::size(kPhaseColors)) ? kPhaseColors[i] : kCanvasBorderColor;
}

} // namespace PacingWindow

#endif // _DEBUG
