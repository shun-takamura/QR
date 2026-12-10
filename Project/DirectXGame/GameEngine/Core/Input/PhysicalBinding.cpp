#include "PhysicalBinding.h"

#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>
#include <Windows.h>
#include <XInput.h>

#include <array>

namespace ArcanaEngine {

namespace {

	struct NameCodePair {
		std::string_view name;
		uint32_t code;
	};

	// ----- Keyboard: 文字列 <-> DIK 値 -----
	// 必要十分な範囲だけ列挙。足りなくなったらここに追加するだけで増える。
	const NameCodePair kKeyboardTable[] = {
		// 英字
		{"A", DIK_A}, {"B", DIK_B}, {"C", DIK_C}, {"D", DIK_D}, {"E", DIK_E},
		{"F", DIK_F}, {"G", DIK_G}, {"H", DIK_H}, {"I", DIK_I}, {"J", DIK_J},
		{"K", DIK_K}, {"L", DIK_L}, {"M", DIK_M}, {"N", DIK_N}, {"O", DIK_O},
		{"P", DIK_P}, {"Q", DIK_Q}, {"R", DIK_R}, {"S", DIK_S}, {"T", DIK_T},
		{"U", DIK_U}, {"V", DIK_V}, {"W", DIK_W}, {"X", DIK_X}, {"Y", DIK_Y},
		{"Z", DIK_Z},
		// 数字
		{"0", DIK_0}, {"1", DIK_1}, {"2", DIK_2}, {"3", DIK_3}, {"4", DIK_4},
		{"5", DIK_5}, {"6", DIK_6}, {"7", DIK_7}, {"8", DIK_8}, {"9", DIK_9},
		// ファンクション
		{"F1", DIK_F1}, {"F2", DIK_F2}, {"F3", DIK_F3}, {"F4", DIK_F4},
		{"F5", DIK_F5}, {"F6", DIK_F6}, {"F7", DIK_F7}, {"F8", DIK_F8},
		{"F9", DIK_F9}, {"F10", DIK_F10}, {"F11", DIK_F11}, {"F12", DIK_F12},
		// 制御系
		{"Space", DIK_SPACE},
		{"Enter", DIK_RETURN},
		{"Escape", DIK_ESCAPE},
		{"BackSpace", DIK_BACK},
		{"Tab", DIK_TAB},
		{"LShift", DIK_LSHIFT}, {"RShift", DIK_RSHIFT},
		{"LCtrl", DIK_LCONTROL}, {"RCtrl", DIK_RCONTROL},
		{"LAlt", DIK_LMENU}, {"RAlt", DIK_RMENU},
		// 矢印
		{"Up", DIK_UP}, {"Down", DIK_DOWN},
		{"Left", DIK_LEFT}, {"Right", DIK_RIGHT},
		// 記号
		{"Comma", DIK_COMMA},
		{"Period", DIK_PERIOD},
		{"Slash", DIK_SLASH},
		{"Semicolon", DIK_SEMICOLON},
		{"Apostrophe", DIK_APOSTROPHE},
		{"LBracket", DIK_LBRACKET},
		{"RBracket", DIK_RBRACKET},
		{"Minus", DIK_MINUS},
		{"Equals", DIK_EQUALS},
	};

	// ----- Mouse: 文字列 <-> MouseCode -----
	const NameCodePair kMouseTable[] = {
		{"Left", MouseCode::kLeft},
		{"Right", MouseCode::kRight},
		{"Middle", MouseCode::kMiddle},
		{"Button4", MouseCode::kButton4},
	};

	// ----- Gamepad: 文字列 <-> XInputビット or 独自コード -----
	const NameCodePair kGamepadTable[] = {
		{"A", XINPUT_GAMEPAD_A},
		{"B", XINPUT_GAMEPAD_B},
		{"X", XINPUT_GAMEPAD_X},
		{"Y", XINPUT_GAMEPAD_Y},
		{"LB", XINPUT_GAMEPAD_LEFT_SHOULDER},
		{"RB", XINPUT_GAMEPAD_RIGHT_SHOULDER},
		{"LT", GamepadCode::kLT},
		{"RT", GamepadCode::kRT},
		{"Back", XINPUT_GAMEPAD_BACK},
		{"Start", XINPUT_GAMEPAD_START},
		{"L3", XINPUT_GAMEPAD_LEFT_THUMB},
		{"R3", XINPUT_GAMEPAD_RIGHT_THUMB},
		{"DPadUp", XINPUT_GAMEPAD_DPAD_UP},
		{"DPadDown", XINPUT_GAMEPAD_DPAD_DOWN},
		{"DPadLeft", XINPUT_GAMEPAD_DPAD_LEFT},
		{"DPadRight", XINPUT_GAMEPAD_DPAD_RIGHT},
	};

	// ----- 画面に出す表示名（保存用の名前の表とは別。大文字にそろえる） -----
	// 矢印はフォントに字が無いことがあるので記号を使わず英語で書く。
	const NameCodePair kKeyboardDisplayTable[] = {
		// 英字
		{"A", DIK_A}, {"B", DIK_B}, {"C", DIK_C}, {"D", DIK_D}, {"E", DIK_E},
		{"F", DIK_F}, {"G", DIK_G}, {"H", DIK_H}, {"I", DIK_I}, {"J", DIK_J},
		{"K", DIK_K}, {"L", DIK_L}, {"M", DIK_M}, {"N", DIK_N}, {"O", DIK_O},
		{"P", DIK_P}, {"Q", DIK_Q}, {"R", DIK_R}, {"S", DIK_S}, {"T", DIK_T},
		{"U", DIK_U}, {"V", DIK_V}, {"W", DIK_W}, {"X", DIK_X}, {"Y", DIK_Y},
		{"Z", DIK_Z},
		// 数字
		{"0", DIK_0}, {"1", DIK_1}, {"2", DIK_2}, {"3", DIK_3}, {"4", DIK_4},
		{"5", DIK_5}, {"6", DIK_6}, {"7", DIK_7}, {"8", DIK_8}, {"9", DIK_9},
		// ファンクション
		{"F1", DIK_F1}, {"F2", DIK_F2}, {"F3", DIK_F3}, {"F4", DIK_F4},
		{"F5", DIK_F5}, {"F6", DIK_F6}, {"F7", DIK_F7}, {"F8", DIK_F8},
		{"F9", DIK_F9}, {"F10", DIK_F10}, {"F11", DIK_F11}, {"F12", DIK_F12},
		// 制御系
		{"SPACE", DIK_SPACE},
		{"ENTER", DIK_RETURN},
		{"ESC", DIK_ESCAPE},
		{"BACKSPACE", DIK_BACK},
		{"TAB", DIK_TAB},
		{"LSHIFT", DIK_LSHIFT}, {"RSHIFT", DIK_RSHIFT},
		{"LCTRL", DIK_LCONTROL}, {"RCTRL", DIK_RCONTROL},
		{"LALT", DIK_LMENU}, {"RALT", DIK_RMENU},
		// 矢印
		{"UP", DIK_UP}, {"DOWN", DIK_DOWN},
		{"LEFT", DIK_LEFT}, {"RIGHT", DIK_RIGHT},
		// 記号
		{",", DIK_COMMA},
		{".", DIK_PERIOD},
		{"/", DIK_SLASH},
		{";", DIK_SEMICOLON},
		{"'", DIK_APOSTROPHE},
		{"[", DIK_LBRACKET},
		{"]", DIK_RBRACKET},
		{"-", DIK_MINUS},
		{"=", DIK_EQUALS},
	};

	const NameCodePair kMouseDisplayTable[] = {
		{"LMB", MouseCode::kLeft},
		{"RMB", MouseCode::kRight},
		{"MMB", MouseCode::kMiddle},
		{"MB4", MouseCode::kButton4},
	};

	// Back / Start は今の Xbox の呼び方（VIEW / MENU）にする
	const NameCodePair kGamepadDisplayTable[] = {
		{"A", XINPUT_GAMEPAD_A},
		{"B", XINPUT_GAMEPAD_B},
		{"X", XINPUT_GAMEPAD_X},
		{"Y", XINPUT_GAMEPAD_Y},
		{"LB", XINPUT_GAMEPAD_LEFT_SHOULDER},
		{"RB", XINPUT_GAMEPAD_RIGHT_SHOULDER},
		{"LT", GamepadCode::kLT},
		{"RT", GamepadCode::kRT},
		{"VIEW", XINPUT_GAMEPAD_BACK},
		{"MENU", XINPUT_GAMEPAD_START},
		{"L3", XINPUT_GAMEPAD_LEFT_THUMB},
		{"R3", XINPUT_GAMEPAD_RIGHT_THUMB},
		{"D-PAD UP", XINPUT_GAMEPAD_DPAD_UP},
		{"D-PAD DOWN", XINPUT_GAMEPAD_DPAD_DOWN},
		{"D-PAD LEFT", XINPUT_GAMEPAD_DPAD_LEFT},
		{"D-PAD RIGHT", XINPUT_GAMEPAD_DPAD_RIGHT},
	};

	// ----- パッドの A/B/X/Y の色（Xbox のボタンの色） -----
	constexpr Vector4 kGamepadColorA = { 0.38f, 0.76f, 0.22f, 1.0f }; // 緑
	constexpr Vector4 kGamepadColorB = { 0.90f, 0.20f, 0.18f, 1.0f }; // 赤
	constexpr Vector4 kGamepadColorX = { 0.16f, 0.46f, 0.95f, 1.0f }; // 青
	constexpr Vector4 kGamepadColorY = { 1.00f, 0.80f, 0.10f, 1.0f }; // 黄

	/// <summary>名前の表からコードに当たる名前を探す</summary>
	/// <param name="table">名前の表</param>
	/// <param name="count">表の要素数</param>
	/// <param name="code">探すコード</param>
	/// <returns>名前（無ければ空）</returns>
	std::string_view FindName(const NameCodePair* table, size_t count, uint32_t code) {
		for (size_t i = 0; i < count; ++i) {
			if (table[i].code == code) {
				return table[i].name;
			}
		}
		return {};
	}

	/// <summary>名前の表から名前に当たるコードを探す（大文字小文字は区別する）</summary>
	/// <param name="table">名前の表</param>
	/// <param name="count">表の要素数</param>
	/// <param name="name">探す名前</param>
	/// <param name="outCode">見つかったコードを書く先</param>
	/// <returns>見つかったら true</returns>
	bool FindCode(const NameCodePair* table, size_t count, std::string_view name, uint32_t& outCode) {
		for (size_t i = 0; i < count; ++i) {
			if (table[i].name == name) {
				outCode = table[i].code;
				return true;
			}
		}
		return false;
	}

} // namespace

std::string PhysicalBinding::ToString() const {
	switch (device) {
	case InputDevice::kKeyboard: {
		auto name = FindName(kKeyboardTable, std::size(kKeyboardTable), code);
		if (name.empty()) {
			return {};
		}
		return std::string("kb.") + std::string(name);
	}
	case InputDevice::kMouse: {
		auto name = FindName(kMouseTable, std::size(kMouseTable), code);
		if (name.empty()) {
			return {};
		}
		return std::string("mouse.") + std::string(name);
	}
	case InputDevice::kGamepad: {
		auto name = FindName(kGamepadTable, std::size(kGamepadTable), code);
		if (name.empty()) {
			return {};
		}
		return std::string("gp.") + std::string(name);
	}
	default:
		return {};
	}
}

PhysicalBinding PhysicalBinding::FromString(std::string_view text) {
	auto dot = text.find('.');
	if (dot == std::string_view::npos) {
		return {};
	}
	auto prefix = text.substr(0, dot);
	auto name = text.substr(dot + 1);

	uint32_t code = 0;
	if (prefix == "kb") {
		if (FindCode(kKeyboardTable, std::size(kKeyboardTable), name, code)) {
			return PhysicalBinding::Keyboard(code);
		}
	} else if (prefix == "mouse") {
		if (FindCode(kMouseTable, std::size(kMouseTable), name, code)) {
			return PhysicalBinding::Mouse(code);
		}
	} else if (prefix == "gp") {
		if (FindCode(kGamepadTable, std::size(kGamepadTable), name, code)) {
			return PhysicalBinding::Gamepad(code);
		}
	}
	return {};
}

std::string PhysicalBinding::GetDisplayName(PhysicalBinding binding) {
	std::string_view name;
	switch (binding.device) {
	case InputDevice::kKeyboard:
		name = FindName(kKeyboardDisplayTable, std::size(kKeyboardDisplayTable), binding.code);
		break;
	case InputDevice::kMouse:
		name = FindName(kMouseDisplayTable, std::size(kMouseDisplayTable), binding.code);
		break;
	case InputDevice::kGamepad:
		name = FindName(kGamepadDisplayTable, std::size(kGamepadDisplayTable), binding.code);
		break;
	default:
		break;
	}
	return std::string(name);
}

bool PhysicalBinding::GetDisplayColor(PhysicalBinding binding, Vector4& outColor) {
	if (binding.device != InputDevice::kGamepad) {
		return false;
	}
	switch (binding.code) {
	case XINPUT_GAMEPAD_A:
		outColor = kGamepadColorA;
		return true;
	case XINPUT_GAMEPAD_B:
		outColor = kGamepadColorB;
		return true;
	case XINPUT_GAMEPAD_X:
		outColor = kGamepadColorX;
		return true;
	case XINPUT_GAMEPAD_Y:
		outColor = kGamepadColorY;
		return true;
	default:
		return false;
	}
}

InputPromptLabel PhysicalBinding::GetPromptLabel(PhysicalBinding binding) {
	InputPromptLabel label;
	label.text = GetDisplayName(binding);
	label.hasColor = GetDisplayColor(binding, label.color);
	return label;
}

bool PhysicalBinding::IsKind(InputDeviceKind kind) const {
	switch (kind) {
	case InputDeviceKind::kKeyboardMouse:
		return device == InputDevice::kKeyboard || device == InputDevice::kMouse;
	case InputDeviceKind::kGamepad:
		return device == InputDevice::kGamepad;
	default:
		return false;
	}
}

} // namespace ArcanaEngine
