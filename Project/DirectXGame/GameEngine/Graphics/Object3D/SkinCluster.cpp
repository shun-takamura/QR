#include "SkinCluster.h"
#include "Skeleton.h"
#include "ModelInstance.h"
#include "AnimatedModelInstance.h"
#include "DirectXCore.h"
#include "SRVManager.h"
#include "MathUtility.h"
#include "AssetLocator.h"
#include "DStorageManager.h"
#include "MeshAssetReader.h"
#include <algorithm>
#include <cstring>
#include <cassert>

namespace ArcanaEngine {

namespace {
    /// <summary>
    /// DStorage 経路では palette / IBM を .skel 順にして影響度バッファ (.mesh の skin
    /// セクション = .skel index 参照) と一致させる。skeleton.joints は CreateSkeleton の
    /// DFS で別順になるため、skel-index → skeleton-index の remap を作って毎フレームの
    /// palette 更新時に lookup する。
    /// </summary>
    /// <param name="skinCluster">remap を入れる先</param>
    /// <param name="skeleton">スケルトン</param>
    /// <param name="model">モデル（.skel の関節名を持つ）</param>
    /// <param name="useDS">DStorage 経路か</param>
    void BuildJointRemap(SkinCluster& skinCluster, const Skeleton& skeleton, AnimatedModelInstance* model, bool useDS) {
        const auto& jointNames = model->GetJointNames();
        if (!useDS || jointNames.empty()) {
            return;
        }
        skinCluster.jointSkelToSkeletonRemap.resize(jointNames.size(), 0);
        for (size_t i = 0; i < jointNames.size(); ++i) {
            auto it = skeleton.jointMap.find(jointNames[i]);
            skinCluster.jointSkelToSkeletonRemap[i] =
                (it != skeleton.jointMap.end()) ? it->second : 0;
        }
    }

    /// <summary>palette（UPLOAD heap, 毎フレーム CPU から書く）と SRV、同じ数の InverseBindPose を作る</summary>
    /// <param name="skinCluster">作る先</param>
    /// <param name="dxCore">バッファを作る DirectXCore</param>
    /// <param name="srvManager">SRV を作る所</param>
    /// <param name="paletteCount">関節の数</param>
    void CreatePalette(SkinCluster& skinCluster, DirectXCore* dxCore, SRVManager* srvManager, size_t paletteCount) {
        skinCluster.paletteResource = dxCore->CreateBufferResource(
            sizeof(WellForGPU) * paletteCount);
        WellForGPU* mappedPalette = nullptr;
        skinCluster.paletteResource->Map(0, nullptr, reinterpret_cast<void**>(&mappedPalette));
        skinCluster.mappedPalette = { mappedPalette, paletteCount };

        skinCluster.paletteSrvIndex = srvManager->Allocate();
        srvManager->CreateSRVForStructuredBuffer(
            skinCluster.paletteSrvIndex,
            skinCluster.paletteResource.Get(),
            UINT(paletteCount),
            sizeof(WellForGPU));

        // InverseBindPoseMatrix を初期化 (palette と同じ size)
        skinCluster.inverseBindPoseMatrices.resize(paletteCount);
        std::generate(
            skinCluster.inverseBindPoseMatrices.begin(),
            skinCluster.inverseBindPoseMatrices.end(),
            MakeIdentity4x4);
    }

    /// <summary>頂点ごとの影響度（関節番号と重み）のバッファと SRV を作る</summary>
    /// <param name="skinCluster">作る先</param>
    /// <param name="dxCore">バッファを作る DirectXCore</param>
    /// <param name="srvManager">SRV を作る所</param>
    /// <param name="model">モデル</param>
    /// <param name="useDS">DStorage 経路か</param>
    /// <param name="numVertices">頂点の数</param>
    void CreateInfluence(SkinCluster& skinCluster, DirectXCore* dxCore, SRVManager* srvManager,
        AnimatedModelInstance* model, bool useDS, uint32_t numVertices) {
        if (useDS && model->GetSharedInfluenceResource()) {
            // 同じメッシュのインスタンスで共有（AnimatedMeshCache が読み込み済み。骨の並びに依らない）
            skinCluster.influenceResource = model->GetSharedInfluenceResource();
            skinCluster.mappedInfluence = {};
        } else if (useDS) {
            // pack 内 .mesh の skin セクションを DStorage で DEFAULT heap に直接ロード。
            // .mesh の skin レイアウトは VertexInfluence と一致 (jointIndices[4], weights[4])。
            const size_t infBytes = sizeof(VertexInfluence) * numVertices;
            skinCluster.influenceResource = MeshAssetReader::CreateDirectStorageBuffer(dxCore, infBytes);
            if (model->HasSkinning()) {
                MeshAssetReader::EnqueueMeshSection(model->GetMeshFilePath(), model->GetSkinFileOffset(),
                    infBytes, skinCluster.influenceResource.Get());
                DStorageManager::GetInstance()->SubmitAndWait();
            }
            // mappedInfluence は DStorage 経路では使えない（DEFAULT heap）
            skinCluster.mappedInfluence = {};
        } else {
            skinCluster.influenceResource = dxCore->CreateBufferResource(
                sizeof(VertexInfluence) * numVertices);
            VertexInfluence* mappedInfluence = nullptr;
            skinCluster.influenceResource->Map(0, nullptr, reinterpret_cast<void**>(&mappedInfluence));
            std::memset(mappedInfluence, 0, sizeof(VertexInfluence) * numVertices);
            skinCluster.mappedInfluence = { mappedInfluence, numVertices };
        }

        skinCluster.influenceSrvIndex = srvManager->Allocate();
        srvManager->CreateSRVForStructuredBuffer(
            skinCluster.influenceSrvIndex,
            skinCluster.influenceResource.Get(),
            numVertices,
            sizeof(VertexInfluence));
    }

    /// <summary>CS の入力にする頂点の SRV を作る（DStorage 経路はモデルの頂点バッファを共用）</summary>
    /// <param name="skinCluster">作る先</param>
    /// <param name="dxCore">バッファを作る DirectXCore</param>
    /// <param name="srvManager">SRV を作る所</param>
    /// <param name="model">モデル</param>
    /// <param name="useDS">DStorage 経路か</param>
    /// <param name="numVertices">頂点の数</param>
    void CreateInputVertices(SkinCluster& skinCluster, DirectXCore* dxCore, SRVManager* srvManager,
        AnimatedModelInstance* model, bool useDS, uint32_t numVertices) {
        ID3D12Resource* source = nullptr;
        if (useDS) {
            // AnimatedModelInstance の vertexResource_ をそのまま SRV として共用
            // (DStorage 経路では DEFAULT heap 上にあり、暗黙プロモーションで CS 読み可)
            skinCluster.inputVertexResource = nullptr;  // 所有しない（共用）
            source = model->GetVertexResource();
        } else {
            skinCluster.inputVertexResource = dxCore->CreateBufferResource(
                sizeof(VertexData) * numVertices);
            VertexData* mapped = nullptr;
            skinCluster.inputVertexResource->Map(0, nullptr, reinterpret_cast<void**>(&mapped));
            std::memcpy(mapped, model->GetModelData().vertices.data(), sizeof(VertexData) * numVertices);
            skinCluster.inputVertexResource->Unmap(0, nullptr);
            source = skinCluster.inputVertexResource.Get();
        }
        skinCluster.inputVertexSrvIndex = srvManager->Allocate();
        srvManager->CreateSRVForStructuredBuffer(
            skinCluster.inputVertexSrvIndex,
            source,
            numVertices,
            sizeof(VertexData));
    }

    /// <summary>CS の出力（スキニング結果の UAV と、描画に使う VBV）と、CS 用の CBV を作る</summary>
    /// <param name="skinCluster">作る先</param>
    /// <param name="dxCore">バッファを作る DirectXCore</param>
    /// <param name="srvManager">UAV を作る所</param>
    /// <param name="numVertices">頂点の数</param>
    void CreateSkinnedOutput(SkinCluster& skinCluster, DirectXCore* dxCore, SRVManager* srvManager, uint32_t numVertices) {
        skinCluster.skinnedVertexResource = dxCore->CreateUavBufferResource(
            sizeof(VertexData) * numVertices);
        skinCluster.skinnedVertexState = D3D12_RESOURCE_STATE_COMMON;

        skinCluster.skinnedVertexUavIndex = srvManager->Allocate();
        srvManager->CreateUAVForStructuredBuffer(
            skinCluster.skinnedVertexUavIndex,
            skinCluster.skinnedVertexResource.Get(),
            numVertices,
            sizeof(VertexData));

        skinCluster.skinnedVertexBufferView.BufferLocation =
            skinCluster.skinnedVertexResource->GetGPUVirtualAddress();
        skinCluster.skinnedVertexBufferView.SizeInBytes =
            UINT(sizeof(VertexData) * numVertices);
        skinCluster.skinnedVertexBufferView.StrideInBytes = sizeof(VertexData);

        // CS 用 CBV: SkinningInformation
        skinCluster.skinningInformationResource = dxCore->CreateBufferResource(
            sizeof(SkinningInformationForGPU));
        skinCluster.skinningInformationResource->Map(
            0, nullptr, reinterpret_cast<void**>(&skinCluster.mappedSkinningInformation));
        skinCluster.mappedSkinningInformation->numVertices = numVertices;
    }

    /// <summary>InverseBindPose を入れる。DStorage 経路は .skel の値を写し、それ以外は関節の重みを頂点ごとの影響度に展開する</summary>
    /// <param name="skinCluster">入れる先</param>
    /// <param name="skeleton">スケルトン</param>
    /// <param name="model">モデル</param>
    /// <param name="useDS">DStorage 経路か</param>
    void FillBindPoseAndInfluence(SkinCluster& skinCluster, const Skeleton& skeleton, AnimatedModelInstance* model, bool useDS) {
        if (useDS) {
            // .skel から取得済みの IBM 配列を joint-index 順にコピー
            const auto& ibms = model->GetJointInverseBindMatrices();
            const size_t n = std::min(ibms.size(), skinCluster.inverseBindPoseMatrices.size());
            for (size_t i = 0; i < n; ++i) {
                skinCluster.inverseBindPoseMatrices[i] = ibms[i];
            }
            return;
        }
        // 既存パス: skinClusterData (joint→weights) を per-vertex Influence に展開
        for (const auto& jointWeight : model->GetModelData().skinClusterData) {
            auto it = skeleton.jointMap.find(jointWeight.first);
            if (it == skeleton.jointMap.end()) {
                continue;
            }

            int32_t jointIndex = it->second;
            skinCluster.inverseBindPoseMatrices[jointIndex] = jointWeight.second.inverseBindPoseMatrix;

            for (const auto& vertexWeight : jointWeight.second.vertexWeights) {
                auto& currentInfluence = skinCluster.mappedInfluence[vertexWeight.vertexIndex];
                for (uint32_t index = 0; index < kNumMaxInfluence; ++index) {
                    if (currentInfluence.weights[index] == 0.0f) {
                        currentInfluence.weights[index] = vertexWeight.weight;
                        currentInfluence.jointIndices[index] = jointIndex;
                        break;
                    }
                }
            }
        }
    }
}

SkinCluster CreateSkinCluster(
    DirectXCore* dxCore,
    SRVManager* srvManager,
    const Skeleton& skeleton,
    AnimatedModelInstance* model)
{
    assert(model);
    SkinCluster skinCluster;

    const bool useDS = model->UseDirectStorage();
    const uint32_t numVertices = useDS
        ? model->GetVertexCount()
        : static_cast<uint32_t>(model->GetModelData().vertices.size());
    skinCluster.numVertices = numVertices;

    BuildJointRemap(skinCluster, skeleton, model, useDS);
    const size_t paletteCount = !skinCluster.jointSkelToSkeletonRemap.empty()
        ? skinCluster.jointSkelToSkeletonRemap.size()
        : skeleton.joints.size();

    CreatePalette(skinCluster, dxCore, srvManager, paletteCount);
    CreateInfluence(skinCluster, dxCore, srvManager, model, useDS, numVertices);
    CreateInputVertices(skinCluster, dxCore, srvManager, model, useDS, numVertices);
    CreateSkinnedOutput(skinCluster, dxCore, srvManager, numVertices);
    FillBindPoseAndInfluence(skinCluster, skeleton, model, useDS);
    return skinCluster;
}

void UpdateSkinCluster(SkinCluster& skinCluster, const Skeleton& skeleton)
{
    const auto& remap = skinCluster.jointSkelToSkeletonRemap;
    const size_t count = !remap.empty() ? remap.size() : skeleton.joints.size();

    for (size_t i = 0; i < count; ++i) {
        // remap がある場合は palette[i] が .skel index i に対応し、
        // 対応する skeleton.joints のアニメ済み skeletonSpaceMatrix を引いてくる。
        const size_t skeletonIdx = !remap.empty() ? static_cast<size_t>(remap[i]) : i;
        if (skeletonIdx >= skeleton.joints.size()) {
            continue;
        }

        // T_i = B_i^-1 * S_i
        skinCluster.mappedPalette[i].skeletonSpaceMatrix = Multiply(
            skinCluster.inverseBindPoseMatrices[i],
            skeleton.joints[skeletonIdx].skeletonSpaceMatrix);

        // 法線用：InverseTranspose
        skinCluster.mappedPalette[i].skeletonSpaceInverseTransposeMatrix =
            Transpose(Inverse(skinCluster.mappedPalette[i].skeletonSpaceMatrix));
    }
}

} // namespace ArcanaEngine
