#!/usr/bin/env python3
"""A small software renderer for the redesign's meshes: look at a prop or the whole plan without opening Unreal.

    rdpreview.render(meshes, cam, path)       meshes: [rdkit.Mesh]; cam: dict(pos, target, fov, size)
    rdpreview.sheet(names)                    a contact sheet of props: SourceArt/Redesign/Previews/props.png

A z-buffer in numpy: the pixel textures (nearest), the block's joint and arris from UV1 / UV2 and its moss as the
material M_RD_Block draws them, a sun and a sky term, no shadows. Good for shapes, proportions and the composition;
the light is Unreal's.
"""
import math
import os
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rdkit as K

TEXDIR = os.path.join(K.OUT, "Textures")
SLOT_TEX = dict(stone="stone", stone_dark="stone_dark", ore="stone", wood="wood", wood_dark="wood", plank="plank", wood_end="wood_end", bark="bark", tile="tile",
                leaves="leaves", metal="metal", rope="rope", glow="glow", paint="paint", plants="plants", ground="grass", ground_side="dirt", quarry_back="stone_dark",
                cloud="cloud", backdrop="grass", farleaf="leaves", blossom="blossom", needles="needles", pinebark="pinebark", cherrybark="cherrybark")
SLOT_TINT = dict(wood_dark=(0.62, 0.56, 0.5), ore=(0.85, 0.82, 0.8), glow=(1.6, 1.6, 1.6), farleaf=(0.9, 0.95, 0.9))
MOSSY = ("stone", "tile", "ore", "bark", "ground_side", "pinebark", "cherrybark")
_tex = {}


def tex(name):
    if name not in _tex:
        im = Image.open(os.path.join(TEXDIR, "T_RD_%s.png" % name)).convert("RGBA")
        _tex[name] = (np.asarray(im, np.float32)[::-1] / 255.0)
    return _tex[name]


def camera(pos, target, fov=60.0, size=(1280, 720)):
    pos, target = np.asarray(pos, np.float64), np.asarray(target, np.float64)
    f = target - pos
    f /= np.linalg.norm(f)
    r = np.cross(f, [0, 0, 1.0])
    r /= np.linalg.norm(r)
    u = np.cross(r, f)
    return dict(pos=pos, f=f, r=r, u=u, k=(size[0] * 0.5) / math.tan(math.radians(fov) * 0.5), size=size)


GROUND_LAYERS = ("moss", "dirt", "path", "gravel", "cobble")


def ground_color(g, wx, wy, tu, tv, noise):
    """The ground material's blend, as M_RD_Ground does it: g = dict(x0, y0, res, A (h, w, 4: dirt, path, gravel, cobble),
    B (h, w, 4: moss, lush, shade, -)); a layer wins a texel where its weight beats that texel's dither."""
    j = np.clip(((wx - g["x0"]) / g["res"]).astype(int), 0, g["A"].shape[1] - 1)
    i = np.clip(((wy - g["y0"]) / g["res"]).astype(int), 0, g["A"].shape[0] - 1)
    A, B = g["A"][i, j], g["B"][i, j]
    nz = noise[tv % 128, tu % 128]
    th = nz[..., 0] * 0.6 + nz[..., 3] * 0.4
    rgb = tex("grass")[tv, tu][..., :3] * (0.86 + 0.28 * B[..., 1])[..., None]
    for name, w in (("moss", B[..., 0]), ("dirt", A[..., 0]), ("path", A[..., 1]), ("gravel", A[..., 2]), ("cobble", A[..., 3])):
        pick = w > th * 0.92 + 0.04
        rgb = np.where(pick[..., None], tex(name)[tv, tu][..., :3], rgb)
    rgb = np.where((B[..., 3] * 0.6 > th)[..., None], np.array([0.20, 0.36, 0.11]), rgb)        # cover: flecks where ferns and flowers stand
    return rgb * (1.0 - 0.3 * B[..., 2])[..., None]


def render(meshes, cam, path=None, sun=(0.55, 0.45, 0.62), sky=(0.50, 0.62, 0.86), ground=None, bg=None):
    W, H = cam["size"]
    color = np.zeros((H, W, 3), np.float32)
    if bg is None:
        t = np.linspace(0, 1, H)[:, None]
        color[:] = (np.array(sky) * (1 - 0.35 * t) + 0.35 * t)[:, None, :] if False else np.array(sky)
        color[:] = np.array([0.56, 0.70, 0.92]) * (1.0 - 0.25 * t)[..., None] + np.array([0.9, 0.9, 0.85]) * (0.25 * t)[..., None]
    depth = np.full((H, W), 1e9, np.float32)
    sun = np.asarray(sun, np.float64)
    sun = sun / np.linalg.norm(sun)
    moss_t = tex("moss")
    noise = tex("noise")
    for m in meshes:
        for slot, quads in m.q.items():
            if not quads:
                continue
            tname = SLOT_TEX.get(slot, "stone")
            tx = tex(tname)
            th, tw = tx.shape[:2]
            stint = np.array(SLOT_TINT.get(slot, (1, 1, 1)), np.float32)
            is_card = slot in ("plants", "cloud")
            n = len(quads)
            P = np.array([q[0] for q in quads])                      # n 4 3
            Nn = np.array([q[1] for q in quads])
            U0 = np.array([q[2] for q in quads])
            U1 = np.array([q[3] for q in quads])
            U2 = np.array([q[4] for q in quads])
            C = np.array([q[5] for q in quads])
            rel = P - cam["pos"]
            z = rel @ cam["f"]
            x = rel @ cam["r"]
            y = rel @ cam["u"]
            ok = (z > 0.15).all(axis=1)
            if not is_card:
                ok &= ((P[:, 0] - cam["pos"]) * Nn).sum(axis=1) < 0
            sx = W * 0.5 + cam["k"] * x / np.maximum(z, 1e-3)
            sy = H * 0.5 - cam["k"] * y / np.maximum(z, 1e-3)
            ok &= (sx.max(axis=1) >= 0) & (sx.min(axis=1) < W) & (sy.max(axis=1) >= 0) & (sy.min(axis=1) < H)
            ok &= ((sx.max(axis=1) - sx.min(axis=1)) * (sy.max(axis=1) - sy.min(axis=1))) > 0.2
            lam = np.clip((Nn * sun).sum(axis=1), 0, 1)
            if is_card:
                lam = np.full(n, 0.75)
            light = 0.42 + 0.14 * np.clip(Nn[:, 2], -1, 1) + 0.62 * lam
            for i in np.nonzero(ok)[0]:
                for tri in ((0, 1, 2), (0, 2, 3)):
                    ax, ay, bx, by, cx, cy = sx[i, tri[0]], sy[i, tri[0]], sx[i, tri[1]], sy[i, tri[1]], sx[i, tri[2]], sy[i, tri[2]]
                    x0, x1 = max(0, int(math.floor(min(ax, bx, cx)))), min(W - 1, int(math.ceil(max(ax, bx, cx))))
                    y0, y1 = max(0, int(math.floor(min(ay, by, cy)))), min(H - 1, int(math.ceil(max(ay, by, cy))))
                    if x1 < x0 or y1 < y0:
                        continue
                    den = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
                    if abs(den) < 1e-9:
                        continue
                    px, py = np.meshgrid(np.arange(x0, x1 + 1) + 0.5, np.arange(y0, y1 + 1) + 0.5)
                    w0 = ((by - cy) * (px - cx) + (cx - bx) * (py - cy)) / den
                    w1 = ((cy - ay) * (px - cx) + (ax - cx) * (py - cy)) / den
                    w2 = 1.0 - w0 - w1
                    inside = (w0 >= 0) & (w1 >= 0) & (w2 >= 0)
                    if not inside.any():
                        continue
                    iz = np.array([1.0 / z[i, t] for t in tri])
                    q = w0 * iz[0] + w1 * iz[1] + w2 * iz[2]
                    zz = 1.0 / np.maximum(q, 1e-9)
                    sub = depth[y0:y1 + 1, x0:x1 + 1]
                    hit = inside & (zz < sub)
                    if not hit.any():
                        continue

                    def interp(A):
                        return (w0[..., None] * A[tri[0]] * iz[0] + w1[..., None] * A[tri[1]] * iz[1] + w2[..., None] * A[tri[2]] * iz[2]) * zz[..., None]

                    uv = interp(U0[i])
                    tu = (np.floor(uv[..., 0] * tw).astype(int)) % tw
                    tv = (np.floor(uv[..., 1] * th).astype(int)) % th
                    texel = tx[tv, tu]
                    if is_card:
                        hit &= texel[..., 3] > 0.5
                        if not hit.any():
                            continue
                    col = interp(C[i])
                    rgb = texel[..., :3] * col[..., :3] * stint
                    if slot == "ground" and ground is not None:
                        wp = interp(P[i])
                        gu = np.floor(wp[..., 0] * K.TEXELS).astype(int) % 128
                        gv = np.floor(wp[..., 1] * K.TEXELS).astype(int) % 128
                        rgb = ground_color(ground, wp[..., 0], wp[..., 1], gu, gv, noise)
                    if U2[i, 0] < 900:                                # the block's joint and arris
                        e = interp(U1[i])
                        d = np.minimum(np.minimum(e[..., 0], U2[i, 0] - e[..., 0]), np.minimum(e[..., 1], U2[i, 1] - e[..., 1]))
                        dt = np.floor(d * K.TEXELS)
                        small = float(np.clip((min(U2[i, 0], U2[i, 1]) * K.TEXELS - 3.0) / 6.0, 0.0, 1.0))      # small faces: a fainter joint
                        rgb = rgb * np.where(dt < 1, 1.0 - 0.38 * small, np.where(dt < 2, 1.0 - 0.14 * small, 1.0))[..., None]
                        topd = np.floor((U2[i, 1] - e[..., 1]) * K.TEXELS)
                        if Nn[i, 2] > -0.5:
                            rgb = rgb * np.where((topd == 1) & (dt >= 1), 1.12, 1.0)[..., None]
                    if slot in MOSSY:
                        nz = noise[tv % 128, tu % 128]
                        up = max(0.0, Nn[i, 2])
                        amt = col[..., 3] * (0.25 + 0.9 * up) + up * 0.25
                        if U2[i, 0] < 900 and abs(Nn[i, 2]) < 0.5:   # hanging from the block's top edge
                            e = interp(U1[i])
                            drip = (U2[i, 1] - e[..., 1]) * K.TEXELS
                            amt = amt + np.clip(1.0 - drip / (2.0 + 12.0 * nz[..., 3]), 0, 1) * col[..., 3] * 2.0
                        ms = amt > nz[..., 0] * 0.9 + 0.12
                        rgb = np.where(ms[..., None], (tex("grass") if slot == "ground_side" else moss_t)[tv, tu][..., :3], rgb)
                    rgb = rgb * light[i]
                    if slot == "glow":
                        rgb = np.minimum(texel[..., :3] * 1.25, 1.0)
                    sub[hit] = zz[hit]
                    color[y0:y1 + 1, x0:x1 + 1][hit] = rgb[hit]
    # a little distance haze
    haze = np.clip((depth - 25.0) / 140.0, 0, 0.5)
    haze = np.where(depth > 1e8, 0, haze)
    color = color * (1 - haze[..., None]) + np.array([0.72, 0.8, 0.9]) * haze[..., None]
    img = Image.fromarray((np.clip(color, 0, 1) ** (1 / 1.0) * 255).astype(np.uint8))
    if path:
        os.makedirs(os.path.dirname(path), exist_ok=True)
        img.save(path)
    return img


def sheet(names, path=None, cols=6, cell=(360, 300)):
    import rdassets
    path = path or os.path.join(K.OUT, "Previews", "props.png")
    rows = (len(names) + cols - 1) // cols
    out = Image.new("RGB", (cols * cell[0], rows * cell[1]), (30, 30, 30))
    for i, nme in enumerate(names):
        m = rdassets.get(nme)
        lo, hi = m.bounds()
        mid = (lo + hi) * 0.5
        size = float(np.linalg.norm(hi - lo))
        d = size * 1.25 + 0.5
        cam = camera(mid + np.array([-0.55, -0.72, 0.42]) * d, mid, 42.0, cell)
        ground = K.Mesh("g")
        g = max(hi[0] - lo[0], hi[1] - lo[1]) * 0.8 + 0.6
        ground.quad("ground_side", [[mid[0] - g, mid[1] - g, 0], [mid[0] + g, mid[1] - g, 0], [mid[0] + g, mid[1] + g, 0], [mid[0] - g, mid[1] + g, 0]],
                    np.array([[0, 0], [2 * g, 0], [2 * g, 2 * g], [0, 2 * g]]) * K.UVS)
        im = render([ground, m], cam)
        out.paste(im, ((i % cols) * cell[0], (i // cols) * cell[1]))
    os.makedirs(os.path.dirname(path), exist_ok=True)
    out.save(path)
    print("preview:", path)


if __name__ == "__main__":
    import rdassets
    sheet([a for a in sys.argv[1:]] or sorted(rdassets.KINDS))
