#include "PrimitiveMesh.h"
#include "DefaultTextures.h"
#include "Camera.h"
#include "TextureManager.h"
#include "MathUtility.h"
#include "ArcProfileMacros.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace ArcanaEngine {

namespace {
    // カメラとの水平距離がこれ未満なら Z+ を向ける（Y 軸ビルボード）
    constexpr float kMinHorizontalLength = 1e-5f;
    // ディゾルブの縁の既定の太さ（マスク値での幅）
    constexpr float kDefaultDissolveEdgeWidth = 0.05f;
    // ディゾルブの縁の既定の発光色の G・B（R・A は 1）
    constexpr float kDefaultDissolveEdgeColorG = 0.4f;
    constexpr float kDefaultDissolveEdgeColorB = 0.1f;
    // InitializeShared の形ごとの頂点・インデックス（ComPtr なので各メッシュと共有で持つ）
    struct SharedGeometry {
        Microsoft::WRL::ComPtr<ID3D12Resource> vertexResource;
        Microsoft::WRL::ComPtr<ID3D12Resource> indexResource;
        D3D12_VERTEX_BUFFER_VIEW vertexBufferView{};
        D3D12_INDEX_BUFFER_VIEW indexBufferView{};
        uint32_t vertexCount = 0;
        uint32_t indexCount = 0;
    };
    /// <summary>InitializeShared の形ごとの共有バッファを持つ表を返す（関数内 static）</summary>
    /// <returns>形のキー → 共有ジオメトリ</returns>
    std::unordered_map<std::string, SharedGeometry>& SharedGeometryCache() {
        static std::unordered_map<std::string, SharedGeometry> sCache;
        return sCache;
    }
}

void PrimitiveMesh::Initialize(const MeshData& meshData) {
    sharedGeometry_ = false;
    CreateVertexResource(meshData);
    CreateIndexResource(meshData);
    CreateTransformResource();
    CreateMaterialResource();
}

void PrimitiveMesh::InitializeShared(const std::string& geometryKey, const std::function<MeshData()>& make) {
    auto& cache = SharedGeometryCache();
    auto it = cache.find(geometryKey);
    if (it == cache.end()) {
        const MeshData meshData = make();
        CreateVertexResource(meshData);
        CreateIndexResource(meshData);
        it = cache.emplace(geometryKey, SharedGeometry{ vertexResource_, indexResource_,
            vertexBufferView_, indexBufferView_, vertexCount_, indexCount_ }).first;
    }
    const SharedGeometry& g = it->second;
    vertexResource_   = g.vertexResource;
    indexResource_    = g.indexResource;
    vertexBufferView_ = g.vertexBufferView;
    indexBufferView_  = g.indexBufferView;
    vertexCount_      = g.vertexCount;
    indexCount_       = g.indexCount;
    sharedGeometry_   = true;
    CreateTransformResource();
    CreateMaterialResource();
}

void PrimitiveMesh::ReleaseSharedGeometry() {
    SharedGeometryCache().clear();
}

void PrimitiveMesh::ResetForReuse() {
    uvScrollAccumulated_ = { 0.0f, 0.0f };
    distortionUVScrollAccumulated_ = { 0.0f, 0.0f };
    for (TransformationMatrix* data : { transformData_, transformPreviewData_, transformReflectionData_ }) {
        if (data) {
            data->wvp = MakeZero4x4();
            data->world = MakeZero4x4();
        }
    }
}

void PrimitiveMesh::UpdateVertices(const MeshVertex* vertices, uint32_t count) {
    if (sharedGeometry_ || !vertexResource_ || !vertices || vertexCount_ == 0) {
        return;
    }
    const uint32_t n = (std::min)(count, vertexCount_);
    MeshVertex* vertexData = nullptr;
    if (FAILED(vertexResource_->Map(0, nullptr, reinterpret_cast<void**>(&vertexData)))) {
        return;
    }
    std::memcpy(vertexData, vertices, sizeof(MeshVertex) * n);
    vertexResource_->Unmap(0, nullptr);
}

void PrimitiveMesh::Update(Camera* camera) {
    // 旧API: dxCore のグローバル時間
    const float dt = PrimitivePipeline::GetInstance()->GetDxCore()->GetScaledDeltaTime();
    Update(camera, dt);
}

void PrimitiveMesh::Update(Camera* camera, float deltaTime) {

    // --- UV変換の累積 ---
    uvScrollAccumulated_.x += uvScrollSpeed_.x * deltaTime;
    uvScrollAccumulated_.y += uvScrollSpeed_.y * deltaTime;

    // UV変換行列を構築（Scale → Flip → Translate）
    // Scale
    float sx = uvScale_.x;
    float sy = uvScale_.y;
    // Flip適用（flipするとScaleに-1倍）
    if (uvFlipU_) {
        sx = -sx;
    }
    if (uvFlipV_) {
        sy = -sy;
    }

    // Translate（累積スクロール + 手動オフセット + Flipの中心補正）
    float tx = uvScrollAccumulated_.x + uvOffset_.x;
    float ty = uvScrollAccumulated_.y + uvOffset_.y;
    // Flip時はUVが負になるので+1オフセットで0〜1範囲に戻す
    if (uvFlipU_) {
        tx += 1.0f;
    }
    if (uvFlipV_) {
        ty += 1.0f;
    }

    // uvTransform行列に設定
    Matrix4x4 uvMat = MakeIdentity4x4();
    uvMat.m[0][0] = sx;
    uvMat.m[1][1] = sy;
    uvMat.m[3][0] = tx;
    uvMat.m[3][1] = ty;
    materialData_->uvTransform = uvMat;

    // メインカメラ用のワールド行列とWVPを構築・書き込み
    Matrix4x4 worldMatrix = BuildWorldMatrix(camera);
    Matrix4x4 wvpMatrix;
    if (camera) {
        wvpMatrix = Multiply(worldMatrix, camera->GetViewProjectionMatrix());
    } else {
        // カメラが無いと画面に置けないので描かない（World をそのまま入れると画面の前に出る）
        wvpMatrix = MakeZero4x4();
    }
    transformData_->wvp = wvpMatrix;
    transformData_->world = worldMatrix;

    // マテリアルの色・alphaReference・samplerMode を更新
    materialData_->color = color_;
    materialData_->alphaReference = alphaReference_;
    materialData_->samplerMode = samplerMode_;
    materialData_->viewAngleFadePower = viewAngleFadePower_;
    if (camera) {
        materialData_->cameraPos = camera->GetTranslate();
    }

    // ディゾルブ（毎フレーム閾値を反映）
    materialData_->dissolveEnable = dissolveEnable_;
    materialData_->dissolveThreshold = dissolveThreshold_;
    materialData_->dissolveEdgeEnable = dissolveEdgeEnable_;
    materialData_->dissolveEdgeWidth = dissolveEdgeWidth_;
    materialData_->dissolveEdgeColor = dissolveEdgeColor_;
    // 切断の溶接線（割るときは本体の CB では切らず、半分ごとの CB で描く）
    materialData_->slice = (sliceMode_ == kSliceSplit) ? SliceConstants{} : slice_;
    WriteSliceHalves(worldMatrix, camera);

    // --- Distortion 用 UV 変換の累積（通常 UV と完全に独立）。CB は歪みを描く時に作るので、累積だけは常に進める ---
    distortionUVScrollAccumulated_.x += distortionUVScrollSpeed_.x * deltaTime;
    distortionUVScrollAccumulated_.y += distortionUVScrollSpeed_.y * deltaTime;
    if (distortionMaterialData_) {
        WriteDistortionMaterial();
    }
}

void PrimitiveMesh::WriteDistortionMaterial() {
    float dsx = distortionUVScale_.x;
    float dsy = distortionUVScale_.y;
    if (distortionUVFlipU_) {
        dsx = -dsx;
    }
    if (distortionUVFlipV_) {
        dsy = -dsy;
    }

    float dtx = distortionUVScrollAccumulated_.x + distortionUVOffset_.x;
    float dty = distortionUVScrollAccumulated_.y + distortionUVOffset_.y;
    if (distortionUVFlipU_) {
        dtx += 1.0f;
    }
    if (distortionUVFlipV_) {
        dty += 1.0f;
    }

    Matrix4x4 distUvMat = MakeIdentity4x4();
    distUvMat.m[0][0] = dsx;
    distUvMat.m[1][1] = dsy;
    distUvMat.m[3][0] = dtx;
    distUvMat.m[3][1] = dty;
    distortionMaterialData_->uvTransform = distUvMat;
    // alphaReference は 0 固定で OK（discard はほぼ発生しない）
    distortionMaterialData_->alphaReference = 0.0f;
    // color.a に per-instance の歪み強度を載せる（シェーダーで texture.a × vertex.color.a × color.a）
    distortionMaterialData_->color = { 1.0f, 1.0f, 1.0f, distortionStrength_ };
    distortionMaterialData_->samplerMode = 0;
}

void PrimitiveMesh::UpdatePreviewWVP(const Matrix4x4& viewMatrix, const Matrix4x4& viewProjectionMatrix, const Vector3& cameraPos) {
    if (!transformResource_) {
        return;
    }
    EnsurePreviewTransform();

    // プレビュー用のワールド行列（billboardはプレビューカメラ基準で再計算される）
    Matrix4x4 worldMatrix = BuildWorldMatrixFromMatrices(viewMatrix, cameraPos);
    Matrix4x4 wvpMatrix = Multiply(worldMatrix, viewProjectionMatrix);
    transformPreviewData_->wvp = wvpMatrix;
    transformPreviewData_->world = worldMatrix;
}

Matrix4x4 PrimitiveMesh::BuildWorldMatrixFromMatrices(const Matrix4x4& viewMatrix, const Vector3& cameraPos) const {
    if (billboardMode_ == BillboardMode::kNone) {
        if (useQuatRotation_) {
            return MakeAffineMatrix(transform_.scale, rotateQuat_, transform_.translate);
        }
        return MakeAffineMatrix(transform_);
    }
    Matrix4x4 scaleMat     = MakeScaleMatrix(transform_);
    Matrix4x4 rotateMat    = useQuatRotation_ ? MakeRotateMatrix(rotateQuat_) : MakeRotateMatrix(transform_.rotate);
    Matrix4x4 translateMat = MakeTranslateMatrix(transform_);

    Matrix4x4 billboardMat = MakeIdentity4x4();
    if (billboardMode_ == BillboardMode::kFull) {
        billboardMat.m[0][0] = viewMatrix.m[0][0];
        billboardMat.m[0][1] = viewMatrix.m[1][0];
        billboardMat.m[0][2] = viewMatrix.m[2][0];
        billboardMat.m[1][0] = viewMatrix.m[0][1];
        billboardMat.m[1][1] = viewMatrix.m[1][1];
        billboardMat.m[1][2] = viewMatrix.m[2][1];
        billboardMat.m[2][0] = viewMatrix.m[0][2];
        billboardMat.m[2][1] = viewMatrix.m[1][2];
        billboardMat.m[2][2] = viewMatrix.m[2][2];
    } else { // YAxis
        float fx = cameraPos.x - transform_.translate.x;
        float fz = cameraPos.z - transform_.translate.z;
        float len = std::sqrt(fx * fx + fz * fz);
        if (len < kMinHorizontalLength) { fx = 0.0f; fz = 1.0f; }
        else             { fx /= len; fz /= len; }
        billboardMat.m[0][0] = fz;   billboardMat.m[0][1] = 0.0f; billboardMat.m[0][2] = -fx;
        billboardMat.m[1][0] = 0.0f; billboardMat.m[1][1] = 1.0f; billboardMat.m[1][2] = 0.0f;
        billboardMat.m[2][0] = fx;   billboardMat.m[2][1] = 0.0f; billboardMat.m[2][2] = fz;
    }

    return Multiply(Multiply(Multiply(scaleMat, rotateMat), billboardMat), translateMat);
}

Matrix4x4 PrimitiveMesh::BuildWorldMatrix(Camera* camera) const {
    if (billboardMode_ == BillboardMode::kNone || !camera) {
        if (useQuatRotation_) {
            return MakeAffineMatrix(transform_.scale, rotateQuat_, transform_.translate);
        }
        return MakeAffineMatrix(transform_);
    }
    // Scale → Rotate（自己回転）→ Billboard → Translate
    Matrix4x4 scaleMat     = MakeScaleMatrix(transform_);
    Matrix4x4 rotateMat    = useQuatRotation_ ? MakeRotateMatrix(rotateQuat_) : MakeRotateMatrix(transform_.rotate);
    Matrix4x4 translateMat = MakeTranslateMatrix(transform_);

    Matrix4x4 billboardMat = MakeIdentity4x4();
    if (billboardMode_ == BillboardMode::kFull) {
        const Matrix4x4& view = camera->GetViewMatrix();
        billboardMat.m[0][0] = view.m[0][0];
        billboardMat.m[0][1] = view.m[1][0];
        billboardMat.m[0][2] = view.m[2][0];
        billboardMat.m[1][0] = view.m[0][1];
        billboardMat.m[1][1] = view.m[1][1];
        billboardMat.m[1][2] = view.m[2][1];
        billboardMat.m[2][0] = view.m[0][2];
        billboardMat.m[2][1] = view.m[1][2];
        billboardMat.m[2][2] = view.m[2][2];
    } else { // YAxis
        Vector3 camPos = camera->GetTranslate();
        float fx = camPos.x - transform_.translate.x;
        float fz = camPos.z - transform_.translate.z;
        float len = std::sqrt(fx * fx + fz * fz);
        if (len < kMinHorizontalLength) { fx = 0.0f; fz = 1.0f; }
        else             { fx /= len; fz /= len; }
        billboardMat.m[0][0] = fz;   billboardMat.m[0][1] = 0.0f; billboardMat.m[0][2] = -fx;
        billboardMat.m[1][0] = 0.0f; billboardMat.m[1][1] = 1.0f; billboardMat.m[1][2] = 0.0f;
        billboardMat.m[2][0] = fx;   billboardMat.m[2][1] = 0.0f; billboardMat.m[2][2] = fz;
    }

    return Multiply(Multiply(Multiply(scaleMat, rotateMat), billboardMat), translateMat);
}

void PrimitiveMesh::Draw() {
    // 空メッシュは描画スキップ
    if (indexCount_ == 0 || vertexCount_ == 0) {
        return;
    }

    // パイプラインの事前設定
    PrimitivePipeline::GetInstance()->PreDraw(blendMode_, depthWrite_, cullBackface_);

    DirectXCore* dxCore = PrimitivePipeline::GetInstance()->GetDxCore();
    ID3D12GraphicsCommandList* commandList = dxCore->GetCommandList();

    // 頂点バッファとインデックスバッファをセット
    commandList->IASetVertexBuffers(0, 1, &vertexBufferView_);
    commandList->IASetIndexBuffer(&indexBufferView_);

    // [2] PS: テクスチャ（設定されている場合のみ）
    if (hasTexture_) {
        SRVManager* srvManager = PrimitivePipeline::GetInstance()->GetSRVManager();
        commandList->SetGraphicsRootDescriptorTable(
            PrimitivePipeline::kRootTexture, srvManager->GetGPUDescriptorHandle(textureSrvIndex_));
    }

    // [3] PS: ディゾルブマスク（t1）。未設定時は white1x1 を必ずバインド。
    {
        SRVManager* srvManager = PrimitivePipeline::GetInstance()->GetSRVManager();
        uint32_t maskIdx = hasDissolveMask_ ? dissolveMaskSrvIndex_ : whiteSrvIndex_;
        commandList->SetGraphicsRootDescriptorTable(PrimitivePipeline::kRootDissolveMask, srvManager->GetGPUDescriptorHandle(maskIdx));
    }

    // 割るときは半分ごとに描く
    if (sliceMode_ == kSliceSplit && sliceMaterialData_[kSliceHalfFront]) {
        DrawSliceHalves(commandList);
        return;
    }

    // [0] VS: TransformationMatrix (b0) — メイン用CB
    commandList->SetGraphicsRootConstantBufferView(
        PrimitivePipeline::kRootTransform, transformResource_->GetGPUVirtualAddress());

    // [1] PS: Material (b0)
    commandList->SetGraphicsRootConstantBufferView(
        PrimitivePipeline::kRootMaterial, materialResource_->GetGPUVirtualAddress());

    // 描画
    ARC_PROFILE_COUNT("DrawCall");
    commandList->DrawIndexedInstanced(indexCount_, 1, 0, 0, 0);
}

void PrimitiveMesh::SetSlice(const SliceParams& slice) {
    sliceMode_ = slice.mode;
    slice_ = MakeSliceConstants(slice);
    if (slice.mode != kSliceSplit) {
        return;
    }
    DirectXCore* dxCore = PrimitivePipeline::GetInstance()->GetDxCore();
    for (int half = 0; half < kSliceHalfCount; ++half) {
        sliceHalves_[half] = MakeSliceConstants(slice, half);
        sliceMotion_[half] = slice.motion[half];
        if (!sliceMaterialResources_[half]) {
            sliceMaterialResources_[half] = dxCore->CreateBufferResource(sizeof(PrimitiveMaterial));
            sliceMaterialResources_[half]->Map(0, nullptr, reinterpret_cast<void**>(&sliceMaterialData_[half]));
            sliceTransformResources_[half] = dxCore->CreateBufferResource(sizeof(TransformationMatrix));
            sliceTransformResources_[half]->Map(0, nullptr, reinterpret_cast<void**>(&sliceTransformData_[half]));
        }
    }
}

void PrimitiveMesh::DrawSliceBloomPass() {
    if (sliceMode_ == kSliceOff || !transformResource_ || indexCount_ == 0 || vertexCount_ == 0) {
        return;
    }
    const bool split = (sliceMode_ == kSliceSplit);
    if (split && !sliceMaterialData_[kSliceHalfFront]) {
        return;
    }

    auto* pp = PrimitivePipeline::GetInstance();
    auto* cmd = pp->GetDxCore()->GetCommandList();
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmd->SetGraphicsRootSignature(pp->GetRootSignature());
    cmd->SetPipelineState(pp->GetSliceBloomPipelineState());
    cmd->IASetVertexBuffers(0, 1, &vertexBufferView_);
    cmd->IASetIndexBuffer(&indexBufferView_);
    // t0 / t1 はルートシグネチャ上必須（PS は読まない）
    SRVManager* srvManager = pp->GetSRVManager();
    cmd->SetGraphicsRootDescriptorTable(PrimitivePipeline::kRootTexture, srvManager->GetGPUDescriptorHandle(whiteSrvIndex_));
    cmd->SetGraphicsRootDescriptorTable(PrimitivePipeline::kRootDissolveMask, srvManager->GetGPUDescriptorHandle(whiteSrvIndex_));

    if (!split) {
        // 溶接線：本体の CB（materialData_->slice に溶接線の値が入っている）で 1 回
        cmd->SetGraphicsRootConstantBufferView(PrimitivePipeline::kRootTransform, transformResource_->GetGPUVirtualAddress());
        cmd->SetGraphicsRootConstantBufferView(PrimitivePipeline::kRootMaterial, materialResource_->GetGPUVirtualAddress());
        ARC_PROFILE_COUNT("DrawCall");
        cmd->DrawIndexedInstanced(indexCount_, 1, 0, 0, 0);
        return;
    }
    // 割るとき：通常描画と同じく、半分ごとに 本体（溶接線）→ 印付け → 切り口 の順に描く
    for (int half = 0; half < kSliceHalfCount; ++half) {
        cmd->SetGraphicsRootConstantBufferView(PrimitivePipeline::kRootTransform, sliceTransformResources_[half]->GetGPUVirtualAddress());
        cmd->SetGraphicsRootConstantBufferView(PrimitivePipeline::kRootMaterial, sliceMaterialResources_[half]->GetGPUVirtualAddress());
        DrawSliceHalfPasses(cmd, pp->GetSliceBloomPipelineState(), pp->GetSliceBloomMarkPipelineState(), pp->GetSliceBloomCapPipelineState());
    }
}

void PrimitiveMesh::ClearSlice() {
    sliceMode_ = kSliceOff;
    slice_ = SliceConstants{};
}

void PrimitiveMesh::WriteSliceHalves(const Matrix4x4& worldMatrix, const Camera* camera) {
    if (sliceMode_ != kSliceSplit || !sliceMaterialData_[kSliceHalfFront]) {
        return;
    }
    for (int half = 0; half < kSliceHalfCount; ++half) {
        // マテリアルは本体と同じ値に、その半分の切断の値だけ差し替える
        *sliceMaterialData_[half] = *materialData_;
        sliceMaterialData_[half]->slice = sliceHalves_[half];
        // 切り口の深度に使うカメラ（技が終わった後も割れた姿を正しく描くため毎フレーム書く）
        if (camera) {
            const Vector3 eye = camera->GetTranslate();
            sliceMaterialData_[half]->slice.viewProjection = camera->GetViewProjectionMatrix();
            sliceMaterialData_[half]->slice.eye.x = eye.x;
            sliceMaterialData_[half]->slice.eye.y = eye.y;
            sliceMaterialData_[half]->slice.eye.z = eye.z;
        }
        // 半分の動きは本体のワールド行列の後ろに掛ける（ワールドで動かす）
        const Matrix4x4 halfWorld = Multiply(worldMatrix, sliceMotion_[half]);
        sliceTransformData_[half]->world = halfWorld;
        sliceTransformData_[half]->wvp = camera ? Multiply(halfWorld, camera->GetViewProjectionMatrix()) : MakeZero4x4();
    }
}

void PrimitiveMesh::DrawSliceHalves(ID3D12GraphicsCommandList* commandList) {
    auto* pp = PrimitivePipeline::GetInstance();
    ID3D12PipelineState* bodyPipelineState = pp->GetPipelineState(blendMode_, depthWrite_, cullBackface_);
    for (int half = 0; half < kSliceHalfCount; ++half) {
        commandList->SetGraphicsRootConstantBufferView(
            PrimitivePipeline::kRootTransform, sliceTransformResources_[half]->GetGPUVirtualAddress());
        commandList->SetGraphicsRootConstantBufferView(
            PrimitivePipeline::kRootMaterial, sliceMaterialResources_[half]->GetGPUVirtualAddress());
        DrawSliceHalfPasses(commandList, bodyPipelineState, pp->GetSliceMarkPipelineState(), pp->GetSliceCapPipelineState());
    }
    commandList->SetPipelineState(bodyPipelineState);
}

void PrimitiveMesh::DrawSliceHalfPasses(ID3D12GraphicsCommandList* commandList, ID3D12PipelineState* body,
    ID3D12PipelineState* mark, ID3D12PipelineState* cap) {
    // ① 本体 → ② 印付け（ステンシルを反転）→ ③ 切り口（印のある所だけ交点の深度で描き、印を 0 に戻す）（26 番 §3.1）
    commandList->OMSetStencilRef(kSliceStencilRef);
    for (ID3D12PipelineState* pso : { body, mark, cap }) {
        commandList->SetPipelineState(pso);
        ARC_PROFILE_COUNT("DrawCall");
        commandList->DrawIndexedInstanced(indexCount_, 1, 0, 0, 0);
    }
}

void PrimitiveMesh::DrawIdPass(uint32_t objectId) {
    if (!transformResource_) {
        return;
    }

    auto* pp = PrimitivePipeline::GetInstance();
    auto* cmd = pp->GetDxCore()->GetCommandList();

    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmd->SetGraphicsRootSignature(pp->GetIdRootSignature());
    cmd->SetPipelineState(pp->GetIdPipelineState());

    cmd->IASetVertexBuffers(0, 1, &vertexBufferView_);
    cmd->IASetIndexBuffer(&indexBufferView_);

    // VS CBV b0 = TransformationMatrix
    cmd->SetGraphicsRootConstantBufferView(PrimitivePipeline::kIdRootTransform, transformResource_->GetGPUVirtualAddress());
    // PS Root Constant b0 = objectId
    cmd->SetGraphicsRoot32BitConstant(PrimitivePipeline::kIdRootObjectId, objectId, 0);

    ARC_PROFILE_COUNT("DrawCall");
    cmd->DrawIndexedInstanced(indexCount_, 1, 0, 0, 0);
}

void PrimitiveMesh::DrawDistortionPass(uint32_t normalMapSrvIndex) {
    if (!transformResource_) {
        return;
    }
    EnsureDistortionMaterial();

    auto* pp = PrimitivePipeline::GetInstance();
    auto* cmd = pp->GetDxCore()->GetCommandList();

    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmd->SetGraphicsRootSignature(pp->GetRootSignature());
    cmd->SetPipelineState(pp->GetDistortionPipelineState());

    cmd->IASetVertexBuffers(0, 1, &vertexBufferView_);
    cmd->IASetIndexBuffer(&indexBufferView_);

    // [0] VS: TransformationMatrix (b0) — メイン用CBを共用
    cmd->SetGraphicsRootConstantBufferView(PrimitivePipeline::kRootTransform, transformResource_->GetGPUVirtualAddress());

    // [1] PS: Material (b0) — Distortion 専用 CB
    cmd->SetGraphicsRootConstantBufferView(PrimitivePipeline::kRootMaterial, distortionMaterialResource_->GetGPUVirtualAddress());

    // [2] PS: Texture (t0) — ノーマルマップ
    SRVManager* srvManager = pp->GetSRVManager();
    cmd->SetGraphicsRootDescriptorTable(PrimitivePipeline::kRootTexture, srvManager->GetGPUDescriptorHandle(normalMapSrvIndex));
    // [3] PS: t1 — Distortion パスでは未使用だがルートシグネチャ上必須。white1x1 をバインド。
    cmd->SetGraphicsRootDescriptorTable(PrimitivePipeline::kRootDissolveMask, srvManager->GetGPUDescriptorHandle(whiteSrvIndex_));

    ARC_PROFILE_COUNT("DrawCall");
    cmd->DrawIndexedInstanced(indexCount_, 1, 0, 0, 0);
}

void PrimitiveMesh::DrawDistortionPassPreview(uint32_t normalMapSrvIndex) {
    if (!transformPreviewResource_) {
        return;
    }
    EnsureDistortionMaterial();

    auto* pp = PrimitivePipeline::GetInstance();
    auto* cmd = pp->GetDxCore()->GetCommandList();

    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmd->SetGraphicsRootSignature(pp->GetRootSignature());
    cmd->SetPipelineState(pp->GetDistortionPipelineState());

    cmd->IASetVertexBuffers(0, 1, &vertexBufferView_);
    cmd->IASetIndexBuffer(&indexBufferView_);

    // VS CBV = プレビュー用 WVP
    cmd->SetGraphicsRootConstantBufferView(PrimitivePipeline::kRootTransform, transformPreviewResource_->GetGPUVirtualAddress());
    // PS CBV = Distortion 専用 Material
    cmd->SetGraphicsRootConstantBufferView(PrimitivePipeline::kRootMaterial, distortionMaterialResource_->GetGPUVirtualAddress());
    // PS SRV = ノーマルマップ
    SRVManager* srvManager = pp->GetSRVManager();
    cmd->SetGraphicsRootDescriptorTable(PrimitivePipeline::kRootTexture, srvManager->GetGPUDescriptorHandle(normalMapSrvIndex));
    // t1（未使用だが必須）→ white1x1
    cmd->SetGraphicsRootDescriptorTable(PrimitivePipeline::kRootDissolveMask, srvManager->GetGPUDescriptorHandle(whiteSrvIndex_));

    cmd->DrawIndexedInstanced(indexCount_, 1, 0, 0, 0);
}

void PrimitiveMesh::DrawBloomPass(float intensity) {
    DrawBloomPassImpl(transformResource_.Get(), intensity);
}

void PrimitiveMesh::DrawBloomPassPreview(float intensity) {
    DrawBloomPassImpl(transformPreviewResource_.Get(), intensity);
}

void PrimitiveMesh::DrawBloomPassImpl(ID3D12Resource* transformResource, float intensity) {
    if (!transformResource || !materialData_ || indexCount_ == 0 || vertexCount_ == 0) {
        return;
    }

    auto* pp = PrimitivePipeline::GetInstance();
    if (!bloomMaterialResource_) {
        bloomMaterialResource_ = pp->GetDxCore()->CreateBufferResource(sizeof(PrimitiveMaterial));
        bloomMaterialResource_->Map(0, nullptr, reinterpret_cast<void**>(&bloomMaterialData_));
    }
    // UV / ディゾルブ等は通常描画と同じ。色だけ強度倍（float RT なので 1 を超えて良い）
    *bloomMaterialData_ = *materialData_;
    bloomMaterialData_->color.x *= intensity;
    bloomMaterialData_->color.y *= intensity;
    bloomMaterialData_->color.z *= intensity;

    auto* cmd = pp->GetDxCore()->GetCommandList();
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmd->SetGraphicsRootSignature(pp->GetRootSignature());
    cmd->SetPipelineState(pp->GetBloomPipelineState());

    cmd->IASetVertexBuffers(0, 1, &vertexBufferView_);
    cmd->IASetIndexBuffer(&indexBufferView_);

    cmd->SetGraphicsRootConstantBufferView(PrimitivePipeline::kRootTransform, transformResource->GetGPUVirtualAddress());
    cmd->SetGraphicsRootConstantBufferView(PrimitivePipeline::kRootMaterial, bloomMaterialResource_->GetGPUVirtualAddress());
    SRVManager* srvManager = pp->GetSRVManager();
    cmd->SetGraphicsRootDescriptorTable(PrimitivePipeline::kRootTexture, srvManager->GetGPUDescriptorHandle(hasTexture_ ? textureSrvIndex_ : whiteSrvIndex_));
    cmd->SetGraphicsRootDescriptorTable(PrimitivePipeline::kRootDissolveMask, srvManager->GetGPUDescriptorHandle(hasDissolveMask_ ? dissolveMaskSrvIndex_ : whiteSrvIndex_));

    ARC_PROFILE_COUNT("DrawCall");
    cmd->DrawIndexedInstanced(indexCount_, 1, 0, 0, 0);
}

void PrimitiveMesh::DrawPreview() {
    if (!transformPreviewResource_) {
        return;
    }

    // パイプラインの事前設定
    PrimitivePipeline::GetInstance()->PreDraw(blendMode_, depthWrite_, cullBackface_);

    DirectXCore* dxCore = PrimitivePipeline::GetInstance()->GetDxCore();
    ID3D12GraphicsCommandList* commandList = dxCore->GetCommandList();

    commandList->IASetVertexBuffers(0, 1, &vertexBufferView_);
    commandList->IASetIndexBuffer(&indexBufferView_);

    // [0] VS: TransformationMatrix (b0) — プレビュー用CB
    commandList->SetGraphicsRootConstantBufferView(
        PrimitivePipeline::kRootTransform, transformPreviewResource_->GetGPUVirtualAddress());

    commandList->SetGraphicsRootConstantBufferView(
        PrimitivePipeline::kRootMaterial, materialResource_->GetGPUVirtualAddress());

    if (hasTexture_) {
        SRVManager* srvManager = PrimitivePipeline::GetInstance()->GetSRVManager();
        commandList->SetGraphicsRootDescriptorTable(
            PrimitivePipeline::kRootTexture, srvManager->GetGPUDescriptorHandle(textureSrvIndex_));
    }

    // [3] PS: ディゾルブマスク（t1）。未設定時は white1x1 を必ずバインド。
    {
        SRVManager* srvManager = PrimitivePipeline::GetInstance()->GetSRVManager();
        uint32_t maskIdx = hasDissolveMask_ ? dissolveMaskSrvIndex_ : whiteSrvIndex_;
        commandList->SetGraphicsRootDescriptorTable(PrimitivePipeline::kRootDissolveMask, srvManager->GetGPUDescriptorHandle(maskIdx));
    }

    commandList->DrawIndexedInstanced(indexCount_, 1, 0, 0, 0);
}

void PrimitiveMesh::DrawReflection(const Matrix4x4& mirroredView, const Matrix4x4& mirroredViewProjection, const Vector3& mirroredCameraPos) {
    if (!transformResource_ || indexCount_ == 0 || vertexCount_ == 0) {
        return;
    }
    EnsureReflectionTransform();

    // ビルボードは鏡像の視点基準で組む（鏡像の View で組むと、反射の中でも画面を向く）
    const Matrix4x4 worldMatrix = BuildWorldMatrixFromMatrices(mirroredView, mirroredCameraPos);
    transformReflectionData_->wvp = Multiply(worldMatrix, mirroredViewProjection);
    transformReflectionData_->world = worldMatrix;

    PrimitivePipeline::GetInstance()->PreDraw(blendMode_, depthWrite_, false);

    DirectXCore* dxCore = PrimitivePipeline::GetInstance()->GetDxCore();
    ID3D12GraphicsCommandList* commandList = dxCore->GetCommandList();
    commandList->IASetVertexBuffers(0, 1, &vertexBufferView_);
    commandList->IASetIndexBuffer(&indexBufferView_);

    commandList->SetGraphicsRootConstantBufferView(PrimitivePipeline::kRootTransform, transformReflectionResource_->GetGPUVirtualAddress());
    commandList->SetGraphicsRootConstantBufferView(PrimitivePipeline::kRootMaterial, materialResource_->GetGPUVirtualAddress());
    SRVManager* srvManager = PrimitivePipeline::GetInstance()->GetSRVManager();
    if (hasTexture_) {
        commandList->SetGraphicsRootDescriptorTable(PrimitivePipeline::kRootTexture, srvManager->GetGPUDescriptorHandle(textureSrvIndex_));
    }
    const uint32_t maskIdx = hasDissolveMask_ ? dissolveMaskSrvIndex_ : whiteSrvIndex_;
    commandList->SetGraphicsRootDescriptorTable(PrimitivePipeline::kRootDissolveMask, srvManager->GetGPUDescriptorHandle(maskIdx));

    ARC_PROFILE_COUNT("DrawCall");
    commandList->DrawIndexedInstanced(indexCount_, 1, 0, 0, 0);
}

void PrimitiveMesh::SetTexture(const std::string& textureFilePath) {
    TextureManager::GetInstance()->LoadTexture(textureFilePath);
    textureSrvIndex_ = TextureManager::GetInstance()->GetSrvIndex(textureFilePath);
    hasTexture_ = true;
}

void PrimitiveMesh::SetDissolveMask(const std::string& textureFilePath) {
    if (textureFilePath.empty()) {
        hasDissolveMask_ = false;
        return;
    }
    TextureManager::GetInstance()->LoadTexture(textureFilePath);
    dissolveMaskSrvIndex_ = TextureManager::GetInstance()->GetSrvIndex(textureFilePath);
    hasDissolveMask_ = true;
}

void PrimitiveMesh::CreateVertexResource(const MeshData& meshData) {
    DirectXCore* dxCore = PrimitivePipeline::GetInstance()->GetDxCore();

    vertexCount_ = static_cast<uint32_t>(meshData.vertices.size());
    size_t sizeInBytes = sizeof(MeshVertex) * vertexCount_;

    // 空メッシュガード：D3D12 は 0 サイズの CommittedResource を許容しないため
    // 最小 1 頂点分のバッファだけ確保し、描画側で vertexCount_=0 を見てスキップする
    if (sizeInBytes == 0) {
        sizeInBytes = sizeof(MeshVertex);
    }

    // バッファ作成
    vertexResource_ = dxCore->CreateBufferResource(sizeInBytes);

    // VBV
    vertexBufferView_.BufferLocation = vertexResource_->GetGPUVirtualAddress();
    vertexBufferView_.SizeInBytes = static_cast<UINT>(sizeInBytes);
    vertexBufferView_.StrideInBytes = sizeof(MeshVertex);

    // マップしてコピー
    MeshVertex* vertexData = nullptr;
    vertexResource_->Map(0, nullptr, reinterpret_cast<void**>(&vertexData));
    if (vertexCount_ > 0) {
        std::memcpy(vertexData, meshData.vertices.data(), sizeof(MeshVertex) * vertexCount_);
    }
    vertexResource_->Unmap(0, nullptr);
}

void PrimitiveMesh::CreateIndexResource(const MeshData& meshData) {
    DirectXCore* dxCore = PrimitivePipeline::GetInstance()->GetDxCore();

    indexCount_ = static_cast<uint32_t>(meshData.indices.size());
    size_t sizeInBytes = sizeof(uint32_t) * indexCount_;

    // 空メッシュガード
    if (sizeInBytes == 0) {
        sizeInBytes = sizeof(uint32_t);
    }

    // バッファ作成
    indexResource_ = dxCore->CreateBufferResource(sizeInBytes);

    // IBV
    indexBufferView_.BufferLocation = indexResource_->GetGPUVirtualAddress();
    indexBufferView_.SizeInBytes = static_cast<UINT>(sizeInBytes);
    indexBufferView_.Format = DXGI_FORMAT_R32_UINT;

    // マップしてコピー
    uint32_t* indexData = nullptr;
    indexResource_->Map(0, nullptr, reinterpret_cast<void**>(&indexData));
    if (indexCount_ > 0) {
        std::memcpy(indexData, meshData.indices.data(), sizeof(uint32_t) * indexCount_);
    }
    indexResource_->Unmap(0, nullptr);
}

void PrimitiveMesh::CreateTransformResource() {
    DirectXCore* dxCore = PrimitivePipeline::GetInstance()->GetDxCore();

    // メイン用
    transformResource_ = dxCore->CreateBufferResource(sizeof(TransformationMatrix));
    transformResource_->Map(0, nullptr, reinterpret_cast<void**>(&transformData_));
    // 最初の Update までは描かれないよう 0 行列を書き込む（単位行列だと画面の真ん中に大きく出る）
    transformData_->wvp = MakeZero4x4();
    transformData_->world = MakeZero4x4();
}

void PrimitiveMesh::EnsurePreviewTransform() {
    if (transformPreviewResource_) {
        return;
    }
    // プレビュー用（同じインスタンスを別カメラで描画するため）
    transformPreviewResource_ = PrimitivePipeline::GetInstance()->GetDxCore()->CreateBufferResource(sizeof(TransformationMatrix));
    transformPreviewResource_->Map(0, nullptr, reinterpret_cast<void**>(&transformPreviewData_));
    transformPreviewData_->wvp = MakeZero4x4();
    transformPreviewData_->world = MakeZero4x4();
}

void PrimitiveMesh::EnsureReflectionTransform() {
    if (transformReflectionResource_) {
        return;
    }
    transformReflectionResource_ = PrimitivePipeline::GetInstance()->GetDxCore()->CreateBufferResource(sizeof(TransformationMatrix));
    transformReflectionResource_->Map(0, nullptr, reinterpret_cast<void**>(&transformReflectionData_));
}

void PrimitiveMesh::CreateMaterialResource() {
    DirectXCore* dxCore = PrimitivePipeline::GetInstance()->GetDxCore();

    materialResource_ = dxCore->CreateBufferResource(sizeof(PrimitiveMaterial));
    materialResource_->Map(0, nullptr, reinterpret_cast<void**>(&materialData_));

    materialData_->color = color_;
    materialData_->enableLighting = 0;
    materialData_->alphaReference = alphaReference_;
    materialData_->samplerMode = samplerMode_;
    materialData_->padding = 0.0f;
    materialData_->uvTransform = MakeIdentity4x4();
    materialData_->cameraPos = { 0.0f, 0.0f, 0.0f };
    materialData_->viewAngleFadePower = 0.0f;
    materialData_->dissolveEnable = 0;
    materialData_->dissolveThreshold = 0.0f;
    materialData_->dissolveEdgeEnable = 0;
    materialData_->dissolveEdgeWidth = kDefaultDissolveEdgeWidth;
    materialData_->dissolveEdgeColor = { 1.0f, kDefaultDissolveEdgeColorG, kDefaultDissolveEdgeColorB, 1.0f };
    materialData_->slice = SliceConstants{};

    // t1 既定マスク（white1x1）を確保。マスク未設定でも t1 は常にバインドする必要があるため。
    TextureManager::GetInstance()->LoadTexture(DefaultTextures::kWhite);
    whiteSrvIndex_ = TextureManager::GetInstance()->GetSrvIndex(DefaultTextures::kWhite);
}

void PrimitiveMesh::EnsureDistortionMaterial() {
    if (distortionMaterialResource_) {
        return;
    }
    // Distortion 用 CB（PS の Material と同じレイアウト、独立した uvTransform を持つ）
    distortionMaterialResource_ = PrimitivePipeline::GetInstance()->GetDxCore()->CreateBufferResource(sizeof(PrimitiveMaterial));
    distortionMaterialResource_->Map(0, nullptr, reinterpret_cast<void**>(&distortionMaterialData_));

    distortionMaterialData_->color = { 1.0f, 1.0f, 1.0f, 1.0f };
    distortionMaterialData_->enableLighting = 0;
    distortionMaterialData_->alphaReference = 0.0f;
    distortionMaterialData_->samplerMode = 0; // Wrap U/V（タイル前提）
    distortionMaterialData_->padding = 0.0f;
    distortionMaterialData_->uvTransform = MakeIdentity4x4();
    distortionMaterialData_->cameraPos = { 0.0f, 0.0f, 0.0f };
    distortionMaterialData_->viewAngleFadePower = 0.0f;
    distortionMaterialData_->dissolveEnable = 0; // Distortion パスではディゾルブ無効
    distortionMaterialData_->dissolveThreshold = 0.0f;
    distortionMaterialData_->dissolveEdgeEnable = 0;
    distortionMaterialData_->dissolveEdgeWidth = 0.0f;
    distortionMaterialData_->dissolveEdgeColor = { 0.0f, 0.0f, 0.0f, 0.0f };
    // 作ったフレームの描画から今の UV・強さで描く
    WriteDistortionMaterial();
}

} // namespace ArcanaEngine
