#pragma once
#include "MeshData.h"
#include <memory>
#include <vector>

namespace ArcanaEngine {

class PrimitiveMesh;

/// <summary>
/// 加算で光る 3 列の帯（左の縁・芯・右の縁）。雷・エーテルの流れなど、毎フレーム頂点を書き換える細い光の線で共有する。
/// 縁は色だけ（α 0）、芯は色と α を持ち、テクスチャは白一色
/// </summary>
namespace GlowRibbon {

    // 1 点あたりの頂点の数（左の縁・芯・右の縁）
    inline constexpr int kVertsPerPoint = 3;

    /// <summary>帯を ribbonCount 本ぶん入れられるメッシュを作る（頂点は黒・透明で初期化、加算・深度を書かない・両面）</summary>
    /// <param name="ribbonCount">帯の本数</param>
    /// <param name="pointsPerRibbon">1 本の帯の点の数</param>
    /// <param name="outVertices">毎フレーム書き換えて UpdateVertices に渡す頂点（初期値で埋める）</param>
    /// <returns>作ったメッシュ</returns>
    std::unique_ptr<PrimitiveMesh> CreateMesh(int ribbonCount, int pointsPerRibbon, std::vector<MeshVertex>& outVertices);

    /// <summary>帯の 1 点ぶん（3 頂点）を書く</summary>
    /// <param name="point">その点の最初の頂点（左の縁）。ここから 3 つ書く</param>
    /// <param name="center">芯の位置</param>
    /// <param name="side">芯から右の縁までのずれ</param>
    /// <param name="view">点からカメラへの向き（法線にする）</param>
    /// <param name="edgeColor">縁の色（α は 0 にする）</param>
    /// <param name="coreColor">芯の色と α</param>
    void WritePoint(MeshVertex* point, const Vector3& center, const Vector3& side, const Vector3& view,
        const Vector3& edgeColor, const Vector4& coreColor);
}

} // namespace ArcanaEngine
