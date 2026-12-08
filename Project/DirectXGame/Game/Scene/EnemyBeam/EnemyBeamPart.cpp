#include "EnemyBeamPart.h"

#include "Enemy/Rig/IEnemyRigHost.h"
#include "IImGuiEditable.h"
#include "Effect/EffectManager.h"
#include "SoundManager.h"
#include "Physics/CollisionGeometry.h"
#include "Json/JsonValue.h"
#include "Json/JsonTuningIO.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#ifdef _DEBUG
#include "imgui.h"
#endif

namespace {
	constexpr const char* kTuningPath = "Resources/Json/Tuning/EnemyBeam.json";
	// 文字列の入力欄の長さ
	constexpr size_t kNameBufferSize = 64;
	// これより短いベクトルは長さ 0 とみなす
	constexpr float kNearZeroLength = 1e-5f;
	// 点滅の 1 周のうち見せている割合
	constexpr float kBlinkOnRatio = 0.5f;
	// 線分の中心を求める割合
	constexpr float kHalf = 0.5f;
	// 予兆の始まりの音・撃つ音
	constexpr const char* kTelegraphSound = "se_boss_telegraph";
	constexpr const char* kFireSound = "se_enemy_beam";

	Vector3 Add(const Vector3& a, const Vector3& b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
	Vector3 Sub(const Vector3& a, const Vector3& b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
	Vector3 Mul(const Vector3& a, float s) { return { a.x * s, a.y * s, a.z * s }; }
	float Dot3(const Vector3& a, const Vector3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
	Vector3 Normalized(const Vector3& v, const Vector3& fallback) {
		const float l = std::sqrt(Dot3(v, v));
		return l > kNearZeroLength ? Mul(v, 1.0f / l) : fallback;
	}

	/// <summary>向きをピッチ・ヨーにする（GameScene のビルボード・EffectInstance のビームの向きと同じ）</summary>
	/// <param name="dir">向き（正規化済み）</param>
	/// <returns>オイラー角 [ラジアン]</returns>
	Vector3 DirectionToEuler(const Vector3& dir) {
		const float yaw = std::atan2(dir.x, dir.z);
		const float horizLen = std::sqrt(dir.x * dir.x + dir.z * dir.z);
		const float pitch = std::atan2(-dir.y, horizLen);
		return { pitch, yaw, 0.0f };
	}

	/// <summary>今の向きを目標の向きへ、1 フレームに最大 maxAngle だけ回す</summary>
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

	using JsonTuning::ReadFloat;
}

void EnemyBeamPart::Initialize(IEnemyRigHost* host) {
	host_ = host;
	LoadTuning();
}

EnemyBeamPart::BeamId EnemyBeamPart::Start(IImGuiEditable* owner) {
	if (!owner || !owner->GetEditableTranslate()) {
		return kInvalidBeam;
	}
	Beam b;
	b.id = nextId_++;
	if (nextId_ == kInvalidBeam) {
		nextId_ = 1;
	}
	b.owner = owner;
	b.phase = Phase::Aim;
	// 最初の向きは自機へ（ビルボードで向いていたのと同じ）
	const Vector3 pos = *owner->GetEditableTranslate();
	const Vector3 target = host_ ? host_->GetRigPlayerAimPoint() : Add(pos, { 0.0f, 0.0f, 1.0f });
	b.dir = Normalized(Sub(target, pos), { 0.0f, 0.0f, 1.0f });
	UpdateMuzzle(b);
	if (!telegraphEffect_.empty()) {
		b.telegraphHandle = EffectManager::GetInstance()->Play(telegraphEffect_, b.from);
		ApplyEffectPose(b.telegraphHandle, b);
	}
	SoundManager::GetInstance()->Play2DSound(kTelegraphSound);
	beams_.push_back(b);
	return b.id;
}

bool EnemyBeamPart::IsActive(BeamId id) const {
	for (const Beam& b : beams_) {
		if (b.id == id) {
			return !b.done;
		}
	}
	return false;
}

void EnemyBeamPart::UpdateMuzzle(Beam& b) const {
	if (const Vector3* p = b.owner ? b.owner->GetEditableTranslate() : nullptr) {
		b.from = Add(*p, Mul(b.dir, muzzle_));
	}
}

void EnemyBeamPart::ApplyEffectPose(uint64_t handle, const Beam& b) const {
	if (handle == 0) {
		return;
	}
	EffectManager* em = EffectManager::GetInstance();
	em->SetPosition(handle, b.from);
	em->SetRotation(handle, DirectionToEuler(b.dir));
	em->SetBeamLength(handle, length_);
}

void EnemyBeamPart::ReleaseEffects(Beam& b) const {
	EffectManager* em = EffectManager::GetInstance();
	if (b.telegraphHandle != 0) {
		em->Release(b.telegraphHandle);
		b.telegraphHandle = 0;
	}
	if (b.beamHandle != 0) {
		em->Release(b.beamHandle);
		b.beamHandle = 0;
	}
}

void EnemyBeamPart::Update(float dt) {
	for (Beam& b : beams_) {
		if (b.done) {
			continue;
		}
		// 撃った敵が消えたらビームも消える
		if (!b.owner || !host_ || !host_->IsRigEntityAlive(b.owner)) {
			b.done = true;
			continue;
		}
		b.timer += dt;
		switch (b.phase) {
		case Phase::Aim: {
			// 自機を遅れて追う（瞬間で合わせないので、動いていれば少しずれる）
			const Vector3* p = b.owner->GetEditableTranslate();
			const Vector3 want = Normalized(Sub(host_->GetRigPlayerAimPoint(), *p), b.dir);
			b.dir = TurnToward(b.dir, want, aimTurnRate_ * dt);
			if (b.timer >= aimTime_) {
				b.phase = Phase::Lock;
				b.timer = 0.0f;
			}
			break;
		}
		case Phase::Lock: {
			// 向きは固定。予兆を点滅させる（見せない間は長さ 0）
			const float cycle = lockBlinkRate_ > 0.0f ? std::fmod(b.timer * lockBlinkRate_, 1.0f) : 0.0f;
			if (b.telegraphHandle != 0) {
				EffectManager::GetInstance()->SetBeamLength(b.telegraphHandle, cycle < kBlinkOnRatio ? length_ : 0.0f);
			}
			if (b.timer >= lockTime_) {
				b.phase = Phase::Fire;
				b.timer = 0.0f;
				if (b.telegraphHandle != 0) {
					EffectManager::GetInstance()->Release(b.telegraphHandle);
					b.telegraphHandle = 0;
				}
				if (!beamEffect_.empty()) {
					b.beamHandle = EffectManager::GetInstance()->Play(beamEffect_, b.from);
				}
				SoundManager::GetInstance()->Play2DSound(kFireSound);
			}
			break;
		}
		case Phase::Fire:
			if (b.timer >= fireTime_) {
				b.done = true;
			}
			break;
		}
		if (b.done) {
			continue;
		}
		// コアをビームの向きへ向け（撃っている間はビルボードを止めている）、撃つ所とエフェクトを付け直す
		b.owner->SetRotate(DirectionToEuler(b.dir));
		UpdateMuzzle(b);
		if (b.phase == Phase::Aim) {
			ApplyEffectPose(b.telegraphHandle, b);
		} else if (b.phase == Phase::Lock && b.telegraphHandle != 0) {
			EffectManager::GetInstance()->SetPosition(b.telegraphHandle, b.from);
			EffectManager::GetInstance()->SetRotation(b.telegraphHandle, DirectionToEuler(b.dir));
		} else if (b.phase == Phase::Fire) {
			ApplyEffectPose(b.beamHandle, b);
		}
	}

	for (auto it = beams_.begin(); it != beams_.end();) {
		if (!it->done) {
			++it;
			continue;
		}
		ReleaseEffects(*it);
		it = beams_.erase(it);
	}
}

void EnemyBeamPart::Clear() {
	for (Beam& b : beams_) {
		ReleaseEffects(b);
	}
	beams_.clear();
}

bool EnemyBeamPart::FindPlayerHit(const Vector3& capsuleCenter, const Vector3* capsuleAxes, float capsuleHeight, float capsuleRadius,
	bool skipDodgeable, PlayerHit& out) const {
	if (!capsuleAxes) {
		return false;
	}
	// 敵のビームは回避できる攻撃（ジャスト回避の無敵中は当たらない）
	if (skipDodgeable) {
		return false;
	}
	for (const Beam& b : beams_) {
		if (b.done || b.consumed || b.phase != Phase::Fire) {
			continue;
		}
		// ビームを長さ length_・半径 radius_ のカプセルとして判定する（軸 [1] がビームの向き）
		Vector3 beamAxes[3];
		beamAxes[1] = b.dir;
		beamAxes[0] = { 1.0f, 0.0f, 0.0f };
		beamAxes[2] = { 0.0f, 0.0f, 1.0f };
		const Vector3 center = Add(b.from, Mul(b.dir, length_ * kHalf));
		if (!CollisionGeometry::TestCapsuleCapsule(center, beamAxes, length_, radius_,
			capsuleCenter, capsuleAxes, capsuleHeight, capsuleRadius)) {
			continue;
		}
		out.id = b.id;
		out.damage = damage_;
		out.sourcePos = b.from;
		out.attacker = b.owner;
		out.guardable = true;
		out.dodgeable = true;
		out.justDodgeable = true;
		return true;
	}
	return false;
}

void EnemyBeamPart::ConsumeHit(BeamId id) {
	for (Beam& b : beams_) {
		if (b.id == id) {
			b.consumed = true;
		}
	}
}

bool EnemyBeamPart::LoadTuning() {
	JsonValue loaded;
	if (!JsonTuning::LoadFile(kTuningPath, loaded)) {
		return false;
	}
	const JsonValue& n = loaded;
	telegraphEffect_ = n["telegraphEffect"].AsString(telegraphEffect_);
	beamEffect_ = n["beamEffect"].AsString(beamEffect_);
	ReadFloat(n, "aimTime", aimTime_);
	ReadFloat(n, "lockTime", lockTime_);
	ReadFloat(n, "fireTime", fireTime_);
	ReadFloat(n, "length", length_);
	ReadFloat(n, "radius", radius_);
	ReadFloat(n, "muzzle", muzzle_);
	ReadFloat(n, "aimTurnRate", aimTurnRate_);
	ReadFloat(n, "lockBlinkRate", lockBlinkRate_);
	damage_ = static_cast<int>(n["damage"].AsDouble(static_cast<double>(damage_)));
	return true;
}

void EnemyBeamPart::SaveTuning() const {
	JsonValue n = JsonValue::MakeObject();
	n["_comment"] = JsonValue(std::string("Turret の赤黒のビーム（27_EnemyModels.md §4.2）。予兆 aimTime で自機を追い、lockTime 固定して点滅、fireTime 撃つ"));
	n["telegraphEffect"] = JsonValue(telegraphEffect_);
	n["beamEffect"] = JsonValue(beamEffect_);
	n["aimTime"] = JsonValue(static_cast<double>(aimTime_));
	n["lockTime"] = JsonValue(static_cast<double>(lockTime_));
	n["fireTime"] = JsonValue(static_cast<double>(fireTime_));
	n["length"] = JsonValue(static_cast<double>(length_));
	n["radius"] = JsonValue(static_cast<double>(radius_));
	n["muzzle"] = JsonValue(static_cast<double>(muzzle_));
	n["aimTurnRate"] = JsonValue(static_cast<double>(aimTurnRate_));
	n["lockBlinkRate"] = JsonValue(static_cast<double>(lockBlinkRate_));
	n["damage"] = JsonValue(static_cast<double>(damage_));
	JsonTuning::SaveFile(kTuningPath, n);
}

void EnemyBeamPart::OnImGui() {
#ifdef _DEBUG
	ImGui::Text("Active beams: %d", static_cast<int>(beams_.size()));
	char buf[kNameBufferSize];
	std::snprintf(buf, sizeof(buf), "%s", telegraphEffect_.c_str());
	if (ImGui::InputText("Telegraph Effect", buf, sizeof(buf))) {
		telegraphEffect_ = buf;
	}
	std::snprintf(buf, sizeof(buf), "%s", beamEffect_.c_str());
	if (ImGui::InputText("Beam Effect", buf, sizeof(buf))) {
		beamEffect_ = buf;
	}
	ImGui::DragFloat("Aim Time", &aimTime_, 0.01f, 0.0f, 5.0f, "%.2f s");
	ImGui::DragFloat("Lock Time", &lockTime_, 0.01f, 0.0f, 3.0f, "%.2f s");
	ImGui::DragFloat("Fire Time", &fireTime_, 0.01f, 0.0f, 5.0f, "%.2f s");
	ImGui::DragFloat("Length", &length_, 1.0f, 1.0f, 1000.0f, "%.0f m");
	ImGui::DragFloat("Radius", &radius_, 0.02f, 0.05f, 10.0f, "%.2f m");
	ImGui::DragFloat("Muzzle", &muzzle_, 0.01f, 0.0f, 5.0f, "%.2f m");
	ImGui::DragFloat("Aim Turn Rate", &aimTurnRate_, 0.05f, 0.0f, 30.0f, "%.2f rad/s");
	ImGui::DragFloat("Lock Blink", &lockBlinkRate_, 0.5f, 0.0f, 60.0f, "%.1f /s");
	ImGui::DragInt("Damage", &damage_, 1.0f, 0, 999);
	if (ImGui::Button("Save##EnemyBeam")) {
		SaveTuning();
	}
	ImGui::SameLine();
	if (ImGui::Button("Load##EnemyBeam")) {
		LoadTuning();
	}
#endif
}
