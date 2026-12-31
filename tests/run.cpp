// Runs the built plugin in a folder like the mods folder, against a stand-in ViceHook. run.exe CASE, see build_linux.sh. With the game's
// own skirt (FAKE_GAME: a folder with a packs.rpf), "shape" writes down what is handed over. This program is the game: it can have a
// packs.rpf open itself (T_OPEN), for itself alone (T_LOCK), T_AFTER ms after it started, and for T_FOR ms.
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#define I extern "C" __declspec(dllimport)
I void fakeRun();
I const char* fakeSaid();
I const char* fakeLog();
I int fakeSwaps();
I void fakePlayed(int*, int*, int*);
I int fakeDump(const char*);
I void fakeEach(void (*)());
I void fakeOver();
I void fakeWear(int);
I void fakeStream();

static int g_bad;
static void check(bool ok, const char* what) { printf("%s  %s\n", ok ? "ok  " : "FAIL", what), fflush(stdout), g_bad += !ok; }
static bool says(const char* s) { return strstr(fakeSaid(), s) != nullptr; }
static bool logs(const char* s) { return strstr(fakeLog(), s) != nullptr; }

static const char* env(const char* n) { const char* v = getenv(n); return v ? v : ""; }
static HANDLE take() {
    const std::string open = env("T_OPEN"), lock = env("T_LOCK");
    if (open.empty() && lock.empty()) return nullptr;
    const HANDLE h = CreateFileA((open + lock).c_str(), GENERIC_READ, lock.empty() ? FILE_SHARE_READ : 0, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
    check(h != INVALID_HANDLE_VALUE, "the game opens its packs.rpf");
    return h;
}
static DWORD WINAPI later(void* had) {
    if (!had) Sleep(DWORD(atoi(env("T_AFTER"))));
    const HANDLE h = had ? had : take();
    if (const int ms = atoi(env("T_FOR"))) Sleep(DWORD(ms)), CloseHandle(h);
    return 0;
}

#include "addon.inc"

int main(int argc, char** argv) {
    const std::string how = argc > 1 ? argv[1] : "";
    if (*env("T_APPDATA")) SetEnvironmentVariableA("APPDATA", env("T_APPDATA"));  // Wine sets its own
    if (*env("T_AFTER")) CloseHandle(CreateThread(nullptr, 0, later, atoi(env("T_AFTER")) ? nullptr : take(), 0, nullptr));
    else take();
    CreatePipe(new HANDLE, new HANDLE, nullptr, 0);  // files that aren't, as every program has
    wchar_t me[4096];
    std::wstring at(me, GetModuleFileNameW(nullptr, me, 4096));
    at.resize(at.rfind(L'\\') + 1);
    const std::string which = *env("T_MENU") ? env("T_MENU") : "SolaceVI.asi";
    const std::wstring menu(which.begin(), which.end());
    if (how != "nomenu") check(LoadLibraryW((at + menu).c_str()) != nullptr, "a stand-in menu loads");
    const HMODULE plugin = LoadLibraryW((at + L"ShorterSkirts.asi").c_str());
    check(plugin != nullptr, "the plugin loads");
    if (how == "nomenu" || how == "notmenu") Sleep(10500);  // it waits ten seconds for the menu
    if (how == "shape" || how.compare(0, 5, "addon") == 0) Sleep(3000);
    if (how.compare(0, 5, "addon") == 0) return addonCase(how, plugin, at);
    const int before = fakeSwaps();
    fakeRun();
    const bool worn = how == "shape" || how == "late" || how == "unused" || how == "answered";
    if (!worn) check(!before && !fakeSwaps(), "nothing is changed");
    if (how == "nomenu" || how == "notmenu") check(says("needs the SolaceVI menu"), "without the menu: it says what it needs");
    else if (how == "nogame") check(says("can't find your game's files") && says("open options.ini") && GetFileAttributesW((at + L"Shorter Skirts\\options.ini").c_str()) != INVALID_FILE_ATTRIBUTES, "no game files: it says what to do, and the file for it is there");
    else if (how == "wrongfolder") check(says("can't find packs.rpf in the folder you wrote in options.ini"), "a wrong folder in options.ini: it says so");
    else if (how == "closed") check(says("found your game's files but can't open them (error 32)") && !says("can't find"), "found but not opened: it says that instead");
    else if (how == "other") check(says("delete Pleated Mini from the SolaceVI Clothing folder"), "another mod has the same skirt: it stays out of the way and says what to do");
    else if (how == "empty") check(says("folder is missing"), "no folder: it says so");
    else if (how == "refused") check(says("didn't take its shape"), "one piece refused: all of them are taken back, and it says so");
    else if (how == "unknown") check(says("this version of the game has another skirt"), "another version's skirt: it stays as it is, and it says so");
    else if (how == "zero") check(says("0 cm shorter, hug 0"), "both on 0: the game's own skirt");
    else if (how == "design") check(says("Purple needs a newer SolaceVI: Shorter Skirts"), "a design for a newer version: it says so");
    else if (how == "shape") {
        check(before > 0 && fakeSwaps() == before && !says("can't"), "the skirt is handed over before the game's scripts run");
        check(fakeDump("handed.bin") == before, "and written down for the comparison");
    }
    else if (how == "unused") {
        check(says("is ready:") && says("Take it off, wait a few seconds") && says("send log.txt") && !says("using ours now"), "worn and never used: it says so, and what to do");
        check(strstr(fakeSaid(), "Take it off") < strstr(fakeSaid(), "send log.txt"), "first to try again, then to send the log");
    } else if (how == "late") {
        check(!before && fakeSwaps() > 0 && !says("can't"), "found late: the skirt is still handed over");
        check(fakeDump("handed.bin") == fakeSwaps(), "and written down for the comparison");
    }
    if (worn && (getenv("FAKE_VISE") || how == "answered")) {
        int pieces, given, wrong;
        fakePlayed(&pieces, &given, &wrong);
        printf("%d pieces, %d given, %d wrong\n", pieces, given, wrong);
        check(pieces > 5 && given == pieces && !wrong, "the game gets every piece when it reads the skirt, and its own bytes for the rest");
        check(says("is ready:") && says("the game is using ours now"), "it says when the game uses it, and not before");
    } else if (worn && how != "unused") check(!says("is ready") && !says("still uses"), "the game has it from the start: it just says how short");
    if (GetFileAttributesW((at + L"Shorter Skirts").c_str()) != INVALID_FILE_ATTRIBUTES) {
        FILE* f = _wfopen((at + L"Shorter Skirts\\log.txt").c_str(), L"rb");
        std::string s(65536, 0); s.resize(f ? fread(&s[0], 1, s.size(), f) : 0); if (f) fclose(f);
        const char* me = getenv("USERNAME");
        check(how == "nomenu" || how == "notmenu" || how == "other" || how == "empty" || (s.find("told: ") != s.npos && s.find(":\\") == s.npos && s.find("someone") == s.npos && (!me || s.find(std::string("\\") + me) == s.npos)), "log.txt is there, with no folder in it");
        if (worn && (getenv("FAKE_VISE") || how == "answered")) check(s.find("9 of the skirt answered with ours") != s.npos && s.find("the game is using ours now") != s.npos, "and it says what the game asked for");
        printf("--- log.txt\n%s---\n", s.c_str());
    }
    const std::string news = env("T_NEWS");
    check(news.empty() ? !says("is out") : says(news.c_str()), news.empty() ? "no word of a newer version" : "it says that a newer version is out, once");
    if (!news.empty()) check(strstr(strstr(fakeSaid(), "is out") + 1, "is out") == nullptr, "and only once");
    if (const char* me8 = getenv("USERNAME")) check(!logs((std::string("\\") + me8 + "\\").c_str()), "the player's name isn't in the log");
    check(!logs("someone"), "nor another one's");
    printf("%s%s", fakeSaid(), fakeLog());
    FreeLibrary(plugin);
    printf(g_bad ? "%d failed\n" : "all passed\n", g_bad);
    return g_bad != 0;
}
