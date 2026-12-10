#pragma once

#include <cstddef>
#include <iterator>
#include <string_view>

#include "EnumNameTable.h"

namespace ArcanaEngine {

// ビルボードモード
// Primitive / CPU Particle / GPU Particle で共有
enum class BillboardMode {
    kNone,    // ビルボードなし（rotateで指定した向きのまま）
    kFull,    // カメラ正面を向く（screen-aligned）
    kYAxis,   // ワールドY軸固定で水平面内のみカメラを向く
};

// ビルボードの種類の名前（添字 = BillboardMode の値）。保存・ImGui のコンボで共通に使う
inline constexpr const char* kBillboardModeNames[] = { "None", "Full", "YAxis" };
static_assert(std::size(kBillboardModeNames) == static_cast<std::size_t>(BillboardMode::kYAxis) + 1,
    "kBillboardModeNames が BillboardMode と合っていない");

/// <summary>ビルボードの種類の名前を取得する</summary>
/// <param name="m">ビルボードの種類</param>
/// <param name="fallback">範囲外の時に返す名前</param>
/// <returns>名前。範囲外なら fallback</returns>
inline const char* GetBillboardModeName(BillboardMode m, const char* fallback = "") {
    return EnumNameTable::ToName(kBillboardModeNames, m, fallback);
}

/// <summary>名前からビルボードの種類を引く（GetBillboardModeName の逆）</summary>
/// <param name="name">名前</param>
/// <param name="fallback">どれにも当たらない時の値</param>
/// <returns>ビルボードの種類。当たらなければ fallback</returns>
inline BillboardMode BillboardModeFromName(std::string_view name, BillboardMode fallback) {
    return EnumNameTable::FromName(kBillboardModeNames, name, fallback);
}

} // namespace ArcanaEngine
