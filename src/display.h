#pragma once

namespace rctir::display {

// Draws the game full screen on the main monitor whatever its saved display settings say
// (they stay as saved - the VR mod's windowed setup). mode: 1 borderless, 2 fullscreen,
// 0 = leave the game's own settings. Call as soon as the game window exists.
void install(int mode);

} // namespace rctir::display
