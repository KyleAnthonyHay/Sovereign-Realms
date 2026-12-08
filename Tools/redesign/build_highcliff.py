"""Builds /Game/Maps/L_Highcliff (Highcliff Reach) in the open 5.9 editor from the plan's output
(Tools/redesign/highcliff_bake.py, after Tools/redesign/hcassets.py):

    python Tools/ue_py.py -c "SAFE_ROOT='SRMap3Build'; STEPS=['materials','meshes','terrain','level','forest']; exec(open(r'<abs>/Tools/redesign/build_highcliff.py', encoding='utf-8').read())" 7200

STEPS (default all, in this order):
  materials  the slots this map adds to the redesign's (MI_RD_cobble, the scenery's MI_RD_far_*), MI_Highcliff_Ground (the
             masks, the deep green)
  props      Highcliff's own props (SourceArt/Redesign/Meshes/SM_RD_<hcassets>.glb) -> /Game/Redesign/Meshes
  meshes     the level's baked meshes (SourceArt/Redesign/Highcliff/*.glb) -> /Game/Redesign/Highcliff
  terrain    the water and the scenery (Saved/Highcliff/*.bin; Tools/ue59/build_valley.py's baker) -> /Game/UE59/Highcliff
  level      the level: light (the sun tagged DayLook:Redesign), the ground (tag Ground), the facing and dressing, the
             blockers, the props, lamps and the chimney's smoke, the realm's buildings, markers, walls, water, scenery
  forest     every tree and plant (Saved/Highcliff/scatter.*) into the level's AVLForest
  light      (not in the default) the light, sky and clouds again, from SourceArt/Redesign/highcliff.json's sun
QUADS: where the plan's quads are (default <project>/Saved/Highcliff; the side copy's builder points it at the checkout's).
SAFE_ROOT: the script refuses to run in an editor whose project folder does not end with it.
"""
import array
import json
import math
import os

import unreal

ROOT = os.path.abspath(unreal.Paths.project_dir())
SAFE_ROOT = globals().get("SAFE_ROOT", "SRMap3Build")
if SAFE_ROOT and not ROOT.replace("\\", "/").rstrip("/").endswith(SAFE_ROOT):
    raise RuntimeError("build_highcliff.py: this editor's project is %s, not %s" % (ROOT, SAFE_ROOT))
if unreal.get_editor_subsystem(unreal.LevelEditorSubsystem) is None:
    raise RuntimeError("the editor's, not a game's")
STEPS = globals().get("STEPS") or ["materials", "props", "meshes", "terrain", "level", "forest"]
ONLY = globals().get("ONLY")
QUADS_DIR = globals().get("QUADS") or os.path.join(ROOT, "Saved", "Highcliff")
GRASS_TINT = globals().get("GRASS_TINT") or (0.14, 0.24, 0.055)          # (a deep green: the open land catches the whole sky)
ROCK_TINT = globals().get("ROCK_TINT") or (0.54, 0.49, 0.42)          # (a warm grey-brown, as the concept's cliffs)
PLANT_TINT = globals().get("PLANT_TINT") or (0.62, 0.7, 0.46)
MAP = "/Game/Maps/L_Highcliff"
LVL = "/Game/Redesign/Highcliff"

# the redesign's helpers (build_look.py, no steps of its own)
B = {"STEPS": ["-"], "SAFE_ROOT": "", "__name__": "build_look"}
exec(open(os.path.join(ROOT, "Tools", "redesign", "build_look.py"), encoding="utf-8").read(), B)
B["LVL"] = LVL                                             # (the lamps' flicker instances are this level's)
eal, eas, les, mel = B["eal"], B["eas"], B["les"], B["mel"]
MAT, MESH, SRC_RD = B["MAT"], B["MESH"], B["SRC"]
# the Valley's baker (build_valley.py, no steps of its own): the water and the scenery's quads -> Nanite meshes
V = {"VALLEY": "Highcliff", "STEPS": ["-"], "__name__": "build_valley"}
exec(open(os.path.join(ROOT, "Tools", "ue59", "build_valley.py"), encoding="utf-8").read(), V)
V["QUADS"] = QUADS_DIR
L = V["L"]
L["MAP"] = MAP
rd = json.load(open(os.path.join(SRC_RD, "highcliff.json")))
layout = json.load(open(os.path.join(ROOT, "SourceArt", "highcliff.json")))

# the slots this map adds: (texture, scalars, vectors)
EXTRA = {
    "cobble": ("T_RD_cobble", dict(EdgeDark=0.62, EdgeMid=0.86, MossAmount=0.6, MossTop=0.6, MossBase=0.0, MossDrip=0.0, Roughness=0.9), dict(Tint=(1.0, 1.0, 1.0)), "T_RD_moss"),
    "far_grass": ("T_RD_grass", dict(EdgeDark=1.0, EdgeMid=1.0, EdgeLight=1.0, Roughness=0.95, Specular=0.15), dict(Tint=(0.6, 0.82, 0.5)), None),
    "far_stone": ("T_RD_stone", dict(EdgeDark=1.0, EdgeMid=1.0, EdgeLight=1.0, MossAmount=0.0, MossBase=0.18, MossTop=0.0, Roughness=0.92), dict(Tint=(0.8, 0.74, 0.65)), "T_RD_moss"),
    "far_gravel": ("T_RD_gravel", dict(EdgeDark=1.0, EdgeMid=1.0, EdgeLight=1.0, Roughness=0.95), dict(Tint=(1.0, 1.0, 1.0)), None),
    "far_dirt": ("T_RD_dirt", dict(EdgeDark=1.0, EdgeMid=1.0, EdgeLight=1.0, Roughness=0.95), dict(Tint=(1.0, 1.0, 1.0)), None),
    "far_sand": ("T_RD_path", dict(EdgeDark=1.0, EdgeMid=1.0, EdgeLight=1.0, Roughness=0.95), dict(Tint=(1.15, 1.1, 1.0)), None),
    "far_snow": ("T_RD_paint", dict(EdgeDark=1.0, EdgeMid=1.0, EdgeLight=1.0, Roughness=0.7, Emissive=0.25), dict(Tint=(1.25, 1.3, 1.42)), None),
    "far_leaves": ("T_RD_leaves", dict(EdgeDark=1.0, EdgeMid=1.0, EdgeLight=1.0, Roughness=0.95, Specular=0.05), dict(Tint=(0.95, 1.05, 0.95)), None),
}
FAR = {"grass": "far_grass", "grass_side": "far_grass", "dirt": "far_dirt", "stone": "far_stone", "stone_mossy": "far_stone", "cobble": "far_stone", "gravel": "far_gravel",
       "snow": "far_snow", "leaves": "far_leaves", "path": "far_sand", "farleaf": "far_leaves"}


def materials():
    block = eal.load_asset(MAT + "/M_RD_Block")
    for slot, (tex, scalars, vectors, moss) in EXTRA.items():
        mi = B["instance"]("MI_RD_" + slot, block)
        mel.set_material_instance_texture_parameter_value(mi, "Tex", eal.load_asset(B["TEX"] + "/" + tex))
        if moss:
            mel.set_material_instance_texture_parameter_value(mi, "MossTex", eal.load_asset(B["TEX"] + "/" + moss))
        for k, v in scalars.items():
            mel.set_material_instance_scalar_parameter_value(mi, k, v)
        for k, v in vectors.items():
            mel.set_material_instance_vector_parameter_value(mi, k, unreal.LinearColor(v[0], v[1], v[2], 1.0))
        mel.update_material_instance(mi)
        eal.save_loaded_asset(mi, False)
    # the cliffs' rock: the stone, a mid grey a little warm (the pale cut stone read white beside the grass from far off)
    mi = B["instance"]("MI_HC_rock", block, LVL)
    mel.set_material_instance_texture_parameter_value(mi, "Tex", eal.load_asset(B["TEX"] + "/T_RD_stone"))
    mel.set_material_instance_texture_parameter_value(mi, "MossTex", eal.load_asset(B["TEX"] + "/T_RD_moss"))
    for k, v in dict(MossAmount=0.85, MossTop=1.2, MossBase=0.05, MossDrip=6.0, EdgeDark=0.5, EdgeMid=0.8, Roughness=0.92).items():
        mel.set_material_instance_scalar_parameter_value(mi, k, v)
    mel.set_material_instance_vector_parameter_value(mi, "Tint", unreal.LinearColor(ROCK_TINT[0], ROCK_TINT[1], ROCK_TINT[2], 1.0))
    mel.set_material_instance_vector_parameter_value(mi, "MossTint", unreal.LinearColor(0.62, 0.72, 0.5, 1.0))
    mel.update_material_instance(mi)
    eal.save_loaded_asset(mi, False)
    # the plants' cards a deeper green than the mine test's (an instance of their own: the mine test keeps its)
    mi = B["instance"]("MI_HC_plants", eal.load_asset(MAT + "/M_RD_Plant"), LVL)
    mel.set_material_instance_vector_parameter_value(mi, "Tint", unreal.LinearColor(PLANT_TINT[0], PLANT_TINT[1], PLANT_TINT[2], 1.0))
    mel.update_material_instance(mi)
    eal.save_loaded_asset(mi, False)
    ground_mi()
    print("materials: %d slots, MI_HC_rock, MI_HC_plants, MI_Highcliff_Ground" % len(EXTRA))


def ground_mi():
    masks = []
    for name in ("T_Highcliff_MaskA", "T_Highcliff_MaskB"):
        tex = B["import_png"](os.path.join(SRC_RD, "Highcliff", name + ".png"), LVL)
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
    mi = B["instance"]("MI_Highcliff_Ground", eal.load_asset(MAT + "/M_RD_Ground"), LVL)
    mel.set_material_instance_texture_parameter_value(mi, "MaskA", masks[0])
    mel.set_material_instance_texture_parameter_value(mi, "MaskB", masks[1])
    m = rd["mask"]
    mel.set_material_instance_vector_parameter_value(mi, "MaskOrigin", unreal.LinearColor(m["x0"], m["y0"], m["size"], 1.0))
    mel.set_material_instance_vector_parameter_value(mi, "GrassTint", unreal.LinearColor(GRASS_TINT[0], GRASS_TINT[1], GRASS_TINT[2], 1.0))
    pt = B["import_png"](os.path.join(SRC_RD, "Highcliff", "T_HC_path.png"), LVL)
    if pt:
        pt.set_editor_property("filter", unreal.TextureFilter.TF_NEAREST)
        pt.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE)
        pt.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_WORLD)
        pt.set_editor_property("srgb", False)
        pt.set_editor_property("srgb", True)
        eal.save_loaded_asset(pt, False)
        mel.set_material_instance_texture_parameter_value(mi, "PathTex", pt)
    mel.update_material_instance(mi)
    eal.save_loaded_asset(mi, False)
    return mi


def leave_level():
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    if world and world.get_name() == MAP.rsplit("/", 1)[-1]:
        les.save_current_level()
        les.load_level("/Engine/Maps/Entry")
        unreal.SystemLibrary.collect_garbage()


HC_PROPS = ["SM_RD_ArchBridge", "SM_RD_FootBridge", "SM_RD_Cottage", "SM_RD_KeepRuin", "SM_RD_WatchtowerRuin", "SM_RD_Sheepfold", "SM_RD_Signpost", "SM_RD_Rails",
            "SM_RD_Rowboat", "SM_RD_Woodpile", "SM_RD_Spoil_A", "SM_RD_Spoil_B", "SM_RD_Boulder_A", "SM_RD_Boulder_B", "SM_RD_Boulder_C"]
HC_PROPS += ["SM_RD_Pine_%s_%s" % (v, p) for v in "ABC" for p in ("Trunk", "Leaves")]


def props_step():
    leave_level()
    names = HC_PROPS
    n = 0
    for name in names:
        if ONLY and not name.startswith(tuple(ONLY)):
            continue
        r = B["import_mesh"](os.path.join(SRC_RD, "Meshes", name + ".glb"), MESH)
        if r:
            n += 1
            if os.path.exists(os.path.join(SRC_RD, "Meshes", name + "_Col.glb")):
                B["import_mesh"](os.path.join(SRC_RD, "Meshes", name + "_Col.glb"), MESH)
    print("props: %d imported" % n)


def meshes_step():
    leave_level()
    gmi = eal.load_asset(LVL + "/MI_Highcliff_Ground") or ground_mi()
    n, tris = 0, 0
    names = [x for kind in rd["chunks"].values() for x in kind]
    with unreal.ScopedSlowTask(len(names), "Highcliff's meshes") as task:
        task.make_dialog(False)
        for name in names:
            task.enter_progress_frame(1)
            if ONLY and not name.startswith(tuple(ONLY)):
                continue
            r = B["import_mesh"](os.path.join(SRC_RD, "Highcliff", name + ".glb"), LVL, gmi)
            if r:
                n += 1
                tris += r[0].get_num_triangles(0)
    # (what an earlier bake made and this one did not: gone, so the folder holds this plan's meshes only)
    gone = 0
    if not ONLY:
        keep = set(names) | set(n_ + "_Col" for n_ in names)
        for path in eal.list_assets(LVL, recursive=False, include_folder=False):
            nm = path.rsplit("/", 1)[-1].split(".")[0]
            if nm.startswith("SM_Highcliff_") and nm not in keep:
                eal.delete_asset(path.split(".")[0])
                gone += 1
    print("meshes: %d imported, %d triangles (LOD 0); %d old ones deleted" % (n, tris, gone))


def terrain_step():
    leave_level()
    V["slot_material"] = lambda slot: eal.load_asset(MAT + "/MI_RD_" + FAR.get(slot, "far_stone"))
    V["terrain"]()


def static(path, folder, pos=(0, 0, 0), yaw=0.0, scale=1.0, collide=None, shadow=True):
    return B["static"](path, folder, pos, yaw, scale, None, collide, shadow)


def level_step():
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    if world and world.get_name() == MAP.rsplit("/", 1)[-1]:
        les.save_current_level()
    L["load_or_new_level"]()
    B["lighting"](rd)
    L["postcard"](layout)
    counts = {}
    # the ground a unit stands on, and what dresses it (no collision); small decor out of the distance fields and Lumen
    for kind, folder, tags, collide, shadow, far in (("ground", "Terrain", ["Ground"], None, True, 0), ("facing", "Dressing/Facing", [], False, True, 0),
                                                     ("scatter", "Dressing/Scatter", [], False, True, 0), ("pebbles", "Dressing/Pebbles", [], False, False, 6000),
                                                     ("plants", "Dressing/Vines", [], False, False, 17000), ("backdrop", "Scenery", ["Backdrop"], False, True, 0)):
        for name in rd["chunks"].get(kind, []):
            a = static(LVL + "/" + name, folder, collide=collide, shadow=shadow)
            if a is None:
                print("MISSING", name)
                continue
            a.tags = [unreal.Name(t) for t in tags]
            c = a.static_mesh_component
            if far:
                c.set_editor_property("ld_max_draw_distance", float(far))
            if kind in ("scatter", "pebbles", "plants"):
                c.set_editor_property("affect_distance_field_lighting", False)
                c.set_editor_property("affect_dynamic_indirect_lighting", False)
            if kind == "plants":
                c.set_editor_property("world_position_offset_disable_distance", 6000)
            if kind in ("facing", "backdrop"):
                rock = eal.load_asset(LVL + "/MI_HC_rock")
                for i, slot in enumerate(c.get_material_slot_names()):
                    if str(slot) in ("RD_stone", "stone") and rock:
                        c.set_material(i, rock)
            counts[kind] = counts.get(kind, 0) + 1
    for name in rd["chunks"].get("blockers", []):
        a = static(LVL + "/" + name, "Blockers", shadow=False)
        if a:
            a.set_actor_hidden_in_game(True)
            c = a.static_mesh_component
            c.set_editor_property("use_default_collision", False)
            c.set_collision_response_to_all_channels(unreal.CollisionResponseType.ECR_IGNORE)
            c.set_collision_response_to_channel(unreal.CollisionChannel.ECC_PAWN, unreal.CollisionResponseType.ECR_BLOCK)
            c.set_visibility(False)
    # the redesign's props: an actor each; a hidden blocker for what a unit walks round; lamps where lanterns hang
    nl = nb = 0
    for p in rd["props"]:
        meta = B["meta_of"](p["mesh"])
        solid = meta.get("collision") == "complex"
        a = static(MESH + "/" + p["mesh"], "Props", p["pos"], p["yaw"], p["scale"], collide=None if solid else False)
        if a is None:
            print("MISSING", p["mesh"])
            continue
        if p.get("tags"):
            a.tags = [unreal.Name(t) for t in p["tags"]]
        if "Backdrop" in p.get("tags", []):
            a.set_folder_path("Scenery")
        elif meta.get("blockers") and B["blocker"](p["mesh"], p["pos"], p["yaw"], p["scale"]):
            nb += 1
        for (lx, ly, lz, size) in meta.get("lights", []):
            B["lamp"](B["world_of"]((lx, ly, lz), p["pos"], p["yaw"], p["scale"]), size, nl)
            nl += 1
    # the chimney's smoke: the game's soft wisp (NS_Chimney_Smoke), sparse
    ns = eal.load_asset("/Game/FX/vfx/NS_Chimney_Smoke")
    for (x, y, z) in rd.get("smoke", []):
        if ns:
            a = eas.spawn_actor_from_object(ns, B["vec"](x, y, z), unreal.Rotator(0, 0, 0))
            a.set_folder_path("Ambience")
            a.set_actor_label("ChimneySmoke")
    # the realm's buildings (castles, towers, farms, the well, hay, wheat), markers, the map's walls (the old builder's)
    red = eal.load_asset("/Game/Voxel/Materials/MI_Vox_cloth_Enemy")
    placed, teams = 0, {}
    for it in layout["instances"]:
        x, y, z = it["pos"]
        sc = it.get("scale3") or [it.get("scale", 1.0)] * 3
        a = L["place"](it["mesh"], x, y, z, it.get("yaw", 0.0), sc, "Realm/" + it.get("group", "village").capitalize())
        if a is None:
            print("MISSING", it["mesh"])
            continue
        placed += 1
        tags = list(a.tags)
        if "team" in it:
            tags.append(unreal.Name("Team:%s" % it["team"]))
            teams[str(it["team"])] = teams.get(str(it["team"]), 0) + 1
            if it["team"] == 1 and red:
                c = a.static_mesh_component
                for i, slot in enumerate(c.get_material_slot_names()):
                    if "cloth" in str(slot).lower():
                        c.set_material(i, red)
        lk = L["meta"](it["mesh"]).get("lookout")
        if lk:
            s = it.get("scale", 1.0)
            tags.append(unreal.Name("Lookout:%.3f;%.3f;%.3f;%.3f;%.3f" % ((lk["floor_z"] * s,) + tuple(v * s for v in lk["free"]))))
        a.tags = tags
        nl += L["lamps"](it["mesh"], x, y, z, it.get("yaw", 0.0), sc, "Lamps")
    for m in layout.get("markers", []):
        V["marker"](m["tag"], m["pos"], m.get("yaw", 0.0))
    L["walls"](layout["terrain"]["half"] - 1.0)
    L["ambience"](layout, L["LAMP_POINTS"])
    ng, nsc = V["ground_and_scenery"]()
    les.save_current_level()
    print("highcliff level: %s; %d props, %d blockers, %d lamps, %d realm buildings (teams %s), %d markers, %d water sheets, %d scenery meshes" % (
        counts, len(rd["props"]), nb, nl, placed, teams, len(layout["markers"]), ng, nsc))


CULL = {"SM_RD_Grass": 11000.0, "SM_RD_Weed": 11000.0, "SM_RD_TallGrass": 15000.0, "SM_RD_Fern": 17000.0, "SM_RD_Bluebell": 17000.0, "SM_RD_Poppy": 17000.0,
        "SM_RD_WhiteFlower": 17000.0, "SM_RD_Bush": 40000.0}
NO_SHADOW = ("SM_RD_Grass", "SM_RD_Weed", "SM_RD_TallGrass", "SM_RD_Fern", "SM_RD_Bluebell", "SM_RD_Poppy", "SM_RD_WhiteFlower")
REACH = {"A": 3.6, "B": 3.4, "C": 2.2, "D": 1.3}


def forest_step():
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    if not world or world.get_name() != MAP.rsplit("/", 1)[-1]:
        les.load_level(MAP)
    index = json.load(open(os.path.join(QUADS_DIR, "scatter.json")))
    kinds = {}
    with open(os.path.join(QUADS_DIR, "scatter.f32"), "rb") as f:
        for e in index:
            a = array.array("f")
            a.frombytes(f.read(4 * 5 * e["count"]))
            kinds[e["mesh"]] = [unreal.Transform(location=unreal.Vector(a[i] * 100.0, -a[i + 1] * 100.0, a[i + 2] * 100.0), rotation=unreal.Rotator(roll=0, pitch=0, yaw=-a[i + 3]),
                                                 scale=unreal.Vector(a[i + 4], a[i + 4], a[i + 4])) for i in range(0, 5 * e["count"], 5)]
    for a in eas.get_all_level_actors():
        if isinstance(a, unreal.VLForest):
            eas.destroy_actor(a)
    forest = eas.spawn_actor_from_class(unreal.VLForest, unreal.Vector(0, 0, 0))
    forest.set_actor_label("Forest")
    forest.set_folder_path("Forest")
    n = {"trees": 0, "plants": 0}
    for name in sorted(kinds):
        ts = kinds[name]
        if name.endswith("_Trunk"):
            base = "/Game/Voxel/Meshes/" if name.startswith("SM_Tree2") else MESH + "/"
            reach = REACH.get(name.split("_")[2], 1.5) * 100.0 if name.startswith("SM_Tree2") else 120.0
            for part, nm in ((unreal.VLForestPart.TRUNK, name), (unreal.VLForestPart.CROWN, name.replace("_Trunk", "_Leaves"))):
                sm = eal.load_asset(base + nm)
                if sm is None:
                    print("missing mesh", nm)
                    continue
                forest.add_kind(sm, ts, part, reach, part == unreal.VLForestPart.TRUNK, True, 0.0)
            n["trees"] += len(ts)
        else:
            sm = eal.load_asset(MESH + "/" + name)
            if sm is None:
                print("missing mesh", name)
                continue
            cull = next((v for k, v in CULL.items() if name.startswith(k)), 0.0)
            c = forest.add_kind(sm, ts, unreal.VLForestPart.UNDERGROWTH, 0.0, False, not name.startswith(NO_SHADOW), cull)
            if c:
                c.set_editor_property("world_position_offset_disable_distance", 6000)
                plants = eal.load_asset(LVL + "/MI_HC_plants")
                for i, slot in enumerate(c.get_material_slot_names()):
                    if "plants" in str(slot) and plants:
                        c.set_material(i, plants)
            n["plants"] += len(ts)
    les.save_current_level()
    print("forest: %d trees, %d plants in %d kinds" % (n["trees"], n["plants"], len(kinds)))


if "materials" in STEPS:
    materials()
if "props" in STEPS:
    props_step()
if "meshes" in STEPS:
    meshes_step()
if "terrain" in STEPS:
    terrain_step()
if "level" in STEPS:
    level_step()
if "forest" in STEPS:
    forest_step()
if "light" in STEPS:                                       # (only the light, the sky and the clouds again: the sun's midday from the json)
    B["relight"](rd)
