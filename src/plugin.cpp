// Shorter Skirts: makes the game's own skirts shorter and closer at the hem, for the SolaceVI menu to put on.
//
// Every skirt is a folder in "Shorter Skirts" beside this file, with nothing in it but data:
//   settings.ini   how much shorter, and how close
//   shape.bin      where the game keeps that skirt's points, and how they may move (shape.h, tools/make_shape.py)
// options.ini in the same folder is made here at the first start: where the game is, if it can't be found, and the update check (update.h).
// log.txt in it is written anew at every start: what a player sends when something's wrong. No folder and no name of theirs is in it.
//
// With a SolaceVI menu that has add-ons, both numbers are on a page of this mod's in that menu, and it's switched on and off there
// (solacevi_addon.h, from "The page in the menu" on). With any other menu there is no page, and all else is the same.
//
// The skirt is read from the player's own game, its points are moved in memory, and ViceHook hands the result to the game when it loads
// the skirt. No file of the game changes, and the colors and pictures stay the game's. Where the game is: find.h.
#include "vicehook.h"
#include "solacevi_addon.h"

#include <psapi.h>
#include <io.h>

#include <algorithm>
#include <atomic>
#include <deque>
#include <memory>
#include <string>
#include <vector>

#include "find.h"
#include "reads.h"
#include "shape.h"
#include "update.h"
#include "version.h"

#define NAME "SolaceVI: Shorter Skirts"  // what the player reads; its files are called ShorterSkirts
#define DISCORD "discord.gg/kd5SGZCt8M"

namespace {
using Bytes = std::vector<uint8_t>;

struct Skirt {
    std::string name, wrong, asked, askedHug;  // wrong: why it keeps the game's own shape; asked: what settings.ini says
    std::wstring folder;
    bool broken = false;                       // no shape.bin to go by: nothing helps
    std::vector<int> swaps;                    // ViceHook's numbers for what is handed over
    float length = 0, hug = 0;                 // shorter by, in cm; how close, in percent
    Bytes shape;
    std::vector<std::unique_ptr<Bytes>> kept;  // what is handed over, where VISE is in, for reads.h
    std::vector<reads::Ours> ours;
    std::shared_ptr<std::atomic<int>> hits = std::make_shared<std::atomic<int>>(0);  // how often reads.h has given it
    bool refused = false;                      // VISE didn't take a piece of it
    int reads = 0;
    bool used = false;                         // the game has got ours, or there is nothing to get
    int up = 0, closer = 0;                    // the page's two sliders, in millimetres and percent
    int nextUp = 0, nextCloser = 0;            // what was asked for last
    bool changed = false, off = false;         // not the size the game was started with; she had it off since
    bool stuck = false;                        // put on again, and the game still shows the one before
    int on = 0, told = 0;                      // seconds she has had it on without the game using ours; how often the player was told
};

HMODULE g_module;
std::vector<Skirt> g_skirts;
std::vector<std::string> g_newer;  // designs that need a newer version than this
std::vector<std::string> g_looked; // where the game was looked for, for the log
std::vector<std::string> g_places; // the same without the folders, for log.txt
const ULONGLONG g_began = GetTickCount64();
std::string g_gameAt, g_handedAt, g_watchAt;  // when, in seconds after this file was loaded
std::atomic<int> g_ready{0};       // 0: not yet, 1: on, 2: no menu, 3: SolaceVI Clothing has the skirt
std::atomic<bool> g_script{false}; // the game's scripts run
bool g_on = true;                  // switched on in the menu
std::wstring g_path;               // the game's packs.rpf, once it's found
bool g_vise;                       // this ViceHook is VISE's own
bool g_viseIn;                     // VISE is in the game, with any ViceHook
bool g_answer;                     // reads.h answers too: with VISE, and where ViceHook takes no swap
std::string g_watch = "not needed";  // reads.h
enum { kFine, kMissing, kClosed, kOther } g_game = kFine;  // the game's files: used, not found, found but not opened, another version
DWORD g_error;

void say(const std::string& s) { logLine(("Shorter Skirts " MOD_BUILD ": " + s).c_str()); }
using find::narrow;
std::string seconds() { char t[32]; snprintf(t, sizeof t, "%.1f", double(GetTickCount64() - g_began) / 1000); return t; }
std::string number(float v) {  // 3.5, 4
    char t[32];
    snprintf(t, sizeof t, "%.4g", double(v));
    return t;
}

// The menu, whatever its file is called (it had another name before 2.0.0). By its file's name, or by two
// functions every version since 1.3.9 gives out, SVI_CopyRuns and SVI_HookChainSelfTest: the letters in front go with the menu's name and
// were others before, so any will do, as long as both have the same.
bool isMenu(HMODULE m) {
    wchar_t p[4096];
    const DWORD n = GetModuleFileNameW(m, p, 4096);
    if (n < 5 || n >= 4096 || _wcsicmp(p + n - 4, L".asi")) return false;
    const wchar_t* name = wcsrchr(p, L'\\');
    name = name ? name + 1 : p;
    if (!_wcsicmp(name, L"SolaceVI.asi") || !_wcsicmp(name, L"OutfitBodyManager.asi")) return true;
    const auto* base = reinterpret_cast<const uint8_t*>(m);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const auto dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    if (!dir.VirtualAddress || !dir.Size) return false;
    const auto* e = reinterpret_cast<const IMAGE_EXPORT_DIRECTORY*>(base + dir.VirtualAddress);
    const auto* names = reinterpret_cast<const DWORD*>(base + e->AddressOfNames);
    for (DWORD i = 0; i < e->NumberOfNames; ++i) {
        const std::string f = reinterpret_cast<const char*>(base + names[i]);
        const size_t at = f.find("_CopyRuns");
        if (at != f.npos && at && at + 9 == f.size() && GetProcAddress(m, (f.substr(0, at) + "_HookChainSelfTest").c_str())) return true;
    }
    return false;
}
HMODULE theMenu() {
    HMODULE all[1024];
    DWORD bytes = 0;
    if (!K32EnumProcessModules(GetCurrentProcess(), all, sizeof(all), &bytes)) return nullptr;
    for (DWORD i = 0; i < bytes / sizeof(HMODULE) && i < 1024; ++i)
        if (all[i] != g_module && isMenu(all[i])) return all[i];
    return nullptr;
}
bool menuIsIn() { return theMenu() != nullptr; }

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

// What was handed over is kept a minute more: the game may be copying from it.
void takeOut(Skirt& s) {
    struct Old { ULONGLONG at; std::vector<std::unique_ptr<Bytes>> kept; std::shared_ptr<std::atomic<int>> hits; };
    static std::deque<Old> old;
    for (int i : s.swaps) textureSwapRemove(i);
    const ULONGLONG now = GetTickCount64();
    while (!old.empty() && now - old.front().at > 60000) old.pop_front();
    if (!s.kept.empty()) old.push_back({now, std::move(s.kept), s.hits});
    s.swaps.clear(), s.ours.clear(), s.kept.clear(), s.refused = false, s.reads = 0, s.hits = std::make_shared<std::atomic<int>>(0);
}
// One piece of the model, with our bytes in its place. The game may ask for it alone, or with what fills it up to a round size.
// VISE's ViceHook only knows the names of texture stores (.ttpf): a swap that names packs.rpf is taken there, and never used. One
// that names no file goes by the place and both sizes alone, which no other piece shares.
bool hand(Skirt& s, uint64_t offset, uint32_t stored, uint32_t size, const uint8_t* bytes) {
    if (g_answer) s.kept.push_back(std::make_unique<Bytes>(bytes, bytes + size)), s.ours.push_back({offset, stored, size, s.kept.back()->data(), s.hits.get()});
    uint32_t before = 0;
    for (uint32_t to : {1u, 16u, 256u, 512u}) {
        const uint32_t n = (stored + to - 1) / to * to;
        if (n == before) continue;
        before = n;
        const int id = textureSwapAdd(g_vise ? nullptr : "packs.rpf", offset, n, size, bytes);
        if (!id && !g_answer) return false;
        if (!id) { s.refused = true; continue; }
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

const char* const kNotTaken = "ViceHook didn't take its shape";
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
    struct Ready { shape::Chunk place; Bytes bytes; };
    std::vector<Ready> ready;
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
            ready.push_back({chunks[i], Bytes(out.begin() + long(at), out.begin() + long(at + chunks[i].size))});
    }
    takeOut(s);  // the size before, if there was one: right before the new one goes in
    for (size_t i = 0; i < ready.size() && wrong.empty(); ++i)
        if (!hand(s, ready[i].place.offset, ready[i].place.stored, ready[i].place.size, ready[i].bytes.data())) wrong = kNotTaken;
    if (!wrong.empty()) takeOut(s);
    return wrong;
}

void open(const std::wstring& folder) {
    Skirt s;
    s.name = narrow(folder.substr(folder.find_last_of(L'\\') + 1)), s.folder = folder;
    if (there(folder + L"\\design.ini")) return g_newer.push_back(s.name);
    if (!there(folder + L"\\settings.ini")) return;
    s.length = setting(folder, L"shorter", L"3.5", 10, s.asked);
    s.hug = setting(folder, L"hug", L"100", 130, s.askedHug);
    s.wrong = load(folder + L"\\shape.bin", s.shape) ? putShape(s, nullptr) : "shape.bin is missing";
    s.broken = !s.wrong.empty();
    s.up = s.nextUp = int(std::lround(s.length * 10)), s.closer = s.nextCloser = int(std::lround(s.hug));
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
std::atomic<bool> g_gone{false};
std::atomic<const char*> g_stage{"not begun"};  // where the search is, for the log
void answerReads() {  // on VISE: what the skirts are now, for reads.h
    std::vector<reads::Ours> all;
    for (const Skirt& s : g_skirts) all.insert(all.end(), s.ours.begin(), s.ours.end());
    reads::answer(std::move(all));
}
void handOver() {
    g_looked.clear(), g_places.clear(), g_game = kFine;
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
            // ViceHook tries to get at the game's reads once, and one that was asked too early takes nothing after that.
            if (!g_answer && s.wrong == kNotTaken && GetPrivateProfileIntW(L"textures", L"storage_hook", 1, (mods() + L"ViceHook.ini").c_str()))
                g_answer = true, s.wrong = putShape(s, f);
            in |= s.wrong.empty();
            if (!s.wrong.empty()) t->why = s.wrong;
        }
        fclose(f);
        if (in) t->how = kFine, g_path = p.path;
        return in;
    };
    const auto search = [&] {
        std::vector<find::Place> places;
        g_stage = "the first places";
        find::add(places, namedFolder(), "options.ini");
        char info[8192] = "";
        rpfModInfo(info, sizeof info);
        g_vise = strstr(info, "vicerpf backend unavailable") != nullptr;  // what VISE's answers, and only that
        g_viseIn = g_vise || GetModuleHandleW(L"vise_core.dll");
        g_answer = g_viseIn;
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
        // A runner may load us before VISE or ViceHook has the game, or before the game can read files. What's handed over then is
        // refused, or taken and never used, and for good.
        g_stage = "waiting for the game";
        for (int i = 0, late = 0; i < 45000 && late < 500 && !reads::ready(getGameBase()); ++i, late += g_script) Sleep(20);
        g_stage = "the first places";
        g_gameAt = seconds();
        for (const find::Place& p : places) if (tryIt(p)) return true;
        ULONGLONG since = 0, start = GetTickCount64();
        for (int round = 0;; ++round) {
            g_stage = "the open files";
            for (const std::wstring& f : open.files()) {
                if (tryIt({f, "the game has it open", true})) return true;
                for (const Tried& t : tried) if (t.place.games && t.how == kOther) return false;  // the game's own, and not the skirt we know
            }
            g_stage = "the named folders";
            if (!round) { const size_t had = places.size(); find::addNamed(places); for (size_t i = had; i < places.size(); ++i) if (tryIt(places[i])) return true; }
            else if (round % 8 == 0) for (size_t i = 0; i < tried.size(); ++i) if (tried[i].how == kClosed) { const find::Place p = tried[i].place; if (tryIt(p)) return true; }  // maybe only for a moment
            const ULONGLONG now = GetTickCount64();
            if (g_script && !since) since = now;
            if ((since && now - since > 20000) || now - start > 900000) return false;
            g_stage = "waiting";
            Sleep(500);
        }
    };
    const bool found = search();
    if (found && g_answer) {
        answerReads();
        g_handedAt = seconds();
        std::string why = reads::start(getGameBase());
        for (int i = 0, late = 0; i < 3600 && late < 40 && !why.empty() && why != "Windows said no"; ++i, late += g_script) Sleep(250), why = reads::start(getGameBase());
        g_watchAt = seconds();
        g_watch = why.empty() ? "on" : "off, " + why;
        for (Skirt& s : g_skirts) if (!why.empty() && s.refused) s.wrong = std::string(g_vise ? "VISE" : "ViceHook") + " didn't take its shape", takeOut(s);
    }
    if (!found) {
        g_game = kMissing;
        for (const Tried& t : tried) if (t.how == kOther) g_game = kOther;
        for (const Tried& t : tried) if (t.how == kClosed && g_game == kMissing) g_game = kClosed, g_error = t.error;
        for (Skirt& s : g_skirts) if (s.wrong.empty()) s.wrong = g_game == kClosed ? "the game's packs.rpf was found but couldn't be opened (error " + std::to_string(g_error) + ")" : "the game's packs.rpf wasn't found";
    }
    for (const Tried& t : tried) {
        const std::string is = t.how == kFine ? "this is it" : t.how == kMissing ? "not there" : t.how == kOther ? "there, but " + t.why : "there, but it couldn't be opened, error " + std::to_string(t.error);
        g_looked.push_back(find::shown(t.place.path) + " (" + t.place.how + "): " + is);
        g_places.push_back(std::string(t.place.how) + ": " + is);
    }
    g_looked.push_back("files the game has open: " + open.says());
}

// Another size, or none, while the game runs. On a thread of its own, since it reads the game's file; until g_busy is false again
// the skirts are this thread's alone.
std::atomic<bool> g_busy{false}, g_done{false};
bool g_staying = false;
void stayInFront() {  // the rest of this thread's life, where reads.h is in
    if (g_staying || g_watch != "on") return;
    for (g_staying = true, g_busy = false; !g_gone; Sleep(200)) reads::stay();
}
void change() {
    bool any = false;
    for (Skirt& s : g_skirts) {
        if (s.broken) continue;
        s.wrong.clear();
        const bool plain = !g_on || (s.length <= 0 && s.hug <= 0);
        if (plain) takeOut(s);
        any |= !plain;
    }
    if (any && g_path.empty()) handOver();
    else if (any) {
        DWORD error;
        FILE* f = openFile(g_path, error);
        for (Skirt& s : g_skirts) {
            if (s.broken || (s.length <= 0 && s.hug <= 0)) continue;
            if (f) s.wrong = putShape(s, f);
            else takeOut(s), s.wrong = "the game's packs.rpf couldn't be opened (error " + std::to_string(error) + ")";
        }
        if (f) fclose(f);
    }
    if (g_answer) answerReads();
}
DWORD WINAPI changer(void*) {
    change();
    g_done = true;
    if (g_staying || g_watch != "on") g_busy = false;
    else stayInFront();
    FreeLibraryAndExitThread(g_module, 0);
}

std::wstring optionsIni();
bool switchedOff() { return GetPrivateProfileIntW(L"menu", L"off", 0, optionsIni().c_str()) != 0; }  // the menu's switch, as it was last
void keepSwitch(bool on) { WritePrivateProfileStringW(L"menu", L"off", on ? nullptr : L"1", optionsIni().c_str()); }

// The skirts are handed over long before the game's scripts run: Lucia may be wearing one in the save, and what the game has already
// read it doesn't read again.
DWORD WINAPI starter(void*) {
    g_stage = "waiting for the menu";
    for (int i = 0; i < 480 && !menuIsIn() && (i < 40 || !g_script); ++i) Sleep(250);  // what isn't in ten seconds after us, nor when the scripts run, isn't there
    g_stage = "the folder";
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
        g_on = !switchedOff();
        if (g_on) handOver();
    }
    g_ready = !menu ? 2 : other ? 3 : 1;
    stayInFront();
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
bool startThread(LPTHREAD_START_ROUTINE run) {
    HMODULE held;  // the plugin stays loaded until the thread is over
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&g_module), &held)) return false;
    if (const HANDLE h = CreateThread(nullptr, 0, run, nullptr, 0, nullptr)) return CloseHandle(h), true;
    return FreeLibrary(held), false;
}
void tellNewer() {
    if (!g_asked) return;
    g_asked = false;
    if (g_newest.empty()) return;
    say(g_newest + " is out");
    showNotification((NAME " " + g_newest + " is out. Get it on GitHub or " DISCORD).c_str());
}


// The page in the menu. Made with new and never taken down: when the game closes, the menu may be gone before this file is.
const SolaceAddon kMe = {0, "shorter-skirts", "Shorter Skirts", MOD_VERSION, "SolaceVI", "Lucia's Pleated Mini Skirt, as short and as close as you like.", "skirt"};
solace::Link* const g_menu = new solace::Link(kMe);

[[noreturn]] void stop(const char* log, const char* told) {
    say(log), showNotification(told);
    for (;;) {
        tellNewer();
        const bool here = g_menu->tick();
        if (g_menu->joined()) g_menu->page("main", "Shorter Skirts", {solace::Row(SOLACE_INFO, "wrong", "Not Working", told).with("warn")});
        SolaceEvent e;
        while (g_menu->event(&e)) {}
        scriptWait(here ? 0 : 1000);
    }
}

// What the wearer has on: 1 one of the nine colors, 0 none of them, -1 when this ViceHook can't tell. For the script only.
template <class F> F hook(const char* name) {  // a function an older ViceHook may not have
    HMODULE m = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&scriptRegister), &m);
    return m ? reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(m, name))) : nullptr;
}
int worn() {
    struct Ped { uint64_t a, b; };
    struct Piece { uint32_t item, category; };
    static const auto init = hook<void (*)(uint64_t)>("nativeInit");
    static const auto call = hook<uint64_t* (*)()>("nativeCall");
    static const auto list = hook<int (*)(Ped, Piece*, int)>("pedWorn");
    static const uint32_t items[] = {0x4A1303A3, 0x51D612F9, 0x6393B674, 0x7F4BEDE4, 0x89000150, 0x9C0DA76B, 0xB4CED8ED, 0xC7917E72, 0xD24B93E6};
    if (!init || !call || !list) return -1;
    init(0x6471F11FF69D8A77);  // PLAYER_PED_ID
    const uint64_t* r = call();
    if (!r || (!r[0] && !r[1])) return -1;
    Piece p[128];
    const int n = list({r[0], r[1]}, p, 128);
    if (n < 0) return -1;
    for (int i = 0; i < n && i < 128; ++i) for (uint32_t k : items) if (p[i].item == k) return 1;
    return 0;
}

std::string fileVersion(HMODULE m) {  // of a loaded file, from its own version block
    const HRSRC r = FindResourceW(m, MAKEINTRESOURCEW(1), MAKEINTRESOURCEW(16));
    const HGLOBAL g = r ? LoadResource(m, r) : nullptr;
    const auto* d = g ? static_cast<const uint8_t*>(LockResource(g)) : nullptr;
    for (DWORD i = 0, n = d ? SizeofResource(m, r) : 0; i + 16 <= n; i += 4) {
        uint32_t v[4]; memcpy(v, d + i, 16);
        if (v[0] == 0xFEEF04BD) return std::to_string(v[2] >> 16) + "." + std::to_string(v[2] & 65535) + "." + std::to_string(v[3] >> 16) + "." + std::to_string(v[3] & 65535);
    }
    return "no version";
}
std::string fileName(HMODULE m) {
    wchar_t p[4096];
    const DWORD n = m ? GetModuleFileNameW(m, p, 4096) : 0;
    const std::wstring s(p, n < 4096 ? n : 0);
    return s.empty() ? "unknown code" : narrow(s.substr(s.find_last_of(L"\\/") + 1));
}

std::vector<std::string> g_events;  // what the player was told, and when
int g_worn = -1;
std::string g_scriptAt;
void event(const std::string& s) { g_events.push_back(seconds() + " s: " + s); }
void tell(const std::string& s) { event("told: " + s), showNotification(s.c_str()); }

std::string logText() {
    std::string s = NAME " " MOD_BUILD ". Send this file with a screenshot to " DISCORD "\r\n\r\n";
    const auto line = [&](const std::string& t) { s += t + "\r\n"; };
    char name[128] = "";
    if (const auto f = hook<int (*)(char*, int)>("getHookBuild")) f(name, sizeof name);
    line("runner: " + fileName(GetModuleHandleW(nullptr)) + " " + fileVersion(GetModuleHandleW(nullptr)));
    line(std::string("ViceHook: ") + (name[0] ? name : "unknown") + (g_vise ? ", VISE's own" : ""));
    if (const HMODULE m = theMenu()) line("menu: " + fileName(m) + " " + fileVersion(m));
    line(std::string("a page in the menu: ") + (g_menu->here() ? std::string("yes, menu ") + g_menu->state().menu_version : g_menu->refused() ? "no, refused " + std::to_string(g_menu->refused()) : "no") + (g_on ? "" : ", switched off"));
    line(std::string("VISE in the game: ") + (g_viseIn ? "yes" : "no"));
    if (const auto f = hook<uint32_t (*)()>("getGameVersion")) snprintf(name, sizeof name, "game: %08X", f()), line(name);
    HMODULE all[1024]; DWORD bytes = 0;
    if (K32EnumProcessModules(GetCurrentProcess(), all, sizeof all, &bytes))
        for (DWORD i = 0; i < bytes / sizeof(HMODULE) && i < 1024; ++i) {
            const std::string n = fileName(all[i]);
            if (!_strnicmp(n.c_str(), "vise", 4) || !_strnicmp(n.c_str(), "vicehook", 8) || (n.size() > 4 && !_stricmp(n.c_str() + n.size() - 4, ".asi"))) line("  " + n + " " + fileVersion(all[i]));
        }
    line("\r\npacks.rpf:");
    for (const std::string& p : g_places) line("  " + p);
    line("");
    int answered = int(reads::g_answered);
    for (const Skirt& k : g_skirts) {
        int alive = 0;
        for (int i : k.swaps) alive += textureSwapReads(i) >= 0;
        line(k.name + ": " + number(k.length) + " cm shorter, hug " + number(k.hug) + (k.wrong.empty() ? "" : ", off: " + k.wrong));
        line("  handed to ViceHook: " + std::to_string(k.swaps.size()) + " swaps" + (k.refused ? ", some refused" : "") + ", " + std::to_string(alive) + " still there, used " + std::to_string(k.reads) + " times");
    }
    if (g_answer) line("the game was ready at " + g_gameAt + " s, the skirt handed over at " + g_handedAt + " s, reads watched from " + g_watchAt + " s, the scripts ran from " + g_scriptAt + " s");
    line(std::string("the skirt is worn: ") + (g_worn < 0 ? "can't tell" : g_worn ? "yes" : "no"));
    line("\r\nwatching the game's reads: " + g_watch);
    if (g_watch == "on") {
        line("  " + std::to_string(reads::g_seen) + " reads seen, " + std::to_string(reads::g_ofPacks) + " known to be from packs.rpf");
        line("  " + std::to_string(answered) + " of the skirt answered with ours, " + std::to_string(reads::g_other) + " of it asked for in another way");
        line("  packs.rpf opened " + std::to_string(reads::g_opened) + " times and " + std::to_string(reads::g_queues) + " queues made since then");
        for (int i = 0; i < reads::g_count; ++i) line("  queue " + std::to_string(i + 1) + ": before us was " + fileName(reads::owner(reinterpret_cast<void*>(reads::g_tables[i].first))));
        line("  put back in front " + std::to_string(reads::g_moved) + " times" + (reads::g_moved ? ", last because of " + fileName(reads::g_mover) : ""));
        for (unsigned i = 0; i < reads::g_lines && i < 12; ++i) {
            const reads::Line& l = reads::g_line[i];
            snprintf(name, sizeof name, "  %s: at %llx, options %llx, sizes %u and %u", l.what ? "ours" : "other", static_cast<unsigned long long>(l.offset), static_cast<unsigned long long>(l.options), l.stored, l.size);
            line(name);
        }
    }
    line("");
    for (const std::string& e : g_events) line(e);
    return s;
}
void writeLog() {
    static std::string was;
    static ULONGLONG at;
    static size_t events;
    if (at && g_events.size() == events && GetTickCount64() - at < 5000) return;
    at = GetTickCount64(), events = g_events.size();
    const std::string s = logText();
    if (s == was) return;
    was = s;
    const HANDLE h = CreateFileW((mods() + L"Shorter Skirts\\log.txt").c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD n; WriteFile(h, s.data(), DWORD(s.size()), &n, nullptr);
    CloseHandle(h);
}

int count(Skirt& s) {  // how often the game has got ours, from ViceHook
    int n = 0;
    for (int i : s.swaps) if (const int k = textureSwapReads(i); k > 0) n += k;
    if (n != s.reads) s.reads = n, say(s.name + ": the game has read it " + std::to_string(n) + " times");
    return n;
}

void notify(const std::string& s) {  // about what was done on the page: in the menu's own look
    if (!g_menu->here()) return tell(s);
    event("told: " + s), g_menu->message(s.c_str());
}

// ---- Once a second: does the game use what it was given?
void watchSkirts() {
    const int was = g_worn;
    g_worn = worn();
    if (g_worn != was) event(g_worn < 0 ? "can't tell what she wears" : g_worn ? "she has the skirt on" : "she has no pleated mini on");
    for (Skirt& s : g_skirts) {
        const int n = count(s) + *s.hits;
        if (!s.wrong.empty() || s.used) continue;
        if (n > 0) {
            s.used = true, s.stuck = false;
            const std::string now = s.name + ": the game is using ours now, " + number(s.length) + " cm shorter, hug " + number(s.hug) + ".";
            s.changed ? notify(now) : tell(now);
            continue;
        }
        if (g_worn == 0) s.off = true;
        s.on = g_worn == 1 && (!s.changed || s.off) ? s.on + 1 : 0;
        if (s.on != 10) continue;
        if (s.changed) {
            if (!s.stuck) s.stuck = true, notify("The game still shows the size from before. Yours is saved: restart the game to see it.");
        } else if (s.told < 2)
            tell(s.told++ ? s.name + ": the game still uses its own. Please send log.txt from the Shorter Skirts folder to " DISCORD
                          : s.name + " is on, but the game still uses its own. Take it off, wait a few seconds and put it on again.");
    }
}

// ---- The page in the menu. Everything here is the script's; the work is change()'s.
bool g_nextOn = true, g_dirty = false;  // what was asked for last, and not begun yet
bool g_saved = true;
std::string g_shows;                    // the page's words, as the menu has them

std::string sizeOf(const Skirt& s) { return number(s.length) + " cm shorter, hug " + number(s.hug) + "%"; }
void save(const Skirt& s) {
    const std::wstring at = s.folder + L"\\settings.ini";
    const auto put = [&](const wchar_t* key, float v) { const std::string n = number(v); return WritePrivateProfileStringW(L"skirt", key, std::wstring(n.begin(), n.end()).c_str(), at.c_str()) != 0; };
    const bool up = put(L"shorter", float(s.up) / 10), hug = put(L"hug", float(s.closer));
    g_saved = up && hug;
}
void showPage(bool again) {
    using solace::Row;
    std::deque<std::string> words;
    const auto keep = [&](const std::string& t) { words.push_back(t); return words.back().c_str(); };
    std::vector<Row> rows;
    const bool busy = g_busy || g_done || g_dirty;
    std::string shows;
    for (size_t i = 0; i < g_skirts.size(); ++i) {
        const Skirt& s = g_skirts[i];
        const std::string n = std::to_string(i);
        const char *is, *help;
        const bool plain = !busy && s.length <= 0 && s.hug <= 0, fresh = s.up == s.nextUp && s.closer == s.nextCloser;
        if (busy) is = "Getting ready...", help = "It takes a moment.";
        else if (!s.wrong.empty()) is = "Not working", help = keep("It keeps the game's own shape: " + s.wrong + ". Help: " DISCORD);
        else if (plain) is = "The game's own", help = "If she still has a shorter one on, take it off, wait a few seconds and put it on again. If that doesn't do it, restart the game.";
        else if (s.used) is = keep(sizeOf(s)), help = "The game has this size.";
        else if (!s.changed && g_worn != 1) is = "Ready", help = keep(sizeOf(s) + ". You'll see it once she puts the skirt on.");
        else if (s.stuck) is = "Restart the game", help = "The game still shows the size from before. Yours is saved, and it's there after a restart.";
        else is = "Put the skirt on again", help = "Take it off, wait a few seconds and put it on again. If it hasn't changed then, restart the game: your size is saved.";
        shows += std::string(is) + "|" + help + (fresh ? "|" : "|new|");
        const bool grey = s.broken;
        rows.push_back(Row(SOLACE_SLIDER, keep("up" + n), "Shorter By", "0 is the game's own length. Up to about 5 cm covers everything while she stands, from about 9 it doesn't.").in(keep(s.name + " Skirt")).with("skirt").range(0, 100, 5, 1, " cm").at(s.up).grey(grey));
        rows.push_back(Row(SOLACE_SLIDER, keep("hug" + n), "Hug", "How closely the lower part follows her body. 0% is the game's own flare, 130% is closest.").with("body").range(0, 130, 5, 0, "%").at(s.closer).grey(grey));
        rows.push_back(Row(SOLACE_BUTTON, keep("use" + n), "Use This Size", "Saves it. Then take the skirt off, wait a few seconds and put it on again. If it hasn't changed then, restart the game.").with("check").says(fresh ? "" : "Not used yet").grey(grey));
        rows.push_back(Row(SOLACE_BUTTON, keep("usual" + n), "Back to 3.5 cm and 100%", "The size it came with.").with("undo").grey(grey));
        rows.push_back(Row(SOLACE_INFO, keep("now" + n), "In the Game", help).with("info").says(is));
    }
    rows.push_back(Row(SOLACE_INFO, "where", "How to Wear It", "As Lucia, go to Clothes > Search All Clothing, type pleated mini and pick any color. All nine have this size.").in("Good to know").with("hanger"));
    if (!again && shows == g_shows) return;
    if (g_menu->page("main", "Shorter Skirts", rows) >= 0) g_shows = shows;
}
void use(Skirt& s) {  // the sliders' size, saved and handed over
    const bool same = s.up == s.nextUp && s.closer == s.nextCloser && s.wrong.empty();
    save(s);
    s.nextUp = s.up, s.nextCloser = s.closer;
    if (!g_saved) notify("Your size couldn't be saved, so it's only for now. Is settings.ini in the Shorter Skirts folder read only?");
    if (same) return notify(s.used ? "She has this size already: " + sizeOf(s) + "." : "That's the size you picked already. Take the skirt off, wait a few seconds and put it on again.");
    g_dirty = true;
}
void changed() {  // change() is through
    if (switchedOff() == g_on) keepSwitch(g_on);
    for (Skirt& s : g_skirts) {
        const bool plain = !g_on || (s.length <= 0 && s.hug <= 0);
        s.changed = true, s.off = g_worn == 0, s.stuck = false, s.on = 0, s.used = plain;
        say(s.name + ": now " + (!g_on ? "switched off" : !s.wrong.empty() ? "the game's own shape, " + s.wrong : sizeOf(s)) + ", " + std::to_string(s.swaps.size()) + " swaps");
        if (!g_on || plain) notify(std::string(g_on ? "Set to the game's own skirt." : "Off.") + " Take the skirt off, wait a few seconds and put it on again. If it stays short, restart the game.");
        else if (!s.wrong.empty()) notify(s.name + " can't be changed: " + s.wrong + ". Help: " DISCORD);
        else notify(sizeOf(s) + (g_worn == 0 ? ". Put the skirt on to see it." : ". Take the skirt off, wait a few seconds and put it on again."));
    }
}
// Every frame with a menu that has add-ons, else once a second: true while it has us.
bool page() {
    const bool here = g_menu->tick();
    bool again = g_menu->joined();
    if (again) {
        say(std::string("on a page in the menu, ") + g_menu->state().menu_version);
        if (g_menu->on() != (g_dirty ? g_nextOn : g_on)) g_nextOn = g_menu->on(), g_dirty = true;  // switched while this wasn't there to hear it
    }
    SolaceEvent e;
    while (g_menu->event(&e)) {
        if (e.what == SOLACE_ON || e.what == SOLACE_OFF) { g_nextOn = e.what == SOLACE_ON, g_dirty = true; continue; }
        const std::string row = e.row;
        for (size_t i = 0; i < g_skirts.size(); ++i) {
            Skirt& s = g_skirts[i];
            const std::string n = std::to_string(i);
            if (row == "up" + n && e.what == SOLACE_CHANGED) s.up = std::max(0, std::min(100, int(e.number)));
            else if (row == "hug" + n && e.what == SOLACE_CHANGED) s.closer = std::max(0, std::min(130, int(e.number)));
            else if (row == "use" + n) use(s);
            else if (row == "usual" + n) s.up = 35, s.closer = 100, again = true, use(s);
        }
    }
    if (g_done && !g_busy) g_done = false, changed();
    if (g_dirty && !g_busy && !g_done) {
        g_dirty = false, g_on = g_nextOn;
        for (Skirt& s : g_skirts) if (!s.broken) s.length = float(s.nextUp) / 10, s.hug = float(s.nextCloser);
        g_busy = true;
        if (!startThread(changer)) change(), g_busy = false, g_done = true;
    }
    if (here) showPage(again);
    return here;
}

void scriptMain() {
    g_script = true, g_scriptAt = seconds();
    if (GetPrivateProfileIntW(L"updates", L"check", 1, optionsIni().c_str())) startThread(asker);
    for (int i = 0; i < 180 && !g_ready; ++i) scriptWait(500);
    if (!g_ready) say(std::string("still looking for the game's files: ") + g_stage.load()), stop("off", NAME " couldn't start. Restart the game, or get help on " DISCORD);
    if (g_ready == 3) stop("off, SolaceVI Clothing has the same skirt", NAME " is off. Close the game and delete Pleated Mini from the SolaceVI Clothing folder.");
    if (g_ready != 1) stop("off, the SolaceVI menu isn't installed", NAME " needs the SolaceVI menu, 2.0.0 or newer. Get it on " DISCORD);
    if (g_skirts.empty()) stop("off, no skirts in its folder", NAME ": the Shorter Skirts folder is missing. Put it beside ShorterSkirts.asi.");
    for (Skirt& s : g_skirts) {
        const std::string size = number(s.length) + " cm shorter, hug " + number(s.hug);
        say(s.name + ": " + (s.wrong.empty() ? size : "the game's own shape, " + s.wrong) + " (settings.ini says " + s.asked + " and " + s.askedHug + "), swaps " +
            (s.swaps.empty() ? "none" : std::to_string(s.swaps.front()) + " to " + std::to_string(s.swaps.back())));
        if (!g_on) { s.used = true; continue; }
        s.used = s.wrong.empty() && ((s.length <= 0 && s.hug <= 0) || count(s) + *s.hits > 0);  // nothing to use, or the game has it already
        const std::string who = &s == &g_skirts[0] ? NAME ". " : "";
        if (s.wrong.empty()) tell(who + s.name + (s.used ? ": " + size + "." : " is ready: " + size + ". You'll see it once she puts it on."));
        else if (g_game != kMissing && g_game != kClosed) tell(who + s.name + " can't be changed: " + s.wrong + ". Help and updates: " DISCORD);
    }
    if (g_game == kMissing)
        tell(namedFolder().empty() ? NAME " can't find your game's files. Close the game, open options.ini in the Shorter Skirts folder and write the folder that has packs.rpf in it. Help: " DISCORD
                                   : NAME " can't find packs.rpf in the folder you wrote in options.ini. Close the game and write the one that has packs.rpf in it. Help: " DISCORD);
    if (g_game == kClosed)
        tell(NAME " found your game's files but can't open them (error " + std::to_string(g_error) + "). Close other programs that use them, like mod tools, and restart the game. Help: " DISCORD);
    for (const std::string& l : g_looked) say(l);
    if (g_answer) say("watching the game's reads: " + g_watch);
    for (const std::string& n : g_newer) {
        say(n + ": this design needs a newer version");
        tell(n + " needs a newer " NAME ". Get it on " DISCORD);
    }
    int alone = 0;  // seconds without a menu that has add-ons
    ULONGLONG next = 0;
    for (;;) {
        const bool here = page();
        if (here && GetTickCount64() < next) { scriptWait(0); continue; }
        next = GetTickCount64() + 1000;
        tellNewer();
        if (!g_busy && !g_done) watchSkirts(), writeLog();
        alone = here ? 0 : alone + 1;
        if (alone == 20 && !g_on) g_nextOn = g_dirty = true;  // switched off in a menu that isn't there any more: nobody could switch it on again
        scriptWait(here ? 0 : 1000);
    }
}
}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID closing) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        DisableThreadLibraryCalls(module);
        scriptRegister(module, scriptMain);
        startThread(starter);
    } else if (reason == DLL_PROCESS_DETACH) {
        g_gone = true;
        if (!closing) g_menu->leave();  // when the game closes there may be no menu left to tell
        scriptUnregister(module);  // ViceHook takes a plugin's swaps away with it
    }
    return TRUE;
}
