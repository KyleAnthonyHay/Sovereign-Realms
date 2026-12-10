"""Valley V2's trees, undergrowth and boulders, baked into the level (the open 5.9 editor on L_ValleyV2, after
build_valley.py with VALLEY='Valley2'):

    python Tools/ue_py.py Tools/ue59/valley2_forest.py 1800

Unlike V1 (valley_forest.py: a PCG graph sampling the plan's masks) nothing is generated here. The plan
(Tools/ue59/valley2_plan.py, scatter()) places every plant itself from a position hash and its landform ecology
(moisture, sun, clumps with lobed outlines, bush belts, bigger trees in a clump's middle), and writes
Saved/Valley2/scatter.json + scatter.f32 (a mesh: x, y, z, yaw, scale in metres, +Y north). This script hands them to
the game as V1's bake does: every tree to the level's AVLForest (trunk and crown), bushes, grass, tall grass, flowers
and the plan's wheat as its undergrowth, rocks as static mesh actors. Felling and clearing work as on every map.
"""
import array
import json
import os

import unreal

ROOT = os.path.abspath(unreal.Paths.project_dir())
MESH = "/Game/Voxel/Meshes/"
OUT = os.path.join(ROOT, "Saved", "Valley2")
eal = unreal.EditorAssetLibrary
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
CULL = {"SM_GrassTuft": 240.0, "SM_TallGrass": 260.0, "SM_Flowers": 260.0}
NO_SHADOW = ("SM_GrassTuft", "SM_TallGrass", "SM_Flowers", "SM_Wheat")


def transform(x, y, z, yaw, sc):
    return unreal.Transform(location=unreal.Vector(x * 100.0, -y * 100.0, z * 100.0), rotation=unreal.Rotator(roll=0, pitch=0, yaw=-yaw), scale=unreal.Vector(sc, sc, sc))


def read_scatter():
    index = json.load(open(os.path.join(OUT, "scatter.json")))
    out = {}
    with open(os.path.join(OUT, "scatter.f32"), "rb") as f:
        for e in index:
            a = array.array("f")
            a.frombytes(f.read(4 * 5 * e["count"]))
            out[e["mesh"]] = [transform(a[i], a[i + 1], a[i + 2], a[i + 3], a[i + 4]) for i in range(0, 5 * e["count"], 5)]
    return out


def bake():
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    if not world or world.get_name() != "L_ValleyV2":
        raise RuntimeError("the editor is not on L_ValleyV2 (%s)" % (world.get_name() if world else None))
    layout = json.load(open(os.path.join(ROOT, "SourceArt", "valley2.json")))
    made = read_scatter()
    kinds, rocks = {}, {}
    for name, ts in made.items():
        if name.startswith("SM_Tree") and name.endswith("_Trunk"):
            kinds[name] = ts
            kinds[name.replace("_Trunk", "_Leaves")] = ts
        elif name.startswith("SM_Rock"):
            rocks[name] = ts
        else:
            kinds[name] = ts
    for it in layout["instances"]:                       # the plan's own plants: the wheat
        if it["mesh"].startswith("SM_Tree") or it.get("group") == "plants":
            x, y, z = it["pos"]
            kinds.setdefault(it["mesh"], []).append(transform(x, y, z, it.get("yaw", 0.0), it.get("scale", 1.0)))
    for a in eas.get_all_level_actors():
        if isinstance(a, unreal.VLForest) or str(a.get_folder_path()) == "Valley/Boulders":
            eas.destroy_actor(a)
    forest = eas.spawn_actor_from_class(unreal.VLForest, unreal.Vector(0, 0, 0))
    forest.set_actor_label("Forest")
    forest.set_folder_path("Valley")
    reach = layout.get("trees", {}).get("clear", {})
    n = {"trees": 0, "plants": 0}
    for name in sorted(kinds):
        sm = eal.load_asset(MESH + name)
        if sm is None:
            print("missing mesh", name)
            continue
        cull = next((v for k, v in CULL.items() if name.startswith(k)), 0.0) * 100.0
        if name.startswith("SM_Tree"):
            trunk = name.endswith("_Trunk")
            forest.add_kind(sm, kinds[name], unreal.VLForestPart.TRUNK if trunk else unreal.VLForestPart.CROWN, reach.get(name.split("_")[2], 1.5) * 100.0, trunk, True, cull)
            n["trees"] += len(kinds[name]) if trunk else 0
        else:
            c = forest.add_kind(sm, kinds[name], unreal.VLForestPart.UNDERGROWTH, 0.0, False, not name.startswith(NO_SHADOW), cull)
            n["plants"] += len(kinds[name])
            if c and name.startswith(("SM_GrassTuft", "SM_TallGrass", "SM_Flowers", "SM_Wheat")):
                c.set_editor_property("world_position_offset_disable_distance", 4500)
    nr = 0
    for name, ts in rocks.items():
        sm = eal.load_asset(MESH + name)
        for t in ts:
            a = eas.spawn_actor_from_object(sm, t.translation, t.rotation.rotator())
            a.set_actor_scale3d(t.scale3d)
            a.set_folder_path("Valley/Boulders")
            a.static_mesh_component.set_mobility(unreal.ComponentMobility.STATIC)
            nr += 1
    les.save_current_level()
    print("forest baked: %d trees, %d plants in %d instanced kinds, %d boulders" % (n["trees"], n["plants"], len(kinds), nr))


bake()
