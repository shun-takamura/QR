#pragma once
#ifdef USE_IMGUI
#include <cstddef>
#include <cstdio>
#include <string>
#include "imgui.h"

namespace ArcanaEngine {

namespace ImGuiInput {

	/// <summary>std::string を編集する 1 行の入力欄（N 文字の作業用の配列にコピーして InputText に渡し、変わったら書き戻す）</summary>
	/// <param name="label">見出し（ImGui の ID）</param>
	/// <param name="s">編集する文字列</param>
	/// <returns>このフレームで書き換えたら true</returns>
	template <std::size_t N>
	bool InputString(const char* label, std::string& s) {
		char buffer[N];
		std::snprintf(buffer, sizeof(buffer), "%s", s.c_str());
		if (!ImGui::InputText(label, buffer, sizeof(buffer))) {
			return false;
		}
		s = buffer;
		return true;
	}

}

} // namespace ArcanaEngine
#endif
