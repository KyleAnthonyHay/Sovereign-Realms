#!/usr/bin/env python3
"""building_grid: cuts ANY building mesh into chunky fragments on a grid, by rule, with no table of cuts per building
(the owner's brief, 2026-12-09: "automatically generate chunky, grid-like fragments from building meshes ... shared
preparation rules ... configurable chunk sizes and building-specific overrides ... avoid excessive numbers of
simulated fragments"). The fragments fall as rigid bodies when the building is destroyed on a second-generation map
(UVLDestruction, VLDestruction.*; Docs/UE59/FLUIDNINJA.md, milestone 3). building_breaks.py's hand-placed sections
(2 to 4 a building) stay as they are for the first-generation maps and as the fallback.

    Tools/.venv/Scripts/python.exe -I Tools/fx/building_grid.py [--root <checkout>] [--src <checkout>] [NAME ...]
                                                                [--size 2.5] [--max 14] [--preview]

Reads   the buildings' glTFs, as building_breaks.py does (<src>/SourceArt/Meshes, else <src>/Saved/CleanBuild/...)
Writes  <root>/Saved/FXBreak/<name>_GrdBase.gltf     what stays on the ground (yard, fences, fields)
        <root>/Saved/FXBreak/<name>_Grd1.gltf ...    the fragments, each in the building's own space (same pivot)
        <root>/SourceArt/FX/vfx/Break/<name>.grid.json   their bounds, cells and sizes (kept in git)
        <root>/Saved/FXBreak/<name>_grid.png         with --preview: the fragments in colours, pulled apart a little
Then, in the editor:  python Tools/ue_py.py -c "KIND='Grd'; exec(open(r'<abs>/Tools/ue/import_fx_breaks.py').read())"
                      ->  /Game/FX/vfx/Break/<name>_Grd*

THE RULES (the same for every building):
  1. What falls is the building's masses, found as building_breaks.py finds them: a height map in half-metre cells,
     cells higher than MIN_H joined, masses of at least MIN_AREA. The rest (yard, fences, crops) is the base.
  2. A grid of SIZE metres (2.5 by default: five voxels) is laid over each mass from its own corner, on the
     half-metre voxel grid, so that a cut never splits a face (the voxel meshes are loose quads): every triangle goes
     to the cell its quad's inside point lies in. One cell = one fragment.
  3. A fragment of fewer than MIN_TRIS triangles (a sliver of roof, a chimney's tip) joins the neighbour it shares
     the most faces' worth of triangles with, so nothing tiny is simulated.
  4. More than MAX fragments (14): the grid grows by half a metre and the cut is made again, until it fits. So a
     cottage comes out as a handful of blocks and a castle as a dozen big ones: the count is bounded per building.
  5. Where two fragments were one, both get a dark cap over the cut (the same caps as building_breaks.py), so that
     no fragment is an open shell.
BUILDING-SPECIFIC OVERRIDES: OVERRIDES below (size: the grid, one number or (x, y, z); max: the most fragments;
min_tris; min_h / min_area: what counts as a mass). Nothing else is per building.
"""
import json
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import building_breaks as BB  # noqa: E402  (its loader, caps, writer and preview; its ROOT / SRC from the same arguments)

ARGS = sys.argv[1:]


def _opt(flag, default, cast=float):
    return cast(ARGS[ARGS.index(flag) + 1]) if flag in ARGS else default


SIZE = _opt("--size", 2.5)          # the grid (metres): a fragment is about this big
MAX = _opt("--max", 14, int)        # the most fragments a building is cut into
MIN_TRIS = 120                      # a fragment with fewer triangles joins a neighbour
PREVIEW = "--preview" in ARGS
_SKIP = ("--root", "--src", "--size", "--max")
NAMES = [a for i, a in enumerate(ARGS) if not a.startswith("--") and (i == 0 or ARGS[i - 1] not in _SKIP)]

# name -> what differs from the rules above. Kept short on purpose: a new building needs no entry.
OVERRIDES = {
    "SM_Castle": dict(size=4.0, max=16),                 # a big keep: big blocks
    "SM_WatchTower": dict(size=(3.0, 3.0, 3.5)),         # a tall thin shaft: its stages
    "SM_CatapultTower": dict(size=(3.0, 3.0, 3.0)),
    "SM_TownHall": dict(size=3.0),
}
# every building the game can lose (a mesh without a glTF here is skipped with a line)
DEFAULT = ["SM_Castle", "SM_BarracksYard", "SM_ArcheryHall", "SM_SiegeWorkshop", "SM_Farmstead_A", "SM_Farmstead_B", "SM_Farmstead_C",
           "SM_Treasury", "SM_Granary", "SM_WatchTower", "SM_CatapultTower", "SM_TownHall", "SM_Barracks", "SM_ArcheryRange"]


def triangles(prims):
    """Every triangle of every primitive, as building_breaks.cut has them."""
    P = np.concatenate([np.full(len(p["tri"]), i) for i, p in enumerate(prims)])
    T = np.concatenate([np.arange(len(p["tri"])) for p in prims])
    corners = np.concatenate([p["pos"][p["tri"]] for p in prims])
    N = np.concatenate([p["nor"][p["tri"][:, 0]] for p in prims])
    C = corners.mean(1)
    lo, hi = corners.min(1), corners.max(1)
    e = np.stack([np.linalg.norm(corners[:, 0] - corners[:, 1], axis=1), np.linalg.norm(corners[:, 1] - corners[:, 2], axis=1),
                  np.linalg.norm(corners[:, 2] - corners[:, 0], axis=1)], 1)
    k = e.argmax(1)
    ar = np.arange(len(C))
    Q = (corners[ar, k] + corners[ar, (k + 1) % 3]) * 0.5       # the middle of the quad's diagonal: both its triangles agree
    S = Q - N * 0.03                                            # ... a point just inside the solid
    return P, T, N, C, lo, hi, S


def masses(S, hi, lo, cfg):
    """-> a boolean per triangle: it belongs to a mass (it falls). The rest is the base."""
    CELL = BB.CELL
    lo_all, hi_all = lo.min(0), hi.max(0)
    x0, y0 = np.floor(lo_all[0] / CELL) * CELL - CELL, np.floor(lo_all[1] / CELL) * CELL - CELL
    nx, ny = int((hi_all[0] - x0) / CELL) + 3, int((hi_all[1] - y0) / CELL) + 3
    ix = np.clip(((S[:, 0] - x0) / CELL).astype(int), 0, nx - 1)
    iy = np.clip(((S[:, 1] - y0) / CELL).astype(int), 0, ny - 1)
    h = np.zeros((nx, ny))
    np.maximum.at(h, (ix, iy), hi[:, 2])
    lab, n = BB.label(h >= cfg.get("min_h", BB.MIN_H))
    body = np.zeros(len(S), bool)
    for m in range(1, n + 1):
        cells = lab == m
        if cells.sum() * CELL * CELL < cfg.get("min_area", BB.MIN_AREA):
            continue
        grown = cells.copy()
        grown[1:, :] |= cells[:-1, :]; grown[:-1, :] |= cells[1:, :]; grown[:, 1:] |= cells[:, :-1]; grown[:, :-1] |= cells[:, 1:]
        inm = grown[ix, iy]
        inm &= ~((hi[:, 2] < 0.3) & ~cells[ix, iy])         # (the yard's ground beside its walls stays)
        body |= inm
    return body


def grid_cut(S, body, size, min_tris):
    """-> (chunk id per triangle, 0 the base; {chunk id: [cells]}; origin; size): rules 2 and 3."""
    size = np.array(size if isinstance(size, (tuple, list)) else (size, size, size), np.float64)
    origin = np.floor(S[body].min(0) / 0.5) * 0.5
    cell = np.floor((S - origin) / size + 1e-6).astype(np.int64)
    keys = {}
    chunk = np.zeros(len(S), np.int64)
    for t in np.nonzero(body)[0]:
        k = (int(cell[t, 0]), int(cell[t, 1]), int(cell[t, 2]))
        chunk[t] = keys.setdefault(k, len(keys) + 1)
    cells = {cid: [k] for k, cid in keys.items()}
    # rule 3: a small fragment joins the neighbour (across a face) that has the most triangles
    while True:
        counts = {cid: int((chunk == cid).sum()) for cid in cells}
        small = sorted((c for c in cells if counts[c] < min_tris), key=lambda c: counts[c])
        if not small or len(cells) == 1:
            break
        c = small[0]
        owner = {k: cid for cid, ks in cells.items() for k in ks}
        near = {}
        for (i, j, k) in cells[c]:
            for d in ((1, 0, 0), (-1, 0, 0), (0, 1, 0), (0, -1, 0), (0, 0, 1), (0, 0, -1)):
                o = owner.get((i + d[0], j + d[1], k + d[2]))
                if o and o != c:
                    near[o] = counts[o]
        if not near:
            # (an island with no neighbour: it joins the nearest fragment)
            mid = S[chunk == c].mean(0)
            near = {o: -float(np.linalg.norm(S[chunk == o].mean(0) - mid)) for o in cells if o != c}
        to = max(near, key=near.get)
        chunk[chunk == c] = to
        cells[to].extend(cells.pop(c))
    # ids 1..n, the lowest fragments first (the game lets the highest go first)
    order = sorted(cells, key=lambda c: (min(k[2] for k in cells[c]), c))
    remap = {c: i + 1 for i, c in enumerate(order)}
    out = np.zeros(len(S), np.int64)
    for c, i in remap.items():
        out[chunk == c] = i
    return out, {remap[c]: ks for c, ks in cells.items()}, origin, size


def caps_for(C, N, lo, hi, body, cells, origin, size):
    """Rule 5: the cut faces between fragments -> {chunk id: [quad corners]}."""
    owner = {k: cid for cid, ks in cells.items() for k in ks}
    caps = {}
    G = 0.125
    floor = float(lo[body][:, 2].min())
    planes = {}
    for (i, j, k), cid in owner.items():
        for axis in range(3):
            n = [i, j, k]
            n[axis] += 1
            other = owner.get(tuple(n))
            if other and other != cid:
                planes.setdefault((axis, n[axis]), []).append(((i, j, k), cid, other))
    for (axis, index), pairs in planes.items():
        q = float(origin[axis] + index * size[axis])
        r = BB.cap_mask(C, N, lo, hi, axis, q, body, floor=floor if axis != 2 else None)
        if r is None or not r[0].any():
            continue
        mask, u0, v0 = r
        U, V = [a for a in range(3) if a != axis]
        for (cell, low, high) in pairs:
            # this cell's rectangle of the cross-section
            a0 = int(round((origin[U] + cell[U] * size[U] - u0) / G)); a1 = int(round((origin[U] + (cell[U] + 1) * size[U] - u0) / G))
            b0 = int(round((origin[V] + cell[V] * size[V] - v0) / G)); b1 = int(round((origin[V] + (cell[V] + 1) * size[V] - v0) / G))
            part = np.zeros_like(mask)
            a0, a1 = max(a0, 0), min(a1, mask.shape[0]); b0, b1 = max(b0, 0), min(b1, mask.shape[1])
            if a1 <= a0 or b1 <= b0:
                continue
            part[a0:a1, b0:b1] = mask[a0:a1, b0:b1]
            if not part.any():
                continue
            caps.setdefault(low, []).extend(BB.cap_quads(part, u0, v0, axis, q, +1))
            caps.setdefault(high, []).extend(BB.cap_quads(part, u0, v0, axis, q, -1))
    return caps


def cut(name, out_dir, json_dir):
    path = BB.find(name)
    if not path:
        print("%s: no glTF (--src <a checkout that has SourceArt/Meshes>; Tools/blender/render_clean.py builds the missing ones)" % name)
        return None
    cfg = OVERRIDES.get(name, {})
    prims = BB.load(path)
    P, T, N, C, lo, hi, S = triangles(prims)
    body = masses(S, hi, lo, cfg)
    if not body.any():
        print("%s: no mass tall enough to fall (it would slump as a whole)" % name)
        return None
    size = cfg.get("size", SIZE)
    most = int(cfg.get("max", MAX))
    grown = 0.0
    while True:
        s = tuple(v + grown for v in size) if isinstance(size, (tuple, list)) else size + grown
        chunk, cells, origin, sz = grid_cut(S, body, s, cfg.get("min_tris", MIN_TRIS))
        if len(cells) <= most or grown > 6.0:
            break
        grown += 0.5        # rule 4
    caps = caps_for(C, N, lo, hi, body, cells, origin, sz)

    os.makedirs(out_dir, exist_ok=True)
    os.makedirs(json_dir, exist_ok=True)
    for f in os.listdir(out_dir):
        if f.startswith(name + "_Grd") and f[len(name) + 4:].split(".")[0] in ["Base"] + [str(i) for i in range(1, 64)]:
            os.remove(os.path.join(out_dir, f))
    meta = dict(name=name, source=os.path.basename(path), size=[round(float(v), 3) for v in sz], asked=size if not isinstance(size, tuple) else list(size),
                fragments=[])
    mat_names = [p["mat"]["name"] for p in prims]
    for cid in [0] + sorted(cells):
        sel = chunk == cid
        if not sel.any():
            continue
        out = []
        for i, p in enumerate(prims):
            out.append(dict(mat=p["mat"], pos=p["pos"], nor=p["nor"], uv=p["uv"], col=p["col"], tri=p["tri"][T[sel & (P == i)]]))
        quads = caps.get(cid, [])
        if quads:
            area = {i: int((sel & (P == i)).sum()) for i in range(len(prims)) if mat_names[i] in BB.CAP_MATS}
            mi = max(area, key=area.get) if area and max(area.values()) > 0 else int(np.bincount(P[sel]).argmax())
            q = np.array(quads, np.float64)
            nrm = np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0])
            nrm /= np.maximum(np.linalg.norm(nrm, axis=1, keepdims=True), 1e-9)
            ax = np.abs(nrm).argmax(1)
            uvs = np.zeros((len(q), 4, 2))
            for kq in range(len(q)):
                U, V = [a for a in range(3) if a != ax[kq]]
                uvs[kq, :, 0], uvs[kq, :, 1] = q[kq, :, U], q[kq, :, V]
            col = np.zeros((len(q) * 4, 4), np.uint16)
            col[:, :3] = int(BB.CAP_SHADE * 65535)
            base = np.arange(len(q))[:, None] * 4
            tri = np.concatenate([base + np.array([0, 1, 2]), base + np.array([0, 2, 3])]).astype(np.int64)
            out.append(dict(mat=prims[mi]["mat"], pos=q.reshape(-1, 3), nor=np.repeat(nrm, 4, axis=0), uv=uvs.reshape(-1, 2), col=col, tri=tri))
        fname = "%s_Grd%s" % (name, "Base" if cid == 0 else str(cid))
        BB.write_gltf(out_dir, fname, out)
        f = dict(name=fname, falls=cid != 0, triangles=int(sel.sum()) + 2 * len(quads), caps=len(quads),
                 bounds=[[round(float(v), 4) for v in lo[sel].min(0)], [round(float(v), 4) for v in hi[sel].max(0)]])
        if cid:
            f.update(cells=[list(k) for k in sorted(cells[cid])])
        meta["fragments"].append(f)
    with open(os.path.join(json_dir, name + ".grid.json"), "w") as f:
        json.dump(meta, f, indent=1)
    falls = [f for f in meta["fragments"] if f["falls"]]
    print("%s: %d fragment(s) on a %s m grid%s%s; triangles %d..%d a fragment, %d cap quads" % (
        name, len(falls), " x ".join("%g" % v for v in sz), " (grown from %s to fit %d)" % (size, most) if grown else "",
        " + base" if (chunk == 0).any() else "", min(f["triangles"] for f in falls), max(f["triangles"] for f in falls),
        sum(f["caps"] for f in falls)))
    if PREVIEW:
        BB.preview(os.path.join(out_dir, name + "_grid.png"), C, N, chunk.astype(np.int32), len(cells))
    return meta


def main():
    out_dir = os.path.join(BB.ROOT, "Saved", "FXBreak")
    json_dir = os.path.join(BB.ROOT, "SourceArt", "FX", "vfx", "Break")
    for n in NAMES or DEFAULT:
        cut(n, out_dir, json_dir)


if __name__ == "__main__":
    main()
