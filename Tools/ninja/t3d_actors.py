#!/usr/bin/env python3
"""Reads a level's .t3d (Tools/ninja/fnl_dump.py) and lists its actors, or prints one actor's properties.

    python Tools/ninja/t3d_actors.py <level.t3d>                      every actor: class, label, folder, place
    python Tools/ninja/t3d_actors.py <level.t3d> --folder "Stage 2"   only the actors of the folders that start so
    python Tools/ninja/t3d_actors.py <level.t3d> --actor <label>      that actor's block (its components' properties too)
        [--max N]   cut each property line at N characters (200)
"""
import re
import sys


def actors(path):
    out, cur, depth = [], None, 0
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            s = line.strip()
            if s.startswith("Begin Actor "):
                m = re.search(r"Class=(\S+)", s)
                cur = dict(cls=m.group(1).split(".")[-1] if m else "?", lines=[], label="", folder="", loc="")
                continue
            if cur is None:
                continue
            if s == "End Actor":
                out.append(cur)
                cur = None
                continue
            cur["lines"].append(line.rstrip("\n"))
            if s.startswith("ActorLabel="):
                cur["label"] = s.split("=", 1)[1].strip('"')
            elif s.startswith("FolderPath="):
                cur["folder"] = s.split("=", 1)[1].strip('"')
            elif s.startswith("RelativeLocation=") and not cur["loc"]:
                cur["loc"] = s.split("=", 1)[1]
    return out


def main(argv):
    path = argv[0]
    cut = int(argv[argv.index("--max") + 1]) if "--max" in argv else 200
    acts = actors(path)
    if "--actor" in argv:
        want = argv[argv.index("--actor") + 1]
        for a in acts:
            if a["label"] == want:
                print("== %s (%s) in %s" % (a["label"], a["cls"], a["folder"]))
                for l in a["lines"]:
                    print(l[:cut])
        return
    pre = argv[argv.index("--folder") + 1] if "--folder" in argv else None
    for a in acts:
        if pre is None or a["folder"].startswith(pre):
            print("%-34s %-58s %-46s %s" % (a["cls"][:34], a["label"][:58], a["folder"][:46], a["loc"]))


if __name__ == "__main__":
    main(sys.argv[1:])
