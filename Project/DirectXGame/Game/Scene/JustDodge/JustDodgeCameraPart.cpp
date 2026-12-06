#include "JustDodgeCameraPart.h"
#include "MathUtility.h"
#include "Camera.h"
#include "Json/JsonValue.h"

#include <algorithm>
#include <cmath>

#ifdef _DEBUG
#include "imgui.h"
#endif

namespace {
	// これより短い時間・距離は 0 とみなす
	constexpr float kNearZero = 1e-4f;
	// smoothstep の 3 − 2t の 3
	constexpr float kSmoothStepCubic = 3.0f;

	/// <summary>0〜1 を smoothstep にかける</summary>
	/// <param name="u">入力（0〜1 に切る）</param>
	/// <returns>なめらかな 0〜1</returns>
	float SmoothStep(float u) {
		u = std::clamp(u, 0.0f, 1.0f);
		return u * u * (kSmoothStepCubic - 2.0f * u);
	}

	/// <summary>角度を短い方へ補間する</summary>
	/// <param name="a">始めの角度 [rad]</param>
	/// <param name="b">終わりの角度 [rad]</param>
	/// <param name="t">割合</param>
	/// <returns>補間した角度 [rad]</returns>
	float LerpAngle(float a, float b, float t) {
		float d = b - a;
		while (d > kPi) {
			d -= kTwoPi;
		}
		while (d < -kPi) {
			d += kTwoPi;
		}
		return a + d * t;
	}

	/// <summary>長さ 1 にする（短すぎる時は fallback）</summary>
	Vector3 NormalizeOr(const Vector3& v, const Vector3& fallback) {
		const float len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
		if (len < kNearZero) {
			return fallback;
		}
		return { v.x / len, v.y / len, v.z / len };
	}

	/// <summary>数をあれば読む</summary>
	void ReadFloat(const JsonValue& j, const char* key, float& v) {
		v = static_cast<float>(j[key].AsDouble(v));
	}
}

void JustDodgeCameraPart::Begin() {
	state_ = State::In;
	timer_ = 0.0f;
	hasLast_ = false;
}

void JustDodgeCameraPart::Release() {
	if (state_ != State::In && state_ != State::Hold) {
		return;
	}
	outFrom_ = Weight();
	state_ = hasLast_ ? State::Out : State::Idle;
	timer_ = 0.0f;
}

void JustDodgeCameraPart::Reset() {
	state_ = State::Idle;
	timer_ = 0.0f;
	hasLast_ = false;
}

float JustDodgeCameraPart::Weight() const {
	switch (state_) {
		case State::In: {
			return (fadeIn_ > kNearZero) ? SmoothStep(timer_ / fadeIn_) : 1.0f;
		}
		case State::Hold: {
			return 1.0f;
		}
		case State::Out: {
			return outFrom_ * (1.0f - ((fadeOut_ > kNearZero) ? SmoothStep(timer_ / fadeOut_) : 1.0f));
		}
		default: {
			return 0.0f;
		}
	}
}

void JustDodgeCameraPart::Update(float dt) {
	if (state_ == State::Idle) {
		return;
	}
	timer_ += dt;
	if (state_ == State::In && timer_ >= fadeIn_) {
		state_ = State::Hold;
		timer_ = 0.0f;
	} else if (state_ == State::Out && timer_ >= fadeOut_) {
		state_ = State::Idle;
		timer_ = 0.0f;
	}
}

void JustDodgeCameraPart::Apply(Camera* camera, const Vector3& playerPos, const Vector3* targetPos, bool horizontal) {
	if (!camera || state_ == State::Idle) {
		return;
	}
	const Vector3 curEye = camera->GetTranslate();
	const Vector3 curRot = camera->GetRotate();

	// 入る・保つ間は毎フレーム構図を作り直す（相手・自機が動いても付いていく）。出る間は最後の構図から戻す
	if (state_ != State::Out) {
		Vector3 target{ 0.0f, 0.0f, 0.0f };
		if (targetPos) {
			target = *targetPos;
		} else {
			const Matrix4x4 rot = MakeCameraRotateMatrix(curRot);
			target = {
				playerPos.x + rot.m[2][0] * fallbackDistance_,
				playerPos.y + rot.m[2][1] * fallbackDistance_,
				playerPos.z + rot.m[2][2] * fallbackDistance_,
			};
		}
		Vector3 toTarget{ target.x - playerPos.x, target.y - playerPos.y, target.z - playerPos.z };
		if (horizontal) {
			toTarget.y = 0.0f;
		}
		const float dist = std::sqrt(toTarget.x * toTarget.x + toTarget.y * toTarget.y + toTarget.z * toTarget.z);
		const Vector3 fwd = NormalizeOr(toTarget, { 0.0f, 0.0f, 1.0f });
		// 右＝上×前（左手系）。前がほぼ真上・真下の時は x 軸
		const Vector3 rgt = NormalizeOr({ fwd.z, 0.0f, -fwd.x }, { 1.0f, 0.0f, 0.0f });

		const Vector3 eye{
			playerPos.x - fwd.x * back_ + rgt.x * side_,
			playerPos.y - fwd.y * back_ + height_,
			playerPos.z - fwd.z * back_ + rgt.z * side_,
		};
		// 見る点は自機と相手の間（カメラが右にずれているので、手前の自機は左・奥の相手は右に写る）
		const float lookDist = (std::min)(dist * lookRatio_, lookMaxDistance_);
		const Vector3 look{
			playerPos.x + fwd.x * lookDist,
			playerPos.y + fwd.y * lookDist + lookHeight_,
			playerPos.z + fwd.z * lookDist,
		};
		const Vector3 dir = NormalizeOr({ look.x - eye.x, look.y - eye.y, look.z - eye.z }, fwd);
		lastEye_ = eye;
		lastYaw_ = std::atan2(dir.x, dir.z);
		lastPitch_ = -std::asin(std::clamp(dir.y, -1.0f, 1.0f));
		hasLast_ = true;
	}
	if (!hasLast_) {
		return;
	}

	const float w = Weight();
	camera->SetTranslate({
		curEye.x + (lastEye_.x - curEye.x) * w,
		curEye.y + (lastEye_.y - curEye.y) * w,
		curEye.z + (lastEye_.z - curEye.z) * w,
	});
	camera->SetRotate({
		LerpAngle(curRot.x, lastPitch_, w),
		LerpAngle(curRot.y, lastYaw_, w),
		LerpAngle(curRot.z, 0.0f, w),
	});
	camera->SetFovY(camera->GetFovY() + fovAdd_ * w);
	camera->Update();
}

void JustDodgeCameraPart::LoadFromJson(const JsonValue& j) {
	if (!j.IsObject()) {
		return;
	}
	ReadFloat(j, "fadeIn", fadeIn_);
	ReadFloat(j, "fadeOut", fadeOut_);
	ReadFloat(j, "back", back_);
	ReadFloat(j, "side", side_);
	ReadFloat(j, "height", height_);
	ReadFloat(j, "lookRatio", lookRatio_);
	ReadFloat(j, "lookMaxDistance", lookMaxDistance_);
	ReadFloat(j, "lookHeight", lookHeight_);
	ReadFloat(j, "fovAdd", fovAdd_);
	ReadFloat(j, "fallbackDistance", fallbackDistance_);
}

JsonValue JustDodgeCameraPart::ToJson() const {
	JsonValue j = JsonValue::MakeObject();
	j["fadeIn"] = static_cast<double>(fadeIn_);
	j["fadeOut"] = static_cast<double>(fadeOut_);
	j["back"] = static_cast<double>(back_);
	j["side"] = static_cast<double>(side_);
	j["height"] = static_cast<double>(height_);
	j["lookRatio"] = static_cast<double>(lookRatio_);
	j["lookMaxDistance"] = static_cast<double>(lookMaxDistance_);
	j["lookHeight"] = static_cast<double>(lookHeight_);
	j["fovAdd"] = static_cast<double>(fovAdd_);
	j["fallbackDistance"] = static_cast<double>(fallbackDistance_);
	return j;
}

bool JustDodgeCameraPart::OnImGui() {
	bool changed = false;
#ifdef _DEBUG
	static const char* kStateNames[] = { "Idle", "In", "Hold", "Out" };
	ImGui::Text("State %s  weight %.2f", kStateNames[static_cast<int>(state_)], Weight());
	changed |= ImGui::DragFloat("Fade In", &fadeIn_, 0.01f, 0.0f, 2.0f, "%.2f");
	changed |= ImGui::DragFloat("Fade Out", &fadeOut_, 0.01f, 0.0f, 2.0f, "%.2f");
	changed |= ImGui::DragFloat("Back (m)", &back_, 0.05f, -20.0f, 40.0f, "%.2f");
	changed |= ImGui::DragFloat("Side (m)", &side_, 0.05f, -20.0f, 20.0f, "%.2f");
	changed |= ImGui::DragFloat("Height (m)", &height_, 0.05f, -10.0f, 20.0f, "%.2f");
	changed |= ImGui::DragFloat("Look Ratio", &lookRatio_, 0.01f, 0.0f, 1.0f, "%.2f");
	changed |= ImGui::DragFloat("Look Max Distance (m)", &lookMaxDistance_, 0.1f, 0.0f, 100.0f, "%.1f");
	changed |= ImGui::DragFloat("Look Height (m)", &lookHeight_, 0.05f, -10.0f, 20.0f, "%.2f");
	changed |= ImGui::DragFloat("FovY Add (rad)", &fovAdd_, 0.005f, -1.0f, 1.0f, "%.3f");
	changed |= ImGui::DragFloat("Fallback Distance (m)", &fallbackDistance_, 0.5f, 1.0f, 300.0f, "%.1f");
#endif
	return changed;
}
