#!/usr/bin/env python3
"""The water's look and effects (2026-12-03): one standalone game, looked at through the game's own overview camera.

    Tools/.venv/Scripts/python Tools/water_probe.py [map] [--also stonebridge] [--shots DIR] [--only sea,wake,wade,sink]

(Tools/ship_move_probe.py's Game; VL_PROBE_PROJECT / VL_PROBE_EXE pick the checkout and the engine.) On the map
(default sunderedisles), with the fog and both commanders off:

  sea    vl.Water (what was measured: sheets, cells, how many a river's) and pictures of the open sea and of the shore
         by the player's first ship: water_<map>_sea.png, _shore.png; --also MAP: that map opened after, its water
         pictured over its middle and at each ship (water_<map>_inland*.png: the rivers and lakes).
  wake   a scout boat and a galleon of the player's are sent out over open water; pictures under way
         (water_<map>_wake1.png, _wake2.png) and vl.WaterFX's count of wakes.
  wade   swordsmen put into the shallows under the first ship's gangplank and ordered ashore; a picture as they come
         out (water_<map>_wade.png) and vl.WaterFX's count of wading units. (The maps keep troops out of the water
         today, so the test puts them in.)
  sink   an enemy galleon by the first ship, sunk by a blow (vl.WaterFX sink): pictures at 0.4, 1.6, 3.2, 5.0 and 7.5 s
         (water_<map>_sink_<n>.png) and the log's 'breaks up' line.

Prints what the log said; the pictures are copied to --shots (default C:/Dev/SR-batch-1203/water/shots).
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

FX = re.compile(r"waterfx: (\w.*)")
SPAWNED = re.compile(r"vl.Ship spawn: (\S+) \(")


def snap(g, shots, name):
    g.send("vl.Shot %s" % name)
    time.sleep(1.2)
    src = os.path.join(smp.SAVED, "Screenshots", "VL", name + ".png")
    for _ in range(40):
        if os.path.exists(src):
            break
        time.sleep(0.25)
    if os.path.exists(src):
        os.makedirs(shots, exist_ok=True)
        shutil.copy2(src, os.path.join(shots, name + ".png"))
        print("  shot %s" % os.path.join(shots, name + ".png"))
    else:
        print("  NO SHOT %s" % name)


def look(g, x, y, zoom=0.35, yaw=None):
    g.send(["vl.Mode overview", "vl.Look %.0f %.0f %.2f%s" % (x, y, zoom, "" if yaw is None else " %.0f" % yaw)])
    time.sleep(1.0)


def fx(g):
    m = FX.findall(g.ask("vl.WaterFX", 0.4))
    return m[-1] if m else "?"


def ship_named(g, name):
    return next((s for s in g.ships() if s["name"] == name), None)


def spawn(g, kind, team, x, y, yaw):
    m = SPAWNED.search(g.ask("vl.Ship spawn %s %d %.0f %.0f %.0f" % (kind, team, x, y, yaw), 1.0))
    return m.group(1) if m else None


def open_water(g, ship, far=9000.0):
    """A point of open water off the ship: the first of sixteen ways it can be sent that it does sail."""
    for k in range(16):
        a = k * math.pi / 8.0
        x, y = ship["x"] + math.cos(a) * far, ship["y"] + math.sin(a) * far
        d = float((re.search(r"water: ([\d.-]+) cm from the shore", g.ask("vl.Water %.0f %.0f" % (x, y), 0.3)) or [0, "0"])[1])
        if d >= 2500.0:
            return x, y
    return None


def run(key, shots, parts, also):
    g = smp.Game("water_%s" % key)
    try:
        up.open_map(g, key)
        print("==== %s" % key)
        print("  ", (re.findall(r"water: (\d+ sheet.*)", g.ask("vl.Water", 0.5)) or ["?"])[-1])
        print("  ", fx(g))
        ships = [s for s in g.ships() if s["team"] == 0]
        if not ships:
            print("  no ship of the player's here")
            return
        home = ships[0]
        sea = open_water(g, home)
        print("  the player's ship %s at %.0f %.0f; open water at %s" % (home["name"], home["x"], home["y"], sea))
        if "sea" in parts:
            look(g, home["x"], home["y"], 0.45)
            snap(g, shots, "water_%s_shore" % key)
            look(g, home["x"], home["y"], 0.15)
            snap(g, shots, "water_%s_shore_near" % key)
            if sea:
                look(g, sea[0], sea[1], 0.4)
                snap(g, shots, "water_%s_sea" % key)
        if "wake" in parts and sea:
            mx, my = (home["x"] + sea[0]) / 2.0, (home["y"] + sea[1]) / 2.0
            yaw = math.degrees(math.atan2(sea[1] - home["y"], sea[0] - home["x"]))
            names = [spawn(g, "scout", 0, mx, my, yaw), spawn(g, "galleon", 0, mx + 1500.0 * math.sin(math.radians(yaw)), my - 1500.0 * math.cos(math.radians(yaw)), yaw)]
            time.sleep(1.0)
            for n in names:
                s = ship_named(g, n) if n else None
                if s:
                    g.send("vl.Ship #%d sail %.0f %.0f" % (s["i"], sea[0] + (s["x"] - mx), sea[1] + (s["y"] - my)))
            for shot, wait, zoom in (("wake1", 3.5, 0.2), ("wake2", 2.0, 0.08)):
                time.sleep(wait)
                s = ship_named(g, names[1] or names[0])
                if s:
                    look(g, s["x"], s["y"], zoom)
                    snap(g, shots, "water_%s_%s" % (key, shot))
            print("  ", fx(g))
        if "wade" in parts:
            h = ship_named(g, home["name"])
            if h and h["landed"]:
                lx, ly = h["land"]
                dx, dy = h["x"] - lx, h["y"] - ly
                d = math.hypot(dx, dy) or 1.0
                # in the water between the gangplank's foot and the hull, and ordered ashore past the foot
                wx, wy = lx + dx / d * 260.0, ly + dy / d * 260.0
                g.send(["vl.Spawn Swordsman %.0f %.0f 6" % (wx, wy)])
                time.sleep(0.6)
                look(g, lx, ly, 0.05)
                g.send(["vl.Order troops %.0f %.0f" % (lx - dx / d * 900.0, ly - dy / d * 900.0)])
                time.sleep(0.9)
                snap(g, shots, "water_%s_wade" % key)
                print("  ", fx(g))
                time.sleep(1.0)
                snap(g, shots, "water_%s_wade2" % key)
                print("  ", fx(g))
            else:
                print("  wade: the first ship is not landed (no gangplank's foot to wade to)")
        if "sink" in parts and sea:
            h = ship_named(g, home["name"]) or home
            sx, sy = h["x"] + (sea[0] - h["x"]) * 0.28, h["y"] + (sea[1] - h["y"]) * 0.28
            name = spawn(g, "galleon", 1, sx, sy, 30.0)
            time.sleep(1.5)
            s = ship_named(g, name) if name else None
            if s:
                look(g, s["x"], s["y"], 0.12)
                snap(g, shots, "water_%s_sink_0" % key)
                since = g.size()
                t0 = time.time()
                g.send("vl.WaterFX sink 1")
                for n, t in enumerate((0.4, 1.6, 3.2, 5.0, 7.5), 1):
                    time.sleep(max(t - (time.time() - t0), 0.0))
                    g.send("vl.Shot water_%s_sink_%d" % (key, n))
                time.sleep(2.0)
                for n in range(1, 6):
                    snap_copy(shots, "water_%s_sink_%d" % (key, n))
                for line in re.findall(r"(waterfx: \S+ (?:breaks up|sinks whole).*|ship \S+ \(team \d\) sinks)", g.text(since)):
                    print("  ", line)
                print("  ", fx(g))
            else:
                print("  sink: no galleon spawned")
        for other in also:
            since = g.size()
            g.send("vl.Map %s" % other, 120)
            if not g.wait(r"match started on", 240, since):
                print("  %s: no match" % other)
                continue
            time.sleep(6.0)
            g.send(["vl.AIForce 1 off", "vl.AIForce 0 off", "vl.Fog 0"])
            time.sleep(1.0)
            print("==== %s" % other)
            print("  ", (re.findall(r"water: (\d+ sheet.*)", g.ask("vl.Water", 0.5)) or ["?"])[-1])
            m = re.search(r"water: river at ([\d.-]+) ([\d.-]+)", g.ask("vl.Water river", 0.5))
            pts = [(float(m.group(1)), float(m.group(2)))] if m else []
            pts += [(s["x"], s["y"]) for s in g.ships()[:1]]
            for n, (x, y) in enumerate(pts):
                look(g, x, y, 0.3)
                snap(g, shots, "water_%s_inland%d" % (other, n))
                look(g, x, y, 0.08)
                snap(g, shots, "water_%s_inland%d_near" % (other, n))
    finally:
        g.stop()


def snap_copy(shots, name):
    src = os.path.join(smp.SAVED, "Screenshots", "VL", name + ".png")
    if os.path.exists(src):
        os.makedirs(shots, exist_ok=True)
        shutil.copy2(src, os.path.join(shots, name + ".png"))
        print("  shot %s" % os.path.join(shots, name + ".png"))
    else:
        print("  NO SHOT %s" % name)


def main(argv):
    shots = argv[argv.index("--shots") + 1] if "--shots" in argv else "C:/Dev/SR-batch-1203/water/shots"
    parts = argv[argv.index("--only") + 1].split(",") if "--only" in argv else ["sea", "wake", "wade", "sink"]
    also = argv[argv.index("--also") + 1].split(",") if "--also" in argv else []
    skip = set()
    for flag in ("--shots", "--only", "--also"):
        if flag in argv:
            skip |= {argv.index(flag), argv.index(flag) + 1}
    maps = [a for i, a in enumerate(argv) if i not in skip]
    run(maps[0] if maps else "sunderedisles", shots, parts, also)


if __name__ == "__main__":
    main(sys.argv[1:])
