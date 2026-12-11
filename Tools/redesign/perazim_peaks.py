#!/usr/bin/env python3
"""Baal-Perazim, the PEAKS region (north of perazim_shared.SEAM): the twin peaks, their shelves and the walkable spurs
between them, the gorge, the stream and the great fall, the long bridge's surroundings. Owned by the `peaks` agent;
`coast` never edits this file. The contract: Docs/UE59/PERAZIM.md.

What the plan (perazim_plan.py, the lead's) asks of this module:
    rise(S)          the land's height over the datum, >= 0, on the grid (the plan sets it to 0 in the seam's band and
                     clips it by the sea cliffs' envelope)
    REACH, PROFILE   the stream's reaches down to perazim_shared.RIVER_GATE and the water's level along each
    GORGE            the dry couloir above the stream's head (the plan cuts the gorge along both)
    PADS, PATHS      level ground of its own and the worn tracks (painted on the spurs; never re-graded)
    props(G, add), ecology(G, E)   hooks of the bake (perazim_bake.py)

HOW THE LAND IS MADE. Shelves are level ground inside an outline; spurs are hillsides that climb from one shelf to the
next along a curved axis, gentle at the foot and the brow (perazim_shared.ease); the mountainside between them is the
smooth surface through all of them (inverse-distance interpolation of their own points and CTRL's), so a spur lies ON
the mountainside and not on a causeway, and a cliff stands only where two levels come close. The peaks are horns over
that: faces scooped between aretes, fluted by gullies. Rock (the plan: wherever the land is steeper than a hillside)
stands in beds (perazim_shared.strata).
"""
import math

import numpy as np
from scipy import ndimage

import perazim_shared as S
from perazim_shared import smooth, noise, fbm, gauss

# ---- the shelves: name -> (level m, outline). Level ground; a mild relief of RELIEF m on all but `flat` ones.
SHELVES = dict(
    home=dict(z=S.HOME_Z, flat=True, pts=[(-84, 196), (-80, 226), (-58, 244), (-22, 246), (10, 236), (36, 214), (45, 193), (28, 180), (-20, 176), (-58, 180)]),     # player one
    summit=dict(z=50.0, pts=[(-70, 272), (-62, 296), (-40, 304), (-20, 298), (-13, 282), (-24, 268), (-48, 264)]),                                               # mine 1
    bench=dict(z=22.0, pts=[(-92, 134), (-86, 160), (-60, 168), (-20, 166), (6, 160), (16, 148), (10, 134), (-10, 127), (-50, 125), (-78, 127)]),             # over the north meadow
    landing=dict(z=36.0, pts=[(88, 174), (86, 194), (100, 206), (124, 202), (134, 184), (124, 168), (104, 164)]),                                              # the long bridge's east end
    mine2=dict(z=44.0, pts=[(150, 198), (154, 216), (170, 226), (192, 216), (196, 198), (180, 186), (160, 188)]),                                              # mine 2
    low=dict(z=24.0, pts=[(160, 138), (162, 160), (182, 170), (206, 160), (210, 140), (192, 126), (172, 128)]),
    top=dict(z=60.0, pts=[(98, 214), (100, 232), (116, 236), (124, 222), (114, 210)]),                                                                         # a pine ledge (not reached)
)
RELIEF = 0.35
SHELF_EDGE = 3.0                                   # m outside a shelf's outline over which the land goes back to the mountainside

# ---- the spurs: walkable hillsides. axis: (x, y) from the lower end to the upper; z0, z1: the levels they join (a
# shelf's, or None: the datum, at a gate); half: the half width of the walked ground (it wanders 25 % along the way).
SPURS = dict(
    ascent=dict(z0=36.0, z1=50.0, half=6.5, axis=[(-78, 214), (-92, 226), (-99, 244), (-94, 262), (-80, 274), (-66, 280)]),                 # home -> summit, round the west shoulder
    descent=dict(z0=22.0, z1=36.0, half=6.5, axis=[(-84, 153), (-100, 155), (-108, 166), (-106, 180), (-94, 188), (-76, 190)]),            # bench -> home
    west=dict(z0=None, z1=22.0, half=7.5, axis=[(-112, 112), (-122, 120), (-125, 134), (-115, 144), (-100, 144), (-86, 141)]),             # GATE_W -> bench
    middle=dict(z0=None, z1=22.0, half=7.5, axis=[(52, 119), (54, 130), (46, 140), (32, 144), (18, 146), (10, 146)]),                      # GATE_M -> bench
    mine2=dict(z0=36.0, z1=44.0, half=6.0, axis=[(126, 186), (134, 184), (142, 176), (154, 176), (162, 184), (164, 194)]),                 # landing -> mine 2's shelf
    lower=dict(z0=24.0, z1=36.0, half=6.0, axis=[(166, 150), (160, 148), (148, 144), (134, 146), (124, 154), (116, 162), (112, 170)]),     # low shelf -> landing
    east=dict(z0=None, z1=24.0, half=7.0, axis=[(222, 96), (224, 108), (214, 118), (200, 122), (188, 120), (178, 126), (174, 134)]),       # GATE_E -> low shelf
)
SPUR_BANK = 5.0                                    # m beside a spur over which the land goes back to the mountainside

# ---- more points of the mountainside (x, y, rise over the datum): shoulders, hollows, the feet. The shelves' and the
# spurs' own points are added to them.
CTRL = [
    # the west mountain's shoulders over the sea, its north side
    (-116, 150, 14), (-118, 190, 24), (-116, 236, 30), (-104, 280, 36), (-74, 306, 38), (-30, 318, 44), (20, 318, 50), (56, 300, 52),
    # between its shelves and the gorge's west rim
    (40, 160, 20), (48, 232, 44), (36, 140, 14),
    # the east mountain: its north and east sides, between the shelves
    (108, 300, 48), (150, 290, 44), (190, 262, 40), (214, 228, 34), (226, 190, 30), (230, 150, 20), (234, 118, 8),
    (140, 170, 30), (146, 128, 12), (112, 150, 22), (100, 130, 10),
    # the feet along the seam's band (0: the datum)
    (-140, 120, 0), (-100, 116, 0), (-60, 118, 0), (-20, 120, 0), (20, 122, 0), (60, 118, 0), (100, 118, 0), (140, 114, 0), (176, 106, 0), (236, 100, 0),
]
R0 = 16.0                                          # the interpolation's softness (m)

# ---- the peaks: apex, height over the sea, radius, the aretes' bearings (degrees, 0 east, counter-clockwise; uneven:
# a horn's faces are the bowls between its ridges), the face's scoop
PEAKS = [
    dict(at=(14.0, 262.0), top=180.0, r=96.0, aretes=(20.0, 118.0, 205.0, 292.0), scoop=0.30, power=1.22),      # the west peak (the taller)
    dict(at=(140.0, 250.0), top=150.0, r=84.0, aretes=(55.0, 160.0, 250.0, 335.0), scoop=0.28, power=1.25),     # the east peak
]

# ---- the gorge and the water. The stream rises in a tarn at the gorge's head, runs under the long bridge, leaps from
# the gorge's mouth (the great fall) into the plunge pool and leaves by the river's gate.
GORGE = [(79.0, 300.0, 84.0), (76.0, 272.0, 60.0), (72.0, 250.0, 30.0)]                # the dry couloir above the tarn: x, y, its floor
REACH = dict(
    gorge=dict(pts=[(72, 246), (68, 222), (64, 202), (66, 186), (73, 168), (81, 150), (84, 138)], w=3.2, depth=0.6),
    pool=dict(pts=[(84, 138), (85, 124), (80, 112), S.RIVER_GATE], w=7.0, depth=1.0),
)
FALL_LIP_Z, POOL_Z = 20.5, 8.5
# the water's level along each reach: (fraction of the reach, level). The great fall is the step at the gorge's end.
PROFILE = dict(gorge=[(0.0, 27.0), (0.25, 24.0), (0.55, 21.5), (0.97, FALL_LIP_Z), (1.0, FALL_LIP_Z)], pool=[(0.0, POOL_Z), (0.55, POOL_Z), (1.0, S.RIVER_GATE_Z)])
GORGE_WALL, GORGE_FLOOR = 1.4, 6.0                 # the gorge's sides (m a metre) and half its floor
COULOIR_WALL, POOL_FLOOR = 2.6, 11.0               # the dry couloir's sides (steeper: it must not cut the horns down); half the plunge basin's floor

PADS = {}                                          # name -> (cx, cy, hx, hy, z, margin): level ground beyond the shelves (none yet)
# the worn tracks: (name, nodes). On a spur a track is only painted (the spur is the shape); across a shelf it joins them.
PATHS = [
    ("home_summit", SPURS["ascent"]["axis"]),
    ("home_bench", SPURS["descent"]["axis"][::-1]),
    ("bench_west", SPURS["west"]["axis"][::-1]),
    ("bench_mid", SPURS["middle"]["axis"][::-1]),
    ("home_bridge", [(-14, 204), (10, 200), (30, 196), S.LONG_BRIDGE["a"]]),
    ("bridge_landing", [S.LONG_BRIDGE["b"], (104, 186), (122, 186)]),
    ("landing_mine2", SPURS["mine2"]["axis"]),
    ("landing_low", SPURS["lower"]["axis"][::-1]),
    ("low_east", SPURS["east"]["axis"][::-1]),
    ("bench_cross", [(-80, 150), (-50, 146), (-20, 142), (-2, 131)]),
]


def _inside(pts, x, y):
    n, c = len(pts), np.zeros(np.shape(x), bool)
    for k in range(n):
        (x0, y0), (x1, y1) = pts[k], pts[(k + 1) % n]
        hit = ((y0 > y) != (y1 > y)) & (x < (x1 - x0) * (y - y0) / (y1 - y0 + 1e-12) + x0)
        c ^= hit
    return c


def spur_line(sp, datum_at):
    """A spur's axis, a point a metre: -> x, y, z, s. Its profile (perazim_shared.ease) runs between the two levels it
    joins over the stretch OUTSIDE the shelves it starts and ends in: on a shelf it is the shelf's level."""
    q = S.chaikin([(float(a), float(b)) for a, b in sp["axis"]], 2)
    x, y, s = S.resample(np.array([p[0] for p in q]), np.array([p[1] for p in q]), 1.0)
    z0 = sp["z0"] if sp["z0"] is not None else float(datum_at(y[0]))
    on = np.zeros(len(x), bool)
    for sh in SHELVES.values():
        if sh["z"] in (sp["z0"], sp["z1"]):
            on |= _inside(S.chaikin([(float(a), float(b)) for a, b in sh["pts"]] + [tuple(map(float, sh["pts"][0]))], 3), x, y)
    if sp["z0"] is None:                                   # (from a gate: the datum until the seam's band is behind it)
        on |= S.seam_side(x, y) < 1.5 * S.SEAM_BAND
    out = np.nonzero(~on)[0]
    a, b = (int(out[0]), int(out[-1])) if len(out) else (0, len(x) - 1)
    a, b = max(a - 1, 0), min(b + 1, len(x) - 1)
    t = np.clip((s - s[a]) / max(s[b] - s[a], 1e-6), 0.0, 1.0)
    z = z0 + (sp["z1"] - z0) * S.ease(t)
    return x, y, z, s


def massif(X, Y, D):
    """The mountainside: the smooth surface through the shelves, the spurs and CTRL (rise over the datum)."""
    pts = [(float(a), float(b), float(c)) for a, b, c in CTRL]
    for sh in SHELVES.values():
        cx, cy = np.mean([p[0] for p in sh["pts"]]), np.mean([p[1] for p in sh["pts"]])
        r = sh["z"] - float(S.datum(np.float64(cy)))
        pts.append((cx, cy, r))
        for (px, py) in sh["pts"]:
            pts.append((cx + 0.8 * (px - cx), cy + 0.8 * (py - cy), r))
    for sp in SPURS.values():
        x, y, z, s = spur_line(sp, S.datum)
        for k in range(0, len(x), 8):
            pts.append((float(x[k]), float(y[k]), float(z[k] - S.datum(y[k]))))
    num, den = np.zeros(X.shape), np.zeros(X.shape)
    for (px, py, pr) in pts:
        w = 1.0 / ((X - px) ** 2 + (Y - py) ** 2 + R0 * R0) ** 2
        num += w * pr
        den += w
    return num / den


def horns(X, Y):
    """The peaks over the sea's level: each a horn (faces scooped between uneven aretes), fluted by gullies that run
    down the fall line, its top sharp."""
    out = np.zeros(X.shape)
    for k, p in enumerate(PEAKS):
        dx, dy = X - p["at"][0], Y - p["at"][1]
        d = np.hypot(dx, dy)
        th = np.degrees(np.arctan2(dy, dx))
        near = np.full(X.shape, 180.0)
        for a in p["aretes"]:
            near = np.minimum(near, np.abs((th - a + 180.0) % 360.0 - 180.0))
        face = smooth(near, 3.0, 36.0)                                        # 0 on an arete, 1 in the middle of a face
        r_eff = p["r"] * (1.0 - p["scoop"] * face) * (0.92 + 0.16 * noise(X, Y, 60.0, 311 + k))
        t = np.clip(1.0 - d / r_eff, 0.0, 1.0)
        cone = p["top"] * t ** p["power"]
        # gullies: flutes in the bearing, deeper down the face than at the top, none on the aretes
        flute = np.abs(np.sin(np.radians(th) * 9.0 + 4.0 * noise(X, Y, 45.0, 321 + k))) ** 0.6
        cone = cone - 0.11 * p["top"] * (1.0 - flute) * face * smooth(t, 0.02, 0.3) * (1.0 - smooth(t, 0.8, 0.97))
        # crags: ribs and buttresses that stand out of a face (ridged noise, stretched down the fall line), so that a
        # horn is no cone of rings
        ux, uy = dx / np.maximum(d, 1.0), dy / np.maximum(d, 1.0)
        rib = 1.0 - np.abs(noise(-uy * d * 0.0 + np.degrees(np.arctan2(dy, dx)) * 0.9, d * 0.06, 9.0, 341 + k) * 2.0 - 1.0)
        cone = cone + 0.06 * p["top"] * (rib ** 2 - 0.4) * smooth(t, 0.03, 0.25) * (1.0 - smooth(t, 0.85, 1.0))
        cone = cone + 0.04 * p["top"] * (fbm(X, Y, 26.0, 331 + k, 3) - 0.5) * 2.0 * smooth(t, 0.0, 0.2)
        out = np.maximum(out, cone)
    return out


def rise(G):
    """-> dict(rise, shelf (bool), flat (bool: level building ground), spur (bool), wild (0..1: the horns: not walked))."""
    X, Y = G["X"], G["Y"]
    dat = G["datum"]
    m = S.coarse(lambda x, y: massif(x, y, None), G)
    m = m + 1.6 * (fbm(X, Y, 48.0, 301, 3) - 0.5) * 2.0 * smooth(m, 2.0, 10.0)
    hn = S.coarse(horns, G, 2) - dat
    # the horns stand on the mountainside: a soft maximum, so a horn's foot runs out into the slope
    k = 6.0
    r = np.where(hn > m - 3.0 * k, k * np.logaddexp(m / k, hn / k), m)
    wild = smooth(hn - m, 2.0, 10.0)
    # the shelves: level inside their outlines, the mountainside again SHELF_EDGE outside them
    shelf = np.zeros(X.shape, bool)
    flat = np.zeros(X.shape, bool)
    for name, sh in SHELVES.items():
        sd = S.poly_sdf(sh["pts"], 3)
        w = smooth(sd, -SHELF_EDGE, 0.0)
        z = sh["z"] - dat
        if not sh.get("flat"):
            z = z + RELIEF * (fbm(X, Y, 30.0, 341, 2) - 0.5) * 2.0 * smooth(sd, 3.0, 12.0)
        r = r * (1.0 - w) + z * w
        shelf |= sd > 0.0
        if sh.get("flat"):
            flat |= sd > 2.0
        wild = wild * (1.0 - w)
    # the spurs: the walked ground at the axis' own height (a crown of a hand: rain runs off it), then the bank
    spur = np.zeros(X.shape, bool)
    from scipy.spatial import cKDTree
    XY = np.stack([X.ravel(), Y.ravel()], axis=1)
    for name, sp in SPURS.items():
        x, y, z, s = spur_line(sp, S.datum)
        tr = cKDTree(np.stack([x, y], axis=1))
        d, i = tr.query(XY, distance_upper_bound=sp["half"] * 1.3 + SPUR_BANK + 2.0, workers=-1)
        ok = np.isfinite(d).reshape(X.shape)
        i = np.where(np.isfinite(d), i, 0).reshape(X.shape)
        d = np.where(np.isfinite(d), d, 1e3).reshape(X.shape)
        half = sp["half"] * (0.85 + 0.4 * noise(X, Y, 19.0, 351))
        zz = z[i] - dat - 0.25 * np.clip(d / half, 0.0, 1.0) ** 2
        w = (1.0 - smooth(d - half, 0.0, SPUR_BANK)) * ok * (~shelf)
        r = r * (1.0 - w) + zz * w
        spur |= (d < half) & ok & ~shelf
        wild = wild * (1.0 - w)
    return dict(rise=np.maximum(r, 0.0), shelf=shelf, flat=flat, spur=spur, wild=wild)


def props(G, add):
    """The region's own props (perazim_bake.props calls it): add(mesh, x, y, yaw, scale, tags, z or None)."""
    return


def ecology(G, E):
    """The region's say in what grows where (perazim_bake.ecology calls it after its own rules): E holds the fields
    `trees` (0..1 cover), `cold` (0..1 conifers), `hard` (no tree). Pines on the mountains, thinning with height: the
    treeline is no contour (higher on the spurs' shoulders, lower in the gullies)."""
    h = G["h"]
    line = 62.0 + 16.0 * (fbm(G["X"], G["Y"], 40.0, 361, 2) - 0.5) * 2.0
    north = G["seam"] > 0.0
    thin = 1.0 - smooth(h, line - 22.0, line)
    woods = np.maximum(0.8 * G["mtn_slope"], 0.55 * smooth(fbm(G["X"], G["Y"], 34.0, 363, 2), 0.42, 0.6))        # (pine woods on the flanks and in patches on the shelves)
    E["trees"] = np.where(north, np.maximum(E["trees"], woods * thin) * thin, E["trees"])
    E["cold"] = np.where(north, np.maximum(E["cold"], smooth(h, 16.0, 30.0)), E["cold"])
