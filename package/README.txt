RoadCraft TrackIR  (version {VERSION})
=======================================

Head tracking for RoadCraft on a normal monitor, with TrackIR 5. Look around the cab
and lean towards the windows and mirrors. It turns the game's own camera in the
cockpit only: the third-person camera, menus, the map and loading screens are the
game's own. You can turn the mouse's cockpit look off, so only your head turns the view.

Made by trashbag88 (also the SnowRunner TrackIR mod).


WHAT YOU NEED
- RoadCraft (Steam), Windows 10 or 11, 64-bit.
- The TrackIR 5 software, running before you start the game.
  opentrack works too: use its "freetrack 2.0 Enhanced" output.


INSTALL
1. Close RoadCraft.
2. Unzip this whole folder anywhere (Desktop is fine).
3. Double-click Install.bat.
   It finds RoadCraft in your Steam libraries (or asks you for the folder) and copies
   version.dll next to the game. Nothing else on your PC is changed.
   If Windows says "Windows protected your PC", click More info > Run anyway.
4. Start the TrackIR software, then RoadCraft.


KEYS
  End    cockpit mouse look off / on. Off: moving the mouse doesn't turn the view in
         the cockpit (mouse buttons and the wheel still work; third person, the map and
         menus are unchanged). Remembered for next time. Esc's menu still gets the
         mouse; the block comes back once you drive or look around again.
  To centre the view, use the TrackIR software's own centre key (F12 by default).


SETTINGS
RoadCraft_TrackIR.ini appears in the game folder after the first start. Changes are
picked up while the game runs (DisplayMode: at the next start).

  YawScale, PitchScale, RollScale     turning speed per axis; a negative number flips
  XScale, YScale, ZScale              an axis that goes the wrong way (e.g. YawScale=-1)
  UseRoll=1          tilt the view with your head
  UsePosition=1      leaning moves the camera
  MaxLeanCm=40       how far the camera may lean
  SmoothingMs=0      extra smoothing on top of your TrackIR profile
  CockpitMouseLook=1 the mouse turns the cockpit view (0 = only your head; End sets it)
  MouseLookKey=End   the key for that
  DisplayMode=Borderless
      Borderless  the game fills your main monitor (default)
      Fullscreen  exclusive full screen at your main monitor's resolution
      Game        use the game's own display settings
      The game's own saved settings are not changed by this (its menu may still say
      "Windowed"). If you'd rather set the display in the game's menu, use Game.

Speed and curves: set them in the TrackIR software, on the profile that is active when
the game connects (the mod registers as profile ID 1000, NaturalPoint's SDK sample ID).


IF SOMETHING IS WRONG
- View won't centre: sit normally, look at the screen, press TrackIR's centre key (F12).
- An axis goes the wrong way: set its Scale to -1 in the ini (see above) and save.
- View jumps or freezes: check the TrackIR window; the camera is losing the clip
  (lighting, angle, distance). The mod ignores junk frames and eases back to centre
  if tracking is lost.
- Nothing happens: look in roadcraft_trackir.log in the game folder. It says whether
  TrackIR connected and whether the game's camera was found. After a game update the
  mod may need an update too.
- TrackIRCheck.exe (in this folder) shows your head movement without the game, to
  check TrackIR itself. C = recenter, close the window to quit.


UNINSTALL
Close RoadCraft and double-click Uninstall.bat (or delete version.dll from the game folder).


NOTES
- Loads as version.dll in the game folder. It doesn't touch the game files or saves.
- If the RoadCraft VR mod (dxgi.dll) is also installed, this mod stays off.
- Uses MinHook (licence in the licenses folder). The camera method follows the
  RoadCraft VR mod, which was inspired by Timguin's SnowRunner VR mod.
- Single-player and offline mod for your own game; use at your own risk.
