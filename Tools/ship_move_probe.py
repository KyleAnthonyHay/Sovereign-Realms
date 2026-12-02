#!/usr/bin/env python3
"""How well do the troop ships sail? A measure of their movement on every map with ships (the owner, 2026-11-30: "fix
the boat movement logic"). Starts its own standalone game (as Tools/ship_maps_probe.py: the editor's binaries, -game,
its own inbox and log; VL_PROBE_PROJECT picks the checkout), turns on the ships' own record (vl.Ship.Log 2: a line for
each order a ship carries out) and on each map gives the ships these orders (console, vl.Ship #n ...):

  open     from its berth to deep water 150-300 m off (casting off, a long straight run)
  around   on to deep water whose straight line crosses land (round an island or a headland)
  shore    on to open water hard by a shore (not deep: the hull's ends near the land)
  dock     back to its home berth's land (it sails there and docks)
  patrol   between its berth and the 'open' point for 75 s, then home to dock again
  cross    (two ships) each to the other's harbour mouth at once: they meet head on
  meet     (two ships) both to one point at once
  ferry    (two ships, the enemy's left idle away from home) the enemy commander's ferry brings it home

    Tools/.venv/Scripts/python Tools/ship_move_probe.py [map key ...] [--tag NAME] [--targets FILE]

  --tag NAME      the results go to Saved/ship_move_NAME.json (default: run)
  --targets FILE  the points to sail to, from an earlier run's json (so a run after a change sails the same courses)
Prints one line per order and a table per map: arrived, seconds, the best way's length (A* over the chart's open water
from this script), seconds over that length at cruising speed, time stuck (not moving, not turning), time turning
where it lies, time with the hull over ground (HullAground), time overlapping another ship, the shore holding it.
"""
import heapq
import json
import math
import os
import re
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import vl_env  # noqa: E402
ENGINE = vl_env.engine_root()      # $UE_ROOT, else the install of the .uproject's EngineAssociation (Tools/vl_env.py)
EXE = os.environ.get("VL_PROBE_EXE", os.path.join(ENGINE, "Engine", "Binaries", "Win64", "UnrealEditor.exe"))
PROJECT = os.environ.get("VL_PROBE_PROJECT", os.path.join(ROOT, "SovereignRealms.uproject"))
SAVED = os.path.join(os.path.dirname(PROJECT), "Saved")
CELL = 250.0
CRUISE = 900.0
MAPS = ["realm", "realmv2", "realmv3", "stonebridge", "sunderedisles", "highlands"]

SHIP = re.compile(r"ship #(\d+) (\S+) team (\d) at V\(X=([-\d.]+), Y=([-\d.]+), Z=([-\d.]+)\) yaw ([-\d.]+): (.*?); aboard (\d+) of (\d+), coming (\d+), landed (\d) at V\((?:X=([-\d.]+), Y=([-\d.]+), Z=([-\d.]+)|0)\)")
END = re.compile(r"shiplog: end (\S+) what=(\S+) how=(\S+) t=([\d.]+) straight=(\d+) travel=(\d+) stuck=([\d.]+) pivot=([\d.]+) aground_t=([\d.]+) aground_max=(\d+) overlap_t=([\d.]+) min_gap=(\d+) turned=(\d+) holds=(\d+) goal_err=(\d+) landed=(\d) at=([-\d]+),([-\d]+)")
CHART = re.compile(r"ship chart \|(.*)\|")


class Game:
    def __init__(self, name):
        self.inbox = os.path.join(SAVED, "VLProbe_shipmove_%s.txt" % name)
        self.log = os.path.join(SAVED, "Logs", "ship_move_%s.log" % name)
        self.name = name
        os.makedirs(os.path.dirname(self.log), exist_ok=True)
        for p in (self.inbox, self.log):
            if os.path.exists(p):
                os.remove(p)
        self.proc = subprocess.Popen([EXE, PROJECT, "-game", "-windowed", "-ResX=1280", "-ResY=720", "-WinX=40", "-WinY=40", "-nosplash", "-unattended",
                                      "-nosound", "-VLInbox=" + os.path.basename(self.inbox), "-abslog=" + self.log])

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

    def send(self, cmds, timeout=60.0):
        tmp = self.inbox + ".tmp"
        with open(tmp, "w") as f:
            f.write("\n".join(cmds if isinstance(cmds, list) else [cmds]) + "\n")
        os.replace(tmp, self.inbox)
        end = time.time() + timeout
        while os.path.exists(self.inbox) and time.time() < end:
            if self.proc.poll() is not None:
                raise RuntimeError("the game exited (%s)" % self.log)
            time.sleep(0.05)

    def wait(self, pattern, seconds, since=0):
        end = time.time() + seconds
        while time.time() < end:
            if self.proc.poll() is not None:
                raise RuntimeError("the game exited while waiting for %s" % pattern)
            m = re.search(pattern, self.text(since))
            if m:
                return m
            time.sleep(0.3)
        return None

    def ask(self, cmds, wait=0.5):
        since = self.size()
        self.send(cmds)
        time.sleep(wait)
        return self.text(since)

    def ships(self):
        out = []
        for m in SHIP.finditer(self.ask("vl.Ship state")):
            g = m.groups()
            out.append(dict(i=int(g[0]), name=g[1], team=int(g[2]), x=float(g[3]), y=float(g[4]), yaw=float(g[6]), state=g[7],
                            landed=g[11] == "1", land=(float(g[12] or 0), float(g[13] or 0))))
        return out

    def stop(self):
        if self.proc.poll() is None:
            self.proc.terminate()


# ---------------------------------------------------------------------------------------------------- the chart
class Chart:
    """vl.Ship chart R round a ship: rows from +X down, columns from -Y; ' ' deep, 'o' open, '.' water, '#' land."""

    def __init__(self, text, mid):
        rows = CHART.findall(text)
        self.r = (len(rows) - 1) // 2
        self.rows = rows
        self.mid = mid
        self.n = len(rows)

    def at(self, a, b):
        return self.rows[a][b] if 0 <= a < self.n and 0 <= b < self.n else "#"

    def open(self, a, b):
        return self.at(a, b) in " oS"

    def world(self, a, b):
        return (self.mid[0] + (self.r - a) * CELL, self.mid[1] + (b - self.r) * CELL)

    def cell(self, x, y):
        return (int(round(self.r - (x - self.mid[0]) / CELL)), int(round((y - self.mid[1]) / CELL + self.r)))

    def nearest_open(self, x, y, deep=False):
        a0, b0 = self.cell(x, y)
        for rad in range(0, 40):
            best = None
            for a in range(a0 - rad, a0 + rad + 1):
                for b in range(b0 - rad, b0 + rad + 1):
                    if max(abs(a - a0), abs(b - b0)) == rad and (self.at(a, b) == " " if deep else self.open(a, b)):
                        d = (a - a0) ** 2 + (b - b0) ** 2
                        if best is None or d < best[0]:
                            best = (d, a, b)
            if best:
                return best[1], best[2]
        return None

    def dijkstra(self, start):
        dist = {start: 0.0}
        pq = [(0.0, start)]
        while pq:
            d, (a, b) = heapq.heappop(pq)
            if d > dist.get((a, b), 1e18):
                continue
            for da in (-1, 0, 1):
                for db in (-1, 0, 1):
                    if (da or db) and self.open(a + da, b + db) and (not (da and db) or (self.open(a + da, b) and self.open(a, b + db))):
                        nd = d + (1.4142 if da and db else 1.0) * CELL
                        if nd < dist.get((a + da, b + db), 1e18):
                            dist[(a + da, b + db)] = nd
                            heapq.heappush(pq, (nd, (a + da, b + db)))
        return dist

    def line_clear(self, p, q):
        (a0, b0), (a1, b1) = p, q
        n = int(max(abs(a1 - a0), abs(b1 - b0)) * 2) + 1
        for i in range(n + 1):
            a = a0 + (a1 - a0) * i / n
            b = b0 + (b1 - b0) * i / n
            if not self.open(int(round(a)), int(round(b))):
                return False
        return True


def route_len(chart, frm, to):
    s = chart.nearest_open(*frm)
    g = chart.nearest_open(*to)
    if not s or not g:
        return None
    return chart.dijkstra(s).get(g)


def pick_targets(chart, home):
    """open, around, shore: points of the world (see the module's comment)."""
    s = chart.nearest_open(*home)
    out = {}
    dist = chart.dijkstra(s)
    sx, sy = chart.world(*s)

    def straight(c, frm):
        x, y = chart.world(*c)
        return math.hypot(x - frm[0], y - frm[1])

    cands = [(c, d) for c, d in dist.items() if chart.at(*c) == " " and 15000 <= straight(c, (sx, sy)) <= 30000 and d < 1.15 * straight(c, (sx, sy))]
    if not cands:
        cands = [(c, d) for c, d in dist.items() if chart.at(*c) == " "]
    a = max(cands, key=lambda cd: min(straight(cd[0], (sx, sy)), 30000))[0]
    out["open"] = chart.world(*a)
    da = chart.dijkstra(a)
    ax, ay = chart.world(*a)
    cands = [(c, d) for c, d in da.items() if chart.at(*c) == " " and 10000 <= straight(c, (ax, ay)) <= 35000 and d < 60000 and not chart.line_clear(a, c)]
    if cands:
        b = max(cands, key=lambda cd: cd[1] - straight(cd[0], (ax, ay)))[0]
    else:
        b = max(((c, d) for c, d in da.items() if chart.at(*c) == " " and d < 50000), key=lambda cd: cd[1])[0]
    out["around"] = chart.world(*b)
    db = chart.dijkstra(b)
    cands = [(c, d) for c, d in db.items() if chart.at(*c) == "o" and 10000 <= d <= 30000]
    if cands:
        c = min(cands, key=lambda cd: abs(cd[1] - 20000))[0]
        out["shore"] = chart.world(*c)
    return out


# ---------------------------------------------------------------------------------------------------- the orders
def order(g, idx, cmd, name, timeout, wait_end=True):
    since = g.size()
    g.send("vl.Ship #%d %s" % (idx, cmd))
    if not wait_end:
        return since
    m = g.wait(r"shiplog: end %s what=\S+ how=done[^\n]*" % re.escape(name), timeout, since)
    return parse_end(m.group(0)) if m else None


def parse_end(line):
    m = END.search(line)
    if not m:
        return None
    g = m.groups()
    keys = ["name", "what", "how", "t", "straight", "travel", "stuck", "pivot", "aground_t", "aground_max", "overlap_t", "min_gap", "turned", "holds", "goal_err", "landed", "x", "y"]
    out = {}
    for k, v in zip(keys, g):
        out[k] = v if k in ("name", "what", "how") else float(v)
    return out


def leg(g, chart, s, kind, cmd, goal, results, timeout=None, dock=False):
    best = route_len(chart, (s["x"], s["y"]), goal) if chart else None
    straight = math.hypot(goal[0] - s["x"], goal[1] - s["y"])
    if timeout is None:
        timeout = max(60.0, (best or straight) / CRUISE * 2.5 + 30.0)
    t0 = time.time()
    r = order(g, s["i"], cmd, s["name"], timeout)
    row = dict(map=g.map, ship=s["name"], team=s["team"], kind=kind, goal=goal, best=best, straight=straight)
    if r is None:
        g.send("vl.Ship #%d stop" % s["i"])
        time.sleep(0.6)
        cur = next((c for c in g.ships() if c["name"] == s["name"]), None)
        row.update(arrived=False, note="TIMEOUT %.0f s" % (time.time() - t0), at=(cur["x"], cur["y"]) if cur else None)
        m = None
        for m in END.finditer(g.text(0)):
            pass
        if m and m.group(1) == s["name"]:
            row.update({k: v for k, v in parse_end(m.group(0)).items() if k not in ("name",)})
    else:
        err = r["goal_err"]
        arrived = (r["landed"] > 0) if dock else (math.hypot(r["x"] - goal[0], r["y"] - goal[1]) < 1500.0)
        row.update(r)
        row["arrived"] = arrived
        row["pace"] = r["t"] / ((best or straight) / CRUISE) if (best or straight) > 0 else 0.0
    results.append(row)
    print("   %-8s %-22s %s" % (kind, s["name"], summary(row)))
    sys.stdout.flush()
    return row


def summary(r):
    if "t" not in r:
        return "NO RECORD %s" % r.get("note", "")
    return "%s t=%.1fs best=%.0fm pace=%.2f stuck=%.1f pivot=%.1f aground=%.1fs(max %d) overlap=%.1fs gap=%.0f holds=%d err=%.0f landed=%d %s" % (
        "ok  " if r.get("arrived") else "MISS", r["t"], (r.get("best") or 0) / 100, r.get("pace", 0), r["stuck"], r["pivot"], r["aground_t"], r["aground_max"], r["overlap_t"],
        min(r["min_gap"], 99999), r["holds"], r["goal_err"], r["landed"], r.get("note", ""))


def run_map(g, key, targets, results, pairs_only=False):
    since = g.size()
    g.send("vl.Map %s" % key, 120)
    if not g.wait(r"match started on", 240, since):
        print("== %s: no match" % key)
        return
    time.sleep(5.0)
    g.map = key
    g.send(["vl.Ship.Log 2"])
    ships = g.ships()
    print("== %s: %d ship(s): %s" % (key, len(ships), [(s["name"], s["team"], s["landed"]) for s in ships]))
    if not ships:
        return
    homes = {s["name"]: s for s in ships}
    mine = [s for s in ships if s["team"] == 0]
    charts = {}
    for s in ships:
        charts[s["name"]] = Chart(g.ask("vl.Ship #%d chart 170" % s["i"], 2.0), (s["x"], s["y"]))
    tkey = targets.setdefault(key, {})
    for s0 in ([] if pairs_only else mine):
        chart = charts[s0["name"]]
        if s0["name"] not in tkey:
            tkey[s0["name"]] = pick_targets(chart, (s0["x"], s0["y"]))
        t = tkey[s0["name"]]
        print("   targets %s" % {k: (round(v[0]), round(v[1])) for k, v in t.items()})
        for kind in ("open", "around", "shore"):
            if kind not in t:
                continue
            s = next(c for c in g.ships() if c["name"] == s0["name"])
            leg(g, chart, s, kind, "sail %.0f %.0f" % tuple(t[kind]), tuple(t[kind]), results)
        if s0["landed"]:
            s = next(c for c in g.ships() if c["name"] == s0["name"])
            leg(g, chart, s, "dock", "sail %.0f %.0f" % s0["land"], s0["land"], results, dock=True)
            # a patrol between its berth and the 'open' point for 75 s
            s = next(c for c in g.ships() if c["name"] == s0["name"])
            since = g.size()
            g.send("vl.Ship #%d patrol %.0f %.0f" % ((s["i"],) + tuple(t["open"])))
            time.sleep(75.0)
            s = next(c for c in g.ships() if c["name"] == s0["name"])
            r = leg(g, chart, s, "dock2", "sail %.0f %.0f" % s0["land"], s0["land"], results, dock=True)
            pm = None
            for m in END.finditer(g.text(since)):
                if m.group(1) == s0["name"] and m.group(2) == "patrol":
                    pm = parse_end(m.group(0))
            if pm:
                laps = g.text(since).count("ship: %s on patrol: on to point" % s0["name"])
                row = dict(map=key, ship=s0["name"], team=0, kind="patrol", best=None)
                row.update({k: v for k, v in pm.items() if k != "name"})
                row.update(arrived=laps >= 2, note="%d turn(s) at a point" % laps)
                results.append(row)
                print("   %-8s %-22s %s" % ("patrol", s0["name"], summary(row)))
    # two ships: head on, to one point, the enemy's ferry home
    if len(ships) >= 2 and mine:
        run_pairs(g, key, ships, homes[mine[0]["name"]], tkey, results)


def deep_room(chart):
    """Cells to the nearest cell that is not deep, for every deep cell (a breadth-first count)."""
    room = {}
    q = []
    for a in range(chart.n):
        for b in range(chart.n):
            if chart.at(a, b) != " ":
                room[(a, b)] = 0
                q.append((a, b))
    i = 0
    while i < len(q):
        a, b = q[i]
        i += 1
        for da, db in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            n = (a + da, b + db)
            if 0 <= n[0] < chart.n and 0 <= n[1] < chart.n and n not in room:
                room[n] = room[(a, b)] + 1
                q.append(n)
    return room


def run_pairs(g, key, ships, a, tkey, results):
    b = next(s for s in ships if s["name"] != a["name"])
    chart = None
    if "pair" not in tkey:
        # (the chart round the first wide enough to hold the second)
        r = int(max(abs(a["x"] - b["x"]), abs(a["y"] - b["y"])) / CELL) + 60
        chart = Chart(g.ask("vl.Ship #%d chart %d" % (a["i"], max(r, 170)), 3.0), (a["x"], a["y"]))
        sa, sb = chart.nearest_open(a["x"], a["y"], True), chart.nearest_open(b["x"], b["y"], True)
        dist = chart.dijkstra(sb) if sb else {}
        # each to the deep water 40 m off the other's berth (along the way between them), and a point of open water
        # about half way (the roomiest of its middle third)
        path = []
        if sa and sa in dist:
            c = sa
            while c != sb:
                path.append(c)
                c = min(((c[0] + da, c[1] + db) for da in (-1, 0, 1) for db in (-1, 0, 1) if (da or db) and (c[0] + da, c[1] + db) in dist), key=lambda n: dist[n])
            path.append(sb)
        if len(path) > 40:
            room = deep_room(chart)
            third = path[len(path) // 3: 2 * len(path) // 3]
            mid = max(third, key=lambda c: room.get(c, 0))
            tkey["pair"] = dict(a_to=chart.world(*path[-16]), b_to=chart.world(*path[15]), mid=chart.world(*mid))
        else:
            tkey["pair"] = None
            print("   (no way between the two ships' berths on the chart: no two-ship orders)")
    pair = tkey.get("pair")
    if not pair:
        return
    if chart is None:
        r = int(max(abs(a["x"] - b["x"]), abs(a["y"] - b["y"])) / CELL) + 60
        chart = Chart(g.ask("vl.Ship #%d chart %d" % (a["i"], max(r, 170)), 3.0), (a["x"], a["y"]))
    for kind, ta, tb in (("cross", pair["a_to"], pair["b_to"]), ("meet", pair["mid"], pair["mid"])):
        sa = next(c for c in g.ships() if c["name"] == a["name"])
        sb = next(c for c in g.ships() if c["name"] == b["name"])
        since = g.size()
        g.send(["vl.Ship #%d sail %.0f %.0f" % ((sa["i"],) + tuple(ta)), "vl.Ship #%d sail %.0f %.0f" % ((sb["i"],) + tuple(tb))])
        ends = {}
        end = time.time() + 150
        while time.time() < end and len(ends) < 2:
            for m in END.finditer(g.text(since)):
                if m.group(3) == "done":
                    ends[m.group(1)] = parse_end(m.group(0))
            time.sleep(0.5)
        for s, goal in ((sa, ta), (sb, tb)):
            r = ends.get(s["name"])
            row = dict(map=key, ship=s["name"], team=s["team"], kind=kind, goal=goal, best=route_len(chart, (s["x"], s["y"]), goal), straight=math.hypot(goal[0] - s["x"], goal[1] - s["y"]))
            if r:
                row.update({k: v for k, v in r.items() if k != "name"})
            else:
                row.update(arrived=False, note="TIMEOUT")
            judge([row])
            results.append(row)
            print("   %-8s %-22s %s" % (kind, s["name"], summary(row)))
    # the enemy's ship, left where it met the other, is brought home by its commander's ferry (maps of several lands)
    if b["team"] == 1 and b["landed"]:
        t0 = time.time()
        home = False
        while time.time() - t0 < 150:
            cur = next((c for c in g.ships() if c["name"] == b["name"]), None)
            if cur and cur["landed"] and math.hypot(cur["x"] - b["x"], cur["y"] - b["y"]) < 4000:
                home = True
                break
            time.sleep(2.0)
        row = dict(map=key, ship=b["name"], team=1, kind="ferry", arrived=home, best=None, straight=0, note="home and docked in %.0f s" % (time.time() - t0) if home else "not home in 150 s")
        results.append(row)
        print("   %-8s %-22s %s" % ("ferry", b["name"], row["note"]))
    sa = next(c for c in g.ships() if c["name"] == a["name"])
    leg(g, chart, sa, "dock3", "sail %.0f %.0f" % a["land"], a["land"], results, dock=True)


SAMPLE = re.compile(r"shiplog: s (\S+) t=([\d.]+) at=([-\d]+),([-\d]+) yaw=([-\d]+) v=(\d+)")


def add_crawl(results, log):
    """Seconds each order spent crawling (under 1 m/s between two of the half-second samples, docking aside): the
    ships' record counts only standing still as stuck, and a ship working itself off a shore at a few cm a second is
    no better."""
    trips = []
    last = {}
    acc = {}
    with open(log, encoding="utf-8", errors="replace") as f:
        for line in f:
            m = SAMPLE.search(line)
            if m:
                name, t, x, y = m.group(1), float(m.group(2)), float(m.group(3)), float(m.group(4))
                prev = last.get(name)
                if prev and t > prev[0] and t - prev[0] < 1.5:
                    if math.hypot(x - prev[1], y - prev[2]) < 100.0 * (t - prev[0]):
                        acc[name] = acc.get(name, 0.0) + (t - prev[0])
                last[name] = (t, x, y)
                continue
            m = END.search(line)
            if m:
                e = parse_end(m.group(0))
                trips.append((e["name"], e["t"], e["travel"], acc.get(e["name"], 0.0)))
                acc[e["name"]] = 0.0
                last.pop(e["name"], None)
    for r in results:
        if "t" in r:
            for name, t, travel, crawl in trips:
                if name == r["ship"] and abs(t - r["t"]) < 0.05 and abs(travel - r["travel"]) < 1.5:
                    r["crawl"] = crawl
                    break


ARRIVE = 2600.0     # cm: a sail order's end within this of the point (a ship stops on water with room for its hull: up to 25 m off a point by the shore)


def judge(results):
    """arrived: docked (dock orders), else stopped within ARRIVE of the point or docked by it; pace: seconds over the
    best way's length at cruising speed."""
    for r in results:
        if "t" not in r or r["kind"] in ("patrol", "ferry"):
            continue
        if r["kind"].startswith("dock"):
            r["arrived"] = r["landed"] > 0
        else:
            r["arrived"] = r["landed"] > 0 or math.hypot(r["x"] - r["goal"][0], r["y"] - r["goal"][1]) < ARRIVE
        base = r.get("best") or r.get("straight") or 0
        r["pace"] = r["t"] / (base / CRUISE) if base > 0 else 0.0


def table(results):
    print("\n| map | ship | order | arrived | s | best m | pace | crawl s | stuck s | pivot s | aground s (max pts) | overlap s (gap m) | holds | note |")
    print("|---|---|---|---|---|---|---|---|---|---|---|---|---|---|")
    for r in results:
        if "t" in r:
            print("| %s | %s | %s | %s | %.1f | %.0f | %.2f | %.1f | %.1f | %.1f | %.1f (%d) | %.1f (%.1f) | %d | %s |" % (r["map"], r["ship"][12:], r["kind"], "yes" if r.get("arrived") else "NO", r["t"], (r.get("best") or 0) / 100,
                  r.get("pace", 0), r.get("crawl", 0), r["stuck"], r["pivot"], r["aground_t"], r["aground_max"], r["overlap_t"], min(r["min_gap"], 1e5) / 100, r["holds"], r.get("note", "")))
        else:
            print("| %s | %s | %s | %s | | | | | | | | | | %s |" % (r["map"], r["ship"][12:], r["kind"], "yes" if r.get("arrived") else "NO", r.get("note", "")))


def totals(results):
    """Per map: orders, arrived, the seconds, the best ways' seconds at cruise, crawl, stuck, aground, overlap, holds."""
    out = {}
    for r in results:
        m = out.setdefault(r["map"], dict(n=0, ok=0, t=0.0, ideal=0.0, crawl=0.0, stuck=0.0, aground=0.0, overlap=0.0, holds=0))
        m["n"] += 1
        m["ok"] += 1 if r.get("arrived") else 0
        if "t" in r and r["kind"] not in ("patrol", "ferry"):
            m["t"] += r["t"]
            m["ideal"] += (r.get("best") or r.get("straight") or 0) / CRUISE
        if "t" in r:
            m["crawl"] += r.get("crawl", 0)
            m["stuck"] += r["stuck"] + r["pivot"]
            m["aground"] += r["aground_t"]
            m["overlap"] += r["overlap_t"]
            m["holds"] += r["holds"]
    return out


def compare(fa, fb):
    ra, rb = (json.load(open(f))["results"] for f in (fa, fb))
    ta, tb = totals(ra), totals(rb)
    print("| map | arrived | seconds sailing (best way at cruise) | crawl s | stuck+pivot s | aground s | overlap s | shore holds |")
    print("|---|---|---|---|---|---|---|---|")
    for k in ta:
        a, b = ta[k], tb.get(k)
        if not b:
            continue
        print("| %s | %d/%d -> %d/%d | %.0f -> %.0f (%.0f) | %.0f -> %.0f | %.0f -> %.0f | %.1f -> %.1f | %.1f -> %.1f | %d -> %d |" % (
            k, a["ok"], a["n"], b["ok"], b["n"], a["t"], b["t"], a["ideal"], a["crawl"], b["crawl"], a["stuck"], b["stuck"], a["aground"], b["aground"], a["overlap"], b["overlap"], a["holds"], b["holds"]))


def main(argv):
    tag = "run"
    tfile = None
    pairs_only = False
    keys = []
    i = 0
    if argv and argv[0] == "--report":
        # --report JSON LOG: the table again (with the crawl from the log)
        data = json.load(open(argv[1]))
        add_crawl(data["results"], argv[2])
        judge(data["results"])
        table(data["results"])
        json.dump(data, open(argv[1], "w"), indent=1)
        return 0
    if argv and argv[0] == "--compare":
        compare(argv[1], argv[2])
        return 0
    while i < len(argv):
        if argv[i] == "--tag":
            tag = argv[i + 1]
            i += 1
        elif argv[i] == "--pairs":
            pairs_only = True
        elif argv[i] == "--targets":
            tfile = argv[i + 1]
            i += 1
        else:
            keys.append(argv[i])
        i += 1
    targets = {}
    if tfile:
        with open(tfile) as f:
            targets = json.load(f)["targets"]
            for m in targets.values():
                for s in [v for v in m.values() if v]:
                    for k in list(s):
                        s[k] = tuple(s[k]) if isinstance(s[k], list) else ({kk: tuple(vv) for kk, vv in s[k].items()} if isinstance(s[k], dict) else s[k])
    g = Game(tag)
    results = []
    out = os.path.join(SAVED, "ship_move_%s.json" % tag)
    try:
        if not g.wait(r"LogSovereignRealms", 240):
            raise RuntimeError("the game did not start")
        time.sleep(4.0)
        g.send(["vl.Opt.IdleThrottle 0"])
        for key in keys or MAPS:
            try:
                run_map(g, key, targets, results, pairs_only)
            except (RuntimeError, StopIteration, ValueError) as e:
                print("== %s: ERROR %s" % (key, e))
            with open(out, "w") as f:
                json.dump(dict(results=results, targets=targets), f, indent=1)
    finally:
        g.stop()
    add_crawl(results, g.log)
    judge(results)
    with open(out, "w") as f:
        json.dump(dict(results=results, targets=targets), f, indent=1)
    table(results)
    print("\n(%s)" % out)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
