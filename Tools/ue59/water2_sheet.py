#!/usr/bin/env python3
"""The game's own water sheet of a second-generation map (the mesh of the actor tagged Water: not drawn, but what the
path grid, the wading rule, the shore map and the fog ask where water lies) made again from the map's record of the
ground, WITHOUT running the map's whole plan (Docs/UE59/WATER_GEN2.md, "The sheet and the bed must agree"):

    Tools/.venv/Scripts/python.exe Tools/ue59/water2_sheet.py highcliff | valley2 [--out <folder>] [--compare <old .bin>]
    python Tools/ue_py.py -c "MAP='highcliff'; exec(open(r'<abs>/Tools/ue59/water2_sheet.py', encoding='utf-8').read())" 900

The first (the tools' Python) reads SourceArt/<map>_terrain.npz and writes Saved/<Name>/SM_<Name>Water.bin, the very
quads the plan writes (valley_plan.water_quads over the record's water, chunk by chunk). The second (the editor) bakes
that one mesh over /Game/UE59/<Name>/SM_<Name>Water with Tools/ue59/build_valley.py's baker and the material the old
mesh had; the level is not touched (its actor names the mesh by its path).

Why it exists: on 10 Dec 2026 the shores' beds were cut again (the record, the ground's meshes and the drawn surface,
SM_<Name>Water2) and this sheet was not baked again. Every column the cut had newly put under water was still dry land
to the game: no wading pace, no wake, no splash and "0 cm from the shore" in the first metres off every beach, and
beds deeper than a unit wades walked on as ground. --compare counts the cells whose water the two sheets disagree on.
"""
import os
import sys

MAPS = dict(valley2=dict(record="valley2_terrain.npz", half=320.0, name="Valley2"), highcliff=dict(record="highcliff_terrain.npz", half=280.0, name="Highcliff"),
            perazim=dict(record="perazim_terrain.npz", half=360.0, name="Perazim"),
            valley=dict(record="valley_terrain.npz", half=320.0, name="Valley"))
CHUNK = 160

try:
    import unreal
except ImportError:
    unreal = None


def top_cells(path, half, cell, n):
    """Which of the record's cells a sheet's level faces cover (the sheet's .bin)."""
    import struct
    import numpy as np
    out = np.zeros((n, n), bool)
    with open(path, "rb") as f:
        (slots,) = struct.unpack("<i", f.read(4))
        for _ in range(slots):
            _, k = struct.unpack("<ii", f.read(8))
            v = np.frombuffer(f.read(k * 48), np.float32).reshape(k, 4, 3)
            nr = np.frombuffer(f.read(k * 12), np.float32).reshape(k, 3)
            f.read(k * 32 + k * 48)
            for q in v[nr[:, 2] > 0.5]:
                x0, x1 = q[:, 0].min() / 100.0, q[:, 0].max() / 100.0
                y0, y1 = -q[:, 1].max() / 100.0, -q[:, 1].min() / 100.0
                out[int(round((y0 + half) / cell)):int(round((y1 + half) / cell)), int(round((x0 + half) / cell)):int(round((x1 + half) / cell))] = True
    return out


def plan(argv):
    import numpy as np
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    sys.path.insert(0, os.path.join(root, "Tools", "ue59"))
    from valley_plan import Quads, water_quads, write_quads
    M = MAPS[argv[0]]
    d = np.load(os.path.join(root, "SourceArt", M["record"]))
    w, h = d["water"].astype(np.float64), d["h"].astype(np.float64)
    n = w.shape[0]
    cell = 2.0 * M["half"] / n
    G = dict(xs=-M["half"] + cell * (np.arange(n) + 0.5), h=h, water=w, hole=None, cell=cell)
    wq = Quads()
    for cj in range(n // CHUNK):
        for ci in range(n // CHUNK):
            q = water_quads(G, ci * CHUNK, (ci + 1) * CHUNK, cj * CHUNK, (cj + 1) * CHUNK)
            if q:
                for s, v in q.q.items():
                    wq.q.setdefault(0, []).extend(v)
    out = argv[argv.index("--out") + 1] if "--out" in argv else os.path.join(root, "Saved", M["name"])
    os.makedirs(out, exist_ok=True)
    path = os.path.join(out, "SM_%sWater.bin" % M["name"])
    old = argv[argv.index("--compare") + 1] if "--compare" in argv else None
    before = top_cells(old, M["half"], cell, n) if old and os.path.exists(old) else None
    k = write_quads(path, wq)
    wet = ~np.isnan(w)
    now = top_cells(path, M["half"], cell, n)
    print("%s: %d quads; the record has %d wet cells, the sheet covers %d of them (and %d dry ones)" % (path, k, int(wet.sum()), int((now & wet).sum()), int((now & ~wet).sum())))
    if before is not None:
        depth = np.where(wet, w - h, 0.0)
        gone, new = before & ~now, now & ~before
        print("against %s: %d cells of water the old sheet did not have (%d of them wading water, to 0.85 m; %d deeper), %d it had that are dry now" % (
            old, int(new.sum()), int((new & (depth <= 0.85)).sum()), int((new & (depth > 0.85)).sum()), int(gone.sum())))


def bake():
    eal = unreal.EditorAssetLibrary
    if unreal.get_editor_subsystem(unreal.LevelEditorSubsystem) is None:
        raise RuntimeError("the editor only (this is a game)")
    M = MAPS[globals().get("MAP") or "highcliff"]
    name = "SM_%sWater" % M["name"]
    path = "/Game/UE59/%s/%s" % (M["name"], name)
    old = eal.load_asset(path)
    material = old.get_material(0) if old else None
    root = os.path.abspath(unreal.Paths.project_dir())
    V = {"VALLEY": M["name"], "STEPS": ["-"], "__name__": "build_valley"}
    exec(open(os.path.join(root, "Tools", "ue59", "build_valley.py"), encoding="utf-8").read(), V)
    if globals().get("QUADS"):
        V["QUADS"] = globals()["QUADS"]
    old = None
    tris = V["bake"](name, True, False, material or V["water_material"]())
    print("%s baked: %d triangles, material %s" % (path, tris, material.get_name() if material else "the baker's own"))


if unreal is not None:
    bake()
elif __name__ == "__main__":
    plan(sys.argv[1:])
