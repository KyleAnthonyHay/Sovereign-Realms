#!/usr/bin/env python3
"""Every map opens and plays: each level in a game of its own (the editor binary with -game), both sides played by
the Hard commander, for a while; then the log is read and two pictures are taken (the overview with the interface,
and the base). For the UE 5.9 trial (Docs/UE59/AUDIT.md): does the game run on the new engine.

    python Tools/ue59/map_smoke.py [--seconds 100] [--out DIR] [map ...]      (default: every map in Content/Maps)
    UE_ROOT / VL_PROBE_PROJECT as Tools/perf_game.py

One line a map: up after N s, the match clock reached, buildings laid (BUILD), troops trained (train:), ships
(ship:), the fog on, warnings / errors / ensures, and the pictures. A crash or a game that never reaches its match
is a failure.
"""
import argparse
import glob
import os
import re
import shutil
import subprocess
import sys
import time

TOOLS = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, TOOLS)
import vl_env  # noqa: E402
from perf_game import Game, PROJECT, SAVED, SHOTS, INBOX  # noqa: E402,F401


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("maps", nargs="*")
    ap.add_argument("--seconds", type=int, default=100)
    ap.add_argument("--out", default=os.path.join(SAVED, "MapSmoke"))
    a = ap.parse_args()
    maps = a.maps or sorted(os.path.splitext(os.path.basename(p))[0] for p in glob.glob(os.path.join(os.path.dirname(PROJECT), "Content", "Maps", "L_*.umap")))
    os.makedirs(a.out, exist_ok=True)
    exe = vl_env.editor_binary()
    rows, failed = [], 0
    for m in maps:
        log = os.path.join(SAVED, "Logs", "map_smoke_%s.log" % m)
        t0 = time.time()
        g = Game(exe, "/Game/Maps/%s?Match=1?Difficulty=2?AIvsAI=2" % m, "1600x900", log)
        status = "ok"
        try:
            g.wait(r"LogSovereignRealms", 900)          # (the first start of a map on a new engine builds its shaders and distance fields)
            time.sleep(5)
            g.send(["vl.Menu 0", "vl.Battle"])
            g.wait(r"LogSovereignRealms: battle: playing", 120)
            up = time.time() - t0
            for _ in range(max(1, a.seconds // 20)):
                time.sleep(20)
                g.send(["vl.Menu 0"])
            g.send(["vl.Battle", "vl.View postcard"])
            time.sleep(4)
            g.send(["vl.Shot smoke_%s_overview ui" % m])
            time.sleep(3)
            g.send(["vl.View free -19600 13400 1500 -24 -40 40" if m == "L_RealmV2" else "vl.View follow"])
            time.sleep(3)
            g.send(["vl.Shot smoke_%s_base ui" % m])
            time.sleep(3)
        except RuntimeError as e:
            status = "FAILED: %s" % e
            failed += 1
        finally:
            if g.proc.poll() is None:
                try:
                    g.send(["quit"], 10)
                except RuntimeError:
                    pass
                try:
                    g.proc.wait(30)
                except subprocess.TimeoutExpired:
                    g.proc.kill()
        text = g.text()
        clock = re.findall(r"battle: playing, .*?clock (\d+:\d+)", text)
        n = lambda pat: len(re.findall(pat, text))
        row = "%-18s %s | up %.0f s | clock %s | BUILD %d, train %d, ship %d, fog on %s | warnings %d, errors %d, ensures %d, NaN %d" % (
            m, status, (up if status == "ok" else -1), clock[-1] if clock else "-", n(r"LogSovereignRealms: BUILD team"),
            n(r"LogSovereignRealms: train: "), n(r"LogSovereignRealms: ship: "), "yes" if "fog: on" in text else "NO",
            n(r"\]Log\w+: Warning: "), n(r"\]Log\w+: Error: "), n(r"Ensure condition failed"), n(r"contains NaN|-nan\(ind\)"))
        print(row, flush=True)
        rows.append(row)
        for v in ("overview", "base"):
            src = os.path.join(SHOTS, "smoke_%s_%s.png" % (m, v))
            if os.path.exists(src):
                shutil.copy(src, os.path.join(a.out, "smoke_%s_%s.png" % (m, v)))
        shutil.copy(log, os.path.join(a.out, "%s.log" % m)) if os.path.exists(log) else None
    with open(os.path.join(a.out, "summary.txt"), "w", encoding="utf-8") as f:
        f.write("engine %s\n" % vl_env.engine_root() + "\n".join(rows) + "\n")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
