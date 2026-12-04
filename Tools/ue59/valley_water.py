"""The Valley's stream as a River of Unreal's Water plugin (the open 5.9 editor on L_Valley, after build_valley.py):

    python Tools/ue_py.py -c "MODE='river'; exec(open(r'<abs>/Tools/ue59/valley_water.py').read())"
    python Tools/ue_py.py -c "MODE='sheet'; exec(open(r'<abs>/Tools/ue59/valley_water.py').read())"     (back to the block sheet)

river   a WaterBodyRiver along the plan's stream (SourceArt/valley.json "stream": x, y, water level), its width, depth
        and flow set a spline point; a WaterZone over the playable square. It does not touch the ground (there is no
        Landscape: affects_landscape off): the bed is already cut into the block terrain by the plan, and the river's
        surface lies in it, wider than the bed, the banks hiding its edges.
        The game's truth stays the flat sheet SM_ValleyWater tagged Water (the path grid, the fog's heightfield and the
        shores sample it): it keeps its collision for those queries and is only not drawn.
sheet   the river and its zone removed, the sheet drawn again.
"""
import json
import os

import unreal

ROOT = os.path.abspath(unreal.Paths.project_dir())
MODE = globals().get("MODE", "river")
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
WIDTH, DEPTH, FLOW = 800.0, 90.0, 110.0           # cm, cm, cm/s
LIFT = float(globals().get("LIFT", 30.0))          # cm over the plan's level: at the level itself the surface lay in the bed's gravel and did not show


def sheets():
    return [a for a in eas.get_all_level_actors() if isinstance(a, unreal.StaticMeshActor) and a.actor_has_tag("Water")
            and a.static_mesh_component.static_mesh and a.static_mesh_component.static_mesh.get_name() == "SM_ValleyWater"]


def clear():
    n = 0
    for a in eas.get_all_level_actors():
        if isinstance(a, (unreal.WaterBody, unreal.WaterZone)) or a.get_class().get_name() in ("WaterMeshActor", "WaterBrushManager"):
            eas.destroy_actor(a)
            n += 1
    return n


def river_material():
    """The plugin's river material, cloudier: a stream a metre deep is clear to the gravel with the plugin's own numbers
    and reads as a dry bed from the game's cameras; more scattering gives it the picture's blue-green."""
    mel = unreal.MaterialEditingLibrary
    eal = unreal.EditorAssetLibrary
    path = "/Game/UE59/Materials/MI_Val_river"
    mi = eal.load_asset(path) if eal.does_asset_exist(path) else unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        "MI_Val_river", "/Game/UE59/Materials", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(mi, eal.load_asset("/Water/Materials/WaterSurface/Water_Material_River"))
    sc = globals().get("SCATTER", (0.30, 0.85, 1.0, 14.0))
    ab = globals().get("ABSORB", (10.0, 150.0, 350.0, 8.0))
    mel.set_material_instance_vector_parameter_value(mi, "Scattering", unreal.LinearColor(*sc))
    mel.set_material_instance_vector_parameter_value(mi, "Absorption", unreal.LinearColor(*ab))
    mel.update_material_instance(mi)
    eal.save_loaded_asset(mi, False)
    return mi


def river():
    layout = json.load(open(os.path.join(ROOT, "SourceArt", "valley.json")))
    pts = layout["stream"]
    clear()
    first = unreal.Vector(pts[0][0] * 100.0, -pts[0][1] * 100.0, pts[0][2] * 100.0)
    body = eas.spawn_actor_from_class(unreal.WaterBodyRiver, first)
    body.set_actor_label("ValleyRiver")
    body.set_folder_path("Terrain")
    comp = body.get_water_body_component()
    comp.set_editor_property("affects_landscape", False)
    sp = body.get_water_spline()
    sp.clear_spline_points(False)
    for (x, y, z) in pts:
        sp.add_spline_point(unreal.Vector(x * 100.0, -y * 100.0, z * 100.0 + LIFT), unreal.SplineCoordinateSpace.WORLD, False)
    sp.update_spline()
    for i in range(len(pts)):
        comp.set_river_width_at_spline_input_key(float(i), WIDTH)
        comp.set_river_depth_at_spline_input_key(float(i), DEPTH)
        comp.set_water_velocity_at_spline_input_key(float(i), FLOW)
    sp.k2_synchronize_and_broadcast_data_change()
    comp.set_water_material(river_material())
    # (the zone's water mesh draws nothing here: it wants a Landscape under it; the river's own static mesh does)
    comp.set_water_body_static_mesh_enabled(True)
    zones = [a for a in eas.get_all_level_actors() if isinstance(a, unreal.WaterZone)]
    if not zones:
        zones = [eas.spawn_actor_from_class(unreal.WaterZone, unreal.Vector(0, 0, 0))]
    for z in zones:
        z.set_editor_property("zone_extent", unreal.Vector2D(76000.0, 76000.0))
        z.set_folder_path("Terrain")
    hidden = 0
    for a in sheets():
        a.static_mesh_component.set_visibility(False)
        a.static_mesh_component.set_editor_property("visible", False)
        hidden += 1
    les.save_current_level()
    mats = [str(m.get_name()) if m else "none" for m in (comp.get_water_material(), comp.get_editor_property("water_info_material"))]
    print("river: %d spline points, %.0f m long, width %.1f m, materials %s; %d zone(s); %d block sheet(s) kept for the game, not drawn" % (
        len(pts), sp.get_spline_length() / 100.0, WIDTH / 100.0, mats, len(zones), hidden))


def sheet():
    n = clear()
    for a in sheets():
        a.static_mesh_component.set_visibility(True)
        a.static_mesh_component.set_editor_property("visible", True)
    les.save_current_level()
    print("sheet: %d water plugin actor(s) removed, the block sheet drawn" % n)


river() if MODE == "river" else sheet()
