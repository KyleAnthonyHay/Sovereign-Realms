#!/usr/bin/env python3
"""Does every kind of ship land everyone it carries, at every berth of a map? (2026-12-02, shipfix: troops coming off a
gangplank stuck against the water wall's posts beside its foot and gave up metres from their places.)

One standalone game per map (Tools/ship_move_probe.py's Game: the editor's binaries, -game, its own inbox and log;
VL_PROBE_PROJECT picks the checkout). On each map: vl.Ship berths <kind> lists the map's berths for that kind (by a
harbour, or on a shore: a beach, a cove); a ship of the kind is put at each (vl.Ship spawn kind 0 X Y Yaw, where it lies
snug), filled with the player's troops (vl.Ship put all), unloaded (vl.Ship unload: the block beyond the gangplank) and
its record read ('ship: landing done: ... landed, at_places, stuck_by_plank'); then it is removed (vl.Ship remove). The
level's own ships are landed at home too (an enemy's taken first: vl.Ship capture 0).

    Tools/.venv/Scripts/python Tools/unload_probe.py [map ...] [--tag NAME] [--kinds troop,galleon,transport,scout]
        [--shore N] [--shots DIR] [--troops N]

  --shore N   at most N berths on a shore per kind and map, spread over the map (default 4); every harbour berth is taken
Prints a line per landing and a table per map; GAVE UP and 'stuck and failed to move' lines are counted per landing.
"""
import math
import os
import re
import shutil
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ship_move_probe as smp  # noqa: E402

BERTH = re.compile(r"ship berth: #(\d+) kind (\d) at ([-\d]+) ([-\d]+) yaw ([-\d]+) lie ([-\d]+) ([-\d]+) land ([-\d]+) ([-\d]+) ([-\d]+) (harbour (\d+) team (\d)|shore)")
DONE = re.compile(r"ship: landing done: (\S+) landed=(\d+) of (\d+) at_places=(\d+) stuck_by_plank=(\d+) clear_s=([-\d.]+) all_s=([-\d.]+) max_overlap_cm=(\d+) nudged=(\d+)")
SPAWN = re.compile(r"vl.Ship spawn: (\S+) \((.*?)\) of team \d at V\(X=([-\d.]+), Y=([-\d.]+)[^\n]*?: [^\n]*?; (landed|off the shore), (\d) gangplank")
STUCK = re.compile(r"LogCharacterMovement: (\S+) is stuck and failed to move![^\n]*?Location: X=([-\d.]+) Y=([-\d.]+)[^\n]*?Component:(\S+)")
GAVE = re.compile(r"LogSovereignRealms: (.*?) GAVE UP (\d+) cm from its goal")
MAPS = ["sunderedisles", "realmv3", "stonebridge", "havensound"]
KINDS = ["troop", "galleon", "transport", "scout"]


def open_map(g, key):
    if not g.wait(r"LogSovereignRealms", 240):
        raise RuntimeError("the game did not start")
    time.sleep(4.0)
    g.send(["vl.Opt.IdleThrottle 0"])
    since = g.size()
    g.send("vl.Map %s" % key, 120)
    if not g.wait(r"match started on", 240, since):
        raise RuntimeError("no match")
    time.sleep(5.0)
    g.send(["vl.AIForce 1 off", "vl.AIForce 0 off", "vl.Fog 0", "vl.Ship.Log 1"])
    time.sleep(0.5)


def spread(berths, n):
    """At most n of them, far apart (each next the one furthest from those taken)."""
    if len(berths) <= n:
        return list(berths)
    out = [berths[0]]
    while len(out) < n:
        best = max(berths, key=lambda b: min(math.hypot(b["x"] - o["x"], b["y"] - o["y"]) for o in out))
        out.append(best)
    return out


def shot(g, shots, name, x, y, z=-500.0):
    """From straight over the point, the path grid drawn round it (vl.Grid: green open, yellow by a wall, the water
    wall's and the trap wall's posts red)."""
    g.send(["vl.Mode overview", "vl.Grid %.0f %.0f 1600" % (x, y), "vl.View free %.0f %.0f %.0f -89 0 60" % (x, y, z + 2900.0)])
    time.sleep(1.2)
    g.send("vl.Shot unload_%s" % name)
    time.sleep(0.8)
    g.send("vl.View follow")
    src = os.path.join(smp.SAVED, "Screenshots", "VL", "unload_%s.png" % name)
    for _ in range(20):
        if os.path.exists(src):
            break
        time.sleep(0.25)
    if os.path.exists(src) and shots:
        os.makedirs(shots, exist_ok=True)
        shutil.copy(src, os.path.join(shots, "%s.png" % name))


def land(g, ship, label, shots, tag, wait=95.0):
    """Fills that ship (by index) with the player's troops and unloads it; the landing's record."""
    t = g.ask("vl.Ship #%d put all" % ship["i"], 0.8)
    m = re.search(r"ship: put (\d+) of (\d+)", t)
    put = int(m.group(1)) if m else 0
    since = g.size()
    g.send("vl.Ship #%d unload" % ship["i"])
    d = g.wait(r"ship: landing done: %s [^\n]*" % re.escape(ship["name"]), wait, since)
    text = g.text(since)
    stuck = STUCK.findall(text)
    gave = GAVE.findall(text)
    walls = sorted(set(c for (_, _, _, c) in stuck))
    r = dict(label=label, ship=ship["name"], put=put, done=False, landed=0, of=put, places=0, byplank=0, clear=-1.0, all=-1.0, overlap=0, nudged=0,
             gave=len(gave), stuck=len(stuck), walls=",".join(w.split("_")[0] for w in walls)[:60])
    if d:
        m = DONE.search(d.group(0))
        r.update(done=True, landed=int(m.group(2)), of=int(m.group(3)), places=int(m.group(4)), byplank=int(m.group(5)), clear=float(m.group(6)), all=float(m.group(7)),
                 overlap=int(m.group(8)), nudged=int(m.group(9)))
    ok = r["done"] and r["places"] == r["of"]
    print("  %-44s %-16s put %2d: landed %2d of %2d, at places %2d, by plank %d, clear %5.1f s, all %5.1f s, overlap %3d cm, nudged %2d, gave up %2d, stuck-moves %3d %s%s" % (
        label, ship["name"], put, r["landed"], r["of"], r["places"], r["byplank"], r["clear"], r["all"], r["overlap"], r["nudged"], r["gave"], r["stuck"], r["walls"], "" if ok else "   <-- NOT ALL"))
    sys.stdout.flush()
    if not ok and shots:
        st = next((s for s in g.ships() if s["name"] == ship["name"]), None)
        if st and st["land"] != (0.0, 0.0):
            shot(g, shots, "%s_%s" % (tag, re.sub(r"[^a-z0-9]+", "_", label.lower())), st["land"][0], st["land"][1])
    r["ok"] = ok
    return r


def run_map(key, kinds, shore_n, shots, tag, troops):
    g = smp.Game("unload_%s_%s" % (tag, key))
    results = []
    try:
        open_map(g, key)
        g.send(["vl.SpawnUnit Swordsman %d" % (troops * 2 // 3), "vl.SpawnUnit Archer %d" % (troops - troops * 2 // 3)])
        time.sleep(2.0)
        print("==== %s" % key)
        # the level's own ships, at home (an enemy's taken first)
        for s in g.ships():
            if not s["landed"]:
                continue
            if s["team"] != 0:
                g.ask("vl.Ship #%d capture 0" % s["i"], 0.5)
            results.append(land(g, s, "home %s (team %d)" % (s["name"], s["team"]), shots, tag))
        # (2026-12-02) then taken away: they lie in a harbour's slip, which each kind is put in next
        for s in sorted(g.ships(), key=lambda s: -s["i"]):
            g.ask("vl.Ship #%d remove" % s["i"], 0.4)
        for kind in kinds:
            t = g.ask("vl.Ship berths %s 15" % kind, 3.0)
            berths = [dict(i=int(m.group(1)), x=float(m.group(3)), y=float(m.group(4)), yaw=float(m.group(5)), lx=float(m.group(6)), ly=float(m.group(7)),
                           where=("harbour %s" % m.group(12)) if m.group(12) else "shore") for m in BERTH.finditer(t)]
            harb = [b for b in berths if b["where"] != "shore"]
            beach = spread([b for b in berths if b["where"] == "shore"], shore_n)
            print("%s: %d berths (%d by a harbour, %d on a shore); landing at %d" % (kind, len(berths), len(harb), len(berths) - len(harb), len(harb) + len(beach)))
            for b in harb + beach:
                t = g.ask("vl.Ship spawn %s 0 %.0f %.0f %.0f" % (kind, b["lx"], b["ly"], b["yaw"]), 1.0)
                m = SPAWN.search(t)
                label = "%s %s @%.0f,%.0f" % (kind, b["where"], b["x"], b["y"])
                if not m:
                    print("  %-44s no ship" % label)
                    continue
                s = next((c for c in g.ships() if c["name"] == m.group(1)), None)
                if not s or m.group(5) != "landed":
                    print("  %-44s %s: NOT LANDED where it was put" % (label, m.group(1)))
                    results.append(dict(label=label, ship=m.group(1), ok=False, done=False, landed=0, of=0, places=0, byplank=0, gave=0, stuck=0, nolanding=True))
                else:
                    results.append(land(g, s, label, shots, tag))
                g.ask("vl.Ship #%d remove" % s["i"] if s else "vl.Ship state", 0.5)
    finally:
        g.stop()
    bad = [r for r in results if not r["ok"]]
    print("%s: %d landings, %d with everyone at their places; landed %d of %d troops, %d at their places; %d gave up, %d stuck-move lines" % (
        key, len(results), len(results) - len(bad), sum(r["landed"] for r in results), sum(r["of"] for r in results), sum(r["places"] for r in results),
        sum(r["gave"] for r in results), sum(r["stuck"] for r in results)))
    return results


def main(argv):
    args = list(argv)
    tag = "run"
    kinds = KINDS
    shore_n = 4
    troops = 18
    shots = r"C:\Dev\SR-batch-1202\shots\shipfix"
    for flag in ("--tag", "--kinds", "--shore", "--shots", "--troops"):
        if flag in args:
            v = args[args.index(flag) + 1]
            del args[args.index(flag):args.index(flag) + 2]
            if flag == "--tag":
                tag = v
            elif flag == "--kinds":
                kinds = v.split(",")
            elif flag == "--shore":
                shore_n = int(v)
            elif flag == "--shots":
                shots = v
            else:
                troops = int(v)
    maps = args or MAPS
    total = []
    for key in maps:
        total += run_map(key, kinds, shore_n, shots, tag, troops)
    bad = [r for r in total if not r["ok"]]
    print("ALL: %d landings, %d with everyone at their places; %d troops at their places of %d" % (len(total), len(total) - len(bad), sum(r["places"] for r in total), sum(r["of"] for r in total)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
