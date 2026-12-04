#include "game_addresses.h"
#include "log.h"

#include <windows.h>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <share.h>
#include <string>
#include <vector>

namespace rctir::game {

namespace {

struct Sig {
    const char* name;
    const char* pattern;  // IDA style, ?? = wildcard
    uintptr_t Addresses::*field;
};

// The same patterns RoadCraft VR uses (they survived the 2026-12-03 game patch).
const Sig kSigs[] = {
    // Per-frame copy of the render view table.
    // Table: count at +0x2AC08, views at +8 + i*0xAB0, each with up/fwd/pos at +0x54/+0x64/+0x74.
    {"View table copy", "41 B8 20 AF 02 00 E9", &Addresses::view_table_copy},
    // Builds a complete view slot (all matrices, planes, corners) from a camera object.
    {"Add view",
     "48 89 5C 24 08 48 89 74 24 18 48 89 7C 24 20 48 89 54 24 10 55 41 54 41 55 41 56 41 57 "
     "48 8D AC 24 70 F5 FF FF 48 81 EC 90 0B 00 00",
     &Addresses::add_view},
    // The crash reporter's "active scene" getter; the scene name is at +0x6F8 ("main_menu").
    {"Active scene",
     "48 83 EC 28 48 8B 05 ?? ?? ?? ?? 48 85 C0 74 ?? 48 8D 15 ?? ?? ?? ?? 48 8D 4C 24 30 FF 10 "
     "0F B6 44 24 30 24 FC 3C FC",
     &Addresses::active_scene},
};

std::vector<int> parse(const char* pattern) {
    std::vector<int> out;
    for (const char* p = pattern; *p;) {
        if (*p == ' ') { ++p; continue; }
        if (p[0] == '?') { out.push_back(-1); p += (p[1] == '?') ? 2 : 1; continue; }
        out.push_back(static_cast<int>(std::strtoul(std::string(p, 2).c_str(), nullptr, 16)));
        p += 2;
    }
    return out;
}

uintptr_t find(const uint8_t* begin, size_t size, const std::vector<int>& sig, int* count) {
    uintptr_t first = 0;
    *count = 0;
    if (sig.empty() || size < sig.size()) return 0;
    for (size_t i = 0; i + sig.size() <= size; ++i) {
        if (begin[i] != sig[0]) continue;
        size_t j = 1;
        while (j < sig.size() && (sig[j] < 0 || begin[i + j] == sig[j])) ++j;
        if (j == sig.size()) {
            if (!first) first = reinterpret_cast<uintptr_t>(begin + i);
            ++*count;
        }
    }
    return first;
}

std::mutex g_found_mutex;

std::string build_id() {
    auto base = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    char b[64];
    std::snprintf(b, sizeof(b), "%08X-%08X-%08X", unsigned(nt->FileHeader.TimeDateStamp),
                  unsigned(nt->OptionalHeader.SizeOfImage), unsigned(nt->OptionalHeader.CheckSum));
    return b;
}

std::wstring found_path() {
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&found_path), &self);
    wchar_t p[MAX_PATH];
    GetModuleFileNameW(self, p, MAX_PATH);
    std::wstring s(p);
    s = s.substr(0, s.find_last_of(L"\\/") + 1);
    return s + L"RoadCraft_TrackIR_found.txt";
}

const uint8_t* g_text = nullptr;
size_t g_text_size = 0;

void find_text() {
    if (g_text) return;
    auto base = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    auto sec = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i)
        if (std::memcmp(sec[i].Name, ".text", 5) == 0) {
            g_text = base + sec[i].VirtualAddress;
            g_text_size = sec[i].Misc.VirtualSize;
        }
}

} // namespace

bool safe_copy(void* dst, const void* src, size_t n) {
    __try { std::memcpy(dst, src, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

std::vector<uintptr_t> find_all(const char* pattern, int max) {
    find_text();
    std::vector<uintptr_t> out;
    if (!g_text) return out;
    auto sig = parse(pattern);
    if (sig.empty()) return out;
    for (size_t i = 0; i + sig.size() <= g_text_size && int(out.size()) < max; ++i) {
        if (g_text[i] != sig[0]) continue;
        size_t j = 1;
        while (j < sig.size() && (sig[j] < 0 || g_text[i + j] == sig[j])) ++j;
        if (j == sig.size()) out.push_back(reinterpret_cast<uintptr_t>(g_text + i));
    }
    return out;
}

uintptr_t function_start(uintptr_t at) {
    DWORD64 ib = 0;
    PRUNTIME_FUNCTION rf = RtlLookupFunctionEntry(DWORD64(at), &ib, nullptr);
    if (!rf || ib != exe_base()) return 0;
    RUNTIME_FUNCTION cur = *rf;
    for (int depth = 0; depth < 16; ++depth) {
        auto* ui = reinterpret_cast<const uint8_t*>(exe_base() + cur.UnwindData);
        uint8_t flags = 0, count = 0;
        if (!safe_copy(&flags, ui, 1) || !safe_copy(&count, ui + 2, 1)) return 0;
        if (!((flags >> 3) & 0x4)) return exe_base() + cur.BeginAddress;  // not a chained piece: the start
        if (!safe_copy(&cur, ui + 4 + ((count + 1) & ~1) * 2, sizeof(cur))) return 0;
    }
    return 0;
}

int scan(Addresses& out) {
    auto base = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    auto sec = IMAGE_FIRST_SECTION(nt);
    const uint8_t* text = nullptr;
    size_t text_size = 0;
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i)
        if (std::memcmp(sec[i].Name, ".text", 5) == 0) {
            text = base + sec[i].VirtualAddress;
            text_size = sec[i].Misc.VirtualSize;
        }
    if (!text) {
        LOG("game addresses: no .text section in the main module!");
        return 0;
    }
    int found = 0;
    LOG("---- game addresses (.text %p, %zu MB, build %s) ----", text, text_size >> 20, build_id().c_str());
    for (const Sig& s : kSigs) {
        int count = 0;
        uintptr_t a = find(text, text_size, parse(s.pattern), &count);
        if (count == 1) {
            out.*s.field = a;
            ++found;
            LOG("  %-16s exe+0x%llX", s.name, static_cast<unsigned long long>(a - uintptr_t(base)));
        } else {
            out.*s.field = 0;
            LOG("  %-16s NOT FOUND (%d matches)", s.name, count);
        }
    }
    return found;
}

uintptr_t exe_base() { return reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)); }

bool calls_at(uintptr_t ret, uintptr_t target) {
    uint8_t b[5];
    if (!target || !safe_copy(b, reinterpret_cast<const void*>(ret - 5), 5) || b[0] != 0xE8) return false;
    int32_t rel;
    std::memcpy(&rel, b + 1, 4);
    return ret + int64_t(rel) == target;
}

// RoadCraft_TrackIR_found.txt: "<name>=<build>:<offset hex>" lines.
bool remembered(const char* name, uint32_t& rva) {
    std::lock_guard lk(g_found_mutex);
    FILE* f = _wfsopen(found_path().c_str(), L"r", _SH_DENYNO);
    if (!f) return false;
    char line[256];
    std::string want = std::string(name) + "=" + build_id() + ":";
    bool ok = false;
    while (std::fgets(line, sizeof(line), f))
        if (std::strncmp(line, want.c_str(), want.size()) == 0) {
            rva = uint32_t(std::strtoul(line + want.size(), nullptr, 16));
            ok = rva != 0;
        }
    std::fclose(f);
    return ok;
}

void remember(const char* name, uint32_t rva) {
    std::lock_guard lk(g_found_mutex);
    std::vector<std::string> keep;
    std::string prefix = std::string(name) + "=";
    if (FILE* f = _wfsopen(found_path().c_str(), L"r", _SH_DENYNO)) {
        char line[256];
        while (std::fgets(line, sizeof(line), f))
            if (std::strncmp(line, prefix.c_str(), prefix.size()) != 0 && line[0] != '#') keep.push_back(line);
        std::fclose(f);
    }
    FILE* f = _wfsopen(found_path().c_str(), L"w", _SH_DENYWR);
    if (!f) return;
    std::fputs("# RoadCraft TrackIR: game code found by watching the game, per game build (safe to delete).\n", f);
    for (auto& l : keep) std::fputs(l.c_str(), f);
    std::fprintf(f, "%s=%s:%X\n", name, build_id().c_str(), rva);
    std::fclose(f);
}

} // namespace rctir::game
