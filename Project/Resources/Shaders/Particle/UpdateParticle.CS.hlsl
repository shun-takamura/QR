// GPU Particle: Particleの位置・寿命・色を毎フレーム更新するCS（FreeList版）

#include "../Common/ShaderMath.hlsli"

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

struct PerFrame
{
    float time;
    float deltaTime;
};

static const uint kMaxParticles = 1024;
static const uint kMaxGradientKeys = 8;
// 移動カーブ LUT のサンプルの数（float4[8]）と最後の番号
static const int kMotionLutSampleCount = 32;
static const int kMotionLutLastIndex = kMotionLutSampleCount - 1;
// 色相回転の軸＝輝度軸 (1,1,1) / √3
static const float3 kHueAxis = float3(0.57735026f, 0.57735026f, 0.57735026f);

// 多色グラデーション（Fixed カラーモードで keyCount>=2 のとき有効）
// 旧 pad を Hue 回転（生存中のシームレス色変化）に転用（CB サイズ不変）。
struct ParticleGradient
{
    uint keyCount;
    float hueEnable;      // 0/1
    float hueSpeed;       // 1秒あたりの回転数（1.0=毎秒1周）
    float hueRandomPhase; // 0/1（粒子ごとに位相をばらす）
    float4 keyColor[kMaxGradientKeys];
    float4 keyLoc[kMaxGradientKeys]; // .x に位置(0..1)。CPU 側で昇順ソート済み
};

// 色相回転：輝度軸(1,1,1)まわりに RGB を ang ラジアン回す（彩度/明度を保ったまま色相だけ変える）。
float3 HueRotate(float3 c, float ang)
{
    float cosA = cos(ang);
    return c * cosA + cross(kHueAxis, c) * sin(ang) + kHueAxis * dot(kHueAxis, c) * (1.0f - cosA);
}

// particleIndex から 0..1 の擬似乱数（位相ばらし用）
float Hash01(uint i)
{
    return frac(sin((float) i * kSinHashDirection.x) * kSinHashScale);
}

// 周回（orbit）：粒子を center まわりに2軸で回す。spin=帯上を流れる(法線軸) / tumble=帯自体の回転(別軸)。
struct ParticleOrbit
{
    float enabled;       // 0/1
    float spinSpeed;     // 帯上を流れる速度（spinAxis まわり、rad/s）
    float tumbleSpeed;   // 帯自体の回転速度（tumbleAxis まわり、rad/s）
    float radiusEndRatio; // 最終円の半径 / 生成時の円の半径（radiusEnable 時のみ）
    float3 center;
    float pad1;
    float3 spinAxis;     // 帯上の流れの軸（＝現在のリング法線。CPUが毎フレ更新）
    float pad2;
    float3 tumbleAxis;   // 帯自体の回転軸
    float pad3;
    // 収束（移動をカーブで制御：spawn位置→convergeCenter）。enable で velocity/orbit より優先。
    float convergeEnable;
    float3 centerDelta;  // 周回中心が前回 Update から動いた量（粒子を一緒に平行移動させる）
    float3 convergeCenter;
    float radiusEnable;  // 0/1。周回半径を寿命に沿って 1 → radiusEndRatio へ変える
    // 移動カーブ LUT（32サンプル、0..1。4成分=連続4サンプル）。converge 時は収束カーブ、
    // orbit 時は半径カーブを焼く（両者は排他なので1本を共用）。
    float4 motionLUT[8];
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

// axis まわりに v を ang 回転（ロドリゲス）
float3 RotateAxis(float3 v, float3 axis, float ang)
{
    float l = length(axis);
    if (l < kEpsilonFine) return v;
    float3 k = axis / l;
    float c = cos(ang);
    float s = sin(ang);
    return v * c + cross(k, v) * s + k * dot(k, v) * (1.0f - c);
}

RWStructuredBuffer<Particle> gParticles : register(u0);
RWStructuredBuffer<int> gFreeListIndex : register(u1);
RWStructuredBuffer<int> gFreeList : register(u2);
ConstantBuffer<PerFrame> gPerFrame : register(b0);
ConstantBuffer<ParticleGradient> gGradient : register(b1);
ConstantBuffer<ParticleOrbit> gOrbit : register(b2);

float4 EvalGradient(float t)
{
    if (t <= gGradient.keyLoc[0].x) return gGradient.keyColor[0];
    for (uint i = 0; i < gGradient.keyCount - 1; ++i)
    {
        float l0 = gGradient.keyLoc[i].x;
        float l1 = gGradient.keyLoc[i + 1].x;
        if (t <= l1)
        {
            float u = (l1 > l0) ? (t - l0) / (l1 - l0) : 0.0f;
            return lerp(gGradient.keyColor[i], gGradient.keyColor[i + 1], u);
        }
    }
    return gGradient.keyColor[gGradient.keyCount - 1];
}

// 移動カーブ LUT（32サンプル＝float4[8]）を t(0..1) で区分線形サンプル。
float SampleMotionLUT(float t)
{
    t = saturate(t);
    float f = t * kMotionLutLastIndex;
    int i = (int) floor(f);
    if (i >= kMotionLutLastIndex) return gOrbit.motionLUT[kMotionLutLastIndex >> 2][kMotionLutLastIndex & 3];
    float fr = f - (float) i;
    int j = i + 1;
    float a = gOrbit.motionLUT[i >> 2][i & 3];
    float b = gOrbit.motionLUT[j >> 2][j & 3];
    return lerp(a, b, fr);
}

// 周回半径の倍率（生成時の円=1）。0 にすると比率が戻せなくなるので下限を持たせる。
float OrbitRadiusScale(float t)
{
    return max(lerp(1.0f, gOrbit.radiusEndRatio, SampleMotionLUT(t)), kEpsilonLoose);
}

[numthreads(1024, 1, 1)]
void main(uint3 DTid : SV_DispatchThreadID)
{
    uint particleIndex = DTid.x;
    if (particleIndex < kMaxParticles)
    {
        // lifeTime > 0 を生存条件とする（Init CS 直後は全粒子 lifeTime=0 で死亡扱い）
        if (gParticles[particleIndex].lifeTime > 0.0f)
        {
            if (gOrbit.convergeEnable > 0.5f)
            {
                // 収束：velocity に保持した spawn 位置から convergeCenter へ、カーブ進行度で寄せる。
                float tt = saturate(gParticles[particleIndex].currentTime / gParticles[particleIndex].lifeTime);
                float s = SampleMotionLUT(tt);
                gParticles[particleIndex].translate =
                    lerp(gParticles[particleIndex].velocity, gOrbit.convergeCenter, s);
            }
            else if (gOrbit.enabled > 0.5f)
            {
                // 中心の移動に追従（剛体として平行移動）。今フレームに Emit された粒子（currentTime==0）は
                // すでに新しい中心で生まれているので足さない。
                float3 p = gParticles[particleIndex].translate;
                if (gParticles[particleIndex].currentTime > 0.0f) p += gOrbit.centerDelta;
                // 2軸の剛体回転。半径一定＝外に出ない。
                float3 rel = p - gOrbit.center;
                // tumble：帯自体を回す（別軸）
                rel = RotateAxis(rel, gOrbit.tumbleAxis, gOrbit.tumbleSpeed * gPerFrame.deltaTime);
                // spin：帯上を流れる（現在のリング法線まわり）
                rel = RotateAxis(rel, gOrbit.spinAxis, gOrbit.spinSpeed * gPerFrame.deltaTime);
                // 半径の収縮/拡大：前フレームとの倍率比をかける（太さの散らばりも同じ比で保たれる）。
                // spawn 直後（currentTime==0）は生成時の円＝倍率1 から始める。
                if (gOrbit.radiusEnable > 0.5f)
                {
                    float life = gParticles[particleIndex].lifeTime;
                    float cur = gParticles[particleIndex].currentTime;
                    float prevScale = (cur > 0.0f) ? OrbitRadiusScale(cur / life) : 1.0f;
                    float nextScale = OrbitRadiusScale((cur + gPerFrame.deltaTime) / life);
                    rel *= nextScale / prevScale;
                }
                gParticles[particleIndex].translate = gOrbit.center + rel;
            }
            else
            {
                gParticles[particleIndex].translate += gParticles[particleIndex].velocity * gPerFrame.deltaTime;
            }
            gParticles[particleIndex].currentTime += gPerFrame.deltaTime;

            // 3D姿勢：角速度ベクトルをクオータニオン積分（ジンバルロックなし）
            float3 w = gParticles[particleIndex].angularVel;
            float wl = length(w);
            if (wl > kEpsilonTiny)
            {
                float ang = wl * gPerFrame.deltaTime;
                float h = ang * 0.5f;
                float4 dq = float4((w / wl) * sin(h), cos(h));
                float4 q = QMul(dq, gParticles[particleIndex].orientation);
                gParticles[particleIndex].orientation = normalize(q);
            }

            // 寿命比率で色補間。グラデーションキーが2個以上なら多色補間、なければ start→end の2色。
            float t = saturate(gParticles[particleIndex].currentTime / gParticles[particleIndex].lifeTime);
            float4 col;
            if (gGradient.keyCount >= 2)
            {
                col = EvalGradient(t);
            }
            else
            {
                col = lerp(
                    gParticles[particleIndex].startColor,
                    gParticles[particleIndex].endColor,
                    t);
            }
            // Hue 回転（生存中のシームレス色変化）。位相を粒子ごとにばらしてパッと変わらないようにする。
            if (gGradient.hueEnable > 0.5f)
            {
                float phase = (gGradient.hueRandomPhase > 0.5f) ? (Hash01(particleIndex) * kTwoPi) : 0.0f;
                float ang = gGradient.hueSpeed * kTwoPi * gParticles[particleIndex].currentTime + phase;
                col.rgb = HueRotate(col.rgb, ang);
            }
            gParticles[particleIndex].color = col;

            // 寿命を超えたら FreeList に返す
            if (gParticles[particleIndex].currentTime >= gParticles[particleIndex].lifeTime)
            {
                gParticles[particleIndex].lifeTime = 0.0f;          // 死亡フラグ
                gParticles[particleIndex].scale    = float3(0, 0, 0); // VS で潰す
                gParticles[particleIndex].color.a  = 0.0f;          // PS discard

                int freeListIndex;
                InterlockedAdd(gFreeListIndex[0], 1, freeListIndex);
                if ((freeListIndex + 1) < (int) kMaxParticles)
                {
                    gFreeList[freeListIndex + 1] = particleIndex;
                }
                else
                {
                    InterlockedAdd(gFreeListIndex[0], -1);
                }
            }
        }
    }
}
