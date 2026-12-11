#include "HubCameraTrack.h"

#include "MathUtility.h"
#include "Json/JsonValue.h"
#include "Json/JsonTuningIO.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include "Easing.h"

#ifdef _DEBUG
#include "imgui.h"
#endif

using namespace ArcanaEngine;

namespace {
	// 区間の始まりと終わりの値の差がこれより小さければ補間せず始まりの値を返す
	constexpr float kMinSegmentDelta = 1e-4f;
	// キーどうしの時間の差の下限 [秒]（0 で割らないように）
	constexpr float kMinKeySpanSeconds = 1e-4f;
	// 歩き出しと止まる所で頭の上下を弱める長さ [秒]
	constexpr float kWalkBobFadeSeconds = 0.3f;
	// キーの見出しに出す時刻の文字数
	constexpr int kKeyLabelTimeChars = 4;
	// 複製したキーを元のキーからずらす時間 [秒]
	constexpr float kDuplicateKeyTimeOffset = 0.5f;

	/// <summary>区間の緩急をかける</summary>
	/// <param name="ease">緩急の種類</param>
	/// <param name="t">区間の進み 0〜1</param>
	/// <returns>緩急をかけた進み 0〜1</returns>
	float ApplyEase(HubCameraTrack::Ease ease, float t) {
		switch (ease) {
		case HubCameraTrack::Ease::kInOut: return Easing::SmoothStep01(t);
		case HubCameraTrack::Ease::kIn:    return t * t;
		case HubCameraTrack::Ease::kOut:   return 1.0f - (1.0f - t) * (1.0f - t);
		default:                          return t;
		}
	}

}

void HubCameraTrack::SetKeys(std::vector<Key> keys) {
	keys_ = std::move(keys);
	SortKeys();
}

void HubCameraTrack::SortKeys() {
	std::stable_sort(keys_.begin(), keys_.end(), [](const Key& a, const Key& b) { return a.time < b.time; });
}

HubCameraTrack::Sample HubCameraTrack::Evaluate(float time) const {
	Sample s{};
	if (keys_.empty()) {
		return s;
	}

	const int n = static_cast<int>(keys_.size());
	int seg = n - 1;
	for (int i = 0; i + 1 < n; ++i) {
		if (time < keys_[i + 1].time) { seg = i; break; }
	}
	if (time <= keys_.front().time || n == 1) {
		const Key& k = keys_.front();
		s.eye = k.eye;
		s.yaw = DegToRad(k.yawDegrees);
		s.pitch = DegToRad(k.pitchDegrees);
		return s;
	}
	if (seg >= n - 1) {
		const Key& k = keys_.back();
		s.eye = k.eye;
		s.yaw = DegToRad(k.yawDegrees);
		s.pitch = DegToRad(k.pitchDegrees);
		return s;
	}

	const Key& k0 = keys_[(std::max)(seg - 1, 0)];
	const Key& k1 = keys_[seg];
	const Key& k2 = keys_[seg + 1];
	const Key& k3 = keys_[(std::min)(seg + 2, n - 1)];
	const float span = (std::max)(k2.time - k1.time, kMinKeySpanSeconds);
	const float u = ApplyEase(k2.ease, Easing::Clamp01((time - k1.time) / span));
	s.eye = {
		CatmullRomHoldFlat(k0.eye.x, k1.eye.x, k2.eye.x, k3.eye.x, u, kMinSegmentDelta),
		CatmullRomHoldFlat(k0.eye.y, k1.eye.y, k2.eye.y, k3.eye.y, u, kMinSegmentDelta),
		CatmullRomHoldFlat(k0.eye.z, k1.eye.z, k2.eye.z, k3.eye.z, u, kMinSegmentDelta),
	};
	s.yaw = DegToRad(CatmullRomHoldFlat(k0.yawDegrees, k1.yawDegrees, k2.yawDegrees, k3.yawDegrees, u, kMinSegmentDelta));
	s.pitch = DegToRad(CatmullRomHoldFlat(k0.pitchDegrees, k1.pitchDegrees, k2.pitchDegrees, k3.pitchDegrees, u, kMinSegmentDelta));

	// 歩く区間は頭が上下する。続けて歩く区間はひとまとまりにして、歩き出しと止まる所だけ弱める
	if (k2.walk && bobAmplitude_ > 0.0f) {
		int first = seg + 1;
		while (first - 1 > 0 && keys_[first - 1].walk) --first;
		int last = seg + 1;
		while (last + 1 < n && keys_[last + 1].walk) ++last;
		const float runStart = keys_[first - 1].time;
		const float runEnd = keys_[last].time;
		const float fade = kWalkBobFadeSeconds;
		const float envelope = Easing::SmoothStep01((time - runStart) / fade) * Easing::SmoothStep01((runEnd - time) / fade);
		const float phase = (time - runStart) * stepsPerSecond_ * 2.0f * kPi;
		s.eye.y -= bobAmplitude_ * 0.5f * (1.0f - std::cos(phase)) * envelope;
	}
	return s;
}

template <class Self, class Visitor>
void HubCameraTrack::VisitTuning(Self& self, const Visitor& v) {
	v("bobAmplitude", self.bobAmplitude_);
	v("stepsPerSecond", self.stepsPerSecond_);
	auto visitKey = [](auto& key, const auto& k) {
		k("time", key.time);
		k("eye", key.eye);
		k("yaw", key.yawDegrees);
		k("pitch", key.pitchDegrees);
		// 補間は番号で書く（読む時は範囲に収める）
		int ease = static_cast<int>(key.ease);
		k("ease", ease);
		if constexpr (Visitor::kIsReader) {
			key.ease = static_cast<Ease>(std::clamp(ease, 0, static_cast<int>(Ease::kCount) - 1));
		}
		k("walk", key.walk);
	};
	if constexpr (Visitor::kIsReader) {
		// 空の配列なら今のキーを残す
		const JsonValue& keys = v.Json()["keys"];
		if (!keys.IsArray() || keys.Size() == 0) {
			return;
		}
		v.List("keys", self.keys_, visitKey);
		self.SortKeys();
	} else {
		v.List("keys", self.keys_, visitKey);
	}
}

void HubCameraTrack::LoadTuning(const JsonValue& node) {
	if (!node.IsObject()) {
		return;
	}
	VisitTuning(*this, JsonTuning::Reader(node));
}

void HubCameraTrack::SaveTuning(JsonValue& node) const {
	VisitTuning(*this, JsonTuning::Writer(node));
}

bool HubCameraTrack::OnImGui([[maybe_unused]] float& previewTime) {
	bool previewRequested = false;
#ifdef _DEBUG
	ImGui::DragFloat("Bob Amplitude", &bobAmplitude_, 0.001f, 0.0f, 0.3f);
	ImGui::DragFloat("Steps / s", &stepsPerSecond_, 0.01f, 0.1f, 5.0f);

	ImGui::SeparatorText("Camera Keys (eye = from mech origin, pitch + = down)");
	static const char* kEaseNames[] = { "Linear", "InOut", "In", "Out" };
	bool timeEdited = false;
	int removeIndex = -1;
	int duplicateIndex = -1;
	for (int i = 0; i < static_cast<int>(keys_.size()); ++i) {
		Key& key = keys_[i];
		ImGui::PushID(i);
		const std::string label = "Key " + std::to_string(i) + "  t=" + std::to_string(key.time).substr(0, kKeyLabelTimeChars);
		if (ImGui::TreeNode(label.c_str())) {
			timeEdited |= ImGui::DragFloat("Time", &key.time, 0.01f, 0.0f, 30.0f);
			ImGui::DragFloat3("Eye", &key.eye.x, 0.01f);
			ImGui::DragFloat("Yaw (deg)", &key.yawDegrees, 0.5f);
			ImGui::DragFloat("Pitch (deg)", &key.pitchDegrees, 0.5f, -89.0f, 89.0f);
			int ease = static_cast<int>(key.ease);
			if (ImGui::Combo("Ease (into)", &ease, kEaseNames, IM_ARRAYSIZE(kEaseNames))) {
				key.ease = static_cast<Ease>(ease);
			}
			ImGui::Checkbox("Walk (into)", &key.walk);
			if (ImGui::Button("Preview Here")) {
				previewTime = key.time;
				previewRequested = true;
			}
			ImGui::SameLine();
			if (ImGui::Button("Duplicate")) {
				duplicateIndex = i;
			}
			ImGui::SameLine();
			if (ImGui::Button("Remove") && keys_.size() > 1) {
				removeIndex = i;
			}
			ImGui::TreePop();
		}
		ImGui::PopID();
	}
	if (duplicateIndex >= 0) {
		Key copy = keys_[duplicateIndex];
		copy.time += kDuplicateKeyTimeOffset;
		keys_.insert(keys_.begin() + duplicateIndex + 1, copy);
		timeEdited = true;
	}
	if (removeIndex >= 0) {
		keys_.erase(keys_.begin() + removeIndex);
	}
	if (timeEdited) {
		SortKeys();
	}
#endif // _DEBUG
	return previewRequested;
}
