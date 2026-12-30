// Runs the built plugin in a folder like the mods folder, against a stand-in ViceHook. run.exe CASE, see build_linux.sh. With the game's
// own skirt (FAKE_GAME: a folder with a packs.rpf), "shape" writes down what is handed over. This program is the game: it can have a
// packs.rpf open itself (T_OPEN), for itself alone (T_LOCK), T_AFTER ms after the scripts started, and for T_FOR ms.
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
I int fakeRead();
I int fakeDump(const char*);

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
static DWORD WINAPI later(void*) {
    Sleep(DWORD(atoi(env("T_AFTER"))));
    const HANDLE h = take();
    if (const int ms = atoi(env("T_FOR"))) Sleep(DWORD(ms)), CloseHandle(h);
    return 0;
}

int main(int argc, char** argv) {
    const std::string how = argc > 1 ? argv[1] : "";
    if (*env("T_APPDATA")) SetEnvironmentVariableA("APPDATA", env("T_APPDATA"));  // Wine sets its own
    if (*env("T_AFTER")) CloseHandle(CreateThread(nullptr, 0, later, nullptr, 0, nullptr));
    else take();
    CreatePipe(new HANDLE, new HANDLE, nullptr, 0);  // files that aren't, as every program has
    wchar_t me[4096];
    std::wstring at(me, GetModuleFileNameW(nullptr, me, 4096));
    at.resize(at.rfind(L'\\') + 1);
    if (how != "nomenu") check(LoadLibraryW((at + L"OutfitBodyManager.asi").c_str()) != nullptr, "a stand-in menu loads");
    const HMODULE plugin = LoadLibraryW((at + L"ShorterSkirts.asi").c_str());
    check(plugin != nullptr, "the plugin loads");
    if (how == "nomenu") Sleep(10500);  // it waits ten seconds for the menu
    if (how == "shape") Sleep(3000);
    const int before = fakeSwaps();
    fakeRun();
    const bool worn = how == "shape" || how == "late" || how == "update";
    if (!worn) check(!before && !fakeSwaps(), "nothing is changed");
    if (how == "nomenu") check(says("needs the Outfit & Body Manager menu"), "without the menu: it says what it needs");
    else if (how == "nogame") check(says("can't find your game's files") && says("open options.ini") && GetFileAttributesW((at + L"Shorter Skirts\\options.ini").c_str()) != INVALID_FILE_ATTRIBUTES, "no game files: it says what to do, and the file for it is there");
    else if (how == "wrongfolder") check(says("can't find packs.rpf in the folder you wrote in options.ini"), "a wrong folder in options.ini: it says so");
    else if (how == "closed") check(says("found your game's files but can't open them (error 32)") && !says("can't find"), "found but not opened: it says that instead");
    else if (how == "other") check(says("delete Pleated Mini from the SolaceVI Clothing folder"), "another mod has the same skirt: it stays out of the way and says what to do");
    else if (how == "empty") check(says("folder is missing"), "no folder: it says so");
    else if (how == "refused") check(says("didn't take its shape"), "one piece refused: all of them are taken back, and it says so");
    else if (how == "unknown") check(says("this version of the game has another skirt"), "another version's skirt: it stays as it is, and it says so");
    else if (how == "zero") check(says("0 cm shorter, hug 0"), "both on 0: the game's own skirt");
    else if (how == "design") check(says("Purple needs a newer Shorter Skirts"), "a design for a newer version: it says so");
    else if (how == "shape") {
        check(before > 0 && fakeSwaps() == before && !says("can't") && logs("the game has read it"), "the skirt is handed over before the game's scripts run");
        check(fakeDump("handed.bin") == before, "and written down for the comparison");
    }
    else if (how == "late") {
        check(!before && fakeSwaps() > 0 && says("take it off and put it on again") && !says("can't"), "found late: the skirt is still handed over, and it says how to see it");
        check(fakeDump("handed.bin") == fakeSwaps(), "and written down for the comparison");
    }
    if (worn) check(fakeRead() == fakeSwaps(), "the game gets every piece when it reads the skirt");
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
