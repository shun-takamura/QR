#include "ParticleManager.h"
#include "TextureManager.h"
#include "Camera.h"
#include "MathUtility.h"
#include "VertexData.h"
#include "Material.h"
#include "Log.h"
#include "EngineTime.h"
#include "PepperMacros.h"
#include "RandomGenerator.h"
#include <cassert>
#include <cmath>
#include "imgui.h"
    // 発生させた粒子の寿命 [秒]
    constexpr float kDefaultLifeTime = 2.0f;

namespace {
    // ルートパラメータの番号
    enum RootParam : UINT {
        kRootInstancing = 0,  // VS t0：インスタンスの StructuredBuffer（テーブル）
        kRootMaterial = 1,    // PS b0：マテリアル
        kRootTexture = 2,     // PS t0：テクスチャ（テーブル）
        kRootCount = 3,
    };
    // 粒子 1 枚の板の頂点の数（2 三角形）
    constexpr int kQuadVertexCount = 6;
    // 粒子の寿命の下限 [秒]（負の値を防ぐ）
    constexpr float kMinLifeTime = 0.01f;
    // カメラとの水平距離がこれ未満なら Z+ を向ける
    constexpr float kMinHorizontalLength = 1e-5f;
}

ParticleManager* ParticleManager::GetInstance()
{
    static ParticleManager instance;
    return &instance;
}

void ParticleManager::Initialize(DirectXCore* dxCore, SRVManager* srvManager)
{
    dxCore_ = dxCore;
    srvManager_ = srvManager;

    CreateRootSignature();

    // 全ブレンドモード分のPSOを作成
    for (int i = 0; i < kCountOfBlendMode; ++i) {
        CreateGraphicsPipelineState(static_cast<BlendMode>(i));
    }

    // 共通リソース作成
    CreateVertexData();
    CreateMaterialResource();

    // 乱数生成器の初期化（見た目だけの乱数なので、種は見た目用の乱数からもらう）
    randomEngine_.seed(RandomGenerator::GetInstance()->NextVisualSeed());
}

void ParticleManager::Finalize()
{
    // 全グループのリソースを解放
    for (auto& pair : particleGroups_) {
        if (pair.second.instancingResource) {
            pair.second.instancingResource->Unmap(0, nullptr);
            pair.second.instancingResource.Reset();
        }
    }
    particleGroups_.clear();

    vertexResource_.Reset();
    materialResource_.Reset();
    rootSignature_.Reset();
    for (auto& pso : pipelineStates_) {
        pso.Reset();
    }
}

void ParticleManager::CreateParticleGroup(const std::string& name, const std::string& textureFilePath)
{
    // 登録済みの名前かチェック
    assert(particleGroups_.find(name) == particleGroups_.end());

    // 新たなパーティクルグループを作成しコンテナに登録
    ParticleGroup group;

    // マテリアルデータにテクスチャファイルパスを設定
    group.textureFilePath = textureFilePath;

    // テクスチャを読み込む
    TextureManager::GetInstance()->LoadTexture(textureFilePath);

    // マテリアルデータにテクスチャのSRVインデックスを記録
    group.textureSrvIndex = TextureManager::GetInstance()->GetSrvIndex(textureFilePath);

    // インスタンシング用リソースの生成
    group.instancingResource = dxCore_->CreateBufferResource(sizeof(ParticleForGPU) * kMaxInstanceCount);

    // インスタンシング用にSRVを確保してSRVインデックスを記録
    group.instancingSrvIndex = srvManager_->Allocate();

    // SRV生成（StructuredBuffer用設定）
    srvManager_->CreateSRVForStructuredBuffer(
        group.instancingSrvIndex,
        group.instancingResource.Get(),
        kMaxInstanceCount,
        sizeof(ParticleForGPU)
    );

    // インスタンシングデータを書き込むためのポインタを取得
    group.instancingResource->Map(0, nullptr, reinterpret_cast<void**>(&group.instancingData));

    // 初期化
    group.instanceCount = 0;
    for (uint32_t i = 0; i < kMaxInstanceCount; ++i) {
        group.instancingData[i].WVP = MakeIdentity4x4();
        group.instancingData[i].World = MakeIdentity4x4();
    }

    // コンテナに登録
    particleGroups_[name] = std::move(group);
}

void ParticleManager::RemoveParticleGroup(const std::string& name)
{
    auto it = particleGroups_.find(name);
    if (it == particleGroups_.end()) {
        return;
    }

    // リソースを解放
    if (it->second.instancingResource) {
        it->second.instancingResource->Unmap(0, nullptr);
        it->second.instancingResource.Reset();
    }

    particleGroups_.erase(it);
}

void ParticleManager::Emit(const std::string& name, const Vector3& position, uint32_t count)
{
    assert(particleGroups_.find(name) != particleGroups_.end());
    ParticleGroup& group = particleGroups_[name];

    float velScale = emitterSettings_.velocityScale;
    std::uniform_real_distribution<float> distVel(-0.5f * velScale, 0.5f * velScale);
    std::uniform_real_distribution<float> distVelY(-0.5f * velScale, 0.5f * velScale);
    std::uniform_real_distribution<float> distColor(0.0f, 1.0f);

    for (uint32_t i = 0; i < count; ++i) {
        if (group.particles.size() >= kMaxInstanceCount) {
            break;
        }

        Particle particle;

        // スケール適用
        particle.transform.scale = { particleScale_, particleScale_, particleScale_ };
        particle.transform.rotate = { 0.0f, 0.0f, 0.0f };
        particle.transform.translate = position;

        // 速度の設定
        if (useCustomDirection_) {
            // カスタム方向が指定されている場合、その方向に飛ばす
            float len = std::sqrt(
                customDirection_.x * customDirection_.x +
                customDirection_.y * customDirection_.y +
                customDirection_.z * customDirection_.z
            );
            if (len > 0.0f) {
                // 正規化してスケール適用
                particle.velocity.x = (customDirection_.x / len) * velScale;
                particle.velocity.y = (customDirection_.y / len) * velScale;
                particle.velocity.z = (customDirection_.z / len) * velScale;
            } else {
                particle.velocity = { 0.0f, 0.0f, 0.0f };
            }
        } else {
            // 従来どおりランダム
            particle.velocity = {
                distVel(randomEngine_),
                distVelY(randomEngine_),
                distVel(randomEngine_)
            };
        }

        // 色の設定
        if (emitterSettings_.useRandomColor) {
            particle.color = {
                distColor(randomEngine_),
                distColor(randomEngine_),
                distColor(randomEngine_),
                1.0f
            };
        } else {
            particle.color = emitterSettings_.baseColor;
        }

        particle.lifeTime = kDefaultLifeTime;
        particle.currentTime = 0.0f;

        group.particles.push_back(particle);
    }
}

void ParticleManager::Emit(const std::string& name, const EmitParam& param)
{
    assert(particleGroups_.find(name) != particleGroups_.end());
    ParticleGroup& group = particleGroups_[name];

    // 範囲ランダム用のヘルパー（min == max なら固定値）
    auto randomInRange = [this](float minVal, float maxVal) -> float {
        if (minVal == maxVal) {
            return minVal;
        }
        std::uniform_real_distribution<float> dist(minVal, maxVal);
        return dist(randomEngine_);
        };

    std::uniform_real_distribution<float> distColor(0.0f, 1.0f);

    for (uint32_t i = 0; i < param.count; ++i) {
        if (group.particles.size() >= kMaxInstanceCount) {
            break;
        }

        Particle particle;

        // スケール：Base + RandomMin〜RandomMax
        particle.transform.scale = {
            param.scaleBase.x + randomInRange(param.scaleRandomMin.x, param.scaleRandomMax.x),
            param.scaleBase.y + randomInRange(param.scaleRandomMin.y, param.scaleRandomMax.y),
            param.scaleBase.z + randomInRange(param.scaleRandomMin.z, param.scaleRandomMax.z)
        };

        // 回転：Base + RandomMin〜RandomMax
        particle.transform.rotate = {
            param.rotateBase.x + randomInRange(param.rotateRandomMin.x, param.rotateRandomMax.x),
            param.rotateBase.y + randomInRange(param.rotateRandomMin.y, param.rotateRandomMax.y),
            param.rotateBase.z + randomInRange(param.rotateRandomMin.z, param.rotateRandomMax.z)
        };

        // 位置
        particle.transform.translate = param.position;

        // 速度：Base + RandomMin〜RandomMax
        particle.velocity = {
            param.velocityBase.x + randomInRange(param.velocityRandomMin.x, param.velocityRandomMax.x),
            param.velocityBase.y + randomInRange(param.velocityRandomMin.y, param.velocityRandomMax.y),
            param.velocityBase.z + randomInRange(param.velocityRandomMin.z, param.velocityRandomMax.z)
        };

        // 色
        if (param.colorMode == ColorMode::Random) {
            particle.color = {
                distColor(randomEngine_),
                distColor(randomEngine_),
                distColor(randomEngine_),
                param.baseColor.w // アルファはbaseColorから
            };
        } else {
            particle.color = param.baseColor;
        }

        // 寿命
        float lifeRandom = randomInRange(-param.lifeTimeRandomRange, param.lifeTimeRandomRange);
        particle.lifeTime = param.lifeTime + lifeRandom;
        if (particle.lifeTime < kMinLifeTime) { // 負の値防止
            particle.lifeTime = kMinLifeTime;
        }
        particle.currentTime = 0.0f;

        // ビルボードモード
        particle.billboardMode = param.billboardMode;

        group.particles.push_back(particle);
    }
}

void ParticleManager::Update(float deltaTime)
{
    PEPPER_SCOPE("ParticleManager::Update");
    // カメラ取得
    if (!camera_) {
        return;
    }

    Matrix4x4 viewMatrix = camera_->GetViewMatrix();
    Matrix4x4 projectionMatrix = camera_->GetProjectionMatrix();
    Matrix4x4 viewProjectionMatrix = Multiply(viewMatrix, projectionMatrix);
    Vector3 cameraPos = camera_->GetTranslate();

    // Full ビルボード行列（全パーティクル共通）
    Matrix4x4 billboardMatrix = MakeIdentity4x4();
    billboardMatrix.m[0][0] = viewMatrix.m[0][0];
    billboardMatrix.m[0][1] = viewMatrix.m[1][0];
    billboardMatrix.m[0][2] = viewMatrix.m[2][0];
    billboardMatrix.m[1][0] = viewMatrix.m[0][1];
    billboardMatrix.m[1][1] = viewMatrix.m[1][1];
    billboardMatrix.m[1][2] = viewMatrix.m[2][1];
    billboardMatrix.m[2][0] = viewMatrix.m[0][2];
    billboardMatrix.m[2][1] = viewMatrix.m[1][2];
    billboardMatrix.m[2][2] = viewMatrix.m[2][2];

    // YAxis ビルボード行列（パーティクル位置に依存するためラムダで都度計算）
    auto makeYAxisBillboard = [&](const Vector3& objPos) -> Matrix4x4 {
        float fx = cameraPos.x - objPos.x;
        float fz = cameraPos.z - objPos.z;
        float len = std::sqrt(fx * fx + fz * fz);
        if (len < kMinHorizontalLength) {
            // カメラが真上/真下にいる退避ケース：Z+方向を向ける
            fx = 0.0f; fz = 1.0f;
        } else {
            fx /= len; fz /= len;
        }
        // forward=(fx,0,fz)、up=(0,1,0)、right=cross(up,forward)=(fz,0,-fx)
        Matrix4x4 m = MakeIdentity4x4();
        m.m[0][0] = fz;   m.m[0][1] = 0.0f; m.m[0][2] = -fx;
        m.m[1][0] = 0.0f; m.m[1][1] = 1.0f; m.m[1][2] = 0.0f;
        m.m[2][0] = fx;   m.m[2][1] = 0.0f; m.m[2][2] = fz;
        return m;
        };

    // 全てのパーティクルグループについて処理する
    for (auto& pair : particleGroups_) {
        ParticleGroup& group = pair.second;
        uint32_t instanceIndex = 0;

        // このグループの実dt（TimeGroup連動）。供給元（シーン）が無ければ deltaTime にフォールバック
        float groupDt = EngineTime::ScaledDeltaTime(group.timeGroup, deltaTime);

        // グループ内の全てのパーティクルについて処理する
        auto it = group.particles.begin();
        while (it != group.particles.end()) {
            Particle& particle = *it;

            // 経過時間を加算
            particle.currentTime += groupDt;

            // 寿命に達していたらグループから外す
            if (particle.currentTime >= particle.lifeTime) {
                it = group.particles.erase(it);
                continue;
            }

            // 場の影響を計算（加速）
            if (isAccelerationFieldEnabled_) {
                // Fieldの範囲内のParticleには加速度を適用する
                if (IsCollision(accelerationField_.area, particle.transform.translate)) {
                    particle.velocity.x += accelerationField_.acceleration.x * groupDt;
                    particle.velocity.y += accelerationField_.acceleration.y * groupDt;
                    particle.velocity.z += accelerationField_.acceleration.z * groupDt;
                }
            }

            // 移動処理（速度を座標に加算）
            particle.transform.translate.x += particle.velocity.x * groupDt;
            particle.transform.translate.y += particle.velocity.y * groupDt;
            particle.transform.translate.z += particle.velocity.z * groupDt;

            Matrix4x4 scaleMatrix = MakeScaleMatrix(particle.transform);
            Matrix4x4 translateMatrix = MakeTranslateMatrix(particle.transform);

            // 回転行列を作成（XYZ統合）
            Matrix4x4 rotateMatrix = MakeRotateMatrix(particle.transform.rotate);

            // ビルボードの適用有無で処理を分岐
            Matrix4x4 worldMatrix;
            if (particle.billboardMode == BillboardMode::Full) {
                // Scale → Rotate（自己回転）→ Billboard（カメラ向き）→ Translate
                worldMatrix = Multiply(
                    Multiply(Multiply(scaleMatrix, rotateMatrix), billboardMatrix),
                    translateMatrix);
            } else if (particle.billboardMode == BillboardMode::YAxis) {
                Matrix4x4 yBillboard = makeYAxisBillboard(particle.transform.translate);
                worldMatrix = Multiply(
                    Multiply(Multiply(scaleMatrix, rotateMatrix), yBillboard),
                    translateMatrix);
            } else {
                // Scale → Rotate → Translate（ビルボードなし）
                worldMatrix = Multiply(
                    Multiply(scaleMatrix, rotateMatrix),
                    translateMatrix);
            }

            // ワールドビュープロジェクション行列を合成
            Matrix4x4 wvpMatrix = Multiply(worldMatrix, viewProjectionMatrix);

            // インスタンシング用データ1個分の書き込み
            if (instanceIndex < kMaxInstanceCount) {
                group.instancingData[instanceIndex].WVP = wvpMatrix;
                group.instancingData[instanceIndex].World = worldMatrix;
                group.instancingData[instanceIndex].color = particle.color;
                instanceIndex++;
            }

            ++it;
        }

        // インスタンス数を記録
        group.instanceCount = instanceIndex;
    }
}

void ParticleManager::Draw()
{
    PEPPER_SCOPE("ParticleManager::Draw");
    ID3D12GraphicsCommandList* commandList = dxCore_->GetCommandList();
    PEPPER_GPU_SCOPE(commandList, "ParticleManager::Draw");

    // ルートシグネチャを設定
    commandList->SetGraphicsRootSignature(rootSignature_.Get());

    // PSOを設定
    commandList->SetPipelineState(pipelineStates_[blendMode_].Get());

    // プリミティブトポロジーを設定
    commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    // VBVを設定
    commandList->IASetVertexBuffers(0, 1, &vertexBufferView_);

    // マテリアルCBVをセット（RootParameter[1]）
    commandList->SetGraphicsRootConstantBufferView(kRootMaterial, materialResource_->GetGPUVirtualAddress());

    // 全てのパーティクルグループについて処理する
    for (auto& pair : particleGroups_) {
        ParticleGroup& group = pair.second;

        if (group.instanceCount == 0) {
            continue;
        }

        // テクスチャのSRVのDescriptorTableを設定
        srvManager_->SetGraphicsRootDescriptorTable(kRootTexture, group.textureSrvIndex);

        // インスタンシングデータのSRVのDescriptorTableを設定
        srvManager_->SetGraphicsRootDescriptorTable(kRootInstancing, group.instancingSrvIndex);

        // DrawCall（インスタンシング描画）
        PEPPER_COUNT("DrawCall");
        commandList->DrawInstanced(kQuadVertexCount, group.instanceCount, 0, 0);
    }
}

void ParticleManager::SetParticleGroupTimeGroup(const std::string& name, TimeGroup group)
{
    auto it = particleGroups_.find(name);
    if (it != particleGroups_.end()) {
        it->second.timeGroup = group;
    }
}

void ParticleManager::OnImGui()
{
#ifdef _DEBUG
    if (!particleGroups_.empty()) {
        if (ImGui::CollapsingHeader("Particle Groups")) {
            for (auto& pair : particleGroups_) {
                ImGui::PushID(pair.first.c_str());
                ImGui::Text("%s (%zu)", pair.first.c_str(), pair.second.particles.size());
                int tg = static_cast<int>(pair.second.timeGroup);
                if (ImGui::Combo("Time Group", &tg, kTimeGroupNames, IM_ARRAYSIZE(kTimeGroupNames))) {
                    pair.second.timeGroup = static_cast<TimeGroup>(tg);
                }
                ImGui::PopID();
            }
        }
    }

#endif // DEBUG
}

bool ParticleManager::IsCollision(const AABB& aabb, const Vector3& point)
{
    if (point.x >= aabb.min.x && point.x <= aabb.max.x &&
        point.y >= aabb.min.y && point.y <= aabb.max.y &&
        point.z >= aabb.min.z && point.z <= aabb.max.z) {
        return true;
    }
    return false;
}

void ParticleManager::CreateRootSignature()
{
    HRESULT hr;

    // DescriptorRange: SRV(t0) - インスタンシング用StructuredBuffer（VS）
    D3D12_DESCRIPTOR_RANGE descriptorRangeInstancing[1] = {};
    descriptorRangeInstancing[0].BaseShaderRegister = 0;
    descriptorRangeInstancing[0].NumDescriptors = 1;
    descriptorRangeInstancing[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    descriptorRangeInstancing[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

    // DescriptorRange: SRV(t0) - テクスチャ用（PS）
    D3D12_DESCRIPTOR_RANGE descriptorRangeTexture[1] = {};
    descriptorRangeTexture[0].BaseShaderRegister = 0;
    descriptorRangeTexture[0].NumDescriptors = 1;
    descriptorRangeTexture[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    descriptorRangeTexture[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

    D3D12_ROOT_PARAMETER rootParameters[kRootCount] = {};

    // [0] VS: DescriptorTable - インスタンシングデータ(t0)
    rootParameters[kRootInstancing].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParameters[kRootInstancing].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
    rootParameters[kRootInstancing].DescriptorTable.pDescriptorRanges = descriptorRangeInstancing;
    rootParameters[kRootInstancing].DescriptorTable.NumDescriptorRanges = 1;

    // [1] PS: CBV(b0) - マテリアル
    rootParameters[kRootMaterial].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParameters[kRootMaterial].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    rootParameters[kRootMaterial].Descriptor.ShaderRegister = 0;

    // [2] PS: DescriptorTable - テクスチャ(t0)
    rootParameters[kRootTexture].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParameters[kRootTexture].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    rootParameters[kRootTexture].DescriptorTable.pDescriptorRanges = descriptorRangeTexture;
    rootParameters[kRootTexture].DescriptorTable.NumDescriptorRanges = 1;

    // Sampler
    D3D12_STATIC_SAMPLER_DESC staticSamplers[1] = {};
    staticSamplers[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    staticSamplers[0].AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    staticSamplers[0].AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    staticSamplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    staticSamplers[0].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    staticSamplers[0].MaxLOD = D3D12_FLOAT32_MAX;
    staticSamplers[0].ShaderRegister = 0;
    staticSamplers[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_ROOT_SIGNATURE_DESC rootSignatureDesc{};
    rootSignatureDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    rootSignatureDesc.pParameters = rootParameters;
    rootSignatureDesc.NumParameters = _countof(rootParameters);
    rootSignatureDesc.pStaticSamplers = staticSamplers;
    rootSignatureDesc.NumStaticSamplers = _countof(staticSamplers);

    // シリアライズ
    Microsoft::WRL::ComPtr<ID3DBlob> signatureBlob = nullptr;
    Microsoft::WRL::ComPtr<ID3DBlob> errorBlob = nullptr;
    hr = D3D12SerializeRootSignature(&rootSignatureDesc,
        D3D_ROOT_SIGNATURE_VERSION_1, &signatureBlob, &errorBlob);
    if (FAILED(hr)) {
        Log(reinterpret_cast<char*>(errorBlob->GetBufferPointer()));
        assert(false);
    }

    // 生成
    hr = dxCore_->GetDevice()->CreateRootSignature(
        0,
        signatureBlob->GetBufferPointer(),
        signatureBlob->GetBufferSize(),
        IID_PPV_ARGS(&rootSignature_));
    assert(SUCCEEDED(hr));
}

void ParticleManager::CreateGraphicsPipelineState(BlendMode blendMode)
{
    // シェーダーコンパイル
    IDxcBlob* vs = dxCore_->LoadShaderBlob(
        L"Resources/Shaders/Particle/Particle.VS.hlsl",
        L"vs_6_0"
    );

    IDxcBlob* ps = dxCore_->LoadShaderBlob(
        L"Resources/Shaders/Particle/Particle.PS.hlsl",
        L"ps_6_0"
    );

    // InputLayout
    D3D12_INPUT_ELEMENT_DESC inputElements[3] = {};
    inputElements[0].SemanticName = "POSITION";
    inputElements[0].SemanticIndex = 0;
    inputElements[0].Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
    inputElements[0].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;

    inputElements[1].SemanticName = "TEXCOORD";
    inputElements[1].SemanticIndex = 0;
    inputElements[1].Format = DXGI_FORMAT_R32G32_FLOAT;
    inputElements[1].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;

    inputElements[2].SemanticName = "NORMAL";
    inputElements[2].SemanticIndex = 0;
    inputElements[2].Format = DXGI_FORMAT_R32G32B32_FLOAT;
    inputElements[2].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;

    D3D12_INPUT_LAYOUT_DESC inputLayout{};
    inputLayout.pInputElementDescs = inputElements;
    inputLayout.NumElements = _countof(inputElements);

    // Rasterizer
    D3D12_RASTERIZER_DESC rasterizer{};
    rasterizer.CullMode = D3D12_CULL_MODE_NONE;
    rasterizer.FillMode = D3D12_FILL_MODE_SOLID;

    // BlendState
    D3D12_BLEND_DESC blend{};
    blend.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    blend.RenderTarget[0].BlendEnable = TRUE;
    blend.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
    blend.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;
    // 透過部分(src.a=0)で destAlpha を保持し、ImGui Viewport 表示時に下のImGui背景が透けないようにする
    blend.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;

    switch (blendMode)
    {
    case kBlendModeNone:
        blend.RenderTarget[0].BlendEnable = FALSE;
        break;

    case kBlendModeNormal:
        blend.RenderTarget[0].SrcBlend = D3D12_BLEND_SRC_ALPHA;
        blend.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
        blend.RenderTarget[0].DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
        break;

    case kBlendModeAdd:
        blend.RenderTarget[0].SrcBlend = D3D12_BLEND_SRC_ALPHA;
        blend.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
        blend.RenderTarget[0].DestBlend = D3D12_BLEND_ONE;
        break;

    case kBlendModeSubtract:
        blend.RenderTarget[0].SrcBlend = D3D12_BLEND_SRC_ALPHA;
        blend.RenderTarget[0].BlendOp = D3D12_BLEND_OP_REV_SUBTRACT;
        blend.RenderTarget[0].DestBlend = D3D12_BLEND_ONE;
        break;

    case kBlendModeMultiply:
        blend.RenderTarget[0].SrcBlend = D3D12_BLEND_ZERO;
        blend.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
        blend.RenderTarget[0].DestBlend = D3D12_BLEND_SRC_COLOR;
        break;

    case kBlendModeScreen:
        blend.RenderTarget[0].SrcBlend = D3D12_BLEND_INV_DEST_COLOR;
        blend.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
        blend.RenderTarget[0].DestBlend = D3D12_BLEND_ONE;
        break;

    default:
        break;
    }

    // DepthStencil（パーティクルは深度書き込みしない）
    D3D12_DEPTH_STENCIL_DESC depthStencil{};
    depthStencil.DepthEnable = true;
    depthStencil.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    depthStencil.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;

    // PSO
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
    desc.pRootSignature = rootSignature_.Get();
    desc.VS = { vs->GetBufferPointer(), vs->GetBufferSize() };
    desc.PS = { ps->GetBufferPointer(), ps->GetBufferSize() };
    desc.InputLayout = inputLayout;
    desc.BlendState = blend;
    desc.RasterizerState = rasterizer;
    desc.DepthStencilState = depthStencil;
    desc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;
    desc.NumRenderTargets = 1;
    desc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    desc.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    desc.SampleDesc.Count = 1;

    HRESULT hr = dxCore_->GetDevice()->CreateGraphicsPipelineState(
        &desc, IID_PPV_ARGS(&pipelineStates_[blendMode]));
    assert(SUCCEEDED(hr));
}

void ParticleManager::CreateVertexData()
{
    // 板ポリ（6頂点）
    vertexResource_ = dxCore_->CreateBufferResource(sizeof(VertexData) * kQuadVertexCount);

    VertexData* vertexData = nullptr;
    vertexResource_->Map(0, nullptr, reinterpret_cast<void**>(&vertexData));

    // 左上
    vertexData[0].position = { -0.5f, 0.5f, 0.0f, 1.0f };
    vertexData[0].texcoord = { 0.0f, 0.0f };
    vertexData[0].normal = { 0.0f, 0.0f, 1.0f };

    // 右上
    vertexData[1].position = { 0.5f, 0.5f, 0.0f, 1.0f };
    vertexData[1].texcoord = { 1.0f, 0.0f };
    vertexData[1].normal = { 0.0f, 0.0f, 1.0f };

    // 左下
    vertexData[2].position = { -0.5f, -0.5f, 0.0f, 1.0f };
    vertexData[2].texcoord = { 0.0f, 1.0f };
    vertexData[2].normal = { 0.0f, 0.0f, 1.0f };

    // 左下
    vertexData[3].position = { -0.5f, -0.5f, 0.0f, 1.0f };
    vertexData[3].texcoord = { 0.0f, 1.0f };
    vertexData[3].normal = { 0.0f, 0.0f, 1.0f };

    // 右上
    vertexData[4].position = { 0.5f, 0.5f, 0.0f, 1.0f };
    vertexData[4].texcoord = { 1.0f, 0.0f };
    vertexData[4].normal = { 0.0f, 0.0f, 1.0f };

    // 右下
    vertexData[5].position = { 0.5f, -0.5f, 0.0f, 1.0f };
    vertexData[5].texcoord = { 1.0f, 1.0f };
    vertexData[5].normal = { 0.0f, 0.0f, 1.0f };

    vertexResource_->Unmap(0, nullptr);

    // VertexBufferView作成
    vertexBufferView_.BufferLocation = vertexResource_->GetGPUVirtualAddress();
    vertexBufferView_.SizeInBytes = sizeof(VertexData) * kQuadVertexCount;
    vertexBufferView_.StrideInBytes = sizeof(VertexData);
}

void ParticleManager::CreateMaterialResource()
{
    // マテリアル用バッファ作成
    materialResource_ = dxCore_->CreateBufferResource(sizeof(Material));

    Material* materialData = nullptr;
    materialResource_->Map(0, nullptr, reinterpret_cast<void**>(&materialData));

    materialData->color = { 1.0f, 1.0f, 1.0f, 1.0f };
    materialData->enableLighting = false;
    materialData->uvTransform = MakeIdentity4x4();

    materialResource_->Unmap(0, nullptr);
}