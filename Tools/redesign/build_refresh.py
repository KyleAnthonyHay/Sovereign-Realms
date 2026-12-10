"""The map refresh in the open 5.9 editor (10 Dec 2026; Docs/UE59/MAP_REFRESH.md): puts Highcliff Reach's ground, cliffs
and Foliage Type 1 into a map of the older Valley plans, from Tools/redesign/refresh_plan.py's output.

    python Tools/ue_py.py -c "MAP='valley2'; exec(open(r'<abs>/Tools/redesign/build_refresh.py', encoding='utf-8').read())" 3600
    ... STEPS=['level']        a part of it; ONLY=['SM_Valley2RD_Rock']: meshes whose names start so

MAP: valley (L_Valley) or valley2 (L_ValleyV2). STEPS (default materials, meshes, level; in this order):
  ground     (not in the default) the shared M_RD_Ground made again (after a change of build_look.py's GROUND_CODE)
  materials  the masks (SourceArt/Redesign/<Name>/T_<Name>RD_MaskA/B.png) and MI_<Name>RD_Ground, an instance of the
             shared M_RD_Ground with Highcliff's own greens (GRASS_TINT, GRASS_WARM, GRASS_DRY, Warm 1) and its path
  meshes     Saved/MapRefresh/<Name>/*.glb -> /Game/Redesign/<Name>: the ground (Nanite, every triangle kept and its
             fallback whole: its collision is its faces), the natural rock (MI_HC_rock) and the cut stone (MI_HC_stone)
             over the faces (Nanite, the fallback trimmed: nothing collides with them), the decor's blockers
  level      in the level, and nothing else of it touched:
             - the ground actors (tag Ground) take the new meshes: the same heights, the same place;
             - the rock and the cut stone are placed (folder Refresh), the blockers hidden, pawns only;
             - the old cover (SM_GrassTuft, SM_TallGrass, SM_Flowers, SM_Bush) is emptied out of the level's forest; its
               trees and wheat are not touched;
             - a second AVLForest, ForestRD, takes Type 1's plants, stones and vines (Saved/MapRefresh/<Name>/scatter.*)
               with Highcliff's cull distances, no shadow on what is small, MI_HC_plants on the cards;
             - Lanternwick Falls: the redesign slice's own dressing chunks go (the whole map is dressed now);
             - the lands round the map take the redesign's far ground (MI_RD_far_*), so the map's edge is no seam
  light      (not in the default) the level's sun takes Highcliff's light: see LIGHT below
  daylook    (not in the default) the level takes Highcliff's WHOLE light, the Redesign day look: see daylook()
  reseat     (not in the default; first run on Lanternwick Vale, 10 Dec 2026) after a plan's change of the ground: every
             static mesh, lamp and tree of the level whose ground moved more than 2 cm goes up or down with it
             (Saved/MapRefresh/<Name>/dz.f32: `refresh_plan.py <map> --dz <old record>`). Nothing over water is moved
             (a bridge stands at its deck's height); the ground, the water, the scenery and the Refresh folder are left.
             ONCE ONLY: a second run would move everything again, so the level's world settings get the tag
             Reseat:<the dz file's hash> and a run that finds it stops (FORCE=True to run anyway)
  scenery    (not in the default) only the last part of `level`: the lands round the map take the redesign's far ground
             again, after their meshes were baked again (Lanternwick Vale's ring of crowns: valley_plan.py --ring,
             build_valley.py STEPS=['terrain'] ONLY=['SM_ValleyRing']). RING_SHADOWS=True: both rings cast shadows
             (the Vale's second ring did not while it was a flat blanket of leaves). FAR_GRASS=(r, g, b): the lands'
             grass is this map's own MI_<Name>RD_far_grass, the shared MI_RD_far_grass with that tint (as Highcliff's
             MI_HC_far_grass: the shared one is a lime beside the maps' deep green); it stays once made, and `level`
             puts the shared one back, so run `scenery` after every `level`
  props      (not in the default) a map's own small things from its plan's "props" (Lanternwick Vale: spoil heaps,
             barrels, a crate and planks at each mine, signposts where the roads part), with their blockers; made
             again on every run, and to be run after every `level` (which empties the Refresh folder)
  perf       (not in the default) the performance pass's level rules on this level (small props, wheat and the water's
             surface out of the Lumen scene, no shadow from the wheat, sway off beyond 45 m): after water2_bodies.py
The redesign's helpers are Tools/redesign/build_look.py's (run here with no steps of its own).
"""
import array
import json
import os

import unreal

ROOT = os.path.abspath(unreal.Paths.project_dir())
if unreal.get_editor_subsystem(unreal.LevelEditorSubsystem) is None:
    raise RuntimeError("the editor's, not a game's")
MAP = globals().get("MAP", "valley2")
STEPS = globals().get("STEPS") or ["materials", "meshes", "level"]
ONLY = globals().get("ONLY")
CFG = dict(
    valley=dict(name="Valley", level="/Game/Maps/L_Valley", old="/Game/UE59/Valley", scenery=("SM_ValleyRing", "SM_ValleyFar")),
    valley2=dict(name="Valley2", level="/Game/Maps/L_ValleyV2", old="/Game/UE59/Valley2", scenery=("SM_Valley2Ring", "SM_Valley2Far")),
)[MAP]
NAME = CFG["name"]
PRE = "SM_%sRD_" % NAME
DST = "/Game/Redesign/" + NAME
HC = "/Game/Redesign/Highcliff"
SRC = os.path.join(ROOT, "Saved", "MapRefresh", NAME)
B = {"STEPS": ["-"], "SAFE_ROOT": "", "__name__": "build_look"}
exec(open(os.path.join(ROOT, "Tools", "redesign", "build_look.py"), encoding="utf-8").read(), B)
eal, eas, les, mel = B["eal"], B["eas"], B["les"], B["mel"]
MAT, MESH = B["MAT"], B["MESH"]
sms = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
rd = json.load(open(os.path.join(ROOT, "SourceArt", "Redesign", MAP + "_rd.json")))
# Highcliff's own numbers (Tools/redesign/build_highcliff.py): one look on the three maps
GRASS_TINT, GRASS_WARM, GRASS_DRY = (0.24, 0.25, 0.28), (0.6, 0.4, 0.33), (1.5, 0.6, 1.2)
CULL = {"SM_RD_Grass": 11000.0, "SM_RD_Weed": 11000.0, "SM_RD_TallGrass": 15000.0, "SM_RD_Fern": 17000.0, "SM_RD_Bluebell": 17000.0, "SM_RD_Poppy": 17000.0,
        "SM_RD_WhiteFlower": 17000.0, "SM_RD_Bush": 40000.0, "SM_RD_Pebble": 6000.0, "SM_RD_Cobble": 9000.0, "SM_RD_Vine": 17000.0, "SM_RD_Rubble": 26000.0,
        "SM_RD_CutBlock": 26000.0}
NO_SHADOW = ("SM_RD_Grass", "SM_RD_Weed", "SM_RD_TallGrass", "SM_RD_Fern", "SM_RD_Bluebell", "SM_RD_Poppy", "SM_RD_WhiteFlower", "SM_RD_Bush", "SM_RD_Pebble",
             "SM_RD_Cobble", "SM_RD_Vine")
TURF_STEP = 16.5                                   # (texels: a step of half a metre or less is turf all the way down; build_look.py GROUND_CODE)
SWAY_OFF = 4500                                    # (cm: the performance pass's distance for the cards' sway)
OLD_COVER = ("SM_GrassTuft", "SM_TallGrass", "SM_Flowers", "SM_Bush_")
SLICE_DRESSING = ("Redesign/Facing", "Redesign/Scatter", "Redesign/Pebbles", "Redesign/Flowers", "Redesign/Plants", "Redesign/Ferns", "Redesign/Bushes")
FAR = {"grass": "far_grass", "grass_side": "far_grass", "dirt": "far_dirt", "stone": "far_stone", "stone_mossy": "far_stone", "cobble": "far_stone", "gravel": "far_gravel",
       "path": "far_sand"}
# the light (STEPS=['light']): Highcliff's second-pass warmth as the level's own numbers of the day and night (its sun's
# DN: tags, UVLDayNight): the gold from a higher sun, deeper and stronger, the low sun's fill less blue
LIGHT = globals().get("LIGHT") or dict(GoldFrom=14.0, GoldTo=40.0, GoldR=1.0, GoldG=0.62, GoldB=0.32, GoldBoost=1.2, GoldHaze=1.4, LowSunBlue=0.4)


def leave_level():
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    if world and world.get_name() == CFG["level"].rsplit("/", 1)[-1]:
        les.load_level("/Engine/Maps/Entry")
        unreal.SystemLibrary.collect_garbage()


def open_level(fresh=False):
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    if fresh or not world or world.get_name() != CFG["level"].rsplit("/", 1)[-1]:
        les.load_level(CFG["level"])


def materials():
    masks = []
    for name in ("T_%sRD_MaskA" % NAME, "T_%sRD_MaskB" % NAME):
        tex = B["import_png"](os.path.join(ROOT, "SourceArt", "Redesign", NAME, name + ".png"), DST)
        tex.set_editor_property("srgb", True)
        tex.set_editor_property("srgb", False)
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_VECTOR_DISPLACEMENTMAP)
        tex.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
        tex.set_editor_property("filter", unreal.TextureFilter.TF_BILINEAR)
        tex.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
        tex.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
        tex.set_editor_property("never_stream", True)
        eal.save_loaded_asset(tex, False)
        masks.append(tex)
    mi = B["instance"]("MI_%sRD_Ground" % NAME, eal.load_asset(MAT + "/M_RD_Ground"), DST)
    mel.set_material_instance_texture_parameter_value(mi, "MaskA", masks[0])
    mel.set_material_instance_texture_parameter_value(mi, "MaskB", masks[1])
    m = rd["mask"]
    mel.set_material_instance_vector_parameter_value(mi, "MaskOrigin", unreal.LinearColor(m["x0"], m["y0"], m["size"], 1.0))
    for k, v in (("GrassTint", GRASS_TINT), ("GrassWarm", GRASS_WARM), ("GrassDry", GRASS_DRY)):
        mel.set_material_instance_vector_parameter_value(mi, k, unreal.LinearColor(v[0], v[1], v[2], 1.0))
    mel.set_material_instance_scalar_parameter_value(mi, "Warm", 1.0)
    mel.set_material_instance_scalar_parameter_value(mi, "DryTufts", 0.14)
    mel.set_material_instance_scalar_parameter_value(mi, "TurfStep", TURF_STEP)
    pt = eal.load_asset(HC + "/T_HC_path")                     # (Highcliff's warm earth path, shared)
    if pt:
        mel.set_material_instance_texture_parameter_value(mi, "PathTex", pt)
    mel.update_material_instance(mi)
    eal.save_loaded_asset(mi, False)
    print("materials: %s, masks %s" % (mi.get_name(), [t.get_name() for t in masks]))
    return mi


def nanite(mesh, whole):
    """Crisp voxel Nanite as the performance pass set it (Tools/ue59/enable_voxel_nanite.py): every triangle kept; the
    fallback whole where the mesh's faces are its collision, trimmed to 2 % where nothing collides with it
    (Tools/ue59/trim_nanite_fallbacks.py)."""
    ns = sms.get_nanite_settings(mesh)
    ns.enabled = True
    ns.keep_percent_triangles = 1.0
    ns.trim_relative_error = 0.0
    ns.fallback_target = unreal.NaniteFallbackTarget.PERCENT_TRIANGLES
    ns.fallback_percent_triangles = 1.0 if whole else 0.02
    ns.fallback_relative_error = 0.0
    sms.set_nanite_settings(mesh, ns, apply_changes=True)
    if not mesh.has_valid_nanite_data():
        raise RuntimeError("no Nanite data for " + mesh.get_name())
    return mesh.get_num_nanite_triangles()


def meshes():
    leave_level()
    gmi = eal.load_asset(DST + "/MI_%sRD_Ground" % NAME) or materials()
    rock, stone = eal.load_asset(HC + "/MI_HC_rock"), eal.load_asset(HC + "/MI_HC_stone")
    names = [(k, n) for k in ("ground", "rock", "cut", "blockers") for n in rd["chunks"].get(k, [])]
    done, tris = 0, 0
    with unreal.ScopedSlowTask(len(names), "The refresh's meshes") as task:
        task.make_dialog(False)
        for kind, name in names:
            task.enter_progress_frame(1)
            if ONLY and not name.startswith(tuple(ONLY)):
                continue
            path = os.path.join(SRC, name + ".glb")
            if not os.path.exists(path):
                print("NO FILE", path)
                continue
            r = B["import_mesh"](path, DST, gmi)
            if not r:
                continue
            sm = r[0]
            if kind in ("rock", "cut"):
                mi = rock if kind == "rock" else stone
                new = []
                for m in sm.get_editor_property("static_materials"):
                    slot = str(m.get_editor_property("material_slot_name"))
                    use = mi if slot in ("RD_stone", "stone") and mi else m.get_editor_property("material_interface")
                    new.append(unreal.StaticMaterial(material_interface=use, material_slot_name=m.get_editor_property("material_slot_name"), uv_channel_data=m.get_editor_property("uv_channel_data")))
                sm.set_editor_property("static_materials", new)
            if kind == "ground":
                tris += nanite(sm, True)
            elif kind in ("rock", "cut"):
                tris += nanite(sm, False)
            eal.save_loaded_asset(sm, False)
            done += 1
    gone = 0
    if not ONLY:                                               # (what an earlier plan made and this one did not)
        keep = set(n for _, n in names)
        for path in eal.list_assets(DST, recursive=False, include_folder=False):
            nm = path.rsplit("/", 1)[-1].split(".")[0]
            if nm.startswith(PRE) and nm not in keep:
                eal.delete_asset(path.split(".")[0])
                gone += 1
    print("meshes: %d imported, %d Nanite triangles; %d old ones deleted" % (done, tris, gone))


def read_scatter():
    index = json.load(open(os.path.join(SRC, "scatter.json")))
    kinds = {}
    with open(os.path.join(SRC, "scatter.f32"), "rb") as f:
        for e in index:
            a = array.array("f")
            a.frombytes(f.read(4 * 5 * e["count"]))
            kinds[e["mesh"]] = [unreal.Transform(location=unreal.Vector(a[i] * 100.0, -a[i + 1] * 100.0, a[i + 2] * 100.0), rotation=unreal.Rotator(roll=0, pitch=0, yaw=-a[i + 3]),
                                                 scale=unreal.Vector(a[i + 4], a[i + 4], a[i + 4])) for i in range(0, 5 * e["count"], 5)]
    return kinds


def level():
    open_level(True)
    out = {}
    # ---- the ground: the same actors, the new meshes
    ground = {}
    for a in eas.get_all_level_actors():
        if isinstance(a, unreal.StaticMeshActor) and a.actor_has_tag("Ground") and a.static_mesh_component.static_mesh:
            n = a.static_mesh_component.static_mesh.get_name()
            if "Ground_" in n and n.startswith(("SM_%sGround_" % NAME, "SM_V2Slice_Ground_", PRE + "Ground_")):
                ground[n.rsplit("Ground_", 1)[1]] = a
    swapped = 0
    for name in rd["chunks"]["ground"]:
        key = name.rsplit("Ground_", 1)[1]
        sm = eal.load_asset(DST + "/" + name)
        if key in ground and sm:
            c = ground[key].static_mesh_component
            c.set_static_mesh(sm)
            for i in range(c.get_num_materials()):             # (no override left from the old mesh's slots)
                c.set_material(i, None)
            ground[key].set_actor_label(name)
            swapped += 1
        else:
            print("NO GROUND ACTOR OR MESH for", name)
    out["ground"] = swapped
    # ---- what an earlier run placed, and the slice's own dressing
    gone = 0
    for a in eas.get_all_level_actors():
        f = str(a.get_folder_path())
        if f.startswith("Refresh") or f.startswith(SLICE_DRESSING) or (isinstance(a, unreal.VLForest) and a.get_actor_label() == "ForestRD"):
            eas.destroy_actor(a)
            gone += 1
        elif f.startswith("Redesign/Blockers") and isinstance(a, unreal.StaticMeshActor) and a.static_mesh_component.static_mesh \
                and a.static_mesh_component.static_mesh.get_name().endswith("Decor_Col"):
            eas.destroy_actor(a)
            gone += 1
    out["removed"] = gone
    # ---- the rock and the cut stone over the faces; the decor's blockers
    static = B["static"]
    n = 0
    for kind in ("rock", "cut"):
        for name in rd["chunks"].get(kind, []):
            a = static(DST + "/" + name, "Refresh/" + kind.capitalize(), collide=False, shadow=True)
            if a is None:
                print("MISSING", name)
                continue
            n += 1
    out["facing"] = n
    for name in rd["chunks"].get("blockers", []):
        a = static(DST + "/" + name, "Refresh/Blockers", shadow=False)
        if a:
            a.set_actor_hidden_in_game(True)
            c = a.static_mesh_component
            c.set_editor_property("use_default_collision", False)
            c.set_collision_response_to_all_channels(unreal.CollisionResponseType.ECR_IGNORE)
            c.set_collision_response_to_channel(unreal.CollisionChannel.ECC_PAWN, unreal.CollisionResponseType.ECR_BLOCK)
            c.set_editor_property("affect_dynamic_indirect_lighting", False)
            c.set_editor_property("affect_distance_field_lighting", False)
            c.set_visibility(False)
    # ---- the old cover out of the level's own forest (its trees and wheat stay as they are)
    emptied = {}
    for a in eas.get_all_level_actors():
        if isinstance(a, unreal.VLForest):
            for k in a.get_editor_property("kinds"):
                c = k.get_editor_property("component")
                if c and c.static_mesh and c.static_mesh.get_name().startswith(OLD_COVER) and c.get_instance_count():
                    emptied[c.static_mesh.get_name()] = emptied.get(c.static_mesh.get_name(), 0) + c.get_instance_count()
                    c.clear_instances()
    out["old cover emptied"] = sum(emptied.values())
    # ---- Type 1: the plants, stones and vines
    kinds = read_scatter()
    forest = eas.spawn_actor_from_class(unreal.VLForest, unreal.Vector(0, 0, 0))
    forest.set_actor_label("ForestRD")
    forest.set_folder_path("Refresh")
    plants_mi = eal.load_asset(HC + "/MI_HC_plants")
    rock = eal.load_asset(HC + "/MI_HC_rock")
    np_, ns_ = 0, 0
    for name in sorted(kinds):
        sm = eal.load_asset(MESH + "/" + name)
        if sm is None:
            print("missing mesh", name)
            continue
        cull = next((v for k, v in CULL.items() if name.startswith(k)), 0.0)
        c = forest.add_kind(sm, kinds[name], unreal.VLForestPart.UNDERGROWTH, 0.0, False, not name.startswith(NO_SHADOW), cull)
        if not c:
            continue
        cards = False
        for i, slot in enumerate(c.get_material_slot_names()):
            if "plants" in str(slot) and plants_mi:
                c.set_material(i, plants_mi)
                cards = True
            elif str(slot) in ("RD_stone", "stone") and rock and name.startswith(("SM_RD_Rubble", "SM_RD_Pebble")):
                c.set_material(i, rock)                        # (the land's own stone: as the cliffs it fell from)
        if cards or name.startswith(("SM_RD_Bluebell", "SM_RD_Poppy", "SM_RD_WhiteFlower")):
            c.set_editor_property("world_position_offset_disable_distance", SWAY_OFF)
        c.set_editor_property("affect_distance_field_lighting", False)      # (small decor: out of the distance fields and the Lumen scene)
        c.set_editor_property("affect_dynamic_indirect_lighting", False)
        if name.startswith(("SM_RD_Grass", "SM_RD_Weed", "SM_RD_TallGrass", "SM_RD_Fern", "SM_RD_Bluebell", "SM_RD_Poppy", "SM_RD_WhiteFlower", "SM_RD_Bush", "SM_RD_Vine")):
            np_ += len(kinds[name])
        else:
            ns_ += len(kinds[name])
    out["plants"], out["stones"] = np_, ns_
    # ---- the lands round the map: the redesign's far ground under the same crowns
    far = 0
    for a in eas.get_all_level_actors():
        if isinstance(a, unreal.StaticMeshActor) and a.actor_has_tag("Backdrop") and a.static_mesh_component.static_mesh \
                and a.static_mesh_component.static_mesh.get_name().startswith(CFG["scenery"]):
            c = a.static_mesh_component
            for i, slot in enumerate(c.get_material_slot_names()):
                mi = eal.load_asset(MAT + "/MI_RD_" + FAR[str(slot)]) if str(slot) in FAR else None
                if mi:
                    c.set_material(i, mi)
                    far += 1
    out["scenery slots"] = far
    les.save_current_level()
    print("%s refreshed: %s; old cover %s" % (NAME, out, emptied))


def light():
    open_level()
    for a in eas.get_all_level_actors():
        if isinstance(a, unreal.DirectionalLight):
            c = a.get_component_by_class(unreal.DirectionalLightComponent)
            if c and c.get_editor_property("atmosphere_sun_light"):
                keep = [t for t in a.tags if not str(t).startswith("DN:")]
                a.tags = keep + [unreal.Name("DN:%s=%g" % (k, v)) for k, v in sorted(LIGHT.items())]
                les.save_current_level()
                print("sun tags:", [str(t) for t in a.tags])
                return
    print("NO SUN")


def reseat():
    path = os.path.join(SRC, "dz.f32")
    dz = array.array("f")
    with open(path, "rb") as f:
        dz.frombytes(f.read())
    n = int(round(len(dz) ** 0.5))
    half = rd["half"]
    cell = 2.0 * half / n

    def at(x_cm, y_cm):
        i = min(max(int((x_cm / 100.0 + half) / cell), 0), n - 1)
        j = min(max(int((-y_cm / 100.0 + half) / cell), 0), n - 1)
        return dz[j * n + i]

    open_level()
    import hashlib
    mark = "Reseat:" + hashlib.md5(open(path, "rb").read()).hexdigest()[:12]
    ws = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world().get_world_settings()
    if any(str(t) == mark for t in ws.tags) and not globals().get("FORCE"):
        print("reseat: ALREADY DONE for this dz (%s on the world settings); nothing moved" % mark)
        return
    moved = {"actors": 0, "lamps": 0, "instances": 0}
    skip_folders = ("Terrain", "Scenery", "Bounds", "Water2", "Refresh", "Markers")
    for a in eas.get_all_level_actors():
        folder = str(a.get_folder_path())
        if folder.startswith(skip_folders) or any(a.actor_has_tag(t) for t in ("Ground", "Water", "Backdrop", "Name:Bridge")):
            continue
        if isinstance(a, unreal.VLForest):
            for k in a.get_editor_property("kinds"):
                c = k.get_editor_property("component")
                if not c or not c.static_mesh:
                    continue
                todo = []
                for i in range(c.get_instance_count()):
                    t = c.get_instance_transform(i, True)
                    d = at(t.translation.x, t.translation.y)
                    if abs(d) > 0.02:
                        t.translation = unreal.Vector(t.translation.x, t.translation.y, t.translation.z + d * 100.0)
                        todo.append((i, t))
                for q, (i, t) in enumerate(todo):
                    c.update_instance_transform(i, t, True, q == len(todo) - 1, True)
                moved["instances"] += len(todo)
        elif isinstance(a, (unreal.StaticMeshActor, unreal.PointLight)):
            if isinstance(a, unreal.StaticMeshActor) and a.static_mesh_component.static_mesh and a.static_mesh_component.static_mesh.get_name().startswith(("SM_ValleyBridge", "SM_Bridge", "SM_RD_ArchBridge", "SM_RD_FootBridge")):
                continue
            p = a.get_actor_location()
            d = at(p.x, p.y)
            if abs(d) > 0.02:
                a.set_actor_location(unreal.Vector(p.x, p.y, p.z + d * 100.0), False, True)
                moved["lamps" if isinstance(a, unreal.PointLight) else "actors"] += 1
    ws.tags = [t for t in ws.tags if not str(t).startswith("Reseat:")] + [unreal.Name(mark)]
    les.save_current_level()
    print("reseated: %s (dz from %s)" % (moved, path))


def far_grass_mi():
    """This map's own grass for the lands round it: the shared MI_RD_far_grass with FAR_GRASS as its tint."""
    tint = globals().get("FAR_GRASS")
    path = DST + "/MI_%sRD_far_grass" % NAME
    if not tint:
        return eal.load_asset(path) if eal.does_asset_exist(path) else None
    mi = B["instance"]("MI_%sRD_far_grass" % NAME, eal.load_asset(MAT + "/MI_RD_far_grass"), DST)
    mel.set_material_instance_vector_parameter_value(mi, "Tint", unreal.LinearColor(tint[0], tint[1], tint[2], 1.0))
    mel.update_material_instance(mi)
    eal.save_loaded_asset(mi, False)
    return mi


def scenery():
    own_grass = far_grass_mi()
    open_level()
    far, shadows = 0, 0
    for a in eas.get_all_level_actors():
        if isinstance(a, unreal.StaticMeshActor) and a.actor_has_tag("Backdrop") and a.static_mesh_component.static_mesh                 and a.static_mesh_component.static_mesh.get_name().startswith(CFG["scenery"]):
            c = a.static_mesh_component
            for i in range(c.get_num_materials()):             # (no override left from the mesh's slots as they were)
                c.set_material(i, None)
            for i, slot in enumerate(c.get_material_slot_names()):
                mi = eal.load_asset(MAT + "/MI_RD_" + FAR[str(slot)]) if str(slot) in FAR else None
                if own_grass and str(slot) in ("grass", "grass_side"):
                    mi = own_grass
                if mi:
                    c.set_material(i, mi)
                    far += 1
            if globals().get("RING_SHADOWS") and "Ring" in a.static_mesh_component.static_mesh.get_name():
                c.set_editor_property("cast_shadow", True)
                c.set_editor_property("affect_dynamic_indirect_lighting", True)
                shadows += 1
    les.save_current_level()
    print("%s scenery: %d slots take the far ground (grass: %s), %d ring meshes cast shadows" % (NAME, far, own_grass.get_name() if own_grass else "the shared one", shadows))


def props():
    """A map's own small things from its plan (refresh_plan.props: Lanternwick Vale's spoil heaps, barrels, crates and
    planks at its mines, its signposts), as Highcliff's level places its props: an actor each (folder Refresh/Props),
    the props' warm cut stone on a stone slot, a hidden blocker for what a unit walks round (Refresh/PropBlockers),
    small things out of the distance fields and the Lumen scene (the performance pass's rule). Made again on every
    run; `level` takes the whole Refresh folder away, so run this after it."""
    open_level()
    gone = 0
    for a in eas.get_all_level_actors():
        if str(a.get_folder_path()).startswith(("Refresh/Props", "Refresh/PropBlockers")):
            eas.destroy_actor(a)
            gone += 1
    stone = eal.load_asset(HC + "/MI_HC_stone")
    n = nb = 0
    for p in rd.get("props", []):
        meta = B["meta_of"](p["mesh"])
        a = B["static"](MESH + "/" + p["mesh"], "Refresh/Props", p["pos"], p["yaw"], p["scale"], collide=None if meta.get("collision") == "complex" else False)
        if a is None:
            print("MISSING", p["mesh"])
            continue
        c = a.static_mesh_component
        for i, slot in enumerate(c.get_material_slot_names()):
            if str(slot) in ("RD_stone", "stone") and stone:
                c.set_material(i, stone)
        c.set_editor_property("affect_distance_field_lighting", False)
        c.set_editor_property("affect_dynamic_indirect_lighting", False)
        n += 1
        if meta.get("blockers"):
            b = B["blocker"](p["mesh"], p["pos"], p["yaw"], p["scale"])
            if b:
                b.set_folder_path("Refresh/PropBlockers")
                nb += 1
    les.save_current_level()
    print("%s props: %d placed, %d blockers (%d old actors out)" % (NAME, n, nb, gone))


PERF_NO_LUMEN = ("SM_Wheat", "SM_Fence_Straight", "SM_Fence_Post_Lantern", "SM_LanternPost", "SM_Barrel", "SM_CrateStack", "SM_Port_Bollard", "SM_HayStack", "SM_Rock_C",
                 "SM_Rock_E", "SM_RD_LanternPost", "SM_RD_Rails", "SM_RD_Signpost", "SM_RD_Barrel", "SM_RD_Fence_A", "SM_RD_Crate_A", "SM_RD_Crate_B", "SM_RD_Planks")


def perf():
    """The performance pass's rules for a level (Tools/ue59/enable_voxel_nanite.py, part 3, which names Lanternwick
    Falls and Highcliff only), on this map's level as it stands: small props, the wheat and the water's own surface
    mesh out of the Lumen scene; no shadow from the swaying wheat; the sway of grass, flowers and wheat off beyond
    45 m. To be run after water2_bodies.py (it makes the bodies again, their flags with them) and after `props`."""
    open_level()
    names = PERF_NO_LUMEN + ("SM_%sWater2" % NAME, "SM_%sWaterFar" % NAME)
    sway = ("SM_GrassTuft", "SM_Flowers", "SM_Wheat", "SM_RD_Grass", "SM_RD_Bluebell", "SM_RD_WhiteFlower", "SM_RD_Poppy")
    n = {"lumen": 0, "wheat": 0, "sway": 0}
    for a in eas.get_all_level_actors():
        for c in a.get_components_by_class(unreal.StaticMeshComponent):
            sm = c.static_mesh
            if not sm:
                continue
            m = sm.get_name()
            if m in names and c.get_editor_property("affect_dynamic_indirect_lighting"):
                c.set_editor_property("affect_dynamic_indirect_lighting", False)
                n["lumen"] += 1
            if m == "SM_Wheat" and c.get_editor_property("cast_shadow"):
                c.set_editor_property("cast_shadow", False)
                n["wheat"] += 1
            if m.startswith(sway):
                d = c.get_editor_property("world_position_offset_disable_distance")
                if d == 0 or d > SWAY_OFF:
                    c.set_editor_property("world_position_offset_disable_distance", SWAY_OFF)
                    n["sway"] += 1
    les.save_current_level()
    print("%s perf rules: %s" % (NAME, n))


if "ground" in STEPS:                              # (the shared master again, after a change of build_look.py's GROUND_CODE; then every map's instance)
    B["m_ground"]()
    print("M_RD_Ground made again")
if "materials" in STEPS:
    materials()
if "meshes" in STEPS:
    meshes()
if "level" in STEPS:
    level()
def daylook():
    """The level takes Highcliff's WHOLE light: its sun is tagged DayLook:Redesign (UVLDayNight then sets the sun, the
    sky light, the atmosphere, the fog and the exposure as on Highcliff, the same numbers for the three maps), stands
    where Highcliff's midday sun stands (bearing 230, 55 degrees up: these levels were built at golden hour, 22 degrees
    up, and a sun that low makes the game work a midday out for them), carries Highcliff's own DN: numbers, and the
    height fog loses the old look's second, dense low layer. The level's clouds and sky stay its own.
    Why (10 Dec 2026): M_RD_Ground's deep greens are tuned to that light; under the old Valley light, warmer and
    yellower, the same ground read olive at noon and brown at golden hour (Saved/MapRefresh/compare, the first run)."""
    import math
    open_level()
    bearing, elev = globals().get("SUN_NOON") or (230.0, 55.0)
    b, e = math.radians(bearing), math.radians(elev)
    dx, dy = -math.sin(b) * math.cos(e), math.cos(b) * math.cos(e)
    look = dict(LIGHT)
    look.update(RdSunG=234.0, RdSunB=198.0)
    done = []
    for a in eas.get_all_level_actors():
        if isinstance(a, unreal.DirectionalLight):
            c = a.get_component_by_class(unreal.DirectionalLightComponent)
            if c and c.get_editor_property("atmosphere_sun_light"):
                a.set_actor_rotation(unreal.Rotator(roll=0, pitch=-elev, yaw=math.degrees(math.atan2(dy, dx))), False)
                a.tags = [unreal.Name("DayLook:Redesign")] + [unreal.Name("DN:%s=%g" % (k, v)) for k, v in sorted(look.items())]
                done.append("sun")
        elif isinstance(a, unreal.ExponentialHeightFog):
            c = a.get_component_by_class(unreal.ExponentialHeightFogComponent)
            c.set_editor_property("second_fog_data", unreal.ExponentialHeightFogData(fog_density=0.0, fog_height_falloff=0.2, fog_height_offset=0.0))
            done.append("fog")
    les.save_current_level()
    print("daylook:", done, "sun at bearing %.0f, %.0f degrees up" % (bearing, elev))


if "light" in STEPS:
    light()
if "daylook" in STEPS:
    daylook()
if "reseat" in STEPS:
    reseat()
if "scenery" in STEPS:
    scenery()
if "props" in STEPS:
    props()
if "perf" in STEPS:
    perf()
