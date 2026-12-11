"""Where units walk and nothing else may be: the bridges' decks and the paths (10 Dec 2026, the owner: "The pathway and
bridge mesh is glitching ... idk why u put two lights IN the pathway please remove"; Docs/UE59/MAP_REFRESH.md, "The
bridges' decks"). Shared by the three new maps' generators (valley_plan.py, valley2_plan.py, refresh_plan.py,
highcliff_bake.py) and checked by Tools/redesign/walkway_audit.py.

Three rules, each one a function here:
  1. LIFT. A bridge stands LIFT (3 cm) over its record's deck height. A plan makes the ground at a bridge's ends level
     with the deck (its landings), and a bridge's first metres lie over that ground: two surfaces at one height, which the
     renderer draws through each other in patches that move with the camera (cobbles of the road flickering through the
     planks). The step of 3 cm at the deck's end is not seen and not felt.
  2. under_decks(): the ground's MESH has no surface within DROP (25 cm) of a deck's top under the deck (the cells that
     lie wholly under its walkway; the record's heights, and with them every pad and height the game knows, are not
     touched: a unit stands on the deck's own collision there). What is left level with the deck is the ragged rim of
     half cells along its ends and sides, which rule 1 covers.
  3. beside(): a small prop (a lantern post, a signpost, a crate, a barrel) never stands on a walkway: not on a deck,
     not on a path, not on the ground a bridge's end opens on. It is moved to the nearest level spot beside it, or left
     out.
"""
import math

import numpy as np

LIFT = 0.03                                               # a bridge over its record's deck height (m)
DROP = 0.25                                               # the ground's mesh under a deck: at least this far under its top
# a bridge mesh's walkway: (half its width between the rails or parapets, half the mesh's whole width), metres at scale 1
DECK = {
    "SM_ValleyBridge": (1.5, 1.75),                       # (Tools/blender/assets/valley_bridge.py: 3 m of planks, 3.5 m over the rails)
    "SM_Bridge": (1.25, 1.5),                             # (Tools/blender/assets/props.py build_bridge: 2.5 m of deck at its ends, arched)
    "SM_RD_ArchBridge": (1.78, 2.2),                      # (Tools/redesign/hcassets.py build_bridge: W 4.4, parapets 0.42)
    "SM_RD_FootBridge": (1.28, 1.7),
}
POSTS = ("SM_Fence_Post_Lantern", "SM_LanternPost", "SM_RD_LanternPost", "SM_Signpost", "SM_RD_Signpost", "SM_Barrel", "SM_RD_Barrel", "SM_Crate", "SM_CrateStack",
         "SM_RD_Crate")                                   # what rule 3 is checked for (walkway_audit.py)
CLEAR = 0.6                                               # a post's middle from the nearest walkway cell (its foot is 0.4 m across or less)


def deck(a, b, z, mesh, scale=1.0):
    """A bridge as these functions take it: its ends on the deck's line, the deck's height, its walkway's and its whole
    half width."""
    hw, ho = DECK[mesh]
    return dict(a=(float(a[0]), float(a[1])), b=(float(b[0]), float(b[1])), z=float(z), hw=hw * scale, ho=ho * scale, mesh=mesh)


def decks_of(lay, props=()):
    """The decks of a map's record (SourceArt/<map>.json: places.bridges, each with the bridge mesh that stands at its
    middle: among the record's instances or `props`, the redesign level's own list)."""
    out = []
    things = [(it["mesh"], it["pos"], it.get("scale", 1.0)) for it in list(lay.get("instances", [])) + list(props) if it["mesh"] in DECK]
    for name, br in (lay.get("places", {}).get("bridges") or {}).items():
        mx, my = (br["a"][0] + br["b"][0]) / 2, (br["a"][1] + br["b"][1]) / 2
        near = sorted(things, key=lambda t: math.hypot(t[1][0] - mx, t[1][1] - my))
        mesh, _, sc = near[0] if near and math.hypot(near[0][1][0] - mx, near[0][1][1] - my) < 3.0 else ("SM_ValleyBridge", None, 1.0)
        d = deck(br["a"], br["b"], br["z"], mesh, sc)
        d["name"] = name
        out.append(d)
    return out


def along(d, X, Y):
    """(metres from end a along the deck, metres to the left of its line, its length)."""
    (ax, ay), (bx, by) = d["a"], d["b"]
    L = math.hypot(bx - ax, by - ay) or 1.0
    ux, uy = (bx - ax) / L, (by - ay) / L
    return (X - ax) * ux + (Y - ay) * uy, -(X - ax) * uy + (Y - ay) * ux, L


def under_decks(H, X, Y, cell, decks, drop=DROP, inset=0.05):
    """The ground's heights for its MESH: as H, but no cell that lies wholly under a deck's walkway is higher than `drop`
    under the deck's top. X, Y: the cells' middles. -> (the heights, how many cells were taken down)."""
    out = np.array(H, np.float64, copy=True)
    n = 0
    r = cell * 0.5
    for d in decks:
        inside = np.ones(out.shape, bool)
        for (dx, dy) in ((-r, -r), (r, -r), (r, r), (-r, r)):          # (all four corners of the cell under the walkway)
            s, w, L = along(d, X + dx, Y + dy)
            inside &= (s > inset) & (s < L - inset) & (np.abs(w) < d["hw"] - inset)
        low = inside & (out > d["z"] - drop)
        out[low] = d["z"] - drop
        n += int(low.sum())
    return out, n


def deck_d(X, Y, decks, past=0.0):
    """Metres to the nearest deck's whole footprint (0 on it), each deck taken `past` metres longer at both ends."""
    out = np.full(np.shape(X), 99.0)
    for d in decks:
        s, w, L = along(d, np.asarray(X, np.float64), np.asarray(Y, np.float64))
        ds = np.maximum(np.maximum(-past - s, s - L - past), 0.0)
        dw = np.maximum(np.abs(w) - d["ho"], 0.0)
        out = np.minimum(out, np.hypot(ds, dw))
    return out


def walk_d(walk, cell):
    """Metres from each cell to the nearest walkway cell (0 on one), to that cell's EDGE."""
    from scipy import ndimage as ndi
    if not walk.any():
        return np.full(walk.shape, 99.0)
    return np.maximum(ndi.distance_transform_edt(~walk) * cell - cell * 0.5, 0.0) * (~walk)


def beside(ok, x, y, x0, y0, cell, reach=6.0):
    """The nearest spot to (x, y) where `ok` holds (a grid of cells from (x0, y0)), within `reach` metres: (x, y) itself
    if it holds there, else the middle of the nearest cell that does. None if there is none."""
    ny, nx = ok.shape
    i, j = int((x - x0) / cell), int((y - y0) / cell)
    if 0 <= j < ny and 0 <= i < nx and ok[j, i]:
        return float(x), float(y)
    r = int(reach / cell) + 1
    j0, j1, i0, i1 = max(0, j - r), min(ny, j + r + 1), max(0, i - r), min(nx, i + r + 1)
    jj, ii = np.nonzero(ok[j0:j1, i0:i1])
    if not len(jj):
        return None
    cx, cy = x0 + (ii + i0 + 0.5) * cell, y0 + (jj + j0 + 0.5) * cell
    dd = np.hypot(cx - x, cy - y)
    k = int(np.argmin(dd))
    return (float(cx[k]), float(cy[k])) if dd[k] <= reach else None
