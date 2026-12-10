#include "InputAction.h"

#include "KeyboardInput.h"
#include "MouseInput.h"
#include "ControllerInput.h"

namespace ArcanaEngine {

const InputActionMap::Slots InputActionMap::kEmptySlots{};

namespace {
	// LT/RT を「押下」とみなす閾値
	constexpr float kTriggerThreshold = 0.5f;

	// DirectInput のキーの数（DIK の 0〜255）
	constexpr int kKeyCount = 256;
	// DirectInput のキー状態で「押されている」を表すビット
	constexpr int kKeyPressedBit = 0x80;

	// 最後に使った機器の判定：マウスが動き続けた量の合計がこれを超えたら「マウスを使った」とみなす（DirectInput のカウント）。
	// 机に当たった程度の小さな揺れで表示が切り替わらないようにするため
	constexpr long kMouseMoveThreshold = 24;
	// 最後に使った機器の判定：デッドゾーンの外でスティックがこれ以上動いたら「パッドを使った」とみなす（補正後の -1〜1 の値で）。
	// 倒しっぱなしで止まっている間は切り替えの理由にしない
	constexpr float kStickMoveThreshold = 0.2f;

	// 最後に使った機器の判定で見るパッドのボタン（LT/RT は別に見る）
	const WORD kActivityGamepadButtons[] = {
		XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_Y,
		XINPUT_GAMEPAD_LEFT_SHOULDER, XINPUT_GAMEPAD_RIGHT_SHOULDER,
		XINPUT_GAMEPAD_BACK, XINPUT_GAMEPAD_START,
		XINPUT_GAMEPAD_LEFT_THUMB, XINPUT_GAMEPAD_RIGHT_THUMB,
		XINPUT_GAMEPAD_DPAD_UP, XINPUT_GAMEPAD_DPAD_DOWN,
		XINPUT_GAMEPAD_DPAD_LEFT, XINPUT_GAMEPAD_DPAD_RIGHT,
	};

	/// <summary>スティックがデッドゾーンの外に出た瞬間か、外で大きく動いたか</summary>
	/// <param name="x">今フレームの X（補正後）</param>
	/// <param name="y">今フレームの Y（補正後）</param>
	/// <param name="prevX">前フレームの X（補正後）</param>
	/// <param name="prevY">前フレームの Y（補正後）</param>
	/// <returns>使ったとみなすなら true</returns>
	bool IsStickActive(float x, float y, float prevX, float prevY) {
		const bool isOut = (x != 0.0f) || (y != 0.0f);
		if (!isOut) {
			return false;
		}
		const bool wasOut = (prevX != 0.0f) || (prevY != 0.0f);
		if (!wasOut) {
			return true;
		}
		const float dx = x - prevX;
		const float dy = y - prevY;
		return (dx * dx + dy * dy) >= (kStickMoveThreshold * kStickMoveThreshold);
	}
}

void InputActionMap::SetDevices(KeyboardInput* keyboard, MouseInput* mouse, ControllerInput* gamepad) {
	keyboard_ = keyboard;
	mouse_ = mouse;
	gamepad_ = gamepad;
}

void InputActionMap::Resize(size_t actionCount) {
	actions_.assign(actionCount, Slots{});
}

void InputActionMap::BeginFrame() {
	// 物理デバイス Update の直前に呼ばれる。
	// このタイミングで「今フレーム」の値はまだ前フレームの値を保持しているため、
	// LT/RT の押下状態を prev として記憶しておく。
	if (gamepad_) {
		prevLTPressed_ = gamepad_->GetLeftTrigger() >= kTriggerThreshold;
		prevRTPressed_ = gamepad_->GetRightTrigger() >= kTriggerThreshold;
	} else {
		prevLTPressed_ = false;
		prevRTPressed_ = false;
	}
}

void InputActionMap::Bind(int actionId, size_t slot, PhysicalBinding binding) {
	if (actionId < 0 || static_cast<size_t>(actionId) >= actions_.size()) {
		return;
	}
	if (slot >= kSlotCount) {
		return;
	}
	actions_[actionId].bindings[slot] = binding;
}

void InputActionMap::Unbind(int actionId, size_t slot) {
	Bind(actionId, slot, PhysicalBinding{});
}

const InputActionMap::Slots& InputActionMap::GetSlots(int actionId) const {
	if (actionId < 0 || static_cast<size_t>(actionId) >= actions_.size()) {
		return kEmptySlots;
	}
	return actions_[actionId];
}

bool InputActionMap::IsPressed(int actionId) const {
	if (actionId < 0 || static_cast<size_t>(actionId) >= actions_.size()) {
		return false;
	}
	const auto& slots = actions_[actionId];
	for (const auto& b : slots.bindings) {
		if (IsBindingPressed(b)) {
			return true;
		}
	}
	return false;
}

bool InputActionMap::IsTriggered(int actionId) const {
	if (actionId < 0 || static_cast<size_t>(actionId) >= actions_.size()) {
		return false;
	}
	const auto& slots = actions_[actionId];
	for (const auto& b : slots.bindings) {
		if (IsBindingTriggered(b)) {
			return true;
		}
	}
	return false;
}

bool InputActionMap::IsReleased(int actionId) const {
	if (actionId < 0 || static_cast<size_t>(actionId) >= actions_.size()) {
		return false;
	}
	const auto& slots = actions_[actionId];
	for (const auto& b : slots.bindings) {
		if (IsBindingReleased(b)) {
			return true;
		}
	}
	return false;
}

bool InputActionMap::AnyInputTriggered() const {
	// キーボード: 全256キーをスキャン
	if (keyboard_) {
		for (int i = 0; i < kKeyCount; ++i) {
			if ((keyboard_->keys_[i] & kKeyPressedBit) && !(keyboard_->preKeys_[i] & kKeyPressedBit)) {
				return true;
			}
		}
	}
	// マウス: 4ボタン
	if (mouse_) {
		using B = MouseInput::Button;
		if (mouse_->IsButtonTriggered(B::kLeft)) {
			return true;
		}
		if (mouse_->IsButtonTriggered(B::kRight)) {
			return true;
		}
		if (mouse_->IsButtonTriggered(B::kMiddle)) {
			return true;
		}
		if (mouse_->IsButtonTriggered(B::kButton4)) {
			return true;
		}
	}
	// コントローラー: 各ボタン + LT/RT
	if (gamepad_) {
		const WORD buttons[] = {
			XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_Y,
			XINPUT_GAMEPAD_LEFT_SHOULDER, XINPUT_GAMEPAD_RIGHT_SHOULDER,
			XINPUT_GAMEPAD_BACK, XINPUT_GAMEPAD_START,
			XINPUT_GAMEPAD_LEFT_THUMB, XINPUT_GAMEPAD_RIGHT_THUMB,
			XINPUT_GAMEPAD_DPAD_UP, XINPUT_GAMEPAD_DPAD_DOWN,
			XINPUT_GAMEPAD_DPAD_LEFT, XINPUT_GAMEPAD_DPAD_RIGHT,
		};
		for (WORD btn : buttons) {
			if (gamepad_->IsButtonTriggered(btn)) {
				return true;
			}
		}
		bool ltCur = gamepad_->GetLeftTrigger() >= kTriggerThreshold;
		bool rtCur = gamepad_->GetRightTrigger() >= kTriggerThreshold;
		if (ltCur && !prevLTPressed_) {
			return true;
		}
		if (rtCur && !prevRTPressed_) {
			return true;
		}
	}
	return false;
}

bool InputActionMap::IsBindingPressed(PhysicalBinding b) const {
	if (b.IsEmpty()) {
		return false;
	}
	switch (b.device) {
	case InputDevice::kKeyboard:
		return keyboard_ && keyboard_->PushKey(static_cast<BYTE>(b.code));
	case InputDevice::kMouse: {
		if (!mouse_) {
			return false;
		}
		return mouse_->IsButtonPressed(static_cast<MouseInput::Button>(b.code));
	}
	case InputDevice::kGamepad: {
		if (!gamepad_) {
			return false;
		}
		if (b.code == GamepadCode::kLT) {
			return gamepad_->GetLeftTrigger() >= kTriggerThreshold;
		}
		if (b.code == GamepadCode::kRT) {
			return gamepad_->GetRightTrigger() >= kTriggerThreshold;
		}
		return gamepad_->IsButtonPressed(static_cast<WORD>(b.code));
	}
	default:
		return false;
	}
}

bool InputActionMap::IsBindingTriggered(PhysicalBinding b) const {
	if (b.IsEmpty()) {
		return false;
	}
	switch (b.device) {
	case InputDevice::kKeyboard:
		return keyboard_ && keyboard_->TriggerKey(static_cast<BYTE>(b.code));
	case InputDevice::kMouse: {
		if (!mouse_) {
			return false;
		}
		return mouse_->IsButtonTriggered(static_cast<MouseInput::Button>(b.code));
	}
	case InputDevice::kGamepad: {
		if (!gamepad_) {
			return false;
		}
		if (b.code == GamepadCode::kLT) {
			bool cur = gamepad_->GetLeftTrigger() >= kTriggerThreshold;
			return cur && !prevLTPressed_;
		}
		if (b.code == GamepadCode::kRT) {
			bool cur = gamepad_->GetRightTrigger() >= kTriggerThreshold;
			return cur && !prevRTPressed_;
		}
		return gamepad_->IsButtonTriggered(static_cast<WORD>(b.code));
	}
	default:
		return false;
	}
}

bool InputActionMap::IsBindingReleased(PhysicalBinding b) const {
	if (b.IsEmpty()) {
		return false;
	}
	switch (b.device) {
	case InputDevice::kKeyboard:
		// KeyboardInput には Released 用APIが無い。前フレキー状態を直接見る
		if (!keyboard_) {
			return false;
		}
		return (keyboard_->preKeys_[b.code] & kKeyPressedBit) && !(keyboard_->keys_[b.code] & kKeyPressedBit);
	case InputDevice::kMouse: {
		if (!mouse_) {
			return false;
		}
		return mouse_->IsButtonReleased(static_cast<MouseInput::Button>(b.code));
	}
	case InputDevice::kGamepad: {
		if (!gamepad_) {
			return false;
		}
		if (b.code == GamepadCode::kLT) {
			bool cur = gamepad_->GetLeftTrigger() >= kTriggerThreshold;
			return !cur && prevLTPressed_;
		}
		if (b.code == GamepadCode::kRT) {
			bool cur = gamepad_->GetRightTrigger() >= kTriggerThreshold;
			return !cur && prevRTPressed_;
		}
		return gamepad_->IsButtonReleased(static_cast<WORD>(b.code));
	}
	default:
		return false;
	}
}

//====================
// 最後に使った機器
//====================

void InputActionMap::UpdateLastDevice() {
	// 前フレームの状態を更新するため、両方とも必ず呼ぶ
	const bool keyboardMouseActive = DetectKeyboardMouseActivity();
	const bool gamepadActive = DetectGamepadActivity();

	// 同じフレームに両方あったときは今の機器のままにする
	if (keyboardMouseActive && !gamepadActive) {
		lastDevice_ = InputDeviceKind::kKeyboardMouse;
	} else if (gamepadActive && !keyboardMouseActive) {
		lastDevice_ = InputDeviceKind::kGamepad;
	}

	const InputDeviceKind reported = GetLastDevice();
	lastDeviceChanged_ = (reported != prevReportedDevice_);
	prevReportedDevice_ = reported;
}

InputDeviceKind InputActionMap::GetLastDevice() const {
	// つながっていないパッドのボタンは出さない
	if (!gamepad_ || !gamepad_->IsConnected()) {
		return InputDeviceKind::kKeyboardMouse;
	}
	return lastDevice_;
}

void InputActionMap::SetLastDevice(InputDeviceKind kind) {
	lastDevice_ = kind;
}

bool InputActionMap::DetectKeyboardMouseActivity() {
	bool active = false;

	// キーボード：どれかのキーを押した瞬間
	if (keyboard_) {
		for (int i = 0; i < kKeyCount; ++i) {
			if ((keyboard_->keys_[i] & kKeyPressedBit) && !(keyboard_->preKeys_[i] & kKeyPressedBit)) {
				active = true;
				break;
			}
		}
	}

	if (mouse_) {
		// ボタンを押した瞬間
		using B = MouseInput::Button;
		if (mouse_->IsButtonTriggered(B::kLeft) || mouse_->IsButtonTriggered(B::kRight) ||
			mouse_->IsButtonTriggered(B::kMiddle) || mouse_->IsButtonTriggered(B::kButton4)) {
			active = true;
		}
		// ホイール
		if (mouse_->GetDeltaWheel() != 0) {
			active = true;
		}
		// 移動：動き続けた量の合計がしきい値を超えたら。止まったら合計を 0 に戻す
		const long dx = mouse_->GetDeltaX();
		const long dy = mouse_->GetDeltaY();
		if (dx == 0 && dy == 0) {
			mouseMoveAccum_ = 0;
		} else {
			mouseMoveAccum_ += (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
			if (mouseMoveAccum_ >= kMouseMoveThreshold) {
				active = true;
			}
		}
	}

	return active;
}

bool InputActionMap::DetectGamepadActivity() {
	if (!gamepad_ || !gamepad_->IsConnected()) {
		prevLeftStickX_ = 0.0f;
		prevLeftStickY_ = 0.0f;
		prevRightStickX_ = 0.0f;
		prevRightStickY_ = 0.0f;
		prevLeftTriggerOn_ = false;
		prevRightTriggerOn_ = false;
		return false;
	}

	bool active = false;

	// ボタンを押した瞬間
	for (WORD btn : kActivityGamepadButtons) {
		if (gamepad_->IsButtonTriggered(btn)) {
			active = true;
			break;
		}
	}

	// トリガー：デッドゾーンを超えた瞬間（GetLeftTrigger はデッドゾーン補正済みで、内側なら 0）
	const bool leftTriggerOn = gamepad_->GetLeftTrigger() > 0.0f;
	const bool rightTriggerOn = gamepad_->GetRightTrigger() > 0.0f;
	if ((leftTriggerOn && !prevLeftTriggerOn_) || (rightTriggerOn && !prevRightTriggerOn_)) {
		active = true;
	}
	prevLeftTriggerOn_ = leftTriggerOn;
	prevRightTriggerOn_ = rightTriggerOn;

	// スティック：デッドゾーンの外に出た瞬間か、外で大きく動いたとき（GetLeftStick はデッドゾーン補正済み）
	const ControllerInput::StickInput& left = gamepad_->GetLeftStick();
	const ControllerInput::StickInput& right = gamepad_->GetRightStick();
	const float leftX = left.x * left.magnitude;
	const float leftY = left.y * left.magnitude;
	const float rightX = right.x * right.magnitude;
	const float rightY = right.y * right.magnitude;
	if (IsStickActive(leftX, leftY, prevLeftStickX_, prevLeftStickY_) ||
		IsStickActive(rightX, rightY, prevRightStickX_, prevRightStickY_)) {
		active = true;
	}
	prevLeftStickX_ = leftX;
	prevLeftStickY_ = leftY;
	prevRightStickX_ = rightX;
	prevRightStickY_ = rightY;

	return active;
}

//====================
// 操作表示の文字
//====================

PhysicalBinding InputActionMap::FindBindingOfKind(int actionId, InputDeviceKind kind) const {
	const Slots& slots = GetSlots(actionId);
	for (const auto& b : slots.bindings) {
		if (!b.IsEmpty() && b.IsKind(kind)) {
			return b;
		}
	}
	return PhysicalBinding{};
}

std::string InputActionMap::GetActionDisplayName(int actionId, InputDeviceKind kind) const {
	return PhysicalBinding::GetDisplayName(FindBindingOfKind(actionId, kind));
}

std::string InputActionMap::GetActionDisplayName(int actionId) const {
	return GetActionDisplayName(actionId, GetLastDevice());
}

InputPromptLabel InputActionMap::GetActionPrompt(int actionId, InputDeviceKind kind) const {
	return PhysicalBinding::GetPromptLabel(FindBindingOfKind(actionId, kind));
}

InputPromptLabel InputActionMap::GetActionPrompt(int actionId) const {
	return GetActionPrompt(actionId, GetLastDevice());
}

} // namespace ArcanaEngine
