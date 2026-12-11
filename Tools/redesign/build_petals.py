"""Baal-Perazim's falling cherry petals (owner, 11 Dec 2026: "make the pink trees have leaves fall, with small piles of
pink leaves on the ground"): /Game/Redesign/FX/NS_RD_PetalFall and its effect type FXT_RD_Petals. The piles under
the trees are meshes (Tools/redesign/rdtrees.py: SM_RD_PetalPile_A..C, SM_RD_PetalScatter).

Headless (no editor; a system is only ever made where there is none: to build it again, delete its .uasset first):
    UnrealEditor-Cmd <project> -run=pythonscript -script=<abs>/Tools/redesign/build_petals.py -EnablePlugins=NiagaraToolsets -nullrhi -unattended
Then load it in a process of its own to prove it loads (VL_FX_CHECK=1 with the same line).

  NS_RD_PetalFall   one per blossom GROVE, at the grove's middle on the ground: small voxel petals (5 to 8 cm cubes,
                    pink, a quarter near white) let go anywhere in a box over the grove (its upper half: the crowns),
                    falling slowly (about half a metre a second) with a sideways drift and a flutter (curl noise),
                    turning as they go; each lives long enough to reach the ground, where the turf hides it, and fades.
                    GPU, fixed bounds 32 x 32 x 10 m. User parameters:
                      SpawnRate   petals a second for the whole grove (default 5: about 60 in the air)
                      VolumeSize  the box, cm (default 1200 x 1200 x 650): x, y the grove's spread, z the crowns' top
  FXT_RD_Petals     its effect type: culled beyond 110 m from the camera (none at the far RTS zooms), 24 at most.
"""
import importlib.util
import json
import os

import unreal

ROOT = os.path.abspath(unreal.Paths.project_dir())
DIR = "/Game/Redesign/FX"
NAME = "NS_RD_PetalFall"
TS = "NiagaraToolsets.NiagaraToolset_System"
eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()

spec = importlib.util.spec_from_file_location("build_fx_library", os.path.join(ROOT, "Tools", "fx", "build_fx_library.py"))
fx = importlib.util.module_from_spec(spec)
spec.loader.exec_module(fx)


def tool(name, **args):
    r = unreal.ToolsetRegistry.execute_tool(TS, name, json.dumps(args))
    err = str(r.get_editor_property("error"))
    if err:
        raise fx.ToolError("%s: %s" % (name, err[:800]))
    v = r.get_editor_property("value")
    try:
        return json.loads(v).get("returnValue")
    except Exception:
        return v


fx.tool = tool
FLOAT, VEC = "/Script/Niagara.NiagaraFloat", "/Script/CoreUObject.Vector3f"
PINK = (0.58, 0.20, 0.30)           # (linear, lit cubes: the maps are exposed for dark textures, 0.7 comes out white)
WHITE = (0.52, 0.46, 0.48)
PETAL_FADE = [(0.0, 0.0), (0.04, 1.0), (0.86, 1.0), (1.0, 0.0)]
LO = "float3(-0.5 * User.VolumeSize.x, -0.5 * User.VolumeSize.y, 0.5 * User.VolumeSize.z)"
HI = "float3(0.5 * User.VolumeSize.x, 0.5 * User.VolumeSize.y, User.VolumeSize.z)"


def effect_type():
    path = DIR + "/FXT_RD_Petals"
    fxt = eal.load_asset(path) if eal.does_asset_exist(path) else tools.create_asset("FXT_RD_Petals", DIR, unreal.NiagaraEffectType, unreal.NiagaraEffectTypeFactoryNew())
    s = unreal.NiagaraSystemScalabilitySettings()
    s.set_editor_property("cull_by_distance", True)
    s.set_editor_property("max_distance", 11000.0)
    s.set_editor_property("cull_max_instance_count", True)
    s.set_editor_property("max_instances", 24)
    arr = fxt.get_editor_property("system_scalability_settings")
    arr.set_editor_property("settings", [s])
    fxt.set_editor_property("system_scalability_settings", arr)
    fxt.set_editor_property("update_frequency", unreal.NiagaraScalabilityUpdateFrequency.LOW)
    fxt.set_editor_property("cull_reaction", unreal.NiagaraCullReaction.DEACTIVATE_RESUME)
    eal.save_loaded_asset(fxt, False)
    print("FXT_RD_Petals built")


def petals(system, name, color, share, hue):
    e = fx.build_emitter(system, fx.E(name, rate=1.0, life=(10.0, 14.0), color=color, value=(0.82, 1.0), hue=hue, size=(5, 8), box=((-1, -1, 0), (1, 1, 1)),
                                      cone=180, speed=(5, 22), gravity=(18, 8, -72), drag=1.35, spin=1.7, curve=fx.SOLID, fade=PETAL_FADE))
    EU, PS, PU = "EmitterUpdateScript", "ParticleSpawnScript", "ParticleUpdateScript"
    # (the rate is the grove's: a SpawnRate module on User.SpawnRate, the template's burst emptied)
    e.set(EU, "SpawnBurst_Instantaneous", "Spawn Count", fx.I(0))
    m = tool("AddModule", moduleLocationRef=e.ref(EU), moduleAsset={"refPath": "/Niagara/Modules/Emitter/SpawnRate.SpawnRate"})
    e.set(EU, m["moduleName"], "SpawnRate", fx.X("User.SpawnRate * %.2f" % share))
    # (the box is the grove's: User.VolumeSize)
    e.set(PS, "InitializeParticle", ["Position Offset", "Minimum"], fx.X(LO))
    e.set(PS, "InitializeParticle", ["Position Offset", "Maximum"], fx.X(HI))
    try:                                    # (a flutter: curl noise; the petals fall without it if the module is not there)
        c = tool("AddModule", moduleLocationRef=e.ref(PU), moduleAsset={"refPath": "/Niagara/Modules/Update/Forces/CurlNoiseForce.CurlNoiseForce"})
        for inp, val in (("Noise Strength", fx.F(70.0)), ("Noise Frequency", fx.F(0.012))):
            try:
                e.set(PU, c["moduleName"], inp, val)
            except fx.ToolError as ex:
                print("   curl noise input", inp, "not set:", str(ex)[:160])
    except fx.ToolError as ex:
        print("   no curl noise:", str(ex)[:200])
    tool("SetEmitterData", emitterRef=e.ref(), emitterData={"propertyValues": json.dumps({"SimTarget": "GPUComputeSim"})})
    return e


def build():
    system = {"refPath": "%s/%s.%s" % (DIR, NAME, NAME)}
    tool("CreateNiagaraSystem", assetName=NAME, assetPath=DIR, templateSystem={"refPath": fx.TEMPLATE_SYSTEM})
    for em in tool("GetSystemSummary", system=system).get("emitters", []):
        tool("RemoveEmitter", emitterRef={"system": system, "emitterName": em["emitterName"]})
    tool("AddUserVariables", system=system, variablesToAdd=[
        {"name": "SpawnRate", "type": {"classStructOrEnum": {"refPath": FLOAT}, "bIsStatic": False}, "defaultValue": fx.F(5.0)},
        {"name": "VolumeSize", "type": {"classStructOrEnum": {"refPath": VEC}, "bIsStatic": False}, "defaultValue": fx.V3(1200.0, 1200.0, 650.0)}])
    petals(system, "Petals", PINK, 0.75, (-0.02, 0.02))
    petals(system, "White", WHITE, 0.25, None)
    box = {"min": {"x": -1600, "y": -1600, "z": -100}, "max": {"x": 1600, "y": 1600, "z": 1000}, "isValid": True}
    tool("SetSystemData", system=system, systemData={"propertyValues": json.dumps({"bFixedBounds": True, "bOverrideCastShadow": True})})
    tool("SetSystemData", system=system, systemData={"propertyValues": json.dumps({"FixedBounds": box, "bCastShadow": False})})
    tool("SetSystemData", system=system, systemData={"propertyValues": json.dumps({"EffectType": {"refPath": DIR + "/FXT_RD_Petals.FXT_RD_Petals"}})})
    state = tool("GetSystemCompileState", system=system)
    issues = tool("GetStackIssues", system=system)
    bad = [i for i in (issues or {}).get("issues", []) if str(i.get("severity", "")).lower() in ("error", "warning")]
    print("%s: compile %s%s" % (NAME, json.dumps(state)[:300], ("; ISSUES " + json.dumps(bad)[:1500]) if bad else ""))
    eal.save_asset(DIR + "/" + NAME, False)


out = os.path.join(os.path.abspath(unreal.Paths.project_saved_dir()), "FXCheck")
os.makedirs(out, exist_ok=True)
if os.environ.get("VL_FX_CHECK"):
    a = unreal.load_asset(DIR + "/" + NAME)
    with open(os.path.join(out, NAME + ".txt"), "w") as f:
        f.write("OK %s\n" % a.get_class().get_name() if a else "MISSING\n")
else:
    if not eal.does_directory_exist(DIR):
        eal.make_directory(DIR)
    effect_type()
    if eal.does_asset_exist(DIR + "/" + NAME):
        print(NAME, "exists: delete its .uasset (no editor open) to build it again")
    else:
        try:
            build()
        except fx.ToolError as ex:
            print("%s: FAILED %s" % (NAME, ex))
