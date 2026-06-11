#pragma once

#include <cstdarg>
#include <cstdio>

// ---------------------------------------------------------------------------
// Logging
// ---------------------------------------------------------------------------
// One place for all engine output, replacing scattered printf/fprintf calls.
// info/warn/error prepend a tag and append a newline (so callers pass a bare
// message, no trailing "\n"). raw() forwards verbatim for things that own
// their own formatting, like the startup banner.
//
// The printf-format attribute lets the compiler typecheck the varargs against
// the format string, the same safety std::printf gets.

namespace lews::log {

inline void vlog(std::FILE* out, const char* tag, const char* fmt,
                 std::va_list args) {
    std::fprintf(out, "[lews:%s] ", tag);
    std::vfprintf(out, fmt, args);
    std::fputc('\n', out);
}

inline __attribute__((format(printf, 1, 2)))
void info(const char* fmt, ...) {
    std::va_list a; va_start(a, fmt); vlog(stdout, "INFO", fmt, a); va_end(a);
}

inline __attribute__((format(printf, 1, 2)))
void warn(const char* fmt, ...) {
    std::va_list a; va_start(a, fmt); vlog(stderr, "WARN", fmt, a); va_end(a);
}

inline __attribute__((format(printf, 1, 2)))
void error(const char* fmt, ...) {
    std::va_list a; va_start(a, fmt); vlog(stderr, "ERROR", fmt, a); va_end(a);
}

// Verbatim output, no tag, no trailing newline added.
inline __attribute__((format(printf, 1, 2)))
void raw(const char* fmt, ...) {
    std::va_list a; va_start(a, fmt); std::vprintf(fmt, a); va_end(a);
}

}  // namespace lews::log
