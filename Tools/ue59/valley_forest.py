"""The Valley's trees, undergrowth and boulders, grown by PCG and baked into the level (the open 5.9 editor on L_Valley):

    python Tools/ue_py.py -c "PHASE='generate'; exec(open(r'<abs>/Tools/ue59/valley_forest.py').read())"
    python Tools/ue_py.py -c "PHASE='bake'; exec(open(r'<abs>/Tools/ue59/valley_forest.py').read())"     (once generated)

generate   /Game/UE59/PCG_Valley is written anew and executed on a PCG volume over the playable square:
             World Ray Hit Query (down, only actors tagged Ground, the real collision)
             -> for trees, flowers and grass, bushes, rocks each: Surface Sampler -> Sample Texture (the plan's mask
                T_ValleyMask laid over the map: a channel a kind; it holds the rules: no trees on paths, building
                sites, the meadow, the water, the terraces' fields, steep rock; clusters; flowers on the meadow and the
                banks; rocks along the ravine) -> density x noise -> Density Filter -> Transform Points (turn, size)
                -> Bounds -> Self Pruning -> Static Mesh Spawner (a weighted mix of the kinds)
bake       the generated instances are handed to the game: every tree to the level's AVLForest (trunk and crown, the
           crown's kind from the trunk's), flowers, grass, bushes and the plan's wheat as its undergrowth, rocks as
           static mesh actors; then the PCG volume and its components are removed and the level saved. Nothing
           generates at run time; felling and clearing work as on every map.
"""
import json
import math
import os

import unreal

ROOT = os.path.abspath(unreal.Paths.project_dir())
PHASE = globals().get("PHASE", "generate")
UE59 = "/Game/UE59"
MESH = "/Game/Voxel/Meshes/"
HALF = 32000.0
eal = unreal.EditorAssetLibrary
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)

TREES = [("SM_Tree2_D_Trunk", 12), ("SM_Tree2_C_Trunk", 1)]
# kind: (mask channel, points a square metre, keep above, half extent for pruning cm, scale min, max, meshes[, mask])
# The ground cover (2 Dec: grass, tall grass, then a few flowers; valley_plan.py's ground_cover) reads T_ValleyCover;
# its points a square metre are the plan's COVER_P, its keep the plan's COVER_KEEP.
KINDS = dict(
    trees=("RED", 0.4, 0.2, 280.0, 0.72, 1.25, TREES),          # (pruned to 5.6 m apart: single crowns with sky between)
    grass=("RED", 1.2, 0.25, 22.0, 0.8, 1.25, [("SM_GrassTuft_A", 2), ("SM_GrassTuft_B", 3), ("SM_GrassTuft_C", 2)], "T_ValleyCover"),
    tallgrass=("GREEN", 0.8, 0.25, 30.0, 0.85, 1.3, [("SM_TallGrass_A", 1), ("SM_TallGrass_B", 1)], "T_ValleyCover"),
    flowers=("BLUE", 0.6, 0.25, 26.0, 0.85, 1.3, [("SM_Flowers_A", 1), ("SM_Flowers_B", 1), ("SM_Flowers_C", 1), ("SM_Flowers_D", 1)], "T_ValleyCover"),
    bushes=("ALPHA", 0.09, 0.2, 110.0, 0.8, 1.3, [("SM_Bush_A", 1), ("SM_Bush_B", 1), ("SM_Bush_C", 1)]),
    rocks=("BLUE", 0.09, 0.3, 170.0, 0.55, 1.15, [("SM_Rock_A", 1), ("SM_Rock_B", 2), ("SM_Rock_C", 3), ("SM_Rock_D", 2), ("SM_Rock_E", 1)]),
)


def _entry(mesh, weight=1):
    e = unreal.PCGMeshSelectorWeightedEntry()
    e.import_text('(Descriptor=(StaticMesh="%s%s.%s"),Weight=%d)' % (MESH, mesh, mesh, weight))
    return e


def pcg_graph():
    path = UE59 + "/PCG_Valley"
    if eal.does_asset_exist(path):
        eal.delete_asset(path)
    graph = unreal.AssetToolsHelpers.get_asset_tools().create_asset("PCG_Valley", UE59, unreal.PCGGraph, unreal.PCGGraphFactory())

    def node(cls, **props):
        n, settings = graph.add_node_of_type(cls)
        for k, v in props.items():
            settings.set_editor_property(k, v)
        return n

    ray = node(unreal.PCGWorldRayHitSettings)
    qp = ray.get_settings().get_editor_property("query_params")
    qp.set_editor_property("trace_complex", True)
    qp.set_editor_property("actor_tags_list", "Ground")
    for name in ("INCLUDE", "INCLUDE_TAGGED_CONTENT"):
        if hasattr(unreal.PCGWorldQueryFilter, name):
            qp.set_editor_property("actor_tag_filter", getattr(unreal.PCGWorldQueryFilter, name))
    ray.get_settings().set_editor_property("query_params", qp)
    print("ray:", ray.get_settings().get_editor_property("query_params").export_text()[-330:])
    noise_cls = getattr(unreal, "PCGDensityNoiseSettings", None) or unreal.PCGAttributeNoiseSettings
    for kind, (channel, per_m2, keep, extent, s0, s1, meshes, *more) in KINDS.items():
        mask = eal.load_asset(UE59 + "/" + (more[0] if more else "T_ValleyMask"))
        ss = node(unreal.PCGSurfaceSamplerSettings, points_per_squared_meter=per_m2, point_extents=unreal.Vector(extent, extent, extent), looseness=1.0)
        graph.add_edge(ray, "Out", ss, "Surface")
        tex = node(unreal.PCGTextureSamplerSettings, texture=mask, color_channel=getattr(unreal.PCGTextureColorChannel, channel), use_density_source_channel=True,
                   use_absolute_transform=True, force_editor_only_cpu_sampling=True, synchronous_load=True, filter=unreal.PCGTextureFilter.POINT,
                   transform=unreal.Transform(location=unreal.Vector(0, 0, 0), rotation=unreal.Rotator(0, 0, 0), scale=unreal.Vector(HALF, HALF, 1.0)))
        st = node(unreal.PCGSampleTextureSettings, density_merge_function=unreal.PCGDensityMergeOperation.SET)
        graph.add_edge(ss, "Out", st, "Point")
        graph.add_edge(tex, "Out", st, "BaseTexture")
        rnd = node(noise_cls, mode=unreal.PCGAttributeNoiseMode.MULTIPLY, noise_min=0.0, noise_max=1.0)
        graph.add_edge(st, "Out", rnd, "In")
        flt = node(unreal.PCGDensityFilterSettings, lower_bound=keep, upper_bound=1.0)
        graph.add_edge(rnd, "Out", flt, "In")
        xf = node(unreal.PCGTransformPointsSettings, rotation_min=unreal.Rotator(roll=0, pitch=0, yaw=0), rotation_max=unreal.Rotator(roll=0, pitch=0, yaw=360),
                  absolute_rotation=True, scale_min=unreal.Vector(s0, s0, s0), scale_max=unreal.Vector(s1, s1, s1), uniform_scale=True)
        graph.add_edge(flt, "Out", xf, "In")
        bm = node(unreal.PCGBoundsModifierSettings, mode=unreal.PCGBoundsModifierMode.SET, bounds_min=unreal.Vector(-extent, -extent, 0.0), bounds_max=unreal.Vector(extent, extent, 100.0))
        graph.add_edge(xf, "Out", bm, "In")
        pr = node(unreal.PCGSelfPruningSettings)
        graph.add_edge(bm, "Out", pr, "In")
        sp = node(unreal.PCGStaticMeshSpawnerSettings)
        sel = sp.get_settings().get_editor_property("mesh_selector_parameters")
        sel.set_editor_property("mesh_entries", [_entry(m, w) for m, w in meshes if eal.does_asset_exist(MESH + m)])
        sp.get_settings().set_editor_property("apply_mesh_bounds_to_points", False)
        graph.add_edge(pr, "Out", sp, "In")
    eal.save_asset(path, only_if_is_dirty=False)
    return graph


def volume():
    for a in eas.get_all_level_actors():
        if isinstance(a, unreal.PCGVolume):
            return a
    return None


def generate():
    old = volume()
    if old:
        old.get_component_by_class(unreal.PCGComponent).cleanup_local(True)
        eas.destroy_actor(old)
    graph = pcg_graph()
    vol = eas.spawn_actor_from_class(unreal.PCGVolume, unreal.Vector(0, 0, 2000.0))
    vol.set_actor_label("PCG_Valley")
    vol.set_actor_scale3d(unreal.Vector(HALF / 100.0 - 0.02, HALF / 100.0 - 0.02, 60.0))
    comp = vol.get_component_by_class(unreal.PCGComponent)
    comp.set_graph(graph)
    unreal.valley_pcg = unreal.get_editor_subsystem(unreal.PCGEditorSubsystem).execute_graph_instance(comp)
    print("pcg: %d nodes, generating on %s" % (len(graph.nodes), vol.get_actor_label()))


def harvest():
    """mesh name -> [Transform] of every PCG-made instance in the level."""
    out = {}
    for a in eas.get_all_level_actors():
        if isinstance(a, unreal.VLForest):
            continue
        for c in a.get_components_by_class(unreal.InstancedStaticMeshComponent):
            if not c.static_mesh:
                continue
            ts = out.setdefault(c.static_mesh.get_name(), [])
            for i in range(c.get_instance_count()):
                ts.append(c.get_instance_transform(i, True))
    return out


CULL = {"SM_GrassTuft": 400.0, "SM_TallGrass": 440.0, "SM_Flowers": 440.0}
NO_SHADOW = ("SM_GrassTuft", "SM_TallGrass", "SM_Flowers")


def bake():
    layout = json.load(open(os.path.join(ROOT, "SourceArt", "valley.json")))
    made = harvest()
    print("pcg made: " + ", ".join("%s %d" % (k, len(v)) for k, v in sorted(made.items())))
    if not any(k.startswith("SM_Tree") for k in made):
        raise RuntimeError("the PCG graph has not generated (yet): no trees")
    kinds = {}
    for name, ts in made.items():
        if name.startswith("SM_Tree") and name.endswith("_Trunk"):
            kinds.setdefault(name, []).extend(ts)
            kinds.setdefault(name.replace("_Trunk", "_Leaves"), []).extend(ts)
        elif name.startswith(("SM_Flowers", "SM_GrassTuft", "SM_TallGrass", "SM_Bush")):
            kinds.setdefault(name, []).extend(ts)
    for it in layout["instances"]:                       # the plan's own: the trees that frame the picture, the wheat
        if it["mesh"].startswith("SM_Tree") or it.get("group") == "plants":
            sc = it.get("scale", 1.0)
            x, y, z = it["pos"]
            kinds.setdefault(it["mesh"], []).append(unreal.Transform(location=unreal.Vector(x * 100.0, -y * 100.0, z * 100.0),
                                                                     rotation=unreal.Rotator(roll=0, pitch=0, yaw=-it.get("yaw", 0.0)), scale=unreal.Vector(sc, sc, sc)))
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
                c.set_editor_property("world_position_offset_disable_distance", 6000)
    rocks = 0
    for name, ts in made.items():
        if not name.startswith("SM_Rock"):
            continue
        sm = eal.load_asset(MESH + name)
        for t in ts:
            a = eas.spawn_actor_from_object(sm, t.translation - unreal.Vector(0, 0, 12.0 * t.scale3d.z), t.rotation.rotator())
            a.set_actor_scale3d(t.scale3d)
            a.set_folder_path("Valley/Boulders")
            a.static_mesh_component.set_mobility(unreal.ComponentMobility.STATIC)
            rocks += 1
    vol = volume()
    if vol:
        vol.get_component_by_class(unreal.PCGComponent).cleanup_local(True)
        eas.destroy_actor(vol)
    left = sum(len(v) for v in harvest().values())
    les.save_current_level()
    print("forest baked: %d trees, %d plants in %d instanced kinds, %d boulders; PCG instances left in the level: %d" % (n["trees"], n["plants"], len(kinds), rocks, left))


if PHASE == "generate":
    generate()
elif PHASE == "bake":
    bake()
elif PHASE == "count":
    print("pcg made: " + ", ".join("%s %d" % (k, len(v)) for k, v in sorted(harvest().items())))
