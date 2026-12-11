"""Builds the redesign's look in the 5.9 editor: textures, materials, meshes and the level /Game/Maps/L_LookMine.

    python Tools/ue_py.py Tools/redesign/build_look.py 1800
    python Tools/ue_py.py -c "STEPS=['materials','level']; exec(open(r'<abs>/Tools/redesign/build_look.py').read())" 1800

What it reads is made outside the editor (Tools/.venv's Python): Tools/redesign/rdtex.py (the textures), rdassets.py
(the props), lookmine_plan.py (the level's baked meshes, masks and layout). Everything it writes is under
/Game/Redesign and /Game/Maps/L_LookMine; nothing else in the project is touched.

STEPS (default all, in this order):
  textures    SourceArt/Redesign/Textures/T_RD_*.png -> /Game/Redesign/Textures (nearest; mips for the tiles)
  materials   M_RD_Block, M_RD_Ground, M_RD_Plant, M_RD_Cloud and their instances -> /Game/Redesign/Materials
  meshes      SourceArt/Redesign/Meshes/*.glb -> /Game/Redesign/Meshes; SourceArt/Redesign/LookMine/*.glb and the
              masks -> /Game/Redesign/LookMine   (ONLY=['SM_RD_Shed', ...] for some)
  level       /Game/Maps/L_LookMine from SourceArt/Redesign/lookmine.json
  light       only the level's light, sky, fog, post-process and clouds again (while tuning: LOOK={...})
SAFE_ROOT: the script refuses to run in an editor whose project folder does not end with it (another agent's editor
may be listening on the same bridge). Default 'SRLookBuild'; SAFE_ROOT='' to run in the main checkout's editor.
"""
import glob
import json
import math
import os

import unreal

ROOT = os.path.abspath(unreal.Paths.project_dir())
SAFE_ROOT = globals().get("SAFE_ROOT", "SRLookBuild")
if SAFE_ROOT and not ROOT.replace("\\", "/").rstrip("/").endswith(SAFE_ROOT):
    raise RuntimeError("build_look.py: this editor's project is %s, not %s (set SAFE_ROOT to run here)" % (ROOT, SAFE_ROOT))
if unreal.get_editor_subsystem(unreal.LevelEditorSubsystem) is None:
    raise RuntimeError("the editor's, not a game's")

STEPS = globals().get("STEPS") or ["textures", "materials", "meshes", "level"]
ONLY = globals().get("ONLY")
LOOK = globals().get("LOOK") or {}
SRC = os.path.join(ROOT, "SourceArt", "Redesign")
RD = "/Game/Redesign"
TEX, MAT, MESH, LVL = RD + "/Textures", RD + "/Materials", RD + "/Meshes", RD + "/LookMine"
MAP = "/Game/Maps/L_LookMine"
eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
sms = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
MP = unreal.MaterialProperty
TEXELS = 32.0

# The lamps' numbers. The light's own are not here any more: the level's sun is tagged DayLook:Redesign and UVLDayNight
# sets them (VLDayNight.cpp, "A LOOK BY NAME"; `vl.DN.Set Rd...` while tuning).
P = dict(lamp_cd=9.0, lamp_radius=520.0, lamp_color=(1.0, 0.72, 0.42), flame_scale=0.06)
P.update(LOOK)


def vec(x, y, z):
    return unreal.Vector(x * 100.0, -y * 100.0, z * 100.0)


def color8(c):
    return unreal.Color(int(c[2] * 255), int(c[1] * 255), int(c[0] * 255), 255)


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


def textures(only=None):
    n = 0
    for p in sorted(glob.glob(os.path.join(SRC, "Textures", "T_RD_*.png"))):
        name = os.path.splitext(os.path.basename(p))[0]
        if only and name not in only:
            continue
        tex = import_png(p, TEX)
        if not tex:
            print("texture missing after import:", name)
            continue
        data = name in ("T_RD_noise", "T_RD_cloudmap")
        card = name in ("T_RD_plants", "T_RD_cloud")
        tex.set_editor_property("filter", unreal.TextureFilter.TF_NEAREST)
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_VECTOR_DISPLACEMENTMAP if data else unreal.TextureCompressionSettings.TC_EDITOR_ICON)
        tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_WORLD)
        # the tiles keep mips (a plain average: from the overview a texel is far under a pixel, and without mips the
        # ground shimmers); the cards and the dither do not (their cells would bleed into each other)
        tex.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS if (data or card) else unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE)
        tex.set_editor_property("srgb", not data)
        tex.set_editor_property("never_stream", True)
        # (a texture imported over a loaded one can be left a blank placeholder, white in the level, though it reports
        # the right size: changing a property makes its platform data anew. Tools/ue/import_assets.py found it.)
        tex.set_editor_property("srgb", data)
        tex.set_editor_property("srgb", not data)
        eal.save_loaded_asset(tex, False)
        n += 1
    print("textures:", n)


def masks():
    out = []
    for name in ("T_LookMine_MaskA", "T_LookMine_MaskB"):
        tex = import_png(os.path.join(SRC, "LookMine", name + ".png"), LVL)
        tex.set_editor_property("srgb", False)
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_VECTOR_DISPLACEMENTMAP)
        tex.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
        tex.set_editor_property("filter", unreal.TextureFilter.TF_BILINEAR)
        tex.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
        tex.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
        tex.set_editor_property("never_stream", True)
        tex.set_editor_property("srgb", True)
        tex.set_editor_property("srgb", False)
        eal.save_loaded_asset(tex, False)
        out.append(tex)
    return out


# ------------------------------------------------------------------------------------------------ materials
class Graph:
    """A material's nodes, by hand: node(), custom() (HLSL with named inputs), link()."""

    def __init__(self, name, folder=MAT):
        self.mat, _ = asset(name, folder, unreal.Material, unreal.MaterialFactoryNew())
        mel.delete_all_material_expressions(self.mat)
        self.y = -600

    def node(self, cls, **props):
        e = mel.create_material_expression(self.mat, cls, -1200, self.y)
        self.y += 110
        for k, v in props.items():
            e.set_editor_property(k, v)
        return e

    def scalar(self, name, value):
        return self.node(unreal.MaterialExpressionScalarParameter, parameter_name=name, default_value=value)

    def vector(self, name, value):
        return self.node(unreal.MaterialExpressionVectorParameter, parameter_name=name, default_value=unreal.LinearColor(value[0], value[1], value[2], 1.0))

    def tex(self, name, default, uv=None, sampler=unreal.MaterialSamplerType.SAMPLERTYPE_COLOR):
        e = self.node(unreal.MaterialExpressionTextureSampleParameter2D, parameter_name=name, texture=eal.load_asset(default), sampler_type=sampler)
        if uv is not None:
            mel.connect_material_expressions(uv[0], uv[1], e, "UVs")
        return e

    def custom(self, code, inputs, out=unreal.CustomMaterialOutputType.CMOT_FLOAT3, desc="code"):
        e = mel.create_material_expression(self.mat, unreal.MaterialExpressionCustom, -500, self.y - 400)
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

    def out(self, node, prop, pin=""):
        mel.connect_material_property(node, pin, prop)

    def done(self, nanite=True, instanced=False):
        if nanite:
            mel.set_material_usage(self.mat, unreal.MaterialUsage.MATUSAGE_NANITE)
        if instanced:
            mel.set_material_usage(self.mat, unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
        mel.recompile_material(self.mat)
        eal.save_loaded_asset(self.mat, False)
        return self.mat


BLOCK_CODE = """
// the block's own tint, its joint and arris, its moss (Docs/UE59/REDESIGN_LOOK.md)
float3 col = Base * VC.rgb * Tint;
float2 d2 = min(UV1, UV2 - UV1);
float d = min(d2.x, d2.y);
float dt = floor(d * TEXELS + 0.01);
float small = saturate((min(UV2.x, UV2.y) * TEXELS - 3.0) / 6.0);        // a small face: a fainter joint
float e = dt < EdgeW ? lerp(1.0, EdgeDark, small) : (dt < EdgeW * 2.0 ? lerp(1.0, EdgeMid, small) : 1.0);
float side = 1.0 - saturate(abs(Nz) * 2.0);                              // 1 on an upright face
float topd = floor((UV2.y - UV1.y) * TEXELS + 0.01);
if (topd == EdgeW && dt >= EdgeW && side > 0.5) { e *= EdgeLight; }     // the arris under the top edge catches the light
col *= e;
// moss: on tops (the slope), hanging from an upright face's top edge, and all over by the block's shelter (VC.a)
float up = saturate(Nz);
float amt = VC.a * MossAmount * (0.25 + MossTop * up) + up * MossBase;
float drip = (UV2.y - UV1.y) * TEXELS;
amt += side * saturate(1.0 - drip / (2.0 + MossDrip * Noise.a)) * VC.a * MossAmount * 2.0;
float pick = step(Noise.r * 0.9 + 0.12, amt);
col = lerp(col, Moss * MossTint, pick);
return col;
""".replace("TEXELS", "%.1f" % TEXELS)

GROUND_CODE = """
// five surfaces in one ground: each texel takes the last layer whose weight beats that texel's dither, so a boundary
// is a broken edge of whole texels, never a blend
float th = (Noise.r * 0.6 + Noise.a * 0.4) * 0.92 + 0.04;
float3 gt = GrassTint * (0.86 + 0.28 * B.g);
// (Warm > 0: the grass's own warmth by the lush mask: B.g 0 is a dry, sunlit, warm yellow-green, 1 a cool deep green;
// dry tufts of straw where it is driest. Warm 0 is the look as it was)
gt = lerp(gt, lerp(GrassWarm, GrassTint * 0.9, B.g), Warm);
gt = lerp(gt, GrassDry, Warm * step(Noise.b, DryTufts * saturate(0.55 - B.g)));
float3 col = Grass * gt;
col = lerp(col, Moss, step(th, B.r));
col = lerp(col, Dirt, step(th, A.r));
col = lerp(col, Path, step(th, A.g));
col = lerp(col, Gravel, step(th, A.b));
col = lerp(col, Cobble, step(th, A.a));
col = lerp(col, CoverTint, step(th, B.a * 0.6) * (1.0 - max(max(A.r, A.g), max(A.b, A.a))));   // flecks where ferns and flowers stand (they are not drawn far off)
// an upright face (a step's riser, a bank): the ground's SIDE, chosen by the face (|N.z| under 0.7), on its own axis.
// Under grass a bank: the turf's lip (2 to 4 texels, ragged by the column) over soil with roots and stones, earth and
// stone strata deeper down (T_RD_bank, read from the face's top edge: UV1, UV2 are the face's own metres). Under a
// path, gravel or cobble: the path's packed edge (T_RD_pathbank) under a worn top texel
float side = Side.x;
float2 P = WP.xy - N.xy * 12.5 * side;                                   // (on a side: a point of the column above it)
float3 top = col;                                                        // (the column's own top, for a side seen from far off)
if (side > 0.5)
{
    float along = abs(N.x) > abs(N.y) ? WP.y : WP.x;
    float colid = floor(along / 100.0 * TEXELS + 0.001);
    float dt = floor(max(UV2.y - UV1.y, 0.0) * TEXELS + 0.001);
    float h1 = frac(sin(colid * 12.9898 + floor(WP.z / 6.25) * 4.1414) * 43758.5453);
    float hT = floor(UV2.y * TEXELS + 0.001);                            // (the face's height in texels)
    // (a low step is turf all the way down: TurfStep texels and under, 6.5 = 20 cm as built. The map refresh of 10 Dec
    // 2026 sets it to 16.5, half a metre, on the three new maps: a slope's slab steps read as a green slope from the
    // RTS cameras, as Lanternwick Vale's always did, and only a real bank shows its soil)
    float lip = hT <= TurfStep ? hT : 2.0 + floor(h1 * 3.0);
    // (LowStep, 11 Dec 2026, Baal-Perazim; 0 as built: every other map draws as it did. The owner: "we're barely zoomed out,
    // and it's already looking kind of blotchy". A slope's low steps, TurfStep and under, were turf all the way down only
    // under GRASS: under scree, a path or earth each riser was the path's pale packed edge or soil, and a talus slope of
    // slab steps was a hatching of pale bars that then faded into the tops between SideNear and SideFar, right at the
    // close RTS zooms. With LowStep 1 a low riser is its column's own surface all the way down, whatever that is, and
    // the turf under the lip's first texel is hardly darker: a stepped slope is one surface at every distance)
    float low = LowStep * step(hT, TurfStep);
    float3 turf = dt < lip ? Grass * gt * (dt < 1.0 ? 1.0 : lerp(0.82, 0.95, low)) : Bank * (dt < lip + 1.0 ? 0.8 : 1.0);
    float worn = max(max(A.g, A.b), A.a);
    float3 edge = dt < 1.0 ? Path : PathBank;
    col = lerp(turf, edge, step(th, worn));
    col = lerp(col, Bank * 0.9, step(th, A.r) * (1.0 - step(th, worn)) * step(lip, dt + 1.0));
    col = lerp(col, top * 0.97, low * max(step(th, worn), step(th, A.r)));
    col = lerp(col, top, Side.y);
}
float2 cell = floor(P / 50.0);                                           // per-block variation: the 50 cm columns
float j = frac(sin(dot(cell, float2(12.9898, 78.233))) * 43758.5453);
col *= (1.0 - Shade * B.b) * (1.0 + BlockVar * (j - 0.5));
return col * Tint;
""".replace("TEXELS", "%.1f" % TEXELS)

MASKUV_CODE = """
// the masks' UV for this texel: the world position snapped to the texel's middle, in the mask's square (on an upright
// face: a point 12.5 cm into the column above it, so a riser takes its column's own layers)
float2 p = WP.xy - N.xy * 12.5 * Side.x;
float2 m = float2(p.x, -p.y) / 100.0;
m = (floor(m * TEXELS) + 0.5) / TEXELS;
float2 uv = (m - Origin.xy) / Origin.z;
return float2(uv.x, 1.0 - uv.y);
""".replace("TEXELS", "%.1f" % TEXELS)

TEXUV_CODE = """
// the tiles' UV: from above on a top, on the face's own axis on an upright face (32 texels a metre, the grid's own)
if (Side.x > 0.5)
{
    float along = abs(N.x) > abs(N.y) ? WP.y : WP.x;
    return float2(along, -WP.z) / 100.0 * (TEXELS / 128.0);
}
return WP.xy / 100.0 * (TEXELS / 128.0);
""".replace("TEXELS", "%.1f" % TEXELS)

BANKUV_CODE = """
// a side's UV: along the face, and down from its top edge a texel a texel (UV1, UV2: the face's own metres)
float along = abs(N.x) > abs(N.y) ? WP.y : WP.x;
float dt = floor(max(UV2.y - UV1.y, 0.0) * TEXELS + 0.001);
return float2(along / 100.0 * (TEXELS / 128.0), (dt + 0.5) / 128.0);
""".replace("TEXELS", "%.1f" % TEXELS)

# Is this an upright face of the ground, and one to draw as a side? (10 Dec 2026, the map refresh.) x: 1 on a real side,
# y: how far it has faded into its column's top with distance. Since the ground is Nanite (the performance pass of 10 Dec)
# its far clusters are simplified: a stair of slab steps becomes sloped triangles whose normals and UVs are blends of
# the tops' and the risers'. Read as a side, such a blend looked up the bank's texture hundreds of texels down, in its
# pale stone strata: white hatching over every slope from 500 m and more (Highcliff from the concept's view). A real
# side carries its own height in UV2.y, 20 m at most (a top carries 1000); and beyond SideNear .. SideFar a side is drawn as the top of
# its column anyway, where a riser is under a pixel: a slope reads as green ground from far off.
SIDE_CODE = """
float valid = step(abs(N.z), 0.7) * step(UV2.y, 20.0) * step(0.0, UV1.y) * step(UV1.y, UV2.y + 0.05);
float fade = saturate((distance(Cam, WP) - Near) / max(Far - Near, 1.0));
return float2(valid * step(fade, 0.995), fade);
"""

# the shading normal of the ground: the face's own close by (a riser is lit as the little wall it is), easing to straight
# up from FlatNear to FlatFar (from far off thousands of sub-pixel risers lit as walls are moire bands: M_ValGround's cure)
# (LowStep, LowFlat: on a map that asks for it a LOW riser, TurfStep and under, is never lit as a whole wall: LowFlat of
# the way to level ground from the first, the rest with distance. Close by a slope of slab steps keeps a soft relief;
# it is never a jumble of lit and unlit little walls, which is what read as blotches on scree at night)
FLAT_CODE = """
float t = saturate((distance(Cam, WP) - Near) / max(Far - Near, 1.0)) * Amount;
float low = LowStep * step(abs(N.z), 0.7) * step(UV2.y * TEXELS, TurfStep) * step(0.0, UV1.y);
t = max(t, low * LowFlat);
return normalize(lerp(N, float3(0, 0, 1), t));
""".replace("TEXELS", "%.1f" % TEXELS)


# a firelight's gentle flicker, -1 .. 1: a slow swell, a breath, a small quick tremble; p its own phase
FLICKER_CODE = """
float p = Ph * 41.0 + dot(OP.xy, float2(0.0131, 0.0217));
float f = 0.5 * sin(T * 2.3 + p) + 0.32 * sin(T * 5.9 + p * 1.7) + 0.18 * sin(T * 13.7 + p * 2.9);
return %s;
"""


def m_flicker():
    """The lamps' light function: the lantern's point light dips and swells with the same flicker (a light function can
    only dim, so the lamp rests a little under its full strength). Phase: an instance a lamp."""
    g = Graph("M_RD_LampFlicker")
    g.mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_LIGHT_FUNCTION)
    t = g.node(unreal.MaterialExpressionTime)
    zero = g.node(unreal.MaterialExpressionConstant3Vector, constant=unreal.LinearColor(0.0, 0.0, 0.0, 0.0))
    f = g.custom(FLICKER_CODE % "saturate(1.0 - Amp * (0.5 - 0.5 * f))", [("T", t), ("Ph", g.scalar("Phase", 0.0)), ("OP", zero), ("Amp", g.scalar("Amount", 0.3))],
                 unreal.CustomMaterialOutputType.CMOT_FLOAT1, "flicker")
    g.out(f, MP.MP_EMISSIVE_COLOR)
    return g.done(nanite=False)


def m_cloudshadow():
    """The sun's light function (UVLDayNight sets it on a level that takes the Redesign look, and its Strength by the
    camera's height): blocky cloud shadows drifting over the ground. T_RD_cloudmap: a texel is 8 m, a tile 512 m."""
    g = Graph("M_RD_CloudShadow")
    g.mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_LIGHT_FUNCTION)
    wp = g.node(unreal.MaterialExpressionWorldPosition)
    t = g.node(unreal.MaterialExpressionTime)
    uv = g.custom("return (WP.xy + T * float2(WindX, WindY)) / Size;", [("WP", wp), ("T", t), ("WindX", g.scalar("WindX", 260.0)), ("WindY", g.scalar("WindY", 110.0)),
                                                                         ("Size", g.scalar("Size", 51200.0))], unreal.CustomMaterialOutputType.CMOT_FLOAT2, "drift")
    c = g.tex("Map", TEX + "/T_RD_cloudmap", (uv, ""), unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    f = g.custom("return saturate(1.0 - Strength * C);", [("C", (c, "R")), ("Strength", g.scalar("Strength", 0.35))], unreal.CustomMaterialOutputType.CMOT_FLOAT1, "shade")
    g.out(f, MP.MP_EMISSIVE_COLOR)
    return g.done(nanite=False)


def m_block():
    g = Graph("M_RD_Block")
    uv0 = g.node(unreal.MaterialExpressionTextureCoordinate, coordinate_index=0)
    uv1 = g.node(unreal.MaterialExpressionTextureCoordinate, coordinate_index=1)
    uv2 = g.node(unreal.MaterialExpressionTextureCoordinate, coordinate_index=2)
    base = g.tex("Tex", TEX + "/T_RD_stone", (uv0, ""))
    moss = g.tex("MossTex", TEX + "/T_RD_moss", (uv0, ""))
    noise = g.tex("NoiseTex", TEX + "/T_RD_noise", (uv0, ""), unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    vc = g.node(unreal.MaterialExpressionVertexColor)
    vca = g.node(unreal.MaterialExpressionAppendVector)
    mel.connect_material_expressions(vc, "", vca, "A")
    mel.connect_material_expressions(vc, "A", vca, "B")
    na = g.node(unreal.MaterialExpressionAppendVector)
    mel.connect_material_expressions(noise, "RGB", na, "A")
    mel.connect_material_expressions(noise, "A", na, "B")
    nrm = g.node(unreal.MaterialExpressionVertexNormalWS)
    nz = g.node(unreal.MaterialExpressionComponentMask, r=False, g=False, b=True, a=False)
    mel.connect_material_expressions(nrm, "", nz, "")
    col = g.custom(BLOCK_CODE, [("Base", (base, "RGB")), ("Moss", (moss, "RGB")), ("Noise", na), ("VC", vca), ("UV1", uv1), ("UV2", uv2), ("Nz", nz),
                                ("Tint", g.vector("Tint", (1.08, 1.08, 1.08))), ("MossTint", g.vector("MossTint", (1, 1, 1))),
                                ("EdgeDark", g.scalar("EdgeDark", 0.62)), ("EdgeMid", g.scalar("EdgeMid", 0.86)), ("EdgeLight", g.scalar("EdgeLight", 1.12)),
                                ("EdgeW", g.scalar("EdgeWidth", 1.0)),
                                ("MossAmount", g.scalar("MossAmount", 0.0)), ("MossTop", g.scalar("MossTop", 0.9)), ("MossBase", g.scalar("MossBase", 0.0)),
                                ("MossDrip", g.scalar("MossDrip", 10.0))], desc="block")
    g.out(col, MP.MP_BASE_COLOR)
    g.out(g.scalar("Roughness", 0.9), MP.MP_ROUGHNESS)
    g.out(g.scalar("Metallic", 0.0), MP.MP_METALLIC)
    g.out(g.scalar("Specular", 0.25), MP.MP_SPECULAR)
    # glow: the colour times Emissive, with a firelight's gentle flicker (two slow sines and a quick one)
    # each lantern has its own phase: its glass's vertex alpha, and where its mesh stands
    t = g.node(unreal.MaterialExpressionTime)
    op = g.node(unreal.MaterialExpressionObjectPositionWS)
    fl = g.custom(FLICKER_CODE % "Col * Emissive * (1.0 + Flicker * f)",
                  [("Col", col), ("T", t), ("Ph", (vc, "A")), ("OP", op), ("Emissive", g.scalar("Emissive", 0.0)), ("Flicker", g.scalar("Flicker", 0.0))], desc="glow")
    g.out(fl, MP.MP_EMISSIVE_COLOR)
    return g.done(nanite=True, instanced=True)


def m_ground():
    g = Graph("M_RD_Ground")
    wp = g.node(unreal.MaterialExpressionWorldPosition)
    nrm = g.node(unreal.MaterialExpressionVertexNormalWS)
    uv1 = g.node(unreal.MaterialExpressionTextureCoordinate, coordinate_index=1)
    uv2 = g.node(unreal.MaterialExpressionTextureCoordinate, coordinate_index=2)
    origin = g.vector("MaskOrigin", (-56.0, -16.0, 112.0))          # x0, y0 (metres, +Y north) and the square's size
    cam = g.node(unreal.MaterialExpressionCameraPositionWS)
    side = g.custom(SIDE_CODE, [("N", nrm), ("WP", wp), ("Cam", cam), ("UV1", uv1), ("UV2", uv2), ("Near", g.scalar("SideNear", 22000.0)), ("Far", g.scalar("SideFar", 42000.0))],
                    unreal.CustomMaterialOutputType.CMOT_FLOAT2, "side")
    muv = g.custom(MASKUV_CODE, [("WP", wp), ("N", nrm), ("Origin", origin), ("Side", side)], unreal.CustomMaterialOutputType.CMOT_FLOAT2, "mask uv")
    tuv = g.custom(TEXUV_CODE, [("WP", wp), ("N", nrm), ("Side", side)], unreal.CustomMaterialOutputType.CMOT_FLOAT2, "texel uv")
    buv = g.custom(BANKUV_CODE, [("WP", wp), ("N", nrm), ("UV1", uv1), ("UV2", uv2)], unreal.CustomMaterialOutputType.CMOT_FLOAT2, "side uv")
    lin = unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR
    A = g.tex("MaskA", TEX + "/T_RD_noise", (muv, ""), lin)
    B = g.tex("MaskB", TEX + "/T_RD_noise", (muv, ""), lin)
    noise = g.tex("NoiseTex", TEX + "/T_RD_noise", (tuv, ""), lin)

    def rgba(t):
        a = g.node(unreal.MaterialExpressionAppendVector)
        mel.connect_material_expressions(t, "RGB", a, "A")
        mel.connect_material_expressions(t, "A", a, "B")
        return a

    layers = [(n, (g.tex(n + "Tex", TEX + "/T_RD_" + n.lower(), (tuv, "")), "RGB")) for n in ("Grass", "Moss", "Dirt", "Path", "Gravel", "Cobble")]
    layers += [(n, (g.tex(n + "Tex", TEX + "/T_RD_" + n.lower(), (buv, "")), "RGB")) for n in ("Bank", "PathBank")]
    col = g.custom(GROUND_CODE, layers + [("A", rgba(A)), ("B", rgba(B)), ("Noise", rgba(noise)), ("WP", wp), ("N", nrm), ("UV1", uv1), ("UV2", uv2), ("Side", side),
                                          ("Tint", g.vector("Tint", (1, 1, 1))), ("CoverTint", g.vector("CoverTint", (0.045, 0.13, 0.02))), ("GrassTint", g.vector("GrassTint", (0.74, 0.82, 0.66))),
                                          ("GrassWarm", g.vector("GrassWarm", (0.3, 0.34, 0.08))), ("GrassDry", g.vector("GrassDry", (0.62, 0.52, 0.2))),
                                          ("Warm", g.scalar("Warm", 0.0)), ("DryTufts", g.scalar("DryTufts", 0.12)), ("TurfStep", g.scalar("TurfStep", 6.5)),
                                          ("Shade", g.scalar("Shade", 0.3)), ("BlockVar", g.scalar("BlockVar", 0.07)), ("LowStep", g.scalar("LowStep", 0.0))], desc="ground")
    g.out(col, MP.MP_BASE_COLOR)
    g.out(g.scalar("Roughness", 0.95), MP.MP_ROUGHNESS)
    g.out(g.scalar("Specular", 0.2), MP.MP_SPECULAR)
    flat = g.custom(FLAT_CODE, [("N", nrm), ("WP", wp), ("Cam", cam), ("Near", g.scalar("FlatNear", 4000.0)), ("Far", g.scalar("FlatFar", 12000.0)),
                                ("Amount", g.scalar("FarFlat", 1.0)), ("UV1", uv1), ("UV2", uv2), ("TurfStep", g.scalar("TurfStep", 6.5)), ("LowStep", g.scalar("LowStep", 0.0)),
                                ("LowFlat", g.scalar("LowFlat", 0.7))], desc="far flat")
    g.mat.set_editor_property("tangent_space_normal", False)
    g.out(flat, MP.MP_NORMAL)
    return g.done(nanite=True)


def m_plant():
    g = Graph("M_RD_Plant")
    g.mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    g.mat.set_editor_property("two_sided", True)
    g.mat.set_editor_property("opacity_mask_clip_value", 0.5)
    uv0 = g.node(unreal.MaterialExpressionTextureCoordinate, coordinate_index=0)
    t = g.tex("Tex", TEX + "/T_RD_plants", (uv0, ""))
    vc = g.node(unreal.MaterialExpressionVertexColor)
    col = g.custom("return Base * VC * Tint;", [("Base", (t, "RGB")), ("VC", (vc, "")), ("Tint", g.vector("Tint", (1.05, 1.05, 1.0)))], desc="plant")
    g.out(col, MP.MP_BASE_COLOR)
    g.out(t, MP.MP_OPACITY_MASK, "A")
    g.out(g.scalar("Roughness", 0.9), MP.MP_ROUGHNESS)
    g.out(g.scalar("Specular", 0.1), MP.MP_SPECULAR)
    # lit as the ground it grows on, from either side: a world-space normal straight up (a two-sided card's own normal is
    # turned over for its back face, and half the cards of a tuft would be lit from below: black in shade)
    g.mat.set_editor_property("tangent_space_normal", False)
    g.out(g.node(unreal.MaterialExpressionConstant3Vector, constant=unreal.LinearColor(0.0, 0.0, 1.0, 0.0)), MP.MP_NORMAL)
    # a little wind: the corner's weight (the vertex alpha: 0 at the root) times two slow sines that travel with the place
    wp = g.node(unreal.MaterialExpressionWorldPosition)
    tm = g.node(unreal.MaterialExpressionTime)
    wpo = g.custom("float p = T * Speed + dot(WP.xy, float2(0.011, 0.017)); return float3(sin(p), cos(p * 0.83), 0.0) * (Amp * W);",
                   [("WP", wp), ("T", tm), ("W", (vc, "A")), ("Speed", g.scalar("WindSpeed", 1.6)), ("Amp", g.scalar("WindAmp", 3.0))], desc="wind")
    g.out(wpo, MP.MP_WORLD_POSITION_OFFSET)
    return g.done(nanite=False)


def m_cloud():
    g = Graph("M_RD_Cloud")
    g.mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    g.mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    g.mat.set_editor_property("two_sided", True)
    uv0 = g.node(unreal.MaterialExpressionTextureCoordinate, coordinate_index=0)
    t = g.tex("Tex", TEX + "/T_RD_cloud", (uv0, ""))
    inputs = [("Base", (t, "RGB")), ("Bright", g.scalar("Brightness", 1.5))]
    code = "return Base * Bright;"
    mpc = eal.load_asset("/Game/FX/daynight/MPC_DayNight") if eal.does_asset_exist("/Game/FX/daynight/MPC_DayNight") else None
    if mpc:                                                     # the day and night's tint of the clouds (gold at dusk, dark at night)
        cp = g.node(unreal.MaterialExpressionCollectionParameter, collection=mpc, parameter_name="CloudTint")
        inputs.append(("CloudTint", cp))
        code = "return Base * Bright * CloudTint.rgb;"
    g.out(g.custom(code, inputs, desc="cloud"), MP.MP_EMISSIVE_COLOR)
    op = g.custom("return A * Opacity;", [("A", (t, "A")), ("Opacity", g.scalar("Opacity", 0.96))], unreal.CustomMaterialOutputType.CMOT_FLOAT1, "opacity")
    g.out(op, MP.MP_OPACITY)
    return g.done(nanite=False)


# slot -> (parent, texture, {scalars}, {vectors}, moss texture)
SLOTS = {
    "stone": ("T_RD_stone", dict(MossAmount=0.85, MossTop=1.2, MossBase=0.05, MossDrip=6.0, EdgeDark=0.5, EdgeMid=0.8, Roughness=0.92), dict(Tint=(1.08, 1.08, 1.08)), "T_RD_moss"),
    "ore": ("T_RD_stone", dict(MossAmount=0.0, EdgeDark=0.72, EdgeMid=0.9, Roughness=0.85), dict(Tint=(1.0, 0.97, 0.93)), None),
    "stone_dark": ("T_RD_stone_dark", dict(EdgeDark=0.8, EdgeMid=0.94), dict(), None),
    "quarry_back": ("T_RD_stone_dark", dict(EdgeDark=1.0, EdgeMid=1.0, EdgeLight=1.0), dict(Tint=(0.8, 0.8, 0.8)), None),
    "wood": ("T_RD_wood", dict(EdgeDark=0.66, EdgeMid=0.88, Roughness=0.85), dict(), None),
    "wood_dark": ("T_RD_wood", dict(EdgeDark=0.62, EdgeMid=0.86, Roughness=0.88), dict(Tint=(0.62, 0.58, 0.55)), None),
    "plank": ("T_RD_plank", dict(EdgeDark=0.7, EdgeMid=0.9, Roughness=0.85), dict(), None),
    "wood_end": ("T_RD_wood_end", dict(EdgeDark=0.7, EdgeMid=0.9), dict(), None),
    "bark": ("T_RD_bark", dict(EdgeDark=0.8, EdgeMid=0.94, EdgeLight=1.0, MossAmount=0.0, MossBase=0.04, Roughness=0.95), dict(), "T_RD_moss"),
    "tile": ("T_RD_tile", dict(MossAmount=1.0, MossTop=0.9, MossBase=0.0, MossDrip=0.0, EdgeDark=0.7, EdgeMid=0.92, Roughness=0.82), dict(), "T_RD_moss"),
    "leaves": ("T_RD_leaves", dict(EdgeDark=1.0, EdgeMid=1.0, EdgeLight=1.0, Roughness=0.9, Specular=0.1), dict(Tint=(1.12, 1.12, 1.05)), None),
    "farleaf": ("T_RD_leaves", dict(EdgeDark=1.0, EdgeMid=1.0, EdgeLight=1.0, Roughness=0.95, Specular=0.05), dict(Tint=(1.0, 1.06, 1.0)), None),
    "metal": ("T_RD_metal", dict(EdgeDark=0.7, EdgeMid=0.9, EdgeLight=1.25, Roughness=0.55, Metallic=0.3), dict(), None),
    "rope": ("T_RD_rope", dict(EdgeDark=1.0, EdgeMid=1.0), dict(), None),
    "glow": ("T_RD_glow", dict(EdgeDark=1.0, EdgeMid=1.0, Emissive=3.0, Flicker=0.2, Roughness=0.6), dict(Tint=(1.0, 0.84, 0.62)), None),
    "paint": ("T_RD_paint", dict(EdgeDark=1.0, EdgeMid=1.0, EdgeLight=1.0, Roughness=0.85, Specular=0.15), dict(Tint=(1.0, 1.0, 1.0)), None),
    # the detailed trees' (Tools/redesign/rdtrees.py, build_trees.py, 11 Dec 2026): the cube's shade is in its vertices
    "blossom": ("T_RD_blossom", dict(EdgeDark=1.0, EdgeMid=1.0, EdgeLight=1.0, Roughness=0.85, Specular=0.12), dict(Tint=(1.0, 1.0, 1.0)), None),
    "needles": ("T_RD_needles", dict(EdgeDark=1.0, EdgeMid=1.0, EdgeLight=1.0, Roughness=0.9, Specular=0.08), dict(Tint=(1.12, 1.12, 1.04)), None),
    "pinebark": ("T_RD_pinebark", dict(EdgeDark=0.78, EdgeMid=0.93, EdgeLight=1.08, MossAmount=0.5, MossBase=0.0, Roughness=0.95), dict(), "T_RD_moss"),
    "cherrybark": ("T_RD_cherrybark", dict(EdgeDark=0.78, EdgeMid=0.93, EdgeLight=1.1, MossAmount=0.5, MossBase=0.0, Roughness=0.8, Specular=0.3), dict(), "T_RD_moss"),
    "ground_side": ("T_RD_dirt", dict(EdgeDark=1.0, EdgeMid=1.0, EdgeLight=1.0, MossAmount=1.0, MossTop=0.0, MossBase=0.0, MossDrip=14.0, Roughness=0.95), dict(MossTint=(0.93, 0.93, 0.93)), "T_RD_grass"),
}


def instance(name, parent, folder=MAT):
    mi, _ = asset(name, folder, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(mi, parent)
    return mi


def materials():
    block, ground, plant, cloud = m_block(), m_ground(), m_plant(), m_cloud()
    m_flicker()
    m_cloudshadow()
    for slot, (tex, scalars, vectors, moss) in SLOTS.items():
        mi = instance("MI_RD_" + slot, block)
        mel.set_material_instance_texture_parameter_value(mi, "Tex", eal.load_asset(TEX + "/" + tex))
        if moss:
            mel.set_material_instance_texture_parameter_value(mi, "MossTex", eal.load_asset(TEX + "/" + moss))
        for k, v in scalars.items():
            mel.set_material_instance_scalar_parameter_value(mi, k, v)
        for k, v in vectors.items():
            mel.set_material_instance_vector_parameter_value(mi, k, unreal.LinearColor(v[0], v[1], v[2], 1.0))
        mel.update_material_instance(mi)
        eal.save_loaded_asset(mi, False)
    for name, parent in (("MI_RD_plants", plant), ("MI_RD_cloud", cloud)):
        mi = instance(name, parent)
        mel.update_material_instance(mi)
        eal.save_loaded_asset(mi, False)
    print("materials: M_RD_Block (%d instances), M_RD_Ground, M_RD_Plant, M_RD_Cloud" % len(SLOTS))


def ground_instance(layout):
    """The level's own ground: M_RD_Ground with this level's masks and their square."""
    a, b = masks()
    mi = instance("MI_LookMine_Ground", eal.load_asset(MAT + "/M_RD_Ground"), LVL)
    mel.set_material_instance_texture_parameter_value(mi, "MaskA", a)
    mel.set_material_instance_texture_parameter_value(mi, "MaskB", b)
    m = layout["mask"]
    mel.set_material_instance_vector_parameter_value(mi, "MaskOrigin", unreal.LinearColor(m["x0"], m["y0"], m["size"], 1.0))
    mel.update_material_instance(mi)
    eal.save_loaded_asset(mi, False)
    return mi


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


def import_mesh(path, folder, ground_mi=None):
    name = os.path.splitext(os.path.basename(path))[0]
    meta = {}
    if os.path.exists(os.path.splitext(path)[0] + ".json"):
        meta = json.load(open(os.path.splitext(path)[0] + ".json"))
    col = name.endswith("_Col")
    cards = "plants" in meta.get("slots", []) or "cloud" in meta.get("slots", [])
    collide = col or meta.get("collision") == "complex"
    nanite = not (cards or collide)                 # (what a unit stands on or bumps into keeps every triangle: its collision is its faces)
    # (never over an existing mesh: a Nanite mesh imported over itself came out as broken triangles; it is deleted first,
    # which is why meshes() leaves the level before it starts and level() places everything again)
    if eal.does_asset_exist(folder + "/" + name):
        eal.delete_asset(folder + "/" + name)
    task = unreal.AssetImportTask()
    task.filename = path
    task.destination_path = folder
    task.automated, task.replace_existing, task.save = True, True, False
    task.options = pipeline(nanite)
    tools.import_asset_tasks([task])
    sm = eal.load_asset(folder + "/" + name)
    if not isinstance(sm, unreal.StaticMesh):
        print("NOT IMPORTED:", name)
        return None
    new, missing = [], []
    for m in sm.get_editor_property("static_materials"):
        slot = str(m.get_editor_property("material_slot_name"))
        key = slot[3:] if slot.startswith("RD_") else slot
        mi = ground_mi if key == "ground" else eal.load_asset(MAT + "/MI_RD_" + key) if eal.does_asset_exist(MAT + "/MI_RD_" + key) else None
        if mi is None and not col:
            missing.append(slot)
        new.append(unreal.StaticMaterial(material_interface=mi or m.get_editor_property("material_interface"), material_slot_name=m.get_editor_property("material_slot_name"),
                                         uv_channel_data=m.get_editor_property("uv_channel_data")))
    sm.set_editor_property("static_materials", new)
    body = sm.get_editor_property("body_setup")
    if body:
        body.set_editor_property("collision_trace_flag", unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE if collide else unreal.CollisionTraceFlag.CTF_USE_SIMPLE_AS_COMPLEX)
    eal.save_loaded_asset(sm, False)
    return sm, missing


def meshes(layout):
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    if world and world.get_name() == MAP.rsplit("/", 1)[-1]:
        les.save_current_level()
        les.load_level("/Engine/Maps/Entry")                   # (the level holds the meshes about to be replaced)
        unreal.SystemLibrary.collect_garbage()
    ground_mi = ground_instance(layout)
    n, tris, bad = 0, 0, []
    for folder, pattern in ((MESH, os.path.join(SRC, "Meshes", "*.glb")), (LVL, os.path.join(SRC, "LookMine", "*.glb"))):
        for path in sorted(glob.glob(pattern)):
            name = os.path.splitext(os.path.basename(path))[0]
            if ONLY and not name.startswith(tuple(ONLY)):
                continue
            r = import_mesh(path, folder, ground_mi)
            if r:
                n += 1
                tris += r[0].get_num_triangles(0)
                if r[1]:
                    bad.append("%s: %s" % (name, ",".join(r[1])))
    print("meshes: %d imported, %d triangles (LOD 0)%s" % (n, tris, ("; MISSING MATERIALS " + "; ".join(bad)) if bad else ""))


# ------------------------------------------------------------------------------------------------ the level
def spawn(cls, loc=None, rot=None, label=None, folder=None):
    a = eas.spawn_actor_from_class(cls, loc or unreal.Vector(0, 0, 0), rot or unreal.Rotator(0, 0, 0))
    if label:
        a.set_actor_label(label)
    if folder:
        a.set_folder_path(folder)
    return a


def static(path, folder, pos=(0, 0, 0), yaw=0.0, scale=1.0, label=None, collide=None, shadow=True):
    mesh = eal.load_asset(path)
    if mesh is None:
        return None
    a = eas.spawn_actor_from_object(mesh, vec(*pos), unreal.Rotator(roll=0, pitch=0, yaw=-yaw))
    a.set_actor_scale3d(unreal.Vector(scale, scale, scale))
    a.set_folder_path(folder)
    a.set_actor_label(label or mesh.get_name())
    c = a.static_mesh_component
    c.set_mobility(unreal.ComponentMobility.STATIC)
    if collide is False:
        c.set_editor_property("use_default_collision", False)
        c.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    if not shadow:
        c.set_editor_property("cast_shadow", False)
    return a


def blocker(mesh_name, pos, yaw, scale):
    """What stops a unit at a prop: its <name>_Col boxes, hidden. A hidden, untagged static mesh blocks pawns only
    (UVLGrid::ApplyLevelCollision), so the path grid leaves its cells out and clicks and arrows pass."""
    path = MESH + "/" + mesh_name + "_Col"
    if not eal.does_asset_exist(path):
        return None
    a = static(path, "Blockers", pos, yaw, scale, mesh_name + "_Col", shadow=False)
    a.set_actor_hidden_in_game(True)
    c = a.static_mesh_component
    c.set_editor_property("use_default_collision", False)
    c.set_collision_response_to_all_channels(unreal.CollisionResponseType.ECR_IGNORE)
    c.set_collision_response_to_channel(unreal.CollisionChannel.ECC_PAWN, unreal.CollisionResponseType.ECR_BLOCK)
    c.set_visibility(False)
    return a


def meta_of(name):
    p = os.path.join(SRC, "Meshes", name + ".json")
    return json.load(open(p)) if os.path.exists(p) else {}


def world_of(local, pos, yaw, scale):
    ca, sa = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
    x, y, z = local[0] * scale, local[1] * scale, local[2] * scale
    return (pos[0] + x * ca - y * sa, pos[1] + x * sa + y * ca, pos[2] + z)


def lamp(p, size, index=0):
    a = spawn(unreal.PointLight, vec(*p), None, None, "Lamps")
    lc = a.get_component_by_class(unreal.PointLightComponent)
    lc.set_mobility(unreal.ComponentMobility.STATIONARY)
    lc.set_editor_property("intensity_units", unreal.LightUnits.CANDELAS)
    lc.set_editor_property("intensity", P["lamp_cd"] * size)       # (the game reads the lamp's size back from this: UVLDayNight::TickLamps)
    lc.set_editor_property("attenuation_radius", P["lamp_radius"] * (0.6 + 0.4 * size))
    lc.set_editor_property("light_color", color8(P["lamp_color"]))
    lc.set_editor_property("source_radius", 12.0)
    lc.set_editor_property("cast_shadows", False)
    lc.set_editor_property("volumetric_scattering_intensity", 0.6)
    # its flicker: the light function, an instance a lamp so each has its own phase
    mi = instance("MI_LookMine_Flicker_%02d" % index, eal.load_asset(MAT + "/M_RD_LampFlicker"), LVL)
    mel.set_material_instance_scalar_parameter_value(mi, "Phase", (index * 0.6180339) % 1.0)
    mel.update_material_instance(mi)
    eal.save_loaded_asset(mi, False)
    lc.set_editor_property("light_function_material", mi)
    return a


def flame(p):
    ns = eal.load_asset("/Game/FX/vfx/NS_Fire_Small") if eal.does_asset_exist("/Game/FX/vfx/NS_Fire_Small") else None
    if ns is None:
        return None
    a = eas.spawn_actor_from_object(ns, vec(*p), unreal.Rotator(0, 0, 0))
    a.set_actor_scale3d(unreal.Vector(P["flame_scale"], P["flame_scale"], P["flame_scale"]))
    a.set_folder_path("Flames")
    return a


def lighting(layout):
    """The level's light, bare: a sun where the level's midday has it, tagged DayLook:Redesign, a sky atmosphere, a sky
    light, a height fog and an unbound post-process volume. Every number of the look (the sun's strength and colour, the
    sky's blue, the fog, the exposure and grade, the shafts, the cloud shadows) is UVLDayNight's, set as play begins
    (Source/SovereignRealms/VLDayNight.cpp, "A LOOK BY NAME"): one place for every map that takes the look, and all the
    day's hours from the same numbers. In the editor the level is therefore plainly lit."""
    bearing, elev = layout["sun"]["noon"]
    b, e = math.radians(bearing), math.radians(elev)
    # the light travels away from the sun: map direction (-sin b cos e, -cos b cos e, -sin e) -> Unreal (x, -y, z)
    dx, dy = -math.sin(b) * math.cos(e), math.cos(b) * math.cos(e)
    sun = spawn(unreal.DirectionalLight, unreal.Vector(0, 0, 3000), unreal.Rotator(roll=0, pitch=-elev, yaw=math.degrees(math.atan2(dy, dx))), "Sun", "Light")
    sun.tags = [unreal.Name("DayLook:Redesign")]
    lc = sun.get_component_by_class(unreal.DirectionalLightComponent)
    lc.set_mobility(unreal.ComponentMobility.MOVABLE)
    lc.set_editor_property("intensity", 5.0)
    lc.set_editor_property("atmosphere_sun_light", True)
    lc.set_editor_property("cast_shadows", True)
    spawn(unreal.SkyAtmosphere, label="SkyAtmosphere", folder="Light")
    sky = spawn(unreal.SkyLight, unreal.Vector(0, 0, 2000), label="SkyLight", folder="Light")
    sc = sky.get_component_by_class(unreal.SkyLightComponent)
    sc.set_mobility(unreal.ComponentMobility.MOVABLE)
    sc.set_editor_property("real_time_capture", True)
    fog = spawn(unreal.ExponentialHeightFog, unreal.Vector(0, 0, 0), label="Fog", folder="Light")
    fog.get_component_by_class(unreal.ExponentialHeightFogComponent).set_editor_property("enable_volumetric_fog", True)
    ppv = spawn(unreal.PostProcessVolume, label="Look", folder="Light")
    ppv.set_editor_property("unbound", True)
    s = ppv.get_editor_property("settings")
    try:
        s.set_editor_property("override_lumen_scene_detail", True)
        s.set_editor_property("lumen_scene_detail", 2.0)
        s.set_editor_property("override_lumen_final_gather_quality", True)
        s.set_editor_property("lumen_final_gather_quality", 2.0)
    except Exception:
        pass
    sil = eal.load_asset("/Game/Voxel/Materials/M_Silhouette")           # (as on every map: the hero shows through trees and buildings)
    if sil:
        s.set_editor_property("weighted_blendables", unreal.WeightedBlendables(array=[unreal.WeightedBlendable(weight=1.0, object=sil)]))
    ppv.set_editor_property("settings", s)
    clouds(layout)


def clouds(layout):
    """Blocky clouds and birds: the game's own AVLSky (the troops' style; one cloud style for the game), with the other
    maps' materials (used, never written). Their shadows on the ground are the sun's light function (M_RD_CloudShadow)."""
    sk = layout.get("sky")
    if not sk:
        return
    a = spawn(unreal.VLSky, unreal.Vector(0, 0, 0), None, "Sky", "Light")
    a.set_editor_property("cloud_centres", [vec(c[0], c[1], c[2]) for c in sk["clouds"]])
    a.set_editor_property("cloud_sizes", [unreal.Vector(c[3] * 100.0, c[4] * 100.0, c[5] * 100.0) for c in sk["clouds"]])
    a.set_editor_property("flock_centres", [vec(f[0], f[1], f[2]) for f in sk["flocks"]])
    a.set_editor_property("flock_radii", [f[3] * 100.0 for f in sk["flocks"]])
    a.set_editor_property("birds_per_flock", int(sk.get("birds_per_flock", 6)))
    for prop, name in (("cloud_material", "MI_Vox_cloud"), ("bird_material", "MI_Vox_bird")):
        if eal.does_asset_exist("/Game/Voxel/Materials/" + name):
            a.set_editor_property(prop, eal.load_asset("/Game/Voxel/Materials/" + name))


def relight(layout):
    for a in eas.get_all_level_actors():
        if str(a.get_folder_path()).startswith("Light"):
            eas.destroy_actor(a)
    lighting(layout)
    les.save_current_level()
    print("relit:", {k: P[k] for k in sorted(LOOK)})


def level(layout):
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    if world and world.get_name() == MAP.rsplit("/", 1)[-1]:
        les.save_current_level()
    if eal.does_asset_exist(MAP):
        les.load_level(MAP)
    else:
        les.new_level(MAP)
    for a in eas.get_all_level_actors():
        if isinstance(a, (unreal.WorldSettings, unreal.Brush)) and not isinstance(a, unreal.Volume):
            continue
        try:
            eas.destroy_actor(a)
        except Exception:
            pass
    lighting(layout)
    # the cameras
    cam = layout["camera"]
    actor = spawn(unreal.CameraActor, vec(*cam["pos"]), unreal.Rotator(roll=0, pitch=cam["pitch"], yaw=cam["yaw"] - 90.0), "PostcardCamera", "Cameras")
    actor.tags = [unreal.Name("Postcard")]
    cc = actor.get_component_by_class(unreal.CameraComponent)
    cc.set_editor_property("field_of_view", cam["fov"])
    cc.set_editor_property("aspect_ratio", cam["width"] / float(cam["height"]))
    cc.set_editor_property("constrain_aspect_ratio", True)
    sp = layout["spawn"]
    spawn(unreal.PlayerStart, vec(sp["pos"][0], sp["pos"][1], sp["pos"][2] + 1.2), unreal.Rotator(roll=0, pitch=0, yaw=-sp["yaw"]), "KingStart", "Cameras")
    # the ground a unit stands on (tag Ground: the path grid samples exactly these), and what dresses it (no collision)
    counts = {}
    # (kind, folder, tags, collision, shadows, not drawn beyond: pebbles 60 m, ferns and flowers 170 m, from their chunk's middle)
    for kind, folder, tags, collide, shadow, far in (("ground", "Terrain", ["Ground"], None, True, 0), ("facing", "Dressing/Facing", [], False, True, 0),
                                                     ("scatter", "Dressing/Scatter", [], False, True, 0), ("pebbles", "Dressing/Pebbles", [], False, False, 6000),
                                                     ("flowers", "Dressing/Flowers", [], False, True, 17000), ("plants", "Dressing/Plants", [], False, False, 0),
                                                     ("ferns", "Dressing/Ferns", [], False, False, 17000), ("backdrop", "Scenery", ["Backdrop"], False, True, 0)):
        for name in layout["chunks"].get(kind, []):
            a = static(LVL + "/" + name, folder, collide=collide, shadow=shadow)
            if a is None:
                print("MISSING", name)
                continue
            a.tags = [unreal.Name(t) for t in tags]
            c = a.static_mesh_component
            if far:
                c.set_editor_property("ld_max_draw_distance", float(far))
            if kind in ("plants", "ferns"):
                try:
                    c.set_editor_property("world_position_offset_disable_distance", 6000)
                except Exception:
                    pass
                c.set_editor_property("affect_distance_field_lighting", False)
            if kind == "backdrop":
                c.set_editor_property("affect_distance_field_lighting", False)
            counts[kind] = counts.get(kind, 0) + 1
    for name in layout["chunks"].get("blockers", []):          # what is taller than 15 cm on walkable ground: its cell is blocked
        a = static(LVL + "/" + name, "Blockers", shadow=False)
        if a:
            a.set_actor_hidden_in_game(True)
            c = a.static_mesh_component
            c.set_editor_property("use_default_collision", False)
            c.set_collision_response_to_all_channels(unreal.CollisionResponseType.ECR_IGNORE)
            c.set_collision_response_to_channel(unreal.CollisionChannel.ECC_PAWN, unreal.CollisionResponseType.ECR_BLOCK)
            c.set_visibility(False)
    # the props: an actor each; what a unit must walk round has its hidden blocker; lamps and flames at the lanterns
    nl = nf = nb = 0
    for p in layout["props"]:
        m = meta_of(p["mesh"])
        solid = m.get("collision") == "complex"
        a = static(MESH + "/" + p["mesh"], "Props", p["pos"], p["yaw"], p["scale"], collide=None if solid else False)
        if a is None:
            print("MISSING", p["mesh"])
            continue
        if p.get("tags"):
            a.tags = [unreal.Name(t) for t in p["tags"]]
        if m.get("blockers") and blocker(p["mesh"], p["pos"], p["yaw"], p["scale"]):
            nb += 1
        for (lx, ly, lz, size) in m.get("lights", []):
            lamp(world_of((lx, ly, lz), p["pos"], p["yaw"], p["scale"]), size, nl)
            nl += 1
        for fl in m.get("flames", []):                      # (none now: the owner had the lanterns' flames out, 7 Dec; a mesh may still ask for one)
            if flame(world_of(fl, p["pos"], p["yaw"], p["scale"])):
                nf += 1
    # the trees: the game's own (/Game/Voxel/Meshes SM_Tree2_*: used, never written), trunk and crown as on every map; the
    # ring's are their far meshes (_L2), which stop nothing
    VOX = "/Game/Voxel/Meshes/"
    nt = 0
    for t in layout["trees"]:
        far = bool(t.get("far"))
        # (the far mesh only where it is far: within 45 m of the playable square the overview looks straight at it)
        away = max(abs(t["pos"][0] - layout["centre"][0]), abs(t["pos"][1] - layout["centre"][1])) - layout["half"]
        suffix = "_L2" if far and away > 45.0 and eal.does_asset_exist(VOX + t["mesh"] + "_Leaves_L2") else ""
        trunk = static(VOX + t["mesh"] + "_Trunk" + (suffix if eal.does_asset_exist(VOX + t["mesh"] + "_Trunk" + suffix) else ""), "Trees/Far" if far else "Trees",
                       t["pos"], t["yaw"], t["scale"], collide=False if far else None)
        leaves = static(VOX + t["mesh"] + "_Leaves" + suffix, "Trees/Far" if far else "Trees", t["pos"], t["yaw"], t["scale"], collide=False)
        if trunk is None or leaves is None:
            print("MISSING TREE", t["mesh"])
            continue
        nt += 1
        c = leaves.static_mesh_component
        c.set_editor_property("affect_distance_field_lighting", False)      # crowns shade the ground from the sun, not from the sky
        c.set_editor_property("affect_dynamic_indirect_lighting", False)
        if far:
            leaves.tags = [unreal.Name("Backdrop")]
            trunk.tags = [unreal.Name("Backdrop")]
            trunk.static_mesh_component.set_editor_property("affect_distance_field_lighting", False)
        else:
            leaves.tags = [unreal.Name("Canopy")]              # (AVLKing stops drawing a crown that hides him from the camera)
            c.set_mobility(unreal.ComponentMobility.STATIONARY)
    # the map's edge: hidden walls that stop pawns only
    cube = eal.load_asset("/Engine/BasicShapes/Cube")
    half = layout["half"] - 1.0
    cx, cy = layout["centre"]
    for (x, y, sx, sy) in ((half, 0, 1, 2 * half + 2), (-half, 0, 1, 2 * half + 2), (0, half, 2 * half + 2, 1), (0, -half, 2 * half + 2, 1)):
        a = eas.spawn_actor_from_object(cube, vec(cx + x, cy + y, 10.0), unreal.Rotator(0, 0, 0))
        a.set_actor_scale3d(unreal.Vector(sx, sy, 60.0))
        a.set_folder_path("Bounds")
        a.set_actor_hidden_in_game(True)
        a.tags = [unreal.Name("Barrier")]
        c = a.static_mesh_component
        c.set_editor_property("use_default_collision", False)
        c.set_collision_response_to_all_channels(unreal.CollisionResponseType.ECR_IGNORE)
        c.set_collision_response_to_channel(unreal.CollisionChannel.ECC_PAWN, unreal.CollisionResponseType.ECR_BLOCK)
        c.set_editor_property("cast_shadow", False)
        c.set_visibility(False)
    les.save_current_level()
    print("lookmine level: %s; %d props, %d trees, %d blockers, %d lamps, %d flames" % (counts, len(layout["props"]), nt, nb, nl, nf))


layout = json.load(open(os.path.join(SRC, "lookmine.json")))
if "textures" in STEPS:
    textures()
if "materials" in STEPS:
    materials()
if "meshes" in STEPS:
    meshes(layout)
if "level" in STEPS:
    level(layout)
if "light" in STEPS:
    relight(layout)
