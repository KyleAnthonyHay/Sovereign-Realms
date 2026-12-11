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

HOW THE LAND IS MADE (phase 2; the concept: stepped plateaus with green tops and layered rock walls, pines on every
ledge, two snow peaks with broad rocky shoulders). The rule behind all of it: THE LAND IS EITHER LEVEL OR A WALL. The
plan stands every slope between 62 % and about 200 % in beds, which is what read as a wedding cake on the horns and as
quarry terraces in the gorge; so nothing here is left at such a slope but scree.

  the mountainside   the smooth surface through the shelves, the spurs and CTRL (as in phase 1), then broken into MESAS:
                     irregular plateaus (big cells with ragged outlines) each at its own level, sheer walls between
                     them. Near a spur it stays the smooth hillside, so a way up is a grassy tongue between the walls.
  the horns          each mountain is several summits (the main one and its shoulders), every one a horn with aretes and
                     gullies, then broken into PILLARS (cells of 5 and 12 m at the height of the horn at their own
                     middle): no bed runs round a horn, a face is a stack of blocks with level tops for the snow.
  talus              at the foot of a wall the debris stands at its angle of repose (58 %), higher under the gullies.
  the gorge          cut here (sheer walls, a talus floor, a ledge half way up here and there), wide under the long
                     bridge; the plan's own cut only keeps the stream's slot.
  shelves, spurs     as in phase 1: level ground inside an outline; hillsides that climb along a curved axis, gentle at
                     the foot and the brow and easing on a shoulder half way (profile()).
"""
import math

import numpy as np
from scipy import ndimage
from scipy.spatial import cKDTree

import perazim_shared as S
from perazim_shared import smooth, noise, fbm, gauss

# ---- the shelves: name -> (level m, outline). Level ground; a mild relief of RELIEF m on all but `flat` ones.
SHELVES = dict(
    home=dict(z=S.HOME_Z, flat=True, pts=[(-84, 196), (-80, 226), (-58, 244), (-22, 246), (10, 236), (36, 214), (45, 193), (28, 180), (-20, 176), (-58, 180)]),     # player one
    summit=dict(z=50.0, pts=[(-70, 272), (-62, 296), (-40, 304), (-20, 298), (-13, 282), (-24, 268), (-48, 264)]),                                               # mine 1
    # (the bench's south rim stands right behind mine 3's portal: the mine is cut into its cliff)
    bench=dict(z=22.0, pts=[(-92, 134), (-86, 160), (-60, 168), (-20, 166), (6, 160), (16, 148), (10, 134), (-10, 127), (-40, 123), (-56, 121.5), (-84, 122.5)]),    # over the north meadow
    landing=dict(z=36.0, pts=[(88, 174), (86, 194), (100, 206), (124, 202), (134, 184), (124, 168), (104, 164)]),                                              # the long bridge's east end
    # (its north-west rim runs through mine 2's portal, square to the tunnel: the shoulder's wall is the portal's face)
    mine2=dict(z=44.0, pts=[(150, 198), (154.3, 209.4), (174, 223), (192, 216), (196, 198), (180, 186), (160, 188)]),                                           # mine 2
    low=dict(z=24.0, pts=[(160, 138), (162, 160), (182, 170), (206, 160), (210, 140), (192, 126), (172, 128)]),
)
RELIEF = 0.35
SHELF_EDGE = 1.5                                   # m outside a shelf's outline over which the land goes back to the mountainside

# ---- the spurs: walkable hillsides. axis: (x, y) from the lower end to the upper; z0, z1: the levels they join (a
# shelf's, or None: the datum, at a gate); half: the half width of the walked ground (it wanders 30 % along the way and
# opens at both ends).
SPURS = dict(
    ascent=dict(z0=36.0, z1=50.0, half=6.5, axis=[(-78, 214), (-92, 226), (-99, 244), (-94, 262), (-80, 274), (-66, 280)]),                 # home -> summit, round the west shoulder
    descent=dict(z0=22.0, z1=36.0, half=6.5, axis=[(-84, 153), (-100, 155), (-108, 166), (-106, 180), (-94, 188), (-76, 190)]),            # bench -> home
    west=dict(z0=None, z1=22.0, half=7.5, axis=[(-112, 112), (-123, 119), (-127, 131), (-122, 142), (-110, 146), (-97, 144), (-86, 141)]),  # GATE_W -> bench
    middle=dict(z0=None, z1=22.0, half=7.5, axis=[(50, 119), (56, 127), (55, 139), (46, 148), (33, 151), (20, 150), (12, 148)]),            # GATE_M -> bench
    mine2=dict(z0=36.0, z1=44.0, half=6.0, axis=[(126, 186), (134, 184), (142, 176), (154, 176), (162, 184), (164, 194)]),                 # landing -> mine 2's shelf
    lower=dict(z0=24.0, z1=36.0, half=6.0, axis=[(166, 150), (160, 148), (148, 144), (134, 146), (124, 154), (116, 162), (112, 170)]),     # low shelf -> landing
    east=dict(z0=None, z1=24.0, half=7.0, axis=[(222, 96), (226, 108), (220, 120), (206, 126), (192, 123), (180, 127), (174, 136)]),       # GATE_E -> low shelf
)
SPUR_BANK = 4.0                                    # m: the shoulder of gentle ground beside a spur's walked ground (it wanders 2.5 to 5.5)
SOFT = (5.0, 15.0)                                 # m beside a spur's walked ground that stay a smooth hillside (it wanders between the two), then 4 m to the mesas

# ---- more points of the mountainside (x, y, rise over the datum): shoulders, hollows, the feet. The shelves' and the
# spurs' own points are added to them.
CTRL = [
    # the west mountain's shoulders over the sea, its north side
    (-116, 150, 14), (-118, 190, 26), (-116, 236, 32), (-104, 280, 38), (-74, 306, 40), (-30, 318, 46), (20, 318, 50), (56, 300, 52),
    # between its shelves and the gorge's west rim
    (40, 160, 22), (48, 232, 46), (36, 140, 14),
    # the east mountain: its north and east sides, between the shelves
    (108, 300, 48), (150, 290, 44), (190, 262, 42), (214, 228, 36), (226, 190, 30), (230, 150, 20), (234, 118, 8),
    (140, 170, 30), (146, 128, 12), (112, 150, 24), (100, 130, 12), (120, 226, 56),
    # the feet along the seam's band (0: the datum)
    (-140, 120, 0), (-100, 116, 0), (-60, 116, 0), (-20, 120, 0), (20, 122, 0), (60, 118, 0), (100, 118, 0), (140, 114, 0), (176, 106, 0), (236, 100, 0),
]
R0 = 16.0                                          # the interpolation's softness (m)
MESA = dict(big=44.0, small=13.0, jitter=7.0, level=2.0)       # the plateaus: the big cells' pitch, the pitch of the cells their outlines are made of, m of level each way, the levels' step
APRON = (0.36, 22.0)                               # the foot of the massif: no wall within 22 m of the seam (it wanders), the ground rising 36 % to it

# ---- the peaks. Each mountain is several summits: apex, height over the sea, radius, the aretes' bearings (degrees,
# 0 east, counter-clockwise; uneven: a horn's faces are the bowls between its ridges), the face's scoop; ecc: the foot is
# wider by that share towards that bearing and narrower away from it (the west peak stands 35 m behind player one's
# plateau: its south face tapers from the rim to the top, it is no drum). No apex stands
# nearer the water than a third of its height (the plan's sea cliffs' envelope would shave it to a cone).
PEAKS = [
    dict(at=(22.0, 272.0), top=184.0, r=62.0, aretes=(28.0, 122.0, 212.0, 296.0), scoop=0.2, power=1.0, ecc=(0.4, 60.0)),       # the west peak (the taller)
    dict(at=(46.0, 254.0), top=126.0, r=44.0, aretes=(0.0, 95.0, 200.0, 285.0), scoop=0.22, power=0.95),        #   its east shoulder (the concept's lower summit beside it)
    dict(at=(-8.0, 256.0), top=98.0, r=40.0, aretes=(60.0, 150.0, 240.0, 330.0), scoop=0.2, power=0.9),         #   the buttress between the two plateaus
    dict(at=(12.0, 298.0), top=100.0, r=42.0, aretes=(40.0, 130.0, 235.0, 320.0), scoop=0.2, power=0.95),       #   the north shoulder (mine 1 is cut into its foot)
    dict(at=(116.0, 242.0), top=155.0, r=66.0, aretes=(50.0, 155.0, 245.0, 330.0), scoop=0.26, power=1.0),      # the east peak
    dict(at=(146.0, 236.0), top=106.0, r=42.0, aretes=(20.0, 110.0, 215.0, 300.0), scoop=0.2, power=0.9),       #   its east shoulder (mine 2 is cut into its foot)
    dict(at=(112.0, 276.0), top=92.0, r=42.0, aretes=(65.0, 160.0, 250.0, 340.0), scoop=0.2, power=0.95),       #   its north shoulder
]
PILLAR = dict(big=12.0, small=5.0)                 # the horns' blocks (m)
TALUS = 0.58                                       # debris at its angle of repose (m a metre; the plan's rock begins at 0.62)

# ---- the gorge and the water. The stream falls into the gorge's head between the peaks (the head fall), runs under
# the long bridge, leaps from the gorge's mouth (the great fall) into the plunge pool and leaves by the river's gate.
GORGE = [(79.0, 302.0, 82.0), (77.0, 286.0, 62.0), (75.0, 270.0, 43.0)]                # the dry couloir above the stream's head: x, y, its floor
REACH = dict(
    gorge=dict(pts=[(75, 268), (72, 246), (68, 222), (64, 202), (66, 186), (73, 168), (81, 150), (84, 138)], w=4.2, depth=0.6),
    pool=dict(pts=[(84, 138), (85, 124), (80, 112), S.RIVER_GATE], w=8.0, depth=1.0),
)
FALL_LIP_Z, POOL_Z = 20.5, 8.5
# the water's level along each reach: (fraction of the reach, level). The head fall is the step at 0.15 of the gorge
# (11.5 m), the great fall the step at its end (12 m).
PROFILE = dict(gorge=[(0.0, 41.0), (0.15, 40.5), (0.151, 29.0), (0.45, 25.0), (0.62, 22.0), (0.97, FALL_LIP_Z), (1.0, FALL_LIP_Z)], pool=[(0.0, POOL_Z), (0.55, POOL_Z), (1.0, S.RIVER_GATE_Z)])
GORGE_WALL, GORGE_FLOOR = 3.0, 6.0                 # the plan's own cut: only the stream's slot (the gorge is cut in rise(), below)
COULOIR_WALL, POOL_FLOOR = 2.6, 11.0               # the dry couloir's sides; half the plunge basin's floor
# the gorge as it is cut here: (metres along the stream, half its floor): a slot between the peaks, widest under the
# long bridge (the bridge's ends are 52 m apart), a mouth of 24 m at the great fall
GORGE_HALF = [(0.0, 6.0), (22.0, 8.0), (50.0, 9.5), (70.0, 17.0), (84.0, 20.0), (98.0, 16.0), (116.0, 12.5), (140.0, 12.0)]
BASIN = 18.0                                       # the plunge basin's radius at the fall's foot (m)

# name -> (cx, cy, hx, hy, z, margin): level ground beyond the shelves: the footings of the long bridge's two stone piers on
# the gorge's floor (pzassets_peaks.TOWERS: 12.5 m west and 9.5 m east of the deck's middle, the ground 12 m under the deck)
PADS = dict(pier_w=(54.6, 191.2, 3.2, 4.2, 24.0, 2.5), pier_e=(76.4, 188.2, 3.2, 4.2, 24.0, 2.5))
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
    ("bench_cross", [(-80, 150), (-50, 146), (-20, 142), (0, 144), (12, 148)]),
]

# what the bake's lead may read (Docs/UE59/PERAZIM.md, "Peaks: status"): the rock's tint (the concept's warm tan) and
# the snow's line
ROCK_TINT = (1.16, 1.0, 0.78)
SNOW_LINE = 100.0
LAST = {}                                          # fields of the last rise() for this module's own hooks (scree, gullies, ledges ...)


def _inside(pts, x, y):
    n, c = len(pts), np.zeros(np.shape(x), bool)
    for k in range(n):
        (x0, y0), (x1, y1) = pts[k], pts[(k + 1) % n]
        hit = ((y0 > y) != (y1 > y)) & (x < (x1 - x0) * (y - y0) / (y1 - y0 + 1e-12) + x0)
        c ^= hit
    return c


def _profile_table():
    """A hillside's profile, 0..1 over 0..1: gentle at the foot and the brow, and easing on a shoulder half way (land
    rises, slackens, rises again: no ramp has one grade). Its steepest stretch is about 1.3 times the mean."""
    t = np.linspace(0.0, 1.0, 401)
    g = 0.5 + 0.5 * np.sin(np.pi * t) ** 0.7 * (1.0 - 0.55 * np.exp(-((t - 0.52) / 0.1) ** 2))
    p = np.concatenate([[0.0], np.cumsum((g[1:] + g[:-1]) * 0.5)])
    return t, p / p[-1]


_PT, _PP = _profile_table()


def profile(t):
    return np.interp(np.clip(t, 0.0, 1.0), _PT, _PP)


def spur_line(sp, datum_at):
    """A spur's axis, a point a metre: -> x, y, z, s. Its profile (profile()) runs between the two levels it joins over
    the stretch OUTSIDE the shelves it starts and ends in: on a shelf it is the shelf's level."""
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
    z = z0 + (sp["z1"] - z0) * profile(t)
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


def horns(X, Y, what="h"):
    """The peaks over the sea's level, before they are broken into pillars: every summit a horn (faces scooped between
    uneven aretes), its faces cut by gullies that run down the fall line. what="gully": 0..1, the gullies instead."""
    out = np.zeros(X.shape)
    gul = np.zeros(X.shape)
    for k, p in enumerate(PEAKS):
        dx, dy = X - p["at"][0], Y - p["at"][1]
        d = np.hypot(dx, dy)
        th = np.degrees(np.arctan2(dy, dx))
        near = np.full(X.shape, 180.0)
        for a in p["aretes"]:
            near = np.minimum(near, np.abs((th - a + 180.0) % 360.0 - 180.0))
        face = smooth(near, 4.0, 34.0)                                        # 0 on an arete, 1 in the middle of a face
        r_eff = p["r"] * (1.0 - p["scoop"] * face) * (0.9 + 0.2 * noise(X, Y, 50.0, 311 + k))
        if "ecc" in p:
            r_eff = r_eff * (1.0 + p["ecc"][0] * np.cos(np.radians(th - p["ecc"][1])))
        t = np.clip(1.0 - d / r_eff, 0.0, 1.0)
        cone = p["top"] * t ** p["power"]
        # gullies: three or four to a face, each a notch down the fall line that wanders a little; none on the aretes,
        # none at the top
        g = 1.0 - smooth(np.abs(np.sin(np.radians(th) * 5.5 + 2.2 * noise(X, Y, 38.0, 321 + k) + 1.7 * k)), 0.0, 0.34)
        g = g * face * smooth(t, 0.04, 0.22) * (1.0 - smooth(t, 0.62, 0.9))
        cone = cone - 0.15 * p["top"] * g
        # the aretes are not even: towers and notches along them
        cone = cone + 0.07 * p["top"] * (noise(X, Y, 17.0, 341 + k) - 0.45) * (1.0 - face) * smooth(t, 0.05, 0.3) * (1.0 - smooth(t, 0.85, 1.0))
        cone = cone + 0.05 * p["top"] * (fbm(X, Y, 30.0, 331 + k, 3) - 0.5) * 2.0 * smooth(t, 0.0, 0.2) * (1.0 - smooth(t, 0.9, 1.0))
        gul = np.where(cone > out, g, gul)
        out = np.maximum(out, cone)
    return gul if what == "gully" else out


def _cells(X, Y, pitch, seed, warp=0.0, wscale=30.0):
    """Irregular cells of about `pitch` m (jittered sites, the borders bent by `warp` m): -> (the site's x, y and a
    number 0..1 of the cell each point lies in)."""
    xw = X + warp * (noise(X, Y, wscale, seed + 1) - 0.5) * 2.0 if warp else X
    yw = Y + warp * (noise(X, Y, wscale, seed + 2) - 0.5) * 2.0 if warp else Y
    n = int(2 * S.HALF / pitch) + 2
    i, j = np.meshgrid(np.arange(n), np.arange(n))
    sx = (-S.HALF + (i + 0.12 + 0.76 * S.hash01(i.astype(np.int64), j.astype(np.int64), seed + 3)) * pitch).ravel()
    sy = (-S.HALF + (j + 0.12 + 0.76 * S.hash01(i.astype(np.int64), j.astype(np.int64), seed + 4)) * pitch).ravel()
    hh = S.hash01(i.astype(np.int64), j.astype(np.int64), seed + 5).ravel()
    _, k = cKDTree(np.stack([sx, sy], axis=1)).query(np.stack([np.ravel(xw), np.ravel(yw)], axis=1), workers=-1)
    k = k.reshape(np.shape(X))
    return sx[k], sy[k], hh[k]


def _at(F, x, y):
    """A field of the grid at (x, y)."""
    j = np.clip(((y + S.HALF) / S.CELL).astype(int), 0, S.N - 1)
    i = np.clip(((x + S.HALF) / S.CELL).astype(int), 0, S.N - 1)
    return F[j, i]


def _stream():
    """The stream's line as the plan makes it (perazim_plan.network: no wander on the peaks' reaches) and the water's
    level along it: -> {reach: (x, y, s, level)}."""
    out = {}
    for name, d in REACH.items():
        pts = S.chaikin([(float(a), float(b)) for a, b in d["pts"]], 3)
        x, y, s = S.resample(np.array([p[0] for p in pts]), np.array([p[1] for p in pts]))
        x, y = S.box1(x, 3), S.box1(y, 3)
        pf = PROFILE[name]
        out[name] = (x, y, s, np.minimum.accumulate(np.interp(s / s[-1], [p[0] for p in pf], [p[1] for p in pf])))
    return out


def _talus(r, cap, rows):
    """Debris at the foot of every wall: the land `r` and the same with talus standing TALUS steep against the lowest
    `cap` m of each wall (2 m cells; only the rows given). -> the land with it."""
    f = 4
    a = r[rows][::f, ::f]
    c = cap[rows][::f, ::f]
    cell = S.CELL * f
    lo = ndimage.minimum_filter(a, 13, mode="nearest")
    g = np.minimum(a, lo + c)
    n = int(26.0 / cell)
    jj, ii = np.mgrid[-n:n + 1, -n:n + 1]
    dist = np.hypot(jj, ii) * cell
    st = np.where(dist <= n * cell, -TALUS * dist, -1e6)
    fill = np.minimum(ndimage.grey_dilation(g, structure=st, mode="nearest"), a + c)
    fill = np.maximum(fill, a)
    up = ndimage.zoom(fill - a, f, order=1, mode="nearest")[:r[rows].shape[0], :r.shape[1]]
    out = r.copy()
    out[rows] = r[rows] + np.maximum(gauss(up, 1.0), 0.0)
    return out


def rise(G):
    """-> dict(rise, shelf (bool), flat (bool: level building ground), spur (bool), wild (0..1: not walked))."""
    X, Y = G["X"], G["Y"]
    dat = G["datum"]
    seam = G["seam"]
    sds = G.get("sds")
    if sds is None:
        sds = np.full(X.shape, 200.0)
    rows = slice(int((80.0 + S.HALF) / S.CELL), S.N)                          # (the massif: everything north of y = 80)
    SD = {name: S.poly_sdf(sh["pts"], 3) for name, sh in SHELVES.items()}
    m = S.coarse(lambda x, y: massif(x, y, None), G)
    m = m + 1.6 * (fbm(X, Y, 48.0, 301, 3) - 0.5) * 2.0 * smooth(m, 2.0, 10.0)
    # ---- the spurs' lines, and how far everything is from their walked ground
    XY = np.stack([X.ravel(), Y.ravel()], axis=1)
    lines = {}
    dsp = np.full(X.shape, 1e3)
    for name, sp in SPURS.items():
        x, y, z, s = spur_line(sp, S.datum)
        d, i = cKDTree(np.stack([x, y], axis=1)).query(XY, distance_upper_bound=60.0, workers=-1)
        ok = np.isfinite(d).reshape(X.shape)
        i = np.where(np.isfinite(d), i, 0).reshape(X.shape)
        d = np.where(np.isfinite(d), d, 1e3).reshape(X.shape)
        ends = 1.0 + 0.45 * (1.0 - smooth(np.minimum(s, s[-1] - s), 2.0, 14.0))        # (a spur opens where it meets a shelf or the meadow)
        half = sp["half"] * (0.78 + 0.5 * noise(X, Y, 19.0, 351)) * ends[i]
        lines[name] = (x, y, z, s, d, i, ok, half)
        dsp = np.minimum(dsp, d - half)
    soft = 1.0 - smooth(dsp - (SOFT[0] + (SOFT[1] - SOFT[0]) * noise(X, Y, 31.0, 353)), 0.0, 4.0)
    # (not where the smooth hillside itself would be a bank of 50 % and more: the plan would stand it in beds, quarry
    # terraces beside the way. There the walls come up to the spur's shoulder)
    my, mx = np.gradient(m, S.CELL)
    soft = soft * (1.0 - smooth(gauss(np.hypot(mx, my), 4.0), 0.42, 0.6))
    # ---- the mesas: plateaus of the mountainside, each at the level of its own middle (and a little off it), their
    # outlines the small cells'; a ledge a few metres down or up here and there along them
    cx, cy, hs = _cells(X, Y, MESA["small"], 371, warp=4.5, wscale=24.0)
    n = int(2 * S.HALF / MESA["big"]) + 2
    bi, bj = np.meshgrid(np.arange(n), np.arange(n))
    bx = (-S.HALF + (bi + 0.12 + 0.76 * S.hash01(bi.astype(np.int64), bj.astype(np.int64), 381)) * MESA["big"]).ravel()
    by = (-S.HALF + (bj + 0.12 + 0.76 * S.hash01(bi.astype(np.int64), bj.astype(np.int64), 382)) * MESA["big"]).ravel()
    bh = S.hash01(bi.astype(np.int64), bj.astype(np.int64), 383).ravel()
    _, k = cKDTree(np.stack([bx, by], axis=1)).query(np.stack([cx.ravel(), cy.ravel()], axis=1), workers=-1)
    k = k.reshape(X.shape)
    top = _at(m, bx[k], by[k]) + MESA["jitter"] * (bh[k] - 0.5) * 2.0
    top = np.round(top / MESA["level"]) * MESA["level"]
    top = top + np.where(hs < 0.16, -3.0, np.where(hs > 0.88, 2.5, 0.0))
    top = np.minimum(top, 2.4 * np.maximum(_at(sds, cx, cy), 0.0) + 2.0)       # (a mesa over the sea is no higher than the sea cliff can stand)
    top = np.maximum(top, 0.0) + 0.3 * (fbm(X, Y, 22.0, 385, 2) - 0.5) * 2.0
    # (the massif's foot: no wall within APRON[1] of the seam, the ground rising gently to the walls' feet)
    foot = APRON[0] * np.maximum(seam - S.SEAM_BAND, 0.0)
    reach = APRON[1] * (0.75 + 0.5 * noise(X, Y, 37.0, 387))
    top = np.where(seam < reach, np.minimum(top, foot), top)
    mesa = top * (1.0 - soft) + m * soft
    # ---- the horns, in pillars
    hraw = np.minimum(S.coarse(lambda x, y: horns(x, y), G, 2), 2.95 * np.maximum(sds, 0.0) - 2.0)
    # (a horn does not stand over a shelf as one wall: it comes down to the shelf's back in buttresses and bays, 6 m
    # and more at the rim, then 2.2 to 4.6 m a metre and steeper with every metre)
    for name, sh in SHELVES.items():
        hraw = np.minimum(hraw, sh["z"] + 6.0 + (2.2 + 2.4 * noise(X, Y, 19.0, 393)) * np.maximum(-SD[name], 0.0) + 0.07 * np.maximum(-SD[name], 0.0) ** 2 + 6.0 * (noise(X, Y, 11.0, 394) - 0.5))
    gul = S.coarse(lambda x, y: horns(x, y, "gully"), G, 2)
    px, py, ph = _cells(X, Y, PILLAR["small"], 391, warp=1.4, wscale=9.0)
    qx, qy, qh = _cells(X, Y, PILLAR["big"], 395, warp=3.5, wscale=21.0)
    # (over a mine's portal the mountain stands back: 7 m of rock over the tunnel, which the plan builds, and from there
    # 1.7 m a metre and steeper, so the portal is in the foot of a buttress and no slot up a 50 m wall)
    over = {}
    for name, md in S.MINES.items():
        if md["region"] != "peaks":
            continue
        (ex, ey), (fx, fy) = S.mine_frame(md["pos"][0], md["pos"][1], md["yaw"])
        u, v = (X - md["pos"][0]) * ex + (Y - md["pos"][1]) * ey, (X - md["pos"][0]) * fx + (Y - md["pos"][1]) * fy
        zone = (v > -2.0) & (v < 34.0) & (np.abs(u) < 13.0 + 0.6 * np.maximum(v, 0.0))
        capm = md["floor"] + 7.0 + 1.5 * noise(X, Y, 6.0, 397) + 1.7 * np.maximum(v - 5.0, 0.0) + 0.05 * np.maximum(v - 5.0, 0.0) ** 2 + 1.2 * np.maximum(np.abs(u) - 6.0, 0.0)
        hraw = np.where(zone, np.minimum(hraw, capm), hraw)
        over[name] = ((np.abs(u) < 5.0) & (v > -1.0) & (v < 9.0), md["floor"] + 7.5)
    hb, hsm = _at(hraw, qx, qy), _at(hraw, px, py)
    pill = 0.5 * hb + 0.5 * hsm + (3.0 * (qh - 0.5) * 2.0 + 1.6 * (ph - 0.5) * 2.0) * smooth(hsm, 40.0, 70.0)
    pill = np.round(pill * 2.0) / 2.0
    hn = np.where(hraw > 1.0, pill, 0.0) - dat
    r = np.maximum(mesa, hn)
    horn = hn > mesa
    for name, (zone, zcap) in over.items():
        r = np.where(zone, np.minimum(r, zcap - dat), r)
    # ---- talus at the walls' feet: more of it under the gullies, none along some stretches
    gb = gauss(gul, 14.0)
    cap = 2.0 + 11.0 * noise(X, Y, 36.0, 401) + 26.0 * gb
    cap = np.where(cap < 5.5, 0.0, cap)
    r0 = r
    r = _talus(r, cap, rows)
    for name, (zone, zcap) in over.items():                                        # (no talus piled over a mine's tunnel)
        r = np.where(zone, np.minimum(r, zcap - dat), r)
    scree = smooth(r - r0, 0.25, 1.0)
    # ---- the gorge: the slot between the peaks, the chasm under the long bridge, the mouth; the plunge basin
    ST = _stream()
    gx, gy, gs, gz = ST["gorge"]
    d, i = cKDTree(np.stack([gx, gy], axis=1)).query(XY, distance_upper_bound=60.0, workers=-1)
    okg = np.isfinite(d).reshape(X.shape)
    i = np.where(np.isfinite(d), i, 0).reshape(X.shape)
    d = np.where(np.isfinite(d), d, 1e3).reshape(X.shape)
    half = np.interp(gs[i], [p[0] for p in GORGE_HALF], [p[1] for p in GORGE_HALF]) * (0.86 + 0.28 * noise(X, Y, 13.0, 411))
    # (nothing of the gorge is cut past its two ends: the head is the couloir's, the mouth the basin's)
    tx, ty = gx[-1] - gx[-12], gy[-1] - gy[-12]
    tl = math.hypot(tx, ty)
    ahead = (X - gx[-1]) * tx / tl + (Y - gy[-1]) * ty / tl
    inner = okg & ~((i == 0) & (Y > gy[0])) & (ahead <= 0.0)
    floor = gz[i] + 0.2 + 0.08 * np.maximum(d - 5.5, 0.0) + 0.55 * np.maximum(d - (half - 5.0), 0.0) + 0.7 * (noise(X, Y, 7.0, 413) - 0.5) - dat
    gorge = inner & (d < half)
    # (the gorge is a gorge all the way to its mouth: its rims stand 5 m and more over the water, 16 m back from the
    # brink; at the mouth that is the great fall's headwall)
    back = 16.0 * (0.7 + 0.6 * noise(X, Y, 23.0, 414))
    rim = inner & (d >= half) & (d < half + back)
    r = np.where(rim, np.maximum(r, gz[i] + 5.0 + 3.0 * noise(X, Y, 16.0, 416) - dat), r)
    r = np.where(gorge, np.minimum(r, floor), r)
    # (a ledge half way up the wall along some stretches)
    ledge_w = 6.0 * smooth(noise(X, Y, 26.0, 415), 0.5, 0.68)
    ledge = inner & (d >= half) & (d < half + ledge_w)
    r = np.where(ledge, np.minimum(r, gz[i] + 7.0 + 4.0 * (noise(X, Y, 33.0, 417) - 0.5) - dat), r)
    bx_, by_, bs_, bz_ = ST["pool"]
    db, ib = cKDTree(np.stack([bx_, by_], axis=1)).query(XY, distance_upper_bound=60.0, workers=-1)
    ib = np.where(np.isfinite(db), ib, 0).reshape(X.shape)
    db = np.where(np.isfinite(db), db, 1e3).reshape(X.shape)
    rad = np.interp(bs_[ib], [0.0, 10.0, 26.0, bs_[-1]], [BASIN * 0.8, BASIN, BASIN * 0.85, BASIN * 0.7]) * (0.85 + 0.3 * noise(X, Y, 15.0, 419))
    # (the basin opens south of the fall's line only: north of it is the gorge and its headwall)
    basin = (db < rad) & (ahead > 0.0)
    r = np.where(basin, np.minimum(r, bz_[ib] + 0.3 + 0.1 * np.maximum(db - 9.0, 0.0) + 0.5 * (noise(X, Y, 8.0, 421) - 0.5) - dat), r)
    cutaway = gorge | ledge | basin
    scree = scree * ~cutaway + (gorge & (d > 6.0)) * 0.8
    # ---- the shelves: level inside their outlines, the mountainside again SHELF_EDGE outside them
    wild = np.maximum(1.0 - soft, horn * 1.0)
    shelf = np.zeros(X.shape, bool)
    flat = np.zeros(X.shape, bool)
    shelf_sd = np.full(X.shape, -1e3)
    for name, sh in SHELVES.items():
        sd = SD[name]
        w = smooth(sd, -SHELF_EDGE, 0.0)
        z = sh["z"] - dat
        if not sh.get("flat"):
            z = z + RELIEF * (fbm(X, Y, 30.0, 341, 2) - 0.5) * 2.0 * smooth(sd, 3.0, 12.0)
        r = r * (1.0 - w) + z * w
        shelf |= sd > 0.0
        if sh.get("flat"):
            flat |= sd > 2.0
        wild = wild * (1.0 - w)
        scree = scree * (1.0 - w)
        shelf_sd = np.maximum(shelf_sd, sd)
    # ---- the spurs: the walked ground at the axis' own height (a crown of a hand, and it leans a little to one side
    # and then the other, as a hillside does), then the bank
    spur = np.zeros(X.shape, bool)
    for name, sp in SPURS.items():
        x, y, z, s, d, i, ok, half = lines[name]
        tx, ty = np.gradient(x), np.gradient(y)
        side = np.sign((X - x[i]) * (-ty[i]) + (Y - y[i]) * tx[i])
        u = np.clip(d / half, 0.0, 1.0)
        lean = 0.45 * np.sin(s[i] / 21.0 + 1.3 * len(name)) * smooth(np.minimum(s[i], s[-1] - s[i]), 4.0, 16.0)
        # (the walked ground is no plane: a hand of swell and hollow every few metres, so the quarter-slab steps run as
        # the contours of land do and not straight across the way as a stair's treads)
        swell = 0.11 * (fbm(X, Y, 5.5, 357, 2) - 0.5) * 2.0 * smooth(np.minimum(s[i], s[-1] - s[i]), 2.0, 8.0)
        zz = z[i] - dat - 0.25 * u ** 2 + lean * side * u + swell
        # (beside it a shoulder of gentle ground, 2.5 to 5.5 m, that may stand or fall 50 % from the way; past it the
        # mountainside is what it is: a wall, or more hillside. No bank of one grade runs along a spur)
        db = d - half
        sh_w = SPUR_BANK * (0.6 + 0.8 * noise(X, Y, 17.0, 355))
        band = ok & ~shelf & (db >= 0.0) & (db < sh_w)
        r = np.where(band, np.clip(r, zz - 0.5 * db, zz + 0.5 * db), r)
        w = (d < half) & ok & ~shelf
        r = np.where(w, zz, r)
        w = w | band
        spur |= (d < half) & ok & ~shelf
        wild = wild * (1.0 - w)
        scree = scree * (1.0 - w)
    LAST.clear()
    LAST.update(scree=scree, gully=gul, horn=horn, soft=soft, shelf_sd=shelf_sd, cutaway=cutaway, basin=basin, gorge=gorge, stream=ST)
    return dict(rise=np.maximum(r, 0.0), shelf=shelf, flat=flat, spur=spur, wild=wild)


def _spread(mask, n, gap, rng, weight=None):
    """Up to n cells of a mask, no two nearer than `gap` m: -> [(j, i)]."""
    jj, ii = np.nonzero(mask)
    if not len(jj):
        return []
    order = rng.permutation(len(jj)) if weight is None else np.argsort(-(weight[jj, ii] + 0.3 * rng.random(len(jj))))
    out = []
    for k in order[:6000]:
        if all((jj[k] - a) ** 2 + (ii[k] - b) ** 2 >= (gap / S.CELL) ** 2 for a, b in out):
            out.append((int(jj[k]), int(ii[k])))
            if len(out) >= n:
                break
    return out


def snow_cap(G, name, at, rad, share=0.64):
    """A peak's snow: a mantle over its top third, written as the prop mesh `name` (its origin at `at`, the sea's
    level). The bake's own snow is a slab on every level top, and a face of pillars seen from the south is nearly all
    risers: grey rock with white edges. This lies as snow does: a hand to a foot on every top, and the steps and
    hollows between the pillars filled, so the top third is white and rock stands through it only towards its edge; its lower edge wanders, lower in the gullies and in the shade. Made from the plan's own
    heights at every bake, so it fits the ground whatever was changed. -> the mesh's quads."""
    import rdkit as K
    h = G["h"]
    n = int(2 * rad / S.CELL)
    j0, i0 = int((at[1] - rad + S.HALF) / S.CELL), int((at[0] - rad + S.HALF) / S.CELL)
    sl = (slice(j0, j0 + n), slice(i0, i0 + n))
    hc, Xc, Yc = h[sl], G["X"][sl], G["Y"][sl]
    sm = gauss(hc, 4.0)
    line = share * float(hc.max()) + 9.0 * (fbm(Xc, Yc, 30.0, 431, 2) - 0.5) * 2.0 - 18.0 * gauss(LAST["gully"][sl], 3.0)
    if "sunf" in G:
        line = line + 9.0 * np.clip(G["sunf"][sl], -1.0, 1.0)
    on = (sm > line) & LAST["horn"][sl] & (np.hypot(Xc - at[0], Yc - at[1]) < rad - 1.0) & ~G["bed"][sl]
    deep = smooth(sm - line, 0.0, 9.0)
    # (the mantle: the ground's own envelope, the highest ground within 2 m smoothed over 1.5 m. High on the peak the
    # snow lies up to it, 9 m deep at the most: the steps between the pillars are under it and the tallest faces
    # stand out of it as ribs of rock; towards its lower edge it thins to a hand on the tops)
    env = gauss(ndimage.maximum_filter(hc, 9, mode="nearest"), 3.0) + 0.3
    top = hc + 0.3 + np.clip(env - hc - 0.3, 0.0, 9.0) * deep
    top = np.round(top * 2.0) / 2.0
    code = np.where(on, np.round(top * 2.0) * 1000.0 + np.round(hc), -1.0)
    m = K.Mesh(name, seed=840)
    for c in np.unique(code[on]):
        mask = code == c
        jj, ii = np.nonzero(mask)
        a, b, c0, d = jj.min(), jj.max() + 1, ii.min(), ii.max() + 1
        for (r0, q0, r1, q1) in K._greedy(mask[a:b, c0:d]):
            lv = float(top[a + r0, c0 + q0])
            bot = float(hc[a + r0:a + r1, c0 + q0:c0 + q1].min()) - 0.1
            xa, xb = (c0 + q0) * S.CELL - rad, (c0 + q1) * S.CELL - rad
            ya, yb = (a + r0) * S.CELL - rad, (a + r1) * S.CELL - rad
            m.box(((xa + xb) * 0.5, (ya + yb) * 0.5, (lv + bot) * 0.5), (xb - xa + 0.06, yb - ya + 0.06, lv - bot), "far_snow", edges=False, ground=1.0, skip=("-z",))
    if m.count():
        m.export(collision="none")
    return m.count()


SNOW_CAPS = (("SM_RD_PzSnowCap_W", 0, 62.0), ("SM_RD_PzSnowCap_E", 4, 54.0))      # mesh, the summit of PEAKS, the radius it may lie in


def props(G, add):
    """The region's own props (perazim_bake.props calls it): add(mesh, x, y, yaw, scale, tags, z or None). Drifts of
    old snow in the gullies and on the shaded ledges under the snow line and down the dry couloir; boulders on the
    talus. (The long bridge and the mines' things are the lead's to place: perazim_bake.props.)"""
    if not LAST:
        return
    import pzassets_peaks  # noqa: F401  (registers this region's meshes with rdassets)
    h, X, Y = G["h"], G["X"], G["Y"]
    rng = np.random.default_rng(4117)
    north = G["seam"] > 2.0 * S.SEAM_BAND
    level = (ndimage.maximum_filter(h, 7) - ndimage.minimum_filter(h, 7)) <= 0.5            # (3 m of level ground: a drift lies on it whole)
    shade = np.clip(-G["sunf"], 0.0, 1.0) if "sunf" in G else np.zeros(h.shape)
    line = SNOW_LINE - 8.0
    old = north & LAST["horn"] & level & (h > line - 44.0) & (h < line + 8.0) & ((gauss(LAST["gully"], 4.0) > 0.12) | (shade > 0.1))
    for (j, i) in _spread(old, 46, 7.0, rng, weight=gauss(LAST["gully"], 2.0) + shade + (h - line) / 40.0):
        add("SM_RD_PzSnow_%s" % "AB"[int(rng.integers(0, 2))], X[j, i], Y[j, i], float(rng.uniform(0, 360)), float(rng.uniform(0.36, 0.5)), (), float(h[j, i]))
    q = S.chaikin(GORGE, 2)
    for k in range(1, len(q) - 1):                                                  # (down the dry couloir, as far as the head fall)
        x, y = q[k][0] + float(rng.uniform(-1.0, 1.0)), q[k][1]
        z = float(_at(h, np.float64(x), np.float64(y)))
        if z < line + 4.0:
            add("SM_RD_PzSnow_B", x, y, float(rng.uniform(0, 360)), float(rng.uniform(0.55, 0.8)), (), z)
    fans = north & (LAST["scree"] > 0.6) & (h < 80.0) & (G["pathd"] > 5.0) & ~G["spur"] & ~G["shelf"] & ~G["bed"] & (G["dwater"] > 3.0) & (G["pads_w"] < 0.1)
    for (name, k, rad) in SNOW_CAPS:
        at = PEAKS[k]["at"]
        nq = snow_cap(G, name, at, rad)
        print("  peaks: %s, %d quads" % (name, nq))
        if nq:
            add(name, at[0], at[1], 0.0, 1.0, (), 0.0)
    # (boulders: where the talus is not steep, and each set down on the LOWEST ground under it, a hand in: half buried
    # on its uphill side as a fallen block is, nothing of it over air)
    import rdassets as A
    easy = (ndimage.maximum_filter(h, 7) - ndimage.minimum_filter(h, 7)) <= 1.1
    for (j, i) in _spread(fans & easy, 40, 9.0, rng):
        mesh, sc = "SM_RD_Boulder_%s" % "ABC"[int(rng.integers(0, 3))], float(rng.uniform(0.7, 1.3))
        lo, hi = A.get(mesh).bounds()
        n = int(math.ceil(float(max(np.abs(lo[:2]).max(), np.abs(hi[:2]).max())) * sc / S.CELL)) + 1
        z = float(h[max(j - n, 0):j + n + 1, max(i - n, 0):i + n + 1].min()) - 0.05
        add(mesh, X[j, i], Y[j, i], float(rng.uniform(0, 360)), sc, (), z)


def _wrap_layers():
    """The ground's layers on a spur and the mountains' pines (as perazim_coast does for its beaches and blossom: the
    bake's layers() and place_trees() wrapped, this side of the seam only). The bake paints a track as the pale packed path with cobbles, and on a hillside every quarter-slab
    step of that is a pale tread over a dark riser: a stair of stone, the very thing the owner does not want. On a
    spur the way is the turf itself with a trodden line of earth down its middle, broken by the grass: the material
    draws a step in turf as turf all the way down. The tracks on the level shelves stay as they are."""
    import sys
    for mod in (sys.modules.get("perazim_bake"), sys.modules.get("__main__")):
        if mod is None or not hasattr(mod, "layers") or getattr(mod.layers, "_peaks", False):
            continue
        orig = mod.layers

        def layers(G, F, orig=orig):
            L, FM = orig(G, F)
            f = L["path"].shape[0] // G["h"].shape[0]
            up = lambda a: np.repeat(np.repeat(a, f, axis=0), f, axis=1)
            way = up(gauss((G["spur"] & (G["seam"] > 0.0)) * 1.0, 3.0))
            w = smooth(way, 0.25, 0.6)
            trod = up((1.0 - smooth(G["pathd"], 0.5, 1.5)) * smooth(noise(G["X"], G["Y"], 2.6, 441), 0.25, 0.6))
            for k, keep in (("path", 0.0), ("cobble", 0.0), ("gravel", 0.25)):
                L[k] = L[k] * (1.0 - w * (1.0 - keep))
            L["dirt"] = np.clip(L["dirt"] * (1.0 - 0.5 * w) + 0.6 * trod * w, 0.0, 1.0)
            return L, FM

        layers._peaks = True
        mod.layers = layers
        orig_t = mod.place_trees

        def place_trees(G, orig=orig_t, mod=mod):
            """More pines on the mountains: the bake sets one tree in 21 m2 at the most, an open wood; the concept's
            ledges are thick with pines. A second, finer cast north of the seam (3.3 m), where the cover is, none
            within 2.4 m of a tree that stands."""
            SC = orig(G)
            x, y, r1, r2, r3 = mod.jitter(3.3, 611)
            cover = mod.at(G["trees"], x, y) * (mod.at(G["seam"], x, y) > S.SEAM_BAND)
            keep = r1 < cover * 0.7
            for (kx, ky, kr) in G.get("keep_out", []):
                keep &= np.hypot(x - kx, y - ky) > kr + 1.0
            x, y, r2, r3 = x[keep], y[keep], r2[keep], r3[keep]
            have = G.get("tree_xy", np.zeros((0, 2)))
            if len(have) and len(x):
                d, _ = cKDTree(have).query(np.stack([x, y], axis=1))
                x, y, r2, r3 = x[d > 2.4], y[d > 2.4], r2[d > 2.4], r3[d > 2.4]
            z = mod.at(G["h"], x, y) - 0.1
            size = r2 ** 2.0
            yaw = (360.0 * r2 * 5.77) % 360.0
            for k, nm in enumerate("ABC"):
                sel = np.where(size > 0.6, 2, np.where(size > 0.2, 0, 1)) == k
                a = np.stack([x[sel], y[sel], z[sel], yaw[sel], 0.7 + 0.4 * r3[sel]], axis=1).astype(np.float32)
                mesh = "SM_RD_Pine_%s_Trunk" % nm
                SC[mesh] = np.concatenate([SC[mesh], a]) if mesh in SC else a
            G["tree_xy"] = np.concatenate([have, np.stack([x, y], axis=1)]) if len(have) else np.stack([x, y], axis=1)
            print("  peaks: %d more pines on the mountains" % len(x))
            return SC

        mod.place_trees = place_trees
        print("peaks: the bake's layers and place_trees are wrapped (a spur's way is turf and trodden earth; more pines on the mountains)")


def ecology(G, E):
    """The region's say in what grows where (perazim_bake.ecology calls it after its own rules): E holds the fields
    `trees` (0..1 cover), `cold` (0..1 conifers), `hard` (no tree). Pines on every ledge of the mountains, thinning with
    height: the treeline is no contour (higher on the shoulders, bare tongues down the gullies); the shelves stay open
    in their middle, their rims wooded."""
    _wrap_layers()
    h, X, Y = G["h"], G["X"], G["Y"]
    north = G["seam"] > 0.0
    line = 88.0 + 14.0 * (fbm(X, Y, 40.0, 361, 2) - 0.5) * 2.0
    if LAST:
        line = line - 34.0 * smooth(gauss(LAST["gully"], 3.0), 0.15, 0.5)
    thin = 1.0 - smooth(h, line - 34.0, line)
    grove = smooth(fbm(X, Y, 26.0, 363, 2), 0.3, 0.5)
    woods = 0.8 + 0.2 * grove                                                     # (pines on every ledge)
    if LAST:
        sd = LAST["shelf_sd"]
        on_shelf = sd > 0.0
        rim = (1.0 - smooth(sd, 5.0, 13.0 + 8.0 * noise(X, Y, 28.0, 365))) * smooth(fbm(X, Y, 21.0, 367, 2), 0.36, 0.52)
        woods = np.where(on_shelf, np.maximum(rim, 0.5 * smooth(fbm(X, Y, 34.0, 369, 2), 0.56, 0.68)), np.where(LAST["soft"] > 0.5, 0.3 + 0.6 * grove, woods))
        woods = woods * (1.0 - 0.75 * LAST["scree"])
        # (the plunge basin and the gorge's floor: open, so that the falls are seen)
        woods = np.where(LAST["basin"] | LAST["gorge"], 0.12 * grove, woods)
        G["rock"] = np.maximum(G["rock"], 0.75 * LAST["scree"] * north)             # (scree is bare: the ground's layers read it as rock's ledges)
    # (the bake lets no tree stand where the ground SMOOTHED over 2 m is steep, which is every ledge under 10 m wide
    # between two walls: the concept's pines stand on exactly those. Where the ground itself is level over 3 m the
    # cover asked for is raised by what the bake will take off again, so the ledges are wooded and the treeline still
    # thins as it should)
    want = np.maximum(E["trees"] * 0.6, woods) * thin
    gy, gx = np.gradient(gauss(h, 4.0), S.CELL)
    drop3 = ndimage.maximum_filter(h, 3) - ndimage.minimum_filter(h, 3)
    stand = (1.0 - smooth(np.hypot(gx, gy), 0.5, 1.2)) * (1.0 - smooth(drop3, 0.5, 1.2))
    level = (ndimage.maximum_filter(h, 7) - ndimage.minimum_filter(h, 7)) <= 0.6
    # (phase 3, the lead: the bake itself now lets a tree stand wherever the ground is level over 3 m north of the seam,
    # perazim_bake.ecology; the cover asked for is no longer raised here: `want / stand` on those cells)
    E["trees"] = np.where(north, want, E["trees"])
    E["cold"] = np.where(north, np.maximum(E["cold"], 0.82 + 0.18 * smooth(h, 30.0, 44.0)), E["cold"])
