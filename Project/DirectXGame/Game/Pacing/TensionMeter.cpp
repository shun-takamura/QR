#include "TensionMeter.h"
#include "EnumNameTable.h"
#include "Json/JsonValue.h"
#include "Json/JsonTuningIO.h"

#include <algorithm>

#ifdef _DEBUG
#include "imgui.h"
#endif

using namespace ArcanaEngine;

template <class Self, class Visitor>
void TensionMeter::VisitTuning(Self& self, const Visitor& v) {
	v.Enum("activeWeightSet", self.activeSet_, kTensionWeightSetNames);
	v.Section("weightSets", [&self](const auto& sets) {
		for (std::size_t i = 0; i < self.weightSets_.size(); ++i) {
			sets.Section(kTensionWeightSetNames[i], [&self, i](const auto& w) { self.weightSets_[i].Visit(w); });
		}
	});
	v.Section("settings", [&self](const auto& s) { self.settings_.Visit(s); });
}

void TensionMeter::Reset() {
	value_ = 0.0f;
	pendingGain_ = 0.0f;
	sinceRiseSec_ = 0.0f;
	prevHP_ = -1;
	engaged_ = false;
}

void TensionMeter::OnKill(float distance) {
	pendingGain_ += ActiveWeights().kill * KillDistanceRate(distance);
}

void TensionMeter::OnJustDodge() {
	pendingGain_ += ActiveWeights().justDodge;
}

void TensionMeter::Update(float dt, const TensionFrameInput& input) {
	const TensionWeights& w = ActiveWeights();
	// 出来事で上がる量（撃破・ジャスト回避・被弾・瀕死）。これが正なら「上がった」として下げ始めを遅らせる
	float eventGain = pendingGain_;
	pendingGain_ = 0.0f;

	// 被弾（HP が前のフレームより減った量。回復で増えた時は数えない）と瀕死
	if (input.maxHP > 0) {
		if (prevHP_ >= 0 && input.currentHP < prevHP_) {
			eventGain += w.damage * static_cast<float>(prevHP_ - input.currentHP) / static_cast<float>(input.maxHP);
		}
		prevHP_ = input.currentHP;
		const float hpRatio = static_cast<float>(input.currentHP) / static_cast<float>(input.maxHP);
		if (input.currentHP > 0 && hpRatio <= settings_.lowHpRatio) {
			eventGain += w.lowHpPerSec * dt;
		}
	}

	// 画面内の敵と敵弾（毎フレーム少しずつ上がる分。「上がった」には数えない。数えると交戦していなくても下がらなくなる）
	const int enemies = (std::min)(input.enemiesOnScreen, settings_.onScreenCap);
	const int bullets = (std::min)(input.bulletsOnScreen, settings_.onScreenCap);
	const float presenceGain = (w.enemyOnScreenPerSec * static_cast<float>(enemies)
		+ w.bulletOnScreenPerSec * static_cast<float>(bullets)) * dt;
	engaged_ = input.enemiesOnScreen >= settings_.engageEnemyCount || input.bulletsOnScreen >= settings_.engageBulletCount;

	if (eventGain > 0.0f) {
		sinceRiseSec_ = 0.0f;
	} else {
		sinceRiseSec_ += dt;
	}

	value_ += eventGain + presenceGain;
	if (!engaged_ && sinceRiseSec_ >= settings_.decayDelaySec) {
		value_ -= settings_.decayPerSec * dt;
	}
	value_ = std::clamp(value_, 0.0f, 1.0f);
}

const char* TensionMeter::GetActiveSetName() const {
	return EnumNameTable::ToName(kTensionWeightSetNames, activeSet_);
}

float TensionMeter::KillDistanceRate(float distance) const {
	const float range = settings_.killFarDistance - settings_.killNearDistance;
	if (range <= 0.0f) {
		return distance <= settings_.killNearDistance ? 1.0f : settings_.killFarRate;
	}
	const float t = std::clamp((distance - settings_.killNearDistance) / range, 0.0f, 1.0f);
	return 1.0f + (settings_.killFarRate - 1.0f) * t;
}

void TensionMeter::LoadTuning(const JsonValue& json) {
	if (!json.IsObject()) {
		return;
	}
	VisitTuning(*this, JsonTuning::Reader(json));
}

void TensionMeter::SaveTuning(JsonValue& json) const {
	if (!json.IsObject()) {
		json = JsonValue::MakeObject();
	}
	// Visit の欄は書き換え用の参照を取るので、写しに通す
	TensionMeter copy = *this;
	VisitTuning(copy, JsonTuning::Writer(json));
}

bool TensionMeter::OnImGui() {
	bool changed = false;
#ifdef _DEBUG
	int set = static_cast<int>(activeSet_);
	if (ImGui::Combo("重みの組", &set, kTensionWeightSetNames, static_cast<int>(std::size(kTensionWeightSetNames)))) {
		activeSet_ = static_cast<TensionWeightSet>(set);
		changed = true;
	}
	TensionWeights& w = weightSets_[static_cast<std::size_t>(activeSet_)];
	auto drag = [&changed](const char* label, float& v, float speed, float maxValue) {
		ImGui::DragFloat(label, &v, speed, 0.0f, maxValue, "%.3f");
		changed |= ImGui::IsItemDeactivatedAfterEdit();
	};
	ImGui::SeparatorText("重み（今の組）");
	drag("被弾（最大HP比 ×）", w.damage, 0.01f, 10.0f);
	drag("瀕死 /秒", w.lowHpPerSec, 0.005f, 2.0f);
	drag("撃破 1 体", w.kill, 0.001f, 1.0f);
	drag("ジャスト回避", w.justDodge, 0.001f, 1.0f);
	drag("画面内の敵 /体/秒", w.enemyOnScreenPerSec, 0.001f, 1.0f);
	drag("画面内の敵弾 /発/秒", w.bulletOnScreenPerSec, 0.001f, 1.0f);

	ImGui::SeparatorText("共通");
	drag("下がる速さ /秒", settings_.decayPerSec, 0.005f, 2.0f);
	drag("下げ始めるまで [秒]", settings_.decayDelaySec, 0.05f, 30.0f);
	ImGui::DragInt("交戦：敵の数", &settings_.engageEnemyCount, 0.1f, 1, 50);
	changed |= ImGui::IsItemDeactivatedAfterEdit();
	ImGui::DragInt("交戦：敵弾の数", &settings_.engageBulletCount, 0.1f, 1, 100);
	changed |= ImGui::IsItemDeactivatedAfterEdit();
	ImGui::DragInt("画面内の数の上限", &settings_.onScreenCap, 0.1f, 1, 100);
	changed |= ImGui::IsItemDeactivatedAfterEdit();
	drag("瀕死の HP 割合", settings_.lowHpRatio, 0.01f, 1.0f);
	drag("撃破：近い [m]", settings_.killNearDistance, 0.5f, 500.0f);
	drag("撃破：遠い [m]", settings_.killFarDistance, 0.5f, 500.0f);
	drag("撃破：遠い時の倍率", settings_.killFarRate, 0.01f, 1.0f);
#endif
	return changed;
}
