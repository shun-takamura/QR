#include "RailCameraController.h"

#include "Camera.h"
#include "SplineCurveActor.h"
#include "CameraRotKey.h"
#include "Quaternion.h"

#include <algorithm>
#include <cmath>
#include "MathUtility.h"
#include "Easing.h"

using namespace ArcanaEngine;

namespace {
	// 向きが決まらない時の向き（+Z）
	constexpr Vector3 kNormalizeFallbackDir{ 0.0f, 0.0f, 1.0f };
	// 最低高さのなめらかさの下限（0 割りを防ぐ）[m]
	constexpr float kMinYSoftnessFloor = 1e-4f;
	// これより短いピッチのフェード・回転キーの間隔は 0 とみなす
	constexpr float kNearZeroProgress = 1e-6f;

}

void RailCameraController::Initialize(Camera* camera) {
	camera_ = camera;
}

void RailCameraController::Update(float deltaTime) {
	if (!camera_ || !cameraPath_) {
		return;
	}

	if (!paused_) {
		progress_ += speed_ * deltaTime;
		if (loop_) {
			progress_ -= std::floor(progress_);
		} else {
			progress_ = std::clamp(progress_, 0.0f, 1.0f);
		}
	}

	Vector3 eye = cameraPath_->Sample(progress_);
	if (minYEnabled_ && progress_ >= minYStartT_ && progress_ <= minYEndT_) {
		// なめらかな max(y, minY)。y が minY より十分上なら y のまま
		const float d = eye.y - minY_;
		const float k = (std::max)(minYSoftness_, kMinYSoftnessFloor);
		eye.y = minY_ + 0.5f * (d + std::sqrt(d * d + k * k));
	}

	// ----- 向き：回転キー列を評価（無ければ接線方向を向く保険）-----
	Vector3 euler{ 0.0f, 0.0f, 0.0f };
	const size_t n = rotKeys_ ? rotKeys_->size() : 0;

	if (n == 0) {
		// スプライン接線方向を向く（roll=0）。オーサリング前でも前を向くための保険。
		// 接線を出すために前後を見る進み具合の幅
		constexpr float kTangentSampleStep = 0.01f;
		const Vector3 p0 = cameraPath_->Sample((std::min)(progress_, 1.0f - kTangentSampleStep));
		const Vector3 p1 = cameraPath_->Sample((std::min)(progress_ + kTangentSampleStep, 1.0f));
		const Vector3 fwd = SafeNormalize(Subtract(p1, p0), kNormalizeFallbackDir);
		euler = { -std::asin(std::clamp(fwd.y, -1.0f, 1.0f)),
				  std::atan2(fwd.x, fwd.z),
				  0.0f };
		if (pitchBias_ != 0.0f && progress_ >= pitchStartT_ && progress_ <= pitchEndT_) {
			float w = 1.0f;
			if (pitchFadeT_ > kNearZeroProgress) {
				const float edge = (std::min)(progress_ - pitchStartT_, pitchEndT_ - progress_) / pitchFadeT_;
				const float u = std::clamp(edge, 0.0f, 1.0f);
				w = Easing::SmoothStep01(u);
			}
			euler.x += pitchBias_ * w;
		}
	} else if (n == 1) {
		euler = (*rotKeys_)[0]->rotate_;
	} else {
		const auto& keys = *rotKeys_;
		if (progress_ <= keys[0]->t_) {
			euler = keys[0]->rotate_;
		} else if (progress_ >= keys[n - 1]->t_) {
			euler = keys[n - 1]->rotate_;
		} else {
			// progress_ を挟む区間 [keyA,keyB] を探す（t 昇順前提）
			size_t i = 0;
			for (; i + 1 < n; ++i) {
				if (progress_ < keys[i + 1]->t_) {
					break;
				}
			}
			const CameraRotKey* keyA = keys[i].get();
			const CameraRotKey* keyB = keys[i + 1].get();
			const float denom = keyB->t_ - keyA->t_;
			float u = denom > kNearZeroProgress ? (progress_ - keyA->t_) / denom : 0.0f;
			u = std::clamp(u, 0.0f, 1.0f);
			const float uu = keyA->easeToNext_.Evaluate(u);
			const Quaternion q = Slerp(QuaternionFromEulerAxes(keyA->rotate_),
									   QuaternionFromEulerAxes(keyB->rotate_), uu);
			euler = EulerFromQuaternion(q);
		}
	}

	camera_->SetTranslate(eye);
	camera_->SetRotate(euler);
}
