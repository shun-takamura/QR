#include "EffectEditorWindow.h"
#include "RenderTexture.h"
#include "DirectXCore.h"
#include "SRVManager.h"
#include "LineRenderer.h"
#include "EffectManager.h"
#include "IEditorSelection.h"
#include "EditorDropPayload.h"  // EFFECT_COMP_DROP / EffectComponentDropPayload
#include "PostEffect.h"
#include "FilterEffect/DistortionEffect.h"
#include "Vector3.h"
#include "Vector4.h"
#include "MathUtility.h"
#include "imgui.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ArcanaEngine {

namespace {
    constexpr uint32_t kRtSizeStep = 32;
    constexpr uint32_t kRtMin = 128;
    constexpr uint32_t kRtMax = 2048;
    // エディタのウィンドウの最初の大きさ [px]
    constexpr int kInitialWindowWidth = 640;
    constexpr int kInitialWindowHeight = 480;
    // プレビューのカメラの注視点からの距離 [m]
    constexpr float kPreviewCameraDistance = 10.0f;
    // プレビューのカメラの最初の見下ろし角 [ラジアン]
    constexpr float kPreviewCameraPitch = 0.5f;
    // プレビュー RT の最初の一辺 [px]
    constexpr int kDefaultPreviewRtSize = 512;
    // グリッドの太い線を引く間隔 [本]
    constexpr int kGridMajorInterval = 5;
    // プレビューの背景の色
    constexpr float kPreviewClearColor[4] = { 0.15f, 0.15f, 0.18f, 1.0f };
    // ゆがみ用のターゲットを消す色（RG=0.5 でずれ 0、A=0 で強さ 0）
    constexpr float kDistortionClearColor[4] = { 0.5f, 0.5f, 0.5f, 0.0f };
    // プレビューのカメラ：マウスの移動量 1 ピクセルあたりの回り方・ずらし方、ホイール 1 目盛りあたりの寄り方
    constexpr float kCameraOrbitSpeed = 0.005f;
    constexpr float kCameraPanSpeed   = 0.005f;
    constexpr float kCameraZoomSpeed  = 0.5f;
    // グリッドの線の色（太い線・細い線・X 軸・Z 軸）
    constexpr Vector4 kGridMajorColor = { 0.5f, 0.5f, 0.55f, 1.0f };
    constexpr Vector4 kGridMinorColor = { 0.25f, 0.25f, 0.28f, 1.0f };
    constexpr Vector4 kGridAxisXColor = { 0.8f, 0.3f, 0.3f, 1.0f };
    constexpr Vector4 kGridAxisZColor = { 0.3f, 0.5f, 0.8f, 1.0f };
    // グリッドの原点から片側の本数と、線の間隔 [m]
    constexpr int   kGridHalfCount = 10;
    constexpr float kGridStep      = 1.0f;
    // パレットからビームを足した時の既定（根元から先まで同じ太さ・白い芯・水色）
    constexpr float   kBeamPaletteWidth = 0.5f;
    constexpr float   kBeamPaletteCoreWhiteness = 0.6f;
    constexpr Vector4 kBeamPaletteColor = { 0.4f, 0.8f, 1.0f, 1.0f };
    // 「Override Beam Length」を入れた時のビームの長さ [m]
    constexpr float kDefaultPreviewBeamLength = 30.0f;
    // コンボ・入力欄の幅 [px]
    constexpr float kComboWidth = 160.0f;
    // 未保存の変更があることを示す文字の色
    constexpr ImVec4 kModifiedTextColor = ImVec4(1, 0.7f, 0.2f, 1);
    // シークバーの長さの下限 [秒]（0 割りを防ぐ）
    constexpr float kMinSeekDuration = 0.0001f;
    // シークバーの表示文字列の長さ
    constexpr size_t kSeekLabelBufferSize = 32;
    // グループ名がかぶった時に付ける番号の最初の値（"_2" から）
    constexpr int kFirstDuplicateSuffix = 2;

    /// <summary>プレビュー RT の一辺を 128〜2048 に収め、32 の倍数へ切り捨てる</summary>
    /// <param name="v">表示領域の幅か高さ [px]</param>
    /// <returns>RT の一辺 [px]</returns>
    uint32_t SnapRtSize(float v) {
        if (v < (float)kRtMin) {
            return kRtMin;
        }
        if (v > (float)kRtMax) {
            return kRtMax;
        }
        uint32_t i = static_cast<uint32_t>(v);
        return (i / kRtSizeStep) * kRtSizeStep;
    }
}

EffectEditorWindow::EffectEditorWindow(DirectXCore* dxCore, SRVManager* srvManager, IEditorSelection* selection)
    : IImGuiWindow("EffectEditor"), dxCore_(dxCore), srvManager_(srvManager), selection_(selection) {
    SetInitialSize(ImVec2(kInitialWindowWidth, kInitialWindowHeight));
}

EffectEditorWindow::~EffectEditorWindow() {
    Finalize();
}

void EffectEditorWindow::Initialize() {
    debugCamera_.Initialize();
    debugCamera_.SetAspectRatio(1.0f);
    debugCamera_.SetPivot({ 0.0f, 0.0f, 0.0f });
    debugCamera_.SetDistance(kPreviewCameraDistance);
    debugCamera_.Orbit(0.0f, kPreviewCameraPitch);

    EnsureRenderTextureSize(kDefaultPreviewRtSize, kDefaultPreviewRtSize);

    // 自前 PostEffect はここでは作らない。Initialize() は ImGuiManager::Initialize 段階で
    // 呼ばれ、その時点では TextureManager の SRVManager がまだ未設定。PostEffect 内の
    // DissolveEffect がマスクテクスチャをロードすると CanAllocate() で null 参照クラッシュする。
    // 全システムが揃った後の初回利用時に EnsurePostEffect() で遅延生成する。

    NewEffect();
}

void EffectEditorWindow::EnsurePostEffect() {
    if (postEffect_) {
        return;
    }
    // distortion 合成パス用の RS/PSO を用意する。RunDistortionForPreview は外部 SRV と
    // dxCore 共有深度のみ使い内部 RT は使わないので、サイズはプレビュー既定で十分。
    postEffect_ = std::make_unique<PostEffect>();
    postEffect_->Initialize(dxCore_, srvManager_, kDefaultPreviewRtSize, kDefaultPreviewRtSize);
}

void EffectEditorWindow::Finalize() {
    if (postEffect_) { postEffect_->Finalize(); postEffect_.reset(); }
    if (oldRenderTexture_) { oldRenderTexture_->Finalize(); oldRenderTexture_.reset(); }
    if (renderTexture_)    { renderTexture_->Finalize();    renderTexture_.reset(); }
    if (oldPreviewDistortionRT_) { oldPreviewDistortionRT_->Finalize(); oldPreviewDistortionRT_.reset(); }
    if (previewDistortionRT_)    { previewDistortionRT_->Finalize();    previewDistortionRT_.reset(); }
    if (oldPreviewOutputRT_)     { oldPreviewOutputRT_->Finalize();     oldPreviewOutputRT_.reset(); }
    if (previewOutputRT_)        { previewOutputRT_->Finalize();        previewOutputRT_.reset(); }
    if (oldPreviewBloomRT_)       { oldPreviewBloomRT_->Finalize();       oldPreviewBloomRT_.reset(); }
    if (previewBloomRT_)          { previewBloomRT_->Finalize();          previewBloomRT_.reset(); }
    if (oldPreviewBloomOutputRT_) { oldPreviewBloomOutputRT_->Finalize(); oldPreviewBloomOutputRT_.reset(); }
    if (previewBloomOutputRT_)    { previewBloomOutputRT_->Finalize();    previewBloomOutputRT_.reset(); }
}

void EffectEditorWindow::EnsureRenderTextureSize(uint32_t width, uint32_t height) {
    if (width == rtWidth_ && height == rtHeight_ && renderTexture_) {
        return;
    }

    // 旧 RT を保持して破棄遅延（GPU で参照中の可能性があるため次フレーム冒頭で解放）
    auto swapOut = [](std::unique_ptr<RenderTexture>& live, std::unique_ptr<RenderTexture>& old) {
        if (live) {
            if (old) { old->Finalize(); old.reset(); }
            old = std::move(live);
        }
    };
    swapOut(renderTexture_,        oldRenderTexture_);
    swapOut(previewDistortionRT_,  oldPreviewDistortionRT_);
    swapOut(previewOutputRT_,      oldPreviewOutputRT_);
    swapOut(previewBloomRT_,       oldPreviewBloomRT_);
    swapOut(previewBloomOutputRT_, oldPreviewBloomOutputRT_);

    // メインのプレビュー RT
    renderTexture_ = std::make_unique<RenderTexture>();
    renderTexture_->Initialize(dxCore_, srvManager_, width, height,
        DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, kPreviewClearColor);

    // Distortion 用：RG=0.5（オフセット0）、A=0（強度0）でクリア。SRGB ではなく UNORM。
    previewDistortionRT_ = std::make_unique<RenderTexture>();
    const float distClear[4] = { 0.5f, 0.5f, 0.5f, 0.0f };
    previewDistortionRT_->Initialize(dxCore_, srvManager_, width, height,
        DXGI_FORMAT_R8G8B8A8_UNORM, distClear);

    // 歪み合成後の最終表示用
    previewOutputRT_ = std::make_unique<RenderTexture>();
    const float outClear[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    previewOutputRT_->Initialize(dxCore_, srvManager_, width, height,
        DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, outClear);

    // Bloom 用：発光 RT（0 でクリア）と、ブルーム合成後の最終表示用
    previewBloomRT_ = std::make_unique<RenderTexture>();
    const float bloomClear[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    previewBloomRT_->Initialize(dxCore_, srvManager_, width, height,
        BloomEffect::kFormat, bloomClear);
    previewBloomOutputRT_ = std::make_unique<RenderTexture>();
    previewBloomOutputRT_->Initialize(dxCore_, srvManager_, width, height,
        DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, outClear);

    rtWidth_ = width;
    rtHeight_ = height;

    debugCamera_.SetAspectRatio(static_cast<float>(width) / static_cast<float>(height));
}

void EffectEditorWindow::HandleMouseInput() {
    if (!isHovered_) {
        return;
    }

    ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)) {
        ImVec2 d = io.MouseDelta;
        debugCamera_.Orbit(d.x * kCameraOrbitSpeed, d.y * kCameraOrbitSpeed);
    }
    if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0f)) {
        ImVec2 d = io.MouseDelta;
        debugCamera_.Pan(-d.x * kCameraPanSpeed, d.y * kCameraPanSpeed);
    }
    if (io.MouseWheel != 0.0f) {
        debugCamera_.Zoom(-io.MouseWheel * kCameraZoomSpeed);
    }
}

void EffectEditorWindow::AddGridLines() {
    LineRenderer* lr = LineRenderer::GetInstance();
    if (!lr) {
        return;
    }

    const float extent = kGridHalfCount * kGridStep;

    for (int i = -kGridHalfCount; i <= kGridHalfCount; ++i) {
        float p = i * kGridStep;
        Vector4 c = (i == 0) ? kGridAxisZColor : ((i % kGridMajorInterval == 0) ? kGridMajorColor : kGridMinorColor);
        lr->AddLine({ p, 0.0f, -extent }, { p, 0.0f, extent }, c, LineRenderer::Pass::kPreview);
        c = (i == 0) ? kGridAxisXColor : ((i % kGridMajorInterval == 0) ? kGridMajorColor : kGridMinorColor);
        lr->AddLine({ -extent, 0.0f, p }, { extent, 0.0f, p }, c, LineRenderer::Pass::kPreview);
    }
}

void EffectEditorWindow::Render() {
    if (pendingWidth_ > 0 && pendingHeight_ > 0 &&
        (pendingWidth_ != rtWidth_ || pendingHeight_ != rtHeight_)) {
        EnsureRenderTextureSize(pendingWidth_, pendingHeight_);
    }
    if (oldRenderTexture_) { oldRenderTexture_->Finalize(); oldRenderTexture_.reset(); }
    if (oldPreviewDistortionRT_) { oldPreviewDistortionRT_->Finalize(); oldPreviewDistortionRT_.reset(); }
    if (oldPreviewOutputRT_) { oldPreviewOutputRT_->Finalize(); oldPreviewOutputRT_.reset(); }
    if (oldPreviewBloomRT_) { oldPreviewBloomRT_->Finalize(); oldPreviewBloomRT_.reset(); }
    if (oldPreviewBloomOutputRT_) { oldPreviewBloomOutputRT_->Finalize(); oldPreviewBloomOutputRT_.reset(); }

    if (!renderTexture_ || !isOpen_) {
        return;
    }

    debugCamera_.Update();
    camera_.SetExternalMatrices(
        debugCamera_.GetViewMatrix(),
        debugCamera_.GetProjectionMatrix(),
        debugCamera_.GetTranslate());

    // プレビューはエディタが自前タイムラインで進める（シーンのタイムスケール非依存）。
    // unscaled な実 delta を使い、シーンが停止していても等速で動かす。
    EffectManager* emPrev = EffectManager::GetInstance();
    emPrev->SetPreviewCamera(&camera_);
    // 専用タイムライン：一時停止中は dt=0（カメラ追従や編集反映は効く）、それ以外は実 delta×速度。
    const float realDt = dxCore_->GetDeltaTime();
    const float previewDt = (previewHandle_ != 0 && !previewPaused_) ? realDt * previewSpeed_ : 0.0f;
    // 動き方から位置・向きを決める（止まる設定なら Play Pos のまま）
    UpdatePreviewMotion(previewDt);
    // 編集中 def をライブ反映してから更新（Restart 不要でスライダー操作が即反映される）。
    if (previewHandle_ != 0) {
        emPrev->SyncPreview(editBuffer_, previewPos_);
        emPrev->SetPreviewRotation(previewRotate_);
        emPrev->SetPreviewBeamLength(previewBeamLength_);
    }
    emPrev->UpdatePreview(previewDt);

    auto* commandList = dxCore_->GetCommandList();
    D3D12_CPU_DESCRIPTOR_HANDLE dsv = dxCore_->GetDsvHandle();
    renderTexture_->BeginRender(commandList, &dsv);

    D3D12_VIEWPORT vp{};
    vp.Width = static_cast<float>(rtWidth_);
    vp.Height = static_cast<float>(rtHeight_);
    vp.MinDepth = 0.0f;
    vp.MaxDepth = 1.0f;
    commandList->RSSetViewports(1, &vp);
    D3D12_RECT sc{ 0, 0, static_cast<LONG>(rtWidth_), static_cast<LONG>(rtHeight_) };
    commandList->RSSetScissorRects(1, &sc);

    commandList->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);

    LineRenderer* lr = LineRenderer::GetInstance();
    if (lr) {
        lr->SetCamera(&camera_, LineRenderer::Pass::kPreview);
        AddGridLines();
        lr->Draw(LineRenderer::Pass::kPreview);
    }

    EffectManager::GetInstance()->SetPreviewCamera(&camera_);
    EffectManager::GetInstance()->DrawPreview();

    renderTexture_->EndRender(commandList);

    // ===== Distortion プレビュー合成 =====
    // エディタ自前の PostEffect を使う（Game の設定には依存しない）。
    // 「Distortion」トグルが ON のときだけプレビューに歪みを適用する。
    lastFrameDistortionApplied_ = false;
    // 自前 PostEffect は初回の歪み利用時に遅延生成する（起動時は TextureManager 未準備のため）。
    if (previewDistortion_) {
        EnsurePostEffect();
    }
    PostEffect* postEffect = postEffect_.get();
    const bool distortionOn = previewDistortion_ && postEffect && postEffect->distortion_;

    if (distortionOn && previewDistortionRT_ && previewOutputRT_) {
        // (A) 歪みマップ用 RT に effect primitives の distortion パスを描画
        previewDistortionRT_->BeginRender(commandList);
        commandList->ClearRenderTargetView(previewDistortionRT_->GetRTVHandle(), kDistortionClearColor, 0, nullptr);

        // RTV は previewDistortionRT、DSV は共有（renderTexture_ 描画時の深度を引き継ぐ）
        auto distRtv = previewDistortionRT_->GetRTVHandle();
        commandList->OMSetRenderTargets(1, &distRtv, false, &dsv);
        // viewport / scissor は同サイズなので維持
        srvManager_->PreDraw();

        // プレビュー用 WVP CB はすぐ上の EffectManager::DrawPreview() で更新済み
        EffectManager::GetInstance()->DrawDistortionPassPreview();

        previewDistortionRT_->EndRender(commandList);

        // 合成シェーダーで scene depth を t2 から読むため SRV 状態へ遷移
        dxCore_->TransitionDepthState(commandList, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

        // (B) renderTexture_ + previewDistortionRT_ + depth → previewOutputRT_ に合成
        previewOutputRT_->BeginRender(commandList);
        srvManager_->PreDraw();
        // viewport / scissor も RT サイズに合わせ直す
        commandList->RSSetViewports(1, &vp);
        commandList->RSSetScissorRects(1, &sc);

        postEffect->RunDistortionForPreview(commandList,
            renderTexture_->GetSRVIndex(),
            previewDistortionRT_->GetSRVIndex());

        previewOutputRT_->EndRender(commandList);

        // 次フレーム DSV として使えるよう書き込み状態に戻す
        dxCore_->TransitionDepthState(commandList, D3D12_RESOURCE_STATE_DEPTH_WRITE);

        lastFrameDistortionApplied_ = true;
    }

    // ===== Bloom プレビュー合成 =====
    // 発光させるものが無いフレームは何もしない（表示は歪み合成結果 or 通常 RT のまま）。
    lastFrameBloomApplied_ = false;
    if (previewBloom_ && previewBloomRT_ && previewBloomOutputRT_ &&
        EffectManager::GetInstance()->HasActiveBloomSource(true)) {
        EnsurePostEffect();
        if (BloomEffect* bloom = postEffect_ ? postEffect_->bloom_ : nullptr) {
            // (A) 発光 RT に useBloom なものだけを描く（深度は renderTexture_ 描画時のものでテスト）
            previewBloomRT_->BeginRender(commandList, &dsv);
            srvManager_->PreDraw();
            EffectManager::GetInstance()->DrawBloomPassPreview();
            previewBloomRT_->EndRender(commandList);

            // (B) 縮小＋ぼかし
            bloom->Prepare(commandList, previewBloomRT_->GetSRVIndex(), rtWidth_, rtHeight_);

            // (C) 歪み合成済みならその結果に、そうでなければ通常 RT にブルームを足す
            RenderTexture* src = lastFrameDistortionApplied_ ? previewOutputRT_.get() : renderTexture_.get();
            previewBloomOutputRT_->BeginRender(commandList);
            srvManager_->PreDraw();
            bloom->Composite(commandList, src->GetSRVIndex());
            previewBloomOutputRT_->EndRender(commandList);

            lastFrameBloomApplied_ = true;
        }
    }
}

void EffectEditorWindow::OnDraw() {
#ifdef _DEBUG
    if (!renderTexture_ || !srvManager_) {
        ImGui::Text("RenderTexture not initialized");
        return;
    }

    ProcessPendingRemovals();

    ProcessPendingDuplications();

    DrawDefinitionBar();

    DrawPlaybackControls();

    DrawTimelineSlider();

    ImGui::Separator();

    DrawPreviewViewport();
#endif
}

#ifdef _DEBUG
void EffectEditorWindow::ProcessPendingRemovals() {
    // 前フレームの Inspector で立った削除要求をここで安全に処理
    if (!pendingRemovals_.empty()) {
        // index 大きい順に消す（小さい index から消すと後続のIDがずれる）
        std::sort(pendingRemovals_.begin(), pendingRemovals_.end(),
            [](PendingRemoval a, PendingRemoval b) { return a.index > b.index; });
        for (const auto& r : pendingRemovals_) {
            auto inRange = [](int i, size_t n) { return i >= 0 && i < static_cast<int>(n); };
            switch (r.kind) {
            case EffectComponentEditable::Kind::kPrimitive:
                if (inRange(r.index, editBuffer_.primitives.size())) {
                    editBuffer_.primitives.erase(editBuffer_.primitives.begin() + r.index);
                }
                break;
            case EffectComponentEditable::Kind::kParticle:
                if (inRange(r.index, editBuffer_.particles.size())) {
                    editBuffer_.particles.erase(editBuffer_.particles.begin() + r.index);
                }
                break;
            case EffectComponentEditable::Kind::kLight:
                if (inRange(r.index, editBuffer_.lights.size())) {
                    editBuffer_.lights.erase(editBuffer_.lights.begin() + r.index);
                }
                break;
            case EffectComponentEditable::Kind::kSound:
                if (inRange(r.index, editBuffer_.sounds.size())) {
                    editBuffer_.sounds.erase(editBuffer_.sounds.begin() + r.index);
                }
                break;
            case EffectComponentEditable::Kind::kRibbon:
                if (inRange(r.index, editBuffer_.ribbons.size())) {
                    editBuffer_.ribbons.erase(editBuffer_.ribbons.begin() + r.index);
                }
                break;
            }
        }
        pendingRemovals_.clear();
        editBufferDirty_ = true;
        if (selection_) {
            selection_->SetSelected(nullptr);
        }
        RebuildEditables();
    }
}

void EffectEditorWindow::ProcessPendingDuplications() {
    // 複製要求を安全に処理（末尾に追加）
    if (!pendingDuplications_.empty()) {
        auto inRange = [](int i, size_t n) { return i >= 0 && i < static_cast<int>(n); };
        for (const auto& r : pendingDuplications_) {
            switch (r.kind) {
            case EffectComponentEditable::Kind::kPrimitive:
                if (inRange(r.index, editBuffer_.primitives.size())) {
                    editBuffer_.primitives.push_back(editBuffer_.primitives[r.index]);
                }
                break;
            case EffectComponentEditable::Kind::kParticle:
                if (inRange(r.index, editBuffer_.particles.size())) {
                    EffectParticleComponent copy = editBuffer_.particles[r.index];
                    // 同じグループ名だと 1フレーム1バーストで衝突し片方しか出ないので、
                    // 複製側のグループ名をユニーク化する（別グループ＝両方バーストされる）。
                    if (!copy.gpuParticleGroupName.empty()) {
                        const std::string base = copy.gpuParticleGroupName;
                        auto used = [&](const std::string& n) {
                            for (const auto& p : editBuffer_.particles)
                                if (p.gpuParticleGroupName == n) {
                                    return true;
                                }
                            return false;
                        };
                        std::string candidate = base;
                        for (int n = kFirstDuplicateSuffix; used(candidate); ++n) {
                            candidate = base + "_" + std::to_string(n);
                        }
                        copy.gpuParticleGroupName = candidate;
                    }
                    editBuffer_.particles.push_back(copy);
                }
                break;
            case EffectComponentEditable::Kind::kLight:
                if (inRange(r.index, editBuffer_.lights.size())) {
                    editBuffer_.lights.push_back(editBuffer_.lights[r.index]);
                }
                break;
            case EffectComponentEditable::Kind::kSound:
                if (inRange(r.index, editBuffer_.sounds.size())) {
                    editBuffer_.sounds.push_back(editBuffer_.sounds[r.index]);
                }
                break;
            case EffectComponentEditable::Kind::kRibbon:
                if (inRange(r.index, editBuffer_.ribbons.size())) {
                    editBuffer_.ribbons.push_back(editBuffer_.ribbons[r.index]);
                }
                break;
            }
        }
        pendingDuplications_.clear();
        editBufferDirty_ = true;
        RebuildEditables();
    }
}

void EffectEditorWindow::DrawDefinitionBar() {
    EffectManager* em = EffectManager::GetInstance();

    // ============ 上部：定義選択 + Save + Play ============
    auto defs = em->ListDefNames();
    if (selectedEffect_.empty() && !defs.empty()) {
        selectedEffect_ = defs.front();
        LoadIntoBuffer(selectedEffect_);
    }

    if (ImGui::BeginCombo("Effect", selectedEffect_.c_str())) {
        for (const auto& name : defs) {
            bool sel = (name == selectedEffect_);
            if (ImGui::Selectable(name.c_str(), sel)) {
                selectedEffect_ = name;
                LoadIntoBuffer(name);
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("New")) {
        NewEffect();
    }

    // 既存エフェクトのコンポーネントを「現在の編集」に追加（マージ）。
    // 例：Hit_Small 編集中に Aura のコンポーネント一式を取り込む。
    {
        static std::string sMergeSel;
        if ((sMergeSel.empty() || std::find(defs.begin(), defs.end(), sMergeSel) == defs.end()) && !defs.empty()) {
            sMergeSel = defs.front();
        }
        ImGui::SetNextItemWidth(kComboWidth);
        if (ImGui::BeginCombo("##mergeSrc", sMergeSel.c_str())) {
            for (const auto& name : defs) {
                if (ImGui::Selectable(name.c_str(), name == sMergeSel)) {
                    sMergeSel = name;
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Merge")) {
            if (const EffectDef* src = em->FindDef(sMergeSel)) {
                for (const auto& c : src->primitives) editBuffer_.primitives.push_back(c);
                for (const auto& c : src->particles)  editBuffer_.particles.push_back(c);
                for (const auto& c : src->lights)     editBuffer_.lights.push_back(c);
                for (const auto& c : src->sounds)     editBuffer_.sounds.push_back(c);
                for (const auto& c : src->ribbons)    editBuffer_.ribbons.push_back(c);
                editBufferDirty_ = true;
            }
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("選択したエフェクトのコンポーネント一式を現在の編集に追加（マージ）");
        }
    }

    ImGui::InputText("Name", editNameInput_, IM_ARRAYSIZE(editNameInput_));
    if (ImGui::Button("Save")) {
        SaveCurrent();
    }
    ImGui::SameLine();
    if (editBufferDirty_) {
        ImGui::TextColored(kModifiedTextColor, "(modified)");
    }

    ImGui::DragFloat("Total Duration", &editBuffer_.totalDuration, 0.05f, 0.0f, 60.0f);
    if (ImGui::Checkbox("Loop", &editBuffer_.loop)) {
        editBufferDirty_ = true;
    }
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("ON にすると Total Duration 経過後に最初から再生し直す。\n"
                          "弾丸の trail のように寿命を外から制御したい場合は\n"
                          "EffectManager::Stop(handle) で停止する。");
    }
}

void EffectEditorWindow::DrawPlaybackControls() {
    EffectManager* em = EffectManager::GetInstance();
    ImGui::Separator();
    ImGui::DragFloat3("Play Pos", playPos_, 0.1f);
    if (ImGui::Button("Play")) {
        // プレビューが無ければ生成、あれば頭から。以後は毎フレーム SyncPreview でライブ反映されるので
        // 編集のたびに押し直す必要はない（Restart 不要）。
        if (previewHandle_ == 0 || !em->GetInstanceByHandle(previewHandle_)) {
            previewMotionTravel_ = 0.0f;
            UpdatePreviewMotion(0.0f);
            previewHandle_ = em->PlayPreview(editBuffer_, previewPos_);
        } else {
            previewMotionTravel_ = 0.0f;
            em->RewindPreview();
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Restart")) {
        // t=0 へ巻き戻し（破棄せず同じインスタンスを再生し直す）
        previewMotionTravel_ = 0.0f;
        em->RewindPreview();
    }
    ImGui::SameLine();
    if (ImGui::Button("Stop")) { em->StopAllPreview(); previewHandle_ = 0; previewPaused_ = false; }
    ImGui::SameLine();
    ImGui::Checkbox("Pause", &previewPaused_);
    ImGui::SameLine();
    {
        bool loopPrev = em->GetPreviewLoop();
        if (ImGui::Checkbox("Loop preview", &loopPrev)) {
            em->SetPreviewLoop(loopPrev);
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("ON: 寿命を終えても自動的に頭から再生し続ける（編集中の常時プレビュー）。\n"
                              "OFF: 1回再生して終了。");
        }
    }

    // 再生速度
    ImGui::SetNextItemWidth(kComboWidth);
    ImGui::DragFloat("Speed", &previewSpeed_, 0.01f, 0.0f, 4.0f, "%.2fx");
    if (previewSpeed_ < 0.0f) {
        previewSpeed_ = 0.0f;
    }

    // 動かす（弾の尾・ビームの確認）
    DrawPreviewMotionUI();

    // 歪みプレビュー（自前 PostEffect を使うので Game の設定とは独立）
    ImGui::Checkbox("Distortion", &previewDistortion_);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("ON: distortion コンポーネントの歪みをプレビューに合成する。\n"
                          "エディタ自前の PostEffect を使うため、シーンの PostEffect 設定には影響されない。");
    }
    if (previewDistortion_ && postEffect_ && postEffect_->distortion_) {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(kComboWidth);
        float strength = postEffect_->distortion_->GetStrength();
        if (ImGui::DragFloat("Strength", &strength, 0.005f, 0.0f, 2.0f, "%.3f")) {
            postEffect_->distortion_->SetStrength(strength);
        }
    }

    // ブルームプレビュー（自前 PostEffect の Bloom を使う）
    ImGui::Checkbox("Bloom", &previewBloom_);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("ON: Use Bloom にしたコンポーネントの発光をプレビューに合成する。\n"
                          "下の Intensity はプレビュー専用（シーンの強さは PostEffect ウィンドウで調整）。");
    }
    if (previewBloom_ && postEffect_ && postEffect_->bloom_) {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(kComboWidth);
        float intensity = postEffect_->bloom_->GetIntensity();
        if (ImGui::DragFloat("Intensity##PreviewBloom", &intensity, 0.01f, 0.0f, 4.0f, "%.2f")) {
            postEffect_->bloom_->SetIntensity(intensity);
        }
    }
}

void EffectEditorWindow::DrawTimelineSlider() {
    EffectManager* em = EffectManager::GetInstance();
    // Timeline：シーク可能なスライダー。ドラッグ中は SeekPreview で t=0 から早送り再シミュレート。
    // 非ドラッグ時はスライダー値を現在の経過時間に追従させ、再生位置を表示する。
    // シーン内の他エフェクトのタイムラインを拾わないよう、ハンドル指定で取得する。
    {
        EffectInstance* inst = (previewHandle_ != 0) ? em->GetInstanceByHandle(previewHandle_) : nullptr;
        if (!inst) { // 再生終了で無効化
            previewHandle_ = 0;
        }
        float elapsed = inst ? inst->GetElapsedTime() : 0.0f;
        float total   = inst ? inst->GetTotalDuration() : editBuffer_.totalDuration;
        if (total < kMinSeekDuration) {
            total = kMinSeekDuration;
        }

        float seekT = std::clamp(elapsed, 0.0f, total);
        char fmt[kSeekLabelBufferSize];
        std::snprintf(fmt, sizeof(fmt), "%.2f / %.2f s", seekT, total);
        if (ImGui::SliderFloat("Seek", &seekT, 0.0f, total, fmt)) {
            if (inst) {
                em->SeekPreview(std::clamp(seekT, 0.0f, total));
            }
        }
    }
}

void EffectEditorWindow::DrawPreviewViewport() {
    // ============ Viewport（残り領域いっぱい） ============
    ImVec2 avail = ImGui::GetContentRegionAvail();
    uint32_t newW = SnapRtSize(avail.x);
    uint32_t newH = SnapRtSize(avail.y);
    if (newW > 0 && newH > 0) {
        pendingWidth_ = newW;
        pendingHeight_ = newH;
    }

    // ブルーム合成済み → 歪み合成済み → 通常 RT の順に、最後まで処理した RT を表示
    RenderTexture* showRT = renderTexture_.get();
    if (lastFrameBloomApplied_ && previewBloomOutputRT_) {
        showRT = previewBloomOutputRT_.get();
    } else if (lastFrameDistortionApplied_ && previewOutputRT_) {
        showRT = previewOutputRT_.get();
    }
    uint32_t srvIndex = showRT->GetSRVIndex();
    D3D12_GPU_DESCRIPTOR_HANDLE gpuHandle = srvManager_->GetGPUDescriptorHandle(srvIndex);

    float texW = (float)renderTexture_->GetWidth();
    float texH = (float)renderTexture_->GetHeight();
    float texAspect = texW / texH;
    float winAspect = (avail.y > 0) ? avail.x / avail.y : 1.0f;
    ImVec2 imgSize;
    if (winAspect > texAspect) {
        imgSize.y = avail.y;
        imgSize.x = avail.y * texAspect;
    } else {
        imgSize.x = avail.x;
        imgSize.y = avail.x / texAspect;
    }

    imageScreenPos_ = ImGui::GetCursorScreenPos();
    imageScreenSize_ = imgSize;

    ImGui::Image((ImTextureID)gpuHandle.ptr, imgSize, ImVec2(0,0), ImVec2(1,1));
    isHovered_ = ImGui::IsItemHovered();

    // ===== Drop: Effect Component =====
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(EFFECT_COMP_DROP_PAYLOAD_TYPE)) {
            const EffectComponentDropPayload* p = static_cast<const EffectComponentDropPayload*>(payload->Data);
            AddComponent(static_cast<EffectComponentEditable::Kind>(p->kind), p->meshType);
        }
        ImGui::EndDragDropTarget();
    }

    HandleMouseInput();

    ImGui::TextDisabled("L-Drag: Orbit  /  M-Drag: Pan  /  Wheel: Zoom");
}
#endif

//==========================================================
// Editor logic
//==========================================================

void EffectEditorWindow::LoadIntoBuffer(const std::string& defName) {
    const EffectDef* src = EffectManager::GetInstance()->FindDef(defName);
    if (!src) {
        NewEffect();
        return;
    }
    editBuffer_ = *src;
    editBufferDirty_ = false;
    std::snprintf(editNameInput_, sizeof(editNameInput_), "%s", editBuffer_.name.c_str());
    RebuildEditables();
}

void EffectEditorWindow::NewEffect() {
    editBuffer_ = EffectDef{};
    editBuffer_.name = "Untitled";
    editBuffer_.totalDuration = 1.0f;
    editBufferDirty_ = true;
    std::snprintf(editNameInput_, sizeof(editNameInput_), "%s", editBuffer_.name.c_str());
    RebuildEditables();
}

void EffectEditorWindow::SaveCurrent() {
    editBuffer_.name = editNameInput_;
    // 編集元と同じ名前なら上書き保存。そうでなければ衝突時にサフィックス。
    const bool allowOverwrite = (editBuffer_.name == selectedEffect_);
    std::string finalName = EffectManager::GetInstance()->SaveDef(editBuffer_, allowOverwrite);
    if (!finalName.empty()) {
        editBuffer_.name = finalName;
        std::snprintf(editNameInput_, sizeof(editNameInput_), "%s", finalName.c_str());
        selectedEffect_ = finalName;
        editBufferDirty_ = false;
    }
}

void EffectEditorWindow::AddComponent(EffectComponentEditable::Kind kind, int meshType) {
    switch (kind) {
    case EffectComponentEditable::Kind::kPrimitive: {
        EffectPrimitiveComponent c{};
        c.meshType = meshType; // 置いた瞬間に形状確定
        editBuffer_.primitives.push_back(c);
        break;
    }
    case EffectComponentEditable::Kind::kParticle:  editBuffer_.particles.push_back({});  break;
    case EffectComponentEditable::Kind::kLight:     editBuffer_.lights.push_back({});     break;
    case EffectComponentEditable::Kind::kSound:     editBuffer_.sounds.push_back({});     break;
    case EffectComponentEditable::Kind::kRibbon: {
        // パレットは meshType に動き方（EffectRibbonMode）を載せる
        EffectRibbonComponent c{};
        c.mode = (meshType == EffectRibbonMode::kBeam) ? EffectRibbonMode::kBeam : EffectRibbonMode::kTrail;
        if (c.mode == EffectRibbonMode::kBeam) {
            // ビームの既定：根元から先まで同じ太さ、白い芯
            c.startWidth = kBeamPaletteWidth;
            c.endWidth = kBeamPaletteWidth;
            c.coreWhiteness = kBeamPaletteCoreWhiteness;
            c.startColor = kBeamPaletteColor;
            c.endColor = kBeamPaletteColor;
        }
        editBuffer_.ribbons.push_back(c);
        break;
    }
    }
    editBufferDirty_ = true;
    RebuildEditables();
}

void EffectEditorWindow::RemoveComponent(EffectComponentEditable::Kind kind, int index) {
    // 即時に erase + RebuildEditables を呼ぶと、現在 OnImGuiInspector 中の
    // EffectComponentEditable 自身が削除されて use-after-free になる。
    // 次の OnDraw 冒頭で安全に処理するため pending キューへ。
    // 同フレームで重複してクリックされた場合の二重登録を弾く
    for (const auto& r : pendingRemovals_) {
        if (r.kind == kind && r.index == index) {
            return;
        }
    }
    pendingRemovals_.push_back({ kind, index });
}

void EffectEditorWindow::DuplicateComponent(EffectComponentEditable::Kind kind, int index) {
    for (const auto& r : pendingDuplications_) {
        if (r.kind == kind && r.index == index) {
            return;
        }
    }
    pendingDuplications_.push_back({ kind, index });
}

void EffectEditorWindow::RebuildEditables() {
    // 選択中の Editable があれば、その kind+index を覚えておいて再構築後に対応する Editable を再選択
    EffectComponentEditable::Kind selKind = EffectComponentEditable::Kind::kPrimitive;
    int selIndex = -1;
    if (selection_) {
        if (auto* sel = dynamic_cast<EffectComponentEditable*>(selection_->GetSelected())) {
            selKind = sel->GetKind();
            selIndex = sel->GetIndex();
        }
    }

    editables_.clear();
    for (int i = 0; i < static_cast<int>(editBuffer_.primitives.size()); ++i) {
        editables_.push_back(std::make_unique<EffectComponentEditable>(this, EffectComponentEditable::Kind::kPrimitive, i));
    }
    for (int i = 0; i < static_cast<int>(editBuffer_.particles.size()); ++i) {
        editables_.push_back(std::make_unique<EffectComponentEditable>(this, EffectComponentEditable::Kind::kParticle, i));
    }
    for (int i = 0; i < static_cast<int>(editBuffer_.lights.size()); ++i) {
        editables_.push_back(std::make_unique<EffectComponentEditable>(this, EffectComponentEditable::Kind::kLight, i));
    }
    for (int i = 0; i < static_cast<int>(editBuffer_.sounds.size()); ++i) {
        editables_.push_back(std::make_unique<EffectComponentEditable>(this, EffectComponentEditable::Kind::kSound, i));
    }
    for (int i = 0; i < static_cast<int>(editBuffer_.ribbons.size()); ++i) {
        editables_.push_back(std::make_unique<EffectComponentEditable>(this, EffectComponentEditable::Kind::kRibbon, i));
    }

    // 選択復元
    if (selection_) {
        selection_->SetSelected(nullptr);
        if (selIndex >= 0) {
            for (auto& e : editables_) {
                if (e->GetKind() == selKind && e->GetIndex() == selIndex) {
                    selection_->SetSelected(e.get());
                    break;
                }
            }
        }
    }
}

//==========================================================
// プレビューで動かす（弾の尾・ビームの確認）
//==========================================================

namespace {
    // プレビューの動き方（previewMotion_ の値）
    enum PreviewMotion : int {
        kPreviewMotionNone,
        kPreviewMotionLine,
        kPreviewMotionCircle,
    };
    const char* kPreviewMotionNames[] = { "None (止まる)", "Line (直線・撃ち直し)", "Circle (円)" };
    // 円の半径・直線の距離の下限 [m]（0 割りを防ぐ）
    constexpr float kMinPreviewMotionRange = 0.01f;
    // 速さの上限 [m/s]（入力の目安。弾速 650 も入る）
    constexpr float kMaxPreviewMotionSpeed = 2000.0f;
}

void EffectEditorWindow::UpdatePreviewMotion(float dt) {
    const Vector3 base{ playPos_[0], playPos_[1], playPos_[2] };
    const float yaw = DegToRad(previewMotionYawDeg_);
    const float pitch = DegToRad(previewMotionPitchDeg_);
    // 向き（DirectionToEuler と同じ：ピッチ→ヨー。+Z が前）
    const Vector3 forward{ std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch) };
    const float range = (std::max)(kMinPreviewMotionRange, previewMotionRange_);

    switch (previewMotion_) {
    case kPreviewMotionLine: {
        previewMotionTravel_ += previewMotionSpeed_ * dt;
        if (previewMotionTravel_ >= range) {
            // 範囲まで進んだら、始めの所から撃ち直す（新しい弾として尾を作り直す）
            previewMotionTravel_ = 0.0f;
            if (previewHandle_ != 0) {
                EffectManager::GetInstance()->RewindPreview();
            }
        }
        previewPos_ = { base.x + forward.x * previewMotionTravel_,
                        base.y + forward.y * previewMotionTravel_,
                        base.z + forward.z * previewMotionTravel_ };
        previewRotate_ = { pitch, yaw, 0.0f };
        break;
    }
    case kPreviewMotionCircle: {
        // previewMotionTravel_ は角度。速さ [m/s] ÷ 半径 で角速度
        previewMotionTravel_ += previewMotionSpeed_ / range * dt;
        if (previewMotionTravel_ > kTwoPi) {
            previewMotionTravel_ -= kTwoPi;
        }
        const float a = previewMotionTravel_;
        previewPos_ = { base.x + std::cos(a) * range, base.y, base.z + std::sin(a) * range };
        // 進む向き（円の接線）へ向ける
        previewRotate_ = { 0.0f, std::atan2(-std::sin(a), std::cos(a)), 0.0f };
        break;
    }
    default:
        previewPos_ = base;
        previewRotate_ = { pitch, yaw, 0.0f };
        break;
    }
}

void EffectEditorWindow::DrawPreviewMotionUI() {
#ifdef _DEBUG
    if (!ImGui::CollapsingHeader("Preview Motion / Beam")) {
        return;
    }
    ImGui::SetNextItemWidth(kComboWidth);
    if (ImGui::Combo("Motion", &previewMotion_, kPreviewMotionNames, IM_ARRAYSIZE(kPreviewMotionNames))) {
        previewMotionTravel_ = 0.0f;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("プレビューのエフェクトを動かす（Ribbon の Trail＝弾の尾の確認用）。\n"
                          "Line: 向きへ Range まで進んだら Play Pos から撃ち直す / Circle: Play Pos のまわりを回る");
    }
    if (previewMotion_ != kPreviewMotionNone) {
        ImGui::SetNextItemWidth(kComboWidth);
        ImGui::DragFloat("Motion Speed", &previewMotionSpeed_, 0.5f, 0.0f, kMaxPreviewMotionSpeed, "%.1f m/s");
        ImGui::SetNextItemWidth(kComboWidth);
        ImGui::DragFloat(previewMotion_ == kPreviewMotionLine ? "Range" : "Radius", &previewMotionRange_, 0.1f,
                         kMinPreviewMotionRange, 2000.0f, "%.1f m");
    }
    if (previewMotion_ != kPreviewMotionCircle) {
        ImGui::SetNextItemWidth(kComboWidth);
        ImGui::DragFloat("Yaw (deg)", &previewMotionYawDeg_, 1.0f, -180.0f, 180.0f);
        ImGui::SetNextItemWidth(kComboWidth);
        ImGui::DragFloat("Pitch (deg)", &previewMotionPitchDeg_, 1.0f, -89.0f, 89.0f);
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("エフェクトの向き（直線の進む向き・ビームの向き。0/0 で +Z）");
        }
    }
    bool useBeamLength = previewBeamLength_ >= 0.0f;
    if (ImGui::Checkbox("Override Beam Length", &useBeamLength)) {
        previewBeamLength_ = useBeamLength ? kDefaultPreviewBeamLength : -1.0f;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("ゲームから渡すビームの長さの代わり（OFF なら Ribbon の Default Length）");
    }
    if (useBeamLength) {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(kComboWidth);
        ImGui::DragFloat("Beam Length", &previewBeamLength_, 0.1f, 0.0f, 2000.0f, "%.1f m");
        if (previewBeamLength_ < 0.0f) {
            previewBeamLength_ = 0.0f;
        }
    }
#endif
}

} // namespace ArcanaEngine
