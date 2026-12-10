#include "ShieldCatalog.h"

#include "CatalogFile.h"
#include <cmath>

using namespace ArcanaEngine;

namespace {
	constexpr const char* kTuningPath = "Resources/Json/Tuning/Shield.json";
	// 割合を百分率にする倍率
	constexpr float kPercentScale = 100.0f;
	constexpr const char* kComment = "20_Loadout.md §2 盾（左手）。maxHpAdd はプレハブの HP 上限に足す（飛行ユニットの補正の前）。"
		"damageCut は通常の被弾の軽減（0.2＝20%）、moveSpeedScale は移動速度の倍率。"
		"grip は左手に付けるモデルのずらし（model を空にすると描かない）。beam があればビームシールド（offset＝発生装置の位置、モデルのローカル）";

	// ビームの見た目の数値の欄（JSON のキーと BeamShieldAppearance のメンバ）
	struct BeamField { const char* key; float BeamShieldAppearance::* member; };
	constexpr BeamField kBeamFields[] = {
		{ "halfWidth", &BeamShieldAppearance::halfWidth }, { "halfHeight", &BeamShieldAppearance::halfHeight },
		{ "topY", &BeamShieldAppearance::topY }, { "shoulderY", &BeamShieldAppearance::shoulderY },
		{ "waistX", &BeamShieldAppearance::waistX }, { "waistY", &BeamShieldAppearance::waistY },
		{ "bottomY", &BeamShieldAppearance::bottomY },
		{ "edgeNoiseAmp", &BeamShieldAppearance::edgeNoiseAmp }, { "edgeNoiseFreq", &BeamShieldAppearance::edgeNoiseFreq },
		{ "edgeNoiseSpeed", &BeamShieldAppearance::edgeNoiseSpeed },
		{ "streakCount", &BeamShieldAppearance::streakCount }, { "streakSharpness", &BeamShieldAppearance::streakSharpness },
		{ "streakSpeed", &BeamShieldAppearance::streakSpeed }, { "streakIntensity", &BeamShieldAppearance::streakIntensity },
		{ "coreRadius", &BeamShieldAppearance::coreRadius }, { "coreAlpha", &BeamShieldAppearance::coreAlpha },
		{ "edgeWidth", &BeamShieldAppearance::edgeWidth }, { "edgeAlpha", &BeamShieldAppearance::edgeAlpha },
		{ "midAlpha", &BeamShieldAppearance::midAlpha },
		{ "innerScale", &BeamShieldAppearance::innerScale }, { "innerAlpha", &BeamShieldAppearance::innerAlpha },
		{ "intensity", &BeamShieldAppearance::intensity }, { "bloomScale", &BeamShieldAppearance::bloomScale },
		{ "flashIntensity", &BeamShieldAppearance::flashIntensity }, { "flashEdgeNoise", &BeamShieldAppearance::flashEdgeNoise },
		{ "flashDecay", &BeamShieldAppearance::flashDecay },
	};

	/// <summary>盾 1 つ分のキーと変数の一覧（JsonTuning::Reader / Writer に通す）。ビームはビームシールドだけ書く</summary>
	/// <param name="d">対象（読む時は書き換え可、書く時は const）</param>
	/// <param name="v">Reader か Writer</param>
	template <class Def, class Visitor>
	void VisitShield(Def& d, const Visitor& v) {
		v("id", d.id);
		v("displayName", d.displayName);
		v("description", d.description);
		v("maxHpAdd", d.maxHpAdd);
		v("damageCut", d.damageCut);
		v("moveSpeedScale", d.moveSpeedScale);
		v.Section("model", [&d](const auto& m) {
			m("dir", d.modelDir);
			m("file", d.modelFile);
			m("bone", d.bone);
		});
		v.Section("grip", [&d](const auto& g) {
			g("translate", d.gripTranslate);
			g("rotate", d.gripRotate);
			g("scale", d.gripScale);
		});
		if (v.IncludeIf(d.beam)) {
			v.Section("beam", [&d](const auto& b) {
				// 欄があればビームシールド
				if constexpr (Visitor::kIsReader) {
					d.beam = true;
				}
				b("offset", d.beamOffset);
				for (const BeamField& f : kBeamFields) {
					b(f.key, d.beamLook.*f.member);
				}
				b("color", d.beamLook.color);
				b("edgeColor", d.beamLook.edgeColor);
			});
		}
	}

	/// <summary>割合を符号付きの百分率の文字列にする（"+5%" / "-10%" / "±0%"）</summary>
	/// <param name="ratio">割合（0.05＝5%）</param>
	/// <returns>百分率の文字列</returns>
	std::string SignedPercent(float ratio) {
		const int pct = static_cast<int>(std::lround(ratio * kPercentScale));
		if (pct == 0) {
			return "±0%";
		}
		return (pct > 0 ? "+" : "") + std::to_string(pct) + "%";
	}
}

int ShieldDef::ReduceDamage(int damage) const {
	if (damage <= 0 || damageCut <= 0.0f) {
		return damage;
	}
	const int reduced = static_cast<int>(std::lround(static_cast<float>(damage) * (1.0f - damageCut)));
	return reduced < 1 ? 1 : reduced;
}

ShieldCatalog* ShieldCatalog::GetInstance() {
	static ShieldCatalog sInstance;
	return &sInstance;
}

ShieldCatalog::ShieldCatalog() {
	Load();
}

const ShieldDef* ShieldCatalog::GetDef(int index) const {
	if (index < 0 || index >= GetCount()) {
		return nullptr;
	}
	return &shields_[static_cast<size_t>(index)];
}

ShieldDef* ShieldCatalog::GetDefMutable(int index) {
	if (index < 0 || index >= GetCount()) {
		return nullptr;
	}
	return &shields_[static_cast<size_t>(index)];
}

const ShieldDef* ShieldCatalog::Find(const std::string& id) const {
	return GetDef(IndexOf(id));
}

int ShieldCatalog::IndexOf(const std::string& id) const {
	for (size_t i = 0; i < shields_.size(); ++i) {
		if (shields_[i].id == id) {
			return static_cast<int>(i);
		}
	}
	return -1;
}

std::vector<ShieldStatLine> ShieldCatalog::GetStatLines(const ShieldDef& def) {
	std::vector<ShieldStatLine> lines;
	lines.push_back({ "HP 上限", def.maxHpAdd == 0 ? "±0" : ((def.maxHpAdd > 0 ? "+" : "") + std::to_string(def.maxHpAdd)) });
	lines.push_back({ "被ダメージ軽減", std::to_string(static_cast<int>(std::lround(def.damageCut * kPercentScale))) + "%" });
	lines.push_back({ "移動速度", SignedPercent(def.moveSpeedScale - 1.0f) });
	return lines;
}

bool ShieldCatalog::Load() {
	return CatalogFile::Load(kTuningPath, "shields", shields_, defaultId_,
		[](ShieldDef& d, const JsonTuning::Reader& v) { VisitShield(d, v); });
}

bool ShieldCatalog::Save() const {
	return CatalogFile::Save(kTuningPath, kComment, "shields", shields_, defaultId_,
		[](const ShieldDef& d, const JsonTuning::Writer& v) { VisitShield(d, v); });
}
