#include "InputManager.h"
#include "WindowsApplication.h"
#include "KeyboardInput.h"
#include "MouseInput.h"
#include "ControllerInput.h"
#include "InputAction.h"
#include <cassert>

namespace ArcanaEngine {

InputManager::InputManager() {
}

InputManager::~InputManager() {
	Finalize();
}

void InputManager::Initialize(WindowsApplication* winApp) {
	assert(winApp);
	winApp_ = winApp;

	//==============================
	// DirectInputの初期化（1回だけ）
	//==============================
	[[maybe_unused]] HRESULT hr = DirectInput8Create(
		winApp->GetInstanceHandle(),
		DIRECTINPUT_VERSION,
		IID_IDirectInput8,
		(void**)&directInput_,
		nullptr
	);
	assert(SUCCEEDED(hr));

	//==============================
	// 各入力デバイスの初期化
	//==============================

	// キーボード
	keyboard_ = std::make_unique<KeyboardInput>();
	keyboard_->Initialize(winApp, directInput_.Get());

	// マウス
	mouse_ = std::make_unique<MouseInput>();
	mouse_->Initialize(winApp, directInput_.Get());

	// コントローラー（XInputなのでDirectInput不要）
	controller_ = std::make_unique<ControllerInput>(0);

	// 論理アクション層（デバイスは借りるだけ）
	actionMap_ = std::make_unique<InputActionMap>();
	actionMap_->SetDevices(keyboard_.get(), mouse_.get(), controller_.get());
}

void InputManager::Update() {
	// アクション層の前処理（LT/RT の前フレ状態キャプチャ。デバイス Update より前に呼ぶ）
	if (actionMap_) {
		actionMap_->BeginFrame();
	}

	// 各デバイスの更新
	if (keyboard_) {
		keyboard_->Update();
	}
	if (mouse_) {
		mouse_->Update();
	}
	if (controller_) {
		controller_->Update();
	}

	// 最後に使った機器の判定（UI の操作表示の切り替え用。各デバイスの Update の後に呼ぶ）
	if (actionMap_) {
		actionMap_->UpdateLastDevice();
	}
}

void InputManager::Finalize() {
	// デバイスを借りているアクション層を先に解放する
	actionMap_.reset();

	// 各デバイスの解放（DirectInput より先に、作った時と逆の順で）
	controller_.reset();
	mouse_.reset();
	keyboard_.reset();

	// DirectInputの解放（ComPtrなので自動解放されるが、デバイスの後に手放すよう明示的にリセット）
	directInput_.Reset();
}

} // namespace ArcanaEngine
