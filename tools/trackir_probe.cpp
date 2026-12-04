// trackir_probe.exe -- the mod's TrackIR reader (src/trackir.cpp) on its own, with no
// game. Prints the pose the camera would get, so the connection, the profile ID and each
// axis's direction can be checked at the desk. Uses RoadCraft_TrackIR.ini next to the exe
// (or the one given as the first argument). C = recenter, Ctrl+C = quit.
#include "trackir.h"

#include <conio.h>
#include <cstdio>

int wmain(int argc, wchar_t** argv) {
    if (argc > 1) trackir::set_ini_path(argv[1]);
    HWND hwnd = GetConsoleWindow();
    printf("TrackIR probe -- the TrackIR software (or opentrack) must be running. C = recenter, Ctrl+C = quit.\n");
    printf("Expected: +yaw = look LEFT, +pitch = look UP, +roll = tilt LEFT,\n"
           "          +x = lean RIGHT, +y = rise UP, +z = lean BACK.\n\n");
    for (;;) {
        trackir::poll(hwnd);
        const trackir::Pose p = trackir::pose();
        if (p.valid)
            printf("\ryaw %+6.1f  pitch %+6.1f  roll %+6.1f deg   x %+5.1f  y %+5.1f  z %+5.1f cm   ",
                   p.yaw * 57.29578f, p.pitch * 57.29578f, p.roll * 57.29578f, p.x * 100, p.y * 100, p.z * 100);
        else
            printf("\r(no TrackIR data yet)                                                           ");
        if (_kbhit() && (_getch() | 0x20) == 'c') trackir::recenter();
        Sleep(16);
    }
}
