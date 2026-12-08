#include "BossLockOnMarker.h"
#include "MathUtility.h"
#include "Json/JsonTuningIO.h"
#include "SpriteInstance.h"
#include "Camera.h"
#include "SoundManager.h"
#include "WindowsApplication.h"

#include <algorithm>
#include <cmath>
#include <string>

#ifdef _DEBUG
#include "imgui.h"
#endif

namespace {
	// 中心を指す三角（下向き＝上に置いた時に中心を指す）と中心の輪。gen_lockon_textures.py で作る
	constexpr const char* kChevronTexture = "Resources/Textures/lockon_chevron.dds";
	constexpr const char* kCoreTexture = "Resources/Textures/lockon_ring.dds";
	// 輪の中の白い点
	constexpr const char* kPipTexture = "Resources/Textures/circle.dds";
	// ロックオンに入った時・外した時の音（Game.cpp の LoadGameSounds で読み込んだ名前）
	constexpr const char* kSeLockOn = "se_ui_decide";
	constexpr const char* kSeLockOff = "se_ui_cancel";
	// これより短い時間・距離は 0 とみなす
	constexpr float kNearZero = 1e-4f;
	// 4 つの三角の間の角度 [rad]
	constexpr float kChevronStepAngle = kPi * 0.5f;

	/// <summary>0〜1 を ease-out（3 次）にかける</summary>
	/// <param name="u">入力（0〜1 に切る）</param>
	/// <returns>なめらかに止まる 0〜1</returns>
	float EaseOutCubic(float u) {
		u = std::clamp(u, 0.0f, 1.0f);
		const float inv = 1.0f - u;
		return 1.0f - inv * inv * inv;
	}
}

BossLockOnMarker::BossLockOnMarker() = default;
BossLockOnMarker::~BossLockOnMarker() = default;

void BossLockOnMarker::Initialize(SpriteManager* spriteManager) {
	if (!spriteManager) {
		return;
	}
	for (int i = 0; i < kChevronCount; ++i) {
		chevrons_[i] = std::make_unique<SpriteInstance>();
		chevrons_[i]->Initialize(spriteManager, kChevronTexture, "BossLockOnChevron" + std::to_string(i));
		// 真ん中を回転の中心にして、90 度ずつ回して上・右・下・左に置く（どれも中心を指す）
		chevrons_[i]->SetAnchorPoint({ 0.5f, 0.5f });
		chevrons_[i]->SetColor(chevronColor_);
	}
	core_ = std::make_unique<SpriteInstance>();
	core_->Initialize(spriteManager, kCoreTexture, "BossLockOnCore");
	core_->SetAnchorPoint({ 0.5f, 0.5f });
	core_->SetColor(coreColor_);
	pip_ = std::make_unique<SpriteInstance>();
	pip_->Initialize(spriteManager, kPipTexture, "BossLockOnPip");
	pip_->SetAnchorPoint({ 0.5f, 0.5f });
	pip_->SetColor(pipColor_);
	Reset();
}

void BossLockOnMarker::Reset() {
	wasLockOn_ = false;
	onScreen_ = false;
	engageTime_ = -1.0f;
	releaseTime_ = -1.0f;
	spin_ = 0.0f;
}

bool BossLockOnMarker::ProjectToScreen(const Vector3& world, const Camera* camera, Vector2& outPx, float& outClipW) {
	const Matrix4x4& vp = camera->GetViewProjectionMatrix();
	const float cx = world.x * vp.m[0][0] + world.y * vp.m[1][0] + world.z * vp.m[2][0] + vp.m[3][0];
	const float cy = world.x * vp.m[0][1] + world.y * vp.m[1][1] + world.z * vp.m[2][1] + vp.m[3][1];
	const float cw = world.x * vp.m[0][3] + world.y * vp.m[1][3] + world.z * vp.m[2][3] + vp.m[3][3];
	if (cw <= kNearZero) {
		return false;
	}
	const float ndcX = cx / cw;
	const float ndcY = cy / cw;
	outPx.x = (ndcX * 0.5f + 0.5f) * static_cast<float>(WindowsApplication::kUIWidth);
	outPx.y = (1.0f - (ndcY * 0.5f + 0.5f)) * static_cast<float>(WindowsApplication::kUIHeight);
	outClipW = cw;
	return true;
}

bool BossLockOnMarker::ComputeAppearance(float& outScale, float& outAlpha) const {
	if (engageTime_ >= 0.0f) {
		// 入った：大きい所から縮んで、見えてくる
		const float u = (engageSeconds_ > kNearZero) ? engageTime_ / engageSeconds_ : 1.0f;
		const float e = EaseOutCubic(u);
		outScale = engageStartScale_ + (1.0f - engageStartScale_) * e;
		outAlpha = std::clamp(u, 0.0f, 1.0f);
		return true;
	}
	if (releaseTime_ >= 0.0f) {
		// 外した：広がりながら消える
		const float u = (releaseSeconds_ > kNearZero) ? releaseTime_ / releaseSeconds_ : 1.0f;
		if (u >= 1.0f) {
			return false;
		}
		outScale = 1.0f + (releaseEndScale_ - 1.0f) * EaseOutCubic(u);
		outAlpha = 1.0f - u;
		return true;
	}
	return false;
}

void BossLockOnMarker::Update(float dt, bool lockOn, const Vector3* targetWorld, const Camera* camera) {
	if (!core_ || !pip_) {
		return;
	}
	// 切り替わり：入ったら縮む動き・外したら広がる動きを始め、音を鳴らす（ボスがいない時は黙って消す）
	if (lockOn != wasLockOn_) {
		if (lockOn) {
			engageTime_ = 0.0f;
			releaseTime_ = -1.0f;
		} else {
			engageTime_ = -1.0f;
			releaseTime_ = targetWorld ? 0.0f : -1.0f;
		}
		if (targetWorld) {
			SoundManager::GetInstance()->Play2DSound(lockOn ? kSeLockOn : kSeLockOff);
		}
		wasLockOn_ = lockOn;
	}
	if (engageTime_ >= 0.0f) {
		engageTime_ += dt;
	}
	if (releaseTime_ >= 0.0f) {
		releaseTime_ += dt;
	}

	// 位置（外した後もボスに付いたまま広がる）。大きさは距離によらず一定
	onScreen_ = false;
	if (targetWorld && camera) {
		float clipW = 0.0f;
		onScreen_ = ProjectToScreen(*targetWorld, camera, screenPos_, clipW);
	}

	float scale = 1.0f;
	float alpha = 0.0f;
	if (!onScreen_ || !ComputeAppearance(scale, alpha)) {
		return;
	}

	// 入った直後だけ回りながら縮み、縮み切った時に上下左右でぴたりと止まる
	spin_ = 0.0f;
	if (engageTime_ >= 0.0f && engageSeconds_ > kNearZero) {
		spin_ = engageSpinAngle_ * (1.0f - EaseOutCubic(engageTime_ / engageSeconds_));
	}

	// 上（0）・右（90 度）・下・左の順に置く。上に置いた三角は下（中心）を指すので、置いた角度だけ回せば全部中心を指す
	const float offset = radiusPx_ * scale;
	Vector4 chevronColor = chevronColor_;
	chevronColor.w *= alpha;
	for (int i = 0; i < kChevronCount; ++i) {
		const float angle = static_cast<float>(i) * kChevronStepAngle + spin_;
		const Vector2 p{ offset * std::sin(angle), -offset * std::cos(angle) };
		chevrons_[i]->SetPosition({ screenPos_.x + p.x, screenPos_.y + p.y });
		chevrons_[i]->SetRotation(angle);
		chevrons_[i]->SetSize({ chevronSizePx_, chevronSizePx_ });
		chevrons_[i]->SetColor(chevronColor);
		chevrons_[i]->Update();
	}

	// 中心の輪はゆっくり明滅する
	const float pulsePhase = (engageTime_ >= 0.0f) ? engageTime_ : releaseTime_;
	const float pulse = 1.0f - corePulseDepth_ * (0.5f + 0.5f * std::sin(pulsePhase * corePulseSpeed_));
	Vector4 coreColor = coreColor_;
	coreColor.w *= alpha * pulse;
	core_->SetPosition(screenPos_);
	core_->SetSize({ coreSizePx_, coreSizePx_ });
	core_->SetColor(coreColor);
	core_->Update();

	// 中心の白い点：明滅させず、どこを狙っているかを常にはっきり見せる
	Vector4 pipColor = pipColor_;
	pipColor.w *= alpha;
	pip_->SetPosition(screenPos_);
	pip_->SetSize({ pipSizePx_, pipSizePx_ });
	pip_->SetColor(pipColor);
	pip_->Update();
}

void BossLockOnMarker::Draw() {
	float scale = 1.0f;
	float alpha = 0.0f;
	if (!core_ || !pip_ || !onScreen_ || !ComputeAppearance(scale, alpha)) {
		return;
	}
	for (auto& c : chevrons_) {
		if (c) {
			c->Draw();
		}
	}
	core_->Draw();
	pip_->Draw();
}

void BossLockOnMarker::OnImGui([[maybe_unused]] bool& changed) {
#ifdef _DEBUG
	ImGui::Text("LockOn %s  onScreen %s", wasLockOn_ ? "ON" : "off", onScreen_ ? "yes" : "no");
	ImGui::DragFloat("Radius (px)", &radiusPx_, 0.5f, 4.0f, 300.0f, "%.0f");
	changed |= ImGui::IsItemDeactivatedAfterEdit();
	ImGui::DragFloat("Chevron Size (px)", &chevronSizePx_, 0.5f, 4.0f, 128.0f, "%.1f");
	changed |= ImGui::IsItemDeactivatedAfterEdit();
	ImGui::DragFloat("Core Size (px)", &coreSizePx_, 0.5f, 0.0f, 64.0f, "%.1f");
	changed |= ImGui::IsItemDeactivatedAfterEdit();
	ImGui::DragFloat("Pip Size (px)", &pipSizePx_, 0.5f, 0.0f, 32.0f, "%.1f");
	changed |= ImGui::IsItemDeactivatedAfterEdit();
	ImGui::DragFloat("Engage Spin Angle (rad)", &engageSpinAngle_, 0.01f, -6.3f, 6.3f, "%.2f");
	changed |= ImGui::IsItemDeactivatedAfterEdit();
	ImGui::DragFloat("Engage Seconds", &engageSeconds_, 0.01f, 0.0f, 2.0f, "%.2f");
	changed |= ImGui::IsItemDeactivatedAfterEdit();
	ImGui::DragFloat("Engage Start Scale", &engageStartScale_, 0.05f, 1.0f, 6.0f, "%.2f");
	changed |= ImGui::IsItemDeactivatedAfterEdit();
	ImGui::DragFloat("Release Seconds", &releaseSeconds_, 0.01f, 0.0f, 2.0f, "%.2f");
	changed |= ImGui::IsItemDeactivatedAfterEdit();
	ImGui::DragFloat("Release End Scale", &releaseEndScale_, 0.05f, 1.0f, 6.0f, "%.2f");
	changed |= ImGui::IsItemDeactivatedAfterEdit();
	ImGui::DragFloat("Core Pulse Speed", &corePulseSpeed_, 0.1f, 0.0f, 40.0f, "%.1f");
	changed |= ImGui::IsItemDeactivatedAfterEdit();
	ImGui::DragFloat("Core Pulse Depth", &corePulseDepth_, 0.01f, 0.0f, 1.0f, "%.2f");
	changed |= ImGui::IsItemDeactivatedAfterEdit();
	ImGui::ColorEdit4("Chevron Color", &chevronColor_.x);
	changed |= ImGui::IsItemDeactivatedAfterEdit();
	ImGui::ColorEdit4("Core Color", &coreColor_.x);
	changed |= ImGui::IsItemDeactivatedAfterEdit();
	ImGui::ColorEdit4("Pip Color", &pipColor_.x);
	changed |= ImGui::IsItemDeactivatedAfterEdit();
#endif
}

template <class Self, class Visitor>
void BossLockOnMarker::VisitTuning(Self& self, const Visitor& visitor) {
	visitor("radiusPx", self.radiusPx_);
	visitor("chevronSizePx", self.chevronSizePx_);
	visitor("coreSizePx", self.coreSizePx_);
	visitor("pipSizePx", self.pipSizePx_);
	visitor("engageSpinAngle", self.engageSpinAngle_);
	visitor("engageSeconds", self.engageSeconds_);
	visitor("engageStartScale", self.engageStartScale_);
	visitor("releaseSeconds", self.releaseSeconds_);
	visitor("releaseEndScale", self.releaseEndScale_);
	visitor("corePulseSpeed", self.corePulseSpeed_);
	visitor("corePulseDepth", self.corePulseDepth_);
	visitor("chevronColor", self.chevronColor_);
	visitor("coreColor", self.coreColor_);
	visitor("pipColor", self.pipColor_);
}

void BossLockOnMarker::LoadTuning(const JsonValue& json) {
	if (!json.IsObject()) {
		return;
	}
	VisitTuning(*this, JsonTuning::Reader(json));
}

void BossLockOnMarker::SaveTuning(JsonValue& json) const {
	VisitTuning(*this, JsonTuning::Writer(json));
}
