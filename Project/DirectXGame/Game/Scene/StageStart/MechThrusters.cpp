#include "MechThrusters.h"

#include "AnimatedObject3DInstance.h"
#include "Primitive/PrimitiveMesh.h"   // AnimatedObject3DInstance の暗黙のデストラクタが PrimitiveMesh の完全型を要る
#include "Effect/EffectManager.h"
#include "MathUtility.h"
#include "Quaternion.h"
#include "Json/JsonValue.h"
#include "Json/JsonTuningIO.h"

#include <cmath>

#ifdef _DEBUG
#include "imgui.h"
#endif

using namespace ArcanaEngine;

namespace {
	// 大きさごとのエフェクトの名前の JSON のキー（添字 = MechThrusters::Size の値。Off は書かない）
	constexpr const char* kEffectKeys[MechThrusters::kSizeCount] = { nullptr, "smallEffect", "mediumEffect", "largeEffect" };
	// 向きと真下の内積がこれより大きければ、すでに真下を向いているとみなす
	constexpr float kAlreadyDownCos = 0.9999f;
	// スラスターの噴射の向き（真下）
	constexpr Vector3 kDownDir{ 0.0f, -1.0f, 0.0f };
	// 回転軸の長さがこれ以下なら X 軸を使う（真上を向いているとき）
	constexpr float kMinAxisLength = 1e-5f;
	// 回転軸が決まらない時の軸（+X）
	constexpr Vector3 kFallbackAxis{ 1.0f, 0.0f, 0.0f };
	// 背中のスラスターの左右の位置（Spine2 から）[m]
	constexpr float kBackMountOffsetX = 1.3f;
	// 背中のスラスターの高さ（Spine2 から）[m]
	constexpr float kBackMountOffsetY = 0.6f;
	// 背中のスラスターを後ろへずらす量（Spine2 から）[m]
	constexpr float kBackMountOffsetZ = 2.2f;
	// 背中のスラスターの X 軸まわりの傾き [度]
	constexpr float kBackMountTiltDegrees = 70.0f;
	// ふくらはぎのスラスターの位置（足首から）[m]
	constexpr Vector3 kCalfMountOffset = { 0.0f, 1.5f, -1.6f };
	// ふくらはぎのスラスターの X 軸まわりの傾き [度]
	constexpr float kCalfMountTiltDegrees = 60.0f;
	// スラスターの大きさの段階の最大（0 = 小、1 = 中、2 = 大）
	constexpr int kMaxThrustLevel = 2;

	const char* kMountNames[MechThrusters::kCount] = { "Back L", "Back R", "Calf L", "Calf R" };
	const char* kMountKeys[MechThrusters::kCount] = { "backLeft", "backRight", "calfLeft", "calfRight" };

}

MechThrusters::MechThrusters(Preset preset) {
	// 機体は +Z を向く（左手系）ので機体の左は −X・右は +X（2026-10-19 実機：+X を左にしていて背中の左右が逆だった）。
	// 噴く向きは -Y を X まわりに回して後ろ下へ（70° で後ろ寄り）
	// 背中は背中の装甲の外へ（Spine2 から後ろ 1.3m では胴体に埋もれた。2026-10-19 実機）
	mounts_[kBackLeft] = { "mixamorig:Spine2", { -kBackMountOffsetX, kBackMountOffsetY, -kBackMountOffsetZ }, { kBackMountTiltDegrees, 0.0f, 0.0f } };
	mounts_[kBackRight] = { "mixamorig:Spine2", { kBackMountOffsetX, kBackMountOffsetY, -kBackMountOffsetZ }, { kBackMountTiltDegrees, 0.0f, 0.0f } };
	// ふくらはぎは脚の表面の外へ（後ろ 0.8m では脚のメッシュに埋もれて光が隠れた。2026-10-19 実機）
	mounts_[kCalfLeft] = { "mixamorig:LeftFoot", kCalfMountOffset, { kCalfMountTiltDegrees, 0.0f, 0.0f } };
	mounts_[kCalfRight] = { "mixamorig:RightFoot", kCalfMountOffset, { kCalfMountTiltDegrees, 0.0f, 0.0f } };
	if (preset == Preset::kPlayer) {
		// ゲームの自機は大きさ 1（演出の機体の 1/10.625）。ずらしも同じ比で縮め、エフェクトは縮めた版。
		// ずらしは機体の向き（+Z が前）で持ち、機体の回転で回す
		constexpr float kScale = 1.0f / 10.625f;
		for (Mount& m : mounts_) m.offset = { m.offset.x * kScale, m.offset.y * kScale, m.offset.z * kScale };
		effects_ = { "", "PlayerThruster_S", "PlayerThruster_M", "PlayerThruster_L" };
		followBody_ = true;
	}
	handles_.fill(kInvalidEffectHandle);
	playing_.fill(Size::kOff);
}

MechThrusters::~MechThrusters() = default;

const std::string& MechThrusters::EffectName(Size size) const {
	const std::size_t index = static_cast<std::size_t>(size);
	if (size == Size::kOff || index >= effects_.size()) {
		return effects_[static_cast<std::size_t>(Size::kMedium)];
	}
	return effects_[index];
}

void MechThrusters::StopAll() {
	EffectManager* em = EffectManager::GetInstance();
	for (int i = 0; i < kCount; ++i) {
		if (handles_[i] != kInvalidEffectHandle) {
			em->Stop(handles_[i]);
		}
		handles_[i] = kInvalidEffectHandle;
		playing_[i] = Size::kOff;
	}
}

void MechThrusters::Update(const AnimatedObject3DInstance* mech, const Sizes& sizes) {
	if (!mech) {
		StopAll();
		return;
	}
	EffectManager* em = EffectManager::GetInstance();
	// followBody：機体の回転だけの行列（インスタンスの世界行列と同じ作り方。拡大・移動は除く）
	const Matrix4x4 body = followBody_ ? MakeAffineMatrix(Transform{ { 1.0f, 1.0f, 1.0f }, mech->GetRotate(), { 0.0f, 0.0f, 0.0f } })
		: MakeIdentity4x4();
	for (int i = 0; i < kCount; ++i) {
		const Mount& m = mounts_[i];
		const Matrix4x4 w = mech->GetJointWorldMatrix(m.bone);
		const Vector3 rotation = { DegToRad(m.rotationDegrees.x), DegToRad(m.rotationDegrees.y), DegToRad(m.rotationDegrees.z) };
		const Vector3 offset = followBody_ ? TransformMatrix(m.offset, body) : m.offset;
		const Vector3 pos = { w.m[3][0] + offset.x, w.m[3][1] + offset.y, w.m[3][2] + offset.z };
		// 大きさが変わったら今のを止めて、別の大きさを再生し直す
		if (sizes[i] != playing_[i] || (sizes[i] != Size::kOff && !em->IsAlive(handles_[i]))) {
			if (handles_[i] != kInvalidEffectHandle) {
				em->Stop(handles_[i]);
			}
			handles_[i] = sizes[i] == Size::kOff ? kInvalidEffectHandle : em->Play(EffectName(sizes[i]), pos);
			playing_[i] = sizes[i];
		}
		if (handles_[i] == kInvalidEffectHandle) {
			continue;
		}
		em->SetPosition(handles_[i], pos);
		if (followBody_) {
			// 機体の向きで回した噴く向きへ（ずらしの角度 → 機体の回転の順）
			const Vector3 dir = TransformMatrix(TransformMatrix({ 0.0f, -1.0f, 0.0f }, MakeRotateMatrix(rotation)), body);
			em->SetRotation(handles_[i], EulerRotatingFromTo(kDownDir, dir, kAlreadyDownCos, kFallbackAxis, kMinAxisLength));
		} else {
			em->SetRotation(handles_[i], rotation);
		}
	}
}

MechThrusters::Sizes MechThrusters::FromMove(bool up, bool left, bool down, bool right) const {
	// ポイント制：足し合わせるので WA などの斜めも勝手に組み合わさる
	std::array<int, kCount> level;
	level.fill(neutralLevel_);
	if (up) { level[kBackLeft] += 1; level[kBackRight] += 1; }
	if (down) { for (int& l : level) l -= 1; }
	// 左へ動く＝右の 2 基で押す
	if (left) { level[kBackRight] += 1; level[kCalfRight] += 1; level[kBackLeft] -= 1; level[kCalfLeft] -= 1; }
	if (right) { level[kBackLeft] += 1; level[kCalfLeft] += 1; level[kBackRight] -= 1; level[kCalfRight] -= 1; }
	Sizes s{};
	for (int i = 0; i < kCount; ++i) {
		const int l = level[i] < 0 ? 0 : (level[i] > kMaxThrustLevel ? kMaxThrustLevel : level[i]);
		s[i] = l == 0 ? Size::kSmall : (l == 1 ? Size::kMedium : Size::kLarge);
	}
	return s;
}

MechThrusters::Sizes MechThrusters::FromMoveAxis(float x, float y) const {
	return FromMove(y > moveThreshold_, x < -moveThreshold_, y < -moveThreshold_, x > moveThreshold_);
}

MechThrusters::Sizes MechThrusters::FromThrust(float thrust) const {
	if (thrust < smallBelow_) {
		return All(Size::kSmall);
	}
	if (thrust < mediumBelow_) {
		return All(Size::kMedium);
	}
	return All(Size::kLarge);
}

template <class Self, class Visitor>
void MechThrusters::VisitTuning(Self& self, const Visitor& v) {
	for (std::size_t i = 0; i < kSizeCount; ++i) {
		if (kEffectKeys[i]) {
			v(kEffectKeys[i], self.effects_[i]);
		}
	}
	v("smallBelow", self.smallBelow_);
	v("mediumBelow", self.mediumBelow_);
	v("neutralLevel", self.neutralLevel_);
	v("moveThreshold", self.moveThreshold_);
	v("followBody", self.followBody_);
	for (int i = 0; i < kCount; ++i) {
		v.Section(kMountKeys[i], [&self, i](const auto& m) {
			m("bone", self.mounts_[i].bone);
			m("offset", self.mounts_[i].offset);
			m("rotationDegrees", self.mounts_[i].rotationDegrees);
		});
	}
}

void MechThrusters::LoadTuning(const JsonValue& node) {
	if (!node.IsObject()) {
		return;
	}
	VisitTuning(*this, JsonTuning::Reader(node));
}

void MechThrusters::SaveTuning(JsonValue& node) const {
	node = JsonValue::MakeObject();
	VisitTuning(*this, JsonTuning::Writer(node));
}

void MechThrusters::OnImGui() {
#ifdef _DEBUG
	static const char* kSizeNames[] = { "Off", "S", "M", "L" };
	ImGui::Text("playing: %s %s %s %s", kSizeNames[static_cast<int>(playing_[0])], kSizeNames[static_cast<int>(playing_[1])],
		kSizeNames[static_cast<int>(playing_[2])], kSizeNames[static_cast<int>(playing_[3])]);
	ImGui::SliderFloat("Small Below (thrust)", &smallBelow_, 0.0f, 1.0f);
	ImGui::SliderFloat("Medium Below (thrust)", &mediumBelow_, 0.0f, 1.0f);
	ImGui::SliderInt("Neutral Level (0 S / 1 M / 2 L)", &neutralLevel_, 0, 2);
	ImGui::SliderFloat("Move Threshold (axis)", &moveThreshold_, 0.05f, 0.95f);
	ImGui::Checkbox("Follow Body Rotation", &followBody_);
	ImGui::Text("effects: %s / %s / %s", effects_[static_cast<std::size_t>(Size::kSmall)].c_str(), effects_[static_cast<std::size_t>(Size::kMedium)].c_str(), effects_[static_cast<std::size_t>(Size::kLarge)].c_str());
	for (int i = 0; i < kCount; ++i) {
		ImGui::PushID(i);
		ImGui::TextDisabled("%s (%s)", kMountNames[i], mounts_[i].bone.c_str());
		ImGui::DragFloat3("Offset (m)", &mounts_[i].offset.x, 0.02f);
		ImGui::DragFloat3("Rotation (deg)", &mounts_[i].rotationDegrees.x, 0.5f);
		ImGui::PopID();
	}
#endif // _DEBUG
}
