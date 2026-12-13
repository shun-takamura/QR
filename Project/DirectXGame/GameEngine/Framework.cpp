#include "Framework.h"

#include "DirectXTex.h"
#include "d3dx12.h"
#include <format>
#include <chrono>
#include <psapi.h>
#include <filesystem>
#pragma comment(lib, "psapi.lib")

#pragma comment(lib,"d3d12.lib")
#pragma comment(lib,"dxgi.lib")
#pragma comment(lib,"dxguid.lib")
#pragma comment(lib,"dxcompiler.lib")

//============================
// 自作ヘッダーのインクルード
//============================
#include "ConvertStringClass.h"
#include "WindowsApplication.h"
#include "DirectXCore.h"
#include "AssetLocator.h"
#include "DStorageManager.h"
#include "SpriteManager.h"
#include "Object3DManager.h"
#include "Log.h"
#include "SessionLogger.h"
#include "RandomGenerator.h"
#include "ReplaySystem.h"
#include "TextureManager.h"
#include <random>
#include "ModelManager.h"
#include "AnimatedMeshCache.h"
#include "SRVManager.h"
#include "ParticleManager.h"
#include "TextRenderer.h"
#include "SoundManager.h"
#include "InputManager.h"
#include "ImGuiManager.h"
#include "LightManager.h"
#include "ISceneRunner.h"
#include "CameraCapture.h"
#include "PrimitivePipeline.h"
#include "LineRenderer.h"
#include "SkinningComputeManager.h"
#include "AbstractSceneFactory.h"
#include "ArcProfileMacros.h"
#include "Profiling/LoadProfiler.h"
#include "Profiling/TextureLoadBenchmark.h"

namespace ArcanaEngine {

namespace {
	// コマンドラインの数字を読むときの基数（10 進数）
	constexpr int kDecimalBase = 10;
	// pack のヘッダーの uint32_t の個数（magic / version / asset_count / index_offset）
	constexpr int kPackHeaderWordCount = 4;
	// テキストのフォントを bake する高さ [px]
	constexpr int kFontBakePixelHeight = 32;
	// テキストのフォントのアトラスの一辺 [px]
	constexpr int kFontAtlasSize = 1024;
	// Assets.pack の候補パス（先頭から試す）
	const char* const kPackCandidates[] = {
		"Resources/Assets.pack",     // Release 配布: exe の横の Resources/（開発時の Project/Resources には無い）
		"../Generated/Assets.pack",  // 開発時: CWD=Project/ から repo ルート Generated/
		"../../Assets.pack",         // 直接実行: Generated/Output/Release/ から 2 段上
	};
	// 1 MB のバイト数
	constexpr double kBytesPerMB = 1024.0 * 1024.0;
	// 1 ms あたりの 100ns 単位の数（GetProcessTimes の単位 → ms）
	constexpr double kHundredNanosecondsPerMs = 10000.0;
	// 割合を百分率 [%] にする倍率
	constexpr double kPercentScale = 100.0;
}

// メンバの unique_ptr が指す型（AbstractSceneFactory 等）の完全型がここで揃うので、
// コンストラクタ / デストラクタの実体はこの翻訳単位に置く。ヘッダ側は宣言のみ。
Framework::Framework() = default;
Framework::~Framework() = default;

void Framework::SetSceneFactory(std::unique_ptr<AbstractSceneFactory> factory) {
	sceneFactory_ = std::move(factory);
}

void Framework::Run() {
	// KPI: 計測起点 (Run の入り口 = 実質プロセス開始直後)
	kpiStartTime_ = std::chrono::high_resolution_clock::now();
	{
		FILETIME ftCreate, ftExit, ftKernel, ftUser;
		if (GetProcessTimes(GetCurrentProcess(), &ftCreate, &ftExit, &ftKernel, &ftUser)) {
			ULARGE_INTEGER k{}, u{};
			k.LowPart = ftKernel.dwLowDateTime; k.HighPart = ftKernel.dwHighDateTime;
			u.LowPart = ftUser.dwLowDateTime;   u.HighPart = ftUser.dwHighDateTime;
			kpiStartCpuTime100ns_ = k.QuadPart + u.QuadPart;
		}
	}

	// 起動フェーズ計測：エンジン基盤（ウィンドウ/D3D12/DStorage/pack/テクスチャ管理）の初期化まで
	LoadProfiler::GetInstance()->BeginPhase("EngineInit");

	// ゲームの初期化
	Initialize();

	// --exit-after-bench：計測だけしてフレームループに入らずに終わる
	if (IsEndRequest()) {
		Finalize();
		return;
	}

	while (true) { // ゲームループ
		// 毎フレーム更新
		Update();

		// 終了リクエストが来たら抜ける
		if (IsEndRequest()) {
			break;
		}

		// 描画
		Draw();

		// RAM/VRAM サンプリング（区間スコープ外で。OS問い合わせは内部で1秒throttle）
		ARC_PROFILE_SAMPLE_MEMORY();

		// このフレームの全区間集計を profile.log へ（USE_ARC_PROFILER 時のみ）
		ARC_PROFILE_END_FRAME();
	}

	// ゲームの終了
	Finalize();
}

void Framework::Initialize() {
	// セッションログ基盤を最初に起こす（以降の Log() がファイルに残る）
	SessionLogger::GetInstance()->Initialize();

	InitializeRandomAndReplay();

	// COMの初期化
	[[maybe_unused]] HRESULT hr = CoInitializeEx(0, COINIT_MULTITHREADED);
	assert(SUCCEEDED(hr));

	// クラスの生成
	convertStringClass_ = std::make_unique<ConvertStringClass>();

	// Windowsアプリケーション生成
	winApp_ = std::make_unique<WindowsApplication>();

	//========================
	// ウィンドウの初期化
	//========================
	// タイトルとアイコンはアプリ側が override して決める
	winApp_->Initialize(GetWindowTitle(), GetWindowIconResourceId());

	// アセットローダー初期化
	// 優先順位: CLI 引数 > 環境変数 > Release ビルドのデフォルト pack > 個別ファイル直読み
	InitializeAssetLocator();

	dxCore_ = std::make_unique<DirectXCore>();
	dxCore_->Initialize(winApp_.get());

	// リプレイ再生中は dt を記録値で供給するため、実時計ベースの FPS 制御を止める
	if (ReplaySystem::GetInstance()->GetMode() == ReplaySystem::Mode::kReplay) {
		dxCore_->SetReplayMode(true);
	}

	// DirectStorage 初期化（device 作成後すぐ）
	InitializeDirectStorage();

	srvManager_ = std::make_unique<SRVManager>();
	srvManager_->Initialize(dxCore_.get());

	// SRV化したdepthをポストエフェクトから読めるように登録
	dxCore_->RegisterDepthSRV(srvManager_.get());

	ImGuiManager::GetInstance()->Initialize(
		winApp_->GetHwnd(),
		dxCore_.get(),
		srvManager_.get()
	);

	// デバッグレイヤー / GPU ベース検証の有効化は DirectXCore::CreateDevice() で行う
	// （EnableDebugLayer / SetEnableGPUBasedValidation はデバイス生成より前に呼ぶ必要があり、
	//   ここ（デバイス生成後）で呼んでも D3D12 に無視されるため以前のコードは実質無効だった）。
	// GBV を使いたいときは実行時引数 --gpu-validation を付ける。

	// エラー、警告が出たら即停止（Debug のみ）
	SetupDebugInfoQueue();

	// dxcCompilerを初期化
	InitializeShaderCompiler();

	// 描画まわりのマネージャー（ライト・スプライト・テクスチャ・モデル・3D・影・スキニング・スカイボックス・パーティクル・文字・プリミティブ・線）
	InitializeRenderingManagers();

	// サウンドマネージャーの初期化
	SoundManager::GetInstance()->Initialize();

	// 初期化時（SoundManagerのInitialize後に呼ぶ）
	CameraCapture::GetInstance()->Initialize();

	//==============================
	// Inputの初期化
	//==============================
	input_ = std::make_unique<InputManager>();
	input_->Initialize(winApp_.get());

	//==============================
	// シーンランナー（実体はゲームの SceneManager）の初期化
	//==============================
	if (auto* runner = GetSceneRunner()) {
		runner->Initialize(
			spriteManager_.get(),
			object3DManager_.get(),
			skyboxManager_.get(),
			dxCore_.get(),
			srvManager_.get(),
			input_.get(),
			skinningComputeManager_.get()
		);
	}

	// ViewportとScissor
	InitializeViewport();
}

void Framework::InitializeRandomAndReplay() {
	uint32_t seed = 0;
	bool seedProvided = false;
	std::string replayDir;
	int argc = 0;
	LPWSTR* argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
	if (argv) {
		for (int i = 1; i < argc; ++i) {
			if (std::wcscmp(argv[i], L"--seed") == 0 && i + 1 < argc) {
				seed = static_cast<uint32_t>(std::wcstoul(argv[i + 1], nullptr, kDecimalBase));
				seedProvided = true;
			} else if (std::wcscmp(argv[i], L"--replay") == 0 && i + 1 < argc) {
				const std::wstring w = argv[i + 1];
				// パスは ASCII 前提。wchar_t→char は明示キャストして C4244 を避ける
				replayDir.clear();
				replayDir.reserve(w.size());
				for (wchar_t c : w) replayDir.push_back(static_cast<char>(c));
			}
		}
		::LocalFree(argv);
	}

	const bool replay = !replayDir.empty();
	if (replay) {
		// input.log を読み込み、記録時シードも復元する
		ReplaySystem::GetInstance()->InitializeReplay(replayDir);
		if (!seedProvided && ReplaySystem::GetInstance()->HasLoadedSeed()) {
			seed = ReplaySystem::GetInstance()->GetLoadedSeed();
			seedProvided = true;
		}
	}
	if (!seedProvided) {
		std::random_device rd;
		seed = rd();
	}
	RandomGenerator::GetInstance()->Initialize(seed);
	Log("[Random] seed=" + std::to_string(seed) +
		(replay ? " (replay)\n" : (seedProvided ? " (injected)\n" : " (generated)\n")));

	// 通常プレイのときだけ記録を開始する（再生中は記録しない）
	if (!replay) {
		ReplaySystem::GetInstance()->InitializeRecord(seed);
	}
}

void Framework::InitializeAssetLocator() {
	bool usePack = false;
#if defined(NDEBUG) && !defined(_DEBUG)
	usePack = true;  // Release ビルドのデフォルト
#endif
	// CLI 引数 (--use-pack / --use-fs / --no-dstorage)
	int argc = 0;
	LPWSTR* argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
	if (argv) {
		for (int i = 1; i < argc; ++i) {
			if (std::wcscmp(argv[i], L"--use-pack") == 0) {
				usePack = true;
			} else if (std::wcscmp(argv[i], L"--use-fs") == 0) {
				usePack = false;
			} else if (std::wcscmp(argv[i], L"--no-dstorage") == 0) {
				noDStorage_ = true;
			} else if (std::wcscmp(argv[i], L"--bench-textures") == 0) {
				benchTextures_ = true;
			} else if (std::wcscmp(argv[i], L"--exit-after-bench") == 0) {
				exitAfterBench_ = true;
			} else if (std::wcscmp(argv[i], L"--exit-after") == 0 && i + 1 < argc) {
				exitAfterSeconds_ = std::wcstod(argv[++i], nullptr);
			}
		}
		::LocalFree(argv);
	}
	// 環境変数
	if (size_t needed = 0; _wgetenv_s(&needed, nullptr, 0, L"USE_PACK_ASSETS") == 0 && needed > 0) {
		std::wstring buf(needed, L'\0');
		if (_wgetenv_s(&needed, buf.data(), buf.size(), L"USE_PACK_ASSETS") == 0) {
			if (!buf.empty() && buf.front() == L'1') {
				usePack = true;
			} else if (!buf.empty() && buf.front() == L'0') {
				usePack = false;
			}
		}
	}

	if (usePack) {
		// 候補パス（kPackCandidates）を先頭から試す
		bool opened = false;
		for (const char* p : kPackCandidates) {
			if (AssetLocator::GetInstance()->InitializeFromPack(p)) {
				Log(std::string("[AssetLocator] mode = pack (") + p + ")\n");
				opened = true;
				break;
			}
		}
		if (!opened) {
			AssetLocator::GetInstance()->InitializeFromFilesystem();
			Log("[AssetLocator] pack mode requested but Assets.pack not found; falling back to FS\n");
		}
	} else {
		AssetLocator::GetInstance()->InitializeFromFilesystem();
		Log("[AssetLocator] mode = filesystem\n");
	}
}

void Framework::InitializeDirectStorage() {
	if (!DStorageManager::GetInstance()->Initialize(dxCore_->GetDevice())) {
		return;
	}
	// 診断: CWD と GDeflate GPU サポート状況をログ出力
	{
		std::error_code ec;
		Log("[Diag] CWD = " + std::filesystem::current_path(ec).string() + "\n");
	}
	DSTORAGE_COMPRESSION_SUPPORT gdSupport =
		DStorageManager::GetInstance()->QueryGDeflateSupport();
	Log(std::format(
		"[Diag] GDeflate support: GPU_OPTIMIZED={} GPU_FALLBACK={} CPU_FALLBACK={}\n",
		(gdSupport & DSTORAGE_COMPRESSION_SUPPORT_GPU_OPTIMIZED) ? "Y" : "N",
		(gdSupport & DSTORAGE_COMPRESSION_SUPPORT_GPU_FALLBACK)  ? "Y" : "N",
		(gdSupport & DSTORAGE_COMPRESSION_SUPPORT_CPU_FALLBACK)  ? "Y" : "N"));

	// pack ファイルを開く（dev/release で候補を順に試す）
	for (const char* p : kPackCandidates) {
		std::error_code ec;
		auto sz = std::filesystem::file_size(p, ec);
		Log(std::format("[Diag] pack candidate '{}' : {}\n",
			p, ec ? std::string("missing") : std::format("{} bytes", sz)));
		if (DStorageManager::GetInstance()->OpenPackFile(p)) {
			Log(std::format("[Diag] DStorage opened '{}'\n", p));
			break;
		}
	}
	// D.1 検証: pack ヘッダーを EnqueueMemoryRead で読んでログ出力
	if (auto* file = DStorageManager::GetInstance()->GetPackFile()) {
		uint32_t header[kPackHeaderWordCount] = {};
		DStorageManager::GetInstance()->EnqueueMemoryRead(file, 0, sizeof(header), header);
		DStorageManager::GetInstance()->SubmitAndWait();
		Log("[DStorage TEST] magic=0x" + std::format("{:08X}", header[0]) +
		    " version=" + std::to_string(header[1]) +
		    " asset_count=" + std::to_string(header[2]) +
		    " index_offset=" + std::to_string(header[3]) + "\n");
	}
	// --no-dstorage: 初期化後に経路を封じる（KPI 計測用）
	if (noDStorage_) {
		DStorageManager::GetInstance()->SetEnabled(false);
		Log("[DStorage] disabled by --no-dstorage (KPI measurement)\n");
	}
}

void Framework::SetupDebugInfoQueue() {
#ifdef _DEBUG
	Microsoft::WRL::ComPtr<ID3D12InfoQueue> infoQueue = nullptr;
	if (SUCCEEDED(dxCore_->GetDevice()->QueryInterface(IID_PPV_ARGS(&infoQueue)))) {
		// ヤバいエラーの時に止まる
		infoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_CORRUPTION, true);

		// エラー時に止まる
		infoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_ERROR, true);

		// 警告時に止まる
		infoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_WARNING, true);

		//======================
		// エラーと警告の抑制
		//======================
		// 抑制するメッセージのID
		D3D12_MESSAGE_ID denyIds[] = {
			D3D12_MESSAGE_ID_RESOURCE_BARRIER_MISMATCHING_COMMAND_LIST_TYPE
		};

		// 抑制するレベル
		D3D12_MESSAGE_SEVERITY severities[] = { D3D12_MESSAGE_SEVERITY_INFO };
		D3D12_INFO_QUEUE_FILTER filter{};
		filter.DenyList.NumIDs = _countof(denyIds);
		filter.DenyList.pIDList = denyIds;
		filter.DenyList.NumSeverities = _countof(severities);
		filter.DenyList.pSeverityList = severities;
		// 指定したメッセージの表示を抑制する
		infoQueue->PushStorageFilter(&filter);
	}
#endif // _DEBUG
}

void Framework::InitializeShaderCompiler() {
	HRESULT hr = DxcCreateInstance(CLSID_DxcUtils, IID_PPV_ARGS(&dxcUtils_));
	assert(SUCCEEDED(hr));
	hr = DxcCreateInstance(CLSID_DxcCompiler, IID_PPV_ARGS(&dxcCompiler_));
	assert(SUCCEEDED(hr));

	// 現時点でincludeはしないがincludeに対応するための設定を行う
	hr = dxcUtils_->CreateDefaultIncludeHandler(&includeHandler_);
	assert(SUCCEEDED(hr));
}

void Framework::RunTextureBenchmarkIfRequested() {
	if (!benchTextures_) {
		return;
	}
	auto* lp = LoadProfiler::GetInstance();
	lp->SetMeasurementMode(true);
	const std::vector<std::string> paths =
		TextureLoadBenchmark::LoadOrCreateList(TextureLoadBenchmark::kDefaultListPath);
	lp->AddBenchResult(TextureLoadBenchmark::Run(dxCore_.get(), paths));
	lp->AppendBenchCsv("Logs/load_bench.csv");
	if (exitAfterBench_) {
		lp->LogSummary();
		endRequest_ = true;
	}
}

void Framework::InitializeRenderingManagers() {
	// ライトの初期化
	LightManager::GetInstance()->Initialize(dxCore_.get());

	// Spriteの共通部分の初期化
	spriteManager_ = std::make_unique<SpriteManager>();
	spriteManager_->Initialize(dxCore_.get(), srvManager_.get());

	// テクスチャマネージャの初期化
	TextureManager::GetInstance()->Initialize(spriteManager_.get(), dxCore_.get(), srvManager_.get());
	LoadProfiler::GetInstance()->EndPhase("EngineInit");

	// テクスチャロード計測（--bench-textures）。シーン/トランジション等がテクスチャを読む前に行い、
	// 全 .dds を未ロードの状態から測る。読み込んだテクスチャはそのまま残り、以降のシーンで再利用される。
	RunTextureBenchmarkIfRequested();

	// モデルマネージャーの初期化
	ModelManager::GetInstance()->Initialize(dxCore_.get());

	// 3DObjectの共通部分の初期化
	object3DManager_ = std::make_unique<Object3DManager>();
	object3DManager_->Initialize(dxCore_.get());

	// CSM シャドウマップの初期化（平行光源1個・全シーン共有）
	shadowMap_ = std::make_unique<ShadowMap>();
	shadowMap_->Initialize(dxCore_.get(), srvManager_.get());

	// Object3D 受光パスに ShadowMap を配線する。CB / SRV のアドレスは ShadowMap の
	// 寿命中不変なので1回でよい（影未使用シーンでも enabled=0 の CB が入るので安全。
	// 配線しないと Object3D の PS が b5/t3 未バインドで GPU ベース検証 #935 で落ちる）。
	object3DManager_->SetShadowBindings(
		shadowMap_->GetConstantsGpuAddress(), shadowMap_->GetSrvGpuHandle());

	// ComputeShader版Skinningの共通部分の初期化
	skinningComputeManager_ = std::make_unique<SkinningComputeManager>();
	skinningComputeManager_->Initialize(dxCore_.get());

	// Skyboxの共通部分の初期化
	skyboxManager_ = std::make_unique<SkyboxManager>();
	skyboxManager_->Initialize(dxCore_.get());

	// パーティクルマネージャーの初期化
	ParticleManager::GetInstance()->Initialize(dxCore_.get(), srvManager_.get());

	// テキストレンダラーの初期化（フォントは MPLUS 1p Medium、bake 32px）
	TextRenderer::GetInstance()->Initialize(
		dxCore_.get(), srvManager_.get(),
		"Resources/Fonts/MPLUS1p-Medium.ttf", kFontBakePixelHeight, kFontAtlasSize);

	// プリミティブパイプラインの初期化
	PrimitivePipeline::GetInstance()->Initialize(dxCore_.get(), srvManager_.get());

	// 線描画パイプラインの初期化
	LineRenderer::GetInstance()->Initialize(dxCore_.get());
}

void Framework::InitializeViewport() {
	// ビューポート（描画解像度。ゲームが後から変える場合は DirectXCore::GetRenderWidth を正とする）
	viewport_.Width = static_cast<float>(dxCore_->GetRenderWidth());
	viewport_.Height = static_cast<float>(dxCore_->GetRenderHeight());
	viewport_.TopLeftX = 0;
	viewport_.TopLeftY = 0;
	viewport_.MinDepth = 0.0f;
	viewport_.MaxDepth = 1.0f;

	// シザー矩形
	scissorRect_.left = 0;
	scissorRect_.right = dxCore_->GetRenderWidth();
	scissorRect_.top = 0;
	scissorRect_.bottom = dxCore_->GetRenderHeight();
}

void Framework::Update() {
	ARC_PROFILE_SCOPE("Framework::Update");

	// 初回 Update で KPI を 1 度だけ出力
	// (Initialize 完了 = 最初のシーンが GPU リソース全部揃った直後の地点)
	if (!kpiLogged_) {
		const auto now = std::chrono::high_resolution_clock::now();
		const auto loadMs = std::chrono::duration<double, std::milli>(
			now - kpiStartTime_).count();

		// AssetLocator のモード文字列
		const char* mode = AssetLocator::GetInstance()->GetModeName();
		const bool dsActive = DStorageManager::GetInstance()->IsInitialized()
			&& DStorageManager::GetInstance()->GetPackFile() != nullptr;
		std::string modeStr = mode;
		if (std::string(mode) == "Pack") {
			modeStr = dsActive ? "Pack+DStorage" : "Pack+CPU";
		}

		// VRAM 取得 (HIGH_PERFORMANCE adapter から)
		uint64_t vramBytes = 0;
		Microsoft::WRL::ComPtr<IDXGIFactory6> factory;
		if (SUCCEEDED(CreateDXGIFactory(IID_PPV_ARGS(&factory)))) {
			Microsoft::WRL::ComPtr<IDXGIAdapter3> adapter;
			if (SUCCEEDED(factory->EnumAdapterByGpuPreference(
				0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
				IID_PPV_ARGS(&adapter)))) {
				DXGI_QUERY_VIDEO_MEMORY_INFO info{};
				if (SUCCEEDED(adapter->QueryVideoMemoryInfo(
					0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info))) {
					vramBytes = info.CurrentUsage;
				}
			}
		}
		const double vramMB = static_cast<double>(vramBytes) / kBytesPerMB;

		// プロセス RAM (Working Set / Private Bytes)
		double wsMB = 0.0, privMB = 0.0;
		PROCESS_MEMORY_COUNTERS_EX pmc{};
		if (GetProcessMemoryInfo(GetCurrentProcess(),
			reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc))) {
			wsMB   = static_cast<double>(pmc.WorkingSetSize)  / kBytesPerMB;
			privMB = static_cast<double>(pmc.PrivateUsage)    / kBytesPerMB;
		}

		// CPU 時間 (Run() 起点から ここまでに使った Kernel+User 時間 100ns 単位 → ms)
		double cpuMs = 0.0;
		double cpuPct = 0.0;
		{
			FILETIME ftCreate, ftExit, ftKernel, ftUser;
			if (GetProcessTimes(GetCurrentProcess(), &ftCreate, &ftExit, &ftKernel, &ftUser)) {
				ULARGE_INTEGER k{}, u{};
				k.LowPart = ftKernel.dwLowDateTime; k.HighPart = ftKernel.dwHighDateTime;
				u.LowPart = ftUser.dwLowDateTime;   u.HighPart = ftUser.dwHighDateTime;
				const uint64_t cur100ns = k.QuadPart + u.QuadPart;
				const uint64_t delta100ns = (cur100ns >= kpiStartCpuTime100ns_)
					? (cur100ns - kpiStartCpuTime100ns_) : 0;
				cpuMs = static_cast<double>(delta100ns) / kHundredNanosecondsPerMs;  // 100ns → ms
				cpuPct = (loadMs > 0.0) ? (cpuMs / loadMs * kPercentScale) : 0.0;
			}
		}

		// pack ファイルサイズ (KPI モードが Pack 系のときのみ)
		uint64_t packBytes = 0;
		if (std::string(mode) == "Pack") {
			std::error_code ec;
			for (const char* p : { "../Generated/Assets.pack", "Generated/Assets.pack" }) {
				auto sz = std::filesystem::file_size(p, ec);
				if (!ec) { packBytes = sz; break; }
			}
		}
		const double packMB = static_cast<double>(packBytes) / kBytesPerMB;

		Log(std::format(
			"[KPI] mode={} loadTime={:.1f}ms vram={:.1f}MB "
			"ram={:.1f}MB(WS)/{:.1f}MB(Priv) cpuTime={:.1f}ms({:.0f}%) pack={:.1f}MB\n",
			modeStr, loadMs, vramMB, wsMB, privMB, cpuMs, cpuPct, packMB));

		// 区間ごとの内訳（EngineInit / SceneLoad:* / テクスチャ計測）
		LoadProfiler::GetInstance()->LogSummary();

		kpiLogged_ = true;
	}

	// --exit-after：最初のフレームから数えて指定秒で終了（tools/Python/run_cloud_bench.py 等の計測用）。
	// 通常の終了経路を通るので profile.log も最後まで書き出される
	if (exitAfterSeconds_ > 0.0) {
		const auto now = std::chrono::steady_clock::now();
		if (!exitAfterStarted_) {
			exitAfterStart_ = now;
			exitAfterStarted_ = true;
		} else if (std::chrono::duration<double>(now - exitAfterStart_).count() >= exitAfterSeconds_) {
			endRequest_ = true;
			return;
		}
	}

	// ウィンドウメッセージ処理
	if (!winApp_->ProcessMessage()) {
		endRequest_ = true;
		return;
	}

	// WM_SIZE があったらここで Swapchain を作り直す（描画コマンドを積む前の安全地点）
	{
		int32_t newW = 0, newH = 0;
		if (winApp_->ConsumePendingResize(newW, newH)) {
			dxCore_->Resize(newW, newH);
		}
	}

	// ===== ImGuiフレーム開始 =====
	ImGuiManager::GetInstance()->BeginFrame();

	// 入力の更新（再生中はハードを読まず、記録した入力を注入して dt も差し替える）
	if (ReplaySystem::GetInstance()->GetMode() == ReplaySystem::Mode::kReplay) {
		float replayDt = 0.0f;
		if (!ReplaySystem::GetInstance()->AdvanceReplay(input_.get(), replayDt)) {
			// 記録を再生し終えた → 終了
			endRequest_ = true;
			return;
		}
		dxCore_->OverrideDeltaTime(replayDt);
	} else {
		input_->Update();
	}

	// シーンランナー（ゲームの SceneManager）の更新
	if (auto* runner = GetSceneRunner()) {
		runner->Update();
	}

	// サウンド：リスナーを現在のカメラへ追従させ、再生の終わったボイスを回収する。
	// シーン側に置くとポーズ等で Update を早期 return した間にボイスが溜まるので、ここで毎フレーム必ず回す。
	if (Camera* listenerCamera = object3DManager_ ? object3DManager_->GetDefaultCamera() : nullptr) {
		SoundManager::GetInstance()->UpdateListener(listenerCamera);
	}
	SoundManager::GetInstance()->Update();

	// リプレイ記録：このフレームが実際に使った dt と入力を input.log へ。
	// 入力・シーン更新の後（dt 確定済み、UpdateFixFPS は Draw 後なので今フレームの値）に記録する。
	// （RecordFrame は Record モードのときだけ書き込む）
	ReplaySystem::GetInstance()->RecordFrame(dxCore_->GetDeltaTime(), input_.get());
}

void Framework::Finalize() {
	// 初期化が途中で失敗した場合もここを通る。
	// 未生成のメンバを触って二次クラッシュすると本当の原因が隠れるので、
	// すべて null チェックしてから解放する。
	// 出力ウィンドウへの文字出力
	Log("DirectX12isNotUseful\n");

	//=============
	// 解放処理
	//=============
	// 生成と逆順に行う

	// シーンランナー（ゲームの SceneManager）の終了処理
	if (auto* runner = GetSceneRunner()) {
		runner->Finalize();
	}

	// 入力を解放
	if (input_) {
		input_->Finalize();
	}

	// 終了時（SoundManagerのFinalize前に呼ぶ）
	CameraCapture::GetInstance()->Finalize();

	// 音声データ解放
	SoundManager::GetInstance()->Finalize();

	// 線描画パイプライン終了処理
	LineRenderer::GetInstance()->Finalize();

	// プリミティブパイプライン終了処理
	PrimitivePipeline::GetInstance()->Finalize();

	// パーティクル終了処理
	ParticleManager::GetInstance()->Finalize();

	// テキストレンダラー終了処理
	TextRenderer::GetInstance()->Finalize();

	// DirectXCoreよりも先に解放
	AnimatedMeshCache::GetInstance()->Finalize();
	ModelManager::GetInstance()->Finalize();
	TextureManager::GetInstance()->Finalize();
	LightManager::GetInstance()->Finalize();

	// DirectStorage 終了（dxCore より先に Queue/Fence を解放）
	DStorageManager::GetInstance()->Finalize();

	// ImGui終了処理
	ImGuiManager::GetInstance()->Shutdown();

	if (dxCore_) {
		dxCore_->Finalize();
	}

	if (winApp_) {
		CloseWindow(winApp_->GetHwnd());
		winApp_->Finalize();
	}

	// 未出力のプロファイルウィンドウを書き出す（ログを閉じる前に）
	ARC_PROFILE_FLUSH();

	// セッションログを閉じる（全ファイルを flush）
	SessionLogger::GetInstance()->Finalize();

	// COM の終了。Initialize の CoInitializeEx と対になる 1 回だけ。
	// 音（XAudio2）・カメラと動画（Media Foundation）・テクスチャの読み込み（WIC）・DirectStorage は
	// COM の上で動くので、それらを全部解放した後の一番最後に呼ぶ
	CoUninitialize();
}

} // namespace ArcanaEngine
