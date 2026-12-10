#include "Object3DInstance.h"
#include "imgui.h"
#include "ModelInstance.h"
#include "Material.h"
#include "TextureManager.h"
#include "EditorDropPayload.h"  // MATERIAL_DROP / SPRITE_DROP 等の D&D ペイロード
#include <algorithm>

namespace ArcanaEngine {

namespace {
    // ルート定数 1 個の大きさ [バイト]
    constexpr size_t kBytesPer32BitConstant = 4;
    // 定数バッファを 256 バイト境界へ切り上げるためのマスク
    constexpr int kConstantBufferAlignMask = 255;
    // カメラ CB の最初の位置の手前への距離 [m]（Z = −この値）
    constexpr float kDefaultCameraDistance = 10.0f;
}

void Object3DInstance::Initialize(Object3DManager* object3DManager, DirectXCore* dxCore,
    const std::string& directorPath, const std::string& filename,
    const std::string& name)
{
    object3DManager_ = object3DManager;
    modelFileName_ = filename;
    directoryPath_ = directorPath;

    // 名前が指定されていなければファイル名を使用
    if (name.empty()) {
        name_ = filename;
    } else {
        name_ = name;
    }

    camera_ = object3DManager_->GetDefaultCamera();

    // ModelManagerからモデルをロード
    ModelManager::GetInstance()->LoadModel(directorPath,filename);

    // ロードしたモデルを取得してセット
    modelInstance_ = ModelManager::GetInstance()->FindModel(filename);

    CreateTransformationMatrixResource(dxCore);
    CreateCameraResource(dxCore);

    // Transform変数を作る
    transform_ = {
        {1.0f, 1.0f, 1.0f},
        {0.0f, 0.0f, 0.0f},
        {0.0f, 0.0f, 0.0f}
    };
}

bool Object3DInstance::GetWorldBoundingSphere(Vector3& center, float& radius) const
{
    if (!modelInstance_) {
        return false;
    }
    const BoundingSphere& local = modelInstance_->GetBoundingSphere();
    if (!local.IsValid()) {
        return false;
    }

    // Update と同じ合成（rootNode の localMatrix → ワールド）。転送用の CB は書き込み専用メモリなので読まない
    const Matrix4x4 worldMatrix = hasWorldOverride_ ? worldOverride_ : MakeAffineMatrix(transform_);
    const Matrix4x4 m = Multiply(modelInstance_->GetModelData().rootNode.localMatrix, worldMatrix);
    center = TransformCoordinate(local.center, m);
    // 行ベクトル規約なので、各軸のスケールは 0〜2 行目の長さ
    const float sx = Length(Vector3{ m.m[0][0], m.m[0][1], m.m[0][2] });
    const float sy = Length(Vector3{ m.m[1][0], m.m[1][1], m.m[1][2] });
    const float sz = Length(Vector3{ m.m[2][0], m.m[2][1], m.m[2][2] });
    radius = local.radius * (std::max)({ sx, sy, sz });
    return true;
}

void Object3DInstance::Update()
{
    Matrix4x4 worldMatrix = hasWorldOverride_ ? worldOverride_ : MakeAffineMatrix(transform_);
    Matrix4x4 worldViewProjectionMatrix;

    if (camera_) {
        const Matrix4x4& viewProjectionMatrix = camera_->GetViewProjectionMatrix();

        // RootNodeのlocalMatrixを適用
        Matrix4x4 localMatrix = modelInstance_->GetModelData().rootNode.localMatrix;
        worldViewProjectionMatrix = Multiply(localMatrix, Multiply(worldMatrix, viewProjectionMatrix));

        // カメラ位置をGPUに送る
        cameraData_->worldPosition = camera_->GetTranslate();
    } else {
        // カメラが無いと画面に置けないので描かない（World をそのまま入れると画面の前に出る）
        worldViewProjectionMatrix = MakeZero4x4();
    }

    Matrix4x4 localMatrix = modelInstance_->GetModelData().rootNode.localMatrix;
    transformationMatrixData_->world = Multiply(localMatrix, worldMatrix);
    transformationMatrixData_->wvp = worldViewProjectionMatrix;
    transformationMatrixData_->worldInverseTranspose = Transpose(Inverse(transformationMatrixData_->world));

    // 割るときの半分ごとの変換行列
    if (slice_.IsSplit()) {
        slice_.WriteHalfTransforms(Multiply(localMatrix, worldMatrix), camera_);
    }
}

void Object3DInstance::Draw(DirectXCore* dxCore)
{
#ifdef _DEBUG
    if (!visibleInEditor_) {
        return;
    }
#endif
    // Materialのフラグに応じてPSOを切り替え
    ID3D12PipelineState* bodyPipelineState = nullptr;
    if (modelInstance_) {
        const Object3DManager::ShaderType shaderType =
            Object3DManager::SelectShaderType(modelInstance_->GetMaterialPointer(), true);
        bodyPipelineState = object3DManager_->GetPipelineState(shaderType);
        dxCore->GetCommandList()->SetPipelineState(bodyPipelineState);
    }

    // 座標変換行列CBufferの場所を設定
    dxCore->GetCommandList()->SetGraphicsRootConstantBufferView(
        Object3DManager::kRootTransform, transformationMatrixResource_->GetGPUVirtualAddress()
    );

    // カメラCBufferの場所を設定
    dxCore->GetCommandList()->SetGraphicsRootConstantBufferView(
        Object3DManager::kRootCamera, cameraResource_->GetGPUVirtualAddress()
    );

    if (modelInstance_) {
        // 切断していなければそのまま 1 回、割るときは半分ごとに切り口→本体の順に描く
        ObjectSliceState::DrawSlots slots;
        slots.body = bodyPipelineState;
        slots.mark = object3DManager_->GetPipelineState(Object3DManager::kShaderSliceMark);
        slots.cap = object3DManager_->GetPipelineState(Object3DManager::kShaderSliceCap);
        const std::vector<D3D12_GPU_VIRTUAL_ADDRESS>* materials = PrepareInstanceMaterials();
        slice_.DrawSliced(dxCore->GetCommandList(), *object3DManager_, slots,
            transformationMatrixResource_->GetGPUVirtualAddress(), [&]() { modelInstance_->Draw(dxCore, materials); });
    }
}

const std::vector<D3D12_GPU_VIRTUAL_ADDRESS>* Object3DInstance::PrepareInstanceMaterials()
{
    if (!dissolveOverrideEnabled_ || !modelInstance_ || !object3DManager_) {
        return nullptr;
    }
    const std::vector<RenderSubmesh>& submeshes = modelInstance_->GetSubmeshes();
    if (submeshes.empty()) {
        return nullptr;
    }
    // 足りない分の専用 CB を作る（一度作ったら使い回す）
    while (instanceMaterials_.size() < submeshes.size()) {
        Microsoft::WRL::ComPtr<ID3D12Resource> resource = object3DManager_->GetDxCore()->CreateBufferResource(sizeof(Material));
        Material* mapped = nullptr;
        resource->Map(0, nullptr, reinterpret_cast<void**>(&mapped));
        instanceMaterialResources_.push_back(resource);
        instanceMaterials_.push_back(mapped);
    }
    instanceMaterialAddresses_.resize(submeshes.size());
    for (size_t i = 0; i < submeshes.size(); ++i) {
        const RenderSubmesh& sm = submeshes[i];
        if (!sm.material) {
            // 共有のマテリアルが無い部位はそのまま
            instanceMaterialAddresses_[i] = sm.materialResource ? sm.materialResource->GetGPUVirtualAddress() : 0;
            continue;
        }
        // 共有のマテリアル（色・質感は他のインスタンスと同じ）にディゾルブの欄だけ差し替える
        Material m = *sm.material;
        m.dissolveEnable = dissolveOverride_.dissolveEnable;
        m.dissolveProgress = dissolveOverride_.dissolveProgress;
        m.dissolveEdgeWidth = dissolveOverride_.dissolveEdgeWidth;
        m.dissolveNoiseScale = dissolveOverride_.dissolveNoiseScale;
        m.dissolveHeightMin = dissolveOverride_.dissolveHeightMin;
        m.dissolveHeightMax = dissolveOverride_.dissolveHeightMax;
        m.dissolveNoiseWeight = dissolveOverride_.dissolveNoiseWeight;
        m.dissolvePadding = dissolveOverride_.dissolvePadding;
        m.dissolveEdgeColor = dissolveOverride_.dissolveEdgeColor;
        *instanceMaterials_[i] = m;
        instanceMaterialAddresses_[i] = instanceMaterialResources_[i]->GetGPUVirtualAddress();
    }
    return &instanceMaterialAddresses_;
}

void Object3DInstance::SetSlice(const SliceParams& slice)
{
    if (!object3DManager_) {
        return;
    }
    slice_.Set(object3DManager_->GetDxCore(), slice);
}

void Object3DInstance::ClearSlice()
{
    slice_.Clear();
}

void Object3DInstance::DrawIdPass(DirectXCore* dxCore)
{
#ifdef _DEBUG
    if (!visibleInEditor_) {
        return;
    }
#endif
    if (!modelInstance_) {
        return;
    }

    // 1 体だけのディゾルブ中は ID を書かない（ID のディゾルブは共有のマテリアルの値しか見ないので、消えている所まで線になる）
    if (dissolveOverrideEnabled_ && dissolveOverride_.dissolveEnable != kDissolveOff) {
        return;
    }

    auto* cmd = dxCore->GetCommandList();
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    // ディゾルブ中は消えている部分に ID を書かない（書くと、アウトラインがまだ出ていない部分の背景まで線にする）
    const Material* mat = modelInstance_->GetMaterialPointer();
    const bool dissolving = mat && mat->dissolveEnable != 0;

    cmd->SetGraphicsRootSignature(object3DManager_->GetIdRootSignature());
    cmd->SetPipelineState(dissolving ? object3DManager_->GetIdDissolvePipelineState()
                                     : object3DManager_->GetIdPipelineState());

    // VS CBV b0 = TransformationMatrix
    cmd->SetGraphicsRootConstantBufferView(Object3DManager::kIdRootTransform, transformationMatrixResource_->GetGPUVirtualAddress());

    // PS Root Constant b0 = objectId（ディゾルブ版は WriteIDDissolve.PS の IdDissolveCB と同じ並びで続ける）
    const UINT idValue = static_cast<UINT>(objectId_);
    if (dissolving) {
        struct IdDissolveConstants {
            UINT objectId;
            float progress;
            float edgeWidth;
            float noiseScale;
            float heightMin;
            float heightMax;
            float noiseWeight;
            float padding;
        } constants{ idValue, mat->dissolveProgress, mat->dissolveEdgeWidth, mat->dissolveNoiseScale,
                     mat->dissolveHeightMin, mat->dissolveHeightMax, mat->dissolveNoiseWeight, 0.0f };
        static_assert(sizeof(IdDissolveConstants) == Object3DManager::kIdPassConstantCount * kBytesPer32BitConstant);
        cmd->SetGraphicsRoot32BitConstants(Object3DManager::kIdRootConstants, Object3DManager::kIdPassConstantCount, &constants, 0);
    } else {
        cmd->SetGraphicsRoot32BitConstant(Object3DManager::kIdRootConstants, idValue, 0);
    }

    modelInstance_->DrawIdPass(dxCore);
}

void Object3DInstance::DrawBloomPass(DirectXCore* dxCore, float bloomScale, bool includeAll)
{
#ifdef _DEBUG
    if (!visibleInEditor_) {
        return;
    }
#endif
    if (!modelInstance_) {
        return;
    }
    if (!includeAll && !modelInstance_->HasEmissive()) {
        return;
    }

    auto* cmd = dxCore->GetCommandList();
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmd->SetGraphicsRootSignature(object3DManager_->GetBloomRootSignature());
    cmd->SetPipelineState(object3DManager_->GetBloomPipelineState());
    cmd->SetGraphicsRootConstantBufferView(Object3DManager::kBloomRootTransform, transformationMatrixResource_->GetGPUVirtualAddress());
    const float constants[Object3DManager::kBloomPassConstantCount] = { bloomScale, 0.0f, 0.0f, 0.0f };
    cmd->SetGraphicsRoot32BitConstants(Object3DManager::kBloomRootConstants, Object3DManager::kBloomPassConstantCount, constants, 0);

    modelInstance_->DrawBloomPass(dxCore, includeAll, PrepareInstanceMaterials());
}

void Object3DInstance::DrawShadowPass(DirectXCore* dxCore)
{
#ifdef _DEBUG
    if (!visibleInEditor_) {
        return;
    }
#endif
    if (!modelInstance_) {
        return;
    }

    // VS CBV b0 = TransformationMatrix（シャドウVSは .world を使う）
    dxCore->GetCommandList()->SetGraphicsRootConstantBufferView(
        0, transformationMatrixResource_->GetGPUVirtualAddress());

    modelInstance_->DrawShadowPass(dxCore);
}

void Object3DInstance::DrawReflection(DirectXCore* dxCore,
    D3D12_GPU_VIRTUAL_ADDRESS reflectionViewProjAddress,
    D3D12_GPU_VIRTUAL_ADDRESS reflectionCameraAddress)
{
#ifdef _DEBUG
    if (!visibleInEditor_) {
        return;
    }
#endif
    if (!modelInstance_) {
        return;
    }

    auto* cmd = dxCore->GetCommandList();

    const Object3DManager::ShaderType shaderType =
        Object3DManager::SelectShaderType(modelInstance_->GetMaterialPointer(), true);
    cmd->SetPipelineState(object3DManager_->GetReflectionPipelineState(shaderType));

    cmd->SetGraphicsRootConstantBufferView(Object3DManager::kRootTransform, transformationMatrixResource_->GetGPUVirtualAddress());
    cmd->SetGraphicsRootConstantBufferView(Object3DManager::kRootCamera, reflectionCameraAddress);
    cmd->SetGraphicsRootConstantBufferView(Object3DManager::kRootReflectionCamera, reflectionViewProjAddress);

    // 反射には切り口を描かない（本体だけ）。1 体だけのディゾルブは反射にも効かせる
    const std::vector<D3D12_GPU_VIRTUAL_ADDRESS>* materials = PrepareInstanceMaterials();
    ObjectSliceState::DrawSlots slots;
    slots.body = object3DManager_->GetReflectionPipelineState(shaderType);
    slice_.DrawSliced(cmd, *object3DManager_, slots,
        transformationMatrixResource_->GetGPUVirtualAddress(), [&]() { modelInstance_->Draw(dxCore, materials); });
}

void Object3DInstance::DrawSliceBloomPass(DirectXCore* dxCore)
{
    if (!modelInstance_ || !object3DManager_ || !slice_.IsActive()) {
        return;
    }
    auto* cmd = dxCore->GetCommandList();
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmd->SetGraphicsRootSignature(object3DManager_->GetBloomRootSignature());
    cmd->SetPipelineState(object3DManager_->GetSliceBloomPipelineState());
    cmd->SetGraphicsRootConstantBufferView(Object3DManager::kBloomRootTransform, transformationMatrixResource_->GetGPUVirtualAddress());

    // 通常描画と同じく、割るときは半分ごとに 本体（溶接線）→ 印付け → 切り口 の順に描く
    ObjectSliceState::DrawSlots slots;
    slots.sliceRoot = Object3DManager::kBloomRootSlice;
    slots.transformRoot = Object3DManager::kBloomRootTransform;
    slots.body = object3DManager_->GetSliceBloomPipelineState();
    slots.mark = object3DManager_->GetSliceBloomMarkPipelineState();
    slots.cap = object3DManager_->GetSliceBloomCapPipelineState();
    slice_.DrawSliced(cmd, *object3DManager_, slots, transformationMatrixResource_->GetGPUVirtualAddress(),
        [&]() { modelInstance_->DrawBloomPass(dxCore, true); });
}

void Object3DInstance::CreateTransformationMatrixResource(DirectXCore* dxCore)
{
    // サイズを設定
    UINT transformationMatrixSize = (sizeof(TransformationMatrix) + kConstantBufferAlignMask) & ~kConstantBufferAlignMask;

    // WVP用のリソースを作る。
    transformationMatrixResource_ = dxCore->CreateBufferResource(transformationMatrixSize);

    // 書き込むためのアドレスを取得
    transformationMatrixResource_->Map(0, nullptr, reinterpret_cast<void**>(&transformationMatrixData_));

    // 最初の Update までは描かれないよう 0 行列を書き込む（単位行列だと画面の真ん中に大きく出る）
    transformationMatrixData_->wvp = MakeZero4x4();
    transformationMatrixData_->world = MakeZero4x4();
    transformationMatrixData_->worldInverseTranspose = MakeZero4x4();
}

void Object3DInstance::CreateCameraResource(DirectXCore* dxCore)
{
    // カメラ用リソースを作成
    cameraResource_ = dxCore->CreateBufferResource(sizeof(CameraForGPU));

    // 書き込み用アドレスを取得
    cameraResource_->Map(0, nullptr, reinterpret_cast<void**>(&cameraData_));

    // 初期値
    cameraData_->worldPosition = { 0.0f, 0.0f, -kDefaultCameraDistance };
    cameraData_->padding = 0.0f;
}

void Object3DInstance::SetModel(const std::string& filePath)
{
    // モデルを検索してセット
    modelInstance_ = ModelManager::GetInstance()->FindModel(filePath);
}

void Object3DInstance::SetTexture(const std::string& filePath)
{
    textureFilePath_ = filePath;
    // TODO: モデルのテクスチャを変更する処理
    // ModelInstanceにテクスチャ変更機能があれば呼び出す
}

void Object3DInstance::SetUseEnvironmentMap(bool use)
{
    // ModelInstanceがまだ生成されていない場合（Initialize前）は何もしない
    if (!modelInstance_) {
        return;
    }

    Material* mat = modelInstance_->GetMaterialPointer();
    if (!mat) {
        return;
    }

    // int32_t に変換して書き込む
    mat->useEnvironmentMap = use ? 1 : 0;
}

void Object3DInstance::SetEnvironmentCoefficient(float coef)
{
    if (!modelInstance_) {
        return;
    }

    Material* mat = modelInstance_->GetMaterialPointer();
    if (!mat) {
        return;
    }

    mat->environmentCoefficient = coef;
}

void Object3DInstance::SetMaterialColor(const Vector4& color)
{
    if (!modelInstance_) {
        return;
    }
    Material* mat = modelInstance_->GetMaterialPointer();
    if (!mat) {
        return;
    }
    mat->color = color;
}

void Object3DInstance::SetMetallic(float metallic)
{
    if (!modelInstance_) {
        return;
    }
    Material* mat = modelInstance_->GetMaterialPointer();
    if (!mat) {
        return;
    }
    mat->metallic = metallic;
}

void Object3DInstance::SetRoughness(float roughness)
{
    if (!modelInstance_) {
        return;
    }
    Material* mat = modelInstance_->GetMaterialPointer();
    if (!mat) {
        return;
    }
    mat->roughness = roughness;
}

void Object3DInstance::SetShadingModel(int shadingModel)
{
    if (!modelInstance_) {
        return;
    }
    Material* mat = modelInstance_->GetMaterialPointer();
    if (!mat) {
        return;
    }
    mat->shadingModel = shadingModel;
}

Vector4 Object3DInstance::GetMaterialColor() const
{
    if (!modelInstance_) {
        return Vector4(1.0f, 1.0f, 1.0f, 1.0f);
    }
    Material* mat = modelInstance_->GetMaterialPointer();
    if (!mat) {
        return Vector4(1.0f, 1.0f, 1.0f, 1.0f);
    }
    return mat->color;
}

//==============================
// ImGui Inspector描画
//==============================
void Object3DInstance::OnImGuiInspector()
{
#ifdef USE_IMGUI

    // Transform
    if (ImGui::CollapsingHeader("Transform", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::DragFloat3("Position", &transform_.translate.x, 0.1f);

        // 回転をDegreeで表示（内部はラジアン保存）
        Vector3 rotateDegree = RadToDeg(transform_.rotate);
        if (ImGui::DragFloat3("Rotation", &rotateDegree.x, 1.0f)) {
            transform_.rotate = DegToRad(rotateDegree);
        }

        ImGui::DragFloat3("Scale", &transform_.scale.x, 0.01f);
    }

    // Material
    if (ImGui::CollapsingHeader("Material")) {
        if (modelInstance_) {
            Material* mat = modelInstance_->GetMaterialPointer();
            if (mat) {
                // .mat ドロップ受付
                ImGui::Button("Drop .mat here to apply", ImVec2(-FLT_MIN, 0));
                if (ImGui::BeginDragDropTarget()) {
                    if (const ImGuiPayload* payload =
                            ImGui::AcceptDragDropPayload(MATERIAL_DROP_PAYLOAD_TYPE)) {
                        const auto* p = static_cast<const MaterialDropPayload*>(payload->Data);
                        MaterialData data;
                        if (LoadMatFile(p->materialPath, data, mat)) {
                            textureFilePath_ = data.textureFilePath;
                            if (!textureFilePath_.empty()) {
                                TextureManager::GetInstance()->LoadTexture(textureFilePath_);
                                modelInstance_->SetTextureFilePath(textureFilePath_);
                            }
                            // 法線マップも反映（mat->useNormalMap は LoadMatFile が設定済み）
                            if (!data.normalMapFilePath.empty()) {
                                // 法線マップは線形データなので Linear で読む
                                TextureManager::GetInstance()->LoadTextureLinear(data.normalMapFilePath);
                            }
                            modelInstance_->SetNormalMapFilePath(data.normalMapFilePath);
                        }
                    }
                    ImGui::EndDragDropTarget();
                }

                // 環境マップ使用のON/OFF
                bool useEnv = (mat->useEnvironmentMap != 0);
                if (ImGui::Checkbox("Use Environment Map", &useEnv)) {
                    mat->useEnvironmentMap = useEnv ? 1 : 0;
                }

                // 係数スライダー（環境マップONの時だけ表示）
                if (useEnv) {
                    ImGui::SliderFloat("Environment Coefficient",
                        &mat->environmentCoefficient,
                        0.0f, 1.0f);
                }

                // Shininess
                ImGui::DragFloat("Shininess", &mat->shininess, 1.0f, 0.0f, 1000.0f);

                ImGui::Separator();

                // PBR シェーディング切り替え
                bool usePBR = (mat->shadingModel == ShadingModel::kPBR);
                if (ImGui::Checkbox("Use PBR (Cook-Torrance)", &usePBR)) {
                    mat->shadingModel = usePBR ? ShadingModel::kPBR : ShadingModel::kBlinnPhong;
                }
                if (usePBR) {
                    ImGui::SliderFloat("Metallic", &mat->metallic, 0.0f, 1.0f);
                    ImGui::SliderFloat("Roughness", &mat->roughness, 0.0f, 1.0f);
                    // IBL（環境反射）強度。金属感・映り込みの調整に使う
                    ImGui::SliderFloat("IBL (Env) Intensity", &mat->environmentCoefficient, 0.0f, 2.0f);

                    // 法線マップ ON/OFF（比較用）。法線マップ未設定なら無効表示
                    const bool hasNormalMap = modelInstance_ && !modelInstance_->GetNormalMapFilePath().empty();
                    if (hasNormalMap) {
                        bool useNrm = (mat->useNormalMap != 0);
                        if (ImGui::Checkbox("Use Normal Map", &useNrm)) {
                            mat->useNormalMap = useNrm ? 1 : 0;
                        }
                    } else {
                        ImGui::TextDisabled("Normal Map: (none)");
                    }
                }
            }
        }
    }

    // Texture
    if (ImGui::CollapsingHeader("Texture")) {
        ImGui::Text("Current: %s", textureFilePath_.empty() ? "(none)" : textureFilePath_.c_str());

        // .dds ドロップ受付（SceneEditor の Sprites セクションからドラッグ）
        ImGui::Button("Drop .dds here to apply", ImVec2(-FLT_MIN, 0));
        if (ImGui::BeginDragDropTarget()) {
            if (const ImGuiPayload* payload =
                    ImGui::AcceptDragDropPayload(SPRITE_DROP_PAYLOAD_TYPE)) {
                const auto* p = static_cast<const SpriteDropPayload*>(payload->Data);
                textureFilePath_ = p->texturePath;
                TextureManager::GetInstance()->LoadTexture(textureFilePath_);
                if (modelInstance_) {
                    modelInstance_->SetTextureFilePath(textureFilePath_);
                }
            }
            ImGui::EndDragDropTarget();
        }
    }

#endif // USE_IMGUI
}

} // namespace ArcanaEngine
