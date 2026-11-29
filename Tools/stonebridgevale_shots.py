#!/usr/bin/env python3
"""The screenshots of L_StonebridgeVale (the editor open on L_StonebridgeVale; starts and stops its own play session):

    python Tools/stonebridgevale_shots.py [name ...]        -> Saved/Screenshots/VL/stonebridgevale_<name>.png

Each view is a free camera at a place of the plan (metres, +Y north) looking at another; the postcard and the hero's
own view are the game's. Without names: all of them. Written from realmv3_shots.py.
"""
import math
import os
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "Tools"))
import pie

# name -> (camera x, y, z, target x, y, z, FOV) or a vl.View word
VIEWS = dict(
    overview="postcard",                                             # the whole land from the south-west
    plan=(0.0, -0.5, 840.0, 0.0, 0.0, 0.0, 36.0),                     # straight down, north up
    concept=(0.0, -520.0, 330.0, 0.0, -20.0, 0.0, 44.0),              # from the south: the concept picture's view
    town0=(-250.0, -250.0, 90.0, -160.0, -120.0, 0.0, 60.0),          # the player's town and harbour, from over the sea
    harbour0=(-150.0, -262.0, 26.0, -154.0, -190.0, -2.0, 60.0),      # his harbour from the sea: the quay, the wall, the pier, the ship
    town1=(270.0, 10.0, 90.0, 168.0, 104.0, 0.0, 60.0),               # the enemy's, from over the sea
    harbour1=(262.0, 84.0, 26.0, 190.0, 86.0, -2.0, 60.0),
    middle=(-10.0, -120.0, 80.0, 0.0, 6.0, 2.0, 60.0),                # the middle: the ruins, the two mines in the knoll
    mines=(0.0, -22.0, 14.0, 0.0, 26.0, 6.0, 70.0),                   # the two neutral mines and their banners
    bridge_w=(-124.0, -44.0, 26.0, -100.0, -10.0, 1.0, 60.0),         # the west bridge over the Westwater
    bridge_e=(128.0, 4.0, 26.0, 100.0, 34.0, 1.0, 60.0),              # the east bridge
    gorge=(40.0, -110.0, 44.0, 30.0, -62.0, 0.0, 60.0),               # the river in its gorge, south of the middle
    falls=(-44.0, -196.0, 16.0, -46.0, -130.0, -2.0, 60.0),           # the fall, from the inlet
    north=(-60.0, 60.0, 70.0, -180.0, 200.0, 30.0, 60.0),             # the north-west massif and the far mine under it
    southeast=(110.0, -60.0, 70.0, 200.0, -170.0, 30.0, 60.0),        # the south-east massif and the far mine under it
    base="follow",                                                   # the hero's own view at the player's castle
)


def command(v):
    if isinstance(v, str):
        return "vl.View " + v
    cx, cy, cz, tx, ty, tz, fov = v
    dx, dy = tx - cx, ty - cy
    yaw = math.degrees(math.atan2(-dy, dx))                           # (Unreal's Y runs south)
    pitch = math.degrees(math.atan2(tz - cz, math.hypot(dx, dy)))
    return "vl.View free %.0f %.0f %.0f %.1f %.1f %.0f" % (cx * 100, -cy * 100, cz * 100, pitch, yaw, fov)


def main(names):
    names = names or list(VIEWS)
    pie.main(["start", "8"])
    pie.run(["vl.StartMatch 0"])
    time.sleep(6)
    pie.run(["ShowHUD", "vl.Fog 0"])                                  # (the pictures without the interface and the fog of war)
    pie.run([command(VIEWS[names[0]])])
    time.sleep(5)                                                     # (the match's opening shot is over)
    for n in names:
        pie.run([command(VIEWS[n])])
        pie.main(["shot", "stonebridgevale_" + n.rstrip("_"), "6"])
    pie.main(["stop"])


if __name__ == "__main__":
    main(sys.argv[1:])
