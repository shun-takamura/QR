#pragma once

#include <cstddef>
#include <iterator>
#include <string_view>

#include "EnumNameTable.h"

/// <summary>
/// ゲーム固有の論理アクション。
/// InputActionMap には int として渡す（static_cast<int>(Action::Fire) など）。
/// Phase A はデジタル入力のみ（アナログの Move / AimLook は Phase B で追加）。
/// </summary>
enum class Action : int {
	Fire = 0,        // 通常射撃
	PrecisionAim,    // 精密射撃モード
	MeleeStrong,     // 近接攻撃 強
	MeleeWeak,       // 近接攻撃 弱
	Dodge,           // 回避
	Heal,            // ジャスト回避後HP回復
	Ultimate,        // 装備中の必殺技を発動
	FlightSkill,     // 飛行ユニットの技（RB。20_Loadout.md §4）
	LockCamButton,   // ターゲットカメラ / ロックオンカメラ切替（短押し・長押しはシーン側で判別）
	ShieldGuard,     // 盾を構える（押している間。正面の攻撃を防ぐ・撃てない・移動が遅い。25_PlayerAnimClips.md）
	Pause,          // ポーズメニュー
	ViewToggle,      // スタート演出の一人称 ↔ 三人称（16_StageStart.md）
	Launch,          // スタート演出の発進（機体確認が済んで LAUNCH READY のときだけ受け付ける。16_StageStart.md）
	SkipIntro,       // スタート演出のスキップ（長押しで雲の上へ。HUB の降下・StagePlay の降下と機体確認の間。16_StageStart.md）
	MenuConfirm,
	MenuCancel,
	MenuUp,
	MenuDown,
	MenuLeft,
	MenuRight,

	Count
};

// アクションの名前（添字 = Action の値）。JSON の保存/復元・UI 表示に使う。アクションを足したらここにも足す
inline constexpr const char* kActionNames[] = {
	"Fire", "PrecisionAim", "MeleeStrong", "MeleeWeak", "Dodge", "Heal", "Ultimate", "FlightSkill",
	"LockCamButton", "ShieldGuard", "Pause", "ViewToggle", "Launch", "SkipIntro",
	"MenuConfirm", "MenuCancel", "MenuUp", "MenuDown", "MenuLeft", "MenuRight",
};
static_assert(std::size(kActionNames) == static_cast<std::size_t>(Action::Count), "kActionNames が Action と合っていない");

/// <summary>
/// アクションの名前（JSON保存/復元・UI表示に使用）
/// </summary>
/// <param name="a">アクション</param>
/// <returns>アクション名。範囲外なら空文字列</returns>
inline std::string_view GetActionName(Action a) {
	return ArcanaEngine::EnumNameTable::ToName(kActionNames, a);
}

/// <summary>
/// 名前から Action を逆引き。失敗時は Action::Count を返す。
/// </summary>
/// <param name="name">アクション名</param>
/// <returns>アクション。当たらなければ Action::Count</returns>
inline Action ActionFromName(std::string_view name) {
	return ArcanaEngine::EnumNameTable::FromName(kActionNames, name, Action::Count);
}
