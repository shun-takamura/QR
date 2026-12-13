#include "DirectXCore.h"
#include "SRVManager.h"
#include "ArcProfileMacros.h"
#include "SessionLogger.h"
#include "ConvertString.h"

#include <cassert>
#include <algorithm>
#include <cstring>
#include <cstdlib>
#include <dxgidebug.h>
#include <iostream>
#include <fstream>
#include <filesystem>
#include <format>
#include <system_error>
#include <vector>

namespace ArcanaEngine {

using Microsoft::WRL::ComPtr;

void DirectXCore::Initialize(WindowsApplication* winApp) {

    assert(winApp != nullptr);
    winApp_ = winApp;

    // システムタイマーの分解能を上げる
    timeBeginPeriod(1); 

    // ウィンドウサイズ取得（初期サイズはゲーム解像度と一致）
    int32_t width = winApp_->GetClientWidth();
    int32_t height = winApp_->GetClientHeight();
    swapChainWidth_ = width;
    swapChainHeight_ = height;
    HWND hwnd = winApp_->GetHwnd();  // ここでハンドル取得

    // 1. DXGIファクトリの生成
    CreateFactory();

    // 2. デバイス生成
    CreateDevice();

    // 3. コマンド系オブジェクト生成
    CreateCommandObjects();

    // 4. スワップチェイン生成
    CreateSwapChain(hwnd, width, height);

    // 5. RTV / DSV の作成（深度は描画解像度。ウィンドウの大きさとは別）
    CreateRenderTargets();
    CreateDepthStencilView(renderWidth_, renderHeight_);

    // 6. フェンスとイベント生成
    CreateFenceObjects();

    // FPS固定初期化
    InitializeFixFPS();

    // dxcCompilerを初期化
    HRESULT hr = DxcCreateInstance(CLSID_DxcUtils, IID_PPV_ARGS(&dxcUtils_));
    assert(SUCCEEDED(hr));
    hr = DxcCreateInstance(CLSID_DxcCompiler, IID_PPV_ARGS(&dxcCompiler_));
    assert(SUCCEEDED(hr));

    // 現時点でincludeはしないがincludeに対応するための設定を行う
    hr = dxcUtils_->CreateDefaultIncludeHandler(&includeHandler_);
    assert(SUCCEEDED(hr));

    // ArcanaProfiler GPU 計測の初期化（タイムスタンプクエリヒープ + readback）
    ARC_PROFILE_GPU_INIT(device_.Get(), commandQueue_.Get());
}

void DirectXCore::BeginDraw() {
    // 描画準備（クリアなどはここで）
    // バックバッファのインデックス取得
    frameIndex_ = swapChain_->GetCurrentBackBufferIndex();

    // バリア（Present → RenderTarget）
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    barrier.Transition.pResource = backBuffers_[frameIndex_].Get();
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    commandList_->ResourceBarrier(1, &barrier);

    // RTV/DSV 設定
    D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle =
        rtvHeap_->GetCPUDescriptorHandleForHeapStart();
    rtvHandle.ptr += frameIndex_ * rtvDescriptorSize_;

    D3D12_CPU_DESCRIPTOR_HANDLE dsvHandle =
        dsvHeap_->GetCPUDescriptorHandleForHeapStart();

    commandList_->OMSetRenderTargets(1, &rtvHandle, false, nullptr);

    // 16:9 の枠の外は黒帯になるので、毎フレーム黒で消してから枠の中に描く
    const float black[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    commandList_->ClearRenderTargetView(rtvHandle, black, 0, nullptr);
    SetOutputViewport(commandList_.Get());
}

void DirectXCore::ClearDepthBuffer()
{
    D3D12_CPU_DESCRIPTOR_HANDLE dsvHandle = dsvHeap_->GetCPUDescriptorHandleForHeapStart();
    // ステンシルは切断（Shatterline）の切り口の印に使う（0 から始める）
    commandList_->ClearDepthStencilView(dsvHandle, D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL, 1.0f, 0, 0, nullptr);
}

void DirectXCore::ClearRenderTarget(const float clearColor[4])
{
    D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle =
        rtvHeap_->GetCPUDescriptorHandleForHeapStart();
    rtvHandle.ptr += frameIndex_ * rtvDescriptorSize_;

    D3D12_CPU_DESCRIPTOR_HANDLE dsvHandle =
        dsvHeap_->GetCPUDescriptorHandleForHeapStart();

    // BeginDraw は DSV を外した状態でバインドするので、深度を使うならここで張り直す
    commandList_->OMSetRenderTargets(1, &rtvHandle, false, &dsvHandle);

    commandList_->ClearRenderTargetView(rtvHandle, clearColor, 0, nullptr);
    // ステンシルは切断（Shatterline）の切り口の印に使う（0 から始める）
    commandList_->ClearDepthStencilView(dsvHandle, D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL, 1.0f, 0, 0, nullptr);
}

void DirectXCore::EndDraw() {
    HRESULT hr;

    // バリア（RenderTarget → Present）
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    barrier.Transition.pResource = backBuffers_[frameIndex_].Get();
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
    commandList_->ResourceBarrier(1, &barrier);

    // ArcanaProfiler GPU タイムスタンプを readback バッファへ解決（Close 直前）
    ARC_PROFILE_GPU_RESOLVE(commandList_.Get());

    // コマンドリストを閉じる
    hr = commandList_->Close();
    assert(SUCCEEDED(hr));

    // 実行
    ID3D12CommandList* commandLists[] = { commandList_.Get() };
    commandQueue_->ExecuteCommandLists(1, commandLists);

    // Present と GPU 完了待ち（VSync 待ちを含む）は CPU が遊んで待つ時間。
    // ここを別スコープに切り出し、Framework::Draw の「本当のCPU作業」と区別する。
    {
        ARC_PROFILE_SCOPE("GpuWait/Present");

        // 画面に表示
        swapChain_->Present(1, 0);

        // フェンス処理
        ++fenceValue_;
        commandQueue_->Signal(fence_.Get(), fenceValue_);
        if (fence_->GetCompletedValue() < fenceValue_) {
            fence_->SetEventOnCompletion(fenceValue_, fenceEvent_);
            WaitForSingleObject(fenceEvent_, INFINITE);
        }
    }

    // ArcanaProfiler GPU 完了後にタイムスタンプを読んで Profiler へ反映
    ARC_PROFILE_GPU_READBACK();

    // 次フレーム準備
    hr = commandAllocator_->Reset();
    assert(SUCCEEDED(hr));
    hr = commandList_->Reset(commandAllocator_.Get(), nullptr);
    assert(SUCCEEDED(hr));

    // 60fps固定処理
    UpdateFixFPS();
}

void DirectXCore::Finalize() {
    // GPU 計測のクエリヒープ等を、デバイスより先に解放する（Initialize の ARC_PROFILE_GPU_INIT と対）
    ARC_PROFILE_GPU_FINALIZE();
    if (fenceEvent_) {
        CloseHandle(fenceEvent_);
        fenceEvent_ = nullptr;
    }
}

void DirectXCore::RestoreSwapchainRenderTarget(ID3D12GraphicsCommandList* commandList)
{
    D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle =
        rtvHeap_->GetCPUDescriptorHandleForHeapStart();
    rtvHandle.ptr += frameIndex_ * rtvDescriptorSize_;

    commandList->OMSetRenderTargets(1, &rtvHandle, false, nullptr);
    SetOutputViewport(commandList);
}

void DirectXCore::SetOutputViewport(ID3D12GraphicsCommandList* commandList)
{
    // 内部解像度の絵を 16:9 のまま収めた枠。Debug の ImGui は描くときに自分でビューポートを
    // 画面全体へ張り直すので、この枠に縛られない
    const WindowsApplication::OutputRect rect = GetOutputRect();

    D3D12_VIEWPORT viewport{};
    viewport.TopLeftX = rect.x;
    viewport.TopLeftY = rect.y;
    viewport.Width = rect.width;
    viewport.Height = rect.height;
    viewport.MinDepth = 0.0f;
    viewport.MaxDepth = 1.0f;
    commandList->RSSetViewports(1, &viewport);

    D3D12_RECT scissorRect{};
    scissorRect.left = static_cast<LONG>(rect.x);
    scissorRect.top = static_cast<LONG>(rect.y);
    scissorRect.right = static_cast<LONG>(rect.x + rect.width);
    scissorRect.bottom = static_cast<LONG>(rect.y + rect.height);
    commandList->RSSetScissorRects(1, &scissorRect);
}

void DirectXCore::WaitForGpu() {
    if (!commandQueue_ || !fence_) {
        return;
    }
    ++fenceValue_;
    commandQueue_->Signal(fence_.Get(), fenceValue_);
    if (fence_->GetCompletedValue() < fenceValue_) {
        fence_->SetEventOnCompletion(fenceValue_, fenceEvent_);
        WaitForSingleObject(fenceEvent_, INFINITE);
    }
}

void DirectXCore::FlushCommandList() {
    if (!commandList_ || !commandQueue_ || !commandAllocator_) {
        return;
    }
    HRESULT hr = commandList_->Close();
    assert(SUCCEEDED(hr));
    ID3D12CommandList* commandLists[] = { commandList_.Get() };
    commandQueue_->ExecuteCommandLists(1, commandLists);
    WaitForGpu();
    hr = commandAllocator_->Reset();
    assert(SUCCEEDED(hr));
    hr = commandList_->Reset(commandAllocator_.Get(), nullptr);
    assert(SUCCEEDED(hr));
}

void DirectXCore::Resize(int32_t width, int32_t height) {
    if (width <= 0 || height <= 0) {
        return;
    }
    if (width == swapChainWidth_ && height == swapChainHeight_) {
        return;
    }
    if (!swapChain_) {
        return;
    }

    // 進行中の GPU 作業が backBuffers_ を参照している可能性があるので完了待ち
    WaitForGpu();

    // バックバッファを解放してから ResizeBuffers
    for (UINT i = 0; i < bufferCount_; ++i) {
        backBuffers_[i].Reset();
    }

    HRESULT hr = swapChain_->ResizeBuffers(
        bufferCount_, static_cast<UINT>(width), static_cast<UINT>(height),
        backBufferFormat_, 0);
    assert(SUCCEEDED(hr));

    // RTV を既存ヒープに作り直す
    D3D12_RENDER_TARGET_VIEW_DESC rtvDesc{};
    rtvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    rtvDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;

    D3D12_CPU_DESCRIPTOR_HANDLE handle = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
    for (UINT i = 0; i < bufferCount_; ++i) {
        hr = swapChain_->GetBuffer(i, IID_PPV_ARGS(&backBuffers_[i]));
        assert(SUCCEEDED(hr));
        device_->CreateRenderTargetView(backBuffers_[i].Get(), &rtvDesc, handle);
        handle.ptr += rtvDescriptorSize_;
    }

    swapChainWidth_ = width;
    swapChainHeight_ = height;

    // 深度バッファ・オフスクリーンRT・ゲーム用ビューポートは触らない。
    // ゲームは描画解像度（GetRenderWidth）で描き、Debug ビルドでは ImGui::Image が
    // viewportRenderTexture をウィンドウサイズに合わせて拡縮表示する。
}

//==============================
// 内部ヘルパー
//==============================

Microsoft::WRL::ComPtr<ID3D12Resource> DirectXCore::CreateBufferResource(size_t sizeInBytes)
{
    //=========================
    // VertexResourceを生成
    //=========================
    // 頂点リソース用のヒープ設定
    D3D12_HEAP_PROPERTIES uploadHeapProperties{};
    uploadHeapProperties.Type = D3D12_HEAP_TYPE_UPLOAD;

    // 頂点リソースの設定
    D3D12_RESOURCE_DESC vertexResourceDesc{};

    // バッファリソース。テクスチャの場合はまた別の設定をする
    vertexResourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    vertexResourceDesc.Width = sizeInBytes;// リソースのサイズ。

    // バッファの場合はこれらを1にする決まり
    vertexResourceDesc.Height = 1;
    vertexResourceDesc.DepthOrArraySize = 1;
    vertexResourceDesc.MipLevels = 1;
    vertexResourceDesc.SampleDesc.Count = 1;

    // バッファの場合の儀式
    vertexResourceDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

    // 実際に頂点リソースを作る
    Microsoft::WRL::ComPtr<ID3D12Resource> vertexResource = nullptr;

    [[maybe_unused]] HRESULT hr = device_->CreateCommittedResource(&uploadHeapProperties, D3D12_HEAP_FLAG_NONE,
        &vertexResourceDesc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
        IID_PPV_ARGS(&vertexResource));

    assert(SUCCEEDED(hr));

    return vertexResource;
}

Microsoft::WRL::ComPtr<ID3D12Resource> DirectXCore::CreateUavBufferResource(size_t sizeInBytes)
{
    // UAV用のResourceはGPUに近いDEFAULT heapで作成する
    D3D12_HEAP_PROPERTIES defaultHeapProperties{};
    defaultHeapProperties.Type = D3D12_HEAP_TYPE_DEFAULT;

    D3D12_RESOURCE_DESC resourceDesc{};
    resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    resourceDesc.Width = sizeInBytes;
    resourceDesc.Height = 1;
    resourceDesc.DepthOrArraySize = 1;
    resourceDesc.MipLevels = 1;
    resourceDesc.SampleDesc.Count = 1;
    resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    // UAVとして利用するため必須のフラグ
    resourceDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;

    Microsoft::WRL::ComPtr<ID3D12Resource> uavResource = nullptr;

    // 初期StateはCOMMONにしておく
    [[maybe_unused]] HRESULT hr = device_->CreateCommittedResource(&defaultHeapProperties, D3D12_HEAP_FLAG_NONE,
        &resourceDesc, D3D12_RESOURCE_STATE_COMMON, nullptr,
        IID_PPV_ARGS(&uavResource));

    assert(SUCCEEDED(hr));

    return uavResource;
}

ComPtr<ID3D12RootSignature> DirectXCore::CreateRootSignature(ID3D12Device* device, const D3D12_ROOT_SIGNATURE_DESC& desc)
{
    ComPtr<ID3DBlob> signatureBlob;
    ComPtr<ID3DBlob> errorBlob;
    HRESULT hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &signatureBlob, &errorBlob);
    if (FAILED(hr)) {
        if (errorBlob) {
            Log(reinterpret_cast<char*>(errorBlob->GetBufferPointer()));
        }
        assert(false);
    }
    ComPtr<ID3D12RootSignature> rootSignature;
    hr = device->CreateRootSignature(0, signatureBlob->GetBufferPointer(), signatureBlob->GetBufferSize(),
        IID_PPV_ARGS(&rootSignature));
    assert(SUCCEEDED(hr));
    return rootSignature;
}

ComPtr<ID3D12Resource> DirectXCore::CreateDefaultBuffer(
    size_t sizeInBytes,
    const void* initialData,
    ID3D12GraphicsCommandList* commandList,
    D3D12_RESOURCE_STATES finalState)
{
    assert(sizeInBytes > 0);
    assert(initialData != nullptr);
    assert(commandList != nullptr);

    // DEFAULT heap 本体（初期 State は COPY_DEST）
    D3D12_HEAP_PROPERTIES defaultHeap{};
    defaultHeap.Type = D3D12_HEAP_TYPE_DEFAULT;

    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = sizeInBytes;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

    // D3D12 仕様上、バッファの InitialState は強制的に COMMON 扱いになる。
    // CopyBufferRegion 実行時に暗黙的に COPY_DEST へプロモートされる。
    ComPtr<ID3D12Resource> defaultBuffer;
    HRESULT hr = device_->CreateCommittedResource(
        &defaultHeap, D3D12_HEAP_FLAG_NONE,
        &desc, D3D12_RESOURCE_STATE_COMMON, nullptr,
        IID_PPV_ARGS(&defaultBuffer));
    assert(SUCCEEDED(hr));

    // UPLOAD 中間バッファ
    D3D12_HEAP_PROPERTIES uploadHeap{};
    uploadHeap.Type = D3D12_HEAP_TYPE_UPLOAD;

    ComPtr<ID3D12Resource> intermediate;
    hr = device_->CreateCommittedResource(
        &uploadHeap, D3D12_HEAP_FLAG_NONE,
        &desc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
        IID_PPV_ARGS(&intermediate));
    assert(SUCCEEDED(hr));

    // CPU から中間バッファへコピー
    void* mapped = nullptr;
    hr = intermediate->Map(0, nullptr, &mapped);
    assert(SUCCEEDED(hr));
    std::memcpy(mapped, initialData, sizeInBytes);
    intermediate->Unmap(0, nullptr);

    // 中間 → DEFAULT へ GPU 上でコピー
    commandList->CopyBufferRegion(defaultBuffer.Get(), 0, intermediate.Get(), 0, sizeInBytes);

    // 指定された最終 State へ遷移
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = defaultBuffer.Get();
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    barrier.Transition.StateAfter = finalState;
    commandList->ResourceBarrier(1, &barrier);

    // 中間バッファは GPU が使い終わるまで生存させる必要があるのでフェンスペアで保持
    TrackIntermediateResource(intermediate);

    return defaultBuffer;
}

void DirectXCore::TrackIntermediateResource(ComPtr<ID3D12Resource> resource)
{
    intermediateResources_.emplace_back(GetNextFenceValue(), std::move(resource));
}

void DirectXCore::TickIntermediateResources()
{
    if (intermediateResources_.empty()) {
        return;
    }

    const uint64_t completed = GetCompletedFenceValue();
    auto newEnd = std::remove_if(
        intermediateResources_.begin(), intermediateResources_.end(),
        [completed](const auto& entry) { return entry.first <= completed; });
    intermediateResources_.erase(newEnd, intermediateResources_.end());
}

void DirectXCore::EnqueueOnFenceComplete(uint64_t fenceValue, std::function<void()> callback)
{
    pendingCallbacks_.emplace_back(fenceValue, std::move(callback));
}

void DirectXCore::TickPendingCallbacks()
{
    if (pendingCallbacks_.empty()) {
        return;
    }

    const uint64_t completed = GetCompletedFenceValue();

    // 完了した callback を抜き出して別バッファに移してから呼び出す
    // （callback 内で更に EnqueueOnFenceComplete されても安全になるよう、
    //  実行時はキュー本体に触らない）
    std::vector<std::function<void()>> toRun;
    auto newEnd = std::remove_if(
        pendingCallbacks_.begin(), pendingCallbacks_.end(),
        [&](auto& entry) {
            if (entry.first <= completed) {
                toRun.push_back(std::move(entry.second));
                return true;
            }
            return false;
        });
    pendingCallbacks_.erase(newEnd, pendingCallbacks_.end());

    for (auto& cb : toRun) {
        cb();
    }
}

namespace {
    // スワップチェーンのバックバッファの枚数（RTV もこの数だけ作る）
    constexpr UINT kBackBufferCount = 2;
    // DSV ヒープに確保する記述子の数（0 = 通常 / 1 = 深度を書かない読み取り専用。空を描くときに使う）
    constexpr UINT kDsvHeapDescriptorCount = 2;
    // 描画解像度の幅の下限 / 上限 [px]
    constexpr int32_t kMinRenderWidth = 320;
    constexpr int32_t kMaxRenderWidth = 7680;
    // 1 秒のマイクロ秒数
    constexpr float kMicrosecondsPerSecond = 1000000.0f;
    // フレーム待ちで sleep に任せる割合（残りはビジーループで正確に待つ）
    constexpr double kSleepRatio = 0.9;
    // 固定フレームレートのときの FPS
    constexpr float kFixedFps = 60.0f;

    /// <summary>
    /// シェーダ関連の復帰不能な失敗。原因が追える形で記録してから終了する。
    ///
    /// 一番ありがちなのが「カレントディレクトリが Project/ になっていない」ケースで、
    /// その場合は相対パスの Resources/ が丸ごと見つからない。判断材料として cwd も残す。
    /// </summary>
    /// <param name="what">何が失敗したか</param>
    /// <param name="path">対象のパス</param>
    /// <param name="hr">失敗の HRESULT</param>
    [[noreturn]] void FatalShaderError(const wchar_t* what, const std::wstring& path, HRESULT hr) {
        std::error_code ec;
        const std::wstring cwd = std::filesystem::current_path(ec).wstring();

        const std::wstring detail =
            std::wstring(what) + L"\n"
            L"path : " + path + L"\n"
            L"cwd  : " + cwd + L"\n"
            L"hr   : 0x" + std::format(L"{:08X}", static_cast<unsigned>(hr)) + L"\n\n"
            L"Resources/ からの相対パスで探しています。"
            L"exe を直接起動した場合は、作業ディレクトリを Project/ にするか、"
            L"配布用 zip を展開したフォルダから実行してください。";

        // error.log と session.log の両方に Error で残す（Release でも出る）
        const std::string utf8 = ConvertString(detail);
        SessionLogger::GetInstance()->Write(
            SessionLogger::Category::kError, SessionLogger::Level::kError, utf8);
        SessionLogger::GetInstance()->Write(
            SessionLogger::Category::kSession, SessionLogger::Level::kError, utf8);
        // Write は毎回 flush するので、この時点でディスクに載っている

        OutputDebugStringW(detail.c_str());
        MessageBoxW(nullptr, detail.c_str(), L"ArcanaEngine - Shader Error", MB_OK | MB_ICONERROR);

        assert(false);   // Debug ならここでブレークして現場を見られる
        std::exit(1);
    }

    /// <summary>Resources/Shaders/ 以下の .hlsl のパスを、同じ階層の Resources/CompiledShaders/ 以下の .cso に置き換える</summary>
    /// <param name="hlslPath">.hlsl のパス</param>
    /// <returns>.cso のパス（Shaders 配下でなければ空文字）</returns>
    std::wstring ToCompiledShaderPath(const std::wstring& hlslPath) {
        static const std::wstring kSrcDir = L"Resources/Shaders/";
        static const std::wstring kDstDir = L"Resources/CompiledShaders/";

        std::wstring p = hlslPath;
        for (wchar_t& c : p) {
            if (c == L'\\') { // 区切りを正規化してから探す
                c = L'/';
            }
        }

        const size_t pos = p.find(kSrcDir);
        if (pos == std::wstring::npos) {
            return {};
        }
        p.replace(pos, kSrcDir.size(), kDstDir);

        static const std::wstring kExt = L".hlsl";
        if (p.size() > kExt.size() &&
            p.compare(p.size() - kExt.size(), kExt.size(), kExt) == 0) {
            p.replace(p.size() - kExt.size(), kExt.size(), L".cso");
        }
        return p;
    }
}

IDxcBlob* DirectXCore::LoadShaderBlob(const std::wstring& hlslPath, const wchar_t* profile)
{
    // 同じシェーダを複数の部品が使う（WaterSurface はボス戦の床・大河・神殿の床）ので、
    // 一度得たバイナリを使い回してシーン切り替えのコンパイル待ちを減らす
    if (shaderLoadObserver_) {
        shaderLoadObserver_(hlslPath, profile);
    }

    const std::wstring key = hlslPath + L"|" + profile;
#ifdef _DEBUG
    std::error_code ec;
    const std::filesystem::file_time_type hlslTime = std::filesystem::last_write_time(hlslPath, ec);
#else
    const std::filesystem::file_time_type hlslTime{};
#endif
    std::lock_guard<std::mutex> lock(shaderCacheMutex_);
    if (auto it = shaderCache_.find(key); it != shaderCache_.end() && it->second.hlslTime == hlslTime) {
        ++shaderStats_.cacheHits;
        return it->second.blob.Get();
    }

    const auto start = std::chrono::steady_clock::now();
    Microsoft::WRL::ComPtr<IDxcBlob> blob = LoadShaderBlobUncached(hlslPath, profile);
    shaderStats_.loadMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    ++shaderStats_.loadCount;

    if (!blob) {
        return nullptr;
    }

    // 取得した参照はキャッシュへ移す（持ち主はキャッシュ。呼び出し側は借りるだけで Release しない）。
    // 作り直したときの古い blob は、呼び出し側が持ち続けているかもしれないので手放さずに退避する
    ShaderCacheEntry& entry = shaderCache_[key];
    if (entry.blob) {
        retiredShaderBlobs_.push_back(std::move(entry.blob));
    }
    entry.blob = std::move(blob);
    entry.hlslTime = hlslTime;
    return entry.blob.Get();
}

Microsoft::WRL::ComPtr<IDxcBlob> DirectXCore::LoadShaderBlobUncached(const std::wstring& hlslPath, const wchar_t* profile)
{
    // 事前コンパイル済み .cso を読む。無ければ空の blob を返す
    auto tryLoadCso = [this](const std::wstring& hlsl) -> Microsoft::WRL::ComPtr<IDxcBlob> {
        const std::wstring csoPath = ToCompiledShaderPath(hlsl);
        if (csoPath.empty()) {
            return nullptr;
        }

        std::ifstream ifs(csoPath, std::ios::binary | std::ios::ate);
        if (!ifs) {
            return nullptr;
        }

        const std::streamsize size = ifs.tellg();
        if (size <= 0) {
            return nullptr;
        }
        ifs.seekg(0, std::ios::beg);

        std::vector<char> data(static_cast<size_t>(size));
        if (!ifs.read(data.data(), size)) {
            return nullptr;
        }

        // DXC のブロブとして包むことで、呼び出し側は .hlsl 経路と同じ扱いができる
        Microsoft::WRL::ComPtr<IDxcBlobEncoding> blob;
        HRESULT hr = dxcUtils_->CreateBlob(
            data.data(), static_cast<UINT32>(data.size()), DXC_CP_ACP, &blob);
        if (FAILED(hr)) {
            return nullptr;
        }
        return blob;
    };

    const bool hasHlsl = std::filesystem::exists(hlslPath);

#ifdef _DEBUG
    // Debug は .hlsl があればそれを実行時コンパイルする。
    // 書き換えて再実行するだけで試せるようにするため。
    if (hasHlsl) {
        return CompileShader(hlslPath, profile);
    }
    // .hlsl が無い＝シェーダソースを含まない配布物を使っている。.cso で動かす
    if (Microsoft::WRL::ComPtr<IDxcBlob> blob = tryLoadCso(hlslPath); blob) {
        return blob;
    }
#else
    // Release / Development は .cso を優先する（起動時のコンパイル待ちを無くす）
    if (Microsoft::WRL::ComPtr<IDxcBlob> blob = tryLoadCso(hlslPath); blob) {
        return blob;
    }
    // .cso が用意されていない構成でも、ソースがあれば動くようフォールバックする。
    // 配布ビルドでここに来るのは異常事態（クック漏れ or 作業ディレクトリ違い）なので
    // Error で残す。Release の既定ログレベルでも確実に記録される。
    if (hasHlsl) {
        const std::string msg = ConvertString(std::format(
            L"[Shader] .cso が見つからないため実行時コンパイルにフォールバックします: hlsl={}",
            hlslPath));
        SessionLogger::GetInstance()->Write(
            SessionLogger::Category::kError, SessionLogger::Level::kError, msg);
        return CompileShader(hlslPath, profile);
    }
#endif

    // .hlsl も .cso も無い。作業ディレクトリ違いか、配布物の作りが不完全
    FatalShaderError(L"シェーダが見つかりません（.hlsl も .cso も無い）", hlslPath, E_FAIL);
}

Microsoft::WRL::ComPtr<IDxcBlob> DirectXCore::CompileShader(const std::wstring& filePath, const wchar_t* profile)
{
    //=========================
   // 1.hlslファイルを読み込む
   //=========================
   // これからシェーダをコンパイルする旨をログに出す
    Log(ConvertString(std::format(L"Begin CompileShader,path:{},profile:{}\n", filePath, profile)));

    // hlslファイルを読み込む
    Microsoft::WRL::ComPtr<IDxcBlobEncoding> shaderSource;
    HRESULT hr = dxcUtils_->LoadFile(filePath.c_str(), nullptr, &shaderSource);

    // 読めなかったら止める。
    // assert は Release で消えるため、そこに頼ると shaderSource が nullptr のまま
    // 進んでアクセス違反になり「原因不明のクラッシュ」にしかならない。
    // どの構成でもパスを添えて記録してから落とす。
    if (FAILED(hr) || shaderSource == nullptr) {
        FatalShaderError(L"シェーダファイルを読み込めませんでした", filePath, hr);
    }

    // 読み込んだファイルの内容を設定する
    DxcBuffer shaderSourceBuffer;
    shaderSourceBuffer.Ptr = shaderSource->GetBufferPointer();
    shaderSourceBuffer.Size = shaderSource->GetBufferSize();
    shaderSourceBuffer.Encoding = DXC_CP_UTF8;// utf-8の文字コードであることを通知

    //==========================
    // Compileする
    //==========================
    LPCWSTR arguments[] = {
        filePath.c_str(),        // コンパイル対象のhlslファイル名
        L"-E",L"main",           // エントリーポイントの指定。基本的にmain以外にしない
        L"-T",profile,           // ShaderProfileの設定
        L"-Zi",L"-Qembed_debug", // デバッグ用の情報を埋め込む
        L"-Od",                  // 最適化を外しておく
        L"-Zpr",                 // メモリレイアウトは"行"優先
    };

    // 実際にShaderをコンパイル
    Microsoft::WRL::ComPtr<IDxcResult> shaderResult;
    hr = dxcCompiler_->Compile(
        &shaderSourceBuffer,        // 読み込んだファイル
        arguments,                  // コンパイルオプション
        _countof(arguments),        // コンパイルオプションの数
        includeHandler_.Get(),       // インクルードが含まれた諸々
        IID_PPV_ARGS(&shaderResult) // コンパイル結果
    );

    // コンパイルエラーではなくdxcが起動できないなど致命的な状況で停止
    assert(SUCCEEDED(hr));

    //=============================
    // 警告、エラーが出ていないか確認
    //=============================
    // 警告、エラーが出たらログに出力し停止
    Microsoft::WRL::ComPtr<IDxcBlobUtf8> shaderError;
    shaderResult->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&shaderError), nullptr);
    if (shaderError != nullptr && shaderError->GetStringLength() != 0) {

        // ログを出力
        Log(shaderError->GetStringPointer());

        // 停止
        assert(false);// ここで停止----------------------------------------------------------------------
    }

    //==============================
    // Compile結果を受け取って返す
    //==============================
    // コンパイル結果から実行用のバイナリ部分を取得
    Microsoft::WRL::ComPtr<IDxcBlob> shaderBlob;
    hr = shaderResult->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&shaderBlob), nullptr);
    assert(SUCCEEDED(hr));

    // 成功したログを出力
    Log(ConvertString(std::format(L"Compile Succeeded, path{},profile:{}\n", filePath, profile)));

    // 実行用のバイナリを返却（読み込んだソース・コンパイル結果・エラーの blob は ComPtr が関数の終わりで解放する）
    return shaderBlob;

}

Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> DirectXCore::CreateDescriptorHeap(
    const Microsoft::WRL::ComPtr<ID3D12Device>& device,
    D3D12_DESCRIPTOR_HEAP_TYPE heapType,
    UINT numDescriptor,
    bool shaderVicible)
{
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> descriptorHeap = nullptr;
    D3D12_DESCRIPTOR_HEAP_DESC descriptorHeapDesc{};
    descriptorHeapDesc.Type = heapType;
    descriptorHeapDesc.NumDescriptors = numDescriptor;
    descriptorHeapDesc.Flags = shaderVicible ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    [[maybe_unused]] HRESULT hr = device->CreateDescriptorHeap(&descriptorHeapDesc, IID_PPV_ARGS(&descriptorHeap));
    assert(SUCCEEDED(hr));

    return descriptorHeap;
}

void DirectXCore::CreateFactory() {
    [[maybe_unused]] HRESULT hr = CreateDXGIFactory(IID_PPV_ARGS(&factory_));
    assert(SUCCEEDED(hr));
}

void DirectXCore::CreateDevice() {
#ifdef _DEBUG
    // デバッグレイヤー有効化
    ComPtr<ID3D12Debug1> debugController;
    if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debugController)))) {
        debugController->EnableDebugLayer();

        // GPU ベース検証(GBV)は既定で OFF。
        // GBV はシェーダー/PSO を「初回描画時」にその場で計装するため、複雑な PS を持つ
        // パイプライン(Object3D 等)を初めて使った瞬間に数秒級のストール(フリーズ)を起こす。
        // このコストは Framework::Draw を計測区間の外で発生させるため ArcanaProfiler にも映らない。
        // ルート引数の未初期化アクセスなど GPU 側でしか捕まえられないバグを追うときだけ、
        //   GJ1_L3_3026.exe --gpu-validation
        // で明示的に有効化する(通常の Debug プレイでは使わない)。
        const std::wstring cmdLine = ::GetCommandLineW();
        const bool enableGpuValidation =
            cmdLine.find(L"--gpu-validation") != std::wstring::npos;
        debugController->SetEnableGPUBasedValidation(enableGpuValidation ? TRUE : FALSE);
        Log(enableGpuValidation
            ? "[D3D12] Debug layer ON, GPU-based validation ON (--gpu-validation)\n"
            : "[D3D12] Debug layer ON, GPU-based validation OFF\n");
    }
#endif

    ComPtr<IDXGIAdapter4> useAdapter = nullptr;

    // 良い順にアダプタを頼む
    for (UINT i = 0; factory_->EnumAdapterByGpuPreference(i,
        DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&useAdapter)) !=
        DXGI_ERROR_NOT_FOUND; ++i) {

        // アダプタの情報を取得
        DXGI_ADAPTER_DESC3 adapterDesc{};
        [[maybe_unused]] HRESULT hr = useAdapter->GetDesc3(&adapterDesc);
        assert(SUCCEEDED(hr));// 取得できないのは一大事

        // ソフトウェアアダプタ出なければ採用!
        if (!(adapterDesc.Flags & DXGI_ADAPTER_FLAG3_SOFTWARE)) {

            break;
        }

        // ソフトウェアアダプタの場合は見なかったことにする
        useAdapter = nullptr;
    }
    assert(useAdapter != nullptr);

    // デバイス生成
    [[maybe_unused]] HRESULT hr = D3D12CreateDevice(useAdapter.Get(), D3D_FEATURE_LEVEL_12_1, IID_PPV_ARGS(&device_));
    assert(SUCCEEDED(hr));
}

void DirectXCore::CreateCommandObjects() {
    HRESULT hr;

    D3D12_COMMAND_QUEUE_DESC queueDesc{};
    hr = device_->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&commandQueue_));
    // コマンドキューの生成が上手くできなかったので起動できない
    assert(SUCCEEDED(hr));

    hr = device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&commandAllocator_));
    
    // コマンドアロケータの生成が上手くできなかったので起動できない
    assert(SUCCEEDED(hr));

    hr = device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT,
        commandAllocator_.Get(), nullptr,
        IID_PPV_ARGS(&commandList_));

    // コマンドリストの生成が上手くできなかったので起動できない
    assert(SUCCEEDED(hr));
}

void DirectXCore::CreateSwapChain(HWND hwnd, int32_t width, int32_t height) {
    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width = width;
    desc.Height = height;
    desc.Format = backBufferFormat_;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = bufferCount_;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    desc.Scaling = DXGI_SCALING_STRETCH;
    desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;

    Microsoft::WRL::ComPtr<IDXGISwapChain1> swapChain1;
    HRESULT hr = factory_->CreateSwapChainForHwnd(
        commandQueue_.Get(),
        hwnd,
        &desc,
        nullptr,
        nullptr,
        &swapChain1
    );
    assert(SUCCEEDED(hr));

    // DXGI 標準の Alt+Enter（排他フルスクリーン）を止める。フルスクリーンは
    // WindowsApplication の枠なしウィンドウで行い、Alt+Enter もそちらで受ける
    factory_->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);

    // IDXGISwapChain1 → IDXGISwapChain4 へ昇格してメンバ変数に格納
    hr = swapChain1.As(&swapChain_);
    assert(SUCCEEDED(hr));
}

void DirectXCore::CreateRenderTargets() {
    HRESULT hr;

    rtvDescriptorSize_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

    // RTVヒープ作成
    D3D12_DESCRIPTOR_HEAP_DESC rtvHeapDesc{};
    rtvHeapDesc.NumDescriptors = kBackBufferCount;
    rtvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    hr = device_->CreateDescriptorHeap(&rtvHeapDesc, IID_PPV_ARGS(&rtvHeap_));
    assert(SUCCEEDED(hr));

    D3D12_RENDER_TARGET_VIEW_DESC rtvDesc{};
    rtvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    rtvDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;

    D3D12_CPU_DESCRIPTOR_HANDLE handle = rtvHeap_->GetCPUDescriptorHandleForHeapStart();

    for (UINT i = 0; i < kBackBufferCount; ++i) {
        hr = swapChain_->GetBuffer(i, IID_PPV_ARGS(&backBuffers_[i]));
        assert(SUCCEEDED(hr));

        device_->CreateRenderTargetView(backBuffers_[i].Get(), &rtvDesc, handle);
        handle.ptr += rtvDescriptorSize_;
    }
}

void DirectXCore::CreateDepthStencilView(int32_t width, int32_t height) {
    // DSVヒープ作成（描画解像度の変更で作り直すときはヒープを使い回す）
    HRESULT hr = S_OK;
    if (!dsvHeap_) {
        D3D12_DESCRIPTOR_HEAP_DESC dsvHeapDesc{};
        dsvHeapDesc.NumDescriptors = kDsvHeapDescriptorCount;
        dsvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
        hr = device_->CreateDescriptorHeap(&dsvHeapDesc, IID_PPV_ARGS(&dsvHeap_));
        assert(SUCCEEDED(hr));
    }
    depthStencilBuffer_.Reset();

    // 深度バッファ（SRV対応のためTYPELESSで作成）
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = width;
    desc.Height = height;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_R24G8_TYPELESS; // DSVもSRVも作れるようにTYPELESS
    desc.SampleDesc.Count = 1;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;

    D3D12_CLEAR_VALUE clearValue{};
    clearValue.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    clearValue.DepthStencil.Depth = 1.0f;

    D3D12_HEAP_PROPERTIES heapProp{};
    heapProp.Type = D3D12_HEAP_TYPE_DEFAULT;

    hr = device_->CreateCommittedResource(&heapProp, D3D12_HEAP_FLAG_NONE,
        &desc, D3D12_RESOURCE_STATE_DEPTH_WRITE,
        &clearValue, IID_PPV_ARGS(&depthStencilBuffer_));
    assert(SUCCEEDED(hr));


    // DSVのサイズを取得
    UINT dsvDescriptorSize = device_->GetDescriptorHandleIncrementSize(
        D3D12_DESCRIPTOR_HEAP_TYPE_DSV);

    // DSV Desc設定
    D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc{};
    dsvDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    dsvDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;

    // 通常用DSV（index 0）
    D3D12_CPU_DESCRIPTOR_HANDLE dsvHandle = dsvHeap_->GetCPUDescriptorHandleForHeapStart();
    device_->CreateDepthStencilView(depthStencilBuffer_.Get(), &dsvDesc, dsvHandle);

    // READ_ONLY_DEPTH用DSV（index 1）
    dsvDesc.Flags = D3D12_DSV_FLAG_READ_ONLY_DEPTH;
    dsvHandle.ptr += dsvDescriptorSize;
    device_->CreateDepthStencilView(depthStencilBuffer_.Get(), &dsvDesc, dsvHandle);

    // 初期状態
    depthState_ = D3D12_RESOURCE_STATE_DEPTH_WRITE;
}

void DirectXCore::RegisterDepthSRV(SRVManager* srvManager)
{
    assert(srvManager);
    // 2 回目以降（描画解像度の変更）は同じ番号に作り直す
    if (depthSrvManager_ != srvManager) {
        depthSrvIndex_ = srvManager->Allocate();
        depthSrvManager_ = srvManager;
    }

    // depthをR24_UNORM_X8_TYPELESSとしてSRV化（深度値のみ読み出す）
    D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
    srvDesc.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
    srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srvDesc.Texture2D.MipLevels = 1;

    device_->CreateShaderResourceView(
        depthStencilBuffer_.Get(),
        &srvDesc,
        srvManager->GetCPUDescriptorHandle(depthSrvIndex_)
    );
}

void DirectXCore::RequestRenderResolution(int32_t width, int32_t height)
{
    // 16:9 に丸める（UI の仮想解像度と縦横比をそろえないと UI が伸びる）。高さは幅から決め直し、幅は 2 の倍数に
    (void)height;
    width = (std::clamp)(width, kMinRenderWidth, kMaxRenderWidth) & ~1;
    pendingRenderWidth_ = width;
    pendingRenderHeight_ = width * WindowsApplication::kUIHeight / WindowsApplication::kUIWidth;
    pendingRenderResolution_ = true;
}

bool DirectXCore::ApplyPendingRenderResolution()
{
    if (!pendingRenderResolution_) {
        return false;
    }
    pendingRenderResolution_ = false;
    if (pendingRenderWidth_ == renderWidth_ && pendingRenderHeight_ == renderHeight_) {
        return false;
    }

    // 古い深度を使うコマンドが GPU に残っていないことを確かめてから作り直す
    WaitForGpu();
    renderWidth_ = pendingRenderWidth_;
    renderHeight_ = pendingRenderHeight_;
    CreateDepthStencilView(renderWidth_, renderHeight_);
    if (depthSrvManager_) {
        RegisterDepthSRV(depthSrvManager_);
    }
    Log(std::format("[DirectXCore] render resolution {}x{}\n", renderWidth_, renderHeight_));
    return true;
}

void DirectXCore::TransitionDepthState(ID3D12GraphicsCommandList* commandList, D3D12_RESOURCE_STATES afterState)
{
    if (depthState_ == afterState) {
        return;
    }

    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    barrier.Transition.pResource = depthStencilBuffer_.Get();
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = depthState_;
    barrier.Transition.StateAfter = afterState;
    commandList->ResourceBarrier(1, &barrier);

    depthState_ = afterState;
}

void DirectXCore::CreateFenceObjects() {
    [[maybe_unused]] HRESULT hr = device_->CreateFence(fenceValue_, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_));
    assert(SUCCEEDED(hr));

    fenceEvent_ = CreateEvent(nullptr, FALSE, FALSE, nullptr);
    assert(fenceEvent_ != nullptr);

}

void DirectXCore::InitializeFixFPS(){
    reference_ = std::chrono::steady_clock::now();
    lastFrameTime_ = reference_;
}

void DirectXCore::UpdateFixFPS(){
    // リプレイ再生中は実時計で deltaTime_ を上書きしない（OverrideDeltaTime で供給済み）。
    // ただし記録時と同じ体感速度になるよう、1フレームを deltaTime_ 秒に間延びさせる
    // （これをしないとフレーム制限が外れて早送りになる）。
    if (replayMode_) {
        const std::chrono::microseconds target(
            static_cast<long long>(deltaTime_ * kMicrosecondsPerSecond));
        std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
        std::chrono::microseconds elapsed =
            std::chrono::duration_cast<std::chrono::microseconds>(now - reference_);
        if (elapsed < target) {
            std::this_thread::sleep_for(std::chrono::microseconds(
                static_cast<long long>((target - elapsed).count() * kSleepRatio)));
            do {
                now = std::chrono::steady_clock::now();
                elapsed = std::chrono::duration_cast<std::chrono::microseconds>(now - reference_);
            } while (elapsed < target);
        }
        reference_ = now;
        return;
    }

    // 現在時刻を取得
    std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();

    // 前フレームからの経過時間を計算
    std::chrono::microseconds elapsed =
        std::chrono::duration_cast<std::chrono::microseconds>(now - lastFrameTime_);

    if (useFixedFrameRate_) {
        // 固定フレームレート（60FPS）
        const std::chrono::microseconds kMinCheckTime(uint64_t(kMicrosecondsPerSecond / kFixedFps));
        const std::chrono::microseconds kMinTime(uint64_t(kMicrosecondsPerSecond / kFixedFps));

        // 1/60秒経っていない場合は待機
        std::chrono::microseconds check =
            std::chrono::duration_cast<std::chrono::microseconds>(now - reference_);

        if (check < kMinCheckTime) {
            std::chrono::microseconds waitTime = kMinCheckTime - check;
            std::this_thread::sleep_for(std::chrono::microseconds(
                static_cast<long long>(waitTime.count() * kSleepRatio)));
        }

        // 時間が経つまでループ
        do {
            now = std::chrono::steady_clock::now();
            elapsed = std::chrono::duration_cast<std::chrono::microseconds>(now - reference_);
        } while (elapsed < kMinTime);

        reference_ = now;
        deltaTime_ = 1.0f / kFixedFps; // 固定
    } else {
        // 可変フレームレート
        deltaTime_ = elapsed.count() / kMicrosecondsPerSecond;

        // デルタタイムの上限を設定（処理落ち時の暴走防止）
        constexpr float kMaxDeltaTime = 0.1f; // 最大0.1秒（10FPS相当）
        if (deltaTime_ > kMaxDeltaTime) {
            deltaTime_ = kMaxDeltaTime;
        }
    }

    lastFrameTime_ = now;
}

} // namespace ArcanaEngine
