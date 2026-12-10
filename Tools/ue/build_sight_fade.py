"""The things that fade out of the camera's way (the open editor):

    python Tools/ue_py.py Tools/ue/build_sight_fade.py

The Battlefield (shallow) overview looks along the ground, and what stands between the eye and the place it looks at
hides that place: the camera goes OVER the big things (buildings, cliffs: UVLCameraGround::SightRise) and the small
ones FADE (the owner, 2026-12-06: "go over big things, fade small things"). This makes the fading:

  MPC_Sight (/Game/FX/camera)   what the game says each frame (UVLCameraGround::SetSight): SightEye, SightFocus (world),
                                SightRadius (cm round the focus; the cone narrows to SightRadiusEye at the eye),
                                SightOn (0: nothing fades), SightMin (what is left of a faded pixel, 0.15).
  M_VoxFade (/Game/Voxel/Materials)   M_Voxel, masked: a pixel inside the cone from the eye to the disc round the focus
                                is dithered away to SightMin (DitherTemporalAA), eased at the cone's edge and before
                                the focus; not in the shadow pass (a faded tree keeps its shadow). One collection, no
                                material instance made at run time, nothing per object.
  MI_Fade_<slot>                the MI_Vox_<slot> of the trees', bushes', rocks' and tall grass's slots, on M_VoxFade,
                                set on those meshes (SM_Tree2_*, SM_Bush_*, SM_Rock_*, SM_TallGrass_*). Buildings,
                                terrain and everything else keep MI_Vox_<slot> on the opaque M_Voxel.
"""
import unreal

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
MP = unreal.MaterialProperty
if unreal.get_editor_subsystem(unreal.LevelEditorSubsystem) is None:
    raise RuntimeError("the editor's, not a game's")
MATS, MESHES, CAM = "/Game/Voxel/Materials", "/Game/Voxel/Meshes", "/Game/FX/camera"
FADING = ("SM_Tree2_", "SM_Bush_", "SM_Rock_", "SM_TallGrass_")


def collection():
    path = CAM + "/MPC_Sight"
    c = eal.load_asset(path) if eal.does_asset_exist(path) else tools.create_asset("MPC_Sight", CAM, unreal.MaterialParameterCollection, unreal.MaterialParameterCollectionFactoryNew())
    scalars, vectors = [], []
    for name, value in (("SightRadius", 600.0), ("SightRadiusEye", 60.0), ("SightOn", 0.0), ("SightMin", 0.15)):
        p = unreal.CollectionScalarParameter()
        p.set_editor_property("parameter_name", name)
        p.set_editor_property("default_value", value)
        scalars.append(p)
    for name in ("SightEye", "SightFocus"):
        p = unreal.CollectionVectorParameter()
        p.set_editor_property("parameter_name", name)
        p.set_editor_property("default_value", unreal.LinearColor(0, 0, 0, 0))
        vectors.append(p)
    have = [str(p.get_editor_property("parameter_name")) for p in c.get_editor_property("scalar_parameters")] + [str(p.get_editor_property("parameter_name")) for p in c.get_editor_property("vector_parameters")]
    if sorted(have) != sorted(["SightRadius", "SightRadiusEye", "SightOn", "SightMin", "SightEye", "SightFocus"]):
        c.set_editor_property("scalar_parameters", scalars)
        c.set_editor_property("vector_parameters", vectors)
    eal.save_loaded_asset(c, False)
    return c


def build_master(c):
    path = MATS + "/M_VoxFade"
    if eal.does_asset_exist(path):
        mat = eal.load_asset(path)
        mel.delete_all_material_expressions(mat)
    else:
        mat = tools.create_asset("M_VoxFade", MATS, unreal.Material, unreal.MaterialFactoryNew())

    def node(cls, x, y, **props):
        e = mel.create_material_expression(mat, cls, x, y)
        for k, v in props.items():
            e.set_editor_property(k, v)
        return e

    def param(name, x, y):
        return node(unreal.MaterialExpressionCollectionParameter, x, y, collection=c, parameter_name=name)

    # ---- M_Voxel's own graph (Tools/ue/import_assets.py build_materials)
    tex = node(unreal.MaterialExpressionTextureSampleParameter2D, -900, -200, parameter_name="Tex", texture=eal.load_asset("/Game/Voxel/Textures/T_Vox_stone"))
    vc = node(unreal.MaterialExpressionVertexColor, -900, 100)
    tint = node(unreal.MaterialExpressionVectorParameter, -900, 300, parameter_name="Tint", default_value=unreal.LinearColor(1, 1, 1, 1))
    mul = node(unreal.MaterialExpressionMultiply, -600, -100)
    mul2 = node(unreal.MaterialExpressionMultiply, -400, -100)
    mel.connect_material_expressions(tex, "RGB", mul, "A")
    mel.connect_material_expressions(vc, "", mul, "B")
    mel.connect_material_expressions(mul, "", mul2, "A")
    mel.connect_material_expressions(tint, "", mul2, "B")
    mel.connect_material_property(mul2, "", MP.MP_BASE_COLOR)
    rough = node(unreal.MaterialExpressionScalarParameter, -400, 150, parameter_name="Roughness", default_value=0.9)
    metal = node(unreal.MaterialExpressionScalarParameter, -400, 250, parameter_name="Metallic", default_value=0.0)
    spec = node(unreal.MaterialExpressionScalarParameter, -400, 350, parameter_name="Specular", default_value=0.25)
    mel.connect_material_property(rough, "", MP.MP_ROUGHNESS)
    mel.connect_material_property(metal, "", MP.MP_METALLIC)
    mel.connect_material_property(spec, "", MP.MP_SPECULAR)
    em = node(unreal.MaterialExpressionScalarParameter, -400, 480, parameter_name="Emissive", default_value=0.0)
    emul = node(unreal.MaterialExpressionMultiply, -200, 420)
    mel.connect_material_expressions(mul2, "", emul, "A")
    mel.connect_material_expressions(em, "", emul, "B")
    mel.connect_material_property(emul, "", MP.MP_EMISSIVE_COLOR)
    # ---- out of the camera's way
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    code = node(unreal.MaterialExpressionCustom, -1100, 800)
    code.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    code.set_editor_property("description", "SightFade")
    names = ["P", "Eye", "Focus", "Radius", "RadiusEye", "On", "Least"]
    inputs = []
    for n in names:
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", n)
        inputs.append(ci)
    code.set_editor_property("inputs", inputs)
    code.set_editor_property("code", "\n".join([
        "float3 EF = Focus - Eye;",
        "float t = dot(P - Eye, EF) / max(dot(EF, EF), 1.0);",                 # 0 at the eye .. 1 at the focus
        "float3 C = Eye + saturate(t) * EF;",
        "float R = max(lerp(RadiusEye, Radius, saturate(t)), 1.0);",
        "float d = length(P - C);",
        "float k = (1.0 - smoothstep(0.55 * R, R, d)) * smoothstep(-0.06, 0.0, t) * (1.0 - smoothstep(0.80, 0.97, t));",
        "return lerp(1.0, Least, saturate(k * On));"]))
    pos = node(unreal.MaterialExpressionWorldPosition, -1500, 700)
    eye = param("SightEye", -1500, 800)
    foc = param("SightFocus", -1500, 900)
    rad = param("SightRadius", -1500, 1000)
    rade = param("SightRadiusEye", -1500, 1080)
    on = param("SightOn", -1500, 1160)
    least = param("SightMin", -1500, 1240)
    mel.connect_material_expressions(pos, "", code, "P")
    for src, name in ((eye, "Eye"), (foc, "Focus"), (rad, "Radius"), (rade, "RadiusEye"), (on, "On"), (least, "Least")):
        mel.connect_material_expressions(src, "", code, name)
    dither = node(unreal.MaterialExpressionMaterialFunctionCall, -760, 800)
    dither.set_material_function(unreal.load_asset("/Engine/Functions/Engine_MaterialFunctions02/Utility/DitherTemporalAA"))
    mel.connect_material_expressions(code, "", dither, "Alpha Threshold")
    one = node(unreal.MaterialExpressionConstant, -760, 960, r=1.0)
    sw = node(unreal.MaterialExpressionShadowReplace, -520, 860)          # (a faded tree keeps its whole shadow)
    mel.connect_material_expressions(dither, "", sw, "Default")
    mel.connect_material_expressions(one, "", sw, "Shadow")
    mel.connect_material_property(sw, "", MP.MP_OPACITY_MASK)
    mel.set_material_usage(mat, unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
    mel.set_material_usage(mat, unreal.MaterialUsage.MATUSAGE_NANITE)
    mel.recompile_material(mat)
    eal.save_loaded_asset(mat, False)
    return mat


def fade_instance(src, master):
    name = src.get_name().replace("MI_Vox_", "MI_Fade_")
    path = MATS + "/" + name
    mi = eal.load_asset(path) if eal.does_asset_exist(path) else tools.create_asset(name, MATS, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(mi, master)
    mel.set_material_instance_texture_parameter_value(mi, "Tex", mel.get_material_instance_texture_parameter_value(src, "Tex"))
    mel.set_material_instance_vector_parameter_value(mi, "Tint", mel.get_material_instance_vector_parameter_value(src, "Tint"))
    for k in ("Roughness", "Metallic", "Specular", "Emissive"):
        mel.set_material_instance_scalar_parameter_value(mi, k, mel.get_material_instance_scalar_parameter_value(src, k))
    mel.update_material_instance(mi)
    eal.save_loaded_asset(mi, False)
    return mi


c = collection()
master = build_master(c)
made, meshes, slots, skipped = {}, 0, 0, set()
for path in eal.list_assets(MESHES, recursive=False, include_folder=False):
    name = path.rsplit("/", 1)[-1].split(".")[0]
    if not name.startswith(FADING):
        continue
    mesh = eal.load_asset(path)
    if not isinstance(mesh, unreal.StaticMesh):
        continue
    changed = False
    for i, sm in enumerate(mesh.get_editor_property("static_materials")):
        mi = sm.get_editor_property("material_interface")
        if not mi or mi.get_name().startswith("MI_Fade_"):
            continue
        if not mi.get_name().startswith("MI_Vox_") or mi.get_base_material().get_name() != "M_Voxel":
            skipped.add(mi.get_name())
            continue
        key = mi.get_path_name()
        if key not in made:
            made[key] = fade_instance(mi, master)
        mesh.set_material(i, made[key])
        changed = True
        slots += 1
    if changed:
        eal.save_loaded_asset(mesh, False)
        meshes += 1
print("sight fade: MPC_Sight, M_VoxFade, %d instances (%s); %d meshes, %d slots; left alone: %s" % (
    len(made), ", ".join(sorted(m.get_name() for m in made.values())), meshes, slots, sorted(skipped)))
