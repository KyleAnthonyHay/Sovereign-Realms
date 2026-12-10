"""Imports the buildings' sections (Tools/fx/building_breaks.py) into the project (run inside the editor):

    python Tools/ue_py.py Tools/ue/import_fx_breaks.py
    python Tools/ue_py.py -c "ONLY=['SM_Castle']; exec(open(r'<abs>/Tools/ue/import_fx_breaks.py').read())"

  Saved/FXBreak/<mesh>_BrkBase.gltf, <mesh>_Brk<n>.gltf  ->  /Game/FX/vfx/Break   (slots get their MI_Vox_<slot>; no
                                                              collision: the game gives each section a box)
ONLY: building mesh names (SM_Castle) whose sections to import; without it, all of them. Sections of a building that
are no longer in Saved/FXBreak (it is cut into fewer now) are deleted from the project.
KIND='Grd' before exec: the grid fragments of Tools/fx/building_grid.py instead (<mesh>_GrdBase, <mesh>_Grd<n>): the
second-generation maps' collapse. Default 'Brk': the sections.
"""
import glob
import os
import re

import unreal

ROOT = os.path.abspath(unreal.Paths.project_dir())
SRC = os.path.join(ROOT, "Saved", "FXBreak")
DEST = "/Game/FX/vfx/Break"
MAT_DIR = "/Game/Voxel/Materials"
ONLY = globals().get("ONLY")
KIND = globals().get("KIND", "Brk")
eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()


def pipeline():
    pipe = unreal.InterchangeGenericAssetsPipeline()
    pipe.set_editor_property("asset_type_sub_folders", False)
    pipe.set_editor_property("scene_name_sub_folder", False)
    mp = pipe.get_editor_property("material_pipeline")
    mp.set_editor_property("import_materials", False)
    mp.get_editor_property("texture_pipeline").set_editor_property("import_textures", False)
    me = pipe.get_editor_property("mesh_pipeline")
    me.set_editor_property("collision", False)
    me.set_editor_property("build_nanite", False)
    me.set_editor_property("generate_lightmap_u_vs", False)
    cm = pipe.get_editor_property("common_meshes_properties")
    cm.set_editor_property("recompute_normals", False)
    cm.set_editor_property("recompute_tangents", True)
    cm.set_editor_property("use_full_precision_u_vs", True)
    cm.set_editor_property("remove_degenerates", False)
    cm.set_editor_property("vertex_color_import_option", unreal.InterchangeVertexColorImportOption.IVCIO_REPLACE)
    override = unreal.InterchangePipelineStackOverride()
    override.add_pipeline(pipe)
    return override


def building_of(name):
    m = re.match(r"(.+)_%s(Base|\d+)$" % KIND, name)
    return m.group(1) if m else None


def main():
    paths = [p for p in sorted(glob.glob(os.path.join(SRC, "*_%s*.gltf" % KIND)))
             if building_of(os.path.splitext(os.path.basename(p))[0]) and (not ONLY or building_of(os.path.splitext(os.path.basename(p))[0]) in ONLY)]
    names = set(os.path.splitext(os.path.basename(p))[0] for p in paths)
    n = 0
    for path in paths:
        name = os.path.splitext(os.path.basename(path))[0]
        task = unreal.AssetImportTask()
        task.filename = path
        task.destination_path = DEST
        task.automated = True
        task.replace_existing = True
        task.save = False
        task.options = pipeline()
        tools.import_asset_tasks([task])
        for p in [str(x) for x in task.get_editor_property("imported_object_paths")]:
            sm = unreal.load_object(None, p)
            if not isinstance(sm, unreal.StaticMesh):
                continue
            new, missing = [], []
            for m in sm.get_editor_property("static_materials"):
                slot = str(m.get_editor_property("material_slot_name"))
                key = slot[4:] if slot.startswith("Vox_") else slot
                mi = eal.load_asset(MAT_DIR + "/MI_Vox_" + key)
                if mi is None:
                    missing.append(slot)
                    mi = m.get_editor_property("material_interface")
                new.append(unreal.StaticMaterial(material_interface=mi, material_slot_name=m.get_editor_property("material_slot_name"),
                                                 uv_channel_data=m.get_editor_property("uv_channel_data")))
            sm.set_editor_property("static_materials", new)
            eal.save_loaded_asset(sm, False)
            b = sm.get_bounding_box()
            print("%s: %d slots, %d tris, bounds (%.0f %.0f %.0f)..(%.0f %.0f %.0f)%s" % (
                sm.get_name(), len(new), sm.get_num_triangles(0), b.min.x, b.min.y, b.min.z, b.max.x, b.max.y, b.max.z,
                (" MISSING " + ",".join(missing)) if missing else ""))
            n += 1
    # sections the cut no longer makes
    gone = 0
    buildings = set(building_of(x) for x in names)
    for asset in eal.list_assets(DEST, recursive=False) if eal.does_directory_exist(DEST) else []:
        aname = asset.split("/")[-1].split(".")[0]
        if building_of(aname) in buildings and aname not in names:
            eal.delete_asset(asset.split(".")[0])
            gone += 1
    print("sections imported: %d%s" % (n, (", %d old one(s) deleted" % gone) if gone else ""))


main()
