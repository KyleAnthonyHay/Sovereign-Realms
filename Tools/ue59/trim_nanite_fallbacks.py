"""Windows-only VRAM optimization: trim dead 100%-triangle Nanite fallback vertex/index
buffers (and unused non-Nanite LODs) on NO-COLLISION Nanite scenery and foliage meshes.

On Windows (r.Nanite=1), the fallback mesh is only used for complex collision (and macOS
r.Nanite=0, which is deprecated). Background scenery rings/mountains and no-collision tree
crowns/foliage never use the fallback mesh for rendering or collision, yet keeping 100%
fallback triangles wasted ~500-700 MB of resident GPU Vertex/Index Buffer VRAM.

Colliding meshes (playable ground chunks, tree trunks, buildings, rocks, bridges, ships)
are strictly excluded and keep 100% fallback triangles for exact complex collision.

ONLY (a list of package prefixes, optional): trim only the targets that start so, e.g. after one map's scenery was
baked again (Lanternwick Vale's ring of crowns, 2026-12-10):
    python Tools/ue_py.py -c "ONLY=['/Game/UE59/Valley/']; exec(open(r'<abs>/Tools/ue59/trim_nanite_fallbacks.py').read())"
"""
import unreal

eal = unreal.EditorAssetLibrary
sms = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
ar = unreal.AssetRegistryHelpers.get_asset_registry()

# Strictly no-collision Nanite scenery & foliage assets ONLY:
SCENERY_PREFIXES = (
    "/Game/UE59/Valley/SM_ValleyRing",          # (Lanternwick Vale: the map refresh of 2026-12-10; SM_ValleyRingB too)
    "/Game/UE59/Valley/SM_ValleyFar",
    "/Game/UE59/Valley/SM_ValleyRange",
    "/Game/UE59/Valley2/SM_Valley2Ring",
    "/Game/UE59/Valley2/SM_Valley2Far",
    "/Game/UE59/Valley2/SM_Valley2Range",
    "/Game/UE59/Highcliff/SM_HighcliffRing",
    "/Game/UE59/Highcliff/SM_HighcliffFar",
    "/Game/UE59/Highcliff/SM_HighcliffPeaks",
)
FOLIAGE_NOCOL_NAMES = {
    "SM_Tree2_A_Leaves", "SM_Tree2_B_Leaves", "SM_Tree2_C_Leaves", "SM_Tree2_D_Leaves",
    "SM_Bush_A", "SM_Bush_B", "SM_Bush_C",
    "SM_TallGrass_A", "SM_TallGrass_B",
    "SM_GrassTuft_A", "SM_GrassTuft_B", "SM_GrassTuft_C",
    "SM_Flowers_A", "SM_Flowers_B", "SM_Flowers_C", "SM_Flowers_D",
    "SM_Wheat",
}

targets = []
for a in ar.get_assets_by_class(unreal.TopLevelAssetPath("/Script/Engine", "StaticMesh")):
    pkg = str(a.package_name)
    nm = str(a.asset_name)
    if pkg.startswith(SCENERY_PREFIXES) or (pkg.startswith("/Game/Voxel/Meshes/") and nm in FOLIAGE_NOCOL_NAMES):
        targets.append(pkg)

ONLY = globals().get("ONLY")
if ONLY:
    targets = [t for t in targets if t.startswith(tuple(ONLY))]
targets.sort()
print(f"=== Trimming dead fallback VBs on {len(targets)} no-collision Nanite meshes ===")

tot_before = 0
tot_after = 0
updated = 0
for pkg in targets:
    mesh = eal.load_asset(pkg)
    if not mesh:
        continue
    ns = sms.get_nanite_settings(mesh)
    if not ns.enabled or not mesh.has_valid_nanite_data():
        print(f"  SKIP (not Nanite): {pkg}")
        continue
    # Extra safety guard: never trim any mesh with CTF_USE_COMPLEX_AS_SIMPLE collision!
    bs = mesh.get_editor_property("body_setup")
    if bs and bs.get_editor_property("collision_trace_flag") == unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE:
        print(f"  SKIP (complex collision!): {pkg}")
        continue

    before_tris = sum(mesh.get_num_triangles(i) for i in range(mesh.get_num_lods()))
    nanite_before = mesh.get_num_nanite_triangles()
    tot_before += before_tris

    if sms.get_lod_count(mesh) > 1:
        sms.remove_lods(mesh)

    ns.keep_percent_triangles = 1.0
    ns.trim_relative_error = 0.0
    ns.fallback_target = unreal.NaniteFallbackTarget.PERCENT_TRIANGLES
    ns.fallback_percent_triangles = 0.02
    ns.fallback_relative_error = 0.0
    sms.set_nanite_settings(mesh, ns, apply_changes=True)

    after_tris = sum(mesh.get_num_triangles(i) for i in range(mesh.get_num_lods()))
    nanite_after = mesh.get_num_nanite_triangles()
    if not mesh.has_valid_nanite_data() or nanite_after != nanite_before:
        raise RuntimeError(f"Nanite triangle mismatch on {pkg}: {nanite_before} -> {nanite_after}")
    tot_after += after_tris
    eal.save_loaded_asset(mesh, False)
    updated += 1
    print(f"  TRIM {pkg.rsplit('/', 1)[-1]:28s} fallback {before_tris:7d} -> {after_tris:6d} tris (nanite={nanite_after})")

print(f"\nDONE: updated={updated}, total fallback tris {tot_before/1e6:.2f}M -> {tot_after/1e6:.2f}M (saved {(tot_before-tot_after)/1e6:.2f}M dead fallback tris!)")
