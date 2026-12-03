#!/usr/bin/env python3
"""Builds the Niagara systems of the effects library, /Game/FX/vfx/NS_* (VLFX.h lists them), from the recipes below.

    Tools/.venv/Scripts/python -I Tools/fx/build_fx_library.py [NS_Dust_Puff ...]     (without names: all of them)

It drives the engine's Niagara toolset over the editor's MCP server, so the editor must be open on the project and
started with  -EnablePlugins=NiagaraToolsets  (UE_MCP_URL if the server is not on http://127.0.0.1:8000/mcp). The two
materials must exist (Tools/ue/build_fx_materials.py). Afterwards save: File > Save All, or
`python Tools/ue_py.py -c "import unreal; unreal.EditorAssetLibrary.save_directory('/Game/FX/vfx')"`.

Every emitter is the engine's template "UpwardMeshBurst" (a burst of meshes thrown up a cone, gravity, drag, tumbling,
shrinking), given the engine's cube, one of the two cube materials and the numbers of its recipe; a looping emitter
gets a spawn rate in place of the burst. A system that exists is emptied and built again, so the asset keeps its path.

The style (the owner, 2026-12-03): chunky cubes, short lives, modest counts, nothing glossy, nothing that fills the
screen. A new effect of the game should be a recipe here, or use one of these.
"""
import json
import os
import sys
import time
import urllib.request

URL = os.environ.get("UE_MCP_URL", "http://127.0.0.1:8000/mcp")
DIR = "/Game/FX/vfx"
TOOLSET = "NiagaraToolsets.NiagaraToolset_System"
TEMPLATE_SYSTEM = "/Niagara/DefaultAssets/DefaultSystem.DefaultSystem"
TEMPLATE_EMITTER = "/Niagara/DefaultAssets/Templates/Emitters/UpwardMeshBurst.UpwardMeshBurst"
CUBE = "/Engine/BasicShapes/Cube.Cube"          # 100 cm: a particle's size in cm is its scale times 100
MATT, GLOW = DIR + "/M_FX_Cube.M_FX_Cube", DIR + "/M_FX_CubeGlow.M_FX_CubeGlow"

# colours (linear). Dark on purpose: the maps are exposed for their dark textures, and a cube of albedo 0.7 in the sun
# comes out pure white. The flames' are what the cube gives off (M_FX_CubeGlow, Brightness 1): a bright red bleaches to
# salmon under the tone mapper, so only the yellow core is bright and the red tips are dim
DUST = (0.26, 0.21, 0.155)              # warm grey-brown
DUST_STONE = (0.27, 0.255, 0.23)
DUST_EARTH = (0.24, 0.18, 0.12)
SMOKE = (0.075, 0.07, 0.068)            # charcoal
WOOD = (0.30, 0.18, 0.09)
STONE = (0.34, 0.335, 0.32)
ROOF = (0.10, 0.20, 0.07)               # the green tiles
EARTH = (0.22, 0.15, 0.09)
FLAME_CORE = (2.6, 1.7, 0.45)           # yellow-white
FLAME_MID = (1.3, 0.48, 0.04)           # orange
FLAME_TIP = (0.5, 0.085, 0.006)         # deep orange-red
EMBER = (1.8, 0.62, 0.06)

# a cube's size over its life
PUFF = [(0.0, 0.4), (0.3, 1.0), (1.0, 1.3)]              # dust: swells, and goes on spreading as it thins
BILLOW = [(0.0, 0.5), (1.0, 1.7)]                         # smoke: grows all the way up
SHRINK = [(0.0, 1.0), (1.0, 0.0)]                        # a flame's cube
FLICKER = [(0.0, 0.6), (0.2, 1.0), (0.45, 0.6), (0.7, 0.85), (1.0, 0.0)]     # a flame's core
HOLD = [(0.0, 1.0), (0.7, 1.0), (1.0, 0.0)]              # a chip: whole until it is nearly gone
# how much of the cube is drawn over its life (the material dithers it away: 1 solid, 0 gone)
SOLID = [(0.0, 1.0), (1.0, 1.0)]
THIN = [(0.0, 0.85), (0.35, 0.7), (1.0, 0.0)]            # dust: thins out from the start
WISP = [(0.0, 0.0), (0.1, 0.85), (0.45, 0.55), (1.0, 0.0)]    # smoke: never solid, thinner the higher it is


def E(name, count=0, rate=0.0, life=(0.5, 1.0), color=DUST, value=(0.85, 1.0), hue=None, size=(10, 20), radius=0.0, flat=1.0,
      cone=40.0, speed=(100, 200), gravity=(0, 0, -980), drag=1.0, spin=1.0, curve=PUFF, fade=SOLID, material=MATT, tint=None):
    """One emitter: count particles at once, or rate a second for a loop. size and radius in cm, speeds in cm/s.
    value: each cube's brightness, at random in that range; hue: a random shift of its hue. radius: the sphere they
    appear in (flat < 1 squashes it). cone: degrees round +Z. curve: the cube's size over its life; fade: how much
    of it is drawn over its life. tint: the system's user colour ("Tint", "Tint2") the cubes take in place of color
    (color is then what it is until the game sets it: UVLFX::BurstTinted)."""
    return dict(name=name, count=count, rate=rate, life=life, color=color, value=value, hue=hue, size=size, radius=radius, flat=flat, cone=cone,
                speed=speed, gravity=gravity, drag=drag, spin=spin, curve=curve, fade=fade, material=material, tint=tint)


def flames(size, radius, speed, rate, sparks):
    """A fire of three sizes of cube: dim red tips that rise highest, orange, a small bright core; a few sparks."""
    s0, s1 = size
    return [
        E("Tips", rate=rate * 0.8, life=(0.4, 0.7), color=FLAME_TIP, value=(0.6, 1.0), size=(s0 * 0.8, s1), radius=radius, flat=0.5, cone=16, speed=(speed * 0.9, speed * 1.6), gravity=(0, 0, 180), drag=0.5, curve=SHRINK, material=GLOW),
        E("Flames", rate=rate, life=(0.3, 0.55), color=FLAME_MID, value=(0.6, 1.0), size=(s0 * 0.6, s1 * 0.7), radius=radius * 0.8, flat=0.5, cone=14, speed=(speed * 0.7, speed * 1.2), gravity=(0, 0, 150), drag=0.5, curve=FLICKER, material=GLOW),
        E("Core", rate=rate, life=(0.18, 0.36), color=FLAME_CORE, value=(0.55, 1.0), size=(s0 * 0.45, s1 * 0.5), radius=radius * 0.55, flat=0.5, cone=12, speed=(speed * 0.4, speed * 0.8), gravity=(0, 0, 120), drag=0.5, curve=FLICKER, material=GLOW),
        E("Sparks", rate=sparks, life=(0.9, 1.6), color=EMBER, value=(0.5, 1.0), size=(5, 9), radius=radius * 0.7, cone=22, speed=(speed * 1.2, speed * 2.2), gravity=(25, 8, 60), drag=0.5, spin=2.0, curve=HOLD, material=GLOW)]


# name -> (the half size of its fixed bounds in cm (x = y, z down, z up), its emitters)
SYSTEMS = {
    "NS_Dust_Puff": ((300, 100, 360), [
        E("Dust", count=10, life=(0.5, 0.9), color=DUST, value=(0.6, 1.0), hue=(-0.015, 0.015), size=(12, 30), radius=25, cone=75, speed=(70, 200), gravity=(0, 0, -30), drag=3.0, fade=THIN)]),
    "NS_Dust_Burst": ((1400, 150, 800), [
        E("Dust", count=26, life=(0.9, 1.7), color=DUST, value=(0.55, 1.0), hue=(-0.015, 0.015), size=(20, 55), radius=240, flat=0.15, cone=88, speed=(260, 640), gravity=(0, 0, 15), drag=2.4, fade=THIN),
        E("Clods", count=6, life=(0.6, 1.0), color=EARTH, value=(0.7, 1.0), size=(10, 22), radius=200, flat=0.2, cone=50, speed=(340, 680), drag=0.3, spin=2.0, curve=HOLD)]),
    "NS_Smoke_Column": ((500, 100, 1100), [
        E("Smoke", rate=13, life=(2.2, 3.4), color=SMOKE, value=(0.5, 1.0), size=(26, 60), radius=40, cone=16, speed=(150, 250), gravity=(55, 16, 30), drag=0.35, spin=0.4, curve=BILLOW, fade=WISP)]),
    "NS_Fire_Small": ((220, 80, 340), flames(size=(26, 46), radius=26, speed=120, rate=11, sparks=1.5)),
    "NS_Fire_Medium": ((360, 120, 560), flames(size=(40, 78), radius=75, speed=180, rate=15, sparks=3.0)),
    "NS_Embers": ((500, 100, 900), [
        E("Embers", rate=5, life=(1.2, 2.0), color=EMBER, value=(0.5, 1.0), size=(5, 10), radius=90, cone=24, speed=(180, 360), gravity=(30, 8, 70), drag=0.5, spin=2.0, curve=HOLD, material=GLOW)]),
    "NS_Impact_Wood": ((360, 240, 360), [
        E("Chips", count=7, life=(0.5, 0.85), color=WOOD, value=(0.6, 1.0), size=(8, 18), radius=10, cone=45, speed=(220, 480), drag=0.3, spin=3.0, curve=HOLD),
        E("Dust", count=5, life=(0.45, 0.7), color=DUST, value=(0.6, 1.0), size=(12, 24), radius=14, cone=60, speed=(60, 150), gravity=(0, 0, -30), drag=3.0, fade=THIN)]),
    "NS_Impact_Stone": ((360, 240, 360), [
        E("Chips", count=7, life=(0.5, 0.85), color=STONE, value=(0.6, 1.0), size=(8, 18), radius=10, cone=45, speed=(220, 480), drag=0.3, spin=3.0, curve=HOLD),
        E("Dust", count=5, life=(0.45, 0.7), color=DUST_STONE, value=(0.6, 1.0), size=(12, 24), radius=14, cone=60, speed=(60, 150), gravity=(0, 0, -30), drag=3.0, fade=THIN)]),
    "NS_Impact_Dirt": ((460, 240, 460), [
        E("Clods", count=9, life=(0.55, 0.95), color=EARTH, value=(0.6, 1.0), size=(10, 22), radius=22, cone=40, speed=(280, 560), drag=0.3, spin=3.0, curve=HOLD),
        E("Dust", count=7, life=(0.55, 0.9), color=DUST_EARTH, value=(0.6, 1.0), size=(14, 32), radius=30, cone=65, speed=(70, 190), gravity=(0, 0, -30), drag=3.0, fade=THIN)]),
    # (its lumps take the building's own colours: Tint its walls', Tint2 its roof's; UVLDestruction::StoneHit)
    "NS_Debris_Burst": ((1100, 500, 950), [
        E("Rubble", count=12, life=(0.95, 1.5), color=STONE, value=(0.6, 1.0), size=(20, 46), radius=60, cone=55, speed=(420, 880), drag=0.25, spin=2.5, curve=HOLD, tint="Tint"),
        E("Roof", count=7, life=(0.9, 1.4), color=ROOF, value=(0.6, 1.0), size=(16, 36), radius=60, cone=50, speed=(380, 800), drag=0.25, spin=2.5, curve=HOLD, tint="Tint2"),
        E("Dust", count=14, life=(1.0, 1.7), color=DUST_STONE, value=(0.55, 1.0), size=(22, 55), radius=110, cone=80, speed=(170, 460), gravity=(0, 0, 10), drag=2.2, fade=THIN)]),
}

# ------------------------------------------------------------------------------------------------------ the editor

_sid = None


def _post(body, sid=None):
    headers = {"Content-Type": "application/json", "Accept": "application/json, text/event-stream"}
    if sid:
        headers["Mcp-Session-Id"] = sid
    req = urllib.request.Request(URL, data=json.dumps(body).encode(), headers=headers, method="POST")
    with urllib.request.urlopen(req, timeout=600) as r:
        raw = r.read().decode("utf-8", "replace")
        if raw.lstrip().startswith(("event:", "data:")):
            data = [line[5:].strip() for line in raw.splitlines() if line.startswith("data:")]
            raw = data[-1] if data else ""
        return r.headers.get("Mcp-Session-Id"), (json.loads(raw) if raw.strip() else None)


class ToolError(Exception):
    pass


def tool(name, **args):
    global _sid
    if not _sid:
        _sid, _ = _post({"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {"protocolVersion": "2025-06-18", "capabilities": {}, "clientInfo": {"name": "build_fx_library", "version": "1"}}})
        _post({"jsonrpc": "2.0", "method": "notifications/initialized"}, _sid)
    for _attempt in range(180):
        _, res = _post({"jsonrpc": "2.0", "id": 2, "method": "tools/call", "params": {"name": "call_tool", "arguments": {"toolset_name": TOOLSET, "tool_name": name, "arguments": args}}}, _sid)
        if res is None:
            return None
        if "error" in res:
            raise ToolError("%s: %s" % (name, json.dumps(res["error"])[:800]))
        r = res.get("result", {})
        text = "\n".join(c.get("text", "") for c in r.get("content", []))
        if r.get("isError") and "slow task" in text:
            time.sleep(1.0)             # (the editor is compiling: the call made no change, so ask again)
            continue
        break
    if r.get("isError"):
        raise ToolError("%s: %s" % (name, text[:800]))
    if "structuredContent" in r:
        return r["structuredContent"].get("returnValue")
    try:
        return json.loads(text).get("returnValue")
    except Exception:
        return text


F = lambda v: {"struct": {"refPath": "/Script/Niagara.NiagaraFloat"}, "value": {"value": float(v)}}
I = lambda v: {"struct": {"refPath": "/Script/Niagara.NiagaraInt32"}, "value": {"value": int(v)}}
B = lambda v: {"struct": {"refPath": "/Script/Niagara.NiagaraBool"}, "value": {"value": -1 if v else 0}}
V3 = lambda x, y, z: {"struct": {"refPath": "/Script/CoreUObject.Vector3f"}, "value": {"x": float(x), "y": float(y), "z": float(z)}}
V2 = lambda x, y: {"struct": {"refPath": "/Script/CoreUObject.Vector2f"}, "value": {"x": float(x), "y": float(y)}}
RGBA = lambda r, g, b, a=1.0: {"struct": {"refPath": "/Script/CoreUObject.LinearColor"}, "value": {"r": float(r), "g": float(g), "b": float(b), "a": float(a)}}


class Emitter:
    def __init__(self, system, name):
        self.system, self.name = system, name

    def ref(self, script=None, module=None, *inputs):
        r = {"system": self.system, "emitterName": self.name}
        if script:
            r["scriptName"] = script
        if module:
            r["moduleName"] = module
        if inputs:
            r["inputNameStack"] = list(inputs)
        return r

    def set(self, script, module, inputs, value):
        inputs = [inputs] if isinstance(inputs, str) else list(inputs)
        return tool("SetStackInputData", stackInputRef=self.ref(script, module, *inputs), inputData=value)

    def enum(self, script, module, name, display):
        ref = self.ref(script, module, name)
        schema = tool("GetStackInputSchema", stackInputRef=ref)
        shown = [e["displayName"] for e in schema.get("enumEntries", [])]
        if display not in shown:
            raise ToolError("%s / %s: no choice %r among %r" % (module, name, display, shown))
        return tool("SetStackInputData", stackInputRef=ref, inputData={"struct": {"refPath": "/Script/NiagaraEditor.NiagaraExt_StackInputData_Enum"},
                                                                         "value": {"enum": schema["type"]["classStructOrEnum"], "displayName": display}})


def curve_json(keys):
    return json.dumps({"Curve": {"keys": [dict(interpMode="RCIM_Linear", tangentMode="RCTM_Auto", tangentWeightMode="RCTWM_WeightedNone", time=float(t), value=float(v),
                                                arriveTangent=0, arriveTangentWeight=0, leaveTangent=0, leaveTangentWeight=0) for t, v in keys]}})


def build_emitter(system, spec):
    top = tool("AddEmitter", system=system, templateEmitter={"refPath": TEMPLATE_EMITTER}, emitterName=spec["name"])
    e = Emitter(system, top["emitterName"])
    EU, PS, PU = "EmitterUpdateScript", "ParticleSpawnScript", "ParticleUpdateScript"
    loop = spec["rate"] > 0
    # ---- how many
    if loop:
        e.enum(EU, "EmitterState", "Loop Behavior", "Infinite")
        tool("RemoveModule", moduleRef=e.ref(EU, "SpawnBurst_Instantaneous"))
        m = tool("AddModule", moduleLocationRef=e.ref(EU), moduleAsset={"refPath": "/Niagara/Modules/Emitter/SpawnRate.SpawnRate"})
        e.set(EU, m["moduleName"], "SpawnRate", F(spec["rate"]))
    else:
        e.set(EU, "SpawnBurst_Instantaneous", "Spawn Count", I(spec["count"]))
    # ---- each cube: its life, its colour, its size
    e.set(PS, "InitializeParticle", "Lifetime Min", F(spec["life"][0]))
    e.set(PS, "InitializeParticle", "Lifetime Max", F(spec["life"][1]))
    if spec["tint"]:
        tool("SetStackInputData", stackInputRef=e.ref(PS, "InitializeParticle", "Color"), inputData={
            "struct": {"refPath": "/Script/NiagaraEditor.NiagaraExt_StackInputData_Linked"},
            "value": {"linkedVariable": {"name": "User." + spec["tint"], "type": {"classStructOrEnum": {"refPath": "/Script/CoreUObject.LinearColor"}, "bIsStatic": False}}}})
    else:
        e.set(PS, "InitializeParticle", "Color", RGBA(*spec["color"]))
    e.set(PS, "InitializeParticle", "AdjustHue", B(spec["hue"] is not None))
    if spec["hue"] is not None:
        e.set(PS, "InitializeParticle", "Hue Shift Range", V2(*spec["hue"]))
    e.set(PS, "InitializeParticle", "AdjustSaturation", B(False))
    e.set(PS, "InitializeParticle", "AdjustAlpha", B(False))
    e.set(PS, "InitializeParticle", "AdjustValue", B(True))
    e.set(PS, "InitializeParticle", "Value Range", V2(*spec["value"]))
    e.set(PS, "InitializeParticle", "Mesh Uniform Scale Min", F(spec["size"][0] / 100.0))
    e.set(PS, "InitializeParticle", "Mesh Uniform Scale Max", F(spec["size"][1] / 100.0))
    e.enum(PS, "InitializeParticle", "Mesh Renderer Array Visibility Mode", "Unset")
    # ---- where it appears
    if spec["radius"] > 0:
        m = tool("AddModule", moduleLocationRef=e.ref(PS), moduleAsset={"refPath": "/Niagara/Modules/Spawn/Location/V2/ShapeLocation.ShapeLocation"})
        e.set(PS, m["moduleName"], "Sphere Radius", F(spec["radius"]))
        if spec["flat"] != 1.0:
            e.set(PS, m["moduleName"], "Non Uniform Scale", V3(1, 1, spec["flat"]))       # (its Scale Mode "Default" takes it)
    # ---- how it is thrown, and what pulls at it
    e.set(PS, "AddVelocity", "Cone Angle", F(spec["cone"]))
    e.set(PS, "AddVelocity", ["Velocity Speed", "Minimum"], F(spec["speed"][0]))
    e.set(PS, "AddVelocity", ["Velocity Speed", "Maximum"], F(spec["speed"][1]))
    e.set(PU, "GravityForce", "Gravity", V3(*spec["gravity"]))
    e.set(PU, "Drag", "Drag", F(spec["drag"]))
    e.set(PU, "UpdateMeshOrientation", "Rotation Rate", F(spec["spin"]))
    # ---- over its life: how much of it is drawn (the material dithers the cube away by the particle's alpha), its size
    tool("SetStackInputData", stackInputRef=e.ref(PU, "ScaleColor", "Scale Alpha", "FloatCurve"),
         inputData={"struct": {"refPath": "/Script/NiagaraEditor.NiagaraExt_StackInputData_DataInterface"}, "value": {"propertyValues": curve_json(spec["fade"])}})
    tool("SetStackInputData", stackInputRef=e.ref(PU, "ScaleMeshSize", "Scale Factor", "Value", "FloatCurve"),
         inputData={"struct": {"refPath": "/Script/NiagaraEditor.NiagaraExt_StackInputData_DataInterface"}, "value": {"propertyValues": curve_json(spec["curve"])}})
    # ---- drawn as the engine's cube in one of the two cube materials
    rr = {"system": system, "emitterName": e.name, "rendererIndex": 0}
    tool("SetRendererData", rendererRef=rr, rendererData={"propertyValues": json.dumps({
        "Meshes": [{"mesh": {"refPath": CUBE}, "scale": {"x": 1, "y": 1, "z": 1}}],
        "bOverrideMaterials": True, "OverrideMaterials": [{"explicitMat": {"refPath": spec["material"]}}]})})
    return e


def build(name):
    half, emitters = SYSTEMS[name]
    system = {"refPath": "%s/%s.%s" % (DIR, name, name)}
    try:
        summary = tool("GetSystemSummary", system=system)
    except ToolError:
        summary = None
    if not summary or not summary.get("systemName"):
        tool("CreateNiagaraSystem", assetName=name, assetPath=DIR, templateSystem={"refPath": TEMPLATE_SYSTEM})
        summary = tool("GetSystemSummary", system=system)
    for em in summary.get("emitters", []):
        tool("RemoveEmitter", emitterRef={"system": system, "emitterName": em["emitterName"]})
    tints = {spec["tint"]: spec["color"] for spec in emitters if spec["tint"]}
    if tints:
        tool("AddUserVariables", system=system, variablesToAdd=[
            {"name": k, "type": {"classStructOrEnum": {"refPath": "/Script/CoreUObject.LinearColor"}, "bIsStatic": False}, "defaultValue": RGBA(*c)} for k, c in tints.items()])
    for spec in emitters:
        build_emitter(system, spec)
    xy, down, up = half
    box = {"min": {"x": -xy, "y": -xy, "z": -down}, "max": {"x": xy, "y": xy, "z": up}, "isValid": True}
    # (a property with an edit condition is set after the switch it depends on, in a call of its own)
    tool("SetSystemData", system=system, systemData={"propertyValues": json.dumps({"bFixedBounds": True, "bOverrideCastShadow": True, "MaxPoolSize": 48, "PoolPrimeSize": 0})})
    tool("SetSystemData", system=system, systemData={"propertyValues": json.dumps({"FixedBounds": box, "bCastShadow": False})})
    state = tool("GetSystemCompileState", system=system)
    issues = tool("GetStackIssues", system=system)
    bad = [i for i in (issues or {}).get("issues", []) if str(i.get("severity", "")).lower() in ("error", "warning")]
    print("%s: %d emitter(s); compile %s%s" % (name, len(emitters), json.dumps(state)[:200], ("; ISSUES " + json.dumps(bad)[:600]) if bad else ""))


def main(argv):
    for name in (argv or list(SYSTEMS)):
        build(name)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
