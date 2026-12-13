#include "BladeTrailRenderer.h"

#include "DirectXCore.h"
#include "Camera.h"
#include "MathUtility.h"
#include "Log.h"
#include "ArcProfileMacros.h"
#include <dxcapi.h>
#include <algorithm>
#include <cassert>
#include <cmath>

#ifdef _DEBUG
#include "imgui.h"
#endif

namespace ArcanaEngine {

namespace {
	enum RootParam : UINT {
		kRootTransform = 0, // VS b0
		kRootParams,        // PS b0
		kRootCount
	};

	// 記録する点の上限（寿命 0.12 秒なら 240fps でも 30 点ほど）
	constexpr size_t kMaxSamples = 64;
	// 点と点の間を何等分してなめらかにつなぐか
	constexpr int kSubdivisions = 4;
	// 帯の頂点の上限（点の間ごとに kSubdivisions 個 ＋ 最後の 1 個、それぞれ根元と刃先の 2 頂点）
	constexpr size_t kMaxVertices = ((kMaxSamples - 1) * kSubdivisions + 1) * 2;
	// 速さの幅がこれより狭い時は割らない
	constexpr float kMinSpeedRange = 1e-3f;

}

void BladeTrailRenderer::Initialize(DirectXCore* dxCore)
{
	dxCore_ = dxCore;
	CreateRootSignature();
	pipelineState_ = CreatePipelineState(false);
	bloomPipelineState_ = CreatePipelineState(true);

	const UINT vbSize = static_cast<UINT>(sizeof(Vertex) * kMaxVertices);
	vertexBuffer_ = dxCore_->CreateBufferResource(vbSize);
	vertexBuffer_->Map(0, nullptr, reinterpret_cast<void**>(&vertexData_));
	vertexBufferView_.BufferLocation = vertexBuffer_->GetGPUVirtualAddress();
	vertexBufferView_.SizeInBytes = vbSize;
	vertexBufferView_.StrideInBytes = sizeof(Vertex);

	transformResource_ = dxCore_->CreateBufferResource(sizeof(TransformForGPU));
	transformResource_->Map(0, nullptr, reinterpret_cast<void**>(&transformData_));
	bloomTransformResource_ = dxCore_->CreateBufferResource(sizeof(TransformForGPU));
	bloomTransformResource_->Map(0, nullptr, reinterpret_cast<void**>(&bloomTransformData_));
	paramsResource_ = dxCore_->CreateBufferResource(sizeof(ParamsForGPU));
	paramsResource_->Map(0, nullptr, reinterpret_cast<void**>(&paramsData_));
	bloomParamsResource_ = dxCore_->CreateBufferResource(sizeof(ParamsForGPU));
	bloomParamsResource_->Map(0, nullptr, reinterpret_cast<void**>(&bloomParamsData_));
}

void BladeTrailRenderer::CreateRootSignature()
{
	D3D12_ROOT_PARAMETER rootParameters[kRootCount] = {};
	rootParameters[kRootTransform].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	rootParameters[kRootTransform].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
	rootParameters[kRootTransform].Descriptor.ShaderRegister = 0;
	rootParameters[kRootParams].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	rootParameters[kRootParams].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	rootParameters[kRootParams].Descriptor.ShaderRegister = 0;

	D3D12_ROOT_SIGNATURE_DESC desc{};
	desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
	desc.pParameters = rootParameters;
	desc.NumParameters = _countof(rootParameters);

	rootSignature_ = DirectXCore::CreateRootSignature(dxCore_->GetDevice(), desc);
}

Microsoft::WRL::ComPtr<ID3D12PipelineState> BladeTrailRenderer::CreatePipelineState(bool bloomPass)
{
	IDxcBlob* vs = dxCore_->LoadShaderBlob(L"Resources/Shaders/Effect/BladeTrail.VS.hlsl", L"vs_6_0");
	IDxcBlob* ps = dxCore_->LoadShaderBlob(L"Resources/Shaders/Effect/BladeTrail.PS.hlsl", L"ps_6_0");
	assert(vs && ps);

	// 位置・古さ・根元/刃先・濃さ（Vertex と 1:1）
	D3D12_INPUT_ELEMENT_DESC inputElements[4] = {};
	inputElements[0].SemanticName = "POSITION";
	inputElements[0].Format = DXGI_FORMAT_R32G32B32_FLOAT;
	inputElements[0].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;
	inputElements[1].SemanticName = "TEXCOORD";
	inputElements[1].SemanticIndex = 0;
	inputElements[1].Format = DXGI_FORMAT_R32_FLOAT;
	inputElements[1].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;
	inputElements[2].SemanticName = "TEXCOORD";
	inputElements[2].SemanticIndex = 1;
	inputElements[2].Format = DXGI_FORMAT_R32_FLOAT;
	inputElements[2].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;
	inputElements[3].SemanticName = "TEXCOORD";
	inputElements[3].SemanticIndex = 2;
	inputElements[3].Format = DXGI_FORMAT_R32_FLOAT;
	inputElements[3].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;

	// 振った面は表も裏も見える
	D3D12_RASTERIZER_DESC rasterizer{};
	rasterizer.CullMode = D3D12_CULL_MODE_NONE;
	rasterizer.FillMode = D3D12_FILL_MODE_SOLID;
	rasterizer.DepthClipEnable = TRUE;

	D3D12_BLEND_DESC blend{};
	D3D12_RENDER_TARGET_BLEND_DESC& rt = blend.RenderTarget[0];
	rt.BlendEnable = TRUE;
	rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
	rt.BlendOp = D3D12_BLEND_OP_ADD;
	rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
	rt.SrcBlend = D3D12_BLEND_ONE;
	rt.SrcBlendAlpha = D3D12_BLEND_ONE;
	// 発光 RT は足すだけ。本体は乗算済み α
	rt.DestBlend = bloomPass ? D3D12_BLEND_ONE : D3D12_BLEND_INV_SRC_ALPHA;
	rt.DestBlendAlpha = bloomPass ? D3D12_BLEND_ONE : D3D12_BLEND_INV_SRC_ALPHA;

	// 半透明なので深度は見るだけ
	D3D12_DEPTH_STENCIL_DESC depth{};
	depth.DepthEnable = TRUE;
	depth.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
	depth.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;

	D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
	desc.pRootSignature = rootSignature_.Get();
	desc.VS = { vs->GetBufferPointer(), vs->GetBufferSize() };
	desc.PS = { ps->GetBufferPointer(), ps->GetBufferSize() };
	desc.InputLayout = { inputElements, _countof(inputElements) };
	desc.BlendState = blend;
	desc.RasterizerState = rasterizer;
	desc.DepthStencilState = depth;
	desc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;
	desc.NumRenderTargets = 1;
	// 発光 RT は BloomEffect::kFormat
	desc.RTVFormats[0] = bloomPass ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
	desc.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
	desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	desc.SampleDesc.Count = 1;

	Microsoft::WRL::ComPtr<ID3D12PipelineState> pipelineState;
	[[maybe_unused]] HRESULT hr = dxCore_->GetDevice()->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pipelineState));
	assert(SUCCEEDED(hr));
	return pipelineState;
}

void BladeTrailRenderer::Update(float deltaTime)
{
	if (deltaTime <= 0.0f) {
		return;
	}
	for (Sample& s : samples_) {
		s.age += deltaTime;
	}
	const float life = (std::max)(appearance_.lifetime, 0.0f);
	const size_t before = samples_.size();
	while (!samples_.empty() && samples_.front().age >= life) {
		samples_.pop_front();
	}
	if (samples_.empty()) {
		// 刃をしまって消え切ったら、次に出した時の最初の速さを前の位置から測らない
		hasLastTip_ = false;
	}
	verticesDirty_ = verticesDirty_ || before != samples_.size() || !samples_.empty();
}

void BladeTrailRenderer::AddSample(const Vector3& root, const Vector3& tip, float deltaTime)
{
	if (deltaTime <= 0.0f) {
		return;
	}
	Sample s;
	s.root = root;
	s.tip = tip;
	if (hasLastTip_) {
		const Vector3 d = Subtract(tip, lastTip_);
		s.speed = Length(d) / deltaTime;
	}
	lastTip_ = tip;
	hasLastTip_ = true;
	samples_.push_back(s);
	while (samples_.size() > kMaxSamples) {
		samples_.pop_front();
	}
	verticesDirty_ = true;
}

void BladeTrailRenderer::Clear()
{
	samples_.clear();
	hasLastTip_ = false;
	vertexCount_ = 0;
	verticesDirty_ = false;
}

void BladeTrailRenderer::BuildVertices()
{
	verticesDirty_ = false;
	vertexCount_ = 0;
	if (samples_.size() < kMinDrawSamples || !vertexData_) {
		return;
	}
	const BladeTrailAppearance& a = appearance_;
	const float life = (std::max)(a.lifetime, kMinSpeedRange);
	const float speedRange = (std::max)(a.fullSpeed - a.minSpeed, kMinSpeedRange);
	auto weightOf = [&](float speed) { return std::clamp((speed - a.minSpeed) / speedRange, 0.0f, 1.0f); };

	auto emit = [&](const Vector3& root, const Vector3& tip, float age, float weight) {
		if (vertexCount_ + 2 > kMaxVertices) {
			return;
		}
		const float ageRatio = std::clamp(age / life, 0.0f, 1.0f);
		vertexData_[vertexCount_++] = Vertex{ root, ageRatio, 0.0f, weight };
		vertexData_[vertexCount_++] = Vertex{ tip, ageRatio, 1.0f, weight };
	};

	// 古い点から新しい点へ。点の間は Catmull-Rom（端は端の点を繰り返す）、古さと濃さは直線で補間
	const size_t n = samples_.size();
	for (size_t i = 0; i + 1 < n; ++i) {
		const Sample& s0 = samples_[i == 0 ? 0 : i - 1];
		const Sample& s1 = samples_[i];
		const Sample& s2 = samples_[i + 1];
		const Sample& s3 = samples_[(i + 2 < n) ? i + 2 : n - 1];
		const float w1 = weightOf(s1.speed);
		const float w2 = weightOf(s2.speed);
		for (int k = 0; k < kSubdivisions; ++k) {
			const float t = static_cast<float>(k) / static_cast<float>(kSubdivisions);
			emit(CatmullRom(s0.root, s1.root, s2.root, s3.root, t),
				CatmullRom(s0.tip, s1.tip, s2.tip, s3.tip, t),
				s1.age + (s2.age - s1.age) * t,
				w1 + (w2 - w1) * t);
		}
	}
	const Sample& last = samples_.back();
	emit(last.root, last.tip, last.age, weightOf(last.speed));
}

void BladeTrailRenderer::DrawImpl(const Camera& camera, bool bloomPass)
{
	if (verticesDirty_) {
		BuildVertices();
	}
	if (vertexCount_ < kMinDrawSamples * 2) {
		return;
	}
	const BladeTrailAppearance& a = appearance_;
	TransformForGPU& t = bloomPass ? *bloomTransformData_ : *transformData_;
	t.viewProjection = camera.GetViewProjectionMatrix();

	ParamsForGPU& p = bloomPass ? *bloomParamsData_ : *paramsData_;
	p = ParamsForGPU{
		headColor_, a.intensity,
		tailColor_, a.alpha,
		a.fadePower, a.edgeSharpness, a.innerAlpha, a.bloomScale,
		bloomPass ? 1 : 0, { 0.0f, 0.0f, 0.0f },
	};

	auto* cmd = dxCore_->GetCommandList();
	cmd->SetGraphicsRootSignature(rootSignature_.Get());
	cmd->SetPipelineState(bloomPass ? bloomPipelineState_.Get() : pipelineState_.Get());
	cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	cmd->IASetVertexBuffers(0, 1, &vertexBufferView_);
	cmd->SetGraphicsRootConstantBufferView(kRootTransform,
		(bloomPass ? bloomTransformResource_ : transformResource_)->GetGPUVirtualAddress());
	cmd->SetGraphicsRootConstantBufferView(kRootParams,
		(bloomPass ? bloomParamsResource_ : paramsResource_)->GetGPUVirtualAddress());

	ARC_PROFILE_COUNT("DrawCall");
	cmd->DrawInstanced(vertexCount_, 1, 0, 0);
}

void BladeTrailRenderer::Draw(const Camera& camera)
{
	ARC_PROFILE_SCOPE("BladeTrailRenderer::Draw");
	DrawImpl(camera, false);
}

void BladeTrailRenderer::DrawBloomPass(const Camera& camera)
{
	DrawImpl(camera, true);
}

bool BladeTrailRenderer::EditAppearance(BladeTrailAppearance& a)
{
	bool changed = false;
#ifdef _DEBUG
	changed |= ImGui::DragFloat("Lifetime##Trail", &a.lifetime, 0.005f, 0.0f, 1.0f, "%.3f s");
	changed |= ImGui::DragFloat("Intensity##Trail", &a.intensity, 0.01f, 0.0f, 20.0f);
	changed |= ImGui::SliderFloat("Alpha##Trail", &a.alpha, 0.0f, 1.0f);
	changed |= ImGui::DragFloat("Fade Power##Trail", &a.fadePower, 0.05f, 0.1f, 8.0f);
	changed |= ImGui::DragFloat("Edge Sharpness##Trail", &a.edgeSharpness, 0.05f, 0.5f, 40.0f);
	changed |= ImGui::SliderFloat("Inner Alpha##Trail", &a.innerAlpha, 0.0f, 1.0f);
	changed |= ImGui::DragFloat("Min Speed##Trail", &a.minSpeed, 0.1f, 0.0f, 100.0f, "%.1f m/s");
	changed |= ImGui::DragFloat("Full Speed##Trail", &a.fullSpeed, 0.1f, 0.0f, 200.0f, "%.1f m/s");
	changed |= ImGui::DragFloat("Bloom Scale##Trail", &a.bloomScale, 0.01f, 0.0f, 10.0f);
#else
	(void)a;
#endif
	return changed;
}

} // namespace ArcanaEngine
