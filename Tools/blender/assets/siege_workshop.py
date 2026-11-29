"""siege_workshop: the Siege Workshop, where catapults are built (Saved/AgentRefs/siege_workshop_ref.png).

  SM_SiegeWorkshop   an open timber-and-stone workshop of two floors under a green tiled roof (stone piers below, a
                     plank gallery with a rail above, a stair up to it at the right end), a crane beam run out from
                     the left gable with a block of stone hanging from it over a stone bin, a big catapult banner on
                     that gable, lanterns on the posts; in front and to the left a dirt yard inside a timber rail fence
                     with stone lantern pillars, a gate with two banner posts, and a catapult standing in the yard
                     (the unit's own model, Tools/blender/assets/catapult.py, its arm level).

Pivot: the centre of the whole footprint (17.5 x 14.5 m), ground z = 0. The hall is at the back right (+X, +Y); its
open side and the gate face -Y (the front). Everything is one mesh; the banners are cloth (they sway, the enemy's
are red). The door (where a new catapult appears: UVLBattle::FrontOf, 2.5 m in front of the middle) is open yard.
The helpers of the archery range's hall are reused (archery_hall.py: the stepped roof, braces, studs, lanterns).

Run:  Blender -b --factory-startup --python Tools/blender/assets/siege_workshop.py -- [--no-render] [--views=a,b] [--samples N]
"""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np
import voxlib as V
import voxkit as K
from voxlib import Vox
import archery_hall as AH
import catapult as CAT

ARGS = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
NO_RENDER = "--no-render" in ARGS
VIEWS = [n for a in ARGS if a.startswith("--views=") for n in a.split("=", 1)[1].split(",")]
SAMPLES = int(ARGS[ARGS.index("--samples") + 1]) if "--samples" in ARGS else 32
TASK = "siege_workshop"

VX = 0.125
NX, NY, NZ = 140, 116, 72            # 17.5 x 14.5 x 9 m
OX, OY = 70, 56                      # the voxel that becomes (0, 0)

STEEL = "#aeb2ba"
BACKWALL = "#a89484"
YARD = "#e6ab6c"
PIER = ["#d8d0c4", "#c8c0b4", "#e2dacd"]
ROPE = "#dcc08a"
ROPE_D = "#b89a62"
BOULDER = ["#f0ece4", "#d6d2ca", "#c2beb6", "#e4e0d8"]

# the hall's plan (voxels)
POSTS = [(46, 50), (74, 78), (102, 106), (130, 134)]     # the four front posts: x = -3, +0.5, +4, +7.5 m
FRONT0, FRONT1 = 68, 72              # the front post line (y 1.5 .. 2.0 m)
BACK0, BACK1 = 106, 110              # the back wall (y 6.25 .. 6.75 m)
ROOF0, ROOF1 = 64, 112               # the roof's front and back eaves
FLOOR = 20                           # the gallery's floor (2.5 m)
EAVE = 36                            # where the roof starts (4.5 m)
FENCE_Y = 6                          # the front fence line (y = -6.25 m)
FENCE_X = 5                          # the left fence line (x = -8.1 m)
GAP = (58, 82)                       # the gate (x -1.5 .. +1.5 m)

EMBLEM = [                           # a catapult: the frame, the arm thrown up, the shot, two wheels
    ".........TT.",
    "........TTT.",
    ".......TT...",
    "....T.TT....",
    "...TTTT.....",
    "...T.TT.....",
    "..T.TT.T....",
    "..TTT...T...",
    ".TTTTTTTTTT.",
    ".TT......TT.",
    ".TT......TT.",
]


def banner(w=16, h=26, notch=5, scale=1, name="banner", rod="beam"):
    """archery_hall.banner with the catapult emblem (each of its pixels `scale` texels). Origin: the middle of the top
    of the rod; the cloth hangs below it facing -Y and sways in game."""
    ew, eh = len(EMBLEM[0]) * scale, len(EMBLEM) * scale
    ex0 = (w - ew) // 2
    ey0 = 3
    inside = np.zeros((h, w), bool)
    for j in range(h):
        for i in range(w):
            k = j - (h - notch)
            cut = k >= 0 and abs(i - (w - 1) / 2.0) < (k + 1) * (w / 2.0 - 2) / notch
            inside[j, i] = not cut
    v = Vox(w + 4, 2, h + 2, V.TEXEL, origin=((w + 4) / 2.0, 1, h + 2), name=name)
    for j in range(h):
        for i in range(w):
            if not inside[j, i]:
                continue
            border = i == 0 or i == w - 1 or j == h - 1 or (j + 1 < h and not inside[j + 1, i]) \
                or (i > 0 and not inside[j, i - 1]) or (i + 1 < w and not inside[j, i + 1])
            col = "gold" if border else "banner"
            pj, pi = (j - ey0) // scale, (i - ex0) // scale
            if not border and j >= ey0 and i >= ex0 and pj < len(EMBLEM) and pi < len(EMBLEM[0]) and EMBLEM[pj][pi] != ".":
                col = "gold_light" if (pj + pi) % 4 == 0 else "gold"
            elif not border and (i * 7 + j * 3) % 11 == 0:
                col = "banner_dark"
            z = h - 1 - j
            v.box(i + 2, 0, z, i + 3, 1, z + 1, "paint", col)
    v.box(0, 0, h, w + 4, 2, h + 2, rod)
    v.box(0, 0, h, 2, 2, h + 2, "gold")
    v.box(w + 2, 0, h, w + 4, 2, h + 2, "gold")
    v.hang(region=(0, 0, 0, w + 4, 2, h))
    return v


def barrel():
    v = Vox(8, 8, 9, VX, origin=(4, 4, 0), name="barrel")
    v.cylinder(4, 4, 0, 8, 3.1, "plank")
    v.cylinder(4, 4, 1, 7, 3.6, "plank")
    for z in (1, 6):
        ring = Vox(8, 8, 9, VX)
        ring.cylinder(4, 4, z, z + 1, 3.9, "metal")
        v.stamp(ring, 0, 0, 0)
    v.cylinder(4, 4, 7, 8, 2.3, "plank", "#c89a66")
    return v


def easel(name="easel"):
    """The drawing of a catapult on a board on an A-frame (6.25 cm voxels). Origin: the middle of its base; faces -Y."""
    e = Vox(26, 14, 30, V.TEXEL, origin=(13, 7, 0), name=name)
    for s in (-1, 1):
        for zz in range(0, 24):
            off = 9 - zz // 6
            e.box(13 + s * off - 1, 5, zz, 13 + s * off + 1, 7, zz + 1, "post")
    for zz in range(0, 24):
        yy = 7 + int(round((23 - zz) * 6 / 23.0))
        e.box(12, yy, zz, 14, yy + 2, zz + 1, "post")
    e.box(2, 3, 9, 24, 5, 11, "beam")                                # the ledge
    e.box(1, 4, 11, 25, 5, 28, "plank", "#f0c890")                   # the board
    e.box(2, 3, 12, 24, 4, 27, "paint", "cream")                     # the sheet
    ink = "#7a4a24"
    for j, row in enumerate(EMBLEM):                                 # the drawing, in brown ink
        for i, ch in enumerate(row):
            if ch != ".":
                e.set(7 + i, 2, 25 - j, "paint", ink)
                e.set(7 + i, 3, 25 - j, "paint", ink)
    e.box(2, 3, 12, 24, 4, 13, "paint", "cream_dark")
    return e


def stone_block():
    """The block the crane holds: dressed stones bound with rope (12.5 cm voxels). Origin: the middle of its top."""
    b = Vox(10, 10, 9, VX, origin=(5, 5, 8), name="block", seed=6)
    rng = np.random.default_rng(4)
    for x in range(1, 9, 4):
        for y in range(1, 9, 4):
            for z in range(0, 8, 4):
                b.box(x, y, z, x + 4, y + 4, z + 4, "stone", BOULDER[int(rng.integers(0, 4))])
    b.box(4, 0, 0, 5, 10, 8, "paint", ROPE)                           # the rope round it, both ways
    b.box(0, 5, 0, 10, 6, 8, "paint", ROPE)
    b.box(4, 0, 8, 5, 10, 9, "paint", ROPE)
    b.box(0, 5, 8, 10, 6, 9, "paint", ROPE)
    b.box(4, 5, 8, 5, 6, 9, "paint", ROPE_D)
    return b


def stone_bin():
    """A low bin of boards heaped with stones for the catapults (12.5 cm voxels). Origin: the middle of its base."""
    s = Vox(18, 14, 12, VX, origin=(9, 7, 0), name="bin", seed=8)
    s.box(0, 0, 0, 18, 14, 6, "plank")
    s.frame(0, 0, 0, 18, 14, 6, "beam")
    s.box(1, 1, 5, 17, 13, 6, None)
    rng = np.random.default_rng(2)
    for x in range(1, 16, 3):
        for y in range(1, 12, 3):
            h = int(rng.integers(1, 4)) + (2 if 4 <= x <= 10 and 3 <= y <= 8 else 0)
            s.box(x, y, 4, x + 3, y + 3, 4 + h + 1, "stone", BOULDER[int(rng.integers(0, 4))])
    for (x, y, z, f) in ((9, 0, 3, "-y"), (0, 7, 3, "-x"), (17, 7, 3, "+x")):
        AH.stud(s, x, y, z, f)
    return s


# ====================================================================================================== the hall

def hall(v, c):
    X0, X1 = POSTS[0][0], POSTS[-1][1]                               # 46 .. 134
    # ---- the floor: packed earth a voxel above the yard, a stone curb along the front
    AH.cbox(c, X0, FRONT1, 0, X1, BACK0, 2, "cobble", "#d8a068")
    v.box(X0 + 4, FRONT0, 0, X1 - 4, FRONT1, 2, "stone", "#d8d0c4")
    for x in range(X0 + 4, X1 - 4, 4):
        if (x // 4) % 2:
            v.box(x, FRONT0, 0, x + 4, FRONT1, 2, "stone", "#c4bcb0")
    # ---- the back wall and the right end wall: stone below, dark brick above, timber plates
    AH.cbox(c, X0, BACK0, 0, X1, BACK1, EAVE, "brick", BACKWALL)
    AH.cbox(c, X1 - 4, FRONT1, 0, X1, BACK0, EAVE, "brick", BACKWALL)
    AH.cbox(c, X0, BACK0, 0, X1, BACK1, 8, "stone", "#d0c8bc")
    AH.cbox(c, X1 - 4, FRONT1, 0, X1, BACK0, 8, "stone", "#d0c8bc")
    c.tint("brick", "#9c8878", p=0.12, seed=11, cell=2)
    for (x0, x1) in POSTS:                                            # posts on both faces of the back wall
        v.box(x0, BACK0 - 1, 0, x1, BACK0, EAVE, "post")
        v.box(x0, BACK1, 0, x1, BACK1 + 1, EAVE, "post")
        v.box(x0 - 1, BACK1 - 1, 0, x1 + 1, BACK1 + 2, 6, "stone", "#d0c8bc")
    for z in (FLOOR - 2, EAVE - 4):
        v.box(X0, BACK0 - 1, z, X1, BACK0 + 1, z + 4 if z > FLOOR else z + 2, "beam")
        v.box(X0, BACK1, z, X1, BACK1 + 1, z + (4 if z > FLOOR else 2), "beam")
        v.box(X1, FRONT0, z, X1 + 1, BACK1, z + (4 if z > FLOOR else 2), "beam")
    v.box(X1, (FRONT1 + BACK0) // 2 - 2, 0, X1 + 1, (FRONT1 + BACK0) // 2 + 2, EAVE, "post")
    # two small windows high in the back wall and one in the end wall (they glow)
    for x in (62, 90, 118):
        v.box(x - 3, BACK1, 25, x + 3, BACK1 + 1, 32, "beam")
        v.box(x - 2, BACK1 - 1, 26, x + 2, BACK1 + 1, 31, "window")
    # ---- the front: stone piers below, timber posts above, the bressummer (the gallery's front beam) between
    for i, (x0, x1) in enumerate(POSTS):
        for z in range(0, FLOOR - 2, 4):
            v.box(x0 - 1, FRONT0 - 1, z, x1 + 1, FRONT1 + 1, z + 4, "stone", PIER[(z // 4 + i) % 3])
        v.box(x0 - 2, FRONT0 - 2, 0, x1 + 2, FRONT1 + 2, 3, "stone", "#d0c8bc")
        v.box(x0 - 2, FRONT0 - 2, FLOOR - 4, x1 + 2, FRONT1 + 2, FLOOR - 2, "stone", "#e4dccf")
        v.box(x0, FRONT0, FLOOR + 2, x1, FRONT1, EAVE, "post")
    v.chunky("stone", p=0.3, seed=2, region=(0, FRONT0 - 3, 0, NX, FRONT1 + 3, FLOOR))
    v.box(X0 - 2, FRONT0 - 1, FLOOR - 2, X1, FRONT1, FLOOR + 2, "beam")
    for (x0, x1) in POSTS:
        AH.stud(v, (x0 + x1) // 2, FRONT0 - 1, FLOOR, "-y")
        v.box(x0, FRONT0, FLOOR - 2, x1, BACK0, FLOOR, "beam")       # the joists across the hall
    # knee braces under the bressummer and under the eave beam
    for (x0, x1) in POSTS[:-1]:
        AH.brace(v, x1, FRONT0, FRONT1 - 1, FLOOR - 8, +1, 6)
    for (x0, x1) in POSTS[1:]:
        AH.brace(v, x0, FRONT0, FRONT1 - 1, FLOOR - 8, -1, 6)
    # ---- the gallery: a plank floor, a rail along its front and its open left end
    AH.cbox(c, X0, FRONT0, FLOOR, X1 - 4, BACK0, FLOOR + 2, "plank")
    c.tint("plank", "#ead2b0", p=0.3, seed=3, cell=2)
    RAIL = FLOOR + 2
    v.box(X0, FRONT0 - 1, RAIL + 6, 128, FRONT0 + 1, RAIL + 8, "beam")       # (open at the right end: the stair's landing)
    v.box(X0, FRONT0 - 1, RAIL + 3, 128, FRONT0 + 1, RAIL + 4, "beam")
    for x in range(X0 + 9, 128, 9):
        if not any(x0 - 3 < x < x1 + 2 for (x0, x1) in POSTS):
            v.box(x, FRONT0 - 1, RAIL, x + 2, FRONT0 + 1, RAIL + 8, "post")
    v.box(X0 - 1, FRONT1, RAIL + 6, X0 + 1, BACK0, RAIL + 8, "beam")
    v.box(X0 - 1, FRONT1, RAIL + 3, X0 + 1, BACK0, RAIL + 4, "beam")
    for y in range(FRONT1 + 8, BACK0 - 4, 9):
        v.box(X0 - 1, y, RAIL, X0 + 1, y + 2, RAIL + 8, "post")
    # ---- the eave beam, the tie beams, the left gable's post and frame
    v.box(X0 - 2, FRONT0 - 1, EAVE - 4, X1 + 2, FRONT1, EAVE, "beam")
    for (x0, x1) in POSTS:
        v.box(x0, FRONT0, EAVE - 4, x1, BACK0, EAVE, "beam")
        AH.stud(v, (x0 + x1) // 2, FRONT0 - 1, EAVE - 2, "-y")
    for (x0, x1) in POSTS[:-1]:
        AH.brace(v, x1, FRONT0, FRONT1 - 1, EAVE - 9, +1, 5)
    for (x0, x1) in POSTS[1:]:
        AH.brace(v, x0, FRONT0, FRONT1 - 1, EAVE - 9, -1, 5)
    MID = (ROOF0 + ROOF1) // 2                                        # 88: under the ridge
    v.box(X0, MID - 2, 0, X0 + 4, MID + 2, EAVE + 14, "post")         # the gable post, down to a stone foot
    v.box(X0 - 1, MID - 3, 0, X0 + 5, MID + 3, 6, "stone", "#d8d0c4")
    v.box(X0, FRONT0, EAVE - 4, X0 + 4, BACK0, EAVE, "beam")
    # ---- the roof
    top = AH.hall_roof(v, c, X0 - 4, X1 + 4, ROOF0, ROOF1, EAVE, seed=0)
    c.scatter("roof", "moss", p=0.04, seed=4, direction="+z")
    c.tint("roof", "#a8b88a", p=1.0, seed=5)
    c.tint("roof", "#c8d898", p=0.2, seed=6)
    c.tint("roof", "#88a06c", p=0.18, seed=8)
    # ---- the stair to the gallery, along the front of the right bay: up from the middle towards the right end
    SY0, SY1 = FRONT0 - 12, FRONT0 - 2                                # 1.25 m wide, clear of the piers
    for k in range(10):
        xs = 108 + 2 * k
        v.box(xs, SY0, 2 * k, xs + 2, SY1, 2 * k + 2, "plank", "#e2b684" if k % 2 else "#eec696")
        v.box(xs, SY0, max(0, 2 * k - 3), xs + 2, SY0 + 1, 2 * k + 2, "beam")
        v.box(xs, SY1 - 1, max(0, 2 * k - 3), xs + 2, SY1, 2 * k + 2, "beam")
    v.box(128, SY0, FLOOR - 2, 134, FRONT0, FLOOR, "plank")           # the landing, onto the gallery
    v.box(128, SY0, FLOOR - 4, 134, SY0 + 1, FLOOR, "beam")
    for (x, y) in ((132, SY0), (132, SY1 - 2), (120, SY0), (120, SY1 - 2)):
        v.box(x, y, 0, x + 2, y + 2, FLOOR - 2 if x == 132 else 10, "post")
    for k in range(0, 10, 3):                                         # the hand rail's posts, and the rail stepping up
        xs = 108 + 2 * k
        v.box(xs, SY0, 2 * k + 2, xs + 1, SY0 + 1, 2 * k + 9, "post")
    for k in range(10):
        xs = 108 + 2 * k
        v.box(xs, SY0, 2 * k + 8, xs + 2, SY0 + 1, 2 * k + 10, "beam")
    v.box(128, SY0, FLOOR + 6, 134, SY0 + 1, FLOOR + 8, "beam")
    v.box(133, SY0, FLOOR, 134, SY0 + 1, FLOOR + 8, "post")
    # ---- lanterns: on the piers' posts, under the gallery, on the back wall
    AH.hang_lantern(v, POSTS[1][0], FRONT0 - 1, FLOOR - 5, out=(0, -1))
    AH.hang_lantern(v, POSTS[2][0], FRONT0 - 1, FLOOR - 5, out=(0, -1))
    AH.hang_lantern(v, POSTS[0][1] + 1, FRONT0 + 1, EAVE - 5, out=(1, 0))
    AH.hang_lantern(v, POSTS[2][0] - 1, FRONT0 + 1, EAVE - 5, out=(-1, 0))
    K.wall_lantern(v, 62, BACK0 - 1, 15)
    K.wall_lantern(v, 118, BACK0 - 1, 15)
    # ---- the workshop's things: crates, barrels, a bench with a mallet, timber stacked on the gallery
    for (cx, cy, cz, s) in ((124, 100, 2, 6), (117, 101, 2, 6), (121, 100, 8, 5), (126, 92, 2, 5), (58, 101, 2, 6), (58, 101, 8, 5),
                            (84, 100, FLOOR + 2, 6), (91, 101, FLOOR + 2, 5), (86, 100, FLOOR + 8, 5), (124, 99, FLOOR + 2, 6)):
        v.stamp(AH.crate(s), cx, cy, cz)
    v.stamp(barrel(), 66, 101, 2)
    v.stamp(barrel(), 108, 101, 2)
    v.stamp(barrel(), 112, 99, FLOOR + 2)
    v.box(72, 96, 2, 96, 104, 3, "beam")                              # a work bench against the back wall
    v.box(72, 96, 8, 96, 104, 10, "plank", "#eec696")
    for x in (72, 94):
        for y in (96, 102):
            v.box(x, y, 2, x + 2, y + 2, 8, "post")
    v.box(76, 98, 10, 82, 100, 12, "beam")                            # a mallet and a length of rope on it
    v.box(78, 97, 10, 80, 103, 11, "post")
    v.box(86, 98, 10, 92, 102, 11, "paint", ROPE)
    v.box(88, 99, 11, 91, 101, 12, "paint", ROPE_D)
    for k in range(4):                                                # beams stacked on the gallery's left end
        v.box(50, 86 + 3 * k, FLOOR + 2, 72, 88 + 3 * k, FLOOR + 5, "beam", "#ffffff" if k % 2 else "#e8d8c4")
    for k in range(3):
        v.box(52, 87 + 3 * k, FLOOR + 5, 70, 89 + 3 * k, FLOOR + 8, "beam", "#e8d8c4" if k % 2 else "#ffffff")
    v.tint("plank", "#ead2b0", p=0.25, seed=3, cell=2)
    # a little green: vines off the eave and down the piers
    for (vx_, ln) in ((49, 4), (75, 3), (104, 5), (131, 3)):
        v.box(vx_, FRONT0 - 2, EAVE - 2 - ln, vx_ + 1, FRONT0 - 1, EAVE - 2, "leaves", "#d8f0a0")
    v.scatter("stone", "mossy_stone", p=0.08, seed=5, region=(0, 0, 0, NX, NY, 10))
    return top


def crane(v, top):
    """The crane: a beam run out from the left gable under the ridge, braced back to the gable post, a rope down."""
    MID = (ROOF0 + ROOF1) // 2
    X0 = POSTS[0][0]
    z = top - 8
    v.box(14, MID - 2, z, X0 + 16, MID + 2, z + 4, "beam")
    v.box(12, MID - 3, z - 1, 15, MID + 3, z + 5, "stone", "#d8d0c4")             # shod with stone at its end
    AH.stud(v, 11, MID, z + 2, "-x")
    AH.stud(v, 13, MID - 3, z + 2, "-y")
    for k in range(11):                                               # the brace, stepping up from the gable post
        xx = X0 - 1 - k
        v.box(xx - 1, MID - 1, z - 12 + k, xx + 1, MID + 1, z - 10 + k, "beam", "#ffffff" if k % 2 else "#e8d8c4")
    v.box(20, MID - 3, z - 1, 24, MID + 3, z + 5, "paint", ROPE)                  # the rope lashed round the beam
    v.box(21, MID - 3, z - 1, 22, MID + 3, z + 5, "paint", ROPE_D)
    v.box(23, MID - 3, z - 1, 24, MID + 3, z + 5, "paint", ROPE_D)
    hang = 30                                                         # the block's top (3.75 m)
    v.box(22, MID, hang, 23, MID + 1, z - 1, "paint", ROPE)
    return (22.5 - OX) * VX, (MID + 0.5 - OY) * VX, hang * VX


def fence(v):
    """The rail fence: chunky posts with iron bands and a stud on top, two rails (archery_hall.fence, our plan)."""
    def post(x, y):
        v.box(x - 1, y - 1, 0, x + 2, y + 2, 9, "post")
        v.box(x - 1, y - 1, 9, x + 2, y + 2, 10, "beam")
        v.box(x - 1, y - 1, 6, x + 2, y + 2, 7, "metal", "iron")
        v.box(x - 1, y - 1, 3, x + 2, y + 2, 4, "metal", "iron")
        v.set(x, y, 10, "paint", STEEL)

    def rails_x(x0, x1, y):
        v.box(x0, y - 1, 6, x1, y + 1, 8, "beam")
        v.box(x0, y - 1, 3, x1, y + 1, 5, "beam")

    def rails_y(x, y0, y1):
        v.box(x - 1, y0, 6, x + 1, y1, 8, "beam")
        v.box(x - 1, y0, 3, x + 1, y1, 5, "beam")

    fy, lx, rx, by = FENCE_Y + 1, FENCE_X + 1, POSTS[-1][1] - 2, BACK1 - 1
    rails_x(lx, GAP[0], fy)
    rails_x(GAP[1], rx, fy)
    for x in list(range(lx + 11, GAP[0] - 8, 11)) + list(range(GAP[1] + 14, rx - 6, 11)):
        post(x, fy)
    rails_y(lx, fy, by)                                               # the left side, all the way back
    for y in range(fy + 11, by - 4, 11):
        post(lx, y)
    rails_y(rx, fy, FRONT0 - 12)                                      # the right side, back to the stair
    for y in range(fy + 11, FRONT0 - 14, 11):
        post(rx, y)
    post(rx, FRONT0 - 13)
    rails_x(lx, POSTS[0][0], by)                                      # the back, from the corner to the hall
    for x in range(lx + 11, POSTS[0][0] - 4, 11):
        post(x, by)


def lantern_pillar(v, x, y, h=12):
    v.box(x - 3, y - 3, 0, x + 3, y + 3, 1, "stone", "#d0c8bc")
    v.box(x - 3, y - 3, 1, x + 3, y + 3, h, "stone", "#d8d0c4")
    for zz in range(4, h, 4):
        v.box(x - 3, y - 3, zz, x + 3, y + 3, zz + 1, "stone", "#c8c0b4")
    v.box(x - 3, y - 3, h, x + 3, y + 3, h + 1, "stone", "#ece4d8")
    AH.lantern(v, x, y, h + 1)


def banner_post(v, x, y, h=17):
    v.box(x - 2, y - 2, 0, x + 2, y + 2, 3, "stone", "#d8d0c4")
    v.box(x - 1, y - 1, 3, x + 1, y + 1, h, "post")
    v.box(x - 4, y - 1, h - 2, x + 4, y + 1, h, "beam")
    v.box(x - 1, y - 1, h, x + 1, y + 1, h + 1, "beam")
    v.set(x - 4, y - 1, h - 2, "gold")
    v.set(x + 3, y - 1, h - 2, "gold")
    return h - 2


def path(v):
    """Stone slabs in the gate, out to the front edge, and a threshold row at the fence line."""
    rng = np.random.default_rng(7)
    for x in range(GAP[0], GAP[1], 4):
        for y in range(FENCE_Y - 5, FENCE_Y + 6, 4):
            if FENCE_Y - 1 <= y < FENCE_Y + 3:
                continue
            v.box(x, y, 0, x + 4, y + 4, 1, "stone", ["#d8d0c4", "#c8c0b4", "#e2dacd", "#bcb4a8"][int(rng.integers(0, 4))])
    v.box(GAP[0] - 1, FENCE_Y, 0, GAP[1] + 1, FENCE_Y + 3, 2, "stone", "#d0c8bc")


def yard():
    """The dirt yard: one layer of 25 cm voxels, its top at z = 0.125, grass creeping in along the fence. It runs under
    the whole plot left of and in front of the hall."""
    x0, y0 = (FENCE_X + 1 - OX) * VX, (FENCE_Y + 1 - OY) * VX
    nx = int(round(((POSTS[-1][1] - 1 - OX) * VX - x0) / 0.25))
    ny = int(round(((BACK1 - 1 - OY) * VX - y0) / 0.25))
    g = Vox(nx, ny, 1, 0.25, origin=(0, 0, 0), name="yard", seed=5)
    g.box(0, 0, 0, nx, ny, 1, "cobble", YARD)
    rng = np.random.default_rng(3)
    n = V.noise3((nx, ny, 1), 5, seed=9)[:, :, 0]
    hx = int(round(((POSTS[0][0] - OX) * VX - x0) / 0.25))             # the hall's own floor is its own
    hy = int(round(((FRONT0 - OY) * VX - y0) / 0.25))
    for i in range(nx):
        for j in range(ny):
            if i >= hx and j >= hy:
                g.set(i, j, 0, None)
                continue
            edge = min(i, j, nx - 1 - i if j < hy else 99, ny - 1 - j if i < hx else 99)
            if edge == 0 and rng.random() < 0.75 or edge == 1 and rng.random() < 0.35 or edge == 2 and rng.random() < 0.1:
                g.set(i, j, 0, "grass")
            elif n[i, j] > 0.62:
                g.set(i, j, 0, "cobble", "#d89a5c")
            elif n[i, j] < 0.36:
                g.set(i, j, 0, "cobble", "#eebb80")
    gx0 = int(round(((GAP[0] - OX) * VX - x0) / 0.25))
    gx1 = int(round(((GAP[1] - OX) * VX - x0) / 0.25))
    g.clear(gx0, 0, 0, gx1, 2, 1)
    g.tint("cobble", "#f0b878", p=0.15, seed=4)
    return g.at(x0, y0, -0.125)


def tufts(seed=2):
    rng = np.random.default_rng(seed)
    out = []
    spots = [(-7.8, -5.7), (-7.7, -2.0), (-7.8, 1.6), (-7.8, 5.2), (7.6, -5.4), (7.7, -2.2), (-5.2, -5.9), (-2.6, -6.0),
             (3.0, -5.9), (6.0, -5.8), (-8.7, -6.8), (8.6, -6.7), (-4.0, -6.9), (5.0, -6.9), (-6.0, 6.3), (-4.0, 6.2)]
    for k, (x, y) in enumerate(spots):
        f = Vox(8, 8, 6, 0.0625, origin=(4, 4, 0), seed=k)
        for _ in range(7):
            fx, fy = int(rng.integers(0, 8)), int(rng.integers(0, 8))
            f.box(fx, fy, 0, fx + 1, fy + 1, int(rng.integers(2, 5)), "leaves", "#c8e878")
        if k % 3 == 0:
            fx, fy = int(rng.integers(2, 6)), int(rng.integers(2, 6))
            f.box(fx, fy, 0, fx + 1, fy + 1, 4, "leaves", "#b8e070")
            f.set(fx, fy, 4, "paint", ["flower_white", "flower_yellow", "flower_pink"][k % 3])
        out.append(f.at(x, y, 0.125 if -8.0 < x < 7.9 and y > -6.2 else 0.0))
    return out


def build():
    v = Vox(NX, NY, NZ, VX, origin=(OX, OY, 0), name="hall", seed=21)
    c = Vox(NX // 2, NY // 2, NZ // 2, 2 * VX, origin=(OX // 2, OY // 2, 0), name="coarse", seed=22)
    top = hall(v, c)
    hook = crane(v, top)
    fence(v)
    fy = FENCE_Y + 1
    lantern_pillar(v, FENCE_X + 1, fy)
    lantern_pillar(v, POSTS[-1][1] - 2, fy)
    lantern_pillar(v, GAP[0] - 3, fy, h=14)
    lantern_pillar(v, GAP[1] + 3, fy, h=14)
    lantern_pillar(v, FENCE_X + 1, BACK1 - 1)
    bl = banner_post(v, GAP[0] - 12, FENCE_Y - 1)
    br = banner_post(v, GAP[1] + 12, FENCE_Y - 1)
    path(v)
    # crates and a barrel by the stone bin, in the yard's back corner
    for (cx, cy, cz, s) in ((12, 100, 1, 6), (12, 100, 7, 5), (20, 102, 1, 5)):
        v.stamp(AH.crate(s), cx, cy, cz)
    v.stamp(barrel(), 34, 102, 1)
    v.chunky("stone", p=0.2, seed=8, region=(0, 0, 0, NX, 14, 16))

    parts = [v, c, yard()]
    MID = (ROOF0 + ROOF1) // 2
    parts.append(stone_block().at(hook[0], hook[1], hook[2]))
    parts.append(stone_bin().at(hook[0], hook[1], 0.125))
    parts.append(easel().at((88 - OX) * VX, (84 - OY) * VX, 0.25))
    # the catapult in the yard: the unit's own grids, side on to the gate, its arm level
    parts += CAT.display_grids(-4.6, -1.9, 0.125, rot=1)
    # banners: the big one on the left gable (turned to face -X), two on the gate's posts, one on the front eave
    parts.append(banner(26, 34, notch=6, scale=2, name="big").at((POSTS[0][0] - 5 - OX) * VX - 0.07, (MID - 11 - OY) * VX, (EAVE + 3) * VX, rot=3))
    for (bx, bz) in ((GAP[0] - 12, bl), (GAP[1] + 12, br)):
        parts.append(banner(14, 20, notch=4, name="post").at((bx - OX) * VX, (FENCE_Y - 1 - OY) * VX - 0.19, bz * VX + 0.02))
    parts.append(banner(16, 24, notch=5, name="eave").at((POSTS[1][1] + 12 - OX) * VX, (FRONT0 - 2 - OY) * VX + 0.02, (EAVE - 4) * VX))
    parts += tufts()
    ob = V.join(parts, "SM_SiegeWorkshop")
    AH.drop_bottom(ob, zs=(0.0, -0.125))
    return ob


def preview(tag, **kw):
    if NO_RENDER or (VIEWS and tag not in VIEWS):
        return
    kw.setdefault("samples", SAMPLES)
    AH.render(os.path.join(V.PREVIEWS, "%s_%s.png" % (TASK, tag)), **kw)


def main():
    V.reset_scene()
    ob = build()
    print("faces", ob["voxel_faces"])
    V.export_gltf(ob, collision="complex")
    preview("ref", target=(0.0, 0.4, 2.4), az=-35, el=33, dist=38, lens=45, res=(1280, 800), sun_az=-125, sun_el=30)
    preview("front", target=(0, 0, 2.6), az=0, el=12, dist=44, lens=50, res=(1280, 720), sun_az=-150, sun_el=30)
    preview("back", target=(0, 0, 2.6), az=200, el=30, dist=42, lens=50, res=(1280, 720))
    preview("right", target=(0, 0.5, 2.4), az=60, el=24, dist=40, lens=50, res=(1280, 720), sun_az=-150, sun_el=30)


if __name__ == "__main__":
    main()
