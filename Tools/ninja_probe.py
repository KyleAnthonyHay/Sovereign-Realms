#!/usr/bin/env python3
"""FluidNinja's effects looked at and measured in a running game (Docs/UE59/FLUIDNINJA.md; UVLNinja, VLNinja.*):

    Tools/.venv/Scripts/python.exe Tools/ninja_probe.py m2 | m3 | m4 [--map valley2] [--keep]

  m2      one catapult impact and one burning building (milestone 2), in the overhead view and on foot: pictures
          (Saved/Screenshots/VL/ninja_m2_*.png) and the frame with the simulations on and off (vl.Ninja.Enable)
  m3      buildings falling (milestone 3) on the map's Test World (both sides' towns built out): four of the enemy's
          at once in grid fragments with FluidNinja's dust, then four more the old way (sections, sprite dust), in
          the overhead view and on foot: what the fall cost a frame (`vl.FX`'s own account) and the pictures
  battle  the battle validation: on the Test World the enemy's town burns, stones land in it and buildings fall, all
          together, overhead and on foot, with FluidNinja on and off (--map valley2 | highcliff)
  mp      multiplayer: a host and a joining game on this PC; the events are the host's (burning, a catapult's stones,
          buildings destroyed) and the joining game's own FluidNinja effects are counted (vl.Ninja, vl.FX in each)
  m4      the water (milestone 4): a platoon wading to and fro through a ford with FluidNinja's water on and off, in
          both views; the wading limit at the lake's shore (vl.Wade.Info); the great fall with its mist on and off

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


def m4(game_map):
    # Lanternwick Falls: the west arm's ford (a platoon wading to and fro), the lake's shore (the wading limit), the
    # great fall (its mist). The frame with FluidNinja's water on and off, overhead and on foot.
    ford_a, ford_b = (-13700, 8600), (-10800, 7400)
    S.send(["vl.AIForce 1 off", "vl.Fog 0", "vl.DayNight time 0.5", "vl.Spawn Swordsman %d %d 12" % ford_a])
    time.sleep(3.0)
    # ---- the wading limit: six more sent from the lake's shore out into the lake stop in the shallows
    S.send(["vl.Spawn Archer -8800 -12600 6"])
    time.sleep(2.0)
    S.send(["vl.Order archers -6000 -16500 run"])
    time.sleep(14.0)
    S.send(["vl.Wade.Info"])
    time.sleep(0.5)
    for l in S.logged("wade: ")[-8:]:
        print(l[l.find("wade:"):][:230])
    views = dict(
        overhead=("vl.HeroOrder mode on", "vl.View free -12200 10800 5200 -50 -90 45"),
        onfoot=("vl.HeroOrder mode off", "vl.View free -12600 9100 800 -6 -62 75"),
    )
    for name, (mode, view) in views.items():
        S.send([mode, view])
        rows = []
        for label, on in (("FluidNinja water on", 1), ("off (the particle ripples)", 0), ("on again", 1)):
            S.send(["vl.Ninja.Water %d" % on])
            reads = []
            for k in range(4):
                a, b = (ford_b, ford_a) if k % 2 == 0 else (ford_a, ford_b)
                S.send(["vl.Order swordsmen %d %d run" % a])
                time.sleep(2.2)
                r = perf(settle=0.0, n=1)
                if r:
                    reads.append(r)
                if on and k == 1 and label == "FluidNinja water on":
                    shot("ninja_m4_%s_wade" % name)
                time.sleep(2.0)
            rows.append((label, [statistics.median(c) for c in zip(*reads)] if reads else None))
        S.send(["vl.Ninja", "vl.Water2Info"])
        time.sleep(0.4)
        table("milestone 4, %s view over the ford, twelve swordsmen wading (%s)" % (name, game_map), rows)
        for l in S.logged(r"ninja: \d+ container")[-1:]:
            print(l[l.find("water:"):])
    # ---- the great fall's mist
    S.send(["vl.HeroOrder mode on", "vl.View free -7000 -12800 2000 -3.8 -75.5 55", "vl.Ninja.Water 1"])
    time.sleep(10.0)
    shot("ninja_m4_fall")
    rows = []
    for label, on in (("the fall, fluid mist on", 1), ("off", 0)):
        S.send(["vl.Ninja.Water %d" % on])
        rows.append((label, perf(settle=7.0, n=3, gap=1.0)))
    table("milestone 4, at the great fall", rows)


BUILDING = re.compile(r"fx building: (.+?) \| team (-?\d+) \| mesh (\w+) \| at (-?\d+) (-?\d+) (-?\d+) \|")


def battle(game_map):
    """The battle validation: on the map's Test World the enemy's town burns, stones land in it every second and a
    half, and buildings fall, all together, in the overhead view and on foot, with FluidNinja on and off."""
    S.send(["vl.AIForce 1 off", "vl.Fog 0", "vl.DayNight time 0.5", "vl.FX list"])
    time.sleep(1.5)
    town = []
    for l in S.logged("fx building: "):
        m = BUILDING.search(l)
        if m and m.group(2) == "1" and m.group(1) not in ("Castle", "Gold Mine"):
            town.append((m.group(1), float(m.group(4)), float(m.group(5)), float(m.group(6))))
    town = list(dict.fromkeys(town))
    if len(town) < 8:
        print("the enemy has only %d buildings here: is this the Test World?" % len(town))
        return
    cx = statistics.median(b[1] for b in town)
    cy = statistics.median(b[2] for b in town)
    cz = statistics.median(b[3] for b in town)
    town.sort(key=lambda b: (b[1] - cx) ** 2 + (b[2] - cy) ** 2)
    near = town[0]
    print("the enemy's town: %d buildings round %.0f %.0f %.0f; the views look at its %s" % (len(town), cx, cy, cz, near[0]))
    views = dict(
        overhead=("vl.HeroOrder mode on", "vl.View free %.0f %.0f %.0f -44 136.7 40" % (cx + 5600, cy - 5300, cz + 7400)),
        onfoot=("vl.HeroOrder mode off", "vl.View free %.0f %.0f %.0f 4 136.7 75" % (near[1] + 1500, near[2] - 1400, near[3] + 190)),
    )
    stones = [(near[1] + 700, near[2] - 500), (near[1] - 300, near[2] - 900), (near[1] + 900, near[2] + 300)]
    S.send(["vl.FX health 0.25 enemy"])
    time.sleep(9.0)
    falls = [b for b in town[1:]]
    for name, (mode, view) in views.items():
        S.send([mode, view, "vl.Ninja.Enable 1", "vl.FX.Break.Grid 1"])
        time.sleep(7.0)
        rows = []
        for label, on in (("FluidNinja on", 1), ("off (sprites, sections)", 0), ("on again", 1)):
            S.send(["vl.Ninja.Enable %d" % on, "vl.FX.Break.Grid %d" % on])
            time.sleep(5.0)
            reads = []
            for k in range(4):
                S.send(["vl.FX stone %.0f %.0f %.0f" % (stones[k % 3][0], stones[k % 3][1], cz + 20)])
                r = perf(settle=1.0, n=1)
                if r:
                    reads.append(r)
            rows.append((label + ": burning town, a stone every 1.5 s", [statistics.median(c) for c in zip(*reads)] if reads else None))
            # ... and two buildings fall while it burns and the stones land
            if falls:
                b = falls.pop(0)
                S.send(["vl.FX stone %.0f %.0f %.0f" % (stones[0][0], stones[0][1], cz + 20), "vl.FX collapse 2 enemy %.0f %.0f" % (b[1], b[2])])
                if on and label == "FluidNinja on":
                    shot("ninja_battle_%s_%s" % (game_map, name), 1.6)
                time.sleep(9.0)
                S.send(["vl.FX"])
                time.sleep(0.5)
                m = None
                for l in S.logged("the last fall")[-1:]:
                    m = FALL.search(l)
                if m:
                    f = [float(x) for x in m.groups()]
                    print("   %s, %s: two buildings fell: %.1f ms a frame on average, the worst in the first 2.3 s %.1f ms, %d bodies" % (name, label, f[1], f[4], int(f[7])))
        S.send(["vl.Ninja", "vl.FX"])
        time.sleep(0.5)
        table("battle validation, %s view (%s)" % (name, game_map), rows)
        for l in S.logged(r"ninja: \d+ container")[-1:]:
            print(l[l.find("ninja:"):][:420])
        for l in S.logged(r"fx: \d+ building")[-1:]:
            print(l[l.find("fx:"):][:260])


class Peer:
    """One of the two games of a match on this PC (a host or a joining game), with its own inbox and log."""

    def __init__(self, who, last, x):
        import subprocess
        self.who = who
        self.inbox = os.path.join(S.SAVED, "VL_ninja_%s.txt" % who)
        self.log = os.path.join(S.SAVED, "Logs", "ninja_mp_%s.log" % who)
        for f in (self.inbox, self.log):
            if os.path.exists(f):
                os.remove(f)
        self.proc = subprocess.Popen([S.vl_env.editor_binary(), S.PROJECT, "-game", "-windowed", "-ResX=960", "-ResY=540", "-WinX=%d" % x, "-WinY=40", "-nosplash", "-unattended",
                                      "-nosound", "-FIXEDSEED", "-VLInbox=" + os.path.basename(self.inbox), "-abslog=" + self.log, last])

    def send(self, lines, timeout=60.0):
        with open(self.inbox + ".tmp", "w") as f:
            f.write(chr(10).join(lines) + chr(10))
        os.replace(self.inbox + ".tmp", self.inbox)
        end = time.time() + timeout
        while os.path.exists(self.inbox) and time.time() < end and self.proc.poll() is None:
            time.sleep(0.1)

    def logged(self, pattern):
        if not os.path.exists(self.log):
            return []
        with open(self.log, encoding="utf-8", errors="replace") as f:
            return [l.rstrip() for l in f if re.search(pattern, l)]

    def wait(self, pattern, seconds):
        end = time.time() + seconds
        while time.time() < end and self.proc.poll() is None:
            if self.logged(pattern):
                return True
            time.sleep(0.5)
        return False

    def stats(self):
        self.send(["vl.Ninja", "vl.FX"])
        time.sleep(0.6)
        out = {}
        for l in self.logged(r"ninja: \d+ container")[-1:]:
            for key, pat in (("fires started", r"(\d+) started, \d+ refused"), ("collapses shown", r"collapses (\d+) shown"), ("bursts", r"bursts (\d+) \("), ("debris dust", r"fragments' dust (\d+) shown")):
                m = re.search(pat, l)
                out[key] = int(m.group(1)) if m else -1
        for l in self.logged(r"ninja sim Dust")[-1:]:
            m = re.search(r"shown (\d+)", l)
            out["dust containers shown"] = int(m.group(1)) if m else -1
        for l in self.logged(r"fx: \d+ building")[-1:]:
            m = re.search(r"(\d+) fell in sections \((\d+) of them in grid fragments\)", l)
            out["fell in grid fragments"] = int(m.group(2)) if m else -1
        return out


def mp(game_map):
    """A host and a joining game on this PC. Everything is done to the HOST's match (its buildings' health, a
    catapult's stones, buildings destroyed); the joining game is only told where to look. Its own FluidNinja effects
    must come from what was replicated to it."""
    host = Peer("host", "-VLHost=" + game_map, 0)
    ok = host.wait("IpNetDriver listening on port", 300)
    client = Peer("client", "-VLJoin=127.0.0.1", 960)
    ok = ok and host.wait("LogSovereignRealms: match started on", 300) and client.wait("multiplayer: the match has started", 120)
    print("joined: %s" % ("yes" if ok else "NO"))
    try:
        for g in (host, client):
            g.wait("template level is in", 120)
            g.send(["vl.Fog 0", "vl.HeroOrder mode on", "vl.View free -19500 8500 6500 -40 136.7 40", "vl.Catapult.Log 1"])
        time.sleep(4.0)
        before = dict(host=host.stats(), client=client.stats())
        # the host's own town (team 0): its buildings burn, a catapult of the enemy's throws at it, three fall
        host.send(["vl.FX health 0.25 mine"])
        time.sleep(9.0)
        host.send(["vl.SpawnUnit Catapult 1"])
        time.sleep(3.0)
        for spot in ("-21300 14300", "-20800 15200", "-21800 13600", "-21300 14300"):
            host.send(["vl.Catapult fire " + spot])
            time.sleep(7.0)
        host.send(["vl.FX collapse 3 mine -24500 14500"])
        time.sleep(9.0)
        after = dict(host=host.stats(), client=client.stats())
        print("%-28s %10s %10s" % ("since the events began", "host", "joining"))
        for key in ("fires started", "dust containers shown", "bursts", "collapses shown", "fell in grid fragments", "debris dust"):
            print("%-28s %10d %10d" % (key, after["host"].get(key, -1) - before["host"].get(key, 0), after["client"].get(key, -1) - before["client"].get(key, 0)))
        for g in (host, client):
            bad = [l for l in g.logged(r"Error:|Ensure condition failed|Fatal error") if "HttpListener" not in l and "ModelContextProtocol" not in l and "LogTemp" not in l]
            print("%s log: %d error / ensure line(s)%s" % (g.who, len(bad), "".join(chr(10) + "   " + b[:220] for b in bad[:4])))
            for l in g.logged("stone lands|vl.Catapult:|vl.SpawnUnit")[-3:]:
                print("   %s: %s" % (g.who, l[l.find("LogSovereignRealms:") + 20:][:160]))
    finally:
        for g in (client, host):
            g.send(["quit"], 15)
            try:
                g.proc.wait(30)
            except Exception:
                g.proc.kill()


def main(argv):
    what = [a for a in argv if not a.startswith("--")] or ["m2"]
    game_map = argv[argv.index("--map") + 1] if "--map" in argv else "valley2"
    if "mp" in what:
        mp(game_map)
        return
    S.main(["start", game_map + ("test" if ("m3" in what or "battle" in what) else "")])
    if not wait_templates():
        print("the template level did not come in: is this a second-generation map?")
    try:
        if "m2" in what:
            m2(game_map)
        if "m3" in what:
            time.sleep(8.0)
            m3(game_map)
        if "m4" in what:
            m4(game_map)
        if "battle" in what:
            time.sleep(8.0)
            battle(game_map)
    finally:
        if "--keep" not in argv:
            S.main(["quit"])


if __name__ == "__main__":
    main(sys.argv[1:])
