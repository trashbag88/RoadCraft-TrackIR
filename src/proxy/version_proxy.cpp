// Proxy for version.dll: every export is a one-instruction jump stub
// (version_stubs.asm) into System32's version.dll, so the game and every other
// DLL that uses version.dll see the real thing.

#include "proxy/version_proxy.h"
#include "log.h"

#include <windows.h>
#include <string>

// Keep this list in the same order as the stub table in version_stubs.asm.
static const char* const kForwarded[] = {
    "GetFileVersionInfoA",         // 0
    "GetFileVersionInfoByHandle",  // 1
    "GetFileVersionInfoExA",       // 2
    "GetFileVersionInfoExW",       // 3
    "GetFileVersionInfoSizeA",     // 4
    "GetFileVersionInfoSizeExA",   // 5
    "GetFileVersionInfoSizeExW",   // 6
    "GetFileVersionInfoSizeW",     // 7
    "GetFileVersionInfoW",         // 8
    "VerFindFileA",                // 9
    "VerFindFileW",                // 10
    "VerInstallFileA",             // 11
    "VerInstallFileW",             // 12
    "VerLanguageNameA",            // 13
    "VerLanguageNameW",            // 14
    "VerQueryValueA",              // 15
    "VerQueryValueW",              // 16
};
constexpr size_t kForwardedCount = sizeof(kForwarded) / sizeof(kForwarded[0]);

extern "C" FARPROC g_real_procs[kForwardedCount] = {};

namespace {
HMODULE g_real = nullptr;
}

namespace rctir::proxy {

bool load_real_version() {
    if (g_real) return true;
    wchar_t sys[MAX_PATH];
    UINT n = GetSystemDirectoryW(sys, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return false;
    std::wstring path = std::wstring(sys) + L"\\version.dll";
    g_real = LoadLibraryW(path.c_str());
    if (!g_real) {
        LOG("ERROR: could not load the real version.dll (error %lu)", GetLastError());
        return false;
    }
    int missing = 0;
    for (size_t i = 0; i < kForwardedCount; ++i) {
        g_real_procs[i] = GetProcAddress(g_real, kForwarded[i]);
        if (!g_real_procs[i]) ++missing;
    }
    LOG("Real version.dll loaded; %zu exports forwarded, %d missing", kForwardedCount, missing);
    return true;
}

std::wstring product_name(const std::wstring& file) {
    using SizeFn = DWORD(WINAPI*)(LPCWSTR, LPDWORD);
    using InfoFn = BOOL(WINAPI*)(LPCWSTR, DWORD, DWORD, LPVOID);
    using QueryFn = BOOL(WINAPI*)(LPCVOID, LPCWSTR, LPVOID*, PUINT);
    if (!load_real_version()) return L"";
    auto size_fn = reinterpret_cast<SizeFn>(g_real_procs[7]);
    auto info_fn = reinterpret_cast<InfoFn>(g_real_procs[8]);
    auto query_fn = reinterpret_cast<QueryFn>(g_real_procs[16]);
    if (!size_fn || !info_fn || !query_fn) return L"";
    DWORD dummy = 0, size = size_fn(file.c_str(), &dummy);
    if (!size) return L"";
    std::string buf(size, '\0');
    if (!info_fn(file.c_str(), 0, size, buf.data())) return L"";
    struct Lang { WORD lang, cp; }* langs = nullptr;
    UINT len = 0;
    if (!query_fn(buf.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<LPVOID*>(&langs), &len) || len < sizeof(Lang))
        return L"";
    wchar_t key[64];
    swprintf_s(key, L"\\StringFileInfo\\%04x%04x\\ProductName", langs[0].lang, langs[0].cp);
    wchar_t* name = nullptr;
    if (!query_fn(buf.data(), key, reinterpret_cast<LPVOID*>(&name), &len) || !name) return L"";
    return name;
}

} // namespace rctir::proxy
