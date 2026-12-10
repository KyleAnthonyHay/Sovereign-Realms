"""Builds /Game/Maps/L_Valley, the new world of the UE 5.9 trial, from the plan (Tools/ue59/valley_plan.py). Run inside
the open 5.9 editor, not during PIE:

    python Tools/ue59/valley_plan.py                        (the tools' Python: the heightfield, the layout, the quads)
    python Tools/ue_py.py Tools/ue59/build_valley.py 3000   (the editor: everything below)
    python Tools/ue_py.py -c "STEPS=['level']; exec(open(r'<abs>/Tools/ue59/build_valley.py').read())"

STEPS (default all, in this order):
  assets   SM_ValleyBridge imported (Tools/ue/import_assets.py), the materials of /Game/UE59/Materials, T_ValleyMask
  terrain  Geometry Script: the plan's quads (Saved/Valley/*.bin) appended to Dynamic Meshes and baked to static
           meshes under /Game/UE59/Valley: SM_ValleyGround_<i>_<j> (the playable ground: collision = the visible faces,
           Nanite), SM_ValleyRing/RingB/Far/Range_* (the lands round it and the mountains: scenery, no collision,
           Nanite), SM_ValleyWater (the stream's sheets)
  level    the level: light, sky, fog, the hero camera, the ground (tag Ground), the water (tag Water), the scenery
           (tag Backdrop), buildings, props, markers, the hidden walls, the ambience, the sky's clouds and birds
  forest   PCG: PCG_Valley generated over the playable ground (see pcg_graph), then baked into the level's AVLForest
           (trees: trunk and crown; undergrowth: flowers, grass, bushes) and into rock actors, and the PCG volume
           removed: nothing generates at run time, and the game's felling and clearing work as on the other maps.
The level carries the same contract as the other battle maps (Tools/ue/build_stonebridgevale.py's list).
"""
import array
import json
import math
import os
import struct
import time

import unreal

ROOT = os.path.abspath(unreal.Paths.project_dir())
L = {"NO_MAIN": True, "__name__": "build_level", "LOOK": {}}
exec(open(os.path.join(ROOT, "Tools", "ue", "build_level.py")).read(), L)
# VALLEY: which plan is built. "Valley" (the default): L_Valley, valley_plan.py, exactly as before. "Valley2":
# L_ValleyV2 (Lanternwick Falls), valley2_plan.py: its own quads (Saved/Valley2), layout (valley2.json), meshes
# (/Game/UE59/Valley2/SM_Valley2*) and forest (valley2_forest.py); it shares V1's materials and never writes V1's assets.
NAME = globals().get("VALLEY") or "Valley"
L["MAP"] = "/Game/Maps/L_Valley" if NAME == "Valley" else "/Game/Maps/L_ValleyV2"
L["special_instance"] = lambda name, tex, tint, emissive: unreal.EditorAssetLibrary.load_asset("/Game/Voxel/Materials/" + name)   # (shared with the old maps: used, never written)
L["SELECTABLE"].update({"SM_ValleyBridge": "Bridge", "SM_Farmstead_A": "Farm", "SM_Farmstead_B": "Farm"})
SRC = L["SRC"]
vec, spawn, place, lamps, meta = L["vec"], L["spawn"], L["place"], L["lamps"], L["meta"]
eas, eal, les = L["eas"], L["eal"], L["les"]
CR, CC = unreal.CollisionResponseType, unreal.CollisionChannel
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
STEPS = globals().get("STEPS") or ["assets", "terrain", "level", "forest"]
NANITE = globals().get("NANITE", True)
ONLY = globals().get("ONLY")                 # terrain: only the meshes whose names start so (ONLY=['SM_ValleyRange'])
UE59 = "/Game/UE59"
VALLEY = UE59 + "/" + NAME
QUADS = os.path.join(ROOT, "Saved", NAME)
MATS = "/Game/Voxel/Materials/"
SLOTS = ["grass", "dirt", "stone", "gravel", "stone_mossy", "cobble", "snow", "leaves", "grass_side", "path", "farleaf"]

# the look: golden hour, the sun low in the east-north-east (the right of the hero view), long shadows, blue distance
L["P"].update(dict(sun_bearing=150.0, sun_elevation=22.0, sun_lux=10.0, sun_color=(1.0, 0.74, 0.47), sun_shafts=1.2, sky_intensity=1.4,
                   sky_tint=(0.86, 0.93, 1.0), fog_density=0.009, fog_falloff=0.035, fog_color=(0.13, 0.20, 0.36), fog_albedo=(0.9, 0.95, 1.0),
                   fog_extinction=0.6, exposure=0.3, bloom=0.6, saturation=0.98, contrast=1.1, white_temp=6300.0, vignette=0.3))
L["P"].update(globals().get("LOOK") or {})


# ------------------------------------------------------------------ assets
def instance(name, tex, tint, parent="M_Voxel", rough=0.9, emissive=0.0):
    path = UE59 + "/Materials/" + name
    mi = eal.load_asset(path) if eal.does_asset_exist(path) else tools.create_asset(name, UE59 + "/Materials", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(mi, eal.load_asset(MATS + parent))
    mel.set_material_instance_texture_parameter_value(mi, "Tex", eal.load_asset("/Game/Voxel/Textures/" + tex))
    mel.set_material_instance_vector_parameter_value(mi, "Tint", unreal.LinearColor(tint[0], tint[1], tint[2], 1.0))
    mel.set_material_instance_scalar_parameter_value(mi, "Roughness", rough)
    mel.set_material_instance_scalar_parameter_value(mi, "Emissive", emissive)
    mel.update_material_instance(mi)
    eal.save_loaded_asset(mi, False)
    return mi


def slot_material(slot):
    if slot in ("snow", "path", "farleaf"):
        return eal.load_asset(UE59 + "/Materials/MI_Val_" + slot)
    return eal.load_asset(MATS + "MI_Vox_" + slot)


def assets():
    exec(open(os.path.join(ROOT, "Tools", "ue", "import_assets.py")).read(), {"PARTS": ["meshes"], "ONLY": ["SM_ValleyBridge", "SM_TallGrass_A", "SM_TallGrass_B"], "__name__": "import_assets"})
    # the snow range: 4 km off, beyond the fog and unshadowed: its snow and rock carry some light of their own (the
    # blue of distance), so the low sun does not paint the whole range yellow; the relief is in the vertex colours
    instance("MI_Val_snow", "T_Vox_plaster", (0.80, 0.86, 1.0), rough=0.7, emissive=0.85)
    instance("MI_Val_rock", "T_Vox_stone", (0.36, 0.44, 0.62), emissive=0.75)
    instance("MI_Val_rangeleaf", "T_Vox_leaves", (0.30, 0.44, 0.52), emissive=0.5)
    instance("MI_Val_path", "T_Vox_dirt", (2.1, 1.9, 1.5))                 # the pale earth of the trodden paths
    instance("MI_Val_farleaf", "T_Vox_leaves", (0.62, 0.74, 0.62))             # the far woods: duller, so the haze layers them
    instance("MI_Val_roofgreen", "T_Vox_roof", (0.55, 0.92, 0.42))            # the hill's cottages: green (mossy) roofs, as in the reference
    # the masks of what grows where (the plan's, a texel a block): T_ValleyMask R trees, G the old flowers (unused),
    # B rocks, A bushes; T_ValleyCover the ground cover: R short grass, G tall grass, B flowers
    got = []
    for name in (("T_ValleyMask", "T_ValleyCover") if NAME == "Valley" else ()):      # (V2 places its plants in the plan: no masks)
        task = unreal.AssetImportTask()
        task.filename = os.path.join(SRC, "Valley", name + ".png")
        task.destination_path = UE59
        task.automated, task.replace_existing, task.save = True, True, False
        tools.import_asset_tasks([task])
        tex = eal.load_asset(UE59 + "/" + name)
        if tex:
            tex.set_editor_property("srgb", False)
            tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_VECTOR_DISPLACEMENTMAP)
            tex.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
            tex.set_editor_property("filter", unreal.TextureFilter.TF_NEAREST)
            eal.save_loaded_asset(tex, False)
            got.append(name)
    print("assets: bridge, tall grass, MI_Val_snow, masks %s" % got)


# ------------------------------------------------------------------ terrain: the plan's quads -> Dynamic Mesh -> static mesh
def read_quads(path):
    out = {}
    with open(path, "rb") as f:
        (nslots,) = struct.unpack("<i", f.read(4))
        for _ in range(nslots):
            slot, n = struct.unpack("<ii", f.read(8))
            arrs = []
            for width in (12, 3, 8, 12):
                a = array.array("f")
                a.frombytes(f.read(4 * width * n))
                arrs.append(a)
            out[slot] = (n, arrs)
    return out


NANITE_BAKED = []      # (name, source triangles, Nanite triangles) of every mesh baked with Nanite in this run


def bake(name, collide, nanite, material=None):
    quads = read_quads(os.path.join(QUADS, name + ".bin"))
    dm = unreal.DynamicMesh()
    used, tris = [], 0
    V3, V2, LC, IV = unreal.Vector, unreal.Vector2D, unreal.LinearColor, unreal.IntVector
    for slot in sorted(quads):
        n, (v, nr, uv, c) = quads[slot]
        if n == 0:
            continue
        sb = unreal.GeometryScriptSimpleMeshBuffers()
        sb.vertices = [V3(v[i], v[i + 1], v[i + 2]) for i in range(0, 12 * n, 3)]
        normals = []
        vn_path = os.path.join(QUADS, name + ".vn.bin")
        if len(quads) == 1 and os.path.exists(vn_path) and os.path.getsize(vn_path) == 4 * 12 * n:
            # (a normal a vertex, beside the quads: the second-generation water's smooth surface, water2_plan.py)
            vn = array.array("f")
            with open(vn_path, "rb") as f:
                vn.frombytes(f.read())
            normals = [V3(vn[i], vn[i + 1], vn[i + 2]) for i in range(0, 12 * n, 3)]
        else:
            for i in range(0, 3 * n, 3):
                nv = V3(nr[i], nr[i + 1], nr[i + 2])
                normals += (nv, nv, nv, nv)
        sb.normals = normals
        sb.uv0 = [V2(uv[i], uv[i + 1]) for i in range(0, 8 * n, 2)]
        sb.vertex_colors = [LC(c[i], c[i + 1], c[i + 2], 1.0) for i in range(0, 12 * n, 3)]
        t = []
        for k in range(0, 4 * n, 4):
            t.append(IV(k, k + 1, k + 2))
            t.append(IV(k, k + 2, k + 3))
        sb.triangles = t
        unreal.GeometryScript_MeshEdits.append_buffers_to_mesh(dm, sb, material_id=len(used))
        used.append(slot)
        tris += 2 * n
    path = VALLEY + "/" + name
    if eal.does_asset_exist(path):
        eal.delete_asset(path)
    opt = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
    opt.enable_recompute_normals = False
    opt.enable_recompute_tangents = True
    opt.enable_nanite = nanite
    if nanite:
        # UE 5.9: enable_nanite alone bakes a mesh WITHOUT Nanite. The options carry a whole FMeshNaniteSettings
        # (nanite_settings), whose own 'enabled' defaults to False, and CreateStaticMeshUtil.cpp copies that struct
        # over the new mesh when enable_nanite is set. So the struct is what has to say it (and the fallback, the mesh
        # a renderer with r.Nanite=0 draws and the collision's source, is asked to be every triangle: nothing coarser).
        ns = opt.get_editor_property("nanite_settings")
        ns.enabled = True
        ns.keep_percent_triangles = 1.0
        ns.trim_relative_error = 0.0
        ns.generate_fallback = unreal.NaniteGenerateFallback.ENABLED
        ns.fallback_target = unreal.NaniteFallbackTarget.PERCENT_TRIANGLES
        ns.fallback_percent_triangles = 1.0
        ns.fallback_relative_error = 0.0
        opt.set_editor_property("nanite_settings", ns)
    opt.enable_collision = collide
    if collide:
        opt.collision_mode = unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE     # collision = the faces you see
    mesh, outcome = unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(dm, path, opt)
    if outcome != unreal.GeometryScriptOutcomePins.SUCCESS:
        raise RuntimeError("could not bake " + path)
    mats = [material or slot_material(SLOTS[s]) for s in used]
    if name.startswith("SM_%sGround_" % NAME):
        # (the playable ground's slope surfaces: lit as flat ground from far off, no stripes on the slab steps;
        # Tools/ue59/valley_ground_material.py makes the instances)
        flat = {s: UE59 + "/Materials/MI_Val_ground_" + SLOTS[s] for s in used if SLOTS[s] in ("grass", "path", "gravel", "cobble", "dirt", "stone_mossy")}
        mats = [eal.load_asset(flat[s]) if s in flat and eal.does_asset_exist(flat[s]) else m for m, s in zip(mats, used)]
    if name.startswith("SM_%sRange" % NAME):
        far = {"stone": "MI_Val_rock", "farleaf": "MI_Val_rangeleaf"}
        mats = [eal.load_asset(UE59 + "/Materials/" + far[SLOTS[s]]) if SLOTS[s] in far else m for m, s in zip(mats, used)]
    mesh.set_editor_property("static_materials", [unreal.StaticMaterial(material_interface=m, material_slot_name=unreal.Name(SLOTS[s])) for m, s in zip(mats, used)])
    eal.save_asset(path, only_if_is_dirty=False)
    if nanite:
        # checked, not assumed: the first bakes of the Valley all came out with NaniteEnabled=False
        on = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem).get_nanite_settings(mesh).enabled
        if not on or not mesh.has_valid_nanite_data() or mesh.get_num_triangles(0) != tris:
            raise RuntimeError("%s: Nanite %s, valid Nanite data %s, fallback %d triangles of %d" % (
                path, on, mesh.has_valid_nanite_data(), mesh.get_num_triangles(0), tris))
        NANITE_BAKED.append((name, tris, mesh.get_num_nanite_triangles()))
    return tris


# Valley V2's water (the game's block sheet, drawn: M_VoxWater, whose vertical faces are the falls): MI_Vox_water's copy,
# bluer, and deep a few metres from the bank (MI_Vox_water's shallows reach 7 m out: a river 12 m wide was all shallows)
WATER2_LOOK = dict(Shallow=(0.12, 0.47, 0.70), Mid=(0.045, 0.27, 0.60), Deep=(0.018, 0.12, 0.38), ShallowEnd=160.0, DeepStart=1000.0)


def water_material():
    if NAME == "Valley":
        return eal.load_asset(MATS + "MI_Vox_water")
    path = UE59 + "/Materials/MI_Val2_water"
    if not eal.does_asset_exist(path):
        eal.duplicate_asset(MATS + "MI_Vox_water", path)
    mi = eal.load_asset(path)
    for k, v in WATER2_LOOK.items():
        if isinstance(v, tuple):
            mel.set_material_instance_vector_parameter_value(mi, k, unreal.LinearColor(v[0], v[1], v[2], 1.0))
        else:
            mel.set_material_instance_scalar_parameter_value(mi, k, float(v))
    mel.update_material_instance(mi)
    eal.save_loaded_asset(mi, False)
    return mi


def water_far_material():
    """V2's river beyond the map: the game gives its depth colours (DepthOn) only to the sheets tagged Water, and the
    plain texture is nearly white: this copy has them on by itself, at one depth."""
    path = UE59 + "/Materials/MI_Val2_water_far"
    if not eal.does_asset_exist(path):
        water_material()
        eal.duplicate_asset(UE59 + "/Materials/MI_Val2_water", path)
    mi = eal.load_asset(path)
    for k, v in (("DepthOn", 1.0), ("ShoreOn", 0.0), ("DefaultDepth", 450.0)):
        mel.set_material_instance_scalar_parameter_value(mi, k, v)
    mel.update_material_instance(mi)
    eal.save_loaded_asset(mi, False)
    return mi


def terrain():
    index = json.load(open(os.path.join(QUADS, "index.json")))
    t0 = time.time()
    total = {"ground": 0, "scenery": 0, "water": 0}
    with unreal.ScopedSlowTask(len(index["ground"]) + len(index["scenery"]) + len(index["water"]), "Baking the Valley's ground") as task:
        task.make_dialog(False)
        for kind in ("ground", "water", "scenery"):
            for e in index[kind]:
                task.enter_progress_frame(1)
                if e["quads"] == 0 or (ONLY and not e["name"].startswith(tuple(ONLY))):
                    continue
                total[kind] += bake(e["name"], kind == "ground" or kind == "water", NANITE and kind != "water",
                                    water_material() if kind == "water" else None)
    print("terrain: ground %d triangles in %d meshes, scenery %d in %d, water %d; nanite %s; %.0f s" % (
        total["ground"], len(index["ground"]), total["scenery"], len(index["scenery"]), total["water"], NANITE, time.time() - t0))
    print("nanite: %d meshes enabled with valid Nanite data, %d Nanite triangles for %d source triangles; fallback = every triangle" % (
        len(NANITE_BAKED), sum(b[2] for b in NANITE_BAKED), sum(b[1] for b in NANITE_BAKED)))


# ------------------------------------------------------------------ the level
def static(path, folder, label=None):
    mesh = eal.load_asset(path)
    if mesh is None:
        return None
    a = eas.spawn_actor_from_object(mesh, unreal.Vector(0, 0, 0))
    a.set_folder_path(folder)
    a.set_actor_label(label or mesh.get_name())
    a.static_mesh_component.set_mobility(unreal.ComponentMobility.STATIC)
    return a


def ground_and_scenery():
    index = json.load(open(os.path.join(QUADS, "index.json")))
    n = 0
    for e in index["ground"]:
        a = static(VALLEY + "/" + e["name"], "Terrain")
        if a:
            a.tags = [unreal.Name("Ground")]
            n += 1
    for e in index["water"]:
        a = static(VALLEY + "/" + e["name"], "Terrain")
        if a and NAME != "Valley" and e["name"].endswith("WaterFar"):
            # (V2: the river beyond the map is scenery. Tagged Water it stretched the game's shore map over 1.5 km and
            # drew as one band of foam)
            a.set_folder_path("Scenery")
            a.tags = [unreal.Name("Backdrop")]
            c = a.static_mesh_component
            c.set_editor_property("use_default_collision", False)
            c.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
            c.set_editor_property("cast_shadow", False)
            c.set_material(0, water_far_material())
        elif a:
            a.tags = [unreal.Name("Water")]
            c = a.static_mesh_component
            c.set_editor_property("use_default_collision", False)
            c.set_collision_enabled(unreal.CollisionEnabled.QUERY_ONLY)
            c.set_collision_object_type(CC.ECC_WORLD_DYNAMIC)
            c.set_collision_response_to_all_channels(CR.ECR_IGNORE)
            c.set_editor_property("cast_shadow", False)
    m = 0
    for e in index["scenery"]:
        a = static(VALLEY + "/" + e["name"], "Scenery")
        if a:
            a.tags = [unreal.Name("Backdrop")]
            c = a.static_mesh_component
            c.set_editor_property("use_default_collision", False)
            c.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
            far = not e["name"].startswith(("SM_%sRing_" % NAME,) + (() if NAME == "Valley" else ("SM_%sRingB_" % NAME,)))      # (V2: the woods round the clearing are its frame, both rings shaded)
            c.set_editor_property("cast_shadow", not far)                  # (the near ring's crowns shade each other; the far lands do not)
            c.set_editor_property("affect_distance_field_lighting", False)
            c.set_editor_property("affect_dynamic_indirect_lighting", not far)
            m += 1
    return n, m


def marker(tag, pos, yaw):
    a = spawn(unreal.TargetPoint, vec(pos[0], pos[1], pos[2] + 0.1), unreal.Rotator(roll=0, pitch=0, yaw=-yaw), tag.replace(":", "_"), "Markers")
    a.tags = [unreal.Name(tag)]
    return a


def in_forest(it):
    return it["mesh"].startswith("SM_Tree") or it.get("group") == "plants"


def sky(layout):
    S = {"NO_MAIN": True}
    src = open(os.path.join(ROOT, "Tools", "ue", "build_stonebridgevale.py")).read()
    a, b = src.index("def sky_material("), src.index("# The map's extent")
    env = dict(unreal=unreal, eal=eal, spawn=spawn, vec=vec)
    exec(src[a:b], env)
    env["sky_material"] = lambda name, tint: eal.load_asset(MATS + name)      # (the other maps' own instances: used, never written)
    return env["sky"](layout)


def look():
    """What the town's light does not set: shadows as far as the hero view sees, the blue of the distance."""
    for a in eas.get_all_level_actors():
        if isinstance(a, unreal.DirectionalLight):
            c = a.get_component_by_class(unreal.DirectionalLightComponent)
            c.set_editor_property("dynamic_shadow_distance_movable_light", 120000.0)
        if isinstance(a, unreal.SkyAtmosphere):
            c = a.get_component_by_class(unreal.SkyAtmosphereComponent)
            c.set_editor_property("aerial_pespective_view_distance_scale", L["P"].get("aerial", 0.35))
            f = L["P"].get("sky_factor", (1.0, 1.75, 3.9))              # the sky bluer than the low sun makes it
            c.set_editor_property("sky_luminance_factor", unreal.LinearColor(f[0], f[1], f[2], 1.0))
        if isinstance(a, unreal.ExponentialHeightFog):
            c = a.get_component_by_class(unreal.ExponentialHeightFogComponent)
            c.set_editor_property("volumetric_fog_distance", 20000.0)
            c.set_editor_property("fog_max_opacity", L["P"].get("fog_max", 0.5))
            c.set_editor_property("start_distance", 25000.0)
            c.set_editor_property("fog_cutoff_distance", L["P"].get("fog_cutoff", 320000.0))   # (the far hills in haze; the snow range beyond it and the sky clear)
            # haze layers: a second fog, dense low and thin 60 m up, so the valleys between the far ridges fill with
            # haze and each ridge stands lighter and bluer than the one before it
            sf = L["P"].get("haze", (0.05, 0.45, 0.0))
            c.set_editor_property("second_fog_data", unreal.ExponentialHeightFogData(fog_density=sf[0], fog_height_falloff=sf[1], fog_height_offset=sf[2]))
    clouds()


def clouds():
    """Soft clouds: the engine's volumetric cloud layer (its default material) over the sky atmosphere, instead of the
    other maps' block clouds (the plan's sky has none)."""
    for a in eas.get_all_level_actors():
        if isinstance(a, unreal.VolumetricCloud):
            eas.destroy_actor(a)
    a = spawn(unreal.VolumetricCloud, unreal.Vector(0, 0, 0), label="Clouds", folder="Light")
    c = a.get_component_by_class(unreal.VolumetricCloudComponent)
    c.set_editor_property("layer_bottom_altitude", L["P"].get("cloud_bottom", 3.0))
    c.set_editor_property("layer_height", L["P"].get("cloud_height", 4.0))
    return a


def light():
    for a in eas.get_all_level_actors():
        if str(a.get_folder_path()) == "Light":
            eas.destroy_actor(a)
    L["lighting"]()
    look()
    les.save_current_level()
    print("relit")


def level():
    layout = json.load(open(os.path.join(SRC, NAME.lower() + ".json")))
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    if world and world.get_name() == L["MAP"].rsplit("/", 1)[-1]:
        les.save_current_level()               # (a level left unsaved cannot be loaded over; no other level is ever saved from here)
    L["load_or_new_level"]()
    L["lighting"]()
    look()
    L["postcard"](layout)
    nground, nscenery = ground_and_scenery()
    red = eal.load_asset(MATS + "MI_Vox_cloth_Enemy") if eal.does_asset_exist(MATS + "MI_Vox_cloth_Enemy") else None
    placed, skipped, nlamps, teams = 0, {}, 0, {}
    for it in layout["instances"]:
        if in_forest(it):
            continue
        x, y, z = it["pos"]
        sc = it.get("scale3") or [it.get("scale", 1.0)] * 3
        a = place(it["mesh"], x, y, z, it.get("yaw", 0.0), sc, "Valley/" + it.get("group", "village").capitalize())
        if a is None:
            skipped[it["mesh"]] = skipped.get(it["mesh"], 0) + 1
            continue
        placed += 1
        tags = [] if it.get("decor") else list(a.tags)
        for t in it.get("tags", []):
            tags.append(unreal.Name(t))
        if "team" in it:
            tags.append(unreal.Name("Team:%s" % it["team"]))
            teams[str(it["team"])] = teams.get(str(it["team"]), 0) + 1
            if it["team"] == 1 and red:
                c = a.static_mesh_component
                for i, slot in enumerate(c.get_material_slot_names()):
                    if "cloth" in str(slot).lower():
                        c.set_material(i, red)
        if it.get("decor") and it["mesh"].startswith("SM_FarmCottage"):
            green = eal.load_asset(UE59 + "/Materials/MI_Val_roofgreen")
            c = a.static_mesh_component
            for i, slot in enumerate(c.get_material_slot_names()):
                if "roof" in str(slot).lower() and green:
                    c.set_material(i, green)
        lk = meta(it["mesh"]).get("lookout")
        if lk:
            s = it.get("scale", 1.0)
            tags.append(unreal.Name("Lookout:%.3f;%.3f;%.3f;%.3f;%.3f" % ((lk["floor_z"] * s,) + tuple(v * s for v in lk["free"]))))
        a.tags = tags
        nlamps += lamps(it["mesh"], x, y, z, it.get("yaw", 0.0), sc, "Lamps")
    for m in layout.get("markers", []):
        marker(m["tag"], m["pos"], m.get("yaw", 0.0))
    L["walls"](layout["terrain"]["half"] - 1.0)
    nsmoke, nmotes = L["ambience"](layout, L["LAMP_POINTS"])
    nclouds, nbirds = sky(layout)
    if NAME == "Valley":
        bright = instance("MI_Val_cloud", "T_Vox_plaster", (2.6, 2.6, 2.7), parent="M_VoxSky")     # (white against the darkened sky)
    else:
        bright = eal.load_asset(UE59 + "/Materials/MI_Val_cloud")                                  # (V1's: used, never written)
    for a in eas.get_all_level_actors():
        if isinstance(a, unreal.VLSky):
            a.set_editor_property("cloud_material", bright)
    les.save_current_level()
    print("valley level: %d ground chunks, %d scenery meshes, %d placed, %d lamps, %d chimneys, %d mote swarms, %d clouds, %d birds, teams %s, %d markers, missing: %s" % (
        nground, nscenery, placed, nlamps, nsmoke, nmotes, nclouds, nbirds, teams, len(layout.get("markers", [])),
        ", ".join("%s x%d" % kv for kv in sorted(skipped.items())) or "none"))


if "assets" in STEPS:
    assets()
if "terrain" in STEPS:
    terrain()
if "level" in STEPS:
    level()
if "light" in STEPS:
    light()
if "forest" in STEPS:
    exec(open(os.path.join(ROOT, "Tools", "ue59", "valley_forest.py" if NAME == "Valley" else "valley2_forest.py")).read(), {"__name__": "valley_forest", "PHASE": globals().get("PHASE", "generate")})
