#include "Scene.h"
#include "GPUParticleManager.h"
#include "Effect/EffectManager.h"
#include "ModelManager.h"
#include "Object3DInstance.h"
#include "SpriteInstance.h"
#include "AnimatedObject3DInstance.h"
#include "AnimatedModelInstance.h"
#include "DirectXCore.h"
#include "Primitive/PrimitiveInstance.h"
#include "CameraPreviewSprite.h"
#include "CameraCapture.h"
#include "QRCodeReader.h"
#include "Camera.h"
#include "DebugCamera.h"
#include "LineRenderer.h"
#include "MathUtility.h"
#include "Transform.h"
#include "Vector4.h"
#include "TextureManager.h"
#include "ArcProfileMacros.h"
#include <algorithm>
#include <cmath>

#ifdef USE_IMGUI
#include "ImGuiManager.h"
#include "ViewportWindow.h"
#include "imgui.h"
#endif

namespace ArcanaEngine {

namespace {
	// シーンカメラのギズモで、近平面から遠端を表示する長さの上限（実際の遠端は長すぎるため）
	constexpr float kGizmoFarDisplayLength = 4.0f;
	// 視錐台の 1 つの面の角の数
	constexpr int kFrustumCornerCount = 4;
	// 上方向マーカーの先端の高さ（近平面の高さの半分に対する倍率）
	constexpr float kUpMarkerHeightScale = 1.5f;
}

Scene::Scene() = default;

Scene::~Scene() {
	// QRをONのまま破棄されたら検出状態を残さない
	if (useQRCodeReader_) {
		QRCodeReader::GetInstance()->Reset();
	}
}

//====================
// デバッグカメラ
//====================

DebugCamera* Scene::GetDebugCamera() {
	if (!debugCamera_) {
		debugCamera_ = std::make_unique<DebugCamera>();
		debugCamera_->Initialize();
	}
	return debugCamera_.get();
}

void Scene::AddHighlight(IImGuiEditable* e) {
	if (!e) {
		return;
	}
	if (std::find(highlightedEntities_.begin(), highlightedEntities_.end(), e)
		!= highlightedEntities_.end()) {
		return;
	}
	highlightedEntities_.push_back(e);
}

void Scene::RemoveHighlight(IImGuiEditable* e) {
	auto it = std::find(highlightedEntities_.begin(), highlightedEntities_.end(), e);
	if (it != highlightedEntities_.end()) {
		highlightedEntities_.erase(it);
	}
}

void Scene::ClearHighlights() {
	highlightedEntities_.clear();
}

void Scene::RunIdPass(ID3D12GraphicsCommandList* commandList) {
	(void)commandList;
	if (highlightedEntities_.empty() && !HasExtraIdPassObjects()) {
		return;
	}

	for (IImGuiEditable* e : highlightedEntities_) {
		if (!e) {
			continue;
		}
		// Object3D
		for (const auto& obj : object3DInstances_) {
			if (static_cast<IImGuiEditable*>(obj.get()) == e) {
				obj->DrawIdPass(dxCore_);
				goto next;
			}
		}
		// Animated
		for (const auto& a : dynamicAnimated_) {
			if (static_cast<IImGuiEditable*>(a.get()) == e) {
				a->DrawIdPass(dxCore_);
				goto next;
			}
		}
		// Primitive
		for (const auto& p : dynamicPrimitives_) {
			if (static_cast<IImGuiEditable*>(p.get()) == e) {
				p->DrawIdPass();
				goto next;
			}
		}
	next: ;
	}

	if (HasExtraIdPassObjects()) {
		DrawExtraIdPassObjects();
	}
}

void Scene::UpdateGlobalEffects(Camera* camera, float deltaTime) {
	EffectManager::GetInstance()->SetCamera(camera);
	EffectManager::GetInstance()->Update(deltaTime);
	if (auto* gpu = EffectManager::GetInstance()->GetGPUParticleManager()) {
		ARC_PROFILE_SCOPE("GPUParticleManager::Update");
		gpu->Update(camera, deltaTime);
	}
}

void Scene::DrawGlobalEffects() {
	if (auto* gpu = EffectManager::GetInstance()->GetGPUParticleManager()) {
		gpu->Draw();
	}
	EffectManager::GetInstance()->Draw();
}

void Scene::SetUseDebugCamera(bool enabled) {
	if (enabled == useDebugCamera_) {
		return;
	}
	Camera* sc = GetCamera();
	if (!sc) {
		useDebugCamera_ = enabled;
		return;
	}

	if (enabled) {
		// 現在のシーンカメラ状態をスナップ
		sceneCameraSnapshot_.translate   = sc->GetTranslate();
		sceneCameraSnapshot_.rotate      = sc->GetRotate();
		sceneCameraSnapshot_.fovY        = sc->GetFovY();
		sceneCameraSnapshot_.aspectRatio = sc->GetAspectRatio();
		sceneCameraSnapshot_.nearClip    = sc->GetNearClip();
		sceneCameraSnapshot_.farClip     = sc->GetFarClip();

		// デバッグカメラの初期配置：通常カメラのポーズ（位置・向き）をそのまま引き継ぐ
		GetDebugCamera(); // 生成
		debugCamera_->SetFovY(sceneCameraSnapshot_.fovY);
		debugCamera_->SetAspectRatio(sceneCameraSnapshot_.aspectRatio);
		debugCamera_->SetNearFar(sceneCameraSnapshot_.nearClip, sceneCameraSnapshot_.farClip);

		// 通常カメラと同じ回転規約(MakeAffineMatrix)で純粋回転行列を作りポーズ継承
		Transform poseTf{ { 1.0f, 1.0f, 1.0f }, sceneCameraSnapshot_.rotate, { 0.0f, 0.0f, 0.0f } };
		Matrix4x4 rot = MakeAffineMatrix(poseTf);   // 並進0なので回転のみ
		// 周回の中心を視線の先のこの距離に置く
		constexpr float kOrbitDistance = 10.0f;
		debugCamera_->SetPose(sceneCameraSnapshot_.translate, rot, kOrbitDistance);
	} else {
		// シーンカメラのtransformを復元してUpdateさせる
		sc->SetTranslate(sceneCameraSnapshot_.translate);
		sc->SetRotate(sceneCameraSnapshot_.rotate);
		sc->Update();
	}
	useDebugCamera_ = enabled;
}

void Scene::UpdateDebugCameraIfActive() {
	if (!useDebugCamera_) {
		return;
	}
	Camera* sc = GetCamera();
	if (!sc || !debugCamera_) {
		return;
	}

#ifdef USE_IMGUI
	// Scene ビューポートにマウスがホバーしているときだけ入力を受け取る
	auto* vp = ImGuiManager::GetInstance()->GetViewportWindow();
	bool acceptInput = vp && vp->IsHovered();
	if (acceptInput) {
		ImGuiIO& io = ImGui::GetIO();
		// マウスの移動量 1 ピクセルあたりの回り方・ずらし方、ホイール 1 目盛りあたりの寄り方
		constexpr float kOrbitSpeed = 0.005f;
		constexpr float kPanSpeed   = 0.01f;
		constexpr float kZoomSpeed  = 1.0f;
		// ギズモのハンドルをドラッグ中はカメラ回転を抑止する
		const bool gizmoDragging = ImGuiManager::GetInstance()->GetGizmo().IsDragging();
		if (!gizmoDragging && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)) {
			ImVec2 d = io.MouseDelta;
			debugCamera_->Orbit(d.x * kOrbitSpeed, d.y * kOrbitSpeed);
		}
		if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0f)) {
			ImVec2 d = io.MouseDelta;
			debugCamera_->Pan(-d.x * kPanSpeed, d.y * kPanSpeed);
		}
		if (io.MouseWheel != 0.0f) {
			debugCamera_->Zoom(-io.MouseWheel * kZoomSpeed);
		}
	}
#endif

	debugCamera_->Update();
	// シーンカメラに行列を注入（subsystemsはこのカメラを参照しているため、すべてデバッグ視点になる）
	sc->SetExternalMatrices(
		debugCamera_->GetViewMatrix(),
		debugCamera_->GetProjectionMatrix(),
		debugCamera_->GetTranslate());
}

void Scene::DrawSceneCameraGizmo() {
	if (!useDebugCamera_) {
		return;
	}

	LineRenderer* lr = LineRenderer::GetInstance();
	if (!lr) {
		return;
	}

	// スナップしたシーンカメラの world matrix を構築
	Transform t{};
	t.scale     = { 1.0f, 1.0f, 1.0f };
	t.rotate    = sceneCameraSnapshot_.rotate;
	t.translate = sceneCameraSnapshot_.translate;
	Matrix4x4 worldMat = MakeAffineMatrix(t);

	// 視錐台のローカル座標を構築（カメラ前方を +Z とする LH 系前提）
	const float nz = sceneCameraSnapshot_.nearClip;
	const float fz = sceneCameraSnapshot_.farClip;
	const float fovY = sceneCameraSnapshot_.fovY;
	const float aspect = sceneCameraSnapshot_.aspectRatio;
	// 遠端は実値だと長すぎるので、表示用に縮める
	const float displayFar = std::min(fz, nz + kGizmoFarDisplayLength);
	const float nh = nz * std::tan(fovY * 0.5f);
	const float nw = nh * aspect;
	const float fh = displayFar * std::tan(fovY * 0.5f);
	const float fw = fh * aspect;

	Vector3 nearLocal[kFrustumCornerCount] = {
		{ -nw, -nh, nz },
		{  nw, -nh, nz },
		{  nw,  nh, nz },
		{ -nw,  nh, nz },
	};
	Vector3 farLocal[kFrustumCornerCount] = {
		{ -fw, -fh, displayFar },
		{  fw, -fh, displayFar },
		{  fw,  fh, displayFar },
		{ -fw,  fh, displayFar },
	};

	auto toWorld = [&](const Vector3& p) {
		return TransformCoordinate(p, worldMat);
		};

	Vector3 nearWorld[kFrustumCornerCount], farWorld[kFrustumCornerCount];
	for (int i = 0; i < kFrustumCornerCount; ++i) {
		nearWorld[i] = toWorld(nearLocal[i]);
		farWorld[i]  = toWorld(farLocal[i]);
	}
	Vector3 apex = sceneCameraSnapshot_.translate;

	// 視錐台の線の色（橙）と、上向きを示す三角の色（緑）
	constexpr Vector4 kFrustumColor = { 1.0f, 0.7f, 0.2f, 1.0f };
	constexpr Vector4 kUpColor      = { 0.3f, 1.0f, 0.3f, 1.0f };

	// 近平面の四角形
	for (int i = 0; i < kFrustumCornerCount; ++i) {
		lr->AddLine(nearWorld[i], nearWorld[(i + 1) % kFrustumCornerCount], kFrustumColor);
	}
	// 遠平面の四角形
	for (int i = 0; i < kFrustumCornerCount; ++i) {
		lr->AddLine(farWorld[i], farWorld[(i + 1) % kFrustumCornerCount], kFrustumColor);
	}
	// 近⇔遠を接続
	for (int i = 0; i < kFrustumCornerCount; ++i) {
		lr->AddLine(nearWorld[i], farWorld[i], kFrustumColor);
	}
	// カメラ位置から近平面の四隅へ
	for (int i = 0; i < kFrustumCornerCount; ++i) {
		lr->AddLine(apex, nearWorld[i], kFrustumColor);
	}
	// 上方向マーカー（近平面上辺の中央から少し上に三角形を作る）
	Vector3 topMid = {
		(nearWorld[2].x + nearWorld[3].x) * 0.5f,
		(nearWorld[2].y + nearWorld[3].y) * 0.5f,
		(nearWorld[2].z + nearWorld[3].z) * 0.5f,
	};
	Vector3 upTip = toWorld({ 0.0f, nh * kUpMarkerHeightScale, nz });
	lr->AddLine(nearWorld[3], upTip, kUpColor);
	lr->AddLine(nearWorld[2], upTip, kUpColor);
	lr->AddLine(topMid, upTip, kUpColor);
}

void Scene::ProcessAsyncLoads()
{
	// 前フレームで Remove したオブジェクトを破棄
	// （ここに来た時点で前フレームの GPU 処理は完了している）
	deferredDeletes_.clear();

	if (!dxCore_) {
		return;
	}
	ModelManager::GetInstance()->FlushGPUUpload(dxCore_, 1);
}

float Scene::GetScaledDeltaTime() const
{
	if (!dxCore_) {
		return 0.0f;
	}
	return dxCore_->GetScaledDeltaTime() * timeScales_[static_cast<int>(TimeGroup::kWorld)] * GetHitStopFactor(TimeGroup::kWorld);
}

float Scene::GetScaledDeltaTime(TimeGroup g) const
{
	if (!dxCore_) {
		return 0.0f;
	}
	int i = static_cast<int>(g);
	if (i < 0 || i >= static_cast<int>(TimeGroup::kCount)) {
		return dxCore_->GetScaledDeltaTime();
	}
	return dxCore_->GetScaledDeltaTime() * timeScales_[i] * GetHitStopFactor(g);
}

void Scene::RequestHitStop(TimeGroup g, float duration, float scale)
{
	const int i = static_cast<int>(g);
	if (i < 0 || i >= static_cast<int>(TimeGroup::kCount) || duration <= 0.0f) {
		return;
	}
	const float clamped = (scale < 0.0f) ? 0.0f : scale;
	// 止めている途中に次が当たったら、長い方の残りと強く落とす方の倍率を取る（短い方で早く解けないように）
	if (hitStopTimers_[i] > 0.0f) {
		hitStopTimers_[i] = (std::max)(hitStopTimers_[i], duration);
		hitStopScales_[i] = (std::min)(hitStopScales_[i], clamped);
	} else {
		hitStopTimers_[i] = duration;
		hitStopScales_[i] = clamped;
	}
}

void Scene::UpdateHitStop()
{
	// 止めている長さは実時間で数える（止めた時間そのもので数えると解けない）
	const float realDt = dxCore_ ? dxCore_->GetScaledDeltaTime() : 0.0f;
	for (int i = 0; i < static_cast<int>(TimeGroup::kCount); ++i) {
		if (hitStopTimers_[i] <= 0.0f) {
			continue;
		}
		hitStopTimers_[i] -= realDt;
		if (hitStopTimers_[i] <= 0.0f) {
			hitStopTimers_[i] = 0.0f;
			hitStopScales_[i] = 1.0f;
		}
	}
}

void Scene::ClearHitStop()
{
	for (int i = 0; i < static_cast<int>(TimeGroup::kCount); ++i) {
		hitStopTimers_[i] = 0.0f;
		hitStopScales_[i] = 1.0f;
	}
}

float Scene::GetHitStopFactor(TimeGroup g) const
{
	const int i = static_cast<int>(g);
	if (i < 0 || i >= static_cast<int>(TimeGroup::kCount) || hitStopTimers_[i] <= 0.0f) {
		return 1.0f;
	}
	return hitStopScales_[i];
}

// ====================================================================
// 動的エンティティ操作のデフォルト実装
// ヘッダ内インラインだと TU 間で COMDAT 衝突を起こすケースがあるので cpp に置く
// ====================================================================

Object3DInstance* Scene::AddDynamicObject(const std::string& dirPath, const std::string& filename,
	const Vector3& worldPos) {
	auto obj = std::make_unique<Object3DInstance>();
	obj->Initialize(object3DManager_, dxCore_, dirPath, filename);
	obj->SetCamera(GetCamera());
	obj->SetTranslate(worldPos);
	return AdoptDynamicObject(std::move(obj));
}

Object3DInstance* Scene::AdoptDynamicObject(std::unique_ptr<Object3DInstance> object) {
	if (!object) {
		return nullptr;
	}
	Object3DInstance* raw = object.get();
	object3DInstances_.push_back(std::move(object));
	return raw;
}

void Scene::RemoveDynamicObject(const std::string& name) {
	auto it = std::find_if(object3DInstances_.begin(), object3DInstances_.end(),
		[&name](const std::unique_ptr<Object3DInstance>& o) { return o->GetName() == name; });
	if (it != object3DInstances_.end()) {
		deferredDeletes_.emplace_back(std::shared_ptr<Object3DInstance>(std::move(*it)));
		object3DInstances_.erase(it);
	}
}

SpriteInstance* Scene::AddDynamicSprite(const std::string& texturePath, float clientX, float clientY) {
	auto sprite = std::make_unique<SpriteInstance>();
	sprite->Initialize(spriteManager_, texturePath);
	sprite->SetPosition({ clientX, clientY });
	return AdoptDynamicSprite(std::move(sprite));
}

SpriteInstance* Scene::AdoptDynamicSprite(std::unique_ptr<SpriteInstance> sprite) {
	if (!sprite) {
		return nullptr;
	}
	SpriteInstance* raw = sprite.get();
	dynamicSprites_.push_back(std::move(sprite));
	return raw;
}

void Scene::RemoveDynamicSprite(const std::string& name) {
	auto it = std::find_if(dynamicSprites_.begin(), dynamicSprites_.end(),
		[&name](const std::unique_ptr<SpriteInstance>& s) { return s->GetName() == name; });
	if (it != dynamicSprites_.end()) {
		deferredDeletes_.emplace_back(std::shared_ptr<SpriteInstance>(std::move(*it)));
		dynamicSprites_.erase(it);
	}
}

AnimatedObject3DInstance* Scene::AddDynamicAnimated(const std::string& dirPath, const std::string& filename,
	const Vector3& worldPos) {
	auto model = std::make_unique<AnimatedModelInstance>();
	model->Initialize(ModelManager::GetInstance()->GetModelCore(), dirPath, filename);

	auto obj = std::make_unique<AnimatedObject3DInstance>();
	obj->Initialize(object3DManager_, skinningComputeManager_, dxCore_, srvManager_,
		model.get(), filename);
	obj->SetSourcePath(dirPath, filename);
	obj->SetTranslate(worldPos);

	AnimatedObject3DInstance* raw = obj.get();
	dynamicAnimatedModels_.push_back(std::move(model));
	dynamicAnimated_.push_back(std::move(obj));
	return raw;
}

void Scene::RemoveDynamicAnimated(const std::string& name) {
	auto it = std::find_if(dynamicAnimated_.begin(), dynamicAnimated_.end(),
		[&name](const std::unique_ptr<AnimatedObject3DInstance>& a) { return a->GetName() == name; });
	if (it != dynamicAnimated_.end()) {
		deferredDeletes_.emplace_back(std::shared_ptr<AnimatedObject3DInstance>(std::move(*it)));
		dynamicAnimated_.erase(it);
	}
}

PrimitiveInstance* Scene::AddDynamicPrimitive(PrimitiveInstance::PrimitiveType primitiveType, const Vector3& worldPos) {
	// 同名衝突を避けて連番を付ける（例: "Box (1)"）
	const std::string name = MakeUniqueDynamicName(PrimitiveInstance::PrimitiveTypeToString(primitiveType), dynamicPrimitives_);

	auto prim = std::make_unique<PrimitiveInstance>();
	prim->Initialize(primitiveType, name);
	prim->SetCamera(GetCamera());
	prim->SetTranslate(worldPos);
	PrimitiveInstance* raw = prim.get();
	dynamicPrimitives_.push_back(std::move(prim));
	return raw;
}

void Scene::DestroyDynamicEntity(IImGuiEditable* e) {
	ReleaseDynamicEntity(e);
}

bool Scene::ReleaseDynamicEntity(IImGuiEditable* e) {
	if (!e) {
		return false;
	}

	// Primitive
	{
		auto it = std::find_if(dynamicPrimitives_.begin(), dynamicPrimitives_.end(),
			[e](const std::unique_ptr<PrimitiveInstance>& p) { return p.get() == e; });
		if (it != dynamicPrimitives_.end()) {
			deferredDeletes_.emplace_back(std::shared_ptr<PrimitiveInstance>(std::move(*it)));
			dynamicPrimitives_.erase(it);
			return true;
		}
	}
	// Object3D
	{
		auto it = std::find_if(object3DInstances_.begin(), object3DInstances_.end(),
			[e](const std::unique_ptr<Object3DInstance>& p) { return p.get() == e; });
		if (it != object3DInstances_.end()) {
			deferredDeletes_.emplace_back(std::shared_ptr<Object3DInstance>(std::move(*it)));
			object3DInstances_.erase(it);
			return true;
		}
	}
	// Animated
	{
		auto it = std::find_if(dynamicAnimated_.begin(), dynamicAnimated_.end(),
			[e](const std::unique_ptr<AnimatedObject3DInstance>& p) { return p.get() == e; });
		if (it != dynamicAnimated_.end()) {
			deferredDeletes_.emplace_back(std::shared_ptr<AnimatedObject3DInstance>(std::move(*it)));
			dynamicAnimated_.erase(it);
			return true;
		}
	}
	return false;
}

void Scene::DestroyDynamicEntitiesIf(const std::function<bool(IImGuiEditable* e)>& shouldDestroy) {
	// 当てはまる物を遅延破棄キューへ移し、空になった枠を詰める
	auto sweep = [this, &shouldDestroy](auto& items) {
		for (auto& item : items) {
			if (item && shouldDestroy(item.get())) {
				DeferDelete(std::move(item));
			}
		}
		items.erase(std::remove(items.begin(), items.end(), nullptr), items.end());
	};
	sweep(dynamicPrimitives_);
	sweep(object3DInstances_);
	sweep(dynamicAnimated_);
}

void Scene::ClearAllDynamicEntities() {
	// 破棄は次フレームに回す（コマンドリスト記録中のリソースを先に消さないため）
	auto clearAll = [this](auto& items) {
		for (auto& item : items) DeferDelete(std::move(item));
		items.clear();
	};
	clearAll(object3DInstances_);
	clearAll(dynamicAnimated_);
	clearAll(dynamicAnimatedModels_);
	clearAll(dynamicSprites_);
	clearAll(dynamicPrimitives_);
}

bool Scene::IsDynamicEntityAlive(IImGuiEditable* e) const {
	if (!e) {
		return false;
	}
	for (const auto& p : dynamicPrimitives_) if (p.get() == e) return true;
	for (const auto& o : object3DInstances_) if (o.get() == e) return true;
	for (const auto& a : dynamicAnimated_)   if (a.get() == e) return true;
	return false;
}

bool Scene::SaveSceneToJson(const std::string& filePath) {
	(void)filePath;
	return false;
}

bool Scene::LoadSceneFromJson(const std::string& filePath) {
	(void)filePath;
	return false;
}

void Scene::RemoveDynamicPrimitive(const std::string& name) {
	auto it = std::find_if(dynamicPrimitives_.begin(), dynamicPrimitives_.end(),
		[&name](const std::unique_ptr<PrimitiveInstance>& p) { return p->GetName() == name; });
	if (it != dynamicPrimitives_.end()) {
		// GPU 使用中対策で 1 フレーム遅延破棄
		deferredDeletes_.emplace_back(std::shared_ptr<PrimitiveInstance>(std::move(*it)));
		dynamicPrimitives_.erase(it);
	}
}

#ifdef USE_IMGUI
bool Scene::IsDynamicObject(IImGuiEditable* editable) const {
	for (const auto& p : dynamicPrimitives_) {
		if (static_cast<IImGuiEditable*>(p.get()) == editable) {
			return true;
		}
	}
	for (const auto& o : object3DInstances_) {
		if (static_cast<IImGuiEditable*>(o.get()) == editable) {
			return true;
		}
	}
	for (const auto& s : dynamicSprites_) {
		if (static_cast<IImGuiEditable*>(s.get()) == editable) {
			return true;
		}
	}
	for (const auto& a : dynamicAnimated_) {
		if (static_cast<IImGuiEditable*>(a.get()) == editable) {
			return true;
		}
	}
	return false;
}
#endif

void Scene::ReportProfileGauges() {
	// シーン内オブジェクト数（描画対象）
	ARC_PROFILE_GAUGE("Obj3D_Count", static_cast<double>(object3DInstances_.size()));
	ARC_PROFILE_GAUGE("Anim_Count", static_cast<double>(dynamicAnimated_.size()));
	ARC_PROFILE_GAUGE("Sprite_Count", static_cast<double>(dynamicSprites_.size()));
	ARC_PROFILE_GAUGE("Prim_Count", static_cast<double>(dynamicPrimitives_.size()));
	// 読み込み済みリソース数（全シーン共有のマネージャー）
	ARC_PROFILE_GAUGE("Tex_Count", static_cast<double>(TextureManager::GetInstance()->GetLoadedTextureCount()));
	ARC_PROFILE_GAUGE("Model_Count", static_cast<double>(ModelManager::GetInstance()->GetModelCount()));
}

void Scene::UpdateDynamicObjects() {
	ARC_PROFILE_SCOPE("Scene::UpdateDynamicObjects");
	for (auto& o : object3DInstances_) {
		o->SetCamera(GetCamera());
		o->Update();
	}
}

void Scene::DrawDynamicObjects() {
	ARC_PROFILE_SCOPE("Scene::DrawDynamicObjects");
	ARC_PROFILE_GPU_SCOPE(dxCore_->GetCommandList(), "Scene::DrawDynamicObjects");
	for (auto& o : object3DInstances_) {
		o->Draw(dxCore_);
	}
}

void Scene::DrawShadowCasters() {
	// 静的 Object3D
	for (auto& o : object3DInstances_) {
		o->DrawShadowPass(dxCore_);
	}
	// スキニングモデル（スキニングは事前にDispatch済みの前提）
	for (auto& a : dynamicAnimated_) {
		a->DrawShadowPass(dxCore_);
	}
}

void Scene::UpdateDynamicAnimated(float deltaTime) {
	ARC_PROFILE_SCOPE("Scene::UpdateDynamicAnimated");
	for (auto& a : dynamicAnimated_) {
		// World 以外の時間を指定した物（自機＝Player など）はその時間で進める（ワールドが止まっても動く）
		const TimeGroup g = a->GetTimeGroup();
		a->Update(g == TimeGroup::kWorld ? deltaTime : GetScaledDeltaTime(g));
	}
}

void Scene::DispatchDynamicAnimatedSkinning() {
	ARC_PROFILE_SCOPE("Scene::DispatchSkinning");
	for (auto& a : dynamicAnimated_) {
		a->DispatchSkinning(dxCore_);
	}
}

void Scene::DrawDynamicAnimated() {
	ARC_PROFILE_SCOPE("Scene::DrawDynamicAnimated");
	ARC_PROFILE_GPU_SCOPE(dxCore_->GetCommandList(), "Scene::DrawDynamicAnimated");
	for (auto& a : dynamicAnimated_) {
		a->Draw(dxCore_);
	}
}

void Scene::DrawDynamicAnimatedSkeletonDebug() {
#ifdef USE_IMGUI
	for (auto& a : dynamicAnimated_) {
		a->DrawSkeletonDebug();
	}
#endif
}

void Scene::UpdateDynamicSprites() {
	ARC_PROFILE_SCOPE("Scene::UpdateDynamicSprites");
	for (auto& s : dynamicSprites_) {
		s->Update();
	}
}

void Scene::DrawDynamicSprites() {
	ARC_PROFILE_SCOPE("Scene::DrawDynamicSprites");
	ARC_PROFILE_GPU_SCOPE(dxCore_->GetCommandList(), "Scene::DrawDynamicSprites");
	for (auto& s : dynamicSprites_) {
		s->Draw();
	}
}

void Scene::UpdateDynamicPrimitives() {
	ARC_PROFILE_SCOPE("Scene::UpdateDynamicPrimitives");
	for (auto& p : dynamicPrimitives_) {
		// Camera が後から差し替わった場合に追従させる
		p->SetCamera(GetCamera());
		p->Update();
	}
}

void Scene::DrawDynamicPrimitives() {
	ARC_PROFILE_SCOPE("Scene::DrawDynamicPrimitives");
	// 半透明の板（板の雲など）のオーバードロー量を測るため、時間に加えて PS の実行回数も取る
	ARC_PROFILE_GPU_STATS_SCOPE(dxCore_->GetCommandList(), "Scene::DrawDynamicPrimitives");
	for (auto& p : dynamicPrimitives_) {
		p->Draw();
	}
}

// ====================================================================
// シーン共通サービス
// ====================================================================

void Scene::UseCameraCapture(bool enabled) {
	useCameraCapture_ = enabled;
	if (enabled && !cameraPreview_) {
		cameraPreview_ = std::make_unique<CameraPreviewSprite>();
		cameraPreview_->Initialize(spriteManager_);
	}
}

void Scene::UseQRCodeReader(bool enabled) {
	// trueからfalseに変わったタイミングで検出状態をリセット
	if (useQRCodeReader_ && !enabled) {
		QRCodeReader::GetInstance()->Reset();
	}
	useQRCodeReader_ = enabled;
}

void Scene::UpdateSceneServices() {
	if (useCameraCapture_ && cameraPreview_) {
		cameraPreview_->Update();
	}
	if (useQRCodeReader_) {
		auto* cam = CameraCapture::GetInstance();
		const auto& frame = cam->GetFrameData();
		if (!frame.empty()) {
			QRCodeReader::GetInstance()->Decode(
				frame.data(),
				cam->GetFrameWidth(),
				cam->GetFrameHeight()
			);
		}
	}
}

void Scene::DrawSceneServices() {
	if (useCameraCapture_ && cameraPreview_) {
		cameraPreview_->Draw();
	}
}

} // namespace ArcanaEngine
