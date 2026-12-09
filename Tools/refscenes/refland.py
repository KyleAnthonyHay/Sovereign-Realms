"""Block terrain for the reference scenes: a heightfield of 50 cm columns from a coast, a plateau and stepped strata
cliffs; its mesher (tops and risers as quads, glb through rdkit's writer); a software preview through refcam.

Plain Python (numpy, scipy, pillow). Axes: metres, +X east, +Y north, +Z up.
"""
import os
import sys

import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "redesign"))
import rdkit  # noqa: E402

CELL = 0.5


class Grid:
    def __init__(self, x0, y0, x1, y1, cell=CELL):
        self.x0, self.y0, self.cell = x0, y0, cell
        self.nx, self.ny = int(round((x1 - x0) / cell)), int(round((y1 - y0) / cell))
        xs = x0 + (np.arange(self.nx) + 0.5) * cell
        ys = y0 + (np.arange(self.ny) + 0.5) * cell
        self.X, self.Y = np.meshgrid(xs, ys, indexing="ij")          # [ix, iy]

    def poly(self, pts):
        """A polygon's mask (world metres)."""
        im = Image.new("L", (self.nx, self.ny), 0)
        ImageDraw.Draw(im).polygon([((x - self.x0) / self.cell, (y - self.y0) / self.cell) for x, y in pts], fill=255)
        return np.asarray(im).T > 0

    def noise(self, scale, seed=0, octaves=3):
        """Value noise 0..1 over the grid. Broad noise is worked out on a coarser grid and stretched (the same picture,
        many times as fast): its finest octave is still several cells wide."""
        fine = scale / (2 ** (octaves - 1))
        k = int(min(16, fine / (self.cell * 3.0)))
        if k < 2:
            return rdkit.value_noise(self.X, self.Y, scale, seed, octaves)
        nx, ny = -(-self.nx // k) + 2, -(-self.ny // k) + 2
        xs = self.x0 + (np.arange(nx) - 0.5) * k * self.cell + 0.5 * self.cell
        ys = self.y0 + (np.arange(ny) - 0.5) * k * self.cell + 0.5 * self.cell
        Xc, Yc = np.meshgrid(xs, ys, indexing="ij")
        c = rdkit.value_noise(Xc, Yc, scale, seed, octaves)
        ii = (np.arange(self.nx) / k) + 0.5
        jj = (np.arange(self.ny) / k) + 0.5
        return ndimage.map_coordinates(c, np.meshgrid(ii, jj, indexing="ij"), order=1, mode="nearest")

    def sdist(self, mask):
        """Signed metres to the mask's edge: positive inside."""
        return (ndimage.distance_transform_edt(mask) - ndimage.distance_transform_edt(~mask)) * self.cell


def strata_cliff(g, d, top, seed=0, lift=2.5, base=0.16, ledge=0.24, ledge_w=(0.8, 3.2), rough=0.5, zmax=None, widen=None, tiers=(), crevice=0.0):
    """The height a cliff reaches d metres inside its coast: sheer lifts of `lift` metres (varied), each set back a
    little from the one below, now and then by a ledge; ragged by the column. Capped by `top` (the plateau)."""
    zmax = float(top.max()) if zmax is None else zmax
    h = np.zeros_like(d)
    S = np.zeros_like(d)
    # the face is ragged in plan: chunks of blocks stand out or back (two scales), so the wall is not a ruled surface
    rag = (g.noise(2.2, seed + 3, 2) - 0.5) * 2.0 * rough + (g.noise(9.0, seed + 5, 2) - 0.5) * 2.4 * rough
    rag = rag + (g.noise(24.0, seed + 7, 2) - 0.5) * 3.2 * rough                      # buttresses and bays
    rag = rag + (rdkit.hash2(np.floor(g.X / 1.0).astype(np.int64), np.floor(g.Y / 1.0).astype(np.int64), seed + 9) - 0.5) * 0.8 * rough   # metre columns: organ pipes
    if crevice:                                                    # narrow clefts running up the face, deep
        cv = g.noise(7.0, seed + 13, 2)
        rag = rag - np.clip(1.0 - np.abs(cv - 0.5) * 16.0, 0, 1) * crevice
    rng = np.random.default_rng(seed)
    out = rough * 1.6 + 0.5 * sum(tw * share for (_, tw, share) in tiers)      # (the brow stays about where the coast was drawn)
    z = 0.0
    k = 0
    alive = d > 0
    while z < zmax:
        t = float(np.round(rng.uniform(0.6, 1.4) * lift * 2) / 2)
        n = g.noise(rng.uniform(7, 16), seed + 11 + k * 7, 2)
        w = np.where(n > 1.0 - ledge, ledge_w[0] + (ledge_w[1] - ledge_w[0]) * g.noise(5.0, seed + 300 + k, 1), 0.0)
        S = S + (base * rng.uniform(0.3, 1.8) + w) * (widen(z) if widen else 1.0)
        for ti, (tz, tw, share) in enumerate(tiers):
            tzz = tz + (g.noise(30.0, seed + 500 + ti, 2) - 0.5) * lift * 2.0        # (the storey's height wanders along the cliff)
            here = (tzz >= z) & (tzz < z + t)
            S = S + np.where(here & (g.noise(17.0, seed + 600 + ti, 2) > 1.0 - share), tw * (0.6 + 0.8 * g.noise(6.0, seed + 700 + ti, 1)), 0.0)
        alive = alive & (d + rag + out > S)
        h = np.where(alive, z + t, h)
        z += t
        k += 1
    return np.minimum(h, top)


def quant(h, step=0.5):
    return np.round(h / step) * step


# ------------------------------------------------------------------------------------------------ the mesher
def _runs(key):
    """Runs of equal consecutive values along axis 0 of a 2-D int array (-1: none): (j, i0, i1) arrays."""
    ni, nj = key.shape
    k = key.T                                                    # rows j, along i
    change = np.ones((nj, ni + 1), bool)
    change[:, 1:-1] = k[:, 1:] != k[:, :-1]
    jj, ii = np.nonzero(change)
    # consecutive change points in the same row bound a run
    same = jj[1:] == jj[:-1]
    j, i0, i1 = jj[:-1][same], ii[:-1][same], ii[1:][same]
    ok = k[j, i0] >= 0
    return j[ok], i0[ok], i1[ok]


def mesh_heightfield(g, H, tint_top, cover_top, tint_side, cover_side, sea=-3.0, sub=None, step=1, origin=(0.0, 0.0)):
    """Quads of a block heightfield: tops (runs of equal height and look along x) and risers (a quad a column edge, the
    whole drop). Returns {slot: (P, N, UV0, UV1, UV2, C, idx)} arrays for rdkit.write_glb.

    The vertex layout (the terrain material reads it): colour RGB the block's tint, A its cover (tops: grass 1 .. bare
    rock 0; risers: how much grows on them); UV1 = (the cover of the top over the riser: its turf hangs over the edge,
    metres below its top edge), tops (0, 0); UV2 = (how far it stands under an overhang, the bed's own number): 0 here.
    sub: a bool mask of the columns to mesh (their risers too). step: columns merged step x step (far terrain).
    """
    if step > 1:
        nx, ny = (H.shape[0] // step) * step, (H.shape[1] // step) * step
        pool = lambda a, f: f(a[:nx, :ny].reshape(nx // step, step, ny // step, step), axis=(1, 3))
        H = pool(H, np.max)
        tint_top, tint_side = [np.stack([pool(t[..., c], np.mean) for c in range(3)], -1) for t in (tint_top, tint_side)]
        cover_top, cover_side = pool(cover_top, np.mean), pool(cover_side, np.mean)
        sub = pool(sub, np.any) if sub is not None else None
    cell = g.cell * step
    nx, ny = H.shape
    land = H > sea
    if sub is not None:
        land = land & sub
    ox, oy = g.x0 - origin[0], g.y0 - origin[1]
    out = {}
    # ---- tops: runs along x of the same height and the same quantised look
    q = (np.round(H * 8).astype(np.int64) << 20) | (np.round(cover_top * 15).astype(np.int64) << 12) | (
        (tint_top * 15.99).astype(np.int64) @ np.array([256, 16, 1]))
    key = np.where(land, q, -1)
    j, i0, i1 = _runs(key)
    z = H[i0, j]
    x0, x1, y0, y1 = ox + i0 * cell, ox + i1 * cell, oy + j * cell, oy + (j + 1) * cell
    P = np.stack([np.stack([x0, y0, z], 1), np.stack([x1, y0, z], 1), np.stack([x1, y1, z], 1), np.stack([x0, y1, z], 1)], 1)
    n = len(z)
    C = np.concatenate([tint_top[i0, j], cover_top[i0, j][:, None]], 1)
    out["top"] = _pack(P, np.tile([0, 0, 1.0], (n, 1)), np.zeros((n, 4, 2)), C)
    # ---- risers: between a column and its lower neighbour, the four ways
    Hp = np.pad(np.where(land, H, sea), 1, constant_values=sea)
    Lp = np.pad(land, 1)
    Ps, Ns, Us, Cs = [], [], [], []
    for (dx, dy) in ((1, 0), (-1, 0), (0, 1), (0, -1)):
        nb = Hp[1 + dx:nx + 1 + dx, 1 + dy:ny + 1 + dy]
        drop = land & (nb < H - 1e-6)
        i, jj = np.nonzero(drop)
        zt, zb = H[i, jj], nb[i, jj]
        xa, ya = ox + i * cell, oy + jj * cell
        if dx == 1:
            a, b = (xa + cell, ya), (xa + cell, ya + cell)
        elif dx == -1:
            a, b = (xa, ya + cell), (xa, ya)
        elif dy == 1:
            a, b = (xa + cell, ya + cell), (xa, ya + cell)
        else:
            a, b = (xa, ya), (xa + cell, ya)
        P = np.stack([np.stack([a[0], a[1], zb], 1), np.stack([b[0], b[1], zb], 1), np.stack([b[0], b[1], zt], 1), np.stack([a[0], a[1], zt], 1)], 1)
        hgt = zt - zb
        lip = cover_top[i, jj]
        U = np.stack([np.stack([lip, hgt], 1), np.stack([lip, hgt], 1), np.stack([lip, 0 * hgt], 1), np.stack([lip, 0 * hgt], 1)], 1)
        Ps.append(P)
        Ns.append(np.tile([dx, dy, 0.0], (len(i), 1)))
        Us.append(U)
        Cs.append(np.concatenate([tint_side[i, jj], cover_side[i, jj][:, None]], 1))
    out["side"] = _pack(np.concatenate(Ps), np.concatenate(Ns), np.concatenate(Us), np.concatenate(Cs))
    return out


# ------------------------------------------------------------------------------------------------ the solid: stacked beds
def strata_solid(g, d, top, H0, seed=0, z0=-1.0, zmax=None, thick=(1.5, 2.0, 2.0, 2.5, 3.0), cap=0.45, cap_out=(0.5, 1.0, 1.0, 1.5),
                 step=(0.0, 0.0, 0.5, 0.5, 1.0), back=(0.0, 0.0, 0.0, 0.5, 1.0), ledge=0.2, ledge_w=(2.0, 4.0), rough=1.0, edge=1.0,
                 crevice=0.0, tiers=(), steep=None, lean=1.0, out=None, hang=3, palette=None):
    """A cliff as what it is: beds of rock lying one on another, each with its own edge. Not a heightfield: a bed may
    stand out over the one below it (a hard cap a slab thick, a bed's own ragged edge), so the face has ledges, notches
    and overhangs that cast their own shadows, and its lines run level.

    d: metres inside the coast (the cliff's foot); top: the ground the land rises to; H0: that ground in blocks.
    Beds `thick` metres, a hard cap (half a metre, standing `cap_out` out) on a share `cap` of them; each bed set back
    `step` from the one under it, here and there by a ledge `ledge_w` wide; soft beds weathered `back`. `lean` (a number
    or a field) scales the setbacks: 0 sheer. steep: where the ground itself is a cliff (a mesa's flank): whole beds there.
    hang: the most a bed overhangs the one below (cells). Returns (layers, Henv): layers [dict(z0, z1, on, full, tint,
    cap, n)], and the highest top of each column."""
    zmax = float(top.max()) if zmax is None else zmax
    rng = np.random.default_rng(seed)
    shared = (g.noise(9.0, seed + 5, 2) - 0.5) * 2.4 * rough + (g.noise(24.0, seed + 7, 2) - 0.5) * 3.2 * rough      # buttresses and bays: every bed's
    if crevice:                                                    # narrow clefts running up the face, deep
        cv = g.noise(7.0, seed + 13, 2)
        shared = shared - np.clip(1.0 - np.abs(cv - 0.5) * 16.0, 0, 1) * crevice
    out = rough * 1.2 if out is None else out
    ix, iy = np.floor(g.X / 1.0).astype(np.int64), np.floor(g.Y / 1.0).astype(np.int64)
    palette = palette or (((1.0, 1.0, 1.0), 0.40), ((1.10, 1.0, 0.85), 0.22), ((0.66, 0.70, 0.64), 0.23), ((1.08, 1.06, 1.02), 0.15))
    pc, pw = np.array([c for c, _ in palette]), np.array([w for _, w in palette])
    S = np.zeros_like(d)
    Henv = np.full(d.shape, -1e3, np.float32)
    layers = []
    z, k, was_cap, below = z0, 0, True, None
    while z < zmax:
        is_cap = (not was_cap) and rng.random() < cap
        t = 0.5 if is_cap else float(rng.choice(thick))
        own = (g.noise(rng.uniform(3.0, 6.0), seed + 11 + k * 7, 2) - 0.5) * 2.0 * edge                     # the bed's own edge
        own = own + (rdkit.hash2(ix, iy, seed + 900 + k) - 0.5) * 0.6 * edge                                # blocks fallen out of it
        proud = float(rng.choice(cap_out)) if is_cap else -float(rng.choice(back))
        coast = (d + shared + out + proud + own) > S
        if steep is not None:
            full = steep & ((top + own * 1.5) > z + 0.5 * t)
            on = coast & np.where(steep, full, H0 > z)
        else:
            full = None
            on = coast & (H0 > z)
        if below is not None and hang:
            on = on & ndimage.binary_dilation(below, iterations=hang)
        tint = pc[rng.choice(len(pc), p=pw / pw.sum())] * rng.uniform(0.86, 1.08)
        if is_cap:
            tint = np.array([1.04, 1.03, 1.0]) * rng.uniform(0.92, 1.06)                                      # the hard bands are pale
        layers.append(dict(z0=z, z1=z + t, on=on, full=(full & on) if full is not None else None, tint=tint, cap=is_cap, n=k))
        zt = np.where(layers[-1]["full"], z + t, np.minimum(z + t, H0)) if full is not None else np.minimum(z + t, H0)
        Henv = np.where(on, np.maximum(Henv, zt), Henv).astype(np.float32)
        # the next bed's setback: mostly on a cap's top (a ledge), now and then a wide ledge
        sb = float(rng.choice(step))
        n = g.noise(rng.uniform(7, 16), seed + 300 + k * 3, 2)
        w = np.where(n > 1.0 - ledge, ledge_w[0] + (ledge_w[1] - ledge_w[0]) * g.noise(5.0, seed + 500 + k, 1), 0.0)
        S = S + (sb + w) * lean
        for ti, (tz, tw, share) in enumerate(tiers):
            tzz = tz + (g.noise(30.0, seed + 600 + ti, 2) - 0.5) * 5.0                                       # (the storey's height wanders along the cliff)
            here = (tzz >= z) & (tzz < z + t)
            S = S + np.where(here & (g.noise(17.0, seed + 700 + ti, 2) > 1.0 - share), tw * (0.6 + 0.8 * g.noise(6.0, seed + 800 + ti, 1)), 0.0) * np.minimum(lean + 0.35, 1.0)
        below, was_cap = on, is_cap
        z += t
        k += 1
    return layers, Henv


def _pool(a, step, f):
    nx, ny = (a.shape[0] // step) * step, (a.shape[1] // step) * step
    return f(a[:nx, :ny].reshape(nx // step, step, ny // step, step), axis=(1, 3))


def mesh_solid(g, layers, H0, top_look, side_look, sub=None, step=1, origin=(0.0, 0.0), zmin=-1e9):
    """Quads of a stack of beds (strata_solid): each bed's tops where nothing lies on it, its sides where its neighbour
    column is lower or away, its under faces where it overhangs. Returns {"top": ..., "side": ...} as mesh_heightfield.

    top_look(x, y, z, layer) -> (rgb (n, 3), cover (n,)); side_look(x, y, z, layer) -> (rgb, growth): the faces' looks at
    world points (z: the face's top edge). The sides' UV1 = (the cover of the top over them or 0, metres below the top
    edge); UV2 = (how far under an overhang: 0 .. 1, the bed's own number 0 .. 1). The sides' colour carries the bed's
    tint and how shut in the face is (a cleft is dark, a nose light). step: columns merged (far terrain)."""
    cell = g.cell * step
    ox, oy = g.x0 - origin[0], g.y0 - origin[1]
    if step > 1:
        H0 = _pool(H0, step, np.max)
        sub = _pool(sub, step, np.any) if sub is not None else None
    nx, ny = H0.shape

    def get(k):
        if k < 0 or k >= len(layers):
            return None, None
        L = layers[k]
        on, full = L["on"], L["full"]
        if step > 1:
            on = _pool(on, step, np.any)
            full = _pool(full, step, np.any) if full is not None else None
        zt = np.minimum(L["z1"], H0)
        if full is not None:
            zt = np.where(full, L["z1"], zt)
        zt = np.where(on, np.maximum(zt, L["z0"] + 0.25), L["z0"])
        return on, zt

    def xy(i, j):
        return ox + origin[0] + (i + 0.5) * cell, oy + origin[1] + (j + 0.5) * cell

    tops, sides = [], []
    cur = get(0)
    below = (None, None)
    for k, L in enumerate(layers):
        on, zt = cur
        above = get(k + 1)
        if L["z1"] <= zmin or not on.any():
            below, cur = cur, above
            continue
        up = above[0] if above[0] is not None else np.zeros_like(on)
        m = on if sub is None else (on & sub)
        # ---- tops
        ex = m & ~(up & (zt >= L["z1"] - 1e-6))
        ii, jj = np.nonzero(ex)
        cover_k = np.zeros(on.shape, np.float32)
        if len(ii):
            x, y = xy(ii, jj)
            rgb, cov = top_look(x, y, zt[ii, jj], L)
            cover_k[ii, jj] = cov
            q = (np.round((zt + 64.0) * 8).astype(np.int64) << 20)
            qq = np.full(on.shape, -1, np.int64)
            qq[ii, jj] = q[ii, jj] | (np.round(cov * 15).astype(np.int64) << 12) | ((rgb * 15.99).astype(np.int64) @ np.array([256, 16, 1]))
            col = np.zeros(on.shape + (3,), np.float32)
            col[ii, jj] = rgb
            j, i0, i1 = _runs(qq)
            z = zt[i0, j]
            x0, x1, y0, y1 = ox + i0 * cell, ox + i1 * cell, oy + j * cell, oy + (j + 1) * cell
            P = np.stack([np.stack([x0, y0, z], 1), np.stack([x1, y0, z], 1), np.stack([x1, y1, z], 1), np.stack([x0, y1, z], 1)], 1)
            n = len(z)
            tops.append((P, np.tile([0, 0, 1.0], (n, 1)), np.zeros((n, 4, 2)), np.concatenate([col[i0, j], cover_k[i0, j][:, None]], 1), np.zeros((n, 4, 2))))
        # ---- under faces: where the bed stands out over nothing
        if below[0] is not None and L["z0"] > 0.2:
            qq = np.where(m & ~below[0], 1, -1).astype(np.int64)
            j, i0, i1 = _runs(qq)
            if len(j):
                z = np.full(len(j), L["z0"])
                x0, x1, y0, y1 = ox + i0 * cell, ox + i1 * cell, oy + j * cell, oy + (j + 1) * cell
                P = np.stack([np.stack([x0, y1, z], 1), np.stack([x1, y1, z], 1), np.stack([x1, y0, z], 1), np.stack([x0, y0, z], 1)], 1)
                n = len(z)
                x, y = xy((i0 + i1 - 1) // 2, j)
                rgb, _ = side_look(x, y, z, L)
                sides.append((P, np.tile([0, 0, -1.0], (n, 1)), np.zeros((n, 4, 2)), np.concatenate([rgb * L["tint"] * 0.6, np.zeros((n, 1))], 1), np.zeros((n, 4, 2))))
        # ---- sides
        shut = ndimage.uniform_filter(on.astype(np.float32), 7, mode="nearest")           # how much rock stands round a cell: 0.5 on a flat wall
        onp, ztp, upp, shp = np.pad(on, 4), np.pad(zt, 4, constant_values=L["z0"]), np.pad(up, 4), np.pad(shut, 4, mode="edge")
        for (dx, dy) in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            sl = lambda a, r=1: a[4 + dx * r:nx + 4 + dx * r, 4 + dy * r:ny + 4 + dy * r]
            bot = np.where(sl(onp), sl(ztp), L["z0"])
            ii, jj = np.nonzero(m & (zt > bot + 1e-6))
            if not len(ii):
                continue
            ztq, zbq = zt[ii, jj], bot[ii, jj]
            hung = sl(upp, 1)[ii, jj].astype(np.float32) + (sl(upp, 1) & sl(upp, 2))[ii, jj] + (sl(upp, 1) & sl(upp, 2) & sl(upp, 3))[ii, jj]
            hung = np.where(ztq >= L["z1"] - 1e-6, np.clip(hung / 2.0, 0, 1), 0.0)
            ao = 1.0 - np.clip((sl(shp)[ii, jj] - 0.42) * 2.2, -0.15, 0.65)
            lip = np.where(ex[ii, jj], cover_k[ii, jj], 0.0)
            x, y = xy(ii, jj)
            rgb, grow = side_look(x, y, ztq, L)
            rgb = rgb * L["tint"] * ao[:, None]
            xa, ya = ox + ii * cell, oy + jj * cell
            if dx == 1:
                a, b = (xa + cell, ya), (xa + cell, ya + cell)
            elif dx == -1:
                a, b = (xa, ya + cell), (xa, ya)
            elif dy == 1:
                a, b = (xa + cell, ya + cell), (xa, ya + cell)
            else:
                a, b = (xa, ya), (xa + cell, ya)
            P = np.stack([np.stack([a[0], a[1], zbq], 1), np.stack([b[0], b[1], zbq], 1), np.stack([b[0], b[1], ztq], 1), np.stack([a[0], a[1], ztq], 1)], 1)
            hgt = ztq - zbq
            U1 = np.stack([np.stack([lip, hgt], 1), np.stack([lip, hgt], 1), np.stack([lip, 0 * hgt], 1), np.stack([lip, 0 * hgt], 1)], 1)
            bh = np.full(len(ii), (L["n"] * 0.6180339) % 1.0)
            U2 = np.repeat(np.stack([hung, bh], 1)[:, None, :], 4, axis=1)
            sides.append((P, np.tile([dx, dy, 0.0], (len(ii), 1)), U1, np.concatenate([rgb, grow[:, None]], 1), U2))
        below, cur = cur, above

    def join(parts):
        if not parts:
            z = np.zeros((0, 4, 2))
            return _pack(np.zeros((0, 4, 3)), np.zeros((0, 3)), z, np.zeros((0, 4)), z)
        P, N, U1, C, U2 = (np.concatenate([p[q] for p in parts]) for q in range(5))
        return _pack(P, N, U1, np.clip(C, 0, 1), U2)
    return {"top": join(tops), "side": join(sides)}


def merge(*slotsets):
    """Slot dicts joined (the same slots' arrays one after another)."""
    out = {}
    for s in slotsets:
        for name, a in s.items():
            if not len(a[0]):
                continue
            if name not in out:
                out[name] = a
            else:
                b = out[name]
                out[name] = tuple(np.concatenate([b[q], a[q]]) for q in range(6)) + (np.concatenate([b[6], a[6] + len(b[0])]),)
    return out


def _pack(P, N, U1, C, U2=None):
    n = len(P)
    P4 = P.reshape(n * 4, 3).astype(np.float32)
    N4 = np.repeat(N, 4, axis=0).astype(np.float32)
    U0 = (P4[:, :2] * rdkit.UVS).astype(np.float32)
    U1 = U1.reshape(n * 4, 2).astype(np.float32)
    C4 = np.repeat(C, 4, axis=0).astype(np.float32)
    idx = (np.arange(n, dtype=np.uint32)[:, None] * 4 + np.array([0, 1, 2, 0, 2, 3], np.uint32)).reshape(-1)
    U2 = np.zeros_like(U1) if U2 is None else U2.reshape(n * 4, 2).astype(np.float32)
    return P4, N4, U0, U1, U2, C4, idx


def boxes(centres, sizes, tints, alpha=0.0, bottom=False):
    """Axis-aligned boxes as quads (no under faces): centres (n, 3), sizes (n, 3), tints (n, 3). One slot's arrays."""
    c, s = np.asarray(centres, np.float64), np.asarray(sizes, np.float64) * 0.5
    Ps, Ns, Cs = [], [], []
    shade = {"+x": 0.92, "-x": 0.92, "+y": 0.92, "-y": 0.92, "+z": 1.0, "-z": 0.6}
    for fi, (ax, sg, ua, us, va, vs) in enumerate(rdkit.FACES):
        if ax == 2 and sg < 0 and not bottom:
            continue
        n = np.zeros(3)
        n[ax] = sg
        eu, ev = np.zeros(3), np.zeros(3)
        eu[ua], ev[va] = us, vs
        o = c + n * s[:, [ax]] - eu * s[:, [ua]] - ev * s[:, [va]]
        W, Hh = 2 * s[:, [ua]], 2 * s[:, [va]]
        Ps.append(np.stack([o, o + eu * W, o + eu * W + ev * Hh, o + ev * Hh], 1))
        Ns.append(np.tile(n, (len(c), 1)))
        Cs.append(np.concatenate([np.asarray(tints) * shade[rdkit.FACE_NAMES[fi]], np.full((len(c), 1), alpha)], 1))
    P, N, C = np.concatenate(Ps), np.concatenate(Ns), np.concatenate(Cs)
    return _pack(P, N, np.zeros((len(P), 4, 2)), C)


def ocean_grid(near=(-520.0, -260.0, 520.0, 900.0), cell=2.0, far=60000.0):
    """The sea's sheet: a fine grid where the waves are seen (the material moves its points), and a few great quads out
    to the horizon. z = 0; colour A = 1 where the waves move it, 0 far out."""
    x0, y0, x1, y1 = near
    nx, ny = int((x1 - x0) / cell), int((y1 - y0) / cell)
    i, j = np.meshgrid(np.arange(nx), np.arange(ny), indexing="ij")
    i, j = i.ravel(), j.ravel()
    xa, ya = x0 + i * cell, y0 + j * cell
    z = np.zeros(len(i))
    P = np.stack([np.stack([xa, ya, z], 1), np.stack([xa + cell, ya, z], 1), np.stack([xa + cell, ya + cell, z], 1), np.stack([xa, ya + cell, z], 1)], 1)
    # the waves fade to nothing at the grid's edge, so the far quads meet it flat
    def edge(x, y):
        return np.clip(np.minimum(np.minimum(x - x0, x1 - x), np.minimum(y - y0, y1 - y)) / 60.0, 0, 1)
    A = np.stack([edge(P[:, k, 0], P[:, k, 1]) for k in range(4)], 1)
    fq = []
    xs = [-far, x0, x1, far]
    ys = [-far, y0, y1, far]
    for a in range(3 if far > 0 else 0):
        for b in range(3):
            if a == 1 and b == 1:
                continue
            fq.append([[xs[a], ys[b], 0], [xs[a + 1], ys[b], 0], [xs[a + 1], ys[b + 1], 0], [xs[a], ys[b + 1], 0]])
    if fq:
        P = np.concatenate([P, np.array(fq, np.float64)])
        A = np.concatenate([A, np.zeros((len(fq), 4))])
    n = len(P)
    P4 = P.reshape(n * 4, 3).astype(np.float32)
    C4 = np.concatenate([np.ones((n * 4, 3)), A.reshape(-1, 1)], 1).astype(np.float32)
    idx = (np.arange(n, dtype=np.uint32)[:, None] * 4 + np.array([0, 1, 2, 0, 2, 3], np.uint32)).reshape(-1)
    z2 = np.zeros((n * 4, 2), np.float32)
    return P4, np.tile(np.array([0, 0, 1], np.float32), (n * 4, 1)), z2, z2, z2, C4, idx


def crags(g, H, tint, rng, sub, overhang=0.10, column=0.03, min_drop=5.0):
    """What a heightfield cannot be: slabs that hang out of a cliff's face over the ground below, and columns standing on
    its ledges. Boxes (with under faces), the rock's own tint. sub: where (a bool mask). Returns one slot's arrays, count."""
    Hl = np.where(H > 0, H, 0.0)
    C, S, T = [], [], []
    for (dx, dy) in ((1, 0), (-1, 0), (0, 1), (0, -1)):
        nb = np.roll(Hl, (-dx, -dy), axis=(0, 1))
        drop = nb - Hl
        pick = (drop > min_drop) & sub & (rng.random(H.shape) < overhang)
        pick[:2, :] = pick[-2:, :] = False                           # (np.roll wraps: nothing at the grid's edge)
        pick[:, :2] = pick[:, -2:] = False
        i, j = np.nonzero(pick)
        n = len(i)
        if not n:
            continue
        top = nb[i, j] - rng.uniform(0.5, 1.0, n) * drop[i, j] * rng.uniform(0.1, 0.7, n)
        hgt = rng.choice([1.0, 1.5, 2.0, 3.0, 4.0], n)
        wid = rng.choice([0.5, 1.0, 1.0, 1.5, 2.0], n)
        out = rng.choice([0.5, 0.75, 1.0, 1.5], n)
        cx = g.X[i, j] + dx * (g.cell * 0.5 - out * 0.5 + 0.25)           # (a quarter metre inside the wall)
        cy = g.Y[i, j] + dy * (g.cell * 0.5 - out * 0.5 + 0.25)
        C.append(np.stack([cx, cy, np.maximum(top - hgt * 0.5, Hl[i, j] + 0.25)], 1))
        S.append(np.stack([np.where(dx != 0, out + 0.5, wid), np.where(dy != 0, out + 0.5, wid), hgt], 1))
        T.append(tint[i + dx, j + dy] * rng.uniform(0.82, 1.08, (n, 1)))       # (the wall's own rock)
    ledge = sub & (Hl > 3.0) & (rng.random(H.shape) < column)
    i, j = np.nonzero(ledge)
    n = len(i)
    if n:
        hgt = rng.choice([1.5, 2.0, 3.0, 4.0, 6.0], n)
        wid = rng.choice([0.5, 1.0, 1.0, 1.5], n)
        C.append(np.stack([g.X[i, j], g.Y[i, j], Hl[i, j] + hgt * 0.5 - 0.5], 1))
        S.append(np.stack([wid, wid, hgt + 1.0], 1))
        T.append(tint[i, j] * rng.uniform(0.85, 1.1, (n, 1)))
    C, S, T = np.concatenate(C), np.concatenate(S), np.concatenate(T)
    return boxes(C, S, np.clip(T, 0, 1), alpha=0.0, bottom=True), len(C)


def shrubs(X, Y, Z, rng, palette, size=1.0):
    """Voxel shrubs at the points: each a heap of five to seven small boxes, wider below, lighter above, no two alike.
    palette: [(share, rgb)]. Returns one slot's arrays, count."""
    n = len(X)
    k = rng.random(n)
    base = np.zeros((n, 3))
    acc = 0.0
    for share, rgb in palette:
        m = (k >= acc) & (k < acc + share)
        base[m] = np.asarray(rgb)
        acc += share
    base *= rng.uniform(0.75, 1.25, (n, 1))
    s = rng.uniform(0.7, 1.3, n) * size
    C, S, T = [], [], []
    # (dx, dy, z0, w, h, light) in shrub units: a core, four shoulders, a crown, a sprig
    parts = ((0, 0, 0.0, 0.75, 0.5, 0.80), (0.3, 0.1, 0.0, 0.5, 0.375, 0.72), (-0.3, -0.05, 0.0, 0.5, 0.5, 0.76), (0.05, 0.3, 0.0, 0.5, 0.375, 0.70),
             (-0.1, -0.3, 0.0, 0.5, 0.25, 0.74), (0.05, -0.02, 0.5, 0.5, 0.375, 1.0), (-0.12, 0.1, 0.875, 0.25, 0.25, 1.18))
    for q, (dx, dy, z0, w, h, light) in enumerate(parts):
        m = rng.random(n) < (1.0 if q in (0, 5) else 0.72)
        j = rng.uniform(-0.08, 0.08, (m.sum(), 2))
        C.append(np.stack([X[m] + (dx + j[:, 0]) * s[m], Y[m] + (dy + j[:, 1]) * s[m], Z[m] + (z0 + h * 0.5) * s[m]], 1))
        S.append(np.stack([w * s[m], w * s[m], h * s[m]], 1))
        T.append(base[m] * light * rng.uniform(0.9, 1.1, (m.sum(), 1)))
    C, S, T = np.concatenate(C), np.concatenate(S), np.concatenate(T)
    return boxes(C, S, np.clip(T, 0, 1), alpha=1.0), n


def bushes(X, Y, Z, turf, rng, size=1.0, dry=0.04, olive=0.25):
    """Shrubs as the second pass had them: a cube bush (a box, on most a smaller one on top), now tapered into the ground:
    a low wide foot under it, coloured half way to the turf it stands on. Their greens are the turf's own, deeper (never
    near black: from far off a shrub is a darker tuft in the grass, not a hole in it). turf: (n, 3) the ground's tint
    at each. Returns one slot's arrays, count."""
    n = len(X)
    w = rng.choice([0.5, 0.5, 0.75, 1.0], n) * size
    hh = rng.choice([0.5, 0.5, 0.75], n) * size
    turf = np.asarray(turf, np.float64)
    tint = turf * rng.uniform(0.60, 0.80, (n, 1)) * np.array([0.90, 1.0, 0.82])
    k = rng.random(n)
    tint = np.where((k < olive)[:, None], turf * np.array([0.86, 0.80, 0.60]) * rng.uniform(0.75, 0.95, (n, 1)), tint)
    tint = np.where((k > 1.0 - dry)[:, None], np.array([0.40, 0.27, 0.11]) * rng.uniform(0.85, 1.15, (n, 1)), tint)
    tint = np.maximum(tint, np.array([0.10, 0.15, 0.055]))
    c = np.stack([X, Y, Z + hh * 0.5], 1)
    foot = np.stack([X, Y, Z + 0.0625], 1)
    m = rng.random(n) < 0.6
    c2 = c[m] + np.stack([rng.uniform(-0.12, 0.12, m.sum()) * size, rng.uniform(-0.12, 0.12, m.sum()) * size, hh[m] * 0.5 + 0.125 * size], 1)
    C = np.concatenate([foot, c, c2])
    S = np.concatenate([np.stack([w + 0.5, w + 0.5, np.full(n, 0.125)], 1), np.stack([w, w, hh], 1), np.stack([w[m] * 0.6, w[m] * 0.6, np.full(m.sum(), 0.25 * size)], 1)])
    T = np.concatenate([tint * 0.45 + turf * 0.55, tint, tint[m] * 1.12])
    return boxes(C, S, np.clip(T, 0, 1), alpha=1.0), n


def gobo(x0, y0, x1, y1, z, cell=20.0, cover=0.55, seed=0, thick=10.0):
    """A broken ceiling of slabs high over the scene, never drawn, casting shadow: what breaks the sun into shafts in the
    volumetric fog (and dapples the ground) under an overcast sky. One slot's arrays."""
    nx, ny = int((x1 - x0) / cell), int((y1 - y0) / cell)
    xs, ys = np.meshgrid(x0 + (np.arange(nx) + 0.5) * cell, y0 + (np.arange(ny) + 0.5) * cell, indexing="ij")
    n = rdkit.value_noise(xs, ys, cell * 5.0, seed, 3)
    on = n > np.quantile(n, 1.0 - cover)
    i, j = np.nonzero(on)
    C = np.stack([xs[i, j], ys[i, j], np.full(len(i), z)], 1)
    S = np.tile([cell, cell, thick], (len(i), 1))
    return boxes(C, S, np.full((len(i), 3), 0.5), bottom=True)


def write(path, name, slots):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    rdkit.write_glb(path, name, [(s,) + tuple(a) for s, a in slots.items() if len(a[0])])
    return {s: int(len(a[0]) // 4) for s, a in slots.items()}


# ------------------------------------------------------------------------------------------------ the preview
def preview(cam, g, H, col_top, col_side, sea_col=(0.10, 0.20, 0.32), sky=(0.75, 0.74, 0.72), sun=(0.35, 0.8, 0.45), extra=None, sea=0.0):
    """A software picture of the heightfield through the camera: block tops and risers as splats with a z-buffer.
    A check of composition and scale, not of the look."""
    W, Hh = cam.w, cam.h
    img = np.zeros((Hh, W, 3), np.float32)
    zb = np.full((Hh, W), np.inf, np.float32)
    # the sea and the sky
    vv, uu = np.mgrid[0:Hh, 0:W]
    d = cam.ray(uu + 0.5, vv + 0.5)
    img[:] = np.where((d[..., 2] < 0)[..., None], np.array(sea_col, np.float32), np.array(sky, np.float32))
    sun = np.asarray(sun) / np.linalg.norm(sun)
    land = H > sea - 0.5
    pts, cols = [], []
    i, j = np.nonzero(land)
    pts.append(np.stack([g.X[i, j], g.Y[i, j], H[i, j]], 1))
    cols.append(col_top[i, j] * (0.55 + 0.45 * max(sun[2], 0.0) + 0.25))
    Hp = np.pad(np.where(land, H, sea), 1, constant_values=sea)
    for (dx, dy) in ((1, 0), (-1, 0), (0, 1), (0, -1)):
        nb = Hp[1 + dx:H.shape[0] + 1 + dx, 1 + dy:H.shape[1] + 1 + dy]
        lit = 0.45 + 0.55 * max(dx * sun[0] + dy * sun[1], 0.0)
        drop = np.where(land, H - nb, 0.0)
        kmax = int(np.ceil(drop.max() / g.cell))
        for k in range(kmax):
            i, j = np.nonzero(drop > k * g.cell + 1e-6)
            if not len(i):
                break
            zz = H[i, j] - (k + 0.5) * g.cell
            pts.append(np.stack([g.X[i, j] + dx * g.cell * 0.5, g.Y[i, j] + dy * g.cell * 0.5, zz], 1))
            band = 0.82 + 0.18 * (np.floor(zz / 1.5) % 2)
            cols.append(col_side[i, j] * (lit * band)[:, None])
    if extra is not None:
        pts.append(extra[0])
        cols.append(extra[1])
    P, C = np.concatenate(pts), np.concatenate(cols).astype(np.float32)
    u, v, z = cam.project(P)
    ok = np.isfinite(u) & (z > 1.0) & (u > -8) & (u < W + 8) & (v > -8) & (v < Hh + 8)
    u, v, z, C = u[ok], v[ok], z[ok].astype(np.float32), C[ok]
    size = np.clip(np.ceil(cam.f * g.cell * 1.3 / z), 1, 12).astype(np.int32)
    flat = zb.reshape(-1)
    imf = img.reshape(-1, 3)
    for s in np.unique(size):
        m = size == s
        us, vs_, zs, cs = u[m], v[m], z[m], C[m]
        for oy in range(s):
            for ox in range(s):
                px = (us + ox - s / 2.0).astype(np.int32)
                py = (vs_ + oy - s / 2.0).astype(np.int32)
                inb = (px >= 0) & (px < W) & (py >= 0) & (py < Hh)
                idx = py[inb] * W + px[inb]
                zz, cc = zs[inb], cs[inb]
                order = np.argsort(-zz)                              # the nearest written last
                idx, zz, cc = idx[order], zz[order], cc[order]
                win = zz < flat[idx]
                flat[idx[win]] = zz[win]
                imf[idx[win]] = cc[win]
    # haze with distance
    zimg = np.where(np.isfinite(zb), zb, 0.0)
    f = (1.0 - np.exp(-zimg / 900.0))[..., None]
    img = img * (1 - f) + np.array(sky, np.float32) * f
    return Image.fromarray((np.clip(img, 0, 1) ** (1 / 2.2) * 255).astype(np.uint8))


def side_by_side(ref_path, shot, out, labels=("reference", "Unreal")):
    ref = Image.open(ref_path).convert("RGB")
    if isinstance(shot, str):
        shot = Image.open(shot).convert("RGB")
    shot = shot.resize(ref.size, Image.LANCZOS)
    w, h = ref.size
    sheet = Image.new("RGB", (w * 2 + 12, h + 34), (16, 16, 16))
    sheet.paste(ref, (0, 34))
    sheet.paste(shot, (w + 12, 34))
    dr = ImageDraw.Draw(sheet)
    dr.text((8, 10), labels[0], fill=(235, 235, 235))
    dr.text((w + 20, 10), labels[1], fill=(235, 235, 235))
    sheet.save(out)
    return out
