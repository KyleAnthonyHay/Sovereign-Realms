#!/usr/bin/env python3
"""The Stats screen's pictures (Settings > Stats: every troop, ship and building): one atlas of the clean renders.

    python Tools/codex_atlas.py            -> SourceArt/UI/T_UI_CodexPortraits.png
    then, in the editor:  python Tools/ue_py.py -c "ONLY=['T_UI_CodexPortraits']; exec(open(r'<abs>/Tools/ue/import_ui.py').read())"

The pictures are References/Clean/<name>.png (Tools/blender/render_clean.py: the game's own meshes, alone on a
transparent background), each fitted into a square cell with a small margin, standing on the cell's lower edge. The
cells go left to right, top to bottom, in the order of CELLS: the same order as ECell in VLHUDStats.cpp. A new
unit or building: render its clean picture, add its name at the END of CELLS and of that enum (python
Tools/check_stats.py, run by the compile checks, fails while a troop, ship or building of the game has no card).
"""
import os
import sys

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CELL = 384
COLS = 6
MARGIN = 10
CELLS = ["King_David", "Jonathan", "Swordsman", "Archer", "Spy", "Builder", "Catapult", "Troop_Ship", "Galleon", "Hulk", "Scout_Boat",
         "Castle", "Town_Hall", "Barracks", "Archery_Range", "Siege_Workshop", "Farm_A", "Gold_Mine", "Watch_Tower", "Granary", "Treasury",
         "Port_Warehouse", "Catapult_Tower"]


def main():
    rows = (len(CELLS) + COLS - 1) // COLS
    atlas = Image.new("RGBA", (COLS * CELL, rows * CELL), (0, 0, 0, 0))
    for i, name in enumerate(CELLS):
        im = Image.open(os.path.join(ROOT, "References", "Clean", name + ".png")).convert("RGBA")
        im = im.crop(im.getbbox())
        room = CELL - 2 * MARGIN
        k = min(room / im.width, room / im.height)
        im = im.resize((max(1, round(im.width * k)), max(1, round(im.height * k))), Image.LANCZOS)
        x = (i % COLS) * CELL + (CELL - im.width) // 2
        y = (i // COLS) * CELL + CELL - MARGIN - im.height
        atlas.alpha_composite(im, (x, y))
    out = os.path.join(ROOT, "SourceArt", "UI", "T_UI_CodexPortraits.png")
    atlas.save(out)
    print("wrote %s (%d x %d, %d cells of %d px, %d columns)" % (out, atlas.width, atlas.height, len(CELLS), CELL, COLS))
    return 0


if __name__ == "__main__":
    sys.exit(main())
