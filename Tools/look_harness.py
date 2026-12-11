#!/usr/bin/env python3
"""The fixed judging harness of the look tests: the same shot set on any map, from the game itself.

    python Tools/look_harness.py <map> [<map> ...] [--times dawn,noon,golden,dusk,night] [--cams ...] [--no-troops]
                                 [--compare <mapA> <mapB>] [--copy-to <checkout>] [--no-extra]

    <map>      a key of MAPS below (lookmine, valley): the level, the point the cameras look at, the way they look
    --compare  no game: the side-by-side contact sheets of two maps already shot
    --no-extra leave out a map's own extra cameras (MAPS[...]["extra"]: Highcliff's concept view and low 300 m view)

Six cameras (CAMS): the oblique RTS view from 40, 120, 300 and 500 m, the shallow battle view, eye level.
Five times of day through the game's own day and night (`vl.Time dawn | noon | golden | dusk | night`, the cycle held).
About 200 troops of two sides (120 swordsmen, 80 archers) meet at the cameras' point in every block of shots, so the
RTS views are judged with units on screen and a battle running; no fog of war, no interface.
The frame's cost is read at the 300 m view at noon with the battle on (`vl.Perf`, six readings a second apart), in a
plain match (no Test World: its own armies fight where they like) after a warm-up block. Read it with nothing else
running: a cook or a package on the same machine made one reading thirty times too slow (7 Dec 2026).

Out (Saved/Screenshots/VL/harness/ of the project the script runs from):
    <map>_<cam>_<time>.png        the thirty pictures
    <map>_sheet.png               their contact sheet: a row a camera, a column a time
    <mapA>_vs_<mapB>_<time>.png   side by side: a row a camera, the two maps
    <map>_perf.json               fps and the game, draw and GPU milliseconds at the 300 m view
THE GATE is the RTS rows (rts40 .. rts500, battle): a look passes when they read at least as well as today's map
beside them. Eye level is a bonus.
"""
import json
import math
import os
import re
import shutil
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "Tools"))
import vl_env  # noqa: E402

OUT = os.path.join(ROOT, "Saved", "Screenshots", "VL", "harness")
SHOTS = os.path.join(ROOT, "Saved", "Screenshots", "VL")
# focus: the point looked at (metres, +Y north, z the ground there); bearing: the way the cameras look (clockwise from north)
MAPS = dict(
    # (park: where the player's own unit is put first, out of the battle: a hero who is struck takes the camera back)
    lookmine=dict(url="/Game/Maps/L_LookMine?Match=1?Difficulty=0", focus=(0.0, 22.0, 0.0), bearing=0.0, park=(-48.0, 88.0)),
    # Valley V2: the redesign's slice (the south-west: quarry, base, bridge) and its untouched mirror in the north-east
    valley2=dict(url="/Game/Maps/L_ValleyV2?Match=1?Difficulty=0", focus=(-200.0, -92.0, 8.75), bearing=0.0),
    valley2s=dict(url="/Game/Maps/L_ValleyV2_Slice?Match=1?Difficulty=0", focus=(-200.0, -92.0, 8.75), bearing=0.0),       # (the slice's trial copy of the level)
    valley2sne=dict(url="/Game/Maps/L_ValleyV2_Slice?Match=1?Difficulty=0", focus=(200.0, 104.0, 15.88), bearing=180.0),
    valley2ne=dict(url="/Game/Maps/L_ValleyV2?Match=1?Difficulty=0", focus=(200.0, 104.0, 15.88), bearing=180.0),
    valley=dict(url="/Game/Maps/L_Valley?Match=1?Difficulty=0?TestWorld=1", focus=(18.0, -262.0, 43.0), bearing=20.0),
    valleyp=dict(url="/Game/Maps/L_Valley?Match=1?Difficulty=0", focus=(18.0, -262.0, 43.0), bearing=20.0),      # (the Valley in a plain match: the frame's yardstick)
    # Highcliff Reach: the terrace over the river's north stem, looking north-north-east to the lake, the falls and the mountain wall (park: a meadow by the river: the hero is dropped from 22 m)
    # Baal-Perazim: the middle of the island looking north to the twin peaks; concept: the owner's picture's view (from over
    # the sea in the south); home / south: the 300 m view of each base; bridge, falls: the long bridge and the great fall
    perazim=dict(url="/Game/Maps/L_Perazim?Match=1?Difficulty=0", focus=(30.0, 40.0, 8.0), bearing=0.0, park=(60.0, -120.0),
                 extra=dict(concept=((10.0, -20.0, 10.0), 0.0, 900.0, 44.0, 44.0), home=((-34.0, 214.0, 36.0), 0.0, 300.0, 52.0, 50.0),
                            south=((-36.0, -238.0, 7.0), 0.0, 300.0, 52.0, 50.0), bridge=((66.0, 190.0, 36.0), 20.0, 110.0, 28.0, 50.0),
                            falls=((84.0, 132.0, 14.0), 10.0, 70.0, 22.0, 55.0))),
    highcliff=dict(url="/Game/Maps/L_Highcliff?Match=1?Difficulty=0", focus=(-20.0, 130.0, 19.0), bearing=20.0, park=(-112.0, -18.0),
                   # (beside the gate: the whole valley as the concept sees it, from over the sea, and the Battlefield camera's
                   # far zoom, 30.5 degrees down, toward the mountains)
                   extra=dict(concept=((30.0, 30.0, 10.0), 45.0, 720.0, 24.0, 55.0), low300=((-20.0, 130.0, 19.0), 20.0, 300.0, 30.5, 50.0))),
)
# name: (distance from the focus in metres, degrees looked down, field of view)
CAMS = dict(rts40=(40.0, 38.0, 50.0), rts120=(120.0, 45.0, 50.0), rts300=(300.0, 52.0, 50.0), rts500=(500.0, 60.0, 50.0),
            battle=(24.0, 13.0, 55.0), eye=(15.0, 0.0, 75.0))
TIMES = ["dawn", "noon", "golden", "dusk", "night"]


def view(m, cam):
    if cam in CAMS:
        d, down, fov = CAMS[cam]
        fx, fy, fz = m["focus"]
        bearing = m["bearing"]
    else:                                                    # (a map's own extra camera: its own focus and bearing)
        (fx, fy, fz), bearing, d, down, fov = m["extra"][cam]
    b = math.radians(bearing)
    if cam == "eye":
        x, y, z, pitch = fx - math.sin(b) * d, fy - math.cos(b) * d, fz + 1.7, 0.0
    else:
        p = math.radians(down)
        x, y, z, pitch = fx - math.sin(b) * math.cos(p) * d, fy - math.cos(b) * math.cos(p) * d, fz + math.sin(p) * d, -down
    return "vl.View free %.0f %.0f %.0f %.2f %.2f %.0f" % (x * 100, -y * 100, z * 100, pitch, bearing - 90.0, fov)


def troops(m):
    """Two sides, 100 each, 16 m apart across the focus, facing each other."""
    fx, fy, _ = m["focus"]
    b = math.radians(m["bearing"] + 90.0)
    out = []
    for team, sign in ((0, -1.0), (1, 1.0)):
        x, y = fx + math.sin(b) * 8.0 * sign, fy + math.cos(b) * 8.0 * sign
        yaw = 180.0 if sign > 0 else 0.0
        out.append("vl.SpawnTeam Swordsman %d %.0f %.0f 60 %.0f" % (team, x * 100, -y * 100, yaw))
        out.append("vl.SpawnTeam Archer %d %.0f %.0f 40 %.0f" % (team, (x + math.sin(b) * 6.0 * sign) * 100, -(y + math.cos(b) * 6.0 * sign) * 100, yaw))
    return out


class Game:
    def __init__(self, url, tag):
        saved = os.path.join(ROOT, "Saved")
        os.makedirs(os.path.join(saved, "Logs"), exist_ok=True)
        self.inbox = os.path.join(saved, "VL_%s.txt" % tag)
        self.log = os.path.join(saved, "Logs", tag + ".log")
        for p in (self.inbox, self.log):
            if os.path.exists(p):
                os.remove(p)
        self.proc = subprocess.Popen([vl_env.editor_binary(), vl_env.PROJECT, url, "-game", "-windowed", "-ResX=1672", "-ResY=941", "-nosplash", "-unattended",
                                      "-nosound", "-abslog=" + self.log, "-VLInbox=" + os.path.basename(self.inbox)])

    def send(self, lines, timeout=120.0):
        with open(self.inbox + ".tmp", "w") as f:
            f.write("\n".join(lines) + "\n")
        os.replace(self.inbox + ".tmp", self.inbox)
        end = time.time() + timeout
        while os.path.exists(self.inbox) and time.time() < end and self.proc.poll() is None:
            time.sleep(0.1)

    def logged(self, pattern):
        if not os.path.exists(self.log):
            return []
        with open(self.log, encoding="utf-8", errors="replace") as f:
            return [l.rstrip() for l in f if re.search(pattern, l)]

    def up(self, timeout=1800):
        end = time.time() + timeout
        while not self.logged("GRID built") and time.time() < end and self.proc.poll() is None:
            time.sleep(1.0)
        return bool(self.logged("GRID built"))

    def shot(self, name):
        src = os.path.join(SHOTS, name + ".png")
        if os.path.exists(src):
            os.remove(src)
        self.send(["vl.Shot " + name])
        end = time.time() + 40
        while not os.path.exists(src) and time.time() < end:
            time.sleep(0.1)
        time.sleep(0.6)
        if os.path.exists(src):
            os.makedirs(OUT, exist_ok=True)
            shutil.move(src, os.path.join(OUT, name + ".png"))
            return True
        return False

    def quit(self):
        if self.proc.poll() is None:
            self.send(["quit"], 15)
            try:
                self.proc.wait(40)
            except Exception:
                self.proc.kill()


def run(key, times, cams, with_troops, extra=True):
    m = MAPS[key]
    g = Game(m["url"], "harness_" + key)
    perf = {}
    try:
        if not g.up():
            print("%s did not come up (%s)" % (key, g.log))
            return 1
        time.sleep(10)
        g.send(["ShowHUD", "vl.Fog 0", "vl.Time scale 0"] + (["vl.Teleport %.0f %.0f 2200" % (m["park"][0] * 100, -m["park"][1] * 100)] if m.get("park") else []) + [view(m, cams[0])])
        # a warm-up block first: the first minute after loading reads several times too slow (shaders, Nanite, Lumen and the
        # shadow maps fill), and the frame's cost was once read in it
        g.send(["vl.Time " + times[0], view(m, "rts300")])
        time.sleep(45)
        for ti, t in enumerate(times):
            g.send(["vl.Time " + t] + (troops(m) if with_troops else []) + [view(m, cams[0])])
            time.sleep(24 if ti == 0 else 14)                  # (Lumen, the shadows and the sky settle; the two sides meet)
            for c in cams + [k for k in m.get("extra", {}) if extra]:
                g.send([view(m, c)])
                time.sleep(7)
                if not g.shot("%s_%s_%s" % (key, c, t)):
                    print("no picture: %s %s %s" % (key, c, t))
                if c == "rts300" and t == "noon":
                    n0 = len(g.logged(r"LogSovereignRealms: perf:"))
                    for _ in range(6):
                        g.send(["vl.Perf"])
                        time.sleep(1.0)
                    rows = [[float(v) for v in re.findall(r"([\d.]+) (?:fps|ms)", l)] for l in g.logged(r"LogSovereignRealms: perf:")[n0:]]
                    if rows:
                        avg = [sum(r[i] for r in rows) / len(rows) for i in range(5)]
                        perf = dict(map=key, view="rts300 noon, battle on", fps=round(avg[0], 1), frame_ms=round(avg[1], 2), game_ms=round(avg[2], 2),
                                    draw_ms=round(avg[3], 2), gpu_ms=round(avg[4], 2), readings=len(rows))
            g.send(["vl.Units"])
        with open(os.path.join(OUT, key + "_perf.json"), "w") as f:
            json.dump(perf, f, indent=1)
        print("%s perf: %s" % (key, perf))
    finally:
        g.quit()
    sheet(key, times, cams + [k for k in m.get("extra", {}) if extra])
    return 0


def _label(img, text):
    from PIL import ImageDraw
    d = ImageDraw.Draw(img)
    d.rectangle([0, 0, 8 + 7 * len(text), 16], fill=(0, 0, 0))
    d.text((4, 2), text, fill=(255, 255, 255))


def sheet(key, times, cams, w=640):
    from PIL import Image
    h = int(w * 941 / 1672)
    out = Image.new("RGB", (len(times) * (w + 4), len(cams) * (h + 4)), (16, 16, 16))
    for r, c in enumerate(cams):
        for q, t in enumerate(times):
            p = os.path.join(OUT, "%s_%s_%s.png" % (key, c, t))
            if os.path.exists(p):
                im = Image.open(p).convert("RGB").resize((w, h), Image.LANCZOS)
                _label(im, "%s %s %s" % (key, c, t))
                out.paste(im, (q * (w + 4), r * (h + 4)))
    out.save(os.path.join(OUT, key + "_sheet.png"))
    print(os.path.join(OUT, key + "_sheet.png"))


def compare(a, b, times, cams, w=836):
    from PIL import Image
    h = int(w * 941 / 1672)
    for t in times:
        out = Image.new("RGB", (2 * (w + 4), len(cams) * (h + 4)), (16, 16, 16))
        for r, c in enumerate(cams):
            for q, key in enumerate((a, b)):
                p = os.path.join(OUT, "%s_%s_%s.png" % (key, c, t))
                if os.path.exists(p):
                    im = Image.open(p).convert("RGB").resize((w, h), Image.LANCZOS)
                    _label(im, "%s %s %s" % (key, c, t))
                    out.paste(im, (q * (w + 4), r * (h + 4)))
        out.save(os.path.join(OUT, "%s_vs_%s_%s.png" % (a, b, t)))
        print(os.path.join(OUT, "%s_vs_%s_%s.png" % (a, b, t)))


def main(argv):
    def opt(name, default):
        return argv[argv.index(name) + 1].split(",") if name in argv else default

    times, cams = opt("--times", TIMES), opt("--cams", list(CAMS))
    copy_to = argv[argv.index("--copy-to") + 1] if "--copy-to" in argv else None
    if "--compare" in argv:
        i = argv.index("--compare")
        compare(argv[i + 1], argv[i + 2], times, cams)
    else:
        skip = set()
        for name in ("--times", "--cams", "--copy-to"):
            if name in argv:
                skip.add(argv[argv.index(name) + 1])
        for key in [a for a in argv if not a.startswith("--") and a not in skip]:
            if run(key, times, cams, "--no-troops" not in argv, "--no-extra" not in argv):
                return 1
    if copy_to:
        dst = os.path.join(copy_to, "Saved", "Screenshots", "VL", "harness")
        os.makedirs(dst, exist_ok=True)
        for f in os.listdir(OUT):
            shutil.copy2(os.path.join(OUT, f), dst)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
