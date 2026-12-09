"""The reference scenes' textures (SourceArt/RefScenes/Textures/T_Ref_*.png), all tiling, all made here:

    T_Ref_grain      64 x 64, nearest: the pixel grain of every block surface (R a texel's own speckle, G blotches of
                     2 x 2, B of 4 x 4, A a dither). 16 texels a metre: a texel is 6.25 cm, a block 8 texels
    T_Ref_waves      512, a tiling normal map of wind ripples (the sea's glitter and its small chop)
    T_Ref_foam       512, tiling: R the lace of surf foam (veins round cells), G soft clumps, B fine bubbles
    T_Ref_cloudmap   256, nearest: where the blocky clouds stand (R cover, G how deep the base hangs)

    Tools/.venv/Scripts/python.exe Tools/refscenes/reftex.py
"""
import os

import numpy as np
from PIL import Image
from scipy import ndimage
from scipy.spatial import cKDTree

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.path.join(ROOT, "SourceArt", "RefScenes", "Textures")


def spectral(n, beta, seed, lo=1.0, hi=None):
    """Tiling noise 0..1 with a power-law spectrum (amplitude ~ f^-beta) between lo and hi cycles a tile."""
    rng = np.random.default_rng(seed)
    f = np.hypot(*np.meshgrid(np.fft.fftfreq(n) * n, np.fft.fftfreq(n) * n))
    amp = np.where(f > 0, np.maximum(f, 1e-6) ** -beta, 0.0)
    amp[f < lo] = 0
    if hi:
        amp[f > hi] = 0
    h = np.real(np.fft.ifft2(amp * np.exp(2j * np.pi * rng.random((n, n)))))
    return (h - h.min()) / (h.max() - h.min())


def save(name, arr):
    os.makedirs(OUT, exist_ok=True)
    Image.fromarray((np.clip(arr, 0, 1) * 255 + 0.5).astype(np.uint8)).save(os.path.join(OUT, name + ".png"))


def grain():
    rng = np.random.default_rng(3)
    r = rng.random((64, 64))
    g = np.kron(rng.random((32, 32)), np.ones((2, 2)))
    b = np.kron(rng.random((16, 16)), np.ones((4, 4)))
    a = rng.permutation(64 * 64).reshape(64, 64) / 4095.0
    save("T_Ref_grain", np.stack([r, g, b, a], -1))


def waves():
    n = 512
    h = spectral(n, 1.55, 11, lo=3, hi=120) * 0.7 + spectral(n, 1.0, 12, lo=24, hi=200) * 0.3
    h = np.abs(h - 0.5) * -2.0 + 1.0                      # crests: sharp ridges (wind chop), not round hills
    h = ndimage.gaussian_filter(h, 0.8, mode="wrap")
    gx = (np.roll(h, -1, 1) - np.roll(h, 1, 1)) * 0.5 * 26.0
    gy = (np.roll(h, -1, 0) - np.roll(h, 1, 0)) * 0.5 * 26.0
    nz = 1.0 / np.sqrt(gx * gx + gy * gy + 1.0)
    save("T_Ref_waves", np.stack([-gx * nz * 0.5 + 0.5, gy * nz * 0.5 + 0.5, nz * 0.5 + 0.5], -1))


def foam():
    n = 512
    rng = np.random.default_rng(21)
    yy, xx = np.mgrid[0:n, 0:n]
    q = np.stack([xx.ravel(), yy.ravel()], 1).astype(np.float64)
    # warp the lookup so the cells are stretched and torn like drifting foam, not a honeycomb
    wx = (spectral(n, 1.6, 31, lo=2, hi=24) - 0.5) * 70.0
    wy = (spectral(n, 1.6, 32, lo=2, hi=24) - 0.5) * 70.0
    q = (q + np.stack([wx.ravel(), wy.ravel()], 1)) % n
    lace = np.zeros(n * n)
    for count, weight, width in ((150, 0.6, 5.0), (700, 0.4, 2.6)):
        pts = rng.random((count, 2)) * n
        d, _ = cKDTree(pts, boxsize=n).query(q, k=2)
        edge = d[:, 1] - d[:, 0]
        lace += weight * np.clip(1.0 - edge / width, 0, 1) ** 1.5
    lace = lace.reshape(n, n)
    lace = np.clip(lace * 1.7, 0, 1)
    clumps = np.clip((spectral(n, 1.8, 41, lo=2, hi=40) - 0.42) * 3.2, 0, 1)
    bubbles = np.clip((spectral(n, 0.6, 43, lo=30, hi=250) - 0.5) * 3.0 + 0.5, 0, 1)
    save("T_Ref_foam", np.stack([lace, clumps, bubbles], -1))


def cloudmap():
    n = 256
    c = spectral(n, 1.9, 51, lo=1, hi=40)
    c = (c - c.mean()) / c.std()
    base = spectral(n, 1.6, 52, lo=1, hi=20)
    save("T_Ref_cloudmap", np.stack([np.clip(c * 0.22 + 0.5, 0, 1), base, np.zeros((n, n))], -1))


if __name__ == "__main__":
    grain()
    waves()
    foam()
    cloudmap()
    print("textures:", sorted(os.listdir(OUT)))
