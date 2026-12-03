"""The ships' wrecks into /Game/FX/water/Wrecks (run inside the editor, after Tools/blender/assets/ship_wrecks.py):

    python Tools/ue_py.py Tools/ue/import_wrecks.py

Each SourceArt/Meshes/SM_<Ship>_Wreck*.gltf is imported as import_assets.py imports a mesh (its slots get their
MI_Vox_<slot>), without collision; a PIECE (_WreckA, _WreckB) then gets one box as its simple collision, which is what
Chaos moves it by when it breaks off (UVLWaterFX::BeginSink), and no Nanite (it lives a few seconds).
"""
import glob
import json
import os

import unreal

HERE = os.path.join(os.path.abspath(unreal.Paths.project_dir()), "Tools", "ue")        # (import_assets.py: its pipeline)
SRC = globals().get("SRC") or os.path.join(os.path.abspath(unreal.Paths.project_dir()), "SourceArt", "Meshes")
DEST = "/Game/FX/water/Wrecks"
eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
ns = {"PARTS": ["none"], "unreal": unreal, "__name__": "import_assets"}
exec(open(os.path.join(HERE, "import_assets.py")).read(), ns)       # (its pipeline() and MAT_DIR; PARTS none: it imports nothing itself)

n = 0
for path in sorted(glob.glob(os.path.join(SRC, "SM_*_Wreck*.gltf"))):
    name = os.path.splitext(os.path.basename(path))[0]
    task = unreal.AssetImportTask()
    task.filename = path
    task.destination_path = DEST
    task.automated = True
    task.replace_existing = True
    task.save = False
    task.options = ns["pipeline"]()
    tools.import_asset_tasks([task])
    for p in [str(x) for x in task.get_editor_property("imported_object_paths")]:
        sm = unreal.load_object(None, p)
        if not isinstance(sm, unreal.StaticMesh):
            continue
        new, missing = [], []
        for m in sm.get_editor_property("static_materials"):
            slot = str(m.get_editor_property("material_slot_name"))
            mi = eal.load_asset(ns["MAT_DIR"] + "/MI_Vox_" + (slot[4:] if slot.startswith("Vox_") else slot))
            if mi is None:
                missing.append(slot)
                mi = m.get_editor_property("material_interface")
            new.append(unreal.StaticMaterial(material_interface=mi, material_slot_name=m.get_editor_property("material_slot_name"),
                                             uv_channel_data=m.get_editor_property("uv_channel_data")))
        sm.set_editor_property("static_materials", new)
        piece = not name.endswith("_Wreck")
        if piece:
            unreal.EditorStaticMeshLibrary.remove_collisions(sm)
            unreal.EditorStaticMeshLibrary.add_simple_collisions(sm, unreal.ScriptCollisionShapeType.BOX)
            body = sm.get_editor_property("body_setup")
            body.set_editor_property("collision_trace_flag", unreal.CollisionTraceFlag.CTF_USE_SIMPLE_AS_COMPLEX)
        eal.save_loaded_asset(sm, False)
        b = sm.get_bounding_box()
        print("%s: %d slots, %d tris, bounds (%.0f %.0f %.0f)..(%.0f %.0f %.0f)%s%s" % (
            sm.get_name(), len(new), sm.get_num_triangles(0), b.min.x, b.min.y, b.min.z, b.max.x, b.max.y, b.max.z,
            ", a box to fall by" if piece else "", (" MISSING " + ",".join(missing)) if missing else ""))
        n += 1
print("wrecks imported:", n)
