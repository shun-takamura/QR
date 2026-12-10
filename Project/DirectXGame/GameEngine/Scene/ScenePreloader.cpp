#include "ScenePreloader.h"
#include "DefaultTextures.h"
#include "DirectXCore.h"
#include "DStorageManager.h"
#include "TextureManager.h"
#include "ModelManager.h"
#include "ModelInstance.h"
#include "AnimatedMeshCache.h"
#include "SessionLogger.h"
#include "ConvertString.h"
#include "Profiling/LoadProfiler.h"
#include "Json/JsonValue.h"
#include "Json/JsonParser.h"
#include "Json/JsonWriter.h"
#include <algorithm>
#include <climits>
#include <filesystem>
#include <format>
#include <unordered_set>
#include <objbase.h>

namespace ArcanaEngine {

namespace {
	// メインスレッドで GPU フェーズに使ってよい 1 フレームの時間（最低 1 件は進める）
	constexpr double kGpuBudgetMs = 3.0;
	constexpr const char* kManifestDir = "Resources/Json/Preload/";

	// 残りを一度に全部送るときの GPU フェーズの時間（実質無制限）[ms]
	constexpr double kUnlimitedBudgetMs = 1e9;
	// 進み具合（0〜1）：テクスチャの CPU フェーズ中 / GPU フェーズが占める幅 / テクスチャ待ち / モデルの CPU / GPU / 待ち
	constexpr float kProgressCpuTextures = 0.1f;
	constexpr float kProgressGpuTexturesRange = 0.4f;
	constexpr float kProgressWaitTextures = 0.5f;
	constexpr float kProgressCpuModels = 0.6f;
	constexpr float kProgressGpuModels = 0.7f;
	constexpr float kProgressWaitModels = 0.9f;
}

ScenePreloader* ScenePreloader::GetInstance() {
	static ScenePreloader sInstance;
	return &sInstance;
}

void ScenePreloader::Initialize(DirectXCore* dxCore) {
	dxCore_ = dxCore;
}

void ScenePreloader::Finalize() {
	JoinWorker();
	textureBatches_.clear();
	pendingMeshes_.clear();
	manifest_.Clear();
	stage_ = Stage::kIdle;
	dxCore_ = nullptr;
}

//====================
// 先読み
//====================

void ScenePreloader::Begin(const std::string& sceneName) {
	if (!dxCore_) {
		return;
	}
	if (IsBusy()) {
		CompleteNow();
	}

	sceneName_ = sceneName;
	manifest_.Clear();
	nextTexture_ = 0;
	nextMesh_ = 0;
	nextModel_ = 0;
	pendingMeshes_.clear();
	textureBatches_.clear();
	if (!LoadManifest(ManifestPath(sceneName), manifest_) || manifest_.Empty()) {
		// マニフェストが無い（まだ一度も Debug でそのシーンを読んでいない）：何もしない。シーンは今までどおり同期で読む
		stage_ = Stage::kDone;
		return;
	}
	beginMs_ = LoadProfiler::NowMs();
	StartWorker(Stage::kCpuTextures);
}

void ScenePreloader::Update() {
	switch (stage_) {
	case Stage::kCpuTextures:
		if (workerDone_) {
			JoinWorker();
			stage_ = Stage::kGpuTextures;
		}
		break;
	case Stage::kGpuTextures:
		UpdateGpuTextures(kGpuBudgetMs);
		FinishCompletedTextureBatches(false);
		if (nextTexture_ >= manifest_.textures.size() && nextMesh_ >= pendingMeshes_.size()) {
			stage_ = Stage::kWaitTextures;
		}
		break;
	case Stage::kWaitTextures:
		FinishCompletedTextureBatches(false);
		if (textureBatches_.empty()) {
			StartModels();
		}
		break;
	case Stage::kCpuModels:
		if (workerDone_) {
			JoinWorker();
			stage_ = Stage::kGpuModels;
		}
		break;
	case Stage::kGpuModels:
		UpdateGpuModels(kGpuBudgetMs);
		FinishCompletedTextureBatches(false);
		if (nextModel_ >= manifest_.models.size()) {
			stage_ = Stage::kWaitModels;
		}
		break;
	case Stage::kWaitModels:
		FinishCompletedTextureBatches(false);
		if (textureBatches_.empty()) {
			Finish();
		}
		break;
	default:
		break;
	}
}

void ScenePreloader::CompleteNow() {
	if (!IsBusy()) {
		return;
	}

	JoinWorker();
	if (stage_ == Stage::kCpuTextures || stage_ == Stage::kGpuTextures || stage_ == Stage::kWaitTextures) {
		// 残りのテクスチャをまとめて送り、1 回だけ待って仕上げる
		UpdateGpuTextures(kUnlimitedBudgetMs);
		FinishCompletedTextureBatches(true);
		// モデルの CPU フェーズはまだ始めていない：シーンの Initialize が LoadModel で読む
	}
	else {
		// モデルの CPU フェーズは JoinWorker で終わっている。残りの GPU フェーズをまとめて送り、1 回だけ待って仕上げる
		UpdateGpuModels(kUnlimitedBudgetMs);
		FinishCompletedTextureBatches(true);
	}
	Finish();
}

float ScenePreloader::GetProgress() const {
	switch (stage_) {
	case Stage::kIdle:        return 0.0f;
	case Stage::kCpuTextures: return kProgressCpuTextures;
	case Stage::kGpuTextures:
		return kProgressCpuTextures + kProgressGpuTexturesRange * (manifest_.textures.empty() ? 1.0f
			: static_cast<float>(nextTexture_) / static_cast<float>(manifest_.textures.size()));
	case Stage::kWaitTextures: return kProgressWaitTextures;
	case Stage::kCpuModels:    return kProgressCpuModels;
	case Stage::kGpuModels:    return kProgressGpuModels;
	case Stage::kWaitModels:   return kProgressWaitModels;
	default:                  return 1.0f;
	}
}

void ScenePreloader::StartWorker(Stage stage) {
	JoinWorker();
	stage_ = stage;
	workerDone_ = false;

	if (stage == Stage::kCpuTextures) {
		worker_ = std::thread([this]() {
			// WIC（png などのデコード）はスレッドごとに COM の初期化が要る
			const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
			for (const ShaderEntry& s : manifest_.shaders) {
				dxCore_->LoadShaderBlob(s.path, s.profile.c_str());
			}
			auto* tm = TextureManager::GetInstance();
			for (const TextureEntry& t : manifest_.textures) {
				tm->LoadTextureCPU(t.path, t.linear);
			}
			// アニメーションするモデル（.mesh のヘッダ・.skel・既定の .anim）と、姿勢の切り替えで使う .anim
			auto* amc = AnimatedMeshCache::GetInstance();
			for (const ModelEntry& m : manifest_.animatedModels) {
				if (amc->Contains(m.directory, m.file)) {
					continue;
				}
				if (auto data = AnimatedMeshCache::LoadCPU(m.directory, m.file)) {
					pendingMeshes_.push_back(std::move(data));
				}
			}
			for (const std::string& a : manifest_.animations) amc->GetAnimation(a);
			if (SUCCEEDED(co)) {
				CoUninitialize();
			}
			workerDone_ = true;
		});
	}
	else {
		worker_ = std::thread([this]() {
			auto* mm = ModelManager::GetInstance();
			for (const ModelEntry& m : manifest_.models) {
				// 待ちの列には入れない（Scene::ProcessAsyncLoads が同期で仕上げて DirectStorage を待たないように。送るのは UpdateGpuModels）
				mm->PreloadCPU(m.directory, m.file, false);
			}
			workerDone_ = true;
		});
	}
}

void ScenePreloader::JoinWorker() {
	if (worker_.joinable()) {
		worker_.join();
	}
}

void ScenePreloader::UpdateGpuTextures(double budgetMs) {
	auto* tm = TextureManager::GetInstance();
	auto* amc = AnimatedMeshCache::GetInstance();
	const double start = LoadProfiler::NowMs();
	TextureBatch batch;
	bool overBudget = false;
	while (nextTexture_ < manifest_.textures.size()) {
		const std::string path = manifest_.textures[nextTexture_++].path;
		// DirectStorage 経路は登録だけ（待たない）。それ以外の経路はその場でアップロードまで済む
		if (tm->BeginTextureGPUAsync(path)) {
			batch.finishers.push_back([tm, path]() { tm->FinishTextureGPU(path); });
		}
		if (LoadProfiler::NowMs() - start >= budgetMs) { overBudget = true; break; }
	}
	// アニメーションするモデル：バッファを作って転送を登録。仕上げ（インデックスのバリア）が済んでからキャッシュへ入れる
	while (!overBudget && nextMesh_ < pendingMeshes_.size()) {
		std::shared_ptr<AnimatedMeshData> data = pendingMeshes_[nextMesh_++];
		DirectXCore* dx = dxCore_;
		if (AnimatedMeshCache::CreateGPU(*data, dx, false)) {
			batch.finishers.push_back([amc, data, dx]() { AnimatedMeshCache::FinishGPU(*data, dx); amc->Insert(data); });
		} else {
			amc->Insert(data);
		}
		if (LoadProfiler::NowMs() - start >= budgetMs) {
			break;
		}
	}
	if (!batch.finishers.empty()) {
		batch.fence = DStorageManager::GetInstance()->SubmitWithFence();
		textureBatches_.push_back(std::move(batch));
	}
}

void ScenePreloader::UpdateGpuModels(double budgetMs) {
	auto* mm = ModelManager::GetInstance();
	const double start = LoadProfiler::NowMs();
	TextureBatch batch;
	while (nextModel_ < manifest_.models.size()) {
		const std::string file = manifest_.models[nextModel_++].file;
		// DirectStorage 経路はバッファを作って積むだけ（待たない）。FS 経路はその場で仕上げまで済む
		if (mm->BeginModelGPUAsync(file)) {
			batch.finishers.push_back([mm, file]() { mm->FinishModelGPU(file); });
		}
		if (LoadProfiler::NowMs() - start >= budgetMs) {
			break;
		}
	}
	if (!batch.finishers.empty()) {
		batch.fence = DStorageManager::GetInstance()->SubmitWithFence();
		textureBatches_.push_back(std::move(batch));
	}
}

void ScenePreloader::FinishCompletedTextureBatches(bool wait) {
	if (textureBatches_.empty()) {
		return;
	}
	auto* ds = DStorageManager::GetInstance();
	if (wait) {
		ds->SubmitAndWait();
	}

	// fence は送った順に終わるので、前から見て終わっていない所で止める
	size_t done = 0;
	for (; done < textureBatches_.size(); ++done) {
		if (!ds->IsFenceComplete(textureBatches_[done].fence)) {
			break;
		}
		for (const auto& finish : textureBatches_[done].finishers) finish();
	}
	textureBatches_.erase(textureBatches_.begin(), textureBatches_.begin() + done);
}

void ScenePreloader::StartModels() {
	if (manifest_.models.empty()) {
		Finish();
		return;
	}
	StartWorker(Stage::kCpuModels);
}

void ScenePreloader::Finish() {
	if (stage_ == Stage::kDone || stage_ == Stage::kIdle) {
		return;
	}
	stage_ = Stage::kDone;
	SessionLogger::GetInstance()->Write(SessionLogger::Category::kProfile, SessionLogger::Level::kInfo,
		std::format("LOAD kind=preload scene={} shaders={} textures={} models={} animated_models={} animations={} wall_ms={:.2f}",
			sceneName_, manifest_.shaders.size(), manifest_.textures.size(), manifest_.models.size(),
			pendingMeshes_.size(), manifest_.animations.size(), LoadProfiler::NowMs() - beginMs_));
	pendingMeshes_.clear();
}

//====================
// 記録
//====================

void ScenePreloader::BeginRecording() {
	if (!dxCore_) {
		return;
	}
	{
		std::lock_guard<std::mutex> lock(recordMutex_);
		recorded_.Clear();
		recording_ = true;
	}
	// 同じ物が何度も読まれる（キャッシュに当たる）ので、最初の 1 回だけ記録する
	auto seen = std::make_shared<std::unordered_set<std::string>>();
	TextureManager::GetInstance()->SetLoadObserver([this, seen](const std::string& path, bool linear) {
		std::lock_guard<std::mutex> lock(recordMutex_);
		if (recording_ && seen->insert("t:" + path).second) {
			recorded_.textures.push_back({ path, linear });
		}
	});
	ModelManager::GetInstance()->SetLoadObserver([this, seen](const std::string& dir, const std::string& file) {
		std::lock_guard<std::mutex> lock(recordMutex_);
		if (recording_ && seen->insert("m:" + file).second) {
			recorded_.models.push_back({ dir, file });
		}
	});
	AnimatedMeshCache::GetInstance()->SetLoadObserver([this, seen](const std::string& dir, const std::string& file) {
		std::lock_guard<std::mutex> lock(recordMutex_);
		if (recording_ && seen->insert("a:" + dir + "/" + file).second) {
			recorded_.animatedModels.push_back({ dir, file });
		}
	});
	AnimatedMeshCache::GetInstance()->SetAnimationObserver([this, seen](const std::string& path) {
		std::lock_guard<std::mutex> lock(recordMutex_);
		if (recording_ && seen->insert("c:" + path).second) {
			recorded_.animations.push_back(path);
		}
	});
	dxCore_->SetShaderLoadObserver([this, seen](const std::wstring& path, const wchar_t* profile) {
		std::lock_guard<std::mutex> lock(recordMutex_);
		if (recording_ && seen->insert("s:" + ConvertString(path) + "|" + ConvertString(std::wstring(profile))).second) {
			recorded_.shaders.push_back({ path, profile });
		}
	});
}

void ScenePreloader::EndRecording(const std::string& sceneName) {
	if (!dxCore_) {
		return;
	}
	TextureManager::GetInstance()->SetLoadObserver(nullptr);
	ModelManager::GetInstance()->SetLoadObserver(nullptr);
	AnimatedMeshCache::GetInstance()->SetLoadObserver(nullptr);
	AnimatedMeshCache::GetInstance()->SetAnimationObserver(nullptr);
	dxCore_->SetShaderLoadObserver(nullptr);

	Manifest recorded;
	{
		std::lock_guard<std::mutex> lock(recordMutex_);
		if (!recording_) {
			return;
		}
		recording_ = false;
		recorded = std::move(recorded_);
		recorded_.Clear();
	}
#ifdef _DEBUG
	// 記録したモデルが使うテクスチャも足す。モデルがもう仕上がっていると（Debug はシーンエディタが起動時に全モデルを読む）
	// LoadModel がすぐ戻ってテクスチャを読む処理が走らず、記録に入らない。入っていないと先読みの仕上げの中で同期で読むことになる
	{
		std::unordered_set<std::string> seenTextures;
		for (const TextureEntry& t : recorded.textures) seenTextures.insert(t.path);
		auto addTexture = [&](const std::string& path, bool linear) {
			// 白のフォールバックは手続きで作る物なのでファイルから読まない
			if (path.empty() || path == DefaultTextures::kWhite) {
				return;
			}
			if (seenTextures.insert(path).second) {
				recorded.textures.push_back({ path, linear });
			}
		};
		auto* mm = ModelManager::GetInstance();
		for (const ModelEntry& m : recorded.models) {
			const ModelInstance* model = mm->FindModel(m.file);
			if (!model || !model->IsGPUReady()) {
				continue;
			}
			for (const RenderSubmesh& sm : model->GetSubmeshes()) {
				addTexture(sm.textureFilePath, false);
				addTexture(sm.normalMapFilePath, true);
				addTexture(sm.heightMapFilePath, true);
				addTexture(sm.terrainColorArrayPath, false);
				addTexture(sm.terrainNormalArrayPath, true);
			}
		}
	}
	if (recorded.Empty()) {
		return;
	}
	// 上書きせず、今のマニフェストに無い物だけ足す（雲の上から始めた時と HUB から来た時で読む物が少し違うため。
	// 一から作り直すときはファイルを消す）
	const std::string path = ManifestPath(sceneName);
	Manifest merged;
	LoadManifest(path, merged);
	const size_t before = merged.Count();
	std::unordered_set<std::string> have;
	for (const ShaderEntry& s : merged.shaders) have.insert("s:" + ConvertString(s.path) + "|" + ConvertString(s.profile));
	for (const TextureEntry& t : merged.textures) have.insert("t:" + t.path);
	for (const ModelEntry& m : merged.models) have.insert("m:" + m.file);
	for (const ModelEntry& m : merged.animatedModels) have.insert("a:" + m.directory + "/" + m.file);
	for (const std::string& a : merged.animations) have.insert("c:" + a);
	for (const ShaderEntry& s : recorded.shaders) {
		if (have.insert("s:" + ConvertString(s.path) + "|" + ConvertString(s.profile)).second) {
			merged.shaders.push_back(s);
		}
	}
	for (const TextureEntry& t : recorded.textures) {
		if (have.insert("t:" + t.path).second) {
			merged.textures.push_back(t);
		}
	}
	for (const ModelEntry& m : recorded.models) {
		if (have.insert("m:" + m.file).second) {
			merged.models.push_back(m);
		}
	}
	for (const ModelEntry& m : recorded.animatedModels) {
		if (have.insert("a:" + m.directory + "/" + m.file).second) {
			merged.animatedModels.push_back(m);
		}
	}
	for (const std::string& a : recorded.animations) {
		if (have.insert("c:" + a).second) {
			merged.animations.push_back(a);
		}
	}
	if (merged.Count() != before || before == 0) {
		SaveManifest(path, sceneName, merged);
	}
#else
	(void)sceneName;
#endif
}

//====================
// マニフェスト（Resources/Json/Preload/<シーン名>.json）
//====================

std::string ScenePreloader::ManifestPath(const std::string& sceneName) {
	return kManifestDir + sceneName + ".json";
}

bool ScenePreloader::LoadManifest(const std::string& path, Manifest& out) {
	if (!std::filesystem::exists(path)) {
		return false;
	}
	const auto parsed = JsonParser::ParseFile(path);
	if (!parsed.success || !parsed.value.IsObject()) {
		return false;
	}
	const JsonValue& root = parsed.value;

	if (const JsonValue* a = root.Find("shaders"); a && a->IsArray()) {
		for (const JsonValue& e : a->AsArray()) {
			if (!e.IsObject()) {
				continue;
			}
			out.shaders.push_back({ ConvertString(e["path"].AsString(std::string())), ConvertString(e["profile"].AsString(std::string())) });
		}
	}
	if (const JsonValue* a = root.Find("textures"); a && a->IsArray()) {
		for (const JsonValue& e : a->AsArray()) {
			if (!e.IsObject()) {
				continue;
			}
			out.textures.push_back({ e["path"].AsString(std::string()), e["linear"].AsBool(false) });
		}
	}
	if (const JsonValue* a = root.Find("models"); a && a->IsArray()) {
		for (const JsonValue& e : a->AsArray()) {
			if (!e.IsObject()) {
				continue;
			}
			out.models.push_back({ e["dir"].AsString(std::string()), e["file"].AsString(std::string()) });
		}
	}
	if (const JsonValue* a = root.Find("animatedModels"); a && a->IsArray()) {
		for (const JsonValue& e : a->AsArray()) {
			if (!e.IsObject()) {
				continue;
			}
			out.animatedModels.push_back({ e["dir"].AsString(std::string()), e["file"].AsString(std::string()) });
		}
	}
	if (const JsonValue* a = root.Find("animations"); a && a->IsArray()) {
		for (const JsonValue& e : a->AsArray()) {
			if (e.IsString()) {
				out.animations.push_back(e.AsString());
			}
		}
	}
	// 空のパスは読まない
	std::erase_if(out.shaders, [](const ShaderEntry& s) { return s.path.empty() || s.profile.empty(); });
	std::erase_if(out.textures, [](const TextureEntry& t) { return t.path.empty(); });
	std::erase_if(out.models, [](const ModelEntry& m) { return m.file.empty(); });
	std::erase_if(out.animatedModels, [](const ModelEntry& m) { return m.file.empty(); });
	std::erase_if(out.animations, [](const std::string& a) { return a.empty(); });
	return true;
}

bool ScenePreloader::SaveManifest(const std::string& path, const std::string& sceneName, const Manifest& manifest) {
	JsonValue root = JsonValue::MakeObject();
	root["scene"] = JsonValue(sceneName);
	root["note"] = JsonValue(std::string("Debug でこのシーンを読んだときに自動で書き出す（ScenePreloader）。手で直さない"));

	JsonValue shaders = JsonValue::MakeArray();
	for (const ShaderEntry& s : manifest.shaders) {
		JsonValue e = JsonValue::MakeObject();
		e["path"] = JsonValue(ConvertString(s.path));
		e["profile"] = JsonValue(ConvertString(s.profile));
		shaders.Push(std::move(e));
	}
	root["shaders"] = std::move(shaders);

	JsonValue textures = JsonValue::MakeArray();
	for (const TextureEntry& t : manifest.textures) {
		JsonValue e = JsonValue::MakeObject();
		e["path"] = JsonValue(t.path);
		e["linear"] = JsonValue(t.linear);
		textures.Push(std::move(e));
	}
	root["textures"] = std::move(textures);

	JsonValue models = JsonValue::MakeArray();
	for (const ModelEntry& m : manifest.models) {
		JsonValue e = JsonValue::MakeObject();
		e["dir"] = JsonValue(m.directory);
		e["file"] = JsonValue(m.file);
		models.Push(std::move(e));
	}
	root["models"] = std::move(models);

	JsonValue animatedModels = JsonValue::MakeArray();
	for (const ModelEntry& m : manifest.animatedModels) {
		JsonValue e = JsonValue::MakeObject();
		e["dir"] = JsonValue(m.directory);
		e["file"] = JsonValue(m.file);
		animatedModels.Push(std::move(e));
	}
	root["animatedModels"] = std::move(animatedModels);

	JsonValue animations = JsonValue::MakeArray();
	for (const std::string& a : manifest.animations) animations.Push(JsonValue(a));
	root["animations"] = std::move(animations);

	std::error_code ec;
	std::filesystem::create_directories(kManifestDir, ec);
	return JsonWriter::WriteFile(path, root);
}

} // namespace ArcanaEngine
