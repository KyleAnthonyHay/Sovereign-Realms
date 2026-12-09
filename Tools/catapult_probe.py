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


def settle(game, c, seconds=30.0):
    """Waits until it has stopped turning (by itself it turns to whatever it can throw at) and takes its place and yaw."""
    last = None
    end = time.time() + seconds
    while time.time() < end:
        now = [k for k in catapults(game) if k["name"] == c["name"]]
        if now and last is not None and abs(now[0]["yaw"] - last) < 0.5:
            c.update(now[0])
            return c
        last = now[0]["yaw"] if now else None
        time.sleep(1.5)
    return c


def fire(game, c, spot):
    game.send("vl.Catapult fire %.0f %.0f %s" % (spot[0], spot[1], c["name"].replace(" ", "_")))


def aim(game, c, yaw=0.0):
    """It throws at a spot 30 m off along that yaw until told otherwise (a spot of the ground: it takes no mark of its
    own meanwhile). Waits for the first throw (which also warms the fire's shaders). Returns the spot."""
    c["yaw"] = yaw
    target = local(c, 3000.0, 0.0)
    since = game.size()
    fire(game, c, target)
    wait_loose(game, since, 90.0)
    return target


def wait_for(game, pattern, since, seconds):
    """As Game.wait, looking 30 times a second (a picture of a shot in the air is timed from its line in the log)."""
    end = time.time() + seconds
    while time.time() < end:
        if game.proc.poll() is not None:
            raise RuntimeError("the game exited while waiting for %s (%s)" % (pattern, game.log))
        if re.search(pattern, game.text(since)):
            return time.time()
        time.sleep(0.03)
    raise RuntimeError("%s did not appear in %s" % (pattern, game.log))


def wait_loose(game, since, seconds=40.0):
    return wait_for(game, r"looses at", since, seconds)


def sleep_until(t):
    time.sleep(max(0.0, t - time.time()))


def shots(game, c):
    """The pictures of one catapult's cycle, from the game's own camera."""
    game.send("vl.Catapult.Log 1")
    target = aim(game, c)
    view(game, local(c, -40, 0), 1150, -24, c["yaw"] - 42)         # from behind its right shoulder, as the picture
    since = game.size()
    t0 = wait_loose(game, since)
    sleep_until(t0 + RELOAD * 0.33)
    game.shot("cat_wind")
    view(game, local(c, -110, 85, 0), 520, -14, c["yaw"] - 58, up=110)
    sleep_until(t0 + RELOAD * 0.45)
    game.shot("cat_wind_close")
    view(game, local(c, -150, 0, 0), 620, -12, c["yaw"] - 72, up=120)
    sleep_until(t0 + RELOAD * 0.74)
    game.shot("cat_pick")
    sleep_until(t0 + RELOAD * 0.875)
    game.shot("cat_lift")
    view(game, local(c, -40, 0), 1150, -24, c["yaw"] - 42)
    sleep_until(t0 + RELOAD * 0.97)
    game.shot("cat_lit")
    since = game.size()
    view(game, local(c, -120, 70, 0), 560, -12, c["yaw"] - 60, up=110)
    sleep_until(t0 + RELOAD + WINDUP * 0.8)
    game.shot("cat_pull")
    t1 = wait_loose(game, since)
    # the shot in the air, from the side; the blast at its mark
    # (30 m: 2.47 s in the air, 10 m up at the top of its arc. At 1.0 s it is 12 m out and 9.6 m up)
    view(game, local(c, 1250.0, 0.0), 2400, -4, c["yaw"] - 90, fov=45, up=1050)
    sleep_until(t1 + 0.95)
    game.shot("cat_flight")
    view(game, target, 1500, -26, c["yaw"] + 35, up=100)
    wait_for(game, r"stone lands at", since, 12)
    for k, pause in enumerate((0.06, 0.2, 0.3, 0.5, 0.8)):
        time.sleep(pause)
        game.shot("cat_blast%d" % k)
    # at rest: told to stop half way through its reload, it stands loaded with its crewman once that is done
    sleep_until(t1 + RELOAD * 0.5)
    game.send("vl.Catapult stop %s" % c["name"].replace(" ", "_"))
    view(game, local(c, -40, 0), 1150, -24, c["yaw"] - 42)
    sleep_until(t1 + RELOAD + 0.35)
    game.shot("cat_rest")
    print(game.ask("vl.Catapult", 0.6).strip())


def look(game, c):
    """Where it stands: from behind its right shoulder, and what lies ahead of it."""
    settle(game, c)
    print("settled:", c)
    view(game, local(c, -40, 0), 1150, -24, c["yaw"] - 42)
    time.sleep(1.5)
    game.shot("cat_look")
    view(game, local(c, 1500, 0), 4500, -35, c["yaw"] - 90, fov=45)
    time.sleep(1.0)
    game.shot("cat_look_wide")
    print(chr(10).join(l.split("LogSovereignRealms: ")[-1] for l in game.ask("vl.Catapult", 0.6).splitlines() if c["name"] in l))
    view(game, local(c, -40, 0), 800, -20, c["yaw"] - 100)
    time.sleep(6.0)
    game.shot("cat_look_side")
    print(chr(10).join(l.split("LogSovereignRealms: ")[-1] for l in game.ask("vl.Catapult", 0.6).splitlines() if c["name"] in l))


def audit(game, c):
    """Close up: his hands on the crank and the lever, his feet, the wheels on the ground."""
    target = aim(game, c)
    view(game, local(c, -118, 84, 0), 400, -12, c["yaw"] - 118, fov=38, up=95)      # (from in front of him, to his right: both fists on the grip)
    since = game.size()
    t0 = wait_loose(game, since)
    for k, share in enumerate((0.2, 0.3, 0.4, 0.5)):
        sleep_until(t0 + RELOAD * share)
        game.shot("cat_audit_crank%d" % k)
    view(game, local(c, -150, 0, 0), 520, -8, c["yaw"] - 84, fov=38, up=120)
    sleep_until(t0 + RELOAD * 0.76)
    game.shot("cat_audit_crate")
    sleep_until(t0 + RELOAD * 0.88)
    game.shot("cat_audit_bucket")
    view(game, local(c, -128, 62, 0), 400, -22, c["yaw"] + 152, fov=38, up=125)     # (from in front and to the left, over the frame: his hands on the lever)
    since = game.size()
    sleep_until(t0 + RELOAD + WINDUP * 0.85)
    game.shot("cat_audit_lever")
    t1 = wait_loose(game, since)
    # the wheels and his feet on the ground, from low down each side (he stands at the crank, then behind it)
    view(game, local(c, 0, 0, 0), 520, -3, c["yaw"] + 90, fov=38, up=45)
    sleep_until(t1 + RELOAD * 0.3)
    game.shot("cat_audit_ground_left")
    view(game, local(c, -60, 0, 0), 520, -3, c["yaw"] - 90, fov=38, up=45)
    sleep_until(t1 + RELOAD * 0.5)
    game.shot("cat_audit_ground_right")
    view(game, local(c, -150, 0, 0), 420, -3, c["yaw"] - 5, fov=38, up=45)
    sleep_until(t1 + RELOAD * 0.8)
    game.shot("cat_audit_ground_rear")
    print(game.ask("vl.Catapult", 0.6).strip())


def cost(game, c, extra=6):
    """Several catapults throwing at once: the frame with none throwing, with the fluid fire, and with sprites only."""
    game.send("vl.Spawn Catapult %.0f %.0f %d" % (local(c, -900, -400)[0], local(c, -900, -400)[1], extra))
    time.sleep(3.0)
    mine = [k for k in catapults(game) if k["team"] == c["team"] and math.hypot(k["x"] - c["x"], k["y"] - c["y"]) < 3000]      # (those here, not the two at the castle)
    spot = local(c, 3200.0, 0.0)
    game.send(["t.MaxFPS 0", "r.VSync 0"])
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
    game.send("vl.Catapult.FxDistance 0")
    time.sleep(RELOAD + 2)
    measure("no fire", 18.0)
    game.send("vl.Catapult.Crew 0")
    time.sleep(3.0)
    measure("no crew", 18.0)
    game.send(["vl.Catapult.Fluids 5", "vl.Catapult.FxDistance 45000", "vl.Catapult.Crew 1"])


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
    view(game, local(c, 0, 0), 1100, -22, c["yaw"] - 40)
    time.sleep(0.5)
    game.send("vl.Kill %s" % c["name"].replace(" ", "_"))
    time.sleep(0.45)
    game.shot("cat_wreck")
    time.sleep(0.8)
    game.shot("cat_wreck2")
    print([l for l in game.ask("vl.FX", 0.6).splitlines() if "bod" in l.lower()][-2:])


def main(argv):
    what = [a for a in argv if a in ("shots", "audit", "cost", "damage", "wreck", "look")] or ["shots", "audit", "cost", "damage", "wreck"]
    map_name = argv[argv.index("--map") + 1] if "--map" in argv else "realmv3"
    game = fp.start(map_name)
    try:
        game.send(["vl.Time golden", "vl.Time scale 0", "vl.Fog 0", "vl.Catapult.Log 1", "vl.AIForce 1 off"])      # (the enemy commander off: nobody comes for it)
        time.sleep(2.0)
        # the Test World's enemy army goes (its troops would come for a catapult standing in the open); its catapults stay
        # (vl.Units lists the player's only: the enemy's are named Enemy Swordsman 1 .., Enemy Archer 1 ..)
        foes = ["Enemy_Swordsman_%d" % i for i in range(1, 161)] + ["Enemy_Archer_%d" % i for i in range(1, 121)]
        for i in range(0, len(foes), 40):
            game.send(["vl.Kill " + n for n in foes[i:i + 40]])
        time.sleep(4.0)
        cats = catapults(game)
        mine = [k for k in cats if k["team"] == 0]
        print("catapults:", [(k["name"], k["team"]) for k in cats])
        if not mine:
            raise RuntimeError("no catapult of the player's on the Test World")
        c = mine[0]
        if "--at" in argv:
            # a fresh one on open ground (the Test World's stand among the town's houses)
            i = argv.index("--at")
            before = set(k["name"] for k in cats)
            game.send("vl.Spawn Catapult %s %s 1" % (argv[i + 1], argv[i + 2]))
            time.sleep(2.5)
            cats = catapults(game)
            new = [k for k in cats if k["name"] not in before]
            if new:
                c = new[0]
                mine = [k for k in cats if k["team"] == 0]
            print("on open ground:", c)
        if what != ["look"]:
            # (a game that is not cooked compiles the fire's shaders at their first use: three throws before any picture)
            aim(game, c)
            time.sleep(2 * RELOAD + 6)
        for w in what:
            {"shots": lambda: shots(game, c), "audit": lambda: audit(game, c), "cost": lambda: cost(game, c), "damage": lambda: damage(game, cats),
             "wreck": lambda: wreck(game, c), "look": lambda: look(game, c)}[w]()
    finally:
        if "--keep" not in argv:
            game.stop()
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
