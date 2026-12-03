"""The water's Niagara effects, /Game/FX/water (run inside the editor; it must have the NiagaraToolsets plugin on:

    UnrealEditor.exe <project> -EnablePlugins=NiagaraToolsets
    python Tools/ue_py.py Tools/ue/build_water_fx.py

Everything is made by this script (nothing is edited by hand), with the engine's own Niagara editing calls
(NiagaraToolset_System, through unreal.ToolsetRegistry.execute_tool), from the engine's UpwardMeshBurst emitter:

  M_WaterFX            the particles' material: opaque, lit, the particle's colour, a little glow. Nothing fades:
                       a particle shrinks away (the voxel look: chunky cubes, short lives).
  FXT_Water            the effect type of every system here: culled beyond 160 m, out of view, 48 instances at most
                       (24 of one system); UVLWaterFX (VLWaterFX.*) caps and pools them besides.
  NS_Water_Wake        a ship under way: spray thrown out to both sides of the bow and flat squares of foam left
                       lying astern. User.Rate (spray cubes a second each side), User.FoamRate, User.Throw (cm/s),
                       User.Length (cm from the stem, where it is put, to the stern) and User.HalfBeam.
  NS_Water_BowSpray    one burst over the bow as it meets a swell.
  NS_Water_Splash      a cannonball in the water, a mast coming down: a column of cubes and a ring of foam.
  NS_Water_SplashBig   a hull going under.
  NS_Water_SplashSmall a gangplank laid, a step into the water.
  NS_Water_Wade        a unit wading: a few small cubes kicked up and a ripple square or two. User.Rate.
  NS_Water_Sink        a hull sinking: bubbles and foam welling up over its length. User.Rate, User.HalfLength,
                       User.HalfBeam.

PARTS = ["material", "type", "systems"] (all by default); ONLY = ["NS_Water_Wake", ...] for some systems.
"""
import json

import unreal

DIR = "/Game/FX/water"
eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
TS = "NiagaraToolsets.NiagaraToolset_System"
CUBE = "/Engine/BasicShapes/Cube.Cube"
FLOAT = "/Script/Niagara.NiagaraFloat"
FOAM = (0.93, 0.97, 1.0)
SPRAY = (0.80, 0.91, 1.0)


def nt(tool, **args):
    r = unreal.ToolsetRegistry.execute_tool(TS, tool, json.dumps(args))
    err = str(r.get_editor_property("error"))
    if err:
        raise RuntimeError("%s: %s" % (tool, err[:700]))
    v = r.get_editor_property("value")
    try:
        return json.loads(v).get("returnValue")
    except Exception:
        return v


def ref(system, emitter="", script="", module="", inputs=None, renderer=-1):
    return {"system": {"refPath": system}, "emitterName": emitter, "scriptName": script, "moduleName": module, "rendererIndex": renderer,
            "inputNameStack": inputs or []}


def val(kind, v):
    if kind == "f":
        return {"struct": {"refPath": FLOAT}, "value": {"value": float(v)}}
    if kind == "i":
        return {"struct": {"refPath": "/Script/Niagara.NiagaraInt32"}, "value": {"value": int(v)}}
    if kind == "b":
        return {"struct": {"refPath": "/Script/Niagara.NiagaraBool"}, "value": {"value": -1 if v else 0}}
    if kind == "v":
        return {"struct": {"refPath": "/Script/CoreUObject.Vector3f"}, "value": {"x": float(v[0]), "y": float(v[1]), "z": float(v[2])}}
    if kind == "c":
        return {"struct": {"refPath": "/Script/CoreUObject.LinearColor"}, "value": {"r": v[0], "g": v[1], "b": v[2], "a": 1.0}}
    if kind == "user":      # a float user parameter
        return {"struct": {"refPath": "/Script/NiagaraEditor.NiagaraExt_StackInputData_Linked"},
                "value": {"linkedVariable": {"name": "User." + v, "type": {"classStructOrEnum": {"refPath": FLOAT}}}}}
    if kind == "dyn":
        return {"struct": {"refPath": "/Script/NiagaraEditor.NiagaraExt_StackInputData_DynamicInput"}, "value": {"dynamicInputAsset": {"refPath": v}}}
    raise ValueError(kind)


class Emitter:
    SPAWN, UPDATE, ESTATE = "ParticleSpawnScript", "ParticleUpdateScript", "EmitterUpdateScript"

    def __init__(self, system, name):
        self.sys, self.name = system, name
        nt("AddEmitter", system={"refPath": system}, templateEmitter={"refPath": "/Niagara/DefaultAssets/Templates/Emitters/UpwardMeshBurst.UpwardMeshBurst"},
           emitterName=name)

    def set(self, script, module, names, kind, v):
        nt("SetStackInputData", stackInputRef=ref(self.sys, self.name, script, module, names if isinstance(names, list) else [names]), inputData=val(kind, v))

    def enum(self, script, module, name, display):
        """An enum input by the name the editor shows (the assets' own names are NewEnumerator<n>)."""
        r = ref(self.sys, self.name, script, module, [name])
        now = nt("GetStackInputData", stackInputRef=r)
        e = now["value"]["enum"]["refPath"]
        if now["value"].get("displayName") == display:
            return
        prefix = now["value"]["enumName"].split("::")[0]
        for n in range(12):
            cand = "%s::NewEnumerator%d" % (prefix, n) if "NewEnumerator" in now["value"]["enumName"] else "%s::%s" % (prefix, display)
            try:
                got = nt("SetStackInputData", stackInputRef=r, inputData={"struct": {"refPath": "/Script/NiagaraEditor.NiagaraExt_StackInputData_Enum"},
                                                                         "value": {"enum": {"refPath": e}, "enumName": cand, "displayName": display}})
            except RuntimeError:
                continue
            if got and got.get("value", {}).get("displayName") == display:
                return
        nt("SetStackInputData", stackInputRef=r, inputData=now)
        raise RuntimeError("%s.%s: no enum value shown as '%s'" % (module, name, display))

    def remove(self, script, module):
        nt("RemoveModule", moduleToRemove=ref(self.sys, self.name, script, module))

    # ---- what the effects here are made of
    def look(self, colour, size, life, flat=1.0, shadows=False):
        """Cubes of that colour, size (cm, least and most) and life (s); flat < 1: a slab that lies on the water."""
        S = self.SPAWN
        self.enum(S, "InitializeParticle", "Color Mode", "Direct Set")
        self.set(S, "InitializeParticle", "Color", "c", colour)
        self.set(S, "InitializeParticle", "Lifetime Min", "f", life[0])
        self.set(S, "InitializeParticle", "Lifetime Max", "f", life[1])
        self.set(S, "InitializeParticle", "Mesh Uniform Scale Min", "f", size[0] / 100.0)
        self.set(S, "InitializeParticle", "Mesh Uniform Scale Max", "f", size[1] / 100.0)
        data = json.loads(nt("GetRendererData", rendererRef=ref(self.sys, self.name, renderer=0))["propertyValues"])
        mesh = data["Meshes"][0]
        mesh["mesh"] = {"refPath": CUBE}
        mesh["scale"] = {"x": 1.0, "y": 1.0, "z": flat}
        data["Meshes"] = [mesh]
        data["OverrideMaterials"] = [dict(data["OverrideMaterials"][0], explicitMat={"refPath": DIR + "/M_WaterFX.M_WaterFX"})]
        data["bOverrideMaterials"] = True
        data["bCastShadows"] = shadows
        nt("SetRendererData", renderer=ref(self.sys, self.name, renderer=0), rendererData={"propertyValues": json.dumps(data)})
        # it swells a little as it leaves and shrinks to nothing at its end (nothing here is translucent)
        chain = [self.UPDATE, "ScaleMeshSize", ["Scale Factor", "Value", "FloatCurve"]]
        now = nt("GetStackInputData", stackInputRef=ref(self.sys, self.name, *chain))
        di = json.loads(now["value"]["propertyValues"])
        key = dict(di["Curve"]["keys"][-1], interpMode="RCIM_Linear")
        di["Curve"]["keys"] = [dict(key, time=t, value=v) for t, v in ((0.0, 0.55), (0.12, 1.0), (0.6, 1.0), (1.0, 0.0))]
        now["value"]["propertyValues"] = json.dumps(di)
        nt("SetStackInputData", stackInputRef=ref(self.sys, self.name, *chain), inputData=now)

    def throw(self, axis, angle, speed, gravity=-980.0, drag=1.0, user_max=None):
        """Thrown within a cone (the emitter's own axes: X ahead, Y to starboard), at speed[0]..speed[1] cm/s."""
        S = self.SPAWN
        self.set(S, "AddVelocity", "Cone Axis", "v", axis)
        self.set(S, "AddVelocity", "Cone Angle", "f", angle)
        self.set(S, "AddVelocity", ["Velocity Speed", "Minimum"], "f", speed[0])
        if user_max:
            self.set(S, "AddVelocity", ["Velocity Speed", "Maximum"], "user", user_max)
        else:
            self.set(S, "AddVelocity", ["Velocity Speed", "Maximum"], "f", speed[1])
        self.set(self.UPDATE, "GravityForce", "Gravity", "v", (0.0, 0.0, gravity))
        self.set(self.UPDATE, "Drag", "Drag", "f", drag)

    def lying(self):
        """It lies where it is put: no throw, no fall, no tumbling (foam on the water)."""
        self.remove(self.SPAWN, "AddVelocity")
        self.remove(self.UPDATE, "GravityForce")
        self.remove(self.UPDATE, "UpdateMeshOrientation")
        self.remove(self.SPAWN, "InitialMeshOrientation")

    def spread(self, lo, hi, space="Local"):
        """Where each is put: anywhere in a box round the emitter (its own axes)."""
        S = self.SPAWN
        self.set(S, "InitializeParticle", "UsePositionOffset", "b", True)
        self.set(S, "InitializeParticle", "Position Offset", "dyn", "/Niagara/DynamicInputs/UniformRange/V2/RandomRangeVector.RandomRangeVector")
        for name, v in (("Minimum", lo), ("Maximum", hi)):
            if isinstance(v, str):
                # (a box whose size is a user parameter: its corner by an expression)
                nt("SetStackInputData", stackInputRef=ref(self.sys, self.name, S, "InitializeParticle", ["Position Offset", name]),
                   inputData={"struct": {"refPath": "/Script/NiagaraEditor.NiagaraExt_StackInputData_HlslExpression"}, "value": {"hlslExpression": v}})
            else:
                self.set(S, "InitializeParticle", ["Position Offset", name], "v", v)
        self.enum(S, "InitializeParticle", "Position Offset Coordinate Space", space)

    def burst(self, count):
        self.set(self.ESTATE, "SpawnBurst_Instantaneous", "Spawn Count", "i", count)

    def rate(self, user):
        """A steady stream, as many a second as the user parameter says (0: none); it runs until it is switched off."""
        self.remove(self.ESTATE, "SpawnBurst_Instantaneous")
        nt("AddModule", moduleLocationRef=ref(self.sys, self.name, self.ESTATE), moduleAsset={"refPath": "/Niagara/Modules/Emitter/SpawnRate.SpawnRate"})
        self.set(self.ESTATE, "SpawnRate", "SpawnRate", "user", user)
        self.enum(self.ESTATE, "EmitterState", "Loop Behavior", "Infinite")


def system(name, users=()):
    path = "%s/%s" % (DIR, name)
    if eal.does_asset_exist(path):
        eal.delete_asset(path)
    nt("CreateNiagaraSystem", assetName=name, assetPath=DIR, templateSystem={"refPath": "/Niagara/DefaultAssets/DefaultSystem.DefaultSystem"})
    full = "%s.%s" % (path, name)
    for e in nt("GetSystemSummary", system={"refPath": full})["emitters"]:
        nt("RemoveEmitter", emitterToRemove=ref(full, e["emitterName"]))
    if users:
        nt("AddUserVariables", system={"refPath": full}, variablesToAdd=[
            {"name": n, "description": d, "type": {"classStructOrEnum": {"refPath": FLOAT}}, "defaultValue": val("f", v)} for n, v, d in users])
    return full


def finish(full):
    asset = unreal.load_asset(full)
    fxt = unreal.load_asset(DIR + "/FXT_Water")
    if fxt:
        asset.set_editor_property("effect_type", fxt)
    state = nt("GetSystemCompileState", system={"refPath": full})
    issues = nt("GetStackIssues", system={"refPath": full})
    eal.save_loaded_asset(asset, False)
    bad = [i for i in (issues or {}).get("issues", []) if "rror" in str(i.get("severity", ""))]
    print("%s: %s%s" % (full.split(".")[-1], json.dumps(state)[:160], "  ISSUES %s" % json.dumps(bad)[:900] if bad else ""))


def material():
    path = DIR + "/M_WaterFX"
    if eal.does_asset_exist(path):
        mat = eal.load_asset(path)
        mel.delete_all_material_expressions(mat)
    else:
        mat = tools.create_asset("M_WaterFX", DIR, unreal.Material, unreal.MaterialFactoryNew())
    pc = mel.create_material_expression(mat, unreal.MaterialExpressionParticleColor, -600, 0)
    glow = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -600, 250)
    glow.set_editor_property("parameter_name", "Glow")
    glow.set_editor_property("default_value", 0.18)
    mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -300, 200)
    mel.connect_material_expressions(pc, "", mul, "A")
    mel.connect_material_expressions(glow, "", mul, "B")
    rough = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -300, 400)
    rough.set_editor_property("r", 0.7)
    mel.connect_material_property(pc, "", unreal.MaterialProperty.MP_BASE_COLOR)
    mel.connect_material_property(mul, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.set_material_usage(mat, unreal.MaterialUsage.MATUSAGE_NIAGARA_MESH_PARTICLES)
    mel.recompile_material(mat)
    eal.save_loaded_asset(mat, False)
    print("M_WaterFX built")


def effect_type():
    path = DIR + "/FXT_Water"
    fxt = eal.load_asset(path) if eal.does_asset_exist(path) else tools.create_asset("FXT_Water", DIR, unreal.NiagaraEffectType, unreal.NiagaraEffectTypeFactoryNew())
    s = unreal.NiagaraSystemScalabilitySettings()
    s.set_editor_property("cull_by_distance", True)
    s.set_editor_property("max_distance", 16000.0)
    s.set_editor_property("cull_max_instance_count", True)
    s.set_editor_property("max_instances", 48)
    s.set_editor_property("cull_per_system_max_instance_count", True)
    s.set_editor_property("max_system_instances", 24)
    vis = s.get_editor_property("visibility_culling")
    vis.set_editor_property("cull_when_not_rendered", True)
    vis.set_editor_property("cull_by_view_frustum", True)
    vis.set_editor_property("max_time_outside_view_frustum", 1.0)
    vis.set_editor_property("max_time_without_render", 1.0)
    s.set_editor_property("visibility_culling", vis)
    arr = fxt.get_editor_property("system_scalability_settings")
    arr.set_editor_property("settings", [s])
    fxt.set_editor_property("system_scalability_settings", arr)
    fxt.set_editor_property("update_frequency", unreal.NiagaraScalabilityUpdateFrequency.MEDIUM)
    fxt.set_editor_property("cull_reaction", unreal.NiagaraCullReaction.DEACTIVATE_RESUME)
    eal.save_loaded_asset(fxt, False)
    print("FXT_Water built")


def splash(name, cubes, foam, up, size, ring):
    s = system(name)
    e = Emitter(s, "Column")
    e.look(SPRAY, size, (0.45, 0.8))
    e.throw((0, 0, 1), 26.0, up, drag=0.6)
    e.burst(cubes)
    e = Emitter(s, "Crown")
    e.look(FOAM, (size[0] * 0.8, size[1] * 0.8), (0.35, 0.6))
    e.throw((0, 0, 1), 75.0, (up[0] * 0.35, up[1] * 0.5), drag=1.2)
    e.burst(max(cubes // 2, 3))
    e = Emitter(s, "Foam")
    e.look(FOAM, (size[1] * 1.6, size[1] * 3.2), (1.1, 2.0), flat=0.12)
    e.lying()
    e.spread((-ring, -ring, 0), (ring, ring, 0), "World")
    e.burst(foam)
    finish(s)


def systems(only=None):
    def want(n):
        return not only or n in only

    if want("NS_Water_Splash"):
        splash("NS_Water_Splash", 14, 7, (380.0, 760.0), (7.0, 15.0), 70.0)
    if want("NS_Water_SplashBig"):
        splash("NS_Water_SplashBig", 30, 14, (450.0, 1000.0), (10.0, 24.0), 240.0)
    if want("NS_Water_SplashSmall"):
        splash("NS_Water_SplashSmall", 6, 3, (200.0, 380.0), (4.0, 9.0), 30.0)
    if want("NS_Water_BowSpray"):
        s = system("NS_Water_BowSpray")
        e = Emitter(s, "Spray")
        e.look(SPRAY, (6.0, 13.0), (0.45, 0.8))
        e.throw((0.55, 0, 1), 38.0, (300.0, 620.0), drag=0.8)
        e.burst(12)
        finish(s)
    if want("NS_Water_Wake"):
        s = system("NS_Water_Wake", (("Rate", 8.0, "spray cubes a second, each side of the bow"), ("FoamRate", 6.0, "squares of foam a second, left astern"),
                                     ("Throw", 320.0, "cm/s: the fastest a spray cube is thrown"),
                                     ("Length", 2200.0, "cm from the emitter (at the stem) to the stern, where the foam is left"),
                                     ("HalfBeam", 300.0, "cm: half the hull's beam")))
        for side, y in (("Port", -1.0), ("Starboard", 1.0)):
            e = Emitter(s, "Spray" + side)
            e.look(SPRAY, (5.0, 11.0), (0.4, 0.75))
            e.throw((-0.35, y, 0.55), 22.0, (120.0, 320.0), drag=1.4, user_max="Throw")
            e.rate("Rate")
        e = Emitter(s, "Foam")
        e.look(FOAM, (22.0, 46.0), (2.0, 3.4), flat=0.1)
        e.lying()
        e.spread("float3(-User.Length - 140.0, -User.HalfBeam * 0.85, 0.0)", "float3(-User.Length + 160.0, User.HalfBeam * 0.85, 0.0)")
        e.rate("FoamRate")
        finish(s)
    if want("NS_Water_Wade"):
        s = system("NS_Water_Wade", (("Rate", 5.0, "cubes a second kicked up"),))
        e = Emitter(s, "Drops")
        e.look(SPRAY, (3.0, 6.0), (0.3, 0.5))
        e.throw((0, 0, 1), 50.0, (110.0, 230.0), drag=1.0)
        e.rate("Rate")
        e = Emitter(s, "Ripple")
        e.look(FOAM, (12.0, 22.0), (0.6, 1.0), flat=0.1)
        e.lying()
        e.spread((-22.0, -22.0, 0.0), (22.0, 22.0, 0.0), "World")
        e.rate("Rate")
        e.set(Emitter.ESTATE, "SpawnRate", "SpawnRate", "f", 2.5)
        finish(s)
    if want("NS_Water_Sink"):
        s = system("NS_Water_Sink", (("Rate", 20.0, "bubbles and squares of foam a second"), ("HalfLength", 1000.0, "cm: half the hull's length"),
                                     ("HalfBeam", 300.0, "cm: half its beam")))
        box = ("float3(-User.HalfLength, -User.HalfBeam, 0.0)", "float3(User.HalfLength, User.HalfBeam, 0.0)")
        e = Emitter(s, "Bubbles")
        e.look(FOAM, (6.0, 14.0), (0.35, 0.7))
        e.throw((0, 0, 1), 35.0, (90.0, 260.0), gravity=-500.0, drag=1.5)
        e.spread(box[0], box[1])
        e.rate("Rate")
        e = Emitter(s, "Foam")
        e.look(FOAM, (26.0, 60.0), (1.4, 2.6), flat=0.1)
        e.lying()
        e.spread(box[0], box[1])
        e.rate("Rate")
        finish(s)


PARTS = globals().get("PARTS") or ["material", "type", "systems"]
if "material" in PARTS:
    material()
if "type" in PARTS:
    effect_type()
if "systems" in PARTS:
    systems(globals().get("ONLY"))
