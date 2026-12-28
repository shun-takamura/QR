#include "TensionRecorder.h"
#include "Json/JsonValue.h"
#include "Json/JsonTuningIO.h"
#include "LogBuffer.h"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <system_error>

using namespace ArcanaEngine;

namespace {
	// 記録を書くフォルダ（Git に載せない Logs の下）
	constexpr const char* kRecordFolder = "Logs/Pacing/";
	// 記録のファイルの拡張子
	constexpr const char* kRecordExtension = ".json";
	// 日時の文字列の長さの上限（"2026-12-18 12:34:56" とファイル名用の "20261218_123456" が入る）
	constexpr size_t kTimeTextSize = 32;
	// 記録の間隔の下限 [秒]（0 割りを避ける）
	constexpr float kMinIntervalSec = 0.01f;

	/// <summary>今の日時を書式で文字列にする</summary>
	/// <param name="format">strftime の書式</param>
	/// <returns>日時の文字列（取れなければ空）</returns>
	std::string NowText(const char* format) {
		const std::time_t now = std::time(nullptr);
		std::tm local{};
		if (localtime_s(&local, &now) != 0) {
			return std::string();
		}
		char buffer[kTimeTextSize] = {};
		std::strftime(buffer, sizeof(buffer), format, &local);
		return std::string(buffer);
	}

	/// <summary>記録の値と JSON のキーの一覧（samples と表示の切り替えは別に扱う）</summary>
	/// <param name="r">記録（読む時は書き換え可、書く時は const）</param>
	/// <param name="v">Reader か Writer</param>
	template <class Record, class Visitor>
	void VisitRecordHeader(Record& r, const Visitor& v) {
		v("stage", r.stage);
		v("weightSet", r.weightSet);
		v("purity", r.purity);
		v("dateTime", r.dateTime);
		v("intervalSec", r.intervalSec);
		v("startSec", r.startSec);
		v("seeked", r.seeked);
	}
}

void TensionRecorder::Begin(float stageSec, const std::string& weightSet, float purity, float intervalSec) {
	current_ = TensionRecord{};
	current_.weightSet = weightSet;
	current_.purity = purity;
	current_.dateTime = NowText("%Y-%m-%d %H:%M:%S");
	current_.intervalSec = (std::max)(kMinIntervalSec, intervalSec);
	current_.startSec = (std::max)(0.0f, stageSec);
	// 0 秒から始めていなければ、通しのプレイではない
	current_.seeked = current_.startSec > current_.intervalSec;
	recording_ = true;
}

void TensionRecorder::Update(float stageSec, float tension) {
	if (!recording_) {
		return;
	}
	while (current_.startSec + static_cast<float>(current_.samples.size()) * current_.intervalSec <= stageSec) {
		current_.samples.push_back(tension);
	}
}

void TensionRecorder::OnSeek(float stageSec) {
	if (!recording_) {
		return;
	}
	current_.seeked = true;
	if (stageSec <= current_.startSec) {
		current_.startSec = (std::max)(0.0f, stageSec);
		current_.samples.clear();
		return;
	}
	const size_t keep = static_cast<size_t>(std::ceil((stageSec - current_.startSec) / current_.intervalSec));
	if (keep < current_.samples.size()) {
		current_.samples.resize(keep);
	}
}

bool TensionRecorder::Finish() {
	if (!recording_) {
		return false;
	}
	recording_ = false;
	if (current_.samples.empty()) {
		return false;
	}
	current_.fileName = current_.stage + "_" + NowText("%Y%m%d_%H%M%S") + "_" + current_.weightSet + kRecordExtension;
	const std::string path = std::string(kRecordFolder) + current_.fileName;
	if (!SaveRecord(path, current_)) {
		LogBuffer::GetInstance()->Add("Pacing: 記録を書けなかった " + path, LogBuffer::Level::kWarning);
		return false;
	}
	LogBuffer::GetInstance()->Add("Pacing: 記録を書いた " + path, LogBuffer::Level::kInfo);
	loaded_.insert(loaded_.begin(), current_);
	// 書くたびに線が増えて見づらくならないよう、新しい方から決めた件数だけ表示にする
	ShowNewestOnly();
	return true;
}

void TensionRecorder::ReloadRecords() {
	// 表示を切り替えた記録は、読み直しても切り替えたままにする（初めて読む記録は後で決める）
	std::vector<std::string> shown;
	std::vector<std::string> known;
	for (const TensionRecord& r : loaded_) {
		known.push_back(r.fileName);
		if (r.visible) {
			shown.push_back(r.fileName);
		}
	}
	loaded_.clear();
	std::error_code ec;
	if (!std::filesystem::is_directory(kRecordFolder, ec)) {
		return;
	}
	for (const auto& entry : std::filesystem::directory_iterator(kRecordFolder, ec)) {
		if (!entry.is_regular_file() || entry.path().extension() != kRecordExtension) {
			continue;
		}
		TensionRecord record;
		if (!LoadRecord(entry.path().string(), record)) {
			continue;
		}
		record.fileName = entry.path().filename().string();
		record.visible = std::find(shown.begin(), shown.end(), record.fileName) != shown.end();
		loaded_.push_back(std::move(record));
	}
	// ファイル名に日時が入っているので、名前の逆順＝新しい順
	std::sort(loaded_.begin(), loaded_.end(),
		[](const TensionRecord& a, const TensionRecord& b) { return a.fileName > b.fileName; });
	// 初めて読む記録は、新しい方から決めた件数に入る物だけ表示にする
	for (size_t i = 0; i < loaded_.size(); ++i) {
		TensionRecord& r = loaded_[i];
		if (std::find(known.begin(), known.end(), r.fileName) == known.end()) {
			r.visible = i < static_cast<size_t>(visibleCount_);
		}
	}
}

void TensionRecorder::ShowNewestOnly() {
	for (size_t i = 0; i < loaded_.size(); ++i) {
		loaded_[i].visible = i < static_cast<size_t>(visibleCount_);
	}
}

void TensionRecorder::HideAll() {
	for (TensionRecord& r : loaded_) {
		r.visible = false;
	}
}

const char* TensionRecorder::GetRecordFolder() {
	return kRecordFolder;
}

bool TensionRecorder::SaveRecord(const std::string& path, const TensionRecord& record) {
	JsonValue json = JsonValue::MakeObject();
	VisitRecordHeader(record, JsonTuning::Writer(json));
	JsonValue samples = JsonValue::MakeArray();
	for (const float s : record.samples) {
		samples.Push(JsonValue(static_cast<double>(s)));
	}
	json["samples"] = std::move(samples);
	return JsonTuning::SaveFile(path, json);
}

bool TensionRecorder::LoadRecord(const std::string& path, TensionRecord& out) {
	JsonValue loaded;
	if (!JsonTuning::LoadFile(path, loaded)) {
		return false;
	}
	const JsonValue& root = loaded;
	if (!root.IsObject()) {
		return false;
	}
	VisitRecordHeader(out, JsonTuning::Reader(root));
	out.intervalSec = (std::max)(kMinIntervalSec, out.intervalSec);
	const JsonValue& samples = root["samples"];
	if (!samples.IsArray()) {
		return false;
	}
	out.samples.clear();
	out.samples.reserve(samples.Size());
	for (size_t i = 0; i < samples.Size(); ++i) {
		out.samples.push_back(static_cast<float>(samples[i].AsDouble(0.0)));
	}
	return true;
}
