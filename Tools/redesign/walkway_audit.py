#!/usr/bin/env python3
"""The walkways' check of the three new maps, from their records (Tools/redesign/walkways.py's rules; 10 Dec 2026).

    Tools/.venv/Scripts/python.exe Tools/redesign/walkway_audit.py [valley] [valley2] [highcliff] [--fix] [--ops <rev>]

For each map (SourceArt/<map>.json and _terrain.npz; the redesign level's own list SourceArt/Redesign/<map>.json or
<map>_rd.json, "props"):
  bridges   every bridge stands LIFT over its record's deck height (the old footbridge SM_Bridge: 4 cm, as ever), and
            says how many cells of the ground's mesh lie level with its deck under it (what the bakes take down)
  posts     no lantern post, signpost, barrel or crate stands on a walkway: on a path's cell or the one beside it, on a
            deck, or on the ground within 4 m of a deck's end in the deck's line
Exit code 1 if anything fails.
  --fix     the records are put right WITHOUT running a plan again: a bridge is lifted, a post on a walkway is moved to
            the nearest level, dry spot beside it (walkways.beside) and seated on the lowest ground under its foot, as
            highcliff_bake.seat does. For a record whose plan cannot be run again cheaply (Highcliff's bake writes
            520 MB of meshes; Lanternwick Vale's forest is the level's own). The generators have the same rules, so a
            later run of a plan gives the same.
  --ops rev what changed in the records since git revision `rev`, for the level: Saved/BridgeFix/<map>_ops.json, a
            list of {op: move | remove | add, mesh, from, to} that Tools/redesign/walkway_level.py applies in the editor.
"""
import json
import math
import os
import subprocess
import sys

import numpy as np
from scipy import ndimage as ndi

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
import walkways as WK  # noqa: E402

PATH, COBBLE = 9, 5
MAPS = ("valley", "valley2", "highcliff")
RD = dict(valley="SourceArt/Redesign/valley_rd.json", valley2="SourceArt/Redesign/valley2_rd.json", highcliff="SourceArt/Redesign/highcliff.json")
OLD_LIFT = {"SM_Bridge": 0.04}                            # (the old footbridge has always stood 4 cm over its banks)


def load(key):
    lay_p = os.path.join(ROOT, "SourceArt", key + ".json")
    rd_p = os.path.join(ROOT, RD[key])
    lay = json.load(open(lay_p))
    rd = json.load(open(rd_p)) if os.path.exists(rd_p) else {}
    rec = np.load(os.path.join(ROOT, "SourceArt", key + "_terrain.npz"))
    return lay_p, lay, rd_p, rd, rec


def fields(lay, rd, rec):
    H = rec["h"].astype(np.float64)
    half = lay["terrain"]["half"]
    cell = 2.0 * half / H.shape[0]
    xs = -half + cell * (np.arange(H.shape[0]) + 0.5)
    X, Y = np.meshgrid(xs, xs)
    walk = np.isin(rec["mat"], (PATH, COBBLE)) if "mat" in rec.files else rec["path"] > 0
    water = ~np.isnan(rec["water"])
    decks = WK.decks_of(lay, rd.get("props", []))
    F = dict(H=H, half=half, cell=cell, X=X, Y=Y, decks=decks, off=WK.walk_d(walk, cell),
             dwater=ndi.distance_transform_edt(~water) * cell if water.any() else np.full(H.shape, 99.0),
             drop3=ndi.maximum_filter(H, 3) - ndi.minimum_filter(H, 3))
    F["ok"] = (F["off"] >= WK.CLEAR) & (F["dwater"] > 2.0) & (F["drop3"] < 0.3) & (WK.deck_d(X, Y, decks, past=4.0) > 0.5)
    return F


def at(F, a, x, y):
    n = a.shape[0]
    return a[min(max(int((y + F["half"]) / F["cell"]), 0), n - 1), min(max(int((x + F["half"]) / F["cell"]), 0), n - 1)]


def seat(F, x, y, r=0.3):
    """The lowest ground under a post's foot (a square of half side r), 2 cm into it; never more than 35 cm under its middle."""
    zs = [at(F, F["H"], x + dx, y + dy) for dx in (-r, 0.0, r) for dy in (-r, 0.0, r)]
    return round(max(float(min(zs)), float(at(F, F["H"], x, y)) - 0.35) - 0.02, 3)


def audit(key, fix):
    lay_p, lay, rd_p, rd, rec = load(key)
    F = fields(lay, rd, rec)
    bad, changed = [], {lay_p: False, rd_p: False}
    lists = [(lay_p, lay.get("instances", []), False), (rd_p, rd.get("props", []), True)]
    Hm, ncut = WK.under_decks(F["H"], F["X"], F["Y"], F["cell"], F["decks"])
    print("%s: %d bridges; %d cells of the ground lie within %.2f m of a deck's top under it (the bakes take them down in the ground's mesh)" % (
        key, len(F["decks"]), ncut, WK.DROP))
    for d in F["decks"]:
        mx, my = (d["a"][0] + d["b"][0]) / 2, (d["a"][1] + d["b"][1]) / 2
        want = round(d["z"] + OLD_LIFT.get(d["mesh"], WK.LIFT), 3)
        for path, items, _ in lists:
            for it in items:
                if it["mesh"] == d["mesh"] and math.hypot(it["pos"][0] - mx, it["pos"][1] - my) < 3.0:
                    if abs(it["pos"][2] - want) > 1e-3:
                        if fix:
                            print("  bridge %-6s %s: %.3f -> %.3f" % (d["name"], d["mesh"], it["pos"][2], want))
                            it["pos"][2] = want
                            changed[path] = True
                        else:
                            bad.append("bridge %s (%s) stands at %.3f: its deck's record is %.3f, it should stand at %.3f" % (d["name"], d["mesh"], it["pos"][2], d["z"], want))
                    else:
                        print("  bridge %-6s %s at %.3f, %.0f cm over its landings" % (d["name"], d["mesh"], it["pos"][2], (it["pos"][2] - d["z"]) * 100))
    for path, items, rd_list in lists:
        for it in items:
            if not it["mesh"].startswith(WK.POSTS):
                continue
            x, y = it["pos"][0], it["pos"][1]
            if abs(x) > F["half"] - 1.0 or abs(y) > F["half"] - 1.0:
                continue
            dk = float(WK.deck_d(np.float64(x), np.float64(y), F["decks"], past=4.0))
            if at(F, F["off"], x, y) >= 0.2 and dk > 0.5:
                continue
            where = "a deck or the ground its end opens on" if dk <= 0.5 else "a path"
            if not fix:
                bad.append("%s at (%.1f, %.1f) stands on %s" % (it["mesh"], x, y, where))
                continue
            spot = WK.beside(F["ok"], x, y, -F["half"], -F["half"], F["cell"])
            if spot is None:
                bad.append("%s at (%.1f, %.1f) stands on %s and has no spot beside it within 6 m" % (it["mesh"], x, y, where))
                continue
            z = seat(F, *spot) if rd_list else round(float(at(F, F["H"], *spot)), 3)
            print("  %s at (%.1f, %.1f) stood on %s: moved %.1f m to (%.2f, %.2f, %.2f)" % (it["mesh"], x, y, where, math.hypot(spot[0] - x, spot[1] - y), spot[0], spot[1], z))
            it["pos"] = [round(spot[0], 3), round(spot[1], 3), z]
            changed[path] = True
    if fix:
        for path, doc in ((lay_p, lay), (rd_p, rd)):
            if changed[path]:
                json.dump(doc, open(path, "w"), indent=1)
                print("  written:", os.path.relpath(path, ROOT))
    for b in bad:
        print("  FAIL " + b)
    print("  %s" % ("%d FAILED" % len(bad) if bad else "walkways clear, bridges lifted"))
    return len(bad)


def ops(key, rev):
    """What moved, went or came in the records since `rev`, for the level."""
    out = []
    for rel in ("SourceArt/%s.json" % key, RD[key]):
        cur_p = os.path.join(ROOT, rel)
        if not os.path.exists(cur_p):
            continue
        try:
            old = json.loads(subprocess.run(["git", "-C", ROOT, "show", "%s:%s" % (rev, rel)], capture_output=True, check=True).stdout.decode("utf-8"))
        except subprocess.CalledProcessError:
            continue
        cur = json.load(open(cur_p))
        k = "props" if rel == RD[key] else "instances"
        sig = lambda it: json.dumps([it["mesh"], it["pos"], it.get("yaw", 0.0), it.get("scale", 1.0)])
        a = [it for it in old.get(k, [])]
        b = [it for it in cur.get(k, [])]
        sb = {}
        for it in b:
            sb[sig(it)] = sb.get(sig(it), 0) + 1
        gone = []
        for it in a:
            if sb.get(sig(it), 0) > 0:
                sb[sig(it)] -= 1
            else:
                gone.append(it)
        sa = {}
        for it in a:
            sa[sig(it)] = sa.get(sig(it), 0) + 1
        new = []
        for it in b:
            if sa.get(sig(it), 0) > 0:
                sa[sig(it)] -= 1
            else:
                new.append(it)
        for g in gone:
            near = sorted((n for n in new if n["mesh"] == g["mesh"]), key=lambda n: math.dist(n["pos"], g["pos"]))
            if near and math.dist(near[0]["pos"], g["pos"]) < 8.0:
                n = near[0]
                new.remove(n)
                out.append({"op": "move", "mesh": g["mesh"], "from": g["pos"], "to": n["pos"]})
            else:
                out.append({"op": "remove", "mesh": g["mesh"], "from": g["pos"]})
        for n in new:
            out.append({"op": "add", "mesh": n["mesh"], "to": n["pos"], "yaw": n.get("yaw", 0.0), "scale": n.get("scale", 1.0)})
    d = os.path.join(ROOT, "Saved", "BridgeFix")
    os.makedirs(d, exist_ok=True)
    p = os.path.join(d, key + "_ops.json")
    json.dump(out, open(p, "w"), indent=1)
    by = {}
    for o in out:
        by[o["op"]] = by.get(o["op"], 0) + 1
    print("%s: %s since %s -> %s" % (key, by or "nothing", rev, p))
    for o in out:
        print("  %-6s %-22s %s%s" % (o["op"], o["mesh"], o.get("from", ""), (" -> %s" % o["to"]) if "to" in o else ""))


def main(argv):
    keys = [a for a in argv if a in MAPS] or list(MAPS)
    if "--ops" in argv:
        for k in keys:
            ops(k, argv[argv.index("--ops") + 1])
        return 0
    return 1 if sum(audit(k, "--fix" in argv) for k in keys) else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
