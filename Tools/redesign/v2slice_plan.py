#!/usr/bin/env python3
"""Phase B of the redesign: a slice of Valley V2 (Lanternwick Falls) in the new look, inside the real map.

    Tools/.venv/Scripts/python.exe Tools/redesign/v2slice_plan.py

THE SLICE is x -320 .. -80, y -240 .. 80 (240 x 320 m): V2's ground is baked in 80 m chunks, so the slice is twelve
whole chunks, the smallest block of them that holds the west quarry (-242, -22), the south-west base (town0, round
-212, -164), the west bridge (-111, -92) and the terraces between. Its heights are V2's own, cell for cell
(SourceArt/valley2_terrain.npz): navigation, pads, ramps and the walk flood are unchanged, and there is no seam.
(Not done here: the taller terrace faces. See Docs/UE59/VALLEY_V2.md, "The slice".)

Writes SourceArt/Redesign/V2Slice/: the slice's ground (SM_V2Slice_Ground_<i>_<j>, V2's chunk indices), the facing of
every face a metre high or more, the dressing by rule and by cull group, blockers, the ground's masks
(a 320 m square from (-320, -240)) and v2slice.json; Tools/redesign/build_v2slice.py puts them into L_ValleyV2.
"""
import json
import math
import os
import sys
import time

import numpy as np
from scipy import ndimage as ndi
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rdkit as K
import rdassets as A
import rddress as D
import lookmine_plan as LP
from rdkit import Mesh, rot_z

OUT = os.path.join(K.OUT, "V2Slice")
CELL, HALF = 0.5, 320.0
X0, Y0, X1, Y1 = -320.0, -240.0, -80.0, 80.0          # the slice
MX0, MY0, MSIZE = -320.0, -240.0, 320.0               # the masks' square
MF = 2
CH = 160                                              # cells a chunk (80 m)
GRASS, DIRT, STONE, GRAVEL, MOSSY, COBBLE, PATH = 0, 1, 2, 3, 4, 5, 9
QUARRY = (-242.0, -22.0)
SEED = 23


def main():
    t0 = time.time()
    os.makedirs(OUT, exist_ok=True)
    T = np.load(os.path.join(K.ROOT, "SourceArt", "valley2_terrain.npz"))
    lay = json.load(open(os.path.join(K.ROOT, "SourceArt", "valley2.json")))
    j0, j1, i0, i1 = int((X0 + HALF) / CELL), int((X1 + HALF) / CELL), int((Y0 + HALF) / CELL), int((Y1 + HALF) / CELL)
    mj1, mi1 = int((MX0 + MSIZE + HALF) / CELL), int((MY0 + MSIZE + HALF) / CELL)
    win = (slice(i0, mi1), slice(j0, mj1))                       # the masks' square (it holds the slice)
    H, mat, wet = T["h"][win].astype(np.float64), T["mat"][win], T["wet"][win].astype(np.float64) / 255.0
    water = ~np.isnan(T["water"][win])
    ny, nx = H.shape
    X, Y = D.grid_xy(H.shape, CELL, MX0, MY0)
    F = D.analyse(H, CELL, sun=(0.5, 0.87, 46.0))
    FM = {k: D.up(v, MF, 1 if v.dtype != bool else 0) for k, v in F.items()}
    up0 = lambda a: D.up(np.asarray(a, np.float64), MF, 0)
    up1 = lambda a: D.up(np.asarray(a, np.float64), MF, 1)
    # ---- the ground's layers from V2's own plan: worn = its earth, gravel, cobble and paths; a track = its paths
    path = mat == PATH
    track_d = up1(ndi.distance_transform_edt(~path) * CELL) if path.any() else np.full((ny * MF, nx * MF), 99.0)
    worn = np.isin(mat, (DIRT, GRAVEL, COBBLE, PATH)) | (np.hypot(X - QUARRY[0], Y - QUARRY[1]) < 13.0) & (F["slope"] < 0.2)
    L = D.ground_layers(FM, up0(worn), track_d, 1.5, CELL / MF, MX0, MY0, SEED, [(QUARRY[0], QUARRY[1] - 3.0, 12.0)])
    MXg, MYg = D.grid_xy((ny * MF, nx * MF), CELL / MF, MX0, MY0)
    n2 = K.value_noise(MXg, MYg, 2.2, SEED + 5)
    dwater = up1(ndi.distance_transform_edt(~water) * CELL) if water.any() else np.full(track_d.shape, 99.0)
    bank = 1.0 - D.smooth(0.4, 3.2, dwater)                      # river banks and point bars: gravel, wet stone by the water
    L["gravel"] = np.clip(np.maximum.reduce([L["gravel"], bank * (0.55 + 0.7 * n2), up0(mat == GRAVEL) * (0.5 + 0.6 * n2)]), 0, 1)
    L["cobble"] = np.clip(np.maximum.reduce([L["cobble"], (1.0 - D.smooth(0.0, 1.3, dwater)) * (0.4 + 0.8 * n2), up0(np.isin(mat, (STONE, MOSSY, COBBLE))) * 0.95]), 0, 1)
    qd = np.hypot(MXg - QUARRY[0], MYg - QUARRY[1])              # the quarry's floor and yard: gravel and cobble
    L["gravel"] = np.clip(np.maximum(L["gravel"], (1.0 - D.smooth(9.0, 15.0, qd)) * (0.45 + 0.6 * n2) * up0(F["slope"] < 0.3)), 0, 1)
    L["moss"] = np.clip(np.maximum(L["moss"], up1(wet) * 0.55 * (1.0 - L["path"]) + up0(mat == MOSSY) * 0.7), 0, 1)
    L["dirt"] = np.clip(np.maximum(L["dirt"], up0(mat == DIRT) * 0.9), 0, 1)
    # ---- the faces: cut and broken stone over every face a metre high or more (not the river's own banks under water)
    sl = (slice(0, i1 - i0), slice(0, j1 - j0))                  # the slice inside the masks' square
    zone = np.zeros(H.shape, bool)
    zone[sl] = True
    zone &= ~water
    runs = [r for r in LP.wall_runs(H, MX0, MY0, CELL, zone) if not water[min(ny - 1, max(0, int((r[0][1] + r[2][1] * 0.3 - MY0) / CELL))), min(nx - 1, max(0, int((r[0][0] + r[2][0] * 0.3 - MX0) / CELL)))]]

    def shelter_at(x, y):
        j, i = int(np.clip((x - MX0) / CELL, 0, nx - 1)), int(np.clip((y - MY0) / CELL, 0, ny - 1))
        return float(max(F["shelter"][i, j], 0.7 * F["shade"][i, j], 0.8 * wet[i, j]))

    face_mesh, nblocks = LP.facing(runs, np.random.default_rng(SEED + 1), shelter_at, None)
    # ---- the dressing: by rule; nothing in the water, nothing tall or blocking on the base's building ground
    allow_soft = zone.copy()       # (grass, ferns and flowers: on the base's building ground too; 10 Dec 2026)
    allow = zone.copy()
    for b in lay["buildable"]:
        allow &= ~((((X - b["centre"][0]) / (b["radii"][0] + 2.0)) ** 2 + ((Y - b["centre"][1]) / (b["radii"][1] + 2.0)) ** 2) < 1.0)
    props = [("SM_RD_Crane", -250.0, -25.0, 20.0), ("SM_RD_Shed", -231.0, -30.0, 60.0), ("SM_RD_Cart", -244.0, -29.0, 200.0), ("SM_RD_Pallet_C", -234.0, -19.0, 10.0),
             ("SM_RD_Pallet_A", -236.5, -16.0, -8.0), ("SM_RD_Pallet_B", -252.0, -18.0, 80.0), ("SM_RD_Planks", -229.0, -24.0, 30.0), ("SM_RD_Crate_B", -247.0, -33.0, 15.0),
             ("SM_RD_Barrel", -233.5, -26.0, 0.0), ("SM_RD_LanternPost", -244.5, -37.0, 0.0), ("SM_RD_LanternPost", -236.0, -37.0, 180.0)]
    hat = lambda x, y: float(H[int((y - MY0) / CELL), int((x - MX0) / CELL)])
    plist = [dict(mesh=m, pos=[x, y, round(hat(x, y), 3)], yaw=yaw, scale=1.0) for (m, x, y, yaw) in props]
    keep = [(p["pos"][0], p["pos"][1], {"SM_RD_Shed": 3.8, "SM_RD_Crane": 2.8}.get(p["mesh"], 1.2)) for p in plist]
    keep += [(i["pos"][0], i["pos"][1], 2.0) for i in lay["instances"] if X0 < i["pos"][0] < X1 and Y0 < i["pos"][1] < Y1 and not i["mesh"].startswith("SM_Wheat")]
    keep += [(t[0], t[1], 1.2) for t in lay.get("trees", []) if isinstance(t, (list, tuple)) and X0 < t[0] < X1 and Y0 < t[1] < Y1]
    # (V2's own old cover of grass still stands in the slice's forest: the short grass here is thinned so the two do not pile up.
    # 8 Dec 2026, less vegetation: every plant about 40 % fewer, wider bare gaps (gap 0.44, was the kit's 0.36), the
    # flowers halved on open ground and drawn to the ledges (ledge_flowers 1.6, was 1.0). Was: grass 0.6, tallgrass 0.3,
    # fern 0.36, bluebell 0.13, white 0.08, poppy 0.04, bush 0.004, weed 0.5)
    things = D.scatter(H, CELL, MX0, MY0, F, L, MF, SEED + 3, rules=dict(grass=0.45, tallgrass=0.23, fern=0.26, bluebell=0.095, white=0.06, poppy=0.03, bush=0.0024,
                       weed=0.32, ledge_flowers=1.6, gap=0.44, pebble_toe=1.0, pebble_track=0.5), keep_out=keep, allow=allow, allow_soft=allow_soft)
    # ---- the decoration rules (as L_LookMine): blockers over 15 cm, cull groups, what is culled is in the ground
    col = Mesh("SM_V2Slice_Decor_Col")
    cover = np.zeros(L["moss"].shape)
    res = CELL / MF
    for (k, x, y, z, yaw, sc, tint) in things:
        j, i = int((x - MX0) / res), int((y - MY0) / res)
        if not (1 <= i < cover.shape[0] - 1 and 1 <= j < cover.shape[1] - 1):
            continue
        if "Pebble" in k:
            L["gravel"][i - 1:i + 2, j - 1:j + 2] = np.maximum(L["gravel"][i - 1:i + 2, j - 1:j + 2], 0.42)
        elif any(t in k for t in ("Fern", "Bluebell", "Poppy", "WhiteFlower")):
            cover[i - 1:i + 2, j - 1:j + 2] += 0.3
        if any(t in k for t in ("Rubble", "CutBlock", "Bush")):
            lo, hi = A.get(k).bounds()
            if hi[2] * sc > 0.15:
                w = max(0.3, min(hi[0] - lo[0], hi[1] - lo[1]) * sc * 0.85)
                col.box((x, y, z + 0.6), (w, w, 1.2), "col", R=rot_z(yaw), edges=False, ground=1.0)
    to8 = lambda a: np.clip(np.round(a * 255.0), 0, 255).astype(np.uint8)
    Image.fromarray(np.dstack([to8(L[k]) for k in ("dirt", "path", "gravel", "cobble")])[::-1], "RGBA").save(os.path.join(OUT, "T_V2Slice_MaskA.png"))
    Image.fromarray(np.dstack([to8(L["moss"]), to8(L["lush"]), to8(L["shade"]), to8(np.clip(cover, 0, 1))])[::-1], "RGBA").save(os.path.join(OUT, "T_V2Slice_MaskB.png"))
    # ---- bake
    chunks = dict(ground=[], facing=[], scatter=[], pebbles=[], flowers=[], plants=[], ferns=[], bushes=[], blockers=[])
    grass = np.clip(1.0 - np.maximum.reduce([L["dirt"], L["path"], L["gravel"] * 0.9, L["cobble"]]), 0, 1)[1::2, 1::2]
    lip = np.clip(grass * 1.2, 0, 1)
    nquads = 0
    for ci in range((i1 - i0) // CH):
        for cj in range((j1 - j0) // CH):
            a0, a1, b0, b1 = max(0, ci * CH - 1), min(ny, (ci + 1) * CH + 1), max(0, cj * CH - 1), min(nx, (cj + 1) * CH + 1)
            ghost = np.ones((a1 - a0, b1 - b0), bool)
            ghost[ci * CH - a0:(ci + 1) * CH - a0, cj * CH - b0:(cj + 1) * CH - b0] = False
            # (V2's chunk indices: x then y, from the map's south-west corner)
            name = "SM_V2Slice_Ground_%d_%d" % (int((MX0 + cj * CH * CELL + HALF) / 80.0), int((MY0 + ci * CH * CELL + HALF) / 80.0))
            gm = LP.terrain(name, H[a0:a1, b0:b1], MX0 + b0 * CELL, MY0 + a0 * CELL, CELL, lip[a0:a1, b0:b1], zone[a0:a1, b0:b1], ghost=ghost)
            gm.export(OUT, collision="complex")
            chunks["ground"].append(gm.name)
            nquads += gm.count()
    side = lambda g: 28.0 if g == "pebbles" else 80.0
    groups = {}
    for slot, quads in face_mesh.q.items():
        for qd_ in quads:
            c = qd_[0].mean(axis=0)
            key = ("facing", int((c[1] - MY0) // 80.0), int((c[0] - MX0) // 80.0))
            groups.setdefault(key, Mesh("SM_V2Slice_Facing_%d_%d" % key[1:])).q.setdefault(slot, []).append(qd_)
    counts = {}
    for (k, x, y, z, yaw, sc, tint) in things:
        kind = k[6:-2] if k[-2] == "_" else k[6:]
        counts[kind] = counts.get(kind, 0) + 1
        # (shrubs in a group of their own: they cast no shadow, the style guide's rule; the stones they were baked with do)
        g = "bushes" if "Bush" in k else "pebbles" if "Pebble" in k else "flowers" if any(t in k for t in ("Bluebell", "Poppy", "WhiteFlower")) else "ferns" if "Fern" in k else "plants" if "plants" in A.get(k).q else "scatter"
        key = (g, int((y - MY0) // side(g)), int((x - MX0) // side(g)))
        groups.setdefault(key, Mesh("SM_V2Slice_%s_%d_%d" % ((g.capitalize(),) + key[1:]))).add(A.get(k), (x, y, z), yaw, sc, tint)
    for key in sorted(groups):
        groups[key].export(OUT)
        chunks[key[0]].append(groups[key].name)
        nquads += groups[key].count()
    if col.count():
        col.export(OUT)
        chunks["blockers"].append(col.name)
    fz = lambda x, y: round(float(T["h"][int((y + HALF) / CELL), int((x + HALF) / CELL)]), 2)
    out = dict(name="V2Slice", rect=[X0, Y0, X1, Y1], mask=dict(x0=MX0, y0=MY0, size=MSIZE), chunks=chunks, props=plist, counts=counts,
               stats=dict(blocks=nblocks, things=len(things), quads=nquads, decor_blockers=col.count() // 6),
               focus=dict(slice=[-200.0, -92.0, fz(-200.0, -92.0)], untouched=[200.0, 104.0, fz(200.0, 104.0)]))
    json.dump(out, open(os.path.join(K.OUT, "v2slice.json"), "w"), indent=1)
    print("v2 slice: %d ground chunks, %d facing blocks, %d things %s, %d blockers, %d quads; focus %s; %.0f s" % (
        len(chunks["ground"]), nblocks, len(things), dict(sorted(counts.items())), col.count() // 6, nquads, out["focus"], time.time() - t0))
    for nme, (x, y) in (("slice focus", (-200.0, -92.0)), ("untouched focus", (200.0, 104.0))):
        i, j = int((y + HALF) / CELL), int((x + HALF) / CELL)
        print("  %s: h %.2f, mat %d, water %s" % (nme, T["h"][i, j], T["mat"][i, j], not np.isnan(T["water"][i, j])))


if __name__ == "__main__":
    main()
