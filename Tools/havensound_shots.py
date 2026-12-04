#!/usr/bin/env python3
"""The screenshots and the quick checks of L_HavenSound, in a game of its own (the editor binary with -game: the
editor target must be built; an open editor is left alone). Written from Tools/sunderedisles_shots.py.

    python Tools/havensound_shots.py [name ...]     -> <out>/havensound_<name>.png (no names: all the views)
    python Tools/havensound_shots.py landing        -> the play check: the match started, the player's troops walk to the
                                                       harbour and are put aboard, the ship sails to the middle isle,
                                                       docks at its beach and lands them (havensound_landing_*.png)
    python Tools/havensound_shots.py cove           -> the other landing: the ship sails round to the player's cove, docks at
                                                       its strand, the troops walk up to the plaza (havensound_cove_*.png)
    python Tools/havensound_shots.py ai [minutes]   -> the enemy commander at sea: the match at four times its speed
                                                       until its ferry has landed a party (the log's `ferry:` lines)
    --out DIR       where the pictures are copied to (default Saved/Screenshots/VL only)
    VL_PROBE_PROJECT=<a .uproject>   the game is run from that checkout (a worktree with its own build)

A view is a free camera at a place of the plan (metres, +Y north) looking at another, or `look X Y zoom [yaw]`: the
game's own overview camera over that point (what the player sees), or a vl.View word.
"""
import math
import os
import re
import shutil
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "Tools"))
import vl_env

PROJECT = os.environ.get("VL_PROBE_PROJECT") or vl_env.PROJECT
PROOT = os.path.dirname(os.path.abspath(PROJECT))
MAP = "havensound"
LEVEL = "/Game/Maps/L_HavenSound"
INBOX_NAME = "VLHavenCommands.txt"
INBOX = os.path.join(PROOT, "Saved", INBOX_NAME)
LOG = os.path.join(PROOT, "Saved", "Logs", "havensound_shots.log")
SHOTS = os.path.join(PROOT, "Saved", "Screenshots", "VL")
OUT = None
import json

PLAN = json.load(open(os.path.join(ROOT, "SourceArt", "havensound.json")))
PL = PLAN["places"]
W0, E0 = tuple(PL["plaza"]), tuple(PL["plaza1"])          # the two plazas
HW, HE = [((p["quay"][0] + p["quay"][2]) / 2.0, (p["quay"][1] + p["quay"][3]) / 2.0) for p in PL["ports"]]      # the two quays' middles
CW, CE = [tuple(c[:2]) for c in PL["coves"]]              # the two coves' strands
IW, IE = tuple(PL["west"]), tuple(PL["east"])            # the two islands' middles


def _at(o, u, v, z):
    return (o[0] + u, o[1] + v, z)


def _cam(k):
    """The old town's postcard camera on a home island (havensound_layout.village_cam)."""
    c = PL["village_cams"][k]
    return tuple(c["pos"]) + tuple(c["target"]) + (c["hfov"],)


def _town(o, dist, lift=0.0):
    """The same camera (from the south-west, 38 degrees up, the long lens), nearer, on a point."""
    a, el = math.radians(-30.0), math.radians(38.0)
    return (o[0] + math.sin(a) * math.cos(el) * dist, o[1] - math.cos(a) * math.cos(el) * dist, math.sin(el) * dist, o[0], o[1], lift, PL["village_cams"][0]["hfov"])


# name -> (camera x, y, z, target x, y, z, FOV), ("look", x, y, zoom, yaw) or a vl.View word
VIEWS = dict(
    overview="postcard",                                             # the whole sound from the south
    plan=(0.0, -0.5, 1500.0, 0.0, 0.0, 0.0, 36.0),                    # straight down, north up
    west=_cam(0),                                                    # the player's island, whole, through the old town's camera
    east=_cam(1),                                                    # the enemy's
    village_w=_town(W0, 180.0),                                      # the old town's own picture: the player's village
    village_e=_town((E0[0] - 2.0, E0[1] + 2.0), 190.0),
    town_w=_town((W0[0] - 1.5, W0[1] - 6.5), 174.0),                  # exactly the foundation's camera (town_final.png) on the town where it stands now
    game_w=("look",) + W0 + (0.45, 0.0),                             # the game's own overview camera over the player's plaza
    game_e=("look",) + E0 + (0.45, 0.0),
    game_far_w=("look", IW[0], IW[1], 0.8, 0.0),
    game_far_e=("look", IE[0], IE[1], 0.8, 0.0),
    harbour_w=_at(HW, 78.0, -62.0, 44.0) + _at(HW, -6.0, 0.0, -3.0) + (58.0,),     # the player's harbour from the sound
    harbour_e=_at(HE, -78.0, -62.0, 44.0) + _at(HE, 6.0, 0.0, -3.0) + (58.0,),
    game_harbour_w=("look", HW[0], HW[1], 0.3, 0.0),
    game_harbour_e=("look", HE[0], HE[1], 0.3, 0.0),
    road_w=_at(HW, -34.0, -58.0, 36.0) + _at(HW, -28.0, -14.0, -2.0) + (60.0,),    # the road down to the harbour in its dell
    cove_w=_at(CW, 10.0, 86.0, 44.0) + _at(CW, 0.0, -6.0, -2.0) + (58.0,),         # the player's cove from the sea (looking south)
    cove_e=_at(CE, 18.0, 84.0, 44.0) + _at(CE, 0.0, -6.0, -2.0) + (58.0,),
    gorge_w=_at(W0, -34.0, -66.0, 26.0) + _at(W0, -6.0, -26.0, -2.0) + (60.0,),    # the old town's gorge, its bridge and the fall into the sea
    gorge_e=_at(E0, 78.0, -96.0, 40.0) + _at(E0, 34.0, -30.0, -2.0) + (60.0,),
    falls_e=_at(E0, 10.0, 6.0, 30.0) + _at(E0, 36.0, 34.0, 0.0) + (60.0,),         # the spring's fall into the gorge
    taper_w=_at(IW, 130.0, 150.0, 46.0) + _at(IW, 60.0, 70.0, -2.0) + (58.0,),     # the north-east shore, tapering to its beach
    cliffs_e=_at(IE, -30.0, -190.0, 36.0) + _at(IE, -6.0, -92.0, -1.0) + (58.0,),  # the south cliffs and the free vein's crag from the sea
    isle_mid=(10.0, -125.0, 75.0, 0.0, 0.0, -3.0, 58.0),
    isle_north=(-60.0, 175.0, 75.0, -70.0, 290.0, -3.0, 58.0),
    isle_south=(80.0, -405.0, 75.0, 70.0, -290.0, -3.0, 58.0),
    game_mid=("look", 0.0, 0.0, 0.4, 0.0),
    base="follow",                                                   # the hero's own view at the player's castle
    thumb="mapview",                                                 # the New Game card's sky view (vl.MapView: Tools/windows/map_thumbnails.ps1 takes
)                                                                    # it itself when the main checkout's editor target is built with the map in its table)
GAME = None


def command(v):
    if v == "mapview":
        return ["vl.MapView"]
    if isinstance(v, str):
        return ["vl.View " + v]
    if v[0] == "look":
        _l, x, y, zoom, yaw = v
        return ["vl.View follow", "vl.Mode overview", "vl.Look %.0f %.0f %.2f %.0f" % (x * 100, -y * 100, zoom, yaw)]
    cx, cy, cz, tx, ty, tz, fov = v
    dx, dy = tx - cx, ty - cy
    yaw = math.degrees(math.atan2(-dy, dx))                           # (Unreal's Y runs south)
    pitch = math.degrees(math.atan2(tz - cz, math.hypot(dx, dy)))
    return ["vl.View free %.0f %.0f %.0f %.1f %.1f %.0f" % (cx * 100, -cy * 100, cz * 100, pitch, yaw, fov)]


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


def shot(name, settle=3.0, ui=False):
    path = os.path.join(SHOTS, name + ".png")
    if os.path.exists(path):
        os.remove(path)
    time.sleep(settle)
    run(["vl.Shot " + name + (" ui" if ui else "")])
    end = time.time() + 20
    while not os.path.exists(path) and time.time() < end:
        time.sleep(0.1)
    time.sleep(0.4)
    if os.path.exists(path) and OUT:
        os.makedirs(OUT, exist_ok=True)
        shutil.copyfile(path, os.path.join(OUT, name + ".png"))
        path = os.path.join(OUT, name + ".png")
    print(path if os.path.exists(path) else "no screenshot written: " + name)


def log_tail(pattern, n=12, start=0):
    lines = [re.sub(r"^\[[^\]]*\]\[[ \d]*\]", "", l.rstrip()) for l in read_log()[start:].split("\n") if re.search(pattern, l)]
    return lines[-n:]


def start(difficulty=1):
    global GAME
    if os.path.exists(r"C:\Dev\ThermalWatchdog\OVERHEAT.flag"):
        raise SystemExit("the PC is overheating (C:\\Dev\\ThermalWatchdog\\OVERHEAT.flag): not now")
    os.makedirs(SHOTS, exist_ok=True)
    os.makedirs(os.path.dirname(LOG), exist_ok=True)
    for p in (INBOX, LOG):
        if os.path.exists(p):
            os.remove(p)
    GAME = subprocess.Popen([vl_env.editor_binary(), PROJECT, LEVEL, "-game", "-windowed", "-ResX=1672", "-ResY=941", "-nosplash", "-unattended",
                             "-nosound", "-abslog=" + LOG, "-VLInbox=" + INBOX_NAME])
    wait_log(r"LogSovereignRealms", 0, 900)
    wait_log(r"GRID built", 0, 900)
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
    names = names or [n for n in VIEWS if n != "thumb"]
    start()
    for line in log_tail(r"GRID (built|lands|trap)|shore: |fleet|ship: .*(berth|spawn|moor)|harbour", 12):
        print(line)
    run(["ShowHUD"])                                                  # (the engine's own switch: the pictures without the interface)
    run(["vl.Fog 0"])
    run(command(VIEWS[names[0]]))
    time.sleep(6)                                                     # (the match's opening shot is over)
    for n in names:
        run(command(VIEWS[n]))
        shot(MAP + "_" + n, 6)


def ship_state(mark=None):
    m = len(read_log()) if mark is None else mark
    run(["vl.Ship state"])
    time.sleep(0.6)
    st = log_tail(r"ship #0 ", 1, m)
    return st[-1] if st else ""


def landing():
    """The play check: troops walk, the ship takes them from the harbour to the middle isle and lands them."""
    start()
    for line in log_tail(r"GRID (built|lands|trap)|shore: |harbour", 10):
        print(line)
    run(["vl.Fog 0", "vl.Mode overview", "vl.AI 0", "vl.Ship state", "vl.Harbour list"])
    time.sleep(1)
    for line in log_tail(r"harbour|ship #", 8):
        print(line)
    # the troops walk from the plaza to the head of the harbour's road (the way a right click sends them)
    run(command(("look", W0[0] + 30.0, W0[1], 0.4, 0.0)))
    head = PL["ramps"]["port0a"]["head"]
    run(["vl.Order troops %.0f %.0f run" % (head[0] * 100, -head[1] * 100)])
    shot(MAP + "_landing_0_walk", 7, ui=True)
    time.sleep(24)
    shot(MAP + "_landing_1_road", 1, ui=True)
    run(["vl.Ship put all"])                                          # (then straight onto the deck)
    run(command(VIEWS["harbour_w"]))
    shot(MAP + "_landing_2_aboard", 4)
    mark = len(read_log())
    run(["vl.Ship sail -5600 300"])                                   # (a point of the middle isle's west shore: land, so it docks there)
    run(command((-175.0, -110.0, 120.0, -70.0, -10.0, -4.0, 60.0)))
    shot(MAP + "_landing_3_sailing", 9)
    landed = False
    for _ in range(60):
        time.sleep(3)
        st = ship_state()
        if st and "landed 1" in st and "Under sail" not in st:
            landed = True
            break
    for line in log_tail(r"LogSovereignRealms.*ship", 8, mark):
        print(line)
    print("LANDED on the middle isle's beach" if landed else "NOT LANDED")
    run(command((-120.0, -40.0, 46.0, -52.0, 0.0, -4.0, 60.0)))
    shot(MAP + "_landing_4_docked", 3)
    run(["vl.Ship unload"])
    time.sleep(16)
    shot(MAP + "_landing_5_ashore", 2)
    run(["vl.Order troops -400 -1000 run"])                           # ... and up to the mine
    time.sleep(12)
    run(command((10.0, -70.0, 50.0, 0.0, 4.0, -3.0, 58.0)))
    shot(MAP + "_landing_6_mine", 3)
    mark = len(read_log())
    run(["vl.Ship state", "vl.Harbour list"])
    time.sleep(1)
    for line in log_tail(r"LogSovereignRealms.*(ship|harbour)", 6, mark):
        print(line)


def cove():
    """The other landing: the player's ship sails round its island to the cove in the north, docks at the strand and
    lands its troops, who walk up the path to the plaza."""
    start()
    run(["vl.Fog 0", "vl.Mode overview", "vl.AI 0", "vl.Ship put all"])
    mark = len(read_log())
    run(["vl.Ship sail %.0f %.0f" % (CW[0] * 100, -(CW[1] + 4.0) * 100)])      # (the strand: land, so it docks there)
    run(command(VIEWS["cove_w"]))
    landed = False
    for _ in range(80):
        time.sleep(3)
        st = ship_state()
        if st and "landed 1" in st and "Under sail" not in st:
            landed = True
            break
    for line in log_tail(r"LogSovereignRealms.*ship", 6, mark):
        print(line)
    print("LANDED in the cove" if landed else "NOT LANDED in the cove")
    shot(MAP + "_cove_0_docked", 3)
    run(["vl.Ship unload"])
    time.sleep(14)
    run(["vl.Order troops %.0f %.0f run" % (W0[0] * 100, -W0[1] * 100)])
    time.sleep(40)
    shot(MAP + "_cove_1_path", 1)


def ai(minutes=14.0):
    """The enemy commander at sea: the match at four times its speed until its ferry has landed a party."""
    start(1)
    run(["vl.Fog 0", "vl.AIDebug 1", "slomo 4"])
    run(command(VIEWS["east"]))
    mark = 0
    seen = set()
    end = time.time() + minutes * 60.0 / 4.0 + 60.0
    done = False
    n = 0
    while time.time() < end and not done:
        time.sleep(5)
        n += 1
        if n % 24 == 0:
            shot(MAP + "_ai_base_%d" % (n // 24), 0.5)
        for line in log_tail(r"ferry:", 40, mark):
            if line not in seen:
                seen.add(line)
                print(line)
                if "casts off" in line:
                    shot(MAP + "_ai_0_cast_off", 0.5)
                    run(command((0.0, -330.0, 330.0, 0.0, 0.0, 0.0, 60.0)))
                if " lands " in line:
                    shot(MAP + "_ai_1_landing", 6.0)
                if "goes for" in line or "claims" in line:
                    done = True
    time.sleep(20)
    shot(MAP + "_ai_2_ashore", 1.0)
    run(["slomo 1", "vl.Ship state"])
    time.sleep(1)
    for line in log_tail(r"ship #", 4):
        print(line)
    for line in log_tail(r"LogSovereignRealms.*(AI|commander).*(build|lays|claims)", 14):
        print(line)
    print("the enemy's ferry landed a party" if done else "NO LANDING by the enemy's ferry in %.0f minutes of the match" % minutes)


if __name__ == "__main__":
    args = sys.argv[1:]
    if "--out" in args:
        OUT = args[args.index("--out") + 1]
        del args[args.index("--out"):args.index("--out") + 2]
    try:
        if args and args[0] == "landing":
            landing()
        elif args and args[0] == "cove":
            cove()
        elif args and args[0] == "ai":
            ai(float(args[1]) if len(args) > 1 else 14.0)
        else:
            views(args)
    finally:
        stop()
