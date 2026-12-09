"""Scene 2 of the reference clip, the mossy canyon: the plan (heightfield, looks, moss clumps, the river's map) and
its meshes.

    Tools/.venv/Scripts/python.exe Tools/refscenes/plan_canyon.py [--preview] [--mesh]

--preview  SourceArt/RefScenes/Previews/canyon_preview.png: the plan through the reference's camera, beside the reference
--mesh     SourceArt/RefScenes/Canyon/*.glb, T_Canyon_Shore.png, and SourceArt/RefScenes/canyon.json (the layout)
"""
import json
import os
import sys

import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import refland as rl  # noqa: E402
from refcam import Cam  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SRC = os.path.join(ROOT, "SourceArt", "RefScenes")
REF = os.path.join(SRC, "Reference", "canyon_target.png")

# the reference's camera (973 x 1758): at the rim's height over the river, looking down the gorge
CAM = dict(pos=(0.0, 0.0, 85.0), pitch=22.6, bearing=0.0, hfov=50.0, w=973, h=1758)
SUN = dict(bearing=8.0, elevation=48.0)           # ahead of the camera and high: the gorge is lit from behind its walls
X0, Y0, X1, Y1 = -190.0, -40.0, 210.0, 640.0
STAGE = (-11.75, 150.25)         # where the troops stand for the gameplay-distance pictures: the bar on the west bank

# the river's middle, read off the reference through the camera (pixels -> the water's plane), and on behind the camera
RIVER = [(30, -40), (27, 0), (23, 26), (15, 46), (3, 52), (-11, 58), (-17, 68), (-16, 82), (-9, 102), (-3, 123), (3, 160), (11, 204), (20, 266),
         (22, 330), (12, 420), (-10, 520), (-20, 640)]


def polyline_mask(g, pts, width=1):
    im = Image.new("L", (g.nx, g.ny), 0)
    ImageDraw.Draw(im).line([((x - g.x0) / g.cell, (y - g.y0) / g.cell) for x, y in pts], fill=255, width=width)
    return np.asarray(im).T > 0


def blob(X, Y, x, y, rx, ry, turn=0.0):
    a = np.radians(turn)
    u = (X - x) * np.cos(a) + (Y - y) * np.sin(a)
    v = -(X - x) * np.sin(a) + (Y - y) * np.cos(a)
    return np.hypot(u / rx, v / ry)


def build():
    g = rl.Grid(X0, Y0, X1, Y1)
    X, Y = g.X, g.Y
    line = polyline_mask(g, RIVER)
    dr = ndimage.distance_transform_edt(~line) * g.cell                    # metres to the river's middle
    ry = np.array([p[1] for p in RIVER], float)
    rx = np.array([p[0] for p in RIVER], float)
    right = X > np.interp(Y, ry, rx)                                         # (east of the river)

    # ---- the gorge's floor: how wide it is, by the place
    far = np.clip((Y - 190.0) / 160.0, 0, 1)
    w = 15.0 + 7.0 * (g.noise(26.0, 3, 2) - 0.5) + 34.0 * far                 # it opens out down the valley
    w = np.where(right, w - 3.0, w)
    # the walls stand in and out in great buttresses and recesses
    butt = (g.noise(34.0, 5, 2) - 0.5) * 20.0 + (g.noise(13.0, 6, 2) - 0.5) * 8.0
    dw = dr - w + butt * np.clip((dr - 6.0) / 12.0, 0, 1)
    # what the picture shows by name:
    #   the pillar at the camera's left hand, the fin beyond it standing out into the gorge, the gully between them
    dw = np.maximum(dw, 9.0 * (1.0 - blob(X, Y, -34, 70, 15, 34, 8)))
    dw = np.minimum(dw, -1.0 + 9.0 * (blob(X, Y, -44, 142, 9, 26, -6) - 1.0))          # (the cleft behind the fin)
    dw = np.maximum(dw, 7.0 * (1.0 - blob(X, Y, -29, 138, 4.0, 22, -6)))
    dw = np.minimum(dw, -1.0 + 9.0 * (blob(X, Y, -40, 112, 16, 6.5, 20) - 1.0))
    #   the buttresses on the right: two that step forward, a recess between them
    dw = np.maximum(dw, 8.0 * (1.0 - blob(X, Y, 28, 66, 15, 24, -12)))
    dw = np.maximum(dw, 8.0 * (1.0 - blob(X, Y, 32, 128, 16, 26, 10)))
    dw = np.maximum(dw, 8.0 * (1.0 - blob(X, Y, 44, 196, 16, 30, 0)))
    #   the bend's opening on the east side, where the mossy mound stands
    dw = np.minimum(dw, -1.0 + 9.0 * (blob(X, Y, 8, 90, 19, 24, 15) - 1.0))
    #   spires where the valley opens
    for (sx, sy, sr, st) in ((30, 372, 15, 0), (4, 400, 13, 20), (52, 330, 16, -10), (-22, 300, 19, 10)):
        dw = np.maximum(dw, 9.0 * (1.0 - blob(X, Y, sx, sy, sr, sr * 1.7, st)))
    #   nothing stands where the camera hangs: under it a mossy slope falls from the west to the river
    dw = np.minimum(dw, -1.0 + 12.0 * (blob(X, Y, -6, -2, 44, 46, 0) - 1.0))
    rock = dw > 0
    rock = ndimage.binary_opening(rock, iterations=2)
    d = g.sdist(rock)

    # ---- the tops: the left a plateau at the camera's own height, the right ridged and lower, rising down the valley
    ridged = 1.0 - np.abs(g.noise(22.0, 11, 3) - 0.5) * 2.0
    top_l = 77.0 + 6.0 * np.clip((d - 8.0) / 40.0, 0, 1) + (g.noise(18.0, 12, 2) - 0.5) * 5.0
    top_r = 52.0 + 17.0 * np.clip((Y - 60.0) / 140.0, 0, 1) + 16.0 * ridged ** 2 + np.clip(d * 0.5, 0, 16) + (g.noise(9.0, 13, 2) - 0.5) * 5.0
    top = np.where(right, top_r, top_l)
    top = ndimage.gaussian_filter(top, 2.0)
    top = np.minimum(top, 79.0 + 12.0 * np.clip(np.hypot(X, Y) / 120.0 - 0.35, 0, 1))      # (nothing over the camera's own place)
    # the fin and the spires are blades: their tops fall off fast from their crest
    fin = blob(X, Y, -29, 138, 5.5, 24, -6)
    top = np.where(fin < 1.0, 78.0 - 16.0 * np.abs(Y - 134.0) / 24.0 - 8.0 * fin ** 2 + (g.noise(4.0, 14, 2) - 0.5) * 7.0, top)        # a blade, highest near its south end
    # how sheer: the pillar, the fin and the spires stand straight up; the left wall leans back in mossy steps, the
    # right falls to the river in ridged buttresses
    sheer = np.minimum(blob(X, Y, -34, 70, 17, 36, 8), blob(X, Y, -29, 138, 6.5, 25, -6))
    for (sx, sy, sr, st) in ((30, 372, 15, 0), (4, 400, 13, 20), (52, 330, 16, -10), (-22, 300, 19, 10)):
        sheer = np.minimum(sheer, blob(X, Y, sx, sy, sr * 1.2, sr * 2.0, st))
    # the walls: beds of rock stacked on one another (refland.strata_solid). They lean: each bed stands back from the one
    # under it (the right wall most: it falls to the river in mossed steps), in buttresses and bays; the pillar, the fin
    # and the spires stand nearly sheer
    lean = np.where(right, 0.85, 0.55) * (0.55 + 0.9 * g.noise(30.0, 15, 2))
    lean = np.where(sheer < 1.0, 0.12, lean)
    H0 = rl.quant(top, 0.5)
    layers, Henv = rl.strata_solid(g, d, top, H0, seed=14, z0=-2.0, zmax=float(top.max()) + 0.5, thick=(2.0, 2.5, 3.0, 3.0, 3.5), cap=0.4,
                                   step=(0.5, 1.0, 1.0, 1.5, 2.0), ledge=0.22, ledge_w=(2.0, 4.5), rough=1.6, edge=1.3, crevice=2.5, lean=lean, out=3.0,
                                   tiers=((9.0, 4.5, 0.6), (24.0, 5.0, 0.55), (41.0, 5.5, 0.55), (58.0, 4.0, 0.5)),
                                   palette=(((1.0, 1.0, 1.0), 0.45), ((1.12, 1.02, 0.88), 0.2), ((0.74, 0.80, 0.74), 0.35)))
    solid = Henv > -1.5

    # ---- the floor: the channel under the water, bars and banks over it, boulders, the mossy mound the river rounds
    chan = 6.5 + 3.5 * (g.noise(20.0, 21, 2) - 0.5) + 6.0 * far
    bed = -1.5 + np.clip((dr - chan) / 5.0, 0, 1) * (2.2 + 2.0 * g.noise(12.0, 22, 2))       # the bars rise out of the water
    bed += np.clip(-d / 6.0, 0, 1) * 0.0
    bank = np.clip(1.0 + d / 5.0, 0, 1)                                       # the last metres to the wall's foot: scree and moss banked up
    bed = bed + bank * (1.5 + 3.0 * g.noise(7.0, 23, 2))
    mound = np.clip(1.0 - blob(X, Y, 8, 90, 13, 18, 15), 0, 1)
    bed = np.maximum(bed, 17.0 * mound ** 0.6 - 1.0 + (g.noise(4.0, 29, 2) - 0.5) * 3.0 * (mound > 0))
    green = np.clip(1.0 - blob(X, Y, -16, 235, 26, 62, 8), 0, 1)               # the grassy bank down the valley
    bed = np.maximum(bed, np.where(dr > chan + 1.0, 11.0 * green ** 0.8 - 1.5, bed))
    slope = np.clip(1.0 - blob(X, Y, -6, -2, 46, 48, 0), 0, 1) > 0
    bed = np.where(slope, np.maximum(bed, np.clip((np.interp(Y, ry, rx) - 14.0 - X) * 1.1, 0, 34.0) + (g.noise(5.0, 27, 2) - 0.5) * 3.0), bed)
    # boulders: in the channel and on the bars, more in the rapids
    rap = (np.clip(1.5 - np.abs(Y - 74.0) / 14.0, 0, 1) + np.clip(1.5 - np.abs(Y - 262.0) / 12.0, 0, 1) + np.clip(1.5 - np.abs(Y - 32.0) / 9.0, 0, 1)
           + 0.7 * np.clip(1.5 - np.abs(Y - 128.0) / 8.0, 0, 1))
    bn = g.noise(2.6, 24, 2)
    boulder = (bn > 0.72 - 0.14 * np.clip(rap, 0, 1)) & (dr < chan + 9.0) & (g.noise(9.0, 25, 2) > 0.42)
    bed = np.where(boulder, np.maximum(bed, 0.5 + 2.6 * (bn - 0.6) / 0.4 * (0.5 + g.noise(5.0, 26, 1))), bed)
    sr = np.hypot(X - (STAGE[0] + 2.25), Y - (STAGE[1] + 0.75))
    bed = np.where((sr < 5.0) & ~rock, 1.0, bed)                                         # (the bar the troops stand on: level, clear of boulders)
    # the slope under the camera is rough ground, not a ramp: lumps and standing blocks of moss
    lumps = np.round((g.noise(3.0, 71, 2) - 0.35) * 5.0) * 0.5 + (rl.rdkit.hash2(np.floor(X).astype(np.int64), np.floor(Y).astype(np.int64), 73) > 0.86) * 1.5
    bed = np.where(slope & (bed > 2.0), bed + np.clip(lumps, 0.0, 3.0), bed)
    floor = np.maximum(rl.quant(bed, 0.25), -2.0)
    floor = np.where(d > 12.0, -2.0, floor)                                 # (deep in the rock nothing shows: one flat sheet)
    H = np.where(solid, np.maximum(Henv, floor), floor)

    # ---- the looks: moss on everything that is not sheer; dark wet rock; pale gravel on the bars
    lush = g.noise(16.0, 41, 3)
    fine = g.noise(2.5, 42, 2)
    broad = g.noise(38.0, 43, 2)
    jit = rl.rdkit.hash2(np.floor(X / 0.5).astype(np.int64), np.floor(Y / 0.5).astype(np.int64), 5)[..., None]
    on_top = solid & ((top - H) < 0.6)
    moss_a = np.array([0.17, 0.26, 0.04]) * (0.75 + 0.5 * lush[..., None]) * (0.9 + 0.2 * jit)
    moss_b = np.array([0.30, 0.38, 0.07]) * (0.9 + 0.2 * jit)
    moss = np.where((lush * 0.7 + broad * 0.5 + fine * 0.15 > 0.80)[..., None], moss_b, moss_a)       # the light moss in patches, not by the row
    stone = np.array([0.20, 0.19, 0.18]) * (0.85 + 0.3 * g.noise(9.0, 44, 2)[..., None])
    gravel = np.array([0.31, 0.295, 0.27]) * (0.8 + 0.4 * jit)
    wetrock = np.array([0.16, 0.155, 0.15]) * (0.8 + 0.4 * jit)
    is_floor = ~solid
    cover = np.clip((floor - 1.25) / 1.5, 0, 1) * np.clip(0.4 + (lush - 0.4) * 2.0 + mound + green + slope, 0, 1)
    tint_floor = np.where((cover > 0.45)[..., None], moss * np.where(slope, 0.8, 1.0)[..., None], np.where(boulder[..., None], wetrock, gravel))
    wet = np.clip(1.0 - (floor + 0.2) / 0.9, 0, 1)
    tint_floor = tint_floor * (1.0 - 0.5 * wet[..., None])
    side_floor = wetrock * 1.15
    cside_floor = np.clip((floor - 1.0) / 2.0, 0, 1) * 0.6
    ix = lambda x: np.clip(((x - g.x0) / g.cell).astype(np.int64), 0, g.nx - 1)
    iy = lambda y: np.clip(((y - g.y0) / g.cell).astype(np.int64), 0, g.ny - 1)

    def top_look(x, y, z, L):
        i, j = ix(x), iy(y)
        ontop = (top[i, j] - z) < 0.6
        cov = np.clip(0.78 + (fine[i, j] - 0.5) * 0.9 + (lush[i, j] - 0.5) * 0.6 + 0.5 * ontop, 0, 1)        # every ledge and top is mossed
        cov = cov * np.clip((z - 0.5) / 2.0, 0, 1)                                                          # (not the river's edge)
        rgb = np.where((cov > 0.45)[:, None], moss[i, j], stone[i, j] * L["tint"] * (0.9 + 0.2 * jit[i, j]))
        return np.clip(rgb, 0, 1), cov

    def side_look(x, y, z, L):
        i, j = ix(x), iy(y)
        blk = rl.rdkit.hash2(i // 2 + 7919 * L["n"], j // 2, 17)
        rgb = stone[i, j] * (0.9 + 0.2 * blk[:, None])
        grow = np.clip(0.30 + (fine[i, j] - 0.5) * 0.9 + (lush[i, j] - 0.5) * 0.9, 0, 1) * np.clip((z - 0.5) / 2.0, 0, 1)
        return rgb, grow

    tt, ct = top_look(X.ravel(), Y.ravel(), H.ravel(), dict(tint=np.ones(3), n=0))
    tint_top = np.where(solid[..., None], tt.reshape(H.shape + (3,)), tint_floor)
    cover_top = np.where(solid, ct.reshape(H.shape), cover)
    water = (H < 0.0)
    rapid = np.clip(rap, 0, 1) * (dr < chan + 2.0)                                               # the rapids' reaches (mesh() makes the white water of them)
    return dict(g=g, H=H, top=top, d=d, rock=solid, land=H > 0.0, tint_top=np.clip(tint_top, 0, 1), cover_top=np.clip(cover_top, 0, 1),
                tint_side=np.clip(stone, 0, 1), on_top=on_top, fine=fine, lush=lush, water=water, rapid=rapid, dr=dr, chan=chan,
                layers=layers, H0=H0, floor=floor, tint_floor=np.clip(tint_floor, 0, 1), cover_floor=cover, side_floor=np.clip(side_floor, 0, 1),
                cside_floor=cside_floor, top_look=top_look, side_look=side_look)


def clumps(p, rng):
    """Moss in heaps and small bushes: on the ledges, the tops' brinks and the banks; near the camera only."""
    g, H = p["g"], p["H"]
    X, Y = g.X, g.Y
    near = np.clip((250.0 - Y) / 90.0, 0, 1) * (Y > -10)
    ledge = p["rock"] & ~p["on_top"] & (p["cover_top"] > 0.5)
    brink = p["on_top"] & (p["d"] < 6.0)
    bank = (~p["rock"]) & (p["cover_top"] > 0.5)
    dens = (0.07 * ledge + 0.05 * brink + 0.015 * p["on_top"] + 0.04 * bank) * near
    pick = rng.random(H.shape) < dens
    i, j = np.nonzero(pick)
    return rl.bushes(X[i, j] + rng.uniform(-0.2, 0.2, len(i)), Y[i, j] + rng.uniform(-0.2, 0.2, len(i)), H[i, j], p["tint_top"][i, j], rng, dry=0.0, olive=0.15)


def mesh(p):
    g, H = p["g"], p["H"]
    out = os.path.join(SRC, "Canyon")
    near = g.Y < 230.0
    stats = {}
    # the floor (a heightfield, everywhere: the walls stand in it) and the walls (the stacked beds)
    fl = (g, p["floor"], p["tint_floor"], p["cover_floor"], p["side_floor"], p["cside_floor"])
    for name, sub, step in (("SM_Canyon_Near", near, 1), ("SM_Canyon_Far", ~near, 2)):
        slots = rl.merge(rl.mesh_solid(g, p["layers"], p["H0"], p["top_look"], p["side_look"], sub=sub, step=step),
                         rl.mesh_heightfield(*fl, sea=-3.0, sub=sub, step=step))
        stats[name] = rl.write(os.path.join(out, name + ".glb"), name, slots)
    b, nb = clumps(p, np.random.default_rng(19))
    stats["SM_Canyon_Scrub"] = rl.write(os.path.join(out, "SM_Canyon_Scrub.glb"), "SM_Canyon_Scrub", {"scrub": b})
    walls = p["rock"] & (~p["on_top"]) & (g.Y < 260.0) & (g.Y > -20.0)
    cr, ncr = rl.crags(g, H, p["tint_side"], np.random.default_rng(21), walls, overhang=0.0, column=0.008, min_drop=5.0)
    stats["SM_Canyon_Crags"] = rl.write(os.path.join(out, "SM_Canyon_Crags.glb"), "SM_Canyon_Crags", {"side": cr})
    # the broken ceiling that makes the shafts: up the sun's own way from the gorge
    b_, e_ = np.radians(SUN["bearing"]), np.radians(SUN["elevation"])
    gz = 320.0
    ox, oy = np.sin(b_) * gz / np.tan(e_), np.cos(b_) * gz / np.tan(e_)
    stats["SM_Canyon_Gobo"] = rl.write(os.path.join(out, "SM_Canyon_Gobo.glb"), "SM_Canyon_Gobo",
                                       {"side": rl.gobo(X0 - 60 + ox, Y0 - 60 + oy, X1 + 60 + ox, Y1 + 60 + oy, gz, cell=14.0, cover=0.64, seed=5)})
    stats["SM_Canyon_River"] = rl.write(os.path.join(out, "SM_Canyon_River.glb"), "SM_Canyon_River",
                                        {"river": rl.ocean_grid(near=(X0, Y0, X1, Y1), cell=1.0, far=0.0)})
    # the river's map: R metres to the nearest thing standing out of the water (over 64 m), G the land, B the rapids
    size, px = 768.0, 1024
    sx0, sy0 = -384.0, -80.0
    xs = sx0 + (np.arange(px) + 0.5) * size / px
    ys = sy0 + (np.arange(px) + 0.5) * size / px
    ii = np.clip((xs - g.x0) / g.cell - 0.5, 0, g.nx - 1)
    jj = np.clip((ys - g.y0) / g.cell - 0.5, 0, g.ny - 1)
    land = H > 0.0
    dist = ndimage.distance_transform_edt(~land) * g.cell
    co = np.meshgrid(ii, jj, indexing="ij")
    img = np.zeros((px, px, 3), np.uint8)
    img[..., 0] = np.clip(ndimage.map_coordinates(dist, co, order=1, mode="nearest") / 64.0, 0, 1).T[::-1] * 255
    img[..., 1] = ndimage.map_coordinates(land.astype(np.float32), co, order=1, mode="nearest").T[::-1] * 255
    # white water: round and below what stands in the stream in the rapids' reaches, and in streaks between
    white = p["rapid"] * np.clip(np.clip(1.0 - dist / 2.5, 0, 1) * 1.1 + np.clip(g.noise(5.0, 28, 2) * 3.0 - 1.5, 0, 1) * 0.8, 0, 1)
    img[..., 2] = np.clip(ndimage.map_coordinates(ndimage.gaussian_filter(white.astype(np.float32), 1.2), co, order=1, mode="nearest"), 0, 1).T[::-1] * 255
    Image.fromarray(img).save(os.path.join(out, "T_Canyon_Shore.png"))
    cam = Cam(**CAM)
    loc, pitch, yaw, hfov = cam.unreal()
    # the stage: two files of swordsmen on the gravel bar by the river, each on its own column's height
    def zat(x, y):
        return float(H[int((x - g.x0) / g.cell), int((y - g.y0) / g.cell)])
    sx, sy = STAGE
    stage = dict(buildings=[], troops=[dict(kind="Swordsman", x=sx + 1.5 * (k % 4), y=sy + 1.5 * (k // 4), z=max(zat(sx + 1.5 * (k % 4), sy + 1.5 * (k // 4)), 0.0),
                                            yaw=200.0) for k in range(8)], focus=[sx + 2.0, sy + 1.0, max(zat(sx + 2.0, sy + 1.0), 0.0)])
    layout = dict(stage=stage, camera=dict(location=loc, pitch=pitch, yaw=yaw, hfov=hfov, width=CAM["w"], height=CAM["h"], metres=CAM),
                  sun=SUN, shore=dict(x0=sx0, y0=sy0, size=size), bounds=[X0, Y0, X1, Y1], meshes=stats, scrub=nb, water_z=0.0, seabed_z=-6.0,
                  cloud_centre=[0.0, 300.0])
    with open(os.path.join(SRC, "canyon.json"), "w") as f:
        json.dump(layout, f, indent=1)
    print(json.dumps(stats))
    np.savez_compressed(os.path.join(SRC, "canyon_plan.npz"), H=H.astype(np.float32), d=p["d"].astype(np.float32))


def main(argv):
    p = build()
    g, H = p["g"], p["H"]
    cam = Cam(**CAM)
    print("grid %d x %d, highest %.1f m" % (g.nx, g.ny, H.max()))
    os.makedirs(os.path.join(SRC, "Previews"), exist_ok=True)
    if "--preview" in argv:
        b, e = np.radians(SUN["bearing"]), np.radians(SUN["elevation"])
        sun = (np.sin(b) * np.cos(e), np.cos(b) * np.cos(e), np.sin(e))
        side = p["tint_side"]
        im = rl.preview(cam, g, H, p["tint_top"], side, sun=sun, sea_col=(0.20, 0.42, 0.44), sea=0.3)
        out = os.path.join(SRC, "Previews", "canyon_preview.png")
        rl.side_by_side(REF, im, out, ("reference", "the plan (software preview)"))
        print("preview:", out)
    if "--mesh" in argv:
        mesh(p)
    return p


if __name__ == "__main__":
    main(sys.argv[1:])
