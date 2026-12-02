"""galleon: the galleon, a two-masted warship that carries a platoon and the heroes as the troop ship does, and fires
broadsides (the owner's picture, 2026-12-01: C:/Dev/SR-batch-1201/galleon_reference.png; the game: AVLGalleon,
Source/SovereignRealms/VLGalleon.*).

  SM_Galleon     a voxel galleon in the troop ship's art language and scale (12.5 cm hull voxels), a bit bigger: 23 m of
                 hull (27 m over the bowsprit and the rudder), 6.5 m in the beam, 21.6 m from the waterline to the
                 main masthead's pennant (the troop ship: 22.5 m, 6 m, 16.9 m).
                 * the hull: brown timber strakes, tarred under the water, wales, iron straps with rivets; SIX GUN
                   PORTS a side under the main deck, each with a gold frame and a cannon run out;
                 * the MAIN DECK, 1.5 m above the water (the troop ship's height: the same gangplank and entry ports),
                   open from the stern castle to the bow inside a low bulwark with a railing on posts: fifteen soldiers
                   aft of the main mast, thirteen before it round the hatch's grating; a chest and coils of rope;
                 * an ENTRY PORT in the bulwark each side, where the troop ship's is (SM_TroopShip_Gangplank is laid
                   from it);
                 * the STERN CASTLE, a raised deck 2.75 m above the main deck with a railing and four lanterns: lit
                   windows in its sides, its front and the transom, a door from the main deck, stairs up to it, the
                   helm, the mizzen mast. The heroes stand here;
                 * the MAIN MAST with a crow's nest: the main course, cream with a green stripe down its middle and a
                   gold rampant lion, and a plain topsail over it; the MIZZEN MAST on the stern castle: a smaller sail
                   with the stripe and a gold fleur-de-lis; a green pennant with a gold cross at each masthead; shrouds
                   with ratlines (the rope ladders), stays, braces, sheets;
                 * the stem with an iron-clad head, a long bowsprit with iron bands and a lantern hung from its end;
                   a green banner with a gold saltire on each bow.

Pivot: the middle of the hull's length and beam on the WATERLINE, long axis X, bow +X, as the troop ship's (it draws
1.125 m). No collision. The sails, the banners and the pennants are cloth (slot "cloth": they sway, and the enemy's
are red, as the troop ship's).

The game sails and docks it with the troop ship's own plan (VLTroopShipDeck.inl: the entry ports, the hull's box), so
this script keeps the entry ports and the main deck's height where the troop ship has them and checks that the hull
stays within 40 cm of that box (the bowsprit apart). Where units stand and where the guns' muzzles are go to the
mesh's sidecar (SM_Galleon.json: "deck") and to Source/SovereignRealms/VLGalleonDeck.inl (written here: do not edit it
by hand; --inl PATH writes it elsewhere, e.g. into a worktree).

Run:  blender -b --factory-startup --python Tools/blender/assets/galleon.py -- [--no-render] [--views=a,b] [--samples N] [--lod] [--inl PATH]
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
import boat as GB           # the grain ship's pieces: turned(), coil(), the preview render

ARGS = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
NO_RENDER = "--no-render" in ARGS
VIEWS = [n for a in ARGS if a.startswith("--views=") for n in a.split("=", 1)[1].split(",")]
SAMPLES = int(ARGS[ARGS.index("--samples") + 1]) if "--samples" in ARGS else 16
INL = ARGS[ARGS.index("--inl") + 1] if "--inl" in ARGS else None
TASK = "galleon"
NAME = "SM_Galleon"

VX = 0.125
TX = V.TEXEL

# colours: the picture's warm brown timber (a shade deeper than the troop ship's), its iron and gold
IRON = "#5e5c64"
STUD = "#a4a8b0"
GUN = "#56545e"
GUN_LIP = "#9a98a2"
RIG = GB.RIG
STRAKES = ["#d89a5e", "#c88a4e", "#e4a86c", "#bd7f46", "#d29458", "#c98c52"]
TARRED = ["#8a5c38", "#7c5030", "#946640"]
DECK = ["#eec08c", "#dca870", "#e6b47e", "#d09c64", "#f2c896"]
DARKWOOD = "#96643a"
TRIM = "#e2a468"
POSTWOOD = "#d89a5c"
GOLD = "#f0b838"

# the plan, in voxels of 12.5 cm about the pivot (x along the ship, bow +x; z up from the waterline)
X0, X1 = -90, 94               # the transom .. the bow's tip
HW = 26.0                      # the half beam
KEEL = -9                      # the bottom (1.125 m under the water)
DECK_Z = 12                    # the main deck's top (1.5 m above the water: the troop ship's)
WALL_Z = 15                    # the low bulwark's top amidships (exclusive)
RAIL_H = 5                     # the railing over it: posts and a cap this high
CASTLE_X = -44                 # the stern castle's front wall (it covers x < this)
CASTLE_Z = 34                  # its raised deck's top
GATE = (-22, -8)               # the entry ports in the bulwark, both sides (x0, x1): the troop ship's
MAST_X = 8                     # the main mast: x 8..14, y -3..3
MAST_TOP = 162
NEST_Z = 112                   # the crow's nest's floor
YARD_Z = 102                    # the main yard's underside
TOPYARD_Z = 154                # the topsail's yard
MIZ_X = -72                    # the mizzen mast: x -72..-68, y -2..2
MIZ_TOP = 112
MIZYARD_Z = 96
BRACE = 14.0                   # the yards and sails braced round this far (degrees about Z)
STEM_Z = 34                    # the top of the stem's head
PORTS = [-40, -22, -4, 14, 32, 50]      # the gun ports' middles along the hull, both sides
PORT_Z = 5                     # their sills (4 voxels high)
OX, OY, OZ = 100, 46, 10       # the hull grid's voxel that is the pivot
NX, NY, NZ = 236, 92, 190
SPRIT0, SPRIT_N, SPRIT_RISE = 66, 56, 0.34      # the bowsprit: from x, this many voxels long, its rise a voxel

# the troop ship's plan the game sails and docks every ship with (VLTroopShipDeck.inl), metres
TS_STERN, TS_STEM, TS_HALF = -11.5, 13.125, 3.438

m = lambda q: q * VX
# where the units stand (metres about the pivot, Blender axes; z the deck they stand on)
AFT_ROWS = [-0.4, -1.6, -2.8]                                # aft of the main mast, the foremost row first
COLS = [0.0, 1.0, -1.0, 2.0, -2.0]                          # y, the middle first
SLOTS_MAIN = [(x, y, m(DECK_Z)) for x in AFT_ROWS for y in COLS]
SLOTS_FORE = ([(6.3, y, m(DECK_Z)) for y in COLS] + [(x, y, m(DECK_Z)) for x in (5.0, 3.8, 2.6) for y in (2.05, -2.05)]
              + [(7.5, 0.65, m(DECK_Z)), (7.5, -0.65, m(DECK_Z))])       # before it, round the hatch: archers first
SLOTS_STERN = [(-6.5, 0.9, m(CASTLE_Z)), (-6.5, -0.9, m(CASTLE_Z)), (-7.6, 1.9, m(CASTLE_Z)), (-7.6, -1.9, m(CASTLE_Z))]

K.EMBLEMS["cross"] = ["..TT..", "..TT..", "TTTTTT", "TTTTTT", "..TT..", "..TT..", "..TT.."]
K.EMBLEMS["saltire"] = ["TT......TT", ".TT....TT.", "..TT..TT..", "...TTTT...", "....TT....", "...TTTT...", "..TT..TT..", ".TT....TT.", "TT......TT"]
LION = [
    "....TT...........",
    "..TTTTT.....TT...",
    ".TTTTTTT...TT.T..",
    "TT.TTTTT...T.....",
    ".TTTTTTTT..TT....",
    "...TTTTTT...TT...",
    "T..TTTTTT....T...",
    "TTTTTTTTTT..TT...",
    ".TTTTTTTTT.TT....",
    "T..TTTTTTTTT.....",
    "TTTTTTTTTTT......",
    ".TT.TTTTTT.......",
    "....TTTTTT.......",
    "....TTTTTTT......",
    "...TTTT.TTTT.....",
    "..TTTT...TTT.....",
    ".TTT.....TTT.....",
    ".TT......TT......",
    "TTT.....TTT......",
    "TT.....TTTT......",
]
FLEUR = [
    ".....T.....",
    "....TTT....",
    "....TTT....",
    ".T..TTT..T.",
    "TTT.TTT.TTT",
    "TTT.TTT.TTT",
    "TTT.TTT.TTT",
    ".TT.TTT.TT.",
    "..TTTTTTT..",
    ".TTTTTTTTT.",
    "...TTTTT...",
    "..TT.T.TT..",
    ".TT..T..TT.",
]


def B(v, x0, y0, z0, x1, y1, z1, mat, color=None):
    """A box in the hull grid, in voxels about the pivot."""
    v.box(OX + x0, OY + y0, OZ + z0, OX + x1, OY + y1, OZ + z1, mat, color)


def half(x, z):
    """The hull's half beam (voxels) at x (a voxel's middle) and height z: drawn in at the transom with rounded
    quarters, full amidships, fining to the stem from before the main mast; narrower at the bottom (the flare)."""
    x = np.asarray(x, float)
    st = np.clip((X0 + 16.0 - x) / 16.0, 0, 1)
    hw = HW - 6.0 * st ** 2
    bw = np.clip((x - 30.0) / (X1 - 30.0), 0, 1)
    hw = np.where(x > 30, HW * np.clip(1 - bw ** 2.0, 0, 1) ** 0.72, hw)
    return hw * (0.62 + 0.38 * np.clip((np.asarray(z, float) + 9.0) / 13.0, 0, 1))


def keel(x):
    """The bottom: it rises into the forefoot at the bow and a little under the transom."""
    return KEEL + np.clip((x - (X1 - 34.0)) / 34.0, 0, 1) ** 1.6 * 15.0 + np.clip((X0 + 10.0 - x) / 10.0, 0, 1) * 4.0


def deck_z(x):
    return np.where(x < CASTLE_X, CASTLE_Z, DECK_Z)


def sheer(x):
    """The bulwark rises to the stem."""
    return np.round(np.clip((x - 56.0) / 38.0, 0, 1) ** 1.5 * 7.0)


def top(x):
    """The top (exclusive) of the solid bulwark; the railing stands on it."""
    return np.where(x < CASTLE_X, CASTLE_Z + 2, WALL_Z + sheer(x))


STRAPS = [X0 + 3, CASTLE_X - 3, -32, -14, 4, 22, 40, 58, 74]        # the iron straps (their aft edge), between the gun ports


def hull():
    v = Vox(NX, NY, NZ, VX, origin=(OX, OY, OZ), name="hull", seed=2)
    X, Y, Z = v.grid()
    xs, ys, zs = X - OX + 0.5, np.abs(Y - OY + 0.5), Z - OZ
    xi, yi = X - OX, Y - OY
    hw = half(xs, zs)
    inx = (xs > X0) & (xs < X1)
    kb = keel(xs)
    tp = top(xs)
    dk = deck_z(xs)
    castle = xs < CASTLE_X
    transom = xs < X0 + 2
    gate = (xs > GATE[0]) & (xs < GATE[1])
    body = inx & (ys <= hw) & (zs >= kb)
    solid = body & (zs < dk)
    wall = body & (zs >= dk) & (zs < tp) & ((ys > hw - 2.0) | transom)
    wall &= ~(gate & (zs >= DECK_Z))
    shell = solid | wall
    # ---- timber strakes: two voxels high, planks about a metre long with staggered butts, each its own shade
    v.where(shell, "plank")
    strake = np.array([V.rgb(c) for c in STRAKES], np.uint8)
    k = ((zs // 2) * 3 + (X + (zs // 2) * 5) // 9) % len(STRAKES)
    v.c[shell] = strake[k[shell]]
    # ---- tarred under the water, a pale boot line at it
    tar = shell & (zs < 0)
    tc = np.array([V.rgb(c) for c in TARRED], np.uint8)
    kt = ((zs // 2) + (X + (zs // 2) * 5) // 9) % len(TARRED)
    v.c[tar] = tc[kt[tar]]
    # ---- the decks: boards along the ship, two voxels wide, each its own shade
    dkm = solid & (zs == dk - 1) & (ys <= hw - 2.0)
    dc = np.array([V.rgb(c) for c in DECK], np.uint8)
    kd = ((Y // 2) * 3 + (X + (Y // 2) * 7) // 12) % len(DECK)
    v.where(dkm, "plank")
    v.c[dkm] = dc[kd[dkm]]
    # ---- one voxel outside the planking: the wales and the iron straps with their rivets
    out1 = inx & (ys > hw) & (ys <= hw + 1.0) & (zs >= kb) & (zs < tp)
    out2 = inx & (ys > hw + 1.0) & (ys <= hw + 2.0) & (zs >= kb) & (zs < tp)
    v.where(out1 & ((zs == 1) | (zs == 2)), "beam", DARKWOOD)                       # the wale under the gun ports
    v.where(out1 & ((zs == DECK_Z - 1) | (zs == DECK_Z)), "beam", DARKWOOD)         # the wale at the deck
    v.where(out1 & castle & ((zs == 23) | (zs == 24)), "beam", DARKWOOD)            # ... half way up the castle
    v.where(out1 & castle & ((zs == CASTLE_Z - 1) | (zs == CASTLE_Z)), "beam", DARKWOOD)
    for xp in STRAPS:
        s = out1 & (xs >= xp) & (xs < xp + 2) & (zs >= -1)
        v.where(s, "paint", IRON)
        v.where(out2 & (xs >= xp) & (xs < xp + 1) & (zs >= 0) & (zs % 4 == 1), "paint", STUD)           # rivets
    # ---- the railing on the bulwark: posts and a cap rail (the castle's too, and across the transom)
    edge = (ys > hw - 2.0) & (ys <= hw)
    capm = inx & (ys > hw - 3.0) & (ys <= hw + 1.0)
    side_post = ((xi - X0) % 6 == 0) & ~transom
    tr_post = transom & (((yi + 60) % 6 == 0) | (ys > hw - 2.0))
    open_ = ~(gate & ~castle)
    v.where(inx & edge & side_post & open_ & (zs >= tp) & (zs < tp + RAIL_H - 1), "post", POSTWOOD)
    v.where(inx & transom & tr_post & (ys <= hw) & (zs >= tp) & (zs < tp + RAIL_H - 1), "post", POSTWOOD)
    v.where((capm | (transom & inx & (ys <= hw + 1.0))) & open_ & (zs == tp + RAIL_H - 1), "beam", TRIM)
    v.where(inx & edge & open_ & (zs == tp - 1) & (zs >= dk), "beam", DARKWOOD)      # the bulwark's own capping

    # ---- the gun ports: a dark port in a gold frame, the gun run out
    hull.guns = []
    for px in PORTS:
        h = int(math.floor(float(half(np.array([px]), PORT_Z + 2)[0])))
        win = (xs > px - 2) & (xs < px + 2) & (zs >= PORT_Z) & (zs < PORT_Z + 4)
        v.m[win & inx & (ys > h - 1.0) & (ys <= h + 2.0)] = 0
        v.where(win & inx & (ys > h - 3.0) & (ys <= h - 1.0), "paint", "#201610")
        fr = (xs > px - 3) & (xs < px + 3) & (zs >= PORT_Z - 1) & (zs < PORT_Z + 5) & ~win & inx & (ys > h) & (ys <= h + 1.0)
        v.m[(xs > px - 3) & (xs < px + 3) & (zs >= PORT_Z - 1) & (zs < PORT_Z + 5) & inx & (ys > h + 1.0)] = 0     # (no rivet or wale over it)
        v.where(fr, "gold", GOLD)
        for side in (1, -1):
            y0, y1 = (h - 2, h + 5) if side > 0 else (-h - 5, -h + 2)
            B(v, px - 1, y0, PORT_Z + 1, px + 1, y1, PORT_Z + 3, "metal", GUN)
            ym = h + 4 if side > 0 else -h - 5
            v.box(OX + px - 1, OY + ym, OZ + PORT_Z + 1, OX + px + 1, OY + ym + 1, OZ + PORT_Z + 3, "metal", GUN_LIP)
            # (a ring a voxel proud round the muzzle's mouth)
            yr = h + 3 if side > 0 else -h - 4
            for (dx, dz) in ((-2, 1), (-2, 2), (1, 1), (1, 2), (-1, 0), (0, 0), (-1, 3), (0, 3)):
                v.box(OX + px + dx, OY + yr, OZ + PORT_Z + dz, OX + px + dx + 1, OY + yr + 1, OZ + PORT_Z + dz + 1, "metal", GUN_LIP)
        hull.guns.append((m(px), m(h + 5), m(PORT_Z + 2)))

    # ---- the entry ports: a post each side of them (iron-capped), a lantern on the aft one; a sill plank
    for side in (1, -1):
        y0 = int(HW) - 3 if side > 0 else -int(HW) - 1
        for xg in (GATE[0] - 2, GATE[1]):
            B(v, xg, y0, DECK_Z, xg + 3, y0 + 4, WALL_Z + RAIL_H + 3, "post", POSTWOOD)
            B(v, xg - 1, y0 - (0 if side > 0 else 1), WALL_Z + RAIL_H + 3, xg + 4, y0 + (5 if side > 0 else 4), WALL_Z + RAIL_H + 4, "paint", IRON)
        K.lantern(v, OX + GATE[0] - 1, OY + y0 + 2, OZ + WALL_Z + RAIL_H + 4, 4)
        ys0 = int(HW) - 2 if side > 0 else -int(HW) - 1
        B(v, GATE[0] + 1, ys0, DECK_Z - 1, GATE[1], ys0 + 3, DECK_Z, "beam", DARKWOOD)

    # ---- the stem: a heavy timber rising out of the bow and curving forward, clad in iron, a gold cap
    s0 = X1 - 4
    for z in range(int(keel(X1 - 1.0)), STEM_Z):
        off = int(round(6.0 * np.clip((z - 12) / float(STEM_Z - 12), 0, 1) ** 2))
        B(v, s0 + off, -2, z, s0 + 5 + off, 2, z + 1, "paint" if z < 16 else "beam", "#8a8890" if z < 16 else TRIM)
        if z in (20, 26, 31):
            B(v, s0 + off, -3, z, s0 + 6 + off, 3, z + 1, "paint", IRON)
    B(v, s0 + 5, -3, STEM_Z, s0 + 12, 3, STEM_Z + 3, "beam", TRIM)
    B(v, s0 + 6, -2, STEM_Z + 3, s0 + 11, 2, STEM_Z + 4, "gold", GOLD)
    # the knee of the head under the bowsprit
    for i in range(10):
        B(v, X1 + i, -1, DECK_Z + 6 + i // 2, X1 + i + 1, 1, DECK_Z + 12 + i // 2, "beam", DARKWOOD)
    # the bowsprit: a long spar from the deck out over the stem, iron-banded, a lantern hung from its end
    for i in range(SPRIT_N):
        x = SPRIT0 + i
        z = DECK_Z + 5 + int(round(i * SPRIT_RISE))
        B(v, x, -1, z, x + 1, 1, z + 3, "post", "#e0a468")
        if i % 9 == 4:
            B(v, x, -2, z - 1, x + 2, 2, z + 4, "paint", IRON)
    ex, ez = SPRIT0 + SPRIT_N - 1, DECK_Z + 5 + int(round((SPRIT_N - 1) * SPRIT_RISE))
    hull.sprit = (ex, 0, ez + 2)
    hull.sprit_mid = (SPRIT0 + SPRIT_N * 0.6, 0, DECK_Z + 7 + SPRIT_N * 0.6 * SPRIT_RISE)
    B(v, ex - 2, -2, ez - 1, ex + 1, 2, ez + 4, "paint", IRON)
    B(v, ex - 2, -1, ez - 5, ex - 1, 1, ez - 1, "paint", IRON)                       # the lantern's chain
    K.lantern(v, OX + ex - 1, OY, OZ + ez - 13, 4)
    # its heel on the deck: a bitt each side
    for y in (-4, 3):
        B(v, SPRIT0 - 1, y, DECK_Z, SPRIT0 + 1, y + 1, DECK_Z + 8, "post", POSTWOOD)

    # ---- the stern castle: lit windows in its sides, its transom and its front, a door from the main deck
    for (plane, out) in ((OY + int(HW) - 1, 1), (OY - int(HW), -1)):
        for a0 in (-71, -62, -53):
            K.window(v, "y", plane, OX + a0, OZ + DECK_Z + 8, w=5, h=8, out=out)
    for a0 in (-14, -3, 8):
        K.window(v, "x", OX + X0, OY + a0, OZ + DECK_Z + 8, w=6, h=8, out=-1)
    K.door(v, "x", OX + CASTLE_X - 1, OY - 4, OZ + DECK_Z, w=8, h=14, out=1)
    K.window(v, "x", OX + CASTLE_X - 1, OY - 19, OZ + DECK_Z + 7, w=5, h=8, out=1)
    K.window(v, "x", OX + CASTLE_X - 1, OY + 6, OZ + DECK_Z + 7, w=5, h=8, out=1)
    B(v, CASTLE_X, -24, CASTLE_Z - 2, CASTLE_X + 1, 24, CASTLE_Z, "beam", DARKWOOD)   # the beam under its deck's edge
    for y in (-24, -13, 12, 23):
        B(v, CASTLE_X, y, DECK_Z, CASTLE_X + 1, y + 1, CASTLE_Z - 2, "post", POSTWOOD)
    # the stairs up to it on the port side, with stringers and a hand rail
    n = (CASTLE_Z - DECK_Z) // 2
    for k_ in range(1, n + 1):
        x = CASTLE_X + n - k_
        B(v, x, 14, DECK_Z + 2 * k_ - 1, x + 1, 22, DECK_Z + 2 * k_, "beam", TRIM)
        for y in (13, 22):
            B(v, x, y, DECK_Z + 2 * k_ - 3, x + 1, y + 1, DECK_Z + 2 * k_ + 1, "beam", DARKWOOD)
        B(v, x, 13, DECK_Z + 2 * k_ + 5, x + 1, 14, DECK_Z + 2 * k_ + 6, "beam", TRIM)
        if k_ % 3 == 1:
            B(v, x, 13, DECK_Z + 2 * k_ + 1, x + 1, 14, DECK_Z + 2 * k_ + 5, "post", POSTWOOD)
    # the railing along its front (open at the stairs' head)
    RZ0 = CASTLE_Z
    xf = CASTLE_X - 1
    B(v, xf, -24, RZ0 + 6, xf + 1, 13, RZ0 + 7, "beam", TRIM)
    B(v, xf, -24, RZ0 + 1, xf + 1, 13, RZ0 + 2, "beam", DARKWOOD)
    for y in (-24, -18, -12, -6, 0, 6, 12):
        B(v, xf, y, RZ0, xf + 1, y + 1, RZ0 + 6, "post", POSTWOOD)
    # four lanterns on posts: its front corners and the transom's quarters
    for (x, y) in ((CASTLE_X - 3, -23), (CASTLE_X - 3, 23), (X0 + 3, -17), (X0 + 3, 17)):
        B(v, x - 1, y - 1, RZ0, x + 1, y + 1, RZ0 + 11, "post", POSTWOOD)
        K.lantern(v, OX + x, OY + y, OZ + RZ0 + 11, 4)
    # the helm: a wheel on a pedestal, abaft the mizzen
    hx = X0 + 9
    B(v, hx, -2, RZ0, hx + 3, 2, RZ0 + 7, "post", "#c98a52")
    for dy in range(-5, 6):
        for dz in range(-5, 6):
            d = math.hypot(dy + 0.0, dz + 0.0)
            spoke = (dy == 0 or dz == 0 or abs(dy) == abs(dz)) and d <= 5.2
            if 3.0 < d <= 4.4 or spoke:
                B(v, hx + 3, dy, RZ0 + 8 + dz, hx + 4, dy + 1, RZ0 + 9 + dz, "beam", DARKWOOD if d > 1.5 else TRIM)
    B(v, hx + 3, 0, RZ0 + 8, hx + 5, 1, RZ0 + 9, "gold", GOLD)
    # the rudder on the sternpost
    B(v, X0 - 3, -1, KEEL + 4, X0, 1, DECK_Z + 3, "beam", DARKWOOD)
    B(v, X0 - 4, -1, KEEL + 4, X0 - 3, 1, 4, "beam", DARKWOOD)
    for z in (-3, 3, 10):
        B(v, X0 - 3, -2, z, X0 + 1, 2, z + 1, "paint", IRON)

    # ---- the main mast, its step, its bands, the crow's nest and the cap
    B(v, MAST_X - 3, -6, DECK_Z, MAST_X + 9, 6, DECK_Z + 3, "beam", DARKWOOD)
    B(v, MAST_X - 4, -7, DECK_Z + 3, MAST_X + 10, 7, DECK_Z + 5, "paint", IRON)
    B(v, MAST_X - 1, -4, DECK_Z, MAST_X + 7, 4, NEST_Z, "post", "#e0a468")             # the lower mast, a metre square
    B(v, MAST_X, -3, NEST_Z, MAST_X + 6, 3, MAST_TOP, "post", "#e0a468")               # the topmast
    for z in (DECK_Z + 12, 46, 66, 86):
        B(v, MAST_X - 2, -5, z, MAST_X + 8, 5, z + 1, "paint", IRON)
        B(v, MAST_X + 2, -6, z, MAST_X + 4, -5, z + 1, "paint", STUD)
        B(v, MAST_X + 2, 5, z, MAST_X + 4, 6, z + 1, "paint", STUD)
    for z in (128, 144):
        B(v, MAST_X - 1, -4, z, MAST_X + 7, 4, z + 1, "paint", IRON)
    for yz in (YARD_Z, TOPYARD_Z):
        B(v, MAST_X - 2, -5, yz - 1, MAST_X + 8, 5, yz, "paint", RIG[1])               # the parrels holding the yards
        B(v, MAST_X - 2, -5, yz + 4, MAST_X + 8, 5, yz + 5, "paint", RIG[1])
    nx0, nx1, ny = MAST_X - 6, MAST_X + 12, 9
    for k_ in range(3):
        B(v, MAST_X - 1 - k_ * 2, -4 - k_ * 2, NEST_Z - 3 + k_, MAST_X + 7 + k_ * 2, 4 + k_ * 2, NEST_Z - 2 + k_, "beam", DARKWOOD)
    B(v, nx0, -ny, NEST_Z, nx1, ny, NEST_Z + 1, "plank", "#dca870")
    for (x0, x1, y0, y1) in ((nx0, nx1, -ny, -ny + 1), (nx0, nx1, ny - 1, ny), (nx0, nx0 + 1, -ny, ny), (nx1 - 1, nx1, -ny, ny)):
        B(v, x0, y0, NEST_Z + 5, x1, y1, NEST_Z + 6, "beam", DARKWOOD)
        B(v, x0, y0, NEST_Z + 1, x1, y1, NEST_Z + 2, "beam", TRIM)
    for (x, y) in [(nx0, -ny), (nx1 - 1, -ny), (nx0, ny - 1), (nx1 - 1, ny - 1)] + [(x, y) for x in (nx0 + 6, nx0 + 11) for y in (-ny, ny - 1)] \
            + [(x, y) for x in (nx0, nx1 - 1) for y in (-3, 2)]:
        B(v, x, y, NEST_Z + 1, x + 1, y + 1, NEST_Z + 6, "post", POSTWOOD)
    B(v, MAST_X - 1, -4, MAST_TOP, MAST_X + 7, 4, MAST_TOP + 2, "beam", DARKWOOD)     # the cap
    B(v, MAST_X + 2, -1, MAST_TOP + 2, MAST_X + 4, 1, MAST_TOP + 14, "post", "#e0a468")
    B(v, MAST_X + 1, -2, MAST_TOP + 14, MAST_X + 5, 2, MAST_TOP + 16, "gold", GOLD)

    # ---- the mizzen mast on the stern castle
    B(v, MIZ_X - 2, -4, CASTLE_Z, MIZ_X + 6, 4, CASTLE_Z + 2, "beam", DARKWOOD)
    B(v, MIZ_X, -2, CASTLE_Z, MIZ_X + 4, 2, MIZ_TOP, "post", "#e0a468")
    for z in (CASTLE_Z + 8, 62, 78):
        B(v, MIZ_X - 1, -3, z, MIZ_X + 5, 3, z + 1, "paint", IRON)
    B(v, MIZ_X - 1, -3, MIZYARD_Z - 1, MIZ_X + 5, 3, MIZYARD_Z, "paint", RIG[1])
    B(v, MIZ_X - 1, -3, MIZYARD_Z + 4, MIZ_X + 5, 3, MIZYARD_Z + 5, "paint", RIG[1])
    B(v, MIZ_X - 1, -3, MIZ_TOP, MIZ_X + 5, 3, MIZ_TOP + 2, "beam", DARKWOOD)
    B(v, MIZ_X + 1, -1, MIZ_TOP + 2, MIZ_X + 3, 1, MIZ_TOP + 12, "post", "#e0a468")
    B(v, MIZ_X, -2, MIZ_TOP + 12, MIZ_X + 4, 2, MIZ_TOP + 14, "gold", GOLD)

    # ---- on the main deck: a chest by the castle's wall, bitts in the bow
    cx0, cy0 = CASTLE_X + 1, -22
    B(v, cx0, cy0, DECK_Z, cx0 + 6, cy0 + 9, DECK_Z + 5, "plank", "#b27540")
    B(v, cx0, cy0, DECK_Z + 5, cx0 + 6, cy0 + 9, DECK_Z + 6, "beam", DARKWOOD)
    for y in (cy0 + 1, cy0 + 7):
        B(v, cx0, y, DECK_Z, cx0 + 7, y + 1, DECK_Z + 6, "paint", IRON)
    B(v, cx0 + 6, cy0 + 4, DECK_Z + 3, cx0 + 7, cy0 + 5, DECK_Z + 5, "gold", GOLD)
    return v


# ---------------------------------------------------------------------------------------------------- the cloth

def big(pattern, k):
    """A pixel emblem (rows of '.' and 'T') with every pixel k x k."""
    return ["".join(ch * k for ch in row) for row in pattern for _ in range(k)]


def square_sail(name, W2, H, BW=0, emblem=None, k=2, ey0=14, depth=9.0, seed=3):
    """A square sail on its yard (6.25 cm voxels): cream canvas in panels with seams and a bolt rope round it,
    billowing forward (+x); BW: a green stripe down its middle this half wide, gold-edged, with a gold emblem. Origin:
    the middle of its head, on the yard's front face. Returns it turned by BRACE, the yard's ends and the foot's
    corners (hull voxels about the mast's middle)."""
    v = Vox(32, 2 * W2 + 8, H + 10, TX, origin=(0, W2 + 4, H), name=name, seed=seed)
    yy = np.arange(2 * W2) + 0.5 - W2
    bel = np.clip(1 - (yy / W2) ** 2, 0, 1) ** 0.7
    dep = np.zeros((2 * W2, H), int)
    for j in range(H):
        up = 0.45 + 0.55 * math.sin(math.pi * j / float(H - 1)) ** 0.6
        dep[:, j] = np.round(depth * bel * up)
    panel = ["#f1e4c4", "#ebdcb8", "#f5ead0", "#e6d6ae", "#eee2c0"]
    emb = big(emblem, k) if emblem else []
    ex0 = -len(emb[0]) / 2.0 if emb else 0.0
    for i in range(2 * W2):
        yc = yy[i]
        for j in range(H):
            ab = abs(yc)
            if ab < BW and j >= 1:
                col = "banner_dark" if (i * 7 + j * 3) % 11 == 0 else "banner"
                if ab >= BW - 3.0:
                    col = "gold" if (i + j) % 7 else "gold_light"
                pj, pi = j - ey0, int(math.floor(yc - ex0))
                if 0 <= pj < len(emb) and 0 <= pi < len(emb[pj]) and emb[pj][pi] != ".":
                    col = "gold_light" if (pj // k + pi // k) % 5 == 0 else "gold"
            else:
                p_ = (int(yc + W2) // 19 + j // 16 + 3) % len(panel)
                col = panel[p_]
                if int(yc + W2) % 19 == 0 or j % 16 == 0:
                    col = "#d3c096"                            # the seams
                elif (int(yc + W2) % 19 in (1, 18) or j % 16 in (1, 15)) and (i + j) % 3 == 0:
                    col = "#e0cda4"                            # stitching
                if i == 0 or i == 2 * W2 - 1 or j == 0 or j == H - 1:
                    col = "#c2a878"                            # the bolt rope round it
            z = H - 1 - j
            d0 = dep[i, j]
            lo = min(d0, dep[max(i - 1, 0), j], dep[min(i + 1, 2 * W2 - 1), j], dep[i, max(j - 1, 0)], dep[i, min(j + 1, H - 1)])
            for x in range(lo, d0 + 1):
                v.box(13 + x, i + 4, z, 14 + x, i + 5, z + 1, "paint", col)
    # the yard it hangs from: a squared spar with iron ends and rope lashings, on the mast's front face
    v.box(6, 2, H, 13, 2 * W2 + 6, H + 7, "beam", "#e0a468")
    for y in (2, 2 * W2 + 4):
        v.box(5, y, H - 1, 14, y + 2, H + 8, "metal", "#8a8890")
    for y in range(14, 2 * W2 - 5, 24):
        v.box(5, y, H - 1, 14, y + 2, H + 8, "wool", RIG[0])
    v.hang(region=(0, 0, 0, v.n[0], v.n[1], H))                # (the cloth only, not the yard)
    t = GB.turned(v, BRACE, name)
    a = math.radians(BRACE)
    rot = lambda x, y: (x * math.cos(a) - y * math.sin(a), x * math.sin(a) + y * math.cos(a))
    yard_ends = [rot(4.75, sy * (W2 + 3) / 2.0) for sy in (1, -1)]
    corners = [rot((13 + dep[0, H - 1]) / 2.0, sy * (W2 - 1) / 2.0) + (H / 2.0,) for sy in (1, -1)]
    return t, yard_ends, corners


# ---------------------------------------------------------------------------------------------------- rope

def rigging(sails):
    """The rope (6.25 cm voxels, about 11 cm thick, two strands): stays, backstays, shrouds with ratlines (the rope
    ladders), the yards' lifts and braces, the sails' sheets. Ends in hull voxels (12.5 cm) about the pivot."""
    zmin = 14
    x_lo, x_hi, yw = X0 - 2, SPRIT0 + SPRIT_N + 4, 58
    nx, ny, nz = (x_hi - x_lo) * 2, yw * 4, (MAST_TOP + 6 - zmin) * 2
    org = (-2 * x_lo, 2 * yw, -2 * zmin)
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

    def ladder(top_, feet, rungs):
        for f in feet:
            rope(top_, f, 0.2)
        for kk in range(1, rungs + 1):
            t = kk / float(rungs + 2)
            pts = [tuple(np.array(f) + (np.array(top_) - np.array(f)) * t) for f in feet]
            for a_, b_ in zip(pts[:-1], pts[1:]):
                rope(a_, b_, 0.0, r=0.62)

    mt = (MAST_X + 3, 0, MAST_TOP - 2)
    zt = (MIZ_X + 2, 0, MIZ_TOP - 2)
    rope(mt, hull.sprit, 0.8)                                                           # the forestay to the bowsprit's end
    rope((MAST_X + 3, 0, NEST_Z - 4), hull.sprit_mid, 0.5)                              # the inner stay
    rope((MAST_X + 3, 0, YARD_Z + 6), (SPRIT0 + 6.0, 0, DECK_Z + 9.0), 0.3)
    rope(zt, (MAST_X + 3, 0, NEST_Z + 2), 0.6)                                          # the mizzen's stay to the main top
    rope(zt, (X0 + 2.0, 0, CASTLE_Z + 7.0), 0.4)                                        # ... and its backstay to the taffrail
    for sy in (1, -1):
        rope(mt, (CASTLE_X - 3.0, sy * 23.0, CASTLE_Z + 12.0), 1.2)                      # backstays to the castle's lanterns' posts
        ladder((MAST_X + 3, sy * 4.5, NEST_Z - 2), [(xs_, sy * (HW - 0.8), WALL_Z + RAIL_H - 0.5) for xs_ in (-3.0, 7.0, 17.0, 27.0)], 10)
        ladder((MAST_X + 3, sy * 3.5, TOPYARD_Z - 6), [(xs_, sy * 8.5, NEST_Z + 5.5) for xs_ in (MAST_X - 3.0, MAST_X + 9.0)], 5)
        ladder((MIZ_X + 2, sy * 3.0, MIZYARD_Z + 8), [(xs_, sy * (HW - 0.8), CASTLE_Z + 6.5) for xs_ in (-66.0, -58.0, -50.0)], 7)
    for (mx, yz, mtop, (ends, corners), brace_to, sheet_to) in sails:
        for k_, sy in enumerate((1, -1)):
            ex, ey = ends[k_]
            ye = (mx + ex, ey, yz + 2.0)
            if brace_to is not None:
                rope(ye, (brace_to[0], sy * brace_to[1], brace_to[2]), 2.0)              # the braces
            rope(ye, (mx, sy * 2.0, mtop), 0.0, r=0.75)                                  # the yard's lifts
            cx_, cy_, cz_ = corners[k_]
            if sheet_to is not None:
                rope((mx + cx_, cy_, yz - cz_ + 0.5), (sheet_to[0], sy * sheet_to[1], sheet_to[2]), 1.0)     # the sheets
    return v


# ---------------------------------------------------------------------------------------------------- the deck's gear

def gear():
    """Before the main mast (6.25 cm voxels): the hatch with its grating, coils of rope. Origin: the ship's middle line
    at x = 22 hull voxels, on the deck's top."""
    L, W = 110, 96
    v = Vox(L, W, 12, TX, origin=(0, W // 2, 0), name="gear", seed=6)
    hx0, hy0, hx1, hy1 = 2, -19, 38, 19
    v.box(hx0, hy0 + W // 2, 0, hx1, hy1 + W // 2, 2, "beam", DARKWOOD)
    for i in range(hx0 + 2, hx1 - 2):
        for j in range(hy0 + 2, hy1 - 2):
            dark = (i % 4 < 2) and (j % 4 < 2)
            v.box(i, j + W // 2, 1, i + 1, j + W // 2 + 1, 2, "paint" if dark else "beam", "#3a2a1e" if dark else "#dca870")
    for (x, y) in ((hx0, hy0), (hx1 - 2, hy0), (hx0, hy1 - 2), (hx1 - 2, hy1 - 2)):
        v.box(x, y + W // 2, 2, x + 2, y + W // 2 + 2, 3, "paint", IRON)
    GB.coil(v, 100, W // 2 + 12, 0, 6.0, turns=3)
    GB.coil(v, 98, W // 2 - 14, 0, 5.0)
    return v


# ---------------------------------------------------------------------------------------------------- assembly

def build():
    v = hull()
    parts = [v]
    mx = MAST_X + 3
    main, m_ends, m_corners = square_sail("sailMain", 96, 132, BW=27, emblem=LION, k=2, ey0=40, depth=12.0, seed=3)
    parts.append(main.at(m(mx), 0.0, m(YARD_Z)))
    tops, t_ends, t_corners = square_sail("sailTop", 62, 66, depth=8.0, seed=5)
    parts.append(tops.at(m(mx), 0.0, m(TOPYARD_Z)))
    zx = MIZ_X + 2
    miz, z_ends, z_corners = square_sail("sailMizzen", 56, 80, BW=16, emblem=FLEUR, k=2, ey0=24, depth=8.0, seed=7)
    parts.append(miz.at(m(zx), 0.0, m(MIZYARD_Z)))
    parts.append(rigging([
        (mx, YARD_Z, MAST_TOP - 30, (m_ends, m_corners), (CASTLE_X - 2.0, 20.0, CASTLE_Z + 7.0), (GATE[0] - 8.0, HW - 0.8, WALL_Z + RAIL_H - 0.5)),
        (mx, TOPYARD_Z, MAST_TOP - 2, (t_ends, t_corners), None, (MAST_X + 3.0, 8.5, NEST_Z + 5.5)),
        (zx, MIZYARD_Z, MIZ_TOP - 3, (z_ends, z_corners), (X0 + 3.0, 17.0, CASTLE_Z + 7.0), (X0 + 20.0, HW - 2.0, CASTLE_Z + 7.0))]))
    parts.append(gear().at(m(22), 0.0, m(DECK_Z)))
    parts.append(K.flag("cross", w=36, h=15, name="pennantMain").at(m(MAST_X + 4), 0.0, m(MAST_TOP + 5)))
    parts.append(K.flag("cross", w=30, h=13, name="pennantMizzen").at(m(MIZ_X + 3), 0.0, m(MIZ_TOP + 4)))
    # a banner with a gold saltire on each bow, hung from the rail
    for side in (-1, 1):
        x = 64.0
        ho = float(half(np.array([x]), 12)[0]) + 1.0
        zt = float(top(np.array([x]))[0]) + RAIL_H - 1.0
        b_ = K.banner("saltire", w=16, h=26, notch=5, name="bannerBow%d" % (side > 0))
        parts.append(b_.at(m(x), side * (m(ho) + TX), m(zt), rot=0 if side < 0 else 2))
    for q in parts:
        a = q.mesh_arrays()
        print("  part %-12s %6d faces" % (q.name, 0 if a is None else len(a["verts"])))
    ob = V.join(parts, NAME)
    co = np.array([p.co[:] for p in ob.data.vertices])
    lo, hi = co.min(axis=0), co.max(axis=0)
    print("%s bounds %s .. %s" % (NAME, np.round(lo, 3), np.round(hi, 3)))
    build.bounds = (lo, hi)
    return ob


def deck_meta():
    """What the game needs to know (metres, Blender axes; the game turns y round)."""
    return dict(
        capacity=dict(troops=len(SLOTS_MAIN) + len(SLOTS_FORE), heroes=len(SLOTS_STERN)),
        main=[[round(c, 3) for c in s] for s in SLOTS_MAIN], fore=[[round(c, 3) for c in s] for s in SLOTS_FORE],
        stern=[[round(c, 3) for c in s] for s in SLOTS_STERN],
        guns=[[round(c, 3) for c in g] for g in hull.guns],
        gate=dict(x=round(m((GATE[0] + GATE[1]) / 2.0), 3), y=round(m(HW), 3), z=round(m(DECK_Z), 3)),
        hull=dict(x0=m(X0 - 4), x1=m(X1 + 8), half_beam=round(m(HW + 2), 3), draught=round(-m(KEEL), 3), rail=m(WALL_Z + RAIL_H),
                  castle=m(CASTLE_Z + 7), mast=m(MAST_TOP + 16), mast_x=m(MAST_X + 3), mizzen=m(MIZ_TOP + 14), mizzen_x=m(MIZ_X + 2),
                  sail_half=6.2, mizzen_half=3.7))


def write_inl(meta):
    """Source/SovereignRealms/VLGalleonDeck.inl: the same numbers for the game, in Unreal's centimetres (y turned)."""
    def vec(s, flip=True):
        return "FVector(%.1ff, %.1ff, %.1ff)" % (s[0] * 100.0, (-s[1] if flip else s[1]) * 100.0, s[2] * 100.0)
    lines = ["// Written by Tools/blender/assets/galleon.py from the model's own plan: do not edit by hand.",
             "// Where units stand on SM_Galleon (cm, the ship's own space: +X the bow, Z up from the waterline), where its guns'",
             "// muzzles are, and its masts for the pointer. (It sails and docks by the troop ship's plan: VLTroopShipDeck.inl.)",
             "#pragma once", "namespace VLGalleonDeck", "{"]
    for (name, key, note) in (("Main", "main", "the main deck, aft of the main mast: soldiers"), ("Fore", "fore", "the main deck before it: archers first"),
                              ("Stern", "stern", "the stern castle: the heroes")):
        lines.append("\t// %s" % note)
        lines.append("\tstatic const FVector %s[] = { %s };" % (name, ", ".join(vec(s) for s in meta[key])))
    h = meta["hull"]
    lines += ["\t// the guns' muzzles on the starboard side (+Y), from the stern forward; the port side's: the same with -Y",
              "\tstatic const FVector Guns[] = { %s };" % ", ".join(vec(g, False) for g in meta["guns"]),
              "\t// the hull as it is drawn (the bowsprit apart), the railing's and the stern castle's tops, the mastheads and the",
              "\t// sails' half widths (the pointer's boxes)",
              "\tstatic constexpr float SternX = %.1ff, StemX = %.1ff, HalfBeam = %.1ff, RailZ = %.1ff, CastleZ = %.1ff;"
              % (h["x0"] * 100, h["x1"] * 100, h["half_beam"] * 100, h["rail"] * 100, h["castle"] * 100),
              "\tstatic constexpr float MastX = %.1ff, MastZ = %.1ff, SailHalf = %.1ff, MizzenX = %.1ff, MizzenZ = %.1ff, MizzenHalf = %.1ff;"
              % (h["mast_x"] * 100, h["mast"] * 100, h["sail_half"] * 100, h["mizzen_x"] * 100, h["mizzen"] * 100, h["mizzen_half"] * 100),
              "}", ""]
    path = INL or os.path.join(V.ROOT, "Source", "SovereignRealms", "VLGalleonDeck.inl")
    with open(path, "w", newline="\n") as f:
        f.write("\n".join(lines))
    print("wrote", path)


def check(meta):
    """The game sails and docks it by the troop ship's plan: the hull must lie (nearly) within that box."""
    h = meta["hull"]
    over = max(TS_STERN - h["x0"], m(X1) - TS_STEM, m(HW + 5) - TS_HALF - 0.55)
    print("hull against the troop ship's plan: stern %.2f (%.2f), stem %.2f (%.2f), half beam over the guns %.2f (%.2f + 0.55 kept off a quay)"
          % (h["x0"], TS_STERN, m(X1), TS_STEM, m(HW + 5), TS_HALF))
    assert over <= 0.4, "the hull outgrows the troop ship's plan by %.2f m: the game would lay it through a quay" % over
    assert abs(meta["gate"]["x"] - (-1.875)) < 0.01 and abs(meta["gate"]["z"] - 1.5) < 0.01, "the entry ports are not the troop ship's"


# ---------------------------------------------------------------------------------------------------- previews

def crew():
    """Stand-ins for the units at every place (previews only): a block the size of a unit's capsule."""
    import bpy
    obs = []
    for (slots, h_, col) in ((SLOTS_MAIN, 1.7, (0.75, 0.68, 0.5, 1)), (SLOTS_FORE, 1.7, (0.2, 0.42, 0.14, 1)), (SLOTS_STERN[:2], 1.9, (0.85, 0.6, 0.1, 1))):
        mt = bpy.data.materials.new("Crew")
        mt.use_nodes = True
        mt.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = col
        for (x, y, z) in slots:
            bpy.ops.mesh.primitive_cube_add(size=1.0, location=(x, y, z + h_ / 2.0))
            o = bpy.context.active_object
            o.scale = (0.6, 0.6, h_)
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
    ob = build()
    meta = deck_meta()
    check(meta)
    print("faces", ob["voxel_faces"])
    V.export_gltf(ob, collision="none", extra=dict(deck=meta))
    write_inl(meta)
    if NO_RENDER:
        if "--lod" in ARGS:
            make_lod()
        return
    GB.sea()
    preview("three", target=(1.5, 0, 8.0), az=148, el=16, dist=64, lens=50, res=(1280, 860), sun_az=120, sun_el=32)
    preview("side", target=(1.5, 0, 8.5), az=180, el=5, dist=66, lens=50, res=(1280, 860), sun_az=150, sun_el=30)
    preview("front", target=(0, 0, 8.5), az=90, el=8, dist=60, lens=50, res=(1280, 860), sun_az=-150, sun_el=30)
    preview("back", target=(0, 0, 7.0), az=-40, el=22, dist=64, lens=50, res=(1280, 860), sun_az=-130, sun_el=30)
    preview("play", target=(0, 0, 2.0), az=28, el=48, dist=150, lens=50, res=(1280, 860), sun_az=-130, sun_el=35)
    men = crew()
    preview("deck", target=(1.0, 0, 3.0), az=200, el=52, dist=34, lens=50, res=(1280, 860), sun_az=120, sun_el=40)
    if "--lod" in ARGS:
        make_lod()                                             # (last: it clears the scene)


if __name__ == "__main__":
    main()
