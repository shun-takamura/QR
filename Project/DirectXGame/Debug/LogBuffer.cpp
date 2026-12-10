#include "LogBuffer.h"
#include <chrono>
#include <iomanip>
#include <sstream>

namespace ArcanaEngine {

namespace {
    // 1 秒のミリ秒の数
    constexpr int kMillisecondsPerSecond = 1000;
    // 時刻のミリ秒の桁数
    constexpr int kMillisecondDigits = 3;
}

LogBuffer* LogBuffer::GetInstance() {
    static LogBuffer sInstance;
    return &sInstance;
}

void LogBuffer::Add(const std::string& message, Level level) {
    std::lock_guard<std::mutex> lock(mutex_);

    LogEntry entry;
    entry.level = level;
    entry.message = message;
    entry.timestamp = GetCurrentTimestamp();

    logs_.push_back(entry);

    // 最大数を超えたら古いログを削除
    while (logs_.size() > maxLogs_) {
        logs_.erase(logs_.begin());
    }
}

void LogBuffer::Clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    logs_.clear();
}

std::string LogBuffer::GetCurrentTimestamp() const {
    auto now = std::chrono::system_clock::now();
    auto time = std::chrono::system_clock::to_time_t(now);
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        now.time_since_epoch()) % kMillisecondsPerSecond;

    std::tm localTime;
    localtime_s(&localTime, &time);

    std::ostringstream oss;
    oss << std::put_time(&localTime, "%H:%M:%S");
    oss << '.' << std::setfill('0') << std::setw(kMillisecondDigits) << ms.count();

    return oss.str();
}

} // namespace ArcanaEngine
