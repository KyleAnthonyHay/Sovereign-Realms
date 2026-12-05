#!/usr/bin/env python3
"""Frame time, CPU, GPU and memory of a battle that plays itself, in the editor binary with -game (no packaging):
the same scenes on two engines (the 5.8 baseline and the 5.9 trial of Docs/UE59).

    python Tools/perf_game.py <scene> [--tag TAG] [--seconds 30] [--warmup 75] [--res 1920x1080] [--highdpi]
                              [--set "cmd,cmd"] [--ab "label=cmd,cmd|restore,restore;..."] [--ab-seconds 15] [--ab-repeat 1]
                              [--log "cmd,cmd"] [--allow-res-mismatch]
    scenes: realmv3   L_RealmV3, AI against AI (Hard, Test World): 'battle' = the postcard overview over the armies,
                      'terrain' = the free camera over plateau A's rim and the pass (Tools/windows/realmv3_perf.ps1)
            havensound L_HavenSound, AI against AI: 'sound' = the postcard overview of the whole sound (terrain, sea, shore)
            valley     L_Valley (UE 5.9 only), AI against AI: 'hero' = the reference picture's view, 'rts' = the overview's angle
            realm      L_Realm, AI against AI (Hard, Test World): 'far' = the overview zoomed all the way out, 'mid' = half way
    UE_ROOT            the engine (default: Tools/vl_env.py's choice)
    VL_PROBE_PROJECT   the .uproject (default: this checkout's)

Per view: 30 s of Unreal's CSV profiler (Tools/perf_csv.py: fps, frame, game, draw, GPU, RHIT), the game process's
CPU (percent of one core, averaged over the capture), its memory at the end of the capture (Windows: working set and
private bytes; macOS: the resident size, said once), and a screenshot (vl.Shot). Everything goes to Saved/Perf/<tag>/
(CSV, summary.txt, game.log, PNGs).

The resolution is checked, not assumed: every capture's own metadata (the CSV's systemresolution.resx/resy: the back
buffer the engine really made) is compared with --res. The summary's first line says "requested WxH, observed WxH";
a capture at another size is marked RESOLUTION MISMATCH and the run exits 3 (--allow-res-mismatch: 0, still marked).
It does happen: a window larger than the desktop's work area is shrunk by the engine (a 1920x1080 window on a Retina
MacBook whose desktop is 1736x1133 points came out 1447x1085, and was published as 1920x1080). --highdpi starts the
game with bAllowHighDPIInGameMode=True, so that on a Retina display the window is counted in the display's real
pixels and 1920x1080 fits (the window is then 960x540 points on the screen).

--ab: each item at the first view, the battle running: the item's restore commands first ("off": the baseline, measured
again for every item, right before it), then its commands ("on"), --ab-seconds each; --ab-repeat N runs that pair
N times (off, on, off, on: the battle and the time of day move on, so only a pair measured back to back is compared),
and the summary gives the means and the difference. The game's own frame caps are off for the run (t.MaxFPS 0,
vl.Opt.IdleThrottle 0, vl.Opt.ThermalGuard 0).
"""
import argparse
import os
import re
import shutil
import struct
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "Tools"))
import vl_env  # noqa: E402
import perf_csv  # noqa: E402

PROJECT = os.environ.get("VL_PROBE_PROJECT") or vl_env.PROJECT
PROOT = os.path.dirname(os.path.abspath(PROJECT))
SAVED = os.path.join(PROOT, "Saved")
INBOX_NAME = "VLPerfCommands.txt"
INBOX = os.path.join(SAVED, INBOX_NAME)
CSVDIR = os.path.join(SAVED, "Profiling", "CSV")
SHOTS = os.path.join(SAVED, "Screenshots", "VL")

SCENES = {
    "realmv3": ("L_RealmV3", "?Match=1?Difficulty=2?AIvsAI=2?TestWorld=1",
                [("battle", "vl.View postcard"), ("terrain", "vl.View free -12600 -6600 4600 -16 28 70")]),
    "havensound": ("L_HavenSound", "?Match=1?Difficulty=2?AIvsAI=2",
                   [("sound", "vl.View postcard")]),
    # (the main map, both sides at their most (Test World): 'far' = the overview zoomed all the way out (the whole map in
    # view), 'mid' = half way. With --set "vl.Time midnight,vl.Time scale 0,vl.Torch 2" it is the night's lights' test)
    "realm": ("L_Realm", "?Match=1?Difficulty=2?AIvsAI=2?TestWorld=1",
              [("far", "vl.Look 0 0 1"), ("mid", "vl.Look 0 0 0.5")]),
    # (the UE 5.9 trial's new world: the hero view of the reference picture, the overview's angle over the bridge)
    "valley": ("L_Valley", "?Match=1?Difficulty=2?AIvsAI=2",
               [("hero", "vl.View free 0 30000 5375 -9.05 -90 50"), ("rts", "vl.View free -11000 28000 17000 -38.0 -57.0 40")]),
}


def memory_text(stats):
    if not stats:
        return "memory unknown"
    if stats[2] is None:
        return "rss %d MB" % stats[1]
    return "working set %d MB, private %d MB" % (stats[1], stats[2])


def csv_resolution(path):
    """(width, height) of the back buffer during a capture, from the CSV's metadata row; None if it is not there."""
    with open(path, encoding="utf-8", errors="replace") as f:
        meta = next((line for line in f if line.startswith("[") and "[systemresolution.resx]" in line), "")
    x = re.search(r"\[systemresolution\.resx\],(\d+)", meta)
    y = re.search(r"\[systemresolution\.resy\],(\d+)", meta)
    return (int(x.group(1)), int(y.group(1))) if x and y else None


def png_size(path):
    """(width, height) from a PNG's header."""
    try:
        with open(path, "rb") as f:
            head = f.read(24)
        return struct.unpack(">II", head[16:24]) if head[:8] == b"\x89PNG\r\n\x1a\n" else None
    except OSError:
        return None


def proc_stats(pid):
    """(cpu seconds, working set MB, private MB) of a process, from PowerShell (no psutil here); on macOS from ps:
    (cpu seconds, resident size MB, None): ps has no private-bytes figure, and the resident size is not one."""
    if not vl_env.WINDOWS:
        out = subprocess.run(["ps", "-o", "cputime=,rss=", "-p", str(pid)], capture_output=True, text=True).stdout.split()
        try:
            days, _, clock = out[0].rpartition("-")
            secs = 0.0
            for part in clock.split(":"):
                secs = secs * 60 + float(part)
            return secs + 86400 * int(days or 0), int(out[1]) // 1024, None
        except (IndexError, ValueError):
            return None
    ps = ("$p = Get-Process -Id %d -ErrorAction SilentlyContinue; if ($p) { '{0} {1} {2}' -f $p.TotalProcessorTime.TotalSeconds, "
          "[int]($p.WorkingSet64/1MB), [int]($p.PrivateMemorySize64/1MB) }" % pid)
    out = subprocess.run(["powershell", "-NoProfile", "-Command", ps], capture_output=True, text=True).stdout.strip()
    try:
        c, w, p = out.split()
        return float(c.replace(",", ".")), int(w), int(p)
    except ValueError:
        return None


class Game:
    def __init__(self, exe, url, res, log, highdpi=False):
        self.log = log
        for p in (INBOX, log):
            if os.path.exists(p):
                os.remove(p)
        w, h = res.split("x")
        extra = []
        if highdpi:      # the window counted in the display's real pixels (a Retina Mac: 1920x1080 then fits the desktop)
            extra = ["-ini:Engine:[/Script/Engine.UserInterfaceSettings]:bAllowHighDPIInGameMode=True",
                     "-ini:Engine:[/Script/Engine.UserInterfaceSettings]:bAllowHighDpiWhenUnattended=True"]
        self.proc = subprocess.Popen([exe, PROJECT, url, "-game", "-windowed", "-ResX=" + w, "-ResY=" + h, "-WinX=40", "-WinY=40",
                                      "-nosplash", "-unattended", "-NoVSync", "-FIXEDSEED", "-VLInbox=" + INBOX_NAME, "-abslog=" + log] + extra)

    def text(self):
        try:
            with open(self.log, encoding="utf-8", errors="replace") as f:
                return f.read()
        except OSError:
            return ""

    def send(self, cmds, timeout=30.0):
        tmp = INBOX + ".tmp"
        with open(tmp, "w") as f:
            f.write("\n".join(cmds) + "\n")
        os.replace(tmp, INBOX)
        end = time.time() + timeout
        while os.path.exists(INBOX) and time.time() < end:
            if self.proc.poll() is not None:
                raise RuntimeError("the game exited (%s)" % self.log)
            time.sleep(0.05)
        if os.path.exists(INBOX):
            raise RuntimeError("the game did not take its commands")

    def wait(self, pattern, seconds):
        end = time.time() + seconds
        while time.time() < end:
            if self.proc.poll() is not None:
                raise RuntimeError("the game exited while waiting for %s (%s)" % (pattern, self.log))
            if re.search(pattern, self.text()):
                return
            time.sleep(0.5)
        raise RuntimeError("%s did not appear in %s" % (pattern, self.log))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("scene", choices=sorted(SCENES))
    ap.add_argument("--tag", default="")
    ap.add_argument("--seconds", type=int, default=30)
    ap.add_argument("--warmup", type=int, default=75)
    ap.add_argument("--res", default="1920x1080")
    ap.add_argument("--ab", default="", help='"label=cmd,cmd|restore,restore;..." A/B settings at the first view: restore (off) then cmd (on)')
    ap.add_argument("--set", default="", help='"cmd,cmd": console commands for the whole run, sent before the warm-up (the state the views and the A/B are measured in)')
    ap.add_argument("--log", default="", help='"cmd,cmd": console commands sent at the end of every capture (what the game says goes to game.log), e.g. "vl.Torches,vl.Lamps"')
    ap.add_argument("--ab-seconds", type=int, default=15)
    ap.add_argument("--ab-repeat", type=int, default=1, help="off/on pairs an item")
    ap.add_argument("--highdpi", action="store_true", help="the window in the display's real pixels (Retina Macs)")
    ap.add_argument("--allow-res-mismatch", action="store_true", help="exit 0 even when a capture was not at --res")
    a = ap.parse_args()
    want = tuple(int(n) for n in a.res.lower().split("x"))
    level, opts, views = SCENES[a.scene]
    tag = a.tag or a.scene
    out = os.path.join(SAVED, "Perf", tag)
    os.makedirs(out, exist_ok=True)
    os.makedirs(SAVED, exist_ok=True)
    exe = vl_env.editor_binary()
    log = os.path.join(SAVED, "Logs", "perf_game_%s.log" % tag)
    os.makedirs(os.path.dirname(log), exist_ok=True)
    before = set(os.listdir(CSVDIR)) if os.path.isdir(CSVDIR) else set()
    print("engine %s, %s %s" % (vl_env.engine_root(), level, a.res), flush=True)
    t0 = time.time()
    g = Game(exe, "/Game/Maps/" + level + opts, a.res, log, a.highdpi)
    lines = ["%s %s, requested %s, observed (pending), %d s a view, engine %s" % (level, opts, a.res, a.seconds, vl_env.engine_root())]
    observed = {}       # capture name -> (w, h) of its back buffer
    results = {}        # capture name -> perf_csv summary
    try:
        g.wait(r"LogSovereignRealms", 600)
        up = time.time() - t0
        time.sleep(5)
        g.send(["t.MaxFPS 0", "vl.Opt.IdleThrottle 0", "vl.Opt.ThermalGuard 0", "r.VSync 0", "vl.Menu 0", "vl.Battle"])
        print("in the match after %.0f s; warming up %d s" % (up, a.warmup), flush=True)
        lines.append("in the match after %.0f s" % up)
        preset = [c.strip() for c in a.set.split(",") if c.strip()]
        if preset:
            g.send(preset)
            lines.append("set for the whole run: " + ", ".join(preset))
        for _ in range(max(1, a.warmup // 15)):
            time.sleep(15)
            g.send(["vl.Menu 0"])
        def capture(name, cmds, seconds):
            g.send(["vl.Menu 0"] + cmds)      # (a game whose window lost focus may have opened its pause menu)
            time.sleep(8)
            s0 = proc_stats(g.proc.pid)
            c0 = time.time()
            g.send(["vl.Battle", "csvprofile start"])
            time.sleep(seconds)
            g.send(["csvprofile stop", "vl.Perf"] + [c.strip() for c in a.log.split(",") if c.strip()])
            s1 = proc_stats(g.proc.pid)
            cpu = 100.0 * (s1[0] - s0[0]) / (time.time() - c0) if s0 and s1 else -1
            time.sleep(4)
            g.send(["vl.Shot perf_%s_%s" % (tag, name)])
            time.sleep(3)
            new = sorted((f for f in (os.listdir(CSVDIR) if os.path.isdir(CSVDIR) else []) if f.endswith(".csv") and f not in before),
                         key=lambda f: os.path.getmtime(os.path.join(CSVDIR, f)))
            if not new:
                raise RuntimeError("no CSV capture for " + name)
            before.update(new)
            dst = os.path.join(out, name + ".csv")
            shutil.copy(os.path.join(CSVDIR, new[-1]), dst)
            s = perf_csv.summary(dst)
            results[name] = s
            got = csv_resolution(dst)
            observed[name] = got
            shot = os.path.join(SHOTS, "perf_%s_%s.png" % (tag, name))
            shot_size = png_size(shot)
            if os.path.exists(shot):
                shutil.copy(shot, os.path.join(out, name + ".png"))
            size = "%dx%d" % got if got else "unknown size"
            if got != want:
                size += " RESOLUTION MISMATCH (requested %s)" % a.res
            if shot_size and got and tuple(shot_size) != got:
                size += ", screenshot %dx%d" % tuple(shot_size)
            row = ("%s: %s | %.1f fps | frame %.2f ms (99th %.2f, worst %.1f) | game %.2f, draw %.2f, gpu %.2f, rhit %.2f | cpu %.0f %% of a core"
                   " | %s") % (name, size, s["fps"], s["frame"], s["p99"], s["worst"], s["game"], s["draw"], s["gpu"], s["rhit"], cpu, memory_text(s1))
            print(row, flush=True)
            lines.append(row)

        for name, cmd in views:
            capture(name, [cmd], a.seconds)
        # --ab "label=cmd,cmd|restore,restore;...": at the first view, off (the restore commands) then on, in pairs
        for item in [x for x in a.ab.split(";") if x.strip()]:
            label, _, rest = item.partition("=")
            label = label.strip()
            sets, _, restore = rest.partition("|")
            sets = [c.strip() for c in sets.split(",") if c.strip()]
            restore = [c.strip() for c in restore.split(",") if c.strip()]
            for n in range(1, max(1, a.ab_repeat) + 1):
                capture("ab_%s_off%d" % (label, n), [views[0][1]] + restore, a.ab_seconds)
                capture("ab_%s_on%d" % (label, n), [views[0][1]] + sets, a.ab_seconds)
            g.send(restore)
            time.sleep(3)
            off = [results["ab_%s_off%d" % (label, n)] for n in range(1, max(1, a.ab_repeat) + 1)]
            on = [results["ab_%s_on%d" % (label, n)] for n in range(1, max(1, a.ab_repeat) + 1)]
            m = lambda rows, k: sum(r[k] for r in rows) / len(rows)      # noqa: E731
            row = "A/B %s (%s): off %.1f fps, gpu %.2f ms, frame %.2f ms | on %.1f fps, gpu %.2f ms, frame %.2f ms | gpu %+.2f ms, fps %+.1f (%d pair(s) of %d s)" % (
                label, ", ".join(sets), m(off, "fps"), m(off, "gpu"), m(off, "frame"), m(on, "fps"), m(on, "gpu"), m(on, "frame"),
                m(on, "gpu") - m(off, "gpu"), m(on, "fps") - m(off, "fps"), len(on), a.ab_seconds)
            print(row, flush=True)
            lines.append(row)
        g.send(["vl.Battle"])
        time.sleep(1)
    finally:
        if g.proc.poll() is None:
            try:
                g.send(["quit"], 10)
            except RuntimeError:
                pass
            try:
                g.proc.wait(20)
            except subprocess.TimeoutExpired:
                g.proc.kill()
        if os.path.exists(log):
            shutil.copy(log, os.path.join(out, "game.log"))
    battle = re.findall(r"battle: .*", g.text())
    if battle:
        lines.append("last battle line: " + battle[-1][:300])
    sizes = sorted(set(v for v in observed.values() if v))
    wrong = sorted(k for k, v in observed.items() if v != want)
    seen = ", ".join("%dx%d" % v for v in sizes) or "unknown (no capture)"
    lines[0] = lines[0].replace("observed (pending)", "observed %s%s" % (seen, " RESOLUTION MISMATCH in %d capture(s)" % len(wrong) if wrong or not observed else ""))
    print(lines[0])
    with open(os.path.join(out, "summary.txt"), "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")
    print("captures: " + out)
    if wrong or not observed:
        print("RESOLUTION MISMATCH: requested %s, observed %s (%s). The numbers are not %s numbers%s." % (
            a.res, seen, ", ".join(wrong) or "no capture", a.res,
            "; on a Retina Mac try --highdpi" if vl_env.MAC and not a.highdpi else ""))
        return 0 if a.allow_res_mismatch else 3
    return 0


if __name__ == "__main__":
    sys.exit(main())
