#!/usr/bin/env python3
"""Pictures, frame sequences and frame times of a reference scene from a real game run (the editor binary with -game:
no editor viewport between the scene and the picture). The level's RefCam is the player's view.

    python Tools/refscenes/gameshot.py <scene> start                   start the game on the scene (a 494 x 878 window)
    python Tools/refscenes/gameshot.py <scene> shot <out.png> [--view x y z pitch_down bearing hfov] [--size WxH] [--compare cmp.png]
    python Tools/refscenes/gameshot.py <scene> seq <out_prefix> [--n 6] [--dt 0.5] [--view ...] [--size WxH]
    python Tools/refscenes/gameshot.py <scene> perf <label> [--seconds 12] [--view ...]     -> Saved/RefScenes/perf_<scene>_<label>.txt
    python Tools/refscenes/gameshot.py <scene> cmd "<console command>"
    python Tools/refscenes/gameshot.py <scene> stop
    --stage on|off (any command): the staged tower and troops shown or hidden (the reference pictures: off)

The game runs the project's Python bridge (Content/Python/init_unreal.py), so the commands go through Tools/ue_py.py.
--view is in the plan's metres (x east, y north, z up), pitch down, bearing clockwise from north.
"""
import argparse
import glob
import json
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "Tools"))
import vl_env  # noqa: E402
import perf_csv  # noqa: E402

NAMES = dict(seacliff="SeaCliff", canyon="Canyon")
SAVED = os.path.join(ROOT, "Saved")
PIDFILE = os.path.join(SAVED, "RefScenes", "game.pid")
LOG = os.path.join(SAVED, "Logs", "refscenes_game.log")

IN_GAME = r'''
import math, unreal
world = unreal.find_object(None, "/Game/RefScenes/L_Ref_%(name)s.L_Ref_%(name)s")
if world is None:
    raise RuntimeError("the scene's world is not loaded")
cams = unreal.GameplayStatics.get_all_actors_with_tag(world, "RefCam")
cam = cams[0]
cc = cam.get_cine_camera_component()
pc = unreal.GameplayStatics.get_player_controller(world, 0)
view = %(view)r
size = %(size)r
if view:
    x, y, z, pitch, bearing, hfov = view
    cam.set_actor_location_and_rotation(unreal.Vector(x * 100.0, -y * 100.0, z * 100.0), unreal.Rotator(roll=0, pitch=-pitch, yaw=bearing - 90.0), False, False)
    fb = cc.get_editor_property("filmback")
    sw = 20.0
    fb.set_editor_property("sensor_width", sw)
    fb.set_editor_property("sensor_height", sw * size[1] / size[0])
    cc.set_editor_property("filmback", fb)
    cc.set_editor_property("current_focal_length", (sw / 2.0) / math.tan(math.radians(hfov) / 2.0))
stage = %(stage)r
if stage is not None:                                    # (the staged tower and troops: the game's own meshes, shown or hidden)
    for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.StaticMeshActor):
        sm = a.static_mesh_component.static_mesh
        if sm and sm.get_path_name().startswith("/Game/Voxel/"):
            a.set_actor_hidden_in_game(not stage)
pc.set_view_target_with_blend(cam, 0.0)
for c in %(cmds)r:
    unreal.SystemLibrary.execute_console_command(world, c)
print("ok")
'''


def ue_py(code, timeout=120):
    r = subprocess.run([sys.executable, os.path.join(ROOT, "Tools", "ue_py.py"), "-c", code, str(timeout)], capture_output=True, text=True)
    if r.returncode != 0:
        raise RuntimeError("the game did not take it: " + r.stdout + r.stderr)
    return r.stdout


STAGE = None          # None: as it is; True / False: the staged tower and troops shown / hidden (--stage on|off)


def in_game(scene, cmds, view=None, size=None):
    lay = json.load(open(os.path.join(ROOT, "SourceArt", "RefScenes", scene + ".json")))["camera"]
    size = size or (lay["width"], lay["height"])
    if view is None:                                              # (back to the RefCam's own place: it may have been moved)
        m = lay["metres"]
        view = (m["pos"][0], m["pos"][1], m["pos"][2], m["pitch"], m["bearing"], m["hfov"])
    return ue_py(IN_GAME % dict(name=NAMES[scene], view=tuple(view), size=tuple(size), cmds=list(cmds), stage=STAGE))


def start(scene):
    os.makedirs(os.path.dirname(PIDFILE), exist_ok=True)
    if os.path.exists(LOG):
        os.remove(LOG)
    args = [vl_env.editor_binary(), os.path.join(ROOT, "SovereignRealms.uproject"), "/Game/RefScenes/L_Ref_" + NAMES[scene], "-game", "-windowed",
            "-ResX=494", "-ResY=878", "-nosplash", "-nosound", "-abslog=" + LOG]
    p = subprocess.Popen(args)
    with open(PIDFILE, "w") as f:
        f.write(str(p.pid))
    end = time.time() + 600
    while time.time() < end:
        if os.path.exists(LOG) and "SR py bridge listening" in open(LOG, encoding="utf-8", errors="replace").read():
            break
        time.sleep(2)
    else:
        raise RuntimeError("the game's bridge did not come up")
    time.sleep(20)                                                # (the level's shaders and the sky's capture settle)
    in_game(scene, ["t.MaxFPS 60", "r.SetRes 494x878w"])
    print("game up, pid", p.pid)


def stop():
    if os.path.exists(PIDFILE):
        pid = open(PIDFILE).read().strip()
        subprocess.run(["taskkill", "/PID", pid, "/T", "/F"], capture_output=True)
        os.remove(PIDFILE)
        print("stopped", pid)


def wait_file(path, since, timeout=60):
    end = time.time() + timeout
    while time.time() < end:
        if os.path.exists(path) and os.path.getmtime(path) >= since and os.path.getsize(path) > 0:
            time.sleep(0.5)
            return True
        time.sleep(0.2)
    return False


def shot(scene, out, view=None, size=None, settle=1.5):
    lay = json.load(open(os.path.join(ROOT, "SourceArt", "RefScenes", scene + ".json")))["camera"]
    w, h = size or (lay["width"], lay["height"])
    out = os.path.abspath(out).replace("\\", "/")
    t0 = time.time()
    if view:
        in_game(scene, [], view, (w, h))
        time.sleep(settle)
    in_game(scene, ['HighResShot %dx%d filename="%s"' % (w, h, out)], view, (w, h))
    if not wait_file(out, t0):
        raise RuntimeError("no picture: " + out)
    return out


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("scene")
    ap.add_argument("what")
    ap.add_argument("arg", nargs="?")
    ap.add_argument("--view", type=float, nargs=6)
    ap.add_argument("--size")
    ap.add_argument("--compare")
    ap.add_argument("--n", type=int, default=6)
    ap.add_argument("--dt", type=float, default=0.5)
    ap.add_argument("--seconds", type=float, default=12.0)
    ap.add_argument("--stage", choices=["on", "off"])
    a = ap.parse_args()
    if a.stage:
        STAGE = a.stage == "on"
    size = tuple(int(v) for v in a.size.split("x")) if a.size else None
    if a.what == "start":
        start(a.scene)
    elif a.what == "stop":
        stop()
    elif a.what == "cmd":
        print(in_game(a.scene, [a.arg], a.view, size))
    elif a.what == "shot":
        print("saved", shot(a.scene, a.arg, a.view, size))
        if a.compare:
            sys.path.insert(0, HERE)
            import refland
            refland.side_by_side(os.path.join(ROOT, "SourceArt", "RefScenes", "Reference", a.scene + "_target.png"), a.arg, a.compare)
            print("compare", a.compare)
    elif a.what == "seq":
        if a.view:
            in_game(a.scene, [], a.view, size)
            time.sleep(1.5)
        for k in range(a.n):
            t = time.time()
            shot(a.scene, "%s_%02d.png" % (a.arg, k), a.view, size, settle=0.0)
            time.sleep(max(0.0, a.dt - (time.time() - t)))
        print("sequence:", a.arg, a.n)
    elif a.what == "perf":
        csvdir = os.path.join(SAVED, "Profiling", "CSV")
        before = set(glob.glob(os.path.join(csvdir, "*.csv")))
        in_game(a.scene, ["t.MaxFPS 0"] + (["r.SetRes %dx%dw" % size] if size else []), a.view, size)
        time.sleep(6.0)
        in_game(a.scene, ["csvprofile start"], a.view, size)
        time.sleep(a.seconds)
        in_game(a.scene, ["csvprofile stop"], a.view, size)
        time.sleep(3.0)
        in_game(a.scene, ["t.MaxFPS 60", "r.SetRes 494x878w"], a.view, size)
        new = sorted(set(glob.glob(os.path.join(csvdir, "*.csv"))) - before)
        if not new:
            raise RuntimeError("no CSV capture")
        sm = perf_csv.summary(new[-1])
        line = "%s %s (%s): %d frames, %.1f fps, frame %.2f ms (median %.2f, 99th %.2f), game %.2f, draw %.2f, GPU %.2f, RHIT %.2f" % (
            a.scene, a.arg, a.size or "494x878", sm["frames"], sm["fps"], sm["frame"], sm["median"], sm["p99"], sm["game"], sm["draw"], sm["gpu"], sm["rhit"])
        with open(os.path.join(SAVED, "RefScenes", "perf_%s_%s.txt" % (a.scene, a.arg)), "w") as f:
            f.write(line + "\n")
        print(line)
