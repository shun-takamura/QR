#include "BossPartLock.h"
#include "MathUtility.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <string>

#include "Camera.h"
#include "WindowsApplication.h"
#include "Json/JsonValue.h"
#include "Json/JsonTuningIO.h"

#ifdef _DEBUG
#include "imgui.h"
#endif

using namespace ArcanaEngine;

namespace {
	constexpr const char* kTuningPath = "Resources/Json/Tuning/BossPartLock.json";
	// これより短い時間・長さは 0 とみなす
	constexpr float kNearZero = 1e-4f;
	// 度 → ラジアン
	constexpr float kDegToRad = kPi / 180.0f;
	// ホイールで部位を回す順（胴 → 右腕 → 足元 → 左腕。画面で時計回りになる並び）
	constexpr BossPart kCycleOrder[] = { BossPart::kCore, BossPart::kRightArm, BossPart::kFeet, BossPart::kLeftArm };
	constexpr int kCycleCount = static_cast<int>(std::size(kCycleOrder));

	/// <summary>画面の大きさ（UI の仮想解像度）</summary>
	/// <returns>幅・高さ [px]</returns>
	Vector2 UiScreenSize() {
		return { static_cast<float>(WindowsApplication::kUIWidth), static_cast<float>(WindowsApplication::kUIHeight) };
	}

	/// <summary>2 次元の長さ</summary>
	/// <param name="v">ベクトル</param>
	/// <returns>長さ</returns>
	float Length2(const Vector2& v) {
		return std::sqrt(v.x * v.x + v.y * v.y);
	}

	/// <summary>ワールドの点を UI の画面座標へ写す（カメラの後ろなら false）</summary>
	/// <param name="world">写す点</param>
	/// <param name="camera">カメラ</param>
	/// <param name="outPx">画面座標の書き込み先 [px]</param>
	/// <returns>カメラの前なら true</returns>
	bool ProjectToUi(const Vector3& world, const Camera& camera, Vector2& outPx) {
		const Matrix4x4& vp = camera.GetViewProjectionMatrix();
		const float cx = world.x * vp.m[0][0] + world.y * vp.m[1][0] + world.z * vp.m[2][0] + vp.m[3][0];
		const float cy = world.x * vp.m[0][1] + world.y * vp.m[1][1] + world.z * vp.m[2][1] + vp.m[3][1];
		const float cw = world.x * vp.m[0][3] + world.y * vp.m[1][3] + world.z * vp.m[2][3] + vp.m[3][3];
		if (cw <= kNearZero) {
			return false;
		}
		const Vector2 size = UiScreenSize();
		outPx.x = (cx / cw * 0.5f + 0.5f) * size.x;
		outPx.y = (1.0f - (cy / cw * 0.5f + 0.5f)) * size.y;
		return true;
	}
}

BossPartLock::BossPartLock() {
	LoadTuning();
}

void BossPartLock::Begin(const Vector2& reticleStart) {
	active_ = true;
	part_ = BossPart::kCore;
	offset_ = { 0.0f, 0.0f };
	reticlePos_ = reticleStart;
	hiddenTimer_ = 0.0f;
	switchRequested_ = false;
	stickOut_ = false;
	retarget_ = false;
	input_ = {};
}

void BossPartLock::End() {
	active_ = false;
	offset_ = { 0.0f, 0.0f };
	switchRequested_ = false;
	stickOut_ = false;
	retarget_ = false;
	input_ = {};
}

void BossPartLock::RequestSwitch(const Vector2& screenDir) {
	switchRequested_ = true;
	requestedDir_ = screenDir;
}

bool BossPartLock::ConsumeRetarget() {
	const bool fired = retarget_;
	retarget_ = false;
	return fired;
}

void BossPartLock::Update(float dt, const BossRig& rig, const Camera& camera,
	const BossPartLockOccluder& occluder, float moveSpeedRatio) {
	if (!active_) {
		return;
	}
	BuildPartViews(rig, camera, occluder);

	// 切り替え・ずらし（操作は 1 回で使い切る）
	if (switchRequested_) {
		TrySwitchToward(requestedDir_);
		switchRequested_ = false;
	}
	const bool stickMoved = UpdateStick(dt);
	const bool mouseMoved = UpdateMouse();
	input_ = {};
	// 何も触っていない時だけ、ずらしをゆっくり部位へ戻す
	if (!stickMoved && !mouseMoved) {
		const float a = (offsetReturnSec_ > kNearZero) ? (1.0f - std::exp(-dt / offsetReturnSec_)) : 1.0f;
		offset_.x -= offset_.x * a;
		offset_.y -= offset_.y * a;
	}

	UpdateFallback(dt);
	UpdateReticle(dt, moveSpeedRatio);
}

void BossPartLock::BuildPartViews(const BossRig& rig, const Camera& camera, const BossPartLockOccluder& occluder) {
	const Vector3 eye = camera.GetTranslate();
	const Vector2 size = UiScreenSize();
	for (int i = 0; i < kPartCount; ++i) {
		const BossPart part = static_cast<BossPart>(i);
		PartView& view = views_[i];
		view.available = rig.IsPartAvailable(part);
		const Vector3 point = rig.GetPartAimPoint(part);
		view.inFront = ProjectToUi(point, camera, view.screenPos);
		view.onScreen = view.inFront
			&& view.screenPos.x >= screenMarginPx_ && view.screenPos.x <= size.x - screenMarginPx_
			&& view.screenPos.y >= screenMarginPx_ && view.screenPos.y <= size.y - screenMarginPx_;
		// 胴はボスの体そのものなので遮りを見ない
		const bool occluded = (part != BossPart::kCore) && IsOccluded(eye, point, occluder);
		view.visible = view.available && view.onScreen && !occluded;
	}
}

bool BossPartLock::IsOccluded(const Vector3& eye, const Vector3& point, const BossPartLockOccluder& occluder) const {
	const float radius = occluder.radius * occluderRadiusScale_;
	if (radius <= kNearZero) {
		return false;
	}
	// 部位の点が体の中なら、隠れているとは決められないので見えている扱い
	const Vector3 fromCenter = Subtract(point, occluder.center);
	if (LengthSquared(fromCenter) <= radius * radius) {
		return false;
	}
	// カメラ → 部位の線分が、部位より手前で体の球に入るか（線と球の交わりの近い方の解）
	Vector3 dir = Subtract(point, eye);
	const float segLen = Length(dir);
	if (segLen <= kNearZero) {
		return false;
	}
	dir = Scale(dir, 1.0f / segLen);
	const Vector3 toCenter = Subtract(occluder.center, eye);
	const float along = Dot(toCenter, dir);
	const float perp2 = LengthSquared(toCenter) - along * along;
	const float r2 = radius * radius;
	if (perp2 > r2) {
		return false;
	}
	const float enter = along - std::sqrt(r2 - perp2);
	return enter > 0.0f && enter < segLen;
}

bool BossPartLock::UpdateStick(float dt) {
	const Vector2 stick = input_.stick;
	const float magnitude = Length2(stick);

	// 弾きの判定：休みの位置から出て、すぐ戻ったら、一番倒した時の向きへ切り替え
	if (magnitude >= stickRestThreshold_) {
		if (!stickOut_) {
			stickOut_ = true;
			stickOutTime_ = 0.0f;
			stickPeakMagnitude_ = 0.0f;
			offsetAtStickOut_ = offset_;
		}
		stickOutTime_ += dt;
		if (magnitude > stickPeakMagnitude_) {
			stickPeakMagnitude_ = magnitude;
			stickPeakDir_ = { stick.x / magnitude, stick.y / magnitude };
		}
	} else if (stickOut_) {
		stickOut_ = false;
		if (stickOutTime_ <= flickMaxSec_ && stickPeakMagnitude_ >= flickThreshold_) {
			// スティックの上は画面の上（画面の y は下が +）
			const Vector2 screenDir{ stickPeakDir_.x, -stickPeakDir_.y };
			if (!TrySwitchToward(screenDir)) {
				// 切り替える先が無ければ、弾きの間に動いたずらしを戻す（弾きで狙いがずれないように）
				offset_ = offsetAtStickOut_;
			}
		}
	}

	// 倒し続け：ずらしを動かす（弾きの間も動くが、切り替えれば 0 に戻る）
	if (magnitude < adjustDeadzone_) {
		return false;
	}
	offset_.x += stick.x * adjustSpeedPx_ * dt;
	offset_.y -= stick.y * adjustSpeedPx_ * dt;
	ClampOffset();
	return true;
}

bool BossPartLock::UpdateMouse() {
	if (wheelCycle_ && input_.wheel != 0) {
		CycleParts(input_.wheel > 0 ? 1 : -1);
	}
	const Vector2 mouse = input_.mouse;
	if (std::abs(mouse.x) <= kNearZero && std::abs(mouse.y) <= kNearZero) {
		return false;
	}
	offset_.x += mouse.x * mousePxPerCount_;
	offset_.y += mouse.y * mousePxPerCount_;
	// 大きく動かしたら、その向きの部位へ（無ければずらしのまま）
	const float len = Length2(offset_);
	if (mouseSwitchPx_ > 0.0f && len > mouseSwitchPx_) {
		TrySwitchToward({ offset_.x / len, offset_.y / len });
	}
	ClampOffset();
	return true;
}

bool BossPartLock::TrySwitchToward(const Vector2& screenDir) {
	const float dirLen = Length2(screenDir);
	if (dirLen <= kNearZero) {
		return false;
	}
	const Vector2 dir{ screenDir.x / dirLen, screenDir.y / dirLen };
	const PartView& current = views_[static_cast<int>(part_)];
	// 今の部位が写せない時は画面の中央から探す
	const Vector2 size = UiScreenSize();
	const Vector2 from = current.inFront ? current.screenPos : Vector2{ size.x * 0.5f, size.y * 0.5f };
	const float minCos = std::cos(switchConeDeg_ * kDegToRad);

	int best = -1;
	float bestScore = 0.0f;
	for (int i = 0; i < kPartCount; ++i) {
		if (i == static_cast<int>(part_) || !views_[i].visible) {
			continue;
		}
		const Vector2 d{ views_[i].screenPos.x - from.x, views_[i].screenPos.y - from.y };
		const float dist = Length2(d);
		if (dist <= kNearZero) {
			continue;
		}
		const float cosAngle = (d.x * dir.x + d.y * dir.y) / dist;
		if (cosAngle < minCos) {
			continue;
		}
		// 向きがそろっていて近いほど選ぶ
		const float score = dist / cosAngle;
		if (best < 0 || score < bestScore) {
			best = i;
			bestScore = score;
		}
	}
	if (best < 0) {
		return false;
	}
	ChangePart(static_cast<BossPart>(best));
	return true;
}

void BossPartLock::CycleParts(int step) {
	int index = 0;
	for (int i = 0; i < kCycleCount; ++i) {
		if (kCycleOrder[i] == part_) {
			index = i;
			break;
		}
	}
	for (int n = 1; n < kCycleCount; ++n) {
		const int next = ((index + step * n) % kCycleCount + kCycleCount) % kCycleCount;
		if (views_[static_cast<int>(kCycleOrder[next])].visible) {
			ChangePart(kCycleOrder[next]);
			return;
		}
	}
}

void BossPartLock::ChangePart(BossPart part) {
	if (part == part_) {
		return;
	}
	part_ = part;
	offset_ = { 0.0f, 0.0f };
	hiddenTimer_ = 0.0f;
	retarget_ = true;
}

void BossPartLock::UpdateFallback(float dt) {
	if (part_ == BossPart::kCore) {
		hiddenTimer_ = 0.0f;
		return;
	}
	const PartView& view = views_[static_cast<int>(part_)];
	// 壊れたらすぐ、隠れたら少し待って胴へ（腕が一瞬体の後ろを通るだけでは戻さない）
	if (!view.available) {
		ChangePart(BossPart::kCore);
		return;
	}
	// 画面の外に出ただけなら部位を保つ（飛び越えなどでボスが画面から出て戻った時に、選び直させない）
	if (view.visible || !view.onScreen) {
		hiddenTimer_ = 0.0f;
		return;
	}
	hiddenTimer_ += dt;
	if (hiddenTimer_ >= hiddenGraceSec_) {
		ChangePart(BossPart::kCore);
	}
}

void BossPartLock::UpdateReticle(float dt, float moveSpeedRatio) {
	const Vector2 size = UiScreenSize();
	const PartView& view = views_[static_cast<int>(part_)];
	// 部位がカメラの後ろなら中央を狙う
	Vector2 target{ size.x * 0.5f, size.y * 0.5f };
	if (view.inFront) {
		target = { view.screenPos.x + offset_.x, view.screenPos.y + offset_.y };
	}
	// 案 F：止まっている時はすぐ、速く動くほど遅れて付いていく
	const float ratio = std::clamp(moveSpeedRatio, 0.0f, 1.0f);
	lastLagSec_ = (lagStillSec_ + (lagMovingSec_ - lagStillSec_) * ratio) * lagScale_;
	const float a = (lastLagSec_ > kNearZero) ? (1.0f - std::exp(-dt / lastLagSec_)) : 1.0f;
	reticlePos_.x += (target.x - reticlePos_.x) * a;
	reticlePos_.y += (target.y - reticlePos_.y) * a;
	reticlePos_.x = std::clamp(reticlePos_.x, 0.0f, size.x);
	reticlePos_.y = std::clamp(reticlePos_.y, 0.0f, size.y);
}

void BossPartLock::ClampOffset() {
	const float len = Length2(offset_);
	if (len > offsetMaxPx_ && len > kNearZero) {
		const float s = offsetMaxPx_ / len;
		offset_.x *= s;
		offset_.y *= s;
	}
}

void BossPartLock::OnImGui() {
#ifdef _DEBUG
	ImGui::SeparatorText("Part Lock (部位ロック・狙いの遅れ。30 番 S4/S5)");
	ImGui::Text("Active %s  Part %s  offset (%.0f, %.0f)  lag %.3fs",
		active_ ? "ON" : "off", kBossPartNames[static_cast<int>(part_)], offset_.x, offset_.y, lastLagSec_);
	for (int i = 0; i < kPartCount; ++i) {
		const PartView& v = views_[i];
		ImGui::Text("  %-8s %s%s%s", kBossPartNames[i],
			v.available ? "" : "[なし] ", v.visible ? "見える" : "見えない", v.inFront ? "" : " (後ろ)");
	}
	ImGui::Checkbox("Enabled (部位ロックを使う)", &enabled_);
	ImGui::TextDisabled("弾き（切り替え）と倒し続け（ずらし）");
	ImGui::DragFloat("Flick Threshold", &flickThreshold_, 0.01f, 0.0f, 1.0f, "%.2f");
	ImGui::DragFloat("Stick Rest Threshold", &stickRestThreshold_, 0.01f, 0.0f, 1.0f, "%.2f");
	ImGui::DragFloat("Flick Max (s)", &flickMaxSec_, 0.01f, 0.0f, 1.0f, "%.2f");
	ImGui::DragFloat("Switch Cone (deg)", &switchConeDeg_, 1.0f, 5.0f, 90.0f, "%.0f");
	ImGui::DragFloat("Adjust Deadzone", &adjustDeadzone_, 0.01f, 0.0f, 1.0f, "%.2f");
	ImGui::DragFloat("Adjust Speed (px/s)", &adjustSpeedPx_, 5.0f, 0.0f, 3000.0f, "%.0f");
	ImGui::DragFloat("Offset Max (px)", &offsetMaxPx_, 1.0f, 0.0f, 1000.0f, "%.0f");
	ImGui::DragFloat("Offset Return (s)", &offsetReturnSec_, 0.01f, 0.0f, 5.0f, "%.2f");
	ImGui::TextDisabled("マウス・ホイール");
	ImGui::DragFloat("Mouse px / Count", &mousePxPerCount_, 0.01f, 0.0f, 10.0f, "%.2f");
	ImGui::DragFloat("Mouse Switch (px)", &mouseSwitchPx_, 1.0f, 0.0f, 1000.0f, "%.0f");
	ImGui::Checkbox("Wheel Cycle", &wheelCycle_);
	ImGui::TextDisabled("見えている部位");
	ImGui::DragFloat("Screen Margin (px)", &screenMarginPx_, 1.0f, 0.0f, 400.0f, "%.0f");
	ImGui::DragFloat("Occluder Radius Scale", &occluderRadiusScale_, 0.01f, 0.0f, 2.0f, "%.2f");
	ImGui::DragFloat("Hidden Grace (s)", &hiddenGraceSec_, 0.01f, 0.0f, 3.0f, "%.2f");
	ImGui::TextDisabled("狙いの遅れ（案 F）");
	ImGui::DragFloat("Lag Still (s)", &lagStillSec_, 0.005f, 0.0f, 2.0f, "%.3f");
	ImGui::DragFloat("Lag Moving (s)", &lagMovingSec_, 0.005f, 0.0f, 2.0f, "%.3f");
	ImGui::Text("Lag Scale (精密射撃): %.2f", lagScale_);
	ImGui::TextDisabled("扇状の移動");
	ImGui::Checkbox("Orbit Move (扇状の移動)", &orbitMoveEnabled_);
	ImGui::DragFloat("Orbit Camera Follow", &orbitCameraFollowRatio_, 0.01f, 0.0f, 1.0f, "%.2f");
	if (ImGui::Button("Save##BossPartLock")) {
		SaveTuning();
	}
	ImGui::SameLine();
	if (ImGui::Button("Load##BossPartLock")) {
		LoadTuning();
	}
#endif
}

template <class Self, class Visitor>
void BossPartLock::VisitTuning(Self& self, const Visitor& visitor) {
	visitor("enabled", self.enabled_);
	visitor("flickThreshold", self.flickThreshold_);
	visitor("stickRestThreshold", self.stickRestThreshold_);
	visitor("flickMaxSec", self.flickMaxSec_);
	visitor("switchConeDeg", self.switchConeDeg_);
	visitor("adjustDeadzone", self.adjustDeadzone_);
	visitor("adjustSpeedPx", self.adjustSpeedPx_);
	visitor("offsetMaxPx", self.offsetMaxPx_);
	visitor("offsetReturnSec", self.offsetReturnSec_);
	visitor("mousePxPerCount", self.mousePxPerCount_);
	visitor("mouseSwitchPx", self.mouseSwitchPx_);
	visitor("wheelCycle", self.wheelCycle_);
	visitor("screenMarginPx", self.screenMarginPx_);
	visitor("occluderRadiusScale", self.occluderRadiusScale_);
	visitor("hiddenGraceSec", self.hiddenGraceSec_);
	visitor("lagStillSec", self.lagStillSec_);
	visitor("lagMovingSec", self.lagMovingSec_);
	visitor("orbitMoveEnabled", self.orbitMoveEnabled_);
	visitor("orbitCameraFollowRatio", self.orbitCameraFollowRatio_);
}

void BossPartLock::LoadTuning() {
	JsonValue loaded;
	if (!JsonTuning::LoadFile(kTuningPath, loaded) || !loaded.IsObject()) {
		return;
	}
	VisitTuning(*this, JsonTuning::Reader(loaded));
}

void BossPartLock::SaveTuning() const {
	JsonValue root = JsonValue::MakeObject();
	root["_comment"] = JsonValue(std::string("ボス戦の部位ロック（30_BossInteraction.md §3.1.2）と狙いの遅れ（案 F、§3.1.3）。px は UI の仮想解像度、秒は時定数。orbit* は扇状の移動の設定"));
	VisitTuning(*this, JsonTuning::Writer(root));
	JsonTuning::SaveFile(kTuningPath, root);
}
