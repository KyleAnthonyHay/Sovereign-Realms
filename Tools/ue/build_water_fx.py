"""The water's Niagara effects, /Game/FX/water (run inside the editor; it must have the NiagaraToolsets plugin on:

    UnrealEditor.exe <project> -EnablePlugins=NiagaraToolsets
    (the editor closed: delete Content/FX/water/NS_Water_*.uasset. A system is only ever made where there is none:
     see system())
    python Tools/ue_py.py -c "import unreal; ns = {'unreal': unreal, '__name__': 'water_fx'}; exec(open(r'<abs>/Tools/ue/build_water_fx.py').read(), ns); unreal._water_fx_ns = ns"
        (in a namespace that is kept: the bridge clears its own when the run ends, and the systems are built after
         it, a step every 5 s as the editor ticks: wait for Saved/water_fx.txt, about 3 minutes, and until the log has
         had no 'Compiling System' line for half a minute)
    python Tools/ue_py.py -c "PARTS=['finish']; exec(open(r'<abs>/Tools/ue/build_water_fx.py').read())"       (saves them)
    then, the editor closed, each system loaded in a process of its own (it must not crash):
    UnrealEditor-Cmd.exe <project> -run=pythonscript -script=<a file with: import unreal; unreal.load_asset('/Game/FX/water/NS_Water_Wake')> -nullrhi

Everything is made by this script (nothing is edited by hand), with the engine's own Niagara editing calls
(NiagaraToolset_System, through unreal.ToolsetRegistry.execute_tool), from the engine's UpwardMeshBurst emitter:

  M_WaterFX            the particles' material: opaque, lit, the particle's colour, a little glow. Nothing fades:
                       a particle shrinks away (the voxel look: chunky cubes, short lives).
  FXT_Water            the effect type of every system here: culled beyond 160 m, 48 instances at most (24 of one
                       system); UVLWaterFX (VLWaterFX.*) caps and pools them besides.
  NS_Water_Wake        a ship under full sail: spray thrown out to both sides of the bow, squares of foam sent out flat
                       from it each side (the V), and squares of foam left lying astern. Drawn for a hull WAKE_LENGTH
                       by 2 WAKE_BEAM, the emitter at its stem; the game scales the component to the ship's own.
  NS_Water_WakeSlow    the same for a ship making little way: a third of it, thrown less far.
  NS_Water_BowSpray    one burst over the bow as it meets a swell.
  NS_Water_Splash      a cannonball in the water, a mast coming down: a column of cubes and a ring of foam.
  NS_Water_SplashBig   a hull going under.
  NS_Water_SplashSmall a gangplank laid, a step into the water.
  NS_Water_Wade        a unit wading: a few small cubes kicked up and a ripple square or two.
  NS_Water_Sink        a hull sinking: bubbles and foam welling up over its length (scaled as the wake).

No system has a user parameter: the steady ones (wake, wading, sinking) are bursts that loop, switched on and off by the
game.

PARTS = ["material", "type", "systems"] (all by default), then "finish" in a run of its own (the save: see finish_all); ONLY = ["NS_Water_Wake", ...] for some systems.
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
# The wake and the sinking foam are drawn for a hull of these sizes (cm); the game scales the component to the ship's own
# (UVLWaterFX: X by its length, Y by its beam).
WAKE_LENGTH, WAKE_BEAM = 2200.0, 300.0
SINK_LENGTH, SINK_BEAM = 1000.0, 300.0
SPRAY = (0.80, 0.91, 1.0)


def nt(tool, **args):
    r = unreal.ToolsetRegistry.execute_tool(TS, tool, json.dumps(args))
    err = str(r.get_editor_property("error"))
    if "unrecognized parameter" in err and "Valid parameters: [" in err:
        # (the tools' parameter names differ between engine versions: 5.8 emitterToRemove, 5.9 emitterRef. The order is the same)
        valid = [n.strip() for n in err.split("Valid parameters: [", 1)[1].split("]", 1)[0].split(",")]
        if len(valid) == len(args):
            # the one argument that points into a system goes to the one name that ends in Ref; the rest keep their order
            refs = [k for k, v in args.items() if isinstance(v, dict) and "emitterName" in v]
            names = [n for n in valid if n.endswith("Ref")]
            fixed = {}
            if len(refs) == 1 and len(names) == 1:
                fixed[names[0]] = args[refs[0]]
            rest = [n for n in valid if n not in fixed]
            for n, k in zip(rest, [k for k in args if not (fixed and k == refs[0])]):
                fixed[n] = args[k]
            r = unreal.ToolsetRegistry.execute_tool(TS, tool, json.dumps(fixed))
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

    def every(self, seconds, count=1):
        """A steady stream: the emitter's own burst again every so many seconds, until it is switched off. Only inputs
        are set (no module is taken out or put in, no user parameter is read), which keeps these systems as plain as
        the one-shot ones; the game switches them on and off and scales the component."""
        self.set(self.ESTATE, "SpawnBurst_Instantaneous", "Spawn Count", "i", count)

    def every(self, seconds, count=1):
        """A steady stream: the emitter's own burst again every so many seconds, until it is switched off. (Not a spawn
        rate read from a user parameter, as it first was: taking the burst module out, putting a SpawnRate module in
        and linking it to a user parameter left some of these emitters, on 5.9, with 'The stack data is invalid' once
        the system was saved, and such an asset crashed the editor's stack check and the game as it loaded. A burst
        that loops needs only inputs set, which never did.)"""
        self.set(self.ESTATE, "SpawnBurst_Instantaneous", "Spawn Count", "i", count)
        self.enum(self.ESTATE, "EmitterState", "Loop Behavior", "Infinite")
        self.set(self.ESTATE, "EmitterState", "Loop Duration", "f", seconds)


def system(name, users=()):
    path = "%s/%s" % (DIR, name)
    if eal.does_asset_exist(path):
        # A system deleted and made again at the same path in ONE editor session is saved broken (its graphs' pins no
        # longer agree: 'Pin->LinkedTo.Contains(ReferencingPin)' as it is saved, and whatever loads the file crashes:
        # the game, a commandlet, the editor). Found on 5.9, 2026-12-03; a system made where there was none is sound.
        raise RuntimeError("%s exists: close the editor, delete Content/FX/water/%s.uasset, open the editor and run this again" % (path, name))
    nt("CreateNiagaraSystem", assetName=name, assetPath=DIR, templateSystem={"refPath": "/Niagara/DefaultAssets/DefaultSystem.DefaultSystem"})
    full = "%s.%s" % (path, name)
    for e in nt("GetSystemSummary", system={"refPath": full})["emitters"]:
        nt("RemoveEmitter", emitterToRemove=ref(full, e["emitterName"]))
    fxt = unreal.load_asset(DIR + "/FXT_Water")
    if fxt:
        unreal.load_asset(full).set_editor_property("effect_type", fxt)      # (first, while the system is still empty)
    if users:
        nt("AddUserVariables", system={"refPath": full}, variablesToAdd=[
            {"name": n, "description": d, "type": {"classStructOrEnum": {"refPath": FLOAT}}, "defaultValue": val("f", v)} for n, v, d in users])
    return full


BUILT = []


def finish(full):
    BUILT.append(full)


def finish_all(names):
    """The save, in a run of its own once the systems are built and the editor has compiled them."""
    for name in names:
        full = "%s/%s.%s" % (DIR, name, name)
        asset = unreal.load_asset(full)
        if not asset:
            print("%s: not there" % name)
            continue
        eal.save_loaded_asset(asset, False)
        print("%s: saved" % name)


SYSTEMS = ["NS_Water_Splash", "NS_Water_SplashBig", "NS_Water_SplashSmall", "NS_Water_BowSpray", "NS_Water_Wake", "NS_Water_WakeSlow", "NS_Water_Wade",
           "NS_Water_Sink"]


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
    # (no culling by visibility: the systems' bounds are measured as they run, and a wake first switched on out of
    # view would wait for the manager's next look to start when the camera comes round. UVLWaterFX culls by distance
    # and by the fog itself, and what is out of view is not drawn.)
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
    print("FXT_Water built")


# ---- the systems. Each function is a generator: it yields after every system made and every emitter finished, and
# run_steps() takes one step every few seconds of the editor's own ticking, so no emitter is edited while the compile
# that adding the one before it started is still out.
def splash(name, cubes, foam, up, size, ring):
    s = system(name)
    yield
    e = Emitter(s, "Column")
    e.look(SPRAY, size, (0.45, 0.8))
    e.throw((0, 0, 1), 26.0, up, drag=0.6)
    e.burst(cubes)
    yield
    e = Emitter(s, "Crown")
    e.look(FOAM, (size[0] * 0.8, size[1] * 0.8), (0.35, 0.6))
    e.throw((0, 0, 1), 75.0, (up[0] * 0.35, up[1] * 0.5), drag=1.2)
    e.burst(max(cubes // 2, 3))
    yield
    e = Emitter(s, "Foam")
    e.look(FOAM, (size[1] * 1.6, size[1] * 3.2), (1.1, 2.0), flat=0.12)
    e.lying()
    e.spread((-ring, -ring, 0), (ring, ring, 0), "World")
    e.burst(foam)
    finish(s)
    yield


def systems(only=None):
    def want(n):
        return not only or n in only

    if want("NS_Water_Splash"):
        yield from splash("NS_Water_Splash", 14, 7, (380.0, 760.0), (13.0, 28.0), 90.0)
    if want("NS_Water_SplashBig"):
        yield from splash("NS_Water_SplashBig", 28, 14, (450.0, 1000.0), (18.0, 42.0), 260.0)
    if want("NS_Water_SplashSmall"):
        yield from splash("NS_Water_SplashSmall", 6, 3, (200.0, 380.0), (7.0, 14.0), 40.0)
    if want("NS_Water_BowSpray"):
        s = system("NS_Water_BowSpray")
        yield
        e = Emitter(s, "Spray")
        e.look(SPRAY, (12.0, 26.0), (0.5, 0.9))
        e.throw((0.55, 0, 1), 38.0, (320.0, 680.0), drag=0.8)
        e.burst(12)
        finish(s)
        yield
    for name, spray, vee, foam, throw in (("NS_Water_Wake", 0.1, 0.17, 0.1, (220.0, 520.0)), ("NS_Water_WakeSlow", 0.3, 0.42, 0.2, (140.0, 320.0))):
        if not want(name):
            continue
        s = system(name)
        yield
        for side, y in (("Port", -1.0), ("Starboard", 1.0)):
            e = Emitter(s, "Spray" + side)
            e.look(SPRAY, (12.0, 26.0), (0.5, 0.95))
            e.throw((-0.25, y, 0.7), 24.0, throw, drag=1.0)
            e.every(spray)
            yield
            # the bow wave: squares of foam sent out flat from the bow and aft, each side: the V of a wake
            e = Emitter(s, "Vee" + side)
            e.look(FOAM, (30.0, 70.0), (1.5, 2.6), flat=0.07)
            e.throw((-0.5, y, 0.0), 5.0, (throw[0] * 0.75, throw[1] * 0.65), gravity=0.0, drag=1.5)
            e.remove(Emitter.UPDATE, "UpdateMeshOrientation")
            e.remove(Emitter.SPAWN, "InitialMeshOrientation")
            e.every(vee)
            yield
        e = Emitter(s, "Foam")
        e.look(FOAM, (40.0, 95.0), (2.2, 3.8), flat=0.06)
        e.lying()
        e.spread((-WAKE_LENGTH - 140.0, -WAKE_BEAM * 0.85, 0.0), (-WAKE_LENGTH + 160.0, WAKE_BEAM * 0.85, 0.0))
        e.every(foam)
        finish(s)
        yield
    if want("NS_Water_Wade"):
        s = system("NS_Water_Wade")
        yield
        e = Emitter(s, "Drops")
        e.look(SPRAY, (8.0, 15.0), (0.35, 0.55))
        e.throw((0, 0, 1), 55.0, (150.0, 290.0), drag=1.0)
        e.every(0.16, 2)
        yield
        e = Emitter(s, "Ripple")
        e.look(FOAM, (24.0, 42.0), (0.7, 1.1), flat=0.08)
        e.lying()
        e.spread((-28.0, -28.0, 0.0), (28.0, 28.0, 0.0), "World")
        e.every(0.3)
        finish(s)
        yield
    if want("NS_Water_Sink"):
        s = system("NS_Water_Sink")
        yield
        box = ((-SINK_LENGTH, -SINK_BEAM, 0.0), (SINK_LENGTH, SINK_BEAM, 0.0))
        e = Emitter(s, "Bubbles")
        e.look(FOAM, (10.0, 24.0), (0.4, 0.8))
        e.throw((0, 0, 1), 35.0, (90.0, 280.0), gravity=-500.0, drag=1.5)
        e.spread(box[0], box[1])
        e.every(0.045)
        yield
        e = Emitter(s, "Foam")
        e.look(FOAM, (36.0, 85.0), (1.4, 2.6), flat=0.07)
        e.lying()
        e.spread(box[0], box[1])
        e.every(0.06)
        finish(s)
        yield


def run_steps(gen, gap=5.0):
    """One step of the generator every `gap` seconds of the editor's ticking; Saved/water_fx.txt says how it went."""
    import os
    flag = os.path.join(os.path.abspath(unreal.Paths.project_saved_dir()), "water_fx.txt")
    if os.path.exists(flag):
        os.remove(flag)
    state = {"t": gap, "n": 0, "handle": None}

    def done(text):
        unreal.unregister_slate_post_tick_callback(state["handle"])
        with open(flag, "w") as f:
            f.write(text + "\n")
        unreal.log_warning("water fx: " + text)

    def tick(dt):
        state["t"] += dt
        if state["t"] < gap:
            return
        state["t"] = 0.0
        try:
            next(gen)
            state["n"] += 1
        except StopIteration:
            done("built %s in %d steps: now run PARTS=['finish'] once the editor has compiled them" % (", ".join(b.split(".")[-1] for b in BUILT), state["n"]))
        except Exception as ex:
            done("FAILED at step %d: %s" % (state["n"], ex))

    state["handle"] = unreal.register_slate_post_tick_callback(tick)


PARTS = globals().get("PARTS") or ["material", "type", "systems"]
if "material" in PARTS:
    material()
if "type" in PARTS:
    effect_type()
if "systems" in PARTS:
    run_steps(systems(globals().get("ONLY")))
    print("building the systems, a step every 5 s: Saved/water_fx.txt when done")
if "finish" in PARTS:
    finish_all(globals().get("ONLY") or SYSTEMS)
