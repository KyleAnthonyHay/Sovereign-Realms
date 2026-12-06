"""The Valley's ground seen from far off: no stripes on the slab-stepped slopes (the open 5.9 editor; no rebake).

    python Tools/ue_py.py Tools/ue59/valley_ground_material.py

The stripes (the owner, 2026-12-05: "banding when zoomed out all the way"): a gentle slope is a stair of eighth and
quarter slabs, and each low riser faces the horizon, so the sun lights it as a wall: bright towards the sun, unlit away
from it, next to treads that are lit as ground. Close by that is the blocky look. From the overview a riser is a fifth of
a pixel and the treads a pixel or two, and what the renderer can keep of thousands of such lines is their moire: broad
bands along the contours. It is the direct light on the risers' normals alone (it is there with the shadows, the ambient
occlusion and Lumen off, and gone in an unlit view).

M_ValGround is M_Voxel with one thing more: beyond FlatNear (200 m) from the camera the shading normal of every face
eases to straight up, complete at FlatFar (600 m), times FarFlat. A far slope is then lit as the ground it is; close in
nothing changes. The Valley's surfaces that lie on the slopes (grass, path, gravel, cobble, dirt, mossy stone) get
instances of it (MI_Val_ground_<slot>, the numbers of the instance they replace) on the playable ground's meshes
SM_ValleyGround_*. Rock and the grass's tall sides keep M_Voxel: a cliff is still lit as a cliff from any distance.
Tools/ue59/build_valley.py's bake uses the same instances (ground_material).
"""
import unreal

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
MP = unreal.MaterialProperty
if unreal.get_editor_subsystem(unreal.LevelEditorSubsystem) is None:
    raise RuntimeError("the editor's, not a game's")
MATS, UE59, VALLEY = "/Game/Voxel/Materials", "/Game/UE59/Materials", "/Game/UE59/Valley"
GROUND_SLOTS = ("grass", "path", "gravel", "cobble", "dirt", "stone_mossy")
FLAT_NEAR, FLAT_FAR = 20000.0, 60000.0


def build_master():
    path = UE59 + "/M_ValGround"
    if eal.does_asset_exist(path):
        mat = eal.load_asset(path)
        mel.delete_all_material_expressions(mat)
    else:
        mat = tools.create_asset("M_ValGround", UE59, unreal.Material, unreal.MaterialFactoryNew())

    def node(cls, x, y, **props):
        e = mel.create_material_expression(mat, cls, x, y)
        for k, v in props.items():
            e.set_editor_property(k, v)
        return e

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
    # ---- the far ground: the normal eased to straight up with the distance from the camera
    cam = node(unreal.MaterialExpressionCameraPositionWS, -1500, 700)
    pos = node(unreal.MaterialExpressionWorldPosition, -1500, 800)
    dist = node(unreal.MaterialExpressionDistance, -1250, 740)
    mel.connect_material_expressions(cam, "", dist, "A")
    mel.connect_material_expressions(pos, "", dist, "B")
    near = node(unreal.MaterialExpressionScalarParameter, -1250, 900, parameter_name="FlatNear", default_value=FLAT_NEAR)
    far = node(unreal.MaterialExpressionScalarParameter, -1250, 1000, parameter_name="FlatFar", default_value=FLAT_FAR)
    sub = node(unreal.MaterialExpressionSubtract, -1000, 760)
    span = node(unreal.MaterialExpressionSubtract, -1000, 940)
    mel.connect_material_expressions(dist, "", sub, "A")
    mel.connect_material_expressions(near, "", sub, "B")
    mel.connect_material_expressions(far, "", span, "A")
    mel.connect_material_expressions(near, "", span, "B")
    div = node(unreal.MaterialExpressionDivide, -820, 820)
    mel.connect_material_expressions(sub, "", div, "A")
    mel.connect_material_expressions(span, "", div, "B")
    sat = node(unreal.MaterialExpressionSaturate, -660, 820)
    mel.connect_material_expressions(div, "", sat, "")
    amount = node(unreal.MaterialExpressionScalarParameter, -660, 940, parameter_name="FarFlat", default_value=1.0)
    t = node(unreal.MaterialExpressionMultiply, -500, 860)
    mel.connect_material_expressions(sat, "", t, "A")
    mel.connect_material_expressions(amount, "", t, "B")
    vn = node(unreal.MaterialExpressionVertexNormalWS, -660, 640)
    up = node(unreal.MaterialExpressionConstant3Vector, -660, 720, constant=unreal.LinearColor(0.0, 0.0, 1.0, 0.0))
    lerp = node(unreal.MaterialExpressionLinearInterpolate, -340, 700)
    mel.connect_material_expressions(vn, "", lerp, "A")
    mel.connect_material_expressions(up, "", lerp, "B")
    mel.connect_material_expressions(t, "", lerp, "Alpha")
    norm = node(unreal.MaterialExpressionNormalize, -180, 700)
    mel.connect_material_expressions(lerp, "", norm, "")
    mat.set_editor_property("tangent_space_normal", False)
    mel.connect_material_property(norm, "", MP.MP_NORMAL)
    mel.set_material_usage(mat, unreal.MaterialUsage.MATUSAGE_NANITE)
    mel.recompile_material(mat)
    eal.save_loaded_asset(mat, False)
    return mat


def ground_instance(slot, master):
    src_path = (UE59 + "/MI_Val_" + slot) if slot in ("snow", "path", "farleaf") else (MATS + "/MI_Vox_" + slot)
    src = eal.load_asset(src_path)
    name = "MI_Val_ground_" + slot
    path = UE59 + "/" + name
    mi = eal.load_asset(path) if eal.does_asset_exist(path) else tools.create_asset(name, UE59, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(mi, master)
    mel.set_material_instance_texture_parameter_value(mi, "Tex", mel.get_material_instance_texture_parameter_value(src, "Tex"))
    mel.set_material_instance_vector_parameter_value(mi, "Tint", mel.get_material_instance_vector_parameter_value(src, "Tint"))
    for k in ("Roughness", "Metallic", "Specular", "Emissive"):
        mel.set_material_instance_scalar_parameter_value(mi, k, mel.get_material_instance_scalar_parameter_value(src, k))
    mel.update_material_instance(mi)
    eal.save_loaded_asset(mi, False)
    return src, mi


def assign(swap):
    """swap: {the old material's path name: the ground instance}. On every SM_ValleyGround_* mesh."""
    n = m = 0
    for path in eal.list_assets(VALLEY, recursive=False, include_folder=False):
        if "/SM_ValleyGround_" not in path:
            continue
        mesh = eal.load_asset(path)
        mats = list(mesh.get_editor_property("static_materials"))
        changed = False
        for i, sm in enumerate(mats):
            mi = sm.get_editor_property("material_interface")
            new = swap.get(mi.get_path_name()) if mi else None
            if new:
                mesh.set_material(i, new)
                changed = True
                m += 1
        if changed:
            eal.save_loaded_asset(mesh, False)
            n += 1
    return n, m


master = build_master()
swap = {}
for slot in GROUND_SLOTS:
    src, mi = ground_instance(slot, master)
    swap[src.get_path_name()] = mi
meshes, slots = assign(swap)
print("valley ground: M_ValGround, %d instances; %d ground meshes, %d slots moved to them" % (len(swap), meshes, slots))
