"""catapult_tower: the Catapult Tower (EVLBuilding::CatapultTower), made after the owner's picture of 2026-12-09
(C:/Dev/SR-batch-1209/catapulttower/catapult_tower_ref.jpg).

  SM_CatapultTower   a round stone tower, heavier and squatter than the watch tower: a wide stepped base of big stone
                     blocks flaring out at the foot (irregular, mossed, ivy creeping up), a timber-framed door with a
                     lit lamp over it, stone steps and a plank mat, a tree banner either side of it; a band of lit
                     timber-framed windows half way up; a ring of timber corbels under an overhanging stone parapet
                     with crenellations, lanterns on brackets, tree banners and small pennants hanging from it; on top
                     a plank deck with a barrel and a crate against the parapet. Barrels, crates and hay at the foot.

The deck is kept clear within ENGINE_CLEAR of its middle: the tower's engine (a torsion catapult and its crewman:
/Game/Voxel/Troops/CatapultTower/DA_CatapultTower, UVLCatapultCombat's tower mode) stands there and turns to its mark.

Pivot: the centre of the tower, ground z = 0. The door faces -Y (the front). One mesh; the banners and pennants are
cloth (they sway in game, and are the enemy's red on its towers). Every lantern is a lump of 'glow' voxels.

Run:  Blender -b --factory-startup --python Tools/blender/assets/catapult_tower.py -- [--no-render] [--views=a,b] [--samples N]
      VL_ART_ROOT=<checkout with SourceArt>: its voxlib, textures and SourceArt/Meshes are used (a code-only worktree).
"""
import os, sys
_ART = os.environ.get("VL_ART_ROOT")
sys.path.insert(0, os.path.join(_ART, "Tools", "blender") if _ART else os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import math
import numpy as np
import voxlib as V
import voxkit as K
from voxlib import Vox
from voxmats import IDS

ARGS = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
NO_RENDER = "--no-render" in ARGS
VIEWS = [n for a in ARGS if a.startswith("--views=") for n in a.split("=", 1)[1].split(",")]
SAMPLES = int(ARGS[ARGS.index("--samples") + 1]) if "--samples" in ARGS else 24
TASK = "catapult_tower"

VX = 0.125
NX, NY, NZ = 112, 124, 80            # 14 x 15.5 x 10 m
OX, OY = 56, 68                      # the voxel that becomes (0, 0)

WALL = "brick"
BLOCK = "stone"
WOOD = "plank"
DARK = "beam"
STEEL = "#6e7279"
WOOD_A, WOOD_B, WOOD_C = "#f4cfa4", "#dcae80", "#c89868"
IVY_TINTS = (None, "#e4f29a", "#c4e08a", "#f0f6b0", None)

# radii and heights, voxels of 12.5 cm
R_SHAFT = 26                         # 6.5 m across
R_DECK = 29                          # the plank deck inside the parapet (7.25 m across)
R_PAR = 34                           # the parapet's outer face (8.5 m across)
Z_RING = 45                          # the timber ring under the overhang starts here
Z_STONE = 51                         # ... and the parapet's stone here
Z_DECK = 60                          # the deck's top: 7.5 m
WALL_H = 4                           # the parapet's low wall above the deck (0.5 m), the crenels' sill
MERLON_H = 9                         # the merlons' tops above the deck (1.25 m)
N_MERLON = 16
ENGINE_CLEAR = 3.40                  # metres round the deck's middle kept clear for the engine and its crewman


# ====================================================================================================== helpers

def polar(v):
    """-> R (voxels from the axis), TH (degrees, 0 = the front, -Y; +90 = east, +X), Z, per voxel."""
    X, Y, Z = v.grid()
    dx, dy = X + 0.5 - OX, Y + 0.5 - OY
    return np.hypot(dx, dy), np.degrees(np.arctan2(dx, -dy)), Z


def polar_cells(v, cell):
    """As polar(), but every voxel has the radius and angle of the middle of its cell x cell block (measured from the axis)."""
    X, Y, Z = v.grid()
    dx = (np.floor((X - OX) / float(cell)) + 0.5) * cell
    dy = (np.floor((Y - OY) / float(cell)) + 0.5) * cell
    return np.hypot(dx, dy), np.degrees(np.arctan2(dx, -dy)), Z


def wrap(a):
    return (a + 180.0) % 360.0 - 180.0


def ring(v, r0, r1, z0, z1, mat, color=None, ang=None, half=None, keep=None, cell=1):
    """A ring (or a sector of one). cell: the round is stepped in blocks of this many voxels (4: half-metre blocks)."""
    R, TH, Z = v._polar if cell == 1 else v._coarse[cell]
    m = (R >= r0) & (R < r1) & (Z >= z0) & (Z < z1)
    if ang is not None:
        m &= np.abs(wrap(TH - ang)) <= half
    if keep is not None:
        m &= keep
    v.where(m, mat, color)
    return m


class Face:
    """A frame turned to an angle of the tower: a along the wall (left to right seen from outside, 0 = the middle),
    d outwards from the axis, z up; all in voxels. Any angle: a voxel is filled if its middle is in the box."""

    def __init__(self, v, ang):
        self.v = v
        t = math.radians(ang)
        X, Y, Z = v.grid()
        dx, dy = X + 0.5 - OX, Y + 0.5 - OY
        ox, oy = math.sin(t), -math.cos(t)
        ax, ay = math.cos(t), math.sin(t)
        self.A = np.round(dx * ax + dy * ay, 4)
        self.D = np.round(dx * ox + dy * oy, 4)
        self.Z = Z
        self.o, self.a = (ox, oy), (ax, ay)

    def mask(self, a0, a1, d0, d1, z0, z1):
        return (self.A >= a0) & (self.A < a1) & (self.D >= d0) & (self.D < d1) & (self.Z >= z0) & (self.Z < z1)

    def box(self, a0, a1, d0, d1, z0, z1, mat, color=None):
        self.v.where(self.mask(a0, a1, d0, d1, z0, z1), mat, WOOD_A if (mat == WOOD and color is None) else color)

    def stud(self, a, d, z):
        self.box(a, a + 1, d, d + 1, z, z + 1, "paint", STEEL)

    def voxel(self, a, d):
        """The voxel (x, y) nearest to a point of this frame."""
        return (int(math.floor(OX + a * self.a[0] + d * self.o[0])), int(math.floor(OY + a * self.a[1] + d * self.o[1])))


def drop_bottom(ob, zs=(0.0,)):
    """Delete the faces lying flat at one of the heights zs and facing down (never seen)."""
    import bmesh
    bm = bmesh.new()
    bm.from_mesh(ob.data)
    doomed = [f for f in bm.faces if f.normal.z < -0.5 and any(all(abs(vt.co.z - z) < 1e-4 for vt in f.verts) for z in zs)]
    n = len(doomed)
    bmesh.ops.delete(bm, geom=doomed, context="FACES")
    bm.to_mesh(ob.data)
    bm.free()
    ob.data.update()
    ob["voxel_faces"] = int(ob.get("voxel_faces", 0)) - n // 2
    return ob


def vine(v, axis, a, z_top, z_bot, p_out, p_in, rng, spread=0.45, tints=IVY_TINTS):
    """A trailing strand of ivy on a face (after watch_tower.py), from z_top down to z_bot. It hugs whatever is solid:
    for every height the leaf goes on the first empty voxel in front of the wall, searched from p_out to p_in."""
    leaf, glow, win = IDS["leaves"], IDS["glow"], IDS["window"]
    step = 1 if p_in > p_out else -1

    def put(aa, zz):
        if not (0 <= zz < v.n[2]):
            return
        prev = None
        for p in range(p_out, p_in + step, step):
            x, y = (aa, p) if axis == "y" else (p, aa)
            if not (0 <= x < v.n[0] and 0 <= y < v.n[1]):
                continue
            m = v.m[x, y, zz]
            if m != 0 and m != leaf:
                if m in (glow, win, IDS["paint"]):
                    return
                if prev is not None:
                    v.set(prev[0], prev[1], zz, "leaves", tints[rng.integers(len(tints))])
                return
            prev = (x, y)

    drift = 1 if rng.random() < 0.5 else -1
    for z in range(z_top, z_bot - 1, -1):
        put(a, z)
        if rng.random() < spread:
            put(a + (1 if rng.random() < 0.5 else -1), z)
        if rng.random() < 0.10:
            s = 1 if rng.random() < 0.5 else -1
            for (da, dz) in ((s, 0), (s, 1), (2 * s, 0), (2 * s, 1), (s, -1), (3 * s, 0)):
                if rng.random() < 0.75:
                    put(a + da, z + dz)
        if rng.random() < 0.08:
            drift = -drift
        r = rng.random()
        if r < 0.30:
            a += drift
        elif r < 0.36:
            a -= drift


def hanging_lantern(v, x, y, z, glow_h=5):
    """An iron-framed lantern hung from above: bottom centre at voxel (x, y, z) (it spans x-3 .. x+3)."""
    cap = "#8a6c54"
    v.box(x - 1, y - 1, z, x + 1, y + 1, z + 1, DARK, cap)
    v.box(x - 3, y - 3, z + 1, x + 3, y + 3, z + 2, DARK, cap)
    v.box(x - 2, y - 2, z + 2, x + 2, y + 2, z + 2 + glow_h, "glow", "lantern")
    for dx in (x - 3, x + 2):
        for dy in (y - 3, y + 2):
            v.box(dx, dy, z + 2, dx + 1, dy + 1, z + 2 + glow_h, DARK, cap)
    t = z + 2 + glow_h
    v.box(x - 3, y - 3, t, x + 3, y + 3, t + 1, DARK, cap)
    v.box(x - 2, y - 2, t + 1, x + 2, y + 2, t + 2, DARK, cap)
    return t + 2


def crate(size=7, name="crate"):
    v = Vox(size, size, size, VX, origin=(size // 2, size // 2, 0), name=name)
    v.box(0, 0, 0, size, size, size, WOOD, WOOD_A)
    v.frame(0, 0, 0, size, size, size, DARK)
    for x in (0, size - 1):
        for y in (0, size - 1):
            for z in (0, size - 1):
                v.set(x, y, z, "metal", "iron")
    return v


def hay_bale(v, x, y, z, sx=7, sy=6, sz=6):
    v.box(x, y, z, x + sx, y + sy, z + sz, "hay")
    for xx in (x + 1, x + sx - 2):
        v.box(xx, y, z, xx + 1, y + sy, z + sz, "hay", "#d8b060")


def top_of(v, x0, x1, y0, y1):
    col = v.m[x0:x1, y0:y1].any(axis=(0, 1))
    idx = np.nonzero(col)[0]
    return int(idx.max()) + 1 if len(idx) else 0


# ====================================================================================================== the stonework

def shaft(v):
    ring(v, 0, R_SHAFT, 0, Z_STONE, WALL, cell=2)
    # belt courses: one over the door's head, one under the windows


def base(v):
    """The stepped foot: four rings of big blocks, each cut into sectors of its own height (so no two neighbours
    are alike), the outer ones broken by gaps. Nothing in front of the door."""
    rng = np.random.default_rng(77)
    R, TH, Z = v._polar
    rings = ((31, 16, 18.0, 0.0), (35, 11, 20.0, 0.03), (39, 7, 22.5, 0.08), (43, 3, 22.5, 0.20))
    for k, (r1, h, sector, gap) in enumerate(rings):
        r0 = R_SHAFT - 1
        n = int(round(360.0 / sector))
        off = rng.uniform(0, sector)
        for i in range(n):
            a = wrap(off + i * sector)
            if rng.random() < gap:
                continue
            hh = int(max(2, h + rng.integers(-1, 2)))
            rr = r1 + int(rng.integers(0, 2)) * 2
            # the door's bay: the inner rings stand back from it and stay low beside it
            front = abs(a) < 34
            if front and k >= 1:
                if abs(a) < 20:
                    continue
                hh = min(hh, 9 - 2 * (k - 1))
            if front and k == 0:
                continue
            col = (None, "#e4e0da", "#c8c4be")[int(rng.integers(0, 3))]
            ring(v, r0, rr, 0, hh, BLOCK, col, ang=a, half=sector * 0.5, cell=4)
    # loose blocks thrown down round the foot
    for (a, d, s) in ((-62, 45, 4), (71, 46, 3), (118, 45, 4), (-128, 46, 3), (170, 45, 4), (-95, 46, 3), (38, 46, 3)):
        F = Face(v, a)
        F.box(-s / 2.0, s / 2.0, d, d + s, 0, s, BLOCK, (None, "#e4e0da")[s % 2])


def stone_finish(v):
    # the picture's stone is a cool light grey, a shade under the watch tower's cream
    v.tint(WALL, "#cfcbc6", p=1.0)
    v.tint(WALL, "#dcd8d2", p=0.28, seed=41, cell=4)
    v.tint(WALL, "#bcb8b2", p=0.20, seed=42, cell=4)
    v.tint(BLOCK, "#d6d2cc", p=1.0)
    v.tint(BLOCK, "#e4e0da", p=0.32, seed=43, cell=4)
    v.tint(BLOCK, "#c2beb8", p=0.18, seed=44, cell=4)
    v.chunky(WALL, cell=4, depth=1, p=0.11, seed=5, region=(0, 0, 0, NX, NY, Z_RING - 9))
    v.chunky(BLOCK, cell=4, depth=1, p=0.16, seed=6, region=(0, 0, 0, NX, NY, Z_RING - 9))
    v.scatter(BLOCK, "mossy_stone", p=0.11, seed=7, direction="+z")
    v.scatter(BLOCK, "mossy_stone", p=0.03, seed=9)
    v.scatter(WALL, "mossy_stone", p=0.012, seed=8)


# ====================================================================================================== windows, door

WINDOWS = (0, 45, 90, 135, 180, -135, -90, -45)


def windows(v):
    z0 = 29
    for ang in WINDOWS:
        F = Face(v, ang)
        h = R_SHAFT
        F.box(-7, 7, h - 1, h + 4, z0 - 4, z0 + 13, None)                  # clear swollen stones in front of it
        F.box(-7, 7, h - 3, h, z0 - 3, z0 + 12, WALL, "#cfcbc6")            # a flat of wall for it to sit in
        F.box(-3, 3, h - 2, h + 1, z0, z0 + 9, None)                        # the recess
        F.box(-3, 3, h - 3, h - 2, z0, z0 + 9, "window")
        F.box(-0.5, 0.5, h - 3, h - 1, z0, z0 + 9, DARK)                    # mullion and transoms
        F.box(-3, 3, h - 3, h - 1, z0 + 3, z0 + 4, DARK)
        F.box(-3, 3, h - 3, h - 1, z0 + 6, z0 + 7, DARK)
        F.box(-5, -3, h - 2, h + 1, z0 - 1, z0 + 10, WOOD)                  # jambs
        F.box(3, 5, h - 2, h + 1, z0 - 1, z0 + 10, WOOD)
        F.box(-6, 6, h - 2, h + 2, z0 + 9, z0 + 11, WOOD, WOOD_B)           # lintel
        F.box(-6, 6, h - 2, h + 3, z0 - 3, z0 - 1, WOOD, WOOD_B)            # sill
        for a in (-6, 5):
            F.stud(a, h + 2, z0 + 10)
            F.stud(a, h + 3, z0 - 2)


def door(v):
    F = Face(v, 0)
    h = R_SHAFT
    sill = 3
    z0, z1 = sill, sill + 16
    F.box(-22, 22, h - 3, h + 26, 0, 30, None)                              # the bay in front of it, clear
    F.box(-13, 13, h - 5, h, 0, 30, WALL, "#cfcbc6")                        # a flat of wall behind the frame
    # stone piers either side, stepped
    for s in (-1, 1):
        a0, a1 = (-14, -9) if s < 0 else (9, 14)
        F.box(a0, a1, h - 2, h + 3, 0, 20, BLOCK)
        F.box(a0, a1, h + 3, h + 7, 0, 9, BLOCK, "#e4e0da")
        F.box(a0 - (3 if s < 0 else 0), a1 + (3 if s > 0 else 0), h - 2, h + 5, 0, 5, BLOCK)
    # the opening and the leaf
    F.box(-5, 5, h - 4, h + 4, z0, z1, None)
    F.box(-5, 5, h - 1, h, z0, z1, WOOD, WOOD_C)
    for zz in (z0 + 3, z1 - 4):
        F.box(-5, 5, h, h + 1, zz, zz + 1, "metal", "iron")
    F.box(2, 3, h, h + 1, z0 + 7, z0 + 9, "gold")
    # the timber frame: posts of stacked blocks, a lintel, a stepped hood
    for (a0, a1) in ((-9, -5), (5, 9)):
        F.box(a0, a1, h - 2, h + 3, z0, z1, WOOD, WOOD_B)
        F.box(a0, a1, h - 2, h + 4, z0, z0 + 3, WOOD)
        F.box(a0, a1, h - 2, h + 4, z1 - 3, z1, WOOD)
    F.box(-11, 11, h - 2, h + 5, z1, z1 + 3, WOOD)
    F.box(-8, 8, h - 2, h + 6, z1 + 3, z1 + 5, WOOD, WOOD_B)
    for a in (-10, 9):
        F.stud(a, h + 5, z1 + 1)
    for a in (-7, 6):
        F.stud(a, h + 6, z1 + 4)
    # the lamp over the door, set in the lintel
    F.box(-2, 2, h + 4, h + 7, z1, z1 + 3, "glow", "lantern")
    F.box(-3, 3, h + 4, h + 7, z1 - 1, z1, DARK, "#8a6c54")
    for a in (-3, 2):
        F.box(a, a + 1, h + 4, h + 7, z1, z1 + 3, DARK, "#8a6c54")
    # landing and steps, the plank mat
    F.box(-9, 9, h - 4, h + 6, 0, sill, BLOCK, "#e4e0da")
    F.box(-8, 8, h + 6, h + 9, 0, sill - 1, BLOCK)
    F.box(-8, 8, h + 9, h + 12, 0, sill - 2, BLOCK, "#e4e0da")
    rng = np.random.default_rng(12)
    for k, d in enumerate(range(h + 14, h + 26, 2)):
        w0, w1 = 6 + int(rng.integers(0, 2)), 6 + int(rng.integers(0, 2))
        F.box(-w0, w1, d, d + 2, 0, 1, WOOD, (WOOD_A, WOOD_B, WOOD_C)[k % 3])
    # rod brackets for the banners either side
    for s in (-1, 1):
        for a in (s * 18 - 6, s * 18 + 5):
            F.box(a, a + 1, h - 3, h + 5, 25, 26, "metal", "iron")


# ====================================================================================================== the crown

def crown(v):
    R, TH, Z = v._polar
    # the timber ring and its corbels
    ring(v, 0, R_SHAFT + 3, Z_RING, Z_STONE, WOOD, WOOD_A, cell=2)
    ring(v, 0, R_SHAFT + 5, Z_STONE - 2, Z_STONE, WOOD, WOOD_B, cell=2)
    step = 360.0 / N_MERLON
    for i in range(N_MERLON):
        F = Face(v, wrap(i * step + step * 0.5))
        h = R_SHAFT
        F.box(-1.5, 1.5, h - 1, h + 2, Z_RING - 7, Z_RING, "post")                 # the post on the wall
        for k in range(3):                                                        # the stepped strut
            F.box(-1.5, 1.5, h + 1 + 2 * k, h + 4 + 2 * k, Z_RING - 5 + 2 * k, Z_RING + 1 + 2 * k, WOOD, (WOOD_B, WOOD_C, WOOD_B)[k])
        F.box(-1.5, 1.5, h + 1, R_PAR - 1, Z_STONE - 2, Z_STONE, WOOD, WOOD_C)    # the arm under the stone
        F.stud(-0.5, h + 2, Z_RING - 5)
    # the parapet: a stone drum over the ring, the deck in it, the low wall and the merlons
    ring(v, 0, R_PAR, Z_STONE, Z_DECK - 2, BLOCK, cell=2)
    ring(v, 0, R_PAR, Z_DECK - 2, Z_DECK + WALL_H, BLOCK, cell=2)
    ring(v, 0, R_DECK, Z_DECK - 2, Z_DECK + WALL_H, None, cell=2)
    for i in range(N_MERLON):
        col = (None, "#e4e0da", "#c8c4be")[i % 3]
        m = ring(v, 0, R_PAR, Z_DECK + WALL_H, Z_DECK + MERLON_H, BLOCK, col, ang=wrap(i * step), half=7.0, cell=2)
        v.where(m & (v._coarse[2][0] < R_DECK), None)
    # the deck: boards laid across, in three shades
    X, Y, _ = v.grid()
    deck = (v._coarse[2][0] < R_DECK) & (Z >= Z_DECK - 2) & (Z < Z_DECK)
    for k, col in enumerate((WOOD_A, WOOD_B, "#ecd8bc")):
        v.where(deck & (((X // 3) + (Y // 17)) % 3 == k), WOOD, col)
    crown_region = (v._polar[2] >= Z_STONE)
    for col, pp, seed in (("#d6d2cc", 1.0, 0), ("#e4e0da", 0.32, 45), ("#c2beb8", 0.18, 46)):
        X, Y, Z = v.grid()
        pick = V._hash3(X // 4, Y // 4, Z // 4, seed + v.seed * 13 + 3) < pp
        v.c[v.mask(BLOCK) & crown_region & pick] = V.rgb(col)
    v.chunky(BLOCK, cell=4, depth=1, p=0.12, seed=19, region=(0, 0, Z_STONE + 2, NX, NY, Z_DECK - 1))
    v.scatter(BLOCK, "mossy_stone", p=0.14, seed=27, direction="+z", region=(0, 0, Z_STONE, NX, NY, NZ))
    # lanterns on iron brackets, at the diagonals
    for ang in (45, 135, -135, -45):
        F = Face(v, ang)
        F.box(-0.5, 0.5, R_PAR - 1, R_PAR + 5, Z_DECK + 1, Z_DECK + 2, "metal", "iron")
        F.box(-0.5, 0.5, R_PAR, R_PAR + 1, Z_DECK - 2, Z_DECK + 1, "metal", "iron")
        x, y = F.voxel(0, R_PAR + 3.6)
        hanging_lantern(v, x, y, Z_DECK - 6, glow_h=3)
        v.box(x, y, Z_DECK, x + 1, y + 1, Z_DECK + 1, "metal", "iron")


PENNANTS = (22.5, 67.5, 112.5, 157.5, -157.5, -112.5, -67.5, -22.5)


def pennants(v):
    """Small pointed pennants on the parapet between the banners and the lanterns: a slab of cloth one voxel thick."""
    for ang in PENNANTS:
        F = Face(v, ang)
        zt = Z_DECK + 2
        m = np.zeros(v.n, bool)
        for j in range(11):
            half = 2.5 if j < 7 else 2.5 - (j - 6) * 0.6
            row = F.mask(-half, half, R_PAR, R_PAR + 1.01, zt - 1 - j, zt - j) & (v.m == 0)
            edge = F.mask(-half, -half + 1, R_PAR, R_PAR + 1.01, zt - 1 - j, zt - j) | F.mask(half - 1, half, R_PAR, R_PAR + 1.01, zt - 1 - j, zt - j)
            v.where(row, "paint", "banner" if (j * 3 + int(ang)) % 5 else "banner_dark")
            v.where(row & edge, "paint", "gold")
            if j >= 9:
                v.where(row, "paint", "gold")
            m |= row
        idx = np.argwhere(m)
        if len(idx):
            lo, hi = idx.min(axis=0), idx.max(axis=0) + 1
            v.hang(region=(lo[0], lo[1], lo[2], hi[0], hi[1], hi[2]))
        F.box(-3, 3, R_PAR, R_PAR + 1.5, zt, zt + 1, DARK)                         # its rod


# ====================================================================================================== clutter, ivy

def deck_things(v):
    """(Not used since the tower has its own engine: that fills the deck and turns on it, its barrel and crate with it.)"""
    for (ang, r, g) in ((-150, 25.0, K.barrel()), (-124, 25.2, crate(6)), (148, 25.6, crate(5))):
        F = Face(v, ang)
        x, y = F.voxel(0, r)
        v.stamp(g, x, y, Z_DECK)


def clutter(v):
    F = Face(v, 0)

    def put(g, a, d, z=None):
        x, y = F.voxel(a, d)
        v.stamp(g, x, y, top_of(v, x - 2, x + 2, y - 2, y + 2) if z is None else z)

    # front left: two barrels, one on the other, and crates
    put(K.barrel(), -37, 36, 0)
    put(K.barrel(), -37, 36, 8)
    put(K.barrel(), -30, 41, 0)
    put(crate(7), -21, 43, 0)
    # front right: a crate by the steps, golden hay bales stacked
    put(crate(7), 16, 44, 0)
    for (a, d, sa, sd, sz, z) in ((27, 40, 7, 6, 6, 0), (35, 38, 7, 6, 6, 0), (30, 46, 6, 7, 5, 0), (31, 40, 7, 6, 6, 6)):
        x, y = F.voxel(a, d)
        hay_bale(v, x, y - sd, z, sa, sd, sz)
    # the back: a barrel and a crate
    B = Face(v, 180)
    for (g, a, d) in ((K.barrel(), -10, 47), (crate(7), 4, 48)):
        x, y = B.voxel(a, d)
        v.stamp(g, x, y, 0)


def vines(v):
    rng = np.random.default_rng(31)
    f_out, f_in = OY - 46, OY - 10
    vine(v, "y", OX - 19, Z_RING - 2, 22, f_out, f_in, rng, spread=0.7)
    vine(v, "y", OX - 15, 40, 8, f_out, f_in, rng, spread=0.75)
    vine(v, "y", OX + 17, 44, 16, f_out, f_in, rng, spread=0.7)
    vine(v, "y", OX + 21, 26, 2, f_out, f_in, rng, spread=0.8)
    vine(v, "y", OX - 26, 22, 2, f_out, f_in, rng, spread=0.8)
    vine(v, "y", OX + 10, Z_DECK + 3, Z_STONE, f_out, f_in, rng, spread=0.6)
    w_out, w_in = OX - 46, OX - 10
    vine(v, "x", OY + 12, Z_RING - 2, 24, w_out, w_in, rng, spread=0.7)
    vine(v, "x", OY - 16, 30, 2, w_out, w_in, rng, spread=0.8)
    vine(v, "x", OY - 6, Z_DECK + 3, Z_STONE, w_out, w_in, rng, spread=0.6)
    e_out, e_in = OX + 45, OX + 10
    vine(v, "x", OY - 13, Z_RING - 2, 26, e_out, e_in, rng, spread=0.7)
    vine(v, "x", OY + 16, 34, 2, e_out, e_in, rng, spread=0.8)
    n_out, n_in = OY + 45, OY + 10
    vine(v, "y", OX + 14, Z_RING - 2, 20, n_out, n_in, rng, spread=0.7)
    vine(v, "y", OX - 18, 30, 2, n_out, n_in, rng, spread=0.8)
    vine(v, "y", OX - 4, Z_DECK + 3, Z_STONE, n_out, n_in, rng, spread=0.6)
    # moss cushions on the base's steps
    v.scatter("mossy_stone", "leaves", p=0.10, seed=61, direction="+z", color="#c4e08a", region=(0, 0, 0, NX, NY, 30))


# ====================================================================================================== build

def build():
    v = Vox(NX, NY, NZ, VX, origin=(OX, OY, 0), name="cattower", seed=23)
    v._polar = polar(v)
    v._coarse = {2: polar_cells(v, 2), 4: polar_cells(v, 4)}
    shaft(v)
    base(v)
    stone_finish(v)
    windows(v)
    door(v)
    crown(v)
    pennants(v)
    clutter(v)
    vines(v)

    parts = [v]
    # banners either side of the door, on rods on iron brackets
    by = -(R_SHAFT + 3) * VX - 0.0625
    for s in (-1, 1):
        parts.append(K.banner("tree", w=16, h=30, notch=6, name="banner%d" % s).at(s * 18 * VX, by, 25.5 * VX))
    # banners hanging from the parapet, front, east, back and west
    r = R_PAR * VX + 0.07 + VX
    zt = (Z_DECK + 3) * VX
    for k, (x, y) in enumerate(((0.0, -r), (r, 0.0), (0.0, r), (-r, 0.0))):
        parts.append(K.banner("tree", w=14, h=22, notch=5, name="crown%d" % k).at(x, y, zt, rot=k))
    ob = V.join(parts, "SM_CatapultTower")
    drop_bottom(ob, zs=(0.0,))
    return ob


# ====================================================================================================== main

def render(path, target=(0, 0, 1.5), az=28.0, el=32.0, dist=22.0, lens=85.0, res=(900, 1000), samples=24, sun_az=-60.0, sun_el=32.0):
    import bpy
    scene = bpy.context.scene
    if "Sun" not in bpy.data.objects:
        V.setup_light(scene, sun_az, sun_el)
    if "PreviewGround" not in bpy.data.objects:
        bpy.ops.mesh.primitive_plane_add(size=400, location=(0, 0, -0.001))
        g = bpy.context.active_object
        g.name = "PreviewGround"
        gm = bpy.data.materials.new("PreviewGround")
        gm.use_nodes = True
        gm.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = (0.42, 0.40, 0.38, 1)
        gm.node_tree.nodes["Principled BSDF"].inputs["Roughness"].default_value = 1.0
        g.data.materials.append(gm)
    cam = bpy.data.objects.get("PreviewCam")
    if cam is None:
        cam = bpy.data.objects.new("PreviewCam", bpy.data.cameras.new("PreviewCam"))
        scene.collection.objects.link(cam)
    a, e = math.radians(az), math.radians(el)
    cam.location = (target[0] + math.sin(a) * math.cos(e) * dist, target[1] - math.cos(a) * math.cos(e) * dist, target[2] + math.sin(e) * dist)
    V.look_at(cam, target)
    cam.data.lens = lens
    cam.data.clip_end = 2000
    scene.camera = cam
    scene.render.resolution_x, scene.render.resolution_y = res
    scene.render.filepath = path
    for transform, look in (("Filmic", "Medium High Contrast"), ("AgX", "AgX - Medium High Contrast")):
        try:
            scene.view_settings.view_transform = transform
            scene.view_settings.look = look
            break
        except Exception:
            continue
    scene.render.engine = "CYCLES"
    scene.cycles.samples = samples
    scene.cycles.use_denoising = True
    scene.cycles.max_bounces = 3
    scene.cycles.device = "CPU"
    scene.render.threads_mode = "FIXED"
    scene.render.threads = 6                                   # (the PC is shared: half its cores)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    bpy.ops.render.render(write_still=True)
    print("rendered", path)


def preview(tag, **kw):
    if NO_RENDER or (VIEWS and tag not in VIEWS):
        return
    kw.setdefault("samples", SAMPLES)
    render(os.path.join(os.environ.get("VL_PREVIEWS") or V.PREVIEWS, "%s_%s.png" % (TASK, tag)), **kw)


def main():
    V.reset_scene()
    ob = build()
    print("faces", ob["voxel_faces"])
    if "--no-export" not in ARGS:
        V.export_gltf(ob, collision="complex", extra=dict(engine=dict(deck_z=Z_DECK * VX, clear=ENGINE_CLEAR, deck_radius=R_DECK * VX)))
    preview("ref", target=(0, 0, 4.6), az=-20, el=27, dist=40, lens=85, sun_az=-70, sun_el=40)
    preview("back", target=(0, 0, 4.9), az=150, el=22, dist=58, lens=85, sun_az=100, sun_el=40)
    preview("door", target=(0, -3.0, 2.2), az=-18, el=10, dist=17, lens=50, res=(1100, 900), sun_az=-70, sun_el=40)
    preview("top", target=(0, 0, 8.2), az=-30, el=38, dist=22, lens=50, res=(1100, 900), sun_az=-70, sun_el=40)


if __name__ == "__main__":
    main()
