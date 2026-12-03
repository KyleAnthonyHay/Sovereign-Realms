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
# comes out pure white
DUST = (0.40, 0.36, 0.29)
DUST_STONE = (0.42, 0.41, 0.38)
DUST_EARTH = (0.33, 0.26, 0.18)
SMOKE = (0.21, 0.20, 0.195)
WOOD = (0.30, 0.18, 0.09)
STONE = (0.34, 0.335, 0.32)
EARTH = (0.22, 0.15, 0.09)
FLAME = (1.0, 0.22, 0.02)
FLAME_HOT = (1.0, 0.5, 0.05)
EMBER = (1.0, 0.36, 0.04)

GROW_FADE = [(0.0, 0.45), (0.2, 1.0), (1.0, 0.0)]       # a puff: swells, then shrinks away
SHRINK = [(0.0, 1.0), (1.0, 0.0)]                        # a flame's cube
HOLD = [(0.0, 1.0), (0.7, 1.0), (1.0, 0.0)]              # a chip: whole until it is nearly gone


def E(name, count=0, rate=0.0, life=(0.5, 1.0), color=DUST, value=(0.85, 1.0), hue=None, size=(10, 20), radius=0.0, flat=1.0,
      cone=40.0, speed=(100, 200), gravity=(0, 0, -980), drag=1.0, spin=1.0, curve=GROW_FADE, material=MATT):
    """One emitter: count particles at once, or rate a second for a loop. size and radius in cm, speeds in cm/s.
    value: each cube's brightness, at random in that range; hue: a random shift of its hue (flames). radius: the
    sphere they appear in (flat < 1 squashes it). cone: degrees round +Z. curve: the cube's size over its life."""
    return dict(name=name, count=count, rate=rate, life=life, color=color, value=value, hue=hue, size=size, radius=radius, flat=flat, cone=cone,
                speed=speed, gravity=gravity, drag=drag, spin=spin, curve=curve, material=material)


# name -> (the half size of its fixed bounds in cm (x = y, z down, z up), its emitters)
SYSTEMS = {
    "NS_Dust_Puff": ((300, 100, 360), [
        E("Dust", count=8, life=(0.55, 0.95), color=DUST, size=(22, 48), radius=25, cone=70, speed=(80, 220), gravity=(0, 0, -50), drag=3.0)]),
    "NS_Dust_Burst": ((1400, 150, 800), [
        E("Dust", count=14, life=(1.3, 2.3), color=DUST, size=(50, 110), radius=260, flat=0.2, cone=86, speed=(240, 620), gravity=(0, 0, -25), drag=2.0),
        E("Clods", count=6, life=(0.7, 1.1), color=EARTH, value=(0.7, 1.0), size=(18, 36), radius=200, flat=0.2, cone=50, speed=(340, 680), drag=0.3, spin=2.0, curve=HOLD)]),
    "NS_Smoke_Column": ((500, 100, 1100), [
        E("Smoke", rate=4.0, life=(2.4, 3.4), color=SMOKE, value=(0.7, 1.0), size=(60, 125), radius=40, cone=10, speed=(160, 240), gravity=(45, 14, 25), drag=0.3, spin=0.4)]),
    "NS_Fire_Small": ((220, 80, 340), [
        E("Flames", rate=10, life=(0.35, 0.6), color=FLAME, hue=(-0.015, 0.03), size=(22, 46), radius=30, cone=18, speed=(110, 210), gravity=(0, 0, 150), drag=0.5, curve=SHRINK, material=GLOW)]),
    "NS_Fire_Medium": ((360, 120, 560), [
        E("Flames", rate=13, life=(0.45, 0.8), color=FLAME, hue=(-0.015, 0.03), size=(45, 92), radius=110, flat=0.4, cone=16, speed=(170, 320), gravity=(0, 0, 200), drag=0.5, curve=SHRINK, material=GLOW),
        E("Hot", rate=6, life=(0.3, 0.5), color=FLAME_HOT, size=(24, 46), radius=70, flat=0.4, cone=12, speed=(130, 230), gravity=(0, 0, 170), drag=0.5, curve=SHRINK, material=GLOW)]),
    "NS_Embers": ((500, 100, 900), [
        E("Embers", rate=5, life=(1.2, 2.0), color=EMBER, size=(9, 18), radius=90, cone=24, speed=(180, 360), gravity=(30, 8, 70), drag=0.5, spin=2.0, curve=HOLD, material=GLOW)]),
    "NS_Impact_Wood": ((360, 240, 360), [
        E("Chips", count=7, life=(0.5, 0.85), color=WOOD, value=(0.7, 1.0), size=(10, 22), radius=10, cone=45, speed=(220, 480), drag=0.3, spin=3.0, curve=HOLD),
        E("Dust", count=4, life=(0.45, 0.7), color=DUST, size=(20, 36), radius=14, cone=60, speed=(60, 150), gravity=(0, 0, -40), drag=3.0)]),
    "NS_Impact_Stone": ((360, 240, 360), [
        E("Chips", count=7, life=(0.5, 0.85), color=STONE, value=(0.7, 1.0), size=(10, 22), radius=10, cone=45, speed=(220, 480), drag=0.3, spin=3.0, curve=HOLD),
        E("Dust", count=4, life=(0.45, 0.7), color=DUST_STONE, size=(20, 36), radius=14, cone=60, speed=(60, 150), gravity=(0, 0, -40), drag=3.0)]),
    "NS_Impact_Dirt": ((460, 240, 460), [
        E("Clods", count=9, life=(0.55, 0.95), color=EARTH, value=(0.7, 1.0), size=(14, 28), radius=22, cone=40, speed=(280, 560), drag=0.3, spin=3.0, curve=HOLD),
        E("Dust", count=6, life=(0.55, 0.9), color=DUST_EARTH, size=(26, 50), radius=30, cone=65, speed=(70, 190), gravity=(0, 0, -40), drag=3.0)]),
    "NS_Debris_Burst": ((1100, 500, 950), [
        E("Rubble", count=14, life=(0.95, 1.5), color=STONE, value=(0.65, 1.0), size=(28, 62), radius=60, cone=55, speed=(420, 880), drag=0.25, spin=2.5, curve=HOLD),
        E("Dust", count=12, life=(1.1, 1.8), color=DUST_STONE, size=(60, 120), radius=110, cone=80, speed=(170, 460), gravity=(0, 0, -20), drag=2.2)]),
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
    # ---- over its life: no fading (the material is opaque: the cube shrinks instead)
    e.set(PU, "ScaleColor", "Scale Alpha", F(1.0))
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
