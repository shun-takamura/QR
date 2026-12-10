#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "Vector4.h"

namespace ArcanaEngine {

/// <summary>
/// 入力デバイス種別
/// </summary>
enum class InputDevice : uint8_t {
	kNone = 0,
	kKeyboard,
	kMouse,
	kGamepad,
};

/// <summary>
/// 操作表示に使う機器のまとまり（キーボードとマウスは 1 つにまとめる）。
/// 割り当て用の InputDevice とは別。InputActionMap::GetLastDevice が返す。
/// </summary>
enum class InputDeviceKind : uint8_t {
	kKeyboardMouse = 0,
	kGamepad,
};

/// <summary>
/// 操作表示 1 つ分（表示する文字と色）
/// </summary>
struct InputPromptLabel {
	std::string text;                          // 表示する文字（UTF-8。割り当てが無ければ空）
	Vector4 color = { 1.0f, 1.0f, 1.0f, 1.0f }; // ボタンの色（色の無いボタン・キーは白）
	bool hasColor = false;                     // ボタン固有の色があるか（パッドの A/B/X/Y だけ true）
};

/// <summary>
/// 1つの物理入力（キー/ボタン）の表現。
/// device + code の組み合わせで一意。code の解釈は device に依存する：
///   - Keyboard: DIK_* の値（BYTE 範囲）
///   - Mouse:    MouseInput::Button の値
///   - Gamepad:  XINPUT_GAMEPAD_* のビットマスク、または LT/RT 用の擬似コード
/// </summary>
struct PhysicalBinding {
	InputDevice device = InputDevice::kNone;
	uint32_t code = 0;

	/// <summary>割り当てが空か</summary>
	/// <returns>デバイスが None なら true</returns>
	bool IsEmpty() const { return device == InputDevice::kNone; }
	/// <summary>デバイスとコードが同じか</summary>
	/// <param name="other">比べる相手</param>
	/// <returns>同じなら true</returns>
	bool operator==(PhysicalBinding other) const {
		return device == other.device && code == other.code;
	}

	/// <summary>
	/// "kb.Space" / "mouse.Left" / "gp.RT" などの文字列に変換する（JSON保存用）
	/// </summary>
	/// <returns>文字列（Empty・名前の表に無いコードなら空文字列）</returns>
	std::string ToString() const;

	/// <summary>
	/// "kb.Space" / "mouse.Left" / "gp.RT" の形の文字列から PhysicalBinding を復元する
	/// </summary>
	/// <param name="text">"接頭辞.名前" の文字列</param>
	/// <returns>復元した割り当て（"." が無い・接頭辞や名前が表に無いと Empty）</returns>
	static PhysicalBinding FromString(std::string_view text);

	/// <summary>
	/// 画面に出す表示名（"SPACE" / "LMB" / "A" / "RT" など、大文字）を返す
	/// </summary>
	/// <param name="binding">割り当て</param>
	/// <returns>表示名（UTF-8。Empty・表示名の表に無いコードなら空文字列）</returns>
	static std::string GetDisplayName(PhysicalBinding binding);

	/// <summary>
	/// ボタン固有の色を返す（パッドの A=緑 / B=赤 / X=青 / Y=黄）
	/// </summary>
	/// <param name="binding">割り当て</param>
	/// <param name="outColor">色を書く先（色が無ければ書き換えない）</param>
	/// <returns>色があれば true</returns>
	static bool GetDisplayColor(PhysicalBinding binding, Vector4& outColor);

	/// <summary>
	/// 表示名と色をまとめて返す
	/// </summary>
	/// <param name="binding">割り当て</param>
	/// <returns>表示 1 つ分（色が無ければ白・hasColor=false）</returns>
	static InputPromptLabel GetPromptLabel(PhysicalBinding binding);

	/// <summary>この割り当てが指定の機器のまとまりに入るか</summary>
	/// <param name="kind">機器のまとまり</param>
	/// <returns>KeyboardMouse ならキーボードかマウス、Gamepad ならパッドで true</returns>
	bool IsKind(InputDeviceKind kind) const;

	//====================
	// 構築ヘルパー
	//====================
	/// <summary>キーボードの割り当てを作る</summary>
	/// <param name="dikCode">DIK_* の値</param>
	/// <returns>割り当て</returns>
	static PhysicalBinding Keyboard(uint32_t dikCode) {
		return PhysicalBinding{ InputDevice::kKeyboard, dikCode };
	}
	/// <summary>マウスの割り当てを作る</summary>
	/// <param name="buttonIndex">MouseCode の値</param>
	/// <returns>割り当て</returns>
	static PhysicalBinding Mouse(uint32_t buttonIndex) {
		return PhysicalBinding{ InputDevice::kMouse, buttonIndex };
	}
	/// <summary>ゲームパッドの割り当てを作る</summary>
	/// <param name="code">XINPUT_GAMEPAD_* のビット、または GamepadCode::kLT / RT</param>
	/// <returns>割り当て</returns>
	static PhysicalBinding Gamepad(uint32_t code) {
		return PhysicalBinding{ InputDevice::kGamepad, code };
	}
};

//====================
// Gamepad の擬似コード（XInputビットマスク + LT/RT 用の独自ビット）
//====================
namespace GamepadCode {
	// XInput のビットマスクをそのまま使う（A/B/X/Y/DPad/Start/Back/L3/R3/LB/RB）
	// それらと衝突しない上位ビットに LT/RT を定義する
	inline constexpr uint32_t kLT = 0x10000;
	inline constexpr uint32_t kRT = 0x20000;
}

//====================
// Mouse のボタンインデックス
//====================
namespace MouseCode {
	inline constexpr uint32_t kLeft = 0;
	inline constexpr uint32_t kRight = 1;
	inline constexpr uint32_t kMiddle = 2;
	inline constexpr uint32_t kButton4 = 3;
}

} // namespace ArcanaEngine
