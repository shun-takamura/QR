#include "Enemy/Boss/BossStateMachine.h"
#include "Enemy/Boss/BossIdleState.h"
#include "Json/JsonValue.h"
#include "Json/JsonTuningIO.h"
#include "Log.h"

using namespace ArcanaEngine;

namespace {
	// ボスの行動の選び方の調整値
	constexpr const char* kTuningPath = "Resources/Json/Tuning/BossAttack.json";
	// 弾数の並び（通常 / 発狂）の数
	constexpr size_t kBulletLevelCount = 2;

	using JsonTuning::ReadFloat;

	/// <summary>攻撃 1 種類ぶんを読む</summary>
	/// <param name="node">attacks[] の 1 要素</param>
	/// <returns>攻撃のデータ</returns>
	BossAttackDef ReadAttack(const JsonValue& node) {
		BossAttackDef def;
		def.name = node["name"].AsString(std::string());
		ReadFloat(node, "nearWeight", def.nearWeight);
		ReadFloat(node, "farWeight", def.farWeight);
		ReadFloat(node, "telegraph", def.telegraph);
		const JsonValue& bullets = node["bullets"];
		for (size_t i = 0; bullets.IsArray() && i < bullets.Size() && i < kBulletLevelCount; ++i) {
			def.bullets[i] = static_cast<int>(bullets[i].AsInt(def.bullets[i]));
		}
		JsonTuning::Load(node["cue"], def.cue);
		def.armLostTo = node["armLostTo"].AsString(std::string());
		return def;
	}
}

BossStateMachine::BossStateMachine()
	: current_(std::make_unique<BossIdleState>()) {
	brain_.tuning = LoadTuning();
}

BossTuning BossStateMachine::LoadTuning() {
	BossTuning tuning;
	JsonValue loaded;
	if (!JsonTuning::LoadFile(kTuningPath, loaded)) {
		Log(std::string("BossStateMachine: ") + kTuningPath + " が無いか読めない");
		return tuning;
	}
	const JsonValue& root = loaded;
	const JsonValue& brain = root["brain"];
	if (brain.IsObject()) {
		ReadFloat(brain, "attackCooldownBase", tuning.attackCooldownBase);
		ReadFloat(brain, "attackChance", tuning.attackChance);
		ReadFloat(brain, "rageHpRatio", tuning.rageHpRatio);
		ReadFloat(brain, "rageAttackCooldown", tuning.rageAttackCooldown);
		ReadFloat(brain, "rageAttackChance", tuning.rageAttackChance);
		ReadFloat(brain, "rageTelegraphScale", tuning.rageTelegraphScale);
		ReadFloat(brain, "meleeRange", tuning.meleeRange);
		ReadFloat(brain, "jumpCooldownBase", tuning.jumpCooldownBase);
		ReadFloat(brain, "jumpChance", tuning.jumpChance);
		ReadFloat(brain, "afterRoarAttackCooldown", tuning.afterRoarAttackCooldown);
		ReadFloat(brain, "afterStaggerAttackCooldown", tuning.afterStaggerAttackCooldown);
		const JsonValue& ratios = brain["gravityOrbHpRatios"];
		if (ratios.IsArray()) {
			tuning.gravityOrbHpRatios.clear();
			for (size_t i = 0; i < ratios.Size(); ++i) {
				tuning.gravityOrbHpRatios.push_back(static_cast<float>(ratios[i].AsDouble()));
			}
		}
	}
	const JsonValue& attacks = root["attacks"];
	for (size_t i = 0; attacks.IsArray() && i < attacks.Size(); ++i) {
		if (attacks[i].IsObject()) {
			tuning.attacks.push_back(ReadAttack(attacks[i]));
		}
	}
	// 行動ごとの調整値（無い欄・キーは構造体の初期値のまま）
	const JsonValue& actions = root["actions"];
	JsonTuning::Load(actions["Melee"], tuning.melee);
	JsonTuning::Load(actions["Slam"], tuning.slam);
	JsonTuning::Load(actions["Radial"], tuning.radial);
	JsonTuning::Load(actions["Charge"], tuning.charge);
	JsonTuning::Load(actions["Spread"], tuning.spread);
	JsonTuning::Load(actions["Ranged"], tuning.ranged);
	JsonTuning::Load(actions["GravityOrb"], tuning.gravityOrb);
	JsonTuning::Load(actions["Approach"], tuning.approach);
	JsonTuning::Load(actions["JumpOver"], tuning.jumpOver);
	JsonTuning::Load(actions["Roar"], tuning.roar);
	JsonTuning::Load(actions["Stagger"], tuning.stagger);
	JsonTuning::Load(actions["Down"], tuning.down);
	return tuning;
}

BossStateMachine::~BossStateMachine() = default;

void BossStateMachine::Update(float dt, BossStateContext& ctx) {
	// 共有データを状態へ渡し、クールタイムを減らす
	ctx.brain = &brain_;
	if (brain_.attackCooldown > 0.0f) {
		brain_.attackCooldown -= dt;
	}
	if (brain_.jumpCooldown > 0.0f) {
		brain_.jumpCooldown -= dt;
	}

	// スタンの満タンも外からの出来事。受けられない状態（必殺技の最中など）の間は要求を残す。
	// 部位破壊と同じフレームなら、ダウンを先にする（ダウンはひるみで打ち切られない）
	if (downRequest_) {
		if (auto next = current_->OnStunFull(ctx)) {
			downRequest_ = false;
			ChangeState(std::move(next), ctx);
		}
	}

	// 部位破壊は外からの出来事。今の状態に知らせ、移る先（既定はひるみ）を状態に決めさせる
	if (staggerRequest_ >= 0.0f) {
		const float seconds = staggerRequest_;
		staggerRequest_ = -1.0f;
		if (auto next = current_->OnPartBroken(seconds, ctx)) {
			ChangeState(std::move(next), ctx);
		}
	}

	if (auto next = current_->Update(dt, ctx)) {
		ChangeState(std::move(next), ctx);
	}
}

void BossStateMachine::ChangeState(std::unique_ptr<IBossState> next, BossStateContext& ctx) {
	current_->OnExit(ctx);
	current_ = std::move(next);
	current_->OnEnter(ctx);
}
