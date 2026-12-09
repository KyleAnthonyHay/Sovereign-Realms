"""Valley V2's redesign slice after its river's bed changed (the wading contract, 9 Dec 2026): the slice's own ground
meshes of the chunks the river runs through are imported again, in the open 5.9 editor, after
Tools/redesign/v2slice_plan.py wrote them:

    python Tools/ue_py.py -c "KEYS=['2_2','2_3','2_4']; exec(open(r'<abs>/Tools/ue59/water2_slice_ground.py', encoding='utf-8').read())" 1200

Only those meshes (/Game/Redesign/V2Slice/SM_V2Slice_Ground_<key>) and the level's actors that hold them are touched:
the dressing, the facing, the masks and the slice's material stay as they are (Tools/redesign/build_v2slice.py makes all
of it again, 25 minutes).
"""
import os

import unreal

ROOT = os.path.abspath(unreal.Paths.project_dir())
KEYS = globals().get("KEYS") or ["2_2", "2_3", "2_4"]
B = {"STEPS": ["-"], "SAFE_ROOT": "", "__name__": "build_look"}
exec(open(os.path.join(ROOT, "Tools", "redesign", "build_look.py"), encoding="utf-8").read(), B)
eal, eas, les = B["eal"], B["eas"], B["les"]
SRC = os.path.join(ROOT, "SourceArt", "Redesign", "V2Slice")
DST = "/Game/Redesign/V2Slice"
unreal.EditorLoadingAndSavingUtils.new_blank_map(False)
les.load_level("/Game/Maps/L_ValleyV2")
ground = {}
for a in eas.get_all_level_actors():
    if isinstance(a, unreal.StaticMeshActor) and a.actor_has_tag("Ground") and a.static_mesh_component.static_mesh:
        n = a.static_mesh_component.static_mesh.get_name()
        if n.startswith(("SM_Valley2Ground_", "SM_V2Slice_Ground_")):
            ground[n.rsplit("Ground_", 1)[1]] = a
mi = eal.load_asset(DST + "/MI_V2Slice_Ground")
todo = [k for k in KEYS if k in ground and ground[k].static_mesh_component.static_mesh.get_name().startswith("SM_V2Slice")]
for k in todo:          # (the level holds the meshes about to be replaced: the actors let go of them first)
    ground[k].static_mesh_component.set_static_mesh(eal.load_asset("/Game/UE59/Valley2/SM_Valley2Ground_" + k))
unreal.SystemLibrary.collect_garbage()
done = 0
for k in todo:
    r = B["import_mesh"](os.path.join(SRC, "SM_V2Slice_Ground_%s.glb" % k), DST, mi)
    if r:
        ground[k].static_mesh_component.set_static_mesh(eal.load_asset(DST + "/SM_V2Slice_Ground_" + k))
        done += 1
les.save_current_level()
print("v2 slice: %d of %d ground mesh(es) imported again (%s)" % (done, len(KEYS), ", ".join(todo)))
