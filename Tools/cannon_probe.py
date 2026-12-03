#!/usr/bin/env python3
"""A galleon ordered to fire on one target of each kind (2026-12-03, the owner: "Cannon boat targeting: explicit
targeting of enemy ships, buildings, and troops"). One standalone game (Tools/ship_move_probe.py's Game; VL_PROBE_PROJECT
picks the checkout), the battle log on (vl.BattleLog 1, vl.Galleon.Log 1).

    Tools/.venv/Scripts/python -I Tools/cannon_probe.py [map] [--only troops,ship,building] [--shots]

  troops    the hero view's command mode (R): a left click on the player's galleon selects it (vl.HeroOrder cselect),
            a right click on the foe's troops put on the quay by it is its mark (corder)
  ship      the overview: the galleon selected, a right click on the foe's own ship (vl.RightClick): it sails to it
  building  the overview: a right click on the foe's building nearest it with water in its guns' reach (vl.Galleon shore)

For each: the order taken (the log's "takes ... as its mark (ordered"), the balls that HIT and what they did to it.
"""
import math
import os
import re
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ship_move_probe as smp  # noqa: E402
import unload_probe as up  # noqa: E402

GSPAWN = re.compile(r"vl.Galleon spawn: (\S+) of team 0 at V\(X=([-\d.]+), Y=([-\d.]+), Z=([-\d.]+)\)")
LAND = re.compile(r"ship #(\d+) (\S+) team (\d) at V\(X=([-\d.]+), Y=([-\d.]+), Z=([-\d.]+)\)[^\n]*?landed (\d) at V\((?:X=([-\d.]+), Y=([-\d.]+), Z=([-\d.]+)|0)\)")
BALL = re.compile(r"galleon: a ball of (\S+) lands at [^:]*: (HIT|miss), (?:(\S+) takes (\d+) \(([\d.]+) of ([\d.]+) left\), )?(\d+) building\(s\), (\d+) unit\(s\), (\d+) damage")
SHORE = re.compile(r"galleon shore: (\S+) \((.*?)\) team (\d) at ([-\d.]+) ([-\d.]+) ([-\d.]+) health ([\d.]+)/([\d.]+): stand ([-\d.]+) ([-\d.]+), ([\d.]+) m")
SCREEN = re.compile(r"screen: point at ([-\d.]+) ([-\d.]+)( \(off the view\))?")


def land_of(g, name):
    for m in LAND.finditer(g.ask("vl.Ship state", 0.5)):
        if m.group(2) == name:
            ship = (float(m.group(4)), float(m.group(5)), float(m.group(6)))
            foot = (float(m.group(8)), float(m.group(9)), float(m.group(10))) if m.group(8) else None
            return int(m.group(1)), ship, foot
    return None, None, None


def balls(g, since, gal):
    return [dict(hit=m.group(2) == "HIT", ship=m.group(3), ship_dmg=int(m.group(4) or 0), left=float(m.group(5) or 0), b=int(m.group(7)), u=int(m.group(8)), dmg=int(m.group(9)))
            for m in BALL.finditer(g.text(since)) if m.group(1) == gal]


def watch(g, since, gal, label, want, seconds):
    """Until want(balls) or the time is up (game seconds at slomo 2); prints what the balls did."""
    end = time.time() + seconds
    while time.time() < end:
        if want(balls(g, since, gal)):
            break
        time.sleep(1.0)
    bs = balls(g, since, gal)
    hits = [b for b in bs if b["hit"]]
    print("%s: %d ball(s) landed, %d HIT, %d damage (ships %d, buildings struck %d, troops struck %d)" % (label, len(bs), len(hits), sum(b["dmg"] for b in bs),
          sum(b["ship_dmg"] for b in bs), sum(b["b"] for b in bs), sum(b["u"] for b in bs)))
    for ln in re.findall(r"galleon: %s[^\n]*(?:sails to|heaves to|leaves its mark|new course|mark is destroyed)[^\n]*" % re.escape(gal), g.text(since))[:6]:
        print("  " + ln.strip())
    return bs


def right_click_at(g, x, y, z):
    g.send(["vl.Mode overview", "vl.Look %.0f %.0f 0.35" % (x, y)])
    time.sleep(1.5)
    m = SCREEN.search(g.ask("vl.Screen %.0f %.0f %.0f" % (x, y, z), 0.5))
    if not m or m.group(3):
        print("  (the point is off the view)")
        return False
    g.send("vl.RightClick %s %s" % (m.group(1), m.group(2)))
    return True


def run(key, only, shots):
    g = smp.Game("cannon_%s" % key)
    try:
        up.open_map(g, key)
        g.send(["vl.Galleon.Log 1", "vl.BattleLog 1"])
        t = g.ask("vl.Galleon spawn 0", 2.0)
        m = GSPAWN.search(t)
        if not m:
            print("no galleon for the player:\n" + t[-600:])
            return 1
        gal = m.group(1)
        gi, gpos, foot = land_of(g, gal)
        print("==== %s: %s (#%s) at %.0f %.0f, %s" % (key, gal, gi, gpos[0], gpos[1], "landed, its gangplank's foot at %.0f %.0f" % foot[:2] if foot else "not landed"))
        ok = {}
        # ---- troops, from the hero view's command mode
        if "troops" in only and foot:
            inland = (foot[0] - gpos[0], foot[1] - gpos[1])
            n = math.hypot(*inland) or 1.0
            inland = (inland[0] / n, inland[1] / n)
            kx, ky = foot[0] + inland[0] * 250.0, foot[1] + inland[1] * 250.0
            yaw = math.degrees(math.atan2(gpos[1] - ky, gpos[0] - kx))
            g.send(["vl.Mode hero", "vl.Teleport %.0f %.0f %.0f %.0f" % (kx, ky, foot[2] + 150.0, yaw), "vl.Orbit %.0f -12 700" % yaw])
            time.sleep(2.0)
            g.send(["vl.HeroOrder mode on", "vl.HeroAim %.0f %.0f %.0f 3" % (gpos[0], gpos[1], gpos[2] + 250.0)])
            time.sleep(0.3)
            sel = g.ask("vl.HeroOrder cselect", 0.6)
            took_sel = "select the ship %s" % gal in sel
            print("troops: command mode, a left click on the galleon: %s" % ("selected" if took_sel else "NOT selected"))
            # the foe's troops along the quay beside the ship (the guns' beam), the king looking at them
            side = (-inland[1], inland[0])
            tx, ty = foot[0] + inland[0] * 600.0 + side[0] * 300.0, foot[1] + inland[1] * 600.0 + side[1] * 300.0
            g.send("vl.SpawnTeam Swordsman 1 %.0f %.0f 5 0" % (tx, ty))
            yaw2 = math.degrees(math.atan2(ty - ky, tx - kx))
            g.send(["vl.Teleport %.0f %.0f %.0f %.0f" % (kx, ky, foot[2] + 150.0, yaw2), "vl.Orbit %.0f -18 600" % yaw2])
            time.sleep(0.8)
            g.send("vl.HeroAim %.0f %.0f 3" % (tx, ty))
            time.sleep(0.4)
            if shots:
                g.send("vl.Shot cannon_hint_%s ui" % key)
                time.sleep(0.6)
            since = g.size()
            t = g.ask("vl.HeroOrder corder", 0.8)
            took = re.search(r"galleon: %s \(team 0\) takes (\S+) as its mark \(ordered" % re.escape(gal), t)
            print("troops: command mode, a right click on the foe's swordsmen: %s" % ("its mark: " + took.group(1) if took else "NOT taken\n" + t[-800:]))
            bs = watch(g, since, gal, "troops", lambda b: sum(x["u"] for x in b) >= 4, 40)
            ok["troops"] = bool(took) and took_sel and any(b["u"] > 0 and b["dmg"] > 0 for b in bs)
            g.send(["vl.HeroOrder mode off", "vl.Mode overview"])
            time.sleep(1.0)
        # ---- the foe's ship, from the overview
        if "ship" in only:
            foes = [s for s in g.ships() if s["team"] == 1]
            if not foes:
                print("ship: the foe has no ship on this map")
            else:
                foe = min(foes, key=lambda s: math.hypot(s["x"] - gpos[0], s["y"] - gpos[1]))
                g.send(["vl.Ship #%d select" % gi])
                time.sleep(0.3)
                since = g.size()
                right_click_at(g, foe["x"], foe["y"], gpos[2] + 200.0)
                time.sleep(0.8)
                took = re.search(r"galleon: %s \(team 0\) takes (\S+) as its mark \(ordered[^\n]*" % re.escape(gal), g.text(since))
                print("ship: a right click on the foe's %s (%.0f m off): %s" % (foe["name"], math.hypot(foe["x"] - gpos[0], foe["y"] - gpos[1]) / 100.0, took.group(0) if took else "NOT taken"))
                g.send("slomo 2")
                bs = watch(g, since, gal, "ship", lambda b: sum(1 for x in b if x["ship_dmg"] > 0) >= 6, 150)
                if shots:
                    g.send(["slomo 1", "vl.Look %.0f %.0f 0.3" % (foe["x"], foe["y"])])
                    time.sleep(1.5)
                    g.send("vl.Shot cannon_ship_%s ui" % key)
                    time.sleep(1.0)
                g.send("slomo 1")
                ok["ship"] = bool(took) and any(b["ship"] == foe["name"] and b["ship_dmg"] > 0 for b in bs)
        # ---- a building of the foe's by the shore, from the overview
        if "building" in only:
            _, gpos, _ = land_of(g, gal)
            cands = [dict(name=m.group(1), kind=m.group(2), x=float(m.group(4)), y=float(m.group(5)), z=float(m.group(6)), hp=float(m.group(7)), sx=float(m.group(9)), sy=float(m.group(10)))
                     for m in SHORE.finditer(g.ask("vl.Galleon shore", 0.8))]
            cands = [c for c in cands if c["kind"] != "Castle"] or cands
            if not cands:
                print("building: no building of the foe's with water in reach")
            else:
                b = min(cands, key=lambda c: math.hypot(c["sx"] - gpos[0], c["sy"] - gpos[1]))
                g.send(["vl.Ship #%d select" % gi])
                time.sleep(0.3)
                since = g.size()
                right_click_at(g, b["x"], b["y"], b["z"] + 300.0)
                time.sleep(0.8)
                took = re.search(r"galleon: %s \(team 0\) takes (\S+) as its mark \(ordered[^\n]*" % re.escape(gal), g.text(since))
                print("building: a right click on the foe's %s %s (health %.0f; its stand %.0f m off the galleon): %s" % (b["kind"], b["name"], b["hp"],
                      math.hypot(b["sx"] - gpos[0], b["sy"] - gpos[1]) / 100.0, took.group(0) if took else "NOT taken"))
                g.send("slomo 2")
                bs = watch(g, since, gal, "building", lambda x: sum(1 for y in x if y["b"] > 0) >= 6, 180)
                g.send("slomo 1")
                after = [c for c in (dict(name=m.group(1), hp=float(m.group(7))) for m in SHORE.finditer(g.ask("vl.Galleon shore", 0.8))) if c["name"] == b["name"]]
                print("building: %s health %.0f -> %s" % (b["name"], b["hp"], "%.0f" % after[0]["hp"] if after else "gone (or no water in reach now)"))
                ok["building"] = bool(took) and any(x["b"] > 0 and x["dmg"] > 0 for x in bs)
        hits = re.findall(r"hit: [^\n]* from %s [^\n]*" % re.escape(gal), g.text(0))
        print("battle log (vl.BattleLog 1): %d hit(s) on units and buildings from %s (a ship's hull: the galleon's own lines above)" % (len(hits), gal))
        for ln in hits[:4]:
            print("  " + ln.strip()[:200])
        print("RESULT %s: %s" % (key, ", ".join("%s %s" % (k, "ok" if v else "FAILED") for k, v in ok.items())))
        return 0 if ok and all(ok.values()) else 1
    finally:
        g.stop()


def main(argv):
    only = ["troops", "ship", "building"]
    shots = False
    args = []
    i = 0
    while i < len(argv):
        if argv[i] == "--only":
            only = argv[i + 1].split(",")
            i += 2
            continue
        if argv[i] == "--shots":
            shots = True
        else:
            args.append(argv[i])
        i += 1
    rc = 0
    for key in args or ["sunderedisles"]:
        rc |= run(key, only, shots)
    return rc


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
