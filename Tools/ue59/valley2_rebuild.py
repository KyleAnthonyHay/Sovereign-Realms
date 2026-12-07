#!/usr/bin/env python3
"""Valley V2 (Lanternwick Falls, /Game/Maps/L_ValleyV2) from scratch: plan, bake, level, forest. The 5.9 editor must
be open on the project with its Python bridge answering (Windows: Tools\windows\editor.ps1 start; macOS:
sh Tools/mac/editor.sh start).

    python Tools/ue59/valley2_rebuild.py [steps] [--no-plan] [--no-forest]

    steps         build_valley.py's STEPS, comma separated (default terrain,level; 'light' relights only). 'assets' is
                  not among them: V2 uses V1's bridge and materials as they are and writes none of V1's assets.
    --no-plan     keep the plan's quads and scatter already in Saved/Valley2
    --no-forest   stop after the level (no trees, plants or boulders)

The counterpart of valley_rebuild.py (V1, which this does not touch): the plan in the tools' Python
(Tools/ue59/valley2_plan.py: it stops the run if its walk check fails), the editor's part through Tools/ue_py.py
(build_valley.py with VALLEY='Valley2', then valley2_forest.py: no PCG, so nothing to wait for). The water is the
game's own block sheet (M_VoxWater: its vertical faces are the falls). Everything printed is also in
Saved/Logs/valley2_rebuild.log.
"""
import argparse
import os
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "Tools"))
sys.path.insert(0, os.path.join(ROOT, "Tools", "ue59"))
import vl_env  # noqa: E402
from valley_rebuild import Failed, say, run, editor, script  # noqa: E402  (V1's driver's helpers; nothing of V1 runs)

HERE = os.path.join(ROOT, "Tools", "ue59")
LOG = os.path.join(ROOT, "Saved", "Logs", "valley2_rebuild.log")
STEPS = ("terrain", "level", "light")


def main():
    ap = argparse.ArgumentParser(description="Rebuild /Game/Maps/L_ValleyV2 in the open 5.9 editor.")
    ap.add_argument("steps", nargs="?", default="terrain,level")
    ap.add_argument("--no-plan", action="store_true")
    ap.add_argument("--no-forest", action="store_true")
    a = ap.parse_args()
    steps = [s.strip().strip("'\"") for s in a.steps.split(",") if s.strip().strip("'\"")]
    bad = [s for s in steps if s not in STEPS]
    if bad:
        ap.error("unknown step(s) %s (known: %s)" % (", ".join(bad), ", ".join(STEPS)))
    os.makedirs(os.path.dirname(LOG), exist_ok=True)
    t0 = time.time()
    with open(LOG, "w", encoding="utf-8") as log:
        try:
            say("Valley V2: steps %s; engine %s; tools' python %s" % (",".join(steps), vl_env.engine_root(), vl_env.tools_python()), log)
            editor("the editor's bridge", "print('bridge ok')", 30, log)
            if not a.no_plan:
                run("the plan (Tools/ue59/valley2_plan.py)", [vl_env.tools_python(), os.path.join(HERE, "valley2_plan.py")], log,
                    keep=lambda lines: [x for x in lines if not x.startswith("  ")], timeout=3600)
            for f in ("index.json", "scatter.json"):
                if not os.path.isfile(os.path.join(ROOT, "Saved", "Valley2", f)):
                    raise Failed("no plan in Saved/Valley2 (%s): run without --no-plan" % f)
            editor("terrain, level (Tools/ue59/build_valley.py, VALLEY='Valley2': %s)" % ",".join(steps), script("build_valley.py", VALLEY="Valley2", STEPS=steps), 3000, log,
                   keep=lambda lines: lines[-5:])
            if not a.no_forest and "level" in steps:
                editor("the forest (Tools/ue59/valley2_forest.py)", script("valley2_forest.py", VALLEY="Valley2"), 1800, log, keep=lambda lines: lines[-1:])
        except Failed as e:
            say("VALLEY V2 REBUILD FAILED: %s (the whole output: %s)" % (e, LOG), log)
            return 1
        except vl_env.EngineNotFound as e:
            say("VALLEY V2 REBUILD FAILED: %s" % e, log)
            return 1
        say("Valley V2 is rebuilt (%.0f min); the log: %s" % ((time.time() - t0) / 60.0, LOG), log)
    return 0


if __name__ == "__main__":
    sys.exit(main())
