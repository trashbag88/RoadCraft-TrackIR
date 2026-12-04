// HEAD LOOK ON THE GAME CAMERA.
//
// Taken from RoadCraft VR's src/hooks/camera_hook.cpp (the AddView override that its
// headset view uses, in the cockpit and in third person alike), without the headset:
// no OpenXR, stereo eyes, Synched Sequential camera hold, mirrors, DLSS or warp.
//
// The game builds each render view from a camera object with AddView. For the MAIN view
// only, the camera object's basis, position and every copy of its view / view*proj
// matrices are turned and moved by the TrackIR pose, AddView builds the view (planes,
// corners, culling) from that, and the camera object is put back straight after. The
// game's own camera logic never sees the change: only the picture does.

#include "camera.h"
#include "game_addresses.h"
#include "input.h"
#include "log.h"
#include "trackir.h"

#include <windows.h>
#include <intrin.h>
#include <MinHook.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>

namespace rctir::camera {

namespace {

// ---- math (row-major, row vectors: p' = p * M, as the game uses) -------------------
struct V3 { float x, y, z; };
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float len(V3 a) { return std::sqrt(dot(a, a)); }
V3 norm(V3 a) { float l = len(a); return l > 1e-6f ? a * (1.0f / l) : a; }

struct M4 { float m[4][4]; };
M4 load_m4(const uint8_t* p) { M4 r; std::memcpy(r.m, p, 64); return r; }
void store_m4(uint8_t* p, const M4& r) { std::memcpy(p, r.m, 64); }
M4 mul(const M4& a, const M4& b) {
    M4 r{};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            r.m[i][j] = a.m[i][0] * b.m[0][j] + a.m[i][1] * b.m[1][j] + a.m[i][2] * b.m[2][j] + a.m[i][3] * b.m[3][j];
    return r;
}
M4 view_from(V3 rt, V3 u, V3 f, V3 p) {
    return {{{rt.x, u.x, f.x, 0}, {rt.y, u.y, f.y, 0}, {rt.z, u.z, f.z, 0}, {-dot(rt, p), -dot(u, p), -dot(f, p), 1}}};
}
M4 world_from(V3 rt, V3 u, V3 f, V3 p) {
    return {{{rt.x, rt.y, rt.z, 0}, {u.x, u.y, u.z, 0}, {f.x, f.y, f.z, 0}, {p.x, p.y, p.z, 1}}};
}
bool unit_basis(const V3& u, const V3& f) {
    return std::fabs(len(u) - 1) < 0.01f && std::fabs(len(f) - 1) < 0.01f && std::fabs(dot(u, f)) < 0.01f;
}

// Quaternion (x, y, z, w) helpers, OpenXR axes (x right, y up, -z forward).
struct Q { float x, y, z, w; };
Q qmul(Q a, Q b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
V3 qrot(Q q, V3 v) {
    V3 qv{q.x, q.y, q.z};
    V3 t = cross(qv, v) * 2.0f;
    return v + t * q.w + cross(qv, t);
}

// ---- the view table and its slots (RoadCraft VR's measurements) ---------------------
constexpr size_t kTableCount = 0x2AC08;
constexpr size_t kTableFirst = 8;
constexpr size_t kViewStride = 0xAB0;
constexpr size_t kViewCopies[] = {0x84, 0x3EC, 0x904};
constexpr size_t kViewProj[] = {0x56C, 0x5AC, 0x784, 0x804, 0x944, 0x984};
constexpr size_t kViewRotOnly = 0x42C;
constexpr size_t kRotViewProj[] = {0x62C, 0x66C, 0x744, 0x7C4};

game::Addresses g_addr;
HWND g_hwnd = nullptr;

using AddView_t = uint64_t(__fastcall*)(uint8_t* table, uint8_t* cam, uint64_t, uint64_t, uint64_t, uint64_t,
                                        uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t,
                                        uint64_t, uint64_t, uint64_t);
AddView_t o_add_view = nullptr;
using TableCopy_t = void*(__fastcall*)(uint8_t* dst, const uint8_t* src);
TableCopy_t o_table_copy = nullptr;

// ---- where the camera object keeps its basis and derived matrices -------------------
constexpr size_t kCamSearch = 0x1000;
int g_cam_rt = -1, g_cam_up = -1, g_cam_fwd = -1;
int g_discover_tries = 0;
constexpr int kMaxCamMats = 16;
int g_cam_view[kMaxCamMats], g_cam_view_n = 0;    // view matrices (with translation)
int g_cam_rview[kMaxCamMats], g_cam_rview_n = 0;  // rotation-only view matrices
int g_cam_vp[kMaxCamMats], g_cam_vp_n = 0;        // view x proj
int g_cam_rvp[kMaxCamMats], g_cam_rvp_n = 0;      // rotation-only view x proj
uintptr_t g_main_add_view_ret = 0;

bool safe_read(void* dst, const void* src, size_t n) {
    __try { std::memcpy(dst, src, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

int find_v3(const uint8_t* buf, size_t size, V3 v) {
    for (size_t o = 0; o + 12 <= size; o += 4) {
        V3 c;
        std::memcpy(&c, buf + o, 12);
        if (std::fabs(c.x - v.x) < 1e-5f && std::fabs(c.y - v.y) < 1e-5f && std::fabs(c.z - v.z) < 1e-5f) return int(o);
    }
    return -1;
}

void discover_camera_layout(const uint8_t* cam, const uint8_t* slot) {
    static uint8_t buf[kCamSearch];
    if (!safe_read(buf, cam, kCamSearch)) { LOG("AddView: camera object unreadable"); return; }
    V3 rt, u, f, p;
    std::memcpy(&rt, slot + 0x44, 12);
    std::memcpy(&u, slot + 0x54, 12);
    std::memcpy(&f, slot + 0x64, 12);
    std::memcpy(&p, slot + 0x74, 12);
    int ort = find_v3(buf, kCamSearch, rt), ou = find_v3(buf, kCamSearch, u), of = find_v3(buf, kCamSearch, f),
        op = find_v3(buf, kCamSearch, p);
    LOG("AddView: main camera object %p: right @%d up @%d fwd @%d pos @%d (bytes; -1 = not found)", cam, ort, ou,
        of, op);
    // Exact copies of the slot's derived matrices inside the camera object. Strict: the real
    // copies are 16-byte aligned, and a degenerate slot matrix (mostly zeros, e.g. in the
    // main menu) would "match" any run of zeros (RoadCraft VR crashed once on that).
    auto find_m4 = [&](const uint8_t* m) {
        const float* b = reinterpret_cast<const float*>(m);
        int nonzero = 0;
        for (int k = 0; k < 16; ++k) {
            if (!std::isfinite(b[k])) return -1;
            if (std::fabs(b[k]) > 1e-4f) ++nonzero;
        }
        if (nonzero < 8) return -1;
        for (size_t o = 0; o + 64 <= kCamSearch; o += 16) {
            const float* a = reinterpret_cast<const float*>(buf + o);
            bool same = true;
            for (int k = 0; k < 16 && same; ++k) same = std::fabs(a[k] - b[k]) <= 1e-4f * std::fmax(1.0f, std::fabs(b[k]));
            if (same) return int(o);
        }
        return -1;
    };
    auto add_unique = [](int* arr, int& n, int off) {
        if (off < 0 || n >= kMaxCamMats) return;
        for (int i = 0; i < n; ++i) if (arr[i] == off) return;
        arr[n++] = off;
    };
    for (size_t off : kViewCopies) add_unique(g_cam_view, g_cam_view_n, find_m4(slot + off));
    add_unique(g_cam_rview, g_cam_rview_n, find_m4(slot + kViewRotOnly));
    for (size_t off : kViewProj) add_unique(g_cam_vp, g_cam_vp_n, find_m4(slot + off));
    for (size_t off : kRotViewProj) add_unique(g_cam_rvp, g_cam_rvp_n, find_m4(slot + off));
    // An offset matching two kinds of matrix is ambiguous: leave it alone rather than guess.
    auto drop = [](int* arr, int& n, int off) {
        for (int i = 0; i < n; ++i)
            if (arr[i] == off) { arr[i] = arr[--n]; return true; }
        return false;
    };
    for (int i = g_cam_vp_n - 1; i >= 0; --i) {
        int off = g_cam_vp[i];
        bool dup = drop(g_cam_rvp, g_cam_rvp_n, off);
        dup = drop(g_cam_view, g_cam_view_n, off) || dup;
        dup = drop(g_cam_rview, g_cam_rview_n, off) || dup;
        if (dup) { drop(g_cam_vp, g_cam_vp_n, off); LOG("AddView: ambiguous matrix @%d ignored", off); }
    }
    for (int i = g_cam_rvp_n - 1; i >= 0; --i) {
        int off = g_cam_rvp[i];
        if (drop(g_cam_view, g_cam_view_n, off) | drop(g_cam_rview, g_cam_rview_n, off)) {
            drop(g_cam_rvp, g_cam_rvp_n, off);
            LOG("AddView: ambiguous matrix @%d ignored", off);
        }
    }
    auto list = [](const int* arr, int n) {
        std::string out;
        for (int i = 0; i < n; ++i) out += (i ? ", " : "") + std::to_string(arr[i]);
        return out.empty() ? std::string("none") : out;
    };
    LOG("AddView: camera object copies - view @[%s] rot-view @[%s] view*proj @[%s] rot-view*proj @[%s]",
        list(g_cam_view, g_cam_view_n).c_str(), list(g_cam_rview, g_cam_rview_n).c_str(),
        list(g_cam_vp, g_cam_vp_n).c_str(), list(g_cam_rvp, g_cam_rvp_n).c_str());
    if (ort >= 0 && ou >= 0 && of >= 0 && (g_cam_view_n + g_cam_vp_n + g_cam_rvp_n) > 0) {
        g_cam_rt = ort; g_cam_up = ou; g_cam_fwd = of;
        LOG("AddView: camera basis + derived matrices found - head look is ready");
    } else {
        LOG("AddView: no derived matrices in the camera object - head look stays off");
    }
}

// ---- which screen is up: gameplay (cockpit / third person), map, menus, loading -----
// RoadCraft VR's measurements (2026-11-28/12-03): the number of views the game renders
// tells the screens apart - main menu 8-9, map 4, third person 5, cockpit 6 (mirror
// views, flag 0x40, left out of the count). The main menu can render 6-7 like the
// cockpit, so the scene name ("main_menu") decides that; a level counts as loading until
// its camera first moves.
std::atomic<int> g_views{0};
std::atomic<ULONGLONG> g_views_out_ms{0};
std::atomic<bool> g_menu_scene{false}, g_level_loading{false};
std::atomic<ULONGLONG> g_loading_since{0};
bool g_loading_ref_set = false;
float g_loading_ref[3];

using ActiveScene_t = uint8_t* (*)();
bool call_scene_getter(ActiveScene_t get, uint8_t** out) {  // SEH only, no C++ objects here
    __try {
        *out = get();
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void set_scene_name(const char* name) {
    static char s_last[64] = "";
    bool menu = std::strstr(name, "menu") != nullptr;
    g_menu_scene = menu;
    if (std::strcmp(name, s_last) != 0) {
        strncpy_s(s_last, name, _TRUNCATE);
        LOG("game scene: \"%s\"%s", name, menu ? " (menu: head look off)" : " (loading until the camera moves)");
        g_loading_ref_set = false;
        g_level_loading = !menu && name[0];
        g_loading_since = GetTickCount64();
    }
}

void poll_scene_name() {
    static ULONGLONG s_next = 0;
    ULONGLONG now = GetTickCount64();
    if (now < s_next) return;
    s_next = now + 250;
    static ActiveScene_t get = reinterpret_cast<ActiveScene_t>(g_addr.active_scene);
    if (!get) return;
    uint8_t* scene = nullptr;
    if (!call_scene_getter(get, &scene)) {
        get = nullptr;
        LOG("active scene getter faulted - scene detection off");
        return;
    }
    if (!scene) { set_scene_name(""); return; }
    // Engine string (16 bytes): bit 0 of byte 15 set = heap {char* ptr, int len},
    // otherwise inline chars with length 15 - (byte15 >> 1).
    uint8_t str[16];
    char name[64] = "";
    if (!safe_read(str, scene + 0x6F8, 16)) return;
    if (str[15] & 1) {
        const char* p;
        int n;
        std::memcpy(&p, str, 8);
        std::memcpy(&n, str + 8, 4);
        if (n < 0 || n > 63 || !safe_read(name, p, size_t(n))) return;
        name[n] = 0;
    } else {
        int n = 15 - (str[15] >> 1);
        if (n < 0 || n > 15) return;
        std::memcpy(name, str, size_t(n));
        name[n] = 0;
    }
    set_scene_name(name);
}

void note_game_camera(const V3& pos) {
    if (!g_level_loading.load()) return;
    if (!g_loading_ref_set) {
        std::memcpy(g_loading_ref, &pos, 12);
        g_loading_ref_set = true;
        return;
    }
    float dx = pos.x - g_loading_ref[0], dy = pos.y - g_loading_ref[1], dz = pos.z - g_loading_ref[2];
    if (dx * dx + dy * dy + dz * dz > 0.25f) {
        g_level_loading = false;
        LOG("level loaded - the game camera moved");
    }
}

enum class Screen { Other, Cockpit, ThirdPerson };

Screen screen() {
    ULONGLONG now = GetTickCount64();
    if (g_level_loading.load() && now - g_loading_since.load() > 90000) {
        g_level_loading = false;
        LOG("level loading - 90 s without camera movement, treating it as gameplay");
    }
    int views = g_views.load();
    bool steady = now - g_views_out_ms.load() > 300;  // the map flickers 4/5: wait for 5-7 to hold
    if (!steady || views < 5 || views > 7 || g_menu_scene.load() || g_level_loading.load()) return Screen::Other;
    return views == 5 ? Screen::ThirdPerson : Screen::Cockpit;
}

// ---- the head pose for this frame ---------------------------------------------------
bool g_mouse_key_down = false;

// THE ESCAPE MENU OVER THE COCKPIT still renders 6 views, so it looks like the cockpit;
// the game's menu cursor moves with the same raw mouse input the block zeroes, so with
// cockpit mouse look off it never appeared. Esc in the cockpit lets the mouse through
// until the game camera moves again (it is frozen while the game is paused) or the
// screen changes. Not Esc again: Esc also steps back out of sub-menus.
float g_game_cam[6] = {};  // the game's own camera this frame: position, forward
bool g_esc_down = false, g_menu_open = false;
float g_menu_ref[6] = {};
ULONGLONG g_menu_since = 0;

void track_escape_menu(bool focus, Screen sc) {
    bool esc = focus && (GetAsyncKeyState(VK_ESCAPE) & 0x8000);
    ULONGLONG now = GetTickCount64();
    if (esc && !g_esc_down && sc == Screen::Cockpit && !g_menu_open) {
        g_menu_open = true;
        g_menu_since = now;
        LOG("Esc in the cockpit: mouse passes until the game camera moves again");
    }
    g_esc_down = esc;
    if (!g_menu_open) return;
    if (sc != Screen::Cockpit) {
        g_menu_open = false;
        return;
    }
    if (now - g_menu_since < 500) {  // the game may still move the camera for a moment
        std::memcpy(g_menu_ref, g_game_cam, sizeof(g_menu_ref));
        return;
    }
    for (int i = 0; i < 6; ++i)
        if (std::fabs(g_game_cam[i] - g_menu_ref[i]) > 1e-4f) {
            g_menu_open = false;
            LOG("game camera moving again: the Escape menu is closed");
            return;
        }
}
float g_weight = 0;  // eases head look in (0..1) so starting a drive or the toggle never snaps
LARGE_INTEGER g_weight_t{};
// What the last frame did, for the live log.
struct Last { Screen sc = Screen::Other; trackir::Pose used; float w = 0; V3 lean{}; bool applied = false; };
Last g_last;
Screen g_logged_screen = Screen::Other;
bool g_logged_screen_ok = false;

void handle_keys(const trackir::Settings& s) {
    DWORD fg_pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &fg_pid);
    bool focus = fg_pid == GetCurrentProcessId();  // keys only while the game has the focus
    bool down = focus && s.mouseLookKey > 0 && (GetAsyncKeyState(s.mouseLookKey) & 0x8000);
    if (down && !g_mouse_key_down) trackir::set_cockpit_mouse_look(!s.cockpitMouseLook);
    g_mouse_key_down = down;
    track_escape_menu(focus, screen());
}

// Head rotation (OpenXR axes) and lean (metres, camera axes) to apply now; false = none.
bool head_now(Q& q, V3& lean) {
    trackir::poll(g_hwnd);
    trackir::Settings s = trackir::settings();
    handle_keys(s);
    s = trackir::settings();  // (the key may have just changed it)
    Screen sc = screen();
    input::set_mouse_blocked(sc == Screen::Cockpit && !s.cockpitMouseLook && !g_menu_open);
    if (!g_logged_screen_ok || sc != g_logged_screen) {
        LOG("screen: %s (%d views)", sc == Screen::Cockpit ? "cockpit" : sc == Screen::ThirdPerson ? "third person" : "menu / map / loading",
            g_views.load());
        g_logged_screen = sc;
        g_logged_screen_ok = true;
    }
    trackir::Pose p = trackir::pose();
    // Tracking lost while driving: ease out from the last pose used (no snap).
    static trackir::Pose s_last_valid;
    bool tracking = p.valid;
    if (p.valid) s_last_valid = p;
    else if (sc != Screen::Other && g_weight > 0.0f) p = s_last_valid;
    g_last = Last{};
    g_last.sc = sc;
    bool want = tracking && sc == Screen::Cockpit;  // head look in the cockpit only

    LARGE_INTEGER now, freq;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    float dt = g_weight_t.QuadPart ? float(double(now.QuadPart - g_weight_t.QuadPart) / double(freq.QuadPart)) : 0.0f;
    g_weight_t = now;
    if (sc != Screen::Cockpit || !p.valid) {  // (p is valid while easing out)
        g_weight = 0;  // third person, menus and the map: the game's own camera at once
    } else {
        float step = std::fmin(dt, 0.1f) / 0.4f;  // 0.4 s ease in / out
        g_weight = want ? std::fmin(1.0f, g_weight + step) : std::fmax(0.0f, g_weight - step);
    }
    if (g_weight <= 0.0f) return false;
    float w = g_weight * g_weight * (3 - 2 * g_weight);  // smoothstep
    g_last.w = w;
    g_last.used = p;
    g_last.used.yaw *= w; g_last.used.pitch *= w; g_last.used.roll *= w;

    float yaw = p.yaw * w, pitch = p.pitch * w, roll = p.roll * w;
    Q qy{0, std::sin(yaw / 2), 0, std::cos(yaw / 2)};
    Q qx{std::sin(pitch / 2), 0, 0, std::cos(pitch / 2)};
    Q qz{0, 0, std::sin(roll / 2), std::cos(roll / 2)};
    q = qmul(qmul(qy, qx), qz);  // turn, then nod, then tilt (head order)

    lean = V3{p.x, p.y, p.z} * w;
    float max_m = s.maxLeanCm / 100.0f, l = len(lean);
    if (l > max_m) lean = lean * (max_m / l);
    g_last.lean = lean;
    return true;
}

// LIVE LOG (LiveLog=1): 10 lines a second while the game draws its main view.
//   t   ms since start      scr  C cockpit, T third person, M menu/map/loading
//   v   views               ml   cockpit mouse look on (End)      w  head look weight
//   blk mouse moves blocked so far (cockpit, mouse look off)   esc 1 = Escape menu open (mouse passes)
//   tir connection: 1 connected, age of the last TrackIR frame (ms), glitch frames dropped, recenters
//   raw TrackIR now (yaw pitch roll deg, x y z cm; before centre/scale)
//   used what the camera got (yaw pitch roll deg, lean x y z cm)   app 1 = camera changed
//   cam / fwd  the game's own camera position (m) and forward, before head look
//   fps main views per second
void live_sample(const uint8_t* cam, bool applied) {
    static ULONGLONG s_start = GetTickCount64(), s_next = 0, s_fps_t = 0;
    static int s_frames = 0;
    static float s_fps = 0;
    ULONGLONG now = GetTickCount64();
    ++s_frames;
    if (now - s_fps_t >= 1000) {
        s_fps = s_fps_t ? s_frames * 1000.0f / float(now - s_fps_t) : 0;
        s_fps_t = now;
        s_frames = 0;
    }
    if (now < s_next) return;
    s_next = now + 100;
    if (!trackir::settings().liveLog) return;
    trackir::Status st = trackir::status();
    V3 gp{}, gf{};
    if (g_cam_fwd >= 0) {
        std::memcpy(&gp, cam + g_cam_fwd + 16, 12);
        std::memcpy(&gf, cam + g_cam_fwd, 12);
    }
    const float d = 57.29578f;
    const Last& l = g_last;
    rctir::log::live("t=%llu scr=%c v=%d ml=%d blk=%u esc=%d w=%.2f tir=%d,%u,%u,%u raw=%.1f,%.1f,%.1f,%.1f,%.1f,%.1f "
                     "used=%.1f,%.1f,%.1f,%.1f,%.1f,%.1f app=%d cam=%.2f,%.2f,%.2f fwd=%.3f,%.3f,%.3f fps=%.0f",
                     (unsigned long long)(now - s_start), l.sc == Screen::Cockpit ? 'C' : l.sc == Screen::ThirdPerson ? 'T' : 'M',
                     g_views.load(), trackir::settings().cockpitMouseLook ? 1 : 0, input::blocked_count(), g_menu_open ? 1 : 0, l.w, st.connected ? 1 : 0, st.ageMs, st.dropped, st.recenters,
                     st.raw.yaw * d, st.raw.pitch * d, st.raw.roll * d, st.raw.x * 100, st.raw.y * 100, st.raw.z * 100,
                     l.used.yaw * d, l.used.pitch * d, l.used.roll * d, l.lean.x * 100, l.lean.y * 100, l.lean.z * 100,
                     applied ? 1 : 0, gp.x, gp.y, gp.z, gf.x, gf.y, gf.z, s_fps);
}

// ---- hooks --------------------------------------------------------------------------
void* __fastcall hk_table_copy(uint8_t* dst, const uint8_t* src) {
    void* r = o_table_copy(dst, src);
    int n = *reinterpret_cast<int*>(dst + kTableCount);
    int real = 0;
    for (int i = 0; i < n && i < 32; ++i)
        if (!(dst[kTableFirst + size_t(i) * kViewStride] & 0x40)) ++real;
    g_views = real;
    if (real < 5 || real > 7) g_views_out_ms = GetTickCount64();
    return r;
}

uint64_t __fastcall hk_add_view(uint8_t* table, uint8_t* cam, uint64_t a3, uint64_t a4, uint64_t a5, uint64_t a6,
                                uint64_t a7, uint64_t a8, uint64_t a9, uint64_t a10, uint64_t a11, uint64_t a12,
                                uint64_t a13, uint64_t a14, uint64_t a15, uint64_t a16) {
    uintptr_t ret = reinterpret_cast<uintptr_t>(_ReturnAddress());
    bool main_cam = g_main_add_view_ret && ret == g_main_add_view_ret;
    int count_before = *reinterpret_cast<int*>(table + kTableCount);

    static uint8_t saved[kCamSearch];  // only the main view's thread uses it
    size_t touched = 0;
    bool rotated = false;
    if (main_cam) {
        poll_scene_name();
        if (g_cam_fwd >= 0) {
            V3 gp;
            std::memcpy(&gp, cam + g_cam_fwd + 16, 12);
            note_game_camera(gp);
            std::memcpy(g_game_cam, &gp, 12);
            std::memcpy(g_game_cam + 3, cam + g_cam_fwd, 12);
        }
        Q hq;
        V3 lean;
        if (g_cam_fwd >= 0 && head_now(hq, lean)) {
            V3 rt, u, f, p;
            std::memcpy(&rt, cam + g_cam_rt, 12);
            std::memcpy(&u, cam + g_cam_up, 12);
            std::memcpy(&f, cam + g_cam_fwd, 12);
            std::memcpy(&p, cam + g_cam_fwd + 16, 12);  // position row follows forward
            touched = size_t(g_cam_fwd) + 28;
            auto upto = [&](const int* arr, int n) { for (int i = 0; i < n; ++i) touched = std::max(touched, size_t(arr[i]) + 64); };
            upto(g_cam_view, g_cam_view_n); upto(g_cam_rview, g_cam_rview_n);
            upto(g_cam_vp, g_cam_vp_n); upto(g_cam_rvp, g_cam_rvp_n);
            if (unit_basis(u, f) && touched <= kCamSearch && safe_read(saved, cam, touched)) {
                M4 old_world = world_from(rt, u, f, p);
                M4 old_rot_world = old_world;
                old_rot_world.m[3][0] = old_rot_world.m[3][1] = old_rot_world.m[3][2] = 0;
                // Head axes are OpenXR's (x right, y up, -z forward): each one, expressed in
                // the camera's own frame (right -> rt, up -> u, forward -> f).
                auto to_game = [&](V3 l) { return rt * l.x + u * l.y + f * (-l.z); };
                p = p + to_game(lean);  // lean along the camera's own (unturned) axes
                V3 nrt = norm(to_game(qrot(hq, {1, 0, 0}))), nu = norm(to_game(qrot(hq, {0, 1, 0}))),
                   nf = norm(to_game(qrot(hq, {0, 0, -1})));
                rt = nrt; u = nu; f = nf;
                M4 new_view = view_from(rt, u, f, p);
                M4 new_rot_view = new_view;
                new_rot_view.m[3][0] = new_rot_view.m[3][1] = new_rot_view.m[3][2] = 0;
                // ViewProj = View * Proj  =>  ViewProj_new = View_new * World_old * ViewProj_old
                for (int i = 0; i < g_cam_vp_n; ++i)
                    store_m4(cam + g_cam_vp[i], mul(new_view, mul(old_world, load_m4(cam + g_cam_vp[i]))));
                for (int i = 0; i < g_cam_rvp_n; ++i)
                    store_m4(cam + g_cam_rvp[i], mul(new_rot_view, mul(old_rot_world, load_m4(cam + g_cam_rvp[i]))));
                for (int i = 0; i < g_cam_view_n; ++i) store_m4(cam + g_cam_view[i], new_view);
                for (int i = 0; i < g_cam_rview_n; ++i) store_m4(cam + g_cam_rview[i], new_rot_view);
                std::memcpy(cam + g_cam_rt, &rt, 12);
                std::memcpy(cam + g_cam_up, &u, 12);
                std::memcpy(cam + g_cam_fwd, &f, 12);
                std::memcpy(cam + g_cam_fwd + 16, &p, 12);
                rotated = true;
            }
        }
    }

    uint64_t r = o_add_view(table, cam, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14, a15, a16);

    if (rotated) std::memcpy(cam, saved, touched);  // only what we changed
    if (main_cam) live_sample(cam, rotated);  // (the game's own camera again)
    int count_after = *reinterpret_cast<int*>(table + kTableCount);
    if (!main_cam && count_before == 0 && count_after == 1) {
        // WHICH CALL SITE BUILDS THE MAIN VIEW (RoadCraft VR, 2026-12-03): the call that puts
        // the first view in the frame's table - flags 0x13, a real camera basis - 30 times running.
        static uintptr_t s_cand = 0;
        static int s_hits = 0;
        const uint8_t* slot = table + kTableFirst;
        V3 su, sf;
        std::memcpy(&su, slot + 0x54, 12);
        std::memcpy(&sf, slot + 0x64, 12);
        if (slot[0] == 0x13 && unit_basis(su, sf)) {
            if (ret != s_cand) { s_cand = ret; s_hits = 0; }
            if (++s_hits == 30) {
                g_main_add_view_ret = ret;
                game::remember("MainViewCall", uint32_t(ret - game::exe_base()));
                LOG("main view: AddView from exe+0x%llX builds it (found by its view)",
                    (unsigned long long)(ret - game::exe_base()));
            }
        }
    }
    if (main_cam && g_cam_fwd < 0 && g_discover_tries < 3 && count_after == count_before + 1) {
        ++g_discover_tries;
        discover_camera_layout(cam, table + kTableFirst + size_t(count_before) * kViewStride);
    }
    return r;
}

bool hook(uintptr_t target, void* detour, void** orig, const char* name) {
    if (!target) {
        LOG("hook %s: not found", name);
        return false;
    }
    MH_STATUS s = MH_CreateHook(reinterpret_cast<void*>(target), detour, orig);
    if (s == MH_OK) s = MH_EnableHook(reinterpret_cast<void*>(target));
    LOG("hook %s: %s", name, MH_StatusToString(s));
    return s == MH_OK;
}

} // namespace

bool install(HWND game_window) {
    g_hwnd = game_window;
    if (game::scan(g_addr) == 0 || !g_addr.add_view) {
        LOG("AddView not found - game code not unpacked yet, or the game changed");
        return false;
    }
    MH_STATUS s = MH_Initialize();
    if (s != MH_OK && s != MH_ERROR_ALREADY_INITIALIZED) {
        LOG("MinHook init failed: %s", MH_StatusToString(s));
        return false;
    }
    input::install();
    uint32_t rva = 0;
    if (game::remembered("MainViewCall", rva) && game::calls_at(game::exe_base() + rva, g_addr.add_view)) {
        g_main_add_view_ret = game::exe_base() + rva;
        LOG("main view: AddView from exe+0x%X builds it (found earlier for this game build)", rva);
    }
    hook(g_addr.view_table_copy, reinterpret_cast<void*>(&hk_table_copy), reinterpret_cast<void**>(&o_table_copy),
         "view table copy");
    if (!g_addr.view_table_copy) LOG("without the view table copy, screens can't be told apart: head look stays off");
    return hook(g_addr.add_view, reinterpret_cast<void*>(&hk_add_view), reinterpret_cast<void**>(&o_add_view), "AddView");
}

} // namespace rctir::camera
