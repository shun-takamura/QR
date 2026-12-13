#include "StageEnvironment.h"
#include "ArcProfileMacros.h"

#include "Cloud/CloudLayer.h"
#include "Cloud/CloudRaymarcher.h"
#include "Json/JsonValue.h"
#include "Json/JsonVector.h"
#include "Json/JsonTuningIO.h"
#include "LightManager.h"
#include "MathUtility.h"
#include "Object3DManager.h"
#include "Skybox.h"
#include "TextureManager.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

// USE_IMGUI はこのプロジェクトでは未定義。RailStagePart / StagePlayScene と同じく直接 include する。
#include "imgui.h"
#include "Easing.h"

using namespace ArcanaEngine;

namespace {

	constexpr const char* kCloudNoisePath = "Resources/Textures/Cloud/cloud_noise.dds";
	// タイトルの雲は高さ 300m。CloudSky はカメラが雲の平面より上だと雲を描かないので、
	// 高高度（Y=900）の区間でも頭上に見えるよう上げる
	constexpr float kCloudHeight = 1500.0f;
	// 雲の層の上下の端で画面の水滴を強めていく幅 [m]（入りきってから濡れきる）
	constexpr float kCloudDropletEdge = 60.0f;
	// 幅・秒数がこれ以下なら 0 とみなす（0 割りを避ける）
	constexpr float kNearZero = 1e-3f;
	// 長さがこれ以下なら向きを変えない
	constexpr float kTinyEpsilon = 1e-4f;
	// 光の向きの長さがこれ以下なら正規化しない
	constexpr float kSquaredEpsilon = 1e-6f;
	// 「Add Section」で足すセクションを前のセクションの何秒後に置くか [秒]（1 セクション＝1 分）
	constexpr float kNewSectionIntervalSec = 60.0f;

	/// <summary>セクションの素の環境値を取り出す</summary>
	/// <param name="s">セクション</param>
	/// <returns>そのセクションの環境値</returns>
	StageEnvValues ToValues(const StageSection& s) {
		StageEnvValues v{};
		v.skyTint = s.skyboxTint;
		v.lightDir = s.lightDir;
		v.lightColor = s.lightColor;
		v.lightIntensity = s.lightIntensity;
		v.fogColor = s.fogColor;
		v.fogNear = s.fogNear;
		v.fogFar = s.fogFar;
		v.fogDensity = s.fogDensity;
		return v;
	}

	/// <summary>前回書き込んだ値と同じか。同じならライト等に書き込まない（区間の途中で外から変えた値を潰さないため）</summary>
	/// <param name="a">比べる環境値</param>
	/// <param name="b">比べる環境値</param>
	/// <returns>全部の値が等しければ true</returns>
	bool SameValues(const StageEnvValues& a, const StageEnvValues& b) {
		return IsEqual(a.skyTint, b.skyTint) && IsEqual(a.lightDir, b.lightDir)
			&& IsEqual(a.lightColor, b.lightColor) && a.lightIntensity == b.lightIntensity
			&& IsEqual(a.fogColor, b.fogColor) && a.fogNear == b.fogNear
			&& a.fogFar == b.fogFar && a.fogDensity == b.fogDensity;
	}

	/// <summary>2 つの環境値を値ごとに線形補間する</summary>
	/// <param name="a">始めの環境値</param>
	/// <param name="b">終わりの環境値</param>
	/// <param name="t">割合（0〜1）</param>
	/// <returns>補間した環境値</returns>
	StageEnvValues BlendValues(const StageEnvValues& a, const StageEnvValues& b, float t) {
		StageEnvValues v{};
		v.skyTint = Lerp(a.skyTint, b.skyTint, t);
		v.lightDir = Lerp(a.lightDir, b.lightDir, t);
		v.lightColor = Lerp(a.lightColor, b.lightColor, t);
		v.lightIntensity = Lerp(a.lightIntensity, b.lightIntensity, t);
		v.fogColor = Lerp(a.fogColor, b.fogColor, t);
		v.fogNear = Lerp(a.fogNear, b.fogNear, t);
		v.fogFar = Lerp(a.fogFar, b.fogFar, t);
		v.fogDensity = Lerp(a.fogDensity, b.fogDensity, t);
		return v;
	}

} // namespace

void StageEnvironment::Initialize(Skybox* skybox, Object3DManager* object3DManager,
	std::function<void(const std::string&)> onCubemapChanged) {
	skybox_ = skybox;
	object3DManager_ = object3DManager;
	onCubemapChanged_ = std::move(onCubemapChanged);
	skyIndex_ = -1;
	iblPath_.clear();
	// IBL は道中で切り替えるので先に読んでおく（SetEnvironmentTexture は読み込まない。途中で読むとカクつく）
	for (const StageSection& s : sections_) {
		if (!s.iblPath.empty()) {
			TextureManager::GetInstance()->LoadTexture(s.iblPath);
		}
	}
}

StageEnvironment::StageEnvironment() = default;
StageEnvironment::~StageEnvironment() = default;

void StageEnvironment::CreateCloudLayer() {
	if (cloudLayer_) {
		return;
	}
	cloudLayer_ = std::make_unique<CloudLayer>();
	CloudLayer::Params params = cloudLayer_->GetParams();
	params.height = kCloudHeight;
	cloudLayer_->SetParams(params);
}

void StageEnvironment::InitializeClouds(DirectXCore* dxCore) {
	// パラメータは LoadFromJson（root["cloudLayer"]）で先に読んだ値を使う
	CreateCloudLayer();
	cloudLayer_->Initialize(dxCore, kCloudNoisePath);
	if (skybox_) {
		skybox_->SetCloudLayer(cloudLayer_.get());
	}
	if (object3DManager_) {
		object3DManager_->SetCloudLayer(cloudLayer_.get());
	}
}

void StageEnvironment::InitializeRaymarchClouds(DirectXCore* dxCore, SRVManager* srvManager,
	uint32_t screenWidth, uint32_t screenHeight, const std::vector<Vector3>& shaftPath) {
	if (!raymarcher_) {
		raymarcher_ = std::make_unique<CloudRaymarcher>();
	}
	raymarcher_->Initialize(dxCore, srvManager, screenWidth, screenHeight);
	raymarcher_->SetShaftPath(shaftPath);
	// 太陽の向きは今の平行光源から取る（以降はセクションの切り替えで ApplyValues が更新する）
	if (auto* lm = LightManager::GetInstance(); lm && lm->GetDirectionalLightData()) {
		const Vector3 d = lm->GetDirectionalLightData()->direction;
		raymarcher_->SetSunDirection({ -d.x, -d.y, -d.z });
	}
}

void StageEnvironment::UpdateClouds(float deltaTime, const Vector3& eyePosition) {
	ARC_PROFILE_SCOPE("StageEnvironment::UpdateClouds");
	if (cloudLayer_) {
		cloudLayer_->Update(deltaTime, eyePosition);
	}
	if (raymarcher_) {
		// 自機の進む向きと逆へ流す。降下の前に止める
		const float span = cloudFlow_.fadeEndSec - cloudFlow_.fadeStartSec;
		const float fade = span > kNearZero
			? 1.0f - std::clamp((stageSec_ - cloudFlow_.fadeStartSec) / span, 0.0f, 1.0f)
			: (stageSec_ < cloudFlow_.fadeEndSec ? 1.0f : 0.0f);
		const float s = cloudFlow_.speed * fade;
		raymarcher_->SetExtraWind({ -cloudFlowForward_.x * s, -cloudFlowForward_.y * s });
		raymarcher_->Update(deltaTime);
	}
}

void StageEnvironment::SetCloudFlowDirection(Vector2 forwardXZ) {
	const float len = std::sqrt(forwardXZ.x * forwardXZ.x + forwardXZ.y * forwardXZ.y);
	if (len > kTinyEpsilon) {
		cloudFlowForward_ = { forwardXZ.x / len, forwardXZ.y / len };
	}
}

void StageEnvironment::DrawRaymarchClouds(const Camera& camera, RenderTexture* sceneTarget) {
	if (!raymarcher_ || !skybox_) {
		return;
	}
	const float visibility = RaymarchVisibility();
	if (visibility <= 0.0f) { // 消えきったらパスごと止める
		return;
	}
	// 濃さは描く間だけ掛ける（JSON・ImGui の Opacity は書き換えない）
	const CloudRaymarcher::Params original = raymarcher_->GetParams();
	CloudRaymarcher::Params faded = original;
	faded.opacity = original.opacity * visibility;
	raymarcher_->SetParams(faded);
	raymarcher_->Draw(camera, sceneTarget, skybox_->GetCubemapFilePath());
	raymarcher_->SetParams(original);
}

float StageEnvironment::RaymarchVisibility() const {
	if (stageSec_ < raymarchOff_.sec) {
		return 1.0f;
	}
	if (raymarchOff_.fadeSec <= 0.0f) {
		return 0.0f;
	}
	return std::clamp(1.0f - (stageSec_ - raymarchOff_.sec) / raymarchOff_.fadeSec, 0.0f, 1.0f);
}

float StageEnvironment::GetCloudDropletTarget(const Vector3& eyePosition) const {
	if (!raymarcher_) {
		return 0.0f;
	}
	const CloudRaymarcher::Params& p = raymarcher_->GetParams();
	if (!p.enabled || p.opacity <= 0.0f) {
		return 0.0f;
	}
	const float y = eyePosition.y;
	const float inside = Easing::SmoothStep(p.bottom, p.bottom + kCloudDropletEdge, y, kNearZero)
	                   * (1.0f - Easing::SmoothStep(p.top - kCloudDropletEdge, p.top, y, kNearZero));
	return inside * (std::min)(p.opacity, 1.0f);
}

void StageEnvironment::Finalize() {
	if (object3DManager_) {
		object3DManager_->SetCloudLayer(nullptr);
	}
	if (skybox_) {
		skybox_->SetCloudLayer(nullptr);
	}
	cloudLayer_.reset();
	raymarcher_.reset();
}

int StageEnvironment::FindSectionIndex(float stageSec) const {
	if (sections_.empty()) {
		return -1;
	}
	int idx = 0;
	for (int i = 0; i < static_cast<int>(sections_.size()); ++i) {
		if (stageSec >= sections_[i].startSec) {
			idx = i;
		} else {
			break;
		}
	}
	return idx;
}

int StageEnvironment::FindSkyIndex(float stageSec) const {
	if (sections_.empty()) {
		return -1;
	}
	int idx = 0;
	for (int i = 0; i < static_cast<int>(sections_.size()); ++i) {
		// 遷移窓の先頭（startSec - blendSec/2）を跨いだ時点で「次の空」に移る。
		// こうすると Skybox の BlendTo と値の補間窓が中心を共有する。
		const float enter = sections_[i].startSec - sections_[i].blendSec * 0.5f;
		if (stageSec >= enter) {
			idx = i;
		} else {
			break;
		}
	}
	return idx;
}

std::string StageEnvironment::ResolveIblPath(int index) const {
	for (int i = index; i >= 0; --i) {
		if (!sections_[i].iblPath.empty()) {
			return sections_[i].iblPath;
		}
		if (!sections_[i].skyboxPath.empty()) {
			return sections_[i].skyboxPath;
		}
	}
	return skybox_ ? skybox_->GetCubemapFilePath() : std::string();
}

void StageEnvironment::ApplyIbl(int index, bool force) {
	const std::string path = ResolveIblPath(index);
	if (path.empty() || (!force && path == iblPath_)) {
		return;
	}
	TextureManager::GetInstance()->LoadTexture(path);
	iblPath_ = path;
	if (onCubemapChanged_) {
		onCubemapChanged_(path);
	}
}

const std::string* StageEnvironment::ResolveCubemapPath(int index) const {
	for (int i = index; i >= 0; --i) {
		if (!sections_[i].skyboxPath.empty()) {
			return &sections_[i].skyboxPath;
		}
	}
	return nullptr;
}

void StageEnvironment::Evaluate(float stageSec, StageEnvValues& out) const {
	const int n = static_cast<int>(sections_.size());
	const int i = FindSectionIndex(stageSec);
	if (i < 0) {
		return;
	}

	const StageEnvValues cur = ToValues(sections_[i]);

	// ①このセクションの「開始境界」の窓の中か（前のセクションから入ってきている途中）
	if (i > 0) {
		const float half = sections_[i].blendSec * 0.5f;
		if (half > 0.0f && stageSec < sections_[i].startSec + half) {
			const float u = (stageSec - (sections_[i].startSec - half)) / (half * 2.0f);
			out = BlendValues(ToValues(sections_[i - 1]), cur, std::clamp(u, 0.0f, 1.0f));
			return;
		}
	}

	// ②次のセクションの「開始境界」の窓に入っているか
	if (i + 1 < n) {
		const float half = sections_[i + 1].blendSec * 0.5f;
		if (half > 0.0f && stageSec > sections_[i + 1].startSec - half) {
			const float u = (stageSec - (sections_[i + 1].startSec - half)) / (half * 2.0f);
			out = BlendValues(cur, ToValues(sections_[i + 1]), std::clamp(u, 0.0f, 1.0f));
			return;
		}
	}

	// ③窓の外＝このセクションの素の値
	out = cur;
}

void StageEnvironment::ApplyValues(const StageEnvValues& v, bool applyTint) {
	if (skybox_ && applyTint) {
		skybox_->SetColor(v.skyTint);
	}

	auto* lm = LightManager::GetInstance();
	if (lm && lm->GetDirectionalLightData()) {
		Vector3 dir = v.lightDir;
		const float len = Length(dir);
		if (len > kSquaredEpsilon) {
			dir = { dir.x / len, dir.y / len, dir.z / len };
		}
		lm->SetDirectionalLightDirection(dir);
		lm->SetDirectionalLightColor(v.lightColor);
		lm->SetDirectionalLightIntensity(v.lightIntensity);
		// 雲の陰影は太陽へ向かう向き（光の進む向きの逆）で取る
		if (cloudLayer_) {
			cloudLayer_->SetSunDirection({ -dir.x, -dir.y, -dir.z });
		}
		if (raymarcher_) {
			raymarcher_->SetSunDirection({ -dir.x, -dir.y, -dir.z });
		}
	}

	// 距離フォグ（Object3D 系 PS の b6）。Primitive/パーティクル/Skybox は対象外。
	if (object3DManager_) {
		Object3DManager::FogParams fp{};
		fp.color = v.fogColor;
		fp.nearDist = v.fogNear;
		fp.farDist = v.fogFar;
		fp.density = v.fogDensity;
		fp.enabled = 1;
		object3DManager_->SetFogParams(fp);
	}
}

void StageEnvironment::Update(float stageSec, bool applyTint) {
	ARC_PROFILE_SCOPE("StageEnvironment::Update");
	stageSec_ = stageSec;
	if (sections_.empty()) { // セクション未定義なら従来どおり何もしない
		return;
	}

	const int sky = FindSkyIndex(stageSec);
	if (sky != skyIndex_) {
		const std::string* path = ResolveCubemapPath(sky);
		// 前方へ進んだ時だけクロスフェード。巻き戻し（F4/手動）は即差し替えにする。
		const bool forward = (sky > skyIndex_);
		if (path && skybox_ && *path != skybox_->GetCubemapFilePath()) {
			if (forward && sky >= 0 && sections_[sky].blendSec > 0.0f) {
				skybox_->BlendTo(*path, sections_[sky].blendSec);
			} else {
				skybox_->SetCubemap(*path);
			}
		}
		skyIndex_ = sky;
		// 環境マップは空と別に持てる（iblPath）
		ApplyIbl(sky, false);
	}

	// 値が変わった時（区間の切り替えの補間中・ImGui で区間の値を変えた時）だけ書き込む。
	// 区間の途中ではライト・フォグ・空の着色に触らないので、演出や ImGui がその場で変えた値はそのまま残る
	StageEnvValues next{};
	Evaluate(stageSec, next);
	if (!SameValues(next, current_)) {
		current_ = next;
		ApplyValues(current_, applyTint);
	}
}

void StageEnvironment::Reset(float stageSec) {
	stageSec_ = stageSec;
	if (sections_.empty()) {
		return;
	}

	const int sky = FindSkyIndex(stageSec);
	const std::string* path = ResolveCubemapPath(sky);
	if (path && skybox_ && *path != skybox_->GetCubemapFilePath()) {
		skybox_->SetCubemap(*path);   // Seek 中はクロスフェードしない（色の確認にならないため）
	}
	skyIndex_ = sky;
	// 演出（スタート演出のカタパルト等）が環境マップを替えた後に呼ばれるので、同じでも貼り直す
	ApplyIbl(sky, true);

	Evaluate(stageSec, current_);
	ApplyValues(current_, true);
}

template <class Self, class Visitor>
void StageEnvironment::VisitTuning(Self& self, const Visitor& v) {
	v.List("sections", self.sections_, [](auto& s, const auto& o) {
		o("name", s.name);
		o("startSec", s.startSec);
		o("blendSec", s.blendSec);
		o("skyboxPath", s.skyboxPath);
		o("iblPath", s.iblPath);
		o("skyboxTint", s.skyboxTint);

		o("lightDir", s.lightDir);
		o("lightColor", s.lightColor);
		o("lightIntensity", s.lightIntensity);

		o("fogColor", s.fogColor);
		o("fogNear", s.fogNear);
		o("fogFar", s.fogFar);
		o("fogDensity", s.fogDensity);
	});
	if constexpr (Visitor::kIsReader) {
		if (v.Json()["sections"].IsArray()) {
			std::stable_sort(self.sections_.begin(), self.sections_.end(),
				[](const StageSection& a, const StageSection& b) { return a.startSec < b.startSec; });
			self.skyIndex_ = -1;
		}
	}

	// 雲海のパラメータは GPU の準備（InitializeRaymarchClouds）より先に読まれるので、器だけ先に作って持っておく
	if (v.IncludeIf(self.raymarcher_ != nullptr)) {
		v.Section("raymarchClouds", [&self](const auto& clouds) {
			if constexpr (Visitor::kIsReader) {
				if (!self.raymarcher_) {
					self.raymarcher_ = std::make_unique<CloudRaymarcher>();
				}
				self.raymarcher_->LoadFromJson(clouds.Json());
			} else {
				self.raymarcher_->SaveToJson(clouds.Json());
			}
		});
	}
	// 遠景の雲のパラメータも GPU の準備（InitializeClouds）より先に読まれるので、器だけ先に作って持っておく
	if (v.IncludeIf(self.cloudLayer_ != nullptr)) {
		v.Section("cloudLayer", [&self](const auto& cloud) {
			if constexpr (Visitor::kIsReader) {
				self.CreateCloudLayer();
			}
			CloudLayer::Params params = self.cloudLayer_->GetParams();
			params.Visit(cloud);
			if constexpr (Visitor::kIsReader) {
				self.cloudLayer_->SetParams(params);
			}
		});
	}
	v.Section("cloudFlow", [&self](const auto& flow) {
		flow("speed", self.cloudFlow_.speed);
		flow("fadeStartSec", self.cloudFlow_.fadeStartSec);
		flow("fadeEndSec", self.cloudFlow_.fadeEndSec);
	});
	v.Section("raymarchCloudsOff", [&self](const auto& off) {
		off("sec", self.raymarchOff_.sec);
		off("fadeSec", self.raymarchOff_.fadeSec);
	});
}

void StageEnvironment::LoadFromJson(const JsonValue& root) {
	VisitTuning(*this, JsonTuning::Reader(root));
}

void StageEnvironment::SaveToJson(JsonValue& root) const {
	VisitTuning(*this, JsonTuning::Writer(root));
}

void StageEnvironment::OnImGuiTuning(bool& changed, const std::function<void(float)>& seekTo) {
	if (!ImGui::CollapsingHeader("Stage Sections", ImGuiTreeNodeFlags_DefaultOpen)) {
		return;
	}

	DrawSectionList(changed, seekTo);

	// ----- 選択セクションの編集 -----
	if (selected_ < 0 || selected_ >= static_cast<int>(sections_.size())) {
		ImGui::TextDisabled("（一覧から選択すると編集できます）");
		return;
	}
	StageSection& s = sections_[selected_];
	ImGui::SeparatorText("Selected");

	DrawSectionTiming(s, changed);
	DrawSectionSky(s, changed);
	DrawSectionLightAndFog(s, changed);
}

void StageEnvironment::DrawSectionList(bool& changed, const std::function<void(float)>& seekTo) {
	ImGui::TextDisabled("道中の空/光/フォグを経過秒で切り替える。0件なら従来動作。");
	ImGui::Text("Now: sky=%d  tint=(%.2f %.2f %.2f)  lightI=%.2f",
		skyIndex_, current_.skyTint.x, current_.skyTint.y, current_.skyTint.z, current_.lightIntensity);

	if (ImGui::Button("Add Section")) {
		StageSection s{};
		s.startSec = sections_.empty() ? 0.0f : sections_.back().startSec + kNewSectionIntervalSec;
		s.name = "Section" + std::to_string(sections_.size());
		sections_.push_back(std::move(s));
		selected_ = static_cast<int>(sections_.size()) - 1;
		skyIndex_ = -1;
		changed = true;
	}
	ImGui::SameLine();
	if (ImGui::Button("Remove Selected") && selected_ >= 0 && selected_ < static_cast<int>(sections_.size())) {
		sections_.erase(sections_.begin() + selected_);
		selected_ = -1;
		skyIndex_ = -1;
		changed = true;
	}

	// ----- 一覧 -----
	for (int i = 0; i < static_cast<int>(sections_.size()); ++i) {
		ImGui::PushID(i);
		char label[128];
		std::snprintf(label, sizeof(label), "%2d  %-14s  %6.1fs", i, sections_[i].name.c_str(), sections_[i].startSec);
		if (ImGui::Selectable(label, selected_ == i)) {
			selected_ = i;
		}
		if (seekTo) {
			ImGui::SameLine();
			if (ImGui::SmallButton("Jump")) {
				seekTo(sections_[i].startSec);
			}
		}
		ImGui::PopID();
	}
}

void StageEnvironment::DrawSectionTiming(StageSection& s, bool& changed) {
	// 入力中に毎フレーム詰め直すと編集が打ち消されるので、選択が変わった時だけ同期する。
	static char sNameBuf[64] = {};
	static int  sNameBufFor = -2;
	if (sNameBufFor != selected_) {
		std::snprintf(sNameBuf, sizeof(sNameBuf), "%s", s.name.c_str());
		sNameBufFor = selected_;
	}
	if (ImGui::InputText("Name", sNameBuf, sizeof(sNameBuf))) {
		s.name = sNameBuf;
	}
	if (ImGui::IsItemDeactivatedAfterEdit()) {
		changed = true;
	}

	if (ImGui::DragFloat("Start (s)", &s.startSec, 0.5f, 0.0f, 1800.0f, "%.1f")) {}
	if (ImGui::IsItemDeactivatedAfterEdit()) {
		std::stable_sort(sections_.begin(), sections_.end(),
			[](const StageSection& a, const StageSection& b) { return a.startSec < b.startSec; });
		selected_ = -1;
		skyIndex_ = -1;
		changed = true;
	}
	if (ImGui::DragFloat("Blend (s)", &s.blendSec, 0.1f, 0.0f, 30.0f, "%.1f")) {}
	if (ImGui::IsItemDeactivatedAfterEdit()) { skyIndex_ = -1; changed = true; }
}

void StageEnvironment::DrawSectionSky(StageSection& s, bool& changed) {
	// 候補 Cubemap。StagePlayScene の "Skybox" セクションと同じ並び。
	static const char* kCubemaps[] = {
		"",   // = 前のセクションを引き継ぐ
		"Resources/Cubemaps/title_clear_sky.dds",
		"Resources/Cubemaps/rogland_clear_night_8k.dds",
		"Resources/Cubemaps/rogland_clear_night_4k.dds",
		"Resources/Cubemaps/passendorf_snow_8k.dds",
	};

	ImGui::SeparatorText("Sky");
	int sel = 0;
	for (int k = 0; k < IM_ARRAYSIZE(kCubemaps); ++k) {
		if (s.skyboxPath == kCubemaps[k]) { sel = k; break; }
	}
	if (ImGui::Combo("Cubemap", &sel, kCubemaps, IM_ARRAYSIZE(kCubemaps))) {
		s.skyboxPath = kCubemaps[sel];
		skyIndex_ = -1;   // 次の Update で貼り直させる
		changed = true;
	}
	ImGui::TextDisabled("（空欄 = 前のセクションの空を引き継ぐ）");
	{
		static const char* kIbls[] = {
			"",   // = 前のセクションを引き継ぐ（空を替えたセクションでは空と同じ）
			"Resources/Cubemaps/stage_white_ibl.dds",
			"Resources/Cubemaps/stage_cloudtop_ibl.dds",
			"Resources/Cubemaps/title_clear_sky_ibl.dds",
			"Resources/Cubemaps/title_clear_sky.dds",
			"Resources/Cubemaps/hub_temple_ibl.dds",
		};
		int iblSel = 0;
		for (int k = 0; k < IM_ARRAYSIZE(kIbls); ++k) {
			if (s.iblPath == kIbls[k]) { iblSel = k; break; }
		}
		if (ImGui::Combo("IBL", &iblSel, kIbls, IM_ARRAYSIZE(kIbls))) {
			s.iblPath = kIbls[iblSel];
			skyIndex_ = -1;
			changed = true;
		}
		ImGui::TextDisabled("（映り込み専用。空欄 = 引き継ぐ。雲の上は下を雲の白にした stage_cloudtop_ibl）");
		ImGui::Text("now IBL: %s", iblPath_.c_str());
	}
	ImGui::ColorEdit4("Tint", &s.skyboxTint.x);
	if (ImGui::IsItemDeactivatedAfterEdit()) {
		changed = true;
	}
}

void StageEnvironment::DrawSectionLightAndFog(StageSection& s, bool& changed) {
	ImGui::SeparatorText("Directional Light");
	ImGui::DragFloat3("Direction", &s.lightDir.x, 0.01f, -1.0f, 1.0f, "%.2f");
	if (ImGui::IsItemDeactivatedAfterEdit()) {
		changed = true;
	}
	ImGui::ColorEdit4("Light Color", &s.lightColor.x);
	if (ImGui::IsItemDeactivatedAfterEdit()) {
		changed = true;
	}
	ImGui::DragFloat("Intensity", &s.lightIntensity, 0.02f, 0.0f, 10.0f, "%.2f");
	if (ImGui::IsItemDeactivatedAfterEdit()) {
		changed = true;
	}

	ImGui::SeparatorText("Fog（Phase B で接続。今は保存のみ）");
	ImGui::ColorEdit4("Fog Color", &s.fogColor.x);
	if (ImGui::IsItemDeactivatedAfterEdit()) {
		changed = true;
	}
	ImGui::DragFloat("Fog Near", &s.fogNear, 1.0f, 0.0f, 5000.0f, "%.0f");
	if (ImGui::IsItemDeactivatedAfterEdit()) {
		changed = true;
	}
	ImGui::DragFloat("Fog Far", &s.fogFar, 1.0f, 0.0f, 20000.0f, "%.0f");
	if (ImGui::IsItemDeactivatedAfterEdit()) {
		changed = true;
	}
	ImGui::DragFloat("Fog Density", &s.fogDensity, 0.01f, 0.0f, 4.0f, "%.2f");
	if (ImGui::IsItemDeactivatedAfterEdit()) {
		changed = true;
	}
}

void StageEnvironment::OnImGuiClouds(bool& changed) {
	if (!cloudLayer_ || !ImGui::CollapsingHeader("Clouds")) {
		return;
	}
	ImGui::TextDisabled("タイトルと同じ遠景の雲（ステージの値は StagePlay.json の cloudLayer）");
	cloudLayer_->OnImGui();
	if (ImGui::Button("Save##StageClouds")) {
		changed = true;
	}
}

void StageEnvironment::OnImGuiRaymarchClouds() {
	if (!raymarcher_) {
		return;
	}
	// 確認用の表示は 1 か所にまとめて、雲のパラメータとは別の見出しにする（開いたまま切り替えやすいように）
	if (ImGui::CollapsingHeader("Cloud Debug View", ImGuiTreeNodeFlags_DefaultOpen)) {
		raymarcher_->OnImGuiDebugView();
	}
	if (!ImGui::CollapsingHeader("Raymarch Clouds")) {
		return;
	}
	ImGui::TextDisabled("雲海（ゼノブレ式＋入口・出口は B'）。ステージの Save で Tuning/StagePlay.json に保存");
	ImGui::SeparatorText("Flow (against player forward)");
	ImGui::DragFloat("Flow Speed [m/s]", &cloudFlow_.speed, 0.5f, 0.0f, 500.0f);
	ImGui::DragFloat("Flow Fade Start (s)", &cloudFlow_.fadeStartSec, 0.1f, 0.0f, 300.0f);
	ImGui::DragFloat("Flow Fade End (s)", &cloudFlow_.fadeEndSec, 0.1f, 0.0f, 300.0f);
	ImGui::Text("forward (%.2f, %.2f)  now stage %.1f s", cloudFlowForward_.x, cloudFlowForward_.y, stageSec_);
	ImGui::SeparatorText("Off after leaving the clouds (11 L5)");
	ImGui::DragFloat("Off At (s)", &raymarchOff_.sec, 0.1f, 0.0f, 300.0f);
	ImGui::DragFloat("Off Fade (s)", &raymarchOff_.fadeSec, 0.05f, 0.0f, 5.0f);
	ImGui::Text("visibility now %.2f", RaymarchVisibility());
	raymarcher_->OnImGui();
}
