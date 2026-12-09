"""Scene 1 of the reference clip, the sea-cliff headland: the plan (heightfield, looks, bushes, the shore's distance
map for the surf) and its meshes.

    Tools/.venv/Scripts/python.exe Tools/refscenes/plan_seacliff.py [--preview] [--mesh]

--preview  SourceArt/RefScenes/Previews/seacliff_preview.png: the plan through the reference's camera, beside the reference
--mesh     SourceArt/RefScenes/SeaCliff/*.glb, T_SeaCliff_Shore.png, and SourceArt/RefScenes/seacliff.json (the layout)
"""
import json
import os
import sys

import numpy as np
from PIL import Image
from scipy import ndimage

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import refland as rl  # noqa: E402
from refcam import Cam  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SRC = os.path.join(ROOT, "SourceArt", "RefScenes")
REF = os.path.join(SRC, "Reference", "seacliff_target.png")

# the reference's camera (988 x 1757): the horizon's row gives the pitch for the lens; the height gives the scale
CAM = dict(pos=(0.0, 0.0, 75.0), pitch=21.3, bearing=0.0, hfov=50.0, w=988, h=1757)
SUN = dict(bearing=34.0, elevation=8.0)

X0, Y0, X1, Y1 = -280.0, 30.0, 340.0, 720.0

# the waterline, read off the reference through the camera (pixels -> the sea's plane; the cliffs are sheer, so the
# tops' outline a few metres out): the stack, its neck, the headland behind
COAST = [(15, 60), (7, 67), (-7, 82), (-22, 104), (-17, 128), (-16, 142), (-19, 158), (-17, 176), (-10, 200), (-20, 232), (-50, 250), (-80, 270),
         (-112, 296), (-124, 326), (-102, 348), (-84, 380), (-80, 440), (-92, 520), (-130, 600), (-230, 720), (340, 720), (340, 420), (220, 345), (145, 304), (104, 253), (82, 207), (76, 193),
         (40, 192), (20, 195), (15, 180), (8, 164), (10, 150), (24, 118), (31, 88), (23, 68)]
RIDGE_Y = [60, 110, 150, 200, 240, 900]          # the crest's height going north
RIDGE_Z = [24, 27, 27, 38, 45, 45]
MESA = (-2.0, 440.0)
PAD = (4.0, 110.0, 5.0)           # the yard: x, y, radius


def build():
    g = rl.Grid(X0, Y0, X1, Y1)
    land = g.poly(COAST)
    # the coast is ragged: the land's edge moved in and out by noise (a few metres)
    d0 = g.sdist(land)
    land = (d0 + (g.noise(14.0, 1, 3) - 0.5) * 5.0 + (g.noise(4.0, 2, 2) - 0.5) * 2.0) > 0
    land = ndimage.binary_opening(land, iterations=2)
    d = g.sdist(land)

    # ---- the plateau: what the land rises to away from its cliffs
    X, Y = g.X, g.Y
    top = np.interp(Y, RIDGE_Y, RIDGE_Z)
    back = np.clip((Y - 200.0) / 40.0, 0, 1)                                          # (the headland behind the neck)
    top += back * np.clip(-(X - 15.0), 0, 70) * 0.62                                  # it climbs west to the high crest over the cove
    top -= back * np.clip(-(X + 60.0) * 2.4, 0, 54) * np.clip((345.0 - Y) / 30.0, 0, 1)                                 # and steps down beyond it to the low shelf
    top -= back * np.clip((X - 40.0) * 0.10, 0, 22)                                   # and falls away to the east
    top += np.clip((Y - 250.0) * 0.14, 0, 30)                                         # and rises north to the mesa's foot
    top += (1.0 - back) * (4.5 * np.exp(-((X + 7.0) / 10.0) ** 2) - np.clip(X, 0, 30) * 0.10)                  # the stack's own crest along its west side
    top += (g.noise(34.0, 7, 3) - 0.5) * 6.0 * (0.5 + 0.5 * back) + (g.noise(11.0, 8, 2) - 0.5) * 2.0     # rolling ground: the terraces follow it
    # a level yard on the stack's upper terrace (the reference has a flat bright terrace there): where a tower and a
    # few troops stand for the gameplay-distance pictures
    pr = np.hypot(X - PAD[0], Y - PAD[1])
    pz = float(np.round(np.interp(PAD[1], RIDGE_Y, RIDGE_Z) * 2) / 2) + 2.0
    pw = np.clip((PAD[2] + 3.0 - pr) / 3.0, 0, 1)
    top = top * (1 - pw) + pz * pw
    # the mesa: a small table high over the headland, a sheer band under its rim, then long ledged slopes down to the
    # plateau (longer to the east)
    r = np.hypot((X - MESA[0]) * np.where(X > MESA[0], 0.7, 1.0), (Y - MESA[1]) * 0.85) + (g.noise(40.0, 9, 3) - 0.5) * 22.0 + (g.noise(12.0, 10, 2) - 0.5) * 8.0
    mesa = np.interp(r, [0.0, 36.0, 50.0, 78.0, 150.0, 400.0], [141.0, 138.0, 104.0, 82.0, 40.0, -100.0])
    top = np.maximum(top, mesa)
    cliff = rl.strata_cliff(g, d, top, seed=4, lift=2.5, base=0.2, ledge=0.15, ledge_w=(0.5, 2.0), rough=1.5, crevice=4.5,
                            tiers=((5.0, 4.0, 0.45), (13.0, 3.0, 0.4), (20.0, 2.5, 0.45), (34.0, 4.0, 0.5), (52.0, 5.0, 0.5)))
    # whole blocks on the cliffs; half slabs on the plateau, so its gentle ground is terraces a slab high, not stairs
    H = rl.quant(cliff, 0.5)
    # the mesa's flanks are cliffs of their own: the same lifts, set back from where the flank starts
    # (cheap: quantise the steep ground to whole lifts so it reads as ledged rock, not a ramp)
    gx, gy = np.gradient(ndimage.gaussian_filter(top, 3.0), g.cell)
    steep = np.hypot(gx, gy)
    lifts = np.round(H / 3.0 + (g.noise(6.0, 21, 2) - 0.5) * 0.9) * 3.0
    H = np.where((steep > 0.75) & (d > 6.0), np.minimum(lifts, 141.0), H)
    # the skirt: rocks awash at the cliffs' feet
    skirt_w = 1.5 + 7.0 * np.clip(g.noise(16.0, 31, 2) * 1.6 - 0.45, 0, 1) + 5.0 * np.exp(-((X - 12.0) ** 2 + (Y - 62.0) ** 2) / 22.0 ** 2)   # (the stack's apron)
    sk = (d <= 0) & (d > -skirt_w)
    rock = (0.6 + 3.2 * g.noise(3.0, 33, 2)) * np.clip(1.0 + d / skirt_w, 0, 1) ** 0.7 * (g.noise(1.4, 35, 1) > 0.22)
    H = np.where(sk, rl.quant(rock, 0.5), H)
    H = np.where(land | sk, H, -4.0)
    H = np.where(H < 0.25, -4.0, H)
    island = H > 0

    # ---- the looks
    rim = np.clip(1.0 - (top - H) / 7.0, 0, 1)                    # 1 on the plateau, 0 seven metres down the face
    on_top = (top - H) < 0.6
    lush = g.noise(18.0, 41, 3)
    fine = g.noise(2.5, 42, 2)
    # the turf: bright yellow-green on open terraces, darker where it is rough; by the block
    jit = rl.rdkit.hash2(np.floor(X / 0.5).astype(np.int64), np.floor(Y / 0.5).astype(np.int64), 5)[..., None]
    grass = np.array([0.43, 0.54, 0.15]) * (0.72 + 0.56 * lush[..., None]) * (0.93 + 0.14 * jit)
    grass = np.where((g.noise(9.0, 46, 2) > 0.62)[..., None], grass * np.array([0.72, 0.80, 0.70]), grass)          # olive patches: rougher turf
    scrub = np.array([0.20, 0.30, 0.11]) * (0.9 + 0.2 * jit)
    stone = np.array([0.52, 0.525, 0.53]) * (0.86 + 0.28 * jit) * (0.9 + 0.2 * g.noise(9.0, 44, 2)[..., None])
    earth = np.array([0.36, 0.25, 0.15]) * (0.85 + 0.3 * jit)
    cover = np.where(on_top, 1.0, np.clip(rim * 1.25 - 0.25 + (fine - 0.5) * 0.7, 0, 1))        # ledges near the top carry turf and scrub
    wet = np.clip(1.0 - H / (3.5 + 5.0 * g.noise(8.0, 47, 2)), 0, 1)       # the tide's band and the weed-grown foot over it
    cover = cover * (1 - wet)
    tint_top = np.where((cover > 0.5)[..., None], np.where((fine > 0.62)[..., None] & ~on_top[..., None], scrub, grass), stone)
    tint_top = np.where(((cover > 0.3) & (cover <= 0.5))[..., None], earth, tint_top)
    # the rocks awash and the cliffs' feet: brown, weed-grown, a little darker for the wet
    brown = np.array([0.44, 0.35, 0.26]) * (0.8 + 0.4 * jit)
    tint_top = np.where((wet > 0.35)[..., None], brown, tint_top) * (1.0 - 0.2 * wet[..., None])
    tint_side = np.where((wet > 0.35)[..., None], brown, stone) * (1.0 - 0.2 * wet[..., None])
    # crevices: a column standing back among its neighbours is darker, one standing out lighter (the face's own shading)
    proud = np.clip((np.where(H > 0, H, 0.0) - ndimage.uniform_filter(np.where(H > 0, H, 0.0), 9)) * 0.07, -0.42, 0.12)
    tint_side = tint_side * (1.0 + proud[..., None])
    cover_side = np.clip(rim * 0.9 + (fine - 0.5) * 0.5, 0, 1) * (1 - wet)
    return dict(stone=np.clip(tint_side, 0, 1), g=g, H=H, top=top, d=d, land=island, tint_top=np.clip(tint_top, 0, 1), cover_top=np.clip(cover, 0, 1),
                tint_side=np.clip(tint_side, 0, 1), cover_side=cover_side, rim=rim, on_top=on_top, fine=fine, lush=lush)


def main(argv):
    p = build()
    g, H = p["g"], p["H"]
    cam = Cam(**CAM)
    print("grid %d x %d, land columns %d, highest %.1f m" % (g.nx, g.ny, int(p["land"].sum()), H.max()))
    os.makedirs(os.path.join(SRC, "Previews"), exist_ok=True)
    if "--preview" in argv:
        b, e = np.radians(SUN["bearing"]), np.radians(SUN["elevation"])
        sun = (np.sin(b) * np.cos(e), np.cos(b) * np.cos(e), np.sin(e))
        side = np.where((p["cover_side"] > 0.55)[..., None], np.array([0.22, 0.30, 0.12]), p["tint_side"])
        im = rl.preview(cam, g, H, p["tint_top"], side, sun=sun)
        out = os.path.join(SRC, "Previews", "seacliff_preview.png")
        rl.side_by_side(REF, im, out, ("reference", "the plan (software preview)"))
        print("preview:", out)
    if "--mesh" in argv:
        mesh(p)
    return p


def bushes(p, rng):
    """Scrub: small dark boxes along the cliffs' rims, on the ledges under them and on the terraces' steps; a few dry
    ones (ochre). Close to the camera only: far off it is the tint's work."""
    g, H = p["g"], p["H"]
    X, Y = g.X, g.Y
    near = np.clip((330.0 - Y) / 120.0, 0, 1)
    gx, gy = np.gradient(H, g.cell)
    step_edge = (np.hypot(gx, gy) > 0.4) & p["on_top"]                     # a terrace's lip
    brink = p["on_top"] & (p["d"] < 5.0) & (p["d"] > 0)                    # the plateau's last metres
    ledge = (~p["on_top"]) & (p["cover_top"] > 0.3) & p["land"]
    patch = g.noise(7.0, 51, 2)
    dens = (0.03 * step_edge + 0.08 * brink + 0.40 * ledge + 0.05 * p["on_top"] * np.clip(patch * 3.0 - 1.2, 0, 1)) * near * (H > 3.0)
    pick = rng.random(H.shape) < dens
    i, j = np.nonzero(pick)
    return rl.shrubs(X[i, j] + rng.uniform(-0.2, 0.2, len(i)), Y[i, j] + rng.uniform(-0.2, 0.2, len(i)), H[i, j], rng,
                     [(0.62, (0.15, 0.25, 0.08)), (0.25, (0.27, 0.32, 0.10)), (0.08, (0.36, 0.40, 0.14)), (0.05, (0.42, 0.27, 0.10))], size=1.15)


def mesh(p):
    g, H = p["g"], p["H"]
    out = os.path.join(SRC, "SeaCliff")
    args = (g, H, p["tint_top"], p["cover_top"], p["tint_side"], p["cover_side"])
    near = g.Y < 300.0
    stats = {}
    stats["SM_SeaCliff_Near"] = rl.write(os.path.join(out, "SM_SeaCliff_Near.glb"), "SM_SeaCliff_Near", rl.mesh_heightfield(*args, sub=near))
    stats["SM_SeaCliff_Far"] = rl.write(os.path.join(out, "SM_SeaCliff_Far.glb"), "SM_SeaCliff_Far", rl.mesh_heightfield(*args, sub=~near, step=2))
    b, nb = bushes(p, np.random.default_rng(9))
    stats["SM_SeaCliff_Scrub"] = rl.write(os.path.join(out, "SM_SeaCliff_Scrub.glb"), "SM_SeaCliff_Scrub", {"scrub": b})
    cliffs = (~p["on_top"]) & (g.Y < 330.0)
    cr, ncr = rl.crags(g, H, p["stone"], np.random.default_rng(11), cliffs)
    stats["SM_SeaCliff_Crags"] = rl.write(os.path.join(out, "SM_SeaCliff_Crags.glb"), "SM_SeaCliff_Crags", {"side": cr})
    stats["SM_Ref_Ocean"] = rl.write(os.path.join(out, "SM_Ref_Ocean.glb"), "SM_Ref_Ocean", {"ocean": rl.ocean_grid()})
    # the shore's map for the surf: R metres to the nearest rock (0 .. 64 m over 0 .. 1), G the land itself
    size, px = 768.0, 1024
    sx0, sy0 = -384.0, -40.0
    xs = sx0 + (np.arange(px) + 0.5) * size / px
    ys = sy0 + (np.arange(px) + 0.5) * size / px
    ii = np.clip((xs - g.x0) / g.cell - 0.5, 0, g.nx - 1)
    jj = np.clip((ys - g.y0) / g.cell - 0.5, 0, g.ny - 1)
    rock = H > 0
    dist = ndimage.distance_transform_edt(~rock) * g.cell
    dd = ndimage.map_coordinates(dist, np.meshgrid(ii, jj, indexing="ij"), order=1, mode="nearest")
    ll = ndimage.map_coordinates(rock.astype(np.float32), np.meshgrid(ii, jj, indexing="ij"), order=1, mode="nearest")
    img = np.zeros((px, px, 3), np.uint8)
    img[..., 0] = np.clip(dd / 64.0, 0, 1).T[::-1] * 255          # (rows: north at the top)
    img[..., 1] = ll.T[::-1] * 255
    # B: the weather side. The swell runs to the north-east: water with rock close down-swell of it is where it breaks
    n = int(1.0 / g.cell)
    expo = np.zeros(H.shape, np.float32)
    for k in range(1, 46, 2):
        sh = int(round(k * 0.707 * n))
        expo = np.maximum(expo, np.roll(rock, (-sh, -sh), axis=(0, 1)) * (1.0 - k / 46.0) ** 0.6)
    expo = ndimage.gaussian_filter(expo * (~rock), 4.0) * (0.55 + 0.9 * g.noise(22.0, 61, 2))
    ee = ndimage.map_coordinates(expo, np.meshgrid(ii, jj, indexing="ij"), order=1, mode="constant")
    img[..., 2] = np.clip(ee, 0, 1).T[::-1] * 255
    Image.fromarray(img).save(os.path.join(out, "T_SeaCliff_Shore.png"))
    cam = Cam(**CAM)
    loc, pitch, yaw, hfov = cam.unreal()
    # the stage: a watch tower and two files of swordsmen on the yard, each on its own column's height
    def zat(x, y):
        return float(H[int((x - g.x0) / g.cell), int((y - g.y0) / g.cell)])
    stage = dict(buildings=[dict(mesh="/Game/Voxel/Meshes/SM_WatchTower", x=PAD[0] + 1.25, y=PAD[1] + 2.25, z=zat(PAD[0] + 1.25, PAD[1] + 2.25), yaw=180.0)],
                 troops=[dict(kind="Swordsman", x=PAD[0] - 2.75 + 1.5 * (k % 4), y=PAD[1] - 2.25 - 1.5 * (k // 4),
                              z=zat(PAD[0] - 2.75 + 1.5 * (k % 4), PAD[1] - 2.25 - 1.5 * (k // 4)), yaw=180.0) for k in range(8)],
                 focus=[PAD[0], PAD[1], zat(PAD[0], PAD[1])])
    layout = dict(stage=stage, camera=dict(location=loc, pitch=pitch, yaw=yaw, hfov=hfov, width=CAM["w"], height=CAM["h"], metres=CAM),
                  sun=SUN, shore=dict(x0=sx0, y0=sy0, size=size), bounds=[X0, Y0, X1, Y1], meshes=stats, mesa=MESA, scrub=nb, cloud_centre=[-100.0, 100.0])
    with open(os.path.join(SRC, "seacliff.json"), "w") as f:
        json.dump(layout, f, indent=1)
    print(json.dumps(stats))
    np.savez_compressed(os.path.join(SRC, "seacliff_plan.npz"), H=H.astype(np.float32), d=p["d"].astype(np.float32))


if __name__ == "__main__":
    main(sys.argv[1:])
