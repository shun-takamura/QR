#include "PacingDirector.h"
#include "Pacing/PacingTrack.h"
#include "RandomGenerator.h"

#include <algorithm>
#include <cmath>

using namespace ArcanaEngine;

namespace {
	// 段階の名前（DirectorPhase の順）
	constexpr const char* kPhaseNames[] = { "Build Up", "Sustain Peak", "Peak Fade", "Relax" };
	static_assert(sizeof(kPhaseNames) / sizeof(kPhaseNames[0]) == static_cast<size_t>(DirectorPhase::kCount),
		"kPhaseNames と DirectorPhase の数をそろえる");
	// 左右のくじで左を選ぶ割合
	constexpr float kMirrorChance = 0.5f;
	// 敵の量の倍率がこれ以下なら出さない
	constexpr float kNoSpawnRate = 0.0f;
	// 量の倍率を掛けた後の、同時に出しておく数の下限（倍率が 0 より大きい時）
	constexpr int kMinScaledAlive = 1;

	/// <summary>± range の一様な乱数</summary>
	/// <param name="range">幅（0 以下なら 0）</param>
	/// <returns>乱数</returns>
	float RandomSigned(float range) {
		if (range <= 0.0f) {
			return 0.0f;
		}
		return RandomGenerator::GetInstance()->NextFloat(-range, range);
	}

	/// <summary>同時に出しておく数の上限に量の倍率を掛ける</summary>
	/// <param name="maxAlive">元の上限</param>
	/// <param name="rate">量の倍率（0 より大きい）</param>
	/// <returns>上限</returns>
	int ScaledMaxAlive(int maxAlive, float rate) {
		return (std::max)(kMinScaledAlive, static_cast<int>(std::ceil(static_cast<float>(maxAlive) * rate)));
	}
}

void PacingDirector::Reset(float stageSec) {
	phase_ = DirectorPhase::kBuildUp;
	phaseElapsed_ = 0.0f;
	spawnTimer_ = 0.0f;
	inRelease_ = false;
	aliveCount_ = 0;
	spawnSecs_.clear();
	phaseLog_.clear();
	phaseLog_.push_back({ stageSec, phase_ });
}

void PacingDirector::OnSeek(float stageSec) {
	spawnSecs_.erase(std::remove_if(spawnSecs_.begin(), spawnSecs_.end(), [stageSec](float s) { return s > stageSec; }),
		spawnSecs_.end());
	phaseLog_.erase(std::remove_if(phaseLog_.begin(), phaseLog_.end(),
		[stageSec](const DirectorPhaseMark& m) { return m.sec > stageSec; }), phaseLog_.end());
	phase_ = DirectorPhase::kBuildUp;
	phaseElapsed_ = 0.0f;
	spawnTimer_ = 0.0f;
	inRelease_ = false;
	phaseLog_.push_back({ stageSec, phase_ });
}

const char* PacingDirector::GetPhaseName(DirectorPhase phase) {
	const size_t i = static_cast<size_t>(phase);
	return (i < static_cast<size_t>(DirectorPhase::kCount)) ? kPhaseNames[i] : "";
}

void PacingDirector::Update(const DirectorFrame& frame, const PacingMarkers& markers, const DirectorSettings& settings) {
	aliveCount_ = frame.aliveCount;
	target_ = PacingTrack::SampleTarget(markers, frame.stageSec, frame.peakScale);
	phaseElapsed_ += frame.dt;

	// 解放の区間は必ず Relax。出すのは enemyRate が 0 より大きい時の楽な群れだけ
	if (const PacingRelease* release = PacingTrack::FindRelease(markers, frame.stageSec)) {
		areaLabel_ = release->label;
		enemyRate_ = release->enemyRate;
		inRelease_ = true;
		ChangePhase(DirectorPhase::kRelax, frame.stageSec);
		if (settings.enabled && enemyRate_ > kNoSpawnRate) {
			TrySpawn(frame, settings, settings.spawnIntervalSec / enemyRate_, ScaledMaxAlive(settings.maxAlive, enemyRate_));
		}
		return;
	}
	// 解放を抜けたら次の山へ向けて上げ直す
	if (inRelease_) {
		inRelease_ = false;
		ChangePhase(DirectorPhase::kBuildUp, frame.stageSec);
	}
	const PacingZone* zone = PacingTrack::FindZone(markers, frame.stageSec);
	areaLabel_ = zone ? zone->label : std::string();
	enemyRate_ = zone ? zone->enemyRate : 1.0f;

	if (!settings.enabled) {
		return;
	}
	UpdatePhase(frame, markers, settings);
	if (enemyRate_ <= kNoSpawnRate) {
		return;
	}
	const int maxAlive = ScaledMaxAlive(settings.maxAlive, enemyRate_);
	if (phase_ == DirectorPhase::kBuildUp) {
		TrySpawn(frame, settings, settings.spawnIntervalSec / enemyRate_, maxAlive);
	} else if (phase_ == DirectorPhase::kSustainPeak) {
		TrySpawn(frame, settings, settings.spawnIntervalSec * settings.sustainIntervalRate / enemyRate_, maxAlive);
	}
}

void PacingDirector::ChangePhase(DirectorPhase next, float stageSec) {
	if (phase_ == next) {
		return;
	}
	phase_ = next;
	phaseElapsed_ = 0.0f;
	phaseLog_.push_back({ stageSec, phase_ });
}

void PacingDirector::UpdatePhase(const DirectorFrame& frame, const PacingMarkers& markers, const DirectorSettings& settings) {
	switch (phase_) {
	case DirectorPhase::kBuildUp:
		if (frame.tension >= target_ - settings.reachMargin) {
			ChangePhase(DirectorPhase::kSustainPeak, frame.stageSec);
		}
		break;
	case DirectorPhase::kSustainPeak:
		if (phaseElapsed_ >= settings.sustainSec) {
			ChangePhase(DirectorPhase::kPeakFade, frame.stageSec);
		}
		break;
	case DirectorPhase::kPeakFade:
		if (frame.tension <= target_ * settings.fadeRatio || phaseElapsed_ >= settings.fadeMaxSec) {
			ChangePhase(DirectorPhase::kRelax, frame.stageSec);
		}
		break;
	case DirectorPhase::kRelax: {
		const float nextPeakSec = PacingTrack::FindNextPeakSec(markers, frame.stageSec);
		const bool peakNear = nextPeakSec >= 0.0f && nextPeakSec - frame.stageSec <= settings.peakLeadSec;
		if (phaseElapsed_ >= settings.relaxSec || peakNear) {
			ChangePhase(DirectorPhase::kBuildUp, frame.stageSec);
		}
		break;
	}
	default:
		break;
	}
}

void PacingDirector::TrySpawn(const DirectorFrame& frame, const DirectorSettings& settings, float intervalSec, int maxAlive) {
	spawnTimer_ += frame.dt;
	if (spawnTimer_ < intervalSec) {
		return;
	}
	// 上限に達している間は時間を貯めず、空いたらすぐ出す
	spawnTimer_ = intervalSec;
	if (aliveCount_ >= maxAlive || !frame.spawn) {
		return;
	}
	const DirectorEnemyEntry* entry = PickEntry(settings);
	if (!entry) {
		return;
	}
	if (frame.spawn(entry->prefab, MakeSpawnParams(*entry, settings))) {
		spawnSecs_.push_back(frame.stageSec);
		++aliveCount_;
		spawnTimer_ = 0.0f;
	}
}

const DirectorEnemyEntry* PacingDirector::PickEntry(const DirectorSettings& settings) {
	float total = 0.0f;
	for (const DirectorEnemyEntry& e : settings.enemies) {
		total += (std::max)(0.0f, e.weight);
	}
	if (total <= 0.0f) {
		return nullptr;
	}
	float pick = RandomGenerator::GetInstance()->NextFloat(0.0f, total);
	const DirectorEnemyEntry* last = nullptr;
	for (const DirectorEnemyEntry& e : settings.enemies) {
		if (e.weight <= 0.0f) {
			continue;
		}
		last = &e;
		if (pick < e.weight) {
			return &e;
		}
		pick -= e.weight;
	}
	// 小数の誤差で最後まで来た時は最後の行
	return last;
}

OffscreenApproachParams PacingDirector::MakeSpawnParams(const DirectorEnemyEntry& entry, const DirectorSettings& settings) {
	OffscreenApproachParams p = entry.approach;
	if (entry.mirrorRandom && RandomGenerator::GetInstance()->NextFloat01() < kMirrorChance) {
		p.startOffset.x = -p.startOffset.x;
		p.nearOffset.x = -p.nearOffset.x;
	}
	p.startOffset.x += RandomSigned(entry.jitter.x);
	p.startOffset.y += RandomSigned(entry.jitter.y);
	p.startOffset.z += RandomSigned(entry.jitter.z);
	p.nearOffset.x += RandomSigned(entry.jitter.x);
	p.nearOffset.y += RandomSigned(entry.jitter.y);
	p.nearOffset.z += RandomSigned(entry.jitter.z);
	// 敵をカメラと自機の間に置かない（自機はカメラの z=12）
	p.startOffset.z = (std::max)(p.startOffset.z, settings.minNearDepth);
	p.nearOffset.z = (std::max)(p.nearOffset.z, settings.minNearDepth);
	return p;
}
