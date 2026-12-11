#!/usr/bin/env python3
"""The plan of Valley V2, "Lanternwick Falls" (/Game/Maps/L_ValleyV2, map key valley2), after the owner's concept picture:
an oval clearing in a dense forest; in the north a cliff band with a tall waterfall into a lake; the river leaves the
lake southward, splits into two arms round a central island (ruins on its knoll) and leaves through the south edge;
three bridges; two bases on a diagonal (south-west, north-east); two round stepped quarries (west, east).

    python Tools/ue59/valley2_plan.py [--preview out.png] [--walk] [--no-mesh]

Run with the tools' Python (numpy, scipy, Pillow). Valley V1 (valley_plan.py, L_Valley) is not touched: this plan
imports its block mesher, noise and helpers, and writes its own set:
  SourceArt/valley2.json            the layout: buildings, props, markers, teams, camera, rivers, lake
  SourceArt/valley2_terrain.npz     heights, surfaces, water, moisture (the record of the ground)
  SourceArt/Valley2/T_Valley2Mask.png  the ecology's densities (R trees, G cover, B rocks, A moisture): a record
  Saved/Valley2/*.bin               the block meshes' quads a chunk (Tools/ue59/build_valley.py bakes them, VALLEY='Valley2')
  Saved/Valley2/scatter.json, .f32  every tree, bush, tuft, flower and boulder (Tools/ue59/valley2_forest.py)

Metres, +X east, +Y north, +Z up. Docs/UE59/VALLEY_V2.md says how it is made and why.
"""
import json
import math
import os
import sys

import numpy as np
from scipy import ndimage, sparse
from scipy.sparse import csgraph
from scipy.spatial import cKDTree

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import valley_plan as VP  # noqa: E402  (V1's module: only its functions are used; nothing of it is written)
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "redesign"))
import walkways as WK  # noqa: E402  (the decks' and paths' rules: Tools/redesign/walkways.py)
from valley_plan import (HALF, CELL, SLAB, CHUNK, GRASS, DIRT, STONE, GRAVEL, MOSSY, COBBLE, LEAVES, PATH, FARLEAF, SLOTS,  # noqa: E402
                         slabs, noise, fbm, smooth, chaikin, Quads, mesh_chunk, water_quads, write_quads, seams, canopy, relief, pad_weight, mine_frame)

ROOT, SRC = VP.ROOT, VP.SRC
OUT = os.path.join(ROOT, "Saved", "Valley2")
NAME = "Valley2"                                   # meshes are SM_Valley2*
N = int(2 * HALF / CELL)
STEP = 1.5                                         # a terrace: a bench and a stone face of a block and a half
SUN = (0.5, -0.87)                                 # towards the sun on the ground (the south-east), as V1's relief()


def gauss(a, sigma):
    return ndimage.gaussian_filter(np.asarray(a, np.float64), sigma, mode="nearest")


def P(px, py):
    """A pixel of the concept picture (1672 x 941, seen obliquely from the south) -> the world."""
    return ((px - 836.0) * 0.38, (470.0 - py) * 0.62)


def hash01(i, j, seed):
    return VP._hash(np.asarray(i), np.asarray(j), seed)


def lobe(theta, seed, amps=(0.10, 0.08, 0.05)):
    """An irregular outline: 1 + harmonics 2, 3 and 5 with hashed phases, normalised so the area is conserved."""
    ph = [6.2832 * float(hash01(np.int64(seed), np.int64(k), 77)) for k in (2, 3, 5)]
    r = 1.0 + sum(a * np.sin(k * theta + p) for a, k, p in zip(amps, (2, 3, 5), ph))
    return r / math.sqrt(1.0 + sum(a * a for a in amps) / 2.0)


# ------------------------------------------------------------------ the land's levels: (x, y, bench level) control points
# Shepard interpolation (inverse distance to the 4th, softened by R0) gives flats near the points and smooth saddles
# between; the terraces are then cut from it. A bench level L is written L + 0.6 (the middle of its bench).
_L = [  # south basin
      (-210, -160, 6.0), (-270, -215, 6.0), (-150, -205, 6.0), (-255, -110, 6.0), (-120, -250, 4.5), (-60, -240, 4.5), (-50, -290, 4.5),
      (50, -240, 4.5), (60, -290, 4.5), (120, -230, 6.0), (190, -215, 7.5), (260, -190, 9.0), (150, -160, 6.0), (202, -162, 7.5), (272, -250, 9.0),
      # the west bank and the west quarry's shelf
      (-165, -95, 6.0), (-190, -45, 9.0), (-242, -22, 12.0), (-295, -60, 12.0), (-185, 10, 10.5), (-160, 45, 12.0), (-290, 40, 15.0),
      (-230, -80, 10.5), (-270, 20, 13.5), (-215, 35, 12.0),
      # the north-west plateaus
      (-219, 81, 15.0), (-265, 125, 16.5), (-175, 115, 13.5), (-125, 100, 12.0), (-98, 128, 10.5), (-150, 160, 15.0), (-225, 185, 18.0),
      (-190, 150, 16.5), (-122, 150, 12.0), (-262, 82, 16.5),
      # behind the falls (the scarp adds its height to these)
      (-100, 230, 12.0), (0, 215, 12.0), (-200, 265, 15.0), (100, 255, 13.5), (-55, 275, 12.0), (0, 300, 13.5),
      # the north-east plateaus and the base
      (-12, 150, 10.5), (35, 135, 10.5), (95, 150, 13.5), (150, 115, 13.5), (214, 176, 18.0), (262, 222, 18.0), (160, 225, 18.0), (275, 125, 18.0), (120, 205, 16.5),
      (62, 172, 13.5), (132, 168, 16.5), (182, 118, 16.5), (108, 98, 12.0),
      # the east bank and the east quarry's shelf
      (150, 45, 12.0), (236, 28, 15.0), (292, 45, 16.5), (185, -30, 10.5), (140, -70, 7.5), (255, -75, 12.0), (130, -110, 6.0),
      (215, -38, 12.0), (272, -20, 15.0), (192, -92, 9.0), (232, -132, 10.5), (136, 18, 10.5),
      # the island (its knoll is a blob on top)
      (-8, 66, 10.5), (-65, 35, 10.5), (45, 48, 10.5), (-100, -5, 9.0), (60, -10, 9.0), (-95, -60, 7.5), (75, -60, 7.5), (-45, -125, 6.0), (40, -120, 6.0), (0, -165, 4.5),
      # the forest rim
      (-320, -320, 9.0), (-320, -150, 10.5), (-320, 0, 15.0), (-320, 160, 19.5), (-320, 320, 21.0), (-160, 320, 15.0), (160, 320, 18.0), (320, 320, 21.0),
      (320, 160, 19.5), (320, 0, 18.0), (320, -160, 13.5), (320, -320, 10.5), (160, -320, 7.5), (0, -320, 4.5), (-160, -320, 7.5)]
LEVELS = np.array([(x, y, z + 0.6) for (x, y, z) in _L], np.float64)
R0 = 22.0
KNOLL = (5.0, -2.0, 40.0, 6.0)                     # the island's knoll: x, y, radius, height
# the falls' scarp: the line y = SCARP(x) and how high the land north of it stands over the land south of it
SCARP_X = np.array([-320, -200, -150, -110, -80, -55, -30, 0, 40, 90, 130, 170, 320], np.float64)
SCARP_Y = np.array([140, 150, 170, 180, 178, 179, 175, 168, 166, 178, 200, 215, 240], np.float64)
SCARP_H = 13.5
LAKE = (-55.0, 150.0, 40.0, 27.0)                  # the lake: x, y, radii
PLUNGE = (-55.0, 177.0, 8.0)                       # the plunge pool's alcove in the cliff, under the falls


def scarp(X, Y):
    """0..1: north of the falls' cliff line (a sheer step, 3 m wide, wandering); the height the land north of it
    carries (13.5 m behind the lake, stepping down 4.5 m at a time on either side: plateaus, not one long ramp); and
    the metres north of the line."""
    xw = X + 8.0 * (noise(Y, X * 0.0, 31.0, 302) - 0.5) * 2.0
    wide = 1.5 + 22.0 * smooth(Y - np.interp(X, SCARP_X, SCARP_Y), 8.0, 40.0)        # (sheer at the cliff line, ramps behind it: the top can be walked onto)
    up = lambda x0: smooth(xw, x0 - wide, x0 + wide)
    west = (up(-185.0) + up(-150.0) + up(-118.0)) / 3.0
    east = 1.0 - (up(40.0) + up(78.0) + up(118.0)) / 3.0
    amp = SCARP_H * np.maximum(west * east, smooth(Y, 300.0, 420.0))
    away = 1.0 - np.exp(-((X - PLUNGE[0]) / 16.0) ** 2)               # (at the falls the line is where SCARP_Y puts it, and sheer)
    line = np.interp(X, SCARP_X, SCARP_Y) + away * (5.0 * (noise(X, Y, 23.0, 301) - 0.5) + 9.0 * (noise(X, Y * 0.0, 64.0, 303) - 0.5))
    sd = Y - line
    # the face in three tiers with ledges between (0 to 4.5 m deep, so here sheer and there stepped)
    led = away * 4.5
    xq = np.floor(X / 6.0)                                            # (in buttresses 6 m wide: a ledge is level along its face)
    l1 = np.round(led * smooth(hash01(xq, xq * 0.0, 304), 0.25, 0.8) / 1.5) * 1.5
    l2 = np.round(led * smooth(hash01(xq, xq * 0.0, 305), 0.25, 0.8) / 1.5) * 1.5
    s = (smooth(sd, -0.4, 0.4) + smooth(sd - l1, -0.4, 0.4) + smooth(sd - l1 - l2, -0.4, 0.4)) / 3.0
    return s, amp, sd


def base(X, Y):
    """The smooth land before terraces, water and paths, anywhere (the lands round the map continue it)."""
    X, Y = np.asarray(X, np.float64), np.asarray(Y, np.float64)
    num = np.zeros(X.shape)
    den = np.zeros(X.shape)
    for (px, py, pz) in LEVELS:
        w = 1.0 / ((X - px) ** 2 + (Y - py) ** 2 + R0 * R0) ** 2
        num += w * pz
        den += w
    h = num / den
    kx, ky, kr, kh = KNOLL
    h = h + kh * np.exp(-((X - kx) ** 2 + (Y - ky) ** 2) / (kr * kr))
    s, amp, _ = scarp(X, Y)
    h = h + s * amp
    h = h + 3.2 * (fbm(X, Y, 70.0, 211, 3) - 0.5)                      # the contours wander
    return h


def lake_sdf(X, Y):
    """Metres from the lake's shore (< 0 in the water): a lobed oval and the plunge pool's alcove."""
    cx, cy, rx, ry = LAKE
    th = np.arctan2(Y - cy, X - cx)
    rho = np.hypot((X - cx) / rx, (Y - cy) / ry) / lobe(th, 5, (0.07, 0.06, 0.04))
    a = (rho - 1.0) * ry
    b = np.hypot(X - PLUNGE[0], Y - PLUNGE[1]) - PLUNGE[2]
    return np.minimum(a, b)


def clearing_sdf(X, Y):
    """Metres from the clearing's edge (< 0 inside): a lobed superellipse, its edge broken by noise."""
    th = np.arctan2(Y + 5.0, X)
    rho = (np.abs(X / 302.0) ** 2.3 + np.abs((Y + 5.0) / 290.0) ** 2.3) ** (1.0 / 2.3) / lobe(th, 9, (0.05, 0.045, 0.035))
    return (rho - 1.0) * 290.0 + 22.0 * (fbm(X, Y, 42.0, 221, 2) - 0.5) * 2.0


# ------------------------------------------------------------------ the river: reaches, downstream order
REACH = dict(
    upper=dict(pts=[(-230, 760), (-190, 560), (-150, 430), (-132, 372), (-118, 330), (-100, 285), (-80, 245), (-64, 218), (-56, 200), (-55, 172)], w=4.2, depth=0.6),
    stem_n=dict(pts=[(-36, 138), (-27, 131), (-17, 115), (-12, 99), (-10, 86)], w=5.4, depth=0.9),
    arm_w=dict(pts=[(-10, 86), (-28, 74), (-55, 58), (-92, 40), (-126, 14), (-143, -19), (-139, -56), (-112, -93), (-74, -130), (-33, -162), (-2, -188)], w=5.8, depth=1.0),
    arm_e=dict(pts=[(-10, 86), (12, 78), (45, 72), (80, 52), (100, 20), (106, -30), (106, -68), (85, -105), (45, -143), (14, -172), (-2, -188)], w=5.8, depth=1.0),
    stem_s=dict(pts=[(-2, -188), (-6, -217), (0, -250), (6, -290), (10, -330), (8, -420), (-10, -600), (20, -800)], w=7.0, depth=1.1),
)
# (tip: the concept's path from the north bridge onto the island: a short crossing of the east arm's head, so the
# north-east base is not 250 m further from the island than the south-west one)
BRIDGE_AT = dict(north=("stem_n", (-13.0, 101.0)), west=("arm_w", (-112.0, -93.0)), east=("arm_e", (85.0, -105.0)), tip=("arm_e", (24.0, 77.0)))
BRIDGE_SCALE = 1.25                                # SM_ValleyBridge (12.5 m) a quarter larger: the river is wider than V1's stream
BRIDGE_LEN, DECK = 12.5 * BRIDGE_SCALE, 1.5        # the span, and the deck over the water
DS = 0.5
# TECHNIQUE 1, the stepped bed (pool and drop): reaches no steeper than REACH_SLOPE, the rest of the drop in falls
REACH_SLOPE, MAX_STEP, MIN_STEP, FALL_SPACING = 0.004, 1.25, 0.625, 40.0
# the wading contract (9 Dec 2026): a river's bed lies 25 cm under the water at its edge and WADE_BED more in the middle;
# a plunge pool POOL_BED deeper than that; wading water is WADE_MAX deep at most, deep water DEEP_MIN at least; a lake's
# shore has a wading strip WADE_STRIP wide
WADE_BED, POOL_BED, WADE_MAX, DEEP_MIN, WADE_STRIP = 0.5, 0.5, 0.75, 1.25, 1.0
# THE SHORE'S TAPER IS IN THE GROUND (the owner, 10 Dec 2026: "the seabed near shore descends gradually ... in quarter and
# half slab steps over several metres"): the lake's bed, a column of half a metre after another from the waterline. The
# wading water (75 cm) is 4 m wide and the bed goes on down without a drop; under the great fall it is deep as it was.
SHORE_BED = (0.125, 0.125, 0.25, 0.25, 0.375, 0.5, 0.625, 0.75, 0.875, 1.0, 1.125, 1.25)


def shore_depth(dshore):
    col = np.clip(np.ceil(dshore / 0.5 - 1e-6).astype(int), 1, len(SHORE_BED))
    return np.array(SHORE_BED)[col - 1]
BANK = 1.0                                         # the water lies this far under the land it runs through
# TECHNIQUE 3, meanders from curl noise
CURL_TILE, CURL_AMOUNT = 120.0, 15.0                 # (the amount: at most a quarter of the tiling)
# TECHNIQUE 4, banks laid back: shoulder = max(SHOULDER_MIN, 1.5 |dh| / tan(BANK_ANGLE)), capped
BANK_ANGLE, SHOULDER_MIN, SHOULDER_MAX = 36.0, 3.0, 9.0
STEEP_NARROW = 4.0                                 # TECHNIQUE 5: width x 1 / (1 + 2 a grade)
SCOUR, BAR = 0.5, 0.75                             # TECHNIQUE 2: the outer bank deeper, the inner bank a point bar


def resample(x, y, ds=DS):
    s = np.concatenate([[0.0], np.cumsum(np.hypot(np.diff(x), np.diff(y)))])
    t = np.linspace(0.0, s[-1], max(2, int(round(s[-1] / ds)) + 1))
    return np.interp(t, s, x), np.interp(t, s, y), t


def curl(x, y):
    """The curl of 2D noise (two octaves): a divergence-free flow, about unit size."""
    def psi(x, y):
        return noise(x, y, CURL_TILE, 401) + 0.5 * noise(x, y, CURL_TILE * 0.5, 402)
    e = 1.0
    return (psi(x, y + e) - psi(x, y - e)) / (2 * e) * CURL_TILE * 0.5, -(psi(x + e, y) - psi(x - e, y)) / (2 * e) * CURL_TILE * 0.5


def frame(x, y):
    tx, ty = np.gradient(x), np.gradient(y)
    L = np.hypot(tx, ty) + 1e-9
    tx, ty = tx / L, ty / L
    return tx, ty, -ty, tx                          # tangent, and the normal to its left (the + side)


def step_bed(ref, ds, end=None):
    """The profile `ref` (downstream order, already downhill) -> the stepped bed and its falls [(index, height)].
    From the mouth upward: each sample at most REACH_SLOPE x ds above the next and never above the profile; where it
    would lie MAX_STEP under the profile, or MIN_STEP with the last fall FALL_SPACING away, it jumps back up to the
    profile: going downstream, a fall (its height on a quarter slab)."""
    n = len(ref)
    y = ref.copy()
    if end is not None:
        y[-1] = min(ref[-1], end)
    falls = []
    last = n - 1
    for i in range(n - 2, -1, -1):
        b = min(ref[i], y[i + 1] + REACH_SLOPE * ds)
        deficit = ref[i] - b
        if deficit >= MAX_STEP or (deficit >= MIN_STEP and (last - i) * ds >= FALL_SPACING):
            b = y[i + 1] + math.floor((ref[i] - y[i + 1]) / SLAB) * SLAB
            falls.append((i, b - y[i + 1]))
            last = i
        y[i] = b
    return y, falls


def box1(a, half):
    return ndimage.uniform_filter1d(a, 2 * half + 1, mode="nearest") if half > 0 else a


def network():
    """Every reach sampled each DS metres: centre line (meandered), level (stepped), half widths to both banks, how the
    bed leans in its bends, the plunge pools; the lake's level; the bridges; a KD-tree over all samples."""
    R = {}
    for name, d in REACH.items():
        pts = chaikin([(float(a), float(b)) for a, b in d["pts"]], 3)
        x, y, s = resample(np.array([p[0] for p in pts]), np.array([p[1] for p in pts]))
        # meanders: the centre line pushed sideways by the curl flow, none at the ends (the reaches still meet) nor at a bridge
        fade = smooth(s, 0.0, 40.0) * (1.0 - smooth(s, s[-1] - 40.0, s[-1]))
        for b, (rn, (bx, by)) in BRIDGE_AT.items():
            if rn == name:
                fade = fade * smooth(np.hypot(x - bx, y - by), 8.0, 30.0)
        if name == "upper":
            fade = fade * (1.0 - smooth(s, s[-1] - 90.0, s[-1] - 50.0))      # (straight over the lip)
        tx, ty, nx, ny = frame(x, y)
        fx, fy = curl(x, y)
        push = CURL_AMOUNT * fade * (fx * nx + fy * ny)
        s_old = s
        x, y, s = resample(x + push * nx, y + push * ny)
        fade = np.interp(s / s[-1], s_old / s_old[-1], fade)
        x, y = box1(x, 3), box1(y, 3)
        tx, ty, nx, ny = frame(x, y)
        w0 = d["w"] * (1.0 + 0.28 * (noise(s, s * 0.0, 37.0, 411 + len(name)) - 0.5) * 2.0)
        for b, (rn, (bx, by)) in BRIDGE_AT.items():
            if rn == name:
                near = 1.0 - smooth(np.hypot(x - bx, y - by), 5.0, 16.0)
                w0 = w0 * (1 - near) + np.minimum(w0, 4.0) * near
        if name == "upper":
            w0 = np.where(s > s[-1] - 40.0, np.maximum(w0, 4.6), w0)         # (the falls are wide)
        # each bank pushed by the flow at that bank: the widths differ and vary
        fl = curl(x + nx * w0, y + ny * w0)
        fr = curl(x - nx * w0, y - ny * w0)
        fx, fy = curl(x, y)
        wl = np.clip(w0 + 3.0 * CURL_AMOUNT * fade * ((fl[0] - fx) * nx + (fl[1] - fy) * ny), 0.7 * w0, 1.5 * w0)
        wr = np.clip(w0 - 3.0 * CURL_AMOUNT * fade * ((fr[0] - fx) * nx + (fr[1] - fy) * ny), 0.7 * w0, 1.5 * w0)
        ref = base(x, y) - BANK
        ref = box1(ref, int(8.0 / DS))
        R[name] = dict(x=x, y=y, s=s, nx=nx, ny=ny, tx=tx, ty=ty, w0=w0, wl=wl, wr=wr, ref=ref, depth=d["depth"])
    # the upper reach ends at the lip: its first sample in the plunge pool
    u = R["upper"]
    lip = int(np.argmax(lake_sdf(u["x"], u["y"]) < 0.0))
    for k in list(u):
        if isinstance(u[k], np.ndarray):
            u[k] = u[k][:lip + 1]
    k = int(14.0 / DS)
    u["ref"][-k:] = u["ref"][-k]                                      # (the lip stands at the plateau's height: one fall of the whole cliff)
    # downhill, from the lake to the mouth: the water never rises downstream, nor where the reaches meet
    cap = None
    for group in (("upper",), ("stem_n",), ("arm_w", "arm_e"), ("stem_s",)):
        for nm in group:
            R[nm]["ref"] = np.minimum.accumulate(R[nm]["ref"] if cap is None else np.minimum(R[nm]["ref"], cap))
        cap = None if group == ("upper",) else min(R[nm]["ref"][-1] for nm in group)
    falls = {}
    R["stem_s"]["lvl"], falls["stem_s"] = step_bed(R["stem_s"]["ref"], DS)
    for a in ("arm_w", "arm_e"):
        R[a]["lvl"], falls[a] = step_bed(R[a]["ref"], DS, end=R["stem_s"]["lvl"][0])
    R["stem_n"]["lvl"], falls["stem_n"] = step_bed(R["stem_n"]["ref"], DS, end=max(R["arm_w"]["lvl"][0], R["arm_e"]["lvl"][0]))
    lake = float(np.floor(R["stem_n"]["lvl"][0] / SLAB) * SLAB)
    R["upper"]["lvl"], falls["upper"] = step_bed(R["upper"]["ref"], DS)
    for name, r in R.items():
        r["lvl"] = np.floor(r["lvl"] / SLAB + 1e-6) * SLAB
        if name == "stem_n":
            r["lvl"] = np.minimum(r["lvl"], lake)
        n = len(r["lvl"])
        # plunge pools: half the fall's height deeper, three quarters of the width long
        pool = np.zeros(n)
        for (i, hgt) in falls[name]:
            L = max(2, int(0.75 * 2.0 * r["w0"][i] / DS))
            j = np.arange(i + 1, min(n, i + 1 + L))
            pool[j] = np.maximum(pool[j], 0.5 * hgt * (1.0 - (j - i - 1) / float(L)))
        r["pool"] = pool
        # rapids are narrower: width x 1 / (1 + 2 a grade), the grade over 12 m
        grade = box1(np.abs(np.gradient(r["lvl"], DS)), int(6.0 / DS))
        k = 1.0 / (1.0 + 2.0 * STEEP_NARROW * grade)
        r["wl"], r["wr"], r["w0"] = r["wl"] * k, r["wr"] * k, r["w0"] * k
        # bends: the signed curvature averaged over a width, lagging half a width downstream; full lean at a radius of 2.5 widths
        ang = np.arctan2(r["ty"], r["tx"])
        kappa = np.gradient(np.unwrap(ang), DS)
        width = 2.0 * float(r["w0"].mean())
        kappa = box1(kappa, max(1, int(0.5 * width / DS)))
        lag = max(1, int(0.5 * width / DS))
        kl = np.concatenate([np.full(lag, kappa[0]), kappa[:-lag]]) if n > lag else kappa
        r["lean"] = np.clip(-kl * width / 0.4, -1.0, 1.0)             # > 0: the outer bank is on the + (left) side
        r["falls"] = falls[name]
    u = R["upper"]
    big = float(u["lvl"][-1] - lake)
    names = list(R)
    cat = lambda k: np.concatenate([R[nm][k] for nm in names])
    S = dict(x=cat("x"), y=cat("y"), nx=cat("nx"), ny=cat("ny"), lvl=cat("lvl"), wl=cat("wl"), wr=cat("wr"), lean=cat("lean"), pool=cat("pool"),
             depth=np.concatenate([np.full(len(R[nm]["x"]), R[nm]["depth"]) for nm in names]))
    S["tree"] = cKDTree(np.stack([S["x"], S["y"]], axis=1))
    bridges = {}
    for b, (rn, (bx, by)) in BRIDGE_AT.items():
        r = R[rn]
        i = int(np.argmin(np.hypot(r["x"] - bx, r["y"] - by)))
        c = (float(r["x"][i]), float(r["y"][i]))
        n = (float(r["nx"][i]), float(r["ny"][i]))
        a = (c[0] + n[0] * BRIDGE_LEN / 2, c[1] + n[1] * BRIDGE_LEN / 2)
        e = (c[0] - n[0] * BRIDGE_LEN / 2, c[1] - n[1] * BRIDGE_LEN / 2)
        if a[0] > e[0]:
            a, e = e, a                                              # a: the west end, b: the east end
        bridges[b] = dict(a=a, b=e, z=float(slabs(r["lvl"][i] + DECK)), water=float(r["lvl"][i]))
    return dict(R=R, S=S, lake=lake, fall=big, lip=(float(u["x"][-1]), float(u["y"][-1]), float(u["lvl"][-1])), bridges=bridges)


def river_field(NET, X, Y, reach=70.0):
    """For every point: metres to the nearest sample of the river, that sample's level, the half width towards the
    point, t = distance / half width signed by the side, the lean, the pool, the depth."""
    S = NET["S"]
    d, i = S["tree"].query(np.stack([X.ravel(), Y.ravel()], axis=1), distance_upper_bound=reach, workers=-1)
    far_ = ~np.isfinite(d)
    i = np.where(far_, 0, i)
    d = np.where(far_, 1e3, d).reshape(X.shape)
    i = i.reshape(X.shape)
    side = np.sign((X - S["x"][i]) * S["nx"][i] + (Y - S["y"][i]) * S["ny"][i])
    side = np.where(side == 0, 1.0, side)
    W = np.where(side > 0, S["wl"][i], S["wr"][i])
    return dict(D=d, lvl=S["lvl"][i], W=W, side=side, lean=S["lean"][i], pool=S["pool"][i], depth=S["depth"][i])


# ------------------------------------------------------------------ the sites
CASTLE0, CASTLE1 = (-240.0, -174.0), (240.0, 190.0)
TOWER0, TOWER1 = (-196.0, -152.0), (196.0, 168.0)
HUB0, HUB1 = (-188.0, -134.0), (188.0, 150.0)
PADS = dict(
    town0=(-212.0, -164.0, 52.0, 42.0, 6.0, 22.0), town1=(214.0, 176.0, 52.0, 42.0, 15.0, 22.0),
    # flats: level ground to build on besides the bases, each at the median of the ground it covers
    flat_isl_w=(-52.0, -80.0, 13.0, 11.0, 0.0, 8.0), flat_isl_e=(52.0, -70.0, 13.0, 11.0, 0.0, 8.0), flat_isl_n=(-30.0, 38.0, 12.0, 10.0, 0.0, 8.0),
    flat_s=(-92.0, -222.0, 15.0, 11.0, 0.0, 8.0), flat_se=(98.0, -205.0, 15.0, 11.0, 0.0, 8.0), flat_w=(-205.0, -15.0, 11.0, 12.0, 0.0, 8.0),
    flat_nw=(-150.0, 108.0, 13.0, 10.0, 0.0, 8.0), flat_e=(222.0, 84.0, 12.0, 12.0, 0.0, 8.0), flat_ne=(70.0, 142.0, 13.0, 10.0, 0.0, 8.0),
    # the ruins' terraces
    ruin_isl=(5.0, -2.0, 11.0, 9.0, 0.0, 6.0), ruin_nw=(-219.0, 81.0, 13.0, 10.0, 0.0, 7.0),
)
WHEAT = dict(wheat0=(-222.0, -134.0, 9.0, 6.0), wheat1=(226.0, 150.0, 9.0, 6.0))
# the quarries: (x, y, team): a round pit of three stone benches cut into its shelf, the mine in its north wall
QUARRY = dict(quarry_w=(-242.0, -22.0, 0), quarry_e=(236.0, 28.0, 1))
QUARRY_DOOR = dict(quarry_w=(-241.0, -34.0), quarry_e=(235.0, 16.0))      # where the ramp meets the floor
PIT_FLOOR, PIT_BENCH, PIT_DEPTH = 16.0, 3.5, 3 * STEP
RUINS = dict(isl=(5.0, -2.0), nw=(-219.0, 81.0))
ROCK_PILES = [P(1150, 125), P(920, 245), P(680, 470), P(1040, 425), P(960, 545), P(780, 660), P(600, 735), P(490, 830), P(1310, 755), P(1365, 485), P(390, 590), P(250, 385)]
PATH_WIDTH = 3.0
SHOULDER = 0.6                                     # a path's bank: metres of height a metre outwards
PATH_GRADE, PATH_CUT = 0.12, 2.5                   # a path climbs at most 12 %, and lies at most this far from the ground it crosses


def paths(B):
    bn, bw, be = B["north"], B["west"], B["east"]
    tip_s, tip_n = sorted([B["tip"]["a"], B["tip"]["b"]], key=lambda p: p[1])      # the island's end, the north-east bank's
    return [
        ("lane0", [(CASTLE0[0] + 16.0, CASTLE0[1]), (-212.0, -166.0), (-198.0, -146.0), HUB0]),
        ("lane1", [(CASTLE1[0] - 16.0, CASTLE1[1]), (212.0, 180.0), (198.0, 162.0), HUB1]),
        ("w_bridge", [HUB0, (-162.0, -118.0), (-136.0, -105.0), bw["a"]]),
        ("w_north", [HUB0, (-203.0, -98.0), (-200.0, -52.0), (-186.0, 2.0), (-162.0, 44.0), (-122.0, 76.0), (-82.0, 93.0), (-46.0, 101.0), bn["a"]]),
        ("w_quarry", [(-201.0, -62.0), (-220.0, -60.0), (-236.0, -50.0), (-241.0, -34.0)]),
        ("nw_ruins", [(-162.0, 44.0), (-188.0, 60.0), (-204.0, 72.0)]),
        ("nw_up", [(-122.0, 76.0), (-142.0, 108.0), (-166.0, 138.0), (-200.0, 162.0)]),
        ("s_meadow", [(-204.0, -186.0), (-150.0, -214.0), (-98.0, -224.0), (-52.0, -222.0)]),
        ("isl_s", [bw["b"], (-88.0, -100.0), (-50.0, -128.0), (-5.0, -140.0), (45.0, -125.0), be["a"]]),
        ("isl_n", [bw["b"], (-92.0, -70.0), (-70.0, -32.0), (-38.0, -10.0), (-10.0, -4.0)]),
        ("isl_e", [be["a"], (60.0, -80.0), (46.0, -42.0), (20.0, -6.0)]),
        ("isl_tip", [(-38.0, -10.0), (-34.0, 22.0), (-14.0, 50.0), (8.0, 62.0), tip_s]),
        ("e_bridge", [be["b"], (112.0, -118.0), (142.0, -100.0), (166.0, -70.0), (180.0, -30.0), (176.0, 10.0), (160.0, 50.0), (164.0, 90.0), (180.0, 124.0), HUB1]),
        ("e_quarry", [(180.0, -26.0), (206.0, -20.0), (226.0, -4.0), QUARRY_DOOR["quarry_e"]]),
        ("ne_bridge", [HUB1, (150.0, 150.0), (100.0, 138.0), (52.0, 118.0), (16.0, 105.0), bn["b"]]),
        ("ne_tip", [(40.0, 114.0), (30.0, 100.0), tip_n]),
        ("ne_knoll", [(48.0, 119.0), (42.0, 130.0), (37.0, 140.0)]),               # (onto the bench over the lake's east shore: it was a dead zone)
        ("ne_quarry", [(206.0, 140.0), (196.0, 104.0), (188.0, 72.0), (194.0, 48.0), (208.0, 34.0), (221.0, 27.0)]),      # straight from the base to its quarry's west door
        ("se_meadow", [(142.0, -100.0), (152.0, -150.0), (124.0, -198.0)]),
    ]


def path_profile(pts, hgt, pins, earlier):
    """A path's nodes -> its samples and heights: the ground under it smoothed over 12 m, held within PATH_CUT of the
    ground, then no steeper than PATH_GRADE (so it climbs a terrace on a ramp); ends pinned to a bridge's deck or to
    an earlier path where they meet."""
    q = chaikin([(float(a), float(b)) for a, b in pts], 2)
    x, y, s = resample(np.array([p[0] for p in q]), np.array([p[1] for p in q]))
    j = np.clip(((y + HALF) / CELL).astype(int), 0, N - 1)
    i = np.clip(((x + HALF) / CELL).astype(int), 0, N - 1)
    g = hgt[j, i]
    z = np.clip(box1(g, int(6.0 / DS)), g - PATH_CUT, g + PATH_CUT)
    pin = {}
    for k in (0, len(x) - 1):
        for (px, py, pz) in pins:
            if math.hypot(x[k] - px, y[k] - py) < 3.0:
                pin[k] = pz
        if k not in pin and earlier is not None:
            d, m = earlier[0].query([x[k], y[k]])
            if d < 4.0:
                pin[k] = float(earlier[1][m])
    lim = PATH_GRADE * DS
    for _ in range(60):
        for k, v in pin.items():
            z[k] = v
        for a in range(1, len(z)):
            z[a] = min(max(z[a], z[a - 1] - lim), z[a - 1] + lim)
        for k, v in pin.items():
            z[k] = v
        for a in range(len(z) - 2, -1, -1):
            z[a] = min(max(z[a], z[a + 1] - lim), z[a + 1] + lim)
    z = box1(z, 2)
    for k, v in pin.items():
        z[k] = v
    return x, y, z


# ------------------------------------------------------------------ the playable ground
def playable():
    xs = -HALF + CELL * (np.arange(N) + 0.5)
    X, Y = np.meshgrid(xs, xs)
    NET = network()
    B = NET["bridges"]
    RF = river_field(NET, X, Y)
    D, LV = RF["D"], RF["lvl"]
    csd = clearing_sdf(X, Y)
    b0 = base(X, Y)
    sc, amp, sd = scarp(X, Y)
    sdl = lake_sdf(X, Y)
    sdl = np.where((sdl < 10.0) & (sd > -10.0) & (sd < 1.0) & (amp > 3.0), np.minimum(sdl, -0.5), sdl)      # (no strand under the falls' cliff: the lake laps it)
    dwater0 = np.minimum(D - RF["W"], sdl)                              # metres from the water's edge (before the bends' bars)

    # ---- terraces. A bench is level, its riser a stone face; where `soft` is high the riser is laid back into a ramp
    # or a grass bank, so cliffs taper into slopes and every terrace can be walked onto somewhere.
    town = np.zeros(X.shape)
    for name in ("town0", "town1"):
        cx, cy, hx, hy, z, margin = PADS[name]
        town = np.maximum(town, pad_weight(X, Y, cx, cy, hx, hy, 34.0))
    island = (np.hypot((X + 12.0) / 125.0, (Y + 40.0) / 150.0) < 1.0) * 1.0
    soft = np.maximum.reduce([smooth(fbm(X, Y, 48.0, 201, 2), 0.57, 0.70),
                              0.6 * smooth(-Y, 135.0, 185.0) * (1.0 - smooth(X, 150.0, 220.0)),       # the south basin: meadows
                              1.0 - smooth(dwater0, 8.0, 24.0),                                       # the river's banks are their own
                              smooth(csd, -8.0, 22.0), town,
                              0.2 * gauss(island, 16.0) * smooth(np.hypot(X - KNOLL[0], Y - KNOLL[1]), 45.0, 75.0)])       # (the knoll's rings are whole walls)
    soft = np.clip(soft * (1.0 - (sd > -6.0) * (sd < 15.0) * (amp > 3.0)), 0.0, 1.0)                                          # (the falls' cliff stays a cliff)
    rho = 0.004 + 0.996 * soft ** 1.6                                  # (a face is sheer whatever the slope: its width a 250th of a bench)
    # benches in pairs: every second riser is drawn towards the next one (the warp below, `pair` of the way), so two
    # faces of 1.5 m with a narrow ledge between read as one stepped cliff of 3 m, and the benches between are wider
    t = b0 / STEP
    pair = 0.88 * smooth(fbm(X, Y, 90.0, 205, 2), 0.3, 0.5)
    u = t / 2.0
    t = 2.0 * (u + pair / (2.0 * math.pi) * (np.cos(2.0 * math.pi * u) - 1.0))
    f = np.floor(t)
    h = STEP * (f + smooth(t - f, 1.0 - rho, 1.0))

    # ---- gentle ground (V1's lesson): blurred before it is quantised, so its slab lines run long and clean
    hs = gauss(h, 6.0)
    gy, gx = np.gradient(hs, CELL)
    faces = (ndimage.maximum_filter(h, 3) - ndimage.minimum_filter(h, 3)) > 0.7
    gentle = (1.0 - smooth(np.hypot(gx, gy), 0.10, 0.17)) * (1.0 - smooth(gauss(faces * 1.0, 5.0), 0.02, 0.15))     # (a cliff keeps its edge and its foot)
    h_raw = h
    print("terraces: soft < 0.1 on %.0f %% of the clearing; faces of 1.25 m: %.0f m" % (100.0 * ((soft < 0.1) & (csd < 0)).sum() / (csd < 0).sum(),
          CELL * ((np.abs(np.diff(h, axis=0)) >= 1.25).sum() + (np.abs(np.diff(h, axis=1)) >= 1.25).sum())))
    h = h + gentle * (hs - h)

    # ---- the quarries: round pits of three benches
    pit = np.full(X.shape, 1e3)                        # metres outside the floor's edge (< 0: the floor)
    quarry = {}
    mine_mask = np.zeros(X.shape, bool)
    rock = np.zeros(X.shape)
    for name, (cx, cy, team) in QUARRY.items():
        th = np.arctan2(Y - cy, X - cx)
        d = np.hypot(X - cx, Y - cy) / lobe(th, int(cx), (0.07, 0.05, 0.03)) + 1.2 * (noise(X, Y, 5.0, 231) - 0.5)
        ring_ = (d > PIT_FLOOR + 3 * PIT_BENCH + 2.0) & (d < PIT_FLOOR + 3 * PIT_BENCH + 10.0)
        shelf = float(np.round(np.median(h[ring_]) / STEP) * STEP)
        z0 = shelf - PIT_DEPTH
        e = d - PIT_FLOOR
        prof = np.where(e <= 0.0, z0, z0 + STEP * np.ceil(e / PIT_BENCH))
        cut = (e < 3 * PIT_BENCH) & (h > prof - 0.2)
        h = np.where(cut, np.minimum(h, prof), h)
        pit = np.minimum(pit, np.where(cut | (e <= 0), e, np.maximum(e, 3 * PIT_BENCH)))
        # the mine in the north wall, its mouth to the south (V1's SM_MineCliff: 16 x 11 m, the hill drawn up round its back)
        mx, my, yaw = cx, cy + PIT_FLOOR - 3.0, 0.0
        (ex, ey), (fx, fy) = mine_frame(mx, my, yaw)
        u, v = (X - mx) * ex + (Y - my) * ey, (X - mx) * fx + (Y - my) * fy
        w = pad_weight(u, v, 0.0, -3.0, 9.0, 8.5, 3.0)
        h = h * (1 - w) + z0 * w
        back = (1.0 - smooth(np.maximum(np.abs(u) - 8.0, np.abs(v - 1.0) - 6.5), 0.0, 9.0)) * (v > -5.4)
        back = np.where((np.abs(u) < 8.0) & (np.abs(v) < 5.5), 0.0, back)
        h = np.where(back > 0.02, np.maximum(h, z0 + 8.0 * np.floor(back * 5.0 + 0.5 * noise(X, Y, 2.5, 9)) / 5.0), h)
        rock = np.where(back > 0.55, 1.0, rock)
        mine_mask |= (np.abs(u) < 10.0) & (v > -9.0) & (v < 7.0)
        quarry[name] = dict(c=(cx, cy), mine=(mx, my, yaw), floor=z0, shelf=shelf, team=team)

    # ---- the flats
    padz = {}
    pads_w = np.zeros(X.shape)
    pads = dict(PADS)
    for bname, b in B.items():
        (ax, ay), (bx, by) = b["a"], b["b"]
        L = math.hypot(bx - ax, by - ay)
        ux, uy = (bx - ax) / L, (by - ay) / L
        pads["bridge_%s_a" % bname] = (ax - ux * 1.6, ay - uy * 1.6, 2.4, 2.4, b["z"], 2.5)
        pads["bridge_%s_b" % bname] = (bx + ux * 1.6, by + uy * 1.6, 2.4, 2.4, b["z"], 2.5)
    for name, (cx, cy, hx, hy, z, margin) in pads.items():
        if name.startswith(("flat_", "ruin_", "town")):
            z = float(slabs(np.median(h_raw[(np.abs(X - cx) < hx) & (np.abs(Y - cy) < hy)])))
        padz[name] = z
        w = pad_weight(X, Y, cx, cy, hx, hy, margin)
        h = h * (1 - w) + z * w
        pads_w = np.maximum(pads_w, w)

    # ---- the river and the lake
    W = RF["W"]
    tt = np.clip(D / np.maximum(W, 1e-3), 0.0, 4.0)
    lean = RF["lean"]
    outer = (RF["side"] > 0) == (lean > 0)
    a_ = np.abs(lean)
    fsec = 1.0 - smooth(tt, 0.7, 1.0)                                    # a flat bed, rising to the bank over the last 30 %
    sec = np.where(outer, fsec * (1.0 + SCOUR * a_ * smooth(tt / 0.6, 0.0, 1.0)), fsec * (1.0 - BAR * a_ * smooth(tt, 0.0, 1.0)))
    lake = sdl < 0.0
    bed = ((D < W) & (np.abs(Y) < 1e9)) | lake
    lip = LV + 0.25
    e = D - W
    hb = gauss(h, 4.0)
    S = np.clip(1.5 * np.abs(hb - lip) / math.tan(math.radians(BANK_ANGLE)), SHOULDER_MIN, SHOULDER_MAX)
    S = S * np.where(outer, 1.0 - 0.3 * a_, 1.0 + 0.5 * a_)             # the outer bank steeper, the inner bank a long bar
    hold_cliff = (sd > -3.0) * (sd < 15.0) * (amp > 3.0) * 1.0                                       # (the falls' cliff is not laid back)
    h = np.where((e > 0) & (e < S), lip + (h - lip) * (1.0 - (1.0 - smooth(e, 0.0, S)) * (1.0 - hold_cliff)), h)
    h = np.where((e > 0) & (D < 45.0) & (hold_cliff < 0.5), np.maximum(h, lip + 0.25 * smooth(e, 0.0, 6.0)), h)      # (the water never stands over its banks)
    barzone = (~outer) & (a_ > 0.3) & (e > 0) & (e < 1.0 + 3.0 * a_)   # the point bar's dry gravel
    # the lake's shore
    LL = NET["lake"]
    Sl = np.clip(1.5 * np.abs(hb - (LL + 0.25)) / math.tan(math.radians(BANK_ANGLE)), SHOULDER_MIN, 7.0)
    shore = (sdl > 0) & (sdl < Sl) & (hold_cliff < 0.5)
    h = np.where(shore, (LL + 0.25) + (h - (LL + 0.25)) * smooth(sdl, 0.0, Sl), h)
    h = np.where((sdl > 0) & (sdl < 30.0) & (hold_cliff < 0.5), np.maximum(h, LL + 0.25), h)
    # (9 Dec 2026, the wading contract below: a river's bed is wading water from bank to bank, 25 cm at the edge and
    # WADE_BED more in the middle whatever the reach's own depth was (0.6 to 1.1 m), no deeper in an outer bend; only the
    # plunge pools stay deep: POOL_BED and half the fall's height more)
    riverbed = LV - 0.25 - WADE_BED * np.minimum(sec, 1.0) - np.where(RF["pool"] > 0.02, (POOL_BED + RF["pool"]) * fsec, 0.0)
    lakebed = LL - 0.4 - 2.2 * smooth(-sdl, 0.0, 14.0) - 1.5 * np.exp(-((X - PLUNGE[0]) ** 2 + (Y - PLUNGE[1] + 5.0) ** 2) / 49.0)
    h = np.where(D < W, riverbed, h)
    h = np.where(lake, lakebed, h)
    water = np.where(D < W, LV, np.nan)
    water = np.where(lake, LL, water)
    bed = ~np.isnan(water)
    dwater = ndimage.distance_transform_edt(~bed) * CELL

    # ---- the paths: the walkway keeps its width and height; beyond its edge the ground may differ from it by at
    # most SHOULDER metres a metre outwards (a raised path stands on a bank, a cut one has its sides laid back)
    pathd = np.full(X.shape, 1e9)
    walkway = np.zeros(X.shape, bool)
    hold = np.maximum.reduce([pads_w, mine_mask * 1.0, (dwater < 1.0) * 1.0])
    pins = []
    for b in B.values():
        pins += [b["a"] + (b["z"],), b["b"] + (b["z"],)]
    for name, (cx, cy, team) in QUARRY.items():
        pins.append(QUARRY_DOOR[name] + (quarry[name]["floor"],))
    pins.append((221.0, 27.0, quarry["quarry_e"]["floor"]))
    done_xy, done_z = [], []
    PL = {}
    XY = np.stack([X.ravel(), Y.ravel()], axis=1)
    for name, pts in paths(B):
        earlier = (cKDTree(np.concatenate(done_xy)), np.concatenate(done_z)) if done_xy else None
        px, py, pz = path_profile(pts, h, pins, earlier)
        PL[name] = (px, py, pz)
        tr = cKDTree(np.stack([px, py], axis=1))
        d, i = tr.query(XY, distance_upper_bound=30.0, workers=-1)
        nearp = np.isfinite(d).reshape(X.shape)
        i = np.where(np.isfinite(d), i, 0).reshape(X.shape)
        d = np.where(np.isfinite(d), d, 1e3).reshape(X.shape)
        z = pz[i]
        ee = d - PATH_WIDTH * 0.5
        core = (ee <= 0.0) & ~bed
        lim = np.maximum(ee, 0.0) * SHOULDER + 1e-3
        dz = h - z
        bank_h = z + lim * np.tanh(dz / lim)
        reach = (1.0 - smooth(ee - np.abs(dz) / SHOULDER, 4.0, 14.0)) * nearp
        apply = ~core & ~walkway
        h = np.where(apply, h + reach * (1.0 - hold) * (bank_h - h), h)
        h = np.where(core & (hold < 0.5), z, h)
        walkway |= core
        pathd = np.minimum(pathd, d)
        done_xy.append(np.stack([px, py], axis=1))
        done_z.append(pz)
    on_path = (pathd < PATH_WIDTH * 0.5) & ~bed
    for b in B.values():                                                 # nothing stands up into a bridge's deck
        (ax, ay), (bx, by) = b["a"], b["b"]
        d, _, _ = VP.polyline(X, Y, [(ax, ay, 0), (bx, by, 0)])
        h = np.where((d < 3.2) & (h > b["z"]) & ~bed, b["z"], h)
        b["d"] = d

    # ---- slabs: quarter blocks; gentle ground in eighth slabs
    gy, gx = np.gradient(h, CELL)
    fine = gauss(np.hypot(gx, gy), 2.0) < 0.125
    h = np.where(fine, np.round(h / (SLAB / 2.0)) * (SLAB / 2.0), slabs(h))
    h = np.where(bed, np.minimum(h, water - 0.25), h)

    # ---- the wading contract (Docs/UE59/WATER_GEN2.md, 9 Dec 2026): how deep the water is says where troops wade.
    # Depths are quarter slabs; 75 cm or less is wading water, 1.25 m or more is not, nothing lies between.
    # A river: 25 to 75 cm from bank to bank, its plunge pools deep. The lake: a strip of WADE_STRIP from the waterline
    # (25 cm in the first column, 50 cm in the next), then a drop to 1.25 m at once and on down as before.
    dep = np.where(bed, np.round((water - h) / SLAB) * SLAB, 0.0)
    dshore = ndimage.distance_transform_edt(bed) * CELL                  # a water cell's centre to the nearest dry cell's: 0.5, 0.7, 1.0 ...
    run = 0.5 * len(SHORE_BED)
    plunge = np.hypot(X - PLUNGE[0], Y - PLUNGE[1]) < 14.0          # (under the great fall: deep, as it was)
    dep = np.where(lake & ~plunge & (dshore <= run + 1e-3), shore_depth(dshore), dep)
    dep = np.where(lake & (plunge | (dshore > run + 1e-3)), np.maximum(dep, DEEP_MIN), dep)
    dep = np.where(bed & ~lake & (dep > WADE_MAX) & (dep < DEEP_MIN), np.where(dep < 1.0, WADE_MAX, DEEP_MIN), dep)
    # (a river's edge as well: its first column is 25 cm deep everywhere, the next 50 cm at most, so the step down from
    # the bank's lip, 25 cm over the water, is 50 cm all along it: a unit steps 58. Left as the cross-section rounded it, a
    # third of the bank was a step of 62 cm and troops walked round by the bridge)
    dep = np.where(bed & ~lake & (dshore < 0.8), 0.25, dep)
    dep = np.where(bed & ~lake & (dshore >= 0.8) & (dshore < 1.2), np.minimum(dep, 0.5), dep)
    dep = np.where(bed, np.maximum(dep, np.where(lake, 0.125, 0.25)), dep)
    h = np.where(bed, water - dep, h)

    # ---- TECHNIQUE 6, the landforms' ecology
    hs = gauss(h, 6.0)
    gy, gx = np.gradient(gauss(h, 4.0), CELL)
    slope = np.hypot(gx, gy)
    sunf = (-gx * SUN[0] - gy * SUN[1]) / np.sqrt(1.0 + gx * gx + gy * gy)      # > 0: the slope faces the sun
    fit = np.clip(1.0 + 3.0 * sunf, 0.0, 2.0)
    Rm = 24.0
    ring_mean = np.zeros(X.shape)
    for rr in (Rm / 2.0, Rm):
        for k in range(8):
            a = 2 * math.pi * (k + 0.5 * (rr == Rm)) / 8
            ring_mean += ndimage.shift(hs, (-rr * math.sin(a) / CELL, -rr * math.cos(a) / CELL), order=0, mode="nearest")
    moist_form = 0.5 + 0.5 * np.clip((ring_mean / 16.0 - hs) / (0.15 * Rm), -1.0, 1.0)     # hollows wet, ridges dry
    wet = np.clip(0.55 * moist_form + 0.6 * (1.0 - smooth(dwater, 3.0, 42.0)), 0.0, 1.0)
    hmax = ndimage.maximum_filter(h, 17)
    hmin = ndimage.minimum_filter(h, 9)
    foot = smooth(hmax - h, 1.2, 2.6) * (~bed)                           # under a cliff
    brink = smooth(h - hmin, 1.2, 2.6)                                   # a ledge's edge
    drop3 = ndimage.maximum_filter(h, 3) - ndimage.minimum_filter(h, 3)
    ledge = (pit > 0.0) & (pit < 3 * PIT_BENCH)                          # the quarries' benches

    # ---- surfaces
    mat = np.full(X.shape, GRASS, np.uint8)
    mat[rock > 0] = STONE
    stony = (drop3 > 1.2) & ~bed                                         # a cliff's lip and foot: bare rock, mossy where shaded or wet
    mat[stony & (noise(X, Y, 1.7, 241) > 0.45)] = STONE
    mat[stony & (noise(X, Y, 1.7, 241) > 0.45) & ((sunf < -0.02) | (wet > 0.6)) & (noise(X, Y, 2.3, 242) > 0.35)] = MOSSY
    talus = (foot > 0.6) & (wet < 0.45) & (noise(X, Y, 3.1, 243) > 0.66)
    mat[talus & (mat == GRASS)] = GRAVEL
    mat[ledge & (noise(X, Y, 2.1, 244) > 0.62)] = MOSSY
    mat[ledge & (noise(X, Y, 1.9, 245) > 0.78)] = STONE
    floor = (pit <= 0.0)
    mat[floor] = GRAVEL
    mat[floor & (fbm(X, Y, 7.0, 246, 2) > 0.52)] = DIRT
    mat[floor & (noise(X, Y, 1.5, 247) > 0.9)] = STONE
    wall_bank = (dwater > 0) & (dwater < 3.0) & (slope > 0.45)
    mat[wall_bank & (noise(X, Y, 1.3, 21) > 0.6)] = STONE
    mat[wall_bank & (noise(X, Y, 1.3, 22) > 0.72)] = MOSSY
    strand = (dwater > 0) & (dwater < 1.2 + 1.6 * noise(X, Y, 9.0, 248)) & (slope < 0.3) & (noise(X, Y, 14.0, 249) > 0.66)
    mat[strand | (barzone & ~bed)] = GRAVEL
    mat[bed] = GRAVEL
    mat[bed & (noise(X, Y, 1.1, 23) > 0.8)] = STONE
    mat[bed & lake & (noise(X, Y, 6.0, 24) > 0.6)] = DIRT
    mat[on_path] = PATH
    for name, (cx, cy, hx, hy) in WHEAT.items():
        mat[(np.abs(X - cx) < hx - 0.5) & (np.abs(Y - cy) < hy - 0.5)] = DIRT
    for b in B.values():
        for (px, py) in (b["a"], b["b"]):
            mat[(np.hypot(X - px, Y - py) < 2.2) & ~bed] = COBBLE
    # grass tints 0..3 (shade to sun): sunny dry slopes pale, wet hollows and shaded slopes deep green, in patches
    tint = np.clip(1.5 + 2.6 * sunf * 3.0 * 0.33 + 1.6 * (0.5 - wet) + 2.2 * (fbm(X, Y, 26.0, 51, 3) - 0.5), 0, 3.999).astype(np.uint8)

    G = dict(skirt=8.0, xs=xs, X=X, Y=Y, h=h, mat=mat, tint=tint, water=water, bed=bed, D=D, W=W, padz=padz, pads=pads, NET=NET, PL=PL, quarry=quarry,
             pathd=pathd, slope=slope, wet=wet, sunf=sunf, fit=fit, foot=foot, brink=brink, drop3=drop3, pit=pit, csd=csd, dwater=dwater, pads_w=pads_w,
             mine_mask=mine_mask, ledge=ledge, town=town, lake=lake, top=smooth(sd, 9.0, 18.0) * (amp > 3.0), face=(sd > -1.0) & (sd < 15.0) & (amp > 3.0))
    return G


# ------------------------------------------------------------------ TECHNIQUE 6: what grows where (hash placement)
TREE_PITCH = 4.4
THIN_DEEP = 0.7                                    # the share of the deep forest's trees taken out (glades: nearly all)
GROVES = 0.36                                      # the clearing's groves: the share of the suitable sites that get one
# kinds: (mesh stem, the trunk's reach for clearing: valley2.json trees.clear)


def jitter(pitch, seed, X0=-HALF, n=None):
    """A jittered grid over the map: a candidate a cell at a hashed place, with three more hashed numbers. A candidate
    depends on its cell alone, so a change of the plan moves only the plants it touches."""
    n = n or int(2 * HALF / pitch)
    i, j = np.meshgrid(np.arange(n), np.arange(n))
    x = X0 + (i + 0.12 + 0.76 * hash01(i, j, seed)) * pitch
    y = X0 + (j + 0.12 + 0.76 * hash01(i, j, seed + 1)) * pitch
    return x.ravel(), y.ravel(), hash01(i, j, seed + 2).ravel(), hash01(i, j, seed + 3).ravel(), hash01(i, j, seed + 4).ravel()


def at(G, a, x, y):
    j = np.clip(((y + HALF) / CELL).astype(int), 0, N - 1)
    i = np.clip(((x + HALF) / CELL).astype(int), 0, N - 1)
    return a[j, i]


def ecology(G):
    X, Y, h = G["X"], G["Y"], G["h"]
    wet, sunf, foot, brink, csd, dwater, pathd, pit = G["wet"], G["sunf"], G["foot"], G["brink"], G["csd"], G["dwater"], G["pathd"], G["pit"]
    grass = (G["mat"] == GRASS)
    base_d = np.minimum(np.hypot(X - PADS["town0"][0], Y - PADS["town0"][1]), np.hypot(X - PADS["town1"][0], Y - PADS["town1"][1]))
    sites = np.zeros(X.shape)
    for name, (cx, cy, hx, hy, z, margin) in G["pads"].items():
        if not name.startswith("town"):
            sites = np.maximum(sites, pad_weight(X, Y, cx, cy, hx + 2.0, hy + 2.0, 2.0))
    bridge_d = np.minimum.reduce([b["d"] for b in G["NET"]["bridges"].values()])
    hard = np.maximum.reduce([sites, (G["pads_w"] > 0.5) * 1.0, (pit < 3 * PIT_BENCH + 1.0) * 1.0, (pathd < PATH_WIDTH * 0.5 + 1.6) * 1.0, G["bed"] * 1.0,
                              (bridge_d < 9.0) * 1.0, G["mine_mask"] * 1.0])
    # soft fades by slope and by the cliffs' lips instead of hard cut-offs
    stand = (1.0 - smooth(G["slope"], 0.45, 1.1)) * (1.0 - smooth(G["drop3"], 0.5, 1.2))
    # the forest rim: full beyond the clearing's edge, a ragged fringe inside it
    forest = np.maximum(smooth(csd, -10.0, 14.0), G["top"])          # (and the plateau over the falls: forest to the cliff's rim)
    # LESS VEGETATION (the owner, 8 Dec 2026): the forest's edge stays a wall, but some 20 m behind it the trees stand
    # apart (THIN_DEEP of them go) and lobed glades open in it (38 m noise); towards the map's own edge it closes again
    # (the ring of scenery crowns beyond is a full canopy: no seam at the square)
    deep = smooth(csd, 12.0, 30.0) * smooth(HALF - np.maximum(np.abs(X), np.abs(Y)), 4.0, 22.0)
    glade = smooth(fbm(X, Y, 38.0, 508, 2), 0.6, 0.7)
    forest0 = forest
    forest = forest * (1.0 - deep * (THIN_DEEP + (0.95 - THIN_DEEP) * glade))
    # groves: clumps with lobed outlines (harmonics 2, 3, 5; the area conserved) where the land suits trees: wet hollows,
    # the feet of cliffs, the water's banks; none on the open meadows round the bases
    clump = np.zeros(X.shape)
    core = np.zeros(X.shape)
    pitch = 34.0
    n = int(2 * HALF / pitch)
    footb = gauss(foot, 10.0)
    bankband = smooth(dwater, 3.0, 9.0) * (1.0 - smooth(dwater, 16.0, 34.0))
    ii, jj = np.meshgrid(np.arange(n), np.arange(n))
    for i, j in zip(ii.ravel(), jj.ravel()):
        cx = -HALF + (i + 0.15 + 0.7 * float(hash01(np.int64(i), np.int64(j), 501))) * pitch
        cy = -HALF + (j + 0.15 + 0.7 * float(hash01(np.int64(i), np.int64(j), 502))) * pitch
        c = (int((cy + HALF) / CELL), int((cx + HALF) / CELL))
        if csd[c] > -6.0 or hard[c] > 0.5:
            continue
        suit = GROVES * (0.36 + 0.5 * wet[c] + 1.3 * footb[c] + 0.45 * bankband[c] - 0.9 * (1.0 - smooth(base_d[c], 55.0, 110.0)))
        if float(hash01(np.int64(i), np.int64(j), 503)) > suit:
            continue
        R = 8.0 + 14.0 * float(hash01(np.int64(i), np.int64(j), 504)) ** 1.6
        j0, j1 = max(0, c[0] - int(1.6 * R / CELL)), min(N, c[0] + int(1.6 * R / CELL))
        i0, i1 = max(0, c[1] - int(1.6 * R / CELL)), min(N, c[1] + int(1.6 * R / CELL))
        dx, dy = X[j0:j1, i0:i1] - cx, Y[j0:j1, i0:i1] - cy
        u = np.hypot(dx, dy) / (R * lobe(np.arctan2(dy, dx), i * 131 + j, (0.22, 0.16, 0.10)))
        clump[j0:j1, i0:i1] = np.maximum(clump[j0:j1, i0:i1], 1.0 - smooth(u, 0.7, 1.0))
        core[j0:j1, i0:i1] = np.maximum(core[j0:j1, i0:i1], np.clip(1.0 - u, 0.0, 1.0))
    patch = smooth(fbm(X, Y, 17.0, 505, 2), 0.5, 0.62)
    lines = np.maximum(0.5 * smooth(footb, 0.12, 0.3) * patch, 0.36 * bankband * smooth(fbm(X, Y, 22.0, 506, 2), 0.5, 0.6))
    lines = lines * smooth(base_d, 60.0, 100.0)
    stray = (noise(X, Y, 3.0, 151) > 0.975) * 0.3
    trees = np.clip(np.maximum.reduce([forest, 0.95 * clump, lines, stray]) * stand, 0.0, 1.0) * (hard < 0.5)
    treeb = gauss(trees, 6.0)
    # (the thinned deep forest still shades its floor as before: no edge belts or meadow cover in it, only in its glades;
    # and the trees left there are as big as they were)
    treeb0 = gauss(np.clip(np.maximum.reduce([forest0, 0.95 * clump, lines, stray]) * stand, 0.0, 1.0) * (hard < 0.5), 6.0)
    shadeb = np.maximum(treeb, treeb0 * (1.0 - glade))
    # bigger trees in a clump's middle and deep in the forest; the edges thin out into small ones
    depth = np.maximum(core, smooth(csd, 4.0, 45.0)) * smooth(treeb0, 0.35, 0.8)
    edge = smooth(shadeb, 0.06, 0.22) * (1.0 - smooth(shadeb, 0.4, 0.7))        # the belt round a wood
    # (10 Dec 2026, the owner: "the grass stops after a while ... we don't have to make it for where we expect to
    # build": grass, tall grass and flowers grow on the towns' building ground too; trees, bushes and rocks keep off it)
    hard_soft = np.maximum.reduce([sites, (pit < 3 * PIT_BENCH + 1.0) * 1.0, (pathd < PATH_WIDTH * 0.5 + 1.6) * 1.0, G["bed"] * 1.0, (bridge_d < 9.0) * 1.0, G["mine_mask"] * 1.0])
    openg = grass * (hard_soft < 0.5) * (1.0 - smooth(shadeb, 0.3, 0.6))
    sunny = np.clip(0.5 + 2.0 * sunf, 0.0, 1.0)
    dry = 1.0 - wet
    verge = np.exp(-((pathd - PATH_WIDTH * 0.5 - 1.2) / 1.0) ** 2)
    bankg = np.exp(-(np.maximum(dwater - 1.0, 0.0) / 2.5) ** 2) * (dwater > 0.3)
    ledges = np.maximum(G["ledge"] * 1.0, brink * (G["drop3"] < 0.3))
    fpatch = smooth(noise(X, Y, 6.0, 131) * 0.7 + noise(X, Y, 2.2, 132) * 0.3, 0.6, 0.72)
    gpatch = smooth(fbm(X, Y, 30.0, 507, 2), 0.48, 0.64)
    lg = (G["mat"] == GRASS) | (G["mat"] == MOSSY)
    # (8 Dec 2026, less vegetation: every cover about 40 % thinner than the first pass; the meadows' grass in fewer,
    # clearer patches, the open ground's flowers halved while the ledges' stay)
    dens = dict(
        trees=trees,
        bushes=np.clip(0.4 * edge + 0.16 * foot * patch + 0.08 * wet * clump, 0, 1) * grass * (hard < 0.5) * stand,
        grass=np.clip(0.015 + 0.25 * gpatch * (0.4 + 0.6 * dry) * (0.5 + 0.5 * sunny), 0, 1) * openg + 0.22 * ledges * lg * (pit > 0),
        tall=np.clip(0.008 + 0.2 * smooth(wet, 0.5, 0.8) * patch + 0.3 * bankg + 0.08 * verge + 0.2 * edge + 0.2 * foot, 0, 1) * openg
             + 0.03 * wet * grass * (shadeb > 0.6) * (hard < 0.5) + 0.18 * ledges * lg * (pit > 0),
        flowers=np.clip(0.004 + 0.25 * fpatch * sunny * (0.35 + 0.65 * dry) * smooth(shadeb, 0.5, 0.1), 0, 1) * openg + 0.3 * ledges * fpatch * lg * (pit > 0)
                + 0.12 * brink * fpatch * openg,
        rocks=np.clip(0.30 * foot * (noise(X, Y, 5.0, 91) > 0.5) + 0.22 * bankg * (noise(X, Y, 6.0, 92) > 0.6) + 0.05 * dry * (noise(X, Y, 40.0, 93) > 0.62), 0, 1)
              * (hard < 0.5) * (pathd > 3.5) * (G["town"] < 0.3) * (G["drop3"] < 0.6),
    )
    return dens, depth, treeb


def scatter(G):
    """Every plant and boulder: {mesh: (n, 5) x, y, z, yaw, scale}."""
    dens, depth, treeb = ecology(G)
    out = {}

    def put(mesh, x, y, yaw, sc, sink=0.0):
        z = at(G, G["h"], x, y) - sink
        a = np.stack([x, y, z, yaw, sc], axis=1).astype(np.float32)
        out[mesh] = np.concatenate([out[mesh], a]) if mesh in out else a

    # trees: many small, few large; the large ones in a clump's middle and deep in the forest
    x, y, r1, r2, r3 = jitter(TREE_PITCH, 601)
    keep = r1 < at(G, dens["trees"], x, y) * 0.92
    x, y, r2, r3 = x[keep], y[keep], r2[keep], r3[keep]
    dep = at(G, depth, x, y)
    size = (r2 ** 2.4) * (0.25 + 0.75 * dep)                         # 0..1
    kind = np.where(size > 0.55, np.where(r3 > 0.6, 0, 1), np.where(size > 0.2, 2, 3))      # A, B, C, D
    kind = np.where((kind == 3) & (r3 > 0.92) & (dep > 0.3), 2, kind)
    for k, nm in enumerate("ABCD"):
        m = kind == k
        lo, hi = ((0.72, 0.95), (0.72, 0.98), (0.8, 1.18), (0.78, 1.28))[k]
        sc = lo + (hi - lo) * np.clip(0.35 * r3[m] + 0.65 * (0.4 + 0.6 * dep[m]), 0, 1)
        put("SM_Tree2_%s_Trunk" % nm, x[m], y[m], 360.0 * r2[m] * 7.13 % 360.0, sc)
    G["tree_xy"] = (x, y, kind)

    def cover(kind, pitch, seed, meshes, s0, s1, top=0.9, sink=0.0):
        x, y, r1, r2, r3 = jitter(pitch, seed)
        keep = r1 < at(G, dens[kind], x, y) * top
        x, y, r2, r3 = x[keep], y[keep], r2[keep], r3[keep]
        pick = np.minimum((r3 * len(meshes)).astype(int), len(meshes) - 1)
        for k, m in enumerate(meshes):
            q = pick == k
            put(m, x[q], y[q], 360.0 * r2[q], s0 + (s1 - s0) * ((r2[q] * 37.0) % 1.0), sink)

    cover("bushes", 2.4, 611, ["SM_Bush_A", "SM_Bush_B", "SM_Bush_C"], 0.8, 1.3)
    cover("grass", 1.0, 621, ["SM_GrassTuft_A", "SM_GrassTuft_B", "SM_GrassTuft_B", "SM_GrassTuft_C"], 0.8, 1.25)
    cover("tall", 1.2, 631, ["SM_TallGrass_A", "SM_TallGrass_B"], 0.85, 1.3)
    cover("flowers", 1.3, 641, ["SM_Flowers_A", "SM_Flowers_B", "SM_Flowers_C", "SM_Flowers_D"], 0.85, 1.3)
    cover("rocks", 4.5, 651, ["SM_Rock_A", "SM_Rock_B", "SM_Rock_C", "SM_Rock_C", "SM_Rock_D", "SM_Rock_E"], 0.55, 1.15, sink=0.12)
    # the picture's rock piles: a few boulders heaped
    px, py, ps, pyaw = [], [], [], []
    for n, (cx, cy) in enumerate(ROCK_PILES):
        c = (int((cy + HALF) / CELL), int((cx + HALF) / CELL))
        if G["bed"][c] or G["pads_w"][c] > 0.3 or G["pathd"][c] < 4.0 or G["pit"][c] < 12.0:
            continue
        for k in range(7):
            a, r = 6.2832 * float(hash01(np.int64(n), np.int64(k), 661)), 3.2 * float(hash01(np.int64(n), np.int64(k), 662)) ** 0.7
            px.append(cx + r * math.cos(a)); py.append(cy + r * math.sin(a))
            ps.append(1.7 - 0.25 * r + 0.3 * float(hash01(np.int64(n), np.int64(k), 663))); pyaw.append(360.0 * float(hash01(np.int64(n), np.int64(k), 664)))
    px, py, ps, pyaw = map(np.array, (px, py, ps, pyaw))
    for k, m in enumerate(("SM_Rock_B", "SM_Rock_C", "SM_Rock_D")):
        q = (np.arange(len(px)) % 3) == k
        put(m, px[q], py[q], pyaw[q], ps[q], 0.15)
    G["dens"] = dens
    return out


# ------------------------------------------------------------------ the lands round the map (scenery: no collision)
def outer(NET, X, Y):
    """The land beyond the playable square: the same base, rising into wooded hills; the river's valley through it."""
    h = base(X, Y)
    R = np.maximum(np.abs(X), np.abs(Y))
    h = h + smooth(R, 300.0, 560.0) * (5.0 + 14.0 * fbm(X, Y, 240.0, 31, 3)) + 8.0 * smooth(R, 520.0, 760.0)
    far_ = smooth(np.hypot(X, Y), 700.0, 1400.0)
    ridge = 1.0 - np.abs(fbm(X + 0.3 * Y, Y * 2.2, 760.0, 31, 3) * 2.0 - 1.0)
    h = h + far_ * (4.0 + 62.0 * ridge ** 1.7 * (0.35 + 0.65 * smooth(Y, 200.0, 2400.0)) + 22.0 * smooth(Y, 900.0, 3400.0))
    RF = river_field(NET, X, Y, 120.0)
    D, W, LV = RF["D"], RF["W"] + 0.5, RF["lvl"]
    h = np.where(D < 110.0, np.minimum(h, LV + 0.5 + np.maximum(D - W, 0.0) * 0.45 + 0.0 * h), h)       # banks laid back at 45 %: a valley, not a trench
    bed = D < W
    h = np.where(bed, LV - 1.5, h)
    return h, bed, D, W, LV


def crowns(X, Y, h, cell, seed, where, spacing, crown_r, crown_h, lift):
    """The forest beyond the map as the ground itself (V1's canopy(), rounder): every crown a dome of slabs, many small
    and a few large, so the woods read as trees from the map's own cameras rather than as a blanket of leaf cubes."""
    rng = np.random.default_rng(seed)
    top = h.copy()
    leaf = np.zeros(h.shape, bool)
    ny, nx = h.shape
    r = int(math.ceil(crown_r * 1.5 / cell))
    oy, ox = np.mgrid[-r:r + 1, -r:r + 1]
    x0, y0 = X[0, 0], Y[0, 0]
    for cy in np.arange(Y.min(), Y.max(), spacing):
        for cx in np.arange(X.min(), X.max(), spacing):
            px, py = cx + rng.uniform(0, spacing), cy + rng.uniform(0, spacing)
            s = 0.7 + 0.8 * rng.uniform() ** 2.2
            i, j = int((px - x0) / cell), int((py - y0) / cell)
            if not (r <= i < nx - r and r <= j < ny - r) or not where[j, i]:
                continue
            d = np.hypot(ox, oy) * cell / (crown_r * s)
            dome = h[j, i] + lift * s + crown_h * s * np.clip(1.0 - d * d, 0.0, 1.0) ** 0.55
            sl = (slice(j - r, j + r + 1), slice(i - r, i + r + 1))
            m = (d < 1.0) & (dome > top[sl])
            top[sl] = np.where(m, dome, top[sl])
            leaf[sl] |= m
    return top, leaf


def ring(NET):
    """The woods round the map out to 760 m: blocks of 1 m with every crown a dome out to 440 m, blocks of 2 m with
    larger crowns beyond (no flat leaf blanket). The playable square is cut out."""
    out = []
    xs2 = -760.0 + 2.0 * (np.arange(760) + 0.5)
    X2, Y2 = np.meshgrid(xs2, xs2)
    zone2 = (np.abs(X2) < 440.0) & (np.abs(Y2) < 440.0)
    for cell in (1.0, 2.0):
        n = int(1520 / cell)
        xs = -760.0 + cell * (np.arange(n) + 0.5)
        X, Y = np.meshgrid(xs, xs)
        h, bed, D, W, LV = outer(NET, X, Y)
        mat = np.full(X.shape, GRASS, np.uint8)
        mat[bed] = GRAVEL
        inside = (np.abs(X) < HALF) & (np.abs(Y) < HALF)
        zone = zone2 if cell == 2.0 else np.repeat(np.repeat(zone2, 2, axis=0), 2, axis=1)
        wood = (D > W + 7.0 + 5.0 * noise(X, Y, 19.0, 261)) & ~inside       # (the woods stand back from the water: grass banks, no trench)
        if cell == 1.0:
            lift_, ch_ = 3.2, 4.6
            top, leaf = crowns(X, Y, h, cell, 7, wood & zone, 4.6, 3.3, ch_, lift_)
            hole = inside | ~zone
        else:
            lift_, ch_ = 3.4, 5.6
            top, leaf = crowns(X, Y, h, cell, 8, wood & ~zone, 6.6, 5.0, ch_, lift_)
            hole = zone
        mat[leaf] = LEAVES
        top = slabs(top, cell)
        # the crowns' shade (LEAF_SHADES, write_meshes): dark between the crowns, light on their tops, a crown a little
        # lighter or darker than the next: lit as the real trees of the map are, which shade themselves
        rise = (top - h) / (lift_ + 0.8 * ch_)
        tint = np.clip(4.0 * np.clip(rise - 0.42, 0.0, 1.0) / 0.58 + 1.4 * (noise(X, Y, 7.0, 262) - 0.5) + 0.6 * (hash01(X // cell, Y // cell, 263) - 0.5), 0, 3.999).astype(np.uint8)
        tint = np.where(leaf, tint, np.clip((fbm(X, Y, 30.0, 52, 3) - 0.25) * 4.6, 0, 3.999).astype(np.uint8))
        water = np.where(bed & ~inside, LV, np.nan)
        out.append(dict(xs=xs, X=X, Y=Y, h=top, mat=mat, tint=tint, water=water, hole=hole, cell=cell, shade_all=True))
    return out


def far(NET):
    """The far hills, blocks of 8 m under leaves, to 3.6 km (as V1's)."""
    cell = 8.0
    xs = -3600.0 + cell * (np.arange(900) + 0.5)
    ys = -1200.0 + cell * (np.arange(560) + 0.5)
    X, Y = np.meshgrid(xs, ys)
    h, bed, D, W, LV = outer(NET, X, Y)
    inside = (np.abs(X) < 760.0) & (np.abs(Y) < 760.0)
    top = VP.blanket(X, Y, h, np.ones(X.shape, bool), 30.0, 2.0, 8.0, 5.0)
    mat = np.full(X.shape, FARLEAF, np.uint8)
    top = slabs(top, cell)
    return dict(xs=xs, ys=ys, X=X, Y=Y, h=top, mat=mat, tint=relief(h, cell, 2.6), shade_all=True, water=np.full(X.shape, np.nan), hole=inside, cell=cell)


# the ring's vertex colours (V1's SHADES, the far lands' relief, are replaced while the rings are meshed): leaves from
# the shade between the crowns to their sunlit tops, matched to the map's real trees seen from the concept's height
# (unshaded the ring was paler and yellower than the trees: the playable square read as a rectangle)
LEAF_SHADES = np.array([(0.29, 0.385, 0.38), (0.44, 0.556, 0.53), (0.57, 0.706, 0.665), (0.71, 0.856, 0.78)], np.float32)


def write_meshes(G, R, F, M):
    seams([G, R[0], R[1], F], [0.25, 0.25, 0.5, 2.0])
    os.makedirs(OUT, exist_ok=True)
    for p in os.listdir(OUT):
        if p.endswith(".bin"):
            os.remove(os.path.join(OUT, p))
    index = dict(ground=[], water=[], scenery=[])
    total = 0
    for cj in range(N // CHUNK):
        for ci in range(N // CHUNK):
            name = "SM_%sGround_%d_%d" % (NAME, ci, cj)
            q = mesh_chunk(G, ci * CHUNK, (ci + 1) * CHUNK, cj * CHUNK, (cj + 1) * CHUNK, stone_drop=3)      # (a terrace's face of 1.5 m is stone)
            k = write_quads(os.path.join(OUT, name + ".bin"), q)
            index["ground"].append(dict(name=name, quads=k))
            total += k
    wq = Quads()
    for cj in range(N // CHUNK):
        for ci in range(N // CHUNK):
            q = water_quads(G, ci * CHUNK, (ci + 1) * CHUNK, cj * CHUNK, (cj + 1) * CHUNK)
            if q:
                for s, v in q.q.items():
                    wq.q.setdefault(0, []).extend(v)
    index["water"].append(dict(name="SM_%sWater" % NAME, quads=write_quads(os.path.join(OUT, "SM_%sWater.bin" % NAME), wq)))
    scenery = 0
    for tag, S, step in (("Ring", R[0], 380), ("RingB", R[1], 380), ("Far", F, 300), ("Range", M, 250)):
        ny, nx = S["h"].shape
        for cj in range(0, ny, step):
            for ci in range(0, nx, step):
                shades = VP.SHADES
                VP.SHADES = LEAF_SHADES if tag.startswith("Ring") else shades
                try:
                    q = mesh_chunk(S, ci, min(nx, ci + step), cj, min(ny, cj + step), zfloor=None)
                finally:
                    VP.SHADES = shades
                if not q.q:
                    continue
                name = "SM_%s%s_%d_%d" % (NAME, tag, ci // step, cj // step)
                k = write_quads(os.path.join(OUT, name + ".bin"), q)
                index["scenery"].append(dict(name=name, quads=k))
                scenery += k
        if tag == "RingB":
            q = Quads()
            for S2 in R:
                w = water_quads(dict(S2, hole=None), 0, S2["h"].shape[1], 0, S2["h"].shape[0])
                if w:
                    for s, v in w.q.items():
                        q.q.setdefault(0, []).extend(v)
            if q.q:
                index["water"].append(dict(name="SM_%sWaterFar" % NAME, quads=write_quads(os.path.join(OUT, "SM_%sWaterFar.bin" % NAME), q)))
    json.dump(index, open(os.path.join(OUT, "index.json"), "w"), indent=1)
    print("meshes: ground %d quads in %d chunks, scenery %d quads in %d meshes" % (total, len(index["ground"]), scenery, len(index["scenery"])))
    return index


def write_scatter(SC):
    os.makedirs(OUT, exist_ok=True)
    index, off = [], 0
    with open(os.path.join(OUT, "scatter.f32"), "wb") as f:
        for mesh in sorted(SC):
            a = SC[mesh]
            f.write(a.astype("<f4").tobytes())
            index.append(dict(mesh=mesh, count=int(len(a)), offset=off))
            off += int(len(a)) * 5
    json.dump(index, open(os.path.join(OUT, "scatter.json"), "w"), indent=1)
    return index


# ------------------------------------------------------------------ the layout
CAM = dict(pos=(0.0, -790.0, 760.0), az=0.0, el=44.5, hfov=46.0, width=1672, height=941)     # the concept's view: high over the south edge


def layout(G):
    inst, markers = [], []
    NET = G["NET"]
    B = NET["bridges"]
    ground = lambda x, y: VP.ground(G, x, y)

    def add(mesh, x, y, yaw=0.0, z=None, group="props", scale=1.0, **kw):
        it = dict(mesh=mesh, pos=[round(x, 3), round(y, 3), round(ground(x, y) if z is None else z, 3)], yaw=round(yaw, 2), scale=scale, group=group)
        it.update(kw)
        inst.append(it)
        return it

    z0, z1 = G["padz"]["town0"], G["padz"]["town1"]
    add("SM_Castle", CASTLE0[0], CASTLE0[1], 90.0, z0, "buildings", team=0)
    add("SM_Castle", CASTLE1[0], CASTLE1[1], -90.0, z1, "buildings", team=1)
    add("SM_WatchTower", TOWER0[0], TOWER0[1], 0.0, z0, "buildings", team=0)
    add("SM_WatchTower", TOWER1[0], TOWER1[1], 180.0, z1, "buildings", team=1)
    add("SM_Farmstead_A", -250.0, -138.0, 90.0, z0, "buildings", team=0)
    add("SM_Farmstead_B", -206.0, -186.0, 0.0, z0, "buildings", team=0)
    add("SM_Farmstead_A", 250.0, 154.0, -90.0, z1, "buildings", team=1)
    add("SM_Farmstead_B", 206.0, 200.0, 180.0, z1, "buildings", team=1)
    add("SM_PlazaBanner", CASTLE0[0] + 22.0, CASTLE0[1] + 10.0, 90.0, z0, "village", team=0)
    add("SM_PlazaBanner", CASTLE1[0] - 22.0, CASTLE1[1] - 10.0, -90.0, z1, "village", team=1)
    # each base: a well, hay, a fenced wheat field
    for (mesh, x, y, yaw) in (("SM_Well", -176.0, -172.0, 15.0), ("SM_HayStack", -210.0, -124.0, 20.0), ("SM_HayBale", -206.0, -122.0, 70.0), ("SM_HayCart", -234.0, -124.0, 30.0),
                              ("SM_Well", 176.0, 186.0, 15.0), ("SM_HayStack", 214.0, 138.0, 20.0), ("SM_HayBale", 210.0, 136.0, 70.0), ("SM_HayCart", 238.0, 138.0, 210.0)):
        add(mesh, x, y, yaw, None, "village")
    for name, (cx, cy, hx, hy) in WHEAT.items():
        z = z0 if name == "wheat0" else z1
        for wy in np.arange(cy - hy + 1.4, cy + hy - 1.2, 1.0):
            for wx in np.arange(cx - hx + 1.4, cx + hx - 1.2, 1.0):
                add("SM_Wheat", float(wx), float(wy), 0.0, z, "plants")
        VP.fence_rect(add, cx - hx + 0.5, cy - hy + 0.5, cx + hx - 0.5, cy + hy - 0.5, z)
    # the quarries: the mine in the north wall, a crane, a shed (a cottage, scenery), a cart, crates
    for name, q in G["quarry"].items():
        mx, my, yaw = q["mine"]
        cx, cy = q["c"]
        z = q["floor"]
        add("SM_MineCliff", mx, my, yaw, z - 0.01, "buildings", team=q["team"], tags=["Mounded"])
        add("SM_MineCart", cx + 3.0, cy + 1.0, 20.0, z)
        add("SM_Port_Crane", cx - 8.5, cy - 3.0, 35.0, z, "village")
        add("SM_FarmCottage_B", cx + 9.5, cy - 6.5, 200.0, z, "village", decor=True, scale=0.8)
        add("SM_CrateStack", cx - 4.0, cy - 8.0, 10.0, z)
        add("SM_Crate", cx - 1.8, cy - 9.2, 40.0, z)
        add("SM_Barrel", cx + 5.5, cy - 9.5, 0.0, z)
        add("SM_Fence_Post_Lantern", cx - 3.2, cy + 5.2, 0.0, z)
        add("SM_Fence_Post_Lantern", cx + 4.2, cy + 5.6, 0.0, z)
    for bname, b in B.items():
        (ax, ay), (bx, by) = b["a"], b["b"]
        yaw = math.degrees(math.atan2(-(bx - ax), by - ay))
        # (WK.LIFT over its landings: a deck level with the ground under its ends is drawn through it in patches)
        add("SM_ValleyBridge", (ax + bx) / 2, (ay + by) / 2, yaw, round(b["z"] + WK.LIFT, 3), "buildings", scale=BRIDGE_SCALE, team="Neutral")
    # the ruins: on the island's knoll and on the north-west plateau
    for key, (rx, ry) in RUINS.items():
        z = G["padz"]["ruin_" + key]
        for (mesh, dx, dy, yaw) in (("SM_Ruin_Arch", 0.0, 2.5, 10.0), ("SM_Ruin_Pillar_A", -5.5, 0.5, 0.0), ("SM_Ruin_Pillar_B", 5.0, 1.5, 0.0), ("SM_Ruin_Pillar_C", 3.5, -4.0, 0.0),
                                    ("SM_Ruin_Block", -3.0, -3.8, 40.0), ("SM_Ruin_Block", 6.8, -2.0, 80.0), ("SM_Ruin_Block", -7.0, 4.5, 15.0), ("SM_Ruin_Arch", -2.0, -6.0, 100.0),
                                    ("SM_Ruin_Pillar_A", 8.0, 5.0, 0.0), ("SM_Ruin_Block", 1.5, 6.5, 60.0)):
            add(mesh, rx + dx, ry + dy, yaw, z, "village")
    # where a small thing may stand: off every walkway (the record's paths and the cobbles of the bridges' landings; the
    # decks and the ground their ends open on), on level dry ground
    off_way = WK.walk_d(np.isin(G["mat"], (PATH, COBBLE)), CELL)
    decks = [WK.deck(b["a"], b["b"], b["z"], "SM_ValleyBridge", BRIDGE_SCALE) for b in B.values()]
    beside_ok = (G["dwater"] > 2.0) & (G["drop3"] < 0.3) & (WK.deck_d(G["X"], G["Y"], decks, past=4.0) > 0.5)
    # lantern posts beside the main paths, every 55 m, on alternate sides
    k = 0
    for name in ("w_bridge", "w_north", "isl_s", "isl_n", "isl_e", "isl_tip", "e_bridge", "ne_bridge"):
        px, py, pz = G["PL"][name]
        for a in range(int(22 / DS), len(px) - int(10 / DS), int(55 / DS)):
            tx, ty = px[a + 1] - px[a], py[a + 1] - py[a]
            Lh = math.hypot(tx, ty)
            sgn = 1 if k % 2 else -1
            x, y = px[a] - ty / Lh * 2.4 * sgn, py[a] + tx / Lh * 2.4 * sgn
            if G["dwater"][int((y + HALF) / CELL), int((x + HALF) / CELL)] > 2.0 and off_way[int((y + HALF) / CELL), int((x + HALF) / CELL)] > 0.1:
                add("SM_Fence_Post_Lantern", float(x), float(y), 0.0)
            k += 1
    # (10 Dec 2026, the owner: "idk why u put two lights IN the pathway please remove". A lantern post stood 2.2 m east
    # and north of each end of every bridge, whichever way the bridge runs: on the west bridge that is the middle of its
    # deck, 87 cm under the planks, and the middle of the road past its far end. A bridge has its own four lanterns on its
    # corner pillars; none is put at its ends. And nothing small stands on a walkway: Tools/redesign/walkways.py, rule 3)
    for (sx, sy, yaw) in ((HUB0[0] + 2.5, HUB0[1] + 2.5, 30.0), (HUB1[0] - 2.5, HUB1[1] - 2.5, 210.0)):       # (both stood ON the hub's roads)
        spot = WK.beside(beside_ok & (off_way >= 1.0), sx, sy, -HALF, -HALF, CELL)
        if spot:
            add("SM_Signpost", spot[0], spot[1], yaw)

    def mk(tag, x, y, yaw=0.0):
        markers.append(dict(tag=tag, pos=[round(x, 2), round(y, 2), round(ground(x, y), 2)], yaw=yaw))

    mid = lambda b: ((b["a"][0] + b["b"][0]) / 2, (b["a"][1] + b["b"][1]) / 2)
    mk("TeamStart:0", CASTLE0[0] + 16.0, CASTLE0[1], 0.0)
    mk("Rally:0", CASTLE0[0] + 40.0, CASTLE0[1] + 14.0, 0.0)
    mk("TeamStart:1", CASTLE1[0] - 16.0, CASTLE1[1], 180.0)
    mk("Rally:1", CASTLE1[0] - 40.0, CASTLE1[1] - 14.0, 180.0)
    mk("Middle", -10.0, -24.0)
    mk("Bridge", *mid(B["west"]))
    mk("EastBridge", *mid(B["east"]))
    mk("NorthBridge", *mid(B["north"]))
    mk("Island", -38.0, -10.0)
    mk("Ruins", RUINS["nw"][0] + 12.0, RUINS["nw"][1] - 10.0)
    mk("Lake", -98.0, 118.0)
    mk("QuarryWest", *QUARRY_DOOR["quarry_w"])
    mk("QuarryEast", *QUARRY_DOOR["quarry_e"])
    mk("TipBridge", *mid(B["tip"]))
    for (x, y) in ((-190.0, -60.0), (190.0, -40.0), (0.0, -70.0), (-170.0, 108.0), (120.0, 150.0)):
        markers.append(dict(tag="Landmass", pos=[x, y, round(ground(x, y), 2)], yaw=0.0))

    sky = dict(clouds=[], flocks=[[0.0, -20.0, 70.0, 60.0], [-212.0, -164.0, 80.0, 70.0], [214.0, 176.0, 90.0, 70.0], [-55.0, 160.0, 90.0, 60.0]], birds_per_flock=6)
    a, e = math.radians(CAM["az"]), math.radians(CAM["el"])
    fwd = (-math.sin(a) * math.cos(e), math.cos(a) * math.cos(e), -math.sin(e))
    cam = dict(pos=list(CAM["pos"]), target=[CAM["pos"][i] + fwd[i] * 800.0 for i in range(3)], hfov=CAM["hfov"], az=CAM["az"], el=CAM["el"], width=CAM["width"], height=CAM["height"])
    teams = {}
    for t, c, yaw, be in ((0, CASTLE0, 90.0, B["west"]["a"]), (1, CASTLE1, -90.0, B["east"]["b"])):
        z = G["padz"]["town%d" % t]
        bz = B["west" if t == 0 else "east"]["z"]
        teams[str(t)] = dict(name="player" if t == 0 else "enemy", castle=dict(key="castle%d" % t, kind="Castle", mesh="SM_Castle", team=t, pos=[c[0], c[1], z], yaw=yaw,
                             pos_ue=[c[0] * 100, -c[1] * 100, z * 100]),
                             bridge_end=dict(pos=[be[0], be[1], bz], pos_ue=[be[0] * 100, -be[1] * 100, bz * 100]))
    R = NET["R"]
    rivers = {nm: [[round(float(r["x"][i]), 2), round(float(r["y"][i]), 2), round(float(r["lvl"][i]), 3), round(float(r["wl"][i] + r["wr"][i]), 2)]
                   for i in range(0, len(r["x"]), int(4.0 / DS)) if abs(r["x"][i]) < HALF + 60 and abs(r["y"][i]) < HALF + 60] for nm, r in R.items()}
    th = np.linspace(0, 2 * math.pi, 49)[:-1]
    cx, cy, rx, ry = LAKE
    shore = [[round(cx + rx * float(lobe(t, 5, (0.07, 0.06, 0.04))) * math.cos(t), 2), round(cy + ry * float(lobe(t, 5, (0.07, 0.06, 0.04))) * math.sin(t), 2)] for t in th]
    return dict(name="Lanternwick Falls", map="/Game/Maps/L_ValleyV2", camera=cam,
                terrain=dict(cell=CELL, half=HALF, chunk=CHUNK, zmin=float(G["h"].min()), top=float(G["h"].max()), surfaces=SLOTS),
                spawn=dict(pos=[CASTLE0[0] + 16.0, CASTLE0[1], z0], yaw=0.0),
                places=dict(plaza=[CASTLE0[0] + 22.0, CASTLE0[1] + 10.0], plaza1=[CASTLE1[0] - 22.0, CASTLE1[1] - 10.0], glade=[-98.0, 118.0], middle=[-10.0, -24.0],
                            bridges={k: dict(a=list(b["a"]), b=list(b["b"]), z=b["z"]) for k, b in B.items()},
                            quarries={k: dict(centre=list(q["c"]), floor=q["floor"], shelf=q["shelf"]) for k, q in G["quarry"].items()}),
                teams=teams, markers=markers, rivers=rivers,
                lake=dict(level=NET["lake"], shore=shore, plunge=list(PLUNGE)), falls=dict(lip=list(NET["lip"]), height=NET["fall"]),
                stream=rivers["arm_w"],
                buildable=[dict(name=n, team=t, z=G["padz"][n], centre=list(PADS[n][:2]), radii=list(PADS[n][2:4]), kind="build") for t, n in ((0, "town0"), (1, "town1"))]
                + [dict(name=n, team=None, z=G["padz"][n], centre=list(PADS[n][:2]), radii=list(PADS[n][2:4]), kind="flat") for n in PADS if n.startswith("flat_")],
                sky=sky, trees=dict(clear=dict(A=3.6, B=3.4, C=2.2, D=1.3), margin=1.5), instances=inst)


# ------------------------------------------------------------------ pictures of the plan
COLOURS = {PATH: (205, 165, 105), FARLEAF: (52, 104, 40), GRASS: (104, 160, 56), DIRT: (150, 110, 70), STONE: (134, 134, 130), GRAVEL: (150, 140, 120), MOSSY: (100, 126, 92),
           COBBLE: (140, 136, 128), VP.SNOW: (236, 240, 246), LEAVES: (52, 104, 40), VP.GRASS_SIDE: (110, 90, 50)}


def preview(path, G, L, SC):
    """The plan seen as the concept is: from the south, obliquely (a painter's picture, north row first)."""
    from PIL import Image
    h, mat, tint, water = G["h"], G["mat"], G["tint"], G["water"]
    pal = np.array([COLOURS[i] for i in range(11)], np.float32)
    col = pal[mat]
    col = np.where((mat == GRASS)[..., None], col * (0.82 + 0.1 * tint[..., None]), col)
    gy, gx = np.gradient(gauss(h, 1.0), CELL)
    col = col * np.clip(1.0 + 0.5 * (-gx * SUN[0] - gy * SUN[1]), 0.6, 1.3)[..., None]
    wm = ~np.isnan(water)
    top = np.where(wm, water, h)
    col[wm] = np.float32((52, 132, 200)) * (0.85 + 0.15 * (water[wm] - np.nanmin(water)) / max(1e-3, np.nanmax(water) - np.nanmin(water)))[:, None]
    # trees and buildings as raised blobs
    lift = np.zeros(h.shape, np.float32)
    tcol = np.zeros(h.shape + (3,), np.float32)
    for mesh, a in SC.items():
        if not mesh.startswith("SM_Tree"):
            continue
        r0, hh = dict(A=3.6, B=3.4, C=2.6, D=2.0)[mesh[9]], dict(A=11.0, B=10.0, C=7.5, D=5.5)[mesh[9]]
        for (x, y, z, yaw, sc) in a:
            r = int(r0 * sc / CELL)
            j, i = int((y + HALF) / CELL), int((x + HALF) / CELL)
            j0, j1, i0, i1 = max(0, j - r), min(N, j + r + 1), max(0, i - r), min(N, i + r + 1)
            lift[j0:j1, i0:i1] = np.maximum(lift[j0:j1, i0:i1], hh * sc)
            tcol[j0:j1, i0:i1] = np.float32((38, 100, 34)) * (0.85 + 0.3 * ((i * 7 + j * 13) % 10) / 10.0)
    box = {"SM_Castle": (7, 10, (165, 165, 165)), "SM_WatchTower": (3, 14, (150, 150, 146)), "SM_Farmstead": (6, 5, (160, 110, 70)), "SM_MineCliff": (0, 0, (0, 0, 0)),
           "SM_ValleyBridge": (0, 0, (0, 0, 0)), "SM_Ruin": (1.2, 3.5, (170, 170, 160)), "SM_FarmCottage": (3, 4, (150, 100, 60)), "SM_Port_Crane": (1.5, 6, (140, 95, 50)),
           "SM_Wheat": (0.6, 0.8, (225, 190, 70))}
    for it in L["instances"]:
        for k, (r_, hh, c) in box.items():
            if it["mesh"].startswith(k) and r_ > 0:
                r = int(r_ / CELL)
                j, i = int((it["pos"][1] + HALF) / CELL), int((it["pos"][0] + HALF) / CELL)
                lift[j - r:j + r + 1, i - r:i + r + 1] = hh
                tcol[j - r:j + r + 1, i - r:i + r + 1] = c
    for b in G["NET"]["bridges"].values():
        m = b["d"] < 2.0
        top = np.where(m, b["z"], top)
        col[m] = (150, 100, 60)
    has = lift > 0
    col = np.where(has[..., None], tcol, col)
    top = top + lift
    ZS, YS = 1.6, 0.66
    cliff = (h - np.roll(h, 1, axis=0)) > 1.2                        # a face towards the south
    Hpx = int(N * YS + 60 * ZS) + 4
    img = np.zeros((Hpx, N, 3), np.float32)
    img[:] = (30, 60, 28)
    cols = np.arange(N)
    for j in range(N - 1, -1, -1):                                  # north first; nearer rows paint over
        yb = Hpx - 2 - int(j * YS)
        zt = (top[j] * ZS).astype(int)
        zmax = int(zt.max()) + 1
        c = col[j]
        cw = np.where((cliff[j] & ~has[j])[:, None], np.float32((128, 128, 124)), c * 0.62)
        for dz in range(0, zmax + 1):
            m = zt >= dz
            if not m.any():
                break
            yy = np.clip(yb - zt + dz, 0, Hpx - 1)
            img[yy[m], cols[m]] = c[m] if dz == 0 else cw[m]
    Image.fromarray(np.clip(img, 0, 255).astype(np.uint8)).save(path)
    print("preview:", path)


def plan_picture(path, G):
    """Straight down: surfaces, hill shade, cliffs dark, the unreached ground red (after walk())."""
    from PIL import Image
    pal = np.array([COLOURS[i] for i in range(11)], np.float32)
    col = pal[G["mat"]]
    gy, gx = np.gradient(gauss(G["h"], 1.0), CELL)
    col = col * np.clip(1.0 + 0.45 * (-gx * SUN[0] - gy * SUN[1]), 0.55, 1.3)[..., None]
    col[~np.isnan(G["water"])] = (52, 132, 200)
    col[G["drop3"] > 1.2] *= 0.6
    if "reached" in G:
        dead = ~G["reached"] & ~G["bed"] & (G["csd"] < 0) & (G["top"] <= 0.0) & ~G["face"]
        col[dead] = col[dead] * 0.4 + np.float32((255, 40, 40)) * 0.6
    Image.fromarray(np.clip(col[::-1], 0, 255).astype(np.uint8)).save(path)
    print("plan:", path)


# ------------------------------------------------------------------ can the ground be walked?
def walk(G, quiet=False):
    """Units step 58 cm (UVLGrid::StepHeight); this flood steps 50 cm (the stricter). The dry ground's cells are joined
    where they differ by at most 50 cm; the bridges' decks join their banks. Both starts must reach both quarries,
    all three bridges and the island; what the clearing holds that no start reaches is a dead zone."""
    h = G["h"].copy()
    ok = ~G["bed"]
    B = G["NET"]["bridges"]
    for b in B.values():
        deck = b["d"] < 1.7
        h[deck] = b["z"]
        ok = ok | deck
    idx = np.arange(N * N).reshape(N, N)
    rows, cols = [], []
    for (a, b_) in (((slice(None), slice(0, N - 1)), (slice(None), slice(1, N))), ((slice(0, N - 1), slice(None)), (slice(1, N), slice(None)))):
        m = ok[a] & ok[b_] & (np.abs(h[a] - h[b_]) <= 0.5 + 1e-6)
        rows.append(idx[a][m])
        cols.append(idx[b_][m])
    rows, cols = np.concatenate(rows), np.concatenate(cols)
    g = sparse.coo_matrix((np.ones(len(rows), np.float32), (rows, cols)), shape=(N * N, N * N)).tocsr()

    def cell(x, y):
        return int((y + HALF) / CELL) * N + int((x + HALF) / CELL)

    starts = dict(start0=(CASTLE0[0] + 16.0, CASTLE0[1]), start1=(CASTLE1[0] - 16.0, CASTLE1[1]))
    mid = lambda b: ((b["a"][0] + b["b"][0]) / 2, (b["a"][1] + b["b"][1]) / 2)
    places = dict(quarry_w=(-241.0, -30.0), quarry_e=(235.0, 19.0), mine_w=(G["quarry"]["quarry_w"]["mine"][0], G["quarry"]["quarry_w"]["mine"][1] - 8.0),
                  mine_e=(G["quarry"]["quarry_e"]["mine"][0], G["quarry"]["quarry_e"]["mine"][1] - 8.0),
                  bridge_n=mid(B["north"]), bridge_w=mid(B["west"]), bridge_e=mid(B["east"]), bridge_tip=mid(B["tip"]), island=(-38.0, -10.0), ruins_isl=(5.0, -12.0), ruins_nw=(-204.0, 72.0),
                  lake_w=(-98.0, 118.0), nw_top=(-200.0, 162.0), other_start=None)
    for name in PADS:
        if name.startswith("flat_"):
            places[name] = PADS[name][:2]
    d = csgraph.dijkstra(g, directed=False, unweighted=True, indices=[cell(*p) for p in starts.values()])
    fail = 0
    reached = np.isfinite(d).any(axis=0).reshape(N, N)
    G["reached"] = reached
    inner = ok & (G["csd"] < 0) & (G["top"] <= 0.0) & ~G["face"] & ~G["mine_mask"]
    pct = 100.0 * (reached & inner).sum() / inner.sum()
    lines = []
    for k, (sn, sp) in enumerate(starts.items()):
        row = []
        for nm, p in places.items():
            p = p or list(starts.values())[1 - k]
            v = d[k, cell(*p)]
            row.append("%s %s" % (nm, "%.0f m" % (v * CELL) if np.isfinite(v) else "NOT REACHED"))
            fail += 0 if np.isfinite(v) else 1
        lines.append("  from %s: %s" % (sn, ", ".join(row)))
    lab, nlab = ndimage.label(inner & ~reached)
    sizes = np.sort(ndimage.sum(np.ones(lab.shape), lab, np.arange(1, nlab + 1)))[::-1] * CELL * CELL if nlab else np.array([])
    if not quiet:
        print("walk (steps of 50 cm): %.1f %% of the clearing's dry ground reached; dead zones %d (%.0f m2; the largest %s m2)" % (
            pct, nlab, sizes.sum(), ", ".join("%.0f" % s for s in sizes[:6])))
        for l in lines:
            print(l)
        gy_, gx_ = np.abs(np.diff(G["h"], axis=0)), np.abs(np.diff(G["h"], axis=1))
        print("cliff faces of 1.25 m and more in the clearing: %.0f m" % (CELL * (((gy_ >= 1.25) & inner[1:]).sum() + ((gx_ >= 1.25) & inner[:, 1:]).sum())))
        print("walk: %s" % ("every place reached from both starts" if fail == 0 else "%d NOT REACHED" % fail))
    return fail, pct


def report(G):
    NET = G["NET"]
    print("water: lake %.3f m, the falls %.2f m (lip %.2f), bridges %s" % (NET["lake"], NET["fall"], NET["lip"][2],
          ", ".join("%s deck %.2f over %.2f" % (k, b["z"], b["water"]) for k, b in NET["bridges"].items())))
    for nm, r in NET["R"].items():
        print("  %-7s %4.0f m, level %.2f -> %.2f, width %.1f..%.1f m, falls %s" % (nm, r["s"][min(len(r["s"]), len(r["lvl"])) - 1], r["lvl"][0], r["lvl"][-1],
              (r["wl"] + r["wr"]).min(), (r["wl"] + r["wr"]).max(), ", ".join("%.2f" % f[1] for f in r["falls"][::-1]) or "none"))
    print("quarries: %s" % ", ".join("%s shelf %.1f floor %.1f" % (k, q["shelf"], q["floor"]) for k, q in G["quarry"].items()))
    print("flats: %s" % ", ".join("%s %.2f" % (k, v) for k, v in G["padz"].items() if not k.startswith("bridge")))


def main(argv):
    G = playable()
    print("playable: %d x %d blocks, heights %.1f..%.1f m, water %d cells" % (N, N, G["h"].min(), G["h"].max(), (~np.isnan(G["water"])).sum()))
    report(G)
    fail, pct = walk(G)
    if "--walk" in argv:
        if "--preview" in argv:
            plan_picture(argv[argv.index("--preview") + 1], G)
        return 1 if fail else 0
    SC = scatter(G)
    L = layout(G)
    counts = {}
    for m, a in SC.items():
        k = "trees" if m.startswith("SM_Tree") else m.split("_")[1]
        counts[k] = counts.get(k, 0) + len(a)
    print("scatter: " + ", ".join("%s %d" % kv for kv in sorted(counts.items())) + "; trees by kind: " + ", ".join("%s %d" % (m[9], len(a)) for m, a in sorted(SC.items()) if m.startswith("SM_Tree")))
    if "--preview" in argv:
        p = argv[argv.index("--preview") + 1]
        preview(p, G, L, SC)
        plan_picture(p.replace(".png", "_plan.png"), G)
        if "--no-write" in argv:
            return 0
    os.makedirs(os.path.join(SRC, "Valley2"), exist_ok=True)
    json.dump(L, open(os.path.join(SRC, "valley2.json"), "w"), indent=1)
    np.savez_compressed(os.path.join(SRC, "valley2_terrain.npz"), h=G["h"].astype(np.float32), mat=G["mat"], tint=G["tint"], water=G["water"].astype(np.float32),
                        wet=(G["wet"] * 255).astype(np.uint8))
    from PIL import Image
    D = G["dens"]
    mask = np.stack([D["trees"], np.clip(D["grass"] + D["tall"] + D["flowers"], 0, 1), D["rocks"], G["wet"]], axis=-1)
    Image.fromarray((np.clip(mask[::-1], 0, 1) * 255).astype(np.uint8), "RGBA").save(os.path.join(SRC, "Valley2", "T_Valley2Mask.png"))
    write_scatter(SC)
    if "--no-mesh" not in argv:
        NET = G["NET"]
        write_meshes(G, ring(NET), far(NET), VP.range_())
    print("layout: %d instances, %d markers" % (len(L["instances"]), len(L["markers"])))
    return 1 if fail else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
