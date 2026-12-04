"""The materials and textures of the effects library /Game/FX/vfx (run inside the editor):

    python Tools/ue_py.py Tools/ue/build_fx_materials.py        (PARTS = ["cubes", "textures", "soft", "scorch", "puffs"]; default: textures, soft (with the scorch), puffs)

Soft sprites (the owner, 2026-12-03: "the niagara effects dont have to be blocky they can look more realistic"), for
Niagara's sprite renderer. Each plays an 8 x 8 flipbook over the particle's life (its age picks the frame, two frames
blended), so the systems need no SubUV module:

  Tex/T_FX_Fire, Tex/T_FX_Smoke   the flipbooks, painted by Tools/fx/gen_fx_flipbooks.py (SourceArt/FX/vfx2)
  M_FX_Fire      unlit, premultiplied ("alpha composite": it glows AND has body, so a flame holds its colour against a
                 sunlit roof). The texture is heat; heat times the particle's alpha goes through a ramp: deep red edges,
                 orange, a yellow-white core. Brightness scales the glow, Body how much it covers, Soft the depth fade (cm).
  MI_FX_Fire_Torch   the same for a torch's small flame: a 2 cm depth fade (it stands on the torch's head).
  M_FX_Smoke     unlit translucent: the puff's own top-lit shading times the particle's colour, dimmed and blued by
                 MPC_DayNight.Night; the particle's alpha thins it; a depth fade where it meets a wall or the ground.
                 FireGlow: a warm light in a puff's first moments (smoke rising off flames).
  MI_FX_Smoke_Fire   smoke over a fire: FireGlow on.
  M_FX_Spark     unlit additive: a soft bright dot (a streak, once the sprite is stretched along its velocity).
  M_FX_Scorch    a decal: the char a patch of flame leaves on the surface it burns. It fades out where the surface turns
                 away from the way the decal is thrown (FadeFrom .. FadeTo, the cosine between them), so it does not
                 run down the risers of a stepped voxel roof as streaks.
Soft sprites that are NOT Niagara's (instances of the engine's plane, which the material turns to the camera):
  M_FX_Puff      UVLFootDust's puffs (the hero's foot dust, a gun's smoke and flash, a stone's and a felled tree's
                 dust): the smoke flipbook, its frame and how much of it is seen from per-instance data (1: age 0..1,
                 0: alpha), coloured by Tint; Emissive over 1 makes it glow (a muzzle flash).
  M_FX_Mote      AVLAmbience's drifting motes: a soft glowing dot, additive.
The cubes (what is solid and thrown stays voxel: chips, clods, rubble):
  M_FX_Cube      a matt cube in the particle's colour, lit as the world is; the particle's alpha dithers it away
  M_FX_CubeGlow  unlit (kept for the fireflies)
"""
import os

import unreal

DIR = "/Game/FX/vfx"
TEX = DIR + "/Tex"
eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
MP = unreal.MaterialProperty
CT = unreal.CustomMaterialOutputType
SRC = os.environ.get("VL_FX_SOURCEART") or os.path.join(os.path.abspath(unreal.Paths.project_dir()), "SourceArt", "FX", "vfx2")

FLIP = """
float n = 64.0;
float f = saturate(Phase) * (n - 1.0);
float i0 = floor(f);
float i1 = min(i0 + 1.0, n - 1.0);
float2 c0 = float2(fmod(i0, 8.0), floor(i0 / 8.0));
float2 c1 = float2(fmod(i1, 8.0), floor(i1 / 8.0));
float2 uv = saturate(UV);
float4 s = lerp(Texture2DSample(Tex, TexSampler, (c0 + uv) / 8.0), Texture2DSample(Tex, TexSampler, (c1 + uv) / 8.0), f - i0);
float fade = saturate((SD - PD) / max(Soft, 0.01));
"""


def fresh(name, blend, usage=unreal.MaterialUsage.MATUSAGE_NIAGARA_SPRITES):
    path = DIR + "/" + name
    if eal.does_asset_exist(path):
        mat = eal.load_asset(path)
        mel.delete_all_material_expressions(mat)
    else:
        mat = tools.create_asset(name, DIR, unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property("blend_mode", blend)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", True)
    return mat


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


def flip_inputs(mat, texture, soft):
    pc = node(mat, unreal.MaterialExpressionParticleColor, -1100, 0)
    tex = node(mat, unreal.MaterialExpressionTextureObjectParameter, -1100, 500, parameter_name="Flipbook", texture=eal.load_asset(TEX + "/" + texture))
    ins = [("UV", node(mat, unreal.MaterialExpressionTextureCoordinate, -1100, 250)),
           ("Phase", node(mat, unreal.MaterialExpressionParticleRelativeTime, -1100, 350)),
           ("Tex", tex),
           ("RGB", pc, "RGB"), ("A", pc, "A"),
           ("SD", node(mat, unreal.MaterialExpressionSceneDepth, -1100, 700)),
           ("PD", node(mat, unreal.MaterialExpressionPixelDepth, -1100, 800)),
           ("Soft", scalar(mat, "Soft", soft, -1100, 900))]
    return ins


def outputs(mat, c, premultiplied):
    rgb = node(mat, unreal.MaterialExpressionComponentMask, -300, 0, r=True, g=True, b=True, a=False)
    a = node(mat, unreal.MaterialExpressionComponentMask, -300, 200, r=False, g=False, b=False, a=True)
    link(c, "", rgb, "")
    link(c, "", a, "")
    mel.connect_material_property(rgb, "", MP.MP_EMISSIVE_COLOR)
    mel.connect_material_property(a, "", MP.MP_OPACITY)


def finish(mat, usage=unreal.MaterialUsage.MATUSAGE_NIAGARA_SPRITES):
    mel.set_material_usage(mat, usage)
    mel.recompile_material(mat)
    eal.save_loaded_asset(mat, False)
    print(mat.get_name(), "built")


def instance(name, parent, scalars=(), vectors=()):
    path = DIR + "/" + name
    mi = eal.load_asset(path) if eal.does_asset_exist(path) else tools.create_asset(name, DIR, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(mi, eal.load_asset(DIR + "/" + parent))
    for k, v in scalars:
        mel.set_material_instance_scalar_parameter_value(mi, k, v)
    for k, v in vectors:
        mel.set_material_instance_vector_parameter_value(mi, k, unreal.LinearColor(*v))
    mel.update_material_instance(mi)
    eal.save_loaded_asset(mi, False)
    print(name, "built")


def textures():
    eal.make_directory(TEX)
    for name in ("T_FX_Fire", "T_FX_Smoke"):
        task = unreal.AssetImportTask()
        task.set_editor_property("filename", os.path.join(SRC, name + ".png"))
        task.set_editor_property("destination_path", TEX)
        task.set_editor_property("destination_name", name)
        task.set_editor_property("automated", True)
        task.set_editor_property("replace_existing", True)
        task.set_editor_property("save", False)
        tools.import_asset_tasks([task])
        t = eal.load_asset(TEX + "/" + name)
        if not t:
            raise RuntimeError("no texture " + name)
        t.set_editor_property("srgb", False)
        t.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
        t.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
        t.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_EFFECTS)
        if name == "T_FX_Fire":
            t.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_GRAYSCALE)
        eal.save_loaded_asset(t, False)
        print(name, "imported", t.blueprint_get_size_x(), t.blueprint_get_size_y())


def soft():
    # ---- fire
    mat = fresh("M_FX_Fire", unreal.BlendMode.BLEND_ALPHA_COMPOSITE)
    ins = flip_inputs(mat, "T_FX_Fire", 14.0)
    ins += [("Bright", scalar(mat, "Brightness", 0.5, -1100, 1000)), ("BrightNight", scalar(mat, "BrightnessNight", 1.0, -1100, 1050)),
            ("Body", scalar(mat, "Body", 0.8, -1100, 1100)), ("Night", night_param(mat, -1100, 1200))]
    # (by day the tone mapper bleaches a bright orange to cream: the flame is dimmer then and leans on its body;
    # at night it glows)
    c = custom(mat, FLIP + """
float h = saturate(s.r * A * 1.1);
float3 c = float3(0.36, 0.012, 0.0) * smoothstep(0.02, 0.2, h);
c = lerp(c, float3(1.25, 0.17, 0.006), smoothstep(0.14, 0.42, h));
c = lerp(c, float3(2.1, 0.62, 0.04), smoothstep(0.4, 0.72, h));
c = lerp(c, float3(2.7, 1.5, 0.36), smoothstep(0.72, 1.0, h));
float b = lerp(Bright, BrightNight, saturate(Night));
return float4(c * RGB * b * fade, saturate(h * 1.8) * Body * fade);
""", CT.CMOT_FLOAT4, ins, -700, 100)
    outputs(mat, c, True)
    finish(mat)
    instance("MI_FX_Fire_Torch", "M_FX_Fire", scalars=[("Soft", 2.0), ("Body", 0.6), ("Brightness", 0.7), ("BrightnessNight", 1.5)])        # (a brighter hot core)

    # ---- smoke, dust, spray
    mat = fresh("M_FX_Smoke", unreal.BlendMode.BLEND_TRANSLUCENT)
    ins = flip_inputs(mat, "T_FX_Smoke", 45.0)
    night = night_param(mat, -1100, 1000)
    glow = node(mat, unreal.MaterialExpressionVectorParameter, -1100, 1150, parameter_name="FireGlow", default_value=unreal.LinearColor(0.0, 0.0, 0.0, 0.0))
    ins += [("Night", night), ("Glow", glow, "RGB"), ("Gain", scalar(mat, "Gain", 1.9, -1100, 1300))]
    c = custom(mat, FLIP + """
float3 amb = lerp(float3(1.0, 1.0, 1.0), float3(0.10, 0.13, 0.2), saturate(Night));
float3 c = RGB * s.r * Gain * amb;
float young = saturate(1.0 - Phase * 2.6);
c += Glow * young * young * (0.5 + 0.5 * s.r) * lerp(0.35, 1.0, saturate(Night));
return float4(c, saturate(s.a * A) * fade);
""", CT.CMOT_FLOAT4, ins, -700, 100)
    outputs(mat, c, False)
    finish(mat)
    instance("MI_FX_Smoke_Fire", "M_FX_Smoke", vectors=[("FireGlow", (0.55, 0.16, 0.02, 0.0))])

    # ---- sparks, embers
    mat = fresh("M_FX_Spark", unreal.BlendMode.BLEND_ADDITIVE)
    pc = node(mat, unreal.MaterialExpressionParticleColor, -900, 0)
    c = custom(mat, """
float2 d = (UV - 0.5) * 2.0;
float m = saturate(1.0 - dot(d, d));
return RGB * (m * m * A * Bright);
""", CT.CMOT_FLOAT3, [("UV", node(mat, unreal.MaterialExpressionTextureCoordinate, -900, 250)), ("RGB", pc, "RGB"), ("A", pc, "A"),
                       ("Bright", scalar(mat, "Brightness", 1.0, -900, 400))], -500, 100)
    mel.connect_material_property(c, "", MP.MP_EMISSIVE_COLOR)
    finish(mat)


def billboard(mat, x=-1500, y=1500):
    """World position offset that stands an instance of the engine's plane (100 cm, flat) up facing the camera: each
    vertex goes to the instance's centre plus its own place on the plane along the camera's right and up, times the
    instance's scale. Returns the node to connect."""
    TP, TV = unreal.MaterialExpressionTransformPosition, unreal.MaterialExpressionTransform
    zero = node(mat, unreal.MaterialExpressionConstant3Vector, x, y, constant=unreal.LinearColor(0, 0, 0, 0))
    centre = node(mat, TP, x + 250, y, transform_source_type=unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_LOCAL,
                  transform_type=unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_WORLD)
    link(zero, "", centre, "")
    wp = node(mat, unreal.MaterialExpressionWorldPosition, x + 250, y + 150, world_position_shader_offset=unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS)
    rel = node(mat, unreal.MaterialExpressionSubtract, x + 500, y)
    link(centre, "", rel, "A")
    link(wp, "", rel, "B")

    def axis(v, yy, src):
        c = node(mat, unreal.MaterialExpressionConstant3Vector, x, yy, constant=unreal.LinearColor(*v, 0))
        t = node(mat, TV, x + 250, yy, transform_source_type=src, transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
        link(c, "", t, "")
        return t
    VS = unreal.MaterialVectorCoordTransformSource
    right, up = axis((1, 0, 0), y + 300, VS.TRANSFORMSOURCE_VIEW), axis((0, 1, 0), y + 450, VS.TRANSFORMSOURCE_VIEW)
    scale = axis((1, 0, 0), y + 600, VS.TRANSFORMSOURCE_LOCAL)
    local = node(mat, unreal.MaterialExpressionPreSkinnedPosition, x, y + 750)
    return custom(mat, "return Rel + (Right * L.x - Up * L.y) * length(Scale);", CT.CMOT_FLOAT3,
                  [("Rel", rel), ("Right", right), ("Up", up), ("Scale", scale), ("L", local)], x + 800, y + 300)


def puffs():
    U = unreal.MaterialUsage
    # ---- UVLFootDust's
    mat = fresh("M_FX_Puff", unreal.BlendMode.BLEND_TRANSLUCENT)
    tint = node(mat, unreal.MaterialExpressionVectorParameter, -1100, 0, parameter_name="Tint", default_value=unreal.LinearColor(0.8, 0.78, 0.72, 1.0))
    PIC = unreal.MaterialExpressionPerInstanceCustomData
    ins = [("UV", node(mat, unreal.MaterialExpressionTextureCoordinate, -1100, 250)),
           ("Phase", node(mat, PIC, -1100, 350, data_index=1, const_default_value=0.3)),
           ("Tex", node(mat, unreal.MaterialExpressionTextureObjectParameter, -1100, 500, parameter_name="Flipbook", texture=eal.load_asset(TEX + "/T_FX_Smoke"))),
           ("RGB", tint, "RGB"), ("A", node(mat, PIC, -1100, 600, data_index=0, const_default_value=0.5)),
           ("SD", node(mat, unreal.MaterialExpressionSceneDepth, -1100, 700)),
           ("PD", node(mat, unreal.MaterialExpressionPixelDepth, -1100, 800)),
           ("Soft", scalar(mat, "Soft", 14.0, -1100, 900)), ("Night", night_param(mat, -1100, 1000)),
           ("Glow", scalar(mat, "Emissive", 0.3, -1100, 1100)), ("Gain", scalar(mat, "Gain", 0.5, -1100, 1200)),
           ("Opacity", scalar(mat, "Opacity", 0.5, -1100, 1300))]
    # (the tints the game hands over were chosen for lit cubes: near white. Unlit, under the maps' exposure, 0.5 is
    # already white, hence Gain. Emissive: 0.2 .. 0.45 for dust and smoke, 9 for a gun's flash: over 1 it glows and
    # is not dimmed at night)
    c = custom(mat, FLIP + """
float glow = saturate((Glow - 1.0) / 4.0);
float3 amb = lerp(lerp(float3(1.0, 1.0, 1.0), float3(0.10, 0.13, 0.2), saturate(Night)), float3(1.0, 1.0, 1.0), glow);
// (dust and smoke are a little warm: unlit, a plain grey reads blue beside sunlit ground)
float3 c = RGB * (s.r * Gain * amb * lerp(float3(1.0, 0.93, 0.82), float3(1.0, 1.0, 1.0), glow) + glow * 2.2);
return float4(c, saturate(s.a * A * 1.6) * Opacity * fade);
""", CT.CMOT_FLOAT4, ins, -700, 100)
    outputs(mat, c, False)
    mel.connect_material_property(billboard(mat), "", MP.MP_WORLD_POSITION_OFFSET)
    finish(mat, U.MATUSAGE_INSTANCED_STATIC_MESHES)

    # ---- AVLAmbience's motes
    mat = fresh("M_FX_Mote", unreal.BlendMode.BLEND_ADDITIVE)
    tint = node(mat, unreal.MaterialExpressionVectorParameter, -900, 0, parameter_name="Tint", default_value=unreal.LinearColor(1.0, 0.78, 0.36, 1.0))
    c = custom(mat, """
float2 d = (UV - 0.5) * 2.0;
float m = saturate(1.0 - dot(d, d));
return RGB * (m * m * m * Bright);
""", CT.CMOT_FLOAT3, [("UV", node(mat, unreal.MaterialExpressionTextureCoordinate, -900, 250)), ("RGB", tint, "RGB"),
                       ("Bright", scalar(mat, "Brightness", 1.6, -900, 400))], -500, 100)
    mel.connect_material_property(c, "", MP.MP_EMISSIVE_COLOR)
    mel.connect_material_property(billboard(mat), "", MP.MP_WORLD_POSITION_OFFSET)
    finish(mat, U.MATUSAGE_INSTANCED_STATIC_MESHES)


def scorch():
    """M_FX_Scorch: what a patch of flame does to the surface it burns on (UVLDestruction: a decal thrown onto the
    building, growing for some seconds). A ragged blot of char (a frame of the smoke flipbook is its shape), with
    embers in it that glow and pulse, each part in its own time; brighter at night."""
    path = DIR + "/M_FX_Scorch"
    if eal.does_asset_exist(path):
        mat = eal.load_asset(path)
        mel.delete_all_material_expressions(mat)
    else:
        mat = tools.create_asset("M_FX_Scorch", DIR, unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_DEFERRED_DECAL)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    tex = node(mat, unreal.MaterialExpressionTextureObject, -1100, 300, texture=eal.load_asset(TEX + "/T_FX_Smoke"))
    noise = node(mat, unreal.MaterialExpressionTextureObject, -1100, 450, texture=unreal.load_asset("/Engine/EngineMaterials/Good64x64TilingNoiseHighFreq"))
    ins = [("UV", node(mat, unreal.MaterialExpressionTextureCoordinate, -1100, 0)), ("T", node(mat, unreal.MaterialExpressionTime, -1100, 100)),
           ("WP", node(mat, unreal.MaterialExpressionWorldPosition, -1100, 200)), ("Tex", tex), ("Noise", noise),
           ("Night", night_param(mat, -1100, 600)), ("Life", node(mat, unreal.MaterialExpressionDecalLifetimeOpacity, -1100, 700)),
           ("Glow", scalar(mat, "Glow", 0.7, -1100, 800)),
           # the surface under the decal (its normal, from the GBuffer) against the way the decal is thrown (a decal's
           # "vertex normal" is its own axis)
           ("SN", node(mat, unreal.MaterialExpressionSceneTexture, -1100, 900, scene_texture_id=unreal.SceneTextureId.PPI_WORLD_NORMAL), "Color"),
           ("DN", node(mat, unreal.MaterialExpressionVertexNormalWS, -1100, 1000)),
           ("FadeFrom", scalar(mat, "FadeFrom", 0.25, -1100, 1100)), ("FadeTo", scalar(mat, "FadeTo", 0.6, -1100, 1200))]
    c = custom(mat, """
float2 uv = saturate(UV);
float r = length((uv - 0.5) * 2.0);
float4 s = Texture2DSample(Tex, TexSampler, (float2(3.0, 3.0) + uv) / 8.0);
float blob = saturate(s.a * 1.35) * saturate((1.0 - r) * 3.0);
float n = Texture2DSample(Noise, NoiseSampler, uv * 1.7).r;
float cracks = smoothstep(0.6, 0.86, n) * blob * blob * saturate((1.0 - r) * 1.6);
float pulse = 0.6 + 0.4 * sin(T * 2.7 + n * 12.0 + dot(WP, float3(0.013, 0.017, 0.011)));
// a face that turns away from the decal (the risers of a stepped roof under a decal thrown down on it) takes none of
// it: there the blot would be drawn out into streaks
float facing = smoothstep(FadeFrom, FadeTo, abs(dot(normalize(SN.xyz), normalize(DN))));
float3 em = float3(2.4, 0.42, 0.03) * (cracks * pulse * lerp(0.3, 1.0, saturate(Night)) * Glow * facing);
return float4(em, blob * 0.94 * Life * facing);
""", CT.CMOT_FLOAT4, ins, -700, 100)
    rgb = node(mat, unreal.MaterialExpressionComponentMask, -300, 0, r=True, g=True, b=True, a=False)
    a = node(mat, unreal.MaterialExpressionComponentMask, -300, 200, r=False, g=False, b=False, a=True)
    link(c, "", rgb, "")
    link(c, "", a, "")
    mel.connect_material_property(node(mat, unreal.MaterialExpressionConstant3Vector, -300, -200, constant=unreal.LinearColor(0.012, 0.010, 0.009, 1.0)), "", MP.MP_BASE_COLOR)
    mel.connect_material_property(node(mat, unreal.MaterialExpressionConstant, -300, -100, r=0.95), "", MP.MP_ROUGHNESS)
    mel.connect_material_property(rgb, "", MP.MP_EMISSIVE_COLOR)
    mel.connect_material_property(a, "", MP.MP_OPACITY)
    mel.recompile_material(mat)
    eal.save_loaded_asset(mat, False)
    print("M_FX_Scorch built")


def cube(name, lit):
    path = DIR + "/" + name
    if eal.does_asset_exist(path):
        mat = eal.load_asset(path)
        mel.delete_all_material_expressions(mat)
    else:
        mat = tools.create_asset(name, DIR, unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT if lit else unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", False)
    pc = node(mat, unreal.MaterialExpressionParticleColor, -900, 0)
    dither = node(mat, unreal.MaterialExpressionMaterialFunctionCall, -500, 300)
    dither.set_material_function(unreal.load_asset("/Engine/Functions/Engine_MaterialFunctions02/Utility/DitherTemporalAA"))
    mel.connect_material_expressions(pc, "A", dither, "Alpha Threshold")
    mel.connect_material_property(dither, "", MP.MP_OPACITY_MASK)
    mul = node(mat, unreal.MaterialExpressionMultiply, -400, 450)
    mel.connect_material_expressions(pc, "RGB", mul, "A")
    if lit:
        mel.connect_material_property(pc, "RGB", MP.MP_BASE_COLOR)
        mel.connect_material_expressions(scalar(mat, "Glow", 0.08, -700, 500), "", mul, "B")
        mel.connect_material_property(node(mat, unreal.MaterialExpressionConstant, -400, 150, r=0.95), "", MP.MP_ROUGHNESS)
        mel.connect_material_property(node(mat, unreal.MaterialExpressionConstant, -400, 220, r=0.1), "", MP.MP_SPECULAR)
    else:
        mel.connect_material_expressions(scalar(mat, "Brightness", 1.0, -700, 500), "", mul, "B")
    mel.connect_material_property(mul, "", MP.MP_EMISSIVE_COLOR)
    finish(mat, unreal.MaterialUsage.MATUSAGE_NIAGARA_MESH_PARTICLES)


PARTS = globals().get("PARTS") or ["textures", "soft", "puffs"]
if "cubes" in PARTS:
    cube("M_FX_Cube", True)
    cube("M_FX_CubeGlow", False)
if "textures" in PARTS:
    textures()
if "soft" in PARTS:
    soft()
if "soft" in PARTS or "scorch" in PARTS:
    scorch()
if "puffs" in PARTS:
    puffs()
