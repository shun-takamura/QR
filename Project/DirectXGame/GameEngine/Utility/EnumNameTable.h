#pragma once

#include <cstddef>
#include <string_view>

namespace ArcanaEngine {

/// <summary>
/// enum と名前（JSON の保存名・ImGui の表示名）の対応を、名前の配列 1 つで引く。
/// 0 から連番の enum に使う（配列の添字 = enum の値）。
/// 値ごとに switch / if を書かず、名前の配列を enum の定義のそばに 1 つだけ置き、保存・読み込み・ImGui のコンボで同じ配列を使う。
/// </summary>
namespace EnumNameTable {

	/// <summary>enum の値から名前を引く</summary>
	/// <param name="names">名前の配列（添字 = enum の値）</param>
	/// <param name="value">引く値</param>
	/// <param name="fallback">範囲外の時に返す名前</param>
	/// <returns>名前。範囲外なら fallback</returns>
	template <class E, std::size_t N>
	constexpr const char* ToName(const char* const (&names)[N], E value, const char* fallback = "") {
		const std::size_t index = static_cast<std::size_t>(value);
		if (index < N) {
			return names[index];
		}
		return fallback;
	}

	/// <summary>名前から enum の値を引く（ToName の逆）</summary>
	/// <param name="names">名前の配列（添字 = enum の値）</param>
	/// <param name="name">引く名前</param>
	/// <param name="fallback">どれにも当たらない時の値</param>
	/// <returns>値。当たらなければ fallback</returns>
	template <class E, std::size_t N>
	constexpr E FromName(const char* const (&names)[N], std::string_view name, E fallback) {
		for (std::size_t i = 0; i < N; ++i) {
			if (name == names[i]) {
				return static_cast<E>(i);
			}
		}
		return fallback;
	}

}

} // namespace ArcanaEngine
