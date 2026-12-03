#!/usr/bin/env python3
"""The screenshots of L_Valley from the game itself (the editor binary with -game; no open editor needed):

    python Tools/valley_shots.py [name ...]        -> Saved/Screenshots/VL/valley_<name>.png
    python Tools/valley_shots.py --compare         the hero view beside the reference: valley_vs_reference.png

hero is the view of References/UE59/valley_reference.png (Tools/blender/valley_cam.py); rts the usual overview's
angle over the bridge; wide the whole map; the rest look at places of the plan (metres, +Y north).
"""
import math
import os
import re
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "Tools"))
sys.path.insert(0, os.path.join(ROOT, "Tools", "blender"))
import valley_cam as CAM  # noqa: E402
import vl_env  # noqa: E402

SHOTS = os.path.join(ROOT, "Saved", "Screenshots", "VL")
VIEWS = dict(
    hero="hero",
    rts=(-110.0, -280.0, 170.0, 20.0, -90.0, 6.0, 40.0),            # the overview's angle, from the south-west over the bridge
    wide=(-520.0, -820.0, 760.0, 0.0, 0.0, 20.0, 42.0),             # the whole map
    plan=(0.0, -0.5, 930.0, 0.0, 0.0, 0.0, 40.0),                   # straight down, north up
    village=(40.0, -120.0, 46.0, -50.0, -50.0, 28.0, 50.0),         # the hill's village from over the bridge
    bridge=(52.0, -62.0, 14.0, 18.0, -89.0, 4.0, 55.0),             # the bridge from upstream
    meadow=(-10.0, -292.0, 46.0, 14.0, -264.0, 43.0, 60.0),         # the flower meadow and its path
    town0=(-130.0, -130.0, 100.0, -230.0, -30.0, 40.0, 55.0),
    town1=(130.0, -330.0, 100.0, 240.0, -235.0, 42.0, 55.0),
    mine=(140.0, 110.0, 50.0, 165.0, 206.0, 34.0, 55.0),            # the neutral mine in the right hillside
    north=(10.0, -60.0, 90.0, 80.0, 220.0, 16.0, 60.0),             # up the valley
    path=(-8.0, -296.0, 47.0, 18.0, -262.0, 43.0, 60.0),            # close: the meadow's path under the camera, its slab steps
    slabs=(62.0, -196.0, 33.0, 42.0, -168.0, 14.0, 55.0),           # close: the open slope down to the bridge in half and quarter slabs
    townedge=(-135.0, -62.0, 47.0, -165.0, -32.0, 40.0, 55.0),      # where the town's flat meets the hills
    hillpath=(30.0, -120.0, 30.0, -10.0, -95.0, 14.0, 55.0),        # the path up the village hill
    # the map's edges, where the playable ground meets the lands round it: low oblique from inside, each edge and corner
    edge_w=(-268.0, -150.0, 58.0, -324.0, -100.0, 46.0, 55.0),
    edge_e=(264.0, -100.0, 68.0, 324.0, -50.0, 56.0, 55.0),
    edge_s=(60.0, -264.0, 58.0, 100.0, -324.0, 45.0, 55.0),
    edge_n=(40.0, 262.0, 58.0, 90.0, 324.0, 45.0, 55.0),
    corner_sw=(-262.0, -262.0, 60.0, -322.0, -322.0, 44.0, 55.0),
    corner_se=(262.0, -262.0, 60.0, 322.0, -322.0, 43.0, 55.0),
    corner_nw=(-262.0, 262.0, 76.0, -322.0, 322.0, 60.0, 55.0),
    corner_ne=(262.0, 262.0, 106.0, 322.0, 322.0, 90.0, 55.0),
    edge_high=(-225.0, -60.0, 125.0, -322.0, 0.0, 45.0, 50.0),        # high over the west edge (the owner's first picture)
    # the paths' embankments: high oblique over the stretches that stand above (or cut into) the ground
    causeway_hill=(22.0, -28.0, 48.0, -14.0, -60.0, 8.0, 55.0),
    causeway_east=(95.0, -145.0, 58.0, 50.0, -168.0, 22.0, 55.0),
    causeway_north=(150.0, 160.0, 70.0, 140.0, 200.0, 30.0, 55.0),
    # the towns from above (their relief, lanes, copses and landmarks), the meadow's cover from a high oblique
    town0_top=(-215.0, -145.0, 175.0, -215.0, -30.0, 40.0, 55.0),
    town1_top=(225.0, -350.0, 175.0, 225.0, -235.0, 42.0, 55.0),
    meadow_high=(75.0, -315.0, 95.0, 15.0, -245.0, 38.0, 50.0),
    feather=(-25.0, -205.0, 80.0, 25.0, -255.0, 38.0, 50.0),          # the meadow's fringe over its brow and the path (the owner's angle)
)


def command(v):
    if v == "hero":
        return "vl.View free %.0f %.0f %.0f %.2f %.2f %.1f" % CAM.ue_view()
    if isinstance(v, str):
        return "vl.View " + v
    cx, cy, cz, tx, ty, tz, fov = v
    dx, dy = tx - cx, ty - cy
    return "vl.View free %.0f %.0f %.0f %.1f %.1f %.0f" % (cx * 100, -cy * 100, cz * 100, math.degrees(math.atan2(tz - cz, math.hypot(dx, dy))),
                                                             math.degrees(math.atan2(-dy, dx)), fov)


class Game:
    def __init__(self, url="/Game/Maps/L_Valley?Match=1?Difficulty=0", tag="valley_shots", extra=()):
        saved = os.path.join(ROOT, "Saved")
        self.inbox = os.path.join(saved, "VL_%s.txt" % tag)
        self.log = os.path.join(saved, "Logs", tag + ".log")
        for p in (self.inbox, self.log):
            if os.path.exists(p):
                os.remove(p)
        self.proc = subprocess.Popen([vl_env.editor_binary(), vl_env.PROJECT, url, "-game", "-windowed", "-ResX=1672", "-ResY=941", "-nosplash", "-unattended",
                                      "-nosound", "-abslog=" + self.log, "-VLInbox=" + os.path.basename(self.inbox)] + list(extra))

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

    def up(self, timeout=1200):
        end = time.time() + timeout
        while not self.logged("GRID built") and time.time() < end and self.proc.poll() is None:
            time.sleep(1.0)
        return bool(self.logged("GRID built"))

    def shot(self, name, wait=6.0):
        path = os.path.join(SHOTS, name + ".png")
        if os.path.exists(path):
            os.remove(path)
        self.send(["vl.Shot " + name])
        end = time.time() + 30
        while not os.path.exists(path) and time.time() < end:
            time.sleep(0.1)
        return path if os.path.exists(path) else None

    def quit(self):
        if self.proc.poll() is None:
            self.send(["quit"], 15)
            try:
                self.proc.wait(30)
            except Exception:
                self.proc.kill()


def compare(hero, out):
    from PIL import Image
    ref = Image.open(os.path.join(ROOT, "References", "UE59", "valley_reference.png")).convert("RGB")
    got = Image.open(hero).convert("RGB").resize(ref.size)
    img = Image.new("RGB", (ref.width * 2 + 12, ref.height), (20, 20, 20))
    img.paste(got, (0, 0))
    img.paste(ref, (ref.width + 12, 0))
    os.makedirs(os.path.dirname(out), exist_ok=True)
    img.save(out)
    return out


def smoke():
    """Units walk the path and the bridge: six swordsmen put on the meadow's path under the camera are ordered to the top
    of the village hill (down the east bank, over the bridge, up the switchbacks); pictures over the bridge on the way,
    and where the log says they stand at the end."""
    g = Game(tag="valley_smoke")
    try:
        if not g.up():
            print("the level did not come up (see %s)" % g.log)
            return 1
        time.sleep(10)
        g.send(["ShowHUD", "vl.Fog 0", "vl.Spawn Swordsman 2690 24000 6", command((70.0, -190.0, 80.0, 16.0, -95.0, 4.0, 50.0))])
        time.sleep(4)
        g.send(["vl.Order troops -5150 -700 run"])
        for i, wait in enumerate((45, 40, 40, 50)):
            time.sleep(wait)
            if i == 2:
                g.send([command((-10.0, -120.0, 90.0, -45.0, -30.0, 30.0, 50.0))])       # (the hill's path)
                time.sleep(3)
            print(g.shot("valley_smoke_%d" % (i + 1)))
        g.send(["vl.Orders"])
        time.sleep(2)
        for l in g.logged(r"LogSovereignRealms.*(order|Order|Swordsman)")[-14:]:
            print(re.sub(r"^\[[^\]]*\]\[[ \d]*\]", "", l)[:260])
    finally:
        g.quit()
    return 0


def main(argv):
    if "--smoke" in argv:
        return smoke()
    do_compare = "--compare" in argv
    warm = 60.0 if "--warm" in argv else 14.0
    names = [a for a in argv if not a.startswith("--")] or (["hero"] if do_compare else list(VIEWS))
    g = Game()
    try:
        if not g.up():
            print("the level did not come up (see %s)" % g.log)
            return 1
        time.sleep(8)
        g.send(["ShowHUD", "vl.Fog 0", command(VIEWS[names[0]])])
        time.sleep(warm)                                              # (Lumen, the shadows and the distance fields settle)
        for n in names:
            g.send([command(VIEWS[n])])
            time.sleep(7)
            print(g.shot("valley_" + n) or "no screenshot: " + n)
        for l in g.logged(r"LogSovereignRealms.*(GRID built|level collision|AI map|Warning|Error)")[:30]:
            print(re.sub(r"^\[[^\]]*\]\[[ \d]*\]", "", l)[:300])
    finally:
        g.quit()
    if do_compare:
        print(compare(os.path.join(SHOTS, "valley_hero.png"), r"C:\Dev\SR-batch-1202\ue59\shots\valley_vs_reference.png"))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
