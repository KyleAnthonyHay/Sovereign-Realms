#!/usr/bin/env python3
"""Where can a troop get onto ground it cannot walk back from? (the owner, 2026-11-30: "troops can get stuck in certain
parts of the map because we've removed the invisible walls for some sections ... make sure there are no dead zones").
Starts its own standalone game (as Tools/move_probe.py: the editor's binaries, -game, its own inbox and log), opens
every battle map of the table in turn and asks the path grid (vl.DeadZones, UVLGrid::FindDeadZones):

    Tools/.venv/Scripts/python Tools/deadzone_audit.py [map key ...] [--raw] [--walk] [--keep]

  map key  only these maps (default: realm realmv2 realmv3 highlands stonebridge sunderedisles)
  --raw    the level as it is without the trap wall (vl.TrapWall 0): every zone the wall and the routes then deal with
  --walk   also four live checks per map: King David pushed off a rim of the trap with the most drops into it (a rim
           of the map's own ground where the trap has one: vl.DeadZones names it), three ways at a run for 2.5 s each
           and the same three with a jump at the rim (told: held, or went over and was put back); King David put down inside that trap (he
           must be put back on the map within 8 s); a swordsman put down inside it (back within 5 s); King David put
           on the biggest ledge and told to walk home (he must leave it by a drop)
  --keep   leave the game open at the end

A zone is a piece of ground that is not the map (not joined to the towns' ground by steps a unit can take) onto which
a unit standing on the map can drop: TRAP has no way out at all, LEDGE can be left by another drop that ends on the
map. In the game as it is played the trap wall stands at the traps' rims, routes lead off the ledges, and whoever
still ends up off the map is put back on it (AVLKing::UpdateSafety); the zones listed then are what the search still
finds a way into (pockets a step deep, mostly). Exit code 1 if a live check failed (without --walk: 0).
VL_PROBE_PROJECT: another copy of the project (one built beside this checkout).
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
MAPS = ["realm", "realmv2", "realmv3", "highlands", "stonebridge", "sunderedisles"]

V = r"\((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\)"
ZONE = re.compile(r"DEADZONE (\S+) region (\d+): (TRAP|LEDGE), (\d+) nodes \(([\d.]+) m2\) at " + V +
                  r", box \((-?[\d.]+), (-?[\d.]+)\)-\((-?[\d.]+), (-?[\d.]+)\) z (-?[\d.]+)\.\.(-?[\d.]+), (\d+) drop\(s\) in of (-?[\d.]+)\.\.(-?[\d.]+) cm e\.g\. " + V + " -> " + V)
TOTAL = re.compile(r"DEADZONES (\S+): (\d+) zone\(s\), (\d+) with no way out, (\d+) drop")


class Game:
    def __init__(self, name, extra):
        self.inbox = os.path.join(SAVED, "VLProbe_%s.txt" % name)
        self.log = os.path.join(SAVED, "Logs", "%s.log" % name)
        os.makedirs(os.path.dirname(self.log), exist_ok=True)
        for p in (self.inbox, self.log):
            if os.path.exists(p):
                os.remove(p)
        self.proc = subprocess.Popen([EXE, PROJECT, "-game", "-windowed", "-ResX=960", "-ResY=540", "-WinX=40", "-WinY=40", "-nosplash", "-unattended",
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

    def send(self, cmds, timeout=120.0):
        tmp = self.inbox + ".tmp"
        with open(tmp, "w") as f:
            f.write("\n".join(cmds) + "\n")
        os.replace(tmp, self.inbox)
        end = time.time() + timeout
        while os.path.exists(self.inbox) and time.time() < end:
            if self.proc.poll() is not None:
                raise RuntimeError("the game exited (%s)" % self.log)
            time.sleep(0.05)
        if os.path.exists(self.inbox):
            raise RuntimeError("the game did not take its commands")

    def wait(self, pattern, seconds, since=0):
        end = time.time() + seconds
        while time.time() < end:
            if self.proc.poll() is not None:
                raise RuntimeError("the game exited while waiting for %s" % pattern)
            m = re.search(pattern, self.text(since))
            if m:
                return m
            time.sleep(0.5)
        raise RuntimeError("%s did not appear in %s" % (pattern, self.log))

    def stop(self):
        if self.proc.poll() is None:
            self.proc.terminate()


def zones_of(g):
    since = g.size()
    g.send(["vl.DeadZones"])
    g.wait(r"DEADZONES \S+: \d+ zone", 120, since)
    text = g.text(since)
    out = []
    for m in ZONE.finditer(text):
        f = m.groups()
        out.append(dict(level=f[0], region=int(f[1]), kind=f[2], nodes=int(f[3]), m2=float(f[4]), at=tuple(float(v) for v in f[5:8]),
                        box=tuple(float(v) for v in f[8:12]), z=(float(f[12]), float(f[13])), drops=int(f[14]), drop=(float(f[15]), float(f[16])),
                        top=tuple(float(v) for v in f[17:20]), under=tuple(float(v) for v in f[20:23])))
    return out, TOTAL.search(text)


WHERE = re.compile(r"King at X=(-?[\d.]+) Y=(-?[\d.]+) Z=(-?[\d.]+)")


def where(g):
    since = g.size()
    g.send(["vl.Where"])
    time.sleep(0.3)
    m = WHERE.search(g.text(since))
    return tuple(float(v) for v in m.groups()) if m else None


def inside(z, p, margin=30.0):
    x0, y0, x1, y1 = z["box"]
    return x0 - margin <= p[0] <= x1 + margin and y0 - margin <= p[1] <= y1 + margin and z["z"][0] - 60.0 <= p[2] - 90.0 <= z["z"][1] + 60.0


def live_checks(g, raw, home):
    """The three checks of --walk; returns (lines, failures)."""
    lines, bad = [], 0
    traps = [z for z in raw if z["kind"] == "TRAP"]
    ledges = [z for z in raw if z["kind"] == "LEDGE"]
    g.send(["vl.Mode hero"])
    if traps:
        z = max(traps, key=lambda t: t["drops"])
        (tx, ty, tz), (ux, uy, _) = z["top"], z["under"]
        yaw = math.degrees(math.atan2(uy - ty, ux - tx))
        over, wet, p = False, 0, None
        # (straight at it, and along the rim either way; then the same with a jump, from two metres back)
        for turn, jump in ((0.0, False), (45.0, False), (-45.0, False), (0.0, True), (45.0, True), (-45.0, True)):
            back = 200.0 if jump else 0.0
            a = math.radians(yaw + turn)
            g.send(["vl.Teleport %.0f %.0f %.0f %.0f" % (tx - back * math.cos(a), ty - back * math.sin(a), tz + 100.0, yaw + turn), "vl.Orbit %.0f -20 520" % (yaw + turn)])
            time.sleep(1.5)
            since = g.size()
            g.send(["vl.Move 1 0 2.5 run"])
            if jump:
                time.sleep(0.15)
                g.send(["vl.Jump"])
            time.sleep(3.0)
            p = where(g)
            # (in a trap he is put back on the map after 6 s: the game's own word for it)
            time.sleep(6.5)
            # (his own word for it: a follower brought along by the teleport may land over the rim and be put back too.
            # Into the water is not into the trap: the game's own rule puts him back on land at once)
            wet += 1 if "King David fell in the water" in g.text(since) else 0
            if p is None or "King David stood where there is no way back" in g.text(since):
                over = "with a jump" if jump else "at a run"
                break
        lines.append("   push at the rim (%.0f, %.0f, %.0f) of region %d: %s%s (king at %s)" % (tx, ty, tz, z["region"], "went over %s, put back" % over if over else "held, at a run and with a jump",
                                                                                             "; %d of the pushes ended in the water (back on land)" % wet if wet else "", p))
        cx, cy, cz = z["at"]
        g.send(["vl.Teleport %.0f %.0f %.0f" % (cx, cy, cz + 100.0)])
        time.sleep(8.5)
        p = where(g)
        still = p is None or inside(z, p)
        bad += 1 if still else 0
        lines.append("   put down in the trap at (%.0f, %.0f, %.0f): %s (king at %s)" % (cx, cy, cz, "STILL THERE" if still else "put back on the map", p))
        # a troop: one of the player's swordsmen, put there as the player's own unit, then left to itself
        g.send(["vl.SpawnTeam Swordsman 0 %.0f %.0f 1" % (home[0], home[1])])
        time.sleep(1.5)
        since = g.size()
        g.send(["vl.Orders"])
        time.sleep(0.5)
        m = re.search(r"orders (Swordsman(?: \d+)?)\s+team 0 at", g.text(since))
        if m:
            name = m.group(1)
            since = g.size()
            g.send(["vl.Control %s" % name.replace(" ", "_")])
            time.sleep(1.0)
            g.send(["vl.Teleport %.0f %.0f %.0f" % (cx, cy, cz + 100.0)])
            time.sleep(1.0)
            g.send(["vl.Control king"])
            time.sleep(6.0)
            back = ("%s stood where there is no way back" % name) in g.text(since)
            bad += 0 if back else 1
            lines.append("   %s put down in the trap: %s" % (name, "put back on the map" if back else "STILL THERE"))
        else:
            lines.append("   no swordsman to put in the trap")
    if ledges:
        z = max(ledges, key=lambda t: t["nodes"])
        cx, cy, cz = z["at"]
        g.send(["vl.Teleport %.0f %.0f %.0f" % (cx, cy, cz + 100.0)])
        time.sleep(1.5)
        g.send(["vl.Walk %.0f %.0f run" % (home[0], home[1])])
        p, end = None, time.time() + 40.0
        while time.time() < end:
            time.sleep(1.0)
            p = where(g)
            if p and not inside(z, p):
                break
        still = p is None or inside(z, p)
        bad += 1 if still else 0
        lines.append("   walk home from the ledge at (%.0f, %.0f, %.0f), region %d, %.1f m2: %s (king at %s)" % (cx, cy, cz, z["region"], z["m2"], "STILL ON IT" if still else "left it", p))
    return lines, bad


def main(argv):
    keep, walk, raw_only = "--keep" in argv, "--walk" in argv, "--raw" in argv
    keys = [a for a in argv if not a.startswith("--")] or MAPS
    g = Game("deadzone_audit", [])
    bad = 0
    try:
        g.wait(r"LogSovereignRealms", 300)
        time.sleep(4.0)
        g.send(["vl.Opt.IdleThrottle 0"])
        for key in keys:
            since = g.size()
            g.send(["vl.TrapWall %d" % (0 if raw_only or walk else 1), "vl.Map %s" % key])
            g.wait(r"match started on", 300, since)
            time.sleep(3.0)
            home = where(g)
            zones, total = zones_of(g)
            raw = zones
            if walk:
                # (the zones as the level has them were read without the wall; now the game as it is played)
                since = g.size()
                g.send(["vl.TrapWall 1", "vl.Grid rebuild"])
                g.wait(r"GRID trap wall", 120, since)
                zones, total = zones_of(g)
            wall = re.findall(r"GRID trap wall: (.*)", g.text(since))
            print("== %s: %s" % (key, total.group(0) if total else "no total line"))
            if wall and not raw_only:
                print("   %s" % wall[-1].strip())
            for z in zones:
                print("   %-5s region %-6d %7.1f m2 at (%.0f, %.0f, %.0f)  box (%.0f, %.0f)-(%.0f, %.0f) z %.0f..%.0f  %d drop(s) of %.0f..%.0f cm, e.g. (%.0f, %.0f, %.0f) -> (%.0f, %.0f, %.0f)" % (
                    (z["kind"], z["region"], z["m2"]) + z["at"] + z["box"] + z["z"] + (z["drops"],) + z["drop"] + z["top"] + z["under"]), flush=True)
            if walk and home:
                lines, failed = live_checks(g, raw, home)
                bad += failed
                for line in lines:
                    print(line, flush=True)
    finally:
        if not keep:
            g.stop()
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
