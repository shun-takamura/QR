#include "EnemyCommandFactory.h"
#include "Wave/WaveDef.h"
#include "Components/Prefab.h"
#include "Commands/ShootAtPlayerCommand.h"
#include "Commands/RetreatCommand.h"
#include "Commands/ChargeRushCommand.h"
#include "Commands/SpawnDroneCommand.h"
#include "Commands/HoverStationCommand.h"
#include "Commands/ObstacleCommand.h"
#include "Commands/BeamAtPlayerCommand.h"
#include "Commands/ThrowBallCommand.h"
#include "Json/JsonParser.h"
#include "Json/JsonValue.h"
#include "Log.h"
#include <filesystem>

namespace {
	// 敵の行動のルールの表
	constexpr const char* kBehaviorPath = "Resources/Json/Tuning/EnemyBehavior.json";

	// コマンドを 1 つ作る関数
	using CommandMaker = std::unique_ptr<IEnemyCommand>(*)();

	/// <summary>コマンドを既定の値で作る</summary>
	/// <returns>作ったコマンド</returns>
	template <class T>
	std::unique_ptr<IEnemyCommand> MakeCommand() {
		return std::make_unique<T>();
	}

	/// <summary>JSON に書くコマンドの名前と、それを作る関数の組</summary>
	struct CommandEntry {
		const char* name;
		CommandMaker make;
	};

	// コマンドの名前の表。EnemyBehavior.json の commands に書ける名前。コマンドを足したらここに 1 行足す
	constexpr CommandEntry kCommandTable[] = {
		{ "Obstacle",      &MakeCommand<ObstacleCommand> },       // 谷の障害物（撃たない）
		{ "HoverStation",  &MakeCommand<HoverStationCommand> },   // 飛来→停止して攻撃
		{ "BeamAtPlayer",  &MakeCommand<BeamAtPlayerCommand> },   // 赤黒のビームを撃つ（27 番 §4）
		{ "ShootAtPlayer", &MakeCommand<ShootAtPlayerCommand> },  // 弾を撃ち続ける
		{ "SpawnDrone",    &MakeCommand<SpawnDroneCommand> },     // ザコを生成し続ける
		{ "ThrowBall",     &MakeCommand<ThrowBallCommand> },      // 抱えた球を投げ続ける（27 番 §6）
		{ "ChargeRush",    &MakeCommand<ChargeRushCommand> },     // スプライン終端で溜め→突進
		{ "Retreat",       &MakeCommand<RetreatCommand> },        // 退避トリガーで画面外へ
	};

	/// <summary>行動のルール 1 つ（EnemyBehavior.json の rules[] の 1 要素）</summary>
	struct BehaviorRule {
		std::string enemyType;                         // 空なら問わない
		bool hasMovement = false;                      // true なら movement が一致するプレハブだけに当たる
		MovementType movement = MovementType::SplineFollow;
		std::vector<CommandMaker> commands;            // 実行順
	};

	/// <summary>名前からコマンドを作る関数を引く</summary>
	/// <param name="name">コマンドの名前</param>
	/// <returns>作る関数。知らない名前なら nullptr</returns>
	CommandMaker FindCommandMaker(const std::string& name) {
		for (const CommandEntry& e : kCommandTable) {
			if (name == e.name) {
				return e.make;
			}
		}
		return nullptr;
	}

	/// <summary>EnemyBehavior.json からルールを読む</summary>
	/// <returns>上から順のルール。読めなければ空</returns>
	std::vector<BehaviorRule> LoadRules() {
		std::vector<BehaviorRule> rules;
		if (!std::filesystem::exists(kBehaviorPath)) {
			Log(std::string("EnemyCommandFactory: ") + kBehaviorPath + " が無い");
			return rules;
		}
		const auto result = JsonParser::ParseFile(kBehaviorPath);
		if (!result.success) {
			Log(std::string("EnemyCommandFactory: ") + kBehaviorPath + " を読めない");
			return rules;
		}
		const JsonValue& list = result.value["rules"];
		if (!list.IsArray()) {
			return rules;
		}
		for (size_t i = 0; i < list.Size(); ++i) {
			const JsonValue& r = list[i];
			if (!r.IsObject()) {
				continue;
			}
			BehaviorRule rule;
			rule.enemyType = r["enemyType"].AsString(std::string());
			const std::string& movement = r["movement"].AsString();
			rule.hasMovement = !movement.empty();
			rule.movement = MovementTypeFromStr(movement);
			const JsonValue& commands = r["commands"];
			for (size_t c = 0; commands.IsArray() && c < commands.Size(); ++c) {
				const std::string& name = commands[c].AsString();
				if (CommandMaker make = FindCommandMaker(name)) {
					rule.commands.push_back(make);
				} else {
					Log("EnemyCommandFactory: 知らないコマンド " + name);
				}
			}
			rules.push_back(std::move(rule));
		}
		return rules;
	}

	/// <summary>ルールの表を取得する（初めて呼ばれた時に 1 度だけ読む）</summary>
	/// <returns>上から順のルール</returns>
	const std::vector<BehaviorRule>& GetRules() {
		static const std::vector<BehaviorRule> rules = LoadRules();
		return rules;
	}

	/// <summary>ルールがこの敵に当たるか</summary>
	/// <param name="rule">ルール</param>
	/// <param name="entry">Wave のエントリ</param>
	/// <param name="prefab">敵のプレハブ（nullptr 可）</param>
	/// <returns>当たれば true</returns>
	bool Matches(const BehaviorRule& rule, const WaveEntry& entry, const PrefabDef* prefab) {
		if (!rule.enemyType.empty() && rule.enemyType != entry.enemyType) {
			return false;
		}
		if (rule.hasMovement) {
			if (!prefab || !prefab->hasMovement || prefab->movementType != rule.movement) {
				return false;
			}
		}
		return true;
	}
}

namespace EnemyCommandFactory {

	std::vector<std::unique_ptr<IEnemyCommand>> Create(const WaveEntry& entry, const PrefabDef* prefab) {
		std::vector<std::unique_ptr<IEnemyCommand>> cmds;
		for (const BehaviorRule& rule : GetRules()) {
			if (!Matches(rule, entry, prefab)) {
				continue;
			}
			for (CommandMaker make : rule.commands) {
				cmds.push_back(make());
			}
			break;
		}
		return cmds;
	}

}
