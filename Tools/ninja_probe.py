#!/usr/bin/env python3
"""FluidNinja's effects looked at and measured in a running game (Docs/UE59/FLUIDNINJA.md; UVLNinja, VLNinja.*):

    Tools/.venv/Scripts/python.exe Tools/ninja_probe.py m2 | m3 [--map valley2] [--keep]

  m2      one catapult impact and one burning building (milestone 2), in the overhead view and on foot: pictures
          (Saved/Screenshots/VL/ninja_m2_*.png) and the frame with the simulations on and off (vl.Ninja.Enable)
  m3      buildings falling (milestone 3) on the map's Test World (both sides' towns built out): four of the enemy's
          at once in grid fragments with FluidNinja's dust, then four more the old way (sections, sprite dust), in
          the overhead view and on foot: what the fall cost a frame (`vl.FX`'s own account) and the pictures

The frame is read from `vl.Perf` (the engine's smoothed frame, game thread, render thread and GPU times) after the view
has stood for some seconds: the same scene with vl.Ninja.Enable 1 and 0, three readings each, the median taken.
Nothing else should be running (close the editor). --keep: the game stays open at the end.
"""
import os
import re
import statistics
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "ninja"))
import session as S  # noqa: E402

PERF = re.compile(r"perf: ([\d.]+) fps, ([\d.]+) ms \| game ([\d.]+) ms, draw ([\d.]+) ms, gpu ([\d.]+) ms")


def wait_templates(timeout=180):
    end = time.time() + timeout
    while time.time() < end:
        if S.logged("template level is in"):
            return True
        time.sleep(1.0)
    return False


def perf(settle=5.0, n=3, gap=1.5):
    """-> (fps, frame ms, game ms, draw ms, gpu ms): the median of n readings."""
    time.sleep(settle)
    rows = []
    for _ in range(n):
        before = len(S.logged("perf: "))
        S.send(["vl.Perf"])
        end = time.time() + 10
        while len(S.logged("perf: ")) == before and time.time() < end:
            time.sleep(0.1)
        m = PERF.search(S.logged("perf: ")[-1]) if S.logged("perf: ") else None
        if m:
            rows.append([float(x) for x in m.groups()])
        time.sleep(gap)
    return [statistics.median(c) for c in zip(*rows)] if rows else None


def shot(name, wait=0.0):
    if wait:
        time.sleep(wait)
    path = os.path.join(S.SHOTS, name + ".png")
    if os.path.exists(path):
        os.remove(path)
    S.send(["vl.Shot " + name])
    end = time.time() + 30
    while not os.path.exists(path) and time.time() < end:
        time.sleep(0.1)
    return path


def table(title, rows):
    print("\n" + title)
    print("%-44s %7s %8s %8s %8s %8s" % ("", "fps", "frame", "game", "draw", "gpu"))
    for name, r in rows:
        print("%-44s " % name + ("%7.1f %8.2f %8.2f %8.2f %8.2f" % tuple(r) if r else "no reading"))


def m2(game_map):
    # Lanternwick Falls: the player's town. The farm (team 0, SM_Farmstead_A) at -25000 13800 638 burns; the stones
    # land on the meadow between it and the castle.
    farm = (-25000.0, 13800.0, 638.0)
    stone = (-23300.0, 14800.0, 700.0)
    views = dict(
        overhead=("vl.HeroOrder mode on", "vl.View free -19500 8500 7500 -44 136.7 40"),        # the overview's height and angle
        onfoot=("vl.HeroOrder mode off", "vl.View free -23600 12700 830 -3 141 75"),              # a man's eye, 17 m from the farm
    )
    out = {}
    S.send(["vl.FX health 0.25 all"])
    time.sleep(8.0)
    for name, (mode, view) in views.items():
        S.send([mode, view, "vl.Ninja.Enable 1"])
        time.sleep(6.0)             # (a building without a simulation asks again every two seconds)
        S.send(["vl.FX stone %.0f %.0f %.0f" % stone])
        shot("ninja_m2_%s_impact" % name, 0.9)
        shot("ninja_m2_%s_fire" % name, 2.5)
        rows = []
        # the impacts keep coming while the frame is read: one every two seconds
        for label, on in (("FluidNinja on (1 fire, impacts)", 1), ("FluidNinja off (the sprite effects)", 0), ("FluidNinja on again", 1)):
            S.send(["vl.Ninja.Enable %d" % on])
            time.sleep(5.0)
            reads = []
            for _ in range(3):
                S.send(["vl.FX stone %.0f %.0f %.0f" % stone])
                r = perf(settle=1.2, n=1)
                if r:
                    reads.append(r)
            rows.append((label, [statistics.median(c) for c in zip(*reads)] if reads else None))
        S.send(["vl.Ninja"])
        out[name] = rows
        table("milestone 2, %s view (%s)" % (name, game_map), rows)
    for l in S.logged(r"ninja: \d+ container")[-1:]:
        print(l[l.find("ninja:"):])


FALL = re.compile(r"the last fall: (\d+) frames, ([\d.]+) ms a frame on average, the worst ([\d.]+) ms at ([\d.]+) s, the worst while they fell \(0\.3 \.\. 2\.3 s\) ([\d.]+) ms "
                  r"\(a calm frame: ([\d.]+) ms\); at most (\d+) building\(s\) and (\d+) bodies")


def m3(game_map):
    # Lanternwick Falls' Test World, the enemy's town (team 1) round 23500 -18500 1800. Each run takes four buildings
    # nearest a point; the castle never falls.
    runs = [
        ("overhead, grid fragments + FluidNinja dust", "on", "vl.View free 29000 -23800 8700 -44 136.7 40", (23500, -18500), True),
        ("overhead, sections + sprite dust (as before)", "on", "vl.View free 29000 -23800 8700 -44 136.7 40", (23500, -22800), False),
        ("on foot, grid fragments + FluidNinja dust", "off", "vl.View free 14300 -19300 1990 2 12 75", (17000, -19000), True),
        ("on foot, sections + sprite dust (as before)", "off", "vl.View free 26800 -18300 2010 2 82 75", (27300, -13500), False),
    ]
    rows = []
    S.send(["vl.AIForce 1 off", "vl.Fog 0"])
    for i, (label, mode, view, at, new) in enumerate(runs):
        S.send(["vl.HeroOrder mode " + mode, view, "vl.FX.Break.Grid %d" % (1 if new else 0), "vl.Ninja.Enable %d" % (1 if new else 0)])
        time.sleep(6.0)
        calm = perf(settle=1.0, n=3, gap=1.0)
        S.send(["vl.FX collapse 4 enemy %d %d" % at])
        time.sleep(10.0)        # (no picture while the fall is measured: taking one is a long frame of its own)
        S.send(["vl.FX", "vl.Ninja"])
        time.sleep(0.5)
        m = None
        for l in S.logged("the last fall")[-1:]:
            m = FALL.search(l)
        rows.append((label, calm, [float(x) for x in m.groups()] if m else None))
    # the pictures, from a fall that is not measured: the player's own town
    S.send(["vl.HeroOrder mode on", "vl.View free -19500 8500 6500 -40 136.7 40", "vl.FX.Break.Grid 1", "vl.Ninja.Enable 1"])
    time.sleep(6.0)
    S.send(["vl.FX collapse 3 mine -24500 14500"])
    for k, wait in enumerate((0.7, 0.6, 0.8, 1.2, 2.0)):
        shot("ninja_m3_fall_%d" % k, wait)
    print()
    print("milestone 3 (%s): four buildings falling at once" % game_map)
    print("%-48s %9s %9s %10s %12s %7s %7s" % ("", "calm gpu", "fall avg", "fall worst", "worst<2.3s", "bodies", "frames"))
    for label, calm, f in rows:
        if f:
            print("%-48s %9.2f %9.2f %10.2f %12.2f %7d %7d" % (label, calm[4] if calm else -1, f[1], f[2], f[4], f[7], f[0]))
        else:
            print("%-48s no reading" % label)
    for l in S.logged(r"ninja: \d+ container")[-1:]:
        print(l[l.find("ninja:"):])
    for l in S.logged(r"fx: \d+ building")[-1:]:
        print(l[l.find("fx:"):])


def main(argv):
    what = [a for a in argv if not a.startswith("--")] or ["m2"]
    game_map = argv[argv.index("--map") + 1] if "--map" in argv else "valley2"
    S.main(["start", game_map + ("test" if "m3" in what else "")])
    if not wait_templates():
        print("the template level did not come in: is this a second-generation map?")
    try:
        if "m2" in what:
            m2(game_map)
        if "m3" in what:
            time.sleep(8.0)
            m3(game_map)
    finally:
        if "--keep" not in argv:
            S.main(["quit"])


if __name__ == "__main__":
    main(sys.argv[1:])
