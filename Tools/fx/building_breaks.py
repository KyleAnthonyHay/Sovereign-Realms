#!/usr/bin/env python3
"""building_breaks: cuts every building's mesh into its few detachable sections (walls, roof halves, tower stages),
the pieces that fall when the building is destroyed (UVLDestruction, VLDestruction.*).

    Tools/.venv/Scripts/python.exe -I Tools/fx/building_breaks.py [--root <checkout>] [--src <checkout>] [NAME ...] [--preview]

Reads   <src>/SourceArt/Meshes/<name>.gltf, else <src>/Saved/CleanBuild/SourceArt/Meshes/<name>.gltf (the generators'
        output: Tools/blender/assets/*.py, or render_clean.py which builds the missing ones into Saved/CleanBuild).
        --src: the checkout that has them, if it is not <root> (they are not in git)
Writes  <root>/Saved/FXBreak/<name>_BrkBase.gltf     what stays on the ground (the yard, fences, fields): it does not fall
        <root>/Saved/FXBreak/<name>_Brk1.gltf ...    the sections that fall, each in the building's own space (same pivot)
        <root>/SourceArt/FX/vfx/Break/<name>.json    the sections' bounds and sizes (kept in git; the glTFs are not)
        <root>/Saved/FXBreak/<name>.png              with --preview: the sections in colours, seen from the game's angle
Then, in the editor:  python Tools/ue_py.py Tools/ue/import_fx_breaks.py   ->  /Game/FX/vfx/Break/<name>_Brk*.

How a building is cut (no Blender needed: the voxel meshes are loose quads, so a cut on the voxel grid splits no face):
  1. a height map of the mesh in half-metre cells; cells higher than MIN_H joined into "masses" (the hall of a
     barracks, the cottage and the barn of a farm). What is lower or smaller (yard, fence, crops) is the base.
  2. each mass is cut into layers at the heights of its entry in CUTS (walls / roof / tower top), and a layer can be
     cut in two across its long side ("x" / "y").
  3. where two sections were one, both get a dark cap over the cut, so that no section is an open shell.
Small buildings come out as 2 sections, large ones as 3 or 4 (the owner's brief, 2026-12-03).
"""
import json
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ARGS = sys.argv[1:]
ROOT = os.path.abspath(ARGS[ARGS.index("--root") + 1]) if "--root" in ARGS else os.path.dirname(os.path.dirname(HERE))
SRC = os.path.abspath(ARGS[ARGS.index("--src") + 1]) if "--src" in ARGS else ROOT
PREVIEW = "--preview" in ARGS
NAMES = [a for i, a in enumerate(ARGS) if not a.startswith("--") and (i == 0 or ARGS[i - 1] not in ("--root", "--src"))]

CELL = 0.5          # the height map's cell (metres)
MIN_H = 2.6         # a cell this high is part of a mass
MIN_AREA = 14.0     # a mass is at least this much ground (m2); smaller ones stay with the base
MIN_TRIS = 400      # a layer with fewer triangles joins its neighbour

# name -> zcuts: the heights (metres) the tallest masses are cut at; split: per layer, "x" / "y" / None;
# low: masses lower than this are one section each
CUTS = {
    "SM_Castle": dict(zcuts=[5.0], split=["x", "x"]),                # two halves of the walls, two of the keep and roofs
    "SM_BarracksYard": dict(zcuts=[3.5], split=[None, "x"]),         # the hall's walls, its roof in two
    "SM_ArcheryHall": dict(zcuts=[3.5], split=[None, "x"]),
    "SM_SiegeWorkshop": dict(zcuts=[3.75], split=[None, "x"]),
    "SM_Farmstead": dict(zcuts=[3.25]),                              # the cottage: walls, roof
    "SM_Farmstead_A": dict(zcuts=[3.25]),
    "SM_Farmstead_B": dict(zcuts=[3.25]),
    "SM_Farmstead_C": dict(zcuts=[3.25]),
    "SM_Treasury": dict(zcuts=[4.5], split=[None, "x"]),
    "SM_Granary": dict(zcuts=[3.5], split=[None, "x"]),
    "SM_WatchTower": dict(zcuts=[7.5, 13.0]),                        # lower shaft, upper shaft with the lookout, roof
    "SM_CatapultTower": dict(zcuts=[3.25, 5.6]),                     # the foot and the door, the shaft with its windows, the crown
    "SM_TownHall": dict(zcuts=[4.0, 8.0]),                           # walls, roofs, the belfry and the chimney top
    "SM_Barracks": dict(zcuts=[4.0]),
    "SM_ArcheryRange": dict(zcuts=[2.75]),
}
ALIAS = {"SM_Farmstead": "SM_Farmstead_A"}      # the same mesh under two names
CAP_MATS = ("Vox_stone", "Vox_brick", "Vox_plank", "Vox_beam", "Vox_plaster", "Vox_cobble")
CAP_SHADE = 0.3

CT = {5120: np.int8, 5121: np.uint8, 5122: np.int16, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
NC = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}


def find(name):
    src = ALIAS.get(name, name)
    for d in (os.path.join(SRC, "SourceArt", "Meshes"), os.path.join(SRC, "Saved", "CleanBuild", "SourceArt", "Meshes")):
        p = os.path.join(d, src + ".gltf")
        if os.path.exists(p):
            return p
    return None


def load(path):
    """-> list of primitives: dict(mat, pos (N,3) Blender axes, nor, uv, col (N,4) uint16, tri (T,3))"""
    g = json.load(open(path))
    buf = np.fromfile(os.path.join(os.path.dirname(path), g["buffers"][0]["uri"]), np.uint8)

    def acc(i):
        a = g["accessors"][i]
        bv = g["bufferViews"][a["bufferView"]]
        off = bv.get("byteOffset", 0) + a.get("byteOffset", 0)
        n = NC[a["type"]]
        assert not bv.get("byteStride"), "interleaved buffers are not handled"
        return np.frombuffer(buf, CT[a["componentType"]], a["count"] * n, off).reshape(-1, n).copy()

    def b(v):       # glTF (x, y up, z) -> Blender (x, -z, y)
        return np.stack([v[:, 0], -v[:, 2], v[:, 1]], 1)

    prims = []
    for m in g["meshes"]:
        for p in m["primitives"]:
            at = p["attributes"]
            pos = b(acc(at["POSITION"]))
            col = acc(at["COLOR_0"]) if "COLOR_0" in at else np.full((len(pos), 4), 65535, np.uint16)
            if col.dtype != np.uint16:
                col = (np.clip(col.astype(np.float64), 0, 1) * 65535).astype(np.uint16) if col.dtype == np.float32 else (col.astype(np.uint16) * 257)
            if col.shape[1] == 3:
                col = np.concatenate([col, np.full((len(col), 1), 65535, np.uint16)], 1)
            prims.append(dict(mat=g["materials"][p["material"]], pos=pos, nor=b(acc(at["NORMAL"])), uv=acc(at["TEXCOORD_0"]),
                              col=col, tri=acc(p["indices"]).reshape(-1, 3).astype(np.int64)))
    return prims


def label(mask):
    """4-connected components of a boolean grid -> (labels, count); 0 is background."""
    lab = np.zeros(mask.shape, np.int32)
    n = 0
    for sx, sy in zip(*np.nonzero(mask)):
        if lab[sx, sy]:
            continue
        n += 1
        stack = [(sx, sy)]
        lab[sx, sy] = n
        while stack:
            x, y = stack.pop()
            for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                u, v = x + dx, y + dy
                if 0 <= u < mask.shape[0] and 0 <= v < mask.shape[1] and mask[u, v] and not lab[u, v]:
                    lab[u, v] = n
                    stack.append((u, v))
    return lab, n


def rects(mask):
    """Greedy rectangles covering a boolean grid -> [(i0, j0, i1, j1)] (exclusive ends)."""
    m = mask.copy()
    out = []
    for i in range(m.shape[0]):
        j = 0
        while j < m.shape[1]:
            if not m[i, j]:
                j += 1
                continue
            j1 = j
            while j1 < m.shape[1] and m[i, j1]:
                j1 += 1
            i1 = i + 1
            while i1 < m.shape[0] and m[i1, j:j1].all():
                i1 += 1
            m[i:i1, j:j1] = False
            out.append((i, j, i1, j1))
            j = j1
    return out


def cap_mask(C, N, lo, hi, axis, q, sel, floor=None):
    """The solid cross-section of the triangles `sel` on the plane axis = q, as a grid of 12.5 cm cells over the two
    other axes (u, v) -> (mask, u0, v0). A cell is inside when it lies between the outermost faces looking along u in
    its row and between the outermost faces looking along v in its column. floor: for a vertical plane, the height the
    section starts at (a roof has no underside to find)."""
    G = 0.125
    U, V = [a for a in range(3) if a != axis]
    near = sel & (lo[:, axis] <= q + 0.03) & (hi[:, axis] >= q + 0.03)        # the faces just beyond the cut
    if near.sum() < 8:
        return None
    u0, v0 = np.floor(lo[near][:, U].min() / G) * G, np.floor(lo[near][:, V].min() / G) * G
    nu, nv = int(round((hi[near][:, U].max() - u0) / G)) + 1, int(round((hi[near][:, V].max() - v0) / G)) + 1
    BIG = 1 << 30
    umin, umax = np.full(nv, BIG), np.full(nv, -BIG)
    vmin, vmax = np.full(nu, BIG), np.full(nu, -BIG)
    for t in np.nonzero(near & (np.abs(N[:, U]) > 0.5))[0]:
        iu = int(round((C[t, U] - u0) / G))
        a, b = int(round((lo[t, V] - v0) / G)), int(round((hi[t, V] - v0) / G))
        umin[a:b] = np.minimum(umin[a:b], iu)
        umax[a:b] = np.maximum(umax[a:b], iu)
    for t in np.nonzero(near & (np.abs(N[:, V]) > 0.5))[0]:
        iv = int(round((C[t, V] - v0) / G))
        a, b = int(round((lo[t, U] - u0) / G)), int(round((hi[t, U] - u0) / G))
        vmin[a:b] = np.minimum(vmin[a:b], iv)
        vmax[a:b] = np.maximum(vmax[a:b], iv)
    if floor is not None:                                   # (v is the height here: every column starts at the floor)
        f = int(round((floor - v0) / G))
        vmin = np.where(vmax > -BIG, np.minimum(vmin, f), vmin)
    iu = np.arange(nu)[:, None]
    iv = np.arange(nv)[None, :]
    mask = (iu >= umin[None, :]) & (iu < umax[None, :]) & (iv >= vmin[:, None]) & (iv < vmax[:, None])
    return mask, u0, v0


def cap_quads(mask, u0, v0, axis, q, sign):
    """Quads (4 corners each, Blender axes) covering the mask on the plane, facing sign along the axis."""
    G = 0.125
    U, V = [a for a in range(3) if a != axis]
    out = []
    for (i0, j0, i1, j1) in rects(mask):
        cs = []
        for (i, j) in ((i0, j0), (i1, j0), (i1, j1), (i0, j1)):
            p = [0.0, 0.0, 0.0]
            p[axis], p[U], p[V] = q, u0 + i * G, v0 + j * G
            cs.append(p)
        a, b, c = np.array(cs[0]), np.array(cs[1]), np.array(cs[2])
        n = np.cross(b - a, c - a)
        if n[axis] * sign < 0:
            cs = cs[::-1]
        out.append(cs)
    return out


def write_gltf(path, name, prims):
    """prims: [dict(mat, pos, nor, uv, col, tri)] in Blender axes."""
    blob = bytearray()
    views, accs, mats, gp = [], [], [], []

    def y(v):       # Blender -> glTF
        return np.stack([v[:, 0], v[:, 2], -v[:, 1]], 1)

    def add(arr, ctype, kind, target, norm=False, mm=False):
        while len(blob) % 4:
            blob.append(0)
        data = np.ascontiguousarray(arr).tobytes()
        views.append(dict(buffer=0, byteOffset=len(blob), byteLength=len(data), target=target))
        blob.extend(data)
        a = dict(bufferView=len(views) - 1, componentType=ctype, count=int(len(arr)), type=kind)
        if norm:
            a["normalized"] = True
        if mm:
            a["min"], a["max"] = [float(x) for x in arr.min(0)], [float(x) for x in arr.max(0)]
        accs.append(a)
        return len(accs) - 1

    for p in prims:
        if not len(p["tri"]):
            continue
        used = np.unique(p["tri"])
        remap = np.zeros(int(p["pos"].shape[0]), np.int64)
        remap[used] = np.arange(len(used))
        at = dict(POSITION=add(y(p["pos"][used]).astype(np.float32), 5126, "VEC3", 34962, mm=True),
                  NORMAL=add(y(p["nor"][used]).astype(np.float32), 5126, "VEC3", 34962),
                  TEXCOORD_0=add(p["uv"][used].astype(np.float32), 5126, "VEC2", 34962),
                  COLOR_0=add(p["col"][used].astype(np.uint16), 5123, "VEC4", 34962, norm=True))
        idx = add(remap[p["tri"]].reshape(-1).astype(np.uint32), 5125, "SCALAR", 34963)
        mats.append(p["mat"])
        gp.append(dict(attributes=at, indices=idx, material=len(mats) - 1))
    g = dict(asset=dict(version="2.0", generator="building_breaks.py"), scene=0, scenes=[dict(name="Scene", nodes=[0])],
             nodes=[dict(mesh=0, name=name)], materials=mats, meshes=[dict(name=name, primitives=gp)],
             accessors=accs, bufferViews=views, buffers=[dict(byteLength=len(blob), uri=name + ".bin")])
    with open(os.path.join(path, name + ".bin"), "wb") as f:
        f.write(bytes(blob))
    with open(os.path.join(path, name + ".gltf"), "w") as f:
        json.dump(g, f)


def cut(name, out_dir, json_dir):
    path = find(name)
    if not path:
        print("%s: no glTF (build it: Tools/blender/render_clean.py makes the missing ones in Saved/CleanBuild)" % name)
        return None
    cfg = CUTS.get(name, {})
    prims = load(path)
    # every triangle of every primitive: centre, normal, extent, a point just inside the solid it bounds
    P = np.concatenate([np.full(len(p["tri"]), i) for i, p in enumerate(prims)])
    T = np.concatenate([np.arange(len(p["tri"])) for p in prims])
    corners = np.concatenate([p["pos"][p["tri"]] for p in prims])            # (T, 3, 3)
    N = np.concatenate([p["nor"][p["tri"][:, 0]] for p in prims])
    C = corners.mean(1)
    lo, hi = corners.min(1), corners.max(1)
    # (a voxel quad's two triangles must land in one section: the quad's own centre, found from the long edge)
    e = np.stack([np.linalg.norm(corners[:, 0] - corners[:, 1], axis=1), np.linalg.norm(corners[:, 1] - corners[:, 2], axis=1),
                  np.linalg.norm(corners[:, 2] - corners[:, 0], axis=1)], 1)
    k = e.argmax(1)
    ar = np.arange(len(C))
    Q = (corners[ar, k] + corners[ar, (k + 1) % 3]) * 0.5                     # the middle of the diagonal
    S = Q - N * 0.03
    lo_all, hi_all = lo.min(0), hi.max(0)

    # 1. masses
    x0, y0 = np.floor(lo_all[0] / CELL) * CELL - CELL, np.floor(lo_all[1] / CELL) * CELL - CELL
    nx, ny = int((hi_all[0] - x0) / CELL) + 3, int((hi_all[1] - y0) / CELL) + 3
    ix = np.clip(((S[:, 0] - x0) / CELL).astype(int), 0, nx - 1)
    iy = np.clip(((S[:, 1] - y0) / CELL).astype(int), 0, ny - 1)
    h = np.zeros((nx, ny))
    np.maximum.at(h, (ix, iy), hi[:, 2])
    lab, n = label(h >= cfg.get("min_h", MIN_H))
    masses = []
    for m in range(1, n + 1):
        cells = lab == m
        if cells.sum() * CELL * CELL >= cfg.get("min_area", MIN_AREA):
            masses.append(cells)
    masses.sort(key=lambda c: -c.sum())
    sect = np.zeros(len(C), np.int32)          # 0 the base, 1.. the sections that fall
    info = []
    caps = {}                                  # section -> [(quad corners, normal axis, sign)]
    low = cfg.get("low", 5.0)
    for cells in masses:
        # the cells round it too: the outer faces of its walls, the eaves
        grown = cells.copy()
        grown[1:, :] |= cells[:-1, :]; grown[:-1, :] |= cells[1:, :]; grown[:, 1:] |= cells[:, :-1]; grown[:, :-1] |= cells[:, 1:]
        inm = grown[ix, iy] & (sect == 0)
        if cfg.get("keep_floor", True):
            inm &= ~((hi[:, 2] < 0.3) & ~cells[ix, iy])        # (the yard's ground beside its walls stays)
        if not inm.any():
            continue
        top = hi[inm][:, 2].max()
        zc = [z for z in cfg.get("zcuts", [round(top * 0.5 * 8) / 8]) if z < top - 0.75] if top >= low else []
        layer = np.zeros(len(C), np.int32)
        for z in zc:
            layer += (S[:, 2] > z).astype(np.int32)
        # a thin layer joins the one below
        for L in range(len(zc), 0, -1):
            if (inm & (layer == L)).sum() < MIN_TRIS:
                layer[inm & (layer == L)] = L - 1
        splits = cfg.get("split", []) if top >= low else []
        first = len(info) + 1
        ids = {}
        for L in sorted(set(layer[inm].tolist())):
            sel = inm & (layer == L)
            ax = splits[L] if L < len(splits) else None
            parts = [sel]
            qsplit = None
            if ax:
                a = 0 if ax == "x" else 1
                qsplit = round((lo[sel][:, a].min() + hi[sel][:, a].max()) * 0.5 / 0.25) * 0.25
                parts = [sel & (S[:, a] <= qsplit), sel & (S[:, a] > qsplit)]
                if min(p.sum() for p in parts) < MIN_TRIS:
                    parts, qsplit = [sel], None
            ids[L] = []
            for p in parts:
                sid = len(info) + 1
                sect[p] = sid
                info.append(dict(id=sid, layer=int(L), mass=len(masses)))
                ids[L].append(sid)
            if qsplit is not None:
                a = 0 if ax == "x" else 1
                zf = zc[L - 1] if L > 0 else float(lo[sel][:, 2].min())
                r = cap_mask(C, N, lo, hi, a, qsplit, sel, floor=zf)
                if r is not None and r[0].any():
                    caps.setdefault(ids[L][0], []).extend(cap_quads(r[0], r[1], r[2], a, qsplit, +1))
                    caps.setdefault(ids[L][1], []).extend(cap_quads(r[0], r[1], r[2], a, qsplit, -1))
        # the caps between the layers
        for L, z in enumerate(zc):
            if L not in ids or L + 1 not in ids:
                continue
            r = cap_mask(C, N, lo, hi, 2, z, inm)
            if r is None or not r[0].any():
                continue
            mask, u0, v0 = r
            G = 0.125
            for group, sign in ((ids[L], +1), (ids[L + 1], -1)):
                if len(group) == 1:
                    caps.setdefault(group[0], []).extend(cap_quads(mask, u0, v0, 2, z, sign))
                    continue
                # the layer is in two: each half gets its part of the cap
                any_t = np.nonzero(sect == group[0])[0]
                a = 0 if (splits[L if sign > 0 else L + 1] == "x") else 1
                qs = hi[any_t][:, a].max()
                cut_i = int(round((qs - (u0 if a == 0 else v0)) / G))
                m0, m1 = mask.copy(), mask.copy()
                if a == 0:
                    m0[cut_i:, :] = False; m1[:cut_i, :] = False
                else:
                    m0[:, cut_i:] = False; m1[:, :cut_i] = False
                caps.setdefault(group[0], []).extend(cap_quads(m0, u0, v0, 2, z, sign))
                caps.setdefault(group[1], []).extend(cap_quads(m1, u0, v0, 2, z, sign))

    # 2. write
    os.makedirs(out_dir, exist_ok=True)
    os.makedirs(json_dir, exist_ok=True)
    for f in os.listdir(out_dir):
        if f.startswith(name + "_Brk") and f[len(name) + 4:].split(".")[0] in ["Base"] + [str(i) for i in range(1, 30)]:
            os.remove(os.path.join(out_dir, f))
    meta = dict(name=name, source=os.path.basename(path), sections=[])
    mat_names = [p["mat"]["name"] for p in prims]
    for sid in range(0, len(info) + 1):
        sel = sect == sid
        if not sel.any():
            continue
        out = []
        for i, p in enumerate(prims):
            tri = p["tri"][T[sel & (P == i)]]
            out.append(dict(mat=p["mat"], pos=p["pos"], nor=p["nor"], uv=p["uv"], col=p["col"], tri=tri))
        quads = caps.get(sid, [])
        if quads:
            # the cap takes the wall material most of this section is made of
            area = {}
            for i in range(len(prims)):
                if mat_names[i] in CAP_MATS:
                    area[i] = int((sel & (P == i)).sum())
            mi = max(area, key=area.get) if area else int(np.bincount(P[sel]).argmax())
            q = np.array(quads, np.float64)                  # (K, 4, 3)
            pos = q.reshape(-1, 3)
            nrm = np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0])
            nrm /= np.maximum(np.linalg.norm(nrm, axis=1, keepdims=True), 1e-9)
            nor = np.repeat(nrm, 4, axis=0)
            ax = np.abs(nrm).argmax(1)
            uvs = np.zeros((len(q), 4, 2))
            for kq in range(len(q)):
                U, V = [a for a in range(3) if a != ax[kq]]
                uvs[kq, :, 0], uvs[kq, :, 1] = q[kq, :, U], q[kq, :, V]
            col = np.zeros((len(pos), 4), np.uint16)
            col[:, :3] = int(CAP_SHADE * 65535)
            base = np.arange(len(q))[:, None] * 4
            tri = np.concatenate([base + np.array([0, 1, 2]), base + np.array([0, 2, 3])]).astype(np.int64)
            out.append(dict(mat=prims[mi]["mat"], pos=pos, nor=nor, uv=uvs.reshape(-1, 2), col=col, tri=tri))
        sname = "%s_Brk%s" % (name, "Base" if sid == 0 else str(sid))
        write_gltf(out_dir, sname, out)
        s = dict(name=sname, falls=sid != 0, triangles=int(sel.sum()) + 2 * len(quads), caps=len(quads),
                 bounds=[[round(float(v), 4) for v in lo[sel].min(0)], [round(float(v), 4) for v in hi[sel].max(0)]])
        if sid:
            s.update(layer=info[sid - 1]["layer"])
        meta["sections"].append(s)
    with open(os.path.join(json_dir, name + ".json"), "w") as f:
        json.dump(meta, f, indent=1)
    falls = [s for s in meta["sections"] if s["falls"]]
    print("%s: %d falling section(s)%s: %s" % (name, len(falls), " + base" if (sect == 0).any() else "",
                                             ", ".join("%s %dk tris %d caps" % (s["name"][len(name) + 1:], s["triangles"] // 1000, s["caps"]) for s in meta["sections"])))
    if PREVIEW:
        preview(os.path.join(out_dir, name + ".png"), C, N, sect, len(info))
    return meta


def preview(path, C, N, sect, n):
    """The sections in colours, exploded a little, from the game's angle (centre points drawn back to front)."""
    from PIL import Image
    pal = np.array([[150, 150, 150], [230, 80, 70], [70, 140, 230], [240, 190, 60], [90, 200, 110], [200, 100, 220], [60, 210, 210],
                    [240, 140, 60], [150, 110, 60]], np.float64)
    P = C.copy()
    mid = C[sect > 0].mean(0) if (sect > 0).any() else C.mean(0)
    for s in range(1, n + 1):
        m = sect == s
        if m.any():
            d = C[m].mean(0) - mid
            P[m] += d * 0.45 + np.array([0, 0, d[2] * 0.35])
    az, el = np.radians(-35.0), np.radians(40.0)
    fwd = np.array([-np.sin(az) * np.cos(el), np.cos(az) * np.cos(el), -np.sin(el)])        # the view's direction
    right = np.cross(fwd, [0, 0, 1.0]); right /= np.linalg.norm(right)
    up = np.cross(right, fwd)
    u, v, d = P @ right, P @ up, P @ fwd
    sun = np.array([-0.4, -0.5, 0.75]); sun /= np.linalg.norm(sun)
    shade = 0.45 + 0.55 * np.clip(N @ sun, 0, 1)
    W = 900
    s = (W - 40) / max(u.max() - u.min(), v.max() - v.min())
    px = ((u - u.min()) * s + 20).astype(int)
    py = ((v.max() - v) * s + 20).astype(int)
    H = int((v.max() - v.min()) * s) + 40
    img = np.full((H, W, 3), 40, np.uint8)
    order = np.argsort(-d)
    col = (pal[sect % len(pal)] * shade[:, None]).astype(np.uint8)
    for dx in (0, 1):
        for dy in (0, 1):
            img[np.clip(py[order] + dy, 0, H - 1), np.clip(px[order] + dx, 0, W - 1)] = col[order]
    Image.fromarray(img).save(path)


def main():
    names = NAMES or sorted(CUTS)
    out_dir = os.path.join(ROOT, "Saved", "FXBreak")
    json_dir = os.path.join(ROOT, "SourceArt", "FX", "vfx", "Break")
    for n in names:
        cut(n, out_dir, json_dir)


if __name__ == "__main__":
    main()
