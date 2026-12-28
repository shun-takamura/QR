#include "Enemy/Boss/BossIdleState.h"
#include "Enemy/Boss/Action/BossAttackMelee.h"
#include "Enemy/Boss/Action/BossAttackRanged.h"
#include "Enemy/Boss/Action/BossMoveApproach.h"
#include "Enemy/Boss/Action/BossMoveJumpOver.h"
#include "Enemy/Boss/Action/BossAttackSpread.h"
#include "Enemy/Boss/Action/BossAttackRadialBurst.h"
#include "Enemy/Boss/Action/BossAttackCharge.h"
#include "Enemy/Boss/Action/BossAttackSlam.h"
#include "Enemy/Boss/Action/BossRageRoar.h"
#include "Enemy/Boss/Action/BossAttackGravityOrb.h"
#include "Enemy/Boss/BossRig.h"
#include "Components/Gameplay.h"
#include "IImGuiEditable.h"
#include "SoundManager.h"
#include "Score/DifficultyProfile.h"
#include "Score/GameSession.h"
#include "Scene/GameScene.h"

using namespace ArcanaEngine;

namespace {
	// 攻撃を 1 つ作る関数（予兆の長さ [秒]、弾数、行動ごとの調整値）
	using AttackMaker = std::unique_ptr<IBossState>(*)(float telegraph, int bullets, const BossTuning& tuning);

	/// <summary>BossAttack.json に書く攻撃の名前と、それを作る関数の組</summary>
	struct AttackEntry {
		const char* name;
		AttackMaker make;
	};

	// 攻撃の名前の表。BossAttack.json の attacks[].name に書ける名前。攻撃を足したらここに 1 行足す
	constexpr AttackEntry kAttackTable[] = {
		{ "Melee",  [](float telegraph, int, const BossTuning& t) -> std::unique_ptr<IBossState> { return std::make_unique<BossAttackMelee>(telegraph, t.melee); } },
		{ "Slam",   [](float telegraph, int bullets, const BossTuning& t) -> std::unique_ptr<IBossState> { return std::make_unique<BossAttackSlam>(bullets, telegraph, t.slam); } },
		{ "Radial", [](float telegraph, int bullets, const BossTuning& t) -> std::unique_ptr<IBossState> { return std::make_unique<BossAttackRadialBurst>(bullets, telegraph, t.radial); } },
		{ "Charge", [](float telegraph, int, const BossTuning& t) -> std::unique_ptr<IBossState> { return std::make_unique<BossAttackCharge>(telegraph, t.charge); } },
		{ "Spread", [](float telegraph, int bullets, const BossTuning& t) -> std::unique_ptr<IBossState> { return std::make_unique<BossAttackSpread>(bullets, telegraph, t.spread); } },
		{ "Ranged", [](float telegraph, int, const BossTuning& t) -> std::unique_ptr<IBossState> { return std::make_unique<BossAttackRanged>(telegraph, t.ranged); } },
	};

	/// <summary>名前から攻撃を作る関数を引く</summary>
	/// <param name="name">攻撃の名前</param>
	/// <returns>作る関数。知らない名前なら nullptr</returns>
	AttackMaker FindAttackMaker(const std::string& name) {
		for (const AttackEntry& e : kAttackTable) {
			if (name == e.name) {
				return e.make;
			}
		}
		return nullptr;
	}

	/// <summary>名前で攻撃の番号を引く</summary>
	/// <param name="attacks">攻撃の表</param>
	/// <param name="name">攻撃の名前</param>
	/// <returns>番号。見つからなければ -1</returns>
	int FindAttackIndex(const std::vector<BossAttackDef>& attacks, const std::string& name) {
		for (size_t i = 0; i < attacks.size(); ++i) {
			if (attacks[i].name == name) {
				return static_cast<int>(i);
			}
		}
		return -1;
	}

	/// <summary>
	/// 必殺技 GravityOrb を使うか。HP がしきい値を切ったら 1 回（一撃で複数のしきい値を越えたら 1 回にまとめる）。
	/// ImGui の「今すぐ使う」も受ける
	/// </summary>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	/// <returns>使うなら true</returns>
	bool ShouldUseGravityOrb(BossStateContext& ctx) {
		BossGravityOrb* orb = ctx.scene ? ctx.scene->GetBossGravityOrb() : nullptr;
		if (!orb || orb->IsRunning()) {
			return false;
		}
		if (orb->ConsumeDebugTrigger()) {
			return true;
		}
		if (!ctx.boss) {
			return false;
		}
		const HP& hp = Gameplay::Of(ctx.boss).GetHP();
		if (!hp.enabled || hp.maxHP <= 0) {
			return false;
		}
		BossBrain& brain = *ctx.brain;
		const std::vector<float>& thresholds = brain.tuning.gravityOrbHpRatios;
		const int thresholdCount = static_cast<int>(thresholds.size());
		const float ratio = static_cast<float>(hp.currentHP) / static_cast<float>(hp.maxHP);
		if (brain.gravityOrbUses >= thresholdCount || ratio > thresholds[brain.gravityOrbUses]) {
			return false;
		}
		while (brain.gravityOrbUses < thresholdCount && ratio <= thresholds[brain.gravityOrbUses]) {
			++brain.gravityOrbUses;
		}
		return true;
	}
}

std::unique_ptr<IBossState> BossIdleState::Update(float dt, BossStateContext& ctx) {
	(void)dt;
	BossBrain& brain = *ctx.brain;
	if (brain.standDown) {
		return nullptr;
	}
	if (brain.debug.enabled) {
		return UpdateDebug(ctx);
	}

	std::uniform_real_distribution<float> dist(0.0f, 1.0f);
	const bool rage = IsRage(ctx);

	// 必殺技 GravityOrb（HP のしきい値で。終わった後はいつもの間隔を空ける）
	if (ShouldUseGravityOrb(ctx)) {
		brain.attackCooldown = brain.tuning.attackCooldownBase;
		return std::make_unique<BossAttackGravityOrb>(brain.tuning.gravityOrb);
	}
	// 発狂した最初の 1 回は咆哮
	if (rage && !brain.rageEntered) {
		brain.rageEntered = true;
		brain.attackCooldown = brain.tuning.afterRoarAttackCooldown;
		return std::make_unique<BossRageRoar>(brain.tuning.roar);
	}
	// クールタイムが明けていれば確率で攻撃
	if (brain.attackCooldown <= 0.0f && dist(brain.rng) < (rage ? brain.tuning.rageAttackChance : brain.tuning.attackChance)) {
		brain.attackCooldown = (rage ? brain.tuning.rageAttackCooldown : brain.tuning.attackCooldownBase)
			* ctx.scene->GetGameSession()->GetDifficultyProfile()->GetBossCooldownScale();
		return SelectAttack(ctx, rage);
	}
	// 攻撃しないときは移動（ジャンプで飛び越える or 近づく）
	return SelectMove(ctx);
}

std::unique_ptr<IBossState> BossIdleState::SelectMove(BossStateContext& ctx) {
	BossBrain& brain = *ctx.brain;
	std::uniform_real_distribution<float> dist(0.0f, 1.0f);
	if (brain.jumpCooldown <= 0.0f && dist(brain.rng) < brain.tuning.jumpChance) {
		brain.jumpCooldown = brain.tuning.jumpCooldownBase;
		return std::make_unique<BossMoveJumpOver>(brain.tuning.jumpOver);
	}
	return std::make_unique<BossMoveApproach>(brain.tuning.approach);
}

std::unique_ptr<IBossState> BossIdleState::UpdateDebug(BossStateContext& ctx) {
	BossBrain& brain = *ctx.brain;
	BossDebugControl& debug = brain.debug;
	// GravityOrb の ImGui の「今すぐ使う」は、Debug の間も受ける（HP のしきい値での自動発動はしない）
	BossGravityOrb* orb = ctx.scene ? ctx.scene->GetBossGravityOrb() : nullptr;
	if (orb && !orb->IsRunning() && orb->ConsumeDebugTrigger()) {
		brain.attackCooldown = brain.tuning.attackCooldownBase;
		return std::make_unique<BossAttackGravityOrb>(brain.tuning.gravityOrb);
	}
	if (debug.allowedAttacks.empty()) {
		debug.fireNow = false;
	} else {
		std::uniform_real_distribution<float> dist(0.0f, 1.0f);
		const bool rage = IsRage(ctx);
		const bool ready = brain.attackCooldown <= 0.0f && dist(brain.rng) < (rage ? brain.tuning.rageAttackChance : brain.tuning.attackChance);
		if (debug.fireNow || ready) {
			debug.fireNow = false;
			brain.attackCooldown = (rage ? brain.tuning.rageAttackCooldown : brain.tuning.attackCooldownBase)
				* ctx.scene->GetGameSession()->GetDifficultyProfile()->GetBossCooldownScale();
			return SelectAttack(ctx, rage);
		}
	}
	if (debug.allowMove) {
		return SelectMove(ctx);
	}
	// 移動しない：待機のまま（次のフレームにまた選ぶ）
	return nullptr;
}

std::unique_ptr<IBossState> BossIdleState::SelectAttack(BossStateContext& ctx, bool rage) {
	BossBrain& brain = *ctx.brain;
	const std::vector<BossAttackDef>& attacks = brain.tuning.attacks;
	if (attacks.empty()) {
		brain.telegraphDef = BossTelegraphDef{};
		return std::make_unique<BossAttackRanged>(BossAttackRanged::kDefaultTelegraphTime, brain.tuning.ranged);
	}

	// 重み。近接レンジ内は近距離技中心、レンジ外は弾幕中心
	const bool inMeleeRange = IsPlayerInMeleeRange(ctx);
	std::vector<float> weights(attacks.size());
	for (size_t i = 0; i < attacks.size(); ++i) {
		weights[i] = inMeleeRange ? attacks[i].nearWeight : attacks[i].farWeight;
	}
	// 腕が両方壊れたら、腕を使う攻撃の重みは armLostTo の攻撃へ渡す
	if (ctx.rig && !ctx.rig->HasAnyArm()) {
		for (size_t i = 0; i < attacks.size(); ++i) {
			if (attacks[i].armLostTo.empty()) {
				continue;
			}
			const int to = FindAttackIndex(attacks, attacks[i].armLostTo);
			if (to >= 0) {
				weights[static_cast<size_t>(to)] += weights[i];
			}
			weights[i] = 0.0f;
		}
	}

	// Debug の指示：チェックしていない攻撃は選ばない
	const bool debugFilter = brain.debug.enabled;
	std::vector<size_t> allowed;
	if (debugFilter) {
		const std::vector<std::string>& names = brain.debug.allowedAttacks;
		for (size_t i = 0; i < attacks.size(); ++i) {
			if (std::find(names.begin(), names.end(), attacks[i].name) != names.end()) {
				allowed.push_back(i);
			} else {
				weights[i] = 0.0f;
			}
		}
	}

	float total = 0.0f;
	for (float w : weights) {
		total += w;
	}
	// 抽選から漏れた時（重みが全部 0・誤差）は最後の攻撃。Debug の指示があれば、チェックした攻撃から同じ確率で選ぶ
	// （近接レンジの内外で重みが 0 の攻撃もチェックしていれば出す）
	size_t kind = attacks.size() - 1;
	if (debugFilter && total <= 0.0f && !allowed.empty()) {
		std::uniform_int_distribution<size_t> pick(0, allowed.size() - 1);
		kind = allowed[pick(brain.rng)];
	} else if (total > 0.0f) {
		std::uniform_real_distribution<float> dist(0.0f, total);
		float r = dist(brain.rng);
		for (size_t i = 0; i < weights.size(); ++i) {
			if (r < weights[i]) {
				kind = i;
				break;
			}
			r -= weights[i];
		}
	}

	const BossAttackDef& def = attacks[kind];
	const float telegraph = def.telegraph * (rage ? brain.tuning.rageTelegraphScale : 1.0f);
	const int bullets = def.bullets[rage ? 1 : 0];
	brain.telegraphDef = def.cue;
	if (!def.cue.sound.empty()) {
		SoundManager::GetInstance()->Play2DSound(def.cue.sound);
	}
	if (AttackMaker make = FindAttackMaker(def.name)) {
		return make(telegraph, bullets, brain.tuning);
	}
	return std::make_unique<BossAttackRanged>(telegraph, brain.tuning.ranged);
}

bool BossIdleState::IsRage(const BossStateContext& ctx) {
	if (!ctx.boss) {
		return false;
	}
	const HP& hp = Gameplay::Of(ctx.boss).GetHP();
	if (!hp.enabled || hp.maxHP <= 0) {
		return false;
	}
	return static_cast<float>(hp.currentHP) <= static_cast<float>(hp.maxHP) * ctx.brain->tuning.rageHpRatio;
}

bool BossIdleState::IsPlayerInMeleeRange(const BossStateContext& ctx) {
	if (!ctx.boss || !ctx.player) {
		return false;
	}
	const Vector3* bp = ctx.boss->GetEditableTranslate();
	const Vector3* pp = ctx.player->GetEditableTranslate();
	if (!bp || !pp) {
		return false;
	}
	const float dx = pp->x - bp->x;
	const float dz = pp->z - bp->z;
	const float range = ctx.brain->tuning.meleeRange;
	return (dx * dx + dz * dz) <= range * range;
}
