#!/usr/bin/env python3
"""How fast a big group really marches (the owner's bug of 2026-11-29: "a lot of troops ordered across a large distance
move really slowly"). Starts its own game (the editor's binaries, -game, its own inbox and log, so it can run beside
PIE or another agent's test), opens realmv3, puts troops on the player's plaza and orders them down to the basin, and
samples every second:

    Tools/.venv/Scripts/python Tools/move_probe.py [N ...] [--run] [--to X Y] [--mp] [--keep]

  N        group sizes to try, one fresh match each (default: 5 150). The group is half swordsmen, half archers, with
           the match's own starting troops (King David and the Builder are left out of the numbers)
  --run    the order at a run (as a double right click)
  --to X Y where they are sent (default: the basin, 0 0)
  --mp     multiplayer instead (one size only): a host and a joining game on this PC (-VLHost / -VLJoin, as
           Tools/windows/mp_test.ps1); the joining player's troops are put on its plaza (by the host) and ordered by
           the joining game; both games are measured, and how far apart they hold each unit

For each group it prints: the length of the way, the median ground speed of those walking against their own pace
(walk / run), the pace the march gave them, how long the first and the last took to arrive against the time the way
takes at their pace, and the frame (vl.Perf: whole frame and game thread; vl.Opt.Timing). A measure, not a check:
exit code 0 unless a game failed.
"""
import math
import os
import re
import statistics
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import vl_env  # noqa: E402
ENGINE = vl_env.engine_root()      # $UE_ROOT, else the install of the .uproject's EngineAssociation (Tools/vl_env.py)
EXE = os.path.join(ENGINE, "Engine", "Binaries", "Win64", "UnrealEditor.exe")
# (VL_PROBE_PROJECT: another copy of the project, e.g. one built from a clean commit while this checkout is mid-edit)
PROJECT = os.environ.get("VL_PROBE_PROJECT", os.path.join(ROOT, "SovereignRealms.uproject"))
SAVED = os.path.join(os.path.dirname(PROJECT), "Saved")
# realmv3: in front of each castle (plaza1, the south-east plateau, is the player's; the joining player's is plaza)
PLAZA = {0: (13000.0, 12300.0), 1: (-13000.0, -12300.0)}

ORDERS = re.compile(r"orders (.+?)\s+team (\d) at\s+(-?\d+)\s+(-?\d+)\s+(.*?)  speed (\d+) \(walk (\d+) run (\d+) pace (\d+)\)")
PERF = re.compile(r"perf: ([\d.]+) fps, ([\d.]+) ms \| game ([\d.]+) ms, draw ([\d.]+) ms, gpu ([\d.]+) ms")
MARCH = re.compile(r"move: (\w+), (\d+) of (\d+) march in formation")


class Game:
    def __init__(self, name, extra, x=40):
        self.inbox = os.path.join(SAVED, "VLProbe_%s.txt" % name)
        self.log = os.path.join(SAVED, "Logs", "move_probe_%s.log" % name)
        self.name = name
        os.makedirs(os.path.dirname(self.log), exist_ok=True)
        for p in (self.inbox, self.log):
            if os.path.exists(p):
                os.remove(p)
        self.proc = subprocess.Popen([EXE, PROJECT, "-game", "-windowed", "-ResX=960", "-ResY=540", "-WinX=%d" % x, "-WinY=40", "-nosplash", "-unattended",
                                      "-nosound", "-VLInbox=" + os.path.basename(self.inbox), "-abslog=" + self.log] + extra)

    def size(self):
        try:
            return os.path.getsize(self.log)
        except OSError:
            return 0

    def text(self, since=0):
        try:
            with open(self.log, encoding="utf-8", errors="replace") as f:
                f.seek(since)
                return f.read()
        except OSError:
            return ""

    def send(self, cmds, timeout=30.0):
        tmp = self.inbox + ".tmp"
        with open(tmp, "w") as f:
            f.write("\n".join(cmds) + "\n")
        os.replace(tmp, self.inbox)
        end = time.time() + timeout
        while os.path.exists(self.inbox) and time.time() < end:
            if self.proc.poll() is not None:
                raise RuntimeError("the %s game exited (%s)" % (self.name, self.log))
            time.sleep(0.05)
        if os.path.exists(self.inbox):
            raise RuntimeError("the %s game did not take its commands" % self.name)

    def wait(self, pattern, seconds, since=0):
        end = time.time() + seconds
        while time.time() < end:
            if self.proc.poll() is not None:
                raise RuntimeError("the %s game exited while waiting for %s" % (self.name, pattern))
            if re.search(pattern, self.text(since)):
                return
            time.sleep(0.5)
        raise RuntimeError("%s did not appear in %s" % (pattern, self.log))

    def ask(self, cmds, pattern, wait=0.3):
        since = self.size()
        self.send(cmds)
        time.sleep(wait)
        return re.search(pattern, self.text(since))

    def sample(self, team):
        since = self.size()
        self.send(["vl.Orders", "vl.Perf"])
        time.sleep(0.25)
        text = self.text(since)
        units = {}
        for m in ORDERS.finditer(text):
            name, t, x, y, what, speed, walk, run, pace = m.groups()
            if int(t) != team or "King" in name or "Builder" in name:
                continue
            units[name] = dict(x=float(x), y=float(y), walking="[walking]" in what, speed=float(speed), walk=float(walk), run=float(run), pace=float(pace))
        perf = PERF.search(text)
        return units, (tuple(float(v) for v in perf.groups()) if perf else None)

    def stop(self):
        if self.proc.poll() is None:
            self.proc.terminate()


def spawn_cmds(n, team):
    # rows of five, in blocks of 20 side by side on the plaza (half swordsmen, half archers)
    cmds, left, block = [], n, 0
    sx = 1.0 if team == 0 else -1.0
    while left > 0:
        c = min(20, left)
        kind = "Swordsman" if block % 2 == 0 else "Archer"
        bx = PLAZA[team][0] + sx * (-1300.0 + (block % 4) * 700.0)
        by = PLAZA[team][1] - sx * (block // 4) * 600.0
        cmds.append("vl.SpawnTeam %s %d %.0f %.0f %d" % (kind, team, bx, by, c))
        left -= c
        block += 1
    return cmds


def measure(games, team, run, to, orderer, march_game):
    """Order the selection of `orderer` there, sample every game in `games` each second until all have arrived (by the
    first game's [walking]; a joining game's copies carry no order), and print the numbers."""
    since = march_game.size()
    orderer.send(["vl.Mode overview", "vl.SelectUnits troops", "vl.Order selection %.0f %.0f%s" % (to[0], to[1], " run" if run else "")])
    for g in games:
        g.send(["vl.Opt.Timing"])
    t0 = time.time()
    time.sleep(0.4)
    march = MARCH.search(march_game.text(since))
    series = {g.name: [] for g in games}
    arrived = {}
    while time.time() - t0 < 300:
        t = time.time() - t0
        for g in games:
            series[g.name].append((time.time() - t0,) + g.sample(team))
        units = series[games[0].name][-1][1]
        for k, v in units.items():
            if not v["walking"] and k not in arrived:
                arrived[k] = t
        if units and len(arrived) >= len(units):
            break
        time.sleep(max(0.0, 1.0 - (time.time() - t0 - t)))
    timing = {g.name: g.ask(["vl.Opt.Timing"], r"OptTiming over .*") for g in games}
    first = series[games[0].name]
    start = first[0][1]
    cx = statistics.mean(p["x"] for p in start.values())
    cy = statistics.mean(p["y"] for p in start.values())
    m = games[0].ask(["vl.Path %.0f %.0f %.0f %.0f" % (cx, cy, to[0], to[1])], r"path: found, \d+ corners, ([\d.]+) m", 0.6)
    way = float(m.group(1)) * 100.0 if m else math.hypot(cx - to[0], cy - to[1])
    any_unit = next(iter(start.values()))
    own = any_unit["run"] if run else any_unit["walk"]
    ideal = way / own
    times = sorted(arrived.values())
    print("---- %d troops, %s, %s" % (len(start), "run" if run else "walk", march.group(0) if march else "no formation march"))
    print("  way %.0f m; at their own pace (%.0f cm/s) %.1f s" % (way / 100.0, own, ideal))
    if times:
        print("  arrived: first %.1f s, half %.1f s, last %.1f s (%d of %d)  -> last / ideal = %.2fx" % (
            times[0], times[len(times) // 2], times[-1], len(times), len(start), times[-1] / ideal))
    for g in games:
        s = series[g.name]
        speeds, ratios = [], []
        for (ta, ua, _), (tb, ub, _) in zip(s, s[1:]):
            for k, a in ua.items():
                b = ub.get(k)
                walking = k not in arrived or arrived[k] > tb
                if not b or not walking:
                    continue
                v = math.hypot(b["x"] - a["x"], b["y"] - a["y"]) / max(tb - ta, 1e-3)
                speeds.append(v)
                ratios.append(v / own)
        perfs = [p for _, _, p in s if p]
        print("  [%s]" % g.name)
        if len(speeds) > 10:
            q = statistics.quantiles(ratios, n=10)
            print("    ground speed while on the way: median %.0f cm/s = %.0f%% of their pace (10th %.0f%%, 90th %.0f%%)" % (
                statistics.median(speeds), 100 * statistics.median(ratios), 100 * q[0], 100 * q[-1]))
        if perfs:
            print("    frame: median %.1f ms (game %.1f ms), worst sample %.1f ms (game %.1f ms), fps median %.0f" % (
                statistics.median(p[1] for p in perfs), statistics.median(p[2] for p in perfs), max(p[1] for p in perfs), max(p[2] for p in perfs),
                statistics.median(p[0] for p in perfs)))
        if timing[g.name]:
            print("    " + timing[g.name].group(0)[:420])
    if len(games) > 1:
        # how far apart the two games hold each unit, sample by sample
        gaps = []
        for (ta, ua, _), (tb, ub, _) in zip(series[games[0].name], series[games[1].name]):
            for k, a in ua.items():
                if k in ub:
                    gaps.append(math.hypot(ub[k]["x"] - a["x"], ub[k]["y"] - a["y"]))
        if gaps:
            q = statistics.quantiles(gaps, n=10)
            print("  the two games apart (same sample, ~0.3 s between the asks): median %.0f cm, 90th %.0f cm, worst %.0f cm" % (statistics.median(gaps), q[-1], max(gaps)))
    # the march's pace over time (are the leaders held back?)
    for t, u, _ in first[:: max(1, len(first) // 8)]:
        w = [v for v in u.values() if v["walking"]]
        if w:
            capped = sum(1 for v in w if 0 < v["pace"] < (v["run"] if run else v["walk"]) - 1)
            hurried = sum(1 for v in w if v["pace"] > (v["run"] if run else v["walk"]) + 1)
            print("    t=%5.1f walking %3d  speed median %4.0f  slowed by the march %3d  hurried %3d" % (t, len(w), statistics.median(v["speed"] for v in w), capped, hurried))
    sys.stdout.flush()


def single(sizes, run, to, keep):
    game = Game("sp", [])
    try:
        game.wait(r"LogSovereignRealms", 240)
        time.sleep(4.0)
        game.send(["vl.Opt.IdleThrottle 0", "vl.Map realmv3"], 120)
        for k, n in enumerate(sizes):
            since = game.size()
            if k > 0:
                game.send(["vl.Restart"])
            game.wait(r"match started on", 240, since)
            time.sleep(3.0)
            game.send(spawn_cmds(n, 0))
            time.sleep(2.5)
            measure([game], 0, run, to, game, game)
    finally:
        if not keep:
            game.stop()


def multi(n, run, to, keep):
    host = Game("host", ["-VLHost=realmv3"], 0)
    client = None
    try:
        host.wait(r"IpNetDriver listening on port", 240)
        client = Game("client", ["-VLJoin=127.0.0.1"], 960)
        host.wait(r"LogSovereignRealms: match started on", 240)
        client.wait(r"multiplayer: the match has started", 120)
        time.sleep(4.0)
        host.send(spawn_cmds(n, 1))
        time.sleep(3.0)
        measure([host, client], 1, run, to, client, host)
    finally:
        if not keep:
            for g in (client, host):
                if g:
                    g.stop()


def main(argv):
    sizes, run, keep, mp, to = [], False, False, False, (0.0, 0.0)
    i = 0
    while i < len(argv):
        a = argv[i]
        if a == "--run":
            run = True
        elif a == "--keep":
            keep = True
        elif a == "--mp":
            mp = True
        elif a == "--to":
            to = (float(argv[i + 1]), float(argv[i + 2]))
            i += 2
        else:
            sizes.append(int(a))
        i += 1
    if mp:
        multi(sizes[0] if sizes else 150, run, to, keep)
    else:
        single(sizes or [5, 150], run, to, keep)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
