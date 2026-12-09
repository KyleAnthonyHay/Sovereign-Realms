"""The catapult's CREWMAN: the man who winds, loads and looses it (the owner's picture of 9 Dec 2026: a bearded soldier
in the realm's green, a flat green cap on his head, both hands on the windlass's crank).

He is the Swordsman's sculpt (troop_swordsman.py: the troops' block engine, the same rig, the same vertex-colour
materials MI_King_*, so the troops' rim light and the enemy's red cloth are his too) with these changes, made to that
script's text before it is run, so that he follows the Swordsman if that is ever reworked:

  no cape and no sword     both are still sculpted (the body is carved clear of them) but not written out
  his head                 short dark hair in place of the big afro, and a flat green cap with a gold band and a peak
  his hands                "GripL" and "GripR": the middle of each closed fist, as joints without a mesh (the engine
                           brings them to the crank, the lever, the transom and the shot: UVLCatapultCombat)

    Blender -b --factory-startup --python Tools/units/crewman.py -- --out <SourceArt/Units/Catapult> [--no-render] [--views hero,sides]

Writes SM_Crewman_<Part>.gltf and SM_Crewman.json (the troops' character file) into --out.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.abspath(os.path.join(HERE, ".."))
sys.path.insert(0, os.path.join(TOOLS, "blender"))
import voxlib as V

ARGS = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
OUT = ARGS[ARGS.index("--out") + 1] if "--out" in ARGS else os.path.join(V.ROOT, "SourceArt", "Units", "Catapult")
os.makedirs(os.path.join(OUT, "Previews"), exist_ok=True)
V.MESHES = OUT
V.PREVIEWS = os.path.join(OUT, "Previews")
if not os.path.isdir(V.TEXTURES):
    V.TEXTURES = os.path.join(os.environ.get("VL_ART_ROOT", V.ROOT), "SourceArt", "Textures")

SRC = os.path.join(TOOLS, "blender", "assets", "troop_swordsman.py")
with open(SRC, encoding="utf-8") as f:
    code = f.read()


def patch(old, new, count=1):
    global code
    if code.count(old) < 1:
        raise RuntimeError("crewman.py: troop_swordsman.py no longer has %r" % old[:70])
    code = code.replace(old, new) if count == 0 else code.replace(old, new, count)


patch('NAME = "SM_Swordsman"', 'NAME = "SM_Crewman"')
patch('"swordsman_%s.png"', '"crewman_%s.png"', 0)
# ---- the head: short hair (a close cap of it, no clumps, no loose curls), then the cap
patch("AFRO_CLUMPS = (", "AFRO_CLUMPS = ()\nAFRO_CLUMPS_OLD = (")
patch("    d = (X / 21.0) ** 2 + ((Y - 2.0) / 19.5) ** 2 + np.where(Z > 124, ((Z - 124) / 13.0) ** 2, ((Z - 124) / 14.0) ** 2)",
      "    d = (X / 15.6) ** 2 + ((Y - 1.5) / 15.2) ** 2 + np.where(Z > 122, ((Z - 122) / 9.0) ** 2, ((Z - 122) / 15.0) ** 2)")
patch("        if rng.random() > 0.13:\n            continue", "        if True:\n            continue")
patch('    print("afro: %d blocks, %d curls" % (nb, curls))\n    return P',
      '''    # the cap: a gold band round the brow, a flat green crown stepping in, a short peak over the eyes
    b(-15.2, 15.2, -15.4, 14.8, 126.4, 129.4, "gold", bevel=0.1)
    b(-14.4, 14.4, -14.6, 14.0, 129.4, 134.0, "green", bevel=0.1)
    b(-12.4, 12.4, -12.4, 12.2, 134.0, 137.2, "green_l", bevel=0.1)
    b(-5.0, 5.0, -5.0, 5.0, 137.2, 138.6, "green_d", bevel=0.15)
    b(-11.0, 11.0, -19.4, -15.4, 126.4, 128.4, "green_d", bevel=0.12)
    for sx in (1, -1):
        b(6.0, 8.6, -16.2, -15.4, 126.9, 128.9, "gold_l", bevel=0.15, sx=sx)
    return P''')
# ---- the fists' middles (the left one is the free fist; the right one holds what the sword's grip was)
patch('''        f(18.0, 24.5, -9.0, -6.6, 47.6, 51.2, "glove_l")      # thumb''',
      '''        f(18.0, 24.5, -9.0, -6.6, 47.6, 51.2, "glove_l")      # thumb
        JOINTS["GripL"] = tuple(float(v) for v in Fo.w((s * 25.1, -2.2, 46.4)))''')
# ---- what is written out: no cape, no sword; the two grips as joints without a mesh
patch("    for k in ORDER:\n        cull(parts[k])",
      "    for k in ORDER:\n        cull(parts[k])\n    JOINTS['GripR'] = JOINTS['Sword']\n    OUT_ORDER = [k for k in ORDER if not k.startswith('Cape') and k != 'Sword']")
patch("    for key in ORDER:\n        ob = make_object(parts[key])", "    for key in OUT_ORDER:\n        ob = make_object(parts[key])")
patch("                parts={key: dict(mesh=PREFIX + key, pivot=pivot(key), parent=PARENT.get(key, \"\")) for key in ORDER},",
      "                parts=dict([(key, dict(mesh=PREFIX + key, pivot=pivot(key), parent=PARENT.get(key, \"\"))) for key in OUT_ORDER]\n"
      "                           + [('GripL', dict(mesh='', pivot=pivot('GripL'), parent='ForeL')), ('GripR', dict(mesh='', pivot=pivot('GripR'), parent='HandR'))]),")
patch("cape=dict(cols=CAPE_COLS, rows=CAPE_ROWS), has_sheath=False,", "cape=dict(cols=0, rows=0), has_sheath=False,")
patch('    obs["Sword"].parent = obs["HandR"]', '    pass')
patch('print("SWORDSMAN', 'print("CREWMAN', 0)

G = {"__name__": "__crewman__", "__file__": SRC}
exec(compile(code, SRC, "exec"), G)
