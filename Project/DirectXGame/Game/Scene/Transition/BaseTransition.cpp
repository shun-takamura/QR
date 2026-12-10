#include "BaseTransition.h"

#include <utility>
#include "DirectXCore.h"
#include <algorithm>

using namespace ArcanaEngine;

namespace {
	// DirectXCore が無いときに 1 フレームの時間を出すのに使うフレームレート [fps]
	constexpr float kFallbackFrameRate = 60.0f;
}

void BaseTransition::Initialize(SpriteManager* spriteManager, DirectXCore* dxCore,
	float screenWidth, float screenHeight) {
	spriteManager_ = spriteManager;
	dxCore_        = dxCore;
	screenWidth_   = screenWidth;
	screenHeight_  = screenHeight;
	OnInitialize();
}

void BaseTransition::ResetToIdle() {
	state_ = TransitionState::kNone;
	isTransitioning_ = false;
	skipRequested_ = false;
	currentTime_ = 0.0f;
	holdTime_ = 0.0f;
}

bool BaseTransition::BeginCover(TransitionState startState, std::function<void()> onSceneChange, bool playReveal) {
	if (isTransitioning_) {
		return false;
	}
	skipRequested_ = false;

	isTransitioning_ = true;
	state_ = startState;
	currentTime_ = 0.0f;
	holdTime_ = 0.0f;
	sceneChangeTriggered_ = false;
	onSceneChange_ = std::move(onSceneChange);
	playReveal_ = playReveal;
	OnStartCover();
	return true;
}

void BaseTransition::Start(std::function<void()> onSceneChange, bool playReveal) {
	BeginCover(TransitionState::kFadeIn, std::move(onSceneChange), playReveal);
}

void BaseTransition::StartReveal() {
	skipRequested_ = false;
	isTransitioning_ = true;
	state_ = TransitionState::kFadeOut;
	currentTime_ = 0.0f;
	sceneChangeTriggered_ = true;
	onSceneChange_ = nullptr;
	playReveal_ = true;
	SetFullyCovered();
	UpdateVisual();
}

void BaseTransition::StartCovered(std::function<void()> onSceneChange, bool playReveal) {
	if (!BeginCover(TransitionState::kHold, std::move(onSceneChange), playReveal)) {
		return;
	}
	SetFullyCovered();
	UpdateVisual();
}

void BaseTransition::Update() {
	if (isTransitioning_) {
		const float dt = GetStepDeltaTime();
		currentTime_ += dt;

		switch (state_) {
		case TransitionState::kFadeIn:
			// スキップ：覆い切った所へ飛ぶ（次のフレームでシーンを差し替える）
			if (skipRequested_) {
				SetFullyCovered();
			}
			if (skipRequested_ || UpdateCover(dt)) {
				state_ = TransitionState::kHold;
				currentTime_ = 0.0f;
				holdTime_ = 0.0f;
			}
			break;

		case TransitionState::kHold:
			// 覆い切った絵を1フレーム出した次のフレームでシーンを差し替える。
			// 差し替え（ロード）は同期なので、戻ってきた時点でロード完了。Hold の秒数はここから数える
			if (!sceneChangeTriggered_) {
				sceneChangeTriggered_ = true;
				if (onSceneChange_) {
					onSceneChange_();
				}
				break;
			}
			holdTime_ += dt;
			if (holdTime_ >= holdDuration_) {
				if (playReveal_) {
					state_ = TransitionState::kFadeOut;
					currentTime_ = 0.0f;
				} else {
					Finish();
				}
			}
			break;

		case TransitionState::kFadeOut:
			// スキップ：そこで開き切る
			if (skipRequested_ || UpdateReveal(dt)) {
				Finish();
			}
			break;

		default:
			break;
		}
	}

	UpdateVisual();
}

float BaseTransition::GetStepDeltaTime() const {
	const float dt = dxCore_ ? dxCore_->GetDeltaTime() : (1.0f / kFallbackFrameRate);
	return (std::min)(dt, kMaxStepDeltaTime);
}

void BaseTransition::Finish() {
	state_ = TransitionState::kNone;
	isTransitioning_ = false;
	skipRequested_ = false;
	OnFinished();
}
