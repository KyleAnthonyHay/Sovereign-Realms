"""The Catapult Tower -> the project (run inside the editor, or headless:

    python Tools/ue_py.py Tools/ue/import_catapult_tower.py
    UnrealEditor-Cmd <project> -run=pythonscript -script=<abs>/Tools/ue/import_catapult_tower.py -nullrhi -unattended

after Tools/blender/assets/catapult_tower.py (the tower: SourceArt/Meshes/SM_CatapultTower.gltf),
Tools/units/catapult_tower_engine.py (the engine's bed: SourceArt/Units/CatapultTower/SM_CatTower_Bed.glb) and
Tools/fx/building_breaks.py SM_CatapultTower (its falling sections: Saved/FXBreak). VL_TOOLS: the folder of the
Tools to run the other importers from (a code-only worktree), else the project's own.

  SM_CatapultTower.gltf        -> /Game/Voxel/Meshes/SM_CatapultTower         (Tools/ue/import_assets.py)
  SM_CatapultTower_Brk*.gltf   -> /Game/FX/vfx/Break                          (Tools/ue/import_fx_breaks.py)
  SM_CatTower_Bed.glb          -> /Game/Units/CatapultTower/SM_CatTower_Bed   (the redesign's materials, MI_RD_<slot>)
  DA_Catapult's rig            -> /Game/Voxel/Troops/CatapultTower/DA_CatapultTower: the catapult's parts and its
                                  crewman's without the four wheels, plus the part "Bed" under the chassis. The
                                  tower's engine is that figure (AVLTowerEngine, UVLCatapultCombat's tower mode).
"""
import os

import unreal

ROOT = os.path.abspath(unreal.Paths.project_dir())
TOOLS = os.environ.get("VL_TOOLS") or os.path.join(ROOT, "Tools")
BED = os.path.join(ROOT, "SourceArt", "Units", "CatapultTower", "SM_CatTower_Bed.glb")
DST = "/Game/Units/CatapultTower"
RD_MAT = "/Game/Redesign/Materials"
SRC_DA = "/Game/Voxel/Troops/Catapult/DA_Catapult"
DA_DIR, DA = "/Game/Voxel/Troops/CatapultTower", "DA_CatapultTower"
eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()


def run(script, **names):
    g = dict(globals())
    g.update(names)
    with open(os.path.join(TOOLS, "ue", script)) as f:
        exec(compile(f.read(), script, "exec"), g)
    return g


# ---- the tower and its sections
G = run("import_assets.py", PARTS=["meshes"], ONLY=["SM_CatapultTower"])
run("import_fx_breaks.py", ONLY=["SM_CatapultTower"])

# ---- the bed
task = unreal.AssetImportTask()
task.filename = BED
task.destination_path = DST
task.automated = True
task.replace_existing = True
task.save = False
task.options = G["pipeline"]()
tools.import_asset_tasks([task])
bed = eal.load_asset(DST + "/SM_CatTower_Bed")
if not isinstance(bed, unreal.StaticMesh):
    raise RuntimeError("not imported: " + BED)
new, missing = [], []
for m in bed.get_editor_property("static_materials"):
    slot = str(m.get_editor_property("material_slot_name"))
    mi = eal.load_asset(RD_MAT + "/MI_RD_" + (slot[3:] if slot.startswith("RD_") else slot))
    if mi is None:
        missing.append(slot)
        mi = m.get_editor_property("material_interface")
    new.append(unreal.StaticMaterial(material_interface=mi, material_slot_name=m.get_editor_property("material_slot_name"),
                                     uv_channel_data=m.get_editor_property("uv_channel_data")))
bed.set_editor_property("static_materials", new)
eal.save_loaded_asset(bed, False)
print("SM_CatTower_Bed: %d tris, %d slots%s" % (bed.get_num_triangles(0), len(new), (" MISSING " + ",".join(missing)) if missing else ""))

# ---- the rig: the catapult's, on its bed instead of its wheels
src = eal.load_asset(SRC_DA)
if src is None:
    raise RuntimeError("no " + SRC_DA + " (Tools/ue/import_catapult.py first)")
path = DA_DIR + "/" + DA
if eal.does_asset_exist(path):
    da = eal.load_asset(path)
else:
    factory = unreal.DataAssetFactory()
    factory.set_editor_property("data_asset_class", unreal.VLCharacterData)
    da = tools.create_asset(DA, DA_DIR, unreal.VLCharacterData, factory)
parts, dropped = [], []
for p in src.get_editor_property("parts"):
    name = str(p.get_editor_property("name"))
    if name.startswith("Wheel"):
        dropped.append(name)
        continue
    q = unreal.VLPart()
    for key in ("name", "parent", "mesh", "pivot"):
        q.set_editor_property(key, p.get_editor_property(key))
    parts.append(q)
    if name == "Chassis":
        b = unreal.VLPart()
        b.set_editor_property("name", "Bed")
        b.set_editor_property("parent", "Chassis")
        b.set_editor_property("mesh", bed)
        b.set_editor_property("pivot", p.get_editor_property("pivot"))
        parts.append(b)
da.set_editor_property("parts", parts)
for key in ("height", "radius", "mesh_yaw", "stride_length", "elbow_rest_l", "elbow_rest_r", "has_sheath", "flash_material"):
    try:
        da.set_editor_property(key, src.get_editor_property(key))
    except Exception as e:
        print("  (not copied: %s: %s)" % (key, e))
eal.save_loaded_asset(da, False)
print("%s: %d parts (without %s), from %s" % (DA, len(parts), ", ".join(dropped), SRC_DA))
print("CATAPULT TOWER IMPORT OK")
