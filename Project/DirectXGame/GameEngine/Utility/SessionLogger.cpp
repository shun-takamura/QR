#include "SessionLogger.h"

#include <chrono>
#include <iomanip>
#include <sstream>
#include <filesystem>

#include "CrashHandler.h"

namespace ArcanaEngine {

namespace {
    // 1 秒のミリ秒数
    constexpr int kMsPerSecond = 1000;
    // 時刻のミリ秒の桁数
    constexpr int kMillisecondDigits = 3;

    /// <summary>カテゴリの出力ファイル名</summary>
    /// <param name="c">カテゴリ</param>
    /// <returns>ファイル名（"input.log" 等）</returns>
    const char* CategoryFileName(SessionLogger::Category c) {
        switch (c) {
        case SessionLogger::Category::kInput:   return "input.log";
        case SessionLogger::Category::kState:   return "state.log";
        case SessionLogger::Category::kEvent:   return "event.log";
        case SessionLogger::Category::kGfx:     return "gfx.log";
        case SessionLogger::Category::kError:   return "error.log";
        case SessionLogger::Category::kSession: return "session.log";
        case SessionLogger::Category::kProfile: return "profile.log";
        default:                               return "unknown.log";
        }
    }

    /// <summary>レコードに書くカテゴリの表記</summary>
    /// <param name="c">カテゴリ</param>
    /// <returns>表記（"INPUT" 等）</returns>
    const char* CategoryTag(SessionLogger::Category c) {
        switch (c) {
        case SessionLogger::Category::kInput:   return "INPUT";
        case SessionLogger::Category::kState:   return "STATE";
        case SessionLogger::Category::kEvent:   return "EVENT";
        case SessionLogger::Category::kGfx:     return "GFX";
        case SessionLogger::Category::kError:   return "ERROR";
        case SessionLogger::Category::kSession: return "SESSION";
        case SessionLogger::Category::kProfile: return "PROFILE";
        default:                               return "UNKNOWN";
        }
    }

    /// <summary>レコードに書くレベルの表記</summary>
    /// <param name="l">レベル</param>
    /// <returns>表記（"INFO" 等）</returns>
    const char* LevelTag(SessionLogger::Level l) {
        switch (l) {
        case SessionLogger::Level::kCritical: return "CRITICAL";
        case SessionLogger::Level::kError:    return "ERROR";
        case SessionLogger::Level::kWarn:     return "WARN";
        case SessionLogger::Level::kInfo:     return "INFO";
        case SessionLogger::Level::kDebug:    return "DEBUG";
        case SessionLogger::Level::kTrace:    return "TRACE";
        default:                             return "?";
        }
    }

    /// <summary>今の時刻をレコード用の文字列にする</summary>
    /// <returns>HH:MM:SS.mmm</returns>
    std::string TimeStamp() {
        const auto now = std::chrono::system_clock::now();
        const auto t = std::chrono::system_clock::to_time_t(now);
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            now.time_since_epoch()) % kMsPerSecond;

        std::tm lt;
        localtime_s(&lt, &t);

        std::ostringstream oss;
        oss << std::put_time(&lt, "%H:%M:%S")
            << '.' << std::setfill('0') << std::setw(kMillisecondDigits) << ms.count();
        return oss.str();
    }

    /// <summary>今の時刻をセッションフォルダ名用の文字列にする</summary>
    /// <returns>YYYY-MM-DD_HHMMSS</returns>
    std::string FolderStamp() {
        const auto now = std::chrono::system_clock::now();
        const auto t = std::chrono::system_clock::to_time_t(now);
        std::tm lt;
        localtime_s(&lt, &t);
        std::ostringstream oss;
        oss << std::put_time(&lt, "%Y-%m-%d_%H%M%S");
        return oss.str();
    }
}

SessionLogger* SessionLogger::GetInstance() {
    static SessionLogger sInstance;
    return &sInstance;
}

SessionLogger::~SessionLogger() {
    Finalize();
}

void SessionLogger::Initialize() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (initialized_) {
        return;
    }

    // デフォルトの最低レベル: Debugビルドは全開(Trace)、Releaseはエラー以上(Error)。
    // Critical だけに絞ると「なぜ落ちたのか」がログに残らず原因究明ができないため、
    // 頻度の低い Error までは配布ビルドでも記録する。
#ifdef _DEBUG
    const Level defaultLevel = Level::kTrace;
#else
    const Level defaultLevel = Level::kError;
#endif
    minLevels_.fill(defaultLevel);
#ifdef USE_ARC_PROFILER
    // ArcanaProfiler の区間集計（TRACE）は計測用ビルド（Development）でも残す。Release は USE_ARC_PROFILER 未定義なので影響なし
    minLevels_[static_cast<size_t>(Category::kProfile)] = Level::kTrace;
#endif

    sessionDir_ = std::string("Logs/") + FolderStamp();

    std::error_code ec;
    std::filesystem::create_directories(sessionDir_, ec);

    for (size_t i = 0; i < kCategoryCount; ++i) {
        const std::string path =
            sessionDir_ + "/" + CategoryFileName(static_cast<Category>(i));
        files_[i].open(path, std::ios::out | std::ios::trunc);
    }

    // クラッシュダンプの出力先を、このセッションフォルダに向ける
    CrashHandler::SetDumpDir(sessionDir_);

    initialized_ = true;
}

void SessionLogger::Write(Category category, Level level, const std::string& message) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!initialized_) {
        return;
    }

    const size_t idx = static_cast<size_t>(category);
    // 「出力する最低レベル」より深刻でない(=値が大きい)ものは捨てる
    if (static_cast<int>(level) > static_cast<int>(minLevels_[idx])) {
        return;
    }

    std::ofstream& out = files_[idx];
    if (!out.is_open()) {
        return;
    }

    // 末尾の改行は1行1レコードの整形のため取り除く
    std::string body = message;
    while (!body.empty() && (body.back() == '\n' || body.back() == '\r')) {
        body.pop_back();
    }

    out << TimeStamp() << ' ' << CategoryTag(category) << ' '
        << LevelTag(level) << ' ' << body << '\n';
    out.flush();
}

void SessionLogger::SetCategoryLevel(Category category, Level minLevel) {
    std::lock_guard<std::mutex> lock(mutex_);
    minLevels_[static_cast<size_t>(category)] = minLevel;
}

void SessionLogger::Finalize() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!initialized_) {
        return;
    }
    for (auto& f : files_) {
        if (f.is_open()) {
            f.flush();
            f.close();
        }
    }
    initialized_ = false;
}

} // namespace ArcanaEngine
