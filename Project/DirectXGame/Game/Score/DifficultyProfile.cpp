#include "DifficultyProfile.h"

#include "EtherState.h"
#include "Json/JsonValue.h"
#include "Json/JsonTuningIO.h"
#include <algorithm>
#include <cmath>
#include <string>

#ifdef _DEBUG
#include "imgui.h"
#endif

using namespace ArcanaEngine;

namespace {
	constexpr const char* kTuningPath = "Resources/Json/Tuning/DifficultyProfile.json";
	// これより狭い純度の区間は端の倍率をそのまま使う
	constexpr float kMinPurityRange = 1e-4f;
	// 倍率を決める純度の点の数（I・V・IX）
	constexpr int kCurvePointCount = 3;

	/// <summary>I・V・IX の倍率のキーと変数の一覧（JsonTuning::Reader / Writer に通す）</summary>
	/// <param name="v">Reader か Writer</param>
	/// <param name="key">項目のキー</param>
	/// <param name="c">倍率（読む時は書き換え可、書く時は const）</param>
	template <class Visitor, class CurveT>
	void VisitCurve(const Visitor& v, const char* key, CurveT& c) {
		v.Section(key, [&c](const auto& node) {
			node("I", c.atMin);
			node("V", c.atMid);
			node("IX", c.atMax);
		});
	}
}

DifficultyProfile::DifficultyProfile(const EtherState* etherState) : etherState_(etherState) {
	LoadTuning();
}

int DifficultyProfile::ScaleInt(int base, float scale) {
	if (base <= 0) {
		return base;
	}
	return (std::max)(static_cast<int>(std::lround(static_cast<float>(base) * scale)), 1);
}

float DifficultyProfile::Evaluate(const Curve& c) const {
	return EvaluateAt(c, etherState_->GetDifficulty());
}

float DifficultyProfile::EvaluateAt(const Curve& c, float purity) const {
	const EtherState* ether = etherState_;
	const float lo = ether->GetDifficultyMin();
	const float hi = ether->GetDifficultyMax();
	const float mid = std::clamp(midPurity_, lo, hi);
	const float p = std::clamp(purity, lo, hi);
	if (p <= mid) {
		const float t = (mid - lo) > kMinPurityRange ? (p - lo) / (mid - lo) : 1.0f;
		return c.atMin + (c.atMid - c.atMin) * t;
	}
	const float t = (hi - mid) > kMinPurityRange ? (p - mid) / (hi - mid) : 0.0f;
	return c.atMid + (c.atMax - c.atMid) * t;
}

template <class Self, class Visitor>
void DifficultyProfile::VisitTuning(Self& self, const Visitor& v) {
	if constexpr (!Visitor::kIsReader) {
		v.Json()["_comment"] = JsonValue(std::string("19_GameOverAndDifficulty.md §5。純度 I・V・IX のときの倍率（間は直線）。純度は EtherState。shootInterval・bossCooldown は小さいほど速い。bombFuse（爆発までの時間）・bossRecover（ボスの硬直）・reflectAssist（打ち返しの寄せ）は小さいほど難しい。peakHeight は Director が追う山の高さ（位置は変えない）。純度で変えるのは振幅だけ（34_DifficultyRoles.md §2）"));
	}
	v("midPurity", self.midPurity_);
	VisitCurve(v, "enemyHp", self.enemyHp_);
	VisitCurve(v, "bossHp", self.bossHp_);
	VisitCurve(v, "damage", self.damage_);
	VisitCurve(v, "shootInterval", self.shootInterval_);
	VisitCurve(v, "bossCooldown", self.bossCooldown_);
	VisitCurve(v, "bombFuse", self.bombFuse_);
	VisitCurve(v, "bossRecover", self.bossRecover_);
	VisitCurve(v, "reflectAssist", self.reflectAssist_);
	VisitCurve(v, "peakHeight", self.peakHeight_);
}

bool DifficultyProfile::LoadTuning() {
	JsonValue root;
	if (!JsonTuning::LoadFile(kTuningPath, root)) {
		return false;
	}
	VisitTuning(*this, JsonTuning::Reader(root));
	return true;
}

void DifficultyProfile::SaveTuning() const {
	JsonValue root = JsonValue::MakeObject();
	VisitTuning(*this, JsonTuning::Writer(root));
	JsonTuning::SaveFile(kTuningPath, root);
}

void DifficultyProfile::OnImGui() {
#ifdef _DEBUG
	// 純度そのものは Ether State の「Place Bet」で変える。体力・射撃の間隔はその後にスポーンした敵から効く
	const float purity = etherState_->GetDifficulty();
	ImGui::Text("Purity %.1f  ->  EnemyHP x%.2f  BossHP x%.2f  Damage x%.2f", purity,
		GetEnemyHpScale(), GetBossHpScale(), GetDamageScale());
	ImGui::Text("ShootInterval x%.2f  BossCooldown x%.2f  Reward x%.2f (G7)",
		GetShootIntervalScale(), GetBossCooldownScale(), GetRewardScale());
		ImGui::Text("BombFuse x%.2f  BossRecover x%.2f  ReflectAssist x%.2f  PeakHeight x%.2f",
			GetBombFuseScale(), GetBossRecoverScale(), GetReflectAssistScale(), GetPeakHeightScale());
	ImGui::SeparatorText("I / V / IX");
	ImGui::DragFloat("V Purity##Difficulty", &midPurity_, 0.1f, 1.0f, 9.0f, "%.1f");
	auto curve = [](const char* label, Curve& c) {
		float v[kCurvePointCount] = { c.atMin, c.atMid, c.atMax };
		if (ImGui::DragFloat3(label, v, 0.01f, 0.05f, 10.0f, "%.2f")) {
			c.atMin = v[0]; c.atMid = v[1]; c.atMax = v[2];
		}
	};
	curve("Enemy HP##Difficulty", enemyHp_);
	curve("Boss HP##Difficulty", bossHp_);
	curve("Damage##Difficulty", damage_);
	curve("Shoot Interval##Difficulty", shootInterval_);
	curve("Boss Cooldown##Difficulty", bossCooldown_);
	curve("Bomb Fuse##Difficulty", bombFuse_);
	curve("Boss Recover##Difficulty", bossRecover_);
	curve("Reflect Assist##Difficulty", reflectAssist_);
	curve("Peak Height##Difficulty", peakHeight_);
	if (ImGui::Button("Save##DifficultyProfile")) {
		SaveTuning();
	}
	ImGui::SameLine();
	if (ImGui::Button("Reload##DifficultyProfile")) {
		LoadTuning();
	}
	ImGui::SameLine();
	ImGui::TextDisabled("%s", kTuningPath);
#endif
}
