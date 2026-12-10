// ScreenDroplet.PS.hlsl
// 画面（レンズ）に付いた水滴（ScreenDropletEffect。13_RiverWater.md §9）。
// 水滴は状態を持たず、格子に分けてマスごとの乱数で位置・大きさ・現れる時刻を決める。
//   - 止まっている水滴（小さい物）：2 段の格子。周期ごとに位置・大きさ・出るかを引き直して現れ、大きさはそのままで薄れて消える。
//     マスのどこにでも置き、周りのマスも調べる（中心に寄せると格子に並んで見える）。付く範囲の内側ほど小さく、外側ほど大きい
//   - 垂れる水滴（大きい物）：列ごとに 1 粒。その場でつながりながら膨らみ、流れる向きへ加速して画面の外へ抜けて消える
//     （乾いて消えない）。通り道の止まっている水滴を消す（吸い込んで合体したように見える）。
//     通った跡には、ところどころ途切れる薄い筋と、取り残された小さな粒が残り、古い方から薄れる
//   - つながり：水滴ごとの「広がり」を足し合わせて境目を決める（メタボール）。近い水滴同士は橋でつながって 1 つになる
//
// 流れの向きは 2 通り（gRadial）：
//   - 重力（0）：水面すれすれ。画面の下の方に付き、大きい物が下へ垂れる。流れの座標 = (x, y)
//   - 放射（1）：雲の縦穴。画面の周り（ビネットと同じ測り方）に付き、すべての水滴が外へ流れる。
//     流れの座標 = (角度, 中心からの距離)。止まっている水滴の格子は対数極座標（マスが外ほど大きい正方形）で、
//     格子ごと外へ流す（gFlowSpeed）ので、水滴はマスをまたいでも切れずに流れていく。
//     さらに大きい水滴ほど速く滑り（gSizeSpeed）、途中の水滴とつながって細い筋を引く（全部が同じ速さだと泡に見える）
// 水滴の形・レンズ・光は画面の座標で作る（流れの座標でゆがまない）。
// 濡れ具合（gWetness）が上がるほど、数・大きさ・垂れる割合が増え、付く範囲が広がる。
// 水滴の中はレンズとして、丸みの分だけずらした位置の景色（逆さに縮んだ像）を映し、ふちを暗く、上側を光らせる。
// 画面の座標は画面の高さを 1 とする単位（横は縦横比を掛ける）。テクスチャの y は下向き。

#include "../Common/PostProcess.hlsli"
#include "../../Common/ShaderMath.hlsli"

struct PixelShaderOutput
{
    float4 color : SV_TARGET0;
};

Texture2D<float4> gTexture : register(t0);
SamplerState gSampler : register(s0);

// C++ の ScreenDropletEffect::ParamsCB と 1:1
cbuffer ScreenDropletParams : register(b0)
{
    float gTime;            // [s]
    float gWetness;         // 0..1
    float gDensity;         // 止まっている水滴の格子の細かさ（重力：画面の高さあたりのマス数／放射：1 周のマス数 ÷ 2π）
    float gSizeMin;         // 水滴の半径の下限（マスに対する割合）
    float gSizeMax;         // 上限
    float gDryScale;        // 濡れ具合 0 の時の大きさの倍率
    float gLifetime;        // 止まっている水滴が現れてから消えるまでの平均 [s]
    float gRefraction;      // レンズのずらしの強さ
    float gDripChance;      // 濡れ具合 1 の時に垂れる列の割合
    float gDripSpeed;       // 流れ始めの速さ [画面の高さ/s]（放射は中心からの距離の単位）
    float gDripColumns;     // 垂れる列の数（重力：画面の幅あたり／放射：1 周で × 2.5）
    float gTrailLength;     // 跡が薄れきるまでの長さ
    float gCoverageTopDry;  // 濡れ具合 0 の時、水滴が付き始める所（重力：画面の高さ 0=上端／放射：中心からの距離 0=中心・辺 0.71・角 1）
    float gCoverageTopWet;  // 濡れ具合 1 の時
    float gCoverageFade;    // 付き始めから濃くなる幅
    float gHighlight;       // 上側の光の強さ
    float gRimDarkness;     // ふちの暗さ
    float gDripRadius;      // 垂れる水滴の膨らみきった半径 [画面の高さ]
    float gDripAccel;       // 流れる速さの伸び（合体して重くなる分）[1/s]
    float gDripStepRate;    // 流れながらためらう回数 [回/s]
    float gDripGrow;        // 画面の外まで流れた時の大きさの伸び（1 で 2 倍）
    float gTopSizeScale;    // 付く範囲の内側の端での大きさの倍率（外側の端で 1）
    float gDripGrowTime;    // 垂れる水滴がその場で膨らむ時間 [s]
    float gTrailBeadSpacing;// 跡に残る粒の間隔
    float gSizeWetness;     // 大きさに使う濡れ具合（乾く時はゆっくり下がる＝見えている水滴が縮まない）
    float gRadial;          // 0 = 重力、1 = 放射
    float gFlowSpeed;       // 放射：止まっている水滴の格子が外へ流れる速さ（中心からの距離が e 倍になる回数 [1/s]）
    float gSizeSpeed;       // 大きい水滴が寿命の間に余分に滑る量 [マス]（大きさの 2 乗に比例・加速する。2 マス未満）
};

// 1 粒の広がりの届く範囲（半径の倍率）。広がりを足し合わせ、kEdge を越えた所を水滴にする。
// 1 粒だけなら kEdge の所がちょうど半径（d = 1）になる
static const float kReach = 1.4f;
static const float kEdge = 0.1176f; // (1 - 1 / kReach²)³
// 流れながらためらう強さ（1 未満なら止まらない＝なめらか）
static const float kHesitation = 0.35f;
// 垂れる水滴が消える所（流れの座標の v。重力は画面の下端の少し先、放射は角の少し先）
static const float kDripEnd = 1.2f;

// ---- 止まっている水滴の格子 ----
// 放射の格子の周方向のマスの最小の数
static const float kMinAngularCells = 3.0f;
// 1 マス半外まで水滴が付かなければ調べない（放射の付く度合いは画面の高さ 1 あたり最大 1.42 変わる＝1 / (0.5 × √2)）
static const float kPresenceMarginCells = 1.5f;
static const float kRadialCoverageSlope = 1.42f;
// 大きい水滴が余分に滑る量の上限 [マス]（上流を 2 マスまでしか調べないため）
static const float kMaxSlideCells = 1.8f;
// 寿命の下限 [s] と、マスごとの寿命のばらつき（倍率の最小・最大）
static const float kMinLifetime = 0.1f;
static const float kLifetimeVariationMin = 0.6f;
static const float kLifetimeVariationMax = 1.4f;
// 周期の始まりをずらす量・現れるたびに引き直す鍵の歩幅・形の乱数をずらす量
static const float kLifePhaseSpread = 7.13f;
static const float kRespawnKeyStride = 13.17f;
static const float kShapeSeedOffset = 5.3f;
// マスの中で水滴を置く範囲（端からの余白と幅）
static const float kDropCellMargin = 0.1f;
static const float kDropCellSpan = 0.8f;
// 付く割合の境目の鋭さ
static const float kExistSharpness = 8.0f;
// 大きさの偏り：内側は小さい方へ、外側は大きい方へ（乱数に掛ける指数）
static const float kSizeBiasInner = 2.0f;
static const float kSizeBiasOuter = 0.6f;
// 現れきるまで・薄れ始めるまで（寿命の割合）
static const float kDropAppearTime = 0.05f;
static const float kDropFadeStart = 0.35f;
// これより滑った水滴は通った所に筋を引く [マス]。筋の太さ（半径に対する割合）
static const float kStreakMinSlide = 0.2f;
static const float kStreakWidthRatio = 0.3f;
// 細かい方の段：格子の細かさ・大きさの倍率・乱数の種
static const float kFineLayerDensity = 1.7f;
static const float kFineLayerSize = 0.85f;
static const float kFineLayerSalt = 17.0f;

// ---- 水滴 1 粒の形 ----
// 流れる向きの後ろを縮め、前をふくらませる倍率
static const float kDropBackSquash = 0.85f;
static const float kDropFrontBulge = 1.1f;
// 縦横の伸びの範囲
static const float kDropStretchMin = 0.8f;
static const float kDropStretchMax = 1.25f;
// ふちのでこぼこ：2 つの波の強さと山の数（2 つ目は位相の散らし方も）
static const float kWobbleAmplitude1 = 0.1f;
static const float kWobbleLobes1 = 3.0f;
static const float kWobbleAmplitude2 = 0.06f;
static const float kWobbleLobes2 = 5.0f;
static const float kWobblePhaseScale2 = 12.0f;
// 光の当たる所（水滴の中の左上）と、その広がり
static const float2 kHighlightCenter = float2(-0.35f, -0.4f);
static const float kHighlightRadius = 0.45f;
// 小さな水滴の光を弱める：弱め始める・弱めない半径（画面の高さの単位）
static const float kHighlightMinRadius = 0.004f;
static const float kHighlightFullRadius = 0.012f;

// ---- 筋・跡 ----
// 線分の長さの 2 乗の下限
static const float kMinSegmentLengthSq = 1e-8f;
// 古い方の端の太さ・濃さ（新しい方に対する割合）
static const float kStreakTailWidth = 0.3f;
static const float kStreakTailOpacity = 0.2f;
// 筋の縁のぼかし（太さに対する割合）と、筋の濃さ
static const float kStrandEdgeSoftness = 0.3f;
static const float kStrandOpacity = 0.55f;

// ---- 付く範囲 ----
// 濡れ始めから付き始めきるまでの濡れ具合
static const float kPresenceWetnessRamp = 0.3f;
// 乾いている時・濡れている時の付く割合
static const float kPresenceDry = 0.25f;
static const float kPresenceWet = 0.7f;

// ---- 垂れる水滴 ----
// 放射の時の列の数（gDripColumns に対する倍率）と最小の数
static const float kRadialDripColumnScale = 2.5f;
static const float kMinRadialDripColumns = 3.0f;
// 流れ始めてから横揺れが出きるまでの速さ
static const float kDripWobbleEase = 8.0f;
// 横揺れ：2 つの波の細かさと強さ（2 つ目は乱数の散らし方も）
static const float kDripWobbleFrequency1 = 7.0f;
static const float kDripWobbleAmplitude1 = 0.06f;
static const float kDripWobbleFrequency2 = 15.0f;
static const float kDripWobbleSeedScale2 = 17.0f;
static const float kDripWobbleAmplitude2 = 0.025f;
// 列ごとの乱数の種
static const float kDripColumnSeed = 91.7f;
// 垂れ始める濡れ具合（始め・出きり）
static const float kDripWetnessStart = 0.2f;
static const float kDripWetnessEnd = 0.8f;
// 速さ・膨らむ時間・ためらいの速さの下限
static const float kMinDripParameter = 0.01f;
// 1 粒ごとの速さ・膨らむ時間・大きさのばらつき（倍率の最小・最大）
static const float kDripVariationMin = 0.7f;
static const float kDripVariationMax = 1.3f;
static const float kDripRadiusVariationMin = 0.8f;
static const float kDripRadiusVariationMax = 1.2f;
// 解の公式の 4ac の 4
static const float kQuadraticDiscriminantScale = 4.0f;
// 抜けきってから次の 1 粒までの間 [s]（最小・最大）
static const float kDripRestMin = 0.3f;
static const float kDripRestMax = 1.5f;
// 列ごとに周期の始まりをずらす量
static const float kDripPhaseSpread = 3.1f;
// 1 粒ごとに膨らむ場所を引き直す乱数の種
static const float kDripRespawnColumnScale = 1.37f;
static const float kDripRespawnCycleScale = 7.31f;
static const float kDripRespawnOffset = 11.0f;
// 列の中で膨らむ範囲（端からの余白と幅）
static const float kDripColumnMargin = 0.2f;
static const float kDripColumnSpan = 0.6f;
// 膨らむ所の v の最大
static const float kDripStartMaxV = 0.92f;
// 膨らみ始めの大きさ（最後の大きさに対する割合）
static const float kDripGrowStartScale = 0.35f;
// 通り道の水滴を吸い込む幅（半径の何倍）
static const float kDripEatReach = 1.5f;
// 先頭の粒の形の乱数の種
static const float kDripHeadSeed = 37.1f;
// 跡の筋：途切れる区切りの長さ（半径の何倍）・乱数の種・残る割合の境目・太さ（半径に対する割合）
static const float kTrailSegmentLength = 1.2f;
static const float kTrailColumnSeed = 3.1f;
static const float kTrailDripSeed = 11.0f;
static const float kTrailKeepStart = 0.25f;
static const float kTrailKeepEnd = 0.45f;
static const float kTrailWidthRatio = 0.22f;
// 跡の粒：乱数の種・残らない割合・先頭から離れる距離（半径の何倍）・大きさ・横のずれ
static const float kBeadColumnSeed = 5.7f;
static const float kBeadDripSeed = 23.0f;
static const float kBeadIndexSeed = 1.13f;
static const float kBeadSkipChance = 0.45f;
static const float kBeadClearance = 1.2f;
static const float kBeadRadiusMin = 0.15f;
static const float kBeadRadiusMax = 0.35f;
static const float kBeadSpread = 0.4f;

// ---- 仕上げ ----
// 水滴とみなす広がりの範囲（kEdge に対する倍率。始め・終わり）
static const float kCoverStartScale = 0.75f;
static const float kCoverEndScale = 1.6f;

// main で決める画面の形
static float gAspect;   // 縦横比
static float2 gCenter;  // 画面の中心
static float gRadius;   // 中心から角までの長さ（放射の中心からの距離 1 の長さ）

float3 Hash32(float2 p)
{
    float3 q = frac(float3(p.xyx) * kHash3Scale);
    q += dot(q, q.yxz + kHash3Offset);
    return frac((q.xxy + q.yxx) * q.zyx);
}

bool IsRadial()
{
    return gRadial > 0.5f;
}

// ---------------------------------------------------------------------------
// 流れの座標（u = 流れに直交、v = 流れる向き）
//   重力：(x, y)。放射：(画面を正方形に直した中での角度, 中心からの距離)。距離はビネットと同じ測り方
//   （0=中心、辺の中央 0.71、角 1）なので、付く範囲の値と垂れる水滴の v がそろう
// ---------------------------------------------------------------------------

static const float kSqrtHalf = 0.70710678f;

float2 ToFlow(float2 p)
{
    if (!IsRadial())
    {
        return p;
    }
    const float2 n = (p - gCenter) / gCenter;
    return float2(atan2(n.y, n.x), length(n) * kSqrtHalf);
}

float2 FlowToScreen(float2 f)
{
    if (!IsRadial())
    {
        return f;
    }
    return gCenter + gCenter * (f.y / kSqrtHalf) * float2(cos(f.x), sin(f.x));
}

// u が 1 増えた時の画面上の長さ（放射は楕円の周の長さ）
float FlowAcrossScale(float2 f)
{
    if (!IsRadial())
    {
        return 1.0f;
    }
    return length(gCenter * float2(-sin(f.x), cos(f.x))) * max(f.y, kEpsilonLoose) / kSqrtHalf;
}

// 流れる向き（画面）。水滴の重い側（ふくらむ側）
float2 FlowDown(float2 p)
{
    if (!IsRadial())
    {
        return float2(0.0f, 1.0f);
    }
    const float2 g = (p - gCenter) / (gCenter * gCenter);
    return g / max(length(g), kEpsilonTiny);
}

// 水滴が付く度合いを測る値：重力は画面の高さ（0=上端）、放射は流れの座標の v（中心からの距離）
float CoverageMetric(float2 p)
{
    return IsRadial() ? ToFlow(p).y : p.y;
}

// ---------------------------------------------------------------------------
// 止まっている水滴の格子（重力：正方形のマス／放射：対数極座標のマスを外へ流す）
// ---------------------------------------------------------------------------

float AngularCells(float density)
{
    return max(round(kTwoPi * density), kMinAngularCells);
}

float2 ToGrid(float2 p, float density)
{
    if (!IsRadial())
    {
        return p * density;
    }
    const float k = AngularCells(density) / kTwoPi;
    const float2 d = p - gCenter;
    const float rho = max(length(d) / gRadius, kEpsilonLoose);
    return float2(atan2(d.y, d.x) * k, (log(rho) - gFlowSpeed * gTime) * k);
}

float2 GridToScreen(float2 g, float density)
{
    if (!IsRadial())
    {
        return g / density;
    }
    const float k = AngularCells(density) / kTwoPi;
    const float theta = g.x / k;
    const float rho = exp(g.y / k + gFlowSpeed * gTime);
    return gCenter + gRadius * rho * float2(cos(theta), sin(theta));
}

// マス 1 つの画面上の大きさ（放射は外ほど大きい）
float GridCellSize(float2 g, float density)
{
    if (!IsRadial())
    {
        return 1.0f / density;
    }
    const float k = AngularCells(density) / kTwoPi;
    return gRadius * exp(g.y / k + gFlowSpeed * gTime) / k;
}

// 乱数を引くためのマスの番号（放射は 1 周で同じマスに戻す）
float2 GridHashId(float2 id, float density)
{
    if (!IsRadial())
    {
        return id;
    }
    const float n = AngularCells(density);
    return float2(id.x - n * floor((id.x + n * 0.5f) / n), id.y);
}

// ---------------------------------------------------------------------------
// 水滴を足し合わせる（メタボール）
// ---------------------------------------------------------------------------

struct DropSum
{
    float field;    // 広がりの合計
    float opacity;  // 不透明度（広がりで重み付けした合計）。つながった水滴は形を共有し、濃さは混ざる
    float2 offset;  // レンズのずらし（広がりで重み付けした合計）
    float light;    // 光（一番強い物）
    float trail;    // 筋の覆い（足し合わせずに一番強い物）
    float2 trailOffset;
};

DropSum EmptySum()
{
    DropSum s;
    s.field = 0.0f;
    s.opacity = 0.0f;
    s.offset = float2(0.0f, 0.0f);
    s.light = 0.0f;
    s.trail = 0.0f;
    s.trailOffset = float2(0.0f, 0.0f);
    return s;
}

// 水滴 1 粒を足す。local = 水滴の中心からの位置、radius = 半径（どちらも画面の高さの単位）、shape = 形の乱数 0..1、
// opacity = 不透明度（現れる・消える時は大きさを変えずにこれで薄くする）、down = 流れる向き（重い側がふくらむ）。
// 形は乱数で向き・縦横の伸び・ふちのでこぼこを変える（真円だと作り物に見える）
void AddDrop(inout DropSum sum, float2 local, float radius, float3 shape, float opacity, float2 down)
{
    const float2 q = local / max(radius, kEpsilonFine);
    // 重さで流れる側が少しふくらむ
    const float2 across = float2(-down.y, down.x);
    float along = dot(q, down);
    along *= (along > 0.0f) ? kDropBackSquash : kDropFrontBulge;
    const float2 qs = across * dot(q, across) + down * along;
    // 形を測る座標：向きを回して縦横に伸ばす
    const float angle = shape.x * kTwoPi;
    const float c = cos(angle);
    const float sn = sin(angle);
    float2 k = float2(c * qs.x - sn * qs.y, sn * qs.x + c * qs.y);
    const float stretch = lerp(kDropStretchMin, kDropStretchMax, shape.y);
    k *= float2(stretch, 1.0f / stretch);
    // ふちのでこぼこ
    const float around = atan2(k.y, k.x);
    const float wobble = 1.0f + kWobbleAmplitude1 * sin(kWobbleLobes1 * around + shape.z * kTwoPi) + kWobbleAmplitude2 * sin(kWobbleLobes2 * around + shape.x * kWobblePhaseScale2);
    const float d = length(k) / wobble / kReach;
    if (d >= 1.0f)
    {
        return;
    }
    float w = 1.0f - d * d;
    w = w * w * w;
    sum.field += w;
    sum.opacity += w * opacity;
    // 丸みの分だけ外の景色を逆向きに引く（小さな逆さの像）
    sum.offset += -qs * gRefraction * radius * w;
    // 光は画面の向きのまま左上。小さな水滴は光だけが目立って白い点に見えるので弱める
    const float light = smoothstep(kHighlightRadius, 0.0f, length(q - kHighlightCenter)) * smoothstep(kHighlightMinRadius, kHighlightFullRadius, radius);
    sum.light = max(sum.light, light * saturate(w / kEdge) * opacity);
}

// 細い筋（線分 a→b、太さ width）を足す。筋は足し合わせない（水滴の広がりを太らせない）。b が新しい側
void AddStreak(inout DropSum sum, float2 p, float2 a, float2 b, float width, float strength)
{
    const float2 ab = b - a;
    const float t = saturate(dot(p - a, ab) / max(dot(ab, ab), kMinSegmentLengthSq));
    const float2 diff = p - (a + ab * t);
    // 古い方ほど細く薄い
    const float w = width * lerp(kStreakTailWidth, 1.0f, t);
    const float cover = smoothstep(w, w * kStrandEdgeSoftness, length(diff)) * lerp(kStreakTailOpacity, 1.0f, t) * strength * kStrandOpacity;
    if (cover > sum.trail)
    {
        sum.trail = cover;
        sum.trailOffset = -diff / max(w, kEpsilonFine) * gRefraction * w;
    }
}

// 濡れているほど付く範囲が広がり（重力は上へ、放射は内へ）、数も増える
float CoverageTop()
{
    return lerp(gCoverageTopDry, gCoverageTopWet, gWetness);
}

float Presence(float metric)
{
    const float top = CoverageTop();
    const float mask = smoothstep(top, top + max(gCoverageFade, kEpsilonLoose), metric);
    return mask * smoothstep(0.0f, kPresenceWetnessRamp, gWetness) * lerp(kPresenceDry, kPresenceWet, gWetness);
}

// ---------------------------------------------------------------------------
// 垂れる水滴（流れの座標で動かす）
// ---------------------------------------------------------------------------

struct Drip
{
    bool active;
    float startV;   // 膨らんだ所（流れ始めの v）
    float headV;    // 今の先頭の v
    float radius;   // 今の大きさ
    float u0;       // 膨らんだ所の u
    float width;    // 列の幅（u）
    float seed;     // この 1 粒の乱数（揺れ方・跡の粒）
};

float DripColumnWidth()
{
    return IsRadial() ? kTwoPi / max(round(gDripColumns * kRadialDripColumnScale), kMinRadialDripColumns) : gAspect / max(gDripColumns, 1.0f);
}

// 流れながらの u。ゆるく小さく横に揺れる（膨らんだ所ではまっすぐ）
float DripU(Drip drip, float v)
{
    const float dv = max(v - drip.startV, 0.0f);
    const float ease = saturate(dv * kDripWobbleEase);
    return drip.u0 + (sin(dv * kDripWobbleFrequency1 + drip.seed * kTwoPi) * kDripWobbleAmplitude1
                    + sin(dv * kDripWobbleFrequency2 + drip.seed * kDripWobbleSeedScale2) * kDripWobbleAmplitude2) * drip.width * ease;
}

float2 DripScreen(Drip drip, float v, float uOffset)
{
    return FlowToScreen(float2(DripU(drip, v) + uOffset, v));
}

// 列 column の今の垂れる水滴。その場で膨らむ → 流れ始めて加速 → 画面の外へ抜けて消える → 間を空けて次の 1 粒
Drip GetDrip(float column)
{
    Drip drip;
    drip.active = false;
    drip.width = DripColumnWidth();
    drip.u0 = 0.0f;
    drip.startV = 0.0f;
    drip.headV = 0.0f;
    drip.radius = 0.0f;
    drip.seed = 0.0f;

    const float3 h = Hash32(float2(column, kDripColumnSeed));
    const float chance = gDripChance * smoothstep(kDripWetnessStart, kDripWetnessEnd, gWetness);
    if (h.x >= chance)
    {
        return drip;
    }

    const float speed = max(gDripSpeed, kMinDripParameter) * lerp(kDripVariationMin, kDripVariationMax, h.z);
    const float growTime = max(gDripGrowTime, kMinDripParameter) * lerp(kDripVariationMin, kDripVariationMax, h.y);
    const float accel = max(gDripAccel, 0.0f);
    // 一番内側から膨らんだ時に抜けきるまでの時間で 1 周期を決める（周期の長さが粒ごとに変わると時刻が飛ぶため）
    const float firstV = gCoverageTopWet + gCoverageFade;
    const float maxTravel = kDripEnd - firstV;
    const float maxSlideTime = (accel > kEpsilon)
        ? (-1.0f + sqrt(1.0f + kQuadraticDiscriminantScale * accel * maxTravel / speed)) / (2.0f * accel) / (1.0f - kHesitation)
        : maxTravel / speed / (1.0f - kHesitation);
    const float cycle = growTime + maxSlideTime + lerp(kDripRestMin, kDripRestMax, h.y);

    const float cycles = gTime / cycle + h.z * kDripPhaseSpread;
    const float t = frac(cycles) * cycle;
    // 1 粒ごとに膨らむ場所を引き直す（列の中のどこか・付く範囲のどこか）
    const float3 n = Hash32(float2(column * kDripRespawnColumnScale, floor(cycles) * kDripRespawnCycleScale + kDripRespawnOffset));
    drip.seed = n.z;
    drip.u0 = (column + kDripColumnMargin + kDripColumnSpan * n.x) * drip.width;
    drip.startV = lerp(firstV, kDripStartMaxV, n.y);
    const float radius = gDripRadius * lerp(kDripRadiusVariationMin, kDripRadiusVariationMax, h.z);

    if (t < growTime)
    {
        // その場で膨らむ（まわりの水滴を集めてつながっていく）
        drip.active = true;
        drip.headV = drip.startV;
        drip.radius = radius * lerp(kDripGrowStartScale, 1.0f, smoothstep(0.0f, 1.0f, t / growTime));
        return drip;
    }

    // 流れる：加速しながら、少しためらう（止まりはしないのでなめらか）
    const float ts = t - growTime;
    const float rate = max(gDripStepRate, kMinDripParameter) * kTwoPi;
    const float distance = speed * (ts + accel * ts * ts - kHesitation * sin(rate * ts) / rate);
    const float travel = kDripEnd - drip.startV;
    if (distance > travel)
    {
        return drip; // 画面の外へ抜けた。次の 1 粒までの間
    }
    drip.active = true;
    drip.headV = drip.startV + distance;
    // 進むほど大きくなる（吸い込んだ分）
    drip.radius = radius * (1.0f + gDripGrow * distance / max(travel, kEpsilonLoose));
    return drip;
}

// 止まっている水滴が、垂れる水滴の通り道にある（吸い込まれた）か
bool EatenByDrip(float2 center)
{
    const float2 f = ToFlow(center);
    const Drip drip = GetDrip(floor(f.x / DripColumnWidth()));
    if (!drip.active || f.y < drip.startV - drip.radius || f.y > drip.headV + drip.radius)
    {
        return false;
    }
    return abs(f.x - DripU(drip, f.y)) * FlowAcrossScale(f) < drip.radius * kDripEatReach;
}

void AddDripLayer(inout DropSum sum, float2 p)
{
    const float2 f = ToFlow(p);
    const float column = floor(f.x / DripColumnWidth());
    const Drip drip = GetDrip(column);
    if (!drip.active)
    {
        return;
    }
    const float2 down = FlowDown(p);

    // 先頭の粒（止まっている水滴とつながる）
    AddDrop(sum, p - DripScreen(drip, drip.headV, 0.0f), drip.radius, Hash32(float2(column, kDripHeadSeed + drip.seed)), 1.0f, down);

    // 通った跡（膨らんだ所から先頭の少し手前まで）。古い方＝先頭から遠いほど薄れる
    const float behind = drip.headV - f.y;
    if (f.y < drip.startV || behind < drip.radius * 0.5f)
    {
        return;
    }
    const float fade = 1.0f - saturate(behind / max(gTrailLength, kEpsilonLoose));
    if (fade <= 0.0f)
    {
        return;
    }

    // 薄い濡れた筋。ところどころ途切れる（水が切れて乾いた所）
    {
        const float segment = max(drip.radius * kTrailSegmentLength, kEpsilonLoose);
        const float3 g = Hash32(float2(column * kTrailColumnSeed + drip.seed * kTrailDripSeed, floor((f.y - drip.startV) / segment)));
        const float keep = smoothstep(kTrailKeepStart, kTrailKeepEnd, g.x);
        const float trailWidth = drip.radius * kTrailWidthRatio;
        const float dx = (f.x - DripU(drip, f.y)) * FlowAcrossScale(f);
        const float cover = smoothstep(trailWidth, trailWidth * kStrandEdgeSoftness, abs(dx)) * fade * keep * kStrandOpacity;
        if (cover > sum.trail)
        {
            sum.trail = cover;
            sum.trailOffset = float2(-down.y, down.x) * (-dx / max(trailWidth, kEpsilonFine) * gRefraction * trailWidth);
        }
    }

    // 取り残された小さな粒。画面上の位置に留まり（先頭と一緒に動かない）、古い方から薄れる
    const float spacing = max(gTrailBeadSpacing, kEpsilonLoose);
    const float index = floor((f.y - drip.startV) / spacing);
    [unroll]
    for (int j = -1; j <= 1; ++j)
    {
        const float i = index + j;
        const float3 b = Hash32(float2(column * kBeadColumnSeed + drip.seed * kBeadDripSeed, i * kBeadIndexSeed));
        if (b.x < kBeadSkipChance)
        {
            continue; // 粒が残らなかった所
        }
        const float bv = drip.startV + (i + b.y) * spacing;
        const float beadBehind = drip.headV - bv;
        if (bv < drip.startV || beadBehind < drip.radius * kBeadClearance)
        {
            continue;
        }
        const float beadFade = 1.0f - saturate(beadBehind / max(gTrailLength, kEpsilonLoose));
        if (beadFade <= 0.0f)
        {
            continue;
        }
        const float radius = drip.radius * lerp(kBeadRadiusMin, kBeadRadiusMax, b.z);
        const float uOffset = (b.z - 0.5f) * drip.radius * kBeadSpread / FlowAcrossScale(float2(DripU(drip, bv), bv));
        AddDrop(sum, p - DripScreen(drip, bv, uOffset), radius, b, beadFade, down);
    }
}

// ---------------------------------------------------------------------------
// 止まっている水滴（小さい物。大きさはそのままで薄れて消える。放射では格子ごと外へ流れる）
// ---------------------------------------------------------------------------

// 1 段。density = 格子の細かさ
void AddStaticLayer(inout DropSum sum, float2 p, float density, float sizeScale, float salt)
{
    const float2 g = ToGrid(p, density);
    // 外（下）のマスほど付きやすいので、1 マス半外まで水滴が付かなければ調べない
    // （放射の付く度合いは画面の高さ 1 あたり最大 1.42 変わる＝縦方向で 1 / (0.5 × √2)）
    const float margin = kPresenceMarginCells * GridCellSize(g, density) * (IsRadial() ? kRadialCoverageSlope : 1.0f);
    if (Presence(CoverageMetric(p) + margin) <= 0.0f)
    {
        return;
    }

    const float top = CoverageTop();
    const float2 base = floor(g);
    // 大きい水滴は余分に滑るので、流れの上流（内側・上）は 2 マスまで調べる
    const float slideCells = clamp(gSizeSpeed, 0.0f, kMaxSlideCells);
    [unroll]
    for (int y = -2; y <= 1; ++y)
    {
        [unroll]
        for (int x = -1; x <= 1; ++x)
        {
            const float2 id = base + float2(x, y);
            const float2 hashId = GridHashId(id, density);
            const float3 h = Hash32(hashId + salt);
            // 周期（マスごとに長さと始まりをずらす）。現れるたびに位置・大きさ・形・出るかを引き直す
            const float period = max(gLifetime, kMinLifetime) * lerp(kLifetimeVariationMin, kLifetimeVariationMax, h.z);
            const float cycles = gTime / period + h.x * kLifePhaseSpread;
            const float t = frac(cycles);
            const float2 key = hashId + salt + floor(cycles) * kRespawnKeyStride;
            const float3 r = Hash32(key);
            const float3 shape = Hash32(key + kShapeSeedOffset);
            // マスのどこにでも置く（隣のマスも調べるのではみ出しても切れない）
            const float2 origin = id + kDropCellMargin + r.xy * kDropCellSpan;
            // 大きい水滴ほど速く滑る（加速）。小さい水滴は格子の流れのまま
            const float slide = slideCells * r.z * r.z * t * t;
            const float2 cellPosition = origin + float2(0.0f, slide);
            const float2 center = GridToScreen(cellPosition, density);
            // 付く割合は水滴の中心で決める（水滴の途中で欠けないように）
            const float metric = CoverageMetric(center);
            const float exist = saturate((Presence(metric) - shape.y) * kExistSharpness);
            if (exist <= 0.0f)
            {
                continue;
            }
            // 付く範囲の内側ほど小さく（小さい方へ偏る）、外側ほど大きく（大きい方へ偏る）
            const float depth = saturate((metric - top) / max(1.0f - top, kEpsilonLoose));
            const float sizeRandom = pow(r.z, lerp(kSizeBiasInner, kSizeBiasOuter, depth));
            const float sizeAtDepth = lerp(gTopSizeScale, 1.0f, depth);
            // すぐ現れ、少し留まってからだんだん薄れて消える（縮めると違和感があるので大きさは変えない）。
            // 濡れ具合が下がって付く割合を割った所も薄れて消える
            const float life = smoothstep(0.0f, kDropAppearTime, t) * (1.0f - smoothstep(kDropFadeStart, 1.0f, t));
            const float opacity = life * exist;
            const float radius = lerp(gSizeMin, gSizeMax, sizeRandom) * GridCellSize(cellPosition, density) * sizeScale * sizeAtDepth;
            if (opacity <= kEpsilonLoose || EatenByDrip(center))
            {
                continue;
            }
            AddDrop(sum, p - center, radius, shape, opacity, FlowDown(center));
            // 滑った水滴は通った所に細い筋を引く（途中の水滴とつながって垂れていくように見える）
            if (slide > kStreakMinSlide)
            {
                AddStreak(sum, p, GridToScreen(origin, density), center, radius * kStreakWidthRatio, opacity);
            }
        }
    }
}

PixelShaderOutput main(VertexShaderOutput input)
{
    PixelShaderOutput output;
    const float2 uv = input.texcoord;
    const float4 scene = gTexture.Sample(gSampler, uv);

    uint width;
    uint height;
    gTexture.GetDimensions(width, height);
    gAspect = float(width) / max(float(height), 1.0f);
    gCenter = float2(gAspect * 0.5f, 0.5f);
    gRadius = length(gCenter);
    const float2 p = float2(uv.x * gAspect, uv.y);

    // 大小 2 段と垂れる水滴を同じ広がりに足し合わせる（互いにつながる）
    const float sizeScale = lerp(gDryScale, 1.0f, gSizeWetness);
    DropSum sum = EmptySum();
    AddStaticLayer(sum, p, gDensity, sizeScale, 0.0f);
    AddStaticLayer(sum, p, gDensity * kFineLayerDensity, sizeScale * kFineLayerSize, kFineLayerSalt);
    AddDripLayer(sum, p);

    // 広がりが kEdge を越えた所が水滴。筋とは覆いの強い方を使う
    float cover = smoothstep(kEdge * kCoverStartScale, kEdge * kCoverEndScale, sum.field) * sum.opacity / max(sum.field, kEpsilonFine);
    float2 offset = sum.offset / max(sum.field, kEpsilonFine);
    float light = sum.light;
    if (sum.trail > cover)
    {
        cover = sum.trail;
        offset = sum.trailOffset;
        light = 0.0f;
    }
    if (cover <= 0.0f)
    {
        output.color = scene;
        return output;
    }

    const float2 lensUv = saturate(uv + float2(offset.x / gAspect, offset.y));
    float3 lens = gTexture.Sample(gSampler, lensUv).rgb;
    // ふち（覆いの変わり目）を暗く
    lens *= 1.0f - gRimDarkness * saturate(cover * (1.0f - cover) * kParabolaPeakScale);
    float3 color = lerp(scene.rgb, lens, cover);
    color += light * gHighlight * cover;

    output.color = float4(color, scene.a);
    return output;
}
