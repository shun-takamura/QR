#include "VerletSolver.h"
#include "MathUtility.h"

namespace ArcanaEngine {

void VerletSolver::Step(std::vector<VerletParticle>& particles,
                        const VerletParams& params,
                        const std::vector<SphereCollider>& colliders,
                        float dt)
{
    // Phase 2 で実装：
    //   1. Verlet 積分（速度 = (location - prevLocation)/dt → damping → 重力）
    //   2. stiffness pull（poseLocation へバネで引き戻す）
    //   3. コリジョン押し出し（colliders との球判定）
    //   4. 角度制限（params.limitAngle）
    //   5. 長さ復元（boneLength を保つ）
    (void)particles;
    (void)params;
    (void)colliders;
    (void)dt;
}

} // namespace ArcanaEngine
