#include "StageStartPart.h"

#include "StageStart/CatapultFacility.h"
#include "StageStart/LaunchChecklist.h"
#include "StageStart/LaunchControlBoard.h"
#include "StageStart/LaunchCable.h"
#include "StageStart/CatapultLaunch.h"
#include "StageStart/LaunchTachometer.h"
#include "StageStart/MechThrusters.h"
#include "StageStart/CatapultLightning.h"
#include "StageStart/StageStartSkip.h"
#include "AttractMode.h"
#include "Cockpit/CockpitModel.h"
#include "Cockpit/CockpitLighting.h"
#include "Camera.h"
#include "Game.h"
#include "PostEffect.h"
#include "RadialBlurEffect.h"
#include "TextRenderer.h"
#include "ModelManager.h"
#include "AnimatedModelInstance.h"
#include "AnimatedObject3DInstance.h"
#include "Primitive/PrimitiveMesh.h"   // AnimatedObject3DInstance の暗黙のデストラクタが PrimitiveMesh の完全型を要る
#include "Object3DManager.h"
#include "TextureManager.h"
#include "AssetLocator.h"
#include "LightManager.h"
#include "MathUtility.h"
#include "InputAction.h"
#include "InputManager.h"
#include "Config/GameActions.h"
#include "Json/JsonValue.h"
#include "Json/JsonVector.h"
#include "Profiling/LoadProfiler.h"
#include "SoundManager.h"
#include "EnumNameTable.h"
#include <algorithm>
#include <cmath>
#include <iterator>

#ifdef _DEBUG
#include "imgui.h"
#endif

namespace {
	// smoothstep（3u² − 2u³）の 2 乗の項の係数
	constexpr float kSmoothStepSquareCoef = 3.0f;
	// smoothstep（3u² − 2u³）の 3 乗の項の係数
	constexpr float kSmoothStepCubeCoef = 2.0f;
	// 受け渡しが無いときの外の光の倍率
	constexpr float kFallbackSunScale = 0.2f;
	// 受け渡しが無いときの縦の画角 [度]
	constexpr float kFallbackFovYDegrees = 60.0f;
	// 受け渡しが無いときの太陽の向き
	constexpr Vector3 kFallbackSunDirection = { -0.191f, -0.815f, -0.547f };
	// 受け渡しが無いときの太陽の色
	constexpr Vector4 kFallbackSunColor = { 1.0f, 0.96f, 0.9f, 1.0f };
	// 受け渡しが無いときの太陽の強さ
	constexpr float kFallbackSunIntensity = 0.2f;
	// 長さの下限 [m]（0 で割らないように）
	constexpr float kMinLength = 1e-3f;
	// 受け渡された降りる速さがこれ以下なら既定の速さを使う [m/秒]
	constexpr float kMinDescentSpeed = 0.1f;
	// 減速の長さがこれ以下なら減速しない [秒]
	constexpr float kMinBrakeSeconds = 1e-4f;
	// 表示を出し切った状態にするための十分先の時刻 [秒]
	constexpr float kFullyShownTime = 10.0f;
	// 画面の大きさが分からないときの縦横比の横
	constexpr float kFallbackAspectWidth = 16.0f;
	// 画面の大きさが分からないときの縦横比の縦
	constexpr float kFallbackAspectHeight = 9.0f;
	// 速さの下限 [m/秒]（0 で割らないように）
	constexpr float kMinSpeed = 1e-3f;
	// 時間の長さの下限 [秒]（これ以下ならすぐ終わったものとして扱う）
	constexpr float kMinSeconds = 1e-3f;
	// 三人称の注視点の遅れがこれ以下なら遅らせない [秒]
	constexpr float kMinTargetLagSeconds = 1e-4f;
	// モデルが無いときの背中の高さ [m]
	constexpr float kFallbackBackHeight = 12.0f;
	// Debug で始める所の選択肢の数
	constexpr int kDebugStartCount = 3;

	// HUB から IBL が来なかったときの縦穴の IBL（HubTemple と同じ）
	constexpr const char* kFallbackIblPath = "Resources/Cubemaps/hub_temple_ibl.dds";
	// 自機の新モデル（rig_player_mech.py --body-clips で書き出して cook。共有ノート player_model_export.md）
	constexpr const char* kMechDir = "Resources/Models/Player/PlayerModel";
	constexpr const char* kMechFile = "PlayerModel.mesh";
	// 機体確認の間は直立（Stand）→ 発進でエンジンを吹かすと前傾へ（Ignite、1 回）→ 前傾の保持（Catapult）。
	// 1 回きりのクリップの最後のコマは次のクリップの最初のコマと同じ姿勢なので、フェードなしでつなぐ
	constexpr const char* kMechStandClip = "Resources/Models/Player/PlayerModel/PlayerModel_Stand.anim";
	constexpr const char* kMechIgniteClip = "Resources/Models/Player/PlayerModel/PlayerModel_Ignite.anim";
	constexpr const char* kMechCatapultClip = "Resources/Models/Player/PlayerModel/PlayerModel_Catapult.anim";
	// 射出口でのけり出し（0.9 秒：0.15 秒で沈む → 0.45 秒にけり出す → 最後のコマは飛ぶ姿勢）
	constexpr const char* kMechLaunchClip = "Resources/Models/Player/PlayerModel/PlayerModel_Launch.anim";

	/// <summary>機体の姿勢 1 つ分のクリップ</summary>
	struct MechPoseClip {
		const char* path; // クリップのパス
		bool loop;        // くり返すか
	};
	// 姿勢ごとのクリップ（添字 = StageStartPart::MechPose の値：Stand / Ignite / Catapult / Launch）
	constexpr MechPoseClip kMechPoseClips[] = {
		{ kMechStandClip, true },
		{ kMechIgniteClip, false },
		{ kMechCatapultClip, true },
		{ kMechLaunchClip, false },
	};

	/// <summary>0〜1 に切ってから smoothstep をかける</summary>
	/// <param name="u">入力</param>
	/// <returns>0〜1 のなめらかな値</returns>
	float SmoothStep01(float u) {
		u = std::clamp(u, 0.0f, 1.0f);
		return u * u * (kSmoothStepSquareCoef - kSmoothStepCubeCoef * u);
	}

	/// <summary>a から b へ t で線形補間する</summary>
	/// <param name="a">t = 0 の値</param>
	/// <param name="b">t = 1 の値</param>
	/// <param name="t">補間の割合</param>
	/// <returns>補間した値</returns>
	Vector3 LerpVector3(const Vector3& a, const Vector3& b, float t) {
		return { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t };
	}

	constexpr const char* kDebugStartNames[] = { "cloudTop", "descent", "inspection" };

	// 演出の SE（Game.cpp の LoadGameSounds で読み込んだ名前。今は手元の音で仮置き、音源を用意したら名前の先を差し替える）
	// リフトが床に着いた時
	constexpr const char* kSeLiftArrive = "se_shockwave";
	// 機体確認の項目が 1 つ CLEAR になった時
	constexpr const char* kSeChecklistItemClear = "se_ui_decide";
	// 機体確認の項目がすべて CLEAR になった時
	constexpr const char* kSeChecklistAllClear = "se_just_dodge";
	// 射出レールに電気が通り始めた時と、射出口まで通り切った時
	constexpr const char* kSeRailPower = "se_player_thunder_charge";
	// カタパルトが撃ち出した時
	constexpr const char* kSeLaunch = "se_special";

	/// <summary>SE を 1 回鳴らす（読み込まれていない名前なら何もしない）</summary>
	/// <param name="name">鳴らす音の名前</param>
	void PlayStageStartSe(const char* name) {
		SoundManager::GetInstance()->Play2DSound(name);
	}

	// 機体確認の項目の名前（添字 = 項目の番号）
	constexpr const char* kInspectionStepNames[] = { "Checking", "PowerUp", "Ready" };
	// 状態の名前（添字 = StageStartPart::State の値）
	constexpr const char* kStateNames[] = { "Descent", "Inspection", "Launch", "WhiteOut", "CloudTop", "Finished" };
	static_assert(std::size(kStateNames) == static_cast<std::size_t>(StageStartPart::State::Finished) + 1, "kStateNames が State と合っていない");

	/// <summary>機体確認の項目の名前を返す（ImGui の表示用）</summary>
	/// <param name="step">項目の番号 0〜2</param>
	/// <returns>名前。範囲外なら空文字</returns>
	const char* InspectionStepName(int step) {
		return EnumNameTable::ToName(kInspectionStepNames, step);
	}

	/// <summary>状態の名前を返す（ImGui の表示用）</summary>
	/// <param name="state">状態</param>
	/// <returns>名前。知らない値なら空文字</returns>
	const char* StateName(StageStartPart::State state) {
		return EnumNameTable::ToName(kStateNames, state);
	}
}

// 調整値は Initialize より前に読まれる（StagePlayScene::LoadTuningFromJson）ので、部品の器はここで作る
StageStartPart::StageStartPart()
	: facility_(std::make_unique<CatapultFacility>()),
	  cockpit_(std::make_unique<CockpitModel>()),
	  cockpitLighting_(std::make_unique<CockpitLighting>()),
	  checklist_(std::make_unique<LaunchChecklist>()),
	  board_(std::make_unique<LaunchControlBoard>()),
	  cable_(std::make_unique<LaunchCable>()),
	  launch_(std::make_unique<CatapultLaunch>()),
	  tachometer_(std::make_unique<LaunchTachometer>()),
	  thrusters_(std::make_unique<MechThrusters>()),
	  lightning_(std::make_unique<CatapultLightning>()),
	  skip_(std::make_unique<StageStartSkip>()) {
}
StageStartPart::~StageStartPart() = default;

void StageStartPart::Initialize(IStageStartHost* host, Camera* camera, Object3DManager* object3DManager, DirectXCore* dxCore,
	SkinningComputeManager* skinningComputeManager, SRVManager* srvManager) {
	host_ = host;
	camera_ = camera;
	object3DManager_ = object3DManager;
	// 区間 StageStart/* は差し替えの重さの内訳（16 番 F7。profile.log の scene_phase 行）
	auto* lp = LoadProfiler::GetInstance();
	lp->BeginPhase("StageStart/Geometry");
	geometry_.Load();
	lp->EndPhase("StageStart/Geometry");

	lp->BeginPhase("StageStart/Facility");
	facility_->Initialize(object3DManager, dxCore, geometry_);
	facility_->SetOrigin(origin_);
	lp->EndPhase("StageStart/Facility");
	lp->BeginPhase("StageStart/Cockpit");
	cockpit_->Initialize(object3DManager, dxCore);
	cockpit_->SetHatchOpenRatio(0.0f);   // 閉じ切り（外は全天周のモニターに映っている扱い）
	lp->EndPhase("StageStart/Cockpit");
	lp->BeginPhase("StageStart/Board");
	board_->Initialize(object3DManager, dxCore, srvManager);
	lp->EndPhase("StageStart/Board");
	lp->BeginPhase("StageStart/CableTachoLightning");
	cable_->Initialize();
	tachometer_->Initialize(object3DManager, dxCore, srvManager);
	launch_->SetExitTravel(geometry_.catapultTunnelEndZ);
	launch_->Reset();
	lightning_->Initialize(geometry_);
	checklist_->Reset();
	lp->EndPhase("StageStart/CableTachoLightning");
	// 三人称の機体は InitializeMech（StagePlay が後回しの段で呼ぶ。一人称の降下では映らない）
	(void)skinningComputeManager;
	// カタパルトの IBL（gen_catapult.py --ibl）。配布物では pack の中にしか無いので AssetLocator で確かめる
	if (!catapultIblPath_.empty() && !AssetLocator::GetInstance()->Exists(catapultIblPath_)) {
		catapultIblPath_.clear();
	}
	// 降下の途中（天井を抜けたとき）で読むとカクつくので、ここで読んでおく
	if (!catapultIblPath_.empty()) {
		TextureManager::GetInstance()->LoadTexture(catapultIblPath_);
	}
	if (!catapultReadyIblPath_.empty() && !AssetLocator::GetInstance()->Exists(catapultReadyIblPath_)) {
		catapultReadyIblPath_.clear();
	}
	if (!catapultReadyIblPath_.empty()) {
		TextureManager::GetInstance()->LoadTexture(catapultReadyIblPath_);
	}
	active_ = false;
	// ここまでで閉じていない時間（IBL の読み込みなど）は StagePlay/StageStart との差
	state_ = State::Finished;
}

void StageStartPart::InitializeMech(Object3DManager* object3DManager, SkinningComputeManager* skinningComputeManager,
	DirectXCore* dxCore, SRVManager* srvManager) {
	if (mech_) {
		return;
	}
	// 三人称の機体。クリップが複数あるので既定のアニメは付かない → 今の姿勢（Begin* が決めた mechPose_）を差す
	if (!AssetLocator::GetInstance()->Exists(std::string(kMechDir) + "/" + kMechFile)) {
		return;
	}
	mechModel_ = std::make_unique<AnimatedModelInstance>();
	mechModel_->Initialize(ModelManager::GetInstance()->GetModelCore(), kMechDir, kMechFile);
	mech_ = std::make_unique<AnimatedObject3DInstance>();
	mech_->Initialize(object3DManager, skinningComputeManager, dxCore, srvManager, mechModel_.get(), "StageStartMech");
	PlayMechPose(mechPose_);
	mech_->SetVisible(active_ && view_ == View::ThirdPerson);
}

void StageStartPart::Finalize() {
	glare_ = 0.0f;
	if (auto* blur = Game::GetPostEffect()->radialBlur) {
		blur->SetEnabled(false);
		blur->SetDepthThreshold(0.0f);
	}
	thrusters_->StopAll();
	ReleaseLights();
	// 板のモデルは共有。確認パネルが発光を戻すので、タコメーターを先に片付ける
	tachometer_->Finalize();
	board_->Finalize();
	active_ = false;
}

void StageStartPart::AcquireLights() {
	if (lightsHeld_) {
		return;
	}
	facility_->AcquireLights();
	cockpitLighting_->Initialize();
	lightsHeld_ = true;
}

void StageStartPart::ReleaseLights() {
	if (!lightsHeld_) {
		return;
	}
	// 共有のマテリアル（コクピットの発光・六角形、液晶の UV）も元に戻す
	cockpitLighting_->Finalize(cockpit_.get());
	facility_->Finalize();
	lightsHeld_ = false;
}

StageStartHandoff StageStartPart::MakeDefaultHandoff() const {
	// HUB の降下が一定の速さになった後と同じ見え方（灯り・六角形はコクピットの起動の後、外の光は縦穴の中）
	StageStartHandoff h;
	h.shaftPhase = 0.0f;
	h.descentSpeed = defaultDescentSpeed_;
	h.cockpitLightLevel = 1.0f;
	h.revealAmount = 1.0f;
	h.sunScale = kFallbackSunScale;
	h.eyeOffset = CockpitModel::GetSeatedEye();
	h.eyeYaw = 0.0f;
	h.eyePitch = 0.0f;
	h.fovY = DegToRad(kFallbackFovYDegrees);
	h.sunDirection = kFallbackSunDirection;
	h.sunColor = kFallbackSunColor;
	h.sunIntensity = kFallbackSunIntensity;
	h.iblPath = kFallbackIblPath;
	return h;
}

void StageStartPart::BeginDescent(const StageStartHandoff& handoff) {
	handoff_ = handoff;
	if (handoff_.iblPath.empty()) {
		handoff_.iblPath = kFallbackIblPath;
	}
	active_ = true;
	AcquireLights();
	// ステージのフォグ（StageEnvironment）は閉じた施設に合わない。終わったら RestoreStageEnvironment で戻る
	if (object3DManager_) {
		object3DManager_->DisableFog();
	}
	view_ = View::FirstPerson;
	lcdScroll_ = 0.0f;
	mechTravel_ = 0.0f;
	smoothedTargetValid_ = false;
	PlayMechPose(MechPose::Stand);
	arrived_ = false;
	currentIblPath_.clear();
	facility_->ResetLaunchState();
	checklist_->Reset();
	launch_->Reset();
	lightning_->Reset();
	skip_->Reset();
	skipFadeTime_ = -1.0f;
	skipJumped_ = false;

	// 始めの高さ：カタパルトの縦穴の枠（下の端 y = base + H·k）でも、リフトの上面が枠の境目から shaftPhase 上にある所。
	// HUB と同じ位相なので、切れ目で壁の板と光の帯の見え方がずれない
	const float unitH = (std::max)(geometry_.shaftUnitHeight, kMinLength);
	const float phase = std::clamp(handoff_.shaftPhase, 0.0f, unitH);
	startLiftY_ = geometry_.catapultShaftBaseY + unitH * static_cast<float>((std::max)(startUnitsAboveShaftBase_, 0)) + phase;

	// 一定の速さで降り、最後の brakeDistance で smoothstep の形に減速して床（y=0）で止まる
	cruiseSpeed_ = handoff_.descentSpeed > kMinDescentSpeed ? handoff_.descentSpeed : defaultDescentSpeed_;
	brakeDistance_ = std::clamp(brakeDistanceTuning_, 0.0f, startLiftY_);
	cruiseSeconds_ = (startLiftY_ - brakeDistance_) / cruiseSpeed_;
	brakeSeconds_ = 2.0f * brakeDistance_ / cruiseSpeed_;   // 速さ v·(1 − smoothstep(u)) の積分 = v·T/2

	Enter(State::Descent);
	UpdateDescent(0.0f);
}

void StageStartPart::BeginFromCloudTop() {
	active_ = true;
	AcquireLights();
	view_ = View::ThirdPerson;
	Enter(State::CloudTop);
}

void StageStartPart::BeginInspection(const StageStartHandoff& handoff) {
	BeginDescent(handoff);
	facility_->SetLiftY(0.0f);
	arrived_ = true;
	Enter(State::Inspection);
}

void StageStartPart::Enter(State state) {
	state_ = state;
	stateTime_ = 0.0f;
	if (state == State::Inspection) {
		checklist_->Reset();
		checklistClearedCount_ = 0;
		inspectionStep_ = InspectionStep::Checking;
		inspectionStepTime_ = 0.0f;
		// ケーブルは降りている間は出さず、カタパルトに着いたらつながった状態で出す（降りてくる機体に壁から届くのは不自然）。
		// 形は次の Update で、そのフレームの機体のボーンの位置から作る
		cable_->Reconnect();
		// 機体確認のやり直し（Restart Inspection）でも始めの構えへ
		launch_->Reset();
		lightning_->Reset();
		mechTravel_ = 0.0f;
		if (mechPose_ != MechPose::Stand) {
			PlayMechPose(MechPose::Stand);
		}
	}
	if (state == State::Launch) {
		// 出力が 100% になった（デバッグの Next State でも来る）：カタパルトが撃ち出す
		if (launch_->GetPhase() != CatapultLaunch::Phase::Launching) {
			launch_->BeginLaunch();
		}
		exitCrossTime_ = -1.0f;
		// 前傾は SPACE を押し始めたときに始めている。まだなら（デバッグ）ここで
		if (mechPose_ == MechPose::Stand) {
			PlayMechPose(MechPose::Ignite);
		}
		camera_->Shake(launch_->GetLaunchShakeIntensity(), launch_->GetLaunchShakeSeconds());
		PlayStageStartSe(kSeLaunch);
	}
}

void StageStartPart::PlayMechPose(MechPose pose) {
	mechPose_ = pose;
	if (!mech_) {
		return;
	}
	static_assert(std::size(kMechPoseClips) == static_cast<std::size_t>(MechPose::Launch) + 1, "kMechPoseClips が MechPose と合っていない");
	const std::size_t index = static_cast<std::size_t>(pose);
	if (index >= std::size(kMechPoseClips)) {
		return;
	}
	const MechPoseClip& clip = kMechPoseClips[index];
	mech_->PlayAnimation(clip.path, 0.0f);
	mech_->SetLoop(clip.loop);
}

void StageStartPart::UpdateMechPose(float deltaTime) {
	if (!mech_) {
		return;
	}
	mech_->Update(deltaTime);
	// Ignite は最後のコマで止まる（IsPlaying が false）→ 前傾の保持へ
	if (mechPose_ == MechPose::Ignite && !mech_->IsPlaying()) {
		PlayMechPose(MechPose::Catapult);
	}
}

void StageStartPart::Finish() {
	Enter(State::Finished);
	active_ = false;
	if (mech_) {
		mech_->SetVisible(false);
	}
	thrusters_->StopAll();
	glare_ = 0.0f;
	if (auto* blur = Game::GetPostEffect()->radialBlur) {
		blur->SetEnabled(false);
		blur->SetDepthThreshold(0.0f);
	}
	// 演出の灯りを返してから、ステージの環境へ戻す
	ReleaseLights();
	if (host_) {
		host_->RestoreStageEnvironment();
	}
	currentIblPath_.clear();
}

float StageStartPart::DescentDistanceAt(float time) const {
	if (time <= cruiseSeconds_) {
		return cruiseSpeed_ * time;
	}
	const float cruise = startLiftY_ - brakeDistance_;
	if (brakeSeconds_ <= kMinBrakeSeconds) {
		return startLiftY_;
	}
	const float u = std::clamp((time - cruiseSeconds_) / brakeSeconds_, 0.0f, 1.0f);
	// ∫(1 − (3u² − 2u³)) = u − u³ + u⁴/2
	return cruise + cruiseSpeed_ * brakeSeconds_ * (u - u * u * u + 0.5f * u * u * u * u);
}

void StageStartPart::UpdateDescent(float deltaTime) {
	(void)deltaTime;
	const float liftY = (std::max)(startLiftY_ - DescentDistanceAt(stateTime_), 0.0f);
	facility_->SetLiftY(liftY);
	if (!arrived_ && stateTime_ >= cruiseSeconds_ + brakeSeconds_) {
		arrived_ = true;
		camera_->Shake(arriveShakeIntensity_, arriveShakeSeconds_);
		PlayStageStartSe(kSeLiftArrive);
	}
	if (arrived_ && stateTime_ >= cruiseSeconds_ + brakeSeconds_ + settleSeconds_) {
		Enter(State::Inspection);
	}
}

void StageStartPart::UpdateInspection(InputManager* input, float deltaTime) {
	const AttractMode* attractMode = AttractMode::GetInstance();
	const bool attract = attractMode->IsEnabled();
	// デモモードの三人称の周：カタパルトに着いたら視点を切り替えてから機体確認を進める（降下 → 切り替え → 機体確認）
	float attractCheckStart = boardAppearDelay_;
	if (attract && attractMode->IsThirdPersonLap()) {
		if (view_ == View::FirstPerson && stateTime_ >= attractViewSwitchDelay_) {
			view_ = View::ThirdPerson;
			smoothedTargetValid_ = false;
		}
		attractCheckStart = attractViewSwitchDelay_ + boardAppearDelay_;
	}
	inspectionStepTime_ += deltaTime;
	switch (inspectionStep_) {
	case InspectionStep::Checking:
		// 表示板が出てから受け付ける
		checklist_->Update(stateTime_ >= boardAppearDelay_ ? input : nullptr, deltaTime, attract && stateTime_ >= attractCheckStart);
		// 項目が CLEAR になった音。最後の 1 つは「全部 CLEAR」の音だけ鳴らす（同じフレームに重ねない）
		{
			const int cleared = checklist_->ClearedCount();
			if (cleared > checklistClearedCount_) {
				PlayStageStartSe(checklist_->IsAllClear() ? kSeChecklistAllClear : kSeChecklistItemClear);
			}
			checklistClearedCount_ = cleared;
		}
		if (checklist_->IsAllClear() && !holdChecking_) {
			// 液晶はすぐ LAUNCH READY、ネオンは一度消えて機体の位置から射出口へ緑で点け直す
			facility_->BeginReadySequence();
			inspectionStep_ = InspectionStep::PowerUp;
			inspectionStepTime_ = 0.0f;
			// カタパルトの充電はネオンの点け直しと同時に始める（点き切ってから充電すると待ちが長かった。2026-10-19 実機）。
			// 充電の秒が点け直しより短ければ、ネオンが端まで行った所で CHARGED になる
			launch_->BeginCharge();
			powerUpStartTime_ = stateTime_;
			// 射出レールに電気が通り始める
			PlayStageStartSe(kSeRailPower);
		}
		break;
	case InspectionStep::PowerUp:
		checklist_->Update(nullptr, deltaTime, false);
		facility_->AdvanceReadySequence(deltaTime);
		launch_->Update(deltaTime, false);
		if (facility_->IsLaunchReady()) {
			// 射出口まで点き切った：充電が済んでいれば SPACE を受け付ける
			inspectionStep_ = InspectionStep::Ready;
			inspectionStepTime_ = 0.0f;
			// 射出口まで電気が通り切った
			PlayStageStartSe(kSeRailPower);
		}
		break;
	case InspectionStep::Ready: {
		checklist_->Update(nullptr, deltaTime, false);
		// SPACE はスラスターの出力：押している間タコメーターが上がり、離すと下がる。100% で射出（2026-10-19 ユーザー決定）
		InputActionMap* actions = input ? input->GetActionMap() : nullptr;
		const bool held = (actions && actions->IsPressed(static_cast<int>(Action::Launch)))
			|| (attract && launch_->IsCharged() && launch_->GetPhaseTime() >= attractLaunchWait_);
		launch_->Update(deltaTime, held);
		// カタパルトの充電が済んだら前傾へ（2026-10-19 ユーザー：SPACE を待たずに構える）
		if (launch_->IsCharged() && mechPose_ == MechPose::Stand) {
			PlayMechPose(MechPose::Ignite);
		}
		if (launch_->IsThrustFull()) {
			Enter(State::Launch);
		}
		break;
	}
	}
}

void StageStartPart::UpdateBoard(float deltaTime, const Vector2& screenSize) {
	LaunchControlBoard::Status status = LaunchControlBoard::Status::Checking;
	float appear = -1.0f;
	if (state_ == State::Inspection) {
		appear = stateTime_ - boardAppearDelay_;
		switch (inspectionStep_) {
		case InspectionStep::Checking: status = LaunchControlBoard::Status::Checking; break;
		case InspectionStep::PowerUp:  status = LaunchControlBoard::Status::PowerUp;  break;
		case InspectionStep::Ready:
			status = launch_->IsCharged() ? LaunchControlBoard::Status::Ready : LaunchControlBoard::Status::Charging;
			break;
		}
	} else if (state_ == State::Launch) {
		// 発進の間も出しておく（給電ケーブルの PURGE を見せる）
		appear = kFullyShownTime;
		status = LaunchControlBoard::Status::Launch;
	}
	const bool charging = state_ == State::Inspection && inspectionStep_ == InspectionStep::Ready;
	const float statusTime = state_ == State::Launch ? stateTime_ : charging ? launch_->GetPhaseTime() : inspectionStepTime_;
	board_->SetState(checklist_.get(), status, statusTime, appear, !cable_->IsAttached());
	// タコメーター：ネオンの点け直し（充電）が始まったら出る（ネオンが点き切って充電が済むまで STANDBY、済んだら HOLD [SPACE]）
	{
		float tachoAppear = -1.0f;
		LaunchTachometer::Mode mode = LaunchTachometer::Mode::Standby;
		const bool poweringUp = state_ == State::Inspection && inspectionStep_ == InspectionStep::PowerUp;
		if (charging || poweringUp) {
			tachoAppear = stateTime_ - powerUpStartTime_;
			mode = charging && launch_->IsCharged() ? LaunchTachometer::Mode::Ready : LaunchTachometer::Mode::Standby;
		} else if (state_ == State::Launch) {
			tachoAppear = kFullyShownTime;
			mode = LaunchTachometer::Mode::Launch;
		}
		tachometer_->SetState(launch_->GetThrust(), launch_->GetRpm(), launch_->GetMaxRpm(), launch_->GetRedZone(), mode,
			launch_->GetPhaseTime(), tachoAppear);
	}
	const Vector3 liftOrigin = facility_->ToWorld({ 0.0f, facility_->GetLiftY(), 0.0f });
	// 三人称のパネルはカメラの始めの構え（前進 0）から見た画面の位置に置く（発進で向きが変わっても動かない）
	const Vector3 eye = { liftOrigin.x + thirdPersonEye_.x, liftOrigin.y + thirdPersonEye_.y, liftOrigin.z + thirdPersonEye_.z };
	const Vector3 target = { liftOrigin.x + thirdPersonTarget_.x, liftOrigin.y + thirdPersonTarget_.y,
		liftOrigin.z + thirdPersonTarget_.z };
	const float aspect = screenSize.y > 1.0f ? screenSize.x / screenSize.y : kFallbackAspectWidth / kFallbackAspectHeight;
	board_->Update(deltaTime, { liftOrigin.x, liftOrigin.y, liftOrigin.z + MechTravel() }, eye, target,
		DegToRad(thirdPersonFovDegrees_), aspect);
	tachometer_->Update(deltaTime, { liftOrigin.x, liftOrigin.y, liftOrigin.z + MechTravel() }, eye, target,
		DegToRad(thirdPersonFovDegrees_), aspect);
}

float StageStartPart::ClampTravel() const {
	return (std::min)(MechTravel(), (std::max)(geometry_.catapultTunnelEndZ - clampStopBeforeExit_, 0.0f));
}

void StageStartPart::UpdateLightning(float deltaTime) {
	CatapultLightning::Drive drive;
	if (state_ == State::Inspection) {
		drive.sweeping = inspectionStep_ == InspectionStep::PowerUp;
		drive.sweepFrontZ = facility_->GetSweepFrontZ();
		drive.charged = inspectionStep_ == InspectionStep::Ready;
		drive.thrust = launch_->GetThrust();
	} else if (state_ == State::Launch) {
		// 射出口を出た後も続け、機体が通り過ぎた所から収まっていく。足元の雷は固定台がレールの終わりで止まるまで
		drive.launching = true;
		drive.clampRunning = MechTravel() < geometry_.catapultTunnelEndZ - clampStopBeforeExit_;
	}
	drive.clampTravel = ClampTravel();
	lightning_->SetOrigin(facility_->ToWorld({ 0.0f, facility_->GetLiftY(), 0.0f }));
	lightning_->Update(deltaTime, drive);
}

void StageStartPart::UpdateThrusters() {
	using Size = MechThrusters::Size;
	MechThrusters::Sizes sizes = MechThrusters::All(Size::Off);
	// 一人称では噴かさない（背中の噴射が目の位置に入り込む。ケーブルと同じ理由）
	if (view_ == View::ThirdPerson && mech_) {
		if (state_ == State::Inspection) {
			if (inspectionStep_ == InspectionStep::Ready) {
				// 射出の SPACE：出力に合わせて小 → 中 → 大（押していなくても小）
				sizes = thrusters_->FromThrust(launch_->GetThrust());
			} else {
				// 機体確認のスラスター（W A S D）：ポイント制で組み合わせる。押していなければニュートラル（中）
				sizes = thrusters_->FromMove(checklist_->IsThrusterHeld(LaunchChecklist::kThrusterUp),
					checklist_->IsThrusterHeld(LaunchChecklist::kThrusterLeft), checklist_->IsThrusterHeld(LaunchChecklist::kThrusterDown),
					checklist_->IsThrusterHeld(LaunchChecklist::kThrusterRight));
			}
		} else if (state_ == State::Launch || state_ == State::WhiteOut) {
			sizes = MechThrusters::All(Size::Large);
		}
	}
	thrusters_->Update(mech_.get(), sizes);
}

float StageStartPart::SpeedFactor() const {
	if (state_ != State::Launch) {
		return 0.0f;
	}
	const float maxSpeed = launch_->GetMaxSpeed();
	float factor = maxSpeed > kMinSpeed ? SmoothStep01(launch_->GetSpeed() / maxSpeed) : 0.0f;
	// 射出口を抜けたら、白が引くのと同じ時間で線形に戻す（2026-10-19 ユーザー）
	if (exitCrossTime_ >= 0.0f) {
		const float u = glareAdaptSeconds_ > kMinSeconds ? (stateTime_ - exitCrossTime_) / glareAdaptSeconds_ : 1.0f;
		factor *= 1.0f - std::clamp(u, 0.0f, 1.0f);
	}
	return factor;
}

void StageStartPart::ApplyRadialBlur() {
	auto* blur = Game::GetPostEffect()->radialBlur;
	if (!blur) {
		return;
	}
	const bool use = view_ == View::FirstPerson || radialBlurThirdPerson_;
	const float width = use ? radialBlurMax_ * SpeedFactor() : 0.0f;
	blur->SetEnabled(width > 0.0f);
	blur->SetCenter(0.5f, 0.5f);
	blur->SetBlurWidth(width);
	// 一人称はコクピットの内装・表示板（目の近く）にかけない：その距離より手前の深度の画素はぼかさない
	const float threshold = view_ == View::FirstPerson
		? RadialBlurEffect::DepthAtDistance(radialBlurMaskDistance_, camera_->GetNearClip(), camera_->GetFarClip()) : 0.0f;
	blur->SetDepthThreshold(threshold);
}

void StageStartPart::UpdateGlare() {
	glare_ = 0.0f;
	if (state_ != State::Launch) {
		return;
	}
	// 目（三人称は機体の目の高さの所）が射出口を抜けた時刻。画角・ブラーを戻すのにも使う
	const float eyeZ = MechTravel() + handoff_.eyeOffset.z;
	const float toExit = geometry_.catapultTunnelEndZ - eyeZ;
	if (toExit <= 0.0f && exitCrossTime_ < 0.0f) {
		exitCrossTime_ = stateTime_;
	}
	if (view_ != View::FirstPerson) {
		return;
	}
	if (exitCrossTime_ < 0.0f) {
		// 射出口に近づくほど白っぽく
		const float u = glareDistance_ > kMinLength ? 1.0f - toExit / glareDistance_ : 1.0f;
		glare_ = glareMax_ * SmoothStep01(u);
	} else {
		// 抜けたら目が慣れるように引いていく
		const float u = glareAdaptSeconds_ > kMinSeconds ? (stateTime_ - exitCrossTime_) / glareAdaptSeconds_ : 1.0f;
		glare_ = glareMax_ * (1.0f - SmoothStep01(u));
	}
}

void StageStartPart::DrawScreenOverlay(float screenWidth, float screenHeight) {
	TextRenderer* tr = TextRenderer::GetInstance();
	if (!tr->IsInitialized()) {
		return;
	}
	if (active_ && glare_ > 0.0f) {
		tr->DrawRect({ 0.0f, 0.0f }, { screenWidth, screenHeight }, { 1.0f, 1.0f, 1.0f, glare_ });
	}
	// スキップの案内（右上。白フェードを始めたら消す）。デモモードでも「スキップできる」ことを見せるため出す
	// （長押しの判定はデモ中は止めたまま＝Update）
	if (active_ && skipFadeTime_ < 0.0f && (state_ == State::Descent || state_ == State::Inspection)) {
		skip_->Draw(screenWidth);
	}
	const float white = SkipWhiteAlpha();
	if (white > 0.0f) {
		tr->DrawRect({ 0.0f, 0.0f }, { screenWidth, screenHeight }, { 1.0f, 1.0f, 1.0f, white });
	}
}

float StageStartPart::SkipWhiteAlpha() const {
	if (skipFadeTime_ < 0.0f) {
		return 0.0f;
	}
	const float t = skipFadeTime_;
	if (t < skipFadeIn_) {
		return SmoothStep01(skipFadeIn_ > kMinSeconds ? t / skipFadeIn_ : 1.0f);
	}
	if (t < skipFadeIn_ + skipFadeHold_) {
		return 1.0f;
	}
	return 1.0f - SmoothStep01(skipFadeOut_ > kMinSeconds ? (t - skipFadeIn_ - skipFadeHold_) / skipFadeOut_ : 1.0f);
}

void StageStartPart::UpdateOverlay(float deltaTime) {
	if (skipFadeTime_ < 0.0f) {
		return;
	}
	skipFadeTime_ += deltaTime;
	// 白で覆い切ったら雲の上へ
	if (!skipJumped_ && skipFadeTime_ >= skipFadeIn_) {
		skipJumped_ = true;
		if (active_) {
			JumpToCloudTop();
		}
	}
	if (skipFadeTime_ >= skipFadeIn_ + skipFadeHold_ + skipFadeOut_) {
		skipFadeTime_ = -1.0f;
	}
}

void StageStartPart::JumpToCloudTop() {
	// 演出の物を止めて雲の上へ（次の Update でカタパルトを片付け、白が開くとレールの上の雲の上の場面）
	thrusters_->StopAll();
	lightning_->Reset();
	glare_ = 0.0f;
	Enter(State::CloudTop);
}

bool StageStartPart::ArePanelsHidden() const {
	// 三人称のパネルはカタパルトに据え付けてあるので、射出が始まったら消す（走る機体と重ならないように）
	if (view_ != View::ThirdPerson) {
		return false;
	}
	return (state_ == State::Launch && stateTime_ >= launchPanelHideDelay_) || state_ == State::WhiteOut || state_ == State::CloudTop;
}

void StageStartPart::Update(InputManager* input, float deltaTime, const Vector2& screenSize) {
	if (!active_) {
		return;
	}
	stateTime_ += deltaTime;
	InputActionMap* actions = input ? input->GetActionMap() : nullptr;
	// 操作の案内（スキップ・表示板・タコメーター）は最後に使った機器のキーを出す
	skip_->SetActionMap(actions);
	board_->SetActionMap(actions);
	tachometer_->SetActionMap(actions);

	// スキップ：降下と機体確認の間、LSHIFT の長押しで白フェード → 雲の上（UpdateOverlay で飛ぶ）
	if (skipFadeTime_ < 0.0f && (state_ == State::Descent || state_ == State::Inspection) && !AttractMode::GetInstance()->IsEnabled()) {
		if (skip_->Update(deltaTime, actions && actions->IsPressed(static_cast<int>(Action::SkipIntro)))) {
			skipFadeTime_ = 0.0f;
			skipJumped_ = false;
		}
	}

	switch (state_) {
	case State::Descent:
		UpdateDescent(deltaTime);
		break;
	case State::Inspection:
		UpdateInspection(input, deltaTime);
		break;
	case State::Launch:
		// カタパルトで加速し、前進量で機体・固定台・一人称の目が前へ出る。途中（7 割）で給電ケーブルをパージ
		launch_->Update(deltaTime, true);
		mechTravel_ = launch_->GetTravel();
		if (launch_->ShouldPurgeCable() && cable_->IsAttached()) {
			cable_->Purge();
		}
		// 射出口に着く瞬間に脚を伸ばしてけり出す（最初のコマは前傾と同じ姿勢なのでフェードなし）
		if (mechPose_ != MechPose::Launch && launch_->GetTimeSinceExit() >= -kickLeadSeconds_) {
			PlayMechPose(MechPose::Launch);
		}
		// 射出口を出ても少し飛び続けて見送る（三人称は機体とケーブル、一人称は空へ飛び出す所）
		if (launch_->GetTimeSinceExit() >= (view_ == View::FirstPerson ? firstPersonAfterExitSeconds_ : thirdPersonAfterExitSeconds_)) {
			Enter(State::WhiteOut);
		}
		break;
	case State::WhiteOut:   // F5：パッと切り替える区切り
		Enter(State::CloudTop);
		break;
	case State::CloudTop:
		// カタパルトを片付けてステージの環境へ戻し、雲の上の場面（レールの上で回り込むカメラ・羽根の展開）を始める（F6）
		Finish();
		if (host_) {
			host_->BeginCloudTop();
		}
		return;
	case State::Finished:
		return;
	}

	// 一人称 ↔ 三人称。降りている間は一人称のまま（HUB からの続き）
	if (state_ != State::Descent && actions && actions->IsTriggered(static_cast<int>(Action::ViewToggle))) {
		view_ = (view_ == View::FirstPerson) ? View::ThirdPerson : View::FirstPerson;
		smoothedTargetValid_ = false;   // 切り替えは瞬時（遅れの続きから追わない）
	}

	lcdScroll_ += lcdScrollSpeed_ * deltaTime;
	ApplyCamera(deltaTime);
}

void StageStartPart::LateUpdate(float deltaTime, const Vector2& screenSize) {
	if (!active_) {
		return;
	}
	{
		const Vector3 liftOrigin = facility_->ToWorld({ 0.0f, facility_->GetLiftY(), 0.0f });
		cockpit_->SetPosition({ liftOrigin.x, liftOrigin.y, liftOrigin.z + MechTravel() });
		cockpit_->Update();
	}
	ApplyLighting(screenSize);
	UpdateMechPose(deltaTime);
	UpdateThrusters();
	UpdateLightning(deltaTime);
	UpdateGlare();
	ApplyRadialBlur();
	// 機体の姿勢（ボーン）が決まってから
	if (state_ != State::Descent) {
		const Vector3 attach = CableAttachWorld();
		const Vector3 restAttach = { attach.x, attach.y, attach.z - MechTravel() };
		// 外れたケーブルを三人称のカメラの目の前に横切らせる
		const Vector3 liftOrigin = facility_->ToWorld({ 0.0f, facility_->GetLiftY(), 0.0f });
		cable_->SetSweepTarget({ liftOrigin.x + thirdPersonEye_.x, liftOrigin.y + thirdPersonEye_.y, liftOrigin.z + thirdPersonEye_.z });
		cable_->Update(deltaTime, CableAnchorWorld(), attach, restAttach, facility_->ToWorld({ 0.0f, 0.0f, 0.0f }).y);
	}
	UpdateBoard(deltaTime, screenSize);
}

void StageStartPart::ApplyCamera(float deltaTime) {
	// liftOrigin＝リフトの上面の中心（カタパルトに固定）、mechOrigin＝機体の原点（発進で前へ走る）
	const float travel = MechTravel();
	const Vector3 liftOrigin = facility_->ToWorld({ 0.0f, facility_->GetLiftY(), 0.0f });
	const Vector3 mechOrigin = { liftOrigin.x, liftOrigin.y, liftOrigin.z + travel };
	// 固定台はレールの終わりで止まる（機体だけがけり出して飛んでいく）
	facility_->SetClampTravel(ClampTravel());
	// 機体が射出口へ近づくほど射出口の光を弱める（ブルームのにじみに機体が埋もれないように）
	{
		const float toExit = geometry_.catapultTunnelEndZ - travel;
		const float nearness = exitDimDistance_ > kMinLength ? 1.0f - toExit / exitDimDistance_ : (toExit <= 0.0f ? 1.0f : 0.0f);
		facility_->SetExitLightLevel(1.0f + (exitDimNear_ - 1.0f) * SmoothStep01(nearness));
	}
	camera_->SetNearClip(nearClip_);
	if (view_ == View::FirstPerson) {
		const Vector3& e = handoff_.eyeOffset;
		// 射出の速さに合わせて画角を広げる（射出口が迫ってくる感じ）
		camera_->SetFovY(handoff_.fovY + DegToRad(fovKickDegrees_) * SpeedFactor());
		camera_->SetTranslate({ mechOrigin.x + e.x, mechOrigin.y + e.y, mechOrigin.z + e.z });
		camera_->SetRotate({ handoff_.eyePitch, handoff_.eyeYaw, 0.0f });
	} else {
		const Vector3 eye = { liftOrigin.x + thirdPersonEye_.x, liftOrigin.y + thirdPersonEye_.y, liftOrigin.z + thirdPersonEye_.z };
		const Vector3 offset = ThirdPersonTargetAt(travel);
		const Vector3 target = { mechOrigin.x + offset.x, mechOrigin.y + offset.y, mechOrigin.z + offset.z };
		if (!smoothedTargetValid_ || thirdPersonTargetLag_ <= kMinTargetLagSeconds) {
			smoothedTarget_ = target;
			smoothedTargetValid_ = true;
		} else {
			const float k = 1.0f - std::exp(-deltaTime / thirdPersonTargetLag_);
			smoothedTarget_ = { smoothedTarget_.x + (target.x - smoothedTarget_.x) * k,
				smoothedTarget_.y + (target.y - smoothedTarget_.y) * k,
				smoothedTarget_.z + (target.z - smoothedTarget_.z) * k };
		}
		const Vector3 d = { smoothedTarget_.x - eye.x, smoothedTarget_.y - eye.y, smoothedTarget_.z - eye.z };
		// yaw 0 が +Z、pitch は正が下向き（HubScene のカメラと同じ）
		const float yaw = std::atan2(d.x, d.z);
		const float pitch = -std::atan2(d.y, std::sqrt(d.x * d.x + d.z * d.z));
		camera_->SetFovY(DegToRad(thirdPersonFovDegrees_));
		camera_->SetTranslate(eye);
		camera_->SetRotate({ pitch, yaw, 0.0f });
	}
	// 機体の原点＝リフトの上面の中心＋前へ走った分（HubMech と同じ置き方）。正面は +Z
	if (mech_) {
		mech_->SetTranslate(mechOrigin);
		mech_->SetRotate({ 0.0f, 0.0f, 0.0f });
		mech_->SetScale({ mechScale_, mechScale_, mechScale_ });
		mech_->SetVisible(view_ == View::ThirdPerson);
	}
	if (host_) {
		host_->SetPlayerHidden(true);
	}
}

Vector3 StageStartPart::CableAnchorWorld() const {
	return facility_->ToWorld(geometry_.cableAnchors[std::clamp(cable_->GetAnchorIndex(), 0, 1)]);
}

Vector3 StageStartPart::CableAttachWorld() const {
	const Vector3 liftOrigin = facility_->ToWorld({ 0.0f, facility_->GetLiftY(), 0.0f });
	const Vector3& o = cable_->GetAttachOffset();
	// 機体は +Z を向いて回さないので、ずらしはワールドの向きのまま足す
	Vector3 bone = { liftOrigin.x, liftOrigin.y + kFallbackBackHeight, liftOrigin.z + MechTravel() };   // モデルが無いときの背中の高さ
	if (mech_) {
		const Matrix4x4 m = mech_->GetJointWorldMatrix(cable_->GetAttachBone());
		bone = { m.m[3][0], m.m[3][1], m.m[3][2] };
	}
	return { bone.x + o.x, bone.y + o.y, bone.z + o.z };
}

Vector3 StageStartPart::ThirdPersonTargetAt(float travel) const {
	// 機体（原点＝前へ走った分）がカメラの z を通る所が真横のキー
	const float pass = (std::max)(thirdPersonEye_.z, 0.0f);
	if (travel <= pass) {
		const float u = pass > kMinLength ? travel / pass : 1.0f;
		return LerpVector3(thirdPersonTarget_, thirdPersonPassTarget_, SmoothStep01(u));
	}
	const float u = thirdPersonFarDistance_ > kMinLength ? (travel - pass) / thirdPersonFarDistance_ : 1.0f;
	return LerpVector3(thirdPersonPassTarget_, thirdPersonFarTarget_, SmoothStep01(u));
}

bool StageStartPart::DrawsCloudsThroughExit() const {
	return active_ && cloudsThroughExit_ && facility_->IsExitOpenToSky();
}

Vector3 StageStartPart::GetSkyViewOffset() const {
	const Vector3 exit = facility_->ToWorld({ 0.0f, 0.0f, geometry_.catapultTunnelEndZ });
	return { skyAnchor_.x + skyAnchorOffset_.x - exit.x, skyAnchor_.y + skyAnchorOffset_.y - exit.y,
		skyAnchor_.z + skyAnchorOffset_.z - exit.z };
}

void StageStartPart::ApplyLighting(const Vector2& screenSize) {
	const float liftY = facility_->GetLiftY();
	// 縦穴の付け根（カタパルトの天井）より下へ降りるほど外の光を弱める
	const float ceiling = (std::max)(geometry_.catapultCeilingY, kMinLength);
	const float hall = std::clamp((ceiling - liftY) / ceiling, 0.0f, 1.0f);
	if (auto* lm = LightManager::GetInstance(); lm && lm->GetDirectionalLightData()) {
		lm->SetDirectionalLightDirection(handoff_.sunDirection);
		lm->SetDirectionalLightColor(handoff_.sunColor);
		lm->SetDirectionalLightIntensity(handoff_.sunIntensity * (1.0f + (hallSunScale_ - 1.0f) * hall));
	}
	// 目がカタパルトの天井より下へ出たら IBL をカタパルトのものへ（縦穴の中は HUB と同じ IBL で切れ目をそろえる）
	const float eyeY = liftY + handoff_.eyeOffset.y;
	const bool inHall = eyeY < geometry_.catapultCeilingY && !catapultIblPath_.empty();
	// 射出口までネオンが緑に点き切ったら緑の IBL（2 枚は明るさの倍率が同じなので跳ねない）
	const std::string& hallIbl = (facility_->IsLaunchReady() && !catapultReadyIblPath_.empty()) ? catapultReadyIblPath_ : catapultIblPath_;
	SetEnvironmentTexture(inHall ? hallIbl : handoff_.iblPath);

	facility_->Update(state_ == State::Descent && !arrived_ ? lampLevelInShaft_ : 1.0f, lcdScroll_);

	// コクピットの灯り（一人称のときだけ。三人称では内装を描かない）
	const Vector3 sign = { cockpitSignColor_.x, cockpitSignColor_.y, cockpitSignColor_.z };
	if (view_ == View::FirstPerson) {
		cockpitLighting_->Apply(*cockpit_, handoff_.cockpitLightLevel, handoff_.revealAmount, screenSize, sign);
	} else {
		cockpitLighting_->Apply(*cockpit_, 0.0f, 0.0f, screenSize, sign);
	}
}

void StageStartPart::SetEnvironmentTexture(const std::string& path) {
	if (path.empty() || path == currentIblPath_ || !object3DManager_) {
		return;
	}
	// SetEnvironmentTexture は読み込まないので先に読む（読み込み済みなら何もしない）
	TextureManager::GetInstance()->LoadTexture(path);
	object3DManager_->SetEnvironmentTexture(path);
	currentIblPath_ = path;
}

void StageStartPart::Draw(DirectXCore* dxCore) {
	if (!active_) {
		return;
	}
	facility_->Draw(dxCore);
	if (view_ == View::FirstPerson) {
		cockpit_->Draw(dxCore);
		// 宙に浮く表示板・タコメーターは半透明なので最後に
		board_->Draw(dxCore, true);
		tachometer_->Draw(dxCore, true);
		// ケーブルは描かない：機体の後ろなので見えないうえ、SPACE で前傾すると背中の付け根が目の位置に入り込み、
		// 差し込み口（暗いグレー）が画面を覆ってちらついた（2026-10-19 実機）
		// 雷（加算・半透明）は最後に
		lightning_->Draw(camera_);
	} else {
		// カタパルトに立てたパネル（半透明）。機体のスキニングはルートシグネチャを替えるので、その前に描く
		if (!ArePanelsHidden()) {
			board_->Draw(dxCore, false);
			tachometer_->Draw(dxCore, false);
		}
		// スキニングの CS とルートシグネチャの切り替えは Draw の中でする。最後に描く
		if (mech_) {
			mech_->Draw(dxCore);
		}
		// ケーブル（PrimitivePipeline に切り替えるので最後に）
		if (state_ != State::Descent) {
			cable_->Draw(camera_);
		}
		// 雷（加算・半透明）は最後に
		lightning_->Draw(camera_);
	}
}

void StageStartPart::RenderBoardTexture(ID3D12GraphicsCommandList* commandList) {
	if (!active_) {
		return;
	}
	board_->RenderBoardTexture(commandList);
	tachometer_->RenderMeterTexture(commandList);
}

bool StageStartPart::HasBloom() const {
	return active_;
}

void StageStartPart::DrawBloom(DirectXCore* dxCore) {
	if (!active_) {
		return;
	}
	facility_->DrawBloom(dxCore, 1.0f);
	if (view_ == View::FirstPerson && cockpitLighting_->HasBloom()) {
		cockpit_->DrawBloom(dxCore, cockpitLighting_->GetBloomScale(), cockpitLighting_->IsRevealing());
	}
	lightning_->DrawBloom();
	if (!ArePanelsHidden()) {
		board_->DrawBloom(dxCore, view_ == View::FirstPerson);
		tachometer_->DrawBloom(dxCore, view_ == View::FirstPerson);
	}
}

void StageStartPart::LoadTuning(const JsonValue& node) {
	if (!node.IsObject()) {
		return;
	}
	auto read = [&node](const char* key, float& value) {
		value = static_cast<float>(node[key].AsDouble(value));
	};
	origin_ = ReadVector3(node["origin"], origin_);
	startUnitsAboveShaftBase_ = static_cast<int>(node["startUnitsAboveShaftBase"].AsDouble(startUnitsAboveShaftBase_));
	read("brakeDistance", brakeDistanceTuning_);
	read("defaultDescentSpeed", defaultDescentSpeed_);
	read("arriveShakeIntensity", arriveShakeIntensity_);
	read("arriveShakeSeconds", arriveShakeSeconds_);
	read("settleSeconds", settleSeconds_);
	read("hallSunScale", hallSunScale_);
	read("lampLevelInShaft", lampLevelInShaft_);
	catapultIblPath_ = node["catapultIblPath"].AsString(catapultIblPath_);
	catapultReadyIblPath_ = node["catapultReadyIblPath"].AsString(catapultReadyIblPath_);
	read("boardAppearDelay", boardAppearDelay_);
	read("attractLaunchWait", attractLaunchWait_);
	read("attractViewSwitchDelay", attractViewSwitchDelay_);
	read("launchPanelHideDelay", launchPanelHideDelay_);
	read("kickLeadSeconds", kickLeadSeconds_);
	read("clampStopBeforeExit", clampStopBeforeExit_);
	read("firstPersonAfterExitSeconds", firstPersonAfterExitSeconds_);
	read("thirdPersonAfterExitSeconds", thirdPersonAfterExitSeconds_);
	read("fovKickDegrees", fovKickDegrees_);
	read("radialBlurMax", radialBlurMax_);
	radialBlurThirdPerson_ = node["radialBlurThirdPerson"].AsBool(radialBlurThirdPerson_);
	read("radialBlurMaskDistance", radialBlurMaskDistance_);
	read("glareDistance", glareDistance_);
	read("glareMax", glareMax_);
	read("glareAdaptSeconds", glareAdaptSeconds_);
	read("skipFadeIn", skipFadeIn_);
	read("skipFadeHold", skipFadeHold_);
	read("skipFadeOut", skipFadeOut_);
	read("nearClip", nearClip_);
	Vector3 sign = { cockpitSignColor_.x, cockpitSignColor_.y, cockpitSignColor_.z };
	sign = ReadVector3(node["cockpitSignColor"], sign);
	cockpitSignColor_ = { sign.x, sign.y, sign.z, 1.0f };
	read("lcdScrollSpeed", lcdScrollSpeed_);
	thirdPersonEye_ = ReadVector3(node["thirdPersonEye"], thirdPersonEye_);
	thirdPersonTarget_ = ReadVector3(node["thirdPersonTarget"], thirdPersonTarget_);
	thirdPersonPassTarget_ = ReadVector3(node["thirdPersonPassTarget"], thirdPersonPassTarget_);
	thirdPersonFarTarget_ = ReadVector3(node["thirdPersonFarTarget"], thirdPersonFarTarget_);
	read("thirdPersonFarDistance", thirdPersonFarDistance_);
	read("thirdPersonTargetLag", thirdPersonTargetLag_);
	read("exitDimNear", exitDimNear_);
	read("exitDimDistance", exitDimDistance_);
	cloudsThroughExit_ = node["cloudsThroughExit"].AsBool(cloudsThroughExit_);
	skyAnchorOffset_ = ReadVector3(node["skyAnchorOffset"], skyAnchorOffset_);
	read("thirdPersonFovDegrees", thirdPersonFovDegrees_);
	read("mechScale", mechScale_);
	{
		const std::string start = node["debugStart"].AsString(kDebugStartNames[static_cast<int>(debugStart_)]);
		for (int i = 0; i < kDebugStartCount; ++i) {
			if (start == kDebugStartNames[i]) {
				debugStart_ = static_cast<DebugStart>(i);
			}
		}
	}
	facility_->LoadTuning(node["facility"]);
	facility_->SetOrigin(origin_);
	checklist_->LoadTuning(node["checklist"]);
	board_->LoadTuning(node["board"]);
	cable_->LoadTuning(node["cable"]);
	launch_->LoadTuning(node["launch"]);
	tachometer_->LoadTuning(node["tachometer"]);
	thrusters_->LoadTuning(node["thrusters"]);
	lightning_->LoadTuning(node["lightning"]);
}

void StageStartPart::SaveTuning(JsonValue& node) const {
	node = JsonValue::MakeObject();
	auto write = [&node](const char* key, float value) {
		node[key] = JsonValue(static_cast<double>(value));
	};
	node["origin"] = MakeVector3(origin_);
	node["startUnitsAboveShaftBase"] = JsonValue(static_cast<double>(startUnitsAboveShaftBase_));
	write("brakeDistance", brakeDistanceTuning_);
	write("defaultDescentSpeed", defaultDescentSpeed_);
	write("arriveShakeIntensity", arriveShakeIntensity_);
	write("arriveShakeSeconds", arriveShakeSeconds_);
	write("settleSeconds", settleSeconds_);
	write("hallSunScale", hallSunScale_);
	write("lampLevelInShaft", lampLevelInShaft_);
	node["catapultIblPath"] = JsonValue(catapultIblPath_);
	node["catapultReadyIblPath"] = JsonValue(catapultReadyIblPath_);
	write("boardAppearDelay", boardAppearDelay_);
	write("attractLaunchWait", attractLaunchWait_);
	write("attractViewSwitchDelay", attractViewSwitchDelay_);
	write("launchPanelHideDelay", launchPanelHideDelay_);
	write("kickLeadSeconds", kickLeadSeconds_);
	write("clampStopBeforeExit", clampStopBeforeExit_);
	write("firstPersonAfterExitSeconds", firstPersonAfterExitSeconds_);
	write("thirdPersonAfterExitSeconds", thirdPersonAfterExitSeconds_);
	write("fovKickDegrees", fovKickDegrees_);
	write("radialBlurMax", radialBlurMax_);
	node["radialBlurThirdPerson"] = JsonValue(radialBlurThirdPerson_);
	write("radialBlurMaskDistance", radialBlurMaskDistance_);
	write("glareDistance", glareDistance_);
	write("glareMax", glareMax_);
	write("glareAdaptSeconds", glareAdaptSeconds_);
	write("skipFadeIn", skipFadeIn_);
	write("skipFadeHold", skipFadeHold_);
	write("skipFadeOut", skipFadeOut_);
	write("nearClip", nearClip_);
	node["cockpitSignColor"] = MakeVector3({ cockpitSignColor_.x, cockpitSignColor_.y, cockpitSignColor_.z });
	write("lcdScrollSpeed", lcdScrollSpeed_);
	node["thirdPersonEye"] = MakeVector3(thirdPersonEye_);
	node["thirdPersonTarget"] = MakeVector3(thirdPersonTarget_);
	node["thirdPersonPassTarget"] = MakeVector3(thirdPersonPassTarget_);
	node["thirdPersonFarTarget"] = MakeVector3(thirdPersonFarTarget_);
	write("thirdPersonFarDistance", thirdPersonFarDistance_);
	write("thirdPersonTargetLag", thirdPersonTargetLag_);
	write("exitDimNear", exitDimNear_);
	write("exitDimDistance", exitDimDistance_);
	node["cloudsThroughExit"] = JsonValue(cloudsThroughExit_);
	node["skyAnchorOffset"] = MakeVector3(skyAnchorOffset_);
	write("thirdPersonFovDegrees", thirdPersonFovDegrees_);
	write("mechScale", mechScale_);
	node["debugStart"] = JsonValue(std::string(kDebugStartNames[static_cast<int>(debugStart_)]));
	facility_->SaveTuning(node["facility"]);
	checklist_->SaveTuning(node["checklist"]);
	board_->SaveTuning(node["board"]);
	cable_->SaveTuning(node["cable"]);
	launch_->SaveTuning(node["launch"]);
	tachometer_->SaveTuning(node["tachometer"]);
	thrusters_->SaveTuning(node["thrusters"]);
	lightning_->SaveTuning(node["lightning"]);
}

void StageStartPart::LoadCockpitTuning(const JsonValue& node) {
	cockpitLighting_->LoadTuning(node);
}

void StageStartPart::OnImGui() {
#ifdef _DEBUG
	ImGui::Text("state = %s (%.2f s)  view = %s  active = %s", StateName(state_), stateTime_,
		view_ == View::FirstPerson ? "1st" : "3rd", active_ ? "yes" : "no");
	if (state_ == State::Descent) {
		ImGui::Text("descent: start %.2f m  cruise %.2f s  brake %.2f s", startLiftY_, cruiseSeconds_, brakeSeconds_);
	}
	if (state_ == State::Inspection) {
		ImGui::Text("inspection: %s (%.2f s)", InspectionStepName(static_cast<int>(inspectionStep_)), inspectionStepTime_);
	}
	ImGui::Text("handoff: phase %.2f m  speed %.2f m/s  ibl %s", handoff_.shaftPhase, handoff_.descentSpeed, handoff_.iblPath.c_str());
	// 降下から流すボタンは StagePlay 側（フェーズも一緒に切り替えるため）
	if (ImGui::Button("Next State") && active_) {
		switch (state_) {
		case State::Descent:    Enter(State::Inspection); facility_->SetLiftY(0.0f); arrived_ = true; break;
		case State::Inspection: Enter(State::Launch); break;
		default: break;
		}
	}
	ImGui::SameLine();
	// 機体確認をやり直す（項目・ネオン・液晶・IBL を発進不可へ）
	if (ImGui::Button("Restart Inspection") && active_ && state_ != State::Descent) {
		facility_->ResetLaunchState();
		Enter(State::Inspection);
	}
	{
		int start = static_cast<int>(debugStart_);
		if (ImGui::Combo("Debug Start (no HUB)", &start, kDebugStartNames, 3)) {
			debugStart_ = static_cast<DebugStart>(start);
		}
	}

	ImGui::SeparatorText("Descent");
	if (ImGui::DragFloat3("Origin", &origin_.x, 1.0f)) {
		facility_->SetOrigin(origin_);
	}
	ImGui::SliderInt("Start Units Above Shaft Base", &startUnitsAboveShaftBase_, 0, 6);
	ImGui::DragFloat("Brake Distance (m)", &brakeDistanceTuning_, 0.1f, 0.0f, 80.0f);
	ImGui::DragFloat("Default Speed (m/s)", &defaultDescentSpeed_, 0.05f, 0.1f, 50.0f);
	ImGui::DragFloat("Arrive Shake", &arriveShakeIntensity_, 0.005f, 0.0f, 1.0f);
	ImGui::DragFloat("Arrive Shake (s)", &arriveShakeSeconds_, 0.01f, 0.0f, 3.0f);
	ImGui::DragFloat("Settle (s)", &settleSeconds_, 0.01f, 0.0f, 5.0f);

	ImGui::SeparatorText("Light");
	ImGui::SliderFloat("Hall Sun Scale", &hallSunScale_, 0.0f, 1.0f);
	ImGui::SliderFloat("Lamp Level In Shaft", &lampLevelInShaft_, 0.0f, 1.0f);
	ImGui::Text("Catapult IBL: %s", catapultIblPath_.empty() ? "(none: shaft IBL)" : catapultIblPath_.c_str());
	ImGui::ColorEdit3("Cockpit Sign Color", &cockpitSignColor_.x);
	ImGui::DragFloat("LCD Scroll (m/s)", &lcdScrollSpeed_, 0.05f, -40.0f, 40.0f);

	ImGui::SeparatorText("View");
	ImGui::DragFloat("Near Clip", &nearClip_, 0.005f, 0.01f, 2.0f);
	ImGui::DragFloat3("3rd Eye (catapult)", &thirdPersonEye_.x, 0.05f);
	ImGui::DragFloat3("3rd Target Start (mech)", &thirdPersonTarget_.x, 0.05f);
	ImGui::DragFloat3("3rd Target Pass (mech)", &thirdPersonPassTarget_.x, 0.05f);
	ImGui::DragFloat3("3rd Target Far (mech)", &thirdPersonFarTarget_.x, 0.05f);
	ImGui::DragFloat("3rd Far Distance (m)", &thirdPersonFarDistance_, 0.5f, 0.0f, 200.0f);
	ImGui::TextDisabled("Pass = mech reaches eye z (travel %.1f m)", (std::max)(thirdPersonEye_.z, 0.0f));
	ImGui::DragFloat("3rd Target Lag (s)", &thirdPersonTargetLag_, 0.005f, 0.0f, 2.0f);
	ImGui::DragFloat("Exit Dim Near", &exitDimNear_, 0.01f, 0.0f, 1.0f);
	ImGui::DragFloat("Exit Dim Distance (m)", &exitDimDistance_, 0.5f, 0.0f, 160.0f);

	ImGui::SeparatorText("Sky Through Exit");
	ImGui::Checkbox("Clouds Through Exit", &cloudsThroughExit_);
	ImGui::Text("Sky Anchor (rail t=0): (%.1f, %.1f, %.1f)", skyAnchor_.x, skyAnchor_.y, skyAnchor_.z);
	ImGui::DragFloat3("Sky Anchor Offset", &skyAnchorOffset_.x, 1.0f);
	// 発進（F5）の前に、機体を前へずらして見送りの画角を確かめる（保存しない）
	ImGui::SliderFloat("Preview Travel (m)", &previewTravel_, 0.0f, 160.0f);
	ImGui::SameLine();
	if (ImGui::SmallButton("Reset##travel")) {
		previewTravel_ = 0.0f;
	}
	// 発進（F5）の前に姿勢の移り変わりを確かめる
	ImGui::Text("Pose: %s", mechPose_ == MechPose::Stand ? "Stand" : mechPose_ == MechPose::Ignite ? "Ignite"
		: mechPose_ == MechPose::Catapult ? "Catapult" : "Launch");
	if (ImGui::Button("Pose: Stand")) {
		PlayMechPose(MechPose::Stand);
	}
	ImGui::SameLine();
	if (ImGui::Button("Pose: Ignite")) {
		PlayMechPose(MechPose::Ignite);
	}
	ImGui::SameLine();
	if (ImGui::Button("Pose: Launch")) {
		PlayMechPose(MechPose::Launch);
	}
	ImGui::DragFloat("3rd FovY (deg)", &thirdPersonFovDegrees_, 0.1f, 10.0f, 120.0f);
	ImGui::DragFloat("Mech Scale", &mechScale_, 0.01f, 0.01f, 100.0f);

	ImGui::SeparatorText("Launch (F5)");
	ImGui::DragFloat("Panel Hide Delay (3rd, s)", &launchPanelHideDelay_, 0.01f, 0.0f, 5.0f);
	ImGui::DragFloat("Kick Lead (s before exit)", &kickLeadSeconds_, 0.01f, 0.0f, 3.0f);
	ImGui::DragFloat("Clamp Stop Before Exit (m)", &clampStopBeforeExit_, 0.1f, 0.0f, 100.0f);
	ImGui::DragFloat("After Exit 1st (s)", &firstPersonAfterExitSeconds_, 0.01f, 0.0f, 10.0f);
	ImGui::DragFloat("After Exit 3rd (s)", &thirdPersonAfterExitSeconds_, 0.01f, 0.0f, 10.0f);
	ImGui::DragFloat("FOV Kick 1st (deg)", &fovKickDegrees_, 0.1f, 0.0f, 60.0f);
	ImGui::DragFloat("Radial Blur Max", &radialBlurMax_, 0.001f, 0.0f, 0.3f);
	ImGui::Checkbox("Radial Blur in 3rd", &radialBlurThirdPerson_);
	ImGui::DragFloat("Radial Blur Mask 1st (m)", &radialBlurMaskDistance_, 0.1f, 0.0f, 50.0f);
	ImGui::DragFloat("Glare Distance 1st (m)", &glareDistance_, 0.5f, 0.0f, 200.0f);
	ImGui::SliderFloat("Glare Max 1st", &glareMax_, 0.0f, 1.0f);
	ImGui::DragFloat("Glare Adapt 1st (s)", &glareAdaptSeconds_, 0.01f, 0.0f, 5.0f);
	ImGui::Text("speed %.2f  glare %.2f", SpeedFactor(), glare_);
	if (ImGui::CollapsingHeader("Charge / Thrust / Acceleration")) {
		launch_->OnImGui();
	}
	if (ImGui::CollapsingHeader("Tachometer")) {
		tachometer_->OnImGui();
	}
	if (ImGui::CollapsingHeader("Thrusters")) {
		thrusters_->OnImGui();
	}
	if (ImGui::CollapsingHeader("Lightning")) {
		lightning_->OnImGui();
	}

	ImGui::SeparatorText("Skip (LSHIFT hold)");
	ImGui::DragFloat("Skip Fade In (s)", &skipFadeIn_, 0.01f, 0.0f, 3.0f);
	ImGui::DragFloat("Skip Fade Hold (s)", &skipFadeHold_, 0.01f, 0.0f, 3.0f);
	ImGui::DragFloat("Skip Fade Out (s)", &skipFadeOut_, 0.01f, 0.0f, 3.0f);
	if (ImGui::CollapsingHeader("Skip UI (StageStartSkip.json)")) {
		skip_->OnImGui();
	}

	ImGui::SeparatorText("Power Cable (F5)");
	if (ImGui::Button("Purge Cable")) {
		cable_->Purge();
	}
	ImGui::SameLine();
	if (ImGui::Button("Reconnect Cable")) {
		cable_->Reconnect();
	}
	if (ImGui::CollapsingHeader("Cable")) {
		cable_->OnImGui();
	}

	ImGui::SeparatorText("Inspection (F4)");
	ImGui::Checkbox("Hold Checking (stay after all clear)", &holdChecking_);
	ImGui::DragFloat("Board Appear Delay (s)", &boardAppearDelay_, 0.01f, 0.0f, 5.0f);
	ImGui::DragFloat("Attract Launch Wait (s)", &attractLaunchWait_, 0.01f, 0.0f, 10.0f);
	ImGui::DragFloat("Attract View Switch Delay (s)", &attractViewSwitchDelay_, 0.01f, 0.0f, 10.0f);
	ImGui::Text("Ready IBL: %s", catapultReadyIblPath_.empty() ? "(none)" : catapultReadyIblPath_.c_str());
	if (ImGui::CollapsingHeader("Checklist")) {
		checklist_->OnImGui();
	}
	if (ImGui::CollapsingHeader("Launch Control Board")) {
		board_->OnImGui();
	}
	if (ImGui::CollapsingHeader("Facility")) {
		facility_->OnImGui();
	}
	if (ImGui::CollapsingHeader("Cockpit Lighting (Hub.json)")) {
		cockpitLighting_->OnImGui();
	}
#endif // _DEBUG
}
