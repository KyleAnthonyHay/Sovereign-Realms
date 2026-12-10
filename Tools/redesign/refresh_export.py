"""What stands in a level, for the map refresh's plan (Tools/redesign/refresh_plan.py; Docs/UE59/MAP_REFRESH.md). In the
open 5.9 editor, nothing is changed or saved:

    python Tools/ue_py.py -c "MAP='valley'; exec(open(r'<abs>/Tools/redesign/refresh_export.py', encoding='utf-8').read())" 900

MAP: valley (L_Valley), valley2 (L_ValleyV2) or highcliff (L_Highcliff). Writes Saved/MapRefresh/<MAP>_level.json:
  trees    [x, y, z, mesh, scale] of every trunk of the level's forests (metres, +Y north)
  kinds    how many instances each mesh of the forests has (the old cover's numbers, before it is replaced)
  actors   {mesh, pos, yaw, half, folder} of every static mesh that stands on the ground (buildings, props, boulders):
           its bounds' middle, its turn and its half extents along its own axes
Lanternwick Vale's forest was grown by PCG and exists only in the level: this is how the plan learns where its trees are.
"""
import json
import math
import os

import unreal

ROOT = os.path.abspath(unreal.Paths.project_dir())
MAP = globals().get("MAP", "valley")
LEVELS = dict(valley="/Game/Maps/L_Valley", valley2="/Game/Maps/L_ValleyV2", highcliff="/Game/Maps/L_Highcliff")
les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
if les is None:
    raise RuntimeError("the editor's, not a game's")
SKIP_TAGS = ("Ground", "Water", "Backdrop", "Barrier")
SKIP_FOLDERS = ("Terrain", "Scenery", "Bounds", "Water2", "Blockers", "Refresh", "Redesign/Facing", "Redesign/Scatter", "Redesign/Pebbles", "Redesign/Flowers",
                "Redesign/Plants", "Redesign/Ferns", "Redesign/Bushes", "Redesign/Blockers", "Dressing", "Light", "Markers")

world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
if not world or world.get_name() != LEVELS[MAP].rsplit("/", 1)[-1]:
    les.load_level(LEVELS[MAP])
trees, kinds, actors = [], {}, []
for a in eas.get_all_level_actors():
    if isinstance(a, unreal.VLForest):
        for k in a.get_editor_property("kinds"):
            c = k.get_editor_property("component")
            if not c or not c.static_mesh:
                continue
            name = c.static_mesh.get_name()
            n = c.get_instance_count()
            kinds[name] = kinds.get(name, 0) + n
            if name.endswith("_Trunk"):
                for i in range(n):
                    t = c.get_instance_transform(i, True)
                    p = t.translation
                    trees.append([round(p.x / 100.0, 2), round(-p.y / 100.0, 2), round(p.z / 100.0, 2), name, round(t.scale3d.x, 3)])
    elif isinstance(a, unreal.StaticMeshActor):
        c = a.static_mesh_component
        sm = c.static_mesh if c else None
        folder = str(a.get_folder_path())
        if sm is None or any(a.actor_has_tag(t) for t in SKIP_TAGS) or folder.startswith(SKIP_FOLDERS) or a.is_hidden_ed() or not c.is_visible():
            continue
        box = sm.get_bounding_box()
        sc = a.get_actor_scale3d()
        hx, hy = (box.max.x - box.min.x) * 0.5 * abs(sc.x) / 100.0, (box.max.y - box.min.y) * 0.5 * abs(sc.y) / 100.0
        mid = a.get_actor_transform().transform_location(unreal.Vector((box.max.x + box.min.x) * 0.5, (box.max.y + box.min.y) * 0.5, box.min.z))
        actors.append(dict(mesh=sm.get_name(), pos=[round(mid.x / 100.0, 2), round(-mid.y / 100.0, 2), round(mid.z / 100.0, 2)], yaw=round(-a.get_actor_rotation().yaw, 2),
                           half=[round(hx, 2), round(hy, 2)], folder=folder))
out = os.path.join(ROOT, "Saved", "MapRefresh")
os.makedirs(out, exist_ok=True)
json.dump(dict(map=MAP, trees=trees, kinds=kinds, actors=actors), open(os.path.join(out, MAP + "_level.json"), "w"))
by = {}
for a in actors:
    by[a["mesh"]] = by.get(a["mesh"], 0) + 1
print("%s: %d trunks, %d actors on the ground (%s ...), forest kinds %s" % (MAP, len(trees), len(actors), ", ".join("%s %d" % kv for kv in sorted(by.items(), key=lambda kv: -kv[1])[:10]),
      ", ".join("%s %d" % kv for kv in sorted(kinds.items()))))
