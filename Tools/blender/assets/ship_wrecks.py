"""What a ship breaks into when it is sunk (the owner, 2026-12-03: "1-2 pieces break off, then the main ship sinks
rather than crumbling"): for each kind of ship its hull WITHOUT the pieces and each piece as a mesh of its own, all in
the ship's own space (the game swaps the hull's mesh for the wreck's the moment it is sunk and puts the pieces where
they were: nothing is seen to change until they fall; UVLWaterFX, VLWaterFX.*).

  SM_TroopShip_Wreck   _WreckA: the mast with its yard, sail and rigging   _WreckB: the crow's nest and the topmast
  SM_Galleon_Wreck     _WreckA: the main mast, its sails and the rigging   _WreckB: the mizzen mast and its sail
  SM_Transport_Wreck   _WreckA: the mast, yard, sail and rigging           _WreckB: the fighting top and the topmast
  SM_ScoutBoat_Wreck   _WreckA: the mast, the mainsail and the rigging     _WreckB: the jib

Nothing is modelled twice: each ship's own script builds it (its build()), and its faces are dealt out here by the part
they belong to (the sail, the rigging, a pennant) and, for the hull's own grid, by a box round the mast. Where a mast is
cut through, both sides get a cap of the mast's own wood. The ships' own meshes, deck files and previews are not touched.

Run:  blender -b --factory-startup --python Tools/blender/assets/ship_wrecks.py -- [--out DIR] [--only troopship,galleon] [--render]
(--out: where the glTFs go, default SourceArt/Meshes; --render: a picture of each, the pieces lifted off, in
SourceArt/Previews/wreck_<ship>.png). Then import: ONLY=[...] of Tools/ue/import_assets.py and Tools/ue/import_wrecks.py.
"""
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.dirname(HERE)]
ARGS = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
OUT = ARGS[ARGS.index("--out") + 1] if "--out" in ARGS else None
ONLY = ARGS[ARGS.index("--only") + 1].split(",") if "--only" in ARGS else None
RENDER = "--render" in ARGS
VX = 0.125      # the hulls' voxel, metres


def spec(mod, ns):
    """Per ship: (piece's letter, the parts it takes whole, boxes of the hull's grid in hull voxels (x0, x1, half y, z0,
    z1), caps (x0, x1, y0, y1, z))."""
    g = ns.get
    if mod in ("troopship", "transport"):
        mx, cut, top = g("MAST_X"), g("DECK_Z") + 8, g("NEST_Z") - 4
        return [("A", ("sail", "rigging"), [(mx - 8, mx + 14, 12, cut, top)], [(mx - 1, mx + 7, -4, 4, cut)]),
                ("B", ("pennantMast",), [(mx - 8, mx + 14, 12, top, 9999)], [(mx, mx + 6, -3, 3, top)])]
    if mod == "galleon":
        mx, cut, zx, zcut = g("MAST_X"), g("DECK_Z") + 8, g("MIZ_X"), g("CASTLE_Z") + 6
        return [("A", ("sailMain", "sailTop", "rigging", "pennantMain"), [(mx - 8, mx + 14, 12, cut, 9999)], [(mx - 1, mx + 7, -4, 4, cut)]),
                ("B", ("sailMizzen", "pennantMizzen"), [(zx - 4, zx + 8, 6, zcut, 9999)], [(zx, zx + 4, -2, 2, zcut)])]
    if mod == "scoutboat":
        mx, cut = g("MAST_X"), g("RAIL_Z") + 2
        return [("A", ("mainsail", "rigging", "pennantMast"), [(mx - 3, min(mx + 7, g("CABIN")[0]), 5, cut, 9999)], [(mx, mx + 4, -2, 2, cut)]),
                ("B", ("jib",), [], [])]
    raise KeyError(mod)


def arrays(voxes):
    """V.join's own gathering of the parts' faces, and which part each face is of."""
    import math
    parts, slots, owner = [], [], []
    for v in voxes:
        a = v.mesh_arrays()
        if a is None:
            continue
        verts = a["verts"]
        k = v.rot % 4
        if k:
            ang = k * math.pi / 2
            ca, sa = round(math.cos(ang)), round(math.sin(ang))
            x, y = verts[..., 0].copy(), verts[..., 1].copy()
            verts = verts.copy()
            verts[..., 0] = x * ca - y * sa
            verts[..., 1] = x * sa + y * ca
        verts = verts + np.array(v.offset, np.float32)
        remap = []
        for s in a["slots"]:
            if s not in slots:
                slots.append(s)
            remap.append(slots.index(s))
        parts.append((verts, a["uvs"], a["cols"], a["tris"], np.array(remap, np.int32)[a["slot"]],
                      a["alpha"] if "alpha" in a else np.zeros(a["verts"].shape[:2], np.float32)))
        owner += [v.name] * len(verts)
    cat = [np.concatenate([p[i] for p in parts]) for i in range(6)]
    return cat, slots, np.array(owner)


def cap(cat, ref, rect, up):
    """One more face: a flat lid over a cut mast, coloured as the mast's face `ref`."""
    x0, x1, y0, y1, z = [c * VX for c in rect]
    quad = np.array([[x0, y0, z], [x1, y0, z], [x1, y1, z], [x0, y1, z]], np.float32)
    tri = cat[3][ref]
    n = np.cross(quad[tri[1]] - quad[tri[0]], quad[tri[2]] - quad[tri[0]])
    if (n[2] > 0) != up:
        quad = quad[::-1].copy()
    return [quad[None], cat[1][ref][None], cat[2][ref][None], cat[3][ref][None], cat[4][ref][None], cat[5][ref][None]]


def split(mod, ns, V):
    made = {}
    name = ns["NAME"]

    def fake(voxes, nm="x", collection=None):
        cat, slots, owner = arrays(voxes)
        mid = cat[0].mean(axis=1) / VX          # each face's middle, in hull voxels
        hull = owner == "hull"
        taken = np.zeros(len(owner), bool)
        out = []
        for letter, names, boxes, caps in spec(mod, ns):
            pick = np.isin(owner, names)
            for (x0, x1, hy, z0, z1) in boxes:
                pick |= hull & (mid[:, 0] >= x0) & (mid[:, 0] <= x1) & (np.abs(mid[:, 1]) <= hy) & (mid[:, 2] >= z0) & (mid[:, 2] < z1)
            pick &= ~taken
            taken |= pick
            out.append((letter, pick, caps))
        pieces = []
        hull_extra = []
        for letter, pick, caps in out:
            sel = [c[pick] for c in cat]
            for rect in caps:
                # the mast's own wood: a side face of it just over the cut
                near = np.where(pick & hull & (np.abs(mid[:, 2] - rect[4] - 1.0) < 1.5) & (mid[:, 0] > rect[0] - 1) & (mid[:, 0] < rect[1] + 1))[0]
                if len(near) == 0:
                    print("  %s: no face of the mast by the cut at z %s (no cap)" % (letter, rect[4]))
                    continue
                lid = cap(cat, near[0], rect, up=False)
                sel = [np.concatenate([a, b]) for a, b in zip(sel, lid)]
                hull_extra.append(cap(cat, near[0], rect, up=True))
            pieces.append((letter, sel, int(pick.sum())))
        keep = [c[~taken] for c in cat]
        # (a cap on the hull's side only where the hull keeps the stump under it: a piece cut off another piece does not)
        for lid, (letter, pick, caps) in zip(hull_extra, out):
            pass
        for (letter, pick, caps) in out:
            for rect in caps:
                under = (~taken) & hull & (np.abs(mid[:, 2] - rect[4] + 1.0) < 1.5) & (mid[:, 0] > rect[0] - 1) & (mid[:, 0] < rect[1] + 1) & (np.abs(mid[:, 1]) < 6)
                if under.any():
                    keep = [np.concatenate([a, b]) for a, b in zip(keep, cap(cat, np.where(under)[0][0], rect, up=True))]
                else:
                    # the stump under it belongs to another piece (the topmast off the mast): that piece gets the lid
                    for i, (l2, sel2, n2) in enumerate(pieces):
                        if l2 != letter:
                            lower = [o for o in out if o[0] == l2][0][1]
                            ref = np.where(lower & hull & (np.abs(mid[:, 2] - rect[4] + 1.0) < 1.5) & (mid[:, 0] > rect[0] - 1) & (mid[:, 0] < rect[1] + 1))[0]
                            if len(ref):
                                pieces[i] = (l2, [np.concatenate([a, b]) for a, b in zip(sel2, cap(cat, ref[0], rect, up=True))], n2)
                                break
        obs = [V.mesh_object(name + "_Wreck", keep[0], keep[1], keep[2], keep[3], keep[4], slots, (), collection, keep[5])]
        print("%s_Wreck: %d faces of %d" % (name, len(keep[0]), len(owner)))
        for letter, sel, n in pieces:
            ob = V.mesh_object("%s_Wreck%s" % (name, letter), sel[0], sel[1], sel[2], sel[3], sel[4], slots, (), collection, sel[5])
            lo, hi = sel[0].reshape(-1, 3).min(axis=0), sel[0].reshape(-1, 3).max(axis=0)
            print("%s_Wreck%s: %d faces, %s .. %s m" % (name, letter, len(sel[0]), np.round(lo, 2), np.round(hi, 2)))
            obs.append(ob)
        made["obs"] = obs
        return obs[0]

    real = V.join
    V.join = fake
    try:
        ns["build"]()
    finally:
        V.join = real
    return made["obs"]


def main():
    import bpy
    for mod in ("troopship", "galleon", "transport", "scoutboat"):
        if ONLY and mod not in ONLY:
            continue
        p = os.path.join(HERE, mod + ".py")
        ns = {"__file__": p, "__name__": mod}
        argv, sys.argv = sys.argv, ["blender", "--", "--no-render"]
        exec(compile(open(p).read(), p, "exec"), ns)
        sys.argv = argv
        V = ns["V"]
        V.reset_scene()
        obs = split(mod, ns, V)
        for ob in obs:
            V.export_gltf(ob, path=os.path.join(OUT or V.MESHES, ob.name + ".gltf"), collision="none", extra=dict(wreck_of=ns["NAME"]))
        if RENDER:
            for i, ob in enumerate(obs[1:]):
                ob.location = (0.0, 0.0, 3.0 + 2.0 * i)       # the pieces lifted off, to see the cuts
            GB = ns["GB"]
            GB.CPU = True
            GB.render(os.path.join(V.PREVIEWS, "wreck_%s.png" % mod), target=(0.5, 0, 7.0), az=35, el=30, dist=70, lens=50, res=(960, 640),
                      sun_az=-130, sun_el=35, samples=8)
        for ob in obs:
            bpy.data.objects.remove(ob)


if __name__ == "__main__":
    main()
