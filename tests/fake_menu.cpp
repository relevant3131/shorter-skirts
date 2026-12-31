// A stand-in SolaceVI menu with add-ons: the menu's side of sdk/solacevi_addon.h with the same checks and limits, and a hand on it for
// the tests. What a real menu draws is only written down here.
#include "solacevi_addon.h"

#include <algorithm>
#include <cstring>
#include <deque>
#include <map>
#include <set>
#include <string>
#include <vector>

#define X extern "C" __declspec(dllexport)
struct Shown { uint32_t kind, flags; std::string id, label, help, value, group, icon, unit; int number, least, most, step, decimals; };
static bool g_in, g_on = true;
static int g_number, g_pages, g_asks, g_bad;
static std::string g_id, g_title, g_said, g_author, g_version;
static std::vector<Shown> g_rows;
static std::deque<SolaceEvent> g_events;

static std::string text(const char* s, size_t most) { const std::string t = s ? s : ""; if (t.size() > most) ++g_bad; return t; }  // the real one cuts it
static void send(uint32_t what, const char* row = "", int number = 0) { SolaceEvent e{}; e.size = sizeof e, e.what = what, e.number = number; strcpy(e.page, *row ? "main" : ""), strcpy(e.row, row); g_events.push_back(e); }
static int32_t join(const SolaceAddon* a) {
    if (!a || a->size < sizeof *a) return SOLACE_BAD;
    if (g_in) return SOLACE_SAME_ID;
    g_id = text(a->id, 63), g_author = text(a->author, 40), g_version = text(a->version, 24), text(a->name, 40), text(a->help, 200);
    if (g_id.empty() || !a->name || !*a->name) return SOLACE_BAD;
    for (char c : g_id) if (!strchr("abcdefghijklmnopqrstuvwxyz0123456789-_.", c)) return SOLACE_BAD;
    return g_in = true, g_events.clear(), ++g_number;
}
static void leave(int32_t me) { if (me == g_number) g_in = false; }
static int32_t page(int32_t me, const char* id, const char* title, const SolaceRow* rows, int32_t count) {
    if (!g_in || me != g_number) return SOLACE_NOT_YOURS;
    if (!id || strcmp(id, "main") || count < 1 || !rows || count > 200) return ++g_bad, SOLACE_BAD;
    std::vector<Shown> made; std::set<std::string> ids;
    for (int i = 0; i < count; ++i) {
        const SolaceRow& r = rows[i];
        Shown s{r.kind, r.flags, text(r.id, 63), text(r.label, 80), text(r.help, 300), text(r.value, 200), text(r.group, 40), text(r.icon, 24), text(r.unit, 12), r.number, r.least, r.most, r.step, r.decimals};
        const bool slider = r.kind == SOLACE_SLIDER;
        if (r.size != sizeof r || r.kind < 1 || r.kind > 8 || s.label.empty() || s.id.empty() || !ids.insert(s.id).second || (slider && (r.most <= r.least || r.step <= 0 || r.decimals < 0 || r.decimals > 3 || r.number < r.least || r.number > r.most))) return ++g_bad, SOLACE_BAD;
        made.push_back(s);
    }
    g_rows = made, g_title = text(title, 40), ++g_pages;
    return 0;
}
static int32_t event(int32_t me, SolaceEvent* e) {
    if (!g_in || me != g_number) return SOLACE_NOT_YOURS;
    ++g_asks;
    if (g_events.empty()) return 0;
    *e = g_events.front(), g_events.pop_front();
    return 1;
}
static int32_t words(int32_t, char*, int32_t) { return 0; }
static int32_t message(int32_t me, const char* t) { if (!g_in || me != g_number) return SOLACE_NOT_YOURS; g_said += text(t, 200) + "\n"; return 0; }
static int32_t open(int32_t, const char*) { return SOLACE_BAD; }
static int32_t state(int32_t me, SolaceState* s) {
    if (!g_in || me != g_number) return SOLACE_NOT_YOURS;
    s->on = g_on, s->menu_open = 1, s->shown = 1, s->who = 2, strcpy(s->language, "en"), strcpy(s->menu_version, "2.1.0");
    return 0;
}
static const SolaceApi kApi = {sizeof(SolaceApi), 1, join, leave, page, event, words, message, open, state};

X int SVI_CopyRuns() { return 1; }
X int SVI_HookChainSelfTest(char*, int) { return 0; }
X void menuUp(int up) { solace_board()->api = up ? &kApi : nullptr; if (!up) g_in = false, g_rows.clear(); }
X void menuSwitch(int on) { g_on = on != 0; if (g_in) send(on ? SOLACE_ON : SOLACE_OFF); }
X int menuUse(const char* row, int number) {  // what the player does on a row: false when it isn't there or grey
    for (Shown& r : g_rows) if (r.id == row && !(r.flags & SOLACE_GREY)) {
        if (r.kind == SOLACE_SLIDER) return r.number = number, send(SOLACE_CHANGED, row, number), 1;
        if (r.kind == SOLACE_BUTTON) return send(SOLACE_PRESSED, row), 1;
    }
    return 0;
}
X const char* menuShows(const char* row) { for (Shown& r : g_rows) if (r.id == row) return r.value.c_str(); return "(no such row)"; }
X int menuAt(const char* row) { for (Shown& r : g_rows) if (r.id == row) return r.number; return -1; }
X const char* menuSaid() { return g_said.c_str(); }
X void menuCounts(int* in, int* pages, int* asks, int* bad) { *in = g_in, *pages = g_pages, *asks = g_asks, *bad = g_bad; }
X int menuDump(const char* path) {  // every row, for showing it in the real menu's own test
    FILE* f = fopen(path, "wb");
    if (!f) return 0;
    for (const Shown& r : g_rows) fprintf(f, "%u\t%u\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%d\t%d\t%d\t%d\t%d\n", r.kind, r.flags, r.id.c_str(), r.label.c_str(), r.help.c_str(), r.value.c_str(), r.group.c_str(), r.icon.c_str(), r.unit.c_str(), r.number, r.least, r.most, r.step, r.decimals);
    return fclose(f), 1;
}
X const char* menuPicture() {
    static std::string s;
    s = "[" + g_title + "]  " + g_id + " " + g_version + " by " + g_author + "\n";
    for (Shown& r : g_rows) {
        char v[64] = "";
        if (r.kind == SOLACE_SLIDER) snprintf(v, sizeof v, "%.*f%s", r.decimals, r.number / (r.decimals ? 10. : 1.), r.unit.c_str());
        if (!r.group.empty()) s += "  -- " + r.group + "\n";
        s += "  " + r.label + ": " + v + r.value + (r.flags & 1 ? "  (grey)" : "") + "\n        " + r.help + "\n";
    }
    return s.c_str();
}
