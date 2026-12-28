#include "EnemyBarrierPart.h"

#include "Enemy/Rig/IEnemyRigHost.h"
#include "IImGuiEditable.h"
#include "Components/Gameplay.h"
#include "Components/CollisionManager.h"
#include "Physics/CollisionGeometry.h"
#include "Primitive/PrimitiveInstance.h"
#include "Effect/EffectManager.h"
#include "SoundManager.h"
#include "Json/JsonValue.h"
#include "Json/JsonTuningIO.h"
#include "MathUtility.h"
#include "Quaternion.h"

#include <algorithm>
#include <cmath>

#ifdef _DEBUG
#include "imgui.h"
#include "ImGuiInputString.h"
#endif

using namespace ArcanaEngine;

namespace {
	constexpr const char* kTuningPath = "Resources/Json/Tuning/EnemyBarrier.json";
	// これより短いベクトルは長さ 0 とみなす
	constexpr float kNearZeroLength = 1e-5f;
	// 上の向き
	constexpr Vector3 kWorldUp{ 0.0f, 1.0f, 0.0f };
	// 長さの半分・数の真ん中を求める比
	constexpr float kHalf = 0.5f;
	// 曲がりの半径の下限 [m]（0 で割らない）
	constexpr float kMinCurveRadius = 0.5f;
	// 面の半分の角度の上限 [ラジアン]（真横より後ろへ回り込ませない）
	constexpr float kMaxHalfAngle = 1.4f;
	// 当たった時に必ず入れるダメージの下限
	constexpr float kMinDamage = 1.0f;

#ifdef _DEBUG
	// ImGui の値の範囲
	constexpr size_t kTextBufferSize = 64;
	constexpr float kImGuiLengthMax = 60.0f;
	constexpr float kImGuiGapMax = 1.0f;
	constexpr float kImGuiHpMax = 5000.0f;
	constexpr float kImGuiRateMax = 20.0f;
	constexpr float kImGuiTimeMax = 20.0f;
	constexpr float kImGuiDistanceMax = 300.0f;
	constexpr float kImGuiDegMax = 720.0f;
	constexpr float kImGuiSpeedMax = 100.0f;
	constexpr float kImGuiTurnRateMax = 10.0f;
	constexpr float kImGuiScaleMax = 10.0f;
	constexpr int kImGuiTileMax = 12;
	constexpr int kImGuiBombMax = 12;
	constexpr int kImGuiDamageMax = 9999;
#endif

	/// <summary>音を鳴らす（名前が空なら何もしない）</summary>
	/// <param name="name">音の名前</param>
	void PlaySoundIfAny(const std::string& name) {
		if (!name.empty()) {
			SoundManager::GetInstance()->Play2DSound(name);
		}
	}

	/// <summary>エフェクトを出す（名前が空なら何もしない）</summary>
	/// <param name="name">エフェクトの名前</param>
	/// <param name="pos">出す位置</param>
	void PlayEffectIfAny(const std::string& name, const Vector3& pos) {
		if (!name.empty()) {
			EffectManager::GetInstance()->Play(name, pos);
		}
	}
}

void EnemyBarrierPart::Initialize(IEnemyRigHost* host, EnemyBallPart* ball) {
	host_ = host;
	ball_ = ball;
	LoadTuning();
}

void EnemyBarrierPart::Attach(IImGuiEditable* owner) {
	Barrier b;
	b.owner = owner;
	b.hp = maxHp_;
	b.volleyTimer = firstVolleyDelay_;
	barriers_.push_back(std::move(b));
}

void EnemyBarrierPart::Update(float dt) {
	if (!host_) {
		return;
	}
	// ----- 倒れた・消えた敵のバリアを消す -----
	for (Barrier& b : barriers_) {
		const bool alive = b.owner && host_->IsRigEntityAlive(b.owner)
			&& Gameplay::Of(b.owner).GetPrefabName() == enemyPrefab_ && !Gameplay::Of(b.owner).GetHP().IsDead();
		if (!alive) {
			DestroyTiles(b);
			b.owner = nullptr;
		}
	}
	barriers_.erase(std::remove_if(barriers_.begin(), barriers_.end(), [](const Barrier& b) { return b.owner == nullptr; }), barriers_.end());

	// ----- 新しく出たバリアの敵に付ける -----
	enemiesScratch_.clear();
	host_->CollectRigEnemies(enemiesScratch_);
	for (IImGuiEditable* e : enemiesScratch_) {
		if (Gameplay::Of(e).GetPrefabName() != enemyPrefab_ || Gameplay::Of(e).GetHP().IsDead()) {
			continue;
		}
		const bool attached = std::any_of(barriers_.begin(), barriers_.end(), [e](const Barrier& b) { return b.owner == e; });
		if (!attached) {
			Attach(e);
		}
	}

	// ----- 動かす・当たりを見る -----
	for (Barrier& b : barriers_) {
		b.beamTimer -= dt;
		if (!b.broken) {
			Pose(b);
			HitByMelee(b);
			// 耐久は弾の処理の中でも減るので、割るのはここで行う
			if (b.hp <= 0.0f) {
				b.broken = true;
				const Vector3 front = Add(b.center, Scale(b.forward, (std::max)(curveRadius_, kMinCurveRadius)));
				PlayEffectIfAny(breakEffect_, front);
				PlaySoundIfAny(breakSound_);
				DestroyTiles(b);
			}
		}
		UpdateVolley(b, dt);
	}
}

void EnemyBarrierPart::GetHalfAngles(float& outYaw, float& outPitch) const {
	const float radius = (std::max)(curveRadius_, kMinCurveRadius);
	outYaw = (std::min)(width_ * kHalf / radius, kMaxHalfAngle);
	outPitch = (std::min)(height_ * kHalf / radius, kMaxHalfAngle);
}

Vector3 EnemyBarrierPart::DirectionOnSurface(const Barrier& b, float yaw, float pitch) {
	const float cp = std::cos(pitch);
	return Add(Scale(b.forward, std::cos(yaw) * cp), Add(Scale(b.right, std::sin(yaw) * cp), Scale(b.up, std::sin(pitch))));
}

Vector3 EnemyBarrierPart::TileSize() const {
	const float columns = static_cast<float>((std::max)(tileColumns_, 1));
	const float rows = static_cast<float>((std::max)(tileRows_, 1));
	return { (std::max)(width_ / columns - tileGap_, tileThickness_), (std::max)(height_ / rows - tileGap_, tileThickness_), tileThickness_ };
}

void EnemyBarrierPart::Pose(Barrier& b) {
	const Vector3* ownerPos = b.owner->GetEditableTranslate();
	if (!ownerPos) {
		return;
	}
	const float radius = (std::max)(curveRadius_, kMinCurveRadius);
	b.forward = SafeNormalize(Subtract(host_->GetRigPlayerAimPoint(), *ownerPos), b.forward, kNearZeroLength);
	b.right = SafeNormalize(Cross(kWorldUp, b.forward), b.right, kNearZeroLength);
	b.up = Cross(b.forward, b.right);
	b.center = Add(*ownerPos, Scale(b.forward, frontDistance_ - radius));

	const int columns = (std::max)(tileColumns_, 1);
	const int rows = (std::max)(tileRows_, 1);
	if (b.tiles.size() != static_cast<size_t>(columns) * static_cast<size_t>(rows)) {
		SpawnTiles(b);
	}
	float halfYaw = 0.0f;
	float halfPitch = 0.0f;
	GetHalfAngles(halfYaw, halfPitch);
	const Vector3 size = TileSize();
	// 耐久が減るほど割れる寸前の色へ
	const float rate = maxHp_ > 0.0f ? std::clamp(b.hp / maxHp_, 0.0f, 1.0f) : 0.0f;
	const Vector4 color{
		Lerp(weakColor_.x, fullColor_.x, rate), Lerp(weakColor_.y, fullColor_.y, rate),
		Lerp(weakColor_.z, fullColor_.z, rate), Lerp(weakColor_.w, fullColor_.w, rate) };
	for (size_t i = 0; i < b.tiles.size(); ++i) {
		auto* tile = dynamic_cast<PrimitiveInstance*>(b.tiles[i]);
		if (!tile || !host_->IsRigEntityAlive(tile)) {
			continue;
		}
		const int column = static_cast<int>(i) % columns;
		const int row = static_cast<int>(i) / columns;
		// 板の真ん中の角度（-1〜1 の割合 × 半分の角度）
		const float yaw = ((static_cast<float>(column) + kHalf) / static_cast<float>(columns) / kHalf - 1.0f) * halfYaw;
		const float pitch = ((static_cast<float>(row) + kHalf) / static_cast<float>(rows) / kHalf - 1.0f) * halfPitch;
		const Vector3 normal = DirectionOnSurface(b, yaw, pitch);
		const Vector3 right = SafeNormalize(Cross(b.up, normal), b.right, kNearZeroLength);
		const Vector3 up = Cross(normal, right);
		const Quaternion rotate = QuaternionFromRows(right, up, normal);
		const Vector3 pos = Add(b.center, Scale(normal, radius));
		tile->SetTranslate(pos);
		tile->SetScale(size);
		tile->SetRotate(EulerFromQuaternion(rotate));
		tile->GetMesh().SetRotateQuaternion(rotate);
		tile->GetMesh().SetColor(color);
		const Vector3 axes[kAxisCount] = { right, up, normal };
		Gameplay::Of(tile).SetColliderPose(pos, axes);
	}
}

void EnemyBarrierPart::SpawnTiles(Barrier& b) {
	DestroyTiles(b);
	const int count = (std::max)(tileColumns_, 1) * (std::max)(tileRows_, 1);
	for (int i = 0; i < count; ++i) {
		IImGuiEditable* tile = host_->SpawnRigEntity(shellPrefab_, b.center);
		if (tile) {
			// 弾の当たりは式で見る（HitOnSegment）ので、当たり判定の仕組みには出さない
			Gameplay::Of(tile).GetCollider().enabled = false;
		}
		// 出せなかった所も nullptr で数をそろえる（毎フレーム出し直さない）
		b.tiles.push_back(tile);
	}
}

void EnemyBarrierPart::DestroyTiles(Barrier& b) {
	for (IImGuiEditable* tile : b.tiles) {
		if (tile && host_ && host_->IsRigEntityAlive(tile)) {
			host_->DestroyRigEntity(tile);
		}
	}
	b.tiles.clear();
}

bool EnemyBarrierPart::Crosses(const Barrier& b, const Vector3& from, const Vector3& to, float radius, float& outRatio) const {
	const float surface = (std::max)(curveRadius_, kMinCurveRadius);
	const Vector3 start = Subtract(from, b.center);
	const Vector3 d = Subtract(to, from);
	const float a = Dot(d, d);
	const float startDistSq = Dot(start, start);
	const float approach = Dot(start, d);
	// 面の外（自機側）から中へ向かう線分だけ（中から外へは通す）
	if (a < kNearZeroLength * kNearZeroLength || startDistSq <= surface * surface || approach >= 0.0f) {
		return false;
	}
	const float reach = surface + radius;
	float ratio = 0.0f;
	const float c = startDistSq - reach * reach;
	// 太さの分だけ先に触れる。始点でもう触れていれば始点で止まる
	if (c > 0.0f) {
		const float disc = approach * approach - a * c;
		if (disc < 0.0f) {
			return false;
		}
		ratio = (-approach - std::sqrt(disc)) / a;
		if (ratio > 1.0f) {
			return false;
		}
	}
	// 触れた所が、切り出した長方形の中か
	const Vector3 dir = SafeNormalize(Add(start, Scale(d, ratio)), b.forward, kNearZeroLength);
	const float front = Dot(dir, b.forward);
	if (front <= 0.0f) {
		return false;
	}
	float halfYaw = 0.0f;
	float halfPitch = 0.0f;
	GetHalfAngles(halfYaw, halfPitch);
	const float margin = radius / surface;
	const float yaw = std::atan2(Dot(dir, b.right), front);
	const float pitch = std::asin(std::clamp(Dot(dir, b.up), -1.0f, 1.0f));
	if (std::fabs(yaw) > halfYaw + margin || std::fabs(pitch) > halfPitch + margin) {
		return false;
	}
	outRatio = ratio;
	return true;
}

int EnemyBarrierPart::FindFirstCrossed(const Vector3& from, const Vector3& to, float radius, float& outRatio) const {
	int best = -1;
	for (size_t i = 0; i < barriers_.size(); ++i) {
		const Barrier& b = barriers_[i];
		float ratio = 0.0f;
		if (b.broken || b.hp <= 0.0f || b.tiles.empty() || !Crosses(b, from, to, radius, ratio)) {
			continue;
		}
		if (best < 0 || ratio < outRatio) {
			best = static_cast<int>(i);
			outRatio = ratio;
		}
	}
	return best;
}

bool EnemyBarrierPart::FindBlock(const Vector3& from, const Vector3& to, float radius, float* outRatio) const {
	float ratio = 0.0f;
	if (FindFirstCrossed(from, to, radius, ratio) < 0) {
		return false;
	}
	if (outRatio) {
		*outRatio = ratio;
	}
	return true;
}

void EnemyBarrierPart::HitOnSegment(const Vector3& from, const Vector3& to, float radius, int damage, HitKind kind) {
	float ratio = 0.0f;
	const int index = FindFirstCrossed(from, to, radius, ratio);
	if (index < 0) {
		return;
	}
	const float rate = (kind == HitKind::kMelee) ? meleeDamageRate_ : shotDamageRate_;
	barriers_[static_cast<size_t>(index)].hp -= (std::max)(static_cast<float>(damage) * rate, kMinDamage);
	PlayEffectIfAny(guardEffect_, Lerp(from, to, ratio));
	PlaySoundIfAny(guardSound_);
}

void EnemyBarrierPart::HitByBeam(const Vector3& from, const Vector3& to, float radius) {
	for (Barrier& b : barriers_) {
		float ratio = 0.0f;
		if (b.broken || b.beamTimer > 0.0f || b.tiles.empty() || !Crosses(b, from, to, radius, ratio)) {
			continue;
		}
		b.hp -= beamDamage_;
		b.beamTimer = beamInterval_;
		PlayEffectIfAny(guardEffect_, Lerp(from, to, ratio));
	}
}

Vector3 EnemyBarrierPart::ClosestPoint(const Barrier& b, const Vector3& p) const {
	const Vector3 dir = SafeNormalize(Subtract(p, b.center), b.forward, kNearZeroLength);
	float halfYaw = 0.0f;
	float halfPitch = 0.0f;
	GetHalfAngles(halfYaw, halfPitch);
	const float yaw = std::clamp(std::atan2(Dot(dir, b.right), Dot(dir, b.forward)), -halfYaw, halfYaw);
	const float pitch = std::clamp(std::asin(std::clamp(Dot(dir, b.up), -1.0f, 1.0f)), -halfPitch, halfPitch);
	return Add(b.center, Scale(DirectionOnSurface(b, yaw, pitch), (std::max)(curveRadius_, kMinCurveRadius)));
}

void EnemyBarrierPart::HitByBlast(const Vector3& pos, float radius, int damage) {
	for (Barrier& b : barriers_) {
		if (b.broken || b.tiles.empty()) {
			continue;
		}
		const Vector3 off = Subtract(ClosestPoint(b, pos), pos);
		if (Dot(off, off) > radius * radius) {
			continue;
		}
		b.hp -= (std::max)(static_cast<float>(damage) * blastDamageRate_, kMinDamage);
	}
}

void EnemyBarrierPart::HitByMelee(Barrier& b) {
	Collider tileCollider;
	tileCollider.enabled = true;
	tileCollider.shape = ColliderShape::kOBB;
	tileCollider.halfExtents = Scale(TileSize(), kHalf);
	std::unordered_set<const IImGuiEditable*> present;
	host_->ForEachRigPlayerMelee([&](IImGuiEditable* melee) {
		if (!melee) {
			return;
		}
		present.insert(melee);
		if (b.meleeHits.count(melee) > 0) {
			return;
		}
		const Collider& meleeCollider = Gameplay::Of(melee).GetCollider();
		CollisionGeometry::WorldData meleeData;
		if (!meleeCollider.enabled || !CollisionManager::GetWorldData(melee, meleeCollider, meleeData)) {
			return;
		}
		for (IImGuiEditable* tile : b.tiles) {
			CollisionGeometry::WorldData tileData;
			if (!tile || !host_->IsRigEntityAlive(tile) || !CollisionManager::GetWorldData(tile, tileCollider, tileData)) {
				continue;
			}
			if (!CollisionGeometry::TestPair(tileCollider, tileData, meleeCollider, meleeData)) {
				continue;
			}
			b.meleeHits.insert(melee);
			b.hp -= (std::max)(static_cast<float>(meleeDamage_) * meleeDamageRate_, kMinDamage);
			PlayEffectIfAny(guardEffect_, tileData.center);
			PlaySoundIfAny(guardSound_);
			return;
		}
	});
	// 消えた判定は忘れる（同じ番地に次の判定が出ても当たるように）
	std::erase_if(b.meleeHits, [&present](const IImGuiEditable* melee) { return present.count(melee) == 0; });
}

void EnemyBarrierPart::UpdateVolley(Barrier& b, float dt) {
	if (!ball_ || bombCount_ <= 0) {
		return;
	}
	std::erase_if(b.bombs, [this](EnemyBallPart::BallId id) { return !ball_->IsBallAlive(id); });
	if (!b.bombs.empty()) {
		return;
	}
	b.volleyTimer -= dt;
	const Vector3* ownerPos = b.owner->GetEditableTranslate();
	if (b.volleyTimer > 0.0f || !ownerPos) {
		return;
	}
	// 画面の後ろ・遠く（逃げている時）では作らない
	const Vector3 fromCamera = Subtract(*ownerPos, host_->GetRigCameraPos());
	if (Dot(fromCamera, host_->GetRigCameraForward()) <= 0.0f || Length(fromCamera) > attackMaxDistance_) {
		return;
	}
	const Vector3 toPlayer = SafeNormalize(Subtract(host_->GetRigPlayerAimPoint(), *ownerPos), { 0.0f, 0.0f, -1.0f }, kNearZeroLength);
	for (int i = 0; i < bombCount_; ++i) {
		EnemyBallPart::BallLaunchDesc desc;
		desc.owner = b.owner;
		desc.pos = *ownerPos;
		desc.velocity = Scale(toPlayer, bombSpeed_);
		desc.kind = EnemyBallPart::BallKind::kBomb;
		desc.prefab = bombPrefab_;
		desc.reflectAim = EnemyBallPart::ReflectAim::kLaunch;
		desc.scale = bombScale_;
		desc.homingTurnRate = bombTurnRate_;
		desc.shootable = true;
		desc.blastRadius = bombBlastRadius_;
		desc.blastDamage = bombBlastDamage_;
		// 1 個ずつ順に飛ばす。飛び出す時に決まった向きに来るよう、回る分を戻した角度から始める
		desc.orbitSec = orbitSec_ + launchInterval_ * static_cast<float>(i);
		desc.orbitRadius = orbitRadius_;
		desc.orbitSpeed = DegToRad(orbitDegPerSec_);
		desc.orbitAngle = DegToRad(launchStartDeg_ + launchStepDeg_ * static_cast<float>(i)) - desc.orbitSpeed * desc.orbitSec;
		desc.curveTurnRate = bombCurveTurnRate_;
		desc.shotHp = bombHp_;
		// 1 個の爆発で残りが消えないように、ほかの弾の爆風では誘爆させない
		desc.chainable = false;
		const EnemyBallPart::BallId id = ball_->Launch(desc);
		if (id != EnemyBallPart::kInvalidBall) {
			b.bombs.push_back(id);
		}
	}
	b.volleyTimer = volleyInterval_;
}

void EnemyBarrierPart::Clear() {
	for (Barrier& b : barriers_) {
		DestroyTiles(b);
	}
	barriers_.clear();
}

template <class Self, class Visitor>
void EnemyBarrierPart::VisitTuning(Self& self, const Visitor& v) {
	if constexpr (!Visitor::kIsReader) {
		v.Json()["_comment"] = JsonValue(std::string(
			"バリアの敵（31_RailAction.md §7 S4）。enemyPrefab の敵の前に、width × height の横長で敵の方へ曲がった面を張る。"
			"耐久 maxHp。射撃は shotDamageRate・ビームは beamDamage と低く、近接 meleeDamageRate・爆発 blastDamageRate が特攻。"
			"爆弾 bombCount 個を orbitRadius の円で orbitSec 秒回してから、launchInterval 秒おきに 1 個ずつ launchStartDeg から launchStepDeg ずつずらした向きへ飛び出させ、自機の方へ曲げる。bombHp は爆弾の射撃への耐久。Wave の shoot_interval_sec は 0 にする（0 でないと弾も撃つ）"));
	}
	v("enemyPrefab", self.enemyPrefab_);
	v("shellPrefab", self.shellPrefab_);
	v("bombPrefab", self.bombPrefab_);
	v("width", self.width_);
	v("height", self.height_);
	v("frontDistance", self.frontDistance_);
	v("curveRadius", self.curveRadius_);
	v("tileColumns", self.tileColumns_);
	v("tileRows", self.tileRows_);
	v("tileGap", self.tileGap_);
	v("tileThickness", self.tileThickness_);
	v("fullColor", self.fullColor_);
	v("weakColor", self.weakColor_);
	v("maxHp", self.maxHp_);
	v("shotDamageRate", self.shotDamageRate_);
	v("meleeDamageRate", self.meleeDamageRate_);
	v("blastDamageRate", self.blastDamageRate_);
	v("beamDamage", self.beamDamage_);
	v("beamInterval", self.beamInterval_);
	v("guardEffect", self.guardEffect_);
	v("guardSound", self.guardSound_);
	v("breakEffect", self.breakEffect_);
	v("breakSound", self.breakSound_);
	v("bombCount", self.bombCount_);
	v("firstVolleyDelay", self.firstVolleyDelay_);
	v("volleyInterval", self.volleyInterval_);
	v("attackMaxDistance", self.attackMaxDistance_);
	v("orbitSec", self.orbitSec_);
	v("launchInterval", self.launchInterval_);
	v("launchStartDeg", self.launchStartDeg_);
	v("launchStepDeg", self.launchStepDeg_);
	v("orbitRadius", self.orbitRadius_);
	v("orbitDegPerSec", self.orbitDegPerSec_);
	v("bombSpeed", self.bombSpeed_);
	v("bombCurveTurnRate", self.bombCurveTurnRate_);
	v("bombTurnRate", self.bombTurnRate_);
	v("bombHp", self.bombHp_);
	v("bombScale", self.bombScale_);
	v("bombBlastRadius", self.bombBlastRadius_);
	v("bombBlastDamage", self.bombBlastDamage_);
}

bool EnemyBarrierPart::LoadTuning() {
	JsonValue root;
	if (!JsonTuning::LoadFile(kTuningPath, root)) {
		return false;
	}
	VisitTuning(*this, JsonTuning::Reader(root));
	return true;
}

void EnemyBarrierPart::SaveTuning() const {
	JsonValue root = JsonValue::MakeObject();
	VisitTuning(*this, JsonTuning::Writer(root));
	JsonTuning::SaveFile(kTuningPath, root);
}

void EnemyBarrierPart::OnImGui() {
#ifdef _DEBUG
	ImGui::Text("Barriers: %d", static_cast<int>(barriers_.size()));
	for (const Barrier& b : barriers_) {
		ImGui::Text("  HP %.0f / %.0f%s  Bombs %d  Next %.1f s", b.hp, maxHp_, b.broken ? " (broken)" : "",
			static_cast<int>(b.bombs.size()), (std::max)(b.volleyTimer, 0.0f));
	}
	if (ImGui::Button("Repair All##EnemyBarrier")) {
		for (Barrier& b : barriers_) {
			b.hp = maxHp_;
			b.broken = false;
		}
	}
	ImGuiInput::InputString<kTextBufferSize>("Enemy Prefab", enemyPrefab_);
	ImGuiInput::InputString<kTextBufferSize>("Shell Prefab", shellPrefab_);
	ImGuiInput::InputString<kTextBufferSize>("Bomb Prefab", bombPrefab_);
	ImGui::SeparatorText("Shape");
	ImGui::DragFloat("Width", &width_, 0.1f, 0.5f, kImGuiLengthMax, "%.1f m");
	ImGui::DragFloat("Height", &height_, 0.1f, 0.5f, kImGuiLengthMax, "%.1f m");
	ImGui::DragFloat("Front Distance", &frontDistance_, 0.1f, 0.0f, kImGuiLengthMax, "%.1f m");
	ImGui::DragFloat("Curve Radius", &curveRadius_, 0.1f, kMinCurveRadius, kImGuiDistanceMax, "%.1f m");
	ImGui::TextDisabled("小さいほど端が敵の方へ強く曲がる");
	ImGui::SliderInt("Tile Columns", &tileColumns_, 1, kImGuiTileMax);
	ImGui::SliderInt("Tile Rows", &tileRows_, 1, kImGuiTileMax);
	ImGui::DragFloat("Tile Gap", &tileGap_, 0.01f, 0.0f, kImGuiGapMax, "%.2f m");
	ImGui::DragFloat("Tile Thickness", &tileThickness_, 0.01f, 0.01f, kImGuiGapMax, "%.2f m");
	ImGui::ColorEdit4("Full Color", &fullColor_.x);
	ImGui::ColorEdit4("Weak Color", &weakColor_.x);
	ImGui::SeparatorText("Damage");
	ImGui::DragFloat("Max HP", &maxHp_, 1.0f, 1.0f, kImGuiHpMax, "%.0f");
	ImGui::DragFloat("Shot Rate", &shotDamageRate_, 0.01f, 0.0f, kImGuiRateMax, "%.2f x");
	ImGui::DragFloat("Melee Rate", &meleeDamageRate_, 0.05f, 0.0f, kImGuiRateMax, "%.2f x");
	ImGui::DragFloat("Blast Rate", &blastDamageRate_, 0.05f, 0.0f, kImGuiRateMax, "%.2f x");
	ImGui::DragFloat("Beam Damage", &beamDamage_, 0.1f, 0.0f, kImGuiHpMax, "%.1f");
	ImGui::DragFloat("Beam Interval", &beamInterval_, 0.01f, 0.0f, kImGuiTimeMax, "%.2f s");
	ImGuiInput::InputString<kTextBufferSize>("Guard Effect", guardEffect_);
	ImGuiInput::InputString<kTextBufferSize>("Guard Sound", guardSound_);
	ImGuiInput::InputString<kTextBufferSize>("Break Effect", breakEffect_);
	ImGuiInput::InputString<kTextBufferSize>("Break Sound", breakSound_);
	ImGui::SeparatorText("Bombs");
	ImGui::SliderInt("Count", &bombCount_, 0, kImGuiBombMax);
	ImGui::DragFloat("First Volley Delay", &firstVolleyDelay_, 0.05f, 0.0f, kImGuiTimeMax, "%.2f s");
	ImGui::DragFloat("Volley Interval", &volleyInterval_, 0.05f, 0.0f, kImGuiTimeMax, "%.2f s");
	ImGui::DragFloat("Attack Max Distance", &attackMaxDistance_, 0.5f, 0.0f, kImGuiDistanceMax, "%.1f m");
	ImGui::DragFloat("Orbit Sec", &orbitSec_, 0.05f, 0.0f, kImGuiTimeMax, "%.2f s");
	ImGui::DragFloat("Launch Interval", &launchInterval_, 0.01f, 0.0f, kImGuiTimeMax, "%.2f s");
	ImGui::DragFloat("Launch Start", &launchStartDeg_, 1.0f, -kImGuiDegMax, kImGuiDegMax, "%.0f deg");
	ImGui::DragFloat("Launch Step", &launchStepDeg_, 1.0f, -kImGuiDegMax, kImGuiDegMax, "%.0f deg");
	ImGui::TextDisabled("飛び出す向き：右 0・上 90。1 個ごとに Step ずつずれる");
	ImGui::DragFloat("Orbit Radius", &orbitRadius_, 0.05f, 0.0f, kImGuiLengthMax, "%.2f m");
	ImGui::DragFloat("Orbit Speed", &orbitDegPerSec_, 1.0f, -kImGuiDegMax, kImGuiDegMax, "%.0f deg/s");
	ImGui::DragFloat("Bomb Speed", &bombSpeed_, 0.1f, 0.0f, kImGuiSpeedMax, "%.1f m/s");
	ImGui::DragFloat("Bomb Curve Turn Rate", &bombCurveTurnRate_, 0.01f, 0.0f, kImGuiTurnRateMax, "%.2f rad/s");
	ImGui::TextDisabled("小さいほど大きくふくらんで曲がる（0 で自機へまっすぐ）");
	ImGui::DragInt("Bomb HP", &bombHp_, 1.0f, 0, kImGuiDamageMax);
	ImGui::DragFloat("Bomb Turn Rate", &bombTurnRate_, 0.01f, 0.0f, kImGuiTurnRateMax, "%.2f rad/s");
	ImGui::DragFloat("Bomb Scale", &bombScale_, 0.01f, 0.1f, kImGuiScaleMax, "%.2f x");
	ImGui::DragFloat("Shot Blast Radius", &bombBlastRadius_, 0.1f, 0.0f, kImGuiLengthMax, "%.1f m");
	ImGui::DragInt("Shot Blast Damage", &bombBlastDamage_, 1.0f, 0, kImGuiDamageMax);
	if (ImGui::Button("Save##EnemyBarrier")) {
		SaveTuning();
	}
	ImGui::SameLine();
	if (ImGui::Button("Load##EnemyBarrier")) {
		LoadTuning();
	}
#endif
}
