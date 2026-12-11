#include "DissolveEffect.h"
#include "DirectXCore.h"
#include "TextureManager.h"
#include <cassert>
#include <cstring>

#ifdef USE_IMGUI
#include "imgui.h"
#endif

namespace ArcanaEngine {

namespace {
	// ResetParams で戻す既定値（境目の幅・境目の色の G / B（R は 1）・ノイズの細かさ）
	constexpr float kDefaultEdgeWidth = 0.03f;
	constexpr float kDefaultEdgeColorG = 0.4f;
	constexpr float kDefaultEdgeColorB = 0.3f;
	constexpr float kDefaultNoiseScale = 16.0f;
}

void DissolveEffect::InitializeMasked(
	DirectXCore* dxCore,
	ID3D12RootSignature* maskedRootSignature,
	const D3D12_GRAPHICS_PIPELINE_STATE_DESC& basePsoDesc
)
{
	dxCore_ = dxCore;

	IDxcBlob* psBlob = dxCore->LoadShaderBlob(
		L"Resources/Shaders/PostEffect/Filters/Dissolve.PS.hlsl",
		L"ps_6_0"
	);
	assert(psBlob);

	D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc = basePsoDesc;
	psoDesc.pRootSignature = maskedRootSignature;
	psoDesc.PS = { psBlob->GetBufferPointer(), psBlob->GetBufferSize() };

	[[maybe_unused]] HRESULT hr = dxCore->GetDevice()->CreateGraphicsPipelineState(
		&psoDesc, IID_PPV_ARGS(&pipelineState_));
	assert(SUCCEEDED(hr));

	CreateConstantBuffer(dxCore, sizeof(DissolveParamsCB));

	// デフォルトのマスクをロード（SRGB変換させず線形値として扱う）
	auto* tm = TextureManager::GetInstance();
	if (!tm->HasTexture(maskTexturePath_)) {
		tm->LoadTextureLinear(maskTexturePath_);
	}
	maskSrvIndex_ = tm->GetSrvIndex(maskTexturePath_);

	UpdateConstantBuffer();
}

void DissolveEffect::UpdateConstantBuffer()
{
	if (!constantBufferMappedPtr_) {
		return;
	}

	// GPUノイズモードのときだけSeedを変化させるための経過時間を進める
	if (maskMode_ == MaskMode::kGPUNoise && dxCore_) {
		noiseTime_ += dxCore_->GetScaledDeltaTime();
	}

	DissolveParamsCB cb{};
	cb.threshold = threshold_;
	cb.edgeWidth = edgeWidth_;
	cb.useNoise = (maskMode_ == MaskMode::kGPUNoise) ? 1.0f : 0.0f;
	cb.noiseScale = noiseScale_;
	cb.edgeColor[0] = edgeColor_[0];
	cb.edgeColor[1] = edgeColor_[1];
	cb.edgeColor[2] = edgeColor_[2];
	cb.edgeColor[3] = edgeIntensity_;
	cb.fillColor[0] = fillColor_[0];
	cb.fillColor[1] = fillColor_[1];
	cb.fillColor[2] = fillColor_[2];
	cb.fillColor[3] = fillIntensity_;
	cb.noiseTime = noiseTime_;
	memcpy(constantBufferMappedPtr_, &cb, sizeof(cb));
}

void DissolveEffect::ShowImGui()
{
#ifdef USE_IMGUI
	ImGui::SliderFloat("Threshold##Dissolve", &threshold_, 0.0f, 1.0f);
	ImGui::SliderFloat("Edge Width##Dissolve", &edgeWidth_, 0.0f, 0.2f, "%.3f");
	ImGui::ColorEdit3("Edge Color##Dissolve", edgeColor_);
	ImGui::SliderFloat("Edge Intensity##Dissolve", &edgeIntensity_, 0.0f, 5.0f);

	ImGui::Separator();
	ImGui::ColorEdit3("Fill Color##Dissolve", fillColor_);
	ImGui::SliderFloat("Fill Intensity##Dissolve", &fillIntensity_, 0.0f, 5.0f);
	if (ImGui::Button("Copy Edge Color##Dissolve")) {
		fillColor_[0] = edgeColor_[0];
		fillColor_[1] = edgeColor_[1];
		fillColor_[2] = edgeColor_[2];
		fillIntensity_ = edgeIntensity_;
	}

	ImGui::Separator();
	int mode = static_cast<int>(maskMode_);
	ImGui::Text("Mask Source");
	ImGui::RadioButton("Texture##DissolveMaskMode", &mode, static_cast<int>(MaskMode::kTexture));
	ImGui::SameLine();
	ImGui::RadioButton("GPU Noise##DissolveMaskMode", &mode, static_cast<int>(MaskMode::kGPUNoise));
	maskMode_ = static_cast<MaskMode>(mode);

	if (maskMode_ == MaskMode::kTexture) {
		ImGui::TextDisabled("Mask: %s", maskTexturePath_.c_str());
		if (ImGui::Button("noise0##Dissolve")) {
			SetMaskTexture("Resources/Textures/MaskTexture/noise0.dds");
		}
		ImGui::SameLine();
		if (ImGui::Button("noise1##Dissolve")) {
			SetMaskTexture("Resources/Textures/MaskTexture/noise1.dds");
		}
	}
	else {
		ImGui::SliderFloat("Noise Scale##Dissolve", &noiseScale_, 1.0f, 256.0f, "%.1f");
		ImGui::TextDisabled("Time: %.2f", noiseTime_);
		ImGui::SameLine();
		if (ImGui::Button("Reset Time##Dissolve")) {
			noiseTime_ = 0.0f;
		}
	}
#endif
}

void DissolveEffect::ResetParams()
{
	threshold_ = 0.0f;
	edgeWidth_ = kDefaultEdgeWidth;
	edgeColor_[0] = 1.0f;
	edgeColor_[1] = kDefaultEdgeColorG;
	edgeColor_[2] = kDefaultEdgeColorB;
	edgeIntensity_ = 1.0f;
	fillColor_[0] = 0.0f;
	fillColor_[1] = 0.0f;
	fillColor_[2] = 0.0f;
	fillIntensity_ = 1.0f;
	maskMode_ = MaskMode::kTexture;
	noiseScale_ = kDefaultNoiseScale;
	noiseTime_ = 0.0f;
}

void DissolveEffect::SetThreshold(float v)
{
	threshold_ = v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

void DissolveEffect::SetEdgeWidth(float v)
{
	edgeWidth_ = v < 0.0f ? 0.0f : v;
}

void DissolveEffect::SetEdgeColor(float r, float g, float b)
{
	edgeColor_[0] = r;
	edgeColor_[1] = g;
	edgeColor_[2] = b;
}

void DissolveEffect::SetEdgeIntensity(float v)
{
	edgeIntensity_ = v < 0.0f ? 0.0f : v;
}

void DissolveEffect::SetFillColor(float r, float g, float b)
{
	fillColor_[0] = r;
	fillColor_[1] = g;
	fillColor_[2] = b;
}

void DissolveEffect::SetFillIntensity(float v)
{
	fillIntensity_ = v < 0.0f ? 0.0f : v;
}

void DissolveEffect::SetMaskTexture(const std::string& texturePath)
{
	auto* tm = TextureManager::GetInstance();
	if (!tm->HasTexture(texturePath)) {
		tm->LoadTextureLinear(texturePath);
	}
	maskTexturePath_ = texturePath;
	maskSrvIndex_ = tm->GetSrvIndex(texturePath);
}

} // namespace ArcanaEngine
