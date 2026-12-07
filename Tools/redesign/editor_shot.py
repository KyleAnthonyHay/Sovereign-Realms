"""A picture of the open level from the editor (the level as built: its midday), while tuning without starting a game:

    python Tools/ue_py.py -c "OUT=r'<abs.png>'; VIEW=(x, y, z, pitch, yaw_bearing, fov); exec(open(r'<abs>/Tools/redesign/editor_shot.py').read())"

VIEW in metres (+Y north), yaw as a bearing clockwise from north; default: the level's Postcard camera.
"""
import unreal

eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
OUT = globals().get("OUT") or (unreal.Paths.project_saved_dir() + "Shots/editor.png")
VIEW = globals().get("VIEW")
SIZE = globals().get("SIZE") or (1672, 941)
cam = None
for a in eas.get_all_level_actors():
    if isinstance(a, unreal.CameraActor) and (a.actor_has_tag("ShotCam") if VIEW else a.actor_has_tag("Postcard")):
        cam = a
if VIEW:
    x, y, z, pitch, bearing, fov = VIEW
    if cam is None:
        cam = eas.spawn_actor_from_class(unreal.CameraActor, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))
        cam.tags = [unreal.Name("ShotCam")]
        cam.set_actor_label("ShotCam")
        cam.set_is_temporarily_hidden_in_editor(True)
    cam.set_actor_location_and_rotation(unreal.Vector(x * 100.0, -y * 100.0, z * 100.0), unreal.Rotator(roll=0, pitch=pitch, yaw=bearing - 90.0), False, False)
    cc = cam.get_component_by_class(unreal.CameraComponent)
    cc.set_editor_property("field_of_view", fov)
    cc.set_editor_property("constrain_aspect_ratio", False)
unreal.AutomationLibrary.take_high_res_screenshot(SIZE[0], SIZE[1], OUT, camera=cam)
print("shot requested:", OUT)
