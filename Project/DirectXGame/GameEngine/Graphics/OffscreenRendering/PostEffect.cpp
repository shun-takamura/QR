#include "PostEffect.h"
#include "DirectXCore.h"
#include "SRVManager.h"
#include "RenderTexture.h"
#include <cassert>

#ifdef USE_IMGUI
#include "imgui.h"
#endif

namespace ArcanaEngine {

namespace {
	// copyRootSignature のルートパラメータの番号（テクスチャだけ）
	enum CopyRootParam : UINT {
		kCopyRootParamTexture,           // PS t0：入力（テーブル）
		kCopyRootParamCount,
	};
	// effectRootSignature のルートパラメータの番号（テクスチャ ＋ cbuffer）
	enum EffectRootParam : UINT {
		kEffectRootParamTexture,         // PS t0：入力（テーブル）
		kEffectRootParamParams,          // PS b0：エフェクトのパラメータ
		kEffectRootParamCount,
	};
	// outlineRootSignature のルートパラメータの番号
	enum OutlineRootParam : UINT {
		kOutlineRootParamColor,          // PS t0：入力の色（テーブル）
		kOutlineRootParamAux,            // PS t1：深度またはマスク（テーブル）
		kOutlineRootParamParams,         // PS b0：エフェクトのパラメータ
		kOutlineRootParamCount,
	};
	// distortionRootSignature のルートパラメータの番号
	enum DistortionRootParam : UINT {
		kDistortionRootParamColor,       // PS t0：入力の色（テーブル）
		kDistortionRootParamDistortion,  // PS t1：ゆがみ RT（テーブル）
		kDistortionRootParamDepth,       // PS t2：シーンの深度（テーブル）
		kDistortionRootParamParams,      // PS b0：エフェクトのパラメータ
		kDistortionRootParamCount,
	};
	// maskedOutlineRootSignature のルートパラメータの番号
	enum MaskedOutlineRootParam : UINT {
		kMaskedOutlineRootParamColor,    // PS t0：入力の色（テーブル）
		kMaskedOutlineRootParamDepth,    // PS t1：シーンの深度（テーブル）
		kMaskedOutlineRootParamMask,     // PS t2：ID マスク（テーブル）
		kMaskedOutlineRootParamParams,   // PS b0：エフェクトのパラメータ
		kMaskedOutlineRootParamCount,
	};
	// シェーダーのレジスタ番号
	constexpr UINT kColorTextureRegister = 0;          // t0：入力の色
	constexpr UINT kOutlineAuxTextureRegister = 1;     // t1：輪郭系の深度・マスク
	constexpr UINT kDistortionTextureRegister = 1;     // t1：ゆがみ RT
	constexpr UINT kDistortionDepthRegister = 2;       // t2：ゆがみのシーンの深度
	constexpr UINT kMaskedOutlineDepthRegister = 1;    // t1：マスク付き輪郭のシーンの深度
	constexpr UINT kMaskedOutlineMaskRegister = 2;     // t2：マスク付き輪郭の ID マスク
	constexpr UINT kParamsRegister = 0;                // b0：エフェクトのパラメータ
	constexpr UINT kLinearSamplerRegister = 0;         // s0：linear clamp
	constexpr UINT kPointSamplerRegister = 1;          // s1：point clamp（深度を補間しない）
	// linear と point の静的サンプラーの数
	constexpr int kLinearPointSamplerCount = 2;
	// クリア色の要素数（RGBA）
	constexpr int kClearColorComponentCount = 4;
	// ゆがみ RT のクリア値（RG = 0.5 がオフセット 0）
	constexpr float kDistortionNeutralOffset = 0.5f;
	// 全画面の三角形 1 枚の頂点数
	constexpr UINT kFullscreenTriangleVertexCount = 3;
	// ダメージの割合がこれ以上でグレースケールにする
	constexpr float kDamageGrayscaleThreshold = 0.9f;
}

// ===================================================================
// 初期化
// ===================================================================

void PostEffect::Initialize(DirectXCore* dxCore, SRVManager* srvManager, uint32_t width, uint32_t height,
	const float sceneClearColor[4])
{
	dxCore_ = dxCore;
	srvManager_ = srvManager;
	width_ = width;
	height_ = height;

	// ピンポンRenderTexture作成。
	// シーン RT（A/B）と captureRT_ は、指定があればアプリの背景色でクリアする
	// （未指定なら従来どおり透明黒）。intermediate の B も同じ値にしておく。
	float clearColor[kClearColorComponentCount] = { 0.0f, 0.0f, 0.0f, 0.0f };
	if (sceneClearColor) {
		clearColor[0] = sceneClearColor[0];
		clearColor[1] = sceneClearColor[1];
		clearColor[2] = sceneClearColor[2];
		clearColor[3] = sceneClearColor[3];
	}

	renderTextureA_ = std::make_unique<RenderTexture>();
	renderTextureA_->Initialize(dxCore_, srvManager_, width, height,
		DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, clearColor);

	renderTextureB_ = std::make_unique<RenderTexture>();
	renderTextureB_->Initialize(dxCore_, srvManager_, width, height,
		DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, clearColor);

	// IDマスク用 RT（uint8、0 で初期化）。MaskedGrayscale 等が参照する
	float idClear[kClearColorComponentCount] = { 0.0f, 0.0f, 0.0f, 0.0f };
	idMaskRT_ = std::make_unique<RenderTexture>();
	idMaskRT_->Initialize(dxCore_, srvManager_, width, height,
		DXGI_FORMAT_R8_UINT, idClear);

	// Distortion 用 RT。RG=0.5（オフセット0）, A=0（強度0）で初期化
	float distortionClear[kClearColorComponentCount] = { kDistortionNeutralOffset, kDistortionNeutralOffset, kDistortionNeutralOffset, 0.0f };
	distortionRT_ = std::make_unique<RenderTexture>();
	distortionRT_->Initialize(dxCore_, srvManager_, width, height,
		DXGI_FORMAT_R8G8B8A8_UNORM, distortionClear);

	// Bloom 用の発光 RT。1.0 を超える強度を保つため float、0 でクリア
	float bloomClear[kClearColorComponentCount] = { 0.0f, 0.0f, 0.0f, 0.0f };
	bloomRT_ = std::make_unique<RenderTexture>();
	bloomRT_->Initialize(dxCore_, srvManager_, width, height,
		BloomEffect::kFormat, bloomClear);

	// シーンキャプチャ RT（ディスラプター崩壊の破片用。シーン RT と同じ sRGB）
	captureRT_ = std::make_unique<RenderTexture>();
	captureRT_->Initialize(dxCore_, srvManager_, width, height,
		DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, clearColor);

	// 静止画の 1 枚（リザルトの背景など。ポストエフェクトの後の絵。最後のパスと同じ sRGB）
	stillCaptureRT_ = std::make_unique<RenderTexture>();
	stillCaptureRT_->Initialize(dxCore_, srvManager_, width, height,
		DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, clearColor);

	CreateRootSignatures();
	CreateBasePsoDesc();
	InitializeEffects();
}

void PostEffect::Resize(uint32_t width, uint32_t height)
{
	if (width == 0 || height == 0 || (width == width_ && height == height_)) {
		return;
	}
	width_ = width;
	height_ = height;
	for (RenderTexture* rt : { renderTextureA_.get(), renderTextureB_.get(), idMaskRT_.get(),
		distortionRT_.get(), bloomRT_.get(), captureRT_.get(), stillCaptureRT_.get() }) {
		if (rt) {
			rt->Resize(width, height);
		}
	}
	if (bloom_) {
		bloom_->Resize(width, height);
	}
}

// ===================================================================
// ルートシグネチャ作成
// ===================================================================

void PostEffect::CreateRootSignatures()
{
	// ----- copyRootSignature（テクスチャのみ） -----
	{
		D3D12_DESCRIPTOR_RANGE descriptorRange[1] = {};
		descriptorRange[0].BaseShaderRegister = kColorTextureRegister;
		descriptorRange[0].NumDescriptors = 1;
		descriptorRange[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		descriptorRange[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		D3D12_ROOT_PARAMETER rootParameters[kCopyRootParamCount] = {};
		rootParameters[kCopyRootParamTexture].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		rootParameters[kCopyRootParamTexture].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[kCopyRootParamTexture].DescriptorTable.pDescriptorRanges = descriptorRange;
		rootParameters[kCopyRootParamTexture].DescriptorTable.NumDescriptorRanges = 1;

		D3D12_STATIC_SAMPLER_DESC staticSamplers[1] = {};
		staticSamplers[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
		staticSamplers[0].AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		staticSamplers[0].AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		staticSamplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		staticSamplers[0].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
		staticSamplers[0].MaxLOD = D3D12_FLOAT32_MAX;
		staticSamplers[0].ShaderRegister = kLinearSamplerRegister;
		staticSamplers[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

		D3D12_ROOT_SIGNATURE_DESC desc{};
		desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
		desc.pParameters = rootParameters;
		desc.NumParameters = _countof(rootParameters);
		desc.pStaticSamplers = staticSamplers;
		desc.NumStaticSamplers = _countof(staticSamplers);

		copyRootSignature_ = DirectXCore::CreateRootSignature(dxCore_->GetDevice(), desc);
	}

	// ----- effectRootSignature（テクスチャ + cbuffer） -----
	{
		D3D12_DESCRIPTOR_RANGE descriptorRange[1] = {};
		descriptorRange[0].BaseShaderRegister = kColorTextureRegister;
		descriptorRange[0].NumDescriptors = 1;
		descriptorRange[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		descriptorRange[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		D3D12_ROOT_PARAMETER rootParameters[kEffectRootParamCount] = {};
		rootParameters[kEffectRootParamTexture].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		rootParameters[kEffectRootParamTexture].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[kEffectRootParamTexture].DescriptorTable.pDescriptorRanges = descriptorRange;
		rootParameters[kEffectRootParamTexture].DescriptorTable.NumDescriptorRanges = 1;

		rootParameters[kEffectRootParamParams].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
		rootParameters[kEffectRootParamParams].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[kEffectRootParamParams].Descriptor.ShaderRegister = kParamsRegister;
		rootParameters[kEffectRootParamParams].Descriptor.RegisterSpace = 0;

		D3D12_STATIC_SAMPLER_DESC staticSamplers[1] = {};
		staticSamplers[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
		staticSamplers[0].AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		staticSamplers[0].AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		staticSamplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		staticSamplers[0].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
		staticSamplers[0].MaxLOD = D3D12_FLOAT32_MAX;
		staticSamplers[0].ShaderRegister = kLinearSamplerRegister;
		staticSamplers[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

		D3D12_ROOT_SIGNATURE_DESC desc{};
		desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
		desc.pParameters = rootParameters;
		desc.NumParameters = _countof(rootParameters);
		desc.pStaticSamplers = staticSamplers;
		desc.NumStaticSamplers = _countof(staticSamplers);

		effectRootSignature_ = DirectXCore::CreateRootSignature(dxCore_->GetDevice(), desc);
	}

	// ----- outlineRootSignature（color t0 + depth t1 + cbuffer b0 + linear/point sampler） -----
	{
		// color t0
		D3D12_DESCRIPTOR_RANGE colorRange[1] = {};
		colorRange[0].BaseShaderRegister = kColorTextureRegister;
		colorRange[0].NumDescriptors = 1;
		colorRange[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		colorRange[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		// depth t1
		D3D12_DESCRIPTOR_RANGE depthRange[1] = {};
		depthRange[0].BaseShaderRegister = kOutlineAuxTextureRegister;
		depthRange[0].NumDescriptors = 1;
		depthRange[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		depthRange[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		D3D12_ROOT_PARAMETER rootParameters[kOutlineRootParamCount] = {};
		rootParameters[kOutlineRootParamColor].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		rootParameters[kOutlineRootParamColor].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[kOutlineRootParamColor].DescriptorTable.pDescriptorRanges = colorRange;
		rootParameters[kOutlineRootParamColor].DescriptorTable.NumDescriptorRanges = 1;

		rootParameters[kOutlineRootParamAux].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		rootParameters[kOutlineRootParamAux].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[kOutlineRootParamAux].DescriptorTable.pDescriptorRanges = depthRange;
		rootParameters[kOutlineRootParamAux].DescriptorTable.NumDescriptorRanges = 1;

		rootParameters[kOutlineRootParamParams].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
		rootParameters[kOutlineRootParamParams].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[kOutlineRootParamParams].Descriptor.ShaderRegister = kParamsRegister;
		rootParameters[kOutlineRootParamParams].Descriptor.RegisterSpace = 0;

		// linear(s0) と point(s1) を用意（Depthの補間防止用）
		D3D12_STATIC_SAMPLER_DESC staticSamplers[kLinearPointSamplerCount] = {};
		staticSamplers[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
		staticSamplers[0].AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		staticSamplers[0].AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		staticSamplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		staticSamplers[0].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
		staticSamplers[0].MaxLOD = D3D12_FLOAT32_MAX;
		staticSamplers[0].ShaderRegister = kLinearSamplerRegister;
		staticSamplers[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

		staticSamplers[1].Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
		staticSamplers[1].AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		staticSamplers[1].AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		staticSamplers[1].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		staticSamplers[1].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
		staticSamplers[1].MaxLOD = D3D12_FLOAT32_MAX;
		staticSamplers[1].ShaderRegister = kPointSamplerRegister;
		staticSamplers[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

		D3D12_ROOT_SIGNATURE_DESC desc{};
		desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
		desc.pParameters = rootParameters;
		desc.NumParameters = _countof(rootParameters);
		desc.pStaticSamplers = staticSamplers;
		desc.NumStaticSamplers = _countof(staticSamplers);

		outlineRootSignature_ = DirectXCore::CreateRootSignature(dxCore_->GetDevice(), desc);
	}

	// ----- distortionRootSignature（color t0 + distortion_ t1 + depth t2 + cbuffer b0 + linear/point sampler） -----
	{
		D3D12_DESCRIPTOR_RANGE colorRange[1] = {};
		colorRange[0].BaseShaderRegister = kColorTextureRegister;
		colorRange[0].NumDescriptors = 1;
		colorRange[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		colorRange[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		D3D12_DESCRIPTOR_RANGE distortionRange[1] = {};
		distortionRange[0].BaseShaderRegister = kDistortionTextureRegister;
		distortionRange[0].NumDescriptors = 1;
		distortionRange[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		distortionRange[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		D3D12_DESCRIPTOR_RANGE depthRange[1] = {};
		depthRange[0].BaseShaderRegister = kDistortionDepthRegister;
		depthRange[0].NumDescriptors = 1;
		depthRange[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		depthRange[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		D3D12_ROOT_PARAMETER rootParameters[kDistortionRootParamCount] = {};
		// [0] color (t0)
		rootParameters[kDistortionRootParamColor].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		rootParameters[kDistortionRootParamColor].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[kDistortionRootParamColor].DescriptorTable.pDescriptorRanges = colorRange;
		rootParameters[kDistortionRootParamColor].DescriptorTable.NumDescriptorRanges = 1;
		// [1] distortion_ (t1)
		rootParameters[kDistortionRootParamDistortion].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		rootParameters[kDistortionRootParamDistortion].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[kDistortionRootParamDistortion].DescriptorTable.pDescriptorRanges = distortionRange;
		rootParameters[kDistortionRootParamDistortion].DescriptorTable.NumDescriptorRanges = 1;
		// [2] depth (t2)
		rootParameters[kDistortionRootParamDepth].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		rootParameters[kDistortionRootParamDepth].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[kDistortionRootParamDepth].DescriptorTable.pDescriptorRanges = depthRange;
		rootParameters[kDistortionRootParamDepth].DescriptorTable.NumDescriptorRanges = 1;
		// [3] cbuffer (b0)
		rootParameters[kDistortionRootParamParams].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
		rootParameters[kDistortionRootParamParams].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[kDistortionRootParamParams].Descriptor.ShaderRegister = kParamsRegister;
		rootParameters[kDistortionRootParamParams].Descriptor.RegisterSpace = 0;

		// linear(s0) + point(s1)
		D3D12_STATIC_SAMPLER_DESC staticSamplers[kLinearPointSamplerCount] = {};
		for (int i = 0; i < kLinearPointSamplerCount; ++i) {
			staticSamplers[i].AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
			staticSamplers[i].AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
			staticSamplers[i].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
			staticSamplers[i].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
			staticSamplers[i].MaxLOD = D3D12_FLOAT32_MAX;
			staticSamplers[i].ShaderRegister = i;
			staticSamplers[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		}
		staticSamplers[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
		staticSamplers[1].Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;

		D3D12_ROOT_SIGNATURE_DESC desc{};
		desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
		desc.pParameters = rootParameters;
		desc.NumParameters = _countof(rootParameters);
		desc.pStaticSamplers = staticSamplers;
		desc.NumStaticSamplers = _countof(staticSamplers);

		distortionRootSignature_ = DirectXCore::CreateRootSignature(dxCore_->GetDevice(), desc);
	}

	// ----- maskedOutlineRootSignature（color t0 + depth t1 + idMask t2 + cbuffer b0 + linear/point sampler） -----
	{
		D3D12_DESCRIPTOR_RANGE colorRange[1] = {};
		colorRange[0].BaseShaderRegister = kColorTextureRegister;
		colorRange[0].NumDescriptors = 1;
		colorRange[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		colorRange[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		D3D12_DESCRIPTOR_RANGE depthRange[1] = {};
		depthRange[0].BaseShaderRegister = kMaskedOutlineDepthRegister;
		depthRange[0].NumDescriptors = 1;
		depthRange[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		depthRange[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		D3D12_DESCRIPTOR_RANGE maskRange[1] = {};
		maskRange[0].BaseShaderRegister = kMaskedOutlineMaskRegister;
		maskRange[0].NumDescriptors = 1;
		maskRange[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		maskRange[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		D3D12_ROOT_PARAMETER rootParameters[kMaskedOutlineRootParamCount] = {};
		rootParameters[kMaskedOutlineRootParamColor].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		rootParameters[kMaskedOutlineRootParamColor].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[kMaskedOutlineRootParamColor].DescriptorTable.pDescriptorRanges = colorRange;
		rootParameters[kMaskedOutlineRootParamColor].DescriptorTable.NumDescriptorRanges = 1;

		rootParameters[kMaskedOutlineRootParamDepth].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		rootParameters[kMaskedOutlineRootParamDepth].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[kMaskedOutlineRootParamDepth].DescriptorTable.pDescriptorRanges = depthRange;
		rootParameters[kMaskedOutlineRootParamDepth].DescriptorTable.NumDescriptorRanges = 1;

		rootParameters[kMaskedOutlineRootParamMask].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		rootParameters[kMaskedOutlineRootParamMask].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[kMaskedOutlineRootParamMask].DescriptorTable.pDescriptorRanges = maskRange;
		rootParameters[kMaskedOutlineRootParamMask].DescriptorTable.NumDescriptorRanges = 1;

		rootParameters[kMaskedOutlineRootParamParams].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
		rootParameters[kMaskedOutlineRootParamParams].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[kMaskedOutlineRootParamParams].Descriptor.ShaderRegister = kParamsRegister;
		rootParameters[kMaskedOutlineRootParamParams].Descriptor.RegisterSpace = 0;

		D3D12_STATIC_SAMPLER_DESC staticSamplers[kLinearPointSamplerCount] = {};
		for (int i = 0; i < kLinearPointSamplerCount; ++i) {
			staticSamplers[i].AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
			staticSamplers[i].AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
			staticSamplers[i].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
			staticSamplers[i].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
			staticSamplers[i].MaxLOD = D3D12_FLOAT32_MAX;
			staticSamplers[i].ShaderRegister = i;
			staticSamplers[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		}
		staticSamplers[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
		staticSamplers[1].Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;

		D3D12_ROOT_SIGNATURE_DESC desc{};
		desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
		desc.pParameters = rootParameters;
		desc.NumParameters = _countof(rootParameters);
		desc.pStaticSamplers = staticSamplers;
		desc.NumStaticSamplers = _countof(staticSamplers);

		maskedOutlineRootSignature_ = DirectXCore::CreateRootSignature(dxCore_->GetDevice(), desc);
	}
}

// ===================================================================
// 共通PSO設定の作成
// ===================================================================

void PostEffect::CreateBasePsoDesc()
{
	basePsoDesc_ = {};
	basePsoDesc_.InputLayout.pInputElementDescs = nullptr;
	basePsoDesc_.InputLayout.NumElements = 0;

	D3D12_BLEND_DESC blendDesc{};
	blendDesc.AlphaToCoverageEnable = FALSE;
	blendDesc.IndependentBlendEnable = FALSE;
	blendDesc.RenderTarget[0].BlendEnable = FALSE;
	blendDesc.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
	basePsoDesc_.BlendState = blendDesc;

	D3D12_RASTERIZER_DESC rasterizerDesc{};
	rasterizerDesc.FillMode = D3D12_FILL_MODE_SOLID;
	rasterizerDesc.CullMode = D3D12_CULL_MODE_NONE;
	rasterizerDesc.FrontCounterClockwise = FALSE;
	rasterizerDesc.DepthClipEnable = TRUE;
	basePsoDesc_.RasterizerState = rasterizerDesc;

	D3D12_DEPTH_STENCIL_DESC depthStencilDesc{};
	depthStencilDesc.DepthEnable = FALSE;
	depthStencilDesc.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
	depthStencilDesc.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
	basePsoDesc_.DepthStencilState = depthStencilDesc;

	basePsoDesc_.SampleMask = UINT_MAX;
	basePsoDesc_.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	basePsoDesc_.NumRenderTargets = 1;
	basePsoDesc_.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
	basePsoDesc_.DSVFormat = DXGI_FORMAT_UNKNOWN;
	basePsoDesc_.SampleDesc.Count = 1;

	// 頂点シェーダー（エフェクト共通）
	IDxcBlob* vsBlob = dxCore_->LoadShaderBlob(L"Resources/Shaders/PostEffect/Common/PostProcess.VS.hlsl", L"vs_6_0");
	assert(vsBlob);
	basePsoDesc_.VS = { vsBlob->GetBufferPointer(), vsBlob->GetBufferSize() };

	// コピー用パイプライン
	{
		IDxcBlob* copyVsBlob = dxCore_->LoadShaderBlob(L"Resources/Shaders/PostEffect/Common/CopyImage.VS.hlsl", L"vs_6_0");
		assert(copyVsBlob);
		IDxcBlob* copyPsBlob = dxCore_->LoadShaderBlob(L"Resources/Shaders/PostEffect/Common/CopyImage.PS.hlsl", L"ps_6_0");
		assert(copyPsBlob);

		D3D12_GRAPHICS_PIPELINE_STATE_DESC copyPsoDesc = basePsoDesc_;
		copyPsoDesc.pRootSignature = copyRootSignature_.Get();
		copyPsoDesc.VS = { copyVsBlob->GetBufferPointer(), copyVsBlob->GetBufferSize() };
		copyPsoDesc.PS = { copyPsBlob->GetBufferPointer(), copyPsBlob->GetBufferSize() };

		[[maybe_unused]] HRESULT hr = dxCore_->GetDevice()->CreateGraphicsPipelineState(&copyPsoDesc, IID_PPV_ARGS(&copyPipelineState_));
		assert(SUCCEEDED(hr));
	}
}

// ===================================================================
// エフェクト初期化
// ===================================================================

void PostEffect::InitializeEffects()
{
	// エフェクトを作成して登録するラムダ
	auto registerEffect = [&](std::unique_ptr<BaseFilterEffect> effect) -> BaseFilterEffect*
		{
			effect->Initialize(dxCore_, copyRootSignature_.Get(), effectRootSignature_.Get(), basePsoDesc_);
			BaseFilterEffect* ptr = effect.get();
			effectOrder_.push_back(ptr);
			effectOwners_.push_back(std::move(effect));
			return ptr;
		};

	// ----- 各エフェクトを登録 -----
	grayscale_ = static_cast<GrayscaleEffect*>(registerEffect(std::make_unique<GrayscaleEffect>()));
	gaussian_ = static_cast<GaussianEffect*>(registerEffect(std::make_unique<GaussianEffect>()));
	sepia_ = static_cast<SepiaEffect*>(registerEffect(std::make_unique<SepiaEffect>()));
	// 画面の水滴はビネットより前（水滴もふちで暗くなるように）。ブルームはこの後でチェーンの先頭に入る
	screenDroplet_ = static_cast<ScreenDropletEffect*>(registerEffect(std::make_unique<ScreenDropletEffect>()));
	vignette_ = static_cast<VignetteEffect*>(registerEffect(std::make_unique<VignetteEffect>()));
	smoothing_ = static_cast<SmoothingEffect*>(registerEffect(std::make_unique<SmoothingEffect>()));
	// RadialBlur は深度のマスクを読むので outline 用 RootSignature（並び順はここのまま）
	{
		auto rb = std::make_unique<RadialBlurEffect>();
		rb->InitializeDepth(dxCore_, outlineRootSignature_.Get(), basePsoDesc_);
		radialBlur_ = rb.get();
		effectOrder_.push_back(radialBlur_);
		effectOwners_.push_back(std::move(rb));
	}
	colorInvert_ = static_cast<ColorInvertEffect*>(registerEffect(std::make_unique<ColorInvertEffect>()));
	precisionBlur_ = static_cast<PrecisionBlurEffect*>(registerEffect(std::make_unique<PrecisionBlurEffect>()));

	// ----- Outline系エフェクトの登録（outline用RootSignatureで初期化） -----
	{
		auto depthEffect = std::make_unique<OutlineDepthEffect>();
		depthEffect->InitializeOutline(dxCore_, outlineRootSignature_.Get(), basePsoDesc_);
		outlineDepth_ = depthEffect.get();
		effectOrder_.push_back(outlineDepth_);
		effectOwners_.push_back(std::move(depthEffect));
	}
	{
		auto normalEffect = std::make_unique<OutlineNormalEffect>();
		normalEffect->InitializeOutline(dxCore_, outlineRootSignature_.Get(), basePsoDesc_);
		outlineNormal_ = normalEffect.get();
		effectOrder_.push_back(outlineNormal_);
		effectOwners_.push_back(std::move(normalEffect));
	}

	// ----- Dissolve（マスクテクスチャを使う、outline用RootSignatureを共用） -----
	{
		auto dissolveEffect = std::make_unique<DissolveEffect>();
		dissolveEffect->InitializeMasked(dxCore_, outlineRootSignature_.Get(), basePsoDesc_);
		dissolve_ = dissolveEffect.get();
		effectOrder_.push_back(dissolve_);
		effectOwners_.push_back(std::move(dissolveEffect));
	}

	// ----- MaskedGrayscale（idMaskRT_ を t1 に参照）-----
	{
		auto mg = std::make_unique<MaskedGrayscaleEffect>();
		mg->InitializeMasked(dxCore_, outlineRootSignature_.Get(), basePsoDesc_, idMaskRT_.get());
		maskedGrayscale_ = mg.get();
		effectOrder_.push_back(maskedGrayscale_);
		effectOwners_.push_back(std::move(mg));
	}

	// ----- MaskedOutline（scene depth を t1、idMaskRT_ を t2 に参照、専用 RS）-----
	{
		auto mo = std::make_unique<MaskedOutlineEffect>();
		mo->InitializeMaskedOutline(dxCore_, maskedOutlineRootSignature_.Get(), basePsoDesc_, idMaskRT_.get());
		maskedOutline_ = mo.get();
		effectOrder_.push_back(maskedOutline_);
		effectOwners_.push_back(std::move(mo));
	}

	// ----- LightShaft（idMaskRT_ を t1 に参照。idMask が targetId の物を光源にした放射状の光の筋）-----
	{
		auto ls = std::make_unique<LightShaftEffect>();
		ls->InitializeMasked(dxCore_, outlineRootSignature_.Get(), basePsoDesc_, idMaskRT_.get());
		lightShaft_ = ls.get();
		effectOrder_.push_back(lightShaft_);
		effectOwners_.push_back(std::move(ls));
	}

	// ----- Glitch（idMaskRT_ を t1 に参照。マスクの中だけ・外だけにも掛けられる）-----
	{
		auto ge = std::make_unique<GlitchEffect>();
		ge->InitializeMasked(dxCore_, outlineRootSignature_.Get(), basePsoDesc_, idMaskRT_.get());
		glitch_ = ge.get();
		effectOrder_.push_back(glitch_);
		effectOwners_.push_back(std::move(ge));
	}

	// ----- Distortion（distortionRT_ を t1 に、scene depth を t2 に参照）-----
	// 専用 RS を使う（color t0 + distortion_ t1 + depth t2 + cbuffer b0）
	// per-instance の歪み強度を使う設計のため、グローバルストレングスは 1 で固定。
	// 有効/無効は毎フレーム Game.cpp / EffectEditor から EffectManager の状態で自動切替する。
	{
		auto de = std::make_unique<DistortionEffect>();
		de->InitializeMasked(dxCore_, distortionRootSignature_.Get(), basePsoDesc_, distortionRT_.get());
		de->SetStrength(1.0f);
		de->SetEnabled(false); // 既定は OFF、毎フレーム自動切替
		distortion_ = de.get();
		effectOrder_.push_back(distortion_);
		effectOwners_.push_back(std::move(de));
	}

	// ----- Monochrome（scene depth を t1 に参照、outline 用 RootSignature を共用）-----
	// 歪みと光（Bloom）も白黒にするため、その後ろに置く
	{
		auto mono = std::make_unique<MonochromeEffect>();
		mono->InitializeDepth(dxCore_, outlineRootSignature_.Get(), basePsoDesc_);
		monochrome_ = mono.get();
		effectOrder_.push_back(monochrome_);
		effectOwners_.push_back(std::move(mono));
	}

	// ----- Bloom（bloomRT_ を縮小＋ぼかししてシーンに加算。専用 RS）-----
	// 有効/無効は毎フレーム Game.cpp / EffectEditor から EffectManager の状態で自動切替する。
	// 光をグレースケール等の色調整にも通すため、チェーンの先頭に置く。
	{
		auto be = std::make_unique<BloomEffect>();
		be->InitializeBloom(dxCore_, srvManager_, basePsoDesc_, width_, height_);
		be->SetEnabled(false);
		bloom_ = be.get();
		effectOrder_.insert(effectOrder_.begin(), bloom_);
		effectOwners_.push_back(std::move(be));
	}
}

// ===================================================================
// ID Pass の開始/終了
// ===================================================================

void PostEffect::BeginIdPass(ID3D12GraphicsCommandList* commandList)
{
	if (!idMaskRT_) {
		return;
	}
	// 0 でクリアして開始
	const float clear[kClearColorComponentCount] = { 0.0f, 0.0f, 0.0f, 0.0f };
	idMaskRT_->BeginRender(commandList);
	// BeginRender 内で ClearRenderTargetView は init 時の clear color で行われるはず
	// 念のため明示クリア（カラー指定でゼロにする）
	auto rtv = idMaskRT_->GetRTVHandle();
	commandList->ClearRenderTargetView(rtv, clear, 0, nullptr);
}

void PostEffect::EndIdPass(ID3D12GraphicsCommandList* commandList)
{
	if (!idMaskRT_) {
		return;
	}
	idMaskRT_->EndRender(commandList);
}

// ===================================================================
// Distortion Pass の開始/終了
// ===================================================================

void PostEffect::BeginDistortionPass(ID3D12GraphicsCommandList* commandList)
{
	if (!distortionRT_) {
		return;
	}
	// (0.5, 0.5, 0.5, 0) でクリア（オフセット0・強度0）
	const float clear[kClearColorComponentCount] = { kDistortionNeutralOffset, kDistortionNeutralOffset, kDistortionNeutralOffset, 0.0f };
	distortionRT_->BeginRender(commandList);
	auto rtv = distortionRT_->GetRTVHandle();
	commandList->ClearRenderTargetView(rtv, clear, 0, nullptr);
}

void PostEffect::EndDistortionPass(ID3D12GraphicsCommandList* commandList)
{
	if (!distortionRT_) {
		return;
	}
	distortionRT_->EndRender(commandList);
}

// ===================================================================
// Bloom Pass の開始/終了
// ===================================================================

void PostEffect::BeginBloomPass(ID3D12GraphicsCommandList* commandList, D3D12_CPU_DESCRIPTOR_HANDLE* dsvHandle)
{
	if (!bloomRT_) {
		return;
	}
	bloomRT_->BeginRender(commandList, dsvHandle); // 初期化時のクリア色（0）でクリアされる
}

void PostEffect::EndBloomPass(ID3D12GraphicsCommandList* commandList)
{
	if (!bloomRT_) {
		return;
	}
	bloomRT_->EndRender(commandList);
}

void PostEffect::RunDistortionForPreview(ID3D12GraphicsCommandList* commandList,
	uint32_t colorSrvIndex, uint32_t distortionSrvIndex)
{
	if (!distortion_) {
		return;
	}

	// strength を最新化
	distortion_->UpdateConstantBuffer();

	// distortion_ 専用 RS：t0=color / t1=distortion_ / t2=depth / b0=cbuffer
	commandList->SetGraphicsRootSignature(distortionRootSignature_.Get());
	commandList->SetPipelineState(distortion_->GetPipelineState());
	srvManager_->SetGraphicsRootDescriptorTable(kDistortionRootParamColor, colorSrvIndex);
	srvManager_->SetGraphicsRootDescriptorTable(kDistortionRootParamDistortion, distortionSrvIndex);
	srvManager_->SetGraphicsRootDescriptorTable(kDistortionRootParamDepth, dxCore_->GetDepthSRVIndex());
	commandList->SetGraphicsRootConstantBufferView(kDistortionRootParamParams, distortion_->GetConstantBufferGPUAddress());

	commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	commandList->DrawInstanced(kFullscreenTriangleVertexCount, 1, 0, 0);
}

// ===================================================================
// シーンキャプチャ（ディスラプター崩壊の破片用）
// ===================================================================

uint32_t PostEffect::GetCaptureSRVIndex() const
{
	return captureRT_ ? captureRT_->GetSRVIndex() : 0u;
}

bool PostEffect::ConsumeStillCaptureDone()
{
	if (!stillCaptureDone_) {
		return false;
	}
	stillCaptureDone_ = false;
	return true;
}

void PostEffect::CaptureScene(ID3D12GraphicsCommandList* commandList)
{
	if (!captureRT_ || !renderTextureA_) {
		return;
	}

	// renderTextureA_ は現在 RENDER_TARGET。コピー元にするため SRV に遷移する。
	ID3D12Resource* sceneRes = renderTextureA_->GetResource();
	D3D12_RESOURCE_BARRIER toSrv{};
	toSrv.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	toSrv.Transition.pResource = sceneRes;
	toSrv.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
	toSrv.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	toSrv.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
	commandList->ResourceBarrier(1, &toSrv);

	// captureRT_ を RT にして全画面コピー（既存の copy パイプライン流用）
	captureRT_->BeginRender(commandList);
	srvManager_->PreDraw();
	DrawCopy(commandList, renderTextureA_.get());
	captureRT_->EndRender(commandList); // capture -> PIXEL_SHADER_RESOURCE

	// renderTextureA_ を RENDER_TARGET に戻す
	D3D12_RESOURCE_BARRIER toRt = toSrv;
	toRt.Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	toRt.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
	commandList->ResourceBarrier(1, &toRt);

	// シーン RTV + 深度 + ビューポート/シザーを復帰（以降のシーン描画が継続できるように）
	auto rtv = renderTextureA_->GetRTVHandle();
	auto dsv = dxCore_->GetDsvHandle();
	commandList->OMSetRenderTargets(1, &rtv, false, &dsv);
	D3D12_VIEWPORT vp{ 0.0f, 0.0f, static_cast<float>(width_), static_cast<float>(height_), 0.0f, 1.0f };
	D3D12_RECT sc{ 0, 0, static_cast<LONG>(width_), static_cast<LONG>(height_) };
	commandList->RSSetViewports(1, &vp);
	commandList->RSSetScissorRects(1, &sc);
}

// ===================================================================
// シーン描画開始/終了
// ===================================================================

void PostEffect::BeginSceneRender(ID3D12GraphicsCommandList* commandList, D3D12_CPU_DESCRIPTOR_HANDLE* dsvHandle)
{
	renderTextureA_->BeginRender(commandList, dsvHandle);
}

void PostEffect::EndSceneRender(ID3D12GraphicsCommandList* commandList)
{
	renderTextureA_->EndRender(commandList);
}

// ===================================================================
// マルチパス描画
// ===================================================================

void PostEffect::Draw(ID3D12GraphicsCommandList* commandList, RenderTexture* outputTarget)
{
	// 最終出力先がViewport用RTか、Swapchainかで分岐するためのヘルパ
	const bool useOutputTarget = (outputTarget != nullptr);

	// 最終出力RTVをセットする処理（Swapchain or 指定された RenderTexture）
	auto bindFinalOutputRTV = [&]() {
		if (useOutputTarget) {
			outputTarget->BeginRender(commandList);
		} else {
			dxCore_->RestoreSwapchainRenderTarget(commandList);
		}
		srvManager_->PreDraw();
	};

	// 静止画を撮るフレームは、最後のパスを stillCaptureRT_ に書いてから最終出力へコピーする
	const bool stillCapture = stillCaptureRequested_ && stillCaptureRT_;
	stillCaptureRequested_ = false;
	auto bindLastPassRTV = [&]() {
		if (stillCapture) {
			stillCaptureRT_->BeginRender(commandList);
			srvManager_->PreDraw();
		} else {
			bindFinalOutputRTV();
		}
	};

	// ONになっているエフェクトを集める
	std::vector<BaseFilterEffect*> activeEffects;
	bool needsDepth = false;
	for (auto* effect : effectOrder_) {
		if (effect->IsEnabled()) {
			activeEffects.push_back(effect);
			if (effect->NeedsDepth()) {
				needsDepth = true;
			}
		}
	}

	// depth参照系がONなら、depthをShaderResource状態に遷移する
	if (needsDepth) {
		dxCore_->TransitionDepthState(commandList, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
	}

	// Bloom の縮小＋ぼかしはチェーンの前に済ませる（RTV を切り替えるので、Swapchain 出力なら戻す）
	if (bloom_ && bloom_->IsEnabled()) {
		bloom_->Prepare(commandList, bloomRT_->GetSRVIndex(), bloomRT_->GetWidth(), bloomRT_->GetHeight());
		if (!useOutputTarget) {
			dxCore_->RestoreSwapchainRenderTarget(commandList);
			srvManager_->PreDraw();
		}
	}

	// 全エフェクトOFF → コピーだけ
	if (activeEffects.empty()) {
		// outputTarget が指定されている場合は、ここで RTV を切り替えてから描画する
		// （Swapchain出力時は呼び出し側で BeginDraw 済みなので RTV はセット済み）
		if (useOutputTarget || stillCapture) {
			bindLastPassRTV();
		}
		DrawCopy(commandList, renderTextureA_.get());
	}
	// 1つだけ → 直接Swapchainに描画
	else if (activeEffects.size() == 1) {
		if (useOutputTarget || stillCapture) {
			bindLastPassRTV();
		}
		DrawEffect(commandList, activeEffects[0], renderTextureA_.get());
	}
	else {
		// 複数エフェクトのピンポン描画
		RenderTexture* currentInput = renderTextureA_.get();
		RenderTexture* currentOutput = renderTextureB_.get();

		for (size_t i = 0; i < activeEffects.size(); ++i) {
			bool isLast = (i == activeEffects.size() - 1);

			if (isLast) {
				// 最後のパス: 最終出力RTV（Swapchain or outputTarget。撮るフレームは stillCaptureRT_）にセットして描画
				bindLastPassRTV();
				DrawEffect(commandList, activeEffects[i], currentInput);
			}
			else {
				// 中間パス: currentOutputに描画
				currentOutput->BeginRender(commandList);
				srvManager_->PreDraw();
				DrawEffect(commandList, activeEffects[i], currentInput);
				currentOutput->EndRender(commandList);

				// 入力と出力を入れ替え
				RenderTexture* temp = currentInput;
				currentInput = currentOutput;
				currentOutput = temp;
			}
		}
	}

	// 撮った絵を SRV に戻して、最終出力へそのままコピーする（画面の見た目は撮らないフレームと同じ）
	if (stillCapture) {
		stillCaptureRT_->EndRender(commandList);
		bindFinalOutputRTV();
		DrawCopy(commandList, stillCaptureRT_.get());
		stillCaptureDone_ = true;
	}

	// outputTarget を使った場合は、PIXEL_SHADER_RESOURCE 状態に戻して
	// ImGui::Image でSRVとして読めるようにする
	if (useOutputTarget) {
		outputTarget->EndRender(commandList);
	}

	// depthを次フレームのために書き込み可能状態に戻す
	if (needsDepth) {
		dxCore_->TransitionDepthState(commandList, D3D12_RESOURCE_STATE_DEPTH_WRITE);
	}
}

// ===================================================================
// 1エフェクト分の描画
// ===================================================================

void PostEffect::DrawEffect(ID3D12GraphicsCommandList* commandList, BaseFilterEffect* effect, RenderTexture* input)
{
	if (effect->NeedsCBuffer()) {
		effect->UpdateConstantBuffer();
	}

	if (effect == bloom_) {
		// Bloom: scene t0 + 縮小段 t1..t4 + ルート定数 b0（専用 RS、描画まで BloomEffect が行う）
		bloom_->Composite(commandList, input->GetSRVIndex());
		return;
	}

	if (effect == distortion_) {
		// Distortion: color t0, distortion_ t1, depth t2, cbuffer b0（専用 RS）
		commandList->SetGraphicsRootSignature(distortionRootSignature_.Get());
		commandList->SetPipelineState(effect->GetPipelineState());
		srvManager_->SetGraphicsRootDescriptorTable(kDistortionRootParamColor, input->GetSRVIndex());
		srvManager_->SetGraphicsRootDescriptorTable(kDistortionRootParamDistortion, effect->GetMaskTextureSRVIndex());
		srvManager_->SetGraphicsRootDescriptorTable(kDistortionRootParamDepth, dxCore_->GetDepthSRVIndex());
		commandList->SetGraphicsRootConstantBufferView(kDistortionRootParamParams, effect->GetConstantBufferGPUAddress());
	}
	else if (effect == maskedOutline_) {
		// MaskedOutline: color t0, scene depth t1, idMask t2, cbuffer b0（専用 RS）
		commandList->SetGraphicsRootSignature(maskedOutlineRootSignature_.Get());
		commandList->SetPipelineState(effect->GetPipelineState());
		srvManager_->SetGraphicsRootDescriptorTable(kMaskedOutlineRootParamColor, input->GetSRVIndex());
		srvManager_->SetGraphicsRootDescriptorTable(kMaskedOutlineRootParamDepth, dxCore_->GetDepthSRVIndex());
		srvManager_->SetGraphicsRootDescriptorTable(kMaskedOutlineRootParamMask, effect->GetMaskTextureSRVIndex());
		commandList->SetGraphicsRootConstantBufferView(kMaskedOutlineRootParamParams, effect->GetConstantBufferGPUAddress());
	}
	else if (effect->NeedsDepth() || effect->NeedsMaskTexture()) {
		// Outline系/Dissolve系: color t0, aux t1, cbuffer b0
		uint32_t auxSrvIndex = effect->NeedsDepth()
			? dxCore_->GetDepthSRVIndex()
			: effect->GetMaskTextureSRVIndex();

		commandList->SetGraphicsRootSignature(outlineRootSignature_.Get());
		commandList->SetPipelineState(effect->GetPipelineState());
		srvManager_->SetGraphicsRootDescriptorTable(kOutlineRootParamColor, input->GetSRVIndex());
		srvManager_->SetGraphicsRootDescriptorTable(kOutlineRootParamAux, auxSrvIndex);
		commandList->SetGraphicsRootConstantBufferView(kOutlineRootParamParams, effect->GetConstantBufferGPUAddress());
	}
	else {
		ID3D12RootSignature* rootSig = effect->NeedsCBuffer() ? effectRootSignature_.Get() : copyRootSignature_.Get();
		commandList->SetGraphicsRootSignature(rootSig);
		commandList->SetPipelineState(effect->GetPipelineState());
		srvManager_->SetGraphicsRootDescriptorTable(kEffectRootParamTexture, input->GetSRVIndex());

		if (effect->NeedsCBuffer()) {
			commandList->SetGraphicsRootConstantBufferView(kEffectRootParamParams, effect->GetConstantBufferGPUAddress());
		}
	}

	commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	commandList->DrawInstanced(kFullscreenTriangleVertexCount, 1, 0, 0);
}

// ===================================================================
// コピー描画
// ===================================================================

void PostEffect::DrawCopy(ID3D12GraphicsCommandList* commandList, RenderTexture* input)
{
	commandList->SetGraphicsRootSignature(copyRootSignature_.Get());
	commandList->SetPipelineState(copyPipelineState_.Get());
	srvManager_->SetGraphicsRootDescriptorTable(kCopyRootParamTexture, input->GetSRVIndex());
	commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	commandList->DrawInstanced(kFullscreenTriangleVertexCount, 1, 0, 0);
}

// ===================================================================
// エフェクト順序設定
// ===================================================================

void PostEffect::SetEffectOrder(const std::vector<std::string>& order)
{
	std::vector<BaseFilterEffect*> reordered;
	reordered.reserve(effectOrder_.size());

	// 指定された順番のエフェクトを先に追加
	for (const auto& name : order) {
		for (auto* effect : effectOrder_) {
			if (effect->GetName() == name) {
				reordered.push_back(effect);
				break;
			}
		}
	}

	// orderに含まれなかったエフェクトを末尾に追加
	for (auto* effect : effectOrder_) {
		bool found = false;
		for (auto* e : reordered) {
			if (e == effect) { found = true; break; }
		}
		if (!found) {
			reordered.push_back(effect);
		}
	}

	effectOrder_ = std::move(reordered);
}

// ===================================================================
// リセット
// ===================================================================

void PostEffect::ResetEffects()
{
	for (auto* effect : effectOrder_) {
		effect->SetEnabled(false);
		effect->ResetParams();
	}
}

// ===================================================================
// 射影行列を全Outline系エフェクトに伝播
// ===================================================================

void PostEffect::Update(float deltaTime)
{
	if (monochrome_) {
		monochrome_->Update(deltaTime);
	}
}

void PostEffect::SetProjectionMatrix(const Matrix4x4& projection)
{
	for (auto& effect : effectOwners_) {
		if (effect->NeedsDepth()) {
			effect->SetProjectionMatrix(projection);
		}
	}
}

// ===================================================================
// ダメージ演出
// ===================================================================

void PostEffect::ApplyDamageEffect(float damageRatio)
{
	damageRatio = std::clamp(damageRatio, 0.0f, 1.0f);

	// グレースケール
	if (damageRatio >= kDamageGrayscaleThreshold) {
		grayscale_->SetEnabled(true);
	}
	else {
		grayscale_->SetEnabled(false);
	}
}

// ===================================================================
// ImGui
// ===================================================================

void PostEffect::ShowImGui()
{
#ifdef USE_IMGUI
	ImGui::Text("Drag to reorder, check to enable");
	ImGui::Separator();

	int moveFrom = -1;
	int moveTo = -1;

	for (int i = 0; i < static_cast<int>(effectOrder_.size()); ++i) {
		auto* effect = effectOrder_[i];

		// Distortion / Bloom はエフェクト連動の自動制御なので、ON/OFF はユーザー操作の対象外。
		// ImGui リストからは除外する（Bloom のパラメータは下に別枠で出す）。
		if (effect == distortion_ || effect == bloom_) {
			continue;
		}

		ImGui::PushID(i);

		// ON/OFFチェックボックス
		bool enabled = effect->IsEnabled();
		if (ImGui::Checkbox(effect->GetName().c_str(), &enabled)) {
			effect->SetEnabled(enabled);
		}

		// ドラッグで順番入れ替え
		if (ImGui::IsItemActive() && !ImGui::IsItemHovered()) {
			int next = i + (ImGui::GetMouseDragDelta(0).y < 0.0f ? -1 : 1);
			if (next >= 0 && next < static_cast<int>(effectOrder_.size())) {
				moveFrom = i;
				moveTo = next;
				ImGui::ResetMouseDragDelta();
			}
		}

		// パラメータ表示（ONの時だけ）
		if (effect->IsEnabled()) {
			ImGui::Indent();
			effect->ShowImGui();
			ImGui::Unindent();
		}

		ImGui::PopID();
	}

	// 順番入れ替え実行
	if (moveFrom >= 0 && moveTo >= 0) {
		std::swap(effectOrder_[moveFrom], effectOrder_[moveTo]);
	}

	if (bloom_) {
		ImGui::SeparatorText("Bloom (エフェクト連動で自動 ON)");
		ImGui::PushID("Bloom");
		bloom_->ShowImGui();
		ImGui::PopID();
	}

	ImGui::Separator();
	if (ImGui::Button("Reset All")) {
		ResetEffects();
	}
#endif
}

// ===================================================================
// 終了処理
// ===================================================================

void PostEffect::Finalize()
{
	for (auto& effect : effectOwners_) {
		effect->Finalize();
	}
	effectOrder_.clear();
	effectOwners_.clear();

	copyRootSignature_.Reset();
	effectRootSignature_.Reset();
	outlineRootSignature_.Reset();
	distortionRootSignature_.Reset();
	maskedOutlineRootSignature_.Reset();
	copyPipelineState_.Reset();

	if (renderTextureA_) {
		renderTextureA_->Finalize();
	}
	if (renderTextureB_) {
		renderTextureB_->Finalize();
	}
	if (idMaskRT_) {
		idMaskRT_->Finalize();
	}
	if (distortionRT_) {
		distortionRT_->Finalize();
	}
	if (bloomRT_) {
		bloomRT_->Finalize();
	}
	if (captureRT_) {
		captureRT_->Finalize();
	}
	if (stillCaptureRT_) {
		stillCaptureRT_->Finalize();
	}
}

} // namespace ArcanaEngine
