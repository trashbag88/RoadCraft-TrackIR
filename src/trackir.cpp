#include "trackir.h"
#include "log.h"

#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <string>

// NPClient interface, declared from NaturalPoint's public documentation
// (docs.trackir.com/trackir-sdk). Only the calls this mod uses.
namespace {

#pragma pack(push, 1)
struct NpData {
    unsigned short status;          // 0 = remote active, 1 = mouse emulation on
    unsigned short frameSignature;  // increments per new frame, 1..32766
    unsigned int   checksum;
    float roll, pitch, yaw;         // TIR units: +-16383 = +-180 deg
    float x, y, z;                  // TIR units: +-16383 = +-50 cm
    float reserved[9];
};
#pragma pack(pop)

constexpr unsigned short kNpRoll = 1, kNpPitch = 2, kNpYaw = 4, kNpX = 16, kNpY = 32, kNpZ = 64;
constexpr float kMaxValue = 16383.0f;
constexpr float kRadPerUnit = 3.14159265f / kMaxValue;
constexpr float kMetresPerUnit = 0.50f / kMaxValue;

using PfnHwnd    = int(__stdcall*)(HWND);
using PfnVoid    = int(__stdcall*)();
using PfnUShort  = int(__stdcall*)(unsigned short);
using PfnPUShort = int(__stdcall*)(unsigned short*);
using PfnData    = int(__stdcall*)(NpData*);

struct Api {
    HMODULE    dll = nullptr;
    PfnHwnd    registerWindow = nullptr;
    PfnVoid    unregisterWindow = nullptr;
    PfnUShort  registerProfile = nullptr;
    PfnPUShort queryVersion = nullptr;
    PfnUShort  requestData = nullptr;
    PfnData    getData = nullptr;
    PfnVoid    startData = nullptr;
    PfnVoid    stopData = nullptr;
    PfnVoid    reCenter = nullptr;   // optional: the TrackIR software's own recenter (its F12)
} g_api;

trackir::Settings g_set;
SRWLOCK           g_lock = SRWLOCK_INIT;
trackir::Pose     g_raw;            // latest frame, converted, no recenter/scale
float             g_center[6] = {}; // yaw pitch roll x y z at the last recenter
float             g_smooth[6] = {};
bool              g_smooth_ok = false;
LARGE_INTEGER     g_smooth_t{};
bool              g_connected = false;
HWND              g_hwnd = nullptr;
DWORD             g_nextAttempt = 0;
DWORD             g_nextIniCheck = 0;
FILETIME          g_iniTime{};
unsigned short    g_lastFrame = 0;
DWORD             g_lastNewFrameMs = 0;
DWORD             g_lastGoodMs = 0;     // last frame accepted as a real head pose
std::atomic<bool> g_recenterPending{false};
std::atomic<unsigned> g_dropped{0};
std::atomic<unsigned> g_recenters{0};
std::wstring      g_iniPath;

std::wstring dll_dir() {
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&dll_dir), &self);
    wchar_t buf[MAX_PATH] = {};
    GetModuleFileNameW(self, buf, MAX_PATH);
    std::wstring s = buf;
    const size_t slash = s.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"" : s.substr(0, slash + 1);
}

float ini_float(const wchar_t* key, float def) {
    wchar_t d[32], v[64];
    swprintf_s(d, L"%g", def);
    GetPrivateProfileStringW(L"TrackIR", key, d, v, 64, g_iniPath.c_str());
    return static_cast<float>(_wtof(v));
}

// "Home", "End", "F5", "Numpad5", "K", "0x24" ... -> virtual-key code (0 = none).
int vk_from_name(const wchar_t* s) {
    while (*s == L' ') ++s;
    if (!*s || !_wcsicmp(s, L"None")) return 0;
    if (s[0] == L'0' && (s[1] == L'x' || s[1] == L'X')) return int(wcstol(s, nullptr, 16));
    struct { const wchar_t* n; int vk; } names[] = {
        {L"Home", VK_HOME}, {L"End", VK_END}, {L"PageUp", VK_PRIOR}, {L"PageDown", VK_NEXT},
        {L"Insert", VK_INSERT}, {L"Delete", VK_DELETE}, {L"Pause", VK_PAUSE}, {L"ScrollLock", VK_SCROLL},
        {L"Backspace", VK_BACK}, {L"Tab", VK_TAB}, {L"Space", VK_SPACE},
        {L"NumpadPlus", VK_ADD}, {L"NumpadMinus", VK_SUBTRACT}, {L"NumpadStar", VK_MULTIPLY},
        {L"NumpadSlash", VK_DIVIDE}, {L"NumpadDot", VK_DECIMAL},
    };
    for (auto& n : names)
        if (!_wcsicmp(s, n.n)) return n.vk;
    if ((s[0] == L'F' || s[0] == L'f') && s[1] >= L'1' && s[1] <= L'9') {
        int k = _wtoi(s + 1);
        if (k >= 1 && k <= 24) return VK_F1 + k - 1;
    }
    if (!_wcsnicmp(s, L"Numpad", 6) && s[6] >= L'0' && s[6] <= L'9' && !s[7]) return VK_NUMPAD0 + (s[6] - L'0');
    if (!s[1] && ((s[0] >= L'A' && s[0] <= L'Z') || (s[0] >= L'0' && s[0] <= L'9'))) return s[0];
    if (!s[1] && s[0] >= L'a' && s[0] <= L'z') return s[0] - L'a' + L'A';
    return -1;
}

int ini_key(const wchar_t* key, int def, const wchar_t* def_name) {
    wchar_t v[64];
    GetPrivateProfileStringW(L"TrackIR", key, def_name, v, 64, g_iniPath.c_str());
    int vk = vk_from_name(v);
    if (vk < 0) {
        LOG("TrackIR ini: %ls=%ls is not a key name I know - using %ls", key, v, def_name);
        return def;
    }
    return vk;
}

void write_default_ini() {
    const char* text =
        "; RoadCraft TrackIR -- settings. Saved changes are picked up while the game runs.\n"
        ";\n"
        "; ProfileID        TrackIR profile ID the mod registers as. 1000 is NaturalPoint's SDK\n"
        ";                  sample ID. The TrackIR software applies whichever of ITS profiles is\n"
        ";                  mapped to this ID, so set your curves and speed there.\n"
        "; *Scale           Multiplier per axis. Use a negative number to flip a direction that\n"
        ";                  comes out backwards (e.g. YawScale=-1 if turning left looks right).\n"
        ";                  X/Y/Z are lean: left-right, up-down, forward-back.\n"
        "; UseRoll          1 = tilt the view with head roll.\n"
        "; UsePosition      1 = leaning (X/Y/Z) moves the camera.\n"
        "; ThirdPerson      1 = head look in the third-person (chase) camera too; 0 = cockpit only.\n"
        "; ThirdPersonLean  Lean multiplier in third person (0 = the chase camera only turns).\n"
        "; MaxLeanCm        The camera never moves further than this from where the game puts it.\n"
        "; SmoothingMs      Extra smoothing on top of the TrackIR profile's own (0 = none).\n"
        "; RecenterKey      Makes where your head is now the centre (TrackIR's own key works too).\n"
        "; ToggleKey        Turns head tracking off and on.\n"
        ";                  Key names: Home End PageUp PageDown Insert Delete Pause ScrollLock\n"
        ";                  F1-F24 Numpad0-Numpad9 A-Z 0-9, a hex code like 0x24, or None.\n"
        "; DisplayMode      Borderless = full screen on the main monitor (default), Fullscreen =\n"
        ";                  exclusive full screen at the main monitor's resolution, Game = the game's\n"
        ";                  own display settings. Either way the game's SAVED settings (the VR mod's\n"
        ";                  windowed setup) are not changed. Read when the game starts.\n"
        "; LiveLog          1 = write roadcraft_trackir_live.log (10 lines a second: screen, TrackIR,\n"
        ";                  the pose used and the game camera), for watching the mod live.\n"
        "\n"
        "[TrackIR]\n"
        "ProfileID=1000\n"
        "YawScale=1\n"
        "PitchScale=1\n"
        "RollScale=1\n"
        "XScale=1\n"
        "YScale=1\n"
        "ZScale=1\n"
        "UseRoll=1\n"
        "UsePosition=1\n"
        "ThirdPerson=1\n"
        "ThirdPersonLean=0\n"
        "MaxLeanCm=40\n"
        "SmoothingMs=0\n"
        "RecenterKey=Home\n"
        "ToggleKey=End\n"
        "DisplayMode=Borderless\n"
        "LiveLog=0\n";
    HANDLE f = CreateFileW(g_iniPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD n = 0;
    WriteFile(f, text, static_cast<DWORD>(strlen(text)), &n, nullptr);
    CloseHandle(f);
    LOG("TrackIR: wrote default settings to %ls", g_iniPath.c_str());
}

void load_ini() {
    trackir::Settings s;
    const wchar_t* ini = g_iniPath.c_str();
    s.profileId       = GetPrivateProfileIntW(L"TrackIR", L"ProfileID", 1000, ini);
    s.yawScale        = ini_float(L"YawScale", 1.0f);
    s.pitchScale      = ini_float(L"PitchScale", 1.0f);
    s.rollScale       = ini_float(L"RollScale", 1.0f);
    s.xScale          = ini_float(L"XScale", 1.0f);
    s.yScale          = ini_float(L"YScale", 1.0f);
    s.zScale          = ini_float(L"ZScale", 1.0f);
    s.useRoll         = GetPrivateProfileIntW(L"TrackIR", L"UseRoll", 1, ini) != 0;
    s.usePosition     = GetPrivateProfileIntW(L"TrackIR", L"UsePosition", 1, ini) != 0;
    s.maxLeanCm       = std::fmax(0.0f, std::fmin(100.0f, ini_float(L"MaxLeanCm", 40.0f)));
    s.smoothingMs     = std::fmax(0.0f, std::fmin(1000.0f, ini_float(L"SmoothingMs", 0.0f)));
    s.cockpitMouseLook = GetPrivateProfileIntW(L"TrackIR", L"CockpitMouseLook", 1, ini) != 0;
    s.mouseLookKey    = ini_key(L"MouseLookKey", VK_END, L"End");
    s.liveLog         = GetPrivateProfileIntW(L"TrackIR", L"LiveLog", 0, ini) != 0;

    const bool idChanged = s.profileId != g_set.profileId;
    AcquireSRWLockExclusive(&g_lock);
    g_set = s;
    ReleaseSRWLockExclusive(&g_lock);
    LOG("TrackIR ini: profile %d  scale yaw %.2f pitch %.2f roll %.2f  x %.2f y %.2f z %.2f  roll %s  lean %s  "
        "max lean %.0f cm  smoothing %.0f ms  cockpit mouse look %s (key 0x%X)",
        s.profileId, s.yawScale, s.pitchScale, s.rollScale, s.xScale, s.yScale, s.zScale, s.useRoll ? "on" : "off",
        s.usePosition ? "on" : "off", s.maxLeanCm, s.smoothingMs, s.cockpitMouseLook ? "on" : "off",
        s.mouseLookKey);
    if (idChanged && g_connected) {
        LOG("TrackIR: profile ID changed -- reconnecting");
        trackir::shutdown();
    }
}

void check_ini() {
    const DWORD now = GetTickCount();
    if (now < g_nextIniCheck) return;
    g_nextIniCheck = now + 1000;
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if (!GetFileAttributesExW(g_iniPath.c_str(), GetFileExInfoStandard, &a)) {
        write_default_ini();
        if (!GetFileAttributesExW(g_iniPath.c_str(), GetFileExInfoStandard, &a)) return;
    }
    if (CompareFileTime(&a.ftLastWriteTime, &g_iniTime) != 0) {
        g_iniTime = a.ftLastWriteTime;
        load_ini();
    }
}

bool load_dll() {
    if (g_api.dll) return true;
    wchar_t dir[MAX_PATH] = {};
    DWORD size = sizeof(dir);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\NaturalPoint\\NaturalPoint\\NPClient Location", L"Path",
                     RRF_RT_REG_SZ, nullptr, dir, &size) != ERROR_SUCCESS) {
        LOG("TrackIR: NPClient location not in the registry -- is the TrackIR software (or opentrack's "
            "freetrack output) installed?");
        return false;
    }
    std::wstring path = dir;
    if (!path.empty() && path.back() != L'\\') path += L'\\';
    path += L"NPClient64.dll";
    g_api.dll = LoadLibraryW(path.c_str());
    if (!g_api.dll) {
        LOG("TrackIR: could not load %ls (error %lu)", path.c_str(), GetLastError());
        return false;
    }
    auto get = [](const char* n) { return GetProcAddress(g_api.dll, n); };
    g_api.registerWindow   = reinterpret_cast<PfnHwnd>(get("NP_RegisterWindowHandle"));
    g_api.unregisterWindow = reinterpret_cast<PfnVoid>(get("NP_UnregisterWindowHandle"));
    g_api.registerProfile  = reinterpret_cast<PfnUShort>(get("NP_RegisterProgramProfileID"));
    g_api.queryVersion     = reinterpret_cast<PfnPUShort>(get("NP_QueryVersion"));
    g_api.requestData      = reinterpret_cast<PfnUShort>(get("NP_RequestData"));
    g_api.getData          = reinterpret_cast<PfnData>(get("NP_GetData"));
    g_api.startData        = reinterpret_cast<PfnVoid>(get("NP_StartDataTransmission"));
    g_api.stopData         = reinterpret_cast<PfnVoid>(get("NP_StopDataTransmission"));
    g_api.reCenter         = reinterpret_cast<PfnVoid>(get("NP_ReCenter"));
    if (!g_api.registerWindow || !g_api.unregisterWindow || !g_api.registerProfile || !g_api.requestData ||
        !g_api.getData || !g_api.startData || !g_api.stopData) {
        LOG("TrackIR: %ls is missing NPClient exports", path.c_str());
        FreeLibrary(g_api.dll);
        g_api = Api{};
        return false;
    }
    LOG("TrackIR: loaded %ls", path.c_str());
    return true;
}

void connect() {
    const DWORD now = GetTickCount();
    if (g_connected || !g_hwnd || now < g_nextAttempt) return;
    g_nextAttempt = now + 3000;
    if (!load_dll()) { g_nextAttempt = now + 15000; return; }

    static int s_lastErr = -1;
    auto fail = [](const char* step, int r) {
        if (r != s_lastErr) LOG("TrackIR: %s failed (NPResult %d) -- retrying every 3 s", step, r);
        s_lastErr = r;
    };

    int r = g_api.registerWindow(g_hwnd);
    if (r != 0) {
        // 7 = already registered (a previous session did not unregister). Clear it and retry.
        g_api.unregisterWindow();
        r = g_api.registerWindow(g_hwnd);
        if (r != 0) { fail("NP_RegisterWindowHandle (is TrackIR running?)", r); return; }
    }
    if (g_api.queryVersion) {
        unsigned short v = 0;
        if (g_api.queryVersion(&v) == 0) LOG("TrackIR: NPClient version %d.%02d", v >> 8, v & 0xFF);
    }
    int profile = trackir::settings().profileId;
    r = g_api.registerProfile(static_cast<unsigned short>(profile));
    if (r != 0) {
        fail("NP_RegisterProgramProfileID", r);
        g_api.unregisterWindow();
        return;
    }
    g_api.requestData(kNpRoll | kNpPitch | kNpYaw | kNpX | kNpY | kNpZ);
    r = g_api.startData();
    if (r != 0) {
        fail("NP_StartDataTransmission", r);
        g_api.unregisterWindow();
        return;
    }
    g_connected = true;
    g_lastNewFrameMs = now;
    s_lastErr = -1;
    LOG("TrackIR: connected as profile ID %d", profile);
}

void read_frame() {
    NpData d{};
    const int r = g_api.getData(&d);
    if (r != 0) return;   // NO_DATA between frames is normal
    if (d.status != 0) {
        static DWORD s_warn = 0;
        if (GetTickCount() > s_warn) {
            LOG("TrackIR: mouse emulation is on in the TrackIR software -- turn it off for head look");
            s_warn = GetTickCount() + 30000;
        }
        return;
    }
    if (d.frameSignature == g_lastFrame) return;
    g_lastFrame = d.frameSignature;
    g_lastNewFrameMs = GetTickCount();

    // GLITCH FRAMES (SnowRunner, 2026-11-15, TrackIR 5.5.3): frames with several axes
    // pinned at exactly +-16383 at once between normal ones -- the camera briefly
    // mis-reading the clip. Held at the last good pose, or the view snaps round. But one
    // axis on the limit can be real (a seat that keeps it there), so a frame is a glitch
    // only if two or more axes sit on the limit together, or one JUMPED there from far
    // away (> 40% of its range) less than 0.25 s ago.
    const float axes[6] = {d.roll, d.pitch, d.yaw, d.x, d.y, d.z};
    static float s_lastGood[6] = {};
    static DWORD s_limitSince[6] = {};
    const DWORD nowMs = GetTickCount();
    unsigned atLimit = 0, jumped = 0, axesAtLimit = 0;
    for (int i = 0; i < 6; ++i) {
        if (std::fabs(axes[i]) < kMaxValue - 0.5f) { s_limitSince[i] = 0; continue; }
        atLimit |= 1u << i;
        ++axesAtLimit;
        if (!s_limitSince[i]) s_limitSince[i] = nowMs ? nowMs : 1;
        const bool fromFar = std::fabs(axes[i] - s_lastGood[i]) > 0.4f * 2.0f * kMaxValue;
        if (fromFar && nowMs - s_limitSince[i] < 250) jumped |= 1u << i;
    }
    // AROUND A GLITCH BURST (2026-12-04, live log): between the pinned frames TrackIR also
    // sends frames with no axis on the limit that are just as wrong (turn 169, nod 175 deg)
    // -- they got through and swung the view round. So after any glitch frame, nothing is
    // used until 6 clean frames in a row (~50 ms at 120 Hz); and a frame that turns more
    // than 45 deg from the last good one (a real head with a steep curve: ~6 deg a frame),
    // or nods / tilts past 120 deg, is a glitch too.
    static int s_cleanRun = 1000;
    bool implausible = false;
    if (!axesAtLimit) {
        const float kStep = 45.0f / 180.0f * kMaxValue, kTilt = 120.0f / 180.0f * kMaxValue;
        implausible = std::fabs(d.pitch) > kTilt || std::fabs(d.roll) > kTilt ||
                      (s_cleanRun >= 6 && (std::fabs(d.yaw - s_lastGood[2]) > kStep ||
                                           std::fabs(d.pitch - s_lastGood[1]) > kStep ||
                                           std::fabs(d.roll - s_lastGood[0]) > kStep));
    }
    const bool glitch = axesAtLimit >= 2 || jumped || implausible;
    if (glitch) s_cleanRun = 0;
    else if (s_cleanRun < 1000) ++s_cleanRun;
    if (!glitch && s_cleanRun < 6) {  // settling after a burst: track, but don't use yet
        for (int i = 0; i < 6; ++i) s_lastGood[i] = axes[i];
        return;
    }
    if (glitch) {
        const unsigned n = g_dropped.fetch_add(1) + 1;
        if ((n & (n - 1)) == 0)   // 1, 2, 4, 8... so it stays quiet
            LOG("TrackIR: dropped %u glitch frame(s) with an axis at the limit (this one: raw yaw %.0f pitch %.0f "
                "roll %.0f x %.0f y %.0f z %.0f)", n, d.yaw, d.pitch, d.roll, d.x, d.y, d.z);
        return;
    }
    for (int i = 0; i < 6; ++i) s_lastGood[i] = axes[i];
    g_lastGoodMs = nowMs;
    if (atLimit) {
        static DWORD s_nextLimitLog = 0;
        if (nowMs > s_nextLimitLog) {
            s_nextLimitLog = nowMs + 30000;
            LOG("TrackIR: an axis is at its limit and accepted (no range left -- recenter, or turn its curve "
                "down in the TrackIR profile); axes bits 0x%X (roll pitch yaw x y z)", atLimit);
        }
    }

    trackir::Pose p;
    p.valid = true;
    // TrackIR -> OpenXR axes, MEASURED with trackir_probe on TrackIR 5.5.3 (SnowRunner
    // mod, 2026-11-15): yaw (+ = look left), roll (+ = tilt left) and y (+ = up) already
    // match; pitch came out negative looking up and x negative leaning right. z was not
    // measured -- assumed to match (+ = lean back).
    p.yaw   =  d.yaw * kRadPerUnit;
    p.pitch = -d.pitch * kRadPerUnit;
    p.roll  =  d.roll * kRadPerUnit;
    p.x     = -d.x * kMetresPerUnit;
    p.y     =  d.y * kMetresPerUnit;
    p.z     =  d.z * kMetresPerUnit;

    static int s_logged = 0;
    static DWORD s_nextLog = 0;
    if (s_logged < 3 || GetTickCount() > s_nextLog) {
        ++s_logged;
        s_nextLog = GetTickCount() + 10000;
        LOG("TrackIR raw: yaw %+.1f pitch %+.1f roll %+.1f deg  x %+.1f y %+.1f z %+.1f cm", p.yaw * 57.29578f,
            p.pitch * 57.29578f, p.roll * 57.29578f, p.x * 100, p.y * 100, p.z * 100);
    }

    AcquireSRWLockExclusive(&g_lock);
    g_raw = p;
    if (!atLimit && g_recenterPending.exchange(false)) {  // (fallback: no NP_ReCenter) a clean frame only
        const float c[6] = {p.yaw, p.pitch, p.roll, p.x, p.y, p.z};
        memcpy(g_center, c, sizeof(c));
        g_smooth_ok = false;
    }
    ReleaseSRWLockExclusive(&g_lock);
}

} // namespace

namespace trackir {

void set_ini_path(const wchar_t* path) { g_iniPath = path; }

void poll(HWND gameWindow) {
    if (g_iniPath.empty()) g_iniPath = dll_dir() + L"RoadCraft_TrackIR.ini";
    check_ini();
    if (gameWindow) g_hwnd = gameWindow;
    connect();
    if (!g_connected) return;
    // ONE CENTRE (2026-12-04, "I can't centre the view"): the mod used to keep its own
    // centre on top of the TrackIR software's. Pressing TrackIR's own centre key then left
    // the mod's old offset in place, and a Home press during a burst of glitch frames
    // stored a bad pose as the centre. Now Home asks the TrackIR software to recenter
    // (exactly its own centre key), and the mod's own offset is cleared.
    if (g_api.reCenter && g_recenterPending.load()) {
        int r = g_api.reCenter();
        g_recenterPending = false;
        AcquireSRWLockExclusive(&g_lock);
        memset(g_center, 0, sizeof(g_center));
        g_smooth_ok = false;
        ReleaseSRWLockExclusive(&g_lock);
        g_recenters.fetch_add(1);
        LOG("TrackIR: recentred by the TrackIR software (NP_ReCenter %d)", r);
    }
    read_frame();

    // TrackIR closed or the camera unplugged: no new frames for a while.
    if (GetTickCount() - g_lastNewFrameMs > 5000) {
        AcquireSRWLockExclusive(&g_lock);
        const bool wasValid = g_raw.valid;
        g_raw.valid = false;
        ReleaseSRWLockExclusive(&g_lock);
        if (wasValid) LOG("TrackIR: no new frames for 5 s (paused, closed or out of view)");
    }
}

Pose pose() {
    AcquireSRWLockExclusive(&g_lock);
    const Pose r = g_raw;
    const Settings s = g_set;
    float c[6];
    memcpy(c, g_center, sizeof(c));
    // Optional extra smoothing (exponential, frame-rate independent).
    float v[6] = {r.yaw - c[0], r.pitch - c[1], r.roll - c[2], r.x - c[3], r.y - c[4], r.z - c[5]};
    LARGE_INTEGER now, freq;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    if (r.valid && s.smoothingMs > 0.5f) {
        if (g_smooth_ok) {
            float dt = float(double(now.QuadPart - g_smooth_t.QuadPart) / double(freq.QuadPart));
            float k = 1.0f - std::exp(-std::fmin(dt, 0.25f) * 1000.0f / s.smoothingMs);
            for (int i = 0; i < 6; ++i) g_smooth[i] += (v[i] - g_smooth[i]) * k;
        } else {
            memcpy(g_smooth, v, sizeof(v));
        }
        g_smooth_ok = true;
        memcpy(v, g_smooth, sizeof(v));
    } else {
        g_smooth_ok = false;
    }
    g_smooth_t = now;
    ReleaseSRWLockExclusive(&g_lock);

    Pose p;
    // Tracking lost (only glitch frames, or none) for 0.3 s: no pose, so the camera eases
    // back to the game's own view instead of staying wherever the head was.
    if (!r.valid || GetTickCount() - g_lastGoodMs > 300) return p;
    p.valid = true;
    p.yaw   = v[0] * s.yawScale;
    p.pitch = v[1] * s.pitchScale;
    p.roll  = s.useRoll ? v[2] * s.rollScale : 0.0f;
    if (s.usePosition) {
        p.x = v[3] * s.xScale;
        p.y = v[4] * s.yScale;
        p.z = v[5] * s.zScale;
    }
    return p;
}

Status status() {
    Status st;
    AcquireSRWLockShared(&g_lock);
    st.raw = g_raw;
    ReleaseSRWLockShared(&g_lock);
    st.connected = g_connected;
    st.ageMs = g_connected ? GetTickCount() - g_lastNewFrameMs : 0;
    st.dropped = g_dropped.load();
    st.recenters = g_recenters.load();
    return st;
}

void recenter() {
    g_recenterPending.store(true);
    LOG("TrackIR: recenter requested");
}

void set_cockpit_mouse_look(bool on) {
    AcquireSRWLockExclusive(&g_lock);
    g_set.cockpitMouseLook = on;
    ReleaseSRWLockExclusive(&g_lock);
    // Saved, so it stays that way next time (the ini reload then reads back the same).
    WritePrivateProfileStringW(L"TrackIR", L"CockpitMouseLook", on ? L"1" : L"0", g_iniPath.c_str());
    LOG("cockpit mouse look %s (saved)", on ? "ON" : "OFF");
}

Settings settings() {
    AcquireSRWLockShared(&g_lock);
    const Settings s = g_set;
    ReleaseSRWLockShared(&g_lock);
    return s;
}

void shutdown() {
    if (g_connected) {
        g_api.stopData();
        g_api.unregisterWindow();
        g_connected = false;
        LOG("TrackIR: disconnected");
    }
    AcquireSRWLockExclusive(&g_lock);
    g_raw.valid = false;
    ReleaseSRWLockExclusive(&g_lock);
}

} // namespace trackir
