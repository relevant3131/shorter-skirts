// A stand-in ViceHook.dll for tests/run.cpp: it runs the plugin's script and keeps what the plugin asks for. With FAKE_VISE it answers
// like VISE's, which doesn't know the game's folder, or the name of any file but the texture stores (.ttpf), and has the game only after
// FAKE_ATTACH ms: a swap it's given before is taken, and never used. There is a game too then, that reads the skirt through the console's
// DirectStorage. FAKE_OVER: someone else puts its own function over the queue's each time the game makes one. FAKE_NODS: no DirectStorage.
// FAKE_LATE: for so many ms the game's imports aren't filled in yet; a swap it's given then is refused, and every one after it.
// FAKE_UNREAD: the game never uses a swap. FAKE_WORN: Lucia has the skirt on from 10 s, takes it off at 40 s, and has it on again from 50 s.
#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#define X extern "C" __declspec(dllexport)
struct Swap { std::string store; uint64_t offset; uint32_t stored, size; std::vector<unsigned char> bytes; };
static std::map<int, Swap> g_swaps;
static std::string g_said, g_log;
static void (*g_main)();
static int g_next_id = 1;
static DWORD g_waited;
static std::string g_game = getenv("FAKE_GAME") ? getenv("FAKE_GAME") : "not found";
static int g_failAt = getenv("FAKE_FAIL") ? atoi(getenv("FAKE_FAIL")) : 0;
struct Stop {};

X void scriptRegister(HMODULE, void (*main)()) { g_main = main; }
X void scriptUnregister(HMODULE) { g_main = nullptr; }
static void play();
static bool g_played;
static const bool g_vise = getenv("FAKE_VISE") != nullptr;
static void (*g_each)();  // what the test does at every wait
static bool g_over;
X void scriptWait(DWORD ms) {
    Sleep(!ms ? 2 : ms < 1000 ? ms : 25);
    if ((g_waited += ms ? ms : 2) > 90000 || g_over) throw Stop{};
    if ((g_vise || getenv("FAKE_PLAY")) && !g_played && !g_each && g_waited > 15000) play();
    if (g_each) g_each();
}
X void showNotification(const char* s) { g_said += s, g_said += "\n"; }
X void logLine(const char* s) { g_log += s, g_log += "\n"; }
// The game and its runner.
struct Request { uint64_t options; void* destination; uint64_t pageOffset; uint32_t destinationSize; const void* source; uint64_t offset; uint32_t sourceSize, intermediateSize; uint64_t tag; const char* name; };
using Enqueue = void (*)(void*, const Request*);
struct Object { void** table; };
static void* g_factoryTable[11]; static void* g_queueTable[9]; static Object g_factory{g_factoryTable}, g_queue{g_queueTable};
static int g_file[2];  // packs.rpf, and another file
static Request g_got; static int g_gets;
static void rEnqueue(void*, const Request* r) { g_got = *r, ++g_gets; }
static HRESULT rOpen(void*, const wchar_t* p, const GUID*, void** out) { return *out = &g_file[wcsstr(p, L"packs.rpf") ? 0 : 1], 0; }
static HRESULT rQueue(void*, const void*, const GUID*, void** out) { return *out = &g_queue, 0; }
static ULONG rNothing(void*) { return 0; }
static HRESULT rFactory(const GUID*, void** out) { return *out = &g_factory, 0; }
static unsigned char g_image[0x4000];
static void makeGame() {
    g_factoryTable[4] = (void*)rOpen, g_factoryTable[10] = (void*)rQueue, g_queueTable[3] = (void*)rEnqueue, g_queueTable[8] = g_queueTable[2] = (void*)rNothing;
    auto* d = reinterpret_cast<IMAGE_DOS_HEADER*>(g_image); d->e_magic = IMAGE_DOS_SIGNATURE, d->e_lfanew = 0x80;
    auto* n = reinterpret_cast<IMAGE_NT_HEADERS64*>(g_image + 0x80); n->OptionalHeader.SizeOfImage = sizeof g_image;
    if (getenv("FAKE_NODS")) return;
    n->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress = 0x1000;
    auto* i = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(g_image + 0x1000); i->OriginalFirstThunk = 0x2000, i->FirstThunk = 0x2100, i->Name = 0x3000;
    *reinterpret_cast<uint64_t*>(g_image + 0x2000) = 0x3100, *reinterpret_cast<void**>(g_image + 0x2100) = (void*)rFactory;
    strcpy(reinterpret_cast<char*>(g_image + 0x3000), "XCRDAPI.dll"), strcpy(reinterpret_cast<char*>(g_image + 0x3102), "DStorageGetFactory");
}
static const DWORD g_start = GetTickCount();
static bool filled() {
    const DWORD late = getenv("FAKE_LATE") ? DWORD(atoi(getenv("FAKE_LATE"))) : 0;
    void** const slot = reinterpret_cast<void**>(g_image + 0x2100);
    if (*slot || late) *slot = GetTickCount() - g_start >= late ? (void*)rFactory : (void*)0x3100;
    return GetTickCount() - g_start >= late;
}
static bool attached() { static const bool made = (makeGame(), true); filled(); return made && GetTickCount() - g_start >= DWORD(getenv("FAKE_ATTACH") ? atoi(getenv("FAKE_ATTACH")) : 0); }
static std::map<int, int> g_reads;
static Enqueue g_next, g_overNext;
static bool g_hooked;
static void vEnqueue(void* q, const Request* r) {
    for (const auto& [id, s] : g_swaps) if (!(r->options >> 22 & 1) && (s.store.empty() || !g_vise) && s.offset == r->offset && s.stored == r->sourceSize && s.size == r->destinationSize) {
        Request c = *r; c.options = 1ull << 22, c.source = s.bytes.data(), c.offset = 0, c.sourceSize = s.size;
        return ++g_reads[id], g_next(q, &c);
    }
    g_next(q, r);
}
static void oEnqueue(void* q, const Request* r) { g_overNext(q, r); }
static HRESULT oQueue(void* f, const void* how, const GUID* id, void** out) {
    const HRESULT r = rQueue(f, how, id, out);
    if (!g_overNext) g_overNext = reinterpret_cast<Enqueue>(g_queueTable[3]);
    return g_queueTable[3] = (void*)oEnqueue, r;
}
struct Piece { uint64_t offset; uint32_t stored, size; std::vector<unsigned char> bytes; };
static std::vector<Piece> g_pieces;  // of the skirt, by the smallest stored size it was given with
static int g_given, g_wrong;
static void play() {  // the game makes a queue and reads every piece, and as much of another file
    g_played = true;
    void *q = nullptr, *f = nullptr, *other = nullptr;
    reinterpret_cast<HRESULT (*)(void*, const wchar_t*, const GUID*, void**)>(g_factoryTable[4])(&g_factory, L"G:\\packs.rpf", nullptr, &f);
    reinterpret_cast<HRESULT (*)(void*, const wchar_t*, const GUID*, void**)>(g_factoryTable[4])(&g_factory, L"G:\\other.rpf", nullptr, &other);
    reinterpret_cast<HRESULT (*)(void*, const void*, const GUID*, void**)>(g_factoryTable[10])(&g_factory, nullptr, nullptr, &q);
    for (const Piece& p : g_pieces) for (int i = 0; i < 2; ++i) {
        Request r{}; r.options = 1, r.source = i ? other : f, r.offset = p.offset + (i ? 16 : 0), r.sourceSize = p.stored, r.destinationSize = p.size;
        const int before = g_gets;
        reinterpret_cast<Enqueue>(g_queueTable[3])(q, &r);
        const bool ours = g_got.source != r.source;
        if (g_gets != before + 1 || (i && ours)) ++g_wrong;
        else if (!i && ours) (g_got.options == 1ull << 22 && g_got.sourceSize == p.size && !memcmp(g_got.source, p.bytes.data(), p.size) ? g_given : g_wrong)++;
    }
}
X void* getGameBase() { return !g_vise || attached() ? (attached(), static_cast<void*>(g_image)) : nullptr; }
X int getHookBuild(char* out, int cap) { return snprintf(out, cap, "stand-in"); }
X uint32_t getGameVersion() { return 0x6AF783D4; }
X void nativeInit(uint64_t) {}
X uint64_t* nativeCall() { static uint64_t r[16] = {1, 2}; return r; }
struct Ped { uint64_t a, b; };
static int g_wears = -1;  // the test says: 1 the skirt, 0 not
static std::map<int, int> g_streamed;  // and when the game reads it
X int pedWorn(Ped p, uint32_t* out, int) {
    if (g_wears >= 0) return out[0] = g_wears ? 0x51D612F9 : 7, 1;
    if (p.a != 1 || p.b != 2 || !getenv("FAKE_WORN")) return -1;
    return out[0] = (g_waited > 10000 && g_waited < 40000) || g_waited > 50000 ? 0x51D612F9 : 7, 1;
}
X void fakePlayed(int* pieces, int* given, int* wrong) { *pieces = int(g_pieces.size()), *given = g_given, *wrong = g_wrong; }
static int g_tries = 0;
static bool g_never;
X int textureSwapAdd(const char* store, uint64_t offset, uint32_t stored, uint32_t size, const void* b) {
    const auto* p = static_cast<const unsigned char*>(b);
    if (g_pieces.empty() || g_pieces.back().offset != offset) g_pieces.push_back({offset, stored, size, std::vector<unsigned char>(p, p + size)});
    if (getenv("FAKE_LATE") && (g_never |= !filled())) return 0;
    if (g_failAt < 0 || (g_failAt && ++g_tries == g_failAt)) return 0;  // -1: every one
    if ((g_vise || getenv("FAKE_PLAY")) && attached() && !g_hooked && !getenv("FAKE_NODS")) {
        g_hooked = true, g_next = reinterpret_cast<Enqueue>(g_queueTable[3]), g_queueTable[3] = (void*)vEnqueue;
        if (getenv("FAKE_OVER")) g_factoryTable[10] = (void*)oQueue, g_overNext = g_next;  // it was there first, and leaves VISE's out
    }
    g_swaps[g_next_id] = {store ? store : "", offset, stored, size, std::vector<unsigned char>(p, p + size)};
    return g_next_id++;
}
X BOOL textureSwapRemove(int id) { return g_swaps.erase(id) != 0; }
X int textureSwapReads(int id) {  // on ViceHook: as if the game had just read the skirt from packs.rpf
    if (!g_swaps.count(id)) return -1;
    if (g_each && !g_vise) return g_streamed[id];
    return g_vise || getenv("FAKE_PLAY") ? g_reads[id] : g_swaps[id].store == "packs.rpf" && !getenv("FAKE_UNREAD");
}
X int rpfModInfo(char* out, int cap) {
    if (g_vise) return snprintf(out, cap, "vicerpf backend unavailable");
    return snprintf(out, cap, "vicerpf: not found\ngame folder: %s\nmods folder: C:\\mods\nloader: not installed yet", g_game.c_str());
}

// for the test
X void fakeRun() { g_said.clear(), g_log.clear(), g_waited = 0; try { g_main(); } catch (const Stop&) {} }
X void fakeEach(void (*f)()) { g_each = f; }
X void fakeOver() { g_over = true; }
X void fakeWear(int on) { g_wears = on; }
X void fakeStream() { if (!g_vise) { for (const auto& s : g_swaps) ++g_streamed[s.first]; return; } g_pieces.clear(), g_given = g_wrong = 0; for (const auto& [id, s] : g_swaps) if (g_pieces.empty() || g_pieces.back().offset != s.offset) g_pieces.push_back({s.offset, s.stored, s.size, s.bytes}); play(); }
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
