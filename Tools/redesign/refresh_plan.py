#!/usr/bin/env python3
"""The map refresh (10 Dec 2026; Docs/UE59/MAP_REFRESH.md): Highcliff Reach's ground, cliffs and Foliage Type 1 on a map
of the older Valley plans, from that map's own record. Its heights, pads, paths, trees and layout are not touched.

    Tools/.venv/Scripts/python.exe Tools/redesign/refresh_plan.py valley | valley2 [--no-ground] [--no-facing] [--quick]
    Tools/.venv/Scripts/python.exe Tools/redesign/refresh_plan.py <map> --dz <the record before a cut .npz>
        only Saved/MapRefresh/<Name>/dz.f32: how far the ground moved, cell by cell (the new record less the old one),
        for build_refresh.py's `reseat` step: what stood on ground that a plan's change moved goes with it

Reads   SourceArt/<map>_terrain.npz   heights, surfaces, the water (the plan's record: valley_plan.py, valley2_plan.py)
        SourceArt/<map>.json          pads, bridges, mines, what stands where
        Saved/MapRefresh/<map>_level.json   (if there; Tools/redesign/refresh_export.py, in the editor) the level's own
                                      trees, boulders and buildings: plants keep clear of them, ferns and bluebells
                                      gather under the trees, the turf is cooler in the woods
Writes  Saved/MapRefresh/<Name>/*.glb the ground (SM_<Name>RD_Ground_<i>_<j>: the old chunks' own indices and heights,
                                      collision = its faces), the natural rock and the cut stone over every face a
                                      metre high or more, the blockers of decor taller than 15 cm. NOT in git: this
                                      script makes them again in a few minutes
        Saved/MapRefresh/<Name>/scatter.json, .f32   every plant, stone and vine, for the level's second AVLForest
        SourceArt/Redesign/<Name>/T_<Name>RD_MaskA/B.png   the ground material's layers at 25 cm
        SourceArt/Redesign/<map>_rd.json   the list for Tools/redesign/build_refresh.py (the editor)

What is shared with Highcliff (so the three maps stay one look and a later map can call the same code):
  rddress.analyse / ground_layers / scatter    the land read, the ground's layers, the dressing by rule
  highcliff_bake.terrain / rock_facing / RULES the ground's mesh with its own sides, the natural rock, Type 1's densities
  lookmine_plan.wall_runs / facing             the faces, the cut stone of built walls and quarries
A map's own numbers are CFG's: its density (Lanternwick Falls carries less, the owner's 8 Dec decision), where its
faces are built walls, its midday sun.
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
import rdkit as K  # noqa: E402
import rdassets as A  # noqa: E402
import rddress as D  # noqa: E402
import lookmine_plan as LP  # noqa: E402
import highcliff_bake as HB  # noqa: E402
import glb_conform as GC  # noqa: E402
import walkways as WK  # noqa: E402
from rdkit import Mesh, rot_z  # noqa: E402

VP = HB.VP                                            # (valley_plan: the old plans' helpers)
GRASS, DIRT, STONE, GRAVEL, MOSSY, COBBLE, PATH = 0, 1, 2, 3, 4, 5, 9
CELL, MF, CHUNK = 0.5, 2, 160
PLANTS = HB.PLANTS
TALL = ("Rubble", "CutBlock", "Bush")                 # what stands over 15 cm gets its cell blocked (Highcliff's rule)
# ... but NOT on the Lanternwick maps (10 Dec 2026): on Falls the 6,741 blockers of rubble and shrubs took 2 % of the path
# grid's nodes and, worse, made pockets at the cliffs' feet (traps 225 -> 699) whose rims the game then fences (blind drops
# 17 -> 254: units could no longer come down those terraces); and a blocker stays where a building clears its shrub.
# Stones a hand to a knee high and shrubs are walked through there, as those maps' old bushes always were, so their
# walking and their build space are exactly what they were (the grid's count is the check: the same nodes as before).
NO_BLOCKERS = ("valley", "valley2")
CFG = dict(
    # sun: the level's midday as the game shows it (bearing clockwise from north, elevation). density: every plant's
    # rule times this, together (the style guide: "scale the RULES numbers together"). cut: (x, y, rx, ry) ellipses
    # where a face is a built wall (cut stone in courses), beside the mines' and quarries' own. far: the share of the
    # plants kept far from every path, water and wood (Highcliff's 0.35 when not given). Lanternwick Vale's open
    # meadows are far wider than Highcliff's (most of its open ground is 40 m and more from all three), so at 0.35 they
    # carried a plant in 3 m2 and read as bare turf at eye level: 0.6 there. conform: the ground's chunks are made
    # watertight for Nanite (Tools/redesign/glb_conform.py: no gaps in the far ground; about 60 % more triangles).
    valley=dict(name="Valley", half=320.0, density=1.0, gap=0.40, track=1.3, sun=(90.0, 48.0), seed=41, far=0.6, conform=True),
    valley2=dict(name="Valley2", half=320.0, density=0.62, gap=0.44, track=1.5, sun=(90.0, 48.0), seed=23, conform=True),
)


def smooth(x, a, b):
    t = np.clip((np.asarray(x, np.float64) - a) / (b - a), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def gauss(a, sigma):
    return ndi.gaussian_filter(np.asarray(a, np.float64), sigma, mode="nearest")


class Map:
    def __init__(self, key):
        self.key, self.cfg = key, CFG[key]
        self.name, self.half = self.cfg["name"], self.cfg["half"]
        d = np.load(os.path.join(K.ROOT, "SourceArt", key + "_terrain.npz"))
        self.H = d["h"].astype(np.float64)
        self.mat = d["mat"]
        self.water = ~np.isnan(d["water"])
        self.wlevel = d["water"].astype(np.float64)
        self.N = self.H.shape[0]
        self.X0 = self.Y0 = -self.half
        self.lay = json.load(open(os.path.join(K.ROOT, "SourceArt", key + ".json")))
        p = os.path.join(K.ROOT, "Saved", "MapRefresh", key + "_level.json")
        self.level = json.load(open(p)) if os.path.exists(p) else None
        self.X, self.Y = D.grid_xy(self.H.shape, CELL, self.X0, self.Y0)
        self.out = os.path.join(K.ROOT, "Saved", "MapRefresh", self.name)
        self.src = os.path.join(K.OUT, self.name)

    def at(self, a, x, y):
        j = np.clip(((np.asarray(y) - self.Y0) / CELL).astype(int), 0, self.N - 1)
        i = np.clip(((np.asarray(x) - self.X0) / CELL).astype(int), 0, self.N - 1)
        return a[j, i]

    def rect(self, cx, cy, hx, hy, yaw=0.0, pad=0.0):
        """The cells inside a turned rectangle (half extents hx, hy)."""
        c, s = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
        u = (self.X - cx) * c + (self.Y - cy) * s
        v = -(self.X - cx) * s + (self.Y - cy) * c
        return (np.abs(u) < hx + pad) & (np.abs(v) < hy + pad)


# ------------------------------------------------------------------------------------------------ what the map knows
def fields(M):
    """The land read as Highcliff's ecology reads it: moisture from the landform and the water, the slopes' aspect to
    the midday sun, the feet and brinks of faces, the paths, the mines, the bridges, the woods."""
    t0 = time.time()
    H, X, Y = M.H, M.X, M.Y
    G = {}
    b, e = math.radians(M.cfg["sun"][0]), M.cfg["sun"][1]
    G["sunv"] = (math.sin(b), math.cos(b), e)
    hs = gauss(H, 6.0)
    gy, gx = np.gradient(gauss(H, 4.0), CELL)
    G["slope"] = np.hypot(gx, gy)
    G["sunf"] = (-gx * G["sunv"][0] - gy * G["sunv"][1]) / np.sqrt(1.0 + gx * gx + gy * gy)     # (> 0: the slope faces the midday sun)
    ring = np.zeros(H.shape)
    Rm = 24.0
    for rr in (Rm / 2.0, Rm):
        for k in range(8):
            a = 2 * math.pi * (k + 0.5 * (rr == Rm)) / 8
            ring += np.roll(hs, (int(round(-rr * math.sin(a) / CELL)), int(round(-rr * math.cos(a) / CELL))), axis=(0, 1))
    moist = 0.5 + 0.5 * np.clip((ring / 16.0 - hs) / (0.15 * Rm), -1.0, 1.0)
    G["dwater"] = ndi.distance_transform_edt(~M.water) * CELL if M.water.any() else np.full(H.shape, 99.0)
    G["wet"] = np.clip(0.55 * moist + 0.6 * (1.0 - smooth(G["dwater"], 3.0, 42.0)), 0.0, 1.0)
    G["drop3"] = ndi.maximum_filter(H, 3) - ndi.minimum_filter(H, 3)
    path = M.mat == PATH
    G["path"] = path
    G["pathd"] = ndi.distance_transform_edt(~path) * CELL if path.any() else np.full(H.shape, 99.0)
    # the mines (the old voxel mine stands in its hillside: SM_MineCliff, 16 x 11 m) and the bridges
    mine = np.zeros(H.shape, bool)
    yard = np.zeros(H.shape, bool)
    G["mines"] = []
    for it in M.lay["instances"]:
        if it["mesh"] == "SM_MineCliff":
            x, y, yaw = it["pos"][0], it["pos"][1], it.get("yaw", 0.0)
            (ex, ey), (fx, fy) = VP.mine_frame(x, y, yaw)
            u = (X - x) * ex + (Y - y) * ey
            v = (X - x) * fx + (Y - y) * fy                     # (v < 0: in front of the mouth)
            mine |= (np.abs(u) < 9.0) & (v > -6.5) & (v < 7.0)
            notch = (np.abs(u) < 7.9) & (np.abs(v) < 5.4) if "notch" not in locals() else notch | ((np.abs(u) < 7.9) & (np.abs(v) < 5.4))
            yard |= (np.abs(u) < 10.5) & (v > -17.0) & (v <= -6.5)
            G["mines"].append(dict(pos=(x, y), yaw=yaw, e=(ex, ey), f=(fx, fy)))
    G["mine"], G["yard"] = mine, yard
    # (the mine's own block stands in a notch of its hill, 16 x 11 m: the notch's walls rise over the block and are faced
    # like any face; only a face whose top is inside the notch is not. First they were left bare: flat earth walls round
    # both of Lanternwick Falls' mines)
    G["notch"] = notch if "notch" in locals() else np.zeros(H.shape, bool)
    bd = np.full(H.shape, 99.0)
    G["bridges"] = []
    for nm, br in (M.lay.get("places", {}).get("bridges") or {}).items():
        (ax, ay), (bx, by) = br["a"], br["b"]
        L = math.hypot(bx - ax, by - ay) or 1.0
        t = np.clip(((X - ax) * (bx - ax) + (Y - ay) * (by - ay)) / (L * L), 0.0, 1.0)
        bd = np.minimum(bd, np.hypot(X - ax - t * (bx - ax), Y - ay - t * (by - ay)))
        G["bridges"].append(((ax, ay), (bx, by)))
    G["bridge_d"] = bd
    G["decks"] = WK.decks_of(M.lay)                             # (each with its mesh's walkway: Tools/redesign/walkways.py)
    # pads: the towns' building ground and the flats (stones and shrubs keep off them; grass does not)
    pads = np.zeros(H.shape, bool)
    for bdl in M.lay.get("buildable", []):
        pads |= M.rect(bdl["centre"][0], bdl["centre"][1], bdl["radii"][0], bdl["radii"][1], 0.0, 2.0)
    G["pads"] = pads
    # the level's own things (the editor's dump): trunks, boulders, what is built
    trees = np.zeros((0, 2))
    solid = np.zeros(H.shape, bool)
    keep = []
    if M.level:
        trees = np.array([[t[0], t[1]] for t in M.level["trees"]], np.float64).reshape(-1, 2)
        for a in M.level["actors"]:
            hx, hy = a["half"]
            if max(hx, hy) > 60.0:
                continue
            if a["mesh"].startswith(("SM_Rock", "SM_RD_Boulder")):
                keep.append((a["pos"][0], a["pos"][1], max(hx, hy) + 0.3))
            else:
                solid |= M.rect(a["pos"][0], a["pos"][1], hx, hy, a.get("yaw", 0.0), 0.35)
    else:
        print("  NO level dump (Saved/MapRefresh/%s_level.json): the plan's own instances stand in for it" % M.key)
        for it in M.lay["instances"]:
            if it["mesh"].startswith("SM_Tree") and it["mesh"].endswith("_Trunk"):
                trees = np.concatenate([trees, [[it["pos"][0], it["pos"][1]]]])
            elif not it["mesh"].startswith(("SM_Wheat", "SM_Tree")):
                keep.append((it["pos"][0], it["pos"][1], 2.0))
    G["tree_xy"], G["solid"], G["keep_out"] = trees, solid, keep
    cnt = np.zeros(H.shape)
    if len(trees):
        j = np.clip(((trees[:, 1] - M.Y0) / CELL).astype(int), 0, M.N - 1)
        i = np.clip(((trees[:, 0] - M.X0) / CELL).astype(int), 0, M.N - 1)
        np.add.at(cnt, (j, i), 1.0)
    G["treeb"] = np.clip(gauss(cnt, 12.0) / (CELL * CELL / 21.0), 0.0, 1.0)        # (1: trunks 4.6 m apart, a closed wood)
    G["tree_d"] = np.full(H.shape, 99.0)
    if len(trees):
        from scipy.spatial import cKDTree
        d, _ = cKDTree(trees).query(np.stack([X.ravel(), Y.ravel()], axis=1), distance_upper_bound=20.0, workers=-1)
        G["tree_d"] = np.where(np.isfinite(d), d, 99.0).reshape(H.shape)
    print("fields: %d trunks, %d boulders, %.0f m2 under buildings, %d mines, %d bridges; %.0f s" % (
        len(trees), len(keep), solid.sum() * CELL * CELL, len(G["mines"]), len(G["bridges"]), time.time() - t0))
    return G


def layers(M, G, F):
    """The ground material's weights at 25 cm (highcliff_bake.layers, from an old plan's surfaces instead of Highcliff's
    own fields): worn ground is the plan's earth, gravel, cobble and paths; a track is its paths; gravel and set stones
    by the water, moss where it is wet; beds of gravel and earth; and the grass's warmth, Highcliff's lush mask."""
    t0 = time.time()
    seed = M.cfg["seed"]
    FM = {k: D.up(v, MF, 1 if v.dtype != bool else 0) for k, v in F.items()}
    up0 = lambda a: D.up(np.asarray(a, np.float64), MF, 0)
    up1 = lambda a: D.up(np.asarray(a, np.float64), MF, 1)
    MX, MY = D.grid_xy((M.N * MF, M.N * MF), CELL / MF, M.X0, M.Y0)
    mat = M.mat
    track_d = up1(np.minimum(G["pathd"], 60.0))
    worn = np.isin(mat, (DIRT, GRAVEL, COBBLE, PATH)) | G["yard"]
    yards = []
    for m in G["mines"]:
        yards.append((m["pos"][0] - m["f"][0] * 9.0, m["pos"][1] - m["f"][1] * 9.0, 5.5))
    for (a, b) in G["bridges"]:
        yards += [(a[0], a[1], 3.0), (b[0], b[1], 3.0)]
    L = D.ground_layers(FM, up0(worn), track_d, M.cfg["track"], CELL / MF, M.X0, M.Y0, seed, yards)
    n2 = K.value_noise(MX, MY, 2.2, seed + 5)
    n3 = K.value_noise(MX, MY, 9.0, seed + 6)
    dwater = up1(np.minimum(G["dwater"], 40.0))
    dry = up0(~M.water)
    bank = (1.0 - D.smooth(0.4, 2.6, dwater)) * dry
    L["gravel"] = np.clip(np.maximum.reduce([L["gravel"], bank * (0.45 + 0.7 * n2), up0(mat == GRAVEL) * (0.5 + 0.6 * n2)]), 0, 1)
    L["cobble"] = np.clip(np.maximum.reduce([L["cobble"], (1.0 - D.smooth(0.0, 1.0, dwater)) * (0.35 + 0.8 * n2) * dry, up0(np.isin(mat, (STONE, MOSSY, COBBLE))) * 0.95]), 0, 1)
    L["moss"] = np.clip(np.maximum.reduce([L["moss"], (1.0 - D.smooth(1.0, 7.0, dwater)) * 0.5 * D.smooth(0.4, 0.7, n3) * (1.0 - L["path"]), up0(mat == MOSSY) * 0.7]), 0, 1)
    L["dirt"] = np.clip(np.maximum(L["dirt"], up0(mat == DIRT) * 0.9), 0, 1)
    # beds under water. A river's: pale gravel with set stones in patches and a little earth (Highcliff's has more
    # earth; clear water over a brown bed is green, and these rivers are 25 to 75 cm deep from bank to bank). A lake's:
    # pale sand with bands of shingle, as Highcliff's sea bed, so its shallows are turquoise
    wm = 1.0 - dry
    stones = up0(np.isin(mat, (STONE, MOSSY)))                    # (the plan's stones in a bed stay set stones)
    lk = M.lay.get("lake")
    lake = up0(M.water & (np.abs(np.nan_to_num(M.wlevel, nan=-1e9) - lk["level"]) < 0.01)) > 0.5 if lk else np.zeros(wm.shape, bool)
    L["gravel"] = np.where(wm > 0.5, np.where(lake, D.smooth(0.5, 0.72, n2) * 0.8, np.clip(0.7 + 0.5 * (n2 - 0.5), 0, 1)), L["gravel"])
    L["dirt"] = np.where(wm > 0.5, np.where(lake, 0.0, np.clip(0.18 + 0.5 * (n3 - 0.5), 0, 1)), L["dirt"])
    L["cobble"] = np.where(wm > 0.5, np.maximum(stones * 0.95, np.where(lake, 0.0, D.smooth(0.6, 0.75, n3) * 0.7)), L["cobble"])
    L["path"] = np.where(wm > 0.5, np.where(lake, np.clip(0.8 + 0.4 * (n3 - 0.5), 0, 1), 0.0), L["path"])
    L["moss"] = np.where(wm > 0.5, 0.0, L["moss"])
    sunf = up1(np.clip(G["sunf"], -1, 1))
    wet = up1(G["wet"])
    woods = up1(np.clip(G["treeb"] * 2.0, 0, 1))
    brink = up1(smooth(G["drop3"], 0.3, 1.0))
    patch = K.value_noise(MX, MY, 38.0, seed + 11) - 0.5
    L["lush"] = np.clip(0.5 + 0.55 * (wet - 0.45) - 0.9 * sunf + 0.45 * woods - 0.15 * brink + 0.5 * patch + 0.25 * (n2 - 0.5) + 0.25 * L["shade"], 0, 1)
    print("layers: %.0f s" % (time.time() - t0))
    return L


# ------------------------------------------------------------------------------------------------ the cliffs' facing
def facing_all(M, G, F):
    """Natural rock (highcliff_bake.rock_facing) over every face a metre high or more; cut stone in courses
    (lookmine_plan.facing) where the face is a built wall or a quarry's bench. None in the water, at a bridge, or in a
    mine's own block."""
    t0 = time.time()
    H, N = M.H, M.N
    zone = (~M.water) & (G["bridge_d"] > 4.0) & (~G["notch"])
    runs = LP.wall_runs(H, M.X0, M.Y0, CELL, zone, drop=1.0)
    keep = []
    for r in runs:
        start, along, n, Lr, lo, hi = r
        p = start + along * Lr * 0.5 + n * 0.3
        j, i = int(np.clip((p[1] - M.Y0) / CELL, 0, N - 1)), int(np.clip((p[0] - M.X0) / CELL, 0, N - 1))
        if M.water[j, i] and hi - lo < 2.5:                    # (a low face whose foot is in the water: the river's own bank)
            continue
        keep.append(r)
    runs = keep
    built = np.zeros(H.shape, bool)
    for (cx, cy, rx, ry) in cut_zones(M):
        built |= np.hypot((M.X - cx) / rx, (M.Y - cy) / ry) < 1.0
    mid = lambda r: (int(np.clip((r[0][1] + r[1][1] * r[3] * 0.5 - M.Y0) / CELL, 0, N - 1)), int(np.clip((r[0][0] + r[1][0] * r[3] * 0.5 - M.X0) / CELL, 0, N - 1)))
    cut_runs = [r for r in runs if built[mid(r)]]
    rock_runs = [r for r in runs if not built[mid(r)]]
    tall = (ndi.maximum_filter(H, 9) - ndi.minimum_filter(H, 9)) > 7.0

    def shelter_at(x, y):
        j, i = int(np.clip((y - M.Y0) / CELL, 0, N - 1)), int(np.clip((x - M.X0) / CELL, 0, N - 1))
        return float(max(F["shelter"][j, i], 0.7 * F["shade"][j, i], 0.6 * G["wet"][j, i]))

    big_at = lambda x, y: bool(M.at(tall, np.float64(x), np.float64(y)))
    rock, nr = HB.rock_facing(rock_runs, np.random.default_rng(M.cfg["seed"] + 1), shelter_at, None, None, big_at)
    cut, nc = LP.facing(cut_runs, np.random.default_rng(M.cfg["seed"] + 2), shelter_at, None)
    print("facing: %d runs (%d built), %d rock blocks, %d cut blocks; %.0f s" % (len(runs), len(cut_runs), nr, nc, time.time() - t0))
    return rock, cut, runs, dict(rock=nr, cut=nc)


def cut_zones(M):
    """Where a face is a built wall: Lanternwick Vale's village hill (its terraces' retaining walls), Lanternwick Falls'
    two quarries (their benches)."""
    if M.key == "valley":
        kx, ky = VP.T(-20, -38)
        return [(kx, ky, 22.0 * VP.K * 0.9, 24.0 * VP.K * 0.9)]
    out = []
    for q in (M.lay.get("places", {}).get("quarries") or {}).values():
        c = q.get("centre") or q.get("c")
        out.append((c[0], c[1], 34.0, 34.0))
    return out


# ------------------------------------------------------------------------------------------------ the dressing
def dress(M, G, F, L):
    """rddress.scatter chunk by chunk with Type 1's rules at the map's density; plants thin away from the paths, the
    water and the woods; stones on a step's edge go down to the lower tread (highcliff_bake.dress)."""
    t0 = time.time()
    H = M.H
    dn = M.cfg["density"]
    rules = dict(HB.RULES)
    for k in ("grass", "tallgrass", "fern", "bluebell", "poppy", "white", "weed", "bush"):
        rules[k] = rules[k] * dn
    rules["gap"] = M.cfg["gap"]
    allow_soft = (~M.water) & (~G["mine"]) & (~G["solid"])        # (grass everywhere: the towns' building ground too)
    allow = allow_soft & (~G["pads"])                             # (stones and shrubs keep off the pads)
    # (what blocks a cell keeps clear of where units walk in file: the paths' sides, the bridges' ends, the mines' yards)
    tall_ok = (G["pathd"] > M.cfg["track"] + 1.8) & (G["bridge_d"] > 9.0) & (~G["yard"])
    is_ledge = (G["drop3"] < 0.3) & (smooth(H - ndi.minimum_filter(H, 9), 1.2, 2.6) > 0.5)
    near = np.maximum.reduce([1.0 - smooth(G["pathd"], 6.0, 40.0), 1.0 - smooth(G["dwater"], 4.0, 30.0), smooth(G["treeb"], 0.05, 0.3)])
    things = []
    nch = M.N // CHUNK
    for cj in range(nch):
        for ci in range(nch):
            win = (M.X0 + ci * CHUNK * CELL, M.Y0 + cj * CHUNK * CELL, M.X0 + (ci + 1) * CHUNK * CELL, M.Y0 + (cj + 1) * CHUNK * CELL)
            things += D.scatter(H, CELL, M.X0, M.Y0, F, L, MF, M.cfg["seed"] + 100 + cj * 9 + ci, rules=rules, keep_out=G["keep_out"], is_ledge=is_ledge,
                                tree_d=G["tree_d"], window=win, allow=allow, allow_soft=allow_soft)
            # (the stepped slopes: rddress.scatter puts nothing astride a step, so every hillside was a bare green stair
            # between meadows of grass; Highcliff's second pass for that ground, plants only, nothing that blocks)
            things += HB.slope_plants(H, CELL, M.X0, M.Y0, F, L, MF, M.cfg["seed"] + 300 + cj * 9 + ci, rules=rules, keep_out=G["keep_out"], tree_d=G["tree_d"],
                                      window=win, allow_soft=allow_soft)
    rng = np.random.default_rng(M.cfg["seed"] + 7)
    Hmin = ndi.minimum_filter(H, 3)
    far = M.cfg.get("far", 0.35)
    out = []
    for t in things:
        k = t[0]
        if any(p in k for p in PLANTS):
            if rng.random() > far + (1.0 - far) * float(M.at(near, t[1], t[2])):
                continue
        if any(p in k for p in TALL) and not bool(M.at(tall_ok, t[1], t[2])):
            continue
        if any(p in k for p in ("Rubble", "CutBlock", "SetStone", "Pebble", "Cobble")):
            lo = float(M.at(Hmin, t[1], t[2]))
            if t[3] - lo < 0.6:
                t = (t[0], t[1], t[2], min(t[3], lo - 0.02)) + tuple(t[4:])
        out.append(t)
    print("dress: %d things (%d before thinning), density %.2f; %.0f s" % (len(out), len(things), dn, time.time() - t0))
    return out


def vines(M, G, L, runs, rng):
    """Vines over the tops of faces 1.4 m and more where grass tops them (highcliff_bake.vines_and_lips), as instances."""
    out = []
    grass = np.clip(1.0 - np.maximum.reduce([L["dirt"], L["path"], L["gravel"] * 0.9, L["cobble"]]), 0, 1)[1::2, 1::2]
    for (start, along, n, Lr, lo, hi) in runs:
        if hi - lo < 1.4:
            continue
        s = rng.uniform(0.3, 2.0)
        while s < Lr - 0.3:
            if rng.random() < 0.22:
                p = start + along * s + n * 0.36
                top = start + along * s - n * 0.3                # (the column the vine hangs from)
                if float(M.at(grass, top[0], top[1])) > 0.5:
                    yaw = math.degrees(math.atan2(n[0], -n[1]))
                    out.append(("SM_RD_Vine_%s" % "AB"[int(rng.integers(0, 2))], float(p[0]), float(p[1]), hi + 0.06, yaw,
                                float(rng.uniform(0.8, 1.5)) * min(2.0, 1.0 + (hi - lo) / 10.0), (1, 1, 1)))
            s += rng.uniform(1.2, 3.2)
    return out


# ------------------------------------------------------------------------------------------------ a map's own small things
def meta(mesh):
    return json.load(open(os.path.join(K.OUT, "Meshes", mesh + ".json")))


def footprint(M, mesh, x, y, yaw, sc, pad=0.0):
    """The points of the ground under a prop: a 25 cm grid over its turned bounds (its mesh's own, from its .json)."""
    lo, hi = (np.array(v, np.float64) * sc for v in meta(mesh)["bounds"])
    U, V = np.meshgrid(np.arange(lo[0] - pad, hi[0] + pad + 0.01, 0.25), np.arange(lo[1] - pad, hi[1] + pad + 0.01, 0.25))
    c, s_ = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
    return x + U * c - V * s_, y + U * s_ + V * c


def props(M, G):
    """Lanternwick Vale's share of Highcliff's small things (the audit: props and details are Highcliff's best; the
    Vale's own village, fences, lantern posts and wooden bridge are kept as they are). At each mine's yard a spoil heap
    either side of the way in, two barrels and a crate of ore by the mouth, a stack of planks; a signpost where the
    roads part. -> [dict(mesh, pos, yaw, scale)], each seated as highcliff_bake.seat does it: on the LOWEST ground
    under its footprint, 2 cm into it. One that would stand in water, on a walkway, on ground that steps 40 cm or more
    under it or on something the level already has is left out, and said."""
    if M.key != "valley":
        return []
    H = M.H
    taken = G["solid"].copy()                                        # (the level's own things, each with a hand of room)
    for (kx, ky, kr) in G["keep_out"]:                               # (its boulders)
        taken |= np.hypot(M.X - kx, M.Y - ky) < kr + 0.3
    out, left = [], []
    # the plan's own walkways (metres from a path's middle): the record's surfaces do not say them all, a path's steep
    # stretch is stone steps there (a signpost by the crest stood on the hill's stair, 1 m from its middle)
    way = np.full(H.shape, 99.0)
    for pts in VP.PATHS.values():
        pts = VP.chaikin(VP.landed(pts))
        xs_, ys_ = [q[0] for q in pts], [q[1] for q in pts]
        j0, j1 = max(0, int((min(ys_) - 8.0 - M.Y0) / CELL)), min(M.N, int((max(ys_) + 8.0 - M.Y0) / CELL) + 1)
        i0, i1 = max(0, int((min(xs_) - 8.0 - M.X0) / CELL)), min(M.N, int((max(xs_) + 8.0 - M.X0) / CELL) + 1)
        dd, _, _ = VP.polyline(M.X[j0:j1, i0:i1], M.Y[j0:j1, i0:i1], pts)
        way[j0:j1, i0:i1] = np.minimum(way[j0:j1, i0:i1], dd)
    off_way = VP.PATH_WIDTH * 0.5 + 0.7

    def fits(mesh, x, y, yaw, sc, step, walk=1.3, off_pads=False, core=None):
        """core: the ground is asked under a square of that half side only (a signpost's foot: its arms hang in the air)."""
        wx, wy = footprint(M, mesh, x, y, yaw, sc)
        if core:
            gx, gy = np.meshgrid(x + np.arange(-core, core + 0.01, 0.25), y + np.arange(-core, core + 0.01, 0.25))
        else:
            gx, gy = wx, wy
        hh = M.at(H, gx, gy)
        bad = ("water" if M.at(M.water, wx, wy).any() else "a walkway" if (M.at(G["pathd"], wx, wy) < walk).any() or (M.at(way, gx, gy) < off_way).any()
               or (WK.deck_d(wx, wy, G["decks"], past=4.0) < 0.5).any()
               else "the level's own" if M.at(taken, gx, gy).any()
               else "building ground" if off_pads and M.at(G["pads"], gx, gy).any() else "a step of %.2f m" % (hh.max() - hh.min()) if hh.max() - hh.min() > step else "")
        return bad, max(float(hh.min()), float(M.at(H, x, y)) - 0.35) - 0.02

    def add(mesh, spots, yaw=0.0, sc=1.0, step=0.15, **kw):
        """The first of the spots that fits."""
        why = ""
        for (x, y) in spots:
            bad, z = fits(mesh, x, y, yaw, sc, step, **kw)
            if not bad:
                out.append(dict(mesh=mesh, pos=[round(float(x), 3), round(float(y), 3), round(z, 3)], yaw=round(float(yaw) % 360.0, 2), scale=sc))
                wx, wy = footprint(M, mesh, x, y, yaw, sc, 0.25)
                taken[np.clip(((wy - M.Y0) / CELL).astype(int), 0, M.N - 1), np.clip(((wx - M.X0) / CELL).astype(int), 0, M.N - 1)] = True
                return True
            why = why or bad
        left.append("%s at (%.1f, %.1f): on %s (and %d other spots tried)" % (mesh, spots[0][0], spots[0][1], why, len(spots) - 1))
        return False

    # the mines (SM_MineCliff, 16 x 11 m: u across it, v out of the hill, its front at v = -5.5; the level's cart stands at
    # (3, -8), the neutral mine's banner at (-6, -8), the way in comes to (0, -11) from either side)
    for m in G["mines"]:
        (x, y), yaw, (ex, ey), (fx, fy) = m["pos"], m["yaw"], m["e"], m["f"]
        W = lambda *uv: [(x + ex * u + fx * v, y + ey * u + fy * v) for (u, v) in uv]
        add("SM_RD_Spoil_A", W((-7.4, -12.0), (-7.9, -13.8), (-8.6, -10.6), (-8.4, -15.4)), yaw + 20.0, step=0.5)
        add("SM_RD_Spoil_B", W((7.6, -12.6), (8.0, -14.2), (8.6, -11.0), (8.4, -15.8)), yaw - 35.0, step=0.5)
        add("SM_RD_Barrel", W((5.7, -7.3), (6.0, -8.2), (6.6, -9.2)), 10.0)
        add("SM_RD_Barrel", W((6.5, -7.9), (6.9, -8.8), (7.4, -9.8)), 40.0, 0.92)
        add("SM_RD_Crate_B", W((-4.3, -7.3), (-4.6, -8.2), (-3.4, -7.6), (-5.4, -9.4)), yaw + 12.0)
        add("SM_RD_Planks", W((4.6, -15.6), (-4.6, -15.6), (5.6, -17.2), (-5.6, -17.2), (6.4, -9.6)), yaw + 80.0, step=0.25)
    # the signposts: by the roads' partings (the wooden bridge's east end, the meadow's fork, the crest by the watch
    # tower, each town's gate, the north bridge), on the nearest level spot 2 to 4.5 m from a road's middle, off the
    # towns' and the flats' ground (a signpost is in a building's way)
    bridges = (M.lay.get("places", {}).get("bridges") or {})
    wants = [(bridges["main"]["b"][0] + 4.0, bridges["main"]["b"][1] - 3.0, 200.0), tuple(VP.FG([(34, -90, 15.0)])[0][:2]) + (60.0,),
             (VP.TOWER0[0] + 9.0, VP.TOWER0[1] + 2.0, 120.0), (-156.0, -27.0, 10.0), (160.0, -237.0, 190.0),
             (bridges["north"]["b"][0] + 4.0, bridges["north"]["b"][1] - 3.0, 250.0)]
    for (sx, sy, yaw) in wants:
        spots = []
        for dy in np.arange(-8.0, 8.01, 0.5):
            for dx in np.arange(-8.0, 8.01, 0.5):
                x, y = sx + dx, sy + dy
                if 2.0 <= float(M.at(G["pathd"], x, y)) <= 4.5 and abs(x) < M.half - 3.0 and abs(y) < M.half - 3.0:
                    spots.append((math.hypot(dx, dy), x, y))
        add("SM_RD_Signpost", [(x, y) for (_, x, y) in sorted(spots)] or [(sx, sy)], yaw, step=0.3, walk=0.9, off_pads=True, core=0.5)
    for p_ in out:                                                   # (plants and stones keep clear of them)
        lo, hi = meta(p_["mesh"])["bounds"]
        G["keep_out"].append((p_["pos"][0], p_["pos"][1], 0.9 * p_["scale"] * max(abs(lo[0]), abs(lo[1]), hi[0], hi[1])))
    by = {}
    for p_ in out:
        by[p_["mesh"]] = by.get(p_["mesh"], 0) + 1
    print("props: %d (%s)" % (len(out), ", ".join("%s %d" % kv for kv in sorted(by.items()))))
    for t in left:
        print("  LEFT OUT " + t)
    return out


# ------------------------------------------------------------------------------------------------ a chunk's borders
def border_skirts(M, gm, ci, cj, depth=1.5, H=None):
    """Under each of a ground chunk's borders with another chunk, a skirt DEPTH m down from the lower of the two columns
    that meet there (the map's own sides have their wall already). Two chunks are two meshes: Nanite simplifies each
    by itself and the edge between them is open on both, so from far off a hairline of fog showed along every chunk's
    side (an 80 m grid over the whole map from the wide view, white at the golden hour). With a skirt the ground's own
    border is an edge two faces share, which holds, and what little still opens shows the skirt, drawn as the ground's
    top (UV2 1000: "not a side"). It lies under both grounds: nothing sees it and nothing stands on it. H: the mesh's heights (bake's)."""
    H, N = (M.H if H is None else H), M.N
    i0, i1, j0, j1 = ci * CHUNK, (ci + 1) * CHUNK, cj * CHUNK, (cj + 1) * CHUNK
    x = lambda i: M.X0 + i * CELL
    y = lambda j: M.Y0 + j * CELL
    n = 0

    def runs(z):
        cut = np.flatnonzero(np.diff(z)) + 1
        return zip(np.concatenate([[0], cut]), np.concatenate([cut, [len(z)]]))

    def put(P, nrm):
        P = np.array(P, np.float64)
        gm.quad("ground", P, P[:, :2] * K.UVS, None, (1000.0, 1000.0), (1, 1, 1, 0), nrm)

    if i0 > 0:                                                   # west: it looks west, runs along y
        z = np.minimum(H[j0:j1, i0], H[j0:j1, i0 - 1])
        for (a, b) in runs(z):
            h, l, xx, ya, yb = float(z[a]), float(z[a]) - depth, x(i0), y(j0 + a), y(j0 + b)
            put([[xx, yb, l], [xx, ya, l], [xx, ya, h], [xx, yb, h]], (-1, 0, 0))
            n += 1
    if i1 < N:                                                   # east
        z = np.minimum(H[j0:j1, i1 - 1], H[j0:j1, i1])
        for (a, b) in runs(z):
            h, l, xx, ya, yb = float(z[a]), float(z[a]) - depth, x(i1), y(j0 + a), y(j0 + b)
            put([[xx, ya, l], [xx, yb, l], [xx, yb, h], [xx, ya, h]], (1, 0, 0))
            n += 1
    if j0 > 0:                                                   # south: it looks south, runs along x
        z = np.minimum(H[j0, i0:i1], H[j0 - 1, i0:i1])
        for (a, b) in runs(z):
            h, l, yy, xa, xb = float(z[a]), float(z[a]) - depth, y(j0), x(i0 + a), x(i0 + b)
            put([[xa, yy, l], [xb, yy, l], [xb, yy, h], [xa, yy, h]], (0, -1, 0))
            n += 1
    if j1 < N:                                                   # north
        z = np.minimum(H[j1 - 1, i0:i1], H[j1, i0:i1])
        for (a, b) in runs(z):
            h, l, yy, xa, xb = float(z[a]), float(z[a]) - depth, y(j1), x(i0 + a), x(i0 + b)
            put([[xb, yy, l], [xa, yy, l], [xa, yy, h], [xb, yy, h]], (0, 1, 0))
            n += 1
    return n


# ------------------------------------------------------------------------------------------------ the bake
def bake(M, G, L, things, rock, cut, runs, do_ground=True):
    t0 = time.time()
    os.makedirs(M.out, exist_ok=True)
    os.makedirs(M.src, exist_ok=True)
    pre = "SM_%sRD_" % M.name
    for p in os.listdir(M.out):
        if p.startswith(pre) and p.endswith((".glb", ".json")) and (do_ground or "_Ground_" not in p):
            os.remove(os.path.join(M.out, p))
    N = M.N
    # the ground's MESH under the bridges' decks (walkways.py, rule 2): nothing of it within 25 cm of a deck's top under
    # the deck. The record (M.H) is as it was: the plan's landings are level with the deck, and the deck's first metres
    # lay over them at the same height, the road's cobbles drawn through the planks in patches
    H, ncut = WK.under_decks(M.H, M.X, M.Y, CELL, G["decks"])
    jj, ii = np.nonzero(H != M.H)
    pre_ = "SM_%sRD_Ground_" % M.name
    print("  under the decks: %d cells of the ground's mesh taken down (%s); their chunks, for build_refresh.py's ONLY: %s" % (
        ncut, ", ".join("%s %s" % (d["name"], d["mesh"]) for d in G["decks"]), sorted(set("%s%d_%d" % (pre_, i // CHUNK, j // CHUNK) for j, i in zip(jj, ii)))))
    chunks = dict(ground=[], rock=[], cut=[], blockers=[])
    # blockers over 15 cm; what is culled far off is in the ground (pebbles: gravel; flowers and ferns: cover)
    col = Mesh(pre + "Decor_Col")
    cover = np.zeros(L["moss"].shape)
    res = CELL / MF
    for (k, x, y, z, yaw, sc, tint) in things:
        j, i = int((x - M.X0) / res), int((y - M.Y0) / res)
        if not (1 <= i < cover.shape[0] - 1 and 1 <= j < cover.shape[1] - 1):
            continue
        if "Pebble" in k:
            L["gravel"][i - 1:i + 2, j - 1:j + 2] = np.maximum(L["gravel"][i - 1:i + 2, j - 1:j + 2], 0.42)
        elif any(t in k for t in ("Fern", "Bluebell", "Poppy", "WhiteFlower")):
            cover[i - 1:i + 2, j - 1:j + 2] += 0.3
        if M.key not in NO_BLOCKERS and any(t in k for t in TALL):
            lo, hi = A.get(k).bounds()
            if hi[2] * sc > 0.15:
                w = max(0.3, min(hi[0] - lo[0], hi[1] - lo[1]) * sc * 0.85)
                col.box((x, y, z + 0.6), (w, w, 1.2), "col", R=rot_z(yaw), edges=False, ground=1.0)
    L["cover"] = np.clip(cover, 0, 1)
    to8 = lambda a: np.clip(np.round(a * 255.0), 0, 255).astype(np.uint8)
    Image.fromarray(np.dstack([to8(L[k]) for k in ("dirt", "path", "gravel", "cobble")])[::-1], "RGBA").save(os.path.join(M.src, "T_%sRD_MaskA.png" % M.name))
    Image.fromarray(np.dstack([to8(L["moss"]), to8(L["lush"]), to8(L["shade"]), to8(L["cover"])])[::-1], "RGBA").save(os.path.join(M.src, "T_%sRD_MaskB.png" % M.name))
    grass = np.clip(1.0 - np.maximum.reduce([L["dirt"], L["path"], L["gravel"] * 0.9, L["cobble"]]), 0, 1)[1::2, 1::2]
    lip = np.clip(grass * 1.2, 0, 1)
    back = np.zeros(H.shape, bool)                              # (a face is dark and plain where facing stands before it)
    for (start, along, n, Lr, lo, hi) in runs:
        k = np.arange(0.25, Lr, CELL)
        px = start[0] + along[0] * k - n[0] * 0.25
        py = start[1] + along[1] * k - n[1] * 0.25
        back[np.clip(((py - M.Y0) / CELL).astype(int), 0, N - 1), np.clip(((px - M.X0) / CELL).astype(int), 0, N - 1)] = True
    nq = 0
    conformed = [0, 0]
    nch = N // CHUNK
    for cj in range(nch):
        for ci in range(nch):
            name = "%sGround_%d_%d" % (pre, ci, cj)
            chunks["ground"].append(name)
            if not do_ground:
                continue
            a0, a1, b0, b1 = max(0, cj * CHUNK - 1), min(N, (cj + 1) * CHUNK + 1), max(0, ci * CHUNK - 1), min(N, (ci + 1) * CHUNK + 1)
            ghost = np.ones((a1 - a0, b1 - b0), bool)
            ghost[cj * CHUNK - a0:(cj + 1) * CHUNK - a0, ci * CHUNK - b0:(ci + 1) * CHUNK - b0] = False
            gm = HB.terrain(name, H[a0:a1, b0:b1], M.X0 + b0 * CELL, M.Y0 + a0 * CELL, CELL, lip[a0:a1, b0:b1], back[a0:a1, b0:b1], skirt=40.0, ghost=ghost)
            if M.cfg.get("conform"):
                border_skirts(M, gm, ci, cj, H=H)
            gm.export(M.out, collision="complex")
            nq += gm.count()
            if M.cfg.get("conform"):
                # (every T-junction of the chunk's quads given a vertex: the ground is one closed sheet of positions and
                # Nanite's simplification keeps it closed. As the mesher makes it, a soup of quads, every coarse level
                # is torn: gaps along the treads of every stepped slope, seen from 700 m and more and while the pages
                # stream in. Tools/redesign/glb_conform.py; Docs/UE59/MAP_REFRESH.md, "The far gaps")
                r = GC.conform(os.path.join(M.out, name + ".glb"))
                conformed[0] += r["t_junctions"]
                conformed[1] += r["triangles"][1]
    print("  ground: %d chunks, %d quads; %.0f s" % (len(chunks["ground"]), nq, time.time() - t0))
    if conformed[0]:
        print("  ground conformed: %d T-junctions given a vertex, %d triangles now" % tuple(conformed))
    groups = {}
    for kind, fm in (("rock", rock), ("cut", cut)):
        if fm is None:
            continue
        for slot, quads in fm.q.items():
            for qd in quads:
                c = qd[0].mean(axis=0)
                key = (kind, int((c[0] - M.X0) // 80.0), int((c[1] - M.Y0) // 80.0))
                groups.setdefault(key, Mesh("%s%s_%d_%d" % ((pre, kind.capitalize()) + key[1:]))).q.setdefault(slot, []).append(qd)
    for key in sorted(groups):
        groups[key].export(M.out)
        chunks[key[0]].append(groups[key].name)
        nq += groups[key].count()
    if col.count():
        col.export(M.out)
        chunks["blockers"].append(col.name)
    print("baked: %d quads, %d rock and %d cut chunks, %d decor blockers; %.0f s" % (nq, len(chunks["rock"]), len(chunks["cut"]), col.count() // 6, time.time() - t0))
    return chunks, col.count() // 6


def write_scatter(M, things):
    kinds = {}
    for (k, x, y, z, yaw, sc, tint) in things:
        kinds.setdefault(k, []).append((x, y, z, yaw, sc))
    index, off = [], 0
    with open(os.path.join(M.out, "scatter.f32"), "wb") as f:
        for mesh in sorted(kinds):
            a = np.array(kinds[mesh], np.float32)
            f.write(a.astype("<f4").tobytes())
            index.append(dict(mesh=mesh, count=int(len(a)), offset=off))
            off += int(len(a)) * 5
    json.dump(index, open(os.path.join(M.out, "scatter.json"), "w"), indent=1)
    return {e["mesh"]: e["count"] for e in index}


def main(argv):
    t0 = time.time()
    key = next((a for a in argv if a in CFG), None)
    if not key:
        print(__doc__)
        return 1
    M = Map(key)
    if "--dz" in argv:
        old = np.load(argv[argv.index("--dz") + 1])
        dz = (M.H - old["h"].astype(np.float64)).astype("<f4")
        os.makedirs(M.out, exist_ok=True)
        with open(os.path.join(M.out, "dz.f32"), "wb") as f:
            f.write(dz.tobytes())
        moved = np.abs(dz) > 0.02
        print("%s: the ground moved under %d cells (%d of them dry), by %.2f to %.2f m -> %s" % (key, moved.sum(), (moved & ~M.water).sum(), dz.min(), dz.max(), os.path.join(M.out, "dz.f32")))
        return 0
    G = fields(M)
    F = D.analyse(M.H, CELL, sun=G["sunv"])
    L = layers(M, G, F)
    if "--quick" in argv:
        return 0
    plist = props(M, G)                                             # (before the dressing: plants and stones keep clear of them)
    things = dress(M, G, F, L)
    rock = cut = None
    runs, nblocks = [], dict(rock=0, cut=0)
    if "--no-facing" not in argv:
        rock, cut, runs, nblocks = facing_all(M, G, F)
        things += vines(M, G, L, runs, np.random.default_rng(M.cfg["seed"] + 4))
    chunks, nblock = bake(M, G, L, things, rock, cut, runs, "--no-ground" not in argv)
    counts = write_scatter(M, things)
    plants = sum(v for k, v in counts.items() if any(p in k for p in PLANTS))
    rd = dict(name=M.name, key=key, map=M.lay["map"], half=M.half, mask=dict(x0=M.X0, y0=M.Y0, size=2 * M.half), chunks=chunks, counts=counts, props=plist,
              stats=dict(plants=plants, stones=sum(counts.values()) - plants, blocks=nblocks, blockers=nblock, density=M.cfg["density"],
                         level_dump=bool(M.level)))
    json.dump(rd, open(os.path.join(K.OUT, key + "_rd.json"), "w"), indent=1)
    print("%s: %d plants, %d stones and vines in %d kinds; %d ground, %d rock, %d cut chunks; %.0f s" % (
        key, plants, sum(counts.values()) - plants, len(counts), len(chunks["ground"]), len(chunks["rock"]), len(chunks["cut"]), time.time() - t0))
    for k in sorted(counts):
        print("  %-22s %d" % (k, counts[k]))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
