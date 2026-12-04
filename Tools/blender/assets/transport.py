"""transport: the Hulk, a broad, deep transport that holds twice the troop ship's soldiers and sails slower (the owner's
picture, 2026-12-01: C:/Dev/SR-batch-1201/transport_reference.png; the game: AVLTroopShip of kind Transport).

  SM_Transport   a voxel hulk in the troop ship's art language and scale (12.5 cm hull voxels): 22.75 m of hull (24 m
                 over the stem's lantern and the rudder), 7 m in the beam (7.9 m over the shields), 16 m from the
                 waterline to the masthead pennant. The troop ship is 22.5 m by 6 m: this one is a metre broader, bluff
                 at both ends, and its main deck runs from the stern castle to the bow.
                 * the hull: reddish-brown timber strakes with a dark strake every third, wales, iron straps with
                   rivets, a course of mossy stone at the waterline; round shields hung outside the bulwark each side;
                 * the MAIN DECK, 1.5 m above the water (the troop ship's height: the same gangplank), 16 m long and
                   6.5 m wide inside a bulwark with small merlons: twenty-four soldiers aft of the mast and twenty-four
                   before it, in rows of six; at the bow a hatch, barrels and a rack of spears;
                 * TWO ENTRY PORTS in the bulwark each side, 1.75 m wide, between two posts with a lantern: one aft of
                   the mast (where the troop ship's is) and one before it, 6.25 m apart. The game lays a gangplank
                   (SM_TroopShip_Gangplank) from each of the two on the land's side, and the soldiers come off by both;
                 * the STERN CASTLE, a raised deck 2.25 m above the main deck with a battlement: lit windows in its
                   sides, its front and the transom, a door from the main deck, steep stairs up to it, two lanterns on
                   posts, the flagpole with the realm's tree, the rudder. The heroes stand here;
                 * lanterns on posts along the rail, on stone blocks; the stem with an iron-banded head and a lantern
                   hung from it;
                 * one mast with a fighting top and its lantern; a yard and a cream square sail 8.5 m wide in narrow
                   cloths, a green banner down its middle with the realm's gold tree, hanging below the foot to a
                   point; rope rigging: forestay, backstays, shrouds, braces, lifts, sheets; a green pennant with a
                   gold star at the masthead;
                 * green banners with a gold saltire on the castle's sides and on each bow.

Pivot: the middle of the hull's length and beam on the WATERLINE (z = 0 is the water; it draws 1.125 m), long axis X,
bow +X, as the troop ship's. No collision. The sail, the banners and the flags are cloth (slot "cloth": they sway, and
the enemy's are red, as the troop ship's).

Where units stand, where the entry ports are and how big the hull is go to the mesh's sidecar (SM_Transport.json:
"deck") and, for the game, to Source/SovereignRealms/VLTransportDeck.inl (written here: do not edit it by hand;
--inl PATH writes it elsewhere, e.g. into a worktree).

Run:  blender -b --factory-startup --python Tools/blender/assets/transport.py -- [--no-render] [--views=a,b] [--samples N] [--lod] [--inl PATH]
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
import boat as GB           # the grain ship's pieces: barrels, sacks, rope coils, turned(), the preview render

ARGS = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
NO_RENDER = "--no-render" in ARGS
VIEWS = [n for a in ARGS if a.startswith("--views=") for n in a.split("=", 1)[1].split(",")]
SAMPLES = int(ARGS[ARGS.index("--samples") + 1]) if "--samples" in ARGS else 16
INL = ARGS[ARGS.index("--inl") + 1] if "--inl" in ARGS else None
TASK = "transport"
NAME = "SM_Transport"
PLANK = "SM_TroopShip_Gangplank"

VX = 0.125
TX = V.TEXEL

# colours: the picture's reddish-brown timber with dark strakes, its iron, its pale stone
IRON = GB.IRON
STUD = GB.STUD
PLATE = GB.PLATE
RIG = GB.RIG
SACKS = GB.SACKS
STONES = GB.STONES
STRAKES = ["#d08456", "#c27446", "#da9062", "#b86a40", "#cc7e50", "#c07244"]
DARKSTRAKE = ["#93583a", "#864e32", "#9c6040"]
DECK = ["#ffc890", "#f4b67a", "#fcc088", "#eaaa6e", "#ffd09a"]
DARKWOOD = "#8f5636"
WOOD_T = "#e0a06a"
POSTWOOD = "#d08a58"
MERLON = "#9a968e"

# the plan, in voxels of 12.5 cm about the pivot (x along the ship, bow +x; z up from the waterline)
X0, X1 = -90, 92               # the transom .. the bow's tip
HW = 28.0                      # the half beam
KEEL = -9                      # the bottom (1.125 m under the water)
DECK_Z = 12                    # the main deck's top (1.5 m above the water)
RAIL_Z = 19                    # the bulwark's top amidships (exclusive)
CASTLE_X = -52                 # the stern castle's front wall (it covers x < this)
CASTLE_Z = 30                  # its raised deck's top
PARAPET = 6                    # the castle's battlement: this high, its merlons 3 more
GATE = (-22, -8)               # the after entry ports in the bulwark, both sides (x0, x1): the troop ship's
GATE2 = (28, 42)               # the fore entry ports, both sides
MAST_X = 4                     # the mast: x 4..10, y -3..3 (75 cm square; a metre square below the yard's height)
MAST_TOP = 118
NEST_Z = 97                    # the fighting top's floor
YARD_Z = 86                    # the yard's underside
BRACE = -12.0                  # the yard and sail braced round this far (degrees about Z)
SAIL_W2, SAIL_H, SAIL_TAIL = 68, 104, 16      # the sail (6.25 cm voxels): its half width, its depth, the banner's tail
STEM_Z = 40                    # the top of the stem's head
OX, OY, OZ = 98, 38, 10        # the hull grid's voxel that is the pivot
NX, NY, NZ = 214, 76, 146

# where the units stand (metres about the pivot, Blender axes; z the deck they stand on)
m = lambda q: q * VX
COLS = [0.5, -0.5, 1.5, -1.5, 2.5, -2.5]                   # y, the middle first
AFT_ROWS = [-0.9, -2.1, -3.3, -4.5]                        # x of each row aft of the mast, the foremost first
FORE_ROWS = [5.9, 4.7, 3.5, 2.3]                           # ... and before it, the foremost first
SLOTS_MAIN = [(x, y, m(DECK_Z)) for x in AFT_ROWS for y in COLS]
SLOTS_FORE = [(x, y, m(DECK_Z)) for x in FORE_ROWS for y in COLS]
SLOTS_STERN = [(-8.0, 0.9, m(CASTLE_Z)), (-8.0, -0.9, m(CASTLE_Z)), (-9.3, 1.9, m(CASTLE_Z)), (-9.3, -1.9, m(CASTLE_Z))]

LAMPS = (6, 54)                  # the lantern posts on the rail, both sides (x)


def B(v, x0, y0, z0, x1, y1, z1, mat, color=None):
    """A box in the hull grid, in voxels about the pivot."""
    v.box(OX + x0, OY + y0, OZ + z0, OX + x1, OY + y1, OZ + z1, mat, color)


def half(x, z):
    """The hull's half beam (voxels) at x (a voxel's middle) and height z: a round stern, full for most of its length,
    a bluff round bow; narrower at the bottom (the flare)."""
    x = np.asarray(x, float)
    st = np.clip((X0 + 20.0 - x) / 20.0, 0, 1)
    hw = HW - 10.0 * st ** 2.2
    bw = np.clip((x - 40.0) / (X1 - 40.0), 0, 1)
    hw = np.where(x > 40, HW * np.clip(1 - bw ** 2.4, 0, 1) ** 0.6, hw)
    return hw * (0.66 + 0.34 * np.clip((np.asarray(z, float) + 9.0) / 15.0, 0, 1))


def keel(x):
    """The bottom: it rises into the forefoot at the bow and a little under the transom."""
    return KEEL + np.clip((x - (X1 - 30.0)) / 30.0, 0, 1) ** 1.6 * 13.0 + np.clip((X0 + 10.0 - x) / 10.0, 0, 1) * 4.0


def deck_z(x):
    """The top of the deck along the ship."""
    return np.where(x < CASTLE_X, CASTLE_Z, DECK_Z)


def sheer(x):
    """The bulwark rises round the bow to the stem."""
    return np.round(np.clip((x - 58.0) / 34.0, 0, 1) ** 1.5 * 7.0)


def top(x):
    """The top (exclusive) of the bulwark, or of the castle's battlement, between the merlons."""
    return np.where(x < CASTLE_X, CASTLE_Z + PARAPET, RAIL_Z + sheer(x))


STRAPS = [X0 + 3, CASTLE_X - 3, -38, GATE[0] - 3, GATE[1] + 1, 14, GATE2[0] - 3, GATE2[1] + 1, 58, 76]      # the iron straps (their aft edge)


def hull():
    v = Vox(NX, NY, NZ, VX, origin=(OX, OY, OZ), name="hull", seed=2)
    X, Y, Z = v.grid()
    xs, ys, zs = X - OX + 0.5, np.abs(Y - OY + 0.5), Z - OZ
    yi = Y - OY
    hw = half(xs, zs)
    inx = (xs > X0) & (xs < X1)
    kb = keel(xs)
    tp = top(xs)
    dk = deck_z(xs)
    castle = xs < CASTLE_X
    gate = ((xs > GATE[0]) & (xs < GATE[1])) | ((xs > GATE2[0]) & (xs < GATE2[1]))
    # the merlons: big ones round the castle (along the sides by x, across the transom by y), small ones on the bulwark
    transom = xs < X0 + 2
    side_merlon = np.where(castle, ((X - OX - X0) // 5) % 2 == 0, ((X - OX - CASTLE_X) % 8) < 3)
    tr_merlon = transom & (((yi + 40) // 5) % 2 == 0)
    merlon = np.where(transom, tr_merlon, side_merlon)
    tpm = tp + np.where(castle, 3, 2) * merlon.astype(int)
    body = inx & (ys <= hw) & (zs >= kb)
    solid = body & (zs < dk)
    wall = body & (zs >= dk) & (zs < tpm) & ((ys > hw - 2.0) | transom)
    wall &= ~(gate & (zs >= DECK_Z))                                                 # the entry ports
    shell = solid | wall
    # ---- timber strakes: two voxels high, planks about a metre long with staggered butts; every third strake dark
    v.where(shell, "plank")
    strake = np.array([V.rgb(c) for c in STRAKES], np.uint8)
    k = ((zs // 2) * 3 + (X + (zs // 2) * 5) // 9) % len(STRAKES)
    v.c[shell] = strake[k[shell]]
    dark = shell & ((zs // 2) % 3 == 1) & (zs < tp)
    dkc = np.array([V.rgb(c) for c in DARKSTRAKE], np.uint8)
    kk = ((X + (zs // 2) * 5) // 9) % len(DARKSTRAKE)
    v.c[dark] = dkc[kk[dark]]
    # ---- the stone course at the waterline, chunky and mossy
    st = shell & (zs < 3)
    v.where(st, "stone")
    stc = np.array([V.rgb(c) for c in STONES], np.uint8)
    ks = ((X + (zs // 3) * 2) // 4 + zs // 3) % len(STONES)
    v.c[st] = stc[ks[st]]
    # ---- the decks: boards along the ship, two voxels wide, each its own shade
    dkm = solid & (zs == dk - 1) & (ys <= hw - 2.0)
    dc = np.array([V.rgb(c) for c in DECK], np.uint8)
    kd = ((Y // 2) * 3 + (X + (Y // 2) * 7) // 12) % len(DECK)
    v.where(dkm, "plank")
    v.c[dkm] = dc[kd[dkm]]
    # ---- one voxel outside the planking: the wales, the straps
    out1 = inx & (ys > hw) & (ys <= hw + 1.0) & (zs >= kb) & (zs < tp)
    out2 = inx & (ys > hw + 1.0) & (ys <= hw + 2.0) & (zs >= kb) & (zs < tp)
    v.where(out1 & ((zs == 3) | (zs == 4)), "beam", DARKWOOD)                       # the wale over the stone
    v.where(out1 & ((zs == DECK_Z - 1) | (zs == DECK_Z)), "beam", DARKWOOD)         # the wale at the deck
    v.where(out1 & castle & ((zs == CASTLE_Z - 2) | (zs == CASTLE_Z - 1)), "beam", DARKWOOD)            # ... at the raised deck
    for xp in STRAPS:
        s = out1 & (xs >= xp) & (xs < xp + 2) & (zs >= -1)
        v.where(s, "paint", IRON)
        v.where(out2 & (xs >= xp) & (xs < xp + 1) & (zs >= 0) & (zs % 4 == 1), "paint", STUD)           # rivets
    # the merlons' caps: iron on the castle's, pale stone on the bulwark's; a dark rail between them
    cap = wall & (zs == tpm - 1) & merlon
    v.where(cap & castle, "paint", IRON)
    v.where(cap & ~castle, "paint", MERLON)
    v.where(wall & (zs == tp - 1) & ~merlon, "beam", DARKWOOD)
    v.chunky("stone", cell=4, depth=1, p=0.25, seed=9)
    v.scatter("stone", "mossy_stone", p=0.22, seed=4, region=(0, 0, OZ - 2, NX, NY, OZ + 3))

    # ---- the entry ports: a post each side of them (iron-capped), a lantern on the aft one; a sill plank
    for side in (1, -1):
        y0 = int(HW) - 3 if side > 0 else -int(HW) - 1
        ys0 = int(HW) - 2 if side > 0 else -int(HW) - 1
        for G in (GATE, GATE2):
            for xg in (G[0] - 2, G[1]):
                B(v, xg, y0, DECK_Z, xg + 3, y0 + 4, RAIL_Z + 4, "post", POSTWOOD)
                B(v, xg - 1, y0 - (0 if side > 0 else 1), RAIL_Z + 4, xg + 4, y0 + (5 if side > 0 else 4), RAIL_Z + 5, "paint", IRON)
            K.lantern(v, OX + G[0] - 1, OY + y0 + 2, OZ + RAIL_Z + 5, 4)
            B(v, G[0] + 1, ys0, DECK_Z - 1, G[1], ys0 + 3, DECK_Z, "beam", DARKWOOD)
    # ---- the lantern posts along the rail: a stone block on the bulwark, a short post, a lantern
    for xl in LAMPS:
        hl = int(float(half(np.array([xl + 2.0]), 12)[0]))
        zt = int(float(top(np.array([xl + 2.0]))[0]))
        for side in (1, -1):
            y0 = hl - 3 if side > 0 else -hl - 1
            B(v, xl, y0, DECK_Z, xl + 4, y0 + 4, zt + 1, "post", POSTWOOD)
            B(v, xl - 1, y0 - 1, zt + 1, xl + 5, y0 + 5, zt + 4, "stone", STONES[0])
            B(v, xl + 1, y0 + 1, zt + 4, xl + 3, y0 + 3, zt + 8, "post", POSTWOOD)
            K.lantern(v, OX + xl + 2, OY + y0 + 2, OZ + zt + 8, 4)

    # ---- the stem: a heavy timber rising out of the bow and curving forward, iron-banded, a lantern hung from its head
    s0 = X1 - 5
    for z in range(int(keel(X1 - 1.0)), STEM_Z):
        off = int(round(4.0 * np.clip((z - 14) / float(STEM_Z - 14), 0, 1) ** 2))
        B(v, s0 + off, -2, z, s0 + 5 + off, 2, z + 1, "beam", WOOD_T)
        if z in (8, 18, 28, 35):
            B(v, s0 + off, -3, z, s0 + 6 + off, 3, z + 1, "paint", IRON)
    B(v, s0 + 3, -3, STEM_Z, s0 + 10, 3, STEM_Z + 3, "beam", "#e8ac74")              # its head
    B(v, s0 + 4, -2, STEM_Z + 3, s0 + 9, 2, STEM_Z + 4, "gold", "#f0c040")
    B(v, s0 + 8, -1, STEM_Z - 3, s0 + 14, 1, STEM_Z - 2, "paint", IRON)              # the lantern's bracket
    B(v, s0 + 12, -1, STEM_Z - 5, s0 + 13, 1, STEM_Z - 3, "paint", IRON)
    K.lantern(v, OX + s0 + 13, OY, OZ + STEM_Z - 14, 4)
    hull.stem = (s0 + 6.5, 0, STEM_Z + 2.5)

    # ---- the stern castle: lit windows in its sides, its transom and its front, a door from the main deck
    for (plane, out) in ((OY + int(HW) - 1, 1), (OY - int(HW), -1)):
        for a0 in (X0 + 20, X0 + 30):
            K.window(v, "y", plane, OX + a0, OZ + DECK_Z + 6, w=5, h=7, out=out)
    for a0 in (-14, -3, 9):
        K.window(v, "x", OX + X0, OY + a0, OZ + DECK_Z + 6, w=5, h=7, out=-1)
    K.door(v, "x", OX + CASTLE_X - 1, OY - 4, OZ + DECK_Z, w=8, h=13, out=1)
    K.window(v, "x", OX + CASTLE_X - 1, OY - 19, OZ + DECK_Z + 6, w=6, h=7, out=1)
    K.window(v, "x", OX + CASTLE_X - 1, OY + 8, OZ + DECK_Z + 6, w=5, h=7, out=1)
    # the steep stairs up to it on the port side, with stringers and a hand rail
    n = (CASTLE_Z - DECK_Z) // 2
    for k_ in range(1, n + 1):
        x = CASTLE_X + n - k_
        B(v, x, 17, DECK_Z + 2 * k_ - 1, x + 1, 25, DECK_Z + 2 * k_, "beam", WOOD_T)
        for y in (16, 25):
            B(v, x, y, DECK_Z + 2 * k_ - 3, x + 1, y + 1, DECK_Z + 2 * k_ + 1, "beam", DARKWOOD)
        B(v, x, 16, DECK_Z + 2 * k_ + 5, x + 1, 17, DECK_Z + 2 * k_ + 6, "beam", WOOD_T)
    B(v, CASTLE_X + n - 1, 16, DECK_Z, CASTLE_X + n, 17, DECK_Z + 8, "post", WOOD_T)
    # the railing along its front (open at the stairs' head)
    RZ0 = CASTLE_Z
    xf = CASTLE_X - 1
    B(v, xf, -26, RZ0 + 4, xf + 1, 16, RZ0 + 5, "beam", WOOD_T)
    B(v, xf, -26, RZ0 + 1, xf + 1, 16, RZ0 + 2, "beam", DARKWOOD)
    for y in (-24, -18, -12, -6, 0, 6, 12, 15):
        B(v, xf, y, RZ0, xf + 1, y + 1, RZ0 + 6, "post", POSTWOOD)
    # the two stern lanterns on posts at the transom's quarters
    for y in (-13, 13):
        B(v, X0 + 3, y - 1, RZ0, X0 + 5, y + 1, RZ0 + 17, "post", POSTWOOD)
        K.lantern(v, OX + X0 + 4, OY + y, OZ + RZ0 + 17, 6)
    # the flagpole at the taffrail
    B(v, X0 + 7, -1, RZ0, X0 + 9, 1, RZ0 + 46, "post", WOOD_T)
    B(v, X0 + 6, -2, RZ0 + 46, X0 + 10, 2, RZ0 + 47, "gold", "#f0c040")
    B(v, X0 + 7, -1, RZ0 + 9, X0 + 9, 1, RZ0 + 10, "paint", IRON)
    hull.flag = (X0 + 9, 0, RZ0 + 31)
    # the rudder on the sternpost
    B(v, X0 - 3, -1, KEEL + 3, X0 + 1, 1, DECK_Z + 3, "beam", DARKWOOD)
    B(v, X0 - 4, -1, KEEL + 3, X0 - 3, 1, 4, "beam", DARKWOOD)
    for z in (-4, 3, 10):
        B(v, X0 - 3, -2, z, X0 + 2, 2, z + 1, "paint", IRON)

    # ---- the mast, its step, its bands, the fighting top and the cap
    B(v, MAST_X - 4, -7, DECK_Z, MAST_X + 10, 7, DECK_Z + 3, "beam", DARKWOOD)
    for (x, y) in ((MAST_X - 4, -7), (MAST_X + 9, -7), (MAST_X - 4, 6), (MAST_X + 9, 6)):
        B(v, x, y, DECK_Z + 2, x + 1, y + 1, DECK_Z + 3, "paint", STUD)
    B(v, MAST_X - 1, -4, DECK_Z, MAST_X + 7, 4, YARD_Z - 26, "post", WOOD_T)         # the lower mast, a metre square
    B(v, MAST_X, -3, YARD_Z - 26, MAST_X + 6, 3, MAST_TOP, "post", WOOD_T)
    for z in (DECK_Z + 8, 34, 48):
        B(v, MAST_X - 2, -5, z, MAST_X + 8, 5, z + 1, "paint", IRON)
        B(v, MAST_X + 2, -6, z, MAST_X + 4, -5, z + 1, "paint", STUD)
        B(v, MAST_X + 2, 5, z, MAST_X + 4, 6, z + 1, "paint", STUD)
    B(v, MAST_X - 2, -5, YARD_Z - 27, MAST_X + 8, 5, YARD_Z - 25, "beam", DARKWOOD)  # the hounds, where it steps in
    for z in (74, 108, 114):
        B(v, MAST_X - 1, -4, z, MAST_X + 7, 4, z + 1, "paint", IRON)
    B(v, MAST_X - 1, -4, YARD_Z - 1, MAST_X + 7, 4, YARD_Z, "paint", RIG[1])          # the parrel holding the yard
    B(v, MAST_X - 1, -4, YARD_Z + 4, MAST_X + 7, 4, YARD_Z + 5, "paint", RIG[1])
    # the fighting top: a floor on brackets, a tub of dark boards with a pale rail, a lantern on its after corner
    nx0, nx1, ny = MAST_X - 8, MAST_X + 14, 11
    for k_ in range(3):
        B(v, MAST_X - 1 - k_ * 2, -4 - k_ * 2, NEST_Z - 3 + k_, MAST_X + 7 + k_ * 2, 4 + k_ * 2, NEST_Z - 2 + k_, "beam", DARKWOOD)
    B(v, nx0, -ny, NEST_Z, nx1, ny, NEST_Z + 1, "plank", DECK[1])
    for (x0, x1, y0, y1) in ((nx0, nx1, -ny, -ny + 1), (nx0, nx1, ny - 1, ny), (nx0, nx0 + 1, -ny, ny), (nx1 - 1, nx1, -ny, ny)):
        B(v, x0, y0, NEST_Z + 1, x1, y1, NEST_Z + 6, "plank", STRAKES[3])
        B(v, x0, y0, NEST_Z + 3, x1, y1, NEST_Z + 4, "plank", DARKSTRAKE[0])
        B(v, x0, y0, NEST_Z + 6, x1, y1, NEST_Z + 7, "beam", WOOD_T)
    for (x, y) in ((nx0, -ny), (nx1 - 1, -ny), (nx0, ny - 1), (nx1 - 1, ny - 1)):
        B(v, x, y, NEST_Z, x + 1, y + 1, NEST_Z + 8, "post", POSTWOOD)
        B(v, x, y, NEST_Z + 8, x + 1, y + 1, NEST_Z + 9, "paint", IRON)
    K.lantern(v, OX + nx0 + 3, OY + ny - 4, OZ + NEST_Z + 1, 4)
    B(v, MAST_X - 1, -4, MAST_TOP, MAST_X + 7, 4, MAST_TOP + 2, "beam", DARKWOOD)     # the cap
    B(v, MAST_X + 2, -1, MAST_TOP + 2, MAST_X + 4, 1, MAST_TOP + 12, "post", WOOD_T)
    B(v, MAST_X + 1, -2, MAST_TOP + 12, MAST_X + 5, 2, MAST_TOP + 13, "gold", "#f0c040")
    return v


# ---------------------------------------------------------------------------------------------------- the cloth

def big(pattern, k):
    """A pixel emblem (rows of '.' and 'T') with every pixel k x k."""
    return ["".join(ch * k for ch in row) for row in pattern for _ in range(k)]


def sail():
    """The square sail (6.25 cm voxels): cream canvas in narrow cloths sewn side by side, a bolt rope round it,
    billowing forward (+x), and down its middle a green banner with the realm's gold tree that hangs below the sail's
    foot to a point. Origin: the middle of its head, on the yard's front face."""
    W2, H, TAIL = SAIL_W2, SAIL_H, SAIL_TAIL
    v = Vox(30, 2 * W2 + 8, H + TAIL + 10, TX, origin=(0, W2 + 4, H + TAIL), name="sail", seed=3)
    yy = np.arange(2 * W2) + 0.5 - W2
    bel = np.clip(1 - (yy / W2) ** 2, 0, 1) ** 0.7
    dep = np.zeros((2 * W2, H + TAIL), int)
    for j in range(H + TAIL):
        up = 0.55 + 0.45 * math.sin(math.pi * min(j, H - 1) / float(H - 1)) ** 0.6     # (fuller in the middle of its height)
        dep[:, j] = np.round(7.0 * bel * up)
    cloth = ["#f1e3bd", "#e8d8ac", "#f5ebcd", "#e2d0a2", "#eddfb8", "#e6d6aa"]
    emb = big(K.EMBLEMS["tree"], 3)
    BW = 20                                                    # the banner's half width
    ex0, ey0 = -len(emb[0]) / 2.0, 16
    for i in range(2 * W2):
        yc = yy[i]
        for j in range(H + TAIL):
            ab = abs(yc)
            if j >= H:                                         # the banner's tail below the foot
                k = j - H
                lim = BW * (1.0 - (k + 1) / float(TAIL + 1))
                if ab >= lim:
                    continue
                col = "banner_dark" if (i * 7 + j * 3) % 11 == 0 else "banner"
            elif ab < BW and j >= 2:                           # the banner on the sail
                col = "banner_dark" if (i * 7 + j * 3) % 11 == 0 else "banner"
                pj, pi = j - ey0, int(math.floor(yc - ex0))
                if 0 <= pj < len(emb) and 0 <= pi < len(emb[pj]) and emb[pj][pi] != ".":
                    col = "gold_light" if (pj // 3 + pi // 3) % 5 == 0 else "gold"
            else:
                q = int(yc + W2)
                col = cloth[(q // 6 * 5 + (j // 26) * 2) % len(cloth)]
                if q % 6 == 0:
                    col = "#cdb98c"                            # the seams between the cloths
                elif j % 26 == 0 and (q // 6) % 2 == 0:
                    col = "#d6c398"                            # where two lengths meet
                if i == 0 or i == 2 * W2 - 1 or j == 0 or j == H - 1:
                    col = "#c2a878"                            # the bolt rope round it
            z = H + TAIL - 1 - j
            d0 = dep[i, j]
            lo = min(d0, dep[max(i - 1, 0), j], dep[min(i + 1, 2 * W2 - 1), j], dep[i, max(j - 1, 0)], dep[i, min(j + 1, H + TAIL - 1)])
            for x in range(lo, d0 + 1):
                v.box(13 + x, i + 4, z, 14 + x, i + 5, z + 1, "paint", col)
    # the yard it hangs from: a squared spar with iron ends and rope lashings, on the mast's front face
    zy = H + TAIL
    v.box(6, 0, zy, 13, 2 * W2 + 8, zy + 7, "beam", "#b97848")
    for y in (0, 2 * W2 + 6):
        v.box(5, y, zy - 1, 14, y + 2, zy + 8, "metal", "#8a8890")
    for y in range(12, 2 * W2 - 4, 22):
        v.box(5, y, zy - 1, 14, y + 2, zy + 8, "wool", RIG[0])
    v.hang(region=(0, 0, 0, v.n[0], v.n[1], zy))               # (the cloth only, not the yard)
    t = GB.turned(v, BRACE, "sail")
    a = math.radians(BRACE)
    rot = lambda x, y: (x * math.cos(a) - y * math.sin(a), x * math.sin(a) + y * math.cos(a))
    # (in hull voxels about the mast's middle): the yard's ends and the foot's corners, turned with it
    sail.yard_ends = [rot(4.75, sy * (W2 + 3) / 2.0) for sy in (1, -1)]
    sail.corners = [rot((13 + dep[0, H - 1]) / 2.0, sy * (W2 - 1) / 2.0) + (H / 2.0,) for sy in (1, -1)]
    return t


def shield(kind, name):
    """A round shield 75 cm across hung on the bulwark (6.25 cm voxels), facing -Y: a pale rim, an iron ring, a gold
    middle (the picture's). Origin: its middle, on its back."""
    v = Vox(12, 3, 12, TX, origin=(6, 3, 6), name=name)
    mid = ("#e9a23c", "#f0b648", "#dd942e")[kind % 3]
    for i in range(12):
        for k in range(12):
            d = math.hypot(i + 0.5 - 6, k + 0.5 - 6)
            if d > 6.1:
                continue
            c = "#e4dccb" if d > 4.6 else ("#8e8c94" if d > 3.4 else mid)
            if d > 4.6 and (i + k) % 5 == 0:
                c = "#cfc6b2"
            v.box(i, 1, k, i + 1, 3, k + 1, "paint", c)
    v.box(5, 0, 5, 7, 1, 7, "gold", "#f0c040")
    return v


# ---------------------------------------------------------------------------------------------------- rope

def rigging():
    """The rope (6.25 cm voxels, about 11 cm thick, two strands): the forestay to the stem's head, backstays, three
    shrouds a side, the yard's lifts and braces, the sail's sheets. Ends in hull voxels (12.5 cm) about the pivot."""
    zmin = 14
    nx, ny, nz = 400, 180, (MAST_TOP + 6 - zmin) * 2
    org = (190, 90, -2 * zmin)
    v = Vox(nx, ny, nz, TX, origin=org, name="rigging", seed=8)
    cols = [V.rgb(c) for c in RIG]
    oi = np.array(org, float)
    off = np.array([(dx, dy, dz) for dx in range(4) for dy in range(4) for dz in range(4)])

    def rope(a, b, sag=0.0, r=0.95):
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

    mt = (MAST_X + 3, 0, MAST_TOP - 2)
    rope(mt, hull.stem, 0.8)                                                            # the forestay to the stem's head
    for sy in (1, -1):
        rope(mt, (X0 + 4.0, sy * 13.0, CASTLE_Z + 12.0), 1.2)                            # backstays to the stern lanterns' posts
        top_ = (MAST_X + 3, sy * 4.5, NEST_Z - 2)
        for xs_ in (-30.0, -2.0, 28.0):
            rope(top_, (xs_, sy * (HW - 0.8), RAIL_Z - 0.5), 0.2)                        # shrouds to the bulwark
    for k_, sy in enumerate((1, -1)):
        ex, ey = sail.yard_ends[k_]
        ye = (MAST_X + 3 + ex, ey, YARD_Z + 2.0)
        rope(ye, (CASTLE_X - 2.0, sy * 14.0, CASTLE_Z + 5.0), 2.0)                       # braces aft to the castle's rail
        rope(ye, (MAST_X + 3, sy * 2.0, MAST_TOP - 6), 0.0, r=0.75)                      # the yard's lifts
        cx_, cy_, cz_ = sail.corners[k_]
        rope((MAST_X + 3 + cx_, cy_, YARD_Z - cz_ + 0.5), (GATE[1] + 1.5, sy * (HW - 1.5), RAIL_Z + 4.0), 0.6)      # sheets, to the entry ports' fore posts
    return v


# ---------------------------------------------------------------------------------------------------- the deck's gear

GEAR_X = 53                    # the gear's grid starts here (hull voxels): before the foremost row of soldiers


def gear():
    """At the bow, on the main deck (6.25 cm voxels): a hatch with a ladder down, barrels, sacks, rope and a rack of
    spears. Nothing where the soldiers stand. Origin: the ship's middle line at x = GEAR_X hull voxels, on the deck's
    top."""
    L, W = 58, 96
    v = Vox(L, W, 60, TX, origin=(0, W // 2, 0), name="gear", seed=6)
    o = lambda x, y: (x, y + W // 2)
    # the hatch, open: a coaming, the dark of the hold, a ladder down it
    hx0, hy0, hx1, hy1 = 22, 2, 46, 26
    v.box(hx0, hy0 + W // 2, 0, hx1, hy1 + W // 2, 3, "beam", DARKWOOD)
    v.box(hx0 + 2, hy0 + 2 + W // 2, 0, hx1 - 2, hy1 - 2 + W // 2, 3, "paint", "#2c1e16")
    for j in (hy0 + 6, hy1 - 8):
        v.box(hx0 + 2, j + W // 2, 2, hx1 - 2, j + 2 + W // 2, 3, "beam", WOOD_T)
    for i in range(hx0 + 4, hx1 - 3, 4):
        v.box(i, hy0 + 6 + W // 2, 2, i + 2, hy1 - 6 + W // 2, 3, "beam", "#c88a58")
    for (x, y) in ((hx0, hy0), (hx1 - 2, hy0), (hx0, hy1 - 2), (hx1 - 2, hy1 - 2)):
        v.box(x, y + W // 2, 3, x + 2, y + W // 2 + 2, 4, "paint", IRON)
    # port side: the rack of spears along the bulwark, three barrels, a sack
    rx0, rx1, ry = 6, 28, -42
    for x in (rx0, rx1 - 2):
        v.box(x, ry + W // 2, 0, x + 2, ry + W // 2 + 3, 20, "post", POSTWOOD)
    for z in (6, 17):
        v.box(rx0, ry + W // 2 + 1, z, rx1, ry + W // 2 + 3, z + 2, "beam", DARKWOOD)
    for x in range(rx0 + 3, rx1 - 3, 3):
        v.box(x, ry + W // 2 + 3, 0, x + 1, ry + W // 2 + 4, 34, "beam", "#e8b480")
        v.box(x, ry + W // 2 + 3, 34, x + 1, ry + W // 2 + 4, 38, "paint", "#a9adb4")
        v.box(x, ry + W // 2 + 3, 38, x + 1, ry + W // 2 + 4, 39, "paint", "#d8dce2")
    GB.barrel(v, *o(12, -26), 0, seed=3)
    GB.barrel(v, *o(26, -24), 0, seed=5)
    GB.barrel(v, *o(20, -11), 0, seed=7)
    GB.sack(v, *o(37, -22), 0, 4.2, 3.8, SACKS[3])
    # starboard side: a coil of rope, a sack lying by the hatch
    GB.coil(v, *o(10, 34), 0, 5.0)
    GB.sack_lying(v, *o(12, 14), 0, "x", SACKS[1], length=5.5, fat=4.0, end=-1)
    return v


# ---------------------------------------------------------------------------------------------------- assembly

def build():
    v = hull()
    parts = [v]
    s = sail()
    parts.append(s.at(m(MAST_X + 3), 0.0, m(YARD_Z)))
    parts.append(rigging())
    parts.append(gear().at(m(GEAR_X), 0.0, m(DECK_Z)))
    parts.append(K.flag("star", w=32, h=14, name="pennantMast").at(m(MAST_X + 4), 0.0, m(MAST_TOP + 4)))
    fx, fy, fz = hull.flag
    parts.append(K.flag("tree", w=40, h=24, name="flagStern").at(m(fx), 0.0, m(fz)))
    # banners with a gold saltire on the castle's sides and on each bow
    k = 0
    for (x, w, h, zt) in ((CASTLE_X - 9.5, 14, 24, CASTLE_Z + PARAPET - 1.0), (63.5, 14, 22, RAIL_Z - 1.0)):
        ho = float(half(np.array([x]), 12)[0]) + 1.0
        for side in (-1, 1):
            b_ = K.banner("swords", w=w, h=h, notch=4, name="banner%d" % k)
            parts.append(b_.at(m(x), side * (m(ho) + TX), m(zt), rot=0 if side < 0 else 2))
            k += 1
    # the shields along the bulwark, both sides
    for i, x in enumerate((-45, -34, 0, 19, 48)):
        ho = float(half(np.array([x + 0.5]), 12)[0]) + 1.0
        for side in (-1, 1):
            sh = shield(i + (side > 0), "shield%d%d" % (i, side > 0))
            parts.append(sh.at(m(x + 0.5), side * (m(ho) + 3 * TX), m(DECK_Z + 2.5), rot=0 if side < 0 else 2))
    for q in parts:
        a = q.mesh_arrays()
        print("  part %-12s %6d faces" % (q.name, 0 if a is None else len(a["verts"])))
    ob = V.join(parts, NAME)
    co = np.array([p.co[:] for p in ob.data.vertices])
    print("%s bounds %s .. %s" % (NAME, np.round(co.min(axis=0), 3), np.round(co.max(axis=0), 3)))
    return ob


def deck_meta():
    """What the game needs to know (metres, Blender axes; the game turns y round)."""
    a = math.radians(BRACE)
    sx = abs(math.sin(a)) * SAIL_W2 * TX
    return dict(
        capacity=dict(troops=len(SLOTS_MAIN) + len(SLOTS_FORE), heroes=len(SLOTS_STERN)),
        main=[[round(c, 3) for c in s] for s in SLOTS_MAIN], fore=[[round(c, 3) for c in s] for s in SLOTS_FORE],
        stern=[[round(c, 3) for c in s] for s in SLOTS_STERN],
        gate=dict(x=round(m((GATE[0] + GATE[1]) / 2.0), 3), x2=round(m((GATE2[0] + GATE2[1]) / 2.0), 3), y=round(m(HW), 3), z=round(m(DECK_Z), 3), width=round(m(GATE[1] - GATE[0] - 1), 3)),
        hull=dict(x0=m(X0 - 4), x1=m(X1 + 10), half_beam=round(m(HW + 2) + 3 * TX, 3), draught=round(-m(KEEL), 3), rail=m(RAIL_Z), mast=m(MAST_TOP + 13),
                  top=m(CASTLE_Z + PARAPET + 3)),
        sail=dict(x0=round(m(MAST_X) - sx - 0.2, 3), x1=round(m(MAST_X + 6) + sx + 1.2, 3), half=round(SAIL_W2 * TX + 0.2, 3),
                  z0=round(m(YARD_Z) - (SAIL_H + SAIL_TAIL) * TX, 3)),
        plank=dict(mesh=PLANK, length=4.0))


def write_inl(meta):
    """Source/SovereignRealms/VLTransportDeck.inl: the same numbers for the game, in Unreal's centimetres (y turned)."""
    def vec(s):
        return "FVector(%.1ff, %.1ff, %.1ff)" % (s[0] * 100.0, -s[1] * 100.0, s[2] * 100.0)
    lines = ["// Written by Tools/blender/assets/transport.py from the model's own plan: do not edit by hand.",
             "// Where units stand on SM_Transport (cm, the ship's own space: +X the bow, Z up from the waterline), the entry",
             "// ports in its bulwark and the hull's size. The same names as VLTroopShipDeck.inl.", "#pragma once", "namespace VLTransportDeck", "{"]
    for (name, key, note) in (("Main", "main", "the main deck, aft of the mast: soldiers"), ("Fore", "fore", "the main deck before the mast: archers first"),
                              ("Stern", "stern", "the stern castle: the heroes")):
        lines.append("\t// %s" % note)
        lines.append("\tstatic const FVector %s[] = { %s };" % (name, ", ".join(vec(s) for s in meta[key])))
    g, h, sl = meta["gate"], meta["hull"], meta["sail"]
    lines += ["\t// the entry ports: TWO each side, at GateX (aft of the mast) and Gate2X (before it), at +-GateY (the bulwark's",
              "\t// line), their sills on the main deck: a gangplank from each on the land's side",
              "\tstatic constexpr float GateX = %.1ff, Gate2X = %.1ff, GateY = %.1ff, GateZ = %.1ff, GateWidth = %.1ff;"
              % (g["x"] * 100, g["x2"] * 100, g["y"] * 100, g["z"] * 100, g["width"] * 100),
              "\t// the hull: from StemX to SternX along it, HalfBeam each side (over the shields), Draught under the water,",
              "\t// RailZ the bulwark's top, TopZ the castle's battlement, MastZ the masthead",
              "\tstatic constexpr float SternX = %.1ff, StemX = %.1ff, HalfBeam = %.1ff, Draught = %.1ff, RailZ = %.1ff, TopZ = %.1ff, MastZ = %.1ff;"
              % (h["x0"] * 100, h["x1"] * 100, h["half_beam"] * 100, h["draught"] * 100, h["rail"] * 100, h["top"] * 100, h["mast"] * 100),
              "\t// the sail and the mast over the hull, as a box (the pointer's): SailX0 .. SailX1 along it, SailHalf each side, from SailZ0 up",
              "\tstatic constexpr float SailX0 = %.1ff, SailX1 = %.1ff, SailHalf = %.1ff, SailZ0 = %.1ff;" % (sl["x0"] * 100, sl["x1"] * 100, sl["half"] * 100, sl["z0"] * 100),
              "\tstatic constexpr float PlankLength = %.1ff;      // SM_TroopShip_Gangplank, from its pivot along +X" % (meta["plank"]["length"] * 100),
              "}", ""]
    path = INL or os.path.join(V.ROOT, "Source", "SovereignRealms", "VLTransportDeck.inl")
    with open(path, "w", newline="\n") as f:
        f.write("\n".join(lines))
    print("wrote", path)


# ---------------------------------------------------------------------------------------------------- previews

def crew():
    """Stand-ins for the units at every place (previews only): a block the size of a unit's capsule, 0.8 m across and
    1.7 m tall (the heroes 1.9 m, gold), so the deck's room can be judged."""
    import bpy
    obs = []
    for (slots, h, col) in ((SLOTS_MAIN, 1.7, (0.75, 0.68, 0.5, 1)), (SLOTS_FORE, 1.7, (0.2, 0.42, 0.14, 1)), (SLOTS_STERN[:2], 1.9, (0.85, 0.6, 0.1, 1))):
        mt = bpy.data.materials.new("Crew")
        mt.use_nodes = True
        mt.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = col
        for (x, y, z) in slots:
            bpy.ops.mesh.primitive_cube_add(size=1.0, location=(x, y, z + h / 2.0))
            o = bpy.context.active_object
            o.scale = (0.6, 0.6, h)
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
    # "ref": the picture's own view (from off the bow, looking down on the deck)
    preview("ref", target=(0.5, 0, 5.0), az=55, el=32, dist=58, lens=50, res=(1280, 900), sun_az=-110, sun_el=34)
    preview("three", target=(0.5, 0, 5.5), az=35, el=24, dist=60, lens=50, res=(1280, 860), sun_az=-130, sun_el=30)
    preview("side", target=(0.5, 0, 6.5), az=0, el=5, dist=58, lens=50, res=(1280, 860), sun_az=-150, sun_el=30)
    preview("front", target=(0, 0, 6.5), az=90, el=8, dist=52, lens=50, res=(1280, 860), sun_az=-150, sun_el=30)
    preview("play", target=(0, 0, 2.0), az=28, el=48, dist=150, lens=50, res=(1280, 860), sun_az=-130, sun_el=35)
    men = crew()
    preview("deck", target=(0.0, 0, 3.0), az=20, el=52, dist=34, lens=50, res=(1280, 860), sun_az=-130, sun_el=40)
    if "--lod" in ARGS:
        make_lod()                                             # (last: it clears the scene)


if __name__ == "__main__":
    main()
