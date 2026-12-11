#include "OutlineNormalEffect.h"
#include "DirectXCore.h"
#include "MathUtility.h"
#include <cassert>
#include <cstring>
#include <algorithm>
#include "Easing.h"

#ifdef USE_IMGUI
#include "imgui.h"
#endif

namespace ArcanaEngine {

namespace {
	// ResetParams で戻す深度の重みの既定値
	constexpr float kDefaultDepthWeight = 6.0f;
}

void OutlineNormalEffect::InitializeOutline(
	DirectXCore* dxCore,
	ID3D12RootSignature* outlineRootSignature,
	const D3D12_GRAPHICS_PIPELINE_STATE_DESC& basePsoDesc
)
{
	IDxcBlob* psBlob = dxCore->LoadShaderBlob(
		L"Resources/Shaders/PostEffect/Filters/OutlineNormal.PS.hlsl",
		L"ps_6_0"
	);
	assert(psBlob);

	D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc = basePsoDesc;
	psoDesc.pRootSignature = outlineRootSignature;
	psoDesc.PS = { psBlob->GetBufferPointer(), psBlob->GetBufferSize() };

	[[maybe_unused]] HRESULT hr = dxCore->GetDevice()->CreateGraphicsPipelineState(
		&psoDesc, IID_PPV_ARGS(&pipelineState_));
	assert(SUCCEEDED(hr));

	CreateConstantBuffer(dxCore, sizeof(OutlineNormalParamsCB));
	UpdateConstantBuffer();
}

void OutlineNormalEffect::UpdateConstantBuffer()
{
	if (!constantBufferMappedPtr_) {
		return;
	}

	OutlineNormalParamsCB cb{};
	cb.projectionInverse = projectionInverse_;
	cb.depthWeight = depthWeight_;
	cb.normalWeight = normalWeight_;
	cb.depthThreshold = depthThreshold_;
	cb.normalThreshold = normalThreshold_;
	memcpy(constantBufferMappedPtr_, &cb, sizeof(cb));
}

void OutlineNormalEffect::ShowImGui()
{
#ifdef USE_IMGUI
	ImGui::SliderFloat("Depth Weight##OutlineNormal", &depthWeight_, 0.0f, 30.0f);
	ImGui::SliderFloat("Normal Weight##OutlineNormal", &normalWeight_, 0.0f, 30.0f);
	ImGui::SliderFloat("Depth Threshold##OutlineNormal", &depthThreshold_, 0.0f, 0.5f);
	ImGui::SliderFloat("Normal Threshold##OutlineNormal", &normalThreshold_, 0.0f, 0.5f);
#endif
}

void OutlineNormalEffect::ResetParams()
{
	depthWeight_ = kDefaultDepthWeight;
	normalWeight_ = 1.0f;
	depthThreshold_ = 0.0f;
	normalThreshold_ = 0.0f;
}

void OutlineNormalEffect::SetProjectionMatrix(const Matrix4x4& projection)
{
	projectionInverse_ = Inverse(projection);
}

/// <summary>負の値を 0 に切り上げる</summary>
/// <param name="v">値</param>
/// <returns>0 以上にした値</returns>

void OutlineNormalEffect::SetDepthWeight(float v) { depthWeight_ = (std::max)(v, 0.0f); }
void OutlineNormalEffect::SetNormalWeight(float v) { normalWeight_ = (std::max)(v, 0.0f); }
void OutlineNormalEffect::SetDepthThreshold(float v) { depthThreshold_ = Easing::Clamp01(v); }
void OutlineNormalEffect::SetNormalThreshold(float v) { normalThreshold_ = Easing::Clamp01(v); }

} // namespace ArcanaEngine
