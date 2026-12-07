#!/usr/bin/env python3
"""The screenshots of L_ValleyV2 (Lanternwick Falls) from the game itself (the editor binary with -game):

    python Tools/valley2_shots.py [name ...]     -> Saved/Screenshots/VL/valley2_<name>.png
    python Tools/valley2_shots.py --compare      the top view beside the owner's concept: valley2_vs_concept.png
    python Tools/valley2_shots.py --smoke        the level comes up as a battle, six swordsmen walk from the player's
                                                 start into the west quarry (pictures on the way and at the end)

top is the concept's view (the plan's CAM in valley2.json: high over the south edge); the rest look at places of the
plan (metres, +Y north). The counterpart of Tools/valley_shots.py (V1), whose Game it uses.
"""
import json
import os
import re
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "Tools"))
from valley_shots import Game, command, SHOTS  # noqa: E402

URL = "/Game/Maps/L_ValleyV2?Match=1?Difficulty=0"
CONCEPT = os.environ.get("VALLEY2_CONCEPT", os.path.join(ROOT, "References", "UE59", "valley2_concept.png"))
L = json.load(open(os.path.join(ROOT, "SourceArt", "valley2.json")))
_c = L["camera"]
VIEWS = dict(
    top=tuple(_c["pos"]) + tuple(_c["target"]) + (_c["hfov"],),
    plan=(0.0, -0.5, 900.0, 0.0, 0.0, 0.0, 42.0),                   # straight down, north up
    falls=(-18.0, 78.0, 46.0, -55.0, 182.0, 15.0, 50.0),            # the waterfall and the lake
    falls_close=(-70.0, 128.0, 20.0, -55.0, 186.0, 16.0, 55.0),
    quarry=(-196.0, -78.0, 46.0, -243.0, -16.0, 8.0, 50.0),         # the west quarry
    quarry_e=(280.0, -40.0, 50.0, 236.0, 18.0, 11.0, 50.0),
    island=(-20.0, -175.0, 90.0, 5.0, -5.0, 12.0, 50.0),            # the island's knoll and ruins
    base=(-130.0, -262.0, 80.0, -214.0, -164.0, 6.0, 50.0),         # the south-west base
    base1=(300.0, 80.0, 90.0, 214.0, 176.0, 18.0, 50.0),            # the north-east base
    bridge=(-84.0, -128.0, 24.0, -112.0, -93.0, 7.0, 50.0),         # the west bridge
    bridge_n=(-40.0, 62.0, 30.0, -13.0, 101.0, 10.0, 50.0),
    cliffs=(-120.0, -20.0, 70.0, -220.0, 70.0, 14.0, 50.0),         # the north-west terraces and their ruins
    rts=(-110.0, -250.0, 170.0, -40.0, -60.0, 6.0, 40.0),           # the overview's angle over the island
    south=(60.0, -210.0, 40.0, 0.0, -330.0, 2.0, 55.0),             # where the river leaves through the forest
    gorge=(-40.0, 215.0, 60.0, -100.0, 285.0, 24.0, 55.0),          # the stream above the falls
)


def compare(top, out):
    from PIL import Image
    ref = Image.open(CONCEPT).convert("RGB")
    got = Image.open(top).convert("RGB").resize(ref.size)
    img = Image.new("RGB", (ref.width * 2 + 12, ref.height), (20, 20, 20))
    img.paste(got, (0, 0))
    img.paste(ref, (ref.width + 12, 0))
    img.save(out)
    return out


def smoke():
    g = Game(url=URL, tag="valley2_smoke")
    try:
        if not g.up():
            print("the level did not come up (see %s)" % g.log)
            return 1
        time.sleep(10)
        sx, sy = [m for m in L["markers"] if m["tag"] == "TeamStart:0"][0]["pos"][:2]
        qx, qy = [m for m in L["markers"] if m["tag"] == "QuarryWest"][0]["pos"][:2]
        g.send(["ShowHUD", "vl.Fog 0", "vl.Spawn Swordsman %.0f %.0f 6" % ((sx + 12.0) * 100, -(sy + 6.0) * 100), command((-150.0, -230.0, 150.0, -225.0, -90.0, 6.0, 50.0))])
        time.sleep(4)
        g.send(["vl.Order troops %.0f %.0f run" % (qx * 100, -qy * 100)])
        for i, wait in enumerate((30, 30, 30)):
            time.sleep(wait)
            if i == 1:
                g.send([command(VIEWS["quarry"])])
                time.sleep(3)
            print(g.shot("valley2_smoke_%d" % (i + 1)))
        g.send(["vl.Orders"])
        time.sleep(2)
        for l in g.logged(r"LogSovereignRealms.*(GRID built|GRID trap|battle: playing|order|Order|Swordsman)")[-16:]:
            print(re.sub(r"^\[[^\]]*\]\[[ \d]*\]", "", l)[:260])
    finally:
        g.quit()
    return 0


def main(argv):
    if "--smoke" in argv:
        return smoke()
    do_compare = "--compare" in argv
    warm = 60.0 if "--warm" in argv else 14.0
    names = [a for a in argv if not a.startswith("--")] or (["top"] if do_compare else list(VIEWS))
    g = Game(url=URL, tag="valley2_shots")
    try:
        if not g.up():
            print("the level did not come up (see %s)" % g.log)
            return 1
        time.sleep(8)
        g.send(["ShowHUD", "vl.Fog 0", command(VIEWS[names[0]])])
        time.sleep(warm)
        for n in names:
            g.send([command(VIEWS[n])])
            time.sleep(7)
            print(g.shot("valley2_" + n) or "no screenshot: " + n)
        for l in g.logged(r"LogSovereignRealms.*(GRID built|GRID trap|level collision|AI map|Warning|Error)")[:30]:
            print(re.sub(r"^\[[^\]]*\]\[[ \d]*\]", "", l)[:300])
    finally:
        g.quit()
    if do_compare:
        print(compare(os.path.join(SHOTS, "valley2_top.png"), os.path.join(SHOTS, "valley2_vs_concept.png")))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
