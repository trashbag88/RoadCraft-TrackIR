#pragma once
#include <string>

namespace rctir::log {

// Opens the log, keeping the last run's beside it as <name>.previous.log.
void init(const std::wstring& path);
void shutdown();

// printf-style. Thread-safe. Each line gets a timestamp and thread id.
void write(const char* fmt, ...);

// LIVE TELEMETRY (LiveLog=1): one line per call to roadcraft_trackir_live.log beside the
// main log (emptied each run), no timestamp prefix. For watching the mod while playing.
void live(const char* fmt, ...);

} // namespace rctir::log

#define LOG(...) ::rctir::log::write(__VA_ARGS__)
