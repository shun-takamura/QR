#include "ControllerInput.h"
#include <cmath>

namespace ArcanaEngine {

namespace {
	// トリガーの生の値の最大（XInput は 0〜255）
	constexpr int kTriggerMaxValue = 255;
	// スティックの生の値の最大（XInput は ±32767）
	constexpr float kStickMaxValue = 32767.0f;
}

ControllerInput::ControllerInput(DWORD controllerIndex)
	: controllerIndex_(controllerIndex)
{
	// 状態を初期化
	ZeroMemory(&currentState_, sizeof(currentState_));
	ZeroMemory(&previousState_, sizeof(previousState_));
}

ControllerInput::~ControllerInput() {
	// 振動を停止
	StopVibration();
}

void ControllerInput::Update() {
	// 前フレームの状態を保存
	previousState_ = currentState_;

	// 現在の状態を初期化
	ZeroMemory(&currentState_, sizeof(currentState_));

	// まず今のスロットを読む。
	DWORD result = XInputGetState(controllerIndex_, &currentState_);

	// まだ「実際に操作されているスロット」を掴んでいない、または今のスロットが切断された場合は
	// 0~3 を走査して、実際に入力が来ているスロットへ切り替える。
	// スロット0に固定ドリフト値で居座る幽霊パッド（電源OFFのBluetooth残骸・Steam Input等）が
	// conn=1 のまま存在しても、HasActivity で弾いて仮想パッド(ArcanaAutoPlayer/ViGEm)や人間の実パッドを拾える。
	// 一度掴んだら切断されるまで固定するので、通常プレイ中に別スロットへ勝手に奪われない。
	if (!activeSlotLocked_ || result != ERROR_SUCCESS) {
		for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i) {
			XINPUT_STATE probe{};
			if (XInputGetState(i, &probe) != ERROR_SUCCESS) {
				continue;
			}
			if (HasActivity(probe)) {
				controllerIndex_ = i;       // 以降はこのスロットを優先して読む
				currentState_ = probe;
				result = ERROR_SUCCESS;
				activeSlotLocked_ = true;
				break;
			}
		}
	}
	isConnected_ = (result == ERROR_SUCCESS);

	// スティック/トリガーの補正
	ProcessCurrentState();
}

void ControllerInput::ApplyReplay(bool connected, SHORT lx, SHORT ly, SHORT rx, SHORT ry,
	BYTE lt, BYTE rt, WORD buttons) {
	// 前フレームの状態を保存（Triggered/Released 判定のため）
	previousState_ = currentState_;

	// 記録した生値を currentState_ に流し込む（XInputGetState の代わり）
	ZeroMemory(&currentState_, sizeof(currentState_));
	isConnected_ = connected;
	currentState_.Gamepad.sThumbLX = lx;
	currentState_.Gamepad.sThumbLY = ly;
	currentState_.Gamepad.sThumbRX = rx;
	currentState_.Gamepad.sThumbRY = ry;
	currentState_.Gamepad.bLeftTrigger = lt;
	currentState_.Gamepad.bRightTrigger = rt;
	currentState_.Gamepad.wButtons = buttons;

	// 通常 Update と同じ補正処理を通す
	ProcessCurrentState();
}

bool ControllerInput::HasActivity(const XINPUT_STATE& state) {
	const XINPUT_GAMEPAD& g = state.Gamepad;
	// ボタンかトリガーが押されていれば操作中
	if (g.wButtons != 0) {
		return true;
	}
	if (g.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD ||
		g.bRightTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD) {
		return true;
	}
	// スティックはデッドゾーン超えのみ操作中とみなす（ドリフトは弾く）
	auto beyond = [](SHORT x, SHORT y, SHORT dz) {
		return (x * x + y * y) > (static_cast<int>(dz) * static_cast<int>(dz));
	};
	if (beyond(g.sThumbLX, g.sThumbLY, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE)) {
		return true;
	}
	if (beyond(g.sThumbRX, g.sThumbRY, XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE)) {
		return true;
	}
	return false;
}

void ControllerInput::ProcessCurrentState() {
	if (isConnected_) {
		// 左スティックの補正
		leftStick_ = ApplyCircularDeadZone(
			currentState_.Gamepad.sThumbLX,
			currentState_.Gamepad.sThumbLY,
			deadZone_.leftThumb
		);

		// 右スティックの補正
		rightStick_ = ApplyCircularDeadZone(
			currentState_.Gamepad.sThumbRX,
			currentState_.Gamepad.sThumbRY,
			deadZone_.rightThumb
		);

		// 左トリガーの補正
		BYTE rawLeftTrigger = currentState_.Gamepad.bLeftTrigger;
		if (rawLeftTrigger < deadZone_.leftTrigger) {
			leftTrigger_ = 0.0f;
		} else {
			leftTrigger_ = static_cast<float>(rawLeftTrigger - deadZone_.leftTrigger) /
				static_cast<float>(kTriggerMaxValue - deadZone_.leftTrigger);
		}

		// 右トリガーの補正
		BYTE rawRightTrigger = currentState_.Gamepad.bRightTrigger;
		if (rawRightTrigger < deadZone_.rightTrigger) {
			rightTrigger_ = 0.0f;
		} else {
			rightTrigger_ = static_cast<float>(rawRightTrigger - deadZone_.rightTrigger) /
				static_cast<float>(kTriggerMaxValue - deadZone_.rightTrigger);
		}
	} else {
		// 接続されていない場合は全ての値をリセット
		leftStick_ = {};
		rightStick_ = {};
		leftTrigger_ = 0.0f;
		rightTrigger_ = 0.0f;
	}
}

bool ControllerInput::IsButtonPressed(WORD button) const {
	return (currentState_.Gamepad.wButtons & button) != 0;
}

bool ControllerInput::IsButtonTriggered(WORD button) const {
	// 現在押されていて、前フレームは押されていなかった
	return ((currentState_.Gamepad.wButtons & button) != 0) &&
		((previousState_.Gamepad.wButtons & button) == 0);
}

bool ControllerInput::IsButtonReleased(WORD button) const {
	// 現在押されていなくて、前フレームは押されていた
	return ((currentState_.Gamepad.wButtons & button) == 0) &&
		((previousState_.Gamepad.wButtons & button) != 0);
}

void ControllerInput::SetVibration(WORD leftMotor, WORD rightMotor) {
	XINPUT_VIBRATION vibration{};
	vibration.wLeftMotorSpeed = leftMotor;
	vibration.wRightMotorSpeed = rightMotor;
	XInputSetState(controllerIndex_, &vibration);
}

void ControllerInput::StopVibration() {
	SetVibration(0, 0);
}

ControllerInput::StickInput ControllerInput::ApplyCircularDeadZone(SHORT rawX, SHORT rawY, SHORT deadZone) {
	StickInput result{};

	// スティックの倒れ具合（ベクトルの長さ）を計算
	float magnitude = std::sqrt(static_cast<float>(rawX * rawX + rawY * rawY));

	// デッドゾーン外にある場合
	if (magnitude > static_cast<float>(deadZone)) {
		// 最大値でクリップ（±32767）
		if (magnitude > kStickMaxValue) {
			magnitude = kStickMaxValue;
		}

		// デッドゾーン分を差し引く
		magnitude -= static_cast<float>(deadZone);

		// 0.0～1.0 に正規化
		result.magnitude = magnitude / (kStickMaxValue - static_cast<float>(deadZone));

		// 方向ベクトルを計算
		float rawMagnitude = std::sqrt(static_cast<float>(rawX * rawX + rawY * rawY));
		if (rawMagnitude > 0.0f) {
			result.x = static_cast<float>(rawX) / rawMagnitude;
			result.y = static_cast<float>(rawY) / rawMagnitude;
		}
	}
	// デッドゾーン内の場合は初期値（0）のまま

	return result;
}

} // namespace ArcanaEngine
