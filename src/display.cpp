// FULL SCREEN ON THE MAIN MONITOR, WITHOUT TOUCHING THE VR SETUP.
//
// RoadCraft keeps one set of display settings (saved in its encrypted settings, which we
// leave alone). For VR they are Windowed at the headset's size, far
// taller than a monitor. So while TrackIR runs, every time the game applies its
// display settings - the renderer's apply, the one place that reads them to size the
// window, swapchain and render targets - the window mode in the settings object is set
// to Borderless (or Fullscreen) on the main monitor for that call, and the game's own
// values are put back straight after. The game draws full screen; what it would save is
// still the VR setup, so going back to VR needs nothing.
//
// Pieces found by code pattern, as RoadCraft VR's live_resolution.cpp finds them
// (2026-12-01/03): the renderer's apply contains "mov r15d,[rax+24h]; mov r12d,[rax+28h]"
// (windowed width/height) after "mov rax,[rip+X]" (the settings object). Settings object:
// +0x18 monitor, +0x1C/+0x20 fullscreen size, +0x24/+0x28 windowed size, +0x34 mode
// (0 windowed, 1 borderless = the monitor's size, 2 fullscreen = nearest display mode).
// The game object's "display settings changed" byte (+0x7344AB) makes the game re-apply.

#include "display.h"
#include "game_addresses.h"
#include "log.h"

#include <windows.h>
#include <MinHook.h>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <vector>

namespace rctir::display {

namespace {

constexpr uint32_t kMonitor = 0x18, kFullW = 0x1C, kFullH = 0x20, kWinW = 0x24, kWinH = 0x28, kMode = 0x34;
constexpr uint32_t kOldFlag = 0x7344AB;
constexpr size_t kSpan = kMode + 4 - kMonitor;  // the bytes we may change, put back after each apply

int g_mode = 1;
uintptr_t g_apply = 0, g_settings_ptr = 0, g_game_ptr = 0;
uint32_t g_flag = 0;
std::vector<uintptr_t> g_settings_cands;
std::atomic<int> g_applies{0};
std::atomic<bool> g_gave_up{false};

bool rip_load(uintptr_t at, uint8_t modrm, uintptr_t& target) {
    uint8_t b[7];
    if (!game::safe_copy(b, reinterpret_cast<const void*>(at), 7)) return false;
    if (b[0] != 0x48 || b[1] != 0x8B || b[2] != modrm) return false;
    int32_t disp;
    std::memcpy(&disp, b + 3, 4);
    target = at + 7 + int64_t(disp);
    return true;
}

uint8_t* object_at(uintptr_t ptr_addr) {
    uint8_t* obj = nullptr;
    if (!ptr_addr || !game::safe_copy(&obj, reinterpret_cast<const void*>(ptr_addr), 8)) return nullptr;
    return obj;
}

bool looks_like_settings(uintptr_t ptr_addr) {
    uint8_t* obj = object_at(ptr_addr);
    int32_t v[5] = {};
    if (!obj || !game::safe_copy(v, obj + kWinW, sizeof(v))) return false;
    int mode = v[(kMode - kWinW) / 4];
    return v[0] >= 320 && v[0] <= 16384 && v[1] >= 200 && v[1] <= 16384 && mode >= 0 && mode <= 2;
}

uint8_t* settings() {
    if (!g_settings_ptr)
        for (uintptr_t c : g_settings_cands)
            if (looks_like_settings(c)) {
                g_settings_ptr = c;
                uint8_t* s = object_at(c);
                int32_t v[8];
                if (game::safe_copy(v, s + kMonitor, sizeof(v)))
                    LOG("display: the game's saved settings - mode %d (%s), windowed %dx%d, fullscreen %dx%d, monitor %d "
                        "(these stay as they are)", v[7], v[7] == 0 ? "windowed" : v[7] == 1 ? "borderless" : "fullscreen",
                        v[3], v[4], v[1], v[2], v[0]);
                break;
            }
    return object_at(g_settings_ptr);
}

void primary_size(int& w, int& h) {
    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &dm)) {  // physical pixels, any DPI setting
        w = int(dm.dmPelsWidth);
        h = int(dm.dmPelsHeight);
    } else {
        w = GetSystemMetrics(SM_CXSCREEN);
        h = GetSystemMetrics(SM_CYSCREEN);
    }
}

using Apply_t = uintptr_t(__fastcall*)(uintptr_t, uintptr_t, uintptr_t, uintptr_t);
Apply_t o_apply = nullptr;

uintptr_t __fastcall hk_apply(uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d) {
    uint8_t* s = g_gave_up.load() ? nullptr : settings();
    uint8_t saved[kSpan];
    bool changed = false;
    if (s && game::safe_copy(saved, s + kMonitor, kSpan)) {
        // A game that re-applied over and over would mean this fights something: stop.
        static ULONGLONG s_window = 0;
        static int s_in_window = 0;
        ULONGLONG now = GetTickCount64();
        if (now - s_window > 10000) { s_window = now; s_in_window = 0; }
        if (++s_in_window > 20) {
            g_gave_up = true;
            LOG("display: the game applied its display settings 20 times in 10 s - full-screen override OFF");
        } else {
            int w, h;
            primary_size(w, h);
            int32_t mode = g_mode;
            __try {
                std::memcpy(s + kMode, &mode, 4);
                if (g_mode == 2) {
                    std::memcpy(s + kFullW, &w, 4);
                    std::memcpy(s + kFullH, &h, 4);
                }
                changed = true;
            } __except (EXCEPTION_EXECUTE_HANDLER) {
            }
            if (g_applies++ < 10)
                LOG("display: the game applies its display settings - drawn %s on the main monitor (%dx%d) this time; "
                    "its saved windowed setup is put back after", g_mode == 1 ? "borderless" : "fullscreen", w, h);
        }
    }
    uintptr_t r = o_apply(a, b, c, d);
    if (changed) {
        __try {
            std::memcpy(s + kMonitor, saved, kSpan);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
    return r;
}

bool find_pieces() {
    auto reads = game::find_all("44 8B 78 24 44 8B 60 28", 4);  // mov r15d,[rax+24h]; mov r12d,[rax+28h]
    if (reads.size() != 1) {
        LOG("display: the renderer's size code found %zu times, not once - full-screen override OFF", reads.size());
        return false;
    }
    g_apply = game::function_start(reads[0]);
    if (!g_apply || reads[0] - g_apply > 0x4000) {
        LOG("display: the renderer's apply not found - full-screen override OFF");
        return false;
    }
    for (uintptr_t at = g_apply; at < reads[0]; ++at) {
        uintptr_t t = 0;
        if (rip_load(at, 0x05, t)) g_settings_cands.push_back(t);  // mov rax, [rip+X]
    }
    if (g_settings_cands.empty()) {
        LOG("display: the display settings not found - full-screen override OFF");
        return false;
    }
    char pat[64];
    std::snprintf(pat, sizeof(pat), "48 8B 0D ?? ?? ?? ?? 80 B9 %02X %02X %02X %02X 00", kOldFlag & 0xFF,
                  (kOldFlag >> 8) & 0xFF, (kOldFlag >> 16) & 0xFF, kOldFlag >> 24);
    auto flags = game::find_all(pat, 4);
    if (flags.size() == 1 && rip_load(flags[0], 0x0D, g_game_ptr))
        game::safe_copy(&g_flag, reinterpret_cast<const void*>(flags[0] + 9), 4);
    else
        LOG("display: the game's \"display settings changed\" test found %zu times - the override starts at the "
            "game's next own apply", flags.size());
    return true;
}

// If the game applied its settings before the hook went in, ask it to apply them again.
DWORD WINAPI nudge(LPVOID) {
    for (int i = 0; i < 120 && g_applies.load() == 0; ++i) {
        Sleep(500);
        if (g_applies.load() || !g_game_ptr || !g_flag || i < 4 || !settings()) continue;
        uint8_t* game_obj = object_at(g_game_ptr);
        if (!game_obj) continue;
        uint8_t one = 1;
        __try {
            std::memcpy(game_obj + g_flag, &one, 1);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return 0;
        }
        LOG("display: asked the game to re-apply its display settings (so it goes full screen)");
        Sleep(3000);
    }
    return 0;
}

} // namespace

void install(int mode) {
    g_mode = mode;
    if (mode != 1 && mode != 2) {
        LOG("display: DisplayMode=Game - the game's own display settings are used");
        return;
    }
    if (!find_pieces()) return;
    MH_STATUS s = MH_Initialize();
    if (s != MH_OK && s != MH_ERROR_ALREADY_INITIALIZED) return;
    s = MH_CreateHook(reinterpret_cast<void*>(g_apply), reinterpret_cast<void*>(&hk_apply), reinterpret_cast<void**>(&o_apply));
    if (s == MH_OK) s = MH_EnableHook(reinterpret_cast<void*>(g_apply));
    LOG("hook renderer apply (exe+0x%llX): %s", (unsigned long long)(g_apply - game::exe_base()), MH_StatusToString(s));
    if (s != MH_OK) return;
    if (HANDLE t = CreateThread(nullptr, 0, nudge, nullptr, 0, nullptr)) CloseHandle(t);
}

} // namespace rctir::display
