#!/usr/bin/env python3
"""The Catapult Tower looked at in a running game (EVLBuilding::CatapultTower; UVLCatapultCombat's tower mode,
AVLTowerEngine: VLCatapult.*): the tower from every side, its engine's round with foes in reach (the wind, the load,
the lit shot, the throw, the blast), and the tower brought down.

    Tools/.venv/Scripts/python -I Tools/catapult_tower_probe.py [look] [fire] [wreck] [--map realmv3] [--out <folder>]

Starts its own game on the Test World (which gives each side a Siege Workshop and a Catapult Tower), as
Tools/fx_probe.py does: VL_PROBE_PROJECT is the .uproject to run (a worktree's, with Content junctioned).
Pictures: <project>/Saved/Screenshots/VL/fx_ct_<name>.png, copied to --out.
"""
import importlib.util
import math
import os
import re
import shutil
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("fx_probe", os.path.join(HERE, "fx_probe.py"))
fp = importlib.util.module_from_spec(spec)
spec.loader.exec_module(fp)

ENGINE = re.compile(r"tower engine on (\S+) \(team (-?\d+)\) at V?\(?X=(-?[\d.]+),? Y=(-?[\d.]+),? Z=(-?[\d.]+)\)? yaw (-?\d+)(?: BROKEN)?: (\w+)")
RELOAD, WINDUP = 10.0, 0.9
OUT = None


def engines(game):
    out = []
    for m in ENGINE.finditer(game.ask("vl.Catapult", 0.8)):
        out.append(dict(tower=m.group(1), team=int(m.group(2)), x=float(m.group(3)), y=float(m.group(4)), z=float(m.group(5)), yaw=float(m.group(6)), phase=m.group(7)))
    return out


def view(game, at, dist, pitch, yaw, fov=40.0, up=0.0):
    p, w = math.radians(pitch), math.radians(yaw)
    f = (math.cos(p) * math.cos(w), math.cos(p) * math.sin(w), math.sin(p))
    game.send("vl.View free %.0f %.0f %.0f %.1f %.1f %.0f" % (at[0] - f[0] * dist, at[1] - f[1] * dist, at[2] + up - f[2] * dist, pitch, yaw, fov))


def shot(game, name):
    path = game.shot("ct_" + name)
    if OUT and os.path.exists(path):
        shutil.copy(path, os.path.join(OUT, "ct_%s.png" % name))


def wait_for(game, pattern, since, seconds):
    end = time.time() + seconds
    while time.time() < end:
        if game.proc.poll() is not None:
            raise RuntimeError("the game exited while waiting for %s (%s)" % (pattern, game.log))
        if re.search(pattern, game.text(since)):
            return time.time()
        time.sleep(0.03)
    raise RuntimeError("%s did not appear in %s" % (pattern, game.log))


def engine_of(game, b):
    e = [k for k in engines(game) if abs(k["x"] - b["x"]) < 100 and abs(k["y"] - b["y"]) < 100]
    if not e:
        raise RuntimeError("no engine on the tower (vl.Catapult)")
    return e[0]


def raise_tower(game, castle):
    """A second tower of the player's on open ground, 140 m from the castle toward the map's middle (out of its watch
    towers' reach): laid as the build menu lays one (vl.Build: paid, a Builder sent), then finished at once. Returns it."""
    d = math.hypot(castle["x"], castle["y"]) or 1.0
    for far in (8500.0, 9500.0, 10500.0, 12000.0):
        px, py = castle["x"] - castle["x"] / d * far, castle["y"] - castle["y"] / d * far
        since = game.size()
        game.send("vl.Build cat %.0f %.0f 0 near" % (px, py))
        time.sleep(1.5)
        line = (re.findall(r"vl\.Build Catapult Tower.*", game.text(since)) or ["(no line)"])[-1]
        print("  ", line[:220])
        if "refused" in line:
            continue
        game.send("vl.FinishSite Catapult Tower")
        time.sleep(2.5)
        towers = [x for x in fp.buildings(game) if x["mesh"] == "SM_CatapultTower" and x["team"] == 0 and not x["site"]]
        towers.sort(key=lambda x: math.hypot(x["x"] - px, x["y"] - py))
        if towers and math.hypot(towers[0]["x"] - px, towers[0]["y"] - py) < 5000:
            towers[0]["out"] = math.atan2(towers[0]["y"] - castle["y"], towers[0]["x"] - castle["x"])
            return towers[0]
    raise RuntimeError("the second tower did not go up")


def look(game, b, tag=""):
    """The tower at the reference's angle, from eight sides, and close: its foot and its crown from four sides."""
    e = engine_of(game, b)
    front = e["yaw"]                    # (with no mark it faces out of the tower's front)
    mid = (b["x"], b["y"], b["z"] + 420.0)
    view(game, mid, 5200, -27, front + 180.0 + 20.0, fov=30.0)
    time.sleep(1.5)
    shot(game, tag + "ref")
    if tag:
        return
    for name, off in (("ref_b", -20.0), ("ref_c", 45.0), ("ref_d", -45.0)):
        view(game, mid, 4700, -27, front + 180.0 + off, fov=30.0)
        time.sleep(0.6)
        shot(game, name)
    for k in range(8):
        view(game, mid, 4700, -27, front + 180.0 + k * 45.0, fov=30.0)
        time.sleep(0.6)
        shot(game, "side%d" % k)
    for k in range(4):
        view(game, (b["x"], b["y"], b["z"] + 170.0), 1500, -12, front + 180.0 + k * 90.0 + 20.0, fov=40.0)
        time.sleep(0.5)
        shot(game, "foot%d" % k)
        view(game, (b["x"], b["y"], b["z"] + 800.0), 1500, -26, front + 180.0 + k * 90.0 + 20.0, fov=40.0)
        time.sleep(0.5)
        shot(game, "crown%d" % k)


def fire(game, b, foe_team):
    """Foes standing 32 m off: the engine's whole round, from the deck's level and from afar."""
    e = engine_of(game, b)
    deck = (e["x"], e["y"], e["z"])
    front = math.radians(e["yaw"])
    print("engine:", e)

    def foes(side=0.0, n=8, far=4600.0):
        # archers: they walk into their bows' reach of the tower (31 m from its walls) and stand there shooting at it,
        # in its engine's band; swordsmen run in under its least distance and pull it down
        a = b.get("out", front) + side                           # (away from the castle and its watch towers)
        x, y = b["x"] + far * math.cos(a), b["y"] + far * math.sin(a)
        game.send("vl.SpawnTeam Archer %d %.0f %.0f %d" % (foe_team, x - 200, y - 65, n))
        return x, y

    def close(pitch=-16, off=-48, dist=720, up=95):
        now = engine_of(game, b)
        view(game, deck, dist, pitch, now["yaw"] + off, fov=40.0, up=up)
        return now

    since = game.size()
    began = time.time()
    foes()
    t0 = wait_for(game, r"looses at", since, 40.0)
    landed = wait_for(game, r"stone lands at", since, 10.0)
    print("first shot: %.1f s from the foes' coming to the throw, %.1f s in the air" % (t0 - began, landed - t0))
    print("  ", re.findall(r"stone lands at.*", game.text(since))[-1][:200])
    close()
    time.sleep(max(0.0, t0 + RELOAD * 0.33 - time.time()))
    shot(game, "wind")
    time.sleep(max(0.0, t0 + RELOAD * 0.42 - time.time()))
    foes(0.3)                                                    # (so it has a mark as the shot is laid in: it is lit there)
    time.sleep(max(0.0, t0 + RELOAD * 0.745 - time.time()))
    close(off=-100, dist=640)
    shot(game, "pick")
    time.sleep(max(0.0, t0 + RELOAD * 0.875 - time.time()))
    shot(game, "lift")
    since = game.size()
    view(game, (b["x"], b["y"], b["z"] + 420.0), 5200, -27, e["yaw"] + 180.0 + 20.0, fov=30.0)       # the reference's angle, the shot burning
    time.sleep(max(0.0, t0 + RELOAD * 0.94 - time.time()))
    shot(game, "ref_lit")
    close()
    time.sleep(max(0.0, t0 + RELOAD * 0.985 - time.time()))
    shot(game, "lit")
    t1 = wait_for(game, r"looses at", since, 30.0)
    time.sleep(0.10)
    shot(game, "throw")
    time.sleep(0.5)
    shot(game, "recoil")
    wait_for(game, r"stone lands at", since, 10.0)
    # the next one from afar, the tower and where the shot comes down in one picture: the shot in the air, the blast
    time.sleep(max(0.0, t1 + RELOAD * 0.45 - time.time()))
    since = game.size()
    fx, fy = foes(-0.3, 10)
    wait_for(game, r"looses at", since, 60.0)
    aim = re.findall(r"looses at V\(X=(-?[\d.]+), Y=(-?[\d.]+)", game.text(since))[-1]
    fx, fy = float(aim[0]), float(aim[1])
    # (from behind and above the tower, along the shot's way: the engine, the shot going, where it comes down)
    view(game, (b["x"], b["y"], b["z"] + 900.0), 3000, -21, math.degrees(math.atan2(fy - b["y"], fx - b["x"])) + 9.0, fov=50.0)
    time.sleep(0.9)
    shot(game, "flight")
    wait_for(game, r"stone lands at", since, 10.0)
    time.sleep(0.12)
    shot(game, "blast")
    time.sleep(0.45)
    shot(game, "blast2")
    for line in re.findall(r"stone lands at.*|looses at.*|its mark is.*", game.text(0))[-10:]:
        print("  ", line[:200])
    for line in game.ask("vl.Catapult", 0.8).strip().splitlines():
        if "tower engine" in line or "last blast" in line:
            print("  ", line[line.find("LogSovereignRealms"):][:330])


def wreck(game, b):
    view(game, (b["x"], b["y"], b["z"] + 450.0), 4200, -26, 35.0, fov=34.0)
    time.sleep(0.5)
    game.send("vl.FX collapse 1 any %.0f %.0f" % (b["x"], b["y"]))
    for k, t in enumerate((0.5, 1.2, 2.4, 5.0)):
        time.sleep(t if k == 0 else t - (0.5, 1.2, 2.4, 5.0)[k - 1])
        shot(game, "wreck%d" % k)
    print(game.ask("vl.Catapult", 0.8).strip().splitlines()[-3:])


def main(argv):
    global OUT
    what = [a for a in argv if a in ("look", "fire", "wreck")] or ["look", "fire", "wreck"]
    map_name = argv[argv.index("--map") + 1] if "--map" in argv else "realmv3"
    OUT = argv[argv.index("--out") + 1] if "--out" in argv else None
    if OUT:
        os.makedirs(OUT, exist_ok=True)
    game = fp.start(map_name)
    try:
        game.send(["vl.Time golden", "vl.Time scale 0", "vl.Fog 0", "vl.Catapult.Log 1", "vl.AIForce 1 off", "vl.AIForce 0 off", "vl.Opt.Silhouette 0"])
        time.sleep(3.0)
        bs = fp.buildings(game)
        towers = [x for x in bs if x["mesh"] == "SM_CatapultTower"]
        print("catapult towers:", [(x["name"], x["team"], x["x"], x["y"], x["z"]) for x in towers])
        print("engines:", engines(game))
        castle = fp.pick(bs, 0, "SM_Castle")
        if not [x for x in towers if x["team"] == 0] or not castle:
            raise RuntimeError("no Catapult Tower (or castle) of the player's on the Test World")
        b = raise_tower(game, castle)
        # the Test World's own army goes (it would cut down the foes the tower is to throw at); the Builders stay
        mine = ["Swordsman_%d" % i for i in range(1, 161)] + ["Archer_%d" % i for i in range(1, 121)] + ["Catapult_%d" % i for i in range(1, 5)] + ["Spy_1"]
        for i in range(0, len(mine), 40):
            game.send(["vl.Kill " + n for n in mine[i:i + 40]])
        time.sleep(4.0)
        # ... and what the Test World raised round its castle (its watch towers would shoot the foes, its halls stand in
        # the picture's way): pulled down, every one the player raised in the match but the catapult towers
        since = game.size()
        for name, n in (("Watch Tower", 8), ("Farm", 12), ("Barracks", 3), ("Archery Range", 3), ("Granary", 1), ("Treasury", 1)):
            game.send(["vl.Demolish " + name] * n)
        time.sleep(3.0)
        print("pulled down:", len(re.findall(r"vl\.Demolish .*: done", game.text(since))))
        print("the tower on open ground:", (b["name"], b["x"], b["y"], b["z"]))
        theirs = [x for x in towers if x["team"] == 1]
        for w in what:
            {"look": lambda: look(game, b), "fire": lambda: fire(game, b, 1), "wreck": lambda: wreck(game, b)}[w]()
        if theirs and "look" in what:
            look(game, theirs[0], "enemy_")
    finally:
        if "--keep" not in argv:
            game.stop()


if __name__ == "__main__":
    main(sys.argv[1:])
