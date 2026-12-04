#!/usr/bin/env python3
"""The effects of 2026-12-03, looked at and measured in a running game (VLFX.*, VLDestruction.*): an arrow's chips, a
catapult's stone on a building, a building smoking and burning, a small and a large building falling in sections, and
what a mass collapse costs a frame.

    Tools/.venv/Scripts/python -I Tools/fx_probe.py [library] [shots] [mass] [battle] [--map realmv3] [--keep]

  library  each Niagara system of /Game/FX/vfx by itself, on open ground          -> fx_lib_<name>.png
  shots    the pictures, from the game's overview angle  -> <project>/Saved/Screenshots/VL/fx_<name>.png
  mass     every building of the enemy's falls at once: the frame while they fall against the frame before (vl.FX)
  battle   AI against AI on the Test World for --seconds (150): which effects the real fights showed (vl.FX)
Without a word: shots and mass. Starts its own game (-game, its own inbox and log), as Tools/move_probe.py does:
VL_PROBE_PROJECT is the .uproject to run (a worktree's, with Content junctioned), UE_ROOT the engine.
"""
import math
import os
import re
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ENGINE = os.environ.get("UE_ROOT", r"C:\Program Files\Epic Games\UE_5.9")
EXE = os.path.join(ENGINE, "Engine", "Binaries", "Win64", "UnrealEditor.exe")
PROJECT = os.environ.get("VL_PROBE_PROJECT", os.path.join(ROOT, "SovereignRealms.uproject"))
SAVED = os.path.join(os.path.dirname(PROJECT), "Saved")
SHOTS = os.path.join(SAVED, "Screenshots", "VL")
BUILDING = re.compile(r"fx building: (.+?) \| team (-?\d+) \| mesh (\w+) \| at (-?\d+) (-?\d+) (-?\d+) \| size (\d+) (\d+) (\d+) \| health (\d+) of (\d+) \| site (\d) \| roof (-?\d+) (-?\d+) (-?\d+)")


class Game:
    def __init__(self, name="fx", extra=()):
        self.inbox = os.path.join(SAVED, "VLProbe_%s.txt" % name)
        self.log = os.path.join(SAVED, "Logs", "fx_probe_%s.log" % name)
        os.makedirs(os.path.dirname(self.log), exist_ok=True)
        for p in (self.inbox, self.log):
            if os.path.exists(p):
                os.remove(p)
        self.proc = subprocess.Popen([EXE, PROJECT, "-game", "-windowed", "-ResX=1600", "-ResY=900", "-WinX=40", "-WinY=40", "-nosplash", "-unattended",
                                      "-nosound", "-VLInbox=" + os.path.basename(self.inbox), "-abslog=" + self.log] + list(extra))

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
        if isinstance(cmds, str):
            cmds = [cmds]
        tmp = self.inbox + ".tmp"
        with open(tmp, "w") as f:
            f.write("\n".join(cmds) + "\n")
        os.replace(tmp, self.inbox)
        end = time.time() + timeout
        while os.path.exists(self.inbox) and time.time() < end:
            if self.proc.poll() is not None:
                raise RuntimeError("the game exited (%s)" % self.log)
            time.sleep(0.03)
        if os.path.exists(self.inbox):
            raise RuntimeError("the game did not take its commands")

    def wait(self, pattern, seconds, since=0):
        end = time.time() + seconds
        while time.time() < end:
            if self.proc.poll() is not None:
                raise RuntimeError("the game exited while waiting for %s (%s)" % (pattern, self.log))
            if re.search(pattern, self.text(since)):
                return
            time.sleep(0.5)
        raise RuntimeError("%s did not appear in %s" % (pattern, self.log))

    def ask(self, cmds, wait=0.4):
        since = self.size()
        self.send(cmds)
        time.sleep(wait)
        return self.text(since)

    def shot(self, name, settle=0.25):
        path = os.path.join(SHOTS, "fx_%s.png" % name)
        if os.path.exists(path):
            os.remove(path)
        self.send("vl.Shot fx_%s" % name)
        end = time.time() + 15
        while not os.path.exists(path) and time.time() < end:
            time.sleep(0.05)
        time.sleep(settle)
        print("  shot", path if os.path.exists(path) else "(MISSING) " + path)
        return path

    def stop(self):
        if self.proc.poll() is None:
            self.proc.terminate()


def buildings(game):
    out = []
    for m in BUILDING.finditer(game.ask("vl.FX list", 0.8)):
        name, team, mesh, x, y, z, sx, sy, sz, hp, mhp, site, rx, ry, rz = m.groups()
        out.append(dict(name=name, team=int(team), mesh=mesh, x=float(x), y=float(y), z=float(z), sx=float(sx), sy=float(sy), sz=float(sz), site=site == "1",
                        roof=(float(rx), float(ry), float(rz))))
    return out


def look(game, b, dist=None, pitch=-42.0, yaw=35.0, fov=40.0, up=0.35):
    """The overview's angle on a building: from the south-west, looking down at it."""
    size = max(b["sx"], b["sy"], b["sz"])
    dist = dist or max(2600.0, size * 2.3)
    tx, ty, tz = b["x"], b["y"], b["z"] + b["sz"] * up
    p, yw = math.radians(pitch), math.radians(yaw)
    fx, fy, fz = math.cos(p) * math.cos(yw), math.cos(p) * math.sin(yw), math.sin(p)
    game.send("vl.View free %.0f %.0f %.0f %.1f %.1f %.0f" % (tx - fx * dist, ty - fy * dist, tz - fz * dist, pitch, yaw, fov))
    return tx, ty, tz


def pick(bs, team, *meshes):
    for m in meshes:
        for b in bs:
            if b["team"] == team and b["mesh"].startswith(m) and not b["site"]:
                return b
    return None


def start(map_name):
    game = Game()
    game.wait(r"LogSovereignRealms", 300)
    time.sleep(4.0)
    since = game.size()
    game.send(["vl.Opt.IdleThrottle 0", "vl.Map " + map_name], 180)
    game.wait(r"match started on", 300, since)
    time.sleep(3.0)
    game.send("vl.TestWorld 1")
    time.sleep(6.0)
    game.send(["ShowHUD", "vl.Mode overview"])
    return game


LIBRARY = ["NS_Dust_Puff", "NS_Dust_Burst", "NS_Smoke_Column", "NS_Fire_Small", "NS_Fire_Medium", "NS_Embers", "NS_Impact_Wood", "NS_Impact_Stone",
           "NS_Impact_Dirt", "NS_Debris_Burst", "NS_Chimney_Smoke"]
LOOPS = ("NS_Smoke_Column", "NS_Fire_Small", "NS_Fire_Medium", "NS_Embers", "NS_Chimney_Smoke")


def library(game):
    """Each system of /Game/FX/vfx by itself, on the open ground of the player's barracks yard."""
    bs = buildings(game)
    b = pick(bs, 0, "SM_BarracksYard", "SM_ArcheryHall", "SM_SiegeWorkshop")
    if not b:
        print("library: no yard to show them in")
        return
    # (beside it, toward the camera: open ground; the building's own middle is under its roof)
    spot = dict(x=b["x"] - b["sx"] * 0.5 - 500.0, y=b["y"] - b["sy"] * 0.5 - 300.0, z=b["z"], sx=600.0, sy=600.0, sz=300.0)
    look(game, spot, dist=2600.0, fov=40.0, up=0.5)
    time.sleep(1.5)
    for name in LIBRARY:
        game.send("vl.FX play %s %.0f %.0f g" % (name, spot["x"], spot["y"]))
        time.sleep(2.6 if name in LOOPS else 0.3)
        game.shot("lib_" + name[3:])
        time.sleep(6.5 if name in LOOPS else 2.0)
    print(game.ask("vl.FX", 0.6).strip())


def shots(game):
    bs = buildings(game)
    print("%d buildings: %s" % (len(bs), ", ".join(sorted(set(b["mesh"] for b in bs)))))
    wood = pick(bs, 0, "SM_BarracksYard", "SM_ArcheryHall", "SM_Farmstead")
    stone = pick(bs, 0, "SM_WatchTower", "SM_Treasury", "SM_Castle")
    # ---- an arrow in a wall (timber, then stone)
    for tag, b in (("arrow_wood", wood), ("arrow_stone", stone)):
        if b:
            x, y, z = look(game, b, dist=2200.0, fov=30.0)
            time.sleep(1.5)
            game.send("vl.FX arrow %.0f %.0f %.0f" % (x, y, z))
            time.sleep(0.12)
            game.shot(tag, 0.05)
            game.send("vl.FX arrow %.0f %.0f %.0f" % (x, y, z))
            time.sleep(0.35)
            game.shot(tag + "_b")
    # ---- a catapult's stone on a building, and on open ground
    if wood:
        x, y, z = look(game, wood)
        time.sleep(1.5)
        for k, t in enumerate((0.15, 0.3, 0.5)):
            game.send("vl.FX stone %.0f %.0f %.0f" % (wood["roof"][0], wood["roof"][1], wood["z"]))      # (inside its walls, as the catapult aims)
            time.sleep(t)
            game.shot("stone_%d" % k, 0.6)
        game.send("vl.FX stone %.0f %.0f g" % (x - wood["sx"] * 0.5 - 500.0, y - wood["sy"] * 0.5 - 300.0))
        time.sleep(0.25)
        game.shot("stone_ground", 0.6)
    # ---- every kind: whole, smoking, burning
    kinds = []
    for m in ("SM_Castle", "SM_BarracksYard", "SM_ArcheryHall", "SM_Farmstead", "SM_Granary", "SM_Treasury", "SM_WatchTower", "SM_SiegeWorkshop", "SM_TownHall", "SM_MineCliff"):
        b = pick(bs, 0, m) or pick(bs, 1, m)
        if b:
            kinds.append(b)
    for share, tag in ((1.0, "whole"), (0.5, "smoking"), (0.2, "burning")):
        game.send("vl.FX health %.2f all" % share)
        time.sleep(1.0)
        for b in kinds:
            look(game, b)
            time.sleep(2.6 if share < 1.0 else 1.2)
            game.shot("%s_%s" % (tag, b["mesh"][3:]))
    # ---- the fire at golden hour and at night (vl.Sun: the level's sun turned low, then under the horizon)
    for tag, sun in (("dusk", "vl.Sun -7 -150 4"), ("night", "vl.Sun 12 -150 0.2")):
        game.send(sun)
        time.sleep(4.0)
        for b in kinds[:5]:
            look(game, b)
            time.sleep(2.6)
            game.shot("%s_%s" % (tag, b["mesh"][3:]))
    game.send("vl.Sun reset")
    time.sleep(2.0)
    print(game.ask("vl.FX", 0.6).strip())
    game.send("vl.FX health 1 all")
    time.sleep(1.0)
    # ---- a small and a large building fall (the enemy's: the player's kingdom stays for the next match of the run)
    for tag, meshes in (("fall_small", ("SM_Granary", "SM_Treasury", "SM_Farmstead")), ("fall_tower", ("SM_WatchTower",)), ("fall_large", ("SM_BarracksYard", "SM_ArcheryHall", "SM_SiegeWorkshop"))):
        b = pick(buildings(game), 1, *meshes)
        if not b:
            print("no building for", tag)
            continue
        look(game, b, dist=max(3400.0, max(b["sx"], b["sy"], b["sz"]) * 2.6))
        time.sleep(2.0)
        game.shot(tag + "_0")
        game.send("vl.FX collapse 1 enemy %.0f %.0f" % (b["x"], b["y"]))
        t0 = time.time()
        for k, t in enumerate((0.35, 0.8, 1.4, 2.2, 3.2, 4.6), 1):
            time.sleep(max(0.0, t - (time.time() - t0)))
            game.shot("%s_%d" % (tag, k), 0.0)
        print(game.ask("vl.FX", 0.6).strip())


def mass(game, pictures=False):
    """Every building of one side falls at once (the enemy's, measured; with pictures the player's, photographed)."""
    bs = [b for b in buildings(game) if b["team"] == (0 if pictures else 1)]
    if not bs:
        print("mass: the enemy has no building left")
        return
    cx = sum(b["x"] for b in bs) / len(bs)
    cy = sum(b["y"] for b in bs) / len(bs)
    look(game, dict(x=cx, y=cy, z=max(b["z"] for b in bs), sx=0, sy=0, sz=0), dist=11000.0, fov=50.0)
    game.send(["vl.FX health 0.2 all"])
    time.sleep(6.0)
    print(game.ask(["vl.Perf", "vl.FX"], 0.6).strip())
    game.shot("mass_0")
    # (the measure: no picture while they fall, a screenshot costs a frame of 150 ms)
    game.send("vl.FX collapse all %s" % ("enemy" if not pictures else "mine"))
    t0 = time.time()
    if pictures:
        for k, t in enumerate((0.5, 1.2, 2.2, 3.5), 1):
            time.sleep(max(0.0, t - (time.time() - t0)))
            game.shot("mass_%d" % k, 0.0)
    time.sleep(8.0)
    print(game.ask(["vl.Perf", "vl.FX"], 0.6).strip())


def battle(game, seconds):
    game.send(["vl.AIvsAI 1 2"])
    t0 = time.time()
    while time.time() - t0 < seconds:
        time.sleep(30.0)
        text = game.ask(["vl.Perf", "vl.FX"], 0.6)
        print("---- %.0f s\n%s" % (time.time() - t0, "\n".join(l for l in text.splitlines() if "fx:" in l or "perf:" in l)))


def main(argv):
    words = [a for a in argv if not a.startswith("--")]
    words = [w for w in words if w in ("library", "shots", "mass", "battle")] or ["shots", "mass"]
    map_name = argv[argv.index("--map") + 1] if "--map" in argv else "realmv3"
    seconds = float(argv[argv.index("--seconds") + 1]) if "--seconds" in argv else 150.0
    game = start(map_name)
    try:
        if "library" in words:
            library(game)
        if "shots" in words:
            shots(game)
        if "mass" in words:
            mass(game)
            mass(game, pictures=True)
        if "battle" in words:
            battle(game, seconds)
    finally:
        if "--keep" not in argv:
            game.stop()
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
