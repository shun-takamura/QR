#pragma once

#include <array>
#include <string>
#include <vector>

#include "PhysicalBinding.h"

namespace ArcanaEngine {

class KeyboardInput;
class MouseInput;
class ControllerInput;

/// <summary>
/// 論理アクション層。
/// 「Action ID（整数）」と「物理バインド最大2つ」のマップを持ち、
/// 物理デバイスを参照して Pressed/Triggered/Released を返す。
/// ゲーム固有のアクション enum は Game 側で定義し、int にキャストして渡す。
/// </summary>
class InputActionMap {
public:
	/// <summary>
	/// 1アクションあたりのバインドスロット数（プライマリ + セカンダリ）。
	/// </summary>
	static constexpr size_t kSlotCount = 2;

	struct Slots {
		std::array<PhysicalBinding, kSlotCount> bindings{};
	};

public:
	/// <summary>
	/// 物理入力デバイスを紐付ける。Update より前に必ず呼ぶ。
	/// </summary>
	/// <param name="keyboard">キーボード</param>
	/// <param name="mouse">マウス</param>
	/// <param name="gamepad">コントローラー</param>
	void SetDevices(KeyboardInput* keyboard, MouseInput* mouse, ControllerInput* gamepad);

	/// <summary>
	/// 扱うアクション数を確保する（今のバインドはすべて消える）
	/// </summary>
	/// <param name="actionCount">アクション数</param>
	void Resize(size_t actionCount);

	/// <summary>
	/// フレーム開始時の前処理。
	/// 各物理デバイスの Update を呼ぶ直前に1回呼ぶ。
	/// LT/RT のような「自前で前フレ状態を持つ」入力の prev を更新する。
	/// </summary>
	void BeginFrame();

	/// <summary>扱うアクション数</summary>
	/// <returns>アクション数</returns>
	size_t Size() const { return actions_.size(); }

	/// <summary>
	/// 指定スロットにバインドを設定する（Empty を渡せばクリア。範囲外の ID・スロットは無視）
	/// </summary>
	/// <param name="actionId">アクション ID</param>
	/// <param name="slot">スロット（0=プライマリ, 1=セカンダリ）</param>
	/// <param name="binding">割り当てる物理入力</param>
	void Bind(int actionId, size_t slot, PhysicalBinding binding);

	/// <summary>指定スロットのバインドをクリアする（範囲外の ID・スロットは無視）</summary>
	/// <param name="actionId">アクション ID</param>
	/// <param name="slot">スロット（0=プライマリ, 1=セカンダリ）</param>
	void Unbind(int actionId, size_t slot);

	/// <summary>
	/// 指定アクションのバインドを取得する
	/// </summary>
	/// <param name="actionId">アクション ID</param>
	/// <returns>バインド（範囲外の ID なら空のスロット）</returns>
	const Slots& GetSlots(int actionId) const;

	//====================
	// 入力問い合わせ（いずれかのスロットが反応していれば true）
	//====================

	/// <summary>押下中か</summary>
	/// <param name="actionId">アクション ID</param>
	/// <returns>どれかのスロットが押下中なら true（範囲外の ID は false）</returns>
	bool IsPressed(int actionId) const;

	/// <summary>この frame で押された瞬間か（前フレ未押下 → 今フレ押下）</summary>
	/// <param name="actionId">アクション ID</param>
	/// <returns>どれかのスロットが押された瞬間なら true（範囲外の ID は false）</returns>
	bool IsTriggered(int actionId) const;

	/// <summary>この frame で離された瞬間か</summary>
	/// <param name="actionId">アクション ID</param>
	/// <returns>どれかのスロットが離された瞬間なら true（範囲外の ID は false）</returns>
	bool IsReleased(int actionId) const;

	/// <summary>
	/// アクション登録に関係なく、何らかの物理入力（キー/マウスボタン/コントローラーボタン/トリガー）が
	/// この frame で押された瞬間か。タイトルの「Press Any Button」用。
	/// </summary>
	/// <returns>何か押された瞬間なら true</returns>
	bool AnyInputTriggered() const;

	//====================
	// 最後に使った機器（UI の操作表示の切り替え用。Documents/Tasks/28_InputPrompt.md）
	//====================

	/// <summary>
	/// 最後に入力があった機器を更新する。各物理デバイスの Update（リプレイ再生中は ApplyReplay）の後に毎フレーム 1 回呼ぶ。
	/// InputManager::Update と ReplaySystem::AdvanceReplay が呼ぶので、ゲーム側からは呼ばない。
	/// </summary>
	void UpdateLastDevice();

	/// <summary>
	/// 最後に入力があった機器。UI の操作表示はこれに合わせる。
	/// パッドがつながっていない間は、覚えている値に関係なく KeyboardMouse を返す。
	/// </summary>
	/// <returns>機器のまとまり</returns>
	InputDeviceKind GetLastDevice() const;

	/// <summary>このフレームで GetLastDevice の値が変わったか（表示を作り直すきっかけ用。パッドの抜き差しも含む）</summary>
	/// <returns>変わったフレームだけ true</returns>
	bool IsLastDeviceChanged() const { return lastDeviceChanged_; }

	/// <summary>最後に使った機器を強制的に決める（オプション画面・デバッグ用）</summary>
	/// <param name="kind">機器のまとまり</param>
	void SetLastDevice(InputDeviceKind kind);

	//====================
	// 操作表示の文字（割り当てから引くので、キーコンフィグを変えれば表示も変わる）
	//====================

	/// <summary>
	/// アクションに割り当てた入力の表示名を返す。スロット 0 → 1 の順に見て、kind に合う最初の割り当てを使う。
	/// </summary>
	/// <param name="actionId">アクション ID（ゲーム側の Action を int にしたもの）</param>
	/// <param name="kind">機器のまとまり</param>
	/// <returns>表示名（"SPACE" / "A" など。合う割り当てが無い・範囲外の ID なら空文字列）</returns>
	std::string GetActionDisplayName(int actionId, InputDeviceKind kind) const;

	/// <summary>最後に使った機器（GetLastDevice）での表示名を返す。UI はふつうこれを呼ぶ</summary>
	/// <param name="actionId">アクション ID</param>
	/// <returns>表示名（合う割り当てが無ければ空文字列）</returns>
	std::string GetActionDisplayName(int actionId) const;

	/// <summary>アクションに割り当てた入力の表示名と色を返す（パッドの A/B/X/Y は色付き）</summary>
	/// <param name="actionId">アクション ID</param>
	/// <param name="kind">機器のまとまり</param>
	/// <returns>表示 1 つ分（合う割り当てが無ければ text が空）</returns>
	InputPromptLabel GetActionPrompt(int actionId, InputDeviceKind kind) const;

	/// <summary>最後に使った機器での表示名と色を返す</summary>
	/// <param name="actionId">アクション ID</param>
	/// <returns>表示 1 つ分（合う割り当てが無ければ text が空）</returns>
	InputPromptLabel GetActionPrompt(int actionId) const;

	//====================
	// 物理デバイスへの直接アクセス（リバインドUI用：次に押されたキーをキャプチャするなど）
	//====================
	/// <summary>紐付けたキーボード</summary>
	/// <returns>キーボード（未設定なら nullptr）</returns>
	KeyboardInput* GetKeyboard() const { return keyboard_; }
	/// <summary>紐付けたマウス</summary>
	/// <returns>マウス（未設定なら nullptr）</returns>
	MouseInput* GetMouse() const { return mouse_; }
	/// <summary>紐付けたコントローラー</summary>
	/// <returns>コントローラー（未設定なら nullptr）</returns>
	ControllerInput* GetGamepad() const { return gamepad_; }

private:
	/// <summary>1 つの物理入力が押下中か（LT/RT はトリガー値 0.5 以上で押下）</summary>
	/// <param name="b">物理入力</param>
	/// <returns>押下中なら true（Empty・デバイス未設定なら false）</returns>
	bool IsBindingPressed(PhysicalBinding b) const;
	/// <summary>1 つの物理入力が押された瞬間か（LT/RT は BeginFrame で控えた前フレの状態と比べる）</summary>
	/// <param name="b">物理入力</param>
	/// <returns>押された瞬間なら true（Empty・デバイス未設定なら false）</returns>
	bool IsBindingTriggered(PhysicalBinding b) const;
	/// <summary>1 つの物理入力が離された瞬間か（LT/RT は BeginFrame で控えた前フレの状態と比べる）</summary>
	/// <param name="b">物理入力</param>
	/// <returns>離された瞬間なら true（Empty・デバイス未設定なら false）</returns>
	bool IsBindingReleased(PhysicalBinding b) const;

private:
	std::vector<Slots> actions_;
	KeyboardInput* keyboard_ = nullptr;
	MouseInput* mouse_ = nullptr;
	ControllerInput* gamepad_ = nullptr;

	/// <summary>アクションのスロットから kind に合う最初の割り当てを探す</summary>
	/// <param name="actionId">アクション ID</param>
	/// <param name="kind">機器のまとまり</param>
	/// <returns>割り当て（無ければ Empty）</returns>
	PhysicalBinding FindBindingOfKind(int actionId, InputDeviceKind kind) const;

	/// <summary>キーボード・マウスにこのフレーム入力があったか（マウスの移動はしきい値を超えた時だけ）</summary>
	/// <returns>入力があれば true</returns>
	bool DetectKeyboardMouseActivity();

	/// <summary>パッドにこのフレーム入力があったか（ボタン・トリガー・スティックはデッドゾーンを超えた時だけ）</summary>
	/// <returns>入力があれば true</returns>
	bool DetectGamepadActivity();

	// 空スロット返却用
	static const Slots kEmptySlots;

	// LT/RT のような自前管理が必要なアナログ入力の前フレーム押下状態
	bool prevLTPressed_ = false;
	bool prevRTPressed_ = false;

	// 最後に使った機器
	InputDeviceKind lastDevice_ = InputDeviceKind::kGamepad; // 初期値はパッド（コンシューマー向けの方針）
	InputDeviceKind prevReportedDevice_ = InputDeviceKind::kGamepad; // 前フレームに GetLastDevice が返した値
	bool lastDeviceChanged_ = false;
	long mouseMoveAccum_ = 0;          // 動き続けている間のマウスの移動量の合計（止まったら 0 に戻す）
	float prevLeftStickX_ = 0.0f;      // 前フレームの左スティック（デッドゾーン補正済み）
	float prevLeftStickY_ = 0.0f;
	float prevRightStickX_ = 0.0f;     // 前フレームの右スティック（デッドゾーン補正済み）
	float prevRightStickY_ = 0.0f;
	bool prevLeftTriggerOn_ = false;   // 前フレームに左トリガーがデッドゾーンを超えていたか
	bool prevRightTriggerOn_ = false;  // 前フレームに右トリガーがデッドゾーンを超えていたか
};

} // namespace ArcanaEngine
