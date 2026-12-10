#include "Debug.h"
#include <dxgidebug.h>
#include <Windows.h>
#include <wrl.h>
#include "SessionLogger.h"

namespace ArcanaEngine {

#pragma comment(lib, "dxguid.lib")

namespace Debug {

    void Log(const std::string& message) {
        // ImGui用のバッファに追加
        LogBuffer::GetInstance()->Add(message, LogBuffer::Level::kInfo);

        // Visual Studioの出力ウィンドウにも出力
        OutputDebugStringA(("[Info] " + message + "\n").c_str());

        // セッションログ（session.log）にも残す
        SessionLogger::GetInstance()->Write(
            SessionLogger::Category::kSession, SessionLogger::Level::kInfo, message);
    }

    void LogWarning(const std::string& message) {
        // ImGui用のバッファに追加
        LogBuffer::GetInstance()->Add(message, LogBuffer::Level::kWarning);

        // Visual Studioの出力ウィンドウにも出力
        OutputDebugStringA(("[Warning] " + message + "\n").c_str());

        // 警告以上はエラーログ（error.log）へ
        SessionLogger::GetInstance()->Write(
            SessionLogger::Category::kError, SessionLogger::Level::kWarn, message);
    }

    void LogError(const std::string& message) {
        // ImGui用のバッファに追加
        LogBuffer::GetInstance()->Add(message, LogBuffer::Level::kError);

        // Visual Studioの出力ウィンドウにも出力
        OutputDebugStringA(("[Error] " + message + "\n").c_str());

        // エラーログ（error.log）へ
        SessionLogger::GetInstance()->Write(
            SessionLogger::Category::kError, SessionLogger::Level::kError, message);
    }

}

} // namespace ArcanaEngine
