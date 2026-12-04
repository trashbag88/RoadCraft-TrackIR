#pragma once
#include <cstdint>
#include <vector>

namespace rctir::game {

// Game functions found by byte pattern in the exe's code (from RoadCraft VR's
// src/hooks/game_addresses.cpp), so most game patches don't need a new build. 0 = not found.
struct Addresses {
    uintptr_t add_view = 0;         // AddView(ViewTable*, Camera*, ...13 args) - builds one 0xAB0 view slot from a camera
    uintptr_t view_table_copy = 0;  // void* (ViewTable* dst, const ViewTable* src) - memcpy 0x2AF20, once per frame
    uintptr_t active_scene = 0;     // Scene* () - the active scene or null; name (engine string) at +0x6F8
};

// Scans the exe's .text. Call only once the game's own code is running (its window exists):
// before that, the Steam DRM wrapper has not unpacked it yet. Returns how many were found.
int scan(Addresses& out);

uintptr_t exe_base();
// Every match of a byte pattern ("48 8B 05 ?? ?? ?? ??") in the exe's code, up to max.
std::vector<uintptr_t> find_all(const char* pattern, int max = 64);
// The start of the function containing an address (follows chained pieces back). 0 if none.
uintptr_t function_start(uintptr_t at);
bool safe_copy(void* dst, const void* src, size_t n);
// A call instruction (E8 rel32) ends just before `ret` and calls `target`.
bool calls_at(uintptr_t ret, uintptr_t target);
// What was found by watching the running game, per game build (RoadCraft_TrackIR_found.txt
// beside the mod), so the next launch has it at once - always checked again before use.
bool remembered(const char* name, uint32_t& rva);
void remember(const char* name, uint32_t rva);

} // namespace rctir::game
