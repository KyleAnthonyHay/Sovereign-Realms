#!/usr/bin/env python3
"""The second-generation maps' water from the game itself (the editor binary with -game; Docs/UE59/WATER_GEN2.md):

    python Tools/water2_probe.py valley2 | highcliff | valley [name ...] [--wade] [--time noon|golden|night] [--stat]

Pictures of the map's water (Saved/Screenshots/VL/water2_<map>_<name>.png): the RTS view of the coast and the river, the
shallows and the bed close up, a fall. Without names: all of the map's views.
--wade   a platoon of the player's swordsmen is sent through the river (the map's ford: FORD below) and pictures are
         taken as they wade: from the RTS camera, from the battle camera and close up; vl.Water2Info says what was drawn.
--stat   the frame at the RTS view over the ford while they wade, with vl.Water2 1 and 0 (stat unit's numbers in the log).
A worktree runs it with its Content junctioned (the tools' ROOT is the worktree: its own binaries, inbox and log).
"""
import os
import re
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "Tools"))
from valley_shots import Game, command, SHOTS  # noqa: E402

MAPS = dict(
    valley2=dict(
        url="/Game/Maps/L_ValleyV2?Match=1?Difficulty=0",
        views=dict(
            rts=(-110.0, -250.0, 170.0, -40.0, -60.0, 6.0, 40.0),            # the overview's angle over the island and both arms
            rts_lake=(-30.0, 20.0, 120.0, -45.0, 150.0, 10.0, 40.0),        # the lake, the falls, the stem
            falls=(-70.0, 128.0, 20.0, -55.0, 186.0, 16.0, 55.0),           # the great waterfall, its plunge pool
            lakeshore=(-88.0, 126.0, 13.5, -82.0, 141.0, 9.8, 50.0),        # the lake's wading strip and the drop, close
            river=(-84.0, -128.0, 24.0, -112.0, -93.0, 7.0, 50.0),          # the west arm at its bridge
            shallows=(-124.0, -70.0, 11.0, -136.0, -60.0, 6.6, 55.0),       # the west arm's bed, close
            rapid=(-128.0, 6.0, 14.0, -134.0, -14.0, 7.5, 55.0),            # a fall of the west arm
        ),
        ford=dict(a=(-137.0, -86.0), b=(-108.0, -74.0), rts=(-150.0, -170.0, 110.0, -122.0, -80.0, 6.0, 40.0), battle=(-146.0, -106.0, 24.0, -122.0, -80.0, 6.5, 50.0),
                  close=(-130.0, -90.0, 9.5, -122.0, -80.0, 6.4, 60.0)),
    ),
    highcliff=dict(
        url="/Game/Maps/L_Highcliff?Match=1?Difficulty=0",
        views=dict(
            rts_coast=(-140.0, -10.0, 140.0, -200.0, -116.0, 0.0, 40.0),    # the west beach, the sea cliffs
            rts_river=(40.0, -160.0, 150.0, -10.0, 0.0, 6.0, 40.0),         # the arms round Keep Rock, the bridges
            beach=(-198.9, -108.5, 3.3, -201.6, -114.0, 0.1, 65.0),         # the wading strip and the drop, close (standing on the beach)
            seabed=(-188.0, -92.0, 22.0, -206.0, -124.0, 0.0, 50.0),        # shallow to deep off the beach
            mouth=(-170.0, -250.0, 60.0, -215.0, -215.0, 0.0, 50.0),        # the river's mouth
            river=(-70.0, -40.0, 30.0, -40.0, -8.0, 9.0, 50.0),             # the west arm
            lake=(110.0, 110.0, 70.0, 165.0, 190.0, 16.0, 50.0),            # the mountain lake and its falls
        ),
        ford=dict(a=(-139.0, -121.0), b=(-121.0, -139.0), rts=(-190.0, -250.0, 110.0, -130.0, -130.0, 3.0, 40.0), battle=(-162.0, -168.0, 26.0, -130.0, -130.0, 3.5, 50.0),
                  close=(-141.0, -142.0, 8.0, -130.0, -130.0, 3.5, 60.0)),
        # (the beach: sent into the sea, they stop at the wading strip's edge, a metre out)
        beach=dict(a=(-198.6, -107.9), b=(-205.0, -121.0), rts=(-150.0, -40.0, 90.0, -201.0, -114.0, 0.0, 40.0), battle=(-197.6, -105.9, 5.2, -201.6, -114.0, 0.2, 60.0),
                   close=(-198.9, -108.5, 3.3, -201.6, -114.0, 0.1, 65.0)),
    ),
)
# Lanternwick Vale (generation 2 since the map refresh of 10 Dec 2026): its one stream, waded from bank to bank
MAPS["valley"] = dict(
    url="/Game/Maps/L_Valley?Match=1?Difficulty=0",
    views=dict(
        rts=(-110.0, -280.0, 170.0, 20.0, -90.0, 6.0, 40.0),                # the overview's angle over the wooden bridge
        bridge=(52.0, -62.0, 14.0, 18.0, -89.0, 4.0, 55.0),                 # the wooden bridge from upstream
        shallows=(-2.0, -100.0, 7.5, 5.0, -111.0, 2.6, 55.0),               # the bed below the bridge, close
        rapid=(26.0, -52.0, 12.0, 34.0, -63.0, 4.4, 55.0),                  # two of the stream's half-metre steps above the bridge
        north=(70.0, 150.0, 40.0, 97.0, 191.0, 13.0, 50.0),                 # the north bridge and the stream under it
        south=(-60.0, -230.0, 60.0, -22.0, -160.0, 1.0, 45.0),              # the stream leaving the map
    ),
    ford=dict(a=(-10.0, -108.0), b=(18.0, -120.0), rts=(-40.0, -190.0, 110.0, 2.0, -114.0, 3.0, 40.0), battle=(-18.0, -140.0, 24.0, 2.0, -114.0, 3.5, 50.0),
              close=(-6.0, -124.0, 8.0, 2.0, -114.0, 3.0, 60.0)),
)
TIMES = dict(noon="vl.DayNight time 0.5", golden="vl.DayNight time 0.78", night="vl.DayNight time 0.02")


def main(argv):
    name = next((a for a in argv if a in MAPS), "valley2")
    M = MAPS[name]
    names = [a for a in argv if not a.startswith("--") and a not in MAPS and a not in TIMES and "=" not in a] or list(M["views"])
    extra = ["-dpcvars=" + argv[argv.index("--cvars") + 1]] if "--cvars" in argv else []        # --cvars vl.Water2.Fluids=0,...
    g = Game(url=M["url"], tag="water2_" + name, extra=extra)
    out = []
    try:
        if not g.up():
            print("the level did not come up (see %s)" % g.log)
            return 1
        time.sleep(8)
        first = ["ShowHUD", "vl.Fog 0", command(M["views"][names[0]] if names[0] in M["views"] else M["ford"]["rts"])]
        if "--time" in argv:
            first.append(TIMES[argv[argv.index("--time") + 1]])
        g.send(first)
        time.sleep(16.0)
        if "--wade" not in argv or "--views" in argv or len(names) < len(M["views"]):
            for n in names:
                if n in M["views"]:
                    g.send([command(M["views"][n])])
                    time.sleep(7)
                    out.append(g.shot("water2_%s_%s" % (name, n)) or "no screenshot: " + n)
        if "--wade" in argv:
            F = M["beach"] if "--beach" in argv else M["ford"]
            tagw = "beach" if "--beach" in argv else "wade"
            (ax, ay), (bx, by) = F["a"], F["b"]
            # twelve swordsmen put on the near bank, sent to the far one and back
            g.send(["vl.AIForce 1 off", "vl.Spawn Swordsman %.0f %.0f 12" % (ax * 100, -ay * 100), command(F["rts"])])
            time.sleep(3)
            g.send(["vl.Order swordsmen %.0f %.0f run" % (bx * 100, -by * 100)])
            time.sleep(5.0)
            out.append(g.shot("water2_%s_%s_rts" % (name, tagw)) or "no screenshot: wade_rts")
            g.send([command(F["battle"])])
            time.sleep(2.5)
            out.append(g.shot("water2_%s_%s_battle" % (name, tagw)) or "no screenshot: wade_battle")
            g.send(["vl.Order swordsmen %.0f %.0f run" % (ax * 100, -ay * 100), command(F["close"])])
            for k in (1, 2, 3):                 # (the platoon comes back through the close view: three moments of it)
                time.sleep(1.6)
                out.append(g.shot("water2_%s_%s_close%d" % (name, tagw, k)) or "no screenshot")
                g.send(["vl.Water2Info"])
            time.sleep(1.0)
            out.append(g.shot("water2_%s_%s_close" % (name, tagw)) or "no screenshot: wade_close")
            g.send(["vl.Water2Info", "vl.WaterFX wade"])
            time.sleep(1.0)
            if "--stat" in argv:
                # the frame while they wade: the RTS view with the effects on and off, the close view with the simulations on and off
                k = 0
                for view, cmds in (("rts", ["vl.Water2 1"]), ("rts", ["vl.Water2 0"]), ("close", ["vl.Water2 1", "vl.Water2.Fluids 2"]), ("close", ["vl.Water2.Fluids 0"])):
                    k += 1
                    g.send(cmds + [command(F[view]), "vl.Order swordsmen %.0f %.0f run" % ((bx, ax)[k % 2] * 100, -(by, ay)[k % 2] * 100)])
                    time.sleep(7.0)
                    g.send(["vl.Perf", "vl.Water2Info"])
                    time.sleep(1.0)
        if "--lines" in argv:                   # the same view with the game's shore map on and off (the foam it draws; the contact line stays)
            g.send([command(M["ford"]["battle"]), "vl.Water.Depth 1"])
            time.sleep(4)
            out.append(g.shot("water2_%s_lines_on" % name) or "no screenshot")
            g.send(["vl.Water.Depth 0"])
            time.sleep(3)
            out.append(g.shot("water2_%s_lines_off" % name) or "no screenshot")
            g.send(["vl.Water.Depth 1"])
        if "--bridges" in argv:
            g.send(["vl.Bridges"])
            time.sleep(2)
            for l in g.logged(r"LogSovereignRealms.*(?i:bridge)")[-14:]:
                print(re.sub(r"^\[[^\]]*\]\[[ \d]*\]", "", l)[:300])
        for p in out:
            print(p)
        for l in g.logged(r"LogSovereignRealms.*(water2|water:|GRID built|perf:)")[-40:]:
            print(re.sub(r"^\[[^\]]*\]\[[ \d]*\]", "", l)[:400])
    finally:
        g.quit()
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
