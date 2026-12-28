#include "BossRig.h"
#include "BossWeakPoints.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "IImGuiEditable.h"
#include "Components/Gameplay.h"
#include "Effect/EffectManager.h"
#include "SoundManager.h"
#include "Object3DInstance.h"
#include "ModelInstance.h"
#include "Easing.h"
#include "MathUtility.h"
#include "Json/JsonValue.h"
#include "Json/JsonVector.h"
#include "Json/JsonTuningIO.h"
#include "Primitive/DebugDraw.h"

#ifdef _DEBUG
#include "imgui.h"
#endif

using namespace ArcanaEngine;

namespace {
	// 部位のプレハブ（[0] = 左、[1] = 右。左は右のモデルを左右反転したもの）
	constexpr const char* kUpperArmPrefab[] = { "boss_upperarm_l", "boss_upperarm_r" };
	constexpr const char* kForeArmPrefab[] = { "boss_forearm_l", "boss_forearm_r" };
	constexpr const char* kLegPrefab[] = { "boss_leg_l", "boss_leg_r" };
	constexpr const char* kBreakEffect = "Explosion_00";
	constexpr const char* kTuningPath = "Resources/Json/Tuning/BossRig.json";

	/// <summary>JSON の 3 要素の配列を読む（無ければそのまま）</summary>
	/// <param name="node">読む欄</param>
	/// <param name="key">キー</param>
	/// <param name="v">読み込み先</param>
	void ReadTuningVector3(const JsonValue& node, const char* key, Vector3& v) {
		if (node[key].IsArray()) {
			v = ReadVector3(node[key], v);
		}
	}

	// 左右の数（腕・脚）
	constexpr int kSideCount = 2;
	// 向きが決まらない時の向き（真下）
	constexpr Vector3 kNormalizeFallbackDir{ 0.0f, -1.0f, 0.0f };
	// IK で肩から目標までの距離を、届く範囲の端から少し内側に収める余裕 [m]
	constexpr float kIkReachMargin = 1e-3f;
	// これより短い経過時間では歩きを更新しない [秒]
	constexpr float kMinWalkDeltaTime = 1e-5f;
	// 胴の向きが本体の向きへ寄る時間 [秒]
	constexpr float kBodyYawSmoothTime = 0.08f;
	// 接地とみなす高さの余裕 [m]
	constexpr float kGroundedTolerance = 0.3f;
	// 足踏みの速さで割る時の 0 よけ [m/s]
	constexpr float kMinWalkSpeed = 1e-3f;
	// 足踏みの強さが目標へ寄る時間 [秒]
	constexpr float kWalkAmountSmoothTime = 0.15f;
	// 歩幅の下限 [m]（0 割りを防ぐ）
	constexpr float kMinStrideLength = 0.1f;
	// 待機中の腕の揺れの速さ [rad/秒]
	constexpr float kIdleSwaySpeed = 1.7f;
	// 待機中の腕の揺れの左右のずれ [rad]
	constexpr float kIdleSwaySidePhase = 1.3f;
	// 待機中に腕が構えへ寄る時間 [秒]
	constexpr float kIdleArmSmoothTime = 0.2f;
	// 腕が壊れたときに弾く向きの前方成分（外向き 1 に対して）
	constexpr float kBreakKickForward = 0.3f;
	// 腕が壊れたときに破片を弾く水平の速さ [m/s]
	constexpr float kBreakKickHorizontalSpeed = 5.0f;
	// 腕が壊れたときに破片を弾く上向きの速さ [m/s]
	constexpr float kBreakKickUpSpeed = 8.0f;
	// 前腕の破片の弾く水平の速さの倍率（上腕の破片に対して）
	constexpr float kForeKickHorizontalScale = 1.2f;
	// 前腕の破片の弾く上向きの速さの倍率（上腕の破片に対して）
	constexpr float kForeKickUpScale = 0.9f;
	// 撃破で脚が破片になるときの上向きの速さ [m/s]
	constexpr float kLegDebrisUpSpeed = 4.0f;
	// 破片の回転の速さ [rad/秒]
	constexpr float kDebrisSpinSpeed = 6.0f;
	// 破片の回転軸の上向きの成分（外向き 1 に対して。少し斜めに回して単調にしない）
	constexpr float kDebrisSpinAxisUp = 0.4f;
	// 破片が止まる床の高さ（足場からの高さ）[m]
	constexpr float kDebrisFloorOffset = 0.5f;
	// 破片が床で跳ね返るときの縦の速さの倍率
	constexpr float kDebrisBounceRestitution = 0.25f;
	// 破片が床に当たったときの横の速さの倍率
	constexpr float kDebrisBounceFriction = 0.6f;
	// 破片が床に当たったときの回転の速さの倍率
	constexpr float kDebrisBounceSpinDamping = 0.5f;
	// 足元を狙う点：脚の付け根から足先までのどこか（付け根 0 〜 足先 1）
	constexpr float kFeetAimAlong = 0.75f;
	// 部品の中心：付け根から長さのこの割合だけ先
	constexpr float kPieceCenterAlong = 0.5f;

	/// <summary>左右の符号</summary>
	/// <param name="side">左右</param>
	/// <returns>右なら +1、左なら −1</returns>
	float SideSign(BossRig::Side side) { return side == BossRig::Side::kRight ? 1.0f : -1.0f; }

	/// <summary>腕の添字（0 = 左、1 = 右）の部位</summary>
	/// <param name="index">腕の添字</param>
	/// <returns>部位</returns>
	BossPart ArmPart(int index) { return index == static_cast<int>(BossRig::Side::kRight) ? BossPart::kRightArm : BossPart::kLeftArm; }

}

BossRig::BossRig() : weakPoints_(std::make_unique<BossWeakPoints>()) {}
BossRig::~BossRig() = default;

void BossRig::Initialize(IBossRigHost* host) {
	host_ = host;
	weakPoints_->Initialize(host);
	LoadTuning();
}

bool BossRig::LoadTuning() {
	JsonValue loaded;
	if (!JsonTuning::LoadFile(kTuningPath, loaded)) {
		return false;
	}
	const JsonValue& root = loaded;
	JsonTuning::ReadFloat(root, "shoulderX", shoulderX_);
	JsonTuning::ReadFloat(root, "shoulderY", shoulderY_);
	JsonTuning::ReadFloat(root, "upperArmLength", upperArmLength_);
	JsonTuning::ReadFloat(root, "foreArmLength", foreArmLength_);
	JsonTuning::ReadFloat(root, "fistAlong", fistAlong_);
	JsonTuning::ReadFloat(root, "upperArmThickness", upperArmThickness_);
	JsonTuning::ReadFloat(root, "foreArmThickness", foreArmThickness_);
	JsonTuning::ReadFloat(root, "fistOffset", fistOffset_);
	JsonTuning::ReadFloat(root, "hipX", hipX_);
	JsonTuning::ReadFloat(root, "hipY", hipY_);
	JsonTuning::ReadFloat(root, "legLength", legLength_);
	JsonTuning::ReadFloat(root, "legThickness", legThickness_);
	JsonTuning::ReadFloat(root, "armSplay", armSplay_);
	JsonTuning::ReadFloat(root, "idleRaise", idleRaise_);
	JsonTuning::ReadFloat(root, "idleSwayAmp", idleSwayAmp_);
	JsonTuning::ReadFloat(root, "strideLength", strideLength_);
	JsonTuning::ReadFloat(root, "walkSwingAmp", walkSwingAmp_);
	JsonTuning::ReadFloat(root, "fullWalkSpeed", fullWalkSpeed_);
	JsonTuning::ReadFloat(root, "elbowLagTime", elbowLagTime_);
	JsonTuning::ReadFloat(root, "damageToBody", damageToBody_);
	JsonTuning::ReadFloat(root, "debrisGravity", debrisGravity_);
	JsonTuning::ReadFloat(root, "debrisLife", debrisLife_);
	ReadTuningVector3(root, "elbowPole", elbowPole_);
	ReadTuningVector3(root, "bodyHalfExtents", bodyHalfExtents_);
	ReadTuningVector3(root, "bodyColliderOffset", bodyColliderOffset_);
	struct ColliderKey { const char* key; PieceCollider* c; };
	const ColliderKey colliders[] = { { "upperArmCollider", &upperArmCollider_ }, { "foreArmCollider", &foreArmCollider_ }, { "legCollider", &legCollider_ } };
	for (const ColliderKey& ck : colliders) {
		if (const JsonValue& n = root[ck.key]; n.IsObject()) {
			JsonTuning::ReadFloat(n, "radius", ck.c->radius);
			JsonTuning::ReadFloat(n, "lengthScale", ck.c->lengthScale);
			JsonTuning::ReadFloat(n, "shift", ck.c->shift);
		}
	}
	// モデルの縦の大きさは、書かれていなければ骨の長さに合わせる（分ける前に保存した BossRig.json）
	upperArmAdjust_.length = upperArmLength_;
	foreArmAdjust_.length = foreArmLength_;
	legAdjust_.length = legLength_;
	if (const JsonValue& n = root["upperArmAdjust"]; n.IsObject()) {
		JsonTuning::ReadFloat(n, "length", upperArmAdjust_.length);
		ReadTuningVector3(n, "rotateDeg", upperArmAdjust_.rotateDeg);
		ReadTuningVector3(n, "offset", upperArmAdjust_.offset);
	}
	if (const JsonValue& n = root["foreArmAdjust"]; n.IsObject()) {
		JsonTuning::ReadFloat(n, "length", foreArmAdjust_.length);
		ReadTuningVector3(n, "rotateDeg", foreArmAdjust_.rotateDeg);
		ReadTuningVector3(n, "offset", foreArmAdjust_.offset);
	}
	if (const JsonValue& n = root["legAdjust"]; n.IsObject()) {
		JsonTuning::ReadFloat(n, "length", legAdjust_.length);
		ReadTuningVector3(n, "rotateDeg", legAdjust_.rotateDeg);
		ReadTuningVector3(n, "offset", legAdjust_.offset);
	}
	// 部位ごとの倍率（30 番 §3.1.5）
	if (const JsonValue& parts = root["parts"]; parts.IsObject()) {
		for (int i = 0; i < static_cast<int>(BossPart::kCount); ++i) {
			if (const JsonValue& n = parts[kBossPartNames[i]]; n.IsObject()) {
				JsonTuning::ReadFloat(n, "damageScale", partScales_[i].damageScale);
				JsonTuning::ReadFloat(n, "stunScale", partScales_[i].stunScale);
			}
		}
	}
	weakPoints_->LoadTuning(root["weakPoints"]);
	return true;
}

void BossRig::SaveTuning() const {
	JsonValue root = JsonValue::MakeObject();
	root["_comment"] = JsonValue(std::string("ボスの手足（27_EnemyModels.md §7）。parts は部位ごとのダメージ・スタンの倍率（30 番 §3.1.5）、weakPoints は隙の弱点（30 番 §2.2）。位置は胴の中心から [m]（右腕・右脚の値、左は反転）。Adjust はモデルの向き [度]・位置 [m] の補正で、部品の右・上・前が軸"));
	root["shoulderX"] = JsonValue(static_cast<double>(shoulderX_));
	root["shoulderY"] = JsonValue(static_cast<double>(shoulderY_));
	root["upperArmLength"] = JsonValue(static_cast<double>(upperArmLength_));
	root["foreArmLength"] = JsonValue(static_cast<double>(foreArmLength_));
	root["fistAlong"] = JsonValue(static_cast<double>(fistAlong_));
	root["upperArmThickness"] = JsonValue(static_cast<double>(upperArmThickness_));
	root["foreArmThickness"] = JsonValue(static_cast<double>(foreArmThickness_));
	root["fistOffset"] = JsonValue(static_cast<double>(fistOffset_));
	root["hipX"] = JsonValue(static_cast<double>(hipX_));
	root["hipY"] = JsonValue(static_cast<double>(hipY_));
	root["legLength"] = JsonValue(static_cast<double>(legLength_));
	root["legThickness"] = JsonValue(static_cast<double>(legThickness_));
	root["armSplay"] = JsonValue(static_cast<double>(armSplay_));
	root["idleRaise"] = JsonValue(static_cast<double>(idleRaise_));
	root["idleSwayAmp"] = JsonValue(static_cast<double>(idleSwayAmp_));
	root["strideLength"] = JsonValue(static_cast<double>(strideLength_));
	root["walkSwingAmp"] = JsonValue(static_cast<double>(walkSwingAmp_));
	JsonTuning::WriteFloat(root, "fullWalkSpeed", fullWalkSpeed_);
	root["elbowLagTime"] = JsonValue(static_cast<double>(elbowLagTime_));
	root["damageToBody"] = JsonValue(static_cast<double>(damageToBody_));
	root["debrisGravity"] = JsonValue(static_cast<double>(debrisGravity_));
	root["debrisLife"] = JsonValue(static_cast<double>(debrisLife_));
	root["elbowPole"] = MakeVector3(elbowPole_);
	root["bodyHalfExtents"] = MakeVector3(bodyHalfExtents_);
	root["bodyColliderOffset"] = MakeVector3(bodyColliderOffset_);
	struct ColliderKey { const char* key; const PieceCollider* c; };
	const ColliderKey colliders[] = { { "upperArmCollider", &upperArmCollider_ }, { "foreArmCollider", &foreArmCollider_ }, { "legCollider", &legCollider_ } };
	for (const ColliderKey& ck : colliders) {
		JsonValue n = JsonValue::MakeObject();
		n["radius"] = JsonValue(static_cast<double>(ck.c->radius));
		n["lengthScale"] = JsonValue(static_cast<double>(ck.c->lengthScale));
		n["shift"] = JsonValue(static_cast<double>(ck.c->shift));
		root[ck.key] = std::move(n);
	}
	{
		JsonValue n = JsonValue::MakeObject();
		n["rotateDeg"] = MakeVector3(upperArmAdjust_.rotateDeg);
		n["offset"] = MakeVector3(upperArmAdjust_.offset);
		n["length"] = JsonValue(static_cast<double>(upperArmAdjust_.length));
		root["upperArmAdjust"] = std::move(n);
	}
	{
		JsonValue n = JsonValue::MakeObject();
		n["rotateDeg"] = MakeVector3(foreArmAdjust_.rotateDeg);
		n["offset"] = MakeVector3(foreArmAdjust_.offset);
		n["length"] = JsonValue(static_cast<double>(foreArmAdjust_.length));
		root["foreArmAdjust"] = std::move(n);
	}
	{
		JsonValue n = JsonValue::MakeObject();
		n["rotateDeg"] = MakeVector3(legAdjust_.rotateDeg);
		n["offset"] = MakeVector3(legAdjust_.offset);
		n["length"] = JsonValue(static_cast<double>(legAdjust_.length));
		root["legAdjust"] = std::move(n);
	}
	{
		JsonValue parts = JsonValue::MakeObject();
		for (int i = 0; i < static_cast<int>(BossPart::kCount); ++i) {
			JsonValue n = JsonValue::MakeObject();
			JsonTuning::WriteFloat(n, "damageScale", partScales_[i].damageScale);
			JsonTuning::WriteFloat(n, "stunScale", partScales_[i].stunScale);
			parts[kBossPartNames[i]] = std::move(n);
		}
		root["parts"] = std::move(parts);
	}
	weakPoints_->SaveTuning(root["weakPoints"]);
	JsonTuning::SaveFile(kTuningPath, root);
}

void BossRig::Spawn(IImGuiEditable* body) {
	Clear();
	body_ = body;
	if (!host_ || !body_) {
		return;
	}
	const Vector3* bp = body_->GetEditableTranslate();
	if (!bp) {
		return;
	}
	bodyPos_ = *bp;
	prevBodyPos_ = *bp;
	hasPrevBody_ = true;
	groundY_ = bp->y - bodyHeight_;
	if (const Vector3* r = body_->GetEditableRotate()) {
		bodyYaw_ = r->y;
	}
	walkPhase_ = 0.0f;
	walkAmount_ = 0.0f;

	for (int i = 0; i < kSideCount; ++i) {
		Arm& a = arms_[i];
		a = Arm{};
		a.upper = host_->SpawnRigPiece(kUpperArmPrefab[i], *bp);
		a.fore = host_->SpawnRigPiece(kForeArmPrefab[i], *bp);
		if (a.upper) {
			a.lastHp = Gameplay::Of(a.upper).GetHP().currentHP;
		}
		if (a.fore) {
			a.foreLastHp = Gameplay::Of(a.fore).GetHP().currentHP;
		}
		Leg& l = legs_[i];
		l = Leg{};
		l.leg = host_->SpawnRigPiece(kLegPrefab[i], *bp);
		if (l.leg) {
			l.lastHp = Gameplay::Of(l.leg).GetHP().currentHP;
		}
		// 部位のダメージは本体へ流れるので、多段ヒットの重複判定は本体単位で数える
		for (IImGuiEditable* piece : { a.upper, a.fore, l.leg }) {
			if (piece) {
				Gameplay::Of(piece).SetDamageOwner(body_);
			}
		}
		const bool right = i == static_cast<int>(Side::kRight);
		AttachTouchListener(a.upper, right ? kTouchUpperRight : kTouchUpperLeft);
		AttachTouchListener(a.fore, right ? kTouchForeRight : kTouchForeLeft);
		AttachTouchListener(l.leg, right ? kTouchLegRight : kTouchLegLeft);
	}
	AttachTouchListener(body_, kTouchBody);
	bodyLastHp_ = Gameplay::Of(body_).GetHP().currentHP;
	Update(0.0f);
}

void BossRig::Clear() {
	ClearGlow();
	if (host_) {
		for (Arm& a : arms_) {
			for (IImGuiEditable* piece : { a.upper, a.fore }) {
				if (piece) {
					host_->DestroyRigPiece(piece);
				}
			}
		}
		for (Leg& l : legs_) {
			if (l.leg) {
				host_->DestroyRigPiece(l.leg);
			}
		}
		for (Debris& d : debris_) {
			if (d.entity) {
				host_->DestroyRigPiece(d.entity);
			}
		}
	}
	for (Arm& a : arms_) {
		a = Arm{};
	}
	for (Leg& l : legs_) {
		l = Leg{};
	}
	debris_.clear();
	brokenQueue_.clear();
	weakPoints_->Clear();
	partHits_.clear();
	std::fill(std::begin(touch_), std::end(touch_), static_cast<uint8_t>(0));
	body_ = nullptr;
	hasPrevBody_ = false;
	flinchTimer_ = 0.0f;
	flinchAmount_ = 0.0f;
	appliedLean_ = 0.0f;
}

void BossRig::PlayFlinch(float lean, float armRaise, float seconds) {
	flinchLean_ = lean;
	flinchArmRaise_ = armRaise;
	flinchSeconds_ = seconds;
	flinchTimer_ = seconds;
}

void BossRig::RemoveFlinchLean() {
	if (appliedLean_ == 0.0f || !body_) {
		return;
	}
	// 振り向く間は本体の向きが毎フレーム書き直される。その時は足した分も消えているので引かない
	if (const Vector3* r = body_->GetEditableRotate(); r && r->x == appliedPitch_) {
		body_->SetRotate({ r->x - appliedLean_, r->y, r->z });
	}
	appliedLean_ = 0.0f;
}

void BossRig::UpdateFlinch(float dt) {
	RemoveFlinchLean();
	flinchAmount_ = 0.0f;
	if (flinchTimer_ <= 0.0f || flinchSeconds_ <= 0.0f) {
		return;
	}
	// すぐに傾き切り、ゆっくり戻る（ヒットストップの間は傾いたまま止まる）
	flinchAmount_ = Easing::SmoothStep01(flinchTimer_ / flinchSeconds_);
	flinchTimer_ = (std::max)(0.0f, flinchTimer_ - dt);
	if (const Vector3* r = body_->GetEditableRotate()) {
		// pitch は下向きが正なので、後ろへ反らす向きは負
		const Vector3 base = *r;
		appliedLean_ = -flinchLean_ * flinchAmount_;
		body_->SetRotate({ base.x + appliedLean_, base.y, base.z });
		appliedPitch_ = base.x + appliedLean_;
	}
}

Vector3 BossRig::ToWorldDir(const Vector3& local) const {
	// 胴の基底：前 = (sin yaw, 0, cos yaw)、右 = (cos yaw, 0, −sin yaw)
	const float s = std::sin(bodyYaw_), c = std::cos(bodyYaw_);
	return { local.x * c + local.z * s, local.y, -local.x * s + local.z * c };
}

Vector3 BossRig::ToWorldPoint(const Vector3& local) const {
	return Add(bodyPos_, ToWorldDir(local));
}

Vector3 BossRig::ShoulderLocal(Side side) const {
	return { SideSign(side) * shoulderX_, shoulderY_, 0.0f };
}

Vector3 BossRig::ArmDirLocal(Side side, float raise, float swing) const {
	const float s = SideSign(side);
	// 垂らした腕を前へ上げ（raise）、外へ少し開く。そこから体の内側へ薙ぐ向き（swing）に Y まわりで回す
	Vector3 d = SafeNormalize({ s * armSplay_, -std::cos(raise), std::sin(raise) }, kNormalizeFallbackDir);
	const float a = -s * swing;
	const float ca = std::cos(a), sa = std::sin(a);
	return SafeNormalize({ d.x * ca + d.z * sa, d.y, -d.x * sa + d.z * ca }, kNormalizeFallbackDir);
}

BossRig::PiecePose BossRig::MakePiecePose(const Vector3& joint, const Vector3& dir, const Vector3& frontHint, float length, float thickness) const {
	PiecePose p;
	p.joint = joint;
	p.length = length;
	p.modelLength = length;
	p.thickness = thickness;
	// モデルは付け根から −Y へ伸びるので、上 = 伸びる向きの逆
	p.up = Scale(SafeNormalize(dir, kNormalizeFallbackDir), -1.0f);
	p.forward = PerpendicularTo(frontHint, p.up, PerpendicularTo(ToWorldDir({ 0.0f, 0.0f, 1.0f }), p.up, ToWorldDir({ 0.0f, 1.0f, 0.0f })));
	// 左手系：右 = 上 × 前
	p.right = Cross(p.up, p.forward);
	return p;
}

void BossRig::ApplyAdjust(PiecePose& pose, const PieceAdjust& adjust, const PieceCollider& collider, Side side) const {
	pose.colliderRadius = collider.radius;
	pose.colliderLengthScale = collider.lengthScale;
	pose.colliderShift = collider.shift;
	pose.modelLength = adjust.length;
	// 左のモデルは右を X で反転した物なので、補正も X で反転する
	const float s = SideSign(side);
	const Vector3 r = DegToRad(adjust.rotateDeg);
	pose.modelRotate = { r.x, s * r.y, s * r.z };
	pose.modelOffset = { s * adjust.offset.x, adjust.offset.y, adjust.offset.z };
}

void BossRig::ApplyPiecePose(IImGuiEditable* e, const PiecePose& pose, bool withCollider) {
	if (!e) {
		return;
	}
	// 位置（ロックオン・エフェクト・Shatterline が見る）は部品の中心
	const Vector3 center = Subtract(pose.joint, Scale(pose.up, pose.length * 0.5f));
	if (Vector3* t = e->GetEditableTranslate()) {
		*t = center;
	}
	if (auto* obj = dynamic_cast<Object3DInstance*>(e)) {
		// 行ベクトル規約：0〜2 行目が右・上・前、3 行目が位置（付け根）
		Matrix4x4 m = MakeIdentity4x4();
		const Vector3 axes[kAxisCount] = { pose.right, pose.up, pose.forward };
		for (int i = 0; i < kAxisCount; ++i) {
			m.m[i][0] = axes[i].x;
			m.m[i][1] = axes[i].y;
			m.m[i][2] = axes[i].z;
			m.m[i][3] = 0.0f;
		}
		m.m[3][0] = pose.joint.x;
		m.m[3][1] = pose.joint.y;
		m.m[3][2] = pose.joint.z;
		m.m[3][3] = 1.0f;
		// 部品の座標系の中で、拡大 → 向きの補正 → 位置の補正 の順に掛ける（補正が 0 なら拡大だけ）
		Matrix4x4 local = MakeRotateMatrix(pose.modelRotate);
		const float scale[kAxisCount] = { pose.thickness, pose.modelLength, pose.thickness };
		for (int i = 0; i < kAxisCount; ++i) {
			for (int j = 0; j < kAxisCount; ++j) {
				local.m[i][j] *= scale[i];
			}
		}
		local.m[3][0] = pose.modelOffset.x;
		local.m[3][1] = pose.modelOffset.y;
		local.m[3][2] = pose.modelOffset.z;
		obj->SetWorldMatrixOverride(Multiply(local, m));
	}
	if (!withCollider) {
		return;
	}
	// カプセル（軸 = axes[1]）を部品の長さに合わせる。円柱の部分は全長から両端の半球を引いた分
	GameplayComponents& g = Gameplay::Of(e);
	Collider& c = g.GetCollider();
	c.capsuleRadius = pose.colliderRadius;
	c.capsuleHeight = (std::max)(pose.length * pose.colliderLengthScale - c.capsuleRadius * 2.0f, 0.0f);
	const Vector3 axes[kAxisCount] = { pose.right, pose.up, pose.forward };
	// 先の方 = 伸びる向き = 上の逆
	g.SetColliderPose(Subtract(center, Scale(pose.up, pose.colliderShift)), axes);
}

void BossRig::SetArmTarget(Side side, float raise, float swing, float smoothTime, float reach) {
	Arm& a = arms_[static_cast<int>(side)];
	a.targetRaise = raise;
	a.targetSwing = swing;
	a.targetReach = reach;
	a.smoothTime = smoothTime;
	a.targetSet = true;
}

void BossRig::AimArmAt(Side side, const Vector3& target, float smoothTime) {
	const Vector3 toTarget = SafeNormalize(Subtract(target, ToWorldPoint(ShoulderLocal(side))), ToWorldDir({ 0.0f, 0.0f, 1.0f }));
	// ワールドの向きを胴の座標系へ戻す（ToWorldDir の逆）
	const float s = std::sin(bodyYaw_), c = std::cos(bodyYaw_);
	const Vector3 local{ toTarget.x * c - toTarget.z * s, toTarget.y, toTarget.x * s + toTarget.z * c };
	// ArmDirLocal を逆に解く：高さから構え（raise）、水平の向きの差から振り（swing）を求める
	const float sign = SideSign(side);
	const float splayLength = std::sqrt(1.0f + armSplay_ * armSplay_);
	const float raise = std::acos(std::clamp(-local.y * splayLength, -1.0f, 1.0f));
	const float splayYaw = std::atan2(sign * armSplay_, std::sin(raise));
	const float swing = -sign * WrapAngle(std::atan2(local.x, local.z) - splayYaw);
	SetArmTarget(side, raise, swing, smoothTime);
}

bool BossRig::IsArmAlive(Side side) const {
	const Arm& a = arms_[static_cast<int>(side)];
	return a.upper != nullptr && !a.broken;
}

Vector3 BossRig::GetFistPos(Side side) const {
	const Arm& a = arms_[static_cast<int>(side)];
	if (!a.upper || a.broken || !a.poseInit) {
		return bodyPos_;
	}
	return a.fistPos;
}

Vector3 BossRig::GetFootPos(Side side) const {
	const Leg& l = legs_[static_cast<int>(side)];
	if (!l.leg) {
		return bodyPos_;
	}
	return Subtract(l.pose.joint, Scale(l.pose.up, l.pose.length));
}

void BossRig::SetPartGlow(BossPart part, const Vector3& emissive) {
	auto glow = [&](IImGuiEditable* piece) {
		auto* obj = dynamic_cast<Object3DInstance*>(piece);
		ModelInstance* model = obj ? obj->GetModelInstance() : nullptr;
		if (!model) {
			return;
		}
		model->SetEmissiveByMaterialName("", emissive);
		glowingModels_.push_back(model);
	};
	for (int i = 0; i < kSideCount; ++i) {
		if (part == ArmPart(i)) {
			glow(arms_[i].upper);
			glow(arms_[i].fore);
		}
		if (part == BossPart::kFeet) {
			glow(legs_[i].leg);
		}
	}
	if (part == BossPart::kCore) {
		glow(body_);
	}
}

void BossRig::ClearGlow() {
	for (ModelInstance* model : glowingModels_) {
		model->ClearEmissive();
	}
	glowingModels_.clear();
}

void BossRig::SetExposed(const BossExposedDef& exposed) {
	weakPoints_->SetExposed(exposed);
}

void BossRig::SetPlayerPosition(const Vector3* pos) {
	weakPoints_->SetPlayerPosition(pos);
}

float BossRig::GetWeakPointGaugeGain(BossHitKind kind) const {
	return weakPoints_->GetGaugeGain(kind);
}

const BossPartScale& BossRig::GetPartScale(BossPart part) const {
	const int index = std::clamp(static_cast<int>(part), 0, static_cast<int>(BossPart::kCount) - 1);
	return partScales_[index];
}

bool BossRig::IsPartAvailable(BossPart part) const {
	switch (part) {
	case BossPart::kCore:
		return body_ != nullptr;
	case BossPart::kRightArm:
		return IsArmAlive(Side::kRight);
	case BossPart::kLeftArm:
		return IsArmAlive(Side::kLeft);
	case BossPart::kFeet:
		return legs_[0].leg != nullptr || legs_[1].leg != nullptr;
	default:
		return false;
	}
}

Vector3 BossRig::GetPartAimPoint(BossPart part) const {
	const Vector3 core = ToWorldPoint(bodyColliderOffset_);
	if (part == BossPart::kRightArm || part == BossPart::kLeftArm) {
		const Arm& a = arms_[static_cast<int>(part == BossPart::kRightArm ? Side::kRight : Side::kLeft)];
		if (!a.upper || a.broken || !a.poseInit) {
			return core;
		}
		return Subtract(a.forePose.joint, Scale(a.forePose.up, a.forePose.length * kPieceCenterAlong));
	}
	if (part == BossPart::kFeet) {
		Vector3 sum{ 0.0f, 0.0f, 0.0f };
		int count = 0;
		for (const Leg& l : legs_) {
			if (l.leg) {
				sum = Add(sum, Subtract(l.pose.joint, Scale(l.pose.up, l.pose.length * kFeetAimAlong)));
				++count;
			}
		}
		return count > 0 ? Scale(sum, 1.0f / static_cast<float>(count)) : core;
	}
	return core;
}

uint8_t BossRig::GetTouchBit(IImGuiEditable* other) {
	if (!other) {
		return 0;
	}
	const EntityTag tag = Gameplay::Of(other).GetTag();
	if (tag == EntityTag::kPlayerBullet) {
		return BossHitTouch::kShot;
	}
	if (tag == EntityTag::kPlayerMelee) {
		return BossHitTouch::kMelee;
	}
	return 0;
}

void BossRig::AttachTouchListener(IImGuiEditable* piece, int slot) {
	if (!piece || slot < 0 || slot >= kTouchSlotCount) {
		return;
	}
	Gameplay::Of(piece).GetCollider().onCollision = [this, slot](IImGuiEditable* other) {
		touch_[slot] = static_cast<uint8_t>(touch_[slot] | GetTouchBit(other));
	};
}

void BossRig::RecordPartHit(BossPart part, int raw, int toBody, uint8_t touch, const Vector3& pos) {
	if (raw <= 0) {
		return;
	}
	BossPartHit hit;
	hit.part = part;
	hit.kind = BossHitKindFromTouch(touch);
	hit.rawDamage = raw;
	hit.damage = toBody;
	hit.touch = touch;
	hit.pos = pos;
	partHits_.push_back(hit);
}

void BossRig::ApplyCoreDirectDamage() {
	if (!body_) {
		return;
	}
	HP& hp = Gameplay::Of(body_).GetHP();
	const int raw = bodyLastHp_ - hp.currentHP;
	if (raw <= 0) {
		return;
	}
	// 胴の倍率との差分だけ足す（倍率が 1 より小さい時は戻す）
	const int scaled = ScaleBossDamage(raw, GetPartScale(BossPart::kCore).damageScale);
	if (scaled > raw) {
		hp.TakeDamage(scaled - raw);
	} else if (scaled < raw && hp.currentHP > 0) {
		hp.currentHP = (std::min)(hp.maxHP, hp.currentHP + (raw - scaled));
	}
	RecordPartHit(BossPart::kCore, raw, scaled, touch_[kTouchBody], ToWorldPoint(bodyColliderOffset_));
}

bool BossRig::PopBrokenArm(Side& outSide, Vector3& outPos) {
	if (brokenQueue_.empty()) {
		return false;
	}
	outSide = brokenQueue_.front().side;
	outPos = brokenQueue_.front().pos;
	brokenQueue_.erase(brokenQueue_.begin());
	return true;
}

bool BossRig::PredictShatterlineBreak(IImGuiEditable* entity, int damage, const std::vector<IImGuiEditable*>& hits) const {
	if (!entity || !body_) {
		return false;
	}
	auto inHits = [&](const IImGuiEditable* e) {
		return e && std::find(hits.begin(), hits.end(), e) != hits.end();
	};
	// HP::TakeDamage と同じ決まりで、実際に減る量（無効・無敵なら 0、残りより多くは減らない）
	auto dealtTo = [&](IImGuiEditable* e, int amount) -> int {
		const HP& hp = Gameplay::Of(e).GetHP();
		if (!hp.enabled || hp.invincible || amount <= 0) {
			return 0;
		}
		return (std::min)(amount, hp.currentHP);
	};
	// 腕の体力（上腕）が実際に減る量：上腕へ直接の分＋前腕から回る分
	auto armDealt = [&](const Arm& a) -> int {
		if (!a.upper || a.broken) {
			return 0;
		}
		int incoming = inHits(a.upper) ? damage : 0;
		if (a.fore && inHits(a.fore)) {
			incoming += dealtTo(a.fore, damage);
		}
		return dealtTo(a.upper, incoming);
	};
	auto armBreaks = [&](const Arm& a) {
		const int dealt = armDealt(a);
		return dealt > 0 && Gameplay::Of(a.upper).GetHP().currentHP - dealt <= 0;
	};

	// 胴：自分が受ける分＋線上の部位から回る分（ForwardDamage・ApplyCoreDirectDamage と同じ倍率・丸め）
	if (entity == body_) {
		int total = inHits(body_) ? ScaleBossDamage(dealtTo(body_, damage), GetPartScale(BossPart::kCore).damageScale) : 0;
		auto forward = [&](int dealt, BossPart part) {
			total += ScaleBossDamage(dealt, damageToBody_ * GetPartScale(part).damageScale);
		};
		for (int i = 0; i < kSideCount; ++i) {
			forward(armDealt(arms_[i]), ArmPart(i));
			if (legs_[i].leg && inHits(legs_[i].leg)) {
				forward(dealtTo(legs_[i].leg, damage), BossPart::kFeet);
			}
		}
		const HP& bodyHp = Gameplay::Of(body_).GetHP();
		return total > 0 && bodyHp.currentHP - total <= 0;
	}
	for (int i = 0; i < kSideCount; ++i) {
		// 上腕・前腕は、腕の体力が尽きるときに一緒に壊れる
		if (entity == arms_[i].upper || entity == arms_[i].fore) {
			return armBreaks(arms_[i]);
		}
		// 脚は壊れない（受けた分は胴へ回る）
		if (entity == legs_[i].leg) {
			return false;
		}
	}
	return false;
}

int BossRig::ForwardDamage(IImGuiEditable* part, int& lastHp, bool keepAlive, float partScale, int& outRaw, int& outToBody) {
	HP& hp = Gameplay::Of(part).GetHP();
	const int dealt = lastHp - hp.currentHP;
	outRaw = (std::max)(dealt, 0);
	outToBody = 0;
	if (dealt > 0 && body_) {
		const int toBody = ScaleBossDamage(dealt, damageToBody_ * partScale);
		if (toBody > 0) {
			Gameplay::Of(body_).GetHP().TakeDamage(toBody);
			outToBody = toBody;
		}
	}
	if (keepAlive) {
		hp.currentHP = hp.maxHP;
	}
	lastHp = hp.currentHP;
	return hp.currentHP;
}

void BossRig::ForwardForeArmDamage(Arm& a) {
	if (!a.fore) {
		return;
	}
	HP& hp = Gameplay::Of(a.fore).GetHP();
	const int dealt = a.foreLastHp - hp.currentHP;
	// 上腕の体力へ入れる。上腕から本体へは ForwardDamage が回すので、ここでは本体に入れない（二重にしない）
	if (dealt > 0 && a.upper) {
		Gameplay::Of(a.upper).GetHP().TakeDamage(dealt);
	}
	hp.currentHP = hp.maxHP;
	a.foreLastHp = hp.currentHP;
}

void BossRig::SolveArm(Side side, float dt) {
	Arm& a = arms_[static_cast<int>(side)];
	const float s = SideSign(side);
	const Vector3 sh = ToWorldPoint(ShoulderLocal(side));
	const Vector3 dl = ArmDirLocal(side, a.raise, a.swing);
	const Vector3 target = Add(sh, ToWorldDir(Scale(dl, fistOffset_ * a.reach)));

	// 2 関節 IK：肩→目標の線と、肘を出す向き（pole）の作る面で、上腕と前腕（拳まで）の長さを満たす肘を求める
	const float l1 = upperArmLength_;
	const float l2 = foreArmLength_ * fistAlong_;
	const Vector3 toTarget = Subtract(target, sh);
	const Vector3 reachDir = SafeNormalize(toTarget, ToWorldDir(dl));
	const float minReach = std::abs(l1 - l2) + kIkReachMargin;
	const float maxReach = (std::max)(l1 + l2 - kIkReachMargin, minReach);
	const float d = std::clamp(Length(toTarget), minReach, maxReach);
	const float along = (l1 * l1 - l2 * l2 + d * d) / (2.0f * d);
	const float out = std::sqrt((std::max)(l1 * l1 - along * along, 0.0f));
	const Vector3 pole = ToWorldDir({ s * elbowPole_.x, elbowPole_.y, elbowPole_.z });
	const Vector3 bend = PerpendicularTo(pole, reachDir, PerpendicularTo(ToWorldDir({ 0.0f, -1.0f, 0.0f }), reachDir, ToWorldDir({ 0.0f, 0.0f, -1.0f })));
	const Vector3 elbowIk = Add(sh, Add(Scale(reachDir, along), Scale(bend, out)));

	// 肘は少し遅れて付いてくる（長さは上腕に保つ）。最初は遅らせずに置く
	// 時間が止まっている間（ポーズ中の調整）は遅らせずに IK の位置へ置く
	if (a.poseInit && dt > 0.0f) {
		a.elbow = Add(a.elbow, Scale(Subtract(elbowIk, a.elbow), ExpBlend(dt, elbowLagTime_)));
		a.elbow = Add(sh, Scale(SafeNormalize(Subtract(a.elbow, sh), reachDir), l1));
	} else {
		a.elbow = elbowIk;
		a.poseInit = true;
	}
	const Vector3 upperDir = SafeNormalize(Subtract(a.elbow, sh), reachDir);
	const Vector3 foreDir = SafeNormalize(Subtract(target, a.elbow), upperDir);
	a.fistPos = Add(a.elbow, Scale(foreDir, l2));

	// 部品の前は、肘が出る向きの逆（腕の内側）にそろえる
	const Vector3 front = Scale(bend, -1.0f);
	a.upperPose = MakePiecePose(sh, upperDir, front, upperArmLength_, upperArmThickness_);
	a.forePose = MakePiecePose(a.elbow, foreDir, front, foreArmLength_, foreArmThickness_);
	ApplyAdjust(a.upperPose, upperArmAdjust_, upperArmCollider_, side);
	ApplyAdjust(a.forePose, foreArmAdjust_, foreArmCollider_, side);
}

void BossRig::Update(float dt) {
	time_ += dt;
	UpdateDebris(dt);
	if (!body_) {
		return;
	}
	const Vector3* bp = body_->GetEditableTranslate();
	if (!bp) {
		return;
	}

	// ----- 胴の位置・向き・歩き -----
	bodyPos_ = *bp;
	if (const Vector3* r = body_->GetEditableRotate()) {
		// 時間が止まっている間（ポーズ中の調整）は本体の向きへそのまま合わせる
		const float k = dt > 0.0f ? ExpBlend(dt, kBodyYawSmoothTime) : 1.0f;
		bodyYaw_ += WrapAngle(r->y - bodyYaw_) * k;
	}
	UpdateFlinch(dt);
	ApplyBodyCollider();
	if (hasPrevBody_ && dt > kMinWalkDeltaTime) {
		const float dx = bodyPos_.x - prevBodyPos_.x;
		const float dz = bodyPos_.z - prevBodyPos_.z;
		const float dist = std::sqrt(dx * dx + dz * dz);
		const bool grounded = bodyPos_.y <= groundY_ + bodyHeight_ + kGroundedTolerance;
		const float target = grounded ? std::clamp(dist / dt / (std::max)(fullWalkSpeed_, kMinWalkSpeed), 0.0f, 1.0f) : 0.0f;
		walkAmount_ += (target - walkAmount_) * ExpBlend(dt, kWalkAmountSmoothTime);
		walkPhase_ += dist / (std::max)(strideLength_, kMinStrideLength) * kTwoPi;
	}
	prevBodyPos_ = bodyPos_;
	hasPrevBody_ = true;

	// ----- 部位のダメージ（胴の直接の分、前腕→上腕→本体）・腕が壊れたか -----
	partHits_.clear();
	ApplyCoreDirectDamage();
	for (int i = 0; i < kSideCount; ++i) {
		Arm& a = arms_[i];
		const bool right = i == static_cast<int>(Side::kRight);
		int raw = 0;
		int toBody = 0;
		if (a.upper && !a.broken) {
			ForwardForeArmDamage(a);
			const BossPart part = ArmPart(i);
			const int hp = ForwardDamage(a.upper, a.lastHp, false, GetPartScale(part).damageScale, raw, toBody);
			const uint8_t touch = static_cast<uint8_t>(touch_[right ? kTouchUpperRight : kTouchUpperLeft] | touch_[right ? kTouchForeRight : kTouchForeLeft]);
			RecordPartHit(part, raw, toBody, touch, a.poseInit ? a.fistPos : bodyPos_);
			if (hp <= 0) {
				BreakArm(static_cast<Side>(i));
			}
		}
		if (legs_[i].leg) {
			ForwardDamage(legs_[i].leg, legs_[i].lastHp, true, GetPartScale(BossPart::kFeet).damageScale, raw, toBody);
			const Vector3* lp = legs_[i].leg->GetEditableTranslate();
			RecordPartHit(BossPart::kFeet, raw, toBody, touch_[right ? kTouchLegRight : kTouchLegLeft], lp ? *lp : bodyPos_);
		}
	}

	// ----- 腕 -----
	for (int i = 0; i < kSideCount; ++i) {
		Arm& a = arms_[i];
		if (!a.upper) {
			continue;
		}
		if (!a.targetSet) {
			a.targetRaise = idleRaise_ + idleSwayAmp_ * std::sin(time_ * kIdleSwaySpeed + static_cast<float>(i) * kIdleSwaySidePhase);
			a.targetSwing = 0.0f;
			a.targetReach = 1.0f;
			a.smoothTime = kIdleArmSmoothTime;
		}
		const float k = ExpBlend(dt, a.smoothTime);
		a.raise += (a.targetRaise - a.raise) * k;
		a.swing += (a.targetSwing - a.swing) * k;
		a.reach += (a.targetReach - a.reach) * k;
		a.targetSet = false;

		// のけぞりは構えに一時だけ足す（構えの値そのものは変えない）
		const float baseRaise = a.raise;
		a.raise += flinchArmRaise_ * flinchAmount_;
		SolveArm(static_cast<Side>(i), dt);
		a.raise = baseRaise;
		ApplyPiecePose(a.upper, a.upperPose, true);
		ApplyPiecePose(a.fore, a.forePose, true);
	}

	// ----- 脚（足踏み）-----
	const Vector3 bodyForward = ToWorldDir({ 0.0f, 0.0f, 1.0f });
	for (int i = 0; i < kSideCount; ++i) {
		Leg& l = legs_[i];
		if (!l.leg) {
			continue;
		}
		const float s = SideSign(static_cast<Side>(i));
		const float w = s * walkSwingAmp_ * walkAmount_ * std::sin(walkPhase_);
		const Vector3 dl{ 0.0f, -std::cos(w), std::sin(w) };
		l.pose = MakePiecePose(ToWorldPoint({ s * hipX_, hipY_, 0.0f }), ToWorldDir(dl), bodyForward, legLength_, legThickness_);
		ApplyAdjust(l.pose, legAdjust_, legCollider_, static_cast<Side>(i));
		ApplyPiecePose(l.leg, l.pose, true);
	}

	// ----- 隙の弱点：球を置き直し、弱点への当たりを読み替えて倍率の差分を本体へ入れる -----
	weakPoints_->Update(dt, *this, body_, partHits_);
	bodyLastHp_ = Gameplay::Of(body_).GetHP().currentHP;
	std::fill(std::begin(touch_), std::end(touch_), static_cast<uint8_t>(0));

#ifdef _DEBUG
	if (showBones_) {
		DrawBones();
	}
#endif
}

void BossRig::ApplyBodyCollider() {
	if (!body_) {
		return;
	}
	Collider& c = Gameplay::Of(body_).GetCollider();
	c.halfExtents = bodyHalfExtents_;
	c.offset = bodyColliderOffset_;
}

void BossRig::DrawBones() const {
#ifdef _DEBUG
	// 骨の線（付け根 → 関節 → 拳 / 足元）と、部品ごとの右・上・前の軸
	constexpr Vector4 kBoneColor{ 1.0f, 0.9f, 0.2f, 1.0f };
	constexpr Vector4 kRightColor{ 1.0f, 0.25f, 0.25f, 1.0f };
	constexpr Vector4 kUpColor{ 0.25f, 1.0f, 0.25f, 1.0f };
	constexpr Vector4 kForwardColor{ 0.3f, 0.5f, 1.0f, 1.0f };
	constexpr float kJointCrossSize = 0.35f;
	constexpr float kAxisLength = 1.2f;
	auto drawAxes = [&](const PiecePose& p) {
		DebugDraw::Ray(p.joint, p.right, kAxisLength, kRightColor);
		DebugDraw::Ray(p.joint, p.up, kAxisLength, kUpColor);
		DebugDraw::Ray(p.joint, p.forward, kAxisLength, kForwardColor);
		DebugDraw::Cross(p.joint, kJointCrossSize, kBoneColor);
	};
	for (const Arm& a : arms_) {
		if (!a.upper || !a.poseInit) {
			continue;
		}
		DebugDraw::Line(a.upperPose.joint, a.elbow, kBoneColor);
		DebugDraw::Line(a.elbow, a.fistPos, kBoneColor);
		DebugDraw::Cross(a.fistPos, kJointCrossSize, kBoneColor);
		drawAxes(a.upperPose);
		drawAxes(a.forePose);
	}
	for (const Leg& l : legs_) {
		if (!l.leg) {
			continue;
		}
		const Vector3 foot = Subtract(l.pose.joint, Scale(l.pose.up, l.pose.length));
		DebugDraw::Line(l.pose.joint, foot, kBoneColor);
		DebugDraw::Cross(foot, kJointCrossSize, kBoneColor);
		drawAxes(l.pose);
	}
#endif
}

void BossRig::BreakArm(Side side) {
	const int i = static_cast<int>(side);
	Arm& a = arms_[i];
	if (!a.upper || a.broken) {
		return;
	}
	const Vector3 fist = GetFistPos(side); // broken を立てる前に取る（立てると胴の中心が返る）
	a.broken = true;
	// 破片も同じモデルを使うので、光ったまま落ちないように消す
	ClearGlow();
	const Vector3 elbow = a.poseInit ? a.elbow : fist;

	if (auto* em = EffectManager::GetInstance()) {
		em->Play(kBreakEffect, elbow);
	}
	SoundManager::GetInstance()->Play2DSound("se_explode");

	// 外へ弾かれて落ちる破片（見た目だけ）に置き換える
	const Vector3 outDir = ToWorldDir({ SideSign(side), 0.0f, kBreakKickForward });
	const Vector3 kick{ outDir.x * kBreakKickHorizontalSpeed, kBreakKickUpSpeed, outDir.z * kBreakKickHorizontalSpeed };
	if (a.poseInit) {
		SpawnDebris(kUpperArmPrefab[i], a.upperPose, kick);
		SpawnDebris(kForeArmPrefab[i], a.forePose,
			{ kick.x * kForeKickHorizontalScale, kick.y * kForeKickUpScale, kick.z * kForeKickHorizontalScale });
	}

	if (host_) {
		for (IImGuiEditable* piece : { a.upper, a.fore }) {
			if (piece) {
				host_->DestroyRigPiece(piece);
			}
		}
	}
	a.upper = nullptr;
	a.fore = nullptr;
	brokenQueue_.push_back({ side, fist });
}

void BossRig::BreakAll() {
	ClearGlow();
	for (int i = 0; i < kSideCount; ++i) {
		if (arms_[i].upper && !arms_[i].broken) {
			BreakArm(static_cast<Side>(i));
		}
		Leg& l = legs_[i];
		if (l.leg) {
			SpawnDebris(kLegPrefab[i], l.pose, { 0.0f, kLegDebrisUpSpeed, 0.0f });
			if (host_) {
				host_->DestroyRigPiece(l.leg);
			}
			l.leg = nullptr;
		}
	}
	// 撃破のときは素材のドロップ・ひるみは要らない（撃破の報酬は別）
	brokenQueue_.clear();
	weakPoints_->Clear();
	body_ = nullptr;
}

void BossRig::SpawnDebris(const std::string& prefab, const PiecePose& pose, const Vector3& kick) {
	if (!host_) {
		return;
	}
	const Vector3 center = Subtract(pose.joint, Scale(pose.up, pose.length * 0.5f));
	IImGuiEditable* e = host_->SpawnRigPiece(prefab, center);
	if (!e) {
		return;
	}
	// 部位と同じプレハブを見た目だけにする（弾・近接に当たらない、体力で消えない）
	GameplayComponents& g = Gameplay::Of(e);
	g.SetTag(EntityTag::kNone);
	g.GetCollider().enabled = false;
	g.ClearColliderPose();
	g.GetHP().enabled = false;

	Debris d;
	d.entity = e;
	d.center = center;
	d.velocity = kick;
	d.spin = kDebrisSpinSpeed;
	// 外へ弾かれる向きを軸の目安に、少し斜めに回す
	d.spinAxis = SafeNormalize(Cross({ 0.0f, 1.0f, 0.0f }, { kick.x, kDebrisSpinAxisUp, kick.z }), pose.right);
	d.pose = pose;
	d.life = debrisLife_;
	ApplyPiecePose(e, pose, false);
	debris_.push_back(d);
}

void BossRig::UpdateDebris(float dt) {
	if (dt <= 0.0f) {
		return;
	}
	for (Debris& d : debris_) {
		if (!d.entity) {
			continue;
		}
		d.life -= dt;
		d.velocity.y -= debrisGravity_ * dt;
		d.center = Add(d.center, Scale(d.velocity, dt));
		// 足場の上で止まる（転がるように少しだけ滑る）
		const float floorY = groundY_ + kDebrisFloorOffset;
		if (d.center.y < floorY) {
			d.center.y = floorY;
			if (d.velocity.y < 0.0f) {
				d.velocity.y = -d.velocity.y * kDebrisBounceRestitution;
			}
			d.velocity.x *= kDebrisBounceFriction;
			d.velocity.z *= kDebrisBounceFriction;
			d.spin *= kDebrisBounceSpinDamping;
		}
		// 中心まわりに回す
		const float angle = d.spin * dt;
		d.pose.right = RotateAroundUnitAxis(d.pose.right, d.spinAxis, angle);
		d.pose.up = RotateAroundUnitAxis(d.pose.up, d.spinAxis, angle);
		d.pose.forward = RotateAroundUnitAxis(d.pose.forward, d.spinAxis, angle);
		d.pose.joint = Add(d.center, Scale(d.pose.up, d.pose.length * 0.5f));
		ApplyPiecePose(d.entity, d.pose, false);
	}
	for (Debris& d : debris_) {
		if (d.entity && d.life <= 0.0f) {
			if (host_) {
				host_->DestroyRigPiece(d.entity);
			}
			d.entity = nullptr;
		}
	}
	debris_.erase(std::remove_if(debris_.begin(), debris_.end(), [](const Debris& d) { return d.entity == nullptr; }), debris_.end());
}

void BossRig::OnImGui() {
#ifdef _DEBUG
	for (int i = 0; i < kSideCount; ++i) {
		const Arm& a = arms_[i];
		const char* name = i == 0 ? "Left Arm" : "Right Arm";
		if (a.upper) {
			const HP& hp = Gameplay::Of(a.upper).GetHP();
			ImGui::Text("%s: %d / %d", name, hp.currentHP, hp.maxHP);
			ImGui::SameLine();
			ImGui::PushID(i);
			if (ImGui::SmallButton("Break")) {
				Gameplay::Of(a.upper).GetHP().currentHP = 0;
			}
			ImGui::PopID();
		} else {
			ImGui::Text("%s: %s", name, a.broken ? "broken" : "-");
		}
	}
	ImGui::DragFloat("Damage To Body", &damageToBody_, 0.05f, 0.0f, 2.0f, "%.2f");
	ImGui::SeparatorText("Parts (30 番 §3.1.5)");
	for (int i = 0; i < static_cast<int>(BossPart::kCount); ++i) {
		ImGui::PushID(kBossPartNames[i]);
		ImGui::Text("%s%s", kBossPartNames[i], IsPartAvailable(static_cast<BossPart>(i)) ? "" : " (なし)");
		ImGui::DragFloat("Damage Scale", &partScales_[i].damageScale, 0.05f, 0.0f, 10.0f, "%.2f");
		ImGui::DragFloat("Stun Scale", &partScales_[i].stunScale, 0.05f, 0.0f, 10.0f, "%.2f");
		ImGui::PopID();
	}
	ImGui::SeparatorText("Weak Points (30 番 §2.2)");
	weakPoints_->OnImGui();
	ImGui::SeparatorText("Arm");
	ImGui::DragFloat("Shoulder X", &shoulderX_, 0.05f, 0.0f, 6.0f, "%.2f");
	ImGui::DragFloat("Shoulder Y", &shoulderY_, 0.05f, -3.0f, 3.0f, "%.2f");
	ImGui::DragFloat("Upper Arm Length (骨)", &upperArmLength_, 0.05f, 0.2f, 8.0f, "%.2f");
	ImGui::DragFloat("Fore Arm Length (骨)", &foreArmLength_, 0.05f, 0.2f, 8.0f, "%.2f");
	ImGui::DragFloat("Upper Arm Model Length", &upperArmAdjust_.length, 0.05f, 0.2f, 8.0f, "%.2f");
	ImGui::DragFloat("Fore Arm Model Length", &foreArmAdjust_.length, 0.05f, 0.2f, 8.0f, "%.2f");
	ImGui::DragFloat("Fist Along Fore", &fistAlong_, 0.01f, 0.1f, 1.0f, "%.2f");
	ImGui::DragFloat("Upper Arm Thickness", &upperArmThickness_, 0.05f, 0.1f, 8.0f, "%.2f");
	ImGui::DragFloat("Fore Arm Thickness", &foreArmThickness_, 0.05f, 0.1f, 8.0f, "%.2f");
	ImGui::DragFloat("Fist Offset", &fistOffset_, 0.05f, 0.5f, 10.0f, "%.2f");
	ImGui::DragFloat3("Elbow Pole", &elbowPole_.x, 0.05f, -2.0f, 2.0f, "%.2f");
	ImGui::DragFloat("Elbow Lag", &elbowLagTime_, 0.005f, 0.0f, 0.5f, "%.3f s");
	ImGui::DragFloat("Arm Splay", &armSplay_, 0.01f, 0.0f, 1.5f, "%.2f");
	ImGui::DragFloat("Idle Raise", &idleRaise_, 0.01f, -1.0f, 3.0f, "%.2f");
	ImGui::SeparatorText("Leg");
	ImGui::DragFloat("Hip X", &hipX_, 0.05f, 0.0f, 4.0f, "%.2f");
	ImGui::DragFloat("Hip Y", &hipY_, 0.05f, -4.0f, 0.0f, "%.2f");
	ImGui::DragFloat("Leg Length (骨)", &legLength_, 0.05f, 0.2f, 8.0f, "%.2f");
	ImGui::DragFloat("Leg Model Length", &legAdjust_.length, 0.05f, 0.2f, 8.0f, "%.2f");
	ImGui::DragFloat("Leg Thickness", &legThickness_, 0.05f, 0.1f, 8.0f, "%.2f");
	ImGui::DragFloat("Stride (m)", &strideLength_, 0.05f, 0.2f, 10.0f, "%.2f");
	ImGui::DragFloat("Walk Swing", &walkSwingAmp_, 0.01f, 0.0f, 1.5f, "%.2f");
	ImGui::DragFloat("Full Walk Speed", &fullWalkSpeed_, 0.1f, 0.1f, 30.0f, "%.1f m/s");
	ImGui::Text("Walk amount %.2f", walkAmount_);
	// モデルの補正（右側の値。左は反転して当たる）。当たり判定は動かない
	ImGui::SeparatorText("Model Adjust (右の値。左は反転)");
	struct AdjustRow { const char* label; PieceAdjust* adjust; };
	const AdjustRow rows[] = { { "Upper Arm", &upperArmAdjust_ }, { "Fore Arm", &foreArmAdjust_ }, { "Leg", &legAdjust_ } };
	for (const AdjustRow& row : rows) {
		ImGui::PushID(row.label);
		ImGui::TextUnformatted(row.label);
		ImGui::DragFloat3("Rotate (deg)", &row.adjust->rotateDeg.x, 0.5f, -180.0f, 180.0f, "%.1f");
		ImGui::DragFloat3("Offset (m)", &row.adjust->offset.x, 0.01f, -5.0f, 5.0f, "%.2f");
		ImGui::PopID();
	}
	ImGui::SeparatorText("Collider (プレハブより優先)");
	ImGui::Checkbox("Show Bones", &showBones_);
	ImGui::SameLine();
	ImGui::TextDisabled("判定は Collision ウィンドウの Draw Colliders");
	struct ColliderRow { const char* label; PieceCollider* c; };
	const ColliderRow colliderRows[] = { { "Upper Arm (Collider)", &upperArmCollider_ }, { "Fore Arm (Collider)", &foreArmCollider_ }, { "Leg (Collider)", &legCollider_ } };
	for (const ColliderRow& row : colliderRows) {
		ImGui::PushID(row.label);
		ImGui::TextUnformatted(row.label);
		ImGui::DragFloat("Radius", &row.c->radius, 0.01f, 0.05f, 5.0f, "%.2f m");
		ImGui::DragFloat("Length Scale", &row.c->lengthScale, 0.01f, 0.1f, 2.0f, "%.2f");
		ImGui::DragFloat("Shift (先へ +)", &row.c->shift, 0.01f, -5.0f, 5.0f, "%.2f m");
		ImGui::PopID();
	}
	ImGui::TextUnformatted("Body");
	ImGui::DragFloat3("Half Extents##Body", &bodyHalfExtents_.x, 0.01f, 0.1f, 10.0f, "%.2f");
	ImGui::DragFloat3("Offset##Body", &bodyColliderOffset_.x, 0.01f, -10.0f, 10.0f, "%.2f");
	if (ImGui::Button("Save##BossRig")) {
		SaveTuning();
	}
	ImGui::SameLine();
	if (ImGui::Button("Load##BossRig")) {
		LoadTuning();
	}
#endif
}
