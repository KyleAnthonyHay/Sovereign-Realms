"""The redesign's procedural dressing: what the ground is made of and what lies and grows on it, from the land itself.

Plain numpy / scipy; no level in it. A plan (Tools/redesign/lookmine_plan.py, later a whole map's) hands over its
heightfield and what it knows of the place (where the ground is worked, where the tracks run) and gets back

    analyse(H, cell)          the land read: toe (metres to the nearest face that rises a block or more over this
                              ground), edge (metres to the nearest drop), shelter (0..1: under tall faces, in corners),
                              shade (0..1: what the midday sun does not reach), slope
    ground_layers(...)        the ground material's weights a quarter metre: dirt, path, gravel, cobble, moss (+ lush,
                              shade); grass is what is left. The rules (Docs/UE59/REDESIGN_LOOK.md, "Placement"):
                                worn ground is bare earth, except its undisturbed margins, which the grass takes back;
                                a track is pale trodden earth with gravel along its shoulders and cobbles set in its
                                middle in patches; gravel and broken stone lie under faces; moss keeps to sheltered
                                and shaded ground and the foot of faces
    scatter(...)              the things: rubble and pebbles under faces, pebbles and set stones along tracks, grass,
                              tall grass, ferns, bluebells, poppies, white flowers, weeds and bushes on undisturbed
                              ground, in layers with gaps; flowers on the ledges of benches; vines over their edges
Every rule is a density (things a square metre) times fields in 0..1, so a map can turn each up or down (RULES).
"""
import math

import numpy as np
from scipy import ndimage as ndi

import rdkit as K


def smooth(a, b, x):
    t = np.clip((np.asarray(x, np.float64) - a) / (b - a), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def grid_xy(shape, cell, x0, y0):
    j, i = np.meshgrid(np.arange(shape[1]), np.arange(shape[0]))
    return x0 + (j + 0.5) * cell, y0 + (i + 0.5) * cell


def analyse(H, cell, drop=1.0, sun=(0.80, 0.60, 46.0)):
    """H[i, j]: heights (row i = y, column j = x). sun: the midday sun's direction on the map (x, y towards it) and its
    elevation in degrees."""
    k = np.ones((3, 3))
    hi = ndi.maximum_filter(H, footprint=k, mode="nearest")
    lo = ndi.minimum_filter(H, footprint=k, mode="nearest")
    toe_cells = (hi - H) >= drop
    edge_cells = (H - lo) >= drop
    toe = ndi.distance_transform_edt(~toe_cells) * cell if toe_cells.any() else np.full(H.shape, 99.0)
    edge = ndi.distance_transform_edt(~edge_cells) * cell if edge_cells.any() else np.full(H.shape, 99.0)
    r = max(1, int(round(5.0 / cell)))
    tall = ndi.maximum_filter(H, size=2 * r + 1, mode="nearest") - H
    # corners: how much of the ring round a cell stands higher
    ring = ndi.uniform_filter(((ndi.maximum_filter(H, size=5, mode="nearest") - H) >= drop).astype(np.float64), size=7, mode="nearest")
    shelter = np.clip(tall / 6.0, 0, 1) * np.exp(-toe / 2.5) * (0.6 + 0.8 * ring)
    # the midday sun's shadow: march towards the sun
    sx, sy, el = sun
    n = math.hypot(sx, sy)
    sx, sy = sx / n, sy / n
    tan = math.tan(math.radians(el))
    shade = np.zeros(H.shape, bool)
    ii, jj = np.indices(H.shape)
    for step in range(1, int(30.0 / cell)):
        d = step * cell
        j2 = np.clip(np.round(jj + sx * step).astype(int), 0, H.shape[1] - 1)
        i2 = np.clip(np.round(ii + sy * step).astype(int), 0, H.shape[0] - 1)
        shade |= H[i2, j2] > H + d * tan + 0.3
    shade = ndi.uniform_filter(shade.astype(np.float64), size=3, mode="nearest")
    gy, gx = np.gradient(ndi.gaussian_filter(H, 1.5), cell)
    return dict(toe=toe, edge=edge, shelter=np.clip(shelter, 0, 1), shade=shade, slope=np.hypot(gx, gy), toe_cells=toe_cells, edge_cells=edge_cells)


def up(a, f, order=1):
    """A field of the height grid on the finer mask grid (f times as fine)."""
    return ndi.zoom(np.asarray(a, np.float64), f, order=order, mode="nearest", grid_mode=True)


def ground_layers(F, worn, track_d, track_w, cell, x0, y0, seed=0, yards=()):
    """F: analyse()'s fields on the MASK grid; worn: 0..1 worked ground; track_d: metres to the nearest track's middle;
    track_w: the track's half width; yards: [(x, y, r)] trampled ground round work places. All arrays on the mask grid
    (cell: its size). -> dict of weights 0..1."""
    X, Y = grid_xy(worn.shape, cell, x0, y0)
    n1 = K.value_noise(X, Y, 7.0, seed + 1)
    n2 = K.value_noise(X, Y, 2.6, seed + 2)
    n3 = K.value_noise(X, Y, 14.0, seed + 3)
    n4 = K.value_noise(X, Y, 1.3, seed + 4, 2)
    # the worked ground's margin: grass comes back where nobody treads (far from the track and the yards)
    inside = ndi.distance_transform_edt(worn > 0.5) * cell
    yard = np.zeros(worn.shape)
    for (yx, yy, yr) in yards:
        yard = np.maximum(yard, 1.0 - smooth(yr * 0.6, yr * 1.25, np.hypot(X - yx, Y - yy)))
    trodden = np.maximum(1.0 - smooth(track_w + 0.5, track_w + 4.5, track_d), yard)
    reach = 1.2 + 5.5 * n1 + 2.0 * n2                             # how far the grass has come back in from the margin
    invade = (1.0 - smooth(reach * 0.55, reach, inside)) * (1.0 - trodden) * (worn > 0.5)
    invade = np.maximum(invade, (n3 > 0.63) * (n2 > 0.5) * (1.0 - trodden) * 0.9 * (worn > 0.5))      # and islands of it
    dirt = np.clip(worn * (1.0 - invade) + 0.5 * (n4 - 0.5) * (worn > 0.3), 0, 1)
    # outside the worked ground: the track's own wear, a little bare earth under faces and in deep shade
    path = np.clip(1.0 - smooth(track_w * 0.55, track_w + 0.5 + 0.9 * (n2 - 0.5), track_d) + 0.35 * (n4 - 0.5), 0, 1) * (track_d < track_w + 1.5)
    path = np.maximum(path, yard * (0.35 + 0.5 * n2) * (worn > 0.5))
    dirt = np.maximum(dirt, path * 0.6)
    dirt = np.maximum(dirt, (1.0 - smooth(0.2, 1.1, F["toe"])) * 0.7 * (worn < 0.5))
    # gravel: the track's shoulders and ruts, under faces, patches on the worked ground
    shoulder = np.exp(-((track_d - track_w * 0.82) / 0.55) ** 2) * (0.45 + 0.8 * n2)
    ruts = np.exp(-((track_d - track_w * 0.3) / 0.22) ** 2) * (n1 > 0.42) * 0.8
    scree = (1.0 - smooth(0.3, 2.3, F["toe"])) * (0.5 + 0.7 * n2)
    patches = smooth(0.58, 0.72, n1 * 0.6 + n2 * 0.4) * worn * 0.9
    gravel = np.clip(np.maximum.reduce([shoulder, ruts, scree, patches]) - 0.9 * invade, 0, 1)
    # cobbles: set in the track's middle in patches (where it was once paved), and at thresholds
    cobble = np.clip((1.0 - smooth(track_w * 0.35, track_w * 0.8, track_d)) * smooth(0.46, 0.62, n1 * 0.55 + n3 * 0.45) * 1.2, 0, 1)
    # moss: sheltered and shaded ground, the foot of faces; never on the track
    moss = np.clip(np.maximum(F["shelter"] * 1.5, F["shade"] * (0.35 + 0.5 * n2) * (1.0 - smooth(0.5, 3.0, F["toe"]))) * (0.5 + n4), 0, 1) * (1.0 - path) * (1.0 - cobble * 0.7)
    lush = np.clip(0.5 + (n3 - 0.5) * 1.6 + 0.25 * F["shade"], 0, 1)
    shade = np.clip(0.75 * (1.0 - smooth(0.0, 1.2, F["toe"])) + 0.5 * F["shelter"], 0, 1)
    grass = np.clip(1.0 - np.maximum.reduce([dirt, path, gravel * 0.9, cobble]), 0, 1)
    return dict(dirt=dirt, path=path, gravel=gravel, cobble=cobble, moss=moss, lush=lush, shade=shade, grass=grass, trodden=trodden, invade=invade)


RULES = dict(
    # things a square metre where their rule holds fully
    rubble_toe=1.3, pebble_toe=1.8, pebble_track=0.8, pebble_worn=0.12, cobble_track=1.5, cutblock_worn=0.012,
    grass=3.4, tallgrass=0.7, fern=0.36, bluebell=0.55, poppy=0.12, white=0.3, weed=0.5, bush=0.02,
    ledge_flowers=1.9,        # the benches' ledges carry more flowers than open ground
    gap=0.36,                 # the share of undisturbed ground left bare of plants (natural gaps)
)


def scatter(H, cell, x0, y0, F, L, mask_f, seed=0, rules=None, keep_out=(), is_ledge=None, tree_d=None, density=1.0, window=None, allow=None, allow_soft=None):
    """H, F (analyse) on the height grid; L (ground_layers) on the mask grid, mask_f times as fine. keep_out: [(x, y, r)]
    where nothing is put (props' feet). is_ledge: bool on the height grid (a bench's top). tree_d: metres to the nearest
    trunk (ferns and bluebells like the shade there). window: (x0, y0, x1, y1) to dress only that part.
    allow: bool on the height grid, where anything may be put at all; allow_soft: the same for what is soft and blocks
    nothing (grass, weeds, ferns, flowers, pebbles), if that is more ground than allow: the owner, 10 Dec 2026, "the
    grass stops after a while ... we should see that grass everywhere ... we don't have to make it for where we expect
    to build": a base's building ground is grass like any meadow, only stones and shrubs keep off it.
    -> [(kind, x, y, z, yaw, scale, tint)]"""
    R = dict(RULES)
    R.update(rules or {})
    rng = np.random.default_rng(seed)
    ny, nx = H.shape
    out = []
    step = 0.25
    wx0, wy0, wx1, wy1 = window or (x0, y0, x0 + nx * cell, y0 + ny * cell)
    xs = np.arange(wx0 + step * 0.5, wx1, step)
    ys = np.arange(wy0 + step * 0.5, wy1, step)
    PX, PY = np.meshgrid(xs, ys)
    PX = PX + rng.uniform(-0.11, 0.11, PX.shape)
    PY = PY + rng.uniform(-0.11, 0.11, PY.shape)
    j = np.clip(((PX - x0) / cell).astype(int), 0, nx - 1)
    i = np.clip(((PY - y0) / cell).astype(int), 0, ny - 1)
    mj = np.clip(((PX - x0) / cell * mask_f).astype(int), 0, nx * mask_f - 1)
    mi = np.clip(((PY - y0) / cell * mask_f).astype(int), 0, ny * mask_f - 1)
    z = H[i, j]
    g = L["grass"][mi, mj]
    path, gravel, cobble, dirt = L["path"][mi, mj], L["gravel"][mi, mj], L["cobble"][mi, mj], L["dirt"][mi, mj]
    toe, edge, shade, shelter = F["toe"][i, j], F["edge"][i, j], F["shade"][i, j], F["shelter"][i, j]
    ledge = is_ledge[i, j] if is_ledge is not None else np.zeros(PX.shape, bool)
    td = tree_d[i, j] if tree_d is not None else np.full(PX.shape, 99.0)
    ok = np.ones(PX.shape, bool)
    for (kx, ky, kr) in keep_out:
        ok &= np.hypot(PX - kx, PY - ky) > kr
    ok_soft = ok.copy()
    if allow is not None:                                          # (bool on the height grid: where anything may be put at all)
        ok &= allow[i, j]
    if allow_soft is not None:
        ok_soft &= allow_soft[i, j]
    else:
        ok_soft = ok
    # a point is not put astride a step: its cell and the cells round it at one height (or it would hang or sink)
    flat = (ndi.maximum_filter(H, size=3, mode="nearest") - ndi.minimum_filter(H, size=3, mode="nearest"))[i, j] < 0.2
    area = step * step * density
    u = rng.random(PX.shape + (12,))
    gapn = K.value_noise(PX, PY, 3.2, seed + 31) * 0.65 + K.value_noise(PX, PY, 0.9, seed + 32, 2) * 0.35
    open_ = smooth(R["gap"] - 0.08, R["gap"] + 0.1, gapn)          # 0 in the gaps
    pb = K.value_noise(PX, PY, 5.0, seed + 33)                     # the flowers' own patches
    pp = K.value_noise(PX, PY, 4.0, seed + 34)
    pw = K.value_noise(PX, PY, 4.5, seed + 35)
    pf = K.value_noise(PX, PY, 6.0, seed + 36)
    undisturbed = smooth(0.45, 0.8, g) * ok_soft * flat
    sunny = 1.0 - shade
    near_tree = 1.0 - smooth(2.0, 8.0, td)
    brink = 1.0 - smooth(0.4, 1.6, edge)                           # the brink of a ledge: what one sees of it from below
    lf = np.where(ledge, R["ledge_flowers"], 1.0) * (1.0 + 1.6 * brink)

    def take(mask_p, col, soft=False):
        return np.nonzero((u[..., col] < mask_p) & (ok_soft if soft else ok))

    def add(kinds, sel, scale=(0.8, 1.2), tint=(0.86, 1.0), sink=0.0, zfn=None):
        for (a, b) in zip(*sel):
            k = kinds[int(rng.integers(0, len(kinds)))]
            t = rng.uniform(*tint)
            out.append((k, float(PX[a, b]), float(PY[a, b]), float(z[a, b]) - sink, float(rng.uniform(0, 360)), float(rng.uniform(*scale)),
                        (t * rng.uniform(0.94, 1.0), t, t * rng.uniform(0.9, 1.0))))

    # ---- stone
    scree = (1.0 - smooth(0.25, 2.0, toe)) * (toe > 0.22) * flat * (1.0 - path)
    add(["SM_RD_Rubble_A", "SM_RD_Rubble_B", "SM_RD_Rubble_C", "SM_RD_Rubble_D", "SM_RD_Rubble_E"], take(scree * R["rubble_toe"] * area, 0), (0.6, 1.25), (0.9, 1.0), 0.02)
    peb = ["SM_RD_Pebble_A", "SM_RD_Pebble_B", "SM_RD_Pebble_C", "SM_RD_Pebble_D"]
    add(peb, take((1.0 - smooth(0.2, 3.0, toe)) * flat * R["pebble_toe"] * area, 1), (0.7, 1.7), (0.86, 1.0))
    add(peb, take(np.maximum(gravel, path * 0.5) * flat * R["pebble_track"] * area, 2), (0.6, 1.5), (0.86, 1.0))
    add(peb, take(dirt * flat * R["pebble_worn"] * area, 3), (0.7, 1.6), (0.86, 1.0))
    add(["SM_RD_Cobble_A", "SM_RD_Cobble_B", "SM_RD_Cobble_C"], take(smooth(0.35, 0.7, cobble) * flat * R["cobble_track"] * area, 4), (0.8, 1.25), (0.88, 1.0))
    add(["SM_RD_CutBlock_A", "SM_RD_CutBlock_B", "SM_RD_CutBlock_C"], take(dirt * (1.0 - path) * (toe > 1.0) * flat * R["cutblock_worn"] * area, 5), (0.9, 1.1), (0.92, 1.0), 0.03)
    # ---- what grows: layers on undisturbed ground, with gaps; the worn ground's broken edge carries weeds and tufts
    add(["SM_RD_Grass_A", "SM_RD_Grass_B", "SM_RD_Grass_C"], take(undisturbed * np.maximum(open_, brink) * (1.0 + 0.8 * brink) * R["grass"] * area, 6, True), (0.7, 1.25), (0.8, 1.0), 0.02)
    fringe = np.exp(-((g - 0.42) / 0.2) ** 2) * ok_soft * flat
    add(["SM_RD_Grass_A", "SM_RD_Grass_C", "SM_RD_Weed"], take(fringe * R["weed"] * area, 7, True), (0.5, 0.9), (0.78, 0.95), 0.02)
    tall = undisturbed * open_ * np.maximum.reduce([1.0 - smooth(0.4, 2.2, toe), near_tree * 0.8, smooth(0.6, 0.8, pf) * 0.8, 1.0 - smooth(0.3, 1.6, edge)])
    add(["SM_RD_TallGrass_A", "SM_RD_TallGrass_B"], take(tall * R["tallgrass"] * area, 8, True), (0.8, 1.3), (0.82, 1.0), 0.02)
    fern = undisturbed * open_ * np.maximum.reduce([shade * 0.9, near_tree, (1.0 - smooth(0.5, 3.0, toe)) * 0.8, shelter])
    add(["SM_RD_Fern_A", "SM_RD_Fern_B"], take(fern * R["fern"] * area, 9, True), (0.7, 1.35), (0.84, 1.0), 0.03)
    blue = undisturbed * open_ * smooth(0.52, 0.7, pb) * (0.5 + 0.5 * np.maximum(shade, near_tree)) * lf
    add(["SM_RD_Bluebell_A", "SM_RD_Bluebell_B"], take(blue * R["bluebell"] * area * 3.0, 10, True), (0.75, 1.2), (0.92, 1.0), 0.02)
    white = undisturbed * open_ * smooth(0.55, 0.72, pw) * lf
    add(["SM_RD_WhiteFlower_A", "SM_RD_WhiteFlower_B"], take(white * R["white"] * area * 3.0, 11, True), (0.75, 1.2), (0.94, 1.0), 0.02)
    u2 = rng.random(PX.shape + (2,))
    poppy = undisturbed * open_ * smooth(0.6, 0.76, pp) * sunny * (~ledge)
    for (a, b) in zip(*np.nonzero((u2[..., 0] < poppy * R["poppy"] * area * 3.0) & ok_soft)):
        out.append((["SM_RD_Poppy_A", "SM_RD_Poppy_B"][int(rng.integers(0, 2))], float(PX[a, b]), float(PY[a, b]), float(z[a, b]) - 0.02, float(rng.uniform(0, 360)),
                    float(rng.uniform(0.8, 1.2)), (1.0, 1.0, 1.0)))
    bush = undisturbed * (~ledge) * (toe > 2.0) * (edge > 2.0) * (path < 0.05)
    for (a, b) in zip(*np.nonzero((u2[..., 1] < bush * R["bush"] * area) & ok)):
        t = rng.uniform(0.82, 1.0)
        out.append((["SM_RD_Bush_A", "SM_RD_Bush_B"][int(rng.integers(0, 2))], float(PX[a, b]), float(PY[a, b]), float(z[a, b]) - 0.05, float(rng.uniform(0, 360)),
                    float(rng.uniform(0.6, 1.0)), (t, t, t * 0.95)))
    return out
