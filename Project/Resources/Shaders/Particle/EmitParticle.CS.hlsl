#include "Random.hlsli"
#include "../Common/ShaderMath.hlsli"

// GPU Particle: EmitterSphereの設定に従ってParticleを発生させるCS（FreeList版）

struct Particle
{
    float3 translate;
    float3 scale;
    float lifeTime;
    float3 velocity;
    float currentTime;
    float4 color;
    float4 startColor;
    float4 endColor;
    float2 lifeScale; // 寿命に沿ったサイズ倍率（.x=開始, .y=終了）
    float4 orientation; // 3D姿勢クオータニオン（ビルボードNone時に使用）
    float3 angularVel;  // 各軸の角速度（rad/s）
};

struct EmitterSphere
{
    float3 translate;
    float radius;
    uint count;
    float frequency;
    float frequencyTime;
    uint emit;
    uint colorMode;       // 0=Random, 1=Fixed
    float3 baseVelocity;  // velocityMode!=0 のとき、この方向＋ジッタを初速にする
    float4 startColor;
    float4 endColor;
    float2 scaleMin;
    float2 scaleMax;
    uint   uniformScale;  // 0=per-axis ランダム, 1=幅=高さ強制
    float  particleLifeTime; // emit時に各粒子へ設定する寿命
    float  velocityMode;  // 0=ランダム(従来), 1=baseVelocity+ジッタ
    float  velocityJitter;// velocityMode!=0 のときの速度ゆらぎ量
    float  shapeMode;     // 0=Sphere(従来), 1=Ring(円周)
    float3 ringNormal;    // Ring の法線（リング平面の向き）
    float  ringThickness; // Ring の太さ（円周まわりのランダム散らばり）
    float  lifeScaleStart;// 寿命開始時のサイズ倍率
    float  lifeScaleEnd;  // 寿命終了時のサイズ倍率
    float  pad2;          // 16B境界合わせ
    float4 rotRandomRange;// .xyz=出現時ランダム初期姿勢の各軸最大角（rad）
    float4 rotateSpeed;   // .xyz=各軸の角速度（rad/s）
};

// ハミルトン積（エンジンの Multiply(q1,q2) と一致）
float4 QMul(float4 a, float4 b)
{
    return float4(
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z);
}

float4 AxisAngleQ(float3 axis, float ang)
{
    float l = length(axis);
    if (l < kEpsilonTiny) return float4(0, 0, 0, 1);
    float h = ang * 0.5f;
    return float4((axis / l) * sin(h), cos(h));
}

// オイラー角(rad)→クオータニオン（Z*Y*X 順。EffectInstance::EulerToQuat と一致）
float4 EulerToQ(float3 e)
{
    float4 qx = AxisAngleQ(float3(1, 0, 0), e.x);
    float4 qy = AxisAngleQ(float3(0, 1, 0), e.y);
    float4 qz = AxisAngleQ(float3(0, 0, 1), e.z);
    return QMul(QMul(qz, qy), qx);
}

struct PerFrame
{
    float time;
    float deltaTime;
};

static const uint kMaxParticles = 1024;
// 速度の決め方（gEmitter.velocityMode。float で届くので 0.5 の幅で見分ける）
static const float kVelocityModeRadial = 2.0f;    // 放射
static const float kVelocityModeTangent = 3.0f;   // 接線（公転）
static const float kVelocityModeConverge = 4.0f;  // 収束
// 全方向ランダムの速さ
static const float kRandomVelocityScale = 3.0f;
// 法線がこれより真上・真下に近い時は、接線を作る基準の軸を X に替える
static const float kNearlyVertical = 0.99f;

ConstantBuffer<EmitterSphere> gEmitter : register(b0);
ConstantBuffer<PerFrame> gPerFrame : register(b1);
RWStructuredBuffer<Particle> gParticles : register(u0);
RWStructuredBuffer<int> gFreeListIndex : register(u1);
RWStructuredBuffer<uint> gFreeList : register(u2);

[numthreads(1, 1, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    RandomGenerator generator;
    generator.seed = (float3(DTid) + gPerFrame.time) * gPerFrame.time;

    if (gEmitter.emit != 0)
    {
        for (uint countIndex = 0; countIndex < gEmitter.count; ++countIndex)
        {
            int freeListIndex;
            InterlockedAdd(gFreeListIndex[0], -1, freeListIndex);

            if (0 <= freeListIndex && freeListIndex < (int) kMaxParticles)
            {
                uint particleIndex = gFreeList[freeListIndex];

                // スケール：uniform フラグで「幅=高さ」を強制 or per-axis
                float3 randTriple = generator.Generate3d();
                float sx, sy;
                if (gEmitter.uniformScale != 0) {
                    // 単一のランダム値で W=H に統一
                    float t = randTriple.x;
                    sx = lerp(gEmitter.scaleMin.x, gEmitter.scaleMax.x, t);
                    sy = sx;
                } else {
                    sx = lerp(gEmitter.scaleMin.x, gEmitter.scaleMax.x, randTriple.x);
                    sy = lerp(gEmitter.scaleMin.y, gEmitter.scaleMax.y, randTriple.y);
                }
                // ビルボード時 z は不要だが、None モード時の見た目維持で x と同じに
                gParticles[particleIndex].scale = float3(sx, sy, sx);
                float3 spawnOffset;
                if (gEmitter.shapeMode > 0.5f) {
                    // Ring：法線まわりの円周上 + 太さぶんのランダム散らばり
                    float3 n = gEmitter.ringNormal;
                    float nlen = length(n);
                    n = (nlen > kEpsilonFine) ? (n / nlen) : float3(0.0f, 0.0f, 1.0f);
                    float3 ref = (abs(n.y) < kNearlyVertical) ? float3(0.0f, 1.0f, 0.0f) : float3(1.0f, 0.0f, 0.0f);
                    float3 t1 = normalize(cross(ref, n));
                    float3 t2 = cross(n, t1);
                    float ang = generator.Generate3d().x * kTwoPi;
                    float3 circle = (cos(ang) * t1 + sin(ang) * t2) * gEmitter.radius;
                    float3 thick = (generator.Generate3d() * 2.0f - 1.0f) * gEmitter.ringThickness;
                    spawnOffset = circle + thick;
                } else {
                    spawnOffset = (generator.Generate3d() * 2.0f - 1.0f) * gEmitter.radius;
                }
                gParticles[particleIndex].translate = gEmitter.translate + spawnOffset;
                if (gEmitter.velocityMode > kVelocityModeConverge - 0.5f) {
                    // 収束モード：velocity フィールドに spawn ワールド位置を保持する（物理速度は使わない）。
                    // Update CS がこの spawn 位置から convergeCenter へカーブで寄せる。
                    gParticles[particleIndex].velocity = gParticles[particleIndex].translate;
                } else if (gEmitter.velocityMode > kVelocityModeTangent - 0.5f) {
                    // 接線モード（公転）：ringNormal まわりに、発生位置の半径方向の接線へ流す
                    float3 nrm = gEmitter.ringNormal;
                    float nl = length(nrm);
                    nrm = (nl > kEpsilonFine) ? (nrm / nl) : float3(0.0f, 0.0f, 1.0f);
                    float3 radial = spawnOffset - dot(spawnOffset, nrm) * nrm; // 法線成分を除いた半径方向
                    float rl = length(radial);
                    float3 rd = (rl > kEpsilonFine) ? (radial / rl) : float3(1.0f, 0.0f, 0.0f);
                    float3 tangent = cross(nrm, rd);
                    gParticles[particleIndex].velocity =
                        tangent * gEmitter.baseVelocity.x + (generator.Generate3d() * 2.0f - 1.0f) * gEmitter.velocityJitter;
                } else if (gEmitter.velocityMode > kVelocityModeRadial - 0.5f) {
                    // 放射モード：発生位置の中心からのオフセット方向へ baseVelocity.x の速さで飛ばす
                    float len = length(spawnOffset);
                    float3 d = (len > kEpsilonFine) ? (spawnOffset / len) : float3(0.0f, 1.0f, 0.0f);
                    gParticles[particleIndex].velocity =
                        d * gEmitter.baseVelocity.x + (generator.Generate3d() * 2.0f - 1.0f) * gEmitter.velocityJitter;
                } else if (gEmitter.velocityMode > 0.5f) {
                    // 方向固定モード：baseVelocity を初速に、velocityJitter ぶんだけランダムに散らす
                    gParticles[particleIndex].velocity =
                        gEmitter.baseVelocity + (generator.Generate3d() * 2.0f - 1.0f) * gEmitter.velocityJitter;
                } else {
                    // 従来：全方向ランダム
                    gParticles[particleIndex].velocity = (generator.Generate3d() * 2.0f - 1.0f) * kRandomVelocityScale;
                }
                gParticles[particleIndex].lifeTime = gEmitter.particleLifeTime;
                gParticles[particleIndex].currentTime = 0.0f;
                gParticles[particleIndex].lifeScale = float2(gEmitter.lifeScaleStart, gEmitter.lifeScaleEnd);

                // 3D姿勢：出現時ランダム初期姿勢（各軸 ±range）＋角速度
                float3 randEuler = (generator.Generate3d() * 2.0f - 1.0f) * gEmitter.rotRandomRange.xyz;
                gParticles[particleIndex].orientation = EulerToQ(randEuler);
                gParticles[particleIndex].angularVel = gEmitter.rotateSpeed.xyz;

                // 色モード
                if (gEmitter.colorMode == 0) {
                    // Random：startは乱数RGB+α1.0、endは同色α0でフェードアウト
                    float3 rnd = generator.Generate3d();
                    gParticles[particleIndex].startColor = float4(rnd, 1.0f);
                    gParticles[particleIndex].endColor   = float4(rnd, 0.0f);
                } else {
                    // Fixed：エミッタ指定の start→end を使う
                    gParticles[particleIndex].startColor = gEmitter.startColor;
                    gParticles[particleIndex].endColor   = gEmitter.endColor;
                }
                // 初期の現在色は startColor
                gParticles[particleIndex].color = gParticles[particleIndex].startColor;
            }
            else
            {
                InterlockedAdd(gFreeListIndex[0], 1);
                break;
            }
        }
    }
}
