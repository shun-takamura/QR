#include "AnimatedObject3DInstance.h"
#include "imgui.h"
#include "DefaultTextures.h"
#include <cmath>
#include <algorithm>
#include "PrimitiveMesh.h"
#include "PrimitiveGenerator.h"
#include "LineRenderer.h"
#include "SRVManager.h"
#include "SkinningComputeManager.h"
#include "LightManager.h"
#include "Object3DManager.h"
#include "AnimatedModelInstance.h"
#include "Material.h"
#include "TextureManager.h"
#include "EditorDropPayload.h"  // MATERIAL_DROP / ANIM_DROP / SPRITE_DROP 等の D&D ペイロード

namespace ArcanaEngine {

namespace {
    // ジョイント表示の球の分割数
    constexpr uint32_t kJointSphereDivisions = 8;
    // 先頭の頂点のウェイトの合計がこれ未満ならスキニングなし（剛体アニメーション）とみなす
    constexpr float kRigidWeightThreshold = 0.001f;
    // スキニング CS の 1 スレッドグループの頂点数と、切り上げのために足す数（グループの頂点数 − 1）
    constexpr uint32_t kSkinningThreadGroupSize = 1024;
    constexpr uint32_t kSkinningThreadGroupRoundUp = 1023;
    // 定数バッファを 256 バイト境界へ切り上げるためのマスク
    constexpr int kConstantBufferAlignMask = 255;
    // カメラ CB の最初の位置の手前への距離 [m]（Z = −この値）
    constexpr float kDefaultCameraDistance = 10.0f;
}

AnimatedObject3DInstance::~AnimatedObject3DInstance()
{
    FreeSkinClusterDescriptors();
}

void AnimatedObject3DInstance::FreeSkinClusterDescriptors()
{
    // スキニング用に確保した 4 つの番号を返す。シーンごとに作られるので、返さないと SRV の枠が尽きてモデルが消える
    if (!hasSkinCluster_ || !srvManager_) {
        return;
    }
    srvManager_->Free(skinCluster_.paletteSrvIndex);
    srvManager_->Free(skinCluster_.influenceSrvIndex);
    srvManager_->Free(skinCluster_.inputVertexSrvIndex);
    srvManager_->Free(skinCluster_.skinnedVertexUavIndex);
    hasSkinCluster_ = false;
}

void AnimatedObject3DInstance::Initialize(Object3DManager* object3DManager,
    SkinningComputeManager* skinningComputeManager,
    DirectXCore* dxCore,
    SRVManager* srvManager,
    AnimatedModelInstance* animatedModel,
    const std::string& name)
{
    // 作り直しのときは前のスキニングの番号を返してから確保する
    FreeSkinClusterDescriptors();
    object3DManager_ = object3DManager;
    skinningComputeManager_ = skinningComputeManager;
    srvManager_ = srvManager;
    animatedModelInstance_ = animatedModel;

    if (name.empty()) {
        name_ = "AnimatedObject";
    } else {
        name_ = name;
    }

    camera_ = object3DManager_->GetDefaultCamera();

    CreateTransformationMatrixResource(dxCore);
    CreateCameraResource(dxCore);

    transform_ = {
        {1.0f, 1.0f, 1.0f},
        {0.0f, 0.0f, 0.0f},
        {0.0f, 0.0f, 0.0f}
    };

    // Skeleton構築
    if (animatedModelInstance_) {
        skeleton_ = CreateSkeleton(animatedModelInstance_->GetModelData().rootNode);
        hasSkeleton_ = true;

        // SkinCluster構築
        skinCluster_ = CreateSkinCluster(
            dxCore,
            srvManager,
            skeleton_,
            animatedModelInstance_);
        hasSkinCluster_ = true;
    }
    // 骨のデバッグ表示の球は表示を付けたときに作る（EnsureDebugSpheres）。
    // 関節ごとに GPU バッファを 4 つ作るので、ここで作るとシーンの読み込みが数十 ms 重くなっていた（16 番 F7）
}

#ifdef USE_IMGUI
void AnimatedObject3DInstance::EnsureDebugSpheres()
{
    if (debugSpheres_.size() == skeleton_.joints.size()) {
        return;
    }
    debugSpheres_.clear();
    debugSpheres_.resize(skeleton_.joints.size());
    for (size_t i = 0; i < skeleton_.joints.size(); ++i) {
        debugSpheres_[i] = std::make_unique<PrimitiveMesh>();
        MeshData sphereMesh = PrimitiveGenerator::CreateSphere(jointSphereRadius_, kJointSphereDivisions);
        debugSpheres_[i]->Initialize(sphereMesh);
        debugSpheres_[i]->SetBlendMode(PrimitivePipeline::kBlendModeNone);
        debugSpheres_[i]->SetDepthWrite(true);
        debugSpheres_[i]->SetTexture(DefaultTextures::kWhite);
    }
}
#endif

void AnimatedObject3DInstance::PlayAnimation(const std::string& animPath, float fadeTime)
{
    if (!animatedModelInstance_) {
        return;
    }
    if (animPath.empty()) {
        return;
    }

    if (fadeTime > 0.0f) {
        // 現在のアニメを snapshot して旧クリップ側に。フェード中の再ドロップは prev を上書き
        prevAnimation_ = animatedModelInstance_->GetAnimation();
        prevAnimationTime_ = animationTime_;
        hasPrevAnimation_ = (prevAnimation_.duration > 0.0f);
        // SetLoop / SetPlaybackSpeed は PlayAnimation の後に呼ばれるので、ここではまだ旧クリップの値
        prevLoop_ = isLoop_;
        prevPlaybackSpeed_ = playbackSpeed_;
        fadeTimer_ = 0.0f;
        fadeDuration_ = fadeTime;
    } else {
        hasPrevAnimation_ = false;
        prevAnimation_ = Animation{};
        fadeTimer_ = 0.0f;
        fadeDuration_ = 0.0f;
    }

    animatedModelInstance_->ReplaceAnimation(animPath);
    animationTime_ = 0.0f;
    isPlaying_ = true;
}

void AnimatedObject3DInstance::Update(float deltaTime)
{
    // このフレームのスキニングはまだ未実行。シャドウパス or メイン描画のどちらか1回だけ走らせる。
    skinningDispatchedThisFrame_ = false;

    // アニメーション再生時刻の更新
    if (animatedModelInstance_ && isPlaying_) {
        animationTime_ += deltaTime * playbackSpeed_;
        const Animation& animation = animatedModelInstance_->GetAnimation();
        if (isLoop_) {
            animationTime_ = std::fmod(animationTime_, animation.duration);
            if (animationTime_ < 0.0f) {
                animationTime_ += animation.duration;
            }
        } else {
            if (animationTime_ >= animation.duration) {
                animationTime_ = animation.duration;
                isPlaying_ = false;
            }
        }
    }

    // フェード中は旧アニメーションの時刻も進める（自然に動き続けて見せる）
    if (hasPrevAnimation_) {
        prevAnimationTime_ += deltaTime * prevPlaybackSpeed_;
        if (prevAnimation_.duration > 0.0f) {
            if (prevLoop_) {
                prevAnimationTime_ = std::fmod(prevAnimationTime_, prevAnimation_.duration);
                if (prevAnimationTime_ < 0.0f) {
                    prevAnimationTime_ += prevAnimation_.duration;
                }
            } else {
                // ループしないクリップは最後のコマで止める
                prevAnimationTime_ = std::clamp(prevAnimationTime_, 0.0f, prevAnimation_.duration);
            }
        }
        fadeTimer_ += deltaTime;
        if (fadeTimer_ >= fadeDuration_) {
            // フェード完了 → 旧アニメ破棄
            hasPrevAnimation_ = false;
            prevAnimation_ = Animation{};
            fadeTimer_ = 0.0f;
            fadeDuration_ = 0.0f;
        }
    }

    // SkeletonにAnimationを適用しSkeleton全体を更新
    if (animatedModelInstance_ && hasSkeleton_) {
        if (hasPrevAnimation_ && fadeDuration_ > 0.0f) {
            const float w = fadeTimer_ / fadeDuration_;
            ApplyAnimationBlended(skeleton_,
                prevAnimation_, prevAnimationTime_,
                animatedModelInstance_->GetAnimation(), animationTime_,
                w);
        } else {
            ApplyAnimation(skeleton_, animatedModelInstance_->GetAnimation(), animationTime_);
        }
        UpdateSkeleton(skeleton_);

        // SkinClusterの更新
        if (hasSkinCluster_) {
            UpdateSkinCluster(skinCluster_, skeleton_);
        }
    }

    Matrix4x4 worldMatrix = hasWorldOverride_ ? worldOverride_ : MakeAffineMatrix(transform_);

    // Skinning用Boneがないモデルの場合、rootJointのskeletonSpaceMatrixを掛ける
    // ノードアニメーションを反映するため
    if (hasSkeleton_ && !skeleton_.joints.empty()) {
        // 先頭頂点のweightが0 = Skinningなしモデルと判定
        bool isRigidAnimation = false;
        if (hasSkinCluster_ && !skinCluster_.mappedInfluence.empty()) {
            const auto& inf = skinCluster_.mappedInfluence[0];
            float totalWeight = inf.weights[0] + inf.weights[1] + inf.weights[2] + inf.weights[3];
            isRigidAnimation = (totalWeight < kRigidWeightThreshold);
        } else if (animatedModelInstance_ && animatedModelInstance_->UseDirectStorage()) {
            // DStorage 経路では mappedInfluence が CPU 不可視。.mesh ヘッダのフラグで判定。
            isRigidAnimation = !animatedModelInstance_->HasSkinning();
        }

        if (isRigidAnimation) {
            // Skinningなし：rootJointのskeletonSpaceMatrixをworldMatrixに掛ける
            const Matrix4x4& rootMatrix = skeleton_.joints[skeleton_.root].skeletonSpaceMatrix;
            worldMatrix = Multiply(rootMatrix, worldMatrix);
        }
    }

    Matrix4x4 worldViewProjectionMatrix;
    if (camera_) {
        const Matrix4x4& viewProjectionMatrix = camera_->GetViewProjectionMatrix();
        worldViewProjectionMatrix = Multiply(worldMatrix, viewProjectionMatrix);
        cameraData_->worldPosition = camera_->GetTranslate();
    } else {
        // カメラが無いと画面に置けないので描かない（World をそのまま入れると画面の前に出る）
        worldViewProjectionMatrix = MakeZero4x4();
    }

    worldMatrix_ = worldMatrix;
    transformationMatrixData_->world = worldMatrix;
    transformationMatrixData_->wvp = worldViewProjectionMatrix;
    transformationMatrixData_->worldInverseTranspose = Transpose(Inverse(worldMatrix));

    // 割るときの半分ごとの変換行列
    if (slice_.IsSplit()) {
        slice_.WriteHalfTransforms(worldMatrix, camera_);
    }
}

void AnimatedObject3DInstance::DispatchSkinning(DirectXCore* dxCore)
{
    if (!skinningComputeManager_ || !hasSkinCluster_ || !animatedModelInstance_) {
        return;
    }

    // 1フレームに1回だけ実行（シャドウパス先行Dispatchとメイン描画の二重実行を防ぐ）。
    // 同一フレーム内ではスケルトンが変わらないため再計算は不要。
    if (skinningDispatchedThisFrame_) {
        return;
    }
    skinningDispatchedThisFrame_ = true;

    auto* commandList = dxCore->GetCommandList();

    // skinnedVertexResourceを書き込み可能なStateへ遷移
    if (skinCluster_.skinnedVertexState != D3D12_RESOURCE_STATE_UNORDERED_ACCESS) {
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
        barrier.Transition.pResource = skinCluster_.skinnedVertexResource.Get();
        barrier.Transition.StateBefore = skinCluster_.skinnedVertexState;
        barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        commandList->ResourceBarrier(1, &barrier);
        skinCluster_.skinnedVertexState = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    }

    // Compute用のRootSignature/PSOを設定
    skinningComputeManager_->DispatchSetting();

    // RootParam設定
    commandList->SetComputeRootDescriptorTable(
        SkinningComputeManager::kRootPalette, srvManager_->GetGPUDescriptorHandle(skinCluster_.paletteSrvIndex));
    commandList->SetComputeRootDescriptorTable(
        SkinningComputeManager::kRootInputVertex, srvManager_->GetGPUDescriptorHandle(skinCluster_.inputVertexSrvIndex));
    commandList->SetComputeRootDescriptorTable(
        SkinningComputeManager::kRootInfluence, srvManager_->GetGPUDescriptorHandle(skinCluster_.influenceSrvIndex));
    commandList->SetComputeRootDescriptorTable(
        SkinningComputeManager::kRootOutputVertex, srvManager_->GetGPUDescriptorHandle(skinCluster_.skinnedVertexUavIndex));
    commandList->SetComputeRootConstantBufferView(
        SkinningComputeManager::kRootSkinningInfo, skinCluster_.skinningInformationResource->GetGPUVirtualAddress());

    // Dispatch（1024頂点ずつ処理。切り上げ）
    const uint32_t threadGroupCount = (skinCluster_.numVertices + kSkinningThreadGroupRoundUp) / kSkinningThreadGroupSize;
    commandList->Dispatch(threadGroupCount, 1, 1);

    // 描画でVBVとして読めるStateへ遷移
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    barrier.Transition.pResource = skinCluster_.skinnedVertexResource.Get();
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    commandList->ResourceBarrier(1, &barrier);
    skinCluster_.skinnedVertexState = D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER;
}

void AnimatedObject3DInstance::Draw(DirectXCore* dxCore)
{
    if (!visible_) {
        return;
    }
#ifdef _DEBUG
    if (!visibleInEditor_) {
        return;
    }
#endif
    if (!animatedModelInstance_ || !hasSkinCluster_ || !skinningComputeManager_) {
        return;
    }

    // CS実行（バリア込み）
    DispatchSkinning(dxCore);

    // Object3DManagerのRootSignature/PSOへ切替
    ID3D12PipelineState* bodyPipelineState = nullptr;
    if (object3DManager_) {
        dxCore->GetCommandList()->SetGraphicsRootSignature(
            object3DManager_->GetRootSignature()
        );

        // スキニングのモデルは地形の層を持たないので、地形のシェーダーは使わない
        const Object3DManager::ShaderType shaderType =
            Object3DManager::SelectShaderType(animatedModelInstance_->GetMaterialPointer(), false);
        bodyPipelineState = object3DManager_->GetPipelineState(shaderType);
        dxCore->GetCommandList()->SetPipelineState(bodyPipelineState);
    }

    // RootParam[1] TransformationMatrix
    dxCore->GetCommandList()->SetGraphicsRootConstantBufferView(
        Object3DManager::kRootTransform, transformationMatrixResource_->GetGPUVirtualAddress()
    );

    // RootParam[4] Camera
    dxCore->GetCommandList()->SetGraphicsRootConstantBufferView(
        Object3DManager::kRootCamera, cameraResource_->GetGPUVirtualAddress()
    );

    LightManager::GetInstance()->BindLights(dxCore->GetCommandList());

    // 環境マップは必ずバインドする（PSのvalidationが要求するため）
    if (object3DManager_) {
        const std::string& envPath = object3DManager_->GetEnvironmentTexturePath();
        if (!envPath.empty()) {
            dxCore->GetCommandList()->SetGraphicsRootDescriptorTable(
                Object3DManager::kRootEnvironmentMap, TextureManager::GetInstance()->GetSrvHandleGPU(envPath)
            );
        }
        // 上でルートシグネチャを貼り直している＝Object3DManager::DrawSetting のバインドは
        // 全部無効化されているので、フォグ(b6)とシャドウ(b5/t3)と雲(b7/t5)とハイトマップ(t4)はここで貼り直す必要がある。
        object3DManager_->BindFog(dxCore->GetCommandList());
        object3DManager_->BindShadow(dxCore->GetCommandList());
        object3DManager_->BindCloud(dxCore->GetCommandList());
        object3DManager_->BindHeightMapFallback(dxCore->GetCommandList());
        object3DManager_->BindSliceDefault(dxCore->GetCommandList());
    }

    // Skinning済みVBVで描画。切断していなければそのまま 1 回、割るときは半分ごとに切り口→本体の順に描く
    if (!object3DManager_) {
        animatedModelInstance_->DrawSkinning(dxCore, skinCluster_);
        return;
    }
    ObjectSliceState::DrawSlots slots;
    slots.body = bodyPipelineState;
    slots.mark = object3DManager_->GetPipelineState(Object3DManager::kShaderSliceMark);
    slots.cap = object3DManager_->GetPipelineState(Object3DManager::kShaderSliceCap);
    slice_.DrawSliced(dxCore->GetCommandList(), *object3DManager_, slots,
        transformationMatrixResource_->GetGPUVirtualAddress(),
        [&]() { animatedModelInstance_->DrawSkinning(dxCore, skinCluster_); });
}

void AnimatedObject3DInstance::SetSlice(const SliceParams& slice)
{
    if (!object3DManager_) {
        return;
    }
    slice_.Set(object3DManager_->GetDxCore(), slice);
}

void AnimatedObject3DInstance::ClearSlice()
{
    slice_.Clear();
}

void AnimatedObject3DInstance::DrawReflection(DirectXCore* dxCore,
    D3D12_GPU_VIRTUAL_ADDRESS reflectionViewProjAddress,
    D3D12_GPU_VIRTUAL_ADDRESS reflectionCameraAddress)
{
    if (!visible_) {
        return;
    }
#ifdef _DEBUG
    if (!visibleInEditor_) {
        return;
    }
#endif
    if (!animatedModelInstance_ || !hasSkinCluster_ || !skinningComputeManager_ || !object3DManager_) {
        return;
    }

    // 反射のパスはシーン描画の最初なので、ここで今フレームのスキニングを済ませる（本編の Draw では二重に回らない）
    DispatchSkinning(dxCore);

    auto* cmd = dxCore->GetCommandList();
    const Object3DManager::ShaderType shaderType =
        Object3DManager::SelectShaderType(animatedModelInstance_->GetMaterialPointer(), false);
    cmd->SetPipelineState(object3DManager_->GetReflectionPipelineState(shaderType));

    cmd->SetGraphicsRootConstantBufferView(Object3DManager::kRootTransform, transformationMatrixResource_->GetGPUVirtualAddress());
    cmd->SetGraphicsRootConstantBufferView(Object3DManager::kRootCamera, reflectionCameraAddress);
    cmd->SetGraphicsRootConstantBufferView(Object3DManager::kRootReflectionCamera, reflectionViewProjAddress);

    // 反射には切り口を描かない（本体だけ）
    ObjectSliceState::DrawSlots slots;
    slots.body = object3DManager_->GetReflectionPipelineState(shaderType);
    slice_.DrawSliced(cmd, *object3DManager_, slots,
        transformationMatrixResource_->GetGPUVirtualAddress(),
        [&]() { animatedModelInstance_->DrawSkinning(dxCore, skinCluster_); });
}

void AnimatedObject3DInstance::DrawSliceBloomPass(DirectXCore* dxCore)
{
    if (!visible_ || !animatedModelInstance_ || !hasSkinCluster_ || !object3DManager_ || !slice_.IsActive()) {
        return;
    }
    auto* cmd = dxCore->GetCommandList();
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmd->SetGraphicsRootSignature(object3DManager_->GetBloomRootSignature());
    cmd->SetPipelineState(object3DManager_->GetSliceBloomPipelineState());
    cmd->SetGraphicsRootConstantBufferView(Object3DManager::kBloomRootTransform, transformationMatrixResource_->GetGPUVirtualAddress());

    // 切断の光はどの部位にも出るので、全部の部位を描く
    const std::vector<uint8_t> allSubmeshes(animatedModelInstance_->GetSubmeshes().size(), 1);
    // 通常描画と同じく、割るときは半分ごとに 本体（溶接線）→ 印付け → 切り口 の順に描く
    ObjectSliceState::DrawSlots slots;
    slots.sliceRoot = Object3DManager::kBloomRootSlice;
    slots.transformRoot = Object3DManager::kBloomRootTransform;
    slots.body = object3DManager_->GetSliceBloomPipelineState();
    slots.mark = object3DManager_->GetSliceBloomMarkPipelineState();
    slots.cap = object3DManager_->GetSliceBloomCapPipelineState();
    slice_.DrawSliced(cmd, *object3DManager_, slots, transformationMatrixResource_->GetGPUVirtualAddress(),
        [&]() { animatedModelInstance_->DrawBloomPassSkinning(dxCore, skinCluster_, allSubmeshes); });
}

bool AnimatedObject3DInstance::GetWorldBoundingSphere(Vector3& center, float& radius) const
{
    // バインドポーズから外へ出る分の余白（距離判定はもともと大ざっぱな間引きなので多めでよい）
    constexpr float kPoseMargin = 1.5f;

    if (!animatedModelInstance_) {
        return false;
    }
    const BoundingSphere& local = animatedModelInstance_->GetBoundingSphere();
    if (!local.IsValid()) {
        return false;
    }

    center = TransformCoordinate(local.center, worldMatrix_);
    // 行ベクトル規約なので、各軸のスケールは 0〜2 行目の長さ
    const float sx = Length(Vector3{ worldMatrix_.m[0][0], worldMatrix_.m[0][1], worldMatrix_.m[0][2] });
    const float sy = Length(Vector3{ worldMatrix_.m[1][0], worldMatrix_.m[1][1], worldMatrix_.m[1][2] });
    const float sz = Length(Vector3{ worldMatrix_.m[2][0], worldMatrix_.m[2][1], worldMatrix_.m[2][2] });
    radius = local.radius * (std::max)({ sx, sy, sz }) * kPoseMargin;
    return true;
}

void AnimatedObject3DInstance::DrawIdPass(DirectXCore* dxCore)
{
    if (!visible_) { // 非描画なら ID マスクにも書かない（グレースケールのシルエット残り防止）
        return;
    }
#ifdef _DEBUG
    if (!visibleInEditor_) {
        return;
    }
#endif
    if (!animatedModelInstance_ || !hasSkinCluster_ || !object3DManager_) {
        return;
    }

    auto* cmd = dxCore->GetCommandList();
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmd->SetGraphicsRootSignature(object3DManager_->GetIdRootSignature());
    cmd->SetPipelineState(object3DManager_->GetIdPipelineState());

    cmd->SetGraphicsRootConstantBufferView(Object3DManager::kIdRootTransform, transformationMatrixResource_->GetGPUVirtualAddress());
    cmd->SetGraphicsRoot32BitConstant(Object3DManager::kIdRootConstants, static_cast<UINT>(objectId_), 0);

    animatedModelInstance_->DrawIdPass(dxCore, skinCluster_);
}

#ifdef USE_IMGUI
void AnimatedObject3DInstance::DrawSkeletonDebug(DirectXCore* dxCore)
{
    if (!showSkeleton_ || !hasSkeleton_ || !camera_) {
        return;
    }
    EnsureDebugSpheres();

    // Skinning時はメッシュのworldMatrix = transform_由来のworldMatrix なので
    // Joint位置も skeletonSpaceMatrix * worldMatrix で求める
    Matrix4x4 worldMatrix = MakeAffineMatrix(transform_);

    // 各Joint位置に球を描画（Joint数分のメッシュを使う）
    for (size_t i = 0; i < skeleton_.joints.size(); ++i) {
        const Joint& joint = skeleton_.joints[i];
        Matrix4x4 jointWorld = Multiply(joint.skeletonSpaceMatrix, worldMatrix);
        Vector3 jointPos = { jointWorld.m[3][0], jointWorld.m[3][1], jointWorld.m[3][2] };

        debugSpheres_[i]->GetTransform().translate = jointPos;
        debugSpheres_[i]->GetTransform().rotate = { 0.0f, 0.0f, 0.0f };
        debugSpheres_[i]->GetTransform().scale = transform_.scale;
        debugSpheres_[i]->SetColor(jointSphereColor_);
        debugSpheres_[i]->Update(camera_);
        debugSpheres_[i]->Draw();
    }

    // 親子間に線を引く
    for (const Joint& joint : skeleton_.joints) {
        if (joint.parent.has_value()) {
            const Joint& parent = skeleton_.joints[*joint.parent];

            Matrix4x4 jWorld = Multiply(joint.skeletonSpaceMatrix, worldMatrix);
            Matrix4x4 pWorld = Multiply(parent.skeletonSpaceMatrix, worldMatrix);

            Vector3 jPos = { jWorld.m[3][0], jWorld.m[3][1], jWorld.m[3][2] };
            Vector3 pPos = { pWorld.m[3][0], pWorld.m[3][1], pWorld.m[3][2] };
            LineRenderer::GetInstance()->AddLine(pPos, jPos, jointLineColor_);
        }
    }
}
#endif

void AnimatedObject3DInstance::DrawShadowPass(DirectXCore* dxCore)
{
    if (!visible_) {
        return;
    }
#ifdef _DEBUG
    if (!visibleInEditor_) {
        return;
    }
#endif
    if (!animatedModelInstance_ || !hasSkinCluster_) {
        return;
    }

    // VS CBV b0 = TransformationMatrix（シャドウVSは .world を使う）
    dxCore->GetCommandList()->SetGraphicsRootConstantBufferView(
        0, transformationMatrixResource_->GetGPUVirtualAddress());

    // スキニング済みVBVで深度描画（スキニングは事前にDispatch済み）
    animatedModelInstance_->DrawShadowPass(dxCore, skinCluster_);
}

void AnimatedObject3DInstance::DrawBloomPass(DirectXCore* dxCore, float bloomScale)
{
    if (!visible_) {
        return;
    }
#ifdef _DEBUG
    if (!visibleInEditor_) {
        return;
    }
#endif
    if (!animatedModelInstance_ || !hasSkinCluster_ || !object3DManager_) {
        return;
    }

    auto* cmd = dxCore->GetCommandList();
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmd->SetGraphicsRootSignature(object3DManager_->GetBloomRootSignature());
    cmd->SetPipelineState(object3DManager_->GetBloomPipelineState());
    cmd->SetGraphicsRootConstantBufferView(Object3DManager::kBloomRootTransform, transformationMatrixResource_->GetGPUVirtualAddress());
    const float constants[Object3DManager::kBloomPassConstantCount] = { bloomScale, 0.0f, 0.0f, 0.0f };
    cmd->SetGraphicsRoot32BitConstants(Object3DManager::kBloomRootConstants, Object3DManager::kBloomPassConstantCount, constants, 0);

    animatedModelInstance_->DrawBloomPassSkinning(dxCore, skinCluster_, dissolveSubmeshes_);
}

template <class Write>
void AnimatedObject3DInstance::ApplyDissolveToSubmeshes(const std::string& textureKeyword, Write&& write)
{
    if (!animatedModelInstance_) {
        return;
    }
    auto& submeshes = animatedModelInstance_->GetSubmeshes();
    dissolveSubmeshes_.resize(submeshes.size(), 0);
    for (size_t i = 0; i < submeshes.size(); ++i) {
        RenderSubmesh& sm = submeshes[i];
        if (!sm.material) {
            continue;
        }
        if (!textureKeyword.empty() && sm.textureFilePath.find(textureKeyword) == std::string::npos) {
            continue;
        }
        write(*sm.material);
        dissolveSubmeshes_[i] = 1;
    }
}

void AnimatedObject3DInstance::SetDissolveSphere(const DissolveSphere& dissolve, const std::string& textureKeyword)
{
    ApplyDissolveToSubmeshes(textureKeyword, [&dissolve](Material& m) { ArcanaEngine::SetDissolveSphere(m, dissolve); });
}

void AnimatedObject3DInstance::SetDissolvePlane(const DissolvePlane& dissolve, const std::string& textureKeyword)
{
    ApplyDissolveToSubmeshes(textureKeyword, [&dissolve](Material& m) { ArcanaEngine::SetDissolvePlane(m, dissolve); });
}

void AnimatedObject3DInstance::SetDissolveNoise(const DissolveNoise& dissolve, const std::string& textureKeyword)
{
    ApplyDissolveToSubmeshes(textureKeyword, [&dissolve](Material& m) { ArcanaEngine::SetDissolveNoise(m, dissolve); });
}

void AnimatedObject3DInstance::ClearDissolve()
{
    if (!animatedModelInstance_) {
        return;
    }
    for (RenderSubmesh& sm : animatedModelInstance_->GetSubmeshes()) {
        if (sm.material) {
            sm.material->dissolveEnable = kDissolveOff;
        }
    }
    dissolveSubmeshes_.clear();
}

void AnimatedObject3DInstance::CreateTransformationMatrixResource(DirectXCore* dxCore)
{
    UINT transformationMatrixSize = (sizeof(TransformationMatrix) + kConstantBufferAlignMask) & ~kConstantBufferAlignMask;
    transformationMatrixResource_ = dxCore->CreateBufferResource(transformationMatrixSize);
    transformationMatrixResource_->Map(0, nullptr, reinterpret_cast<void**>(&transformationMatrixData_));

    // 最初の Update までは描かれないよう 0 行列を書き込む（単位行列だと画面の真ん中に大きく出る）
    transformationMatrixData_->wvp = MakeZero4x4();
    transformationMatrixData_->world = MakeZero4x4();
    transformationMatrixData_->worldInverseTranspose = MakeZero4x4();
}

void AnimatedObject3DInstance::CreateCameraResource(DirectXCore* dxCore)
{
    cameraResource_ = dxCore->CreateBufferResource(sizeof(CameraForGPU));
    cameraResource_->Map(0, nullptr, reinterpret_cast<void**>(&cameraData_));

    cameraData_->worldPosition = { 0.0f, 0.0f, -kDefaultCameraDistance };
    cameraData_->padding = 0.0f;
}

// 部位（submesh）ごとにマテリアルを持つので、全部の部位に書く（部位 0 だけだと、部位が複数のモデルは一部しか変わらない）
void AnimatedObject3DInstance::SetUseEnvironmentMap(bool use)
{
    if (!animatedModelInstance_) {
        return;
    }
    for (RenderSubmesh& sm : animatedModelInstance_->GetSubmeshes()) {
        if (sm.material) {
            sm.material->useEnvironmentMap = use ? 1 : 0;
        }
    }
}

void AnimatedObject3DInstance::SetEnvironmentCoefficient(float coef)
{
    if (!animatedModelInstance_) {
        return;
    }
    for (RenderSubmesh& sm : animatedModelInstance_->GetSubmeshes()) {
        if (sm.material) {
            sm.material->environmentCoefficient = coef;
        }
    }
}

void AnimatedObject3DInstance::SetMaterialColor(const Vector4& color)
{
    if (!animatedModelInstance_) {
        return;
    }
    for (RenderSubmesh& sm : animatedModelInstance_->GetSubmeshes()) {
        if (sm.material) {
            sm.material->color = color;
        }
    }
}

void AnimatedObject3DInstance::SetEmissive(const Vector3& emissive)
{
    emissive_ = emissive;
    if (!animatedModelInstance_) {
        return;
    }
    for (RenderSubmesh& sm : animatedModelInstance_->GetSubmeshes()) {
        if (sm.material) {
            sm.material->emissive = { emissive.x, emissive.y, emissive.z, 0.0f };
        }
    }
}

void AnimatedObject3DInstance::SetMetallicRoughness(float metallic, float roughness)
{
    if (!animatedModelInstance_) {
        return;
    }
    for (RenderSubmesh& sm : animatedModelInstance_->GetSubmeshes()) {
        if (!sm.material) {
            continue;
        }
        sm.material->metallic = metallic;
        sm.material->roughness = roughness;
    }
}

Vector4 AnimatedObject3DInstance::GetMaterialColor() const
{
    if (!animatedModelInstance_) {
        return Vector4(1.0f, 1.0f, 1.0f, 1.0f);
    }
    Material* mat = animatedModelInstance_->GetMaterialPointer();
    if (!mat) {
        return Vector4(1.0f, 1.0f, 1.0f, 1.0f);
    }
    return mat->color;
}

//==============================
// ImGui Inspector
//==============================
void AnimatedObject3DInstance::OnImGuiInspector()
{
#ifdef USE_IMGUI

    DrawTransformInspector();

    DrawAnimationInspector();

    DrawSkeletonDebugInspector();

    DrawMaterialInspector();

    DrawTextureInspector();

#endif
}

#ifdef USE_IMGUI
void AnimatedObject3DInstance::DrawTransformInspector() {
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
}

void AnimatedObject3DInstance::DrawAnimationInspector() {
    // Animation制御
    if (ImGui::CollapsingHeader("Animation", ImGuiTreeNodeFlags_DefaultOpen)) {
        if (animatedModelInstance_) {
            const Animation& animation = animatedModelInstance_->GetAnimation();

            // ----- .anim ドロップ受付 -----
            const std::string& curAnim = animatedModelInstance_->GetAnimationPath();
            ImGui::Text("Current: %s", curAnim.empty() ? "(model default)" : curAnim.c_str());
            ImGui::DragFloat("Fade Time", &defaultFadeTime_, 0.01f, 0.0f, 5.0f, "%.2f s");
            ImGui::Button("Drop .anim here to play (with fade)", ImVec2(-FLT_MIN, 0));
            if (ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload* payload =
                        ImGui::AcceptDragDropPayload(ANIM_DROP_PAYLOAD_TYPE)) {
                    const auto* p = static_cast<const AnimDropPayload*>(payload->Data);
                    PlayAnimation(p->animPath, defaultFadeTime_);
                }
                ImGui::EndDragDropTarget();
            }
            if (hasPrevAnimation_ && fadeDuration_ > 0.0f) {
                ImGui::Text("Fading: %.2f / %.2f s", fadeTimer_, fadeDuration_);
            }
            ImGui::Separator();

            // 再生/一時停止ボタン
            if (isPlaying_) {
                if (ImGui::Button("Pause")) {
                    Pause();
                }
            } else {
                if (ImGui::Button("Play")) {
                    Play();
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Stop")) {
                Stop();
            }

            // 時刻シーク
            ImGui::SliderFloat("Time", &animationTime_, 0.0f, animation.duration);
            ImGui::Text("Duration: %.2f s", animation.duration);

            // ループ
            ImGui::Checkbox("Loop", &isLoop_);

            // 再生速度
            ImGui::DragFloat("Speed", &playbackSpeed_, 0.1f, -5.0f, 5.0f);
        } else {
            ImGui::Text("No animated model loaded");
        }
    }
}

void AnimatedObject3DInstance::DrawSkeletonDebugInspector() {
    // Skeleton Debug
    if (ImGui::CollapsingHeader("Skeleton Debug")) {
        ImGui::Checkbox("Show Skeleton", &showSkeleton_);
        ImGui::ColorEdit4("Joint Sphere Color", &jointSphereColor_.x);
        ImGui::ColorEdit4("Joint Line Color", &jointLineColor_.x);
        if (hasSkeleton_) {
            ImGui::Text("Joint Count: %zu", skeleton_.joints.size());

            // Rootの位置とサンプルJointの位置を表示
            if (!skeleton_.joints.empty()) {
                Matrix4x4 worldMatrix = MakeAffineMatrix(transform_);
                const Joint& root = skeleton_.joints[skeleton_.root];
                Matrix4x4 rootWorld = Multiply(root.skeletonSpaceMatrix, worldMatrix);
                ImGui::Text("Root: (%.2f, %.2f, %.2f)",
                    rootWorld.m[3][0], rootWorld.m[3][1], rootWorld.m[3][2]);

                // 末端Joint
                size_t lastIdx = skeleton_.joints.size() - 1;
                Matrix4x4 lastWorld = Multiply(
                    skeleton_.joints[lastIdx].skeletonSpaceMatrix, worldMatrix);
                ImGui::Text("Joint[%zu] '%s': (%.2f, %.2f, %.2f)",
                    lastIdx, skeleton_.joints[lastIdx].name.c_str(),
                    lastWorld.m[3][0], lastWorld.m[3][1], lastWorld.m[3][2]);
            }

            // SkinCluster情報（フェーズA確認用）
            if (hasSkinCluster_) {
                ImGui::Separator();
                ImGui::Text("InverseBindPose Count: %zu",
                    skinCluster_.inverseBindPoseMatrices.size());
                ImGui::Text("Influence Count: %zu",
                    skinCluster_.mappedInfluence.size());

                // 先頭頂点のInfluenceを表示
                if (!skinCluster_.mappedInfluence.empty()) {
                    auto& inf = skinCluster_.mappedInfluence[0];
                    ImGui::Text("Vertex[0] weights: %.2f, %.2f, %.2f, %.2f",
                        inf.weights[0], inf.weights[1], inf.weights[2], inf.weights[3]);
                    ImGui::Text("Vertex[0] jointIndices: %d, %d, %d, %d",
                        inf.jointIndices[0], inf.jointIndices[1],
                        inf.jointIndices[2], inf.jointIndices[3]);
                }
            }
        }
    }
}

void AnimatedObject3DInstance::DrawMaterialInspector() {
    // Material
    if (ImGui::CollapsingHeader("Material")) {
        if (animatedModelInstance_) {
            Material* mat = animatedModelInstance_->GetMaterialPointer();
            if (mat) {
                // .mat ドロップ受付
                ImGui::Button("Drop .mat here to apply", ImVec2(-FLT_MIN, 0));
                if (ImGui::BeginDragDropTarget()) {
                    if (const ImGuiPayload* payload =
                            ImGui::AcceptDragDropPayload(MATERIAL_DROP_PAYLOAD_TYPE)) {
                        const auto* p = static_cast<const MaterialDropPayload*>(payload->Data);
                        MaterialData data;
                        if (LoadMatFile(p->materialPath, data, mat)) {
                            if (!data.textureFilePath.empty()) {
                                TextureManager::GetInstance()->LoadTexture(data.textureFilePath);
                                animatedModelInstance_->SetTextureFilePath(data.textureFilePath);
                            }
                            if (!data.normalMapFilePath.empty()) {
                                // 法線マップは線形データなので Linear で読む
                                TextureManager::GetInstance()->LoadTextureLinear(data.normalMapFilePath);
                            }
                            animatedModelInstance_->SetNormalMapFilePath(data.normalMapFilePath);
                        }
                    }
                    ImGui::EndDragDropTarget();
                }

                bool useEnv = (mat->useEnvironmentMap != 0);
                if (ImGui::Checkbox("Use Environment Map", &useEnv)) {
                    mat->useEnvironmentMap = useEnv ? 1 : 0;
                }
                if (useEnv) {
                    ImGui::SliderFloat("Environment Coefficient",
                        &mat->environmentCoefficient, 0.0f, 1.0f);
                }
                ImGui::DragFloat("Shininess", &mat->shininess, 1.0f, 0.0f, 1000.0f);

                ImGui::Separator();

                // PBR シェーディング切り替え（静的 Object3D と同じ）
                bool usePBR = (mat->shadingModel == ShadingModel::kPBR);
                if (ImGui::Checkbox("Use PBR (Cook-Torrance)", &usePBR)) {
                    mat->shadingModel = usePBR ? ShadingModel::kPBR : ShadingModel::kBlinnPhong;
                }
                if (usePBR) {
                    ImGui::SliderFloat("Metallic", &mat->metallic, 0.0f, 1.0f);
                    ImGui::SliderFloat("Roughness", &mat->roughness, 0.0f, 1.0f);
                    ImGui::SliderFloat("IBL (Env) Intensity", &mat->environmentCoefficient, 0.0f, 2.0f);

                    const bool hasNormalMap = animatedModelInstance_ && !animatedModelInstance_->GetNormalMapFilePath().empty();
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
}

void AnimatedObject3DInstance::DrawTextureInspector() {
    // Texture
    if (ImGui::CollapsingHeader("Texture")) {
        const std::string& cur = animatedModelInstance_
            ? animatedModelInstance_->GetTextureFilePath() : std::string();
        ImGui::Text("Current: %s", cur.empty() ? "(none)" : cur.c_str());

        ImGui::Button("Drop .dds here to apply", ImVec2(-FLT_MIN, 0));
        if (ImGui::BeginDragDropTarget()) {
            if (const ImGuiPayload* payload =
                    ImGui::AcceptDragDropPayload(SPRITE_DROP_PAYLOAD_TYPE)) {
                const auto* p = static_cast<const SpriteDropPayload*>(payload->Data);
                if (animatedModelInstance_) {
                    TextureManager::GetInstance()->LoadTexture(p->texturePath);
                    animatedModelInstance_->SetTextureFilePath(p->texturePath);
                }
            }
            ImGui::EndDragDropTarget();
        }
    }
}
#endif

} // namespace ArcanaEngine
