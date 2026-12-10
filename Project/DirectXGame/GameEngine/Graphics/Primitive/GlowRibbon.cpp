#include "GlowRibbon.h"
#include "DefaultTextures.h"
#include "PrimitiveMesh.h"
#include "MathUtility.h"

namespace ArcanaEngine {

namespace GlowRibbon {

    std::unique_ptr<PrimitiveMesh> CreateMesh(int ribbonCount, int pointsPerRibbon, std::vector<MeshVertex>& outVertices) {
        const uint32_t vertsPerRibbon = static_cast<uint32_t>(pointsPerRibbon) * kVertsPerPoint;
        MeshData data;
        data.vertices.resize(static_cast<size_t>(ribbonCount) * vertsPerRibbon);
        for (auto& v : data.vertices) {
            v.color = { 0.0f, 0.0f, 0.0f, 0.0f };
        }
        for (uint32_t r = 0; r < static_cast<uint32_t>(ribbonCount); ++r) {
            const uint32_t base = r * vertsPerRibbon;
            for (uint32_t i = 0; i + 1 < static_cast<uint32_t>(pointsPerRibbon); ++i) {
                const uint32_t p = base + i * kVertsPerPoint;
                const uint32_t q = p + kVertsPerPoint;
                // 左の縁〜芯、芯〜右の縁の 2 枚
                data.indices.insert(data.indices.end(), { p, q, p + 1, p + 1, q, q + 1 });
                data.indices.insert(data.indices.end(), { p + 1, q + 1, p + 2, p + 2, q + 1, q + 2 });
            }
        }
        auto mesh = std::make_unique<PrimitiveMesh>();
        mesh->Initialize(data);
        mesh->SetTexture(DefaultTextures::kWhite);
        mesh->SetBlendMode(PrimitivePipeline::kBlendModeAdd);
        mesh->SetDepthWrite(false);
        mesh->SetCullBackface(false);
        outVertices = data.vertices;
        return mesh;
    }

    void WritePoint(MeshVertex* point, const Vector3& center, const Vector3& side, const Vector3& view,
        const Vector3& edgeColor, const Vector4& coreColor) {
        MeshVertex& left = point[0];
        MeshVertex& core = point[1];
        MeshVertex& right = point[2];
        left.position = Subtract(center, side);
        core.position = center;
        right.position = Add(center, side);
        left.color = { edgeColor.x, edgeColor.y, edgeColor.z, 0.0f };
        right.color = left.color;
        core.color = coreColor;
        left.texcoord = { 0.0f, 0.0f };
        core.texcoord = { 0.5f, 0.0f };
        right.texcoord = { 1.0f, 0.0f };
        left.normal = core.normal = right.normal = view;
    }
}

} // namespace ArcanaEngine
