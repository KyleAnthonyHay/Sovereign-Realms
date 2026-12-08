#!/usr/bin/env python3
"""The plan of /Game/Maps/L_LookMine, the redesign's first look test: a small quarry and mine entrance after
References/Redesign/target_mine_quarry.png.

    Tools/.venv/Scripts/python.exe Tools/redesign/lookmine_plan.py [--preview] [--no-meshes]

Writes SourceArt/Redesign/LookMine/: the level's baked meshes (SM_LookMine_*.glb), the ground's two masks
(T_LookMine_MaskA / B.png) and lookmine.json (the camera, the sun, the props, the lamps, the chunks), which
Tools/redesign/build_look.py turns into the level in the 5.9 editor. --preview also draws the hero and an overview
picture with the software renderer (SourceArt/Redesign/Previews/lookmine_*.png).

Metres, +X east, +Y north. The hero camera stands at the origin looking north up the track; the quarry is a horseshoe
of benches open to the south, 40 m across, its floor at z = 0; the mine's mouth is in the back wall.

  the ground      one heightfield of 50 cm columns (224 x 224: 112 m square), heights in eighth-metre slabs on the
                  floor and the meadow, whole and half blocks on the benches. It is the only thing a unit stands on
                  (tag Ground, collision = its faces): flat, clean, exactly what the path grid samples.
  the facing      the benches' faces are dressed with cut blocks of uneven length, height and stand-out, chipped,
                  in courses; no collision (the heightfield's own wall stands a hand behind them).
  the dressing    Tools/redesign/rddress.py: the ground's layers and everything small, from the land's own shape.
  the props       Tools/redesign/rdassets.py's meshes, placed as actors (those a unit must walk round have blockers).
  the rim         oaks on the rim and round the meadow; beyond the square a ring of coarser land and far oaks.
"""
import json
import math
import os
import sys
import time

import numpy as np
from scipy import ndimage as ndi
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rdkit as K
import rdassets as A
import rddress as D
from rdkit import Mesh, T, rot_z

OUT = os.path.join(K.OUT, "LookMine")
SEED = 7
CELL = 0.5
BX0, BY0, BN = -130.0, -90.0, 520           # the big grid (the ring round the map too): 260 m square
PX0, PY0, PN = -56.0, -16.0, 224            # the playable square: 112 m
PJ, PI = int((PX0 - BX0) / CELL), int((PY0 - BY0) / CELL)
MF = 2                                      # the masks: twice as fine as the columns (25 cm)
CHUNK = 112                                 # cells a chunk (56 m): 2 x 2 chunks

TRACK = [(0.4, -40.0), (0.5, -8.0), (0.9, 2.0), (1.3, 10.0), (2.6, 22.0), (3.8, 31.0), (4.0, 38.0), (4.0, 48.0)]
TRACK_W = 2.1
PORTAL_X = 4.0
SUN_GOLD = (115.0, 20.0)                    # where the sun stands at `vl.Time golden`: bearing (clockwise from north), elevation
SUN_NOON = (53.0, 54.0)                     # and as the level is built (its midday): the day's arc is 150 degrees
CAMERA = dict(pos=(0.3, 0.0), eye=1.62, yaw=0.0, pitch=1.2, fov=75.0, width=1672, height=941)


def smooth(a, b, x):
    return D.smooth(a, b, x)


def q(v, step):
    return np.round(np.asarray(v) / step) * step


def track_distance(X, Y):
    d = np.full(X.shape, 1e9)
    for (ax, ay), (bx, by) in zip(TRACK[:-1], TRACK[1:]):
        vx, vy = bx - ax, by - ay
        t = np.clip(((X - ax) * vx + (Y - ay) * vy) / (vx * vx + vy * vy), 0, 1)
        d = np.minimum(d, np.hypot(X - ax - t * vx, Y - ay - t * vy))
    return d


def track_x(y):
    ys = [p[1] for p in TRACK]
    xs = [p[0] for p in TRACK]
    return np.interp(y, ys, xs)


# ------------------------------------------------------------------------------------------------ the land
def land():
    X, Y = D.grid_xy((BN, BN), CELL, BX0, BY0)
    n = lambda scale, s, o=3: K.value_noise(X, Y, scale, SEED + s, o)
    floor = (((X + 1.0) / 20.0) ** 2 + ((Y - 25.0) / 15.0) ** 2) < 1.0
    floor |= (X - track_x(Y) > -8.5 - 2.0 * (n(7.0, 11) - 0.5)) & (X - track_x(Y) < 10.0 + 2.0 * (n(7.0, 12) - 0.5)) & (Y < 16.0) & (Y > -22.0)
    floor |= (np.abs(X - PORTAL_X) < 4.5) & (Y > 30.0) & (Y < 40.5)
    d_out = ndi.distance_transform_edt(~floor) * CELL
    calm = smooth(5.0, 11.0, np.hypot(X - PORTAL_X, Y - 40.5))                   # the wall round the mine's mouth is straight
    dw = d_out + (n(9.0, 1) - 0.5) * 3.4 * calm
    dwq = dw.reshape(BN // 2, 2, BN // 2, 2).mean(axis=(1, 3)).repeat(2, axis=0).repeat(2, axis=1)     # the plan in 1 m blocks
    # the benches: five lifts of 2.5 m; the front of a bench is bitten into (blocks taken out, half lifts left standing)
    # the benches: six lifts, low and broad by the floor (a metre: one sees their grass from the ground), higher behind;
    # round the mine's mouth the first lift is 3.5 m, so the tunnel has rock over it. (distance out, lift)
    open_lifts = [(0.0, 1.0), (4.0, 1.5), (7.5, 2.0), (10.5, 2.5), (13.0, 2.5), (15.5, 3.0)]
    mouth_lifts = [(0.0, 3.5), (3.5, 2.5), (7.0, 2.5), (10.5, 2.5), (13.0, 1.5), (15.5, 0.0)]
    at_mouth = (np.abs(np.floor(X) + 0.5 - PORTAL_X) < 7.0) & (Y > 30.0)
    south = smooth(5.0, 19.0, Y + (n(11.0, 2) - 0.5) * 5.0)
    southq = south.reshape(BN // 4, 4, BN // 4, 4).mean(axis=(1, 3)).repeat(4, axis=0).repeat(4, axis=1)       # (in 2 m blocks)
    nl = np.floor(6.0 * southq + 0.5).astype(int)                 # how many lifts stand here: six at the back, none at the way in
    hb = np.zeros(X.shape)
    bench = np.zeros(X.shape, int)
    n5 = K.value_noise(np.floor(X) + 0.5, np.floor(Y) + 0.5, 3.5, SEED + 5, 2)
    for k in range(6):
        t = np.where(at_mouth, mouth_lifts[k][0], open_lifts[k][0])
        lift = np.where(at_mouth, mouth_lifts[k][1], open_lifts[k][1])
        on = (dwq > t) & (k < nl)
        hb += lift * on
        bench += on
        front = on & (dwq < t + 1.0) & (lift >= 2.0) & ~at_mouth
        hb -= np.where(front & (n5 > 0.7), 1.0, 0.0) + np.where(front & (n5 > 0.84), 0.5, 0.0)
    RIM = 15.5
    far = smooth(62.0, 125.0, np.hypot(X, Y - 30.0)) * 11.0                      # the far land rises to a wooded skyline
    meadow = np.maximum(0.0, n(13.0, 7) - 0.42) * 1.7 * smooth(0.5, 5.0, d_out)
    # beyond the last bench: the natural hill, smooth (eighth slabs), as high as the benches it stands behind
    rim = (12.5 + smooth(RIM, 32.0, dw) * 2.2 + (n(16.0, 6) - 0.5) * 2.6) * smooth(0.0, 1.0, south * 1.02)
    natural = dwq > RIM
    H = np.where(natural, q(np.maximum(rim, meadow) + far, 0.125), np.where(hb >= 0.5, q(hb, 0.5), q(meadow, 0.125)))
    # the floor: all but level; the track dead level
    td = track_distance(X, Y)
    relief = q(np.maximum(0.0, n(6.0, 8) - 0.55) * 0.5 * smooth(2.5, 6.0, td), 0.125)
    H = np.where(floor, relief, H)
    return dict(X=X, Y=Y, H=H, floor=floor, dwq=dwq, bench=bench * (~floor) * (dwq <= RIM), south=south, td=td, d_out=d_out)


def carve_mouth(L):
    """The mine's mouth: where the back wall stands at the portal's X, and a slot 4 m wide and 6.5 m deep cut into it
    (the tunnel's floor is ground a unit can walk; its roof is dressing)."""
    H = L["H"]
    j = int((PORTAL_X - BX0) / CELL)
    i0 = int((30.0 - BY0) / CELL)
    col = H[i0:, j]
    wall_i = i0 + int(np.argmax(col >= 0.5))
    yp = BY0 + wall_i * CELL
    orig = H.copy()
    slot = np.zeros(H.shape, bool)
    slot[wall_i:wall_i + 13, j - 4:j + 4] = True
    H[slot] = 0.0
    L.update(H=H, Horig=orig, slot=slot, portal_y=yp, slot_i=(wall_i, wall_i + 13), slot_j=(j - 4, j + 4))
    L["floor"] = L["floor"] | slot
    return L


# ------------------------------------------------------------------------------------------------ the ground's mesh
def terrain(name, H, x0, y0, cell, lip, back, hole=None, skirt=3.0, top_slot="ground", side_slot="ground_side", back_slot="quarry_back", ghost=None):
    """A heightfield's faces: tops (joined where level) and sides (only where the neighbour is lower: hidden faces are
    never made). lip[i, j]: how much grass hangs over the edge of this column's top; back[i, j]: this column's high
    faces are behind the quarry's facing (drawn dark and plain). hole: columns that are not there (a skirt goes down
    beside them). ghost: columns that are a neighbour's (their heights are known, their faces are not made here)."""
    m = Mesh(name)
    ny, nx = H.shape
    known = np.ones(H.shape, bool) if hole is None else ~hole
    inside = known if ghost is None else known & ~ghost
    for h in np.unique(H[inside]):
        mask = (H == h) & inside
        ii, jj = np.nonzero(mask)
        a, b, c, d = ii.min(), ii.max() + 1, jj.min(), jj.max() + 1
        for (i0, j0, i1, j1) in K._greedy(mask[a:b, c:d]):
            xa, xb, ya, yb = x0 + (c + j0) * cell, x0 + (c + j1) * cell, y0 + (a + i0) * cell, y0 + (a + i1) * cell
            P = [[xa, ya, h], [xb, ya, h], [xb, yb, h], [xa, yb, h]]
            m.quad(top_slot, P, np.array([[xa, ya], [xb, ya], [xb, yb], [xa, yb]]) * K.UVS, None, (1000.0, 1000.0), (1, 1, 1, 0), (0, 0, 1))
    Hp = np.pad(H, 1, mode="edge")
    ip = np.pad(known, 1, constant_values=False)
    for (di, dj) in ((1, 0), (-1, 0), (0, 1), (0, -1)):
        nb = Hp[1 + di:1 + di + ny, 1 + dj:1 + dj + nx]
        nin = ip[1 + di:1 + di + ny, 1 + dj:1 + dj + nx]
        low = np.where(nin, nb, H - skirt)
        face = inside & (H > low + 1e-6)
        lines = range(ny) if di != 0 else range(nx)
        for a in lines:
            idx = np.nonzero(face[a, :] if di != 0 else face[:, a])[0]
            k = 0
            while k < len(idx):
                s = idx[k]
                get = (lambda t: (a, t)) if di != 0 else (lambda t: (t, a))
                h, l = H[get(s)], low[get(s)]
                lp, bk = lip[get(s)], back[get(s)]
                e = s
                while k + 1 < len(idx) and idx[k + 1] == e + 1 and H[get(e + 1)] == h and low[get(e + 1)] == l and back[get(e + 1)] == bk and abs(lip[get(e + 1)] - lp) < 0.3:
                    k += 1
                    e = idx[k]
                k += 1
                L = (e - s + 1) * cell
                if di != 0:                                   # the face looks north (+1) or south (-1); it runs along x
                    yy = y0 + (a + (1 if di > 0 else 0)) * cell
                    xa, xb = x0 + s * cell, x0 + (e + 1) * cell
                    if di > 0:
                        P = [[xb, yy, l], [xa, yy, l], [xa, yy, h], [xb, yy, h]]
                    else:
                        P = [[xa, yy, l], [xb, yy, l], [xb, yy, h], [xa, yy, h]]
                    nrm = (0, di, 0)
                else:                                         # looks east (+1) or west (-1); runs along y
                    xx = x0 + (a + (1 if dj > 0 else 0)) * cell
                    ya, yb = y0 + s * cell, y0 + (e + 1) * cell
                    if dj > 0:
                        P = [[xx, ya, l], [xx, yb, l], [xx, yb, h], [xx, ya, h]]
                    else:
                        P = [[xx, yb, l], [xx, ya, l], [xx, ya, h], [xx, yb, h]]
                    nrm = (dj, 0, 0)
                uvm = np.array([[0, 0], [L, 0], [L, h - l], [0, h - l]])
                off = np.array([(s * 13 + a * 7) % 128, int(round(l * 32)) % 128]) * T
                is_back = bool(bk) and (h - l) >= 1.0
                m.quad(back_slot if is_back else side_slot, P, (uvm + off) * K.UVS, uvm, (L, h - l), (1, 1, 1, 0.0 if is_back else float(lp)), nrm)
    return m


# ------------------------------------------------------------------------------------------------ the quarry's facing
def wall_runs(H, x0, y0, cell, zone, drop=1.0):
    """The faces of the benches: [(start xyz, along 3, normal 3, length, low, high)] for every straight stretch of a
    face `drop` or more high whose foot and top keep their heights."""
    out = []
    ny, nx = H.shape
    for (di, dj) in ((1, 0), (-1, 0), (0, 1), (0, -1)):
        hi = H
        lo = np.roll(H, (-di, -dj), axis=(0, 1))              # the neighbour on the (di, dj) side
        face = (hi - lo >= drop) & zone
        if di > 0:
            face[-1, :] = False
        if di < 0:
            face[0, :] = False
        if dj > 0:
            face[:, -1] = False
        if dj < 0:
            face[:, 0] = False
        for a in (range(ny) if di != 0 else range(nx)):
            line = face[a, :] if di != 0 else face[:, a]
            idx = np.nonzero(line)[0]
            k = 0
            while k < len(idx):
                s = idx[k]
                get = (lambda t: (a, t)) if di != 0 else (lambda t: (t, a))
                h, l = hi[get(s)], lo[get(s)]
                e = s
                while k + 1 < len(idx) and idx[k + 1] == e + 1 and hi[get(e + 1)] == h and lo[get(e + 1)] == l:
                    k += 1
                    e = idx[k]
                k += 1
                n = np.array([dj, di, 0.0])
                if di != 0:
                    yy = y0 + (a + (1 if di > 0 else 0)) * cell
                    start = np.array([x0 + s * cell, yy, 0.0])
                    along = np.array([1.0, 0, 0])
                else:
                    xx = x0 + (a + (1 if dj > 0 else 0)) * cell
                    start = np.array([xx, y0 + s * cell, 0.0])
                    along = np.array([0, 1.0, 0])
                out.append((start, along, n, (e - s + 1) * cell, float(l), float(h)))
    return out


def facing(runs, rng, shelter_at, skip=None):
    """Cut blocks in courses over every run: lengths 0.5 to 1.6 m, course heights 0.5 to 1 m, each block standing out
    of the face by its own hand's breadth (3 to 28 cm), tinted, chipped at the front; the top course level with the
    ledge or a little proud of it. Moss by shelter: the foot of a face, its corners, its shaded side, its top."""
    m = Mesh("facing", seed=SEED + 50)
    count = 0
    for (start, along, n, L, lo, hi) in runs:
        R = np.stack([np.cross(-n, [0, 0, 1.0]), -n, [0, 0, 1.0]], axis=1)
        z = lo - 0.06
        courses = []
        while z < hi - 1e-6:
            left = hi - z
            ch = float(rng.choice([0.625, 0.75, 0.875, 1.0, 1.25], p=[0.12, 0.22, 0.26, 0.26, 0.14]))
            if left - ch < 0.5:
                ch = left
            courses.append((z, ch))
            z += ch
        for ci, (z0, ch) in enumerate(courses):
            top = ci == len(courses) - 1
            s = -0.22 - float(rng.uniform(0.0, 0.6))
            while s < L + 0.22:
                bl = float(rng.choice([0.625, 0.75, 0.875, 1.0, 1.125, 1.25, 1.5, 1.75, 2.0], p=[0.06, 0.1, 0.14, 0.18, 0.14, 0.14, 0.12, 0.08, 0.04]))
                a0, a1 = max(s, -0.22), min(s + bl, L + 0.22)
                s += bl
                if a1 - a0 < 0.2:
                    continue
                prot = float(rng.choice([0.03, 0.06, 0.09, 0.125, 0.19, 0.25, 0.31, 0.4], p=[0.08, 0.16, 0.2, 0.2, 0.14, 0.1, 0.08, 0.04])) + rng.uniform(0, 0.004)
                if rng.random() < 0.035 and not top:
                    continue                                   # a block gone: the dark rock behind shows
                depth = 0.7
                h = ch - 0.012
                zt = z0 + ch
                if top:
                    proud = rng.uniform(0.04, 0.14) if rng.random() < 0.4 else -0.025
                    h += proud
                c = start + along * (a0 + a1) * 0.5 + n * (prot - depth * 0.5) + np.array([0, 0, z0 + h * 0.5])
                if skip is not None and skip(c):
                    continue
                sh = shelter_at(c[0] + n[0] * 0.4, c[1] + n[1] * 0.4)
                foot = max(0.0, 1.0 - (z0 - lo) / 1.2)
                moss = float(np.clip(0.04 + 0.5 * sh + 0.3 * foot * rng.random() + (0.35 if top else 0.0) + rng.uniform(-0.22, 0.14), 0, 1))
                tint = A.stone_tint(rng, 0.9, 0.11, 0.045) * (0.95 + 0.05 * (1.0 - foot))
                A.chipped(m, c, (a1 - a0 - 0.014, depth, h), "stone", R=R, tint=tint, moss=moss, chips=int(rng.choice([0, 1, 1, 2, 2, 3])), rng=rng,
                          cell=0.125, faces="front", ground=1.0)
                count += 1
    return m, count


# ------------------------------------------------------------------------------------------------ trees
def far_oak(v):
    """A far oak for the ring round the map: a trunk and three or four coarse leaf heaps (75 cm cubes)."""
    m = Mesh("far_oak_%d" % v, seed=900 + v)
    r = np.random.default_rng(900 + v)
    A.beam(m, (0, 0, -0.5), (r.uniform(-0.4, 0.4), r.uniform(-0.4, 0.4), 5.0), 0.8, 0.8, "bark", (0.85, 0.85, 0.85), up=(0, 1, 0))
    for k in range(3 + v % 2):
        a = r.uniform(0, 2 * math.pi)
        d = r.uniform(0.6, 2.4) if k else 0.0
        g = r.uniform(0.82, 1.0)
        A.leaf_cluster(m, (math.cos(a) * d, math.sin(a) * d, 6.2 + r.uniform(-0.8, 1.4)), (r.uniform(2.6, 3.6), r.uniform(2.6, 3.6), r.uniform(1.6, 2.3)), r, cell=0.75,
                       tint=(g * 0.96, g, g * 0.9), erode=0.3, slot="farleaf")
    return m


def place_trees(L, rng):
    """Trees: the hero's (authored), then the rim and the meadow's sides by rule: rim ground (beyond the last bench) and
    meadow away from the track and the camera's sight, no closer than 7 to 9.5 m to each other. They are the game's own
    trees (the owner, 7 Dec 2026: "use the original trees"): /Game/Voxel/Meshes SM_Tree2_D (most), SM_Tree2_C (one in
    five), SM_Tree2_B (the broad ones by the camera), trunk and leaves; kind 0 = D, 1 = C, 2 = B.
    (rdassets.py's SM_RD_Oak_* stay in the repo, unused.)"""
    H, X, Y = L["H"], L["X"], L["Y"]
    # (no crown over the yard: from the overview it hides the units under it, and the RTS view wins. The three that framed
    # the eye-level picture from inside the quarry are gone; the one by the way in stays.)
    trees = [(-12.5, -3.0, 2, 0.85, 100.0)]
    ok = ((L["dwq"] > 16.2) | ((~L["floor"]) & (L["south"] < 0.25) & (L["d_out"] > 3.0)))
    ok &= (X > PX0 + 3) & (X < PX0 + PN * CELL - 3) & (Y > PY0 + 3) & (Y < PY0 + PN * CELL - 3)
    ok &= ~((np.abs(X - track_x(Y)) < 15.0) & (Y < 18.0))            # the way in stays open (the overview sees the yard, not crowns)
    # and the evening sun's way to the foreground: no crown between it and the track's first metres (bearing 85 to 145 from there)
    sb = np.degrees(np.arctan2(X - 0.5, Y - 6.0))
    ok &= ~((sb > 85.0) & (sb < 145.0) & (np.hypot(X - 0.5, Y - 6.0) < 48.0))
    cand = np.argwhere(ok)
    rng.shuffle(cand)
    pts = [(t[0], t[1]) for t in trees]
    for (i, j) in cand[:9000]:
        x, y = X[i, j], Y[i, j]
        rim = L["dwq"][i, j] > 16.2 and L["south"][i, j] > 0.5
        gap = 7.6 if rim else 9.5
        if all((x - px) ** 2 + (y - py) ** 2 > gap * gap for (px, py) in pts):
            pts.append((x, y))
            kind = 1 if rng.random() < 0.2 else 0
            sc = rng.uniform(0.8, 1.05) if kind == 1 else rng.uniform(1.0, 1.45)
            trees.append((float(x), float(y), kind, float(sc), float(rng.uniform(0, 360))))
    return trees


# ------------------------------------------------------------------------------------------------ the plan
def sky_plan():
    """Blocky clouds (AVLSky: boxes of cloud, the troops' own style) over and round the map, and two flocks of birds."""
    r = np.random.default_rng(SEED + 20)
    clouds = []
    for k in range(30):
        a, d = r.uniform(0, 2 * math.pi), r.uniform(60.0, 950.0)
        clouds.append([round(math.sin(a) * d, 1), round(30.0 + math.cos(a) * d, 1), round(r.uniform(190.0, 330.0), 1),
                       round(r.uniform(60.0, 150.0), 1), round(r.uniform(40.0, 95.0), 1), round(r.uniform(14.0, 28.0), 1)])
    return dict(clouds=clouds, flocks=[[-40.0, 60.0, 70.0, 30.0], [60.0, -10.0, 90.0, 35.0]], birds_per_flock=5)


def height_at(L, x, y):
    j = int(np.clip((x - BX0) / CELL, 0, BN - 1))
    i = int(np.clip((y - BY0) / CELL, 0, BN - 1))
    return float(L["H"][i, j])


def props(L):
    """The yard's things: (mesh, x, y, yaw, scale, tags). Placed as actors."""
    yp = L["portal_y"]
    sh = (8.9, 12.7, -64.0)                                   # the shed: its gable and open front to the west-south-west, the track
    c, s = math.cos(math.radians(sh[2])), math.sin(math.radians(sh[2]))
    wall = lambda ly, out: (sh[0] + c * 1.8 - s * ly + c * out, sh[1] + s * 1.8 + c * ly + s * out)
    P = [
        ("SM_RD_MinePortal", PORTAL_X, yp - 0.25, 0.0, 1.0, ["Selectable", "Name:Gold Mine", "Team:Neutral", "Mounded"]),
        ("SM_RD_Crane", -4.6, 22.5, -8.0, 1.0, []),
        ("SM_RD_Pallet_C", -6.4, 13.4, 8.0, 1.0, []), ("SM_RD_Pallet_A", -4.0, 15.1, -6.0, 1.0, []), ("SM_RD_Pallet_B", -3.3, 12.4, 84.0, 1.0, []),
        ("SM_RD_Pallet_A", -8.4, 15.6, 14.0, 1.0, []), ("SM_RD_Pallet_B", -7.2, 18.6, -12.0, 1.0, []), ("SM_RD_Pallet_A", 10.5, 27.5, 30.0, 1.0, []),
        ("SM_RD_Cart", 4.6, 20.4, 192.0, 1.0, []),
        ("SM_RD_Shed", sh[0], sh[1], sh[2], 1.0, []),
        ("SM_RD_Planks", 3.6, 11.6, 24.0, 1.0, []), ("SM_RD_Crate_B", 4.6, 9.9, 12.0, 1.0, []), ("SM_RD_Crate_A", 9.6, 18.2, 40.0, 1.0, []),
        ("SM_RD_Barrel",) + wall(-2.0, 0.55) + (0.0, 1.0, []), ("SM_RD_Barrel", 10.6, 17.4, 30.0, 0.95, []),
        ("SM_RD_Pickaxe",) + wall(-1.1, 0.2) + (26.0, 1.0, []), ("SM_RD_Shovel",) + wall(-0.55, 0.2) + (26.0, 1.0, []),
        ("SM_RD_LanternPost", -3.1, 4.8, 4.0, 1.0, []), ("SM_RD_LanternPost", 8.2, 31.0, 200.0, 0.9, []),
        ("SM_RD_Crate_A", 7.9, 37.6, -15.0, 1.0, []), ("SM_RD_Barrel", 0.3, 38.4, 0.0, 1.0, []), ("SM_RD_Crate_B", 0.9, 37.3, 50.0, 1.0, []),
        ("SM_RD_Planks", 8.6, 35.0, 80.0, 1.0, []),
    ]
    # the fence in the foreground: bays from post to post along a line, an end post
    line = [(-5.6, 2.5), (-3.85, 2.75), (-2.15, 3.0), (-0.95, 3.35)]
    for (a, b) in zip(line[:-1], line[1:]):
        yaw = math.degrees(math.atan2(b[1] - a[1], b[0] - a[0]))
        sc = math.hypot(b[0] - a[0], b[1] - a[1]) / 2.4
        P.append(("SM_RD_Fence_A", a[0], a[1], yaw, sc, []))
    P.append(("SM_RD_Fence_B", line[-1][0], line[-1][1], 16.0, 1.0, []))
    return [dict(mesh=p[0], pos=[round(p[1], 3), round(p[2], 3), round(height_at(L, p[1], p[2]), 3)], yaw=p[3], scale=p[4], tags=p[5]) for p in P]


HERO = [  # the foreground's own dressing (kind, x, y, yaw, scale): what the eye-level view is composed with. (From 1.62 m
    # up with this lens the ground is seen from 4 m on, and 0.77 m to a side per metre of distance: nearer things show their tops.)
    ("SM_RD_CutBlock_D", 2.95, 5.7, 28.0, 1.0), ("SM_RD_CutBlock_A", -0.55, 6.1, 12.0, 0.95), ("SM_RD_Rubble_B", 1.9, 6.4, 40.0, 0.7), ("SM_RD_Rubble_A", 0.3, 7.4, 0.0, 0.6),
    ("SM_RD_Cobble_B", 1.0, 5.0, 30.0, 1.1), ("SM_RD_Cobble_A", 1.8, 5.6, 80.0, 1.0), ("SM_RD_Rubble_E", -2.6, 8.4, 60.0, 0.9), ("SM_RD_CutBlock_C", -5.2, 9.9, 20.0, 1.0),
    ("SM_RD_Fern_A", 2.75, 3.6, 10.0, 1.35), ("SM_RD_Fern_B", 3.35, 4.6, 120.0, 1.3), ("SM_RD_Fern_A", 2.3, 2.8, 200.0, 1.25), ("SM_RD_Fern_A", 3.9, 5.6, 50.0, 1.3),
    ("SM_RD_Fern_A", -2.7, 4.3, 0.0, 1.4), ("SM_RD_Fern_B", -2.9, 5.7, 30.0, 1.3), ("SM_RD_Fern_A", -1.6, 2.5, 70.0, 1.2), ("SM_RD_Fern_B", -3.6, 6.6, 20.0, 1.2),
    ("SM_RD_Bluebell_B", 2.75, 4.0, 0.0, 1.2), ("SM_RD_Bluebell_B", 2.3, 3.2, 60.0, 1.2), ("SM_RD_Bluebell_A", 3.5, 5.0, 20.0, 1.1), ("SM_RD_Bluebell_B", 3.1, 3.6, 100.0, 1.1),
    ("SM_RD_Bluebell_B", -1.25, 3.9, 0.0, 1.1), ("SM_RD_Bluebell_A", -1.45, 4.4, 40.0, 1.0), ("SM_RD_Bluebell_B", -1.05, 3.2, 80.0, 1.1), ("SM_RD_Bluebell_B", -2.3, 5.0, 30.0, 1.0),
    ("SM_RD_Poppy_B", -0.8, 5.3, 0.0, 1.1), ("SM_RD_Poppy_A", -1.1, 5.8, 50.0, 1.0), ("SM_RD_Poppy_A", -0.6, 5.0, 100.0, 0.9),
    ("SM_RD_WhiteFlower_B", -1.3, 3.4, 0.0, 1.15), ("SM_RD_WhiteFlower_A", -2.4, 3.7, 30.0, 1.15), ("SM_RD_WhiteFlower_B", -1.5, 4.9, 70.0, 1.0),
    ("SM_RD_TallGrass_A", -2.5, 3.3, 0.0, 1.2), ("SM_RD_TallGrass_B", -1.65, 3.7, 40.0, 1.1), ("SM_RD_TallGrass_A", 3.0, 3.8, 0.0, 1.2), ("SM_RD_TallGrass_B", 2.5, 2.8, 90.0, 1.15),
    ("SM_RD_Grass_A", -1.2, 4.6, 0.0, 1.1), ("SM_RD_Grass_B", 2.6, 4.7, 0.0, 1.1), ("SM_RD_Grass_A", 3.3, 5.3, 40.0, 1.0), ("SM_RD_Grass_C", -2.0, 5.5, 0.0, 1.1),
]


def build(preview=False, meshes=True):
    t0 = time.time()
    rng = np.random.default_rng(SEED)
    os.makedirs(OUT, exist_ok=True)
    L = carve_mouth(land())
    win = (slice(PI, PI + PN), slice(PJ, PJ + PN))
    H = L["H"][win]
    floor = L["floor"][win]
    # ---- the land read, the ground's layers
    F = D.analyse(H, CELL, sun=(math.sin(math.radians(SUN_NOON[0])), math.cos(math.radians(SUN_NOON[0])), SUN_NOON[1]))
    FM = {k: D.up(v, MF, 1 if v.dtype != bool else 0) for k, v in F.items()}
    MX, MY = D.grid_xy((PN * MF, PN * MF), CELL / MF, PX0, PY0)
    plist = props(L)
    yards = [(-4.6, 22.5, 5.5), (-5.0, 14.5, 5.0), (5.0, 11.0, 5.0), (4.6, 20.4, 3.0), (PORTAL_X, L["portal_y"] - 2.0, 5.5), (8.5, 33.0, 4.0)]
    track_w = 1.45 + (TRACK_W - 1.45) * smooth(5.0, 13.0, MY)       # (narrower where it leaves the quarry: the foreground's plants stand at its edge)
    layers = D.ground_layers(FM, D.up(floor.astype(float), MF, 0), track_distance(MX, MY), track_w, CELL / MF, PX0, PY0, SEED, yards)
    # (the mine's threshold and the shed's door: cobbles; the tunnel's floor: bare earth)
    th = np.exp(-(((MX - PORTAL_X) / 2.4) ** 2 + ((MY - (L["portal_y"] - 1.6)) / 1.8) ** 2))
    layers["cobble"] = np.clip(np.maximum(layers["cobble"], th * 1.1 * (0.6 + 0.6 * K.value_noise(MX, MY, 1.5, 77))), 0, 1)
    layers["grass"] = np.clip(1.0 - np.maximum.reduce([layers["dirt"], layers["path"], layers["gravel"] * 0.9, layers["cobble"]]), 0, 1)
    # ---- the quarry's facing (on the land as it was before the mouth was cut, so the face over the tunnel is dressed)
    zone = (L["dwq"] > -1.5) & (L["dwq"] < 17.0)
    Hface = np.where(L["slot"], L["Horig"], L["H"])
    runs = wall_runs(Hface[win], PX0, PY0, CELL, zone[win]) + wall_runs(L["H"][win], PX0, PY0, CELL, L["slot"][win] | ndi.binary_dilation(L["slot"][win]))
    slot_x = (BX0 + L["slot_j"][0] * CELL, BX0 + L["slot_j"][1] * CELL)

    def shelter_at(x, y):
        j = int(np.clip((x - PX0) / CELL, 0, PN - 1))
        i = int(np.clip((y - PY0) / CELL, 0, PN - 1))
        return float(max(F["shelter"][i, j], 0.7 * F["shade"][i, j]))

    def skip(c):                                                # nothing across the tunnel's mouth, nothing deep inside it
        inside_x = slot_x[0] + 0.3 < c[0] < slot_x[1] - 0.3
        return inside_x and c[1] > L["portal_y"] - 0.6 and c[1] < L["portal_y"] + 7.0 and c[2] < 3.2

    # (the same face can be found twice, in the land before and after the mouth was cut: once is enough)
    seen, uniq = set(), []
    for r in runs:
        key = tuple(np.round(np.concatenate([r[0], r[2], [r[3], r[4], r[5]]]), 2))
        if key not in seen:
            seen.add(key)
            uniq.append(r)
    face_mesh, nblocks = facing(uniq, np.random.default_rng(SEED + 1), shelter_at, skip)
    # the tunnel's roof: rock over the slot, from above the lagging up to the ledges (dressing: a unit under it is on open ground to the grid)
    i0, i1 = L["slot_i"]
    row = i0
    while row < i1:
        ho = float(L["Horig"][row, L["slot_j"][0]:L["slot_j"][1]].max())
        e = row
        while e + 1 < i1 and float(L["Horig"][e + 1, L["slot_j"][0]:L["slot_j"][1]].max()) == ho:
            e += 1
        if ho >= 3.4:
            y0_, y1_ = BY0 + row * CELL, BY0 + (e + 1) * CELL
            face_mesh.box(((slot_x[0] + slot_x[1]) * 0.5, (y0_ + y1_) * 0.5, (3.25 + ho) * 0.5), (slot_x[1] - slot_x[0], y1_ - y0_, ho - 3.25), "quarry_back", top="ground",
                          ground=1.0, edges=False)
        row = e + 1
    # ---- trees, then the dressing by rule and the foreground's own
    trees = place_trees(L, np.random.default_rng(SEED + 2))
    tree_d = np.full(H.shape, 99.0)
    PXg, PYg = L["X"][win], L["Y"][win]
    for (tx, ty, tv, ts, tyaw) in trees:
        tree_d = np.minimum(tree_d, np.hypot(PXg - tx, PYg - ty))
    keep = [(p["pos"][0], p["pos"][1], {"SM_RD_Shed": 3.6, "SM_RD_Crane": 2.6, "SM_RD_Cart": 1.5, "SM_RD_MinePortal": 2.4, "SM_RD_Planks": 1.6}.get(p["mesh"], 0.75)) for p in plist]
    keep += [(tx, ty, 1.3 * ts) for (tx, ty, tv, ts, tyaw) in trees]
    keep += [(h[1], h[2], 0.45) for h in HERO]
    keep.append((CAMERA["pos"][0], CAMERA["pos"][1], 1.3))
    is_ledge = L["bench"][win] > 0
    things = D.scatter(H, CELL, PX0, PY0, F, layers, MF, SEED + 3, keep_out=keep, is_ledge=is_ledge, tree_d=tree_d)
    for (k, x, y, yaw, sc) in HERO:
        things.append((k, x, y, height_at(L, x, y) - (0.03 if "Block" in k or "Rubble" in k else 0.02), yaw, sc, (1.0, 1.0, 1.0)))
    # vines over the benches' edges, where grass tops the face
    vr = np.random.default_rng(SEED + 4)
    nv = 0
    for (start, along, n, Lr, lo, hi) in uniq:
        if hi - lo < 1.4:
            continue
        s = vr.uniform(0.3, 1.5)
        while s < Lr - 0.3:
            if vr.random() < 0.3:
                p = start + along * s + n * 0.34
                yaw = math.degrees(math.atan2(n[0], -n[1]))        # the card's -Y on the face's outward side
                things.append(("SM_RD_Vine_%s" % "AB"[int(vr.integers(0, 2))], p[0], p[1], hi + 0.06, yaw, float(vr.uniform(0.8, 1.3)), (0.95, 1.0, 0.95)))
                nv += 1
            s += vr.uniform(0.8, 2.0)
    # ---- the decoration rules (the owner, 7 Dec 2026):
    #   on walkable ground a thing with no collision is under 15 cm; a taller one (rubble, a cut block, a bush) gets a
    #   blocker box, so the path grid leaves its cell out and no unit stands in it
    #   pebbles are not drawn beyond 60 m, ferns and flowers beyond 170 m; so that nobody sees them go, what they cover is
    #   in the ground itself: gravel where pebbles lie, dark flecks of green where ferns and flowers stand (MaskB's alpha)
    TALL = ("Rubble", "CutBlock", "Bush")
    col = Mesh("SM_LookMine_Decor_Col")
    cover = np.zeros(layers["moss"].shape)
    res = CELL / MF
    for (k, x, y, z, yaw, sc, tint) in things:
        j, i = int((x - PX0) / res), int((y - PY0) / res)
        if not (1 <= i < cover.shape[0] - 1 and 1 <= j < cover.shape[1] - 1):
            continue
        if "Pebble" in k:
            layers["gravel"][i - 1:i + 2, j - 1:j + 2] = np.maximum(layers["gravel"][i - 1:i + 2, j - 1:j + 2], 0.42)
        elif any(t in k for t in ("Fern", "Bluebell", "Poppy", "WhiteFlower")):
            cover[i - 1:i + 2, j - 1:j + 2] += 0.3
            cover[i, j] += 0.3
        if any(t in k for t in TALL):
            lo, hi = A.get(k).bounds()
            if (hi[2] - 0.0) * sc > 0.15:
                w = max(0.3, min(hi[0] - lo[0], hi[1] - lo[1]) * sc * 0.85)
                col.box((x, y, z + 0.6), (w, w, 1.2), "col", R=rot_z(yaw), edges=False, ground=1.0)
    layers["cover"] = np.clip(cover, 0, 1)
    layers["grass"] = np.clip(1.0 - np.maximum.reduce([layers["dirt"], layers["path"], layers["gravel"] * 0.9, layers["cobble"]]), 0, 1)
    to8 = lambda a: np.clip(np.round(a * 255.0), 0, 255).astype(np.uint8)
    maskA = np.dstack([to8(layers[k]) for k in ("dirt", "path", "gravel", "cobble")])
    maskB = np.dstack([to8(layers["moss"]), to8(layers["lush"]), to8(layers["shade"]), to8(layers["cover"])])
    Image.fromarray(maskA[::-1], "RGBA").save(os.path.join(OUT, "T_LookMine_MaskA.png"))
    Image.fromarray(maskB[::-1], "RGBA").save(os.path.join(OUT, "T_LookMine_MaskB.png"))
    # ---- bake: ground, facing, and the dressing in groups that are culled alike, by chunk
    chunks = dict(ground=[], facing=[], scatter=[], pebbles=[], flowers=[], plants=[], ferns=[], backdrop=[], blockers=[])
    counts = {}
    stats = dict(blocks=nblocks, vines=nv)
    far_trees = []
    built = []
    if meshes:
        lip = np.clip(layers["grass"][1::2, 1::2] * 1.2, 0, 1)
        back = (zone[win] | L["slot"][win] | ndi.binary_dilation(L["slot"][win], iterations=2)) & True
        for ci in range(PN // CHUNK):
            for cj in range(PN // CHUNK):
                sl = (slice(ci * CHUNK, (ci + 1) * CHUNK), slice(cj * CHUNK, (cj + 1) * CHUNK))
                # (a chunk is meshed with a ring of its neighbours' columns so the seams between chunks get no walls)
                a0, a1, b0, b1 = max(0, ci * CHUNK - 1), min(PN, (ci + 1) * CHUNK + 1), max(0, cj * CHUNK - 1), min(PN, (cj + 1) * CHUNK + 1)
                ghost = np.ones((a1 - a0, b1 - b0), bool)
                ghost[ci * CHUNK - a0:(ci + 1) * CHUNK - a0, cj * CHUNK - b0:(cj + 1) * CHUNK - b0] = False
                gm = terrain("SM_LookMine_Ground_%d_%d" % (ci, cj), H[a0:a1, b0:b1], PX0 + b0 * CELL, PY0 + a0 * CELL, CELL, lip[a0:a1, b0:b1], back[a0:a1, b0:b1], ghost=ghost)
                gm.export(OUT, collision="complex")
                chunks["ground"].append(gm.name)
                built.append(gm)
        # facing and things by chunk
        def chunk_of(x, y):
            return (int(np.clip((y - PY0) / (CHUNK * CELL), 0, PN // CHUNK - 1)), int(np.clip((x - PX0) / (CHUNK * CELL), 0, PN // CHUNK - 1)))

        fm = {}
        for slot, quads in face_mesh.q.items():
            for qd in quads:
                c = qd[0].mean(axis=0)
                key = chunk_of(c[0], c[1])
                fm.setdefault(key, Mesh("SM_LookMine_Facing_%d_%d" % key)).q.setdefault(slot, []).append(qd)
        for key in sorted(fm):
            fm[key].export(OUT)
            chunks["facing"].append(fm[key].name)
            built.append(fm[key])
        # (group, the chunk's side in metres): stone, bushes and grass are always drawn; pebbles in small chunks (60 m);
        # flowers (voxels) and ferns (cards) in the 56 m chunks (170 m)
        def group_of(k):
            if "Pebble" in k:
                return "pebbles", 28.0
            if any(t in k for t in ("Bluebell", "Poppy", "WhiteFlower")):
                return "flowers", 56.0
            if "Fern" in k:
                return "ferns", 56.0
            return ("plants" if "plants" in A.get(k).q else "scatter"), 56.0

        groups = {}
        for (k, x, y, z, yaw, sc, tint) in things:
            kind = k[6:-2] if k[-2] == "_" else k[6:]
            counts[kind] = counts.get(kind, 0) + 1
            g, side = group_of(k)
            key = (g, int((y - PY0) // side), int((x - PX0) // side))
            dst = groups.setdefault(key, Mesh("SM_LookMine_%s_%d_%d" % ((g.capitalize(),) + key[1:])))
            dst.add(A.get(k), (x, y, z), yaw, sc, tint)
        for key in sorted(groups):
            groups[key].export(OUT)
            chunks[key[0]].append(groups[key].name)
            built.append(groups[key])
        if col.count():
            col.export(OUT)
            chunks["blockers"].append(col.name)
            stats["decor_blockers"] = col.count() // 6
        # ---- the ring round the map: 2 m columns, far oaks baked in
        f = 4
        Hb = q(L["H"].reshape(BN // f, f, BN // f, f).mean(axis=(1, 3)), 0.5)
        hole = np.zeros(Hb.shape, bool)
        hole[PI // f:(PI + PN) // f, PJ // f:(PJ + PN) // f] = True
        ring = terrain("SM_LookMine_Ring", Hb, BX0, BY0, CELL * f, np.ones(Hb.shape), np.zeros(Hb.shape, bool), hole, skirt=4.0)
        # the ring's woods: the game's trees again, their far meshes (SM_Tree2_*_L2), placed by the editor's builder
        tr = np.random.default_rng(SEED + 9)
        pts = []
        for _ in range(5000):
            x, y = tr.uniform(BX0 + 4, BX0 + BN * CELL - 4), tr.uniform(BY0 + 4, BY0 + BN * CELL - 4)
            if PX0 - 2 < x < PX0 + PN * CELL + 2 and PY0 - 2 < y < PY0 + PN * CELL + 2:
                continue
            if any((x - a) ** 2 + (y - b) ** 2 < 64.0 for (a, b) in pts):
                continue
            pts.append((x, y))
            kind = 1 if tr.random() < 0.25 else 0
            far_trees.append(dict(mesh="SM_Tree2_%s" % "DC"[kind], far=True, pos=[round(x, 2), round(y, 2), round(float(Hb[int((y - BY0) / (CELL * f)), int((x - BX0) / (CELL * f))]) - 0.1, 2)],
                                  scale=round(float(tr.uniform(0.9, 1.2) if kind else tr.uniform(1.1, 1.6)), 3), yaw=round(float(tr.uniform(0, 360)), 1)))
        stats["far_trees"] = len(far_trees)
        # beyond the ring: one plain of grass out to 1.6 km, a little under the ring's rim, so the far overview (300 m and
        # more) looks at land, not at the world's end. A test map's stand-in for a map's far lands: no woods on it.
        zf = float(np.percentile(np.concatenate([Hb[0], Hb[-1], Hb[:, 0], Hb[:, -1]]), 20)) - 0.6
        E = 1600.0
        x0, x1, y0, y1 = BX0 + 1.0, BX0 + BN * CELL - 1.0, BY0 + 1.0, BY0 + BN * CELL - 1.0        # (a frame round the ring: four pieces, none over the map)
        for (ax, ay, bx, by) in ((-E, 30.0 - E, E, y0), (-E, y1, E, 30.0 + E), (-E, y0, x0, y1), (x1, y0, E, y1)):
            ring.quad("ground", [[ax, ay, zf], [bx, ay, zf], [bx, by, zf], [ax, by, zf]], np.array([[ax, ay], [bx, ay], [bx, by], [ax, by]]) * K.UVS,
                      None, (1000.0, 1000.0), (1, 1, 1, 0), (0, 0, 1))
        ring.export(OUT)
        chunks["backdrop"].append(ring.name)
        built.append(ring)
    # ---- the layout
    cam = dict(CAMERA)
    cam["pos"] = [CAMERA["pos"][0], CAMERA["pos"][1], height_at(L, *CAMERA["pos"]) + CAMERA["eye"]]
    layout = dict(
        name="LookMine", camera=cam, sun=dict(noon=SUN_NOON, golden=SUN_GOLD),
        spawn=dict(pos=[0.5, -5.0, height_at(L, 0.5, -5.0)], yaw=90.0),
        mask=dict(x0=PX0, y0=PY0, size=PN * CELL), half=PN * CELL * 0.5, centre=[PX0 + PN * CELL * 0.5, PY0 + PN * CELL * 0.5],
        chunks=chunks, props=plist, sky=sky_plan(),
        trees=[dict(mesh="SM_Tree2_%s" % "DCB"[tv], v="ABC"[tv], pos=[round(tx, 2), round(ty, 2), round(height_at(L, tx, ty) - 0.12, 2)], scale=round(ts, 3), yaw=round(tyaw, 1))
               for (tx, ty, tv, ts, tyaw) in trees] + far_trees,
        portal=dict(pos=[PORTAL_X, L["portal_y"] - 0.25, 0.0]), counts=counts, stats=stats)
    with open(os.path.join(K.OUT, "lookmine.json"), "w") as fjs:
        json.dump(layout, fjs, indent=1)
    nq = sum(m.count() for m in built)
    print("lookmine plan: %d facing blocks, %d things %s, %d trees, %d vines; %d quads in %d baked meshes; %.0f s" % (
        nblocks, len(things), dict(sorted(counts.items())), len(trees), nv, nq, len(built), time.time() - t0))
    print("walk: the floor %d cells level within 12.5 cm; the mouth at y = %.1f" % (int((floor & (H <= 0.125)).sum()), L["portal_y"]))
    if preview:
        previews(L, layout, built, layers)
    return L, layout, built


def previews(L, layout, built, layers):
    import rdpreview as RP
    scene = list(built)
    for p in layout["props"]:
        m = Mesh("p")
        m.add(A.get(p["mesh"]), p["pos"], p["yaw"], p["scale"])
        scene.append(m)
    for t in layout["trees"]:
        if t.get("far"):
            continue
        for part in ("Trunk", "Leaves"):                        # (the preview stands rdassets' oaks in for the game's trees)
            m = Mesh("t")
            m.add(A.get("SM_RD_Oak_%s_%s" % (t["v"], part)), t["pos"], t["yaw"], t["scale"])
            scene.append(m)
    ground = dict(x0=PX0, y0=PY0, res=CELL / MF, A=np.dstack([layers[k] for k in ("dirt", "path", "gravel", "cobble")]),
                  B=np.dstack([layers["moss"], layers["lush"], layers["shade"], layers["cover"]]))
    sun = (math.sin(math.radians(SUN_GOLD[0])) * 0.9, math.cos(math.radians(SUN_GOLD[0])) * 0.9, 0.45)
    c = layout["camera"]
    yaw, pitch = math.radians(c["yaw"]), math.radians(c["pitch"])
    tgt = np.array(c["pos"]) + np.array([math.sin(yaw) * math.cos(pitch), math.cos(yaw) * math.cos(pitch), math.sin(pitch)]) * 10.0
    prev = os.path.join(K.OUT, "Previews")
    t0 = time.time()
    RP.render(scene, RP.camera(c["pos"], tgt, c["fov"], (1254, 706)), os.path.join(prev, "lookmine_hero.png"), sun=sun, ground=ground)
    print("preview: hero %.0f s" % (time.time() - t0))
    t0 = time.time()
    RP.render(scene, RP.camera((-10.0, -42.0, 62.0), (0.0, 22.0, 2.0), 40.0, (1254, 706)), os.path.join(prev, "lookmine_rts.png"), sun=sun, ground=ground)
    print("preview: overview %.0f s" % (time.time() - t0))


if __name__ == "__main__":
    build("--preview" in sys.argv, "--no-meshes" not in sys.argv)
