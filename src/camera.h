#pragma once
#include <windows.h>

namespace rctir::camera {

// Finds the game's view-building code and hooks it. Call once the game's window exists
// (its code is unpacked by then). Returns false if the game code was not found.
bool install(HWND game_window);

} // namespace rctir::camera
