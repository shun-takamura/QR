#pragma once
#include <vector>
#include <memory>
#include <string>
#include "Commands/IEnemyCommand.h"

struct WaveEntry;
struct PrefabDef;

namespace EnemyCommandFactory {
	/// <summary>
	/// コマンド列を生成して返す。
	/// どの敵に何を積むかは Resources/Json/Tuning/EnemyBehavior.json のルール（enemyType とプレハブの movementType の組）で決める。
	/// ルールは上から順に見て、最初に当たったものを使う。どれにも当たらなければ空リストを返す（エラーにはしない）。
	/// </summary>
	/// <param name="entry">Wave のエントリ（enemyType で分ける）</param>
	/// <param name="prefab">敵のプレハブ（movementType を見る。nullptr ならエントリだけで決める）</param>
	/// <returns>実行順のコマンド列。種類が分からなければ空</returns>
	std::vector<std::unique_ptr<IEnemyCommand>> Create(const WaveEntry& entry, const PrefabDef* prefab = nullptr);
}
