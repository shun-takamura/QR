#include "LineRenderer.h"
#include "DirectXCore.h"
#include "Camera.h"
#include "Log.h"
#include "ArcProfileMacros.h"
#include <cassert>
#include <dxcapi.h>

namespace ArcanaEngine {

LineRenderer* LineRenderer::GetInstance() {
    static LineRenderer sInstance;
    return &sInstance;
}

void LineRenderer::Initialize(DirectXCore* dxCore) {
    dxCore_ = dxCore;
    CreateRootSignature();
    CreatePipelineState();
    for (auto& p : passes_) {
        CreatePassResources(p);
    }
}

void LineRenderer::Finalize() {
    pipelineState_.Reset();
    rootSignature_.Reset();
    for (auto& p : passes_) {
        p.vertexResource.Reset();
        p.viewProjectionResource.Reset();
        p.vertexData = nullptr;
        p.viewProjectionData = nullptr;
    }
}

void LineRenderer::AddLine(const Vector3& start, const Vector3& end, const Vector4& color, Pass pass) {
    PassState& s = passes_[static_cast<int>(pass)];
    if (s.lineCount >= kMaxLineCount) {
        if (!s.overflowWarned) {
            s.overflowWarned = true;
            Log("[LineRenderer] line count exceeded kMaxLineCount (" + std::to_string(kMaxLineCount) +
                "); further lines this frame are dropped\n");
        }
        return;
    }
    s.vertexData[s.lineCount * 2 + 0].position = start;
    s.vertexData[s.lineCount * 2 + 0].color = color;
    s.vertexData[s.lineCount * 2 + 1].position = end;
    s.vertexData[s.lineCount * 2 + 1].color = color;
    ++s.lineCount;
}

void LineRenderer::Draw(Pass pass) {
    ARC_PROFILE_SCOPE("LineRenderer::Draw");
    PassState& s = passes_[static_cast<int>(pass)];
    if (s.lineCount == 0) {
        return;
    }
    if (!s.camera) { s.lineCount = 0; return; }

    *s.viewProjectionData = s.camera->GetViewProjectionMatrix();

    ID3D12GraphicsCommandList* commandList = dxCore_->GetCommandList();
    ARC_PROFILE_GPU_SCOPE(commandList, "LineRenderer::Draw");
    commandList->SetGraphicsRootSignature(rootSignature_.Get());
    commandList->SetPipelineState(pipelineState_.Get());
    commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_LINELIST);
    commandList->IASetVertexBuffers(0, 1, &s.vertexBufferView);
    commandList->SetGraphicsRootConstantBufferView(
        0, s.viewProjectionResource->GetGPUVirtualAddress());

    ARC_PROFILE_COUNT("DrawCall");
    commandList->DrawInstanced(s.lineCount * 2, 1, 0, 0);

    s.lineCount = 0;
}

void LineRenderer::CreateRootSignature() {
    // [0] VS: CBV(b0) - ViewProjectionMatrix
    D3D12_ROOT_PARAMETER rootParameters[1] = {};
    rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
    rootParameters[0].Descriptor.ShaderRegister = 0;

    D3D12_ROOT_SIGNATURE_DESC desc{};
    desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    desc.pParameters = rootParameters;
    desc.NumParameters = _countof(rootParameters);

    rootSignature_ = DirectXCore::CreateRootSignature(dxCore_->GetDevice(), desc);
}

void LineRenderer::CreatePipelineState() {
    IDxcBlob* vs = dxCore_->LoadShaderBlob(L"Resources/Shaders/Primitive/Line.VS.hlsl", L"vs_6_0");
    IDxcBlob* ps = dxCore_->LoadShaderBlob(L"Resources/Shaders/Primitive/Line.PS.hlsl", L"ps_6_0");

    // InputLayout: Position(float3) + Color(float4)
    D3D12_INPUT_ELEMENT_DESC inputElements[2] = {};
    inputElements[0].SemanticName = "POSITION";
    inputElements[0].SemanticIndex = 0;
    inputElements[0].Format = DXGI_FORMAT_R32G32B32_FLOAT;
    inputElements[0].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;
    inputElements[1].SemanticName = "COLOR";
    inputElements[1].SemanticIndex = 0;
    inputElements[1].Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
    inputElements[1].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;

    D3D12_INPUT_LAYOUT_DESC inputLayout{};
    inputLayout.pInputElementDescs = inputElements;
    inputLayout.NumElements = _countof(inputElements);

    D3D12_RASTERIZER_DESC rasterizer{};
    rasterizer.CullMode = D3D12_CULL_MODE_NONE;
    rasterizer.FillMode = D3D12_FILL_MODE_SOLID;

    D3D12_BLEND_DESC blend{};
    blend.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    blend.RenderTarget[0].BlendEnable = TRUE;
    blend.RenderTarget[0].SrcBlend = D3D12_BLEND_SRC_ALPHA;
    blend.RenderTarget[0].DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
    blend.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
    blend.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
    // 透過部分(src.a=0)で destAlpha を保持し、ImGui Viewport 表示時に下のImGui背景が透けないようにする
    blend.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
    blend.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;

    // 深度テストはする・書き込みはしない（既存メッシュに埋もれない見せ方）
    D3D12_DEPTH_STENCIL_DESC depthStencil{};
    depthStencil.DepthEnable = false;

    D3D12_GRAPHICS_PIPELINE_STATE_DESC pipelineDesc{};
    pipelineDesc.pRootSignature = rootSignature_.Get();
    pipelineDesc.VS = { vs->GetBufferPointer(), vs->GetBufferSize() };
    pipelineDesc.PS = { ps->GetBufferPointer(), ps->GetBufferSize() };
    pipelineDesc.InputLayout = inputLayout;
    pipelineDesc.BlendState = blend;
    pipelineDesc.RasterizerState = rasterizer;
    pipelineDesc.DepthStencilState = depthStencil;
    pipelineDesc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;
    pipelineDesc.NumRenderTargets = 1;
    pipelineDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    pipelineDesc.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
    pipelineDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE;
    pipelineDesc.SampleDesc.Count = 1;

    [[maybe_unused]] HRESULT hr = dxCore_->GetDevice()->CreateGraphicsPipelineState(
        &pipelineDesc, IID_PPV_ARGS(&pipelineState_));
    assert(SUCCEEDED(hr));
}

void LineRenderer::CreatePassResources(PassState& s) {
    // 頂点バッファ
    size_t sizeInBytes = sizeof(LineVertex) * kMaxVertexCount;
    s.vertexResource = dxCore_->CreateBufferResource(sizeInBytes);
    s.vertexBufferView.BufferLocation = s.vertexResource->GetGPUVirtualAddress();
    s.vertexBufferView.SizeInBytes = static_cast<UINT>(sizeInBytes);
    s.vertexBufferView.StrideInBytes = sizeof(LineVertex);
    s.vertexResource->Map(0, nullptr, reinterpret_cast<void**>(&s.vertexData));

    // ViewProjection CB
    s.viewProjectionResource = dxCore_->CreateBufferResource(sizeof(Matrix4x4));
    s.viewProjectionResource->Map(0, nullptr, reinterpret_cast<void**>(&s.viewProjectionData));
}

} // namespace ArcanaEngine
