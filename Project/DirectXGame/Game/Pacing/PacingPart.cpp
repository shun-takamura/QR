#include "PacingPart.h"
#include "Pacing/PacingWindow.h"
#include "Wave/WaveDef.h"
#include "Json/JsonValue.h"
#include "Json/JsonTuningIO.h"
#include "LogBuffer.h"

#include <algorithm>

#ifdef _DEBUG
#include "ImGuiInputString.h"
#include "imgui.h"
#endif

using namespace ArcanaEngine;

namespace {
	// 調整値（緊張度の重み・記録の間隔・密度・スプライン無しの敵）
	constexpr const char* kTuningPath = "Resources/Json/Tuning/Pacing.json";
	// 山と解放の印（Wave の stage1.json とは別のファイル）
	constexpr const char* kMarkersPath = "Resources/Json/Pacing/stage1_pacing.json";
	// 区間の境界を読む所（読むだけ）
	constexpr const char* kStagePlayPath = "Resources/Json/Tuning/StagePlay.json";
#ifdef _DEBUG
	// 名前を打つ欄の文字数の上限
	constexpr size_t kNameBufferSize = 64;
	// 緊張度の数字の色（交戦中・交戦していない）
	constexpr ImVec4 kEngagedColor{ 1.0f, 0.55f, 0.4f, 1.0f };
	constexpr ImVec4 kCalmColor{ 0.6f, 0.85f, 1.0f, 1.0f };
	// 件数の欄の幅 [文字の大きさの倍数]
	constexpr float kCountFieldWidthEm = 6.0f;
	// Director の敵の表の 1 行に足す時の初めの値
	constexpr const char* kNewDirectorEnemy = "drone";
	// 調整の欄の上限（秒・倍率・距離）
	constexpr float kMaxTuneSec = 60.0f;
	constexpr float kMaxTuneRate = 10.0f;
	constexpr float kMaxTuneDistance = 300.0f;
	constexpr int kMaxTuneAlive = 50;
#endif
}

void PacingPart::Initialize() {
	LoadTuning();
	PacingTrack::LoadMarkers(kMarkersPath, markers_);
	sections_ = PacingTrack::LoadSections(kStagePlayPath);
	recorder_.SetVisibleCount(tuning_.visibleRecordCount);
	recorder_.ReloadRecords();
	meter_.Reset();
	active_ = false;
}

void PacingPart::Update(const PacingFrame& frame) {
	if (!frame.active) {
		// レールが終わった・死亡演出が始まった＝プレイの区切り。記録中ならファイルへ書く
		if (active_) {
			recorder_.Finish();
		}
		active_ = false;
		return;
	}
	active_ = true;
	// 重みの組を変えたら、それまでの記録はその組の物として書いて区切る
	if (recorder_.IsRecording() && recordingSet_ != meter_.GetActiveSet()) {
		recorder_.Finish();
	}
	if (!recorder_.IsRecording()) {
		meter_.Reset();
		director_.Reset(frame.stageSec);
		recordingSet_ = meter_.GetActiveSet();
		recorder_.Begin(frame.stageSec, meter_.GetActiveSetName(), frame.purity, tuning_.recordIntervalSec);
	}
	meter_.Update(frame.dt, frame.tension);
	recorder_.Update(frame.stageSec, meter_.GetValue());

	// Director：緊張度を進めた後に、目標と比べて敵を出す・止める
	DirectorFrame directorFrame;
	directorFrame.dt = frame.dt;
	directorFrame.stageSec = frame.stageSec;
	directorFrame.tension = meter_.GetValue();
	directorFrame.peakScale = frame.peakScale;
	directorFrame.aliveCount = frame.directorAlive;
	directorFrame.spawn = frame.spawnFreeEnemy;
	director_.Update(directorFrame, markers_, tuning_.director);
	lastStageSec_ = frame.stageSec;
}

void PacingPart::OnEnemyKilled(float distanceToPlayer) {
	if (!active_) {
		return;
	}
	meter_.OnKill(distanceToPlayer);
}

void PacingPart::OnJustDodge() {
	if (!active_) {
		return;
	}
	meter_.OnJustDodge();
}

void PacingPart::OnSeek(float stageSec) {
	meter_.Reset();
	recorder_.OnSeek(stageSec);
	director_.OnSeek(stageSec);
	lastStageSec_ = stageSec;
}

void PacingPart::FinishRun() {
	recorder_.Finish();
	active_ = false;
}

void PacingPart::LoadTuning() {
	JsonValue loaded;
	if (!JsonTuning::LoadFile(kTuningPath, loaded)) {
		LogBuffer::GetInstance()->Add(std::string("Pacing: ") + kTuningPath + " が無いか読めない（初期値で動く）", LogBuffer::Level::kWarning);
		return;
	}
	const JsonValue& root = loaded;
	JsonTuning::Load(root, tuning_);
	meter_.LoadTuning(root["tension"]);
	recorder_.SetVisibleCount(tuning_.visibleRecordCount);
}

void PacingPart::SaveTuning() const {
	JsonValue root = JsonTuning::Save(tuning_);
	meter_.SaveTuning(root["tension"]);
	JsonTuning::SaveFile(kTuningPath, root);
}

void PacingPart::OnImGui([[maybe_unused]] const PacingImGuiHost& host) {
#ifdef _DEBUG
	DrawStatusRow();

	// 曲線は印・Wave・純度をその場で変えても追いつくよう、描く度に作り直す（1800 点程度なので軽い）
	const float stepSec = tuning_.recordIntervalSec;
	if (host.wave) {
		densityCurve_ = PacingTrack::BuildDensityCurve(*host.wave, tuning_.density, host.totalSec, stepSec);
	}
	targetCurve_ = PacingTrack::BuildTargetCurve(markers_, host.totalSec, stepSec, host.peakScale);

	ImGui::Checkbox("密度", &showDensity_);
	ImGui::SameLine();
	ImGui::Checkbox("目標", &showTarget_);
	ImGui::SameLine();
	ImGui::Checkbox("記録", &showRecords_);
	ImGui::SameLine();
	ImGui::Checkbox("Director", &showDirector_);

	PacingTimelineView view;
	view.totalSec = host.totalSec;
	view.stepSec = stepSec;
	view.nowSec = host.nowSec;
	view.density = (showDensity_ && host.wave) ? &densityCurve_ : nullptr;
	view.target = showTarget_ ? &targetCurve_ : nullptr;
	view.sections = &sections_;
	view.markers = &markers_;
	view.live = recorder_.IsRecording() ? &recorder_.GetCurrent() : nullptr;
	view.records = showRecords_ ? &recorder_.GetLoaded() : nullptr;
	view.spawnSecs = showDirector_ ? &director_.GetSpawnSecs() : nullptr;
	view.phaseLog = showDirector_ ? &director_.GetPhaseLog() : nullptr;
	const float clickedSec = PacingWindow::DrawTimeline(view);
	if (clickedSec >= 0.0f && host.seek) {
		host.seek(clickedSec);
	}

	bool changed = false;
	if (ImGui::CollapsingHeader("Director（S5・S7）", ImGuiTreeNodeFlags_DefaultOpen)) {
		changed |= DrawDirectorSection();
	}
	if (ImGui::CollapsingHeader("緊張度（S3）", ImGuiTreeNodeFlags_DefaultOpen)) {
		changed |= meter_.OnImGui();
	}
	if (ImGui::CollapsingHeader("山と解放の印（S2）")) {
		DrawMarkerSection();
	}
	if (ImGui::CollapsingHeader("Wave の密度（S1）")) {
		changed |= DrawDensitySettings();
	}
	if (ImGui::CollapsingHeader("スプライン無しの敵（S6）")) {
		changed |= DrawFreeEnemySection(host);
	}
	// 記録の一覧は件数が増えるので一番下に置き、最初は閉じておく
	if (ImGui::CollapsingHeader("記録（S4）")) {
		changed |= DrawRecordSection();
	}
	if (changed) {
		SaveTuning();
	}
#endif
}

#ifdef _DEBUG
void PacingPart::DrawStatusRow() {
	ImGui::Text("%.1f 秒", lastStageSec_);
	ImGui::SameLine();
	ImGui::TextColored(meter_.IsEngaged() ? kEngagedColor : kCalmColor, "緊張度 %.2f%s", meter_.GetValue(),
		meter_.IsEngaged() ? "（交戦中）" : "");
	ImGui::SameLine();
	ImGui::Text("組: %s", meter_.GetActiveSetName());
	ImGui::SameLine();
	if (recorder_.IsRecording()) {
		ImGui::Text("記録中 %zu 点", recorder_.GetCurrent().samples.size());
	} else {
		ImGui::TextDisabled("%s", active_ ? "記録待ち" : "記録していない（レールの間だけ）");
	}

	if (ImGui::Button("今のプレイを記録に書く")) {
		// 書いた後もレールの間なら、次のフレームから新しい記録が始まる
		recorder_.Finish();
	}
	ImGui::SameLine();
	if (ImGui::Button("記録を読み直す")) {
		recorder_.ReloadRecords();
	}
	ImGui::SameLine();
	if (ImGui::Button("区間を読み直す")) {
		sections_ = PacingTrack::LoadSections(kStagePlayPath);
	}
	ImGui::SameLine();
	if (ImGui::Button("Pacing.json を読み直す")) {
		LoadTuning();
	}
}

bool PacingPart::DrawRecordSection() {
	bool changed = false;
	ImGui::SetNextItemWidth(ImGui::GetFontSize() * kCountFieldWidthEm);
	if (ImGui::InputInt("最初に表示する件数", &tuning_.visibleRecordCount)) {
		tuning_.visibleRecordCount = (std::max)(0, tuning_.visibleRecordCount);
		recorder_.SetVisibleCount(tuning_.visibleRecordCount);
		changed = true;
	}
	if (ImGui::Button("新しい方から件数だけ表示")) {
		recorder_.ShowNewestOnly();
	}
	ImGui::SameLine();
	if (ImGui::Button("全部隠す")) {
		recorder_.HideAll();
	}
	PacingWindow::DrawRecordList(recorder_.GetLoaded());
	return changed;
}

bool PacingPart::DrawDensitySettings() {
	bool changed = false;
	DensitySettings& d = tuning_.density;
	auto drag = [&changed](const char* label, float& v, float speed, float maxValue) {
		ImGui::DragFloat(label, &v, speed, 0.0f, maxValue, "%.2f");
		changed |= ImGui::IsItemDeactivatedAfterEdit();
	};
	drag("ならす幅 [秒]", d.smoothSec, 0.1f, 30.0f);
	drag("退避なしの長さ [秒]", d.defaultLifeSec, 0.1f, 60.0f);
	drag("表に無い敵の重さ", d.defaultWeight, 0.05f, 20.0f);
	drag("グラフの上（この密度で 1.0）", d.fullScale, 0.1f, 100.0f);
	ImGui::SeparatorText("敵の種類ごとの重さ（Wave の enemy_type）");
	int remove = -1;
	for (size_t i = 0; i < d.weights.size(); ++i) {
		ImGui::PushID(static_cast<int>(i));
		DensityWeight& w = d.weights[i];
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
		changed |= ImGuiInput::InputString<kNameBufferSize>("##type", w.enemyType);
		ImGui::SameLine();
		drag("##weight", w.weight, 0.05f, 20.0f);
		ImGui::SameLine();
		if (ImGui::SmallButton("消す")) {
			remove = static_cast<int>(i);
		}
		ImGui::PopID();
	}
	if (remove >= 0) {
		d.weights.erase(d.weights.begin() + remove);
		changed = true;
	}
	if (ImGui::SmallButton("種類を足す")) {
		d.weights.push_back({ "Drone", 1.0f });
		changed = true;
	}
	return changed;
}

bool PacingPart::DrawFreeEnemySection(const PacingImGuiHost& host) {
	bool changed = false;
	OffscreenApproachParams& p = tuning_.freeEnemy;
	ImGui::TextDisabled("画面の外から入って近くまで寄り、留まって撃ち、退避する（位置はカメラのローカル：右/上/前）");
	changed |= ImGuiInput::InputString<kNameBufferSize>("プレハブ", tuning_.freeEnemyPrefab);
	auto drag3 = [&changed](const char* label, Vector3& v) {
		ImGui::DragFloat3(label, &v.x, 0.1f);
		changed |= ImGui::IsItemDeactivatedAfterEdit();
	};
	auto drag = [&changed](const char* label, float& v, float speed, float maxValue) {
		ImGui::DragFloat(label, &v, speed, 0.0f, maxValue, "%.2f");
		changed |= ImGui::IsItemDeactivatedAfterEdit();
	};
	drag3("出す所（画面の外）", p.startOffset);
	drag3("寄って止まる所", p.nearOffset);
	drag("寄る速さ [m/秒]", p.approachSpeed, 0.5f, 300.0f);
	drag("減速を始める距離 [m]", p.slowDistance, 0.1f, 50.0f);
	drag("留まる時間 [秒]", p.holdSec, 0.1f, 30.0f);
	drag("揺れの幅 [m]", p.swayAmplitude, 0.05f, 10.0f);
	drag("揺れの速さ [回/秒]", p.swayHz, 0.05f, 5.0f);
	drag("射撃の間隔 [秒]（0 で撃たない）", p.shootIntervalSec, 0.05f, 20.0f);

	if (!host.spawnFreeEnemy) {
		ImGui::TextDisabled("レールの間だけ出せる");
		return changed;
	}
	if (ImGui::Button("左から出す")) {
		host.spawnFreeEnemy(tuning_.freeEnemyPrefab, p);
	}
	ImGui::SameLine();
	if (ImGui::Button("右から出す")) {
		// 左右を入れ替えて出す
		OffscreenApproachParams mirrored = p;
		mirrored.startOffset.x = -mirrored.startOffset.x;
		mirrored.nearOffset.x = -mirrored.nearOffset.x;
		host.spawnFreeEnemy(tuning_.freeEnemyPrefab, mirrored);
	}
	return changed;
}

void PacingPart::DrawMarkerSection() {
	ImGui::TextDisabled("%s", kMarkersPath);
	PacingWindow::DrawMarkerEditor(markers_);
	if (ImGui::Button("印を保存")) {
		if (PacingTrack::SaveMarkers(kMarkersPath, markers_)) {
			LogBuffer::GetInstance()->Add(std::string("Pacing: 印を保存した ") + kMarkersPath, LogBuffer::Level::kInfo);
		}
	}
	ImGui::SameLine();
	if (ImGui::Button("印を読み直す")) {
		PacingTrack::LoadMarkers(kMarkersPath, markers_);
	}
}
bool PacingPart::DrawDirectorSection() {
	bool changed = false;
	DirectorSettings& d = tuning_.director;
	changed |= ImGui::Checkbox("Director を動かす", &d.enabled);
	ImGui::SameLine();
	ImGui::TextDisabled("（OFF の間は敵を出さず、段階も進めない。目標は表示する）");

	const DirectorPhase phase = director_.GetPhase();
	ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(PacingWindow::PhaseColor(phase)), "段階 %s（%.1f 秒）",
		PacingDirector::GetPhaseName(phase), director_.GetPhaseElapsed());
	ImGui::SameLine();
	ImGui::Text("目標 %.2f / 緊張度 %.2f", director_.GetTarget(), meter_.GetValue());
	ImGui::Text("出した数 %d　生きている数 %d / 上限 %d　量の倍率 %.2f%s%s", director_.GetSpawnedCount(), director_.GetAliveCount(),
		d.maxAlive, director_.GetEnemyRate(), director_.GetAreaLabel().empty() ? "" : "　区間: ", director_.GetAreaLabel().c_str());

	auto drag = [&changed](const char* label, float& v, float speed, float maxValue) {
		ImGui::DragFloat(label, &v, speed, 0.0f, maxValue, "%.2f");
		changed |= ImGui::IsItemDeactivatedAfterEdit();
	};
	if (ImGui::TreeNode("段階の値")) {
		drag("出す間隔 [秒]（Build Up）", d.spawnIntervalSec, 0.05f, kMaxTuneSec);
		drag("Sustain の間隔の倍率", d.sustainIntervalRate, 0.05f, kMaxTuneRate);
		ImGui::DragInt("同時に出す上限", &d.maxAlive, 0.1f, 0, kMaxTuneAlive);
		changed |= ImGui::IsItemDeactivatedAfterEdit();
		drag("届いたとみなす余裕", d.reachMargin, 0.005f, 1.0f);
		drag("Sustain の長さ [秒]", d.sustainSec, 0.1f, kMaxTuneSec);
		drag("Fade の終わり（目標 × これ）", d.fadeRatio, 0.01f, 1.0f);
		drag("Fade の長さの上限 [秒]", d.fadeMaxSec, 0.1f, kMaxTuneSec);
		drag("Relax の長さ [秒]", d.relaxSec, 0.1f, kMaxTuneSec);
		drag("次の山のこの秒前で Build Up", d.peakLeadSec, 0.1f, kMaxTuneSec);
		drag("止まる所の奥行きの下限 [m]", d.minNearDepth, 0.1f, kMaxTuneDistance);
		ImGui::TreePop();
	}
	if (ImGui::TreeNode("敵の表")) {
		changed |= DrawDirectorEnemyTable();
		ImGui::TreePop();
	}
	return changed;
}

bool PacingPart::DrawDirectorEnemyTable() {
	bool changed = false;
	std::vector<DirectorEnemyEntry>& enemies = tuning_.director.enemies;
	auto drag = [&changed](const char* label, float& v, float speed, float maxValue) {
		ImGui::DragFloat(label, &v, speed, 0.0f, maxValue, "%.2f");
		changed |= ImGui::IsItemDeactivatedAfterEdit();
	};
	auto drag3 = [&changed](const char* label, Vector3& v) {
		ImGui::DragFloat3(label, &v.x, 0.1f);
		changed |= ImGui::IsItemDeactivatedAfterEdit();
	};
	int remove = -1;
	for (size_t i = 0; i < enemies.size(); ++i) {
		DirectorEnemyEntry& e = enemies[i];
		ImGui::PushID(static_cast<int>(i));
		const bool open = ImGui::TreeNode("##entry", "%s（%s・割合 %.2f）", e.name.c_str(), e.prefab.c_str(), e.weight);
		ImGui::SameLine();
		if (ImGui::SmallButton("消す")) {
			remove = static_cast<int>(i);
		}
		if (open) {
			changed |= ImGuiInput::InputString<kNameBufferSize>("名前", e.name);
			changed |= ImGuiInput::InputString<kNameBufferSize>("プレハブ", e.prefab);
			drag("選ばれる割合", e.weight, 0.05f, kMaxTuneRate);
			changed |= ImGui::Checkbox("左右どちらからも出す", &e.mirrorRandom);
			drag3("ばらつき（±）[m]", e.jitter);
			OffscreenApproachParams& p = e.approach;
			drag3("出す所（画面の外）", p.startOffset);
			drag3("寄って止まる所", p.nearOffset);
			drag("寄る速さ [m/秒]", p.approachSpeed, 0.5f, kMaxTuneDistance);
			drag("減速を始める距離 [m]", p.slowDistance, 0.1f, kMaxTuneDistance);
			drag("留まる時間 [秒]", p.holdSec, 0.1f, kMaxTuneSec);
			drag("揺れの幅 [m]", p.swayAmplitude, 0.05f, kMaxTuneRate);
			drag("揺れの速さ [回/秒]", p.swayHz, 0.05f, kMaxTuneRate);
			drag("射撃の間隔 [秒]（0 で撃たない）", p.shootIntervalSec, 0.05f, kMaxTuneSec);
			ImGui::TreePop();
		}
		ImGui::PopID();
	}
	if (remove >= 0) {
		enemies.erase(enemies.begin() + remove);
		changed = true;
	}
	if (ImGui::SmallButton("敵を足す")) {
		DirectorEnemyEntry entry;
		entry.name = kNewDirectorEnemy;
		entry.prefab = kNewDirectorEnemy;
		enemies.push_back(entry);
		changed = true;
	}
	return changed;
}
#endif
