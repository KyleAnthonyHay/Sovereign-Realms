#!/usr/bin/env python3
"""Detailed voxel trees for the redesign's kit (rdkit meshes): the blossoms (pzassets_coast.build_blossom) and the
pines (hcassets.build_pine) brought up to the game's own broadleaf trees, SM_Tree2_A..D (owner, 11 Dec 2026: "these
tree types need more detail, like our original tree set").

What gives the reference (Tools/blender/assets/trees_tall.py) its detail, and how this does the same on rdkit:
  - leaf cubes of 25 cm (the kit's clusters were 37.5 cm), each with its own shade: how much sky it sees (tops and rims
    light and warm; pits, undersides and the gaps between tiers dark and cool) plus a jitter a cube, so the crown reads
    in light and dark clumps. The texture (T_RD_blossom, T_RD_needles) gives the pixels inside a cube.
  - a ragged surface: single-cube holes in patches, rims and corners eaten away, strays just outside, little clusters
    hanging underneath; a share of the surface cubes cut into 12.5 cm pieces with tabs ("lace"), which is what makes
    the outline broken and airy instead of a blob of square plates
  - trunks of 12.5 cm voxels: bark plates in 25 cm strips that stand in and out (ridges and fissures, turning round the
    trunk as it climbs), stepped roots, limbs that run out and then climb, every plate its own tint over the bark's
    texture, moss low on one side (the material's moss, by the vertex alpha)
Meshing: faces between two solid cells are culled; the rest are merged into rectangles of ONE colour only, so every
cube keeps its own tint (rdkit's lump() merges a whole lump into one tint). Leaves: no joint lines (the cube shows by
its shade); bark: the material's joint round each merged plate, which draws the plates' cracks.

Two meshes a tree as before (<name>_Trunk collides, <name>_Leaves does not), one origin: the trunk's foot on the ground.
"""
import math
import os
import sys

import numpy as np
from scipy import ndimage

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rdkit as K  # noqa: E402

LV = 0.25            # leaf cubes
TV = 0.125           # trunk voxels, the lace's pieces
N6 = ((1, 0, 0), (-1, 0, 0), (0, 1, 0), (0, -1, 0), (0, 0, 1), (0, 0, -1))


# ------------------------------------------------------------------------------------------------ helpers
def hash3(x, y, z, seed=0):
    """Integer lattice -> 0..1 (arrays), the same on every machine."""
    M = 0xFFFFFFFF
    h = ((np.asarray(x, np.int64) & M) * 73856093) ^ ((np.asarray(y, np.int64) & M) * 19349663) ^ ((np.asarray(z, np.int64) & M) * 83492791) \
        ^ ((int(seed) * 2654435761) & M)
    h = h & M
    h = ((h ^ (h >> 13)) * 1274126177) & M
    h = h ^ (h >> 16)
    return (h & 0xFFFFFF).astype(np.float64) / float(0xFFFFFF)


def noise3(shape, scale, seed, octaves=2):
    """Smooth 3-D value noise 0..1 over a grid (scale: a lattice cell in grid cells)."""
    idx = np.indices(shape).astype(np.float64)
    out = np.zeros(shape)
    amp, tot = 1.0, 0.0
    for o in range(octaves):
        f = idx / scale
        i0 = np.floor(f).astype(np.int64)
        t = f - i0
        t = t * t * (3 - 2 * t)
        acc = np.zeros(shape)
        for dx in (0, 1):
            for dy in (0, 1):
                for dz in (0, 1):
                    w = (t[0] if dx else 1 - t[0]) * (t[1] if dy else 1 - t[1]) * (t[2] if dz else 1 - t[2])
                    acc += w * hash3(i0[0] + dx, i0[1] + dy, i0[2] + dz, seed + o * 31)
        out += amp * acc
        tot += amp
        amp *= 0.5
        scale *= 0.5
    return out / tot


def shift(a, d, fill=0):
    """a sampled at p + d (outside the grid: fill)."""
    out = np.full_like(a, fill)
    src, dst = [slice(None)] * 3, [slice(None)] * 3
    for ax, s in enumerate(d):
        if s > 0:
            dst[ax], src[ax] = slice(0, -s), slice(s, None)
        elif s < 0:
            dst[ax], src[ax] = slice(-s, None), slice(0, s)
    out[tuple(dst)] = a[tuple(src)]
    return out


def open_faces(solid):
    n = np.zeros(solid.shape, np.int8)
    for d in N6:
        n += ~shift(solid, d, False)
    return n * solid


def dilate(solid):
    out = solid.copy()
    for d in N6:
        out |= shift(solid, d, False)
    return out


def up2(a):
    return np.repeat(np.repeat(np.repeat(a, 2, 0), 2, 1), 2, 2)


def ramp(t, stops):
    """t (array 0..1) -> RGB along colour stops (rows of 3)."""
    stops = np.asarray(stops, np.float64)
    x = np.clip(t, 0.0, 1.0) * (len(stops) - 1)
    i = np.clip(np.floor(x).astype(int), 0, len(stops) - 2)
    f = (x - i)[..., None]
    return stops[i] * (1 - f) + stops[i + 1] * f


def turn_to(d):
    """A 3x3 frame whose X is along d (its Z as near up as it can be)."""
    x = np.asarray(d, np.float64)
    x = x / np.linalg.norm(x)
    y = np.cross([0.0, 0.0, 1.0], x)
    if np.linalg.norm(y) < 1e-6:
        y = np.array([0.0, 1.0, 0.0])
    y = y / np.linalg.norm(y)
    z = np.cross(x, y)
    return np.stack([x, y, z], axis=1)


# ------------------------------------------------------------------------------------------------ a voxel grid
class Grid:
    """Cells of `cell` metres over a box of tree space: occ (bool), col (RGB tint), moss (0..1)."""

    def __init__(self, lo, hi, cell):
        self.cell = cell
        self.o = np.floor(np.asarray(lo, np.float64) / cell) * cell                      # (on the cell lattice: the texels line up)
        self.n = tuple(int(v) for v in np.ceil((np.asarray(hi, np.float64) - self.o) / cell))
        self.occ = np.zeros(self.n, bool)
        self.col = np.ones(self.n + (3,), np.float32)
        self.moss = np.zeros(self.n, np.float32)

    def centres(self):
        i = np.indices(self.n).astype(np.float64)
        return [self.o[k] + (i[k] + 0.5) * self.cell for k in range(3)]

    def index(self, p):
        return np.floor((np.asarray(p, np.float64) - self.o) / self.cell).astype(int)

    def box(self, lo, hi, col, moss=0.0):
        """Fill the cells whose centres are in [lo, hi) (metres)."""
        a = np.clip(np.ceil((np.asarray(lo) - self.o) / self.cell - 0.5).astype(int), 0, self.n)
        b = np.clip(np.ceil((np.asarray(hi) - self.o) / self.cell - 0.5).astype(int), 0, self.n)
        if np.any(b <= a):
            return
        sl = tuple(slice(a[k], b[k]) for k in range(3))
        self.occ[sl] = True
        self.col[sl] = col
        self.moss[sl] = moss


def _rects(key):
    """Greedy rectangles of equal non-zero key over a 2-D int array: [(i0, j0, i1, j1, key)], exclusive ends."""
    ni, nj = key.shape
    rows = key.tolist()
    used = [[False] * nj for _ in range(ni)]
    out = []
    for i, j in np.argwhere(key > 0).tolist():
        if used[i][j]:
            continue
        k = rows[i][j]
        r = rows[i]
        u = used[i]
        j1 = j + 1
        while j1 < nj and r[j1] == k and not u[j1]:
            j1 += 1
        i1 = i + 1
        while i1 < ni:
            r2, u2 = rows[i1], used[i1]
            if all(r2[jj] == k and not u2[jj] for jj in range(j, j1)):
                i1 += 1
            else:
                break
        for ii in range(i, i1):
            uu = used[ii]
            for jj in range(j, j1):
                uu[jj] = True
        out.append((i, j, i1, j1, k))
    return out


def mesh_grid(m, g, slot, edges=False, face=None, uvoff=None):
    """Every visible face of the grid's cells into the mesh m, merged into rectangles of one colour (and moss).
    face: {'+z': factor, '-z': ..., 'side': ...} on the tint by the face's direction."""
    face = face or {}
    occ = g.occ
    if not occ.any():
        return 0
    q = np.clip(np.round(g.col * 63.0), 0, 63).astype(np.int64)
    mq = np.clip(np.round(g.moss * 15.0), 0, 15).astype(np.int64)
    keys = 1 + q[..., 0] + 64 * q[..., 1] + 4096 * q[..., 2] + 262144 * mq
    flat = keys[occ]
    uk, ui = np.unique(flat, return_index=True)
    cols = g.col[occ][ui].astype(np.float64)
    moss = g.moss[occ][ui]
    lut = {int(k): (cols[i], float(moss[i])) for i, k in enumerate(uk.tolist())}
    off = (m.rng.integers(0, K.TEX, 2) * K.T) if uvoff is None else np.asarray(uvoff, np.float64)
    c = g.cell
    nq = 0
    for fi, (ax, sg, ua, us, va, vs) in enumerate(K.FACES):
        name = K.FACE_NAMES[fi]
        f = face.get(name, face.get("side", 1.0) if ax != 2 else 1.0)
        nrm = np.zeros(3)
        nrm[ax] = sg
        d = [0, 0, 0]
        d[ax] = sg
        exposed = occ & ~shift(occ, tuple(d), False)
        kk = np.where(exposed, keys, 0)
        others = [a for a in range(3) if a != ax]
        for layer in range(g.n[ax]):
            sl = [slice(None)] * 3
            sl[ax] = layer
            k2 = kk[tuple(sl)]
            if not k2.any():
                continue
            for (i0, j0, i1, j1, k) in _rects(k2):
                lo = np.zeros(3)
                hi = np.zeros(3)
                lo[others[0]], hi[others[0]] = i0 * c, i1 * c
                lo[others[1]], hi[others[1]] = j0 * c, j1 * c
                lo[ax] = hi[ax] = (layer + (1 if sg > 0 else 0)) * c
                lo += g.o
                hi += g.o
                cu0, cu1 = (lo[ua], hi[ua]) if us > 0 else (hi[ua], lo[ua])
                cv0, cv1 = (lo[va], hi[va]) if vs > 0 else (hi[va], lo[va])
                P = np.zeros((4, 3))
                P[:, ax] = lo[ax]
                for r, (uu, vv) in enumerate(((cu0, cv0), (cu1, cv0), (cu1, cv1), (cu0, cv1))):
                    P[r, ua] = uu
                    P[r, va] = vv
                um = P[:, ua] * us                                   # (the texture's metres: continuous from cube to cube)
                vm = P[:, va] * vs
                uv0 = (np.stack([um, vm], axis=1) + off + fi * 5 * K.T) * K.UVS
                W, H = abs(cu1 - cu0), abs(cv1 - cv0)
                rgb, a = lut[k]
                col = np.zeros((4, 4))
                col[:, :3] = np.clip(rgb * f, 0, 1)
                col[:, 3] = a
                if edges:
                    uvm = np.array([[0, 0], [W, 0], [W, H], [0, H]], np.float64)
                    m.quad(slot, P, uv0, uvm, (W, H), col, nrm)
                else:
                    m.quad(slot, P, uv0, None, (1000.0, 1000.0), col, nrm)
                nq += 1
    return nq


# ------------------------------------------------------------------------------------------------ crowns
class Crown:
    """Leaf masses of many overlapping pads on a 25 cm grid; then holes, rims, strays and hangers; a shade a cube; and
    the lace on a 12.5 cm grid (trees_tall.Canopy's way)."""

    def __init__(self, lo, hi, seed):
        self.g = Grid(lo, hi, LV)
        self.seed = seed
        self.rng = np.random.default_rng(seed)
        self.d = np.full(self.g.n, 9.0, np.float32)
        self.rel = np.zeros(self.g.n, np.float32)
        self.tone = np.zeros(self.g.n, np.float32)
        self.hue = np.ones(self.g.n + (3,), np.float32)
        self.X = self.g.centres()

    def pad(self, c, radii, R=None, p=3.2, pz=2.6, flat=0.6, tone=0.0, hue=(1, 1, 1)):
        """One pad: centre c and radii (m), turned by R (its axes as columns; None: upright). p, pz: 2 round, 4 boxy
        (plan, profile); flat < 1: a shallower underside."""
        g = self.g
        c = np.asarray(c, np.float64)
        radii = np.asarray(radii, np.float64)
        reach = float(radii.max()) * 1.6 + 2 * LV
        a = np.clip(g.index(c - reach), 0, g.n)
        b = np.clip(g.index(c + reach) + 1, 0, g.n)
        if np.any(b <= a):
            return
        sl = tuple(slice(a[k], b[k]) for k in range(3))
        P = np.stack([self.X[k][sl] - c[k] for k in range(3)], axis=-1)
        if R is not None:
            P = P @ np.asarray(R, np.float64)                        # (tree space -> the pad's frame)
        qx, qy, qz = P[..., 0] / radii[0], P[..., 1] / radii[1], P[..., 2]
        h = (np.abs(qx) ** p + np.abs(qy) ** p) ** (1.0 / p)
        zn = np.where(qz >= 0, qz / radii[2], qz / (radii[2] * flat))
        d = ((h ** pz + np.abs(zn) ** pz) ** (1.0 / pz)).astype(np.float32)
        take = d < self.d[sl]
        self.d[sl][take] = d[take]
        self.rel[sl][take] = np.clip(zn, -1.5, 1.5)[take]
        self.tone[sl][take] = tone
        self.hue[sl][take] = np.asarray(hue, np.float32)

    def solidify(self, noise=0.45, scale=3.0, floor=None):
        """The pads into cubes, eaten by noise; nothing under `floor` (metres): a crown's flat bottom over head room."""
        nz = noise3(self.g.n, scale, self.seed + 3, 3)
        self.g.occ = (self.d + (nz - 0.5) * 2.0 * noise) <= 1.0
        if floor is not None:
            self.g.occ &= self.X[2] > floor
        return self

    def ragged(self, top=0.11, side=0.12, under=0.26, edge=0.30, strays=0.03, hang=0.10, floor=None):
        """top / side / under: single-cube holes; edge: extra loss at rims and corners (the lacy outline); strays: cubes
        just outside; hang: little clusters hanging underneath (none reaching below `floor`, metres: the head room a
        unit walking under the tree needs)."""
        g, rng = self.g, self.rng
        solid = g.occ
        nopen = open_faces(solid)
        up = ~shift(solid, (0, 0, 1), False)
        dn = ~shift(solid, (0, 0, -1), False)
        holes = np.clip((noise3(g.n, 2.5, self.seed + 31, 2) - 0.36) * 5.0, 0.15, 1.8)          # holes come in patches
        p = np.where(up, top * holes, np.where(dn, under, side)) + edge * np.clip(nopen - 2, 0, 2) / 2.0
        g.occ = solid & ~((nopen > 0) & (rng.random(g.n) < p))
        solid = g.occ
        add = dilate(solid) & ~solid & (rng.random(g.n) < strays)
        # (a stray takes the pad of the cube it sits on)
        for d in N6:
            nb = shift(solid, d, False) & add
            for arr in (self.tone, self.rel):
                arr[nb] = shift(arr, d, 0.0)[nb]
            self.hue[nb] = shift(self.hue, d, 1.0)[nb]
        g.occ = solid | add
        solid = g.occ
        under_ = solid & ~shift(solid, (0, 0, -1), False) & (rng.random(g.n) < hang)
        if floor is not None:
            under_ &= self.X[2] > floor + 3 * LV
        length = rng.integers(1, 4, g.n)
        for k in (1, 2, 3):
            put = shift(under_ & (length >= k), (0, 0, k), False) & ~g.occ
            for arr in (self.tone,):
                arr[put] = shift(arr, (0, 0, k), 0.0)[put] - 0.04
            self.rel[put] = -1.2
            self.hue[put] = shift(self.hue, (0, 0, k), 1.0)[put]
            g.occ = g.occ | put
        return self.prune()

    def prune(self, keep=24):
        """Drop bits that float free (pieces of fewer than `keep` cubes, joined face to face)."""
        lab, n = ndimage.label(self.g.occ)
        if n:
            size = ndimage.sum(np.ones_like(lab), lab, index=np.arange(1, n + 1))
            ok = np.concatenate([[False], size >= keep])
            self.g.occ = ok[lab]
        return self

    def shade(self, stops, jitter=0.22, lift=0.0):
        """A tint a cube by how much sky it sees; the pads' hue over it."""
        g = self.g
        sf = g.occ.astype(np.float32)
        occ1 = ndimage.uniform_filter(shift(sf, (0, 0, 1), 0.0), size=(3, 3, 1), mode="constant")
        occ2 = ndimage.uniform_filter((shift(sf, (0, 0, 2), 0.0) + shift(sf, (0, 0, 3), 0.0) + shift(sf, (0, 0, 4), 0.0)) / 3.0, size=(5, 5, 1), mode="constant")
        far = np.zeros_like(sf)
        for k in range(5, 13):
            far = np.maximum(far, shift(sf, (0, 0, k), 0.0))
        far = ndimage.uniform_filter(far, size=(3, 3, 1), mode="constant")
        sky = 1.0 - np.clip(0.55 * occ1 + 0.35 * occ2 + 0.35 * far, 0, 1)
        rim = ndimage.uniform_filter(1.0 - sf, size=(5, 5, 1), mode="constant")
        rim = np.clip((rim - 0.30) / 0.45, 0, 1)
        sky = np.maximum(sky, 0.62 * rim)
        zs = np.argwhere(g.occ.any(axis=(0, 1)))
        z0, z1 = (float(zs.min()), float(zs.max())) if len(zs) else (0.0, 1.0)
        hgt = (np.arange(g.n[2], dtype=np.float32)[None, None, :] - z0) / max(1.0, z1 - z0)
        t = 0.04 + 0.82 * sky + 0.08 * np.clip(self.rel, -1, 1) + 0.14 * (hgt - 0.5) + self.tone + lift
        t = t + (hash3(*np.indices(g.n), self.seed + 21) - 0.5) * jitter
        g.col = (ramp(t, stops) * self.hue).astype(np.float32)
        return self

    def lace(self, share=0.2, keep=0.70, tabs=0.06):
        """A share of the surface cubes cut into 12.5 cm pieces (some left out), and tabs: single small pieces on the
        faces of the cubes that stay whole. -> a Grid at 12.5 cm with everything."""
        g, rng = self.g, self.rng
        solid = g.occ
        nopen = open_faces(solid)
        sky = ~shift(solid, (0, 0, 1), False)
        prob = share * (0.15 + 0.6 * np.clip(nopen - 1, 0, 3) + 0.15 * sky)
        chosen = solid & (nopen > 0) & (rng.random(g.n) < prob)
        f = Grid(g.o + 1e-6, g.o + np.array(g.n) * LV - 1e-6, TV)
        f.o = g.o.copy()
        f.n = tuple(2 * k for k in g.n)
        f.col = up2(g.col)
        f.moss = np.zeros(f.n, np.float32)
        whole = up2(solid & ~chosen)
        pieces = up2(chosen) & (rng.random(f.n) < keep)
        occ = whole | pieces
        if tabs > 0:
            air = ~solid
            col = g.col.copy()
            edge = np.zeros(g.n, bool)
            for d in N6:
                s = shift(solid & ~chosen, d, False) & air & ~edge
                col[s] = shift(g.col, d, 1.0)[s]
                edge |= s
            cand = up2(edge & (rng.random(g.n) < tabs * 4))
            touch = np.zeros(f.n, bool)
            for d in N6:
                touch |= shift(whole, d, False)
            tab = cand & touch & ~occ & (rng.random(f.n) < 0.30)
            occ = occ | tab
            f.col = np.where(tab[..., None], up2(col), f.col)
        f.occ = occ
        return f


# ------------------------------------------------------------------------------------------------ trunks
class Wood:
    """A trunk and its limbs on a 12.5 cm grid: a column of bark plates, roots, limbs, stubs, moss."""

    def __init__(self, lo, hi, seed, tints):
        self.g = Grid(lo, hi, TV)
        self.seed = seed
        self.rng = np.random.default_rng(seed)
        self.tints = np.asarray(tints, np.float64)

    def tint(self, b=1.0):
        return self.tints[int(self.rng.integers(0, len(self.tints)))] * b

    def column(self, path, r0, r1, flare=(0.8, 0.35, 0.25), twist=0.0, ridge=1.0, top=None):
        """The trunk: round the polyline `path` (metres, from its foot up), half-width r0 at the foot to r1 at the top
        (metres), a root flare (height, slope, most: metres), bark plates in 25 cm strips that stand out or in by a
        voxel (ridge), turning `twist` turns a metre."""
        g, s = self.g, self.seed
        path = np.asarray(path, np.float64)
        X, Y, Z = g.centres()
        zc = path[:, 2]
        cx = np.interp(Z, zc, path[:, 0])
        cy = np.interp(Z, zc, path[:, 1])
        ztop = zc[-1] if top is None else top
        t = np.clip((Z - zc[0]) / max(1e-6, ztop - zc[0]), 0, 1)
        r = r0 + (r1 - r0) * t ** 0.8 + np.clip((flare[0] - Z) * flare[1], 0, flare[2])
        x, y = X - cx, Y - cy
        p = 3.0
        d = (np.abs(x) ** p + np.abs(y) ** p) ** (1.0 / p)
        ang = np.arctan2(y, x) / (2 * math.pi) + twist * Z                      # (turns)
        circ = max(4, int(round(2 * math.pi * r0 / (2 * TV))))                  # plates round the trunk: 25 cm strips
        ci = np.floor(ang * circ).astype(np.int64) % circ
        zi = np.floor(Z / TV).astype(np.int64)
        seg_len = 5 + (hash3(ci, 0, 0, s) * 10).astype(np.int64)                # 0.6 .. 1.9 m plates
        seg = (zi + (hash3(ci, 1, 0, s) * 16).astype(np.int64)) // seg_len
        hp = hash3(ci, seg, 2, s + 2)
        add = np.select([hp < 0.20, hp < 0.56, hp < 0.88], [-1.0, 0.0, 1.0], 2.0) * ridge * TV
        groove = ((hash3(ci, zi // 9, 3, s + 4) < 0.07) * TV)
        solid = (d <= r + add - groove) & (Z >= zc[0] - 0.3) & (Z <= ztop)
        g.occ |= solid
        pt = self.tints[(hash3(ci, seg, 5, s + 5) * len(self.tints)).astype(int) % len(self.tints)]
        g.col = np.where(solid[..., None], pt, g.col).astype(np.float32)
        return self

    def limb(self, p0, p1, t0=0.5, t1=0.25, climb=1.5, step=2, wobble=0.0):
        """A stepped bough from p0 to p1 (metres): it runs out first and then climbs (climb > 1); thickness t0 to t1
        (metres) in boxes on a `step`-voxel lattice (chunky, as the reference's limbs)."""
        a = np.asarray(p0, np.float64)
        b = np.asarray(p1, np.float64)
        L = float(np.linalg.norm(b - a))
        n = max(2, int(L / TV) + 1)
        col = self.tint()
        side = np.cross(b - a, [0, 0, 1.0])
        side = side / max(np.linalg.norm(side), 1e-6)
        ph = self.rng.uniform(0, 2 * math.pi)
        for i in range(n + 1):
            t = i / n
            q = np.array([a[0] + (b[0] - a[0]) * t ** 0.8, a[1] + (b[1] - a[1]) * t ** 0.8, a[2] + (b[2] - a[2]) * t ** climb])
            q = q + side * wobble * math.sin(t * math.pi * 2.0 + ph) * math.sin(t * math.pi)
            q = np.round(q / (TV * step)) * (TV * step)
            th = max(TV, round((t0 + (t1 - t0) * t) / TV) * TV)
            if i % 5 == 0:
                col = self.tint()
            self.g.box(q - th * 0.5, q + th * 0.5, col)
        return self

    def roots(self, centre, r0, n=5, steps=(0.75, 0.5, 0.25), w=0.5, step=0.375, start=0.0):
        """Stepped block roots: staircases of bark cubes running out from the foot."""
        rng = self.rng
        dirs = [(1, 0), (1, 1), (0, 1), (-1, 1), (-1, 0), (-1, -1), (0, -1), (1, -1)]
        for k in list(rng.permutation(8))[:n]:
            dx, dy = dirs[k]
            diag = 0.74 if dx and dy else 1.0
            off = float(rng.integers(-1, 2)) * TV
            for i in range(len(steps) - int(rng.integers(0, 2))):
                dist = (r0 - TV + start + i * step) * diag
                h = max(TV, steps[i] + float(rng.integers(-1, 2)) * TV)
                ww = w if i < 2 else max(2 * TV, w - TV)
                px = centre[0] + dx * dist - dy * off * (0 if dx and dy else 1)
                py = centre[1] + dy * dist + dx * off * (0 if dx and dy else 1)
                self.g.box((px - ww / 2, py - ww / 2, -0.25), (px + ww / 2, py + ww / 2, h), self.tint(0.94))
                if rng.random() < 0.35:
                    self.g.box((px - ww / 2 + TV, py - ww / 2, h), (px + ww / 2, py + ww / 2 - TV, h + 2 * TV), self.tint(0.94))
        return self

    def stub(self, at, direction, length=0.5, th=0.25):
        """A short broken branch: from `at` (on the trunk's axis) out along direction (dx, dy, dz)."""
        d = np.asarray(direction, np.float64)
        d = d / np.linalg.norm(d)
        for i in range(int(length / TV) + 1):
            q = np.round((np.asarray(at, np.float64) + d * i * TV) / TV) * TV
            self.g.box(q - th / 2, q + th / 2, self.tint(0.9))
        return self

    def moss(self, top=1.6, amount=0.5, side=(0.4, 1.0)):
        """Moss low on the bark (thicker on one side) and on the tops of the roots: the material's moss (vertex A)."""
        g = self.g
        X, Y, Z = g.centres()
        solid = g.occ
        nz = noise3(g.n, 5, self.seed + 9, 2)
        facing = (X * side[0] + Y * side[1]) / max(1e-6, math.hypot(*side))
        want = nz + 0.12 * np.clip(facing / 0.4, -1, 1) - 0.30 * np.clip(Z / top, 0, 1.5)
        surf = solid & (open_faces(solid) > 0)
        patch = surf & (want > 0.62 - 0.12 * amount) & (Z < top)
        tops = surf & ~shift(solid, (0, 0, 1), False) & (Z < 0.9) & (nz > 0.58 - 0.15 * amount)
        g.moss = np.where(patch | tops, 0.9, 0.0).astype(np.float32)
        return self


BLOSSOM_BARK = [(0.86, 0.78, 0.76), (0.95, 0.86, 0.82), (0.78, 0.70, 0.68), (1.0, 0.92, 0.86), (0.88, 0.84, 0.84), (0.72, 0.64, 0.62)]
PINE_BARK = [(0.92, 0.86, 0.80), (1.0, 0.94, 0.86), (0.84, 0.78, 0.72), (0.96, 0.88, 0.78), (0.78, 0.72, 0.68), (1.0, 0.97, 0.92)]
# the crowns' shade ramps (a tint over the texture): shade under the canopy, cool, to the sunlit top, warm. (The
# vertex colour is made linear on import: the lowest stops are kept high, so a pit or an underside is a deep colour,
# not black: the style guide's "massed pines go close to black in their own shade")
BLOSSOM_RAMP = [(0.72, 0.62, 0.72), (0.84, 0.76, 0.83), (0.93, 0.88, 0.91), (0.99, 0.96, 0.97), (1.0, 1.0, 1.0)]
PINE_RAMP = [(0.60, 0.68, 0.64), (0.74, 0.82, 0.72), (0.86, 0.93, 0.78), (0.97, 1.0, 0.84), (1.0, 1.0, 0.86)]
# a pad's hue over the ramp (the texture carries the pink): near white, pink, deeper pink, warm
BLOSSOM_HUES = [(1.0, 1.0, 1.0), (1.0, 0.92, 0.95), (0.98, 0.84, 0.90), (1.0, 0.95, 0.92), (1.0, 0.97, 0.99)]


def bark_faces():
    return {"+z": 0.82, "-z": 0.68}


def leaf_faces():
    return {"+z": 1.04, "-z": 0.86}


# ------------------------------------------------------------------------------------------------ the blossoms' fallen petals
PETALS = [(0.98, 0.62, 0.74), (0.95, 0.50, 0.66), (1.0, 0.76, 0.84), (0.92, 0.44, 0.60), (1.0, 0.90, 0.93), (0.97, 0.58, 0.72)]   # (sRGB tints on the plain paint tile: the crown's pinks)


def _petal_grid(m, occ, lo, seed, uvoff=None):
    """A drift of petals: 6.25 cm cells (occ over x, y, z from lo), each its own pink or near white, the lower layer
    and a few old petals darker; sunk 2 cm so it sits in the turf."""
    r = np.random.default_rng(seed)
    g = Grid(lo, np.asarray(lo) + np.array(occ.shape) * 0.0625, 0.0625)
    g.o = np.asarray(lo, np.float64)
    g.n = occ.shape
    g.occ = occ
    k = r.choice(len(PETALS), size=occ.shape, p=[0.24, 0.2, 0.18, 0.12, 0.14, 0.12])
    col = np.asarray(PETALS)[k] * r.uniform(0.92, 1.0, occ.shape)[..., None]
    col[..., :] *= np.where(np.arange(occ.shape[2])[None, None, :, None] == 0, 0.86, 1.0)
    old = r.random(occ.shape) < 0.05
    col[old] = col[old] * np.array([0.86, 0.72, 0.7])
    g.col = col.astype(np.float32)
    g.moss = np.zeros(occ.shape, np.float32)
    t = K.Mesh("t", seed=seed)
    mesh_grid(t, g, "paint", face={"+z": 1.0, "side": 0.84, "-z": 0.7})
    m.add(t, (0, 0, -0.02))


def build_petalpile(v=0):
    """SM_RD_PetalPile_A..C: fallen cherry petals drifted on the ground under the blossoms (owner, 11 Dec 2026: "small
    piles of pink leaves on the ground"). A flat, ragged drift of 6.25 cm petal voxels, one layer with a second in
    its middle (11 cm at most over the ground), holes and stray petals at its edge. A 0.9 m round, B 1.4 m, C a
    drift 2.2 x 1.1 m. No collision."""
    m = K.Mesh("SM_RD_PetalPile_%s" % "ABC"[v], seed=1000 + v)
    r = np.random.default_rng(1000 + v)
    rx, ry = ((0.45, 0.42), (0.7, 0.62), (1.1, 0.55))[v]
    c = 0.0625
    nx, ny = int(math.ceil((rx + 0.4) * 2 / c)), int(math.ceil((ry + 0.4) * 2 / c))
    lo = np.array([-nx * c / 2, -ny * c / 2, 0.0])
    x = lo[0] + (np.arange(nx) + 0.5) * c
    y = lo[1] + (np.arange(ny) + 0.5) * c
    X, Y = np.meshgrid(x, y, indexing="ij")
    ang = np.arctan2(Y / ry, X / rx)
    lobes = 1.0 + 0.16 * np.sin(3 * ang + r.uniform(0, 6.3)) + 0.1 * np.sin(5 * ang + r.uniform(0, 6.3))
    d = np.sqrt((X / rx) ** 2 + (Y / ry) ** 2) / lobes
    nz = K.value_noise(X, Y, 0.35, 1010 + v, 2)
    base = (d + (nz - 0.5) * 0.5) < 1.0
    base &= r.random(base.shape) > 0.06 + 0.5 * np.clip(d - 0.7, 0, 1)            # holes, thinning to the rim
    stray = (d < 1.5) & (d > 0.9) & (r.random(base.shape) < 0.07)                 # loose petals round it
    top = base & ((d + (nz - 0.5) * 0.6) < 0.5) & (r.random(base.shape) < 0.75)
    occ = np.zeros((nx, ny, 2), bool)
    occ[..., 0] = base | stray
    occ[..., 1] = top
    _petal_grid(m, occ, lo, 1020 + v)
    return m


def build_petalscatter():
    """SM_RD_PetalScatter: light petal litter over 4 x 4 m: single petals and a few tiny clumps, one layer (4 cm over
    the ground). For between and around the piles, and under a single tree. No collision."""
    m = K.Mesh("SM_RD_PetalScatter", seed=1030)
    r = np.random.default_rng(1030)
    c = 0.0625
    n = 64
    lo = np.array([-n * c / 2, -n * c / 2, 0.0])
    occ = np.zeros((n, n, 1), bool)
    X, Y = np.meshgrid(np.arange(n), np.arange(n), indexing="ij")
    d = np.hypot(X - n / 2, Y - n / 2) / (n / 2)
    occ[..., 0] = r.random((n, n)) < 0.035 * np.clip(1.15 - d, 0, 1)
    for _ in range(9):
        i, j = r.integers(6, n - 6, 2)
        for _ in range(int(r.integers(2, 6))):
            occ[i + int(r.integers(-1, 2)), j + int(r.integers(-1, 2)), 0] = True
    _petal_grid(m, occ, lo, 1031)
    return m


KINDS = {"SM_RD_PetalScatter": (build_petalscatter, "none")}
for _v in range(3):
    KINDS["SM_RD_PetalPile_%s" % "ABC"[_v]] = (lambda v=_v: build_petalpile(v), "none")


def main(argv):
    """rdtrees.py [name ...]: SourceArt/Redesign/Meshes/<name>.glb (+ .json); without names, all of KINDS."""
    names = [a for a in argv if not a.startswith("--")] or sorted(KINDS)
    for n in names:
        m = KINDS[n][0]()
        m.name = n
        meta = m.export(collision=KINDS[n][1])
        lo, hi = meta["bounds"]
        print("%-24s %6d quads  %.2f x %.2f x %.2f m (z %.2f .. %.2f)%s" % (n, meta["quads"], hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2], lo[2], hi[2],
                                                                          "  %d blockers" % meta["blockers"] if meta.get("blockers") else ""))


if __name__ == "__main__":
    main(sys.argv[1:])
