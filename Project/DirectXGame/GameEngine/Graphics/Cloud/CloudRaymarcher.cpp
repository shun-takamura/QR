#include "CloudRaymarcher.h"

#include "Camera.h"
#include "DirectXCore.h"
#include "Json/JsonValue.h"
#include "Json/JsonTuningIO.h"
#include "Log.h"
#include "MathUtility.h"
#include "RenderTexture.h"
#include "ArcProfileMacros.h"
#include "SRVManager.h"
#include "TextureManager.h"
#include "AssetLocator.h"
#include "DirectXTex.h"
#include "d3dx12.h"
#include <dxcapi.h>
#include <algorithm>
#include <cassert>
#include <cmath>
#include "Easing.h"

#ifdef _DEBUG
#include "imgui.h"
#endif

namespace ArcanaEngine {

namespace {
	// 形/マスクともこもこは 16 ビット無圧縮（gen_cloud_noise.py --unorm16 --recipe large_soft_smooth）。
	// BC5/BC4（8 ビット相当）だと、谷でノイズの 1 段が数 m の段差に拡大されて等高線の縞になった
	constexpr const char* kNoisePath = "Resources/Textures/Cloud/cloud_noise16.dds";
	// もこもこはドームの縁で傾き 0 の版（gen_cloud_noise.py --moko --recipe large_soft_smooth）。タイトルの遠景の雲の半球版だと谷で縞が出た
	constexpr const char* kMokoPath = "Resources/Textures/Cloud/cloud_moko_soft16.dds";
	// 傾き（gen_cloud_noise.py --grad、R16G16_FLOAT）。上面の法線に使う
	constexpr const char* kShapeGradPath = "Resources/Textures/Cloud/cloud_noise_grad.dds";
	constexpr const char* kMokoGradPath = "Resources/Textures/Cloud/cloud_moko_soft_grad.dds";
	// 雲海のボリュームの 3D ノイズ（gen_cloud_noise3d.py）。TextureManager は 2D 専用なので LoadVolumeTexture で読む。
	// 中身は DDS だが拡張子は .vol（.dds だと pack_assets.py が 2D 用の配置変換と GDeflate 圧縮をかけ、CPU で読めなくなる）
	constexpr const char* kShape3DPath = "Resources/Textures/Cloud/cloud_shape3d.vol";
	constexpr const char* kDetail3DPath = "Resources/Textures/Cloud/cloud_detail3d.vol";
	constexpr uint32_t kNoiseSize = 512;                  // cloud_noise.dds の一辺（ミップ選択に使う）
	constexpr DXGI_FORMAT kTargetFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
	constexpr DXGI_FORMAT kDepthFormat = DXGI_FORMAT_R32_FLOAT;      // 雲の代表の距離 [m]
	// 時間方向の積み重ねを捨てる、1 フレームのカメラの移動量 [m]（ワープ・シーンの切り替え）
	constexpr float kHistoryResetDistance = 60.0f;
	constexpr DXGI_FORMAT kSceneFormat = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
	// 定数バッファを 256 バイト境界へ切り上げるためのマスク
	constexpr int kConstantBufferAlignMask = 255;
	// 静的サンプラーの数（s0〜s2）と、s0 の異方性の最大値
	constexpr UINT kStaticSamplerCount = 3;
	constexpr UINT kNoiseMaxAnisotropy = 16;
	// 2 枚目の RT を使う時の RT の数（色＋深度）
	constexpr UINT kDualRenderTargetCount = 2;
	// 雲の RT の解像度の倍率の下限
	constexpr float kMinResolutionScale = 0.125f;
	// 縦穴の中心線として扱うのに要る点の数の下限
	constexpr size_t kMinShaftPoints = 2;
	// 3D ノイズを上へ流す速さ [m/s]
	constexpr float kVolumeRiseSpeed = 0.4f;
	// 3D ノイズのずらしを 0 へ戻す大きさ [m]（精度を保つため）
	constexpr float kVolumeOffsetWrap = 1.0e5f;
	// 経過時間を巻き戻す周期 [秒]（1 時間）
	constexpr float kTimeWrapSeconds = 3600.0f;
	// 最も近い距離を探す時の最初の値 [m]（十分に遠い）
	constexpr float kFarDistance = 1e9f;
	// 縦穴の区間の長さの 2 乗の下限（0 割りを防ぐ）
	constexpr float kMinSegmentLengthSq = 1e-3f;
	// ノイズの床（雲にならない下限）の上限
	constexpr float kMaxNoiseFloor = 0.99f;
	// 光の散乱の偏り g の上限
	constexpr float kMaxPhaseG = 0.95f;
	// 浅い角度の補正の下限と、そのべき指数の範囲
	constexpr float kMinGrazing = 0.001f;
	constexpr float kMinGrazingPower = 0.5f;
	constexpr float kMaxGrazingPower = 4.0f;
	// レイマーチの歩数の下限・上限（ボリュームだけは上限を広く取る）と、高さの区切りの数の上限
	constexpr int kMinMarchSteps = 4;
	constexpr int kMaxMarchSteps = 128;
	constexpr int kMaxVolSteps = 256;
	constexpr int kMaxHvSegments = 4;
	// 小さな係数（べき指数・傾き・混ぜる割合など）の下限（0 割り・0 乗を防ぐ）
	constexpr float kMinFineParam = 0.01f;
	// 長さ [m]・倍率の下限（0 割りを防ぐ）
	constexpr float kMinCoarseParam = 0.1f;
	// レイマーチで進む距離の上限の下限 [m]
	constexpr float kMinMaxDistance = 10.0f;
	// 縦穴の範囲の余白（壁の厚みに対する倍率）
	constexpr float kShaftPadWallDepthRatio = 1.5f;
	// 画面いっぱいの三角形の頂点の数
	constexpr UINT kFullscreenTriangleVertexCount = 3;

	// ルートパラメータ番号
	enum RootParam : UINT {
		kRootConstants = 0, // PS b0
		kRootTexture0,      // PS t0 深度（雲を描く）/ 雲の RT（重ねる）
		kRootNoise,         // PS t1 雲のノイズ
		kRootSkyCube,       // PS t2 空の cubemap（空気遠近）
		kRootMoko,          // PS t3 もこもこの高さ
		kRootShapeGrad,     // PS t4 形の傾き
		kRootMokoGrad,      // PS t5 もこもこの傾き
		kRootShape3D,       // PS t6 3D の形（雲海のボリューム）
		kRootDetail3D,      // PS t7 3D の細部
		kRootCount
	};

	/// <summary>折れ線が高さ y を最初に横切る点を求める</summary>
	/// <param name="points">折れ線の点</param>
	/// <param name="y">高さ [m]</param>
	/// <param name="out">交点の書き込み先</param>
	/// <returns>横切れば true</returns>
	bool CrossHeight(const std::vector<Vector3>& points, float y, Vector3& out) {
		for (size_t i = 0; i + 1 < points.size(); ++i) {
			const Vector3& a = points[i];
			const Vector3& b = points[i + 1];
			if ((a.y - y) * (b.y - y) > 0.0f || a.y == b.y) {
				continue;
			}
			const float t = (y - a.y) / (b.y - a.y);
			out = { a.x + (b.x - a.x) * t, y, a.z + (b.z - a.z) * t };
			return true;
		}
		return false;
	}
}

CloudRaymarcher::CloudRaymarcher() = default;
CloudRaymarcher::~CloudRaymarcher() {
	// ステージごとに作られるので、SRV の番号を全部返す（返さないと枠が尽きて雲が消える）
	if (target_) {
		target_->Finalize();
	}
	if (depthTarget_) {
		depthTarget_->Finalize();
	}
	for (auto& h : history_) {
		if (h) {
			h->Finalize();
		}
	}
	if (srvManager_) {
		if (shape3D_) {
			srvManager_->Free(shape3DSrv_);
		}
		if (detail3D_) {
			srvManager_->Free(detail3DSrv_);
		}
	}
}

void CloudRaymarcher::Initialize(DirectXCore* dxCore, SRVManager* srvManager, uint32_t screenWidth, uint32_t screenHeight)
{
	dxCore_ = dxCore;
	srvManager_ = srvManager;
	screenWidth_ = screenWidth;
	screenHeight_ = screenHeight;

	// 無圧縮のデータなので LoadTextureLinear（LoadTexture はミップを sRGB として作り直して値を壊す）
	TextureManager::GetInstance()->LoadTextureLinear(kNoisePath);
	TextureManager::GetInstance()->LoadTextureLinear(kMokoPath);
	// 傾きは負の値を含むデータ。LoadTexture は無圧縮の DDS のミップを sRGB として作り直すので値が壊れ、陰影が平らになった
	TextureManager::GetInstance()->LoadTextureLinear(kShapeGradPath);
	TextureManager::GetInstance()->LoadTextureLinear(kMokoGradPath);
	LoadVolumeTexture(kShape3DPath, shape3D_, shape3DSrv_);
	LoadVolumeTexture(kDetail3DPath, detail3D_, detail3DSrv_);

	CreateRootSignature();
	// 1 枚目 = 乗算済みの色と被覆率、2 枚目 = 雲の代表の距離
	marchPipeline_ = CreatePipelineState(L"Resources/Shaders/Cloud/CloudRaymarch.PS.hlsl", kTargetFormat, false, kDepthFormat);
	temporalPipeline_ = CreatePipelineState(L"Resources/Shaders/Cloud/CloudTemporal.PS.hlsl", kTargetFormat, false);
	compositePipeline_ = CreatePipelineState(L"Resources/Shaders/Cloud/CloudComposite.PS.hlsl", kSceneFormat, true);
	CreateTarget();

	constantsResource_ = dxCore_->CreateBufferResource((sizeof(ConstantsForGPU) + kConstantBufferAlignMask) & ~kConstantBufferAlignMask);
	constantsResource_->Map(0, nullptr, reinterpret_cast<void**>(&constantsData_));
	*constantsData_ = ConstantsForGPU{};
}

void CloudRaymarcher::LoadVolumeTexture(const char* path, Microsoft::WRL::ComPtr<ID3D12Resource>& resource, uint32_t& srvIndex)
{
	const std::vector<uint8_t> bytes = AssetLocator::GetInstance()->LoadAll(path);
	DirectX::ScratchImage image;
	if (bytes.empty() || FAILED(DirectX::LoadFromDDSMemory(bytes.data(), bytes.size(), DirectX::DDS_FLAGS_NONE, nullptr, image))) {
		Log(std::string("CloudRaymarcher: 3D テクスチャを読めない: ") + path + "\n");
		assert(false);
		return;
	}
	const DirectX::TexMetadata& meta = image.GetMetadata();
	assert(meta.dimension == DirectX::TEX_DIMENSION_TEXTURE3D);

	D3D12_RESOURCE_DESC desc{};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE3D;
	desc.Width = static_cast<UINT64>(meta.width);
	desc.Height = static_cast<UINT>(meta.height);
	desc.DepthOrArraySize = static_cast<UINT16>(meta.depth);
	desc.MipLevels = static_cast<UINT16>(meta.mipLevels);
	desc.Format = meta.format;
	desc.SampleDesc.Count = 1;
	D3D12_HEAP_PROPERTIES heap{};
	heap.Type = D3D12_HEAP_TYPE_DEFAULT;
	ID3D12Device* device = dxCore_->GetDevice();
	[[maybe_unused]] HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
		D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&resource));
	assert(SUCCEEDED(hr));
	resource->SetName(L"CloudRaymarcher 3D noise");

	std::vector<D3D12_SUBRESOURCE_DATA> subresources;
	DirectX::PrepareUpload(device, image.GetImages(), image.GetImageCount(), meta, subresources);
	const uint64_t uploadSize = GetRequiredIntermediateSize(resource.Get(), 0, static_cast<UINT>(subresources.size()));
	Microsoft::WRL::ComPtr<ID3D12Resource> upload = dxCore_->CreateBufferResource(uploadSize);
	ID3D12GraphicsCommandList* cmd = dxCore_->GetCommandList();
	UpdateSubresources(cmd, resource.Get(), upload.Get(), 0, 0, static_cast<UINT>(subresources.size()), subresources.data());
	dxCore_->TrackIntermediateResource(upload);
	D3D12_RESOURCE_BARRIER barrier{};
	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	barrier.Transition.pResource = resource.Get();
	barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
	barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
	barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	cmd->ResourceBarrier(1, &barrier);

	srvIndex = srvManager_->Allocate();
	D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
	srv.Format = meta.format;
	srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE3D;
	srv.Texture3D.MipLevels = static_cast<UINT>(meta.mipLevels);
	device->CreateShaderResourceView(resource.Get(), &srv, srvManager_->GetCPUDescriptorHandle(srvIndex));
}

void CloudRaymarcher::CreateRootSignature()
{
	constexpr UINT kTextureCount = kRootCount - kRootTexture0;
	D3D12_DESCRIPTOR_RANGE ranges[kTextureCount] = {};
	for (UINT i = 0; i < kTextureCount; ++i) {
		ranges[i].BaseShaderRegister = i;
		ranges[i].NumDescriptors = 1;
		ranges[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		ranges[i].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
	}

	D3D12_ROOT_PARAMETER params[kRootCount] = {};
	params[kRootConstants].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	params[kRootConstants].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	params[kRootConstants].Descriptor.ShaderRegister = 0;
	for (UINT i = 0; i < kTextureCount; ++i) {
		D3D12_ROOT_PARAMETER& p = params[kRootTexture0 + i];
		p.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		p.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		p.DescriptorTable.pDescriptorRanges = &ranges[i];
		p.DescriptorTable.NumDescriptorRanges = 1;
	}

	// s0 = ラップ・線形（ノイズ）, s1 = クランプ・点（深度）, s2 = クランプ・線形（cubemap / 雲の RT の拡大）
	D3D12_STATIC_SAMPLER_DESC samplers[kStaticSamplerCount] = {};
	for (UINT i = 0; i < kStaticSamplerCount; ++i) {
		samplers[i].ShaderRegister = i;
		samplers[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		samplers[i].MaxLOD = D3D12_FLOAT32_MAX;
		samplers[i].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
		samplers[i].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
		samplers[i].AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		samplers[i].AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		samplers[i].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	}
	// s0 は異方性 16（雲海の上面を SampleGrad で読む時に、浅い角度の奥行き方向だけをぼかす）。SampleLevel でも使える
	samplers[0].Filter = D3D12_FILTER_ANISOTROPIC;
	samplers[0].MaxAnisotropy = kNoiseMaxAnisotropy;
	samplers[0].AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	samplers[0].AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	samplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	samplers[1].Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;

	D3D12_ROOT_SIGNATURE_DESC desc{};
	desc.pParameters = params;
	desc.NumParameters = _countof(params);
	desc.pStaticSamplers = samplers;
	desc.NumStaticSamplers = _countof(samplers);

	rootSignature_ = DirectXCore::CreateRootSignature(dxCore_->GetDevice(), desc);
}

Microsoft::WRL::ComPtr<ID3D12PipelineState> CloudRaymarcher::CreatePipelineState(
	const wchar_t* psPath, DXGI_FORMAT rtvFormat, bool premultipliedBlend, DXGI_FORMAT rtvFormat2)
{
	// 頂点バッファなしの全画面三角形（ポストエフェクトと共用）
	IDxcBlob* vs = dxCore_->LoadShaderBlob(L"Resources/Shaders/PostEffect/Common/PostProcess.VS.hlsl", L"vs_6_0");
	IDxcBlob* ps = dxCore_->LoadShaderBlob(psPath, L"ps_6_0");
	assert(vs && ps);

	D3D12_RASTERIZER_DESC rasterizer{};
	rasterizer.CullMode = D3D12_CULL_MODE_NONE;
	rasterizer.FillMode = D3D12_FILL_MODE_SOLID;

	D3D12_BLEND_DESC blend{};
	D3D12_RENDER_TARGET_BLEND_DESC& rt = blend.RenderTarget[0];
	rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
	blend.RenderTarget[1].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
	if (premultipliedBlend) {
		// 雲の RT は乗算済み：シーン × (1 − a) ＋ 雲。シーンの α はそのまま残す
		rt.BlendEnable = TRUE;
		rt.SrcBlend = D3D12_BLEND_ONE;
		rt.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
		rt.BlendOp = D3D12_BLEND_OP_ADD;
		rt.SrcBlendAlpha = D3D12_BLEND_ZERO;
		rt.DestBlendAlpha = D3D12_BLEND_ONE;
		rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
	}

	D3D12_DEPTH_STENCIL_DESC depth{};
	depth.DepthEnable = FALSE;
	depth.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
	depth.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;

	D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
	desc.pRootSignature = rootSignature_.Get();
	desc.VS = { vs->GetBufferPointer(), vs->GetBufferSize() };
	desc.PS = { ps->GetBufferPointer(), ps->GetBufferSize() };
	desc.BlendState = blend;
	desc.RasterizerState = rasterizer;
	desc.DepthStencilState = depth;
	desc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;
	desc.NumRenderTargets = (rtvFormat2 == DXGI_FORMAT_UNKNOWN) ? 1 : kDualRenderTargetCount;
	desc.RTVFormats[0] = rtvFormat;
	desc.RTVFormats[1] = rtvFormat2;
	desc.DSVFormat = DXGI_FORMAT_UNKNOWN;
	desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	desc.SampleDesc.Count = 1;

	Microsoft::WRL::ComPtr<ID3D12PipelineState> pipelineState;
	[[maybe_unused]] HRESULT hr = dxCore_->GetDevice()->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pipelineState));
	assert(SUCCEEDED(hr));
	return pipelineState;
}

void CloudRaymarcher::CreateTarget()
{
	if (target_) {
		target_->Finalize();
	}
	targetScale_ = std::clamp(params_.resolutionScale, kMinResolutionScale, 1.0f);
	const uint32_t width = (std::max)(1u, static_cast<uint32_t>(screenWidth_ * targetScale_));
	const uint32_t height = (std::max)(1u, static_cast<uint32_t>(screenHeight_ * targetScale_));
	const float clear[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	target_ = std::make_unique<RenderTexture>();
	target_->Initialize(dxCore_, srvManager_, width, height, kTargetFormat, clear);
	if (depthTarget_) {
		depthTarget_->Finalize();
	}
	depthTarget_ = std::make_unique<RenderTexture>();
	depthTarget_->Initialize(dxCore_, srvManager_, width, height, kDepthFormat, clear);
	for (auto& h : history_) {
		if (h) {
			h->Finalize();
		}
		h = std::make_unique<RenderTexture>();
		h->Initialize(dxCore_, srvManager_, width, height, kTargetFormat, clear);
	}
	historyValid_ = false;
}

void CloudRaymarcher::SetShaftPath(const std::vector<Vector3>& points)
{
	shaftPoints_.clear();
	if (points.size() >= kMinShaftPoints) {
		// 16 点に収まるよう等間隔に間引く（端は必ず残す）
		const size_t n = (std::min)(points.size(), static_cast<size_t>(kShaftPointMax));
		for (size_t i = 0; i < n; ++i) {
			const size_t src = (n == 1) ? 0 : i * (points.size() - 1) / (n - 1);
			shaftPoints_.push_back(points[src]);
		}
	}
	hasEntry_ = CrossHeight(shaftPoints_, params_.top, shaftEntry_);
	hasExit_ = CrossHeight(shaftPoints_, params_.bottom, shaftExit_);
}

void CloudRaymarcher::SetSunDirection(const Vector3& towardSun)
{
	sunDirection_ = Normalize(towardSun);
}

void CloudRaymarcher::Update(float deltaTime)
{
	time_ += deltaTime;
	// 足す風（SetExtraWind）は大きい形・もこもこ・マスクを同じだけ流す＝雲の場全体が形を保ったまま動く
	const Vector2 shapeWind = { params_.shapeWind.x + extraWind_.x, params_.shapeWind.y + extraWind_.y };
	const Vector2 maskWind = { params_.maskWind.x + extraWind_.x, params_.maskWind.y + extraWind_.y };
	shapeOffset_ = ScrollUv(shapeOffset_, shapeWind, (std::max)(params_.shapeScale, 1.0f), deltaTime);
	// もこもこは大きい形と同じ風で流す（こぶだけが雲の上を滑って見えないように）
	mokoOffset_ = ScrollUv(mokoOffset_, shapeWind, (std::max)(params_.mokoScale, 1.0f), deltaTime);
	maskOffset_ = ScrollUv(maskOffset_, maskWind, (std::max)(params_.maskScale, 1.0f), deltaTime);
	// 3D ノイズは m 単位でずらす（周期がそろわないので UV で折り返さない。1e5m で戻す＝6m/s で 4 時間以上）
	volOffset_.x -= shapeWind.x * deltaTime;
	volOffset_.z -= shapeWind.y * deltaTime;
	volOffset_.y -= kVolumeRiseSpeed * deltaTime;
	for (float* v : { &volOffset_.x, &volOffset_.y, &volOffset_.z }) {
		if (std::fabs(*v) > kVolumeOffsetWrap) {
			*v = 0.0f;
		}
	}
	// 3D ノイズは時間×風で直接ずらす（周期が無いので折り返せない）。長時間で精度が落ちないよう 1 時間で戻す
	if (time_ > kTimeWrapSeconds) {
		time_ -= kTimeWrapSeconds;
	}
}

float CloudRaymarcher::ComputeVolumeWeight(const Vector3& eye) const
{
	const auto weightAt = [&](const Vector3& center, float inner, float outer) {
		outer = (std::max)(outer, inner + 1.0f);
		return 1.0f - Easing::SmoothStep01((Distance(eye, center) - inner) / (outer - inner));
	};
	float w = 0.0f;
	if (hasEntry_) {
		w = (std::max)(w, weightAt(shaftEntry_, params_.volumeZoneInner, params_.volumeZoneOuter));
	}
	if (hasExit_) {
		w = (std::max)(w, weightAt(shaftExit_, params_.exitZoneInner, params_.exitZoneOuter));
	}

	// 縦穴の中（層の高さの中で、中心線から半径以内）にいる間は volumeShaftWeight。壁の手前がちぎれたもやになり、筒の見通しは残る
	if (shaftPoints_.size() >= kMinShaftPoints && eye.y <= params_.top && eye.y >= params_.bottom) {
		float best = kFarDistance;
		for (size_t i = 0; i + 1 < shaftPoints_.size(); ++i) {
			const Vector3 a = shaftPoints_[i];
			const Vector3 ab = Subtract(shaftPoints_[i + 1], a);
			const float len2 = (std::max)(Dot(ab, ab), kMinSegmentLengthSq);
			const float t = std::clamp(Dot(Subtract(eye, a), ab) / len2, 0.0f, 1.0f);
			best = (std::min)(best, Distance(eye, { a.x + ab.x * t, a.y + ab.y * t, a.z + ab.z * t }));
		}
		const float x = (best - params_.shaftRadius) / (std::max)(params_.volumeShaftBlend, 1.0f);
		w = (std::max)(w, (1.0f - Easing::SmoothStep01(x)) * params_.volumeShaftWeight);
	}
	return w;
}

void CloudRaymarcher::WriteConstants(const Camera& camera)
{
	const Params& p = params_;
	const Vector3& eye = camera.GetTranslate();
	lastVolumeWeight_ = ComputeVolumeWeight(eye);

	ConstantsForGPU c{};
	c.invViewProj = Inverse(camera.GetViewProjectionMatrix());
	c.eye = eye;
	WriteSeaConstants(c);
	WriteVolumeConstants(c);
	WriteHeightVolumeConstants(c);
	WriteMarchConstants(c, camera);
	WriteShaftConstants(c);

	c.volumeWeight = lastVolumeWeight_;
	c.volumeSteps = std::clamp(p.volumeSteps, kMinMarchSteps, kMaxMarchSteps);
	c.volumeRange = (std::max)(p.volumeRange, 1.0f);
	c.extinction = (std::max)(p.extinction, 0.0f);
	c.erosion = p.erosion;
	c.erosionScale = 1.0f / (std::max)(p.erosionScale, kMinCoarseParam);
	c.powder = p.powder;
	c.ambientStrength = p.ambientStrength;
	c.volumeLightStep = (std::max)(p.volumeLightStep, kMinCoarseParam);
	c.erosionWind = { p.erosionWind.x * c.erosionScale, p.erosionWind.y * c.erosionScale, p.erosionWind.z * c.erosionScale };
	c.invTargetSize = { 1.0f / static_cast<float>(target_->GetWidth()), 1.0f / static_cast<float>(target_->GetHeight()) };
	*constantsData_ = c;
}

void CloudRaymarcher::WriteSeaConstants(ConstantsForGPU& c) const
{
	const Params& p = params_;
	const float shapeScale = (std::max)(p.shapeScale, 1.0f);
	c.enabled = p.enabled ? 1 : 0;
	c.sunDirection = sunDirection_;
	c.opacity = std::clamp(p.opacity, 0.0f, 1.0f);
	c.top = p.top;
	c.bottom = (std::min)(p.bottom, p.top - 1.0f);
	c.seaDepth = (std::max)(p.seaDepth, 1.0f);
	c.bottomFade = (std::max)(p.bottomFade, 1.0f);
	c.noiseFloor = std::clamp(p.noiseFloor, 0.0f, kMaxNoiseFloor);
	c.jitter = std::clamp(p.jitter, 0.0f, 1.0f);
	c.wrap = std::clamp(p.wrap, 0.0f, 1.0f);
	c.valley = std::clamp(p.valley, 0.0f, 1.0f);
	c.valleyPow = (std::max)(p.valleyPow, kMinFineParam);
	c.traceSlope = (std::max)(p.traceSlope, kMinFineParam);
	c.traceEpsilon = (std::max)(p.traceEpsilon, kMinFineParam);
	c.shaftWallBlend = (std::max)(p.shaftWallBlend, kMinCoarseParam);
	c.shaftDarkness = std::clamp(p.shaftDarkness, 0.0f, 1.0f);
	c.undersideBright = std::clamp(p.undersideBright, 0.0f, 1.0f);
	c.capTop = (std::max)(p.capTop, 0.0f);
	c.floorDepth = (std::max)(p.floorDepth, 1.0f);
	c.capBottom = (std::max)(p.capBottom, 0.0f);
	c.erosionSharp = (std::max)(p.erosionSharp, kMinFineParam);
	c.lightExtinction = (std::max)(p.lightExtinction, 0.0f);
	c.shapeOffset = shapeOffset_;
	c.mokoOffset = mokoOffset_;
	c.maskOffset = maskOffset_;
	c.shapeTiling = 1.0f / shapeScale;
	c.mokoTiling = 1.0f / (std::max)(p.mokoScale, 1.0f);
	c.maskTiling = 1.0f / (std::max)(p.maskScale, 1.0f);
	c.mokoWeight = std::clamp(p.mokoWeight, 0.0f, 1.0f);
	c.mokoLodBias = (std::max)(p.mokoLodBias, 0.0f);
	c.grazingMin = std::clamp(p.grazingMin, kMinGrazing, 1.0f);
	c.grazingPower = std::clamp(p.grazingPower, kMinGrazingPower, kMaxGrazingPower);
	c.detailFadeStart = (std::max)(p.detailFadeStart, 0.0f);
	c.detailFadeEnd = (std::max)(p.detailFadeEnd, c.detailFadeStart + 1.0f);
	c.detailFadeLod = (std::max)(p.detailFadeLod, 0.0f);
	c.anisoEnabled = p.anisoEnabled ? 1 : 0;
	c.slopeClampNoise = std::clamp(p.slopeClampNoise, kMinFineParam, 1.0f);
	c.shapeGradLodBias = (std::max)(p.shapeGradLodBias, 0.0f);
	c.shapeLodBias = (std::max)(p.shapeLodBias, 0.0f);
	c.mokoInHeight = std::clamp(p.mokoInHeight, 0.0f, 1.0f);
	c.debugView = debugView_;
	c.prevViewProj = prevViewProj_;
	c.frameIndex = static_cast<int>(frameIndex_);
	c.historyValid = historyValid_ ? 1 : 0;
	c.temporalBlend = std::clamp(p.temporalBlend, kMinFineParam, 1.0f);
}

void CloudRaymarcher::WriteVolumeConstants(ConstantsForGPU& c) const
{
	const Params& p = params_;
	c.volumeSea = p.volumeSea ? 1 : 0;
	c.volShapeTiling = 1.0f / (std::max)(p.volShapeScale, 1.0f);
	c.volDetailTiling = 1.0f / (std::max)(p.volDetailScale, 1.0f);
	c.volFluff = (std::max)(p.volFluff, 1.0f);
	c.volErosion = (std::max)(p.volErosion, 0.0f);
	c.volExtinction = (std::max)(p.volExtinction, 0.0f);
	c.volSteps = std::clamp(p.volSteps, kMinMarchSteps, kMaxVolSteps);
	c.volStepMin = (std::max)(p.volStepMin, kMinCoarseParam);
	c.volStepGrowth = (std::max)(p.volStepGrowth, 0.0f);
	c.volLightSigma = (std::max)(p.volLightSigma, 0.0f);
	c.volSunScale = (std::max)(p.volSunScale, 0.0f);
	c.volAmbientScale = (std::max)(p.volAmbientScale, 0.0f);
	c.volPhaseG = std::clamp(p.volPhaseG, 0.0f, kMaxPhaseG);
	c.volPowder = std::clamp(p.volPowder, 0.0f, 1.0f);
	c.volSkyAmbient = p.volSkyAmbient;
	c.volMacroShadow = (std::max)(p.volMacroShadow, 0.0f);
	c.volWind = volOffset_;
	c.volDensityGain = (std::max)(p.volDensityGain, kMinCoarseParam);
	c.volMultiScatter = std::clamp(p.volMultiScatter, 0.0f, 1.0f);
	c.volVerticalStretch = (std::max)(p.volVerticalStretch, kMinCoarseParam);
	c.occlusionSoft = (std::max)(p.occlusionSoft, kMinCoarseParam);
}

void CloudRaymarcher::WriteHeightVolumeConstants(ConstantsForGPU& c) const
{
	const Params& p = params_;
	c.hvEnabled = p.hvEnabled ? 1 : 0;
	// ハイトマップの UV のずれ（shapeOffset_ = −風/大きさ×時間）と同じだけ、3D ノイズも流す [m]
	c.hvWind = { p.shapeWind.x * time_, p.shapeWind.y * time_ };
	c.hvShapeTiling = 1.0f / (std::max)(p.hvShapeScale, 1.0f);
	c.hvDetailTiling = 1.0f / (std::max)(p.hvDetailScale, 1.0f);
	{
		const float dw = std::clamp(p.hvDetailWeight, 0.0f, 1.0f);
		c.hvDetailWeight = dw;
		c.hvDetailContrast = 1.0f / std::sqrt((1.0f - dw) * (1.0f - dw) + dw * dw);
	}
	c.hvRelief = (std::max)(p.hvRelief, 0.0f);
	c.hvFloorLow = (std::min)(p.coverage - p.hvFloorSpread, kMaxNoiseFloor);
	c.hvBumpPower = (std::max)(p.hvBumpPower, kMinFineParam);
	c.hvFluff = (std::max)(p.hvFluff, kMinCoarseParam);
	c.hvMarchDepth = (std::max)(p.hvMarchDepth, kMinCoarseParam);
	c.hvMaxMarch = (std::max)(p.hvMaxMarch, 1.0f);
	c.hvSteps = std::clamp(p.hvSteps, 1, kMaxMarchSteps);
	c.hvSegments = std::clamp(p.hvSegments, 1, kMaxHvSegments);
	c.hvExtinction = (std::max)(p.hvExtinction, 0.0f);
	c.hvErosion = p.hvErosion;
	c.hvErosionTiling = 1.0f / (std::max)(p.hvErosionScale, kMinCoarseParam);
	c.hvWarp = (std::max)(p.hvWarp, 0.0f);
	c.hvWarpTiling = 1.0f / (std::max)(p.hvWarpScale, kMinCoarseParam);
	c.hvWarpRamp = (std::max)(p.hvWarpRamp, kMinCoarseParam);
	c.hvLightSteps[0] = p.hvLightSteps.x;
	c.hvLightSteps[1] = p.hvLightSteps.y;
	c.hvLightSteps[2] = p.hvLightSteps.z;
	c.hvLightSteps[3] = p.hvLightSteps.w;
	c.hvLightSigma = (std::max)(p.hvLightSigma, 0.0f);
	c.hvPowderMix = std::clamp(p.hvPowderMix, 0.0f, 1.0f);
	c.hvAoBias = (std::max)(p.hvAoBias, 0.0f);
	c.hvAoRange = (std::max)(p.hvAoRange, kMinCoarseParam);
	c.hvAoDepth = (std::max)(p.hvAoDepth, kMinCoarseParam);
	c.hvLitColor = p.hvLitColor;
	c.hvShadowColor = p.hvShadowColor;
	c.hvSkyAmbient = p.hvSkyAmbient;
	c.hvSunScale = (std::max)(p.hvSunScale, 0.0f);
	c.hvAmbientScale = (std::max)(p.hvAmbientScale, 0.0f);
}

void CloudRaymarcher::WriteMarchConstants(ConstantsForGPU& c, const Camera& camera) const
{
	const Params& p = params_;
	c.normalEps = (std::max)(p.normalEps, kMinCoarseParam);
	c.maskStrength = p.maskStrength;
	c.coverage = p.coverage;
	c.sharpness = p.sharpness;
	// RT の 1 ピクセルが見込む角度 × ノイズの解像度。距離とタイリングを掛けると「1 ピクセルに入るテクセル数」になる
	const float pixelAngle = 2.0f * std::tan(camera.GetFovY() * 0.5f) / (std::max)(1.0f, static_cast<float>(target_->GetHeight()));
	c.lodScale = pixelAngle * static_cast<float>(kNoiseSize);
	c.pixelAngle = pixelAngle;
	c.time = time_;
	c.steps = std::clamp(p.steps, kMinMarchSteps, kMaxMarchSteps);
	c.firstStep = (std::max)(p.firstStep, kMinCoarseParam);
	c.maxDistance = (std::max)(p.maxDistance, kMinMaxDistance);
	c.lightStep = p.lightStep;
	c.density = p.density;
	c.fadeStart = p.fadeStart;
	c.fadeEnd = (std::max)(p.fadeEnd, p.fadeStart + 1.0f);
	c.hazeStart = p.hazeStart;
	c.hazeEnd = (std::max)(p.hazeEnd, p.hazeStart + 1.0f);
	c.hazeMax = p.hazeMax;
	c.rimIntensity = p.rimIntensity;
	c.litColor = p.litColor;
	c.rimG = std::clamp(p.rimG, 0.0f, kMaxPhaseG);
	c.shadowColor = p.shadowColor;
	c.ambient = std::clamp(p.ambient, 0.0f, 1.0f);
	c.rimColor = p.rimColor;
	c.sunGlow = p.sunGlow;
}

void CloudRaymarcher::WriteShaftConstants(ConstantsForGPU& c) const
{
	const Params& p = params_;
	// 縦穴：折れ線の外接箱（半径＋揺れ＋ぼかしだけ広げる）の外では距離計算を省く
	c.shaftCount = static_cast<int>(shaftPoints_.size());
	c.shaftRadius = p.shaftRadius;
	c.shaftWallDepth = (std::max)(p.shaftWallDepth, 1.0f);
	c.capDepth = (std::max)(p.capDepth, 1.0f);
	c.shaftNoiseTiling = 1.0f / (std::max)(p.shaftNoiseScale, kMinFineParam);
	if (!shaftPoints_.empty()) {
		const float pad = p.shaftRadius + p.shaftWallDepth * kShaftPadWallDepthRatio;
		Vector3 mn = shaftPoints_[0];
		Vector3 mx = shaftPoints_[0];
		for (size_t i = 0; i < shaftPoints_.size(); ++i) {
			const Vector3& s = shaftPoints_[i];
			mn = { (std::min)(mn.x, s.x), (std::min)(mn.y, s.y), (std::min)(mn.z, s.z) };
			mx = { (std::max)(mx.x, s.x), (std::max)(mx.y, s.y), (std::max)(mx.z, s.z) };
			c.shaftPoints[i][0] = s.x;
			c.shaftPoints[i][1] = s.y;
			c.shaftPoints[i][2] = s.z;
		}
		c.shaftMin = { mn.x - pad, mn.y - pad, mn.z - pad };
		c.shaftMax = { mx.x + pad, mx.y + pad, mx.z + pad };
	}
}

void CloudRaymarcher::Draw(const Camera& camera, RenderTexture* sceneTarget, const std::string& skyCubemapPath)
{
	if (!params_.enabled || params_.opacity <= 0.0f || !sceneTarget) {
		return;
	}
	if (std::clamp(params_.resolutionScale, kMinResolutionScale, 1.0f) != targetScale_) {
		CreateTarget();
	}

	ARC_PROFILE_SCOPE("CloudRaymarcher::Draw");
	auto* cmd = dxCore_->GetCommandList();
	// カメラが飛んだら（ワープ・シーンの切り替え）積み重ねを捨てる
	if (Distance(camera.GetTranslate(), prevEye_) > kHistoryResetDistance) {
		historyValid_ = false;
	}
	if (!params_.temporal) {
		historyValid_ = false;
	}
	WriteConstants(camera);

	// 不透明物の深度を読む（この間は DSV を貼れない）
	dxCore_->TransitionDepthState(cmd, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
	srvManager_->PreDraw();

	{
		ARC_PROFILE_GPU_SCOPE(cmd, "CloudRaymarcher::March");
		depthTarget_->BeginRender(cmd);
		target_->BeginRender(cmd);
		const D3D12_CPU_DESCRIPTOR_HANDLE rtvs[2] = { target_->GetRTVHandle(), depthTarget_->GetRTVHandle() };
		cmd->OMSetRenderTargets(2, rtvs, FALSE, nullptr);
		cmd->SetGraphicsRootSignature(rootSignature_.Get());
		cmd->SetPipelineState(marchPipeline_.Get());
		cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		cmd->SetGraphicsRootConstantBufferView(kRootConstants, constantsResource_->GetGPUVirtualAddress());
		srvManager_->SetGraphicsRootDescriptorTable(kRootTexture0, dxCore_->GetDepthSRVIndex());
		cmd->SetGraphicsRootDescriptorTable(kRootNoise, TextureManager::GetInstance()->GetSrvHandleGPU(kNoisePath));
		cmd->SetGraphicsRootDescriptorTable(kRootSkyCube, TextureManager::GetInstance()->GetSrvHandleGPU(skyCubemapPath));
		cmd->SetGraphicsRootDescriptorTable(kRootMoko, TextureManager::GetInstance()->GetSrvHandleGPU(kMokoPath));
		cmd->SetGraphicsRootDescriptorTable(kRootShapeGrad, TextureManager::GetInstance()->GetSrvHandleGPU(kShapeGradPath));
		cmd->SetGraphicsRootDescriptorTable(kRootMokoGrad, TextureManager::GetInstance()->GetSrvHandleGPU(kMokoGradPath));
		srvManager_->SetGraphicsRootDescriptorTable(kRootShape3D, shape3DSrv_);
		srvManager_->SetGraphicsRootDescriptorTable(kRootDetail3D, detail3DSrv_);
		cmd->DrawInstanced(kFullscreenTriangleVertexCount, 1, 0, 0);
		target_->EndRender(cmd);
		depthTarget_->EndRender(cmd);
	}

	// 時間方向の積み重ね：前のフレームの結果を雲の距離で今の画面へ写し、今のフレームと混ぜる
	RenderTexture* result = target_.get();
	if (params_.temporal) {
		ARC_PROFILE_GPU_SCOPE(cmd, "CloudRaymarcher::Temporal");
		RenderTexture* prev = history_[historyIndex_].get();
		RenderTexture* next = history_[historyIndex_ ^ 1].get();
		if (!historyValid_) {
			// 作ったばかりの RT は描画先の状態なので、一度クリアして読める状態にしておく（中身は historyValid = 0 で使わない）
			prev->BeginRender(cmd);
			prev->EndRender(cmd);
		}
		next->BeginRender(cmd);
		cmd->SetGraphicsRootSignature(rootSignature_.Get());
		cmd->SetPipelineState(temporalPipeline_.Get());
		cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		cmd->SetGraphicsRootConstantBufferView(kRootConstants, constantsResource_->GetGPUVirtualAddress());
		srvManager_->SetGraphicsRootDescriptorTable(kRootTexture0, target_->GetSRVIndex());
		srvManager_->SetGraphicsRootDescriptorTable(kRootNoise, depthTarget_->GetSRVIndex());
		srvManager_->SetGraphicsRootDescriptorTable(kRootSkyCube, prev->GetSRVIndex());
		cmd->DrawInstanced(kFullscreenTriangleVertexCount, 1, 0, 0);
		next->EndRender(cmd);
		historyIndex_ ^= 1;
		historyValid_ = true;
		result = next;
	}
	prevViewProj_ = camera.GetViewProjectionMatrix();
	prevEye_ = camera.GetTranslate();
	++frameIndex_;

	{
		ARC_PROFILE_GPU_SCOPE(cmd, "CloudRaymarcher::Composite");
		const D3D12_CPU_DESCRIPTOR_HANDLE sceneRtv = sceneTarget->GetRTVHandle();
		cmd->OMSetRenderTargets(1, &sceneRtv, FALSE, nullptr);
		D3D12_VIEWPORT viewport{ 0.0f, 0.0f, static_cast<float>(sceneTarget->GetWidth()),
			static_cast<float>(sceneTarget->GetHeight()), 0.0f, 1.0f };
		D3D12_RECT scissor{ 0, 0, static_cast<LONG>(sceneTarget->GetWidth()), static_cast<LONG>(sceneTarget->GetHeight()) };
		cmd->RSSetViewports(1, &viewport);
		cmd->RSSetScissorRects(1, &scissor);
		cmd->SetGraphicsRootSignature(rootSignature_.Get());
		cmd->SetPipelineState(compositePipeline_.Get());
		cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		srvManager_->SetGraphicsRootDescriptorTable(kRootTexture0, result->GetSRVIndex());
		cmd->DrawInstanced(kFullscreenTriangleVertexCount, 1, 0, 0);
	}

	// 後に続く半透明の描画のために、深度を書き込みに戻してシーン RT と DSV を貼り直す
	dxCore_->TransitionDepthState(cmd, D3D12_RESOURCE_STATE_DEPTH_WRITE);
	const D3D12_CPU_DESCRIPTOR_HANDLE sceneRtv = sceneTarget->GetRTVHandle();
	const D3D12_CPU_DESCRIPTOR_HANDLE dsv = dxCore_->GetDsvHandle();
	cmd->OMSetRenderTargets(1, &sceneRtv, FALSE, &dsv);
}

namespace {
	/// <summary>雲の調整値のキーと変数の一覧（JsonTuning::Reader / Writer に通す）</summary>
	/// <param name="p">対象（読む時は書き換え可、書く時は const）</param>
	/// <param name="v">Reader か Writer</param>
	template <class P, class Visitor>
	void VisitCloudParams(P& p, const Visitor& v) {
		v("enabled", p.enabled);
		v("opacity", p.opacity);
		v("top", p.top); v("bottom", p.bottom); v("seaDepth", p.seaDepth); v("bottomFade", p.bottomFade);
		v("noiseFloor", p.noiseFloor);
		v("shapeScale", p.shapeScale); v("shapeWind", p.shapeWind);
		v("mokoScale", p.mokoScale); v("mokoWeight", p.mokoWeight);
		v("mokoLodBias", p.mokoLodBias); v("grazingMin", p.grazingMin); v("grazingPower", p.grazingPower);
		v("detailFadeStart", p.detailFadeStart); v("detailFadeEnd", p.detailFadeEnd); v("detailFadeLod", p.detailFadeLod);
		v("anisoEnabled", p.anisoEnabled); v("occlusionSoft", p.occlusionSoft); v("slopeClampNoise", p.slopeClampNoise); v("shapeGradLodBias", p.shapeGradLodBias);
		v("shapeLodBias", p.shapeLodBias); v("mokoInHeight", p.mokoInHeight);
		v("maskScale", p.maskScale); v("maskWind", p.maskWind);
		v("maskStrength", p.maskStrength);
		v("coverage", p.coverage); v("sharpness", p.sharpness);
		v("steps", p.steps); v("firstStep", p.firstStep); v("maxDistance", p.maxDistance); v("jitter", p.jitter);
		v("traceSlope", p.traceSlope); v("traceEpsilon", p.traceEpsilon);
		v("normalEps", p.normalEps); v("wrap", p.wrap);
		v("lightStep", p.lightStep); v("density", p.density);
		v("valley", p.valley); v("valleyPow", p.valleyPow); v("ambient", p.ambient);
		v("litColor", p.litColor);
		v("shadowColor", p.shadowColor);
		v("rimColor", p.rimColor);
		v("rimIntensity", p.rimIntensity); v("rimG", p.rimG); v("sunGlow", p.sunGlow);
		v("hazeStart", p.hazeStart); v("hazeEnd", p.hazeEnd); v("hazeMax", p.hazeMax);
		v("fadeStart", p.fadeStart); v("fadeEnd", p.fadeEnd);
		v("shaftRadius", p.shaftRadius); v("shaftWallDepth", p.shaftWallDepth);
		v("capDepth", p.capDepth); v("shaftNoiseScale", p.shaftNoiseScale);
		v("shaftWallBlend", p.shaftWallBlend); v("shaftDarkness", p.shaftDarkness); v("undersideBright", p.undersideBright);
		v("capTop", p.capTop); v("capBottom", p.capBottom); v("floorDepth", p.floorDepth);
		v("volumeZoneInner", p.volumeZoneInner); v("volumeZoneOuter", p.volumeZoneOuter); v("volumeShaftBlend", p.volumeShaftBlend); v("volumeShaftWeight", p.volumeShaftWeight);
		v("exitZoneInner", p.exitZoneInner); v("exitZoneOuter", p.exitZoneOuter);
		v("volumeSteps", p.volumeSteps); v("volumeRange", p.volumeRange);
		v("extinction", p.extinction); v("erosion", p.erosion); v("erosionScale", p.erosionScale);
		v("erosionSharp", p.erosionSharp); v("lightExtinction", p.lightExtinction);
		v("erosionWind", p.erosionWind);
		v("powder", p.powder); v("ambientStrength", p.ambientStrength); v("volumeLightStep", p.volumeLightStep);
		v("resolutionScale", p.resolutionScale);

		v.Section("volumeSea", [&p](const auto& vs) {
			vs("enabled", p.volumeSea);
			vs("temporal", p.temporal);
			vs("temporalBlend", p.temporalBlend);
			vs("shapeScale", p.volShapeScale); vs("detailScale", p.volDetailScale); vs("fluff", p.volFluff);
			vs("erosion", p.volErosion); vs("extinction", p.volExtinction);
			vs("steps", p.volSteps);
			vs("stepMin", p.volStepMin); vs("stepGrowth", p.volStepGrowth);
			vs("lightSigma", p.volLightSigma); vs("sunScale", p.volSunScale); vs("ambientScale", p.volAmbientScale);
			vs("phaseG", p.volPhaseG); vs("powder", p.volPowder); vs("macroShadow", p.volMacroShadow);
			vs("densityGain", p.volDensityGain); vs("multiScatter", p.volMultiScatter); vs("verticalStretch", p.volVerticalStretch);
			vs("skyAmbient", p.volSkyAmbient);
		});

		v.Section("heightVolume", [&p](const auto& hv) {
			hv("enabled", p.hvEnabled);
			hv("shapeScale", p.hvShapeScale); hv("detailScale", p.hvDetailScale); hv("detailWeight", p.hvDetailWeight);
			hv("relief", p.hvRelief); hv("floorSpread", p.hvFloorSpread); hv("bumpPower", p.hvBumpPower);
			hv("fluff", p.hvFluff); hv("marchDepth", p.hvMarchDepth); hv("maxMarch", p.hvMaxMarch);
			hv("steps", p.hvSteps); hv("segments", p.hvSegments);
			hv("extinction", p.hvExtinction); hv("erosion", p.hvErosion); hv("erosionScale", p.hvErosionScale);
			hv("warp", p.hvWarp); hv("warpScale", p.hvWarpScale); hv("warpRamp", p.hvWarpRamp);
			hv("lightSteps", p.hvLightSteps);
			hv("lightSigma", p.hvLightSigma); hv("powderMix", p.hvPowderMix);
			hv("aoBias", p.hvAoBias); hv("aoRange", p.hvAoRange); hv("aoDepth", p.hvAoDepth);
			hv("litColor", p.hvLitColor);
			hv("shadowColor", p.hvShadowColor);
			hv("skyAmbient", p.hvSkyAmbient);
			hv("sunScale", p.hvSunScale); hv("ambientScale", p.hvAmbientScale);
		});
	}
}

void CloudRaymarcher::LoadFromJson(const JsonValue& j)
{
	if (!j.IsObject()) {
		return;
	}
	VisitCloudParams(params_, JsonTuning::Reader(j));
	// 上面・下面が変わったら入口・出口も取り直す
	SetShaftPath(std::vector<Vector3>(shaftPoints_));
}

void CloudRaymarcher::SaveToJson(JsonValue& j) const
{
	j = JsonValue::MakeObject();
	VisitCloudParams(params_, JsonTuning::Writer(j));
}

void CloudRaymarcher::OnImGuiDebugView()
{
#ifdef _DEBUG
	static const char* kItems[] = {
		"0: 通常", "1: 法線", "2: 法線の当たり", "3: 太陽側の遮り", "4: 谷の暗さ",
		"5: 当たった距離 (25m 縞)", "6: 当たった高さ (5m 縞)", "7: 陰影の合計",
		"8: [ボリューム] 太陽側の透過率", "9: [ボリューム] 空の光だけ", "10: [ボリューム] 代表の距離 (40m 縞)" };
	ImGui::Combo("Debug View", &debugView_, kItems, IM_ARRAYSIZE(kItems));
	ImGui::TextDisabled("雲海（上から見下ろした時）だけ。1〜7 は従来の面（Volume Sea オフ）、8〜10 は雲海のボリューム用");
#endif
}

void CloudRaymarcher::OnImGui()
{
#ifdef _DEBUG
	Params& p = params_;
	ImGui::Checkbox("Enabled", &p.enabled);
	ImGui::SliderFloat("Opacity", &p.opacity, 0.0f, 1.0f);
	DrawVolumeSeaTuning();
	DrawHeightVolumeTuning();
	DrawLayerAndShapeTuning();
	DrawMarchAndLightTuning();
	DrawShaftAndVolumeTuning();
#endif
}

#ifdef _DEBUG
void CloudRaymarcher::DrawVolumeSeaTuning() {
	Params& p = params_;
	if (ImGui::TreeNodeEx("Volume Sea (sea of clouds from above)", ImGuiTreeNodeFlags_DefaultOpen)) {
		ImGui::Checkbox("Volume Sea", &p.volumeSea);
		ImGui::SameLine();
		ImGui::Checkbox("Temporal", &p.temporal);
		ImGui::SliderFloat("Temporal Blend", &p.temporalBlend, 0.02f, 1.0f);
		ImGui::DragFloat("3D Shape Scale [m]", &p.volShapeScale, 5.0f, 10.0f, 20000.0f);
		ImGui::DragFloat("3D Detail Scale [m]", &p.volDetailScale, 1.0f, 1.0f, 5000.0f);
		ImGui::DragFloat("Fluff [m]", &p.volFluff, 0.5f, 1.0f, 500.0f);
		ImGui::SliderFloat("Erosion", &p.volErosion, 0.0f, 1.0f);
		ImGui::DragFloat("Extinction [1/m]", &p.volExtinction, 0.001f, 0.0f, 2.0f, "%.4f");
		ImGui::DragFloat("Density Gain", &p.volDensityGain, 0.05f, 0.1f, 10.0f);
		ImGui::DragFloat("Vertical Stretch", &p.volVerticalStretch, 0.01f, 0.1f, 5.0f);
		ImGui::SliderInt("Vol Steps", &p.volSteps, 4, 256);
		ImGui::DragFloat("Step Min [m]", &p.volStepMin, 0.1f, 0.1f, 100.0f);
		ImGui::DragFloat("Step Growth", &p.volStepGrowth, 0.0005f, 0.0f, 0.1f, "%.4f");
		ImGui::DragFloat("Light Sigma", &p.volLightSigma, 0.01f, 0.0f, 10.0f);
		ImGui::DragFloat("Sun Scale", &p.volSunScale, 0.01f, 0.0f, 10.0f);
		ImGui::DragFloat("Ambient Scale", &p.volAmbientScale, 0.01f, 0.0f, 10.0f);
		ImGui::SliderFloat("Phase G", &p.volPhaseG, 0.0f, 0.95f);
		ImGui::SliderFloat("Powder##vol", &p.volPowder, 0.0f, 1.0f);
		ImGui::DragFloat("Macro Shadow", &p.volMacroShadow, 0.01f, 0.0f, 10.0f);
		ImGui::SliderFloat("Multi Scatter", &p.volMultiScatter, 0.0f, 1.0f);
		ImGui::ColorEdit3("Sky Ambient", &p.volSkyAmbient.x, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR);
		ImGui::TreePop();
	}
}

void CloudRaymarcher::DrawHeightVolumeTuning() {
	Params& p = params_;
	if (ImGui::TreeNodeEx("Height Volume (sea of clouds from above)")) {
		ImGui::Checkbox("HV Enabled", &p.hvEnabled);
		ImGui::SeparatorText("Shape");
		ImGui::DragFloat("HV Shape Scale [m]", &p.hvShapeScale, 10.0f, 10.0f, 50000.0f);
		ImGui::DragFloat("HV Detail Scale [m]", &p.hvDetailScale, 5.0f, 10.0f, 50000.0f);
		ImGui::SliderFloat("HV Detail Weight", &p.hvDetailWeight, 0.0f, 1.0f);
		ImGui::DragFloat("HV Relief [m]", &p.hvRelief, 1.0f, 0.0f, 500.0f);
		ImGui::DragFloat("HV Floor Spread", &p.hvFloorSpread, 0.01f, 0.0f, 2.0f);
		ImGui::DragFloat("HV Bump Power", &p.hvBumpPower, 0.01f, 0.1f, 4.0f);
		ImGui::DragFloat("HV Warp [m]", &p.hvWarp, 0.5f, 0.0f, 200.0f);
		ImGui::DragFloat("HV Warp Scale [m]", &p.hvWarpScale, 1.0f, 1.0f, 1000.0f);
		ImGui::DragFloat("HV Warp Ramp [m]", &p.hvWarpRamp, 0.5f, 0.1f, 200.0f);
		ImGui::SeparatorText("Fluff layer");
		ImGui::DragFloat("HV Fluff [m]", &p.hvFluff, 0.5f, 0.1f, 200.0f);
		ImGui::DragFloat("HV March Depth", &p.hvMarchDepth, 0.05f, 0.1f, 10.0f);
		ImGui::DragFloat("HV Max March [m]", &p.hvMaxMarch, 5.0f, 1.0f, 5000.0f);
		ImGui::SliderInt("HV Steps", &p.hvSteps, 1, 96);
		ImGui::SliderInt("HV Segments", &p.hvSegments, 1, 4);
		ImGui::DragFloat("HV Extinction", &p.hvExtinction, 0.005f, 0.0f, 2.0f);
		ImGui::DragFloat("HV Erosion", &p.hvErosion, 0.01f, 0.0f, 4.0f);
		ImGui::DragFloat("HV Erosion Scale [m]", &p.hvErosionScale, 1.0f, 0.1f, 1000.0f);
		ImGui::SeparatorText("Light");
		ImGui::DragFloat4("HV Light Steps [m]", &p.hvLightSteps.x, 0.5f, 0.0f, 1000.0f);
		ImGui::DragFloat("HV Light Sigma", &p.hvLightSigma, 0.01f, 0.0f, 10.0f);
		ImGui::SliderFloat("HV Powder Mix", &p.hvPowderMix, 0.0f, 1.0f);
		ImGui::DragFloat("HV Sun Scale", &p.hvSunScale, 0.01f, 0.0f, 4.0f);
		ImGui::DragFloat("HV Ambient Scale", &p.hvAmbientScale, 0.01f, 0.0f, 4.0f);
		ImGui::DragFloat("HV AO Bias", &p.hvAoBias, 0.1f, 0.0f, 8.0f);
		ImGui::DragFloat("HV AO Range [m]", &p.hvAoRange, 1.0f, 0.1f, 1000.0f);
		ImGui::DragFloat("HV AO Depth [m]", &p.hvAoDepth, 1.0f, 0.1f, 1000.0f);
		ImGui::ColorEdit3("HV Lit Color", &p.hvLitColor.x, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR);
		ImGui::ColorEdit3("HV Shadow Color", &p.hvShadowColor.x, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR);
		ImGui::ColorEdit3("HV Sky Ambient", &p.hvSkyAmbient.x, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR);
		ImGui::TreePop();
	}
}

void CloudRaymarcher::DrawLayerAndShapeTuning() {
	Params& p = params_;
	ImGui::Text("B' weight: %.2f  (entry %s / exit %s)", lastVolumeWeight_, hasEntry_ ? "ok" : "-", hasExit_ ? "ok" : "-");
	ImGui::SeparatorText("Layer");
	bool layerChanged = false;
	layerChanged |= ImGui::DragFloat("Top [m]", &p.top, 1.0f, -1000.0f, 5000.0f);
	layerChanged |= ImGui::DragFloat("Bottom [m]", &p.bottom, 1.0f, -1000.0f, 5000.0f);
	if (layerChanged) {
		SetShaftPath(std::vector<Vector3>(shaftPoints_));
	}
	ImGui::DragFloat("Sea Depth [m]", &p.seaDepth, 1.0f, 1.0f, 2000.0f);
	ImGui::DragFloat("Bottom Fade [m]", &p.bottomFade, 1.0f, 1.0f, 500.0f);
	ImGui::SliderFloat("Noise Floor", &p.noiseFloor, 0.0f, 0.95f);
	ImGui::SeparatorText("Shape");
	ImGui::DragFloat("Shape Scale [m]", &p.shapeScale, 10.0f, 10.0f, 50000.0f);
	ImGui::DragFloat2("Shape Wind [m/s]", &p.shapeWind.x, 0.5f, -500.0f, 500.0f);
	ImGui::DragFloat("Moko Scale [m]", &p.mokoScale, 5.0f, 10.0f, 50000.0f);
	ImGui::SliderFloat("Moko Weight", &p.mokoWeight, 0.0f, 1.0f);
	ImGui::SliderFloat("Moko Lod Bias", &p.mokoLodBias, 0.0f, 4.0f);
	ImGui::SliderFloat("Grazing Min", &p.grazingMin, 0.01f, 1.0f);
	ImGui::SliderFloat("Grazing Power", &p.grazingPower, 0.5f, 3.0f);
	ImGui::DragFloat("Detail Fade Start [m]", &p.detailFadeStart, 10.0f, 0.0f, 20000.0f);
	ImGui::DragFloat("Detail Fade End [m]", &p.detailFadeEnd, 10.0f, 0.0f, 20000.0f);
	ImGui::SliderFloat("Detail Fade Lod", &p.detailFadeLod, 0.0f, 4.0f);
	ImGui::Checkbox("Aniso Sampling", &p.anisoEnabled);
	ImGui::DragFloat("Occlusion Soft [m]", &p.occlusionSoft, 0.1f, 0.1f, 100.0f);
	ImGui::SliderFloat("Slope Clamp Noise", &p.slopeClampNoise, 0.3f, 1.0f);
	ImGui::SliderFloat("Shape Lod Bias", &p.shapeLodBias, 0.0f, 5.0f);
	ImGui::SliderFloat("Moko In Height", &p.mokoInHeight, 0.0f, 1.0f);
	ImGui::SliderFloat("Shape Grad Lod Bias", &p.shapeGradLodBias, 0.0f, 4.0f);
	ImGui::DragFloat("Mask Scale [m]", &p.maskScale, 10.0f, 10.0f, 100000.0f);
	ImGui::DragFloat2("Mask Wind [m/s]", &p.maskWind.x, 0.5f, -500.0f, 500.0f);
	ImGui::SliderFloat("Mask Strength", &p.maskStrength, 0.0f, 1.0f);
	ImGui::SliderFloat("Coverage", &p.coverage, 0.0f, 1.0f);
	ImGui::DragFloat("Sharpness", &p.sharpness, 0.05f, 0.1f, 50.0f);
}

void CloudRaymarcher::DrawMarchAndLightTuning() {
	Params& p = params_;
	ImGui::SeparatorText("March (Xenoblade)");
	ImGui::SliderInt("Steps", &p.steps, 4, 128);
	ImGui::DragFloat("Trace Slope", &p.traceSlope, 0.01f, 0.01f, 4.0f);
	ImGui::DragFloat("Trace Epsilon [m]", &p.traceEpsilon, 0.05f, 0.01f, 20.0f);
	ImGui::DragFloat("First Step [m]", &p.firstStep, 0.1f, 0.1f, 200.0f);
	ImGui::DragFloat("Max Distance [m]", &p.maxDistance, 100.0f, 100.0f, 50000.0f);
	ImGui::SliderFloat("Jitter (needs TAA)", &p.jitter, 0.0f, 1.0f);
	ImGui::SliderFloat("Resolution Scale", &p.resolutionScale, 0.125f, 1.0f);
	ImGui::SeparatorText("Light / Distance");
	ImGui::DragFloat("Normal Eps [m]", &p.normalEps, 0.5f, 0.1f, 200.0f);
	ImGui::SliderFloat("Wrap", &p.wrap, 0.0f, 1.0f);
	ImGui::DragFloat("Light Step [m]", &p.lightStep, 1.0f, 0.0f, 1000.0f);
	ImGui::DragFloat("Density", &p.density, 0.01f, 0.0f, 10.0f);
	ImGui::SliderFloat("Valley", &p.valley, 0.0f, 1.0f);
	ImGui::DragFloat("Valley Pow", &p.valleyPow, 0.01f, 0.05f, 4.0f);
	ImGui::SliderFloat("Ambient", &p.ambient, 0.0f, 1.0f);
	ImGui::ColorEdit3("Lit Color", &p.litColor.x, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR);
	ImGui::ColorEdit3("Shadow Color", &p.shadowColor.x, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR);
	ImGui::ColorEdit3("Rim Color", &p.rimColor.x, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR);
	ImGui::DragFloat("Rim Intensity", &p.rimIntensity, 0.005f, 0.0f, 2.0f);
	ImGui::SliderFloat("Rim G", &p.rimG, 0.0f, 0.95f);
	ImGui::DragFloat("Sun Glow", &p.sunGlow, 0.01f, 0.0f, 4.0f);
	ImGui::DragFloat("Haze Start [m]", &p.hazeStart, 50.0f, 0.0f, 100000.0f);
	ImGui::DragFloat("Haze End [m]", &p.hazeEnd, 50.0f, 0.0f, 100000.0f);
	ImGui::SliderFloat("Haze Max", &p.hazeMax, 0.0f, 1.0f);
	ImGui::DragFloat("Fade Start [m]", &p.fadeStart, 50.0f, 0.0f, 100000.0f);
	ImGui::DragFloat("Fade End [m]", &p.fadeEnd, 50.0f, 0.0f, 100000.0f);
}

void CloudRaymarcher::DrawShaftAndVolumeTuning() {
	Params& p = params_;
	ImGui::SeparatorText("Shaft (descent hole)");
	ImGui::Text("points %d", static_cast<int>(shaftPoints_.size()));
	ImGui::DragFloat("Shaft Radius [m]", &p.shaftRadius, 1.0f, 0.0f, 1000.0f);
	ImGui::DragFloat("Wall Depth [m]", &p.shaftWallDepth, 1.0f, 1.0f, 1000.0f);
	ImGui::DragFloat("Cap Depth [m]", &p.capDepth, 1.0f, 1.0f, 1000.0f);
	ImGui::SliderFloat("Hole Noise Scale", &p.shaftNoiseScale, 0.05f, 1.0f);
	ImGui::DragFloat("Wall Shade Blend [m]", &p.shaftWallBlend, 0.5f, 0.1f, 500.0f);
	ImGui::SliderFloat("Shaft Darkness", &p.shaftDarkness, 0.0f, 1.0f);
	ImGui::SliderFloat("Underside Bright", &p.undersideBright, 0.0f, 1.0f);
	ImGui::DragFloat("Cap Top [m]", &p.capTop, 1.0f, 0.0f, 500.0f);
	ImGui::DragFloat("Cap Bottom [m]", &p.capBottom, 1.0f, 0.0f, 500.0f);
	ImGui::DragFloat("Floor Depth [m]", &p.floorDepth, 1.0f, 1.0f, 500.0f);
	ImGui::SeparatorText("Volume (B', entry / exit)");
	ImGui::DragFloat("Zone Inner [m]", &p.volumeZoneInner, 5.0f, 0.0f, 5000.0f);
	ImGui::DragFloat("Zone Outer [m]", &p.volumeZoneOuter, 5.0f, 0.0f, 5000.0f);
	ImGui::SliderInt("Volume Steps", &p.volumeSteps, 4, 128);
	ImGui::DragFloat("Volume Range [m]", &p.volumeRange, 5.0f, 1.0f, 5000.0f);
	ImGui::DragFloat("Volume Shaft Blend [m]", &p.volumeShaftBlend, 1.0f, 1.0f, 500.0f);
	ImGui::SliderFloat("Volume Shaft Weight", &p.volumeShaftWeight, 0.0f, 1.0f);
	ImGui::DragFloat("Exit Zone Inner [m]", &p.exitZoneInner, 1.0f, 0.0f, 2000.0f);
	ImGui::DragFloat("Exit Zone Outer [m]", &p.exitZoneOuter, 1.0f, 0.0f, 2000.0f);
	ImGui::DragFloat("Extinction [1/m]", &p.extinction, 0.001f, 0.0f, 1.0f, "%.4f");
	ImGui::SliderFloat("Erosion (gap)", &p.erosion, 0.0f, 1.0f);
	ImGui::DragFloat("Erosion Sharp", &p.erosionSharp, 0.05f, 0.01f, 20.0f);
	ImGui::DragFloat("Light Extinction x", &p.lightExtinction, 0.05f, 0.0f, 20.0f);
	ImGui::DragFloat("Erosion Scale [m]", &p.erosionScale, 0.5f, 0.1f, 1000.0f);
	ImGui::DragFloat3("Erosion Wind [m/s]", &p.erosionWind.x, 0.1f, -100.0f, 100.0f);
	ImGui::DragFloat("Powder", &p.powder, 0.05f, 0.0f, 50.0f);
	ImGui::DragFloat("Ambient Strength", &p.ambientStrength, 0.01f, 0.0f, 4.0f);
	ImGui::DragFloat("Volume Light Step [m]", &p.volumeLightStep, 0.5f, 0.1f, 500.0f);
}
#endif

} // namespace ArcanaEngine
