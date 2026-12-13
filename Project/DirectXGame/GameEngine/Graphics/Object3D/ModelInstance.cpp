#include "ModelInstance.h"
#include <filesystem> // std::filesystem::path を使うために必要
#include <cstring>
#include <algorithm>
#include <cmath>
#include "AssetLocator.h"
#include "DStorageManager.h"
#include "ArcProfileMacros.h"
#include "Log.h"
#include "Object3DManager.h"
#include "MeshAssetReader.h"
#include "AssimpModelReader.h"

namespace ArcanaEngine {

namespace {
	// マテリアルの既定値（光沢度・粗さ・視差のレイヤー数の下限と上限）
	constexpr float kDefaultShininess = 50.0f;
	constexpr float kDefaultRoughness = 0.5f;
	constexpr float kDefaultParallaxMinLayers = 8.0f;
	constexpr float kDefaultParallaxMaxLayers = 32.0f;
}

BoundingSphere ComputeBoundingSphere(const std::vector<VertexData>& vertices)
{
	BoundingSphere sphere;
	if (vertices.empty()) {
		return sphere;
	}

	Vector3 minP{ vertices[0].position.x, vertices[0].position.y, vertices[0].position.z };
	Vector3 maxP = minP;
	for (const VertexData& v : vertices) {
		minP = { (std::min)(minP.x, v.position.x), (std::min)(minP.y, v.position.y), (std::min)(minP.z, v.position.z) };
		maxP = { (std::max)(maxP.x, v.position.x), (std::max)(maxP.y, v.position.y), (std::max)(maxP.z, v.position.z) };
	}
	sphere.center = { (minP.x + maxP.x) * 0.5f, (minP.y + maxP.y) * 0.5f, (minP.z + maxP.z) * 0.5f };
	float radiusSq = 0.0f;
	for (const VertexData& v : vertices) {
		const float dx = v.position.x - sphere.center.x;
		const float dy = v.position.y - sphere.center.y;
		const float dz = v.position.z - sphere.center.z;
		radiusSq = (std::max)(radiusSq, dx * dx + dy * dy + dz * dz);
	}
	sphere.radius = std::sqrt(radiusSq);
	return sphere;
}

void ModelInstance::Initialize(ModelCore* modelCore, const std::string& directorPath, const std::string& filename)
{
	// CPU フェーズ → GPU フェーズの順で同期実行
	LoadCPU(directorPath, filename);
	InitializeGPU(modelCore, modelCore->GetDXCore());
}

void ModelInstance::LoadCPU(const std::string& directoryPath, const std::string& filename)
{
	// 多重ロード防止
	if (loadState_ != LoadState::kUnloaded) {
		return;
	}

	// 拡張子で経路分岐: .mesh は Cooker が出した直読みバイナリ、それ以外は assimp
	// ※ バックグラウンドスレッドからも呼ばれるため、ここでは assert を使わない
	std::filesystem::path fname(filename);
	if (fname.extension() == ".mesh") {
		LoadMeshBinary(directoryPath, filename);
	} else {
		LoadModel(directoryPath, filename);
	}

	// 包む球が .mesh v4 のヘッダに無く、頂点が CPU にあるなら計算する（pack の v3 は不明のまま＝常に見える扱い）
	if (!bounds_.IsValid() && !modelData_.vertices.empty()) {
		bounds_ = ComputeBoundingSphere(modelData_.vertices);
	}

	// テクスチャファイルパスは文字列コピーのみ（GPUロードはGPUフェーズで検証する）
	textureFilePath_ = modelData_.materialData.textureFilePath;
	normalMapFilePath_ = modelData_.materialData.normalMapFilePath;

	// CPU 経路のときは modelData_ から count を反映（DStorage 経路は LoadMeshBinary で設定済み）
	if (!useDirectStorage_) {
		vertexCount_ = static_cast<uint32_t>(modelData_.vertices.size());
		indexCount_  = static_cast<uint32_t>(modelData_.indices.size());
	}

	// assimp 経路など submesh テーブルが無い場合は、全 index を 1 submesh として扱う
	if (submeshes_.empty()) {
		RenderSubmesh sm;
		sm.indexStart = 0;
		sm.indexCount = indexCount_;
		sm.matFilePath = matFilePath_;  // assimp 経路は空
		sm.textureFilePath = modelData_.materialData.textureFilePath;
		sm.normalMapFilePath = modelData_.materialData.normalMapFilePath;
		submeshes_.push_back(std::move(sm));
	}

	loadState_ = LoadState::kCPUReady;
}

void ModelInstance::InitializeGPU(ModelCore* modelCore, DirectXCore* dxCore)
{
	// 既に GPU まで完了済みなら何もしない
	if (loadState_ == LoadState::kGPUReady) {
		return;
	}

	// CPU パースが終わっていることを保証
	assert(loadState_ != LoadState::kUnloaded && "InitializeGPU called before LoadCPU");

	if (loadState_ == LoadState::kCPUReady) {
		BeginGPUAsync(modelCore, dxCore);
	}
	if (loadState_ == LoadState::kGPUPending) {
		// 積んだ（または ScenePreloader などが待たずに送った）読み込みを待ってから仕上げる。
		// シーンの読み込みのバッチ中は待ちが EndBatchAndWait に回るが、バリアを積んだコマンドリストは
		// その後で実行されるので順番は保たれる（分ける前の同期ロードと同じ）
		if (useDirectStorage_) {
			DStorageManager::GetInstance()->SubmitAndWait();
		}
		FinishGPU(dxCore);
	}
}

bool ModelInstance::BeginGPUAsync(ModelCore* modelCore, DirectXCore* dxCore)
{
	if (loadState_ != LoadState::kCPUReady) {
		return false;
	}

	modelCore_ = modelCore;

	// .mesh が見つからない/壊れている等で CPU ロードが空だった場合は、GPU リソースを
	// 一切作らずに GPUReady へ進める（0 バイトバッファ生成の assert でクラッシュしていた不具合の対策）。
	// 以降 Draw / DrawIdPass / DrawShadowPass は indexResource_==nullptr で早期 return するので、
	// 「読み込みに失敗したモデル＝画面に何も出ない」という安全側の挙動になる。
	if (vertexCount_ == 0 || indexCount_ == 0) {
		Log("[ModelInstance] 空のモデル（ファイル無し/破損の可能性）。描画をスキップします。\n");
		loadState_ = LoadState::kGPUReady;
		return false;
	}

	// 頂点 / インデックスの GPU リソースの作成（DirectStorage 経路は積むだけ）
	CreateVertexData(dxCore);
	CreateIndexData(dxCore);
	loadState_ = LoadState::kGPUPending;
	return useDirectStorage_;
}

void ModelInstance::FinishGPU(DirectXCore* dxCore)
{
	if (loadState_ != LoadState::kGPUPending) {
		return;
	}

	FinishBufferData(dxCore);
	CreateMaterialData(dxCore);

	// submesh ごとに .mat 値を GPU material へ反映し、テクスチャ／法線マップをロードする
	for (auto& sm : submeshes_) {
		// .mat の値（color / metallic / roughness / shadingModel / useNormalMap 等）を反映。
		// （.mesh 経路のみ。assimp 経路は .mat が無いので CreateMaterialData の既定値のまま）
		if (!sm.matFilePath.empty() && sm.material) {
			MaterialData tmp;
			LoadMatFile(sm.matFilePath, tmp, sm.material);
			sm.terrainColorArrayPath = tmp.terrainColorArrayPath;
			sm.terrainNormalArrayPath = tmp.terrainNormalArrayPath;
		}

		// テクスチャ無しマテリアル（色のみ PBR 等）や、参照先 DDS が見つからない場合は
		// 白テクスチャで代用し material.color で色付けする（未登録 SRV バインドのクラッシュ回避）
		auto* tm = TextureManager::GetInstance();
		tm->LoadTextureOrWhite(sm.textureFilePath);

		// 法線マップがあればロード。ロードに失敗したら法線マップ無し扱いにする（不正 SRV 回避）
		// 法線マップは線形データ。sRGB としてデガンマされると法線がずれるので Linear で読む
		tm->LoadLinearTextureOrClear(sm.normalMapFilePath);
		if (sm.material) {
			sm.material->useNormalMap = sm.normalMapFilePath.empty() ? 0 : 1;
		}

		// 視差のハイトマップ（線形データ）。ロードに失敗したら視差なし扱い
		tm->LoadLinearTextureOrClear(sm.heightMapFilePath);
		if (sm.material) {
			sm.material->useParallax = sm.heightMapFilePath.empty() ? 0 : 1;
		}

		// 地形の層（配列テクスチャ。色は sRGB、法線は線形）。どちらかが読めなければ地形として描かない
		if (!sm.terrainColorArrayPath.empty() && !sm.terrainNormalArrayPath.empty()) {
			tm->LoadTexture(sm.terrainColorArrayPath);
			tm->LoadTextureLinear(sm.terrainNormalArrayPath);
			if (!tm->HasTexture(sm.terrainColorArrayPath) || !tm->HasTexture(sm.terrainNormalArrayPath)) {
				sm.terrainColorArrayPath.clear();
				sm.terrainNormalArrayPath.clear();
				if (sm.material && sm.material->shadingModel == ShadingModel::kTerrain) {
					sm.material->shadingModel = ShadingModel::kPBR;
				}
			}
		}
	}

	// 後方互換: submesh[0] を既存メンバへ（フォールバック適用後の非空パス）
	if (!submeshes_.empty()) {
		textureFilePath_ = submeshes_[0].textureFilePath;
		normalMapFilePath_ = submeshes_[0].normalMapFilePath;
	}

	loadState_ = LoadState::kGPUReady;
}

void ModelInstance::Draw(DirectXCore* dxCore, const std::vector<D3D12_GPU_VIRTUAL_ADDRESS>* materialOverrides)
{
	// 読み込みに失敗した/空のモデルは何も描かない（以前は assert でクラッシュしていた）。
	if (loadState_ != LoadState::kGPUReady || !indexResource_ || indexBufferView_.BufferLocation == 0 || indexCount_ == 0) {
		return;
	}

	auto* cmd = dxCore->GetCommandList();

	// VBV / IBV はモデル全体で共通（頂点・インデックスは 1 本のバッファ）
	cmd->IASetVertexBuffers(0, 1, &vertexBufferView_);
	cmd->IASetIndexBuffer(&indexBufferView_);

	// submesh ごとに Material / テクスチャ / 法線を貼り替えて分割ドロー
	const bool useOverrides = materialOverrides && materialOverrides->size() == submeshes_.size();
	for (size_t i = 0; i < submeshes_.size(); ++i) {
		const RenderSubmesh& sm = submeshes_[i];
		if (sm.indexCount == 0) {
			continue;
		}

		// マテリアルCBuffer(root0)。1 体だけ変えたマテリアルがあればそちら
		cmd->SetGraphicsRootConstantBufferView(Object3DManager::kRootMaterial,
			useOverrides ? (*materialOverrides)[i] : sm.materialResource->GetGPUVirtualAddress());

		// ベースカラーSRV(root2)。空なら submesh[0] のテクスチャで埋める
		const std::string& texPath = !sm.textureFilePath.empty() ? sm.textureFilePath : textureFilePath_;
		cmd->SetGraphicsRootDescriptorTable(
			Object3DManager::kRootTexture, TextureManager::GetInstance()->GetSrvHandleGPU(texPath)
		);

		// 法線マップ(root10)。無い場合はベースで埋める（未バインド回避。PS は useNormalMap で判定）
		const std::string& normalSrvPath = !sm.normalMapFilePath.empty() ? sm.normalMapFilePath : texPath;
		cmd->SetGraphicsRootDescriptorTable(
			Object3DManager::kRootNormalMap, TextureManager::GetInstance()->GetSrvHandleGPU(normalSrvPath)
		);

		// 視差のハイトマップ(t4)。無い場合はベースで埋める（PS は useParallax で判定）
		const std::string& heightSrvPath = !sm.heightMapFilePath.empty() ? sm.heightMapFilePath : texPath;
		cmd->SetGraphicsRootDescriptorTable(
			Object3DManager::kRootHeightMap, TextureManager::GetInstance()->GetSrvHandleGPU(heightSrvPath)
		);

		// 地形の層の配列(t6 / t7)。地形でない submesh は DrawSetting の仮のテクスチャのまま（地形の PS しか読まない）
		if (!sm.terrainColorArrayPath.empty()) {
			cmd->SetGraphicsRootDescriptorTable(Object3DManager::kRootTerrainLayerColor,
				TextureManager::GetInstance()->GetSrvHandleGPU(sm.terrainColorArrayPath));
			cmd->SetGraphicsRootDescriptorTable(Object3DManager::kRootTerrainLayerNormal,
				TextureManager::GetInstance()->GetSrvHandleGPU(sm.terrainNormalArrayPath));
		}

		// 分割ドロー（StartIndexLocation = indexStart）
		ARC_PROFILE_COUNT("DrawCall");
		cmd->DrawIndexedInstanced(sm.indexCount, 1, sm.indexStart, 0, 0);
	}
}

void ModelInstance::DrawIdPass(DirectXCore* dxCore)
{
	DrawAllIndices(dxCore);
}

void ModelInstance::DrawShadowPass(DirectXCore* dxCore)
{
	DrawAllIndices(dxCore);
}

void ModelInstance::DrawAllIndices(DirectXCore* dxCore)
{
	if (loadState_ != LoadState::kGPUReady || !indexResource_ || indexCount_ == 0) {
		return;
	}
	dxCore->GetCommandList()->IASetVertexBuffers(0, 1, &vertexBufferView_);
	dxCore->GetCommandList()->IASetIndexBuffer(&indexBufferView_);
	ARC_PROFILE_COUNT("DrawCall");
	dxCore->GetCommandList()->DrawIndexedInstanced(indexCount_, 1, 0, 0, 0);
}

void ModelInstance::DrawBloomPass(DirectXCore* dxCore, bool includeAll, const std::vector<D3D12_GPU_VIRTUAL_ADDRESS>* materialOverrides)
{
	if (loadState_ != LoadState::kGPUReady || !indexResource_ || indexBufferView_.BufferLocation == 0 || indexCount_ == 0) {
		return;
	}
	auto* cmd = dxCore->GetCommandList();
	cmd->IASetVertexBuffers(0, 1, &vertexBufferView_);
	cmd->IASetIndexBuffer(&indexBufferView_);
	const bool useOverrides = materialOverrides && materialOverrides->size() == submeshes_.size();
	for (size_t i = 0; i < submeshes_.size(); ++i) {
		const RenderSubmesh& sm = submeshes_[i];
		if (sm.indexCount == 0) {
			continue;
		}
		if (!includeAll && !sm.hasEmissive) {
			continue;
		}
		cmd->SetGraphicsRootConstantBufferView(Object3DManager::kBloomRootMaterial,
			useOverrides ? (*materialOverrides)[i] : sm.materialResource->GetGPUVirtualAddress());
		const std::string& texPath = !sm.textureFilePath.empty() ? sm.textureFilePath : textureFilePath_;
		cmd->SetGraphicsRootDescriptorTable(Object3DManager::kBloomRootBaseColor, TextureManager::GetInstance()->GetSrvHandleGPU(texPath));
		ARC_PROFILE_COUNT("DrawCall");
		cmd->DrawIndexedInstanced(sm.indexCount, 1, sm.indexStart, 0, 0);
	}
}

int ModelInstance::SetEmissiveByMaterialName(const std::string& materialName, const Vector3& emissive, float textureWeight)
{
	int count = 0;
	const bool on = emissive.x > 0.0f || emissive.y > 0.0f || emissive.z > 0.0f;
	for (auto& sm : submeshes_) {
		if (!sm.material || sm.matFilePath.find(materialName) == std::string::npos) {
			continue;
		}
		sm.material->emissive = Vector4(emissive.x, emissive.y, emissive.z, textureWeight);
		sm.hasEmissive = on;
		++count;
	}
	return count;
}

int ModelInstance::SetTextureByMaterialName(const std::string& materialName, const std::string& texturePath)
{
	// GPU の準備で .mat のパスに上書きされるので、準備の後だけ受け付ける
	if (loadState_ != LoadState::kGPUReady) {
		return 0;
	}
	auto* tm = TextureManager::GetInstance();
	tm->LoadTexture(texturePath);
	if (!tm->HasTexture(texturePath)) {
		return 0;
	}
	int count = 0;
	for (auto& sm : submeshes_) {
		if (sm.matFilePath.find(materialName) == std::string::npos) {
			continue;
		}
		sm.textureFilePath = texturePath;
		++count;
	}
	if (!submeshes_.empty()) {
		textureFilePath_ = submeshes_[0].textureFilePath;
	}
	return count;
}

void ModelInstance::ClearEmissive()
{
	for (auto& sm : submeshes_) {
		if (!sm.material) {
			continue;
		}
		sm.material->emissive = Vector4(0.0f, 0.0f, 0.0f, 0.0f);
		sm.hasEmissive = false;
	}
}

bool ModelInstance::HasEmissive() const
{
	for (const auto& sm : submeshes_) {
		if (sm.hasEmissive) {
			return true;
		}
	}
	return false;
}

void ModelInstance::CreateVertexData(DirectXCore* dxCore)
{
	const size_t sizeInBytes = useDirectStorage_
		? sizeof(VertexData) * vertexCount_
		: sizeof(VertexData) * modelData_.vertices.size();

	if (useDirectStorage_) {
		// DEFAULT heap に COMMON state でバッファ作成（DStorage の前提）
		pendingVertexResource_ = MeshAssetReader::CreateDirectStorageBuffer(dxCore, sizeInBytes);
		// pack 内 .mesh の区間を DStorage で直接 VRAM へ転送（積むだけ。バリアとビューは FinishBufferData）
		MeshAssetReader::EnqueueMeshSection(meshFilePath_, vertexFileOffset_, sizeInBytes, pendingVertexResource_.Get());
		return;
	} else {
		// DEFAULT heap に頂点バッファを作成（中間 UPLOAD バッファ経由でアップロード）
		vertexResource_ = dxCore->CreateDefaultBuffer(
			sizeInBytes,
			modelData_.vertices.data(),
			dxCore->GetCommandList(),
			D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
	}

	vertexBufferView_.BufferLocation = vertexResource_->GetGPUVirtualAddress();
	vertexBufferView_.SizeInBytes = UINT(sizeInBytes);
	vertexBufferView_.StrideInBytes = sizeof(VertexData);
}

void ModelInstance::CreateMaterialData(DirectXCore* dxCore)
{
	// submesh ごとに Material 定数バッファを作成し、既定値で初期化する
	for (auto& sm : submeshes_) {
		sm.materialResource = dxCore->CreateBufferResource(sizeof(Material));
		sm.materialResource->Map(0, nullptr, reinterpret_cast<void**>(&sm.material));

		Material* m = sm.material;
		// 白で書き込む
		m->color = Vector4(1.0f, 1.0f, 1.0f, 1.0f);
		// Lightingを有効にする
		m->enableLighting = true;
		// UVTransformに単位行列を書き込む
		m->uvTransform = MakeIdentity4x4();
		// 光沢度の初期値。小さいほどぼんやり広く、大きいほどくっきり狭く
		m->shininess = kDefaultShininess;
		// 環境マップの反映度合い。1.0だと映り込みすぎになる
		m->environmentCoefficient = 1.0f;
		// デフォルトで環境マップを使用しない
		m->useEnvironmentMap = false;
		// PBR パラメータの初期値（shadingModel=0=BlinnPhong。未初期化のゴミ値で誤って PBR に飛ばないよう明示）
		m->metallic = 0.0f;
		m->roughness = kDefaultRoughness;
		m->shadingModel = ShadingModel::kBlinnPhong;
		m->useNormalMap = 0;
		m->cloudReflection = 0.0f;
		m->dissolveEnable = 0;
		m->dissolveProgress = 1.0f;
		m->useParallax = 0;
		m->parallaxDepth = 0.0f;
		m->parallaxMinLayers = kDefaultParallaxMinLayers;
		m->parallaxMaxLayers = kDefaultParallaxMaxLayers;
		m->emissive = Vector4(0.0f, 0.0f, 0.0f, 0.0f);
	}

	// 後方互換: submesh[0] を既存メンバへ反映（GetMaterialPointer 等）
	if (!submeshes_.empty()) {
		materialResource_ = submeshes_[0].materialResource;
		material_ = submeshes_[0].material;
	}
}

void ModelInstance::CreateIndexData(DirectXCore* dxCore)
{
	const size_t sizeInBytes = useDirectStorage_
		? sizeof(uint32_t) * indexCount_
		: sizeof(uint32_t) * modelData_.indices.size();

	if (useDirectStorage_) {
		pendingIndexResource_ = MeshAssetReader::CreateDirectStorageBuffer(dxCore, sizeInBytes);
		MeshAssetReader::EnqueueMeshSection(meshFilePath_, indexFileOffset_, sizeInBytes, pendingIndexResource_.Get());
		return;
	} else {
		indexResource_ = dxCore->CreateDefaultBuffer(
			sizeInBytes,
			modelData_.indices.data(),
			dxCore->GetCommandList(),
			D3D12_RESOURCE_STATE_INDEX_BUFFER);
	}

	indexBufferView_.BufferLocation = indexResource_->GetGPUVirtualAddress();
	indexBufferView_.SizeInBytes = UINT(sizeInBytes);
	indexBufferView_.Format = DXGI_FORMAT_R32_UINT;
}

void ModelInstance::FinishBufferData(DirectXCore* dxCore)
{
	if (!useDirectStorage_ || !pendingVertexResource_ || !pendingIndexResource_) {
		return;
	}

	// DirectStorage の転送が終わってから COMMON → 頂点 / インデックス用（転送と重ならないよう、終わる前には積まない）
	D3D12_RESOURCE_BARRIER barriers[2]{};
	barriers[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	barriers[0].Transition.pResource   = pendingVertexResource_.Get();
	barriers[0].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
	barriers[0].Transition.StateBefore = D3D12_RESOURCE_STATE_COMMON;
	barriers[0].Transition.StateAfter  = D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER;
	barriers[1] = barriers[0];
	barriers[1].Transition.pResource   = pendingIndexResource_.Get();
	barriers[1].Transition.StateAfter  = D3D12_RESOURCE_STATE_INDEX_BUFFER;
	dxCore->GetCommandList()->ResourceBarrier(2, barriers);

	vertexResource_ = std::move(pendingVertexResource_);
	indexResource_ = std::move(pendingIndexResource_);

	vertexBufferView_.BufferLocation = vertexResource_->GetGPUVirtualAddress();
	vertexBufferView_.SizeInBytes = UINT(sizeof(VertexData) * vertexCount_);
	vertexBufferView_.StrideInBytes = sizeof(VertexData);

	indexBufferView_.BufferLocation = indexResource_->GetGPUVirtualAddress();
	indexBufferView_.SizeInBytes = UINT(sizeof(uint32_t) * indexCount_);
	indexBufferView_.Format = DXGI_FORMAT_R32_UINT;
}

void ModelInstance::LoadMeshBinary(const std::string& directoryPath, const std::string& filename)
{
	// Cooker (tools/Python/cook_assets.py) が出力した .mesh バイナリ（v3 / v4）を直読みする。
	// フォーマット:
	//   [Header 296B] magic("MESH") + version + flags + vertex_count + index_count
	//                 + submesh_count + vertex_offset + index_offset + skin_offset
	//                 + submesh_offset + skeleton_path[256]
	//   [Bounds 16B]  v4 のみ。包む球 center(3f) + radius(1f)。データの位置は各 offset で引くので v3 と同じ読み方で済む
	//   [Vertex Data]   VertexData × vertex_count
	//   [Index Data]    uint32 × index_count
	//   [Skin Data]     HAS_SKINNING のときのみ
	//   [Submesh Data]  Submesh × submesh_count (index_start + index_count + material_path[256])
	// 頂点は既に LH 座標系・V 反転済み、インデックスも winding 反転済み。
	std::string filePath = directoryPath + "/" + filename;
	auto h = AssetLocator::GetInstance()->Open(filePath);
	if (!h.IsValid()) {
		return;
	}

	MeshAssetReader::MeshHeader header;
	if (!MeshAssetReader::ReadHeader(h, header)) {
		return;
	}
	if (!MeshAssetReader::IsSupportedVersion(header.version)) { // v3 = tangent 付き、v4 = v3 ＋ヘッダ末尾に包む球
		return;
	}
	// skeleton_path は今は使わない（スキニングモデルは別経路）
	if (header.hasBounds) {
		bounds_.center = header.boundsCenter;
		bounds_.radius = header.boundsRadius;
	}

	// 静的 .mesh はノード階層を持たないので rootNode の localMatrix を単位行列にしておく
	modelData_.rootNode.localMatrix = MakeIdentity4x4();

	// GPU フェーズで使うメタ情報を保持
	meshFilePath_     = filePath;
	vertexFileOffset_ = header.vertexOffset;
	vertexCount_      = header.vertexCount;
	indexFileOffset_  = header.indexOffset;
	indexCount_       = header.indexCount;

	// pack モード + DStorage 利用可能なら CPU 経由をスキップして VRAM 直行
	useDirectStorage_ = MeshAssetReader::CanUseDirectStorage();
	if (!useDirectStorage_) {
		MeshAssetReader::ReadGeometry(h, header, modelData_);
	}

	// 全 submesh を読み、部位別マテリアルとして保持する
	if (header.submeshCount > 0) {
		submeshes_ = MeshAssetReader::ReadSubmeshes(h, header, true);

		// 後方互換: submesh[0] を既存メンバへ反映
		matFilePath_ = submeshes_[0].matFilePath;
		modelData_.materialData.textureFilePath = submeshes_[0].textureFilePath;
		modelData_.materialData.normalMapFilePath = submeshes_[0].normalMapFilePath;
	}
}

void ModelInstance::LoadModel(const std::string& directoryPath, const std::string& filename)
{
	Assimp::Importer importer;
	std::string filePath = directoryPath + "/" + filename;

	const aiScene* scene = importer.ReadFile(filePath.c_str(), AssimpModelReader::GetImportFlags());
	assert(scene->HasMeshes());

	for (uint32_t meshIndex = 0; meshIndex < scene->mNumMeshes; ++meshIndex) {
		AssimpModelReader::AppendMeshGeometry(scene->mMeshes[meshIndex], modelData_);
	}

	AssimpModelReader::ReadDiffuseTexture(scene, filePath, modelData_.materialData);

	modelData_.rootNode = AssimpModelReader::ReadNode(scene->mRootNode);

	assert(!modelData_.indices.empty() && "indices is empty!");
}

MaterialData ModelInstance::LoadMaterialTemplateFile(const std::string& directoryPath, const std::string& filename)
{
	//======================
	// 中で必要となる変数の宣言
	//======================
	MaterialData materialData; // 構築するMaterialData
	std::string line; // ファイルから読んだ1行を格納する場所

	//======================
	// ファイルを開く
	//======================
	std::ifstream file(directoryPath + "/" + filename); // ファイルを開く
	assert(file.is_open()); // 開けなかったら止める

	//============================================
	// 実際にファイルを読み,MaterialDataを構築していく
	//============================================
	while (std::getline(file, line)) {
		std::string identifier;
		std::istringstream s(line);
		s >> identifier;

		//=============================
		// identifierに応じて処理をしていく
		//=============================
		if (identifier == "map_Kd") {
			std::string textureFilename;
			s >> textureFilename;

			// 連結してファイルパスにする
			materialData.textureFilePath = directoryPath + "/" + textureFilename;

		}

	}

	//======================
	// MaterialDataを返す
	//======================
	return materialData;

}

} // namespace ArcanaEngine
