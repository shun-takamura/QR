#include "EffectDef.h"
#include "Json/JsonParser.h"
#include "Json/JsonValue.h"
#include "Json/JsonVector.h"
#include "Json/JsonWriter.h"

namespace {
    // カーブの隣り合う点の x の差がこれ以下なら補間せず左の点の値を使う
    constexpr float kMinCurveSpan = 1e-6f;
    // カーブとして補間するのに要る点の数の下限
    constexpr size_t kMinCurvePoints = 2;
    // JSON を書き出す時の字下げの幅 [文字]
    constexpr int kJsonIndentWidth = 2;
}

// アニメーションカーブの評価（区分線形）。enabled=false や点が2個未満なら t をそのまま返す＝恒等。
float EffectCurve::Evaluate(float t) const {
    if (!enabled || points.size() < kMinCurvePoints) {
        return t;
    }
    if (t <= points.front().x) {
        return points.front().y;
    }
    if (t >= points.back().x) {
        return points.back().y;
    }
    for (size_t i = 1; i < points.size(); ++i) {
        if (t <= points[i].x) {
            const Vector2& a = points[i - 1];
            const Vector2& b = points[i];
            float span = b.x - a.x;
            float u = (span > kMinCurveSpan) ? (t - a.x) / span : 0.0f;
            return a.y + (b.y - a.y) * u;
        }
    }
    return points.back().y;
}

namespace {
    // ===== 小さなパースヘルパ =====

    /// <summary>数値を float として読む</summary>
    /// <param name="v">読む JSON 値</param>
    /// <param name="fallback">数値でない時の値</param>
    /// <returns>読んだ値。数値でなければ fallback</returns>
    float AsFloat(const JsonValue& v, float fallback) {
        if (!v.IsNumber()) {
            return fallback;
        }
        return static_cast<float>(v.AsDouble(fallback));
    }

    /// <summary>EffectCurve を読む（{ "enabled": bool, "points": [[x,y], ...] }。points は 2 点以上の時だけ置き換える）</summary>
    /// <param name="v">読む JSON 値</param>
    /// <param name="fallback">オブジェクトでない時の値</param>
    /// <returns>読んだカーブ。オブジェクトでなければ fallback</returns>
    EffectCurve AsCurve(const JsonValue& v, const EffectCurve& fallback) {
        if (!v.IsObject()) {
            return fallback;
        }
        EffectCurve c;
        if (v["enabled"].IsBool()) {
            c.enabled = v["enabled"].AsBool(c.enabled);
        }
        const JsonValue& pts = v["points"];
        if (pts.IsArray() && pts.Size() >= kMinCurvePoints) {
            c.points.clear();
            for (size_t i = 0; i < pts.Size(); ++i) {
                c.points.push_back(ReadVector2(pts[i], { 0.0f, 0.0f }));
            }
        }
        return c;
    }

    /// <summary>数値を int として読む</summary>
    /// <param name="v">読む JSON 値</param>
    /// <param name="fallback">数値でない時の値</param>
    /// <returns>読んだ値。数値でなければ fallback</returns>
    int AsInt(const JsonValue& v, int fallback) {
        if (!v.IsNumber()) {
            return fallback;
        }
        return static_cast<int>(v.AsInt(fallback));
    }

    /// <summary>数値を uint32_t として読む（負の値は 0）</summary>
    /// <param name="v">読む JSON 値</param>
    /// <param name="fallback">数値でない時の値</param>
    /// <returns>読んだ値。数値でなければ fallback</returns>
    uint32_t AsUInt(const JsonValue& v, uint32_t fallback) {
        if (!v.IsNumber()) {
            return fallback;
        }
        int64_t i = v.AsInt(static_cast<int64_t>(fallback));
        if (i < 0) {
            return 0;
        }
        return static_cast<uint32_t>(i);
    }

    /// <summary>ビルボードの種類を読む（"None"/"Full"/"YAxis" の文字列か 0〜2 の数値）</summary>
    /// <param name="v">読む JSON 値</param>
    /// <param name="fallback">どれにも当たらない時の値</param>
    /// <returns>読んだ種類。読めなければ fallback</returns>
    BillboardMode AsBillboardMode(const JsonValue& v, BillboardMode fallback) {
        if (v.IsString()) {
            return BillboardModeFromName(v.AsString(), fallback);
        }
        if (v.IsNumber()) {
            const int i = static_cast<int>(v.AsInt(static_cast<int64_t>(fallback)));
            if (i >= 0 && i < static_cast<int>(std::size(kBillboardModeNames))) {
                return static_cast<BillboardMode>(i);
            }
        }
        return fallback;
    }

    /// <summary>ライトの種類を読む（"Point"/"Spot"）</summary>
    /// <param name="v">読む JSON 値</param>
    /// <param name="fallback">どれにも当たらない時の値</param>
    /// <returns>読んだ種類。読めなければ fallback</returns>
    EffectLightKind AsLightKind(const JsonValue& v, EffectLightKind fallback) {
        if (v.IsString()) {
            return EnumNameTable::FromName(kEffectLightKindNames, v.AsString(), fallback);
        }
        return fallback;
    }

    // ===== 形状パラメータのパース =====

    /// <summary>枠の形状パラメータを読む。オブジェクトでなければ何もしない</summary>
    /// <param name="o">読む JSON オブジェクト</param>
    /// <param name="p">書き込み先（無いキーは元の値のまま）</param>
    void ParseFrameParams(const JsonValue& o, PrimitiveGenerator::FrameParams& p) {
        if (!o.IsObject()) {
            return;
        }
        p.outerWidth  = AsFloat(o["outerWidth"],  p.outerWidth);
        p.outerHeight = AsFloat(o["outerHeight"], p.outerHeight);
        p.innerWidth  = AsFloat(o["innerWidth"],  p.innerWidth);
        p.innerHeight = AsFloat(o["innerHeight"], p.innerHeight);
        p.color       = ReadVector4(o["color"], p.color);
    }

    /// <summary>リングの形状パラメータを読む。オブジェクトでなければ何もしない</summary>
    /// <param name="o">読む JSON オブジェクト</param>
    /// <param name="p">書き込み先（無いキーは元の値のまま）</param>
    void ParseRingParams(const JsonValue& o, PrimitiveGenerator::RingParams& p) {
        if (!o.IsObject()) {
            return;
        }
        p.outerRadius = AsFloat(o["outerRadius"], p.outerRadius);
        p.innerRadius = AsFloat(o["innerRadius"], p.innerRadius);
        p.divisions   = AsUInt(o["divisions"], p.divisions);
        p.innerColor  = ReadVector4(o["innerColor"], p.innerColor);
        p.outerColor  = ReadVector4(o["outerColor"], p.outerColor);
        p.startAngle  = AsFloat(o["startAngle"], p.startAngle);
        p.endAngle    = AsFloat(o["endAngle"], p.endAngle);
    }

    /// <summary>円柱の形状パラメータを読む。オブジェクトでなければ何もしない</summary>
    /// <param name="o">読む JSON オブジェクト</param>
    /// <param name="p">書き込み先（無いキーは元の値のまま）</param>
    void ParseCylinderParams(const JsonValue& o, PrimitiveGenerator::CylinderParams& p) {
        if (!o.IsObject()) {
            return;
        }
        p.topRadius    = AsFloat(o["topRadius"], p.topRadius);
        p.bottomRadius = AsFloat(o["bottomRadius"], p.bottomRadius);
        p.height       = AsFloat(o["height"], p.height);
        p.divisions    = AsUInt(o["divisions"], p.divisions);
        p.topColor     = ReadVector4(o["topColor"], p.topColor);
        p.bottomColor  = ReadVector4(o["bottomColor"], p.bottomColor);
        p.startAngle   = AsFloat(o["startAngle"], p.startAngle);
        p.endAngle     = AsFloat(o["endAngle"], p.endAngle);
    }

    /// <summary>ビーム／雷で共通の見た目（幅・板の枚数・フェード・色・UV）を読む。オブジェクトでなければ何もしない</summary>
    /// <param name="o">読む JSON オブジェクト</param>
    /// <param name="a">書き込み先（無いキーは元の値のまま）</param>
    void ParseBeamAppearance(const JsonValue& o, PrimitiveGenerator::BeamAppearance& a) {
        if (!o.IsObject()) {
            return;
        }
        a.startWidth      = AsFloat(o["startWidth"], a.startWidth);
        a.endWidth        = AsFloat(o["endWidth"], a.endWidth);
        a.planeCount      = AsUInt(o["planeCount"], a.planeCount);
        a.fadeStartLength = AsFloat(o["fadeStartLength"], a.fadeStartLength);
        a.fadeEndLength   = AsFloat(o["fadeEndLength"], a.fadeEndLength);
        a.startColor      = ReadVector4(o["startColor"], a.startColor);
        a.endColor        = ReadVector4(o["endColor"], a.endColor);
        if (o["uvWrapByLength"].IsBool()) {
            a.uvWrapByLength = o["uvWrapByLength"].AsBool(a.uvWrapByLength);
        }
        a.uvTilesPerUnit  = AsFloat(o["uvTilesPerUnit"], a.uvTilesPerUnit);
    }

    /// <summary>ビームの形状パラメータ（端点・分割数・見た目）を読む。オブジェクトでなければ何もしない</summary>
    /// <param name="o">読む JSON オブジェクト</param>
    /// <param name="p">書き込み先（無いキーは元の値のまま）</param>
    void ParseBeamParams(const JsonValue& o, PrimitiveGenerator::BeamParams& p) {
        if (!o.IsObject()) {
            return;
        }
        p.startPos       = ReadVector3(o["startPos"], p.startPos);
        p.endPos         = ReadVector3(o["endPos"], p.endPos);
        p.lengthSegments = AsUInt(o["lengthSegments"], p.lengthSegments);
        ParseBeamAppearance(o["appearance"], p.appearance);
    }

    /// <summary>雷の形状パラメータ（端点・世代数・ずれ・枝分かれ・見た目）を読む。オブジェクトでなければ何もしない</summary>
    /// <param name="o">読む JSON オブジェクト</param>
    /// <param name="p">書き込み先（無いキーは元の値のまま）</param>
    void ParseLightningParams(const JsonValue& o, PrimitiveGenerator::LightningBoltParams& p) {
        if (!o.IsObject()) {
            return;
        }
        p.startPos          = ReadVector3(o["startPos"], p.startPos);
        p.endPos            = ReadVector3(o["endPos"], p.endPos);
        p.generations       = AsUInt(o["generations"], p.generations);
        p.maxOffsetRatio    = AsFloat(o["maxOffsetRatio"], p.maxOffsetRatio);
        p.randomSeed        = AsUInt(o["randomSeed"], p.randomSeed);
        p.branchProbability = AsFloat(o["branchProbability"], p.branchProbability);
        p.branchLengthScale = AsFloat(o["branchLengthScale"], p.branchLengthScale);
        p.branchMaxAngle    = AsFloat(o["branchMaxAngle"], p.branchMaxAngle);
        p.branchWidthScale  = AsFloat(o["branchWidthScale"], p.branchWidthScale);
        p.branchColorScale  = AsFloat(o["branchColorScale"], p.branchColorScale);
        ParseBeamAppearance(o["appearance"], p.appearance);
    }

    /// <summary>らせんの形状パラメータを読む。オブジェクトでなければ何もしない</summary>
    /// <param name="o">読む JSON オブジェクト</param>
    /// <param name="p">書き込み先（無いキーは元の値のまま）</param>
    void ParseHelixParams(const JsonValue& o, PrimitiveGenerator::HelixParams& p) {
        if (!o.IsObject()) {
            return;
        }
        p.startHelixRadius = AsFloat(o["startHelixRadius"], p.startHelixRadius);
        p.endHelixRadius   = AsFloat(o["endHelixRadius"], p.endHelixRadius);
        p.startTubeRadius  = AsFloat(o["startTubeRadius"], p.startTubeRadius);
        p.endTubeRadius    = AsFloat(o["endTubeRadius"], p.endTubeRadius);
        p.pitch            = AsFloat(o["pitch"], p.pitch);
        p.turns            = AsFloat(o["turns"], p.turns);
        p.circleSegments   = AsUInt(o["circleSegments"], p.circleSegments);
        p.lengthSegments   = AsUInt(o["lengthSegments"], p.lengthSegments);
        p.startColor       = ReadVector4(o["startColor"], p.startColor);
        p.endColor         = ReadVector4(o["endColor"], p.endColor);
    }

    // ===== コンポーネント別パース =====

    /// <summary>Primitive コンポーネント 1 個を読む</summary>
    /// <param name="o">読む JSON オブジェクト</param>
    /// <param name="c">書き込み先（無いキーは既定値のまま）</param>
    void ParsePrimitive(const JsonValue& o, EffectPrimitiveComponent& c) {
        if (o["displayName"].IsString()) {
            c.displayName = o["displayName"].AsString();
        }
        c.meshType   = AsInt(o["meshType"], c.meshType);
        // 形状ごとのジオメトリパラメータ
        ParseRingParams(o["ringParams"], c.ringParams);
        ParseCylinderParams(o["cylinderParams"], c.cylinderParams);
        ParseHelixParams(o["helixParams"], c.helixParams);
        ParseBeamParams(o["beamParams"], c.beamParams);
        ParseLightningParams(o["lightningParams"], c.lightningParams);
        ParseFrameParams(o["frameParams"], c.frameParams);
        c.offset     = ReadVector3(o["offset"], c.offset);
        c.beamAnchor = AsInt(o["beamAnchor"], c.beamAnchor);
        c.rotate     = ReadVector3(o["rotate"], c.rotate);
        // 回転アニメーション
        if (o["randomRotateOnSpawn"].IsBool()) {
            c.randomRotateOnSpawn = o["randomRotateOnSpawn"].AsBool(c.randomRotateOnSpawn);
        }
        c.randomRotateRange = ReadVector3(o["randomRotateRange"], c.randomRotateRange);
        c.rotateSpeed       = ReadVector3(o["rotateSpeed"], c.rotateSpeed);
        c.startTime  = AsFloat(o["startTime"], c.startTime);
        c.lifetime   = AsFloat(o["lifetime"], c.lifetime);
        c.startScale = ReadVector3(o["startScale"], c.startScale);
        c.endScale   = ReadVector3(o["endScale"], c.endScale);
        c.startColor = ReadVector4(o["startColor"], c.startColor);
        c.endColor   = ReadVector4(o["endColor"], c.endColor);
        c.scaleCurve = AsCurve(o["scaleCurve"], c.scaleCurve);
        // Hue 回転
        if (o["hueShiftEnable"].IsBool()) {
            c.hueShiftEnable = o["hueShiftEnable"].AsBool(c.hueShiftEnable);
        }
        c.hueShiftSpeed = AsFloat(o["hueShiftSpeed"], c.hueShiftSpeed);
        // 位置アニメ
        if (o["usePositionAnim"].IsBool()) {
            c.usePositionAnim = o["usePositionAnim"].AsBool(c.usePositionAnim);
        }
        c.startPos = ReadVector3(o["startPos"], c.startPos);
        c.endPos   = ReadVector3(o["endPos"],   c.endPos);
        c.posCurve = AsCurve(o["posCurve"], c.posCurve);
        if (o["texturePath"].IsString()) {
            c.texturePath = o["texturePath"].AsString();
        }
        c.blendMode     = AsInt(o["blendMode"], c.blendMode);
        c.timeGroup     = AsInt(o["timeGroup"], c.timeGroup);
        c.billboardMode = AsBillboardMode(o["billboardMode"], c.billboardMode);

        // 静的マテリアル
        if (o["depthWrite"].IsBool()) {
            c.depthWrite = o["depthWrite"].AsBool(c.depthWrite);
        }
        c.alphaReference = AsFloat(o["alphaReference"], c.alphaReference);
        if (o["cullBackface"].IsBool()) {
            c.cullBackface = o["cullBackface"].AsBool(c.cullBackface);
        }
        c.samplerMode = AsInt(o["samplerMode"], c.samplerMode);
        c.viewAngleFadePower = AsFloat(o["viewAngleFadePower"], c.viewAngleFadePower);

        // UV
        if (o["uvAutoScroll"].IsBool()) {
            c.uvAutoScroll = o["uvAutoScroll"].AsBool(c.uvAutoScroll);
        }
        c.uvScrollSpeed = ReadVector2(o["uvScrollSpeed"], c.uvScrollSpeed);
        c.uvOffset      = ReadVector2(o["uvOffset"],      c.uvOffset);
        c.uvScale       = ReadVector2(o["uvScale"],       c.uvScale);
        if (o["uvFlipU"].IsBool()) {
            c.uvFlipU = o["uvFlipU"].AsBool(c.uvFlipU);
        }
        if (o["uvFlipV"].IsBool()) {
            c.uvFlipV = o["uvFlipV"].AsBool(c.uvFlipV);
        }

        // Bloom
        if (o["useBloom"].IsBool()) {
            c.useBloom = o["useBloom"].AsBool(c.useBloom);
        }
        c.bloomIntensity = AsFloat(o["bloomIntensity"], c.bloomIntensity);
        // Distortion
        if (o["useDistortion"].IsBool()) {
            c.useDistortion = o["useDistortion"].AsBool(c.useDistortion);
        }
        if (o["distortionTexturePath"].IsString()) {
            c.distortionTexturePath = o["distortionTexturePath"].AsString();
        }
        c.distortionStrength = AsFloat(o["distortionStrength"], c.distortionStrength);
        if (o["distortionStrengthAnim"].IsBool()) {
            c.distortionStrengthAnim = o["distortionStrengthAnim"].AsBool(c.distortionStrengthAnim);
        }
        c.distortionEndStrength = AsFloat(o["distortionEndStrength"], c.distortionEndStrength);
        if (o["distortionUvAutoScroll"].IsBool()) {
            c.distortionUvAutoScroll = o["distortionUvAutoScroll"].AsBool(c.distortionUvAutoScroll);
        }
        c.distortionUvScrollSpeed = ReadVector2(o["distortionUvScrollSpeed"], c.distortionUvScrollSpeed);
        c.distortionUvOffset      = ReadVector2(o["distortionUvOffset"],      c.distortionUvOffset);
        c.distortionUvScale       = ReadVector2(o["distortionUvScale"],       c.distortionUvScale);
        if (o["distortionUvFlipU"].IsBool()) {
            c.distortionUvFlipU = o["distortionUvFlipU"].AsBool(c.distortionUvFlipU);
        }
        if (o["distortionUvFlipV"].IsBool()) {
            c.distortionUvFlipV = o["distortionUvFlipV"].AsBool(c.distortionUvFlipV);
        }

        // Dissolve
        if (o["useDissolve"].IsBool()) {
            c.useDissolve = o["useDissolve"].AsBool(c.useDissolve);
        }
        if (o["dissolveMaskPath"].IsString()) {
            c.dissolveMaskPath = o["dissolveMaskPath"].AsString();
        }
        // 出現（In）
        if (o["dissolveInEnable"].IsBool()) {
            c.dissolveInEnable = o["dissolveInEnable"].AsBool(c.dissolveInEnable);
        }
        c.dissolveInStartTime = AsFloat(o["dissolveInStartTime"], c.dissolveInStartTime);
        c.dissolveInDuration  = AsFloat(o["dissolveInDuration"],  c.dissolveInDuration);
        // 消滅（Out）。旧キー dissolveStartTime/dissolveDuration を後方互換でフォールバック。
        if (o["dissolveOutEnable"].IsBool()) {
            c.dissolveOutEnable = o["dissolveOutEnable"].AsBool(c.dissolveOutEnable);
        }
        c.dissolveOutStartTime = AsFloat(o["dissolveOutStartTime"], AsFloat(o["dissolveStartTime"], c.dissolveOutStartTime));
        c.dissolveOutDuration  = AsFloat(o["dissolveOutDuration"],  AsFloat(o["dissolveDuration"],  c.dissolveOutDuration));
        // 旧形式（In/Out フラグが無く useDissolve のみ）の互換：Out を有効化。
        if (o["useDissolve"].IsBool() && !o["dissolveInEnable"].IsBool() && !o["dissolveOutEnable"].IsBool()) {
            c.dissolveOutEnable = c.useDissolve;
        }
        c.dissolveCurve = AsCurve(o["dissolveCurve"], c.dissolveCurve);
        // アウトライン
        if (o["dissolveEdgeEnable"].IsBool()) {
            c.dissolveEdgeEnable = o["dissolveEdgeEnable"].AsBool(c.dissolveEdgeEnable);
        }
        c.dissolveEdgeColor = ReadVector4(o["dissolveEdgeColor"], c.dissolveEdgeColor);
        c.dissolveEdgeWidth = AsFloat(o["dissolveEdgeWidth"], c.dissolveEdgeWidth);
    }

    /// <summary>Particle コンポーネント 1 個を読む</summary>
    /// <param name="o">読む JSON オブジェクト</param>
    /// <param name="c">書き込み先（無いキーは既定値のまま）</param>
    void ParseParticle(const JsonValue& o, EffectParticleComponent& c) {
        if (o["displayName"].IsString()) {
            c.displayName = o["displayName"].AsString();
        }
        if (o["gpuParticleGroupName"].IsString()) {
            c.gpuParticleGroupName = o["gpuParticleGroupName"].AsString();
        }
        if (o["texturePath"].IsString()) {
            c.texturePath = o["texturePath"].AsString();
        }
        c.offset     = ReadVector3(o["offset"], c.offset);
        c.beamAnchor = AsInt(o["beamAnchor"], c.beamAnchor);
        c.startTime  = AsFloat(o["startTime"], c.startTime);
        c.duration   = AsFloat(o["duration"], c.duration);
        c.burstCount = AsUInt(o["burstCount"], c.burstCount);
        c.billboardMode = AsBillboardMode(o["billboardMode"], c.billboardMode);
        c.blendMode  = AsInt(o["blendMode"], c.blendMode);
        c.timeGroup  = AsInt(o["timeGroup"], c.timeGroup);
        c.colorMode  = AsInt(o["colorMode"], c.colorMode);
        c.startColor = ReadVector4(o["startColor"], c.startColor);
        c.endColor   = ReadVector4(o["endColor"], c.endColor);
        c.scaleMin   = ReadVector2(o["scaleMin"], c.scaleMin);
        c.scaleMax   = ReadVector2(o["scaleMax"], c.scaleMax);
        if (o["uniformScale"].IsBool()) {
            c.uniformScale = o["uniformScale"].AsBool(c.uniformScale);
        }
        c.startScale = AsFloat(o["startScale"], c.startScale);
        c.endScale   = AsFloat(o["endScale"], c.endScale);
        // 発生
        c.emitRadius       = AsFloat(o["emitRadius"], c.emitRadius);
        c.particleLifeTime = AsFloat(o["particleLifeTime"], c.particleLifeTime);
        c.emitShape        = AsInt(o["emitShape"], c.emitShape);
        c.ringNormal       = ReadVector3(o["ringNormal"], c.ringNormal);
        c.ringThickness    = AsFloat(o["ringThickness"], c.ringThickness);
        // 初速制御
        c.velocityMode   = AsInt(o["velocityMode"], c.velocityMode);
        c.velocityDir    = ReadVector3(o["velocityDir"], c.velocityDir);
        c.velocitySpeed  = AsFloat(o["velocitySpeed"], c.velocitySpeed);
        c.velocityJitter = AsFloat(o["velocityJitter"], c.velocityJitter);
        // 回転（3D姿勢）
        if (o["randomRotateOnSpawn"].IsBool()) {
            c.randomRotateOnSpawn = o["randomRotateOnSpawn"].AsBool(c.randomRotateOnSpawn);
        }
        c.randomRotateRange = ReadVector3(o["randomRotateRange"], c.randomRotateRange);
        c.rotateSpeed       = ReadVector3(o["rotateSpeed"], c.rotateSpeed);
        // 周回（orbit）
        if (o["orbitEnabled"].IsBool()) {
            c.orbitEnabled = o["orbitEnabled"].AsBool(c.orbitEnabled);
        }
        c.orbitSpinSpeed   = AsFloat(o["orbitSpinSpeed"], c.orbitSpinSpeed);
        c.orbitTumbleSpeed = AsFloat(o["orbitTumbleSpeed"], c.orbitTumbleSpeed);
        c.orbitTumbleAxis  = ReadVector3(o["orbitTumbleAxis"], c.orbitTumbleAxis);
        if (o["orbitRadiusEnable"].IsBool()) {
            c.orbitRadiusEnable = o["orbitRadiusEnable"].AsBool(c.orbitRadiusEnable);
        }
        c.orbitRadiusEnd   = AsFloat(o["orbitRadiusEnd"], c.orbitRadiusEnd);
        c.orbitRadiusCurve = AsCurve(o["orbitRadiusCurve"], c.orbitRadiusCurve);
        // 収束（spawn→中心）
        if (o["convergeEnable"].IsBool()) {
            c.convergeEnable = o["convergeEnable"].AsBool(c.convergeEnable);
        }
        c.convergeCurve = AsCurve(o["convergeCurve"], c.convergeCurve);
        // Bloom
        if (o["useBloom"].IsBool()) {
            c.useBloom = o["useBloom"].AsBool(c.useBloom);
        }
        c.bloomIntensity = AsFloat(o["bloomIntensity"], c.bloomIntensity);
        // Dissolve（粒子ごとの寿命）
        if (o["useDissolve"].IsBool()) {
            c.useDissolve = o["useDissolve"].AsBool(c.useDissolve);
        }
        if (o["dissolveMaskPath"].IsString()) {
            c.dissolveMaskPath = o["dissolveMaskPath"].AsString();
        }
        if (o["dissolveInEnable"].IsBool()) {
            c.dissolveInEnable = o["dissolveInEnable"].AsBool(c.dissolveInEnable);
        }
        c.dissolveInEnd = AsFloat(o["dissolveInEnd"], c.dissolveInEnd);
        if (o["dissolveOutEnable"].IsBool()) {
            c.dissolveOutEnable = o["dissolveOutEnable"].AsBool(c.dissolveOutEnable);
        }
        c.dissolveOutStart = AsFloat(o["dissolveOutStart"], c.dissolveOutStart);
        if (o["dissolveEdgeEnable"].IsBool()) {
            c.dissolveEdgeEnable = o["dissolveEdgeEnable"].AsBool(c.dissolveEdgeEnable);
        }
        c.dissolveEdgeColor = ReadVector4(o["dissolveEdgeColor"], c.dissolveEdgeColor);
        c.dissolveEdgeWidth = AsFloat(o["dissolveEdgeWidth"], c.dissolveEdgeWidth);
        // 多色グラデーションキー
        c.colorKeys.clear();
        const JsonValue& ck = o["colorKeys"];
        if (ck.IsArray()) {
            for (size_t i = 0; i < ck.Size(); ++i) {
                const JsonValue& k = ck[i];
                EffectColorKey key;
                key.location = AsFloat(k["location"], key.location);
                key.color    = ReadVector4(k["color"], key.color);
                c.colorKeys.push_back(key);
            }
        }
        // Hue 回転
        if (o["hueShiftEnable"].IsBool()) {
            c.hueShiftEnable = o["hueShiftEnable"].AsBool(c.hueShiftEnable);
        }
        c.hueShiftSpeed = AsFloat(o["hueShiftSpeed"], c.hueShiftSpeed);
        if (o["hueShiftRandomPhase"].IsBool()) {
            c.hueShiftRandomPhase = o["hueShiftRandomPhase"].AsBool(c.hueShiftRandomPhase);
        }
    }

    /// <summary>Sound コンポーネント 1 個を読む</summary>
    /// <param name="o">読む JSON オブジェクト</param>
    /// <param name="c">書き込み先（無いキーは既定値のまま）</param>
    void ParseSound(const JsonValue& o, EffectSoundComponent& c) {
        if (o["displayName"].IsString()) {
            c.displayName = o["displayName"].AsString();
        }
        if (o["soundName"].IsString()) {
            c.soundName = o["soundName"].AsString();
        }
        c.offset        = ReadVector3(o["offset"], c.offset);
        c.startTime     = AsFloat(o["startTime"], c.startTime);
        c.distanceScale = AsFloat(o["distanceScale"], c.distanceScale);
        c.volume        = AsFloat(o["volume"], c.volume);
    }

    /// <summary>Light コンポーネント 1 個を読む</summary>
    /// <param name="o">読む JSON オブジェクト</param>
    /// <param name="c">書き込み先（無いキーは既定値のまま）</param>
    void ParseLight(const JsonValue& o, EffectLightComponent& c) {
        if (o["displayName"].IsString()) {
            c.displayName = o["displayName"].AsString();
        }
        c.kind           = AsLightKind(o["kind"], c.kind);
        c.offset         = ReadVector3(o["offset"], c.offset);
        c.direction      = ReadVector3(o["direction"], c.direction);
        c.startTime      = AsFloat(o["startTime"], c.startTime);
        c.lifetime       = AsFloat(o["lifetime"], c.lifetime);
        c.color          = ReadVector4(o["color"], c.color);
        c.startIntensity = AsFloat(o["startIntensity"], c.startIntensity);
        c.endIntensity   = AsFloat(o["endIntensity"], c.endIntensity);
        c.range          = AsFloat(o["range"], c.range);
        c.spotCosAngle        = AsFloat(o["spotCosAngle"], c.spotCosAngle);
        c.spotCosFalloffStart = AsFloat(o["spotCosFalloffStart"], c.spotCosFalloffStart);
    }

    /// <summary>Ribbon コンポーネント 1 個を読む</summary>
    /// <param name="o">読む JSON オブジェクト</param>
    /// <param name="c">書き込み先（無いキーは既定値のまま）</param>
    void ParseRibbon(const JsonValue& o, EffectRibbonComponent& c) {
        if (o["displayName"].IsString()) {
            c.displayName = o["displayName"].AsString();
        }
        c.mode      = AsInt(o["mode"], c.mode);
        c.offset    = ReadVector3(o["offset"], c.offset);
        c.startTime = AsFloat(o["startTime"], c.startTime);
        c.lifetime  = AsFloat(o["lifetime"], c.lifetime);
        // Trail
        c.pointLifetime    = AsFloat(o["pointLifetime"], c.pointLifetime);
        c.minPointDistance = AsFloat(o["minPointDistance"], c.minPointDistance);
        c.maxPoints        = AsUInt(o["maxPoints"], c.maxPoints);
        // Beam
        c.lengthScale      = AsFloat(o["lengthScale"], c.lengthScale);
        c.defaultLength    = AsFloat(o["defaultLength"], c.defaultLength);
        c.beamSegments     = AsUInt(o["beamSegments"], c.beamSegments);
        c.extendTime       = AsFloat(o["extendTime"], c.extendTime);
        c.wobbleAmplitude  = AsFloat(o["wobbleAmplitude"], c.wobbleAmplitude);
        c.wobbleFrequency  = AsFloat(o["wobbleFrequency"], c.wobbleFrequency);
        c.wobbleWaveLength = AsFloat(o["wobbleWaveLength"], c.wobbleWaveLength);
        c.flareLength      = AsFloat(o["flareLength"], c.flareLength);
        c.flareStartScale  = AsFloat(o["flareStartScale"], c.flareStartScale);
        c.segmentPower     = AsFloat(o["segmentPower"], c.segmentPower);
        c.releaseTime      = AsFloat(o["releaseTime"], c.releaseTime);
        // 見た目
        c.startWidth = AsFloat(o["startWidth"], c.startWidth);
        c.endWidth   = AsFloat(o["endWidth"], c.endWidth);
        c.widthCurve = AsCurve(o["widthCurve"], c.widthCurve);
        c.startColor = ReadVector4(o["startColor"], c.startColor);
        c.endColor   = ReadVector4(o["endColor"], c.endColor);
        const JsonValue& ck = o["colorKeys"];
        if (ck.IsArray()) {
            c.colorKeys.clear();
            for (size_t i = 0; i < ck.Size(); ++i) {
                EffectColorKey key;
                key.location = AsFloat(ck[i]["location"], key.location);
                key.color    = ReadVector4(ck[i]["color"], key.color);
                c.colorKeys.push_back(key);
            }
        }
        c.coreWhiteness  = AsFloat(o["coreWhiteness"], c.coreWhiteness);
        c.edgeAlpha      = AsFloat(o["edgeAlpha"], c.edgeAlpha);
        if (o["texturePath"].IsString()) {
            c.texturePath = o["texturePath"].AsString();
        }
        c.blendMode      = AsInt(o["blendMode"], c.blendMode);
        c.timeGroup      = AsInt(o["timeGroup"], c.timeGroup);
        c.uvTilesPerUnit = AsFloat(o["uvTilesPerUnit"], c.uvTilesPerUnit);
        c.uvScrollSpeed  = ReadVector2(o["uvScrollSpeed"], c.uvScrollSpeed);
        if (o["useBloom"].IsBool()) {
            c.useBloom = o["useBloom"].AsBool(c.useBloom);
        }
        c.bloomIntensity = AsFloat(o["bloomIntensity"], c.bloomIntensity);
    }
}

namespace EffectDefIO {

    bool LoadFromFile(const std::string& filePath, EffectDef& out) {
        auto result = JsonParser::ParseFile(filePath);
        if (!result.success || !result.value.IsObject()) {
            return false;
        }

        const JsonValue& root = result.value;

        if (root["name"].IsString()) {
            out.name = root["name"].AsString();
        }
        out.totalDuration = AsFloat(root["totalDuration"], out.totalDuration);
        if (root["loop"].IsBool()) {
            out.loop = root["loop"].AsBool(out.loop);
        }
        if (root["reflect"].IsBool()) {
            out.reflect = root["reflect"].AsBool(out.reflect);
        }

        // primitives
        const JsonValue& prims = root["primitives"];
        if (prims.IsArray()) {
            out.primitives.clear();
            out.primitives.reserve(prims.Size());
            for (size_t i = 0; i < prims.Size(); ++i) {
                EffectPrimitiveComponent c{};
                ParsePrimitive(prims[i], c);
                out.primitives.push_back(c);
            }
        }

        // particles
        const JsonValue& parts = root["particles"];
        if (parts.IsArray()) {
            out.particles.clear();
            out.particles.reserve(parts.Size());
            for (size_t i = 0; i < parts.Size(); ++i) {
                EffectParticleComponent c{};
                ParseParticle(parts[i], c);
                out.particles.push_back(c);
            }
        }

        // lights
        const JsonValue& lights = root["lights"];
        if (lights.IsArray()) {
            out.lights.clear();
            out.lights.reserve(lights.Size());
            for (size_t i = 0; i < lights.Size(); ++i) {
                EffectLightComponent c{};
                ParseLight(lights[i], c);
                out.lights.push_back(c);
            }
        }

        // sounds
        const JsonValue& sounds = root["sounds"];
        if (sounds.IsArray()) {
            out.sounds.clear();
            out.sounds.reserve(sounds.Size());
            for (size_t i = 0; i < sounds.Size(); ++i) {
                EffectSoundComponent c{};
                ParseSound(sounds[i], c);
                out.sounds.push_back(c);
            }
        }

        // ribbons
        const JsonValue& ribbons = root["ribbons"];
        if (ribbons.IsArray()) {
            out.ribbons.clear();
            out.ribbons.reserve(ribbons.Size());
            for (size_t i = 0; i < ribbons.Size(); ++i) {
                EffectRibbonComponent c{};
                ParseRibbon(ribbons[i], c);
                out.ribbons.push_back(c);
            }
        }

        return true;
    }

    //=========================================================
    // Save
    //=========================================================

    namespace {
        /// <summary>EffectCurve を { "enabled", "points": [[x,y], ...] } にする</summary>
        /// <param name="c">書き出すカーブ</param>
        /// <returns>JSON オブジェクト</returns>
        JsonValue CurveToJson(const EffectCurve& c) {
            JsonValue o = JsonValue::MakeObject();
            o["enabled"] = c.enabled;
            JsonValue pts = JsonValue::MakeArray();
            for (const auto& p : c.points) {
                JsonValue a = JsonValue::MakeArray();
                a.Push(JsonValue(static_cast<double>(p.x)));
                a.Push(JsonValue(static_cast<double>(p.y)));
                pts.Push(std::move(a));
            }
            o["points"] = std::move(pts);
            return o;
        }
        /// <summary>リングの形状パラメータを JSON にする</summary>
        /// <param name="p">書き出すパラメータ</param>
        /// <returns>JSON オブジェクト</returns>
        JsonValue RingParamsToJson(const PrimitiveGenerator::RingParams& p) {
            JsonValue o = JsonValue::MakeObject();
            o["outerRadius"] = static_cast<double>(p.outerRadius);
            o["innerRadius"] = static_cast<double>(p.innerRadius);
            o["divisions"]   = static_cast<int64_t>(p.divisions);
            o["innerColor"]  = MakeVector4(p.innerColor);
            o["outerColor"]  = MakeVector4(p.outerColor);
            o["startAngle"]  = static_cast<double>(p.startAngle);
            o["endAngle"]    = static_cast<double>(p.endAngle);
            return o;
        }
        /// <summary>円柱の形状パラメータを JSON にする</summary>
        /// <param name="p">書き出すパラメータ</param>
        /// <returns>JSON オブジェクト</returns>
        JsonValue CylinderParamsToJson(const PrimitiveGenerator::CylinderParams& p) {
            JsonValue o = JsonValue::MakeObject();
            o["topRadius"]    = static_cast<double>(p.topRadius);
            o["bottomRadius"] = static_cast<double>(p.bottomRadius);
            o["height"]       = static_cast<double>(p.height);
            o["divisions"]    = static_cast<int64_t>(p.divisions);
            o["topColor"]     = MakeVector4(p.topColor);
            o["bottomColor"]  = MakeVector4(p.bottomColor);
            o["startAngle"]   = static_cast<double>(p.startAngle);
            o["endAngle"]     = static_cast<double>(p.endAngle);
            return o;
        }
        /// <summary>ビーム／雷で共通の見た目を JSON にする</summary>
        /// <param name="a">書き出す見た目</param>
        /// <returns>JSON オブジェクト</returns>
        JsonValue BeamAppearanceToJson(const PrimitiveGenerator::BeamAppearance& a) {
            JsonValue o = JsonValue::MakeObject();
            o["startWidth"]      = static_cast<double>(a.startWidth);
            o["endWidth"]        = static_cast<double>(a.endWidth);
            o["planeCount"]      = static_cast<int64_t>(a.planeCount);
            o["fadeStartLength"] = static_cast<double>(a.fadeStartLength);
            o["fadeEndLength"]   = static_cast<double>(a.fadeEndLength);
            o["startColor"]      = MakeVector4(a.startColor);
            o["endColor"]        = MakeVector4(a.endColor);
            o["uvWrapByLength"]  = a.uvWrapByLength;
            o["uvTilesPerUnit"]  = static_cast<double>(a.uvTilesPerUnit);
            return o;
        }
        /// <summary>ビームの形状パラメータを JSON にする</summary>
        /// <param name="p">書き出すパラメータ</param>
        /// <returns>JSON オブジェクト</returns>
        JsonValue BeamParamsToJson(const PrimitiveGenerator::BeamParams& p) {
            JsonValue o = JsonValue::MakeObject();
            o["startPos"]       = MakeVector3(p.startPos);
            o["endPos"]         = MakeVector3(p.endPos);
            o["lengthSegments"] = static_cast<int64_t>(p.lengthSegments);
            o["appearance"]     = BeamAppearanceToJson(p.appearance);
            return o;
        }
        /// <summary>雷の形状パラメータを JSON にする</summary>
        /// <param name="p">書き出すパラメータ</param>
        /// <returns>JSON オブジェクト</returns>
        JsonValue LightningParamsToJson(const PrimitiveGenerator::LightningBoltParams& p) {
            JsonValue o = JsonValue::MakeObject();
            o["startPos"]          = MakeVector3(p.startPos);
            o["endPos"]            = MakeVector3(p.endPos);
            o["generations"]       = static_cast<int64_t>(p.generations);
            o["maxOffsetRatio"]    = static_cast<double>(p.maxOffsetRatio);
            o["randomSeed"]        = static_cast<int64_t>(p.randomSeed);
            o["branchProbability"] = static_cast<double>(p.branchProbability);
            o["branchLengthScale"] = static_cast<double>(p.branchLengthScale);
            o["branchMaxAngle"]    = static_cast<double>(p.branchMaxAngle);
            o["branchWidthScale"]  = static_cast<double>(p.branchWidthScale);
            o["branchColorScale"]  = static_cast<double>(p.branchColorScale);
            o["appearance"]        = BeamAppearanceToJson(p.appearance);
            return o;
        }
        /// <summary>らせんの形状パラメータを JSON にする</summary>
        /// <param name="p">書き出すパラメータ</param>
        /// <returns>JSON オブジェクト</returns>
        JsonValue HelixParamsToJson(const PrimitiveGenerator::HelixParams& p) {
            JsonValue o = JsonValue::MakeObject();
            o["startHelixRadius"] = static_cast<double>(p.startHelixRadius);
            o["endHelixRadius"]   = static_cast<double>(p.endHelixRadius);
            o["startTubeRadius"]  = static_cast<double>(p.startTubeRadius);
            o["endTubeRadius"]    = static_cast<double>(p.endTubeRadius);
            o["pitch"]            = static_cast<double>(p.pitch);
            o["turns"]            = static_cast<double>(p.turns);
            o["circleSegments"]   = static_cast<int64_t>(p.circleSegments);
            o["lengthSegments"]   = static_cast<int64_t>(p.lengthSegments);
            o["startColor"]       = MakeVector4(p.startColor);
            o["endColor"]         = MakeVector4(p.endColor);
            return o;
        }
        /// <summary>枠の形状パラメータを JSON にする</summary>
        /// <param name="p">書き出すパラメータ</param>
        /// <returns>JSON オブジェクト</returns>
        JsonValue FrameParamsToJson(const PrimitiveGenerator::FrameParams& p) {
            JsonValue o = JsonValue::MakeObject();
            o["outerWidth"]  = static_cast<double>(p.outerWidth);
            o["outerHeight"] = static_cast<double>(p.outerHeight);
            o["innerWidth"]  = static_cast<double>(p.innerWidth);
            o["innerHeight"] = static_cast<double>(p.innerHeight);
            o["color"]       = MakeVector4(p.color);
            return o;
        }
    }

    bool SaveToFile(const std::string& filePath, const EffectDef& def) {
        JsonValue root = JsonValue::MakeObject();
        root["name"] = def.name;
        root["totalDuration"] = static_cast<double>(def.totalDuration);
        root["loop"] = def.loop;
        // 既定（映す）のときは書かない＝既存の JSON を保存し直しても差分が出ない
        if (!def.reflect) {
            root["reflect"] = false;
        }

        JsonValue primArr = JsonValue::MakeArray();
        for (const auto& c : def.primitives) {
            JsonValue o = JsonValue::MakeObject();
            o["displayName"] = c.displayName;
            o["meshType"]   = static_cast<int64_t>(c.meshType);
            o["ringParams"]     = RingParamsToJson(c.ringParams);
            o["cylinderParams"] = CylinderParamsToJson(c.cylinderParams);
            o["helixParams"]    = HelixParamsToJson(c.helixParams);
            o["beamParams"]     = BeamParamsToJson(c.beamParams);
            o["lightningParams"] = LightningParamsToJson(c.lightningParams);
            o["frameParams"]    = FrameParamsToJson(c.frameParams);
            o["offset"]     = MakeVector3(c.offset);
            o["beamAnchor"] = static_cast<int64_t>(c.beamAnchor);
            o["rotate"]     = MakeVector3(c.rotate);
            o["randomRotateOnSpawn"] = c.randomRotateOnSpawn;
            o["randomRotateRange"]   = MakeVector3(c.randomRotateRange);
            o["rotateSpeed"]         = MakeVector3(c.rotateSpeed);
            o["startTime"]  = static_cast<double>(c.startTime);
            o["lifetime"]   = static_cast<double>(c.lifetime);
            o["startScale"] = MakeVector3(c.startScale);
            o["endScale"]   = MakeVector3(c.endScale);
            o["startColor"] = MakeVector4(c.startColor);
            o["endColor"]   = MakeVector4(c.endColor);
            o["scaleCurve"] = CurveToJson(c.scaleCurve);
            o["hueShiftEnable"] = c.hueShiftEnable;
            o["hueShiftSpeed"]  = static_cast<double>(c.hueShiftSpeed);
            // 位置アニメ
            o["usePositionAnim"] = c.usePositionAnim;
            o["startPos"]   = MakeVector3(c.startPos);
            o["endPos"]     = MakeVector3(c.endPos);
            o["posCurve"]   = CurveToJson(c.posCurve);
            o["texturePath"] = c.texturePath;
            o["blendMode"]   = static_cast<int64_t>(c.blendMode);
            o["timeGroup"]   = static_cast<int64_t>(c.timeGroup);
            o["billboardMode"] = std::string(GetBillboardModeName(c.billboardMode));
            // 静的マテリアル
            o["depthWrite"]     = c.depthWrite;
            o["alphaReference"] = static_cast<double>(c.alphaReference);
            o["cullBackface"]   = c.cullBackface;
            o["samplerMode"]    = static_cast<int64_t>(c.samplerMode);
            o["viewAngleFadePower"] = static_cast<double>(c.viewAngleFadePower);
            // UV
            o["uvAutoScroll"]   = c.uvAutoScroll;
            o["uvScrollSpeed"]  = MakeVector2(c.uvScrollSpeed);
            o["uvOffset"]       = MakeVector2(c.uvOffset);
            o["uvScale"]        = MakeVector2(c.uvScale);
            o["uvFlipU"]        = c.uvFlipU;
            o["uvFlipV"]        = c.uvFlipV;
            // Bloom
            o["useBloom"]       = c.useBloom;
            o["bloomIntensity"] = static_cast<double>(c.bloomIntensity);
            // Distortion
            o["useDistortion"]           = c.useDistortion;
            o["distortionTexturePath"]   = c.distortionTexturePath;
            o["distortionStrength"]      = static_cast<double>(c.distortionStrength);
            o["distortionStrengthAnim"]  = c.distortionStrengthAnim;
            o["distortionEndStrength"]   = static_cast<double>(c.distortionEndStrength);
            o["distortionUvAutoScroll"]  = c.distortionUvAutoScroll;
            o["distortionUvScrollSpeed"] = MakeVector2(c.distortionUvScrollSpeed);
            o["distortionUvOffset"]      = MakeVector2(c.distortionUvOffset);
            o["distortionUvScale"]       = MakeVector2(c.distortionUvScale);
            o["distortionUvFlipU"]       = c.distortionUvFlipU;
            o["distortionUvFlipV"]       = c.distortionUvFlipV;
            // Dissolve
            o["useDissolve"]          = c.useDissolve;
            o["dissolveMaskPath"]     = c.dissolveMaskPath;
            o["dissolveInEnable"]     = c.dissolveInEnable;
            o["dissolveInStartTime"]  = static_cast<double>(c.dissolveInStartTime);
            o["dissolveInDuration"]   = static_cast<double>(c.dissolveInDuration);
            o["dissolveOutEnable"]    = c.dissolveOutEnable;
            o["dissolveOutStartTime"] = static_cast<double>(c.dissolveOutStartTime);
            o["dissolveOutDuration"]  = static_cast<double>(c.dissolveOutDuration);
            o["dissolveCurve"]        = CurveToJson(c.dissolveCurve);
            o["dissolveEdgeEnable"]   = c.dissolveEdgeEnable;
            o["dissolveEdgeColor"]    = MakeVector4(c.dissolveEdgeColor);
            o["dissolveEdgeWidth"]    = static_cast<double>(c.dissolveEdgeWidth);
            primArr.Push(std::move(o));
        }
        root["primitives"] = std::move(primArr);

        JsonValue partArr = JsonValue::MakeArray();
        for (const auto& c : def.particles) {
            JsonValue o = JsonValue::MakeObject();
            o["displayName"] = c.displayName;
            o["gpuParticleGroupName"] = c.gpuParticleGroupName;
            o["texturePath"] = c.texturePath;
            o["offset"]     = MakeVector3(c.offset);
            o["beamAnchor"] = static_cast<int64_t>(c.beamAnchor);
            o["startTime"]  = static_cast<double>(c.startTime);
            o["duration"]   = static_cast<double>(c.duration);
            o["burstCount"] = static_cast<int64_t>(c.burstCount);
            o["billboardMode"] = std::string(GetBillboardModeName(c.billboardMode));
            o["blendMode"]  = static_cast<int64_t>(c.blendMode);
            o["timeGroup"]  = static_cast<int64_t>(c.timeGroup);
            o["colorMode"]  = static_cast<int64_t>(c.colorMode);
            o["startColor"] = MakeVector4(c.startColor);
            o["endColor"]   = MakeVector4(c.endColor);
            o["scaleMin"]   = MakeVector2(c.scaleMin);
            o["scaleMax"]   = MakeVector2(c.scaleMax);
            o["uniformScale"] = c.uniformScale;
            o["startScale"] = static_cast<double>(c.startScale);
            o["endScale"]   = static_cast<double>(c.endScale);
            o["emitRadius"]       = static_cast<double>(c.emitRadius);
            o["particleLifeTime"] = static_cast<double>(c.particleLifeTime);
            o["emitShape"]        = static_cast<int64_t>(c.emitShape);
            o["ringNormal"]       = MakeVector3(c.ringNormal);
            o["ringThickness"]    = static_cast<double>(c.ringThickness);
            o["velocityMode"]   = static_cast<int64_t>(c.velocityMode);
            o["velocityDir"]    = MakeVector3(c.velocityDir);
            o["velocitySpeed"]  = static_cast<double>(c.velocitySpeed);
            o["velocityJitter"] = static_cast<double>(c.velocityJitter);
            o["randomRotateOnSpawn"] = c.randomRotateOnSpawn;
            o["randomRotateRange"]   = MakeVector3(c.randomRotateRange);
            o["rotateSpeed"]         = MakeVector3(c.rotateSpeed);
            o["orbitEnabled"]     = c.orbitEnabled;
            o["orbitSpinSpeed"]   = static_cast<double>(c.orbitSpinSpeed);
            o["orbitTumbleSpeed"] = static_cast<double>(c.orbitTumbleSpeed);
            o["orbitTumbleAxis"]  = MakeVector3(c.orbitTumbleAxis);
            o["orbitRadiusEnable"] = c.orbitRadiusEnable;
            o["orbitRadiusEnd"]    = static_cast<double>(c.orbitRadiusEnd);
            o["orbitRadiusCurve"]  = CurveToJson(c.orbitRadiusCurve);
            o["convergeEnable"]   = c.convergeEnable;
            o["convergeCurve"]    = CurveToJson(c.convergeCurve);
            // Bloom
            o["useBloom"]       = c.useBloom;
            o["bloomIntensity"] = static_cast<double>(c.bloomIntensity);
            // Dissolve（粒子ごとの寿命）
            o["useDissolve"]        = c.useDissolve;
            o["dissolveMaskPath"]   = c.dissolveMaskPath;
            o["dissolveInEnable"]   = c.dissolveInEnable;
            o["dissolveInEnd"]      = static_cast<double>(c.dissolveInEnd);
            o["dissolveOutEnable"]  = c.dissolveOutEnable;
            o["dissolveOutStart"]   = static_cast<double>(c.dissolveOutStart);
            o["dissolveEdgeEnable"] = c.dissolveEdgeEnable;
            o["dissolveEdgeColor"]  = MakeVector4(c.dissolveEdgeColor);
            o["dissolveEdgeWidth"]  = static_cast<double>(c.dissolveEdgeWidth);
            {
                JsonValue ckArr = JsonValue::MakeArray();
                for (const auto& k : c.colorKeys) {
                    JsonValue ko = JsonValue::MakeObject();
                    ko["location"] = static_cast<double>(k.location);
                    ko["color"]    = MakeVector4(k.color);
                    ckArr.Push(std::move(ko));
                }
                o["colorKeys"] = std::move(ckArr);
            }
            o["hueShiftEnable"]      = c.hueShiftEnable;
            o["hueShiftSpeed"]       = static_cast<double>(c.hueShiftSpeed);
            o["hueShiftRandomPhase"] = c.hueShiftRandomPhase;
            partArr.Push(std::move(o));
        }
        root["particles"] = std::move(partArr);

        JsonValue lightArr = JsonValue::MakeArray();
        for (const auto& c : def.lights) {
            JsonValue o = JsonValue::MakeObject();
            o["displayName"] = c.displayName;
            o["kind"]      = std::string(EnumNameTable::ToName(kEffectLightKindNames, c.kind));
            o["offset"]    = MakeVector3(c.offset);
            o["direction"] = MakeVector3(c.direction);
            o["startTime"] = static_cast<double>(c.startTime);
            o["lifetime"]  = static_cast<double>(c.lifetime);
            o["color"]     = MakeVector4(c.color);
            o["startIntensity"] = static_cast<double>(c.startIntensity);
            o["endIntensity"]   = static_cast<double>(c.endIntensity);
            o["range"] = static_cast<double>(c.range);
            o["spotCosAngle"] = static_cast<double>(c.spotCosAngle);
            o["spotCosFalloffStart"] = static_cast<double>(c.spotCosFalloffStart);
            lightArr.Push(std::move(o));
        }
        root["lights"] = std::move(lightArr);

        JsonValue soundArr = JsonValue::MakeArray();
        for (const auto& c : def.sounds) {
            JsonValue o = JsonValue::MakeObject();
            o["displayName"] = c.displayName;
            o["soundName"]     = c.soundName;
            o["offset"]        = MakeVector3(c.offset);
            o["startTime"]     = static_cast<double>(c.startTime);
            o["distanceScale"] = static_cast<double>(c.distanceScale);
            o["volume"]        = static_cast<double>(c.volume);
            soundArr.Push(std::move(o));
        }
        root["sounds"] = std::move(soundArr);

        JsonValue ribbonArr = JsonValue::MakeArray();
        for (const auto& c : def.ribbons) {
            JsonValue o = JsonValue::MakeObject();
            o["displayName"] = c.displayName;
            o["mode"]      = static_cast<int64_t>(c.mode);
            o["offset"]    = MakeVector3(c.offset);
            o["startTime"] = static_cast<double>(c.startTime);
            o["lifetime"]  = static_cast<double>(c.lifetime);
            // Trail
            o["pointLifetime"]    = static_cast<double>(c.pointLifetime);
            o["minPointDistance"] = static_cast<double>(c.minPointDistance);
            o["maxPoints"]        = static_cast<int64_t>(c.maxPoints);
            // Beam
            o["lengthScale"]      = static_cast<double>(c.lengthScale);
            o["defaultLength"]    = static_cast<double>(c.defaultLength);
            o["beamSegments"]     = static_cast<int64_t>(c.beamSegments);
            o["extendTime"]       = static_cast<double>(c.extendTime);
            o["wobbleAmplitude"]  = static_cast<double>(c.wobbleAmplitude);
            o["wobbleFrequency"]  = static_cast<double>(c.wobbleFrequency);
            o["wobbleWaveLength"] = static_cast<double>(c.wobbleWaveLength);
            o["flareLength"]      = static_cast<double>(c.flareLength);
            o["flareStartScale"]  = static_cast<double>(c.flareStartScale);
            o["segmentPower"]     = static_cast<double>(c.segmentPower);
            o["releaseTime"]      = static_cast<double>(c.releaseTime);
            // 見た目
            o["startWidth"] = static_cast<double>(c.startWidth);
            o["endWidth"]   = static_cast<double>(c.endWidth);
            o["widthCurve"] = CurveToJson(c.widthCurve);
            o["startColor"] = MakeVector4(c.startColor);
            o["endColor"]   = MakeVector4(c.endColor);
            {
                JsonValue ckArr = JsonValue::MakeArray();
                for (const auto& k : c.colorKeys) {
                    JsonValue ko = JsonValue::MakeObject();
                    ko["location"] = static_cast<double>(k.location);
                    ko["color"]    = MakeVector4(k.color);
                    ckArr.Push(std::move(ko));
                }
                o["colorKeys"] = std::move(ckArr);
            }
            o["coreWhiteness"]  = static_cast<double>(c.coreWhiteness);
            o["edgeAlpha"]      = static_cast<double>(c.edgeAlpha);
            o["texturePath"]    = c.texturePath;
            o["blendMode"]      = static_cast<int64_t>(c.blendMode);
            o["timeGroup"]      = static_cast<int64_t>(c.timeGroup);
            o["uvTilesPerUnit"] = static_cast<double>(c.uvTilesPerUnit);
            o["uvScrollSpeed"]  = MakeVector2(c.uvScrollSpeed);
            o["useBloom"]       = c.useBloom;
            o["bloomIntensity"] = static_cast<double>(c.bloomIntensity);
            ribbonArr.Push(std::move(o));
        }
        root["ribbons"] = std::move(ribbonArr);

        return JsonWriter::WriteFile(filePath, root, { true, kJsonIndentWidth });
    }

}
