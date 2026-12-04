#pragma once

// COCKPIT MOUSE LOOK OFF: while set_mouse_blocked(true), mouse MOVEMENT read through raw
// input (GetRawInputData / GetRawInputBuffer) comes back as zero. Buttons, the wheel, the
// keyboard and every other reader are untouched. The game's mouse reaches it this way
// (also DirectInput's mouse, which DINPUT8.dll builds from raw input; RoadCraft VR's
// finding), so nothing else is hooked: the NoAutoReverse dinput8.dll is left alone.
namespace rctir::input {

void install();  // MinHook must be initialised
void set_mouse_blocked(bool blocked);
unsigned blocked_count();  // mouse moves zeroed so far (live log)

} // namespace rctir::input
