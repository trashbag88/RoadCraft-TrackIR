#pragma once
#include <windows.h>

// TRACKIR HEAD POSE (ported from the SnowRunner TrackIR mod, src/trackir there).
//
// Reads NaturalPoint's NPClient64.dll -- the DLL the TrackIR 5 software installs and
// names in HKCU\Software\NaturalPoint\NaturalPoint\NPClient Location. opentrack's
// "freetrack 2.0 Enhanced" output installs the same interface, so it works too.
//
// Settings live in RoadCraft_TrackIR.ini beside the DLL (written with defaults on first
// run) and are re-read when the file changes, so they can be tuned while the game runs.
//
// Best-effort throughout: if TrackIR is not running, the DLL is missing or registration
// fails, pose() reports nothing and the game camera is the game's own. It retries every
// few seconds, so starting TrackIR after the game works.
namespace trackir {

struct Pose {
    bool  valid = false;
    float yaw = 0, pitch = 0, roll = 0;   // radians, OpenXR sense (+yaw = left, +pitch = up, +roll = tilt left)
    float x = 0, y = 0, z = 0;            // metres, OpenXR axes (x right, y up, z back)
};

struct Settings {
    int   profileId   = 1000;   // NaturalPoint's SDK sample ID
    float yawScale    = 1.0f, pitchScale = 1.0f, rollScale = 1.0f;
    float xScale      = 1.0f, yScale = 1.0f, zScale = 1.0f;
    bool  useRoll     = true;
    bool  usePosition = true;
    float maxLeanCm   = 40.0f;   // the camera never moves further than this from the seat
    float smoothingMs = 0.0f;    // extra smoothing on top of the TrackIR profile's own
    bool  cockpitMouseLook = true;  // false = the mouse doesn't turn the cockpit view
    int   mouseLookKey = VK_END;    // toggles cockpitMouseLook (and saves it)
    bool  liveLog     = false;   // roadcraft_trackir_live.log, 10 lines a second
};

// For the live log: the connection and the latest raw frame (OpenXR sense, before the
// centre and scales).
struct Status {
    bool     connected = false;
    Pose     raw;
    unsigned ageMs = 0;      // since the last new TrackIR frame
    unsigned dropped = 0;    // glitch frames dropped this session
    unsigned recenters = 0;
};
Status status();

// Call once per game frame. Lazily connects (window: the game's), then reads a frame.
void poll(HWND gameWindow);

// Latest pose relative to the recenter point, with the ini's scales applied.
Pose pose();

// Zero the pose at the current head position (the probe's C key; in game, TrackIR's own key).
void recenter();

// Change CockpitMouseLook now and save it in the ini.
void set_cockpit_mouse_look(bool on);

Settings settings();

// The ini's path (set once, before the first poll; defaults to beside this module).
void set_ini_path(const wchar_t* path);

void shutdown();

} // namespace trackir
