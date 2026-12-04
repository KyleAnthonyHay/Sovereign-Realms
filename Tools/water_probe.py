#!/usr/bin/env python3
"""The water's look and effects (2026-12-03): one standalone game, looked at through the game's own overview camera.

    Tools/.venv/Scripts/python Tools/water_probe.py [map] [--also stonebridge] [--shots DIR] [--only sea,wake,wade,sink]

(Tools/ship_move_probe.py's Game; VL_PROBE_PROJECT / VL_PROBE_EXE pick the checkout and the engine.) On the map
(default sunderedisles), with the fog and both commanders off:

  sea    vl.Water (what was measured: sheets, cells, how many a river's) and pictures of the open sea and of the shore
         by the player's first ship: water_<map>_sea.png, _shore.png; --also MAP: that map opened after, its water
         pictured over its middle and at each ship (water_<map>_inland*.png: the rivers and lakes).
  wake   a scout boat and a galleon of the player's are sent out over open water; pictures under way
         (water_<map>_wake1.png, _wake2.png) and vl.WaterFX's count of wakes; the galleon's bow spray (_spray.png) and
         a broadside into the open water abeam (_ball.png: the balls' splashes).
  wade   swordsmen put on the beach of the nearest shore berth and sent along the water's edge, one way and back;
         pictures (water_<map>_wade1.png, _wade2.png) and vl.WaterFX's count of wading units.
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


def view(g, x, y, z, up, back, yaw):
    """The free camera `back` m from the point x y z on the side `yaw` looks from and `up` m over it, looking at it."""
    r = math.radians(yaw)
    g.send(["vl.Mode overview", "vl.View free %.0f %.0f %.0f %.1f %.1f 60" % (x - math.cos(r) * back * 100.0, y - math.sin(r) * back * 100.0, z + up * 100.0,
                                                                             -math.degrees(math.atan2(up, back)), yaw)])
    time.sleep(1.0)


def waterline(g, px, py, dx, dy):
    """From a point of a beach toward the water (dx dy): the wet sand at the water's edge (0.6 m short of the first open water)."""
    for k in range(40):
        x, y = px + dx * k * 50.0, py + dy * k * 50.0
        m = re.search(r"water: ([\d.-]+) cm from the shore", g.ask("vl.Water %.0f %.0f" % (x, y), 0.25))
        if m and float(m.group(1)) > 0.0:
            return (x - dx * 60.0, y - dy * 60.0) if k else None
    return None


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
            names = [spawn(g, "scout", 0, mx, my, yaw), spawn(g, "galleon", 0, sea[0], sea[1], yaw)]
            time.sleep(1.0)
            far = open_water(g, dict(x=sea[0], y=sea[1]), 16000.0) or sea        # (a long leg, so they are under full sail for the pictures)

            def sail():
                for n in names:
                    s = ship_named(g, n) if n else None
                    if s:
                        g.send("vl.Ship #%d sail %.0f %.0f" % (s["i"], far[0] + (s["x"] - sea[0]) * 0.3, far[1] + (s["y"] - sea[1]) * 0.3))

            sail()
            # under way: the galleon's place twice, until it makes 6 m/s (the order given again if it has not moved)
            for k in range(14):
                a, t = ship_named(g, names[1] or names[0]), time.time()
                time.sleep(0.8)
                b = ship_named(g, names[1] or names[0])
                way = math.hypot(b["x"] - a["x"], b["y"] - a["y"]) / (time.time() - t) if a and b else 0.0
                if way > 600.0:
                    break
                if way < 50.0 and k in (3, 7, 11):
                    sail()
            for shot, wait, zoom in (("wake1", 0.0, 0.5), ("wake2", 0.5, 0.33)):
                time.sleep(wait)
                s = ship_named(g, names[1] or names[0])
                if s:
                    look(g, s["x"], s["y"], zoom)
                    snap(g, shots, "water_%s_%s" % (key, shot))
            print("  ", fx(g))
            for line in re.findall(r"waterfx: (ship .*)", g.ask("vl.WaterFX ships", 0.4)):
                print("    ", line)
            # the bow's spray (thrown now, for the picture) and a broadside into the open water abeam
            s = ship_named(g, names[1]) if names[1] else None
            if s:
                # (the view over where its stem will be in half a second)
                r0 = math.radians(s["yaw"])
                look(g, s["x"] + math.cos(r0) * 1700.0, s["y"] + math.sin(r0) * 1700.0, 0.24)
                g.send("vl.WaterFX spray")
                time.sleep(0.2)
                snap(g, shots, "water_%s_spray" % key)
                s = ship_named(g, names[1]) or s
                r = math.radians(s["yaw"] + 90.0)
                bx, by = s["x"] + math.cos(r) * 2600.0, s["y"] + math.sin(r) * 2600.0
                look(g, (s["x"] + bx) / 2.0, (s["y"] + by) / 2.0, 0.4)
                since = g.size()
                g.send(["vl.Galleon.Log 1", "vl.Galleon fire %.0f %.0f" % (bx, by)])
                if g.wait(r"galleon: a ball of \S+ lands", 8.0, since):
                    time.sleep(0.15)
                    snap(g, shots, "water_%s_ball" % key)
                else:
                    print("  ball: no ball landed")
            print("  ", fx(g))
        if "wade" in parts:
            # a beach: a berth on a shore (not a harbour's), its gangplank's foot on the sand; troops put there walk the
            # water's edge both ways
            berths = [m.groups() for m in up.BERTH.finditer(g.ask("vl.Ship berths scout", 2.5)) if m.group(11) == "shore"]
            if berths:
                b = min(berths, key=lambda q: math.hypot(float(q[7]) - home["x"], float(q[8]) - home["y"]))
                lx, ly, sx, sy = float(b[7]), float(b[8]), float(b[5]), float(b[6])
                dx, dy = sx - lx, sy - ly
                d = math.hypot(dx, dy) or 1.0
                dx, dy = dx / d, dy / d
                # the waterline before the gangplank's foot and 14 m along the shore: the troops walk the wet sand between
                a = waterline(g, lx, ly, dx, dy)
                b2 = waterline(g, lx - dy * 1400.0, ly + dx * 1400.0, dx, dy) or waterline(g, lx + dy * 1400.0, ly - dx * 1400.0, dx, dy)
                if a and b2:
                    g.send(["vl.Spawn Swordsman %.0f %.0f 8" % (lx, ly)])
                    time.sleep(0.8)
                    g.send(["vl.SelectUnits troops", "vl.Formation column", "vl.Order troops %.0f %.0f" % a])
                    time.sleep(4.0)
                    view(g, a[0] + (b2[0] - a[0]) * 0.3, a[1] + (b2[1] - a[1]) * 0.3, float(b[9]), 7.0, 9.0, math.degrees(math.atan2(-dy, -dx)))
                    for n, (to, wait) in enumerate(((b2, 1.7), (a, 4.2)), 1):
                        g.send(["vl.Order troops %.0f %.0f" % to])
                        time.sleep(wait)
                        snap(g, shots, "water_%s_wade%d" % (key, n))
                        print("  ", fx(g))
                else:
                    print("  wade: no waterline found by the berth at %.0f %.0f" % (lx, ly))
            else:
                print("  wade: no berth on a shore here")
        if "sink" in parts and sea:
            h = ship_named(g, home["name"]) or home
            sx, sy = h["x"] + (sea[0] - h["x"]) * 0.28, h["y"] + (sea[1] - h["y"]) * 0.28
            name = spawn(g, "galleon", 1, sx, sy, 30.0)
            time.sleep(1.5)
            s = ship_named(g, name) if name else None
            if s:
                look(g, s["x"], s["y"], 0.42)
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
                look(g, x, y, 0.4)
                snap(g, shots, "water_%s_inland%d" % (other, n))
                z = float((re.search(r"level ([\d.-]+)", g.ask("vl.Water %.0f %.0f" % (x, y), 0.3)) or [0, "0"])[1])
                view(g, x, y, z, 24.0, 10.0, 40.0)
                snap(g, shots, "water_%s_inland%d_above" % (other, n))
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
