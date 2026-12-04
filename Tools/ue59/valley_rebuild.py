#!/usr/bin/env python3
"""The Valley from scratch: plan, bake, level, forest, river. The 5.9 editor must be open on the project with its
Python bridge answering (macOS: sh Tools/mac/editor.sh start; Windows: Tools\\windows\\editor.ps1 start).

    python Tools/ue59/valley_rebuild.py [steps] [--forest-timeout 420] [--no-plan] [--no-forest]
    sh Tools/ue59/valley_rebuild.sh [...]                    (the same, from sh on macOS and Git Bash on Windows)

    steps              build_valley.py's STEPS without 'forest', comma separated (default assets,terrain,level)
    --forest-timeout   seconds the PCG graph may take to show its trees before the run is given up (default 420)
    --no-plan          keep the plan's quads already in Saved/Valley (the plan is not run again)
    --no-forest        stop after the level (no PCG, no forest bake, no river)

One driver for both machines: the plan runs in the tools' Python (the checkout's Tools/.venv when it is there, else
the Python running this), the editor's part through Tools/ue_py.py. Every command is an argument list (a checkout in
a folder with spaces works), every result is checked: the first step that fails stops the run with its whole output
and a non-zero exit code. In particular a forest that never appears stops the run BEFORE the bake, which would
otherwise write a level without trees. Everything printed is also in Saved/Logs/valley_rebuild.log.
"""
import argparse
import os
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "Tools"))
import vl_env  # noqa: E402

UE_PY = os.path.join(ROOT, "Tools", "ue_py.py")
HERE = os.path.join(ROOT, "Tools", "ue59")
LOG = os.path.join(ROOT, "Saved", "Logs", "valley_rebuild.log")
STEPS = ("assets", "terrain", "level", "light")


class Failed(Exception):
    pass


def say(text, log):
    print(text, flush=True)
    log.write(text + "\n")
    log.flush()


def run(title, cmd, log, keep=None, timeout=None):
    """Run a command to its end; its whole output goes to the log. On success the lines `keep` picks (default: the
    last four) are shown; on failure everything is, and the run stops."""
    say("== %s" % title, log)
    t0 = time.time()
    try:
        r = subprocess.run(cmd, cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace", timeout=timeout)
    except subprocess.TimeoutExpired as e:
        log.write((e.stdout or "") if isinstance(e.stdout, str) else "")
        raise Failed("%s: no end after %d s" % (title, timeout))
    except OSError as e:
        raise Failed("%s: could not run %s (%s)" % (title, cmd[0], e))
    lines = r.stdout.splitlines()
    log.write(r.stdout + ("" if r.stdout.endswith("\n") else "\n"))
    if r.returncode != 0:
        for line in lines:
            print("   " + line)
        raise Failed("%s failed (exit code %d%s)" % (title, r.returncode, ": the editor did not answer in time" if r.returncode == 2 and cmd[1:2] == [UE_PY] else ""))
    shown = keep(lines) if keep else lines[-4:]
    for line in shown:
        print("   " + line, flush=True)
    say("   (%.0f s)" % (time.time() - t0), log)
    return r.stdout


def editor(title, code, seconds, log, keep=None):
    """A snippet in the open editor (Tools/ue_py.py: exit code 1 = it raised, 2 = no answer in `seconds`)."""
    return run(title, [sys.executable, UE_PY, "-c", code, str(seconds)], log, keep, timeout=seconds + 60)


def script(name, **variables):
    """Python for the editor: set the variables, then run Tools/ue59/<name> (a raw string: backslashes, spaces)."""
    path = os.path.join(HERE, name)
    if "'" in path:
        raise Failed("the checkout's path holds a quote: %s" % path)
    head = "; ".join("%s=%r" % kv for kv in variables.items())
    return "%s; exec(open(r'%s', encoding='utf-8').read())" % (head, path)


def main():
    ap = argparse.ArgumentParser(description="Rebuild /Game/Maps/L_Valley in the open 5.9 editor.")
    ap.add_argument("steps", nargs="?", default="assets,terrain,level")
    ap.add_argument("--forest-timeout", type=int, default=420)
    ap.add_argument("--no-plan", action="store_true")
    ap.add_argument("--no-forest", action="store_true")
    a = ap.parse_args()
    steps = [s.strip().strip("'\"") for s in a.steps.split(",") if s.strip().strip("'\"")]
    bad = [s for s in steps if s not in STEPS]
    if bad:
        ap.error("unknown step(s) %s (known: %s; the forest is always this script's own part)" % (", ".join(bad), ", ".join(STEPS)))
    os.makedirs(os.path.dirname(LOG), exist_ok=True)
    t0 = time.time()
    with open(LOG, "w", encoding="utf-8") as log:
        try:
            say("the Valley: steps %s; engine %s; tools' python %s" % (",".join(steps), vl_env.engine_root(), vl_env.tools_python()), log)
            editor("the editor's bridge", "print('bridge ok')", 30, log)
            if not a.no_plan:
                run("the plan (Tools/ue59/valley_plan.py)", [vl_env.tools_python(), os.path.join(HERE, "valley_plan.py")], log,
                    keep=lambda lines: [x for x in lines if not x.startswith("  ")], timeout=3600)
            if not os.path.isfile(os.path.join(ROOT, "Saved", "Valley", "index.json")):
                raise Failed("no plan in Saved/Valley (index.json): run without --no-plan")
            editor("assets, terrain, level (Tools/ue59/build_valley.py: %s)" % ",".join(steps), script("build_valley.py", STEPS=steps), 3000, log,
                   keep=lambda lines: lines[-5:])
            if not a.no_forest:
                editor("the forest: the PCG graph", script("valley_forest.py", PHASE="generate"), 600, log, keep=lambda lines: lines[-1:])
                # the graph runs over the editor's ticks: wait for its trees, and give up rather than bake nothing
                say("== the forest: waiting for the PCG's trees (at most %d s)" % a.forest_timeout, log)
                end = time.time() + a.forest_timeout
                made = ""
                while True:
                    time.sleep(30)
                    r = subprocess.run([sys.executable, UE_PY, "-c", script("valley_forest.py", PHASE="count"), "600"], cwd=ROOT,
                                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
                    log.write(r.stdout)
                    if r.returncode != 0:
                        print(r.stdout)
                        raise Failed("the forest's count failed (exit code %d)" % r.returncode)
                    made = r.stdout.strip().splitlines()[-1] if r.stdout.strip() else ""
                    if "SM_Tree" in r.stdout:
                        break
                    if time.time() > end:
                        raise Failed("the PCG graph made no trees in %d s (last count: %s). Nothing was baked: the level "
                                     "still holds the PCG volume. Look at the editor (is it ticking? in front?), then "
                                     "run again with --no-plan." % (a.forest_timeout, made or "nothing"))
                say("   " + made, log)
                time.sleep(30)      # (the last components settle)
                editor("the forest: baked into the level", script("valley_forest.py", PHASE="bake"), 1800, log, keep=lambda lines: lines[-3:])
                editor("the river (Tools/ue59/valley_water.py)", script("valley_water.py", MODE="river"), 600, log, keep=lambda lines: lines[-1:])
        except Failed as e:
            say("VALLEY REBUILD FAILED: %s (the whole output: %s)" % (e, LOG), log)
            return 1
        except vl_env.EngineNotFound as e:
            say("VALLEY REBUILD FAILED: %s" % e, log)
            return 1
        say("the Valley is rebuilt (%.0f min); the log: %s" % ((time.time() - t0) / 60.0, LOG), log)
    return 0


if __name__ == "__main__":
    sys.exit(main())
