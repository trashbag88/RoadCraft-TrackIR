// Cockpit mouse look off: zero the mouse's movement in raw input reads (see input.h).
// The hooks are RoadCraft VR's (src/hooks/input_block.cpp), cut down to mouse movement.

#include "input.h"
#include "log.h"

#include <windows.h>
#include <MinHook.h>
#include <atomic>

namespace rctir::input {

namespace {

typedef unsigned __int64 QWORD;  // NEXTRAWINPUTBLOCK uses it; the SDK leaves it undefined

std::atomic<bool> g_blocked{false};
std::atomic<ULONGLONG> g_blocked_ms{0};  // last time the camera said "block"

// Only while the cockpit view is being drawn: if it stops (loading, a menu that skips the
// main view), the mouse is the game's again within a quarter of a second.
bool blocking() {
    return g_blocked.load(std::memory_order_relaxed) && GetTickCount64() - g_blocked_ms.load(std::memory_order_relaxed) < 250;
}
std::atomic<unsigned> g_count{0};

void still(RAWINPUT* r) {
    if (r->header.dwType != RIM_TYPEMOUSE) return;
    if (r->data.mouse.lLastX || r->data.mouse.lLastY) g_count.fetch_add(1, std::memory_order_relaxed);
    r->data.mouse.lLastX = r->data.mouse.lLastY = 0;
}

using GetRawInputData_t = UINT(WINAPI*)(HRAWINPUT, UINT, LPVOID, PUINT, UINT);
using GetRawInputBuffer_t = UINT(WINAPI*)(PRAWINPUT, PUINT, UINT);
GetRawInputData_t o_rid = nullptr;
GetRawInputBuffer_t o_rib = nullptr;

UINT WINAPI hk_rid(HRAWINPUT h, UINT cmd, LPVOID data, PUINT size, UINT hdr) {
    UINT r = o_rid(h, cmd, data, size, hdr);
    if (cmd == RID_INPUT && blocking() && data && r != UINT(-1) &&
        r >= sizeof(RAWINPUTHEADER) + sizeof(RAWMOUSE))
        still(static_cast<RAWINPUT*>(data));
    return r;
}

UINT WINAPI hk_rib(PRAWINPUT data, PUINT size, UINT hdr) {
    UINT n = o_rib(data, size, hdr);
    if (data && n != UINT(-1) && n > 0 && blocking()) {
        RAWINPUT* r = data;
        for (UINT i = 0; i < n; ++i) {
            still(r);
            r = NEXTRAWINPUTBLOCK(r);
        }
    }
    return n;
}

} // namespace

void install() {
    struct { const char* name; void* detour; void** orig; } hooks[] = {
        {"GetRawInputData", reinterpret_cast<void*>(&hk_rid), reinterpret_cast<void**>(&o_rid)},
        {"GetRawInputBuffer", reinterpret_cast<void*>(&hk_rib), reinterpret_cast<void**>(&o_rib)},
    };
    for (auto& h : hooks) {
        void* target = nullptr;
        MH_STATUS s = MH_CreateHookApiEx(L"user32", h.name, h.detour, h.orig, &target);
        if (s == MH_OK) s = MH_EnableHook(target);
        LOG("mouse look: hook %s %s", h.name, MH_StatusToString(s));
    }
}

void set_mouse_blocked(bool blocked) {
    if (blocked) g_blocked_ms.store(GetTickCount64(), std::memory_order_relaxed);
    if (g_blocked.exchange(blocked) != blocked)
        LOG("mouse look: game mouse movement %s", blocked ? "BLOCKED (cockpit, mouse look off)" : "passes");
}

unsigned blocked_count() { return g_count.load(); }

} // namespace rctir::input
