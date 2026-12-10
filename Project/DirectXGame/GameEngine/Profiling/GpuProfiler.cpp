#include "GpuProfiler.h"

#include <d3d12.h>

#include "Profiler.h"

namespace ArcanaEngine {

namespace {
    // 1 秒のミリ秒数
    constexpr double kMsPerSecond = 1000.0;
    // 区間のスタック・結果の配列に最初に確保する数
    constexpr size_t kScopeReserveCount = 64;
    // 1 区間で使うタイムスタンプの枠の数（開始と終了）
    constexpr uint32_t kSlotsPerScope = 2;
}

GpuProfiler* GpuProfiler::GetInstance() {
    static GpuProfiler sInstance;
    return &sInstance;
}

GpuProfiler::~GpuProfiler() = default;

void GpuProfiler::Finalize() {
    queryHeap_.Reset();
    readback_.Reset();
    statsHeap_.Reset();
    statsReadback_.Reset();
    stack_.clear();
    done_.clear();
    statsDone_.clear();
    slotCount_ = 0;
    statsSlotCount_ = 0;
    statsActive_ = false;
    statsSkipped_ = false;
    initialized_ = false;
    statsInitialized_ = false;
}

void GpuProfiler::Initialize(ID3D12Device* device, ID3D12CommandQueue* commandQueue) {
    if (initialized_ || !device || !commandQueue) {
        return;
    }

    // GPU の tick→ms 変換係数（タイムスタンプ周波数はキューから取得）
    UINT64 freq = 0;
    if (FAILED(commandQueue->GetTimestampFrequency(&freq)) || freq == 0) {
        return;  // タイムスタンプ非対応キューなら計測しない
    }
    gpuTickToMs_ = kMsPerSecond / static_cast<double>(freq);

    // タイムスタンプ用クエリヒープ
    D3D12_QUERY_HEAP_DESC heapDesc{};
    heapDesc.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
    heapDesc.Count = kMaxSlots;
    heapDesc.NodeMask = 0;
    if (FAILED(device->CreateQueryHeap(&heapDesc, IID_PPV_ARGS(&queryHeap_)))) {
        return;
    }

    // 解決先の readback バッファ（CPU から読める。常に COPY_DEST）
    D3D12_HEAP_PROPERTIES heapProps{};
    heapProps.Type = D3D12_HEAP_TYPE_READBACK;

    D3D12_RESOURCE_DESC bufferDesc{};
    bufferDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bufferDesc.Width = sizeof(UINT64) * kMaxSlots;
    bufferDesc.Height = 1;
    bufferDesc.DepthOrArraySize = 1;
    bufferDesc.MipLevels = 1;
    bufferDesc.SampleDesc.Count = 1;
    bufferDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (FAILED(device->CreateCommittedResource(
            &heapProps, D3D12_HEAP_FLAG_NONE, &bufferDesc,
            D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&readback_)))) {
        return;
    }

    stack_.reserve(kScopeReserveCount);
    done_.reserve(kScopeReserveCount);
    initialized_ = true;

    // パイプライン統計（直接キューなら使える。失敗しても時間の計測は続ける）
    D3D12_QUERY_HEAP_DESC statsDesc{};
    statsDesc.Type = D3D12_QUERY_HEAP_TYPE_PIPELINE_STATISTICS;
    statsDesc.Count = kMaxStatsSlots;
    statsDesc.NodeMask = 0;
    bufferDesc.Width = sizeof(D3D12_QUERY_DATA_PIPELINE_STATISTICS) * kMaxStatsSlots;
    if (SUCCEEDED(device->CreateQueryHeap(&statsDesc, IID_PPV_ARGS(&statsHeap_))) &&
        SUCCEEDED(device->CreateCommittedResource(
            &heapProps, D3D12_HEAP_FLAG_NONE, &bufferDesc,
            D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&statsReadback_)))) {
        statsDone_.reserve(kMaxStatsSlots);
        statsInitialized_ = true;
    }
}

void GpuProfiler::BeginScope(ID3D12GraphicsCommandList* commandList, const char* name) {
    if (!initialized_ || !commandList) {
        return;
    }
    // 残り枠が2未満なら計測せず、スタックの釣り合いだけ取る（EndScope で pop される）
    if (slotCount_ + kSlotsPerScope > kMaxSlots) {
        stack_.push_back({ name, kInvalidSlot });
        return;
    }
    const uint32_t beginSlot = slotCount_++;
    commandList->EndQuery(queryHeap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, beginSlot);
    stack_.push_back({ name, beginSlot });
}

void GpuProfiler::EndScope(ID3D12GraphicsCommandList* commandList) {
    if (!initialized_ || stack_.empty()) {
        return;
    }
    const Pending p = stack_.back();
    stack_.pop_back();
    if (p.beginSlot == kInvalidSlot || !commandList) {
        return;  // 枠不足でスキップした区間
    }
    const uint32_t endSlot = slotCount_++;
    commandList->EndQuery(queryHeap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, endSlot);
    done_.push_back({ p.name, p.beginSlot, endSlot });
}

void GpuProfiler::BeginStatsScope(ID3D12GraphicsCommandList* commandList, const char* name) {
    if (!statsInitialized_ || !commandList || statsActive_ || statsSlotCount_ >= kMaxStatsSlots) {
        // 入れ子・枠不足は数えない（外側の区間に含まれる）
        statsSkipped_ = statsSkipped_ || statsActive_;
        return;
    }
    const uint32_t slot = statsSlotCount_++;
    commandList->BeginQuery(statsHeap_.Get(), D3D12_QUERY_TYPE_PIPELINE_STATISTICS, slot);
    statsDone_.push_back({ name, slot });
    statsActive_ = true;
}

void GpuProfiler::EndStatsScope(ID3D12GraphicsCommandList* commandList) {
    if (statsSkipped_) {
        statsSkipped_ = false;  // 入れ子の内側を閉じただけ。外側はまだ開いている
        return;
    }
    if (!statsActive_ || !commandList || statsDone_.empty()) {
        return;
    }
    commandList->EndQuery(statsHeap_.Get(), D3D12_QUERY_TYPE_PIPELINE_STATISTICS, statsDone_.back().slot);
    statsActive_ = false;
}

void GpuProfiler::ResolveTimestamps(ID3D12GraphicsCommandList* commandList) {
    if (!commandList) {
        return;
    }
    if (initialized_ && slotCount_ > 0) {
        commandList->ResolveQueryData(
            queryHeap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, slotCount_,
            readback_.Get(), 0);
    }
    if (statsInitialized_ && statsSlotCount_ > 0 && !statsActive_) {
        commandList->ResolveQueryData(
            statsHeap_.Get(), D3D12_QUERY_TYPE_PIPELINE_STATISTICS, 0, statsSlotCount_,
            statsReadback_.Get(), 0);
    }
}

void GpuProfiler::ReadbackAndReport() {
    if (!initialized_) {
        return;
    }
    if (slotCount_ > 0 && !done_.empty()) {
        // 解決済みのこのフレーム分だけ読む
        D3D12_RANGE readRange{ 0, sizeof(UINT64) * slotCount_ };
        void* mapped = nullptr;
        if (SUCCEEDED(readback_->Map(0, &readRange, &mapped)) && mapped) {
            const UINT64* ticks = static_cast<const UINT64*>(mapped);
            for (const auto& d : done_) {
                const UINT64 begin = ticks[d.beginSlot];
                const UINT64 end = ticks[d.endSlot];
                const double ms =
                    (end > begin) ? static_cast<double>(end - begin) * gpuTickToMs_ : 0.0;
                Profiler::GetInstance()->AddGpuMs(d.name.c_str(), ms);
            }
            const D3D12_RANGE writeRange{ 0, 0 };  // CPU は書いていない
            readback_->Unmap(0, &writeRange);
        }
    }

    if (statsInitialized_ && statsSlotCount_ > 0 && !statsActive_) {
        D3D12_RANGE readRange{ 0, sizeof(D3D12_QUERY_DATA_PIPELINE_STATISTICS) * statsSlotCount_ };
        void* mapped = nullptr;
        if (SUCCEEDED(statsReadback_->Map(0, &readRange, &mapped)) && mapped) {
            const auto* stats = static_cast<const D3D12_QUERY_DATA_PIPELINE_STATISTICS*>(mapped);
            for (const auto& d : statsDone_) {
                const D3D12_QUERY_DATA_PIPELINE_STATISTICS& q = stats[d.slot];
                // 同名区間が1フレームに複数あってもカウンタなので合算される
                Profiler::GetInstance()->Count((d.name + ".PSInv").c_str(), static_cast<int64_t>(q.PSInvocations));
                Profiler::GetInstance()->Count((d.name + ".Prims").c_str(), static_cast<int64_t>(q.CPrimitives));
            }
            const D3D12_RANGE writeRange{ 0, 0 };
            statsReadback_->Unmap(0, &writeRange);
        }
    }

    // 次フレーム用にリセット
    slotCount_ = 0;
    stack_.clear();
    done_.clear();
    statsSlotCount_ = 0;
    statsActive_ = false;
    statsSkipped_ = false;
    statsDone_.clear();
}

} // namespace ArcanaEngine
