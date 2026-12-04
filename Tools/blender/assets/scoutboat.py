"""scoutboat: the scout boat, a small quick sloop for five soldiers (the owner's picture, 2026-12-01:
C:/Dev/SR-batch-1201/scoutboat_reference.png; the game: AVLTroopShip of kind Scout).

  SM_ScoutBoat   a voxel sloop in the troop ship's art language and scale (12.5 cm hull voxels): 10.75 m of hull
                 (13.4 m over the bowsprit and the boom), 3 m in the beam, 10.6 m from the waterline to the masthead
                 pennant. The troop ship is 22.5 m by 6 m and the grain ship 12.75 m by 3.25 m: this is the smallest
                 hull afloat.
                 * the hull: slim, sharp at the bow, orange-brown strakes over a pale bottom, a dark wale at the deck,
                   iron bands; a low bulwark with iron-capped posts;
                 * the DECK, 1 m above the water: a low cabin with a rounded roof and a grating forward of the mast;
                   aft of it the open deck where FIVE soldiers stand (two, two and one), then a chest, a coil of rope,
                   a bench across the stern and a lantern on a post at the taffrail;
                 * an ENTRY PORT in the bulwark each side, 1.4 m wide (SM_TroopShip_Gangplank is laid from it);
                 * one mast; a GAFF MAINSAIL on a boom, cream with a green stripe edged in gold and a gold rampant
                   lion, its boom over the soldiers' heads; a JIB on a long bowsprit; forestay, shrouds, the gaff's
                   and the boom's lifts; a green pennant with a gold cross at the masthead;
                 * a green banner with a gold saltire and an iron anchor on each bow.

Pivot: the middle of the hull's length and beam on the WATERLINE (z = 0 is the water; it draws 0.75 m), long axis X,
bow +X, as the troop ship's. No collision. The sails, the banners and the pennant are cloth (slot "cloth": they sway,
and the enemy's are red, as the troop ship's).

Where units stand, where the entry ports are and how big the hull is go to the mesh's sidecar (SM_ScoutBoat.json:
"deck") and, for the game, to Source/SovereignRealms/VLScoutBoatDeck.inl (written here: do not edit it by hand;
--inl PATH writes it elsewhere, e.g. into a worktree).

Run:  blender -b --factory-startup --python Tools/blender/assets/scoutboat.py -- [--no-render] [--views=a,b] [--samples N] [--lod] [--inl PATH]
"""
import json
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
sys.path.insert(0, HERE)
import numpy as np
import voxlib as V
import voxkit as K
from voxlib import Vox
import boat as GB           # the grain ship's pieces: the rope coil, the preview render

ARGS = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
NO_RENDER = "--no-render" in ARGS
VIEWS = [n for a in ARGS if a.startswith("--views=") for n in a.split("=", 1)[1].split(",")]
SAMPLES = int(ARGS[ARGS.index("--samples") + 1]) if "--samples" in ARGS else 16
INL = ARGS[ARGS.index("--inl") + 1] if "--inl" in ARGS else None
TASK = "scoutboat"
NAME = "SM_ScoutBoat"
PLANK = "SM_TroopShip_Gangplank"

VX = 0.125
TX = V.TEXEL

# colours: the picture's orange-brown timber over a pale bottom, its iron
IRON = GB.IRON
STUD = GB.STUD
RIG = GB.RIG
STRAKES = ["#ffb672", "#f2a662", "#ffc080", "#e89c5a", "#f8ae6a", "#eea460"]
BOTTOM = ["#d9d4c8", "#c9c3b6", "#e4dfd3"]
DECK = ["#ffca8e", "#f6b878", "#fcc286", "#ecac6c", "#ffd29a"]
DARKWOOD = "#a8683c"
WOOD_T = "#f8ac66"
SPAR = "#f6a660"

K.EMBLEMS.setdefault("cross", ["..TT..", "..TT..", "TTTTTT", "TTTTTT", "..TT..", "..TT..", "..TT.."])
LION = [                       # a rampant lion, its head toward the bow
    "....TT..T....",
    "...TTTT.TT...",
    "..TTTTTTT....",
    ".TT.TTTT..T..",
    "..TTTTTT.TT..",
    "T..TTTTTTT...",
    "TTTTTTTTT....",
    ".TT.TTTTT..T.",
    "....TTTTTT.TT",
    "...TTTTTTT.T.",
    "..TT.TTTTTTT.",
    ".TT..TTTTT...",
    ".T..TTT.TT...",
    "...TT...TT...",
    "..TT....TTT..",
    ".TTT...TT....",
]

# the plan, in voxels of 12.5 cm about the pivot (x along the boat, bow +x; z up from the waterline)
X0, X1 = -40, 46               # the transom .. the bow's tip
HW = 12.0                      # the half beam
KEEL = -6                      # the bottom (0.75 m under the water)
DECK_Z = 8                     # the deck's top (1 m above the water)
RAIL_Z = 12                    # the bulwark's top (exclusive)
GATE = (-15, -3)               # the entry ports in the bulwark, both sides (x0, x1)
CABIN = (12, 31)               # the cabin, forward of the mast (x0, x1)
CABIN_H = 8
MAST_X = 6                     # the mast: x 6..10, y -2..2 (50 cm square)
MAST_TOP = 80
BOOM_Z = 27                    # the boom at the mast (2.4 m above the deck: over the soldiers' heads)
THROAT_Z = 59                  # the gaff at the mast
PEAK = (-39, 83)               # the gaff's end (x, z)
CLEW = (-36, 35)               # the boom's end
SPRIT = (66, 19)               # the bowsprit's end
OX, OY, OZ = 46, 18, 8         # the hull grid's voxel that is the pivot
NX, NY, NZ = 118, 36, 104

# where the units stand (metres about the pivot, Blender axes; z the deck they stand on)
m = lambda q: q * VX
SLOTS_MAIN = [(-0.05, 0.6, m(DECK_Z)), (-0.05, -0.6, m(DECK_Z)), (-1.25, 0.6, m(DECK_Z)), (-1.25, -0.6, m(DECK_Z)), (-2.4, 0.0, m(DECK_Z))]


def B(v, x0, y0, z0, x1, y1, z1, mat, color=None):
    """A box in the hull grid, in voxels about the pivot."""
    v.box(OX + x0, OY + y0, OZ + z0, OX + x1, OY + y1, OZ + z1, mat, color)


def half(x, z):
    """The hull's half beam (voxels) at x (a voxel's middle) and height z: drawn in a little at the transom, full
    amidships, fining to a sharp stem from the mast forward; narrower at the bottom."""
    x = np.asarray(x, float)
    st = np.clip((X0 + 16.0 - x) / 16.0, 0, 1)
    hw = HW - 4.0 * st ** 2
    bw = np.clip((x - 2.0) / (X1 - 2.0), 0, 1)
    hw = np.where(x > 2, HW * np.clip(1 - bw ** 1.9, 0, 1) ** 0.85, hw)
    return hw * (0.55 + 0.45 * np.clip((np.asarray(z, float) + 6.0) / 12.0, 0, 1))


def keel(x):
    """The bottom: it rises in a long curve to the stem and a little under the transom."""
    return KEEL + np.clip((x - (X1 - 30.0)) / 30.0, 0, 1) ** 1.5 * 11.0 + np.clip((X0 + 10.0 - x) / 10.0, 0, 1) * 3.0


def sheer(x):
    """The rail rises a little to the bow."""
    return np.round(np.clip((x - 20.0) / 26.0, 0, 1) ** 1.5 * 3.0)


STRAPS = [X0 + 2, GATE[0] - 9, GATE[1] + 9, 22, 34]            # the iron bands (their aft edge)
POSTS = [-36, -27, GATE[0] - 2, GATE[1], 6, 15, 24, 33]        # the bulwark's posts (their aft edge)


def hull():
    v = Vox(NX, NY, NZ, VX, origin=(OX, OY, OZ), name="hull", seed=2)
    X, Y, Z = v.grid()
    xs, ys, zs = X - OX + 0.5, np.abs(Y - OY + 0.5), Z - OZ
    hw = half(xs, zs)
    inx = (xs > X0) & (xs < X1)
    kb = keel(xs)
    tp = RAIL_Z + sheer(xs)
    gate = (xs > GATE[0]) & (xs < GATE[1])
    transom = xs < X0 + 2
    body = inx & (ys <= hw) & (zs >= kb)
    solid = body & (zs < DECK_Z)
    wall = body & (zs >= DECK_Z) & (zs < tp) & ((ys > hw - 1.5) | transom)
    wall &= ~(gate & (zs >= DECK_Z))                                                 # the entry ports
    shell = solid | wall
    # ---- timber strakes: two voxels high, planks about a metre long with staggered butts, each its own shade
    v.where(shell, "plank")
    strake = np.array([V.rgb(c) for c in STRAKES], np.uint8)
    k = ((zs // 2) * 3 + (X + (zs // 2) * 5) // 8) % len(STRAKES)
    v.c[shell] = strake[k[shell]]
    # ---- the pale bottom, to a hand above the water
    bt = shell & (zs < 2)
    bc = np.array([V.rgb(c) for c in BOTTOM], np.uint8)
    kb_ = ((X + (zs // 2) * 3) // 6) % len(BOTTOM)
    v.where(bt, "plank")
    v.c[bt] = bc[kb_[bt]]
    # ---- the deck: boards along the boat, two voxels wide, each its own shade
    dkm = solid & (zs == DECK_Z - 1) & (ys <= hw - 1.5)
    dc = np.array([V.rgb(c) for c in DECK], np.uint8)
    kd = ((Y // 2) * 3 + (X + (Y // 2) * 7) // 10) % len(DECK)
    v.where(dkm, "plank")
    v.c[dkm] = dc[kd[dkm]]
    # ---- one voxel outside the planking: the wale at the deck, the rubbing strake over the bottom, the iron bands
    out1 = inx & (ys > hw) & (ys <= hw + 1.0) & (zs >= kb) & (zs < tp)
    v.where(out1 & ((zs == DECK_Z - 1) | (zs == DECK_Z)), "beam", DARKWOOD)
    v.where(out1 & (zs == 2), "beam", DARKWOOD)
    for xp in STRAPS:
        v.where(out1 & (xs >= xp) & (xs < xp + 2) & (zs >= 0), "paint", IRON)
    # the cap rail, and the posts through it with iron caps
    v.where(wall & (zs == tp - 1), "beam", WOOD_T)
    for xp in POSTS:
        s = inx & (xs >= xp) & (xs < xp + 2) & (ys > hw - 2.5) & (ys <= hw + 1.0) & ~gate
        v.where(s & (zs >= DECK_Z) & (zs < tp + 1), "post", WOOD_T)
        v.where(s & (zs == tp + 1), "paint", IRON)
    # the entry ports' sills
    for side in (1, -1):
        ys0 = int(HW) - 2 if side > 0 else -int(HW)
        B(v, GATE[0] + 1, ys0, DECK_Z - 1, GATE[1], ys0 + 2, DECK_Z, "beam", DARKWOOD)

    # ---- the stem: a timber rising out of the bow, iron-banded; the bowsprit over it, lashed to the cabin's roof
    s0 = X1 - 3
    for z in range(int(keel(X1 - 1.0)), RAIL_Z + 7):
        off = int(round(2.0 * np.clip((z - 8) / 10.0, 0, 1) ** 2))
        B(v, s0 + off, -1, z, s0 + 3 + off, 1, z + 1, "beam", WOOD_T)
        if z in (6, 12):
            B(v, s0 + off, -2, z, s0 + 4 + off, 2, z + 1, "paint", IRON)
    x_in = CABIN[1] - 3
    n = SPRIT[0] - x_in
    for i in range(n + 1):
        x = x_in + i
        z = DECK_Z + CABIN_H - 1 + int(round((SPRIT[1] - 1.5 - (DECK_Z + CABIN_H - 1)) * i / float(n)))
        B(v, x, -1, z, x + 1, 1, z + 2, "beam", SPAR)
    for x in (x_in + 2, s0 - 2, SPRIT[0] - 8):
        i = x - x_in
        z = DECK_Z + CABIN_H - 1 + int(round((SPRIT[1] - 1.5 - (DECK_Z + CABIN_H - 1)) * i / float(n)))
        B(v, x, -2, z - 1, x + 2, 2, z + 3, "paint", RIG[0] if x > s0 else IRON)
    B(v, SPRIT[0] - 1, -2, SPRIT[1] - 3, SPRIT[0] + 2, 2, SPRIT[1] + 1, "paint", IRON)          # its iron end

    # ---- the cabin: a low house with a rounded roof, iron at its edges, a grating on top
    cx0, cx1 = CABIN
    for x in range(cx0, cx1):
        w = int(float(half(np.array([x + 0.5]), DECK_Z)[0])) - 3
        if w < 3:
            continue
        end = x in (cx0, cx0 + 1, cx1 - 1)
        for y in range(-w, w):
            ya = abs(y + 0.5)
            h = CABIN_H - int(round((ya / float(w)) ** 2.2 * 3.0))
            col = STRAKES[(x // 5 + (y + 40) // 3) % len(STRAKES)]
            B(v, x, y, DECK_Z, x + 1, y + 1, DECK_Z + h, "plank", col)
            if end:
                B(v, x, y, DECK_Z + h - 1, x + 1, y + 1, DECK_Z + h, "paint", IRON)
        for y in (-w, w - 1):
            B(v, x, y, DECK_Z, x + 1, y + 1, DECK_Z + 1, "beam", DARKWOOD)
            if x % 6 == 0:
                B(v, x, y, DECK_Z, x + 1, y + 1, DECK_Z + CABIN_H - 3, "paint", IRON)
    gx0 = cx0 + 4
    B(v, gx0, -5, DECK_Z + CABIN_H, gx0 + 10, 5, DECK_Z + CABIN_H + 1, "beam", DARKWOOD)        # the grating
    for i in range(gx0 + 1, gx0 + 9):
        for j in range(-4, 4):
            if i % 2 == 0 and j % 2 == 0:
                B(v, i, j, DECK_Z + CABIN_H, i + 1, j + 1, DECK_Z + CABIN_H + 1, "paint", "#3a2416")
            else:
                B(v, i, j, DECK_Z + CABIN_H, i + 1, j + 1, DECK_Z + CABIN_H + 1, "beam", "#f0a45c")
    B(v, gx0 + 4, -1, DECK_Z + CABIN_H + 1, gx0 + 6, 1, DECK_Z + CABIN_H + 2, "gold", "#f0c040")  # its ring

    # ---- the mast: its step, iron bands, the gaff's and the boom's jaws, the cap
    B(v, MAST_X - 2, -4, DECK_Z, MAST_X + 6, 4, DECK_Z + 2, "beam", DARKWOOD)
    B(v, MAST_X, -2, DECK_Z, MAST_X + 4, 2, MAST_TOP, "post", SPAR)
    for z in (DECK_Z + 6, BOOM_Z - 3, 42, THROAT_Z + 4, 72):
        B(v, MAST_X - 1, -3, z, MAST_X + 5, 3, z + 1, "paint", IRON)
        B(v, MAST_X + 1, -4, z, MAST_X + 3, 4, z + 1, "paint", STUD)
    for z in (BOOM_Z, THROAT_Z):
        B(v, MAST_X - 3, -3, z - 1, MAST_X + 1, 3, z + 3, "paint", IRON)             # the jaws
    B(v, MAST_X - 1, -3, MAST_TOP, MAST_X + 5, 3, MAST_TOP + 1, "paint", IRON)
    B(v, MAST_X + 1, -1, MAST_TOP + 1, MAST_X + 3, 1, MAST_TOP + 6, "post", SPAR)
    B(v, MAST_X, -2, MAST_TOP + 6, MAST_X + 4, 2, MAST_TOP + 7, "gold", "#f0c040")

    # ---- the stern: the rudder, a lantern on a post at the taffrail
    B(v, X0 - 2, -1, KEEL + 2, X0 + 1, 1, DECK_Z + 2, "beam", DARKWOOD)
    for z in (-2, 5):
        B(v, X0 - 2, -2, z, X0 + 2, 2, z + 1, "paint", IRON)
    B(v, X0 + 1, 5, DECK_Z, X0 + 3, 7, RAIL_Z + 7, "post", WOOD_T)
    B(v, X0, 4, RAIL_Z + 7, X0 + 4, 8, RAIL_Z + 8, "paint", IRON)
    K.lantern(v, OX + X0 + 2, OY + 6, OZ + RAIL_Z + 8, 4)
    return v


# ---------------------------------------------------------------------------------------------------- the cloth

def spar(v, a, b, org, t=3, color=SPAR, bands=5):
    """A squared spar from a to b (fine voxels about org, in the XZ plane), iron-banded."""
    n = int(max(abs(b[0] - a[0]), abs(b[1] - a[1]))) + 1
    for s in range(n + 1):
        f = s / float(n)
        x = int(round(a[0] + (b[0] - a[0]) * f)) + org[0]
        z = int(round(a[1] + (b[1] - a[1]) * f)) + org[2]
        iron = bands and (s % max(1, n // bands) == n // (bands * 2) or s < 2 or s > n - 2)
        e = 1 if iron else 0
        v.box(x - 1, org[1] - 2 - e, z - 1, x + 2, org[1] + 2 + e, z + t - 1 + e, "metal" if iron else "beam", "#8a8890" if iron else color)


def mainsail():
    """The gaff mainsail with its boom and gaff (6.25 cm voxels, in the boat's XZ plane, bellied a little to +Y):
    cream canvas in cloths, a green stripe edged in gold with a gold rampant lion. Origin: the boom's jaws on the
    mast's after face (the tack); it reaches aft (-x)."""
    tack, throat = np.array([-1.0, 3.0]), np.array([-1.0, 2.0 * (THROAT_Z - BOOM_Z) - 1.0])
    peak = np.array([2.0 * (PEAK[0] - MAST_X), 2.0 * (PEAK[1] - BOOM_Z) - 3.0])
    clew = np.array([2.0 * (CLEW[0] - MAST_X), 2.0 * (CLEW[1] - BOOM_Z) + 3.0])
    nx, ny, nz = int(-min(peak[0], clew[0])) + 12, 16, int(peak[1]) + 14
    org = (nx - 4, 5, 4)
    v = Vox(nx, ny, nz, TX, origin=org, name="mainsail", seed=3)
    N = 420
    U, W = np.meshgrid(np.linspace(0, 1, N), np.linspace(0, 1, N), indexing="ij")
    L = tack[None, None, :] + W[..., None] * (throat - tack)[None, None, :]
    R = clew[None, None, :] + W[..., None] * (peak - clew)[None, None, :]
    P = L + U[..., None] * (R - L)
    belly = np.round(3.0 * np.sin(np.pi * np.clip(U, 0, 1)) ** 0.8).astype(int)      # (a curve across it only: no contour rings)
    ix = np.floor(P[..., 0]).astype(int) + org[0]
    iz = np.floor(P[..., 1]).astype(int) + org[2]
    cloth = np.array([V.rgb(c) for c in ("#f3e6c2", "#ebdcb4", "#f7edd0", "#e6d5a8", "#efe2bc")], np.uint8)
    col = cloth[(np.floor(U * 9).astype(int) * 3 + np.floor(W * 6).astype(int)) % len(cloth)]
    seam = (np.abs(U * 9 - np.round(U * 9)) < 0.035) | (np.abs(W * 6 - np.round(W * 6)) < 0.03)
    col[seam] = V.rgb("#d5c298")
    s0, s1 = 0.37, 0.71                                        # the stripe, between these shares of the sail's width
    stripe = (U > s0) & (U < s1)
    green = np.where(((ix * 7 + iz * 3) % 11 == 0)[..., None], np.array(V.rgb("#245420"), np.uint8), np.array(V.rgb("#2f6b25"), np.uint8))
    col[stripe] = green[stripe]
    edge = stripe & ((U < s0 + 0.03) | (U > s1 - 0.03))
    col[edge] = V.rgb("#e9b62c")
    # the lion, in the sail's own plane about the stripe's middle
    k_ = 2
    mid = (tack + throat) / 2.0 + 0.54 * ((clew + peak) / 2.0 - (tack + throat) / 2.0)
    pi_ = np.floor((mid[0] + len(LION[0]) * k_ / 2.0 - P[..., 0]) / k_).astype(int)
    pj_ = np.floor((mid[1] + len(LION) * k_ / 2.0 - P[..., 1]) / k_).astype(int)
    lion = np.array([[ch == "T" for ch in row] for row in LION])
    ok = stripe & ~edge & (pi_ >= 0) & (pi_ < lion.shape[1]) & (pj_ >= 0) & (pj_ < lion.shape[0])
    hit = np.zeros_like(ok)
    hit[ok] = lion[pj_[ok], pi_[ok]]
    col[hit] = V.rgb("#e9b62c")
    col[hit & ((pi_ + pj_) % 5 == 0)] = V.rgb("#f8d75a")
    rim = (U < 0.012) | (U > 0.988) | (W < 0.012) | (W > 0.988)
    col[rim] = V.rgb("#c2a878")                                # the bolt rope round it
    for dy in (0, 1):
        iy = org[1] + belly + dy
        v.m[ix, iy, iz] = V.IDS["paint"]
        v.c[ix, iy, iz] = col
    v._sway(None, 0, -1, ("paint",))                           # (it sways most at the leech; the luff is laced to the mast)
    spar(v, (0, 0), (clew[0] - 6, clew[1] - 4), org, bands=5)                   # the boom
    spar(v, (0, throat[1] + 2), (peak[0] - 5, peak[1] + 3), org, bands=5)       # the gaff
    mainsail.peak = (MAST_X + (peak[0] - 5) / 2.0, 0.0, BOOM_Z + (peak[1] + 4) / 2.0)
    mainsail.clew = (MAST_X + (clew[0] - 6) / 2.0, 0.0, BOOM_Z + (clew[1] - 3) / 2.0)
    return v


def jib():
    """The jib (6.25 cm voxels, in the XZ plane, bellied a little to +Y): plain cream cloths, set on the forestay from
    the bowsprit's end. Origin: its tack, at the bowsprit's end; it reaches aft (-x) and up."""
    head = np.array([2.0 * (MAST_X + 14 - SPRIT[0]), 2.0 * (MAST_TOP - 16 - SPRIT[1])])
    clew = np.array([2.0 * (CABIN[0] + 4 - SPRIT[0]), 2.0 * (DECK_Z + CABIN_H + 5 - SPRIT[1])])
    nx, nz = int(-min(head[0], clew[0])) + 8, int(head[1]) + 8
    org = (nx - 4, 4, 2)
    v = Vox(nx, 12, nz, TX, origin=org, name="jib", seed=5)
    N = 360
    A, Bq = np.meshgrid(np.linspace(0, 1, N), np.linspace(0, 1, N), indexing="ij")
    keep = A + Bq <= 1.0
    P = A[..., None] * head[None, None, :] + Bq[..., None] * clew[None, None, :]
    belly = np.round(2.6 * np.sin(np.pi * np.clip(Bq / np.maximum(1.0 - A, 1e-3), 0, 1)) ** 0.8 * np.clip((1.0 - A) * 3.0, 0, 1)).astype(int)
    ix = np.floor(P[..., 0]).astype(int) + org[0]
    iz = np.floor(P[..., 1]).astype(int) + org[2]
    cloth = np.array([V.rgb(c) for c in ("#f3e6c2", "#ebdcb4", "#f7edd0", "#e6d5a8")], np.uint8)
    col = cloth[(np.floor(Bq * 7).astype(int) * 3 + np.floor(A * 7).astype(int)) % len(cloth)]
    seam = (np.abs(Bq * 7 - np.round(Bq * 7)) < 0.04) | (np.abs(A * 7 - np.round(A * 7)) < 0.03)
    col[seam] = V.rgb("#d5c298")
    rim = (A < 0.014) | (Bq < 0.014) | (A + Bq > 0.986)
    col[rim] = V.rgb("#c2a878")
    for dy in (0, 1):
        iy = org[1] + belly + dy
        v.m[ix[keep], iy[keep], iz[keep]] = V.IDS["paint"]
        v.c[ix[keep], iy[keep], iz[keep]] = col[keep]
    v.hang()
    jib.head = (SPRIT[0] + head[0] / 2.0, 0.0, SPRIT[1] + head[1] / 2.0)
    jib.clew = (SPRIT[0] + clew[0] / 2.0, 0.0, SPRIT[1] + clew[1] / 2.0)
    return v


def anchor(name):
    """An iron anchor hung on the bow (6.25 cm voxels), facing -Y. Origin: the middle of its ring's top."""
    rows = ["...TTTT...", "...T..T...", "...TTTT...", "....TT....", ".TTTTTTTT.", "....TT....", "....TT....", "....TT....", "....TT....",
            "....TT....", "T...TT...T", "TT..TT..TT", "TT..TT..TT", ".TT.TT.TT.", "..TTTTTT..", "...TTTT..."]
    v = Vox(10, 2, len(rows), TX, origin=(5, 2, len(rows)), name=name)
    for j, row in enumerate(rows):
        for i, ch in enumerate(row):
            if ch == "T":
                v.box(i, 0, len(rows) - 1 - j, i + 1, 2, len(rows) - j, "metal", "#6a6870" if (i + j) % 4 else "#8a8890")
    return v


# ---------------------------------------------------------------------------------------------------- rope

def rigging():
    """The rope (6.25 cm voxels, about 9 cm thick, two strands): the forestay to the bowsprit's end, two shrouds a
    side, the gaff's lifts, the mainsheet, the jib's sheet. Ends in hull voxels about the pivot."""
    nx, ny, nz = 236, 64, (MAST_TOP + 10) * 2
    org = (92, 32, 0)
    v = Vox(nx, ny, nz, TX, origin=org, name="rigging", seed=8)
    cols = [V.rgb(c) for c in RIG]
    oi = np.array(org, float)
    off = np.array([(dx, dy, dz) for dx in range(4) for dy in range(4) for dz in range(4)])

    def rope(a, b, sag=0.0, r=0.8):
        a, b = np.array(a, float) * 2.0, np.array(b, float) * 2.0         # hull voxels -> fine voxels
        n = int(np.linalg.norm(b - a) / 0.35) + 2
        for s, t in enumerate(np.linspace(0.0, 1.0, n)):
            p = a + (b - a) * t
            p[2] -= sag * 2.0 * 4.0 * t * (1 - t)
            q = p + oi
            c = np.floor(q - 1.5).astype(int) + off
            ok = (np.linalg.norm(c + 0.5 - q, axis=1) <= r) & (c >= 0).all(axis=1) & (c[:, 0] < nx) & (c[:, 1] < ny) & (c[:, 2] < nz)
            c = c[ok]
            v.m[c[:, 0], c[:, 1], c[:, 2]] = V.IDS["paint"]
            v.c[c[:, 0], c[:, 1], c[:, 2]] = cols[(s // 4) % 2]

    mt = (MAST_X + 2, 0, MAST_TOP - 2)
    rope(mt, (SPRIT[0], 0, SPRIT[1] + 0.5), 0.0)                                         # the forestay (the jib is set on it)
    for sy in (1, -1):
        for xs_ in (0.0, -6.0):
            hw_ = float(half(np.array([xs_]), RAIL_Z)[0])
            rope((MAST_X + 2, sy * 2.0, MAST_TOP - 10), (xs_ + 6.0, sy * (hw_ - 0.6), RAIL_Z + 0.5), 0.1)     # shrouds
    rope(mt, mainsail.peak, 0.6, r=0.7)                                                  # the gaff's lift
    rope((MAST_X + 2, 0, MAST_TOP - 6), (mainsail.peak[0] * 0.5 + MAST_X * 0.5, 0, (mainsail.peak[2] + THROAT_Z) / 2.0 + 2), 0.2, r=0.7)
    rope((mainsail.clew[0] + 4, 0, mainsail.clew[2] - 1), (X0 + 4.0, 0, RAIL_Z + 0.5), 0.3)       # the mainsheet to the taffrail
    hwc = float(half(np.array([float(CABIN[0])]), RAIL_Z)[0])
    rope(jib.clew, (CABIN[0] - 1.0, hwc - 0.8, RAIL_Z + 0.5), 0.4, r=0.7)                # the jib's sheet
    return v


# ---------------------------------------------------------------------------------------------------- the deck's gear

GEAR_X = -39                   # the gear's grid starts here (hull voxels): the transom's inside


def gear():
    """At the stern (6.25 cm voxels): a bench across the boat against the transom, a chest, a coil of rope. Nothing
    where the soldiers stand. Origin: the middle line at x = GEAR_X hull voxels, on the deck's top."""
    L, W = 36, 40
    v = Vox(L, W, 24, TX, origin=(0, W // 2, 0), name="gear", seed=6)
    # the bench: a thick board on two trestles
    for y in (-12, 10):
        v.box(4, y + W // 2, 0, 10, y + 2 + W // 2, 6, "beam", DARKWOOD)
    v.box(3, -15 + W // 2, 6, 11, 15 + W // 2, 8, "plank", "#f0a860")
    # the chest: boards, iron bands, a gold lock, a rounded lid
    x0, y0 = 17, -15
    v.box(x0, y0 + W // 2, 0, x0 + 14, y0 + 10 + W // 2, 8, "plank", "#e09450")
    v.box(x0 + 1, y0 + 1 + W // 2, 8, x0 + 13, y0 + 9 + W // 2, 10, "plank", "#d68a48")
    v.box(x0, y0 + W // 2, 7, x0 + 14, y0 + 10 + W // 2, 8, "beam", DARKWOOD)
    for x in (x0 + 2, x0 + 10):
        v.box(x, y0 + W // 2, 0, x + 2, y0 + 10 + W // 2, 8, "metal", "#8a8890")
        v.box(x, y0 + 1 + W // 2, 8, x + 2, y0 + 9 + W // 2, 10, "metal", "#8a8890")
    v.box(x0 + 6, y0 + 10 + W // 2, 5, x0 + 8, y0 + 11 + W // 2, 8, "gold", "#f0c040")
    GB.coil(v, 24, 9 + W // 2, 0, 5.0, turns=3)
    return v


# ---------------------------------------------------------------------------------------------------- assembly

def build():
    v = hull()
    parts = [v]
    parts.append(mainsail().at(m(MAST_X), 0.0, m(BOOM_Z)))
    parts.append(jib().at(m(SPRIT[0]), 0.0, m(SPRIT[1])))
    parts.append(rigging())
    parts.append(gear().at(m(GEAR_X), 0.0, m(DECK_Z)))
    parts.append(K.flag("cross", w=28, h=13, name="pennantMast").at(m(MAST_X + 3), 0.0, m(MAST_TOP + 1.5)))
    for k, side in enumerate((-1, 1)):
        ho = float(half(np.array([20.0]), 10)[0]) + 1.0
        b_ = K.banner("swords", w=12, h=17, notch=3, name="banner%d" % k)
        parts.append(b_.at(m(20), side * (m(ho) + TX), m(RAIL_Z + 1.0), rot=0 if side < 0 else 2))
        ha = float(half(np.array([11.0]), 8)[0]) + 1.0
        parts.append(anchor("anchor%d" % k).at(m(11), side * (m(ha) + TX), m(RAIL_Z - 1.0), rot=0 if side < 0 else 2))
    for q in parts:
        a = q.mesh_arrays()
        print("  part %-12s %6d faces" % (q.name, 0 if a is None else len(a["verts"])))
    ob = V.join(parts, NAME)
    co = np.array([p.co[:] for p in ob.data.vertices])
    print("%s bounds %s .. %s" % (NAME, np.round(co.min(axis=0), 3), np.round(co.max(axis=0), 3)))
    return ob


def deck_meta():
    """What the game needs to know (metres, Blender axes; the game turns y round)."""
    return dict(
        capacity=dict(troops=len(SLOTS_MAIN), heroes=0),
        main=[[round(c, 3) for c in s] for s in SLOTS_MAIN],
        gate=dict(x=round(m((GATE[0] + GATE[1]) / 2.0), 3), y=round(m(HW), 3), z=round(m(DECK_Z), 3), width=round(m(GATE[1] - GATE[0] - 1), 3)),
        hull=dict(x0=m(X0 - 2), x1=m(X1 + 1), half_beam=round(m(HW + 1), 3), draught=round(-m(KEEL), 3), rail=m(RAIL_Z), mast=m(MAST_TOP + 7),
                  top=m(DECK_Z + CABIN_H + 1)),
        sail=dict(x0=round(m(PEAK[0] - 4), 3), x1=round(m(SPRIT[0] + 2), 3), half=0.6, z0=round(m(SPRIT[1] - 2), 3)),
        plank=dict(mesh=PLANK, length=4.0))


def write_inl(meta):
    """Source/SovereignRealms/VLScoutBoatDeck.inl: the same numbers for the game, in Unreal's centimetres (y turned)."""
    def vec(s):
        return "FVector(%.1ff, %.1ff, %.1ff)" % (s[0] * 100.0, -s[1] * 100.0, s[2] * 100.0)
    g, h, sl = meta["gate"], meta["hull"], meta["sail"]
    lines = ["// Written by Tools/blender/assets/scoutboat.py from the model's own plan: do not edit by hand.",
             "// Where units stand on SM_ScoutBoat (cm, the boat's own space: +X the bow, Z up from the waterline), the entry",
             "// ports in its bulwark and the hull's size. The same names as VLTroopShipDeck.inl (it has one deck: no Fore, no Stern).",
             "#pragma once", "namespace VLScoutBoatDeck", "{",
             "\t// the open deck aft of the mast: five soldiers",
             "\tstatic const FVector Main[] = { %s };" % ", ".join(vec(s) for s in meta["main"]),
             "\t// the entry ports: one each side, at +-GateY (the bulwark's line), their sill on the deck",
             "\tstatic constexpr float GateX = %.1ff, GateY = %.1ff, GateZ = %.1ff, GateWidth = %.1ff;" % (g["x"] * 100, g["y"] * 100, g["z"] * 100, g["width"] * 100),
             "\t// the hull (the bowsprit and the boom apart): from StemX to SternX along it, HalfBeam each side, Draught under the",
             "\t// water, RailZ the bulwark's top, TopZ the cabin's roof, MastZ the masthead",
             "\tstatic constexpr float SternX = %.1ff, StemX = %.1ff, HalfBeam = %.1ff, Draught = %.1ff, RailZ = %.1ff, TopZ = %.1ff, MastZ = %.1ff;"
             % (h["x0"] * 100, h["x1"] * 100, h["half_beam"] * 100, h["draught"] * 100, h["rail"] * 100, h["top"] * 100, h["mast"] * 100),
             "\t// the sails, the mast and the bowsprit over the hull, as a box (the pointer's): SailX0 .. SailX1 along it, SailHalf each side, from SailZ0 up",
             "\tstatic constexpr float SailX0 = %.1ff, SailX1 = %.1ff, SailHalf = %.1ff, SailZ0 = %.1ff;" % (sl["x0"] * 100, sl["x1"] * 100, sl["half"] * 100, sl["z0"] * 100),
             "\tstatic constexpr float PlankLength = %.1ff;      // SM_TroopShip_Gangplank, from its pivot along +X" % (meta["plank"]["length"] * 100),
             "}", ""]
    path = INL or os.path.join(V.ROOT, "Source", "SovereignRealms", "VLScoutBoatDeck.inl")
    with open(path, "w", newline="\n") as f:
        f.write("\n".join(lines))
    print("wrote", path)


# ---------------------------------------------------------------------------------------------------- previews

def crew():
    """Stand-ins for the units at every place (previews only): a block the size of a unit's capsule, 0.8 m across and
    1.7 m tall, so the deck's room can be judged."""
    import bpy
    obs = []
    mt = bpy.data.materials.new("Crew")
    mt.use_nodes = True
    mt.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = (0.75, 0.68, 0.5, 1)
    for (x, y, z) in SLOTS_MAIN:
        bpy.ops.mesh.primitive_cube_add(size=1.0, location=(x, y, z + 0.85))
        o = bpy.context.active_object
        o.scale = (0.6, 0.6, 1.7)
        o.data.materials.append(mt)
        obs.append(o)
    return obs


def preview(tag, **kw):
    if NO_RENDER or (VIEWS and tag not in VIEWS):
        return
    path = os.path.join(V.PREVIEWS, "%s_%s.png" % (TASK, tag))
    kw.setdefault("samples", SAMPLES)
    GB.CPU = True                                              # (the GPU is the editor's)
    GB.render(path, **kw)


def make_lod(voxel=0.125):
    """LOD 1 at the hull's own voxel, with voxel_lods.py's rebuild (as the troop ship's)."""
    p = os.path.join(HERE, "voxel_lods.py")
    ns = {"__file__": p, "__name__": "voxel_lods"}
    exec(compile(open(p).read().replace("\nmain()\n", "\n"), p, "exec"), ns)
    src = ns["read"](os.path.join(V.MESHES, NAME + ".gltf"))
    lob, tris = ns["rebuild"](NAME, voxel, 1, src, ns["TOL"]["buildings"])
    file = "%s_L1.gltf" % NAME
    V.export_gltf(lob, path=os.path.join(ns["OUT"], file), collision="none", extra=dict(lod_of=NAME, voxel=voxel, triangles=tris))
    bp = os.path.join(ns["OUT"], "lods.json")
    book = json.load(open(bp)) if os.path.exists(bp) else {}
    book[NAME] = dict(set="buildings", triangles=len(src[0]), levels=[dict(level=1, file=file, voxel=voxel, triangles=tris,
                      slots=[mt.name.replace("Vox_", "") for mt in lob.data.materials])])
    with open(bp, "w") as fh:
        json.dump(book, fh, indent=1)
    print("LOD %s: %d -> %d triangles" % (NAME, len(src[0]), tris))


def main():
    V.reset_scene()
    meta = deck_meta()
    ob = build()
    print("faces", ob["voxel_faces"])
    V.export_gltf(ob, collision="none", extra=dict(deck=meta))
    write_inl(meta)
    if NO_RENDER:
        if "--lod" in ARGS:
            make_lod()
        return
    GB.sea()
    # "ref": the picture's own view (the port side, a little from above, the bow to the left)
    preview("ref", target=(1.0, 0, 4.6), az=168, el=14, dist=34, lens=50, res=(1280, 860), sun_az=150, sun_el=34)
    preview("three", target=(1.0, 0, 4.0), az=35, el=24, dist=34, lens=50, res=(1280, 860), sun_az=-130, sun_el=30)
    preview("front", target=(0, 0, 4.5), az=90, el=8, dist=30, lens=50, res=(1280, 860), sun_az=-150, sun_el=30)
    preview("play", target=(0, 0, 2.0), az=28, el=48, dist=150, lens=50, res=(1280, 860), sun_az=-130, sun_el=35)
    men = crew()
    preview("deck", target=(-1.0, 0, 2.0), az=205, el=50, dist=20, lens=50, res=(1280, 860), sun_az=150, sun_el=40)
    if "--lod" in ARGS:
        make_lod()                                             # (last: it clears the scene)


if __name__ == "__main__":
    main()
