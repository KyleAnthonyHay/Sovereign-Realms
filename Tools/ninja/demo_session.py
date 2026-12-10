#!/usr/bin/env python3
"""A FluidNinja LIVE demo level kept running across calls, to look at the product's own water beside the game's
(Docs/UE59/WATER_GEN2.md, "The demo's water"). The stand-alone test copy of the Fab project (C:/Dev/FNL59-Test, or
$FNL_PROJECT), the editor binary with -game and the game's Python bridge (its own inbox: the test copy's Saved):

    python Tools/ninja/demo_session.py start <level> [--res 1672x941]      a level under /Game/FluidNinjaLive/Levels
    python Tools/ninja/demo_session.py cam X Y Z Pitch Yaw [FOV]           a free camera there (world cm, degrees)
    python Tools/ninja/demo_session.py pawn X Y Z [Yaw]                    the demo's character put there
    python Tools/ninja/demo_session.py walk DX DY Seconds                  the character walks that way (world axes)
    python Tools/ninja/demo_session.py where                               the character's place, the camera's
    python Tools/ninja/demo_session.py cmd "<console line>" ...
    python Tools/ninja/demo_session.py py "<python>"                       in the game (W: the world, PC, PAWN, CAM)
    python Tools/ninja/demo_session.py shot <path.png> [wait seconds]      the window's picture (the HUD's text is off)
    python Tools/ninja/demo_session.py quit
"""
import ctypes
import os
import subprocess
import sys
import time
import uuid

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "Tools"))
import vl_env  # noqa: E402

PROJECT = os.environ.get("FNL_PROJECT", "C:/Dev/FNL59-Test/FluidNinjaLive.uproject")
SAVED = os.path.join(os.path.dirname(PROJECT), "Saved")
INBOX = os.path.join(SAVED, "PyInbox")
STATE = os.path.join(SAVED, "demo_session.txt")
BRIDGE = os.path.join(ROOT, "Tools", "ue_py_bridge.py").replace("\\", "/")

# what every snippet starts with: the world, the player's controller and pawn, the level's camera actor (any
# CineCameraActor of the level: moved about and looked through)
PRE = """
import unreal
W = unreal.find_object(None, '%(world)s')
PC = unreal.GameplayStatics.get_player_controller(W, 0)
PAWN = unreal.GameplayStatics.get_player_pawn(W, 0)
_cams = unreal.GameplayStatics.get_all_actors_of_class(W, unreal.CameraActor)
CAM = _cams[0] if _cams else None
def con(line):
    unreal.SystemLibrary.execute_console_command(W, line, PC)
"""


def run(code, timeout=60.0):
    with open(STATE, encoding="utf-8") as f:
        world = f.read().strip()
    os.makedirs(INBOX, exist_ok=True)
    base = os.path.join(INBOX, time.strftime("%H%M%S_") + uuid.uuid4().hex[:6])
    with open(base + ".tmp", "w", encoding="utf-8") as f:
        f.write(PRE % dict(world=world) + code)
    os.replace(base + ".tmp", base + ".py")
    end = time.time() + timeout
    while time.time() < end:
        if os.path.exists(base + ".out"):
            with open(base + ".out", encoding="utf-8", errors="replace") as f:
                status, _, body = f.read().partition("\n")
            os.remove(base + ".out")
            return status == "OK", body
        time.sleep(0.1)
    return False, "timeout: the demo did not take the script"


def window():
    """The demo's window (the editor binary whose command line names the test project), or 0."""
    out = subprocess.run(["powershell", "-NoProfile", "-Command",
                          "Get-CimInstance Win32_Process -Filter \"Name='UnrealEditor.exe'\" | Where-Object { $_.CommandLine -like '*%s*' } | ForEach-Object { (Get-Process -Id $_.ProcessId).MainWindowHandle }"
                          % os.path.basename(os.path.dirname(PROJECT))], capture_output=True, text=True).stdout.split()
    return int(out[0]) if out else 0


def grab(path):
    """The window's client area as a .png (PrintWindow with PW_RENDERFULLCONTENT: the window need not be in front)."""
    from PIL import Image
    h = window()
    if not h:
        return False
    user, gdi = ctypes.windll.user32, ctypes.windll.gdi32

    class RECT(ctypes.Structure):
        _fields_ = [("l", ctypes.c_long), ("t", ctypes.c_long), ("r", ctypes.c_long), ("b", ctypes.c_long)]
    r = RECT()
    user.GetClientRect(h, ctypes.byref(r))
    w, hh = max(r.r - r.l, 16), max(r.b - r.t, 16)
    dc = user.GetDC(h)
    mdc = gdi.CreateCompatibleDC(dc)
    bmp = gdi.CreateCompatibleBitmap(dc, w, hh)
    gdi.SelectObject(mdc, bmp)
    user.PrintWindow(h, mdc, 3)
    buf = ctypes.create_string_buffer(w * hh * 4)

    class BMI(ctypes.Structure):
        _fields_ = [("size", ctypes.c_uint32), ("w", ctypes.c_long), ("h", ctypes.c_long), ("planes", ctypes.c_uint16), ("bits", ctypes.c_uint16), ("comp", ctypes.c_uint32),
                    ("img", ctypes.c_uint32), ("xp", ctypes.c_long), ("yp", ctypes.c_long), ("used", ctypes.c_uint32), ("imp", ctypes.c_uint32)]
    bi = BMI(ctypes.sizeof(BMI), w, -hh, 1, 32, 0, 0, 0, 0, 0, 0)
    gdi.GetDIBits(mdc, bmp, 0, hh, buf, ctypes.byref(bi), 0)
    gdi.DeleteObject(bmp)
    gdi.DeleteDC(mdc)
    user.ReleaseDC(h, dc)
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    Image.frombuffer("RGBA", (w, hh), buf, "raw", "BGRA", 0, 1).convert("RGB").save(path)
    return True


def main(argv):
    verb = argv[0] if argv else "help"
    if verb == "start":
        level = argv[1]
        res = argv[argv.index("--res") + 1] if "--res" in argv else "1672x941"
        w, h = res.split("x")
        url = "/Game/FluidNinjaLive/Levels/" + level
        os.makedirs(SAVED, exist_ok=True)
        with open(STATE, "w", encoding="utf-8") as f:
            f.write("%s.%s" % (url, level.rsplit("/", 1)[-1]))
        log = os.path.join(SAVED, "Logs", "demo_session.log")
        if os.path.exists(log):
            os.remove(log)
        subprocess.Popen([vl_env.editor_binary(), PROJECT, url, "-game", "-windowed", "-ResX=" + w, "-ResY=" + h, "-WinX=40", "-WinY=40", "-nosplash", "-unattended", "-nosound",
                          "-abslog=" + log, "-ExecCmds=py " + BRIDGE], creationflags=getattr(subprocess, "DETACHED_PROCESS", 0))
        end = time.time() + 900
        ok = False
        while time.time() < end and not ok:
            time.sleep(3.0)
            ok, body = run("print(PAWN.get_name() if PAWN else 'no pawn')", 5.0)
            ok = ok and "no pawn" not in body
        print("up: " + body.strip() if ok else "NOT up")
    elif verb == "cam":
        x, y, z, pitch, yaw = [float(a) for a in argv[1:6]]
        fov = float(argv[6]) if len(argv) > 6 else 60.0
        ok, body = run("CAM.set_actor_location_and_rotation(unreal.Vector(%f, %f, %f), unreal.Rotator(roll=0.0, pitch=%f, yaw=%f), False, True)\n"
                       "cc = CAM.get_component_by_class(unreal.CameraComponent)\n"
                       "cc.set_field_of_view(%f)\ncc.set_constraint_aspect_ratio(False)\n"
                       "PC.set_view_target_with_blend(CAM, 0.0)\n" % (x, y, z, pitch, yaw, fov))
        print("ok" if ok else body)
    elif verb == "pawn":
        x, y, z = [float(a) for a in argv[1:4]]
        yaw = float(argv[4]) if len(argv) > 4 else 0.0
        ok, body = run("PAWN.set_actor_location_and_rotation(unreal.Vector(%f, %f, %f), unreal.Rotator(roll=0.0, pitch=0.0, yaw=%f), False, True)\nPC.set_control_rotation(unreal.Rotator(roll=0.0, pitch=0.0, yaw=%f))\n" % (x, y, z, yaw, yaw))
        print("ok" if ok else body)
    elif verb == "walk":
        dx, dy, secs = [float(a) for a in argv[1:4]]
        # (the bridge empties a script's globals when it ends: what the tick needs rides in its default arguments)
        ok, body = run("if getattr(unreal, '_demo_walk', None) is not None:\n"
                       "    unreal.unregister_slate_post_tick_callback(unreal._demo_walk)\n"
                       "def _walk(dt, s=dict(t=0.0), u=unreal, w=W, v=unreal.Vector(%f, %f, 0.0), secs=%f):\n"
                       "    s['t'] += dt\n"
                       "    p = u.GameplayStatics.get_player_pawn(w, 0)\n"
                       "    if s['t'] > secs or not p:\n"
                       "        u.unregister_slate_post_tick_callback(u._demo_walk)\n"
                       "        u._demo_walk = None\n"
                       "        return\n"
                       "    p.add_movement_input(v, 1.0, False)\n"
                       "unreal._demo_walk = unreal.register_slate_post_tick_callback(_walk)\n" % (dx, dy, secs))
        print("walking" if ok else body)
    elif verb == "where":
        ok, body = run("print('pawn', PAWN.get_actor_location(), PAWN.get_actor_rotation())\nprint('cam', CAM.get_actor_location() if CAM else None)\n"
                       "print('view', PC.player_camera_manager.get_camera_location(), PC.player_camera_manager.get_camera_rotation())\n")
        print(body)
    elif verb == "cmd":
        ok, body = run("".join("con(%r)\n" % a for a in argv[1:]))
        print("sent" if ok else body)
    elif verb == "py":
        ok, body = run(argv[1] + "\n")
        print(body if body.strip() else ("ok" if ok else "failed"))
    elif verb == "shot":
        if len(argv) > 2:
            time.sleep(float(argv[2]))
        print(argv[1] if grab(argv[1]) else "NO picture (no window)")
    elif verb == "quit":
        run("con('quit')", 10.0)
        print("quit sent")
    else:
        print(__doc__)


if __name__ == "__main__":
    main(sys.argv[1:])
