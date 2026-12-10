#include "MainWeaponCatalog.h"

#include "CatalogFile.h"

using namespace ArcanaEngine;

namespace {
	constexpr const char* kTuningPath = "Resources/Json/Tuning/MainWeapon.json";
	constexpr const char* kComment = "20_Loadout.md §1 メイン武器（右手）。attackBonus はプレハブの攻撃力に足す（射撃・近接で分けない）。秒は実時間。"
		"normal＝通常弾、charge＝チャージ弾（1・2 段目とも）の倍率。sizeScale は弾の当たり判定と見た目の両方。"
		"grip は右手に付けるモデルのずらし（model を空にするとプレハブの weapon のまま）。"
		"blade は近接のときだけ出すビームの刃（offset / rotate / scale はモデルのローカル、銃口が +Z。刃は +Z へ伸び、幅は Y）。"
		"price は購入を入れるときのための予約（今は使わない）";

	// 刃の見た目の数値の欄（JSON のキーと BeamBladeAppearance のメンバ）
	struct BladeField { const char* key; float BeamBladeAppearance::* member; };
	constexpr BladeField kBladeFields[] = {
		{ "length", &BeamBladeAppearance::length }, { "halfWidth", &BeamBladeAppearance::halfWidth },
		{ "halfThickness", &BeamBladeAppearance::halfThickness }, { "baseWidth", &BeamBladeAppearance::baseWidth },
		{ "tipLength", &BeamBladeAppearance::tipLength }, { "tipOffset", &BeamBladeAppearance::tipOffset },
		{ "ridgeOffset", &BeamBladeAppearance::ridgeOffset }, { "backAnchor", &BeamBladeAppearance::backAnchor },
		{ "intensity", &BeamBladeAppearance::intensity }, { "bodyAlpha", &BeamBladeAppearance::bodyAlpha },
		{ "edgeAlpha", &BeamBladeAppearance::edgeAlpha }, { "edgeSharpness", &BeamBladeAppearance::edgeSharpness },
		{ "fresnelPower", &BeamBladeAppearance::fresnelPower }, { "fresnelStrength", &BeamBladeAppearance::fresnelStrength },
		{ "bloomScale", &BeamBladeAppearance::bloomScale },
		{ "extendTime", &BeamBladeAppearance::extendTime }, { "retractTime", &BeamBladeAppearance::retractTime },
	};

	/// <summary>弾 1 種類の倍率のキーと変数の一覧（JsonTuning::Reader / Writer に通す）</summary>
	/// <param name="shot">対象（読む時は書き換え可、書く時は const）</param>
	/// <param name="v">Reader か Writer</param>
	template <class Shot, class Visitor>
	void VisitShot(Shot& shot, const Visitor& v) {
		v("speedScale", shot.speedScale);
		v("sizeScale", shot.sizeScale);
		v("homingScale", shot.homingScale);
	}

	/// <summary>武器 1 つ分のキーと変数の一覧（JsonTuning::Reader / Writer に通す）。刃は持つ武器だけ書く</summary>
	/// <param name="d">対象（読む時は書き換え可、書く時は const）</param>
	/// <param name="v">Reader か Writer</param>
	template <class Def, class Visitor>
	void VisitWeapon(Def& d, const Visitor& v) {
		v("id", d.id);
		v("displayName", d.displayName);
		v("description", d.description);
		v("attackBonus", d.attackBonus);
		v("fireRate", d.fireRate);
		v("chargeStage1Time", d.chargeStage1Time);
		v("chargeStage2Time", d.chargeStage2Time);
		v.Section("normal", [&d](const auto& shot) { VisitShot(d.normal, shot); });
		v.Section("charge", [&d](const auto& shot) { VisitShot(d.charge, shot); });
		v.Section("model", [&d](const auto& m) {
			m("dir", d.modelDir);
			m("file", d.modelFile);
		});
		v.Section("grip", [&d](const auto& g) {
			g("translate", d.gripTranslate);
			g("rotate", d.gripRotate);
			g("scale", d.gripScale);
		});
		v.Section("muzzle", [&d](const auto& mz) { mz("offset", d.muzzleOffset); });
		if (v.IncludeIf(d.blade)) {
			v.Section("blade", [&d](const auto& b) {
				// 欄があれば刃を持つ武器
				if constexpr (Visitor::kIsReader) {
					d.blade = true;
				}
				b("offset", d.bladeOffset);
				b("rotate", d.bladeRotate);
				b("scale", d.bladeScale);
				for (const BladeField& f : kBladeFields) {
					b(f.key, d.bladeLook.*f.member);
				}
				b("coreColor", d.bladeLook.coreColor);
				b("edgeColor", d.bladeLook.edgeColor);
			});
		}
		v("price", d.price);
	}
}

MainWeaponCatalog* MainWeaponCatalog::GetInstance() {
	static MainWeaponCatalog sInstance;
	return &sInstance;
}

MainWeaponCatalog::MainWeaponCatalog() {
	Load();
}

const MainWeaponDef* MainWeaponCatalog::GetDef(int index) const {
	if (index < 0 || index >= GetCount()) {
		return nullptr;
	}
	return &weapons_[static_cast<size_t>(index)];
}

MainWeaponDef* MainWeaponCatalog::GetDefMutable(int index) {
	if (index < 0 || index >= GetCount()) {
		return nullptr;
	}
	return &weapons_[static_cast<size_t>(index)];
}

const MainWeaponDef* MainWeaponCatalog::Find(const std::string& id) const {
	return GetDef(IndexOf(id));
}

int MainWeaponCatalog::IndexOf(const std::string& id) const {
	for (size_t i = 0; i < weapons_.size(); ++i) {
		if (weapons_[i].id == id) {
			return static_cast<int>(i);
		}
	}
	return -1;
}

bool MainWeaponCatalog::Load() {
	return CatalogFile::Load(kTuningPath, "weapons", weapons_, defaultId_,
		[](MainWeaponDef& d, const JsonTuning::Reader& v) { VisitWeapon(d, v); });
}

bool MainWeaponCatalog::Save() const {
	return CatalogFile::Save(kTuningPath, kComment, "weapons", weapons_, defaultId_,
		[](const MainWeaponDef& d, const JsonTuning::Writer& v) { VisitWeapon(d, v); });
}
