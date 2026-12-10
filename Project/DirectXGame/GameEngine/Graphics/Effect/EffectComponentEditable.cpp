#include "EffectComponentEditable.h"
#include "EffectEditorWindow.h"
#include "EffectDef.h"
#include "EffectPrimitiveRenderer.h"
#include "GPUParticleManager.h"
#include "CurveEditorWidget.h"
#include "MathUtility.h"
#include "EditorDropPayload.h"   // SPRITE_DROP_PAYLOAD_TYPE / SpriteDropPayload
#include "imgui.h"
#include "ImGuiInputString.h"
#include <cstdio>
#include <string>
#include <algorithm>
#include <cmath>

namespace ArcanaEngine {

namespace {
    const char* kMeshTypeNames[] = { "Plane", "Box", "Sphere", "Ring", "Cylinder", "Helix", "Beam", "Lightning", "Hemisphere", "Frame" };
    const char* kBlendModeNames[] = { "None", "Normal", "Add", "Subtract", "Multiply", "Screen" };
    const char* kBeamAnchorNames[] = { "Origin", "Beam End" };
    const char* kRibbonModeNames[] = { "Trail (尾)", "Beam (ビーム)" };
    // Ribbon の色キーの中間キーの最大数
    constexpr size_t kMaxRibbonMidKeys = 6;

    // カーブ編集UIは EffectUI::DrawCurveEditor（CurveEditorWidget）へ切り出した。
    // レールカメラの緩急カーブ編集でも共用するため共有ウィジェット化している。
    using EffectUI::DrawCurveEditor;
    // 既定の表示名（"<Kind> #<index>"）を作る文字列の長さ
    constexpr size_t kDefaultNameBufferSize = 64;
    // 名前の入力欄の文字列の長さ
    constexpr size_t kNameBufferSize = 128;
    // テクスチャのパスの入力欄の文字列の長さ
    constexpr size_t kPathBufferSize = 256;
    // 注意書きの文字の色（オレンジ）
    constexpr ImVec4 kWarningTextColor = ImVec4(1.0f, 0.6f, 0.2f, 1.0f);
    // 色のキーの位置の入力欄の幅 [px]
    constexpr float kColorKeyLocationWidth = 90.0f;
    // 「Reset」で戻す歪みの強さ
    constexpr float kDefaultDistortionStrength = 0.5f;
}

EffectComponentEditable::EffectComponentEditable(EffectEditorWindow* owner, Kind kind, int index)
    : IImGuiEditable(NoAutoRegister{}), owner_(owner), kind_(kind), index_(index) {}

std::string EffectComponentEditable::GetName() const {
    // editBuffer 上の displayName が空ならデフォルト "<Kind> #<index>" を返す
    if (!owner_) {
        return "(no owner)";
    }
    const EffectDef& buf = owner_->GetEditBuffer();
    auto inRange = [](int i, size_t n) { return i >= 0 && i < static_cast<int>(n); };

    const std::string* dn = nullptr;
    switch (kind_) {
    case Kind::kPrimitive: if (inRange(index_, buf.primitives.size())) dn = &buf.primitives[index_].displayName; break;
    case Kind::kParticle:  if (inRange(index_, buf.particles.size()))  dn = &buf.particles[index_].displayName;  break;
    case Kind::kLight:     if (inRange(index_, buf.lights.size()))     dn = &buf.lights[index_].displayName;     break;
    case Kind::kSound:     if (inRange(index_, buf.sounds.size()))     dn = &buf.sounds[index_].displayName;     break;
    case Kind::kRibbon:    if (inRange(index_, buf.ribbons.size()))    dn = &buf.ribbons[index_].displayName;    break;
    }
    if (dn && !dn->empty()) {
        return *dn;
    }

    char def[kDefaultNameBufferSize];
    switch (kind_) {
    case Kind::kPrimitive: std::snprintf(def, sizeof(def), "Primitive #%d", index_); break;
    case Kind::kParticle:  std::snprintf(def, sizeof(def), "Particle #%d",  index_); break;
    case Kind::kLight:     std::snprintf(def, sizeof(def), "Light #%d",     index_); break;
    case Kind::kSound:     std::snprintf(def, sizeof(def), "Sound #%d",     index_); break;
    case Kind::kRibbon:    std::snprintf(def, sizeof(def), "Ribbon #%d",    index_); break;
    }
    return def;
}

void EffectComponentEditable::SetName(const std::string& name) {
    if (!owner_) {
        return;
    }
    EffectDef& buf = owner_->GetEditBuffer();
    auto inRange = [](int i, size_t n) { return i >= 0 && i < static_cast<int>(n); };
    switch (kind_) {
    case Kind::kPrimitive: if (inRange(index_, buf.primitives.size())) buf.primitives[index_].displayName = name; break;
    case Kind::kParticle:  if (inRange(index_, buf.particles.size()))  buf.particles[index_].displayName  = name; break;
    case Kind::kLight:     if (inRange(index_, buf.lights.size()))     buf.lights[index_].displayName     = name; break;
    case Kind::kSound:     if (inRange(index_, buf.sounds.size()))     buf.sounds[index_].displayName     = name; break;
    case Kind::kRibbon:    if (inRange(index_, buf.ribbons.size()))    buf.ribbons[index_].displayName    = name; break;
    }
    owner_->MarkEditBufferDirty();
}

std::string EffectComponentEditable::GetTypeName() const {
    switch (kind_) {
    case Kind::kPrimitive: return "EffectPrimitive";
    case Kind::kParticle:  return "EffectParticle";
    case Kind::kLight:     return "EffectLight";
    case Kind::kSound:     return "EffectSound";
    case Kind::kRibbon:    return "EffectRibbon";
    }
    return "EffectComponent";
}

#ifdef USE_IMGUI
namespace {
    /// <summary>Primitive：Effect Timeline（形・位置・回転・大きさ・時間とそのカーブ）</summary>
    /// <param name="c">編集する成分</param>
    /// <returns>値を変えたら true</returns>
    bool DrawPrimitiveTimeline(EffectPrimitiveComponent& c) {
        bool dirty = false;
        // ===== Effect Timeline（エフェクト固有の時間制御） =====
        if (ImGui::CollapsingHeader("Effect Timeline", ImGuiTreeNodeFlags_DefaultOpen)) {
            dirty |= ImGui::Combo("Mesh", &c.meshType, kMeshTypeNames, IM_ARRAYSIZE(kMeshTypeNames));
            dirty |= ImGui::DragFloat3("Offset", &c.offset.x, 0.05f);
            dirty |= ImGui::Combo("Beam Anchor", &c.beamAnchor, kBeamAnchorNames, IM_ARRAYSIZE(kBeamAnchorNames));
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Beam End: Ribbon の Beam の先（ビームの長さだけ前）に付ける。着弾点の光など");
            }
            // 回転をDegreeで表示（内部・保存はラジアンのまま）
            Vector3 rotateDegree = RadToDeg(c.rotate);
            if (ImGui::DragFloat3("Rotate (deg)", &rotateDegree.x, 1.0f)) {
                c.rotate = DegToRad(rotateDegree);
                dirty = true;
            }

            // ----- 回転アニメーション（内部はクオータニオン。度数で表示） -----
            ImGui::SeparatorText("Rotation Animation");
            dirty |= ImGui::Checkbox("Random Rotate On Spawn", &c.randomRotateOnSpawn);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("出現時に各軸 ±範囲 のランダム角を1回だけ加える");
            }
            if (c.randomRotateOnSpawn) {
                Vector3 randRangeDeg = RadToDeg(c.randomRotateRange);
                if (ImGui::DragFloat3("Random Range (±deg)", &randRangeDeg.x, 1.0f, 0.0f, 360.0f)) {
                    c.randomRotateRange = DegToRad(randRangeDeg);
                    dirty = true;
                }
            }
            Vector3 rotateSpeedDeg = RadToDeg(c.rotateSpeed);
            if (ImGui::DragFloat3("Rotate Speed (deg/s)", &rotateSpeedDeg.x, 1.0f)) {
                c.rotateSpeed = DegToRad(rotateSpeedDeg);
                dirty = true;
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("出ている間、各軸を回し続ける角速度（0で停止）");
            }

            dirty |= ImGui::DragFloat("Start Time", &c.startTime, 0.01f, 0.0f, 60.0f);
            dirty |= ImGui::DragFloat("Lifetime",   &c.lifetime,  0.01f, 0.0f, 60.0f);
            dirty |= ImGui::DragFloat3("Start Scale", &c.startScale.x, 0.05f);
            dirty |= ImGui::DragFloat3("End Scale",   &c.endScale.x,   0.05f);
            if (ImGui::TreeNode("Scale Curve (時間→t)")) {
                dirty |= DrawCurveEditor("ScaleCurve", c.scaleCurve);
                ImGui::TreePop();
            }
            dirty |= ImGui::ColorEdit4("Start Color", &c.startColor.x);
            dirty |= ImGui::ColorEdit4("End Color",   &c.endColor.x);
            // Hue 回転（生存中のシームレス色変化）。経過秒に沿って色相を回す。
            dirty |= ImGui::Checkbox("Hue Shift", &c.hueShiftEnable);
            if (c.hueShiftEnable) {
                dirty |= ImGui::DragFloat("Hue Speed (rev/s)", &c.hueShiftSpeed, 0.01f, -5.0f, 5.0f, "%.2f");
            }
            int bb = static_cast<int>(c.billboardMode);
            if (ImGui::Combo("Billboard", &bb, kBillboardModeNames, IM_ARRAYSIZE(kBillboardModeNames))) {
                c.billboardMode = static_cast<BillboardMode>(bb);
                dirty = true;
            }

            // ===== 位置アニメ（StartPos→EndPos を時間で補間） =====
            ImGui::SeparatorText("Position Anim");
            dirty |= ImGui::Checkbox("Use Position Anim", &c.usePositionAnim);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("ON で offset の代わりに StartPos→EndPos を時間補間（Plane等を動かす用途）");
            }
            if (c.usePositionAnim) {
                ImGui::Indent();
                dirty |= ImGui::DragFloat3("Start Pos", &c.startPos.x, 0.05f);
                dirty |= ImGui::DragFloat3("End Pos",   &c.endPos.x,   0.05f);
                if (ImGui::TreeNode("Position Curve (時間→t)")) {
                    dirty |= DrawCurveEditor("PosCurve", c.posCurve);
                    ImGui::TreePop();
                }
                ImGui::Unindent();
            }
        }
        return dirty;
    }

    /// <summary>Primitive：Geometry（Ring / Cylinder / Helix / Beam / Lightning / Frame の形）</summary>
    /// <param name="c">編集する成分</param>
    /// <returns>値を変えたら true</returns>
    bool DrawPrimitiveGeometry(EffectPrimitiveComponent& c) {
        bool dirty = false;
        // ===== Geometry（Ring / Cylinder / Helix / Beam / Lightning / Frame のみ。PrimitiveInstance Inspector と同等） =====
        if (c.meshType == EffectMeshType::kRing || c.meshType == EffectMeshType::kCylinder || c.meshType == EffectMeshType::kHelix || c.meshType == EffectMeshType::kBeam || c.meshType == EffectMeshType::kLightning || c.meshType == EffectMeshType::kFrame) {
            if (ImGui::CollapsingHeader("Geometry", ImGuiTreeNodeFlags_DefaultOpen)) {
                if (c.meshType == EffectMeshType::kRing) { // Ring
                    auto& rp = c.ringParams;
                    dirty |= ImGui::DragFloat("Outer Radius", &rp.outerRadius, 0.01f, 0.0f, 100.0f);
                    dirty |= ImGui::DragFloat("Inner Radius", &rp.innerRadius, 0.01f, 0.0f, 100.0f);
                    int div = static_cast<int>(rp.divisions);
                    if (ImGui::DragInt("Divisions", &div, 1.0f, 3, 256)) {
                        rp.divisions = static_cast<uint32_t>(div);
                        dirty = true;
                    }
                    dirty |= ImGui::ColorEdit4("Inner Color", &rp.innerColor.x);
                    dirty |= ImGui::ColorEdit4("Outer Color", &rp.outerColor.x);
                    dirty |= ImGui::SliderAngle("Start Angle", &rp.startAngle, 0.0f, 360.0f);
                    dirty |= ImGui::SliderAngle("End Angle",   &rp.endAngle,   0.0f, 360.0f);
                } else if (c.meshType == EffectMeshType::kCylinder) { // Cylinder
                    auto& cp = c.cylinderParams;
                    dirty |= ImGui::DragFloat("Top Radius",    &cp.topRadius,    0.01f, 0.0f, 100.0f);
                    dirty |= ImGui::DragFloat("Bottom Radius", &cp.bottomRadius, 0.01f, 0.0f, 100.0f);
                    dirty |= ImGui::DragFloat("Height",        &cp.height,       0.01f, 0.0f, 100.0f);
                    int div = static_cast<int>(cp.divisions);
                    if (ImGui::DragInt("Divisions", &div, 1.0f, 3, 256)) {
                        cp.divisions = static_cast<uint32_t>(div);
                        dirty = true;
                    }
                    dirty |= ImGui::ColorEdit4("Top Color",    &cp.topColor.x);
                    dirty |= ImGui::ColorEdit4("Bottom Color", &cp.bottomColor.x);
                    dirty |= ImGui::SliderAngle("Start Angle", &cp.startAngle, 0.0f, 360.0f);
                    dirty |= ImGui::SliderAngle("End Angle",   &cp.endAngle,   0.0f, 360.0f);
                } else if (c.meshType == EffectMeshType::kHelix) { // Helix
                    auto& hp = c.helixParams;
                    dirty |= ImGui::DragFloat("Start Helix Radius", &hp.startHelixRadius, 0.01f, 0.0f, 100.0f);
                    dirty |= ImGui::DragFloat("End Helix Radius",   &hp.endHelixRadius,   0.01f, 0.0f, 100.0f);
                    dirty |= ImGui::DragFloat("Start Tube Radius",  &hp.startTubeRadius,  0.005f, 0.0f, 100.0f);
                    dirty |= ImGui::DragFloat("End Tube Radius",    &hp.endTubeRadius,    0.005f, 0.0f, 100.0f);
                    dirty |= ImGui::DragFloat("Pitch", &hp.pitch, 0.01f, 0.0f, 100.0f);
                    dirty |= ImGui::DragFloat("Turns", &hp.turns, 0.05f, 0.0f, 100.0f);
                    int circleSeg = static_cast<int>(hp.circleSegments);
                    if (ImGui::DragInt("Circle Segments", &circleSeg, 1.0f, 3, 64)) {
                        hp.circleSegments = static_cast<uint32_t>(circleSeg);
                        dirty = true;
                    }
                    int lenSeg = static_cast<int>(hp.lengthSegments);
                    if (ImGui::DragInt("Length Segments", &lenSeg, 1.0f, 1, 1024)) {
                        hp.lengthSegments = static_cast<uint32_t>(lenSeg);
                        dirty = true;
                    }
                    dirty |= ImGui::ColorEdit4("Start Color", &hp.startColor.x);
                    dirty |= ImGui::ColorEdit4("End Color",   &hp.endColor.x);
                } else if (c.meshType == EffectMeshType::kBeam) { // Beam
                    auto& bp = c.beamParams;
                    auto& app = bp.appearance;
                    dirty |= ImGui::DragFloat3("Start Pos", &bp.startPos.x, 0.05f);
                    dirty |= ImGui::DragFloat3("End Pos",   &bp.endPos.x,   0.05f);
                    int lenSeg = static_cast<int>(bp.lengthSegments);
                    if (ImGui::DragInt("Length Segments", &lenSeg, 1.0f, 1, 1024)) {
                        bp.lengthSegments = static_cast<uint32_t>(lenSeg);
                        dirty = true;
                    }
                    dirty |= ImGui::DragFloat("Start Width", &app.startWidth, 0.01f, 0.0f, 100.0f);
                    dirty |= ImGui::DragFloat("End Width",   &app.endWidth,   0.01f, 0.0f, 100.0f);
                    int planeCount = static_cast<int>(app.planeCount);
                    if (ImGui::DragInt("Plane Count", &planeCount, 0.1f, 1, 8)) {
                        app.planeCount = static_cast<uint32_t>(planeCount);
                        dirty = true;
                    }
                    dirty |= ImGui::DragFloat("Fade Start Length", &app.fadeStartLength, 0.01f, 0.0f, 100.0f);
                    dirty |= ImGui::DragFloat("Fade End Length",   &app.fadeEndLength,   0.01f, 0.0f, 100.0f);
                    dirty |= ImGui::ColorEdit4("Start Color##Beam", &app.startColor.x);
                    dirty |= ImGui::ColorEdit4("End Color##Beam",   &app.endColor.x);
                    dirty |= ImGui::Checkbox("UV Wrap By Length", &app.uvWrapByLength);
                    dirty |= ImGui::DragFloat("UV Tiles Per Unit", &app.uvTilesPerUnit, 0.01f, 0.0f, 100.0f);
                } else if (c.meshType == EffectMeshType::kFrame) { // Frame（額縁）
                    auto& fp = c.frameParams;
                    dirty |= ImGui::DragFloat("Outer Width",  &fp.outerWidth,  0.01f, 0.0f, 100.0f);
                    dirty |= ImGui::DragFloat("Outer Height", &fp.outerHeight, 0.01f, 0.0f, 100.0f);
                    dirty |= ImGui::DragFloat("Inner Width",  &fp.innerWidth,  0.01f, 0.0f, 100.0f);
                    dirty |= ImGui::DragFloat("Inner Height", &fp.innerHeight, 0.01f, 0.0f, 100.0f);
                    dirty |= ImGui::ColorEdit4("Color##Frame", &fp.color.x);
                } else { // Lightning (meshType==7)
                    auto& lp = c.lightningParams;
                    auto& app = lp.appearance;
                    dirty |= ImGui::DragFloat3("Start Pos", &lp.startPos.x, 0.05f);
                    dirty |= ImGui::DragFloat3("End Pos",   &lp.endPos.x,   0.05f);

                    ImGui::SeparatorText("Fractal");
                    int gen = static_cast<int>(lp.generations);
                    if (ImGui::DragInt("Generations", &gen, 0.1f, 1, 10)) {
                        lp.generations = static_cast<uint32_t>(gen);
                        dirty = true;
                    }
                    dirty |= ImGui::DragFloat("Max Offset Ratio", &lp.maxOffsetRatio, 0.005f, 0.0f, 1.0f);
                    int seed = static_cast<int>(lp.randomSeed);
                    if (ImGui::DragInt("Random Seed (0=random)", &seed, 1.0f, 0, INT_MAX)) {
                        lp.randomSeed = static_cast<uint32_t>(seed < 0 ? 0 : seed);
                        dirty = true;
                    }

                    ImGui::SeparatorText("Branches");
                    dirty |= ImGui::SliderFloat("Branch Probability", &lp.branchProbability, 0.0f, 1.0f);
                    dirty |= ImGui::DragFloat("Branch Length Scale", &lp.branchLengthScale, 0.01f, 0.0f, 2.0f);
                    dirty |= ImGui::SliderAngle("Branch Max Angle", &lp.branchMaxAngle, 0.0f, 90.0f);
                    dirty |= ImGui::DragFloat("Branch Width Scale", &lp.branchWidthScale, 0.01f, 0.0f, 2.0f);
                    dirty |= ImGui::DragFloat("Branch Color Scale", &lp.branchColorScale, 0.01f, 0.0f, 2.0f);

                    ImGui::SeparatorText("Appearance");
                    dirty |= ImGui::DragFloat("Start Width##Lit", &app.startWidth, 0.01f, 0.0f, 100.0f);
                    dirty |= ImGui::DragFloat("End Width##Lit",   &app.endWidth,   0.01f, 0.0f, 100.0f);
                    int planeCount = static_cast<int>(app.planeCount);
                    if (ImGui::DragInt("Plane Count##Lit", &planeCount, 0.1f, 1, 8)) {
                        app.planeCount = static_cast<uint32_t>(planeCount);
                        dirty = true;
                    }
                    dirty |= ImGui::DragFloat("Fade Start Length##Lit", &app.fadeStartLength, 0.01f, 0.0f, 100.0f);
                    dirty |= ImGui::DragFloat("Fade End Length##Lit",   &app.fadeEndLength,   0.01f, 0.0f, 100.0f);
                    dirty |= ImGui::ColorEdit4("Start Color##Lit", &app.startColor.x);
                    dirty |= ImGui::ColorEdit4("End Color##Lit",   &app.endColor.x);
                    dirty |= ImGui::Checkbox("UV Wrap By Length##Lit", &app.uvWrapByLength);
                    dirty |= ImGui::DragFloat("UV Tiles Per Unit##Lit", &app.uvTilesPerUnit, 0.01f, 0.0f, 100.0f);
                }
                ImGui::TextDisabled("(変更は Restart で反映)");
            }
        }
        return dirty;
    }

    /// <summary>Primitive：Material と UV</summary>
    /// <param name="c">編集する成分</param>
    /// <returns>値を変えたら true</returns>
    bool DrawPrimitiveMaterialAndUv(EffectPrimitiveComponent& c) {
        bool dirty = false;
        // ===== Material（PrimitiveInstance Inspector と同等） =====
        if (ImGui::CollapsingHeader("Material", ImGuiTreeNodeFlags_DefaultOpen)) {
            dirty |= ImGui::Combo("BlendMode", &c.blendMode, kBlendModeNames, IM_ARRAYSIZE(kBlendModeNames));
            dirty |= ImGui::Combo("Time Group", &c.timeGroup, kTimeGroupNames, IM_ARRAYSIZE(kTimeGroupNames));
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("アニメ進行の時間グループ。World=シーンのスローに従う / Effect=必殺技の全停止中でも動く");
            }
            dirty |= ImGui::Checkbox("DepthWrite", &c.depthWrite);
            dirty |= ImGui::SliderFloat("Alpha Discard", &c.alphaReference, 0.0f, 1.0f, "%.3f");
            dirty |= ImGui::Checkbox("Cull Backface", &c.cullBackface);
            const char* samplerItems[] = { "Wrap U / Wrap V", "Wrap U / Clamp V", "Clamp U / Clamp V" };
            dirty |= ImGui::Combo("Sampler", &c.samplerMode, samplerItems, IM_ARRAYSIZE(samplerItems));
            dirty |= ImGui::DragFloat("View Angle Fade Power", &c.viewAngleFadePower, 0.05f, 0.0f, 16.0f,
                "%.2f (0=無効、雷/レーザーで斜め面をフェード)");
        }

        // ===== UV =====
        if (ImGui::CollapsingHeader("UV", ImGuiTreeNodeFlags_DefaultOpen)) {
            dirty |= ImGui::Checkbox("Auto Scroll", &c.uvAutoScroll);
            if (!c.uvAutoScroll) {
                ImGui::BeginDisabled();
            }
            dirty |= ImGui::DragFloat2("Scroll Speed", &c.uvScrollSpeed.x, 0.01f);
            if (!c.uvAutoScroll) {
                ImGui::EndDisabled();
            }

            ImGui::Separator();
            dirty |= ImGui::DragFloat2("Manual Offset", &c.uvOffset.x, 0.01f);
            dirty |= ImGui::DragFloat2("UV Scale", &c.uvScale.x, 0.01f);
            dirty |= ImGui::Checkbox("Flip U", &c.uvFlipU);
            ImGui::SameLine();
            dirty |= ImGui::Checkbox("Flip V", &c.uvFlipV);

            if (ImGui::Button("Reset UV")) {
                c.uvAutoScroll = false;
                c.uvScrollSpeed = { 0.0f, 0.0f };
                c.uvOffset = { 0.0f, 0.0f };
                c.uvScale  = { 1.0f, 1.0f };
                c.uvFlipU = false;
                c.uvFlipV = false;
                dirty = true;
            }
        }
        return dirty;
    }

    /// <summary>Primitive：Texture と Bloom（発光）</summary>
    /// <param name="c">編集する成分</param>
    /// <returns>値を変えたら true</returns>
    bool DrawPrimitiveTextureAndBloom(EffectPrimitiveComponent& c) {
        bool dirty = false;
        // ===== Texture =====
        if (ImGui::CollapsingHeader("Texture", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::Text("Current:");
            ImGui::SameLine();
            const std::string curr = c.texturePath.empty() ? "(default white)" : c.texturePath;
            ImGui::Button(curr.c_str(), ImVec2(-FLT_MIN, 0));
            if (ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(SPRITE_DROP_PAYLOAD_TYPE)) {
                    const SpriteDropPayload* p = static_cast<const SpriteDropPayload*>(payload->Data);
                    c.texturePath = p->texturePath;
                    dirty = true;
                }
                ImGui::EndDragDropTarget();
            }
            ImGui::TextDisabled("drop a Sprite from SceneEditor here");
            if (ImGui::Button("Reset to default")) {
                c.texturePath.clear();
                dirty = true;
            }
        }

        // ===== Bloom（発光） =====
        if (ImGui::CollapsingHeader("Bloom##Primitive", ImGuiTreeNodeFlags_DefaultOpen)) {
            dirty |= ImGui::Checkbox("Use Bloom##Primitive", &c.useBloom);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("見た目 × 強度 を発光として周りにぼかして足す。\n空や白い物は光らず、ON にしたものだけが光る");
            }
            if (c.useBloom) {
                dirty |= ImGui::DragFloat("Intensity##PrimitiveBloom", &c.bloomIntensity, 0.02f, 0.0f, 20.0f);
            }
        }
        return dirty;
    }

    /// <summary>Primitive：Distortion（歪みエフェクト）</summary>
    /// <param name="c">編集する成分</param>
    /// <returns>値を変えたら true</returns>
    bool DrawPrimitiveDistortion(EffectPrimitiveComponent& c) {
        bool dirty = false;
        // ===== Distortion（歪みエフェクト） =====
        if (ImGui::CollapsingHeader("Distortion", ImGuiTreeNodeFlags_DefaultOpen)) {
            dirty |= ImGui::Checkbox("Use Distortion", &c.useDistortion);

            if (c.useDistortion) {
                ImGui::Indent();

                // --- ノーマルマップ（Sprite ドラッグ&ドロップ） ---
                ImGui::Text("Normal Map:");
                const std::string nmcurr = c.distortionTexturePath.empty() ? "(none)" : c.distortionTexturePath;
                ImGui::Button(nmcurr.c_str(), ImVec2(-FLT_MIN, 0));
                if (ImGui::BeginDragDropTarget()) {
                    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(SPRITE_DROP_PAYLOAD_TYPE)) {
                        const SpriteDropPayload* p = static_cast<const SpriteDropPayload*>(payload->Data);
                        c.distortionTexturePath = p->texturePath;
                        dirty = true;
                    }
                    ImGui::EndDragDropTarget();
                }
                ImGui::TextDisabled("drop a Sprite from SceneEditor here");
                if (ImGui::Button("Reset Normal Map")) {
                    c.distortionTexturePath.clear();
                    dirty = true;
                }

                ImGui::Separator();

                // --- 強度（per-instance） ---
                dirty |= ImGui::SliderFloat("Strength##Distortion", &c.distortionStrength, 0.0f, 1.0f, "%.3f");
                dirty |= ImGui::Checkbox("Animate Strength##Distortion", &c.distortionStrengthAnim);
                if (!c.distortionStrengthAnim) {
                    ImGui::BeginDisabled();
                }
                dirty |= ImGui::SliderFloat("End Strength##Distortion", &c.distortionEndStrength, 0.0f, 1.0f, "%.3f");
                if (!c.distortionStrengthAnim) {
                    ImGui::EndDisabled();
                }

                ImGui::Separator();

                // --- 自動スクロール ---
                dirty |= ImGui::Checkbox("Auto Scroll##Distortion", &c.distortionUvAutoScroll);
                if (!c.distortionUvAutoScroll) {
                    ImGui::BeginDisabled();
                }
                dirty |= ImGui::DragFloat2("Scroll Speed##Distortion", &c.distortionUvScrollSpeed.x, 0.01f);
                if (!c.distortionUvAutoScroll) {
                    ImGui::EndDisabled();
                }

                ImGui::Separator();

                dirty |= ImGui::DragFloat2("Manual Offset##Distortion", &c.distortionUvOffset.x, 0.01f);
                dirty |= ImGui::DragFloat2("UV Scale##Distortion", &c.distortionUvScale.x, 0.01f);
                dirty |= ImGui::Checkbox("Flip U##Distortion", &c.distortionUvFlipU);
                ImGui::SameLine();
                dirty |= ImGui::Checkbox("Flip V##Distortion", &c.distortionUvFlipV);

                if (ImGui::Button("Reset UV##Distortion")) {
                    c.distortionUvAutoScroll = false;
                    c.distortionUvScrollSpeed = { 0.0f, 0.0f };
                    c.distortionUvOffset = { 0.0f, 0.0f };
                    c.distortionUvScale  = { 1.0f, 1.0f };
                    c.distortionUvFlipU = false;
                    c.distortionUvFlipV = false;
                    c.distortionStrength = kDefaultDistortionStrength;
                    dirty = true;
                }

                ImGui::Unindent();
            }
        }
        return dirty;
    }

    /// <summary>Primitive：Dissolve（オブジェクト単位のディゾルブ）</summary>
    /// <param name="c">編集する成分</param>
    /// <returns>値を変えたら true</returns>
    bool DrawPrimitiveDissolve(EffectPrimitiveComponent& c) {
        bool dirty = false;
        // ===== Dissolve（オブジェクト単位のディゾルブ） =====
        if (ImGui::CollapsingHeader("Dissolve", ImGuiTreeNodeFlags_DefaultOpen)) {
            dirty |= ImGui::Checkbox("Use Dissolve", &c.useDissolve);

            if (c.useDissolve) {
                ImGui::Indent();

                // --- マスクテクスチャ（Sprite ドラッグ&ドロップ） ---
                ImGui::Text("Mask:");
                const std::string mkcurr = c.dissolveMaskPath.empty() ? "(none)" : c.dissolveMaskPath;
                ImGui::Button(mkcurr.c_str(), ImVec2(-FLT_MIN, 0));
                if (ImGui::BeginDragDropTarget()) {
                    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(SPRITE_DROP_PAYLOAD_TYPE)) {
                        const SpriteDropPayload* p = static_cast<const SpriteDropPayload*>(payload->Data);
                        c.dissolveMaskPath = p->texturePath;
                        dirty = true;
                    }
                    ImGui::EndDragDropTarget();
                }
                ImGui::TextDisabled("drop a Sprite from SceneEditor here");
                if (ImGui::Button("Reset Mask")) {
                    c.dissolveMaskPath.clear();
                    dirty = true;
                }

                ImGui::Separator();

                // --- 出現（In）: コンポーネント出現を 0 秒として、ディゾルブで現れる ---
                dirty |= ImGui::Checkbox("Dissolve In (出現)", &c.dissolveInEnable);
                if (c.dissolveInEnable) {
                    ImGui::Indent();
                    dirty |= ImGui::DragFloat("Start Time##DissolveIn", &c.dissolveInStartTime, 0.01f, 0.0f, 60.0f,
                        "%.2f s (出現から何秒後に現れ始めるか)");
                    dirty |= ImGui::DragFloat("Duration##DissolveIn", &c.dissolveInDuration, 0.01f, 0.0001f, 60.0f,
                        "%.2f s (現れ切るまでの秒数)");
                    ImGui::Unindent();
                }

                ImGui::Separator();

                // --- 消滅（Out）: ディゾルブで消えていく ---
                dirty |= ImGui::Checkbox("Dissolve Out (消滅)", &c.dissolveOutEnable);
                if (c.dissolveOutEnable) {
                    ImGui::Indent();
                    dirty |= ImGui::DragFloat("Start Time##DissolveOut", &c.dissolveOutStartTime, 0.01f, 0.0f, 60.0f,
                        "%.2f s (出現から何秒後に消え始めるか)");
                    dirty |= ImGui::DragFloat("Duration##DissolveOut", &c.dissolveOutDuration, 0.01f, 0.0001f, 60.0f,
                        "%.2f s (消え切るまでの秒数)");
                    ImGui::Unindent();
                }

                ImGui::Separator();

                // --- 進行度カーブ（In/Out 共用。progress→t を再マップ） ---
                if (ImGui::TreeNode("Dissolve Curve (進行度→t)")) {
                    dirty |= DrawCurveEditor("DissolveCurve", c.dissolveCurve);
                    ImGui::TreePop();
                }

                ImGui::Separator();

                // --- アウトライン（燃えるエッジ）: In/Out 共用 ---
                dirty |= ImGui::Checkbox("Edge Outline (アウトライン)", &c.dissolveEdgeEnable);
                if (c.dissolveEdgeEnable) {
                    ImGui::Indent();
                    dirty |= ImGui::ColorEdit4("Edge Color##Dissolve", &c.dissolveEdgeColor.x);
                    dirty |= ImGui::SliderFloat("Edge Width##Dissolve", &c.dissolveEdgeWidth, 0.0f, 0.5f, "%.3f");
                    ImGui::Unindent();
                }

                ImGui::Unindent();
            }
        }
        return dirty;
    }

    /// <summary>Primitive の編集 UI を全部描く</summary>
    /// <param name="c">編集する成分</param>
    /// <returns>値を変えたら true</returns>
    bool DrawPrimitiveInspector(EffectPrimitiveComponent& c) {
        bool dirty = false;
        dirty |= DrawPrimitiveTimeline(c);
        dirty |= DrawPrimitiveGeometry(c);
        dirty |= DrawPrimitiveMaterialAndUv(c);
        dirty |= DrawPrimitiveTextureAndBloom(c);
        dirty |= DrawPrimitiveDistortion(c);
        dirty |= DrawPrimitiveDissolve(c);
        return dirty;
    }

    /// <summary>Particle：グループ名・テクスチャ・位置・時間・発生数・ビルボード・ブレンド</summary>
    /// <param name="c">編集する成分</param>
    /// <returns>値を変えたら true</returns>
    bool DrawParticleBasics(EffectParticleComponent& c) {
        bool dirty = false;
        if (ImGuiInput::InputString<kNameBufferSize>("Group Name", c.gpuParticleGroupName)) {
            dirty = true;
        }
        if (c.gpuParticleGroupName.empty()) {
            ImGui::TextColored(kWarningTextColor, "Group Name が空だと描画されません。任意の名前を入力してください");
        } else {
            ImGui::TextDisabled("(未登録の名前なら下の Texture Path で自動生成)");
        }
        if (ImGuiInput::InputString<kPathBufferSize>("Texture Path", c.texturePath)) {
            dirty = true;
        }
        // テクスチャ D&D（SceneEditor の Sprite をドロップ）。既存グループにもライブ反映される。
        {
            const std::string txcurr = c.texturePath.empty() ? "(default circle)" : c.texturePath;
            ImGui::Button(("Tex: " + txcurr).c_str(), ImVec2(-FLT_MIN, 0));
            if (ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(SPRITE_DROP_PAYLOAD_TYPE)) {
                    const SpriteDropPayload* p = static_cast<const SpriteDropPayload*>(payload->Data);
                    c.texturePath = p->texturePath;
                    dirty = true;
                }
                ImGui::EndDragDropTarget();
            }
            ImGui::TextDisabled("drop a Sprite from SceneEditor here (live反映)");
        }
        dirty |= ImGui::DragFloat3("Offset", &c.offset.x, 0.05f);
        dirty |= ImGui::Combo("Beam Anchor", &c.beamAnchor, kBeamAnchorNames, IM_ARRAYSIZE(kBeamAnchorNames));
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Beam End: Ribbon の Beam の先（ビームの長さだけ前）に付ける。着弾点の光など");
        }
        dirty |= ImGui::DragFloat("Start Time", &c.startTime, 0.01f, 0.0f, 60.0f);
        dirty |= ImGui::DragFloat("Duration",   &c.duration,  0.01f, 0.0f, 60.0f);
        int burst = static_cast<int>(c.burstCount);
        if (ImGui::DragInt("Burst Count", &burst, 1.0f, 0, 1024)) {
            c.burstCount = static_cast<uint32_t>(burst < 0 ? 0 : burst);
            dirty = true;
        }
        int bb = static_cast<int>(c.billboardMode);
        if (ImGui::Combo("Billboard", &bb, kBillboardModeNames, IM_ARRAYSIZE(kBillboardModeNames))) {
            c.billboardMode = static_cast<BillboardMode>(bb);
            dirty = true;
        }
        dirty |= ImGui::Combo("BlendMode", &c.blendMode, kBlendModeNames, IM_ARRAYSIZE(kBlendModeNames));
        dirty |= ImGui::Combo("Time Group", &c.timeGroup, kTimeGroupNames, IM_ARRAYSIZE(kTimeGroupNames));
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("粒子シミュの時間グループ。World=シーンのスローに従う / Effect=必殺技の全停止中でも動く");
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("加算(Add)では黒系の粒子が映らない。黒い煙などは Normal を選ぶ");
        }
        return dirty;
    }

    /// <summary>Particle：Bloom・Rotation・Color</summary>
    /// <param name="c">編集する成分</param>
    /// <returns>値を変えたら true</returns>
    bool DrawParticleLookAndColor(EffectParticleComponent& c) {
        bool dirty = false;
        // ===== Bloom（発光） =====
        dirty |= ImGui::Checkbox("Use Bloom##Particle", &c.useBloom);
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("粒子の見た目 × 強度 を発光として周りにぼかして足す。\nGPU グループ単位の設定（同じグループ名を使う他の成分とも共有）");
        }
        if (c.useBloom) {
            dirty |= ImGui::DragFloat("Bloom Intensity##Particle", &c.bloomIntensity, 0.02f, 0.0f, 20.0f);
        }

        // ===== Rotation（3D姿勢。ビルボード None で有効） =====
        ImGui::SeparatorText("Rotation (3D)");
        if (c.billboardMode != BillboardMode::kNone) {
            ImGui::TextColored(kWarningTextColor, "Billboard を None にすると3D回転が有効（破片タンブル）");
        }
        dirty |= ImGui::Checkbox("Random Rotate On Spawn", &c.randomRotateOnSpawn);
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("出現時に各軸 ±範囲のランダム初期姿勢を粒子ごとに与える");
        }
        if (c.randomRotateOnSpawn) {
            Vector3 randRangeDeg = RadToDeg(c.randomRotateRange);
            if (ImGui::DragFloat3("Random Range (±deg)", &randRangeDeg.x, 1.0f, 0.0f, 180.0f)) {
                c.randomRotateRange = DegToRad(randRangeDeg);
                dirty = true;
            }
        }
        Vector3 rotateSpeedDeg = RadToDeg(c.rotateSpeed);
        if (ImGui::DragFloat3("Rotate Speed (deg/s)", &rotateSpeedDeg.x, 1.0f)) {
            c.rotateSpeed = DegToRad(rotateSpeedDeg);
            dirty = true;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("出ている間、各軸を回し続ける角速度（全粒子共通。0で停止）");
        }

        // ===== Color =====
        ImGui::Separator();
        const char* colorModeNames[] = { "Random", "Fixed" };
        dirty |= ImGui::Combo("Color Mode", &c.colorMode, colorModeNames, IM_ARRAYSIZE(colorModeNames));
        if (c.colorMode == GPUParticleManager::kColorModeFixed) {
            dirty |= ImGui::ColorEdit4("Start Color", &c.startColor.x);
            dirty |= ImGui::ColorEdit4("End Color",   &c.endColor.x);

            // ----- 多色グラデーション（中間キー） -----
            // Start/End は常に両端(0/1)。ここで足すのは「その間に挿入する中間キー」。
            ImGui::Spacing();
            ImGui::TextDisabled("中間キー（Start→End の間に挿入。1個足すと3色グラデ）");
            constexpr size_t kMaxMidKeys = 6; // Start/End と合わせて最大8キー
            int removeIdx = -1;
            for (size_t k = 0; k < c.colorKeys.size(); ++k) {
                ImGui::PushID(static_cast<int>(k));
                ImGui::SetNextItemWidth(kColorKeyLocationWidth);
                dirty |= ImGui::DragFloat("##loc", &c.colorKeys[k].location, 0.005f, 0.0f, 1.0f, "Loc %.2f");
                ImGui::SameLine();
                dirty |= ImGui::ColorEdit4("##col", &c.colorKeys[k].color.x, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaPreviewHalf);
                ImGui::SameLine();
                if (ImGui::SmallButton("X")) {
                    removeIdx = static_cast<int>(k);
                }
                ImGui::PopID();
            }
            if (removeIdx >= 0) { c.colorKeys.erase(c.colorKeys.begin() + removeIdx); dirty = true; }
            if (c.colorKeys.size() < kMaxMidKeys) {
                if (ImGui::Button("+ Add Mid Key")) {
                    EffectColorKey nk;
                    nk.location = 0.5f;
                    nk.color = { (c.startColor.x + c.endColor.x) * 0.5f,
                                 (c.startColor.y + c.endColor.y) * 0.5f,
                                 (c.startColor.z + c.endColor.z) * 0.5f,
                                 (c.startColor.w + c.endColor.w) * 0.5f };
                    c.colorKeys.push_back(nk);
                    dirty = true;
                }
            } else {
                ImGui::TextDisabled("(中間キーは最大 %d 個)", static_cast<int>(kMaxMidKeys));
            }
        } else {
            ImGui::TextDisabled("(Random: 色は GPU 側でランダム生成)");
        }
        // Hue 回転（生存中のシームレス色変化）。Random/Fixed どちらにも乗る。位相を粒子ごとにばらすと虹色ドリフト。
        dirty |= ImGui::Checkbox("Hue Shift", &c.hueShiftEnable);
        if (c.hueShiftEnable) {
            dirty |= ImGui::DragFloat("Hue Speed (rev/s)", &c.hueShiftSpeed, 0.01f, -5.0f, 5.0f, "%.2f");
            dirty |= ImGui::Checkbox("Hue Random Phase (粒子ごとにばらす)", &c.hueShiftRandomPhase);
        }
        return dirty;
    }

    /// <summary>Particle：Scale Range・Emit / Lifetime・Velocity</summary>
    /// <param name="c">編集する成分</param>
    /// <returns>値を変えたら true</returns>
    bool DrawParticleEmission(EffectParticleComponent& c) {
        bool dirty = false;
        // ===== Scale Range =====
        ImGui::Separator();
        dirty |= ImGui::Checkbox("Uniform Scale (W=H)", &c.uniformScale);
        dirty |= ImGui::DragFloat2("Scale Min (W/H)", &c.scaleMin.x, 0.01f, 0.0f, 100.0f);
        dirty |= ImGui::DragFloat2("Scale Max (W/H)", &c.scaleMax.x, 0.01f, 0.0f, 100.0f);
        if (c.uniformScale) {
            ImGui::TextDisabled("(Uniform: Min/Max の X 範囲のみ使われ、W=H に固定)");
        }
        // 寿命に沿ったサイズ倍率（発生サイズ × lerp(Start,End)）
        dirty |= ImGui::DragFloat("Start Scale", &c.startScale, 0.01f, 0.0f, 100.0f);
        dirty |= ImGui::DragFloat("End Scale",   &c.endScale,   0.01f, 0.0f, 100.0f);
        ImGui::TextDisabled("(発生サイズ × 寿命比率で Start→End 倍率。1/1 で変化なし)");

        // ===== Emit / Lifetime =====
        ImGui::Separator();
        const char* shapeNames[] = { "Sphere (球)", "Ring (円周)" };
        dirty |= ImGui::Combo("Emit Shape", &c.emitShape, shapeNames, IM_ARRAYSIZE(shapeNames));
        if (c.emitShape == 1) {
            dirty |= ImGui::DragFloat3("Ring Normal", &c.ringNormal.x, 0.01f);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("リング平面の法線（向き）。例: (0,0,1)=画面に正対 / (0,1,0)=水平");
            }
            dirty |= ImGui::DragFloat("Ring Thickness", &c.ringThickness, 0.005f, 0.0f, 10.0f);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("円周まわりの散らばり（太さ）");
            }
        }
        dirty |= ImGui::DragFloat("Emit Radius", &c.emitRadius, 0.01f, 0.0f, 100.0f);
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("発生位置の散らばり半径（Ring では円の半径）");
        }
        dirty |= ImGui::DragFloat("Particle Life (s)", &c.particleLifeTime, 0.01f, 0.0001f, 60.0f);
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("各粒子の寿命（Effect の totalDuration を超えない範囲でクランプ）");
        }

        // ===== Velocity =====
        ImGui::Separator();
        const char* velModeNames[] = { "Random (全方向)", "Directional (方向固定)", "Radial (放射/外向き)", "Tangential (接線/公転)" };
        dirty |= ImGui::Combo("Velocity Mode", &c.velocityMode, velModeNames, IM_ARRAYSIZE(velModeNames));
        if (c.velocityMode == GPUParticleManager::kVelocityDirectional) {
            dirty |= ImGui::DragFloat3("Velocity Dir", &c.velocityDir.x, 0.01f);
            dirty |= ImGui::DragFloat("Velocity Speed", &c.velocitySpeed, 0.05f, 0.0f, 200.0f);
            dirty |= ImGui::DragFloat("Velocity Jitter", &c.velocityJitter, 0.02f, 0.0f, 50.0f);
        } else if (c.velocityMode == GPUParticleManager::kVelocityRadial) {
            dirty |= ImGui::DragFloat("Velocity Speed (放射)", &c.velocitySpeed, 0.05f, 0.0f, 200.0f);
            dirty |= ImGui::DragFloat("Velocity Jitter", &c.velocityJitter, 0.02f, 0.0f, 50.0f);
            ImGui::TextDisabled("(中心から外向きに噴出。Emit Radius は小さめ推奨)");
        } else if (c.velocityMode == GPUParticleManager::kVelocityTangent) {
            dirty |= ImGui::DragFloat("Velocity Speed (公転)", &c.velocitySpeed, 0.05f, 0.0f, 200.0f);
            dirty |= ImGui::DragFloat("Velocity Jitter", &c.velocityJitter, 0.02f, 0.0f, 50.0f);
            dirty |= ImGui::DragFloat3("Ring Normal (軸)", &c.ringNormal.x, 0.01f);
            ImGui::TextDisabled("(Ring Normal 軸まわりに公転。Emit Shape=Ring と併用で「流れるリング」)");
        } else {
            ImGui::TextDisabled("(Random: 従来の全方向ランダム初速)");
        }
        return dirty;
    }

    /// <summary>Particle：Orbit（周回）と Converge（中心へ収束）</summary>
    /// <param name="c">編集する成分</param>
    /// <returns>値を変えたら true</returns>
    bool DrawParticleMotion(EffectParticleComponent& c) {
        bool dirty = false;
        // ===== Orbit（周回）=====
        ImGui::Separator();
        dirty |= ImGui::Checkbox("Orbit (周回/外に出ない)", &c.orbitEnabled);
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("ON で粒子を中心まわりに回し続ける（初速で飛ばさず一定半径）。\nSpin=帯上を流れる / Tumble=帯自体が回る。両方を粒子が受ける。");
        }
        if (c.orbitEnabled) {
            dirty |= ImGui::DragFloat("Spin Speed (帯上を流れる)", &c.orbitSpinSpeed, 0.05f, -50.0f, 50.0f);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Ring Normal 軸まわりにリング上を流れる速度");
            }
            dirty |= ImGui::DragFloat("Tumble Speed (帯自体の回転)", &c.orbitTumbleSpeed, 0.05f, -50.0f, 50.0f);
            dirty |= ImGui::DragFloat3("Tumble Axis", &c.orbitTumbleAxis.x, 0.01f);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("帯（リング平面）自体を回す軸。Ring Normal と直交させると首を振る");
            }

            dirty |= ImGui::Checkbox("Radius Change (円の収縮/拡大)", &c.orbitRadiusEnable);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("各粒子の寿命に沿って周回半径を 生成時の円 → 最終円 へ変える。\nburst でまとめて出すと円全体が縮む。連続 emit なら内へ吸われる渦になる。");
            }
            if (c.orbitRadiusEnable) {
                // 生成時の円は発生半径そのもの（Emit Radius と同じ値を編集する）
                dirty |= ImGui::DragFloat("Start Radius (生成時の円)", &c.emitRadius, 0.01f, 0.0f, 100.0f);
                dirty |= ImGui::DragFloat("End Radius (最終円)", &c.orbitRadiusEnd, 0.01f, 0.0f, 100.0f);
                dirty |= DrawCurveEditor("OrbitRadiusCurve", c.orbitRadiusCurve);
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("半径変化の進み具合（横=寿命比率0..1 / 縦=生成時の円→最終円 0..1）");
                }
            }
        }

        // ===== Converge（収束：spawn位置→中心。移動をカーブで制御）=====
        ImGui::Separator();
        dirty |= ImGui::Checkbox("Converge (中心へ収束)", &c.convergeEnable);
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("ON で各粒子を spawn 位置からエミッタ中心へ寄せる（初速/Orbit より優先）。\n集まり方は下のカーブで制御（0=spawn, 1=中心）。Emit Shape を球にすると球状から収束。");
        }
        if (c.convergeEnable) {
            dirty |= DrawCurveEditor("ConvergeCurve", c.convergeCurve);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("収束の進み具合（横=寿命比率0..1 / 縦=spawn→中心 0..1）。\n後半で急に寄せる、等の緩急を Scale/Dissolve と同じ感覚で描ける。");
            }
        }
        return dirty;
    }

    /// <summary>Particle：Dissolve（粒子ごとの寿命ディゾルブ）</summary>
    /// <param name="c">編集する成分</param>
    /// <returns>値を変えたら true</returns>
    bool DrawParticleDissolve(EffectParticleComponent& c) {
        bool dirty = false;
        // ===== Dissolve（粒子ごとの寿命ディゾルブ）=====
        ImGui::Separator();
        if (ImGui::CollapsingHeader("Dissolve", ImGuiTreeNodeFlags_DefaultOpen)) {
            dirty |= ImGui::Checkbox("Use Dissolve##Particle", &c.useDissolve);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("各粒子が自分の寿命比率(0..1)に応じて個別に溶ける");
            }

            if (c.useDissolve) {
                ImGui::Indent();

                // --- マスク（Sprite ドラッグ&ドロップ） ---
                ImGui::Text("Mask:");
                const std::string mkcurr = c.dissolveMaskPath.empty() ? "(none)" : c.dissolveMaskPath;
                ImGui::Button(mkcurr.c_str(), ImVec2(-FLT_MIN, 0));
                if (ImGui::BeginDragDropTarget()) {
                    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(SPRITE_DROP_PAYLOAD_TYPE)) {
                        const SpriteDropPayload* p = static_cast<const SpriteDropPayload*>(payload->Data);
                        c.dissolveMaskPath = p->texturePath;
                        dirty = true;
                    }
                    ImGui::EndDragDropTarget();
                }
                ImGui::TextDisabled("drop a Sprite from SceneEditor here");
                if (ImGui::Button("Reset Mask##Particle")) {
                    c.dissolveMaskPath.clear();
                    dirty = true;
                }

                ImGui::Separator();

                // --- 出現（In）: 寿命の最初で材質化 ---
                dirty |= ImGui::Checkbox("Dissolve In (出現)##Particle", &c.dissolveInEnable);
                if (c.dissolveInEnable) {
                    ImGui::Indent();
                    dirty |= ImGui::SliderFloat("In End (寿命比)##Particle", &c.dissolveInEnd, 0.0f, 1.0f, "%.2f");
                    if (ImGui::IsItemHovered()) {
                        ImGui::SetTooltip("寿命のこの比率までに出現完了");
                    }
                    ImGui::Unindent();
                }

                ImGui::Separator();

                // --- 消滅（Out）: 寿命の最後で燃え尽き ---
                dirty |= ImGui::Checkbox("Dissolve Out (消滅)##Particle", &c.dissolveOutEnable);
                if (c.dissolveOutEnable) {
                    ImGui::Indent();
                    dirty |= ImGui::SliderFloat("Out Start (寿命比)##Particle", &c.dissolveOutStart, 0.0f, 1.0f, "%.2f");
                    if (ImGui::IsItemHovered()) {
                        ImGui::SetTooltip("寿命のこの比率から消え始める");
                    }
                    ImGui::Unindent();
                }

                ImGui::Separator();

                // --- アウトライン ---
                dirty |= ImGui::Checkbox("Edge Outline (アウトライン)##Particle", &c.dissolveEdgeEnable);
                if (c.dissolveEdgeEnable) {
                    ImGui::Indent();
                    dirty |= ImGui::ColorEdit4("Edge Color##Particle", &c.dissolveEdgeColor.x);
                    dirty |= ImGui::SliderFloat("Edge Width##Particle", &c.dissolveEdgeWidth, 0.0f, 0.5f, "%.3f");
                    ImGui::Unindent();
                }

                ImGui::Unindent();
            }
        }
        return dirty;
    }

    /// <summary>Particle の編集 UI を全部描く</summary>
    /// <param name="c">編集する成分</param>
    /// <returns>値を変えたら true</returns>
    bool DrawParticleInspector(EffectParticleComponent& c) {
        bool dirty = false;
        dirty |= DrawParticleBasics(c);
        dirty |= DrawParticleLookAndColor(c);
        dirty |= DrawParticleEmission(c);
        dirty |= DrawParticleMotion(c);
        dirty |= DrawParticleDissolve(c);
        return dirty;
    }

    /// <summary>Light の編集 UI を描く</summary>
    /// <param name="c">編集する成分</param>
    /// <returns>値を変えたら true</returns>
    bool DrawLightInspector(EffectLightComponent& c) {
        bool dirty = false;
        int kind = static_cast<int>(c.kind);
        if (ImGui::Combo("Kind", &kind, kEffectLightKindNames, IM_ARRAYSIZE(kEffectLightKindNames))) {
            c.kind = static_cast<EffectLightKind>(kind);
            dirty = true;
        }
        dirty |= ImGui::DragFloat3("Offset", &c.offset.x, 0.05f);
        if (c.kind == EffectLightKind::kSpot) {
            dirty |= ImGui::DragFloat3("Direction", &c.direction.x, 0.01f);
        }
        dirty |= ImGui::DragFloat("Start Time", &c.startTime, 0.01f, 0.0f, 60.0f);
        dirty |= ImGui::DragFloat("Lifetime",   &c.lifetime,  0.01f, 0.0f, 60.0f);
        dirty |= ImGui::ColorEdit4("Color", &c.color.x);
        dirty |= ImGui::DragFloat("Start Intensity", &c.startIntensity, 0.05f, 0.0f, 100.0f);
        dirty |= ImGui::DragFloat("End Intensity",   &c.endIntensity,   0.05f, 0.0f, 100.0f);
        dirty |= ImGui::DragFloat("Range", &c.range, 0.1f, 0.0f, 100.0f);
        if (c.kind == EffectLightKind::kSpot) {
            dirty |= ImGui::DragFloat("Cos Angle",         &c.spotCosAngle,        0.01f, 0.0f, 1.0f);
            dirty |= ImGui::DragFloat("Cos Falloff Start", &c.spotCosFalloffStart, 0.01f, 0.0f, 1.0f);
        }
        return dirty;
    }

    /// <summary>Sound の編集 UI を描く</summary>
    /// <param name="c">編集する成分</param>
    /// <returns>値を変えたら true</returns>
    bool DrawSoundInspector(EffectSoundComponent& c) {
        bool dirty = false;
        if (ImGuiInput::InputString<kNameBufferSize>("Sound Name", c.soundName)) {
            dirty = true;
        }
        ImGui::TextDisabled("(SoundManager::LoadFile() の登録キー)");
        dirty |= ImGui::DragFloat3("Offset", &c.offset.x, 0.05f);
        dirty |= ImGui::DragFloat("Start Time", &c.startTime, 0.01f, 0.0f, 60.0f);
        dirty |= ImGui::DragFloat("Distance Scale", &c.distanceScale, 0.1f, 0.1f, 200.0f);
        dirty |= ImGui::DragFloat("Volume", &c.volume, 0.01f, 0.0f, 4.0f);
        return dirty;
    }

    /// <summary>Ribbon：動き方・時間（Trail / Beam の設定も）</summary>
    /// <param name="c">編集する成分</param>
    /// <returns>値を変えたら true</returns>
    bool DrawRibbonMotion(EffectRibbonComponent& c) {
        bool dirty = false;
        // ===== 動き方・時間 =====
        if (ImGui::CollapsingHeader("Ribbon", ImGuiTreeNodeFlags_DefaultOpen)) {
            dirty |= ImGui::Combo("Mode", &c.mode, kRibbonModeNames, IM_ARRAYSIZE(kRibbonModeNames));
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Trail: 中心が通った所をつなぐ（弾の尾）\nBeam: 中心から前(+Z)へまっすぐ伸びる");
            }
            dirty |= ImGui::DragFloat3("Offset##Ribbon", &c.offset.x, 0.05f);
            dirty |= ImGui::DragFloat("Start Time##Ribbon", &c.startTime, 0.01f, 0.0f, 60.0f);
            dirty |= ImGui::DragFloat("Lifetime##Ribbon", &c.lifetime, 0.01f, 0.0f, 60.0f, "%.2f (0=止められるまで)");
            dirty |= ImGui::Combo("Time Group##Ribbon", &c.timeGroup, kTimeGroupNames, IM_ARRAYSIZE(kTimeGroupNames));
        }

        if (c.mode == EffectRibbonMode::kTrail) {
            if (ImGui::CollapsingHeader("Trail", ImGuiTreeNodeFlags_DefaultOpen)) {
                dirty |= ImGui::DragFloat("Point Lifetime", &c.pointLifetime, 0.005f, 0.001f, 10.0f, "%.3f s");
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("点が残る時間。尾の長さ＝速さ × これ（650m/s で 0.1s なら 65m）");
                }
                dirty |= ImGui::DragFloat("Min Point Distance", &c.minPointDistance, 0.01f, 0.0f, 100.0f, "%.2f m");
                int maxPoints = static_cast<int>(c.maxPoints);
                if (ImGui::DragInt("Max Points", &maxPoints, 0.2f, 2, 512)) {
                    c.maxPoints = static_cast<uint32_t>((std::max)(2, maxPoints));
                    dirty = true;
                }
                ImGui::TextDisabled("(点が足りないと尾が途中で切れる：60fps なら Point Lifetime × 60 以上)");
            }
        } else {
            if (ImGui::CollapsingHeader("Beam", ImGuiTreeNodeFlags_DefaultOpen)) {
                dirty |= ImGui::DragFloat("Length Scale", &c.lengthScale, 0.01f, 0.0f, 10.0f);
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("ゲームから渡す長さに掛ける倍率（芯と外側の光で長さを変える時など）");
                }
                dirty |= ImGui::DragFloat("Default Length", &c.defaultLength, 0.1f, 0.0f, 1000.0f, "%.1f m");
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("長さを渡されていない時の長さ（エディタの Beam Length で上書きできる）");
                }
                int segments = static_cast<int>(c.beamSegments);
                if (ImGui::DragInt("Segments", &segments, 0.2f, 1, 256)) {
                    c.beamSegments = static_cast<uint32_t>((std::max)(1, segments));
                    dirty = true;
                }
                dirty |= ImGui::DragFloat("Extend Time", &c.extendTime, 0.005f, 0.0f, 5.0f, "%.3f s");
                dirty |= ImGui::DragFloat("Release Time", &c.releaseTime, 0.005f, 0.0f, 5.0f, "%.3f s");
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("撃ち終わり（Release / Lifetime 切れ）から細くなって消えるまで");
                }
                ImGui::SeparatorText("Wobble");
                dirty |= ImGui::DragFloat("Amplitude", &c.wobbleAmplitude, 0.005f, 0.0f, 2.0f);
                dirty |= ImGui::DragFloat("Frequency", &c.wobbleFrequency, 0.1f, 0.0f, 200.0f, "%.1f rad/s");
                dirty |= ImGui::DragFloat("Wave Length", &c.wobbleWaveLength, 0.05f, 0.0f, 200.0f, "%.2f m");
                ImGui::SeparatorText("Flare (付け根の広がり)");
                dirty |= ImGui::DragFloat("Flare Length", &c.flareLength, 0.05f, 0.0f, 200.0f, "%.2f m (0=広げない)");
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("根元からこの長さをかけて太さを広げる（付け根の四角い角を消す）");
                }
                dirty |= ImGui::SliderFloat("Flare Start Scale", &c.flareStartScale, 0.0f, 1.0f);
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("根元の太さの倍率（0 なら点から広がる）");
                }
                dirty |= ImGui::DragFloat("Segment Power", &c.segmentPower, 0.01f, 0.1f, 6.0f, "%.2f");
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("区切りの寄せ方。1=等間隔 / 2 以上で根元ほど細かい（付け根の広がりがなめらかになる）");
                }
            }
        }
        return dirty;
    }

    /// <summary>Ribbon：太さ・色</summary>
    /// <param name="c">編集する成分</param>
    /// <returns>値を変えたら true</returns>
    bool DrawRibbonShapeAndColor(EffectRibbonComponent& c) {
        bool dirty = false;
        // ===== 太さ・色 =====
        if (ImGui::CollapsingHeader("Shape / Color", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::TextDisabled(c.mode == EffectRibbonMode::kTrail ? "(Start＝今の位置 / End＝いちばん古い点)" : "(Start＝根元 / End＝先)");
            dirty |= ImGui::DragFloat("Start Width", &c.startWidth, 0.01f, 0.0f, 100.0f);
            dirty |= ImGui::DragFloat("End Width", &c.endWidth, 0.01f, 0.0f, 100.0f);
            if (ImGui::TreeNode("Width Curve (位置→t)")) {
                dirty |= DrawCurveEditor("RibbonWidthCurve", c.widthCurve);
                ImGui::TreePop();
            }
            dirty |= ImGui::ColorEdit4("Start Color", &c.startColor.x, ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_Float);
            dirty |= ImGui::ColorEdit4("End Color", &c.endColor.x, ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_Float);
            ImGui::SeparatorText("Color Keys (中間)");
            int removeIdx = -1;
            for (size_t k = 0; k < c.colorKeys.size(); ++k) {
                ImGui::PushID(static_cast<int>(k));
                ImGui::SetNextItemWidth(kColorKeyLocationWidth);
                dirty |= ImGui::DragFloat("##loc", &c.colorKeys[k].location, 0.005f, 0.0f, 1.0f, "Loc %.2f");
                ImGui::SameLine();
                dirty |= ImGui::ColorEdit4("##col", &c.colorKeys[k].color.x, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaPreviewHalf | ImGuiColorEditFlags_HDR);
                ImGui::SameLine();
                if (ImGui::SmallButton("x")) {
                    removeIdx = static_cast<int>(k);
                }
                ImGui::PopID();
            }
            if (removeIdx >= 0) { c.colorKeys.erase(c.colorKeys.begin() + removeIdx); dirty = true; }
            if (c.colorKeys.size() < kMaxRibbonMidKeys && ImGui::SmallButton("+ Key##Ribbon")) {
                EffectColorKey nk;
                nk.location = 0.5f;
                nk.color = { (c.startColor.x + c.endColor.x) * 0.5f, (c.startColor.y + c.endColor.y) * 0.5f,
                             (c.startColor.z + c.endColor.z) * 0.5f, (c.startColor.w + c.endColor.w) * 0.5f };
                c.colorKeys.push_back(nk);
                dirty = true;
            }
            ImGui::SeparatorText("Cross Section");
            dirty |= ImGui::SliderFloat("Core Whiteness", &c.coreWhiteness, 0.0f, 1.0f);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("帯の中央を白へ寄せる（芯が白く光る）");
            }
            dirty |= ImGui::SliderFloat("Edge Alpha", &c.edgeAlpha, 0.0f, 1.0f);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("縁の不透明さ。0 で縁へ向かって柔らかく消える");
            }
        }
        return dirty;
    }

    /// <summary>Ribbon：材質</summary>
    /// <param name="c">編集する成分</param>
    /// <returns>値を変えたら true</returns>
    bool DrawRibbonMaterial(EffectRibbonComponent& c) {
        bool dirty = false;
        // ===== 材質 =====
        if (ImGui::CollapsingHeader("Material##Ribbon", ImGuiTreeNodeFlags_DefaultOpen)) {
            dirty |= ImGui::Combo("BlendMode##Ribbon", &c.blendMode, kBlendModeNames, IM_ARRAYSIZE(kBlendModeNames));
            ImGui::Text("Texture:");
            ImGui::SameLine();
            const std::string curr = c.texturePath.empty() ? "(default white)" : c.texturePath;
            ImGui::Button(curr.c_str(), ImVec2(-FLT_MIN, 0));
            if (ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(SPRITE_DROP_PAYLOAD_TYPE)) {
                    const SpriteDropPayload* p = static_cast<const SpriteDropPayload*>(payload->Data);
                    c.texturePath = p->texturePath;
                    dirty = true;
                }
                ImGui::EndDragDropTarget();
            }
            if (ImGui::SmallButton("Reset Texture##Ribbon")) { c.texturePath.clear(); dirty = true; }
            dirty |= ImGui::DragFloat("UV Tiles / m", &c.uvTilesPerUnit, 0.005f, 0.0f, 100.0f, "%.3f (0=全長で 0..1)");
            dirty |= ImGui::DragFloat2("UV Scroll Speed", &c.uvScrollSpeed.x, 0.01f);
            dirty |= ImGui::Checkbox("Use Bloom##Ribbon", &c.useBloom);
            if (c.useBloom) {
                dirty |= ImGui::DragFloat("Bloom Intensity##Ribbon", &c.bloomIntensity, 0.02f, 0.0f, 20.0f);
            }
        }
        return dirty;
    }

    /// <summary>Ribbon の編集 UI を全部描く</summary>
    /// <param name="c">編集する成分</param>
    /// <returns>値を変えたら true</returns>
    bool DrawRibbonInspector(EffectRibbonComponent& c) {
        bool dirty = false;
        dirty |= DrawRibbonMotion(c);
        dirty |= DrawRibbonShapeAndColor(c);
        dirty |= DrawRibbonMaterial(c);
        return dirty;
    }
}
#endif

void EffectComponentEditable::OnImGuiInspector() {
#ifdef USE_IMGUI
    if (!owner_) {
        return;
    }
    // editBuffer 上の対応要素を引く（範囲外なら削除済み扱い）
    EffectDef& buf = owner_->GetEditBuffer();
    auto inRange = [](int i, size_t n) { return i >= 0 && i < static_cast<int>(n); };
    bool dirty = false;
    switch (kind_) {
    case Kind::kPrimitive:
        if (!inRange(index_, buf.primitives.size())) {
            ImGui::Text("(removed)");
            return;
        }
        dirty = DrawPrimitiveInspector(buf.primitives[index_]);
        break;
    case Kind::kParticle:
        if (!inRange(index_, buf.particles.size())) {
            ImGui::Text("(removed)");
            return;
        }
        dirty = DrawParticleInspector(buf.particles[index_]);
        break;
    case Kind::kLight:
        if (!inRange(index_, buf.lights.size())) {
            ImGui::Text("(removed)");
            return;
        }
        dirty = DrawLightInspector(buf.lights[index_]);
        break;
    case Kind::kSound:
        if (!inRange(index_, buf.sounds.size())) {
            ImGui::Text("(removed)");
            return;
        }
        dirty = DrawSoundInspector(buf.sounds[index_]);
        break;
    case Kind::kRibbon:
        if (!inRange(index_, buf.ribbons.size())) {
            ImGui::Text("(removed)");
            return;
        }
        dirty = DrawRibbonInspector(buf.ribbons[index_]);
        break;
    }

    if (dirty) {
        owner_->MarkEditBufferDirty();
    }
#endif
}

} // namespace ArcanaEngine
