#!/usr/bin/env python3
"""Baal-Perazim (/Game/Maps/L_Perazim, map key perazim): what the map's two regions share. THE CONTRACT IN CODE
(Docs/UE59/PERAZIM.md, "The contract"): the grid, the datum, the seam between the regions, the starts, the five mines,
the long bridge's ends, the river's gate. The lead owns this file; a region agent changes nothing here (ask the lead).

The map: 720 m square, +X east, +Y north, the sea at level 0. An island (the concept: References/Redesign/
perazim_concept.png; a pixel (px, py) of it lies at x = (px - 630) * 0.4, y = (870 - py) * 0.4 for LOW ground; high ground
stands further south than it is drawn, about 0.8 m a metre of height).

    peaks  (Tools/redesign/perazim_peaks.py)   everything north of the SEAM: the twin peaks, their shelves and spurs, the
                                               gorge, the long bridge, the stream and the great fall, its plunge pool
    coast  (Tools/redesign/perazim_coast.py)   the island's whole outline (the massif's sea cliffs too) and everything
                                               south of the SEAM: meadows, plains, the river below the gate, the
                                               peninsula, the headlands, beaches, the harbours
"""
import math
import os
import sys

import numpy as np
from scipy import ndimage

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(os.path.dirname(HERE), "ue59"))
import valley_plan as VP  # noqa: E402  (noise, the block mesher's helpers; nothing of the Valley is written)
from valley_plan import noise, fbm, chaikin, mine_frame  # noqa: E402,F401
import highcliff_plan as HP  # noqa: E402  (helpers only: smooth, gauss, slabs, lobe, the river's bed, the shore's taper)
from highcliff_plan import smooth, gauss, slabs, hash01, lobe, pad_weight, resample, frame, box1, shore_depth, beach_rise, rot, in_rect  # noqa: E402,F401

ROOT = os.path.dirname(os.path.dirname(HERE))
SRC = os.path.join(ROOT, "SourceArt")
# PERAZIM_TAG: a region agent's scratch build (peaks / coast): its own bake folder, content folder and level, so that
# nobody but the lead writes L_Perazim's (Docs/UE59/PERAZIM.md, "Previews and builds").
TAG = os.environ.get("PERAZIM_TAG", "")
NAME = "Perazim" + ("_" + TAG if TAG else "")
KEY = "perazim" + ("_" + TAG if TAG else "")
OUT = os.path.join(ROOT, "Saved", NAME)
RD_OUT = os.path.join(SRC, "Redesign", NAME)
HALF, CELL = 360.0, 0.5
N = int(2 * HALF / CELL)                           # 1440 columns a side
CHUNK = 160                                        # 80 m chunks: 9 x 9
SLAB = CELL / 4.0
SEA = 0.0
SUN = (0.5, -0.87)

# ---- the datum: the lowland's own plane (m), 9.5 at the mountains' foot, 6.5 in the south. The coast's land is the
# datum and its relief, the peaks' land the datum and its rise; at the seam both are the datum, so they meet whatever
# either agent does.
DATUM_S, DATUM_N = 6.5, 9.5


def datum(Y):
    return DATUM_S + (DATUM_N - DATUM_S) * smooth(Y, -120.0, 100.0)


# ---- the seam: the massif's foot, from the west coast to the east coast (x, y). North of it is `peaks`, south `coast`.
# Within SEAM_BAND of it the land is the datum itself (plus what the plan cuts: the river, mine 3's yard): neither
# region shapes that strip. The gates are where the ways cross it (x, y, the ground's height there).
SEAM = [(-300.0, 104.0), (-128.0, 104.0), (-100.0, 103.0), (-60.0, 107.0), (-20.0, 110.0), (20.0, 112.0), (48.0, 110.0), (76.0, 104.0), (104.0, 106.0), (140.0, 102.0),
        (176.0, 92.0), (212.0, 86.0), (300.0, 86.0)]
SEAM_BAND = 8.0
GATE_W = (-112.0, 104.0)                           # the west way: the bench's west spur comes down to the meadow here (and on to mine 3 and the harbour)
GATE_M = (40.0, 111.0)                             # the middle way: the bench's east spur, down to the pools' meadow
GATE_E = (220.0, 88.0)                             # the east way: the low shelf's spur, down to the east plain
# the river's gate: where the plunge pool's outflow leaves `peaks` (x, y) and the water's level there; the peaks' reach
# ends on it, the coast's first reach starts on it
RIVER_GATE = (76.0, 104.0)
RIVER_GATE_Z = 8.0

# ---- the starts (the castles' places and the ground's level there)
CASTLE0 = (-34.0, 214.0)                           # player one: the home shelf (the concept's green circle)
HOME_Z = 36.0
CASTLE1 = (-36.0, -238.0)                          # player two: the south headland (the red circle)
# (the owner, 11 Dec 2026: "I want the enemy base to have elevated cliffs ... this entire area": the whole south of the
# island is a TABLELAND, TABLE_Z over the sea, behind sea cliffs; perazim_coast.TABLE. The town stands on it)
TABLE_Z = 18.0
TOWN1_Z = TABLE_Z
START0 = (CASTLE0[0] + 20.0, CASTLE0[1] - 10.0)
START1 = (CASTLE1[0] + 16.0, CASTLE1[1] + 20.0)

# ---- the five mines: the portal's threshold, its yaw (the mouth faces -Y turned by it: the hill is at +Y turned), the
# floor's level, the owner (region) of its surroundings. The plan cuts the portal, yard and tunnel (perazim_plan.mines).
# (11 Dec 2026, the owner: the mines SINK INTO THE GROUND, as Lanternwick Falls' quarries do. `ground`: the level of the land
# before the portal (what `floor` was); `floor`: the pit's, `sink` under it; `way`: the bearing (degrees from the tunnel's
# line out of the hill, + to the mine's left) of the eased hollow way up out of the pit. perazim_plan.playable cuts it)
SINK_LOW, SINK_HIGH = 3.0, 2.0
MINES = dict(
    summit=dict(pos=(-17.0, 284.0), yaw=-90.0, ground=50.0, sink=SINK_HIGH, way=-30.0, team="Neutral", region="peaks"),      # 1: the summit shelf, under the west peak
    east=dict(pos=(165.0, 215.0), yaw=35.0, ground=44.0, sink=SINK_HIGH, way=-35.0, team="Neutral", region="peaks"),         # 2: the east mountain's mid shelf
    meadow=dict(pos=(-70.0, 118.0), yaw=0.0, ground=9.5, sink=SINK_LOW, way=-28.0, team="Neutral", region="coast"),         # 3: the north meadow's north-west corner, in the bench's cliff
    blossom=dict(pos=(-172.0, -98.0), yaw=135.0, ground=8.0, sink=SINK_LOW, way=25.0, team="Neutral", region="coast"),     # 4: the cherry-blossom peninsula
    south=dict(pos=(-86.0, -178.0), yaw=90.0, ground=TABLE_Z, sink=SINK_LOW, way=-30.0, team="Neutral", region="coast"),    # 5: above-left of player two, on the tableland
)
for _m in MINES.values():
    _m["floor"] = _m["ground"] - _m["sink"]
MINE_TAGS = dict(summit="SummitMine", east="EastMine", meadow="MeadowMine", blossom="BlossomMine", south="SouthMine")

# ---- the long bridge over the gorge: its ends (on the home shelf's east rim and the landing shelf's west rim) and deck
LONG_BRIDGE = dict(a=(41.0, 193.0), b=(93.0, 186.0), z=36.0)

# ---- what the plan does to every stretch of ground, whoever shaped it
CLIFF_SEA = 3.0                                    # the sea cliffs' envelope: no land higher than 0.6 + CLIFF_SEA x metres from the waterline
WALK_GRADE = 0.30                                  # a walkable hillside's steepest stretch (a spur's profile is checked against it)


def grid():
    xs = -HALF + CELL * (np.arange(N) + 0.5)
    X, Y = np.meshgrid(xs, xs)
    return xs, X, Y


def poly_mask(pts, rounds=2, closed=True):
    """A polygon (world metres) on the grid -> bool, its corners rounded `rounds` times."""
    from PIL import Image, ImageDraw
    p = [(float(a), float(b)) for a, b in pts]
    if rounds:
        q = chaikin(p + [p[0], p[1]], rounds) if closed else chaikin(p, rounds)
        p = q
    im = Image.new("L", (N, N), 0)
    ImageDraw.Draw(im).polygon([((x + HALF) / CELL, (y + HALF) / CELL) for x, y in p], fill=1)
    return np.asarray(im, bool)


def poly_sdf(pts, rounds=2):
    """Metres inside a polygon (> 0 inside, < 0 outside), on the grid."""
    m = poly_mask(pts, rounds)
    return (ndimage.distance_transform_edt(m) - ndimage.distance_transform_edt(~m)) * CELL


def line_d(X, Y, pts):
    """-> (metres from the polyline, the metres along it of the nearest point, its length)."""
    d, _, along = VP.polyline(X, Y, [(p[0], p[1], 0.0) for p in pts])
    L = float(sum(math.hypot(q[0] - p[0], q[1] - p[1]) for p, q in zip(pts[:-1], pts[1:])))
    return d, along, L


def seam_side(X, Y):
    """Metres north of the seam (> 0: peaks, < 0: coast)."""
    sx = np.array([p[0] for p in SEAM])
    sy = np.array([p[1] for p in SEAM])
    d, _, _ = VP.polyline(X, Y, [(p[0], p[1], 0.0) for p in SEAM])
    return np.where(Y >= np.interp(X, sx, sy), d, -d)


def region_w(X, Y):
    """-> (peaks' weight, coast's weight): each 0 within SEAM_BAND of the seam, 1 from 2 x SEAM_BAND on its own side."""
    s = seam_side(X, Y)
    return smooth(s, SEAM_BAND, 2.0 * SEAM_BAND), smooth(-s, SEAM_BAND, 2.0 * SEAM_BAND)


def ease(t, flat=0.35):
    """A hillside's profile, 0..1 over 0..1: gentle at the foot and the brow, steeper between (a blend of a straight
    line and a smooth step: its steepest stretch is 1 + flat / 2 times the mean grade)."""
    t = np.clip(t, 0.0, 1.0)
    return (1.0 - flat) * t + flat * t * t * (3.0 - 2.0 * t)


def _profile_table(shoulder=0.52):
    """A hillside's profile, 0..1 over 0..1: gentle at the foot and the brow, and easing on a shoulder half way (land
    rises, slackens, rises again: no ramp has one grade). Its steepest stretch is about 1.3 times the mean.
    (The spurs' of perazim_peaks, moved here on 11 Dec 2026 so the coast's ascents use the very same profile.)"""
    t = np.linspace(0.0, 1.0, 401)
    g = 0.5 + 0.5 * np.sin(np.pi * t) ** 0.7 * (1.0 - 0.55 * np.exp(-((t - shoulder) / 0.1) ** 2))
    p = np.concatenate([[0.0], np.cumsum((g[1:] + g[:-1]) * 0.5)])
    return t, p / p[-1]


_PROFILES = {}


def profile(t, shoulder=0.52):
    """The spurs' hillside profile (see _profile_table); `shoulder`: where along it the land slackens."""
    key = round(float(shoulder), 3)
    if key not in _PROFILES:
        _PROFILES[key] = _profile_table(key)
    pt, pp = _PROFILES[key]
    return np.interp(np.clip(t, 0.0, 1.0), pt, pp)


def strata(h, X, Y, rock, step=(2.0, 4.5), seed=71, wander=2.5):
    """Rock in beds: where `rock` is 1 the ground stands in steps of irregular height (step[0] .. step[1] m), each bed's
    top a ledge; the beds' levels wander over the land (a ledge pinches out along the face, as real bedding does: no
    contour line runs round the mountain). -> the height, blended by `rock`."""
    n = wander * (fbm(X, Y, 85.0, seed, 3) - 0.5) * 2.0 + 0.6 * (noise(X, Y, 14.0, seed + 3) - 0.5)
    v = h + n
    period = 12.0
    # irregular levels within each period of 12 m: cut at fixed fractions that differ from period to period
    k = np.floor(v / period)
    f = v / period - k
    out = np.zeros(h.shape)
    cuts_all = {}
    for kk in np.unique(k).astype(int):
        r = np.random.default_rng(seed * 7919 + int(kk) * 104729 & 0x7FFFFFFF)
        cuts, c = [0.0], 0.0
        while True:
            c += float(r.uniform(step[0], step[1])) / period
            if c > 1.0 - step[0] * 0.5 / period:
                break
            cuts.append(c)
        cuts_all[kk] = np.array(cuts)
    for kk, cuts in cuts_all.items():
        m = k == kk
        i = np.clip(np.searchsorted(cuts, f[m], side="right") - 1, 0, len(cuts) - 1)
        out[m] = (kk + cuts[i]) * period
    hq = out - n
    # the foot of a face (phase 3; the coast's open point 5): a column of the face beside lower ground that no rock stands
    # in (sand, turf) was taken down to the bed UNDER that ground: a ditch one column wide and up to 0.75 m deep at the
    # foot of every bluff, a shadow line. No column within 2 m of such ground goes under it.
    base = np.where(rock < 0.02, h, np.inf)
    foot = ndimage.minimum_filter(base, 9, mode="nearest")
    hq = np.where(np.isfinite(foot) & (foot <= h), np.maximum(hq, foot), hq)
    return h + rock * (hq - h)


def coarse(fn, G, factor=4):
    """fn(X, Y) worked out on a grid `factor` times coarser and brought back to the plan's (a smooth field only)."""
    n = N // factor
    cell = CELL * factor
    xs = -HALF + cell * (np.arange(n) + 0.5)
    Xc, Yc = np.meshgrid(xs, xs)
    a = fn(Xc, Yc)
    idx = (np.arange(N) + 0.5) / factor - 0.5
    J, I = np.meshgrid(idx, idx, indexing="ij")
    return ndimage.map_coordinates(a, [J, I], order=1, mode="nearest")
