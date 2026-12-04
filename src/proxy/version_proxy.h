#pragma once
#include <string>

namespace rctir::proxy {

// Loads System32\version.dll and points every export stub at it. Safe from DllMain.
bool load_real_version();

// A file's ProductName from its version resource ("" if none), read with the real version.dll.
std::wstring product_name(const std::wstring& file);

} // namespace rctir::proxy
