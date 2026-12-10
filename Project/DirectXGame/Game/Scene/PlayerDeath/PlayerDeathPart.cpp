#include "PlayerDeathPart.h"

#include "EtherStrands.h"
#include "AnimatedObject3DInstance.h"
#include "Primitive/PrimitiveMesh.h"   // AnimatedObject3DInstance の暗黙のデストラクタが PrimitiveMesh の完全型を要る
#include "Effect/EffectManager.h"
#include "Camera.h"
#include "MathUtility.h"
#include "Material.h"
#include "Json/JsonValue.h"
#include "Json/JsonVector.h"
#include <algorithm>
#include <cmath>
#include <string>
#include "Easing.h"

#ifdef _DEBUG
#include "imgui.h"
#endif

using namespace ArcanaEngine;

namespace {
	// 時間の長さの下限 [秒]（これ以下ならすぐ終わったものとして扱う）
	constexpr float kMinSeconds = 1e-3f;
	// スラスターごとに咳き込み始めをずらす幅の最大 [秒]
	constexpr float kCoughStartJitter = 0.15f;
	// 噴射の長さのばらつき（倍率）の最小
	constexpr float kPuffLengthJitterMin = 0.6f;
	// 噴射の長さのばらつき（倍率）の幅
	constexpr float kPuffLengthJitterRange = 0.7f;
	// 噴射の間のばらつき（倍率）の最小
	constexpr float kGapJitterMin = 0.6f;
	// 噴射の間のばらつき（倍率）の幅
	constexpr float kGapJitterRange = 0.8f;
	// 咳き込みの 1 回で先へ進める時間の下限 [秒]（調整値が 0 でも先へ進む）
	constexpr float kMinCoughStep = 0.01f;
	// 体の高さの最小・最大を求めるときの始めの値 [m]
	constexpr float kHugeHeight = 1.0e30f;
	// 拡大率がこれ以下ならノイズの細かさを割らない
	constexpr float kMinScale = 1e-4f;
	// ほどける面を足元のどれだけ下から始めるか（体の大きさ 1 のとき）[m]
	constexpr float kUnravelStartMargin = 0.01f;

	// エフェクト（Resources/Json/Effects）。displayName が kEtherPrefix で始まる部品はエーテルの色で塗る
	constexpr const char* kAscendEffect = "PlayerEtherAscend";    // 昇る光の粒（ループ。ほどけ終わりで止める）
	constexpr const char* kLightEffect = "PlayerEtherLight";      // エーテルの色の点光源
	constexpr const char* kFeatherEffect = "PlayerFeatherBurn";   // 焼ける羽根の小さな粒子（オレンジの縁のディゾルブ。塗らない）
	constexpr const char* kEtherPrefix = "Ether";
	// ボス戦の膝つき（rig_player_mech.py --body-clips の Kneel。1 回きり・最後のコマで止める）
	constexpr const char* kKneelClip = "Resources/Models/Player/PlayerModel/PlayerModel_Kneel.anim";

	/// <summary>エーテル化の演出の名前（kEtherPrefix で始まる）かを返す</summary>
	/// <param name="name">名前</param>
	/// <returns>kEtherPrefix で始まれば true</returns>
	bool IsEther(const std::string& name) {
		return name.rfind(kEtherPrefix, 0) == 0;
	}

}

PlayerDeathPart::PlayerDeathPart()
	: strands_(std::make_unique<EtherStrands>()) {
}

PlayerDeathPart::~PlayerDeathPart() = default;

void PlayerDeathPart::Initialize(IPlayerDeathHost* host) {
	host_ = host;
	strands_->Initialize();
}

void PlayerDeathPart::Finalize() {
	StopEffects();
	state_ = State::kIdle;
	player_ = nullptr;
}

void PlayerDeathPart::Begin(Kind kind, AnimatedObject3DInstance* player, bool preview) {
	if (!player) {
		return;
	}
	if (IsActive()) {
		Cancel();
	}
	kind_ = kind;
	player_ = player;
	preview_ = preview;
	strandCarry_ = 0.0f;
	featherCarry_ = 0.0f;
	elapsed_ = 0.0f;
	wingBurnTime_ = -1.0f;
	strands_->Reset();
	if (kind_ == Kind::kBoss) {
		// 両ひざをついてうなだれる。その間にスラスターが咳き込んで止まる（§1.2）
		BuildCoughSchedule();
		player_->PlayAnimation(kKneelClip, kneelFadeSeconds_);
		player_->SetLoop(false);
	}
	Enter(PreludeSeconds() > 0.0f ? State::kPrelude : State::kGlow);
}

void PlayerDeathPart::Cancel() {
	if (!IsActive()) {
		return;
	}
	StopEffects();
	strands_->Reset();
	RestorePlayer();
	state_ = State::kIdle;
	stateTime_ = 0.0f;
	wingBurnTime_ = -1.0f;
}

void PlayerDeathPart::RestorePlayer() {
	if (!player_) {
		return;
	}
	player_->ClearDissolve();
	player_->SetVisible(true);
	dissolving_ = false;
	// ボス戦の膝つきのクリップを、いまのフェーズの姿勢へ戻す
	if (host_) {
		host_->RestorePlayerPose();
	}
}

void PlayerDeathPart::BuildCoughSchedule() {
	std::uniform_real_distribution<float> unit(0.0f, 1.0f);
	const float span = (std::max)(coughEnd_ - coughStart_, kMinSeconds);
	for (std::vector<Puff>& puffs : coughs_) {
		puffs.clear();
		// 基ごとに咳き込み始めをずらす。噴射は短く・間は長くなっていき、大はだんだん出なくなる
		float t = coughStart_ + unit(random_) * kCoughStartJitter;
		while (t < coughEnd_) {
			const float p = (t - coughStart_) / span;
			const float length = (coughPuffLong_ + (coughPuffShort_ - coughPuffLong_) * p) * (kPuffLengthJitterMin + kPuffLengthJitterRange * unit(random_));
			const bool large = unit(random_) < coughLargeChance_ * (1.0f - p);
			puffs.push_back({ t, (std::min)(t + length, coughEnd_), large ? MechThrusters::Size::kLarge : MechThrusters::Size::kSmall });
			const float gap = (coughGapShort_ + (coughGapLong_ - coughGapShort_) * p) * (kGapJitterMin + kGapJitterRange * unit(random_));
			t += (std::max)(length + gap, kMinCoughStep);   // 調整値が 0 でも先へ進む
		}
	}
}

bool PlayerDeathPart::GetThrusterSizes(MechThrusters::Sizes& out) const {
	if (!IsActive() || kind_ != Kind::kBoss) {
		return false;
	}
	out = MechThrusters::All(MechThrusters::Size::kOff);
	if (state_ != State::kPrelude) { // 光り始めからは止まったまま
		return true;
	}
	for (int i = 0; i < MechThrusters::kCount; ++i) {
		const std::vector<Puff>& puffs = coughs_[i];
		// 咳き込み始めるまではいつもの中（ニュートラル）で噴く
		if (puffs.empty() || stateTime_ < puffs.front().start) {
			out[i] = stateTime_ < coughEnd_ ? MechThrusters::Size::kMedium : MechThrusters::Size::kOff;
			continue;
		}
		for (const Puff& puff : puffs) {
			if (stateTime_ >= puff.start && stateTime_ < puff.end) {
				out[i] = puff.size;
				break;
			}
		}
	}
	return true;
}

float PlayerDeathPart::PreludeSeconds() const {
	return kind_ == Kind::kBoss ? preludeBossSeconds_ : preludeRailSeconds_;
}

void PlayerDeathPart::Enter(State state) {
	state_ = state;
	stateTime_ = 0.0f;
	EffectManager* em = EffectManager::GetInstance();
	switch (state) {
	case State::kGlow:
		if (player_) {
			lightHandle_ = PlayEther(kLightEffect, player_->GetTranslate());
		}
		// シューティング：羽根が開いた形のまま焼け落ちる（オレンジの縁のディゾルブ＋羽根の関節から焼ける羽根の粒子）。
		// 機体のエーテル化と同時に進める（§1.1）
		if (kind_ == Kind::kRail && host_) {
			host_->BurnPlayerWings(wingBurnSeconds_);
			wingBurnTime_ = 0.0f;
		}
		break;
	case State::kUnravel:
		if (player_) {
			ascendHandle_ = PlayEther(kAscendEffect, player_->GetTranslate());
		}
		break;
	case State::kLinger:
		// 機体はほどけ切った。影のパスはディゾルブを見ないので、隠して影も消す
		if (player_) {
			player_->ClearDissolve();
			player_->SetVisible(false);
		}
		dissolving_ = false;
		if (ascendHandle_ != 0) {
			em->Stop(ascendHandle_);
			ascendHandle_ = 0;
		}
		break;
	case State::kFinished:
		StopEffects();
		if (preview_) {
			// 調整用：ゲームオーバーへは行かず元に戻す（羽根は StagePlay がレールの間に出し直す）
			strands_->Reset();
			RestorePlayer();
			state_ = State::kIdle;
		} else if (host_) {
			host_->FinishPlayerDeath();
		}
		break;
	default:
		break;
	}
}

bool PlayerDeathPart::RefreshBody(float& minY, float& maxY) {
	if (!player_ || !player_->HasSkeleton()) {
		return false;
	}
	const Skeleton& skeleton = player_->GetSkeleton();
	const size_t count = skeleton.joints.size();
	if (count == 0) {
		return false;
	}
	jointPositions_.resize(count);
	jointParents_.resize(count);
	minY = kHugeHeight;
	maxY = -kHugeHeight;
	for (size_t i = 0; i < count; ++i) {
		const Joint& joint = skeleton.joints[i];
		jointPositions_[i] = MatrixTranslation(player_->GetJointWorldMatrix(joint.name));
		jointParents_[i] = joint.parent ? *joint.parent : -1;
		minY = (std::min)(minY, jointPositions_[i].y);
		maxY = (std::max)(maxY, jointPositions_[i].y);
	}
	const float s = player_->GetScale().x;
	minY -= bottomMargin_ * s;
	maxY += topMargin_ * s;
	return true;
}

void PlayerDeathPart::ApplyDissolve(float planeHeight) {
	if (!player_) {
		return;
	}
	const float s = player_->GetScale().x;
	DissolvePlane d{};
	d.height = planeHeight;
	d.edgeWidth = edgeWidth_ * s;
	d.edgeColor = { etherColor_.x * edgeIntensity_, etherColor_.y * edgeIntensity_, etherColor_.z * edgeIntensity_ };
	d.noiseScale = s > kMinScale ? noiseScale_ / s : noiseScale_;
	d.noiseAmplitude = noiseAmplitude_ * s;
	player_->SetDissolvePlane(d);
	dissolving_ = true;
}

void PlayerDeathPart::EmitStrands(float planeHeight, float deltaTime) {
	if (!player_ || jointPositions_.empty()) {
		return;
	}
	strandCarry_ += strandRate_ * deltaTime;
	const int count = static_cast<int>(strandCarry_);
	strandCarry_ -= static_cast<float>(count);

	const float s = player_->GetScale().x;
	const float band = strandBand_ * s;
	const float radius = strandRadius_ * s;
	std::uniform_int_distribution<size_t> pickJoint(0, jointPositions_.size() - 1);
	std::uniform_real_distribution<float> unit(0.0f, 1.0f);
	for (int n = 0; n < count; ++n) {
		// 骨（関節と親を結ぶ線）の上で、ほどける面の高さの近くの点を探す。見つからなければこの 1 本は出さない
		constexpr int kTries = 12;
		for (int t = 0; t < kTries; ++t) {
			const size_t i = pickJoint(random_);
			const int32_t parent = jointParents_[i];
			const Vector3& a = jointPositions_[i];
			const Vector3& b = parent >= 0 ? jointPositions_[parent] : a;
			const float u = unit(random_);
			Vector3 p = Lerp(a, b, u);
			if (p.y < planeHeight - band || p.y > planeHeight + band) {
				continue;
			}
			// 骨の線から水平に散らす（体の表面のあたりから出す）
			const float angle = unit(random_) * kTwoPi;
			const float r = radius * std::sqrt(unit(random_));
			p.x += std::cos(angle) * r;
			p.z += std::sin(angle) * r;
			strands_->Emit(p, s);
			break;
		}
	}
}

void PlayerDeathPart::EmitFeatherBits(float deltaTime) {
	if (wingBurnTime_ < 0.0f) {
		return;
	}
	wingBurnTime_ += deltaTime;
	if (wingBurnTime_ >= wingBurnSeconds_) {
		wingBurnTime_ = -1.0f;
		return;
	}
	if (!host_) {
		return;
	}
	host_->CollectWingBurnPoints(wingPoints_);
	if (wingPoints_.empty()) {
		return;
	}
	featherCarry_ += featherBitRate_ * deltaTime;
	const int count = static_cast<int>(featherCarry_);
	featherCarry_ -= static_cast<float>(count);
	std::uniform_int_distribution<size_t> pick(0, wingPoints_.size() - 1);
	EffectManager* em = EffectManager::GetInstance();
	for (int n = 0; n < count; ++n) em->Play(kFeatherEffect, wingPoints_[pick(random_)]);
}

void PlayerDeathPart::Update(float deltaTime) {
	if (!IsActive()) {
		return;
	}
	stateTime_ += deltaTime;
	elapsed_ += deltaTime;
	EmitFeatherBits(deltaTime);

	// 糸と粒は自機について動く（レールでは自機ごとカメラと一緒に進むので、ワールドに置くと置いていかれる）
	EffectManager* em = EffectManager::GetInstance();
	if (player_) {
		strands_->SetAnchor(player_->GetTranslate());
		if (ascendHandle_ != 0) {
			em->SetPosition(ascendHandle_, player_->GetTranslate());
		}
		if (lightHandle_ != 0) {
			em->SetPosition(lightHandle_, player_->GetTranslate());
		}
	}
	strands_->Update(deltaTime);

	switch (state_) {
	case State::kPrelude:
		// ボス戦の膝つきはクリップが進め、スラスターの咳き込みは StagePlay が GetThrusterSizes で引く
		if (stateTime_ >= PreludeSeconds()) {
			Enter(State::kGlow);
		}
		break;
	case State::kGlow:
		if (stateTime_ >= glowSeconds_) {
			Enter(State::kUnravel);
		}
		break;
	case State::kUnravel: {
		float minY = 0.0f;
		float maxY = 0.0f;
		if (!RefreshBody(minY, maxY)) {
			Enter(State::kLinger);
			break;
		}
		const float s = player_->GetScale().x;
		// 面は足元の少し下（何も消えていない）から、頭の上へ縁とゆらぎが抜け切るまで上げる
		const float from = minY - (noiseAmplitude_ + kUnravelStartMargin) * s;
		const float to = maxY + (edgeWidth_ + noiseAmplitude_) * s;
		const float u = unravelSeconds_ > kMinSeconds ? stateTime_ / unravelSeconds_ : 1.0f;
		planeHeight_ = from + (to - from) * Easing::SmoothStep01(u);
		ApplyDissolve(planeHeight_);
		EmitStrands(planeHeight_, deltaTime);
		if (u >= 1.0f) {
			Enter(State::kLinger);
		}
		break;
	}
	case State::kLinger:
		if (stateTime_ >= lingerSeconds_) {
			Enter(State::kFinished);
		}
		break;
	default:
		break;
	}
}

void PlayerDeathPart::Draw(Camera* camera) {
	if (!IsActive() && !strands_->HasAlive()) {
		return;
	}
	strands_->Draw(camera, etherColor_);
}

bool PlayerDeathPart::HasBloom() const {
	return (dissolving_ && player_ && player_->GetVisible()) || strands_->IsBuilt();
}

void PlayerDeathPart::DrawBloom(DirectXCore* dxCore) {
	if (dissolving_ && player_ && player_->GetVisible()) {
		player_->DrawBloomPass(dxCore, bloomScale_);
	}
	strands_->DrawBloom();
}

void PlayerDeathPart::ApplyCamera(Camera& camera) const {
	if (!IsActive() || !player_) {
		return;
	}
	const float blendSeconds = kind_ == Kind::kBoss ? bossCamOrbitSeconds_ : cameraBlendSeconds_;
	const float w = blendSeconds > kMinSeconds ? Easing::SmoothStep01(elapsed_ / blendSeconds) : 1.0f;
	if (w <= 0.0f) {
		return;
	}
	if (kind_ == Kind::kBoss) {
		ApplyBossCamera(camera, w);
	} else {
		ApplyRailCamera(camera, w);
	}
}

float PlayerDeathPart::LookHeight(float from) const {
	// 見上げる：ほどけ始め（Prelude＋Glow の後）から注視点を from から頭の上へ上げる
	const float lookStart = PreludeSeconds() + glowSeconds_;
	const float up = cameraLookUpSeconds_ > kMinSeconds ? Easing::SmoothStep01((elapsed_ - lookStart) / cameraLookUpSeconds_) : 1.0f;
	return from + (cameraLookTo_ - from) * up;
}

void PlayerDeathPart::ApplyBossCamera(Camera& camera, float w) const {
	const float s = player_->GetScale().x;
	const Vector3& p = player_->GetTranslate();
	// 今の（ボスの）カメラの位置を自機のまわりの角度・水平距離・高さで表し、回り込む先へ寄せる
	// （まっすぐ寄せると背後から正面へ回るときに体の中を通る）
	const Vector3 eye = camera.GetTranslate();
	const float dx = eye.x - p.x;
	const float dz = eye.z - p.z;
	const float fromYaw = std::atan2(dx, dz);
	const float fromDistance = std::sqrt(dx * dx + dz * dz);
	const float fromHeight = eye.y - p.y;
	// 自機の正面（+Z を yaw だけ回した向き）から右手側へ bossCamYawDeg 度
	const float toYaw = player_->GetRotate().y + DegToRad(bossCamYawDeg_);
	const float yaw = fromYaw + WrapAngle(toYaw - fromYaw) * w;
	const float distance = fromDistance + (bossCamDistance_ * s - fromDistance) * w;
	const float height = fromHeight + (bossCamHeight_ * s - fromHeight) * w;
	const Vector3 newEye = { p.x + std::sin(yaw) * distance, p.y + height, p.z + std::cos(yaw) * distance };

	// 向きは回り込みの途中も常に自機の縦の軸へ向ける（元の向きから少しずつ寄せると、回っている間に自機が画面から外れた。
	// 2026-10-23 実機）。見る高さだけを、元のカメラが自機の真上（真下）で見ていた高さから、
	// 両ひざをついた胸 → ほどけ始めから昇る糸を追って見上げる高さへ寄せる
	const float pitch = camera.GetRotate().x;   // 下向きが正
	const float fromLook = fromHeight - std::tan(pitch) * fromDistance;
	const float lookHeight = fromLook + (LookHeight(bossCamLookFrom_) * s - fromLook) * w;
	const Vector3 look = { p.x - newEye.x, p.y + lookHeight - newEye.y, p.z - newEye.z };
	const float lookYaw = std::atan2(look.x, look.z);
	const float lookPitch = -std::atan2(look.y, std::sqrt(look.x * look.x + look.z * look.z));
	const float roll = camera.GetRotate().z;
	camera.SetTranslate(newEye);
	camera.SetRotate({ lookPitch, lookYaw, roll * (1.0f - w) });
}

void PlayerDeathPart::ApplyRailCamera(Camera& camera, float w) const {
	const float s = player_->GetScale().x;
	const Vector3& p = player_->GetTranslate();

	const float lookHeight = LookHeight(cameraLookFrom_) * s;
	const Vector3 pivot = { p.x, p.y + cameraLookFrom_ * s, p.z };
	const Vector3 target = { p.x, p.y + lookHeight, p.z };

	// 寄る：胸までの距離を縮める
	const Vector3 eye = camera.GetTranslate();
	const float keep = 1.0f - cameraApproach_ * w;
	const Vector3 newEye = Lerp(pivot, eye, keep);

	const Vector3 look = Subtract(target, newEye);
	const float lookYaw = std::atan2(look.x, look.z);
	const float lookPitch = -std::atan2(look.y, std::sqrt(look.x * look.x + look.z * look.z));
	const Vector3 rot = camera.GetRotate();
	camera.SetTranslate(newEye);
	camera.SetRotate({
		rot.x + WrapAngle(lookPitch - rot.x) * w,
		rot.y + WrapAngle(lookYaw - rot.y) * w,
		rot.z * (1.0f - w),
	});
}

Vector3 PlayerDeathPart::GetBodyGlow() const {
	float k = 0.0f;
	switch (state_) {
	case State::kGlow:
		k = glowSeconds_ > kMinSeconds ? Easing::SmoothStep01(stateTime_ / glowSeconds_) : 1.0f;
		break;
	case State::kUnravel:
		k = 1.0f;
		break;
	default:
		break;
	}
	k *= glowIntensity_;
	return { etherColor_.x * k, etherColor_.y * k, etherColor_.z * k };
}

uint64_t PlayerDeathPart::PlayEther(const char* effectName, const Vector3& position) const {
	EffectManager* em = EffectManager::GetInstance();
	const EffectDef* source = em->FindDef(effectName);
	if (!source) {
		return kInvalidEffectHandle;
	}
	EffectDef def = *source;
	for (EffectParticleComponent& p : def.particles) {
		if (!IsEther(p.displayName)) {
			continue;
		}
		TintRgb(p.startColor, etherColor_);
		TintRgb(p.endColor, etherColor_);
		for (EffectColorKey& key : p.colorKeys) TintRgb(key.color, etherColor_);
	}
	for (EffectLightComponent& l : def.lights) {
		if (IsEther(l.displayName)) {
			TintRgb(l.color, etherColor_);
		}
	}
	return em->PlayWithDef(def, position);
}

void PlayerDeathPart::StopEffects() {
	EffectManager* em = EffectManager::GetInstance();
	if (ascendHandle_ != kInvalidEffectHandle) {
		em->Stop(ascendHandle_);
	}
	if (lightHandle_ != kInvalidEffectHandle) {
		em->Stop(lightHandle_);
	}
	ascendHandle_ = kInvalidEffectHandle;
	lightHandle_ = kInvalidEffectHandle;
}

void PlayerDeathPart::LoadTuning(const JsonValue& node) {
	if (!node.IsObject()) {
		return;
	}
	auto read = [&node](const char* key, float& value) {
		value = static_cast<float>(node[key].AsDouble(value));
	};
	etherColor_ = ReadVector3(node["etherColor"], etherColor_);
	read("preludeRailSeconds", preludeRailSeconds_);
	read("preludeBossSeconds", preludeBossSeconds_);
	read("glowSeconds", glowSeconds_);
	read("unravelSeconds", unravelSeconds_);
	read("lingerSeconds", lingerSeconds_);
	read("glowIntensity", glowIntensity_);
	read("bottomMargin", bottomMargin_);
	read("topMargin", topMargin_);
	read("edgeWidth", edgeWidth_);
	read("edgeIntensity", edgeIntensity_);
	read("noiseScale", noiseScale_);
	read("noiseAmplitude", noiseAmplitude_);
	read("bloomScale", bloomScale_);
	read("strandRate", strandRate_);
	read("strandBand", strandBand_);
	read("strandRadius", strandRadius_);
	read("wingBurnSeconds", wingBurnSeconds_);
	read("featherBitRate", featherBitRate_);
	read("cameraBlendSeconds", cameraBlendSeconds_);
	read("cameraApproach", cameraApproach_);
	read("cameraLookFrom", cameraLookFrom_);
	read("cameraLookTo", cameraLookTo_);
	read("cameraLookUpSeconds", cameraLookUpSeconds_);
	read("kneelFadeSeconds", kneelFadeSeconds_);
	read("coughStart", coughStart_);
	read("coughEnd", coughEnd_);
	read("coughPuffLong", coughPuffLong_);
	read("coughPuffShort", coughPuffShort_);
	read("coughGapShort", coughGapShort_);
	read("coughGapLong", coughGapLong_);
	read("coughLargeChance", coughLargeChance_);
	read("bossCamYawDeg", bossCamYawDeg_);
	read("bossCamDistance", bossCamDistance_);
	read("bossCamHeight", bossCamHeight_);
	read("bossCamOrbitSeconds", bossCamOrbitSeconds_);
	read("bossCamLookFrom", bossCamLookFrom_);
	strands_->LoadTuning(node["strands"]);
}

void PlayerDeathPart::SaveTuning(JsonValue& node) const {
	node = JsonValue::MakeObject();
	auto write = [&node](const char* key, float value) {
		node[key] = JsonValue(static_cast<double>(value));
	};
	node["etherColor"] = MakeVector3(etherColor_);
	write("preludeRailSeconds", preludeRailSeconds_);
	write("preludeBossSeconds", preludeBossSeconds_);
	write("glowSeconds", glowSeconds_);
	write("unravelSeconds", unravelSeconds_);
	write("lingerSeconds", lingerSeconds_);
	write("glowIntensity", glowIntensity_);
	write("bottomMargin", bottomMargin_);
	write("topMargin", topMargin_);
	write("edgeWidth", edgeWidth_);
	write("edgeIntensity", edgeIntensity_);
	write("noiseScale", noiseScale_);
	write("noiseAmplitude", noiseAmplitude_);
	write("bloomScale", bloomScale_);
	write("strandRate", strandRate_);
	write("strandBand", strandBand_);
	write("strandRadius", strandRadius_);
	write("wingBurnSeconds", wingBurnSeconds_);
	write("featherBitRate", featherBitRate_);
	write("cameraBlendSeconds", cameraBlendSeconds_);
	write("cameraApproach", cameraApproach_);
	write("cameraLookFrom", cameraLookFrom_);
	write("cameraLookTo", cameraLookTo_);
	write("cameraLookUpSeconds", cameraLookUpSeconds_);
	write("kneelFadeSeconds", kneelFadeSeconds_);
	write("coughStart", coughStart_);
	write("coughEnd", coughEnd_);
	write("coughPuffLong", coughPuffLong_);
	write("coughPuffShort", coughPuffShort_);
	write("coughGapShort", coughGapShort_);
	write("coughGapLong", coughGapLong_);
	write("coughLargeChance", coughLargeChance_);
	write("bossCamYawDeg", bossCamYawDeg_);
	write("bossCamDistance", bossCamDistance_);
	write("bossCamHeight", bossCamHeight_);
	write("bossCamOrbitSeconds", bossCamOrbitSeconds_);
	write("bossCamLookFrom", bossCamLookFrom_);
	strands_->SaveTuning(node["strands"]);
}

void PlayerDeathPart::OnImGui() {
#ifdef _DEBUG
	static const char* kStateNames[] = { "Idle", "Prelude", "Glow", "Unravel", "Linger", "Finished" };
	ImGui::Text("state %s  %.2fs  plane y %.2f", kStateNames[static_cast<int>(state_)], stateTime_, planeHeight_);
	ImGui::ColorEdit3("Ether Color", &etherColor_.x, ImGuiColorEditFlags_Float);
	ImGui::TextDisabled("Timeline");
	ImGui::DragFloat("Prelude Rail (s)", &preludeRailSeconds_, 0.01f, 0.0f, 10.0f);
	ImGui::DragFloat("Prelude Boss (s)", &preludeBossSeconds_, 0.01f, 0.0f, 10.0f);
	ImGui::DragFloat("Glow (s)", &glowSeconds_, 0.01f, 0.0f, 5.0f);
	ImGui::DragFloat("Unravel (s)", &unravelSeconds_, 0.01f, 0.1f, 10.0f);
	ImGui::DragFloat("Linger (s)", &lingerSeconds_, 0.01f, 0.0f, 10.0f);
	ImGui::TextDisabled("Body");
	ImGui::DragFloat("Glow Intensity", &glowIntensity_, 0.01f, 0.0f, 10.0f);
	ImGui::DragFloat("Bottom Margin (m)", &bottomMargin_, 0.005f, 0.0f, 2.0f);
	ImGui::DragFloat("Top Margin (m)", &topMargin_, 0.005f, 0.0f, 2.0f);
	ImGui::DragFloat("Edge Width (m)", &edgeWidth_, 0.005f, 0.001f, 1.0f);
	ImGui::DragFloat("Edge Intensity", &edgeIntensity_, 0.05f, 0.0f, 20.0f);
	ImGui::DragFloat("Noise Scale (1/m)", &noiseScale_, 0.05f, 0.0f, 50.0f);
	ImGui::DragFloat("Noise Amplitude (m)", &noiseAmplitude_, 0.005f, 0.0f, 1.0f);
	ImGui::DragFloat("Bloom Scale", &bloomScale_, 0.05f, 0.0f, 10.0f);
	ImGui::TextDisabled("Strand emission");
	ImGui::DragFloat("Strand Rate (/s)", &strandRate_, 1.0f, 0.0f, 2000.0f);
	ImGui::DragFloat("Strand Band (m)", &strandBand_, 0.005f, 0.0f, 1.0f);
	ImGui::DragFloat("Strand Radius (m)", &strandRadius_, 0.005f, 0.0f, 1.0f);
	ImGui::TextDisabled("Wing burn (Rail, G2)");
	ImGui::DragFloat("Wing Burn (s)", &wingBurnSeconds_, 0.01f, 0.1f, 10.0f);
	ImGui::DragFloat("Feather Bits (/s)", &featherBitRate_, 0.5f, 0.0f, 200.0f);
	ImGui::TextDisabled("Camera (G2)");
	ImGui::DragFloat("Camera Blend (s)", &cameraBlendSeconds_, 0.01f, 0.0f, 10.0f);
	ImGui::SliderFloat("Camera Approach", &cameraApproach_, 0.0f, 0.9f);
	ImGui::DragFloat("Look From (m)", &cameraLookFrom_, 0.01f, -5.0f, 20.0f);
	ImGui::DragFloat("Look To (m)", &cameraLookTo_, 0.01f, -5.0f, 20.0f);
	ImGui::DragFloat("Look Up (s)", &cameraLookUpSeconds_, 0.01f, 0.0f, 10.0f);
	ImGui::TextDisabled("Boss: kneel + thruster cough (G3)");
	ImGui::DragFloat("Kneel Fade (s)", &kneelFadeSeconds_, 0.01f, 0.0f, 1.0f);
	ImGui::DragFloat("Cough Start (s)", &coughStart_, 0.01f, 0.0f, 10.0f);
	ImGui::DragFloat("Cough End (s)", &coughEnd_, 0.01f, 0.0f, 10.0f);
	ImGui::DragFloat("Puff Long (s)", &coughPuffLong_, 0.005f, 0.01f, 1.0f);
	ImGui::DragFloat("Puff Short (s)", &coughPuffShort_, 0.005f, 0.01f, 1.0f);
	ImGui::DragFloat("Gap Short (s)", &coughGapShort_, 0.005f, 0.0f, 1.0f);
	ImGui::DragFloat("Gap Long (s)", &coughGapLong_, 0.005f, 0.0f, 2.0f);
	ImGui::SliderFloat("Large Chance", &coughLargeChance_, 0.0f, 1.0f);
	ImGui::TextDisabled("Boss camera (G3)");
	ImGui::DragFloat("Orbit Yaw (deg)", &bossCamYawDeg_, 0.5f, -180.0f, 180.0f);
	ImGui::DragFloat("Orbit Distance (m)", &bossCamDistance_, 0.05f, 0.5f, 30.0f);
	ImGui::DragFloat("Orbit Height (m)", &bossCamHeight_, 0.01f, -2.0f, 20.0f);
	ImGui::DragFloat("Orbit (s)", &bossCamOrbitSeconds_, 0.01f, 0.0f, 10.0f);
	ImGui::DragFloat("Boss Look From (m)", &bossCamLookFrom_, 0.01f, -5.0f, 20.0f);
	if (ImGui::TreeNode("Strands")) {
		strands_->OnImGui();
		ImGui::TreePop();
	}
#endif // _DEBUG
}
