"""The skirt's new lengths -> skirts/Pleated Mini/shape.bin: where the game keeps the skirt's points, how far each length takes them up, and, for
each point the cloth moves, the place on the cloth that goes with its new height. No data of the game is in it.

    python tools/make_shape.py FOLDER [out folder for the new models, to look at]

FOLDER holds the skirt as vicerpf takes it out of your own game: loose/*.zdd, entries.tsv and cloth_points.tsv. Only needed again
when a game update moves things.
"""
import json
import pathlib
import struct
import sys
import zlib

import numpy as np

from zdd import Zdd

ROOT = pathlib.Path(__file__).resolve().parent.parent
MODEL = "skirtpencil_fr1_008_slim_mw_high_"
PARTS = ["full+hi", "full", "full+lo", "alt_00+hi", "alt_00", "alt_00+lo"]
LENGTHS = [0] + [n / 2 for n in range(1, 21)]  # 0.5 to 10 cm; the bottom shows from about 5 on, and from 9 the skirt covers nothing below
CLOTH = "144a"  # the skirt's cloth file starts with this


TOP = -0.060            # above this nothing moves
NA, NY, Y0, Y1 = 90, 48, -0.30, -0.04   # the table: directions, heights, and the heights' range
NEAR = 0.004            # what is closer to the cloth than this stays where it is: the inner folds
SAFE = 0.006
HUG = 0.72              # how much of the rest goes at the hem, when "hug" is 1


def curve(up):
    """The hem band goes up as it is; between it and the hips the skirt is squeezed; above that nothing moves."""
    return [(-0.2555, -0.2555 + up), (-0.2300, -0.2300 + up), (TOP, TOP)]


def bent(y, k):
    a, b = zip(*k)
    return np.where(y < a[0], y + b[0] - a[0], np.where(y > a[-1], y, np.interp(y, a, b)))


def table(C, T, fill=True):
    """How far out a mesh is, by direction and height: a smooth table of our own, made by looking outwards from the middle.
    Used for the moving cloth, and with fill off for her legs (0 where there is nothing in that direction)."""
    R = np.full((NY, NA), np.nan)
    A, B, E = (C[T[:, i]] for i in range(3))
    for j, y in enumerate(np.linspace(Y0, Y1, NY)):
        for i in range(NA):
            t = 2 * np.pi * i / NA
            d, o = np.array([np.sin(t), 0, np.cos(t)]), np.array([0, y, 0])
            e1, e2 = B - A, E - A
            h = np.cross(d, e2)
            det = (e1 * h).sum(1)
            ok = np.abs(det) > 1e-12
            f = np.where(ok, 1 / np.where(ok, det, 1), 0)
            u = f * ((o - A) * h).sum(1)
            q = np.cross(o - A, e1)
            v, r = f * (q @ d), f * (e2 * q).sum(1)
            hit = ok & (u > -1e-6) & (v > -1e-6) & (u + v < 1 + 1e-6) & (r > 0.02)
            if hit.any():
                R[j, i] = r[hit].max()
    if not fill:
        return np.nan_to_num(R).astype("<f4").astype(float)
    for i in range(NA):  # above and below the cloth: as at its edge
        k = np.where(~np.isnan(R[:, i]))[0]
        R[:, i] = np.interp(np.arange(NY), k, R[k, i]) if len(k) else np.nan
    assert not np.isnan(R).any()
    for _ in range(3):
        R = (np.roll(R, 1, 1) + 2 * R + np.roll(R, -1, 1)) / 4
        R[1:-1] = (R[:-2] + 2 * R[1:-1] + R[2:]) / 4
    return R.astype("<f4").astype(float)


def out(R, a, y):
    i, j = (a / (2 * np.pi) % 1) * NA, np.clip((y - Y0) / (Y1 - Y0), 0, 1) * (NY - 1)
    i0, j0 = np.floor(i).astype(int) % NA, np.minimum(np.floor(j).astype(int), NY - 2)
    fi, fj, i1 = i - np.floor(i), j - j0, (i0 + 1) % NA
    return (R[j0, i0] * (1 - fi) + R[j0, i1] * fi) * (1 - fj) + (R[j0 + 1, i0] * (1 - fi) + R[j0 + 1, i1] * fi) * fj


def fit(p, R, B, up, hug):
    """New places for points (x, depth, height in the file's axes): up by the curve, along the cloth's own slope instead of straight up,
    and closer to it the lower they are. The pleats stay, less deep; what is on the cloth already stays on it.
    Nothing ends up closer to her legs than it was, or than SAFE where it was farther."""
    x, z, y = p[:, 0], -p[:, 1], p[:, 2]
    y2 = bent(y, curve(up))
    r, a = np.hypot(x, z), np.arctan2(x, z)
    here = out(R, a, y)
    w = np.clip((TOP - y) / 0.14, 0, 1)
    w = w * w * (3 - 2 * w)
    r2 = r + out(R, a, y2) - here - hug * HUG * w * np.maximum(r - here - NEAR, 0)
    b, b2 = out(B, a, y), out(B, a, y2)
    r2 = np.where((b > 0) & (b2 > 0) & (r > b - 0.01), np.maximum(r2, b2 + np.minimum(r - b, SAFE)), r2)
    k = np.where(y < TOP, r2 / r, 1)
    return np.stack([x * k, -z * k, y2], 1)


def yup(p):
    return np.stack([p[:, 0], p[:, 2], -p[:, 1]], 1)


def project(P, C, T):
    """For each point the cloth triangle it lies over, or nearest to: its number and the three weights."""
    A, B, E = (C[T[:, i]] for i in range(3))
    n = np.cross(B - A, E - A)
    ll = (n * n).sum(1)
    best, out, W = np.full(len(P), 1e9), np.zeros(len(P), int), np.zeros((len(P), 3))
    for i in range(len(T)):
        w = P - A[i]
        c, b = np.cross(B[i] - A[i], w) @ n[i] / ll[i], np.cross(w, E[i] - A[i]) @ n[i] / ll[i]
        s = np.clip(np.stack([1 - c - b, b, c], 1), 0, None)
        s /= s.sum(1, keepdims=True)
        d = np.linalg.norm(P - s @ C[T[i]], axis=1)
        m = d < best - 1e-7
        best[m], out[m], W[m] = d[m], i, s[m]
    return out, W


def of255(W):
    q = np.floor(W * 255).astype(int)
    left, by = 255 - q.sum(1), np.argsort(-(W * 255 - q), axis=1)
    for i in np.where(left > 0)[0]:
        q[i, by[i, : left[i]]] += 1
    return q


def legs(src):
    """Her legs as the skirt's own model stands around them, from the glb the reader made."""
    d = (src / "glb" / "feet_fr1_000_full+hi.glb").read_bytes()
    n = struct.unpack_from("<I", d, 12)[0]
    j, b = json.loads(d[20 : 20 + n]), d[28 + n :]

    def acc(i):
        a = j["accessors"][i]
        v, c = j["bufferViews"][a["bufferView"]], {"SCALAR": 1, "VEC3": 3}[a["type"]]
        t = {5126: "<f4", 5123: "<u2", 5125: "<u4"}[a["componentType"]]
        o, w = v.get("byteOffset", 0) + a.get("byteOffset", 0), np.dtype(t).itemsize * c
        s = v.get("byteStride") or w
        return np.stack([np.frombuffer(b, t, a["count"], o + k * np.dtype(t).itemsize) if s == w and c == 1 else np.ndarray((a["count"],), t, b, o + k * np.dtype(t).itemsize, (s,)) for k in range(c)], 1)

    V, F, at = [], [], 0
    for m in j["meshes"]:
        for q in m["primitives"]:
            v = acc(q["attributes"]["POSITION"]).astype(float)
            F.append(acc(q["indices"])[:, 0].reshape(-1, 3).astype(int) + at)
            V.append(v)
            at += len(v)
    V, F = np.concatenate(V), np.concatenate(F)
    return V, F[V[F][:, :, 1].min(1) > -0.36]


def words(z, g):
    o, size, _ = z.slot(g[6], 20)
    return (g[5] + o, np.frombuffer(z.d, "<u4", 4 * z.count(g), g[5] + o).reshape(-1, 4).copy()) if size == 16 else (0, None)


def main():
    src = pathlib.Path(sys.argv[1])
    rows = [r.split("\t") for r in (src / "cloth_points.tsv").read_text().split("\n")[1:]]
    C = np.array([[float(x) for x in r[3:6]] for r in rows if r[0].startswith(CLOTH) and r[1] == "cloth"])
    entries = [r.split("\t") for r in (src / "entries.tsv").read_text().split("\n")]
    head, entries = entries[0], {r[0]: r for r in entries[1:]}
    zs = {p: Zdd((src / "loose" / f"{MODEL}{p}.zdd").read_bytes()) for p in PARTS}
    T = {}
    for z in zs.values():
        for g in z.geos:
            J = words(z, g)[1]
            if J is not None:
                for t in ((J[(J[:, 3] >> 12) > 0][:, :3] >> 20).astype(int) - 1).tolist():
                    if len(set(t)) == 3:
                        T.setdefault(tuple(sorted(t)), t)
    T = np.array(list(T.values()))
    R = table(C, T)
    L, F = legs(src)
    B = table(L, F, False)
    out_ = struct.pack("<4s4I6f", b"SVS2", len(LENGTHS), len(PARTS), NA, NY, Y0, Y1, TOP, NEAR, SAFE, HUG) + R.astype("<f4").tobytes() + B.astype("<f4").tobytes()
    for up in LENGTHS:
        out_ += struct.pack("<f", up)
    for p in PARTS:
        z, e = zs[p], entries[MODEL + p]
        sizes, stored = ([int(x) for x in e[head.index(n)].split(",")] for n in ("chunk_unpacked_sizes", "chunk_stored_sizes"))
        at, chunks = int(e[head.index("offset_in_packs.rpf")]) + 16, []
        for a, b in zip(stored, sizes):
            chunks.append((at, a, b))
            at += -(-a // 16) * 16
        assert chunks[0][2] == z.virt and sum(c[2] for c in chunks[1:]) == z.phys
        out_ += struct.pack("<16sI", p.encode(), len(chunks) - 1) + b"".join(struct.pack("<QII", *c) for c in chunks[1:])
        out_ += struct.pack("<II", zlib.crc32(z.d[z.virt :]), len(z.geos))
        for g in z.geos:
            m = z.p(z.p(g[3] + 0x40))
            parts, n = z.p(m + 0x18), z.u(z.p(g[3] + 0x40) + 8, "<H")
            assert z.u(parts, "<H") == n
            bind = words(z, g)[0]
            out_ += struct.pack("<6I", g[5] - z.virt, z.slot(g[6], 0)[0], z.count(g), bind and bind - z.virt, parts - z.virt, n)
        for up in LENGTHS:
            places = b""
            w = Zdd(z.bytes())
            for i, g in enumerate(z.geos):
                a = z.positions(g)
                b = fit(a, R, B, up / 100, 1.0)
                w.put(g, b)
                o, J = words(z, g)
                if J is None or not up:
                    continue
                v = np.where(((J[:, 3] >> 12) > 0) & (np.abs(b[:, 2] - a[:, 2]) > 2e-5))[0]
                if not len(v):
                    continue
                t, W = project(yup(b)[v], C, T)
                on, q = T[t], of255(W)
                for n in range(3):
                    J[v, n] = (J[v, n] & 0xFFF) | (on[:, n] + 1).astype("<u4") << 20 | q[:, n].astype("<u4") << 12
                w.d[o : o + 16 * len(J)] = J.astype("<u4").tobytes()
                places += b"".join(struct.pack("<BH5B", i, x, *on[y], q[y, 0], q[y, 1]) for y, x in enumerate(v))
            out_ += struct.pack("<I", len(places) // 8) + places
            print(f"{p}: {up} cm, hem at {min(w.positions(g)[:, 2].min() for g in w.geos):.4f}, {len(places) // 8} places on the cloth")
            if len(sys.argv) > 2:
                pathlib.Path(sys.argv[2], f"{up}_{p}.zdd").write_bytes(w.bytes())
    (ROOT / "skirts" / "Pleated Mini" / "shape.bin").write_bytes(out_)
    print(len(out_), "bytes")


if __name__ == "__main__":
    main()
