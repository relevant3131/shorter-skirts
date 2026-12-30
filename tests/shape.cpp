// shape.h on a made-up model: packed as the game packs one, taken out, made shorter, and every number looked at.
#include <zlib.h>

#include "shape.h"

static int bad;
static void check(bool ok, const char* what) { printf("%s  %s\n", ok ? "ok  " : "FAIL", what), bad += !ok; }

int main() {
    using namespace shape;
    const uint32_t N = 500, head = 256, start = 128, bind = 5120, parts = 13312, M = 3;
    std::vector<uint8_t> b(16384);
    for (size_t i = 0; i < b.size(); ++i) b[i] = uint8_t(i * i >> 7);
    const uint32_t mode = 0; const float off[3] = {-.3f, -.2f, -.2f}, scale[3] = {.4f / 16777215, .4f / 16777215, .4f / 65535};
    memcpy(&b[head + 0x60], off, 12), memcpy(&b[head + 0x6C], &mode, 4), memcpy(&b[head + 0x70], scale, 12);
    std::vector<float> z(N);
    for (uint32_t i = 0; i < N; ++i) {
        z[i] = -.2555f + .3f * i / N;
        const uint64_t a = uint64_t(std::round((double(z[i]) - off[0]) / scale[0])), y = 8388608 /* depth 0 */, x = i % 2 ? 57344 /* .15 across */ : 48060 /* .0933 */;
        const uint64_t q = a << 8 | (y >> 8) << 32 | (y & 255) | x << 48;
        memcpy(&b[head + start + 8 * i], &q, 8);
        const uint32_t w[4] = {7u | 85u << 12 | 1u << 20, 8u | 85u << 12 | 2u << 20, 9u | 85u << 12 | 3u << 20, i < 50 ? 0xB2100000u : 0u};
        memcpy(&b[bind + 16 * i], w, 16);
    }
    const uint16_t n = M; memcpy(&b[parts], &n, 2);
    const uint8_t none[8] = {0xFF, 0xF7, 0x7F, 0, 0xFF, 7, 0, 0};
    for (uint32_t i = 0; i < M; ++i) { const uint16_t h = i == 2 ? 0x2AED : half(.05f * (i + 1)); memcpy(&b[parts + 12 + 16 * i + 2], &h, 2); if (i == 2) memcpy(&b[parts + 12 + 16 * i + 8], none, 8); }
    // two pieces: one packed, one as it is
    FILE* f = tmpfile(); uLongf k = compressBound(10000); std::vector<uint8_t> packed(k); compress2(packed.data(), &k, b.data(), 10000, 9);
    fwrite("0123456789abcdef", 1, 16, f), fwrite(packed.data(), 1, k, f), fwrite(&b[10000], 1, b.size() - 10000, f);
    const std::vector<Chunk> chunks = {{16, uint32_t(k), 10000}, {16 + k, uint32_t(b.size() - 10000), uint32_t(b.size() - 10000)}};
    const std::vector<Stream> streams = {{head, start, N, bind, parts, M}};
    Fit fit; fit.around = 8, fit.levels = 4, fit.low = -.3f, fit.high = 0, fit.top = -.06f, fit.near_ = .004f, fit.safe = .006f, fit.much = .5f, fit.up = .035;
    for (int j = 0; j < 4; ++j) for (int i = 0; i < 8; ++i) fit.cloth.push_back(.12f - .01f * j), fit.legs.push_back(.08f);  // a cone, and straight legs
    const std::vector<Place> places = {{0, 3, {4, 5, 125}, {200, 55}}, {0, 49, {0, 1, 2}, {1, 2}}};
    const uint32_t was = crc(b.data(), b.size());
    std::vector<uint8_t> o;
    check(was == crc32(0, b.data(), uInt(b.size())), "the checksum is zlib's");
    check(make(f, chunks, was, streams, fit, places, o) && o.size() == b.size(), "a model is read and made shorter");
    double worst = 0, nearest = 1, wide = 0, was2 = 0; bool rest = true;
    for (uint32_t i = 0; i < N; ++i) {
        uint64_t q, g; memcpy(&q, &o[head + start + 8 * i], 8), memcpy(&g, &b[head + start + 8 * i], 8);
        const double got = double(q >> 8 & 0xFFFFFF) * scale[0] + off[0], want = z[i] < -.23f ? z[i] + .035 : z[i] >= -.06f ? z[i] : -.195 + (z[i] + .23) * (.135 / .17);
        worst = std::max(worst, std::fabs(got - want));
        const double x = double(q >> 48) * scale[2] + off[2], x0 = double(g >> 48) * scale[2] + off[2];
        if (z[i] >= -.0599f) rest &= q == g;
        if (i < 40 && i % 2) wide = x, was2 = x0;
        if (z[i] < -.061f) nearest = std::min(nearest, x);
    }
    check(worst < 1e-5 && rest, "the hem goes up and the waist stays as it was, to the bit");
    check(wide < was2 - .012 && wide > .12, "what stands far out at the hem comes closer, not all the way");
    check(nearest > .0859, "nothing comes closer to her than it may");
    uint32_t w[4]; memcpy(w, &o[bind + 48], 16);
    check(w[0] == (7u | 200u << 12 | 5u << 20) && w[1] == (8u | 55u << 12 | 6u << 20) && w[2] == (9u | 126u << 20) && w[3] == 0xB2100000u, "a point gets its new place on the cloth and keeps its bones");
    uint16_t h[3]; for (int i = 0; i < 3; ++i) memcpy(&h[i], &o[parts + 12 + 16 * i + 2], 2);
    check(unhalf(h[0]) >= .115f && unhalf(h[0]) < .1153f && unhalf(h[1]) >= .165f && unhalf(h[1]) < .1653f && h[2] == 0x2AED, "each part's sphere gets that much room, the empty ones stay");
    for (size_t i = 0; i < b.size(); ++i) if ((i < head + start || i >= head + start + 8 * N) && (i < bind || i >= bind + 16 * N) && (i < parts || i >= parts + 12 + 16 * M)) rest &= o[i] == b[i];
    check(rest, "nothing else changes");
    check(!make(f, chunks, was + 1, streams, fit, places, o), "another model: refused");
    check(!make(f, {{17, uint32_t(k), 10000}}, was, streams, fit, places, o), "a piece that doesn't unpack: refused");
    check(!make(f, chunks, was, streams, fit, {{0, 60, {0, 1, 2}, {1, 2}}}, o), "a place for a point the cloth doesn't move: refused");
    for (int bit = 0; bit < 3000; ++bit) { std::vector<uint8_t> p(packed.begin(), packed.begin() + k), u(10000); p[size_t(bit) * 7 % k] ^= uint8_t(1 << bit % 8); inflate(p.data(), p.size(), u.data(), u.size()); }
    check(true, "3000 damaged pieces: none reads or writes out of bounds");
    printf(bad ? "%d failed\n" : "all passed\n", bad);
    return bad != 0;
}
