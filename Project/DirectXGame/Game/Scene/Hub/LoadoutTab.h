#pragma once
#include "Score/LoadoutState.h"
#include <array>
#include <cstddef>
#include <string>
#include <vector>

class FlightUnitPart;
struct CraftCost;
struct MainWeaponDef;
struct ShieldDef;

namespace LoadoutUi {
	// 割合を百分率にする倍率
	inline constexpr float kPercentScale = 100.0f;

	/// <summary>printf 形式で文字列を作る（128 バイトまで）</summary>
	/// <param name="format">書式</param>
	/// <returns>作った文字列</returns>
	std::string Format(const char* format, ...);
}

/// <summary>性能の 1 行（見出しと値）</summary>
struct LoadoutStatLine {
	std::string label;
	std::string value;
};

/// <summary>飛行ユニットの表示の文字（系統ごと。Hub.json の "loadoutScreen.flightUnits" で書き換えられる）</summary>
struct LoadoutUnitText {
	std::string name;
	std::string skillName;     // RB の技（Wings は空）
	std::string description;
};
using LoadoutUnitTexts = std::array<LoadoutUnitText, static_cast<std::size_t>(FlightUnitKind::kCount)>;

/// <summary>フレームの合計を求めるときに、カーソルの物へ替えた装備（付けている物から始めて、タブが自分の欄だけ書き換える）</summary>
struct LoadoutPreview {
	const MainWeaponDef* weapon = nullptr;
	const ShieldDef* shield = nullptr;
	FlightUnitKind kind = FlightUnitKind::kWings;
};

/// <summary>タブが一覧の文字を作るときに読むもの（装備画面が毎回渡す）</summary>
struct LoadoutTabView {
	const LoadoutState* loadout = nullptr;      // いま付けている装備
	const FlightUnitPart* unit = nullptr;       // 飛行ユニット（段階ごとの値を読む。nullptr 可）
	const LoadoutUnitTexts* unitTexts = nullptr; // 飛行ユニットの表示の文字
	std::string skillKeyName;                   // 飛行ユニットの技のキーの名前（最後に使った機器）
};

/// <summary>
/// 装備画面のタブ 1 つ（メイン武器 / 盾 / 飛行ユニット）。一覧の数・名前・性能・付け方などの「タブごとに違う所」をここへ閉じ込め、
/// LoadoutScreen はタブの種類で分岐せずにこの型を通して呼ぶ。見出しの文字は作るときに渡すデータ。
/// </summary>
class LoadoutTab {
public:
	/// <summary>見出しの文字を持って作る</summary>
	/// <param name="label">タブの名前</param>
	/// <param name="caption">一覧の上の英字の見出し</param>
	/// <param name="guide">上の中央の案内</param>
	LoadoutTab(const char* label, const char* caption, const char* guide)
		: label_(label), caption_(caption), guide_(guide) {}
	virtual ~LoadoutTab() = default;

	/// <summary>タブの名前を取得する</summary>
	/// <returns>タブの名前</returns>
	const char* GetLabel() const { return label_; }
	/// <summary>一覧の上の英字の見出しを取得する</summary>
	/// <returns>見出し</returns>
	const char* GetCaption() const { return caption_; }
	/// <summary>上の中央の案内を取得する</summary>
	/// <returns>案内</returns>
	const char* GetGuide() const { return guide_; }

	/// <summary>一覧の数を取得する</summary>
	/// <returns>数</returns>
	virtual int GetCount() const = 0;
	/// <summary>一覧の中で付けている物の番号を取得する</summary>
	/// <param name="loadout">いま付けている装備</param>
	/// <returns>番号（無ければ -1）</returns>
	virtual int GetEquippedIndex(const LoadoutState& loadout) const = 0;
	/// <summary>一覧の物の表示名を取得する</summary>
	/// <param name="index">一覧の番号</param>
	/// <param name="view">読むもの</param>
	/// <returns>表示名（無ければ空）</returns>
	virtual std::string GetName(int index, const LoadoutTabView& view) const = 0;
	/// <summary>一覧の物の一行の要約を取得する</summary>
	/// <param name="index">一覧の番号</param>
	/// <param name="view">読むもの</param>
	/// <returns>要約（無ければ空）</returns>
	virtual std::string GetSummary(int index, const LoadoutTabView& view) const = 0;
	/// <summary>一覧の物の性能の行を作る</summary>
	/// <param name="index">一覧の番号</param>
	/// <param name="view">読むもの</param>
	/// <returns>見出しと値の行の一覧</returns>
	virtual std::vector<LoadoutStatLine> GetStats(int index, const LoadoutTabView& view) const = 0;
	/// <summary>一覧の物の説明文を取得する</summary>
	/// <param name="index">一覧の番号</param>
	/// <param name="view">読むもの</param>
	/// <returns>説明文（無ければ空）</returns>
	virtual std::string GetDescription(int index, const LoadoutTabView& view) const = 0;
	/// <summary>一覧の物を付ける（LoadoutState を書き換える）</summary>
	/// <param name="index">一覧の番号</param>
	/// <param name="loadout">書き換える装備</param>
	/// <returns>付けたら true（無い物なら false）</returns>
	virtual bool Equip(int index, LoadoutState& loadout) const = 0;
	/// <summary>作る・強めるのに要る物を CraftingCatalog から探す</summary>
	/// <param name="index">一覧の番号</param>
	/// <param name="loadout">いま付けている装備（段階を読む）</param>
	/// <param name="level">見た段階の受け取り先（段階の無い物は 1）</param>
	/// <returns>要る物。表に無ければ nullptr</returns>
	virtual const CraftCost* FindCost(int index, const LoadoutState& loadout, int& level) const = 0;
	/// <summary>カーソルの物へ替えた装備にする（自分のタブの欄だけ書き換える）</summary>
	/// <param name="index">一覧の番号</param>
	/// <param name="preview">書き換える装備</param>
	virtual void ApplyPreview(int index, LoadoutPreview& preview) const = 0;

	/// <summary>一覧の物に段階（◀ Lv n ▶）があるか</summary>
	/// <param name="index">一覧の番号</param>
	/// <returns>段階があれば true（既定は無し）</returns>
	virtual bool HasLevel([[maybe_unused]] int index) const { return false; }
	/// <summary>一覧の物の今の段階を取得する</summary>
	/// <param name="index">一覧の番号</param>
	/// <param name="loadout">いま付けている装備</param>
	/// <returns>段階（段階の無い物は 1）</returns>
	virtual int GetLevel([[maybe_unused]] int index, [[maybe_unused]] const LoadoutState& loadout) const { return 1; }
	/// <summary>一覧の物の段階を変える</summary>
	/// <param name="index">一覧の番号</param>
	/// <param name="delta">変える量（+1 / -1）</param>
	/// <param name="loadout">書き換える装備</param>
	/// <returns>段階が変わったら true（既定は変えない）</returns>
	virtual bool ChangeLevel([[maybe_unused]] int index, [[maybe_unused]] int delta, [[maybe_unused]] LoadoutState& loadout) const {
		return false;
	}

private:
	const char* label_;
	const char* caption_;
	const char* guide_;
};

/// <summary>メイン武器のタブ（一覧は MainWeaponCatalog）</summary>
class MainWeaponTab final : public LoadoutTab {
public:
	/// <summary>見出しの文字を入れて作る</summary>
	MainWeaponTab();
	int GetCount() const override;
	int GetEquippedIndex(const LoadoutState& loadout) const override;
	std::string GetName(int index, const LoadoutTabView& view) const override;
	std::string GetSummary(int index, const LoadoutTabView& view) const override;
	std::vector<LoadoutStatLine> GetStats(int index, const LoadoutTabView& view) const override;
	std::string GetDescription(int index, const LoadoutTabView& view) const override;
	bool Equip(int index, LoadoutState& loadout) const override;
	const CraftCost* FindCost(int index, const LoadoutState& loadout, int& level) const override;
	void ApplyPreview(int index, LoadoutPreview& preview) const override;
};

/// <summary>盾のタブ（一覧は ShieldCatalog）</summary>
class ShieldTab final : public LoadoutTab {
public:
	/// <summary>見出しの文字を入れて作る</summary>
	ShieldTab();
	int GetCount() const override;
	int GetEquippedIndex(const LoadoutState& loadout) const override;
	std::string GetName(int index, const LoadoutTabView& view) const override;
	std::string GetSummary(int index, const LoadoutTabView& view) const override;
	std::vector<LoadoutStatLine> GetStats(int index, const LoadoutTabView& view) const override;
	std::string GetDescription(int index, const LoadoutTabView& view) const override;
	bool Equip(int index, LoadoutState& loadout) const override;
	const CraftCost* FindCost(int index, const LoadoutState& loadout, int& level) const override;
	void ApplyPreview(int index, LoadoutPreview& preview) const override;
};

/// <summary>飛行ユニットのタブ（一覧は FlightUnitKind の並び。初期の羽根以外は段階を持つ）</summary>
class FlightUnitTab final : public LoadoutTab {
public:
	/// <summary>見出しの文字を入れて作る</summary>
	FlightUnitTab();
	int GetCount() const override;
	int GetEquippedIndex(const LoadoutState& loadout) const override;
	std::string GetName(int index, const LoadoutTabView& view) const override;
	std::string GetSummary(int index, const LoadoutTabView& view) const override;
	std::vector<LoadoutStatLine> GetStats(int index, const LoadoutTabView& view) const override;
	std::string GetDescription(int index, const LoadoutTabView& view) const override;
	bool Equip(int index, LoadoutState& loadout) const override;
	const CraftCost* FindCost(int index, const LoadoutState& loadout, int& level) const override;
	void ApplyPreview(int index, LoadoutPreview& preview) const override;
	bool HasLevel(int index) const override;
	int GetLevel(int index, const LoadoutState& loadout) const override;
	bool ChangeLevel(int index, int delta, LoadoutState& loadout) const override;

private:
	/// <summary>一覧の番号が範囲内か</summary>
	/// <param name="index">一覧の番号</param>
	/// <returns>範囲内なら true</returns>
	static bool IsValid(int index) { return index >= 0 && index < static_cast<int>(FlightUnitKind::kCount); }
	/// <summary>一覧の番号を系統にする</summary>
	/// <param name="index">一覧の番号</param>
	/// <returns>系統</returns>
	static FlightUnitKind KindAt(int index) { return static_cast<FlightUnitKind>(index); }
};
