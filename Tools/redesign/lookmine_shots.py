#!/usr/bin/env python3
"""Pictures of /Game/Maps/L_LookMine from the game itself (the editor binary with -game; no open editor needed):

    python Tools/redesign/lookmine_shots.py [name ...] [--compare] [--walk] [--copy-to <checkout>]

    names      hero (the eye-level view of the target), hero_noon, rts_near, rts_mid, rts_far, rts_noon, and the
               close looks: yard, mouth, ledge, shed, ground        (default: the six first)
    --compare  lookmine_vs_target.png: the hero view beside References/Redesign/target_mine_quarry.png
    --walk     the quick check: four swordsmen walk from the way in to the mine's mouth and into the tunnel; what the
               log says of where they end, and two pictures
    --copy-to  also copy the pictures to <checkout>/Saved/Screenshots/VL (when run from a side copy of the project)
Everything is taken at golden hour (`vl.Time golden`, the cycle held) except the *_noon ones. The pictures land in
Saved/Screenshots/VL/lookmine_<name>.png of the project the script is run from.
"""
import json
import math
import os
import re
import shutil
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "Tools"))
import vl_env  # noqa: E402

SHOTS = os.path.join(ROOT, "Saved", "Screenshots", "VL")
LAYOUT = json.load(open(os.path.join(ROOT, "SourceArt", "Redesign", "lookmine.json")))
TARGET = os.path.join(ROOT, "References", "Redesign", "target_mine_quarry.png")


def free(x, y, z, tx, ty, tz, fov):
    """vl.View free from a camera at (x, y, z) looking at (tx, ty, tz): metres, +Y north."""
    dx, dy = tx - x, ty - y
    return "vl.View free %.0f %.0f %.0f %.2f %.2f %.0f" % (x * 100, -y * 100, z * 100, math.degrees(math.atan2(tz - z, math.hypot(dx, dy))),
                                                             math.degrees(math.atan2(-dy, dx)), fov)


def hero():
    c = LAYOUT["camera"]
    return "vl.View free %.0f %.0f %.0f %.2f %.2f %.1f" % (c["pos"][0] * 100, -c["pos"][1] * 100, c["pos"][2] * 100, c["pitch"], c["yaw"] - 90.0, c["fov"])


def look(x, y, zoom, yaw=-90.0):
    """The game's own overview camera over a point of the map (metres), zoom 0 near .. 1 far."""
    return "vl.Look %.0f %.0f %.2f %.0f" % (x * 100, -y * 100, zoom, yaw)


PY = LAYOUT["portal"]["pos"][1]
VIEWS = dict(
    hero=("golden", hero()), hero_noon=("noon", hero()),
    rts_near=("golden", look(1.0, 22.0, 0.12)), rts_mid=("golden", look(0.0, 24.0, 0.38)), rts_far=("golden", look(0.0, 26.0, 0.7)),
    rts_noon=("noon", look(0.0, 24.0, 0.38)),
    yard=("golden", free(-11.0, 8.0, 3.2, -4.0, 20.0, 1.2, 60.0)),            # the crane and the pallets
    mouth=("golden", free(1.5, PY - 9.0, 1.7, 4.0, PY, 1.6, 60.0)),           # the mine's mouth, close
    ledge=("golden", free(-14.0, 24.0, 4.2, -22.0, 30.0, 3.0, 60.0)),         # a bench's ledge and face
    shed=("golden", free(3.0, 6.5, 1.7, 8.5, 12.5, 1.8, 62.0)),               # the shed's front
    ground=("golden", free(1.0, 4.0, 1.3, 1.6, 8.0, 0.0, 55.0)),              # the track's surface
)
DEFAULT = ["hero", "rts_near", "rts_mid", "rts_far", "hero_noon", "rts_noon"]


class Game:
    def __init__(self, tag="lookmine_shots", extra=()):
        saved = os.path.join(ROOT, "Saved")
        os.makedirs(os.path.join(saved, "Logs"), exist_ok=True)
        self.inbox = os.path.join(saved, "VL_%s.txt" % tag)
        self.log = os.path.join(saved, "Logs", tag + ".log")
        for p in (self.inbox, self.log):
            if os.path.exists(p):
                os.remove(p)
        self.proc = subprocess.Popen([vl_env.editor_binary(), vl_env.PROJECT, "/Game/Maps/L_LookMine?Match=1?Difficulty=0", "-game", "-windowed", "-ResX=1672", "-ResY=941",
                                      "-nosplash", "-unattended", "-nosound", "-abslog=" + self.log, "-VLInbox=" + os.path.basename(self.inbox)] + list(extra))

    def send(self, lines, timeout=120.0):
        with open(self.inbox + ".tmp", "w") as f:
            f.write("\n".join(lines) + "\n")
        os.replace(self.inbox + ".tmp", self.inbox)
        end = time.time() + timeout
        while os.path.exists(self.inbox) and time.time() < end and self.proc.poll() is None:
            time.sleep(0.1)
        return not os.path.exists(self.inbox)

    def logged(self, pattern):
        if not os.path.exists(self.log):
            return []
        with open(self.log, encoding="utf-8", errors="replace") as f:
            return [l.rstrip() for l in f if re.search(pattern, l)]

    def up(self, timeout=1500):
        end = time.time() + timeout
        while not self.logged("GRID built") and time.time() < end and self.proc.poll() is None:
            time.sleep(1.0)
        return bool(self.logged("GRID built"))

    def shot(self, name):
        path = os.path.join(SHOTS, name + ".png")
        if os.path.exists(path):
            os.remove(path)
        self.send(["vl.Shot " + name])
        end = time.time() + 40
        while not os.path.exists(path) and time.time() < end:
            time.sleep(0.1)
        time.sleep(0.5)
        return path if os.path.exists(path) else None

    def quit(self):
        if self.proc.poll() is None:
            self.send(["quit"], 15)
            try:
                self.proc.wait(40)
            except Exception:
                self.proc.kill()


def compare(hero_png, out):
    from PIL import Image
    ref = Image.open(TARGET).convert("RGB")
    got = Image.open(hero_png).convert("RGB").resize(ref.size, Image.LANCZOS)
    img = Image.new("RGB", (ref.width * 2 + 12, ref.height), (20, 20, 20))
    img.paste(got, (0, 0))
    img.paste(ref, (ref.width + 12, 0))
    img.save(out)
    return out


def clean(line):
    return re.sub(r"^\[[^\]]*\]\[[ \d]*\]", "", line)[:300]


def walk(copy_to):
    g = Game(tag="lookmine_walk")
    made = []
    try:
        if not g.up():
            print("the level did not come up (see %s)" % g.log)
            return 1
        time.sleep(8)
        g.send(["ShowHUD", "vl.Fog 0", "vl.Time golden", "vl.Time scale 0", "vl.Spawn Swordsman %d %d 4" % (60, 600), look(2.0, 20.0, 0.3)])
        time.sleep(5)
        g.send(["vl.Order troops %d %d run" % (400, -(PY + 4.0) * 100)])        # into the tunnel, 4 m past its threshold
        for i, wait in enumerate((14, 16)):
            time.sleep(wait)
            if i == 1:
                g.send([free(1.0, PY - 10.0, 3.0, 4.0, PY + 2.0, 1.0, 55.0)])
                time.sleep(3)
            made.append(g.shot("lookmine_walk_%d" % (i + 1)))
        g.send(["vl.Units", "vl.Orders"])
        time.sleep(2)
        for l in g.logged(r"LogSovereignRealms.*(GRID built|level collision|arrived|GAVE UP|Swordsman)")[-16:]:
            print(clean(l))
    finally:
        g.quit()
    finish(made, copy_to)
    return 0


def finish(made, copy_to):
    for p in made:
        print(p or "no screenshot")
        if p and copy_to:
            dst = os.path.join(copy_to, "Saved", "Screenshots", "VL")
            os.makedirs(dst, exist_ok=True)
            shutil.copy2(p, dst)


def main(argv):
    copy_to = argv[argv.index("--copy-to") + 1] if "--copy-to" in argv else None
    if "--walk" in argv:
        return walk(copy_to)
    names = [a for a in argv if not a.startswith("--") and a != copy_to] or list(DEFAULT)
    made = []
    g = Game()
    try:
        if not g.up():
            print("the level did not come up (see %s)" % g.log)
            return 1
        time.sleep(8)
        g.send(["ShowHUD", "vl.Fog 0", "vl.Time scale 0"])
        now = None
        for n in names:
            when, cmd = VIEWS[n]
            if when != now:
                g.send(["vl.Time " + when, cmd])
                time.sleep(22 if now is None else 14)                # (Lumen, the shadows and the fog settle)
                now = when
            g.send([cmd])
            time.sleep(8)
            made.append(g.shot("lookmine_" + n))
        for l in g.logged(r"LogSovereignRealms.*(GRID built|level collision|daynight|Warning|Error)")[:20]:
            print(clean(l))
    finally:
        g.quit()
    if "--compare" in argv and os.path.exists(os.path.join(SHOTS, "lookmine_hero.png")):
        made.append(compare(os.path.join(SHOTS, "lookmine_hero.png"), os.path.join(SHOTS, "lookmine_vs_target.png")))
    finish(made, copy_to)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
