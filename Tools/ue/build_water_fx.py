"""The materials, the texture and the effect type of the water's Niagara effects, /Game/FX/water (run inside the editor):

    python Tools/ue_py.py Tools/ue/build_water_fx.py        (PARTS = ["texture", "materials", "wake", "type"]; default: all)

The systems themselves (NS_Wake, _WakeSlow, _BowSpray, _Splash, _SplashBig, _SplashSmall, _Wade, _Sink:
VLWaterFX.h) are recipes of Tools/fx/build_fx_library.py:  build_fx_library.py water  (the editor closed first, their
old .uasset files deleted: a system is only ever made where there is none).

Soft, as the rest of the effects (the owner, 2026-12-03: gaseous effects are soft and realistic; of the water: "soft
white spray sprites and mist, droplet streaks, and foam that reads as foam: thin, lacy, fading, not snow-like clumps"):

  T_Water_Foam     a patch of sea foam from above, a net of threads (Tools/fx/gen_fx_foam.py; SourceArt/FX/vfx3)
  M_Water_Foam     unlit translucent, for a flat patch lying on the water (Niagara's mesh renderer with the engine's
                   plane): the texture's threads in the particle's colour. The particle's alpha is how much of the lace
                   is left: what is above a threshold that rises as the alpha falls is drawn, so a patch thins to a
                   few threads and is gone, never a solid white shape. Dimmed and blued at night (MPC_DayNight.Night).
  MI_Water_Ring    the same drawn as a ring: a ripple (the particle grows, so it widens).
  M_Water_Drop     unlit translucent: a soft pale dot (a streak, once the sprite is drawn along its velocity). Not
                   additive: a drop does not glow at night.
  MI_Water_Mist    /Game/FX/vfx/M_FX_Smoke for spray: the smoke's soft top-lit puff with a short depth fade (spray
                   starts at the water's surface).
  FXT_Water        the effect type of every system here: culled beyond 160 m, 48 instances at most (24 of one
                   system); UVLWaterFX (VLWaterFX.*) caps and pools them besides.
  T_Water_Lace     a wake's foam: fine threads over the whole square (gen_fx_foam.py; SourceArt/FX/vfx4)
  M_Water_Wake     a wake's foam (the two lines of the V, the band astern), for many small flat patches laid half over
                   one another: the lace's threads above a low floor (Floor; Thin: how much higher as the particle's
                   alpha falls), over a faint even milk (Milk) that joins the patches into one band, inside a wide soft
                   round edge (Rim), all of it times the particle's alpha: a patch goes by growing fainter, so the wake
                   trails off smoothly and never ends as white lumps. Thin and subtle on calm water (Opacity).
(M_WaterFX and the cube systems NS_Water_* of the first pass are deleted.)
"""
import os

import unreal

DIR = "/Game/FX/water"
LIB = "/Game/FX/vfx"
eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
MP = unreal.MaterialProperty
CT = unreal.CustomMaterialOutputType
SRC = os.environ.get("VL_FX_SOURCEART") or os.path.join(os.path.abspath(unreal.Paths.project_dir()), "SourceArt", "FX", "vfx3")


def node(mat, cls, x, y, **props):
    e = mel.create_material_expression(mat, cls, x, y)
    for k, v in props.items():
        e.set_editor_property(k, v)
    return e


def link(a, out, b, pin):
    if not mel.connect_material_expressions(a, out, b, pin):
        raise RuntimeError("connect failed %s.%s -> %s.%s" % (a.get_name(), out, b.get_name(), pin))


def custom(mat, code, out_type, inputs, x, y):
    c = node(mat, unreal.MaterialExpressionCustom, x, y, code=code, output_type=out_type)
    ins = []
    for item in inputs:
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", item[0])
        ins.append(ci)
    c.set_editor_property("inputs", ins)
    for item in inputs:
        link(item[1], item[2] if len(item) > 2 else "", c, item[0])
    return c


def scalar(mat, name, value, x, y):
    return node(mat, unreal.MaterialExpressionScalarParameter, x, y, parameter_name=name, default_value=value)


def night_param(mat, x, y):
    night = node(mat, unreal.MaterialExpressionCollectionParameter, x, y)
    night.set_editor_property("collection", eal.load_asset("/Game/FX/daynight/MPC_DayNight"))
    night.set_editor_property("parameter_name", "Night")
    return night


def fresh(name):
    path = DIR + "/" + name
    if eal.does_asset_exist(path):
        mat = eal.load_asset(path)
        mel.delete_all_material_expressions(mat)
    else:
        mat = tools.create_asset(name, DIR, unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", True)
    return mat


def outputs(mat, c):
    rgb = node(mat, unreal.MaterialExpressionComponentMask, -300, 0, r=True, g=True, b=True, a=False)
    a = node(mat, unreal.MaterialExpressionComponentMask, -300, 200, r=False, g=False, b=False, a=True)
    link(c, "", rgb, "")
    link(c, "", a, "")
    mel.connect_material_property(rgb, "", MP.MP_EMISSIVE_COLOR)
    mel.connect_material_property(a, "", MP.MP_OPACITY)


def finish(mat, *usages):
    for u in usages:
        mel.set_material_usage(mat, u)
    mel.recompile_material(mat)
    eal.save_loaded_asset(mat, False)
    print(mat.get_name(), "built")


def instance(name, parent, scalars=()):
    path = DIR + "/" + name
    mi = eal.load_asset(path) if eal.does_asset_exist(path) else tools.create_asset(name, DIR, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(mi, eal.load_asset(parent))
    for k, v in scalars:
        mel.set_material_instance_scalar_parameter_value(mi, k, v)
    mel.update_material_instance(mi)
    eal.save_loaded_asset(mi, False)
    print(name, "built")


def texture(png="T_FX_Foam.png", name="T_Water_Foam", src=None):
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", os.path.join(src or SRC, png))
    task.set_editor_property("destination_path", DIR)
    task.set_editor_property("destination_name", name)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", False)
    tools.import_asset_tasks([task])
    t = eal.load_asset(DIR + "/" + name)
    if not t:
        raise RuntimeError("no texture " + name)
    t.set_editor_property("srgb", False)
    t.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
    t.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
    t.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_EFFECTS)
    t.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_GRAYSCALE)
    eal.save_loaded_asset(t, False)
    print(name, "imported", t.blueprint_get_size_x(), t.blueprint_get_size_y())


def wake():
    """A wake's own lace and material (see the top)."""
    U = unreal.MaterialUsage
    texture("T_FX_Lace.png", "T_Water_Lace", os.path.join(os.path.dirname(SRC), "vfx4"))
    mat = fresh("M_Water_Wake")
    pc = node(mat, unreal.MaterialExpressionParticleColor, -1100, 0)
    tex = node(mat, unreal.MaterialExpressionTextureObjectParameter, -1100, 500, parameter_name="Lace", texture=eal.load_asset(DIR + "/T_Water_Lace"))
    c = custom(mat, """
float2 uv = saturate(UV);
float t = Texture2DSample(Tex, TexSampler, uv).r;
float r = length((uv - 0.5) * 2.0);
// a wide soft round edge: patches laid over one another run together
float soft = 1.0 - smoothstep(Rim, 1.0, r);
float age = saturate(A);
// the threads, the fainter ones going first; under them a faint even milk
float lace = saturate((t - Floor - (1.0 - age) * Thin) * Sharp);
float a = max(lace, Milk) * soft * age * Opacity;
float3 amb = lerp(float3(1.0, 1.0, 1.0), float3(0.10, 0.13, 0.2), saturate(Night));
return float4(RGB * amb * Gain, a);
""", CT.CMOT_FLOAT4, [("UV", node(mat, unreal.MaterialExpressionTextureCoordinate, -1100, 250)), ("Tex", tex), ("RGB", pc, "RGB"), ("A", pc, "A"),
                       ("Night", night_param(mat, -1100, 700)), ("Rim", scalar(mat, "Rim", 0.45, -1100, 800)), ("Floor", scalar(mat, "Floor", 0.06, -1100, 850)),
                       ("Thin", scalar(mat, "Thin", 0.15, -1100, 900)), ("Sharp", scalar(mat, "Sharp", 3.5, -1100, 950)),
                       ("Milk", scalar(mat, "Milk", 0.28, -1100, 1000)), ("Opacity", scalar(mat, "Opacity", 1.0, -1100, 1050)),
                       ("Gain", scalar(mat, "Gain", 1.0, -1100, 1100))], -700, 100)
    outputs(mat, c)
    finish(mat, U.MATUSAGE_NIAGARA_MESH_PARTICLES, U.MATUSAGE_NIAGARA_SPRITES)


def materials():
    U = unreal.MaterialUsage
    # ---- foam, and a ripple
    mat = fresh("M_Water_Foam")
    pc = node(mat, unreal.MaterialExpressionParticleColor, -1100, 0)
    tex = node(mat, unreal.MaterialExpressionTextureObjectParameter, -1100, 500, parameter_name="Foam", texture=eal.load_asset(DIR + "/T_Water_Foam"))
    c = custom(mat, """
float2 uv = saturate(UV);
float t = Texture2DSample(Tex, TexSampler, uv).r;
float r = length((uv - 0.5) * 2.0);
// a ripple: one ring of it, a little broken by the lace
float ring = smoothstep(0.70, 0.82, r) * (1.0 - smoothstep(0.86, 0.96, r));
t = lerp(t, ring * (0.55 + 0.45 * saturate(t * 3.0 + 0.35)), Ring);
// what is left of the lace: the fainter threads go first
float a = saturate((t - (1.0 - saturate(A)) * Thin) * Sharp) * Opacity;
float3 amb = lerp(float3(1.0, 1.0, 1.0), float3(0.10, 0.13, 0.2), saturate(Night));
return float4(RGB * amb * Gain, a);
""", CT.CMOT_FLOAT4, [("UV", node(mat, unreal.MaterialExpressionTextureCoordinate, -1100, 250)), ("Tex", tex), ("RGB", pc, "RGB"), ("A", pc, "A"),
                       ("Night", night_param(mat, -1100, 700)), ("Ring", scalar(mat, "Ring", 0.0, -1100, 800)), ("Thin", scalar(mat, "Thin", 0.62, -1100, 850)),
                       ("Sharp", scalar(mat, "Sharp", 3.0, -1100, 900)), ("Opacity", scalar(mat, "Opacity", 0.9, -1100, 950)),
                       ("Gain", scalar(mat, "Gain", 1.0, -1100, 1000))], -700, 100)
    outputs(mat, c)
    finish(mat, U.MATUSAGE_NIAGARA_MESH_PARTICLES, U.MATUSAGE_NIAGARA_SPRITES)
    instance("MI_Water_Ring", DIR + "/M_Water_Foam", scalars=[("Ring", 1.0), ("Thin", 0.5), ("Opacity", 0.32)])

    # ---- drops
    mat = fresh("M_Water_Drop")
    pc = node(mat, unreal.MaterialExpressionParticleColor, -900, 0)
    c = custom(mat, """
float2 d = (UV - 0.5) * 2.0;
float m = saturate(1.0 - dot(d, d));
float3 amb = lerp(float3(1.0, 1.0, 1.0), float3(0.10, 0.13, 0.2), saturate(Night));
return float4(RGB * amb, m * m * saturate(A) * Opacity);
""", CT.CMOT_FLOAT4, [("UV", node(mat, unreal.MaterialExpressionTextureCoordinate, -900, 250)), ("RGB", pc, "RGB"), ("A", pc, "A"),
                       ("Night", night_param(mat, -900, 400)), ("Opacity", scalar(mat, "Opacity", 0.85, -900, 500))], -500, 100)
    outputs(mat, c)
    finish(mat, U.MATUSAGE_NIAGARA_SPRITES)

    # ---- spray, mist
    instance("MI_Water_Mist", LIB + "/M_FX_Smoke", scalars=[("Soft", 12.0)])


def effect_type():
    path = DIR + "/FXT_Water"
    fxt = eal.load_asset(path) if eal.does_asset_exist(path) else tools.create_asset("FXT_Water", DIR, unreal.NiagaraEffectType, unreal.NiagaraEffectTypeFactoryNew())
    s = unreal.NiagaraSystemScalabilitySettings()
    s.set_editor_property("cull_by_distance", True)
    s.set_editor_property("max_distance", 16000.0)
    s.set_editor_property("cull_max_instance_count", True)
    s.set_editor_property("max_instances", 48)
    s.set_editor_property("cull_per_system_max_instance_count", True)
    s.set_editor_property("max_system_instances", 24)
    # (no culling by visibility: the systems' bounds are measured as they run, and a wake first switched on out of
    # view would wait for the manager's next look to start when the camera comes round. UVLWaterFX culls by distance
    # and by the fog itself, and what is out of view is not drawn.)
    vis = s.get_editor_property("visibility_culling")
    vis.set_editor_property("cull_when_not_rendered", False)
    vis.set_editor_property("cull_by_view_frustum", False)
    s.set_editor_property("visibility_culling", vis)
    arr = fxt.get_editor_property("system_scalability_settings")
    arr.set_editor_property("settings", [s])
    fxt.set_editor_property("system_scalability_settings", arr)
    fxt.set_editor_property("update_frequency", unreal.NiagaraScalabilityUpdateFrequency.MEDIUM)
    fxt.set_editor_property("cull_reaction", unreal.NiagaraCullReaction.DEACTIVATE_RESUME)
    eal.save_loaded_asset(fxt, False)
    print("FXT_Water built")



PARTS = globals().get("PARTS") or ["texture", "materials", "wake", "type"]
if "texture" in PARTS:
    texture()
if "materials" in PARTS:
    materials()
if "wake" in PARTS:
    wake()
if "type" in PARTS:
    effect_type()
