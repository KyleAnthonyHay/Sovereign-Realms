"""Builds the reference scenes (/Game/RefScenes) in the open 5.9 editor from the plans' output
(Tools/refscenes/reftex.py, plan_seacliff.py, plan_canyon.py):

    python Tools/ue_py.py -c "SCENE='seacliff'; STEPS=['textures','materials','meshes','level']; exec(open(r'<abs>/Tools/refscenes/build_ref.py', encoding='utf-8').read())" 3600

SCENE  seacliff | canyon
STEPS  textures   SourceArt/RefScenes/Textures/T_Ref_*.png -> /Game/RefScenes/Textures
       materials  M_Ref_Terrain, M_Ref_Scrub, M_Ref_Water, M_Ref_Cloud, M_Ref_Seabed and the scene's instances
       instances  only the scene's material instances again (LOOK's terrain / water / scrub numbers)
       meshes     SourceArt/RefScenes/<Scene>/*.glb -> /Game/RefScenes/<Scene>
       level      /Game/RefScenes/L_Ref_<Scene>: the terrain, the water, the camera (tag RefCam), and the light
       light      only the light, sky, clouds, fog and grade again (LOOK overrides the scene's numbers)
       shot       a picture through the RefCam at the reference's size: OUT (default Saved/RefScenes/<scene>.png)

The level's game mode is the engine's plain one: nothing of the game runs in it (no day and night, no HUD), so the
light is exactly what is placed here. Everything is under /Game/RefScenes; nothing shared is written.
"""
import json
import math
import os

import unreal

ROOT = os.path.abspath(unreal.Paths.project_dir())
SCENE = globals().get("SCENE", "seacliff")
STEPS = globals().get("STEPS") or ["textures", "materials", "meshes", "level"]
LOOK = globals().get("LOOK") or {}
OUT = globals().get("OUT")
SRC = os.path.join(ROOT, "SourceArt", "RefScenes")
RS = "/Game/RefScenes"
TEX, MAT = RS + "/Textures", RS + "/Materials"
NAMES = dict(seacliff="SeaCliff", canyon="Canyon")
NAME = NAMES[SCENE]
MESH = RS + "/" + NAME
MAP = RS + "/L_Ref_" + NAME
eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
MP = unreal.MaterialProperty
F1, F2, F3, F4 = (unreal.CustomMaterialOutputType.CMOT_FLOAT1, unreal.CustomMaterialOutputType.CMOT_FLOAT2,
                  unreal.CustomMaterialOutputType.CMOT_FLOAT3, unreal.CustomMaterialOutputType.CMOT_FLOAT4)
LIN = unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR

if les is None:
    raise RuntimeError("the editor's, not a game's")
LAYOUT = json.load(open(os.path.join(SRC, SCENE + ".json")))
with open(os.path.join(ROOT, "Tools", "refscenes", "looks.json")) as _f:
    LOOKS = json.load(_f)
P = dict(LOOKS[SCENE])
P.update(LOOK)


def vec(x, y, z):
    return unreal.Vector(x * 100.0, -y * 100.0, z * 100.0)


def lc(c, a=1.0):
    return unreal.LinearColor(c[0], c[1], c[2], a)


def c8(c):
    """A look's colour (linear, as Tools/refscenes/gamelook.py sets it on the running game's lights) as the bytes a light's
    or a fog's colour property holds (sRGB): the level built here is lit as the look was tuned."""
    enc = lambda v: 12.92 * v if v <= 0.0031308 else 1.055 * v ** (1.0 / 2.4) - 0.055
    r, g, b = (int(round(enc(min(max(v, 0.0), 1.0)) * 255)) for v in c[:3])
    return unreal.Color(b, g, r, 255)


def setp(obj, **props):
    for k, v in props.items():
        try:
            obj.set_editor_property(k, v)
        except Exception as e:                                   # (a name this engine does not have: said, not fatal)
            print("  no property %s on %s: %s" % (k, obj.get_class().get_name(), str(e).splitlines()[0][:110]))


def asset(name, folder, cls, factory):
    path = folder + "/" + name
    if eal.does_asset_exist(path):
        return eal.load_asset(path), False
    return tools.create_asset(name, folder, cls, factory), True


# ------------------------------------------------------------------------------------------------ textures
def import_png(path, folder):
    t = unreal.AssetImportTask()
    t.filename = path
    t.destination_path = folder
    t.automated, t.replace_existing, t.save = True, True, False
    tools.import_asset_tasks([t])
    return eal.load_asset(folder + "/" + os.path.splitext(os.path.basename(path))[0])


def tex_setup(tex, nearest=False, mips=True, clamp=False, srgb=False):
    setp(tex, filter=unreal.TextureFilter.TF_NEAREST if nearest else unreal.TextureFilter.TF_BILINEAR,
         compression_settings=unreal.TextureCompressionSettings.TC_VECTOR_DISPLACEMENTMAP,
         lod_group=unreal.TextureGroup.TEXTUREGROUP_WORLD,
         mip_gen_settings=unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE if mips else unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS,
         never_stream=True)
    if clamp:
        setp(tex, address_x=unreal.TextureAddress.TA_CLAMP, address_y=unreal.TextureAddress.TA_CLAMP)
    tex.set_editor_property("srgb", not srgb)                     # (flipped and back: the platform data made anew, build_look.py)
    tex.set_editor_property("srgb", srgb)
    eal.save_loaded_asset(tex, False)


def textures():
    for name, kw in (("T_Ref_grain", dict(nearest=True)), ("T_Ref_waves", dict()), ("T_Ref_foam", dict()), ("T_Ref_cloudmap", dict(nearest=True, mips=False))):
        tex_setup(import_png(os.path.join(SRC, "Textures", name + ".png"), TEX), **kw)
    print("textures: 4")


def scene_textures():
    out = {}
    for f in sorted(os.listdir(os.path.join(SRC, NAME))):
        if f.startswith("T_") and f.endswith(".png"):
            t = import_png(os.path.join(SRC, NAME, f), MESH)
            tex_setup(t, mips=False, clamp=True)
            out[f[:-4]] = t
    return out


# ------------------------------------------------------------------------------------------------ materials
class Graph:
    """A material's nodes, by hand: node(), custom() (HLSL with named inputs), out(). (Tools/redesign/build_look.py's.)"""

    def __init__(self, name, folder=MAT):
        self.mat, _ = asset(name, folder, unreal.Material, unreal.MaterialFactoryNew())
        mel.delete_all_material_expressions(self.mat)
        self.y = -900

    def node(self, cls, **props):
        e = mel.create_material_expression(self.mat, cls, -1400, self.y)
        self.y += 110
        for k, v in props.items():
            e.set_editor_property(k, v)
        return e

    def scalar(self, name, value):
        return self.node(unreal.MaterialExpressionScalarParameter, parameter_name=name, default_value=value)

    def vector(self, name, value):
        """A vector parameter, all four channels (its own first pin is only RGB)."""
        v = self.node(unreal.MaterialExpressionVectorParameter, parameter_name=name,
                      default_value=unreal.LinearColor(value[0], value[1], value[2], value[3] if len(value) > 3 else 1.0))
        a = self.node(unreal.MaterialExpressionAppendVector)
        mel.connect_material_expressions(v, "", a, "A")
        mel.connect_material_expressions(v, "A", a, "B")
        return a

    def tex(self, name, default, uv=None, sampler=LIN):
        e = self.node(unreal.MaterialExpressionTextureSampleParameter2D, parameter_name=name, texture=eal.load_asset(default), sampler_type=sampler)
        if uv is not None:
            mel.connect_material_expressions(uv, "", e, "UVs")
        return e

    def custom(self, code, inputs, out=F3, desc="code"):
        e = mel.create_material_expression(self.mat, unreal.MaterialExpressionCustom, -600, self.y - 500)
        e.set_editor_property("code", code)
        e.set_editor_property("output_type", out)
        e.set_editor_property("description", desc)
        ins = []
        for n, _ in inputs:
            ci = unreal.CustomInput()
            ci.set_editor_property("input_name", n)
            ins.append(ci)
        e.set_editor_property("inputs", ins)
        for n, src in inputs:
            node, pin = src if isinstance(src, tuple) else (src, "")
            mel.connect_material_expressions(node, pin, e, n)
        return e

    def rgba(self, t):
        """A texture sample's four channels as one float4."""
        a = self.node(unreal.MaterialExpressionAppendVector)
        mel.connect_material_expressions(t, "RGB", a, "A")
        mel.connect_material_expressions(t, "A", a, "B")
        return a

    def vcol(self):
        vc = self.node(unreal.MaterialExpressionVertexColor)
        a = self.node(unreal.MaterialExpressionAppendVector)
        mel.connect_material_expressions(vc, "", a, "A")
        mel.connect_material_expressions(vc, "A", a, "B")
        return a

    def mask(self, src, r=False, g=False, b=False, a=False):
        m = self.node(unreal.MaterialExpressionComponentMask, r=r, g=g, b=b, a=a)
        mel.connect_material_expressions(src, "", m, "")
        return m

    def out(self, node, prop, pin=""):
        mel.connect_material_property(node, pin, prop)

    def const(self, v):
        return self.node(unreal.MaterialExpressionConstant, r=v)

    def done(self, nanite=True):
        if nanite:
            mel.set_material_usage(self.mat, unreal.MaterialUsage.MATUSAGE_NANITE)
        mel.recompile_material(self.mat)
        eal.save_loaded_asset(self.mat, False)
        return self.mat


def hlsl(name):
    with open(os.path.join(ROOT, "Tools", "refscenes", "shaders", name + ".hlsl"), encoding="utf-8") as f:
        return f.read()


def m_terrain():
    g = Graph("M_Ref_Terrain")
    wp = g.node(unreal.MaterialExpressionWorldPosition)
    n = g.node(unreal.MaterialExpressionVertexNormalWS)
    uv = g.custom(hlsl("terrain_uv"), [("WP", wp), ("N", n)], F2, "grain uv")
    gr = g.rgba(g.tex("Grain", TEX + "/T_Ref_grain", uv))
    uv1 = g.node(unreal.MaterialExpressionTextureCoordinate, coordinate_index=1)
    uv2 = g.node(unreal.MaterialExpressionTextureCoordinate, coordinate_index=2)
    c = g.custom(hlsl("terrain"), [("WP", wp), ("N", n), ("G", gr), ("VC", g.vcol()), ("UV1", uv1), ("UV2", uv2),
                                   ("JointTop", g.scalar("JointTop", 0.84)), ("BlockL", g.scalar("BlockL", 1.0)), ("Seam", g.scalar("Seam", 0.72)),
                                   ("Under", g.scalar("Under", 0.7)), ("UnderH", g.scalar("UnderH", 1.5)),
                                   ("WetH", g.scalar("WetH", 2.5)), ("Moss", g.scalar("Moss", 0.0)), ("Hang", g.scalar("Hang", 7.0)), ("RiserTurf", g.scalar("RiserTurf", 0.6)),
                                   ("TurfTint", g.vector("TurfTint", (0.36, 0.50, 0.14))),
                                   ("ScrubTint", g.vector("ScrubTint", (0.13, 0.20, 0.07))), ("EarthTint", g.vector("EarthTint", (0.33, 0.22, 0.12))),
                                   ("WetTint", g.vector("WetTint", (0.34, 0.31, 0.27))), ("Tint", g.vector("Tint", (1, 1, 1)))], F4, "terrain")
    g.out(g.mask(c, r=True, g=True, b=True), MP.MP_BASE_COLOR)
    g.out(g.mask(c, a=True), MP.MP_ROUGHNESS)
    g.out(g.scalar("Specular", 0.25), MP.MP_SPECULAR)
    return g.done()


def m_scrub():
    g = Graph("M_Ref_Scrub")
    wp = g.node(unreal.MaterialExpressionWorldPosition)
    n = g.node(unreal.MaterialExpressionVertexNormalWS)
    uv = g.custom(hlsl("terrain_uv"), [("WP", wp), ("N", n)], F2, "grain uv")
    gr = g.rgba(g.tex("Grain", TEX + "/T_Ref_grain", uv))
    vca = g.vcol()
    g.out(g.custom(hlsl("scrub"), [("G", gr), ("VC", vca), ("Tint", g.vector("Tint", (1, 1, 1)))], F3, "scrub"), MP.MP_BASE_COLOR)
    g.out(g.scalar("Roughness", 0.95), MP.MP_ROUGHNESS)
    g.out(g.scalar("Specular", 0.2), MP.MP_SPECULAR)
    t = g.node(unreal.MaterialExpressionTime)
    cam = g.node(unreal.MaterialExpressionCameraPositionWS)
    g.out(g.custom(hlsl("scrub_wpo"), [("WP", wp), ("T", t), ("VC", vca), ("Cam", cam), ("Amount", g.scalar("Sway", 3.0)), ("FadeDist", g.scalar("SwayFade", 16000.0))],
                   F3, "wind"), MP.MP_WORLD_POSITION_OFFSET)
    return g.done()


def m_water():
    """The sea and the river: single-layer water (the engine's water shading: absorption, scattering, Lumen's
    reflections), its swell moved by the material, its surf drawn from the plan's shore map."""
    g = Graph("M_Ref_Water")
    setp(g.mat, shading_model=unreal.MaterialShadingModel.MSM_SINGLE_LAYER_WATER, tangent_space_normal=False, two_sided=False)
    wp = g.node(unreal.MaterialExpressionWorldPosition)
    cam = g.node(unreal.MaterialExpressionCameraPositionWS)
    t = g.node(unreal.MaterialExpressionTime)
    vca = g.vcol()
    dirv = g.vector("WaveDir", (0.35, 1.0, 0.0))
    ln, amp, steep, speed = g.scalar("WaveLength", 46.0), g.scalar("WaveAmp", 0.55), g.scalar("WaveSteep", 0.75), g.scalar("WaveSpeed", 1.0)
    waves = [("WP", wp), ("T", t), ("Dir", dirv), ("Len", ln), ("Amp", amp), ("Speed", speed), ("VC", vca)]
    g.out(g.custom(hlsl("water_wpo"), waves + [("Steep", steep)], F3, "swell"), MP.MP_WORLD_POSITION_OFFSET)
    flow = g.vector("Flow", (0.0, 0.0, 0.0))
    origin = g.vector("ShoreOrigin", (-384.0, -40.0, 768.0))
    fsize = g.scalar("FoamSize", 34.0)

    def uv(which):
        return g.custom(hlsl("water_uv"), [("WP", wp), ("T", t), ("Flow", flow), ("Which", g.const(float(which))), ("FoamSize", fsize), ("Origin", origin)], F2, "uv %d" % which)

    n1 = g.tex("Waves", TEX + "/T_Ref_waves", uv(0))
    n2 = g.tex("Waves", TEX + "/T_Ref_waves", uv(1))
    n3 = g.tex("Waves", TEX + "/T_Ref_waves", uv(2))
    fa = g.tex("Foam", TEX + "/T_Ref_foam", uv(3))
    fb = g.tex("Foam", TEX + "/T_Ref_foam", uv(4))
    shore = g.tex("Shore", TEX + "/T_Ref_foam", uv(5))
    nrm = g.custom(hlsl("water_normal"), waves + [("N1", n1), ("N2", n2), ("N3", n3), ("Cam", cam), ("Ripple", g.scalar("Ripple", 0.16)),
                                                  ("RippleFar", g.scalar("RippleFar", 60000.0))], F3, "normal")
    g.out(nrm, MP.MP_NORMAL)
    f = g.custom(hlsl("water_foam"), [("Shore", shore), ("FoamA", fa), ("FoamB", fb), ("T", t), ("Wash", g.scalar("FoamWash", 2.2)), ("Near", g.scalar("FoamNear", 20.0)),
                                      ("Far", g.scalar("FoamFar", 60.0)), ("Flecks", g.scalar("FoamFlecks", 0.5)), ("Rapids", g.scalar("Rapids", 0.0)), ("Soft", g.vector("FoamSoft", (0.30, 0.66, 0.0)))], F1, "foam")
    c = g.custom("return lerp(Deep.rgb, FoamCol.rgb, F);", [("F", f), ("Deep", g.vector("SurfaceTint", (0.004, 0.012, 0.022))),
                                                           ("FoamCol", g.vector("FoamColor", (0.86, 0.90, 0.93)))], F3, "colour")
    g.out(c, MP.MP_BASE_COLOR)
    g.out(f, MP.MP_OPACITY)
    g.out(g.custom("return lerp(Calm, 0.7, F);", [("F", f), ("Calm", g.scalar("Roughness", 0.09))], F1, "roughness"), MP.MP_ROUGHNESS)
    g.out(g.scalar("Specular", 0.255), MP.MP_SPECULAR)
    slw = g.node(unreal.MaterialExpressionSingleLayerWaterMaterialOutput)
    sc = g.custom(hlsl("water_scatter"), [("Shore", shore), ("FoamA", fa), ("F", f), ("Aerated", g.scalar("Aerated", 16.0)), ("Churn", g.scalar("Churn", 0.6)),
                                          ("Scatter", g.vector("Scatter", (0.02, 0.10, 0.20, 0.012))), ("ScatterShore", g.vector("ScatterShore", (0.10, 0.52, 0.56)))], F3, "scatter")
    mel.connect_material_expressions(sc, "", slw, "ScatteringCoefficients")
    ab = g.custom("return A.rgb * A.a;", [("A", g.vector("Absorb", (0.55, 0.12, 0.05, 0.012)))], F3, "absorb")
    mel.connect_material_expressions(ab, "", slw, "AbsorptionCoefficients")
    mel.connect_material_expressions(g.scalar("PhaseG", 0.2), "", slw, "PhaseG")
    return g.done(nanite=False)


def m_cloud():
    g = Graph("M_Ref_Cloud")
    setp(g.mat, material_domain=unreal.MaterialDomain.MD_VOLUME, blend_mode=unreal.BlendMode.BLEND_ADDITIVE)
    wp = g.node(unreal.MaterialExpressionWorldPosition)
    t = g.node(unreal.MaterialExpressionTime)
    tobj = g.node(unreal.MaterialExpressionTextureObjectParameter, parameter_name="Map", texture=eal.load_asset(TEX + "/T_Ref_cloudmap"), sampler_type=LIN)
    d = g.custom(hlsl("cloud"), [("WP", wp), ("T", t), ("Map", tobj), ("Wind", g.vector("Wind", (260.0, 90.0, 0.0))), ("Tile", g.scalar("Tile", 900000.0)),
                                 ("Block", g.scalar("Block", 4000.0)), ("Bottom", g.scalar("Bottom", 21000.0)), ("Top", g.scalar("Top", 76000.0)),
                                 ("Thresh", g.scalar("Thresh", 0.52)), ("Density", g.scalar("Density", 0.06)), ("Centre", g.vector("Centre", (0.0, -40000.0, 0.0))),
                                 ("Radius", g.scalar("Radius", 900000.0)), ("Open", g.scalar("Open", 0.35)),
                                 ("Cap", g.vector("Cap", (0.0, 0.0, 0.0, 0.0))), ("Rough", g.scalar("Rough", 0.3)), ("Heap", g.scalar("Heap", 0.7)),
                                 ("CapH", g.scalar("CapH", 9000.0)), ("CapDensity", g.scalar("CapDensity", 0.02)), ("Sun", g.vector("Sun", (0.0, -1.0, 1.0, 0.0))), ("CapBottom", g.scalar("CapBottom", 12000.0))], F1, "blocky cloud")
    g.out(g.vector("Albedo", (0.86, 0.87, 0.9)), MP.MP_BASE_COLOR)
    # (a deck this thick is lit under by what the sea and the land throw back up: its own grey, where there is cloud)
    g.out(g.custom("return A.rgb * step(0.000001, D);", [("A", g.vector("Ambient", (0.0, 0.0, 0.0))), ("D", d)], F3, "ambient"), MP.MP_EMISSIVE_COLOR)
    g.out(d, MP.MP_SUBSURFACE_COLOR)                                # (a volume's extinction)
    mel.set_material_usage(g.mat, unreal.MaterialUsage.MATUSAGE_VOLUMETRIC_CLOUD)
    return g.done(nanite=False)


def m_seabed():
    g = Graph("M_Ref_Seabed")
    g.out(g.vector("Color", (0.012, 0.02, 0.026)), MP.MP_BASE_COLOR)
    g.out(g.scalar("Roughness", 1.0), MP.MP_ROUGHNESS)
    return g.done(nanite=False)


def instance(name, parent, folder):
    mi, _ = asset(name, folder, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(mi, parent)
    return mi


def mi_set(mi, scalars=None, vectors=None, texs=None):
    for k, v in (scalars or {}).items():
        mel.set_material_instance_scalar_parameter_value(mi, k, v)
    for k, v in (vectors or {}).items():
        mel.set_material_instance_vector_parameter_value(mi, k, unreal.LinearColor(v[0], v[1], v[2], v[3] if len(v) > 3 else 1.0))
    for k, v in (texs or {}).items():
        mel.set_material_instance_texture_parameter_value(mi, k, v)
    mel.update_material_instance(mi)
    eal.save_loaded_asset(mi, False)
    return mi


def materials():
    for f in (m_terrain, m_scrub, m_water, m_cloud, m_seabed):
        f()
    scene_materials()
    print("materials: M_Ref_Terrain, M_Ref_Scrub, M_Ref_Water, M_Ref_Cloud, M_Ref_Seabed + %s's instances" % NAME)


def scene_materials():
    st = scene_textures()
    sh = LAYOUT.get("shore")
    w = dict(P.get("water", {}))
    vectors = dict(w.get("vectors", {}))
    if sh:
        vectors["ShoreOrigin"] = (sh["x0"], sh["y0"], sh["size"])
    key = "T_%s_Shore" % NAME
    mi_set(instance("MI_%s_Water" % NAME, eal.load_asset(MAT + "/M_Ref_Water"), MESH), w.get("scalars"), vectors, {"Shore": st[key]} if key in st else None)
    t = dict(P.get("terrain", {}))
    mi_set(instance("MI_%s_Terrain" % NAME, eal.load_asset(MAT + "/M_Ref_Terrain"), MESH), t.get("scalars"), t.get("vectors"))
    s = dict(P.get("scrub", {}))
    mi_set(instance("MI_%s_Scrub" % NAME, eal.load_asset(MAT + "/M_Ref_Scrub"), MESH), s.get("scalars"), s.get("vectors"))
    cloud_instance()
    print("instances:", NAME)


def cloud_instance():
    cx, cy = LAYOUT.get("cloud_centre", [0.0, 400.0])
    return mi_set(instance("MI_%s_Cloud" % NAME, eal.load_asset(MAT + "/M_Ref_Cloud"), MESH),
                  dict(Tile=P["cloud_tile"], Block=P["cloud_block"], Bottom=P.get("cloud_deck", P["cloud_bottom"]) * 100000.0, Top=(P["cloud_bottom"] + P["cloud_height"]) * 100000.0,
                       Rough=P.get("cloud_rough", 0.3), Heap=P.get("cloud_heap", 0.7), CapH=(P.get("cloud_cap") or {}).get("height", 90.0) * 100.0,
                       CapDensity=(P.get("cloud_cap") or {}).get("density", 0.02),
                       Thresh=P["cloud_thresh"], Density=P["cloud_density"], Radius=P.get("cloud_radius", 900000.0), Open=P.get("cloud_open", 0.35),
                       CapBottom=(P.get("cloud_cap") or {}).get("bottom", 120.0) * 100.0),
                  dict(Wind=(P["cloud_wind"][0], P["cloud_wind"][1], 0.0), Albedo=P["cloud_albedo"], Centre=(cx * 100.0, -cy * 100.0, 0.0),
                       Cap=cap_vector(), Ambient=P.get("cloud_ambient", (0.0, 0.0, 0.0)), Sun=sun_vector()))


def sun_vector():
    """(x, y) toward the sun in Unreal's plan, and how much the deck opens away from the sun (1: the same all round)."""
    b = math.radians(P.get("sun_bearing", LAYOUT["sun"]["bearing"]))
    return (math.sin(b), -math.cos(b), P.get("cloud_open_all", 1.0))


def cap_vector():
    """(x, y, radius, strength) in Unreal's cm of the cloud that sits on a summit (the layout's "mesa"), or nothing."""
    cap = P.get("cloud_cap")
    if not cap or "mesa" not in LAYOUT:
        return (0.0, 0.0, 1.0, 0.0)
    mx, my = LAYOUT["mesa"]
    return ((mx + cap.get("dx", 0.0)) * 100.0, -(my + cap.get("dy", 0.0)) * 100.0, cap["radius"] * 100.0, cap["strength"])


# ------------------------------------------------------------------------------------------------ meshes
def pipeline(nanite):
    pipe = unreal.InterchangeGenericAssetsPipeline()
    pipe.set_editor_property("asset_type_sub_folders", False)
    pipe.set_editor_property("scene_name_sub_folder", False)
    mp = pipe.get_editor_property("material_pipeline")
    mp.set_editor_property("import_materials", False)
    mp.get_editor_property("texture_pipeline").set_editor_property("import_textures", False)
    me = pipe.get_editor_property("mesh_pipeline")
    me.set_editor_property("collision", False)
    me.set_editor_property("build_nanite", nanite)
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


SLOT_MI = dict(top="Terrain", side="Terrain", scrub="Scrub", ocean="Water", river="Water")


def is_water(name):
    return "Ocean" in name or "River" in name


def is_gobo(name):
    return "Gobo" in name


def import_mesh(path):
    name = os.path.splitext(os.path.basename(path))[0]
    if eal.does_asset_exist(MESH + "/" + name):
        eal.delete_asset(MESH + "/" + name)                      # (never over an existing Nanite mesh: build_look.py)
    task = unreal.AssetImportTask()
    task.filename = path
    task.destination_path = MESH
    task.automated, task.replace_existing, task.save = True, True, False
    task.options = pipeline(not (is_water(name) or is_gobo(name)))
    tools.import_asset_tasks([task])
    sm = eal.load_asset(MESH + "/" + name)
    if not isinstance(sm, unreal.StaticMesh):
        print("NOT IMPORTED:", name)
        return None
    new = []
    for m in sm.get_editor_property("static_materials"):
        slot = str(m.get_editor_property("material_slot_name"))
        key = slot[3:] if slot.startswith("RD_") else slot
        mi = eal.load_asset("%s/MI_%s_%s" % (MESH, NAME, SLOT_MI.get(key, "Terrain")))
        new.append(unreal.StaticMaterial(material_interface=mi, material_slot_name=m.get_editor_property("material_slot_name"),
                                         uv_channel_data=m.get_editor_property("uv_channel_data")))
    sm.set_editor_property("static_materials", new)
    eal.save_loaded_asset(sm, False)
    return sm


def meshes():
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    if world and world.get_name() == MAP.rsplit("/", 1)[-1]:
        les.save_current_level()                                  # (not while its level is open: the meshes are deleted first)
        unreal.EditorLoadingAndSavingUtils.new_blank_map(False)
    only = globals().get("ONLY")
    n = 0
    for f in sorted(os.listdir(os.path.join(SRC, NAME))):
        if f.endswith(".glb") and (not only or f[:-4] in only):
            sm = import_mesh(os.path.join(SRC, NAME, f))
            n += 1 if sm else 0
            if sm:
                print("  %s: %d triangles" % (f, sm.get_num_triangles(0)))
    print("meshes:", n)


# ------------------------------------------------------------------------------------------------ the level
def spawn(cls, loc=None, rot=None, label=None, folder=None):
    a = eas.spawn_actor_from_class(cls, loc or unreal.Vector(0, 0, 0), rot or unreal.Rotator(0, 0, 0))
    if label:
        a.set_actor_label(label)
    if folder:
        a.set_folder_path(folder)
    return a


def static(path, folder, pos=(0, 0, 0), scale=(1, 1, 1), label=None, shadow=True):
    mesh = eal.load_asset(path)
    if mesh is None:
        print("missing mesh:", path)
        return None
    a = eas.spawn_actor_from_object(mesh, vec(*pos), unreal.Rotator(0, 0, 0))
    a.set_actor_scale3d(unreal.Vector(*scale))
    a.set_folder_path(folder)
    a.set_actor_label(label or mesh.get_name())
    c = a.static_mesh_component
    c.set_mobility(unreal.ComponentMobility.STATIC)
    c.set_editor_property("use_default_collision", False)
    c.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    if not shadow:
        setp(c, cast_shadow=False)
    return a


def own_level():
    """The scene's own level open, and nothing else: every step that changes a level goes through here. (The editor opens
    the project's startup map; a `light` or `stage` step run straight after starting it would otherwise relight that map.)"""
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    if not (world and world.get_name() == MAP.rsplit("/", 1)[-1]):
        if not eal.does_asset_exist(MAP):
            raise RuntimeError("no level %s yet: run the `level` step" % MAP)
        les.load_level(MAP)
        world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    if not world.get_path_name().startswith(RS + "/"):
        raise RuntimeError("the open level is %s, not one of /Game/RefScenes: nothing done" % world.get_path_name())
    return world


def lighting():
    own_level()
    kinds = (unreal.DirectionalLight, unreal.SkyLight, unreal.SkyAtmosphere, unreal.ExponentialHeightFog, unreal.VolumetricCloud, unreal.LocalFogVolume,
             unreal.PostProcessVolume)
    for a in eas.get_all_level_actors():
        if str(a.get_folder_path()).startswith("Light") or isinstance(a, kinds):
            eas.destroy_actor(a)
    cloud_instance()
    bearing, elev = P.get("sun_bearing", LAYOUT["sun"]["bearing"]), P.get("sun_elevation", LAYOUT["sun"]["elevation"])
    b, e = math.radians(bearing), math.radians(elev)
    dx, dy = -math.sin(b) * math.cos(e), math.cos(b) * math.cos(e)       # (the light travels away from the sun; Unreal's y is south)
    sun = spawn(unreal.DirectionalLight, unreal.Vector(0, 0, 30000), unreal.Rotator(roll=0, pitch=-elev, yaw=math.degrees(math.atan2(dy, dx))), "Sun", "Light")
    c = sun.get_component_by_class(unreal.DirectionalLightComponent)
    c.set_mobility(unreal.ComponentMobility.MOVABLE)
    # the sun is the atmosphere's SECOND light (index 1): the game's day and night (UVLDayNight, a world subsystem that runs
    # in every game world) takes the level's light over when it finds an atmosphere sun of index 0, and a reference scene's
    # light must stay exactly as placed. Index 1 lights the sky, the clouds and the fog the same way
    setp(c, intensity=P["sun_lux"], light_color=c8(P["sun_color"]), atmosphere_sun_light=True, atmosphere_sun_light_index=1, cast_shadows=True,
         volumetric_scattering_intensity=P["sun_shafts"], cast_cloud_shadows=P["sun_cloud_shadow"] > 0.0, cloud_shadow_strength=P["sun_cloud_shadow"],
         cloud_shadow_on_atmosphere_strength=1.0, cloud_shadow_on_surface_strength=P["sun_cloud_shadow"],
         cloud_scattered_luminance_scale=lc(P.get("cloud_lum", (1.0, 1.0, 1.0))), light_source_angle=P.get("sun_angle", 1.2),
         dynamic_shadow_distance_movable_light=200000.0)
    spawn(unreal.SkyAtmosphere, label="SkyAtmosphere", folder="Light")
    sky = spawn(unreal.SkyLight, unreal.Vector(0, 0, 20000), label="SkyLight", folder="Light")
    sc = sky.get_component_by_class(unreal.SkyLightComponent)
    sc.set_mobility(unreal.ComponentMobility.MOVABLE)
    setp(sc, real_time_capture=True, intensity=P["sky_intensity"], light_color=c8(P["sky_color"]))
    fog = spawn(unreal.ExponentialHeightFog, unreal.Vector(0, 0, P.get("fog_z", 0.0) * 100.0), label="Fog", folder="Light")
    fc = fog.get_component_by_class(unreal.ExponentialHeightFogComponent)
    setp(fc, fog_density=P["fog_density"], fog_height_falloff=P["fog_falloff"], start_distance=P["fog_start"], fog_max_opacity=P["fog_max_opacity"],
         fog_cutoff_distance=P.get("fog_cutoff", 0.0), fog_inscattering_luminance=lc(P["fog_inscatter"]), directional_inscattering_luminance=lc(P["fog_dir"]),
         directional_inscattering_exponent=P["fog_dir_exp"], directional_inscattering_start_distance=4000.0,
         enable_volumetric_fog=True, volumetric_fog_scattering_distribution=P["vol_g"], volumetric_fog_albedo=c8(P["vol_albedo"]),
         volumetric_fog_extinction_scale=P["vol_extinction"], volumetric_fog_distance=P["vol_distance"])
    if P.get("clouds", True):
        cl = spawn(unreal.VolumetricCloud, label="Clouds", folder="Light")
        cc = cl.get_component_by_class(unreal.VolumetricCloudComponent)
        setp(cc, layer_bottom_altitude=P["cloud_bottom"], layer_height=P["cloud_height"], tracing_start_max_distance=350.0, tracing_max_distance=50.0,
             material=eal.load_asset("%s/MI_%s_Cloud" % (MESH, NAME)), view_sample_count_scale=P.get("cloud_samples", 2.0),
             shadow_view_sample_count_scale=1.0, shadow_tracing_distance=15.0, use_per_sample_atmospheric_light_transmittance=True)
    for i, cap in enumerate(P.get("mist") or []):
        lf = spawn(unreal.LocalFogVolume, vec(cap["x"], cap["y"], cap["z"]), label="Mist%d" % i, folder="Light")
        lf.set_actor_scale3d(unreal.Vector(cap["rx"] / 10.0, cap["ry"] / 10.0, cap["rz"] / 10.0))     # (radii in metres)
        lfc = lf.get_component_by_class(unreal.LocalFogVolumeComponent)
        setp(lfc, radial_fog_extinction=cap["ext"], height_fog_extinction=cap.get("hext", cap["ext"]), height_fog_falloff=cap.get("falloff", 1000.0),
             height_fog_offset=cap.get("offset", 0.0), fog_phase_g=cap.get("g", 0.5), fog_albedo=lc(cap.get("albedo", (0.9, 0.9, 0.92))))
    ppv = spawn(unreal.PostProcessVolume, label="Look", folder="Light")
    ppv.set_editor_property("unbound", True)
    s = ppv.get_editor_property("settings")
    sat, gain, sh = P["saturation"], P["gain"], P["shadows_tint"]
    setp(s, override_auto_exposure_method=True, auto_exposure_method=unreal.AutoExposureMethod.AEM_MANUAL,
         override_auto_exposure_bias=True, auto_exposure_bias=P["exposure"],
         override_auto_exposure_apply_physical_camera_exposure=True, auto_exposure_apply_physical_camera_exposure=False,
         override_bloom_intensity=True, bloom_intensity=P["bloom"],
         override_vignette_intensity=True, vignette_intensity=P["vignette"],
         override_white_temp=True, white_temp=P["temp"],
         override_color_saturation=True, color_saturation=unreal.Vector4(sat[0], sat[1], sat[2], 1.0),
         override_color_contrast=True, color_contrast=unreal.Vector4(P["contrast"], P["contrast"], P["contrast"], 1.0),
         override_color_gain=True, color_gain=unreal.Vector4(gain[0], gain[1], gain[2], 1.0),
         override_color_gain_shadows=True, color_gain_shadows=unreal.Vector4(sh[0], sh[1], sh[2], 1.0),
         override_film_toe=True, film_toe=P["toe"],
         override_motion_blur_amount=True, motion_blur_amount=0.0,
         override_lumen_scene_detail=True, lumen_scene_detail=2.0, override_lumen_final_gather_quality=True, lumen_final_gather_quality=2.0,
         override_depth_of_field_focal_distance=True, depth_of_field_focal_distance=0.0)
    ppv.set_editor_property("settings", s)
    print("light:", SCENE)


def camera():
    own_level()
    c = LAYOUT["camera"]
    for a in eas.get_all_level_actors():
        if a.actor_has_tag("RefCam"):
            eas.destroy_actor(a)
    cam = spawn(unreal.CineCameraActor, unreal.Vector(*c["location"]), unreal.Rotator(roll=0, pitch=c["pitch"], yaw=c["yaw"]), "RefCam", "Camera")
    cam.tags = [unreal.Name("RefCam")]
    cc = cam.get_cine_camera_component()
    sw = 20.0
    fb = cc.get_editor_property("filmback")
    fb.set_editor_property("sensor_width", sw)
    fb.set_editor_property("sensor_height", sw * c["height"] / c["width"])
    cc.set_editor_property("filmback", fb)
    cc.set_editor_property("current_focal_length", (sw / 2.0) / math.tan(math.radians(c["hfov"]) / 2.0))
    fs = cc.get_editor_property("focus_settings")
    fs.set_editor_property("focus_method", unreal.CameraFocusMethod.DISABLE)
    cc.set_editor_property("focus_settings", fs)
    setp(cam, auto_activate_for_player=unreal.AutoReceiveInput.PLAYER0)
    return cam


def level():
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    if eal.does_asset_exist(MAP):
        if not (world and world.get_name() == MAP.rsplit("/", 1)[-1]):
            les.load_level(MAP)
        for a in eas.get_all_level_actors():
            if not isinstance(a, (unreal.WorldSettings, unreal.Brush)) and a.get_class().get_name() not in ("WorldDataLayers", "WorldPartitionMiniMap"):
                eas.destroy_actor(a)
    else:
        les.new_level(MAP)
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    setp(world.get_world_settings(), default_game_mode=unreal.GameModeBase)
    for f in sorted(os.listdir(os.path.join(SRC, NAME))):
        if f.endswith(".glb"):
            name = f[:-4]
            water = is_water(name)
            a = static(MESH + "/" + name, "Water" if water else "Terrain", pos=(0, 0, LAYOUT.get("water_z", 0.0) if water else 0.0), shadow=not water)
            if a and is_gobo(name):                              # (never drawn; its shadow is: the shafts)
                a.set_actor_hidden_in_game(True)
                setp(a.static_mesh_component, cast_hidden_shadow=True, affect_dynamic_indirect_lighting=False, affect_distance_field_lighting=False,
                     visible_in_ray_tracing=False)
            if a and "Scrub" in name:
                # (a shrub's own shadow, long under a low sun, made each a black spot from far off: they cast none)
                setp(a.static_mesh_component, world_position_offset_disable_distance=20000, cast_shadow=False)
    bed = static("/Engine/BasicShapes/Plane", "Water", pos=(0, 0, LAYOUT.get("seabed_z", -40.0)), scale=(20000, 20000, 1), label="Seabed", shadow=False)
    if bed:
        bed.static_mesh_component.set_material(0, eal.load_asset(MAT + "/M_Ref_Seabed"))
    spawn(unreal.PlayerStart, unreal.Vector(*LAYOUT["camera"]["location"]), label="PlayerStart", folder="Camera")
    camera()
    lighting()
    stage()
    les.save_current_level()
    print("level:", MAP)


def stage():
    """The layout's stage: buildings and troops at the game's own scale (a troop is its data asset's parts, each at its
    joint: standing still). Folder Stage; nothing of the game runs them."""
    own_level()
    for a in eas.get_all_level_actors():
        if str(a.get_folder_path()).startswith("Stage"):
            eas.destroy_actor(a)
    st = LAYOUT.get("stage") or {}
    n = 0
    for b in st.get("buildings", []):
        a = static(b["mesh"], "Stage", pos=(b["x"], b["y"], b["z"]), label=b["mesh"].rsplit("/", 1)[-1])
        if a:
            a.set_actor_rotation(unreal.Rotator(roll=0, pitch=0, yaw=b.get("yaw", 0.0) - 90.0), False)
            n += 1
    for i, t in enumerate(st.get("troops", [])):
        da = eal.load_asset("/Game/Voxel/Troops/%s/DA_%s" % (t["kind"], t["kind"]))
        if da is None:
            print("no data asset for", t["kind"])
            continue
        yaw = t.get("yaw", 0.0) - 90.0 + float(da.get_editor_property("mesh_yaw"))
        rot = unreal.Rotator(roll=0, pitch=0, yaw=yaw)
        base = vec(t["x"], t["y"], t["z"])
        for part in da.get_editor_property("parts"):
            mesh = part.get_editor_property("mesh")
            name = str(part.get_editor_property("name"))
            if mesh is None or name.startswith("Cape"):
                continue
            off = unreal.MathLibrary.greater_greater_vector_rotator(part.get_editor_property("pivot"), rot)
            a = eas.spawn_actor_from_object(mesh, unreal.Vector(base.x + off.x, base.y + off.y, base.z + off.z), rot)
            a.set_folder_path("Stage/%s_%02d" % (t["kind"], i))
            a.set_actor_label("%s_%02d_%s" % (t["kind"], i, name))
            c = a.static_mesh_component
            c.set_mobility(unreal.ComponentMobility.STATIC)
            c.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
        n += 1
    les.save_current_level()
    print("stage:", n)


def shot():
    """The RefCam's picture at the reference's size; or VIEW = (x, y, z, pitch down, bearing, hfov, width, height) in the
    plan's metres: any other view (a ShotCam is moved there)."""
    own_level()
    c = LAYOUT["camera"]
    view = globals().get("VIEW")
    out = OUT or os.path.join(ROOT, "Saved", "RefScenes", SCENE + ".png")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    if view:
        x, y, z, pitch, bearing, fov, w, h = view
        cam = next((a for a in eas.get_all_level_actors() if a.actor_has_tag("ShotCam")), None)
        if cam is None:
            cam = spawn(unreal.CameraActor, label="ShotCam", folder="Camera")
            cam.tags = [unreal.Name("ShotCam")]
        cam.set_actor_location_and_rotation(vec(x, y, z), unreal.Rotator(roll=0, pitch=-pitch, yaw=bearing - 90.0), False, False)
        cc = cam.get_component_by_class(unreal.CameraComponent)
        setp(cc, field_of_view=fov, constrain_aspect_ratio=bool(globals().get('CONSTRAIN', False)), aspect_ratio=float(w) / h)
    else:
        cam = [a for a in eas.get_all_level_actors() if a.actor_has_tag("RefCam")][0]
        w, h = c["width"], c["height"]
    k = globals().get("SCALE", 1)
    unreal.AutomationLibrary.take_high_res_screenshot(int(w * k), int(h * k), out, camera=cam)
    print("shot requested:", out)


def relight():
    lighting()
    les.save_current_level()


if globals().get("MATS"):                                         # (only these materials again: MATS=['cloud'])
    for m in MATS:
        dict(terrain=m_terrain, scrub=m_scrub, water=m_water, cloud=m_cloud, seabed=m_seabed)[m]()
for step in STEPS:
    dict(textures=textures, materials=materials, instances=scene_materials, meshes=meshes, level=level, light=relight, shot=shot, stage=stage)[step]()
