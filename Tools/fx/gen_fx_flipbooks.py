#!/usr/bin/env python3
"""Paints the flipbooks of the effects library's soft sprites (the owner, 2026-12-03: "the niagara effects dont have to
be blocky they can look more realistic"): noise-made, nothing downloaded.

    Tools/.venv/Scripts/python -I Tools/fx/gen_fx_flipbooks.py <out dir> [preview]

  T_FX_Fire.png    8 x 8 frames of 128 px, grey: the HEAT of one lick of flame over its life (a hot teardrop that
                   stretches upward, tears into tongues and goes out). M_FX_Fire turns heat into colour (white-yellow
                   core, orange, deep red edges) and plays the frames by the particle's age.
  T_FX_Smoke.png   8 x 8 frames of 128 px: one puff billowing over its life. RGB: its shading, lit from above (grey);
                   A: how dense it is. M_FX_Smoke tints it (soot, dust, spray) and plays the frames by age.
`preview` also writes <name>_preview.png: every eighth frame as the materials would colour it.

Then Tools/ue/build_fx_materials.py imports them to /Game/FX/vfx/Tex.
"""
import os
import sys

import numpy as np
from PIL import Image

N = 8           # frames a side
S = 128         # px a frame


def _fade(t):
    return t * t * t * (t * (t * 6 - 15) + 10)


class Perlin3:
    def __init__(self, seed):
        rng = np.random.default_rng(seed)
        self.perm = np.concatenate([rng.permutation(256)] * 3)
        g = rng.normal(size=(256, 3))
        self.grad = g / np.linalg.norm(g, axis=1, keepdims=True)

    def __call__(self, x, y, z):
        xi, yi, zi = np.floor(x).astype(int), np.floor(y).astype(int), np.floor(z).astype(int)
        xf, yf, zf = x - xi, y - yi, z - zi
        u, v, w = _fade(xf), _fade(yf), _fade(zf)
        xi, yi, zi = xi & 255, yi & 255, zi & 255
        out = 0.0
        for dx in (0, 1):
            for dy in (0, 1):
                for dz in (0, 1):
                    h = self.perm[self.perm[self.perm[xi + dx] + yi + dy] + zi + dz]
                    g = self.grad[h]
                    d = g[..., 0] * (xf - dx) + g[..., 1] * (yf - dy) + g[..., 2] * (zf - dz)
                    out = out + d * (u if dx else 1 - u) * (v if dy else 1 - v) * (w if dz else 1 - w)
        return out * 1.6        # about -1 .. 1


def fbm(p, x, y, z, octaves=4, gain=0.5, lac=2.0):
    a, s, f = 1.0, 0.0, 1.0
    tot = 0.0
    for _ in range(octaves):
        s = s + a * p(x * f, y * f, z * f)
        tot += a
        a *= gain
        f *= lac
    return s / tot


def billow(p, x, y, z, octaves=4):
    """Puffy lobes: 1 - |noise|, summed."""
    a, s, f, tot = 1.0, 0.0, 1.0, 0.0
    for _ in range(octaves):
        s = s + a * (1.0 - np.abs(p(x * f, y * f, z * f)) * 1.7)
        tot += a
        a *= 0.5
        f *= 2.05
    return s / tot


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0.0, 1.0)
    return t * t * (3 - 2 * t)


def grid():
    c = (np.arange(S) + 0.5) / S
    u, v = np.meshgrid(c * 2 - 1, 1 - c)        # u -1 .. 1 left to right, v 0 bottom .. 1 top
    return u, v


def window(u, v):
    """0 at the frame's edge, 1 a little inside: no frame bleeds into its neighbour."""
    e = np.minimum(np.minimum(u + 1, 1 - u) * 0.5, np.minimum(v, 1 - v))
    return smooth(0.015, 0.11, e)


def fire():
    p, q = Perlin3(11), Perlin3(12)
    u, v = grid()
    win = window(u, v)
    # the lick is a few tongues side by side: (offset across, how tall against the tallest, how wide, when it leads)
    tongues = [(0.0, 1.0, 1.0, 0.0), (-0.24, 0.72, 0.75, 1.9), (0.22, 0.80, 0.8, 4.1), (0.05, 0.55, 1.15, 5.3)]
    frames = []
    for k in range(N * N):
        t = k / (N * N - 1.0)
        # born low and round, it climbs and stretches, tears into tongues, and is gone
        rise = 0.06 + 0.20 * t
        tall = 0.26 + 0.52 * smooth(0.0, 0.45, t)      # its whole height
        wide = 0.34 * (0.8 + 0.4 * np.sin(np.pi * min(t * 1.2, 1.0)))
        # the air's wobble: sideways, more the higher, scrolling upward faster than the flame climbs
        wob = fbm(p, u * 1.6 + 7.0, v * 2.6 - t * 4.0, t * 2.0 + 3.0, 3) * (0.06 + 0.60 * v)
        uu = u + wob
        body = np.zeros_like(u)
        for ox, hs, ws, ph in tongues:
            hh = tall * hs * (0.82 + 0.18 * np.sin(t * 11.0 + ph))
            yy = (v - rise) / np.maximum(hh, 1e-4)             # 0 foot .. 1 tip
            # a tongue: widest a fifth of the way up, drawn out to a point
            prof = np.where(yy < 0.2, np.sqrt(np.clip(yy / 0.2, 0, 1)) * 0.9 + 0.1, np.clip((1 - yy) / 0.8, 0, 1) ** 1.25)
            b = 1.0 - np.abs(uu - ox * (1.0 - 0.5 * np.clip(yy, 0, 1))) / np.maximum(wide * ws * prof, 1e-4)
            body = np.maximum(body, np.clip(b, 0.0, 1.0) * (yy > -0.12) * (yy < 1) * smooth(-0.12, 0.06, yy))
        height = np.clip((v - rise) / tall, 0, 1)
        # tongues torn by noise that scrolls up: more toward the tips and the end of its life
        n = fbm(q, uu * 4.2, v * 3.6 - t * 6.5, t * 3.0, 4) * 0.5 + 0.5
        eat = 0.18 + 0.75 * height + 0.55 * t * t
        heat = np.clip(body * 1.7 - n * eat * 1.35, 0.0, 1.0) ** 0.8
        # hot at the foot, cooler up the lick; the whole thing kindles in the first frames and dies in the last
        heat = heat * (1.0 - 0.55 * height ** 0.8) * smooth(0.0, 0.07, t) * (1.0 - smooth(0.55, 1.0, t)) * win
        frames.append(heat)
    return frames


def smoke():
    q = Perlin3(22)
    rng = np.random.default_rng(5)
    u, v = grid()
    v2 = v * 2 - 1
    win = window(u, v)
    # the puff is a cluster of round lobes (a cauliflower): each has a place, a size, and a slow drift outward and up
    L = 16
    ang = rng.uniform(0, 2 * np.pi, L)
    dist = np.sqrt(rng.uniform(0.0, 1.0, L)) * 0.50
    rad = rng.uniform(0.22, 0.40, L)
    rad[:3] = (0.46, 0.42, 0.38)
    dist[:3] *= 0.4
    spin = rng.uniform(-0.5, 0.5, L)
    phase = rng.uniform(0, 6.28, L)
    frames = []
    for k in range(N * N):
        t = k / (N * N - 1.0)
        z = t * 1.2
        # (fine turbulence that carries the lobes' edges about, so they are not circles)
        wx = fbm(q, u * 2.2 + 3.0, v2 * 2.2, z + 9.0, 3) * 0.13
        wy = fbm(q, u * 2.2 - 5.0, v2 * 2.2 + 2.0, z + 4.0, 3) * 0.13
        x, y = u + wx, v2 + wy
        height = np.zeros_like(u)
        field = np.zeros_like(u)
        for i in range(L):
            a = ang[i] + spin[i] * t
            d = dist[i] * (0.72 + 0.34 * t)
            cx, cy = np.cos(a) * d, np.sin(a) * d + 0.05 * t
            r = rad[i] * (0.82 + 0.16 * t + 0.07 * np.sin(phase[i] + t * 5.0))
            rr = ((x - cx) ** 2 + (y - cy) ** 2) / (r * r)
            field += np.exp(-rr * 1.6)
            height = np.maximum(height, np.sqrt(np.clip(1.0 - rr, 0.0, 1.0)) * r)
        holes = 0.30 * smooth(0.4, 1.0, t) * (fbm(q, x * 2.4, y * 2.4, z * 1.5 + 20.0, 3) * 0.5 + 0.6)
        dens = smooth(0.18, 1.45, field - holes) * win
        # its shading: the lobes as a height, lit from above and a little to the left; hollows between lobes are darker
        h = height * 3.0 + 0.25 * np.minimum(field, 2.0)
        for _ in range(3):
            h = (h + np.roll(h, 1, 0) + np.roll(h, -1, 0) + np.roll(h, 1, 1) + np.roll(h, -1, 1)) / 5.0
        gy, gx = np.gradient(h)
        nx, ny, nz = -gx * S * 0.085, gy * S * 0.085, np.ones_like(h)        # (rows run downward: +gy is toward the bottom)
        ln = np.sqrt(nx * nx + ny * ny + nz * nz)
        lit = (nx * -0.30 + ny * 0.80 + nz * 0.52) / ln                    # the light: from above, a little left, toward us
        shade = 0.56 + 0.40 * np.clip(lit, -1, 1)
        shade = shade - 0.16 * smooth(0.9, 0.2, np.minimum(field, 2.0) - height * 2.0) * 0.0 + 0.08 * (v - 0.5)
        frames.append((np.clip(shade, 0.0, 1.0), dens))
    return frames


def sheet(frames):
    out = np.zeros((N * S, N * S), dtype=np.float64)
    for k, f in enumerate(frames):
        r, c = divmod(k, N)
        out[r * S:(r + 1) * S, c * S:(c + 1) * S] = f
    return out


def heat_ramp(h):
    """What M_FX_Fire makes of heat (for the preview): black, deep red, orange, yellow, near white."""
    stops = [(0.0, (0, 0, 0)), (0.18, (0.35, 0.02, 0.0)), (0.42, (1.0, 0.22, 0.01)), (0.68, (1.0, 0.62, 0.08)), (0.88, (1.0, 0.90, 0.45)), (1.0, (1.0, 1.0, 0.85))]
    out = np.zeros(h.shape + (3,))
    for (a, ca), (b, cb) in zip(stops, stops[1:]):
        m = (h >= a) & (h <= b)
        k = ((h - a) / (b - a))[m][:, None]
        out[m] = np.array(ca) * (1 - k) + np.array(cb) * k
    return out


def main(argv):
    out = argv[0] if argv else "."
    os.makedirs(out, exist_ok=True)
    f = fire()
    Image.fromarray((sheet(f) * 255 + 0.5).astype(np.uint8), "L").save(os.path.join(out, "T_FX_Fire.png"))
    s = smoke()
    rgb = (sheet([a for a, _ in s]) * 255 + 0.5).astype(np.uint8)
    a = (sheet([d for _, d in s]) * 255 + 0.5).astype(np.uint8)
    Image.fromarray(np.dstack([rgb, rgb, rgb, a]), "RGBA").save(os.path.join(out, "T_FX_Smoke.png"))
    if "preview" in argv:
        pick = list(range(0, N * N, 4))
        strip = np.concatenate([heat_ramp(f[k]) for k in pick], axis=1)
        Image.fromarray((np.clip(strip, 0, 1) ** (1 / 2.2) * 255).astype(np.uint8)).save(os.path.join(out, "T_FX_Fire_preview.png"))
        rows = []
        for bg, tint in (((0.30, 0.42, 0.22), (0.16, 0.15, 0.145)), ((0.30, 0.42, 0.22), (0.62, 0.52, 0.40))):
            cells = []
            for k in pick:
                sh, d = s[k]
                col = sh[..., None] * np.array(tint) * 1.9
                cells.append(col * d[..., None] + np.array(bg) * (1 - d[..., None]))
            rows.append(np.concatenate(cells, axis=1))
        Image.fromarray((np.clip(np.concatenate(rows, axis=0), 0, 1) ** (1 / 2.2) * 255).astype(np.uint8)).save(os.path.join(out, "T_FX_Smoke_preview.png"))
    print("flipbooks:", out)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
