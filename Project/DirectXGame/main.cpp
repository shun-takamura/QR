// 脱Discord化テスト
// S.U.N.D.A.Y.
#include "Game.h"
#include "CrashHandler.h"
#include <Windows.h>
#include <filesystem>

using namespace ArcanaEngine;

namespace {
    // 配布物で DLL をまとめて置くフォルダ（exe と同じ階層）
    constexpr const wchar_t* kDllDirName = L"bin";
    // 配布物の pack。exe の横にこれがあれば配布物として起動したとみなす
    // （Resources フォルダだけで見ると、ビルドの出力フォルダに残った Resources を配布物と取り違える）
    constexpr const wchar_t* kDistributionPackPath = L"Resources/Assets.pack";
    // dstorage.dll が実行中に読む DLL。dstorage.dll は exe のフォルダからしか探さない（SetDllDirectory を見ない）ので、
    // bin から先に読んでおく。読めないと DStorageGetFactory が E_NOTIMPL で失敗し、GDeflate で圧縮したテクスチャが全部読めない
    constexpr const wchar_t* kDStorageCoreDllName = L"dstoragecore.dll";

    /// <summary>
    /// 配布物の置き方に合わせて DLL の探し先と作業フォルダを整える。
    /// DLL（dxcompiler / dstorage）は遅延読み込みなので、最初に使う前に bin を探し先へ足せば間に合う。
    /// 作業フォルダは exe の横に Resources/Assets.pack がある時だけ exe の場所へ移す（開発中は VS が Project/ にしているので触らない）
    /// </summary>
    void SetupDistributionLayout() {
        std::wstring exePath(MAX_PATH, L'\0');
        const DWORD length = GetModuleFileNameW(nullptr, exePath.data(), static_cast<DWORD>(exePath.size()));
        if (length == 0 || length >= exePath.size()) {
            return;
        }
        exePath.resize(length);
        const std::filesystem::path exeDir = std::filesystem::path(exePath).parent_path();

        std::error_code ec;
        const std::filesystem::path dllDir = exeDir / kDllDirName;
        if (std::filesystem::is_directory(dllDir, ec)) {
            SetDllDirectoryW(dllDir.c_str());
            // 同じ名前の DLL が読み込み済みなら、dstorage.dll はそれを使う
            const std::filesystem::path coreDll = dllDir / kDStorageCoreDllName;
            if (std::filesystem::exists(coreDll, ec)) {
                LoadLibraryW(coreDll.c_str());
            }
        }
        if (std::filesystem::is_regular_file(exeDir / kDistributionPackPath, ec)) {
            std::filesystem::current_path(exeDir, ec);
        }
    }
}

/// <summary>Windows アプリのエントリーポイント。クラッシュ時のダンプ出力を仕込み、Game を作って終了まで回す</summary>
/// <returns>終了コード（常に 0）</returns>
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    // 最初にクラッシュ時の minidump 出力を仕込む（以降の未捕捉例外で .dmp を残す）
    CrashHandler::Install();

    // DLL と作業フォルダを配布物の置き方に合わせる（遅延読み込みの DLL を使う前に済ませる）
    SetupDistributionLayout();

    std::unique_ptr<Framework> gameInstance = std::make_unique<Game>();

    gameInstance->Run();

    return 0;
}
