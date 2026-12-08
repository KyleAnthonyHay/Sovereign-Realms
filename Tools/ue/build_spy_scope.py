"""The Spy's spyglass view (the owner's reference of 2026-12-08), its two assets in /Game/Voxel/UI (the editor, open or
headless):

    Tools/.venv/Scripts/python Tools/ue/gen_spy_scope.py          (the ring's picture, SourceArt/UI/T_UI_SpyScope.png)
    python Tools/ue_py.py Tools/ue/build_spy_scope.py
    or: UnrealEditor-Cmd.exe <uproject> -run=pythonscript -script=Tools/ue/build_spy_scope.py -unattended -AllowCommandletRendering

  T_UI_SpyScope   a quarter of the brass ring (gen_spy_scope.py), drawn four times mirrored by AVLHUD::DrawScope
                  (VLSpyScope.cpp): smooth (trilinear, with mips: it is drawn at half the view's height, 270 to 1080
                  pixels), uncompressed, clamped, never streamed.
  M_SpyScope      the glass, a post-process material after the tonemapper (the picture as the window shows it, at the
                  window's resolution), on the played Spy's camera while the glass is at his eye (UVLSpy::TickScope):
                  the picture bulges gently towards the rim (r^4: the middle is untouched, pixel for pixel), its red
                  and blue part a hair at the very rim, it darkens a little towards the rim, and a soft curved
                  reflection lies along the upper left of the rim. Three samples of the picture, no texture of its own.
                  Share  0..1  how far the glass is at the eye: every part of the effect grows with it
                  Radius       the glass's radius, a share of the view's height (UVLSpy::ScopeRadius: it closes in
                               from beyond the corners as the glass comes up)
                  Bulge, Fringe, Vignette, Haze, Highlight: how much of each (the looks, to tune)
"""
import os
import unreal

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
ROOT = os.path.abspath(unreal.Paths.project_dir())
DST = "/Game/Voxel/UI"

# ---- the ring's picture
png = os.path.join(ROOT, "SourceArt", "UI", "T_UI_SpyScope.png")
t = unreal.AssetImportTask()
t.filename = png
t.destination_path = DST
t.automated = True
t.replace_existing = True
t.save = False
t.factory = unreal.TextureFactory()
tools.import_asset_tasks([t])
tex = eal.load_asset(DST + "/T_UI_SpyScope")
if tex is None:
    raise RuntimeError("FAILED T_UI_SpyScope (is %s there? Tools/ue/gen_spy_scope.py writes it)" % png)
tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_EDITOR_ICON)
tex.set_editor_property("srgb", True)
tex.set_editor_property("filter", unreal.TextureFilter.TF_TRILINEAR)
tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
tex.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE)
tex.set_editor_property("never_stream", True)
tex.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
tex.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
eal.save_loaded_asset(tex, False)
print("imported", DST + "/T_UI_SpyScope", tex.blueprint_get_size_x(), tex.blueprint_get_size_y())

# ---- the glass
full = DST + "/M_SpyScope"
if eal.does_asset_exist(full):
    m = eal.load_asset(full)
    mel.delete_all_material_expressions(m)
else:
    m = tools.create_asset("M_SpyScope", DST, unreal.Material, unreal.MaterialFactoryNew())
m.set_editor_property("material_domain", unreal.MaterialDomain.MD_POST_PROCESS)
BL = unreal.BlendableLocation
loc = None
for n in ("BL_SCENE_COLOR_AFTER_TONEMAPPING", "BL_AFTER_TONEMAPPING"):
    if hasattr(BL, n):
        loc = getattr(BL, n)
        break
print("blendable location:", loc)
m.set_editor_property("blendable_location", loc)

CODE = r"""
float3 col = Scene.rgb;
if (Share <= 0.001) { return col; }
float aspect = Size.x / max(Size.y, 1.0);
float2 p = (UV - 0.5) * float2(aspect, 1.0) / max(Radius, 0.05);     // 1 at the glass's rim
float r = length(p);
if (r >= 1.03) { return col; }                                        // (the ring and its black surround: the HUD's)
float r2 = r * r;
// the bulge: towards the rim the picture is taken from further out (the middle untouched)
float bulge = 1.0 + Bulge * Share * r2 * r2;
// the fringe: red and blue a hair apart at the very rim
float fr = Fringe * Share * smoothstep(0.70, 1.0, r);
float2 back = float2(1.0 / aspect, 1.0) * Radius;
float2 uvG = clamp(0.5 + p * bulge * back, 0.001, 0.999);
float2 uvR = clamp(0.5 + p * (bulge - fr) * back, 0.001, 0.999);
float2 uvB = clamp(0.5 + p * (bulge + fr) * back, 0.001, 0.999);
col.g = SceneTextureLookup(ViewportUVToSceneTextureUV(uvG, 14), 14, true).g;
col.r = SceneTextureLookup(ViewportUVToSceneTextureUV(uvR, 14), 14, true).r;
col.b = SceneTextureLookup(ViewportUVToSceneTextureUV(uvB, 14), 14, true).b;
// darker towards the rim
float v = smoothstep(0.50, 1.0, r);
col *= 1.0 - Vignette * Share * v * v;
// the glass's pale edge
float h = smoothstep(0.90, 1.0, r);
col = lerp(col, float3(0.80, 0.88, 1.0), Haze * Share * h * h);
// the reflection: a thin curved light along the upper left of the rim, a wider faint one under it
float2 n = p / max(r, 0.0001);
float along = smoothstep(0.50, 0.97, dot(n, normalize(float2(-0.62, -0.78))));
float thin = exp(-pow((r - 0.925) / 0.011, 2.0));
float wide = exp(-pow((r - 0.890) / 0.050, 2.0));
col += float3(1.0, 0.985, 0.95) * (Highlight * Share * along * along * (0.62 * thin + 0.13 * wide));
return saturate(col);
"""


def node(cls, y, **props):
    e = mel.create_material_expression(m, cls, -800, y)
    for k, v in props.items():
        e.set_editor_property(k, v)
    return e


custom = mel.create_material_expression(m, unreal.MaterialExpressionCustom, -400, 0)
custom.set_editor_property("code", CODE)
custom.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
custom.set_editor_property("description", "SpyScope")
names = ["Scene", "UV", "Size", "Share", "Radius", "Bulge", "Fringe", "Vignette", "Haze", "Highlight"]
ins = []
for nm in names:
    ci = unreal.CustomInput()
    ci.set_editor_property("input_name", nm)
    ins.append(ci)
custom.set_editor_property("inputs", ins)
scene = node(unreal.MaterialExpressionSceneTexture, -300, scene_texture_id=unreal.SceneTextureId.PPI_POST_PROCESS_INPUT0)
uv = node(unreal.MaterialExpressionScreenPosition, -150)
size = node(unreal.MaterialExpressionViewSize, -50)
mel.connect_material_expressions(scene, "Color", custom, "Scene")
mel.connect_material_expressions(uv, "ViewportUV", custom, "UV")
mel.connect_material_expressions(size, "", custom, "Size")
y = 50
for nm, v in (("Share", 1.0), ("Radius", 0.468), ("Bulge", 0.06), ("Fringe", 0.0045), ("Vignette", 0.30), ("Haze", 0.10), ("Highlight", 0.55)):
    p = node(unreal.MaterialExpressionScalarParameter, y, parameter_name=nm, default_value=v)
    mel.connect_material_expressions(p, "", custom, nm)
    y += 80
mel.connect_material_property(custom, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
mel.recompile_material(m)
eal.save_loaded_asset(m, False)
print("built", full)
