"""Builds /Game/Maps/L_Perazim (Baal-Perazim) in the open 5.9 editor from the plan's output (Tools/redesign/pzassets.py, then
Tools/redesign/perazim_bake.py). Made from build_highcliff.py; Highcliff's own builder and assets are not touched.

    python Tools/ue_py.py -c "STEPS=['materials','props','meshes','terrain','level','forest']; exec(open(r'<abs>/Tools/redesign/build_perazim.py', encoding='utf-8').read())" 7200

TAG: a region agent's scratch build ('peaks' / 'coast': what PERAZIM_TAG=<tag> perazim_bake.py --region <tag> wrote). It
builds /Game/Maps/Scratch/L_Perazim_<tag> from /Game/Redesign/Perazim_<tag> and /Game/UE59/Perazim_<tag>; L_Perazim and
its folders are the LEAD's alone (Docs/UE59/PERAZIM.md, "Previews and builds").
STEPS (default all but `ground`, in this order):
  materials  this map's own instances in its own folder (MI_PZ_rock, MI_PZ_stone, MI_PZ_plants, MI_Perazim_Ground and its
             masks); the shared slots (MI_RD_cobble, MI_RD_far_*) only if they are missing: nothing another map reads is saved
  props      this map's own props (SM_RD_LongBridge, SM_RD_PlankBridge) -> /Game/Redesign/Meshes
  meshes     the level's baked meshes (SourceArt/Redesign/<Name>/*.glb) -> /Game/Redesign/<Name>; ONLY=[prefixes]
  terrain    the water's sheets (Saved/<Name>/*.bin; Tools/ue59/build_valley.py's baker) -> /Game/UE59/<Name>
  level      the level: light (the sun tagged DayLook:Redesign and its DN: numbers), the ground (tag Ground), the facing and
             dressing, the blockers, the props and lamps, the realms' buildings, the harbours, markers, edge walls, water
  forest     every tree and plant (Saved/<Name>/scatter.*) into the level's AVLForest
  light / look / rim / own / sky   (not in the default) as build_highcliff.py's
SAFE_ROOT: the script refuses to run in an editor whose project folder does not end with it (default: SRW-ue59).
"""
import array
import json
import math
import os

import unreal

ROOT = os.path.abspath(unreal.Paths.project_dir())
SAFE_ROOT = globals().get("SAFE_ROOT", "SRW-ue59")
TAG = globals().get("TAG") or ""
NAME = "Perazim" + ("_" + TAG if TAG else "")
KEY = "perazim" + ("_" + TAG if TAG else "")
if SAFE_ROOT and not ROOT.replace("\\", "/").rstrip("/").endswith(SAFE_ROOT):
    raise RuntimeError("build_perazim.py: this editor's project is %s, not %s" % (ROOT, SAFE_ROOT))
if unreal.get_editor_subsystem(unreal.LevelEditorSubsystem) is None:
    raise RuntimeError("the editor's, not a game's")
STEPS = globals().get("STEPS") or ["materials", "props", "meshes", "terrain", "level", "forest"]
ONLY = globals().get("ONLY")
QUADS_DIR = globals().get("QUADS") or os.path.join(ROOT, "Saved", NAME)
# the grass (second pass, 8 Dec: the first, (0.14, 0.24, 0.055), took the red and blue out of the texture: a neon green).
# Now a natural deep green that the lush mask warms (MI_Highcliff_Ground's Warm 1): GRASS_TINT the cool, deep green of
# wet and shaded ground, GRASS_WARM the warm yellow-green of sunlit tops and slopes, GRASS_DRY the straw of dry tufts
GRASS_TINT = globals().get("GRASS_TINT") or (0.24, 0.25, 0.28)
GRASS_WARM = globals().get("GRASS_WARM") or (0.6, 0.4, 0.33)
GRASS_DRY = globals().get("GRASS_DRY") or (1.5, 0.6, 1.2)
ROCK_TINT = globals().get("ROCK_TINT") or (0.60, 0.46, 0.30)          # (phase 3: the concept's warm tan, as the peaks' pictures were taken; phase 1's 0.43 / 0.37 / 0.3 read grey-green)
STONE_TINT = globals().get("STONE_TINT") or (0.84, 0.76, 0.64)         # (the props' cut stone: warm, not the kit's cool grey)
PLANT_TINT = globals().get("PLANT_TINT") or (0.64, 0.68, 0.42)
# the map's own light: numbers of the day and night (Source/SovereignRealms/VLDayNight.cpp) for this level only, as its
# sun's tags `DN:<name>=<value>`. The golden hour of the concept: the gold from a higher sun (GoldFrom .. GoldTo degrees),
# deeper and stronger; a warmer midday sun; the low sun's fill less blue. Every other map keeps the game's numbers.
# Phase 3: the Redesign look's block cloud shadows (M_RD_CloudShadow: 8 m texels) lay on this map's big open meadows as
# hard-edged rectangles of shade from the overview (RdCloudShade 0.7), which the concept's clear day has none of: here
# they are faint from every height (RdCloudShade 0.2, RdCloudShadeLow 0.12).
LOOK = globals().get("LOOK") or dict(GoldFrom=14.0, GoldTo=40.0, GoldR=1.0, GoldG=0.62, GoldB=0.32, GoldBoost=1.2, GoldHaze=1.4, LowSunBlue=0.4,
                                     RdSunG=234.0, RdSunB=198.0, RdCloudShade=0.2, RdCloudShadeLow=0.12)
# the map refresh (10 Dec 2026, Docs/UE59/MAP_REFRESH.md):
# TURF_STEP: a step of the ground this many texels high or less is turf all the way down (16.5: half a metre; the
# material's own 6.5 showed a line of soil at every quarter-metre step and a hillside read as a ploughed field).
TURF_STEP = float(globals().get("TURF_STEP", 16.5))
# FLAT (phase 3, the owner's "natural, not staircases"): M_RD_Ground lights a riser as the little wall it is close by and
# as level ground from far off, easing between FlatNear and FlatFar (the material's own 40 and 120 m). On this map's
# walked hillsides (quarter-slab steps every column or two) that left every tread hatched with its riser's shade from
# 40 to 120 m, the distances the spurs are seen from in every view but the high RTS one: a hillside read as a flight
# of fine stairs. Here a riser is a wall only within 7 m (eye level, where a block world's steps are its look) and
# level ground from 28 m: a hillside reads as one smooth slope. This map's own instance; no other map changes.
# 11 Dec 2026 (the owner: "we're barely zoomed out, and it's already looking kind of blotchy"): 7 / 28 m put that change
# of light right at the close RTS zooms. Now M_RD_Ground's LowStep (below) keeps a low riser from ever being lit as a
# whole wall, so the distances can stand back out again: 30 to 90 m.
FLAT = globals().get("FLAT") or (3000.0, 9000.0)
# SIDE: and a riser is DRAWN as the ground's side (a first texel of turf, then turf a fifth darker: the band that hatched
# the hillsides) only close by, fading into its column's own top between these (the material's own 220 and 420 m).
# 11 Dec 2026: 9 / 32 m was the other half of the blotches (a bank's soil and a path's pale edge fading into the tops in
# the middle of the close RTS zooms). With LowStep a low step has no side of its own to fade; a real bank (over half a
# metre) keeps its soil out to 70 m and is its top from 160 m, beyond the mid RTS zoom.
SIDE = globals().get("SIDE") or (7000.0, 16000.0)
# LOW_STEP: M_RD_Ground's LowStep and LowFlat on this map's instance (Tools/redesign/build_look.py, GROUND_CODE and
# FLAT_CODE: a step of TurfStep texels or under is its column's own surface all the way down, whatever the layer, and is
# lit LowFlat of the way to level ground from close by). The material's own LowStep is 0: no other map changes.
LOW_STEP = globals().get("LOW_STEP") or (1.0, 0.7)
# ROCK_PROPS: props whose stone is the cliffs' own rock (MI_PZ_rock), not the cut stone (MI_PZ_stone): the rock over the
# portals of the mines cut into crags (it was a dark grey panel in a tan crag)
ROCK_PROPS = ("SM_RD_CragLintel",)
ROCK_MOSS = float(globals().get("ROCK_MOSS", 0.6))        # (MI_PZ_rock's MossAmount; 0.85 before phase 3: the lowland's bluffs and crags read grey-green, not the concept's tan)
# FAR_GRASS: the grass of the lands round the map (MI_PZ_far_grass, this map's own: the shared MI_RD_far_grass was a flat
# lime beside the map's deep green, most of all beyond the south-west and south-east corners, where open hills stand
# beside the meadows). Read against the map's own meadows in the wide view at noon and at the golden hour.
FAR_GRASS = globals().get("FAR_GRASS") or (0.82, 0.49, 0.5)
# SKY: 'soft' the engine's volumetric cloud layer (as Lanternwick Vale's), 'blocks' the game's block clouds.
SKY = globals().get("SKY") or "soft"
CLOUD = globals().get("CLOUD") or dict(layer_bottom_altitude=3.0, layer_height=4.0)
# CLOUD_LIGHT: how much of the sun's light the cloud layer scatters, beside the engine's 1 (the sun's
# CloudScatteredLuminanceScale). This map's light is the Redesign look's: its sun is half the Vale's (5 lux for 10)
# and its sky's luminance is raised 2.2 / 3.6 / 6.2 for the Vale's 1 / 1.75 / 3.9, so the same clouds stood a fifth
# as bright against their sky as the Vale's and all but vanished (a first try, 10 Dec 2026: an empty sky at noon
# and at the golden hour). This puts them back where the Vale has them.
CLOUD_LIGHT = globals().get("CLOUD_LIGHT") or (4.2, 4.0, 3.5)
MAP = "/Game/Maps/Scratch/L_" + NAME if TAG else "/Game/Maps/L_Perazim"
LVL = "/Game/Redesign/" + NAME

# the redesign's helpers (build_look.py, no steps of its own)
B = {"STEPS": ["-"], "SAFE_ROOT": "", "__name__": "build_look"}
exec(open(os.path.join(ROOT, "Tools", "redesign", "build_look.py"), encoding="utf-8").read(), B)
B["LVL"] = LVL                                             # (the lamps' flicker instances are this level's)
eal, eas, les, mel = B["eal"], B["eas"], B["les"], B["mel"]
MAT, MESH, SRC_RD = B["MAT"], B["MESH"], B["SRC"]
# the Valley's baker (build_valley.py, no steps of its own): the water and the scenery's quads -> Nanite meshes
V = {"VALLEY": NAME, "STEPS": ["-"], "__name__": "build_valley"}
exec(open(os.path.join(ROOT, "Tools", "ue59", "build_valley.py"), encoding="utf-8").read(), V)
V["QUADS"] = QUADS_DIR
L = V["L"]
L["MAP"] = MAP
L["SELECTABLE"].update({"SM_Dock": "Dock"})                # (the harbours' piers, 10 Dec 2026: UVLHarbours' click target and the side's Dock)
rd = json.load(open(os.path.join(SRC_RD, KEY + ".json")))
layout = json.load(open(os.path.join(ROOT, "SourceArt", KEY + ".json")))

# the slots this map adds: (texture, scalars, vectors)
EXTRA = {
    "cobble": ("T_RD_cobble", dict(EdgeDark=0.62, EdgeMid=0.86, MossAmount=0.6, MossTop=0.6, MossBase=0.0, MossDrip=0.0, Roughness=0.9), dict(Tint=(1.0, 1.0, 1.0)), "T_RD_moss"),
    # gold (11 Dec 2026, the owner: "this cart should have gold, not stone"): the mine carts' and ore piles' nuggets
    # (pzassets.gold_heap): the kit's plain paint texture, a warm yellow, half metallic (bright edges), a faint glow of its own so it reads at night
    "gold": ("T_RD_paint", dict(EdgeDark=0.55, EdgeMid=0.85, EdgeLight=1.45, Roughness=0.32, Metallic=0.55, Specular=0.6, Emissive=0.1), dict(Tint=(1.0, 0.7, 0.1)), None),
    "far_grass": ("T_RD_grass", dict(EdgeDark=1.0, EdgeMid=1.0, EdgeLight=1.0, Roughness=0.95, Specular=0.15), dict(Tint=(0.66, 0.7, 0.5)), None),
    "far_stone": ("T_RD_stone", dict(EdgeDark=1.0, EdgeMid=1.0, EdgeLight=1.0, MossAmount=0.0, MossBase=0.18, MossTop=0.0, Roughness=0.92), dict(Tint=(0.5, 0.45, 0.38)), "T_RD_moss"),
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
    # (11 Dec 2026: M_RD_Ground with LowStep and LowFlat. Built again from build_look.py only if it has not got them)
    gm = eal.load_asset(MAT + "/M_RD_Ground")
    if "LowStep" not in [str(n) for n in mel.get_scalar_parameter_names(gm)]:
        B["m_ground"]()
        print("materials: M_RD_Ground built again (LowStep, LowFlat)")
    for slot, (tex, scalars, vectors, moss) in EXTRA.items():
        if eal.does_asset_exist(MAT + "/MI_RD_" + slot):       # (shared with the other new maps: made only if missing, never saved again)
            continue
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
    mi = B["instance"]("MI_PZ_rock", block, LVL)
    mel.set_material_instance_texture_parameter_value(mi, "Tex", eal.load_asset(B["TEX"] + "/T_RD_stone"))
    mel.set_material_instance_texture_parameter_value(mi, "MossTex", eal.load_asset(B["TEX"] + "/T_RD_moss"))
    for k, v in dict(MossAmount=ROCK_MOSS, MossTop=1.2, MossBase=0.05, MossDrip=6.0, EdgeDark=0.5, EdgeMid=0.8, Roughness=0.92).items():
        mel.set_material_instance_scalar_parameter_value(mi, k, v)
    mel.set_material_instance_vector_parameter_value(mi, "Tint", unreal.LinearColor(ROCK_TINT[0], ROCK_TINT[1], ROCK_TINT[2], 1.0))
    mel.set_material_instance_vector_parameter_value(mi, "MossTint", unreal.LinearColor(0.62, 0.72, 0.5, 1.0))
    mel.update_material_instance(mi)
    eal.save_loaded_asset(mi, False)
    # the props' cut stone: the kit's stone, warm (the sheepfold's walls read blue-grey beside the grass)
    mi = B["instance"]("MI_PZ_stone", block, LVL)
    mel.set_material_instance_texture_parameter_value(mi, "Tex", eal.load_asset(B["TEX"] + "/T_RD_stone"))
    mel.set_material_instance_texture_parameter_value(mi, "MossTex", eal.load_asset(B["TEX"] + "/T_RD_moss"))
    for k, v in dict(MossAmount=0.85, MossTop=1.2, MossBase=0.05, MossDrip=6.0, EdgeDark=0.5, EdgeMid=0.8, Roughness=0.92).items():
        mel.set_material_instance_scalar_parameter_value(mi, k, v)
    mel.set_material_instance_vector_parameter_value(mi, "Tint", unreal.LinearColor(STONE_TINT[0], STONE_TINT[1], STONE_TINT[2], 1.0))
    mel.set_material_instance_vector_parameter_value(mi, "MossTint", unreal.LinearColor(0.7, 0.72, 0.5, 1.0))
    mel.update_material_instance(mi)
    eal.save_loaded_asset(mi, False)
    # the plants' cards a deeper green than the mine test's (an instance of their own: the mine test keeps its)
    mi = B["instance"]("MI_PZ_plants", eal.load_asset(MAT + "/M_RD_Plant"), LVL)
    mel.set_material_instance_vector_parameter_value(mi, "Tint", unreal.LinearColor(PLANT_TINT[0], PLANT_TINT[1], PLANT_TINT[2], 1.0))
    mel.update_material_instance(mi)
    eal.save_loaded_asset(mi, False)
    far_grass_mi()
    ground_mi()
    print("materials: %d slots, MI_PZ_rock, MI_PZ_stone, MI_PZ_plants, MI_PZ_far_grass, MI_%s_Ground" % (len(EXTRA), NAME))


def far_grass_mi():
    """MI_PZ_far_grass: the lands' grass round THIS map (FAR_GRASS). The shared MI_RD_far_grass is the Lanternwick
    rings' too and is not touched."""
    tex, scalars, vectors, moss = EXTRA["far_grass"]
    mi = B["instance"]("MI_PZ_far_grass", eal.load_asset(MAT + "/M_RD_Block"), LVL)
    mel.set_material_instance_texture_parameter_value(mi, "Tex", eal.load_asset(B["TEX"] + "/" + tex))
    for k, v in scalars.items():
        mel.set_material_instance_scalar_parameter_value(mi, k, v)
    mel.set_material_instance_vector_parameter_value(mi, "Tint", unreal.LinearColor(FAR_GRASS[0], FAR_GRASS[1], FAR_GRASS[2], 1.0))
    mel.update_material_instance(mi)
    eal.save_loaded_asset(mi, False)
    return mi


def ring_look():
    """The lands round the map (the level's Scenery: the rings, the far lands, the peaks): their grass is this map's own
    MI_PZ_far_grass, as an override on the level's actors (the baked meshes keep the shared slot: no mesh is saved
    again). -> how many slots were given it."""
    mi = eal.load_asset(LVL + "/MI_PZ_far_grass") or far_grass_mi()
    n = 0
    for a in eas.get_all_level_actors():
        if not isinstance(a, unreal.StaticMeshActor) or str(a.get_folder_path()) != "Scenery":
            continue
        c = a.static_mesh_component
        sm = c.static_mesh
        if not sm or not sm.get_name().startswith(("SM_" + NAME + "Ring", "SM_" + NAME + "Far", "SM_" + NAME + "Peaks")):
            continue
        for i, slot in enumerate(c.get_material_slot_names()):
            if str(slot) in ("grass", "grass_side"):
                c.set_material(i, mi)
                n += 1
    return n


def sky_step():
    """The sky's clouds. 'soft' (the map refresh, from Lanternwick Vale): the engine's volumetric cloud layer over the
    sky atmosphere, and the game's AVLSky kept for its birds alone (no block clouds: from the ground they were flat
    white slabs overhead). 'blocks': the block clouds again, no cloud layer."""
    sk = rd.get("sky") or {}
    for a in eas.get_all_level_actors():
        if isinstance(a, unreal.VolumetricCloud):
            eas.destroy_actor(a)
    skies = [a for a in eas.get_all_level_actors() if isinstance(a, unreal.VLSky)]
    for a in skies:
        if SKY == "soft":
            a.set_editor_property("cloud_centres", [])
            a.set_editor_property("cloud_sizes", [])
        else:
            a.set_editor_property("cloud_centres", [B["vec"](c[0], c[1], c[2]) for c in sk.get("clouds", [])])
            a.set_editor_property("cloud_sizes", [unreal.Vector(c[3] * 100.0, c[4] * 100.0, c[5] * 100.0) for c in sk.get("clouds", [])])
    made = 0
    if SKY == "soft":
        a = B["spawn"](unreal.VolumetricCloud, unreal.Vector(0, 0, 0), None, "Clouds", "Light")
        c = a.get_component_by_class(unreal.VolumetricCloudComponent)
        for k, v in CLOUD.items():
            c.set_editor_property(k, v)
        made = 1
    lit = (1.0, 1.0, 1.0)
    for a in eas.get_all_level_actors():                   # (the sun: the light the clouds are lit by)
        if isinstance(a, unreal.DirectionalLight) and "DayLook:Redesign" in [str(t) for t in a.tags]:
            lit = CLOUD_LIGHT if SKY == "soft" else (1.0, 1.0, 1.0)
            a.get_component_by_class(unreal.DirectionalLightComponent).set_editor_property("cloud_scattered_luminance_scale", unreal.LinearColor(lit[0], lit[1], lit[2], 1.0))
    return "sky %s: %d AVLSky (birds%s), %d cloud layer, the sun's light on the clouds x %s" % (SKY, len(skies), "" if SKY == "soft" else " and block clouds", made, (lit,))


def ground_master():
    """The ground's sides (second pass): T_RD_bank and T_RD_pathbank, and M_RD_Ground made again with them (build_look.py
    m_ground: an upright face drawn as the ground's side on its own axis; the far ground's normal eased up). Shared with
    the mine test and the V2 slice: their tops are drawn as before (Warm 0; their risers are their own block faces)."""
    B["textures"](["T_RD_bank", "T_RD_pathbank"])
    B["m_ground"]()


def ground_mi(own=False):
    """own True (the step `own`): only what is this map's alone, the masks (ONLY names them: default both) and the
    instance's numbers; the path's texture, T_HC_path, which the Lanternwick maps read too, is not imported again."""
    masks = []
    for name in ("T_" + NAME + "_MaskA", "T_" + NAME + "_MaskB"):
        if own and ONLY and name not in ONLY:
            masks.append(eal.load_asset(LVL + "/" + name))
            continue
        tex = B["import_png"](os.path.join(SRC_RD, NAME, name + ".png"), LVL)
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
    mi = B["instance"]("MI_" + NAME + "_Ground", eal.load_asset(MAT + "/M_RD_Ground"), LVL)
    mel.set_material_instance_texture_parameter_value(mi, "MaskA", masks[0])
    mel.set_material_instance_texture_parameter_value(mi, "MaskB", masks[1])
    m = rd["mask"]
    mel.set_material_instance_vector_parameter_value(mi, "MaskOrigin", unreal.LinearColor(m["x0"], m["y0"], m["size"], 1.0))
    for k, v in (("GrassTint", GRASS_TINT), ("GrassWarm", GRASS_WARM), ("GrassDry", GRASS_DRY)):
        mel.set_material_instance_vector_parameter_value(mi, k, unreal.LinearColor(v[0], v[1], v[2], 1.0))
    mel.set_material_instance_scalar_parameter_value(mi, "Warm", 1.0)
    mel.set_material_instance_scalar_parameter_value(mi, "DryTufts", 0.14)
    mel.set_material_instance_scalar_parameter_value(mi, "TurfStep", TURF_STEP)
    mel.set_material_instance_scalar_parameter_value(mi, "FlatNear", FLAT[0])
    mel.set_material_instance_scalar_parameter_value(mi, "FlatFar", FLAT[1])
    mel.set_material_instance_scalar_parameter_value(mi, "SideNear", SIDE[0])
    mel.set_material_instance_scalar_parameter_value(mi, "SideFar", SIDE[1])
    mel.set_material_instance_scalar_parameter_value(mi, "LowStep", LOW_STEP[0])
    mel.set_material_instance_scalar_parameter_value(mi, "LowFlat", LOW_STEP[1])
    pt = None if own else B["import_png"](os.path.join(SRC_RD, NAME, "T_HC_path.png"), LVL)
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


def tag_sun():
    """The level's own light: LOOK as its sun's DN: tags, beside DayLook:Redesign."""
    for a in eas.get_all_level_actors():
        if isinstance(a, unreal.DirectionalLight) and "DayLook:Redesign" in [str(t) for t in a.tags]:
            a.tags = [unreal.Name("DayLook:Redesign")] + [unreal.Name("DN:%s=%g" % (k, v)) for k, v in sorted(LOOK.items())]
            return [str(t) for t in a.tags]
    return None


def leave_level():
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    if world and world.get_name() == MAP.rsplit("/", 1)[-1]:
        les.save_current_level()
        les.load_level("/Engine/Maps/Entry")
        unreal.SystemLibrary.collect_garbage()


# this map's own props (the kit's others are in /Game/Redesign/Meshes already: Highcliff's builder imports them). Phase 3:
# the lead's (the plank bridge, player two's zig-zag pier and wharf), the peaks' (the long bridge, the snow: the two
# snow caps' glbs are written by perazim_bake.py from the plan's heights, so this step runs AFTER every bake) and the
# coast's eleven (pzassets_coast.PROPS: blossom trees, shore rocks, the quay's boardwalk, the crags' rock).
PZ_PROPS = ["SM_RD_PlankBridge", "SM_RD_ZigPier", "SM_RD_Wharf", "SM_RD_GoldCart", "SM_RD_GoldOre_A", "SM_RD_GoldOre_B",
            "SM_RD_LongBridge", "SM_RD_PzSnow_A", "SM_RD_PzSnow_B", "SM_RD_PzSnowCap_W", "SM_RD_PzSnowCap_E",
            # (11 Dec 2026: the blossom trees are NOT imported here any more. They are Tools/redesign/build_trees.py's now, the
            # detailed ones, their trunks crisp Nanite; importing them from here again took that away)
            "SM_RD_SeaRock_A", "SM_RD_SeaRock_B", "SM_RD_SeaRock_C", "SM_RD_PierWalk", "SM_RD_CragLintel"]


def props_step():
    leave_level()
    names = PZ_PROPS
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


def nanite_ground(mesh):
    """A ground chunk as the performance pass has it (Tools/ue59/enable_voxel_nanite.py, a7e5e825): crisp voxel Nanite,
    every triangle kept, and the fallback every triangle too (the chunk's collision is its faces). -> Nanite triangles."""
    sms = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    ns = sms.get_nanite_settings(mesh)
    ns.enabled = True
    ns.keep_percent_triangles = 1.0
    ns.trim_relative_error = 0.0
    ns.fallback_target = unreal.NaniteFallbackTarget.PERCENT_TRIANGLES
    ns.fallback_percent_triangles = 1.0
    ns.fallback_relative_error = 0.0
    sms.set_nanite_settings(mesh, ns, apply_changes=True)
    if not mesh.has_valid_nanite_data():
        raise RuntimeError("no Nanite data for " + mesh.get_name())
    eal.save_loaded_asset(mesh, False)
    return mesh.get_num_nanite_triangles()


def meshes_step():
    leave_level()
    gmi = eal.load_asset(LVL + "/MI_" + NAME + "_Ground") or ground_mi()
    n, tris, ntris = 0, 0, 0
    names = [x for kind in rd["chunks"].values() for x in kind]
    with unreal.ScopedSlowTask(len(names), NAME + "'s meshes") as task:
        task.make_dialog(False)
        for name in names:
            task.enter_progress_frame(1)
            if ONLY and not name.startswith(tuple(ONLY)):
                continue
            r = B["import_mesh"](os.path.join(SRC_RD, NAME, name + ".glb"), LVL, gmi)
            if r:
                n += 1
                tris += r[0].get_num_triangles(0)
                if name.startswith("SM_" + NAME + "_Ground_"):
                    ntris += nanite_ground(r[0])
    # (what an earlier bake made and this one did not: gone, so the folder holds this plan's meshes only)
    gone = 0
    if not ONLY:
        keep = set(names) | set(n_ + "_Col" for n_ in names)
        for path in eal.list_assets(LVL, recursive=False, include_folder=False):
            nm = path.rsplit("/", 1)[-1].split(".")[0]
            if nm.startswith("SM_" + NAME + "_") and nm not in keep:
                eal.delete_asset(path.split(".")[0])
                gone += 1
    print("meshes: %d imported, %d triangles (LOD 0), the ground's Nanite %d; %d old ones deleted" % (n, tris, ntris, gone))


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
    tag_sun()
    print(sky_step())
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
                rock = eal.load_asset(LVL + "/MI_PZ_rock")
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
        stone = eal.load_asset(LVL + ("/MI_PZ_rock" if p["mesh"] in ROCK_PROPS else "/MI_PZ_stone"))
        pc = a.static_mesh_component
        for i, slot in enumerate(pc.get_material_slot_names()):
            if str(slot) in ("RD_stone", "stone") and stone:
                pc.set_material(i, stone)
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
    # the blossoms' petals (11 Dec 2026; perazim_bake.petals): piles on the ground (decor: no collision, no shadow, gone
    # past 120 m) and one falling-petal system a grove
    pt = rd.get("petals") or {}
    npile = 0
    for (mesh, x, y, z, yaw, sc) in pt.get("piles", []):
        a = static(MESH + "/" + mesh, "Dressing/Petals", (x, y, z), yaw, sc, collide=False, shadow=False)
        if a is None:
            print("MISSING", mesh)
            continue
        c = a.static_mesh_component
        c.set_editor_property("ld_max_draw_distance", 12000.0)
        c.set_editor_property("affect_distance_field_lighting", False)
        c.set_editor_property("affect_dynamic_indirect_lighting", False)
        npile += 1
    pf = eal.load_asset("/Game/Redesign/FX/NS_RD_PetalFall")
    nfx = 0
    for (x, y, z, rate, size) in pt.get("fx", []):
        if pf:
            a = eas.spawn_actor_from_object(pf, B["vec"](x, y, z), unreal.Rotator(0, 0, 0))
            a.set_folder_path("Ambience/Petals")
            a.set_actor_label("PetalFall")
            c = a.get_component_by_class(unreal.NiagaraComponent)
            c.set_variable_float("SpawnRate", float(rate))
            c.set_variable_vec3("VolumeSize", unreal.Vector(float(size[0]), float(size[1]), float(size[2])))
            nfx += 1
    print("petals: %d piles, %d falling-petal systems%s" % (npile, nfx, "" if pf else " (NS_RD_PetalFall MISSING)"))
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
        tags = list(a.tags) + [unreal.Name(s) for s in it.get("tags", [])]
        if it.get("cloth") == 1 and red:                        # (the enemy harbour's ship: its sail and banners in red)
            c = a.static_mesh_component
            for i, slot in enumerate(c.get_material_slot_names()):
                if "cloth" in str(slot).lower():
                    c.set_material(i, red)
        if any(s.startswith("TroopShip") for s in it.get("tags", [])):     # the troop ship's place at its dock (UVLFleet puts the
            c = a.static_mesh_component                                      # ship there and hides this one): nothing hits it
            c.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
            c.set_editor_property("can_ever_affect_navigation", False)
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
    rim()
    L["ambience"](layout, L["LAMP_POINTS"])
    ng, nsc = V["ground_and_scenery"]()
    ring_look()
    les.save_current_level()
    print("perazim level: %s; %d props, %d blockers, %d lamps, %d realm buildings (teams %s), %d markers, %d water sheets, %d scenery meshes" % (
        counts, len(rd["props"]), nb, nl, placed, teams, len(layout["markers"]), ng, nsc))


def rim():
    """The map's edge (8 Dec, the owner's "falling off the world"): the ground ends at the square's side, and the
    scenery beyond it (the slopes, the peaks) has no collision, so whoever walked over the side fell out of the world.
    The old builder's walls (L["walls"]) were tagged Barrier, which stops nothing since batch 4 (UVLGrid::
    ApplyLevelCollision, vl.Barriers 0), and stood 40 m tall from -10 m, under the 50 to 72 m ground of the north and
    east edges. These are hidden and untagged: the map's edge walls, pawns only (clicks, arrows, the camera pass), from
    under the sea's floor to far over the highest ground."""
    for a in eas.get_all_level_actors():
        if str(a.get_folder_path()) == "Bounds":
            eas.destroy_actor(a)
    cube = eal.load_asset("/Engine/BasicShapes/Cube")
    half = layout["terrain"]["half"] - 1.0             # (the wall's middle a metre in: its inner face 1.5 m from the side)
    lo, hi = -30.0, 280.0                             # (the west peak stands 182 m)
    for (x, y, sx, sy) in ((half, 0, 1, 2 * half + 2), (-half, 0, 1, 2 * half + 2), (0, half, 2 * half + 2, 1), (0, -half, 2 * half + 2, 1)):
        a = eas.spawn_actor_from_object(cube, L["vec"](x, y, (lo + hi) * 0.5), unreal.Rotator(0, 0, 0))
        a.set_actor_scale3d(unreal.Vector(sx, sy, hi - lo))
        a.set_folder_path("Bounds")
        a.set_actor_label("MapEdge")
        a.set_actor_hidden_in_game(True)
        a.tags = []
        c = a.static_mesh_component
        c.set_mobility(unreal.ComponentMobility.STATIC)
        c.set_editor_property("use_default_collision", False)
        c.set_collision_enabled(unreal.CollisionEnabled.QUERY_AND_PHYSICS)
        c.set_collision_object_type(unreal.CollisionChannel.ECC_WORLD_STATIC)
        c.set_collision_response_to_all_channels(unreal.CollisionResponseType.ECR_IGNORE)
        c.set_collision_response_to_channel(unreal.CollisionChannel.ECC_PAWN, unreal.CollisionResponseType.ECR_BLOCK)
        c.set_editor_property("cast_shadow", False)
        c.set_visibility(False)
    return 4


CULL = {"SM_RD_Grass": 11000.0, "SM_RD_Weed": 11000.0, "SM_RD_TallGrass": 15000.0, "SM_RD_Fern": 17000.0, "SM_RD_Bluebell": 17000.0, "SM_RD_Poppy": 17000.0,
        "SM_RD_WhiteFlower": 17000.0, "SM_RD_Bush": 40000.0}
# (shrubs too, the style guide's rule: "darker green tufts in the turf, never black dots, with a softened tapered foot and no shadow")
NO_SHADOW = ("SM_RD_Grass", "SM_RD_Weed", "SM_RD_TallGrass", "SM_RD_Fern", "SM_RD_Bluebell", "SM_RD_Poppy", "SM_RD_WhiteFlower", "SM_RD_Bush")
# (the performance pass, c872fed3, Tools/ue59/enable_voxel_nanite.py: these sway only to 45 m, "under a pixel beyond")
SWAY_NEAR = ("SM_RD_Grass", "SM_RD_Bluebell", "SM_RD_WhiteFlower", "SM_RD_Poppy")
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
                c.set_editor_property("world_position_offset_disable_distance", 4500 if name.startswith(SWAY_NEAR) else 6000)
                plants = eal.load_asset(LVL + "/MI_PZ_plants")
                for i, slot in enumerate(c.get_material_slot_names()):
                    if "plants" in str(slot) and plants:
                        c.set_material(i, plants)
            n["plants"] += len(ts)
    les.save_current_level()
    print("forest: %d trees, %d plants in %d kinds" % (n["trees"], n["plants"], len(kinds)))


if "ground" in STEPS:                                      # (the ground's master material and its side textures)
    ground_master()
if "materials" in STEPS:
    materials()
if "own" in STEPS:
    leave_level()
    far_grass_mi()
    ground_mi(own=True)
    print("own: MI_PZ_far_grass %s, MI_%s_Ground (TurfStep %g), masks %s" % ((FAR_GRASS,), NAME, TURF_STEP, list(ONLY) if ONLY else "both"))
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
if "rim" in STEPS:                                         # (only the map's edge walls again: rim())
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    if not world or world.get_name() != MAP.rsplit("/", 1)[-1]:
        les.load_level(MAP)
    print("rim: %d walls" % rim())
    les.save_current_level()
if "light" in STEPS:                                       # (only the light, the sky and the clouds again: the sun's midday from the json)
    B["relight"](rd)
    tag_sun()
    print(sky_step())
    les.save_current_level()
if "ring" in STEPS or "sky" in STEPS:                      # (only the lands' grass round the map / only the sky's clouds)
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    if not world or world.get_name() != MAP.rsplit("/", 1)[-1]:
        les.load_level(MAP)
    if "ring" in STEPS:
        far_grass_mi()
        print("ring: %d grass slots of the lands round the map given MI_PZ_far_grass %s" % (ring_look(), (FAR_GRASS,)))
    if "sky" in STEPS:
        print(sky_step())
    les.save_current_level()
if "look" in STEPS:                                        # (only the sun's DN: tags: the map's own light numbers)
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    if not world or world.get_name() != MAP.rsplit("/", 1)[-1]:
        les.load_level(MAP)
    print("sun tags:", tag_sun())
    les.save_current_level()
