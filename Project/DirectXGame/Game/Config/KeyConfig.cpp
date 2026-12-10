#include "KeyConfig.h"

#include "GameActions.h"
#include "InputAction.h"
#include "PhysicalBinding.h"
#include "Json/JsonValue.h"
#include "Json/JsonParser.h"
#include "Json/JsonTuningIO.h"
#include "Log.h"

#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>
#include <Windows.h>
#include <XInput.h>

#include <filesystem>

using namespace ArcanaEngine;

namespace {
	constexpr const char* kDefaultPath = "Resources/Json/Setting/keyconfig.default.json";
	constexpr const char* kUserPath    = "Resources/Json/Setting/keyconfig.user.json";

	/// <summary>1 行で「アクション名, スロット0, スロット1」をバインドする</summary>
	/// <param name="map">書き込み先のアクションマップ</param>
	/// <param name="a">アクション</param>
	/// <param name="primary">スロット 0 の入力</param>
	/// <param name="secondary">スロット 1 の入力（省略で空＝割り当てなし）</param>
	void Set(InputActionMap& map, Action a, PhysicalBinding primary, PhysicalBinding secondary = {}) {
		map.Bind(static_cast<int>(a), 0, primary);
		map.Bind(static_cast<int>(a), 1, secondary);
	}

	/// <summary>バインド設定を JSON にする（アクション名 → 入力の文字列の配列）</summary>
	/// <param name="map">書き出すアクションマップ</param>
	/// <returns>JSON オブジェクト</returns>
	JsonValue BuildBindingsJson(const InputActionMap& map) {
		JsonValue bindings = JsonValue::MakeObject();
		for (int i = 0; i < static_cast<int>(Action::kCount); ++i) {
			Action a = static_cast<Action>(i);
			const auto& slots = map.GetSlots(i);

			JsonValue arr = JsonValue::MakeArray();
			for (const auto& b : slots.bindings) {
				std::string s = b.ToString();
				if (!s.empty()) {
					arr.Push(JsonValue(std::move(s)));
				}
			}
			bindings[std::string(GetActionName(a))] = std::move(arr);
		}
		return bindings;
	}

	/// <summary>JSON のバインド設定をアクションマップへ当てる。配列に無いスロットは割り当てを外す</summary>
	/// <param name="bindings">アクション名 → 入力の文字列の配列（オブジェクトでなければ何もしない）</param>
	/// <param name="map">書き込み先のアクションマップ</param>
	void ApplyBindingsJson(const JsonValue& bindings, InputActionMap& map) {
		if (!bindings.IsObject()) {
			return;
		}
		const auto& obj = bindings.AsObject();
		for (const auto& [name, value] : obj) {
			Action a = ActionFromName(name);
			if (a == Action::kCount) {
				continue;
			}
			if (!value.IsArray()) {
				continue;
			}
			const auto& arr = value.AsArray();
			for (size_t slot = 0; slot < InputActionMap::kSlotCount; ++slot) {
				if (slot < arr.size() && arr[slot].IsString()) {
					map.Bind(static_cast<int>(a), slot,
						PhysicalBinding::FromString(arr[slot].AsString()));
				} else {
					map.Unbind(static_cast<int>(a), slot);
				}
			}
		}
	}

	/// <summary>キーコンフィグのファイルを 1 つ読み、バインドとオプションを当てる</summary>
	/// <param name="path">読むファイルパス</param>
	/// <param name="map">書き込み先のアクションマップ</param>
	/// <param name="options">書き込み先のオプション</param>
	/// <returns>読めたら true。ファイルが無い・パースに失敗したら false</returns>
	bool TryLoadFile(const char* path, InputActionMap& map, KeyConfig::Options& options) {
		if (!std::filesystem::exists(path)) {
			return false;
		}
		auto result = JsonParser::ParseFile(path);
		if (!result.success) {
			Log(std::string("[KeyConfig] Parse error in ") + path + ": " + result.errorMessage + "\n");
			return false;
		}
		const JsonValue& root = result.value;
		ApplyBindingsJson(root["bindings"], map);
		if (root["options"]["precisionAimMode"].IsString()) {
			options.precisionAimMode = root["options"]["precisionAimMode"].AsString();
		}
		return true;
	}
}

const char* KeyConfig::GetDefaultFilePath() { return kDefaultPath; }
const char* KeyConfig::GetUserFilePath()    { return kUserPath; }

void KeyConfig::ApplyHardcodedDefaults(InputActionMap& map) {
	map.Resize(static_cast<size_t>(Action::kCount));

	// ===== ゲームプレイ =====
	Set(map, Action::kFire,
		PhysicalBinding::Mouse(MouseCode::kLeft),
		PhysicalBinding::Gamepad(GamepadCode::kRT));
	Set(map, Action::kPrecisionAim,
		PhysicalBinding::Mouse(MouseCode::kRight),
		PhysicalBinding::Gamepad(GamepadCode::kLT));
	Set(map, Action::kMeleeStrong,
		PhysicalBinding::Keyboard(DIK_Q),
		PhysicalBinding::Gamepad(XINPUT_GAMEPAD_Y));
	Set(map, Action::kMeleeWeak,
		PhysicalBinding::Keyboard(DIK_E),
		PhysicalBinding::Gamepad(XINPUT_GAMEPAD_B));
	Set(map, Action::kDodge,
		PhysicalBinding::Keyboard(DIK_SPACE),
		PhysicalBinding::Gamepad(XINPUT_GAMEPAD_A));
	Set(map, Action::kHeal,
		PhysicalBinding::Keyboard(DIK_R),
		PhysicalBinding::Gamepad(XINPUT_GAMEPAD_X));
	// 必殺技は L3（R3 はカメラのロック、LB は盾。2026-11-30 ユーザー）
	Set(map, Action::kUltimate,
		PhysicalBinding::Keyboard(DIK_F),
		PhysicalBinding::Gamepad(XINPUT_GAMEPAD_LEFT_THUMB));
	Set(map, Action::kFlightSkill,
		PhysicalBinding::Keyboard(DIK_C),
		PhysicalBinding::Gamepad(XINPUT_GAMEPAD_RIGHT_SHOULDER));
	Set(map, Action::kLockCamButton,
		PhysicalBinding::Keyboard(DIK_TAB),
		PhysicalBinding::Gamepad(XINPUT_GAMEPAD_RIGHT_THUMB));
	// スタート演出のスキップ（SkipIntro）と同じ LShift だが、スキップは演出の間しか読まないのでぶつからない
	Set(map, Action::kShieldGuard,
		PhysicalBinding::Keyboard(DIK_LSHIFT),
		PhysicalBinding::Gamepad(XINPUT_GAMEPAD_LEFT_SHOULDER));
	Set(map, Action::kPause,
		PhysicalBinding::Keyboard(DIK_ESCAPE),
		PhysicalBinding::Gamepad(XINPUT_GAMEPAD_START));
	Set(map, Action::kViewToggle,
		PhysicalBinding::Keyboard(DIK_V),
		PhysicalBinding::Gamepad(XINPUT_GAMEPAD_BACK));
	// 回避（Dodge）と同じキーだが、機体確認の間しか読まないのでぶつからない
	Set(map, Action::kLaunch,
		PhysicalBinding::Keyboard(DIK_SPACE),
		PhysicalBinding::Gamepad(XINPUT_GAMEPAD_A));
	Set(map, Action::kSkipIntro,
		PhysicalBinding::Keyboard(DIK_LSHIFT),
		PhysicalBinding::Gamepad(XINPUT_GAMEPAD_Y));

	// ===== メニュー =====
	Set(map, Action::kMenuConfirm,
		PhysicalBinding::Keyboard(DIK_RETURN),
		PhysicalBinding::Gamepad(XINPUT_GAMEPAD_A));
	Set(map, Action::kMenuCancel,
		PhysicalBinding::Keyboard(DIK_BACK),
		PhysicalBinding::Gamepad(XINPUT_GAMEPAD_B));
	Set(map, Action::kMenuUp,
		PhysicalBinding::Keyboard(DIK_UP),
		PhysicalBinding::Gamepad(XINPUT_GAMEPAD_DPAD_UP));
	Set(map, Action::kMenuDown,
		PhysicalBinding::Keyboard(DIK_DOWN),
		PhysicalBinding::Gamepad(XINPUT_GAMEPAD_DPAD_DOWN));
	Set(map, Action::kMenuLeft,
		PhysicalBinding::Keyboard(DIK_LEFT),
		PhysicalBinding::Gamepad(XINPUT_GAMEPAD_DPAD_LEFT));
	Set(map, Action::kMenuRight,
		PhysicalBinding::Keyboard(DIK_RIGHT),
		PhysicalBinding::Gamepad(XINPUT_GAMEPAD_DPAD_RIGHT));
}

void KeyConfig::LoadAndApply(InputActionMap& map, Options& options) {
	ApplyHardcodedDefaults(map);

	// user → default の順で試す。先に当たったほうで上書きする。
	if (TryLoadFile(kUserPath, map, options)) {
		Log("[KeyConfig] Loaded user config\n");
		return;
	}
	if (TryLoadFile(kDefaultPath, map, options)) {
		Log("[KeyConfig] Loaded default config\n");
		return;
	}
	Log("[KeyConfig] Using hardcoded defaults (no config file found)\n");
}

bool KeyConfig::SaveUser(const InputActionMap& map, const Options& options) {
	// 保存先ディレクトリを作成
	std::filesystem::path path(kUserPath);
	if (path.has_parent_path()) {
		std::error_code ec;
		std::filesystem::create_directories(path.parent_path(), ec);
	}

	JsonValue root = JsonValue::MakeObject();
	root["profile"] = "user";
	root["bindings"] = BuildBindingsJson(map);

	JsonValue opts = JsonValue::MakeObject();
	opts["precisionAimMode"] = options.precisionAimMode;
	root["options"] = std::move(opts);

	return JsonTuning::SaveFile(kUserPath, root);
}
