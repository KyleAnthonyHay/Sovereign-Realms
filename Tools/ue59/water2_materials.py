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
// Normal: world space. Foam: how much of the top layer (white water) covers the water here. Sc, Ab: what the water's
// scattering and absorption are multiplied by here (the taper from the shore). Spec: the surface's specular.
Foam = 0.0;
Rough = Roughness;
Behind = 1.0;
if (VC.r < 0.5)
{
    // ---- WET SAND (the owner, 10 Dec 2026: "a darker wet-sand band sits above the waterline and follows the wash"): a
    // film of this material lying on the dry blocks beside the water (the mesh's quads whose vertex colour's red is 0;
    // green: how high over the water, 0 .. 1). No water in it: it darkens what is under it, gives it a wet sheen, and
    // each wave's lace runs over the lowest of it and is gone
    float up = saturate(VC.g);
    float2 fuv = P.xy / LaceSize;
    float fla = Texture2DSample(Lace, LaceSampler, fuv + T * float2(0.011, 0.007)).r;
    float flb = Texture2DSample(Lace, LaceSampler, fuv * 0.61 + T * float2(-0.008, 0.012) + float2(0.37, 0.11)).r;
    // (how wet: soaked at the water's level, drying a quarter of a metre over it; and it breathes with the wash, darkest
    // as each wave has just drawn back)
    float fph = 6.2832 * (T / WashPeriod);
    float drawn = 0.5 - 0.5 * sin(fph);                         // 1 as the water is furthest out
    float wetness = saturate(1.0 - up * 0.85) * lerp(0.8, 1.0, drawn);
    Foam = saturate(fla * 1.2 + flb * 0.9 - 0.62) * pow(saturate(sin(fph - 0.6)), 2.0) * saturate(1.0 - up * 3.0) * Wash * 0.5;
    Sc = 0.0;
    Ab = 0.0;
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
    // sheet with a little lace, at the front a narrow broken line of foam, beyond it nothing at all.
    float inl = saturate(VC.g) * WashRun;
    float2 auv = P.xy / LaceSize;
    float ala = Texture2DSample(Lace, LaceSampler, auv * 1.7 + T * float2(0.013, 0.009)).r;
    float alb = Texture2DSample(Lace, LaceSampler, auv * 1.1 + T * float2(-0.01, 0.014) + float2(0.37, 0.11)).r;
    float alace = saturate(ala * 1.2 + alb * 0.9 - 0.5);
    // (the front: furthest up the sand as the wave is in, at the waterline as it is out; ragged along the shore)
    float front = WashRun * (0.08 + 0.8 * (0.5 + 0.5 * sin(6.2832 * (T / WashPeriod)))) * (0.8 + 0.4 * alb);
    float cover = 1.0 - smoothstep(front - 10.0, front, inl);
    float fl2 = saturate(1.0 - abs(inl - (front - 12.0)) / 15.0);
    Foam = saturate(fl2 * (0.35 + 1.2 * alace) * EdgeLine + cover * alace * 0.3) * Wash;
    Sc = 0.0;
    Ab = 0.0;
    Behind = lerp(1.0, 0.8, cover);
    Rough = lerp(0.6, 0.3, cover);
    Spec = Specular * 0.6 * cover;
    return float3(0.0, 0.0, 1.0);
}
// ---- the game's shore map: st.a how far the shore is, st.rg the way a river runs, st.b how open the water is
float2 suv = (P.xy - Rect.xy) * Rect.zw;
float4 st = Texture2DSampleLevel(Shore, ShoreSampler, suv, 0);
float d = lerp(DefaultDist, st.a * Range, ShoreOn);
float2 flow = (st.rg * 2.0 - 1.0) * ShoreOn;
float fl = saturate(length(flow) * 1.3);
float open = lerp(0.45, st.b, ShoreOn);
float2 fdir = fl > 0.02 ? normalize(flow) : float2(1.0, 0.0);
float still = (1.0 - smoothstep(0.02, 0.12, fl)) * saturate((open - 0.25) * 6.0);      // the sea and a lake: 1; a river: 0
float3 Ns = normalize(N);
float2 p = P.xy;
// ---- how much water lies under this pixel: along the view, and (nearly) straight down
float wd = max(SceneZ - PixelZ, 0.0);
float wdv = wd * max(abs(Cam.z), 0.25);
float soft = smoothstep(0.0, EdgeSoft, wdv);            // 0 at the very edge of the water: no hard line there
// ---- THE TAPER (the owner, 10 Dec 2026: "at the waterline the water is nearly clear. It deepens through shallow
// turquoise to deep blue with distance and depth"): by the shore the water scatters and absorbs little, whatever its
// bed; further out it is the water it was; far out on open water it absorbs more still
float td = smoothstep(0.0, TaperDist, d);
Sc = lerp(ShoreScatter, 1.0, td);
Ab = lerp(ShoreAbsorb, 1.0, td) * (1.0 + DeepAbsorb * smoothstep(TaperDist, DeepDist, d) * saturate((open - 0.25) * 4.0));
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
g *= 1.0 + FlowSlope * 8.0 * fl;
// ---- A RIVER RUNS (the owner, 10 Dec 2026: "wavy and flowing like the creek or river setups in the FluidNinja demo"):
// short ripples carried down the current. The pattern is laid in the world's own directions and only MOVED along the
// current, in two phases half a cycle apart that fade into each other, so no place's ripples depend on the exact
// value of the map's direction of flow (laid along it, every step of that 8-bit direction was a crease)
if (fl > 0.02)
{
    static const float2 rd[5] = { float2(0.81, 0.59), float2(-0.31, 0.95), float2(0.98, -0.19), float2(-0.73, -0.68), float2(0.37, -0.93) };
    static const float rl[5] = { 1.0, 0.71, 0.47, 0.33, 0.21 };
    float ph0 = frac(T * FlowRun), ph1 = frac(T * FlowRun + 0.5);
    float2 gr = float2(0.0, 0.0);
    for (int h = 0; h < 2; ++h)
    {
        float ph = h == 0 ? ph0 : ph1;
        float wgt = 1.0 - abs(1.0 - 2.0 * ph);
        float2 q2 = p - fdir * ((ph - 0.5) * FlowLen) + (float)h * float2(173.0, 91.0);
        for (int j = 0; j < 5; ++j)
        {
            float k2 = 6.2832 / (RippleLen * rl[j]);
            gr += rd[j] * (wgt * cos(dot(rd[j], q2) * k2 + (float)j * 2.3 + T * (0.7 + 0.35 * (float)j)));
        }
    }
    g += gr * (FlowRipple * fl);
}
// ---- nearby simulations: a place whose SimKind is 1 holds a FluidNinja simulation's velocity + density target
// (UVLNinja: the water round the hero, wading troops and boats). Its density (b) is disturbed water: the surface tilts
// along its gradient (the wake's and the ripples' edges, plainly: NinjaSlope, NinjaMax) and it is foam where it is
// thick. A place of kind 0 holds Niagara Fluids' normals (UVLWaterGen2). Both in a round patch that fades at its edge
// (kind 2: the boats' sea, 48 m: as kind 1, whole to two thirds of its half side and faded over the last third; the
// waders' fades from a third, so a wader's small patch never shows its square).
float nfoam = 0.0;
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
    g += clamp(float2(cx, cy) * NinjaSlope * lerp(1.0, SeaSlope, sea0), -NinjaMax, NinjaMax) * e0;
    nfoam += saturate((c0 - lerp(NinjaFoamFloor, SeaFoamFloor, sea0)) * NinjaFoam * lerp(1.0, SeaFoam, sea0)) * e0;
}
else if (e0 > 0.0)
{
    float3 n0 = Texture2DSampleLevel(Sim0, Sim0Sampler, u0, 0).xyz;
    float l0 = length(n0);
    float ok0 = step(0.85, l0) * step(l0, 1.15) * step(0.35, n0.z);
    g += clamp(-n0.xy / max(n0.z, 0.35), -SimMax, SimMax) * (ok0 * e0 * SimSlope);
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
    g += clamp(float2(dx1, dy1) * NinjaSlope * lerp(1.0, SeaSlope, sea1), -NinjaMax, NinjaMax) * e1;
    nfoam += saturate((c1 - lerp(NinjaFoamFloor, SeaFoamFloor, sea1)) * NinjaFoam * lerp(1.0, SeaFoam, sea1)) * e1;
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
float contact = 1.0 - saturate(wd / Contact);
float edge = contact * contact * (0.3 + 1.0 * lace);
// ---- along the shore a soft band
float band = (1.0 - smoothstep(0.0, FoamWidth, d)) * lace * 0.8;
// ---- THE WASH (still water: the sea, a lake): waves come in to the shore one after another. The surface itself rises
// and falls with them near the shore (the material's world position offset, the same phase), so the water runs up the
// sand and back; each wave's front is a line of foam, and the thin sheet it leaves on the sand is lace
float wph = T / WashPeriod + d / WashLen;
float crest = pow(saturate(sin(6.2832 * wph)), 3.0);
float wash = crest * (1.0 - smoothstep(WashReach * 0.35, WashReach, d)) * still * (0.08 + 1.25 * lace) * Wash;
float thin = (1.0 - smoothstep(WashThin * 0.25, WashThin, wdv)) * still * lace * 0.6 * Wash;
// ... and at its very edge, where the water is a finger deep, a thin broken line of white: on every shore, still or running
float edgeln = (1.0 - smoothstep(EdgeFoam * 0.25, EdgeFoam, wdv)) * saturate(0.12 + 1.3 * lace) * EdgeLine * lerp(0.55, 1.0, still);
// ---- THE LIGHT ON THE BED under shallow water (the owner: "soften the look of the stepped bed under shallow water with
// refraction and caustics"): what is seen through the water is brightened in a drifting net of light, strongest in
// the shallows and gone by CausticDepth
float cs = saturate(la * lb * 3.4 - 0.1);
Behind = 1.0 + Caustics * cs * smoothstep(2.0, 12.0, wdv) * (1.0 - smoothstep(CausticDepth * 0.35, CausticDepth, wdv));
// ---- a river: streaks of foam carried by the current (two phases half a cycle apart, as its ripples)
float2 q = p / StreakSize;
float sp0 = frac(T * FlowRate), sp1 = frac(T * FlowRate + 0.5);
float s1 = Texture2DSample(Lace, LaceSampler, q - flow * (sp0 * 0.6)).r * Texture2DSample(Lace, LaceSampler, q * 1.7 + 0.31 - flow * (sp0 * 0.9)).r;
float s2 = Texture2DSample(Lace, LaceSampler, q + 0.5 - flow * (sp1 * 0.6)).r * Texture2DSample(Lace, LaceSampler, q * 1.7 + 0.83 - flow * (sp1 * 0.9)).r;
float sblend = lerp(s1, s2, abs(1.0 - 2.0 * sp0));
float streak = saturate((sblend - StreakFloor) * 5.0) * fl * Streaks * (1.0 - smoothstep(3500.0, 9000.0, PixelZ));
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
    float fa = Texture2DSampleLevel(Lace, LaceSampler, float2(u * 0.35, v * 0.2 - T * FallRate), 0.5).r;
    float fb = Texture2DSampleLevel(Lace, LaceSampler, float2(u * 0.83 + 0.3, v * 0.29 - T * FallRate * 1.4), 1.0).r;
    float fc = Texture2DSampleBias(Lace, LaceSampler, float2(u * 2.6 + 0.7, v * 0.5 - T * FallRate * 2.1), -1.5).r;
    // (long streaks of white with thinner, bluer water between them, a finer quick layer over them: plainly running. A
    // fall's sheet keeps a body of white between its streaks; a rapid's gentle slope does not, or the river is milk)
    float streaks = smoothstep(0.1, 0.5, fa * 0.62 + fb * 0.42 + fc * 0.2);
    float body = lerp(0.12, FallBase, smoothstep(0.35, 0.75, 1.0 - Ns.z));
    white = lerp(body, 1.0, streaks) * FallFoam * steep;
    g += down * (0.7 * steep * (fa - 0.5)) + across * (0.6 * steep * (fb - 0.5) + 0.3 * steep * (fc - 0.5));
}
Foam = saturate(edge + band + wash + thin + edgeln + streak + white + nfoam * (0.3 + 0.9 * lace)) * TopFoam;
float nearEye = smoothstep(120.0, 420.0, PixelZ);
Foam *= lerp(NearFoam, 1.0, nearEye);
Rough = lerp(Roughness, 0.6, Foam) + (1.0 - soft) * 0.2 + (1.0 - nearEye) * 0.08;
Spec = Specular * lerp(0.08, 1.0, soft) * lerp(NearSpec, 1.0, nearEye);
g *= lerp(0.2, 1.0, soft);
return normalize(Ns + float3(-g.x, -g.y, 0.0) * max(Ns.z, 0.3));
"""

# the wash: the water's surface near a still shore rises and falls with the waves that come in (the same phase as the
# foam fronts above); a river's does not
WASH = """
float2 suv = (P.xy - Rect.xy) * Rect.zw;
float4 st = Texture2DSampleLevel(Shore, ShoreSampler, suv, 0);
float d = st.a * Range;
float2 flow = st.rg * 2.0 - 1.0;
float fl = saturate(length(flow) * 1.3);
float still = (1.0 - smoothstep(0.02, 0.12, fl)) * saturate((st.b - 0.25) * 6.0) * ShoreOn;
float env = (1.0 - smoothstep(WashBand * 0.4, WashBand, d)) * still;
return float3(0.0, 0.0, (WashAmp * sin(6.2832 * (T / WashPeriod + d / WashLen)) - 1.5) * env * step(0.5, VCr.r) * step(0.5, VCr.b));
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
    shore = g.node(unreal.MaterialExpressionTextureObjectParameter, parameter_name="ShoreTex", texture=unreal.load_asset("/Engine/EngineResources/WhiteSquareTexture"))
    lace = g.node(unreal.MaterialExpressionTextureObjectParameter, parameter_name="Lace", texture=eal.load_asset("/Game/FX/water/T_Water_Lace"))
    rect = g.node(unreal.MaterialExpressionVectorParameter, parameter_name="ShoreRect", default_value=unreal.LinearColor(0, 0, 0, 0))
    srange, son, time = g.scalar("ShoreRange", 4000.0), g.scalar("ShoreOn", 0.0), g.node(unreal.MaterialExpressionTime)
    wperiod, wlen = g.scalar("WashPeriod", 5.5), g.scalar("WashLen", 520.0)
    vc = g.node(unreal.MaterialExpressionVertexColor)
    c = g.custom(WATER, CT.CMOT_FLOAT3,
                 [("P", g.node(unreal.MaterialExpressionWorldPosition)), ("N", g.node(unreal.MaterialExpressionVertexNormalWS)), ("T", time),
                  ("Cam", g.node(unreal.MaterialExpressionCameraVectorWS)), ("VC", vc),
                  ("WetDark", g.scalar("WetDark", 0.4)), ("WetRough", g.scalar("WetRough", 0.3)),
                  ("Caustics", g.scalar("Caustics", 0.28)), ("CausticDepth", g.scalar("CausticDepth", 170.0)),
                  ("Shore", shore), ("Lace", lace), ("Rect", rect, "RGBA"), ("Range", srange), ("ShoreOn", son),
                  ("DefaultDist", g.scalar("DefaultDist", 4000.0)),
                  ("SceneZ", g.node(unreal.MaterialExpressionSceneDepthWithoutWater)), ("PixelZ", g.node(unreal.MaterialExpressionPixelDepth)),
                  ("Roughness", g.scalar("Roughness", 0.07)), ("Specular", g.scalar("Specular", 0.255)),
                  ("Len", g.scalar("WaveLength", 1100.0)), ("Slope", g.scalar("WaveSlope", 0.034)), ("Speed", g.scalar("WaveSpeed", 0.9)), ("Ripple", g.scalar("Ripple", 0.8)),
                  ("FlowSlope", g.scalar("FlowSlope", 0.05)), ("FlowSpeed", g.scalar("FlowSpeed", 1.0)),
                  ("FlowRipple", g.scalar("FlowRipple", 0.05)), ("RippleLen", g.scalar("RippleLen", 150.0)), ("FlowLen", g.scalar("FlowLen", 420.0)), ("FlowRun", g.scalar("FlowRun", 0.33)),
                  ("TaperDist", g.scalar("TaperDist", 650.0)), ("ShoreScatter", g.scalar("ShoreScatter", 0.12)), ("ShoreAbsorb", g.scalar("ShoreAbsorb", 0.25)),
                  ("DeepDist", g.scalar("DeepDist", 3200.0)), ("DeepAbsorb", g.scalar("DeepAbsorb", 1.8)), ("EdgeSoft", g.scalar("EdgeSoft", 22.0)),
                  ("Contact", g.scalar("Contact", 34.0)), ("LaceSize", g.scalar("LaceSize", 520.0)), ("FoamWidth", g.scalar("FoamWidth", 110.0)),
                  ("WashPeriod", wperiod), ("WashLen", wlen), ("WashReach", g.scalar("WashReach", 620.0)), ("Wash", g.scalar("Wash", 0.9)), ("WashThin", g.scalar("WashThin", 7.0)), ("EdgeFoam", g.scalar("EdgeFoam", 3.2)), ("EdgeLine", g.scalar("EdgeLine", 0.9)), ("WashRun", g.scalar("WashRun", 200.0)),
                  ("StreakSize", g.scalar("StreakSize", 700.0)), ("FlowRate", g.scalar("FlowRate", 0.22)), ("StreakFloor", g.scalar("StreakFloor", 0.12)),
                  ("Streaks", g.scalar("Streaks", 0.38)), ("TopFoam", g.scalar("TopFoam", 0.9)),
                  ("Sim0", g.node(unreal.MaterialExpressionTextureObjectParameter, parameter_name="SimTex0", texture=unreal.load_asset("/Engine/EngineResources/Black"))),
                  ("Sim1", g.node(unreal.MaterialExpressionTextureObjectParameter, parameter_name="SimTex1", texture=unreal.load_asset("/Engine/EngineResources/Black"))),
                  ("SimRect0", g.colour("SimRect0", 0, 0, 0, 0), "RGBA"), ("SimRect1", g.colour("SimRect1", 0, 0, 0, 0), "RGBA"),
                  ("SimOn0", g.scalar("SimOn0", 0.0)), ("SimOn1", g.scalar("SimOn1", 0.0)), ("SimSlope", g.scalar("SimSlope", 0.4)), ("SimMax", g.scalar("SimMax", 0.16)),
                  ("SimKind0", g.scalar("SimKind0", 0.0)), ("SimKind1", g.scalar("SimKind1", 0.0)), ("NinjaTexel", g.scalar("NinjaTexel", 1.0 / 512.0)),
                  ("NinjaSlope", g.scalar("NinjaSlope", 2.2)), ("NinjaMax", g.scalar("NinjaMax", 0.34)), ("NinjaFoam", g.scalar("NinjaFoam", 0.85)), ("NinjaFoamFloor", g.scalar("NinjaFoamFloor", 0.32)),
                  ("SeaFoam", g.scalar("SeaFoam", 3.2)), ("SeaFoamFloor", g.scalar("SeaFoamFloor", 0.05)), ("SeaSlope", g.scalar("SeaSlope", 1.7)),
                  ("NinjaSwap", g.scalar("NinjaSwap", 0.0)), ("NinjaFlipU", g.scalar("NinjaFlipU", 0.0)), ("NinjaFlipV", g.scalar("NinjaFlipV", 0.0)),
                  ("NearFoam", g.scalar("NearFoam", 0.45)), ("NearSpec", g.scalar("NearSpec", 0.55)), ("SlopeLo", g.scalar("SlopeLo", 0.035)), ("SlopeHi", g.scalar("SlopeHi", 0.3)),
                  ("FallSize", g.scalar("FallSize", 190.0)), ("FallRate", g.scalar("FallRate", 0.85)), ("FallBase", g.scalar("FallBase", 0.4)), ("FallFoam", g.scalar("FallFoam", 0.96))],
                 "water: taper, swell, flow, wash, foam",
                 outputs=[("Foam", CT.CMOT_FLOAT1), ("Rough", CT.CMOT_FLOAT1), ("Sc", CT.CMOT_FLOAT1), ("Ab", CT.CMOT_FLOAT1), ("Spec", CT.CMOT_FLOAT1), ("Behind", CT.CMOT_FLOAT1)])
    dens = g.scalar("Density", 1.3)
    for name, pin, rgb, out in (("Scattering", "ScatteringCoefficients", (0.0005, 0.0019, 0.0022), "Sc"), ("Absorption", "AbsorptionCoefficients", (0.0058, 0.0016, 0.0010), "Ab")):
        m = g.node(unreal.MaterialExpressionMultiply)
        g.link(g.colour(name, *rgb), m, "A")
        g.link(dens, m, "B")
        m2 = g.node(unreal.MaterialExpressionMultiply)
        g.link(m, m2, "A")
        g.link(c, m2, "B", out)
        g.link(m2, slw, pin)
    g.link(g.scalar("PhaseG", 0.0), slw, "PhaseG")
    bm = g.node(unreal.MaterialExpressionMultiply)
    g.link(g.scalar("BehindScale", 1.0), bm, "A")
    g.link(c, bm, "B", "Behind")
    g.link(bm, slw, "ColorScaleBehindWater")
    g.out(c, MP.MP_NORMAL)
    g.out(c, MP.MP_OPACITY, "Foam")
    g.out(c, MP.MP_ROUGHNESS, "Rough")
    g.out(c, MP.MP_SPECULAR, "Spec")
    g.out(g.colour("FoamColor", 0.62, 0.66, 0.68), MP.MP_BASE_COLOR)
    g.out(g.scalar("Metallic", 0.0), MP.MP_METALLIC)
    # the wash: the surface near a still shore rises and falls (world position offset)
    wp = g.node(unreal.MaterialExpressionWorldPosition)
    wp.set_editor_property("world_position_shader_offset", unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS)
    wpo = g.custom(WASH, CT.CMOT_FLOAT3, [("P", wp), ("T", time), ("Shore", shore), ("Rect", rect, "RGBA"), ("Range", srange), ("ShoreOn", son),
                                          ("WashPeriod", wperiod), ("WashLen", wlen), ("WashAmp", g.scalar("WashAmp", 5.0)), ("WashBand", g.scalar("WashBand", 900.0)), ("VCr", vc)], "the wash")
    g.out(wpo, MP.MP_WORLD_POSITION_OFFSET)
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
