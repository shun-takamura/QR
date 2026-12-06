#include "BossStagePart.h"
#include "MathUtility.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

#include "Camera.h"
#include "IImGuiEditable.h"
#include "Components/Gameplay.h"
#include "Enemy/EnemyController.h"
#include "Enemy/Commands/IEnemyCommand.h"
#include "Enemy/Boss/BossBrainCommand.h"
#include "Json/JsonParser.h"
#include "Json/JsonValue.h"
#include <filesystem>

#ifdef _DEBUG
#include "imgui.h"
#endif

namespace {
	// JSON の配列を Vector3 として読むのに要る要素数
	constexpr size_t kVec3ComponentCount = 3;
	// 闘技場の外とみなす水平の余白 [m]（柱の少し外まで飛んだ弾は見せてから消す）
	constexpr float kArenaOutsideMargin = 5.0f;
	// ボスの向きを求められなかったときのカメラの俯角 [rad]（下向き＋）
	constexpr float kDefaultCamPitch = 0.15f;
	// 3 次ベジェ（バーンスタイン多項式）の二項係数 3
	constexpr float kCubicBezierBinomial = 3.0f;
	// 3 次ベジェの接線（微分）の真ん中の項の係数
	constexpr float kCubicBezierTangentMid = 6.0f;
	// なめらかな補間 3x²−2x³ の x² の係数
	constexpr float kSmoothStepCubicCoeff = 3.0f;
	// 長さ・秒数がこれ以下なら 0 とみなす（0 割りを避ける）
	constexpr float kTinyEpsilon = 1e-4f;
	// 長さ・秒数がこれより小さければ 0 とみなす
	constexpr float kNearZero = 1e-3f;
	// 長さの 2 乗がこれ以下なら 0 とみなす
	constexpr float kSquaredEpsilon = 1e-6f;
	// 3 次ベジェの始点の速さは 3｜P1−P0｜/T なので、速さを合わせるには P1 を 速さ×T÷3 だけ先に置く
	constexpr float kBezierStartSpeedDivisor = 3.0f;
	// 着陸：見る点を自機へ移す速さ（全体の 1/1.2 の時間で移りきる）
	constexpr float kLandingLookBlendSpeed = 1.2f;
	// 着陸：自機の進む向きを取る曲線の位置の上限（終点は接線が 0 になるので手前で取る）
	constexpr float kLandingTangentSampleMax = 0.98f;
	// 着陸：自機がボスの方へ向き始める進み具合（着く前の 3 割）
	constexpr float kLandingTurnToBossStart = 0.7f;
	// 着陸：自機がボスの方へ向ききるまでの進み具合の幅
	constexpr float kLandingTurnToBossSpan = 0.3f;
}

BossStagePart::BossStagePart()  = default;
BossStagePart::~BossStagePart() = default;

void BossStagePart::Initialize(IBossStageHost* host, Camera* camera) {
	host_   = host;
	camera_ = camera;
	LoadArenaGeometry();
	rig_.Initialize(this);
	lootDrops_.Initialize(this);
}

IImGuiEditable* BossStagePart::SpawnRigPiece(const std::string& prefab, const Vector3& pos) {
	return host_ ? host_->SpawnPrefabAt(prefab, pos) : nullptr;
}

void BossStagePart::DestroyRigPiece(IImGuiEditable* entity) {
	if (host_ && entity) {
		host_->DestroyEntity(entity);
	}
}

IImGuiEditable* BossStagePart::SpawnLootPiece(const std::string& prefab, const Vector3& pos) {
	return host_ ? host_->SpawnPrefabAt(prefab, pos) : nullptr;
}

void BossStagePart::DestroyLootPiece(IImGuiEditable* entity) {
	if (host_ && entity) {
		host_->DestroyEntity(entity);
	}
}

bool BossStagePart::GetLootCollectPoint(Vector3& out) const {
	IImGuiEditable* player = host_ ? host_->GetPlayer() : nullptr;
	const Vector3* t = player ? player->GetEditableTranslate() : nullptr;
	if (!t) {
		return false;
	}
	out = *t;
	return true;
}

GameSession* BossStagePart::GetGameSession() const {
	return host_->GetGameSession();
}

void BossStagePart::LoadArenaGeometry() {
	constexpr const char* kPath = "Resources/Json/Tuning/BossArenaGeometry.json";
	if (!std::filesystem::exists(kPath)) {
		return;
	}
	const auto result = JsonParser::ParseFile(kPath);
	if (!result.success) {
		return;
	}
	const JsonValue& root = result.value;
	const JsonValue& c = root["center"];
	if (c.IsArray() && c.Size() >= kVec3ComponentCount) {
		arenaCenter_ = { static_cast<float>(c[0].AsDouble(arenaCenter_.x)),
			static_cast<float>(c[1].AsDouble(arenaCenter_.y)),
			static_cast<float>(c[2].AsDouble(arenaCenter_.z)) };
		groundY_ = arenaCenter_.y;
	}
	arenaYaw_       = static_cast<float>(root["forwardYaw"].AsDouble(arenaYaw_));
	seaY_           = static_cast<float>(root["seaY"].AsDouble(seaY_));
	waterRadius_    = static_cast<float>(root["waterRadius"].AsDouble(waterRadius_));
	arenaRadius_    = static_cast<float>(root["playerRadius"].AsDouble(arenaRadius_));
	camArenaRadius_ = static_cast<float>(root["cameraRadius"].AsDouble(camArenaRadius_));
}

void BossStagePart::Enter() {
	if (bossSpawned_ || !host_) {
		return;
	}

	// ボス本体：アリーナの前（arenaYaw_ の向き）に接地。
	const Vector3 bossPos = GetBossStartPos();
	boss_ = host_->SpawnPrefabAt(bossPrefab_, bossPos);
	if (boss_) {
		// ボスAI：BossAttackCommand を1つ積んだ EnemyController をプログラム的に生成（Wave 非経由）。
		auto ctrl = std::make_unique<EnemyController>();
		std::vector<std::unique_ptr<IEnemyCommand>> cmds;
		auto brain = std::make_unique<BossBrainCommand>(arenaCenter_, arenaRadius_, &rig_);
		brain_ = brain.get();
		cmds.push_back(std::move(brain));
		ctrl->Init(boss_, -1, true, EnemyWaveParams{}, std::move(cmds));
		host_->RegisterEnemyController(std::move(ctrl));
		// 手足（腕は壊せる部位）
		rig_.Spawn(boss_);
	}

	// プレイヤーをボス手前の地上へ配置（レール終端の camera-local 位置から地上へリセット）。
	if (IImGuiEditable* pl = host_->GetPlayer()) {
		if (Vector3* pp = pl->GetEditableTranslate()) {
			*pp = GetPlayerStartPos();
		}
	}

	groundVelocity_ = { 0.0f, 0.0f };
	bossSpawned_    = true;

	// カメラ初期姿勢：プレイヤーからボス方向を向いて開始（フリーモード）。
	camMode_   = BossCamMode::Free;
	snapTimer_ = -1.0f;
	float y, p;
	if (ComputeBossYawPitch(y, p)) { camYaw_ = y; camPitch_ = p; }
	else { camYaw_ = 0.0f; camPitch_ = kDefaultCamPitch; }
}

namespace {
	/// <summary>3 次ベジェの点</summary>
	/// <param name="p">制御点 4 つ</param>
	/// <param name="u">曲線の位置（0〜1）</param>
	/// <returns>曲線上の点</returns>
	Vector3 Bezier3(const Vector3 (&p)[4], float u) {
		const float v = 1.0f - u;
		const float a = v * v * v, b = kCubicBezierBinomial * v * v * u, c = kCubicBezierBinomial * v * u * u, d = u * u * u;
		return { a * p[0].x + b * p[1].x + c * p[2].x + d * p[3].x,
			a * p[0].y + b * p[1].y + c * p[2].y + d * p[3].y,
			a * p[0].z + b * p[1].z + c * p[2].z + d * p[3].z };
	}
	/// <summary>3 次ベジェの接線（u での微分）</summary>
	/// <param name="p">制御点 4 つ</param>
	/// <param name="u">曲線の位置（0〜1）</param>
	/// <returns>接線（正規化しない）</returns>
	Vector3 Bezier3Tangent(const Vector3 (&p)[4], float u) {
		const float v = 1.0f - u;
		const float a = kCubicBezierBinomial * v * v, b = kCubicBezierTangentMid * v * u, c = kCubicBezierBinomial * u * u;
		return { a * (p[1].x - p[0].x) + b * (p[2].x - p[1].x) + c * (p[3].x - p[2].x),
			a * (p[1].y - p[0].y) + b * (p[2].y - p[1].y) + c * (p[3].y - p[2].y),
			a * (p[1].z - p[0].z) + b * (p[2].z - p[1].z) + c * (p[3].z - p[2].z) };
	}
	/// <summary>始めは等速（s'(0)=1＝レールの速さのまま）、終わりは止まる（s'(1)=0）時間の写像</summary>
	/// <param name="t">進み具合（0〜1 に収める）</param>
	/// <returns>写像した値</returns>
	float EaseOutKeepStart(float t) {
		t = std::clamp(t, 0.0f, 1.0f);
		return t + t * t - t * t * t;
	}
	/// <summary>0〜1 のなめらかな補間（3x²−2x³）</summary>
	/// <param name="x">進み具合（0〜1 に収める）</param>
	/// <returns>補間した値</returns>
	float SmoothStep01(float x) {
		x = std::clamp(x, 0.0f, 1.0f);
		return x * x * (kSmoothStepCubicCoeff - 2.0f * x);
	}
	/// <summary>角度を −π〜π に折り返す</summary>
	/// <param name="a">角度 [rad]</param>
	/// <returns>折り返した角度 [rad]</returns>
	float WrapPi(float a) {
		while (a > kPi) a -= kTwoPi;
		while (a < -kPi) a += kTwoPi;
		return a;
	}
}

bool BossStagePart::IsOutsideArena(const Vector3& pos) const {
	if (pos.y < seaY_) {
		return true;
	}
	const float radius = ((camArenaRadius_ > 0.0f) ? camArenaRadius_ : arenaRadius_) + kArenaOutsideMargin;
	const float dx = pos.x - arenaCenter_.x;
	const float dz = pos.z - arenaCenter_.z;
	return dx * dx + dz * dz > radius * radius;
}

Vector3 BossStagePart::GetPlayerStartPos() const {
	return { arenaCenter_.x - std::sin(arenaYaw_) * playerStartBack_, groundY_,
		arenaCenter_.z - std::cos(arenaYaw_) * playerStartBack_ };
}

Vector3 BossStagePart::GetBossStartPos() const {
	return { arenaCenter_.x + std::sin(arenaYaw_) * bossForward_, groundY_ + bossHeight_,
		arenaCenter_.z + std::cos(arenaYaw_) * bossForward_ };
}

void BossStagePart::ComputeStartCamera(Vector3& outEye, float& outYaw, float& outPitch) const {
	// ComputeBossYawPitch と同じ式を、ボスが出る予定の位置で解く
	const Vector3 p = GetPlayerStartPos();
	const Vector3 focus{ p.x, p.y + camFocusHeight_, p.z };
	const Vector3 bPos = GetBossStartPos();
	Vector3 d{ bPos.x - focus.x, bPos.y - focus.y, bPos.z - focus.z };
	const float len = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
	if (len > kTinyEpsilon) { d.x /= len; d.y /= len; d.z /= len; }
	else { d = { 0.0f, 0.0f, 1.0f }; }
	outYaw = std::atan2(d.x, d.z);
	outPitch = std::clamp(-std::asin(std::clamp(d.y, -1.0f, 1.0f)), pitchMin_, pitchMax_);
	const float cp = std::cos(outPitch);
	const Vector3 fwd{ std::sin(outYaw) * cp, -std::sin(outPitch), std::cos(outYaw) * cp };
	outEye = { focus.x - fwd.x * camDistance_, focus.y - fwd.y * camDistance_, focus.z - fwd.z * camDistance_ };
}

void BossStagePart::BeginLanding() {
	if (!camera_ || !host_) {
		return;
	}
	landingActive_ = true;
	landingTouchedDown_ = false;
	landingTouchdownEvent_ = false;
	landingTimer_ = 0.0f;

	// 始点：今のカメラ（レールの終わり）。進む向きは水平にしたカメラの前
	const Vector3 eye0 = camera_->GetTranslate();
	Vector3 fwd = camera_->GetForward();
	fwd.y = 0.0f;
	const float fl = std::sqrt(fwd.x * fwd.x + fwd.z * fwd.z);
	if (fl < kTinyEpsilon) { fwd = { 0.0f, 0.0f, 1.0f }; }
	else { fwd.x /= fl; fwd.z /= fl; }
	landingPlayerYaw_ = std::atan2(fwd.x, fwd.z);

	Vector3 eye1;
	float yaw1 = 0.0f, pitch1 = 0.0f;
	ComputeStartCamera(eye1, yaw1, pitch1);
	const float backX = -std::sin(yaw1), backZ = -std::cos(yaw1);

	// 3 次ベジェの始点の速さ = 3|P1−P0|/T。レールの速さのまま出るように P1 を置く。
	// 終点の手前の制御点は闘技場の後ろ上＝見下ろしながら降りてくる
	const float lead = landingStartSpeed_ * landingDuration_ / kBezierStartSpeedDivisor;
	landingCam_[0] = eye0;
	landingCam_[1] = { eye0.x + fwd.x * lead, eye0.y, eye0.z + fwd.z * lead };
	landingCam_[2] = { eye1.x + backX * landingCamBack_, eye1.y + landingCamLift_, eye1.z + backZ * landingCamBack_ };
	landingCam_[3] = eye1;
	landingLookStart_ = { eye0.x + fwd.x * landingLookAhead_, eye0.y, eye0.z + fwd.z * landingLookAhead_ };
	const Vector3 pEnd = GetPlayerStartPos();
	landingFocusEnd_ = { pEnd.x, pEnd.y + camFocusHeight_, pEnd.z };

	// 自機：今の位置から、上から足場の開始位置へ降りる。自機が着くまでの時間で同じ速さになるように P1 を置く
	Vector3 p0 = pEnd;
	if (IImGuiEditable* pl = host_->GetPlayer()) {
		if (const Vector3* pp = pl->GetEditableTranslate()) {
			p0 = *pp;
		}
	}
	const float playerLead = landingStartSpeed_ * landingDuration_ * landingPlayerRatio_ / kBezierStartSpeedDivisor;
	landingPlayer_[0] = p0;
	landingPlayer_[1] = { p0.x + fwd.x * playerLead, p0.y, p0.z + fwd.z * playerLead };
	landingPlayer_[2] = { pEnd.x + backX * landingPlayerBack_, pEnd.y + landingPlayerLift_, pEnd.z + backZ * landingPlayerBack_ };
	landingPlayer_[3] = pEnd;
}

bool BossStagePart::UpdateLanding(float dt) {
	if (!landingActive_ || !camera_ || !host_) {
		return true;
	}
	landingTimer_ += dt;
	const float t = (landingDuration_ > kNearZero) ? landingTimer_ / landingDuration_ : 1.0f;

	// カメラ：位置は曲線、向きは「進む先」から「自機の体の中心」へ見る点を移す
	const Vector3 eye = Bezier3(landingCam_, EaseOutKeepStart(t));
	const float lookBlend = SmoothStep01(t * kLandingLookBlendSpeed);
	const Vector3 look{
		landingLookStart_.x + (landingFocusEnd_.x - landingLookStart_.x) * lookBlend,
		landingLookStart_.y + (landingFocusEnd_.y - landingLookStart_.y) * lookBlend,
		landingLookStart_.z + (landingFocusEnd_.z - landingLookStart_.z) * lookBlend };
	Vector3 d{ look.x - eye.x, look.y - eye.y, look.z - eye.z };
	const float dl = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
	if (dl > kTinyEpsilon) {
		d.x /= dl; d.y /= dl; d.z /= dl;
		camera_->SetTranslate(eye);
		camera_->SetRotate({ -std::asin(std::clamp(d.y, -1.0f, 1.0f)), std::atan2(d.x, d.z), 0.0f });
	}

	// 自機
	const float tp = (landingPlayerRatio_ > kNearZero) ? t / landingPlayerRatio_ : 1.0f;
	const float sp = EaseOutKeepStart(tp);
	if (IImGuiEditable* pl = host_->GetPlayer()) {
		if (Vector3* pp = pl->GetEditableTranslate()) {
			*pp = Bezier3(landingPlayer_, sp);
		}
	}
	// 向き：進む向き → 着く前の 3 割でボスの方へ
	{
		Vector3 e;
		float yawEnd = 0.0f, pitchEnd = 0.0f;
		ComputeStartCamera(e, yawEnd, pitchEnd);
		const Vector3 tan = Bezier3Tangent(landingPlayer_, (std::min)(sp, kLandingTangentSampleMax));
		const float moveYaw = (tan.x * tan.x + tan.z * tan.z > kSquaredEpsilon) ? std::atan2(tan.x, tan.z) : landingPlayerYaw_;
		const float w = SmoothStep01((tp - kLandingTurnToBossStart) / kLandingTurnToBossSpan);
		landingPlayerYaw_ = moveYaw + WrapPi(yawEnd - moveYaw) * w;
	}
	if (tp >= 1.0f && !landingTouchedDown_) {
		landingTouchedDown_ = true;
		landingTouchdownEvent_ = true;
	}

	if (t >= 1.0f) {
		landingActive_ = false;
		return true;
	}
	return false;
}

bool BossStagePart::ConsumeLandingTouchdown() {
	if (!landingTouchdownEvent_) {
		return false;
	}
	landingTouchdownEvent_ = false;
	return true;
}

void BossStagePart::RefreshRigPose() {
	if (bossSpawned_) {
		rig_.Update(0.0f);
	}
}

void BossStagePart::Update(float worldDt) {
	if (!bossSpawned_ || !host_) {
		return;
	}

	CheckBossDefeated();

	// ボスAI（敵コントローラ）駆動。静止ボスなので stageTimeSec は未使用（0 を渡す）。
	// 倒れたボスを残している間は AI を止める（崩すまでその場で固まる）
	if (!defeatedBoss_) {
		host_->UpdateEnemyControllers(worldDt, host_->GetPlayer(), 0.0f);
	}

	// 手足：本体の動きに付け直し、部位のダメージを本体へ回す。腕が壊れたらひるませて素材を落とす
	rig_.Update(worldDt);
	BossRig::Side brokenSide;
	Vector3 brokenPos;
	while (rig_.PopBrokenArm(brokenSide, brokenPos)) {
		if (brain_) {
			brain_->RequestStagger(partStaggerSeconds_);
		}
		lootDrops_.DropFrom("boss_arm", brokenPos, LootSource::PartBreak);   // リザルトの「部位破壊報酬」
	}
	lootDrops_.Update(worldDt);

	// 部位から回したダメージで本体が倒れることがある。掃除（実体の破棄）の前にもう一度見る
	CheckBossDefeated();
	// 倒れたボスを残している間は掃除しない（HP 0 の本体が破棄されてしまう）。崩す時に CollapseDefeatedBoss が掃除する
	if (!defeatedBoss_) {
		host_->SweepDeadEntities();
	}
}

void BossStagePart::CheckBossDefeated() {
	// 撃破検出：HP が尽きたら参照を切る。実体は defeatedBoss_ に残し、崩す（CollapseDefeatedBoss）まで消さない。
	// 参照を切る前にスコア値をキャプチャしておく
	if (boss_ && Gameplay::Of(boss_).GetHP().IsDead()) {
		bossDefeatedScoreValue_ = Gameplay::Of(boss_).GetScoreValue();
		bossJustDefeated_ = true;
		defeatedBoss_ = boss_;
		boss_ = nullptr;
		brain_ = nullptr;   // 崩す時の SweepDeadEntities でコントローラごと破棄される
	}
}

bool BossStagePart::GetDefeatedBossCenter(Vector3& out) const {
	if (!defeatedBoss_) {
		return false;
	}
	const Vector3* t = defeatedBoss_->GetEditableTranslate();
	if (!t) {
		return false;
	}
	out = *t;
	return true;
}

void BossStagePart::CollapseDefeatedBoss() {
	if (!defeatedBoss_ || !host_) {
		return;
	}
	rig_.BreakAll();              // 手足が外れて落ちる
	defeatedBoss_ = nullptr;
	host_->SweepDeadEntities();   // HP 0 の本体を破棄＋死亡エフェクト（大きな爆発）・爆発音
}

void BossStagePart::ComputeGroundBasis(Vector3& outForward, Vector3& outRight) const {
	// カメラ前方を XZ 平面へ射影して移動基底を作る（forward=奥, right=右）。
	Vector3 fwd{ 0.0f, 0.0f, 1.0f };
	if (camera_) {
		fwd = camera_->GetForward();
	}
	fwd.y = 0.0f;
	float flen = std::sqrt(fwd.x * fwd.x + fwd.z * fwd.z);
	if (flen < kTinyEpsilon) { fwd = { 0.0f, 0.0f, 1.0f }; flen = 1.0f; }
	fwd.x /= flen; fwd.z /= flen;
	outForward = fwd;
	// right = cross(up, forward), up=(0,1,0)
	outRight = { fwd.z, 0.0f, -fwd.x };
}

void BossStagePart::ApplyDashImpulse(const Vector2& moveDelta) {
	// 移動入力方向へ地上速度の初速を上乗せ（入力なしはその場）。以降は UpdatePlayerGroundMovement の
	// 指数減衰で自然に walk 速度へ落ちる＝STG のダッシュ→減速と同じ手触りになる。
	const float mlen = std::sqrt(moveDelta.x * moveDelta.x + moveDelta.y * moveDelta.y);
	if (mlen < kNearZero) {
		return;
	}
	Vector3 fwd, right;
	ComputeGroundBasis(fwd, right);
	const float nx = moveDelta.x / mlen;
	const float ny = moveDelta.y / mlen;
	groundVelocity_.x += (right.x * nx + fwd.x * ny) * dodgeDashSpeed_;
	groundVelocity_.y += (right.z * nx + fwd.z * ny) * dodgeDashSpeed_;
}

void BossStagePart::UpdatePlayerGroundMovement(IImGuiEditable* player, float dt, const Vector2& moveDelta) {
	if (!player || !camera_) {
		return;
	}
	Vector3* tp = player->GetEditableTranslate();
	if (!tp) {
		return;
	}

	Vector3 fwd, right;
	ComputeGroundBasis(fwd, right);

	// 扇状の移動：ボスにエイムが合っている間は、奥＝ボスへ近づく・右＝ボスの周りを右へ回る、の基底にする。
	// 吹き飛び・ガードの後退の間は今までどおりの直線（当たった勢いはまっすぐ見せる）
	const Vector3* bossPos = (boss_ && orbitMoveEnabled_) ? boss_->GetEditableTranslate() : nullptr;
	bool orbit = false;
	if (bossPos && knockbackTimer_ <= 0.0f && guardPushDuration_ <= 0.0f && IsAimingAtBoss()) {
		const float bx = bossPos->x - tp->x;
		const float bz = bossPos->z - tp->z;
		const float bLen = std::sqrt(bx * bx + bz * bz);
		if (bLen >= orbitMinRadius_) {
			orbit = true;
			fwd = { bx / bLen, 0.0f, bz / bLen };
			// right = cross(up, forward), up=(0,1,0)
			right = { fwd.z, 0.0f, -fwd.x };
		}
	}

	// 目標速度（ワールドXZ）＝入力を基底で合成 × 最大速度。指数減衰で慣性。
	float tvx = (right.x * moveDelta.x + fwd.x * moveDelta.y) * playerMoveSpeed_;
	float tvz = (right.z * moveDelta.x + fwd.z * moveDelta.y) * playerMoveSpeed_;
	float smooth = playerSmoothTime_;
	// ノックバック中は入力を無視し、吹き飛ばされた速度を長めの時定数で減速させる
	float hop = 0.0f;
	if (knockbackTimer_ > 0.0f) {
		// 吹き飛びの間だけ放物線で浮かせる（着地で 0 に戻る）
		if (knockbackDuration_ > kTinyEpsilon) {
			const float u = 1.0f - (std::max)(knockbackTimer_, 0.0f) / knockbackDuration_;
			hop = knockbackHop_ * std::sin(kPi * u);
		}
		knockbackTimer_ -= dt;
		tvx = 0.0f;
		tvz = 0.0f;
		smooth = knockbackDecayTime_;
	}
	// ガードの後退中は入力（技の前進も）を止め、決めた距離を ease-out で動かす（速度ではなく位置で進めるので距離が狂わない）
	Vector2 pushStep = { 0.0f, 0.0f };
	if (guardPushDuration_ > 0.0f) {
		const float u0 = (std::min)(guardPushTimer_ / guardPushDuration_, 1.0f);
		guardPushTimer_ += dt;
		const float u1 = (std::min)(guardPushTimer_ / guardPushDuration_, 1.0f);
		const auto easeOut = [](float u) { return 1.0f - (1.0f - u) * (1.0f - u); };
		const float k = easeOut(u1) - easeOut(u0);
		pushStep = { guardPushOffset_.x * k, guardPushOffset_.y * k };
		tvx = 0.0f;
		tvz = 0.0f;
		groundVelocity_ = { 0.0f, 0.0f };
		if (u1 >= 1.0f) {
			guardPushDuration_ = 0.0f;
		}
	}
	const float alpha = (smooth > kTinyEpsilon) ? (1.0f - std::exp(-dt / smooth)) : 1.0f;
	groundVelocity_.x += (tvx - groundVelocity_.x) * alpha;
	groundVelocity_.y += (tvz - groundVelocity_.y) * alpha;

	Vector3 pos = *tp;
	if (orbit) {
		IntegrateOrbitMove(pos, *bossPos, dt);
	} else {
		pos.x += groundVelocity_.x * dt;
		pos.z += groundVelocity_.y * dt;
	}
	pos.x += pushStep.x;
	pos.z += pushStep.y;
	pos.y  = groundY_ + hop;

	// アリーナ円内にクランプ（端で外向き慣性をゼロ化）。
	const float dx = pos.x - arenaCenter_.x;
	const float dz = pos.z - arenaCenter_.z;
	const float d2 = dx * dx + dz * dz;
	if (d2 > arenaRadius_ * arenaRadius_ && d2 > kSquaredEpsilon) {
		const float d = std::sqrt(d2);
		const float s = arenaRadius_ / d;
		pos.x = arenaCenter_.x + dx * s;
		pos.z = arenaCenter_.z + dz * s;
		groundVelocity_ = { 0.0f, 0.0f };
	}

	*tp = pos;
}

void BossStagePart::IntegrateOrbitMove(Vector3& pos, const Vector3& bossPos, float dt) {
	// ボス→自機の向き（外向き）と、それを yaw が増える側へ 90 度回した向き（周り）
	const float rx = pos.x - bossPos.x;
	const float rz = pos.z - bossPos.z;
	const float radius = std::sqrt(rx * rx + rz * rz);
	if (radius < kNearZero) {
		pos.x += groundVelocity_.x * dt;
		pos.z += groundVelocity_.y * dt;
		return;
	}
	const float outX = rx / radius;
	const float outZ = rz / radius;
	const float tanX = outZ;
	const float tanZ = -outX;

	// 速度を 2 つに分ける。外向きは距離を変え、周りの向きは弧の長さ＝角度 × 半径として回す
	const float vOut = groundVelocity_.x * outX + groundVelocity_.y * outZ;
	const float vTan = groundVelocity_.x * tanX + groundVelocity_.y * tanZ;
	const float newRadius = (std::max)(radius + vOut * dt, 0.0f);
	const float dAngle = vTan * dt / radius;

	const float c = std::cos(dAngle);
	const float s = std::sin(dAngle);
	const float newOutX = outX * c + tanX * s;
	const float newOutZ = outZ * c + tanZ * s;
	pos.x = bossPos.x + newOutX * newRadius;
	pos.z = bossPos.z + newOutZ * newRadius;

	// 速度も同じ角度だけ回す（回さないと次のフレームで周りの向きの速度が外向きに化けて、少しずつ離れていく）
	const float newTanX = newOutZ;
	const float newTanZ = -newOutX;
	groundVelocity_ = { vOut * newOutX + vTan * newTanX, vOut * newOutZ + vTan * newTanZ };

	// 外向きの yaw（atan2(x, z)）は dAngle だけ増えた＝自機からボスへの向きも dAngle 回った。カメラも同じだけ回す
	camYaw_ += dAngle;
	snapFromYaw_ += dAngle;
	snapToYaw_ += dAngle;
}

bool BossStagePart::IsAimingAtBoss() const {
	if (!boss_ || !camera_) {
		return false;
	}
	if (camMode_ == BossCamMode::LockOn) {
		return true;
	}
	const Vector3* bp = boss_->GetEditableTranslate();
	if (!bp) {
		return false;
	}
	// 画面中央の視線（カメラの前方）とボスの中心の距離が aimOnBossRadius_ 以内なら乗っている
	const Vector3 eye = camera_->GetTranslate();
	const Vector3 f = camera_->GetForward();
	const Vector3 d{ bp->x - eye.x, bp->y - eye.y, bp->z - eye.z };
	const float along = d.x * f.x + d.y * f.y + d.z * f.z;
	if (along <= 0.0f) {
		return false;
	}
	const float perp2 = (d.x * d.x + d.y * d.y + d.z * d.z) - along * along;
	return perp2 <= aimOnBossRadius_ * aimOnBossRadius_;
}

void BossStagePart::ApplyKnockback(const Vector3& attackerPos, bool heavy) {
	if (!host_) {
		return;
	}
	IImGuiEditable* pl = host_->GetPlayer();
	const Vector3* pp = pl ? pl->GetEditableTranslate() : nullptr;
	if (!pp) {
		return;
	}

	float dx = pp->x - attackerPos.x;
	float dz = pp->z - attackerPos.z;
	float len = std::sqrt(dx * dx + dz * dz);
	if (len < kNearZero) {
		// 真上から等で方向が取れないときはカメラの後ろ向きへ
		Vector3 fwd, right;
		ComputeGroundBasis(fwd, right);
		dx = -fwd.x; dz = -fwd.z;
		len = std::sqrt(dx * dx + dz * dz);
		if (len < kNearZero) {
			return;
		}
	}
	const float speed = heavy ? knockHeavySpeed_ : knockLightSpeed_;
	groundVelocity_ = { dx / len * speed, dz / len * speed };
	knockbackTimer_ = heavy ? knockHeavyTime_ : knockLightTime_;
	knockbackDuration_ = knockbackTimer_;
	knockbackHop_ = heavy ? knockHeavyHop_ : knockLightHop_;
}

void BossStagePart::ApplyGuardPushback(const Vector3& attackerPos, float distance, float duration) {
	if (!host_ || distance <= 0.0f) {
		return;
	}
	IImGuiEditable* pl = host_->GetPlayer();
	const Vector3* pp = pl ? pl->GetEditableTranslate() : nullptr;
	if (!pp) {
		return;
	}

	float dx = pp->x - attackerPos.x;
	float dz = pp->z - attackerPos.z;
	float len = std::sqrt(dx * dx + dz * dz);
	if (len < kNearZero) {
		// 攻撃元と重なって方向が取れないときはカメラの後ろ向きへ
		Vector3 fwd, right;
		ComputeGroundBasis(fwd, right);
		dx = -fwd.x; dz = -fwd.z;
		len = std::sqrt(dx * dx + dz * dz);
		if (len < kNearZero) {
			return;
		}
	}
	guardPushOffset_ = { dx / len * distance, dz / len * distance };
	guardPushTimer_ = 0.0f;
	// 時間 0 は 1 フレームで下がり切る（割り算を避けるため最小値にそろえる）
	guardPushDuration_ = (std::max)(duration, kTinyEpsilon);
	groundVelocity_ = { 0.0f, 0.0f };
}

bool BossStagePart::ComputeBossYawPitch(float& outYaw, float& outPitch) const {
	if (!boss_ || !host_) {
		return false;
	}
	Vector3 pPos{ 0.0f, 0.0f, 0.0f };
	if (IImGuiEditable* pl = host_->GetPlayer()) {
		if (const Vector3* pp = pl->GetEditableTranslate()) {
			pPos = *pp;
		}
	}
	Vector3 bPos{ 0.0f, 0.0f, 0.0f };
	if (const Vector3* bp = boss_->GetEditableTranslate()) {
		bPos = *bp;
	} else {
		return false;
	}
	// 注視基準（プレイヤー体の中心）からボス中心への方向。
	const Vector3 focus{ pPos.x, pPos.y + camFocusHeight_, pPos.z };
	Vector3 d{ bPos.x - focus.x, bPos.y - focus.y, bPos.z - focus.z };
	const float len = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
	if (len < kTinyEpsilon) {
		return false;
	}
	d.x /= len; d.y /= len; d.z /= len;
	outYaw   = std::atan2(d.x, d.z);
	outPitch = -std::asin(std::clamp(d.y, -1.0f, 1.0f));
	return true;
}

void BossStagePart::RequestTargetSnap() {
	float y, p;
	if (!ComputeBossYawPitch(y, p)) { // ボスが無ければ無視
		return;
	}
	snapFromYaw_   = camYaw_;
	snapFromPitch_ = camPitch_;
	// yaw は最短経路になるよう from を基準に補正
	float dy = y - snapFromYaw_;
	while (dy >  kPi) dy -= kTwoPi;
	while (dy < -kPi) dy += kTwoPi;
	snapToYaw_   = snapFromYaw_ + dy;
	snapToPitch_ = p;
	snapTimer_   = 0.0f;
}

void BossStagePart::ToggleCamMode() {
	camMode_ = (camMode_ == BossCamMode::Free) ? BossCamMode::LockOn : BossCamMode::Free;
}

void BossStagePart::SyncYawPitchFromCamera() {
	if (!camera_) {
		return;
	}
	const Vector3& rot = camera_->GetRotate(); // {pitch, yaw, roll}
	camPitch_ = std::clamp(rot.x, pitchMin_, pitchMax_);
	camYaw_   = rot.y;
}

void BossStagePart::UpdateCamera(float dt, float stickX, float stickY, float mouseDx, float mouseDy) {
	if (!camera_ || !host_) {
		return;
	}

	// 生入力→回転量（感度・反転を内部で適用）。スティックは dt スケール、マウスは相対カウント。
	// pitch は俯角（+で下向き）。マウス上移動(GetDeltaY<0)で camPitch を下げる＝上を向く（+mouseDy）。
	const float lookYawDelta   = stickX * lookSensStick_ * dt + mouseDx * lookSensMouse_;
	const float lookPitchDelta = -stickY * lookSensStick_ * dt + mouseDy * lookSensMouse_;

	// 1) 手動ナッジ（フリー/ロックオン共通。ロックオン中もカメラ操作を効かせる）。
	camYaw_  += lookYawDelta;
	camPitch_ = std::clamp(camPitch_ + lookPitchDelta, pitchMin_, pitchMax_);

	// 2) ロックオン：ボス方向へ弱いバネで緩く追従（低ゲイン＝ラグ/低精度）。手動ナッジが上に乗る。
	if (camMode_ == BossCamMode::LockOn) {
		float y, p;
		if (ComputeBossYawPitch(y, p)) {
			float dy = y - camYaw_;
			while (dy >  kPi) dy -= kTwoPi;
			while (dy < -kPi) dy += kTwoPi;
			const float k = std::clamp(lockSpringGain_ * dt, 0.0f, 1.0f);
			camYaw_   += dy * k;
			camPitch_  = std::clamp(camPitch_ + (p - camPitch_) * k, pitchMin_, pitchMax_);
		}
	}

	// 3) 一瞬スナップ（ターゲットカメラ）。進行中は yaw/pitch を上書き。
	if (snapTimer_ >= 0.0f) {
		snapTimer_ += dt;
		float u = (snapDuration_ > kTinyEpsilon) ? (snapTimer_ / snapDuration_) : 1.0f;
		if (u >= 1.0f) { u = 1.0f; }
		const float s = u * u * (kSmoothStepCubicCoeff - 2.0f * u); // smoothstep
		camYaw_   = snapFromYaw_   + (snapToYaw_   - snapFromYaw_)   * s;
		camPitch_ = std::clamp(snapFromPitch_ + (snapToPitch_ - snapFromPitch_) * s, pitchMin_, pitchMax_);
		if (u >= 1.0f) { // 完了：以降はフリー/ロックの現在値として継続
			snapTimer_ = -1.0f;
		}
	}

	// 4) カメラ姿勢：yaw/pitch から forward を作り、プレイヤー focus の背後 camDistance_ に eye を置く。
	const float cp = std::cos(camPitch_);
	const Vector3 forward{ std::sin(camYaw_) * cp, -std::sin(camPitch_), std::cos(camYaw_) * cp };

	Vector3 pPos{ 0.0f, 0.0f, 0.0f };
	if (IImGuiEditable* pl = host_->GetPlayer()) {
		if (const Vector3* pp = pl->GetEditableTranslate()) {
			pPos = *pp;
		}
	}
	const Vector3 focus{ pPos.x, pPos.y + camFocusHeight_, pPos.z };

	// 5) 地面めり込み回避。見上げる（forward.y > 0）と eye は focus より下がるので、
	//    eye が「地面＋余白」を下回る角度ではプレイヤー側へ寄せる。寄せは即時（地面の裏を1フレームも見せない）、
	//    戻しは時定数でなめらかに。
	const float minEyeY = groundY_ + camGroundClearance_;
	float targetDist = camDistance_;
	if (forward.y > kTinyEpsilon) {
		const float fitDist = (focus.y - minEyeY) / forward.y;
		if (fitDist < targetDist) {
			targetDist = (std::max)(fitDist, camMinDistance_);
		}
	}
	// 闘技場の囲い：eye の水平位置が柱の内側（camArenaRadius_）に収まる距離まで寄せる。
	// |p + u·d| = R を d について解く（p = focus − 中心、u = −forward の水平成分）
	if (camArenaRadius_ > 0.0f) {
		const float px = focus.x - arenaCenter_.x;
		const float pz = focus.z - arenaCenter_.z;
		const float ux = -forward.x;
		const float uz = -forward.z;
		const float uu = ux * ux + uz * uz;
		const float pu = px * ux + pz * uz;
		const float pp = px * px + pz * pz;
		const float r2 = camArenaRadius_ * camArenaRadius_;
		if (uu > kSquaredEpsilon && pp < r2) {
			const float fitDist = (-pu + std::sqrt(pu * pu - uu * (pp - r2))) / uu;
			if (fitDist < targetDist) {
				targetDist = (std::max)(fitDist, camMinDistance_);
			}
		}
	}
	if (camEffectiveDistance_ < 0.0f || targetDist < camEffectiveDistance_) {
		camEffectiveDistance_ = targetDist;
	} else {
		const float a = (camDistanceReturnTime_ > kTinyEpsilon) ? (1.0f - std::exp(-dt / camDistanceReturnTime_)) : 1.0f;
		camEffectiveDistance_ += (targetDist - camEffectiveDistance_) * a;
	}

	Vector3 eye{
		focus.x - forward.x * camEffectiveDistance_,
		focus.y - forward.y * camEffectiveDistance_,
		focus.z - forward.z * camEffectiveDistance_ };
	// 最短距離まで寄せても潜る極端な見上げでは高さを持ち上げる
	if (eye.y < minEyeY) {
		eye.y = minEyeY;
	}

	camera_->SetTranslate(eye);
	camera_->SetRotate({ camPitch_, camYaw_, 0.0f });
	camera_->Update();
}

bool BossStagePart::ConsumeBossDefeated() {
	if (!bossJustDefeated_) {
		return false;
	}
	bossJustDefeated_ = false;
	return true;
}

void BossStagePart::Reset() {
	// 手足（tag None の拳・破片も含む）と落とし物は先に消す（ClearBossRuntimeState は Boss タグ等しか消さない）
	rig_.Clear();
	lootDrops_.Clear();
	if (host_) {
		host_->ClearBossRuntimeState();
	}
	landingActive_ = false;
	landingTouchedDown_ = false;
	landingTouchdownEvent_ = false;
	defeatedBoss_ = nullptr;
	boss_        = nullptr;
	brain_       = nullptr;
	bossSpawned_ = false;
	groundVelocity_ = { 0.0f, 0.0f };
	knockbackTimer_ = 0.0f;
	guardPushDuration_ = 0.0f;
}

void BossStagePart::SetBossStandDown(bool standDown) {
	if (brain_) {
		brain_->SetStandDown(standDown);
	}
}

void BossStagePart::OnImGuiTuning(bool& changed) {
#ifdef _DEBUG
	if (ImGui::CollapsingHeader("Boss Battle")) {
		ImGui::Text("Boss: %s", boss_ ? "alive" : (bossSpawned_ ? "dead" : "not spawned"));
		ImGui::Text("Arena (%.0f, %.1f, %.0f)  sea %.1f", arenaCenter_.x, arenaCenter_.y, arenaCenter_.z, seaY_);
		ImGui::TextDisabled("寸法は BossArenaGeometry.json（gen_boss_arena.py が書く）");
		ImGui::DragFloat("Arena Radius", &arenaRadius_, 0.5f, 1.0f, 200.0f, "%.1f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Camera Arena Radius", &camArenaRadius_, 0.5f, 0.0f, 200.0f, "%.1f");
		ImGui::DragFloat("Player Move Speed", &playerMoveSpeed_, 0.2f, 0.0f, 60.0f, "%.1f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Player Smooth (s)", &playerSmoothTime_, 0.005f, 0.0f, 1.0f, "%.3f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Dodge Dash Speed", &dodgeDashSpeed_, 0.5f, 0.0f, 120.0f, "%.1f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::Checkbox("Orbit Move (扇状の移動)", &orbitMoveEnabled_);
		ImGui::SameLine();
		ImGui::TextDisabled(IsAimingAtBoss() ? "[aiming]" : "[-]");
		ImGui::DragFloat("Orbit Min Radius", &orbitMinRadius_, 0.1f, 0.0f, 20.0f, "%.1f");
		ImGui::DragFloat("Aim On Boss Radius", &aimOnBossRadius_, 0.1f, 0.0f, 20.0f, "%.1f");

		ImGui::SeparatorText("Parts (手足・部位破壊)");
		ImGui::DragFloat("Part Stagger (s)", &partStaggerSeconds_, 0.05f, 0.0f, 10.0f, "%.2f");
		rig_.OnImGui();

		ImGui::SeparatorText("Landing (谷の出口 → 闘技場)");
		ImGui::Text("Landing: %s  %.2f / %.2f s", landingActive_ ? "active" : "-", landingTimer_, landingDuration_);
		ImGui::DragFloat("Landing Duration (s)", &landingDuration_, 0.1f, 1.0f, 30.0f, "%.1f");
		ImGui::DragFloat("Player Ratio", &landingPlayerRatio_, 0.01f, 0.3f, 1.0f, "%.2f");
		ImGui::DragFloat("Start Speed (m/s)", &landingStartSpeed_, 0.5f, 0.0f, 100.0f, "%.1f");
		ImGui::DragFloat("Cam Lift (m)", &landingCamLift_, 0.5f, -50.0f, 200.0f, "%.1f");
		ImGui::DragFloat("Cam Back (m)", &landingCamBack_, 0.5f, -100.0f, 300.0f, "%.1f");
		ImGui::DragFloat("Player Lift (m)", &landingPlayerLift_, 0.5f, -20.0f, 100.0f, "%.1f");
		ImGui::DragFloat("Player Back (m)", &landingPlayerBack_, 0.5f, -50.0f, 150.0f, "%.1f");
		ImGui::DragFloat("Look Ahead (m)", &landingLookAhead_, 1.0f, 10.0f, 500.0f, "%.0f");

		ImGui::SeparatorText("Knockback");
		ImGui::DragFloat("Light Speed (bullet)", &knockLightSpeed_, 0.5f, 0.0f, 80.0f, "%.1f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Light Time (bullet)", &knockLightTime_, 0.01f, 0.0f, 2.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Light Hop (bullet)", &knockLightHop_, 0.05f, 0.0f, 10.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Heavy Speed (melee)", &knockHeavySpeed_, 0.5f, 0.0f, 80.0f, "%.1f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Heavy Time (melee)", &knockHeavyTime_, 0.01f, 0.0f, 2.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Heavy Hop (melee)", &knockHeavyHop_, 0.05f, 0.0f, 10.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Decay Time", &knockbackDecayTime_, 0.01f, 0.01f, 2.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}

		ImGui::SeparatorText("Camera");
		ImGui::Text("Mode: %s", (camMode_ == BossCamMode::LockOn) ? "LockOn" : "Free");
		ImGui::TextDisabled("L1/中ボタン 短押し=ターゲット / 長押し=Free⇔LockOn");
		ImGui::DragFloat("Look Sens (Stick)", &lookSensStick_, 0.05f, 0.0f, 10.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Look Sens (Mouse)", &lookSensMouse_, 0.0002f, 0.0f, 0.05f, "%.4f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat2("Pitch Clamp (min/max)", &pitchMin_, 0.01f, -1.5f, 1.5f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Cam Distance", &camDistance_, 0.2f, 1.0f, 80.0f, "%.1f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Focus Height", &camFocusHeight_, 0.1f, 0.0f, 20.0f, "%.1f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Ground Clearance", &camGroundClearance_, 0.05f, 0.0f, 5.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Min Distance", &camMinDistance_, 0.1f, 0.5f, 20.0f, "%.1f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Distance Return (s)", &camDistanceReturnTime_, 0.01f, 0.0f, 2.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::Text("Effective Distance: %.2f", camEffectiveDistance_);
		ImGui::DragFloat("Lock Spring Gain", &lockSpringGain_, 0.05f, 0.1f, 20.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Snap Duration (s)", &snapDuration_, 0.01f, 0.0f, 2.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
	}
#else
	(void)changed;
#endif
}
