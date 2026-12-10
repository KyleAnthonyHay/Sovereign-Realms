"""The material of the second-generation maps' water, /Game/Materials/water2 (the owner, 9 Dec 2026;
Docs/UE59/WATER_GEN2.md). Run inside the editor:

    python Tools/ue_py.py Tools/ue59/water2_materials.py

  M_W2_Water     the water, for the Water System's bodies (Tools/ue59/water2_bodies.py): Unreal's Single Layer Water.
                 THE WATER is clear: the bed shows through the shallows and goes as the water deepens (Absorption,
                 Scattering: per cm, times Density), so shallow-to-deep is the bed's own depth, nothing drawn. A gentle
                 swell of a few crossing waves tilts the surface (WaveSlope, WaveLength, WaveSpeed), finer ripples among
                 them (Ripple).
                 THE FOAM is the same material's top layer (Single Layer Water's own: base colour and opacity), so it is
                 lit by the sun and the moon as the land is:
                   the shoreline   a line of lace wherever the water meets anything, the land, a rock, a pier's pile
                                   (the scene's depth under the pixel: Contact, cm of water), and a soft band along the shore
                   the wave wash   thin sheets of foam that run in to the shore one after another on open water and
                                   lakes (WashGap, WashRate, WashReach, Wash)
                   a river         streaks carried by the current (Streaks, StreakSize, FlowRate), and ripples that run
                                   with it (FlowSlope, FlowSpeed)
                   the falls       the mesh's upright faces: white water running down (FallRate, FallSize, FallFoam)
                 BY THE GAME'S SHORE MAP (UVLWaterLook's texture, handed to the bodies at play by UVLWaterGen2:
                 ShoreTex, ShoreRect, ShoreRange, ShoreOn): how far the shore is, how open the water is (the sea, a lake,
                 a river: a longer, stronger swell the more open) and the way a river runs. Without it (the editor's
                 viewport) the water is still water far from any shore: only the contact line shows.
                 NEARBY SIMULATIONS (UVLWaterGen2, through UVLWaterLook::SetSimPatch: SimTex0 / SimRect0 / SimOn0 and
                 the same with 1): inside a simulation's patch its surface's normals are added to the swell (SimSlope),
                 fading out at the patch's edge.
  MI_W2_Water    its instance (what the levels' bodies use)
Nothing of /Game/Voxel, /Game/UE59 or /Game/FX/water is changed: the lace is read from /Game/FX/water/T_Water_Lace.
"""
import unreal

DIR = "/Game/Materials/water2"
eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
MP = unreal.MaterialProperty
CT = unreal.CustomMaterialOutputType


def get_material(name):
    path = DIR + "/" + name
    if eal.does_asset_exist(path):
        mat = eal.load_asset(path)
        mel.delete_all_material_expressions(mat)
    else:
        mat = tools.create_asset(name, DIR, unreal.Material, unreal.MaterialFactoryNew())
    return mat


class G:
    def __init__(self, mat):
        self.mat = mat
        self.n = 0

    def node(self, cls, **props):
        self.n += 1
        e = mel.create_material_expression(self.mat, cls, -1600 + (self.n % 6) * 240, -600 + (self.n // 6) * 170)
        for k, v in props.items():
            e.set_editor_property(k, v)
        return e

    def scalar(self, name, default):
        return self.node(unreal.MaterialExpressionScalarParameter, parameter_name=name, default_value=default)

    def colour(self, name, r, g, b, a=1.0):
        return self.node(unreal.MaterialExpressionVectorParameter, parameter_name=name, default_value=unreal.LinearColor(r, g, b, a))

    def link(self, src, dst, dst_in, src_out=""):
        if not mel.connect_material_expressions(src, src_out, dst, dst_in):
            raise RuntimeError("connect failed: %s.%s -> %s.%s" % (src.get_name(), src_out, dst.get_name(), dst_in))

    def custom(self, code, out_type, inputs, desc, outputs=None):
        c = self.node(unreal.MaterialExpressionCustom, code=code, output_type=out_type, description=desc)
        if outputs:
            outs = []
            for name, typ in outputs:
                co = unreal.CustomOutput()
                co.set_editor_property("output_name", name)
                co.set_editor_property("output_type", typ)
                outs.append(co)
            c.set_editor_property("additional_outputs", outs)
        ins = []
        for item in inputs:
            ci = unreal.CustomInput()
            ci.set_editor_property("input_name", item[0])
            ins.append(ci)
        c.set_editor_property("inputs", ins)
        for item in inputs:
            self.link(item[1], c, item[0], item[2] if len(item) > 2 else "")
        return c

    def out(self, src, prop, src_out=""):
        if not mel.connect_material_property(src, src_out, prop):
            raise RuntimeError("output connect failed: %s" % prop)

    def finish(self):
        mel.layout_material_expressions(self.mat)
        mel.recompile_material(self.mat)
        eal.save_loaded_asset(self.mat, False)


def instance(name, parent, scalars=None, vectors=None):
    path = DIR + "/" + name
    mi = eal.load_asset(path) if eal.does_asset_exist(path) else tools.create_asset(name, DIR, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(mi, parent)
    for k, v in (scalars or {}).items():
        mel.set_material_instance_scalar_parameter_value(mi, k, v)
    for k, v in (vectors or {}).items():
        mel.set_material_instance_vector_parameter_value(mi, k, unreal.LinearColor(*v))
    mel.update_material_instance(mi)
    eal.save_loaded_asset(mi, False)
    return mi


# ---------------------------------------------------------------------------------------------- the water (the bodies)
WATER = """
// Normal: world space. Foam: how much of the top layer (white water) covers the water here.
Foam = 0.0;
Rough = Roughness;
// ---- the game's shore map: st.a how far the shore is, st.rg the way a river runs, st.b how open the water is
float2 suv = (P.xy - Rect.xy) * Rect.zw;
float4 st = Texture2DSampleLevel(Shore, ShoreSampler, suv, 0);
float d = lerp(DefaultDist, st.a * Range, ShoreOn);
float2 flow = (st.rg * 2.0 - 1.0) * ShoreOn;
float fl = saturate(length(flow) * 1.3);
float open = lerp(0.45, st.b, ShoreOn);
float2 fdir = fl > 0.02 ? normalize(flow) : float2(1.0, 0.0);
float2 fside = float2(-fdir.y, fdir.x);
if (N.z < 0.5)
{
    // ---- a fall's face: white water running down it. A fall across the blocks' diagonal is a zigzag of faces: drawn
    // and lit along the way the river runs (where the map knows it), not by each face, it is one sheet of water
    float2 across = fl > 0.02 ? fside : normalize(float2(-N.y, N.x) + float2(1e-4, 0.0));
    float u = dot(P.xy, across) / FallSize;
    float v = P.z / (FallSize * 3.5);
    // (the lace drawn long down the face, two layers at two speeds: streaks of white water with clearer threads between)
    float fa = Texture2DSample(Lace, LaceSampler, float2(u * 2.1, v * 0.22 + T * FallRate)).r;
    float fb = Texture2DSample(Lace, LaceSampler, float2(u * 3.7 + 0.3, v * 0.31 + T * FallRate * 1.45)).r;
    Foam = saturate(0.5 + fa * 0.75 + fb * 0.6 - 0.25 * fa * fb) * FallFoam;
    Rough = 0.55;
    return fl > 0.02 ? normalize(float3(fdir * 0.75, 0.66)) : N;
}
float2 p = P.xy;
// ---- a gentle swell: six crossing waves (world cm), their slopes summed, finer ripples among them; more of it the
// more open the water is
float2 g = float2(0.0, 0.0);
float t = T * Speed * (1.0 + 1.5 * fl * FlowSpeed);
float amp = Slope * lerp(0.5, 1.0, open);
static const float2 dir[6] = { float2(0.94, 0.34), float2(-0.42, 0.91), float2(0.71, -0.70), float2(-0.88, -0.47), float2(0.17, 0.98), float2(0.56, 0.83) };
static const float len[6] = { 1.0, 0.63, 0.41, 0.27, 0.17, 0.11 };
for (int i = 0; i < 6; ++i)
{
    float k = 6.2832 / (Len * lerp(0.55, 1.0, open) * len[i]);
    float w = sqrt(980.0 * k) * 0.35;
    float a = lerp(amp, amp * Ripple, saturate((float)i / 3.0 - 0.34));
    g += dir[i] * (a * cos(dot(dir[i], p) * k - t * w + (float)i * 1.7));
}
// ---- a river: the same ripples, quicker and a little steeper the faster it runs. (Not wave trains laid along the
// current: their phase was the place along the map's direction of flow, which the map holds in 8 bits a 1.25 m cell,
// so every step of that direction was a crease in the surface, a thin bright line running down the river.)
g *= 1.0 + FlowSlope * 8.0 * fl;
// ---- nearby simulations (Niagara Fluids' shallow water, UVLWaterGen2): the simulated surface's normals inside its
// patch, fading to nothing at the patch's edge
// (2026-12-09: a place whose SimKind is 1 holds a FluidNinja simulation's velocity + density target instead (UVLNinja:
// the water round wading troops and boats). Its density (b) is disturbed water: foam where it is, and the surface
// tilts along its gradient: the wake's and the ripples' edges)
float nfoam = 0.0;
float2 u0 = (p - SimRect0.xy) * SimRect0.zw;
float e0 = smoothstep(0.0, 1.0, saturate((0.5 - length(u0 - 0.5)) * 3.0)) * SimOn0;      // (a round patch, fading out over its outer two thirds: no edge)
if (e0 > 0.0 && SimKind0 > 0.5)
{
    float2 v0 = lerp(u0, float2(u0.y, u0.x), step(0.5, NinjaSwap));
    v0 = lerp(v0, 1.0 - v0, float2(step(0.5, NinjaFlipU), step(0.5, NinjaFlipV)));
    float c0 = Texture2DSampleLevel(Sim0, Sim0Sampler, v0, 0).b;
    float cx = Texture2DSampleLevel(Sim0, Sim0Sampler, v0 + float2(NinjaTexel, 0.0), 0).b - c0;
    float cy = Texture2DSampleLevel(Sim0, Sim0Sampler, v0 + float2(0.0, NinjaTexel), 0).b - c0;
    g += clamp(float2(cx, cy) * NinjaSlope, -SimMax, SimMax) * e0;
    nfoam += saturate(c0 * NinjaFoam) * e0;
}
else if (e0 > 0.0)
{
    // (the simulation's normal, unit length and facing up, or nothing: a target not written yet is no wave; and no
    // steeper than SimMax, so what a body thrown about does to the grid stays a ripple)
    float3 n0 = Texture2DSampleLevel(Sim0, Sim0Sampler, u0, 0).xyz;
    float l0 = length(n0);
    float ok0 = step(0.85, l0) * step(l0, 1.15) * step(0.35, n0.z);
    g += clamp(-n0.xy / max(n0.z, 0.35), -SimMax, SimMax) * (ok0 * e0 * SimSlope);
}
float2 u1 = (p - SimRect1.xy) * SimRect1.zw;
float e1 = smoothstep(0.0, 1.0, saturate((0.5 - length(u1 - 0.5)) * 3.0)) * SimOn1;      // (a round patch, fading out over its outer two thirds: no edge)
if (e1 > 0.0 && SimKind1 > 0.5)
{
    float2 v1 = lerp(u1, float2(u1.y, u1.x), step(0.5, NinjaSwap));
    v1 = lerp(v1, 1.0 - v1, float2(step(0.5, NinjaFlipU), step(0.5, NinjaFlipV)));
    float c1 = Texture2DSampleLevel(Sim1, Sim1Sampler, v1, 0).b;
    float dx1 = Texture2DSampleLevel(Sim1, Sim1Sampler, v1 + float2(NinjaTexel, 0.0), 0).b - c1;
    float dy1 = Texture2DSampleLevel(Sim1, Sim1Sampler, v1 + float2(0.0, NinjaTexel), 0).b - c1;
    g += clamp(float2(dx1, dy1) * NinjaSlope, -SimMax, SimMax) * e1;
    nfoam += saturate(c1 * NinjaFoam) * e1;
}
else if (e1 > 0.0)
{
    float3 n1 = Texture2DSampleLevel(Sim1, Sim1Sampler, u1, 0).xyz;
    float l1 = length(n1);
    float ok1 = step(0.85, l1) * step(l1, 1.15) * step(0.35, n1.z);
    g += clamp(-n1.xy / max(n1.z, 0.35), -SimMax, SimMax) * (ok1 * e1 * SimSlope);
}
// ---- lace: two layers drifting across each other, so the threads form and part
float2 uv = p / LaceSize;
float la = Texture2DSample(Lace, LaceSampler, uv + T * float2(0.011, 0.007)).r;
float lb = Texture2DSample(Lace, LaceSampler, uv * 0.61 + T * float2(-0.008, 0.012) + float2(0.37, 0.11)).r;
float lace = saturate(la * 1.2 + lb * 0.9 - 0.55);
// ---- where the water meets the land, a rock, a pile: the water under this pixel is thin
float wd = max(SceneZ - PixelZ, 0.0);
float contact = 1.0 - saturate(wd / Contact);
float edge = contact * contact * (0.35 + 1.1 * lace);
// ---- along the shore a soft band, and the wash: thin sheets of foam that run in to it one after another
float band = (1.0 - smoothstep(0.0, FoamWidth, d)) * lace * 0.8;
float ph = d / WashGap + T * WashRate + lb * 0.35;
float wv = frac(ph);
float front = smoothstep(0.0, 0.1, wv) * (1.0 - smoothstep(0.1, 0.55, wv));
// (on still, open water only: the sea and a lake. Where a current runs at all, or the water is a river's, there is
// none: its fronts follow the shore's distance, and in a river they were thin white lines down its middle)
float wash = front * (1.0 - smoothstep(WashReach * 0.35, WashReach, d)) * saturate((open - 0.25) * 6.0) * (1.0 - smoothstep(0.02, 0.12, fl)) * (0.06 + 1.25 * lace) * Wash;
// ---- a river: streaks of foam carried by the current
// (the lace carried along the map's flow in two phases half a cycle apart, each fading out as it has run its length
// and starting again: no place's pattern depends on the direction's exact value, so no seams where it steps)
float2 q = p / StreakSize;
float ph0 = frac(T * FlowRate), ph1 = frac(T * FlowRate + 0.5);
float s1 = Texture2DSample(Lace, LaceSampler, q - flow * (ph0 * 0.6)).r * Texture2DSample(Lace, LaceSampler, q * 1.7 + 0.31 - flow * (ph0 * 0.9)).r;
float s2 = Texture2DSample(Lace, LaceSampler, q + 0.5 - flow * (ph1 * 0.6)).r * Texture2DSample(Lace, LaceSampler, q * 1.7 + 0.83 - flow * (ph1 * 0.9)).r;
float sblend = lerp(s1, s2, abs(1.0 - 2.0 * ph0));
// (near the camera only: from the RTS view they are finer than a pixel and would be a grey veil)
float streak = saturate((sblend - StreakFloor) * 5.0) * fl * Streaks * (1.0 - smoothstep(3500.0, 9000.0, PixelZ));
// (FluidNinja's disturbed water: broken into the lace's threads, so that a wake is foam and not a white sheet)
Foam = saturate(edge + band + wash + streak + nfoam * (0.3 + 1.1 * lace)) * TopFoam;
Rough = lerp(Roughness, 0.6, Foam);
return normalize(float3(-g.x, -g.y, 1.0));
"""


def water():
    mat = get_material("M_W2_Water")
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_SINGLE_LAYER_WATER)
    mat.set_editor_property("tangent_space_normal", False)
    mat.set_editor_property("two_sided", False)
    mat.set_editor_property("used_with_static_lighting", False)
    mat.set_editor_property("used_with_water", True)
    g = G(mat)
    # (the Single Layer Water output first: without it every link compiles a broken material)
    slw = g.node(unreal.MaterialExpressionSingleLayerWaterMaterialOutput)
    dens = g.scalar("Density", 1.3)
    for name, pin, rgb in (("Scattering", "ScatteringCoefficients", (0.0005, 0.0019, 0.0022)), ("Absorption", "AbsorptionCoefficients", (0.0058, 0.0016, 0.0010))):
        m = g.node(unreal.MaterialExpressionMultiply)
        g.link(g.colour(name, *rgb), m, "A")
        g.link(dens, m, "B")
        g.link(m, slw, pin)
    g.link(g.scalar("PhaseG", 0.0), slw, "PhaseG")
    g.link(g.scalar("BehindScale", 1.0), slw, "ColorScaleBehindWater")
    shore = g.node(unreal.MaterialExpressionTextureObjectParameter, parameter_name="ShoreTex", texture=unreal.load_asset("/Engine/EngineResources/WhiteSquareTexture"))
    lace = g.node(unreal.MaterialExpressionTextureObjectParameter, parameter_name="Lace", texture=eal.load_asset("/Game/FX/water/T_Water_Lace"))
    rect = g.node(unreal.MaterialExpressionVectorParameter, parameter_name="ShoreRect", default_value=unreal.LinearColor(0, 0, 0, 0))
    c = g.custom(WATER, CT.CMOT_FLOAT3,
                 [("P", g.node(unreal.MaterialExpressionWorldPosition)), ("N", g.node(unreal.MaterialExpressionVertexNormalWS)), ("T", g.node(unreal.MaterialExpressionTime)),
                  ("Shore", shore), ("Lace", lace), ("Rect", rect, "RGBA"), ("Range", g.scalar("ShoreRange", 4000.0)), ("ShoreOn", g.scalar("ShoreOn", 0.0)),
                  ("DefaultDist", g.scalar("DefaultDist", 4000.0)),
                  ("SceneZ", g.node(unreal.MaterialExpressionSceneDepthWithoutWater)), ("PixelZ", g.node(unreal.MaterialExpressionPixelDepth)),
                  ("Roughness", g.scalar("Roughness", 0.07)),
                  ("Len", g.scalar("WaveLength", 1100.0)), ("Slope", g.scalar("WaveSlope", 0.034)), ("Speed", g.scalar("WaveSpeed", 0.9)), ("Ripple", g.scalar("Ripple", 0.8)),
                  ("FlowSlope", g.scalar("FlowSlope", 0.05)), ("FlowSpeed", g.scalar("FlowSpeed", 1.0)),
                  ("Contact", g.scalar("Contact", 34.0)), ("LaceSize", g.scalar("LaceSize", 520.0)), ("FoamWidth", g.scalar("FoamWidth", 110.0)),
                  ("WashGap", g.scalar("WashGap", 260.0)), ("WashRate", g.scalar("WashRate", 0.16)), ("WashReach", g.scalar("WashReach", 620.0)), ("Wash", g.scalar("Wash", 0.9)),
                  ("StreakSize", g.scalar("StreakSize", 700.0)), ("FlowRate", g.scalar("FlowRate", 0.22)), ("StreakFloor", g.scalar("StreakFloor", 0.12)),
                  ("Streaks", g.scalar("Streaks", 0.55)), ("TopFoam", g.scalar("TopFoam", 0.9)),
                  ("Sim0", g.node(unreal.MaterialExpressionTextureObjectParameter, parameter_name="SimTex0", texture=unreal.load_asset("/Engine/EngineResources/Black"))),
                  ("Sim1", g.node(unreal.MaterialExpressionTextureObjectParameter, parameter_name="SimTex1", texture=unreal.load_asset("/Engine/EngineResources/Black"))),
                  ("SimRect0", g.colour("SimRect0", 0, 0, 0, 0), "RGBA"), ("SimRect1", g.colour("SimRect1", 0, 0, 0, 0), "RGBA"),
                  ("SimOn0", g.scalar("SimOn0", 0.0)), ("SimOn1", g.scalar("SimOn1", 0.0)), ("SimSlope", g.scalar("SimSlope", 0.4)), ("SimMax", g.scalar("SimMax", 0.16)),
                  ("SimKind0", g.scalar("SimKind0", 0.0)), ("SimKind1", g.scalar("SimKind1", 0.0)), ("NinjaTexel", g.scalar("NinjaTexel", 1.0 / 512.0)),
                  ("NinjaSlope", g.scalar("NinjaSlope", 1.6)), ("NinjaFoam", g.scalar("NinjaFoam", 1.4)),
                  ("NinjaSwap", g.scalar("NinjaSwap", 0.0)), ("NinjaFlipU", g.scalar("NinjaFlipU", 0.0)), ("NinjaFlipV", g.scalar("NinjaFlipV", 0.0)),
                  ("FallSize", g.scalar("FallSize", 260.0)), ("FallRate", g.scalar("FallRate", 0.5)), ("FallFoam", g.scalar("FallFoam", 0.96))],
                 "water: swell, foam", outputs=[("Foam", CT.CMOT_FLOAT1), ("Rough", CT.CMOT_FLOAT1)])
    g.out(c, MP.MP_NORMAL)
    g.out(c, MP.MP_OPACITY, "Foam")
    g.out(c, MP.MP_ROUGHNESS, "Rough")
    g.out(g.colour("FoamColor", 0.62, 0.66, 0.68), MP.MP_BASE_COLOR)
    g.out(g.scalar("Specular", 0.255), MP.MP_SPECULAR)
    g.out(g.scalar("Metallic", 0.0), MP.MP_METALLIC)
    g.finish()
    # (per cm, times Density 1.3: at 25 cm the bed is as it is, at 75 cm it is tinted turquoise (a river reads as water
    # from the RTS view: at Density 1 it was the pale gravel of its bed), at 1.25 m and more it darkens, at 5 m the
    # water is its own blue)
    instance("MI_W2_Water", mat)
    for old in ("MI_W2_River", "MI_W2_Lake", "MI_W2_Ocean", "MI_W2_Sheet", "M_W2_Sheet"):          # (the first tries': one a kind of body; the foam as a sheet of its own)
        if eal.does_asset_exist(DIR + "/" + old):
            eal.delete_asset(DIR + "/" + old)
    print("M_W2_Water built: MI_W2_Water")


if not eal.does_directory_exist(DIR):
    eal.make_directory(DIR)
water()
