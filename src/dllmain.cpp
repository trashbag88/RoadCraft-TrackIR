#include "camera.h"
#include "display.h"
#include "log.h"
#include "proxy/version_proxy.h"

#include <windows.h>
#include <cwchar>
#include <string>

#ifndef RCTIR_VERSION
#define RCTIR_VERSION "dev"
#endif

namespace {

std::wstring g_dir;  // this DLL's folder, with a trailing backslash

std::wstring module_path(HMODULE mod) {
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(mod, path, MAX_PATH);
    return std::wstring(path, n);
}

std::wstring dir_of(const std::wstring& p) {
    size_t slash = p.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L".\\" : p.substr(0, slash + 1);
}

struct FindWin { DWORD pid; HWND best; LONG area; };
BOOL CALLBACK enum_win(HWND h, LPARAM lp) {
    auto* f = reinterpret_cast<FindWin*>(lp);
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid != f->pid || !IsWindowVisible(h) || GetWindow(h, GW_OWNER)) return TRUE;
    RECT r;
    GetWindowRect(h, &r);
    LONG area = (r.right - r.left) * (r.bottom - r.top);
    if (area > f->area) { f->best = h; f->area = area; }
    return TRUE;
}
HWND find_game_window() {
    FindWin f{GetCurrentProcessId(), nullptr, 0};
    EnumWindows(enum_win, reinterpret_cast<LPARAM>(&f));
    return f.best;
}

// Both mods turn the same game camera, so only one may act. RoadCraft VR (dxgi.dll in the
// game folder, ProductName "RoadCraft VR") wins: this mod then does nothing at all.
bool vr_mod_loaded() {
    HMODULE dxgi = GetModuleHandleW(L"dxgi.dll");
    if (!dxgi) return false;
    std::wstring path = module_path(dxgi);
    if (_wcsicmp(dir_of(path).c_str(), g_dir.c_str()) != 0) return false;  // System32's: no mod
    std::wstring name = rctir::proxy::product_name(path);
    LOG("dxgi.dll in the game folder: \"%ls\"", name.c_str());
    return name == L"RoadCraft VR";
}

// RoadCraft_TrackIR.ini DisplayMode: Borderless (default), Fullscreen or Game.
int display_mode() {
    wchar_t v[32];
    GetPrivateProfileStringW(L"TrackIR", L"DisplayMode", L"Borderless", v, 32, (g_dir + L"RoadCraft_TrackIR.ini").c_str());
    if (!_wcsicmp(v, L"Fullscreen")) return 2;
    if (!_wcsicmp(v, L"Game")) return 0;
    return 1;
}

DWORD WINAPI worker(LPVOID) {
    // The game's code is unpacked by the Steam wrapper before the game makes its window.
    HWND win = nullptr;
    for (int i = 0; i < 12000 && !win; ++i) {  // up to 10 minutes; soon after it appears
        Sleep(50);
        win = find_game_window();
    }
    if (!win) {
        LOG("no game window after 10 minutes - giving up");
        return 0;
    }
    LOG("game window %p found", win);
    if (vr_mod_loaded()) {
        LOG("RoadCraft VR is installed (dxgi.dll) and owns the camera - RoadCraft TrackIR stays OFF this run. "
            "Use Switch-RoadCraftMod.ps1 -Mode TrackIR to play with TrackIR.");
        return 0;
    }
    rctir::display::install(display_mode());
    Sleep(1000);
    for (int i = 0; i < 10; ++i) {
        if (rctir::camera::install(find_game_window() ? find_game_window() : win)) {
            LOG("ready: head look runs in the cockpit; End = cockpit mouse look off/on; see RoadCraft_TrackIR.ini");
            return 0;
        }
        Sleep(3000);
    }
    LOG("game code not found - RoadCraft TrackIR is OFF (game updated? the log above says which part)");
    return 0;
}

} // namespace

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        // version.dll is used by more than the game: be the real one first.
        rctir::proxy::load_real_version();
        std::wstring exe = module_path(nullptr);
        const wchar_t* base = std::wcsrchr(exe.c_str(), L'\\');
        base = base ? base + 1 : exe.c_str();
        if (_wcsicmp(base, L"Roadcraft - Retail.exe") != 0) return TRUE;  // launcher, editor, crash reporter

        g_dir = dir_of(module_path(inst));
        rctir::log::init(g_dir + L"roadcraft_trackir.log");
        LOG("RoadCraft TrackIR %s loaded (pid %lu)", RCTIR_VERSION, GetCurrentProcessId());
        if (HANDLE t = CreateThread(nullptr, 0, worker, nullptr, 0, nullptr)) CloseHandle(t);
    }
    return TRUE;
}
