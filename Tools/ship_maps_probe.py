#!/usr/bin/env python3
"""Is the troop ship usable on every map? (the owner's bug of 2026-11-29: "the boat should be usable in every map that
the boat is in; it's not selectable in some"). Starts its own standalone game (as Tools/move_probe.py: the editor's
binaries, -game, its own inbox and log), and for every map of the table (vl.Maps) that has troop ships:

    Tools/.venv/Scripts/python Tools/ship_maps_probe.py [map key ...] [--mp] [--keep]

  map key  only these maps (default: every map of the table)
  --mp     multiplayer instead: a host and a joining game on this PC (-VLHost / -VLJoin), one map (default
           sunderedisles); the joining player's own ship (team 1) is clicked, box selected and sailed from the
           joining game, and the host's copy is watched
For each of the player's ships (team 0; in --mp the joiner's team 1 too) it tries, as the player would:
  click    a left click on the hull from the overview camera at two zooms (vl.Look, vl.Screen, vl.Click)
  box      a selection box drawn round the hull and nothing else (vl.Box)
  board    three swordsmen put on the shore by its gangplank, selected, and a right click on the hull (vl.RightClick)
  sail     the ship selected, a right click on open water (vl.RightClick): it gets under way
  dock     a right click on its old berth's shore: it sails back and docks (landed again)
An enemy ship (team 1) is only clicked (it is shown, read only).
Prints one line per ship and a table at the end; exit code 1 if anything failed.
"""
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
EXE = os.path.join(ENGINE, "Engine", "Binaries", "Win64", "UnrealEditor.exe")
PROJECT = os.environ.get("VL_PROBE_PROJECT", os.path.join(ROOT, "SovereignRealms.uproject"))
SAVED = os.path.join(os.path.dirname(PROJECT), "Saved")

SHIP = re.compile(r"ship #(\d+) (\S+) team (\d) at V\(X=([-\d.]+), Y=([-\d.]+), Z=([-\d.]+)\) yaw ([-\d.]+): (.*?); aboard (\d+) of (\d+), coming (\d+), landed (\d) at V\((?:X=([-\d.]+), Y=([-\d.]+), Z=([-\d.]+)|0)\)")
SCREEN = re.compile(r"screen: point at ([-\d.]+) ([-\d.]+)( \(off the view\))?")
CLICK = re.compile(r"click: (.*?) selected, (\d+) unit")
BOX = re.compile(r"box: (\d+) unit\(s\) selected(?:, (.*))?")


class Game:
    def __init__(self, name, extra, x=40):
        self.inbox = os.path.join(SAVED, "VLProbe_ships_%s.txt" % name)
        self.log = os.path.join(SAVED, "Logs", "ship_maps_%s.log" % name)
        self.name = name
        os.makedirs(os.path.dirname(self.log), exist_ok=True)
        for p in (self.inbox, self.log):
            if os.path.exists(p):
                os.remove(p)
        self.proc = subprocess.Popen([EXE, PROJECT, "-game", "-windowed", "-ResX=1280", "-ResY=720", "-WinX=%d" % x, "-WinY=40", "-nosplash", "-unattended",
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

    def send(self, cmds, timeout=60.0):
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
            m = re.search(pattern, self.text(since))
            if m:
                return m
            time.sleep(0.5)
        raise RuntimeError("%s did not appear in %s" % (pattern, self.log))

    def ask(self, cmds, wait=0.4):
        since = self.size()
        self.send(cmds if isinstance(cmds, list) else [cmds])
        time.sleep(wait)
        return self.text(since)

    def ships(self):
        out = []
        for m in SHIP.finditer(self.ask("vl.Ship state")):
            g = m.groups()
            out.append(dict(i=int(g[0]), name=g[1], team=int(g[2]), x=float(g[3]), y=float(g[4]), z=float(g[5]), yaw=float(g[6]), state=g[7],
                            aboard=int(g[8]), coming=int(g[10]), landed=g[11] == "1", land=tuple(float(v or 0) for v in g[12:15])))
        return out

    def ship(self, name):
        return next((s for s in self.ships() if s["name"] == name), None)

    def screen(self, x, y, z):
        m = SCREEN.search(self.ask("vl.Screen %.0f %.0f %.0f" % (x, y, z), 0.25))
        if not m or m.group(3):
            return None
        u, v = float(m.group(1)), float(m.group(2))
        return (u, v) if 0.02 < u < 0.98 and 0.02 < v < 0.98 else None

    def stop(self):
        if self.proc.poll() is None:
            self.proc.terminate()


def hull_points(s):
    """Points of the hull to click (world): the middle of the deck, a bit fore, a bit aft (the ship's +X is its bow)."""
    yaw = math.radians(s["yaw"])
    fx, fy = math.cos(yaw), math.sin(yaw)
    return [(s["x"] + fx * a, s["y"] + fy * a, s["z"] + h) for a, h in ((0.0, 300.0), (500.0, 250.0), (-500.0, 300.0))]


def click_ship(g, s, zoom):
    g.ask(["vl.SelectUnits none", "vl.Select none", "vl.Look %.0f %.0f %.2f" % (s["x"], s["y"], zoom)], 0.8)
    last = []
    for p in hull_points(s):
        uv = g.screen(*p)
        if not uv:
            continue
        m = CLICK.search(g.ask("vl.Click %.4f %.4f" % uv, 0.3))
        if m and "Troop Ship" in m.group(1):
            return True, "%.2f,%.2f" % uv
        last.append(m.group(1) if m else "?")
    return False, "got %s" % (",".join(last) or "no point on view")


def box_ship(g, s, zoom):
    g.ask(["vl.SelectUnits none", "vl.Select none", "vl.Look %.0f %.0f %.2f" % (s["x"], s["y"], zoom)], 0.8)
    pts = [g.screen(*p) for p in hull_points(s)]
    pts = [p for p in pts if p]
    if not pts:
        return False, "off view"
    u0, v0 = min(p[0] for p in pts) - 0.01, min(p[1] for p in pts) - 0.01
    u1, v1 = max(p[0] for p in pts) + 0.01, max(p[1] for p in pts) + 0.01
    m = BOX.search(g.ask("vl.Box %.4f %.4f %.4f %.4f" % (u0, v0, u1, v1), 0.3))
    picked = m.group(2) if m and m.group(2) else ""
    return ("Troop Ship" in picked), (m.group(0) if m else "no box line")


def test_ship(g, s, mine=True, host=None):
    """host: the game that may spawn troops (the joining game cannot: its host does it)."""
    r = dict(name=s["name"], team=s["team"], at="%.0f %.0f" % (s["x"], s["y"]), landed=s["landed"])
    ok1, d1 = click_ship(g, s, 0.25)
    ok2, d2 = click_ship(g, s, 0.75)
    r["click"] = ("ok" if ok1 and ok2 else ("near only" if ok1 else ("far only" if ok2 else "FAIL")))
    r["click_detail"] = "%s | %s" % (d1, d2)
    if not mine:
        return r
    okb, db = box_ship(g, s, 0.4)
    r["box"] = "ok" if okb else "FAIL"
    r["box_detail"] = db
    # board: three swordsmen by the gangplank's foot, selected, a right click on the hull
    if s["landed"]:
        lx, ly, lz = s["land"]
        (host or g).ask(["vl.SpawnTeam Swordsman %d %.0f %.0f 3" % (s["team"], lx, ly)], 1.0)
        g.ask(["vl.SelectUnits none", "vl.Look %.0f %.0f 0.3" % (s["x"], s["y"])], 1.5)
        # (the fresh three: a box round the gangplank's foot)
        foot = g.screen(lx, ly, lz + 50.0)
        if foot:
            g.ask("vl.Box %.4f %.4f %.4f %.4f" % (foot[0] - 0.05, foot[1] - 0.06, foot[0] + 0.05, foot[1] + 0.06), 0.3)
        uv = g.screen(*hull_points(s)[0])
        if uv:
            g.ask("vl.RightClick %.4f %.4f" % uv, 0.3)
        t0 = time.time()
        aboard = 0
        while time.time() - t0 < 25:
            cur = g.ship(s["name"])
            aboard = cur["aboard"] + cur["coming"] if cur else 0
            if cur and cur["aboard"] > 0:
                break
            time.sleep(1.0)
        cur = g.ship(s["name"])
        r["board"] = "ok" if cur and cur["aboard"] > 0 else ("coming %d" % cur["coming"] if cur and cur["coming"] else "FAIL")
        # with troops aboard, a click on the middle of its deck is still the ship (not a soldier standing there)
        if cur and cur["aboard"] > 0:
            g.ask(["vl.SelectUnits none", "vl.Select none", "vl.Look %.0f %.0f 0.3" % (s["x"], s["y"])], 0.8)
            uv = g.screen(s["x"], s["y"], s["z"] + 240.0)
            m = CLICK.search(g.ask("vl.Click %.4f %.4f" % uv, 0.3)) if uv else None
            r["click_loaded"] = "ok" if m and "Troop Ship" in m.group(1) else "FAIL (%s)" % (m.group(1) if m else "off view")
    else:
        r["board"] = "n/a (not landed)"
    # sail: select it (the way that worked; else vl.Ship's own selection is not there: give up), right click on water
    sel_ok, _ = click_ship(g, s, 0.4)
    if not sel_ok:
        r["sail"] = r["dock"] = "FAIL (not selectable)"
        return r
    lx, ly, _ = s["land"] if s["landed"] else (s["x"], s["y"], 0)
    away = (s["x"] - lx, s["y"] - ly)
    n = math.hypot(*away) or 1.0
    away = (away[0] / n, away[1] / n)
    sailed = False
    cands = [away, (-away[1], away[0]), (away[1], -away[0])]
    for dist in (4000.0, 2500.0):
        for d in cands:
            tx, ty = s["x"] + d[0] * dist, s["y"] + d[1] * dist
            g.ask(["vl.Look %.0f %.0f 0.55" % ((s["x"] + tx) / 2, (s["y"] + ty) / 2)], 0.5)
            uv = g.screen(tx, ty, s["z"])
            if not uv:
                continue
            g.ask("vl.RightClick %.4f %.4f" % uv, 2.5)
            cur = g.ship(s["name"])
            if cur and math.hypot(cur["x"] - s["x"], cur["y"] - s["y"]) > 150:
                sailed = True
                break
        if sailed:
            break
    r["sail"] = "ok" if sailed else "FAIL"
    if not sailed:
        r["dock"] = "n/a"
        return r
    time.sleep(4.0)
    # dock: a right click on the shore of its old berth (it sails back and docks there)
    if not s["landed"]:
        r["dock"] = "n/a (started off the shore)"
        return r
    lx, ly, lz = s["land"]
    g.ask(["vl.Look %.0f %.0f 0.4" % (lx, ly)], 0.6)
    uv = g.screen(lx, ly, lz)
    if uv:
        g.ask("vl.RightClick %.4f %.4f" % uv, 0.3)
    t0 = time.time()
    landed = False
    while time.time() - t0 < 45:
        cur = g.ship(s["name"])
        if cur and cur["landed"] and not cur["state"].startswith("Under sail"):
            landed = True
            break
        time.sleep(1.0)
    r["dock"] = "ok (%.0f s)" % (time.time() - t0) if landed else "FAIL (%s)" % (cur["state"] if cur else "?")
    return r


def maps(g):
    text = g.ask("vl.Maps", 0.6)
    return re.findall(r"map (\d+): (\S+)", text) or []


def single(keys, keep):
    g = Game("sp", [])
    results = []
    try:
        g.wait(r"LogSovereignRealms", 240)
        time.sleep(4.0)
        g.send(["vl.Opt.IdleThrottle 0"])
        table = maps(g)
        print("maps: %s" % table)
        for _, key in table:
            if keys and key not in keys:
                continue
            since = g.size()
            g.send(["vl.Map %s" % key], 120)
            try:
                g.wait(r"match started on", 240, since)
            except RuntimeError as e:
                results.append(dict(map=key, ships=[], note=str(e)))
                continue
            time.sleep(4.0)
            ships = g.ships()
            print("== %s: %d ship(s)" % (key, len(ships)))
            row = dict(map=key, ships=[])
            for s in ships:
                try:
                    r = test_ship(g, s, s["team"] == 0)
                except RuntimeError as e:
                    r = dict(name=s["name"], team=s["team"], click="ERROR " + str(e))
                print("   %s" % r)
                sys.stdout.flush()
                row["ships"].append(r)
            results.append(row)
    finally:
        if not keep:
            g.stop()

    return results


def report(results):
    print("\n| map | ship (team) | click near/far | box | board | sail | dock |")
    print("|---|---|---|---|---|---|---|")
    bad = False
    for row in results:
        if not row["ships"]:
            print("| %s | none %s | | | | | | |" % (row["map"], row.get("note", "")))
        for r in row["ships"]:
            cells = [r.get(k, "-") for k in ("click", "box", "board", "click_loaded", "sail", "dock")]
            bad |= any("FAIL" in c or "ERROR" in c for c in cells)
            print("| %s | %s (%d) | %s |" % (row["map"], r["name"], r["team"], " | ".join(cells)))
    return bad


def multi(key, keep):
    host = Game("host", ["-VLHost=%s" % key], 0)
    client = None
    results = []
    try:
        host.wait(r"IpNetDriver listening on port", 240)
        client = Game("client", ["-VLJoin=127.0.0.1"], 1290)
        host.wait(r"LogSovereignRealms: match started on", 240)
        client.wait(r"multiplayer: the match has started", 120)
        time.sleep(6.0)
        for who, g, team in (("host", host, 0), ("client", client, 1)):
            ships = g.ships()
            print("== %s sees %d ship(s): %s" % (who, len(ships), [(s["name"], s["team"]) for s in ships]))
            row = dict(map="%s [%s]" % (key, who), ships=[])
            for s in ships:
                r = test_ship(g, s, s["team"] == team, host)
                print("   %s" % r)
                row["ships"].append(r)
            results.append(row)
    finally:
        if not keep:
            for g in (client, host):
                if g:
                    g.stop()

    return results


def main(argv):
    keep = "--keep" in argv
    keys = [a for a in argv if not a.startswith("--")]
    if "--mp" in argv:
        res = multi(keys[0] if keys else "sunderedisles", keep)
    else:
        res = single(keys, keep)
    return 1 if report(res) else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
