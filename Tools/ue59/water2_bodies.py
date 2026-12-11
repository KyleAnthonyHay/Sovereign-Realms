"""Second-generation water (the owner, 9 Dec 2026; Docs/UE59/WATER_GEN2.md): the main surfaces of a second-generation
map as bodies of Unreal's Water System, in the open 5.9 editor:

    python Tools/ue_py.py -c "MAP='valley2'; exec(open(r'<abs>/Tools/ue59/water2_bodies.py', encoding='utf-8').read())" 900
    ... MODE='clear'      the bodies taken out again, the block sheet drawn with its own material as before

MAP         valley2 (L_ValleyV2), highcliff (L_Highcliff) or valley (L_Valley: its River of the Water plugin goes, the
            map refresh of 10 Dec 2026)
What it makes (folder Water2 of the level; made again on every run, nothing else of the level is touched):
  WaterZone          one, over the map
  WaterBodyCustom    W2_Water: the map's water as one body of the Water System whose surface is the plan's own water
                     (SM_<Map>Water2, baked here from water2_plan.py's quads when it is not there, or with BAKE=True:
                     every pool flat at its level, the lake, the sea, the faces of the falls; the block sheet's many
                     small steps of level as slopes), with MI_W2_Water (Single Layer Water: water2_materials.py).
                     W2_WaterFar: the same for the water beyond the map (SM_<Map>WaterFar), where a map has it.
                     Why Custom and not River / Lake / Ocean bodies (tried first, 9 Dec): a spline river cannot be a
                     stair of flat pools with falls, a lake cannot have a cliff in it, and with no Landscape the zone's
                     water mesh draws nothing while a body's own static mesh comes out as 60 triangles (a river) or
                     empty (the lake).
  markers            TargetPoints tagged Water2Fall:<height cm>:<width cm> at the foot of every fall of half a metre
                     and more and of the great waterfall, turned the way the water runs
                     (SourceArt/Water2/<MAP>_water2.json, written by Tools/ue59/water2_plan.py): where UVLWaterGen2
                     puts the spray and the mist.
No body has collision and none is tagged Water: the game's truth stays the block sheet actor (tagged Water: the path
grid, the fog, the shore map and wading read it). It stays where it is with its material, its collision kept for those
queries, and is only not drawn (as L_Valley's).
"""
import json
import math
import os

import unreal

ROOT = os.path.abspath(unreal.Paths.project_dir())
MAP = globals().get("MAP", "valley2")
MODE = globals().get("MODE", "build")
SAVE = globals().get("SAVE", True)
BAKE = globals().get("BAKE", False)                 # True: the bodies' surface mesh is baked again (after water2_plan.py)
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
eal = unreal.EditorAssetLibrary
MATS = "/Game/Materials/water2"
FOLDER = "Water2"
CFG = dict(
    valley2=dict(level="/Game/Maps/L_ValleyV2", meshes="/Game/UE59/Valley2", name="Valley2", sheet="SM_Valley2Water", surface="SM_Valley2Water2", far="SM_Valley2WaterFar", zone=1600.0),
    highcliff=dict(level="/Game/Maps/L_Highcliff", meshes="/Game/UE59/Highcliff", name="Highcliff", sheet="SM_HighcliffWater", surface="SM_HighcliffWater2", far="SM_HighcliffWaterFar", zone=2400.0),
    perazim=dict(level="/Game/Maps/L_Perazim", meshes="/Game/UE59/Perazim", name="Perazim", sheet="SM_PerazimWater", surface="SM_PerazimWater2", far="SM_PerazimWaterFar", zone=2400.0),
    # (fall_min: the Vale's stream comes down in steps of half a metre, thirty of them: rapids, white by the material's
    # slope alone, no spray at each)
    valley=dict(level="/Game/Maps/L_Valley", meshes="/Game/UE59/Valley", name="Valley", sheet="SM_ValleyWater", surface="SM_ValleyWater2", far="SM_ValleyWaterFar", zone=1600.0, fall_min=0.6),
)[MAP]
SINK = float(globals().get("SINK", 0.0))            # cm under the plan's level
FALL_MIN = CFG.get("fall_min", 0.5)                 # m: a fall lower than this gets no spray


def named(mesh_name, tag=None):
    return [a for a in eas.get_all_level_actors() if isinstance(a, unreal.StaticMeshActor) and (tag is None or a.actor_has_tag(tag))
            and a.static_mesh_component.static_mesh and a.static_mesh_component.static_mesh.get_name() == mesh_name]


def clear():
    n = 0
    for a in eas.get_all_level_actors():
        if isinstance(a, (unreal.WaterBody, unreal.WaterZone)) or a.get_class().get_name() in ("WaterMeshActor", "WaterBrushManager") or str(a.get_folder_path()).startswith(FOLDER):
            eas.destroy_actor(a)
            n += 1
    return n


def body(label, mesh, material):
    b = eas.spawn_actor_from_class(unreal.WaterBodyCustom, unreal.Vector(0.0, 0.0, -SINK))
    b.set_actor_label(label)
    b.set_folder_path(FOLDER)
    comp = b.get_water_body_component()
    comp.set_editor_property("affects_landscape", False)
    comp.set_editor_property("water_mesh_override", mesh)
    comp.set_water_material(material)
    b.set_actor_location(unreal.Vector(0.0, 0.0, -SINK), False, False)
    # looks only: nothing collides with it, nothing of the game finds it
    for c in [comp] + list(b.get_components_by_class(unreal.PrimitiveComponent)):
        c.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
        for k, v in (("generate_overlap_events", False), ("can_ever_affect_navigation", False), ("cast_shadow", False)):
            try:
                c.set_editor_property(k, v)
            except Exception:
                pass
    return b


def bake_surface(material):
    """SM_<Map>Water2 from Saved/<Name>/SM_<Name>Water2.bin (water2_plan.py), with build_valley.py's baker: no collision,
    no Nanite (Single Layer Water)."""
    V = {"VALLEY": CFG["name"], "STEPS": ["-"], "__name__": "build_valley"}
    exec(open(os.path.join(ROOT, "Tools", "ue59", "build_valley.py")).read(), V)
    tris = V["bake"](CFG["surface"], False, False, material)
    print("baked %s: %s triangles" % (CFG["surface"], tris))


def marker(tag, x, y, z, yaw):
    a = eas.spawn_actor_from_class(unreal.TargetPoint, unreal.Vector(x * 100.0, -y * 100.0, z * 100.0), unreal.Rotator(roll=0, pitch=0, yaw=yaw))
    a.set_actor_label(tag.replace(":", "_"))
    a.set_folder_path(FOLDER + "/Falls")
    a.tags = [unreal.Name(tag)]
    return a


def build():
    plan = os.path.join(ROOT, "SourceArt", "Water2", MAP + "_water2.json")
    if not os.path.exists(plan):
        raise RuntimeError("no %s: run Tools/ue59/water2_plan.py %s first" % (plan, MAP))
    layout = json.load(open(plan))
    removed = clear()
    mat = {k: eal.load_asset("%s/MI_W2_%s" % (MATS, k)) for k in ("Water",)}
    missing = [k for k, m in mat.items() if m is None]
    if missing:
        raise RuntimeError("no /Game/Materials/water2/MI_W2_%s: run Tools/ue59/water2_materials.py first" % missing[0])
    zone = eas.spawn_actor_from_class(unreal.WaterZone, unreal.Vector(0, 0, 0))
    zone.set_editor_property("zone_extent", unreal.Vector2D(CFG["zone"] * 100.0, CFG["zone"] * 100.0))
    zone.set_actor_label("W2_Zone")
    zone.set_folder_path(FOLDER)
    made = []
    surface = CFG["meshes"] + "/" + CFG["surface"]
    if BAKE or not eal.does_asset_exist(surface):
        bake_surface(mat["Water"])
    body("W2_Water", eal.load_asset(surface), mat["Water"])
    made.append("W2_Water on " + CFG["surface"])
    far = eal.load_asset(CFG["meshes"] + "/" + CFG["far"]) if eal.does_asset_exist(CFG["meshes"] + "/" + CFG["far"]) else None
    hidden = 0
    if far:
        body("W2_WaterFar", far, mat["Water"])
        made.append("W2_WaterFar on " + CFG["far"])
        for a in named(CFG["far"]):                     # (the scenery's opaque sheet beyond the map: the body takes its place)
            a.static_mesh_component.set_visibility(False)
            a.static_mesh_component.set_editor_property("visible", False)
            hidden += 1
    falls = 0
    for f in layout.get("falls", []):
        if f["height"] >= FALL_MIN:
            yaw = math.degrees(math.atan2(-f["dir"][1], f["dir"][0]))
            marker("Water2Fall:%d:%d" % (round(f["height"] * 100), round(f["width"] * 100)), f["x"] + f["dir"][0] * max(0.6, 0.85 * f.get("run", 0.0)), f["y"] + f["dir"][1] * max(0.6, 0.85 * f.get("run", 0.0)), f["foot"], yaw)
            falls += 1
    n = 0
    for a in named(CFG["sheet"], "Water"):
        c = a.static_mesh_component
        c.set_visibility(False)
        c.set_editor_property("visible", False)
        n += 1
    if SAVE:
        les.save_current_level()
    print("water2 %s: %d old actor(s) out; %s; %d fall marker(s); %d far sheet(s) hidden; %d block sheet(s) kept for the game, not drawn%s" % (
        MAP, removed, "; ".join(made), falls, hidden, n, "" if SAVE else "; NOT saved"))


def take_out():
    n = clear()
    for mesh_name, tag in ((CFG["sheet"], "Water"), (CFG["far"], None)):
        for a in named(mesh_name, tag):
            c = a.static_mesh_component
            c.set_visibility(True)
            c.set_editor_property("visible", True)
    if SAVE:
        les.save_current_level()
    print("water2 %s: %d water actor(s) removed, the block sheets drawn as before" % (MAP, n))


if globals().get("LOAD", True):
    # (fresh from disk: another agent may have saved it since; what this editor has open unsaved is dropped)
    unreal.EditorLoadingAndSavingUtils.new_blank_map(False)
    les.load_level(CFG["level"])
build() if MODE == "build" else take_out()
