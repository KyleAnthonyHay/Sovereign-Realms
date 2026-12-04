#!/usr/bin/env python3
"""A galleon ordered to fire on one target of each kind (2026-12-03, the owner: "Cannon boat targeting: explicit
targeting of enemy ships, buildings, and troops"). One standalone game (Tools/ship_move_probe.py's Game; VL_PROBE_PROJECT
picks the checkout), the battle log on (vl.BattleLog 1, vl.Galleon.Log 1).

    Tools/.venv/Scripts/python -I Tools/cannon_probe.py [map] [--only ship,building,troops] [--shots DIR]

  ship      the overview: the galleon selected, a right click on the foe's own ship (vl.RightClick): it goes for it
  building  the overview: a right click on a building of the foe's with water in its guns' reach (vl.Galleon shore);
            a map with none: one of the player's by the shore is given to the foe first (vl.Galleon foe; the player's
            troops and its lookout's archer taken away, or they would go for it)
  troops    (after the building, by it) the hero view's command mode (R): a left click on the galleon selects it
            (vl.HeroOrder cselect), a right click on the foe's swordsmen put on the shore there is its mark (corder)

For each: the order taken (the log's "takes ... as its mark (ordered"), the balls that HIT and what they did.
--shots DIR: from a still game camera (vl.View free) framed on the action: the galleon firing at each kind, and the
command mode's hint at the crosshair over each kind (the galleon selected).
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

GSPAWN = re.compile(r"vl.Galleon spawn: (\S+) of team 0 at V\(X=([-\d.]+), Y=([-\d.]+), Z=([-\d.]+)\)")
LAND = re.compile(r"ship #(\d+) (\S+) team (\d) at V\(X=([-\d.]+), Y=([-\d.]+), Z=([-\d.]+)\) yaw ([-\d.]+)[^\n]*?landed (\d) at V\((?:X=([-\d.]+), Y=([-\d.]+), Z=([-\d.]+)|0)\)")
BALL = re.compile(r"galleon: a ball of (\S+) lands at [^:]*: (HIT|miss), (?:(\S+) takes (\d+) \(([\d.]+) of ([\d.]+) left\), )?(\d+) building\(s\), (\d+) unit\(s\), (\d+) damage")
SHORE = re.compile(r"galleon shore: (\S+) \((.*?)\) team (\d) at ([-\d.]+) ([-\d.]+) ([-\d.]+) health ([\d.]+)/([\d.]+): stand ([-\d.]+) ([-\d.]+), ([\d.]+) m")
SCREEN = re.compile(r"screen: point at ([-\d.]+) ([-\d.]+)( \(off the view\))?")
FOE = re.compile(r"galleon foe: (\S+) at ([-\d.]+) ([-\d.]+) ([-\d.]+)")


class Shots:
    def __init__(self, g, out):
        self.g, self.out, self.n = g, out, 0
        if out:
            os.makedirs(out, exist_ok=True)

    def take(self, name, caption):
        if not self.out:
            return
        self.n += 1
        tag = "cannon_%02d_%s" % (self.n, name)
        src = os.path.join(smp.SAVED, "Screenshots", "VL", tag + ".png")
        if os.path.exists(src):
            os.remove(src)
        self.g.send("vl.Shot %s ui" % tag)
        end = time.time() + 8.0
        while time.time() < end and not os.path.exists(src):
            time.sleep(0.3)
        time.sleep(0.5)
        dst = os.path.join(self.out, "%02d_%s.png" % (self.n, name))
        if os.path.exists(src):
            shutil.copyfile(src, dst)
            print("SHOT %s  %s" % (dst, caption))
        else:
            print("SHOT %s: not written" % dst)


def frame(g, at, from_dir, dist, height, fov=50.0):
    """A still game camera looking at the point at, from dist cm back along from_dir (2D) and height cm up."""
    n = math.hypot(*from_dir) or 1.0
    d = (from_dir[0] / n, from_dir[1] / n)
    cx, cy, cz = at[0] - d[0] * dist, at[1] - d[1] * dist, at[2] + height
    g.send("vl.View free %.0f %.0f %.0f %.1f %.1f %.0f" % (cx, cy, cz, -math.degrees(math.atan2(height, dist)), math.degrees(math.atan2(d[1], d[0])), fov))
    time.sleep(0.8)


def frame_seaward(g, ship, mark):
    """Low over the water behind the ship and off to one side, looking up the shore at the mark (above the trees in
    front of it): the ship's broadside in the foreground, the mark beyond."""
    along = (mark[0] - ship[0], mark[1] - ship[1])
    n = math.hypot(*along) or 1.0
    a, p = (along[0] / n, along[1] / n), (-along[1] / n, along[0] / n)
    cam = (ship[0] - a[0] * 2200.0 + p[0] * 1800.0, ship[1] - a[1] * 2200.0 + p[1] * 1800.0, ship[2] + 1100.0)
    to = (mark[0], mark[1], mark[2] + 500.0)
    d = (to[0] - cam[0], to[1] - cam[1], to[2] - cam[2])
    g.send("vl.View free %.0f %.0f %.0f %.1f %.1f 55" % (cam[0], cam[1], cam[2], math.degrees(math.atan2(d[2], math.hypot(d[0], d[1]))), math.degrees(math.atan2(d[1], d[0]))))
    time.sleep(0.8)


def frame_both(g, a, b):
    """Both a and b in view, side by side: the camera off the line between them."""
    mid = ((a[0] + b[0]) / 2, (a[1] + b[1]) / 2, (a[2] + b[2]) / 2)
    along = (b[0] - a[0], b[1] - a[1])
    sep = math.hypot(*along)
    frame(g, mid, (-along[1], along[0]), max(2600.0, sep * 1.2), max(2200.0, sep * 0.9))


def ship_of(g, name):
    for m in LAND.finditer(g.ask("vl.Ship state", 0.5)):
        if m.group(2) == name:
            return dict(i=int(m.group(1)), team=int(m.group(3)), x=float(m.group(4)), y=float(m.group(5)), z=float(m.group(6)), yaw=float(m.group(7)),
                        foot=(float(m.group(9)), float(m.group(10)), float(m.group(11))) if m.group(9) else None)
    return None


def balls(g, since, gal):
    return [dict(hit=m.group(2) == "HIT", ship=m.group(3), ship_dmg=int(m.group(4) or 0), b=int(m.group(7)), u=int(m.group(8)), dmg=int(m.group(9)))
            for m in BALL.finditer(g.text(since)) if m.group(1) == gal]


def watch(g, since, gal, label, want, seconds, is_hit=None, on_hit=None):
    """Until want(balls) or the time is up; on_hit(): once, at the first ball is_hit(ball). Prints what they did."""
    end = time.time() + seconds
    called = False
    while time.time() < end:
        bs = balls(g, since, gal)
        if on_hit and not called and any(is_hit(b) for b in bs):
            called = True
            on_hit()
        if want(bs):
            break
        time.sleep(0.4)
    bs = balls(g, since, gal)
    print("%s: %d ball(s) landed, %d HIT, %d damage (hull %d; buildings struck %d times, troops %d times)" % (label, len(bs), sum(1 for b in bs if b["hit"]), sum(b["dmg"] for b in bs),
          sum(b["ship_dmg"] for b in bs), sum(b["b"] for b in bs), sum(b["u"] for b in bs)))
    for ln in re.findall(r"galleon: %s[^\n]*(?:sails to|heaves to|leaves its mark|new course|mark is destroyed)[^\n]*" % re.escape(gal), g.text(since))[:6]:
        print("  " + ln.strip())
    return bs


def ordered(g, since, gal, seconds=3.0):
    return g.wait(r"galleon: %s \(team 0\) takes (\S+) as its mark \(ordered[^\n]*" % re.escape(gal), seconds, since)


def right_click_at(g, x, y, z):
    g.send(["vl.Mode overview", "vl.Look %.0f %.0f 0.35" % (x, y)])
    time.sleep(1.5)
    m = SCREEN.search(g.ask("vl.Screen %.0f %.0f %.0f" % (x, y, z), 0.5))
    if not m or m.group(3):
        print("  (the point is off the view)")
        return False
    g.send("vl.RightClick %s %s" % (m.group(1), m.group(2)))
    return True


def command_mode(g):
    g.send(["vl.Mode hero"])
    time.sleep(1.5)
    g.send("vl.HeroOrder mode on")
    time.sleep(0.3)


def hero_select(g, gal, G):
    """Command mode's left click on the galleon (a still camera looking at it across its beam)."""
    for z in (300.0, 150.0, 700.0):
        frame(g, (G["x"], G["y"], G["z"] + z), (math.cos(math.radians(G["yaw"] + 90.0)), math.sin(math.radians(G["yaw"] + 90.0))), 3000.0, 900.0)
        since = g.size()
        g.send("vl.HeroAim %.0f %.0f %.0f 4" % (G["x"], G["y"], G["z"] + z))
        time.sleep(0.3)
        g.send("vl.HeroOrder cselect")
        if g.wait(r"select the ship %s" % re.escape(gal), 2.0, since):
            return True
    return False


def hint(g, shots, G, at, name, caption, who=None):
    """The crosshair (vl.HeroAim) on at, the still camera looking at it from the side (the galleon off to one side,
    never between the camera and the mark): command mode's hint there."""
    along = (at[0] - G["x"], at[1] - G["y"])
    n = math.hypot(*along) or 1.0
    # (from the galleon's side of the mark, a third of the way round: over the water for a mark on the shore; nearer the
    # mark than the galleon is, so the galleon never stands between)
    frame(g, at, (-along[1] / n + 0.6 * along[0] / n, along[0] / n + 0.6 * along[1] / n), 2200.0, 1300.0)
    g.send(("vl.HeroAim %s" % who) if who else ("vl.HeroAim %.0f %.0f %.0f 5" % at))      # (a unit: by his name, where he is)
    time.sleep(0.5)
    shots.take(name, caption)


def run(key, only, out):
    g = smp.Game("cannon_%s" % key)
    shots = Shots(g, out)
    try:
        up.open_map(g, key)
        g.send(["vl.Galleon.Log 1", "vl.BattleLog 1", "DisableAllScreenMessages"])
        t = g.ask("vl.Galleon spawn 0", 2.0)
        m = GSPAWN.search(t)
        if not m:
            print("no galleon for the player:\n" + t[-600:])
            return 1
        gal = m.group(1)
        G = ship_of(g, gal)
        home = G["foot"]            # (the quay it lies at: where King David is kept out of harm's way)
        print("==== %s: %s (#%d) at %.0f %.0f" % (key, gal, G["i"], G["x"], G["y"]))
        ok = {}
        # (the player's other ships away: an empty one lying landed is stormed and taken by the foe's troops)
        for s in g.ships():
            if s["team"] == 0 and s["name"] != gal:
                g.ask("vl.Ship #%d remove" % s["i"], 0.4)
        # ---- the foe's ship, from the overview
        if "ship" in only:
            foes = [s for s in g.ships() if s["team"] == 1]
            if not foes:
                print("ship: the foe has no ship on this map")
            else:
                G = ship_of(g, gal)
                foe = min(foes, key=lambda s: math.hypot(s["x"] - G["x"], s["y"] - G["y"]))
                g.send(["vl.Ship #%d select" % G["i"]])
                time.sleep(0.3)
                since = g.size()
                right_click_at(g, foe["x"], foe["y"], G["z"] + 200.0)
                took = ordered(g, since, gal)
                print("ship: a right click on the foe's %s (%.0f m off): %s" % (foe["name"], math.hypot(foe["x"] - G["x"], foe["y"] - G["y"]) / 100.0, took.group(0) if took else "NOT taken"))
                g.send("slomo 2")

                def fire_ship():
                    g.send("slomo 1")
                    gg, ff = ship_of(g, gal), ship_of(g, foe["name"])
                    frame_both(g, (gg["x"], gg["y"], gg["z"]), (ff["x"], ff["y"], ff["z"]))
                    time.sleep(1.2)
                    shots.take("fire_ship", "The galleon hove to beside the foe's troop ship, its broadside striking the hull")
                    g.send(["vl.View follow", "slomo 2"])
                bs = watch(g, since, gal, "ship", lambda b: sum(1 for x in b if x["ship_dmg"] > 0) >= 6, 150, lambda b: b["ship_dmg"] > 0, fire_ship)
                g.send("slomo 1")
                ok["ship"] = bool(took) and any(b["ship"] == foe["name"] and b["ship_dmg"] > 0 for b in bs)
                if out:
                    gg, ff = ship_of(g, gal), ship_of(g, foe["name"])
                    if ff:
                        command_mode(g)
                        sel = hero_select(g, gal, gg)
                        hint(g, shots, gg, (ff["x"], ff["y"], ff["z"] + 250.0), "hint_ship",
                             "Command mode (R), the galleon selected%s: the hint at the crosshair over the foe's troop ship" % ("" if sel else " (NOT: the select missed)"))
                        g.send(["vl.HeroOrder mode off", "vl.Mode overview"])
                        time.sleep(1.0)
                # (the foe's ship away now, so that the galleon's guns are free for the next marks)
                ff = ship_of(g, foe["name"])
                if ff:
                    g.ask("vl.Ship #%d remove" % ff["i"], 0.4)
        # ---- a building of the foe's by the shore, from the overview; then troops by it, from command mode
        if "building" in only or "troops" in only:
            G = ship_of(g, gal)

            def cands(all_sides):
                return [dict(name=m.group(1), kind=m.group(2), team=int(m.group(3)), x=float(m.group(4)), y=float(m.group(5)), z=float(m.group(6)), hp=float(m.group(7)),
                             sx=float(m.group(9)), sy=float(m.group(10))) for m in SHORE.finditer(g.ask("vl.Galleon shore%s" % (" all" if all_sides else ""), 0.8))]
            cs = [c for c in cands(False) if c["kind"] != "Castle"]
            if not cs:
                mine = [c for c in cands(True) if c["team"] == 0 and c["kind"] != "Castle"]
                if mine:
                    b = min(mine, key=lambda c: math.hypot(c["sx"] - G["x"], c["sy"] - G["y"]))
                    # (the player's own troops would go for it at once, and its lookout's archer would hold it: away first)
                    for nm in re.findall(r"unit ((?:Swordsman|Archer|Tower Archer) \d+)\s+at", g.ask("vl.Units", 0.6)):
                        g.send("vl.Kill %s" % nm.replace(" ", "_"))
                    time.sleep(0.5)
                    if home:
                        g.send(["vl.Mode hero", "vl.Teleport %.0f %.0f %.0f" % (home[0], home[1], home[2] + 150.0), "vl.Mode overview"])     # (out of its lookout's reach)
                        time.sleep(1.0)
                    g.ask("vl.Galleon foe %s" % b["name"], 0.5)
                    print("building: no building of the foe's has water in reach on %s: the player's %s %s by the shore is given to the foe" % (key, b["kind"], b["name"]))
                    cs = [c for c in cands(False) if c["name"] == b["name"]]
            if not cs:
                print("building: no building with water in reach:")
                for ln in re.findall(r"galleon shore: [^\n]*", g.ask("vl.Galleon shore all", 0.8)):
                    print("  " + ln)
            else:
                b = min(cs, key=lambda c: math.hypot(c["sx"] - G["x"], c["sy"] - G["y"]))
                g.send(["vl.Ship #%d select" % G["i"]])
                time.sleep(0.3)
                since = g.size()
                right_click_at(g, b["x"], b["y"], b["z"] + 300.0)
                took = ordered(g, since, gal)
                print("building: a right click on the foe's %s %s (health %.0f; its stand %.0f m off the galleon): %s" % (b["kind"], b["name"], b["hp"],
                      math.hypot(b["sx"] - G["x"], b["sy"] - G["y"]) / 100.0, took.group(0) if took else "NOT taken"))
                g.send("slomo 2")

                def fire_building():
                    g.send("slomo 1")
                    gg = ship_of(g, gal)
                    frame_seaward(g, (gg["x"], gg["y"], gg["z"]), (b["x"], b["y"], b["z"]))
                    time.sleep(0.9)
                    shots.take("fire_building", "The galleon lying off the shore, its broadside striking the foe's %s" % b["kind"])
                    g.send(["vl.View follow", "slomo 2"])
                bs = watch(g, since, gal, "building", lambda x: sum(1 for y in x if y["b"] > 0) >= 6, 180, lambda x: x["b"] > 0, fire_building)
                g.send("slomo 1")
                after = [c for c in cands(False) if c["name"] == b["name"]]
                print("building: %s health %.0f -> %s" % (b["name"], b["hp"], "%.0f" % after[0]["hp"] if after else "gone"))
                ok["building"] = bool(took) and any(x["b"] > 0 and x["dmg"] > 0 for x in bs)
                # ---- command mode: select the galleon; the hint over the building; the foe's swordsmen by it
                if out or "troops" in only:
                    gg = ship_of(g, gal)
                    command_mode(g)
                    sel = hero_select(g, gal, gg)
                    print("command mode: a left click on the galleon: %s" % ("selected" if sel else "NOT selected"))
                    hint(g, shots, gg, (b["x"], b["y"], b["z"] + 300.0), "hint_building",
                         "Command mode (R), the galleon selected%s: the hint at the crosshair over the foe's %s" % ("" if sel else " (NOT: the select missed)", b["kind"]))
                    if "troops" in only:
                        d = (gg["x"] - b["x"], gg["y"] - b["y"])
                        n = math.hypot(*d) or 1.0
                        side = (-d[1] / n, d[0] / n)
                        # (on the shore between the galleon and the building: in its broadside's arc, where it lies)
                        tx, ty = gg["x"] - d[0] / n * 1900.0 + side[0] * 300.0, gg["y"] - d[1] / n * 1900.0 + side[1] * 300.0
                        g.send("vl.SpawnTeam Swordsman 1 %.0f %.0f 5 %.0f" % (tx, ty, math.degrees(math.atan2(-d[1], -d[0]))))
                        time.sleep(0.5)
                        us = [(m.group(1), float(m.group(2)), float(m.group(3)), float(m.group(4))) for m in FOE.finditer(g.ask("vl.Galleon foes", 0.6))]
                        u = min(us, key=lambda p: math.hypot(p[1] - tx, p[2] - ty)) if us else None
                        g.send("slomo 0.05")         # (they walk: time all but stopped while the crosshair is put on one of them)
                        if u:
                            hint(g, shots, gg, (u[1], u[2], u[3] + 90.0), "hint_troops",
                                 "Command mode (R), the galleon selected%s: the hint at the crosshair over the foe's swordsmen" % ("" if sel else " (NOT: the select missed)"), u[0])
                        # (they move: the crosshair on where the nearest of them is now, then at once the right click)
                        us = [(m.group(1), float(m.group(2)), float(m.group(3)), float(m.group(4))) for m in FOE.finditer(g.ask("vl.Galleon foes", 0.3))]
                        u = min(us, key=lambda p: math.hypot(p[1] - tx, p[2] - ty)) if us else u
                        since = g.size()
                        # (by his name: the crosshair on where he is that frame, and the right click in the same frame)
                        g.send((["vl.HeroAim %s" % u[0]] if u else []) + ["vl.HeroOrder corder", "slomo 1"])
                        took = ordered(g, since, gal)
                        print("troops: command mode, a right click on the foe's %s: %s" % (u[0] if u else "swordsmen (none found)", took.group(0) if took else "NOT taken\n" + "\n".join(
                            ln for ln in g.text(since).splitlines() if "hero" in ln or "galleon" in ln)[-800:]))

                        def fire_troops():
                            gg2 = ship_of(g, gal)
                            frame_seaward(g, (gg2["x"], gg2["y"], gg2["z"]), (tx, ty, u[3] if u else b["z"]))
                            time.sleep(0.15)
                            shots.take("fire_troops", "The galleon's broadside landing among the foe's swordsmen on the shore (ordered from command mode)")
                        bs = watch(g, since, gal, "troops", lambda x: sum(y["u"] for y in x) >= 6, 40, lambda x: x["u"] > 0, fire_troops)
                        ok["troops"] = bool(took) and sel and any(x["u"] > 0 and x["dmg"] > 0 for x in bs)
        hits = re.findall(r"hit: [^\n]* from %s [^\n]*" % re.escape(gal), g.text(0))
        print("battle log (vl.BattleLog 1): %d hit(s) on units and buildings from %s (a ship's hull: the galleon's own lines above)" % (len(hits), gal))
        for ln in [h for h in hits if " of team " in h][:2] + [h for h in hits if "Swordsman" in h][:3]:
            print("  " + ln.strip()[:200])
        print("RESULT %s: %s" % (key, ", ".join("%s %s" % (k, "ok" if v else "FAILED") for k, v in ok.items())))
        return 0 if ok and all(ok.values()) else 1
    finally:
        g.stop()


def main(argv):
    only = ["ship", "building", "troops"]
    out = None
    args = []
    i = 0
    while i < len(argv):
        if argv[i] == "--only":
            only = argv[i + 1].split(",")
            i += 2
            continue
        if argv[i] == "--shots":
            out = argv[i + 1]
            i += 2
            continue
        args.append(argv[i])
        i += 1
    rc = 0
    for key in args or ["havensound"]:
        rc |= run(key, only, out)
    return rc


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
