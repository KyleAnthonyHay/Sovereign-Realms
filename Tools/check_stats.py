#!/usr/bin/env python3
"""Is every troop, ship and building of the game on the Stats screen, with a picture that shows how it looks now?

    python Tools/check_stats.py            errors: exit 1; warnings: printed, exit 0
    python Tools/check_stats.py --strict   warnings fail too

The Stats screen (Settings > STATS, Source/SovereignRealms/VLHUDStats.cpp; README: Stats) has a card for each troop,
ship and building, its picture a cell of the atlas SourceArt/UI/T_UI_CodexPortraits.png (Tools/codex_atlas.py's CELLS,
in the order of the code's ECell), each cell a clean render (References/Clean, Tools/blender/render_clean.py). This
reads the sources only (no editor, no build; the standard library) and is run by the compile checks
(Tools/windows/compile_check.ps1, Tools/mac/compile_check.sh), so a unit added without its card stops dev moving.

ERRORS (a card or a picture is missing)
  - a building kind (EVLBuilding, VLBattle.h) with no `Add(EVLBuilding::<Kind>` in VLHUDStats.cpp's Buildings()
  - a unit kind (EVLUnitKind, VLKing.h; not Other / Unknown) with no `EVLUnitKind::<Kind>` card in its Troops()
  - a ship kind the harbour sells (UVLHarbours::Offers, VLDock.cpp: `.Kind = N`) with no `O.Kind == N` cell there
  - ECell and CELLS not the same length; a cell's References/Clean/<name>.png missing; the atlas PNG too small
WARNINGS (a picture may be out of date)
  - a cell's clean render committed before the latest commit of its art (render_clean.py's ITEMS: the mesh's or rig's
    sidecar json under SourceArt, its source art folder): render it again, rebuild the atlas, import it
  - the atlas PNG committed before one of its clean renders: python Tools/codex_atlas.py, then import it
"""
import ast
import os
import re
import struct
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "Source", "SovereignRealms")
STRICT = "--strict" in sys.argv[1:]
errors, warnings = [], []


def read(*parts):
    with open(os.path.join(ROOT, *parts), encoding="utf-8", errors="replace") as f:
        return f.read()


def enum_names(text, name):
    m = re.search(r"enum\s+(?:class\s+)?%s\b[^{;]*\{(.*?)\};" % re.escape(name), text, re.S)
    if not m:
        errors.append("cannot find the enum %s" % name)
        return []
    body = re.sub(r"//[^\n]*", "", m.group(1))
    body = re.sub(r"/\*.*?\*/", "", body, flags=re.S)
    return [n.split("=")[0].strip() for n in body.split(",") if n.split("=")[0].strip()]


def function_body(text, signature):
    """The text of the first function whose head contains `signature`, to its closing brace."""
    i = text.find(signature)
    if i < 0:
        return ""
    j = text.find("{", i)
    depth = 0
    for k in range(j, len(text)):
        if text[k] == "{":
            depth += 1
        elif text[k] == "}":
            depth -= 1
            if depth == 0:
                return text[j:k + 1]
    return text[j:]


def literal(path, name):
    """A module-level literal (CELLS, ITEMS) of a Python file, read without running it."""
    tree = ast.parse(read(path))
    for node in tree.body:
        if isinstance(node, ast.Assign) and any(isinstance(t, ast.Name) and t.id == name for t in node.targets):
            return ast.literal_eval(node.value)
    errors.append("cannot find %s in %s" % (name, path))
    return []


def committed(*paths):
    """The time of the last commit that touched any of `paths` (0: none, or no git)."""
    try:
        out = subprocess.run(["git", "-C", ROOT, "log", "-1", "--format=%ct", "--"] + list(paths), capture_output=True, text=True, timeout=60)
        return int(out.stdout.strip() or 0)
    except (OSError, ValueError, subprocess.SubprocessError):
        return 0


def main():
    stats = read("Source", "SovereignRealms", "VLHUDStats.cpp")
    troops = function_body(stats, "const TArray<FEntry>& Troops()")
    buildings = function_body(stats, "const TArray<FEntry>& Buildings()")

    # the buildings
    for kind in enum_names(read("Source", "SovereignRealms", "VLBattle.h"), "EVLBuilding"):
        if kind != "None" and not re.search(r"Add\(\s*EVLBuilding::%s\b" % kind, buildings):
            errors.append("building EVLBuilding::%s has no card (VLHUDStats.cpp, Buildings())" % kind)
    # the troops
    for kind in enum_names(read("Source", "SovereignRealms", "VLKing.h"), "EVLUnitKind"):
        if kind in ("Other", "Unknown"):
            continue
        if not re.search(r"Add\(\s*TEXT\([^)]*\)[^;]*?EVLUnitKind::%s\b" % kind, troops, re.S):
            errors.append("troop EVLUnitKind::%s has no card (VLHUDStats.cpp, Troops())" % kind)
    # the ships
    offers = function_body(read("Source", "SovereignRealms", "VLDock.cpp"), "UVLHarbours::Offers()")
    for k in sorted(set(int(n) for n in re.findall(r"\.Kind\s*=\s*(\d+)\s*;", offers))):
        if k and not re.search(r"O\.Kind\s*==\s*%d\b[^;]*Cell" % k, troops):
            errors.append("ship kind %d (UVLHarbours::Offers) has no cell (VLHUDStats.cpp: E.Cell = O.Kind == %d ? ...)" % (k, k))

    # the cells
    cells = [c for c in enum_names(stats, "ECell") if c != "NumCells"]
    names = literal(os.path.join("Tools", "codex_atlas.py"), "CELLS")
    if len(cells) != len(names):
        errors.append("ECell has %d cells and codex_atlas.py's CELLS %d names: a new one goes at the END of both" % (len(cells), len(names)))
        for i in range(max(len(cells), len(names))):
            print("    %2d  %-18s %s" % (i, cells[i] if i < len(cells) else "-", names[i] if i < len(names) else "-"))
    used = set(re.findall(r"\b(Cell[A-Z]\w*)\b", troops + buildings))
    for c in cells:
        if c not in used:
            warnings.append("%s is in the atlas but no card uses it" % c)
    clean = os.path.join(ROOT, "References", "Clean")
    for n in names:
        if not os.path.exists(os.path.join(clean, n + ".png")):
            errors.append("References/Clean/%s.png is missing (Tools/blender/render_clean.py -- %s)" % (n, n))
    atlas = os.path.join(ROOT, "SourceArt", "UI", "T_UI_CodexPortraits.png")
    if not os.path.exists(atlas):
        errors.append("SourceArt/UI/T_UI_CodexPortraits.png is missing (python Tools/codex_atlas.py)")
    else:
        with open(atlas, "rb") as f:
            head = f.read(24)
        w, h = struct.unpack(">II", head[16:24])
        cols = literal(os.path.join("Tools", "codex_atlas.py"), "COLS") or 6
        rows = round(h / (w / cols)) if w else 0
        if rows * cols < len(names):
            errors.append("the atlas has room for %d cells, CELLS has %d: python Tools/codex_atlas.py, then import it (README: Stats)" % (rows * cols, len(names)))

    # out of date: the clean renders against their art, the atlas against the renders
    items = {i[0]: i for i in literal(os.path.join("Tools", "blender", "render_clean.py"), "ITEMS")}
    engines = {"engine": {"SM_Catapult": "Catapult"}, "tower": {"SM_CatapultTower": "CatapultTower"}}
    newest_render = 0
    for n in names:
        shot = committed("References/Clean/%s.png" % n)
        newest_render = max(newest_render, shot)
        it = items.get(n)
        if not it or not shot:
            continue
        _, _, _, kind, src = it
        art = ["SourceArt/Meshes/%s.json" % src]
        if kind in ("unit", "machine"):
            art.append("SourceArt/Meshes/%s_*.json" % src)
        if kind in engines and src in engines[kind]:
            art.append("SourceArt/Units/%s" % engines[kind][src])
        when = committed(*art)
        if when > shot:
            warnings.append("References/Clean/%s.png is older than its art (%s): render it again (render_clean.py -- %s), "
                            "then python Tools/codex_atlas.py and the import" % (n, ", ".join(art), n))
    if newest_render and os.path.exists(atlas) and committed("SourceArt/UI/T_UI_CodexPortraits.png") < newest_render:
        warnings.append("the atlas is older than a clean render: python Tools/codex_atlas.py, then import it (README: Stats)")

    for w in warnings:
        print("stats check: WARNING: " + w)
    for e in errors:
        print("stats check: ERROR: " + e)
    print("stats check: %d cells, %d errors, %d warnings%s" % (len(names), len(errors), len(warnings),
                                                               "" if errors or warnings else ": every troop, ship and building has its card"))
    return 1 if errors or (STRICT and warnings) else 0


if __name__ == "__main__":
    sys.exit(main())
