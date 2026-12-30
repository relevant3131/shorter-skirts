// A garment's own shape, tweaked as the game loads it: the model's vertex block is read from the player's own packs.rpf, its points
// go up and closer to her (Fit), and ViceHook hands the result to the game in place of the file's bytes. Nothing of the game ships.
// The points its cloth moves name their place on the cloth, so those get the place that goes with the new height (skirts/Pleated Mini/shape.bin).
// Layout: vicerpf docs/FORMAT.md, "Models" and "Storage forms" (MIT). The places on the cloth are our own reading.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace shape {
struct Chunk { uint64_t offset; uint32_t stored, size; };             // one piece of a model's vertex block, zlib or as it is
struct Stream { uint32_t head, start, count, bind, parts, nparts; };  // vertex data in that block: its header, its positions, how many;
                                                                      // where the bones and places on the cloth are (0: none); its meshlets
struct Place { uint8_t stream; uint16_t point; uint8_t on[3], weight[2]; };  // a point's three cloth points and their weights of 255

// How the points move. Below `top` they go up by `up`, the hem band as it is and the rest squeezed; sideways they follow the slope of the
// moving cloth, and the lower they are the closer they come to it, which leaves the pleats but takes the flare out. Never closer to her
// legs than they were, or than `safe` where they were farther. The two tables say how far out the cloth and her legs are, by direction
// (`around` of them) and height (`levels`, from `low` to `high`); 0 where there is nothing. tools/make_shape.py has the same rule.
struct Fit {
    uint32_t around = 0, levels = 0; float low = 0, high = 0, top = 0, near_ = 0, safe = 0, much = 0;
    std::vector<float> cloth, legs;
    double up = 0, hug = 1;
    double out(const std::vector<float>& t, double a, double y) const {
        double w = a / (2 * 3.14159265358979323846); w -= std::floor(w); w *= around;
        double h = (y - low) / (double(high) - low); h = (h < 0 ? 0 : h > 1 ? 1 : h) * (levels - 1);
        const uint32_t i = uint32_t(w) % around, k = (i + 1) % around, j = uint32_t(h) > levels - 2 ? levels - 2 : uint32_t(h);
        const double fi = w - std::floor(w), fj = h - j;
        return (t[j * around + i] * (1 - fi) + t[j * around + k] * fi) * (1 - fj) + (t[(j + 1) * around + i] * (1 - fi) + t[(j + 1) * around + k] * fi) * fj;
    }
    double raised(double y) const {
        const double hem = -.2300;  // the band below this isn't squeezed
        return y <= hem ? y + up : y >= top ? y : hem + up + (y - hem) * (top - hem - up) / (top - hem);
    }
    void move(double p[3]) const {  // across, depth, height, in metres
        const double x = p[0], z = -p[1], y = p[2];
        if (y >= top) return;
        const double y2 = raised(y), r = std::hypot(x, z), a = std::atan2(x, z), here = out(cloth, a, y);
        double w = (top - y) / 0.14; w = w > 1 ? 1 : w; w = w * w * (3 - 2 * w);
        const double over = r - here - near_;
        double to = r + out(cloth, a, y2) - here - hug * much * w * (over > 0 ? over : 0);
        const double b = out(legs, a, y), b2 = out(legs, a, y2);
        if (b > 0 && b2 > 0 && r > b - .01) to = std::fmax(to, b2 + std::fmin(r - b, double(safe)));
        p[0] = x * to / r, p[1] = -z * to / r, p[2] = y2;
    }
};

// raw deflate behind a two-byte zlib header
inline bool inflate(const uint8_t* in, size_t n, uint8_t* out, size_t size) {
    static const uint16_t lb[] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258}, le[] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
    static const uint16_t db[] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577}, de[] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
    if (n < 6 || (in[0] & 15) != 8 || (in[0] * 256 + in[1]) % 31 || (in[1] & 32)) return false;
    size_t at = 2, o = 0; uint32_t hold = 0; int have = 0; bool bad = false;
    auto bits = [&](int k) -> uint32_t { while (have < k) { if (at >= n) { bad = true; return 0; } hold |= uint32_t(in[at++]) << have; have += 8; } const uint32_t v = hold & ((1u << k) - 1); hold >>= k; have -= k; return v; };
    struct Codes { uint16_t count[16], symbol[288]; };
    auto make = [](Codes& c, const uint8_t* len, int m) { memset(c.count, 0, sizeof c.count); for (int i = 0; i < m; ++i) ++c.count[len[i]]; uint16_t at2[16] = {}; for (int i = 1; i < 15; ++i) at2[i + 1] = uint16_t(at2[i] + c.count[i]); for (int i = 0; i < m; ++i) if (len[i]) c.symbol[at2[len[i]]++] = uint16_t(i); c.count[0] = 0; };
    auto next = [&](const Codes& c) -> int { int code = 0, first = 0, index = 0; for (int l = 1; l < 16; ++l) { code |= int(bits(1)); if (bad) return -1; const int k = c.count[l]; if (code - k < first) return c.symbol[index + code - first]; index += k; first = (first + k) << 1; code <<= 1; } return -1; };
    for (bool last = false; !last;) {
        last = bits(1); const uint32_t type = bits(2); Codes lit, dist; uint8_t len[320];
        if (bad || type == 3) return false;
        if (type == 0) {
            hold = 0; have = 0; if (at + 4 > n) return false;
            const size_t k = in[at] | in[at + 1] << 8; if (k != size_t(~(in[at + 2] | in[at + 3] << 8) & 0xFFFF)) return false;
            at += 4; if (at + k > n || o + k > size) return false; memcpy(out + o, in + at, k); at += k; o += k; continue;
        }
        if (type == 1) { for (int i = 0; i < 288; ++i) len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8; make(lit, len, 288); for (int i = 0; i < 30; ++i) len[i] = 5; make(dist, len, 30); }
        else {
            static const uint8_t order[] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15}; const int nl = int(bits(5)) + 257, nd = int(bits(5)) + 1, nc = int(bits(4)) + 4; uint8_t cl[19] = {};
            for (int i = 0; i < nc; ++i) cl[order[i]] = uint8_t(bits(3));
            Codes c; make(c, cl, 19); if (bad || nl > 286 || nd > 30) return false;
            for (int i = 0; i < nl + nd;) { const int s = next(c); if (s < 0) return false; if (s < 16) { len[i++] = uint8_t(s); continue; } if (s == 16 && !i) return false; const uint8_t v = s == 16 ? len[i - 1] : 0; int k = s == 16 ? 3 + int(bits(2)) : s == 17 ? 3 + int(bits(3)) : 11 + int(bits(7)); if (i + k > nl + nd) return false; while (k--) len[i++] = v; }
            make(lit, len, nl); make(dist, len + nl, nd);
        }
        for (;;) {
            int s = next(lit); if (s < 0 || bad) return false; if (s == 256) break;
            if (s < 256) { if (o >= size) return false; out[o++] = uint8_t(s); continue; }
            s -= 257; if (s > 28) return false; size_t k = lb[s] + bits(le[s]); const int d = next(dist); if (d < 0 || d > 29) return false; const size_t back = db[d] + bits(de[d]); if (bad || back > o || o + k > size) return false; for (; k; --k, ++o) out[o] = out[o - back];
        }
    }
    return o == size;
}

// The points of one stream. False, and nothing changed, when it isn't laid out as this mod knows it.
inline bool bend(std::vector<uint8_t>& b, const Stream& s, const Fit& fit, bool write) {
    if (uint64_t(s.head) + s.start + 8ull * s.count > b.size() || s.start < 0x80) return false;
    uint32_t mode; float off[3], scale[3];
    memcpy(&mode, &b[s.head + 0x6C], 4); memcpy(off, &b[s.head + 0x60], 12); memcpy(scale, &b[s.head + 0x70], 12);
    if (mode > 2) return false;
    static const int axes[3][3] = {{2, 1, 0}, {2, 0, 1}, {0, 1, 2}}; static const double top[3] = {16777215, 16777215, 65535};
    for (int i = 0; i < 3; ++i) if (!(scale[i] > 0) || !std::isfinite(off[i])) return false;
    for (uint32_t i = 0; i < s.count; ++i) {
        uint64_t q; memcpy(&q, &b[s.head + s.start + 8ull * i], 8);
        const double f[3] = {double(q >> 8 & 0xFFFFFF), double((q >> 32 & 0xFFFF) << 8 | (q & 255)), double(q >> 48)};
        double p[3]; for (int k = 0; k < 3; ++k) p[axes[mode][k]] = f[k] * scale[k] + off[k];
        if (p[2] >= fit.top) continue;
        fit.move(p);
        uint64_t n[3];
        for (int k = 0; k < 3; ++k) {
            const double v = std::round((p[axes[mode][k]] - off[k]) / scale[k]);
            if (!(v * scale[k] >= -.008 && (v - top[k]) * scale[k] <= .008)) return false;  // more than a little outside its box
            n[k] = uint64_t(v < 0 ? 0 : v > top[k] ? top[k] : v);
        }
        q = n[0] << 8 | (n[1] >> 8) << 32 | (n[1] & 255) | n[2] << 48;
        if (write) memcpy(&b[s.head + s.start + 8ull * i], &q, 8);
    }
    return true;
}

inline uint32_t crc(const uint8_t* p, size_t n) {
    uint32_t c = ~0u;
    for (; n; --n) { c ^= *p++; for (int k = 0; k < 8; ++k) c = c >> 1 ^ (c & 1 ? 0xEDB88320u : 0); }
    return ~c;
}

// Three words a point: the bone in the low 12 bits, then the weight and the cloth point's number from 1. Only points that had one.
inline bool rebind(std::vector<uint8_t>& b, const std::vector<Stream>& streams, const std::vector<Place>& places) {
    for (const Place& p : places) {
        if (p.stream >= streams.size()) return false;
        const Stream& s = streams[p.stream];
        const uint64_t at = uint64_t(s.bind) + 16ull * p.point;
        if (!s.bind || p.point >= s.count || at + 16 > b.size() || p.weight[0] + p.weight[1] > 255) return false;
        const uint32_t w[3] = {p.weight[0], p.weight[1], 255u - p.weight[0] - p.weight[1]};
        uint32_t q[4]; memcpy(q, &b[at], 16);
        if (q[3] >> 12 != 0xB2100) return false;
        for (int k = 0; k < 3; ++k) q[k] = (q[k] & 0xFFF) | w[k] << 12 | (p.on[k] + 1u) << 20;
        memcpy(&b[at], q, 16);
    }
    return true;
}

inline uint16_t half(float v) {  // rounded up, for sizes between 2^-14 and 65,504
    int e; const float m = std::frexp(v, &e); uint32_t f = uint32_t(std::ceil((m * 2 - 1) * 1024)); e += 14;
    if (f == 1024) f = 0, ++e;
    return uint16_t(e << 10 | f);
}
inline float unhalf(uint16_t h) { return std::ldexp(1 + (h & 1023) / 1024.f, (h >> 10 & 31) - 15); }

// Each meshlet's sphere, by which the game skips what is out of sight, gets room for the way its points went.
inline bool widen(std::vector<uint8_t>& b, const Stream& s, float by) {
    if (uint64_t(s.parts) + 12 + 16ull * s.nparts > b.size()) return false;
    uint16_t n; memcpy(&n, &b[s.parts], 2); if (n != s.nparts) return false;
    static const uint8_t none[8] = {0xFF, 0xF7, 0x7F, 0, 0xFF, 7, 0, 0};
    for (uint32_t i = 0; i < s.nparts; ++i) {
        uint8_t* r = &b[s.parts + 12 + 16 * i]; uint16_t h; memcpy(&h, r + 2, 2);
        if (!memcmp(r + 8, none, 8) || h < 0x0400 || h >= 0x7C00) continue;
        h = half(unhalf(h) + by); memcpy(r + 2, &h, 2);
    }
    return true;
}

// The whole vertex block in its new shape, or nothing. `was` is the checksum of the game's own.
inline bool make(FILE* rpf, const std::vector<Chunk>& chunks, uint32_t was, const std::vector<Stream>& streams, const Fit& fit,
                 const std::vector<Place>& places, std::vector<uint8_t>& out) {
    out.clear();
    for (const Chunk& c : chunks) {
        std::vector<uint8_t> in(c.stored); const size_t at = out.size(); out.resize(at + c.size);
#ifdef _WIN32
        if (_fseeki64(rpf, int64_t(c.offset), SEEK_SET)) return false;
#else
        if (fseeko(rpf, off_t(c.offset), SEEK_SET)) return false;
#endif
        if (fread(in.data(), 1, in.size(), rpf) != in.size()) return false;
        if (c.stored == c.size) memcpy(&out[at], in.data(), c.size);
        else if (!inflate(in.data(), in.size(), &out[at], c.size)) return false;
    }
    if (crc(out.data(), out.size()) != was) return false;
    for (bool write : {false, true}) for (const Stream& s : streams) if (!bend(out, s, fit, write)) return false;
    for (const Stream& s : streams) if (!widen(out, s, float(fit.up) + .03f)) return false;
    return rebind(out, streams, places);
}
}  // namespace shape
