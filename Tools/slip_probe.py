#!/usr/bin/env python3
"""The harbours' slips (2026-12-02, the owner: "the boats should dock parallel with the extended wood planks because how
else would three boats fit at one time?"): three ships into the three slips of each harbour at once, a full load landed
from each, and each out again astern.

One standalone game per map (Tools/ship_move_probe.py's Game; VL_PROBE_PROJECT picks the checkout). On each map the
level's ships are taken away and the player's troops are spawned; then at each harbour (its slips: vl.Ship slips <kind>):

  - a Galleon, a Hulk and a Scout Boat are put out on the water off the slips, each 8 m beyond its slip's mouth and 50
    degrees off its line, and told to dock (vl.Ship #n dock): each lines up at the mouth of the free slip nearest it and
    glides in bow first. Its record: 'ship: ... lies in slip N: glided in in S s, its hull over a pier at H point(s) at
    most on the way, H now' (the hull's outline traced every 0.1 s against the piers and the quay: 0 = clear);
  - all three in: vl.Ship slips (who lies where, pier hits now), vl.Ship overlaps (two hulls overlapping: 0);
  - each is filled with the player's troops (vl.Ship put all) and unloaded (vl.Ship unload: down the gangplank onto the
    finger, up the finger to a block on the quay): 'ship: landing done' (landed, at their places, stuck by the plank);
  - each sails off (vl.Ship #n sail to the open sea before its slip): it glides straight out astern to the mouth first
    ('is out of slip N in S s ... (hull over a pier at H point(s) at most on the way)'), then turns and sails.

Screenshots (--shots DIR, default C:/Dev/SR-batch-1202/shots/slips): <map>_h<n>_in.png (the three in their slips),
<map>_h<n>_glide_in.png (the Hulk half way in), <map>_h<n>_back_out.png (the Galleon half way out).

    Tools/.venv/Scripts/python Tools/slip_probe.py [map ...] [--shots DIR] [--tag NAME] [--harbours 0,1]
"""
import math
import os
import re
import shutil
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ship_move_probe as smp  # noqa: E402
import unload_probe as up  # noqa: E402

SLIP = re.compile(r"ship slip berth: (\d+) kind (\d) lie ([-\d]+) ([-\d]+) yaw ([-\d]+) mouth ([-\d]+) ([-\d]+) axis ([-\d.]+) ([-\d.]+) land ([-\d]+) ([-\d]+) ([-\d]+) free (\d)")
SPAWNED = re.compile(r"vl.Ship spawn: (\S+) \(")
KINDS = [("galleon", 1), ("transport", 2), ("scout", 3)]
MAPS = ["sunderedisles", "realmv3"]


def snap(g, shots, name):
    g.send("vl.Shot slip_%s" % name)
    src = os.path.join(smp.SAVED, "Screenshots", "VL", "slip_%s.png" % name)
    for _ in range(40):
        if os.path.exists(src) and os.path.getsize(src) > 0:
            break
        time.sleep(0.25)
    time.sleep(0.5)
    if os.path.exists(src) and shots:
        os.makedirs(shots, exist_ok=True)
        shutil.copy(src, os.path.join(shots, "%s.png" % name))
        print("  shot %s" % os.path.join(shots, "%s.png" % name))


def view(g, cx, cy, cz, ax, ay, back=46.0, side=22.0, up=30.0, fov=60.0):
    """From out at sea before the slips and to one side, looking back at the harbour."""
    rx, ry = -ay, ax
    px, py = cx + (ax * back + rx * side) * 100.0, cy + (ay * back + ry * side) * 100.0
    yaw = math.degrees(math.atan2(cy - py, cx - px))
    pitch = -math.degrees(math.atan2(up, math.hypot(back, side)))
    g.send(["vl.Mode overview", "vl.View free %.0f %.0f %.0f %.1f %.1f %.0f" % (px, py, cz + up * 100.0, pitch, yaw, fov)])
    time.sleep(1.0)


def slips_of(g):
    out = {}
    for kind, k in KINDS:
        for m in SLIP.finditer(g.ask("vl.Ship slips %s" % kind, 1.0)):
            i = int(m.group(1))
            s = out.setdefault(i, dict(i=i, ax=float(m.group(8)), ay=float(m.group(9))))
            s[kind] = dict(lie=(float(m.group(3)), float(m.group(4))), yaw=float(m.group(5)), mouth=(float(m.group(6)), float(m.group(7))))
    slips = [out[i] for i in sorted(out)]
    harbours = []
    for s in slips:
        for h in harbours:
            if math.hypot(h[0]["galleon"]["lie"][0] - s["galleon"]["lie"][0], h[0]["galleon"]["lie"][1] - s["galleon"]["lie"][1]) < 6000.0:
                h.append(s)
                break
        else:
            harbours.append([s])
    return harbours


def run_map(key, shots, tag, which):
    g = smp.Game("slip_%s_%s" % (tag, key))
    res = dict(map=key, docks=[], lands=[], outs=[], overlaps=[], hits=[])
    try:
        up.open_map(g, key)
        for s in sorted(g.ships(), key=lambda s: -s["i"]):
            g.ask("vl.Ship #%d remove" % s["i"], 0.4)
        g.send(["vl.SpawnUnit Swordsman 34", "vl.SpawnUnit Archer 16"])
        time.sleep(2.0)
        harbours = slips_of(g)
        print("==== %s: %d harbour(s) with slips: %s" % (key, len(harbours), [[s["i"] for s in h] for h in harbours]))
        for hn, h in enumerate(harbours):
            if which and hn not in which:
                continue
            print("-- harbour %d: slips %s" % (hn, [s["i"] for s in h]))
            names = []
            z = 0.0
            # three ships off the slips, each told to dock: the free slip nearest it
            for s, (kind, k) in zip(h, KINDS):
                ax, ay = s["ax"], s["ay"]
                mx, my = s[kind]["mouth"]
                x, y = mx + ax * 800.0, my + ay * 800.0
                yaw = s[kind]["yaw"] + 50.0
                t = g.ask("vl.Ship spawn %s 0 %.0f %.0f %.0f" % (kind, x, y, yaw), 1.0)
                m = SPAWNED.search(t)
                if not m:
                    print("  %s: no ship" % kind)
                    continue
                name = m.group(1)
                ship = next((c for c in g.ships() if c["name"] == name), None)
                zm = re.search(r"ship #\d+ %s team \d at V\(X=[-\d.]+, Y=[-\d.]+, Z=([-\d.]+)\)" % re.escape(name), g.ask("vl.Ship state", 0.5))
                z = float(zm.group(1)) if zm else z
                since = g.size()
                if kind == "transport":
                    view(g, s[kind]["lie"][0], s[kind]["lie"][1], z, ax, ay, back=40.0, side=-18.0, up=22.0)
                g.send("vl.Ship #%d dock" % ship["i"])
                if kind == "transport":
                    lm = g.wait(r"ship: %s lined up at the mouth of slip \d+ in [\d.]+ s: in it goes \([\d.]+ m, ([\d.]+) s\)" % re.escape(name), 15.0, since)
                    if lm:
                        time.sleep(float(lm.group(1)) * 0.45)
                        snap(g, shots, "%s_h%d_glide_in" % (key, hn))
                d = g.wait(r"ship: %s lies in slip (\d+): glided in in ([\d.]+) s, its hull over a pier at (\d+) point\(s\) at most on the way, (\d+) now" % re.escape(name), 25.0, since)
                dk = g.wait(r"ship: %s docked in ([\d.]+) s at [^\n]*?: (landed[^\n]*|off the shore)" % re.escape(name), 2.0, since)
                r = dict(kind=kind, ship=name, slip=int(d.group(1)) if d else -1, glide=float(d.group(2)) if d else -1, hits=int(d.group(3)) if d else -1,
                         now=int(d.group(4)) if d else -1, total=float(dk.group(1)) if dk else -1, landed=bool(dk and dk.group(2).startswith("landed")))
                res["docks"].append(r)
                print("  %-9s %-28s into slip %2d: whole move %5.2f s, glide %4.2f s, hull over a pier at most %d point(s) on the way, %d now, %s" % (
                    kind, name, r["slip"], r["total"], r["glide"], r["hits"], r["now"], "landed" if r["landed"] else "NOT LANDED"))
                names.append((name, kind, s))
            # all three in
            t = g.ask("vl.Ship slips", 1.0)
            for line in re.findall(r"ship slip \d+ at [^\n]*", t):
                if any(n in line for (n, _, _) in names):
                    print("  " + line.split("LogSovereignRealms: ")[-1])
                    m = re.search(r"pier hits (\d+) now", line)
                    res["hits"].append(int(m.group(1)) if m else -1)
            t = g.ask("vl.Ship overlaps", 1.0)
            m = re.search(r"ship overlaps: (\d+)", t)
            res["overlaps"].append(int(m.group(1)) if m else -1)
            print("  hulls overlapping: %s" % (m.group(1) if m else "?"))
            c = h[1] if len(h) > 1 else h[0]
            view(g, c["galleon"]["lie"][0], c["galleon"]["lie"][1], z, c["ax"], c["ay"], back=44.0, side=26.0, up=30.0)
            snap(g, shots, "%s_h%d_in" % (key, hn))
            g.send("vl.View follow")
            # a full load landed from each
            for (name, kind, s) in names:
                ship = next((c for c in g.ships() if c["name"] == name), None)
                if ship:
                    res["lands"].append(up.land(g, ship, "%s slip %d" % (kind, s["i"]), shots, tag))
            # and out again, astern
            for n, (name, kind, s) in enumerate(names):
                ship = next((c for c in g.ships() if c["name"] == name), None)
                if not ship:
                    continue
                mx, my = s[kind]["mouth"]
                since = g.size()
                if n == 0:
                    view(g, s[kind]["lie"][0], s[kind]["lie"][1], z, s["ax"], s["ay"], back=40.0, side=20.0, up=22.0)
                g.send("vl.Ship #%d sail %.0f %.0f" % (ship["i"], mx + s["ax"] * 4500.0, my + s["ay"] * 4500.0))
                lm = g.wait(r"ship: %s leaves slip \d+: [\d.]+ m straight out to its mouth \(([\d.]+) s\)" % re.escape(name), 5.0, since)
                if n == 0 and lm:
                    time.sleep(float(lm.group(1)) * 0.5)
                    snap(g, shots, "%s_h%d_back_out" % (key, hn))
                o = g.wait(r"ship: %s is out of slip (\d+) in ([\d.]+) s, at its mouth [^\n]*?\(hull over a pier at (\d+) point\(s\) at most on the way\)" % re.escape(name), 15.0, since)
                r = dict(kind=kind, ship=name, out=bool(o), secs=float(o.group(2)) if o else -1, hits=int(o.group(3)) if o else -1)
                res["outs"].append(r)
                print("  %-9s %-28s out of its slip astern: %s, %.2f s, hull over a pier at most %d point(s)" % (kind, name, "yes" if r["out"] else "NO", r["secs"], r["hits"]))
                time.sleep(2.0)
            g.send("vl.View follow")
            time.sleep(6.0)
            for s2 in sorted([c for c in g.ships() if c["name"] in [n for (n, _, _) in names]], key=lambda c: -c["i"]):
                g.ask("vl.Ship #%d remove" % s2["i"], 0.4)
    finally:
        g.stop()
    return res


def main(argv):
    args = list(argv)
    tag, shots, which = "run", r"C:\Dev\SR-batch-1202\shots\slips", None
    for flag in ("--tag", "--shots", "--harbours"):
        if flag in args:
            v = args[args.index(flag) + 1]
            del args[args.index(flag):args.index(flag) + 2]
            if flag == "--tag":
                tag = v
            elif flag == "--shots":
                shots = v
            else:
                which = [int(x) for x in v.split(",")]
    allr = [run_map(k, shots, tag, which) for k in (args or MAPS)]
    for r in allr:
        d, l, o = r["docks"], r["lands"], r["outs"]
        print("%s: %d docked into slips (%d landed), most pier hits on a glide in %s, now %s; overlaps %s; landings %d of %d with everyone at their places (%d of %d troops); %d out astern, most pier hits %s" % (
            r["map"], sum(1 for x in d if x["slip"] >= 0), sum(1 for x in d if x["landed"]), max([x["hits"] for x in d] or [-1]), max(r["hits"] or [-1]), r["overlaps"],
            sum(1 for x in l if x["ok"]), len(l), sum(x["places"] for x in l), sum(x["of"] for x in l), sum(1 for x in o if x["out"]), max([x["hits"] for x in o] or [-1])))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
