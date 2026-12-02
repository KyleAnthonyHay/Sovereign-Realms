"""ports: the harbour kit (References/RealmV2/port.png; the facelift of 2026-12-01 after
C:/Dev/SR-batch-1201/dock_facelift_reference.png), in the house style on the 12.5 cm grid. The quay itself is each
island's rock, the T pier is SM_Dock (dock.py: it also makes SM_Port_Rowboat); these stand on and by the quay:

    Blender -b --factory-startup --python Tools/blender/assets/ports.py -- [--no-render] [--only=warehouse,crane,...] [--back]

  SM_Port_Warehouse  the harbour house: a timber frame on a stone footing, a steep green roof, a chimney, a cross
                     gable with a hoist over the great door, steps, the striped awning over crates, barrels and
                     sacks, lit windows, planters, the anchor banner. The same plan as the hut it replaced.
                     THE GAME FINDS THE HARBOUR BY THIS MESH'S NAME (UVLHarbours, VLDock.cpp): keep the name.
  SM_Port_Crane      the harbour crane: a stone foot, a king post and jib with iron bands, a winch, a crate on its chain
  SM_Port_Tower      the harbour watch tower: stone, a green roof in two tiers, a lit lantern room, anchor banners
  SM_Port_Arch       the arch of the tunnel into the cliff (its back stands against the rock)
  SM_Port_Pier       a finger pier 2.5 x 10 m on timber piles (laid as SM_Dock: origin at the land end, deck top z = 0)
  SM_Port_PierLong   the same pier 22 m long: the fingers of the slips the ships lie in (dress_harbours.py; 2026-12-02)
  SM_Port_Bollard    a mooring bollard with a coil of rope (no collision)
  SM_Port_Nets       fishing nets on a drying rack (no collision)
  SM_Port_Boardwalk  a 3 x 6 m stretch of plank walk, 6 cm thick, to lay on a quay (no collision)
Fronts face -Y. Tools/ue/dress_harbours.py lays them out in the levels.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import numpy as np
import voxlib as V
import voxkit as K
from voxlib import Vox, PAL

VOX = 0.125
ARGS = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
STONE = ["#ffffff", "#f3eee4", "#e6e1d8", "#dad5cc", "#f1e8d8", "#d0cbc3"]
GREEN, GREEN_D, GREEN_L = "#2f7a3a", "#235c2c", "#3f9448"
CREAM, NAVY = PAL["cream"], "#27456e"


def masonry(v, x0, y0, z0, x1, y1, z1, seed, course=4):
    r = np.random.default_rng(seed)
    z = z0
    while z < z1:
        zt = min(z + course, z1)
        x = x0
        while x < x1:
            w = int(r.integers(3, 8))
            xt = x1 if x1 - (x + w) < 2 else x + w
            v.box(x, y0, z, xt, y1, zt, "mossy_stone" if r.random() < 0.1 else "stone", STONE[int(r.integers(0, len(STONE)))])
            x = xt
        z = zt


def roof(v, x0, y0, z0, x1, y1, rise, over=2):
    """A gabled roof, its ridge along x: courses of green, a darker one every third."""
    half = (y1 - y0) // 2 + over
    for k in range(half):
        zz = z0 + int(k * rise / half)
        col = GREEN_D if k % 3 == 2 else (GREEN_L if k % 3 == 0 else GREEN)
        v.box(x0 - over, y0 - over + k, zz, x1 + over, y0 - over + k + 2, zz + 2, "paint", col)
        v.box(x0 - over, y1 + over - k - 2, zz, x1 + over, y1 + over - k, zz + 2, "paint", col)
    v.box(x0 - over, (y0 + y1) // 2 - 1, z0 + rise, x1 + over, (y0 + y1) // 2 + 1, z0 + rise + 2, "paint", GREEN_D)


def anchor(v, x, y, z, axis="y"):
    """A banner (5 x 9 voxels) with an anchor on it, hanging at (x, y, z) = its top left, one voxel thick."""
    rows = ["..#..", ".###.", "..#..", "..#..", "#.#.#", "#.#.#", ".###.", "..#..", "....."]
    for j, row in enumerate(rows):
        for i, ch in enumerate(row):
            col = "#f3efe6" if ch == "#" else NAVY
            if axis == "y":
                v.set(x + i, y, z - j, "paint", col)
            else:
                v.set(x, y + i, z - j, "paint", col)


# ------------------------------------------------------------------------------------------- shared small pieces

WOODS = ["#ffffff", "#f4e2c8", "#e8d0b0", "#fbeeda", "#dcc09c"]             # board to board
WALLS = ["#ffffff", "#f6e6d0", "#ecd6b8", "#fff4e2"]                        # wall course to course
SACKS = ["#d8b87e", "#c8a467", "#e2c890", "#b99257"]
ROPE, ROPE_D = "#c8a467", "#a88848"
LEAF = ["#ffffff", "#d8f0a0", "#b8e078", "#eaffc0"]
DECK = ["#f6d6aa", "#e2b684", "#eec696", "#d6a674", "#fbe0b8", "#c99a66"]


def crate(v, x, y, z, s, seed=0):
    v.box(x, y, z, x + s, y + s, z + s, "plank", WOODS[seed % len(WOODS)])
    v.frame(x, y, z, x + s, y + s, z + s, "beam")
    for i in range(1, s - 1):                                               # a brace across two faces
        v.set(x + i, y, z + i, "beam")
        v.set(x + s - 1, y + i, z + s - 1 - i, "beam")


def barrel(v, cx, cy, z, seed=0):
    """6 voxels across, 7 tall; (cx, cy) a voxel corner."""
    X, Y, Z = v.grid()
    d2 = (X + 0.5 - cx) ** 2 + (Y + 0.5 - cy) ** 2
    v.where((d2 <= 2.6 ** 2) & (Z >= z) & (Z < z + 7), "plank", WOODS[(seed + 1) % len(WOODS)])
    v.where((d2 <= 3.2 ** 2) & (Z >= z + 1) & (Z < z + 6), "plank", WOODS[(seed + 2) % len(WOODS)])
    v.where((d2 <= 3.2 ** 2) & ((Z == z + 1) | (Z == z + 5)), "metal")
    v.where((d2 <= 1.9 ** 2) & (Z == z + 6), "beam")


def sack(v, cx, cy, z, seed=0, lying=False):
    col = SACKS[seed % len(SACKS)]
    if lying:
        v.ellipsoid(cx, cy, z + 1.6, 3.6, 2.4, 1.9, "wool", col)
        v.box(int(cx) + 3, int(cy) - 1, z + 1, int(cx) + 4, int(cy) + 1, z + 2, "paint", ROPE_D)
    else:
        v.ellipsoid(cx, cy, z + 2.4, 2.6, 2.3, 2.9, "wool", col)
        v.box(int(cx) - 1, int(cy) - 1, z + 5, int(cx) + 1, int(cy) + 1, z + 6, "paint", ROPE_D)
        v.box(int(cx) - 1, int(cy) - 1, z + 6, int(cx) + 1, int(cy) + 1, z + 7, "wool", col)


def planter(v, x0, y0, x1, y1, z, seed=0):
    """A timber box of earth with shrubs in it."""
    r = np.random.default_rng(seed)
    v.box(x0, y0, z, x1, y1, z + 4, "plank", WOODS[2])
    v.frame(x0, y0, z, x1, y1, z + 4, "beam")
    v.box(x0 + 1, y0 + 1, z + 3, x1 - 1, y1 - 1, z + 4, "dirt")
    n = max(1, ((x1 - x0) * (y1 - y0)) // 12)
    for k in range(n):
        cx = x0 + 2 + r.random() * max(0.1, x1 - x0 - 4)
        cy = y0 + 2 + r.random() * max(0.1, y1 - y0 - 4)
        h = 3.0 + r.random() * 3.0
        v.ellipsoid(cx, cy, z + 4 + h * 0.5, 2.2, 2.2, h * 0.6 + 0.6, "leaves", LEAF[int(r.integers(0, len(LEAF)))])


def iron(v, x0, y0, z0, x1, y1, z1):
    v.box(x0, y0, z0, x1, y1, z1, "metal")


ANCHOR = [
    "...TT...",
    "..T..T..",
    "...TT...",
    ".TTTTTT.",
    "...TT...",
    "...TT...",
    "...TT...",
    "T..TT..T",
    "TT.TT.TT",
    ".TTTTTT.",
    "..TTTT..",
]
K.EMBLEMS.setdefault("anchor", ANCHOR)


def roof_courses(v, z0, rise=3):
    """The tiles course by course: every other one a shade darker, a mossy tile here and there."""
    X, Y, Z = v.grid()
    m = v.mask("roof")
    k = (Z - z0) // rise
    v.c[m & (k % 2 == 1)] = V.rgb("#cfe4c8")
    v.c[m & (k % 2 == 0)] = V.rgb("#f4fff0")
    v.scatter("roof", "moss", p=0.03, seed=5, direction="+z")


# ------------------------------------------------------------------------------------------- the harbour house

def build_warehouse():
    """The harbour house (the dockmaster's store): the same plan as the hut it replaces (9 x 6.5 m on a stone footing,
    the loading deck 1.25 m deep before it; bounds +-5 m in x, -4.25 .. 3.75 m in y), taller: a timber frame filled
    with boards, a steep green roof with barge boards, a chimney, a cross gable on posts over the great door with a
    hoist, steps cut into the deck, lit windows on every side, the awning and the goods, the anchor banner, planters."""
    W, D = 72, 52
    NX, NY, NZ = W + 8, D + 16, 70
    v = Vox(NX, NY, NZ, VOX, origin=(NX // 2, NY // 2, 0), name="warehouse", seed=3)
    x0, y0, x1, y1 = 4, 10, 4 + W, 10 + D
    EAVE = 30
    masonry(v, x0, y0, 0, x1, y1, 8, 5)
    for z in range(8, EAVE, 2):                                              # the boarded walls, course by course
        v.box(x0 + 1, y0 + 1, z, x1 - 1, y1 - 1, z + 2, "plank", WALLS[(z // 2 * 3) % len(WALLS)])
    # the timber frame: posts proud of the boards, a sill and a plate, braces in the corner bays
    xs = [x0, x0 + 12, x0 + 24, x0 + 46, x0 + 58, x1 - 2]
    ys = [y0, y0 + 17, y0 + 33, y1 - 2]
    for x in xs:
        v.box(x, y0, 8, x + 2, y0 + 2, EAVE, "post")
        v.box(x, y1 - 2, 8, x + 2, y1, EAVE, "post")
    for y in ys:
        v.box(x0, y, 8, x0 + 2, y + 2, EAVE, "post")
        v.box(x1 - 2, y, 8, x1, y + 2, EAVE, "post")
    for (za, zb) in ((8, 10), (EAVE - 2, EAVE)):
        v.box(x0, y0, za, x1, y0 + 1, zb, "beam"); v.box(x0, y1 - 1, za, x1, y1, zb, "beam")
        v.box(x0, y0, za, x0 + 1, y1, zb, "beam"); v.box(x1 - 1, y0, za, x1, y1, zb, "beam")
    for k in range(5):                                                       # corner braces
        for (xa, s) in ((x0 + 2, 1), (x1 - 3, -1)):
            v.box(xa + s * k, y0, EAVE - 3 - k, xa + s * k + 1, y0 + 1, EAVE - 2 - k, "beam")
            v.box(xa + s * k, y1 - 1, EAVE - 3 - k, xa + s * k + 1, y1, EAVE - 2 - k, "beam")
        for (ya, s) in ((y0 + 2, 1), (y1 - 3, -1)):
            v.box(x0, ya + s * k, EAVE - 3 - k, x0 + 1, ya + s * k + 1, EAVE - 2 - k, "beam")
            v.box(x1 - 1, ya + s * k, EAVE - 3 - k, x1, ya + s * k + 1, EAVE - 2 - k, "beam")
    for x in (x0, x1 - 2):                                                   # iron shoes and straps on the corner posts
        for y in (y0, y1 - 2):
            iron(v, x, y, 8, x + 2, y + 2, 10)
            iron(v, x, y, EAVE - 4, x + 2, y + 2, EAVE - 3)

    # windows: two each side of the door, three on the east end, two on the west, two at the back
    for a in (x0 + 4, x0 + 16, x0 + 50, x0 + 62):
        K.window(v, "y", y0 + 1, a, 16, w=6, h=8, out=-1)
    for a in (y0 + 5, y0 + 22, y0 + 38):
        K.window(v, "x", x1 - 2, a, 16, w=7, h=8, out=1)
    for a in (y0 + 6, y0 + 38):
        K.window(v, "x", x0 + 1, a, 16, w=7, h=8, out=-1)
    for a in (x0 + 15, x0 + 49):
        K.window(v, "y", y1 - 2, a, 16, w=7, h=7, out=1)

    # the main roof (ridge along x), its gable ends boarded behind the barge boards
    top = K.gable_roof(v, x0 - 3, y0 - 2, x1 + 3, y1 + 2, EAVE, ridge="x", run=4, rise=3, thick=3, trim_w=2)
    for i in range(6):
        lo, hi, zl = y0 - 2 + 4 * i + 3, y1 + 2 - 4 * i - 3, EAVE + 3 * i
        if hi > lo:
            v.clear(x0 - 3, lo, zl, x0 - 2, hi, zl + 3)
            v.box(x0 - 2, lo, zl, x0 - 1, hi, zl + 3, "plank", WALLS[i % len(WALLS)])
            v.clear(x1 + 2, lo, zl, x1 + 3, hi, zl + 3)
            v.box(x1 + 1, lo, zl, x1 + 2, hi, zl + 3, "plank", WALLS[i % len(WALLS)])
    my = (y0 + y1) // 2
    for xa in (x0 - 2, x1 + 1):                                              # a small window high in each gable
        v.box(xa, my - 2, EAVE + 5, xa + 1, my + 2, EAVE + 9, "window")
        v.box(xa, my - 3, EAVE + 4, xa + 1, my + 3, EAVE + 5, "beam")
    # the chimney, behind the ridge
    masonry(v, 54, 40, 38, 61, 47, top + 7, 21, course=3)
    v.box(53, 39, top + 7, 62, 48, top + 9, "stone", "#d0cbc3")
    v.box(55, 41, top + 9, 60, 46, top + 10, "stone", "#e6e1d8")
    v.box(56, 42, top + 9, 59, 45, top + 10, "paint", "#2a2622")

    # the loading deck, the steps cut into it
    for y in range(0, y0, 2):
        v.box(0, y, 0, NX, y + 2, 8, "plank", WOODS[(y * 3 + 1) % len(WOODS)])
    v.box(0, 0, 0, NX, 1, 8, "beam")
    v.box(0, 0, 0, 1, y0, 8, "beam"); v.box(NX - 1, 0, 0, NX, y0, 8, "beam")
    for x in range(0, NX, 10):
        v.box(x, 0, 0, x + 2, 1, 8, "post")
    sx0, sx1 = 32, 48
    v.clear(sx0, 0, 0, sx1, 8, 8)
    K.stairs(v, sx0, 0, 0, sx1 - sx0, 4, direction="-y", run=2, rise=2, mat="plank")
    v.box(sx0 - 1, 0, 0, sx0, 8, 8, "beam"); v.box(sx1, 0, 0, sx1 + 1, 8, 8, "beam")
    for i in range(4):
        v.box(sx0, 2 * i, 2 * i + 1, sx1, 2 * i + 1, 2 * i + 2, "beam")       # the steps' nosings

    # the great door: open, the store lit behind it
    dx0, dx1 = x0 + 26, x0 + 46
    v.clear(dx0, y0, 8, dx1, y0 + 4, 27)
    v.box(dx0, y0 + 4, 8, dx1, y0 + 5, 27, "paint", "#3a2a1c")
    v.box(dx0 + 2, y0 + 4, 19, dx1 - 2, y0 + 5, 25, "window")
    v.box(dx0, y0, 8, dx1, y0 + 4, 9, "plank", WOODS[4])
    crate(v, dx0 + 1, y0 + 1, 9, 6, 1); sack(v, dx1 - 4, y0 + 2.5, 9, 0); sack(v, dx1 - 9, y0 + 2.5, 9, 2)
    crate(v, dx0 + 2, y0 + 1, 15, 4, 2)
    v.box(dx0 - 2, y0 - 1, 8, dx0, y0 + 2, 29, "post"); v.box(dx1, y0 - 1, 8, dx1 + 2, y0 + 2, 29, "post")
    v.box(dx0 - 2, y0 - 1, 27, dx1 + 2, y0 + 2, 29, "beam")
    iron(v, dx0 - 2, y0 - 1, 25, dx0, y0, 26); iron(v, dx1, y0 - 1, 25, dx1 + 2, y0, 26)
    for xa in (dx0 - 1, dx1):                                                # the door's two leaves, swung open
        v.box(xa, y0 - 7, 8, xa + 1, y0 - 1, 26, "plank", WOODS[3])
        for zz in (11, 22):
            iron(v, xa, y0 - 7, zz, xa + 1, y0 - 1, zz + 1)

    # the cross gable over the door, on two posts at the deck's edge; the hoist under its peak
    px0, px1 = dx0 - 6, dx1 + 6
    K.gable_roof(v, px0, 2, px1, y0 + 16, EAVE, ridge="y", run=4, rise=3, thick=3, trim_w=2)
    for i in range(3):
        lo, hi, zl = px0 + 4 * i + 3, px1 - 4 * i - 3, EAVE + 3 * i
        v.clear(lo, 2, zl, hi, 3, zl + 3)
        v.box(lo, 3, zl, hi, 4, zl + 3, "plank", WALLS[(i + 1) % len(WALLS)])
    v.box(px0 + 1, 3, EAVE - 2, px1 - 1, 5, EAVE, "beam")
    for xa in (px0 + 1, px1 - 4):
        v.box(xa, 2, 8, xa + 3, 5, EAVE, "post")
        iron(v, xa, 2, 8, xa + 3, 5, 9); iron(v, xa, 2, EAVE - 5, xa + 3, 5, EAVE - 4)
        v.box(xa + 1, 5, EAVE - 2, xa + 2, y0, EAVE, "beam")                 # ties back to the wall
    for k in range(4):                                                       # braces under the porch beam
        v.box(px0 + 4 + k, 3, EAVE - 6 + k, px0 + 5 + k, 4, EAVE - 4 + k, "beam")
        v.box(px1 - 5 - k, 3, EAVE - 6 + k, px1 - 4 - k, 4, EAVE - 4 + k, "beam")
    mx = (dx0 + dx1) // 2
    v.box(mx - 1, 0, EAVE + 5, mx + 1, 6, EAVE + 7, "beam")                  # the hoist beam
    iron(v, mx - 1, 0, EAVE + 4, mx + 1, 1, EAVE + 5)
    for z in range(EAVE - 3, EAVE + 4):
        v.set(mx - 1 + (z % 2), 0, z, "paint", ROPE)                         # its rope
    v.box(mx - 3, 0, EAVE - 8, mx + 3, 4, EAVE - 3, "wool", SACKS[0])        # the bale on the hook
    v.box(mx - 3, 0, EAVE - 6, mx + 3, 4, EAVE - 5, "paint", ROPE_D); v.box(mx - 1, 0, EAVE - 8, mx, 4, EAVE - 3, "paint", ROPE_D)
    roof_courses(v, EAVE)

    # the awning over the goods, east of the porch: cream and green stripes on two posts
    ax0, ax1 = px1 + 1, NX - 3
    for x in range(ax0, ax1):
        col = CREAM if ((x - ax0) // 3) % 2 == 0 else GREEN
        for y in range(0, y0):
            z = 21 + (y + 1) // 3
            v.box(x, y, z, x + 1, y + 1, z + 1, "paint", col)
        v.box(x, 0, 19 + ((x - ax0) // 3) % 2, x + 1, 1, 21, "paint", col)   # the scalloped valance
    v.box(ax0, 0, 8, ax0 + 1, 1, 21, "post"); v.box(ax1 - 1, 0, 8, ax1, 1, 21, "post")
    # the goods on the deck
    crate(v, ax0 + 1, 2, 8, 7, 0); crate(v, ax0 + 2, 3, 15, 5, 3); crate(v, ax0 + 9, 4, 8, 5, 2)
    barrel(v, ax1 - 4, 5, 8, 1); barrel(v, ax1 - 10, 6, 8, 3)
    sack(v, ax0 + 11, 2.5, 8, 1)
    crate(v, 3, 2, 8, 6, 1); crate(v, 10, 4, 8, 5, 4); crate(v, 4, 3, 14, 4, 2)
    barrel(v, 19, 6, 8, 2)
    sack(v, 14, 2.5, 8, 3); sack(v, 24, 3.0, 8, 0, lying=True)
    # lanterns: on the west porch post, on the east end
    K.wall_lantern(v, px0 + 1, 3, 25, out=(-1, 0))
    K.wall_lantern(v, x1 - 1, y0 + 17, 26, out=(1, 0))
    # planters by the east and the west wall
    planter(v, x1, y0 + 3, x1 + 4, y0 + 15, 0, 1); planter(v, x1, y0 + 36, x1 + 4, y0 + 50, 0, 2)
    planter(v, 0, y0 + 16, x0, y0 + 34, 0, 3)
    v.scatter("stone", "moss", p=0.05, seed=9, region=(0, 0, 0, NX, NY, 8))

    # the anchor banner: on a pole out of the roof, over the awning
    bx, by = (ax0 + ax1) // 2, y0 - 4
    v.box(bx - 1, by, 39, bx + 1, by + 14, 41, "beam")
    v.box(bx - 1, by - 1, 39, bx + 1, by, 41, "gold")
    ban = K.banner(emblem="anchor", w=12, h=22, notch=4, rod=True, name="anchorbanner")
    ban.at((bx - NX // 2) * VOX, (by - 1 - NY // 2) * VOX, 39 * VOX)
    return V.join([v, ban], "SM_Port_Warehouse")


# ------------------------------------------------------------------------------------------- the crane

def build_crane():
    """The harbour crane: a stone foot in two steps, a king post with iron bands, the jib with its strut and back
    stay, a counterweight, the winch (a drum of rope between two cheeks, a crank), a chain with a crate on its hook,
    an anchor banner under the jib. Origin: the middle of the foot; the jib points +X (the hook 5 m out)."""
    NX, NY, NZ = 64, 28, 72
    v = Vox(NX, NY, NZ, VOX, origin=(14, 14, 0), name="crane", seed=5)
    masonry(v, 3, 3, 0, 27, 25, 4, 7, course=4)
    masonry(v, 5, 5, 4, 25, 23, 8, 8, course=4)
    v.box(12, 12, 8, 16, 16, 66, "post")                                     # the king post
    v.box(11, 11, 66, 17, 17, 68, "stone", "#dad5cc")
    v.box(6, 12, 8, 24, 16, 10, "beam"); v.box(12, 6, 8, 16, 22, 10, "beam")
    for k in range(6):                                                       # four braces up to the post
        v.box(21 - k, 13, 10 + k, 22 - k, 15, 12 + k, "beam")
        v.box(6 + k, 13, 10 + k, 7 + k, 15, 12 + k, "beam")
        v.box(13, 21 - k, 10 + k, 15, 22 - k, 12 + k, "beam")
        v.box(13, 6 + k, 10 + k, 15, 7 + k, 12 + k, "beam")
    for z in (20, 38, 52):
        iron(v, 11, 11, z, 17, 17, z + 1)
    v.box(2, 12, 58, 58, 16, 62, "beam")                                     # the jib
    iron(v, 11, 11, 57, 17, 17, 63)
    for k in range(30):                                                      # its strut
        z = 32 + int(round(k * 26 / 30.0))
        v.box(16 + k, 13, z, 17 + k, 15, z + 3, "beam")
    iron(v, 44, 11, 57, 47, 17, 63)
    for k in range(10):                                                      # the back stay
        v.box(11 - k, 13, 46 + k, 12 - k, 15, 49 + k, "beam")
    v.box(1, 10, 50, 7, 18, 58, "stone", "#d0cbc3")                          # the counterweight, iron strapped
    iron(v, 1, 10, 53, 7, 18, 54)
    iron(v, 53, 11, 57, 56, 17, 63)                                          # the sheave at the jib's head
    for z in range(30, 58):
        v.set(54, 14, z, "metal", "#ffffff" if z % 2 else "#b0b0b8")         # the chain
    iron(v, 53, 13, 28, 56, 16, 30)                                          # the hook's block
    for (dx, dy) in ((50, 10), (58, 10), (50, 18), (58, 18)):                # the slings
        for k in range(4):
            v.set(dx + (54 - dx) * k // 4, dy + (14 - dy) * k // 4, 24 + k, "paint", ROPE)
    crate(v, 50, 10, 15, 9, 1)
    # the winch
    for y in (8, 19):
        v.box(18, y, 8, 26, y + 1, 12, "plank", WOODS[2])
        v.box(19, y, 12, 25, y + 1, 15, "plank", WOODS[2])
        v.box(20, y, 15, 24, y + 1, 18, "plank", WOODS[2])
        iron(v, 21, y, 13, 23, y + 1, 15)
    v.cylinder(22, 14, 9, 19, 2.2, "plank", WOODS[4], axis="y")
    v.cylinder(22, 14, 11, 17, 3.4, "paint", ROPE, axis="y")
    X, Y, Z = v.grid()
    v.c[(v.mask("paint")) & (Y % 2 == 0) & (Y >= 11) & (Y < 17) & (X >= 18) & (X < 26) & (Z >= 10) & (Z < 18)] = V.rgb(ROPE_D)
    iron(v, 21, 6, 13, 23, 8, 15); iron(v, 21, 6, 15, 22, 7, 19); v.box(21, 4, 18, 22, 7, 19, "beam")      # the crank
    for k in range(40):                                                      # the rope from the drum up to the jib
        v.set(23 + int(round(k * 20 / 40.0)), 14, 17 + k, "paint", ROPE)
    ban = K.banner(emblem="anchor", w=12, h=20, notch=4, rod=False, name="cranebanner")
    ban.at((32 - 14) * VOX, (12 - 14) * VOX - 0.03, 58 * VOX)
    return V.join([v, ban], "SM_Port_Crane")


# ------------------------------------------------------------------------------------------- piers and quay pieces

def timber_pile(v, cx, cy, z_deck, top, water, rng, lantern=False, cap=True, coil=False):
    """A square timber pile from the sea bed up through the deck: iron shoes under the deck and over the water, weed
    at the waterline, a stone cap (or a stone block with a lantern on it). (cx, cy): its middle, a voxel corner."""
    X, Y, Z = v.grid()
    core = (X >= cx - 2) & (X < cx + 2) & (Y >= cy - 2) & (Y < cy + 2)
    m = core & (Z < z_deck + top)
    v.where(m, "post", ["#ffffff", "#f0dcc0", "#e2c8a6"][int(rng.integers(0, 3))])
    v.c[m & (Z < z_deck + water + 2)] = V.rgb("#8a8a70")
    v.where(m & (Z >= z_deck + water - 1) & (Z < z_deck + water + 1) & (rng.random(v.n) < 0.5), "moss")
    ring = (X >= cx - 3) & (X < cx + 3) & (Y >= cy - 3) & (Y < cy + 3) & ~core
    v.where(ring & (Z >= z_deck - 5) & (Z < z_deck - 3), "metal")
    v.where(ring & (Z >= z_deck + water + 4) & (Z < z_deck + water + 5), "metal")
    z = z_deck + top
    if lantern:
        v.box(cx - 3, cy - 3, z, cx + 3, cy + 3, z + 5, "stone", "#e6dfd2")
        v.box(cx - 3, cy - 3, z + 5, cx + 3, cy + 3, z + 6, "stone", "#cfc7ba")
        K.lantern(v, cx, cy, z + 6, 4)
    elif cap:
        v.box(cx - 3, cy - 3, z - 1, cx + 3, cy + 3, z + 1, "stone", "#dcd6ca")
        v.box(cx - 2, cy - 2, z + 1, cx + 2, cy + 2, z + 2, "stone", "#efe9dc")
    if coil:
        v.where(ring & (Z >= z_deck) & (Z < z_deck + 2), "paint", ROPE)
        v.c[ring & (Z == z_deck + 1)] = V.rgb(ROPE_D)


def x_brace(v, a0, a1, fixed, z_hi, z_lo, axis="x"):
    """Two crossing diagonals between two piles: along x at y = fixed (axis 'x'), or along y at x = fixed."""
    n = a1 - a0
    for i in range(n):
        f = i / float(max(1, n - 1))
        for zz in (z_hi - int(round(f * (z_hi - z_lo))), z_lo + int(round(f * (z_hi - z_lo)))):
            if axis == "x":
                v.box(a0 + i, fixed, zz, a0 + i + 1, fixed + 1, zz + 2, "beam")
            else:
                v.box(fixed, a0 + i, zz, fixed + 1, a0 + i + 1, zz + 2, "beam")


def ladder(v, face, a0, z0, z1, axis="y"):
    """A ladder flat against a face: two stiles 5 voxels apart along `axis` from a0, a rung every third voxel. face:
    the voxel layer it lies in on the other axis."""
    for d in (0, 5):
        if axis == "y":
            v.box(face, a0 + d, z0, face + 1, a0 + d + 1, z1, "post")
        else:
            v.box(a0 + d, face, z0, a0 + d + 1, face + 1, z1, "post")
    for z in range(z0 + 1, z1 - 1, 3):
        if axis == "y":
            v.box(face, a0, z, face + 1, a0 + 6, z + 1, "beam")
        else:
            v.box(a0, face, z, a0 + 6, face + 1, z + 1, "beam")


PIER_HW, PIER_LEN, PIER_WATER = 10, 80, -8
PIER_LONG = 176                     # (2026-12-02) the long finger of the slips: 22 m, most of a galleon's 24.5 m


def build_pier(length=PIER_LEN, name="SM_Port_Pier"):
    """A finger pier, 2.5 m wide and 10 m long, laid as SM_Dock is: the origin is the middle of its LAND end at the
    top of the deck (z = 0, flat), it runs out along -Y; the sea lies about 1 m under the deck, the piles go down to
    z = -4. Piles in pairs with crossed braces, iron shoes, stone caps; lanterns at the end and half way (west side)
    and at the land end (east), bollards with rope, a ladder on the east side near the end.
    length (voxels): the long finger of the slips (SM_Port_PierLong, 22 m; 2026-12-02, the owner: the ships dock
    parallel to the fingers, "the dock plank extensions probably have to be a bit longer too") is the same pier drawn
    longer: a pair of piles every 19 voxels as before, lanterns turn about the sides along it, and its deck is kept
    clear where the ships' gangplanks come down (the bollards only at its far end)."""
    PL = length
    NX, NY, NZ = 2 * PIER_HW + 8, PL + 6, 50
    OX, OY, OZ = NX // 2, NY - 4, 32
    v = Vox(NX, NY, NZ, VOX, origin=(OX, OY, OZ), name="pier", seed=7)
    rng = np.random.default_rng(31)
    r = np.random.default_rng(8)
    for y in range(-PL, 2, 2):
        v.box(OX - PIER_HW, OY + y, OZ - 2, OX + PIER_HW, OY + y + 2, OZ, "plank", DECK[int(r.integers(0, 6))])
        for xn in (-PIER_HW + 2, PIER_HW - 3):
            v.box(OX + xn, OY + y, OZ - 1, OX + xn + 1, OY + y + 1, OZ, "plank", "#9a6c40")
    v.box(OX - PIER_HW, OY - PL, OZ - 3, OX + PIER_HW, OY - PL + 1, OZ, "beam")
    for x in (-PIER_HW, -1, PIER_HW - 2):
        v.box(OX + x, OY - PL, OZ - 5, OX + x + 2, OY + 2, OZ - 2, "beam")
    if PL == PIER_LEN:
        rows = [-3, -22, -41, -60, -78]
        lit = lambda i, s: (s == -1 and i in (2, 4)) or (s == 1 and i == 0)
        coiled = lambda i, s: s == 1 and i in (2, 4)
    else:
        rows = list(range(-3, -PL + 1, -19))
        rows[-1] = -(PL - 2)                                                  # (the last pair at the end, as the short one's)
        last = len(rows) - 1
        lit = lambda i, s: (s == 1 and i in (0, last // 2 + 1)) or (s == -1 and i in (last // 2 - 1, last))
        coiled = lambda i, s: s == 1 and i in (2, last - 1)
    for i, y in enumerate(rows):
        for s in (-1, 1):
            lan = lit(i, s)
            timber_pile(v, OX + s * PIER_HW, OY + y, OZ, 4 if lan else (3 if (i + s) % 2 else 2), PIER_WATER, rng, lantern=lan, coil=coiled(i, s))
        v.box(OX - PIER_HW, OY + y - 1, OZ + PIER_WATER + 2, OX + PIER_HW, OY + y + 1, OZ + PIER_WATER + 4, "beam")
        x_brace(v, OX - PIER_HW + 2, OX + PIER_HW - 2, OY + y, OZ - 6, OZ + PIER_WATER + 4, "x")
    for s in (-1, 1):
        for a, b in zip(rows[1:], rows[:-1]):
            x_brace(v, OY + a + 2, OY + b - 2, OX + s * PIER_HW - (1 if s > 0 else 0), OZ - 6, OZ + PIER_WATER + 4, "y")
    ladder(v, OX + PIER_HW, OY - (PL - 10), OZ + PIER_WATER - 4, OZ + 3, "y")
    bollards = ((-PIER_HW + 2, -30), (PIER_HW - 2, -50), (-PIER_HW + 2, -70)) if PL == PIER_LEN else ((-PIER_HW + 2, -(PL - 8)), (PIER_HW - 2, -(PL - 22)))
    for (x, y) in bollards:                                                   # bollards with a turn of rope
        cx, cy = OX + x, OY + y
        v.box(cx - 1, cy - 1, OZ, cx + 1, cy + 1, OZ + 4, "post")
        v.box(cx - 2, cy - 2, OZ + 3, cx + 2, cy + 2, OZ + 4, "stone", "#dcd6ca")
        v.box(cx - 2, cy - 2, OZ + 1, cx + 2, cy + 2, OZ + 2, "paint", ROPE)
    ry = -52 if PL == PIER_LEN else -(PL - 28)
    for i in range(6):                                                        # a rope over the west edge
        v.box(OX - PIER_HW - 1, OY + ry + i, OZ - 3 - (i % 2), OX - PIER_HW, OY + ry + 1 + i, OZ, "paint", ROPE)
    return V.join([v], name)


def build_pier_long():
    return build_pier(PIER_LONG, "SM_Port_PierLong")


def build_bollard():
    """A mooring bollard for the quay's edge: a stout post with a stone cap, a coil of rope round its foot (6.25 cm
    voxels; 0.9 m across the coil, 0.75 m high). Origin: bottom centre."""
    T = V.TEXEL
    v = Vox(18, 16, 12, T, origin=(8, 8, 0), name="bollard", seed=2)
    X, Y, Z = v.grid()
    d2 = (X + 0.5 - 8) ** 2 + (Y + 0.5 - 8) ** 2
    for z in range(3):
        m = (d2 <= (7.2 - z * 0.8) ** 2) & (d2 >= 3.0 ** 2) & (Z == z)
        v.where(m, "paint", ROPE if z % 2 == 0 else ROPE_D)
    v.box(5, 5, 0, 11, 11, 9, "post")
    v.box(4, 4, 6, 12, 12, 7, "metal")
    v.box(4, 4, 9, 12, 12, 11, "stone", "#dcd6ca")
    v.box(5, 5, 11, 11, 11, 12, "stone", "#efe9dc")
    for i in range(3):
        v.set(15 + i, 8, 0, "paint", ROPE)                                    # the rope's loose end
    return V.join([v], "SM_Port_Bollard")


def build_nets():
    """A drying rack: fishing nets with cork floats over a rail between two posts, a basket and a coil of rope at its
    foot. 4.25 m wide, 2.4 m high; it stands along X, its face to -Y. Origin: bottom centre."""
    v = Vox(34, 10, 20, VOX, origin=(17, 5, 0), name="nets", seed=4)
    for x in (1, 31):
        v.box(x, 4, 0, x + 2, 6, 18, "post")
        v.box(x, 1, 0, x + 2, 9, 1, "beam")
        for k in range(3):
            v.box(x, 2 + k, 1 + k, x + 2, 3 + k, 2 + k, "beam"); v.box(x, 7 - k, 1 + k, x + 2, 8 - k, 2 + k, "beam")
        v.box(x - 1, 3, 18, x + 3, 7, 19, "stone", "#dcd6ca")
    v.box(0, 4, 15, 34, 6, 17, "beam")
    n = Vox(34, 10, 20, VOX, origin=(17, 5, 0), name="net", seed=4)
    for x in range(4, 30):
        drop = 3 + int(2.5 * abs(np.sin(x * 0.45)))
        for z in range(drop, 15):
            if (x + z) % 2 == 0:
                n.set(x, 3, z, "paint", "#c9b48a" if (x // 5) % 2 else "#b9a27a")
        if x % 4 == 1:
            n.set(x, 3, drop - 1, "paint", "#c23a2a"); n.set(x, 2, drop - 1, "paint", "#c23a2a")
        n.set(x, 3, 15, "paint", "#b9a27a"); n.set(x, 3, 16, "paint", "#b9a27a"); n.set(x, 4, 17, "paint", "#b9a27a")
    n.hang()
    v.cylinder(8, 8, 0, 4, 2.6, "plank", WOODS[2]); v.cylinder(8, 8, 3, 4, 1.8, "wool", "#9fb4c0")      # a basket of fish
    X, Y, Z = v.grid()
    d2 = (X + 0.5 - 24) ** 2 + (Y + 0.5 - 8) ** 2
    v.where((d2 <= 2.6 ** 2) & (d2 >= 1.0) & (Z < 2), "paint", ROPE)
    v.c[(d2 <= 2.6 ** 2) & (d2 >= 1.0) & (Z == 1)] = V.rgb(ROPE_D)
    return V.join([v, n], "SM_Port_Nets")


def build_boardwalk():
    """A stretch of plank walk to lay on a quay: 3 m wide (X), 6 m long (Y), 6.25 cm thick, boards across it, a kerb
    board along each side. No collision (feet stand on the quay under it). Origin: bottom centre."""
    T = V.TEXEL
    NXb, NYb = 48, 96
    v = Vox(NXb, NYb, 1, T, origin=(NXb // 2, NYb // 2, 0), name="boardwalk", seed=6)
    r = np.random.default_rng(14)
    for y in range(0, NYb, 4):
        v.box(0, y, 0, NXb, y + 4, 1, "plank", DECK[int(r.integers(0, len(DECK)))])
        v.box(0, y + 3, 0, NXb, y + 4, 1, "plank", "#b08454")                 # the joint between two boards
        if r.random() < 0.5:
            xj = int(r.integers(8, NXb - 8))
            v.box(xj, y, 0, xj + 1, y + 3, 1, "plank", "#a87848")
        for xn in (3, NXb - 4):
            v.set(xn, y + 1, 0, "plank", "#8a6038")
    v.box(0, 0, 0, 2, NYb, 1, "beam"); v.box(NXb - 2, 0, 0, NXb, NYb, 1, "beam")
    return V.join([v], "SM_Port_Boardwalk")


def build_tower():
    S, H = 40, 120                                                          # 5 m square
    v = Vox(S + 24, S + 24, H, VOX, origin=((S + 24) // 2, (S + 24) // 2, 0), name="porttower", seed=9)
    a, b = 12, 12 + S
    masonry(v, a - 2, a - 2, 0, b + 2, b + 2, 8, 11)                        # the footing
    masonry(v, a, a, 8, b, b, 64, 13)
    v.box(a + 14, a, 8, a + 26, a + 2, 28, "paint", "#3a2a1c")               # the door
    v.box(a + 13, a - 1, 28, a + 27, a + 2, 30, "beam")
    for z in (36, 52):
        v.box(a + 17, a, z, a + 23, a + 1, z + 8, "window")
        v.box(b - 1, a + 17, z, b, a + 23, z + 8, "window")
    v.box(a - 3, a - 3, 64, b + 3, b + 3, 67, "beam")                        # the gallery
    for x in range(a - 3, b + 3, 6):
        for (px, py) in ((x, a - 3), (x, b + 2), (a - 3, x), (b + 2, x)):
            v.box(px, py, 67, px + 1, py + 1, 73, "post")
    v.box(a - 3, a - 3, 73, b + 3, a - 2, 74, "beam"); v.box(a - 3, b + 2, 73, b + 3, b + 3, 74, "beam")
    v.box(a - 3, a - 3, 73, a - 2, b + 3, 74, "beam"); v.box(b + 2, a - 3, 73, b + 3, b + 3, 74, "beam")
    # the lower roof (a skirt), the lantern room, the upper roof
    for k in range(6):
        col = GREEN_D if k % 3 == 2 else (GREEN_L if k % 3 == 0 else GREEN)
        v.box(a - 8 + 2 * k, a - 8 + 2 * k, 78 + k, b + 8 - 2 * k, b + 8 - 2 * k, 80 + k, "paint", col)
    v.box(a - 3, a - 3, 74, b + 3, b + 3, 78, "beam")
    c0, c1 = a + 8, b - 8
    v.box(c0, c0, 84, c1, c1, 98, "beam")
    v.box(c0 + 2, c0, 86, c1 - 2, c0 + 1, 96, "window"); v.box(c0 + 2, c1 - 1, 86, c1 - 2, c1, 96, "window")
    v.box(c0, c0 + 2, 86, c0 + 1, c1 - 2, 96, "window"); v.box(c1 - 1, c0 + 2, 86, c1, c1 - 2, 96, "window")
    v.box(c0 + 4, c0 + 4, 88, c1 - 4, c1 - 4, 94, "glow")
    for k in range(10):
        col = GREEN_D if k % 3 == 2 else (GREEN_L if k % 3 == 0 else GREEN)
        v.box(c0 - 8 + 2 * k, c0 - 8 + 2 * k, 98 + k, c1 + 8 - 2 * k, c1 + 8 - 2 * k, 100 + k, "paint", col)
    v.box((a + b) // 2 - 1, (a + b) // 2 - 1, 108, (a + b) // 2 + 1, (a + b) // 2 + 1, 118, "gold")
    anchor(v, a + 17, a - 1, 62)
    anchor(v, b, a + 17, 62, axis="x")
    return V.join([v], "SM_Port_Tower")


def build_arch():
    W, D, H = 56, 14, 46                                                    # 7 m wide, 1.75 m deep, 5.75 m high
    v = Vox(W, D, H, VOX, origin=(W // 2, D // 2, 0), name="portarch", seed=15)
    masonry(v, 0, 2, 0, W, D, H - 4, 17)
    for k, (inset, z0, z1) in enumerate(((0, 0, 24), (2, 24, 28), (5, 28, 32), (9, 32, 35))):      # the opening: 4.5 m wide, arched
        v.clear(10 + inset, 0, z0, W - 10 - inset, D - 3, z1)
    v.box(10, D - 3, 0, W - 10, D - 2, 35, "paint", "#17130f")               # the dark of the tunnel
    for k in range(4):                                                      # a rail track's sleepers going in
        v.box(18, 3 + 3 * k, 0, W - 18, 4 + 3 * k, 1, "beam")
    v.box(4, 0, 0, 10, 4, 30, "stone", "#dad5cc"); v.box(W - 10, 0, 0, W - 4, 4, 30, "stone", "#dad5cc")      # the jambs
    v.box(2, 1, H - 6, W - 2, D, H - 2, "stone", "#e6e1d8")                  # the coping
    v.box(W // 2 - 3, 0, 34, W // 2 + 3, 3, 40, "stone", "#f3eee4")          # the keystone
    v.chunky(["stone", "mossy_stone"], cell=4, depth=1, p=0.15, seed=19)
    return V.join([v], "SM_Port_Arch")



#        name                  builder          collision   preview: target, az, el, dist
ASSETS = [
    ("SM_Port_Warehouse", build_warehouse, "complex", ((0, 0, 3.2), -32, 26, 40)),
    ("SM_Port_Crane", build_crane, "complex", ((2.5, 0, 4.2), -30, 20, 40)),
    ("SM_Port_Tower", build_tower, "complex", ((0, 0, 7.0), -35, 24, 60)),
    ("SM_Port_Arch", build_arch, "complex", ((0, 0, 3.0), -35, 24, 34)),
    ("SM_Port_Pier", build_pier, "complex", ((0, -5, -0.5), -40, 28, 40)),
    ("SM_Port_PierLong", build_pier_long, "complex", ((0, -11, -0.5), -40, 28, 64)),
    ("SM_Port_Bollard", build_bollard, "none", ((0, 0, 0.3), -30, 28, 6)),
    ("SM_Port_Nets", build_nets, "none", ((0, 0, 1.2), -25, 18, 16)),
    ("SM_Port_Boardwalk", build_boardwalk, "none", ((0, 0, 0), -30, 40, 24)),
]


def main():
    V.reset_scene()
    only = None
    for a in ARGS:
        if a.startswith("--only="):
            only = set(a.split("=", 1)[1].split(","))
    for (name, fn, collision, (target, az, el, dist)) in ASSETS:
        if only and name not in only and name.replace("SM_Port_", "").lower() not in only:
            continue
        ob = fn()
        if "--no-export" not in ARGS:
            V.export_gltf(ob, collision=collision)
        co = np.array([p.co[:] for p in ob.data.vertices])
        print("%-20s %6d faces  bounds %s .. %s" % (ob.name, ob["voxel_faces"], np.round(co.min(axis=0), 3), np.round(co.max(axis=0), 3)))
        if "--no-render" not in ARGS:
            try:
                for tag, daz in (("", 0), ("_back", 180)) if "--back" in ARGS else (("", 0),):
                    V.render(os.path.join(V.PREVIEWS, ob.name + tag + ".png"), target=target, az=az + daz, el=el, dist=dist, ground=True,
                             res=(1100, 800), samples=24)
            except Exception as e:
                print("no preview:", e)
        ob.hide_render = True
        ob.hide_viewport = True


main()
