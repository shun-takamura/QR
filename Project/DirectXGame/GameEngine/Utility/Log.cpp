#include "Log.h"
#include <Windows.h>
#include "SessionLogger.h"

namespace ArcanaEngine {

void Log(const std::string& message) {
    OutputDebugStringA(message.c_str());
    // 一般INFO（KPI・診断など）はセッションログへ集約する
    SessionLogger::GetInstance()->Write(
        SessionLogger::Category::kSession, SessionLogger::Level::kInfo, message);
}

} // namespace ArcanaEngine
