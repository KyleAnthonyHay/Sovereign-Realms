"""Enable crisp voxel Nanite on high-triangle static voxel meshes (trees, bushes, rocks,
tall grass, grass tufts, flowers, wheat, buildings, and static props) and clean up Lumen/foliage
flags on L_ValleyV2 and L_Highcliff.

Run with rendering enabled so material shader maps compile cleanly:
    UnrealEditor-Cmd.exe SovereignRealms.uproject -ExecutePythonScript=Tools/ue59/enable_voxel_nanite.py -AllowCommandletRendering -nosplash -unattended -nop4 -nosound
"""
import unreal

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
sms = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

# 1. Enable MATUSAGE_NANITE on voxel master materials
NANITE_MATS = [
    "/Game/Voxel/Materials/M_Voxel",
    "/Game/Voxel/Materials/M_VoxFade",
    "/Game/Voxel/Materials/M_VoxSway",
    "/Game/Voxel/Materials/M_VoxWater",
]

print("=== Enabling MATUSAGE_NANITE on master materials ===")
for mpath in NANITE_MATS:
    mat = eal.load_asset(mpath)
    if not mat:
        print(f"  MISSING MAT: {mpath}")
        continue
    was = bool(mat.get_editor_property("used_with_nanite"))
    if not was:
        mel.set_material_usage(mat, unreal.MaterialUsage.MATUSAGE_NANITE)
        mel.recompile_material(mat)
        eal.save_loaded_asset(mat, False)
        print(f"  UPDATED {mpath}: used_with_nanite False -> True")
    else:
        print(f"  OK      {mpath}: already used_with_nanite=True")

# 2. Enable crisp voxel Nanite (keep 100% tris, 100% fallback for Mac r.Nanite=0 + existing LODs preserved)
NANITE_MESH_NAMES = [
    # Tall trees (228M tris on L_ValleyV2, 54.5M tris on L_Highcliff)
    "SM_Tree2_A_Leaves", "SM_Tree2_B_Leaves", "SM_Tree2_C_Leaves", "SM_Tree2_D_Leaves",
    "SM_Tree2_A_Trunk",  "SM_Tree2_B_Trunk",  "SM_Tree2_C_Trunk",  "SM_Tree2_D_Trunk",
    # Bushes & rocks
    "SM_Bush_A", "SM_Bush_B", "SM_Bush_C",
    "SM_Rock_A", "SM_Rock_B", "SM_Rock_C", "SM_Rock_D", "SM_Rock_E",
    # High-poly ValleyV2 grass/flowers & wheat (1,000-4,400 tris each; Highcliff 12-tri SM_RD_Grass stays non-Nanite)
    "SM_TallGrass_A", "SM_TallGrass_B",
    "SM_GrassTuft_A", "SM_GrassTuft_B", "SM_GrassTuft_C",
    "SM_Flowers_A", "SM_Flowers_B", "SM_Flowers_C", "SM_Flowers_D",
    "SM_Wheat",
    # Large voxel buildings, ships & static props
    "SM_Castle", "SM_WatchTower", "SM_Farmstead_A", "SM_Farmstead_B", "SM_Farmstead_C",
    "SM_MineCliff", "SM_Granary", "SM_ArcheryHall", "SM_BarracksYard",
    "SM_CatapultTower", "SM_SiegeWorkshop", "SM_TownHall", "SM_Treasury",
    "SM_Port_Warehouse", "SM_Dock", "SM_Port_Boardwalk", "SM_FarmCottage_B",
    "SM_Port_Crane", "SM_PlazaBanner", "SM_MineCart", "SM_HayCart", "SM_Ruin_Pillar_C",
    "SM_ValleyBridge", "SM_Port_PierLong", "SM_TroopShip",
    "SM_Fence_Straight", "SM_Fence_Post_Lantern", "SM_LanternPost",
    "SM_Well", "SM_HayStack", "SM_CrateStack", "SM_Barrel", "SM_Port_Bollard",
    "SM_Ruin_Block", "SM_Ruin_Arch", "SM_Ruin_Pillar_A",
]

# Also include Redesign playable ground chunks & pine trunks (all use opaque M_RD_Block / M_RD_Ground)
ar = unreal.AssetRegistryHelpers.get_asset_registry()
extra_paths = []
for a in ar.get_assets_by_class(unreal.TopLevelAssetPath("/Script/Engine", "StaticMesh")):
    pkg = str(a.package_name)
    nm = str(a.asset_name)
    if (pkg.startswith("/Game/Redesign/Highcliff/SM_Highcliff_Ground_")
        or pkg.startswith("/Game/Redesign/V2Slice/SM_V2Slice_Ground_")
        or nm in ("SM_RD_Pine_A_Trunk", "SM_RD_Pine_B_Trunk")):
        extra_paths.append(pkg)

ALL_MESH_PATHS = ["/Game/Voxel/Meshes/" + name for name in NANITE_MESH_NAMES] + sorted(extra_paths)

print("\n=== Enabling crisp voxel Nanite on static meshes ===")
updated_meshes = 0
for path in ALL_MESH_PATHS:
    name = path.rsplit("/", 1)[-1]
    mesh = eal.load_asset(path)
    if not mesh:
        print(f"  MISSING MESH: {path}")
        continue
    # Verify all materials on this mesh support Nanite (not translucent)
    bad_mat = False
    for i in range(mesh.get_num_sections(0) + 20):
        mi = mesh.get_material(i)
        if not mi:
            break
        base = mi
        while isinstance(base, unreal.MaterialInstance):
            p = base.get_editor_property("parent")
            if not p:
                break
            base = p
        bm = base.get_editor_property("blend_mode")
        if bm not in (unreal.BlendMode.BLEND_OPAQUE, unreal.BlendMode.BLEND_MASKED):
            print(f"  SKIP {name}: incompatible blend mode {bm} on {mi.get_name()} (base {base.get_name()})")
            bad_mat = True
            break
        if not bool(base.get_editor_property("used_with_nanite")):
            mel.set_material_usage(base, unreal.MaterialUsage.MATUSAGE_NANITE)
            mel.recompile_material(base)
            eal.save_loaded_asset(base, False)
            print(f"    (also enabled MATUSAGE_NANITE on {base.get_path_name()})")
    if bad_mat:
        continue

    ns = sms.get_nanite_settings(mesh)
    if ns.enabled and mesh.has_valid_nanite_data() and ns.fallback_target == unreal.NaniteFallbackTarget.PERCENT_TRIANGLES and ns.fallback_percent_triangles >= 0.999:
        print(f"  OK      {name:24s} already Nanite 100% fallback (lods={mesh.get_num_lods()})")
        continue
    before_lods = [mesh.get_num_triangles(i) for i in range(mesh.get_num_lods())]
    ns.enabled = True
    ns.keep_percent_triangles = 1.0
    ns.trim_relative_error = 0.0
    ns.fallback_target = unreal.NaniteFallbackTarget.PERCENT_TRIANGLES
    ns.fallback_percent_triangles = 1.0
    ns.fallback_relative_error = 0.0
    sms.set_nanite_settings(mesh, ns, apply_changes=True)
    after_lods = [mesh.get_num_triangles(i) for i in range(mesh.get_num_lods())]
    valid = mesh.has_valid_nanite_data()
    ntris = mesh.get_num_nanite_triangles() if valid else 0
    if not valid:
        raise RuntimeError(f"Failed to build Nanite data for {name}!")
    eal.save_loaded_asset(mesh, False)
    updated_meshes += 1
    print(f"  NANITE  {name:24s} before={before_lods} after={after_lods} naniteTris={ntris}")

print(f"\nUpdated {updated_meshes} meshes to Nanite.")

# 3. Clean up Lumen Scene small-prop card churn, WPO disable distances & grass cull on L_ValleyV2 & L_Highcliff
NO_LUMEN_PROPS = {
    "SM_Wheat", "SM_Fence_Straight", "SM_Fence_Post_Lantern", "SM_LanternPost",
    "SM_Barrel", "SM_CrateStack", "SM_Port_Bollard", "SM_HayStack",
    "SM_Rock_C", "SM_Rock_E",
    "SM_RD_LanternPost", "SM_RD_Rails", "SM_RD_Signpost", "SM_RD_Barrel", "SM_RD_Fence_A",
    "SM_V2Slice_Decor_Col", "SM_Highcliff_Decor_Col",
    "SM_Valley2Water2", "SM_HighcliffWater2",
}

VALLEY2_CULL = {
    "SM_GrassTuft": (20400, 24000),  # 204-240 m (was 340-400 m; >2.2x Highcliff's 110 m, well past RTS edge)
    "SM_TallGrass": (22100, 26000),  # 221-260 m (was 374-440 m)
    "SM_Flowers":   (22100, 26000),  # 221-260 m (was 374-440 m)
}

for map_path in ["/Game/Maps/L_ValleyV2", "/Game/Maps/L_Highcliff"]:
    print(f"\n=== Updating level {map_path} ===")
    unreal.EditorLoadingAndSavingUtils.load_map(map_path)
    world = unreal.EditorLevelLibrary.get_editor_world()
    actors = unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor)
    lumen_off = 0
    wheat_shd_off = 0
    wpo_updated = 0
    cull_updated = 0
    for a in actors:
        for c in a.get_components_by_class(unreal.StaticMeshComponent):
            sm = c.static_mesh
            if not sm:
                continue
            mname = sm.get_name()
            # Disable Lumen card capture on small props & wheat
            if mname in NO_LUMEN_PROPS and c.affect_dynamic_indirect_lighting:
                c.set_editor_property("affect_dynamic_indirect_lighting", False)
                lumen_off += 1
            # Disable VSM shadow casting on swaying SM_Wheat stalks (prevents per-frame VSM page invalidation)
            if mname == "SM_Wheat" and c.cast_shadow:
                c.set_cast_shadow(False)
                wheat_shd_off += 1
            # Tighten WPO disable distance from 6000 -> 4500 cm on grass/flowers/wheat (sway <1 px beyond 45 m)
            if mname.startswith(("SM_GrassTuft", "SM_Flowers", "SM_Wheat", "SM_RD_Grass", "SM_RD_Bluebell", "SM_RD_WhiteFlower", "SM_RD_Poppy")):
                if c.world_position_offset_disable_distance == 0 or c.world_position_offset_disable_distance > 4500:
                    c.set_editor_property("world_position_offset_disable_distance", 4500)
                    wpo_updated += 1
            # ValleyV2 grass/flower cull distances (keep 100% map coverage, cut invisible >260 m sub-pixel instances)
            if map_path.endswith("L_ValleyV2") and isinstance(c, unreal.InstancedStaticMeshComponent):
                for pref, (cstart, cend) in VALLEY2_CULL.items():
                    if mname.startswith(pref):
                        c.set_cull_distances(cstart, cend)
                        cull_updated += 1
                        break
    les.save_current_level()
    print(f"  Saved {map_path}: lumen_off={lumen_off}, wheat_shd_off={wheat_shd_off}, wpo_45m={wpo_updated}, cull_updated={cull_updated}")

print("\nALL DONE!")
