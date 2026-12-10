// 墨のトランジション（InkTransition）。取り込んだシーンを上から見下ろした水面に見立て、
//   着水前：上から落ちてくる墨の雫（近い＝大きくぼけた所から小さく締まる）と水面に落ちる影
//   着水後：波紋の傾きで画面をずらし（屈折）、雫の点から墨が広がる（形と濃淡は InkShape.hlsli）
// 長さは「画面の幅 = 1」で測る。

#include "../PostEffect/Common/PostProcess.hlsli"
#include "ScreenWater.hlsli"
#include "InkShape.hlsli"

// 時間で暗くしきる覆い具合
static const float kToneDarkEnd = 0.9f;
// 最後に全面を黒へ寄せ始める覆い具合
static const float kFullCoverStart = 0.85f;
// 墨の濃さから黒への寄り方・画面を覆う強さ
static const float kInkDarkScale = 1.5f;
static const float kInkCoverScale = 1.4f;
// 雫の影：光と逆へずれる量・大きさ（最後の半径の倍率と、高い所で足す分）・ぼかし（最小と、高い所で足す分）・出きるまで
static const float kShadowOffset = 0.06f;
static const float kShadowRadiusScale = 1.5f;
static const float kShadowRadiusGrow = 0.04f;
static const float kShadowSoftMin = 0.01f;
static const float kShadowSoftGrow = 0.05f;
static const float kShadowFadeIn = 0.4f;
// 雫のぼかし：落ち始め（最初の半径の倍率）と最後
static const float kDropStartBlurScale = 0.6f;
static const float kDropEndBlur = 0.002f;
// 雫が出きるまで
static const float kDropFadeIn = 0.25f;
// 雫の照り：光の側へずれる量・大きさ（半径に対する割合）・明るさ
static const float kGlintOffset = 0.45f;
static const float kGlintRadius = 0.3f;
static const float kGlintStrength = 0.8f;

cbuffer InkParams : register(b0)
{
    ScreenWaterParams gWater; // ScreenWaterSurface::ConstantsForGPU（32 バイト）
    float2 gDropCenter;       // 雫が落ちる点（画面 UV）
    float gInkRadius;         // 墨の半径（画面の幅に対する割合）。負なら着水前
    float gEdgeSoftness;      // 縁のぼかし幅
    float gCoverage;          // 覆う進み 0→1。1 なら全面黒
    float gFade;              // 黒の濃さ（開く側で 1→0）
    float gTime;              // 遷移の経過秒
    float gDropPhase;         // 着水前の雫 0→1（着水後は負）
    float gDropStartRadius;
    float gDropEndRadius;
    float gWarpAmount;
    float gWarpScale;
    float gTendrilAmount;
    float gTendrilFreq;
    float gDetailScale;
    float gWispAmount;
    float gEdgeWidth;
    float gFlowSpeed;
    float gShadowStrength;
    float gPadding0;
    float3 gThinColor;        // 薄い所の色
    float gPadding1;
    float gToneScale;
    float gToneMin;
    float gToneDepth;
    float gToneDarkStart;     // 覆う進みがここを過ぎたら全体が黒に寄り始める（0.9 で真っ黒）
};

float4 main(VertexShaderOutput input) : SV_TARGET
{
    if (gCoverage >= 1.0f)
    {
        return float4(0.0f, 0.0f, 0.0f, 1.0f);
    }

    const float2 uv = input.texcoord;

    // 屈折：墨も水の中にあるので、画面と同じだけずらす
    const float2 slope = RippleSlope(gWater, uv);
    const float2 refractedUV = RefractUV(gWater, uv, slope);
    const float4 scene = gScene.SampleLevel(gLinearClampSampler, refractedUV, 0);

    const float2 world = ToWidthSpace(gWater, refractedUV);
    const float2 fromDrop = world - ToWidthSpace(gWater, gDropCenter);
    const float flow = gTime * gFlowSpeed;

    InkShapeParams shapeParams;
    shapeParams.radius = gInkRadius;
    shapeParams.edgeSoftness = gEdgeSoftness;
    shapeParams.warpAmount = gWarpAmount;
    shapeParams.warpScale = gWarpScale;
    shapeParams.tendrilAmount = gTendrilAmount;
    shapeParams.tendrilFreq = gTendrilFreq;
    shapeParams.detailScale = gDetailScale;
    shapeParams.wispAmount = gWispAmount;
    shapeParams.edgeWidth = gEdgeWidth;
    shapeParams.flow = flow;

    InkToneParams toneParams;
    toneParams.scale = gToneScale;
    toneParams.minTone = gToneMin;
    toneParams.depthDarken = gToneDepth;
    toneParams.timeDarken = smoothstep(gToneDarkStart, kToneDarkEnd, gCoverage);

    const float2 shape = InkShape(shapeParams, fromDrop, world);
    float ink = shape.x * InkTone(toneParams, world, shape.y, flow);
    // 最後は必ず全面黒へ（筋の隙間や角が残らないように）
    ink = lerp(ink, 1.0f, smoothstep(kFullCoverStart, 1.0f, gCoverage));
    ink *= gFade;

    // 薄い所は青みのある墨色、濃い所は黒
    const float3 inkColor = lerp(gThinColor, 0.0f.xxx, saturate(ink * kInkDarkScale - 0.5f));
    float3 color = lerp(scene.rgb, inkColor, saturate(ink * kInkCoverScale));

    // 着水前：水面に落ちる雫の影（光と反対側から、着水点へ寄りながら締まる）
    const float2 toDrop = ToWidthSpace(gWater, uv) - ToWidthSpace(gWater, gDropCenter);
    float dropAlpha = 0.0f;
    float dropRadius = 0.0f;
    float dropBlur = 0.0f;
    if (gDropPhase >= 0.0f)
    {
        const float fall = gDropPhase * gDropPhase; // 落ちるほど速く近づく
        const float2 shadowCenter = -gWater.lightDirection * (1.0f - fall) * kShadowOffset;
        const float shadowRadius = gDropEndRadius * kShadowRadiusScale + (1.0f - fall) * kShadowRadiusGrow;
        const float shadowSoft = kShadowSoftMin + (1.0f - fall) * kShadowSoftGrow;
        const float shadow = (1.0f - smoothstep(shadowRadius - shadowSoft, shadowRadius + shadowSoft, length(toDrop - shadowCenter)))
                           * gShadowStrength * smoothstep(0.0f, kShadowFadeIn, gDropPhase);
        color *= 1.0f - shadow;

        dropRadius = lerp(gDropStartRadius, gDropEndRadius, fall);
        dropBlur = lerp(gDropStartRadius * kDropStartBlurScale, kDropEndBlur, fall);
        dropAlpha = (1.0f - smoothstep(dropRadius - dropBlur, dropRadius + dropBlur, length(toDrop)))
                  * smoothstep(0.0f, kDropFadeIn, gDropPhase);
    }

    color = ApplyRippleHighlight(gWater, color, slope);

    // 雫は水面より上（空中）にあるので屈折も明暗も受けない。光の来る側に小さな照り
    if (dropAlpha > 0.0f)
    {
        const float2 glintCenter = gWater.lightDirection * dropRadius * kGlintOffset;
        const float glint = (1.0f - smoothstep(0.0f, dropRadius * kGlintRadius + dropBlur, length(toDrop - glintCenter))) * kGlintStrength;
        color = lerp(color, glint.xxx, dropAlpha);
    }

    return float4(color, scene.a);
}
