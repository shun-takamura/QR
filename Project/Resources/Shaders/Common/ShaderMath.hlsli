// シェーダーの共通の定数と小さな関数（いくつものシェーダーで同じ値を使う物だけを置く）。
// 1 つのシェーダーでしか使わない値は、そのファイルの頭に static const で置く。

#ifndef SHADER_MATH_HLSLI
#define SHADER_MATH_HLSLI

//===================================
// 円周率
//===================================
static const float kPi = 3.14159265f;
static const float kTwoPi = 6.2831853f;

//===================================
// 0 で割らない・0 とみなすための小さな値（大きい順）
//===================================
static const float kEpsilonLoose = 1e-3f;
static const float kEpsilon = 1e-4f;
static const float kEpsilonFine = 1e-5f;
static const float kEpsilonTiny = 1e-6f;
// まだ見つかっていない距離などに入れておく、十分大きな値
static const float kFarSentinel = 1e9f;

//===================================
// 色
//===================================
// 明るさ（輝度）の重み（Rec.709）
static const float3 kLuminanceWeights = float3(0.2125f, 0.7154f, 0.0721f);

//===================================
// 光
//===================================
// Schlick の近似のフレネルの指数
static const float kSchlickPower = 5.0f;
// 金属でない物の正面の反射率（F0）
static const float kDielectricF0 = 0.04f;
// 粗さの下限（0 だとハイライトが 1 点に集まって消える）
static const float kMinRoughness = 0.04f;
// 視差オクルージョン：真横に近い視線で発散しないよう置く視線の z の下限と、段の数の上限
static const float kParallaxMinViewZ = 0.1f;
static const int kParallaxMaxSteps = 64;
// Henyey-Greenstein の位相関数の分母の指数
static const float kHenyeyGreensteinPower = 1.5f;
// Henyey-Greenstein の分母が 0 にならない下限
static const float kHenyeyGreensteinMinDenominator = 1e-4f;
// x(1 − x) の頂点（x = 0.5 で 0.25）を 1 にそろえる倍率。薄い縁ほど光る形に使う
static const float kParabolaPeakScale = 4.0f;

//===================================
// ハッシュ（疑似乱数）の係数
//===================================
// frac(p * scale) と dot(p, p.yxz + offset) で混ぜるハッシュ（Dave Hoskins の hash33 / hash32）
static const float3 kHash3Scale = float3(0.1031f, 0.1030f, 0.0973f);
static const float kHash3Offset = 33.33f;
// 2 次元の値ノイズ用のハッシュ（frac(p * scale) と dot(p, p + offset)）
static const float2 kHash2Scale = float2(123.34f, 456.21f);
static const float kHash2Offset = 45.32f;
// frac(sin(dot(p, dir)) * scale) のハッシュ
static const float kSinHashScale = 43758.5453f;
static const float2 kSinHashDirection = float2(12.9898f, 78.233f);
static const float2 kSinHashDirectionAlt = float2(127.1f, 311.7f);
// 3 次元の値ノイズ用のハッシュ（frac(p * scale + offset) * multiplier）
static const float kValueHashScale = 0.3183099f;  // 1/π
static const float kValueHashOffset = 0.1f;
static const float kValueHashMultiplier = 17.0f;
// Interleaved Gradient Noise（画素ごとに散らすディザ。Jimenez 2014）
static const float2 kIgnDirection = float2(0.06711056f, 0.00583715f);
static const float kIgnScale = 52.9829189f;

//===================================
// 補間
//===================================
// 0〜1 の値を両端がなめらかな S 字に曲げる（smoothstep(0, 1, x) と同じ形。範囲の外へのクランプはしない）
float SmoothCurve01(float x)
{
    return x * x * (3.0f - 2.0f * x);
}

float2 SmoothCurve01(float2 x)
{
    return x * x * (3.0f - 2.0f * x);
}

float3 SmoothCurve01(float3 x)
{
    return x * x * (3.0f - 2.0f * x);
}

#endif // SHADER_MATH_HLSLI
