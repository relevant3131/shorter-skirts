// The page in the menu, tried from the menu's side (fake_menu.cpp), in steps: each does something, waits, and looks. For run.cpp.
#include <functional>
#include <vector>
struct Step { const char* what; std::function<void()> act; std::function<bool()> until; DWORD atLeast; };
static std::vector<Step> g_steps;
static size_t g_step;
static DWORD g_since;
static bool g_acted;
static void eachWait() {
    if (g_step == g_steps.size()) return fakeOver();
    Step& s = g_steps[g_step];
    const DWORD now = GetTickCount();
    if (!g_acted) return g_acted = true, g_since = now, s.act();
    const bool ok = now - g_since >= s.atLeast && s.until();
    if (!ok && now - g_since < 25000 + s.atLeast) return;
    check(ok, s.what);
    ++g_step, g_acted = false;
}
static std::string fileText(const std::wstring& p) { FILE* f = _wfopen(p.c_str(), L"rb"); std::string s(65536, 0); s.resize(f ? fread(&s[0], 1, s.size(), f) : 0); if (f) fclose(f); return s; }
static bool has(const std::string& s, const char* t) { return s.find(t) != s.npos; }

static int addonCase(const std::string& how, HMODULE plugin, const std::wstring& at) {
    const HMODULE m = GetModuleHandleW(L"SolaceVI.asi");
#define M(n, t) const auto n = reinterpret_cast<t>(reinterpret_cast<void*>(GetProcAddress(m, #n)))
    M(menuUp, void (*)(int)); M(menuSwitch, void (*)(int)); M(menuUse, int (*)(const char*, int)); M(menuShows, const char* (*)(const char*)); M(menuAt, int (*)(const char*));
    M(menuSaid, const char* (*)()); M(menuCounts, void (*)(int*, int*, int*, int*)); M(menuPicture, const char* (*)()); M(menuDump, int (*)(const char*));
    const std::wstring settings = at + L"Shorter Skirts\\Pleated Mini\\settings.ini", options = at + L"Shorter Skirts\\options.ini";
    const auto shows = [=](const char* t) { return strstr(menuShows("now0"), t) != nullptr; };
    const auto told = [=](const char* t) { return strstr(menuSaid(), t) != nullptr; };
    const auto none = [] {};
    const auto yes = [] { return true; };
    const bool vise = *env("FAKE_VISE");
    const std::string before = fileText(settings);
    const auto step = [](const char* what, std::function<void()> act, std::function<bool()> until, DWORD atLeast = 0) { g_steps.push_back({what, act, until, atLeast}); };
    const auto off = [&] { step("she takes it off", [] { fakeWear(0); }, yes, 1500); };
    const auto on = [&](bool reads) { step("and puts it on again", [reads] { if (reads) fakeStream(); fakeWear(1); }, yes, 1500); };
    static int had;
    if (how == "addon" || how == "addon-vise") {
        menuUp(1);
        step("the page is there", none, [=] { return menuAt("up0") == 35 && menuAt("hug0") == 100; });
        step("and it says how the skirt is", [=] { printf("%s", menuPicture()); menuDump("page-start.tsv"); had = fakeSwaps(), fakeWear(1), fakeStream(); }, [=] { return shows("3.5 cm shorter, hug 100%"); });
        step("the sliders alone change nothing", [=] { menuUse("up0", 45), menuUse("up0", 50); }, [=] { return fakeSwaps() == had && fileText(settings) == before && !strcmp(menuShows("use0"), "Not used yet"); }, 500);
        step("the button hands the new size over", [=] { menuUse("use0", 0); }, [=] { return shows("Put the skirt on again") && fakeSwaps() == had && told("5 cm shorter, hug 100%. Take the skirt off"); });
        step("and it's saved, with the rest of settings.ini as it was", [] { fakeDump("size 5 100.bin"); }, [=] { const std::string s = fileText(settings); return has(s, "shorter=5") && has(s, "hug=100") && has(s, "; 0 is the game's own flare") && has(s, "[skirt]"); });
        off(), on(true);
        step("once the game reads it, the page says so", none, [=] { return shows("5 cm shorter, hug 100%") && told("the game is using ours now, 5 cm") && menuDump("page-used.tsv"); });
        if (vise) step("every piece of the new size is given, and nothing else", none, [] { int p, g, w; fakePlayed(&p, &g, &w); printf("%d pieces, %d given, %d wrong\n", p, g, w); return p > 5 && p == g && !w; });
        step("another hug", [=] { menuUse("hug0", 50), menuUse("use0", 0); }, [=] { return shows("Put the skirt on again") && told("5 cm shorter, hug 50%"); });
        step("worn all along: no word of a restart yet", none, [=] { return !told("restart the game to see it"); }, 11500);
        off(), on(false);
        step("put on again and not read: it says to restart", none, [=] { return shows("Restart the game") && told("restart the game to see it") && menuDump("page-restart.tsv"); });
        step("switched off: it takes everything out, and remembers", [=] { menuSwitch(0); }, [=] { return !fakeSwaps() && has(fileText(options), "off=1") && told("Off. Take the skirt off"); });
        step("switched on: the last size is back", [=] { menuSwitch(1); }, [=] { return fakeSwaps() == had && !has(fileText(options), "off=1"); });
        step("the way it came", [=] { menuUse("usual0", 0); }, [=] { return menuAt("up0") == 35 && menuAt("hug0") == 100 && told("\n3.5 cm shorter, hug 100%. ") && fakeSwaps() == had && fakeDump("handed.bin") == had; });
        step("the menu goes: the skirt stays", [=] { menuUp(0); }, [=] { return fakeSwaps() == had; }, 1500);
        step("the menu comes back, and the page with it", [=] { menuUp(1); }, [=] { return menuAt("up0") == 35; });
        step("both on 0: the game's own", [=] { menuUse("up0", 0), menuUse("hug0", 0), menuUse("use0", 0); }, [=] { return !fakeSwaps() && shows("The game's own"); });
        step("many changes at once: the last one counts", [=] { for (int i = 1; i <= 10; ++i) menuUse("up0", i * 10), menuUse("hug0", i * 10), menuUse("use0", 0); menuUse("up0", 50), menuUse("hug0", 100), menuUse("use0", 0); }, [=] { return fakeSwaps() == had && shows("again") && fakeDump("last.bin") == had; }, 1500);
    } else if (how == "addon-off") {  // switched off when the game started
        menuUp(1), menuSwitch(0);
        check(!fakeSwaps(), "switched off last time: nothing is handed over at the start");
        step("and nothing after, or said", none, [=] { int in, p, a, b; menuCounts(&in, &p, &a, &b); return in && !fakeSwaps() && !says("cm shorter"); }, 1500);
        step("switched on: the skirt goes in", [=] { menuSwitch(1); }, [=] { return fakeSwaps() > 0 && told("3.5 cm shorter, hug 100%"); });
        step("the same one as ever", none, [] { return fakeDump("handed.bin") == fakeSwaps(); });
    } else if (how == "addon-app") {  // switched off in the desktop app since
        menuUp(1), menuSwitch(0);
        check(fakeSwaps() > 0, "it was on the last time: handed over at the start");
        step("switched off meanwhile: it's taken out", none, [=] { return !fakeSwaps() && has(fileText(options), "off=1"); }, 6500);
    } else {  // addon-gone: switched off, and then a menu without add-ons
        check(!fakeSwaps(), "switched off last time: nothing at the start");
        step("no menu to switch it on in: it's on again", none, [=] { return fakeSwaps() > 0 && says("3.5 cm shorter") && !has(fileText(options), "off=1") && fakeDump("handed.bin") == fakeSwaps(); });
    }
    fakeEach(eachWait);
    fakeRun();
    check(g_step == g_steps.size(), "all steps were made");
    if (how == "addon-gone") {
        check(has(fileText(at + L"Shorter Skirts\\log.txt"), "a page in the menu: no"), "log.txt says it has no page");
        printf(g_bad ? "%d failed\n" : "all passed\n", g_bad);
        return g_bad != 0;
    }
    int in, pages, asks, bad;
    menuCounts(&in, &pages, &asks, &bad);
    check(in && !bad && pages < 60, "the menu took every page as it was, and not one each frame");
    const std::string log = fileText(at + L"Shorter Skirts\\log.txt");
    check(has(log, "a page in the menu: yes, menu 2.1.0"), "log.txt says whether it has a page");
    printf("%s--- told in the menu\n%s--- told\n%s--- log.txt\n%s---\n%s", menuPicture(), menuSaid(), fakeSaid(), log.c_str(), fakeLog());
    printf("%d pages, asked %d times\n", pages, asks);
    if (!vise) {
        FreeLibrary(plugin);
        menuCounts(&in, &pages, &asks, &bad);
        check(!in, "taken out of the game, it leaves the menu");
    }
    printf(g_bad ? "%d failed\n" : "all passed\n", g_bad);
    return g_bad != 0;
}
