#!/usr/bin/env python3
"""Ships crowding a harbour: never stuck overlapping (2026-12-02, shipfix: a scout boat lay 147 s inside a troop ship at
the enemy's quay on Sundered Isles). One standalone game (Tools/ship_move_probe.py's Game; VL_PROBE_PROJECT picks the
checkout); vl.Ship overlaps lists every two hulls afloat that overlap; vl.Ship.Log 1 gives each order's overlap_t.

    Tools/.venv/Scripts/python Tools/ship_crowd_probe.py [map] [--tag NAME] [--only repro,stacked,pileup,ai] [--ai-min N]

  repro    the scout boat put where it lay that time, by the enemy's troop ship at its quay, sails out through it
  stacked  a scout boat put inside a moored troop ship, a galleon inside a Hulk at sea: they draw apart
  pileup   every kind, both sides, put at the berths round the player's harbour at once; all sail to one point at once,
           then all home to dock at once
  ai       both sides' commanders (vl.AIvsAI 1) with gold to spend on ships, the game run fast; overlaps sampled
"""
import math
import os
import re
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ship_move_probe as smp  # noqa: E402
import unload_probe as up  # noqa: E402

OVER = re.compile(r"ship overlap: #(\d+) (\S+) \((.*?), team (\d), (.*?)\) and #(\d+) (\S+) \((.*?), team (\d), (.*?)\): (\d+) cm deep")
END = re.compile(r"shiplog: end (\S+) what=(\S+) how=(\S+) t=([\d.]+) [^\n]*?stuck=([\d.]+) [^\n]*?overlap_t=([\d.]+) min_gap=(\d+)")


def overlaps(g):
    t = g.ask("vl.Ship overlaps", 0.4)
    return [dict(a=m.group(2), ka=m.group(3), sa=m.group(5), b=m.group(7), kb=m.group(8), sb=m.group(10), deep=int(m.group(11))) for m in OVER.finditer(t)]


def ends(g, since):
    return [dict(ship=m.group(1), what=m.group(2), how=m.group(3), t=float(m.group(4)), stuck=float(m.group(5)), overlap=float(m.group(6)), gap=int(m.group(7)))
            for m in END.finditer(g.text(since))]


def spawn(g, kind, team, x=None, y=None, yaw=0.0):
    t = g.ask("vl.Ship spawn %s %d%s" % (kind, team, "" if x is None else " %.0f %.0f %.0f" % (x, y, yaw)), 0.8)
    m = up.SPAWN.search(t)
    return next((s for s in g.ships() if m and s["name"] == m.group(1)), None)


def report(g, label, since):
    e = ends(g, since)
    worst = max(e, key=lambda r: r["overlap"]) if e else None
    ov = overlaps(g)
    print("%s: %d orders ended; longest overlap %s; overlapping now: %d %s" % (label, len(e), "%.1f s (%s, %s, stuck %.1f s)" % (worst["overlap"], worst["ship"], worst["how"], worst["stuck"]) if worst else "-",
          len(ov), "; ".join("%s/%s %d cm" % (o["a"], o["b"], o["deep"]) for o in ov)))
    for ln in re.findall(r"ship: [^\n]*(?:draws off|is clear of the hull)[^\n]*", g.text(since))[:8]:
        print("  " + ln)
    return e, ov


def repro(g):
    """The scout boat where it lay on 2 Dec (the enemy's quay, Sundered Isles), sailing out through the troop ship."""
    foe = next((s for s in g.ships() if s["team"] == 1 and s["landed"]), None)
    if not foe:
        print("repro: no enemy ship at its quay: skipped")
        return
    s = spawn(g, "scout", 0, 19637.5, 14227.5, 0.0)
    if not s:
        print("repro: no scout")
        return
    d = (foe["x"] - s["x"], foe["y"] - s["y"])
    n = math.hypot(*d)
    since = g.size()
    for far in (30000.0, 20000.0, 12000.0):
        t = g.ask("vl.Ship #%d sail %.0f %.0f" % (s["i"], s["x"] + d[0] / n * far, s["y"] + d[1] / n * far), 0.5)
        if "sail ordered" in t:
            break
    time.sleep(40.0)
    report(g, "repro (scout through the troop ship at the quay)", since)
    g.ask("vl.Ship #%d remove" % s["i"], 0.4)


def stacked(g):
    """Hulls put inside others: they must draw apart."""
    since = g.size()
    home = next((s for s in g.ships() if s["team"] == 0 and s["landed"]), None)
    made = []
    if home:
        made.append(spawn(g, "scout", 0, home["x"] + 150.0, home["y"] + 60.0, home["yaw"]))
    chart = smp.Chart(g.ask("vl.Ship #%d chart 120" % (home or g.ships()[0])["i"], 2.0), ((home or g.ships()[0])["x"], (home or g.ships()[0])["y"]))
    tg = smp.pick_targets(chart, ((home or g.ships()[0])["x"], (home or g.ships()[0])["y"]))
    ox, oy = tg["open"]
    made.append(spawn(g, "transport", 0, ox, oy, 30.0))
    made.append(spawn(g, "galleon", 1, ox + 300.0, oy - 200.0, 70.0))
    time.sleep(1.0)
    print("stacked: at first: %d overlapping (%s)" % (len(overlaps(g)), ", ".join(s["name"] for s in made if s)))
    for k in range(8):
        time.sleep(2.0)
        if not overlaps(g):
            print("stacked: apart after %.0f s" % ((k + 1) * 2.0))
            break
    report(g, "stacked", since)
    for s in made:
        if s:
            cur = next((c for c in g.ships() if c["name"] == s["name"]), None)
            if cur:
                g.ask("vl.Ship #%d remove" % cur["i"], 0.3)


def pileup(g):
    """Every kind, both sides, at the berths round the player's harbour; all sail to one point, then all dock."""
    t = g.ask("vl.Harbour list", 0.5)
    m = re.search(r"harbour #\d+ team 0 [^\n]*? at V\(X=([-\d.]+), Y=([-\d.]+)", t)
    if not m:
        print("pileup: no harbour of the player's")
        return
    hx, hy = float(m.group(1)), float(m.group(2))
    since = g.size()
    made = []
    for kind, team in (("galleon", 0), ("scout", 1), ("transport", 0), ("scout", 0), ("troop", 1), ("galleon", 1)):
        bt = g.ask("vl.Ship berths %s 12" % kind, 2.0)
        bs = sorted([b for b in up.BERTH.finditer(bt)], key=lambda b: math.hypot(float(b.group(3)) - hx, float(b.group(4)) - hy))
        if bs and math.hypot(float(bs[0].group(3)) - hx, float(bs[0].group(4)) - hy) < 6000.0:
            s = spawn(g, kind, team, float(bs[0].group(6)), float(bs[0].group(7)), float(bs[0].group(5)))
            if s:
                made.append(s)
    ships = [s for s in g.ships() if math.hypot(s["x"] - hx, s["y"] - hy) < 7000.0]
    print("pileup: %d ships round the harbour (%s); overlapping: %d" % (len(ships), ", ".join("%s/%d" % (s["name"], s["team"]) for s in ships), len(overlaps(g))))
    home = {s["name"]: (s["land"], s["x"], s["y"]) for s in ships}
    chart = smp.Chart(g.ask("vl.Ship #%d chart 120" % ships[0]["i"], 2.0), (ships[0]["x"], ships[0]["y"]))
    tg = smp.pick_targets(chart, (ships[0]["x"], ships[0]["y"]))
    ox, oy = tg["open"]
    g.send(["vl.Ship #%d sail %.0f %.0f" % (s["i"], ox, oy) for s in ships])
    time.sleep(35.0)
    report(g, "pileup: all to one point", since)
    since2 = g.size()
    cmds = []
    for s in g.ships():
        if s["name"] in home:
            land, x, y = home[s["name"]]
            cmds.append("vl.Ship #%d dock %.0f %.0f 40" % (s["i"], x, y))
    g.send(cmds)
    time.sleep(40.0)
    report(g, "pileup: all home to dock", since2)
    for s in g.ships():
        if s["name"] in [c["name"] for c in made]:
            g.ask("vl.Ship #%d remove" % s["i"], 0.3)


def ai(g, minutes):
    """Both commanders buy and sail ships; the game fast; overlapping hulls sampled every few seconds."""
    since = g.size()
    g.send(["vl.AIForce 0 on", "vl.AIForce 1 on", "vl.AIvsAI 1", "vl.Give gold 6000", "vl.Give food 3000", "vl.Give gold 6000 enemy", "vl.Give food 3000 enemy", "vl.TimeScale 3"])
    held = {}
    worst = 0.0
    t0 = time.time()
    samples = 0
    while time.time() - t0 < minutes * 60.0 / 3.0:
        time.sleep(3.0)
        samples += 1
        now = set()
        for o in overlaps(g):
            key = tuple(sorted((o["a"], o["b"])))
            now.add(key)
            held[key] = held.get(key, 0) + 1
            worst = max(worst, held[key] * 9.0)
        for k in list(held):
            if k not in now:
                held.pop(k)
    g.send(["vl.TimeScale 1"])
    bought = re.findall(r"fleet: buys a ([A-Za-z ]+?) \(", g.text(since))
    print("ai: %d samples over %.0f game minutes; ships bought: %s; the longest two hulls stayed overlapping: %.0f game s" % (samples, minutes, ", ".join(bought) or "none", worst))
    report(g, "ai", since)


SCEN = {"repro": repro, "stacked": stacked, "pileup": pileup}


def main(argv):
    args = list(argv)
    tag, only, ai_min = "run", ["repro", "stacked", "pileup", "ai"], 8.0
    if "--tag" in args:
        tag = args[args.index("--tag") + 1]
    if "--only" in args:
        only = args[args.index("--only") + 1].split(",")
    if "--ai-min" in args:
        ai_min = float(args[args.index("--ai-min") + 1])
    key = args[0] if args and not args[0].startswith("--") else "sunderedisles"
    g = smp.Game("crowd_%s_%s" % (tag, key))
    try:
        up.open_map(g, key)
        for name in only:
            print("==== %s" % name)
            if name == "ai":
                ai(g, ai_min)
            else:
                SCEN[name](g)
    finally:
        g.stop()
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
