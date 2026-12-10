"""The Catapult Tower -> the project (run inside the editor, or headless:

    python Tools/ue_py.py Tools/ue/import_catapult_tower.py
    UnrealEditor-Cmd <project> -run=pythonscript -script=<abs>/Tools/ue/import_catapult_tower.py -nullrhi -unattended

after Tools/blender/assets/catapult_tower.py (the tower: SourceArt/Meshes/SM_CatapultTower.gltf),
Tools/units/catapult_tower_engine.py (its own engine: SourceArt/Units/CatapultTower/SM_CatTower_<Part>.glb and the rig
SM_CatTowerEngine.json) and Tools/fx/building_breaks.py SM_CatapultTower (its falling sections: Saved/FXBreak).
VL_TOOLS: the folder of the Tools to run the other importers from (a code-only worktree), else the project's own.

  SM_CatapultTower.gltf        -> /Game/Voxel/Meshes/SM_CatapultTower         (Tools/ue/import_assets.py)
  SM_CatapultTower_Brk*.gltf   -> /Game/FX/vfx/Break                          (Tools/ue/import_fx_breaks.py)
  SM_CatTower_<Part>.glb       -> /Game/Units/CatapultTower                   the engine's parts, its boulder and the boulder's pieces (SM_CatTower_Frag1..5), the
                                  redesign's materials (MI_RD_<slot>; slot "ember": the catapult's MI_Cat_ember)
  SM_CatTowerEngine.json + the crewman (SourceArt/Units/Catapult/SM_Crewman.json; his meshes are the catapult's, in
  /Game/Units/Catapult/Crew: Tools/ue/import_catapult.py) -> /Game/Voxel/Troops/CatapultTower/DA_CatapultTower: the
  engine's parts, then the crewman's as "Crew<Part>" under "CrewRoot" (UVLTowerCatapult poses both and scales him).
The first engine's bed (SM_CatTower_Bed: the mobile catapult's rig stood on it) is deleted: nothing uses it.
"""
import json
import os

import unreal

ROOT = os.path.abspath(unreal.Paths.project_dir())
TOOLS = os.environ.get("VL_TOOLS") or os.path.join(ROOT, "Tools")
ART = os.path.join(ROOT, "SourceArt", "Units", "CatapultTower")
MAN = os.path.join(ROOT, "SourceArt", "Units", "Catapult", "SM_Crewman.json")
DST = "/Game/Units/CatapultTower"
CREW = "/Game/Units/Catapult/Crew"
RD_MAT = "/Game/Redesign/Materials"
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

with open(os.path.join(ART, "SM_CatTowerEngine.json")) as f:
    rig = json.load(f)
with open(MAN) as f:
    man = json.load(f)


def material(slot):
    key = slot[3:] if slot.startswith("RD_") else slot
    if key == "ember":
        return eal.load_asset("/Game/Units/Catapult/MI_Cat_ember")
    return eal.load_asset(RD_MAT + "/MI_RD_" + key)


def mesh(name):
    task = unreal.AssetImportTask()
    task.filename = os.path.join(ART, name + ".glb")
    task.destination_path = DST
    task.automated = True
    task.replace_existing = True
    task.save = False
    task.options = G["pipeline"]()
    tools.import_asset_tasks([task])
    sm = eal.load_asset(DST + "/" + name)
    if not isinstance(sm, unreal.StaticMesh):
        raise RuntimeError("not imported: " + name)
    new, missing = [], []
    for m in sm.get_editor_property("static_materials"):
        slot = str(m.get_editor_property("material_slot_name"))
        mi = material(slot)
        if mi is None:
            missing.append(slot)
            mi = m.get_editor_property("material_interface")
        new.append(unreal.StaticMaterial(material_interface=mi, material_slot_name=m.get_editor_property("material_slot_name"),
                                         uv_channel_data=m.get_editor_property("uv_channel_data")))
    sm.set_editor_property("static_materials", new)
    eal.save_loaded_asset(sm, False)
    b = sm.get_bounding_box()
    print("%-22s %5d tris, %d slots, bounds (%.0f %.0f %.0f)..(%.0f %.0f %.0f)%s" % (name, sm.get_num_triangles(0), len(new), b.min.x, b.min.y, b.min.z, b.max.x, b.max.y, b.max.z,
                                                                                    (" MISSING " + ",".join(missing)) if missing else ""))
    return sm


def part(name, parent, pivot, sm=None):
    """Art (x, y, z) metres, facing -Y  ->  character space cm, X forward, Y right, Z up."""
    p = unreal.VLPart()
    p.set_editor_property("name", name)
    p.set_editor_property("parent", parent or "None")
    p.set_editor_property("pivot", unreal.Vector(-pivot[1] * 100.0, -pivot[0] * 100.0, pivot[2] * 100.0))
    if sm:
        p.set_editor_property("mesh", sm)
    return p


parts = []
for key, d in rig["parts"].items():
    parts.append(part(key, d.get("parent", ""), d["pivot"], mesh(d["mesh"]) if d.get("mesh") else None))
mesh(rig["shot"])
for name in rig.get("fragments", []):       # the boulder's burning pieces (UVLSiege::Shatter)
    mesh(name)
stand = rig["parts"]["StandCrank"]["pivot"]
parts.append(part("CrewRoot", "", stand))
for key, d in man["parts"].items():
    sm = eal.load_asset(CREW + "/" + d["mesh"]) if d.get("mesh") else None
    if d.get("mesh") and sm is None:
        raise RuntimeError("no %s/%s (Tools/ue/import_catapult.py first)" % (CREW, d["mesh"]))
    pivot = [stand[i] + d["pivot"][i] for i in range(3)]
    parts.append(part("Crew" + key, ("Crew" + d["parent"]) if d.get("parent") else "CrewRoot", pivot, sm))

path = DA_DIR + "/" + DA
if eal.does_asset_exist(path):
    da = eal.load_asset(path)
else:
    factory = unreal.DataAssetFactory()
    factory.set_editor_property("data_asset_class", unreal.VLCharacterData)
    da = tools.create_asset(DA, DA_DIR, unreal.VLCharacterData, factory)
da.set_editor_property("parts", parts)
da.set_editor_property("height", float(rig.get("height", 2.0)) * 100.0)
da.set_editor_property("radius", float(rig.get("radius", 0.8)) * 100.0)
da.set_editor_property("mesh_yaw", float(rig.get("mesh_yaw", -90.0)))
da.set_editor_property("stride_length", float(rig.get("stride", 2.5)) * 100.0)
da.set_editor_property("elbow_rest_l", float(man.get("elbow_l", 0.0)))
da.set_editor_property("elbow_rest_r", float(man.get("elbow_r", 0.0)))
da.set_editor_property("has_sheath", False)
flash = "/Game/Voxel/Materials/M_KingFlash"
if eal.does_asset_exist(flash):
    da.set_editor_property("flash_material", eal.load_asset(flash))
eal.save_loaded_asset(da, False)
print("%s: %d parts (%d the crewman's)" % (DA, len(parts), len(man["parts"]) + 1))
old = DST + "/SM_CatTower_Bed"
if eal.does_asset_exist(old):
    print("the first engine's bed deleted:", eal.delete_asset(old))
print("CATAPULT TOWER IMPORT OK")
