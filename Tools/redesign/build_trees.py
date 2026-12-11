"""The detailed blossoms and pines into the editor (owner, 11 Dec 2026: "these tree types need more detail, like our
original tree set"; the meshes and textures are made outside it by Tools/redesign/rdtrees.py, hcassets.py,
pzassets_coast.py and rdtex.py --trees).

    VL_PY_INBOX=<yours> Tools/.venv/Scripts/python.exe Tools/ue_py.py -c "STEPS=['textures','materials','meshes']; exec(open(r'C:/Dev/SRW-ue59/Tools/redesign/build_trees.py', encoding='utf-8').read())" 1800

STEPS:
  textures   T_RD_blossom, T_RD_needles, T_RD_pinebark, T_RD_cherrybark -> /Game/Redesign/Textures
  materials  MI_RD_blossom, MI_RD_needles, MI_RD_pinebark, MI_RD_cherrybark: M_RD_Block's instances, from
             build_look.SLOTS (only these four: the others and M_RD_Block are left as they are)
  meshes     SM_RD_Pine_A..C_Trunk/_Leaves and SM_RD_Blossom_A..C_Trunk/_Leaves (and the petal piles, SM_RD_PetalPile_A..C
             and SM_RD_PetalScatter: no collision), deleted and imported again as
             build_look.import_mesh does (the crowns Nanite); the trunks then crisp Nanite with every triangle and a
             full fallback, as the performance pass made the pines' (Tools/ue59/enable_voxel_nanite.py). Same names:
             every level that places them takes the new ones. Their _Col blockers are unchanged (not imported).
  scene      a preview scene in the open level, which must be /Engine/Maps/Entry (never saved): the trees in a row
             with the game's own broadleaf SM_Tree2_D / _C beside them, petal piles and NS_RD_PetalFall under and over
             the blossoms, a sun, sky, fog and a fixed exposure
  clear      the preview scene's actors gone
  shot       one picture: SHOT=(path, (x, y, z, pitch, bearing, fov)) in metres, +Y north (as editor_shot.py)
It never loads, saves or changes a map.
"""
import os
import time

import unreal

ROOT = os.path.abspath(unreal.Paths.project_dir())
if unreal.get_editor_subsystem(unreal.LevelEditorSubsystem) is None:
    raise RuntimeError("the editor's, not a game's")
STEPS = globals().get("STEPS") or []
B = {"STEPS": ["-"], "SAFE_ROOT": "", "__name__": "build_look"}
exec(open(os.path.join(ROOT, "Tools", "redesign", "build_look.py"), encoding="utf-8").read(), B)
eal, eas, mel, sms = B["eal"], B["eas"], B["mel"], B["sms"]
TEX, MAT, MESH, SRC = B["TEX"], B["MAT"], B["MESH"], B["SRC"]
NEW_SLOTS = ("blossom", "needles", "pinebark", "cherrybark")
TREES = ["SM_RD_%s_%s_%s" % (k, v, p) for k in ("Pine", "Blossom") for v in "ABC" for p in ("Trunk", "Leaves")]
PILES = ["SM_RD_PetalPile_A", "SM_RD_PetalPile_B", "SM_RD_PetalPile_C", "SM_RD_PetalScatter"]      # (rdtrees.py; slot paint)
TAG = "TreesPreview"


def world_name():
    w = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    return w.get_name() if w else ""


def mtime(path):
    """The .uasset's modified time (a save a running game blocked leaves the old one)."""
    f = os.path.join(ROOT, "Content", path[len("/Game/"):] + ".uasset")
    return time.strftime("%H:%M:%S", time.localtime(os.path.getmtime(f))) if os.path.exists(f) else "missing"


def textures():
    B["textures"](["T_RD_" + s for s in NEW_SLOTS])
    for s in NEW_SLOTS:
        print("  T_RD_%s saved %s" % (s, mtime(TEX + "/T_RD_" + s)))


def materials():
    block = eal.load_asset(MAT + "/M_RD_Block")
    for slot in NEW_SLOTS:
        tex, scalars, vectors, moss = B["SLOTS"][slot]
        mi = B["instance"]("MI_RD_" + slot, block)
        mel.set_material_instance_texture_parameter_value(mi, "Tex", eal.load_asset(TEX + "/" + tex))
        if moss:
            mel.set_material_instance_texture_parameter_value(mi, "MossTex", eal.load_asset(TEX + "/" + moss))
        for k, v in scalars.items():
            mel.set_material_instance_scalar_parameter_value(mi, k, v)
        for k, v in vectors.items():
            mel.set_material_instance_vector_parameter_value(mi, k, unreal.LinearColor(v[0], v[1], v[2], 1.0))
        mel.update_material_instance(mi)
        eal.save_loaded_asset(mi, False)
        print("  MI_RD_%s saved %s" % (slot, mtime(MAT + "/MI_RD_" + slot)))


def nanite_full(sm):
    ns = sms.get_nanite_settings(sm)
    ns.enabled = True
    ns.keep_percent_triangles = 1.0
    ns.trim_relative_error = 0.0
    ns.fallback_target = unreal.NaniteFallbackTarget.PERCENT_TRIANGLES
    ns.fallback_percent_triangles = 1.0
    ns.fallback_relative_error = 0.0
    sms.set_nanite_settings(sm, ns, apply_changes=True)
    if not sm.has_valid_nanite_data():
        raise RuntimeError("no Nanite data for " + sm.get_name())
    eal.save_loaded_asset(sm, False)


def meshes():
    if world_name() != "Entry":
        raise RuntimeError("open /Engine/Maps/Entry first (the meshes are deleted and imported again)")
    clear()
    unreal.SystemLibrary.collect_garbage()
    only = globals().get("ONLY")
    for name in TREES + PILES:
        if only and not name.startswith(tuple(only)):
            continue
        r = B["import_mesh"](os.path.join(SRC, "Meshes", name + ".glb"), MESH)
        if not r:
            raise RuntimeError("not imported: " + name)
        sm, missing = r
        if name.endswith("_Trunk"):
            nanite_full(sm)
        if name in PILES:                       # (walkable ground decor: no collision at all)
            body = sm.get_editor_property("body_setup")
            if body:
                body.set_editor_property("collision_trace_flag", unreal.CollisionTraceFlag.CTF_USE_SIMPLE_AS_COMPLEX)
                eal.save_loaded_asset(sm, False)
        print("  %-24s %7d tris  nanite %s  slots %s%s  saved %s" % (name, sm.get_num_triangles(0), sm.get_editor_property("nanite_settings").enabled,
                                                                     [str(m.get_editor_property("material_slot_name")) for m in sm.get_editor_property("static_materials")],
                                                                     ("  MISSING " + ",".join(missing)) if missing else "", mtime(MESH + "/" + name)))


# ------------------------------------------------------------------------------------------------ the preview scene
def vec(x, y, z):
    return unreal.Vector(x * 100.0, -y * 100.0, z * 100.0)


def spawn(cls, loc=(-60, -60, 0), rot=None):                  # (the lights' icons away from the trees)
    a = eas.spawn_actor_from_class(cls, vec(*loc), rot or unreal.Rotator(0, 0, 0))
    a.tags = [unreal.Name(TAG)]
    return a


def place(path, x, y, yaw=0.0, scale=1.0):
    sm = eal.load_asset(path)
    if sm is None:
        print("MISSING", path)
        return None
    a = eas.spawn_actor_from_object(sm, vec(x, y, 0.0), unreal.Rotator(0, 0, -yaw))
    a.set_actor_scale3d(unreal.Vector(scale, scale, scale))
    a.tags = [unreal.Name(TAG)]
    return a


# (x, y, yaw, scale) of each tree: the blossoms' row on y 0, the pines' on y 30; a reference broadleaf at each row's end
ROWS = globals().get("ROWS") or [
    ("/Game/Voxel/Meshes/SM_Tree2_D", -9.0, 0.0, 20.0, 1.0),
    ("/Game/Redesign/Meshes/SM_RD_Blossom_A", 0.0, 0.0, 0.0, 1.0),
    ("/Game/Redesign/Meshes/SM_RD_Blossom_C", 10.5, 0.5, 40.0, 1.0),
    ("/Game/Redesign/Meshes/SM_RD_Blossom_B", 19.0, -0.5, 200.0, 1.0),
    ("/Game/Voxel/Meshes/SM_Tree2_C", -9.0, 30.0, 0.0, 0.85),
    ("/Game/Redesign/Meshes/SM_RD_Pine_A", 0.0, 30.0, 0.0, 1.0),
    ("/Game/Redesign/Meshes/SM_RD_Pine_C", 7.5, 30.5, 30.0, 1.0),
    ("/Game/Redesign/Meshes/SM_RD_Pine_B", 14.0, 29.5, 70.0, 1.0),
]
# the petals under the blossom row (SM_RD_PetalPile_A..C, _Scatter), and one NS_RD_PetalFall over it
PETAL_ROWS = globals().get("PETAL_ROWS") or [
    ("/Game/Redesign/Meshes/SM_RD_PetalPile_B", -1.2, -1.6, 10.0, 1.0), ("/Game/Redesign/Meshes/SM_RD_PetalPile_A", 1.9, 1.2, 70.0, 1.0),
    ("/Game/Redesign/Meshes/SM_RD_PetalScatter", 0.5, -0.5, 0.0, 1.0), ("/Game/Redesign/Meshes/SM_RD_PetalPile_C", 11.0, -2.4, 25.0, 1.0),
    ("/Game/Redesign/Meshes/SM_RD_PetalScatter", 9.0, 1.5, 90.0, 1.0), ("/Game/Redesign/Meshes/SM_RD_PetalPile_A", 13.5, 1.5, 200.0, 0.9),
    ("/Game/Redesign/Meshes/SM_RD_PetalPile_B", 18.5, -2.0, 120.0, 0.8), ("/Game/Redesign/Meshes/SM_RD_PetalScatter", 4.6, -3.2, 45.0, 1.0)]
PETAL_FX = globals().get("PETAL_FX") or [(6.0, 0.0, 6.0, (2600.0, 900.0, 800.0))]
LIGHT = dict(sun_pitch=-38.0, sun_bearing=210.0, sun_lux=7.5, sun_col=(1.0, 0.93, 0.84), sky=1.0, ev100=12.2)
LIGHT.update(globals().get("LIGHT_OVER") or {})


def scene():
    if world_name() != "Entry":
        raise RuntimeError("the preview scene goes only into /Engine/Maps/Entry (never saved)")
    clear()
    ground = place("/Engine/BasicShapes/Cube", 5.0, 15.0)
    ground.set_actor_location(vec(5.0, 15.0, -0.5), False, False)
    ground.set_actor_scale3d(unreal.Vector(160.0, 160.0, 1.0))
    c = ground.static_mesh_component
    mi = c.create_dynamic_material_instance(0)
    if mi:
        mi.set_vector_parameter_value("Color", unreal.LinearColor(0.10, 0.17, 0.045, 1.0))
    for (path, x, y, yaw, s) in ROWS:
        for part in ("_Trunk", "_Leaves"):
            place(path + part, x, y, yaw, s)
    sun = spawn(unreal.DirectionalLight, (-60, -60, 30), unreal.Rotator(roll=0, pitch=LIGHT["sun_pitch"], yaw=LIGHT["sun_bearing"] - 90.0))
    lc = sun.get_component_by_class(unreal.DirectionalLightComponent)
    lc.set_editor_property("intensity", LIGHT["sun_lux"])
    lc.set_light_color(unreal.LinearColor(*LIGHT["sun_col"], 1.0))
    lc.set_editor_property("atmosphere_sun_light", True)
    spawn(unreal.SkyAtmosphere)
    sl = spawn(unreal.SkyLight)
    slc = sl.get_component_by_class(unreal.SkyLightComponent)
    slc.set_editor_property("real_time_capture", True)
    slc.set_editor_property("intensity", LIGHT["sky"])
    slc.set_mobility(unreal.ComponentMobility.MOVABLE)
    spawn(unreal.ExponentialHeightFog)
    pp = spawn(unreal.PostProcessVolume)
    pp.set_editor_property("unbound", True)
    s = pp.get_editor_property("settings")
    s.set_editor_property("override_auto_exposure_method", True)
    s.set_editor_property("auto_exposure_method", unreal.AutoExposureMethod.AEM_MANUAL)
    s.set_editor_property("override_auto_exposure_bias", True)
    s.set_editor_property("auto_exposure_bias", 0.0)
    s.set_editor_property("override_auto_exposure_apply_physical_camera_exposure", True)
    s.set_editor_property("auto_exposure_apply_physical_camera_exposure", False)
    pp.set_editor_property("settings", s)
    for (path, x, y, yaw, s) in PETAL_ROWS:
        place(path, x, y, yaw, s)
    for (x, y, rate, size) in PETAL_FX:
        ns = eal.load_asset("/Game/Redesign/FX/NS_RD_PetalFall")
        if ns:
            a = eas.spawn_actor_from_object(ns, vec(x, y, 0.0), unreal.Rotator(0, 0, 0))
            a.tags = [unreal.Name(TAG)]
            c = a.get_component_by_class(unreal.NiagaraComponent)
            c.set_variable_float("SpawnRate", rate)
            c.set_variable_vec3("VolumeSize", unreal.Vector(*size))
    print("scene: %d trees, sun %s" % (len(ROWS), LIGHT))


def clear():
    n = 0
    for a in eas.get_all_level_actors():
        if a.actor_has_tag(TAG) or a.actor_has_tag("ShotCam"):
            eas.destroy_actor(a)
            n += 1
    return n


def shot():
    path, (x, y, z, pitch, bearing, fov) = globals()["SHOT"]
    size = globals().get("SIZE") or (1600, 900)
    cam = None
    for a in eas.get_all_level_actors():
        if isinstance(a, unreal.CameraActor) and a.actor_has_tag("ShotCam"):
            cam = a
    if cam is None:
        cam = eas.spawn_actor_from_class(unreal.CameraActor, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))
        cam.tags = [unreal.Name("ShotCam")]
    cam.set_actor_location_and_rotation(vec(x, y, z), unreal.Rotator(roll=0, pitch=pitch, yaw=bearing - 90.0), False, False)
    cc = cam.get_component_by_class(unreal.CameraComponent)
    cc.set_editor_property("field_of_view", fov)
    cc.set_editor_property("constrain_aspect_ratio", False)
    cam.set_is_temporarily_hidden_in_editor(True)
    eas.select_nothing()
    unreal.EditorLevelLibrary.editor_set_game_view(True)               # (no icons, no selection outlines)
    unreal.AutomationLibrary.take_high_res_screenshot(size[0], size[1], path, camera=cam)
    print("shot requested:", path)


for step in STEPS:
    {"textures": textures, "materials": materials, "meshes": meshes, "scene": scene, "clear": clear, "shot": shot}[step]()
