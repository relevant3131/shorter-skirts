// A stand-in ViceHook.dll for tests/run.cpp: it runs the plugin's script and keeps what the plugin asks for. With FAKE_VISE it answers
// like VISE's, which doesn't know the game's folder, or the name of any file but the texture stores (.ttpf).
#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

#define X extern "C" __declspec(dllexport)
struct Swap { std::string store; uint64_t offset; uint32_t stored, size; std::vector<unsigned char> bytes; };
static std::map<int, Swap> g_swaps;
static std::string g_said, g_log;
static void (*g_main)();
static int g_next = 1;
static DWORD g_waited;
static std::string g_game = getenv("FAKE_GAME") ? getenv("FAKE_GAME") : "not found";
static int g_failAt = getenv("FAKE_FAIL") ? atoi(getenv("FAKE_FAIL")) : 0;
static const bool g_vise = getenv("FAKE_VISE") != nullptr;
struct Stop {};

X void scriptRegister(HMODULE, void (*main)()) { g_main = main; }
X void scriptUnregister(HMODULE) { g_main = nullptr; }
X void scriptWait(DWORD ms) { Sleep(ms < 1000 ? ms : 25); if ((g_waited += ms) > 90000) throw Stop{}; }
X void showNotification(const char* s) { g_said += s, g_said += "\n"; }
X void logLine(const char* s) { g_log += s, g_log += "\n"; }
X int textureSwapAdd(const char* store, uint64_t offset, uint32_t stored, uint32_t size, const void* b) {
    if (g_failAt && g_next == g_failAt) return ++g_next, 0;
    const auto* p = static_cast<const unsigned char*>(b);
    g_swaps[g_next] = {store ? store : "", offset, stored, size, std::vector<unsigned char>(p, p + size)};
    return g_next++;
}
X BOOL textureSwapRemove(int id) { return g_swaps.erase(id) != 0; }
X int textureSwapReads(int id) {  // as if the game had just read the skirt from packs.rpf
    if (!g_swaps.count(id)) return -1;
    const std::string& s = g_swaps[id].store;
    return s.empty() || (!g_vise && s == "packs.rpf");
}
X int rpfModInfo(char* out, int cap) {
    if (g_vise) return snprintf(out, cap, "vicerpf backend unavailable");
    return snprintf(out, cap, "vicerpf: not found\ngame folder: %s\nmods folder: C:\\mods\nloader: not installed yet", g_game.c_str());
}
X int fakeRead() { int n = 0; for (const auto& s : g_swaps) n += textureSwapReads(s.first); return n; }
// for the test
X void fakeRun() { g_said.clear(), g_log.clear(), g_waited = 0; try { g_main(); } catch (const Stop&) {} }
X const char* fakeSaid() { return g_said.c_str(); }
X const char* fakeLog() { return g_log.c_str(); }
X int fakeSwaps() { return int(g_swaps.size()); }
X int fakeDump(const char* path) {  // every swap: offset, stored, size, bytes
    FILE* f = fopen(path, "wb");
    if (!f) return 0;
    for (const auto& [id, s] : g_swaps) { const uint64_t h[3] = {s.offset, s.stored, s.size}; fwrite(h, 8, 3, f), fwrite(s.bytes.data(), 1, s.bytes.size(), f); }
    fclose(f);
    return int(g_swaps.size());
}
