#!/usr/bin/env python3
"""The catapult's cell of the HUD's portrait atlas (SourceArt/UI/T_UI_Portraits.png, 128 px cells in one row: AVLHUD's
EVLPortrait, the catapult last). The other cells are close-ups of the characters' heads
(Tools/blender/render_portraits.py); a machine has no head, so its cell is its clean render
(References/Clean/Catapult.png, Tools/blender/render_clean.py -- Catapult), scaled into the cell.

    Tools/.venv/Scripts/python Tools/blender/portrait_catapult.py      (pillow; no Blender)
    then, in the editor:  python Tools/ue_py.py -c "ONLY=['T_UI_Portraits']; exec(open(r'<abs>/Tools/ue/import_ui.py').read())"

Run again after render_portraits.py has rewritten the atlas (it writes the characters' cells only).
"""
import os

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
ATLAS = os.path.join(ROOT, "SourceArt", "UI", "T_UI_Portraits.png")
SOURCE = os.path.join(ROOT, "References", "Clean", "Catapult.png")
CELL = 128
INDEX = 6           # EVLPortrait::Catapult


def main():
    atlas = Image.open(ATLAS).convert("RGBA")
    pic = Image.open(SOURCE).convert("RGBA")
    box = pic.getbbox()
    pic = pic.crop(box)
    # the machine fills the cell (a small margin), on its longer side
    room = CELL - 8
    k = room / float(max(pic.size))
    pic = pic.resize((max(1, round(pic.width * k)), max(1, round(pic.height * k))), Image.LANCZOS)
    cell = Image.new("RGBA", (CELL, CELL), (0, 0, 0, 0))
    cell.alpha_composite(pic, ((CELL - pic.width) // 2, (CELL - pic.height) // 2))
    out = Image.new("RGBA", (max(atlas.width, (INDEX + 1) * CELL), CELL), (0, 0, 0, 0))
    out.alpha_composite(atlas.crop((0, 0, min(atlas.width, INDEX * CELL), CELL)), (0, 0))
    out.alpha_composite(cell, (INDEX * CELL, 0))
    out.save(ATLAS)
    print("wrote %s (%d x %d): the catapult in cell %d" % (ATLAS, out.width, out.height, INDEX))


if __name__ == "__main__":
    main()
