// Finds the game's packs.rpf, wherever the launcher keeps the game. In this order: the folder in options.ini, if the player wrote one; the
// folder ViceHook knows; the program's own; the file the game itself has open; and the folders its launcher names, with those above them.
// Everything here only reads.
#pragma once
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace find {
struct Place { std::wstring path; const char* how; bool games = false; };  // games: the very file the game has open

inline std::string narrow(const std::wstring& w) {
    std::string s(w.size() * 3 + 1, 0);
    s.resize(size_t(WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), &s[0], int(s.size()), nullptr, nullptr)));
    return s;
}
inline std::wstring env(const wchar_t* name) {
    std::wstring s(32768, 0);
    const DWORD n = GetEnvironmentVariableW(name, &s[0], DWORD(s.size()));
    s.resize(n < s.size() ? n : 0);
    return s;
}
inline std::wstring programFolder() {
    wchar_t p[4096];
    const DWORD n = GetModuleFileNameW(nullptr, p, 4096);
    const std::wstring s(p, n < 4096 ? n : 0);
    return s.substr(0, s.find_last_of(L"\\/") == s.npos ? 0 : s.find_last_of(L"\\/"));
}

// A path for the log, without the player's name: the folder after Users or home, and any other folder of that name.
inline std::string shown(const std::wstring& path) {
    const std::wstring me = env(L"USERNAME");
    std::wstring out, last;
    for (size_t i = 0; i <= path.size();) {
        size_t e = path.find_first_of(L"\\/", i);
        if (e == path.npos) e = path.size();
        const std::wstring part = path.substr(i, e - i);
        const bool hide = !part.empty() && (!_wcsicmp(last.c_str(), L"Users") || !_wcsicmp(last.c_str(), L"home") || (!me.empty() && !_wcsicmp(part.c_str(), me.c_str())));
        out += hide ? L"..." : part;
        if (e < path.size()) out += path[e];
        last = part, i = e + 1;
    }
    return narrow(out);
}

// `folder` as a player or a launcher may write it: with quotes, slashes at the end, or the file itself.
inline std::wstring tidy(std::wstring d) {
    for (wchar_t& c : d) if (c == L'/') c = L'\\';
    while (!d.empty() && (d.back() == L'\\' || d.back() == L'"' || d.back() == L' ' || d.back() == L'\t')) d.pop_back();
    while (!d.empty() && (d.front() == L'"' || d.front() == L' ' || d.front() == L'\t')) d.erase(0, 1);
    if (d.size() > 10 && !_wcsicmp(d.c_str() + d.size() - 10, L"\\packs.rpf")) d.resize(d.size() - 10);
    return d;
}
inline void add(std::vector<Place>& to, std::wstring folder, const char* how, int above = 0) {
    folder = tidy(folder);
    for (; !folder.empty(); --above) {
        const std::wstring path = folder + L"\\packs.rpf";
        bool have = false;
        for (const Place& p : to) have |= !_wcsicmp(p.path.c_str(), path.c_str());
        if (!have) to.push_back({path, how});
        const size_t at = folder.rfind(L'\\');
        if (above <= 0 || at == folder.npos || at < 2) break;
        folder.resize(at);
    }
}
// "gameDir" of a launcher's settings, for launchers that keep the game in a folder of its own.
inline std::wstring launcherFolder(const wchar_t* launcher) {
    const std::wstring app = env(L"APPDATA");
    if (app.empty()) return L"";
    const HANDLE h = CreateFileW((app + L"\\" + launcher + L"\\launcher-config.json").c_str(), GENERIC_READ, 7, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return L"";
    std::string s(65536, 0), v;
    DWORD n = 0;
    if (!ReadFile(h, &s[0], DWORD(s.size()), &n, nullptr)) n = 0;
    CloseHandle(h), s.resize(n);
    size_t i = s.find("\"gameDir\"");
    if (i == s.npos || (i = s.find_first_not_of(" \t\r\n:", i + 9)) == s.npos || s[i] != '"') return L"";
    for (++i; i < s.size() && s[i] != '"'; ++i) v += s[i] == '\\' && i + 1 < s.size() ? s[++i] : s[i];
    std::wstring w(v.size(), 0);
    w.resize(v.empty() ? 0 : size_t(MultiByteToWideChar(CP_UTF8, 0, v.data(), int(v.size()), &w[0], int(w.size()))));
    return w;
}
// The folders the launcher names: in its settings, in the game's environment, on its command line, and where it was started.
inline void addNamed(std::vector<Place>& to) {
    static const struct { const wchar_t* name; const char* how; } vars[] = {{L"VICEHOOK_GAME_DIR", "VICEHOOK_GAME_DIR"}, {L"VISE_GAME_DIR", "VISE_GAME_DIR"}, {L"LARP_GAME_DIR", "LARP_GAME_DIR"}, {L"VICTORY_GAME_DIR", "VICTORY_GAME_DIR"}};
    for (const auto& v : vars) add(to, env(v.name), v.how, 4);
    if (wchar_t* const all = GetEnvironmentStringsW()) {  // other launchers' own, by the way those are named
        for (const wchar_t* e = all; *e; e += wcslen(e) + 1)
            if (const wchar_t* is = wcschr(e + 1, L'='); is && is - e > 9 && !_wcsnicmp(is - 9, L"_GAME_DIR", 9)) add(to, is + 1, "a launcher's GAME_DIR", 4);
        FreeEnvironmentStringsW(all);
    }
    for (const wchar_t* launcher : {L"app.skuza.vodka", L"app.tequila.launcher"})
        if (const std::wstring d = launcherFolder(launcher); !d.empty()) add(to, d + L"\\game", "the launcher's settings"), add(to, d, "the launcher's settings", 4);
    std::wstring word; bool quoted = false, first = true;
    for (const wchar_t* c = GetCommandLineW();; ++c) {
        if (*c == L'"') quoted = !quoted;
        else if (*c && (quoted || (*c != L' ' && *c != L'\t'))) word += *c;
        else {
            const size_t is = word.find(L'=');  // --game=D:\Games\...
            for (std::wstring w : {word, is == word.npos ? std::wstring() : word.substr(is + 1)}) {
                if (first || w.find_first_of(L"\\/") == w.npos) continue;
                const DWORD a = GetFileAttributesW(w.c_str());
                if (a != INVALID_FILE_ATTRIBUTES) add(to, a & FILE_ATTRIBUTE_DIRECTORY ? w : w.substr(0, w.find_last_of(L"\\/")), "the command line", 4);
            }
            if (!word.empty()) first = false;
            word.clear();
            if (!*c) break;
        }
    }
    wchar_t d[4096];
    if (const DWORD n = GetCurrentDirectoryW(4096, d); n && n < 4096) add(to, d, "the folder it was started in", 4);
    add(to, programFolder(), "the folders above the program", 4);
}

// The packs.rpf this process has open. Asking about a handle can wait for ever when another thread is busy with it, so a thread of its
// own asks, and a handle it gets stuck on is left out from then on.
class Open {
    struct Work { std::vector<HANDLE> all; std::atomic<size_t> at{0}; std::vector<std::wstring> found; HMODULE self; HANDLE done; ~Work() { if (done) CloseHandle(done); } };
    std::vector<HANDLE> stuck_;
    std::string says_ = "not looked at";
    bool off_ = false;

    // This process's file handles that can be read from.
    static bool handles(std::vector<HANDLE>& out, std::string& says) {
        using Ask = LONG(WINAPI*)(HANDLE, ULONG, void*, ULONG, ULONG*);
        using AskAll = LONG(WINAPI*)(ULONG, void*, ULONG, ULONG*);
        const HMODULE nt = GetModuleHandleW(L"ntdll.dll");
        const auto ask = reinterpret_cast<Ask>(reinterpret_cast<void*>(GetProcAddress(nt, "NtQueryInformationProcess")));
        const auto askAll = reinterpret_cast<AskAll>(reinterpret_cast<void*>(GetProcAddress(nt, "NtQuerySystemInformation")));
        wchar_t self[4096];
        if (!GetModuleFileNameW(nullptr, self, 4096)) return says = "no program name", false;
        const HANDLE mine = CreateFileW(self, GENERIC_READ, 7, nullptr, OPEN_EXISTING, 0, nullptr);  // a file handle, to see what those look like
        if (mine == INVALID_HANDLE_VALUE) return says = "the program's own file didn't open", false;
        struct One { uintptr_t handle, count, pointers; uint32_t access, type, attributes, none; };                       // process, 51
        struct Any { void* object; uintptr_t pid, handle; uint32_t access; uint16_t trace, type; uint32_t attributes, none; };  // system, 64
        static_assert(sizeof(One) == 40 && sizeof(Any) == 40, "as Windows lays them out");
        struct Seen { uintptr_t handle; uint32_t access, type; };
        std::vector<Seen> seen;
        for (int way = 0; way < 2 && seen.empty(); ++way) {
            std::vector<uint64_t> b(1 << 14);
            LONG r = -1;
            for (int i = 0; i < 12; ++i) {
                const ULONG n = ULONG(b.size() * 8);
                r = way ? (askAll ? askAll(64, b.data(), n, nullptr) : -1) : (ask ? ask(GetCurrentProcess(), 51, b.data(), n, nullptr) : -1);
                if (r != LONG(0xC0000004) && r != LONG(0xC0000023) && r != LONG(0x80000005)) break;  // too small
                b.resize(b.size() * 2);
            }
            if (r < 0) continue;
            const size_t n = std::min(size_t(b[0]), (b.size() * 8 - 16) / 40);
            for (size_t i = 0; i < n; ++i) {
                const char* p = reinterpret_cast<const char*>(b.data()) + 16 + 40 * i;
                if (way) { Any a; memcpy(&a, p, 40); if (a.pid == GetCurrentProcessId()) seen.push_back({a.handle, a.access, a.type}); }
                else { One a; memcpy(&a, p, 40); seen.push_back({a.handle, a.access, a.type}); }
            }
        }
        uint32_t file = ~0u;
        for (const Seen& s : seen) if (s.handle == uintptr_t(mine)) file = s.type;
        for (const Seen& s : seen) if (file != ~0u && s.type == file && s.access & 1 && s.handle != uintptr_t(mine)) out.push_back(HANDLE(s.handle));
        CloseHandle(mine);
        return says = file == ~0u ? "Windows didn't list them" : std::to_string(out.size()) + " files", file != ~0u;
    }
    static DWORD WINAPI look(void* p) {
        std::unique_ptr<std::shared_ptr<Work>> own(static_cast<std::shared_ptr<Work>*>(p));
        const HMODULE self = (*own)->self;
        {
            Work& w = **own;
            std::vector<wchar_t> n(4096);
            for (; w.at < w.all.size(); ++w.at) {
                const HANDLE h = w.all[w.at];
                if (GetFileType(h) != FILE_TYPE_DISK) continue;
                const DWORD k = GetFinalPathNameByHandleW(h, n.data(), 4096, 8 /* FILE_NAME_OPENED */);
                if (!k || k >= 4096) continue;
                std::wstring s(n.data(), k);
                if (s.size() < 10 || _wcsicmp(s.c_str() + s.size() - 10, L"\\packs.rpf")) continue;
                if (!s.compare(0, 8, L"\\\\?\\UNC\\")) s = L"\\\\" + s.substr(8);
                else if (!s.compare(0, 4, L"\\\\?\\")) s = s.substr(4);
                w.found.push_back(s);
            }
            SetEvent(w.done);
        }
        own.reset();
        FreeLibraryAndExitThread(self, 0);
    }

public:
    const std::string& says() const { return says_; }
    std::vector<std::wstring> files() {
        if (off_) return {};
        // A game that wants to be stopped at the first handle that's gone: one can go while we ask, so we don't.
        using Policy = BOOL(WINAPI*)(HANDLE, int, void*, SIZE_T);
        DWORD strict = 0;
        if (const auto f = reinterpret_cast<Policy>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetProcessMitigationPolicy")));
            f && f(GetCurrentProcess(), 3, &strict, sizeof strict) && strict & 1) return off_ = true, says_ = "left alone, the game is strict about them", std::vector<std::wstring>();
        const auto w = std::make_shared<Work>();
        w->done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        std::vector<HANDLE> all;
        if (!w->done || !handles(all, says_)) return {};
        for (HANDLE h : all) { bool s = false; for (HANDLE k : stuck_) s |= k == h; if (!s) w->all.push_back(h); }
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&look), &w->self)) return {};
        auto* own = new std::shared_ptr<Work>(w);
        const HANDLE t = CreateThread(nullptr, 0, look, own, 0, nullptr);
        if (!t) return delete own, FreeLibrary(w->self), std::vector<std::wstring>();
        CloseHandle(t);
        for (size_t before = SIZE_MAX;;) {  // as long as it gets on
            if (WaitForSingleObject(w->done, 2000) == WAIT_OBJECT_0) break;
            const size_t at = w->at;
            if (at != before) { before = at; continue; }
            if (at < w->all.size()) stuck_.push_back(w->all[at]);
            off_ = stuck_.size() >= 8;
            says_ += ", stuck on one";
            return {};
        }
        if (!stuck_.empty()) says_ += ", " + std::to_string(stuck_.size()) + " left out";
        return w->found;
    }
};
}  // namespace find
