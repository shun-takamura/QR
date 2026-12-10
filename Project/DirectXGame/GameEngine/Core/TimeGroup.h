#pragma once

#include <cstddef>
#include <iterator>
#include <string_view>

#include "EnumNameTable.h"

namespace ArcanaEngine {

/// <summary>
/// 時間スケールのグループ識別子。
/// シーンが用途別に独立した時間倍率を持てるようにする。
///   World  : 敵・地形・敵弾・背景エフェクト（シーンのスローに従う）
///   Player : プレイヤー、自機弾、自機関連エフェクト（独立制御可能）
///   UI     : UI演出（基本リアル時間、ポーズ中でも進める）
///   Effect : 演出（VFX）専用。World/Player を止めても独立してスロー/停止/常時再生できる。
///            既定 1.0。必殺技の全停止中でも演出を進めたいエフェクトはこのグループにする。
/// 用途例：
///   通常ヒットストップ        : World=0.05, Player=0.05, UI=1.0, Effect=1.0
///   ジャスト回避スロー         : World=0.3,  Player=1.0, UI=1.0, Effect=1.0
///   BotWラッシュ的演出         : World=0.2,  Player=1.5, UI=1.0, Effect=1.0
///   ディスラプター（全停止演出） : World=0.0,  Player=0.0, UI=1.0, Effect=1.0
/// </summary>
enum class TimeGroup : int {
    kWorld = 0,
    kPlayer,
    kUI,
    kEffect,
    kCount
};

// グループの名前（添字 = TimeGroup の値）。保存・ImGui のコンボ・ログで共通に使う
inline constexpr const char* kTimeGroupNames[] = { "World", "Player", "UI", "Effect" };
static_assert(std::size(kTimeGroupNames) == static_cast<std::size_t>(TimeGroup::kCount), "kTimeGroupNames が TimeGroup と合っていない");

/// <summary>グループの名前を取得する（保存・ImGui・ログ用）</summary>
/// <param name="g">グループ</param>
/// <returns>名前（範囲外なら空文字）</returns>
inline const char* GetTimeGroupName(TimeGroup g) {
    return EnumNameTable::ToName(kTimeGroupNames, g);
}

/// <summary>名前からグループを引く（GetTimeGroupName の逆）</summary>
/// <param name="name">名前</param>
/// <param name="fallback">どれにも当たらない時の値</param>
/// <returns>グループ。当たらなければ fallback</returns>
inline TimeGroup TimeGroupFromName(std::string_view name, TimeGroup fallback) {
    return EnumNameTable::FromName(kTimeGroupNames, name, fallback);
}

} // namespace ArcanaEngine
