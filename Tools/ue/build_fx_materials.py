"""The two materials of the effects library /Game/FX/vfx (run inside the editor):

    python Tools/ue_py.py Tools/ue/build_fx_materials.py

  M_FX_Cube      a matt cube in the particle's colour, lit as the world is, with a little of its own light (Glow) so
                 dust stays pale in a shadow; the particle's alpha thins it out (dithered: opaque pixels, no blending)
  M_FX_CubeGlow  unlit: flames, embers. Brightness (0.4: more, and the tone mapper bleaches an orange cube to cream in
                 daylight) times the particle's colour; the same dithered alpha
Both are for Niagara's mesh renderer (the engine's cube, /Engine/BasicShapes/Cube), as the game's own cube dust.
"""
import unreal

DIR = "/Game/FX/vfx"
eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
MP = unreal.MaterialProperty


def build(name, lit):
    path = DIR + "/" + name
    if eal.does_asset_exist(path):
        mat = eal.load_asset(path)
        mel.delete_all_material_expressions(mat)
    else:
        mat = tools.create_asset(name, DIR, unreal.Material, unreal.MaterialFactoryNew())

    def node(cls, x, y, **props):
        e = mel.create_material_expression(mat, cls, x, y)
        for k, v in props.items():
            e.set_editor_property(k, v)
        return e

    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT if lit else unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", False)
    pc = node(unreal.MaterialExpressionParticleColor, -900, 0)
    dither = node(unreal.MaterialExpressionMaterialFunctionCall, -500, 300)
    dither.set_material_function(unreal.load_asset("/Engine/Functions/Engine_MaterialFunctions02/Utility/DitherTemporalAA"))
    mel.connect_material_expressions(pc, "A", dither, "Alpha Threshold")
    mel.connect_material_property(dither, "", MP.MP_OPACITY_MASK)
    if lit:
        mel.connect_material_property(pc, "RGB", MP.MP_BASE_COLOR)
        glow = node(unreal.MaterialExpressionScalarParameter, -700, 500, parameter_name="Glow", default_value=0.08)
        mul = node(unreal.MaterialExpressionMultiply, -400, 450)
        mel.connect_material_expressions(pc, "RGB", mul, "A")
        mel.connect_material_expressions(glow, "", mul, "B")
        mel.connect_material_property(mul, "", MP.MP_EMISSIVE_COLOR)
        rough = node(unreal.MaterialExpressionConstant, -400, 150, r=0.95)
        spec = node(unreal.MaterialExpressionConstant, -400, 220, r=0.1)
        mel.connect_material_property(rough, "", MP.MP_ROUGHNESS)
        mel.connect_material_property(spec, "", MP.MP_SPECULAR)
    else:
        bright = node(unreal.MaterialExpressionScalarParameter, -700, 500, parameter_name="Brightness", default_value=0.4)
        mul = node(unreal.MaterialExpressionMultiply, -400, 450)
        mel.connect_material_expressions(pc, "RGB", mul, "A")
        mel.connect_material_expressions(bright, "", mul, "B")
        mel.connect_material_property(mul, "", MP.MP_EMISSIVE_COLOR)
    mel.set_material_usage(mat, unreal.MaterialUsage.MATUSAGE_NIAGARA_MESH_PARTICLES)
    mel.recompile_material(mat)
    eal.save_loaded_asset(mat, False)
    print(name, "built")


build("M_FX_Cube", True)
build("M_FX_CubeGlow", False)
