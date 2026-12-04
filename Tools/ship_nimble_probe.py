#!/usr/bin/env python3
"""The troop ship's handling and its unloading, measured on Kingsford (the owner, 2026-12-01: "make it more nimble, it
should be able to turn on its axis"; "the troops should come off and spread out"; the Unload pointer). One standalone
game (Tools/ship_move_probe.py's Game: the editor's binaries, -game, VL_PROBE_PROJECT picks the checkout), the
player's ship at its dock under the west cliff:

  exit     from its berth to deep water 150-300 m off (ship_move_probe's 'open' point): seconds
  turn     from there to a point 60 m astern: seconds until its heading has come round 165 degrees, and how far its
           middle went meanwhile (0: it turned on its axis)
  dock     back to its berth's land (it sails there and docks): seconds
  unload   (--unload) 20 swordsmen put aboard, the Unload pick armed (vl.Ship pick: as the panel's button does) and a
           click faked on the ground 25 m inland (vl.Ship pickat X Y): the ship's own record of the landing (vl.Ship
           unload's 'ship: landing done' line: landed, still near the gangplank, max overlap, seconds until all clear)

    Tools/.venv/Scripts/python Tools/ship_nimble_probe.py [--unload] [--tag NAME]
"""
import math
import os
import re
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ship_move_probe as smp  # noqa: E402

SAMPLE = re.compile(r"shiplog: s (\S+) t=([\d.]+) at=([-\d]+),([-\d]+) yaw=([-\d]+) v=(\d+)")
LANDING = re.compile(r"ship: landing done: (.*)")
PICK = re.compile(r"ship: unload pick: (.*)")


def main(argv):
    tag = "nimble"
    unload = "--unload" in argv
    if "--tag" in argv:
        tag = argv[argv.index("--tag") + 1]
    g = smp.Game(tag)
    out = {}
    try:
        if not g.wait(r"LogSovereignRealms", 240):
            raise RuntimeError("the game did not start")
        time.sleep(4.0)
        g.send(["vl.Opt.IdleThrottle 0"])
        since = g.size()
        g.send("vl.Map realm", 120)
        if not g.wait(r"match started on", 240, since):
            raise RuntimeError("no match")
        time.sleep(5.0)
        g.map = "realm"
        g.send(["vl.AIForce 1 off", "vl.Fog 0", "vl.Mode overview", "vl.Ship.Log 2"])
        ships = [s for s in g.ships() if s["team"] == 0]
        s0 = ships[0]
        print("ship %s at %.0f %.0f yaw %.0f landed %s" % (s0["name"], s0["x"], s0["y"], s0["yaw"], s0["landed"]))
        chart = smp.Chart(g.ask("vl.Ship #%d chart 170" % s0["i"], 2.0), (s0["x"], s0["y"]))
        t = smp.pick_targets(chart, (s0["x"], s0["y"]))
        # exit
        r = smp.order(g, s0["i"], "sail %.0f %.0f" % tuple(t["open"]), s0["name"], 200)
        out["exit"] = r["t"] if r else None
        print("exit: %s" % smp.summary(dict(r, arrived=True)) if r else "exit: no record")
        # to the roomiest deep water within reach (the chart round the berth), then turn: 40-60 m astern
        room = smp.deep_room(chart)
        dist = chart.dijkstra(chart.nearest_open(s0["x"], s0["y"]))
        cell = max((c for c in room if c in dist), key=lambda c: (room[c], -dist[c]))
        roomy = chart.world(*cell)
        print("roomiest deep water: %.0f %.0f (%.1f m to the nearest not deep)" % (roomy[0], roomy[1], room[cell] * 2.5))
        r = smp.order(g, s0["i"], "sail %.0f %.0f" % roomy, s0["name"], 200)
        out["roomy"] = r["t"] if r else None
        time.sleep(1.0)
        s = next(c for c in g.ships() if c["name"] == s0["name"])
        yaw0 = s["yaw"]
        back = None
        for d in (6000.0, 5000.0, 4000.0, 3000.0):
            p = (s["x"] - d * math.cos(math.radians(yaw0)), s["y"] - d * math.sin(math.radians(yaw0)))
            if chart.at(*chart.cell(*p)) == " ":
                back = p
                break
        back = back or (s["x"] - 3000.0 * math.cos(math.radians(yaw0)), s["y"] - 3000.0 * math.sin(math.radians(yaw0)))
        print("turn from %.0f %.0f yaw %.0f to %.0f %.0f" % (s["x"], s["y"], yaw0, back[0], back[1]))
        since = g.size()
        r = smp.order(g, s0["i"], "sail %.0f %.0f" % back, s0["name"], 120)
        turned = None
        for m in SAMPLE.finditer(g.text(since)):
            if m.group(1) != s0["name"]:
                continue
            d = abs((float(m.group(5)) - yaw0 + 180.0) % 360.0 - 180.0)
            if d >= 165.0:
                turned = (float(m.group(2)), math.hypot(float(m.group(3)) - s["x"], float(m.group(4)) - s["y"]))
                break
        out["turn"] = turned
        out["turn_order"] = r["t"] if r else None
        print("turn 180: %s s, its middle moved %s m meanwhile; the order (60 m astern, stopped) %s s" % (
            turned[0] if turned else "?", round(turned[1] / 100.0, 1) if turned else "?", r["t"] if r else "?"))
        # dock
        r = smp.order(g, s0["i"], "sail %.0f %.0f" % s0["land"], s0["name"], 200)
        out["dock"] = r["t"] if r else None
        print("dock: %s" % (smp.summary(dict(r, arrived=r["landed"] > 0)) if r else "no record"))
        if unload:
            time.sleep(2.0)
            since = g.size()
            # selected ashore, then put aboard: they drop out of the selection; selecting them all again takes none
            g.send(["vl.SpawnUnit Swordsman 20"])
            time.sleep(1.5)
            g.ask(["vl.SelectUnits troops", "vl.Ship pickstate"], 0.8)
            g.send(["vl.Ship #%d put all" % s0["i"]])
            time.sleep(1.0)
            g.ask(["vl.Ship pickstate", "vl.SelectUnits troops", "vl.Ship pickstate"], 0.8)
            s = next(c for c in g.ships() if c["name"] == s0["name"])
            lx, ly = s["land"]
            # 25 m inland of the gangplank's foot (away from the ship's middle)
            dx, dy = lx - s["x"], ly - s["y"]
            n = math.hypot(dx, dy) or 1.0
            to = (lx + dx / n * 2500.0, ly + dy / n * 2500.0)
            # the Unload pick, as the panel's button arms it; a frame later the system pointer is hidden
            g.ask(["vl.Ship #%d select" % s0["i"], "vl.Ship pick"], 1.0)
            g.ask(["vl.Ship pickstate"], 0.5)
            g.send("vl.Ship pickat %.0f %.0f" % to)
            m = g.wait(r"ship: landing done: [^\n]*", 120, since)
            for p in PICK.finditer(g.text(since)):
                print("pick: %s" % p.group(1))
            # ashore: selectable again
            last = None
            for last in PICK.finditer(g.ask(["vl.SelectUnits troops", "vl.Ship pickstate"], 0.8)):
                pass
            print("ashore, all troops selected: %s" % (last.group(1) if last else "?"))
            print("landing: %s" % (m.group(0) if m else "NO RECORD in 120 s"))
            out["landing"] = m.group(0) if m else None
    finally:
        g.stop()
    print(out)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
