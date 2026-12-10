#!/usr/bin/env python3
"""The redesign's props and plants, built with rdkit: SourceArt/Redesign/Meshes/SM_RD_*.glb (+ .json).

    Tools/.venv/Scripts/python.exe Tools/redesign/rdassets.py [name ...] [--preview]

Each build_* returns an rdkit.Mesh (origin: the footprint's middle on the ground; front on -Y). KINDS maps the asset
names to their builders; the level plan (lookmine_plan.py) calls the same builders for what it bakes into the level's
chunks, so a prop is the same whether it is placed as an actor or baked.

Material slots (Tools/redesign/build_look.py makes an instance of M_RD_Block for each): stone, stone_dark, wood,
wood_dark, plank, wood_end, bark, tile, leaves, metal, rope, glow, ore; plants (M_RD_Plant).
"""
import math
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rdkit as K
from rdkit import Mesh, T, rot_x, rot_y, rot_z


# ------------------------------------------------------------------------------------------------ helpers
def wood_tint(rng, base=0.92, var=0.09, warm=0.04):
    b = base * (1.0 + rng.uniform(-var, var))
    w = rng.uniform(-warm, warm)
    return np.clip(np.array([b * (1 + w), b, b * (1 - w * 1.5)]), 0, 1)


def stone_tint(rng, base=0.92, var=0.07, warm=0.03):
    b = base * (1.0 + rng.uniform(-var, var))
    w = rng.uniform(-warm, warm)
    return np.clip(np.array([b * (1 + w), b, b * (1 - w * 1.6)]), 0, 1)


def frame(p0, p1, up=(0, 0, 1)):
    """The turn of a beam from p0 to p1: its X along it, its Z as near `up` as it can be. -> (R, length, middle)."""
    p0, p1 = np.asarray(p0, np.float64), np.asarray(p1, np.float64)
    d = p1 - p0
    L = float(np.linalg.norm(d))
    x = d / L
    up = np.asarray(up, np.float64)
    y = np.cross(up, x)
    if np.linalg.norm(y) < 1e-6:
        y = np.cross(np.array([0.0, 1.0, 0.0]), x)
    y = y / np.linalg.norm(y)
    z = np.cross(x, y)
    return np.stack([x, y, z], axis=1), L, (p0 + p1) * 0.5


def beam(m, p0, p1, w, h, slot="wood", tint=(1, 1, 1), up=(0, 0, 1), extend=0.0, **kw):
    """A timber from p0 to p1, w wide and h deep, the grain along it."""
    R, L, mid = frame(p0, p1, up)
    m.box(mid, (L + 2 * extend, w, h), slot, R=R, tint=tint, grain=True, ground=kw.pop("ground", 1.0), **kw)


def chipped(m, c, size, slot="stone", R=None, tint=(1, 1, 1), moss=0.0, chips=2, rng=None, cell=0.125, top=None, faces="all", ground=0.9):
    """A cut block with chipped corners and arrises: a lump of `cell` cells with a few corner and edge bites."""
    rng = rng or m.rng
    size = np.asarray(size, np.float64)
    n = np.maximum(1, np.round(size / cell).astype(int))
    if chips <= 0 or n.min() < 2:
        m.box(c, size, slot, R=R, tint=tint, moss=moss, top=top, ground=ground)
        return
    occ = np.ones(tuple(n), bool)
    for _ in range(chips):
        kind = rng.random()
        ax = int(rng.integers(0, 3))
        if kind < 0.55:                                   # a corner bite
            d = [int(rng.integers(1, max(2, n[i] // 3 + 1))) for i in range(3)]
            d = [min(d[i], 2 if cell > 0.1 else 3) for i in range(3)]
            sl = []
            for i in range(3):
                hi = rng.random() < (0.75 if i == 2 else 0.5)          # (mostly the upper corners: what one sees)
                if faces == "front" and i == 1:
                    hi = False
                sl.append(slice(n[i] - d[i], n[i]) if hi else slice(0, d[i]))
            occ[tuple(sl)] = False
        else:                                             # a bite out of an edge: a run of cells along one axis
            run = int(rng.integers(max(1, n[ax] // 4), max(2, n[ax] // 2 + 1)))
            start = int(rng.integers(0, n[ax] - run + 1))
            sl = [None, None, None]
            sl[ax] = slice(start, start + run)
            for i in range(3):
                if i == ax:
                    continue
                hi = rng.random() < (0.8 if i == 2 else 0.5)
                if faces == "front" and i == 1:
                    hi = False
                sl[i] = slice(n[i] - 1, n[i]) if hi else slice(0, 1)
            occ[tuple(sl)] = False
    cs = size / n
    m.lump(occ, cs, -size * 0.5, slot, R=R, pos=c, tint=tint, moss=moss, top=top, ground=ground)


def wheel(m, c, r, thick, axis="y", slot="wood", tint=(0.8, 0.74, 0.68), hub="metal"):
    """A cart or pulley wheel: three slabs turned 0, 60 and 120 degrees (a twelve-sided disc of blocks), a rim, a hub."""
    c = np.asarray(c, np.float64)
    side = 2 * r * math.sin(math.radians(30)) * 1.02
    for k in range(3):
        Rk = rot_y(60 * k) if axis == "y" else rot_x(60 * k)
        sz = (2 * r * math.cos(math.radians(30)), thick, side) if axis == "y" else (thick, 2 * r * math.cos(math.radians(30)), side)
        m.box(c, sz, slot, R=Rk, tint=np.asarray(tint) * (1.0 - 0.05 * k), grain=True, ground=1.0)
    hs = (r * 0.42, thick + 0.06, r * 0.42) if axis == "y" else (thick + 0.06, r * 0.42, r * 0.42)
    m.box(c, hs, hub, tint=(0.9, 0.9, 0.9), ground=1.0)


def lantern(m, c, s=1.0, light=0.8):
    """A box lantern hanging with its top at c: an iron cap and foot, four corner bars, amber glass; a lamp in it."""
    c = np.asarray(c, np.float64)
    w, h = 0.36 * s, 0.44 * s
    iron = (0.62, 0.6, 0.6)
    m.box(c + (0, 0, -0.03 * s), (w + 0.12 * s, w + 0.12 * s, 0.06 * s), "metal", tint=iron, ground=1.0)
    m.box(c + (0, 0, 0.03 * s), (w * 0.5, w * 0.5, 0.07 * s), "metal", tint=iron, ground=1.0)
    # (the glass's alpha is this lantern's own phase: the material's flicker reads it, so no two pulse together)
    m.box(c + (0, 0, -0.06 * s - h * 0.5), (w - 0.07 * s, w - 0.07 * s, h), "glow", ground=1.0, edges=False, moss=float(m.rng.random()))
    for sx in (-1, 1):
        for sy in (-1, 1):
            m.box(c + (sx * (w * 0.5 - 0.02 * s), sy * (w * 0.5 - 0.02 * s), -0.06 * s - h * 0.5), (0.06 * s, 0.06 * s, h), "metal", tint=iron, ground=1.0)
    for sx, sy, sw, sd in ((0, -1, w, 0.04 * s), (0, 1, w, 0.04 * s), (-1, 0, 0.04 * s, w), (1, 0, 0.04 * s, w)):   # a bar across the middle of each pane
        m.box(c + (sx * (w * 0.5 - 0.02 * s), sy * (w * 0.5 - 0.02 * s), -0.06 * s - h * 0.5), (sw if sx == 0 else 0.045 * s, sd if sy == 0 else 0.045 * s, 0.05 * s), "metal", tint=iron, ground=1.0)
    m.box(c + (0, 0, -0.06 * s - h - 0.03 * s), (w + 0.08 * s, w + 0.08 * s, 0.06 * s), "metal", tint=iron, ground=1.0)
    m.lights.append([c[0], c[1], c[2] - 0.06 * s - h * 0.5, light])       # (no flame: the glass and the lamp flicker instead)


def chain(m, top, length, link=0.09):
    top = np.asarray(top, np.float64)
    n = max(1, int(round(length / link)))
    for k in range(n):
        sz = (0.07, 0.035, link) if k % 2 == 0 else (0.035, 0.07, link)
        m.box(top - (0, 0, (k + 0.5) * link), sz, "metal", tint=(0.55, 0.55, 0.56), ground=1.0)


def ore_heap(m, c, rx, ry, h, n, rng, slot="ore", size=(0.14, 0.3)):
    """A heap of broken stone: small turned lumps piled into a mound. Every lump RESTS on what is under it (2 cm into
    it): a stepped core of the same stone gives the mound its shape, and each lump is dropped onto the core and the lumps
    already there (a height map of 5 cm), so nothing floats (8 Dec 2026: lumps had been put at a height of their own)."""
    c = np.asarray(c, np.float64)
    g = 0.05
    nx, ny = int(math.ceil(2 * rx / g)) + 9, int(math.ceil(2 * ry / g)) + 9
    hm = np.zeros((ny, nx))
    gx = (np.arange(nx) + 0.5) * g - nx * g * 0.5
    gy = (np.arange(ny) + 0.5) * g - ny * g * 0.5
    # the core: a stepped dome of 12.5 cm cells, 0.8 of the heap's radii and 0.7 of its height
    if h > 0.2:
        cell = 0.125
        kx, ky = max(1, int(round(1.6 * rx / cell))), max(1, int(round(1.6 * ry / cell)))
        kz = max(1, int(round(0.7 * h / cell)))
        u = ((np.arange(kx) + 0.5) * cell - kx * cell * 0.5) / (0.8 * rx)
        v = ((np.arange(ky) + 0.5) * cell - ky * cell * 0.5) / (0.8 * ry)
        rho2 = u[:, None] ** 2 + v[None, :] ** 2
        col = np.floor(np.clip(1.0 - rho2, 0.0, 1.0) * kz + 0.5).astype(int)
        occ = np.arange(kz)[None, None, :] < col[..., None]
        if occ.any():
            m.lump(occ, (cell, cell, cell), (-kx * cell * 0.5, -ky * cell * 0.5, -0.02), slot, pos=c, tint=stone_tint(rng, 0.86, 0.05), ground=0.95)
            cu = np.clip(((gx[None, :] + kx * cell * 0.5) / cell).astype(int), 0, kx - 1)
            cv = np.clip(((gy[:, None] + ky * cell * 0.5) / cell).astype(int), 0, ky - 1)
            inside = (np.abs(gx[None, :]) < kx * cell * 0.5) & (np.abs(gy[:, None]) < ky * cell * 0.5)
            hm = np.where(inside, col[cu, cv] * cell - 0.02, hm)
    for _ in range(n):
        a, r = rng.uniform(0, 2 * math.pi), math.sqrt(rng.random())
        x, y = math.cos(a) * r * rx, math.sin(a) * r * ry
        s = rng.uniform(size[0], size[1], 3) * (1.0 - 0.3 * r)
        R = rot_z(rng.uniform(0, 90)) @ rot_x(rng.uniform(-10, 10)) @ rot_y(rng.uniform(-10, 10))
        q = 0.35 * min(s[0], s[1])                         # (the square surely under the lump, whatever its turn)
        i0, i1 = np.searchsorted(gx, x - q), np.searchsorted(gx, x + q) + 1
        j0, j1 = np.searchsorted(gy, y - q), np.searchsorted(gy, y + q) + 1
        base = float(hm[j0:j1, i0:i1].max()) if j1 > j0 and i1 > i0 else 0.0
        if base > h * (1.0 - r * r) + 0.03:                # (the mound keeps its shape: no tower of lumps)
            continue
        z = base + s[2] * 0.5 - 0.035
        hm[j0:j1, i0:i1] = np.maximum(hm[j0:j1, i0:i1], z + s[2] * 0.5 - 0.03)
        m.box(c + (x, y, z), s, slot, R=R, tint=stone_tint(rng, 0.94, 0.07), ground=0.95)


# ------------------------------------------------------------------------------------------------ small things on the ground
def build_pebble(v=0):
    m = Mesh("SM_RD_Pebble_%s" % "ABCD"[v], seed=100 + v)
    r = m.rng
    for _ in range((1, 2, 3, 1)[v]):
        s = np.array([r.uniform(0.07, 0.16), r.uniform(0.06, 0.13), r.uniform(0.04, 0.08)]) * (1.4 if v == 3 else 1.0)
        m.box((r.uniform(-0.06, 0.06) * (v > 0), r.uniform(-0.06, 0.06) * (v > 0), s[2] * 0.5 - 0.012), s, "stone",
              R=rot_z(r.uniform(0, 90)), tint=stone_tint(r, 0.93, 0.1, 0.05), ground=0.8, skip=("-z",))
    return m


def build_cobble(v=0):
    """A stone set in the ground: only its worn top shows (2 to 5 cm proud)."""
    m = Mesh("SM_RD_Cobble_%s" % "ABC"[v], seed=120 + v)
    r = m.rng
    s = np.array([(0.34, 0.27, 0.10), (0.46, 0.33, 0.12), (0.27, 0.23, 0.09)][v])
    chipped(m, (0, 0, s[2] * 0.5 - 0.05), s, "stone", R=rot_z(r.uniform(-12, 12)), tint=stone_tint(r, 0.9, 0.05), moss=0.1, chips=2, cell=0.0625 if v == 2 else 0.115, ground=0.78)
    return m


def build_rubble(v=0):
    """Broken stone under a quarry face: one to four turned, chipped lumps."""
    m = Mesh("SM_RD_Rubble_%s" % "ABCDE"[v], seed=140 + v)
    r = m.rng
    n = (1, 2, 3, 4, 1)[v]
    for i in range(n):
        s = np.array([r.uniform(0.22, 0.5), r.uniform(0.2, 0.42), r.uniform(0.16, 0.34)]) * (1.5 if v == 4 else 1.0)
        R = rot_z(r.uniform(0, 180)) @ rot_x(r.uniform(-14, 14)) @ rot_y(r.uniform(-14, 14))
        a = r.uniform(0, 2 * math.pi)
        d = 0.0 if n == 1 else r.uniform(0.15, 0.42)
        chipped(m, (math.cos(a) * d, math.sin(a) * d, s[2] * 0.42 + (0.18 if i == 3 else 0.0)), s, "stone", R=R, tint=stone_tint(r, 0.9, 0.09),
                moss=r.uniform(0.0, 0.5), chips=int(r.integers(1, 4)), cell=0.0625 if s.min() < 0.26 else 0.11, ground=0.8)
    return m


def build_cutblock(v=0):
    """A squared block left lying: cleaner than rubble, a chip or two."""
    m = Mesh("SM_RD_CutBlock_%s" % "ABCD"[v], seed=160 + v)
    r = m.rng
    s = np.array([(0.56, 0.5, 0.5), (0.75, 0.5, 0.44), (0.5, 0.5, 0.31), (1.0, 0.56, 0.5)][v])
    chipped(m, (0, 0, s[2] * 0.5), s, "stone", tint=stone_tint(r, 0.95, 0.04), moss=0.12, chips=2, cell=0.0625, ground=0.84)
    return m


# ------------------------------------------------------------------------------------------------ the yard's props
def build_pallet(v=0):
    """A timber pallet of cut blocks: v 0: 2 x 2 x 2, 1: 3 x 2 x 1 and loose ones, 2: 4 x 2 x 2 with a heap on top."""
    m = Mesh("SM_RD_Pallet_%s" % "ABC"[v], seed=200 + v)
    r = m.rng
    nx, ny, nz = ((2, 2, 2), (3, 2, 1), (4, 2, 2))[v]
    b = 0.53
    W, D = nx * b + 0.16, ny * b + 0.16
    for sy in (-1, 0, 1):                                       # three runners, boards across
        m.box((0, sy * (D * 0.5 - 0.08), 0.05), (W, 0.14, 0.1), "wood_dark", tint=wood_tint(r, 0.8), grain=True, ground=0.8)
    nb = int(W / 0.19)
    for i in range(nb):
        x = -W * 0.5 + (i + 0.5) * W / nb
        m.box((x, 0, 0.125), (W / nb - 0.03, D + r.uniform(-0.02, 0.04), 0.05), "wood", tint=wood_tint(r, 0.86, 0.12), grain=True, ground=1.0)
    for k in range(nz):
        for j in range(ny):
            for i in range(nx):
                if k == nz - 1 and v == 1 and i == 2 and j == 1:
                    continue
                s = np.array([b - 0.03, b - 0.03, b - 0.03]) + r.uniform(-0.012, 0.0, 3)
                c = (-(nx - 1) * b * 0.5 + i * b + r.uniform(-0.012, 0.012), -(ny - 1) * b * 0.5 + j * b + r.uniform(-0.012, 0.012), 0.145 + k * (b - 0.035) + s[2] * 0.5)
                chipped(m, c, s, "stone", R=rot_z(r.uniform(-1.5, 1.5)), tint=stone_tint(r, 0.96, 0.045), chips=int(r.integers(0, 3)), cell=0.0625 * 2, ground=0.9)
    if v == 2:
        ore_heap(m, (0.2, 0, 0.145 + nz * (b - 0.035) - 0.03), 0.8, 0.42, 0.34, 26, r, "stone")      # (each layer rests on the one under it)
    m.block((0, 0, (0.15 + nz * b) * 0.5), (W, D, 0.15 + nz * b))
    return m


def build_crate(v=0):
    """v 0: a closed crate, 1: an open one heaped with ore."""
    m = Mesh("SM_RD_Crate_%s" % "AB"[v], seed=220 + v)
    r = m.rng
    w, h = 0.78, 0.62
    n = 4
    for i in range(n):                                          # the sides: upright boards
        for (ax, sg) in ((0, 1), (0, -1), (1, 1), (1, -1)):
            off = -w * 0.5 + (i + 0.5) * w / n
            c = [0, 0, h * 0.5 + 0.02]
            c[ax] = sg * (w * 0.5 - 0.02)
            c[1 - ax] = off
            sz = [w / n - 0.012, w / n - 0.012, h]
            sz[ax] = 0.04
            m.box(c, sz, "wood", tint=wood_tint(r, 0.88, 0.1), grain=True, ground=0.85)
    for (ax, sg) in ((0, 1), (0, -1), (1, 1), (1, -1)):         # a frame round each side, a diagonal
        for z in (0.06, h - 0.04):
            c = [0, 0, z + 0.02]
            c[ax] = sg * (w * 0.5 + 0.012)
            sz = [w + 0.05, w + 0.05, 0.085]
            sz[ax] = 0.03
            m.box(c, sz, "wood_dark", tint=wood_tint(r, 0.78), grain=True, ground=1.0)
        p0 = [0, 0, 0.1]
        p1 = [0, 0, h - 0.06]
        p0[ax] = p1[ax] = sg * (w * 0.5 + 0.012)
        p0[1 - ax], p1[1 - ax] = -w * 0.5 + 0.06, w * 0.5 - 0.06
        beam(m, p0, p1, 0.03 if ax == 1 else 0.08, 0.08 if ax == 1 else 0.03, "wood_dark", wood_tint(r, 0.76), up=(1, 0, 0) if ax == 0 else (0, 1, 0))
    m.box((0, 0, 0.03), (w - 0.04, w - 0.04, 0.04), "wood_dark", tint=wood_tint(r, 0.7), grain=True, ground=1.0)
    if v == 0:
        for i in range(n):
            m.box((-w * 0.5 + (i + 0.5) * w / n, 0, h + 0.04), (w / n - 0.012, w + 0.03, 0.04), "wood", tint=wood_tint(r, 0.9, 0.1), grain=True, ground=1.0)
    else:
        ore_heap(m, (0, 0, h - 0.14), 0.3, 0.3, 0.3, 22, r, "ore", (0.1, 0.2))
    m.block((0, 0, h * 0.5), (w, w, h))
    return m


def build_barrel():
    m = Mesh("SM_RD_Barrel", seed=230)
    r = m.rng
    h = 0.95
    for k, (z0, z1, d) in enumerate(((0.0, 0.2, 0.60), (0.2, 0.75, 0.70), (0.75, h, 0.60))):
        for a in (0, 45, 90, 135):                             # four slabs: an eight-sided stave ring
            m.box((0, 0, (z0 + z1) * 0.5), (d, d * 0.4142, z1 - z0), "wood", R=rot_z(a + 22.5), tint=wood_tint(r, 0.86, 0.06), grain=False,
                  ground=0.85 if k == 0 else 1.0, uvoff=(r.integers(0, 128) * T, 0))
    for z in (0.16, 0.77):                                     # iron hoops
        for a in (0, 45, 90, 135):
            m.box((0, 0, z), (0.69, 0.69 * 0.4142, 0.06), "metal", R=rot_z(a + 22.5), tint=(0.62, 0.6, 0.6), ground=1.0)
    for a in (0, 45, 90, 135):
        m.box((0, 0, h - 0.015), (0.52, 0.52 * 0.4142, 0.03), "wood_end", R=rot_z(a + 22.5), tint=wood_tint(r, 0.82), ground=1.0, edges=False)
    m.block((0, 0, h * 0.5), (0.66, 0.66, h))
    return m


def build_planks():
    """A stack of sawn planks on two bearers."""
    m = Mesh("SM_RD_Planks", seed=240)
    r = m.rng
    L = 2.9
    for x in (-0.9, 0.9):
        m.box((x, 0, 0.06), (0.14, 1.2, 0.12), "wood_dark", tint=wood_tint(r, 0.75), grain=True, ground=0.8)
    z = 0.12
    for layer in range(5):
        n = 4 if layer < 3 else 3 if layer == 3 else 2
        wd = 0.27
        for i in range(n):
            y = (i - (n - 1) * 0.5) * (wd + 0.012) + r.uniform(-0.02, 0.02) - (0.08 * layer if layer > 2 else 0)
            m.box((r.uniform(-0.12, 0.12), y, z + 0.035), (L + r.uniform(-0.25, 0.1), wd, 0.07), "wood", R=rot_z(r.uniform(-1.6, 1.6)),
                  tint=wood_tint(r, 0.93, 0.1), grain=True, ground=1.0)
        z += 0.075
    m.block((0, 0, 0.25), (L, 1.15, 0.5))
    return m


def build_cart():
    """A two-axle ore cart: plank bed and sides, four spoked wheels, a draw bar; heaped with broken ore."""
    m = Mesh("SM_RD_Cart", seed=250)
    r = m.rng
    L, W, z0 = 1.9, 1.05, 0.52
    for i in range(5):
        m.box((0, -W * 0.5 + (i + 0.5) * W / 5, z0), (L, W / 5 - 0.012, 0.06), "wood", tint=wood_tint(r, 0.85, 0.1), grain=True, ground=1.0)
    for sy in (-1, 1):                                          # the sides: two boards, stakes outside
        for k in range(2):
            m.box((0, sy * (W * 0.5 - 0.02), z0 + 0.13 + k * 0.19), (L + 0.02, 0.05, 0.18), "wood", tint=wood_tint(r, 0.9, 0.1), grain=True, ground=1.0)
        for x in (-0.7, 0.0, 0.7):
            m.box((x, sy * (W * 0.5 + 0.025), z0 + 0.2), (0.09, 0.05, 0.5), "wood_dark", tint=wood_tint(r, 0.75), grain=True, ground=1.0)
    for sx in (-1, 1):                                          # the ends
        for k in range(2):
            m.box((sx * (L * 0.5 - 0.02), 0, z0 + 0.13 + k * 0.19), (0.05, W - 0.04, 0.18), "wood", tint=wood_tint(r, 0.88, 0.1), grain=True, ground=1.0)
    for x in (-0.62, 0.62):                                     # axles and wheels
        m.box((x, 0, 0.36), (0.1, W + 0.3, 0.1), "wood_dark", tint=wood_tint(r, 0.68), grain=True, ground=1.0)
        m.box((x, 0, 0.45), (0.16, W - 0.1, 0.09), "wood_dark", tint=wood_tint(r, 0.72), grain=True, ground=1.0)
        for sy in (-1, 1):
            wheel(m, (x, sy * (W * 0.5 + 0.13), 0.36), 0.36, 0.09, "y", "wood_dark", wood_tint(r, 0.82))
    beam(m, (L * 0.5, 0, z0 - 0.05), (L * 0.5 + 1.15, 0, 0.3), 0.09, 0.09, "wood_dark", wood_tint(r, 0.75))
    m.box((L * 0.5 + 1.12, 0, 0.3), (0.08, 0.6, 0.08), "wood_dark", tint=wood_tint(r, 0.72), grain=True, ground=1.0)
    ore_heap(m, (0, 0, z0 + 0.1), 0.78, 0.4, 0.55, 60, r, "ore", (0.14, 0.27))
    m.block((0, 0, 0.5), (L, W + 0.3, 1.0))
    return m


def build_lantern_post():
    """A rough, stout post with a braced arm and a lantern on a chain (the arm points +X); stones wedged at its foot."""
    m = Mesh("SM_RD_LanternPost", seed=260)
    r = m.rng
    H = 3.6
    z = 0.0
    for k, (h, s) in enumerate(((1.3, 0.46), (1.25, 0.43), (1.05, 0.4))):          # three lengths, each a little off the last (hewn, not sawn)
        m.box((r.uniform(-0.012, 0.012), r.uniform(-0.012, 0.012), z + h * 0.5), (s, s, h + 0.01), "wood_dark", tint=wood_tint(r, 0.86, 0.05), grain=True,
              ground=0.7 if k == 0 else 1.0)
        z += h
    m.box((0, 0, H + 0.03), (0.5, 0.5, 0.08), "wood_dark", tint=wood_tint(r, 0.74), ground=1.0)
    arm_z = 3.1
    m.box((0.42, 0, arm_z), (1.75, 0.3, 0.34), "wood", tint=wood_tint(r, 0.86, 0.05), grain=True, ground=1.0)
    m.box((1.24, 0, arm_z), (0.07, 0.34, 0.38), "metal", tint=(0.6, 0.6, 0.6), ground=1.0)                 # an iron band at the end
    beam(m, (0.2, 0, arm_z - 0.95), (0.92, 0, arm_z - 0.16), 0.22, 0.22, "wood", wood_tint(r, 0.82, 0.05))
    for p in ((0.26, 0, arm_z - 0.93), (0.88, 0, arm_z - 0.2)):                                            # pegs
        m.box(p, (0.08, 0.34, 0.08), "wood_end", tint=wood_tint(r, 0.7), ground=1.0, edges=False)
    chain(m, (0.85, 0, arm_z - 0.17), 0.36)
    lantern(m, (0.85, 0, arm_z - 0.53), 1.25, 1.0)
    for a in range(4):                                          # stones wedged round the foot
        an = a * 90 + r.uniform(-20, 20)
        s = np.array([r.uniform(0.2, 0.34), r.uniform(0.16, 0.26), r.uniform(0.12, 0.22)])
        chipped(m, (math.cos(math.radians(an)) * 0.36, math.sin(math.radians(an)) * 0.36, s[2] * 0.4), s, "stone", R=rot_z(an + r.uniform(-20, 20)),
                tint=stone_tint(r, 0.9), moss=0.5, chips=1, cell=0.0625, ground=0.8)
    return m


def build_fence(v=0):
    """A bay of post-and-rail fence along +X (2.4 m): a post at its origin, two rails to where the next post stands.
    v 1: a single end post."""
    m = Mesh("SM_RD_Fence_%s" % "AB"[v], seed=270 + v)
    r = m.rng
    m.box((0, 0, 0.58), (0.34, 0.34, 1.16), "wood", tint=wood_tint(r, 0.86, 0.06), grain=True, ground=0.72)
    m.box((0, 0, 1.18), (0.26, 0.26, 0.05), "wood_end", tint=wood_tint(r, 0.8), ground=1.0)
    if v == 0:
        for z in (0.42, 0.86):
            beam(m, (0.1, r.uniform(-0.03, 0.03), z + r.uniform(-0.03, 0.03)), (2.42, r.uniform(-0.03, 0.03), z + r.uniform(-0.04, 0.04)), 0.14, 0.2,
                 "wood", wood_tint(r, 0.9, 0.07))
    return m


def build_tool(v=0):
    """v 0: a pickaxe, 1: a shovel; standing against a wall on its -Y side (leaning 12 degrees towards +Y)."""
    m = Mesh("SM_RD_Pickaxe" if v == 0 else "SM_RD_Shovel", seed=280 + v)
    r = m.rng
    Rl = rot_x(12)
    if v == 0:
        m.box(Rl @ np.array([0, 0, 0.62]), (0.07, 0.07, 1.24), "wood", R=Rl, tint=wood_tint(r, 0.9), grain=True, ground=0.8)
        for k, (x, dz, s) in enumerate(((0.0, 0.0, 0.34), (0.26, -0.035, 0.2), (-0.26, -0.035, 0.2), (0.42, -0.09, 0.14), (-0.42, -0.09, 0.14))):
            m.box(Rl @ np.array([x, 0, 1.2 + dz]), (s, 0.085, 0.1 - 0.012 * k), "metal", R=Rl, tint=(0.95, 0.95, 1.0), ground=1.0)
    else:
        m.box(Rl @ np.array([0, 0, 0.72]), (0.06, 0.06, 1.0), "wood", R=Rl, tint=wood_tint(r, 0.9), grain=True, ground=1.0)
        m.box(Rl @ np.array([0, 0, 1.25]), (0.22, 0.06, 0.06), "wood", R=Rl, tint=wood_tint(r, 0.86), grain=True, ground=1.0)
        m.box(Rl @ np.array([0, 0, 0.17]), (0.26, 0.04, 0.34), "metal", R=Rl, tint=(0.95, 0.95, 1.0), ground=0.8)
    return m


def build_portal():
    """The mine's mouth: a heavy timber frame (posts 3.3 m apart inside, 2.7 m clear), a double lintel with braces,
    two more frames down the tunnel, plank lagging, a lantern on each post, rubble on the lintel. The mouth faces -Y;
    the tunnel runs to +Y (6 m). The origin is the middle of the threshold."""
    m = Mesh("SM_RD_MinePortal", seed=300)
    r = m.rng
    half, clear = 1.65, 2.7
    for k, y in enumerate((0.0, 2.2, 4.4)):
        s = 0.44 - 0.05 * k
        dk = 0.86 - 0.14 * k
        for sx in (-1, 1):
            m.box((sx * (half + s * 0.5), y, (clear + 0.2) * 0.5), (s, s, clear + 0.2), "wood_dark", tint=wood_tint(r, dk, 0.05), grain=True, ground=0.7)
        m.box((0, y, clear + 0.25), (2 * half + 2 * s + 0.5, s + 0.06, 0.5), "wood_dark", tint=wood_tint(r, dk, 0.05), grain=True, ground=1.0)
        if k == 0:
            m.box((0, y - 0.02, clear + 0.68), (2 * half + 2 * s + 0.1, s - 0.02, 0.34), "wood", tint=wood_tint(r, 0.84, 0.05), grain=True, ground=1.0)
            for sx in (-1, 1):                                  # knee braces, iron straps, the beam ends' pegs
                beam(m, (sx * half, y - 0.02, clear - 0.75), (sx * (half - 0.8), y - 0.02, clear + 0.02), 0.24, 0.24, "wood", wood_tint(r, 0.8, 0.05))
                m.box((sx * (half + s * 0.5), y - s * 0.5 - 0.01, clear - 0.1), (s + 0.04, 0.035, 0.12), "metal", tint=(0.6, 0.6, 0.6), ground=1.0)
                m.box((sx * (half + s * 0.5), y - s * 0.5 - 0.01, 0.5), (s + 0.04, 0.035, 0.12), "metal", tint=(0.6, 0.6, 0.6), ground=1.0)
                # a lantern on a short bracket
                m.box((sx * (half + s * 0.5), y - s * 0.5 - 0.2, 2.05), (0.1, 0.42, 0.1), "wood_dark", tint=wood_tint(r, 0.7), grain=True, ground=1.0)
                chain(m, (sx * (half + s * 0.5), y - s * 0.5 - 0.34, 2.0), 0.14, 0.07)
                lantern(m, (sx * (half + s * 0.5), y - s * 0.5 - 0.34, 1.86), 0.85, 0.7)
        # lagging: planks along the tunnel's roof between this frame and the next
        if k < 2:
            for i in range(9):
                x = -half - 0.2 + (i + 0.5) * (2 * half + 0.4) / 9
                m.box((x, y + 1.1, clear + 0.03 + r.uniform(0, 0.03)), ((2 * half + 0.4) / 9 - 0.02, 2.5, 0.06), "plank", tint=wood_tint(r, 0.62 - 0.1 * k, 0.1), grain=True, ground=1.0)
            for sx in (-1, 1):                                  # and down the walls: three boards a side
                for j in range(3):
                    m.box((sx * (half + 0.07), y + 1.1, 0.45 + j * 0.85), (0.06, 2.4, 0.3), "plank", tint=wood_tint(r, 0.6 - 0.1 * k, 0.1), grain=True, ground=1.0)
    # the end of the tunnel: dark, with a glow far in (a lamp's light, no lantern mesh)
    m.box((0, 5.95, clear * 0.5), (2 * half + 0.6, 0.1, clear + 0.4), "stone_dark", tint=(0.5, 0.5, 0.5), ground=1.0)
    m.lights.append([0.0, 3.3, 1.9, 1.0])
    # broken stone heaped on the lintel, as the rock above settles
    for i in range(11):
        x = r.uniform(-half - 0.2, half + 0.2)
        s = np.array([r.uniform(0.24, 0.5), r.uniform(0.22, 0.4), r.uniform(0.16, 0.3)])
        chipped(m, (x, r.uniform(-0.08, 0.14), clear + 0.86 + s[2] * 0.45 + (0.12 if i % 3 == 0 else 0)), s, "stone", R=rot_z(r.uniform(-25, 25)),
                tint=stone_tint(r, 0.9), moss=r.uniform(0.3, 0.9), chips=2, cell=0.0625 * 2 if s.min() > 0.24 else 0.0625, ground=0.85)
    return m


def build_crane():
    """A quarry crane: a sill frame, two A-trestles with a king post, an axle, and a long boom on it (a counterweight
    box at its low end, a pulley at its high end over +X) with a slung pallet of four cut blocks. About 7 m long."""
    m = Mesh("SM_RD_Crane", seed=320)
    r = m.rng
    dk = lambda: wood_tint(r, 0.8, 0.05)
    lt = lambda: wood_tint(r, 0.9, 0.05)
    iron = (0.6, 0.6, 0.6)
    hw = 0.95                                                   # the trestles' half spacing
    for sy in (-1, 1):
        y = sy * hw
        m.box((0, y, 0.19), (4.1, 0.38, 0.38), "wood_dark", tint=dk(), grain=True, ground=0.72)                # sill
        beam(m, (-1.75, y, 0.3), (0.55, y, 3.25), 0.3, 0.34, "wood", lt())                                    # the X
        beam(m, (1.75, y, 0.3), (-0.55, y, 3.25), 0.3, 0.34, "wood", lt())
        m.box((0, y + sy * 0.01, 1.75), (0.36, 0.34, 3.3), "wood_dark", tint=dk(), grain=True, ground=1.0)     # king post
        for (x, z) in ((0, 1.78), (-1.6, 0.42), (1.6, 0.42), (0.0, 3.1)):                                      # iron plates and bolts
            m.box((x, y - sy * 0.19, z), (0.5, 0.035, 0.5), "metal", tint=iron, ground=1.0)
            for bx, bz in ((-0.16, -0.16), (0.16, -0.16), (-0.16, 0.16), (0.16, 0.16)):
                m.box((x + bx, y - sy * 0.21, z + bz), (0.07, 0.04, 0.07), "metal", tint=(0.42, 0.42, 0.42), ground=1.0)
    for x in (-1.9, 1.9):
        m.box((x, 0, 0.19), (0.34, 2 * hw + 0.7, 0.34), "wood_dark", tint=dk(), grain=True, ground=0.72)       # cross sills
    m.box((0, 0, 3.32), (0.4, 2 * hw + 0.8, 0.4), "wood_dark", tint=dk(), grain=True, ground=1.0)             # the axle beam
    for sy in (-1, 1):
        m.box((0, sy * (hw + 0.42), 3.32), (0.5, 0.06, 0.5), "metal", tint=iron, ground=1.0)
    # the boom
    ang = 16.0
    ca, sa = math.cos(math.radians(ang)), math.sin(math.radians(ang))
    piv = np.array([0.0, 0.0, 3.74])
    a, b = piv + np.array([-2.5 * ca, 0, -2.5 * sa]), piv + np.array([4.3 * ca, 0, 4.3 * sa])
    beam(m, a, b, 0.42, 0.46, "wood", lt())
    Rb = rot_y(-ang)
    for d in (-2.2, -1.2, 0.0, 1.4, 2.9, 4.1):                                                               # iron bands along it
        m.box(piv + np.array([d * ca, 0, d * sa]), (0.1, 0.47, 0.51), "metal", R=Rb, tint=iron, ground=1.0)
    cw = a + np.array([0.15 * ca, 0, 0.15 * sa])
    m.box(cw, (0.95, 0.9, 0.85), "wood_dark", R=Rb, tint=dk(), grain=True, ground=1.0)                         # the counterweight box
    for sy in (-1, 1):
        m.box(cw + np.array([0, sy * 0.46, 0]), (0.99, 0.04, 0.2), "metal", R=Rb, tint=iron, ground=1.0)
        for bx in (-0.32, 0.32):
            m.box(cw + Rb @ np.array([bx, sy * 0.48, 0.0]), (0.08, 0.04, 0.08), "metal", R=Rb, tint=(0.42, 0.42, 0.42), ground=1.0)
    m.box(cw + Rb @ np.array([0, 0, 0.47]), (0.99, 0.94, 0.07), "metal", R=Rb, tint=iron, ground=1.0)
    tip = b + np.array([-0.25 * ca, 0, -0.25 * sa])
    pc = tip + np.array([0.0, 0, -0.52])
    for sy in (-1, 1):                                                                                        # the pulley's cheeks
        m.box(tip + np.array([0, sy * 0.19, -0.3]), (0.3, 0.07, 0.75), "wood_dark", tint=dk(), grain=True, ground=1.0)
    wheel(m, pc, 0.44, 0.16, "y", "wood", lt())
    # the rope: from a winch drum on the trestle up to the pulley, and down to the load
    drum = np.array([-0.2, 0.0, 1.25])
    m.box(drum, (0.34, 2 * hw - 0.3, 0.34), "wood", R=rot_y(45), tint=lt(), grain=True, ground=1.0)
    m.box(drum, (0.34, 2 * hw - 0.3, 0.34), "wood", tint=lt(), grain=True, ground=1.0)
    m.box(drum, (0.4, 0.5, 0.4), "rope", R=rot_y(45), ground=1.0, edges=False)
    m.box(drum, (0.4, 0.5, 0.4), "rope", ground=1.0, edges=False)
    beam(m, drum + (0.1, 0, 0.2), pc + np.array([-0.3, 0, 0.3]), 0.05, 0.05, "rope", edges=False)
    hook = pc + np.array([0.4, 0, -1.55])                       # (the rope leaves the wheel inside its rim: no gap)
    m.box((hook[0], 0, (pc[2] + hook[2]) * 0.5), (0.05, 0.05, pc[2] - hook[2]), "rope", ground=1.0, edges=False)
    m.box(hook, (0.16, 0.16, 0.2), "metal", tint=iron, ground=1.0)
    # the slung load: a board, 2 x 2 cut blocks, four sling ropes
    load_z = hook[2] - 1.1
    bw = 0.56
    m.box((hook[0], 0, load_z - 0.04), (2 * bw + 0.18, 2 * bw + 0.18, 0.08), "wood", tint=lt(), grain=True, ground=0.8)
    for i in (-1, 1):
        for j in (-1, 1):
            chipped(m, (hook[0] + i * bw * 0.5, j * bw * 0.5, load_z + bw * 0.5 - 0.01), (bw - 0.03, bw - 0.03, bw - 0.03), "stone", tint=stone_tint(r, 0.96, 0.04),
                    chips=int(r.integers(0, 3)), cell=0.0625 * 2, ground=0.92)
            beam(m, hook + np.array([0, 0, -0.08]), (hook[0] + i * (bw + 0.06), j * (bw + 0.06), load_z + bw - 0.02), 0.04, 0.04, "rope", edges=False)
            m.box((hook[0] + i * (bw + 0.06), j * (bw + 0.06), load_z + bw * 0.5 - 0.03), (0.04, 0.04, bw + 0.02), "rope", ground=1.0, edges=False)
    m.block((0, 0, 1.6), (4.1, 2 * hw + 0.7, 3.2))
    return m


def roof_slope(m, r, x0, x1, y_eave, y_ridge, z_eave, z_ridge, slot="tile", moss=0.5):
    """One roof slope from the eave (y_eave, z_eave) up to the ridge, x0..x1 along it: courses of tiles, each a strip of
    slabs lying on the slope and lapping the one below, their lengths uneven, a few slipped or lifted."""
    dy, dz = y_ridge - y_eave, z_ridge - z_eave
    L = math.hypot(dy, dz)
    pitch = math.degrees(math.atan2(dz, abs(dy)))
    sgn = 1.0 if dy > 0 else -1.0
    R = rot_x(pitch * sgn)
    course = 0.25
    n = int(math.ceil(L / course))
    for k in range(n):
        t = (k + 0.5) / n
        yc, zc = y_eave + dy * t, z_eave + dz * t
        lift = 0.035 * (k % 2) + 0.05
        x = x0
        while x < x1 - 1e-6:
            w = min(x1 - x, r.choice([0.5, 0.75, 1.0, 1.25]))
            mo = moss * float(np.clip(r.uniform(-0.4, 1.3) * (0.5 + 0.9 * (1.0 - t)), 0, 1))
            tint = np.array([1.0, 1.0, 1.0]) * r.uniform(0.84, 1.0)
            slip = r.uniform(-0.03, 0.03) if r.random() < 0.85 else r.uniform(-0.08, 0.02)
            n_up = np.array([0.0, -sgn * math.sin(math.radians(pitch)), math.cos(math.radians(pitch))])
            c = np.array([x + w * 0.5, yc, zc]) + n_up * lift + np.array([0, sgn * slip * math.cos(math.radians(pitch)), slip * math.sin(math.radians(pitch))])
            m.box(c, (w - 0.012, L / n + 0.11, 0.075), slot, R=R, tint=tint, moss=mo, ground=1.0, uvoff=(int(r.integers(0, 16)) * 8 * T, int(r.integers(0, 16)) * 8 * T))
            x += w


def build_shed():
    """The quarrymen's shed: 3.6 m wide (X), 5.6 m deep (Y), its gable and open front on -Y. A stone footing of uneven
    blocks, a heavy frame, upright board walls, a steep roof of layered clay tiles with moss, barge boards, a lit
    bench and shelves inside, a coil of rope, a lantern under the lintel."""
    m = Mesh("SM_RD_Shed", seed=340)
    r = m.rng
    W, D = 3.6, 5.6
    hx, hy = W * 0.5, D * 0.5
    wall_h, foot = 2.4, 0.45
    dk = lambda b=0.8: wood_tint(r, b, 0.05)
    # the footing: uneven blocks round three sides and under the front posts
    def footing(x0, y0, x1, y1):
        L = math.hypot(x1 - x0, y1 - y0)
        d = 0.0
        while d < L - 0.05:
            w = min(L - d, r.choice([0.5, 0.62, 0.75, 0.9]))
            t = (d + w * 0.5) / L
            h = foot + r.uniform(-0.06, 0.08)
            yaw = math.degrees(math.atan2(y1 - y0, x1 - x0))
            chipped(m, (x0 + (x1 - x0) * t, y0 + (y1 - y0) * t, h * 0.5), (w - 0.02, 0.5 + r.uniform(-0.03, 0.06), h), "stone", R=rot_z(yaw),
                    tint=stone_tint(r, 0.9, 0.06), moss=r.uniform(0.2, 0.8), chips=int(r.integers(1, 3)), cell=0.0625 * 2, ground=0.78)
            d += w
    footing(-hx, -hy + 0.2, -hx, hy)
    footing(hx, -hy + 0.2, hx, hy)
    footing(-hx, hy, hx, hy)
    for sx in (-1, 1):
        chipped(m, (sx * hx, -hy, 0.3), (0.72, 0.72, 0.6), "stone", tint=stone_tint(r, 0.92), moss=0.5, chips=2, cell=0.0625 * 2, ground=0.78)
    # the frame: corner posts, mid posts, wall plates, tie beams
    for (x, y) in ((-hx, -hy), (hx, -hy), (-hx, hy), (hx, hy), (-hx, 0.0), (hx, 0.0)):
        m.box((x, y, (wall_h + foot) * 0.5 + 0.1), (0.36, 0.36, wall_h - foot + 0.4), "wood_dark", tint=dk(), grain=True, ground=0.85)
    for sx in (-1, 1):
        m.box((sx * hx, 0, wall_h + 0.17), (0.34, D + 0.9, 0.34), "wood_dark", tint=dk(), grain=True, ground=1.0)
        m.box((sx * hx, 0, foot + 0.12), (0.3, D, 0.24), "wood_dark", tint=dk(0.72), grain=True, ground=1.0)
    for y in (-hy, 0.0, hy):
        m.box((0, y, wall_h + 0.2), (W + 0.5, 0.34, 0.4), "wood_dark", tint=dk(), grain=True, ground=1.0)
    for sx in (-1, 1):                                          # the front's knee braces
        beam(m, (sx * (hx - 0.05), -hy - 0.02, wall_h - 0.95), (sx * (hx - 1.0), -hy - 0.02, wall_h + 0.02), 0.22, 0.22, "wood", wood_tint(r, 0.86))
    # the walls: upright boards of uneven widths, some standing proud, on both sides and the back
    def boards(x0, y0, x1, y1, out):
        L = math.hypot(x1 - x0, y1 - y0)
        yaw = math.degrees(math.atan2(y1 - y0, x1 - x0))
        d = 0.0
        while d < L - 0.02:
            w = min(L - d, r.choice([0.25, 0.31, 0.375]))
            t = (d + w * 0.5) / L
            p = r.choice([0.0, 0.0, 0.03, 0.05])
            m.box((x0 + (x1 - x0) * t + out[0] * p, y0 + (y1 - y0) * t + out[1] * p, (foot + wall_h) * 0.5 + 0.05), (w - 0.014, 0.07, wall_h - foot + 0.1), "wood",
                  R=rot_z(yaw), tint=wood_tint(r, 0.86, 0.12), grain=True, ground=0.9)
            d += w
    boards(-hx - 0.06, -hy + 0.2, -hx - 0.06, hy - 0.2, (-1, 0))
    boards(hx + 0.06, -hy + 0.2, hx + 0.06, hy - 0.2, (1, 0))
    boards(-hx + 0.2, hy + 0.06, hx - 0.2, hy + 0.06, (0, 1))
    # the roof: ridge along Y; rafters, barge boards at both gables, tiles in courses
    ridge_z = wall_h + 0.35 + 1.7
    eave_x, eave_z = hx + 0.55, wall_h + 0.22
    for y in np.linspace(-hy - 0.42, hy + 0.42, 7):
        for sx in (-1, 1):
            beam(m, (sx * eave_x, y, eave_z), (0, y, ridge_z - 0.05), 0.16 if abs(y) < hy + 0.4 else 0.2, 0.22 if abs(y) < hy + 0.4 else 0.34, "wood_dark",
                 dk(0.78 if abs(y) < hy + 0.4 else 0.86))
    m.box((0, 0, ridge_z - 0.12), (0.24, D + 1.1, 0.3), "wood_dark", tint=dk(), grain=True, ground=1.0)
    for sx in (-1, 1):
        # (a slope runs in X here: build it as a Y-slope and turn it a quarter)
        sub = Mesh("slope", seed=341 + sx)
        roof_slope(sub, sub.rng, -hy - 0.55, hy + 0.55, -(eave_x + 0.12), 0.0, eave_z + 0.06, ridge_z + 0.1)
        m.add(sub, yaw=90.0 if sx > 0 else -90.0)
    for y in np.arange(-hy - 0.5, hy + 0.55, 0.5):                                                           # ridge tiles
        m.box((0, y + 0.25, ridge_z + 0.24), (0.42, 0.47, 0.13), "tile", tint=np.ones(3) * r.uniform(0.8, 0.95), moss=r.uniform(0.2, 1.0), ground=1.0)
    # the gables: boards stepping up under the rafters (the front one over the open doorway, the back one whole)
    for y, full in ((-hy - 0.02, False), (hy + 0.02, True)):
        x = -hx + 0.1
        while x < hx - 0.1:
            w = min(hx - 0.1 - x, 0.31)
            top = eave_z + (ridge_z - 0.3 - eave_z) * (1.0 - abs(x + w * 0.5) / eave_x)
            z0 = wall_h + 0.4
            if top > z0 + 0.1:
                m.box((x + w * 0.5, y, (z0 + top) * 0.5), (w - 0.014, 0.07, top - z0), "wood", tint=wood_tint(r, 0.84, 0.12), grain=True, ground=1.0)
            x += w
    # inside: a floor of planks, a bench along the back with shelves over it, sacks and boxes, a hanging lantern
    for i in range(12):
        m.box((-hx + 0.25 + (i + 0.5) * (W - 0.5) / 12, 0.1, 0.05), ((W - 0.5) / 12 - 0.012, D - 0.5, 0.06), "plank", tint=wood_tint(r, 0.7, 0.1), grain=True, ground=1.0)
    m.box((0, hy - 0.5, 0.95), (W - 0.8, 0.7, 0.09), "wood", tint=wood_tint(r, 0.9), grain=True, ground=1.0)
    for x in (-hx + 0.55, 0.0, hx - 0.55):
        m.box((x, hy - 0.5, 0.5), (0.12, 0.6, 0.9), "wood_dark", tint=dk(), grain=True, ground=0.8)
    for z in (1.6, 2.15):
        m.box((0, hy - 0.2, z), (W - 0.9, 0.44, 0.06), "wood", tint=wood_tint(r, 0.88), grain=True, ground=1.0)      # (back to the boards)
        x = -hx + 0.7
        while x < hx - 0.7:                                     # things on the shelves
            w = r.uniform(0.16, 0.34)
            h = r.uniform(0.12, 0.3)
            m.box((x + w * 0.5, hy - 0.28, z + 0.03 + h * 0.5), (w, 0.22, h), r.choice(["wood", "stone", "metal", "rope"]), tint=np.ones(3) * r.uniform(0.6, 1.0), ground=1.0)
            x += w + r.uniform(0.05, 0.3)
    for x, w in ((-0.8, 0.5), (0.2, 0.42), (0.9, 0.36)):        # on the bench
        h = r.uniform(0.18, 0.36)
        m.box((x, hy - 0.5, 1.0 + h * 0.5), (w, 0.36, h), r.choice(["wood", "wood_dark"]), tint=wood_tint(r, 0.85), grain=True, ground=1.0)
    chain(m, (0.5, -hy, wall_h + 0.0), 0.3)                    # (from the front tie beam's underside)
    lantern(m, (0.5, -hy, wall_h - 0.3), 1.0, 1.0)
    m.lights.append([-0.3, 0.8, 1.9, 1.0])
    # outside: a coil of rope on the front post, a lantern at the door
    for k in range(5):
        m.box((hx, -hy - 0.2, 1.75 - 0.03 * k), (0.34 + 0.05 * (k % 2), 0.07, 0.44 - 0.05 * k), "rope", ground=1.0, edges=False, R=rot_y(8 * (k - 2)))
    m.block((0, 0, 1.5), (W + 0.3, D + 0.3, 3.0))
    return m


# ------------------------------------------------------------------------------------------------ trees and bushes
def leaf_cluster(m, c, radii, rng, cell=0.375, tint=(1, 1, 1), erode=0.34, slot="leaves"):
    """An uneven heap of leaf cubes: an ellipsoid on a `cell` grid with noise eaten into it; darker below and inside."""
    radii = np.asarray(radii, np.float64)
    n = np.ceil(radii * 2 / cell).astype(int) + 2
    idx = np.indices(tuple(n)).reshape(3, -1).T
    p = (idx + 0.5) * cell - n * cell * 0.5
    d = np.sqrt(((p / radii) ** 2).sum(axis=1))
    seed = int(rng.integers(0, 1 << 30))
    nz = K.value_noise(p[:, 0] + p[:, 2] * 0.7, p[:, 1] - p[:, 2] * 0.5, 1.6, seed, 2)
    nz2 = K.hash2(idx[:, 0] * 7 + idx[:, 2] * 13, idx[:, 1] * 11 + idx[:, 2] * 5, seed)
    flat = np.where(p[:, 2] < 0, 1.0 + 0.5 * (-p[:, 2] / radii[2]), 1.0)                 # flatter below
    occ = (d * flat + (nz - 0.5) * 2.0 * erode + (nz2 - 0.5) * 0.22) < 1.0
    occ = occ.reshape(tuple(n))
    tint = np.asarray(tint, np.float64)
    zr = radii[2]

    def shade(pc, nrm):
        h = np.clip((pc[2] + zr) / (2 * zr), 0, 1)
        f = 0.62 + 0.38 * h
        if nrm[2] < -0.5:
            f *= 0.62
        elif nrm[2] > 0.5:
            f *= 1.1
        j = K.hash2(int(pc[0] * 8), int(pc[1] * 8 + pc[2] * 31), seed)
        return min(1.0, f * (0.93 + 0.14 * j))

    m.lump(occ, (cell, cell, cell), -n * cell * 0.5, slot, pos=c, tint=tint, shade=shade, edges=False)


def build_oak(v=0, parts=("trunk", "leaves")):
    """A broad oak: a stout trunk that leans and forks, boughs that fork again, an asymmetric crown of leaf heaps (one
    side heavier, a low bough, gaps between the heaps). v: 0, 1, 2. About 11 m tall, the crown 11 to 13 m across."""
    name = "SM_RD_Oak_%s" % "ABC"[v]
    m = Mesh(name + ("_Trunk" if parts == ("trunk",) else "_Leaves" if parts == ("leaves",) else ""), seed=400 + v)
    r = np.random.default_rng(400 + v)
    bark = lambda b=0.9: np.array([1, 1, 1]) * b * r.uniform(0.9, 1.0)
    trunk, leaves = "trunk" in parts, "leaves" in parts
    lean = np.array([r.uniform(-0.14, 0.14), r.uniform(-0.14, 0.14), 1.0])
    fork_h = (3.6, 4.2, 3.2)[v]
    girth = (0.95, 0.85, 1.05)[v]
    p = np.zeros(3)
    segs = 4
    ends = []
    for k in range(segs):                                       # the trunk: lengths that taper and wander
        h = fork_h / segs
        q = p + lean / lean[2] * h + np.array([r.uniform(-0.06, 0.06), r.uniform(-0.06, 0.06), 0])
        s = girth * (1.0 - 0.09 * k)
        if trunk:
            beam(m, p - (0, 0, 0.05), q + (0, 0, 0.05), s, s, "bark", bark(), up=(0, 1, 0), ground=0.75 if k == 0 else 1.0)
        p = q
    if trunk:
        for a in range(5):                                      # root flares
            an = a * 72 + r.uniform(-18, 18)
            d = np.array([math.cos(math.radians(an)), math.sin(math.radians(an)), 0])
            beam(m, d * (girth * 0.3) + (0, 0, 0.75), d * (girth * 0.5 + r.uniform(0.35, 0.7)) + (0, 0, -0.08), 0.34, 0.4, "bark", bark(0.84), ground=0.8)
        m.block((0, 0, 1.5), (girth * 0.9, girth * 0.9, 3.0))
    nb = (4, 3, 4)[v]
    base = r.uniform(0, 360)
    heavy = r.uniform(0, 360)                                   # the side the crown leans to
    for b in range(nb):
        an = base + b * 360.0 / nb + r.uniform(-25, 25)
        w = 1.0 + 0.45 * math.cos(math.radians(an - heavy))    # longer boughs on the heavy side
        up = r.uniform(32, 58) if b > 0 else r.uniform(12, 24)  # (one low, nearly level bough)
        L = r.uniform(2.6, 3.6) * w
        d = np.array([math.cos(math.radians(an)) * math.cos(math.radians(up)), math.sin(math.radians(an)) * math.cos(math.radians(up)), math.sin(math.radians(up))])
        q = p + d * L
        if trunk:
            beam(m, p - d * 0.2, q, girth * 0.5, girth * 0.5, "bark", bark(0.92))
        for f in range(2):                                      # each forks in two
            an2 = an + (-1 if f == 0 else 1) * r.uniform(22, 48)
            up2 = min(75, up + r.uniform(8, 30))
            L2 = r.uniform(1.6, 2.6) * w
            d2 = np.array([math.cos(math.radians(an2)) * math.cos(math.radians(up2)), math.sin(math.radians(an2)) * math.cos(math.radians(up2)), math.sin(math.radians(up2))])
            e = q + d2 * L2
            if trunk:
                beam(m, q - d2 * 0.12, e, girth * 0.3, girth * 0.3, "bark", bark(0.95))
            ends.append((e, w))
        ends.append((q + np.array([0, 0, 0.6]), w))
    ends.append((p + np.array([0, 0, 2.6]), 1.2))               # the crown's top
    if leaves:
        for i, (e, w) in enumerate(ends):
            if r.random() < 0.12 and i < len(ends) - 1:
                continue                                        # a gap
            rad = np.array([r.uniform(1.7, 2.6), r.uniform(1.7, 2.6), r.uniform(1.1, 1.6)]) * (0.85 + 0.25 * w)
            g = r.uniform(0.84, 1.0)
            tint = np.array([g * r.uniform(0.92, 1.0), g, g * r.uniform(0.82, 0.98)])
            leaf_cluster(m, e + np.array([r.uniform(-0.4, 0.4), r.uniform(-0.4, 0.4), r.uniform(0.0, 0.5)]), rad, r, tint=tint)
    return m


def build_bush(v=0):
    m = Mesh("SM_RD_Bush_%s" % "AB"[v], seed=430 + v)
    r = np.random.default_rng(430 + v)
    for k in range(2 + v):
        leaf_cluster(m, (r.uniform(-0.4, 0.4) * k, r.uniform(-0.4, 0.4) * k, 0.45 + 0.1 * k), (r.uniform(0.6, 0.95), r.uniform(0.6, 0.95), r.uniform(0.45, 0.65)), r,
                     cell=0.25, tint=np.array([0.95, 1.0, 0.9]) * r.uniform(0.85, 1.0), erode=0.3)
    # (the style guide's rule for shrubs, 10 Dec 2026: "darker green tufts in the turf, never black dots, with a softened
    # tapered foot and no shadow": a low wide skirt of leaves round the foot, eaten ragged, a little nearer the turf's
    # own green, so the shrub grows out of the grass instead of standing on it as a block)
    leaf_cluster(m, (0.0, 0.0, 0.06), (1.0 + 0.1 * v, 1.0 + 0.1 * v, 0.2), r, cell=0.25, tint=np.array([0.98, 1.0, 0.86]) * 0.97, erode=0.5)
    return m


# ------------------------------------------------------------------------------------------------ plants: pixel cards
def cross(m, cell, n=2, w=1.0, h=1.0, tint=(1, 1, 1), yaw=0.0, pos=(0, 0, 0), lean=0.0, sway=1.0):
    """n upright cards crossed through one root."""
    pos = np.asarray(pos, np.float64)
    for k in range(n):
        a = math.radians(yaw + k * 180.0 / n)
        right = np.array([math.cos(a), math.sin(a), 0]) * w
        up = np.array([-math.sin(a) * lean, math.cos(a) * lean, 1.0]) * h
        m.card("plants", pos, right, up, cell, tint, sway)


def build_grass(v=0):
    m = Mesh("SM_RD_Grass_%s" % "ABC"[v], seed=500 + v)
    r = m.rng
    for k in range((3, 4, 2)[v]):
        g = r.uniform(0.82, 1.0)
        cross(m, ((0, 0), (1, 0), (2, 0))[(v + k) % 3], 2, r.uniform(0.75, 1.0), r.uniform(0.7, 1.0), (g * r.uniform(0.9, 1.0), g, g * 0.9), r.uniform(0, 180),
              (r.uniform(-0.2, 0.2) * (k > 0), r.uniform(-0.2, 0.2) * (k > 0), -0.02), sway=0.6)
    return m


def build_tallgrass(v=0):
    m = Mesh("SM_RD_TallGrass_%s" % "AB"[v], seed=510 + v)
    r = m.rng
    for k in range(3):
        g = r.uniform(0.85, 1.0)
        cross(m, ((3, 0), (0, 1))[(v + k) % 2], 2, r.uniform(0.8, 1.0), r.uniform(0.8, 1.05), (g, g, g * 0.92), r.uniform(0, 180),
              (r.uniform(-0.18, 0.18) * (k > 0), r.uniform(-0.18, 0.18) * (k > 0), -0.02), sway=1.0)
    return m


def build_fern(v=0):
    """A rosette of fronds: each a card leaning out from the root, the outer ones lower."""
    m = Mesh("SM_RD_Fern_%s" % "AB"[v], seed=520 + v)
    r = m.rng
    n = (9, 7)[v]
    for k in range(n):
        a = math.radians(k * 360.0 / n + r.uniform(-14, 14))
        out = r.uniform(42, 68) if k % 2 == 0 else r.uniform(22, 40)
        L = r.uniform(0.85, 1.15) * (1.0 if v == 0 else 0.8)
        d = np.array([math.cos(a), math.sin(a), 0])
        up = (d * math.sin(math.radians(out)) + np.array([0, 0, math.cos(math.radians(out))])) * L
        right = np.array([-math.sin(a), math.cos(a), 0]) * L
        g = r.uniform(0.8, 1.0)
        m.card("plants", d * 0.04, right, up, (1, 1) if k % 3 else (2, 1), (g * 0.95, g, g * 0.88), 0.5)
    return m


# Flowers are real little voxel models, not cards (the owner, 7 Dec 2026: "too two-dimensional"): stems are columns with
# thickness, leaves small blades, heads clusters; detail voxels of 3 to 11 cm; they look right from every side and cast
# their own small shadows. Slot `paint` (a plain face: the colour is the tint). No under faces (never seen).
GREENS = ("#5f9a2c", "#76b236", "#8cc63e", "#4c8424")


def _stem(m, r, base, h, lean=(0.0, 0.0), t=0.04, col=None):
    """A stem from base, h high, its top leaning by `lean` metres: one column. -> its top."""
    base = np.asarray(base, np.float64)
    top = base + np.array([lean[0], lean[1], h])
    beam(m, base, top, t, t, "paint", K.hexc(col or GREENS[int(r.integers(0, 2))]) * r.uniform(0.85, 1.0), up=(0, 1, 0), edges=False, skip=("-x",))
    return top


def _leaf(m, r, base, yaw, L=0.2, w=0.06, rise=50.0):
    """A blade from the foot of a stem, out and up."""
    a = math.radians(yaw)
    d = np.array([math.cos(a) * math.cos(math.radians(rise)), math.sin(a) * math.cos(math.radians(rise)), math.sin(math.radians(rise))])
    base = np.asarray(base, np.float64)
    beam(m, base, base + d * L, w, 0.03, "paint", K.hexc(GREENS[int(r.integers(0, 3))]) * r.uniform(0.85, 1.0), edges=False, skip=("-x",))


def _poppy(m, r, base):
    """A poppy: a thin stem, a cup of four red petals round a dark heart, a blade or two at the foot."""
    h = r.uniform(0.38, 0.62)
    top = _stem(m, r, base, h, (r.uniform(-0.05, 0.05), r.uniform(-0.05, 0.05)), 0.035)
    red = K.hexc(("#d83a22", "#ee5030", "#c9301c")[int(r.integers(0, 3))])
    yaw0 = r.uniform(0, 90)
    for k in range(4):                                         # the petals lean out: a cup
        Rk = rot_z(yaw0 + 90 * k) @ rot_y(-24)
        c = top + Rk @ np.array([0.055, 0.0, 0.035])
        m.box(c, (0.035, 0.115, 0.1), "paint", R=Rk, tint=red * r.uniform(0.88, 1.0), ground=1.0, edges=False)
    m.box(top + (0, 0, 0.0), (0.085, 0.085, 0.03), "paint", R=rot_z(yaw0), tint=red * 0.8, ground=1.0, edges=False, skip=("-z",))
    m.box(top + (0, 0, 0.035), (0.05, 0.05, 0.045), "paint", R=rot_z(yaw0), tint=K.hexc("#2a1c18"), ground=1.0, edges=False, skip=("-z",))
    _leaf(m, r, np.asarray(base) + (0, 0, 0.02), r.uniform(0, 360), r.uniform(0.14, 0.22))


def _bluebell(m, r, base):
    """A bluebell: a stem that arches over, bells hanging down the side it leans to, blades at the foot."""
    az = r.uniform(0, 2 * math.pi)
    d = np.array([math.cos(az), math.sin(az)])
    h1 = r.uniform(0.2, 0.3)
    p1 = _stem(m, r, base, h1, d * 0.02, 0.035)
    p2 = _stem(m, r, p1, r.uniform(0.12, 0.18), d * 0.09, 0.035)
    p3 = _stem(m, r, p2, 0.05, d * 0.1, 0.03)
    blue = [K.hexc(c) for c in ("#4a5fd0", "#6278e8", "#3848b0", "#7f92f0")]
    for k, (pt, drop) in enumerate(((p3, 0.07), (p2 + (p3 - p2) * 0.3, 0.085), (p2 - (p2 - p1) * 0.25, 0.07), (p1 + (p2 - p1) * 0.3, 0.06))[:int(r.integers(3, 5))]):
        c = np.array([pt[0] + d[0] * 0.035, pt[1] + d[1] * 0.035, pt[2] - drop])
        # (a bell: one voxel, wider than deep, its lower corners lighter: the flared lip without a second box)
        m.box(c, (0.075, 0.075, 0.085), "paint", R=rot_z(math.degrees(az)), tint=blue[int(r.integers(0, 4))] * r.uniform(0.9, 1.0), ground=1.25, edges=False)
    for k in range(2):
        _leaf(m, r, np.asarray(base) + (0, 0, 0.01), math.degrees(az) + 120 + k * 120 + r.uniform(-30, 30), r.uniform(0.16, 0.26), 0.05, r.uniform(55, 72))


def _white(m, r, base):
    """A white flower spike: an upright stem set with small white blossoms round it, smaller towards the tip."""
    h = r.uniform(0.42, 0.72)
    top = _stem(m, r, base, h, (r.uniform(-0.03, 0.03), r.uniform(-0.03, 0.03)), 0.035)
    base = np.asarray(base, np.float64)
    white = [K.hexc(c) for c in ("#f6f2e4", "#e8e2ce", "#fffdf2")]
    n = int(r.integers(4, 7))
    a0 = r.uniform(0, 360)
    for k in range(n):
        t = 0.42 + 0.56 * k / (n - 1)
        s = 0.075 * (1.0 - 0.45 * k / (n - 1))
        a = math.radians(a0 + k * 137.5)
        c = base + (top - base) * t + np.array([math.cos(a), math.sin(a), 0]) * (0.02 + s * 0.5)
        m.box(c, (s, s, s * 0.9), "paint", R=rot_z(math.degrees(a)), tint=white[int(r.integers(0, 3))], ground=1.0, edges=False)
    m.box(top + (0, 0, 0.02), (0.045, 0.045, 0.05), "paint", tint=K.hexc("#e9d98c"), ground=1.0, edges=False, skip=("-z",))
    _leaf(m, r, base + (0, 0, 0.02), r.uniform(0, 360), r.uniform(0.16, 0.24), 0.06, 40.0)
    _leaf(m, r, base + (0, 0, 0.02), r.uniform(0, 360), r.uniform(0.12, 0.2), 0.06, 55.0)


def build_flower(kind, v=0):
    """A clump: v 0 two flowers, v 1 three, within a hand of each other."""
    m = Mesh("SM_RD_%s_%s" % (kind, "AB"[v]), seed=540 + v + len(kind))
    r = m.rng
    one = dict(Bluebell=_bluebell, Poppy=_poppy, WhiteFlower=_white)[kind]
    n = 2 + v
    for k in range(n):
        a = k * 2 * math.pi / n + r.uniform(-0.5, 0.5)
        d = r.uniform(0.06, 0.2) if n > 1 else 0.0
        one(m, r, (math.cos(a) * d, math.sin(a) * d, -0.02))
    return m


def build_weed():
    m = Mesh("SM_RD_Weed", seed=560)
    cross(m, (3, 3), 2, 1.0, 1.0, (1, 1, 1), 20.0, (0, 0, -0.02), sway=0.2)
    return m


def build_vine(v=0):
    """A curtain of vine hanging from a ledge: a card 1 m wide and long, its top at the origin, hanging on the -Y side."""
    m = Mesh("SM_RD_Vine_%s" % "AB"[v], seed=570 + v)
    L = (1.0, 0.7)[v]
    P = np.array([[-0.5, -0.03, -L], [0.5, -0.03, -L], [0.5, -0.03, 0.0], [-0.5, -0.03, 0.0]])
    k = 0.25
    u0, v0 = 2 * k, 1.0 - 4 * k
    uv = np.array([[u0, v0 + (1 - L) * k], [u0 + k, v0 + (1 - L) * k], [u0 + k, v0 + k], [u0, v0 + k]])
    col = np.zeros((4, 4))
    col[:, :3] = 1.0
    col[:2, 3] = 0.3
    m.quad("plants", P, uv, None, (1000.0, 1000.0), col, np.array([0.0, -0.5, 0.86]))
    return m


def build_cloud(v=0):
    """A sky card: 2 x 1 m on the XZ plane facing -Y, one of the four clouds of T_RD_cloud (scaled up in the level)."""
    m = Mesh("SM_RD_Cloud_%s" % "ABCD"[v], seed=600 + v)
    u0, v0 = (v % 2) * 0.5, 0.5 - (v // 2) * 0.5
    P = np.array([[-1, 0, 0], [1, 0, 0], [1, 0, 1], [-1, 0, 1]], np.float64)
    uv = np.array([[u0, v0], [u0 + 0.5, v0], [u0 + 0.5, v0 + 0.5], [u0, v0 + 0.5]])
    m.quad("cloud", P, uv, None, (1000.0, 1000.0), (1, 1, 1, 1), np.array([0.0, -1.0, 0.0]))
    return m


KINDS = {}
for _v in range(4):
    KINDS["SM_RD_Pebble_%s" % "ABCD"[_v]] = (lambda v=_v: build_pebble(v), "none")
    KINDS["SM_RD_CutBlock_%s" % "ABCD"[_v]] = (lambda v=_v: build_cutblock(v), "none")
    KINDS["SM_RD_Cloud_%s" % "ABCD"[_v]] = (lambda v=_v: build_cloud(v), "none")
for _v in range(3):
    KINDS["SM_RD_Cobble_%s" % "ABC"[_v]] = (lambda v=_v: build_cobble(v), "none")
    KINDS["SM_RD_Pallet_%s" % "ABC"[_v]] = (lambda v=_v: build_pallet(v), "boxes")
    KINDS["SM_RD_Grass_%s" % "ABC"[_v]] = (lambda v=_v: build_grass(v), "none")
    KINDS["SM_RD_Oak_%s_Trunk" % "ABC"[_v]] = (lambda v=_v: build_oak(v, ("trunk",)), "boxes")
    KINDS["SM_RD_Oak_%s_Leaves" % "ABC"[_v]] = (lambda v=_v: build_oak(v, ("leaves",)), "none")
for _v in range(5):
    KINDS["SM_RD_Rubble_%s" % "ABCDE"[_v]] = (lambda v=_v: build_rubble(v), "none")
for _v in range(2):
    KINDS["SM_RD_Crate_%s" % "AB"[_v]] = (lambda v=_v: build_crate(v), "boxes")
    KINDS["SM_RD_Fence_%s" % "AB"[_v]] = (lambda v=_v: build_fence(v), "none")
    KINDS["SM_RD_Bush_%s" % "AB"[_v]] = (lambda v=_v: build_bush(v), "none")
    KINDS["SM_RD_TallGrass_%s" % "AB"[_v]] = (lambda v=_v: build_tallgrass(v), "none")
    KINDS["SM_RD_Fern_%s" % "AB"[_v]] = (lambda v=_v: build_fern(v), "none")
    KINDS["SM_RD_Vine_%s" % "AB"[_v]] = (lambda v=_v: build_vine(v), "none")
    for _k in ("Bluebell", "Poppy", "WhiteFlower"):
        KINDS["SM_RD_%s_%s" % (_k, "AB"[_v])] = (lambda k=_k, v=_v: build_flower(k, v), "none")
KINDS.update({
    "SM_RD_Barrel": (build_barrel, "boxes"), "SM_RD_Planks": (build_planks, "boxes"), "SM_RD_Cart": (build_cart, "boxes"),
    "SM_RD_LanternPost": (build_lantern_post, "none"), "SM_RD_Pickaxe": (lambda: build_tool(0), "none"), "SM_RD_Shovel": (lambda: build_tool(1), "none"),
    "SM_RD_MinePortal": (build_portal, "complex"), "SM_RD_Crane": (build_crane, "boxes"), "SM_RD_Shed": (build_shed, "boxes"), "SM_RD_Weed": (build_weed, "none"),
})

_cache = {}


def get(name):
    """The built mesh of a kind (built once a run)."""
    if name not in _cache:
        _cache[name] = KINDS[name][0]()
        _cache[name].name = name
    return _cache[name]


def main(argv):
    names = [a for a in argv if not a.startswith("--")] or sorted(KINDS)
    total = 0
    for n in names:
        m = get(n)
        meta = m.export(collision=KINDS[n][1])
        total += meta["quads"]
        lo, hi = meta["bounds"]
        print("%-24s %6d quads  %.2f x %.2f x %.2f m  %d lamps%s" % (n, meta["quads"], hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2], len(meta["lights"]),
                                                                    "  %d blockers" % meta["blockers"] if meta.get("blockers") else ""))
    print("%d meshes, %d quads" % (len(names), total))
    if "--preview" in argv:
        import rdpreview
        rdpreview.sheet(names)


if __name__ == "__main__":
    main(sys.argv[1:])
