#!/usr/bin/env python3
"""Paints the redesign's pixel textures: SourceArt/Redesign/Textures/T_RD_<name>.png

    Tools/.venv/Scripts/python.exe Tools/redesign/rdtex.py [--sheet]      (numpy + Pillow)

128 x 128 texels a tile, 32 texels a metre (a texel is 3.125 cm: twice the density of M_Voxel's T_Vox_* tiles), albedo
only, tiling both ways. None of them has a block grid painted in: a block's joint and arris are drawn by the material
from the block's own face (Tools/redesign/rdkit.py: UV1, UV2), so one stone texture serves blocks of any size.
Row 0 of the arrays here is the BOTTOM of the texture (v = 0); the image is flipped when saved.

  stone, stone_dark   cut stone (calm faces, a few cracks and chips) and the dark rock behind the joints
  dirt, path, gravel, cobble, grass, moss     the ground's five surfaces and the worn path's pale earth
  bank, pathbank      the ground's sides (M_RD_Ground on an upright face): soil with roots under the turf, earth and
                      stone strata deeper; a path's packed edge (read from the face's top down)
  wood, plank, wood_end, bark                 timber: grain along U
  tile, leaves, metal, rope, glow, paint      roof tiles (rows of 25 cm), oak leaves, iron, rope, lamp glass, a plain
                      face for tinted detail voxels (the flowers)
  blossom, needles, pinebark, cherrybark      the detailed trees' (rdtrees.py): cherry flowers, pine needle sprays,
                      a pine's plated bark, a cherry's banded bark   (--trees writes only these four)
  plants (RGBA)       the plant cards' atlas, 4 x 4 cells of 32 x 32 texels (a cell is 1 m x 1 m)
  cloud (RGBA)        the soft pixel cumulus of the sky's cards, 4 clouds of 128 x 64
  noise (RGBA, linear) a random number a texel, four of them: the materials' dither
--sheet also writes SourceArt/Redesign/Previews/textures.png.
"""
import os
import sys

import numpy as np
from PIL import Image

N = 128
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "SourceArt", "Redesign", "Textures")


def hexc(h):
    h = h.lstrip("#")
    return np.array([int(h[i:i + 2], 16) for i in (0, 2, 4)], dtype=np.float32)


def pal(*hexes):
    return np.stack([hexc(h) for h in hexes])


def clumps(rng, weights, size=2, n=N, own=0.16):
    """Index map (n x n): palette indices in clumps of about `size` texels, tiling; `own` of the texels take their own."""
    w = np.asarray(weights, np.float64)
    w = w / w.sum()
    m = n // size
    coarse = rng.choice(len(w), size=(m, m), p=w)
    idx = np.repeat(np.repeat(coarse, size, axis=0), size, axis=1)
    # (shift every other clump row by half a clump: no checkerboard)
    for r in range(0, n, size * 2):
        idx[r:r + size] = np.roll(idx[r:r + size], size // 2, axis=1)
    take = rng.random((n, n)) < own
    return np.where(take, rng.choice(len(w), size=(n, n), p=w), idx)


def smooth(rng, scale, n=N, octaves=3):
    """Tiling value noise 0..1."""
    out = np.zeros((n, n))
    amp, tot = 1.0, 0.0
    for _ in range(octaves):
        m = max(2, int(round(n / scale)))
        g = rng.random((m, m))
        ys = (np.arange(n) + 0.5) * m / n - 0.5
        i0 = np.floor(ys).astype(int)
        t = ys - i0
        t = t * t * (3 - 2 * t)
        a = g[i0 % m][:, i0 % m] * (1 - t)[None, :] + g[i0 % m][:, (i0 + 1) % m] * t[None, :]
        b = g[(i0 + 1) % m][:, i0 % m] * (1 - t)[None, :] + g[(i0 + 1) % m][:, (i0 + 1) % m] * t[None, :]
        out += amp * (a * (1 - t)[:, None] + b * t[:, None])
        tot += amp
        amp *= 0.5
        scale *= 0.5
    return out / tot


def save(name, img, alpha=None):
    os.makedirs(OUT, exist_ok=True)
    arr = np.clip(np.round(img), 0, 255).astype(np.uint8)[::-1]
    if alpha is not None:
        a = np.clip(np.round(alpha * 255.0), 0, 255).astype(np.uint8)[::-1]
        Image.fromarray(np.dstack([arr, a]), "RGBA").save(os.path.join(OUT, "T_RD_%s.png" % name))
    else:
        Image.fromarray(arr, "RGB").save(os.path.join(OUT, "T_RD_%s.png" % name))
    return arr


def walk(rng, img, col, n, length, drift=(0.35, 0.35)):
    """n cracks: dark 1-texel walks."""
    for _ in range(n):
        x, y = rng.integers(0, N, 2)
        dx, dy = rng.choice([-1, 1]), rng.choice([-1, 0, 1])
        for _ in range(int(rng.integers(length // 2, length))):
            img[y % N, x % N] = img[y % N, x % N] * col
            if rng.random() < drift[0]:
                x += dx
            if rng.random() < drift[1]:
                y += rng.choice([-1, 1]) if dy == 0 else dy
            else:
                x += dx if rng.random() < 0.5 else 0


def tex_stone(rng, dark=False):
    # warm light grey cut stone: calm faces of close shades in soft clumps, a little warm and cool drift, cracks, pits
    cols = pal("#c0baad", "#cac4b6", "#b3ada1", "#d3cdbe", "#a39d92", "#bfb6a3", "#b7b5ad")
    img = cols[clumps(rng, [0.30, 0.22, 0.18, 0.08, 0.06, 0.10, 0.06], 2, own=0.22)]
    big = smooth(rng, 24.0)
    img = img * (0.93 + 0.14 * big)[..., None]
    warm = smooth(rng, 40.0, octaves=2) - 0.5
    img[..., 0] *= 1.0 + 0.05 * warm
    img[..., 2] *= 1.0 - 0.07 * warm
    walk(rng, img, 0.74, 14, 22)
    pits = rng.random((N, N)) < 0.03
    img[pits] *= 0.76
    lights = rng.random((N, N)) < 0.014
    img[lights] *= 1.09
    if dark:
        img = img * np.array([0.40, 0.39, 0.40]) + 4
    return img


def tex_dirt(rng, path=False):
    cols = pal("#8d6541", "#9a7048", "#7d5837", "#a57b50", "#74502f", "#93704e") if not path else \
        pal("#b08a5c", "#bd9767", "#a27d52", "#c7a473", "#987349", "#b39068")
    img = cols[clumps(rng, [0.30, 0.24, 0.18, 0.10, 0.08, 0.10], 2, own=0.25)]
    img = img * (0.92 + 0.16 * smooth(rng, 20.0))[..., None]
    # little stones and their shade
    grit = pal("#b9b2a2", "#a39c8e", "#cbc4b3")
    for _ in range(90 if not path else 150):
        x, y = rng.integers(0, N, 2)
        img[y, x] = grit[rng.integers(0, 3)]
        img[(y - 1) % N, x] *= 0.78
    return img


def tex_gravel(rng):
    img = tex_dirt(rng, True) * 0.92
    stones = pal("#b5b0a5", "#a29d93", "#c4bfb3", "#8f8a81", "#b3a58c", "#9c8f7a", "#d0cabd")
    for _ in range(950):
        x, y = rng.integers(0, N, 2)
        w, h = int(rng.choice([1, 2, 2, 3])), int(rng.choice([1, 1, 2]))
        c = stones[rng.integers(0, len(stones))] * rng.uniform(0.92, 1.06)
        for dy in range(h):
            for dx in range(w):
                img[(y + dy) % N, (x + dx) % N] = c * (1.06 if dy == h - 1 else 1.0)
        for dx in range(w):
            img[(y - 1) % N, (x + dx) % N] *= 0.70          # its shade below
    return img


def tex_cobble(rng):
    # stones set in earth: jittered cells, each a rounded stone with a light top edge and a dark joint of earth and moss
    cell = 8
    m = N // cell
    px = (np.arange(m)[None, :] + 0.5 + rng.uniform(-0.3, 0.3, (m, m))) * cell
    py = (np.arange(m)[:, None] + 0.5 + rng.uniform(-0.3, 0.3, (m, m))) * cell
    px = px + (np.arange(m)[:, None] % 2) * cell * 0.5
    sx = rng.uniform(0.8, 1.25, (m, m))
    sy = rng.uniform(0.8, 1.25, (m, m))
    yy, xx = np.mgrid[0:N, 0:N]
    best = np.full((N, N), 1e9)
    second = np.full((N, N), 1e9)
    who = np.zeros((N, N), int)
    for j in range(m):
        for i in range(m):
            dx = (xx - px[j, i] + N / 2) % N - N / 2
            dy = (yy - py[j, i] + N / 2) % N - N / 2
            d = np.maximum(np.abs(dx) / sx[j, i], np.abs(dy) / sy[j, i]) + 0.35 * np.hypot(dx / sx[j, i], dy / sy[j, i])
            closer = d < best
            second = np.where(closer, best, np.minimum(second, d))
            who = np.where(closer, j * m + i, who)
            best = np.where(closer, d, best)
    cols = pal("#aaa69c", "#b8b4a8", "#9a968c", "#c2bdb0", "#a59c8a", "#8f8b83")
    base = cols[rng.choice(6, m * m, p=[0.28, 0.2, 0.18, 0.1, 0.14, 0.1])][who] * rng.uniform(0.93, 1.06, m * m)[who][..., None]
    base = base * (0.96 + 0.08 * rng.random((N, N)))[..., None]
    edge = second - best
    earth = tex_dirt(rng) * 0.78
    mossc = pal("#6f8f2c", "#84a836", "#5c7a26")
    joint = edge < 1.15
    img = np.where(joint[..., None], earth, base)
    mossy = joint & (smooth(rng, 18.0) > 0.56) & (rng.random((N, N)) < 0.6)
    img[mossy] = mossc[rng.integers(0, 3, mossy.sum())]
    rim = (edge >= 1.15) & (edge < 2.3)
    up = np.roll(joint, -1, axis=0)                           # the joint is just above: this is a stone's top edge
    img[rim & up] *= 1.10
    img[rim & np.roll(joint, 1, axis=0)] *= 0.82
    return img


def tex_grass(rng):
    cols = pal("#5f9a2c", "#6eab31", "#528a27", "#7fbb38", "#487c22", "#8cc63e")
    img = cols[clumps(rng, [0.28, 0.24, 0.20, 0.12, 0.10, 0.06], 2, own=0.3)]
    img = img * (0.90 + 0.20 * smooth(rng, 28.0))[..., None]
    # blades: short upright strokes, lighter at the tip
    for _ in range(520):
        x, y = rng.integers(0, N, 2)
        h = int(rng.integers(2, 5))
        c = cols[rng.choice([1, 3, 5], p=[0.5, 0.35, 0.15])]
        for k in range(h):
            img[(y + k) % N, x] = c * (0.9 + 0.07 * k)
        img[(y - 1) % N, x] *= 0.82
    return img


def tex_moss(rng):
    cols = pal("#7ea52e", "#8fb935", "#6b9026", "#a0c940", "#5f8222")
    img = cols[clumps(rng, [0.32, 0.26, 0.20, 0.10, 0.12], 2, own=0.3)]
    img = img * (0.90 + 0.2 * smooth(rng, 16.0))[..., None]
    dots = rng.random((N, N)) < 0.03
    img[dots] *= 0.74
    return img


def grain_rows(rng, cols, weights, run=(5, 18), n=N):
    """Wood grain along U: every row its own runs of a shade; neighbouring rows mostly agree."""
    img = np.zeros((n, n, 3), np.float32)
    prev = None
    for y in range(n):
        row = np.zeros(n, int)
        if prev is not None and rng.random() < 0.55:
            row = np.roll(prev, int(rng.integers(-2, 3)))
            flip = rng.random(n) < 0.08
            row = np.where(flip, rng.choice(len(weights), n, p=weights), row)
        else:
            x = 0
            while x < n:
                L = int(rng.integers(run[0], run[1]))
                row[x:x + L] = rng.choice(len(weights), p=weights)
                x += L
        img[y] = cols[row]
        prev = row
    return img


def tex_wood(rng, plank=False):
    cols = pal("#9c6634", "#a8713c", "#8b5832", "#b37d48", "#7a4f2c", "#946a40")
    w = np.array([0.30, 0.22, 0.2, 0.08, 0.1, 0.1])
    img = grain_rows(rng, cols, w)
    img = img * 0.72 + img.mean(axis=2, keepdims=True) * 0.28          # weathered: less orange than new-sawn timber
    img = img * (0.94 + 0.12 * smooth(rng, 30.0, octaves=2))[..., None]
    # knots
    for _ in range(5):
        x, y = rng.integers(0, N, 2)
        for dy in range(-1, 2):
            for dx in range(-2, 3):
                if abs(dx) + abs(dy) <= 2:
                    img[(y + dy) % N, (x + dx) % N] *= 0.72 if abs(dx) + abs(dy) < 2 else 0.86
    if plank:
        for y0 in range(0, N, 8):                          # boards of 25 cm: a dark seam under a light edge, butt joints
            img[y0] *= 0.62
            img[(y0 + 7) % N] *= 1.08
            img[y0:y0 + 8] *= rng.uniform(0.92, 1.06)
            for _ in range(2):
                x = int(rng.integers(0, N))
                img[y0 + 1:y0 + 8, x] *= 0.68
                for yy in (y0 + 2, y0 + 5):                # nails
                    img[yy, (x + 2) % N] = hexc("#3a3632")
                    img[yy, (x - 2) % N] = hexc("#3a3632")
    return img


def tex_wood_end(rng):
    cols = pal("#c08a4a", "#b27c40", "#cf9a58", "#a57038")
    yy, xx = np.mgrid[0:N, 0:N]
    # rings in cells of 16 texels (a 50 cm log end tiles twice; beams take a part)
    cx, cy = (xx % 16) - 7.5, (yy % 16) - 7.5
    r = np.hypot(cx, cy) + 1.5 * smooth(rng, 8.0)
    idx = (r.astype(int) % 2) + (rng.random((N, N)) < 0.15) * 2
    img = cols[np.clip(idx, 0, 3)]
    return img * (0.94 + 0.1 * rng.random((N, N)))[..., None]


def tex_bark(rng):
    cols = pal("#5d432b", "#6a4d31", "#4f3824", "#75573a", "#443020", "#63503c")
    w = np.array([0.28, 0.22, 0.2, 0.1, 0.12, 0.08])
    img = np.transpose(grain_rows(rng, cols, w, run=(4, 12)), (1, 0, 2)).copy()      # the grain upright
    img = img * (0.90 + 0.2 * smooth(rng, 14.0))[..., None]
    for _ in range(60):                                     # furrows
        x, y = rng.integers(0, N, 2)
        for k in range(int(rng.integers(4, 12))):
            img[(y + k) % N, x] *= 0.66
    mossy = (smooth(rng, 22.0) > 0.66) & (rng.random((N, N)) < 0.5)
    img[mossy] = pal("#6f8f2c", "#84a836", "#5c7a26")[rng.integers(0, 3, mossy.sum())] * 0.85
    return img


def tex_tile(rng):
    # clay tiles: rows of 8 texels (25 cm), each tile 8 wide, every other row half a tile over; a round lower edge in
    # shade, a light upper edge
    cols = pal("#b3523a", "#c25f41", "#a04632", "#cf6d4a", "#8f3d2c", "#b86246", "#9c5440")
    img = np.zeros((N, N, 3), np.float32)
    for row in range(N // 8):
        off = 4 if row % 2 else 0
        for i in range(N // 8):
            c = cols[rng.choice(7, p=[0.26, 0.2, 0.16, 0.08, 0.1, 0.12, 0.08])] * rng.uniform(0.93, 1.06)
            for dy in range(8):
                for dx in range(8):
                    x = (i * 8 + dx + off) % N
                    y = row * 8 + dy
                    f = 1.0 + 0.05 * (rng.random() - 0.5)
                    if dy == 0:
                        f *= 0.60 if dx not in (0, 7) else 0.48          # the lower edge's shade (its corners deeper)
                    elif dy == 1:
                        f *= 0.86
                    elif dy == 7:
                        f *= 1.10
                    if dx == 0:
                        f *= 0.66
                    elif dx == 7:
                        f *= 0.90
                    img[y, x] = c * f
    return img


def tex_leaves(rng):
    # oak leaves: a dark ground of shade with clusters of leaves over it, lighter towards their upper left
    cols = pal("#2c5c18", "#3b7420", "#4b8a26", "#5f9f2e", "#76b436", "#234a14")
    img = cols[clumps(rng, [0.34, 0.3, 0.14, 0.04, 0.0, 0.18], 2, own=0.2)]
    for _ in range(620):
        x, y = rng.integers(0, N, 2)
        w, h = int(rng.choice([2, 2, 3])), int(rng.choice([2, 2, 3]))
        c = int(rng.choice([2, 3, 4], p=[0.45, 0.38, 0.17]))
        for dy in range(h):
            for dx in range(w):
                if (dx in (0, w - 1)) and (dy in (0, h - 1)) and w * h > 4:
                    continue
                k = c + (1 if (dy == h - 1 and dx == 0 and c < 4) else 0)
                img[(y + dy) % N, (x + dx) % N] = cols[k]
        img[(y - 1) % N, (x + 1) % N] = cols[5]
    return img * (0.92 + 0.14 * smooth(rng, 20.0))[..., None]


# ------------------------------------------------------------------ the detailed trees' own (Tools/redesign/rdtrees.py)
# (owner, 11 Dec 2026: the blossoms and the pines to the detail of the game's broadleaf trees. The crowns' cubes are
# tinted by their shade a cube; these give the pixels inside a cube. `rdtex.py --trees` writes only these four.)
def tex_blossom(rng):
    """Cherry blossom: a ground of shadowed pink between the flowers, five-petal flowers in pinks and near whites
    (lighter to their upper left, a deep pink eye), a few green leaves showing through."""
    ground = pal("#b0607f", "#c4718f", "#9a506d", "#d1839f", "#a85a78")
    img = ground[clumps(rng, [0.3, 0.26, 0.16, 0.14, 0.14], 2, own=0.25)]
    leaf = pal("#6f9a3c", "#5a8530", "#86b04a", "#4c7429")
    for _ in range(70):                                      # leaves under the flowers
        x, y = rng.integers(0, N, 2)
        w, h = int(rng.choice([2, 3])), int(rng.choice([2, 2, 3]))
        c = leaf[int(rng.integers(0, 4))]
        for dy in range(h):
            for dx in range(w):
                if (dx in (0, w - 1)) and (dy in (0, h - 1)) and w * h > 4 and rng.random() < 0.6:
                    continue
                img[(y + dy) % N, (x + dx) % N] = c * (1.06 if dy == h - 1 else 0.96)
    petals = pal("#f6bfd1", "#fbd6e2", "#fff0f4", "#f2a8c1", "#ea93b3", "#fde4ec")
    for _ in range(1100):
        x, y = rng.integers(0, N, 2)
        c = petals[rng.choice(6, p=[0.24, 0.2, 0.12, 0.18, 0.12, 0.14])]
        big = rng.random() < 0.35
        pts = [(0, 0), (1, 0), (-1, 0), (0, 1), (0, -1)] + ([(1, 1), (-1, 1), (1, -1), (-1, -1)] if big else [])
        for (dx, dy) in pts:
            f = 1.0 + 0.06 * (dy - dx)                       # (lighter to the upper left)
            img[(y + dy) % N, (x + dx) % N] = np.minimum(c * f, 255)
        if rng.random() < 0.55:
            img[y % N, x % N] = hexc("#d9668a") if rng.random() < 0.7 else hexc("#e8c36a")
        if rng.random() < 0.5:                               # a petal's shade under it
            img[(y - 2) % N, x % N] = img[(y - 2) % N, x % N] * 0.8
    return img * (0.93 + 0.12 * smooth(rng, 22.0))[..., None]


def tex_needles(rng):
    """Pine needles: a dark ground of shade, sprays drooping from a twig (needles in a herringbone, 1 texel wide),
    mid greens with light tips; the sprays overlap as the boughs do."""
    ground = pal("#2a5530", "#315e32", "#386633", "#2c5631")
    img = ground[clumps(rng, [0.3, 0.3, 0.2, 0.2], 2, own=0.3)]
    mids = pal("#3a7234", "#46823b", "#519045", "#5c9c48")
    tips = pal("#78b452", "#8cc45c", "#a0d066")
    for _ in range(640):
        x, y = rng.integers(0, N, 2)
        L = int(rng.integers(5, 10))
        dx = int(rng.choice([-1, 1]))
        shade = rng.uniform(0.85, 1.08)
        for k in range(L):                                   # the twig runs out and droops
            tx, ty = x + dx * k, y - (k // 3)
            img[ty % N, tx % N] = mids[0] * (0.62 if k < 2 else 1.0) * shade
            if k % 2 == 0 and k > 0:                         # a pair of needles, slanting down and outwards
                for s in (-1, 1):
                    for j in (1, 2):
                        c = (tips[int(rng.integers(0, 3))] if (j == 2 and rng.random() < 0.55) else mids[int(rng.integers(1, 4))]) * shade
                        img[(ty + s * j - (j // 2)) % N, (tx + dx * (j // 2)) % N] = c
    return img * (0.92 + 0.14 * smooth(rng, 20.0))[..., None]


def tex_pinebark(rng):
    """A pine's bark: irregular upright plates in red and orange browns, each lighter to its top and left, cracked
    apart by dark fissures, flaking."""
    plate = pal("#8a4f2e", "#9b5a33", "#a8673b", "#7a4428", "#b4733f", "#8f5a3a")
    img = np.zeros((N, N, 3), np.float32)
    x = 0
    widths = []
    while x < N:
        w = int(rng.integers(6, 13))
        w = min(w, N - x) if N - x - w >= 5 else N - x
        widths.append((x, w))
        x += w
    for (x0, w) in widths:
        y = int(rng.integers(0, 20))
        end = y + N
        while y < end:
            h = int(rng.integers(10, 26))
            c = plate[rng.choice(6, p=[0.22, 0.22, 0.16, 0.14, 0.1, 0.16])] * rng.uniform(0.9, 1.08)
            jag = int(rng.integers(-1, 2))
            for dy in range(h):
                for dx in range(w):
                    f = 1.0 + 0.10 * (dy / max(1, h - 1)) - 0.08 * (dx / max(1, w - 1))
                    edge = dx == 0 or dy == 0 or (dx == w - 1 and rng.random() < 0.5)
                    col = hexc("#2c1a10") if edge else c * f
                    if dx == 1 and not edge:
                        col = c * 1.12                          # (the plate's lit edge)
                    img[(y + dy) % N, (x0 + dx + (jag if dy > h // 2 else 0)) % N] = col
            y += h
    flakes = (rng.random((N, N)) < 0.07)
    img[flakes] *= 0.82
    return img * (0.92 + 0.14 * smooth(rng, 18.0))[..., None]


def tex_cherrybark(rng):
    """A cherry's bark: glossy red-brown in bands across the trunk, rows of pale lenticels (short dashes across),
    silver-grey patches, a few dark cracks up it."""
    cols = pal("#5e342a", "#6b3c2f", "#553026", "#774535", "#4b2a22")
    img = cols[clumps(rng, [0.28, 0.24, 0.2, 0.14, 0.14], 2, own=0.2)]
    for y in range(0, N, 4):                                 # bands across (v is up a trunk)
        img[y:y + 4] *= rng.uniform(0.9, 1.08)
    silver = (smooth(rng, 18.0) > 0.62) & (rng.random((N, N)) < 0.75)
    img[silver] = img[silver] * 0.55 + hexc("#8d7f78") * 0.45
    for _ in range(240):                                     # lenticels
        x, y = rng.integers(0, N, 2)
        L = int(rng.integers(3, 7))
        c = pal("#a8836c", "#b8957c", "#94725e")[int(rng.integers(0, 3))]
        for k in range(L):
            img[y % N, (x + k) % N] = c
        for k in range(L):
            img[(y - 1) % N, (x + k) % N] *= 0.78
    for _ in range(14):                                      # cracks up the trunk
        x, y = rng.integers(0, N, 2)
        for k in range(int(rng.integers(6, 16))):
            img[(y + k) % N, (x + (k // 5)) % N] *= 0.6
    return img * (1.12 + 0.14 * smooth(rng, 24.0))[..., None]                 # (lighter: under the crown it is in shade)


def tex_metal(rng):
    cols = pal("#4c4a50", "#56545a", "#434147", "#5f5d63")
    img = cols[clumps(rng, [0.4, 0.25, 0.25, 0.1], 2, own=0.2)]
    rust = (smooth(rng, 14.0) > 0.68) & (rng.random((N, N)) < 0.5)
    img[rust] = pal("#6b4a36", "#7a5238")[rng.integers(0, 2, rust.sum())]
    return img


def tex_rope(rng):
    cols = pal("#c2a060", "#ad8a4c", "#d4b676", "#96763e")
    yy, xx = np.mgrid[0:N, 0:N]
    idx = ((xx + yy * 2) // 2) % 4
    return cols[idx] * (0.95 + 0.1 * rng.random((N, N)))[..., None]


def tex_glow(rng):
    # lamp glass: amber panes, hotter in the middle of every 8 x 8 pane
    yy, xx = np.mgrid[0:N, 0:N]
    cx, cy = np.abs((xx % 8) - 3.5), np.abs((yy % 8) - 3.5)
    d = np.maximum(cx, cy)
    cols = pal("#ffe08a", "#ffc552", "#fca832", "#e88a22")
    return cols[np.clip((d * 0.9).astype(int), 0, 3)]


# ---------------------------------------------------------------------------------------------- the plant cards
def _put(img, a, x, y, c):
    if 0 <= x < img.shape[1] and 0 <= y < img.shape[0]:
        img[y, x] = c
        a[y, x] = 1.0


def plants(rng):
    """4 x 4 cells of 32 x 32 (1 m x 1 m; a plant's root at the bottom middle of its cell). Row 0 is the TOP row of the
    atlas here (cells are named (column, row from the top)); inside a cell y = 0 is the ground."""
    C = 32
    img = np.zeros((N, N, 3), np.float32)
    a = np.zeros((N, N), np.float32)
    green = pal("#4c8424", "#5f9a2c", "#76b236", "#8cc63e", "#3d6e1e")
    dry = pal("#a9a04a", "#c2b65a")

    def cell(col, row):
        x0, y0 = col * C, N - (row + 1) * C                 # (the array's row 0 is the bottom)
        return img[y0:y0 + C, x0:x0 + C], a[y0:y0 + C, x0:x0 + C]

    def blade(I, A, x, h, lean, c, tipc=None):
        fx = float(x)
        for k in range(h):
            col = c if (tipc is None or k < h - 2) else tipc
            _put(I, A, int(round(fx)), k, col * (0.78 + 0.22 * k / max(1, h - 1)))
            fx += lean * (0.4 + k / max(1.0, h))

    # (0,0) (1,0) (2,0): short grass tufts, 9 to 14 texels high
    for col, (n, hh) in enumerate(((9, (5, 11)), (11, (6, 14)), (7, (4, 9)))):
        I, A = cell(col, 0)
        for _ in range(n):
            blade(I, A, 16 + rng.integers(-7, 8), int(rng.integers(*hh)), rng.uniform(-0.45, 0.45), green[rng.integers(0, 4)], green[3])
    # (3,0) (0,1): tall grass, to 28 texels, straw tips
    for (col, row) in ((3, 0), (0, 1)):
        I, A = cell(col, row)
        for _ in range(12):
            blade(I, A, 16 + rng.integers(-8, 9), int(rng.integers(14, 29)), rng.uniform(-0.35, 0.35), green[rng.integers(0, 3)], dry[rng.integers(0, 2)])
    # (1,1) (2,1): fern fronds: a rib up the middle, pinnae either side, shorter towards the tip
    for (col, row, L) in ((1, 1, 30), (2, 1, 24)):
        I, A = cell(col, row)
        for k in range(L):
            t = k / float(L)
            half = int(round((1.0 - t) ** 0.8 * (7.0 if L > 26 else 5.5) * (0.35 + 0.65 * min(1.0, t * 5.0))))
            _put(I, A, 16, k, green[4])
            if k % 2 == 0:
                continue
            for d in range(1, half + 1):
                c = green[1 + (d + k // 2) % 3] * (0.86 + 0.14 * d / max(1, half))
                up = d // 3
                _put(I, A, 16 - d, k + up, c)
                _put(I, A, 16 + d, k + up, c)
    # (3,1) (0,2): bluebells: arching stems hung with bells
    blue = pal("#4a5fd0", "#6278e8", "#3848b0", "#8a9cf4")
    for (col, row, n) in ((3, 1, 3), (0, 2, 4)):
        I, A = cell(col, row)
        for s in range(n):
            x = 16 + (s - n / 2.0 + 0.5) * 6 + rng.integers(-1, 2)
            h = int(rng.integers(12, 20))
            fx = float(x)
            lean = rng.choice([-1, 1]) * 0.22
            for k in range(h):
                _put(I, A, int(round(fx)), k, green[1] * (0.85 + 0.15 * k / h))
                if k > h * 0.45 and k % 2 == 0:
                    side = 1 if lean > 0 else -1
                    bx = int(round(fx)) + side
                    _put(I, A, bx, k, blue[rng.integers(0, 2)])
                    _put(I, A, bx, k - 1, blue[rng.integers(0, 3)])
                    _put(I, A, bx + side, k - 1, blue[2])
                    _put(I, A, bx, k + 1 if rng.random() < 0.3 else k, blue[3])
                fx += lean * (k / float(h)) * 2.0
            for bx in (-2, 2):                                  # leaves at the foot
                blade(I, A, x + bx, int(rng.integers(4, 8)), bx * 0.2, green[rng.integers(0, 3)])
    # (1,2) (2,2): poppies: a thin stem, a red flower of 5 x 4 with a dark heart
    red = pal("#d83a22", "#ee5030", "#b02a1a", "#2a1c18")
    for (col, row, n) in ((1, 2, 2), (2, 2, 3)):
        I, A = cell(col, row)
        for s in range(n):
            x = int(16 + (s - n / 2.0 + 0.5) * 8 + rng.integers(-1, 2))
            h = int(rng.integers(11, 19))
            for k in range(h):
                _put(I, A, x + (1 if (k > h * 0.6 and s % 2) else 0), k, green[0 if k % 3 else 1])
            fx = x + (1 if s % 2 else 0)
            for dy in range(4):
                for dx in range(-2, 3):
                    if (abs(dx) == 2 and dy in (0, 3)):
                        continue
                    c = red[1] if dy >= 2 else red[0]
                    if abs(dx) == 2 or dy == 0:
                        c = red[2] if rng.random() < 0.6 else red[0]
                    _put(I, A, fx + dx, h + dy, c)
            _put(I, A, fx, h + 2, red[3])
            blade(I, A, x - 2, int(rng.integers(3, 7)), -0.3, green[1])
            blade(I, A, x + 2, int(rng.integers(3, 7)), 0.3, green[2])
    # (3,2) (0,3): white flowers: spikes of white bells (foxglove-like), cream hearts
    white = pal("#f6f2e4", "#e4dfcc", "#fffdf2", "#e9d98c")
    for (col, row, n) in ((3, 2, 2), (0, 3, 3)):
        I, A = cell(col, row)
        for s in range(n):
            x = int(16 + (s - n / 2.0 + 0.5) * 7 + rng.integers(-1, 2))
            h = int(rng.integers(15, 26))
            for k in range(h):
                _put(I, A, x, k, green[1] * (0.85 + 0.15 * k / h))
                if k > h * 0.4:
                    w = 2 if k < h - 3 else 1
                    for dx in range(-w, w + 1):
                        if dx == 0:
                            continue
                        if (k + dx) % 2 == 0:
                            _put(I, A, x + dx, k, white[rng.integers(0, 3)])
                    if k % 3 == 0:
                        _put(I, A, x + (1 if k % 2 else -1), k, white[3])
            _put(I, A, x, h, white[2])
            blade(I, A, x - 2, int(rng.integers(4, 8)), -0.35, green[2])
            blade(I, A, x + 3, int(rng.integers(4, 8)), 0.35, green[1])
    # (1,3): a bush's leaf card (a ragged square of leaves); (2,3): a hanging vine (root at the TOP of its cell)
    I, A = cell(1, 3)
    lt = tex_leaves(rng)[:C, :C]
    m = smooth(np.random.default_rng(5), 8.0, C) > 0.36
    yy, xx = np.mgrid[0:C, 0:C]
    m &= np.hypot((xx - 15.5) / 15.0, (yy - 14.0) / 15.0) < 1.0
    I[m] = lt[m] * 1.15
    A[m] = 1.0
    I, A = cell(2, 3)
    for s in range(6):
        x = int(rng.integers(4, 28))
        L = int(rng.integers(10, 30))
        fx = float(x)
        for k in range(L):
            y = C - 1 - k
            _put(I, A, int(round(fx)), y, green[4] if k % 4 else green[1])
            if k % 3 == 1:
                side = rng.choice([-1, 1])
                _put(I, A, int(round(fx)) + side, y, green[rng.integers(1, 4)])
                _put(I, A, int(round(fx)) + side, y - 1, green[rng.integers(0, 3)])
            fx += rng.uniform(-0.3, 0.3)
    # (3,3): a small weed / clover patch (low)
    I, A = cell(3, 3)
    for _ in range(26):
        x, y = int(rng.integers(5, 27)), int(rng.integers(0, 5))
        c = green[rng.integers(1, 4)]
        _put(I, A, x, y, c)
        _put(I, A, x + 1, y, c * 0.9)
        _put(I, A, x, y + 1, c * 1.08)
    return img, a


def clouds(rng):
    """Four soft pixel cumulus, each 128 x 64 (the texture is 256 x 128): heaped puffs, white tops, a blue-grey base,
    a soft edge of a few steps (so they read as pixel art and as soft)."""
    W, H = 256, 128
    img = np.zeros((H, W, 3), np.float32)
    al = np.zeros((H, W), np.float32)
    for q in range(4):
        x0, y0 = (q % 2) * 128, (q // 2) * 64
        yy, xx = np.mgrid[0:64, 0:128]
        dens = np.zeros((64, 128))
        n = int(rng.integers(7, 12))
        for _ in range(n):
            cx = rng.uniform(26, 102)
            r = rng.uniform(9, 19) * (1.0 - 0.5 * abs(cx - 64) / 64.0)
            cy = 12 + r * rng.uniform(0.55, 0.9)
            d = np.hypot((xx - cx) / (r * 1.25), (yy - cy) / r)
            dens = np.maximum(dens, np.clip(1.25 - d, 0, 1))
        dens *= np.clip((yy - 5) / 5.0, 0, 1)                    # a flat base
        dens += (smooth(rng, 10.0, 128)[:64] - 0.5) * 0.22
        alpha = np.clip((dens - 0.16) * 3.2, 0, 1)
        alpha = np.round(alpha * 5.0) / 5.0                      # steps: the pixel look
        top = np.clip((yy - 8) / 40.0, 0, 1)
        shade = 0.72 + 0.28 * np.clip(top + (dens - 0.5) * 0.5, 0, 1)
        shade = np.round(shade * 9.0) / 9.0
        col = np.stack([shade * 255, shade * 255, np.clip(shade * 1.04, 0, 1) * 255], axis=-1)
        col[..., 0] *= 0.94 + 0.06 * shade
        img[y0:y0 + 64, x0:x0 + 128] = col
        al[y0:y0 + 64, x0:x0 + 128] = alpha
    # 2-texel blocks: chunkier pixels at the size they are seen
    img = img.reshape(H // 2, 2, W // 2, 2, 3).mean(axis=(1, 3)).repeat(2, axis=0).repeat(2, axis=1)
    al = al.reshape(H // 2, 2, W // 2, 2).mean(axis=(1, 3)).repeat(2, axis=0).repeat(2, axis=1)
    return img, al


def tex_bank(rng):
    """The side of a grass bank (a riser of the ground, a step's face under the turf): soil with roots and small stones
    under the turf, layered earth and stone deeper down. Row 0 of the ARRAY is the bottom; the material reads it from
    the TOP down (v 0 at the face's top edge, a texel a texel), so the top rows are what lies under the grass lip."""
    cols = pal("#6e4a2c", "#7a5433", "#62412a", "#845d3a", "#58391f", "#735036")
    img = cols[clumps(rng, [0.28, 0.24, 0.18, 0.10, 0.10, 0.10], 2, own=0.28)]
    img = img * (0.9 + 0.18 * smooth(rng, 18.0))[..., None]
    top = np.arange(N)[::-1][:, None] * np.ones((1, N))          # texels from the top edge (row N-1 is the top)
    # deeper: strata of paler earth and grey stone, wavering bands
    wav = (smooth(rng, 40.0, octaves=2) - 0.5) * 6.0
    band = np.floor((top + wav) / 7.0)
    stone = pal("#8f897d", "#a09a8c", "#7e786d", "#b0a99a")
    sb = (np.abs(np.sin(band * 12.9898) * 43758.5453) % 1.0)
    deep = np.clip((top - 40.0) / 30.0, 0.0, 1.0)
    st = (sb > 0.55) & (smooth(rng, 7.0) > 0.42 + 0.3 * (1.0 - deep)) & (deep > 0.05)
    img = np.where(st[..., None], stone[rng.integers(0, 4, (N, N))] * (0.9 + 0.12 * smooth(rng, 10.0))[..., None], img)
    pale = (sb < 0.2) & (deep > 0.3)
    img[pale] *= np.array([1.12, 1.08, 1.02])
    # small stones in the soil, a shade under each
    grit = pal("#b9b2a2", "#a39c8e", "#cbc4b3", "#8e887c")
    for _ in range(150):
        x, y = rng.integers(0, N, 2)
        w = int(rng.choice([1, 1, 2]))
        for dx in range(w):
            img[y, (x + dx) % N] = grit[rng.integers(0, 4)]
            img[(y - 1) % N, (x + dx) % N] *= 0.72
    # roots: thin pale and dark threads hanging from the turf through the upper soil
    for _ in range(46):
        x = int(rng.integers(0, N))
        y = N - 1 - int(rng.integers(0, 3))
        c = pal("#a68a62", "#3f2a18", "#8c7350")[rng.choice(3, p=[0.45, 0.35, 0.2])]
        for _ in range(int(rng.integers(6, 30))):
            img[y % N, x % N] = c
            y -= 1
            if rng.random() < 0.3:
                x += int(rng.choice([-1, 1]))
            if N - 1 - y > 44:
                break
    # a darker band right under the turf (its shade and the humus)
    img *= (1.0 - 0.22 * np.clip(1.0 - top / 5.0, 0, 1))[..., None]
    return img


def tex_pathbank(rng):
    """The edge of a worn path where it steps: packed earth with gravel, pressed lighter near the top."""
    img = tex_dirt(rng, True) * 0.86
    stones = pal("#b5b0a5", "#a29d93", "#c4bfb3", "#8f8a81", "#b3a58c")
    for _ in range(420):
        x, y = rng.integers(0, N, 2)
        w = int(rng.choice([1, 2, 2]))
        c = stones[rng.integers(0, len(stones))] * rng.uniform(0.9, 1.05)
        for dx in range(w):
            img[y, (x + dx) % N] = c
            img[(y - 1) % N, (x + dx) % N] *= 0.72
    top = np.arange(N)[::-1][:, None] * np.ones((1, N))
    img *= (0.92 + 0.12 * np.clip(1.0 - top / 6.0, 0, 1))[..., None]
    return img


def main(argv):
    rng = lambda s: np.random.default_rng(s)
    if "--bank" in argv:                                      # (only the ground's side textures: the others stay as they are)
        save("bank", tex_bank(rng(23)))
        save("pathbank", tex_pathbank(rng(24)))
        print("textures: bank, pathbank")
        return
    if "--trees" in argv:                                     # (only the detailed trees' own: the others stay as they are)
        for name, fn, seed in (("blossom", tex_blossom, 31), ("needles", tex_needles, 32), ("pinebark", tex_pinebark, 33), ("cherrybark", tex_cherrybark, 34)):
            save(name, fn(rng(seed)))
        print("textures: blossom, needles, pinebark, cherrybark")
        return
    made = {}
    made["stone"] = save("stone", tex_stone(rng(1)))
    made["stone_dark"] = save("stone_dark", tex_stone(rng(2), True))
    made["dirt"] = save("dirt", tex_dirt(rng(3)))
    made["path"] = save("path", tex_dirt(rng(4), True))
    made["gravel"] = save("gravel", tex_gravel(rng(5)))
    made["cobble"] = save("cobble", tex_cobble(rng(6)))
    made["grass"] = save("grass", tex_grass(rng(7)))
    made["moss"] = save("moss", tex_moss(rng(8)))
    made["wood"] = save("wood", tex_wood(rng(9)))
    made["plank"] = save("plank", tex_wood(rng(10), True))
    made["wood_end"] = save("wood_end", tex_wood_end(rng(11)))
    made["bark"] = save("bark", tex_bark(rng(12)))
    made["tile"] = save("tile", tex_tile(rng(13)))
    made["leaves"] = save("leaves", tex_leaves(rng(14)))
    made["metal"] = save("metal", tex_metal(rng(15)))
    made["rope"] = save("rope", tex_rope(rng(16)))
    made["glow"] = save("glow", tex_glow(rng(17)))
    made["bank"] = save("bank", tex_bank(rng(23)))
    made["pathbank"] = save("pathbank", tex_pathbank(rng(24)))
    r21 = rng(21)                                             # paint: a plain face for tinted detail voxels (flowers): the colour is the tint
    made["paint"] = save("paint", pal("#f4f4f4", "#ffffff", "#e9e9e9")[clumps(r21, [0.5, 0.3, 0.2], 2, own=0.3)])
    for name, fn, seed in (("blossom", tex_blossom, 31), ("needles", tex_needles, 32), ("pinebark", tex_pinebark, 33), ("cherrybark", tex_cherrybark, 34)):
        made[name] = save(name, fn(rng(seed)))
    pi, pa = plants(rng(18))
    save("plants", pi, pa)
    ci, ca = clouds(rng(19))
    save("cloud", ci, ca)
    # cloudmap: where the drifting cloud shadows fall: blocky shapes, 64 x 64 texels of 8 m (a tile is 512 m), a third covered,
    # two steps of shade at their edges
    cm = smooth(rng(22), 10.0, 64, 2)
    cm = np.where(cm > 0.56, 1.0, np.where(cm > 0.53, 0.5, 0.0))
    Image.fromarray((np.dstack([cm, cm, cm]) * 255).astype(np.uint8), "RGB").save(os.path.join(OUT, "T_RD_cloudmap.png"))
    r = rng(20)
    noise = r.random((N, N, 4))
    noise[..., 3] = np.repeat(np.repeat(r.random((N // 4, N // 4)), 4, axis=0), 4, axis=1)     # A: clumps of 4 texels
    Image.fromarray((noise * 255).astype(np.uint8), "RGBA").save(os.path.join(OUT, "T_RD_noise.png"))
    if "--sheet" in argv:
        names = list(made)
        sheet = Image.new("RGB", (6 * 264 + 8, 3 * 264 + 8 + 264), (24, 24, 24))
        for i, n in enumerate(names):
            sheet.paste(Image.fromarray(made[n]).resize((256, 256), Image.NEAREST), (8 + (i % 6) * 264, 8 + (i // 6) * 264))
        pl = Image.open(os.path.join(OUT, "T_RD_plants.png")).resize((512, 512), Image.NEAREST)
        bg = Image.new("RGBA", pl.size, (60, 60, 60, 255))
        sheet.paste(Image.alpha_composite(bg, pl).convert("RGB").resize((256, 256), Image.NEAREST), (8, 8 + 3 * 264))
        cl = Image.open(os.path.join(OUT, "T_RD_cloud.png"))
        bg = Image.new("RGBA", cl.size, (90, 140, 220, 255))
        sheet.paste(Image.alpha_composite(bg, cl).convert("RGB").resize((512, 256), Image.NEAREST), (8 + 264, 8 + 3 * 264))
        prev = os.path.join(OUT, "..", "Previews")
        os.makedirs(prev, exist_ok=True)
        sheet.save(os.path.join(prev, "textures.png"))
    print("textures: %d + plants, cloud, noise in %s" % (len(made), os.path.normpath(OUT)))


if __name__ == "__main__":
    main(sys.argv[1:])
