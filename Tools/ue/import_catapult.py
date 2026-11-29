"""The Catapult and its Siege Workshop -> the project (run inside the editor, after Tools/blender/assets/catapult.py and
siege_workshop.py):

    python3 Tools/ue_py.py Tools/ue/import_catapult.py

  SourceArt/Meshes/SM_Catapult_<Part>.gltf  -> /Game/Voxel/Troops/Catapult   (the parts; each mesh's origin is its joint)
  SourceArt/Meshes/SM_Catapult.json         -> /Game/Voxel/Troops/Catapult/DA_Catapult (VLCharacterData: AVLTroop builds
                                               the figure from it, UVLCatapultCombat moves the arm, the wheels, the rope)
  SM_CatapultStone, SM_SiegeWorkshop        -> /Game/Voxel/Meshes            (Tools/ue/import_assets.py, as any building)

The catapult is built as the buildings are (voxlib's tiling textures), so its parts take the buildings' materials
(MI_Vox_<slot>), not the troops' vertex-colour ones (MI_King_<slot>): the wood, stone and iron read as the workshop's.
Its banner is the "cloth" slot (MI_Vox_cloth: it sways); an enemy catapult gets MI_Vox_cloth_Enemy by its name
(AVLKing's VLEnemyTwin), red. "Body" and "Chest" are joints without a mesh: the engine's figure wants them.
It is modelled facing -Y in Blender, which is +Y in Unreal; the unit's forward is +X, so MeshYaw = -90.
"""
import json
import os

import unreal

ROOT = os.path.abspath(unreal.Paths.project_dir())
SRC = os.path.join(ROOT, "SourceArt", "Meshes")
DST = "/Game/Voxel/Troops/Catapult"
DA = "DA_Catapult"
MAT_DIR = "/Game/Voxel/Materials"
eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()

with open(os.path.join(SRC, "SM_Catapult.json")) as f:
    info = json.load(f)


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


parts = []
for part, d in info["parts"].items():
    x, y, z = d["pivot"]
    p = unreal.VLPart()
    p.set_editor_property("name", part)
    p.set_editor_property("parent", d.get("parent", "") or "None")
    # Blender (x, y, z) metres, facing -Y  ->  character space cm, X forward, Y right, Z up:  forward = -y, right = -x
    p.set_editor_property("pivot", unreal.Vector(-y * 100.0, -x * 100.0, z * 100.0))
    if d.get("mesh"):
        path = os.path.join(SRC, d["mesh"] + ".gltf")
        if not os.path.exists(path):
            print("missing", path)
            continue
        task = unreal.AssetImportTask()
        task.filename = path
        task.destination_path = DST
        task.automated = True
        task.replace_existing = True
        task.save = False
        task.options = pipeline()
        tools.import_asset_tasks([task])
        sm = eal.load_asset(DST + "/" + d["mesh"])
        if not sm:
            print("import failed", d["mesh"])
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
        p.set_editor_property("mesh", sm)
        b = sm.get_bounding_box()
        print("%s: pivot (%.0f %.0f %.0f), %d slots, bounds (%.0f %.0f %.0f)..(%.0f %.0f %.0f)%s" % (
            part, -y * 100, -x * 100, z * 100, len(new), b.min.x, b.min.y, b.min.z, b.max.x, b.max.y, b.max.z,
            (" MISSING " + ",".join(missing)) if missing else ""))
    parts.append(p)

path = DST + "/" + DA
if eal.does_asset_exist(path):
    da = eal.load_asset(path)
else:
    factory = unreal.DataAssetFactory()
    factory.set_editor_property("data_asset_class", unreal.VLCharacterData)
    da = tools.create_asset(DA, DST, unreal.VLCharacterData, factory)
da.set_editor_property("parts", parts)
da.set_editor_property("height", float(info.get("height", 2.0)) * 100.0)
da.set_editor_property("radius", float(info.get("radius", 0.8)) * 100.0)
da.set_editor_property("mesh_yaw", float(info.get("mesh_yaw", -90.0)))
da.set_editor_property("stride_length", float(info.get("stride", 2.5)) * 100.0)
da.set_editor_property("has_sheath", False)
flash = MAT_DIR + "/M_KingFlash"
if eal.does_asset_exist(flash):
    da.set_editor_property("flash_material", eal.load_asset(flash))     # (the white flash of a blow, as every unit's)
eal.save_loaded_asset(da, False)
print("%s: %d parts, height %.0f, radius %.0f" % (DA, len(parts), da.get_editor_property("height"), da.get_editor_property("radius")))

# the stone in flight and the workshop: plain meshes, as any building's
PARTS = ["meshes"]
ONLY = ["SM_CatapultStone", "SM_SiegeWorkshop"]
exec(open(os.path.join(ROOT, "Tools", "ue", "import_assets.py")).read())
