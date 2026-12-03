#!/usr/bin/env python3
"""Builds the Niagara systems of the effects library, /Game/FX/vfx/NS_* (VLFX.h lists them), from the recipes below.

    (the editor closed: delete the NS_*.uasset files that are to be built again. A system is only ever made where
     there is none: one emptied or deleted and made again at its path in one editor session is saved broken)
    Tools/.venv/Scripts/python -I Tools/fx/build_fx_library.py [NS_Dust_Puff ...]     (without names: all of them)

It drives the engine's Niagara toolset over the editor's MCP server, so the editor must be open on the project and
started with  -EnablePlugins=NiagaraToolsets  (UE_MCP_URL if the server is not on http://127.0.0.1:8000/mcp). The
materials must exist (Tools/ue/build_fx_materials.py). Afterwards save each system, close the editor, and load each in a
process of its own (UnrealEditor-Cmd -run=pythonscript -nullrhi) to prove it loads.

THE LOOK (the owner, 2026-12-03, second word: "the niagara effects dont have to be blocky they can look more realistic";
still restrained: a building's fire is a few licking sheets of flame, smoke and some sparks, not a fireball):
  what is gas     flame, smoke, dust: soft camera-facing sprites that play a flipbook over their life (S(...): the
                  engine's template emitter "OmnidirectionalBurst", only its inputs set; M_FX_Fire, M_FX_Smoke)
  sparks, embers  tiny bright sprites stretched along their velocity (M_FX_Spark), with drag and a little lift
  what is solid   chips, clods, rubble: still small cubes (E(...): "UpwardMeshBurst" with the engine's cube, M_FX_Cube);
                  that is the art style
A looping emitter is its burst again every so often (EmitterState: Loop Behavior Infinite), so no module is ever
added or taken out of a template's stack: only inputs are set. A new effect of the game should be a recipe here.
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
TEMPLATE_SPRITES = "/Niagara/DefaultAssets/Templates/Emitters/OmnidirectionalBurst.OmnidirectionalBurst"
LIB = "/Game/FX/vfx"
MATT, GLOW = LIB + "/M_FX_Cube.M_FX_Cube", LIB + "/M_FX_CubeGlow.M_FX_CubeGlow"
FIRE, FIRE_TORCH = LIB + "/M_FX_Fire.M_FX_Fire", LIB + "/MI_FX_Fire_Torch.MI_FX_Fire_Torch"
SMOKE_MAT, SMOKE_FIRE, SPARK = LIB + "/M_FX_Smoke.M_FX_Smoke", LIB + "/MI_FX_Smoke_Fire.MI_FX_Smoke_Fire", LIB + "/M_FX_Spark.M_FX_Spark"

# colours (linear). The cubes' are dark on purpose: the maps are exposed for their dark textures, and a cube of albedo
# 0.7 in the sun comes out pure white. The sprites are unlit: their colour is what is seen (times the puff's shading)
WOOD = (0.30, 0.18, 0.09)
STONE = (0.34, 0.335, 0.32)
ROOF = (0.10, 0.20, 0.07)               # the green tiles
EARTH = (0.22, 0.15, 0.09)
# (the maps are exposed for their dark textures: an unlit 0.5 comes out white, so these are low)
DUST = (0.17, 0.14, 0.105)              # warm tan
DUST_STONE = (0.17, 0.165, 0.15)
DUST_EARTH = (0.13, 0.10, 0.065)
SOOT = (0.03, 0.028, 0.027)             # a fire's smoke: dark, sooty
DAMAGE = (0.05, 0.048, 0.047)           # a damaged building's: dark grey
HEARTH = (0.21, 0.21, 0.22)             # a chimney's: pale, thin
WHITE = (1.0, 1.0, 1.0)
EMBER = (4.0, 1.5, 0.22)                # (additive: what a spark gives off)
FIREFLY = (2.4, 3.9, 0.7)

# a cube's size over its life
HOLD = [(0.0, 1.0), (0.7, 1.0), (1.0, 0.0)]              # a chip: whole until it is nearly gone
SOLID = [(0.0, 1.0), (1.0, 1.0)]
# a sprite's size over its life
SWELL = [(0.0, 0.45), (0.25, 0.85), (1.0, 1.5)]          # dust: bursts out, goes on spreading as it thins
BILLOW = [(0.0, 0.4), (0.3, 0.9), (1.0, 2.2)]            # smoke: grows all the way up
LICK = [(0.0, 0.7), (0.5, 1.0), (1.0, 1.15)]             # a flame
# how much of it is seen over its life
THIN = [(0.0, 0.0), (0.06, 0.52), (0.35, 0.36), (1.0, 0.0)]       # dust
LAZY = [(0.0, 0.0), (0.15, 0.30), (0.5, 0.18), (1.0, 0.0)]        # a chimney's smoke: hardly there
WISP = [(0.0, 0.0), (0.12, 0.8), (0.5, 0.5), (1.0, 0.0)]        # smoke: thinner the higher it is
BURN = [(0.0, 0.0), (0.08, 1.0), (0.75, 1.0), (1.0, 0.0)]         # a flame (the flipbook kindles and dies by itself)
GLINT = [(0.0, 1.0), (0.5, 1.0), (1.0, 0.0)]                      # a spark


def E(name, count=0, rate=0.0, life=(0.5, 1.0), color=STONE, value=(0.85, 1.0), hue=None, size=(10, 20), radius=0.0, flat=1.0,
      cone=40.0, speed=(100, 200), gravity=(0, 0, -980), drag=1.0, spin=1.0, curve=HOLD, fade=SOLID, material=MATT, tint=None):
    """One emitter of CUBES (what is solid): count at once, or rate a second for a loop. size and radius in cm, speeds
    in cm/s. value: each cube's brightness, at random in that range; hue: a random shift of its hue. radius: the
    sphere they appear in (flat < 1 squashes it). cone: degrees round +Z. curve: the cube's size over its life; fade:
    how much of it is drawn over its life. tint: the system's user colour ("Tint", "Tint2") the cubes take in place of
    color (color is then what it is until the game sets it: UVLFX::BurstTinted)."""
    return dict(kind="cube", name=name, count=count, rate=rate, life=life, color=color, value=value, hue=hue, size=size, radius=radius, flat=flat, cone=cone,
                speed=speed, gravity=gravity, drag=drag, spin=spin, curve=curve, fade=fade, material=material, tint=tint)


def S(name, material, count=0, rate=0.0, life=(0.5, 1.0), color=WHITE, value=None, size=(40, 80), stretch=None, radius=0.0, flat=1.0,
      cone=40.0, speed=(100, 200), gravity=(0, 0, 0), drag=1.0, grow=SWELL, fade=THIN, turn=True, flip=False, each=1, scaled=False):
    """One emitter of SPRITES (what is gas, and sparks): count at once, or rate a second for a loop (`each` at a time).
    size: the sprite's side in cm, least and most; stretch (width, length least, length most): a spark, drawn along its
    velocity. turn: each sprite turned at random (not a flame: it stands up); flip: mirrored at random. grow: its
    size over its life; fade: its alpha over its life (a flame's heat, a puff's density). scaled: its size and speed
    are times the system's User.Scale (1 unless the game sets it: UVLFX::StartLoop; a big building's smoke)."""
    return dict(kind="sprite", name=name, material=material, count=count, rate=rate, life=life, color=color, value=value, size=size, stretch=stretch, radius=radius,
                flat=flat, cone=cone, speed=speed, gravity=gravity, drag=drag, grow=grow, fade=fade, turn=turn, flip=flip, each=each, scaled=scaled)


def sparks(rate, radius, speed, width=3.0, length=(9, 20), life=(0.8, 1.6), cone=26):
    """Fine sparks thrown up off a fire: bright streaks that slow in the air, drift with it and go out."""
    return S("Sparks", SPARK, rate=rate, life=life, color=EMBER, value=(0.5, 1.0), stretch=(width, length[0], length[1]), radius=radius, cone=cone,
             speed=(speed, speed * 2.2), gravity=(35, 12, 55), drag=0.9, grow=SOLID, fade=GLINT, turn=False)


def flames(size, radius, speed, rate, spark_rate, material=FIRE, life=(0.7, 1.1), spark=None):
    """A fire: sheets of flame licking up (each a sprite that plays the lick's flipbook), smaller hotter ones inside,
    sparks."""
    s0, s1 = size
    out = [
        S("Flames", material, rate=rate, life=life, size=(s0, s1), radius=radius, flat=0.35, cone=9, speed=(speed * 0.5, speed), gravity=(0, 0, speed * 0.9), drag=0.5,
          grow=LICK, fade=BURN, turn=False, flip=True),
        S("Core", material, rate=rate * 0.7, life=(life[0] * 0.6, life[1] * 0.65), size=(s0 * 0.55, s1 * 0.6), radius=radius * 0.5, flat=0.35, cone=7,
          speed=(speed * 0.3, speed * 0.6), gravity=(0, 0, speed * 0.6), drag=0.5, grow=LICK, fade=BURN, turn=False, flip=True)]
    if spark_rate > 0:
        out.append(spark or sparks(spark_rate, radius * 0.7, speed * 1.6))
    return out


def dust(count, size, life, radius, speed, color=DUST, flat=1.0, cone=75, lift=-20, drag=2.6, name="Dust"):
    return S(name, SMOKE_MAT, count=count, life=life, color=color, value=(0.8, 1.0), size=size, radius=radius, flat=flat, cone=cone, speed=speed, gravity=(0, 0, lift),
             drag=drag, grow=SWELL, fade=THIN)


# name -> (the half size of its fixed bounds in cm (x = y, z down, z up), its emitters)
SYSTEMS = {
    "NS_Dust_Puff": ((300, 100, 360), [
        dust(5, (45, 85), (0.7, 1.2), 22, (50, 150))]),
    "NS_Dust_Burst": ((1500, 150, 900), [
        dust(12, (150, 270), (1.6, 2.8), 240, (240, 600), flat=0.15, cone=88, lift=22, drag=2.4),
        dust(5, (90, 160), (1.0, 1.7), 160, (120, 380), flat=0.3, cone=60, lift=60, drag=2.0, name="Rising"),
        E("Clods", count=6, life=(0.6, 1.0), color=EARTH, value=(0.7, 1.0), size=(10, 22), radius=200, flat=0.2, cone=50, speed=(340, 680), drag=0.3, spin=2.0, curve=HOLD)]),
    "NS_Smoke_Column": ((700, 150, 1500), [
        S("Smoke", SMOKE_MAT, rate=4.5, life=(3.0, 4.4), color=DAMAGE, value=(0.7, 1.0), size=(150, 240), radius=35, cone=14, speed=(150, 240), gravity=(60, 18, 34),
          drag=0.35, grow=BILLOW, fade=WISP, scaled=True)]),
    "NS_Fire_Small": ((260, 100, 420), flames(size=(115, 170), radius=34, speed=60, rate=7.0, spark_rate=2.0, life=(0.65, 0.95))),
    "NS_Fire_Medium": ((420, 140, 700), flames(size=(200, 285), radius=85, speed=85, rate=10.0, spark_rate=6.0, life=(0.8, 1.2)) + [
        S("Soot", SMOKE_FIRE, rate=2.2, life=(1.6, 2.4), color=SOOT, value=(0.7, 1.0), size=(110, 170), radius=45, cone=14, speed=(140, 220), gravity=(50, 15, 60),
          drag=0.4, grow=BILLOW, fade=WISP)]),
    "NS_Embers": ((600, 100, 1100), [
        sparks(6.0, 90, 200, life=(1.2, 2.2), cone=24),
        S("Embers", SPARK, rate=3.0, life=(1.6, 2.8), color=EMBER, value=(0.4, 1.0), size=(5, 9), radius=110, cone=30, speed=(90, 220), gravity=(40, 14, 45), drag=0.7,
          grow=SOLID, fade=GLINT, turn=False)]),
    "NS_Impact_Wood": ((360, 240, 360), [
        E("Chips", count=7, life=(0.5, 0.85), color=WOOD, value=(0.6, 1.0), size=(8, 18), radius=10, cone=45, speed=(220, 480), drag=0.3, spin=3.0, curve=HOLD),
        dust(3, (40, 70), (0.5, 0.85), 12, (50, 140))]),
    "NS_Impact_Stone": ((360, 240, 360), [
        E("Chips", count=7, life=(0.5, 0.85), color=STONE, value=(0.6, 1.0), size=(8, 18), radius=10, cone=45, speed=(220, 480), drag=0.3, spin=3.0, curve=HOLD),
        dust(3, (40, 70), (0.5, 0.85), 12, (50, 140), color=DUST_STONE)]),
    "NS_Impact_Dirt": ((460, 240, 460), [
        E("Clods", count=9, life=(0.55, 0.95), color=EARTH, value=(0.6, 1.0), size=(10, 22), radius=22, cone=40, speed=(280, 560), drag=0.3, spin=3.0, curve=HOLD),
        dust(5, (70, 120), (0.7, 1.2), 28, (70, 200), color=DUST_EARTH, cone=65)]),
    # (its lumps take the building's own colours: Tint its walls', Tint2 its roof's; UVLDestruction::StoneHit)
    "NS_Debris_Burst": ((1100, 500, 950), [
        E("Rubble", count=12, life=(0.95, 1.5), color=STONE, value=(0.6, 1.0), size=(20, 46), radius=60, cone=55, speed=(420, 880), drag=0.25, spin=2.5, curve=HOLD, tint="Tint"),
        E("Roof", count=7, life=(0.9, 1.4), color=ROOF, value=(0.6, 1.0), size=(16, 36), radius=60, cone=50, speed=(380, 800), drag=0.25, spin=2.5, curve=HOLD, tint="Tint2"),
        dust(7, (100, 180), (1.2, 2.0), 100, (160, 440), color=DUST_STONE, cone=80, lift=14, drag=2.2)]),
    # the everyday smoke of a chimney (AVLAmbience: only where a building has one): light, thin, lazy, leaning with the wind
    "NS_Chimney_Smoke": ((500, 120, 700), [
        S("Smoke", SMOKE_MAT, rate=1.5, life=(3.6, 5.0), color=HEARTH, value=(0.8, 1.0), size=(50, 85), radius=8, cone=10, speed=(45, 80), gravity=(-30, 20, 6),
          drag=0.25, grow=BILLOW, fade=LAZY)]),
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
X = lambda code: {"struct": {"refPath": "/Script/NiagaraEditor.NiagaraExt_StackInputData_HlslExpression"}, "value": {"hlslExpression": code}}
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


def loop(e, spec):
    """How many: count at once; or, a loop, `each` again every each / rate seconds (the template's own burst)."""
    EU = "EmitterUpdateScript"
    if spec["rate"] > 0:
        each = spec.get("each", 1)
        e.enum(EU, "EmitterState", "Loop Behavior", "Infinite")
        e.set(EU, "EmitterState", "Loop Duration", F(each / float(spec["rate"])))
        e.set(EU, "SpawnBurst_Instantaneous", "Spawn Count", I(each))
    else:
        e.set(EU, "SpawnBurst_Instantaneous", "Spawn Count", I(spec["count"]))


def curve_input(e, script, module, chain, keys):
    tool("SetStackInputData", stackInputRef=e.ref(script, module, *chain),
         inputData={"struct": {"refPath": "/Script/NiagaraEditor.NiagaraExt_StackInputData_DataInterface"}, "value": {"propertyValues": curve_json(keys)}})


def build_sprites(system, spec):
    top = tool("AddEmitter", system=system, templateEmitter={"refPath": TEMPLATE_SPRITES}, emitterName=spec["name"])
    e = Emitter(system, top["emitterName"])
    EU, PS, PU = "EmitterUpdateScript", "ParticleSpawnScript", "ParticleUpdateScript"
    loop(e, spec)
    # ---- each sprite: its life, its colour, its size
    e.set(PS, "InitializeParticle", "Lifetime Min", F(spec["life"][0]))
    e.set(PS, "InitializeParticle", "Lifetime Max", F(spec["life"][1]))
    e.set(PS, "InitializeParticle", "Color", RGBA(*spec["color"]))
    if spec["value"] is not None:
        e.enum(PS, "InitializeParticle", "Color Mode", "Random Hue/Saturation/Value")
        e.set(PS, "InitializeParticle", "AdjustHue", B(False))
        e.set(PS, "InitializeParticle", "AdjustSaturation", B(False))
        e.set(PS, "InitializeParticle", "AdjustAlpha", B(False))
        e.set(PS, "InitializeParticle", "AdjustValue", B(True))
        e.set(PS, "InitializeParticle", "Value Range", V2(*spec["value"]))
    if spec["stretch"]:
        w, l0, l1 = spec["stretch"]
        e.enum(PS, "InitializeParticle", "Sprite Size Mode", "Random Non-Uniform")
        e.set(PS, "InitializeParticle", "Sprite Size Min", V2(w, l0))
        e.set(PS, "InitializeParticle", "Sprite Size Max", V2(w, l1))
    elif spec["scaled"]:
        e.set(PS, "InitializeParticle", "Uniform Sprite Size Min", X("%.1f * User.Scale" % spec["size"][0]))
        e.set(PS, "InitializeParticle", "Uniform Sprite Size Max", X("%.1f * User.Scale" % spec["size"][1]))
    else:
        e.set(PS, "InitializeParticle", "Uniform Sprite Size Min", F(spec["size"][0]))
        e.set(PS, "InitializeParticle", "Uniform Sprite Size Max", F(spec["size"][1]))
    if not spec["turn"]:
        e.enum(PS, "InitializeParticle", "Sprite Rotation Mode", "Unset")
    if spec["flip"]:
        e.enum(PS, "InitializeParticle", "Sprite UV Mode", "Random X")
    # ---- where it appears, how it is thrown, what pulls at it
    e.set(PS, "ShapeLocation", "Sphere Radius", F(max(spec["radius"], 0.1)))
    if spec["flat"] != 1.0:
        e.set(PS, "ShapeLocation", "Non Uniform Scale", V3(1, 1, spec["flat"]))
    e.enum(PS, "AddVelocity", "Velocity Mode", "In Cone")
    e.set(PS, "AddVelocity", "Cone Axis", V3(0, 0, 1))
    e.set(PS, "AddVelocity", "Cone Angle", F(spec["cone"]))
    if spec["scaled"]:
        e.set(PS, "AddVelocity", ["Velocity Speed", "Minimum"], X("%.1f * User.Scale" % spec["speed"][0]))
        e.set(PS, "AddVelocity", ["Velocity Speed", "Maximum"], X("%.1f * User.Scale" % spec["speed"][1]))
    else:
        e.set(PS, "AddVelocity", ["Velocity Speed", "Minimum"], F(spec["speed"][0]))
        e.set(PS, "AddVelocity", ["Velocity Speed", "Maximum"], F(spec["speed"][1]))
    e.set(PU, "GravityForce", "Gravity", V3(*spec["gravity"]))
    e.set(PU, "Drag", "Drag", F(spec["drag"]))
    # ---- over its life: its alpha, its size
    curve_input(e, PU, "ScaleColor", ["Scale Alpha", "FloatCurve"], spec["fade"])
    curve_input(e, PU, "ScaleSpriteSize", ["Scale Factor", "Value", "FloatCurve"], spec["grow"])
    # ---- drawn with one of the soft materials; a spark along its velocity
    props = {"Material": {"refPath": spec["material"]}, "bCastShadows": False, "SortMode": "ViewDepth" if spec["material"] in (SMOKE_MAT, SMOKE_FIRE) else "None"}
    if spec["stretch"]:
        props["Alignment"] = "VelocityAligned"
    tool("SetRendererData", rendererRef={"system": system, "emitterName": e.name, "rendererIndex": 0}, rendererData={"propertyValues": json.dumps(props)})
    return e


def build_emitter(system, spec):
    if spec.get("kind") == "sprite":
        return build_sprites(system, spec)
    top = tool("AddEmitter", system=system, templateEmitter={"refPath": TEMPLATE_EMITTER}, emitterName=spec["name"])
    e = Emitter(system, top["emitterName"])
    EU, PS, PU = "EmitterUpdateScript", "ParticleSpawnScript", "ParticleUpdateScript"
    loop(e, spec)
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
    if summary and summary.get("systemName"):
        # A system DELETED and made again at the same path in one editor session is saved broken (found on 5.9,
        # 2026-12-03: whatever loads the file crashes), so an old one's file is deleted with the editor closed. One
        # that this session made may be emptied and built again (VL_FX_REBUILD=1: a recipe that failed half way).
        if not os.environ.get("VL_FX_REBUILD"):
            raise ToolError("%s exists: close the editor, delete its .uasset, open the editor and run this again" % name)
    else:
        tool("CreateNiagaraSystem", assetName=name, assetPath=DIR, templateSystem={"refPath": TEMPLATE_SYSTEM})
        summary = tool("GetSystemSummary", system=system)
    for em in summary.get("emitters", []):
        tool("RemoveEmitter", emitterRef={"system": system, "emitterName": em["emitterName"]})
    if any(spec.get("scaled") for spec in emitters):
        tool("AddUserVariables", system=system, variablesToAdd=[
            {"name": "Scale", "type": {"classStructOrEnum": {"refPath": "/Script/Niagara.NiagaraFloat"}, "bIsStatic": False}, "defaultValue": F(1.0)}])
    tints = {spec["tint"]: spec["color"] for spec in emitters if spec.get("tint")}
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
    bad = 0
    for name in (argv or list(SYSTEMS)):
        try:
            build(name)
        except ToolError as ex:
            bad += 1
            print("%s: FAILED %s" % (name, ex))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
