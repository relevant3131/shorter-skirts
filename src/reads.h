// Only where VISE is in the game: answers the game's reads of the skirt itself, and counts them for the log.
//
// The game reads its files through the console's DirectStorage: a factory opens files and makes queues, and a queue's EnqueueRequest, the
// fourth function of its table, asks for a piece. ViceHook changes what that function does, so there its texture swaps are all we need.
// VISE changes the table's entry, and so do two of its own plugins, which can put theirs back over it. So we go in front of whoever is
// there, and stay there. The layout of a request and the way to a queue are as ViceHook's docs/research/runtime-textures.md and
// src/textures.cpp have them (MIT).
#pragma once
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace reads {
struct Request {
    uint64_t options; void* destination; uint64_t pageOffset; uint32_t destinationSize; const void* source; uint64_t offset;
    uint32_t sourceSize, intermediateSize; uint64_t tag; const char* name;
};
constexpr uint64_t kPages = 1ull << 21, kMemory = 1ull << 22;
using Enqueue = void(__stdcall*)(void*, const Request*);
using OpenFile = HRESULT(__stdcall*)(void*, const wchar_t*, const GUID*, void**);
using MakeQueue = HRESULT(__stdcall*)(void*, const void*, const GUID*, void**);
struct Ours { uint64_t offset; uint32_t stored, size; const uint8_t* bytes; std::atomic<int>* hits; };  // bytes and hits stay where they are, a minute longer than they're in g_ours

struct Table { void** slot; std::atomic<Enqueue> next; Enqueue first; };  // of a kind of queue; first: who was there when we came
struct Line { uint64_t offset, options; uint32_t stored, size; int what; };    // what: 0 not ours, 1 answered here
inline std::atomic<const std::vector<Ours>*> g_ours{nullptr};  // by offset; never changed, only another one put in its place
inline Table g_tables[8];
inline std::atomic<int> g_count{0};  // of tables
inline std::atomic<OpenFile> g_open{nullptr};
inline std::atomic<MakeQueue> g_make{nullptr};
inline std::atomic<const void*> g_packs[8];  // the game's packs.rpf, as its queues know it
inline std::atomic<unsigned> g_opened{0}, g_queues{0}, g_seen{0}, g_ofPacks{0}, g_answered{0}, g_other{0}, g_moved{0}, g_lines{0};
inline Line g_line[12];
inline std::atomic<HMODULE> g_mover{nullptr};
inline DWORD g_inside = TLS_OUT_OF_INDEXES;
inline SRWLOCK g_lock = SRWLOCK_INIT;

template <class T> bool get(const void* at, T& v) { SIZE_T n = 0; return ReadProcessMemory(GetCurrentProcess(), at, &v, sizeof v, &n) && n == sizeof v; }
inline bool write(void** at, void* v) {
    MEMORY_BASIC_INFORMATION m; DWORD was;
    if (!VirtualQuery(at, &m, sizeof m)) return false;
    const bool code = m.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY);
    if (!VirtualProtect(at, sizeof v, code ? PAGE_EXECUTE_READWRITE : PAGE_READWRITE, &was)) return false;
    InterlockedExchangePointer(at, v);
    return VirtualProtect(at, sizeof v, was, &was) != 0;
}
inline HMODULE owner(const void* code) {
    HMODULE m = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<LPCWSTR>(code), &m);
    return m;
}
inline bool isPacks(const void* file) {
    for (const auto& p : g_packs) if (p.load(std::memory_order_relaxed) == file) return true;
    return false;
}
inline void rememberPacks(const void* file) {
    if (isPacks(file)) return;
    for (auto& p : g_packs) { const void* none = nullptr; if (p.compare_exchange_strong(none, file)) return; }
}
inline void note(const Request& r, int what) {
    const unsigned i = g_lines++;
    if (i < 12) g_line[i] = {r.offset, r.options, r.sourceSize, r.destinationSize, what};
}

inline void __stdcall enqueue(void* queue, const Request* r) {
    const int n = g_count;
    Table* t = &g_tables[0];
    void** const table = *static_cast<void***>(queue);
    for (int i = 0; i < n; ++i) if (g_tables[i].slot == table + 3) t = &g_tables[i];
    if (TlsGetValue(g_inside)) return t->first(queue, r);  // whoever came in front of us once hands it back to us: on to the game's own
    Request c;
    const Request* out = r;
    if (r && !(r->options & kMemory) && r->source) {
        ++g_seen;
        const bool packs = isPacks(r->source);
        if (packs) ++g_ofPacks;
        static const std::vector<Ours> none;
        const std::vector<Ours>* const given = g_ours;
        const std::vector<Ours>& ours = given ? *given : none;
        auto it = std::upper_bound(ours.begin(), ours.end(), r->offset, [](uint64_t at, const Ours& o) { return at < o.offset; });
        const Ours* o = it != ours.begin() && (it - 1)->offset == r->offset ? &*(it - 1) : nullptr;
        bool fits = false;  // the offset could be another file's: both sizes have to be ours too, the stored one alone or filled up
        if (o) for (uint32_t to : {1u, 16u, 256u, 512u, 4096u}) fits |= r->destinationSize == o->size && r->sourceSize == (o->stored + to - 1) / to * to;
        if (fits) {
            rememberPacks(r->source);
            c = *r;
            c.options = r->options & kPages ? (r->options & ~0x1FFull) | kMemory : kMemory;
            c.source = o->bytes, c.offset = 0, c.sourceSize = o->size, c.intermediateSize = 0;
            out = &c;
            ++g_answered, ++*o->hits, note(*r, 1);
        } else if (packs && (o || (it != ours.end() && it->offset < r->offset + r->sourceSize))) ++g_other, note(*r, 0);  // the skirt, asked for in another way
    }
    TlsSetValue(g_inside, reinterpret_cast<void*>(1));
    t->next.load()(queue, out);  // it copies the request before it's back
    TlsSetValue(g_inside, nullptr);
}

// In front of whoever is at the table's EnqueueRequest now.
inline bool front(void** table) {
    void* now = nullptr;
    if (!table || !get(table + 3, now) || !now) return false;
    if (now == reinterpret_cast<void*>(&enqueue)) return true;
    AcquireSRWLockExclusive(&g_lock);
    int i = 0;
    const int n = g_count;
    while (i < n && g_tables[i].slot != table + 3) ++i;
    bool ok = i < 8;
    if (ok) {
        g_tables[i].next = reinterpret_cast<Enqueue>(now);
        if (i == n) g_tables[i].slot = table + 3, g_tables[i].first = reinterpret_cast<Enqueue>(now), g_count = n + 1;
        else ++g_moved, g_mover = owner(now);
        ok = write(table + 3, reinterpret_cast<void*>(&enqueue));
        if (!ok && i == n) g_count = n;
    }
    ReleaseSRWLockExclusive(&g_lock);
    return ok;
}
inline void stay() { for (int i = 0; i < g_count; ++i) front(g_tables[i].slot - 3); }

inline HRESULT __stdcall openFile(void* factory, const wchar_t* path, const GUID* id, void** out) {
    const HRESULT r = g_open.load()(factory, path, id, out);
    if (r >= 0 && out && *out && path) {
        const size_t n = wcslen(path);
        if (n >= 9 && !_wcsicmp(path + n - 9, L"packs.rpf")) ++g_opened, rememberPacks(*out);
    }
    return r;
}
inline HRESULT __stdcall makeQueue(void* factory, const void* how, const GUID* id, void** out) {
    const HRESULT r = g_make.load()(factory, how, id, out);
    if (r >= 0 && out && *out) ++g_queues, front(*static_cast<void***>(*out));
    return r;
}

// The game's DStorageGetFactory, from the slot its import names.
using Factory = HRESULT(__stdcall*)(const GUID*, void**);
inline Factory factory(uint8_t* base) {
    IMAGE_DOS_HEADER dos; IMAGE_NT_HEADERS64 nt;
    if (!base || !get(base, dos) || dos.e_magic != IMAGE_DOS_SIGNATURE || !get(base + dos.e_lfanew, nt)) return nullptr;
    const DWORD size = nt.OptionalHeader.SizeOfImage;
    const auto dir = nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT], iat = nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IAT];
    char name[64];
    auto text = [&](DWORD at) { SIZE_T n = 0; memset(name, 0, sizeof name); return at && at < size && ReadProcessMemory(GetCurrentProcess(), base + at, name, sizeof name - 1, &n); };
    auto valid = [&](uint8_t* at, IMAGE_IMPORT_DESCRIPTOR& d) {
        if (!get(at, d) || !d.Name || !d.FirstThunk || d.FirstThunk >= size || (iat.VirtualAddress && (d.FirstThunk < iat.VirtualAddress || d.FirstThunk >= iat.VirtualAddress + iat.Size)) || !text(d.Name)) return false;
        const size_t n = strlen(name);
        return n > 4 && !_stricmp(name + n - 4, ".dll");
    };
    Factory make = nullptr;
    if (dir.VirtualAddress) {
        IMAGE_IMPORT_DESCRIPTOR d;
        uint8_t* at = base + dir.VirtualAddress;  // a runner may have moved this to the end of the table
        for (int i = 0; i < 4096 && valid(at - sizeof d, d); ++i) at -= sizeof d;
        for (; valid(at, d) && !make; at += sizeof d) {
            if (_stricmp(name, "XCRDAPI.dll")) continue;
            for (DWORD i = 0; i < 4096 && !make; ++i) {
                uint64_t n;
                if (!get(base + (d.OriginalFirstThunk ? d.OriginalFirstThunk : d.FirstThunk) + 8 * i, n) || !n) break;
                if (!(n >> 63) && n < size && text(DWORD(n) + 2) && !strcmp(name, "DStorageGetFactory")) get(base + d.FirstThunk + 8 * i, make);
            }
        }
    }
    if (!make && nt.FileHeader.TimeDateStamp == 0x6AF783D4 && size > 0x6793FC0) get(base + 0x6793FB8, make);  // game 1.0.2.1, when the names are gone
    return make;
}

inline bool isCode(const void* p) {
    MEMORY_BASIC_INFORMATION m;
    return p && VirtualQuery(p, &m, sizeof m) && m.State == MEM_COMMIT && !(m.Protect & PAGE_GUARD) &&
           (m.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY));
}
// Whether the game can be asked for its DirectStorage. A runner may load mods before it has filled the game's imports in: until then
// the slot has something else in it. ViceHook and VISE try it once, at the first swap, and never again.
inline bool ready(void* game) { return isCode(reinterpret_cast<const void*>(factory(static_cast<uint8_t*>(game)))); }

// What it answers with from now on. From one thread at a time.
inline void answer(std::vector<Ours> with) {
    static std::vector<std::pair<ULONGLONG, const std::vector<Ours>*>> old;  // the game may be reading by one yet
    std::sort(with.begin(), with.end(), [](const Ours& a, const Ours& b) { return a.offset < b.offset; });
    const ULONGLONG now = GetTickCount64();
    while (!old.empty() && now - old.front().first > 60000) delete old.front().second, old.erase(old.begin());
    if (const auto* was = g_ours.exchange(new std::vector<Ours>(std::move(with)))) old.emplace_back(now, was);
}

// Starts it, once, after the first answer(). "" when it's in, else what's missing. What it changes points here for good, so this file stays loaded.
inline std::string start(void* game) {
    const Factory f = factory(static_cast<uint8_t*>(game));
    if (!f || !isCode(reinterpret_cast<const void*>(f))) return "the game's DirectStorage wasn't found";
    static const GUID id = {0x62959d11, 0xd45f, 0x4884, {0xa0, 0xa3, 0xf7, 0x86, 0x2e, 0xa2, 0x43, 0xae}};
    const struct { uint64_t source; uint16_t capacity; int8_t priority; const char* name; uint64_t unknown; } how{0, 16, 0, "Shorter Skirts", 0};
    void *factory = nullptr, *queue = nullptr, *was = nullptr;
    if (f(&id, &factory) < 0 || !factory) return "DirectStorage gave no factory";
    void** t = nullptr; void** q = nullptr; void *make = nullptr, *close = nullptr, *release = nullptr;
    if (!get(factory, t) || !get(t + 10, make) || !isCode(make)) return "DirectStorage gave no factory";
    if (reinterpret_cast<MakeQueue>(make)(factory, &how, &id, &queue) < 0 || !queue) return "DirectStorage made no queue";
    if (!get(queue, q) || !get(q + 8, close) || !get(q + 2, release) || !isCode(close) || !isCode(release)) return "DirectStorage made no queue";
    HMODULE self;
    if (g_inside == TLS_OUT_OF_INDEXES) g_inside = TlsAlloc();
    if (g_inside == TLS_OUT_OF_INDEXES || !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, reinterpret_cast<LPCWSTR>(&enqueue), &self)) return "Windows said no";
    const bool in = front(q);
    reinterpret_cast<void(__stdcall*)(void*)>(close)(queue);   // close
    reinterpret_cast<ULONG(__stdcall*)(void*)>(release)(queue);  // release
    if (!in) return "the queue's table can't be changed";
    if (get(t + 10, was) && was) g_make = reinterpret_cast<MakeQueue>(was), write(t + 10, reinterpret_cast<void*>(&makeQueue));
    if (get(t + 4, was) && was) g_open = reinterpret_cast<OpenFile>(was), write(t + 4, reinterpret_cast<void*>(&openFile));
    return "";
}
}  // namespace reads
