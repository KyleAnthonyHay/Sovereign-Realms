"""The catapult of the redesign and its crewman -> the project (run inside the editor, or headless:

    python Tools/ue_py.py Tools/ue/import_catapult.py
    UnrealEditor-Cmd <project> -run=pythonscript -script=<abs>/Tools/ue/import_catapult.py -nullrhi -unattended

after Tools/units/catapult_art.py (the machine: rdkit .glb parts) and Tools/units/crewman.py (the man: the troops'
.gltf parts), both written to SourceArt/Units/Catapult (VL_CATAPULT_ART: another folder).

  SM_Catapult_<Part>.glb   -> /Game/Units/Catapult        the machine's parts, the redesign's materials (MI_RD_<slot>);
                                                          slot "cloth": MI_Cat_cloth (green; MI_Cat_cloth_Enemy red,
                                                          which AVLKing swaps in by its name); slot "ember": MI_Cat_ember
  SM_Catapult_Fireball     -> /Game/Units/Catapult        the shot in flight (UVLSiege)
  SM_Crewman_<Part>.gltf   -> /Game/Units/Catapult/Crew   the crewman's parts, the troops' materials (MI_King_<slot>: the
                                                          rim light, the enemy's red cloth)
  SM_Catapult.json + SM_Crewman.json -> /Game/Voxel/Troops/Catapult/DA_Catapult (VLCharacterData: where AVLTroop looks)

ONE rig holds both: the machine's parts, then the crewman's, each named "Crew<Part>" and hung from the joint
"CrewRoot" (the ground between his feet; it starts at the machine's "StandCrank"). So the man is built, hidden by the
fog, flashed, replicated and removed with the machine, and UVLCatapultCombat moves him by the same rig calls.
Modelled facing -Y in Blender axes, which is +Y in Unreal; a unit's forward is +X, so MeshYaw = -90 (both).
"""
import json
import os

import unreal

ROOT = os.path.abspath(unreal.Paths.project_dir())
ART = os.environ.get("VL_CATAPULT_ART") or os.path.join(ROOT, "SourceArt", "Units", "Catapult")
DST = "/Game/Units/Catapult"
CREW = DST + "/Crew"
DA_DIR, DA = "/Game/Voxel/Troops/Catapult", "DA_Catapult"
RD_MAT = "/Game/Redesign/Materials"
KING_MAT = "/Game/Voxel/Materials"
eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()

with open(os.path.join(ART, "SM_Catapult.json")) as f:
    rig = json.load(f)
with open(os.path.join(ART, "SM_Crewman.json")) as f:
    man = json.load(f)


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


def cloth():
    """MI_Cat_cloth and its enemy twin: the redesign's block material on the plain paint texture, tinted."""
    out = None
    for name, tint in (("MI_Cat_cloth", (0.10, 0.30, 0.05)), ("MI_Cat_cloth_Enemy", (0.50, 0.035, 0.025))):
        path = DST + "/" + name
        mi = eal.load_asset(path) if eal.does_asset_exist(path) else tools.create_asset(name, DST, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        mel.set_material_instance_parent(mi, eal.load_asset(RD_MAT + "/M_RD_Block"))
        mel.set_material_instance_texture_parameter_value(mi, "Tex", eal.load_asset("/Game/Redesign/Textures/T_RD_paint"))
        for k, v in dict(EdgeDark=1.0, EdgeMid=1.0, EdgeLight=1.0, Roughness=0.9, Specular=0.1).items():
            mel.set_material_instance_scalar_parameter_value(mi, k, v)
        mel.set_material_instance_vector_parameter_value(mi, "Tint", unreal.LinearColor(tint[0], tint[1], tint[2], 1.0))
        mel.update_material_instance(mi)
        eal.save_loaded_asset(mi, False)
        out = out or mi
    return out


CLOTH = cloth()


def ember():
    """MI_Cat_ember: the coals in the shot. The redesign's block material, glowing a deep orange, flickering."""
    path = DST + "/MI_Cat_ember"
    mi = eal.load_asset(path) if eal.does_asset_exist(path) else tools.create_asset("MI_Cat_ember", DST, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(mi, eal.load_asset(RD_MAT + "/M_RD_Block"))
    mel.set_material_instance_texture_parameter_value(mi, "Tex", eal.load_asset("/Game/Redesign/Textures/T_RD_glow"))
    for k, v in dict(EdgeDark=1.0, EdgeMid=1.0, EdgeLight=1.0, Roughness=0.7, Emissive=1.6, Flicker=0.4).items():
        mel.set_material_instance_scalar_parameter_value(mi, k, v)
    mel.set_material_instance_vector_parameter_value(mi, "Tint", unreal.LinearColor(1.0, 0.30, 0.05, 1.0))
    mel.update_material_instance(mi)
    eal.save_loaded_asset(mi, False)
    return mi


EMBER = ember()


def material(slot):
    if slot.startswith("RD_"):
        key = slot[3:]
        return CLOTH if key == "cloth" else EMBER if key == "ember" else eal.load_asset(RD_MAT + "/MI_RD_" + key)
    key = slot[4:] if slot.startswith("Vox_") else slot
    return eal.load_asset(KING_MAT + "/MI_King_" + key)


def mesh(path, folder):
    name = os.path.splitext(os.path.basename(path))[0]
    task = unreal.AssetImportTask()
    task.filename = path
    task.destination_path = folder
    task.automated = True
    task.replace_existing = True
    task.save = False
    task.options = pipeline()
    tools.import_asset_tasks([task])
    sm = eal.load_asset(folder + "/" + name)
    if not isinstance(sm, unreal.StaticMesh):
        raise RuntimeError("not imported: " + path)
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
    """Blender (x, y, z) metres, facing -Y  ->  character space cm, X forward, Y right, Z up."""
    p = unreal.VLPart()
    p.set_editor_property("name", name)
    p.set_editor_property("parent", parent or "None")
    p.set_editor_property("pivot", unreal.Vector(-pivot[1] * 100.0, -pivot[0] * 100.0, pivot[2] * 100.0))
    if sm:
        p.set_editor_property("mesh", sm)
    return p


parts = []
for key, d in rig["parts"].items():
    sm = mesh(os.path.join(ART, d["mesh"] + ".glb"), DST) if d.get("mesh") else None
    parts.append(part(key, d.get("parent", ""), d["pivot"], sm))
mesh(os.path.join(ART, rig["shot"] + ".glb"), DST)
# the crewman: his own parts under "CrewRoot", which starts where he stands to wind
stand = rig["parts"]["StandCrank"]["pivot"]
parts.append(part("CrewRoot", "", stand))
for key, d in man["parts"].items():
    sm = mesh(os.path.join(ART, d["mesh"] + ".gltf"), CREW) if d.get("mesh") else None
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
flash = KING_MAT + "/M_KingFlash"
if eal.does_asset_exist(flash):
    da.set_editor_property("flash_material", eal.load_asset(flash))
eal.save_loaded_asset(da, False)
print("%s: %d parts (%d the crewman's), height %.0f, radius %.0f" % (DA, len(parts), len(man["parts"]) + 1, da.get_editor_property("height"), da.get_editor_property("radius")))
