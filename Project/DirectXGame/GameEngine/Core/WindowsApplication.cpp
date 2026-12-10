#include "WindowsApplication.h"

#include <algorithm>
#include <cmath>

#ifdef USE_IMGUI

#include "imgui_impl_win32.h"
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(
    HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

#endif // USE_IMGUI

namespace ArcanaEngine {

LRESULT WindowsApplication::WindowProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam){

#ifdef USE_IMGUI

    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wparam, lparam)) {
        return true;
    }

#endif // USE_IMGUI

    // インスタンス取り出し（CreateWindow 時に GWLP_USERDATA に格納）
    auto* self = reinterpret_cast<WindowsApplication*>(
        GetWindowLongPtr(hwnd, GWLP_USERDATA));

    if (msg == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }

    // Alt+Enter / F11：枠なしフルスクリーンの切り替え（押しっぱなしのリピートは無視）
    if (self) {
        const WORD keyFlags = HIWORD(lparam);
        const bool repeat = (keyFlags & KF_REPEAT) != 0;
        if (msg == WM_SYSKEYDOWN && wparam == VK_RETURN && (keyFlags & KF_ALTDOWN) && !repeat) {
            self->ToggleFullscreen();
            return 0;
        }
        if (msg == WM_KEYDOWN && wparam == VK_F11 && !repeat) {
            self->ToggleFullscreen();
            return 0;
        }
    }
    // Alt+Enter のあとに来る WM_SYSCHAR を DefWindowProc に渡すと警告音が鳴るので捨てる
    if (msg == WM_SYSCHAR && wparam == VK_RETURN) {
        return 0;
    }

    // ウィンドウサイズ変更通知
    // 実際の Swapchain リサイズはレンダリングコマンド進行中だと危険なので、
    // ここではフラグだけ立て、メインループの安全な箇所で消費する。
    if (msg == WM_SIZE && self) {
        // SIZE_MINIMIZED 時は width/height = 0 になるため無視
        if (wparam != SIZE_MINIMIZED) {
            int32_t w = LOWORD(lparam);
            int32_t h = HIWORD(lparam);
            if (w > 0 && h > 0 &&
                (w != self->clientWidth_ || h != self->clientHeight_)) {
                self->pendingWidth_ = w;
                self->pendingHeight_ = h;
                self->pendingResize_ = true;
            }
        }
    }

    return DefWindowProc(hwnd, msg, wparam, lparam);
}

void WindowsApplication::Initialize(const wchar_t* title, int iconResourceId){
    wc_.lpfnWndProc = WindowProc;
    wc_.lpszClassName = L"ArcanaEngineWindowClass";
    wc_.hInstance = GetModuleHandle(nullptr);
    wc_.hCursor = LoadCursor(nullptr, IDC_ARROW);

    // アプリが ICON リソースを持っていれば Alt+Tab / タスクバーに反映する。
    // 未指定（0）や読み込み失敗時は nullptr のままで、Windows の既定アイコンになる。
    // WNDCLASS には小さいアイコン用のフィールドが無いので、
    // タイトルバー用はウィンドウ生成後に WM_SETICON で送る。
    HICON iconSmall = nullptr;
    if (iconResourceId != 0) {
        const auto res = MAKEINTRESOURCEW(iconResourceId);
        wc_.hIcon = static_cast<HICON>(LoadImageW(
            wc_.hInstance, res, IMAGE_ICON,
            GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR));
        iconSmall = static_cast<HICON>(LoadImageW(
            wc_.hInstance, res, IMAGE_ICON,
            GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
    }

    RegisterClass(&wc_);

    DWORD windowStyle = WS_OVERLAPPEDWINDOW;

    RECT wrc = { 0,0,kClientWidth,kClientHeight };
    AdjustWindowRect(&wrc, windowStyle, false);

    hwnd_ = CreateWindow(
        wc_.lpszClassName,
        title,
        windowStyle,
        CW_USEDEFAULT, CW_USEDEFAULT,
        wrc.right - wrc.left, wrc.bottom - wrc.top,
        nullptr, nullptr, wc_.hInstance, nullptr
    );
    assert(hwnd_);

    // タイトルバーの小さいアイコン。大きいほうはウィンドウクラス側で設定済み
    if (iconSmall) {
        SendMessageW(hwnd_, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(iconSmall));
    }

    // WindowProc から this を引けるよう紐づけ
    SetWindowLongPtr(hwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));

    ShowWindow(hwnd_, SW_SHOW);
}

bool WindowsApplication::ProcessMessage(){
    MSG msg{};
    // 1フレームで溜まったメッセージを全て捌く。
    // if で1件ずつだとキーボードのオートリピート等でキューが詰まり、
    // WM_MOUSEMOVE が後ろに滞留してマウス座標（＝レティクル）が遅延する。
    while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) {
            return false;
        }
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    return true;
}

bool WindowsApplication::ConsumePendingResize(int32_t& width, int32_t& height) {
    if (!pendingResize_) {
        return false;
    }
    width = pendingWidth_;
    height = pendingHeight_;
    clientWidth_ = pendingWidth_;
    clientHeight_ = pendingHeight_;
    pendingResize_ = false;
    return true;
}

WindowsApplication::OutputRect WindowsApplication::ComputeOutputRect(int32_t clientWidth, int32_t clientHeight) {
    OutputRect rect;
    if (clientWidth <= 0 || clientHeight <= 0) {
        return rect;
    }

    // 縦横どちらかがぴったり収まる倍率。余った方向に黒帯が付く
    const float scale = (std::min)(
        static_cast<float>(clientWidth) / static_cast<float>(kUIWidth),
        static_cast<float>(clientHeight) / static_cast<float>(kUIHeight));
    rect.width = std::round(static_cast<float>(kUIWidth) * scale);
    rect.height = std::round(static_cast<float>(kUIHeight) * scale);
    // 端をピクセルの境目にそろえる（半端な位置だと拡大の絵がにじむ）
    rect.x = std::floor((static_cast<float>(clientWidth) - rect.width) * 0.5f);
    rect.y = std::floor((static_cast<float>(clientHeight) - rect.height) * 0.5f);
    return rect;
}

void WindowsApplication::SetFullscreen(bool fullscreen) {
    if (!hwnd_ || fullscreen == fullscreen_) {
        return;
    }

    if (fullscreen) {
        // 戻すときのために今のスタイルと位置（最大化していたかも含む）を覚える
        windowedStyle_ = GetWindowLong(hwnd_, GWL_STYLE);
        windowedPlacement_.length = sizeof(WINDOWPLACEMENT);
        GetWindowPlacement(hwnd_, &windowedPlacement_);

        // 今ウィンドウがいるモニターいっぱいに、枠なしで広げる
        MONITORINFO monitorInfo{ sizeof(MONITORINFO) };
        GetMonitorInfo(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &monitorInfo);
        const RECT& m = monitorInfo.rcMonitor;
        SetWindowLong(hwnd_, GWL_STYLE, (windowedStyle_ & ~WS_OVERLAPPEDWINDOW) | WS_POPUP);
        SetWindowPos(hwnd_, HWND_TOP, m.left, m.top, m.right - m.left, m.bottom - m.top,
            SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    } else {
        SetWindowLong(hwnd_, GWL_STYLE, windowedStyle_);
        SetWindowPlacement(hwnd_, &windowedPlacement_);
        SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
    fullscreen_ = fullscreen;
}

void WindowsApplication::Finalize(){
    CloseWindow(hwnd_);
}

} // namespace ArcanaEngine
