#!/usr/bin/env python3
"""Frame time, CPU, GPU and memory of a battle that plays itself, in the editor binary with -game (no packaging):
the same scenes on two engines (the 5.8 baseline and the 5.9 trial of Docs/UE59).

    python Tools/perf_game.py <scene> [--tag TAG] [--seconds 30] [--warmup 75] [--res 1920x1080]
    scenes: realmv3   L_RealmV3, AI against AI (Hard, Test World): 'battle' = the postcard overview over the armies,
                      'terrain' = the free camera over plateau A's rim and the pass (Tools/windows/realmv3_perf.ps1)
            havensound L_HavenSound, AI against AI: 'sound' = the postcard overview of the whole sound (terrain, sea, shore)
            valley     L_Valley (UE 5.9 only), AI against AI: 'hero' = the reference picture's view, 'rts' = the overview's angle
    UE_ROOT            the engine (default: Tools/vl_env.py's choice)
    VL_PROBE_PROJECT   the .uproject (default: this checkout's)

Per view: 30 s of Unreal's CSV profiler (Tools/perf_csv.py: fps, frame, game, draw, GPU, RHIT), the game process's
CPU (percent of one core, averaged over the capture), its working set and private bytes at the end of the capture,
and a screenshot (vl.Shot). Everything goes to Saved/Perf/<tag>/ (CSV, summary.txt, game.log, PNGs).
"""
import argparse
import os
import re
import shutil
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
    # (the UE 5.9 trial's new world: the hero view of the reference picture, the overview's angle over the bridge)
    "valley": ("L_Valley", "?Match=1?Difficulty=2?AIvsAI=2",
               [("hero", "vl.View free 0 30000 5375 -9.05 -90 50"), ("rts", "vl.View free -11000 28000 17000 -38.0 -57.0 40")]),
}


def proc_stats(pid):
    """(cpu seconds, working set MB, private MB) of a process, from PowerShell (no psutil here); on macOS from ps
    (the resident size stands for both memory figures)."""
    if not vl_env.WINDOWS:
        out = subprocess.run(["ps", "-o", "cputime=,rss=", "-p", str(pid)], capture_output=True, text=True).stdout.split()
        try:
            days, _, clock = out[0].rpartition("-")
            secs = 0.0
            for part in clock.split(":"):
                secs = secs * 60 + float(part)
            return secs + 86400 * int(days or 0), int(out[1]) // 1024, int(out[1]) // 1024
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
    def __init__(self, exe, url, res, log):
        self.log = log
        for p in (INBOX, log):
            if os.path.exists(p):
                os.remove(p)
        w, h = res.split("x")
        self.proc = subprocess.Popen([exe, PROJECT, url, "-game", "-windowed", "-ResX=" + w, "-ResY=" + h, "-WinX=40", "-WinY=40",
                                      "-nosplash", "-unattended", "-NoVSync", "-FIXEDSEED", "-VLInbox=" + INBOX_NAME, "-abslog=" + log])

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
    ap.add_argument("--ab", default="", help='"label=cmd,cmd|restore,restore;..." A/B settings at the first view, 15 s each')
    a = ap.parse_args()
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
    g = Game(exe, "/Game/Maps/" + level + opts, a.res, log)
    lines = ["%s %s, %s, %d s a view, engine %s" % (level, opts, a.res, a.seconds, vl_env.engine_root())]
    try:
        g.wait(r"LogSovereignRealms", 600)
        up = time.time() - t0
        time.sleep(5)
        g.send(["t.MaxFPS 0", "vl.Opt.IdleThrottle 0", "r.VSync 0", "vl.Menu 0", "vl.Battle"])
        print("in the match after %.0f s; warming up %d s" % (up, a.warmup), flush=True)
        lines.append("in the match after %.0f s" % up)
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
            g.send(["csvprofile stop", "vl.Perf"])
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
            row = ("%s: %.1f fps | frame %.2f ms (99th %.2f, worst %.1f) | game %.2f, draw %.2f, gpu %.2f, rhit %.2f | cpu %.0f %% of a core"
                   " | working set %d MB, private %d MB") % (name, s["fps"], s["frame"], s["p99"], s["worst"], s["game"], s["draw"], s["gpu"],
                                                             s["rhit"], cpu, s1[1] if s1 else -1, s1[2] if s1 else -1)
            print(row, flush=True)
            lines.append(row)
            shot = os.path.join(SHOTS, "perf_%s_%s.png" % (tag, name))
            if os.path.exists(shot):
                shutil.copy(shot, os.path.join(out, name + ".png"))

        for name, cmd in views:
            capture(name, [cmd], a.seconds)
        # --ab "label=cmd,cmd|restore,restore;...": each at the first view for 15 s, then put back
        for item in [x for x in a.ab.split(";") if x.strip()]:
            label, _, rest = item.partition("=")
            sets, _, restore = rest.partition("|")
            capture("ab_" + label.strip(), [views[0][1]] + [c.strip() for c in sets.split(",") if c.strip()], 15)
            g.send([c.strip() for c in restore.split(",") if c.strip()])
            time.sleep(3)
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
    with open(os.path.join(out, "summary.txt"), "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")
    print("captures: " + out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
