// Pseudo Scaler 86 - minimal logging
#pragma once
#include <cstdio>
#include <cstdarg>

namespace vp {

enum class LogLevel { Error = 0, Warn = 1, Info = 2, Debug = 3 };

inline LogLevel& log_level() { static LogLevel l = LogLevel::Info; return l; }
// optional copy of the log in a file (the desktop frontend writes ps86.log)
inline std::FILE*& log_file() { static std::FILE* f = nullptr; return f; }

inline void logf(LogLevel lvl, const char* fmt, ...)
{
    if (static_cast<int>(lvl) > static_cast<int>(log_level())) return;
    static const char* tags[] = { "error", "warn", "info", "debug" };
    std::fprintf(stderr, "[%s] ", tags[static_cast<int>(lvl)]);
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(stderr, fmt, ap);
    va_end(ap);
    std::fputc('\n', stderr);
    if (std::FILE* f = log_file()) {
        std::fprintf(f, "[%s] ", tags[static_cast<int>(lvl)]);
        va_start(ap, fmt);
        std::vfprintf(f, fmt, ap);
        va_end(ap);
        std::fputc('\n', f);
        std::fflush(f);
    }
}

} // namespace vp

#define VP_ERROR(...) ::vp::logf(::vp::LogLevel::Error, __VA_ARGS__)
#define VP_WARN(...)  ::vp::logf(::vp::LogLevel::Warn, __VA_ARGS__)
#define VP_INFO(...)  ::vp::logf(::vp::LogLevel::Info, __VA_ARGS__)
#define VP_DEBUG(...) ::vp::logf(::vp::LogLevel::Debug, __VA_ARGS__)
