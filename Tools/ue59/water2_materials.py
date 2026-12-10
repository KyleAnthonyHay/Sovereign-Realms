"""The material of the second-generation maps' water, /Game/Materials/water2 (the owner, 9 Dec 2026;
Docs/UE59/WATER_GEN2.md). Run inside the editor (no game open on a second-generation map: the files are in use):

    python Tools/ue_py.py Tools/ue59/water2_materials.py

  M_W2_Water     the water, for the Water System's bodies (Tools/ue59/water2_bodies.py): Unreal's Single Layer Water.
                 Since 10 Dec 2026 (the third pass) it is shaded as FluidNinja LIVE's demo shades its coast, with the
                 product's own textures (WATER_GEN2.md, "the demo's water"):
                 THE WATER is clear: it absorbs (red first) and scatters next to nothing by the shore, so the bed and
                 the light on it show (Absorption, Scattering: per cm, times Density; ShoreAbsorb, ShoreScatter). Out
                 on open water it deepens (DeepAbsorb, DeepScatter) to a blue of its own (AbsorptionFar, ScatteringFar,
                 DeepDist .. FarDist); inland water absorbs and scatters more (InlandAbsorb, InlandScatter).
                 THE WAVES are the slope of the product's two height tiles, worked out ahead of time (T_W2_Swell,
                 T_W2_Chop: Tools/ue59/water2_waves.py; WaveSwell, SwellSize, WaveChop, ChopSize, WaveSpeed); in a river
                 the chop is carried by the current (FlowLen, FlowRun, FlowSlope). Open water heaves with the swell
                 (world position offset).
                 THE LIGHT ON THE BED is the product's animated caustics, laid where the line of sight meets the bed
                 (Caustics, CausticScale, CausticSpeed, CausticBias, CausticFarSize, CausticNear, CausticFar).
                 THE FOAM is the same material's top layer (Single Layer Water's own: base colour and opacity), so it is
                 lit by the sun and the moon as the land is, drawn with the product's sea foam (FoamSize, FoamGain,
                 FoamFloor):
                   the shoreline   wherever the water meets anything, the land, a rock, a pier's pile (the scene's
                                   depth under the pixel: Contact, cm of water), a soft band along the shore, a thin
                                   line at its very edge (EdgeFoam, EdgeLine)
                   the wave wash   fronts that run in to the shore one after another on open water and lakes, each
                                   with its foam trailing to seaward (WashPeriod, WashLen, WashReach, WashTail,
                                   WashBody, WashRagged, Wash); over a beach's flat sand a sheet they run up (WashRun)
                   a river         strings carried by the current (Streaks, StreakFloor)
                   the falls       where the surface is steep: white water running down (FallRate, FallSize, FallFoam)
                   wet sand        a film on the dry blocks beside the water (WetDark, WetRough)
                 BY THE GAME'S SHORE MAP (UVLWaterLook's texture, handed to the bodies at play: ShoreTex, ShoreRect,
                 ShoreRange, ShoreOn): how far the shore is, how open the water is (the sea, a lake, a river) and the
                 way a river runs. Without it (the editor's viewport) the water is still water far from any shore.
                 NEARBY SIMULATIONS (UVLNinja and UVLWaterGen2, through UVLWaterLook::SetSimPatch: SimTex0 / SimRect0 /
                 SimOn0 / SimKind0 and the same with 1): a FluidNinja simulation's density is foam and tilts the
                 surface (NinjaFoam, NinjaFoamFloor, NinjaSlope, NinjaMax; the boats' sea: SeaFoam, SeaSlope).
                 vl.Water2.Set <Parameter> <value | r g b> tries any of these on the running game.
  MI_W2_Water    its instance (what the levels' bodies use)
  T_W2_Swell, T_W2_Chop    the wave maps, imported from SourceArt/Water2
Nothing of /Game/Voxel, /Game/UE59, /Game/FX/water or /Game/FluidNinjaLive is changed: the falls' lace is read from
/Game/FX/water/T_Water_Lace, the foam and the caustics from the product's own textures where they are.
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
// Normal: world space. Foam: how much of the top layer (white water) covers the water here. Sc, Ab: the water's
// scattering and absorption here, per cm (the taper from the shore, the deep sea). Spec: the surface's specular. Behind: what
// is seen through the water is multiplied by this (the wet sand's darkening; the light on the bed, in colour).
Foam = 0.0;
Rough = Roughness;
Behind = float3(1.0, 1.0, 1.0);
Glow = float3(0.0, 0.0, 0.0);
float2 p = P.xy;
// ---- nearby simulations: a place whose SimKind is 1 holds a FluidNinja simulation's velocity + density target
// (UVLNinja: the water round the hero, wading troops and boats). Its density (b) is disturbed water: the surface tilts
// along its gradient (the wake's and the ripples' edges, plainly: NinjaSlope, NinjaMax) and it is foam where it is
// thick. A place of kind 0 holds Niagara Fluids' normals (UVLWaterGen2). Both in a round patch that fades at its edge
// (kind 2: the boats' sea, 48 m: as kind 1, whole to two thirds of its half side and faded over the last third; the
// waders' fades from a third, so a wader's small patch never shows its square).
float nfoam = 0.0;
float2 gs = float2(0.0, 0.0);
float2 u0 = (p - SimRect0.xy) * SimRect0.zw;
float e0 = smoothstep(0.0, 1.0, saturate((0.5 - length(u0 - 0.5)) * (SimKind0 > 1.5 ? 6.0 : 3.0))) * SimOn0;
if (e0 > 0.0 && SimKind0 > 0.5)
{
    float2 v0 = lerp(u0, float2(u0.y, u0.x), step(0.5, NinjaSwap));
    v0 = lerp(v0, 1.0 - v0, float2(step(0.5, NinjaFlipU), step(0.5, NinjaFlipV)));
    float c0 = Texture2DSampleLevel(Sim0, Sim0Sampler, v0, 0).b;
    float cx = Texture2DSampleLevel(Sim0, Sim0Sampler, v0 + float2(NinjaTexel * 1.5, 0.0), 0).b - Texture2DSampleLevel(Sim0, Sim0Sampler, v0 - float2(NinjaTexel * 1.5, 0.0), 0).b;
    float cy = Texture2DSampleLevel(Sim0, Sim0Sampler, v0 + float2(0.0, NinjaTexel * 1.5), 0).b - Texture2DSampleLevel(Sim0, Sim0Sampler, v0 - float2(0.0, NinjaTexel * 1.5), 0).b;
    // (kind 2, the boats' sea: its fluid lies thinner over a texel four times the area, and a hull's wake is to be plain
    // from the RTS view: foam from a lower floor and more of it, a steeper tilt)
    float sea0 = step(1.5, SimKind0);
    gs += clamp(float2(cx, cy) * NinjaSlope * lerp(1.0, SeaSlope, sea0), -NinjaMax, NinjaMax) * e0;
    nfoam += saturate((c0 - lerp(NinjaFoamFloor, SeaFoamFloor, sea0)) * NinjaFoam * lerp(1.0, SeaFoam, sea0)) * e0;
}
else if (e0 > 0.0)
{
    float3 n0 = Texture2DSampleLevel(Sim0, Sim0Sampler, u0, 0).xyz;
    float l0 = length(n0);
    float ok0 = step(0.85, l0) * step(l0, 1.15) * step(0.35, n0.z);
    gs += clamp(-n0.xy / max(n0.z, 0.35), -SimMax, SimMax) * (ok0 * e0 * SimSlope);
}
float2 u1 = (p - SimRect1.xy) * SimRect1.zw;
float e1 = smoothstep(0.0, 1.0, saturate((0.5 - length(u1 - 0.5)) * (SimKind1 > 1.5 ? 6.0 : 3.0))) * SimOn1;
if (e1 > 0.0 && SimKind1 > 0.5)
{
    float2 v1 = lerp(u1, float2(u1.y, u1.x), step(0.5, NinjaSwap));
    v1 = lerp(v1, 1.0 - v1, float2(step(0.5, NinjaFlipU), step(0.5, NinjaFlipV)));
    float c1 = Texture2DSampleLevel(Sim1, Sim1Sampler, v1, 0).b;
    float dx1 = Texture2DSampleLevel(Sim1, Sim1Sampler, v1 + float2(NinjaTexel * 1.5, 0.0), 0).b - Texture2DSampleLevel(Sim1, Sim1Sampler, v1 - float2(NinjaTexel * 1.5, 0.0), 0).b;
    float dy1 = Texture2DSampleLevel(Sim1, Sim1Sampler, v1 + float2(0.0, NinjaTexel * 1.5), 0).b - Texture2DSampleLevel(Sim1, Sim1Sampler, v1 - float2(0.0, NinjaTexel * 1.5), 0).b;
    float sea1 = step(1.5, SimKind1);
    gs += clamp(float2(dx1, dy1) * NinjaSlope * lerp(1.0, SeaSlope, sea1), -NinjaMax, NinjaMax) * e1;
    nfoam += saturate((c1 - lerp(NinjaFoamFloor, SeaFoamFloor, sea1)) * NinjaFoam * lerp(1.0, SeaFoam, sea1)) * e1;
}
else if (e1 > 0.0)
{
    float3 n1 = Texture2DSampleLevel(Sim1, Sim1Sampler, u1, 0).xyz;
    float l1 = length(n1);
    float ok1 = step(0.85, l1) * step(l1, 1.15) * step(0.35, n1.z);
    gs += clamp(-n1.xy / max(n1.z, 0.35), -SimMax, SimMax) * (ok1 * e1 * SimSlope);
}
if (VC.r < 0.5)
{
    // ---- WET SAND (the owner, 10 Dec 2026: "a darker wet-sand band sits above the waterline and follows the wash"): a
    // film of this material lying on the dry blocks beside the water (the mesh's quads whose vertex colour's red is 0;
    // green: how high over the water, 0 .. 1). No water in it: it darkens what is under it, gives it a wet sheen, and
    // each wave's foam runs over the lowest of it and is gone
    float up = saturate(VC.g);
    float2 fuv = p / FoamSize;
    float fla = sqrt(Texture2DSample(FoamTex, FoamTexSampler, fuv + T * float2(0.011, 0.007)).r);
    float flb = sqrt(Texture2DSample(FoamTex, FoamTexSampler, fuv * 0.61 + T * float2(-0.008, 0.012) + float2(0.37, 0.11)).r);
    // (how wet: soaked at the water's level, drying a quarter of a metre over it; and it breathes with the wash, darkest
    // as each wave has just drawn back)
    float fph = 6.2832 * (T / WashPeriod);
    float drawn = 0.5 - 0.5 * sin(fph);                         // 1 as the water is furthest out
    float wetness = saturate(1.0 - up * 0.85) * lerp(0.8, 1.0, drawn);
    Foam = saturate((fla + flb) * 0.62 * FoamGain - FoamFloor) * pow(saturate(sin(fph - 0.6)), 2.0) * saturate(1.0 - up * 3.0) * Wash * 0.5;
    Sc = float3(0.0, 0.0, 0.0);
    Ab = float3(0.0, 0.0, 0.0);
    Behind = lerp(1.0, WetDark, wetness);
    Rough = lerp(0.75, WetRough, wetness);
    Spec = Specular * lerp(0.15, 0.75, wetness);
    return float3(0.0, 0.0, 1.0);
}
if (VC.b < 0.5)
{
    // ---- THE WASH ON THE SAND (10 Dec 2026, second pass: "a thin broken white foam line at the water's edge" that
    // follows the wash in and out): the sheet of water that lies over a beach's flat sand (vertex colour blue 0; green:
    // how far inland, 0 .. 1 over WashRun). Each wave's front runs up it and draws back: behind the front a thin clear
    // sheet with a little foam, at the front a narrow broken line of foam, beyond it nothing at all.
    float inl = saturate(VC.g) * WashRun;
    float2 auv = p / FoamSize;
    float ala = sqrt(Texture2DSample(FoamTex, FoamTexSampler, auv * 1.7 + T * float2(0.013, 0.009)).r);
    float alb = sqrt(Texture2DSample(FoamTex, FoamTexSampler, auv * 1.1 + T * float2(-0.01, 0.014) + float2(0.37, 0.11)).r);
    float alace = saturate((ala + alb) * 0.62 * FoamGain - FoamFloor);
    // (the front: furthest up the sand as the wave is in, at the waterline as it is out; ragged along the shore)
    float front = WashRun * (0.08 + 0.8 * (0.5 + 0.5 * sin(6.2832 * (T / WashPeriod)))) * (0.8 + 0.4 * saturate(alb * 1.6));
    float cover = 1.0 - smoothstep(front - 10.0, front, inl);
    float fl2 = saturate(1.0 - abs(inl - (front - 12.0)) / 15.0);
    // (the hero's feet in it: the simulation's foam shows on the wash's sheet too, 10 Dec 2026: "the water reacting the whole way")
    Foam = saturate((fl2 * (0.35 + 1.2 * alace) * EdgeLine + cover * alace * 0.3) * Wash + nfoam * (0.3 + 0.7 * cover) * (0.35 + 0.9 * alace));
    Sc = float3(0.0, 0.0, 0.0);
    Ab = float3(0.0, 0.0, 0.0);
    Behind = lerp(1.0, 0.8, cover);
    Rough = lerp(0.6, 0.3, cover);
    Spec = Specular * 0.6 * cover;
    return float3(0.0, 0.0, 1.0);
}
// ---- the game's shore map: st.a how far the shore is, st.rg the way a river runs, st.b how open the water is
float2 suv = (p - Rect.xy) * Rect.zw;
float4 st = Texture2DSampleLevel(Shore, ShoreSampler, suv, 0);
float d = lerp(DefaultDist, st.a * Range, ShoreOn);
float2 flow = (st.rg * 2.0 - 1.0) * ShoreOn;
float fl = saturate(length(flow) * 1.3);
float open = lerp(0.45, st.b, ShoreOn);
float2 fdir = fl > 0.02 ? normalize(flow) : float2(1.0, 0.0);
float riv = smoothstep(0.02, 0.12, fl);                                 // a river: 1; the sea and a lake: 0
float still = (1.0 - riv) * saturate((open - 0.25) * 6.0);
float3 Ns = normalize(N);
// ---- how much water lies under this pixel: along the view, and (nearly) straight down
float wd = max(SceneZ - PixelZ, 0.0);
float wdv = wd * max(abs(Cam.z), 0.25);
float soft = smoothstep(0.0, EdgeSoft, wdv);            // 0 at the very edge of the water: no hard line there
// ---- THE WATER'S OWN COLOUR (10 Dec 2026, the third pass: "it still doesn't look like the demo"): FluidNinja LIVE's
// coast material is clear water. It absorbs (red first: sand turns turquoise, then green, as the water deepens) and
// scatters next to nothing, so the bed and the light on it are seen through it; ours scattered four times as much and
// read as blue milk over the steps of the bed. The coefficients are the demo's now (Absorption, Scattering), by the
// shore and in a river; out on open water both rise (DeepAbsorb, DeepScatter), so the sea is a body of blue from the
// RTS view and its deep bed is not looked at. By the shore they taper further (ShoreScatter, ShoreAbsorb): the water
// is nearly clear at the waterline whatever its bed
float td = smoothstep(0.0, TaperDist, d);
float deep = smoothstep(TaperDist, DeepDist, d) * saturate((open - 0.25) * 4.0);
// (inland water, a river and a lake: three quarters of a metre of the coast's clear water over pale cobbles is the pale
// cobbles, and a river must read as water from the RTS camera: it absorbs and scatters more, InlandAbsorb, InlandScatter)
float inland = 1.0 - saturate((open - 0.5) * 4.0);
// (and far out the open sea is a body of BLUE: from DeepDist to FarDist its scattering and absorption go over to the
// deep water's own, ScatterFar and AbsorbFar: turquoise by the land, blue beyond, as the demo's sea is from its beach)
float farsea = smoothstep(DeepDist, FarDist, d) * saturate((open - 0.25) * 4.0);
Sc = lerp(ScatterColor * (Density * lerp(ShoreScatter, 1.0, td) * (1.0 + DeepScatter * deep) * (1.0 + InlandScatter * inland)), ScatterFar * Density, farsea);
Ab = lerp(AbsorbColor * (Density * lerp(ShoreAbsorb, 1.0, td) * (1.0 + DeepAbsorb * deep) * (1.0 + InlandAbsorb * inland)), AbsorbFar * Density, farsea);
// ---- THE WAVES: the demo's surface is not a sum of sines. Its slope comes from two height tiles of the product's
// (wind-combed ripples as a long swell, a net of creases as short crossing wavelets), here read as slopes worked out
// ahead of time (T_W2_Swell, T_W2_Chop: Tools/ue59/water2_waves.py), one sample a layer. Still water: two layers of
// the chop drifting across each other and the swell under them, more of it the more open the water is. A RIVER RUNS:
// the same chop carried down the current, in two phases half a cycle apart that fade into each other (the pattern is
// only MOVED along the current, so no place's waves depend on the exact value of the map's 8-bit direction of flow)
float drift = T * WaveSpeed;
float ph0 = frac(T * FlowRun), ph1 = frac(T * FlowRun + 0.5);
float tri = 1.0 - abs(1.0 - 2.0 * ph0);                 // how much of phase 0 shows: none at its jump, all of it half way
float wA = lerp(0.62, tri, riv), wB = lerp(0.62, 1.0 - tri, riv);
float2 cadv = fdir * (FlowLen / ChopSize * riv);
float3 cA = Texture2DSample(Chop, ChopSampler, p / ChopSize + drift * float2(0.011, 0.043) - cadv * (ph0 - 0.5)).rgb;
float3 cB = Texture2DSample(Chop, ChopSampler, p / (ChopSize * 1.31) + float2(0.37, 0.61) + drift * float2(-0.037, 0.016) - cadv * (ph1 - 0.5)).rgb;
float3 sw = Texture2DSample(Swell, SwellSampler, p / SwellSize + drift * float2(-0.012, 0.009)).rgb;
float2 g = ((cA.rg * 2.0 - 1.0) * wA + (cB.rg * 2.0 - 1.0) * wB) * (WaveChop * lerp(0.6, 1.0, open) * (1.0 + FlowSlope * 8.0 * fl))
         + (sw.rg * 2.0 - 1.0) * (WaveSwell * open * (1.0 - riv));
// (the body's colour follows the waves: a crest scatters more light than a trough, so the sea is not one flat colour
// from the RTS camera, whose angle shows little of the reflection's play: WaveTint)
Sc *= max(0.4, 1.0 + WaveTint * ((sw.b - 0.5) * open * (1.0 - riv) + ((cA.b * wA + cB.b * wB) / (wA + wB) - 0.4) * 0.6));
g += gs;
// ---- FOAM'S OWN LOOK: the product's sea foam (T_foam2: torn strings and patches, a photograph's), two layers drifting
// across each other so the strings form and part; in a river carried by the current as the waves are. (Read as the
// eye sees it, a square root: the texture is sRGB and its strings are a few per cent in linear light)
float2 fadv = fdir * (FlowLen / FoamSize * riv);
float fa = sqrt(Texture2DSample(FoamTex, FoamTexSampler, p / FoamSize + T * float2(0.011, 0.007) - fadv * (ph0 - 0.5)).r);
float fb = sqrt(Texture2DSample(FoamTex, FoamTexSampler, p / (FoamSize * 1.64) + float2(0.37, 0.11) + T * float2(-0.008, 0.012) - fadv * (ph1 - 0.5)).r);
float lace = saturate((fa * wA + fb * wB) * FoamGain - FoamFloor);
// ---- where the water meets the land, a rock, a pile: the water under this pixel is thin
float contact = 1.0 - saturate(wd / Contact);
float edge = contact * contact * (0.3 + 1.0 * lace);
// ---- along the shore a soft band
float band = (1.0 - smoothstep(0.0, FoamWidth, d)) * lace * 0.8;
// ---- THE WASH (still water: the sea, a lake): waves come in to the shore one after another. The surface itself rises
// and falls with them near the shore (the material's world position offset, the same period), so the water runs up the
// sand and back. Each wave is a front with its foam trailing behind it to seaward, as the demo's breakers are (it was
// a thin even line): sharp towards the shore, a tail of torn foam behind, ragged along the shore by the swell
float wph = T / WashPeriod + d / WashLen + (sw.b - 0.5) * WashRagged;
float wf = frac(wph);
float front = pow(1.0 - wf, WashTail) * smoothstep(0.0, 0.05, wf);
float wash = front * (1.0 - smoothstep(WashReach * 0.35, WashReach, d)) * still * (WashBody + 1.25 * lace) * Wash;
float thin = (1.0 - smoothstep(WashThin * 0.25, WashThin, wdv)) * still * lace * 0.6 * Wash;
// ... and at its very edge, where the water is a finger deep, a thin broken line of white: on every shore, still or running
float edgeln = (1.0 - smoothstep(EdgeFoam * 0.25, EdgeFoam, wdv)) * saturate(0.12 + 1.3 * lace) * EdgeLine * lerp(0.55, 1.0, still);
// ---- THE LIGHT ON THE BED: the demo's caustics, its own animated net (a volume texture whose depth is time, drawn in
// the colours a prism gives), laid on the bed itself: where this pixel's line of sight meets the ground under the
// water. Moved a little by the waves over it; read a mip coarser than the screen asks (CausticBias: broad soft bands
// as the demo's are; its lines are a pixel wide on our blocks' coarse texels otherwise). Near the eye the net is the
// demo's size; further off a broader one takes over (CausticFarSize: the RTS camera sees a net too, not a shimmer of
// single pixels). None in a film of water, fading in deep water and with the sun's height. What is seen through the
// water is multiplied by it
float ray = wd / max(dot(-Cam, ResolvedView.ViewForward), 0.2);
float3 bed = P - Cam * ray;
float2 cuv = bed.xy * CausticScale + g * CausticWarp + T * float2(-0.015, 0.006);
float3 ca = Texture3DSampleBias(Caust, CaustSampler, float3(cuv, T * CausticSpeed), CausticBias).rgb;
float3 cb = Texture3DSampleBias(Caust, CaustSampler, float3(cuv * CausticFarSize + float2(0.31, 0.57), T * CausticSpeed * 0.7 + 0.37), CausticBias).rgb;
float cfar = smoothstep(CausticNear * 0.3, CausticNear, PixelZ);
float cfade = smoothstep(CausticMin, CausticMin * 4.0, wdv) * (1.0 - smoothstep(CausticDepth * 0.4, CausticDepth, wdv))
            * (1.0 - smoothstep(CausticFar * 0.5, CausticFar, PixelZ)) * saturate(ResolvedView.AtmosphereLightDirection[0].z * 3.0);
Behind = float3(1.0, 1.0, 1.0) + lerp(ca, cb, cfar) * (Caustics * cfade);
// ---- a river: strings of foam carried by the current (the same two phases)
float streak = saturate(((fa * tri + fb * (1.0 - tri)) - StreakFloor) * 4.0) * fl * Streaks * (1.0 - smoothstep(3500.0, 9000.0, PixelZ));
// ---- WHITE WATER where the surface is steep: a rapid, a cascade, a fall's sheet (the mesh is one continuous surface;
// its own slope says where). The lace drawn long down the slope, two layers at two speeds, running down it
float steep = smoothstep(SlopeLo, SlopeHi, 1.0 - Ns.z);
float white = 0.0;
if (steep > 0.0)
{
    float2 down = fl > 0.02 ? fdir : normalize(Ns.xy + float2(1e-4, 0.0));
    float2 across = float2(-down.y, down.x);
    float u = dot(p, across) / FallSize;
    float v = (dot(p, down) - P.z * 1.6) / (FallSize * 3.5);
    // (three layers of the lace drawn long down the fall. The two broad ones are read at fixed fine mips: the lace is
    // stretched thirty times longer than wide, so the mip the screen asks for was one even grey from any distance, a
    // curtain; broad enough across (5 m and 2.3 m a repeat) that a thread of them is still pixels wide from the RTS view)
    float la = Texture2DSampleLevel(Lace, LaceSampler, float2(u * 0.35, v * 0.2 - T * FallRate), 0.5).r;
    float lb = Texture2DSampleLevel(Lace, LaceSampler, float2(u * 0.83 + 0.3, v * 0.29 - T * FallRate * 1.4), 1.0).r;
    float lc = Texture2DSampleBias(Lace, LaceSampler, float2(u * 2.6 + 0.7, v * 0.5 - T * FallRate * 2.1), -1.5).r;
    // (long streaks of white with thinner, bluer water between them, a finer quick layer over them: plainly running. A
    // fall's sheet keeps a body of white between its streaks; a rapid's gentle slope does not, or the river is milk)
    float streaks = smoothstep(0.1, 0.5, la * 0.62 + lb * 0.42 + lc * 0.2);
    float body = lerp(0.12, FallBase, smoothstep(0.35, 0.75, 1.0 - Ns.z));
    white = lerp(body, 1.0, streaks) * FallFoam * steep;
    g += down * (0.7 * steep * (la - 0.5)) + across * (0.6 * steep * (lb - 0.5) + 0.3 * steep * (lc - 0.5));
}
Foam = saturate(edge + band + wash + thin + edgeln + streak + white + nfoam * (0.3 + 0.9 * lace)) * TopFoam;
// ---- A FALL IN SHADOW (the map refresh, 10 Dec 2026). The foam is lit as the land is, so where a cliff's shadow lay
// across a fall its white went nearly black, and the sheet read as a jagged hole in itself (Lanternwick Falls at noon:
// the alcove's east wall on the great waterfall). Falling water is a cloud of drops that scatters the sky's and the
// sun's light through itself: a fall's white carries a share of the sun's own light as its own (FallGlow of what the
// sun would give it; by the sun's illuminance, so it follows the day's colour and is gone at night).
Glow = white * TopFoam * FallGlow * ResolvedView.AtmosphereLightIlluminanceOnGroundPostTransmittance[0].rgb * (1.0 / 3.14159);
float nearEye = smoothstep(120.0, 420.0, PixelZ);
Foam *= lerp(NearFoam, 1.0, nearEye);
Rough = lerp(Roughness, 0.6, Foam) + (1.0 - soft) * 0.2 + (1.0 - nearEye) * 0.08;
Spec = Specular * lerp(0.08, 1.0, soft) * lerp(NearSpec, 1.0, nearEye);
g *= lerp(0.2, 1.0, soft);
return normalize(Ns + float3(-g.x, -g.y, 0.0) * max(Ns.z, 0.3));
"""

# the surface moves (world position offset): near a still shore it rises and falls with the waves that come in (the
# same period as the foam fronts above), and open water heaves with the swell (the very tile the pixels' slope is read
# from: the same place, the same drift, a height that goes with that slope). A river's does neither
WASH = """
float2 suv = (P.xy - Rect.xy) * Rect.zw;
float4 st = Texture2DSampleLevel(Shore, ShoreSampler, suv, 0);
float d = st.a * Range;
float2 flow = st.rg * 2.0 - 1.0;
float fl = saturate(length(flow) * 1.3);
float riv = smoothstep(0.02, 0.12, fl);
float still = (1.0 - riv) * saturate((st.b - 0.25) * 6.0) * ShoreOn;
float env = (1.0 - smoothstep(WashBand * 0.4, WashBand, d)) * still;
float sw = Texture2DSampleLevel(Swell, SwellSampler, P.xy / SwellSize + T * WaveSpeed * float2(-0.012, 0.009), 0).b;
float heave = (sw - 0.5) * (WaveSwell * SwellSize / SwellRange) * st.b * (1.0 - riv) * ShoreOn * smoothstep(0.0, 150.0, d);
return float3(0.0, 0.0, ((WashAmp * sin(6.2832 * (T / WashPeriod + d / WashLen)) - 1.5) * env + heave) * step(0.5, VCr.r) * step(0.5, VCr.b));
"""

SWELL_RANGE = 34.53         # Tools/ue59/water2_waves.py: T_W2_Swell's slope of 1 is this much of the tile's height a tile


def texture(name, linear):
    """/Game/Materials/water2/<name> from SourceArt/Water2/<name>.png (the wave maps: Tools/ue59/water2_waves.py):
    not compressed (a block-compressed slope shows its blocks in a sharp reflection), wrapped."""
    src = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()) + "SourceArt/Water2/" + name + ".png"
    task = unreal.AssetImportTask()
    task.filename = src
    task.destination_path = DIR
    task.destination_name = name
    task.automated = True
    task.replace_existing = True
    task.save = False
    tools.import_asset_tasks([task])
    tex = eal.load_asset(DIR + "/" + name)
    if not tex:
        raise RuntimeError("no texture from " + src)
    tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_VECTOR_DISPLACEMENTMAP)
    tex.set_editor_property("srgb", not linear)
    tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_WORLD)
    tex.set_editor_property("address_x", unreal.TextureAddress.TA_WRAP)
    tex.set_editor_property("address_y", unreal.TextureAddress.TA_WRAP)
    eal.save_loaded_asset(tex, False)
    return tex


def water():
    swell_tex, chop_tex = texture("T_W2_Swell", True), texture("T_W2_Chop", True)
    mat = get_material("M_W2_Water")
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_SINGLE_LAYER_WATER)
    mat.set_editor_property("tangent_space_normal", False)
    mat.set_editor_property("two_sided", False)
    mat.set_editor_property("used_with_static_lighting", False)
    mat.set_editor_property("used_with_water", True)
    g = G(mat)
    ST = unreal.MaterialSamplerType

    def tex(param, asset, sampler):
        return g.node(unreal.MaterialExpressionTextureObjectParameter, parameter_name=param, texture=asset, sampler_type=sampler)
    # (the Single Layer Water output first: without it every link compiles a broken material)
    slw = g.node(unreal.MaterialExpressionSingleLayerWaterMaterialOutput)
    shore = g.node(unreal.MaterialExpressionTextureObjectParameter, parameter_name="ShoreTex", texture=unreal.load_asset("/Engine/EngineResources/WhiteSquareTexture"))
    lace = g.node(unreal.MaterialExpressionTextureObjectParameter, parameter_name="Lace", texture=eal.load_asset("/Game/FX/water/T_Water_Lace"))
    # (FluidNinja LIVE's own: its sea foam and its animated caustics, read where they are; its wave tiles as our slopes)
    foam = tex("FoamTex", eal.load_asset("/Game/FluidNinjaLive/Textures/T_foam2"), ST.SAMPLERTYPE_COLOR)
    caust = tex("CausticTex", eal.load_asset("/Game/FluidNinjaLive/Textures/Volumetric/T_Caustics_Animated_02_VolumeTexture"), ST.SAMPLERTYPE_LINEAR_COLOR)
    swell, chop = tex("SwellTex", swell_tex, ST.SAMPLERTYPE_LINEAR_COLOR), tex("ChopTex", chop_tex, ST.SAMPLERTYPE_LINEAR_COLOR)
    rect = g.node(unreal.MaterialExpressionVectorParameter, parameter_name="ShoreRect", default_value=unreal.LinearColor(0, 0, 0, 0))
    srange, son, time = g.scalar("ShoreRange", 4000.0), g.scalar("ShoreOn", 0.0), g.node(unreal.MaterialExpressionTime)
    wperiod, wlen = g.scalar("WashPeriod", 5.5), g.scalar("WashLen", 520.0)
    wswell, swsize, wspeed = g.scalar("WaveSwell", 0.12), g.scalar("SwellSize", 5200.0), g.scalar("WaveSpeed", 1.0)
    vc = g.node(unreal.MaterialExpressionVertexColor)
    # (per cm, times Density. The demo's coast material (MI_Water_DENSE_Coast_shiny_cyan_wavetile_v2): absorption 0.0048 of
    # (1, 0.168, 0.234), scattering 0.0005. Ours by the shore: its absorption; a scattering as small, a little to the blue)
    dens = g.scalar("Density", 1.0)
    scatter, absorb = g.colour("Scattering", 0.0003, 0.0011, 0.0012), g.colour("Absorption", 0.0048, 0.00081, 0.00112)
    c = g.custom(WATER, CT.CMOT_FLOAT3,
                 [("P", g.node(unreal.MaterialExpressionWorldPosition)), ("N", g.node(unreal.MaterialExpressionVertexNormalWS)), ("T", time),
                  ("Cam", g.node(unreal.MaterialExpressionCameraVectorWS)), ("VC", vc),
                  ("WetDark", g.scalar("WetDark", 0.4)), ("WetRough", g.scalar("WetRough", 0.3)),
                  ("Shore", shore), ("Lace", lace), ("FoamTex", foam), ("Caust", caust), ("Swell", swell), ("Chop", chop),
                  ("Rect", rect, "RGBA"), ("Range", srange), ("ShoreOn", son), ("DefaultDist", g.scalar("DefaultDist", 4000.0)),
                  ("SceneZ", g.node(unreal.MaterialExpressionSceneDepthWithoutWater)), ("PixelZ", g.node(unreal.MaterialExpressionPixelDepth)),
                  ("Roughness", g.scalar("Roughness", 0.045)), ("Specular", g.scalar("Specular", 0.3)),
                  ("WaveSwell", wswell), ("SwellSize", swsize), ("WaveSpeed", wspeed), ("WaveChop", g.scalar("WaveChop", 0.22)), ("ChopSize", g.scalar("ChopSize", 900.0)),
                  ("FlowSlope", g.scalar("FlowSlope", 0.05)), ("FlowLen", g.scalar("FlowLen", 420.0)), ("FlowRun", g.scalar("FlowRun", 0.33)),
                  ("TaperDist", g.scalar("TaperDist", 700.0)), ("ShoreScatter", g.scalar("ShoreScatter", 0.35)), ("ShoreAbsorb", g.scalar("ShoreAbsorb", 0.6)),
                  ("DeepDist", g.scalar("DeepDist", 1800.0)), ("FarDist", g.scalar("FarDist", 4000.0)), ("WaveTint", g.scalar("WaveTint", 0.6)),
                  ("ScatterColor", scatter), ("AbsorbColor", absorb), ("ScatterFar", g.colour("ScatteringFar", 0.0004, 0.0020, 0.0034)), ("AbsorbFar", g.colour("AbsorptionFar", 0.016, 0.0065, 0.0040)), ("Density", dens), ("DeepAbsorb", g.scalar("DeepAbsorb", 1.8)), ("DeepScatter", g.scalar("DeepScatter", 2.2)), ("InlandAbsorb", g.scalar("InlandAbsorb", 2.0)), ("InlandScatter", g.scalar("InlandScatter", 1.0)), ("EdgeSoft", g.scalar("EdgeSoft", 22.0)),
                  ("Caustics", g.scalar("Caustics", 4.5)), ("CausticScale", g.scalar("CausticScale", 0.0018)), ("CausticSpeed", g.scalar("CausticSpeed", 0.3)), ("CausticWarp", g.scalar("CausticWarp", 0.35)),
                  ("CausticBias", g.scalar("CausticBias", 1.0)), ("CausticFarSize", g.scalar("CausticFarSize", 0.31)),
                  ("CausticMin", g.scalar("CausticMin", 3.0)), ("CausticDepth", g.scalar("CausticDepth", 420.0)), ("CausticNear", g.scalar("CausticNear", 3000.0)), ("CausticFar", g.scalar("CausticFar", 30000.0)),
                  ("Contact", g.scalar("Contact", 34.0)), ("FoamSize", g.scalar("FoamSize", 900.0)), ("FoamGain", g.scalar("FoamGain", 3.3)), ("FoamFloor", g.scalar("FoamFloor", 0.55)), ("FoamWidth", g.scalar("FoamWidth", 110.0)),
                  ("WashPeriod", wperiod), ("WashLen", wlen), ("WashReach", g.scalar("WashReach", 620.0)), ("Wash", g.scalar("Wash", 0.9)), ("WashThin", g.scalar("WashThin", 7.0)),
                  ("WashTail", g.scalar("WashTail", 3.0)), ("WashBody", g.scalar("WashBody", 0.45)), ("WashRagged", g.scalar("WashRagged", 0.5)),
                  ("EdgeFoam", g.scalar("EdgeFoam", 3.2)), ("EdgeLine", g.scalar("EdgeLine", 0.9)), ("WashRun", g.scalar("WashRun", 200.0)),
                  ("StreakFloor", g.scalar("StreakFloor", 0.2)), ("Streaks", g.scalar("Streaks", 0.38)), ("TopFoam", g.scalar("TopFoam", 0.9)),
                  ("Sim0", g.node(unreal.MaterialExpressionTextureObjectParameter, parameter_name="SimTex0", texture=unreal.load_asset("/Engine/EngineResources/Black"))),
                  ("Sim1", g.node(unreal.MaterialExpressionTextureObjectParameter, parameter_name="SimTex1", texture=unreal.load_asset("/Engine/EngineResources/Black"))),
                  ("SimRect0", g.colour("SimRect0", 0, 0, 0, 0), "RGBA"), ("SimRect1", g.colour("SimRect1", 0, 0, 0, 0), "RGBA"),
                  ("SimOn0", g.scalar("SimOn0", 0.0)), ("SimOn1", g.scalar("SimOn1", 0.0)), ("SimSlope", g.scalar("SimSlope", 0.4)), ("SimMax", g.scalar("SimMax", 0.16)),
                  ("SimKind0", g.scalar("SimKind0", 0.0)), ("SimKind1", g.scalar("SimKind1", 0.0)), ("NinjaTexel", g.scalar("NinjaTexel", 1.0 / 512.0)),
                  ("NinjaSlope", g.scalar("NinjaSlope", 3.0)), ("NinjaMax", g.scalar("NinjaMax", 0.34)), ("NinjaFoam", g.scalar("NinjaFoam", 2.5)), ("NinjaFoamFloor", g.scalar("NinjaFoamFloor", 0.06)),
                  ("SeaFoam", g.scalar("SeaFoam", 1.1)), ("SeaFoamFloor", g.scalar("SeaFoamFloor", 0.05)), ("SeaSlope", g.scalar("SeaSlope", 1.25)),
                  ("NinjaSwap", g.scalar("NinjaSwap", 0.0)), ("NinjaFlipU", g.scalar("NinjaFlipU", 0.0)), ("NinjaFlipV", g.scalar("NinjaFlipV", 0.0)),
                  ("NearFoam", g.scalar("NearFoam", 0.45)), ("NearSpec", g.scalar("NearSpec", 0.55)), ("SlopeLo", g.scalar("SlopeLo", 0.035)), ("SlopeHi", g.scalar("SlopeHi", 0.3)),
                  ("FallSize", g.scalar("FallSize", 190.0)), ("FallRate", g.scalar("FallRate", 0.85)), ("FallBase", g.scalar("FallBase", 0.6)), ("FallFoam", g.scalar("FallFoam", 0.96)),
                  ("FallGlow", g.scalar("FallGlow", 0.22))],
                 "water: colour, waves, flow, wash, foam, the light on the bed",
                 outputs=[("Foam", CT.CMOT_FLOAT1), ("Rough", CT.CMOT_FLOAT1), ("Sc", CT.CMOT_FLOAT3), ("Ab", CT.CMOT_FLOAT3), ("Spec", CT.CMOT_FLOAT1), ("Behind", CT.CMOT_FLOAT3), ("Glow", CT.CMOT_FLOAT3)])
    g.link(c, slw, "ScatteringCoefficients", "Sc")
    g.link(c, slw, "AbsorptionCoefficients", "Ab")
    g.link(g.scalar("PhaseG", 0.0), slw, "PhaseG")
    bm = g.node(unreal.MaterialExpressionMultiply)
    g.link(g.scalar("BehindScale", 1.05), bm, "A")
    g.link(c, bm, "B", "Behind")
    g.link(bm, slw, "ColorScaleBehindWater")
    g.out(c, MP.MP_NORMAL)
    g.out(c, MP.MP_OPACITY, "Foam")
    g.out(c, MP.MP_ROUGHNESS, "Rough")
    g.out(c, MP.MP_SPECULAR, "Spec")
    foam_colour = g.colour("FoamColor", 0.62, 0.66, 0.68)
    g.out(foam_colour, MP.MP_BASE_COLOR)
    glow = g.node(unreal.MaterialExpressionMultiply)                # (a fall's white in shadow: FallGlow, above)
    g.link(foam_colour, glow, "A")
    g.link(c, glow, "B", "Glow")
    g.out(glow, MP.MP_EMISSIVE_COLOR)
    g.out(g.scalar("Metallic", 0.0), MP.MP_METALLIC)
    # the surface moves: the wash near a still shore, the swell on open water (world position offset)
    wp = g.node(unreal.MaterialExpressionWorldPosition)
    wp.set_editor_property("world_position_shader_offset", unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS)
    wpo = g.custom(WASH, CT.CMOT_FLOAT3, [("P", wp), ("T", time), ("Shore", shore), ("Swell", swell), ("Rect", rect, "RGBA"), ("Range", srange), ("ShoreOn", son),
                                          ("WashPeriod", wperiod), ("WashLen", wlen), ("WashAmp", g.scalar("WashAmp", 5.0)), ("WashBand", g.scalar("WashBand", 900.0)),
                                          ("WaveSwell", wswell), ("SwellSize", swsize), ("WaveSpeed", wspeed), ("SwellRange", g.node(unreal.MaterialExpressionConstant, r=SWELL_RANGE)), ("VCr", vc)],
                   "the wash, the swell")
    g.out(wpo, MP.MP_WORLD_POSITION_OFFSET)
    g.finish()
    instance("MI_W2_Water", mat)
    for old in ("MI_W2_River", "MI_W2_Lake", "MI_W2_Ocean", "MI_W2_Sheet", "M_W2_Sheet"):          # (the first tries': one a kind of body; the foam as a sheet of its own)
        if eal.does_asset_exist(DIR + "/" + old):
            eal.delete_asset(DIR + "/" + old)
    print("M_W2_Water built: MI_W2_Water")


if not eal.does_directory_exist(DIR):
    eal.make_directory(DIR)
water()
