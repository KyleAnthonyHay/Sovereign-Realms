"""The Niagara systems of the catapult's fire, /Game/FX/catapult/NS_Cat_* (UVLSiege, VLCatapult.h "THE FIRE").

Run INSIDE the editor's Python (the editor started with -EnablePlugins=NiagaraToolsets; the project has NiagaraFluids):

    python Tools/ue_py.py Tools/fx/build_catapult_fx.py
    or headless:  UnrealEditor-Cmd <project> -run=pythonscript -script=<abs>/Tools/fx/build_catapult_fx.py -EnablePlugins=NiagaraToolsets -nullrhi -unattended

A system is only ever made where there is none (one deleted and made again at its path in one editor session is saved
broken): to build one again, close the editor, delete its .uasset, run this. Afterwards load each in a process of its
own (UnrealEditor-Cmd -run=pythonscript -nullrhi) to prove it loads: Tools/fx/check_catapult_fx.py.

THE FLUIDS (the owner, 2026-12-09: "use niagara fluids for this"): two systems made FROM THE ENGINE'S OWN NiagaraFluids
templates (the toolset's CreateNiagaraSystem with the template as its base; nothing in their simulation stages is
touched), each a small 3-D gas grid on the GPU:

  NS_Cat_FluidFire    from Grid3D_MovingGridFire ("a gas simulation which can be attached to an animating actor"): a
                      burning ball with its flame and its smoke, the grid going with the shot (in the bucket, then in
                      the air). The game spawns it at FIRE_SCALE of the template's 5 x 5 x 10 m, 48 cells on its long
                      axis: a 2 x 2 x 4 m grid of 8 cm cells
  NS_Cat_FluidBlast   from Grid3D_Gas_Explosion: the fireball of the blast and the smoke that rolls off it. The game
                      spawns it at BLAST_SCALE of the template's 3 x 3 x 6 m, 64 cells: a 3.9 x 3.9 x 7.8 m grid

  their user parameters:  ResolutionMaxAxis (the cells on the longest axis: the cost), DrawBounds off, "Smoke" (the
  emitter's Density Gain: how thick the smoke is drawn; the game keeps it thin and soft, and brings it to 0 to let a
  blast's smoke go) and "Flame" (its Temperature Opacity Gain: 1 as simulated, 0 no flame; the game dims a fire it
  puts out), so nothing pops out of sight. In NS_Cat_FluidFire the emitter's "Compensate For Actor Motion" is
  switched OFF (a static switch: it cannot follow a user parameter): with it on, the template blows the gas back as
  the grid moves, and at a shot's 12 to 20 m/s every bit of flame has left the small grid within a tenth of a second
  (looked at in the game: a bare stone in the air). Off, the flame burns on the shot as on a carried torch, and the
  sprite trail is what streams behind it.

THE SPRITES (the effects library's own soft flipbook flame and smoke, /Game/FX/vfx: Tools/fx/build_fx_library.py's
recipes, built here through the same toolset): what stands in for a fluid over the budget or far from the camera, and
what always goes with one:

  NS_Cat_Flame        the shot's flame as sprites, carried in its own frame (in place of NS_Cat_FluidFire)
  NS_Cat_Trail        every shot in the air: a thin trail of soot and a few embers falling behind it
  NS_Cat_Blast        the blast as sprites: sheets of flame, soot, sparks (in place of NS_Cat_FluidBlast)
  NS_Cat_Sparks       sparks and embers thrown out of a fluid blast

THE SHOT BREAKS APART (the owner, 2026-12-10: "break apart into red fire dust ... when it collides"; UVLSiege::Shatter,
VLCatapult.h "THE SHOT BREAKS APART"): one burst where a burning shot lands, with the pieces the game throws:

  NS_Cat_Shatter      the tower's boulder: the FIRE DUST, puffs of red-orange dust that glow as they burst out low
                      over the ground and roll (MI_Cat_FireDust: the library's smoke with a strong FireGlow, so each
                      puff glows while it is young and is red dust as it ages); a bloom of it up through the middle;
                      a deeper red dust that hangs after it and dark smoke that rises off it; cinders (small glowing
                      cubes, the dust's grains: the solid part stays blocky) and sparks thrown wide; embers that drift
                      for some seconds as it settles. (No flame of its own: the blast's fireball is NS_Cat_Blast or the
                      fluids', as before; a first recipe's sheets of flame hid the dust)
  NS_Cat_ShatterSmall the catapult's smaller shot: the same at about half the size
  MI_Cat_FireDust     /Game/FX/catapult: an instance of /Game/FX/vfx/M_FX_Smoke, FireGlow (6.0, 0.6, 0.06): red, not the
                      orange of a flame (a first glow with twice the green read as one more fireball)
"""
import importlib.util
import json
import os

import unreal

DIR = globals().get("DIR") or "/Game/FX/catapult"
PARTS = globals().get("PARTS") or ["sprites", "fluids"]
ROOT = os.path.abspath(unreal.Paths.project_dir())
HERE = globals().get("FX_TOOLS") or os.path.join(ROOT, "Tools", "fx")
TS = "NiagaraToolsets.NiagaraToolset_System"
eal = unreal.EditorAssetLibrary

spec = importlib.util.spec_from_file_location("build_fx_library", os.path.join(HERE, "build_fx_library.py"))
fx = importlib.util.module_from_spec(spec)
spec.loader.exec_module(fx)


def tool(name, **args):
    """The library's builder talks to the toolset over the editor's MCP server; here we are inside the editor."""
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
fx.DIR = DIR
S = fx.S

# ------------------------------------------------------------------------------------------------ the sprites
SOOT = (0.035, 0.032, 0.03)
FLAME = fx.flames(size=(72, 108), radius=13, speed=70, rate=13, spark_rate=3.0, life=(0.38, 0.62),
                  spark=fx.sparks(3.0, 9.0, 110, width=1.6, length=(5.0, 11.0), life=(0.4, 0.8), cone=40), local=True)
SPRITES = {
    "NS_Cat_Flame": ((260, 120, 420), FLAME + [
        S("Soot", fx.SMOKE_FIRE, rate=5.0, life=(0.8, 1.3), color=SOOT, value=(0.7, 1.0), size=(55, 95), radius=10, cone=18, speed=(40, 90), gravity=(0, 0, 70),
          drag=0.7, grow=fx.BILLOW, fade=fx.WISP)]),
    "NS_Cat_Trail": ((500, 300, 500), [
        S("Soot", fx.SMOKE_FIRE, rate=13.0, life=(0.9, 1.5), color=SOOT, value=(0.7, 1.0), size=(38, 70), radius=7, cone=180, speed=(8, 30), gravity=(0, 0, 38),
          drag=1.2, grow=fx.BILLOW, fade=fx.WISP),
        S("Embers", fx.SPARK, rate=9.0, life=(0.5, 1.0), color=fx.EMBER, value=(0.4, 1.0), size=(4, 8), radius=11, cone=180, speed=(20, 90), gravity=(0, 0, -220),
          drag=0.8, grow=fx.SOLID, fade=fx.GLINT, turn=False)]),
    "NS_Cat_Blast": ((900, 150, 900), [
        S("Fire", fx.FIRE, count=9, life=(0.45, 0.8), size=(170, 290), radius=85, flat=0.6, cone=70, speed=(120, 380), gravity=(0, 0, 130), drag=1.7,
          grow=fx.SWELL, fade=fx.BURN, turn=False, flip=True),
        S("Core", fx.FIRE, count=4, life=(0.28, 0.48), size=(110, 190), radius=35, flat=0.6, cone=50, speed=(60, 200), gravity=(0, 0, 100), drag=1.5,
          grow=fx.SWELL, fade=fx.BURN, turn=False, flip=True),
        S("Smoke", fx.SMOKE_FIRE, count=8, life=(1.5, 2.5), color=SOOT, value=(0.7, 1.0), size=(170, 290), radius=110, flat=0.5, cone=60, speed=(100, 300),
          gravity=(0, 0, 95), drag=1.9, grow=fx.BILLOW, fade=fx.WISP),
        S("Sparks", fx.SPARK, count=20, life=(0.6, 1.2), color=fx.EMBER, value=(0.5, 1.0), stretch=(3.0, 10, 24), radius=40, cone=75, speed=(350, 900),
          gravity=(0, 0, -600), drag=0.9, grow=fx.SOLID, fade=fx.GLINT, turn=False)]),
    "NS_Cat_Sparks": ((900, 150, 900), [
        S("Sparks", fx.SPARK, count=18, life=(0.6, 1.2), color=fx.EMBER, value=(0.5, 1.0), stretch=(3.0, 10, 24), radius=40, cone=75, speed=(350, 900),
          gravity=(0, 0, -600), drag=0.9, grow=fx.SOLID, fade=fx.GLINT, turn=False),
        S("Embers", fx.SPARK, count=10, life=(1.0, 1.9), color=fx.EMBER, value=(0.4, 1.0), size=(5, 9), radius=70, cone=60, speed=(120, 420), gravity=(0, 0, -160),
          drag=1.1, grow=fx.SOLID, fade=fx.GLINT, turn=False)]),
}


# ------------------------------------------------------------------------------------------------ the shot breaks apart
FIRE_DUST_MAT = DIR + "/MI_Cat_FireDust.MI_Cat_FireDust"
fx.SORTED.add(FIRE_DUST_MAT)
RED_DUST = (0.80, 0.085, 0.02)          # the fire dust under its glow: a hot red (unlit: its red is at the white point; more green was orange)
DARK_DUST = (0.30, 0.055, 0.025)        # ... and the dust that hangs after it: a deep ember red
CINDER = (5.0, 1.15, 0.12)              # a cinder: a glowing grain (M_FX_CubeGlow: unlit, this times its brightness)
BLOOM = [(0.0, 0.3), (0.12, 0.85), (1.0, 1.75)]                         # it bursts out fast and goes on rolling
DUST_FADE = [(0.0, 0.0), (0.04, 0.9), (0.4, 0.62), (1.0, 0.0)]
LATE = [(0.0, 0.0), (0.14, 0.0), (0.36, 0.55), (0.65, 0.38), (1.0, 0.0)]  # what comes after the glow: nothing at first
DRIFT = [(0.0, 0.0), (0.05, 1.0), (0.6, 0.9), (1.0, 0.0)]                 # an ember that drifts: bright most of its time


def fire_dust_material():
    """The fire dust's material: the library's smoke, glowing while a puff is young (its FireGlow)."""
    mel = unreal.MaterialEditingLibrary
    path = DIR + "/MI_Cat_FireDust"
    mi = eal.load_asset(path) if eal.does_asset_exist(path) else unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        "MI_Cat_FireDust", DIR, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(mi, eal.load_asset(fx.SMOKE_MAT.split(".")[0]))
    mel.set_material_instance_vector_parameter_value(mi, "FireGlow", unreal.LinearColor(6.0, 0.6, 0.06, 0.0))
    mel.update_material_instance(mi)
    eal.save_loaded_asset(mi, False)
    print("MI_Cat_FireDust built")


def shatter(k):
    """The burst of a burning shot that breaks apart; k: its size (1: the tower's boulder)."""
    n = lambda count: max(2, int(round(count * (0.55 + 0.45 * k))))
    return [
        S("FireDust", FIRE_DUST_MAT, count=n(24), life=(1.1, 1.9), color=RED_DUST, value=(0.7, 1.0), size=(160 * k, 280 * k), radius=110 * k, flat=0.2, cone=86,
          speed=(460 * k, 1150 * k), gravity=(0, 0, 26), drag=2.6, grow=BLOOM, fade=DUST_FADE),
        S("FireBloom", FIRE_DUST_MAT, count=n(10), life=(1.0, 1.6), color=RED_DUST, value=(0.8, 1.0), size=(150 * k, 250 * k), radius=70 * k, flat=0.5, cone=38,
          speed=(300 * k, 820 * k), gravity=(0, 0, 60), drag=2.2, grow=BLOOM, fade=DUST_FADE),
        S("RedDust", fx.SMOKE_MAT, count=n(14), life=(2.0, 3.2), color=DARK_DUST, value=(0.7, 1.0), size=(180 * k, 310 * k), radius=170 * k, flat=0.2, cone=84,
          speed=(280 * k, 800 * k), gravity=(0, 0, -12), drag=2.4, grow=fx.SWELL, fade=LATE),
        S("Smoke", fx.SMOKE_FIRE, count=n(9), life=(2.8, 4.4), color=SOOT, value=(0.7, 1.0), size=(190 * k, 320 * k), radius=150 * k, flat=0.3, cone=50,
          speed=(60 * k, 220 * k), gravity=(30, 10, 72), drag=1.2, grow=fx.BILLOW, fade=LATE),
        fx.E("Cinders", count=n(26), life=(0.8, 1.6), color=CINDER, value=(0.5, 1.0), size=(5 + 2 * k, 9 + 5 * k), radius=50 * k, flat=0.4, cone=68,
             speed=(450 * k, 1150 * k), drag=0.5, spin=3.0, curve=fx.HOLD, material=fx.GLOW),
        S("Sparks", fx.SPARK, count=n(30), life=(0.5, 1.1), color=fx.EMBER, value=(0.5, 1.0), stretch=(3.0, 12, 30), radius=40 * k, cone=80,
          speed=(500 * k, 1300 * k), gravity=(0, 0, -600), drag=1.0, grow=fx.SOLID, fade=fx.GLINT, turn=False),
        S("Embers", fx.SPARK, count=n(36), life=(2.2, 4.2), color=fx.EMBER, value=(0.4, 1.0), size=(5, 10), radius=220 * k, flat=0.4, cone=60,
          speed=(60 * k, 380 * k), gravity=(35, 12, 26), drag=1.4, grow=fx.SOLID, fade=DRIFT, turn=False)]


SPRITES["NS_Cat_Shatter"] = ((1400, 200, 1300), shatter(1.0))
SPRITES["NS_Cat_ShatterSmall"] = ((900, 150, 900), shatter(0.55))

# ------------------------------------------------------------------------------------------------ the fluids
FLOAT = "/Script/Niagara.NiagaraFloat"
GAS = "/NiagaraFluids/Templates/Gas/3D/Systems/"
EMITTER = "Grid3D_Gas_Master_Emitter"
FLUIDS = {
    # name: (the engine's template, cells on the longest axis)
    "NS_Cat_FluidFire": (GAS + "Grid3D_MovingGridFire.Grid3D_MovingGridFire", 48),
    "NS_Cat_FluidBlast": (GAS + "Grid3D_Gas_Explosion.Grid3D_Gas_Explosion", 64),
}


def user(name, kind, value):
    return {"name": name, "type": {"classStructOrEnum": {"refPath": kind}, "bIsStatic": False}, "defaultValue": {"struct": {"refPath": kind}, "value": {"value": value}}}


def linked(name, kind=FLOAT):
    return {"struct": {"refPath": "/Script/NiagaraEditor.NiagaraExt_StackInputData_Linked"},
            "value": {"linkedVariable": {"name": "User." + name, "type": {"classStructOrEnum": {"refPath": kind}}}}}


def exists(name):
    return eal.does_asset_exist(DIR + "/" + name)


def build_fluid(name):
    template, cells = FLUIDS[name]
    system = {"refPath": "%s/%s.%s" % (DIR, name, name)}
    tool("CreateNiagaraSystem", assetName=name, assetPath=DIR, templateSystem={"refPath": template})
    tool("AddUserVariables", system=system, variablesToAdd=[
        user("DrawBounds", "/Script/Niagara.NiagaraBool", 0),
        user("ResolutionMaxAxis", "/Script/Niagara.NiagaraInt32", cells),
        user("Smoke", FLOAT, 1.0),
        user("Flame", FLOAT, 1.0)])
    for inp, var in (("Density Gain", "Smoke"), ("Temperature Opacity Gain", "Flame")):
        tool("SetStackInputData", stackInputRef={"system": system, "emitterName": EMITTER, "scriptName": "EmitterUpdateScript", "moduleName": "Grid3D_Gas_MaterialControls",
                                                 "inputNameStack": [inp]}, inputData=linked(var))
    if name == "NS_Cat_FluidFire":
        tool("SetStackInputData", stackInputRef={"system": system, "emitterName": EMITTER, "scriptName": "EmitterUpdateScript", "moduleName": "Grid3D_Gas_UpdateEmitter",
                                                 "inputNameStack": ["Compensate For Actor Motion"]}, inputData=fx.B(False))
    # (no shadow of its own; never pooled by the game: UVLSiege::Spawn)
    tool("SetSystemData", system=system, systemData={"propertyValues": json.dumps({"bOverrideCastShadow": True})})
    tool("SetSystemData", system=system, systemData={"propertyValues": json.dumps({"bCastShadow": False})})
    state = tool("GetSystemCompileState", system=system)
    issues = tool("GetStackIssues", system=system)
    bad = [i for i in (issues or {}).get("issues", []) if str(i.get("severity", "")).lower() in ("error",)]
    print("%s: from %s, %d cells; compile %s%s" % (name, template.rsplit(".", 1)[-1], cells, json.dumps(state)[:160], ("; ISSUES " + json.dumps(bad)[:500]) if bad else ""))


made = []
if "sprites" in PARTS:
    fire_dust_material()
    fx.SYSTEMS = SPRITES
    for name in SPRITES:
        if exists(name):
            print(name, "exists: left as it is")
            continue
        try:
            fx.build(name)
            made.append(name)
        except fx.ToolError as ex:
            print("%s: FAILED %s" % (name, ex))
if "fluids" in PARTS:
    for name in FLUIDS:
        if exists(name):
            print(name, "exists: left as it is")
            continue
        try:
            build_fluid(name)
            made.append(name)
        except fx.ToolError as ex:
            print("%s: FAILED %s" % (name, ex))
for name in made:
    eal.save_asset(DIR + "/" + name, False)
print("saved:", ", ".join(made) or "nothing new")
