#!/usr/bin/env python3
"""A block ground's glb made watertight for Nanite: every T-junction of its quads given a vertex (10 Dec 2026, the map
refresh, Lanternwick Vale; Docs/UE59/MAP_REFRESH.md, "The far gaps").

    Tools/.venv/Scripts/python.exe Tools/redesign/glb_conform.py <src.glb> [<dst.glb>]      (no dst: in place)
    Tools/.venv/Scripts/python.exe Tools/redesign/glb_conform.py --folder <dir> [--prefix SM_ValleyRD_Ground_]

WHY. The kit's ground (lookmine_plan.terrain, and the old plans' valley_plan.mesh_chunk alike) is a SOUP of quads: each
level's top is cut into the fewest rectangles and every riser is its own quad, so along almost every edge the
neighbours' corners fall in the middle of it (T-junctions) and next to no edge is shared by two faces. Nanite reads a
mesh by its positions: an edge nobody shares is an open border, and when it simplifies it may slide a quad's corners
along its own borders until the quad is gone. Whatever coarse level is on the screen (far off, or while the pages
stream in) is then torn: long thin gaps along the treads of every stepped slope through which one sees the fog
(Lanternwick Vale from 700 m and more: blue streaks over every hillside; black with ShowFlag.Fog 0; gone with
r.Nanite 0; there with any material, with the shadows off, with every attribute made continuous, and whichever way
the mesh was imported; r.Nanite.MaxPixelsPerEdge 12 shows it on every stepped ground, the old Vale's too).

WHAT. Every vertex of any quad that lies inside another quad's edge is added to that edge, and that quad is drawn as
a fan round a new middle vertex. Then every edge is shared, corner to corner: the ground is one closed sheet of
positions and Nanite's simplification keeps it closed. Nothing moves: the faces, their attributes (a new vertex takes
its edge's own, lerped) and the collision's surface are what they were; only the triangles are more.
All the primitives of the file are taken together (the ground and the plain faces behind the rock).
Positions are on the plans' grid: x and y in half metres, heights in sixteenths of a metre.
"""
import json
import os
import struct
import sys
import time

import numpy as np

XY, Z = 2.0, 16.0                                    # (grid units a metre)
ATTRS = (("POSITION", 3), ("NORMAL", 3), ("TEXCOORD_0", 2), ("TEXCOORD_1", 2), ("TEXCOORD_2", 2), ("COLOR_0", 4))


def load(path):
    data = open(path, "rb").read()
    magic, version, length = struct.unpack_from("<III", data, 0)
    assert magic == 0x46546C67, "not a glb"
    off, chunks = 12, []
    while off < length:
        clen, ctype = struct.unpack_from("<II", data, off)
        chunks.append(data[off + 8:off + 8 + clen])
        off += 8 + clen
    return json.loads(chunks[0].decode("utf-8")), chunks[1]


def get(js, binc, idx, comps, dtype="<f4"):
    acc = js["accessors"][idx]
    bv = js["bufferViews"][acc["bufferView"]]
    o = bv.get("byteOffset", 0) + acc.get("byteOffset", 0)
    return np.frombuffer(binc, dtype, acc["count"] * comps, o).reshape(-1, comps).astype(np.float64 if dtype == "<f4" else np.int64)


def conform(src, dst=None):
    js, binc = load(src)
    prims = []
    for prim in js["meshes"][0]["primitives"]:
        a = {k: get(js, binc, prim["attributes"][k], c) for k, c in ATTRS}
        n = len(a["POSITION"]) // 4
        assert len(a["POSITION"]) == 4 * n, "not four vertices a quad"
        prims.append((prim["material"], a, n))
    # ---- the grid's keys of every corner (the plan's metres: glb is (x, z, -y))
    allp = np.concatenate([a["POSITION"] for (_, a, _) in prims])
    g = np.stack([np.round(allp[:, 0] * XY), np.round(-allp[:, 2] * XY), np.round(allp[:, 1] * Z)], axis=1).astype(np.int64)
    lo = g.min(axis=0)
    span = g.max(axis=0) - lo + 1
    key = lambda q: ((q[..., 0] - lo[0]) * span[1] + (q[..., 1] - lo[1])) * span[2] + (q[..., 2] - lo[2])
    have = np.unique(key(g))
    out_prims, base, n_t, n_fan, tris_in, tris_out = [], 0, 0, 0, 0, 0
    for (mat, a, n) in prims:
        G = g[base:base + 4 * n].reshape(n, 4, 3)
        base += 4 * n
        nxt = np.roll(G, -1, axis=1)
        d = nxt - G                                              # (n, 4, 3): each edge runs along one axis
        length = np.abs(d).sum(axis=2)                           # (grid units)
        assert (np.count_nonzero(d, axis=2) <= 1).all(), "an edge that is not along an axis"
        step = np.sign(d)
        # ---- every grid point inside every edge, asked for in the set of corners
        qi, ei = np.nonzero(length > 1)
        cnt = length[qi, ei] - 1
        tot = int(cnt.sum())
        rep_q, rep_e = np.repeat(qi, cnt), np.repeat(ei, cnt)
        k = np.arange(tot) - np.repeat(np.cumsum(cnt) - cnt, cnt) + 1          # (1 .. length - 1 along its edge)
        pts = G[rep_q, rep_e] + step[rep_q, rep_e] * k[:, None]
        hit = np.isin(key(pts), have)
        rep_q, rep_e, k = rep_q[hit], rep_e[hit], k[hit]
        t = k / length[rep_q, rep_e]
        n_t += int(hit.sum())
        # ---- the new vertices: an edge's own attributes, lerped; a fan's middle: its quad's mean
        A = {name: v.reshape(n, 4, -1) for name, v in a.items()}
        new = {name: [v.reshape(4 * n, -1)] for name, v in A.items()}
        e0, e1 = rep_e, (rep_e + 1) % 4
        for name, v in A.items():
            new[name].append(v[rep_q, e0] * (1.0 - t[:, None]) + v[rep_q, e1] * t[:, None])
        fans = np.unique(rep_q)
        for name, v in A.items():
            new[name].append(v[fans].mean(axis=1))
        n_fan += len(fans)
        # ---- the triangles
        idx = [(np.setdiff1d(np.arange(n), fans)[:, None] * 4 + np.array([0, 1, 2, 0, 2, 3])).reshape(-1)]
        order = np.lexsort((k, rep_e, rep_q))                    # (by quad, then edge, then along it)
        rq, re_ = rep_q[order], rep_e[order]
        tv = 4 * n + order                                       # (the T vertices' indices, in that order)
        starts = np.searchsorted(rq, fans)
        ends = np.append(starts[1:], len(rq))
        centre0 = 4 * n + len(rep_q)
        fan_tris = []
        for fi, (q, s, e) in enumerate(zip(fans.tolist(), starts.tolist(), ends.tolist())):
            ring = []
            es = re_[s:e]
            for edge in range(4):
                ring.append(4 * q + edge)
                m = es == edge
                if m.any():
                    ring.extend(tv[s:e][m].tolist())
            c = centre0 + fi
            for i in range(len(ring)):
                fan_tris.append((c, ring[i], ring[(i + 1) % len(ring)]))
        if fan_tris:
            idx.append(np.array(fan_tris, np.int64).reshape(-1))
        idx = np.concatenate(idx)
        tris_in += 2 * n
        tris_out += len(idx) // 3
        out_prims.append((mat, {name: np.concatenate(v) for name, v in new.items()}, idx))
    write(dst or src, js, out_prims)
    return dict(quads=tris_in // 2, t_junctions=n_t, fans=n_fan, triangles=(tris_in, tris_out))


def write(path, js, prims):
    blob = bytearray()
    views, accessors, primitives = [], [], []

    def push(arr, target):
        while len(blob) % 4:
            blob.append(0)
        views.append(dict(buffer=0, byteOffset=len(blob), byteLength=arr.nbytes, target=target))
        blob.extend(arr.tobytes())
        return len(views) - 1

    def accessor(arr, kind, comp, target, minmax=False):
        a = dict(bufferView=push(arr, target), componentType=comp, count=int(arr.shape[0]), type=kind)
        if minmax:
            a["min"], a["max"] = [float(v) for v in arr.min(axis=0)], [float(v) for v in arr.max(axis=0)]
        accessors.append(a)
        return len(accessors) - 1

    kinds = {2: "VEC2", 3: "VEC3", 4: "VEC4"}
    for (mat, a, idx) in prims:
        attrs = {name: accessor(a[name].astype("<f4"), kinds[c], 5126, 34962, name == "POSITION") for name, c in ATTRS}
        primitives.append(dict(attributes=attrs, indices=accessor(idx.astype("<u4"), "SCALAR", 5125, 34963), material=mat, mode=4))
    while len(blob) % 4:
        blob.append(0)
    doc = dict(js)
    doc["meshes"] = [dict(js["meshes"][0], primitives=primitives)]
    doc["accessors"], doc["bufferViews"], doc["buffers"] = accessors, views, [dict(byteLength=len(blob))]
    jb = json.dumps(doc, separators=(",", ":")).encode("utf-8")
    jb += b" " * ((4 - len(jb) % 4) % 4)
    with open(path, "wb") as f:
        f.write(struct.pack("<III", 0x46546C67, 2, 12 + 8 + len(jb) + 8 + len(blob)))
        f.write(struct.pack("<II", len(jb), 0x4E4F534A) + jb)
        f.write(struct.pack("<II", len(blob), 0x004E4942) + bytes(blob))


def main(argv):
    if "--folder" in argv:
        folder = argv[argv.index("--folder") + 1]
        prefix = argv[argv.index("--prefix") + 1] if "--prefix" in argv else ""
        t0, tot = time.time(), [0, 0, 0]
        for name in sorted(os.listdir(folder)):
            if name.endswith(".glb") and name.startswith(prefix) and not name.endswith("_Col.glb"):
                r = conform(os.path.join(folder, name))
                tot = [tot[0] + r["t_junctions"], tot[1] + r["triangles"][0], tot[2] + r["triangles"][1]]
                print("  %s: %d T-junctions, %d -> %d triangles" % (name, r["t_junctions"], r["triangles"][0], r["triangles"][1]), flush=True)
        print("conformed: %d T-junctions, %d -> %d triangles; %.0f s" % (tot[0], tot[1], tot[2], time.time() - t0))
        return 0
    if not argv:
        print(__doc__)
        return 1
    r = conform(argv[0], argv[1] if len(argv) > 1 else None)
    print("%s: %s" % (argv[1] if len(argv) > 1 else argv[0], r))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
