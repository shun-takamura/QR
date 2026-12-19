#include "BossWeakPoints.h"

#include <algorithm>
#include <cmath>

#include "IImGuiEditable.h"
#include "Components/Gameplay.h"
#include "Effect/EffectManager.h"
#include "SoundManager.h"
#include "MathUtility.h"
#include "Primitive/PrimitiveInstance.h"
#include "Json/JsonValue.h"
#include "Json/JsonVector.h"
#include "Json/JsonTuningIO.h"

#ifdef _DEBUG
#include "imgui.h"
#endif

using namespace ArcanaEngine;

namespace {
	// 球のメッシュ（PrimitiveGenerator::CreateSphere の既定）の半径 [m]。拡大 = 半径 ÷ これ
	constexpr float kSphereMeshRadius = 0.5f;
	// これより短い秒数は 0 とみなす（0 割りを避ける）
	constexpr float kMinSeconds = 1e-4f;
	// 脈打ちの波を 0〜1 にする中心と振れ幅
	constexpr float kHalf = 0.5f;
	// 向きを比べる時に「同じ位置」とみなす長さの 2 乗の積の下限（0 割りを避ける）
	constexpr float kMinLengthSqProduct = 1e-6f;
}

void BossWeakPoints::Update(float dt, const BossRig& rig, IImGuiEditable* body, std::vector<BossPartHit>& hits) {
	time_ += dt;
	if (hitFlash_ > 0.0f) {
		hitFlash_ = (std::max)(0.0f, hitFlash_ - dt / (std::max)(hitFlashSeconds_, kMinSeconds));
	}
	// 球は前のフレームの位置で当たりを取ったので、出し入れ・置き直しの前に読む（硬直の最後のフレームの当たりも数える）
	if (body) {
		const bool onSide = IsPlayerOnExposedSide(rig);
		for (Sphere& s : spheres_) {
			if (s.active) {
				ResolveHits(s, body, hits, onSide);
			}
		}
	}
	SyncSpheres(rig, body);
	for (Sphere& s : spheres_) {
		if (s.active) {
			ApplySpherePose(s, ComputeSpherePos(s, rig));
		}
	}
}

void BossWeakPoints::SetPlayerPosition(const Vector3* pos) {
	hasPlayerPos_ = pos != nullptr;
	if (pos) {
		playerPos_ = *pos;
	}
}

bool BossWeakPoints::IsPlayerOnExposedSide(const BossRig& rig) const {
	if (!hasPlayerPos_) {
		return true;
	}
	float sign = 0.0f;
	if (current_.part == BossExposedPart::kBack) {
		sign = -1.0f;
	} else if (current_.part == BossExposedPart::kCore) {
		sign = 1.0f;
	} else {
		return true;
	}
	// 胴の前向きと「胴→自機」を水平にして比べる（高さの差で判定が変わらないように）
	const Vector3 center = rig.ToWorldPoint({ 0.0f, 0.0f, 0.0f });
	const Vector3 front = Subtract(rig.ToWorldPoint({ 0.0f, 0.0f, 1.0f }), center);
	Vector3 toPlayer = Subtract(playerPos_, center);
	toPlayer.y = 0.0f;
	const Vector3 frontFlat{ front.x, 0.0f, front.z };
	const float lenSq = Dot(toPlayer, toPlayer) * Dot(frontFlat, frontFlat);
	if (lenSq <= kMinLengthSqProduct) {
		return true;
	}
	const float cosAngle = Dot(toPlayer, frontFlat) / std::sqrt(lenSq);
	return sign * cosAngle >= sideThreshold_;
}

void BossWeakPoints::Clear() {
	for (Sphere& s : spheres_) {
		DestroySphere(s);
	}
	requested_ = BossExposedDef{};
	current_ = BossExposedDef{};
	hitFlash_ = 0.0f;
}

float BossWeakPoints::GetGaugeGain(BossHitKind kind) const {
	if (kind == BossHitKind::kMelee) {
		return gaugeGainMelee_;
	}
	if (kind == BossHitKind::kShot) {
		return gaugeGainShot_;
	}
	return 0.0f;
}

void BossWeakPoints::SyncSpheres(const BossRig& rig, IImGuiEditable* body) {
	// 弱点の場所が変わった（硬直に入った・終わった）・本体が無い：一度全部消す
	const bool partChanged = requested_.part != current_.part;
	if (!body || partChanged) {
		for (Sphere& s : spheres_) {
			DestroySphere(s);
		}
	}
	current_ = body ? requested_ : BossExposedDef{};
	if (!body || current_.part == BossExposedPart::kNone) {
		return;
	}

	if (current_.part == BossExposedPart::kArm) {
		// 刺さった腕：残っている腕ごとに 1 つ。硬直の途中で壊れた腕の球は消す
		for (int i = 0; i < kMaxSpheres; ++i) {
			Sphere& s = spheres_[i];
			const BossRig::Side side = static_cast<BossRig::Side>(i);
			if (!rig.IsArmAlive(side)) {
				DestroySphere(s);
				continue;
			}
			if (!s.active) {
				s.side = side;
				s.part = side == BossRig::Side::kRight ? BossPart::kRightArm : BossPart::kLeftArm;
				SpawnSphere(s, body, ComputeSpherePos(s, rig));
			}
		}
		return;
	}
	// 背中・胴の正面：胴に 1 つ
	Sphere& s = spheres_[0];
	if (!s.active) {
		s.part = BossPart::kCore;
		SpawnSphere(s, body, ComputeSpherePos(s, rig));
	}
}

void BossWeakPoints::SpawnSphere(Sphere& s, IImGuiEditable* body, const Vector3& pos) {
	// 出せなくても active にする（毎フレーム出し直してエフェクトを出し続けないように。実体は nullptr のまま）
	s.active = true;
	s.touch = 0;
	s.entity = host_ ? host_->SpawnRigPiece(prefab_, pos) : nullptr;
	if (!s.entity) {
		return;
	}
	GameplayComponents& g = Gameplay::Of(s.entity);
	// 本体と同じ持ち主にする（1 発が本体と球の両方に入らないように）
	g.SetDamageOwner(body);
	s.lastHp = g.GetHP().currentHP;
	Sphere* target = &s;
	g.GetCollider().onCollision = [target](IImGuiEditable* other) {
		target->touch = static_cast<uint8_t>(target->touch | BossRig::GetTouchBit(other));
	};
	ApplySpherePose(s, pos);
	if (!appearEffect_.empty()) {
		if (auto* em = EffectManager::GetInstance()) {
			em->Play(appearEffect_, pos);
		}
	}
	if (!appearSound_.empty()) {
		SoundManager::GetInstance()->Play2DSound(appearSound_);
	}
}

void BossWeakPoints::DestroySphere(Sphere& s) {
	if (s.entity && host_) {
		host_->DestroyRigPiece(s.entity);
	}
	s = Sphere{};
}

const BossWeakPoints::Placement& BossWeakPoints::CurrentPlacement() const {
	switch (current_.part) {
	case BossExposedPart::kBack:
		return back_;
	case BossExposedPart::kArm:
		return arm_;
	default:
		return core_;
	}
}

Vector3 BossWeakPoints::ComputeSpherePos(const Sphere& s, const BossRig& rig) const {
	const Placement& placement = CurrentPlacement();
	if (current_.part == BossExposedPart::kArm) {
		return Add(rig.GetFistPos(s.side), placement.offset);
	}
	// 背中・胴の正面は、自機の向きではなく胴の向きの基底で置く（30 番 §2.2 の注意）
	return rig.ToWorldPoint(placement.offset);
}

void BossWeakPoints::ApplySpherePose(Sphere& s, const Vector3& pos) {
	if (!s.entity) {
		return;
	}
	if (Vector3* t = s.entity->GetEditableTranslate()) {
		*t = pos;
	}
	const float radius = CurrentPlacement().radius;
	Gameplay::Of(s.entity).GetCollider().radius = radius;
	// 当たった直後は少し大きく・明るく見せる
	const float visualScale = radius / kSphereMeshRadius * (1.0f + (hitFlashScale_ - 1.0f) * hitFlash_);
	s.entity->SetScale({ visualScale, visualScale, visualScale });
	if (auto* prim = dynamic_cast<PrimitiveInstance*>(s.entity)) {
		const float wave = kHalf + kHalf * std::sin(kTwoPi * glowPulseHz_ * time_);
		float alpha = glowAlphaMin_ + (glowAlphaMax_ - glowAlphaMin_) * wave;
		alpha += (1.0f - alpha) * hitFlash_;
		prim->GetMesh().SetColor({ glowColor_.x, glowColor_.y, glowColor_.z, alpha });
	}
}

void BossWeakPoints::ResolveHits(Sphere& s, IImGuiEditable* body, std::vector<BossPartHit>& hits, bool onSide) {
	const uint8_t touch = s.touch;
	s.touch = 0;
	if (!s.entity) {
		return;
	}
	HP& hp = Gameplay::Of(s.entity).GetHP();
	const int own = s.lastHp - hp.currentHP;
	// 球は壊れない（受けた分は本体へ回す）
	hp.currentHP = hp.maxHP;
	s.lastHp = hp.currentHP;
	Vector3 pos{ 0.0f, 0.0f, 0.0f };
	if (const Vector3* t = s.entity->GetEditableTranslate()) {
		pos = *t;
	}

	// 球が先に受けた：受けた分に倍率を掛けて本体へ（突けない側からの当たりは倍率なしで本体へ回すだけ）
	if (own > 0) {
		const BossHitKind kind = BossHitKindFromTouch(touch);
		const float scale = onSide ? current_.ScaleFor(kind == BossHitKind::kShot) : 1.0f;
		const int damage = ScaleBossDamage(own, scale);
		Gameplay::Of(body).GetHP().TakeDamage(damage);
		BossPartHit hit;
		hit.part = s.part;
		hit.kind = kind;
		hit.rawDamage = own;
		hit.damage = damage;
		hit.weak = onSide;
		hit.touch = touch;
		hit.pos = pos;
		hits.push_back(hit);
		if (onSide) {
			PlayHitReaction(s);
		}
		return;
	}
	if (touch == 0 || !onSide) {
		return;
	}
	// 本体・腕が先に受けた：同じフレームに同じ種類の攻撃が触れていた当たりのうち、一番大きい物を弱点への当たりに読み替える
	BossPartHit* best = nullptr;
	for (BossPartHit& h : hits) {
		if (h.weak || h.rawDamage <= 0 || (h.touch & touch) == 0) {
			continue;
		}
		if (!best || h.rawDamage > best->rawDamage) {
			best = &h;
		}
	}
	if (!best) {
		return;
	}
	// 部位の倍率で入った分との差分だけ足す（部位の倍率の方が大きい時は減らさない）
	const int target = ScaleBossDamage(best->rawDamage, current_.ScaleFor(best->kind == BossHitKind::kShot));
	if (target > best->damage) {
		Gameplay::Of(body).GetHP().TakeDamage(target - best->damage);
		best->damage = target;
	}
	best->weak = true;
	best->part = s.part;
	best->pos = pos;
	PlayHitReaction(s);
}

void BossWeakPoints::PlayHitReaction(Sphere& s) {
	Vector3 pos{ 0.0f, 0.0f, 0.0f };
	if (s.entity) {
		if (const Vector3* t = s.entity->GetEditableTranslate()) {
			pos = *t;
		}
	}
	if (!hitEffect_.empty()) {
		if (auto* em = EffectManager::GetInstance()) {
			em->Play(hitEffect_, pos);
		}
	}
	if (!hitSound_.empty()) {
		SoundManager::GetInstance()->Play2DSound(hitSound_);
	}
	hitFlash_ = 1.0f;
}

void BossWeakPoints::LoadTuning(const JsonValue& section) {
	if (!section.IsObject()) {
		return;
	}
	auto readPlacement = [&section](const char* key, Placement& p) {
		const JsonValue& n = section[key];
		if (!n.IsObject()) {
			return;
		}
		p.offset = ReadVector3(n["offset"], p.offset);
		JsonTuning::ReadFloat(n, "radius", p.radius);
	};
	readPlacement("back", back_);
	readPlacement("core", core_);
	readPlacement("arm", arm_);
	JsonTuning::ReadString(section, "prefab", prefab_);
	JsonTuning::ReadString(section, "appearEffect", appearEffect_);
	JsonTuning::ReadString(section, "appearSound", appearSound_);
	JsonTuning::ReadString(section, "hitEffect", hitEffect_);
	JsonTuning::ReadString(section, "hitSound", hitSound_);
	glowColor_ = ReadVector3(section["glowColor"], glowColor_);
	JsonTuning::ReadFloat(section, "glowAlphaMin", glowAlphaMin_);
	JsonTuning::ReadFloat(section, "glowAlphaMax", glowAlphaMax_);
	JsonTuning::ReadFloat(section, "glowPulseHz", glowPulseHz_);
	JsonTuning::ReadFloat(section, "hitFlashSeconds", hitFlashSeconds_);
	JsonTuning::ReadFloat(section, "hitFlashScale", hitFlashScale_);
	JsonTuning::ReadFloat(section, "gaugeGainMelee", gaugeGainMelee_);
	JsonTuning::ReadFloat(section, "gaugeGainShot", gaugeGainShot_);
	JsonTuning::ReadFloat(section, "sideThreshold", sideThreshold_);
}

void BossWeakPoints::SaveTuning(JsonValue& section) const {
	section = JsonValue::MakeObject();
	section["_comment"] = JsonValue(std::string("隙の弱点（30_BossInteraction.md §2.2）。back / core は胴の中心からの位置（胴の右・上・前）[m]、arm は拳からのずれ [m]。radius は球の半径 [m]。gaugeGain は弱点に 1 回当てた時の必殺技ゲージ。sideThreshold は背中は後ろから・胴の正面は前からだけ弱点に数える境目（胴の前向きとの cos。0 で真横まで）"));
	auto writePlacement = [&section](const char* key, const Placement& p) {
		JsonValue n = JsonValue::MakeObject();
		n["offset"] = MakeVector3(p.offset);
		JsonTuning::WriteFloat(n, "radius", p.radius);
		section[key] = std::move(n);
	};
	writePlacement("back", back_);
	writePlacement("core", core_);
	writePlacement("arm", arm_);
	section["prefab"] = JsonValue(prefab_);
	section["appearEffect"] = JsonValue(appearEffect_);
	section["appearSound"] = JsonValue(appearSound_);
	section["hitEffect"] = JsonValue(hitEffect_);
	section["hitSound"] = JsonValue(hitSound_);
	section["glowColor"] = MakeVector3(glowColor_);
	JsonTuning::WriteFloat(section, "glowAlphaMin", glowAlphaMin_);
	JsonTuning::WriteFloat(section, "glowAlphaMax", glowAlphaMax_);
	JsonTuning::WriteFloat(section, "glowPulseHz", glowPulseHz_);
	JsonTuning::WriteFloat(section, "hitFlashSeconds", hitFlashSeconds_);
	JsonTuning::WriteFloat(section, "hitFlashScale", hitFlashScale_);
	JsonTuning::WriteFloat(section, "gaugeGainMelee", gaugeGainMelee_);
	JsonTuning::WriteFloat(section, "gaugeGainShot", gaugeGainShot_);
	JsonTuning::WriteFloat(section, "sideThreshold", sideThreshold_);
}

void BossWeakPoints::OnImGui() {
#ifdef _DEBUG
	ImGui::Text("Exposed: %s melee x%.2f / shot x%.2f", kBossExposedPartNames[static_cast<int>(current_.part)], current_.damageScale, current_.shotDamageScale);
	ImGui::DragFloat("Side Threshold (cos)", &sideThreshold_, 0.01f, -1.0f, 1.0f, "%.2f");
	struct PlacementRow { const char* label; Placement* p; };
	const PlacementRow rows[] = { { "Back", &back_ }, { "Core", &core_ }, { "Arm (拳から)", &arm_ } };
	for (const PlacementRow& row : rows) {
		ImGui::PushID(row.label);
		ImGui::TextUnformatted(row.label);
		ImGui::DragFloat3("Offset", &row.p->offset.x, 0.01f, -10.0f, 10.0f, "%.2f m");
		ImGui::DragFloat("Radius", &row.p->radius, 0.01f, 0.1f, 5.0f, "%.2f m");
		ImGui::PopID();
	}
	ImGui::ColorEdit3("Glow Color", &glowColor_.x);
	ImGui::DragFloat("Glow Alpha Min", &glowAlphaMin_, 0.01f, 0.0f, 1.0f, "%.2f");
	ImGui::DragFloat("Glow Alpha Max", &glowAlphaMax_, 0.01f, 0.0f, 1.0f, "%.2f");
	ImGui::DragFloat("Glow Pulse Hz", &glowPulseHz_, 0.05f, 0.0f, 10.0f, "%.2f");
	ImGui::DragFloat("Hit Flash Seconds", &hitFlashSeconds_, 0.01f, 0.0f, 2.0f, "%.2f");
	ImGui::DragFloat("Hit Flash Scale", &hitFlashScale_, 0.01f, 1.0f, 3.0f, "%.2f");
	ImGui::DragFloat("Gauge Gain (Melee)", &gaugeGainMelee_, 0.1f, 0.0f, 100.0f, "%.1f");
	ImGui::DragFloat("Gauge Gain (Shot)", &gaugeGainShot_, 0.1f, 0.0f, 100.0f, "%.1f");
	ImGui::TextDisabled("Effect: %s / %s  Sound: %s / %s", appearEffect_.c_str(), hitEffect_.c_str(), appearSound_.c_str(), hitSound_.c_str());
#endif
}
