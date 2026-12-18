#include "EnemyBallPart.h"

#include "Enemy/Rig/IEnemyRigHost.h"
#include "Enemy/Rig/EnemyRigPart.h"
#include "IImGuiEditable.h"
#include "Components/Gameplay.h"
#include "Components/EntityTag.h"
#include "Components/CollisionManager.h"
#include "Physics/CollisionGeometry.h"
#include "Effect/EffectManager.h"
#include "SoundManager.h"
#include "RandomGenerator.h"
#include "Json/JsonValue.h"
#include "Json/JsonTuningIO.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include "MathUtility.h"

#ifdef _DEBUG
#include "imgui.h"
#include "ImGuiInputString.h"
#endif

using namespace ArcanaEngine;

namespace {
	constexpr const char* kTuningPath = "Resources/Json/Tuning/EnemyBall.json";
	// 文字列の入力欄の長さ
	constexpr size_t kNameBufferSize = 64;
	// これより短いベクトルは長さ 0 とみなす
	constexpr float kNearZeroLength = 1e-5f;
	// 見た目の回転の軸ごとの速さの比（同じ速さだと単調に見えるのでずらす）
	constexpr float kSpinRatioX = 1.0f;
	constexpr float kSpinRatioY = 0.6f;
	// 1 フレームでカメラがこれより大きく動いたら、跳んだ（シーク・場面の切り替え）として球を一緒に動かさない [m]
	constexpr float kCameraJumpDistance = 5.0f;
	// 打ち返した音（毎回この中から選ぶ。近接の振りと同じ音）
	constexpr std::array<const char*, 3> kReflectSounds = { "se_player_melee_00", "se_player_melee_01", "se_player_melee_02" };
	// 爆風の当たりは「太さのある線分」の判定で見る。爆心を挟んで上下にこれだけ伸ばす [m]
	// （長さ 0 の線分は CollectEnemiesOnSegment が何もしないので、短くても長さを持たせる）
	constexpr float kBlastProbeHalfLength = 0.01f;
	// 上の向き（テストの爆弾の並べる向き＝上×カメラの前）
	constexpr Vector3 kWorldUp{ 0.0f, 1.0f, 0.0f };
	// テストの爆弾：カメラの前のこの距離から撃つ [m]・横に並べる間隔 [m]・一度に撃てる数
	constexpr float kTestBombDistance = 25.0f;
	constexpr float kTestBombSpacing = 2.0f;
	constexpr int kTestBombCountMax = 5;
	// 寄せる敵を集める筒の広がりの上限 [ラジアン]（tan が大きくなりすぎないように。これより広い角度は筒の端で切る）
	constexpr float kMaxAssistTubeAngle = 1.2f;
	// 並べた列の真ん中（数の半分）を求める比
	constexpr float kHalf = 0.5f;
	// 止まる円形の爆弾のテスト：円の中心は自機からカメラの前へこの距離 [m]・一度に置ける数
	constexpr float kTestRingDistance = 10.0f;
	constexpr int kTestRingCountMax = 12;

	using JsonTuning::ReadFloat;
	using JsonTuning::ReadInt;

	/// <summary>ボスか（ボスのダメージは雑魚の数に入れない）</summary>
	/// <param name="e">調べる実体</param>
	/// <returns>ボスなら true</returns>
	bool IsBossEntity(IImGuiEditable* e) {
		return e && Gameplay::Of(e).GetTag() == EntityTag::kBoss;
	}

	/// <summary>ダメージの持ち主（無ければ当たった判定の持ち主）</summary>
	/// <param name="hit">当たった敵</param>
	/// <returns>持ち主</returns>
	IImGuiEditable* RootOf(const PlayerBeamHit& hit) {
		return hit.damageRoot ? hit.damageRoot : hit.target;
	}
}

void EnemyBallPart::Initialize(IEnemyRigHost* host, const EnemyRigPart* rig) {
	host_ = host;
	rig_ = rig;
	LoadTuning();
}

bool EnemyBallPart::Throw(IImGuiEditable* owner) {
	if (!host_ || !rig_ || !owner) {
		return false;
	}
	// 1 体につき 1 個まで（前の球が消えるまで投げない）
	if (Gameplay::Of(owner).GetRigState().ballOut) {
		return false;
	}
	Vector3 pos{};
	float scale = 1.0f;
	if (!rig_->GetHeldBallPose(owner, pos, scale)) {
		return false;
	}
	BallLaunchDesc desc;
	desc.owner = owner;
	desc.pos = pos;
	desc.scale = scale;
	const Vector3 dir = SafeNormalize(Subtract(host_->GetRigPlayerAimPoint(), pos), { 0.0f, 0.0f, -1.0f }, kNearZeroLength);
	desc.velocity = Scale(dir, speed_);
	if (Launch(desc) == kInvalidBall) {
		return false;
	}
	// 消えたら投げた敵に抱え直させる
	balls_.back().holdsOwnerRig = true;
	// 抱えていた球は小さくなり、EnemyRigPart が時間で抱え直す
	Gameplay::Of(owner).GetRigState().heldBall = 0.0f;
	Gameplay::Of(owner).GetRigState().ballOut = true;
	return true;
}

EnemyBallPart::BallId EnemyBallPart::Launch(const BallLaunchDesc& desc) {
	if (!host_) {
		return kInvalidBall;
	}
	const std::string& prefab = !desc.prefab.empty() ? desc.prefab : (desc.kind == BallKind::kBomb ? bombPrefab_ : ballPrefab_);
	IImGuiEditable* e = host_->SpawnRigEntity(prefab, desc.pos);
	if (!e) {
		return kInvalidBall;
	}
	Ball b;
	b.id = nextId_++;
	if (nextId_ == kInvalidBall) {
		nextId_ = 1;
	}
	b.entity = e;
	b.owner = desc.owner;
	b.kind = desc.kind;
	b.reflectAim = desc.reflectAim;
	b.pos = desc.pos;
	b.velocity = desc.velocity;
	b.speed = Length(desc.velocity);
	b.homingTurnRate = desc.homingTurnRate;
	b.aimAssistDeg = desc.aimAssistDeg;
	b.followCamera = desc.followCamera;
	b.scale = desc.scale;
	b.life = life_;
	if (desc.kind == BallKind::kBomb && desc.fuseSec >= 0.0f) {
		b.hasFuse = true;
		b.fuse = desc.fuseSec;
	}
	e->SetScale({ b.scale, b.scale, b.scale });
	// 当たり判定（外殻 EnemyGuard：自機の弾を弾く）は見た目の大きさに合わせる（判定は実体の拡大を見ない）
	{
		Collider& col = Gameplay::Of(e).GetCollider();
		col.enabled = true;
		col.shape = ColliderShape::kSphere;
		col.radius = radius_ * b.scale;
	}
	entities_.insert(e);
	balls_.push_back(b);
	return b.id;
}

void EnemyBallPart::SetPlayerFacing(const Vector3& forward) {
	playerFacing_ = SafeNormalize(forward, playerFacing_, kNearZeroLength);
	hasPlayerFacing_ = true;
}

bool EnemyBallPart::TouchesPlayerMelee(const Ball& b) const {
	bool touched = false;
	Collider ballCol;
	ballCol.enabled = true;
	ballCol.shape = ColliderShape::kSphere;
	ballCol.radius = radius_ * b.scale;
	CollisionGeometry::WorldData bw;
	bw.center = b.pos;
	bw.axes[0] = { 1.0f, 0.0f, 0.0f };
	bw.axes[1] = { 0.0f, 1.0f, 0.0f };
	bw.axes[2] = { 0.0f, 0.0f, 1.0f };
	bool anyMelee = false;
	host_->ForEachRigPlayerMelee([&](IImGuiEditable* melee) {
		if (melee) {
			anyMelee = true;
		}
		if (touched || !melee) {
			return;
		}
		const Collider& mc = Gameplay::Of(melee).GetCollider();
		CollisionGeometry::WorldData mw;
		if (!CollisionManager::GetWorldData(melee, mc, mw)) {
			return;
		}
		touched = CollisionGeometry::TestPair(ballCol, bw, mc, mw);
	});
	if (touched || !anyMelee) {
		return touched;
	}
	// 刃のカプセルは振りの通り道しか見ないので、レティクルが「近接で届く」と出している範囲（同じ球）に
	// 入っていれば、近接の判定が出ている間は打ち返す（表示が出ている＝返せる、にそろえる）
	Vector3 reachCenter{ 0.0f, 0.0f, 0.0f };
	float reachRadius = 0.0f;
	if (!host_->GetRigPlayerMeleeReach(reachCenter, reachRadius)) {
		return false;
	}
	const Vector3 off = Subtract(b.pos, reachCenter);
	const float r = radius_ * b.scale + reachRadius;
	return Dot(off, off) <= r * r;
}

bool EnemyBallPart::IsAliveTarget(IImGuiEditable* e) const {
	if (!e || !host_ || !host_->IsRigEntityAlive(e)) {
		return false;
	}
	return !Gameplay::Of(e).GetHP().IsDead();
}

IImGuiEditable* EnemyBallPart::FindAssistTarget(const Ball& b, const Vector3& facing) const {
	// 向きに伸ばした筒（半径＝届く距離で寄せられる幅）の中の敵（Enemy / Boss）を集め、下で角度を見て絞る
	const float maxAngle = DegToRad(b.aimAssistDeg);
	const float tubeRadius = aimAssistRange_ * std::tan((std::min)(maxAngle, kMaxAssistTubeAngle));
	std::vector<PlayerBeamHit> hits;
	host_->CollectRigEnemiesOnSegment(b.pos, Add(b.pos, Scale(facing, aimAssistRange_)), tubeRadius, hits);
	std::vector<IImGuiEditable*> candidates;
	for (const PlayerBeamHit& h : hits) {
		IImGuiEditable* root = RootOf(h);
		if (std::find(candidates.begin(), candidates.end(), root) == candidates.end()) {
			candidates.push_back(root);
		}
	}
	// 撃った敵は当たり判定が筒に掛からなくても候補へ入れる
	if (b.owner && std::find(candidates.begin(), candidates.end(), b.owner) == candidates.end()) {
		candidates.push_back(b.owner);
	}
	const float cosMax = std::cos(maxAngle);
	const float rangeSq = aimAssistRange_ * aimAssistRange_;
	IImGuiEditable* best = nullptr;
	float bestCos = cosMax;
	for (IImGuiEditable* e : candidates) {
		if (!IsAliveTarget(e)) {
			continue;
		}
		const Vector3* p = e->GetEditableTranslate();
		if (!p) {
			continue;
		}
		const Vector3 to = Subtract(*p, b.pos);
		const float distSq = Dot(to, to);
		if (distSq > rangeSq || distSq < kNearZeroLength) {
			continue;
		}
		const float c = Dot(Scale(to, 1.0f / std::sqrt(distSq)), facing);
		if (c >= bestCos) {
			best = e;
			bestCos = c;
		}
	}
	return best;
}

void EnemyBallPart::Reflect(Ball& b, const Vector3& cur) {
	b.state = State::kReflected;
	b.playerOwned = true;
	b.life = life_;
	// 打ち返した球は自機の弾を弾かない（自機の攻撃になった）
	Gameplay::Of(b.entity).GetCollider().enabled = false;
	Vector3 dir = Scale(cur, -1.0f);
	if (b.reflectAim == ReflectAim::kOwner) {
		if (b.owner) {
			if (const Vector3* op = b.owner->GetEditableTranslate()) {
				dir = SafeNormalize(Subtract(*op, b.pos), dir, kNearZeroLength);
			}
		}
	} else {
		// 自機の攻撃の向きへ。まだ受け取っていなければカメラの前
		dir = hasPlayerFacing_ ? playerFacing_ : host_->GetRigCameraForward();
		b.assistTarget = FindAssistTarget(b, dir);
	}
	b.velocity = Scale(dir, reflectSpeed_);
	if (!reflectEffect_.empty()) {
		EffectManager::GetInstance()->Play(reflectEffect_, b.pos);
	}
	// 選ぶのは見た目用の乱数（ゲーム用の乱数の並びをずらさない）
	const float pick = RandomGenerator::GetInstance()->NextVisualFloat(0.0f, static_cast<float>(kReflectSounds.size()));
	const size_t index = (std::min)(static_cast<size_t>(pick), kReflectSounds.size() - 1);
	SoundManager::GetInstance()->Play2DSound(kReflectSounds[index]);
}

EnemyBallPart::Ball* EnemyBallPart::FindThrownBombOnSegment(const Vector3& from, const Vector3& to, float radius, BallId self) {
	const Vector3 d = Subtract(to, from);
	const float lenSq = Dot(d, d);
	for (Ball& other : balls_) {
		if (other.dead || other.id == self || other.kind != BallKind::kBomb || other.state != State::kThrown) {
			continue;
		}
		float s = 0.0f;
		if (lenSq >= kNearZeroLength) {
			s = std::clamp(Dot(Subtract(other.pos, from), d) / lenSq, 0.0f, 1.0f);
		}
		const Vector3 off = Subtract(other.pos, Add(from, Scale(d, s)));
		const float r = radius_ * other.scale + radius;
		if (Dot(off, off) <= r * r) {
			return &other;
		}
	}
	return nullptr;
}

void EnemyBallPart::Update(float dt) {
	if (!host_) {
		return;
	}
	// 知らせと爆風は 1 回の Update の間だけ
	reflectHits_.clear();
	blasts_.clear();
	std::vector<PlayerBeamHit> hits;
	const Vector3 camPos = host_->GetRigCameraPos();
	const Vector3 camForward = host_->GetRigCameraForward();
	// カメラが進んだ分（レールの前進）。投げた球もこれだけ一緒に動かし、自機へ迫る速さを保つ
	Vector3 camStep{ 0.0f, 0.0f, 0.0f };
	if (followCamera_ && hasPrevCamPos_) {
		camStep = Subtract(camPos, prevCamPos_);
		if (Dot(camStep, camStep) > kCameraJumpDistance * kCameraJumpDistance) {
			camStep = { 0.0f, 0.0f, 0.0f };
		}
	}
	prevCamPos_ = camPos;
	hasPrevCamPos_ = true;
	for (Ball& b : balls_) {
		if (b.dead) {
			continue;
		}
		if (b.owner && !host_->IsRigEntityAlive(b.owner)) {
			b.owner = nullptr;
		}
		if (b.assistTarget && !IsAliveTarget(b.assistTarget)) {
			b.assistTarget = nullptr;
		}
		if (!b.entity || !host_->IsRigEntityAlive(b.entity)) {
			b.entity = nullptr;
			Break(b, std::string());
			continue;
		}
		b.life -= dt;
		b.guardSparkTimer -= dt;
		if (b.hasFuse) {
			b.fuse -= dt;
		}
		const Vector3 prev = b.pos;

		if (b.state == State::kThrown) {
			if (b.followCamera) {
				b.pos = Add(b.pos, camStep);
			}
			// ゆっくり自機へ曲がる（重力なし・速さは一定）
			const Vector3 cur = SafeNormalize(b.velocity, { 0.0f, 0.0f, -1.0f }, kNearZeroLength);
			const Vector3 want = SafeNormalize(Subtract(host_->GetRigPlayerAimPoint(), b.pos), cur, kNearZeroLength);
			const float turnRate = (b.homingTurnRate < 0.0f) ? turnRate_ : b.homingTurnRate;
			b.velocity = Scale(TurnToward(cur, want, turnRate * dt), b.speed);
			// 近接が当たったら打ち返す
			if (TouchesPlayerMelee(b)) {
				Reflect(b, cur);
			}
		} else {
			// kOwner は投げた敵へ速く、kPlayerFacing は寄せる敵へ弱く曲がる（相手がいなければまっすぐ）
			const Vector3 cur = SafeNormalize(b.velocity, { 0.0f, 0.0f, 1.0f }, kNearZeroLength);
			const bool toOwner = (b.reflectAim == ReflectAim::kOwner);
			IImGuiEditable* homing = toOwner ? b.owner : b.assistTarget;
			const float turnRate = toOwner ? reflectTurnRate_ : assistTurnRate_;
			Vector3 dir = cur;
			if (homing) {
				if (const Vector3* hp = homing->GetEditableTranslate()) {
					dir = TurnToward(cur, SafeNormalize(Subtract(*hp, b.pos), cur, kNearZeroLength), turnRate * dt);
				}
			}
			b.velocity = Scale(dir, reflectSpeed_);
		}

		b.pos = Add(b.pos, Scale(b.velocity, dt));

		// 打ち返した球：通った線分に重なった最初の敵へ当てる。無ければ打ち返す前の爆弾へ当てる
		if (b.state == State::kReflected) {
			const float hitRadius = radius_ * b.scale;
			hits.clear();
			host_->CollectRigEnemiesOnSegment(prev, b.pos, hitRadius, hits);
			if (!hits.empty()) {
				const PlayerBeamHit& h = hits.front();
				const ReflectTarget target = (IsBossEntity(h.target) || IsBossEntity(RootOf(h))) ? ReflectTarget::kBoss : ReflectTarget::kEnemy;
				if (b.kind == BallKind::kBomb) {
					// 爆弾は当たった所で爆発する（当たった敵も爆風に入る）
					Explode(b, target, RootOf(h), false);
					continue;
				}
				host_->DamageRigEnemy(h, reflectDamage_, hitEnemyEffect_);
				RecordDamage(b, h);
				b.target = target;
				b.targetEntity = RootOf(h);
				b.pos = h.point;
				Break(b, std::string());
				continue;
			}
			if (Ball* bomb = FindThrownBombOnSegment(prev, b.pos, hitRadius, b.id)) {
				if (b.kind == BallKind::kBomb) {
					// 爆弾どうし：こちらが爆発し、当たった爆弾は爆風で誘爆する
					Explode(b, ReflectTarget::kBomb, nullptr, false);
					continue;
				}
				// 球が爆弾に当たった：爆弾はすぐ爆発する（自機の攻撃）
				bomb->playerOwned = true;
				bomb->chained = true;
				bomb->hasFuse = true;
				bomb->fuse = 0.0f;
				b.target = ReflectTarget::kBomb;
				Break(b, std::string());
				continue;
			}
		}

		// 爆弾の時間切れ
		if (b.kind == BallKind::kBomb && b.hasFuse && b.fuse <= 0.0f) {
			Explode(b, ReflectTarget::kNone, nullptr, true);
			continue;
		}

		// 寿命・カメラから遠い
		const Vector3 fromCam = Subtract(b.pos, camPos);
		if (Dot(fromCam, fromCam) > despawnDistance_ * despawnDistance_) {
			Break(b, breakEffect_);
			continue;
		}
		if (b.life <= 0.0f) {
			if (b.kind == BallKind::kBomb) {
				Explode(b, ReflectTarget::kNone, nullptr, true);
			} else {
				Break(b, breakEffect_);
			}
			continue;
		}
		// 投げた球がカメラの後ろへ抜けた：画面の外なので砕けるエフェクトは出さずに消す。
		// レール（カメラと一緒に動く弾）だけの決まり。ボス戦の止まった爆弾はカメラが回り込んでも消さない
		if (b.state == State::kThrown && b.followCamera && Dot(fromCam, camForward) < -behindCameraMargin_) {
			Break(b, std::string());
			continue;
		}

		// 見た目
		b.spin.x += spinSpeed_ * kSpinRatioX * dt;
		b.spin.y += spinSpeed_ * kSpinRatioY * dt;
		if (Vector3* t = b.entity->GetEditableTranslate()) {
			*t = b.pos;
		}
		b.entity->SetRotate(b.spin);
	}

	for (auto it = balls_.begin(); it != balls_.end();) {
		if (!it->dead) {
			++it;
			continue;
		}
		if (it->entity) {
			entities_.erase(it->entity);
			if (host_->IsRigEntityAlive(it->entity)) {
				host_->DestroyRigEntity(it->entity);
			}
		}
		it = balls_.erase(it);
	}
}

void EnemyBallPart::RecordDamage(Ball& b, const PlayerBeamHit& hit) {
	if (IsBossEntity(hit.target) || IsBossEntity(RootOf(hit))) {
		b.bossHit = true;
		return;
	}
	++b.enemiesHit;
	if (hit.target && Gameplay::Of(hit.target).GetHP().IsDead()) {
		++b.enemiesKilled;
	}
}

void EnemyBallPart::Explode(Ball& b, ReflectTarget directTarget, IImGuiEditable* directEntity, bool hurtsPlayer) {
	if (b.dead) {
		return;
	}
	if (!explodeEffect_.empty()) {
		EffectManager::GetInstance()->Play(explodeEffect_, b.pos);
	}
	if (!explodeSound_.empty()) {
		SoundManager::GetInstance()->Play2DSound(explodeSound_);
	}
	if (b.target == ReflectTarget::kNone) {
		b.target = directTarget;
		b.targetEntity = directEntity;
	}
	const float blastRadius = explosionRadius_ * b.scale;
	if (b.playerOwned) {
		// 自機の攻撃：範囲の敵（ボスも）へ、持ち主ごとに 1 回ずつ
		blastHits_.clear();
		const Vector3 probe{ 0.0f, kBlastProbeHalfLength, 0.0f };
		host_->CollectRigEnemiesOnSegment(Subtract(b.pos, probe), Add(b.pos, probe), blastRadius, blastHits_);
		std::vector<IImGuiEditable*> damaged;
		for (const PlayerBeamHit& h : blastHits_) {
			IImGuiEditable* root = RootOf(h);
			if (std::find(damaged.begin(), damaged.end(), root) != damaged.end()) {
				continue;
			}
			damaged.push_back(root);
			host_->DamageRigEnemy(h, explosionDamage_, std::string());
			RecordDamage(b, h);
		}
	} else if (hurtsPlayer) {
		// 打ち返す前の爆風は自機にだけ効く（FindPlayerHit が見る）
		Blast blast;
		blast.id = b.id;
		blast.pos = b.pos;
		blast.radius = blastRadius;
		blast.damage = explosionPlayerDamage_;
		blast.attacker = b.owner;
		blasts_.push_back(blast);
	}
	// 誘爆：範囲のほかの爆弾は chainDelay_ 後に爆発する（自機の爆風なら自機の攻撃になる）
	for (Ball& other : balls_) {
		if (&other == &b || other.dead || other.kind != BallKind::kBomb) {
			continue;
		}
		const Vector3 off = Subtract(other.pos, b.pos);
		const float r = blastRadius + radius_ * other.scale;
		if (Dot(off, off) > r * r) {
			continue;
		}
		if (!other.hasFuse || other.fuse > chainDelay_) {
			other.hasFuse = true;
			other.fuse = chainDelay_;
		}
		if (b.playerOwned) {
			other.playerOwned = true;
		}
		if (other.state != State::kReflected) {
			other.chained = true;
		}
	}
	Break(b, std::string());
}

void EnemyBallPart::Break(Ball& b, const std::string& effect) {
	if (b.dead) {
		return;
	}
	if (!effect.empty()) {
		EffectManager::GetInstance()->Play(effect, b.pos);
	}
	// 自機の攻撃だった弾は、何に当たったかを残す（30 番のダウン・33 番の緊張度）
	if (b.playerOwned) {
		ReflectHit r;
		r.id = b.id;
		r.kind = b.kind;
		r.target = b.target;
		r.targetEntity = b.targetEntity;
		r.owner = b.owner;
		r.pos = b.pos;
		r.bossHit = b.bossHit;
		r.enemiesHit = b.enemiesHit;
		r.enemiesKilled = b.enemiesKilled;
		r.chained = b.chained && b.state != State::kReflected;
		reflectHits_.push_back(r);
#ifdef _DEBUG
		lastReflectHit_ = r;
		hasLastReflectHit_ = true;
#endif
	}
	ReleaseOwner(b);
	b.dead = true;
}

void EnemyBallPart::ReleaseOwner(Ball& b) {
	if (b.holdsOwnerRig && b.owner && host_ && host_->IsRigEntityAlive(b.owner)) {
		Gameplay::Of(b.owner).GetRigState().ballOut = false;
	}
	b.owner = nullptr;
}

void EnemyBallPart::Clear() {
	for (Ball& b : balls_) {
		ReleaseOwner(b);
		if (b.entity && host_ && host_->IsRigEntityAlive(b.entity)) {
			host_->DestroyRigEntity(b.entity);
		}
	}
	balls_.clear();
	entities_.clear();
	blasts_.clear();
	reflectHits_.clear();
	hasPrevCamPos_ = false;
}

bool EnemyBallPart::IsBallEntity(const IImGuiEditable* e) const {
	return e && entities_.count(e) > 0;
}

bool EnemyBallPart::FindPlayerHit(const Vector3& capsuleCenter, const Vector3* capsuleAxes, float capsuleHeight, float capsuleRadius,
	bool skipDodgeable, PlayerHit& out) const {
	if (!capsuleAxes || skipDodgeable) {
		return false;
	}
	for (const Ball& b : balls_) {
		if (b.dead || b.state != State::kThrown) {
			continue;
		}
		if (!CollisionGeometry::TestSphereCapsule(b.pos, radius_ * b.scale, capsuleCenter, capsuleAxes, capsuleHeight, capsuleRadius)) {
			continue;
		}
		out.id = b.id;
		out.damage = (b.kind == BallKind::kBomb) ? explosionPlayerDamage_ : damage_;
		out.sourcePos = b.pos;
		out.attacker = b.owner;
		return true;
	}
	for (const Blast& blast : blasts_) {
		if (blast.consumed) {
			continue;
		}
		if (!CollisionGeometry::TestSphereCapsule(blast.pos, blast.radius, capsuleCenter, capsuleAxes, capsuleHeight, capsuleRadius)) {
			continue;
		}
		out.id = blast.id;
		out.damage = blast.damage;
		out.sourcePos = blast.pos;
		out.attacker = blast.attacker;
		return true;
	}
	return false;
}

void EnemyBallPart::ConsumeHit(BallId id) {
	for (Ball& b : balls_) {
		if (b.id != id || b.dead) {
			continue;
		}
		if (b.kind == BallKind::kBomb) {
			// 自機に触れた爆弾はその場で爆発する（ダメージは今の 1 回だけ。爆風は二度当てない）
			Explode(b, ReflectTarget::kNone, nullptr, false);
		} else {
			Break(b, breakEffect_);
		}
	}
	for (Blast& blast : blasts_) {
		if (blast.id == id) {
			blast.consumed = true;
		}
	}
}

void EnemyBallPart::SparkOnSegment(const Vector3& from, const Vector3& to, float radius) {
	const Vector3 d = Subtract(to, from);
	const float lenSq = Dot(d, d);
	if (lenSq < kNearZeroLength) {
		return;
	}
	for (Ball& b : balls_) {
		if (b.dead || b.state != State::kThrown || b.guardSparkTimer > 0.0f) {
			continue;
		}
		// 球の中心から線分までの最も近い点
		const float s = std::clamp(Dot(Subtract(b.pos, from), d) / lenSq, 0.0f, 1.0f);
		const Vector3 closest = Add(from, Scale(d, s));
		const Vector3 off = Subtract(b.pos, closest);
		const float r = radius_ * b.scale + radius;
		if (Dot(off, off) > r * r) {
			continue;
		}
		if (!guardEffect_.empty()) {
			EffectManager::GetInstance()->Play(guardEffect_, closest);
		}
		b.guardSparkTimer = guardSparkInterval_;
	}
}

bool EnemyBallPart::FindThrownBallInReach(const Vector3& center, float reach, Vector3* outPos, float* outRadius) const {
	const Ball* best = nullptr;
	float bestDistSq = 0.0f;
	for (const Ball& b : balls_) {
		if (b.dead || b.state != State::kThrown) {
			continue;
		}
		const Vector3 off = Subtract(b.pos, center);
		const float distSq = Dot(off, off);
		const float r = radius_ * b.scale + reach;
		if (distSq > r * r) {
			continue;
		}
		if (!best || distSq < bestDistSq) {
			best = &b;
			bestDistSq = distSq;
		}
	}
	if (!best) {
		return false;
	}
	if (outPos) {
		*outPos = best->pos;
	}
	if (outRadius) {
		*outRadius = radius_ * best->scale;
	}
	return true;
}

bool EnemyBallPart::LoadTuning() {
	JsonValue loaded;
	if (!JsonTuning::LoadFile(kTuningPath, loaded)) {
		return false;
	}
	const JsonValue& n = loaded;
	ballPrefab_ = n["ballPrefab"].AsString(ballPrefab_);
	ReadFloat(n, "speed", speed_);
	followCamera_ = n["followCamera"].AsBool(followCamera_);
	ReadFloat(n, "turnRate", turnRate_);
	ReadFloat(n, "radius", radius_);
	ReadInt(n, "damage", damage_);
	ReadFloat(n, "life", life_);
	ReadFloat(n, "behindCameraMargin", behindCameraMargin_);
	ReadFloat(n, "despawnDistance", despawnDistance_);
	ReadFloat(n, "reflectSpeed", reflectSpeed_);
	ReadFloat(n, "reflectTurnRate", reflectTurnRate_);
	ReadInt(n, "reflectDamage", reflectDamage_);
	ReadFloat(n, "spinSpeed", spinSpeed_);
	reflectEffect_ = n["reflectEffect"].AsString(reflectEffect_);
	hitEnemyEffect_ = n["hitEnemyEffect"].AsString(hitEnemyEffect_);
	breakEffect_ = n["breakEffect"].AsString(breakEffect_);
	guardEffect_ = n["guardEffect"].AsString(guardEffect_);
	ReadFloat(n, "guardSparkInterval", guardSparkInterval_);
	ReadFloat(n, "aimAssistRange", aimAssistRange_);
	ReadFloat(n, "assistTurnRate", assistTurnRate_);
	bombPrefab_ = n["bombPrefab"].AsString(bombPrefab_);
	ReadFloat(n, "bombFuseSec", bombFuseSec_);
	ReadFloat(n, "explosionRadius", explosionRadius_);
	ReadInt(n, "explosionDamage", explosionDamage_);
	ReadInt(n, "explosionPlayerDamage", explosionPlayerDamage_);
	explodeEffect_ = n["explodeEffect"].AsString(explodeEffect_);
	explodeSound_ = n["explodeSound"].AsString(explodeSound_);
	ReadFloat(n, "chainDelay", chainDelay_);
	return true;
}

void EnemyBallPart::SaveTuning() const {
	JsonValue n = JsonValue::MakeObject();
	n["_comment"] = JsonValue(std::string("打ち返せる弾（27_EnemyModels.md §6、31_RailAction.md §2）。重力なしで turnRate までの速さで自機へ曲がる。近接で打ち返すと reflect の値で敵へ飛ぶ。爆弾は fuse が尽きると explosion の範囲で爆発し、ほかの爆弾を誘爆させる"));
	n["ballPrefab"] = JsonValue(ballPrefab_);
	n["speed"] = JsonValue(static_cast<double>(speed_));
	n["followCamera"] = JsonValue(followCamera_);
	n["turnRate"] = JsonValue(static_cast<double>(turnRate_));
	n["radius"] = JsonValue(static_cast<double>(radius_));
	n["damage"] = JsonValue(static_cast<double>(damage_));
	n["life"] = JsonValue(static_cast<double>(life_));
	n["behindCameraMargin"] = JsonValue(static_cast<double>(behindCameraMargin_));
	n["despawnDistance"] = JsonValue(static_cast<double>(despawnDistance_));
	n["reflectSpeed"] = JsonValue(static_cast<double>(reflectSpeed_));
	n["reflectTurnRate"] = JsonValue(static_cast<double>(reflectTurnRate_));
	n["reflectDamage"] = JsonValue(static_cast<double>(reflectDamage_));
	n["spinSpeed"] = JsonValue(static_cast<double>(spinSpeed_));
	n["reflectEffect"] = JsonValue(reflectEffect_);
	n["hitEnemyEffect"] = JsonValue(hitEnemyEffect_);
	n["breakEffect"] = JsonValue(breakEffect_);
	n["guardEffect"] = JsonValue(guardEffect_);
	n["guardSparkInterval"] = JsonValue(static_cast<double>(guardSparkInterval_));
	n["aimAssistRange"] = JsonValue(static_cast<double>(aimAssistRange_));
	n["assistTurnRate"] = JsonValue(static_cast<double>(assistTurnRate_));
	n["bombPrefab"] = JsonValue(bombPrefab_);
	n["bombFuseSec"] = JsonValue(static_cast<double>(bombFuseSec_));
	n["explosionRadius"] = JsonValue(static_cast<double>(explosionRadius_));
	n["explosionDamage"] = JsonValue(static_cast<double>(explosionDamage_));
	n["explosionPlayerDamage"] = JsonValue(static_cast<double>(explosionPlayerDamage_));
	n["explodeEffect"] = JsonValue(explodeEffect_);
	n["explodeSound"] = JsonValue(explodeSound_);
	n["chainDelay"] = JsonValue(static_cast<double>(chainDelay_));
	JsonTuning::SaveFile(kTuningPath, n);
}

#ifdef _DEBUG
void EnemyBallPart::LaunchTestBombs() {
	if (!host_) {
		return;
	}
	const Vector3 camPos = host_->GetRigCameraPos();
	const Vector3 camForward = host_->GetRigCameraForward();
	const Vector3 right = SafeNormalize(Cross(kWorldUp, camForward), { 1.0f, 0.0f, 0.0f }, kNearZeroLength);
	const Vector3 aim = host_->GetRigPlayerAimPoint();
	const Vector3 center = Add(camPos, Scale(camForward, kTestBombDistance));
	// 横に並べる（数が偶数でも真ん中がそろうように、中心からの段数を半分ずらす）
	const float half = static_cast<float>(testBombCount_ - 1) * kHalf;
	for (int i = 0; i < testBombCount_; ++i) {
		BallLaunchDesc desc;
		desc.pos = Add(center, Scale(right, (static_cast<float>(i) - half) * kTestBombSpacing));
		desc.velocity = Scale(SafeNormalize(Subtract(aim, desc.pos), Scale(camForward, -1.0f), kNearZeroLength), speed_);
		desc.kind = BallKind::kBomb;
		desc.fuseSec = bombFuseSec_;
		desc.reflectAim = static_cast<ReflectAim>(testReflectAim_);
		Launch(desc);
	}
}

void EnemyBallPart::LaunchTestRing() {
	if (!host_ || testRingCount_ <= 0) {
		return;
	}
	const Vector3 camForward = host_->GetRigCameraForward();
	// 円は水平に置く（ボスが自分の周りに置く形）。前の向きは水平にならす
	const Vector3 flatForward = SafeNormalize({ camForward.x, 0.0f, camForward.z }, { 0.0f, 0.0f, 1.0f }, kNearZeroLength);
	const Vector3 center = Add(host_->GetRigPlayerAimPoint(), Scale(flatForward, kTestRingDistance));
	const float step = kTwoPi / static_cast<float>(testRingCount_);
	for (int i = 0; i < testRingCount_; ++i) {
		const float angle = step * static_cast<float>(i);
		BallLaunchDesc desc;
		desc.pos = { center.x + std::cos(angle) * testRingRadius_, center.y, center.z + std::sin(angle) * testRingRadius_ };
		desc.velocity = { 0.0f, 0.0f, 0.0f };
		desc.homingTurnRate = 0.0f;
		desc.followCamera = testRingFollowCamera_;
		desc.kind = BallKind::kBomb;
		desc.fuseSec = bombFuseSec_;
		desc.reflectAim = static_cast<ReflectAim>(testReflectAim_);
		Launch(desc);
	}
}
#endif

void EnemyBallPart::OnImGui() {
#ifdef _DEBUG
	ImGui::Text("Balls: %d", static_cast<int>(balls_.size()));
	ImGuiInput::InputString<kNameBufferSize>("Ball Prefab", ballPrefab_);
	ImGui::DragFloat("Speed", &speed_, 0.1f, 0.0f, 100.0f, "%.1f m/s");
	ImGui::Checkbox("Follow Camera (レールの前進と一緒に動く)", &followCamera_);
	ImGui::DragFloat("Turn Rate", &turnRate_, 0.01f, 0.0f, 10.0f, "%.2f rad/s");
	ImGui::DragFloat("Radius", &radius_, 0.01f, 0.05f, 5.0f, "%.2f (x scale)");
	ImGui::DragInt("Damage", &damage_, 1.0f, 0, 999);
	ImGui::DragFloat("Life", &life_, 0.1f, 0.5f, 60.0f, "%.1f s");
	ImGui::DragFloat("Behind Camera Margin", &behindCameraMargin_, 0.1f, 0.0f, 20.0f, "%.1f m");
	ImGui::DragFloat("Despawn Distance", &despawnDistance_, 1.0f, 10.0f, 2000.0f, "%.0f m");
	ImGui::SeparatorText("Reflect");
	ImGui::DragFloat("Reflect Speed", &reflectSpeed_, 0.5f, 0.0f, 300.0f, "%.1f m/s");
	ImGui::DragFloat("Reflect Turn Rate", &reflectTurnRate_, 0.1f, 0.0f, 50.0f, "%.1f rad/s");
	ImGui::DragInt("Reflect Damage", &reflectDamage_, 1.0f, 0, 9999);
	ImGui::DragFloat("Spin Speed", &spinSpeed_, 0.1f, 0.0f, 30.0f, "%.1f rad/s");
	ImGuiInput::InputString<kNameBufferSize>("Reflect Effect", reflectEffect_);
	ImGuiInput::InputString<kNameBufferSize>("Hit Enemy Effect", hitEnemyEffect_);
	ImGuiInput::InputString<kNameBufferSize>("Break Effect", breakEffect_);
	ImGui::SeparatorText("Reflect Assist (kPlayerFacing)");
	ImGui::DragFloat("Assist Range", &aimAssistRange_, 1.0f, 0.0f, 500.0f, "%.0f m");
	ImGui::DragFloat("Assist Turn Rate", &assistTurnRate_, 0.1f, 0.0f, 50.0f, "%.1f rad/s");
	ImGui::SeparatorText("Bomb");
	ImGuiInput::InputString<kNameBufferSize>("Bomb Prefab", bombPrefab_);
	ImGui::DragFloat("Fuse (Test)", &bombFuseSec_, 0.1f, 0.1f, 30.0f, "%.1f s");
	ImGui::DragFloat("Explosion Radius", &explosionRadius_, 0.1f, 0.1f, 50.0f, "%.1f m");
	ImGui::DragInt("Explosion Damage", &explosionDamage_, 1.0f, 0, 9999);
	ImGui::DragInt("Explosion Player Damage", &explosionPlayerDamage_, 1.0f, 0, 999);
	ImGuiInput::InputString<kNameBufferSize>("Explode Effect", explodeEffect_);
	ImGuiInput::InputString<kNameBufferSize>("Explode Sound", explodeSound_);
	ImGui::DragFloat("Chain Delay", &chainDelay_, 0.01f, 0.0f, 2.0f, "%.2f s");
	ImGui::SeparatorText("Test Bomb");
	ImGui::Combo("Reflect Aim", &testReflectAim_, "kOwner\0kPlayerFacing\0");
	ImGui::SliderInt("Count", &testBombCount_, 1, kTestBombCountMax);
	if (ImGui::Button("Launch Test Bomb")) {
		LaunchTestBombs();
	}
	ImGui::SeparatorText("Test Ring (止まる円形の爆弾)");
	ImGui::SliderInt("Ring Count", &testRingCount_, 1, kTestRingCountMax);
	ImGui::DragFloat("Ring Radius", &testRingRadius_, 0.1f, 0.5f, 30.0f, "%.1f m");
	ImGui::Checkbox("Ring Follow Camera (レール中は ON・ボス戦は OFF)", &testRingFollowCamera_);
	if (ImGui::Button("Launch Test Ring")) {
		LaunchTestRing();
	}
	if (hasLastReflectHit_) {
		constexpr std::array<const char*, 4> kTargetNames = { "None", "Boss", "Enemy", "Bomb" };
		ImGui::Text("Last Reflect: id %u  %s  target %s  boss %s  hit %d  killed %d%s",
			lastReflectHit_.id,
			lastReflectHit_.kind == BallKind::kBomb ? "Bomb" : "Ball",
			kTargetNames[static_cast<size_t>(lastReflectHit_.target)],
			lastReflectHit_.bossHit ? "yes" : "no",
			lastReflectHit_.enemiesHit,
			lastReflectHit_.enemiesKilled,
			lastReflectHit_.chained ? "  (chained)" : "");
	}
	if (ImGui::Button("Save##EnemyBall")) {
		SaveTuning();
	}
	ImGui::SameLine();
	if (ImGui::Button("Load##EnemyBall")) {
		LoadTuning();
	}
#endif
}
