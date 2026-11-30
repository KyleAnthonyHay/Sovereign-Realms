#!/usr/bin/env python3
"""The screenshots and the quick checks of L_SunderedIsles, in a game of its own (the editor binary with -game: the
editor target must be built; an open editor is left alone, as Tools/windows/map_thumbnails.ps1 does):

    python Tools/sunderedisles_shots.py [name ...]     -> Saved/Screenshots/VL/sunderedisles_<name>.png (no names: all the views)
    python Tools/sunderedisles_shots.py landing        -> the troop ship check: the player's troops are put aboard, the
                                                          ship sails to the island's west beach, docks and lands them
                                                          (sunderedisles_landing_*.png, and the log's lines)
    python Tools/sunderedisles_shots.py ai [minutes]   -> the enemy commander's crossing: the match run at four times
                                                          its speed until its ferry has landed a party (the log's
                                                          `ferry:` lines; sunderedisles_ai_*.png)

Each view is a free camera at a place of the plan (metres, +Y north) looking at another; the postcard and the hero's
own view are the game's.
"""
import math
import os
import re
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "Tools"))
import vl_env

MAP = "sunderedisles"
LEVEL = "/Game/Maps/L_SunderedIsles"
INBOX_NAME = "VLIslesCommands.txt"
INBOX = os.path.join(ROOT, "Saved", INBOX_NAME)
LOG = os.path.join(ROOT, "Saved", "Logs", "sunderedisles_shots.log")
SHOTS = os.path.join(ROOT, "Saved", "Screenshots", "VL")
# name -> (camera x, y, z, target x, y, z, FOV) or a vl.View word
VIEWS = dict(
    overview="postcard",                                             # the two isles and the island from the south: the concept's view
    plan=(0.0, -0.5, 1000.0, 0.0, 0.0, 0.0, 36.0),                    # straight down, north up
    concept=(0.0, -600.0, 430.0, 0.0, 6.0, 0.0, 46.0),               # nearer the concept's own angle
    isle_w=(-20.0, -150.0, 150.0, -190.0, 40.0, 10.0, 60.0),          # the player's isle from over the channel
    isle_e=(20.0, -150.0, 150.0, 190.0, 40.0, 10.0, 60.0),            # the enemy's
    plateau_w=(-120.0, 10.0, 70.0, -190.0, 120.0, 14.0, 60.0),        # the player's plateau: castle, mine in the peak's foot, the farms
    plateau_e=(120.0, 10.0, 70.0, 190.0, 120.0, 14.0, 60.0),          # the enemy's
    road_w=(-150.0, -230.0, 120.0, -196.0, -50.0, 5.0, 60.0),         # the road down the terraces, its hairpins and torches
    harbour_w=(-190.0, -206.0, 30.0, -206.0, -136.0, -3.0, 60.0),     # the player's harbour from the sea, the fall beside it
    harbour_e=(190.0, -206.0, 30.0, 206.0, -136.0, -3.0, 60.0),       # the enemy's
    island=(0.0, -130.0, 80.0, 0.0, 4.0, -3.0, 60.0),                 # the island from the south: beach, the mine, the stone circle
    henge=(0.0, -16.0, 6.0, 0.0, 14.0, 0.0, 70.0),                    # the stone circle, a soldier's height up
    beach_w=(-112.0, -6.0, 14.0, -60.0, 4.0, -4.0, 60.0),             # the island's west beach from the channel
    peak_w=(-130.0, 90.0, 70.0, -232.0, 170.0, 34.0, 60.0),           # the player's snowy peak and the mine
    falls_w=(-196.0, -172.0, 9.0, -170.0, -138.0, 0.0, 60.0),         # the stream's fall into the harbour's bay
    cliffs_w=(-70.0, 60.0, 22.0, -130.0, 10.0, 4.0, 60.0),            # the cliffs of the bay that faces the island
    base="follow",                                                   # the hero's own view at the player's castle
)
GAME = None


def command(v):
    if isinstance(v, str):
        return "vl.View " + v
    cx, cy, cz, tx, ty, tz, fov = v
    dx, dy = tx - cx, ty - cy
    yaw = math.degrees(math.atan2(-dy, dx))                           # (Unreal's Y runs south)
    pitch = math.degrees(math.atan2(tz - cz, math.hypot(dx, dy)))
    return "vl.View free %.0f %.0f %.0f %.1f %.1f %.0f" % (cx * 100, -cy * 100, cz * 100, pitch, yaw, fov)


def read_log():
    if not os.path.exists(LOG):
        return ""
    with open(LOG, encoding="utf-8", errors="replace") as f:
        return f.read()


def wait_log(pattern, start=0, timeout=600.0):
    end = time.time() + timeout
    while time.time() < end:
        if GAME.poll() is not None:
            raise SystemExit("the game exited (%s): see %s" % (GAME.returncode, LOG))
        text = read_log()
        if re.search(pattern, text[start:]):
            return text
        time.sleep(0.5)
    raise SystemExit("'%s' did not appear in %s within %.0f s" % (pattern, LOG, timeout))


def run(cmds, timeout=120.0):
    tmp = INBOX + ".tmp"
    with open(tmp, "w") as f:
        f.write("\n".join(cmds) + "\n")
    os.replace(tmp, INBOX)
    end = time.time() + timeout
    while os.path.exists(INBOX) and time.time() < end:
        if GAME.poll() is not None:
            raise SystemExit("the game exited (%s): see %s" % (GAME.returncode, LOG))
        time.sleep(0.05)
    if os.path.exists(INBOX):
        os.remove(INBOX)
        raise SystemExit("the game did not take the commands")


def shot(name, settle=3.0):
    path = os.path.join(SHOTS, name + ".png")
    if os.path.exists(path):
        os.remove(path)
    time.sleep(settle)
    run(["vl.Shot " + name])
    end = time.time() + 20
    while not os.path.exists(path) and time.time() < end:
        time.sleep(0.1)
    time.sleep(0.4)
    print(path if os.path.exists(path) else "no screenshot written: " + name)


def log_tail(pattern, n=12, start=0):
    lines = [re.sub(r"^\[[^\]]*\]\[[ \d]*\]", "", l.rstrip()) for l in read_log()[start:].split("\n") if re.search(pattern, l)]
    return lines[-n:]


def start(difficulty=1):
    global GAME
    if os.path.exists(r"C:\Dev\ThermalWatchdog\OVERHEAT.flag"):
        raise SystemExit("the PC is overheating (C:\\Dev\\ThermalWatchdog\\OVERHEAT.flag): not now")
    os.makedirs(SHOTS, exist_ok=True)
    for p in (INBOX, LOG):
        if os.path.exists(p):
            os.remove(p)
    GAME = subprocess.Popen([vl_env.editor_binary(), vl_env.PROJECT, LEVEL, "-game", "-windowed", "-ResX=1672", "-ResY=941", "-nosplash", "-unattended",
                             "-nosound", "-abslog=" + LOG, "-VLInbox=" + INBOX_NAME])
    wait_log(r"LogSovereignRealms", 0, 900)
    wait_log(r"GRID built", 0, 600)
    time.sleep(6)
    run(["vl.StartMatch %d" % difficulty])
    time.sleep(10)


def stop():
    if GAME and GAME.poll() is None:
        try:
            run(["quit"], 10)
        except SystemExit:
            pass
        try:
            GAME.wait(30)
        except Exception:
            GAME.kill()


def views(names):
    names = names or list(VIEWS)
    start()
    for line in log_tail(r"GRID (built|lands)|shore: |fleet|ship: .*(berth|spawn|moor)", 8):
        print(line)
    run(["ShowHUD"])                                                  # (the engine's own switch: the pictures without the interface)
    run(["vl.Fog 0"])
    run([command(VIEWS[names[0]])])
    time.sleep(6)                                                     # (the match's opening shot is over)
    for n in names:
        run([command(VIEWS[n])])
        shot(MAP + "_" + n, 6)


def landing():
    """The troop ship lands the player's troops on the island's west beach."""
    start()
    for line in log_tail(r"GRID (built|lands)|shore: ", 8):
        print(line)
    run(["vl.Fog 0", "vl.Mode overview", "vl.Ship state"])
    time.sleep(1)
    run(["vl.Ship put all"])                                          # (straight onto the deck: the walk down the road is not what is checked)
    run([command((-170.0, -206.0, 60.0, -206.0, -150.0, -4.0, 60.0))])
    shot(MAP + "_landing_0_harbour", 4)
    mark = len(read_log())
    run(["vl.Ship sail -6200 -600"])                                  # (the plan's BeachW in Unreal cm: a point of land, so it docks there)
    run([command((-150.0, -40.0, 90.0, -60.0, 4.0, -4.0, 60.0))])
    landed = False
    for _ in range(50):
        time.sleep(3)
        m = len(read_log())
        run(["vl.Ship state"])
        time.sleep(0.6)
        st = log_tail(r"ship #0 ", 1, m)
        if st and "landed 1" in st[-1] and "Under sail" not in st[-1]:
            landed = True
            break
    for line in log_tail(r"LogSovereignRealms.*ship", 8, mark):
        print(line)
    print("LANDED on the island's beach" if landed else "NOT LANDED")
    shot(MAP + "_landing_1_docked", 3)
    run(["vl.Ship unload"])
    time.sleep(16)
    run([command((-104.0, -10.0, 16.0, -58.0, 4.0, -3.0, 60.0))])
    shot(MAP + "_landing_2_ashore", 4)
    mark = len(read_log())
    run(["vl.Ship state", "vl.AI 0"])
    time.sleep(1)
    for line in log_tail(r"LogSovereignRealms.*ship", 6, mark):
        print(line)


def ai(minutes=14.0):
    """The enemy commander's crossing: the match at four times its speed until its ferry has landed a party."""
    start(1)
    run(["vl.Fog 0", "vl.AIDebug 1", "slomo 4"])
    run([command((60.0, -290.0, 170.0, 160.0, -110.0, 0.0, 60.0))])
    mark = 0
    seen = set()
    end = time.time() + minutes * 60.0 / 4.0 + 60.0
    done = False
    while time.time() < end and not done:
        time.sleep(5)
        for line in log_tail(r"ferry:", 40, mark):
            if line not in seen:
                seen.add(line)
                print(line)
                if "casts off" in line:
                    shot(MAP + "_ai_0_cast_off", 0.5)
                    run([command((-60.0, -290.0, 170.0, -180.0, -130.0, 0.0, 60.0))])
                if " lands " in line:
                    shot(MAP + "_ai_1_landing", 6.0)
                if "goes for" in line:
                    done = True
    time.sleep(20)
    shot(MAP + "_ai_2_ashore", 1.0)
    run(["slomo 1", "vl.Ship state"])
    time.sleep(1)
    for line in log_tail(r"ship #", 4):
        print(line)
    print("the enemy's ferry landed a party" if done else "NO LANDING by the enemy's ferry in %.0f minutes of the match" % minutes)


if __name__ == "__main__":
    args = sys.argv[1:]
    try:
        if args and args[0] == "landing":
            landing()
        elif args and args[0] == "ai":
            ai(float(args[1]) if len(args) > 1 else 14.0)
        else:
            views(args)
    finally:
        stop()
