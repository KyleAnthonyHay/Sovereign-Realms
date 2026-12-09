"""The second-generation maps' water effects, /Game/FX/water2: what is not a recipe (run inside the editor):

    python Tools/ue_py.py Tools/ue/build_water2_fx.py        (PARTS = ["type", "fluid"]; default: all)

  FXT_Water2            the effect type of every system here (UVLWaterGen2, VLWaterGen2.h): culled beyond 550 m (a great
                        fall's mist is on to 520 m; the game culls the troops' ripples itself, by three distances), 160
                        instances at most and 64 of one system (the one-shots of a big crossing; the game counts them a
                        second besides).
  NS_W2_FluidRipples    the nearby simulation: Niagara Fluids' shallow water on a small grid, a copy of the engine's
                        template /NiagaraFluids/Templates/Liquid/2D/Systems/ShallowWater/Grid2D_SW_Pool with its
                        inputs set (never made where one exists: the editor closed, its .uasset deleted first).
The particle systems (NS_W2_Step, _Ripple, _RippleFar, _Enter, _FallSpray, _FallMist) are recipes of
Tools/fx/build_fx_library.py:  build_fx_library.py water2  (after the type exists).
"""
import unreal

DIR = "/Game/FX/water2"
eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
PARTS = globals().get("PARTS") or ["type", "fluid"]


def effect_type():
    path = DIR + "/FXT_Water2"
    fxt = eal.load_asset(path) if eal.does_asset_exist(path) else tools.create_asset("FXT_Water2", DIR, unreal.NiagaraEffectType, unreal.NiagaraEffectTypeFactoryNew())
    s = unreal.NiagaraSystemScalabilitySettings()
    s.set_editor_property("cull_by_distance", True)
    s.set_editor_property("max_distance", 55000.0)
    s.set_editor_property("cull_max_instance_count", True)
    s.set_editor_property("max_instances", 160)
    s.set_editor_property("cull_per_system_max_instance_count", True)
    s.set_editor_property("max_system_instances", 64)
    # (no culling by visibility, as FXT_Water: a loop first switched on out of view would wait for the manager's next
    # look to start; the game culls by distance and what is out of view is not drawn)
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
    print("FXT_Water2 built")


if not eal.does_directory_exist(DIR):
    eal.make_directory(DIR)
if "type" in PARTS:
    effect_type()


# ---------------------------------------------------------------------------------------------- the nearby simulation
TEMPLATE = "/NiagaraFluids/Templates/Liquid/2D/Systems/ShallowWater/Grid2D_SW_Pool"
FLUID = DIR + "/NS_W2_FluidRipples"
TOOLSET = "NiagaraToolsets.NiagaraToolset_System"


def nt(tool, **args):
    import json
    r = unreal.ToolsetRegistry.execute_tool(TOOLSET, tool, json.dumps(args))
    err = str(r.get_editor_property("error"))
    if err:
        raise RuntimeError("%s: %s" % (tool, err[:800]))
    v = r.get_editor_property("value")
    try:
        return json.loads(v).get("returnValue")
    except Exception:
        return v


def fluid():
    """Niagara Fluids' shallow water (Grid2D_SW_Pool) as the game uses it: the same simulation, nothing of it drawn by
    itself (its debug water mesh's renderer is off): it writes its surface's normals to the render target the game
    gives it (User.NormalRT, which the template's NormalsRT already looks for), and the water's own material shows them.
    The game sets the grid (User.WorldGridSize, ResolutionMaxAxis, BottomDepth) and what pushes the water
    (User.Collide_Meshes: the hidden bodies at the waders' feet) when it starts one (UVLWaterGen2::TickSims)."""
    import json
    if eal.does_asset_exist(FLUID):
        print("NS_W2_FluidRipples exists: left as it is (to build it again: the editor closed, its .uasset deleted)")
        return
    # (through the asset tools, from the loaded template: a headless editor's asset registry has not read the plugins' content)
    if not tools.duplicate_asset("NS_W2_FluidRipples", DIR, unreal.load_asset(TEMPLATE)):
        raise RuntimeError("could not copy " + TEMPLATE)
    system = {"refPath": FLUID + ".NS_W2_FluidRipples"}
    rt = {"classStructOrEnum": {"refPath": "/Script/Engine.TextureRenderTarget"}, "bIsStatic": False}
    summary = nt("GetSystemSummary", system=system)
    have = [v["name"] for v in summary.get("userVariables", [])]
    none = {"struct": {"refPath": "/Script/NiagaraEditor.NiagaraExt_VariableValue_Object"},
            "value": {"objectClass": {"refPath": "/Script/Engine.TextureRenderTarget"}, "object": {"refPath": ""}}}
    add = [{"name": n, "type": rt, "defaultValue": none} for n in ("NormalRT", "SimRT") if "User." + n not in have]
    if add:
        nt("AddUserVariables", system=system, variablesToAdd=add)
    ref = {"system": system, "emitterName": "ShallowWaterEmitter", "rendererIndex": 0}
    nt("SetRendererData", rendererRef=ref, rendererData={"propertyValues": json.dumps({"bIsEnabled": False})})
    nt("SetSystemData", system=system, systemData={"propertyValues": json.dumps({"bFixedBounds": True})})
    nt("SetSystemData", system=system, systemData={"propertyValues": json.dumps({"FixedBounds": {"min": {"x": -500, "y": -500, "z": -100}, "max": {"x": 500, "y": 500, "z": 100}, "isValid": True}})})
    state = nt("GetSystemCompileState", system=system)
    eal.save_asset(FLUID, False)
    print("NS_W2_FluidRipples made from Grid2D_SW_Pool; user variables %s; compile %s" % (
        [v["name"] for v in nt("GetSystemSummary", system=system).get("userVariables", [])], json.dumps(state)[:200]))


if "fluid" in PARTS:
    fluid()
