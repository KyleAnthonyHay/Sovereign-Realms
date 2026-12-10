"""Puts the redesign's slice into /Game/Maps/L_ValleyV2 (the open 5.9 editor; after Tools/redesign/v2slice_plan.py):

    python Tools/ue_py.py -c "exec(open(r'<abs>/Tools/redesign/build_v2slice.py', encoding='utf-8').read())" 2400

- imports SourceArt/Redesign/V2Slice (meshes, masks) into /Game/Redesign/V2Slice and makes MI_V2Slice_Ground;
- in L_ValleyV2: the twelve ground actors of the slice take the slice's own ground meshes (same heights, same place,
  still tagged Ground, collision = their faces); the facing, the dressing by cull group, the blockers and the quarry's
  props are placed under the folder Redesign (placed again on every run). Nothing else of the level is touched.
To take the slice out again: UNDO=True (the ground actors get V2's meshes back, the Redesign folder is emptied).
The functions are Tools/redesign/build_look.py's (run here with no steps of its own).
"""
import json
import os

import unreal

ROOT = os.path.abspath(unreal.Paths.project_dir())
B = {"STEPS": ["-"], "SAFE_ROOT": "", "__name__": "build_look"}
exec(open(os.path.join(ROOT, "Tools", "redesign", "build_look.py"), encoding="utf-8").read(), B)
eal, eas, les, mel = B["eal"], B["eas"], B["les"], B["mel"]
UNDO = globals().get("UNDO", False)
SRC = os.path.join(ROOT, "SourceArt", "Redesign", "V2Slice")
DST = "/Game/Redesign/V2Slice"
BASE = "/Game/Maps/L_ValleyV2"
MAP = globals().get("MAP") or BASE          # MAP='/Game/Maps/L_ValleyV2_Slice': a trial copy of the level (made from V2's when it is not there)
if MAP != BASE and not eal.does_asset_exist(MAP):
    eal.duplicate_asset(BASE, MAP)
    eal.save_asset(MAP, only_if_is_dirty=False)
lay = json.load(open(os.path.join(ROOT, "SourceArt", "Redesign", "v2slice.json")))

les.load_level(MAP)
for a in eas.get_all_level_actors():
    if str(a.get_folder_path()).startswith("Redesign"):
        eas.destroy_actor(a)
ground = {}
for a in eas.get_all_level_actors():
    if isinstance(a, unreal.StaticMeshActor) and a.actor_has_tag("Ground") and a.static_mesh_component.static_mesh:
        n = a.static_mesh_component.static_mesh.get_name()
        if n.startswith(("SM_Valley2Ground_", "SM_V2Slice_Ground_")):
            ground[n.rsplit("Ground_", 1)[1]] = a
if UNDO:
    n = 0
    for name in lay["chunks"]["ground"]:
        key = name.rsplit("Ground_", 1)[1]
        if key in ground:
            ground[key].static_mesh_component.set_static_mesh(eal.load_asset("/Game/UE59/Valley2/SM_Valley2Ground_" + key))
            n += 1
    les.save_current_level()
    print("v2 slice taken out: %d ground actors back on V2's meshes" % n)
else:
    masks = []
    for name in ("T_V2Slice_MaskA", "T_V2Slice_MaskB"):
        tex = B["import_png"](os.path.join(SRC, name + ".png"), DST)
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
    mi = B["instance"]("MI_V2Slice_Ground", eal.load_asset(B["MAT"] + "/M_RD_Ground"), DST)
    mel.set_material_instance_texture_parameter_value(mi, "MaskA", masks[0])
    mel.set_material_instance_texture_parameter_value(mi, "MaskB", masks[1])
    m = lay["mask"]
    mel.set_material_instance_vector_parameter_value(mi, "MaskOrigin", unreal.LinearColor(m["x0"], m["y0"], m["size"], 1.0))
    # (the slice's grass at V2's own depth of green, or the slice shows as a lighter rectangle from 500 m)
    mel.set_material_instance_vector_parameter_value(mi, "GrassTint", unreal.LinearColor(0.39, 0.56, 0.36, 1.0))
    mel.update_material_instance(mi)
    eal.save_loaded_asset(mi, False)
    # (the level holds the ground meshes about to be replaced: the actors let go of them first)
    names = [n for kind in lay["chunks"].values() for n in kind]
    for name in lay["chunks"]["ground"]:
        key = name.rsplit("Ground_", 1)[1]
        if key in ground and ground[key].static_mesh_component.static_mesh.get_name().startswith("SM_V2Slice"):
            ground[key].static_mesh_component.set_static_mesh(eal.load_asset("/Game/UE59/Valley2/SM_Valley2Ground_" + key))
    unreal.SystemLibrary.collect_garbage()
    tris = 0
    for name in names:
        r = B["import_mesh"](os.path.join(SRC, name + ".glb"), DST, mi)
        tris += r[0].get_num_triangles(0) if r else 0
    swapped = 0
    for name in lay["chunks"]["ground"]:
        key = name.rsplit("Ground_", 1)[1]
        if key in ground:
            ground[key].static_mesh_component.set_static_mesh(eal.load_asset(DST + "/" + name))
            swapped += 1
        else:
            print("NO GROUND ACTOR for", name)
    static = B["static"]
    n = 0
    for kind, shadow, far in (("facing", True, 0), ("scatter", True, 0), ("pebbles", False, 6000), ("flowers", True, 17000), ("plants", False, 0), ("ferns", False, 17000), ("bushes", False, 40000)):
        for name in lay["chunks"].get(kind, []):
            a = static(DST + "/" + name, "Redesign/" + kind.capitalize(), collide=False, shadow=shadow)
            c = a.static_mesh_component
            if far:
                c.set_editor_property("ld_max_draw_distance", float(far))
            if kind != "facing":                               # small decor: not in the distance fields, not in the Lumen scene
                c.set_editor_property("affect_distance_field_lighting", False)
                c.set_editor_property("affect_dynamic_indirect_lighting", False)
            n += 1
    for name in lay["chunks"]["blockers"]:
        a = static(DST + "/" + name, "Redesign/Blockers", shadow=False)
        a.set_actor_hidden_in_game(True)
        c = a.static_mesh_component
        c.set_editor_property("use_default_collision", False)
        c.set_collision_response_to_all_channels(unreal.CollisionResponseType.ECR_IGNORE)
        c.set_collision_response_to_channel(unreal.CollisionChannel.ECC_PAWN, unreal.CollisionResponseType.ECR_BLOCK)
        c.set_visibility(False)
    nl = 0
    for p in lay["props"]:
        meta = B["meta_of"](p["mesh"])
        a = static(B["MESH"] + "/" + p["mesh"], "Redesign/Props", p["pos"], p["yaw"], p["scale"], collide=False)
        if meta.get("blockers"):
            b = B["blocker"](p["mesh"], p["pos"], p["yaw"], p["scale"])
            b.set_folder_path("Redesign/Blockers")
        for (lx, ly, lz, size) in meta.get("lights", []):
            lamp = B["lamp"](B["world_of"]((lx, ly, lz), p["pos"], p["yaw"], p["scale"]), size, 20 + nl)
            lamp.set_folder_path("Redesign/Lamps")
            nl += 1
    les.save_current_level()
    print("v2 slice: %d ground actors on the slice's meshes, %d dressing meshes, %d props, %d lamps; %d triangles imported (LOD 0)" % (swapped, n, len(lay["props"]), nl, tris))
