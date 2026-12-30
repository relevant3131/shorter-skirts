// Runs the built plugin in a folder like the mods folder, against a stand-in ViceHook. run.exe CASE, see build_linux.sh. With the game's
// own skirt (FAKE_GAME: a folder with a packs.rpf), "shape" writes down what is handed over.
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <string>

#define I extern "C" __declspec(dllimport)
I void fakeRun();
I const char* fakeSaid();
I const char* fakeLog();
I int fakeSwaps();
I int fakeDump(const char*);

static int g_bad;
static void check(bool ok, const char* what) { printf("%s  %s\n", ok ? "ok  " : "FAIL", what), fflush(stdout), g_bad += !ok; }
static bool says(const char* s) { return strstr(fakeSaid(), s) != nullptr; }
static bool logs(const char* s) { return strstr(fakeLog(), s) != nullptr; }

int main(int argc, char** argv) {
    const std::string how = argc > 1 ? argv[1] : "";
    if (how != "nomenu") check(LoadLibraryW(L".\\OutfitBodyManager.asi") != nullptr, "a stand-in menu loads");
    const HMODULE plugin = LoadLibraryW(L".\\ShorterSkirts.asi");
    check(plugin != nullptr, "the plugin loads");
    if (how == "nomenu") Sleep(10500);  // it waits ten seconds for the menu
    if (how == "shape") Sleep(1500);
    const int before = fakeSwaps();
    fakeRun();
    if (how != "shape") check(!before && !fakeSwaps(), "nothing is changed");
    if (how == "nomenu") check(says("needs the Outfit & Body Manager menu"), "without the menu: it says what it needs");
    else if (how == "nogame") check(says("Pleated Mini can't be changed: the game's packs.rpf wasn't found"), "no game files: it says so");
    else if (how == "other") check(says("delete Pleated Mini from the SolaceVI Clothing folder"), "another mod has the same skirt: it stays out of the way and says what to do");
    else if (how == "empty") check(says("folder is missing"), "no folder: it says so");
    else if (how == "refused") check(says("ViceHook didn't take its shape"), "one piece refused: all of them are taken back, and it says so");
    else if (how == "unknown") check(says("this version of the game has another skirt"), "another version's skirt: it stays as it is, and it says so");
    else if (how == "zero") check(says("0 cm shorter, hug 0"), "both on 0: the game's own skirt");
    else if (how == "design") check(says("Purple needs a newer Shorter Skirts"), "a design for a newer version: it says so");
    else if (how == "shape") {
        check(before > 0 && fakeSwaps() == before && !says("can't") && logs("the game has read it"), "the skirt is handed over before the game's scripts run");
        check(fakeDump("handed.bin") == before, "and written down for the comparison");
    }
    printf("%s%s", fakeSaid(), fakeLog());
    FreeLibrary(plugin);
    printf(g_bad ? "%d failed\n" : "all passed\n", g_bad);
    return g_bad != 0;
}
