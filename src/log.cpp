#include "log.h"

#include <windows.h>
#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <share.h>

namespace rctir::log {

namespace {
std::mutex g_mutex;
FILE* g_file = nullptr;
FILE* g_live = nullptr;
std::wstring g_live_path;
bool g_live_tried = false;
} // namespace

void init(const std::wstring& path) {
    std::lock_guard lock(g_mutex);
    if (g_file) return;
    std::wstring prev = path;
    size_t dot = prev.rfind(L'.');
    prev.insert(dot == std::wstring::npos ? prev.size() : dot, L".previous");
    MoveFileExW(path.c_str(), prev.c_str(), MOVEFILE_REPLACE_EXISTING);
    g_file = _wfsopen(path.c_str(), L"w", _SH_DENYWR);  // readable while the game runs
    size_t slash = path.find_last_of(L"\\/");
    g_live_path = (slash == std::wstring::npos ? L"" : path.substr(0, slash + 1)) + L"roadcraft_trackir_live.log";
}

void live(const char* fmt, ...) {
    char msg[1024];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(msg, sizeof(msg), fmt, args);
    va_end(args);
    std::lock_guard lock(g_mutex);
    if (!g_live && !g_live_tried) {
        g_live_tried = true;
        if (!g_live_path.empty()) g_live = _wfsopen(g_live_path.c_str(), L"w", _SH_DENYWR);
    }
    if (!g_live) return;
    std::fprintf(g_live, "%s\n", msg);
    std::fflush(g_live);
}

void shutdown() {
    std::lock_guard lock(g_mutex);
    if (g_file) {
        std::fclose(g_file);
        g_file = nullptr;
    }
    if (g_live) {
        std::fclose(g_live);
        g_live = nullptr;
    }
}

void write(const char* fmt, ...) {
    char msg[2048];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(msg, sizeof(msg), fmt, args);
    va_end(args);
#ifdef RCTIR_PROBE
    std::printf("\n[log] %s\n", msg);
#else
    SYSTEMTIME t;
    GetLocalTime(&t);
    std::lock_guard lock(g_mutex);
    if (!g_file) return;
    std::fprintf(g_file, "[%02u:%02u:%02u.%03u] [%5lu] %s\n", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds,
                 GetCurrentThreadId(), msg);
    std::fflush(g_file);
#endif
}

} // namespace rctir::log
