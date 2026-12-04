# RoadCraft TrackIR

Head tracking for RoadCraft on a normal monitor, from TrackIR 5 (or opentrack's
"freetrack 2.0 Enhanced" output). Look around the cab and lean, in the cockpit only;
the third-person camera stays the game's own. End turns the mouse's cockpit look off,
so only your head turns the view.

It is the camera part of RoadCraft VR (the same game-camera override its headset
view uses) with TrackIR as the head pose, and the TrackIR reader, settings file and
glitch filter of the SnowRunner TrackIR mod. No OpenXR, stereo, DLSS, warp or mirror
changes.

## How it loads

`version.dll` in the game folder. RoadCraft loads it at start; the mod passes every
call on to Windows' own `version.dll`, waits for the game window, finds the game's
view code by byte pattern (so most game patches don't need a new build) and hooks it.

- **RoadCraft VR** (`dxgi.dll`) turns the same camera. While it is installed, this mod
  stays off by itself (its log says so). `scripts\Switch-RoadCraftMod.ps1` parks or
  restores the VR mod's `dxgi.dll`.
- **RoadCraftNoAutoReverse** (`dinput8.dll`) is unaffected. Cockpit mouse look off hooks
  only user32's `GetRawInputData` / `GetRawInputBuffer` (mouse movement zeroed for every
  caller, DINPUT8.dll's own raw input reads included), never DirectInput.

## Install

Build (VS 2022 Build Tools):

```powershell
cmake --preset vs2022
cmake --build build --config Release
```

Then, with the game closed:

```powershell
.\scripts\install.ps1                         # copies build\Release\version.dll to the game folder
.\scripts\Switch-RoadCraftMod.ps1 -Mode TrackIR  # parks RoadCraft VR's dxgi.dll (VR comes back with -Mode VR)
.\scripts\Switch-RoadCraftMod.ps1 -Mode Status
```

Start the TrackIR software, then the game. Head look runs only while driving: menus,
the map and loading screens keep the game's own camera.

Remove: `.\scripts\uninstall.ps1` (the ini and logs stay).

## Keys and settings

- **End**: cockpit mouse look off/on (`CockpitMouseLook`, saved in the ini). Off: mouse
  movement doesn't reach the game while the cockpit is up; buttons, wheel, third person,
  the map and menus are unchanged. Esc in the cockpit lets the mouse through (the pause
  menu still renders the cockpit's 6 views) until the game camera moves again.
  Recenter with the TrackIR software's own key (F12).
- `RoadCraft_TrackIR.ini` beside the DLL, written on first run, re-read while the game
  runs: profile ID (1000), per-axis scale (negative flips an axis), roll and lean on/off,
  `MaxLeanCm`, `SmoothingMs` (extra smoothing on top of the TrackIR profile), `CockpitMouseLook`,
  `MouseLookKey` (End).
- `DisplayMode` (read at game start): `Borderless` (default) draws the game full screen on
  the main monitor, `Fullscreen` uses exclusive full screen, `Game` leaves the game's own
  settings. The game's SAVED display settings are never changed: they stay the VR mod's
  windowed setup, so switching back to VR needs nothing. The mod
  sets the mode only while the game applies its settings and puts the saved values back.
  The game's own display menu still shows Windowed while this is on; don't change it there.
- Speed and curves are set in the TrackIR software, on the profile mapped to ID 1000.
- Log: `roadcraft_trackir.log` (last run: `roadcraft_trackir.previous.log`).
- `build\Release\trackir_probe.exe` reads TrackIR with no game: shows each axis, to check
  directions at the desk (C = recenter).
- `LiveLog=1` writes `roadcraft_trackir_live.log`; `tools\live_watch.py <game folder>`
  follows it (`ml` = cockpit mouse look, `blk` = mouse moves blocked).

## Test checklist

1. Log shows `game window ... found`, the three game addresses, `hook AddView: MH_OK`,
   then `TrackIR: connected as profile ID 1000`.
2. Main menu: the camera does not move with your head (log: `screen: menu / map / loading`).
3. Load a save. After the level appears, log: `main view: AddView ... builds it` and
   `camera basis + derived matrices found`.
4. Cockpit: turn, nod, tilt, lean. The view follows smoothly and the right way round;
   fades in over half a second the first time. (Wrong way: set that axis's `*Scale=-1`
   in the ini and save, no restart needed.)
5. End in the cockpit: the mouse no longer turns the view, head look still does; End
   again: the mouse turns it. Mouse buttons and the wheel work either way.
6. Third person: no head look, the mouse drives the chase camera as normal (End has no
   effect there).
7. Map (M) and pause menu: no head movement; back to driving: head look returns.
8. Close TrackIR mid-drive: the view returns to centre after 5 s; restart it: it reconnects.
9. Mirrors and dashboard: no flicker or missing geometry when looking far to the side.
