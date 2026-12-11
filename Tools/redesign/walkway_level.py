"""The walkways' rules in a level, in the open 5.9 editor (10 Dec 2026; Tools/redesign/walkways.py; Docs/UE59/MAP_REFRESH.md,
"The bridges' decks"): what Tools/redesign/walkway_audit.py --ops found changed in a map's records is done to its level,
and nothing else of it is touched.

    VL_PY_INBOX=<yours> python Tools/ue_py.py -c "MAP='valley2'; exec(open(r'<abs>/Tools/redesign/walkway_level.py', encoding='utf-8').read())" 900

MAP: valley (L_Valley), valley2 (L_ValleyV2) or highcliff (L_Highcliff). Reads Saved/BridgeFix/<MAP>_ops.json:
  move    the static mesh actor of that mesh standing at `from` goes to `to` (a bridge: 3 cm up, over its landings), and
          with it what belongs to it: its own lamp lights (those at its mesh's "lights") and its hidden blocker (<mesh>_Col)
  remove  that actor, its lamp lights and its blocker are taken out of the level, and the motes that drifted round its
          lamp (AVLAmbience's mote centres at its lamps)
  add     is only said (a level's builder places new things)
A second run finds nothing left to do. DRY=True: says what it would do, changes and saves nothing.
"""
import json
import math
import os

import unreal

ROOT = os.path.abspath(unreal.Paths.project_dir())
les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
if les is None:
    raise RuntimeError("the editor's, not a game's")
MAP = globals().get("MAP", "valley2")
DRY = bool(globals().get("DRY"))
LEVELS = dict(valley="/Game/Maps/L_Valley", valley2="/Game/Maps/L_ValleyV2", highcliff="/Game/Maps/L_Highcliff")
BRIDGES = ("SM_ValleyBridge", "SM_Bridge", "SM_RD_ArchBridge", "SM_RD_FootBridge")
ops = json.load(open(os.path.join(ROOT, "Saved", "BridgeFix", MAP + "_ops.json")))

world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
if not world or world.get_name() != LEVELS[MAP].rsplit("/", 1)[-1]:
    les.load_level(LEVELS[MAP])
actors = list(eas.get_all_level_actors())
statics = [a for a in actors if isinstance(a, unreal.StaticMeshActor) and a.static_mesh_component and a.static_mesh_component.static_mesh]
lights = [a for a in actors if isinstance(a, unreal.PointLight)]
ambience = [a for a in actors if isinstance(a, unreal.VLAmbience)]


def ue(p):
    return unreal.Vector(p[0] * 100.0, -p[1] * 100.0, p[2] * 100.0)


def d2(a, p):
    l = a.get_actor_location()
    return math.hypot(l.x - p.x, l.y - p.y)


def find(mesh, pos, r=35.0):
    p = ue(pos)
    c = [a for a in statics if a.static_mesh_component.static_mesh.get_name() == mesh and d2(a, p) < r and abs(a.get_actor_location().z - p.z) < 200.0]
    return min(c, key=lambda a: d2(a, p)) if c else None


def lamp_points(mesh, actor, pos):
    """Where the mesh's own lamps hang, in the level (its record's "lights", metres in the mesh's own space; a bridge's
    corner lanterns hang a metre from a post beside its end: only a light AT one of these is the post's own)."""
    lights_ = []
    for d in ("Meshes", os.path.join("Redesign", "Meshes")):
        q = os.path.join(ROOT, "SourceArt", d, mesh + ".json")
        if os.path.exists(q):
            lights_ = json.load(open(q)).get("lights", [])
            break
    yaw, sc = math.radians(-actor.get_actor_rotation().yaw), actor.get_actor_scale3d()
    out = []
    for l in lights_ or [[0.0, 0.0, 1.5, 1.0]]:
        x, y = l[0] * sc.x, l[1] * sc.y
        out.append(ue((pos[0] + x * math.cos(yaw) - y * math.sin(yaw), pos[1] + x * math.sin(yaw) + y * math.cos(yaw), pos[2] + l[2] * sc.z)))
    return out


def belongs(mesh, actor, pos):
    """Its lamp lights and its hidden blocker."""
    p = ue(pos)
    pts = lamp_points(mesh, actor, pos)
    out = [a for a in lights if any(d2(a, q) < 30.0 and abs(a.get_actor_location().z - q.z) < 120.0 for q in pts)]
    out += [a for a in statics if a.static_mesh_component.static_mesh.get_name() == mesh + "_Col" and d2(a, p) < 50.0]
    return out


done = {"moved": 0, "removed": 0, "lamps": 0, "blockers": 0, "motes": 0, "already": 0, "not found": 0}
for op in ops:
    mesh = op["mesh"]
    if op["op"] == "add":
        print("  ADD is the level builder's: %s at %s" % (mesh, op["to"]))
        continue
    a = find(mesh, op["from"])
    if a is None:
        if op["op"] == "move" and find(mesh, op["to"], 5.0) is not None and abs(find(mesh, op["to"], 5.0).get_actor_location().z - op["to"][2] * 100.0) < 0.6:
            done["already"] += 1
        elif op["op"] == "remove":
            done["already"] += 1
        else:
            done["not found"] += 1
            print("  NOT FOUND: %s at %s" % (mesh, op["from"]))
        continue
    with_it = [] if mesh in BRIDGES else belongs(mesh, a, op["from"])
    if op["op"] == "move":
        loc = a.get_actor_location()
        # (the record's change, not the record's place: an actor keeps what its level's builder gave it beside that)
        dx, dy, dz = (op["to"][0] - op["from"][0]) * 100.0, -(op["to"][1] - op["from"][1]) * 100.0, (op["to"][2] - op["from"][2]) * 100.0
        if mesh in BRIDGES and abs(loc.z - op["to"][2] * 100.0) < 0.6:
            done["already"] += 1
            continue
        if not DRY:
            for b in [a] + with_it:
                l = b.get_actor_location()
                b.set_actor_location(unreal.Vector(l.x + dx, l.y + dy, l.z + dz), False, True)
        done["moved"] += 1
        print("  moved %s %s by (%.0f, %.0f, %.0f) cm, %d of its own with it" % (mesh, a.get_actor_label(), dx, dy, dz, len(with_it)))
    else:
        pts = lamp_points(mesh, a, op["from"])
        for amb in ambience:
            mc = list(amb.get_editor_property("mote_centres"))
            keep = [m for m in mc if not any(math.hypot(m.x - q.x, m.y - q.y) < 30.0 for q in pts)]
            if len(keep) != len(mc):
                done["motes"] += len(mc) - len(keep)
                if not DRY:
                    amb.set_editor_property("mote_centres", keep)
        print("  removed %s %s at %s, %d of its own with it" % (mesh, a.get_actor_label(), op["from"], len(with_it)))
        if not DRY:
            for b in [a] + with_it:
                eas.destroy_actor(b)
        statics.remove(a)
        done["removed"] += 1
    for b in with_it:
        done["lamps" if isinstance(b, unreal.PointLight) else "blockers"] += 1
        if op["op"] == "remove":
            (lights if isinstance(b, unreal.PointLight) else statics).remove(b)
if not DRY and (done["moved"] or done["removed"]):
    # (a level that a -game run of another agent has open is NOT saved, and nothing says so: its file's date is the proof)
    umap = os.path.join(ROOT, "Content", "Maps", LEVELS[MAP].rsplit("/", 1)[-1] + ".umap")
    before = os.path.getmtime(umap)
    ok = les.save_current_level()
    if not ok or os.path.getmtime(umap) == before:
        les.load_level("/Engine/Maps/Entry")                 # (what was changed in memory is dropped: the next run starts from the file)
        raise RuntimeError("NOT SAVED: %s is held by another process (a -game run?); nothing of this run is in the file. Run it again" % umap)
print("%s walkways%s: %s" % (MAP, " (DRY: nothing changed)" if DRY else "", done))
