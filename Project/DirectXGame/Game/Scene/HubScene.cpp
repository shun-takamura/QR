#include "HubScene.h"

#include "Camera.h"
#include "Object3DManager.h"
#include "Skybox.h"
#include "LightManager.h"
#include "MathUtility.h"
#include "Hub/HubMechModel.h"
#include "Hub/HubTemple.h"
#include "Hub/HatchSign.h"
#include "Cockpit/CockpitLighting.h"
#include "Hub/CockpitConsole.h"
#include "Hub/HubLiftDescent.h"
#include "Hub/HubEtherBet.h"
#include "Hub/LoadoutAttachments.h"
#include "Hub/LoadoutScreen.h"
#include "AnimatedObject3DInstance.h"
#include "ControllerInput.h"
#include "GlitchEffect.h"
#include "StageStart/StageStartSkip.h"
#include "SceneManager.h"
#include "TransitionManager.h"
#include "InputManager.h"
#include "InputAction.h"
#include "Config/GameActions.h"
#include "Game.h"
#include "PostEffect.h"
#include "RadialBlurEffect.h"
#include "DirectXCore.h"
#include "TextRenderer.h"
#include "SoundManager.h"
#include "Vector4.h"
#include "AttractMode.h"
#include "UIPointer.h"
#include "FadeTransition.h"
#include "Json/JsonParser.h"
#include "Json/JsonWriter.h"
#include <algorithm>
#include <filesystem>

#ifdef _DEBUG
#include "imgui.h"
#endif

namespace {
	enum HubItem : int {
		kHubSortie = 0,   // 搭乗（必殺技の切り替えは後で足す。17 番 §0）
		kHubToTitle,      // タイトルに戻る（白フェード。扉の方を向く演出は後で）
	};

	constexpr const char* kTuningPath = "Resources/Json/Tuning/Hub.json";
	// メニューは画面の下の方（機体の胸を隠さない）
	constexpr float kMenuHeightRatio = 0.78f;

	// 丸窓から見える空はタイトルの空（映り込みの IBL は神殿のもの。HubTemple）
	constexpr const char* kSkyboxPath = "Resources/Cubemaps/title_clear_sky.dds";
	constexpr float kCameraFarClip = 500.0f;

	// 機体の正面（+Z）を前上から照らす（光の進む向き）
	const Vector3 kSunLightDirection = { -0.191f, -0.815f, -0.547f };
	const Vector4 kSunLightColor = { 1.0f, 0.96f, 0.9f, 1.0f };
	// HUB の BGM の音量（0〜1）
	constexpr float kHubBgmVolume = 0.5f;
	// 所持エーテルの枠がチカチカして点き切るまで [秒]
	constexpr float kHandPanelFlickerSeconds = 0.2f;
	// 付け替えのタブ番号の最大（主武器 0／盾 1／飛行ユニット 2）
	constexpr int kLastLoadoutSwapTab = 2;
	// 調整値の JSON を書き出すときの字下げ [スペースの数]
	constexpr int kTuningJsonIndentWidth = 2;
}

HubScene::HubScene(Entry entry) : entry_(entry) {}
HubScene::~HubScene() = default;

void HubScene::Initialize() {
	Game::GetPostEffect()->ResetEffects();

	camera_ = std::make_unique<Camera>();
	camera_->SetFarClip(kCameraFarClip);
	GetObject3DManager()->SetDefaultCamera(camera_.get());
	GetSkyboxManager()->SetDefaultCamera(camera_.get());

	skybox_ = std::make_unique<Skybox>();
	skybox_->Initialize(GetSkyboxManager(), GetDxCore(), kSkyboxPath);
	mech_ = std::make_unique<HubMechModel>();
	mech_->Initialize(GetObject3DManager(), GetSkinningComputeManager(), GetDxCore(), GetSRVManager());

	// 神殿（回廊・足場・輪・扉・鏡の床）。機体も床に映す
	temple_ = std::make_unique<HubTemple>();
	temple_->Initialize(GetObject3DManager(), GetDxCore(), GetSRVManager());
	temple_->AddReflectionTarget(mech_->GetBody());
	temple_->AddReflectionTarget(mech_->GetCockpit());
	temple_->AddReflectionTarget(mech_->GetHatch());
	// ③ のリフト（16_StageStart.md F2）。固定台は降りる前から機体の両脚の下に見えている（16 番 §2.1）
	stageGeometry_.Load();
	liftDescent_ = std::make_unique<HubLiftDescent>();
	liftDescent_->Initialize(GetObject3DManager(), GetDxCore(), stageGeometry_);
	temple_->AddReflectionTarget(liftDescent_->GetClamp(0));
	temple_->AddReflectionTarget(liftDescent_->GetClamp(1));
	// PBR の IBL（神殿を機体の胸の位置から撮ったもの）。無いと金属は真っ黒になる
	GetObject3DManager()->SetEnvironmentTexture(temple_->GetIblPath());
	// 距離フォグはステージ（StageEnvironment）が点けたまま残るので、神殿では切る
	GetObject3DManager()->SetFogParams(Object3DManager::FogParams{});

	hatchSign_ = std::make_unique<HatchSign>();
	hatchSign_->Initialize(GetObject3DManager(), GetDxCore(), GetSRVManager());
	cockpitLighting_ = std::make_unique<CockpitLighting>();
	cockpitLighting_->Initialize();
	console_ = std::make_unique<CockpitConsole>();
	console_->Initialize();
	// 器の間（賭ける画面。19 番 §4.7）。器・水面は GameOver.json の値で作る
	etherBet_ = std::make_unique<HubEtherBet>();
	etherBet_->SetGameSession(GetGameSession());
	etherBet_->Initialize(GetDxCore(), GetSRVManager(), GetObject3DManager(), GetSpriteManager());
	// 機体設定（20 番）：HUB の機体に今の装備を付けて見せる
	loadoutScreen_ = std::make_unique<LoadoutScreen>();
	loadoutScreen_->SetGameSession(GetGameSession());
	loadoutAttachments_ = std::make_unique<LoadoutAttachments>();
	loadoutAttachments_->SetGameSession(GetGameSession());
	loadoutAttachments_->Initialize(GetObject3DManager(), GetSkinningComputeManager(), GetDxCore(), GetSRVManager(), camera_.get());

	LoadTuning();

	menu_.SetItems({ "搭乗", "タイトルに戻る" });

	boarding_.Stop();
	disembark_.Stop();
	entrySequence_.Stop();
	liftDescent_->Reset();
	reveal_.Reset();
	loadoutSequence_.Stop();
	loadoutView_ = {};
	state_ = State::Waiting;
	leaving_ = false;
	betLeaving_ = false;
	stagePreloadStarted_ = false;
	if (entry_ == Entry::Temple) {
		// タイトルから：白フェードが晴れる間に時計の門の扉の前から歩いて入る（18 番 ⑧）
		entrySequence_.Start(boarding_.GetHomeKey());
		state_ = State::Entering;
	} else if (entry_ == Entry::Cockpit) {
		// ポーズの「ステージセレクトに戻る」（⑩）：座った所から起動を演じる
		EnterCockpit();
	} else if (entry_ == Entry::Disembark) {
		// ⑦：墨（黒フェード）の黒から真っ暗なコクピットへつなぐ。覆われている間は Update を止めるので、
		// 墨が消えた最初のフレームはここで作った真っ暗な見え方になる
		EnterArrive();
	}
	ApplyPose();
	camera_->Update();
	skybox_->Update(0.0f);
	hatchSign_->Update(0.0f, mech_->GetPosition());

	SoundManager::GetInstance()->Play2DSoundLooped("bgm_title", kHubBgmVolume);
	attractMenu_.Reset();
	cockpitFromBoarding_ = false;
}

void HubScene::Finalize() {
	SoundManager::GetInstance()->Stop2DSound("bgm_title");
	if (auto* blur = Game::GetPostEffect()->radialBlur) {
		blur->SetEnabled(false);
	}
	if (glitchOwned_) {
		if (auto* glitch = Game::GetPostEffect()->glitch) {
			glitch->SetEnabled(false);
		}
		glitchOwned_ = false;
	}
	if (cockpitLighting_) {
		cockpitLighting_->Finalize(mech_ ? &mech_->GetCockpitModel() : nullptr);
	}
	if (hatchSign_) {
		hatchSign_->Finalize();
	}
	if (etherBet_) {
		etherBet_->Finalize();
	}
}

Vector2 HubScene::GetScreenSize() const {
	return { static_cast<float>(GetDxCore()->GetUIWidth()), static_cast<float>(GetDxCore()->GetUIHeight()) };
}

bool HubScene::IsGlowAllowed() const {
	return !SceneManager::GetInstance()->IsTransitioning();
}

void HubScene::EnterCockpit() {
	state_ = State::Cockpit;
	boarding_.Stop();   // 視点は乗り込みの最後の姿勢（ApplyPose）
	reveal_.StartBoot();
	cockpitTime_ = 0.0f;
	attractMenu_.Reset();
}

void HubScene::EnterArrive() {
	// 視点・ハッチ・ステージ選択の UI の扱いはコクピットと同じ（入力は起動中しか受け付けないので読まれない）。
	// 帰着が終わると Off になり、UpdateCockpit がシャットダウンの後と同じく降りる
	state_ = State::Cockpit;
	boarding_.Stop();
	reveal_.StartArrive();
	cockpitTime_ = 0.0f;
}

void HubScene::StartDescent() {
	// ③ の OUT：コクピットの中の視点のまま、機体ごとリフトで縦穴を降りる（16_StageStart.md §0・F2）。
	// 外が透けた全天周のモニターに縦穴が映っている扱い。ステージ選択の UI はたたんで消す
	state_ = State::Descending;
	liftDescent_->Start();
	// 降りている間に StagePlay のアセットを裏で読んでおく（16 番 F7）。差し替えは読み終えてから。
	// 器の間に入った所で始めていれば重ねて始めない
	if (!stagePreloadStarted_) {
		SceneManager::GetInstance()->PreloadScene("STAGEPLAY");
	}
	stagePreloadStarted_ = false;
	if (!skip_) {
		skip_ = std::make_unique<StageStartSkip>();
	}
	skip_->Reset();
	attractMenu_.Reset();
}

void HubScene::StartBet() {
	// コクピット → 器の間：黒フェード。シーンは切り替えず、覆い切った所で中身を差し替える（2026-10-27 ユーザー）
	if (auto* fade = TransitionManager::GetInstance()->GetTransition<FadeTransition>(TransitionType::Fade)) {
		fade->SetNextFade({ 0.0f, 0.0f, 0.0f }, betFadeSeconds_, betHoldSeconds_);
	}
	const std::string name = SceneManager::GetInstance()->GetCurrentSceneName();
	TransitionManager::GetInstance()->StartTransition(TransitionType::Fade, name, name, [this]() { EnterBet(); });
}

void HubScene::EnterBet() {
	state_ = State::Betting;
	betLeaving_ = false;
	attractMenu_.Reset();
	etherBet_->Begin();
	// 器の間の光：コクピットの緑の灯りを消し、外の光（平行光源）を素のまま当てる。ラジアルブラーは切る
	const Vector2 renderSize = { static_cast<float>(GetDxCore()->GetRenderWidth()), static_cast<float>(GetDxCore()->GetRenderHeight()) };
	cockpitLighting_->Apply(mech_->GetCockpitModel(), 0.0f, 0.0f, renderSize, hatchSign_->GetColor());
	if (auto* lm = LightManager::GetInstance(); lm && lm->GetDirectionalLightData()) {
		lm->SetDirectionalLightDirection(kSunLightDirection);
		lm->SetDirectionalLightColor(kSunLightColor);
		lm->SetDirectionalLightIntensity(sunIntensity_);
	}
	if (auto* blur = Game::GetPostEffect()->radialBlur) {
		blur->SetEnabled(false);
	}
	// 決めたらすぐ降りるので、選んでいる間に StagePlay を裏で読み始めておく
	if (!stagePreloadStarted_) {
		SceneManager::GetInstance()->PreloadScene("STAGEPLAY");
		stagePreloadStarted_ = true;
	}
}

void HubScene::UpdateBetting(float dt) {
	const bool inputEnabled = !betLeaving_ && !SceneManager::GetInstance()->IsTransitioning();
	const HubEtherBet::Result result = etherBet_->Update(dt, GetInput(), inputEnabled, AttractMode::GetInstance()->IsEnabled());
	if (betLeaving_) {
		return;
	}
	if (result == HubEtherBet::Result::Confirmed) {
		LeaveBet(true);
	}
	if (result == HubEtherBet::Result::Canceled) {
		LeaveBet(false);
	}
}

void HubScene::LeaveBet(bool descend) {
	betLeaving_ = true;
	if (auto* fade = TransitionManager::GetInstance()->GetTransition<FadeTransition>(TransitionType::Fade)) {
		fade->SetNextFade({ 0.0f, 0.0f, 0.0f }, betFadeSeconds_, betHoldSeconds_);
	}
	const std::string name = SceneManager::GetInstance()->GetCurrentSceneName();
	TransitionManager::GetInstance()->StartTransition(TransitionType::Fade, name, name, [this, descend]() { ExitBet(descend); });
}

void HubScene::ExitBet(bool descend) {
	// コクピットの中（起動し終えた見え方のまま）へ戻す。灯り・光・ブラーは次の ApplyPose が戻す
	betLeaving_ = false;
	state_ = State::Cockpit;
	attractMenu_.Reset();
	GetObject3DManager()->SetDefaultCamera(camera_.get());
	GetObject3DManager()->SetEnvironmentTexture(temple_->GetIblPath());
	GetObject3DManager()->SetFogParams(Object3DManager::FogParams{});
	if (descend) {
		// 決めたらそのままリフトの降下へ（黒が明けるとステージ選択の UI がたたまれていく）
		StartDescent();
	}
}

void HubScene::StartLoadout() {
	// コクピット → 機体設定（20 番）。シーンは切り替えず、ノイズの山でカメラを外へ切り替えて神殿を消す
	state_ = State::Loadout;
	loadoutSequence_.StartEnter();
	loadoutView_ = loadoutSequence_.Evaluate();
	loadoutScreen_->Open();
	loadoutAttachments_->Rebuild();
	loadoutDragging_ = false;
	loadoutTab_ = loadoutScreen_->GetTab();
	loadoutSwapTab_ = loadoutTab_;
	attractMenu_.Reset();
}

void HubScene::UpdateLoadout(float dt) {
	loadoutSequence_.Update(dt);
	loadoutTime_ += dt;
	// 付け替えのノイズの山のてっぺんでモデルを入れ替える
	if (loadoutSequence_.ConsumeSwapPeak()) {
		loadoutAttachments_->Rebuild();
	}
	if (loadoutSequence_.IsFinished()) {
		// コクピットの中（起動し終えた見え方のまま）へ戻る
		loadoutSequence_.Stop();
		loadoutView_ = {};
		loadoutDragging_ = false;
		state_ = State::Cockpit;
		attractMenu_.Reset();
		return;
	}
	loadoutView_ = loadoutSequence_.Evaluate();

	const bool inputEnabled = loadoutView_.inputEnabled && !SceneManager::GetInstance()->IsTransitioning();
	const UIPointer pointer = UIPointer::FromInput(GetInput());
	const Vector2 screen = GetScreenSize();
	switch (loadoutScreen_->Update(GetInput(), pointer, screen, inputEnabled)) {
	case LoadoutScreen::Result::Equipped:
		loadoutSwapTab_ = loadoutScreen_->GetTab();
		loadoutSequence_.StartSwap();
		break;
	case LoadoutScreen::Result::LevelChanged:
		// 段階は見た目が変わらないので、ノイズなしで値だけ付け直す
		loadoutAttachments_->Rebuild();
		break;
	case LoadoutScreen::Result::Back:
		loadoutSequence_.StartLeave();
		break;
	default:
		break;
	}

	// タブを替えたら、そのタブの見やすい位置へカメラを動かす（近い方を回る）
	if (loadoutScreen_->GetTab() != loadoutTab_) {
		loadoutTab_ = loadoutScreen_->GetTab();
		loadoutSequence_.SetShot(loadoutTab_, false);
	}

	// 機体を回す：右スティック・UI の枠の外から始めたドラッグ
	if (!inputEnabled) {
		loadoutDragging_ = false;
		return;
	}
	float yaw = 0.0f;
	if (ControllerInput* pad = GetInput()->GetController(); pad && pad->IsConnected()) {
		yaw += pad->GetRightStick().x * loadoutSequence_.GetOrbitStickSpeed() * dt;
	}
	if (pointer.valid && pointer.pressed) {
		if (loadoutDragging_) {
			yaw += (pointer.position.x - loadoutDragLast_.x) * loadoutSequence_.GetOrbitDragSpeed();
			loadoutDragLast_ = pointer.position;
		} else if (pointer.clicked && !loadoutScreen_->IsOverPanel(pointer.position, screen)) {
			loadoutDragging_ = true;
			loadoutDragLast_ = pointer.position;
		}
	} else {
		loadoutDragging_ = false;
	}
	// 右へ倒す・右へドラッグで、機体が右へ回って見える（カメラは左へ回り込む）
	loadoutSequence_.Orbit(-yaw);
}

void HubScene::ApplyGlitch() {
	GlitchEffect* glitch = Game::GetPostEffect()->glitch;
	if (!glitch) {
		return;
	}
	const bool active = state_ == State::Loadout && loadoutView_.glitch > 0.0f;
	if (!active) {
		if (glitchOwned_) {
			glitch->SetEnabled(false);
			glitchOwned_ = false;
		}
		return;
	}
	glitch->SetParams(loadoutSequence_.GetGlitchParams());
	glitch->SetIntensity(loadoutView_.glitch);
	glitch->SetMaskMode(loadoutView_.glitchMask);
	glitch->SetTime(loadoutSequence_.GetGlitchTime());
	glitch->SetEnabled(true);
	glitchOwned_ = true;
}

void HubScene::Update() {
	// 覆われている間だけ止める。開いている間は演出を進める（入力は各状態で止める）
	if (SceneManager::GetInstance()->IsTransitionCovering()) {
		return;
	}

	const float dt = GetScaledDeltaTime();

	switch (state_) {
	case State::Entering:
		UpdateEntering(dt);
		break;
	case State::Waiting:
		UpdateWaiting();
		break;
	case State::Boarding: {
		// 乗り込み中は、何か押したら最後（ハッチが閉じ切ってコクピットの起動）まで飛ばす（2026-10-24 ユーザー「長いからスキップできるように」）。
		// コクピットは暗い所から起動するので、外の景色から切り替わっても不自然になりにくい。デモモード中は飛ばさない
		if (IsSkipPressed() && !boarding_.IsPreviewing()) {
			EnterCockpit();
			cockpitFromBoarding_ = true;
			break;
		}
		boarding_.Update(dt);
		if (boarding_.ConsumeSitImpact()) {
			camera_->Shake(boarding_.GetSitShakeIntensity(), boarding_.GetSitShakeSeconds());
		}
		if (boarding_.ConsumeCloseImpact()) {
			camera_->Shake(boarding_.GetCloseShakeIntensity(), boarding_.GetCloseShakeSeconds());
		}
		if (boarding_.IsFinished()) {
			// 閉じ切ったらそのままコクピットの起動へ（シーンは切り替えない）
			EnterCockpit();
			cockpitFromBoarding_ = true;
		}
		break;
	}
	case State::Cockpit:
		UpdateCockpit(dt);
		break;
	case State::Disembarking:
		UpdateDisembarking(dt);
		break;
	case State::Descending:
		UpdateDescending(dt);
		break;
	case State::Betting:
		UpdateBetting(dt);
		break;
	case State::Loadout:
		UpdateLoadout(dt);
		break;
	}
	ApplyGlitch();
	if (state_ == State::Betting) {
		// 器の間は自分のカメラで描く（神殿・機体は描かないので更新もしない）
		UpdateDebugCameraIfActive();
		return;
	}
	// 降下していない間も ImGui のシークを見え方に反映する
	if (state_ != State::Descending) {
		liftDescent_->Update(0.0f);
	}
	// リフトが床の高さにある間は穴を開けない（機体の映り込みが消えるため。16 番 §2.1）
	temple_->SetFloorHole(liftDescent_->IsHoleOpen(), stageGeometry_.octagonHalfWidth, stageGeometry_.octagonChamfer);

	ApplyPose();
	camera_->UpdateShake(dt);
	camera_->Update();
	// デバッグカメラ ON ならここでカメラが差し替わる（呼ばないと上の視点が毎フレーム勝って動かせない）
	UpdateDebugCameraIfActive();
	// 機体設定：体のスケルトン（ApplyPose の mech_->Update）とカメラが決まった後に装備を付ける
	if (state_ == State::Loadout) {
		loadoutAttachments_->Update(mech_->GetBody(), dt);
	}
	skybox_->Update(dt);
	temple_->Update(dt);
	hatchSign_->Update(dt, mech_->GetPosition());
}

void HubScene::UpdateWaiting() {
	// 白フェードで開いている途中などは入力を読まない
	if (SceneManager::GetInstance()->IsTransitioning()) {
		return;
	}

	auto* actions = GetInput()->GetActionMap();
	if (!actions) {
		return;
	}

	const Vector2 screen = GetScreenSize();
	menu_.SetPosition({ screen.x * 0.5f, screen.y * kMenuHeightRatio });
	const UIPointer pointer = UIPointer::FromInput(GetInput());
	VerticalMenu::Result result = menu_.Update(actions, &pointer);

	// デモモード：神殿を見せてから「搭乗」を選ぶ（一周の始まり。タイトルへは戻らない）
	if (AttractMode* attract = AttractMode::GetInstance(); attract->IsEnabled()) {
		if (attractMenu_.Advance(GetDxCore()->GetDeltaTime(), attract->GetSettings().hubWait, attract->GetSettings().menuConfirmDelay)
			== AttractMenuTimer::Step::Confirm && result == VerticalMenu::Result::None) {
			menu_.SetSelectedIndex(kHubSortie);
			SoundManager::GetInstance()->Play2DSound("se_ui_decide");
			result = VerticalMenu::Result::Confirmed;
		}
	} else {
		attractMenu_.Reset();
	}

	if (result == VerticalMenu::Result::Canceled) {
		ChangeToTitle();
		return;
	}
	if (result == VerticalMenu::Result::Confirmed) {
		attractMenu_.Reset();
		switch (menu_.GetSelectedIndex()) {
		case kHubSortie:
			// 乗り込み（18 番 ①の OUT）→ 閉じ切ったらコクピット（①の IN）
			boarding_.Start();
			state_ = State::Boarding;
			return;
		case kHubToTitle:
			ChangeToTitle();
			return;
		}
	}
}

void HubScene::UpdateEntering(float dt) {
	// 入場中は入力を読まない（デモモードの待ち時間も入場が終わってから数える）
	entrySequence_.Update(dt);
	if (entrySequence_.IsFinished()) {
		entrySequence_.Stop();
		state_ = State::Waiting;
		attractMenu_.Reset();
	}
}

void HubScene::UpdateCockpit(float dt) {
	cockpitTime_ += dt;
	reveal_.Update(dt);
	if (reveal_.IsShutdownFinished()) {
		// ②の IN：降りる（機体に背を向けて乗るときと同じ道を戻る）
		state_ = State::Disembarking;
		disembark_.Start(boarding_.GetHomeKey(), boarding_.GetMinLightScale());
		return;
	}
	// ②（ステージ選択 → HUB）のシャットダウン中は、何か押したら降り終わった所まで飛ばす（2026-10-24 ユーザー）
	if (reveal_.GetPhase() == CockpitReveal::Phase::ShuttingDown && IsSkipPressed()) {
		FinishDisembark();
		return;
	}
	if (leaving_ || SceneManager::GetInstance()->IsTransitioning()) {
		return;
	}

	auto* actions = GetInput()->GetActionMap();
	if (!actions) {
		return;
	}
	const CockpitReveal::State st = reveal_.Evaluate();
	const bool inputEnabled = st.inputEnabled && reveal_.GetPhase() == CockpitReveal::Phase::Booting;
	const UIPointer pointer = UIPointer::FromInput(GetInput());
	CockpitConsole::Result result = console_->Update(actions, &pointer, GetScreenSize(), inputEnabled);

	// デモモード：乗り込んで来ても、ポーズから戻って来ても「ステージ1」を選ぶ（ステージ選択から下を繰り返す）
	if (AttractMode* attract = AttractMode::GetInstance(); attract->IsEnabled() && inputEnabled) {
		const CockpitConsole::Result pick = CockpitConsole::Result::Stage1;
		switch (attractMenu_.Advance(GetDxCore()->GetDeltaTime(), attract->GetSettings().menuWait, attract->GetSettings().menuConfirmDelay)) {
		case AttractMenuTimer::Step::MoveCursor:
			console_->SelectItem(pick, true);
			break;
		case AttractMenuTimer::Step::Confirm:
			if (result == CockpitConsole::Result::None) {
				console_->SelectItem(pick, false);
				SoundManager::GetInstance()->Play2DSound("se_ui_decide");
				result = pick;
			}
			break;
		default:
			break;
		}
	}
	if (result != CockpitConsole::Result::None) {
		attractMenu_.Reset();
	}

	switch (result) {
	case CockpitConsole::Result::Stage1:
		// 器の間でエーテルを賭けて純度を決め（19 番 §4.7）、戻ったら ③ リフトで縦穴を降りてから StagePlay へ（UpdateDescending）
		StartBet();
		break;
	case CockpitConsole::Result::Loadout:
		StartLoadout();
		break;
	case CockpitConsole::Result::BackToHub:
		reveal_.StartShutdown();   // ②の OUT
		break;
	default:
		break;
	}
}

void HubScene::UpdateDisembarking(float dt) {
	// 降りている間は、何か押したら降り終わった所まで飛ばす（2026-10-24 ユーザー）。ほかの入力は読まない
	if (IsSkipPressed() && !disembark_.IsPreviewing()) {
		FinishDisembark();
		return;
	}
	disembark_.Update(dt);
	if (disembark_.IsFinished()) {
		FinishDisembark();
	}
}

void HubScene::FinishDisembark() {
	// 振り返り終えた姿勢は待機の視点（乗り込みのキー 0）と同じ
	disembark_.Stop();
	boarding_.Stop();
	reveal_.Reset();
	state_ = State::Waiting;
	attractMenu_.Reset();   // デモモードはここで一周。また神殿を見せてから「搭乗」
}

bool HubScene::IsSkipPressed() const {
	// 乗り込み・HUB へ戻る所のスキップ：何か押したら（キー・マウスのボタン・パッドのボタン）。デモモード中・白フェード中は飛ばさない
	if (AttractMode::GetInstance()->IsEnabled() || SceneManager::GetInstance()->IsTransitioning()) {
		return false;
	}
	const InputActionMap* actions = GetInput() ? GetInput()->GetActionMap() : nullptr;
	return actions && actions->AnyInputTriggered();
}

void HubScene::UpdateDescending(float dt) {
	// 降りている間はスキップ（LSHIFT 長押し）だけ読む
	liftDescent_->Update(dt);
	if (liftDescent_->ConsumeReleaseImpact()) {
		camera_->Shake(liftDescent_->GetReleaseShakeIntensity(), liftDescent_->GetReleaseShakeSeconds());
	}
	// デモモードは降下を LSHIFT の長押しのスキップで飛ばす（押し続けている扱い。2026-10-27 ユーザー）。skipDescent が false なら降下を見せる
	const AttractMode* attract = AttractMode::GetInstance();
	const bool attractSkip = attract->IsEnabled() && attract->GetSettings().skipDescent;
	auto* actions = GetInput() ? GetInput()->GetActionMap() : nullptr;
	if (skip_) {
		// スキップの案内は最後に使った機器のキーを出す
		skip_->SetActionMap(actions);
	}
	if (!leaving_ && skip_ && (!attract->IsEnabled() || attractSkip)) {
		const bool held = attractSkip || (actions && actions->IsPressed(static_cast<int>(Action::SkipIntro)));
		if (skip_->Update(dt, held)) {
			// 雲の上から始めるよう印を付けて、白フェードで StagePlay へ（2026-10-19 ユーザー）
			StageStartHandoff handoff = liftDescent_->MakeHandoff();
			handoff.skipToCloudTop = true;
			StageStartHandoff::Store(handoff);
			leaving_ = true;
			if (auto* fade = TransitionManager::GetInstance()->GetTransition<FadeTransition>(TransitionType::Fade)) {
				fade->SetNextFade({ 1.0f, 1.0f, 1.0f }, whiteFadeSeconds_, whiteHoldSeconds_);
			}
			SceneManager::GetInstance()->ChangeScene("STAGEPLAY", TransitionType::Fade, TransitionType::Fade);
			return;
		}
	}
	if (leaving_ || !descentChangesScene_ || !liftDescent_->ShouldChangeScene()) {
		return;
	}
	// 裏の先読みが終わるまで降り続ける（縦穴は何周でも降りられる。位相は差し替えるフレームの値を渡す）。
	// 待ちすぎたら諦めて差し替える（残りはシーンを読む前に同期で済ませる）
	if (SceneManager::GetInstance()->IsPreloading() && !liftDescent_->IsPreloadWaitOver()) {
		return;
	}

	// ③ の切れ目：縦穴の位相・速さ・灯りを StagePlay へ渡して差し替える（16 番 §4.2。アセットは降下中に先読み済み）。
	// 組み合わせ表は覆う・開くともシーン（None / None）なので暗転せずに差し替わる。StagePlay は StageStartPart が続きを降りる（F3）
	StageStartHandoff handoff = liftDescent_->MakeHandoff();
	const CockpitReveal::State st = reveal_.Evaluate();
	handoff.cockpitLightLevel = st.lightLevel;
	handoff.revealAmount = st.reveal;
	handoff.sunScale = liftDescent_->GetSunScale();
	// 視点（コクピットの中の視点＝乗り込みの最後の姿勢）と光は今のフレームの値をそのまま渡す
	const HubBoardingSequence::Pose pose = boarding_.Evaluate(boarding_.GetEndTime());
	handoff.eyeOffset = pose.eye;
	handoff.eyeYaw = pose.yaw;
	handoff.eyePitch = pose.pitch;
	handoff.fovY = DegToRad(fovYDegrees_);
	if (auto* lm = LightManager::GetInstance(); lm && lm->GetDirectionalLightData()) {
		const auto* light = lm->GetDirectionalLightData();
		handoff.sunDirection = light->direction;
		handoff.sunColor = light->color;
		handoff.sunIntensity = light->intensity;
	}
	handoff.iblPath = GetObject3DManager()->GetEnvironmentTexturePath();
	StageStartHandoff::Store(handoff);
	leaving_ = true;
	SceneManager::GetInstance()->ChangeScene("STAGEPLAY");
}

void HubScene::Draw() {
	auto* commandList = GetDxCore()->GetCommandList();

	if (state_ == State::Betting) {
		etherBet_->Draw();
		return;
	}

	// 機体設定で神殿を消している間は、空・神殿・床・リフト・表示板の代わりに暗い背景を描く
	const bool loadoutBackdrop = state_ == State::Loadout && !loadoutView_.templeVisible;

	// 表示板の中身を RenderTexture へ（RTV とビューポートを切り替えるので、シーンの RT を描き始める前に）
	if (hatchSign_ && !loadoutBackdrop) {
		hatchSign_->RenderSignTexture(commandList);
	}
	// 鏡の床に映す物を反射 RT へ（これも RT を切り替えるので、シーンの RT を描き始める前に）
	if (temple_ && !loadoutBackdrop) {
		temple_->RenderReflection(*camera_);
	}

	// シーンの RT とビューポートを戻す（シーン RT は描画解像度）
	const Vector2 renderSize = { static_cast<float>(GetDxCore()->GetRenderWidth()), static_cast<float>(GetDxCore()->GetRenderHeight()) };
	D3D12_VIEWPORT viewport{ 0.0f, 0.0f, renderSize.x, renderSize.y, 0.0f, 1.0f };
	D3D12_RECT scissor{ 0, 0, static_cast<LONG>(renderSize.x), static_cast<LONG>(renderSize.y) };
	// メニュー・コンソールの配置は UI の仮想解像度
	const Vector2 screen = GetScreenSize();
	commandList->RSSetViewports(1, &viewport);
	commandList->RSSetScissorRects(1, &scissor);

	// 空を最初に描く（深度書き込みなしの ReadOnly DSV）
	auto rtvHandle = Game::GetPostEffect()->GetSceneRenderTarget()->GetRTVHandle();
	auto readOnlyDsv = GetDxCore()->GetReadOnlyDsvHandle();
	commandList->OMSetRenderTargets(1, &rtvHandle, false, &readOnlyDsv);
	TextRenderer* tr = TextRenderer::GetInstance();
	if (loadoutBackdrop) {
		// 背景は文字の仕組みの四角で、3D より先に描き切る（深度は書かないので機体が上に乗る）
		if (tr->IsInitialized()) {
			loadoutScreen_->DrawBackdrop(screen, *camera_, mech_->GetPosition(), loadoutSequence_.GetFloorRingRadius(), loadoutTime_);
			tr->Flush();
		}
	} else {
		GetSkyboxManager()->DrawSetting();
		if (skybox_) {
			skybox_->Draw(GetDxCore());
		}
	}

	auto normalDsv = GetDxCore()->GetDsvHandle();
	commandList->OMSetRenderTargets(1, &rtvHandle, false, &normalDsv);
	GetObject3DManager()->DrawSetting();
	LightManager::GetInstance()->BindLights(commandList);
	if (temple_ && !loadoutBackdrop) {
		temple_->Draw(GetDxCore());
	}
	if (liftDescent_ && !loadoutBackdrop) {
		liftDescent_->Draw(GetDxCore());
	}
	if (mech_) {
		mech_->Draw(GetDxCore());
	}
	// 機体設定：今の装備（体が見えている間だけ描く）
	if (state_ == State::Loadout && loadoutAttachments_) {
		loadoutAttachments_->Draw(GetDxCore());
	}
	// 鏡の床は不透明物の後（ルートシグネチャを替えるので、表示板の前に Object3D を貼り直す）
	if (temple_ && !loadoutBackdrop) {
		temple_->DrawFloor(*camera_);
	}
	GetObject3DManager()->DrawSetting();
	LightManager::GetInstance()->BindLights(commandList);
	// 表示板は半透明なので最後に
	if (hatchSign_ && !loadoutBackdrop) {
		hatchSign_->Draw(GetDxCore());
	}
	// ビームシールド（半透明。ルートシグネチャを替えるので最後に）
	if (state_ == State::Loadout && loadoutAttachments_) {
		loadoutAttachments_->DrawTransparent(*camera_);
	}

	if (!tr->IsInitialized()) {
		return;
	}

	if (state_ == State::Waiting && !boarding_.IsPreviewing()) {
		// 待機のメニュー（決定したら消して乗り込みを見せる）
		menu_.SetPosition({ screen.x * 0.5f, screen.y * kMenuHeightRatio });
		menu_.Draw();
	} else if (state_ == State::Cockpit && console_ && reveal_.GetPhase() != CockpitReveal::Phase::Arriving) {
		const CockpitReveal::State st = reveal_.Evaluate();
		console_->Draw(screen, st.backgroundAlpha, st.menuTime, st.collapse, cockpitTime_, IsGlowAllowed());
	} else if (state_ == State::Descending && console_ && liftDescent_->GetUiCollapse() < 1.0f) {
		// ステージを決めたら UI をシャットダウンと同じ形でたたむ
		const CockpitReveal::State st = reveal_.Evaluate();
		console_->Draw(screen, st.backgroundAlpha, st.menuTime, (std::max)(st.collapse, liftDescent_->GetUiCollapse()),
			cockpitTime_, IsGlowAllowed());
	}
	if (state_ == State::Loadout) {
		// 入るときはステージ選択の UI がブラウン管のように潰れ、戻るときは開く（コクピットの中の視点の間だけ）
		if (!loadoutView_.exterior && console_ && loadoutView_.consoleCollapse < 1.0f) {
			const CockpitReveal::State st = reveal_.Evaluate();
			console_->Draw(screen, st.backgroundAlpha, st.menuTime, (std::max)(st.collapse, loadoutView_.consoleCollapse),
				cockpitTime_, IsGlowAllowed());
		}
		// 文字にブルームをかけると細い字がつぶれるので、機体設定の UI は発光の層に積まない（2026-11-05 ユーザー）
		loadoutScreen_->Draw(screen, loadoutView_.uiTime, loadoutView_.uiCollapse, loadoutAttachments_->GetFlightUnit(), false);
		// 右上の所持エーテル（賭ける画面と同じ枠）。UI と一緒にチラついて出て、戻るときは消える
		if (etherBet_ && loadoutView_.uiTime >= 0.0f) {
			etherBet_->DrawHandPanel(CockpitReveal::Flicker(loadoutView_.uiTime, kHandPanelFlickerSeconds) * (1.0f - loadoutView_.uiCollapse));
		}
	}
	// スキップの案内（左上）。デモモードでも出す（skipDescent ならゲージが溜まって飛ぶ所も見せる）
	if (state_ == State::Descending && skip_ && !leaving_) {
		skip_->Draw(screen.x);
	}
	tr->Flush();
}

bool HubScene::HasBloomSources() const {
	return IsGlowAllowed() && cockpitLighting_ && hatchSign_;
}

void HubScene::DrawBloomSources() {
	if (state_ == State::Betting) {
		etherBet_->DrawBloom();
		return;
	}
	if (mech_ && cockpitLighting_) {
		mech_->DrawBloom(GetDxCore(), cockpitLighting_->GetBloomScale(), cockpitLighting_->IsRevealing());
	}
	if (hatchSign_ && !(state_ == State::Loadout && !loadoutView_.templeVisible)) {
		hatchSign_->DrawBloom(GetDxCore());
	}
	if (liftDescent_) {
		liftDescent_->DrawBloom(GetDxCore(), 1.0f);
	}
	if (state_ == State::Loadout && loadoutAttachments_) {
		loadoutAttachments_->DrawBloom(GetDxCore(), *camera_);
	}
}

bool HubScene::HasExtraIdPassObjects() const {
	return state_ == State::Loadout && loadoutView_.glitch > 0.0f && loadoutView_.glitchMask != GlitchEffect::MaskMode::Screen;
}

void HubScene::DrawExtraIdPassObjects() {
	if (!loadoutAttachments_) {
		return;
	}
	// 付け替え（マスクの中だけ）は替えた部分だけ。神殿を消す・戻す（マスクの外）は機体全体を外す
	if (loadoutView_.glitchMask == GlitchEffect::MaskMode::Inside) {
		static constexpr LoadoutAttachments::Part kSwapParts[] = {
			LoadoutAttachments::Part::MainWeapon, LoadoutAttachments::Part::Shield, LoadoutAttachments::Part::FlightUnit };
		loadoutAttachments_->DrawIdPass(GetDxCore(), kSwapParts[std::clamp(loadoutSwapTab_, 0, kLastLoadoutSwapTab)]);
		return;
	}
	if (AnimatedObject3DInstance* body = mech_ ? mech_->GetBody() : nullptr; body && body->GetVisible()) {
		body->DrawIdPass(GetDxCore());
	}
	loadoutAttachments_->DrawIdPass(GetDxCore(), LoadoutAttachments::Part::All);
}

Camera* HubScene::GetCamera() {
	if (state_ == State::Betting && etherBet_) {
		return etherBet_->GetCamera();
	}
	return camera_.get();
}

void HubScene::ApplyPose() {
	// 視点とハッチ：降りる間（とそのシーク中）は降りる時間軸、コクピットの中（③の降下も）は乗り込みの最後の姿勢、ほかは乗り込み。
	// 機体設定はカメラを外へ切り替えるまではコクピットの中、切り替えた後は機体のまわりのカメラ
	const bool loadoutExterior = state_ == State::Loadout && loadoutView_.exterior;
	const bool cockpitView = state_ == State::Cockpit || state_ == State::Descending
		|| (state_ == State::Loadout && !loadoutExterior);
	HubBoardingSequence::Pose pose{};
	if (state_ == State::Disembarking || disembark_.IsPreviewing()) {
		const HubDisembarkSequence::Pose d = disembark_.GetCurrentPose();
		pose = { d.eye, d.yaw, d.pitch, d.hatchOpenRatio, d.lightScale, d.mech };
	} else if (state_ == State::Entering || entrySequence_.IsPreviewing()) {
		// ハッチは開いて待っている・外の光はそのまま・機体は直立（Offer の時刻 0）
		const HubEntrySequence::Pose e = entrySequence_.GetCurrentPose();
		pose = { e.eye, e.yaw, e.pitch, 1.0f, 1.0f };
	} else {
		pose = cockpitView ? boarding_.Evaluate(boarding_.GetEndTime()) : boarding_.GetCurrentPose();
	}
	const CockpitReveal::State st = reveal_.Evaluate();

	// ③ の降下で機体ごと下がる（カメラ・表示板は機体の原点からの相対なので一緒に下がる）
	mech_->SetPosition({ 0.0f, liftDescent_->GetMechY(), 0.0f });
	const Vector3& origin = mech_->GetPosition();
	camera_->SetFovY(DegToRad(fovYDegrees_));
	camera_->SetTranslate({ origin.x + pose.eye.x, origin.y + pose.eye.y, origin.z + pose.eye.z });
	camera_->SetRotate({ pose.pitch, pose.yaw, 0.0f });
	if (loadoutExterior) {
		Vector3 eye, rotate;
		float fovY = 0.0f;
		loadoutSequence_.GetCamera(origin, eye, rotate, fovY);
		camera_->SetFovY(fovY);
		camera_->SetTranslate(eye);
		camera_->SetRotate(rotate);
	}

	mech_->SetHatchOpenRatio(pose.hatchOpenRatio);
	// 機体設定の外のカメラでは直立（Offer の時刻 0）・胸は閉じる
	mech_->SetPose(loadoutExterior ? HubMechModel::Pose{} : pose.mech);
	// コクピットの中にいる間は本体を描かない（外が透けると全天周のモニターの左右に腕・脚が映り込むため）。
	// 透ける前はコクピットの壁が覆っているので見た目は変わらない。降りる（Disembarking）のはシャットダウンで壁が戻った後。
	// 床の映り込みにも出ない（本体の表示フラグを映り込みも見る。StagePlay の一人称も本体を描かないので、③ の切れ目の前後でそろう）
	mech_->SetBodyHidden(cockpitView);
	mech_->Update();

	// 平行光源の既定 intensity は 0 なので毎フレーム決める。
	// ハッチが閉じるにつれて弱め、外が透ける（全天周囲モニターが外を映す）につれて戻す
	const float revealAmount = cockpitView ? st.reveal : 0.0f;
	const float minLight = boarding_.GetMinLightScale();
	// 縦穴の中では外の光を弱める（床より下へ行くほど）
	const float lightScale = loadoutExterior ? 1.0f
		: (cockpitView ? (minLight + (1.0f - minLight) * revealAmount) * st.sunScale : pose.lightScale) * liftDescent_->GetSunScale();
	if (auto* lm = LightManager::GetInstance(); lm && lm->GetDirectionalLightData()) {
		lm->SetDirectionalLightDirection(kSunLightDirection);
		lm->SetDirectionalLightColor(kSunLightColor);
		lm->SetDirectionalLightIntensity(sunIntensity_ * lightScale);
	}

	// ハッチの表示板。LOCK はコクピットの中にいる間だけ（待機へ戻る暗転で視点が外へ出たら UNLOCK）
	hatchSign_->SetLocked(cockpitView && st.signLocked);
	hatchSign_->SetVisibility(loadoutExterior ? 0.0f : (cockpitView ? st.signAlpha : 1.0f));
	// コクピットの灯り・光る部位（表示板と同じ色）・外を映す六角形
	// 六角形のディゾルブはシェーダの SV_Position（描画解像度のピクセル）で並べるので、描画解像度を渡す
	const Vector2 renderSize = { static_cast<float>(GetDxCore()->GetRenderWidth()), static_cast<float>(GetDxCore()->GetRenderHeight()) };
	cockpitLighting_->Apply(mech_->GetCockpitModel(), st.lightLevel, revealAmount, renderSize, hatchSign_->GetColor());

}

void HubScene::ChangeToTitle() {
	// タイトル ↔ HUB は白フェード（18 番 ⑧）。Fade の既定は黒なので、色と長さを直前に決める
	if (auto* fade = TransitionManager::GetInstance()->GetTransition<FadeTransition>(TransitionType::Fade)) {
		fade->SetNextFade({ 1.0f, 1.0f, 1.0f }, whiteFadeSeconds_, whiteHoldSeconds_);
	}
	SceneManager::GetInstance()->ChangeScene("TITLE");
}

void HubScene::LoadTuning() {
	if (!std::filesystem::exists(kTuningPath)) {
		return;
	}
	const auto result = JsonParser::ParseFile(kTuningPath);
	if (!result.success) {
		return;
	}
	const JsonValue& root = result.value;
	whiteFadeSeconds_ = static_cast<float>(root["whiteFadeSeconds"].AsDouble(whiteFadeSeconds_));
	whiteHoldSeconds_ = static_cast<float>(root["whiteHoldSeconds"].AsDouble(whiteHoldSeconds_));
	fovYDegrees_ = static_cast<float>(root["fovYDegrees"].AsDouble(fovYDegrees_));
	sunIntensity_ = static_cast<float>(root["sunIntensity"].AsDouble(sunIntensity_));
	betFadeSeconds_ = static_cast<float>(root["betFadeSeconds"].AsDouble(betFadeSeconds_));
	betHoldSeconds_ = static_cast<float>(root["betHoldSeconds"].AsDouble(betHoldSeconds_));
	if (etherBet_) {
		etherBet_->LoadTuning(root["etherBet"]);
	}
	if (mech_) {
		mech_->LoadTuning(root["mech"]);
	}
	if (temple_) {
		temple_->LoadTuning(root["temple"]);
	}
	if (liftDescent_) {
		liftDescent_->LoadTuning(root["liftDescent"]);
	}
	boarding_.LoadTuning(root["boarding"]);
	disembark_.LoadTuning(root["disembark"]);
	entrySequence_.LoadTuning(root["entry"]);
	reveal_.LoadTuning(root["cockpitReveal"]);
	if (cockpitLighting_) {
		cockpitLighting_->LoadTuning(root["cockpitLighting"]);
	}
	if (hatchSign_) {
		hatchSign_->LoadTuning(root["hatchSign"]);
	}
	if (console_) {
		console_->LoadTuning(root["cockpitConsole"]);
	}
	loadoutSequence_.LoadTuning(root["loadout"]);
	if (loadoutScreen_) {
		loadoutScreen_->LoadTuning(root["loadoutScreen"]);
	}
}

void HubScene::SaveTuning() const {
	JsonValue root = JsonValue::MakeObject();
	root["whiteFadeSeconds"] = JsonValue(static_cast<double>(whiteFadeSeconds_));
	root["whiteHoldSeconds"] = JsonValue(static_cast<double>(whiteHoldSeconds_));
	root["fovYDegrees"] = JsonValue(static_cast<double>(fovYDegrees_));
	root["sunIntensity"] = JsonValue(static_cast<double>(sunIntensity_));
	root["betFadeSeconds"] = JsonValue(static_cast<double>(betFadeSeconds_));
	root["betHoldSeconds"] = JsonValue(static_cast<double>(betHoldSeconds_));
	if (etherBet_) {
		etherBet_->SaveTuning(root["etherBet"]);
	}
	if (mech_) {
		mech_->SaveTuning(root["mech"]);
	}
	if (temple_) {
		temple_->SaveTuning(root["temple"]);
	}
	if (liftDescent_) {
		liftDescent_->SaveTuning(root["liftDescent"]);
	}
	boarding_.SaveTuning(root["boarding"]);
	disembark_.SaveTuning(root["disembark"]);
	entrySequence_.SaveTuning(root["entry"]);
	reveal_.SaveTuning(root["cockpitReveal"]);
	if (cockpitLighting_) {
		cockpitLighting_->SaveTuning(root["cockpitLighting"]);
	}
	if (hatchSign_) {
		hatchSign_->SaveTuning(root["hatchSign"]);
	}
	if (console_) {
		console_->SaveTuning(root["cockpitConsole"]);
	}
	loadoutSequence_.SaveTuning(root["loadout"]);
	if (loadoutScreen_) {
		loadoutScreen_->SaveTuning(root["loadoutScreen"]);
	}
	JsonWriter::WriteFile(kTuningPath, root, { true, kTuningJsonIndentWidth });
}

void HubScene::OnImGuiTuning() {
#ifdef _DEBUG
	if (ImGui::Button("Save Tuning")) {
		SaveTuning();
	}
	ImGui::SameLine();
	if (ImGui::Button("Reload Tuning")) {
		LoadTuning();
	}
	ImGui::SameLine();
	ImGui::TextDisabled("%s", kTuningPath);
	static const char* kStateNames[] = { "Entering", "Waiting", "Boarding", "Cockpit", "Disembarking", "Descending", "Betting", "Loadout" };
	static const char* kEntryNames[] = { "Temple", "Cockpit", "Disembark" };
	ImGui::Text("State: %s  (entry: %s)", kStateNames[static_cast<int>(state_)],
		kEntryNames[static_cast<int>(entry_)]);

	ImGui::SeparatorText("To Title (white fade)");
	ImGui::DragFloat("White Fade (s)", &whiteFadeSeconds_, 0.05f, 0.05f, 5.0f);
	ImGui::DragFloat("White Hold (s)", &whiteHoldSeconds_, 0.05f, 0.0f, 5.0f);

	ImGui::SeparatorText("View");
	ImGui::DragFloat("FovY (deg)", &fovYDegrees_, 0.5f, 20.0f, 110.0f);
	ImGui::DragFloat("Sun Intensity", &sunIntensity_, 0.01f, 0.0f, 5.0f);

	if (mech_ && ImGui::CollapsingHeader("Mech")) {
		mech_->OnImGui();
	}
	if (temple_ && ImGui::CollapsingHeader("Temple (17 H1/H2)")) {
		temple_->OnImGui();
	}
	if (ImGui::CollapsingHeader("Entry from Title (18-8)")) {
		// 最後まで再生すると待機へ（本番と同じ）
		if (ImGui::Button("Play##Entry")) {
			boarding_.Stop();
			disembark_.Stop();
			reveal_.Reset();
			entrySequence_.Start(boarding_.GetHomeKey());
			state_ = State::Entering;
		}
		ImGui::SameLine();
		if (ImGui::Button("Stop##Entry")) {
			entrySequence_.Stop();
			state_ = State::Waiting;
		}
		entrySequence_.OnImGui(boarding_.GetHomeKey());
	}
	if (ImGui::CollapsingHeader("Boarding (18 OUT-1)")) {
		// 最後まで再生するとコクピットの起動へ進む（本番と同じ）
		if (ImGui::Button("Play")) {
			reveal_.Reset();
			boarding_.Start();
			state_ = State::Boarding;
		}
		ImGui::SameLine();
		if (ImGui::Button("Stop")) {
			boarding_.Stop();
			reveal_.Reset();
			state_ = State::Waiting;
		}
		boarding_.OnImGui();
	}
	if (ImGui::CollapsingHeader("Cockpit Reveal (18 IN-1 / OUT-2)", ImGuiTreeNodeFlags_DefaultOpen)) {
		if (ImGui::Button("Boot")) {
			EnterCockpit();
		}
		ImGui::SameLine();
		if (ImGui::Button("Shutdown") && state_ == State::Cockpit) {
			reveal_.StartShutdown();
		}
		ImGui::SameLine();
		// ⑦の入口と同じ：真っ暗なコクピットから灯りを点けて降りる
		if (ImGui::Button("Arrive")) {
			EnterArrive();
		}
		reveal_.OnImGui();
	}
	if (ImGui::CollapsingHeader("Disembark (18 IN-2)")) {
		// 最後まで再生すると待機へ戻る（本番と同じ）
		if (ImGui::Button("Play##Disembark")) {
			reveal_.Reset();
			disembark_.Start(boarding_.GetHomeKey(), boarding_.GetMinLightScale());
			state_ = State::Disembarking;
		}
		ImGui::SameLine();
		if (ImGui::Button("Stop##Disembark")) {
			disembark_.Stop();
			boarding_.Stop();
			reveal_.Reset();
			state_ = State::Waiting;
		}
		disembark_.OnImGui(boarding_.GetHomeKey(), boarding_.GetMinLightScale());
	}
	if (liftDescent_ && ImGui::CollapsingHeader("Lift Descent (16 F2 / 18-3 OUT)")) {
		// 本番と同じくコクピットの中から降りる。Reset で床の高さのコクピットへ戻す
		if (ImGui::Button("Play##Lift")) {
			if (state_ != State::Cockpit) {
				EnterCockpit();
			}
			StartDescent();
		}
		ImGui::SameLine();
		if (ImGui::Button("Reset##Lift")) {
			liftDescent_->Reset();
			if (state_ == State::Descending) {
				state_ = State::Cockpit;
			}
		}
		ImGui::SameLine();
		ImGui::Checkbox("Change Scene at End", &descentChangesScene_);
		liftDescent_->OnImGui();
	}
	if (etherBet_ && ImGui::CollapsingHeader("Ether Bet (19 4.7)")) {
		// 器の間へ（コクピットの中から。本番と同じ黒フェード）
		if (ImGui::Button("Enter##EtherBet") && state_ == State::Cockpit && !SceneManager::GetInstance()->IsTransitioning()) {
			StartBet();
		}
		ImGui::SameLine();
		ImGui::TextDisabled("(Cockpit state only)");
		ImGui::DragFloat("Bet Fade (s)", &betFadeSeconds_, 0.05f, 0.05f, 5.0f);
		ImGui::DragFloat("Bet Hold (s)", &betHoldSeconds_, 0.05f, 0.0f, 5.0f);
		etherBet_->OnImGui();
	}
	if (ImGui::CollapsingHeader("Loadout (20)")) {
		// 機体設定へ（コクピットの中から。本番と同じ）
		if (ImGui::Button("Enter##Loadout") && state_ == State::Cockpit && !SceneManager::GetInstance()->IsTransitioning()) {
			StartLoadout();
		}
		ImGui::SameLine();
		if (ImGui::Button("Leave##Loadout")) {
			loadoutSequence_.StartLeave();
		}
		ImGui::SameLine();
		if (ImGui::Button("Swap Glitch##Loadout")) {
			loadoutSequence_.StartSwap();
		}
		ImGui::SameLine();
		ImGui::TextDisabled("(Enter: Cockpit state only)");
		loadoutSequence_.OnImGui();
		if (loadoutScreen_ && ImGui::TreeNode("Screen##Loadout")) {
			loadoutScreen_->OnImGui();
			ImGui::TreePop();
		}
		// 飛行ユニットの付ける所（ステージの「Flight Unit (20 3)」と同じ。Save で FlightUnit.json へ）。
		// ここでは技を動かさないので、ファンネルの砲身は付ける所の前を向いたまま
		if (loadoutAttachments_ && ImGui::TreeNode("Flight Unit Models (FlightUnit.json)##Loadout")) {
			loadoutAttachments_->OnImGuiFlightUnit();
			ImGui::TreePop();
		}
	}
	if (cockpitLighting_ && ImGui::CollapsingHeader("Cockpit Lighting / Hex")) {
		cockpitLighting_->OnImGui();
	}
	if (hatchSign_ && ImGui::CollapsingHeader("Hatch Sign")) {
		hatchSign_->OnImGui();
	}
	if (console_ && ImGui::CollapsingHeader("Cockpit Console (stage select UI)")) {
		console_->OnImGui();
	}
#endif // _DEBUG
}
