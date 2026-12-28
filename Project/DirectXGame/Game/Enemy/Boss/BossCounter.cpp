#include "BossCounter.h"

#include "Effect/EffectManager.h"
#include "Json/JsonValue.h"
#include "Json/JsonTuningIO.h"
#include "SoundManager.h"

#ifdef _DEBUG
#include "imgui.h"
#endif

using namespace ArcanaEngine;

namespace {
	constexpr const char* kTuningPath = "Resources/Json/Tuning/BossCounter.json";
}

BossCounter::BossCounter() {
	LoadTuning();
}

void BossCounter::Succeed(const Vector3& pos) {
	cue_ = BossCounterCue{};
	++successCount_;
	if (auto* em = EffectManager::GetInstance(); em && !effect_.empty()) {
		em->Play(effect_, pos);
	}
	if (!sound_.empty()) {
		SoundManager::GetInstance()->Play2DSound(sound_);
	}
}

template <class Self, class Visitor>
void BossCounter::VisitTuning(Self& self, const Visitor& visitor) {
	visitor("leadSeconds", self.leadSeconds_);
	visitor("hitStopSeconds", self.hitStopSeconds_);
	visitor("effect", self.effect_);
	visitor("sound", self.sound_);
	visitor.Section("flinch", [&](const auto& flinch) {
		flinch("lean", self.flinchLean_);
		flinch("armRaise", self.flinchArmRaise_);
		flinch("seconds", self.flinchSeconds_);
	});
}

void BossCounter::LoadTuning() {
	JsonValue loaded;
	if (!JsonTuning::LoadFile(kTuningPath, loaded) || !loaded.IsObject()) {
		return;
	}
	VisitTuning(*this, JsonTuning::Reader(loaded));
	JsonTuning::Load(loaded["ring"], ring_);
}

void BossCounter::SaveTuning() const {
	JsonValue root = JsonValue::MakeObject();
	root["_comment"] = JsonValue(std::string("相殺（30_BossInteraction.md §3.1.6）。leadSeconds＝予兆が終わる何秒前から受け付けるか（終わりは攻撃が当たるまで）、hitStopSeconds＝成立した時に止める秒（実時間）、effect / sound＝成立した時のエフェクト名と音の名前（空なら無し）、flinch＝ボスの小さなのけぞり（見た目だけ。rad・秒）、ring＝アシストの輪（visible=false で消える。approachSeconds＝攻撃の判定が出る何秒前から縮み始めるか（判定が出る瞬間に重なる）、thicknessPx＝線の太さ、px は UI の仮想解像度）"));
	VisitTuning(*this, JsonTuning::Writer(root));
	root["ring"] = JsonTuning::Save(ring_);
	JsonTuning::SaveFile(kTuningPath, root);
}

void BossCounter::OnImGui() {
#ifdef _DEBUG
	ImGui::SeparatorText("Counter (相殺)");
	ImGui::Text("%s  to open %.2f s  success %d", IsOpen() ? "[OPEN]" : (cue_.active ? "[incoming]" : "[-]"),
		cue_.active ? GetSecondsToOpen() : 0.0f, successCount_);
	if (ImGui::TreeNode("Counter Tuning")) {
		ImGui::DragFloat("Lead (s)", &leadSeconds_, 0.005f, 0.0f, 2.0f, "%.3f");
		ImGui::DragFloat("Hit Stop (s)", &hitStopSeconds_, 0.005f, 0.0f, 1.0f, "%.3f");
		ImGui::DragFloat("Flinch Lean (rad)", &flinchLean_, 0.01f, 0.0f, 1.5f, "%.2f");
		ImGui::DragFloat("Flinch Arm Raise (rad)", &flinchArmRaise_, 0.01f, 0.0f, 3.0f, "%.2f");
		ImGui::DragFloat("Flinch Seconds", &flinchSeconds_, 0.01f, 0.0f, 3.0f, "%.2f");
		ImGui::Checkbox("Ring Visible", &ring_.visible);
		ImGui::DragFloat("Ring Approach (s)", &ring_.approachSeconds, 0.01f, 0.01f, 3.0f, "%.2f");
		ImGui::DragFloat("Ring Size (px)", &ring_.sizePx, 1.0f, 10.0f, 800.0f, "%.0f");
		ImGui::DragFloat("Ring Thickness (px)", &ring_.thicknessPx, 0.1f, 0.5f, 40.0f, "%.1f");
		ImGui::DragFloat("Ring Start Scale", &ring_.startScale, 0.05f, 1.0f, 10.0f, "%.2f");
		ImGui::ColorEdit4("Ring Target", &ring_.targetColor.x);
		ImGui::ColorEdit4("Ring Closing", &ring_.closingColor.x);
		ImGui::ColorEdit4("Ring Open", &ring_.openColor.x);
		ImGui::TreePop();
	}
	if (ImGui::Button("Save##BossCounter")) {
		SaveTuning();
	}
	ImGui::SameLine();
	if (ImGui::Button("Load##BossCounter")) {
		LoadTuning();
	}
#endif
}
