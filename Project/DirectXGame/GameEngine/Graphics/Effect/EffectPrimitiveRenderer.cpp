#include "EffectPrimitiveRenderer.h"
#include "DefaultTextures.h"
#include "PrimitiveGenerator.h"
#include "TextureManager.h"
#include "RandomGenerator.h"
#include <format>

namespace ArcanaEngine {

namespace {
    // 種 0（毎回違う形）の雷は、この数の形を作って共有し、出すたびにどれかを選ぶ
    // （弾の尾が 1 発で 20 本の雷を作り、1 本ごとに頂点バッファを作って重かった。2026-12-09）
    constexpr uint32_t kLightningShapeVariants = 8;
    // 形の候補 n 番の種（0 は「毎回違う形」の意味なので 1 から）
    constexpr uint32_t kLightningVariantSeedBase = 1;

    /// <summary>雷の形の共有バッファの鍵（形が決まる値を全部並べる）</summary>
    /// <param name="p">雷の形状パラメータ（randomSeed は 0 以外）</param>
    /// <returns>鍵</returns>
    std::string LightningGeometryKey(const PrimitiveGenerator::LightningBoltParams& p) {
        const PrimitiveGenerator::BeamAppearance& a = p.appearance;
        return std::format("Lightning|{},{},{}|{},{},{}|{},{},{},{},{}|{},{},{},{}|{},{},{},{}|{},{}|{},{},{}|{},{},{},{},{}",
            p.startPos.x, p.startPos.y, p.startPos.z, p.endPos.x, p.endPos.y, p.endPos.z,
            a.startWidth, a.endWidth, a.planeCount, a.fadeStartLength, a.fadeEndLength,
            a.startColor.x, a.startColor.y, a.startColor.z, a.startColor.w,
            a.endColor.x, a.endColor.y, a.endColor.z, a.endColor.w,
            a.uvWrapByLength, a.uvTilesPerUnit,
            p.generations, p.maxOffsetRatio, p.randomSeed,
            p.branchProbability, p.branchLengthScale, p.branchMaxAngle, p.branchWidthScale, p.branchColorScale);
    }

    /// <summary>
    /// primitiveType（EffectMeshType の値）から MeshData を生成する
    /// </summary>
    /// <param name="type">形状の番号（範囲外は Plane）</param>
    /// <param name="ring">Ring の形状パラメータ</param>
    /// <param name="cyl">Cylinder の形状パラメータ</param>
    /// <param name="helix">Helix の形状パラメータ</param>
    /// <param name="beam">Beam の形状パラメータ</param>
    /// <param name="lightning">Lightning の形状パラメータ</param>
    /// <param name="frame">Frame の形状パラメータ</param>
    /// <returns>生成したメッシュ</returns>
    MeshData GenerateByType(int type,
                            const PrimitiveGenerator::RingParams& ring,
                            const PrimitiveGenerator::CylinderParams& cyl,
                            const PrimitiveGenerator::HelixParams& helix,
                            const PrimitiveGenerator::BeamParams& beam,
                            const PrimitiveGenerator::LightningBoltParams& lightning,
                            const PrimitiveGenerator::FrameParams& frame) {
        switch (type) {
        case EffectMeshType::kPlane: return PrimitiveGenerator::CreatePlane();
        case EffectMeshType::kBox: return PrimitiveGenerator::CreateBox();
        case EffectMeshType::kSphere: return PrimitiveGenerator::CreateSphere();
        case EffectMeshType::kRing: return PrimitiveGenerator::CreateRing(ring);
        case EffectMeshType::kCylinder: return PrimitiveGenerator::CreateCylinder(cyl);
        case EffectMeshType::kHelix: return PrimitiveGenerator::CreateHelix(helix);
        case EffectMeshType::kBeam: return PrimitiveGenerator::CreateBeam(beam);
        case EffectMeshType::kLightning: return PrimitiveGenerator::CreateLightningBolt(lightning);
        case EffectMeshType::kHemisphere: return PrimitiveGenerator::CreateHemisphere();
        case EffectMeshType::kFrame: return PrimitiveGenerator::CreateFrame(frame);
        default: return PrimitiveGenerator::CreatePlane();
        }
    }
}

void EffectPrimitiveRenderer::Initialize(int primitiveType, const std::string& texturePath,
                                         const PrimitiveGenerator::RingParams& ringParams,
                                         const PrimitiveGenerator::CylinderParams& cylinderParams,
                                         const PrimitiveGenerator::HelixParams& helixParams,
                                         const PrimitiveGenerator::BeamParams& beamParams,
                                         const PrimitiveGenerator::LightningBoltParams& lightningParams,
                                         const PrimitiveGenerator::FrameParams& frameParams) {
    primitiveType_ = primitiveType;
    // パラメータを持たない形（Plane/Box/Sphere/Hemisphere）は PrimitiveInstance と同じ共有バッファを使う
    // （弾のエフェクトを出すたびに同じ形を作り直さない）
    const char* sharedKey = nullptr;
    switch (primitiveType) {
    case EffectMeshType::kPlane: sharedKey = "Plane"; break;
    case EffectMeshType::kBox: sharedKey = "Box"; break;
    case EffectMeshType::kSphere: sharedKey = "Sphere"; break;
    case EffectMeshType::kHemisphere: sharedKey = "Hemisphere"; break;
    default: break;
    }
    auto make = [&]() {
        return GenerateByType(primitiveType, ringParams, cylinderParams, helixParams, beamParams, lightningParams, frameParams);
    };
    if (sharedKey) {
        mesh_.InitializeShared(sharedKey, make);
    } else if (primitiveType == EffectMeshType::kLightning) {
        // 雷は形の値ごとに共有する。種 0 は候補の中からどれかを選ぶ（見た目は毎回違うまま）
        PrimitiveGenerator::LightningBoltParams shaped = lightningParams;
        if (shaped.randomSeed == 0) {
            shaped.randomSeed = kLightningVariantSeedBase
                + RandomGenerator::GetInstance()->NextVisualSeed() % kLightningShapeVariants;
        }
        mesh_.InitializeShared(LightningGeometryKey(shaped), [&]() {
            return PrimitiveGenerator::CreateLightningBolt(shaped);
        });
    } else {
        mesh_.Initialize(make());
    }

    // エフェクト用既定：加算ブレンド・深度書き込みなし・背面カリング無効
    mesh_.SetBlendMode(PrimitivePipeline::kBlendModeAdd);
    mesh_.SetDepthWrite(false);
    mesh_.SetCullBackface(false);

    // テクスチャ
    const std::string path = texturePath.empty()
        ? std::string(DefaultTextures::kWhite)
        : texturePath;
    mesh_.SetTexture(path);
}

void EffectPrimitiveRenderer::InitializeDynamic(const MeshData& meshData, const std::string& texturePath) {
    primitiveType_ = EffectMeshType::kCount; // どの形でもない（毎フレーム書き換える帯）
    mesh_.Initialize(meshData);

    // エフェクト用既定：加算ブレンド・深度書き込みなし・背面カリング無効
    mesh_.SetBlendMode(PrimitivePipeline::kBlendModeAdd);
    mesh_.SetDepthWrite(false);
    mesh_.SetCullBackface(false);
    // 頂点はワールド座標で作るので、変換は単位行列のまま・カメラを向かせない
    mesh_.SetBillboardMode(BillboardMode::kNone);
    mesh_.GetTransform().translate = { 0.0f, 0.0f, 0.0f };
    mesh_.GetTransform().scale     = { 1.0f, 1.0f, 1.0f };
    mesh_.GetTransform().rotate    = { 0.0f, 0.0f, 0.0f };
    mesh_.SetRotateQuaternion({ 0.0f, 0.0f, 0.0f, 1.0f });
    mesh_.SetColor({ 1.0f, 1.0f, 1.0f, 1.0f });

    const std::string path = texturePath.empty()
        ? std::string(DefaultTextures::kWhite)
        : texturePath;
    mesh_.SetTexture(path);
}

void EffectPrimitiveRenderer::Update(Camera* camera, float deltaTime) {
    mesh_.Update(camera, deltaTime);
}

void EffectPrimitiveRenderer::Draw() {
    mesh_.Draw();
}

void EffectPrimitiveRenderer::UpdatePreviewWVP(const Matrix4x4& viewMatrix, const Matrix4x4& viewProjectionMatrix, const Vector3& cameraPos) {
    mesh_.UpdatePreviewWVP(viewMatrix, viewProjectionMatrix, cameraPos);
}

void EffectPrimitiveRenderer::DrawPreview() {
    mesh_.DrawPreview();
}

void EffectPrimitiveRenderer::SetDistortionTexture(const std::string& path) {
    if (path.empty()) {
        hasDistortionTexture_ = false;
        return;
    }
    TextureManager::GetInstance()->LoadTexture(path);
    distortionTextureSrvIndex_ = TextureManager::GetInstance()->GetSrvIndex(path);
    hasDistortionTexture_ = true;
}

void EffectPrimitiveRenderer::DrawDistortionPass() {
    if (!hasDistortionTexture_) {
        return;
    }
    mesh_.DrawDistortionPass(distortionTextureSrvIndex_);
}

void EffectPrimitiveRenderer::DrawDistortionPassPreview() {
    if (!hasDistortionTexture_) {
        return;
    }
    mesh_.DrawDistortionPassPreview(distortionTextureSrvIndex_);
}

} // namespace ArcanaEngine
