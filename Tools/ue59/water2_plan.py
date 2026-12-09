#!/usr/bin/env python3
"""Second-generation water: where the Water System's bodies of a map lie (the tools' Python: numpy).

    Tools/.venv/Scripts/python.exe Tools/ue59/water2_plan.py valley2 | highcliff [--check]

Reads the map's layout (SourceArt/<map>.json: the rivers' reaches, the lake, the great waterfall) and its record of
the ground (SourceArt/<map>_terrain.npz: where the water lies, its level, the bed) and writes
SourceArt/Water2/<map>_water2.json for Tools/ue59/water2_bodies.py (the editor):

  falls    every fall of a river and the great waterfall: x, y (the lip, found in the record in 25 cm steps between two
           of the reach's samples), the upper and lower level, its height, its width, the way the water runs: the
           spray's places (water2_bodies.py puts a marker at each of half a metre and more, UVLWaterGen2 reads them)
  rivers   the reaches' samples with the falls' chutes among them (a record of where the water runs; not used by the
           editor since the bodies are Custom ones on the plan's own mesh)
  lake     its level
and the surface the bodies draw, Saved/<Name>/SM_<Name>Water2.bin (surface() below; baked by water2_bodies.py).

--check: the wading contract of the record (Docs/UE59/WATER_GEN2.md): how deep the water is, and how wide the wading
strip of every lake and sea shore is; exits 1 when a bed is between wading and deep water or a strip is wider than 1.5 m.
"""
import json
import math
import os
import sys

import numpy as np
from scipy import ndimage

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SRC = os.path.join(ROOT, "SourceArt")
CFG = dict(valley2=dict(layout="valley2.json", record="valley2_terrain.npz", half=320.0, name="Valley2"),
           highcliff=dict(layout="highcliff.json", record="highcliff_terrain.npz", half=280.0, name="Highcliff"))
SMALL = 0.3          # m: a step of the water's level this high or less is drawn as a slope, a higher one as a fall's face
CHUTE = 0.4          # m up and downstream of a fall's lip a river body's level changes over
WADE_MAX, DEEP_MIN = 0.75, 1.0


class Record:
    def __init__(self, cfg):
        d = np.load(os.path.join(SRC, cfg["record"]))
        self.w, self.h = d["water"], d["h"]
        self.n = self.w.shape[0]
        self.half = cfg["half"]
        self.cell = 2.0 * self.half / self.n

    def level(self, x, y):
        i = int(np.clip((x + self.half) / self.cell, 0, self.n - 1))
        j = int(np.clip((y + self.half) / self.cell, 0, self.n - 1))
        v = self.w[j, i]
        return None if np.isnan(v) else float(v)


def reach(pts, rec, falls, name):
    out = []
    for k, (x, y, lvl, w) in enumerate(pts):
        out.append([x, y, lvl, w, 0])
        if k + 1 < len(pts):
            x2, y2, l2, w2 = pts[k + 1]
            if abs(l2 - lvl) > 0.05:
                L = math.hypot(x2 - x, y2 - y)
                steps = max(2, int(L / 0.25))
                lip = 0.5
                for s in range(1, steps):
                    t = s / float(steps)
                    v = rec.level(x + (x2 - x) * t, y + (y2 - y) * t)
                    if v is not None and abs(v - l2) < abs(v - lvl):
                        lip = t
                        break
                c = CHUTE / max(L, 1e-3)
                ta, tb = max(0.04, lip - c), min(0.96, lip + c)
                out.append([x + (x2 - x) * ta, y + (y2 - y) * ta, lvl, w + (w2 - w) * ta, 1])
                out.append([x + (x2 - x) * tb, y + (y2 - y) * tb, l2, w + (w2 - w) * tb, 1])
                falls.append(dict(reach=name, x=round(x + (x2 - x) * lip, 2), y=round(y + (y2 - y) * lip, 2), top=max(lvl, l2), foot=min(lvl, l2), height=round(abs(lvl - l2), 3),
                                  width=round(w + (w2 - w) * lip, 2), dir=[round((x2 - x) / L, 3), round((y2 - y) / L, 3)]))
    return [[round(v, 3) for v in p[:4]] + [p[4]] for p in out]


def surface(name, rec, cfg):
    """The water's surface as the bodies draw it, Saved/<Name>/SM_<Name>Water2.bin (the baker's quads: valley_plan.write_quads'
    format). The plan's block sheet has an upright face at every step of the water's level, also the many steps of
    one eighth of a metre a reach comes down by, and drawn as water each was a white line across the river. Here a
    step of SMALL or less is a slope instead: the upper cell's edge comes down to the lower cell's level (no face, no
    gap). A real fall keeps its upright face, from the upper level to the lower."""
    import struct
    w = rec.w.astype(np.float64)
    wet = ~np.isnan(w)
    n = rec.n
    L = np.where(wet, w, np.inf)
    P = np.pad(L, 1, constant_values=np.inf)
    # A corner of the grid has up to four wet cells round it. Their levels, sorted, fall into groups wherever two
    # neighbours in that order are more than SMALL apart; every cell of a group takes the group's lowest level at this
    # corner. So cells a small step apart share one height there (a slope, no face, no sliver), and across a real
    # fall the upper cells keep theirs.
    np.seterr(invalid="ignore")                         # (dry cells are infinitely high: inf - inf below)
    Z = np.zeros((2, 2) + w.shape)
    C = np.stack([P[0:n + 1, 0:n + 1], P[0:n + 1, 1:n + 2], P[1:n + 2, 0:n + 1], P[1:n + 2, 1:n + 2]])     # the four cells round corner (j, i): (j-1, i-1), (j-1, i), (j, i-1), (j, i)
    order = np.argsort(C, axis=0)
    S = np.take_along_axis(C, order, axis=0)
    low = S.copy()
    for k in range(1, 4):
        low[k] = np.where(S[k] - S[k - 1] <= SMALL + 1e-6, low[k - 1], S[k])
    G = np.empty_like(C)
    np.put_along_axis(G, order, low, axis=0)            # each cell's height at this corner
    # (cell (j, i)'s corner (dj, di) is grid corner (j + dj, i + di), where the cell is the one at offset (1 - dj, 1 - di))
    for dj in (0, 1):
        for di in (0, 1):
            Z[dj, di] = G[(1 - dj) * 2 + (1 - di)][dj:dj + n, di:di + n]
    xs = -rec.half + np.arange(n + 1) * rec.cell
    jj, ii = np.nonzero(wet)
    quads, normals = [], []
    # the tops
    v = np.zeros((len(jj), 4, 3))
    for k, (dj, di) in enumerate(((0, 0), (0, 1), (1, 1), (1, 0))):
        v[:, k, 0] = xs[ii + di]
        v[:, k, 1] = xs[jj + dj]
        v[:, k, 2] = Z[dj, di][jj, ii]
    quads.append(v)
    normals.append(np.tile(np.array([0.0, 0.0, 1.0]), (len(jj), 1)))
    # the falls' faces: between a cell and its east / north neighbour where their edges do not meet
    for axis in (0, 1):
        if axis == 0:                                   # A = (j, i), B = (j, i + 1): the edge x = xs[i + 1]
            A, B = (slice(None), slice(0, n - 1)), (slice(None), slice(1, n))
            za = (Z[0, 1][A], Z[1, 1][A])
            zb = (Z[0, 0][B], Z[1, 0][B])
        else:                                           # A = (j, i), B = (j + 1, i): the edge y = xs[j + 1]
            A, B = (slice(0, n - 1), slice(None)), (slice(1, n), slice(None))
            za = (Z[1, 0][A], Z[1, 1][A])
            zb = (Z[0, 0][B], Z[0, 1][B])
        both = wet[A] & wet[B]
        gap = both & ((np.abs(za[0] - zb[0]) > 0.01) | (np.abs(za[1] - zb[1]) > 0.01))
        j2, i2 = np.nonzero(gap)
        if len(j2) == 0:
            continue
        a0, a1, b0, b1 = za[0][j2, i2], za[1][j2, i2], zb[0][j2, i2], zb[1][j2, i2]
        v = np.zeros((len(j2), 4, 3))
        if axis == 0:
            x = xs[i2 + 1]
            y0, y1 = xs[j2], xs[j2 + 1]
            for k, (yy, zz) in enumerate(((y0, a0), (y1, a1), (y1, b1), (y0, b0))):
                v[:, k, 0], v[:, k, 1], v[:, k, 2] = x, yy, zz
            nr = np.zeros((len(j2), 3))
            nr[:, 0] = np.where(a0 + a1 > b0 + b1, 1.0, -1.0)       # (facing the lower side)
        else:
            y = xs[j2 + 1]
            x0, x1 = xs[i2], xs[i2 + 1]
            for k, (xx, zz) in enumerate(((x0, a0), (x1, a1), (x1, b1), (x0, b0))):
                v[:, k, 0], v[:, k, 1], v[:, k, 2] = xx, y, zz
            nr = np.zeros((len(j2), 3))
            nr[:, 1] = np.where(a0 + a1 > b0 + b1, 1.0, -1.0)
        quads.append(v)
        normals.append(nr)
    v = np.concatenate(quads).astype(np.float32) * np.float32((100.0, -100.0, 100.0))
    nr = np.concatenate(normals).astype(np.float32) * np.float32((1.0, -1.0, 1.0))
    uv = (v[:, :, :2] / np.float32(400.0)).astype(np.float32)
    c = np.ones((len(v), 4, 3), np.float32)
    # (the baker's winding: the front of (0, 1, 2) is where (b - a) x (c - a) points away)
    flip = (np.cross(v[:, 1] - v[:, 0], v[:, 2] - v[:, 0]) * nr).sum(axis=1) > 0
    order = np.where(flip[:, None], np.array([0, 3, 2, 1]), np.array([0, 1, 2, 3]))
    v = np.take_along_axis(v, order[:, :, None], axis=1)
    uv = np.take_along_axis(uv, order[:, :, None], axis=1)
    out = os.path.join(ROOT, "Saved", cfg["name"])
    os.makedirs(out, exist_ok=True)
    path = os.path.join(out, "SM_%sWater2.bin" % cfg["name"])
    with open(path, "wb") as f:
        f.write(struct.pack("<i", 1))
        f.write(struct.pack("<ii", 0, len(v)))
        for arr in (v, nr, uv, c):
            f.write(np.ascontiguousarray(arr).tobytes())
    tops = len(jj)
    print("%s: the bodies' surface: %d quads (%d tops, %d of falls' faces; steps of %.0f cm and less are slopes) -> %s" % (
        name, len(v), tops, len(v) - tops, SMALL * 100, os.path.relpath(path, ROOT)))


def check(name, rec, layout):
    water = ~np.isnan(rec.w)
    dep = np.where(water, rec.w - rec.h, 0.0)
    dshore = ndimage.distance_transform_edt(water) * rec.cell
    wade = water & (dep <= WADE_MAX + 1e-3)
    between = water & (dep > WADE_MAX + 1e-3) & (dep < DEEP_MIN - 1e-3)
    print("%s: %d water cells; wading (<= %.0f cm) %d, deep %d, between %d; depths %s" % (
        name, water.sum(), WADE_MAX * 100, wade.sum(), (water & (dep >= DEEP_MIN - 1e-3)).sum(), between.sum(),
        ", ".join("%.0f cm x %d" % (v * 100, c) for v, c in zip(*np.unique(np.round(dep[water], 3), return_counts=True)) if c > 200)))
    bad = int(between.sum())
    # still water (the lake, the sea): one level over a large area; how far out its wading water reaches
    for lvl in np.unique(rec.w[water]):
        m = water & (rec.w == lvl)
        if m.sum() * rec.cell * rec.cell < 2500.0:
            continue
        lab, n = ndimage.label(m)
        sizes = ndimage.sum(np.ones(lab.shape), lab, np.arange(1, n + 1))
        big = lab == (1 + int(np.argmax(sizes)))
        if sizes.max() * rec.cell * rec.cell < 2500.0 or (dep[big] > 1.2).mean() < 0.4:
            continue                                                  # (a river's long pool, not a lake)
        # (the strip: the wading cells that lie beside this water's deep cells; a river's mouth is wading water further in)
        deep = big & ~wade
        beside = ndimage.distance_transform_edt(~deep) * rec.cell <= 0.75
        strip = dshore[big & wade & beside]
        p90 = float(np.percentile(strip, 90)) if strip.size else 0.0
        print("  still water at %.3f m (%.0f m2 of it deep): its wading strip's outer edge lies %.2f m from the waterline (the 90th percentile; %.2f m at most, at a river's mouth)" % (
            lvl, deep.sum() * rec.cell * rec.cell, p90, float(strip.max()) if strip.size else 0.0))
        bad += 1 if p90 > 1.5 else 0
    return bad


def main(argv):
    name = argv[0] if argv else "valley2"
    cfg = CFG[name]
    layout = json.load(open(os.path.join(SRC, cfg["layout"])))
    rec = Record(cfg)
    if "--check" in argv:
        return 1 if check(name, rec, layout) else 0
    out = dict(map=name, rivers={}, falls=[])
    lim = cfg["half"] + 40.0
    for nm, pts in (layout.get("rivers") or {}).items():
        inside = [p for p in pts if abs(p[0]) < lim and abs(p[1]) < lim]
        if len(inside) >= 2:
            out["rivers"][nm] = reach(inside, rec, out["falls"], nm)
    lk = layout.get("lake")
    if lk:
        out["lake"] = dict(level=lk["level"])
    wf = layout.get("falls")
    if wf and lk and lk.get("plunge"):
        # the great waterfall: from its lip towards the plunge pool
        lx, ly, lz = wf["lip"]
        dx, dy = lk["plunge"][0] - lx, lk["plunge"][1] - ly
        L = math.hypot(dx, dy) or 1.0
        width = min((math.hypot(p[0] - lx, p[1] - ly), p[3]) for pts in out["rivers"].values() for p in pts)[1]
        # (not a second time where the reach itself runs over the lip and its samples already found the fall)
        if not any(abs(f["height"] - wf["height"]) < 0.15 * wf["height"] and math.hypot(f["x"] - lx, f["y"] - ly) < 25.0 for f in out["falls"]):
          out["falls"].append(dict(reach="waterfall", x=round(lx, 2), y=round(ly, 2), top=lz, foot=round(lz - wf["height"], 3), height=wf["height"], width=round(width, 2),
                                 dir=[round(dx / L, 3), round(dy / L, 3)]))
    if layout.get("sea"):
        out["sea"] = layout["sea"]
    surface(name, rec, cfg)
    os.makedirs(os.path.join(SRC, "Water2"), exist_ok=True)
    path = os.path.join(SRC, "Water2", name + "_water2.json")
    json.dump(out, open(path, "w"), indent=1)
    print("%s: %d reaches (%s), %d falls in them (%s), lake %s, sea %s -> %s" % (
        name, len(out["rivers"]), ", ".join("%s %d" % (k, len(v)) for k, v in out["rivers"].items()), len(out["falls"]),
        ", ".join("%.2f" % f["height"] for f in out["falls"]), "at %.3f" % out["lake"]["level"] if "lake" in out else "none",
        "at %.2f" % out["sea"]["level"] if "sea" in out else "none", os.path.relpath(path, ROOT)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
