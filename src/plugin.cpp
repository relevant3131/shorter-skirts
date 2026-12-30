// Shorter Skirts: makes the game's own skirts shorter and closer at the hem, for Outfit & Body Manager to wear.
//
// Every skirt is a folder in "Shorter Skirts" beside this file, with nothing in it but data:
//   settings.ini   how much shorter, and how close
//   shape.bin      where the game keeps that skirt's points, and how they may move (shape.h, tools/make_shape.py)
//
// The skirt is read from the player's own game, its points are moved in memory, and ViceHook hands the result to the game when it loads
// the skirt. Nothing on disk changes, and the colors and pictures stay the game's.
#include "vicehook.h"

#include <psapi.h>

#include <atomic>
#include <memory>
#include <string>
#include <vector>

#include "shape.h"
#include "version.h"

#define NAME "Shorter Skirts"
#define DISCORD "discord.gg/kd5SGZCt8M"

namespace {
using Bytes = std::vector<uint8_t>;

struct Skirt {
    std::string name, wrong, asked, askedHug;  // wrong: why it keeps the game's own shape; asked: what settings.ini says
    std::vector<int> swaps;                    // ViceHook's numbers for what is handed over
    float length = 0, hug = 0;                 // shorter by, in cm; how close, in percent
    int reads = 0;
};

HMODULE g_module;
std::vector<Skirt> g_skirts;
std::vector<std::string> g_newer;  // designs that need a newer version than this
std::atomic<int> g_ready{0};       // 0: not yet, 1: on, 2: no menu, 3: SolaceVI Clothing has the skirt

void say(const std::string& s) { logLine((NAME " " MOD_VERSION ": " + s).c_str()); }
std::string narrow(const std::wstring& w) {
    std::string s(w.size() * 3 + 1, 0);
    s.resize(size_t(WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), &s[0], int(s.size()), nullptr, nullptr)));
    return s;
}
std::string number(float v) {  // 3.5, 4
    char t[32];
    snprintf(t, sizeof t, "%.4g", double(v));
    return t;
}

// The menu, whatever name its file has: its own, or the export every version since 1.3.9 has.
bool menuIsIn() {
    if (GetModuleHandleW(L"OutfitBodyManager.asi")) return true;
    HMODULE all[1024];
    DWORD bytes = 0;
    if (!K32EnumProcessModules(GetCurrentProcess(), all, sizeof(all), &bytes)) return false;
    for (DWORD i = 0; i < bytes / sizeof(HMODULE) && i < 1024; ++i)
        if (GetProcAddress(all[i], "OBM_CopyRuns")) return true;
    return false;
}

std::wstring mods() {  // the folder this file is in
    wchar_t path[1024];
    const DWORD n = GetModuleFileNameW(g_module, path, 1024);
    if (!n || n >= 1024) return L"";
    const std::wstring p(path, n);
    return p.substr(0, p.find_last_of(L"\\/") + 1);
}
bool there(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }
bool load(const std::wstring& path, Bytes& out) {
    const HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER n{}; DWORD got = 0;
    bool ok = GetFileSizeEx(h, &n) && n.QuadPart > 0 && n.QuadPart < (64 << 20);
    if (ok) out.resize(size_t(n.QuadPart)), ok = ReadFile(h, out.data(), DWORD(out.size()), &got, nullptr) && got == out.size();
    CloseHandle(h);
    return ok;
}
// SolaceVI Clothing's test builds had this skirt too, and two mods can't both hand over the same one. By its files, since it loads after this.
bool otherHasIt() {
    const std::wstring other = mods() + L"SolaceVI Clothing\\Pleated Mini\\piece.ini";
    return there(mods() + L"SolaceVIClothing.asi") && there(other) && GetPrivateProfileIntW(L"piece", L"on", 1, other.c_str());
}

float setting(const std::wstring& folder, const wchar_t* key, const wchar_t* usual, float most, std::string& asked) {
    wchar_t v[64];
    GetPrivateProfileStringW(L"skirt", key, usual, v, 64, (folder + L"\\settings.ini").c_str());
    for (wchar_t& c : v) if (c == L',') c = L'.';
    asked = narrow(v);
    const float f = float(_wtof(v));
    return !(f > 0) ? 0 : f > most ? most : f;
}

void takeOut(Skirt& s) {
    for (int i : s.swaps) textureSwapRemove(i);
    s.swaps.clear();
}
// One piece of the model, with our bytes in its place. The game may ask for it alone, or with what fills it up to a round size.
bool hand(Skirt& s, uint64_t offset, uint32_t stored, uint32_t size, const uint8_t* bytes) {
    uint32_t before = 0;
    for (uint32_t to : {1u, 16u, 256u, 512u}) {
        const uint32_t n = (stored + to - 1) / to * to;
        if (n == before) continue;
        before = n;
        const int id = textureSwapAdd("packs.rpf", offset, n, size, bytes);
        if (!id) return false;
        s.swaps.push_back(id);
    }
    return true;
}

struct Reader {
    const Bytes& d; size_t at = 0; bool ok = true;
    template <class T> T get() { T v{}; if (at + sizeof v > d.size()) return ok = false, v; memcpy(&v, &d[at], sizeof v); at += sizeof v; return v; }
    std::string text(int n) { std::string s; for (int i = 0; i < n; ++i) if (const char c = get<char>()) s += c; return s; }
};

FILE* openModels() {
    std::vector<std::wstring> dirs;
    char info[8192] = "";
    rpfModInfo(info, sizeof info);
    if (const char* a = strstr(info, "game folder: ")) {
        a += 13;
        const char* b = strchr(a, '\n');
        const int n = b ? int(b - a) : int(strlen(a));
        std::wstring w(size_t(n) + 1, 0);
        w.resize(size_t(MultiByteToWideChar(CP_UTF8, 0, a, n, &w[0], n)));
        dirs.push_back(w);
    }
    wchar_t exe[1024];
    if (const DWORD n = GetModuleFileNameW(nullptr, exe, 1024); n && n < 1024) dirs.push_back(std::wstring(exe, n).substr(0, std::wstring(exe, n).find_last_of(L"\\/")));
    for (const std::wstring& d : dirs) {
        const int fd = _wsopen((d + L"\\packs.rpf").c_str(), 0x8000 /* binary, to read */, 0x40 /* others may too */, 0);
        if (fd >= 0) return _fdopen(fd, "rb");
    }
    return nullptr;
}

// shape.bin, as tools/make_shape.py writes it: every level of the skirt or none, at the length nearest to the one asked for.
std::string putShape(Skirt& s, const Bytes& d) {
    Reader r{d};
    if (r.text(4) != "SVS2") return "shape.bin isn't one";
    shape::Fit fit;
    const uint32_t lengths = r.get<uint32_t>(), models = r.get<uint32_t>();
    fit.around = r.get<uint32_t>(), fit.levels = r.get<uint32_t>();
    for (float* v : {&fit.low, &fit.high, &fit.top, &fit.near_, &fit.safe, &fit.much}) *v = r.get<float>();
    if (!r.ok || fit.around < 2 || fit.around > 720 || fit.levels < 2 || fit.levels > 720) return "shape.bin is damaged";
    for (auto* t : {&fit.cloth, &fit.legs}) { t->resize(size_t(fit.around) * fit.levels); for (float& v : *t) v = r.get<float>(); }
    std::vector<float> ups; size_t pick = SIZE_MAX;
    for (uint32_t i = 0; i < lengths && r.ok; ++i) {
        ups.push_back(r.get<float>());
        if (pick == SIZE_MAX || std::fabs(ups.back() - s.length) < std::fabs(ups[pick] - s.length)) pick = i;
    }
    if (pick == SIZE_MAX || !r.ok) return "shape.bin is damaged";
    s.length = ups[pick];
    if (s.length <= 0 && s.hug <= 0) return "";  // the game's own
    fit.up = s.length / 100., fit.hug = s.hug / 100.;
    FILE* f = openModels();
    if (!f) return "the game's packs.rpf wasn't found";
    std::string wrong;
    for (uint32_t m = 0; m < models && wrong.empty(); ++m) {
        const std::string name = r.text(16);
        std::vector<shape::Chunk> chunks(r.get<uint32_t>() & 15);
        for (auto& c : chunks) c.offset = r.get<uint64_t>(), c.stored = r.get<uint32_t>(), c.size = r.get<uint32_t>();
        const uint32_t was = r.get<uint32_t>();
        std::vector<shape::Stream> streams(r.get<uint32_t>() & 255);
        for (auto& q : streams) for (uint32_t* v : {&q.head, &q.start, &q.count, &q.bind, &q.parts, &q.nparts}) *v = r.get<uint32_t>();
        std::vector<shape::Place> ties;
        for (uint32_t i = 0; i < lengths && r.ok; ++i) {
            const uint32_t n = r.get<uint32_t>();
            for (uint32_t k = 0; k < n && r.ok; ++k) {
                shape::Place q; q.stream = r.get<uint8_t>(), q.point = r.get<uint16_t>();
                for (auto& x : q.on) x = r.get<uint8_t>();
                for (auto& x : q.weight) x = r.get<uint8_t>();
                if (i == pick) ties.push_back(q);
            }
        }
        Bytes out;
        if (!r.ok) wrong = "shape.bin is damaged";
        else if (!shape::make(f, chunks, was, streams, fit, ties, out)) wrong = "this version of the game has another skirt than the one it knows (" + name + ")";
        size_t at = 0;
        for (size_t i = 0; i < chunks.size() && wrong.empty(); at += chunks[i++].size)
            if (!hand(s, chunks[i].offset, chunks[i].stored, chunks[i].size, &out[at])) wrong = "ViceHook didn't take its shape";
    }
    fclose(f);
    if (!wrong.empty()) takeOut(s);
    return wrong;
}

void open(const std::wstring& folder) {
    Skirt s;
    s.name = narrow(folder.substr(folder.find_last_of(L'\\') + 1));
    if (there(folder + L"\\design.ini")) return g_newer.push_back(s.name);
    if (!there(folder + L"\\settings.ini")) return;
    s.length = setting(folder, L"shorter", L"3.5", 10, s.asked);
    s.hug = setting(folder, L"hug", L"100", 130, s.askedHug);
    Bytes b;
    s.wrong = load(folder + L"\\shape.bin", b) ? putShape(s, b) : "shape.bin is missing";
    g_skirts.push_back(std::move(s));
}

// The skirts are handed over long before the game's scripts run: Lucia may be wearing one in the save, and what the game has already
// read it doesn't read again.
DWORD WINAPI starter(void*) {
    for (int i = 0; i < 40 && !menuIsIn(); ++i) Sleep(250);
    const bool menu = menuIsIn();
    if (menu && !otherHasIt()) {
        const std::wstring at = mods() + L"Shorter Skirts\\";
        WIN32_FIND_DATAW d;
        const HANDLE h = FindFirstFileW((at + L"*").c_str(), &d);
        if (h != INVALID_HANDLE_VALUE) {
            do if ((d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && d.cFileName[0] != L'.') open(at + d.cFileName);
            while (FindNextFileW(h, &d));
            FindClose(h);
        }
    }
    g_ready = !menu ? 2 : otherHasIt() ? 3 : 1;
    FreeLibraryAndExitThread(g_module, 0);
}

[[noreturn]] void stop(const char* log, const char* told) {
    say(log), showNotification(told);
    for (;;) scriptWait(60000);
}

void scriptMain() {
    for (int i = 0; i < 60 && !g_ready; ++i) scriptWait(500);
    if (g_ready == 3) stop("off, SolaceVI Clothing has the same skirt", NAME " is off. Close the game and delete Pleated Mini from the SolaceVI Clothing folder.");
    if (g_ready != 1) stop("off, Outfit & Body Manager isn't installed", NAME " needs the Outfit & Body Manager menu. Get it on " DISCORD);
    if (g_skirts.empty()) stop("off, no skirts in its folder", NAME ": the Shorter Skirts folder is missing. Put it beside ShorterSkirts.asi.");
    for (const Skirt& s : g_skirts) {
        const std::string size = number(s.length) + " cm shorter, hug " + number(s.hug);
        say(s.name + ": " + (s.wrong.empty() ? size : "the game's own shape, " + s.wrong) + " (settings.ini says " + s.asked + " and " + s.askedHug + "), swaps " +
            (s.swaps.empty() ? "none" : std::to_string(s.swaps.front()) + " to " + std::to_string(s.swaps.back())));
        showNotification((s.name + (s.wrong.empty() ? ": " + size + "." : " can't be changed: " + s.wrong + ". Help and updates: " DISCORD)).c_str());
    }
    for (const std::string& n : g_newer) {
        say(n + ": this design needs a newer version");
        showNotification((n + " needs a newer " NAME ". Get it on " DISCORD).c_str());
    }
    for (;;) {
        for (Skirt& s : g_skirts) {
            int n = 0;
            for (int i : s.swaps) if (const int k = textureSwapReads(i); k > 0) n += k;
            if (n != s.reads) s.reads = n, say(s.name + ": the game has read it " + std::to_string(n) + " times");
        }
        scriptWait(1000);
    }
}
}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        DisableThreadLibraryCalls(module);
        scriptRegister(module, scriptMain);
        HMODULE held;  // the plugin stays loaded until the thread is over
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&g_module), &held)) {
            if (const HANDLE h = CreateThread(nullptr, 0, starter, nullptr, 0, nullptr)) CloseHandle(h);
            else FreeLibrary(held);
        }
    } else if (reason == DLL_PROCESS_DETACH) {
        scriptUnregister(module);  // ViceHook takes a plugin's swaps away with it
    }
    return TRUE;
}
