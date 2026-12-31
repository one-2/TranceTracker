// An empty file except on Android. pt-bench and render_ptp are static programs there.
#if defined(__ANDROID__)
// The NDK has no static liblog. The engine's log lines go to stderr here; only errors are kept.
#include <android/log.h>
#include <cstdarg>
#include <cstdio>
extern "C" int __android_log_print(int prio, const char* tag, const char* fmt, ...) {
    if (prio < ANDROID_LOG_ERROR) return 0;
    va_list args;
    va_start(args, fmt);
    std::fprintf(stderr, "[%s] ", tag);
    std::vfprintf(stderr, fmt, args);
    std::fputc('\n', stderr);
    va_end(args);
    return 0;
}
#endif
