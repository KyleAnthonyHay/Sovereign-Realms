#!/usr/bin/env python3
"""Close-ups of every bridge and dock of the three new maps, from the game itself, and the bridges' gameplay check
(10 Dec 2026, "the pathway and bridge mesh is glitching": Docs/UE59/MAP_REFRESH.md, "The bridges' decks").

    python Tools/bridge_shots.py <stage> [valley] [valley2] [highcliff] [--only west,east]

<stage> is a folder of Saved/BridgeFix/ (`before`, `after`). For each bridge of the map's own record
(SourceArt/<map>.json, places.bridges) three pictures at noon, no interface, no fog of war:
    <map>_<bridge>_a.png, _b.png   from 5 m before each end, 3.2 m over the deck, looking down along it
    <map>_<bridge>_top.png         straight down on its middle from 15 m
and one of each dock (SM_Dock) and of each spot in EXTRA. Then `vl.Bridges` is run and its lines printed (every bridge
must be "a way over"), and `vl.Path` from the start to the enemy's town and over each bridge. Nothing is changed.
"""
import json
import math
import os
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "Tools"))
from valley_shots import Game  # noqa: E402

OUT = os.path.join(ROOT, "Saved", "BridgeFix")
URLS = dict(valley="/Game/Maps/L_Valley?Match=1?Difficulty=0", valley2="/Game/Maps/L_ValleyV2?Match=1?Difficulty=0", highcliff="/Game/Maps/L_Highcliff?Match=1?Difficulty=0")
# other walkways looked at: (name, camera x, y, metres over the ground there, target x, y)
EXTRA = dict(
    valley=[],
    valley2=[("hub0_signpost", -192.0, -138.0, 5.0, -185.5, -131.5), ("hub1_signpost", 192.0, 154.0, 5.0, 185.5, 147.5)],
    highcliff=[("keep_mine_yard", 20.0, 44.0, 9.0, 31.8, 31.8)],
)


def at(cx, cy, cz, tx, ty, tz, fov=60.0):
    dx, dy = tx - cx, ty - cy
    return "vl.View free %.0f %.0f %.0f %.1f %.1f %.0f" % (cx * 100, -cy * 100, cz * 100, math.degrees(math.atan2(tz - cz, math.hypot(dx, dy))),
                                                             math.degrees(math.atan2(-dy, dx)), fov)


def views(key, only):
    lay = json.load(open(os.path.join(ROOT, "SourceArt", key + ".json")))
    out = []
    for name, b in lay["places"]["bridges"].items():
        if only and name not in only:
            continue
        (ax, ay), (bx, by), z = b["a"], b["b"], b["z"]
        L = math.hypot(bx - ax, by - ay)
        ux, uy = (bx - ax) / L, (by - ay) / L
        out.append((name + "_a", at(ax - ux * 5.0, ay - uy * 5.0, z + 3.2, ax + ux * 2.5, ay + uy * 2.5, z)))
        out.append((name + "_b", at(bx + ux * 5.0, by + uy * 5.0, z + 3.2, bx - ux * 2.5, by - uy * 2.5, z)))
        out.append((name + "_top", at((ax + bx) / 2 - ux * 0.05, (ay + by) / 2 - uy * 0.05, z + 15.0, (ax + bx) / 2, (ay + by) / 2, z, 62.0)))
    if not only:
        n = 0
        for it in lay["instances"]:
            if it["mesh"] == "SM_Dock":
                x, y, z = it["pos"]
                r = math.hypot(x, y) or 1.0
                out.append(("dock%d" % n, at(x * (1 - 16.0 / r), y * (1 - 16.0 / r), z + 9.0, x, y, z)))
                out.append(("dock%d_sea" % n, at(x * (1 + 16.0 / r), y * (1 + 16.0 / r), z + 9.0, x, y, z)))
                n += 1
        import numpy as np
        rec = np.load(os.path.join(ROOT, "SourceArt", key + "_terrain.npz"))["h"]
        half = lay["terrain"]["half"]
        g = lambda x, y: float(rec[int((y + half) / 0.5), int((x + half) / 0.5)])
        for (name, cx, cy, up, tx, ty) in EXTRA[key]:
            out.append((name, at(cx, cy, g(cx, cy) + up, tx, ty, g(tx, ty))))
    return out


def tour(stage, key, only):
    out = os.path.join(OUT, stage)
    os.makedirs(out, exist_ok=True)
    vs = views(key, only)
    g = Game(url=URLS[key], tag="bridgefix_" + key, extra=["-VLNoOverlay"])
    got = 0
    try:
        if not g.up():
            print("%s did not come up (%s)" % (key, g.log))
            return 0
        time.sleep(20)
        g.send(["ShowHUD", "vl.Fog 0", "vl.Time scale 0", "vl.Time noon", vs[0][1]])
        time.sleep(45)
        for name, cmd in vs:
            g.send([cmd])
            time.sleep(6)
            src = g.shot("bf_%s_%s" % (key, name))
            if src:
                os.replace(src, os.path.join(out, "%s_%s.png" % (key, name)))
                got += 1
            else:
                print("no picture: %s %s" % (key, name))
        g.send(["vl.Bridges"])
        time.sleep(3)
        seen = set()
        for l in g.logged(r"GRID bridge"):
            l = l.split("LogSovereignRealms: ", 1)[-1]
            if l not in seen:
                print("  " + l)
            seen.add(l)
        # the routes: start to the enemy's town, and over each bridge from 12 m before one end to 12 m past the other
        lay = json.load(open(os.path.join(ROOT, "SourceArt", key + ".json")))
        (sx, sy), (ex, ey) = lay["spawn"]["pos"][:2], lay["teams"]["1"]["castle"]["pos"][:2]
        r = math.hypot(ex, ey) or 1.0
        routes = [("start to the enemy's town", sx, sy, ex * (1 - 16.0 / r), ey * (1 - 16.0 / r))]
        for name, b in lay["places"]["bridges"].items():
            (ax, ay), (bx, by) = b["a"], b["b"]
            L = math.hypot(bx - ax, by - ay)
            ux, uy = (bx - ax) / L, (by - ay) / L
            routes.append(("over the %s bridge (%.0f m straight)" % (name, L + 24.0), ax - ux * 12.0, ay - uy * 12.0, bx + ux * 12.0, by + uy * 12.0))
        for (what, x0, y0, x1, y1) in routes:
            n0 = len(g.logged(r"path: "))
            g.send(["vl.Path %.0f %.0f %.0f %.0f" % (x0 * 100, -y0 * 100, x1 * 100, -y1 * 100)])
            time.sleep(1.5)
            ans = g.logged(r"path: ")[n0:]
            print("  route %s: %s" % (what, ans[-1].split("path: ", 1)[-1].split(", ", 1)[-1].split(" ms:")[0].rsplit(", ", 1)[0] if ans and "found" in ans[-1] else "NONE (%s)" % (ans[-1][-80:] if ans else "no answer")))
    finally:
        g.quit()
    return got


def main(argv):
    only = argv[argv.index("--only") + 1].split(",") if "--only" in argv else []
    keys = [a for a in argv if a in URLS] or list(URLS)
    stage = next((a for a in argv if not a.startswith("--") and a not in URLS and a.split(",") != only), None)
    if not stage:
        print(__doc__)
        return 1
    for k in keys:
        print("%s: %d pictures in %s" % (k, tour(stage, k, only), os.path.join(OUT, stage)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
