"""The redesign's mesh kit: irregular voxel art from boxes of any size and turn, chipped lumps and pixel cards.

Plain Python (numpy), no Blender: Tools/.venv's Python. Everything the redesign's look is built from goes through here
(Docs/UE59/REDESIGN_LOOK.md), so one vertex layout serves every material:

    UV0     the pixel texture, at TEXELS texels a metre (32: a texel is 3.125 cm, twice the old M_Voxel's density),
            128 x 128 tiles of 4 m. A box carries its texture with it (a turned beam's pixels turn with it).
    UV1     where the point is on its block's face, in metres from the face's lower left corner
    UV2     that face's width and height in metres  (UV1 + UV2: the material draws the block's own dark joint and
            light arris a texel wide, whatever the block's size: no texture has a block grid painted in)
    colour  RGB the block's tint (as seen on screen; multiplies the texture), A the moss it carries (0 .. 1: shelter)
            cards (plants): A is how far the wind moves the corner

Axes as the rest of the art pipeline: metres, +X east, +Y north, +Z up; a mesh's origin is its footprint's middle on the
ground. The .glb is written the way Blender's exporter writes the old assets (Y up), so Unreal's import puts a mesh at
(100 x, -100 y, 100 z) like every other.
"""
import json
import os
import struct

import numpy as np

TEXELS = 32.0                 # texels a metre
TEX = 128                     # the tiles' size in texels
T = 1.0 / TEXELS              # a texel in metres
UVS = TEXELS / TEX            # UV0 a metre

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.path.join(ROOT, "SourceArt", "Redesign")


def srgb_to_linear(c):
    c = np.asarray(c, dtype=np.float32)
    return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)


def hexc(h):
    h = h.lstrip("#")
    return np.array([int(h[i:i + 2], 16) / 255.0 for i in (0, 2, 4)], np.float32)


def snap(v, step=T):
    return np.round(np.asarray(v, np.float64) / step) * step


def rot_z(deg):
    a = np.radians(deg)
    c, s = np.cos(a), np.sin(a)
    return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]], np.float64)


def rot_x(deg):
    a = np.radians(deg)
    c, s = np.cos(a), np.sin(a)
    return np.array([[1, 0, 0], [0, c, -s], [0, s, c]], np.float64)


def rot_y(deg):
    a = np.radians(deg)
    c, s = np.cos(a), np.sin(a)
    return np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]], np.float64)


def hash2(ix, iy, seed=0):
    """Integers -> 0..1, the same on every machine."""
    M = 0xFFFFFFFF
    h = ((np.asarray(ix, np.int64) & M) * 73856093) ^ ((np.asarray(iy, np.int64) & M) * 19349663) ^ ((int(seed) * 83492791) & M)
    h = h & M
    h = ((h ^ (h >> 13)) * 1274126177) & M
    h = h ^ (h >> 16)
    return (h & 0xFFFFFF).astype(np.float64) / float(0xFFFFFF)


def value_noise(x, y, scale, seed=0, octaves=3):
    """Smooth 2-D value noise, 0..1, on arrays of metres."""
    x = np.asarray(x, np.float64)
    y = np.asarray(y, np.float64)
    out = np.zeros(np.broadcast(x, y).shape)
    amp, tot = 1.0, 0.0
    for o in range(octaves):
        fx, fy = x / scale, y / scale
        ix, iy = np.floor(fx).astype(np.int64), np.floor(fy).astype(np.int64)
        tx, ty = fx - ix, fy - iy
        tx, ty = tx * tx * (3 - 2 * tx), ty * ty * (3 - 2 * ty)
        a = hash2(ix, iy, seed + o * 17)
        b = hash2(ix + 1, iy, seed + o * 17)
        c = hash2(ix, iy + 1, seed + o * 17)
        d = hash2(ix + 1, iy + 1, seed + o * 17)
        out += amp * ((a * (1 - tx) + b * tx) * (1 - ty) + (c * (1 - tx) + d * tx) * ty)
        tot += amp
        amp *= 0.5
        scale *= 0.5
    return out / tot


# the faces of a box: (axis, sign, u axis, u sign, v axis, v sign); u x v = the outward normal
FACES = ((0, 1, 1, 1, 2, 1), (0, -1, 1, -1, 2, 1), (1, 1, 0, -1, 2, 1), (1, -1, 0, 1, 2, 1), (2, 1, 0, 1, 1, 1), (2, -1, 0, 1, 1, -1))
FACE_NAMES = ("+x", "-x", "+y", "-y", "+z", "-z")


class Mesh:
    """Quads by material slot. Every quad: 4 corners (counter-clockwise from outside), a normal, UV0, UV1, UV2, colours."""

    def __init__(self, name="mesh", seed=0):
        self.name = name
        self.rng = np.random.default_rng(seed)
        self.q = {}                 # slot -> list of (P 4x3, N 3, UV0 4x2, UV1 4x2, UV2 2, C 4x4)
        self.lights = []            # [x, y, z, size 0..1]: a lamp there
        self.flames = []            # [x, y, z]: a small flame there (Niagara)
        self.blockers = []          # [(centre 3, size 3, yaw)]: what stops a unit (written as a collision mesh)

    # ---------------------------------------------------------------- the primitives
    def quad(self, slot, P, uv0, uv1=None, uv2=(1000.0, 1000.0), col=(1, 1, 1, 0), normal=None):
        P = np.asarray(P, np.float64)
        if normal is None:
            normal = np.cross(P[1] - P[0], P[3] - P[0])
            normal = normal / max(np.linalg.norm(normal), 1e-9)
        if uv1 is None:
            uv1 = np.full((4, 2), 500.0)
        col = np.asarray(col, np.float64)
        if col.ndim == 1:
            col = np.tile(col, (4, 1))
        self.q.setdefault(slot, []).append((P, np.asarray(normal, np.float64), np.asarray(uv0, np.float64), np.asarray(uv1, np.float64),
                                            np.asarray(uv2, np.float64), col))

    def box(self, c, size, slot, R=None, tint=(1, 1, 1), moss=0.0, grain=False, skip=(), ground=0.86, top=None, bottom=None, uvoff=None, edges=True):
        """A box: centre c, full size (x, y, z) in its own frame, turned by R (3x3). slot: the sides' material; top / bottom
        another for those faces. grain: the texture's U runs along each face's longer side (timber). ground: the sides'
        lower corners are darkened to this (the dirt and shade where a thing stands). skip: faces left out ('-z', ...)."""
        c = np.asarray(c, np.float64)
        h = np.asarray(size, np.float64) * 0.5
        R = np.eye(3) if R is None else np.asarray(R, np.float64)
        off = self.rng.integers(0, TEX, 2) * T if uvoff is None else np.asarray(uvoff, np.float64)
        tint = np.asarray(tint, np.float64)
        for fi, (ax, sg, ua, us, va, vs) in enumerate(FACES):
            if FACE_NAMES[fi] in skip:
                continue
            n = np.zeros(3)
            n[ax] = sg
            eu = np.zeros(3)
            eu[ua] = us
            ev = np.zeros(3)
            ev[va] = vs
            W, H = 2 * h[ua], 2 * h[va]
            o = n * h[ax] - eu * h[ua] - ev * h[va]
            loc = np.array([o, o + eu * W, o + eu * W + ev * H, o + ev * H])
            P = c + loc @ R.T
            uvm = np.array([[0, 0], [W, 0], [W, H], [0, H]], np.float64)
            turned = grain and H > W + 1e-6
            uv0 = (uvm[:, ::-1] if turned else uvm) + off + fi * 7 * T
            col = np.zeros((4, 4))
            col[:, :3] = tint
            col[:, 3] = moss
            if ax != 2 and ground < 1.0:
                col[0, :3] *= ground
                col[1, :3] *= ground
            if ax == 2 and sg < 0:
                col[:, :3] *= ground * 0.9
            s = slot
            if ax == 2 and sg > 0 and top:
                s = top
            if ax == 2 and sg < 0 and bottom:
                s = bottom
            self.quad(s, P, uv0 * UVS, uvm if edges else None, (W, H) if edges else (1000.0, 1000.0), col, R @ n)

    def lump(self, occ, cell, origin, slot, R=None, pos=(0, 0, 0), tint=(1, 1, 1), moss=0.0, top=None, shade=None, edges=True, ground=1.0):
        """A lump of cells (occ: bool array nx, ny, nz; cell: their size in metres, three numbers) meshed to the fewest
        rectangles: a block with chipped corners, a leaf cluster. origin: the lump's corner in its own frame; R, pos:
        its turn and place. shade(face centre in the lump's frame, normal) -> a factor on the tint (a crown darker below)."""
        occ = np.asarray(occ, bool)
        cell = np.asarray(cell, np.float64)
        origin = np.asarray(origin, np.float64)
        R = np.eye(3) if R is None else np.asarray(R, np.float64)
        pos = np.asarray(pos, np.float64)
        tint = np.asarray(tint, np.float64)
        dims = np.array(occ.shape) * cell
        off = self.rng.integers(0, TEX, 2) * T
        pad = np.pad(occ, 1)
        for fi, (ax, sg, ua, us, va, vs) in enumerate(FACES):
            n = np.zeros(3)
            n[ax] = sg
            for layer in range(occ.shape[ax]):
                sl = [slice(1, -1)] * 3
                sl[ax] = layer + 1
                sn = list(sl)
                sn[ax] = layer + 1 + sg
                face = pad[tuple(sl)] & ~pad[tuple(sn)]          # 2-D over the two other axes, in axis order
                if not face.any():
                    continue
                others = [a for a in range(3) if a != ax]
                for (i0, j0, i1, j1) in _greedy(face):
                    lo = np.zeros(3)
                    hi = np.zeros(3)
                    lo[others[0]], hi[others[0]] = i0 * cell[others[0]], i1 * cell[others[0]]
                    lo[others[1]], hi[others[1]] = j0 * cell[others[1]], j1 * cell[others[1]]
                    lo[ax] = hi[ax] = (layer + (1 if sg > 0 else 0)) * cell[ax]
                    # the corners in (u, v) order
                    cu0, cu1 = (lo[ua], hi[ua]) if us > 0 else (hi[ua], lo[ua])
                    cv0, cv1 = (lo[va], hi[va]) if vs > 0 else (hi[va], lo[va])
                    pts = []
                    for (uu, vv) in ((cu0, cv0), (cu1, cv0), (cu1, cv1), (cu0, cv1)):
                        p = np.zeros(3)
                        p[ax] = lo[ax]
                        p[ua] = uu
                        p[va] = vv
                        pts.append(p)
                    pts = np.array(pts)
                    # the block's own face coordinates: metres from the lump's lower left corner of this face
                    um = pts[:, ua] if us > 0 else dims[ua] - pts[:, ua]
                    vm = pts[:, va] if vs > 0 else dims[va] - pts[:, va]
                    uvm = np.stack([um, vm], axis=1)
                    col = np.zeros((4, 4))
                    f = 1.0 if shade is None else float(shade(pts.mean(axis=0) + origin, n))
                    col[:, :3] = tint * f
                    col[:, 3] = moss
                    if ax != 2 and ground < 1.0:
                        low = pts[:, 2] < cell[2] * 0.5
                        col[low, :3] *= ground
                    s = top if (top and ax == 2 and sg > 0) else slot
                    self.quad(s, pos + (pts + origin) @ R.T, (uvm + off + fi * 5 * T) * UVS, uvm if edges else None,
                              (dims[ua], dims[va]) if edges else (1000.0, 1000.0), col, R @ n)

    def card(self, slot, base, right, up, cell, tint=(1, 1, 1), sway=1.0, atlas=4):
        """A flat pixel card (a plant): base its bottom middle, right and up its half width and height vectors' full
        extents (right: the whole width; up: the whole height). cell: (column, row) in the atlas of `atlas` x `atlas`
        cells, row 0 the top row. The alpha: 0 at the root, `sway` at the top (the wind)."""
        base, right, up = (np.asarray(v, np.float64) for v in (base, right, up))
        P = np.array([base - right * 0.5, base + right * 0.5, base + right * 0.5 + up, base - right * 0.5 + up])
        k = 1.0 / atlas
        u0, v0 = cell[0] * k, 1.0 - (cell[1] + 1) * k            # (v up; flipped when written)
        inset = 0.0
        uv0 = np.array([[u0 + inset, v0 + inset], [u0 + k - inset, v0 + inset], [u0 + k - inset, v0 + k - inset], [u0 + inset, v0 + k - inset]])
        col = np.zeros((4, 4))
        col[:, :3] = tint
        col[2:, 3] = sway
        n = np.cross(right, up)
        n = n / max(np.linalg.norm(n), 1e-9)
        n = np.array([n[0] * 0.35, n[1] * 0.35, 1.0])             # lit as the ground it grows on (no dark back faces)
        self.quad(slot, P, uv0, None, (1000.0, 1000.0), col, n / np.linalg.norm(n))

    # ---------------------------------------------------------------- putting meshes together
    def add(self, other, pos=(0, 0, 0), yaw=0.0, scale=1.0, tint=None, R=None, slots=None):
        """Another mesh's quads here, moved (and its lamps, flames and blockers). slots: {its slot: the slot here}."""
        Rm = rot_z(yaw) if R is None else np.asarray(R, np.float64)
        pos = np.asarray(pos, np.float64)
        sc = np.asarray(scale, np.float64) * np.ones(3)
        for slot, quads in other.q.items():
            dst = self.q.setdefault((slots or {}).get(slot, slot), [])
            for (P, N, a, b, c, col) in quads:
                if tint is not None:
                    col = col.copy()
                    col[:, :3] *= np.asarray(tint)
                dst.append((pos + (P * sc) @ Rm.T, Rm @ N, a, b, c, col))
        for (x, y, z, s) in other.lights:
            p = pos + (np.array([x, y, z]) * sc) @ Rm.T
            self.lights.append([p[0], p[1], p[2], s])
        for (x, y, z) in other.flames:
            p = pos + (np.array([x, y, z]) * sc) @ Rm.T
            self.flames.append([p[0], p[1], p[2]])
        for (c, s, y) in other.blockers:
            self.blockers.append((pos + (np.asarray(c) * sc) @ Rm.T, np.asarray(s) * sc, y + yaw))

    def block(self, c, size, yaw=0.0):
        """What stops a unit here: a box (centre, size, yaw). Written as <name>_Col (a few boxes: the grid's obstacles)."""
        self.blockers.append((np.asarray(c, np.float64), np.asarray(size, np.float64), yaw))

    def count(self):
        return sum(len(v) for v in self.q.values())

    def bounds(self):
        P = np.concatenate([np.array([q[0] for q in v]).reshape(-1, 3) for v in self.q.values() if v])
        return P.min(axis=0), P.max(axis=0)

    # ---------------------------------------------------------------- written out
    def arrays(self, slot):
        quads = self.q[slot]
        n = len(quads)
        P = np.array([q[0] for q in quads], np.float32).reshape(n * 4, 3)
        N = np.repeat(np.array([q[1] for q in quads], np.float32), 4, axis=0)
        U0 = np.array([q[2] for q in quads], np.float32).reshape(n * 4, 2)
        U1 = np.array([q[3] for q in quads], np.float32).reshape(n * 4, 2)
        U2 = np.repeat(np.array([q[4] for q in quads], np.float32), 4, axis=0)
        C = np.array([q[5] for q in quads], np.float32).reshape(n * 4, 4)
        idx = (np.arange(n, dtype=np.uint32)[:, None] * 4 + np.array([0, 1, 2, 0, 2, 3], np.uint32)).reshape(-1)
        return P, N, U0, U1, U2, C, idx

    def export(self, folder=None, collision="none", extra=None):
        """<folder>/<name>.glb and <name>.json (bounds, lamps, flames, collision: 'none', 'complex' or 'boxes')."""
        folder = folder or os.path.join(OUT, "Meshes")
        os.makedirs(folder, exist_ok=True)
        slots = [s for s in sorted(self.q) if self.q[s]]
        write_glb(os.path.join(folder, self.name + ".glb"), self.name, [(s,) + self.arrays(s) for s in slots])
        lo, hi = self.bounds()
        meta = dict(name=self.name, quads=self.count(), slots=slots, collision=collision,
                    bounds=[[round(float(v), 3) for v in lo], [round(float(v), 3) for v in hi]],
                    lights=[[round(float(v), 3) for v in l] for l in self.lights],
                    flames=[[round(float(v), 3) for v in l] for l in self.flames])
        if self.blockers:
            col = Mesh(self.name + "_Col")
            for (c, s, y) in self.blockers:
                col.box(c, s, "col", R=rot_z(y), edges=False, ground=1.0)
            write_glb(os.path.join(folder, col.name + ".glb"), col.name, [("col",) + col.arrays("col")])
            meta["blockers"] = len(self.blockers)
        meta.update(extra or {})
        with open(os.path.join(folder, self.name + ".json"), "w") as f:
            json.dump(meta, f, indent=1)
        return meta


def _greedy(mask):
    """The fewest-ish rectangles covering a 2-D bool mask: [(i0, j0, i1, j1)], exclusive ends."""
    m = mask.copy()
    out = []
    ni, nj = m.shape
    for i in range(ni):
        j = 0
        while j < nj:
            if not m[i, j]:
                j += 1
                continue
            j1 = j
            while j1 < nj and m[i, j1]:
                j1 += 1
            i1 = i + 1
            while i1 < ni and m[i1, j:j1].all():
                i1 += 1
            m[i:i1, j:j1] = False
            out.append((i, j, i1, j1))
            j = j1
    return out


def write_glb(path, name, prims):
    """prims: [(slot, P, N, UV0, UV1, UV2, C, indices)]. Y up as Blender's exporter: (x, y, z) -> (x, z, -y)."""
    blob = bytearray()
    views, accessors, primitives, materials = [], [], [], []

    def push(arr, target=None):
        while len(blob) % 4:
            blob.append(0)
        views.append(dict(buffer=0, byteOffset=len(blob), byteLength=arr.nbytes, **({"target": target} if target else {})))
        blob.extend(arr.tobytes())
        return len(views) - 1

    def accessor(arr, kind, comp, target=None, minmax=False):
        a = dict(bufferView=push(arr, target), componentType=comp, count=int(arr.shape[0]), type=kind)
        if minmax:
            a["min"] = [float(v) for v in arr.min(axis=0)]
            a["max"] = [float(v) for v in arr.max(axis=0)]
        accessors.append(a)
        return len(accessors) - 1

    for (slot, P, N, U0, U1, U2, C, idx) in prims:
        Pg = np.stack([P[:, 0], P[:, 2], -P[:, 1]], axis=1).astype(np.float32)
        Ng = np.stack([N[:, 0], N[:, 2], -N[:, 1]], axis=1).astype(np.float32)
        ln = np.linalg.norm(Ng, axis=1, keepdims=True)
        Ng = (Ng / np.maximum(ln, 1e-9)).astype(np.float32)
        U0g = np.stack([U0[:, 0], 1.0 - U0[:, 1]], axis=1).astype(np.float32)
        Cg = C.astype(np.float32).copy()
        Cg[:, :3] = srgb_to_linear(np.clip(Cg[:, :3], 0.0, 1.0))
        Cg[:, 3] = np.clip(Cg[:, 3], 0.0, 1.0)
        attrs = dict(POSITION=accessor(Pg, "VEC3", 5126, 34962, True), NORMAL=accessor(Ng, "VEC3", 5126, 34962),
                     TEXCOORD_0=accessor(U0g, "VEC2", 5126, 34962), TEXCOORD_1=accessor(U1.astype(np.float32), "VEC2", 5126, 34962),
                     TEXCOORD_2=accessor(U2.astype(np.float32), "VEC2", 5126, 34962), COLOR_0=accessor(Cg, "VEC4", 5126, 34962))
        materials.append(dict(name="RD_" + slot, pbrMetallicRoughness=dict(baseColorFactor=[0.8, 0.8, 0.8, 1.0], metallicFactor=0.0, roughnessFactor=0.9),
                              doubleSided=slot.startswith("plant")))
        primitives.append(dict(attributes=attrs, indices=accessor(idx.astype(np.uint32), "SCALAR", 5125, 34963), material=len(materials) - 1, mode=4))
    while len(blob) % 4:
        blob.append(0)
    doc = dict(asset=dict(version="2.0", generator="Sovereign Realms rdkit"), scene=0, scenes=[dict(nodes=[0])],
               nodes=[dict(mesh=0, name=name)], meshes=[dict(name=name, primitives=primitives)], materials=materials,
               accessors=accessors, bufferViews=views, buffers=[dict(byteLength=len(blob))])
    js = json.dumps(doc, separators=(",", ":")).encode("utf-8")
    while len(js) % 4:
        js += b" "
    with open(path, "wb") as f:
        f.write(struct.pack("<III", 0x46546C67, 2, 12 + 8 + len(js) + 8 + len(blob)))
        f.write(struct.pack("<II", len(js), 0x4E4F534A))
        f.write(js)
        f.write(struct.pack("<II", len(blob), 0x004E4942))
        f.write(bytes(blob))
