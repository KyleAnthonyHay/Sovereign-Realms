#!/usr/bin/env python3
"""A game kept running across calls, to try FluidNinja effects by hand (the editor binary with -game; its own inbox and log):

    python Tools/ninja/session.py start [valley2|highcliff|<level url>] [--res 1672x941] [-- extra game arguments]
    python Tools/ninja/session.py send "vl.Ninja" "vl.View free X Y Z pitch yaw fov" ...      console lines, in order
    python Tools/ninja/session.py view cx cy cz tx ty tz [fov]      the camera, in the map's metres (as Tools/valley_shots.py)
    python Tools/ninja/session.py shot <name> [wait seconds]        -> Saved/Screenshots/VL/<name>.png (prints the path)
    python Tools/ninja/session.py log <regex> [last N]              the log's lines that match
    python Tools/ninja/session.py quit

VL_PROBE_PROJECT: another checkout's .uproject (a worktree). The game's window stays open until `quit`.
"""
import math
import os
import re
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "Tools"))
import vl_env  # noqa: E402

PROJECT = os.environ.get("VL_PROBE_PROJECT", vl_env.PROJECT)
SAVED = os.path.join(os.path.dirname(PROJECT), "Saved")
INBOX = os.path.join(SAVED, "VL_ninja_session.txt")
LOG = os.path.join(SAVED, "Logs", "ninja_session.log")
SHOTS = os.path.join(SAVED, "Screenshots", "VL")
MAPS = dict(valley2="/Game/Maps/L_ValleyV2?Match=1?Difficulty=0", highcliff="/Game/Maps/L_Highcliff?Match=1?Difficulty=0",
            valley2test="/Game/Maps/L_ValleyV2?Match=1?Difficulty=0?TestWorld=1", highclifftest="/Game/Maps/L_Highcliff?Match=1?Difficulty=0?TestWorld=1",
            realmv3test="/Game/Maps/L_RealmV3?Match=1?Difficulty=0?TestWorld=1", realmv3="/Game/Maps/L_RealmV3?Match=1?Difficulty=0",
            havensound="/Game/Maps/L_HavenSound?Match=1?Difficulty=0", havensoundtest="/Game/Maps/L_HavenSound?Match=1?Difficulty=0?TestWorld=1")


def send(lines, timeout=120.0):
    with open(INBOX + ".tmp", "w") as f:
        f.write("\n".join(lines) + "\n")
    os.replace(INBOX + ".tmp", INBOX)
    end = time.time() + timeout
    while os.path.exists(INBOX) and time.time() < end:
        time.sleep(0.1)
    return not os.path.exists(INBOX)


def logged(pattern, last=0):
    if not os.path.exists(LOG):
        return []
    with open(LOG, encoding="utf-8", errors="replace") as f:
        out = [l.rstrip() for l in f if re.search(pattern, l)]
    return out[-last:] if last else out


def view(v):
    cx, cy, cz, tx, ty, tz = v[:6]
    fov = v[6] if len(v) > 6 else 50.0
    dx, dy = tx - cx, ty - cy
    return "vl.View free %.0f %.0f %.0f %.1f %.1f %.0f" % (cx * 100, -cy * 100, cz * 100, math.degrees(math.atan2(tz - cz, math.hypot(dx, dy))),
                                                             math.degrees(math.atan2(-dy, dx)), fov)


def main(argv):
    verb = argv[0] if argv else "help"
    if verb == "start":
        extra = argv[argv.index("--") + 1:] if "--" in argv else []
        rest = [a for a in (argv[1:argv.index("--")] if "--" in argv else argv[1:])]
        res = rest[rest.index("--res") + 1] if "--res" in rest else "1672x941"
        names = [a for i, a in enumerate(rest) if not a.startswith("--") and (i == 0 or rest[i - 1] != "--res")]
        url = MAPS.get(names[0], names[0]) if names else MAPS["valley2"]
        for p in (INBOX, LOG):
            if os.path.exists(p):
                os.remove(p)
        os.makedirs(os.path.dirname(LOG), exist_ok=True)
        w, h = res.split("x")
        subprocess.Popen([vl_env.editor_binary(), PROJECT, url, "-game", "-windowed", "-ResX=" + w, "-ResY=" + h, "-WinX=40", "-WinY=40", "-nosplash", "-unattended", "-nosound",
                          "-abslog=" + LOG, "-VLInbox=" + os.path.basename(INBOX)] + extra, creationflags=getattr(subprocess, "DETACHED_PROCESS", 0))
        end = time.time() + 1200
        while not logged("GRID built") and time.time() < end:
            time.sleep(1.0)
        print("up" if logged("GRID built") else "NOT up after 20 min")
    elif verb == "send":
        print("sent" if send(argv[1:]) else "the game did not take the lines")
    elif verb == "view":
        print("sent" if send([view([float(a) for a in argv[1:]])]) else "not taken")
    elif verb == "shot":
        path = os.path.join(SHOTS, argv[1] + ".png")
        if os.path.exists(path):
            os.remove(path)
        if len(argv) > 2:
            time.sleep(float(argv[2]))
        send(["vl.Shot " + argv[1]])
        end = time.time() + 30
        while not os.path.exists(path) and time.time() < end:
            time.sleep(0.1)
        time.sleep(0.3)
        print(path if os.path.exists(path) else "NO picture")
    elif verb == "log":
        for l in logged(argv[1], int(argv[2]) if len(argv) > 2 else 0):
            print(l[:400])
    elif verb == "quit":
        send(["quit"], 20)
        print("quit sent")
    else:
        print(__doc__)


if __name__ == "__main__":
    main(sys.argv[1:])
