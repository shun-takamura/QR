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
#include "MathUtility.h"

#ifdef _DEBUG
#include "imgui.h"
#include "ImGuiInputString.h"
#endif

using namespace ArcanaEngine;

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

}

void EnemyBeamPart::Initialize(IEnemyRigHost* host) {
	host_ = host;
	LoadTuning();
}

EnemyBeamPart::BeamId EnemyBeamPart::Start(IImGuiEditable* owner) {
	return Start(owner, Options{});
}

EnemyBeamPart::BeamId EnemyBeamPart::Start(IImGuiEditable* owner, const Options& options) {
	if (!owner || !owner->GetEditableTranslate()) {
		return kInvalidBeam;
	}
	Beam b;
	b.id = nextId_++;
	if (nextId_ == kInvalidBeam) {
		nextId_ = 1;
	}
	b.owner = owner;
	b.phase = Phase::kAim;
	// 負の値は EnemyBeam.json の値を使う
	b.fireTurnRate = options.fireTurnRate >= 0.0f ? options.fireTurnRate : fireTurnRate_;
	b.aimTurnRate = options.aimTurnRate >= 0.0f ? options.aimTurnRate : aimTurnRate_;
	b.damage = options.damage >= 0 ? options.damage : damage_;
	b.turnOwner = options.turnOwner;
	b.originProvider = options.originProvider;
	// 最初の向きは自機へ（ビルボードで向いていたのと同じ）
	Vector3 pos = *owner->GetEditableTranslate();
	if (b.originProvider) {
		b.originProvider(pos);
	}
	const Vector3 target = host_ ? host_->GetRigPlayerAimPoint() : Add(pos, { 0.0f, 0.0f, 1.0f });
	b.dir = SafeNormalize(Subtract(target, pos), { 0.0f, 0.0f, 1.0f }, kNearZeroLength);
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
	Vector3 origin{ 0.0f, 0.0f, 0.0f };
	if (b.originProvider && b.originProvider(origin)) {
		b.from = Add(origin, Scale(b.dir, muzzle_));
		return;
	}
	if (const Vector3* p = b.owner ? b.owner->GetEditableTranslate() : nullptr) {
		b.from = Add(*p, Scale(b.dir, muzzle_));
	}
}

Vector3 EnemyBeamPart::GetOrigin(const Beam& b) const {
	Vector3 origin{ 0.0f, 0.0f, 0.0f };
	if (b.originProvider && b.originProvider(origin)) {
		return origin;
	}
	const Vector3* p = b.owner ? b.owner->GetEditableTranslate() : nullptr;
	return p ? *p : b.from;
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
		case Phase::kAim: {
			// 自機を遅れて追う（瞬間で合わせないので、動いていれば少しずれる）
			const Vector3 want = SafeNormalize(Subtract(host_->GetRigPlayerAimPoint(), GetOrigin(b)), b.dir, kNearZeroLength);
			b.dir = TurnToward(b.dir, want, b.aimTurnRate * dt);
			if (b.timer >= aimTime_) {
				b.phase = Phase::kLock;
				b.timer = 0.0f;
			}
			break;
		}
		case Phase::kLock: {
			// 向きは固定。予兆を点滅させる（見せない間は長さ 0）
			const float cycle = lockBlinkRate_ > 0.0f ? std::fmod(b.timer * lockBlinkRate_, 1.0f) : 0.0f;
			if (b.telegraphHandle != 0) {
				EffectManager::GetInstance()->SetBeamLength(b.telegraphHandle, cycle < kBlinkOnRatio ? length_ : 0.0f);
			}
			if (b.timer >= lockTime_) {
				b.phase = Phase::kFire;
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
		case Phase::kFire:
			// 撃っている間も追う設定なら、向きを変える速さの上限つきで自機へ向ける（0 なら固定）
			if (b.fireTurnRate > 0.0f) {
				const Vector3 want = SafeNormalize(Subtract(host_->GetRigPlayerAimPoint(), GetOrigin(b)), b.dir, kNearZeroLength);
				b.dir = TurnToward(b.dir, want, b.fireTurnRate * dt);
			}
			if (b.timer >= fireTime_) {
				b.done = true;
			}
			break;
		}
		if (b.done) {
			continue;
		}
		// コアをビームの向きへ向け（撃っている間はビルボードを止めている）、撃つ所とエフェクトを付け直す
		if (b.turnOwner) {
			b.owner->SetRotate(DirectionToEuler(b.dir));
		}
		UpdateMuzzle(b);
		if (b.phase == Phase::kAim) {
			ApplyEffectPose(b.telegraphHandle, b);
		} else if (b.phase == Phase::kLock && b.telegraphHandle != 0) {
			EffectManager::GetInstance()->SetPosition(b.telegraphHandle, b.from);
			EffectManager::GetInstance()->SetRotation(b.telegraphHandle, DirectionToEuler(b.dir));
		} else if (b.phase == Phase::kFire) {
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
		if (b.done || b.consumed || b.phase != Phase::kFire) {
			continue;
		}
		// ビームを長さ length_・半径 radius_ のカプセルとして判定する（軸 [1] がビームの向き）
		Vector3 beamAxes[3];
		beamAxes[1] = b.dir;
		beamAxes[0] = { 1.0f, 0.0f, 0.0f };
		beamAxes[2] = { 0.0f, 0.0f, 1.0f };
		const Vector3 center = Add(b.from, Scale(b.dir, length_ * kHalf));
		if (!CollisionGeometry::TestCapsuleCapsule(center, beamAxes, length_, radius_,
			capsuleCenter, capsuleAxes, capsuleHeight, capsuleRadius)) {
			continue;
		}
		out.id = b.id;
		out.damage = b.damage;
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

template <class Self, class Visitor>
void EnemyBeamPart::VisitTuning(Self& self, const Visitor& v) {
	if constexpr (!Visitor::kIsReader) {
		v.Json()["_comment"] = JsonValue(std::string("Turret の赤黒のビーム（27_EnemyModels.md §4.2）。予兆 aimTime で自機を追い、lockTime 固定して点滅、fireTime 撃つ。fireTurnRate [rad/秒] が 0 超なら撃っている間も自機を追う（0 は向き固定）"));
	}
	v("telegraphEffect", self.telegraphEffect_);
	v("beamEffect", self.beamEffect_);
	v("aimTime", self.aimTime_);
	v("lockTime", self.lockTime_);
	v("fireTime", self.fireTime_);
	v("length", self.length_);
	v("radius", self.radius_);
	v("muzzle", self.muzzle_);
	v("aimTurnRate", self.aimTurnRate_);
	v("fireTurnRate", self.fireTurnRate_);
	v("lockBlinkRate", self.lockBlinkRate_);
	v("damage", self.damage_);
}

bool EnemyBeamPart::LoadTuning() {
	JsonValue root;
	if (!JsonTuning::LoadFile(kTuningPath, root)) {
		return false;
	}
	VisitTuning(*this, JsonTuning::Reader(root));
	return true;
}

void EnemyBeamPart::SaveTuning() const {
	JsonValue root = JsonValue::MakeObject();
	VisitTuning(*this, JsonTuning::Writer(root));
	JsonTuning::SaveFile(kTuningPath, root);
}

void EnemyBeamPart::OnImGui() {
#ifdef _DEBUG
	ImGui::Text("Active beams: %d", static_cast<int>(beams_.size()));
	ImGuiInput::InputString<kNameBufferSize>("Telegraph Effect", telegraphEffect_);
	ImGuiInput::InputString<kNameBufferSize>("Beam Effect", beamEffect_);
	ImGui::DragFloat("Aim Time", &aimTime_, 0.01f, 0.0f, 5.0f, "%.2f s");
	ImGui::DragFloat("Lock Time", &lockTime_, 0.01f, 0.0f, 3.0f, "%.2f s");
	ImGui::DragFloat("Fire Time", &fireTime_, 0.01f, 0.0f, 5.0f, "%.2f s");
	ImGui::DragFloat("Length", &length_, 1.0f, 1.0f, 1000.0f, "%.0f m");
	ImGui::DragFloat("Radius", &radius_, 0.02f, 0.05f, 10.0f, "%.2f m");
	ImGui::DragFloat("Muzzle", &muzzle_, 0.01f, 0.0f, 5.0f, "%.2f m");
	ImGui::DragFloat("Aim Turn Rate", &aimTurnRate_, 0.05f, 0.0f, 30.0f, "%.2f rad/s");
	ImGui::DragFloat("Lock Blink", &lockBlinkRate_, 0.5f, 0.0f, 60.0f, "%.1f /s");
	ImGui::DragFloat("Fire Turn Rate", &fireTurnRate_, 0.05f, 0.0f, 30.0f, "%.2f rad/s");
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
