#!/usr/bin/env python3
"""Second-generation water: where the Water System's bodies of a map lie (the tools' Python: numpy).

    Tools/.venv/Scripts/python.exe Tools/ue59/water2_plan.py valley2 | highcliff | valley [--check]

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
           highcliff=dict(layout="highcliff.json", record="highcliff_terrain.npz", half=280.0, name="Highcliff"),
           perazim=dict(layout="perazim.json", record="perazim_terrain.npz", half=360.0, name="Perazim"),       # (Baal-Perazim, 11 Dec 2026)
           # (Lanternwick Vale, the map refresh of 10 Dec 2026: its one stream, whose level comes down in half-metre steps)
           valley=dict(layout="valley.json", record="valley_terrain.npz", half=320.0, name="Valley"))
SMALL = 0.3          # m: a step of the water's level this high or less is drawn as a slope, a higher one as a fall's face
CHUTE = 0.4          # m up and downstream of a fall's lip a river body's level changes over
FALL_ARC = 0.25      # a falling sheet's arc: its drop is FALL_ARC * (the way from the lip) ^ 2, m
RUN_MIN, RUN_MAX = 1.0, 4.5      # m: how far from the lip a sheet reaches its pool, at least and at most
APRON, APRON_LIFT = 2.0, 0.02       # m: how far from the water its surface goes on over sand at the water's own level, and how far over it
FILM, FILM_OVER, FILM_LIFT = 2.6, 0.26, 0.012       # m: the wet sand: how far from the water, how high over it, how far over the block's top its film lies
WADE_MAX, DEEP_MIN = 0.75, 1.0
FLANK_MAX = 2.5      # m: a sheet no higher than this over a bank beside it rounds down onto the bank (a taller one's side is free)
TUCK = 0.3           # m: how far the surface goes on into ground that stands over it (its edge is then inside the bank)
SKIRT = 1.2          # m: how far under a falling sheet's edge its side goes down (the water's body where it meets its bank)
STREAM_WIDTH = 5.5   # m: the width given to a plan's single stream (its spray's width; the surface is the record's own)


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
    format). ONE CONTINUOUS SURFACE (the owner, 10 Dec 2026: "the water still looks blocky ... where the river drops it
    should run as a continuous sloped surface: rapids, smooth cascades, or a real falling sheet. No stair of translucent
    cubes"). The game's truth stays the block sheet (a level a cell, upright steps); this is only what is drawn:

      a fall     (a step of the level of more than SMALL) is a sheet of water leaving the lip and coming down to the
                 lower pool in an arc, over the lower pool's own cells: z = top - (top - low) * (d / run) ^ 2, d the way
                 through the water from the lip, run = sqrt(height / FALL_ARC) (a 1.25 m drop comes down over 2.2 m, a
                 rapid; the great waterfall over RUN_MAX). The upper pool is level to its lip.
      the many small steps a reach comes down by (12.5 cm) and the cells' corners: every corner of the grid has one
                 height, the mean of the wet cells round it after a light smoothing, so there is no upright face and no
                 seam anywhere, and a fall across the blocks' diagonal is a slope, not a zigzag of faces
      a skirt    where a sheet stands over its own pool at a bank (a dry cell beside it), an upright quad from the sheet
                 down to the pool, so that the sheet is a body of white water and not a film seen from the side
    The vertex normals are the surface's own (smooth): the material lays white water on what is steep.
    Returns each wet cell's drawn height (m) and how far the sheets run (for the spray's places)."""
    import struct
    w = rec.w.astype(np.float64)
    wet = ~np.isnan(w)
    n = rec.n
    cell = rec.cell
    lvl = np.where(wet, w, 0.0)
    # ---- the falls: from every lower cell beside a higher one (the lip), through the lower water
    BIG = 1e9
    dist = np.full(w.shape, BIG)
    top = np.zeros(w.shape)
    low = np.zeros(w.shape)
    nb = [(0, 1, 1.0), (0, -1, 1.0), (1, 0, 1.0), (-1, 0, 1.0), (1, 1, 1.4142), (1, -1, 1.4142), (-1, 1, 1.4142), (-1, -1, 1.4142)]

    def shifted(a, dj, di, fill):
        out = np.full(a.shape, fill, a.dtype)
        js, jd = (slice(dj, None), slice(0, n - dj)) if dj > 0 else ((slice(0, n + dj), slice(-dj, None)) if dj < 0 else (slice(None), slice(None)))
        is_, id_ = (slice(di, None), slice(0, n - di)) if di > 0 else ((slice(0, n + di), slice(-di, None)) if di < 0 else (slice(None), slice(None)))
        out[jd, id_] = a[js, is_]            # out[j, i] = a[j + dj, i + di]
        return out

    for dj, di, step in nb[:4]:
        up = shifted(lvl, dj, di, 0.0)
        upwet = shifted(wet, dj, di, False)
        lip = wet & upwet & (up - lvl > SMALL + 1e-6)
        better = lip & ((up > top) | (dist > 0.5 * cell))
        dist = np.where(better, 0.5 * cell, dist)
        top = np.where(better, np.maximum(up, np.where(dist < BIG, top, 0.0)), top)
        low = np.where(better, lvl, low)
    reach = int(RUN_MAX / cell) + 2
    for _ in range(reach):
        changed = False
        for dj, di, step in nb:
            dn = shifted(dist, dj, di, BIG) + step * cell
            tn = shifted(top, dj, di, 0.0)
            ln = shifted(low, dj, di, 0.0)
            # (through the water of the lower pool only: cells no higher than the sheet's own top, never the upper pool's)
            ok = wet & (dn < dist - 1e-9) & (lvl < tn - SMALL) & (dn < BIG * 0.5)
            if ok.any():
                changed = True
                dist = np.where(ok, dn, dist)
                top = np.where(ok, tn, top)
                low = np.where(ok, ln, low)
        if not changed:
            break
    height = np.maximum(top - low, 0.0)
    run = np.clip(np.sqrt(height / FALL_ARC), RUN_MIN, RUN_MAX)
    t = np.clip(dist / np.maximum(run, 1e-6), 0.0, 1.0)
    sheet = np.where((dist < BIG * 0.5) & (dist < run), top - (top - lvl) * t * t, lvl)
    z = np.where(wet, np.maximum(lvl, sheet), np.nan)
    # ---- the wet sand (the owner, 10 Dec 2026: "a darker wet-sand band sits above the waterline and follows the wash"):
    # the dry ground that lies at the water's own level or up to FILM_OVER over it, within FILM of the water, gets a film
    # of the same material lying on it (a quad a cell, a finger over the block's top). The material knows a film by its
    # vertex colour (red 0; green how high over the water it lies): it darkens the sand under it, gives it a wet sheen
    # and lets each wave's lace run over it. A river's banks stand a quarter of a metre over the water: none there.
    far, (nj, ni) = ndimage.distance_transform_edt(~wet, return_indices=True)
    near = lvl[nj, ni]
    over = rec.h - near
    # (a beach's low sand as far as FILM from the water; a bank that stands higher only its edge, one block)
    film = (~wet) & (far * cell <= np.where(over <= 0.14, FILM, 0.55)) & (over >= -0.005) & (over <= FILM_OVER + 1e-6)
    # ---- the wash's sand (10 Dec 2026, second pass: "a darker, glossier band of sand above the waterline should follow
    # the wash in and out, with a thin broken white foam line at the water's edge"): a beach's first metre lies at the
    # water's own level (the plans' beach_rise), and the water's surface goes on over it. The material lifts and lowers
    # the water near a still shore, so there a thin sheet of it runs up over that sand and back, foam at its edge, and
    # the film under it is the wet sand it leaves.
    apron = (~wet) & (far * cell <= APRON) & (np.abs(over) <= 0.005)
    # ---- a sheet's flanks (10 Dec 2026, later; the owner, of the great fall's side: "no flat vertical face, and no box
    # edge ... rounds down onto it"): a falling sheet near a bank that lies UNDER it comes down to that bank's top (or to
    # its pool) as it nears it, over a width that grows with the height (half a metre for a weir, 2 m for a great fall):
    # a rounded flank of white water, where a level edge stood over an upright skirt. (The shoulders below finish it at
    # the very edge.) And beside rock that stands OVER it (a cliff, the pillars at a fall's head) its last cell hangs a
    # little lower, raggedly, cell by cell: an edge that clings to the rock, not a cut plane.
    gnear = rec.h.astype(np.float64)[nj, ni]
    tgt = np.maximum(lvl, gnear + 0.02)
    ovr = np.where(wet, z - tgt, 0.0)
    # (only a sheet up to FLANK_MAX over that bank: a great fall in a narrow gorge, Highcliff's, stands 30 m over the
    # gorge's floor on both sides and would come down to it everywhere. Its sides are free: see the free edge below)
    flank = wet & (ovr > 0.06) & (ovr <= FLANK_MAX + 1.0) & (gnear < z)
    tf = np.clip((far * cell - 0.5 * cell) / np.clip(ovr * 0.8, 0.5, 2.0), 0.0, 1.0)
    # (fading out over the last metre of height, so the flank runs into the free edge above it without a step)
    fw = np.clip(FLANK_MAX + 1.0 - ovr, 0.0, 1.0)
    z = np.where(flank, z + (tgt + ovr * tf * tf * (3.0 - 2.0 * tf) - z) * fw, z)
    cling = wet & (z - lvl > 0.3) & ((gnear >= z) | (ovr > FLANK_MAX)) & (far <= 1.5)
    ragged = np.random.default_rng(7).random(w.shape)
    z = np.where(cling, z - ragged * 0.35 * np.clip(z - lvl, 0.0, 1.0), z)
    free = wet & (ovr > FLANK_MAX) & (gnear < z)
    inland = np.where(wet, 0.0, far * cell)             # (m from the water, for the wash's front: the corners' mean below)
    wet = wet | apron
    # ---- a great fall's free edge (where the ground beside it lies far under it: Highcliff's 34 m fall, whose alcove
    # opens upwards): no skirt (it was a cut plane 1.2 m tall down each side), and the sheet's outline is broken: here
    # and there it reaches a cell or two further out, a little lower, so the edge is ragged and thin as falling water's is
    Hd0 = rec.h.astype(np.float64)
    src_m, rr = free, np.random.default_rng(11)
    strands = 0
    for _ in range(2):
        add = np.zeros(w.shape, bool)
        zn = np.zeros(w.shape)
        zf = np.where(wet, np.nan_to_num(z), 0.0)
        pick = rr.random(w.shape) < 0.55
        for dj, di, _s in nb[:4]:
            ok = (~wet) & (~add) & shifted(src_m, dj, di, False) & (Hd0 < shifted(zf, dj, di, 0.0) - 0.6) & pick
            zn = np.where(ok, shifted(zf, dj, di, 0.0) - 0.15 - 0.45 * ragged, zn)
            add |= ok
        wet = wet | add
        lvl = np.where(add, Hd0 + 0.02, lvl)
        z = np.where(add, np.maximum(zn, Hd0 + 0.02), z)
        src_m = add
        strands += int(add.sum())
    # (a finger over the sand, and over the film that lies on it: the sheet does not rise and fall, its front runs
    # in and out in the material, by how far inland each point of it is: the vertex colour's green; blue 0 says "the wash")
    lvl = np.where(apron, near + APRON_LIFT, lvl)
    z = np.where(apron, near + APRON_LIFT, z)
    # ---- a light smoothing among the wet cells (the small steps, the lips' corners, the diagonal falls' zigzag)
    zw = np.where(wet, z, 0.0)
    for _ in range(2):
        num = ndimage.uniform_filter(zw, 3, mode="constant") * 9.0
        den = ndimage.uniform_filter(wet.astype(np.float64), 3, mode="constant") * 9.0
        sm = num / np.maximum(den, 1e-9)
        # (never under the cell's own level by more than a hand: the water must not sink into its bed or leave its bank dry)
        zw = np.where(wet, np.maximum(sm, lvl - 0.04), 0.0)
    z = np.where(wet, zw, np.nan)
    # ---- the corners: the mean of the wet cells round each
    P = np.pad(np.where(wet, z, 0.0), 1)
    W = np.pad(wet.astype(np.float64), 1)
    cs = P[0:n + 1, 0:n + 1] + P[0:n + 1, 1:n + 2] + P[1:n + 2, 0:n + 1] + P[1:n + 2, 1:n + 2]
    cw = W[0:n + 1, 0:n + 1] + W[0:n + 1, 1:n + 2] + W[1:n + 2, 0:n + 1] + W[1:n + 2, 1:n + 2]
    corner = cs / np.maximum(cw, 1.0)                       # (n + 1, n + 1): corner (j, i) at (xs[i], xs[j])
    # (a corner on a bank: its dry side has no say, so the water meets the bank at the wet cells' height)
    # ---- the shoulders (10 Dec 2026, the owner, of a fall's side: "the edge is also cut off ... the water should expand
    # and react naturally"): where a sheet stands over its pool beside a bank that lies no more than SKIRT under it, its
    # edge comes down to the bank's top (or to the pool, where the bank is lower) within its own last cell: white water
    # rounding down onto the bank, by the material's slope. It was a level edge with an upright quad under it (the
    # skirt): a flat pale face with straight edges, at every fall of the rivers. A corner the upper pool shares (the
    # lip's own end) stays: the pool is level to its lip. A sheet higher than SKIRT over its bank keeps its skirt.
    cap = np.full(corner.shape, np.inf)
    PL = np.pad(np.where(wet, lvl, -np.inf), 1, constant_values=-np.inf)
    cmax = np.maximum.reduce([PL[0:n + 1, 0:n + 1], PL[0:n + 1, 1:n + 2], PL[1:n + 2, 0:n + 1], PL[1:n + 2, 1:n + 2]])
    jw, iw = np.nonzero(wet)
    shoulders = 0
    for dj, di, _ in nb[:4]:
        dry = ~shifted(wet, dj, di, False)[jw, iw]
        bank = np.maximum(lvl[jw, iw], shifted(rec.h.astype(np.float64), dj, di, -1e9)[jw, iw] + 0.02)
        if di != 0:
            cc = ((jw, iw + (1 if di > 0 else 0)), (jw + 1, iw + (1 if di > 0 else 0)))
        else:
            cc = ((jw + (1 if dj > 0 else 0), iw), (jw + (1 if dj > 0 else 0), iw + 1))
        for cj_, ci_ in cc:
            over_ = corner[cj_, ci_] - bank
            sel = dry & (over_ > 0.06) & (over_ <= SKIRT) & (cmax[cj_, ci_] - 0.04 <= bank)
            np.minimum.at(cap, (cj_[sel], ci_[sel]), bank[sel])
            shoulders += int(sel.sum())
    corner = np.minimum(corner, cap)
    # (the slope from the WET corners only: both neighbours where both are wet, the one that is where only one is. Until
    # the map refresh of 10 Dec 2026 a corner beside a dry one was taken as level: a tall fall's two edge columns then had
    # normals straight up on a face that stands at 85 degrees, and the material, whose white water is by slope, drew them
    # as level clear water over the dark rock: the jagged dark strip down each side of Highcliff's 34 m fall)
    valid = cw > 0

    def slope_along(axis):
        f, b = np.roll(corner, -1, axis), np.roll(corner, 1, axis)
        vf, vb = np.roll(valid, -1, axis) & valid, np.roll(valid, 1, axis) & valid
        last = [slice(None), slice(None)]
        first = [slice(None), slice(None)]
        last[axis], first[axis] = -1, 0
        vf[tuple(last)] = False                              # (no wrap round the map's edge)
        vb[tuple(first)] = False
        return np.where(vf & vb, (f - b) / (2.0 * cell), np.where(vf, (f - corner) / cell, np.where(vb, (corner - b) / cell, 0.0)))

    gy, gx = slope_along(0), slope_along(1)
    nl = np.sqrt(gx * gx + gy * gy + 1.0)
    cn = np.stack([-gx / nl, -gy / nl, 1.0 / nl], axis=-1)
    xs = -rec.half + np.arange(n + 1) * cell
    jj, ii = np.nonzero(wet)
    quads, normals = [], []
    v = np.zeros((len(jj), 4, 3))
    nr = np.zeros((len(jj), 4, 3))
    for k, (dj, di) in enumerate(((0, 0), (0, 1), (1, 1), (1, 0))):
        v[:, k, 0] = xs[ii + di]
        v[:, k, 1] = xs[jj + dj]
        v[:, k, 2] = corner[jj + dj, ii + di]
        nr[:, k] = cn[jj + dj, ii + di]
    quads.append(v)
    normals.append(nr)
    # (the wash's sand: each corner's distance inland, the mean of the four cells round it)
    PI_ = np.pad(inland, 1, mode="edge")
    cin = (PI_[0:n + 1, 0:n + 1] + PI_[0:n + 1, 1:n + 2] + PI_[1:n + 2, 0:n + 1] + PI_[1:n + 2, 1:n + 2]) * 0.25
    acol = np.ones((len(jj), 4, 3), np.float32)
    am = apron[jj, ii]
    for k, (dj, di) in enumerate(((0, 0), (0, 1), (1, 1), (1, 0))):
        acol[am, k, 1] = np.clip(cin[jj[am] + dj, ii[am] + di] / APRON, 0.0, 1.0)
        acol[am, k, 2] = 0.0
    face = np.tile(np.array([0.0, 0.0, 1.0]), (len(jj), 1))
    # ---- the skirts: a sheet standing over its pool beside a dry cell
    skirts = 0
    for dj, di, _ in nb[:4]:
        dry = ~shifted(wet, dj, di, False)
        # (the two corners of cell (j, i) on that side)
        if di != 0:
            c0 = (jj, ii + (1 if di > 0 else 0)), (jj + 1, ii + (1 if di > 0 else 0))
        else:
            c0 = (jj + (1 if dj > 0 else 0), ii), (jj + (1 if dj > 0 else 0), ii + 1)
        za, zb = corner[c0[0]], corner[c0[1]]
        base = lvl[jj, ii]
        # (10 Dec 2026, later: only a skirt that reaches its pool or its bank within SKIRT. A taller one hung as a cut
        # plane down a great fall's free side: that edge is now the sheet's own, ragged)
        sel = dry[jj, ii] & ((za - base > 0.06) | (zb - base > 0.06)) & (
            np.minimum(za, zb) - SKIRT <= np.maximum(base, shifted(rec.h.astype(np.float64), dj, di, -1e9)[jj, ii])) & (np.abs(za - zb) <= SKIRT)
        if not sel.any():
            continue
        k = np.nonzero(sel)[0]
        sv = np.zeros((len(k), 4, 3))
        (ja, ia), (jb, ib) = (c0[0][0][k], c0[0][1][k]), (c0[1][0][k], c0[1][1][k])
        # (down to the pool, but no further than SKIRT under the sheet's own edge and never under the top of the dry
        # ground beside it: a skirt is the side of the water's body where it meets its bank. Until 10 Dec 2026 it went
        # down to the pool's level always: beside Highcliff's fall, whose alcove widens upwards, two flat curtains 34 m
        # tall stood in the open between the sheet and the rock)
        ground = shifted(rec.h.astype(np.float64), dj, di, -1e9)[jj, ii][k]
        foot = np.maximum.reduce([base[k] - 0.05, ground - 0.05, np.minimum(za[k], zb[k]) - SKIRT])
        for q, (jx, ix, zz) in enumerate(((ja, ia, za[k]), (jb, ib, zb[k]), (jb, ib, np.minimum(foot, zb[k])), (ja, ia, np.minimum(foot, za[k])))):
            sv[:, q, 0], sv[:, q, 1], sv[:, q, 2] = xs[ix], xs[jx], zz
        sn = np.zeros((len(k), 4, 3))
        sn[:, :, 0], sn[:, :, 1] = float(di), float(dj)
        quads.append(sv)
        normals.append(sn)
        fn = np.zeros((len(k), 3))
        fn[:, 0], fn[:, 1] = float(di), float(dj)
        face = np.concatenate([face, fn])
        skirts += len(k)
    # ---- the tuck (10 Dec 2026, later: "the surface tucks into or under the bank and pillar"): beside ground that
    # stands over it the surface goes on TUCK into that ground at its own height, so its edge lies inside the bank, the
    # cliff and the rock that faces them, and is never seen: no rim along a quay's wall, no cut where a sheet meets rock
    tucks = 0
    Hd = rec.h.astype(np.float64)
    for dj, di, _ in nb[:4]:
        dry = ~shifted(wet, dj, di, False)
        if di != 0:
            c0 = (jj, ii + (1 if di > 0 else 0)), (jj + 1, ii + (1 if di > 0 else 0))
        else:
            c0 = (jj + (1 if dj > 0 else 0), ii), (jj + (1 if dj > 0 else 0), ii + 1)
        za, zb = corner[c0[0]], corner[c0[1]]
        sel = dry[jj, ii] & (shifted(Hd, dj, di, -1e9)[jj, ii] > np.maximum(za, zb) + 0.03)
        if not sel.any():
            continue
        k = np.nonzero(sel)[0]
        (ja, ia), (jb, ib) = (c0[0][0][k], c0[0][1][k]), (c0[1][0][k], c0[1][1][k])
        tv = np.zeros((len(k), 4, 3))
        tn = np.zeros((len(k), 4, 3))
        for q, (jx, ix, zz, out_) in enumerate(((ja, ia, za[k], 0.0), (jb, ib, zb[k], 0.0), (jb, ib, zb[k], TUCK), (ja, ia, za[k], TUCK))):
            tv[:, q, 0], tv[:, q, 1], tv[:, q, 2] = xs[ix] + di * out_, xs[jx] + dj * out_, zz
            tn[:, q] = cn[jx, ix]
        quads.append(tv)
        normals.append(tn)
        face = np.concatenate([face, np.tile(np.array([0.0, 0.0, 1.0]), (len(k), 1))])
        tucks += len(k)
    nwater = sum(len(q) for q in quads)
    fj, fi = np.nonzero(film)
    fv = np.zeros((len(fj), 4, 3))
    for k, (dj, di) in enumerate(((0, 0), (0, 1), (1, 1), (1, 0))):
        fv[:, k, 0] = xs[fi + di]
        fv[:, k, 1] = xs[fj + dj]
        fv[:, k, 2] = rec.h[fj, fi] + FILM_LIFT
    quads.append(fv)
    fn = np.zeros((len(fj), 4, 3))
    fn[:, :, 2] = 1.0
    normals.append(fn)
    face = np.concatenate([face, np.tile(np.array([0.0, 0.0, 1.0]), (len(fj), 1))])
    v = np.concatenate(quads).astype(np.float32) * np.float32((100.0, -100.0, 100.0))
    nr = np.concatenate(normals).astype(np.float32) * np.float32((1.0, -1.0, 1.0))
    face = face.astype(np.float32) * np.float32((1.0, -1.0, 1.0))
    uv = (v[:, :, :2] / np.float32(400.0)).astype(np.float32)
    c = np.ones((len(v), 4, 3), np.float32)
    c[:len(jj)] = acol
    # (a film's vertex colour: red 0, green how high over the water it lies, 0 .. 1 over FILM_OVER)
    c[nwater:, :, 0] = 0.0
    c[nwater:, :, 1] = np.clip(over[fj, fi] / FILM_OVER, 0.0, 1.0)[:, None]
    # (the baker's winding: the front of (0, 1, 2) is where (b - a) x (c - a) points away)
    flip = (np.cross(v[:, 1] - v[:, 0], v[:, 2] - v[:, 0]) * face).sum(axis=1) > 0
    order = np.where(flip[:, None], np.array([0, 3, 2, 1]), np.array([0, 1, 2, 3]))
    v = np.take_along_axis(v, order[:, :, None], axis=1)
    uv = np.take_along_axis(uv, order[:, :, None], axis=1)
    nr = np.take_along_axis(nr, order[:, :, None], axis=1)
    out = os.path.join(ROOT, "Saved", cfg["name"])
    os.makedirs(out, exist_ok=True)
    path = os.path.join(out, "SM_%sWater2.bin" % cfg["name"])
    with open(path, "wb") as f:
        f.write(struct.pack("<i", 1))
        f.write(struct.pack("<ii", 0, len(v)))
        for arr in (v, face, uv, c):
            f.write(np.ascontiguousarray(arr).tobytes())
    # (the baker's file holds a normal a quad; the surface's own, one a vertex, go beside it: build_valley.bake reads them)
    with open(os.path.join(out, "SM_%sWater2.vn.bin" % cfg["name"]), "wb") as f:
        f.write(np.ascontiguousarray(nr).tobytes())
    tops = len(jj)
    raised = wet & (z - lvl > 0.05)
    steep = float(np.degrees(np.arccos(np.clip(cn[..., 2][cw > 0].min(), 0.0, 1.0))))
    print("%s: the bodies' surface: %d quads (%d of the water, %d of them the wash's sand, %d skirts at a sheet's sides, %d corners rounded down onto a bank, %d cells of a sheet's flank, %d tucked into the bank, %d strands at a great fall's free edge, %d of wet sand's film); %d cells under a falling sheet, the steepest %.0f degrees; no upright face -> %s" % (
        name, len(v), tops, int(apron.sum()), skirts, shoulders, int(flank.sum()), tucks, strands, len(fj), int(raised.sum()), steep, os.path.relpath(path, ROOT)))
    return z, run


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
    if not out["rivers"] and layout.get("stream"):
        # (a plan with one stream and no reaches: Lanternwick Vale. Its line, sampled every 2 m; the level is the record's)
        pts, dense = layout["stream"], []
        for (a, b) in zip(pts[:-1], pts[1:]):
            n = max(1, int(math.hypot(b[0] - a[0], b[1] - a[1]) / 2.0))
            dense += [(a[0] + (b[0] - a[0]) * k / n, a[1] + (b[1] - a[1]) * k / n) for k in range(n)]
        samples = [[x, y, rec.level(x, y), STREAM_WIDTH] for (x, y) in dense if abs(x) < cfg["half"] and abs(y) < cfg["half"] and rec.level(x, y) is not None]
        out["rivers"]["stream"] = reach(samples, rec, out["falls"], "stream")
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
    for f in out["falls"]:
        # (where its sheet meets the lower pool: the spray's and the churn's place)
        f["run"] = round(float(np.clip(math.sqrt(f["height"] / FALL_ARC), RUN_MIN, RUN_MAX)), 2) if f["height"] > SMALL else 0.0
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
