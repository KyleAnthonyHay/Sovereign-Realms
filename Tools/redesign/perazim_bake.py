#!/usr/bin/env python3
"""Baal-Perazim, everything the editor bakes: the redesign's ground, cliffs, dressing, trees, layout and water, from the
plan (Tools/redesign/perazim_plan.py). Made from Highcliff's bake (highcliff_bake.py): what is the same is copied here so
that neither map's bake can break the other's. The LEAD's file; the regions' say is in their hooks
(perazim_peaks.props / ecology, perazim_coast.props / ecology).

    Tools/.venv/Scripts/python.exe Tools/redesign/perazim_bake.py [--quick] [--no-ground] [--plants-only] [--region peaks|coast]

    --quick       the plan, the walk and the ecology only
    --no-ground   only the layout, the scatter and the json (the ground chunks, facing and dressing glbs are kept)
    --plants-only the masks and Saved/<Name>/scatter.* only
    --region <r>  only the meshes of the 80 m chunks that touch that region (a region agent's scratch build: set
                  PERAZIM_TAG=<r> as well, so that it is written to its own folders; Docs/UE59/PERAZIM.md)

Writes (NAME is Perazim, or Perazim_<PERAZIM_TAG>):
  SourceArt/<key>.json                        the layout for the editor and the AI (buildings, markers, teams, rivers ...)
  SourceArt/<key>_terrain.npz                 heights, water, moisture, the paths
  SourceArt/Redesign/<key>.json               the redesign level's list: chunks, props, lamps, trees, sun, sky
  SourceArt/Redesign/<NAME>/*.glb             the ground (81 chunks of 80 m, collision = its faces), the cliffs' facing,
                                              the baked stone, the vines, the blockers of decor taller than 15 cm
  SourceArt/Redesign/<NAME>/T_<NAME>_MaskA/B.png  the ground's layers at 25 cm (2880 x 2880)
  Saved/<NAME>/*.bin, index.json              the water's quads (Tools/ue59/build_valley.py bakes them)
  Saved/<NAME>/scatter.json, .f32             every tree and plant (the level's AVLForest)
"""
import json
import math
import os
import sys
import time

import numpy as np
from scipy import ndimage as ndi
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import perazim_plan as P  # noqa: E402
import perazim_shared as S  # noqa: E402
import perazim_peaks as PK  # noqa: E402
import perazim_coast as CO  # noqa: E402
import rdkit as K  # noqa: E402
import rdassets as A  # noqa: E402
import hcassets as HA  # noqa: E402,F401   (registers Highcliff's props with rdassets.get: the pines, boulders, rails ...)
import pzassets as PA  # noqa: E402        (this map's own: the plank bridge, player two's zig-zag pier and wharf)
import pzassets_peaks as PAP  # noqa: E402,F401  (registers the peaks' props: the long bridge on its stone piers, the snow)
import rddress as D  # noqa: E402
import lookmine_plan as LP  # noqa: E402
import glb_conform as GC  # noqa: E402
import walkways as WK  # noqa: E402
from rdkit import Mesh, rot_z, rot_x, rot_y  # noqa: E402
from rdassets import chipped, stone_tint  # noqa: E402
VP = P.VP
from valley_plan import Quads, write_quads, mesh_chunk, water_quads, seams, GRASS, DIRT, STONE, GRAVEL, MOSSY, COBBLE, SNOW, LEAVES, GRASS_SIDE, PATH, FARLEAF  # noqa: E402

WK.DECK.update(PA.DECKS)                                  # (the decks of this map's bridges, for walkways.py)
N, CELL, HALF, CHUNK = P.N, P.CELL, P.HALF, P.CHUNK
X0 = Y0 = -HALF
MF = 2                                                    # the masks: 25 cm
SEED = 41
SUN_NOON = (230.0, 55.0)                                  # bearing (clockwise from north) and elevation of the level's midday sun
SUNV = (math.sin(math.radians(SUN_NOON[0])), math.cos(math.radians(SUN_NOON[0])), SUN_NOON[1])
WINDOW = None                                             # --region: (x0, y0, x1, y1), only the chunks that touch it are meshed
SNOW_LINE = 102.0                                         # snow lies on the level tops above about this (it wanders 20 m; lower in the shade)


def in_window(x, y, side=80.0):
    """Is the `side` m chunk a point lies in one that is baked (--region)?"""
    if WINDOW is None:
        return True
    cx, cy = math.floor((x - X0) / side) * side + X0, math.floor((y - Y0) / side) * side + Y0
    return cx < WINDOW[2] and cx + side > WINDOW[0] and cy < WINDOW[3] and cy + side > WINDOW[1]


def at(a, x, y):
    j = np.clip(((np.asarray(y) - Y0) / CELL).astype(int), 0, N - 1)
    i = np.clip(((np.asarray(x) - X0) / CELL).astype(int), 0, N - 1)
    return a[j, i]


def hz(G, x, y):
    return float(at(G["h"], np.float64(x), np.float64(y)))


# ------------------------------------------------------------------------------------------------ the ground's layers
def layers(G, F):
    """The ground material's weights at 25 cm (rddress.ground_layers, then what this map adds: beaches, banks, beds,
    the mines' yards, the keep's court)."""
    t0 = time.time()
    FM = {k: D.up(v, MF, 1 if v.dtype != bool else 0) for k, v in F.items()}
    up0 = lambda a: D.up(np.asarray(a, np.float64), MF, 0)
    up1 = lambda a: D.up(np.asarray(a, np.float64), MF, 1)
    MX, MY = D.grid_xy((N * MF, N * MF), CELL / MF, X0, Y0)
    track_d = up1(np.minimum(G["pathd"], 60.0))
    worn = np.zeros(G["h"].shape)
    yards = []
    for name, m in G["mines"].items():
        (ex, ey), (fx, fy) = P.mine_frame(m["pos"][0], m["pos"][1], m["yaw"])
        u = (G["X"] - m["pos"][0]) * ex + (G["Y"] - m["pos"][1]) * ey
        v = (G["X"] - m["pos"][0]) * fx + (G["Y"] - m["pos"][1]) * fy
        # (11 Dec 2026: the yard is the pit's floor, and the hollow way up out of it)
        worn = np.maximum(worn, ((v < 0.5) & (np.hypot(G["X"] - m["pit"][0], G["Y"] - m["pit"][1]) < P.PIT_R - 0.5)) * 1.0)
        dw_, aw_, Lw_ = S.line_d(G["X"], G["Y"], P.chaikin(m["way"], 2))
        worn = np.maximum(worn, ((v < 0.5) & (dw_ < 1.8) & (aw_ < P.PIT_R + m["sink"] / P.PIT_GRADE)) * 1.0)
        yards += [(m["pos"][0] - fx * 2.0, m["pos"][1] - fy * 2.0, 5.5), (m["pos"][0] - fx * 9.0 + ex * 5.0, m["pos"][1] - fy * 9.0 + ey * 5.0, 4.0)]
    for b in G["NET"]["bridges"].values():
        for e in (b["a"], b["b"]):
            yards.append((e[0], e[1], 3.0))
    L = D.ground_layers(FM, up0(worn), track_d, 1.5, CELL / MF, X0, Y0, SEED, yards)
    n2 = K.value_noise(MX, MY, 2.2, SEED + 5)
    n3 = K.value_noise(MX, MY, 9.0, SEED + 6)
    water = ~np.isnan(G["water"])
    dwater = up1(np.minimum(G["dwater"], 40.0))
    sea_d = up1(np.minimum(np.maximum(G["sds"], -10.0), 60.0))
    # beaches: pale sand (the path layer) with shingle (gravel) in bands and pale cobbles at the waterline
    beach = np.maximum((1.0 - D.smooth(8.0, 16.0 + 6.0 * n3, sea_d)) * up0(G["h"] < 2.0), up1(G["beach"]) * up1(1.0 - P.smooth(G["h"], 2.2, 3.4))) * (sea_d > -0.5)
    L["path"] = np.clip(np.maximum(L["path"], beach * (0.75 + 0.5 * n2)), 0, 1)
    L["gravel"] = np.clip(np.maximum(L["gravel"], beach * D.smooth(0.55, 0.75, n2) + (1.0 - D.smooth(0.0, 2.5, sea_d)) * 0.8), 0, 1)
    # river and lake banks: gravel and set stones by the water, moss where it is wet
    bank = (1.0 - D.smooth(0.4, 2.6, dwater)) * up0(~water)
    L["gravel"] = np.clip(np.maximum(L["gravel"], bank * (0.45 + 0.7 * n2)), 0, 1)
    L["cobble"] = np.clip(np.maximum(L["cobble"], (1.0 - D.smooth(0.0, 1.0, dwater)) * (0.35 + 0.8 * n2) * up0(~water)), 0, 1)
    L["moss"] = np.clip(np.maximum(L["moss"], (1.0 - D.smooth(1.0, 7.0, dwater)) * 0.5 * D.smooth(0.4, 0.7, n3) * (1.0 - L["path"])), 0, 1)
    # beds under water: gravel and earth
    wm = up0(water)
    L["gravel"] = np.where(wm > 0.5, np.clip(0.55 + 0.6 * (n2 - 0.5), 0, 1), L["gravel"])
    L["dirt"] = np.where(wm > 0.5, np.clip(0.4 + 0.8 * (n3 - 0.5), 0, 1), L["dirt"])
    L["path"] = np.where((wm > 0.5) & (sea_d < 0), np.clip(0.7 + 0.5 * (n3 - 0.5), 0, 1), L["path"])
    # the harbours (10 Dec 2026): a quay is set stone from wall to wall, no sand, shingle or moss on it (its ramp is a
    # packed road: the path layer, from the plan's pathd)
    qm = up0(G["quay"]) > 0.5
    for k in ("dirt", "path", "gravel", "moss"):
        L[k] = np.where(qm, 0.0, L[k])
    L["cobble"] = np.where(qm, 1.0, L["cobble"])
    # the grass's warmth (M_RD_Ground's lush mask, B.g: 0 a dry, sunlit, warm yellow-green, 1 a cool deep green): the
    # sun-facing slopes and the open tops and brinks warm and dry, the wet ground, the shade of the woods and of the
    # slopes turned from the sun cool and deep; broad patches and a fine grain so no field is one colour (second pass)
    sunf = up1(np.clip(G["sunf"], -1, 1))
    wet = up1(G["wet"])
    woods = up1(np.clip(G["treeb"] * 2.0, 0, 1))
    brink = up1(np.clip(P.smooth(G["drop3"], 0.3, 1.0) + 0.0, 0, 1))
    patch = K.value_noise(MX, MY, 38.0, SEED + 11) - 0.5
    L["lush"] = np.clip(0.5 + 0.55 * (wet - 0.45) - 0.9 * sunf + 0.45 * woods - 0.15 * brink + 0.5 * patch + 0.25 * (n2 - 0.5) + 0.25 * L["shade"], 0, 1)
    # the rock's ledges (the beds' tops on the cliffs and the horns): scree and bare stone, moss in the shade, little grass
    rock = up1(G["rock"])
    L["gravel"] = np.clip(np.maximum(L["gravel"], rock * (0.55 + 0.6 * n2)), 0, 1)
    L["cobble"] = np.clip(np.maximum(L["cobble"], rock * D.smooth(0.5, 0.7, n3) * 0.8 * up1(P.smooth(G["h"], 40.0, 70.0))), 0, 1)
    L["moss"] = np.clip(np.maximum(L["moss"], rock * D.smooth(0.5, 0.7, n3) * 0.6 * (1.0 - up1(P.smooth(G["h"], 70.0, 100.0)))), 0, 1)
    print("layers: %.0f s" % (time.time() - t0))
    return L, FM


# ------------------------------------------------------------------------------------------------ the ground's mesh
def terrain(name, H, x0, y0, cell, lip, back, skirt=40.0, ghost=None):
    """lookmine_plan.terrain, but every upright face of the ground that no rock stands in front of (a step's riser, a
    bank) is the GROUND's own: M_RD_Ground draws it as the ground's side (a turf lip over soil with roots and stones
    under grass, a packed edge under a path, earth and stone strata deeper), on the face's own axis, lit as the face it
    is close by and as level ground from far off (Tools/redesign/build_look.py GROUND_CODE, FLAT_CODE). Its UV1 and UV2
    stay the face's own metres: the material reads the depth under the face's top edge from them.
    (8 Dec, first pass: risers of half a metre or less were moved into the ground with a normal straight up and the
    tops' mapping from above: every riser drew its column's texel smeared down the face, vertical streaks.)"""
    m = LP.terrain(name, H, x0, y0, cell, lip, back, skirt=skirt, ghost=ghost)
    sides = m.q.pop("ground_side", [])
    m.q.setdefault("ground", []).extend(sides)
    return m


# APRON (11 Dec 2026, the owner's picture of thin dark lines across the plain at an ordinary RTS zoom): the ground's 80 m
# chunks met edge to edge, and Nanite simplifies each on its own: at any level but the finest a chunk's open border
# moved a little and one saw between two chunks (a dark hairline, a crack where three levels met). conform_ground
# makes a chunk watertight inside; nothing could make two meshes share a border. So each chunk now carries APRON
# columns of its neighbours' ground as well (1.5 m, the same heights: the two surfaces lie in each other), and a
# chunk's open border lies under its neighbour's surface, not beside it.
APRON = 3
CONFORM = True                                            # the ground's chunks are made watertight for Nanite (conform_ground)


def conform_ground(path):
    """A ground chunk's glb made watertight for Nanite (Tools/redesign/glb_conform.py, the map refresh of 10 Dec 2026;
    Docs/UE59/MAP_REFRESH.md, "the far slivers are HOLES"): the mesher's ground is a soup of quads whose edges nobody
    shares, Nanite's coarse levels tear it along the treads of every stepped slope, and from 500 m and more one looks
    through the ground at the fog: the pale slivers over Highcliff's slopes from the concept's view, white at the
    golden hour. Every T-junction gets a vertex; nothing moves, the collision's surface is what it was, the triangles
    are about 60 % more. ONCE only: a chunk that is no longer four vertices and six indices a quad is left as it is
    (-> None), so this can be asked for a folder that is partly done."""
    js, _ = GC.load(path)
    for prim in js["meshes"][0]["primitives"]:
        nv = js["accessors"][prim["attributes"]["POSITION"]]["count"]
        ni = js["accessors"][prim["indices"]]["count"] if "indices" in prim else -1
        if nv % 4 or ni != nv // 4 * 6:
            return None
    return GC.conform(path)


# ------------------------------------------------------------------------------------------------ the cliffs' facing
def rock_facing(runs, rng, shelter_at, skip=None, pale_at=None, big_at=None):
    """Natural rock over every run: columns 0.6 to 1.8 m wide, each standing out of the face by its own 4 to 45 cm, split
    into blocks taller than they are wide (0.8 to 2.4 m; on the mountain walls up to 4 m), each block a little off its
    column; the top block level with the ledge or a hand proud, now and then a step lower (a broken lip). Moss by
    shelter, at the foot and on the tops; pale stone by the sea."""
    m = Mesh("rock", seed=SEED + 50)
    count = 0
    for (start, along, n, L, lo, hi) in runs:
        R = np.stack([np.cross(-n, [0, 0, 1.0]), -n, [0, 0, 1.0]], axis=1)
        mid = start + along * L * 0.5
        big = bool(big_at(mid[0] + n[0] * 0.3, mid[1] + n[1] * 0.3)) if big_at else False
        pale = float(pale_at(mid[0] + n[0] * 0.3, mid[1] + n[1] * 0.3)) if pale_at else 0.0
        s = -0.2 - float(rng.uniform(0.0, 0.5))
        while s < L + 0.2:
            cw = float(rng.choice([0.625, 0.75, 0.875, 1.0, 1.25, 1.5] if not big else [1.0, 1.25, 1.5, 2.0, 2.5]))
            a0, a1 = max(s, -0.2), min(s + cw, L + 0.2)
            s += cw
            if a1 - a0 < 0.25:
                continue
            col_out = float(rng.choice([0.04, 0.08, 0.12, 0.18, 0.25, 0.32, 0.42], p=[0.1, 0.18, 0.2, 0.18, 0.15, 0.12, 0.07]))
            col_tint = stone_tint(rng, 0.88 + 0.12 * pale, 0.07, 0.035) * (1.0 + 0.12 * pale)
            z = lo - 0.08
            top_drop = 0.0 if rng.random() < 0.78 else float(rng.choice([0.25, 0.5, 0.75]))
            hi_c = hi - top_drop
            while z < hi_c - 1e-6:
                bh = float(rng.choice([0.75, 1.0, 1.25, 1.5, 1.75, 2.25] if not big else [1.5, 2.0, 2.5, 3.0, 4.0]))
                left = hi_c - z
                if left - bh < 0.55:
                    bh = left
                top = z + bh >= hi_c - 1e-6
                h = bh - 0.015
                if top and top_drop == 0.0:
                    h += float(rng.uniform(0.03, 0.12)) if rng.random() < 0.45 else -0.02
                out = col_out + float(rng.uniform(-0.05, 0.05))
                depth = 0.7
                c = start + along * (a0 + a1) * 0.5 + n * (out - depth * 0.5) + np.array([0, 0, z + h * 0.5])
                if skip is not None and skip(c):
                    z += bh
                    continue
                sh = shelter_at(c[0] + n[0] * 0.4, c[1] + n[1] * 0.4)
                foot = max(0.0, 1.0 - (z - lo) / 1.5)
                moss = float(np.clip(0.03 + 0.45 * sh + 0.35 * foot * rng.random() + (0.4 if top else 0.0) + rng.uniform(-0.25, 0.1) - 0.3 * pale, 0, 1))
                tint = col_tint * (1.0 + rng.uniform(-0.04, 0.04))
                chips = 0 if big else int(rng.choice([0, 0, 1, 1, 2]))
                chipped(m, c, (a1 - a0 - 0.02, depth, h), "stone", R=R, tint=tint, moss=moss, chips=chips, rng=rng, cell=0.25 if (a1 - a0) > 0.9 else 0.125, faces="front",
                        ground=1.0)
                count += 1
                z += bh
    return m, count


def facing_all(G, F):
    t0 = time.time()
    H = G["h"]
    water = ~np.isnan(G["water"])
    zone = ~water
    # (phase 3: only the long bridge keeps 4 m of bare face, behind its 12.6 m stone abutments. A plank bridge has none:
    # the rock stands up to a block's depth beside its deck)
    for k, b in G["NET"]["bridges"].items():
        zone &= b["d"] > (4.0 if k == "long" else b["width"] * 0.5 + 0.9)
    runs = LP.wall_runs(H, X0, Y0, CELL, zone, drop=1.0)
    if WINDOW is not None:
        runs = [r for r in runs if in_window(r[0][0] + r[1][0] * r[3] * 0.5, r[0][1] + r[1][1] * r[3] * 0.5)]
    # (a face whose foot is in the water: the river's own bank, no rock facing; under water nothing)
    keep = []
    for r in runs:
        start, along, n, Lr, lo, hi = r
        p = start + along * Lr * 0.5 + n * 0.3
        if water[int(np.clip((p[1] - Y0) / CELL, 0, N - 1)), int(np.clip((p[0] - X0) / CELL, 0, N - 1))] and hi - lo < 2.5:
            continue
        keep.append(r)
    runs = keep
    near_mine = np.zeros(H.shape, bool)
    for name, mm in G["mines"].items():
        near_mine |= np.hypot(G["X"] - mm["pos"][0], G["Y"] - mm["pos"][1]) < 19.0
    cut_runs = [r for r in runs if near_mine[int(np.clip((r[0][1] + r[1][1] * r[3] * 0.5 - Y0) / CELL, 0, N - 1)), int(np.clip((r[0][0] + r[1][0] * r[3] * 0.5 - X0) / CELL, 0, N - 1))]]
    rock_runs = [r for r in runs if not any(r is c for c in cut_runs)]

    def shelter_at(x, y):
        j, i = int(np.clip((y - Y0) / CELL, 0, N - 1)), int(np.clip((x - X0) / CELL, 0, N - 1))
        return float(max(F["shelter"][j, i], 0.7 * F["shade"][j, i], 0.6 * G["wet"][j, i]))

    def skip(c):                                          # nothing over a mine's mouth or deep in its tunnel
        for mm in G["mines"].values():
            (ex, ey), (fx, fy) = P.mine_frame(mm["pos"][0], mm["pos"][1], mm["yaw"])
            u = (c[0] - mm["pos"][0]) * ex + (c[1] - mm["pos"][1]) * ey
            v = (c[0] - mm["pos"][0]) * fx + (c[1] - mm["pos"][1]) * fy
            if abs(u) < 2.0 and -0.8 < v < 7.0 and c[2] < mm["floor"] + 3.3:
                return True
        return False

    # (pale by the sea; and frosted above the snow line: the rock's faces there are rimed pale, its moss gone)
    snowy = P.smooth(G["h"] - (SNOW_LINE + 20.0 * (VP.fbm(G["X"], G["Y"], 40.0, 972, 2) - 0.5) * 2.0 - 10.0 * np.clip(G["sunf"], -1, 1)), -8.0, 14.0)
    pale_at = lambda x, y: float(max(1.0 - P.smooth(at(G["sds"], x, y), 6.0, 30.0), 3.2 * at(snowy, x, y)))
    big_at = lambda x, y: float(at(G["h"], x, y)) > 62.0
    rock, nr = rock_facing(rock_runs, np.random.default_rng(SEED + 1), shelter_at, skip, pale_at, big_at)
    cut, nc = LP.facing(cut_runs, np.random.default_rng(SEED + 2), shelter_at, skip)
    print("facing: %d runs (%d by the mines), %d rock blocks, %d cut blocks; %.0f s" % (len(runs), len(cut_runs), nr, nc, time.time() - t0))
    return [rock, cut], runs


def tunnel_roofs(G):
    """The rock over each mine's tunnel (dressing: a unit under it is on open ground to the grid). Phase 3: ROCK, as the
    cliffs' facing beside it (rows of chipped blocks of the facing's own stone, their tops a little uneven, mossed),
    from the portal's head up to the rock beside the tunnel. They were plain dark slabs (`quarry_back`) with a top of
    the ground's material: a dark panel over every portal and a dark strip on a crag's top behind it."""
    m = Mesh("roofs", seed=SEED + 60)
    rng = np.random.default_rng(SEED + 61)
    for name, mm in G["mines"].items():
        (ex, ey), (fx, fy) = P.mine_frame(mm["pos"][0], mm["pos"][1], mm["yaw"])
        z0 = mm["floor"] + 3.25
        v = 0.0
        while v < 6.5 - 1e-6:
            dv = min(float(rng.choice([0.75, 1.0, 1.25])), 6.5 - v)
            if 6.5 - (v + dv) < 0.6:
                dv = 6.5 - v
            top = mm["floor"] + 4.5
            for vv in (v + 0.25, v + dv - 0.25):
                x, y = mm["pos"][0] + fx * vv, mm["pos"][1] + fy * vv
                top = max(top, float(np.max([at(G["h"], x + ex * du, y + ey * du) for du in (-2.6, -2.3, 2.3, 2.6)])))
            u = -2.1
            while u < 2.1 - 1e-6:
                du = min(float(rng.choice([0.75, 1.0, 1.25, 1.5])), 2.1 - u)
                if 2.1 - (u + du) < 0.55:
                    du = 2.1 - u
                t = top + float(rng.choice([-0.125, 0.0, 0.0, 0.125, 0.25, 0.375]))
                c = (mm["pos"][0] + ex * (u + du * 0.5) + fx * (v + dv * 0.5), mm["pos"][1] + ey * (u + du * 0.5) + fy * (v + dv * 0.5), (z0 + t) * 0.5)
                chipped(m, c, (du - 0.02, dv - 0.02, t - z0), "stone", R=rot_z(mm["yaw"]), tint=stone_tint(rng, 0.84, 0.08, 0.035),
                        moss=float(np.clip(0.75 + rng.uniform(-0.3, 0.25), 0, 1)), chips=int(rng.choice([0, 1, 1, 2])), rng=rng, cell=0.25, ground=1.0)
                u += du
            v += dv
    return m


# ------------------------------------------------------------------------------------------------ what grows and lies where
TREE_PITCH = 4.6


def jitter(pitch, seed):
    n = int(2 * HALF / pitch)
    i, j = np.meshgrid(np.arange(n), np.arange(n))
    x = X0 + (i + 0.12 + 0.76 * P.hash01(i, j, seed)) * pitch
    y = Y0 + (j + 0.12 + 0.76 * P.hash01(i, j, seed + 1)) * pitch
    return x.ravel(), y.ravel(), P.hash01(i, j, seed + 2).ravel(), P.hash01(i, j, seed + 3).ravel(), P.hash01(i, j, seed + 4).ravel()


def ecology(G, F):
    """Moisture from the landform and the water, the slopes' aspect, lobed groves, lines of trees under cliffs and along
    water, single trees on the open ground; conifers high and cold, broadleaf below; then the regions' own say
    (perazim_peaks.ecology, perazim_coast.ecology). Nothing where units build, work or walk."""
    X, Y, h = G["X"], G["Y"], G["h"]
    hs = P.gauss(h, 6.0)
    gy, gx = np.gradient(P.gauss(h, 4.0), CELL)
    slope = np.hypot(gx, gy)
    sunf = (-gx * SUNV[0] - gy * SUNV[1]) / np.sqrt(1.0 + gx * gx + gy * gy)
    Rm = 24.0
    ring_mean = np.zeros(X.shape)
    for rr in (Rm / 2.0, Rm):
        for k in range(8):
            a = 2 * math.pi * (k + 0.5 * (rr == Rm)) / 8
            ring_mean += ndi.shift(hs, (-rr * math.sin(a) / CELL, -rr * math.cos(a) / CELL), order=0, mode="nearest")
    moist_form = 0.5 + 0.5 * np.clip((ring_mean / 16.0 - hs) / (0.15 * Rm), -1.0, 1.0)
    wet = np.clip(0.55 * moist_form + 0.6 * (1.0 - P.smooth(G["dwater"], 3.0, 42.0)), 0.0, 1.0)
    G["wet"], G["sunf"], G["slope"] = wet, sunf, slope
    hmax = ndi.maximum_filter(h, 17)
    foot = P.smooth(hmax - h, 1.5, 4.0) * (~G["bed"])
    drop3 = ndi.maximum_filter(h, 3) - ndi.minimum_filter(h, 3)
    G["foot"], G["drop3"] = foot, drop3
    hard = np.maximum.reduce([(G["pads_w"] > 0.3) * 1.0, (G["pathd"] < P.PATH_WIDTH * 0.5 + 2.0) * 1.0, G["bed"] * 1.0, G["mine_mask"] * 1.0,
                              (G["dwater"] < 1.5) * 1.0, (G["sds"] < 8.0) * 1.0, G["spur"] * 1.0, G["flat"] * 1.0, (G["beach"] > 0.5) * (h < 3.2) * 1.0])
    for b in G["NET"]["bridges"].values():
        hard = np.maximum(hard, (b["d"] < 10.0) * 1.0)
    for name, mm in G["mines"].items():
        hard = np.maximum(hard, (np.hypot(X - mm["pos"][0], Y - mm["pos"][1]) < 22.0) * 1.0)
    stand = (1.0 - P.smooth(slope, 0.5, 1.2)) * (1.0 - P.smooth(drop3, 0.5, 1.2))
    # (phase 3, the peaks' open point: `slope` is the ground smoothed over 2 m, so no tree stood within about 2.5 m of a
    # tall wall and a ledge under 5 m wide stayed bare. On the mountains a tree stands wherever the ground ITSELF is
    # level over 3 m; perazim_peaks.ecology no longer raises its cover to make up for it)
    stand = np.where((G["seam"] > 0.0) & (ndi.maximum_filter(h, 7) - ndi.minimum_filter(h, 7) <= 0.6), 1.0, stand)
    clump = np.zeros(X.shape)
    core = np.zeros(X.shape)
    pitch = 30.0
    n = int(2 * HALF / pitch)
    footb = P.gauss(foot, 10.0)
    bankband = P.smooth(G["dwater"], 3.0, 8.0) * (1.0 - P.smooth(G["dwater"], 14.0, 30.0)) * (G["sds"] > 30.0)
    town_d = np.minimum(np.hypot(X - S.CASTLE0[0], Y - S.CASTLE0[1]), np.hypot(X - S.CASTLE1[0], Y - S.CASTLE1[1]))
    for i in range(n):
        for j in range(n):
            cx = X0 + (i + 0.15 + 0.7 * float(P.hash01(np.int64(i), np.int64(j), 501))) * pitch
            cy = Y0 + (j + 0.15 + 0.7 * float(P.hash01(np.int64(i), np.int64(j), 502))) * pitch
            c = (int((cy - Y0) / CELL), int((cx - X0) / CELL))
            if hard[c] > 0.5:
                continue
            # (the plains stay open: a grove now and then; more of them on the mountains' flanks and at the feet of cliffs)
            suit = 0.16 + 0.35 * wet[c] + 1.2 * footb[c] + 0.4 * bankband[c] + 0.45 * G["wp"][c] - 1.0 * (1.0 - P.smooth(town_d[c], 60.0, 110.0))
            if float(P.hash01(np.int64(i), np.int64(j), 503)) > suit:
                continue
            R = 7.0 + 13.0 * float(P.hash01(np.int64(i), np.int64(j), 504)) ** 1.6
            j0, j1 = max(0, c[0] - int(1.6 * R / CELL)), min(N, c[0] + int(1.6 * R / CELL))
            i0, i1 = max(0, c[1] - int(1.6 * R / CELL)), min(N, c[1] + int(1.6 * R / CELL))
            dx, dy = X[j0:j1, i0:i1] - cx, Y[j0:j1, i0:i1] - cy
            u = np.hypot(dx, dy) / (R * P.lobe(np.arctan2(dy, dx), i * 131 + j, (0.22, 0.16, 0.10)))
            clump[j0:j1, i0:i1] = np.maximum(clump[j0:j1, i0:i1], 1.0 - P.smooth(u, 0.7, 1.0))
            core[j0:j1, i0:i1] = np.maximum(core[j0:j1, i0:i1], np.clip(1.0 - u, 0.0, 1.0))
    patch = P.smooth(VP.fbm(X, Y, 17.0, 505, 2), 0.5, 0.62)
    lines = np.maximum(0.7 * P.smooth(footb, 0.12, 0.3) * patch, 0.5 * bankband * P.smooth(VP.fbm(X, Y, 22.0, 506, 2), 0.5, 0.6))
    lines = lines * P.smooth(town_d, 60.0, 100.0)
    lone = (VP.noise(X, Y, 3.2, 151) > 0.962) * 0.6
    E = dict(trees=np.maximum.reduce([0.95 * clump, lines, lone]), cold=np.clip(P.smooth(h, 24.0, 40.0) + 0.5 * P.smooth(-sunf, 0.05, 0.3) * P.smooth(h, 14.0, 26.0), 0, 1), hard=hard)
    PK.ecology(G, E)
    CO.ecology(G, E)
    hard = E["hard"]
    trees = np.clip(E["trees"] * stand, 0, 1) * (hard < 0.5) * (~G["bed"])
    treeb = P.gauss(trees, 6.0)
    depth = np.maximum(core, 0.0) * P.smooth(treeb, 0.35, 0.8)
    edge = P.smooth(treeb, 0.06, 0.22) * (1.0 - P.smooth(treeb, 0.4, 0.7))
    G.update(trees=trees, treeb=treeb, depth=depth, edge=edge, cold=np.clip(E["cold"], 0, 1), hard=hard)
    return trees


TREE_CLEAR = 1.0                                          # a tree's trunk and roots: metres clear of a prop's keep_out


def place_trees(G):
    """-> {mesh: (n, 5) x, y, z, yaw, scale}: the game's broadleaf trees (SM_Tree2_*) in the valleys and the redesign's
    pines (SM_RD_Pine_*) high and cold, many small and few large, the large ones in a grove's middle."""
    out = {}
    x, y, r1, r2, r3 = jitter(P.HALF * 0 + 4.6, 601)
    keep = r1 < at(G["trees"], x, y) * 0.9
    # (9 Dec, the detail audit: no tree in a prop. A tree stood in the rowboat drawn up on the west beach, two came up
    # through boulders, one stood at a signpost: the trees knew the towns, yards, roads and water, not the props set
    # down later. Its trunk and roots, a metre, clear of what a prop keeps clear, props()'s keep_out.)
    for (kx, ky, kr) in G.get("keep_out", []):
        keep &= np.hypot(x - kx, y - ky) > kr + TREE_CLEAR
    x, y, r2, r3 = x[keep], y[keep], r2[keep], r3[keep]
    dep = at(G["depth"], x, y)
    cold = at(G["cold"], x, y)
    z = at(G["h"], x, y) - 0.1

    def put(mesh, m, sc, yaw):
        a = np.stack([x[m], y[m], z[m], yaw, sc], axis=1).astype(np.float32)
        out[mesh] = np.concatenate([out[mesh], a]) if mesh in out else a

    pine = r3 * 0.999 < cold
    size = (r2 ** 2.2) * (0.3 + 0.7 * dep)
    yaw = (360.0 * r2 * 7.13) % 360.0
    for k, nm in enumerate("ABC"):
        m = pine & (np.where(size > 0.5, 2, np.where(size > 0.18, 0, 1)) == k)
        put("SM_RD_Pine_%s_Trunk" % nm, m, 0.8 + 0.4 * ((r2[m] * 31.0) % 1.0), yaw[m])
    kind = np.where(size > 0.55, np.where(r3 > 0.6, 0, 1), np.where(size > 0.2, 2, 3))
    for k, nm in enumerate("ABCD"):
        m = ~pine & (kind == k)
        lo, hi = ((0.75, 0.95), (0.75, 0.98), (0.8, 1.15), (0.8, 1.25))[k]
        put("SM_Tree2_%s_Trunk" % nm, m, lo + (hi - lo) * np.clip(0.35 * r3[m] + 0.65 * (0.4 + 0.6 * dep[m]), 0, 1), yaw[m])
    G["tree_xy"] = np.stack([x, y], axis=1)
    return out


SLOPES = True                                             # the slopes carry plants too (slope_plants; --no-slopes: as before 10 Dec)
RULES = dict(rubble_toe=0.9, pebble_toe=1.0, pebble_track=0.45, pebble_worn=0.1, cobble_track=1.0, cutblock_worn=0.01,
             grass=1.3, tallgrass=0.35, fern=0.14, bluebell=0.11, poppy=0.05, white=0.07, weed=0.3, bush=0.006, ledge_flowers=1.7, gap=0.4)
PLANTS = ("Grass", "TallGrass", "Fern", "Bluebell", "Poppy", "WhiteFlower", "Weed", "Bush")
# the slopes' grass (slope_plants): the most a column's neighbours may stand over or under it and it is still a slope
# (more is a face: rock stands in front of it); how far a slope's plant is sunk into its tread; its size beside a level
# ground's
SLOPE_MAX, SLOPE_SINK, SLOPE_SCALE = 0.8, 0.06, 0.85


def slope_plants(H, cell, x0, y0, F, L, mask_f, seed, rules=None, keep_out=(), tree_d=None, window=None, allow_soft=None):
    """Grass, ferns and flowers on the slopes (the map refresh, 10 Dec 2026; the owner: "grass covers the whole map").

    rddress.scatter puts nothing astride a step (its `flat`: a point's column and the eight round it at one height),
    so that no stone hangs over a riser. But a slope here IS steps: the banks laid back beside every road, the rivers'
    banks and the soft risers come down a quarter of a metre a column, and on all of that ground (30 % of Highcliff's
    grassy ground, 55,000 m2) there was one plant in 8 m2 against seven on level ground: every hillside was a bare
    green stair between meadows of grass. Measured from the bake's own scatter: 30,000 m2 of grassy ground had no
    plant within a 5 m square.

    This is the same scatter, with the same rules, on the stepped ground only: the heights are handed over flattened
    (so `flat` holds on a slope up to SLOPE_MAX a column and still fails on a face), nothing hard is asked for (no
    stones, no shrubs: nothing that blocks a cell, so the path grid is as it was), and each plant is then put on its
    OWN column's tread: drawn in towards the column's middle and a hand uphill, so its foot stands on one step and its
    uphill half is in the riser above, not in the air over the step below; a little smaller and a little deeper.
    -> [(kind, x, y, z, yaw, scale, tint)], as rddress.scatter's. Any map of these plans can call it
    (refresh_plan.py's dress() for the Lanternwick maps)."""
    ny, nx = H.shape
    stepped = ndi.maximum_filter(H, 3, mode="nearest") - ndi.minimum_filter(H, 3, mode="nearest")
    slope = (stepped >= 0.2) & (stepped <= SLOPE_MAX)
    if allow_soft is not None:
        slope &= allow_soft
    if not slope.any():
        return []
    things = D.scatter(H * (0.19 / SLOPE_MAX), cell, x0, y0, F, L, mask_f, seed, rules=rules, keep_out=keep_out, tree_d=tree_d, window=window,
                       allow=np.zeros(H.shape, bool), allow_soft=slope)
    gy, gx = np.gradient(ndi.gaussian_filter(H, 1.0, mode="nearest"), cell)
    out = []
    for (k, x, y, z, yaw, sc, tint) in things:
        if "Bush" in k or not any(p in k for p in PLANTS):
            continue
        j, i = min(max(int((x - x0) / cell), 0), nx - 1), min(max(int((y - y0) / cell), 0), ny - 1)
        cx, cy = x0 + (j + 0.5) * cell, y0 + (i + 0.5) * cell
        g = math.hypot(gx[i, j], gy[i, j]) or 1.0
        x2 = cx + 0.45 * (x - cx) + 0.14 * cell * gx[i, j] / g
        y2 = cy + 0.45 * (y - cy) + 0.14 * cell * gy[i, j] / g
        out.append((k, float(x2), float(y2), float(H[i, j]) - SLOPE_SINK, yaw, sc * SLOPE_SCALE, tint))
    return out


def dress(G, F, L):
    """rddress.scatter chunk by chunk; plants thin away from the paths, towns and water (a big map's overdraw)."""
    t0 = time.time()
    H = G["h"]
    allow = ~G["bed"] & (G["mine_mask"] == 0) & ~G["quay"] & ~G["ramp"]          # (a harbour's quay and ramp: paved)
    allow_soft = allow.copy()      # (grass, ferns and flowers: on the towns' building ground too; the owner, 10 Dec 2026)
    cx, cy, hx, hy = P.PADS["town1"][:4]
    allow &= ~((np.abs(G["X"] - cx) < hx + 2) & (np.abs(G["Y"] - cy) < hy + 2))
    allow &= ~G["flat"]                                    # (player one's home shelf)
    tree_d = np.full(H.shape, 99.0)
    if len(G["tree_xy"]):
        from scipy.spatial import cKDTree
        d, _ = cKDTree(G["tree_xy"]).query(np.stack([G["X"].ravel(), G["Y"].ravel()], axis=1), distance_upper_bound=20.0, workers=-1)
        tree_d = np.minimum(np.where(np.isfinite(d), d, 99.0).reshape(H.shape), 99.0)
    keep = list(G.get("keep_out", []))
    is_ledge = (G["drop3"] < 0.3) & (P.smooth(H - ndi.minimum_filter(H, 9), 1.2, 2.6) > 0.5)
    near = np.maximum.reduce([1.0 - P.smooth(G["pathd"], 6.0, 40.0), 1.0 - P.smooth(G["dwater"], 4.0, 30.0), P.smooth(G["treeb"], 0.05, 0.3)])
    things = []
    for cj in range(N // CHUNK):
        for ci in range(N // CHUNK):
            win = (X0 + ci * CHUNK * CELL, Y0 + cj * CHUNK * CELL, X0 + (ci + 1) * CHUNK * CELL, Y0 + (cj + 1) * CHUNK * CELL)
            if not in_window(win[0] + 1.0, win[1] + 1.0):
                continue
            things += D.scatter(H, CELL, X0, Y0, F, L, MF, SEED + 100 + cj * 7 + ci, rules=RULES, keep_out=keep, is_ledge=is_ledge, tree_d=tree_d, window=win, allow=allow, allow_soft=allow_soft)
    # the slopes (10 Dec 2026, the map refresh): after everything else, so what the first pass puts, and how it is
    # thinned below, is to the plant what it was (the thinning's dice are thrown in this order)
    nslope = len(things)
    if SLOPES:
        for cj in range(N // CHUNK):
            for ci in range(N // CHUNK):
                win = (X0 + ci * CHUNK * CELL, Y0 + cj * CHUNK * CELL, X0 + (ci + 1) * CHUNK * CELL, Y0 + (cj + 1) * CHUNK * CELL)
                if not in_window(win[0] + 1.0, win[1] + 1.0):
                    continue
                things += slope_plants(H, CELL, X0, Y0, F, L, MF, SEED + 300 + cj * 7 + ci, rules=RULES, keep_out=keep, tree_d=tree_d, window=win, allow_soft=allow_soft)
    nslope = len(things) - nslope
    print("  slopes: %d plants before thinning" % nslope)
    # thin the plants far from paths, water and woods (the stones stay: they are where the land puts them)
    rng = np.random.default_rng(SEED + 7)
    out = []
    Hmin = ndi.minimum_filter(H, 3)                        # (the lowest ground within half a metre)
    for t in things:
        k = t[0]
        if any(p in k for p in PLANTS):
            w = 0.35 + 0.65 * float(at(near, t[1], t[2]))
            if rng.random() > w:
                continue
        elif any(p in k for p in ("Rubble", "CutBlock", "SetStone", "Pebble")):
            # (a stone on a slab step's edge sat on the upper tread and hung over the lower: down to the lower, 2 cm in)
            lo = float(at(Hmin, t[1], t[2]))
            if t[3] - lo < 0.6:
                t = (t[0], t[1], t[2], min(t[3], lo - 0.02)) + tuple(t[4:])
        out.append(t)
    print("dress: %d things (%d before thinning); %.0f s" % (len(out), len(things), time.time() - t0))
    return out


def vines_and_lips(G, runs, rng):
    """Vines hanging over the tops of faces 1.4 m and more where grass tops them; tufts and flowers on the brinks are
    rddress's (ledge flowers)."""
    m = Mesh("vines", seed=SEED + 70)
    nv = 0
    for (start, along, n, Lr, lo, hi) in runs:
        if hi - lo < 1.4 or hi > 46.0:
            continue
        s = rng.uniform(0.3, 2.0)
        while s < Lr - 0.3:
            if rng.random() < 0.22:
                p = start + along * s + n * 0.36
                yaw = math.degrees(math.atan2(n[0], -n[1]))
                m.add(A.get("SM_RD_Vine_%s" % "AB"[int(rng.integers(0, 2))]), (p[0], p[1], hi + 0.06), yaw, float(rng.uniform(0.8, 1.5)) * min(2.0, 1.0 + (hi - lo) / 10.0),
                      tint=(0.92, 1.0, 0.92))
                nv += 1
            s += rng.uniform(1.2, 3.2)
    return m, nv


def snow_caps(G):
    """Snow on the horns: a slab a hand thick over every level top above the snow line (it wanders, and lies lower on
    the side turned from the noon sun and in the gullies), a lip of it hanging over the brink of the beds below. Dressing
    (no collision): the ground under it is the ground. A first pass (phase 1): the `peaks` agent owns it."""
    m = Mesh("snow", seed=SEED + 80)
    h = G["h"]
    line = SNOW_LINE + 20.0 * (VP.fbm(G["X"], G["Y"], 40.0, 972, 2) - 0.5) * 2.0 + 10.0 * np.clip(G["sunf"], -1, 1) - 8.0
    on = (h > line) & ~G["bed"]
    if WINDOW is not None:
        on &= (G["X"] > WINDOW[0]) & (G["X"] < WINDOW[2]) & (G["Y"] > WINDOW[1]) & (G["Y"] < WINDOW[3])
    n = 0
    for hv in np.unique(h[on]):
        mask = on & (h == hv)
        ii, jj = np.nonzero(mask)
        a, b, c, d = ii.min(), ii.max() + 1, jj.min(), jj.max() + 1
        for (i0, j0, i1, j1) in K._greedy(mask[a:b, c:d]):
            xa, xb, ya, yb = X0 + (c + j0) * CELL, X0 + (c + j1) * CELL, Y0 + (a + i0) * CELL, Y0 + (a + i1) * CELL
            m.box(((xa + xb) * 0.5, (ya + yb) * 0.5, hv + 0.07), (xb - xa + 0.16, yb - ya + 0.16, 0.3), "far_snow", edges=False, ground=1.0, skip=("-z",))
            n += 1
    return m, n


# ------------------------------------------------------------------------------------------------ the props and the layout
def props(G):
    """The redesign's props: [(mesh, x, y, yaw, scale, tags, z or None)]. The mines' and the bridges' are the lead's;
    the regions add their own (perazim_peaks.props, perazim_coast.props)."""
    out = []
    add = lambda mesh, x, y, yaw=0.0, sc=1.0, tags=(), z=None: out.append((mesh, float(x), float(y), float(yaw), float(sc), list(tags), z))
    for name, mm in G["mines"].items():
        (ex, ey), (fx, fy) = P.mine_frame(mm["pos"][0], mm["pos"][1], mm["yaw"])
        team = mm["team"]
        tags = ["Selectable", "Name:Gold Mine", "Team:%s" % team, "Mounded"]
        add("SM_RD_MinePortal", mm["pos"][0], mm["pos"][1], mm["yaw"], 1.0, tags, mm["floor"])
        W = lambda u, v: (mm["pos"][0] + ex * u - fx * v, mm["pos"][1] + ey * u - fy * v)      # (u across, v out of the hill into the yard)
        y0 = mm["yaw"]
        for (u, v) in ((-3.2, 2.0), (3.4, 2.2)):
            add("SM_RD_LanternPost", *W(u, v), y0 + (180.0 if u > 0 else 0.0), 0.9, (), mm["floor"])
        for k in range(4):
            add("SM_RD_Rails", *W(0.0, -2.0 + 4.0 * k + 2.0), y0 + 90.0, 1.0, (), mm["floor"] - 0.06)
        # (11 Dec 2026, the owner: "across all the mines in this map, this cart should have gold, not stone")
        add("SM_RD_GoldCart", *W(0.0, 9.0), y0 + 90.0, 1.0, (), mm["floor"])
        add("SM_RD_GoldOre_A", *W(3.4, 5.6), y0 + 30.0, 1.0, (), mm["floor"])
        add("SM_RD_GoldOre_B", *W(-3.0, 4.6), y0 - 50.0, 1.0, (), mm["floor"])
        add("SM_RD_Spoil_A", *W(-8.5, 8.0), y0 + 20.0, 1.0, (), mm["floor"])
        add("SM_RD_Spoil_B", *W(7.8, 11.5), y0 - 35.0, 1.0, (), mm["floor"])
        add("SM_RD_Barrel", *W(-4.6, 3.0), 10.0, 1.0, (), mm["floor"])
        add("SM_RD_Barrel", *W(-5.3, 3.6), 40.0, 0.92, (), mm["floor"])
        add("SM_RD_Crate_B", *W(4.8, 3.4), y0 + 12.0, 1.0, (), mm["floor"])
        add("SM_RD_Crate_A", *W(5.6, 4.5), y0 - 20.0, 1.0, (), mm["floor"])
        add("SM_RD_Pickaxe", *W(-2.6, 0.45), y0, 1.0, (), mm["floor"])
        add("SM_RD_Shovel", *W(-2.2, 0.45), y0 + 5.0, 1.0, (), mm["floor"])
        add("SM_RD_Planks", *W(-6.0, 12.5), y0 + 75.0, 1.0, (), mm["floor"])
        add("SM_RD_Pallet_C", *W(6.5, 8.0), y0 + 10.0, 1.0, (), mm["floor"])
    for bname, b in G["NET"]["bridges"].items():
        (ax, ay), (bx, by) = b["a"], b["b"]
        yaw = math.degrees(math.atan2(by - ay, bx - ax))
        L = math.hypot(bx - ax, by - ay)
        sc = 1.0 if bname == "long" else L / PA.PLANK_L
        add(b["mesh"], (ax + bx) / 2, (ay + by) / 2, yaw, sc, ["Selectable", "Name:Bridge", "Team:Neutral"], b["z"] + WK.LIFT)
        ux, uy = (bx - ax) / L, (by - ay) / L
        for (ex_, ey_, sgn) in ((ax, ay, -1.0), (bx, by, 1.0)):
            px, py = ex_ + ux * sgn * 1.6 - uy * 3.2, ey_ + uy * sgn * 1.6 + ux * 3.2
            add("SM_RD_LanternPost", px, py, yaw + (90.0 if sgn > 0 else -90.0), 0.85, (), None)
    # player two's harbour: the zig-zag pier (its deck is walked) and the wharf's timber over the wharf's ground
    for pt in P.PORTS:
        if pt.get("pier"):
            add("SM_RD_ZigPier", pt["pier"][0][0], pt["pier"][0][1], 0.0, 1.0, (), P.DOCK_Z)
            add("SM_RD_Wharf", pt["origin"][0], pt["origin"][1], pt["yaw"], 1.0, (), P.DOCK_Z)
    G["smoke"] = []
    PK.props(G, add)
    CO.props(G, add)
    keep_out = []
    big = {"SM_RD_Shed": 4.0, "SM_RD_Crane": 3.0, "SM_RD_Cart": 1.6, "SM_RD_GoldCart": 1.6, "SM_RD_GoldOre_A": 1.0, "SM_RD_GoldOre_B": 0.8, "SM_RD_MinePortal": 3.0, "SM_RD_Planks": 1.8, "SM_RD_LongBridge": 4.0, "SM_RD_PlankBridge": 7.0,
           "SM_RD_Boulder_A": 1.4, "SM_RD_Boulder_B": 1.8, "SM_RD_Boulder_C": 1.8, "SM_RD_Spoil_A": 2.4, "SM_RD_Spoil_B": 1.8, "SM_RD_Rowboat": 2.2, "SM_RD_Rails": 2.2}
    for (mesh, x, y, yaw, sc, tags, z) in out:
        keep_out.append((x, y, big.get(mesh, 0.9) * sc))
    G["keep_out"] = keep_out
    return out


def decks(G):
    """The bridges' decks as Tools/redesign/walkways.py takes them."""
    return [WK.deck(b["a"], b["b"], b["z"], b["mesh"]) for k, b in G["NET"]["bridges"].items()]


def off_walkways(G):
    """-> (metres from each cell to the nearest walkway cell, where a small post may stand: beside every walkway, off the
    decks and the ground their ends open on, on level dry ground). walkways.py, rule 3."""
    off = WK.walk_d(G["walkway"], CELL)
    ok = (off >= WK.CLEAR) & (G["dwater"] > 2.0) & (G["drop3"] < 0.3) & (WK.deck_d(G["X"], G["Y"], decks(G), past=4.0) > 0.5)
    return off, ok


def seat(G, mesh, x, y, yaw, sc):
    """A prop's height on the ground: the LOWEST ground under its footprint (a 25 cm grid over its turned bounds), so no
    edge of it stands in the air over a slab step (8 Dec, second pass: lantern posts and signposts were set at the
    ground under their middle and hung over the step beside them), 2 cm into it; never more than 35 cm under the ground
    at its middle (a post by a bank keeps its height). -> (z, the largest gap left under its edge)."""
    lo, hi = A.get(mesh).bounds()
    lo, hi = lo * sc, hi * sc
    xs = np.arange(lo[0], hi[0] + 0.01, 0.25)
    ys = np.arange(lo[1], hi[1] + 0.01, 0.25)
    U, V = np.meshgrid(xs, ys)
    c, s_ = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
    wx, wy = x + U * c - V * s_, y + U * s_ + V * c
    if abs(x) < HALF - 1.0 and abs(y) < HALF - 1.0:
        hh = at(G["h"], wx, wy)
        mid = hz(G, x, y)
    else:                                                  # (beyond the map: the scenery's own ground, as outer() makes it)
        hh = np.full(wx.shape, -7.0)
        mid = -7.0
    z = max(float(hh.min()), mid - 0.35) - 0.02
    return z, float(max(0.0, z - float(hh.min())))


def under(G, mesh, x, y, yaw, sc, of="h"):
    """The ground under a prop's footprint (a 25 cm grid over its turned bounds), inside the map: -> (lowest, highest).
    of="drop3": the steps of the ground there instead (the highest: 1 m or more is a face, where the rock facing stands)."""
    lo, hi = A.get(mesh).bounds()
    lo, hi = lo * sc, hi * sc
    U, V = np.meshgrid(np.arange(lo[0], hi[0] + 0.01, 0.25), np.arange(lo[1], hi[1] + 0.01, 0.25))
    c, s_ = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
    hh = at(G[of], x + U * c - V * s_, y + U * s_ + V * c)
    return float(hh.min()), float(hh.max())


# props placed at a height of their own (z given) that stand ON the ground with all of their footprint: the ground under
# them must be level with that height, or they hang in the air over it or are sunk in it (the keep's ruin did: 9 Dec)
ON_LEVEL = ()


def layout(G, plist):
    """The layout for the editor's builder and the AI: the two realms' buildings (castle, tower, farms ...), the
    harbours, markers, teams, the camera, the rivers; the redesign's props travel in the redesign json."""
    inst, markers = [], []

    def add(mesh, x, y, yaw=0.0, z=None, group="props", scale=1.0, **kw):
        it = dict(mesh=mesh, pos=[round(x, 3), round(y, 3), round(hz(G, x, y) if z is None else z, 3)], yaw=round(yaw, 2), scale=scale, group=group)
        it.update(kw)
        inst.append(it)
        return it

    # each side: the castle, a watch tower, two farms, the plaza's banner, a well and hay, a wheat field (offsets from
    # the castle, turned by the side's facing: player one looks south-east down its shelf, player two north)
    sides = ((0, S.CASTLE0, S.HOME_Z, -45.0, 1.0), (1, S.CASTLE1, S.TOWN1_Z, 90.0, -1.0))
    town = ((("SM_WatchTower", 30.0, -14.0, "buildings"), ("SM_Farmstead_A", -26.0, -16.0, "buildings"), ("SM_Farmstead_B", 4.0, 18.0, "buildings"),
             ("SM_PlazaBanner", 16.0, -12.0, "village"), ("SM_Well", 18.0, 4.0, "village"), ("SM_HayStack", -30.0, -2.0, "village"), ("SM_HayBale", -27.0, -5.0, "village"),
             ("SM_HayCart", -14.0, -24.0, "village")))
    for (t, c, z0, yaw, sg) in sides:
        add("SM_Castle", c[0], c[1], yaw, z0, "buildings", team=t)
        for (mesh, dx, dy, grp) in town:
            kw = dict(team=t) if grp == "buildings" or mesh == "SM_PlazaBanner" else {}
            add(mesh, c[0] + dx, c[1] + sg * dy, yaw if mesh != "SM_Farmstead_B" else yaw - 90.0, z0, grp, **kw)
        cx, cy, hx, hy = c[0] - 20.0, c[1] + sg * 20.0, 8.0, 5.5
        for wy in np.arange(cy - hy + 1.4, cy + hy - 1.2, 1.0):
            for wx in np.arange(cx - hx + 1.4, cx + hx - 1.2, 1.0):
                add("SM_Wheat", float(wx), float(wy), 0.0, z0, "plants")
        VP.fence_rect(add, cx - hx + 0.5, cy - hy + 0.5, cx + hx - 0.5, cy + hy - 0.5, z0)
    # the harbours (Haven Sound's pieces, as Highcliff's): the T pier on the quay's edge (the side's Dock), the harbour
    # house and a crane, the side's troop ship across the pier's head
    for pt in P.PORTS:
        tm = pt["team"]
        (dx, dy), dyaw = pt["dock"]
        add("SM_Dock", dx, dy, dyaw, P.DOCK_Z, "buildings", team=tm)
        for (mesh, x, y, yaw) in pt["things"]:
            add(mesh, x, y, yaw, P.DOCK_Z, "port", team=tm)
        add("SM_TroopShip", pt["ship"][0], pt["ship"][1], pt["ship"][2], P.SEA, "props", tags=["TroopShip:%d" % tm], cloth=tm)

    def mk(tag, x, y, yaw=0.0):
        markers.append(dict(tag=tag, pos=[round(x, 2), round(y, 2), round(hz(G, x, y), 2)], yaw=yaw))

    B = G["NET"]["bridges"]
    mid = lambda b: ((b["a"][0] + b["b"][0]) / 2, (b["a"][1] + b["b"][1]) / 2)
    mk("TeamStart:0", *S.START0, -45.0)
    mk("Rally:0", S.CASTLE0[0] + 34.0, S.CASTLE0[1] - 22.0, -45.0)
    mk("TeamStart:1", *S.START1, 90.0)
    mk("Rally:1", S.CASTLE1[0] + 26.0, S.CASTLE1[1] + 40.0, 90.0)
    mk("Middle", 30.0, 40.0)
    mk("Bridge", *mid(B["long"]))
    mk("MidBridge", *mid(B["mid"]))
    mk("FordBridge", *mid(B["ford"]))
    mk("PeninsulaNorth", *mid(B["pen_n"]))
    mk("PeninsulaSouth", *mid(B["pen_s"]))
    mk("Falls", 70.0, 112.0)
    mk("HarbourW", *P.PORTS[0]["middle"])
    mk("HarbourS", *P.PORTS[1]["middle"])
    mk("GateWest", *S.GATE_W)
    mk("GateMiddle", *S.GATE_M)
    mk("GateEast", *S.GATE_E)
    for name, mm in G["mines"].items():
        (ex, ey), (fx, fy) = P.mine_frame(mm["pos"][0], mm["pos"][1], mm["yaw"])
        mk(S.MINE_TAGS[name], mm["pos"][0] - fx * 9.0, mm["pos"][1] - fy * 9.0)
    for (x, y) in (S.START0, S.START1, (-60.0, 20.0), (60.0, -120.0), (150.0, 20.0), (-170.0, -84.0), (110.0, 184.0), (-40.0, 146.0)):
        markers.append(dict(tag="Landmass", pos=[x, y, round(hz(G, x, y), 2)], yaw=0.0))
    teams = {}
    for (t, c, z0, yaw, sg) in sides:
        be = B["long"]["a"] if t == 0 else B["mid"]["b"]
        bz = B["long"]["z"] if t == 0 else B["mid"]["z"]
        teams[str(t)] = dict(name="player" if t == 0 else "enemy", castle=dict(key="castle%d" % t, kind="Castle", mesh="SM_Castle", team=t, pos=[c[0], c[1], z0], yaw=yaw,
                             pos_ue=[c[0] * 100, -c[1] * 100, z0 * 100]),
                             bridge_end=dict(pos=[be[0], be[1], bz], pos_ue=[be[0] * 100, -be[1] * 100, bz * 100]))
    R = G["NET"]["R"]
    rivers = {nm: [[round(float(r["x"][i]), 2), round(float(r["y"][i]), 2), round(float(r["lvl"][i]), 3), round(float(r["wl"][i] + r["wr"][i]), 2)]
                   for i in range(0, len(r["x"]), int(4.0 / P.DS))] for nm, r in R.items()}
    # the camera of the concept: from over the sea in the south, looking north
    cam = dict(pos=[10.0, -700.0, 560.0], az=0.0, el=40.0, hfov=44.0, width=1672, height=941)
    a, e = math.radians(cam["az"]), math.radians(cam["el"])
    fwd = (-math.sin(a) * math.cos(e), math.cos(a) * math.cos(e), -math.sin(e))
    cam["target"] = [cam["pos"][i] + fwd[i] * 800.0 for i in range(3)]
    sky = dict(clouds=[], flocks=[[0.0, 0.0, 70.0, 60.0], [-30.0, 214.0, 90.0, 60.0], [-36.0, -238.0, 60.0, 60.0], [140.0, 250.0, 190.0, 50.0], [-200.0, -100.0, 50.0, 70.0]],
               birds_per_flock=6)
    r = np.random.default_rng(SEED + 20)
    for k in range(34):
        an, d = r.uniform(0, 2 * math.pi), r.uniform(80.0, 1100.0)
        sky["clouds"].append([round(math.sin(an) * d, 1), round(math.cos(an) * d, 1), round(r.uniform(300.0, 440.0), 1), round(r.uniform(60.0, 160.0), 1),
                              round(r.uniform(40.0, 100.0), 1), round(r.uniform(14.0, 30.0), 1)])
    hp = PK.SHELVES["home"]["pts"]
    hc = [float(np.mean([p[0] for p in hp])), float(np.mean([p[1] for p in hp]))]
    buildable = [dict(name="home", team=0, z=S.HOME_Z, centre=hc, radii=[50.0, 28.0], kind="build"),
                 dict(name="town1", team=1, z=G["padz"]["town1"], centre=list(P.PADS["town1"][:2]), radii=list(P.PADS["town1"][2:4]), kind="build")]
    buildable += [dict(name="flat%d" % k, team=None, z=round(hz(G, f[0], f[1]), 2), centre=list(f[:2]), radii=list(f[2:4]), kind="flat") for k, f in enumerate(CO.FLATS)]
    g = G["NET"]["great"]
    return dict(name="Baal-Perazim", map="/Game/Maps/L_Perazim", camera=cam,
                terrain=dict(cell=CELL, half=HALF, chunk=CHUNK, zmin=float(G["h"].min()), top=float(G["h"].max()), surfaces=VP.SLOTS),
                spawn=dict(pos=[S.START0[0], S.START0[1], S.HOME_Z], yaw=-45.0),
                places=dict(plaza=[S.CASTLE0[0] + 16.0, S.CASTLE0[1] - 12.0], plaza1=[S.CASTLE1[0] + 16.0, S.CASTLE1[1] + 12.0], middle=[30.0, 40.0], glade=[-60.0, 20.0],
                            bridges={k: dict(a=list(b["a"]), b=list(b["b"]), z=b["z"]) for k, b in B.items()},
                            mines={k: dict(pos=list(m["pos"]), yaw=m["yaw"], floor=m["floor"], team=m["team"]) for k, m in G["mines"].items()},
                            ports=[dict(team=pt["team"], quay=list(pt["quay"]), basin=list(pt["basin"]), dock=list(pt["dock"][0]), yaw=pt["dock"][1], ship=list(pt["ship"]))
                                   for pt in P.PORTS]),
                teams=teams, markers=markers, rivers=rivers, stream=rivers["river"],
                falls=dict(lip=[g["lip"][0], g["lip"][1], g["top"]], height=g["top"] - g["foot"]),
                buildable=buildable, sky=sky, trees=dict(clear=dict(A=3.6, B=3.4, C=2.2, D=1.3), margin=1.5), instances=inst)


def write_quads_all(G):
    """The water for the editor's baker: the map's sheet (tagged Water: the game's truth) and the open sea beyond the
    map to the horizon. An island: there is no land round the map, so no scenery."""
    os.makedirs(P.OUT, exist_ok=True)
    for p in os.listdir(P.OUT):
        if p.endswith(".bin"):
            os.remove(os.path.join(P.OUT, p))
    index = dict(ground=[], water=[], scenery=[])
    Gw = dict(xs=G["xs"], h=G["h"], water=G["water"], hole=None, cell=CELL)
    wq = Quads()
    for cj in range(N // CHUNK):
        for ci in range(N // CHUNK):
            q = water_quads(Gw, ci * CHUNK, (ci + 1) * CHUNK, cj * CHUNK, (cj + 1) * CHUNK)
            if q:
                for s_, v in q.q.items():
                    wq.q.setdefault(0, []).extend(v)
    index["water"].append(dict(name="SM_%sWater" % P.NAME, quads=write_quads(os.path.join(P.OUT, "SM_%sWater.bin" % P.NAME), wq)))
    q = Quads()
    E, Hh = 9000.0, HALF
    for p in (((-E, -E, -0.02), (E, -E, -0.02), (E, -Hh, -0.02), (-E, -Hh, -0.02)), ((-E, Hh, -0.02), (E, Hh, -0.02), (E, E, -0.02), (-E, E, -0.02)),
              ((-E, -Hh, -0.02), (-Hh, -Hh, -0.02), (-Hh, Hh, -0.02), (-E, Hh, -0.02)), ((Hh, -Hh, -0.02), (E, -Hh, -0.02), (E, Hh, -0.02), (Hh, Hh, -0.02))):
        q.q.setdefault(0, []).append((p, (0, 0, 1), tuple((a[0] / 4, a[1] / 4) for a in p), ((1, 1, 1),) * 4))
    index["water"].append(dict(name="SM_%sWaterFar" % P.NAME, quads=write_quads(os.path.join(P.OUT, "SM_%sWaterFar.bin" % P.NAME), q)))
    json.dump(index, open(os.path.join(P.OUT, "index.json"), "w"), indent=1)
    return index


# ------------------------------------------------------------------------------------------------ the redesign's meshes
PETAL_CROWN = {"SM_RD_Blossom_A_Trunk": 3.3, "SM_RD_Blossom_B_Trunk": 2.5, "SM_RD_Blossom_C_Trunk": 4.2}     # a blossom's crown radius (m, at scale 1)
PETAL_WIND = (0.9, -0.44)                                 # the way the petals drift (a unit vector)


def petals(G, SC):
    """The blossom trees' fallen petals (the owner, 11 Dec 2026: "the pink trees [to] have leaves fall, with small piles
    of pink leaves on the ground"; the assets are the trees agent's: Tools/redesign/rdtrees.py, build_petals.py).
    -> dict(piles=[(mesh, x, y, z, yaw, scale)], fx=[(x, y, z, rate, (sx, sy, sz) cm)]).
    Piles: two or three under each tree's drip line (40 to 90 % of its crown's radius), one drifted 1 to 3 m beyond
    the crown downwind, one light scatter; only on LEVEL ground (the same height under the whole pile: a pile 10 cm
    tall would hang off a slab step), never on rock, sand, a track, a yard or in the water.
    Falling petals: one NS_RD_PetalFall for each cluster of trees (a grove; a big wood is cut into squares of 26 m,
    because the system's box is 30 m at most): at the cluster's middle on the ground, its box the cluster's extent and
    3 m, its rate by the number of trees (2 for a lone tree, 8 at most)."""
    rng = np.random.default_rng(SEED + 90)
    H = G["h"]
    lo3, hi3 = ndi.minimum_filter(H, 5), ndi.maximum_filter(H, 5)
    lo2, hi2 = ndi.minimum_filter(H, 9), ndi.maximum_filter(H, 9)
    bad = G["bed"] | (G["rock"] > 0.3) | (G["beach"] > 0.5) | (G["pathd"] < 2.2) | G["mine_mask"] | G["quay"] | (G["pads_w"] > 0.3)
    piles, trees = [], []

    def put(mesh, x, y, big):
        if abs(x) > HALF - 2 or abs(y) > HALF - 2:
            return False
        j, i = int((y - Y0) / CELL), int((x - X0) / CELL)
        lo, hi = (lo2, hi2) if big else (lo3, hi3)
        if bad[j, i] or hi[j, i] - lo[j, i] > 1e-6:
            return False
        piles.append((mesh, round(x, 2), round(y, 2), round(float(H[j, i]), 3), round(float(rng.uniform(0, 360)), 1), round(float(rng.uniform(0.8, 1.2)), 2)))
        return True

    for kind, rad in PETAL_CROWN.items():
        for (x, y, z, yaw, sc) in SC.get(kind, []):
            r = rad * float(sc)
            trees.append((float(x), float(y)))
            for _ in range(int(rng.integers(2, 4))):
                for _try in range(6):
                    a, d = rng.uniform(0, 2 * math.pi), r * rng.uniform(0.4, 0.9)
                    if put("SM_RD_PetalPile_%s" % "ABB"[int(rng.integers(0, 3))], x + math.cos(a) * d, y + math.sin(a) * d, False):
                        break
            for _try in range(6):
                d, s_ = r + rng.uniform(1.0, 3.0), rng.uniform(-0.5, 0.5)
                if put("SM_RD_PetalPile_C" if rng.random() < 0.6 else "SM_RD_PetalPile_A", x + (PETAL_WIND[0] - s_ * PETAL_WIND[1]) * d, y + (PETAL_WIND[1] + s_ * PETAL_WIND[0]) * d, True):
                    break
            for _try in range(6):
                a, d = rng.uniform(0, 2 * math.pi), r * rng.uniform(0.0, 0.6)
                if put("SM_RD_PetalScatter", x + math.cos(a) * d, y + math.sin(a) * d, True):
                    break
    fx = []
    cells = {}
    for (x, y) in trees:
        cells.setdefault((int(math.floor(x / 26.0)), int(math.floor(y / 26.0))), []).append((x, y))
    for pts in cells.values():
        a = np.array(pts)
        c = (a.min(axis=0) + a.max(axis=0)) * 0.5
        ext = a.max(axis=0) - a.min(axis=0)
        n = len(pts)
        size = (900.0, 900.0, 750.0) if n == 1 else (min(3000.0, ext[0] * 100.0 + 900.0), min(3000.0, ext[1] * 100.0 + 900.0), 800.0 if n <= 5 else 900.0)
        fx.append((round(float(c[0]), 2), round(float(c[1]), 2), round(hz(G, float(c[0]), float(c[1])), 2), float(np.clip(1.0 + 1.0 * n, 2.0, 8.0)), size))
    print("petals: %d blossom trees, %d piles and scatters on level ground, %d falling-petal systems" % (len(trees), len(piles), len(fx)))
    return dict(piles=piles, fx=fx)


def bake_ground(G, L, F, things, facing, runs, meshes=True):
    """meshes False (--plants-only): the masks and the plants only; no mesh is written or taken away."""
    t0 = time.time()
    os.makedirs(P.RD_OUT, exist_ok=True)
    for p in os.listdir(P.RD_OUT):
        if meshes and p.endswith((".glb", ".json")) and p.startswith("SM_" + P.NAME + "_"):
            os.remove(os.path.join(P.RD_OUT, p))
    chunks = dict(ground=[], facing=[], scatter=[], pebbles=[], plants=[], backdrop=[], blockers=[])
    H = G["h"]
    # the decoration rules: blockers over 15 cm, cull groups, what is culled is in the ground
    TALL = ("Rubble", "CutBlock", "Bush")
    col = Mesh("SM_" + P.NAME + "_Decor_Col")
    cover = np.zeros(L["moss"].shape)
    res = CELL / MF
    for (k, x, y, z, yaw, sc, tint) in things:
        j, i = int((x - X0) / res), int((y - Y0) / res)
        if not (1 <= i < cover.shape[0] - 1 and 1 <= j < cover.shape[1] - 1):
            continue
        if "Pebble" in k:
            L["gravel"][i - 1:i + 2, j - 1:j + 2] = np.maximum(L["gravel"][i - 1:i + 2, j - 1:j + 2], 0.42)
        elif any(t in k for t in ("Fern", "Bluebell", "Poppy", "WhiteFlower")):
            cover[i - 1:i + 2, j - 1:j + 2] += 0.3
        if any(t in k for t in TALL):
            lo, hi = A.get(k).bounds()
            if hi[2] * sc > 0.15:
                w = max(0.3, min(hi[0] - lo[0], hi[1] - lo[1]) * sc * 0.85)
                col.box((x, y, z + 0.6), (w, w, 1.2), "col", R=rot_z(yaw), edges=False, ground=1.0)
    L["cover"] = np.clip(cover, 0, 1)
    to8 = lambda a: np.clip(np.round(a * 255.0), 0, 255).astype(np.uint8)
    Image.fromarray(np.dstack([to8(L[k]) for k in ("dirt", "path", "gravel", "cobble")])[::-1], "RGBA").save(os.path.join(P.RD_OUT, "T_" + P.NAME + "_MaskA.png"))
    Image.fromarray(np.dstack([to8(L["moss"]), to8(L["lush"]), to8(L["shade"]), to8(L["cover"])])[::-1], "RGBA").save(os.path.join(P.RD_OUT, "T_" + P.NAME + "_MaskB.png"))
    if not meshes:
        plants = [(k, x, y, z, yaw, sc) for (k, x, y, z, yaw, sc, tint) in things if any(p in k for p in PLANTS)]
        print("masks and %d plants; no mesh baked (--plants-only); %.0f s" % (len(plants), time.time() - t0))
        return json.load(open(os.path.join(K.OUT, P.KEY + ".json")))["chunks"], plants
    grass = np.clip(1.0 - np.maximum.reduce([L["dirt"], L["path"], L["gravel"] * 0.9, L["cobble"]]), 0, 1)[1::2, 1::2]
    lip = np.clip(grass * 1.2, 0, 1)
    # (a face is drawn dark and plain where facing stands in front of it; elsewhere it is the turf's earth side)
    back = np.zeros(H.shape, bool)
    for (start, along, n, Lr, lo, hi) in runs:
        k = np.arange(0.25, Lr, CELL)
        px = start[0] + along[0] * k - n[0] * 0.25
        py = start[1] + along[1] * k - n[1] * 0.25
        back[np.clip(((py - Y0) / CELL).astype(int), 0, N - 1), np.clip(((px - X0) / CELL).astype(int), 0, N - 1)] = True
    nq = 0
    # the ground's MESH under the bridges' decks (walkways.py, rule 2): nothing of it within 25 cm of a deck's top under
    # the deck; the record's heights are as they were
    Hm, ncut = WK.under_decks(H, G["X"], G["Y"], CELL, decks(G))
    jj, ii = np.nonzero(Hm != H)
    print("  under the decks: %d cells of the ground's mesh taken down, in %s" % (ncut, sorted(set("SM_" + P.NAME + "_Ground_%d_%d" % (i // CHUNK, j // CHUNK) for j, i in zip(jj, ii)))))
    for cj in range(N // CHUNK):
        for ci in range(N // CHUNK):
            if not in_window(X0 + ci * CHUNK * CELL + 1.0, Y0 + cj * CHUNK * CELL + 1.0):
                continue
            a0, a1, b0, b1 = max(0, cj * CHUNK - 1 - APRON), min(N, (cj + 1) * CHUNK + 1 + APRON), max(0, ci * CHUNK - 1 - APRON), min(N, (ci + 1) * CHUNK + 1 + APRON)
            ghost = np.ones((a1 - a0, b1 - b0), bool)
            ghost[max(0, cj * CHUNK - APRON) - a0:min(N, (cj + 1) * CHUNK + APRON) - a0, max(0, ci * CHUNK - APRON) - b0:min(N, (ci + 1) * CHUNK + APRON) - b0] = False
            gm = terrain("SM_" + P.NAME + "_Ground_%d_%d" % (ci, cj), Hm[a0:a1, b0:b1], X0 + b0 * CELL, Y0 + a0 * CELL, CELL, lip[a0:a1, b0:b1], back[a0:a1, b0:b1],
                         skirt=40.0, ghost=ghost)
            gm.export(P.RD_OUT, collision="complex")
            if CONFORM:
                conform_ground(os.path.join(P.RD_OUT, gm.name + ".glb"))
            chunks["ground"].append(gm.name)
            nq += gm.count()
    print("  ground chunks: %d quads%s, %.0f s" % (nq, ", conformed" if CONFORM else "", time.time() - t0))
    side = lambda g: 28.0 if g == "pebbles" else 80.0
    groups = {}
    for fm in facing:
        for slot, quads in fm.q.items():
            for qd in quads:
                c = qd[0].mean(axis=0)
                key = ("facing", int((c[1] - Y0) // 80.0), int((c[0] - X0) // 80.0))
                groups.setdefault(key, Mesh("SM_" + P.NAME + "_Facing_%d_%d" % key[1:])).q.setdefault(slot, []).append(qd)
    plants = []
    for (k, x, y, z, yaw, sc, tint) in things:
        if any(p in k for p in PLANTS):
            plants.append((k, x, y, z, yaw, sc))
            continue
        g = "pebbles" if "Pebble" in k else "scatter"
        key = (g, int((y - Y0) // side(g)), int((x - X0) // side(g)))
        groups.setdefault(key, Mesh("SM_" + P.NAME + "_%s_%d_%d" % ((g.capitalize(),) + key[1:]))).add(A.get(k), (x, y, z), yaw, sc, tint)
    vm, nv = vines_and_lips(G, runs, np.random.default_rng(SEED + 4))
    for slot, quads in vm.q.items():
        for qd in quads:
            c = qd[0].mean(axis=0)
            key = ("plants", int((c[1] - Y0) // 80.0), int((c[0] - X0) // 80.0))
            groups.setdefault(key, Mesh("SM_" + P.NAME + "_Vines_%d_%d" % key[1:])).q.setdefault(slot, []).append(qd)
    for key in sorted(groups):
        groups[key].export(P.RD_OUT)
        chunks[key[0]].append(groups[key].name)
        nq += groups[key].count()
    st, nsnow = snow_caps(G)
    if st.count():
        # (in 80 m chunks, as the facing)
        sg = {}
        for slot, quads in st.q.items():
            for qd in quads:
                c = qd[0].mean(axis=0)
                key = (int((c[1] - Y0) // 80.0), int((c[0] - X0) // 80.0))
                sg.setdefault(key, Mesh("SM_" + P.NAME + "_Snow_%d_%d" % key)).q.setdefault(slot, []).append(qd)
        for key in sorted(sg):
            sg[key].export(P.RD_OUT)
            chunks["backdrop"].append(sg[key].name)
    print("  snow: %d slabs" % nsnow)
    tr = tunnel_roofs(G)
    tr.name = "SM_" + P.NAME + "_TunnelRoofs"
    tr.export(P.RD_OUT)
    chunks["facing"].append(tr.name)
    if col.count():
        col.export(P.RD_OUT)
        chunks["blockers"].append(col.name)
    print("baked: %d quads in %d meshes, %d vines, %d decor blockers; %.0f s" % (nq + st.count(), sum(len(v) for v in chunks.values()), nv, col.count() // 6, time.time() - t0))
    return chunks, plants


def tracks_earth(G, L):
    """Phase 3. The path layer's texture is this map's sand (perazim_coast.sand_texture), so a worn track drawn in it
    is a ribbon of beach sand. South of the seam the coast's ground() moves its tracks and yards to the dirt layer;
    this does the same for the mountains' (the shelves' tracks, the mines' yards): earth tracks, as the concept's."""
    north = D.up(((G["seam"] > 0.0) & np.isnan(G["water"])) * 1.0, MF, 0) > 0.5
    moved = L["path"] * north
    L["dirt"] = np.clip(np.maximum(L["dirt"], moved), 0, 1)
    L["gravel"] = L["gravel"] * (1.0 - 0.5 * np.clip(moved, 0, 1))
    L["path"] = np.where(north, 0.0, L["path"])
    return L


def path_texture():
    """T_HC_path: the redesign's pale path, warmer and darker (the concept's tan earth tracks; the pale one read white
    from the RTS cameras in the low sun)."""
    src = os.path.join(K.OUT, "Textures", "T_RD_path.png")
    a = np.asarray(Image.open(src).convert("RGB"), np.float32) * np.float32((0.84, 0.74, 0.58))
    Image.fromarray(np.clip(a, 0, 255).astype(np.uint8), "RGB").save(os.path.join(P.RD_OUT, "T_HC_path.png"))


def write_scatter(SC):
    os.makedirs(P.OUT, exist_ok=True)
    index, off = [], 0
    with open(os.path.join(P.OUT, "scatter.f32"), "wb") as f:
        for mesh in sorted(SC):
            a = SC[mesh]
            f.write(a.astype("<f4").tobytes())
            index.append(dict(mesh=mesh, count=int(len(a)), offset=off))
            off += int(len(a)) * 5
    json.dump(index, open(os.path.join(P.OUT, "scatter.json"), "w"), indent=1)


def main(argv):
    global SLOPES, CONFORM, WINDOW
    t0 = time.time()
    SLOPES = "--no-slopes" not in argv
    CONFORM = "--no-conform" not in argv
    if "--region" in argv:
        WINDOW = P.REGION_CROP[argv[argv.index("--region") + 1]]
        print("region %s: only the chunks that touch %s are meshed" % (argv[argv.index("--region") + 1], (WINDOW,)))
    G = P.playable()
    P.report(G)
    fail, pct = P.walk(G)
    trees = ecology(G, None)
    if "--quick" in argv:
        return 1 if fail else 0
    F = D.analyse(G["h"], CELL, sun=SUNV)
    plist = props(G)
    SC = place_trees(G)
    L = None
    things = []
    if "--no-ground" not in argv:
        L, FM = layers(G, F)
        things = dress(G, F, L)
        L = tracks_earth(G, L)
        only_plants = "--plants-only" in argv
        facing, runs = ([], []) if only_plants else facing_all(G, F)
        chunks, plants = bake_ground(G, L, F, things, facing, runs, meshes=not only_plants)
        arr = {}
        for (k, x, y, z, yaw, sc) in plants:
            arr.setdefault(k, []).append((x, y, z, yaw, sc))
        for k, v in arr.items():
            SC[k] = np.array(v, np.float32)
        SC = {k: v for k, v in SC.items() if len(v)}
        write_scatter(SC)
    else:
        chunks = json.load(open(os.path.join(K.OUT, P.KEY + ".json")))["chunks"]
    lay = layout(G, plist)
    if "--plants-only" not in argv:
        path_texture()
        json.dump(lay, open(os.path.join(P.SRC, P.KEY + ".json"), "w"), indent=1)
        np.savez_compressed(os.path.join(P.SRC, P.KEY + "_terrain.npz"), h=G["h"].astype(np.float32), water=G["water"].astype(np.float32),
                            wet=(G["wet"] * 255).astype(np.uint8), path=(G["walkway"]).astype(np.uint8))
    props_out = []
    hung = []
    off_way, post_ok = off_walkways(G)
    for (mesh, x, y, yaw, sc, tags, z) in plist:
        if z is None and mesh in ("SM_RD_Signpost", "SM_RD_LanternPost") and abs(x) < HALF - 1.0 and abs(y) < HALF - 1.0 and at(off_way, x, y) < 0.2:
            spot = WK.beside(post_ok, x, y, X0, Y0, CELL)
            if spot:
                x, y = spot
        if z is None:
            z, gap_ = seat(G, mesh, x, y, yaw, sc)
            if gap_ > 0.02 and mesh in ("SM_RD_Signpost", "SM_RD_LanternPost"):        # (a small post by a bank: a step aside to level ground)
                best = (gap_, x, y, z)
                for rr in (0.75, 1.5, 2.25, 3.0, 3.75, 4.5):
                    for k in range(8):
                        nx_, ny_ = x + rr * math.cos(k * math.pi / 4), y + rr * math.sin(k * math.pi / 4)
                        z2, g2 = seat(G, mesh, nx_, ny_, yaw, sc)
                        if g2 < best[0] - 1e-3 and at(G["pathd"], nx_, ny_) > P.PATH_WIDTH * 0.5 + 0.4 and at(off_way, nx_, ny_) >= 0.2 and under(G, mesh, nx_, ny_, yaw, sc, "drop3")[1] < 1.0:
                            best = (g2, nx_, ny_, z2)
                    if best[0] <= 0.02:
                        break
                gap_, x, y, z = best
            if gap_ > 0.02:
                hung.append((mesh, round(x, 1), round(y, 1), round(gap_, 2)))
        props_out.append(dict(mesh=mesh, pos=[round(x, 3), round(y, 3), round(z, 3)], yaw=round(yaw, 2), scale=round(sc, 3), tags=tags))
    print("props seated: %d; %d still over a drop of more than 2 cm somewhere under them%s" % (len(props_out), len(hung), (": %s" % hung[:12]) if hung else ""))
    smoke = [[s_[0], s_[1], round(hz(G, s_[0], s_[1] - 2.0) if s_[2] is None else s_[2], 3)] for s_ in G["smoke"]]
    rd = dict(name=P.NAME, map="/Game/Maps/L_Perazim", sun=dict(noon=list(SUN_NOON)), mask=dict(x0=X0, y0=Y0, size=2 * HALF), half=HALF, centre=[0.0, 0.0],
              chunks=chunks, props=props_out, smoke=smoke, petals=petals(G, SC), sky=lay["sky"], counts={k: int(len(v)) for k, v in SC.items()},
              focus=dict(home=[S.START0[0], S.START0[1], S.HOME_Z], centre=[30.0, 40.0, hz(G, 30.0, 40.0)]))
    json.dump(rd, open(os.path.join(K.OUT, P.KEY + ".json"), "w"), indent=1, default=lambda o: o.item() if hasattr(o, "item") else float(o))   # (numpy scalars: float32 is not JSON)
    write_quads_all(G)
    print("%s: %d trees and plants in %d kinds, %d props, %d instances, %d markers; %.0f s" % (P.KEY, sum(len(v) for v in SC.values()), len(SC), len(plist), len(lay["instances"]),
          len(lay["markers"]), time.time() - t0))
    return 1 if fail else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
