#!/usr/bin/env python3
"""A game kept for a few commands and pictures, for the map refresh's checks (Docs/UE59/MAP_REFRESH.md):

    python Tools/map_refresh_probe.py <map> <script.txt> [--tag name]

<map>: valley, valley2 or highcliff (Tools/map_refresh_shots.py's). The script's lines, in order:
    a console line              sent to the game (vl.Time noon, r.Nanite.MaxPixelsPerEdge 0.25, vl.Path ...)
    view <name>                 one of the map's tour views
    at cx cy cz tx ty tz fov    a free camera, metres, +Y north
    eye sx sy tx ty             standing at s, looking at t
    rts fx fy dist down bearing the RTS camera
    wait <seconds>
    shot <name>                 -> Saved/MapRefresh/probe/<name>.png
    log <regex>                 print the log's lines that match (the last 12)
"""
import os
import re
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "Tools"))
import map_refresh_shots as S  # noqa: E402
from valley_shots import Game  # noqa: E402


def main(argv):
    key, script = argv[0], argv[1]
    tag = argv[argv.index("--tag") + 1] if "--tag" in argv else "probe"
    out = os.path.join(S.OUT, "probe")
    os.makedirs(out, exist_ok=True)
    m = S.MAPS[key]
    url = m["url"] + (argv[argv.index("--url") + 1] if "--url" in argv else "")
    g = Game(url=url, tag="maprefresh_%s_%s" % (tag, key), extra=["-VLNoOverlay"])
    views = {v[0]: v for v in m["views"]}
    try:
        if not g.up():
            print("%s did not come up (%s)" % (key, g.log))
            return 1
        time.sleep(8)
        g.send(["ShowHUD", "vl.Fog 0", "vl.Time scale 0", "vl.Time noon"])
        for line in open(script, encoding="utf-8").read().splitlines():
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            w = line.split()
            if w[0] == "wait":
                time.sleep(float(w[1]))
            elif w[0] == "view":
                g.send([S.command(key, views[w[1]][2], views[w[1]][3])])
            elif w[0] in ("at", "eye", "rts"):
                g.send([S.command(key, w[0], tuple(float(v) for v in w[1:]))])
            elif w[0] == "shot":
                src = g.shot("mrp_" + w[1])
                if src:
                    os.replace(src, os.path.join(out, w[1] + ".png"))
                    print(os.path.join(out, w[1] + ".png"))
                else:
                    print("no picture:", w[1])
            elif w[0] == "log":
                for l in g.logged(line.split(None, 1)[1])[-12:]:
                    print(re.sub(r"^\[[^\]]*\]\[[ \d]*\]", "", l)[:400])
            else:
                g.send([line])
    finally:
        g.quit()
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
