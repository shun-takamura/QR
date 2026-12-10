#pragma once

// P.E.P.P.E.R. 計装マクロ。
// USE_PEPPER 定義時のみ実体化し、未定義（Release 等）では空展開でオーバーヘッドゼロ。
// 計装したい箇所は #include "PepperMacros.h" して PEPPER_SCOPE("名前") を1行入れるだけ。

#ifdef USE_PEPPER

#include "Profiler.h"
#include "GpuProfiler.h"
#include "MemoryProbe.h"

// __LINE__ を変数名に連結し、同一スコープ内で名前衝突しない一時オブジェクトを作る
#define PEPPER_CONCAT_INNER(a, b) a##b
#define PEPPER_CONCAT(a, b) PEPPER_CONCAT_INNER(a, b)

// CPU 区間計測。関数先頭などに1行。ブロックを抜けた瞬間に区間時間が確定する。
#define PEPPER_SCOPE(name) \
    ::ArcanaEngine::ProfileScope PEPPER_CONCAT(pepperScope_, __LINE__)((name), __FILE__, __LINE__)

// GPU 区間計測。commandList に begin/end タイムスタンプを積む。EndDraw をまたがない位置に置くこと。
#define PEPPER_GPU_SCOPE(commandList, name) \
    ::ArcanaEngine::GpuProfileScope PEPPER_CONCAT(pepperGpuScope_, __LINE__)((commandList), (name))

// GPU 区間計測＋パイプライン統計。時間に加えて、PS の実行回数（=描いた画素数×重なり）を
// カウンタ「名前.PSInv」、ラスタライズしたプリミティブ数を「名前.Prims」に出す。
// 統計の区間は入れ子にしない（内側は無視される）。半透明のオーバードロー量を測る用。
#define PEPPER_GPU_STATS_SCOPE(commandList, name) \
    ::ArcanaEngine::GpuStatsScope PEPPER_CONCAT(pepperGpuStatsScope_, __LINE__)((commandList), (name))

// 名前付きカウンタ（DrawCall 回数など「個数」）。描画呼び出しの直前などに1行。
#define PEPPER_COUNT(name) ::ArcanaEngine::Profiler::GetInstance()->Count((name), 1)
#define PEPPER_COUNT_N(name, n) ::ArcanaEngine::Profiler::GetInstance()->Count((name), (n))

// 名前付きゲージ（RAM/VRAM/オブジェクト数など「現在値のレベル」）。
#define PEPPER_GAUGE(name, value) ::ArcanaEngine::Profiler::GetInstance()->SetGauge((name), (value))

// RAM/VRAM を継続サンプリング（OS問い合わせは内部で1秒throttle）。フレームループで毎フレーム1回。
#define PEPPER_SAMPLE_MEMORY() ::ArcanaEngine::MemoryProbe::GetInstance()->Sample()

// 1フレーム分の集計をウィンドウへ畳み込み、1秒ごとに profile.log へ書き出す。フレームループ末尾で1回。
#define PEPPER_END_FRAME() ::ArcanaEngine::Profiler::GetInstance()->EndFrame()

// 未出力ウィンドウを強制書き出し。終了処理で1回。
#define PEPPER_FLUSH() ::ArcanaEngine::Profiler::GetInstance()->Flush()

// GPU 計測の初期化（device/queue）。DirectXCore::Initialize 末尾で1回。
#define PEPPER_GPU_INIT(device, queue) ::ArcanaEngine::GpuProfiler::GetInstance()->Initialize((device), (queue))
// タイムスタンプの解決。コマンドリストを Close する直前に。
#define PEPPER_GPU_RESOLVE(commandList) ::ArcanaEngine::GpuProfiler::GetInstance()->ResolveTimestamps((commandList))
// GPU 完了待ちの後にリードバックして Profiler へ反映。
#define PEPPER_GPU_READBACK() ::ArcanaEngine::GpuProfiler::GetInstance()->ReadbackAndReport()
// GPU 計測の終了（クエリヒープ等の解放）。DirectXCore::Finalize で1回。
#define PEPPER_GPU_FINALIZE() ::ArcanaEngine::GpuProfiler::GetInstance()->Finalize()

#else

#define PEPPER_SCOPE(name) ((void)0)
#define PEPPER_GPU_SCOPE(commandList, name) ((void)0)
#define PEPPER_GPU_STATS_SCOPE(commandList, name) ((void)0)
#define PEPPER_COUNT(name) ((void)0)
#define PEPPER_COUNT_N(name, n) ((void)0)
#define PEPPER_GAUGE(name, value) ((void)0)
#define PEPPER_SAMPLE_MEMORY() ((void)0)
#define PEPPER_END_FRAME() ((void)0)
#define PEPPER_FLUSH() ((void)0)
#define PEPPER_GPU_INIT(device, queue) ((void)0)
#define PEPPER_GPU_RESOLVE(commandList) ((void)0)
#define PEPPER_GPU_READBACK() ((void)0)
#define PEPPER_GPU_FINALIZE() ((void)0)

#endif // USE_PEPPER
