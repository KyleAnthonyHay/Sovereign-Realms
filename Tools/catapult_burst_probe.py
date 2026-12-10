#!/usr/bin/env python3
"""The Catapult Tower's boulder looked at in a running game: lying in the bucket, in the air, and breaking apart where
it lands (UVLSiege::Shatter: the burning pieces, the red fire dust, the flash; VLCatapult.h "THE SHOT BREAKS APART").

    Tools/.venv/Scripts/python -I Tools/catapult_burst_probe.py [cup] [throw] [land] [--map valley2] [--time golden] [--out <folder>] [--keep]

  cup     the boulder in the bucket at rest, close (two sides and from above), and wound down to its catch
  throw   foes in reach: the boulder in the air and its burst on the ground among them, in slow motion
  land    `vl.Catapult land` on a foe's building and on open ground (the tower's boulder), and a catapult's smaller shot

Starts its own game on the Test World (which gives each side a Catapult Tower), as Tools/catapult_tower_probe.py does
(whose helpers it uses). Pictures: <project>/Saved/Screenshots/VL/fx_cb_<name>.png, copied to --out.
"""
import importlib.util
import math
import os
import re
import shutil
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))


def load(name):
    spec = importlib.util.spec_from_file_location(name, os.path.join(HERE, name + ".py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


ct = load("catapult_tower_probe")
fp = ct.fp
OUT = None
SLOW = 0.15


def shot(game, name):
    path = game.shot("cb_" + name, settle=0.05)
    if OUT and os.path.exists(path):
        shutil.copy(path, os.path.join(OUT, "cb_%s.png" % name))


def patient(game):
    """The game's answers read once its log has gone quiet (the helpers wait a fixed 0.8 s, too short on a shared machine)."""
    def ask(cmds, wait=0.4):
        since = game.size()
        game.send(cmds, 180)
        end, last, quiet = time.time() + 8.0, -1, time.time()
        while time.time() < end:
            n = game.size()
            if n != last:
                last, quiet = n, time.time()
            elif n > since and time.time() - quiet > max(wait, 1.0):
                break
            time.sleep(0.1)
        return game.text(since)
    game.ask = ask


def start(map_name, when):
    game = fp.Game("ctburst")
    game.wait(r"LogSovereignRealms", 300)
    time.sleep(4.0)
    since = game.size()
    game.send(["vl.Opt.IdleThrottle 0", "vl.Map " + map_name], 180)
    game.wait(r"match started on", 600, since)
    time.sleep(3.0)
    since = game.size()
    game.send("vl.TestWorld 1", 300)
    # (the Test World raises a whole base: on a busy machine that is most of a minute; both engines are then on their decks)
    end = time.time() + 300
    while len(re.findall(r"CATAPULT TOWER .*its engine stands", game.text(since))) < 2 and time.time() < end:
        time.sleep(1.0)
    time.sleep(6.0)
    patient(game)
    game.send(["ShowHUD", "vl.Mode overview", "vl.Time " + when, "vl.Time scale 0", "vl.Fog 0", "vl.Catapult.Log 1", "vl.AIForce 1 off", "vl.AIForce 0 off", "vl.Opt.Silhouette 0"])
    time.sleep(3.0)
    return game


def cup(game, b):
    e = ct.engine_of(game, b)
    yaw = e["yaw"]
    back = math.radians(yaw + 180.0)
    # the boulder at rest: 2.9 m behind the drum's axis and 4 m over the deck (the arm 28 degrees up)
    ball = (e["x"] + math.cos(back) * 235.0, e["y"] + math.sin(back) * 235.0, e["z"] + 445.0)
    # first without its flame (main kept it unlit: no flame is lit beyond vl.Catapult.FxDistance): the boulder and the bucket by themselves
    for name, off, pitch, dist in (("cup_bare", 125.0, -14.0, 620.0), ("cup_bare_b", -120.0, -10.0, 620.0), ("cup_bare_top", 160.0, -55.0, 700.0), ("cup_bare_deck", 150.0, -30.0, 1700.0)):
        ct.view(game, ball, dist, pitch, yaw + off, fov=40.0)
        time.sleep(0.8)
        shot(game, name)
    game.send("vl.Catapult.FxDistance 45000")
    time.sleep(3.5)
    for name, off, pitch, dist in (("cup_rest", 125.0, -14.0, 620.0), ("cup_rest_far", 150.0, -24.0, 1500.0)):
        ct.view(game, ball, dist, pitch, yaw + off, fov=40.0)
        time.sleep(0.8)
        shot(game, name)


def throw(game, b, foe_team):
    e = ct.engine_of(game, b)
    front = math.radians(e["yaw"])
    a = b.get("out", front)
    x, y = b["x"] + 4300.0 * math.cos(a), b["y"] + 4300.0 * math.sin(a)
    since = game.size()
    game.send("vl.SpawnTeam Archer %d %.0f %.0f 7" % (foe_team, x - 200, y - 65))
    ct.wait_for(game, r"its mark is VLTroop", since, 40.0)
    time.sleep(1.4)
    e = ct.engine_of(game, b)
    back = math.radians(e["yaw"] + 180.0)
    # wound down to its catch: the boulder low behind the engine
    ball = (e["x"] + math.cos(back) * 330.0, e["y"] + math.sin(back) * 330.0, e["z"] + 190.0)
    ct.view(game, ball, 700.0, -22.0, e["yaw"] + 118.0, fov=40.0)
    shot(game, "cup_cocked")
    ct.wait_for(game, r"looses at", since, 40.0)
    aim = re.findall(r"looses at V\(X=(-?[\d.]+), Y=(-?[\d.]+), Z=(-?[\d.]+)", game.text(since))[-1]
    fx, fy, fz = float(aim[0]), float(aim[1]), float(aim[2])
    way = math.degrees(math.atan2(fy - b["y"], fx - b["x"]))
    # in the air: from beside its way, half way out
    mid = ((b["x"] + fx) * 0.5, (b["y"] + fy) * 0.5, b["z"] + 1900.0)
    ct.view(game, mid, 3600.0, -4.0, way + 90.0, fov=50.0)
    time.sleep(0.6)
    game.send("slomo %.2f" % SLOW)
    shot(game, "flight")
    time.sleep(1.0)
    shot(game, "flight_b")
    time.sleep(1.0)
    shot(game, "flight_c")
    # its burst: from 20 m off, looking down at where it lands
    ct.view(game, (fx, fy, fz + 120.0), 2300.0, -32.0, way + 40.0, fov=45.0)
    ct.wait_for(game, r"stone lands at", since, 60.0)
    for k in range(8):
        shot(game, "burst%d" % k)
        time.sleep(0.25 if k < 3 else 1.3)
    game.send("slomo 1")
    time.sleep(2.0)
    shot(game, "burst_after")
    for line in re.findall(r"stone lands at.*|looses at.*", game.text(since))[-4:]:
        print("  ", line[:200])


def land(game, b, bs):
    def burst(tag, spot, big, yaw=35.0, dist=2400.0, pitch=-30.0, frames=7):
        ct.view(game, (spot[0], spot[1], spot[2] + 180.0), dist, pitch, yaw, fov=45.0)
        time.sleep(1.5)
        shot(game, tag + "_before")
        game.send(["slomo %.2f" % SLOW, "vl.Catapult land %.0f %.0f %.0f %s" % (spot[0], spot[1], spot[2], big)])
        for k in range(frames):
            shot(game, "%s%d" % (tag, k))
            time.sleep(0.2 if k < 3 else 1.2)
        game.send("slomo 1")
        time.sleep(3.5)

    foe = fp.pick(bs, 1, "SM_BarracksYard", "SM_ArcheryHall", "SM_Farmstead", "SM_TownHall", "SM_Granary") or fp.pick(bs, 1, "SM_")
    if foe:
        print("the building:", foe["name"], foe["mesh"])
        # (over its first roof: the burst is put on the roof or the wall top over the point, UVLDestruction::StoneHit)
        burst("building", (foe["roof"][0], foe["roof"][1], foe["z"]), "3", dist=max(2600.0, max(foe["sx"], foe["sy"]) * 2.2))
    # open ground beside the player's tower
    a = b.get("out", 0.0)
    ground = (b["x"] + 2600.0 * math.cos(a + 0.8), b["y"] + 2600.0 * math.sin(a + 0.8), b["z"])
    burst("ground", ground, "3")
    burst("small", ground, "1", dist=1700.0)
    for line in game.ask(["vl.Catapult", "vl.Ninja"], 0.8).strip().splitlines():
        if "bursts:" in line or "fire:" in line or "fireball" in line:
            print("  ", line[line.find("LogSovereignRealms"):][:300])


def main(argv):
    global OUT
    what = [a for a in argv if a in ("cup", "throw", "land")] or ["cup", "throw", "land"]
    map_name = argv[argv.index("--map") + 1] if "--map" in argv else "valley2"
    when = argv[argv.index("--time") + 1] if "--time" in argv else "golden"
    OUT = argv[argv.index("--out") + 1] if "--out" in argv else None
    if OUT:
        os.makedirs(OUT, exist_ok=True)
    game = start(map_name, when)
    try:
        bs = fp.buildings(game)
        towers = [x for x in bs if x["mesh"] == "SM_CatapultTower"]
        castle = fp.pick(bs, 0, "SM_Castle")
        if not [x for x in towers if x["team"] == 0] or not castle:
            raise RuntimeError("no Catapult Tower (or castle) of the player's on the Test World")
        if "cup" in what:
            game.send("vl.Catapult.FxDistance 0")        # (the new tower's boulder stays unlit until cup() has looked at it)
        b = ct.raise_tower(game, castle)
        mine = ["Swordsman_%d" % i for i in range(1, 161)] + ["Archer_%d" % i for i in range(1, 121)] + ["Catapult_%d" % i for i in range(1, 5)] + ["Spy_1"]
        for i in range(0, len(mine), 40):
            game.send(["vl.Kill " + n for n in mine[i:i + 40]])
        time.sleep(4.0)
        for name, n in (("Watch Tower", 8),):
            game.send(["vl.Demolish " + name] * n)
        time.sleep(2.0)
        print("the tower on open ground:", (b["name"], b["x"], b["y"], b["z"]))
        for w in what:
            {"cup": lambda: cup(game, b), "throw": lambda: throw(game, b, 1), "land": lambda: land(game, b, bs)}[w]()
        errors = re.findall(r".*(?:Error:|Ensure condition failed|Fatal error).*", game.text(0))
        print("errors in the log: %d" % len(errors))
        for line in errors[:8]:
            print("  ", line[:240])
    finally:
        if "--keep" not in argv:
            game.send("slomo 1")
            game.stop()


if __name__ == "__main__":
    main(sys.argv[1:])
