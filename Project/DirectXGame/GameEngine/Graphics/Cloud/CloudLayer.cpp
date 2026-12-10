#include "CloudLayer.h"
#include "DefaultTextures.h"

#include "DirectXCore.h"
#include "TextureManager.h"
#include "MathUtility.h"
#include <algorithm>
#include <cmath>

#ifdef _DEBUG
#include "imgui.h"
#endif

namespace ArcanaEngine {

namespace {
	// 定数バッファを 256 バイト境界へ切り上げるためのマスク
	constexpr int kConstantBufferAlignMask = 255;
	// 量のゆらぎの周期の下限 [秒]（0 割りを防ぐ）
	constexpr float kMinSwingPeriod = 0.1f;
	// 量のゆらぎの 2 つの波の混ぜ方（A と B の重み）
	constexpr float kSwingWeightA = 0.6f;
	constexpr float kSwingWeightB = 0.4f;
	// 太陽の向きの水平成分がこれ以下なら影をずらさない（真上）
	constexpr float kMinSunHorizontal = 1e-4f;
	// 太陽側への影の歩数の上限
	constexpr int kMaxLightSteps = 3;
	// 縁の光の散乱の偏り g の上限
	constexpr float kMaxRimG = 0.95f;

}

CloudLayer::CloudLayer() = default;
CloudLayer::~CloudLayer() = default;

void CloudLayer::Initialize(DirectXCore* dxCore, const std::string& noiseTexturePath)
{
	dxCore_ = dxCore;
	noiseTexturePath_ = noiseTexturePath;
	TextureManager::GetInstance()->LoadTexture(noiseTexturePath_);
	TextureManager::GetInstance()->LoadTexture(GetMokoTexturePath());

	constantsResource_ = dxCore_->CreateBufferResource((sizeof(ConstantsForGPU) + kConstantBufferAlignMask) & ~kConstantBufferAlignMask);
	constantsResource_->Map(0, nullptr, reinterpret_cast<void**>(&constantsData_));
	Update(0.0f, { 0.0f, 0.0f, 0.0f });
}

void CloudLayer::SetSunDirection(const Vector3& towardSun)
{
	sunDirection_ = Normalize(towardSun);
}

void CloudLayer::Update(float deltaTime, const Vector3& eyePosition)
{
	time_ += deltaTime;

	// 風 [m/s] を UV の速度に直して積む。UV は 1 で1周なので折り返しても見た目は変わらない
	const float shapeScale = (std::max)(params_.shapeScale, 1.0f);
	const float detailScale = (std::max)(params_.detailScale, 1.0f);
	const float maskScale = (std::max)(params_.maskScale, 1.0f);
	const float evolveScale = (std::max)(params_.evolveScale, 1.0f);
	shapeOffset_ = ScrollUv(shapeOffset_, params_.shapeWind, shapeScale, deltaTime);
	detailOffset_ = ScrollUv(detailOffset_, params_.detailWind, detailScale, deltaTime);
	maskOffset_ = ScrollUv(maskOffset_, params_.maskWind, maskScale, deltaTime);
	evolveOffset_ = ScrollUv(evolveOffset_, params_.evolveWind, evolveScale, deltaTime);
	// もこもこは形（大）と同じ風で流す（こぶだけが雲の上を滑って見えないように）
	const float mokoScale = (std::max)(params_.mokoScale, 1.0f);
	mokoOffset_ = ScrollUv(mokoOffset_, params_.shapeWind, mokoScale, deltaTime);

	const float swingA = std::sin(kTwoPi * time_ / (std::max)(params_.swingPeriodA, kMinSwingPeriod));
	const float swingB = std::sin(kTwoPi * time_ / (std::max)(params_.swingPeriodB, kMinSwingPeriod));
	const float threshold = params_.coverage + params_.swingAmplitude * (kSwingWeightA * swingA + kSwingWeightB * swingB);

	// 一様分布2枚を w で混ぜると標準偏差が sqrt((1-w)^2 + w^2) 倍に縮むので、その分広げ直す
	const float w = std::clamp(params_.detailWeight, 0.0f, 1.0f);
	const float detailContrast = 1.0f / std::sqrt((1.0f - w) * (1.0f - w) + w * w);

	// 太陽側へ lightStep [m] ずらす量を、大きい形の UV に直す。太陽が真上なら水平成分が無いのでずらさない
	// もこもこ側の大きい影の1歩・小さい影の比較距離も、同じ向きでもこもこの UV に直す
	Vector2 lightOffset{ 0.0f, 0.0f };
	Vector2 mokoLightStep{ 0.0f, 0.0f };
	Vector2 mokoMicroStep{ 0.0f, 0.0f };
	const float sunXZ = std::sqrt(sunDirection_.x * sunDirection_.x + sunDirection_.z * sunDirection_.z);
	if (sunXZ > kMinSunHorizontal) {
		const Vector2 towardSun{ sunDirection_.x / sunXZ, sunDirection_.z / sunXZ };
		const float k = params_.lightStep / shapeScale;
		lightOffset = { towardSun.x * k, towardSun.y * k };
		const float km = params_.lightStep / mokoScale;
		mokoLightStep = { towardSun.x * km, towardSun.y * km };
		const float kMicro = params_.microStep / mokoScale;
		mokoMicroStep = { towardSun.x * kMicro, towardSun.y * kMicro };
	}

	ConstantsForGPU c{};
	c.eyePosition = eyePosition;
	c.enabled = params_.enabled ? 1 : 0;
	c.sunDirection = sunDirection_;
	c.height = params_.height;
	c.shapeOffset = shapeOffset_;
	c.detailOffset = detailOffset_;
	c.maskOffset = maskOffset_;
	c.evolveOffset = evolveOffset_;
	c.shapeTiling = 1.0f / shapeScale;
	c.detailTiling = 1.0f / detailScale;
	c.maskTiling = 1.0f / maskScale;
	c.evolveTiling = 1.0f / evolveScale;
	c.detailWeight = w;
	c.detailContrast = detailContrast;
	c.maskStrength = params_.maskStrength;
	c.evolveAmount = params_.evolveAmount;
	c.threshold = threshold;
	c.sharpness = params_.sharpness;
	c.opacity = params_.opacity;
	c.fadeStart = params_.fadeStart;
	c.fadeEnd = (std::max)(params_.fadeEnd, params_.fadeStart + 1.0f);
	c.hazeStart = params_.hazeStart;
	c.hazeEnd = (std::max)(params_.hazeEnd, params_.hazeStart + 1.0f);
	c.hazeMax = params_.hazeMax;
	c.lightOffset = lightOffset;
	c.lightContrast = params_.lightContrast;
	c.sunPower = params_.sunPower;
	c.litColor = params_.litColor;
	c.shadowDepth = params_.shadowDepth;
	c.shadowColor = params_.shadowColor;
	c.sunGlow = params_.sunGlow;
	c.edgeColor = params_.edgeColor;
	c.mokoEnabled = params_.mokoEnabled ? 1 : 0;
	c.mokoOffset = mokoOffset_;
	c.mokoTiling = 1.0f / mokoScale;
	c.mokoAmount = params_.mokoAmount;
	c.mokoLightStep = mokoLightStep;
	c.mokoMicroStep = mokoMicroStep;
	c.density = params_.density;
	c.lightSteps = std::clamp(params_.lightSteps, 0, kMaxLightSteps);
	c.microGain = params_.microGain;
	c.rimIntensity = params_.rimIntensity;
	c.rimColor = params_.rimColor;
	c.rimAmbient = params_.rimAmbient;
	c.rimG = std::clamp(params_.rimG, 0.0f, kMaxRimG);
	*constantsData_ = c;
}

D3D12_GPU_VIRTUAL_ADDRESS CloudLayer::GetConstantBufferAddress() const
{
	return constantsResource_->GetGPUVirtualAddress();
}

D3D12_GPU_DESCRIPTOR_HANDLE CloudLayer::GetNoiseSrvHandle() const
{
	return TextureManager::GetInstance()->GetSrvHandleGPU(noiseTexturePath_);
}

D3D12_GPU_DESCRIPTOR_HANDLE CloudLayer::GetMokoSrvHandle() const
{
	return TextureManager::GetInstance()->GetSrvHandleGPU(GetMokoTexturePath());
}

const char* CloudLayer::GetMokoTexturePath()
{
	return "Resources/Textures/Cloud/cloud_moko_height.dds";
}

Microsoft::WRL::ComPtr<ID3D12Resource> CloudLayer::CreateDisabledConstantBuffer(DirectXCore* dxCore)
{
	Microsoft::WRL::ComPtr<ID3D12Resource> resource = dxCore->CreateBufferResource((sizeof(ConstantsForGPU) + kConstantBufferAlignMask) & ~kConstantBufferAlignMask);
	ConstantsForGPU* data = nullptr;
	resource->Map(0, nullptr, reinterpret_cast<void**>(&data));
	*data = ConstantsForGPU{};
	resource->Unmap(0, nullptr);
	return resource;
}

const char* CloudLayer::GetFallbackTexturePath()
{
	return DefaultTextures::kWhite;
}

void CloudLayer::OnImGui()
{
#ifdef _DEBUG
	Params& p = params_;
	ImGui::Checkbox("Cloud Enabled", &p.enabled);
	ImGui::DragFloat("Cloud Height", &p.height, 5.0f, 10.0f, 5000.0f);
	ImGui::SeparatorText("Shape (large + detail)");
	ImGui::DragFloat("Shape Scale [m]", &p.shapeScale, 10.0f, 10.0f, 50000.0f);
	ImGui::DragFloat2("Shape Wind [m/s]", &p.shapeWind.x, 0.5f, -500.0f, 500.0f);
	ImGui::DragFloat("Detail Scale [m]", &p.detailScale, 5.0f, 10.0f, 50000.0f);
	ImGui::DragFloat2("Detail Wind [m/s]", &p.detailWind.x, 0.5f, -500.0f, 500.0f);
	ImGui::SliderFloat("Detail Weight", &p.detailWeight, 0.0f, 1.0f);
	ImGui::SeparatorText("Size variation (mask)");
	ImGui::DragFloat("Mask Scale [m]", &p.maskScale, 10.0f, 10.0f, 100000.0f);
	ImGui::DragFloat2("Mask Wind [m/s]", &p.maskWind.x, 0.5f, -500.0f, 500.0f);
	ImGui::SliderFloat("Mask Strength", &p.maskStrength, 0.0f, 1.0f);
	ImGui::SeparatorText("Dissolve (evolve)");
	ImGui::DragFloat("Evolve Scale [m]", &p.evolveScale, 10.0f, 10.0f, 100000.0f);
	ImGui::DragFloat2("Evolve Wind [m/s]", &p.evolveWind.x, 0.5f, -500.0f, 500.0f);
	ImGui::SliderFloat("Evolve Amount", &p.evolveAmount, 0.0f, 1.0f);
	ImGui::SeparatorText("Coverage");
	ImGui::SliderFloat("Coverage (threshold)", &p.coverage, 0.0f, 1.0f);
	ImGui::DragFloat("Sharpness", &p.sharpness, 0.05f, 0.1f, 50.0f);
	ImGui::DragFloat("Swing Amplitude", &p.swingAmplitude, 0.005f, 0.0f, 0.5f);
	ImGui::DragFloat("Swing Period A [s]", &p.swingPeriodA, 0.5f, 0.1f, 600.0f);
	ImGui::DragFloat("Swing Period B [s]", &p.swingPeriodB, 0.5f, 0.1f, 600.0f);
	ImGui::SliderFloat("Opacity", &p.opacity, 0.0f, 1.0f);
	ImGui::SeparatorText("Distance");
	ImGui::DragFloat("Haze Start [m]", &p.hazeStart, 50.0f, 0.0f, 100000.0f);
	ImGui::DragFloat("Haze End [m]", &p.hazeEnd, 50.0f, 0.0f, 100000.0f);
	ImGui::SliderFloat("Haze Max", &p.hazeMax, 0.0f, 1.0f);
	ImGui::DragFloat("Fade Start [m]", &p.fadeStart, 50.0f, 0.0f, 200000.0f);
	ImGui::DragFloat("Fade End [m]", &p.fadeEnd, 50.0f, 0.0f, 200000.0f);
	ImGui::SeparatorText("Color / Light");
	ImGui::DragFloat("Light Step [m]", &p.lightStep, 1.0f, 0.0f, 1000.0f);
	ImGui::DragFloat("Light Contrast", &p.lightContrast, 0.05f, 0.0f, 50.0f);
	ImGui::ColorEdit3("Lit Color", &p.litColor.x, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR);
	ImGui::ColorEdit3("Shadow Color", &p.shadowColor.x, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR);
	ImGui::DragFloat("Shadow Depth", &p.shadowDepth, 0.01f, 0.0f, 4.0f);
	ImGui::ColorEdit3("Edge Color", &p.edgeColor.x, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR);
	ImGui::DragFloat("Sun Power", &p.sunPower, 0.1f, 1.0f, 128.0f);
	ImGui::DragFloat("Sun Glow", &p.sunGlow, 0.01f, 0.0f, 4.0f);
	ImGui::SeparatorText("Moko (puffy detail)");
	ImGui::Checkbox("Moko Enabled", &p.mokoEnabled);
	ImGui::BeginDisabled(!p.mokoEnabled);
	ImGui::DragFloat("Moko Scale [m]", &p.mokoScale, 5.0f, 10.0f, 50000.0f);
	ImGui::SliderFloat("Moko Amount", &p.mokoAmount, 0.0f, 1.0f);
	ImGui::SliderInt("Light Steps", &p.lightSteps, 0, 3);
	ImGui::DragFloat("Density (large shadow)", &p.density, 0.01f, 0.0f, 4.0f);
	ImGui::DragFloat("Micro Step [m]", &p.microStep, 0.5f, 0.0f, 500.0f);
	ImGui::DragFloat("Micro Gain (small shadow)", &p.microGain, 0.1f, 0.0f, 30.0f);
	ImGui::ColorEdit3("Rim Color", &p.rimColor.x, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR);
	ImGui::DragFloat("Rim Intensity", &p.rimIntensity, 0.005f, 0.0f, 2.0f);
	ImGui::DragFloat("Rim Ambient", &p.rimAmbient, 0.01f, 0.0f, 2.0f);
	ImGui::SliderFloat("Rim G", &p.rimG, 0.0f, 0.95f);
	ImGui::EndDisabled();
#endif
}

} // namespace ArcanaEngine
