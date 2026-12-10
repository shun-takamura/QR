// 切断（Shatterline の切断演出。Documents/Tasks/26_ShatterlineSlice.md）。
// 切断面（ワールドの平面）に沿って、溶接跡のような赤熱の線を光らせる。
//   - Object3D の PS：そのまま include する → b8 の SliceBuffer（オブジェクトごと）を宣言する
//   - プリミティブ：SLICE_NO_CBUFFER を定義してから include し、Material に SliceConstants を持たせる
// C++ の SliceConstants（Material.h）と同じ並び。

#ifndef SLICE_HLSLI
#define SLICE_HLSLI

#include "../Common/ShaderMath.hlsli"

static const int kSliceModeOff = 0;        // 切断なし
static const int kSliceModeWeld = 1;       // 溶接線（割らずに線だけ光らせる）
static const int kSliceModeKeepFront = 2;  // 割る：切断面の法線の向きの側を残す
static const int kSliceModeKeepBack = 3;   // 割る：切断面の法線と反対の側を残す

struct SliceConstants
{
    float4 plane;          // xyz = 切断面の単位法線、w = 面の距離（dot(n, x) = w が面）
    float4 color;          // rgb = 赤熱の色×強さ（1 を超えてよい）、w = 熱 0..1（0 で消える）
    int mode;              // kSliceMode…
    float width;           // 光る帯の半幅 [m]
    float noiseScale;      // 帯のゆらぎの細かさ [1/m]
    float noiseAmplitude;  // 帯のゆらぎの振れ幅 [m]
    float4 eye;            // xyz = カメラ位置、w = 発光パスの倍率
    float4x4 viewProjection;  // カメラの VP（切り口の深度に使う。カメラ位置と一緒に実体の Update が毎フレーム書く）
};

#ifndef SLICE_NO_CBUFFER
cbuffer SliceBuffer : register(b8)
{
    SliceConstants gSlice;
}
#endif

static const float kSliceMinWidth = 1e-4f;      // 幅 0 で割らないための下限
static const float kSliceCoreSharpness = 6.0f;  // 帯の中心の白熱の鋭さ（大きいほど細い）
static const float3 kSliceCoreColor = float3(1.0f, 0.85f, 0.6f);  // 帯の中心の白熱の色
static const float kSliceNoiseOctave2Scale = 2.03f;  // 2 段目のノイズの細かさの倍率
static const float3 kSliceNoiseOctave2Offset = float3(17.1f, 5.3f, 9.7f);  // 2 段目のノイズをずらす量
static const float kSliceNoiseOctave1Weight = 0.65f;
static const float kSliceNoiseOctave2Weight = 0.35f;

float SliceHash(float3 p)
{
    p = frac(p * kValueHashScale + kValueHashOffset);
    p *= kValueHashMultiplier;
    return frac(p.x * p.y * p.z * (p.x + p.y + p.z));
}

// 3D 値ノイズ（0..1）
float SliceValueNoise(float3 x)
{
    float3 i = floor(x);
    float3 f = frac(x);
    f = SmoothCurve01(f);
    return lerp(
        lerp(lerp(SliceHash(i + float3(0, 0, 0)), SliceHash(i + float3(1, 0, 0)), f.x),
             lerp(SliceHash(i + float3(0, 1, 0)), SliceHash(i + float3(1, 1, 0)), f.x), f.y),
        lerp(lerp(SliceHash(i + float3(0, 0, 1)), SliceHash(i + float3(1, 0, 1)), f.x),
             lerp(SliceHash(i + float3(0, 1, 1)), SliceHash(i + float3(1, 1, 1)), f.x), f.y),
        f.z);
}

// 切断面からの符号付きの距離 [m]（法線の向きが +）
float SliceSignedDistance(SliceConstants s, float3 worldPosition)
{
    return dot(s.plane.xyz, worldPosition) - s.plane.w;
}

// 溶接線の光（フォグより前に色へ足す）。切断なしなら 0
float3 SliceWeldGlow(SliceConstants s, float3 worldPosition)
{
    if (s.mode == kSliceModeOff)
    {
        return float3(0.0f, 0.0f, 0.0f);
    }
    // 帯の縁をノイズでゆらし、溶けた跡のように波打たせる
    float3 p = worldPosition * s.noiseScale;
    float noise = SliceValueNoise(p) * kSliceNoiseOctave1Weight
                + SliceValueNoise(p * kSliceNoiseOctave2Scale + kSliceNoiseOctave2Offset) * kSliceNoiseOctave2Weight;
    float dist = SliceSignedDistance(s, worldPosition) + (noise * 2.0f - 1.0f) * s.noiseAmplitude;

    float band = 1.0f - saturate(abs(dist) / max(s.width, kSliceMinWidth));
    band *= band;  // 縁をやわらかく
    float core = pow(band, kSliceCoreSharpness);

    // 熱が下がると、まず白熱の芯が消え（熱の 2 乗）、赤い帯が遅れて冷める
    float heat = saturate(s.color.w);
    return s.color.rgb * band * heat + kSliceCoreColor * core * heat * heat;
}

// ===== 割る（半分ずつ描く） =====
// 描き方（26_ShatterlineSlice.md §3.1）：半分ごとに ①本体 → ②印付け → ③切り口 の順に描く。
//   ① 本体（Object3d 系の PS）：捨てる側と、カメラから見て裏を向いた面を捨てる
//   ② 印付け（SliceMark の PS）：残す側の面を表も裏も、深度を見ずに・色なしで描き、ステンシルを 1 枚ごとに反転する。
//      カメラ（捨てる側）から切断面を越えた先で、残った面を奇数枚くぐる所は物体の中＝切り口が見える所
//   ③ 切り口（SliceCap の PS）：印のある所だけ、視線と切断面の交点の深度（SV_Depth）で描き、描いたら印を 0 に戻す
// 交点の色・深度は画素の視線だけで決まるので、同じ画素に何枚面があっても結果は同じ。
// カメラ位置と VP は SliceConstants::eye / viewProjection（実体の Update が毎フレーム書く）から読むので、
// カメラの CB を持たない発光パスでも同じ関数が使える

static const float kSliceCapMinDenominator = 1e-5f;  // 視線と切断面がほぼ平行なときの割り算の下限
static const float kSliceCapNoiseScaleRatio = 0.5f;  // 切り口のムラの細かさ（溶接線のゆらぎに対する倍率）
static const float kSliceCapGlowMin = 0.35f;         // 切り口の赤熱のいちばん暗い所（ムラの谷）の明るさ
static const float3 kSliceCapSlagColor = float3(0.06f, 0.03f, 0.025f);  // 冷めた切り口（ノロ）の色

// 割るときに残す側の符号（+1 = 法線の向きの側、-1 = 反対の側）。割らないときは 0
float SliceKeepSign(SliceConstants s)
{
    if (s.mode == kSliceModeKeepFront)
    {
        return 1.0f;
    }
    if (s.mode == kSliceModeKeepBack)
    {
        return -1.0f;
    }
    return 0.0f;
}

// ① 本体の PS の先頭で呼ぶ。割るときは、捨てる側と、カメラから見て裏を向いた面を捨てる
void SliceClipBody(SliceConstants s, float3 worldPosition, float3 normal, float3 cameraPosition)
{
    float keep = SliceKeepSign(s);
    if (keep == 0.0f)
    {
        return;
    }
    if (keep * SliceSignedDistance(s, worldPosition) < 0.0f)
    {
        discard;
    }
    if (dot(normal, cameraPosition - worldPosition) < 0.0f)
    {
        discard;
    }
}

// ②③ 共通：印付けと切り口で同じ画素の集まりを描くための捨て方（どちらもこれ以外では捨てない）
void SliceClipCapPass(SliceConstants s, float3 worldPosition)
{
    float keep = SliceKeepSign(s);
    if (keep == 0.0f)
    {
        discard;
    }
    // 捨てる側の面は数えない
    if (keep * SliceSignedDistance(s, worldPosition) < 0.0f)
    {
        discard;
    }
    // カメラが残す側にいると切り口は向こうを向いていて見えない
    if (keep * SliceSignedDistance(s, s.eye.xyz) >= 0.0f)
    {
        discard;
    }
}

// ③ 視線（カメラ → この点）と切断面の交点
float3 SliceCapPoint(SliceConstants s, float3 worldPosition)
{
    float3 cameraPosition = s.eye.xyz;
    float3 ray = worldPosition - cameraPosition;
    float denominator = dot(s.plane.xyz, ray);
    if (abs(denominator) < kSliceCapMinDenominator)
    {
        return worldPosition;
    }
    float t = (s.plane.w - dot(s.plane.xyz, cameraPosition)) / denominator;
    return cameraPosition + ray * saturate(t);
}

// ③ 交点の深度（SV_Depth に書く値）
float SliceCapDepth(SliceConstants s, float3 capPoint)
{
    float4 clip = mul(float4(capPoint, 1.0f), s.viewProjection);
    return saturate(clip.z / clip.w);
}

// ③ 切り口の色：ノイズでムラを付け、熱が下がるとノロの色へ寄る
float3 SliceCapShade(SliceConstants s, float3 capPoint)
{
    float3 p = capPoint * (s.noiseScale * kSliceCapNoiseScaleRatio);
    float noise = SliceValueNoise(p) * kSliceNoiseOctave1Weight
                + SliceValueNoise(p * kSliceNoiseOctave2Scale + kSliceNoiseOctave2Offset) * kSliceNoiseOctave2Weight;
    float heat = saturate(s.color.w);
    float3 glow = s.color.rgb * lerp(kSliceCapGlowMin, 1.0f, noise);
    return lerp(kSliceCapSlagColor, glow, heat);
}

// ===== 発光パス（ブルーム） =====
// 通常描画と同じ 3 段（本体の溶接線 → 印付け → 切り口）で、赤熱の所だけを発光 RT に加算する。体の色は足さない。
// 発光の倍率は SliceConstants::eye.w

// 本体（SliceBloom.PS / PrimitiveSliceBloom.PS）：表を向いた残す側の面の溶接線の光
float3 SliceBloomWeld(SliceConstants s, float3 worldPosition, float3 normal)
{
    if (dot(normal, s.eye.xyz - worldPosition) < 0.0f)
    {
        discard;
    }
    // 割るときは捨てる側を捨てる（溶接線のときは残す側の符号が 0 なので何も捨てない）
    if (SliceKeepSign(s) * SliceSignedDistance(s, worldPosition) < 0.0f)
    {
        discard;
    }
    return SliceWeldGlow(s, worldPosition) * s.eye.w;
}

#endif
