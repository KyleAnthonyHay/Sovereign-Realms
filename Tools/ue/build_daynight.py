"""The day and night's assets (/Game/FX/daynight; run inside the editor, or headless:

    UnrealEditor-Cmd <project> -run=pythonscript -script=Tools/ue/build_daynight.py -EnablePlugins=NiagaraToolsets

  MPC_DayNight      what UVLDayNight tells the materials every frame: RimColor (the troops' rim light: colour x
                    strength), LightDir (towards the sun or the moon, whichever is up), CloudTint, Night, StarFade
  M_DN_Star         the stars' cubes: unlit, additive, no fog; StarFade brings them out, each twinkles in its own time
  MI_DN_Ember       the lit head of a torch, the lit glass of a lantern (M_VoxUnit, emissive)
  M_DN_Flame        fire and ember cubes (Niagara mesh particles): unlit, opaque, the particle's colour x "Glow"
  M_DN_Firefly      a firefly (Niagara sprite: a square): unlit, additive, the particle's colour x its alpha
  M_VoxUnit         rebuilt with the rim light (Tools/ue/build_special_materials.py unit(), the material alone)
  M_VoxSky          the clouds' and birds' unlit material, times CloudTint
  NS_TorchFlame, NS_FireflyPocket   the Niagara systems: Tools/ue/build_daynight_fx.py (PARTS=["fx"])

PARTS (a global, optional): any of "mpc", "materials", "unit", "sky", "fx". Default: all.
"""
import os
import unreal

DIR = "/Game/FX/daynight"
MAT_DIR = "/Game/Voxel/Materials"
eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
MP = unreal.MaterialProperty
HERE = os.path.dirname(os.path.abspath(__file__)) if "__file__" in globals() else globals().get("HERE", "")


def asset(name, cls, factory, folder=DIR):
    path = folder + "/" + name
    if eal.does_asset_exist(path):
        return eal.load_asset(path), False
    return tools.create_asset(name, folder, cls, factory), True


def mpc():
    c, new = asset("MPC_DayNight", unreal.MaterialParameterCollection, unreal.MaterialParameterCollectionFactoryNew())
    scalars = []
    for name, value in (("Night", 0.0), ("StarFade", 0.0)):
        p = unreal.CollectionScalarParameter()
        p.set_editor_property("parameter_name", name)
        p.set_editor_property("default_value", value)
        scalars.append(p)
    vectors = []
    for name, value in (("RimColor", (0.1, 0.085, 0.064, 0.0)), ("LightDir", (0.3, 0.6, 0.67, 0.0)), ("CloudTint", (1.0, 1.0, 1.0, 1.0))):
        p = unreal.CollectionVectorParameter()
        p.set_editor_property("parameter_name", name)
        p.set_editor_property("default_value", unreal.LinearColor(*value))
        vectors.append(p)
    if new or len(c.get_editor_property("scalar_parameters")) != len(scalars) or len(c.get_editor_property("vector_parameters")) != len(vectors):
        c.set_editor_property("scalar_parameters", scalars)
        c.set_editor_property("vector_parameters", vectors)
        eal.save_loaded_asset(c, False)
    print("MPC_DayNight:", [str(p.get_editor_property("parameter_name")) for p in c.get_editor_property("vector_parameters")],
          [str(p.get_editor_property("parameter_name")) for p in c.get_editor_property("scalar_parameters")])
    return c


def fresh(name):
    mat, new = asset(name, unreal.Material, unreal.MaterialFactoryNew())
    if not new:
        mel.delete_all_material_expressions(mat)
    return mat


def node(mat, cls, x, y, **props):
    e = mel.create_material_expression(mat, cls, x, y)
    for k, v in props.items():
        e.set_editor_property(k, v)
    return e


def link(a, b, pin, out=""):
    if not mel.connect_material_expressions(a, out, b, pin):
        raise RuntimeError("connect failed %s -> %s.%s" % (a.get_name(), b.get_name(), pin))


def collection(mat, c, name, x, y):
    e = node(mat, unreal.MaterialExpressionCollectionParameter, x, y)
    e.set_editor_property("collection", c)
    e.set_editor_property("parameter_name", name)
    return e


def custom(mat, code, out_type, inputs, x, y):
    c = node(mat, unreal.MaterialExpressionCustom, x, y, code=code, output_type=out_type)
    ins = []
    for item in inputs:
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", item[0])
        ins.append(ci)
    c.set_editor_property("inputs", ins)
    for item in inputs:
        link(item[1], c, item[0], item[2] if len(item) > 2 else "")
    return c


def finish(mat, usages=()):
    for u in usages:
        mel.set_material_usage(mat, u)
    mel.recompile_material(mat)
    eal.save_loaded_asset(mat, False)


def materials(c):
    CT = unreal.CustomMaterialOutputType
    # ---- the stars
    mat = fresh("M_DN_Star")
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
    for k, v in (("use_translucency_vertex_fog", False), ("two_sided", False)):
        try:
            mat.set_editor_property(k, v)
        except Exception as e:
            print("M_DN_Star:", k, e)
    star = custom(mat, "float tw = 0.72 + 0.28 * sin(T * (0.6 + 2.2 * R) + R * 40.0);\n"
                       "float3 c = lerp(float3(0.75, 0.86, 1.0), float3(1.0, 0.93, 0.8), step(0.7, frac(R * 7.0)));\n"
                       "return c * (Fade * Glow * tw * (0.45 + 0.9 * frac(R * 13.0)));", CT.CMOT_FLOAT3,
                  [("T", node(mat, unreal.MaterialExpressionTime, -900, 0)), ("R", node(mat, unreal.MaterialExpressionPerInstanceRandom, -900, 120)),
                   ("Fade", collection(mat, c, "StarFade", -900, 240)),
                   ("Glow", node(mat, unreal.MaterialExpressionScalarParameter, -900, 400, parameter_name="Glow", default_value=2.2))], -500, 100)
    mel.connect_material_property(star, "", MP.MP_EMISSIVE_COLOR)
    finish(mat, [unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES])

    # ---- fire: opaque unlit cubes in the particle's colour
    mat = fresh("M_DN_Flame")
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    pc = node(mat, unreal.MaterialExpressionParticleColor, -700, 0)
    mul = node(mat, unreal.MaterialExpressionMultiply, -400, 0)
    link(pc, mul, "A", "RGB")
    link(node(mat, unreal.MaterialExpressionScalarParameter, -700, 250, parameter_name="Glow", default_value=6.0), mul, "B")
    mel.connect_material_property(mul, "", MP.MP_EMISSIVE_COLOR)
    finish(mat, [unreal.MaterialUsage.MATUSAGE_NIAGARA_MESH_PARTICLES, unreal.MaterialUsage.MATUSAGE_NIAGARA_SPRITES])

    # ---- a firefly: an additive square, its alpha its blink
    mat = fresh("M_DN_Firefly")
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
    try:
        mat.set_editor_property("use_translucency_vertex_fog", False)
    except Exception as e:
        print("M_DN_Firefly:", e)
    pc = node(mat, unreal.MaterialExpressionParticleColor, -700, 0)
    m1 = node(mat, unreal.MaterialExpressionMultiply, -450, 0)
    link(pc, m1, "A", "RGB")
    link(pc, m1, "B", "A")
    m2 = node(mat, unreal.MaterialExpressionMultiply, -250, 0)
    link(m1, m2, "A")
    link(node(mat, unreal.MaterialExpressionScalarParameter, -700, 250, parameter_name="Glow", default_value=5.0), m2, "B")
    mel.connect_material_property(m2, "", MP.MP_EMISSIVE_COLOR)
    finish(mat, [unreal.MaterialUsage.MATUSAGE_NIAGARA_SPRITES, unreal.MaterialUsage.MATUSAGE_NIAGARA_MESH_PARTICLES])

    # ---- the ember: what burns on a torch's head and in a lantern's glass (the unit material, glowing)
    mi, _ = asset("MI_DN_Ember", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(mi, eal.load_asset(MAT_DIR + "/M_VoxUnit"))
    paint = eal.load_asset("/Game/Voxel/Textures/T_Vox_paint")
    if paint:
        mel.set_material_instance_texture_parameter_value(mi, "Tex", paint)
    mel.set_material_instance_scalar_parameter_value(mi, "Emissive", 9.0)
    mel.set_material_instance_scalar_parameter_value(mi, "Rim", 0.0)
    mel.update_material_instance(mi)
    eal.save_loaded_asset(mi, False)
    print("materials: M_DN_Star, M_DN_Flame, M_DN_Firefly, MI_DN_Ember")


def unit():
    # the units' material with the rim light: the one function of build_special_materials.py, the material alone
    src = open(os.path.join(HERE, "build_special_materials.py"), encoding="utf-8").read()
    exec(compile(src, "build_special_materials.py", "exec"), {"PARTS": ["unit"], "UNIT_MATERIAL_ONLY": True, "__name__": "bsm"})


def sky(c):
    """M_VoxSky (the clouds, the birds: unlit, a colour, a little darker underneath: build_realmv3.py sky_material) times
    the day and night's CloudTint."""
    path = MAT_DIR + "/M_VoxSky"
    if not eal.does_asset_exist(path):
        print("M_VoxSky: not there (a map's build makes it)")
        return
    mat = eal.load_asset(path)
    mel.delete_all_material_expressions(mat)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    col = node(mat, unreal.MaterialExpressionVectorParameter, -700, 0, parameter_name="Tint", default_value=unreal.LinearColor(1, 1, 1, 1))
    nrm = node(mat, unreal.MaterialExpressionVertexNormalWS, -900, 250)
    msk = node(mat, unreal.MaterialExpressionComponentMask, -700, 250, r=False, g=False, b=True, a=False)
    mad = node(mat, unreal.MaterialExpressionMultiply, -500, 250, const_b=0.14)
    add = node(mat, unreal.MaterialExpressionAdd, -350, 250, const_b=0.86)
    out = node(mat, unreal.MaterialExpressionMultiply, -200, 0)
    link(nrm, msk, "")
    link(msk, mad, "A")
    link(mad, add, "A")
    link(col, out, "A")
    link(add, out, "B")
    tint = node(mat, unreal.MaterialExpressionMultiply, 0, 0)
    link(out, tint, "A")
    link(collection(mat, c, "CloudTint", -200, 250), tint, "B")
    mel.connect_material_property(tint, "", MP.MP_EMISSIVE_COLOR)
    finish(mat, [unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES])
    print("M_VoxSky: times CloudTint")


PARTS = globals().get("PARTS") or ["mpc", "materials", "unit", "sky", "fx"]
eal.make_directory(DIR)
C = mpc()
if "unit" in PARTS:
    unit()
if "materials" in PARTS:
    materials(C)
if "sky" in PARTS:
    sky(C)
if "fx" in PARTS:
    exec(compile(open(os.path.join(HERE, "build_daynight_fx.py"), encoding="utf-8").read(), "build_daynight_fx.py", "exec"), {"__name__": "fx", "HERE": HERE})
print("day and night: assets built (%s)" % ", ".join(PARTS))
