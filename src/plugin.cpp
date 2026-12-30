// Shorter Skirts: makes the game's own skirts shorter and closer at the hem, for Outfit & Body Manager to wear.
//
// Every skirt is a folder in "Shorter Skirts" beside this file, with nothing in it but data:
//   settings.ini   how much shorter, and how close
//   shape.bin      where the game keeps that skirt's points, and how they may move (shape.h, tools/make_shape.py)
// options.ini in the same folder is made here at the first start: where the game is, if it can't be found, and the update check (update.h).
//
// The skirt is read from the player's own game, its points are moved in memory, and ViceHook hands the result to the game when it loads
// the skirt. No file of the game changes, and the colors and pictures stay the game's. Where the game is: find.h.
#include "vicehook.h"

#include <psapi.h>
#include <io.h>

#include <algorithm>
#include <atomic>
#include <memory>
#include <string>
#include <vector>

#include "find.h"
#include "shape.h"
#include "update.h"
#include "version.h"

#define NAME "Shorter Skirts"
#define DISCORD "discord.gg/kd5SGZCt8M"

namespace {
using Bytes = std::vector<uint8_t>;

struct Skirt {
    std::string name, wrong, asked, askedHug;  // wrong: why it keeps the game's own shape; asked: what settings.ini says
    std::vector<int> swaps;                    // ViceHook's numbers for what is handed over
    float length = 0, hug = 0;                 // shorter by, in cm; how close, in percent
    Bytes shape;
    int reads = 0;
};

HMODULE g_module;
std::vector<Skirt> g_skirts;
std::vector<std::string> g_newer;  // designs that need a newer version than this
std::vector<std::string> g_looked; // where the game was looked for, for the log
std::atomic<int> g_ready{0};       // 0: not yet, 1: on, 2: no menu, 3: SolaceVI Clothing has the skirt
std::atomic<bool> g_script{false}; // the game's scripts run
bool g_vise;                       // VISE is in, with its own ViceHook
bool g_late;                       // the game was found after that
enum { kFine, kMissing, kClosed, kOther } g_game = kFine;  // the game's files: used, not found, found but not opened, another version
DWORD g_error;

void say(const std::string& s) { logLine((NAME " " MOD_VERSION ": " + s).c_str()); }
using find::narrow;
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
// VISE's ViceHook only knows the names of texture stores (.ttpf): a swap that names packs.rpf is taken there, and never used. One
// that names no file goes by the place and both sizes alone, which no other piece shares.
bool hand(Skirt& s, uint64_t offset, uint32_t stored, uint32_t size, const uint8_t* bytes) {
    uint32_t before = 0;
    for (uint32_t to : {1u, 16u, 256u, 512u}) {
        const uint32_t n = (stored + to - 1) / to * to;
        if (n == before) continue;
        before = n;
        const int id = textureSwapAdd(g_vise ? nullptr : "packs.rpf", offset, n, size, bytes);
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

FILE* openFile(const std::wstring& path, DWORD& error) {  // to read, whatever others do with it
    const HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    error = h == INVALID_HANDLE_VALUE ? GetLastError() : 0;
    if (h == INVALID_HANDLE_VALUE) return nullptr;
    const int fd = _open_osfhandle(intptr_t(h), 0x8000 /* binary */);
    if (fd < 0) return CloseHandle(h), nullptr;
    return _fdopen(fd, "rb");
}

// shape.bin, as tools/make_shape.py writes it: every level of the skirt or none, at the length nearest to the one asked for.
// f: the game's packs.rpf; without it only the numbers are checked.
std::string putShape(Skirt& s, FILE* f) {
    Reader r{s.shape};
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
    if (!f) return "";
    fit.up = s.length / 100., fit.hug = s.hug / 100.;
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
            if (!hand(s, chunks[i].offset, chunks[i].stored, chunks[i].size, &out[at])) wrong = std::string(g_vise ? "VISE" : "ViceHook") + " didn't take its shape";
    }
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
    s.wrong = load(folder + L"\\shape.bin", s.shape) ? putShape(s, nullptr) : "shape.bin is missing";
    g_skirts.push_back(std::move(s));
}

std::wstring optionsIni() { return mods() + L"Shorter Skirts\\options.ini"; }
std::wstring namedFolder() {  // the one the player wrote in options.ini
    wchar_t v[4096];
    GetPrivateProfileStringW(L"game", L"folder", L"", v, 4096, optionsIni().c_str());
    return find::tidy(v);
}
// Never made over one that's there, and not in the download, so an update leaves the player's alone. In UTF-16, so that any folder's name fits.
void makeOptions() {
    static const wchar_t text[] = L"\xFEFF; Close the game before you change these, or restart it after.\r\n\r\n[game]\r\n"
                                  L"; Leave this empty, unless Shorter Skirts says it can't find your game. Then write the folder that has packs.rpf in it, like\r\n"
                                  L"; folder = D:\\Games\\GTA VI\r\nfolder =\r\n\r\n[updates]\r\n"
                                  L"; 1: when the game starts, ask GitHub if there's a newer Shorter Skirts, and say so. Nothing is downloaded. 0: don't ask.\r\ncheck = 1\r\n";
    const HANDLE h = CreateFileW(optionsIni().c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD n; WriteFile(h, text, sizeof text - sizeof *text, &n, nullptr);
    CloseHandle(h);
}

// Finds the game's packs.rpf and hands the skirts over. The first places are where it has always looked, so what worked goes on the same
// way. The game may not have the file open yet, so that is looked at again until its scripts have run for a while.
void handOver() {
    bool any = false;
    for (const Skirt& s : g_skirts) any |= s.wrong.empty() && (s.length > 0 || s.hug > 0);
    if (!any) return;
    struct Tried { find::Place place; int how; DWORD error; std::string why; };  // how: as g_game
    std::vector<Tried> tried;
    find::Open open;
    const auto tryIt = [&](const find::Place& p) {
        Tried* t = nullptr;
        for (Tried& o : tried) if (!_wcsicmp(o.place.path.c_str(), p.path.c_str())) t = &o;
        if (t && t->how != kClosed && t->how != kMissing) return t->place.games |= p.games, false;
        if (!t) tried.push_back({p, kMissing, 0, ""}), t = &tried.back();
        t->place.games |= p.games;
        FILE* f = openFile(p.path, t->error);
        const DWORD e = t->error;
        t->how = f ? kOther : e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND || e == ERROR_INVALID_NAME || e == ERROR_BAD_PATHNAME || e == ERROR_NOT_READY || e == ERROR_INVALID_DRIVE || e == ERROR_BAD_NETPATH || e == ERROR_BAD_NET_NAME ? kMissing : kClosed;
        if (!f) return false;
        bool in = false;
        for (Skirt& s : g_skirts) {
            if (s.shape.empty() || (s.length <= 0 && s.hug <= 0)) continue;
            s.wrong = putShape(s, f);
            in |= s.wrong.empty();
            if (!s.wrong.empty()) t->why = s.wrong;
        }
        fclose(f);
        if (in) t->how = kFine;
        return in;
    };
    const auto search = [&] {
        std::vector<find::Place> places;
        find::add(places, namedFolder(), "options.ini");
        char info[8192] = "";
        rpfModInfo(info, sizeof info);
        g_vise = strstr(info, "vicerpf backend unavailable") != nullptr;  // what VISE's answers, and only that
        if (const char* a = strstr(info, "game folder: ")) {
            a += 13;
            const char* b = strchr(a, '\n');
            const int n = b ? int(b - a) : int(strlen(a));
            std::wstring w(size_t(n) + 1, 0);
            w.resize(size_t(MultiByteToWideChar(CP_UTF8, 0, a, n, &w[0], n)));
            if (w == L"not found") g_looked.push_back("ViceHook doesn't know the game's folder");
            else find::add(places, w, "ViceHook's folder");
        } else g_looked.push_back(g_vise ? "VISE doesn't say where the game is" : "ViceHook doesn't say where the game is");
        find::add(places, find::programFolder(), "the program's folder");
        for (const find::Place& p : places) if (tryIt(p)) return true;
        ULONGLONG since = 0, start = GetTickCount64();
        for (int round = 0;; ++round) {
            for (const std::wstring& f : open.files()) {
                if (tryIt({f, "the game has it open", true})) return true;
                for (const Tried& t : tried) if (t.place.games && t.how == kOther) return false;  // the game's own, and not the skirt we know
            }
            if (!round) { const size_t had = places.size(); find::addNamed(places); for (size_t i = had; i < places.size(); ++i) if (tryIt(places[i])) return true; }
            else if (round % 8 == 0) for (size_t i = 0; i < tried.size(); ++i) if (tried[i].how == kClosed) { const find::Place p = tried[i].place; if (tryIt(p)) return true; }  // maybe only for a moment
            const ULONGLONG now = GetTickCount64();
            if (g_script && !since) since = now;
            if ((since && now - since > 20000) || now - start > 900000) return false;
            Sleep(500);
        }
    };
    const bool found = search();
    g_late = found && g_script;
    if (!found) {
        g_game = kMissing;
        for (const Tried& t : tried) if (t.how == kOther) g_game = kOther;
        for (const Tried& t : tried) if (t.how == kClosed && g_game == kMissing) g_game = kClosed, g_error = t.error;
        for (Skirt& s : g_skirts) if (s.wrong.empty()) s.wrong = g_game == kClosed ? "the game's packs.rpf was found but couldn't be opened (error " + std::to_string(g_error) + ")" : "the game's packs.rpf wasn't found";
    }
    for (const Tried& t : tried)
        g_looked.push_back(find::shown(t.place.path) + " (" + t.place.how + "): " + (t.how == kFine ? "this is it" : t.how == kMissing ? "not there" : t.how == kOther ? "there, but " + t.why : "there, but it couldn't be opened, error " + std::to_string(t.error)));
    g_looked.push_back("files the game has open: " + open.says());
}

// The skirts are handed over long before the game's scripts run: Lucia may be wearing one in the save, and what the game has already
// read it doesn't read again.
DWORD WINAPI starter(void*) {
    for (int i = 0; i < 40 && !menuIsIn(); ++i) Sleep(250);
    const bool menu = menuIsIn(), other = otherHasIt();
    if (menu && !other) {
        const std::wstring at = mods() + L"Shorter Skirts\\";
        WIN32_FIND_DATAW d;
        const HANDLE h = FindFirstFileW((at + L"*").c_str(), &d);
        if (h != INVALID_HANDLE_VALUE) {
            do if ((d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && d.cFileName[0] != L'.') open(at + d.cFileName);
            while (FindNextFileW(h, &d));
            FindClose(h);
            makeOptions();
        }
        handOver();
    }
    g_ready = !menu ? 2 : other ? 3 : 1;
    FreeLibraryAndExitThread(g_module, 0);
}

// Looks for a newer version once, on a thread of its own, from the moment the game's scripts run.
std::string g_newest;
std::atomic<bool> g_asked{false};
DWORD WINAPI asker(void*) {
    g_newest = update::newer(update::ask(), MOD_VERSION);
    g_asked = true;
    FreeLibraryAndExitThread(g_module, 0);
}
void startThread(LPTHREAD_START_ROUTINE run) {
    HMODULE held;  // the plugin stays loaded until the thread is over
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&g_module), &held)) return;
    if (const HANDLE h = CreateThread(nullptr, 0, run, nullptr, 0, nullptr)) CloseHandle(h);
    else FreeLibrary(held);
}
void tellNewer() {
    if (!g_asked) return;
    g_asked = false;
    if (g_newest.empty()) return;
    say(g_newest + " is out");
    showNotification((NAME " " + g_newest + " is out. Get it on GitHub or " DISCORD).c_str());
}

[[noreturn]] void stop(const char* log, const char* told) {
    say(log), showNotification(told);
    for (;;) tellNewer(), scriptWait(1000);
}

void scriptMain() {
    g_script = true;
    if (GetPrivateProfileIntW(L"updates", L"check", 1, optionsIni().c_str())) startThread(asker);
    for (int i = 0; i < 180 && !g_ready; ++i) scriptWait(500);
    if (!g_ready) stop("off, it's still looking for the game's files", NAME " couldn't start. Restart the game, or get help on " DISCORD);
    if (g_ready == 3) stop("off, SolaceVI Clothing has the same skirt", NAME " is off. Close the game and delete Pleated Mini from the SolaceVI Clothing folder.");
    if (g_ready != 1) stop("off, Outfit & Body Manager isn't installed", NAME " needs the Outfit & Body Manager menu. Get it on " DISCORD);
    if (g_skirts.empty()) stop("off, no skirts in its folder", NAME ": the Shorter Skirts folder is missing. Put it beside ShorterSkirts.asi.");
    for (const Skirt& s : g_skirts) {
        const std::string size = number(s.length) + " cm shorter, hug " + number(s.hug);
        say(s.name + ": " + (s.wrong.empty() ? size : "the game's own shape, " + s.wrong) + " (settings.ini says " + s.asked + " and " + s.askedHug + "), swaps " +
            (s.swaps.empty() ? "none" : std::to_string(s.swaps.front()) + " to " + std::to_string(s.swaps.back())));
        if (s.wrong.empty()) showNotification((s.name + ": " + size + "." + (g_late ? " If it looks the same, take it off and put it on again." : "")).c_str());
        else if (g_game != kMissing && g_game != kClosed) showNotification((s.name + " can't be changed: " + s.wrong + ". Help and updates: " DISCORD).c_str());
    }
    if (g_game == kMissing)
        showNotification(namedFolder().empty() ? NAME " can't find your game's files. Close the game, open options.ini in the Shorter Skirts folder and write the folder that has packs.rpf in it. Help: " DISCORD
                                               : NAME " can't find packs.rpf in the folder you wrote in options.ini. Close the game and write the one that has packs.rpf in it. Help: " DISCORD);
    if (g_game == kClosed)
        showNotification((NAME " found your game's files but can't open them (error " + std::to_string(g_error) + "). Close other programs that use them, like mod tools, and restart the game. Help: " DISCORD).c_str());
    for (const std::string& l : g_looked) say(l);
    for (const std::string& n : g_newer) {
        say(n + ": this design needs a newer version");
        showNotification((n + " needs a newer " NAME ". Get it on " DISCORD).c_str());
    }
    for (;;) {
        tellNewer();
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
        startThread(starter);
    } else if (reason == DLL_PROCESS_DETACH) {
        scriptUnregister(module);  // ViceHook takes a plugin's swaps away with it
    }
    return TRUE;
}
