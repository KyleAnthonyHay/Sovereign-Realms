#!/usr/bin/env python3
"""The catapult of the redesign looked at in a running game (VLCatapult.*): the machine at rest with its crewman, the
winding, the loading, the shot in the air, the blast; the crewman's hands against what they hold; a catapult destroyed;
what several catapults throwing at once cost a frame with the fluid fire and with sprites only; the blast's damage.

    Tools/.venv/Scripts/python -I Tools/catapult_probe.py [shots] [audit] [cost] [damage] [wreck] [--map realmv3]

Starts its own game (-game, its own inbox and log) as Tools/fx_probe.py does: VL_PROBE_PROJECT is the .uproject to run
(a worktree's, with Content junctioned). Pictures: <project>/Saved/Screenshots/VL/fx_cat_<name>.png.
"""
import importlib.util
import math
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("fx_probe", os.path.join(HERE, "fx_probe.py"))
fp = importlib.util.module_from_spec(spec)
spec.loader.exec_module(fp)

CAT = re.compile(r"catapult (.+?) \(team (-?\d+)\) at V?\(?X=(-?[\d.]+),? Y=(-?[\d.]+),? Z=(-?[\d.]+)\)? yaw (-?\d+)")
RELOAD, WINDUP = 8.0, 0.9


def catapults(game):
    out = []
    for m in CAT.finditer(game.ask("vl.Catapult", 0.8)):
        out.append(dict(name=m.group(1), team=int(m.group(2)), x=float(m.group(3)), y=float(m.group(4)), z=float(m.group(5)), yaw=float(m.group(6))))
    return out


def view(game, at, dist, pitch, yaw, fov=40.0, up=120.0):
    """Look at a point (x, y, z) from dist cm away, along that pitch and yaw."""
    p, w = math.radians(pitch), math.radians(yaw)
    f = (math.cos(p) * math.cos(w), math.cos(p) * math.sin(w), math.sin(p))
    game.send("vl.View free %.0f %.0f %.0f %.1f %.1f %.0f" % (at[0] - f[0] * dist, at[1] - f[1] * dist, at[2] + up - f[2] * dist, pitch, yaw, fov))


def local(c, fwd, right, up=0.0):
    """A point in a catapult's own frame (cm ahead, to its right, up)."""
    w = math.radians(c["yaw"])
    return (c["x"] + math.cos(w) * fwd - math.sin(w) * right, c["y"] + math.sin(w) * fwd + math.cos(w) * right, c["z"] + up)


def fire(game, c, spot):
    game.send("vl.Catapult fire %.0f %.0f %s" % (spot[0], spot[1], c["name"].replace(" ", "_")))


def wait_loose(game, since, seconds=40.0):
    game.wait(r"looses at", seconds, since)
    return time.time()


def sleep_until(t):
    time.sleep(max(0.0, t - time.time()))


def shots(game, c):
    """The pictures of one catapult's cycle, from the game's own camera."""
    target = local(c, 3000.0, 0.0)
    game.send(["vl.Catapult stop", "vl.Catapult.Log 1"])
    time.sleep(1.0)
    view(game, local(c, -40, 0), 1150, -24, c["yaw"] + 142)        # from behind its right shoulder, as the picture
    time.sleep(1.5)
    game.shot("cat_rest")
    # one throw to warm the shaders of the fire, then the cycle
    since = game.size()
    fire(game, c, target)
    t0 = wait_loose(game, since)
    sleep_until(t0 + RELOAD * 0.33)
    game.shot("cat_wind")
    view(game, local(c, -110, 85, 0), 520, -14, c["yaw"] + 118, up=110)
    sleep_until(t0 + RELOAD * 0.45)
    game.shot("cat_wind_close")
    view(game, local(c, -150, 0, 0), 600, -12, c["yaw"] + 155, up=120)
    sleep_until(t0 + RELOAD * 0.74)
    game.shot("cat_pick")
    sleep_until(t0 + RELOAD * 0.875)
    game.shot("cat_lift")
    view(game, local(c, -40, 0), 1150, -24, c["yaw"] + 142)
    sleep_until(t0 + RELOAD * 0.97)
    game.shot("cat_lit")
    since = game.size()
    view(game, local(c, -120, 70, 0), 560, -12, c["yaw"] + 112, up=110)
    sleep_until(t0 + RELOAD + WINDUP * 0.8)
    game.shot("cat_pull")
    t1 = wait_loose(game, since)
    # the shot in the air, from the side; the blast at its mark
    mid = local(c, 1500.0, 0.0)
    view(game, mid, 3300, -12, c["yaw"] + 90, fov=45, up=500)
    sleep_until(t1 + 1.25)
    game.shot("cat_flight")
    since = game.size()
    view(game, target, 1500, -26, c["yaw"] + 35, up=100)
    game.wait(r"stone lands at", 12, since)
    time.sleep(0.12)
    game.shot("cat_blast")
    time.sleep(0.45)
    game.shot("cat_blast2")
    time.sleep(1.0)
    game.shot("cat_smoke")
    game.send("vl.Catapult stop")
    print(game.ask("vl.Catapult", 0.6).strip())


def audit(game, c):
    """Close up: his hands on the crank and the lever, his feet, the wheels on the ground."""
    target = local(c, 3000.0, 0.0)
    since = game.size()
    fire(game, c, target)
    t0 = wait_loose(game, since)
    view(game, local(c, -118, 84, 0), 260, -8, c["yaw"] + 120, fov=38, up=100)
    for k, share in enumerate((0.2, 0.3, 0.4, 0.5)):
        sleep_until(t0 + RELOAD * share)
        game.shot("cat_audit_crank%d" % k)
    view(game, local(c, -150, 0, 0), 330, -6, c["yaw"] + 160, fov=38, up=125)
    sleep_until(t0 + RELOAD * 0.76)
    game.shot("cat_audit_crate")
    sleep_until(t0 + RELOAD * 0.88)
    game.shot("cat_audit_bucket")
    view(game, local(c, -128, 70, 0), 250, -8, c["yaw"] + 105, fov=38, up=115)
    since = game.size()
    sleep_until(t0 + RELOAD + WINDUP * 0.85)
    game.shot("cat_audit_lever")
    wait_loose(game, since)
    game.send("vl.Catapult stop")
    time.sleep(RELOAD + 0.5)
    # at rest: the wheels and his feet on the ground, from low down each side
    view(game, local(c, 0, 0, 0), 520, -3, c["yaw"] + 90, fov=38, up=45)
    time.sleep(0.6)
    game.shot("cat_audit_ground_left")
    view(game, local(c, -60, 0, 0), 520, -3, c["yaw"] - 90, fov=38, up=45)
    time.sleep(0.6)
    game.shot("cat_audit_ground_right")
    print(game.ask("vl.Catapult", 0.6).strip())


def cost(game, c, extra=6):
    """Several catapults throwing at once: the frame with none throwing, with the fluid fire, and with sprites only."""
    game.send("vl.Spawn Catapult %.0f %.0f %d" % (local(c, -900, -400)[0], local(c, -900, -400)[1], extra))
    time.sleep(3.0)
    mine = [k for k in catapults(game) if k["team"] == c["team"]]
    spot = local(c, 3200.0, 0.0)
    view(game, local(c, 1000, 0), 4200, -30, c["yaw"] + 25, fov=50, up=200)
    PERF = r"perf: ([\d.]+) fps, ([\d.]+) ms \| game ([\d.]+) ms, draw ([\d.]+) ms, gpu ([\d.]+) ms"

    def measure(tag, seconds):
        rows = []
        end = time.time() + seconds
        while time.time() < end:
            time.sleep(1.0)
            m = re.search(PERF, game.ask("vl.Perf", 0.25))
            if m:
                rows.append([float(v) for v in m.groups()])
        if rows:
            n = len(rows)
            avg = [sum(f[i] for f in rows) / n for i in range(5)]
            print("cost %-8s %d catapults: %.1f fps, frame %.2f ms (worst second %.2f), game %.2f, draw %.2f, gpu %.2f" % (tag, len(mine), avg[0], avg[1], max(f[1] for f in rows),
                                                                                                                         avg[2], avg[3], avg[4]))
        print(" ", [l.split("LogSovereignRealms: ")[-1] for l in game.ask("vl.Catapult", 0.6).splitlines() if "the fire:" in l][-1:])

    time.sleep(4.0)
    measure("idle", 8.0)
    for i, k in enumerate(mine):
        fire(game, k, (spot[0] + (i % 3 - 1) * 420, spot[1] + (i // 3 - 1) * 420))
    time.sleep(RELOAD + 3)                 # (the first throws warm the shaders and bring them into step)
    measure("fluids", 26.0)
    game.shot("cat_cost_fluids")
    game.send("vl.Catapult.Fluids 0")
    time.sleep(RELOAD + 2)
    measure("sprites", 26.0)
    game.send("vl.Catapult.Fluids 5")


def damage(game, cats):
    """An enemy catapult throws at a block of the player's swordsmen standing 30 m off: what the blast does (the log)."""
    foe = [k for k in cats if k["team"] != 0]
    if not foe:
        print("damage: no enemy catapult")
        return
    e = foe[0]
    spot = local(e, 3000.0, 0.0)
    game.send(["vl.Catapult.Log 1", "vl.Spawn Swordsman %.0f %.0f 15" % (spot[0] - 260, spot[1] - 130)])
    time.sleep(2.0)
    since = game.size()
    fire(game, e, spot)
    game.wait(r"stone lands at", 30, since)
    time.sleep(0.5)
    game.send("vl.Catapult stop")
    for line in game.text(since).splitlines():
        if "stone lands at" in line or "looses at" in line:
            print("damage:", line.split("LogSovereignRealms: ")[-1])


def wreck(game, c):
    view(game, local(c, 0, 0), 1100, -22, c["yaw"] + 150)
    time.sleep(0.5)
    game.send("vl.Kill %s" % c["name"].replace(" ", "_"))
    time.sleep(0.45)
    game.shot("cat_wreck")
    time.sleep(0.8)
    game.shot("cat_wreck2")
    print([l for l in game.ask("vl.FX", 0.6).splitlines() if "bod" in l.lower()][-2:])


def main(argv):
    what = [a for a in argv if not a.startswith("--")] or ["shots", "audit", "cost", "damage", "wreck"]
    map_name = argv[argv.index("--map") + 1] if "--map" in argv else "realmv3"
    game = fp.start(map_name)
    try:
        game.send(["vl.Time golden", "vl.Time scale 0", "vl.Fog 0"])
        time.sleep(2.0)
        cats = catapults(game)
        mine = [k for k in cats if k["team"] == 0]
        print("catapults:", [(k["name"], k["team"]) for k in cats])
        if not mine:
            raise RuntimeError("no catapult of the player's on the Test World")
        c = mine[0]
        for w in what:
            {"shots": lambda: shots(game, c), "audit": lambda: audit(game, c), "cost": lambda: cost(game, c), "damage": lambda: damage(game, cats),
             "wreck": lambda: wreck(game, mine[-1])}[w]()
    finally:
        if "--keep" not in argv:
            game.stop()
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
