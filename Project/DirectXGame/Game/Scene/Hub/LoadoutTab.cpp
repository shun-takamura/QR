#include "LoadoutTab.h"
#include "FlightUnit/FlightUnitPart.h"
#include "Score/MainWeaponCatalog.h"
#include "Score/ShieldCatalog.h"
#include "Score/CraftingCatalog.h"
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <string_view>

using namespace ArcanaEngine;

using LoadoutUi::Format;
using LoadoutUi::kPercentScale;

namespace {
	// Format で作る文字列の最大の長さ [バイト]
	constexpr std::size_t kFormatBufferSize = 128;
	// 倍率が 1 からこれ以上離れていれば補正として出す
	constexpr float kScaleEpsilon = 1e-4f;
	// 段階の無い物（初期の羽根）が見る作成の欄の段階
	constexpr int kBaseLevel = 1;

	// 飛行ユニットの技のキーの名前に続ける文
	constexpr const char* kSkillLabelSuffix = " の技";
	constexpr const char* kSkillNoneSuffix = " の技なし";
	constexpr const char* kSkillNameSeparator = "：";
	// 説明文（Hub.json）に書かれた技のキー。表示のときに今の機器のキーの名前へ置き換える
	constexpr const char* kSkillKeyInText = "RB";

	/// <summary>文字列の中の from をすべて to に置き換える</summary>
	/// <param name="text">元の文字列</param>
	/// <param name="from">探す文字列</param>
	/// <param name="to">置き換える文字列</param>
	/// <returns>置き換えた文字列</returns>
	std::string ReplaceAll(std::string text, std::string_view from, const std::string& to) {
		if (from.empty()) {
			return text;
		}
		std::size_t pos = 0;
		while ((pos = text.find(from, pos)) != std::string::npos) {
			text.replace(pos, from.size(), to);
			pos += to.size();
		}
		return text;
	}

	/// <summary>割合を符号付きの百分率の文字列にする（0 は ±0%）</summary>
	/// <param name="ratio">割合（0.1 で +10%）</param>
	/// <returns>例：+10%</returns>
	std::string SignedPercent(float ratio) {
		const int p = static_cast<int>(std::lround(ratio * kPercentScale));
		if (p == 0) {
			return "±0%";
		}
		return Format("%+d%%", p);
	}

	/// <summary>飛行ユニットの表示の文字を引く</summary>
	/// <param name="view">読むもの</param>
	/// <param name="index">一覧の番号</param>
	/// <returns>表示の文字。無ければ nullptr</returns>
	const LoadoutUnitText* FindUnitText(const LoadoutTabView& view, int index) {
		if (!view.unitTexts || index < 0 || index >= static_cast<int>(view.unitTexts->size())) {
			return nullptr;
		}
		return &(*view.unitTexts)[static_cast<std::size_t>(index)];
	}
}

std::string LoadoutUi::Format(const char* format, ...) {
	char buffer[kFormatBufferSize];
	va_list args;
	va_start(args, format);
	std::vsnprintf(buffer, sizeof(buffer), format, args);
	va_end(args);
	return buffer;
}

//==================== メイン武器 ====================

MainWeaponTab::MainWeaponTab()
	: LoadoutTab("メイン武器", "MAIN WEAPON", "メイン武器を選択します。") {}

int MainWeaponTab::GetCount() const {
	return MainWeaponCatalog::GetInstance()->GetCount();
}

int MainWeaponTab::GetEquippedIndex(const LoadoutState& loadout) const {
	return MainWeaponCatalog::GetInstance()->IndexOf(loadout.GetMainWeaponId());
}

std::string MainWeaponTab::GetName(int index, [[maybe_unused]] const LoadoutTabView& view) const {
	const MainWeaponDef* d = MainWeaponCatalog::GetInstance()->GetDef(index);
	return d ? d->displayName : std::string();
}

std::string MainWeaponTab::GetSummary(int index, [[maybe_unused]] const LoadoutTabView& view) const {
	const MainWeaponDef* d = MainWeaponCatalog::GetInstance()->GetDef(index);
	if (!d) {
		return std::string();
	}
	return Format("攻撃力 %+d   チャージ %.1f / %.1f 秒", d->attackBonus, d->chargeStage1Time, d->chargeStage2Time);
}

std::vector<LoadoutStatLine> MainWeaponTab::GetStats(int index, [[maybe_unused]] const LoadoutTabView& view) const {
	std::vector<LoadoutStatLine> lines;
	if (const MainWeaponDef* d = MainWeaponCatalog::GetInstance()->GetDef(index)) {
		lines.push_back({ "攻撃力", Format("%+d", d->attackBonus) });
		lines.push_back({ "チャージ 1 段目", Format("%.1f 秒", d->chargeStage1Time) });
		lines.push_back({ "チャージ 2 段目", Format("%.1f 秒", d->chargeStage2Time) });
	}
	return lines;
}

std::string MainWeaponTab::GetDescription(int index, [[maybe_unused]] const LoadoutTabView& view) const {
	const MainWeaponDef* d = MainWeaponCatalog::GetInstance()->GetDef(index);
	return d ? d->description : std::string();
}

bool MainWeaponTab::Equip(int index, LoadoutState& loadout) const {
	const MainWeaponDef* d = MainWeaponCatalog::GetInstance()->GetDef(index);
	if (!d) {
		return false;
	}
	loadout.SetMainWeaponId(d->id);
	return true;
}

const CraftCost* MainWeaponTab::FindCost(int index, [[maybe_unused]] const LoadoutState& loadout, int& level) const {
	level = kBaseLevel;
	const MainWeaponDef* d = MainWeaponCatalog::GetInstance()->GetDef(index);
	return d ? CraftingCatalog::GetInstance()->FindMainWeapon(d->id) : nullptr;
}

void MainWeaponTab::ApplyPreview(int index, LoadoutPreview& preview) const {
	preview.weapon = MainWeaponCatalog::GetInstance()->GetDef(index);
}

//==================== 盾 ====================

ShieldTab::ShieldTab()
	: LoadoutTab("盾", "SHIELD", "盾を選択します。") {}

int ShieldTab::GetCount() const {
	return ShieldCatalog::GetInstance()->GetCount();
}

int ShieldTab::GetEquippedIndex(const LoadoutState& loadout) const {
	return ShieldCatalog::GetInstance()->IndexOf(loadout.GetShieldId());
}

std::string ShieldTab::GetName(int index, [[maybe_unused]] const LoadoutTabView& view) const {
	const ShieldDef* d = ShieldCatalog::GetInstance()->GetDef(index);
	return d ? d->displayName : std::string();
}

std::string ShieldTab::GetSummary(int index, [[maybe_unused]] const LoadoutTabView& view) const {
	const ShieldDef* d = ShieldCatalog::GetInstance()->GetDef(index);
	if (!d) {
		return std::string();
	}
	return Format("HP 上限 %+d   軽減 %d%%", d->maxHpAdd, static_cast<int>(std::lround(d->damageCut * kPercentScale)));
}

std::vector<LoadoutStatLine> ShieldTab::GetStats(int index, [[maybe_unused]] const LoadoutTabView& view) const {
	std::vector<LoadoutStatLine> lines;
	if (const ShieldDef* d = ShieldCatalog::GetInstance()->GetDef(index)) {
		for (const ShieldStatLine& l : ShieldCatalog::GetStatLines(*d)) {
			lines.push_back({ l.label, l.value });
		}
	}
	return lines;
}

std::string ShieldTab::GetDescription(int index, [[maybe_unused]] const LoadoutTabView& view) const {
	const ShieldDef* d = ShieldCatalog::GetInstance()->GetDef(index);
	return d ? d->description : std::string();
}

bool ShieldTab::Equip(int index, LoadoutState& loadout) const {
	const ShieldDef* d = ShieldCatalog::GetInstance()->GetDef(index);
	if (!d) {
		return false;
	}
	loadout.SetShieldId(d->id);
	return true;
}

const CraftCost* ShieldTab::FindCost(int index, [[maybe_unused]] const LoadoutState& loadout, int& level) const {
	level = kBaseLevel;
	const ShieldDef* d = ShieldCatalog::GetInstance()->GetDef(index);
	return d ? CraftingCatalog::GetInstance()->FindShield(d->id) : nullptr;
}

void ShieldTab::ApplyPreview(int index, LoadoutPreview& preview) const {
	preview.shield = ShieldCatalog::GetInstance()->GetDef(index);
}

//==================== 飛行ユニット ====================

FlightUnitTab::FlightUnitTab()
	: LoadoutTab("飛行ユニット", "FLIGHT UNIT", "飛行ユニットを選択します。") {}

int FlightUnitTab::GetCount() const {
	return static_cast<int>(FlightUnitKind::kCount);
}

int FlightUnitTab::GetEquippedIndex(const LoadoutState& loadout) const {
	return static_cast<int>(loadout.GetFlightUnit());
}

std::string FlightUnitTab::GetName(int index, const LoadoutTabView& view) const {
	const LoadoutUnitText* text = FindUnitText(view, index);
	return text ? text->name : std::string();
}

std::string FlightUnitTab::GetSummary(int index, const LoadoutTabView& view) const {
	const LoadoutUnitText* text = FindUnitText(view, index);
	if (!text) {
		return std::string();
	}
	if (text->skillName.empty()) {
		return view.skillKeyName + kSkillNoneSuffix;
	}
	return view.skillKeyName + kSkillNameSeparator + text->skillName;
}

std::vector<LoadoutStatLine> FlightUnitTab::GetStats(int index, const LoadoutTabView& view) const {
	std::vector<LoadoutStatLine> lines;
	const FlightUnitKind kind = KindAt(index);
	const FlightUnitSkill* skill = view.unit ? view.unit->GetSkill(kind) : nullptr;
	const LoadoutUnitText* text = FindUnitText(view, index);
	if (kind == FlightUnitKind::kWings || !skill || !text || !view.loadout) {
		lines.push_back({ view.skillKeyName + kSkillLabelSuffix, "なし" });
		return lines;
	}
	lines.push_back({ "段階", Format("Lv %d / %d", view.loadout->GetFlightUnitLevel(kind), LoadoutState::kMaxFlightUnitLevel) });
	// 常時の補正（1 倍でない物だけ）
	if (std::abs(skill->GetAttackScale() - 1.0f) > kScaleEpsilon) {
		lines.push_back({ "攻撃力", SignedPercent(skill->GetAttackScale() - 1.0f) });
	}
	if (std::abs(skill->GetMaxHpScale() - 1.0f) > kScaleEpsilon) {
		lines.push_back({ "HP 上限", SignedPercent(skill->GetMaxHpScale() - 1.0f) });
	}
	if (std::abs(skill->GetMoveSpeedScale() - 1.0f) > kScaleEpsilon) {
		lines.push_back({ "移動速度", SignedPercent(skill->GetMoveSpeedScale() - 1.0f) });
	}
	// ジャスト回避の受付は機動系だけ（2026-11-01 ユーザー決定）
	if (kind == FlightUnitKind::kMobility) {
		lines.push_back({ "ジャスト回避の受付", Format("%+.3f 秒", skill->GetJustDodgeWindowBonus()) });
	}
	lines.push_back({ view.skillKeyName + kSkillLabelSuffix, text->skillName });
	lines.push_back({ "クールタイム", Format("%.0f 秒", skill->GetCooldown()) });
	return lines;
}

std::string FlightUnitTab::GetDescription(int index, const LoadoutTabView& view) const {
	const LoadoutUnitText* text = FindUnitText(view, index);
	if (!text) {
		return std::string();
	}
	// 説明文（Hub.json）の RB は、技のキーの名前（最後に使った機器）に置き換えて出す
	return ReplaceAll(text->description, kSkillKeyInText, view.skillKeyName);
}

bool FlightUnitTab::Equip(int index, LoadoutState& loadout) const {
	if (!IsValid(index)) {
		return false;
	}
	loadout.SetFlightUnit(KindAt(index));
	return true;
}

const CraftCost* FlightUnitTab::FindCost(int index, const LoadoutState& loadout, int& level) const {
	level = kBaseLevel;
	if (!IsValid(index)) {
		return nullptr;
	}
	const CraftingCatalog* crafting = CraftingCatalog::GetInstance();
	const FlightUnitKind kind = KindAt(index);
	level = loadout.GetFlightUnitLevel(kind);
	const std::string id = LoadoutState::GetFlightUnitName(kind);
	// 段階の無い物（初期の羽根）は Lv1 の欄を見る
	const CraftCost* cost = crafting->FindFlightUnit(id, level);
	if (!cost) {
		cost = crafting->FindFlightUnit(id, kBaseLevel);
		level = kBaseLevel;
	}
	return cost;
}

void FlightUnitTab::ApplyPreview(int index, LoadoutPreview& preview) const {
	preview.kind = KindAt(index);
}

bool FlightUnitTab::HasLevel(int index) const {
	return IsValid(index) && KindAt(index) != FlightUnitKind::kWings;
}

int FlightUnitTab::GetLevel(int index, const LoadoutState& loadout) const {
	if (!IsValid(index)) {
		return kBaseLevel;
	}
	return loadout.GetFlightUnitLevel(KindAt(index));
}

bool FlightUnitTab::ChangeLevel(int index, int delta, LoadoutState& loadout) const {
	if (!HasLevel(index)) {
		return false;
	}
	const FlightUnitKind kind = KindAt(index);
	const int before = loadout.GetFlightUnitLevel(kind);
	loadout.SetFlightUnitLevel(kind, before + delta);
	return loadout.GetFlightUnitLevel(kind) != before;
}
