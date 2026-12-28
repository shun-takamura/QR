#include "PacingTrack.h"
#include "Wave/WaveDef.h"
#include "Json/JsonValue.h"
#include "Json/JsonTuningIO.h"

#include <algorithm>
#include <cmath>

using namespace ArcanaEngine;

namespace {
	/// <summary>目標の曲線を作る時の点（秒と高さ）</summary>
	struct CurveAnchor {
		float sec = 0.0f;
		float value = 0.0f;
	};

	/// <summary>曲線の点の数（0 秒と totalSec の両端を含む）</summary>
	/// <param name="totalSec">曲線の長さ [秒]</param>
	/// <param name="stepSec">刻み [秒]</param>
	/// <returns>点の数（刻みが 0 以下なら 0）</returns>
	size_t SampleCount(float totalSec, float stepSec) {
		if (stepSec <= 0.0f || totalSec <= 0.0f) {
			return 0;
		}
		return static_cast<size_t>(std::floor(totalSec / stepSec)) + 1;
	}

	/// <summary>敵の種類の重さを引く（表に無ければ既定の重さ）</summary>
	/// <param name="settings">重さの表</param>
	/// <param name="enemyType">敵の種類</param>
	/// <returns>重さ</returns>
	float FindDensityWeight(const DensitySettings& settings, const std::string& enemyType) {
		for (const DensityWeight& w : settings.weights) {
			if (w.enemyType == enemyType) {
				return w.weight;
			}
		}
		return settings.defaultWeight;
	}

	/// <summary>前後 halfWidth 個の平均でならす（端は有るぶんだけで平均する）</summary>
	/// <param name="raw">ならす前</param>
	/// <param name="halfWidth">片側の点の数</param>
	/// <returns>ならした後</returns>
	std::vector<float> BoxSmooth(const std::vector<float>& raw, size_t halfWidth) {
		if (halfWidth == 0 || raw.empty()) {
			return raw;
		}
		// 累積和で 1 回ずつ足し引きする（点 × 幅の足し算をしない）
		std::vector<double> prefix(raw.size() + 1, 0.0);
		for (size_t i = 0; i < raw.size(); ++i) {
			prefix[i + 1] = prefix[i] + static_cast<double>(raw[i]);
		}
		std::vector<float> out(raw.size(), 0.0f);
		for (size_t i = 0; i < raw.size(); ++i) {
			const size_t lo = (i >= halfWidth) ? i - halfWidth : 0;
			const size_t hi = (std::min)(raw.size() - 1, i + halfWidth);
			const double sum = prefix[hi + 1] - prefix[lo];
			out[i] = static_cast<float>(sum / static_cast<double>(hi - lo + 1));
		}
		return out;
	}

	/// <summary>印から目標の曲線の点を作って秒の順に並べる</summary>
	/// <param name="markers">山と解放の印</param>
	/// <param name="peakScale">山の高さの倍率</param>
	/// <returns>秒の順の点</returns>
	std::vector<CurveAnchor> CollectAnchors(const PacingMarkers& markers, float peakScale) {
		std::vector<CurveAnchor> anchors;
		anchors.push_back({ 0.0f, markers.baseLevel });
		if (markers.hasHook) {
			anchors.push_back({ markers.hook.sec, (std::min)(1.0f, markers.hook.height * peakScale) });
		}
		for (const PacingPeak& p : markers.peaks) {
			anchors.push_back({ p.sec, (std::min)(1.0f, p.height * peakScale) });
		}
		for (const PacingRelease& r : markers.releases) {
			anchors.push_back({ r.sec, markers.releaseLevel });
			anchors.push_back({ (std::max)(r.sec, r.untilSec), markers.releaseLevel });
		}
		std::stable_sort(anchors.begin(), anchors.end(),
			[](const CurveAnchor& a, const CurveAnchor& b) { return a.sec < b.sec; });
		return anchors;
	}

	/// <summary>点を線でつないだ値を引く（最初より前は最初の値、最後より後は最後の値）</summary>
	/// <param name="anchors">秒の順の点（1 つ以上）</param>
	/// <param name="sec">引く秒</param>
	/// <returns>高さ</returns>
	float SampleAnchors(const std::vector<CurveAnchor>& anchors, float sec) {
		if (sec <= anchors.front().sec) {
			return anchors.front().value;
		}
		for (size_t i = 1; i < anchors.size(); ++i) {
			const CurveAnchor& a = anchors[i - 1];
			const CurveAnchor& b = anchors[i];
			if (sec > b.sec) {
				continue;
			}
			const float span = b.sec - a.sec;
			if (span <= 0.0f) {
				return b.value;
			}
			const float t = (sec - a.sec) / span;
			return a.value + (b.value - a.value) * t;
		}
		return anchors.back().value;
	}
}

namespace PacingTrack {

bool LoadMarkers(const std::string& path, PacingMarkers& out) {
	JsonValue loaded;
	if (!JsonTuning::LoadFile(path, loaded)) {
		return false;
	}
	const JsonValue& root = loaded;
	JsonTuning::Load(root, out);
	return true;
}

bool SaveMarkers(const std::string& path, const PacingMarkers& markers) {
	return JsonTuning::SaveFile(path, JsonTuning::Save(markers));
}

std::vector<PacingSectionMark> LoadSections(const std::string& path) {
	std::vector<PacingSectionMark> out;
	JsonValue loaded;
	if (!JsonTuning::LoadFile(path, loaded)) {
		return out;
	}
	const JsonValue& root = loaded;
	const JsonValue& sections = root["sections"];
	if (!sections.IsArray()) {
		return out;
	}
	for (size_t i = 0; i < sections.Size(); ++i) {
		const JsonValue& s = sections[i];
		if (!s.IsObject()) {
			continue;
		}
		PacingSectionMark mark;
		JsonTuning::ReadString(s, "name", mark.name);
		JsonTuning::ReadFloat(s, "startSec", mark.startSec);
		out.push_back(std::move(mark));
	}
	return out;
}

std::vector<float> BuildDensityCurve(const WaveDef& wave, const DensitySettings& settings, float totalSec, float stepSec) {
	const size_t count = SampleCount(totalSec, stepSec);
	std::vector<float> raw(count, 0.0f);
	if (count == 0) {
		return raw;
	}
	for (const WaveEntry& we : wave.entries) {
		const int enemies = we.positions.empty() ? we.count : static_cast<int>(we.positions.size());
		const float amount = static_cast<float>(enemies) * FindDensityWeight(settings, we.enemyType);
		if (amount == 0.0f) {
			continue;
		}
		const float endSec = (we.retreatSec > we.triggerSec) ? we.retreatSec : we.triggerSec + settings.defaultLifeSec;
		const size_t first = static_cast<size_t>((std::max)(0.0f, std::ceil(we.triggerSec / stepSec)));
		for (size_t i = first; i < count; ++i) {
			if (static_cast<float>(i) * stepSec >= endSec) {
				break;
			}
			raw[i] += amount;
		}
	}
	const size_t halfWidth = static_cast<size_t>((std::max)(0.0f, settings.smoothSec * 0.5f / stepSec));
	std::vector<float> smoothed = BoxSmooth(raw, halfWidth);
	if (settings.fullScale > 0.0f) {
		for (float& v : smoothed) {
			v /= settings.fullScale;
		}
	}
	return smoothed;
}

std::vector<float> BuildTargetCurve(const PacingMarkers& markers, float totalSec, float stepSec, float peakScale) {
	const size_t count = SampleCount(totalSec, stepSec);
	std::vector<float> out(count, 0.0f);
	const std::vector<CurveAnchor> anchors = CollectAnchors(markers, peakScale);
	for (size_t i = 0; i < count; ++i) {
		out[i] = SampleAnchors(anchors, static_cast<float>(i) * stepSec);
	}
	return out;
}

float SampleTarget(const PacingMarkers& markers, float sec, float peakScale) {
	return SampleAnchors(CollectAnchors(markers, peakScale), sec);
}

const PacingRelease* FindRelease(const PacingMarkers& markers, float sec) {
	for (const PacingRelease& r : markers.releases) {
		if (sec >= r.sec && sec < r.untilSec) {
			return &r;
		}
	}
	return nullptr;
}

const PacingZone* FindZone(const PacingMarkers& markers, float sec) {
	for (const PacingZone& z : markers.zones) {
		if (sec >= z.sec && sec < z.untilSec) {
			return &z;
		}
	}
	return nullptr;
}

float FindNextPeakSec(const PacingMarkers& markers, float sec) {
	float best = -1.0f;
	auto consider = [&best, sec](float peakSec) {
		if (peakSec > sec && (best < 0.0f || peakSec < best)) {
			best = peakSec;
		}
	};
	if (markers.hasHook) {
		consider(markers.hook.sec);
	}
	for (const PacingPeak& p : markers.peaks) {
		consider(p.sec);
	}
	return best;
}

} // namespace PacingTrack
