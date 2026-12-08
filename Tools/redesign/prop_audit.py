#!/usr/bin/env python3
"""A prop's parts, checked: nothing floats, nothing that should rest on something stops short of it.

    Tools/.venv/Scripts/python.exe Tools/redesign/prop_audit.py [SM_RD_Name ...] [--tol 0.02] [--all]

Every box and lump a prop is built of (rdkit.Mesh.box / .lump, and those of the meshes it adds) is recorded as a turned
box. Two parts TOUCH when their boxes overlap or come within `tol` (2 cm) of each other (a separating-axis test). A part
whose foot is within `tol` of the prop's ground (z 0; a bridge's deck: its foot under the water line) is GROUNDED, and so
is every part that touches a grounded part, through any chain. What is left is FLOATING: each loose group is printed
with its middle, its size, its slots and how far it is from the nearest other part.

With no names: Highcliff's props (hcassets.KINDS) and the redesign kit's props that Highcliff places (rdassets). Exit
code 1 when anything floats. The vines and plant cards are left out (a card hangs by design).
"""
import math
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import rdkit as K  # noqa: E402

_box, _lump, _add = K.Mesh.box, K.Mesh.lump, K.Mesh.add
SKIP_SLOTS = ("plants", "leaves", "glow")


def _rec(self):
    if not hasattr(self, "_prims"):
        self._prims = []
    return self._prims


def box(self, c, size, slot, R=None, *a, **kw):
    R_ = np.eye(3) if R is None else np.asarray(R, np.float64)
    _rec(self).append((np.asarray(c, np.float64), np.asarray(size, np.float64) * 0.5, R_, slot))
    return _box(self, c, size, slot, R, *a, **kw)


def lump(self, occ, cell, origin, slot, R=None, pos=(0, 0, 0), *a, **kw):
    occ = np.asarray(occ, bool)
    cell = np.asarray(cell, np.float64) * np.ones(3)
    origin = np.asarray(origin, np.float64)
    R_ = np.eye(3) if R is None else np.asarray(R, np.float64)
    idx = np.argwhere(occ)
    if len(idx):
        lo = origin + idx.min(axis=0) * cell
        hi = origin + (idx.max(axis=0) + 1) * cell
        c = np.asarray(pos, np.float64) + R_ @ ((lo + hi) * 0.5)
        _rec(self).append((c, (hi - lo) * 0.5, R_, slot))
    return _lump(self, occ, cell, origin, slot, R, pos, *a, **kw)


def add(self, other, pos=(0, 0, 0), yaw=0.0, scale=1.0, tint=None, R=None, slots=None):
    Rm = K.rot_z(yaw) if R is None else np.asarray(R, np.float64)
    sc = np.asarray(scale, np.float64) * np.ones(3)
    for (c, h, Rp, slot) in getattr(other, "_prims", []):
        # (a scaled turned box stays a box only for a uniform scale: the props use uniform scales)
        _rec(self).append((np.asarray(pos, np.float64) + Rm @ (c * sc), h * sc, Rm @ Rp, (slots or {}).get(slot, slot)))
    return _add(self, other, pos, yaw, scale, tint, R, slots)


K.Mesh.box, K.Mesh.lump, K.Mesh.add = box, lump, add
import rdassets as A  # noqa: E402
import hcassets as HC  # noqa: E402

# what Highcliff places of the redesign kit (highcliff_bake.props)
KIT = ["SM_RD_MinePortal", "SM_RD_LanternPost", "SM_RD_Cart", "SM_RD_Barrel", "SM_RD_Crate_A", "SM_RD_Crate_B", "SM_RD_Pickaxe", "SM_RD_Shovel",
       "SM_RD_Planks", "SM_RD_Pallet_A", "SM_RD_Pallet_C", "SM_RD_Shed", "SM_RD_Crane", "SM_RD_Fence_A", "SM_RD_Fence_B"]


def corners(c, h, R):
    s = np.array([[sx, sy, sz] for sx in (-1, 1) for sy in (-1, 1) for sz in (-1, 1)], np.float64)
    return c + (s * h) @ R.T


def gap(a, b):
    """The separating-axis distance between two turned boxes (<= 0: they overlap)."""
    (ca, ha, Ra), (cb, hb, Rb) = a, b
    axes = [Ra[:, i] for i in range(3)] + [Rb[:, i] for i in range(3)]
    for i in range(3):
        for j in range(3):
            v = np.cross(Ra[:, i], Rb[:, j])
            n = np.linalg.norm(v)
            if n > 1e-6:
                axes.append(v / n)
    d = cb - ca
    best = -1e9
    for ax in axes:
        ra = np.sum(ha * np.abs(Ra.T @ ax))
        rb = np.sum(hb * np.abs(Rb.T @ ax))
        best = max(best, abs(float(d @ ax)) - ra - rb)
    return best


def audit(name, tol=0.02, ground=0.0, quiet=False):
    K.Mesh.__init__  # (keep the patch)
    m = A.get(name) if name not in HC.KINDS else HC.KINDS[name][0]()
    prims = [(c, h, R, s) for (c, h, R, s) in getattr(m, "_prims", []) if s not in SKIP_SLOTS and np.min(h) > 1e-4]
    n = len(prims)
    if n == 0:
        return 0, []
    lo = np.array([corners(c, h, R).min(axis=0) for (c, h, R, s) in prims])
    hi = np.array([corners(c, h, R).max(axis=0) for (c, h, R, s) in prims])
    zmin = float(lo[:, 2].min())
    g0 = ground if ground is not None else zmin
    grounded = lo[:, 2] <= g0 + tol
    # (a grid of 1 m cells over the parts' bounds, so only near parts are tested)
    cells = {}
    for i in range(n):
        for gx in range(int(math.floor(lo[i, 0] - tol)), int(math.floor(hi[i, 0] + tol)) + 1):
            for gy in range(int(math.floor(lo[i, 1] - tol)), int(math.floor(hi[i, 1] + tol)) + 1):
                for gz in range(int(math.floor(lo[i, 2] - tol)), int(math.floor(hi[i, 2] + tol)) + 1):
                    cells.setdefault((gx, gy, gz), []).append(i)
    parent = list(range(n))

    def find(a):
        while parent[a] != a:
            parent[a] = parent[parent[a]]
            a = parent[a]
        return a

    tested = set()
    for members in cells.values():
        for ii in range(len(members)):
            for jj in range(ii + 1, len(members)):
                a, b = members[ii], members[jj]
                if (a, b) in tested or find(a) == find(b):
                    continue
                tested.add((a, b))
                if np.any(lo[a] > hi[b] + tol) or np.any(lo[b] > hi[a] + tol):
                    continue
                if gap(prims[a][:3], prims[b][:3]) <= tol:
                    parent[find(a)] = find(b)
    roots = {find(i) for i in range(n) if grounded[i]}
    loose = {}
    for i in range(n):
        if find(i) not in roots:
            loose.setdefault(find(i), []).append(i)
    out = []
    for r, idx in loose.items():
        l, h_ = lo[idx].min(axis=0), hi[idx].max(axis=0)
        others = [k for k in range(n) if k not in idx]
        near = min((gap(prims[i][:3], prims[k][:3]) for i in idx[:12] for k in others if not (np.any(lo[i] > hi[k] + 1.0) or np.any(lo[k] > hi[i] + 1.0))), default=float("nan"))
        out.append(dict(mid=((l + h_) * 0.5).round(2).tolist(), size=(h_ - l).round(2).tolist(), parts=len(idx), slots=sorted({prims[i][3] for i in idx}), gap=round(near, 3)))
    if not quiet:
        print("%-22s %5d parts, foot %.2f: %s" % (name, n, zmin, "OK" if not out else "%d FLOATING" % len(out)))
        for o in sorted(out, key=lambda o: -o["parts"])[:20]:
            print("    floating: %d parts at %s, size %s, %s, nearest part %s m away" % (o["parts"], o["mid"], o["size"], "/".join(o["slots"]), o["gap"]))
    return len(out), out


def main(argv):
    tol = float(argv[argv.index("--tol") + 1]) if "--tol" in argv else 0.02
    names = [a for a in argv if a.startswith("SM_")] or sorted(k for k in HC.KINDS if "Pine" not in k) + KIT
    ground = {"SM_RD_ArchBridge": None, "SM_RD_FootBridge": None}
    bad = 0
    for nm in names:
        k, _ = audit(nm, tol, ground.get(nm, 0.0))
        bad += k
    print("%d floating groups in %d props" % (bad, len(names)))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
