#include "MouseInput.h"
#include "WindowsApplication.h"
#include <cassert>

namespace {
	// DirectInput のボタン状態で「押されている」を表すビット
	constexpr int kButtonPressedBit = 0x80;
	// 扱うマウスのボタンの数（左・右・中・ボタン4）
	constexpr int kButtonCount = 4;
}

MouseInput::MouseInput() {
	ZeroMemory(&currentState_, sizeof(currentState_));
	ZeroMemory(&previousState_, sizeof(previousState_));
	ZeroMemory(&screenPosition_, sizeof(screenPosition_));
	ZeroMemory(&clientPosition_, sizeof(clientPosition_));
}

MouseInput::~MouseInput() {
	ReleaseCursorClip();

	// マウスデバイスの解放（DirectInput より先に手放す）
	if (mouse_) {
		mouse_->Unacquire();
	}
	mouse_.Reset();

	// DirectInputの参照を手放す（共有している時は参照が 1 つ減るだけで、持ち主の分は残る）
	directInput_.Reset();
}

void MouseInput::Initialize(WindowsApplication* winApp, IDirectInput8* directInput) {
	assert(winApp);
	winApp_ = winApp;

	HRESULT hr;

	// DirectInputが渡されなかった場合は自分で作成
	if (directInput == nullptr) {
		hr = DirectInput8Create(
			winApp->GetInstanceHandle(),
			DIRECTINPUT_VERSION,
			IID_IDirectInput8,
			(void**)&directInput_,
			nullptr
		);
		assert(SUCCEEDED(hr));
	} else {
		// 渡されたDirectInputを使用（ComPtr に入れると参照が 1 つ増え、解放で 1 つ減る）
		directInput_ = directInput;
	}

	// マウスデバイスの生成
	hr = directInput_->CreateDevice(GUID_SysMouse, &mouse_, NULL);
	assert(SUCCEEDED(hr));

	// マウスの入力データ形式のセット
	hr = mouse_->SetDataFormat(&c_dfDIMouse);
	assert(SUCCEEDED(hr));

	// マウスの排他制御レベルのセット
	// DISCL_NONEXCLUSIVE : デバイスをこのアプリだけで占有しない
	// DISCL_FOREGROUND : フォアグラウンドウィンドウの場合のみ取得
	hr = mouse_->SetCooperativeLevel(
		winApp->GetHwnd(),
		DISCL_NONEXCLUSIVE | DISCL_FOREGROUND
	);
	assert(SUCCEEDED(hr));
}

void MouseInput::Update() {
	// 前フレームの状態を保存
	previousState_ = currentState_;

	// マウスデバイスからの入力を取得
	HRESULT hr = mouse_->Acquire();
	if (SUCCEEDED(hr)) {
		hr = mouse_->GetDeviceState(sizeof(currentState_), &currentState_);
		if (FAILED(hr)) {
			// 取得失敗時は状態をクリア
			ZeroMemory(&currentState_, sizeof(currentState_));
		}
	} else {
		// Acquire失敗時は状態をクリア
		ZeroMemory(&currentState_, sizeof(currentState_));
	}

	UpdateCursorClip();

	// スクリーン座標を取得
	GetCursorPos(&screenPosition_);

	// クライアント座標に変換
	clientPosition_ = screenPosition_;
	ScreenToClient(winApp_->GetHwnd(), &clientPosition_);
}

bool MouseInput::GetUIPosition(float& x, float& y) const {
	const float uiW = static_cast<float>(WindowsApplication::kUIWidth);
	const float uiH = static_cast<float>(WindowsApplication::kUIHeight);
	x = static_cast<float>(clientPosition_.x);
	y = static_cast<float>(clientPosition_.y);
	if (!winApp_) {
		return false;
	}

	// クライアントの大きさ＝スワップチェーンの大きさなので、描画側（DirectXCore::GetOutputRect）と同じ枠になる
	const WindowsApplication::OutputRect rect =
		WindowsApplication::ComputeOutputRect(winApp_->GetClientWidth(), winApp_->GetClientHeight());
	if (rect.width <= 0.0f || rect.height <= 0.0f) {
		return false;
	}
	x = (x - rect.x) * (uiW / rect.width);
	y = (y - rect.y) * (uiH / rect.height);
	return x >= 0.0f && y >= 0.0f && x < uiW && y < uiH;
}

void MouseInput::SetConfineCursor(bool confine) {
	confineCursor_ = confine;
	if (!confine) {
		ReleaseCursorClip();
	}
}

void MouseInput::UpdateCursorClip() {
	if (!winApp_ || !confineCursor_) {
		ReleaseCursorClip();
		return;
	}
	HWND hwnd = winApp_->GetHwnd();
	if (GetForegroundWindow() != hwnd || IsIconic(hwnd)) {
		ReleaseCursorClip();
		return;
	}

	// GetUIPosition と同じ枠（黒帯を除いたゲーム画面）をスクリーン座標にする
	const WindowsApplication::OutputRect rect =
		WindowsApplication::ComputeOutputRect(winApp_->GetClientWidth(), winApp_->GetClientHeight());
	if (rect.width <= 0.0f || rect.height <= 0.0f) {
		ReleaseCursorClip();
		return;
	}
	POINT topLeft{ static_cast<LONG>(rect.x), static_cast<LONG>(rect.y) };
	POINT bottomRight{ static_cast<LONG>(rect.x + rect.width), static_cast<LONG>(rect.y + rect.height) };
	ClientToScreen(hwnd, &topLeft);
	ClientToScreen(hwnd, &bottomRight);
	const RECT clip{ topLeft.x, topLeft.y, bottomRight.x, bottomRight.y };

	// ほかのアプリが外すこともあるので、範囲が同じでも今の閉じ込めと違えば掛け直す
	RECT current{};
	GetClipCursor(&current);
	if (cursorClipped_ && EqualRect(&clip, &clipRect_) && EqualRect(&clip, &current)) {
		return;
	}
	if (ClipCursor(&clip)) {
		clipRect_ = clip;
		cursorClipped_ = true;
	}
}

void MouseInput::ReleaseCursorClip() {
	if (!cursorClipped_) {
		return;
	}
	ClipCursor(nullptr);
	cursorClipped_ = false;
}

void MouseInput::ApplyReplay(LONG dx, LONG dy, LONG wheel, int btnMask) {
	// 前フレームの状態を保存（Triggered/Released 判定のため、通常 Update と同じ順序）
	previousState_ = currentState_;

	ZeroMemory(&currentState_, sizeof(currentState_));
	currentState_.lX = dx;
	currentState_.lY = dy;
	currentState_.lZ = wheel;
	currentState_.rgbButtons[0] = (btnMask & (1 << 0)) ? kButtonPressedBit : 0;
	currentState_.rgbButtons[1] = (btnMask & (1 << 1)) ? kButtonPressedBit : 0;
	currentState_.rgbButtons[2] = (btnMask & (1 << 2)) ? kButtonPressedBit : 0;
	currentState_.rgbButtons[3] = (btnMask & (1 << 3)) ? kButtonPressedBit : 0;
	// screen/client 座標は記録していないので据え置き。
}

bool MouseInput::IsButtonPressed(Button button) const {
	int index = static_cast<int>(button);
	if (index < 0 || index >= kButtonCount) {
		return false;
	}
	return (currentState_.rgbButtons[index] & kButtonPressedBit) != 0;
}

bool MouseInput::IsButtonTriggered(Button button) const {
	int index = static_cast<int>(button);
	if (index < 0 || index >= kButtonCount) {
		return false;
	}
	// 現在押されていて、前フレームは押されていなかった
	return ((currentState_.rgbButtons[index] & kButtonPressedBit) != 0) &&
		((previousState_.rgbButtons[index] & kButtonPressedBit) == 0);
}

bool MouseInput::IsButtonReleased(Button button) const {
	int index = static_cast<int>(button);
	if (index < 0 || index >= kButtonCount) {
		return false;
	}
	// 現在押されていなくて、前フレームは押されていた
	return ((currentState_.rgbButtons[index] & kButtonPressedBit) == 0) &&
		((previousState_.rgbButtons[index] & kButtonPressedBit) != 0);
}