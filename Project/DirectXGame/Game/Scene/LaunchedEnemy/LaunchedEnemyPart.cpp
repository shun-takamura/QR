#include "LaunchedEnemyPart.h"

#include "Enemy/Rig/IEnemyRigHost.h"
#include "Scene/EnemyBall/EnemyBallPart.h"
#include "Scene/EnemyBarrier/EnemyBarrierPart.h"
#include "Scene/Beam/IPlayerBeamHost.h" // PlayerBeamHit
#include "IImGuiEditable.h"
#include "Components/Gameplay.h"
#include "Components/EntityTag.h"
#include "Effect/EffectManager.h"
#include "SoundManager.h"
#include "Json/JsonValue.h"
#include "Json/JsonTuningIO.h"
#include "MathUtility.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

#ifdef _DEBUG
#include "imgui.h"
#include "ImGuiInputString.h"
#endif

using namespace ArcanaEngine;

namespace {
	constexpr const char* kTuningPath = "Resources/Json/Tuning/LaunchedEnemy.json";
	// これより短いベクトルは長さ 0 とみなす
	constexpr float kNearZeroLength = 1e-5f;
	// 1 フレームでカメラがこれより大きく動いたら、跳んだ（シーク・場面の切り替え）として体を一緒に動かさない [m]
	constexpr float kCameraJumpDistance = 5.0f;
	// 見た目の回転の軸ごとの速さの比（同じ速さだと単調に見えるのでずらす）
	constexpr float kSpinRatioX = 1.0f;
	constexpr float kSpinRatioZ = 0.7f;
	// 死亡エフェクトのスロット名
	constexpr const char* kDeathSlot = "death";
	// 爆発の範囲は線分の判定で集めるので、中心を通るこの長さの線分にする（長さ 0 の線分は判定されない）[m]
	constexpr float kExplosionSegmentHalfLength = 0.05f;

	/// <summary>ダメージの持ち主（無ければ当たった判定の持ち主）</summary>
	/// <param name="hit">当たった敵</param>
	/// <returns>持ち主</returns>
	IImGuiEditable* RootOf(const PlayerBeamHit& hit) {
		return hit.damageRoot ? hit.damageRoot : hit.target;
	}

#ifdef _DEBUG
	// ImGui の値の範囲
	constexpr size_t kTextBufferSize = 64;
	constexpr float kImGuiSpeedMax = 200.0f;
	constexpr float kImGuiTimeMax = 5.0f;
	constexpr float kImGuiDistanceMax = 300.0f;
	constexpr float kImGuiSpinMax = 60.0f;
	constexpr float kImGuiDegMax = 90.0f;
	constexpr float kImGuiTurnRateMax = 30.0f;
	constexpr float kImGuiRateMax = 5.0f;
	constexpr int kImGuiChainMax = 10;
	constexpr float kImGuiRadiusMax = 30.0f;
#endif
}

void LaunchedEnemyPart::Initialize(IEnemyRigHost* host) {
	host_ = host;
	LoadTuning();
}

void LaunchedEnemyPart::SetPartners(EnemyBallPart* ball, EnemyBarrierPart* barrier) {
	ball_ = ball;
	barrier_ = barrier;
}

Vector3 LaunchedEnemyPart::LaunchDirection() const {
	return SafeNormalize(Add(attackForward_, Scale(attackMoveDir_, inputBias_)), attackForward_, kNearZeroLength);
}

bool LaunchedEnemyPart::LaunchProp(const PropLaunch& prop) {
	if (!host_ || prop.prefab.empty() || prop.power <= 0.0f) {
		return false;
	}
	Request req;
	req.prefab = prop.prefab;
	req.pos = prop.pos;
	req.rotate = prop.rotate;
	req.dir = LaunchDirection();
	req.deathEffect = prop.endEffect;
	req.hitRadius = prop.hitRadius;
	req.power = prop.power;
	req.damage = prop.damage;
	req.scale = prop.scale;
	req.blastLaunches = true;
	requests_.push_back(std::move(req));
	return true;
}

void LaunchedEnemyPart::SetAttackDirection(const Vector3& forward, const Vector3& moveDir) {
	attackForward_ = SafeNormalize(forward, attackForward_, kNearZeroLength);
	attackMoveDir_ = moveDir;
}

bool LaunchedEnemyPart::RequestLaunch(IImGuiEditable* killed, float power, int damage) {
	if (power <= 0.0f || !killed) {
		++diag_.rejectNoPower;
		return false;
	}
	const int bodyDamage = static_cast<int>(std::lround(static_cast<float>(damage) * damageRate_));
	return PushRequest(killed, LaunchDirection(), power, bodyDamage, 0);
}

void LaunchedEnemyPart::NotifyMeleeHit(IImGuiEditable* target, float blowAway) {
	++diag_.meleeHits;
	if (blowAway > 0.0f) {
		++diag_.meleeHitsWithPower;
	}
	diag_.lastBlowAway = blowAway;
	RecordTarget(target);
}

void LaunchedEnemyPart::RecordTarget(IImGuiEditable* e) {
	if (!e) {
		return;
	}
	diag_.lastPrefab = Gameplay::Of(e).GetPrefabName();
	diag_.lastTag = std::string(GetTagName(Gameplay::Of(e).GetTag()));
	diag_.lastHp = Gameplay::Of(e).GetHP().currentHP;
	diag_.lastHpEnabled = Gameplay::Of(e).GetHP().enabled;
}

bool LaunchedEnemyPart::IsSmallEnemy(IImGuiEditable* e) const {
	if (!e || Gameplay::Of(e).GetTag() != EntityTag::kEnemy) {
		return false;
	}
	const std::string& prefab = Gameplay::Of(e).GetPrefabName();
	return std::find(smallPrefabs_.begin(), smallPrefabs_.end(), prefab) != smallPrefabs_.end();
}

bool LaunchedEnemyPart::PushRequest(IImGuiEditable* killed, const Vector3& dir, float power, int damage, int chainDepth) {
	++diag_.requests;
	RecordTarget(killed);
	if (!host_ || !Gameplay::Of(killed).GetHP().IsDead()) {
		++diag_.rejectNotDead;
		return false;
	}
	if (!IsSmallEnemy(killed)) {
		++diag_.rejectNotSmall;
		return false;
	}
	// 消える前にもう一度当たっても二重に飛ばさない
	if (!sources_.insert(killed).second) {
		++diag_.rejectDuplicate;
		return false;
	}
	const Vector3* pos = killed->GetEditableTranslate();
	if (!pos) {
		++diag_.rejectNoPos;
		return false;
	}
	Request req;
	req.prefab = Gameplay::Of(killed).GetPrefabName();
	req.pos = *pos;
	if (const Vector3* rot = killed->GetEditableRotate()) {
		req.rotate = *rot;
	}
	req.dir = dir;
	req.deathEffect = Gameplay::Of(killed).FindEffect(kDeathSlot);
	req.hitRadius = Gameplay::Of(killed).GetCollider().radius * hitRadiusScale_;
	req.power = power;
	req.damage = damage;
	req.chainDepth = chainDepth;
	// 元の敵は次の掃除でそのまま消える。死亡エフェクトだけ止め、飛び終わった所で出す
	Gameplay::Of(killed).SetEffect(kDeathSlot, std::string());
	requests_.push_back(std::move(req));
	return true;
}

void LaunchedEnemyPart::Spawn(const Request& req) {
	IImGuiEditable* e = host_->SpawnRigEntity(req.prefab, req.pos);
	if (!e) {
		return;
	}
	// 身代わりは見た目だけ：敵として数えない・当たらない・ダメージを受けない
	Gameplay::Of(e).SetTag(EntityTag::kNone);
	Gameplay::Of(e).GetCollider().enabled = false;
	Gameplay::Of(e).GetHP().enabled = false;
	e->SetRotate(req.rotate);
	if (req.scale > 0.0f) {
		e->SetScale({ req.scale, req.scale, req.scale });
	}
	entities_.insert(e);

	Body b;
	b.entity = e;
	b.pos = req.pos;
	b.velocity = Scale(req.dir, speed_ * req.power);
	b.rotate = req.rotate;
	b.deathEffect = req.deathEffect;
	b.hitRadius = req.hitRadius;
	b.life = life_;
	b.damage = req.damage;
	b.chainDepth = req.chainDepth;
	b.blastLaunches = req.blastLaunches;
	b.result.chainDepth = req.chainDepth;
	b.assistTarget = FindAssistTarget(req.pos, req.dir);
	bodies_.push_back(std::move(b));
	++launchedTotal_;
	if (!launchSound_.empty()) {
		SoundManager::GetInstance()->Play2DSound(launchSound_);
	}
}

IImGuiEditable* LaunchedEnemyPart::FindAssistTarget(const Vector3& from, const Vector3& dir) const {
	if (!host_ || assistDeg_ <= 0.0f || assistRange_ <= 0.0f) {
		return nullptr;
	}
	std::vector<IImGuiEditable*> enemies;
	host_->CollectRigEnemies(enemies);
	const float minCos = std::cos(DegToRad(assistDeg_));
	IImGuiEditable* best = nullptr;
	float bestCos = minCos;
	for (IImGuiEditable* e : enemies) {
		if (!IsAliveTarget(e)) {
			continue;
		}
		const Vector3* p = e->GetEditableTranslate();
		if (!p) {
			continue;
		}
		const Vector3 to = Subtract(*p, from);
		const float dist = Length(to);
		if (dist < kNearZeroLength || dist > assistRange_) {
			continue;
		}
		const float c = Dot(to, dir) / dist;
		if (c >= bestCos) {
			bestCos = c;
			best = e;
		}
	}
	return best;
}

bool LaunchedEnemyPart::IsAliveTarget(IImGuiEditable* e) const {
	if (!e || !host_ || !host_->IsRigEntityAlive(e)) {
		return false;
	}
	const HP& hp = Gameplay::Of(e).GetHP();
	return !hp.IsDead();
}

void LaunchedEnemyPart::Update(float dt) {
	if (!host_) {
		return;
	}
	results_.clear();

	// 消えた元の敵は忘れる
	for (auto it = sources_.begin(); it != sources_.end();) {
		if (host_->IsRigEntityAlive(*it)) {
			++it;
		} else {
			it = sources_.erase(it);
		}
	}

	// 当たり判定の中で積んだ予約から身代わりを出す（連鎖の予約は下の当たりで積まれ、次のフレームに出る）
	std::vector<Request> pending;
	pending.swap(requests_);
	for (const Request& req : pending) {
		Spawn(req);
	}

	// カメラが進んだ分（レールの前進）。体もこれだけ一緒に動かし、置いていかれないようにする
	const Vector3 camPos = host_->GetRigCameraPos();
	Vector3 camStep{ 0.0f, 0.0f, 0.0f };
	if (followCamera_ && hasPrevCamPos_) {
		camStep = Subtract(camPos, prevCamPos_);
		if (Dot(camStep, camStep) > kCameraJumpDistance * kCameraJumpDistance) {
			camStep = { 0.0f, 0.0f, 0.0f };
		}
	}
	prevCamPos_ = camPos;
	hasPrevCamPos_ = true;

	for (Body& b : bodies_) {
		if (b.dead) {
			continue;
		}
		if (!b.entity || !host_->IsRigEntityAlive(b.entity)) {
			b.entity = nullptr;
			b.dead = true;
			continue;
		}
		// 寄せる敵へ少しずつ曲がる（倒れた・消えた敵はもう追わない）
		if (b.assistTarget && !IsAliveTarget(b.assistTarget)) {
			b.assistTarget = nullptr;
		}
		const float speed = Length(b.velocity);
		if (b.assistTarget && speed > kNearZeroLength) {
			if (const Vector3* tp = b.assistTarget->GetEditableTranslate()) {
				const Vector3 cur = Scale(b.velocity, 1.0f / speed);
				const Vector3 want = SafeNormalize(Subtract(*tp, b.pos), cur, kNearZeroLength);
				b.velocity = Scale(TurnToward(cur, want, assistTurnRate_ * dt), speed);
			}
		}

		const Vector3 from = b.pos;
		const Vector3 step = Scale(b.velocity, dt);
		b.pos = Add(Add(b.pos, step), camStep);
		b.traveled += Length(step);
		b.life -= dt;
		HitAlongSegment(b, from, b.pos);
		if (b.dead) {
			// 敵に当たって止まり、爆発した
			continue;
		}

		// 見た目：位置と回転
		if (Vector3* t = b.entity->GetEditableTranslate()) {
			*t = b.pos;
		}
		b.rotate.x += spinSpeed_ * kSpinRatioX * dt;
		b.rotate.z += spinSpeed_ * kSpinRatioZ * dt;
		b.entity->SetRotate(b.rotate);

		if (b.life <= 0.0f || b.traveled >= maxDistance_) {
			Finish(b);
		}
	}
	bodies_.erase(std::remove_if(bodies_.begin(), bodies_.end(), [](const Body& b) { return b.dead; }), bodies_.end());
}

void LaunchedEnemyPart::HitAlongSegment(Body& b, const Vector3& from, const Vector3& to) {
	const Vector3 seg = Subtract(to, from);
	if (Dot(seg, seg) < kNearZeroLength * kNearZeroLength) {
		return;
	}
	std::vector<PlayerBeamHit> hits;
	host_->CollectRigEnemiesOnSegment(from, to, b.hitRadius, hits);
	// いちばん手前で当たった敵（もう倒れている敵＝掃除待ち・飛ばした元の敵には当てない）
	const PlayerBeamHit* first = nullptr;
	float firstDistSq = 0.0f;
	for (const PlayerBeamHit& hit : hits) {
		IImGuiEditable* root = RootOf(hit);
		if (!root || b.hitRoots.count(root) > 0 || Gameplay::Of(root).GetHP().IsDead()) {
			continue;
		}
		const Vector3 d = Subtract(hit.point, from);
		const float distSq = Dot(d, d);
		if (!first || distSq < firstDistSq) {
			first = &hit;
			firstDistSq = distSq;
		}
	}
	// 敵より手前にバリアの面があれば、そこで止まって爆発する
	float blockRatio = 0.0f;
	if (barrier_ && barrier_->FindBlock(from, to, b.hitRadius, &blockRatio)) {
		const Vector3 blockPos = Lerp(from, to, blockRatio);
		const Vector3 d = Subtract(blockPos, from);
		if (!first || Dot(d, d) <= firstDistSq) {
			b.pos = blockPos;
			Finish(b);
			return;
		}
	}
	if (!first) {
		return;
	}
	IImGuiEditable* root = RootOf(*first);
	b.hitRoots.insert(root);

	// 小さい雑魚は HP に関係なく倒して次の体にする（段の上限まで）。それ以外はダメージだけ
	const bool chain = b.chainDepth < maxChain_ && IsSmallEnemy(root);
	host_->DamageRigEnemy(*first, ChainKillDamage(root, first->target, b.damage, chain), hitEffect_);
	const bool dead = Gameplay::Of(root).GetHP().IsDead();
	if (Gameplay::Of(root).GetTag() != EntityTag::kBoss) {
		++b.result.enemiesHit;
		if (dead) {
			++b.result.enemiesKilled;
		}
	}
	if (chain && dead) {
		PushChain(b, root, SafeNormalize(b.velocity, attackForward_, kNearZeroLength));
	}
	// 当たった所で止まって爆発する
	b.pos = first->point;
	Finish(b);
}

int LaunchedEnemyPart::ChainKillDamage(IImGuiEditable* root, IImGuiEditable* target, int damage, bool chain) {
	if (!chain) {
		return damage;
	}
	return (std::max)({ damage, Gameplay::Of(root).GetHP().currentHP, Gameplay::Of(target).GetHP().currentHP });
}

void LaunchedEnemyPart::PushChain(const Body& b, IImGuiEditable* killed, const Vector3& dir) {
	const float power = (speed_ > kNearZeroLength) ? Length(b.velocity) / speed_ * chainPowerRate_ : chainPowerRate_;
	const int chainDamage = static_cast<int>(std::lround(static_cast<float>(b.damage) * chainDamageRate_));
	PushRequest(killed, dir, power, chainDamage, b.chainDepth + 1);
}

void LaunchedEnemyPart::Explode(Body& b) {
	const float radius = explosionRadius_ * std::pow(explosionRadiusGrowth_, static_cast<float>(b.chainDepth));
	const int damage = static_cast<int>(std::lround(static_cast<float>(b.damage) * explosionDamageRate_));
	if (radius <= 0.0f || damage <= 0) {
		return;
	}
	const Vector3 half{ 0.0f, kExplosionSegmentHalfLength, 0.0f };
	std::vector<PlayerBeamHit> hits;
	host_->CollectRigEnemiesOnSegment(Subtract(b.pos, half), Add(b.pos, half), radius, hits);
	// 同じ持ち主（部品が何個も重なる敵）には 1 回だけ
	std::unordered_set<IImGuiEditable*> damaged;
	for (const PlayerBeamHit& hit : hits) {
		IImGuiEditable* root = RootOf(hit);
		if (!root || !damaged.insert(root).second || Gameplay::Of(root).GetHP().IsDead()) {
			continue;
		}
		// バリアの向こうの敵には届かない
		const Vector3* rootPos = root->GetEditableTranslate();
		if (barrier_ && rootPos && barrier_->FindBlock(b.pos, *rootPos, 0.0f, nullptr)) {
			continue;
		}
		// 爆弾の爆発は、小さい雑魚を HP に関係なく倒して飛ばす
		const bool chain = b.blastLaunches && b.chainDepth < maxChain_ && IsSmallEnemy(root);
		host_->DamageRigEnemy(hit, ChainKillDamage(root, hit.target, damage, chain), std::string());
		if (Gameplay::Of(root).GetTag() == EntityTag::kBoss) {
			continue;
		}
		++b.result.enemiesHit;
		if (Gameplay::Of(root).GetHP().IsDead()) {
			++b.result.enemiesKilled;
			if (chain) {
				// 爆心から外へ、体の進む向きを混ぜて飛ばす
				const Vector3 forward = SafeNormalize(b.velocity, attackForward_, kNearZeroLength);
				const Vector3 outward = rootPos ? SafeNormalize(Subtract(*rootPos, b.pos), forward, kNearZeroLength) : forward;
				PushChain(b, root, SafeNormalize(Add(forward, outward), forward, kNearZeroLength));
			}
		}
	}
	// 範囲の爆弾を誘爆させ、届いたバリアを削る（バリアは敵を遮る判定の後に削る）
	if (ball_) {
		ball_->DetonateInRadius(b.pos, radius);
	}
	if (barrier_) {
		barrier_->HitByBlast(b.pos, radius, damage);
	}
}

void LaunchedEnemyPart::Finish(Body& b) {
	Explode(b);
	if (auto* em = EffectManager::GetInstance()) {
		if (!b.deathEffect.empty()) {
			em->Play(b.deathEffect, b.pos);
		}
		if (!explosionEffect_.empty()) {
			em->Play(explosionEffect_, b.pos);
		}
	}
	if (!finishSound_.empty()) {
		SoundManager::GetInstance()->Play2DSound(finishSound_);
	}
	if (b.entity) {
		entities_.erase(b.entity);
		host_->DestroyRigEntity(b.entity);
		b.entity = nullptr;
	}
	b.result.pos = b.pos;
	results_.push_back(b.result);
	b.dead = true;
}

void LaunchedEnemyPart::Clear() {
	for (Body& b : bodies_) {
		if (b.entity && host_ && host_->IsRigEntityAlive(b.entity)) {
			host_->DestroyRigEntity(b.entity);
		}
	}
	bodies_.clear();
	requests_.clear();
	entities_.clear();
	sources_.clear();
	results_.clear();
	hasPrevCamPos_ = false;
}

bool LaunchedEnemyPart::IsLaunchedEntity(const IImGuiEditable* e) const {
	return e && entities_.count(e) > 0;
}

bool LaunchedEnemyPart::IsLaunchSource(const IImGuiEditable* e) const {
	return e && sources_.count(const_cast<IImGuiEditable*>(e)) > 0;
}

template <class Self, class Visitor>
void LaunchedEnemyPart::VisitTuning(Self& self, const Visitor& v) {
	if constexpr (!Visitor::kIsReader) {
		v.Json()["_comment"] = JsonValue(std::string(
			"吹っ飛ばし（31_RailAction.md §3）。blowAway のある近接の技でとどめを刺した smallPrefabs の雑魚を、身代わりにして飛ばす。"
			"速さ＝speed × 技の blowAway、向き＝技の向き＋移動入力 × inputBias、assistDeg 以内の敵へ寄せる。"
			"最初に当たった敵の所で止まって爆発（体のダメージ＝とどめの技の威力 × damageRate、爆発＝体のダメージ × explosionDamageRate、"
			"半径 explosionRadius × explosionRadiusGrowth^段）。当たった雑魚は HP に関係なく倒れて maxChain 段まで連鎖で飛び、段ごとに体のダメージ × chainDamageRate"));
	}
	// 飛ばせる雑魚のプレハブ名（文字列の配列）
	if constexpr (Visitor::kIsReader) {
		const JsonValue& list = v.Json()["smallPrefabs"];
		if (list.IsArray()) {
			self.smallPrefabs_.clear();
			for (size_t i = 0; i < list.Size(); ++i) {
				if (list[i].IsString()) {
					self.smallPrefabs_.push_back(list[i].AsString());
				}
			}
		}
	} else {
		JsonValue list = JsonValue::MakeArray();
		for (const std::string& name : self.smallPrefabs_) {
			list.Push(JsonValue(name));
		}
		v.Json()["smallPrefabs"] = std::move(list);
	}
	v("speed", self.speed_);
	v("life", self.life_);
	v("maxDistance", self.maxDistance_);
	v("spinSpeed", self.spinSpeed_);
	v("inputBias", self.inputBias_);
	v("assistDeg", self.assistDeg_);
	v("assistRange", self.assistRange_);
	v("assistTurnRate", self.assistTurnRate_);
	v("hitRadiusScale", self.hitRadiusScale_);
	v("damageRate", self.damageRate_);
	v("maxChain", self.maxChain_);
	v("chainPowerRate", self.chainPowerRate_);
	v("chainDamageRate", self.chainDamageRate_);
	v("explosionDamageRate", self.explosionDamageRate_);
	v("explosionRadius", self.explosionRadius_);
	v("explosionRadiusGrowth", self.explosionRadiusGrowth_);
	v("followCamera", self.followCamera_);
	v("hitEffect", self.hitEffect_);
	v("explosionEffect", self.explosionEffect_);
	v("launchSound", self.launchSound_);
	v("finishSound", self.finishSound_);
}

bool LaunchedEnemyPart::LoadTuning() {
	JsonValue root;
	if (!JsonTuning::LoadFile(kTuningPath, root)) {
		return false;
	}
	VisitTuning(*this, JsonTuning::Reader(root));
	return true;
}

void LaunchedEnemyPart::SaveTuning() const {
	JsonValue root = JsonValue::MakeObject();
	VisitTuning(*this, JsonTuning::Writer(root));
	JsonTuning::SaveFile(kTuningPath, root);
}

void LaunchedEnemyPart::OnImGui() {
#ifdef _DEBUG
	ImGui::Text("Flying %d  Pending %d  Launched Total %d", static_cast<int>(bodies_.size()), static_cast<int>(requests_.size()), launchedTotal_);
	if (ImGui::TreeNodeEx("Diagnostics", ImGuiTreeNodeFlags_DefaultOpen)) {
		ImGui::Text("Melee Hits %d  (Blow Away > 0: %d)  last Blow Away %.2f", diag_.meleeHits, diag_.meleeHitsWithPower, diag_.lastBlowAway);
		ImGui::Text("Requests %d", diag_.requests);
		ImGui::Text("Reject: No Power %d  Not Dead %d  Not Small %d  Duplicate %d  No Pos %d",
			diag_.rejectNoPower, diag_.rejectNotDead, diag_.rejectNotSmall, diag_.rejectDuplicate, diag_.rejectNoPos);
		ImGui::Text("Last: prefab \"%s\"  tag %s  HP %d (%s)", diag_.lastPrefab.c_str(), diag_.lastTag.c_str(),
			diag_.lastHp, diag_.lastHpEnabled ? "enabled" : "disabled");
		if (ImGui::Button("Reset##LaunchedDiag")) {
			diag_ = Diagnostics{};
		}
		ImGui::TreePop();
	}
	if (ImGui::TreeNode("Small Prefabs")) {
		for (size_t i = 0; i < smallPrefabs_.size();) {
			ImGui::PushID(static_cast<int>(i));
			ImGuiInput::InputString<kTextBufferSize>("##Prefab", smallPrefabs_[i]);
			ImGui::SameLine();
			const bool erase = ImGui::SmallButton("Remove");
			ImGui::PopID();
			if (erase) {
				smallPrefabs_.erase(smallPrefabs_.begin() + static_cast<std::ptrdiff_t>(i));
			} else {
				++i;
			}
		}
		if (ImGui::Button("Add Prefab")) {
			smallPrefabs_.emplace_back();
		}
		ImGui::TreePop();
	}
	ImGui::DragFloat("Speed", &speed_, 0.5f, 0.0f, kImGuiSpeedMax, "%.1f m/s");
	ImGui::TextDisabled("技の Blow Away 1 の時の速さ");
	ImGui::DragFloat("Life", &life_, 0.01f, 0.0f, kImGuiTimeMax, "%.2f s");
	ImGui::DragFloat("Max Distance", &maxDistance_, 0.5f, 0.0f, kImGuiDistanceMax, "%.1f m");
	ImGui::DragFloat("Spin Speed", &spinSpeed_, 0.1f, 0.0f, kImGuiSpinMax, "%.1f rad/s");
	ImGui::DragFloat("Input Bias", &inputBias_, 0.01f, 0.0f, kImGuiRateMax, "%.2f");
	ImGui::TextDisabled("技の向きに混ぜる移動入力の割合");
	ImGui::DragFloat("Assist Deg", &assistDeg_, 0.5f, 0.0f, kImGuiDegMax, "%.1f deg");
	ImGui::DragFloat("Assist Range", &assistRange_, 0.5f, 0.0f, kImGuiDistanceMax, "%.1f m");
	ImGui::DragFloat("Assist Turn Rate", &assistTurnRate_, 0.05f, 0.0f, kImGuiTurnRateMax, "%.2f rad/s");
	ImGui::DragFloat("Hit Radius Scale", &hitRadiusScale_, 0.01f, 0.0f, kImGuiRateMax, "%.2f x");
	ImGui::DragFloat("Damage Rate", &damageRate_, 0.01f, 0.0f, kImGuiRateMax, "%.2f x");
	ImGui::TextDisabled("飛ぶ体のダメージ＝とどめの技の威力 × これ");
	ImGui::DragInt("Max Chain", &maxChain_, 1.0f, 0, kImGuiChainMax);
	ImGui::DragFloat("Chain Power Rate", &chainPowerRate_, 0.01f, 0.0f, kImGuiRateMax, "%.2f x");
	ImGui::DragFloat("Chain Damage Rate", &chainDamageRate_, 0.01f, 0.0f, kImGuiRateMax, "%.2f x");
	ImGui::TextDisabled("1 より大きいと段ごとに体と爆発が強くなる");
	ImGui::DragFloat("Explosion Damage Rate", &explosionDamageRate_, 0.01f, 0.0f, kImGuiRateMax, "%.2f x");
	ImGui::DragFloat("Explosion Radius", &explosionRadius_, 0.1f, 0.0f, kImGuiRadiusMax, "%.1f m");
	ImGui::DragFloat("Explosion Radius Growth", &explosionRadiusGrowth_, 0.01f, 0.0f, kImGuiRateMax, "%.2f x");
	ImGui::Checkbox("Follow Camera", &followCamera_);
	ImGuiInput::InputString<kTextBufferSize>("Hit Effect", hitEffect_);
	ImGuiInput::InputString<kTextBufferSize>("Explosion Effect", explosionEffect_);
	ImGuiInput::InputString<kTextBufferSize>("Launch Sound", launchSound_);
	ImGuiInput::InputString<kTextBufferSize>("Finish Sound", finishSound_);
	if (ImGui::Button("Save##LaunchedEnemy")) {
		SaveTuning();
	}
	ImGui::SameLine();
	if (ImGui::Button("Load##LaunchedEnemy")) {
		LoadTuning();
	}
#endif
}
