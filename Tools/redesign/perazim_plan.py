#!/usr/bin/env python3
"""The plan of Baal-Perazim (/Game/Maps/L_Perazim, map key perazim): a mountain island after the owner's marked concept
picture (References/Redesign/perazim_concept.png): twin snow peaks with a gorge between them and the long bridge
across it, the great fall, the river winding south-west to the sea, a big north meadow and a bigger south plain, the
cherry-blossom peninsula, a pier at the south. Docs/UE59/PERAZIM.md.

    Tools/.venv/Scripts/python.exe Tools/redesign/perazim_plan.py [--walk] [--region peaks|coast] [--tag <name>]

    --walk          the walk check and the previews (SourceArt/Redesign/Perazim/Previews/perazim_plan.png from above,
                    dead ground red; perazim_oblique.png as the concept is seen)
    --region <r>    the previews of one region only, written as perazim_plan_<r>.png / perazim_oblique_<r>.png (a
                    region agent's own files: the other's and the lead's are not touched)

This file is the LEAD's: it puts the two regions together (perazim_peaks.py north of the seam, perazim_coast.py south
of it and the whole outline; what they share: perazim_shared.py) and does what is the same everywhere: the sea cliffs'
envelope, rock in beds, the mines' cuts, the water and its beds (the wading contract), the bridges, the quays, the
tracks, slabs, the walk check.
"""
import math
import os
import sys
import time

import numpy as np
from scipy import ndimage, sparse
from scipy.sparse import csgraph
from scipy.spatial import cKDTree

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import perazim_shared as S  # noqa: E402
import perazim_peaks as PK  # noqa: E402
import perazim_coast as CO  # noqa: E402
from perazim_shared import smooth, gauss, slabs, noise, fbm, chaikin, mine_frame, resample, frame, box1, hash01, lobe, HP, VP  # noqa: E402,F401

ROOT, SRC, OUT, RD_OUT, NAME, KEY = S.ROOT, S.SRC, S.OUT, S.RD_OUT, S.NAME, S.KEY
HALF, CELL, N, CHUNK, SLAB, SEA, SUN = S.HALF, S.CELL, S.N, S.CHUNK, S.SLAB, S.SEA, S.SUN
WADE_BED, POOL_BED, WADE_MAX, DEEP_MIN = HP.WADE_BED, HP.POOL_BED, HP.WADE_MAX, HP.DEEP_MIN
BEACH_RUN, BEACH_TOP, SEA_SHELF, SHORE_BED = HP.BEACH_RUN, HP.BEACH_TOP, HP.SEA_SHELF, HP.SHORE_BED
DS = 0.5
CURL_TILE, CURL_AMOUNT = 90.0, 5.0
BANK_ANGLE, SHOULDER_MIN, SHOULDER_MAX = 34.0, 3.0, 8.0
SCOUR, BAR = 0.5, 0.75
PATH_WIDTH = 3.0
BRIDGE_ROAD = 4.5
SHOULDER = 0.6
DOCK_Z = HP.DOCK_Z
PORT_BASIN = HP.PORT_BASIN
ROCK_SLOPE = (0.62, 0.9)                           # the land steeper than this (m a metre) is rock and stands in beds
LONG_W = 4.4                                       # the long bridge's deck (m wide), a plank bridge's
PLANK_W = 3.6
# ---- THE WADING OF THIS MAP (11 Dec 2026, the owner: "I'd love for the beach to be able to go a little bit deeper in
# water"). The game's units wade to 85 cm (vl.Wade.Depth) and Highcliff's shore bed (highcliff_plan.SHORE_BED) reaches
# 75 cm 4 m from the waterline. Here: FVLMap::WadeDepth 110 cm (VLMaps.cpp, this map's row), and the sea's bed shelves a
# quarter slab every metre and a half to 1 m, 11.5 m out (it was 4 m), then goes on down to deep water as before. The
# rivers' beds are waded everywhere: 25 to 75 cm, a pool under a low fall 1 m (PZ_WADE; no deep pool, so no water wall,
# but at the foot of the two great falls), their mouths as well.
PZ_WADE = 1.0
SHORE_BED = (0.125, 0.125, 0.25, 0.25, 0.25, 0.375, 0.375, 0.375, 0.5, 0.5, 0.5, 0.625, 0.625, 0.625, 0.75, 0.75, 0.75, 0.875, 0.875, 0.875, 1.0, 1.0, 1.0, 1.125, 1.25)
# a river's bank (the owner, 11 Dec: "all streams that are not the ocean should not have walls around them"): the land
# comes down to the water's edge over BANK_RUN times its height over the water, BANK_MIN .. BANK_MAX m: about 1 in 3
BANK_RUN, BANK_MIN, BANK_MAX = 4.5, 4.0, 18.0
# a mine's pit (the owner, 11 Dec: the mines "sink into the ground", as Lanternwick Falls' quarries): a lobed round floor
# PIT_R across before the portal, perazim_shared's `sink` under the land, stone benches PIT_BENCH wide up to it, and an
# eased hollow way up out of it at PIT_GRADE (grass sides laid back at PIT_SIDE): no stair, no ramp with walls
PIT_R, PIT_BENCH, PIT_OUT, PIT_GRADE, PIT_WAY, PIT_SIDE = 11.5, 3.0, 9.5, 0.16, 5.5, 0.3


def shore_depth(dshore):
    col = np.clip(np.ceil(dshore / 0.5 - 1e-6).astype(int), 1, len(SHORE_BED))
    return np.array(SHORE_BED)[col - 1]


mir = None                                         # (no mirror: this map is not symmetric)

# ---- player two's harbour (phase 3, the lead): the concept's ZIG-ZAG TIMBER PIER, walked over the water to the dock.
#   root   a landing on the headland's east shore (ground at DOCK_Z, the harbour house on it);
#   pier   three legs over the sea (SM_RD_ZigPier, pzassets.py: its plank deck is what a unit walks on, as a bridge's);
#   quay   at the pier's end a timber wharf WHARF_B deep and as long as any quay (ground at DOCK_Z under SM_RD_Wharf's
#          planks and piles): the game's harbour is that ground and SM_Dock on its sea edge, so ships dock and unload
#          as on Highcliff, and Tools/ue/dress_harbours.py lays its finger piers and slips on it as on any quay.
# The frame is highcliff_plan.port's (a along the wharf, b out to sea); only the depth and what stands where differ.
WHARF_B = 7.0
PIER_W = 4.4                                       # the pier's deck (m wide)
PIER1 = dict(root=(28.0, -284.0, 44.0, -262.0), origin=(72.0, -300.0), yaw=90.0, flip=1.0, house=(36.0, -269.0),
             pts=[(43.4, -279.0), (58.0, -287.0), (53.0, -302.0), (72.6, -311.0)])


def port_pier(team, d):
    origin, yaw, flip = d["origin"], d["yaw"], d["flip"]

    def at(a, b):
        dx, dy = HP.rot(flip * a, -b, yaw)
        return (round(origin[0] + dx, 3), round(origin[1] + dy, 3))

    def rect(a0, b0, a1, b1):
        p, q = at(a0, b0), at(a1, b1)
        return (min(p[0], q[0]), min(p[1], q[1]), max(p[0], q[0]), max(p[1], q[1]))

    turn = 180.0 if flip > 0 else 0.0
    A0, A1 = HP.PORT_A
    return dict(team=team, origin=origin, yaw=yaw, flip=flip, at=at, quay=rect(A0, 0.0, A1, WHARF_B), root=d["root"], pier=[tuple(p) for p in d["pts"]],
                basin=rect(A0 - HP.PORT_SIDE, WHARF_B, A1 + HP.PORT_SIDE, WHARF_B + HP.PORT_REACH), dock=(at(10.0, WHARF_B), yaw), middle=at(-2.0, WHARF_B * 0.5),
                things=[("SM_Port_Warehouse", d["house"][0], d["house"][1], yaw), ("SM_Port_Crane",) + at(A0 + 3.2, WHARF_B * 0.5) + (yaw + turn,)],
                ship=at(10.0 - 0.625, WHARF_B + 16.525) + (yaw + turn,))


PORTS = [HP.port(0, CO.PORT0["origin"], CO.PORT0["yaw"], CO.PORT0["flip"]), port_pier(1, PIER1)]
PADS = {}
PADS.update(PK.PADS)
PADS.update(CO.PADS)
for _pt in PORTS:
    for _k, _q in (("port%d", _pt["quay"]), ("root%d", _pt.get("root"))):
        if _q:
            PADS[_k % _pt["team"]] = ((_q[0] + _q[2]) * 0.5, (_q[1] + _q[3]) * 0.5, (_q[2] - _q[0]) * 0.5, (_q[3] - _q[1]) * 0.5, DOCK_Z, 4.0)
BASIN_TAPER = 14.0                                 # a dredged basin's depth comes up to the sea's own bed over this (m), its edge wandering: no dark rectangle
MINES = S.MINES
REACH = dict(PK.REACH)
REACH.update(CO.REACH)
PROFILE = dict(PK.PROFILE)
PROFILE.update(CO.PROFILE)
ORDER = ("gorge", "pool", "river", "arm_n", "arm_s")           # downstream; the two arms both leave the river's end
DOWN = dict(gorge=None, pool="river", river="arm_n", arm_n=None, arm_s=None)      # whose first level a reach's last may not be under (gorge: the great fall, free)


# ------------------------------------------------------------------ the water's network
def curl(x, y):
    def psi(x, y):
        return noise(x, y, CURL_TILE, 401) + 0.5 * noise(x, y, CURL_TILE * 0.5, 402)
    e = 1.0
    return (psi(x, y + e) - psi(x, y - e)) / (2 * e) * CURL_TILE * 0.5, -(psi(x + e, y) - psi(x - e, y)) / (2 * e) * CURL_TILE * 0.5


def bridge_spots():
    return {k: v for k, v in CO.BRIDGES.items()}


def network():
    R = {}
    spots = bridge_spots()
    for name in ORDER:
        d = REACH[name]
        pts = chaikin([(float(a), float(b)) for a, b in d["pts"]], 3)
        x, y, s = resample(np.array([p[0] for p in pts]), np.array([p[1] for p in pts]))
        fade = smooth(s, 0.0, 24.0) * (1.0 - smooth(s, s[-1] - 24.0, s[-1]))
        for b, (rn, (bx, by), L, dk) in spots.items():
            if rn == name:
                fade = fade * smooth(np.hypot(x - bx, y - by), 8.0, 24.0)
        if name in PK.REACH:
            fade = fade * 0.0                                            # (the gorge keeps its line)
        tx, ty, nx, ny = frame(x, y)
        fx, fy = curl(x, y)
        push = CURL_AMOUNT * fade * (fx * nx + fy * ny)
        x, y, s = resample(x + push * nx, y + push * ny)
        x, y = box1(x, 3), box1(y, 3)
        tx, ty, nx, ny = frame(x, y)
        w0 = d["w"] * (1.0 + 0.25 * (noise(s, s * 0.0, 33.0, 411 + len(name)) - 0.5) * 2.0)
        for b, (rn, (bx, by), L, dk) in spots.items():
            if rn == name:
                near = 1.0 - smooth(np.hypot(x - bx, y - by), 5.0, 16.0)
                w0 = w0 * (1 - near) + np.minimum(w0, 4.2) * near
        f = s / s[-1]
        pf = PROFILE[name]
        ref = np.minimum.accumulate(np.interp(f, [p[0] for p in pf], [p[1] for p in pf]))
        R[name] = dict(x=x, y=y, s=s, nx=nx, ny=ny, tx=tx, ty=ty, w0=w0, wl=w0, wr=w0, ref=ref, depth=d["depth"])
    falls = {}
    for name in ORDER[::-1]:
        dn = DOWN[name]
        end = None if dn is None else float(max(R[dn]["lvl"][0], R["arm_s"]["lvl"][0]) if name == "river" else R[dn]["lvl"][0])
        R[name]["lvl"], falls[name] = HP.step_bed(R[name]["ref"], DS, end=end)
        R[name]["lvl"] = np.floor(R[name]["lvl"] / SLAB + 1e-6) * SLAB
    # the great fall: from the gorge's last level to the pool's first
    great = float(R["gorge"]["lvl"][-1] - R["pool"]["lvl"][0])
    falls["pool"] = list(falls["pool"]) + [(-1, great)]
    for name, r in R.items():
        n = len(r["lvl"])
        pool = np.zeros(n)
        for (i, hgt) in falls[name]:
            L = max(2, int(0.75 * 2.0 * r["w0"][max(i, 0)] / DS))
            j = np.arange(i + 1, min(n, i + 1 + L))
            pool[j] = np.maximum(pool[j], 0.5 * min(hgt, 3.0) * (1.0 - (j - i - 1) / float(L)))
        r["pool"] = pool
        grade = box1(np.abs(np.gradient(r["lvl"], DS)), int(6.0 / DS))
        k = 1.0 / (1.0 + 2.0 * 4.0 * np.minimum(grade, 0.1))
        r["wl"], r["wr"], r["w0"] = r["wl"] * k, r["wr"] * k, r["w0"] * k
        ang = np.arctan2(r["ty"], r["tx"])
        kappa = np.gradient(np.unwrap(ang), DS)
        width = 2.0 * float(r["w0"].mean())
        kappa = box1(kappa, max(1, int(0.5 * width / DS)))
        lag = max(1, int(0.5 * width / DS))
        kl = np.concatenate([np.full(lag, kappa[0]), kappa[:-lag]]) if n > lag else kappa
        r["lean"] = np.clip(-kl * width / 0.4, -1.0, 1.0)
        r["falls"] = [f_ for f_ in falls[name] if f_[0] >= 0]
        # a cut channel or laid-back banks (a ford), by stretch; laid back at every bridge
        cut = smooth(noise(r["s"], r["s"] * 0.0, 46.0, 431 + len(name)), 1.0 - CO.CUT_SHARE - 0.06, 1.0 - CO.CUT_SHARE + 0.06)
        r["cut"] = cut if name in CO.REACH else np.zeros(n)
    names = list(R)
    cat = lambda k: np.concatenate([R[nm][k] for nm in names])
    SS = dict(x=cat("x"), y=cat("y"), nx=cat("nx"), ny=cat("ny"), lvl=cat("lvl"), wl=cat("wl"), wr=cat("wr"), lean=cat("lean"), pool=cat("pool"), cut=cat("cut"),
              depth=np.concatenate([np.full(len(R[nm]["x"]), R[nm]["depth"]) for nm in names]),
              rid=np.concatenate([np.full(len(R[nm]["x"]), k) for k, nm in enumerate(names)]))
    SS["tree"] = cKDTree(np.stack([SS["x"], SS["y"]], axis=1))
    bridges = {}
    for b, (rn, (bx, by), L, dk) in spots.items():
        r = R[rn]
        i = int(np.argmin(np.hypot(r["x"] - bx, r["y"] - by)))
        c = (float(r["x"][i]), float(r["y"][i]))
        n = (float(r["nx"][i]), float(r["ny"][i]))
        water = float(r["lvl"][i])
        a = (c[0] + n[0] * L / 2, c[1] + n[1] * L / 2)
        e = (c[0] - n[0] * L / 2, c[1] - n[1] * L / 2)
        # a: the north end (a bridge that runs more east-west: the west end)
        if (abs(n[1]) >= abs(n[0]) and a[1] < e[1]) or (abs(n[1]) < abs(n[0]) and a[0] > e[0]):
            a, e = e, a
        bridges[b] = dict(a=a, b=e, z=float(slabs(water + dk)), water=water, mesh="SM_RD_PlankBridge", width=PLANK_W, length=L)
    lb = S.LONG_BRIDGE
    i = int(np.argmin(np.hypot(R["gorge"]["x"] - (lb["a"][0] + lb["b"][0]) * 0.5, R["gorge"]["y"] - (lb["a"][1] + lb["b"][1]) * 0.5)))
    bridges["long"] = dict(a=tuple(lb["a"]), b=tuple(lb["b"]), z=lb["z"], water=float(R["gorge"]["lvl"][i]), mesh="SM_RD_LongBridge", width=LONG_W,
                           length=math.hypot(lb["b"][0] - lb["a"][0], lb["b"][1] - lb["a"][1]))
    return dict(R=R, S=SS, bridges=bridges, names=names, great=dict(top=float(R["gorge"]["lvl"][-1]), foot=float(R["pool"]["lvl"][0]),
                                                                   lip=(float(R["gorge"]["x"][-1]), float(R["gorge"]["y"][-1]))))


def river_field(NET, X, Y, reach=70.0):
    SS = NET["S"]
    d, i = SS["tree"].query(np.stack([X.ravel(), Y.ravel()], axis=1), distance_upper_bound=reach, workers=-1)
    far_ = ~np.isfinite(d)
    i = np.where(far_, 0, i)
    d = np.where(far_, 1e3, d).reshape(X.shape)
    i = i.reshape(X.shape)
    side = np.sign((X - SS["x"][i]) * SS["nx"][i] + (Y - SS["y"][i]) * SS["ny"][i])
    side = np.where(side == 0, 1.0, side)
    W = np.where(side > 0, SS["wl"][i], SS["wr"][i])
    return dict(D=d, lvl=SS["lvl"][i], W=W, side=side, lean=SS["lean"][i], pool=SS["pool"][i], depth=SS["depth"][i], cut=SS["cut"][i], rid=SS["rid"][i])


def path_line(pts, hgt, pins):
    """A worn track: its line a point every DS, at the ground's own height smoothed along it (a track is painted on the
    land, it does not grade it); pinned to a bridge's deck at its end."""
    q = chaikin([(float(a), float(b)) for a, b in pts], 2)
    x, y, s = resample(np.array([p[0] for p in q]), np.array([p[1] for p in q]))
    j = np.clip(((y + HALF) / CELL).astype(int), 0, N - 1)
    i = np.clip(((x + HALF) / CELL).astype(int), 0, N - 1)
    z = box1(hgt[j, i], int(3.0 / DS))
    for k in (0, len(x) - 1):
        for (px, py, pz) in pins:
            if math.hypot(x[k] - px, y[k] - py) < 3.0:
                n = int(8.0 / DS)
                w = np.linspace(1.0, 0.0, n) if k == 0 else np.linspace(0.0, 1.0, n)
                sl = slice(0, n) if k == 0 else slice(len(z) - n, len(z))
                if len(z) > n:
                    z[sl] = z[sl] * (1.0 - w) + pz * w
    return x, y, z


# ------------------------------------------------------------------ the playable ground
def playable():
    t0 = time.time()
    xs, X, Y = S.grid()
    G = dict(xs=xs, X=X, Y=Y)
    G["datum"] = dat = S.datum(Y)
    G["seam"] = seam = S.seam_side(X, Y)
    wp, wc = S.region_w(X, Y)
    sds = CO.sea_sdf(G)
    # (the harbours' quays are built out over the waterline: land within them)
    quay = np.zeros(X.shape, bool)
    wharf = np.zeros(X.shape, bool)
    basin = np.zeros(X.shape)
    for pt in PORTS:
        q = pt.get("root") or pt["quay"]                 # (what is built out from the shore: a quay, or a pier's landing)
        inq = S.in_rect(X, Y, q)
        sds = np.where(inq, np.maximum(sds, 0.75 + np.minimum.reduce([X - q[0], q[2] - X, Y - q[1], q[3] - Y])), sds)
        quay |= inq
        # the dredged basin: full depth before the quay's wall and to its ends (the slips at the quay's ends keep their
        # depth), coming up to the sea's own bed over BASIN_TAPER beyond them and beyond its far side, the edge wandering
        bq, qq = pt["basin"], pt["quay"]
        alongx = (qq[2] - qq[0]) > (qq[3] - qq[1])        # (the quay runs east-west: the basin's ends are its west and east sides)
        ends = np.minimum(X - bq[0], bq[2] - X) if alongx else np.minimum(Y - bq[1], bq[3] - Y)
        far = np.maximum.reduce([bq[0] - X, X - bq[2], bq[1] - Y, Y - bq[3]])
        wob = 10.0 * (noise(X, Y, 16.0, 951) - 0.5)
        basin = np.maximum(basin, smooth(ends + BASIN_TAPER + wob, 0.0, BASIN_TAPER) * np.where(far > 0.0, 1.0 - smooth(far + wob, 0.0, BASIN_TAPER), 1.0))
    G["sds"] = sds
    NET = network()
    B = NET["bridges"]
    RF = river_field(NET, X, Y)
    D, LV, W = RF["D"], RF["lvl"], RF["W"]
    # ---- the two regions' land over the datum, each its own side of the seam
    pk = PK.rise(G)
    rel = CO.relief(G)
    land = dat + rel * wc + pk["rise"] * wp
    print("  regions: %.0f s" % (time.time() - t0))
    # ---- the gorge: the stream's reaches of the peaks and the dry couloir above them cut the mountainside down to
    # their own floor (a floor GORGE_FLOOR either side, then walls of GORGE_WALL)
    XY = np.stack([X.ravel(), Y.ravel()], axis=1)
    gpts = [(x_, y_, z_) for (x_, y_, z_) in PK.GORGE]
    for nm in PK.REACH:
        r = NET["R"][nm]
        gpts += [(float(r["x"][k]), float(r["y"][k]), float(r["lvl"][k]) - 0.5) for k in range(0, len(r["x"]), 2)]
    q = chaikin(PK.GORGE, 2)
    cx, cy, cs = resample(np.array([p[0] for p in q]), np.array([p[1] for p in q]), 1.0)
    cz = np.interp(cs, np.linspace(0.0, cs[-1], len(q)), [p[2] for p in q])
    gx = np.concatenate([cx] + [NET["R"][nm]["x"] for nm in PK.REACH])
    gy = np.concatenate([cy] + [NET["R"][nm]["y"] for nm in PK.REACH])
    gz = np.concatenate([cz] + [NET["R"][nm]["lvl"] - 0.5 for nm in PK.REACH])
    gf = np.concatenate([np.full(len(cx), 2.5)] + [np.full(len(NET["R"][nm]["x"]), PK.GORGE_FLOOR if nm == "gorge" else PK.POOL_FLOOR) for nm in PK.REACH])
    gw = np.concatenate([np.full(len(cx), PK.COULOIR_WALL)] + [np.full(len(NET["R"][nm]["x"]), PK.GORGE_WALL) for nm in PK.REACH])
    gd, gi = cKDTree(np.stack([gx, gy], axis=1)).query(XY, distance_upper_bound=70.0, workers=-1)
    okg = np.isfinite(gd).reshape(X.shape)
    gi = np.where(np.isfinite(gd), gi, 0).reshape(X.shape)
    gd = np.where(np.isfinite(gd), gd, 1e3).reshape(X.shape)
    wall = gw[gi] * (0.8 + 0.4 * noise(X, Y, 21.0, 933))
    cut = gz[gi] + wall * np.maximum(gd - gf[gi] * (0.8 + 0.4 * noise(X, Y, 17.0, 934)), 0.0) + 1.2 * (noise(X, Y, 9.0, 935) - 0.5)
    gorge = okg & (cut < land) & (wp > 0.0)
    land = np.where(gorge, land + wp * (cut - land), land)
    held = pk["shelf"] | pk["spur"]
    # ---- the sea: cliffs' envelope, then the shore (beaches and cliffs: the coast's)
    land = np.minimum(land, 0.6 + S.CLIFF_SEA * np.maximum(sds, 0.0) + 6.0 * (noise(X, Y, 24.0, 936) - 0.3))
    G["land"] = land
    h, beach = CO.shore(G, land)
    # ---- the land comes down to a quay as a strand, no steeper than CO.STRAND
    for pt in PORTS:
        q = pt.get("root") or pt["quay"]
        dq = np.hypot(np.maximum.reduce([q[0] - X, X - q[2], 0.0 * X]), np.maximum.reduce([q[1] - Y, Y - q[3], 0.0 * Y]))
        cap = DOCK_Z + 0.05 + CO.STRAND * dq * (0.85 + 0.3 * noise(X, Y, 26.0, 937)) + 30.0 * smooth(dq, 34.0, 48.0)
        if pt.get("root"):
            # (11 Dec, the tableland: player two's landing lies at the foot of the sea cliff. No strand is cut down to
            # it: the pier's road, perazim_coast.DELLS, is its way up; sand round it only where the ground is low)
            beach = np.maximum(beach, (1.0 - smooth(dq, 14.0, 30.0)) * (h < 3.0))
            continue
        h = np.where((dq < 48.0) & (sds > 0.0) & (wp < 0.5), np.minimum(h, cap), h)
        beach = np.maximum(beach, 1.0 - smooth(dq, 14.0, 30.0))
    # (a pier's wharf stands in the sea, off the shore: land from here on, after the shore was shaped without it)
    for pt in PORTS:
        if pt.get("root"):
            q = pt["quay"]
            inq = S.in_rect(X, Y, q)
            sds = np.where(inq, np.maximum(sds, 0.75 + np.minimum.reduce([X - q[0], q[2] - X, Y - q[1], q[3] - Y])), sds)
            quay |= inq
            wharf |= inq
    G["sds"] = sds
    sea = sds < 0.0
    # ---- rock in beds wherever the land is steeper than a hillside (cliffs between the shelves, the horns, the gorge,
    # the sea cliffs); never the level ground of a shelf or a spur's walked ground
    gy_, gx_ = np.gradient(gauss(h, 1.5), CELL)
    slope0 = np.hypot(gx_, gy_)
    rock = smooth(gauss(slope0, 1.0), ROCK_SLOPE[0], ROCK_SLOPE[1]) * (~held) * (~sea) * (1.0 - beach)
    high = smooth(h, 60.0, 80.0)
    hb = S.strata(h, X, Y, rock * (1.0 - high), step=(1.5, 3.5), seed=71)
    hb = S.strata(hb, X, Y, rock * high, step=(2.5, 7.0), seed=73, wander=9.0)       # (the horns: taller beds, dipping more)
    h = hb
    G["rock"] = rock
    G["mtn_slope"] = smooth(slope0, 0.18, 0.5) * (1.0 - rock) * wp
    wild = np.maximum(pk["wild"] * wp, rock * smooth(h, 26.0, 40.0))
    dwater0 = np.minimum(D - W, sds)
    # ---- the pads
    padz = {}
    pads_w = np.zeros(X.shape)
    pads = dict(PADS)
    for bname, b in B.items():
        (ax, ay), (bx, by) = b["a"], b["b"]
        L = math.hypot(bx - ax, by - ay)
        ux, uy = (bx - ax) / L, (by - ay) / L
        pads["bridge_%s_a" % bname] = (ax - ux * 1.6, ay - uy * 1.6, 2.4, 2.4, b["z"], 3.0)
        pads["bridge_%s_b" % bname] = (bx + ux * 1.6, by + uy * 1.6, 2.4, 2.4, b["z"], 3.0)
    for name, (cx_, cy_, hx, hy, z, margin) in pads.items():
        padz[name] = z
        w = S.pad_weight(X, Y, cx_, cy_, hx, hy, margin)
        if name.startswith("bridge_"):                                   # (a landing only ever cuts or fills a little: see the bridges below)
            continue
        if name == "town1":
            # (the town's pad levels the upland; it does not fill the pier's dell beside it, whose side keeps its own shape)
            w = w * (1.0 - smooth(np.abs(h - z), 1.5, 3.0))
        h = h * (1 - w) + z * w
        pads_w = np.maximum(pads_w, w)
    pads_w = np.maximum(pads_w, pk["flat"] * 1.0)
    # ---- the mines: a portal cut into a face, the rock built up over it, a level yard, cut benches at its sides
    mine_mask = np.zeros(X.shape, bool)
    mines = {}
    for name, md in MINES.items():
        (mx, my), yaw, floor = md["pos"], md["yaw"], md["floor"]
        (ex, ey), (fx, fy) = mine_frame(mx, my, yaw)
        u, v = (X - mx) * ex + (Y - my) * ey, (X - mx) * fx + (Y - my) * fy      # v: into the hill
        over = floor + 5.0 + 2.5 * smooth(v, 0.0, 8.0) + 1.5 * (noise(X, Y, 3.0, 61) - 0.5)
        hood = (v > -0.2) & (np.abs(u) < 7.0 + 0.6 * np.maximum(v, 0.0)) & (v < 16.0)
        # (the built-up rock eases back into the land beside and behind it: no box)
        ease_ = (1.0 - smooth(np.abs(u), 5.0, 7.0 + 0.6 * np.maximum(v, 0.0))) * (1.0 - smooth(v, 10.0, 16.0))
        h = np.where(hood, np.maximum(h, h + ease_ * (slabs(over) - h)), h)
        # the PIT (11 Dec 2026): the yard is a lobed round floor `sink` under the land before the portal, stone benches
        # stepping up to the land round it; the way out an eased hollow that bends as it climbs
        sink = md["sink"]
        pcx, pcy = mx - fx * PIT_OUT, my - fy * PIT_OUT
        k_ = sorted(MINES).index(name)
        rho = np.hypot(X - pcx, Y - pcy) / lobe(np.arctan2(Y - pcy, X - pcx), 770 + k_, (0.12, 0.09, 0.06))
        nb = max(1, int(round(sink / 1.5)))
        front = v < 0.6
        pit = floor + (sink / nb) * np.ceil(np.clip((rho - PIT_R) / PIT_BENCH, 0.0, nb) - 1e-6)
        h = np.where(front & (rho < PIT_R + nb * PIT_BENCH + 0.5), np.minimum(h, pit), h)
        h = np.where(front & (rho < PIT_R) & (h < floor), floor, h)
        way = []
        for s_ in (0.0, 8.0, 16.0, 24.0, 32.0, 40.0):
            a_ = math.radians(md["way"] * (1.0 + 0.7 * s_ / 40.0))
            dx_, dy_ = -fx * math.cos(a_) + ex * math.sin(a_), -fy * math.cos(a_) + ey * math.sin(a_)
            way.append((pcx + dx_ * s_, pcy + dy_ * s_))
        dw, aw, Lw = S.line_d(X, Y, chaikin(way, 2))
        zw = floor + sink * S.ease((aw - (PIT_R - 3.5)) / (sink / PIT_GRADE))
        offw = np.maximum(dw - PIT_WAY * (0.9 + 0.3 * noise(X, Y, 9.0, 780 + k_)), 0.0)
        h = np.where(front & (dw < 30.0) & (aw < Lw - 0.5), np.minimum(h, zw + PIT_SIDE * offw), h)
        # (the way's foot is a tongue of earth that runs down onto the pit's floor: no step at the pit's rim)
        tongue = front & (aw > PIT_R - 3.5) & (aw < PIT_R + sink / PIT_GRADE) & (rho < PIT_R + nb * PIT_BENCH + 0.5)
        h = np.where(tongue, np.maximum(h, np.minimum(zw - 0.7 * offw, floor + sink)), h)
        md_way = way
        slot = (np.abs(u) < 2.0) & (v > -0.2) & (v < 6.5)
        h = np.where(slot, floor, h)
        mine_mask |= (np.abs(u) < 9.0) & (v > -6.0) & (v < 7.0)
        mines[name] = dict(pos=(mx, my), yaw=yaw, floor=floor, team=md["team"], slot=slot, region=md["region"], sink=sink, way=md_way, pit=(pcx, pcy))
    # ---- the river and the sea
    tt = np.clip(D / np.maximum(W, 1e-3), 0.0, 4.0)
    lean = RF["lean"]
    outer = (RF["side"] > 0) == (lean > 0)
    a_l = np.abs(lean)
    fsec = 1.0 - smooth(tt, 0.7, 1.0)
    sec = np.where(outer, fsec * (1.0 + SCOUR * a_l * smooth(tt / 0.6, 0.0, 1.0)), fsec * (1.0 - BAR * a_l * smooth(tt, 0.0, 1.0)))
    lip = LV + 0.25
    e = D - W
    hbk = gauss(h, 4.0)
    # (near a plank bridge the banks are laid back whatever the stretch is)
    nearb = np.zeros(X.shape)
    for bname, b in B.items():
        if bname != "long":
            nearb = np.maximum(nearb, 1.0 - smooth(np.hypot(X - (b["a"][0] + b["b"][0]) * 0.5, Y - (b["a"][1] + b["b"][1]) * 0.5), 12.0, 24.0))
    cutw = RF["cut"] * (1.0 - nearb)
    lowland = wc > 0.5
    Sh = np.clip(1.5 * np.abs(hbk - lip) / math.tan(math.radians(BANK_ANGLE)), SHOULDER_MIN, SHOULDER_MAX)
    Sh = Sh * np.where(outer, 1.0 - 0.3 * a_l, 1.0 + 0.5 * a_l)
    Sh = Sh * (1.0 - cutw) + 1.0 * cutw                                   # (a cut channel: its bank a rock face within a metre)
    # (11 Dec 2026: every reach below the great fall has open banks, about 1 in 3; the gorge's stream keeps the gorge)
    open_ = np.isin(RF["rid"], [k for k, nm in enumerate(NET["names"]) if nm != "gorge"])
    Sh = np.where(open_, np.clip(BANK_RUN * np.abs(hbk - lip), BANK_MIN, BANK_MAX) * (0.85 + 0.3 * noise(X, Y, 23.0, 939)), Sh)
    hold = np.maximum(pads_w, mine_mask * 1.0)
    h = np.where((e > 0) & (e < Sh), lip + (h - lip) * (1.0 - (1.0 - smooth(e, 0.0, Sh)) * (1.0 - 0.6 * hold)), h)
    # (the land by a river stands over its water; not by the gorge's stream, whose gorge is cut to it above: beside the
    # great fall that would lift the whole plunge basin to the lip's level)
    low_reach = np.isin(RF["rid"], [k for k, nm in enumerate(NET["names"]) if nm != "gorge"])
    h = np.where((e > 0) & (D < 40.0) & low_reach, np.maximum(h, lip + 0.25 * smooth(e, 0.0, 6.0)), h)
    barzone = (~outer) & (a_l > 0.3) & (e > 0) & (e < 1.0 + 3.0 * a_l)
    # (a pool under a low fall is a quarter slab deeper, waded; only a fall of 2 m and more has a deep plunge pool)
    riverbed = LV - 0.25 - WADE_BED * np.minimum(sec, 1.0) - np.where(RF["pool"] >= 0.99, (POOL_BED + RF["pool"]) * fsec, np.where(RF["pool"] > 0.02, 0.25 * fsec, 0.0))
    river = (D < W) & ~sea
    h = np.where(river, riverbed, h)
    h = np.where(sea, np.minimum(h, SEA - 0.5 + 0.1 * np.minimum(sds, 0.0)), h)
    h = np.where(sea, np.maximum(h, -7.0), h)
    water = np.where(river, LV, np.nan)
    water = np.where(sea, SEA, water)
    bed = ~np.isnan(water)
    dwater = ndimage.distance_transform_edt(~bed) * CELL
    # ---- the worn tracks: painted on the land (level across their 3 m), never graded
    pathd = np.full(X.shape, 1e9)
    walkway = np.zeros(X.shape, bool)
    ends = [e_ for b in B.values() for e_ in (b["a"], b["b"])]
    pins = []
    for b in B.values():
        pins += [b["a"] + (b["z"],), b["b"] + (b["z"],)]
    PL = {}
    for name, pts in list(PK.PATHS) + list(CO.paths(B)):
        px, py, pz = path_line(pts, h, pins)
        PL[name] = (px, py, pz)
        tr = cKDTree(np.stack([px, py], axis=1))
        d, i = tr.query(XY, distance_upper_bound=12.0, workers=-1)
        i = np.where(np.isfinite(d), i, 0).reshape(X.shape)
        d = np.where(np.isfinite(d), d, 1e3).reshape(X.shape)
        dend = np.min([np.hypot(px - ex_, py - ey_) for (ex_, ey_) in ends], axis=0)
        wide = PATH_WIDTH + (BRIDGE_ROAD - PATH_WIDTH) * (1.0 - smooth(dend, 9.0, 18.0))
        core = (d - wide[i] * 0.5 <= 0.0) & ~bed & ~mine_mask
        z = pz[i]
        soft = core & (np.abs(h - z) < 0.75) & (pads_w < 0.5)
        h = np.where(soft, z, h)
        walkway |= core
        pathd = np.minimum(pathd, d)
    # ---- the bridges: the deck's line clear, a landing at the deck's level at each end, the land eased to it
    for bname, b in B.items():
        (ax, ay), (bx, by) = b["a"], b["b"]
        d, _, _ = VP.polyline(X, Y, [(ax, ay, 0), (bx, by, 0)])
        h = np.where((d < b["width"] * 0.5 + 1.0) & (h > b["z"]) & ~bed, b["z"], h)
        b["d"] = d
        L_ = math.hypot(bx - ax, by - ay)
        ux, uy = (bx - ax) / L_, (by - ay) / L_
        for (ex_, ey_, sg) in ((ax, ay, -1.0), (bx, by, 1.0)):
            dl = np.hypot(X - (ex_ + ux * sg * 1.2), Y - (ey_ + uy * sg * 1.2))
            h = np.where((dl < 2.8) & ~bed, b["z"], h)
            if bname != "long":
                # (the bank comes down to a plank bridge's landing in a broad hollow, eased: no cut corridor)
                fall = 0.27 * (dl - 2.8) * (0.8 + 0.4 * noise(X, Y, 11.0, 938))
                m_ = (dl >= 2.8) & (dl < 30.0) & ~bed
                h = np.where(m_, np.clip(h, b["z"] - SHOULDER * (dl - 2.8), b["z"] + fall), h)
    # ---- slabs: quarter blocks everywhere (12.5 cm)
    h = slabs(h)
    h = np.where(bed, np.minimum(h, water - 0.25), h)
    # ---- the wading contract (Docs/UE59/WATER_GEN2.md), as Highcliff's: the coast first
    low = ~bed & (h < SEA - 0.05)
    lab, _ = ndimage.label(sea | low)
    trench = low & np.isin(lab, np.unique(lab[sea]))
    sea = sea | trench
    water = np.where(trench, SEA, water)
    bed = ~np.isnan(water)
    dsea = ndimage.distance_transform_edt(~sea) * CELL
    beachy = ~bed & (dsea <= BEACH_RUN) & (h <= BEACH_TOP) & ~quay
    h = np.where(beachy, np.minimum(h, SEA + S.beach_rise(dsea)), h)
    h = np.where(sea, np.minimum(h, SEA - 0.25), h)
    still = sea
    dep = np.where(bed, np.round((water - h) / SLAB) * SLAB, 0.0)
    # (the bed's shelving is the SHORE's: a wharf on piles out in the bay has no shallows round it)
    dshore = np.where(bed, ndimage.distance_transform_edt(bed | wharf) * CELL, 0.0)
    run = 0.5 * len(SHORE_BED)
    dep = np.where(still & (dshore <= run + 1e-3), shore_depth(dshore), dep)
    dep = np.where(still & (dshore > run + 1e-3), np.maximum(dep, DEEP_MIN), dep)
    dep = np.where(sea & (dshore > run + 1e-3), np.minimum(dep, np.round((DEEP_MIN + SEA_SHELF * (dshore - run)) / SLAB) * SLAB), dep)
    dep = np.where(bed & ~still & (dep > PZ_WADE) & (dep < DEEP_MIN), PZ_WADE, dep)
    # (a river's mouth at the sea's own level, and the sea within 12 m of it: deep from bank to bank)
    # (11 Dec 2026: NOT deepened any more. A mouth is waded as the river and the shallows are: no wall across it)
    mouth = np.zeros(X.shape, bool)
    dep = np.where(sea & (basin > 0.0), np.maximum(dep, np.round(PORT_BASIN * basin / SLAB) * SLAB), dep)
    dep = np.where(sea & (ndimage.distance_transform_edt(~wharf) * CELL < 9.0), np.maximum(dep, DEEP_MIN), dep)      # (deep water under a wharf's piles)
    dep = np.where(bed & ~still & ~mouth & (dshore < 0.8), 0.25, dep)
    dep = np.where(bed & ~still & ~mouth & (dshore >= 0.8) & (dshore < 1.2), np.minimum(dep, 0.5), dep)
    dep = np.where(bed, np.maximum(dep, np.where(still, 0.125, 0.25)), dep)
    h = np.where(bed, water - dep, h)
    for name, m in mines.items():
        h = np.where(m["slot"], m["floor"], h)
    print("playable: %.0f s" % (time.time() - t0))
    town = np.maximum(S.pad_weight(X, Y, *PADS["town1"][:4], 30.0), gauss(pk["flat"] * 1.0, 20.0))
    G.update(h=h, water=water, bed=bed, D=D, W=W, padz=padz, pads=pads, NET=NET, PL=PL, mines=mines, pathd=pathd, dwater=dwater, pads_w=pads_w, mine_mask=mine_mask,
             town=town, sea=sea, barzone=barzone, wild=wild, walkway=walkway, quay=quay & ~bed, wharf=wharf, basin=(basin > 0.5) & sea, ramp=np.zeros(X.shape, bool), beach=beach,
             shelf=pk["shelf"], spur=pk["spur"], flat=pk["flat"], wp=wp, wc=wc, river=river)
    return G


# ------------------------------------------------------------------ can the ground be walked?
def places(G):
    B = G["NET"]["bridges"]
    mid = lambda b: ((b["a"][0] + b["b"][0]) / 2, (b["a"][1] + b["b"][1]) / 2)
    out = {}
    for name, m in G["mines"].items():
        (ex, ey), (fx, fy) = mine_frame(m["pos"][0], m["pos"][1], m["yaw"])
        out["mine_" + name] = (m["pos"][0] - fx * 8.0, m["pos"][1] - fy * 8.0)
    for k, b in B.items():
        out["bridge_" + k] = mid(b)
    out.update(quay0=PORTS[0]["middle"], quay1=PORTS[1]["middle"], middle=(30.0, 40.0), other_start=None)
    return out


def walk(G, quiet=False):
    h = G["h"].copy()
    ok = ~G["bed"]
    B = G["NET"]["bridges"]
    for b in B.values():
        deck = b["d"] < b["width"] * 0.5 - 0.4
        h[deck] = b["z"]
        ok = ok | deck
    for pt in PORTS:                                                     # (a pier's deck is walked over the sea, as a bridge's)
        if pt.get("pier"):
            d, _, _ = VP.polyline(G["X"], G["Y"], [(p[0], p[1], 0.0) for p in pt["pier"]])
            deck = (d < PIER_W * 0.5 - 0.4) & G["bed"]
            h[deck] = DOCK_Z
            ok = ok | deck
    # (wading: a river's bed no deeper than the wading depth is walked; this map's units wade)
    wade = G["bed"] & ~G["sea"] & (G["water"] - G["h"] <= PZ_WADE + 1e-6)
    ok = ok | wade
    idx = np.arange(N * N).reshape(N, N)

    def graph(okm, step, hh):
        rows, cols = [], []
        for (a, b_) in (((slice(None), slice(0, N - 1)), (slice(None), slice(1, N))), ((slice(0, N - 1), slice(None)), (slice(1, N), slice(None)))):
            m = okm[a] & okm[b_] & (np.abs(hh[a] - hh[b_]) <= step + 1e-6)
            rows.append(idx[a][m])
            cols.append(idx[b_][m])
        rows, cols = np.concatenate(rows), np.concatenate(cols)
        return sparse.coo_matrix((np.ones(len(rows), np.float32), (rows, cols)), shape=(N * N, N * N)).tocsr()

    def cell(x, y):
        return int((y + HALF) / CELL) * N + int((x + HALF) / CELL)

    starts = dict(start0=S.START0, start1=S.START1)
    pl = places(G)
    g = graph(ok, 0.5, h)
    d = csgraph.dijkstra(g, directed=False, unweighted=True, indices=[cell(*p) for p in starts.values()])
    fail = 0
    reached = np.isfinite(d).any(axis=0).reshape(N, N)
    G["reached"] = reached
    inner = ok & (G["wild"] < 0.5) & ~G["mine_mask"] & (G["rock"] < 0.5) & ~G["bed"]
    pct = 100.0 * (reached & inner).sum() / inner.sum()
    lines = []
    dist = {}
    for k, (sn, sp) in enumerate(starts.items()):
        row = []
        for nm, p in pl.items():
            p = p or list(starts.values())[1 - k]
            v = d[k, cell(*p)]
            dist[(sn, nm)] = v * CELL if np.isfinite(v) else None
            row.append("%s %s" % (nm, "%.0f m" % (v * CELL) if np.isfinite(v) else "NOT REACHED"))
            fail += 0 if np.isfinite(v) else 1
        lines.append("  from %s: %s" % (sn, ", ".join(row)))
    lab, nlab = ndimage.label(inner & ~reached)
    sizes = np.sort(ndimage.sum(np.ones(lab.shape), lab, np.arange(1, nlab + 1)))[::-1] * CELL * CELL if nlab else np.array([])
    if not quiet:
        print("walk (steps of 50 cm): %.1f %% of the dry ground off the rock reached; dead zones %d (%.0f m2; the largest %s m2)" % (
            pct, nlab, sizes.sum(), ", ".join("%.0f" % s for s in sizes[:8])))
        for l in lines:
            print(l)
        print("walk: %s" % ("every place reached from both starts" if fail == 0 else "%d NOT REACHED" % fail))
    G["dist"] = dist
    # ---- the easy walk (Highcliff's third pass): half-slab steps, no face beside, a file abreast
    hp = np.pad(h, 1, mode="edge")
    tight = np.zeros(h.shape, bool)
    flat3 = np.ones(h.shape, bool)
    for dj, di in ((0, 1), (0, -1), (1, 0), (-1, 0), (1, 1), (1, -1), (-1, 1), (-1, -1)):
        nb = hp[1 + dj:N + 1 + dj, 1 + di:N + 1 + di]
        tight |= nb - h >= (0.72 if dj == 0 or di == 0 else 0.86)
        flat3 &= np.abs(nb - h) <= 0.375 + 1e-6
    ok2 = ok & ~tight & flat3
    g2 = graph(ok2, 0.25, h)
    d2 = csgraph.dijkstra(g2, directed=False, unweighted=True, indices=[cell(*p) for p in starts.values()])
    G["easy"] = np.isfinite(d2).any(axis=0).reshape(N, N)
    efail = 0
    edist = {}
    for k, (sn, sp) in enumerate(starts.items()):
        row = []
        for nm, p in pl.items():
            p = p or list(starts.values())[1 - k]
            c = cell(*p)
            v = d2[k, c]
            if not np.isfinite(v):
                jj, ii = divmod(c, N)
                near = d2[k].reshape(N, N)[max(0, jj - 6):jj + 7, max(0, ii - 6):ii + 7]
                v = near[np.isfinite(near)].min() if np.isfinite(near).any() else np.inf
            edist[(sn, nm)] = v * CELL if np.isfinite(v) else None
            row.append("%s %s" % (nm, "%.0f m" % (v * CELL) if np.isfinite(v) else "NOT REACHED"))
            efail += 0 if np.isfinite(v) else 1
        if not quiet:
            print("  easy from %s: %s" % (sn, ", ".join(row)))
    G["edist"] = edist
    if not quiet:
        print("easy walk (half-slab steps, clear of faces, a file abreast): %s" % ("every place reached from both starts" if efail == 0 else "%d NOT REACHED" % efail))
    return fail + efail, pct


def spur_report(G):
    """Every spur's walked line: its length, its mean and steepest grade over 4 m (the contract: S.WALK_GRADE)."""
    bad = 0
    for name, sp in PK.SPURS.items():
        x, y, z, s = PK.spur_line(sp, S.datum)
        j = np.clip(((y + HALF) / CELL).astype(int), 0, N - 1)
        i = np.clip(((x + HALF) / CELL).astype(int), 0, N - 1)
        g = G["h"][j, i]
        k = 4
        gr = np.abs(g[k:] - g[:-k]) / (s[k:] - s[:-k])
        run = s[np.nonzero(np.abs(np.diff(z)) > 1e-6)[0]]
        mean = abs(z[-1] - z[0]) / max(run[-1] - run[0], 1.0) if len(run) else 0.0
        flag = "" if gr.max() <= S.WALK_GRADE + 0.04 else "   <-- STEEPER THAN %.0f %%" % (100 * S.WALK_GRADE)
        bad += 1 if flag else 0
        print("  spur %-8s %3.0f m, %.1f -> %.1f m, mean %.0f %%, steepest %.0f %%%s" % (name, s[-1], g[0], g[-1], 100 * mean, 100 * gr.max(), flag))
    return bad


def coast_clearance(G):
    """How far the peaks' shelves and spurs stand from the waterline (the contract: 15 m and more)."""
    m = (G["shelf"] | G["spur"]) & (G["wp"] > 0.5)
    v = float(G["sds"][m].min()) if m.any() else 99.0
    print("  coast clearance: the shelves and spurs stand %.0f m and more from the waterline%s" % (v, "" if v >= 15.0 else "   <-- UNDER 15 m"))
    return v


def report(G):
    NET = G["NET"]
    print("water: the great fall %.2f -> %.2f m (%.1f m) at (%.0f, %.0f); bridges %s" % (NET["great"]["top"], NET["great"]["foot"], NET["great"]["top"] - NET["great"]["foot"],
          NET["great"]["lip"][0], NET["great"]["lip"][1], ", ".join("%s deck %.2f over %.2f" % (k, b["z"], b["water"]) for k, b in NET["bridges"].items())))
    for nm, r in NET["R"].items():
        print("  %-7s %4.0f m, level %.2f -> %.2f, width %.1f..%.1f, falls %s" % (nm, r["s"][min(len(r["s"]), len(r["lvl"])) - 1], r["lvl"][0], r["lvl"][-1],
              (r["wl"] + r["wr"]).min(), (r["wl"] + r["wr"]).max(), ", ".join("%.2f" % f[1] for f in r["falls"][::-1]) or "none"))
    h = G["h"]
    dry = ~G["bed"]
    print("  land %.0f m2 (%.0f %% of the square); level building ground (flat within a quarter slab over 5 m, off rock, paths and water): %.0f m2" % (
        dry.sum() * CELL * CELL, 100.0 * dry.mean(),
        ((ndimage.maximum_filter(h, 11) - ndimage.minimum_filter(h, 11) <= 0.25) & dry & (G["rock"] < 0.5) & (G["dwater"] > 3.0)).sum() * CELL * CELL))
    spur_report(G)
    coast_clearance(G)


# ------------------------------------------------------------------ pictures of the plan
def colours(G):
    h = G["h"]
    col = np.zeros(h.shape + (3,), np.float32)
    col[:] = (96, 150, 52)
    col[G["beach"] > 0.5] = (222, 204, 150)
    col[(G["beach"] > 0.5) & (h > 2.6)] = (120, 160, 60)
    col[G["walkway"]] = (205, 165, 105)
    col[G["rock"] > 0.5] = (140, 132, 120)
    drop = (ndimage.maximum_filter(h, 3) - ndimage.minimum_filter(h, 3)) > 1.2
    col[drop] = (128, 120, 110)
    snow = (h > 112.0 + 26.0 * (fbm(G["X"], G["Y"], 40.0, 972, 2) - 0.5) * 2.0)
    col[snow & ~drop] = (238, 240, 246)
    col[snow & drop] = (176, 176, 182)
    return col


def plan_picture(path, G, crop=None):
    from PIL import Image
    h = G["h"]
    col = colours(G)
    gy, gx = np.gradient(gauss(h, 1.0), CELL)
    col = col * np.clip(1.0 + 0.45 * (-gx * SUN[0] - gy * SUN[1]), 0.55, 1.3)[..., None]
    wm = ~np.isnan(G["water"])
    dep = np.where(wm, G["water"] - h, 0.0)
    col[wm] = np.float32((70, 200, 205))[None, :] * (1.0 - smooth(dep, 0.3, 3.5))[wm][:, None] + np.float32((16, 74, 96))[None, :] * smooth(dep, 0.3, 3.5)[wm][:, None]
    if "reached" in G:
        dead = ~G["reached"] & ~G["bed"] & (G["wild"] < 0.5) & ~G["mine_mask"] & (G["rock"] < 0.5)
        col[dead] = col[dead] * 0.4 + np.float32((255, 40, 40)) * 0.6
    for b in G["NET"]["bridges"].values():
        col[b["d"] < b["width"] * 0.5] = (150, 96, 52)
    for pt in PORTS:
        if pt.get("pier"):
            d, _, _ = VP.polyline(G["X"], G["Y"], [(p[0], p[1], 0.0) for p in pt["pier"]])
            col[d < PIER_W * 0.5] = (150, 96, 52)
            col[G["wharf"]] = (170, 116, 66)
    for (x, y, c) in [(S.START0[0], S.START0[1], (40, 200, 90)), (S.START1[0], S.START1[1], (230, 50, 50))] + [(m["pos"][0], m["pos"][1], (255, 60, 200)) for m in G["mines"].values()]:
        j, i = int((y + HALF) / CELL), int((x + HALF) / CELL)
        col[max(0, j - 5):j + 6, max(0, i - 5):i + 6] = c
    img = np.clip(col[::-1], 0, 255).astype(np.uint8)
    if crop:
        x0, y0, x1, y1 = crop
        img = img[int((HALF - y1) / CELL):int((HALF - y0) / CELL), int((x0 + HALF) / CELL):int((x1 + HALF) / CELL)]
    Image.fromarray(img).save(path)
    print("plan:", path)


def oblique(path, G, step=2, el=48.0, crop=None):
    """The plan seen as the concept is: from the south, `el` degrees down (far rows first), true proportions."""
    from PIL import Image
    sl = (slice(None, None, step), slice(None, None, step))
    if crop:
        x0, y0, x1, y1 = crop
        sl = (slice(int((y0 + HALF) / CELL), int((y1 + HALF) / CELL), step), slice(int((x0 + HALF) / CELL), int((x1 + HALF) / CELL), step))
    h = G["h"][sl]
    wat = G["water"][sl]
    n, nx = h.shape
    px = CELL * step
    YS, ZS = math.sin(math.radians(el)), math.cos(math.radians(el)) / px
    col = colours(G)[sl]
    gy, gx = np.gradient(gauss(h, 1.0), px)
    col = col * np.clip(1.0 + 0.6 * (-gx * SUN[0] - gy * SUN[1]), 0.55, 1.4)[..., None]
    wm = ~np.isnan(wat)
    top = np.where(wm, wat, h)
    dep = np.where(wm, wat - h, 0.0)
    col[wm] = np.float32((70, 200, 205))[None, :] * (1.0 - smooth(dep, 0.3, 3.5))[wm][:, None] + np.float32((16, 74, 96))[None, :] * smooth(dep, 0.3, 3.5)[wm][:, None]
    for b in G["NET"]["bridges"].values():
        m = b["d"][sl] < b["width"] * 0.5 + 0.5
        top = np.where(m, b["z"], top)
        col[m] = (150, 96, 52)
    Hpx = int(n * YS + (top.max() + 10) * ZS) + 4
    img = np.zeros((Hpx, nx, 3), np.float32)
    img[:] = (16, 74, 96)
    cols = np.arange(nx)
    stone = np.float32((150, 140, 126))
    snowline = 118.0
    for j in range(n - 1, -1, -1):
        yb = Hpx - 2 - int(j * YS)
        zi = ((np.maximum(top[j], -3.0) + 3.0) * ZS).astype(int)
        c = col[j]
        for dz in range(0, int(zi.max()) + 2):
            m = zi >= dz
            if not m.any():
                break
            yy = np.clip(yb - zi + dz, 0, Hpx - 1)
            if dz == 0:
                img[yy[m], cols[m]] = c[m]
            else:
                zz = (zi[m] - dz) / ZS - 3.0
                shade = (0.6 + 0.14 * (((zz * 0.5).astype(int)) % 2) + 0.08 * ((cols[m] // 3) % 2))[:, None]
                img[yy[m], cols[m]] = np.where((zz > snowline)[:, None], np.float32((200, 204, 214))[None, :], stone[None, :]) * shade
    Image.fromarray(np.clip(img, 0, 255).astype(np.uint8)).save(path)
    print("oblique:", path)


REGION_CROP = dict(peaks=(-200.0, 80.0, 290.0, 360.0), coast=(-290.0, -360.0, 290.0, 130.0))


def main(argv):
    G = playable()
    print("heights %.1f..%.1f m, water %d cells" % (G["h"].min(), G["h"].max(), (~np.isnan(G["water"])).sum()))
    report(G)
    fail, pct = walk(G)
    region = argv[argv.index("--region") + 1] if "--region" in argv else None
    tag = argv[argv.index("--tag") + 1] if "--tag" in argv else region
    prev = os.path.join(SRC, "Redesign", "Perazim", "Previews")
    os.makedirs(prev, exist_ok=True)
    if "--preview" in argv or "--walk" in argv:
        suffix = "_" + tag if tag else ""
        crop = REGION_CROP.get(region)
        plan_picture(os.path.join(prev, "perazim_plan%s.png" % suffix), G, crop)
        oblique(os.path.join(prev, "perazim_oblique%s.png" % suffix), G, 1 if region else 2, crop=crop)
    return 1 if fail else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
