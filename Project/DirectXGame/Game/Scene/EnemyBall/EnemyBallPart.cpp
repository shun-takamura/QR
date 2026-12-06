#include "EnemyBallPart.h"

#include "Enemy/Rig/IEnemyRigHost.h"
#include "Enemy/Rig/EnemyRigPart.h"
#include "IImGuiEditable.h"
#include "Components/Gameplay.h"
#include "Components/CollisionManager.h"
#include "Physics/CollisionGeometry.h"
#include "Effect/EffectManager.h"
#include "SoundManager.h"
#include "RandomGenerator.h"
#include "Json/JsonValue.h"
#include "Json/JsonParser.h"
#include "Json/JsonWriter.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>

#ifdef _DEBUG
#include "imgui.h"
#endif

namespace {
	constexpr const char* kTuningPath = "Resources/Json/Tuning/EnemyBall.json";
	// JSON の字下げ
	constexpr int kJsonIndentWidth = 2;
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

	Vector3 Add(const Vector3& a, const Vector3& b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
	Vector3 Sub(const Vector3& a, const Vector3& b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
	Vector3 Mul(const Vector3& a, float s) { return { a.x * s, a.y * s, a.z * s }; }
	float Dot3(const Vector3& a, const Vector3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
	Vector3 Normalized(const Vector3& v, const Vector3& fallback) {
		const float l = std::sqrt(Dot3(v, v));
		return l > kNearZeroLength ? Mul(v, 1.0f / l) : fallback;
	}

	/// <summary>今の向きを目標の向きへ、最大 maxAngle だけ回す</summary>
	/// <param name="from">今の向き（単位ベクトル）</param>
	/// <param name="to">目標の向き（単位ベクトル）</param>
	/// <param name="maxAngle">回してよい角度 [ラジアン]</param>
	/// <returns>回した向き</returns>
	Vector3 TurnToward(const Vector3& from, const Vector3& to, float maxAngle) {
		const float angle = std::acos(std::clamp(Dot3(from, to), -1.0f, 1.0f));
		if (angle <= maxAngle || angle < kNearZeroLength) {
			return to;
		}
		const float t = maxAngle / angle;
		return Normalized(Add(Mul(from, 1.0f - t), Mul(to, t)), to);
	}

	/// <summary>JSON の数を float で読む</summary>
	/// <param name="node">読む欄</param>
	/// <param name="key">キー</param>
	/// <param name="v">読み込み先（無ければそのまま）</param>
	void ReadFloat(const JsonValue& node, const char* key, float& v) {
		v = static_cast<float>(node[key].AsDouble(v));
	}
	/// <summary>JSON の数を int で読む</summary>
	/// <param name="node">読む欄</param>
	/// <param name="key">キー</param>
	/// <param name="v">読み込み先（無ければそのまま）</param>
	void ReadInt(const JsonValue& node, const char* key, int& v) {
		v = static_cast<int>(node[key].AsDouble(static_cast<double>(v)));
	}
#ifdef _DEBUG
	/// <summary>文字列の入力欄</summary>
	/// <param name="label">見出し</param>
	/// <param name="s">編集する文字列</param>
	void InputString(const char* label, std::string& s) {
		char buf[kNameBufferSize];
		std::snprintf(buf, sizeof(buf), "%s", s.c_str());
		if (ImGui::InputText(label, buf, sizeof(buf))) {
			s = buf;
		}
	}
#endif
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
	IImGuiEditable* e = host_->SpawnRigEntity(ballPrefab_, pos);
	if (!e) {
		return false;
	}
	Ball b;
	b.id = nextId_++;
	if (nextId_ == kInvalidBall) {
		nextId_ = 1;
	}
	b.entity = e;
	b.owner = owner;
	b.pos = pos;
	b.scale = scale;
	b.life = life_;
	const Vector3 dir = Normalized(Sub(host_->GetRigPlayerAimPoint(), pos), { 0.0f, 0.0f, -1.0f });
	b.velocity = Mul(dir, speed_);
	e->SetScale({ scale, scale, scale });
	// 当たり判定（外殻 EnemyGuard：自機の弾を弾く）は見た目の大きさに合わせる（判定は実体の拡大を見ない）
	{
		Collider& col = Gameplay::Of(e).GetCollider();
		col.enabled = true;
		col.shape = ColliderShape::Sphere;
		col.radius = radius_ * scale;
	}
	// 抱えていた球は小さくなり、EnemyRigPart が時間で抱え直す
	Gameplay::Of(owner).GetRigState().heldBall = 0.0f;
	Gameplay::Of(owner).GetRigState().ballOut = true;
	entities_.insert(e);
	balls_.push_back(b);
	return true;
}

bool EnemyBallPart::TouchesPlayerMelee(const Ball& b) const {
	bool touched = false;
	Collider ballCol;
	ballCol.enabled = true;
	ballCol.shape = ColliderShape::Sphere;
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
	const Vector3 off = Sub(b.pos, reachCenter);
	const float r = radius_ * b.scale + reachRadius;
	return Dot3(off, off) <= r * r;
}

void EnemyBallPart::Update(float dt) {
	if (!host_) {
		return;
	}
	std::vector<PlayerBeamHit> hits;
	const Vector3 camPos = host_->GetRigCameraPos();
	const Vector3 camForward = host_->GetRigCameraForward();
	// カメラが進んだ分（レールの前進）。投げた球もこれだけ一緒に動かし、自機へ迫る速さを speed_ のままにする
	Vector3 camStep{ 0.0f, 0.0f, 0.0f };
	if (followCamera_ && hasPrevCamPos_) {
		camStep = Sub(camPos, prevCamPos_);
		if (Dot3(camStep, camStep) > kCameraJumpDistance * kCameraJumpDistance) {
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
		if (!b.entity || !host_->IsRigEntityAlive(b.entity)) {
			b.entity = nullptr;
			ReleaseOwner(b);
			b.dead = true;
			continue;
		}
		b.life -= dt;
		b.guardSparkTimer -= dt;
		const Vector3 prev = b.pos;

		if (b.state == State::Thrown) {
			b.pos = Add(b.pos, camStep);
			// ゆっくり自機へ曲がる（重力なし・速さは一定）
			const Vector3 cur = Normalized(b.velocity, { 0.0f, 0.0f, -1.0f });
			const Vector3 want = Normalized(Sub(host_->GetRigPlayerAimPoint(), b.pos), cur);
			b.velocity = Mul(TurnToward(cur, want, turnRate_ * dt), speed_);
			// 近接が当たったら打ち返す
			if (TouchesPlayerMelee(b)) {
				b.state = State::Reflected;
				b.life = life_;
				// 打ち返した球は自機の弾を弾かない（自機の攻撃になった）
				Gameplay::Of(b.entity).GetCollider().enabled = false;
				Vector3 back = Mul(cur, -1.0f);
				if (b.owner) {
					if (const Vector3* op = b.owner->GetEditableTranslate()) {
						back = Normalized(Sub(*op, b.pos), back);
					}
				}
				b.velocity = Mul(back, reflectSpeed_);
				if (!reflectEffect_.empty()) {
					EffectManager::GetInstance()->Play(reflectEffect_, b.pos);
				}
				// 選ぶのは見た目用の乱数（ゲーム用の乱数の並びをずらさない）
				const float pick = RandomGenerator::GetInstance()->NextVisualFloat(0.0f, static_cast<float>(kReflectSounds.size()));
				const size_t index = (std::min)(static_cast<size_t>(pick), kReflectSounds.size() - 1);
				SoundManager::GetInstance()->Play2DSound(kReflectSounds[index]);
			}
		} else {
			// 打ち返した球は投げた敵へ速く曲がる（敵が消えていたらまっすぐ）
			const Vector3 cur = Normalized(b.velocity, { 0.0f, 0.0f, 1.0f });
			Vector3 dir = cur;
			if (b.owner) {
				if (const Vector3* op = b.owner->GetEditableTranslate()) {
					dir = TurnToward(cur, Normalized(Sub(*op, b.pos), cur), reflectTurnRate_ * dt);
				}
			}
			b.velocity = Mul(dir, reflectSpeed_);
		}

		b.pos = Add(b.pos, Mul(b.velocity, dt));

		// 打ち返した球：通った線分に重なった最初の敵へ当てる
		if (b.state == State::Reflected) {
			hits.clear();
			host_->CollectRigEnemiesOnSegment(prev, b.pos, radius_ * b.scale, hits);
			if (!hits.empty()) {
				host_->DamageRigEnemy(hits.front(), reflectDamage_, hitEnemyEffect_);
				Break(b, std::string());
				continue;
			}
		}

		// 寿命・カメラから遠い
		const Vector3 fromCam = Sub(b.pos, camPos);
		if (b.life <= 0.0f || Dot3(fromCam, fromCam) > despawnDistance_ * despawnDistance_) {
			Break(b, breakEffect_);
			continue;
		}
		// 投げた球がカメラの後ろへ抜けた：画面の外なので砕けるエフェクトは出さずに消す
		if (b.state == State::Thrown && Dot3(fromCam, camForward) < -behindCameraMargin_) {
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

void EnemyBallPart::Break(Ball& b, const std::string& effect) {
	if (!effect.empty()) {
		EffectManager::GetInstance()->Play(effect, b.pos);
	}
	ReleaseOwner(b);
	b.dead = true;
}

void EnemyBallPart::ReleaseOwner(Ball& b) {
	if (b.owner && host_ && host_->IsRigEntityAlive(b.owner)) {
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
		if (b.dead || b.state != State::Thrown) {
			continue;
		}
		if (!CollisionGeometry::TestSphereCapsule(b.pos, radius_ * b.scale, capsuleCenter, capsuleAxes, capsuleHeight, capsuleRadius)) {
			continue;
		}
		out.id = b.id;
		out.damage = damage_;
		out.sourcePos = b.pos;
		out.attacker = b.owner;
		return true;
	}
	return false;
}

void EnemyBallPart::ConsumeHit(BallId id) {
	for (Ball& b : balls_) {
		if (b.id == id && !b.dead) {
			Break(b, breakEffect_);
		}
	}
}

void EnemyBallPart::SparkOnSegment(const Vector3& from, const Vector3& to, float radius) {
	const Vector3 d = Sub(to, from);
	const float lenSq = Dot3(d, d);
	if (lenSq < kNearZeroLength) {
		return;
	}
	for (Ball& b : balls_) {
		if (b.dead || b.state != State::Thrown || b.guardSparkTimer > 0.0f) {
			continue;
		}
		// 球の中心から線分までの最も近い点
		const float s = std::clamp(Dot3(Sub(b.pos, from), d) / lenSq, 0.0f, 1.0f);
		const Vector3 closest = Add(from, Mul(d, s));
		const Vector3 off = Sub(b.pos, closest);
		const float r = radius_ * b.scale + radius;
		if (Dot3(off, off) > r * r) {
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
		if (b.dead || b.state != State::Thrown) {
			continue;
		}
		const Vector3 off = Sub(b.pos, center);
		const float distSq = Dot3(off, off);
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
	if (!std::filesystem::exists(kTuningPath)) {
		return false;
	}
	const auto result = JsonParser::ParseFile(kTuningPath);
	if (!result.success) {
		return false;
	}
	const JsonValue& n = result.value;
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
	return true;
}

void EnemyBallPart::SaveTuning() const {
	JsonValue n = JsonValue::MakeObject();
	n["_comment"] = JsonValue(std::string("CreateBall の球（27_EnemyModels.md §6）。重力なしで turnRate までの速さで自機へ曲がる。近接で打ち返すと reflect の値で敵へ飛ぶ"));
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
	std::filesystem::path path(kTuningPath);
	if (path.has_parent_path()) {
		std::error_code ec;
		std::filesystem::create_directories(path.parent_path(), ec);
	}
	JsonWriter::WriteFile(kTuningPath, n, { true, kJsonIndentWidth });
}

void EnemyBallPart::OnImGui() {
#ifdef _DEBUG
	ImGui::Text("Balls: %d", static_cast<int>(balls_.size()));
	InputString("Ball Prefab", ballPrefab_);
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
	InputString("Reflect Effect", reflectEffect_);
	InputString("Hit Enemy Effect", hitEnemyEffect_);
	InputString("Break Effect", breakEffect_);
	if (ImGui::Button("Save##EnemyBall")) {
		SaveTuning();
	}
	ImGui::SameLine();
	if (ImGui::Button("Load##EnemyBall")) {
		LoadTuning();
	}
#endif
}
