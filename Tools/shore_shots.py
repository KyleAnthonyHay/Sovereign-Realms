#!/usr/bin/env python3
"""Screenshots of a map's shores from the game's own overview camera, in a game of its own (the editor binary with
-game: the editor target must be built; an open editor is left alone):

    python3 Tools/shore_shots.py <map> [view ...] [--cmd "vl.Something"]

  map    realm | highlands | realmv2 | realmv3 | stonebridgevale | sunderedisles | flatlands
  view   name=X,Y[,Zoom[,Yaw]]      the overview camera over that point (plan metres, +Y north; zoom 0 near .. 1 far)
         name=free:X,Y,Z,TX,TY,TZ[,FOV]   a free camera at a place looking at another
         plan                       the whole map from straight above (vl.MapView)
         no view: the map's own list below (VIEWS)
  --cmd  a console command run before the pictures (may be given more than once)

Writes Saved/Screenshots/VL/shore_<map>_<name>.png and prints the log's `shore:` and `GRID` lines.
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

LEVELS = dict(realm="L_Realm", highlands="L_Highlands", realmv2="L_RealmV2", realmv3="L_RealmV3",
              stonebridgevale="L_StonebridgeVale", sunderedisles="L_SunderedIsles", flatlands="L_Flatlands")
# the shores worth a look on each map: name -> "X,Y,Zoom[,Yaw]" (metres, +Y north)
VIEWS = dict(
    realm=["plan", "w=-195,-40,0.3", "top=free:-215,-0.5,90,-215,0,-6,60", "s=20,-185,0.3", "dock=-190,-120,0.5"],
    highlands=["plan", "w=-275,120,0.35", "top=free:-280,119.5,130,-280,120,-7,60", "s=120,-270,0.4"],
    realmv2=["plan", "cove=-60,-300,0.35", "top=free:-60,-310.5,110,-60,-310,-6,60", "w=-320,60,0.4", "port=-320,-150,0.5"],
    realmv3=["plan", "w=-250,-60,0.35", "top=free:-178,239.5,150,-178,240,-6,60", "port=-240,150,0.5"],
    stonebridgevale=["plan", "s=120,-250,0.35", "top=free:120,-260.5,120,120,-260,-4,60", "mouth=-40,-230,0.5"],
    sunderedisles=["plan", "island=0,-62,0.4", "top=free:-62,5.5,110,-62,6,-6,60", "isle_w=-150,60,0.5", "harbour_w=-206,-150,0.5"],
    flatlands=["plan"],
)
INBOX_NAME = "VLShoreShots.txt"
INBOX = os.path.join(ROOT, "Saved", INBOX_NAME)
SHOTS = os.path.join(ROOT, "Saved", "Screenshots", "VL")
GAME = None
LOG = None


def read_log():
    if not os.path.exists(LOG):
        return ""
    with open(LOG, encoding="utf-8", errors="replace") as f:
        return f.read()


def wait_log(pattern, timeout=900.0):
    end = time.time() + timeout
    while time.time() < end:
        if GAME.poll() is not None:
            raise SystemExit("the game exited (%s): see %s" % (GAME.returncode, LOG))
        if re.search(pattern, read_log()):
            return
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


def shot(name, settle=4.0):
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


def view_commands(spec):
    if spec == "plan":
        return ["vl.MapView"]
    if spec.startswith("free:"):
        v = [float(s) for s in spec[5:].split(",")]
        cx, cy, cz, tx, ty, tz = v[:6]
        fov = v[6] if len(v) > 6 else 60.0
        dx, dy = tx - cx, ty - cy
        yaw = math.degrees(math.atan2(-dy, dx))                       # (Unreal's Y runs south)
        pitch = math.degrees(math.atan2(tz - cz, math.hypot(dx, dy)))
        return ["vl.View free %.0f %.0f %.0f %.1f %.1f %.0f" % (cx * 100, -cy * 100, cz * 100, pitch, yaw, fov)]
    v = [float(s) for s in spec.split(",")]
    cmd = "vl.Look %.0f %.0f %.2f" % (v[0] * 100, -v[1] * 100, v[2] if len(v) > 2 else 0.35)
    if len(v) > 3:
        cmd += " %.0f" % v[3]
    return ["vl.View follow", "vl.Mode overview", cmd]


def main():
    global GAME, LOG
    args = sys.argv[1:]
    cmds = []
    while "--cmd" in args:
        i = args.index("--cmd")
        cmds.append(args[i + 1])
        del args[i:i + 2]
    if not args or args[0] not in LEVELS:
        raise SystemExit(__doc__)
    key = args[0]
    views = args[1:] or VIEWS[key]
    LOG = os.path.join(ROOT, "Saved", "Logs", "shore_shots_%s.log" % key)
    os.makedirs(SHOTS, exist_ok=True)
    os.makedirs(os.path.dirname(LOG), exist_ok=True)
    for p in (INBOX, LOG):
        if os.path.exists(p):
            os.remove(p)
    GAME = subprocess.Popen([vl_env.editor_binary(), vl_env.PROJECT, "/Game/Maps/" + LEVELS[key], "-game", "-windowed", "-ResX=1672", "-ResY=941",
                             "-nosplash", "-unattended", "-nosound", "-abslog=" + LOG, "-VLInbox=" + INBOX_NAME])
    try:
        wait_log(r"LogSovereignRealms")
        if key != "flatlands":
            wait_log(r"GRID built", 600)
        time.sleep(6)
        if key != "flatlands":
            run(["vl.StartMatch 1"])
            time.sleep(10)
        for line in read_log().split("\n"):
            if re.search(r"shore: |GRID (built|lands)|water: ", line):
                print(re.sub(r"^\[[^\]]*\]\[[ \d]*\]", "", line.rstrip()))
        run(["ShowHUD"])
        run(["vl.Fog 0", "vl.AI 0"] + cmds)
        time.sleep(6)
        for v in views:
            name, spec = (v.split("=", 1) if "=" in v else (v, v))
            run(view_commands(spec))
            shot("shore_%s_%s" % (key, name), 5)
    finally:
        if GAME.poll() is None:
            try:
                run(["quit"], 10)
            except SystemExit:
                pass
            try:
                GAME.wait(30)
            except Exception:
                GAME.kill()


if __name__ == "__main__":
    main()
