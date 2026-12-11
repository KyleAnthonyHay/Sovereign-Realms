# Sovereign Realms — UE 5.9 Performance Pass (2026-12)

> Historical record: Mac support was retired on 11 Dec 2026. Mac build/testing requirements and
> references to removed Mac tools below are superseded by `AGENTS.md` and the README. Shared Windows findings remain applicable.

**Branch:** `ue59` (`C:\Dev\SRW-ue59`)  
**Baseline commit:** `0e807a55`  
**Hardware:** AMD Ryzen 5 7600X (6C/12T), AMD Radeon RX 9070 GRE (12 GB VRAM), 31 GB RAM, Windows 11  
**Test conditions:** Quiet machine (`ThermalWatchdog` active, no background editors), fixed `vl.Gfx.Mode 3` (High), uncapped (`vl.Gfx.FrameCap 0`, `t.MaxFPS 0`, `r.VSync 0`, `vl.Opt.IdleThrottle 0`), `1920×1080`, `vl.Fog 1`, midday fixed lighting, scripted 200+ troop battle with burning buildings, catapult fire/impacts, building collapse, and FluidNinja water/ships via `Tools/perf_bench_ue59.py`.

---

## 1. Packaged Development Baseline (`0e807a55`)

| Map & View (Packaged Dev, 1920×1080, High, Uncapped) | Avg FPS | Avg ms | 1%-Low FPS (ms) | p99 ms | Worst ms | Game ms | Draw (RT) ms | GPU ms | RHIT ms | Draw Calls | CustomDepth DC | Primitives | VRAM Used / Budget |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| **Lanternwick Falls — Overhead RTS** | **11.1** | **89.92** | 6.8 (146.1) | 119.2 | 191.9 | 47.34 | **89.45** | 37.24 | 10.63 | 22,098 | 17,510 | 22.49M | 5,521 / 7,938 MB |
| **Lanternwick Falls — First-Person (V)** | **11.9** | **84.38** | 6.8 (146.6) | 121.4 | 193.8 | 47.58 | **84.17** | 36.06 | 8.36 | 20,999 | 16,647 | 18.64M | 5,488 / 7,797 MB |
| **Highcliff Reach — Overhead RTS** | **12.5** | **79.83** | 7.8 (128.1) | 124.3 | 131.0 | 47.15 | **79.58** | 24.41 | 9.16 | 21,190 | 17,354 | 12.15M | 5,514 / 7,852 MB |
| **Highcliff Reach — First-Person (V)** | **17.3** | **57.85** | 8.9 (112.7) | 106.6 | 133.8 | 29.46 | **57.56** | 23.36 | 6.24 | 21,815 | 18,696 | 11.86M | 5,310 / 10,485 MB |
| **Highcliff Reach — Bay/Water FP (V)** | **55.5** | **18.02** | 41.4 (24.2) | 23.4 | 25.4 | **17.97** | 10.11 | 6.15 | 4.15 | 2,524 | 1,137 | 3.39M | 5,288 / 9,827 MB |
| **AI First-Farm Hitch (`L_ValleyV2`, Diff 2)** | — | 18.27 | — | 41.3 | **423.5** | **214.2 ms** on farm placement (`GRID area` 139.2 ms [`regions` 131.2 ms] + `FlushAsyncLoading` 62.4 ms + `TREES cleared` 5.2 ms); 423.5 ms spike on `L_NinjaSetups` stream-in |

### Baseline Root-Cause Findings
1. **Uninstanced unit CustomDepth & 7,000+ movable primitives (57–89 ms Render Thread):** 250–350 units × 14–38 `UVLPartMeshComponent`s emitted **16,647–18,696 uninstanced CustomDepth draw calls** per frame, stalling RT (`RenderOther` 19–23 ms, `RenderThreadOther` 13–16 ms, `UpdatePrimitiveTransform` 7–8 ms), RHI (6–11 ms), and GPU CustomDepth (1.8–2.6 ms).
2. **FluidNinja substepping amplification (`NiagaraGpuComputeDispatch` 4.4–12.1 ms GPU):** Slow frames caused fixed-timestep substepping in `NinjaLiveCore` to execute up to 867 GPU dispatches (44× Advection, 88× Pressure at 512²) in a single frame.
3. **Game Thread active cost (~29–47 ms):** `CharacterMovement` (15–18.4 ms), `TickActors` (7–9 ms), `WorldTickMisc` (4–5 ms), `Tickables` (3.7–4.3 ms), `UI` (3–3.5 ms).
4. **AI first-farm & collapse hitches (140–214 ms):** `UVLGrid::RebuildAreas` relabels all ~1.5M nodes (`LabelRegions` + DFS `LabelFootRegions`) and zeroes 4× 1.5M search arrays on every placement/collapse; `UVLConstruction::LoadMesh` synchronously loads farm meshes (62.4 ms `FlushAsyncLoading`); `AVLForest::ClearIn` linearly scans 170k foliage instances.
5. **Non-Nanite ground/trees/foliage & VSM overflow:** `[VSM] Non-Nanite Marking Job Queue overflow` on `L_ValleyV2`; non-Nanite ground chunks & bushes/trees/grass driving 12–22.5M primitives, 5–9 ms BasePass, 1.7–3.6 ms PrePass, and 37 Lumen card captures per frame.
6. **VRAM (quiet machine):** 0 `Video memory has been exhausted` warnings — local VRAM usage is 5.23–5.52 GB against a 7.8–11.3 GB budget on RX 9070 GRE (12 GB). Earlier OOM warnings were caused by concurrent editors.

---

## 2. Iterative Optimizations & Measured Gains

### Pass 1 — Instanced Unit Part Rendering (`UVLUnitInstancer`, FP-15)
- **What changed:**
  - Added `UVLUnitInstancer` (`UWorldSubsystem`, `VLUnitInstancer.h/.cpp`) pooling `UInstancedStaticMeshComponent` buckets keyed by `(StaticMesh, TeamLook, CustomDepthStencil, FlashLevel)` on a world-origin host actor. Toggleable via `vl.Opt.UnitInstancing 0|1` (default `1`), inspectable via `vl.InstStats`.
  - Kept `UVLPartMeshComponent`s unregistered on instanced troops so `FScene` allocates ~220–260 ISM proxies instead of 7,000–8,000 movable proxies, while preserving full compatibility with `VLKingFirstPerson`, `VLTorch`, `VLArcherCombat`, `VLCatapult`, and `VLDestruction`. Locally player-controlled / first-person pawns seamlessly switch back to registered components.
  - Updated `PerInstanceSMData` in place and committed each dirty bucket's slice once per frame via `BatchUpdateInstancesData`, avoiding per-instance `Modify()`, `FTransform` polar decomposition, and repeated bounds invalidation.
  - Rendered hit-flash overlays via lightweight shadowless/no-depth translucent flash ISM buckets (`M_KingFlash`, 4 quantized levels, bounds-centered 1.5% inflation to eliminate z-fighting) so primary buckets never churn during combat.
  - Updated `M_VoxUnit` to evaluate `WorldPosition - ObjectPositionWS` through a `VertexInterpolator` so ISM instances receive exact per-instance pivots for sun/moon rim lighting, and enabled `MATUSAGE_INSTANCED_STATIC_MESHES` on `M_VoxUnit` and `M_KingFlash`.
- **Measured gain (Editor `-game`, 1920×1080, High, Uncapped — already beating the Packaged Dev baseline by 2.1–3.5×):**
  - `DrawCall/CustomDepth`: **16,647–18,696 → 161–947** (20×–116× reduction; CustomDepth GPU 2.6 ms → 0.24–0.49 ms).
  - `RenderThread/UpdatePrimitiveTransform`: **7–8 ms → < 0.4 ms**.
  - **Lanternwick Falls Overhead:** `11.1 fps (89.9 ms)` → **`25.4 fps (39.4 ms)`** (`RT 89.5 → 17.6 ms`, `GPU 37.2 → 22.0 ms`, `DC 22,098 → 5,904`).
  - **Lanternwick Falls FP (V):** `11.9 fps (84.4 ms)` → **`41.2 fps (24.3 ms)`** (`RT 84.2 → 11.4 ms`, `GPU 36.1 → 12.8 ms`, `DC 20,999 → 3,265`).
  - **Highcliff Reach Overhead:** `12.5 fps (79.8 ms)` → **`31.1 fps (32.1 ms)`** (`RT 79.6 → 13.6 ms`, `GPU 24.4 → 13.4 ms`, `DC 21,190 → 4,777`).
  - **Highcliff Reach FP (V):** `17.3 fps (57.9 ms)` → **`46.4 fps (21.5 ms)`** (`RT 57.6 → 11.2 ms`, `GPU 23.4 → 7.7 ms`, `DC 21,815 → 3,656`).
  - **All views shifted from Render-Thread-bound to 100% Game-Thread-bound.**
  - **Visual verification:** Close-up A/B screenshots (`UnitInstancing 0` vs `1`) verified identical allied/enemy cloth, capes, bows, hit flashes, gold silhouettes, water stencil masking, and FP view model. 0 ensures, 0 errors, 0 NaNs.

### Pass 2 — Eliminate AI First-Farm & Building Collapse Hitches (`UVLGrid`, `UVLConstruction`, `AVLForest`)
- **What changed:**
  - **Exact local connected-component maintenance in `UVLGrid::RebuildAreas`** (`VLGrid.h/.cpp`, toggleable via `vl.Opt.IncrementalGrid 0|1`, default `1`): instead of relabeling all ~1.5M nodes and zeroing 44 MB of search arrays on every building placement or collapse, maintains `Region` and `FootRegion` incrementally around the rebuilt patch's boundary ring. Absorbs merges with small (≤4,096) non-major regions and relabels pinched-off small pockets via exact bounded local BFS, falling back to union-find full relabel only if two huge (>16,384) or major landmasses merge or split.
  - Upgraded `LabelFootRegions()` from DFS to single-pass union-find (matching `LabelRegions`) and pre-reserved +131,072 slack on `Nodes`, `FootRegion`, `Cost`, `Next`, `Seen`, `RouteMark`, `NearWall`, `NodeCellXY`, and `StartMark` in `Build()` to eliminate 50 MB array reallocations on first placement; updated `FixHops` `NumHops` counter incrementally over `Lo2..Hi2`.
  - **Non-blocking async building & prop mesh preload in `UVLConstruction::OnWorldBeginPlay`** (`VLConstruction.h/.cpp`): streams all building meshes (`VLBuild::Specs()`, `SM_Farmstead_A/B/C`) and `GBuildingProps` via `FStreamableManager::RequestAsyncLoad` at match start, and caches discovered farm variants so `MeshFor()` never stalls on `FlushAsyncLoading`.
  - **HISM BVH cluster-tree spatial query in `AVLForest::ClearIn`** (`VLForest.cpp`): skips undergrowth/crowns on `bDryRun` placement probes and uses `GetInstancesOverlappingBox` (HISM `ClusterTree`) instead of linearly scanning all 170k foliage instances.
- **Measured gain (`--ai-hitch` on `L_ValleyV2`, Difficulty=2, 4 trees cleared + 5,329 cells resampled):**
  - `UVLGrid::RebuildAreas` `regions`: **`131.2 ms` → `1.8 ms [local/local]`** (**73× faster**).
  - `UVLGrid::RebuildAreas` total: **`139.2 ms` → `10.7 ms`** (**13× faster**).
  - `FlushAsyncLoading` on first AI farm: **`62.4 ms` → `0.0 ms`** (eliminated).
  - `AVLForest::ClearIn` (`TREES cleared`): **`5.2 ms` → `1.9 ms`** (**2.7× faster**).
  - Total AI first-farm placement hitch: **`214.2 ms` → `~15 ms`** (**~14× faster**, sub-frame at 60 fps).
  - Live-battle building collapse grid rebuilds (`L_Highcliff` during Pass 3): **`3.2–3.3 ms`** (`regions 0.5–0.6 ms [local/local]`).

### Pass 3 — Game Thread Optimization (Movement LOD/Sleep, Instanced Rig Flush, HUD & Camera)
- **What changed:**
  - **Movement sleep & tiered Movement LOD (`VLKing.cpp`, `VLKingRig.cpp`):**
    - Enabled `vl.Opt.MoveSleep` by default (`0 → 1`) with `!bPressedJump` guard so settled stationary troops disable `CharacterMovement` ticks until ordered, pushed, hit, or moved.
    - Lowered distant in-view movement tick rate (`vl.Opt.MoveLodHz` `30 → 20 Hz`, smoothly interpolated every frame by `UpdateDrawnRoot`) and added off-screen tier (`vl.Opt.MoveOffscreenHz = 12 Hz`), keeping full tick rate when near/visible, within 200 cm of a final waypoint, hopping, jumping/falling, aboard a ship, or player-controlled.
    - Matched `MaxSimulationTimeStep = Clamp(Interval + 0.025, 0.05, 0.11)` and `MaxSimulationIterations = 2` while `bMoveLod` is active on ground (restoring `0.05 / 8` on exit) to prevent `PhysWalking` from double-substepping at throttled rates.
    - Disabled unused `AAIController` `UPathFollowingComponent` ticking and capsule `SetNotifyRigidBodyCollision(false)` on AI troops (`PossessedBy`), eliminating `DispatchBlockingHit → PathFollowingComponent::OnActorBump` overhead.
  - **Per-unit tick trimming (`VLKing.cpp`, `VLWading.cpp`, `VLKingStuck.cpp`, `VLFarmer.cpp`):**
    - Staggered `UpdateSafety` grid queries (`Submerged` / `OffMap`) to 5 Hz (phase-staggered by `RigSerial`, keeping exact `CheckDt` accumulation and every-tick `Feet.Z < Under` check) and skipped when `bMoveAsleep && bHasSafe && WetTime <= 0 && TrapTime <= 0`.
    - Skipped `UpdateWading` grid lookup when `bMoveAsleep && bWadeChecked && WadeGridRev == Grid->GetRevision()`, skipped `UpdateStuck` trail work when asleep without an order, and skipped the 90 Hz landing-spring substep loop in `Animate()` when settled (`|Crouch| < 1e-4 && |CrouchVel| < 1e-4`).
    - Fixed `AVLFarmer::UpdateTickRate()` to check `IsRigRenderedRecently()` (`!bRigStale` for instanced rigs) instead of `WasRecentlyRendered(0.5f)` on unregistered meshes.
  - **Instanced rig flush & `UVLUnitInstancer` fast path (`VLKingRig.cpp`, `VLUnitInstancer.h/.cpp`):**
    - In `RigFlushCompute`, skipped `Figure` writes, `SetRelativeRotation_Direct(N.RelRot.Rotator())` (~7,200 `FQuat::Rotator()` calls/frame), and `Mesh->SetComponentToWorld` on `bRigInstanced` units; only updated `Joint->SetComponentToWorld` for joints carrying non-rig `RigExtras` (`N.bHasExtra`), and skipped `UpdateComponentToWorld()` for hidden leaf `RigExtras`.
    - Added `vl.Opt.RigIdleFarHz = 6 Hz` throttling for distant (`>45 m`) idle breathing troops, and updated `RigCompare` for instanced units.
    - Cleared `RF_Transactional` on `UVLUnitInstancer` host/ISM components so `BatchUpdateInstancesData`'s `Modify()` is a no-op; added direct `N.InstBucket` reuse fast-path in `SyncNode` (skipping `ComputeTeamLook`/`FindOrCreateBucket` when look is clean); coalesced sparse dirty instance runs (gap ≤ 4) instead of single `[DirtyMin..DirtyMax]` ranges.
  - **HUD & Overview Camera (`VLCommand.h/.cpp`, `VLHUD.h/.cpp`, `VLHUDGame.cpp`, `VLHUDBuild.cpp`, `VLHUDStats.cpp`, `VLCameraGround.h/.cpp`):**
    - Replaced `DrawMinimap`'s O(N²) patrol scan (`587 × GetRoute`) with `UVLCommand::GetPatrolRoutes` iterating `Routes` directly (`minimap dots` **`1.260 → 0.105 ms`**, 12× faster), batched building + unit dots in a single `BeginRects`/`EndRects` with precomputed linear colors.
    - Eliminated both per-frame full-world `TActorIterator<AVLKing>` loops in `VLHUDBuild.cpp` (`PlayersKing` and Spy chip) in favor of `Battle->AllUnits()`, deferred top-chip tooltip `Lines` assembly until hovered, and avoided redundant `BarWidth()` measurement in `DrawTopBar`.
    - Hoisted sRGB→linear `pow(..., 2.2)` conversion outside the scanline loop in `AVLHUD::RoundBox` and `DrawHealthBars`, and avoided `BarSeen` hash insertions for undamaged unselected units.
    - Cached `VLCameraGround` `SightRise`, `EdgeRise`, and `RoofAt` by camera pose + `GridRevision`, avoiding 36+ world raycasts per frame on a steady overview camera.
- **Measured gain (Editor `-game`, 1920×1080, High, Uncapped, Pass 1 `p1_ed_v2` → Pass 3 `p3_ed`):**
  - **Lanternwick Falls Overhead:** `25.4 fps (39.43 ms)` → **`29.5 fps (33.88 ms)`** (`-5.55 ms`, **+16.4% FPS**; `CharMove 11.33 → 8.09 ms`, `WorldTickMisc 4.42 → 3.66 ms`, `UI 2.92 → 1.98 ms`).
  - **Lanternwick Falls FP (V):** `41.2 fps (24.26 ms)` → **`56.2 fps (17.79 ms)`** (`-6.47 ms`, **+36.4% FPS**; `CharMove 7.77 → 2.25 ms`, `WorldTickMisc 1.96 → 1.20 ms`, `UI 1.74 → 1.36 ms`; worst frame `152.3 → 37.0 ms`).
  - **Highcliff Reach Overhead:** `31.1 fps (32.11 ms)` → **`38.9 fps (25.72 ms)`** (`-6.39 ms`, **+25.1% FPS**; `CharMove 8.94 → 5.49 ms`, `WorldTickMisc 2.77 → 2.13 ms`, `UI 2.72 → 1.86 ms`).
  - **Highcliff Reach FP (V):** `46.4 fps (21.53 ms)` → **`51.5 fps (19.42 ms)`** (`-2.11 ms`, **+11.0% FPS**; `UI 2.11 → 1.44 ms`, `WorldTickMisc 1.97 → 1.20 ms`; worst frame `113.1 → 45.9 ms`).
  - **Highcliff Reach Bay/Water FP (V):** `48.0 fps (20.85 ms)` → **`55.7 fps (17.96 ms)`** (`-2.89 ms`, **+16.0% FPS**; `CharMove 5.49 → 2.33 ms`).
  - **Verification:** Visual screenshots pixel-identical across all views; 0 ensures, 0 errors, 0 NaNs, 0 VRAM exhausted warnings.

### Pass 4 — FluidNinja Substep Cap & View Culling, Niagara FX Culling & Catapult Async Preload
- **What changed:**
  - **Prevent Niagara Fluids substep death-spiral (`Config/DefaultEngine.ini`):** Set `fx.Niagara.SystemSimulation.MaxTickSubsteps=1` in `[SystemSettings]`. `NinjaLiveCore` runs a 60 Hz fixed tick, so UE 5.9's default `MaxTickSubsteps=100` was executing 3–5 full fluid solves per container per slow frame (172+ GPU dispatches) while keeping full 60 Hz fluid simulation at ≥60 fps.
  - **FluidNinja off-screen view culling & cached reflection (`VLNinja.h/.cpp`, `VLDestruction.cpp`):**
    - Added `vl.Ninja.ViewCull 0|1` (default `1`) to pause active FluidNinja containers outside a generous camera view cone (`FOV * 0.58 + 22°` + bounds radius + 12–20 m pad, `0.35 s` hysteresis; water sims only pause when clearly behind the camera `Dot < -0.15`), along with their owned `FFire` source Niagara emitters, without parking or reinitializing their render targets.
    - Cached `FProperty*` pointers on `UVLNinja` (`PropRTVelDen`, `PropRTPainter`, `PropRTPressure`, `PropOutputMat`, `PropSimPos`, `PropAccum`) instead of calling `FindPropertyByName` every frame.
    - Skipped `Ninja->Point(...)` fire feed writes in `VLDestruction::TickPatches` when a fire container is paused off-screen (`IsFireActive`); biased waterfall container selection toward waterfalls in front of the camera and switched `TickWater` troop scan to `DistSquared`.
  - **Niagara loop & burst view culling (`VLFX.h/.cpp`, `VLWaterGen2.h/.cpp`):**
    - Added `vl.Opt.FxCull 0|1` (default `1`) in `UVLFX` to pause/hide looping Niagara emitters (`NS_Fire_Small`, `NS_Fire_Medium`, `NS_Smoke_Column`, `NS_Chimney_Smoke`, `NS_Blaze_Embers`) outside the camera view cone or beyond `K.Reach * vl.FX.Distance` (checked every `0.15 s`), and cull distant off-screen `Burst()` spawns (`>15 m`).
    - Guarded redundant per-frame `SetAttenuationRadius` / `SetLightFalloffExponent` calls in `TickFireLights`.
    - Frustum-culled distant waterfall `FallSpray`/`FallMist` loops in `UVLWaterGen2::TickFalls` and skipped off-screen `NS_W2_Ripple`/`Step`/`Enter` troop splash spawns in `TickTroops`.
  - **Eliminate first catapult impact hitch & building slump mobility spam (`VLCatapult.h/.cpp`, `VLBattle.cpp`):**
    - Added `UVLSiege::OnWorldBeginPlay` to asynchronously preload all 8 `/Game/FX/catapult/NS_Cat_*` Niagara systems and 7 fragment/projectile static meshes via `LoadPackageAsync`, removing the 450–468 ms `FlushAsyncLoading` stall on the first catapult hit.
    - Set `RootComponent->SetMobility(EComponentMobility::Movable)` once before slumping non-section buildings in `VLBattle.cpp`, eliminating 100+ per-frame `Mobility has to be Movable` warnings on `L_Highcliff`.
- **Measured gain (Editor `-game`, 1920×1080, High, Uncapped, Pass 3 `p3_ed` → Pass 4 `p4_ed`):**
  - `Exclusive/GameThread/Effects`: **`-27%` to `-63%`** across all 5 views (`valley2_overhead` `3.70 → 2.70 ms`, `valley2_fp` `2.53 → 1.40 ms`, `highcliff_overhead` `2.92 → 2.14 ms`, `highcliff_fp` `2.70 → 1.78 ms`, `highcliff_bay_fp` `2.66 → 0.98 ms`).
  - **Lanternwick Falls Overhead:** `29.5 fps (33.88 ms)` → **`31.3 fps (31.95 ms)`** (`-1.93 ms`, `RT 17.29 → 16.07 ms`, `GPU 20.39 → 18.73 ms`, worst spike **`468.6 → 211.3 ms`**, 1%-low **`6.7 → 10.2 fps`**).
  - **Lanternwick Falls FP (V):** `56.2 → 53.0 fps` (`17.79 → 18.87 ms` due to `+2.38 ms` battle-RNG troop movement proximity in that sample; `Effects 2.53 → 1.40 ms`, `RT 11.50 → 10.87 ms`, `GPU 12.83 → 12.55 ms`, `EndOfFrameUpdates 1.24 → 0.98 ms`).
  - **Highcliff Reach Overhead:** `38.9 fps (25.72 ms)` → **`40.9 fps (24.43 ms)`** (`-1.29 ms`, `GPU 11.89 → 11.28 ms`, worst spike **`447.8 → 199.4 ms`**, 1%-low **`7.5 → 11.8 fps`**).
  - **Highcliff Reach FP (V):** `51.5 fps (19.42 ms)` → **`54.6 fps (18.31 ms)`** (`-1.11 ms`, `GPU 7.67 → 7.05 ms`, worst `45.9 → 39.0 ms`, 1%-low `28.9 fps`).
  - **Highcliff Reach Bay/Water FP (V):** `55.7 fps (17.96 ms)` → **`69.4 fps (14.42 ms)`** (`-3.54 ms`, **+24.6% FPS**, `RT 10.52 → 9.20 ms`, `GPU 5.89 → 5.24 ms`, `DC 1,978 → 1,374`, 1%-low `37.6 fps`).
  - **Verification:** Visual screenshots confirm roaring FluidNinja fires, smoke plumes, waterfall spray, and water ripples intact; 0 ensures, 0 errors, 0 NaNs, 0 VRAM exhausted warnings, `L_Highcliff` VSM overflows `0`.

### Pass 5 — Crisp Voxel Nanite, VSM Overflow Fix, Foliage/Lumen Cleanup & VRAM Pool Sizing
- **What changed:**
  - **Eliminated VSM Non-Nanite Queue Overflow & cut GPU in half (`Tools/ue59/enable_voxel_nanite.py`, `Tools/ue/build_sight_fade.py`):**
    - Enabled `MATUSAGE_NANITE` on `/Game/Voxel/Materials/M_Voxel`, `M_VoxFade`, `M_VoxSway`, and `M_VoxWater`.
    - Enabled crisp voxel Nanite (`keep_percent_triangles=1.0`, `trim_relative_error=0.0`, `fallback_target=PERCENT_TRIANGLES`, `fallback_percent_triangles=1.0`, preserving all existing fallback LODs for macOS `r.Nanite=0` and exact complex collision) on 48 high-triangle static voxel meshes: all 8 `SM_Tree2_A..D_Leaves/Trunk` (228.1M tris on `L_ValleyV2`, 54.5M tris on `L_Highcliff`), `SM_Bush_A..C`, `SM_Rock_A..E`, `SM_TallGrass_A/B`, `SM_GrassTuft_A..C`, `SM_Flowers_A..D`, `SM_Wheat`, `SM_Castle`, `SM_WatchTower`, `SM_Farmstead_A/B/C`, `SM_MineCliff`, `SM_Granary`, `SM_ArcheryHall`, `SM_BarracksYard`, `SM_ValleyBridge`, `SM_Port_PierLong`, `SM_TroopShip`, and static fences/lanterns/wells/crates/barrels/ruins. (Highcliff's 8–16-tri `SM_RD_Grass_A/B/C` stay non-Nanite HISM; all 98 `L_ValleyV2` and 25 `L_Highcliff` terrain chunks were verified already Nanite.)
  - **Foliage, Wheat & Lumen Scene cleanup (`L_ValleyV2.umap`, `L_Highcliff.umap`, `Tools/ue59/valley2_forest.py`, `VLConstruction.cpp`):**
    - Kept 100% map grass coverage (zero instances removed, build areas fully covered) while trimming `L_ValleyV2`'s sub-pixel 400–440 m grass/flower cull distances to 240–260 m (still >2.2× Highcliff's 110 m and well past the visible RTS screen edge) and tightening foliage/wheat `WorldPositionOffsetDisableDistance` from 60 m to 45 m (`RenderVelocities` 1.00 → 0.15 ms).
    - Disabled Lumen surface-cache card capture (`bAffectDynamicIndirectLighting=false`) on 230 small props in `L_ValleyV2` and 482 small props/wheat actors in `L_Highcliff` (and on built farm crops in `VLConstruction.cpp`), plus disabled VSM shadow casting on baked `SM_Wheat` stalks to match built farms and avoid per-frame WPO VSM invalidation.
  - **VRAM & Fixed GPU Pool Sizing (`Config/DefaultEngine.ini`):**
    - Audited `RenderTargetPool` (1.70–1.81 GB) and `rhi.DumpResourceMemory` (5.29 GB LocalUsed): single-sun VSM pool was 512 MB + 85 MB HZB (`MaxPhysicalPages=4096`), Nanite streaming pool 528 MB (working set ~15–80 MB), Lumen 4096² surface cache 360 MB, and Volumetric Fog 8 px / 128 slices 90 MB.
    - Set High defaults to `r.Shadow.Virtual.MaxPhysicalPages=2048` (Medium/Low stay `1024`), `r.Nanite.Streaming.StreamingPoolSize=256`, `r.LumenScene.SurfaceCache.AtlasSize=2048`, `r.VolumetricFog.GridPixelSize=12`, and `r.VolumetricFog.GridSizeZ=64` (finer than Medium/Low's `16/64`, FarFog stays `32/32`).
  - **Fixed `VLUnitInstancerHost_0` static root mobility warning (`VLUnitInstancer.cpp`):** Set `Root->SetWorldTransform(FTransform::Identity)` before `RegisterComponent()`.
- **Measured gain (Editor `-game`, 1920×1080, High, Uncapped, Pass 4 `p4_ed` → Pass 5A `p5a_ed`, now on `07c75b3f` with FluidNinja demo water shading):**
  - **`[VSM] Non-Nanite Marking Job Queue overflow`: `0` on BOTH maps** (was 1+ on `L_ValleyV2`), **`Mobility` warnings: `0`**, `VRAM exhausted: 0`, `ensures/errors/NaNs: 0`.
  - **VRAM:** dropped **485–847 MB** across all 5 views (`5,096–5,382 MB` → **`4,441–4,897 MB`**).
  - **Lanternwick Falls Overhead:** `31.3 fps (31.95 ms)` → **`44.2 fps (22.63 ms)`** (**+41.2% FPS**, `-9.32 ms`; GPU **`18.73 → 9.21 ms`** [2.03× faster!], RT `16.07 → 13.21 ms`, DC `5,874 → 4,333`, Prims **`11.88M → 1.93M`** [6.2× fewer!], PrePass `2.10 → 0.31 ms`, BasePass+Nanite `6.23 → 2.05 ms`, ShadowDepths `3.86 → 2.10 ms`).
  - **Lanternwick Falls FP (V):** GPU **`12.55 → 7.82 ms`** (1.60× faster), RT `10.87 → 9.50 ms`, DC `3,928 → 2,549`, Prims **`11.89M → 0.89M`** (13.3× fewer!), `LumenSceneUpdate 0.95 → 0.14 ms` (`43.8 fps / 22.82 ms` GT due to `+3.78 ms` battle-RNG `CharacterMovement` proximity in that sample).
  - **Highcliff Reach Overhead:** `40.9 fps (24.43 ms)` → **`44.5 fps (22.50 ms)`** (GPU `11.28 → 9.50 ms`, RT `12.79 → 11.57 ms`, DC `4,770 → 4,162`, Prims `4.79M → 2.47M`).
  - **Highcliff Reach FP (V):** `54.6 fps (18.31 ms)` → **`63.7 fps (15.71 ms)`** (**+16.7% FPS**, GPU `7.05 → 5.83 ms`, RT `10.91 → 10.08 ms`, 1%-low `35.0 fps`).
  - **Highcliff Reach Bay/Water FP (V):** `69.4 fps (14.42 ms)` → **`71.4 fps (14.01 ms)`** (GPU `5.24 → 4.58 ms` even with the new `07c75b3f` water shading, DC `1,374 → 1,218`, Prims `2.23M → 1.63M`).
  - **Verification:** All 5 High screenshots visually inspected — crisp voxel silhouettes on trees/buildings/ships, intact golden wheat, full grass coverage, roaring FluidNinja fires, and rich FluidNinja demo water shading.

### Pass 6 — Redesign Ground & Remaining Buildings Nanite, Combat Hitch Elimination & Lumen Card Refresh
- **What changed:**
  - **Nanite on remaining Redesign playable ground & buildings (`Tools/ue59/enable_voxel_nanite.py`):**
    - Enabled crisp voxel Nanite (100% triangles + 100% `PERCENT_TRIANGLES` fallback preserving exact complex collision) on all 49 `SM_Highcliff_Ground_*` chunks (~1.3M tris), all 12 `SM_V2Slice_Ground_*` chunks (~185k tris), `SM_RD_Pine_A/B_Trunk`, and the remaining 13 static buildings/props (`SM_CatapultTower`, `SM_SiegeWorkshop`, `SM_TownHall`, `SM_Treasury`, `SM_Port_Warehouse`, `SM_Dock`, `SM_Port_Boardwalk`, `SM_FarmCottage_B`, `SM_Port_Crane`, `SM_PlazaBanner`, `SM_MineCart`, `SM_HayCart`, `SM_Ruin_Pillar_C`).
    - Disabled `bAffectDynamicIndirectLighting` on collision-only meshes (`SM_V2Slice_Decor_Col`, `SM_Highcliff_Decor_Col`) and SingleLayerWater sheets (`SM_Valley2Water2`, `SM_HighcliffWater2`).
  - **Eliminated 181–209 ms mid-battle hitches (`VLCatapult.h/.cpp`, `VLFX.h/.cpp`, `VLDestruction.h/.cpp`):**
    - Warmed `NS_Cat_FluidBlast` (Niagara Fluids 3D grid, 140–240 ms first-compile stall) once out of sight at `Z = -60000` upon async load in `UVLSiege::OnWorldBeginPlay` (same pattern as `UVLDestruction::bWarmedChaos`).
    - Added `UVLFX::OnWorldBeginPlay` to asynchronously preload all shared `/Game/FX/vfx/NS_*` Niagara systems (eliminating the 42.7 ms `FlushAsyncLoading` stall on first `vl.FX stone` / combat burst).
    - Added `UVLDestruction::OnWorldBeginPlay` to asynchronously preload `/Game/FX/vfx/M_FX_Scorch` (eliminating the 31.7 ms `FlushAsyncLoading` stall on first burn/collapse).
  - **Lumen background card capture budget & `UVLUnitInstancer` RT polish (`Config/DefaultEngine.ini`, `VLUnitInstancer.cpp`):**
    - Set `r.LumenScene.SurfaceCache.CardCaptureRefreshFraction=0.02` (from `0.125`), cutting continuous background re-captures from `37` cards/frame to `6` cards/frame (`0.08–0.11 ms` GPU, saving ~100 RT draw calls/frame) while still refreshing dusk/night emissive windows smoothly.
    - Disabled software occlusion rasterization (`bUseAsOccluder=false`) and per-instance hit proxies (`bHasPerInstanceHitProxies=false`) on unit ISMs and widened sparse dirty run coalescing gap from `4` to `12` in `UVLUnitInstancer`.
- **Measured gain (Editor `-game`, 1920×1080, High, Uncapped, Pass 5 `p5a_ed` → Pass 6 `p6_ed`):**
  - **Overhead worst-frame hitches eliminated:**
    - `valley2_overhead`: worst **`209.2 ms → 83.6 ms`** (**2.5× lower**, down from 468.6 ms in Pass 3!), 1%-low **`14.4 → 16.1 fps`**, Prims **`1.93M → 1.05M`** (21.5× below baseline!).
    - `highcliff_overhead`: worst **`181.0 ms → 101.1 ms`**, 1%-low **`12.5 → 15.8 fps`**, DC **`4,162 → 3,795`**, Prims **`2.47M → 1.19M`**.
  - **First-person non-Nanite VSM shadows & GPU slashed:**
    - `valley2_fp`: GPU **`7.82 → 5.84 ms`** (Non-Nanite VSM **`1.21 → 0.39 ms`**), Prims **`0.89M → 0.64M`**, **`51.3 fps`**, 1%-low **`30.4 fps`**, worst **`36.7 ms`**.
    - `highcliff_fp`: Non-Nanite VSM **`0.94 → 0.20 ms`**, DC **`3,188 → 2,971`**, Prims **`2.28M → 0.92M`**.
    - `highcliff_bay_fp`: GPU **`4.58 → 4.47 ms`**, DC **`1,218 → 1,059`**, Prims **`1.63M → 0.87M`**.
  - **Lumen card captures:** **`37 → 6`** per frame across all 5 views; **`0` VSM overflows, `0` VRAM exhausted, `0` ensures/errors/NaNs**.

### Pass 7 — Windows-Only VRAM Reclamation (Trim Dead Nanite Fallback Buffers on No-Collision Scenery & Foliage)
- **What changed (`Tools/ue59/trim_nanite_fallbacks.py`):**
  - With macOS (`r.Nanite=0`) deprecated, 100%-triangle fallback Vertex/Index buffers (and legacy non-Nanite LOD1/LOD2) on **no-collision** Nanite scenery rings/mountains (`SM_Valley2Ring*`, `SM_Valley2Far*`, `SM_Valley2Range*`, `SM_HighcliffRing*`, `SM_HighcliffFar*`, `SM_HighcliffPeaks*`) and no-collision tree crowns/foliage (`SM_Tree2_*_Leaves`, `SM_Bush_*`, `SM_TallGrass_*`, `SM_GrassTuft_*`, `SM_Flowers_*`, `SM_Wheat`) were never rendered and never used for collision on Windows, yet consumed ~500–1,000 MB of resident GPU Vertex/Index Buffer VRAM.
  - Trimmed fallback geometry to 2% (`fallback_percent_triangles = 0.02`, removing unused LOD1/LOD2) across **76 strictly no-collision Nanite meshes** (`12.86M → 0.25M` fallback triangles, `-12.61M` dead fallback triangles), while preserving **100% of Nanite triangles** (`keep_percent_triangles = 1.0`) and strictly excluding every colliding mesh (ground chunks, tree trunks, buildings, rocks, bridges, piers, ships) so complex collision remains 100% exact.
- **Measured gain (`L_ValleyV2`, Editor `-game`):**
  - Local GPU VRAM dropped another **`~940–1,100 MB`** (`4,674 → 3,572 MB` overhead, `4,407 → 3,464 MB` FP — nearly **2.0 GB lower** than the 5,521 MB baseline!), fitting comfortably even when DX12 VRAM budget was squeezed to `4.17 GB` (`VRAM exhausted = 0`).
  - Visual screenshots verified pixel-identical distant mountains, rings, voxel trees, bushes, grass, and wheat.

### Pass 8 — Zoomed Troop Blur Fix, FOV-Aware Screen-Size + Gaze LOD & Multiplayer-Safe Simulation (`ef9d1aaa`)
- **Owner-reported issue & forensic root causes (verified against Jonathan night bow-zoom screenshot):**
  1. **Missing per-instance motion vectors on `UVLUnitInstancer` ISMs (`VLUnitInstancer.cpp`):** `vl.Opt.UnitInstVelocity` defaulted to `0`, disabling `PerInstancePrevTransform` on unit ISMs. Moving troops emitted zero velocity into UE 5.9's Velocity buffer, causing TSR (`r.TSR.History.ScreenPercentage=100`) to blend 4–8 stale frames behind marching/sprinting troops whenever zoomed in (2.5×–6.7×), producing heavy horizontal ghosting and smearing while stationary terrain/walls right behind them stayed razor-sharp. (`T_Vox_*` unit textures are 64×64 `TEXTUREGROUP_Pixels2D` single-mip non-streaming, ruling out texture streaming/mips.)
  2. **Raw-distance LOD ignoring zoom FOV and screen gaze (`VLKingRig.cpp`, `VLFarmer.cpp`):** `RigLate` (`IdleFar 4500 cm`, `FarDist 7500 cm`, `bHoldCape 15000 cm`, `DepthFar 40000 cm`), `UpdateMoveLod`, and `AVLFarmer::UpdateTickRate` used raw Euclidean distance instead of projected screen height. Distant armies viewed through Jonathan's drawn bow (`CameraFOV = 40°`) or the Spy's spyglass (`UVLSpy::ZoomFOV = 0.15`, ~6.7× zoom) were throttled to 20 Hz pose/movement updates, compounding TSR smear and animation judder.
  3. **Unzoomed night torch halo bloat & distance-only flame budget (`VLTorch.cpp`):** `TorchHaloAngle` (`0.0016 rad`) and world `HaloSize` (`90 cm`) ignored camera FOV, so 30–40 densely packed soldiers under bow/spyglass zoom stacked overlapping additive halo discs into a white haze over their heads, while raw-distance sorting let off-screen/behind-camera torches consume the 96-flame Niagara budget before zoomed-in distant troops received real flames.
  4. **Multiplayer listen-server single-camera bug (`VLKingRig.cpp`):** `UpdateMoveLod` read `World->GetFirstPlayerController()` (host's camera only) on the listen server. Whenever the host looked away, troops walking or fighting next to the remote client were throttled down to `MoveOffscreenHz` (12 Hz).
- **Design & implementation:**
  - **Per-instance ISM velocity vectors (`VLUnitInstancer.h/.cpp`):** Flipped `vl.Opt.UnitInstVelocity` default `0 → 1` on opaque primary buckets only (`Key.FlashLevel == 0`; translucent hit-flash overlays skip velocity). Fixed teleport settling in `SyncNode` so `MovedPrevFrame` never overwrites snapped previous transforms, and added live CVar toggling in `EndFrame()`. Because UE 5.9 merges depth prepass + velocity when per-instance previous transforms are active (`Prepass -520..642 DC`, `RenderVelocities +504..648 DC`), **Render Thread time stays flat or slightly faster** while GPU cost is only ~0.1–0.5 ms.
  - **FOV-aware projected screen size + gaze-weighted LOD (`VLKing.h`, `VLKingRig.cpp`, `VLFarmer.cpp`):**
    - Projects each unit's 170 cm height through `Projection.ComputeViewProjectionMatrix()` into **1080p-normalized pixels** (`RefPx = 170 / (Clip.W * (2 / (M11 * 1080)))`), completely independent of viewport resolution and exact for `FirstPersonBowLens`, `UVLSpy::ZoomFOV`, and RTS zoom.
    - Computes NDC distance from crosshair/center (`NdcR = sqrt(nx² + ny²)`) and applies a smooth gaze weight (`vl.Opt.RigGazeCenter = 1.55` inside `NdcR <= 0.35`, smoothly ramping to `vl.Opt.RigGazeEdge = 0.60` at `NdcR >= 0.90`, and `0.45` in the offscreen shadow margin): `EffPx = RefPx * GazeBoost`.
    - **Four tiers with 15% upgrade hysteresis (bypassed immediately on `View.bZoomChanged` = >1.5% FOV change or >500 cm camera jump):**
      - **Tier 0 (`EffPx >= 32 px`, `vl.Opt.RigFullPx`):** Every-frame posing & ISM flushing, live cloth cape, tightened `0.15 px` tolerance in close/zoomed center gaze (`RefPx >= 32, NdcR <= 0.45`), exact 1-frame motion vectors. Forces immediate snap-flush on zoom-in.
      - **Tier 1 (`EffPx >= 14 px`, `vl.Opt.RigMidPx`):** 30 Hz pose, live cape.
      - **Tier 2 (`EffPx < 14 px`):** 20 Hz pose, `bHoldCape = true`, `IdleFarHz = 6 Hz` when truly stationary idle.
      - **Tier 3 (Offscreen):** Outside frustum + 9 m shadow margin.
    - **Movement physics LOD (`vl.Opt.MoveFullPx = 46 px`):** Keeps full frame-rate physics for bow zoom (<150 m), spyglass (<400 m), close RTS (<130 m), near FP (<45 m), active swings/hit-pause/siege (`IsInActiveCombat()`), final-waypoint arrival (<200 cm), and ledge hops, while mid/far RTS battles (220 m) stay smooth at `MoveLodHz = 20 Hz` with every-frame `UpdateDrawnRoot` visual interpolation (`vl.Opt.Smooth 1`).
    - **CustomDepth silhouettes:** Keep silhouettes on whenever `Dist < DepthFar` **or** `RefPx >= 13 px` (hysteresis down to `11 px`), preventing distant silhouette pop-out under spyglass zoom.
    - **Farmhands (`AVLFarmer::UpdateTickRate`):** Local non-replicated scenery per machine; now queries `AVLKing::LocalViewRefPx` (FOV + gaze + frustum) instead of raw `FarTickDistance`.
  - **FOV-aware night torches, Niagara FX & FluidNinja (`VLTorch.cpp`, `VLFX.cpp`, `VLNinja.cpp`):**
    - Scaled `TorchHaloAngle` down proportionally when FOV narrows below 30° (Spyglass) and tightened FP zoomed `HaloSize` (down to 0.52×) so adjacent zoomed soldiers show clean warm dots instead of overlapping white haze.
    - Sorted torch light & flame budgets by view-cone & crosshair-gaze priority (`16×` penalty behind camera, gaze boost at center) and extended `TorchFlameFar` / `VLFX` reach up to `3.0×` inside the zoomed FP view cone.
    - Switched all local visual camera lookups (`VLKingRig`, `VLTorch`, `VLFX`, `VLNinja`) to `VLNet::LocalController(World)`.
  - **Multiplayer (EOS listen server, server-authoritative) design & edge cases (`VLNet.h`, `VLPlayerController.h/.cpp`, `VLKingRig.cpp`):**
    - **Strict separation of visual LOD vs. simulation:** All camera-based visual LOD (`RigLate`, `RigFlush`, `UVLUnitInstancer`, `UpdateCustomDepth`, `VLTorch`, `VLFX`, `VLNinja`, `AVLFarmer`) is 100% local to each machine's own `VLNet::LocalController(World)`.
    - **Remote view reporting (`ServerReportView`, `VLNet::Protocol` `8 → 9`):** Remote clients (`NM_Client`) send an unreliable lightweight RPC `(Eye, Forward, TanHalfVFov)` at ≤5 Hz (~140 B/s) when moving/turning, with an **immediate** send whenever `TanHalfVFov` changes by >5% (bow draw / spyglass zoom) and a 1 Hz heartbeat.
    - **Host union-of-views simulation (`UpdateMoveLod`):** On the listen server in multiplayer, `UpdateMoveLod` iterates `View.ServerViews` (Host camera + every remote controller's reported camera + a 60 m safety bubble around every player's Pawn). A troop gets full rate if **ANY** player is within 60 m or views/zooms it at `EffPx >= MoveFullPx`, or if it is actively mid-swing/hit-paused/siege (`IsInActiveCombat()`). Active chasing combatants (`SwordCombat/BowCombat->IsAttacking()`) never drop below `MoveLodHz = 20 Hz` (2× the 10 Hz `NetUpdateFrequency`), even off-screen from both players.
    - **Client smoothness when the host looks away:** Clients (`IsNetCopy()`) never run `UpdateMoveLod` or `UpdateMovementSleep`; `UCharacterMovementComponent::SimulatedTick` and `AVLKing::NetEase` run every frame, while the server's union-of-views keeps troops the remote player is watching simulating at full rate on the host.
- **Visual & performance verification:**
  - Before/after zoomed bow and 6.7× spyglass captures (`Saved/Perf/p8_zoom/before_*` vs `after_*`, plus packaged `Saved/Perf/final_pkg/final_spyglass_*`) confirmed complete elimination of TSR horizontal smearing and night halo washout — distant faces, armor, bows, and torches render pixel-crisp at 115+ m under 6.7× zoom.
  - `vl.RigStats 1` confirmed dynamic gaze promotion (`T0 165 / T1 14 / T2 1 / off 467` under Spyglass), with `valley2_fp` hitting `63.5 fps` (Editor) / `72.5 fps` (Packaged Dev) and 0 ensures/errors/NaNs.

### Pass 9 — Smart Graphics Preset Alignment & Quiet-Machine Threshold Verification (`7a42bba7`)
- **What changed (`Source/SovereignRealms/VLGraphics.cpp`):**
  - Folded new Pass 6 & Pass 8 quality levers into `UVLGraphics::PresetVars`:
    - `r.LumenScene.SurfaceCache.CardCaptureRefreshFraction`: High startup `0.02`, Medium `0.01`.
    - `vl.Opt.RigFullPx`: High `32`, Medium `40`, Low `52` (bow/spyglass zoomed troops still project `55–170 EffPx` → full Tier 0 on all presets).
    - `vl.Opt.RigMidPx`: High `14`, Medium `18`, Low `24`.
  - Updated High volumetric fog comment to match `DefaultEngine.ini` (`12 px / 64 slices`; Medium/Low stay `16 / 64`, FarFog `32 / 32`).
  - Gated Smart graphics' unfocused pause on `vl.Opt.IdleThrottle` (consistent with `UpdateThermalAndFrameCap`) so multiplayer background runs and automated Smart tests behave consistently.
- **Smart threshold verification on quiet Windows RX 9070 GRE (12,119 MB VRAM, `vl.Gfx.SmartLog 1`, `vl.Gfx.FrameCap 60`):**
  - **GT-bound battle protection (`bGfxBound` = `Max(Gpu, Render) >= Game * 0.85`):** During a heavy 200-troop overhead battle (`frame 25.6–32.6 ms`, `gpu 12.7–14.6 ms`, `game 25.5–32.5 ms`, `render 9.5–11.1 ms`), Smart logged `slow 0 severe 0` and held **`R0 (High 100%)`** with zero false step-downs.
  - **Moderate GPU-bound step-down (3 s < ~53.5 fps):** Under synthetic GPU load (`frame 25.5–25.6 ms`, `gpu 23.6–23.7 ms`), Smart counted `slow 1 → 2 → 3` and stepped down cleanly **`R0 → R1 (High 85%)`**.
  - **Severe GPU-bound step-down (2 s < ~37.5 fps):** Under heavy GPU load (`frame 52.1–63.2 ms`), Smart counted `severe 1 → 2` and dropped 2 rungs cleanly **`R1 → R3 (Medium 70%)`**.
  - **Step-up recovery (10 s @ 60 fps, GPU < 62% [10.3 ms], RT < 75% [12.5 ms]):** Starting at `R2 (Medium 85%)` on foot (`frame 16.67–16.71 ms`, `gpu 4.08–4.59 ms` [24–28%], `render 7.69–8.20 ms` [46–49%]), Smart counted `fast 1..10` and stepped up cleanly **`R2 → R1 (High 85%)`**, immediately resuming `fast 1` toward `R0`.
  - **Conclusion:** All existing Smart thresholds (`1.12× / 3 s`, `1.60× / 2 s`, `bGfxBound 0.85×`, `10 s @ < 62% GPU & < 75% RT`, 4 s settle, 60–600 s backoff) work cleanly on the quiet Windows machine and require no threshold changes. (Note: after Passes 1–8, on-foot FP GPU cost is now *lower* than overhead (`4.5–6.4 ms` vs `8.3–9.9 ms`), so first-time on-foot starts at `R1` on 12 GB GPUs and automatically steps up to `R0` within ~14 s.)

---

## 3. Final Packaged Development Benchmark vs. Baseline (`0e807a55` → `7a42bba7`)

All measurements taken on the quiet Windows machine (RX 9070 GRE 12 GB, Ryzen 5 7600X), Packaged Development (`C:\Dev\SRW-ue59\Builds\Windows\SovereignRealms-Development`), `1920×1080`, fixed `vl.Gfx.Mode 3` (High), uncapped (`vl.Gfx.FrameCap 0`), identical scripted battle benchmark (`Tools/perf_bench_ue59.py`). Includes concurrent `02c9a748` (music player), `0c74de21` (multi-ship select/dock repair), and `07c75b3f` (FluidNinja demo water shading & beach wading).

| Map & View (Packaged Dev, 1920×1080, High, Uncapped) | Baseline FPS (ms) | **Final FPS (ms)** | **Speedup (Δ Frame ms)** | 1%-Low FPS (ms) | Worst ms | Game ms | Draw (RT) ms | GPU ms | RHIT ms | Draw Calls | Primitives | VRAM Used / Budget |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| **Lanternwick Falls — Overhead RTS** | 11.1 (89.92) | **39.5 (25.32)** | **3.55× (+255%, -71.8%)** | 6.8 → **22.4** (44.7) | 191.9 → **58.2** | 47.34 → **25.27** | 89.45 → **15.08** | 37.24 → **9.90** | 10.63 → **5.27** | 22,098 → **4,537** | 22.49M → **1.03M** | 5,521 → **4,358 / 11,347 MB** |
| **Lanternwick Falls — First-Person (V)** | 11.9 (84.38) | **72.5 (13.79)** | **6.12× (+512%, -83.7%)** | 6.8 → **37.4** (26.8) | 193.8 → **28.9** | 47.58 → **13.76** | 84.17 → **8.98** | 36.06 → **6.37** | 8.36 → **2.88** | 20,999 → **2,767** | 18.64M → **0.67M** | 5,488 → **3,907 / 11,347 MB** |
| **Highcliff Reach — Overhead RTS** | 12.5 (79.83) | **46.4 (21.57)** | **3.70× (+270%, -73.0%)** | 7.8 → **24.9** (40.1) | 131.0 → **80.6** | 47.15 → **21.53** | 79.58 → **12.78** | 24.41 → **8.27** | 9.16 → **4.06** | 21,190 → **4,345** | 12.15M → **1.17M** | 5,514 → **4,619 / 11,347 MB** |
| **Highcliff Reach — First-Person (V)** | 17.3 (57.85) | **68.6 (14.58)** | **3.97× (+297%, -74.8%)** | 8.9 → **41.2** (24.2) | 133.8 → **29.2** | 29.46 → **14.55** | 57.56 → **9.46** | 23.36 → **6.00** | 6.24 → **3.09** | 21,815 → **3,916** | 11.86M → **1.01M** | 5,310 → **4,102 / 11,347 MB** |
| **Highcliff Reach — Bay/Water FP (V)** | 55.5 (18.02) | **92.0 (10.86)** | **1.66× (+66%, -39.7%)** | 41.4 → **56.0** (17.9) | 25.4 → **23.0** | 17.97 → **10.82** | 10.11 → **8.50** | 6.15 → **4.50** | 4.15 → **2.79** | 2,524 → **1,858** | 3.39M → **0.87M** | 5,288 → **4,114 / 11,347 MB** |
| **Haven Sound — Old-Gen Smoke** | — | **123.7 (8.08)** | Smoke PASS | **79.2** (12.6) | **17.2** | **6.75** | **8.01** | **5.00** | **2.53** | 7,052 | 4.80M | **3,270 / 11,347 MB** |
| **AI First-Farm Placement (`L_ValleyV2`, Diff 2)** | **214.2 ms** | **~7.8 ms** | **~27× faster** | `GRID area` **139.2 → 5.8 ms** (`regions` **131.2 → 1.3 ms**), `TREES` **5.2 → 2.0 ms**, `FlushAsyncLoading` **62.4 → 0.0 ms** |

- **Warnings & stability across all packaged runs:** `VSM Non-Nanite Marking Job Queue overflow = 0`, `Video memory has been exhausted = 0`, `ensures = 0`, `errors = 0`, `NaNs = 0`.
- **Target met:** Every single view exceeded the ≥50% FPS (≥1.50× / ≥33% frame-time reduction) target — from **1.66×** on the lightest view (`highcliff_bay_fp`, 92.0 fps) to **3.55×–6.12×** on the four heavy battle views!

### Visual & Behavioural Trade-Offs Audited at High
- **Block-style voxel art:** Preserved at 100% triangles via crisp Nanite (`keep_percent_triangles = 1.0`, `trim_relative_error = 0.0`).
- **Troops' sun & moon rim light:** Verified intact on instanced units (`M_VoxUnit` per-instance pivot via `VertexInterpolator`) in golden-hour (`final_rim_sun.png`) and midnight (`final_rim_moon.png`) packaged captures.
- **Zoomed bow & spyglass troops:** Verified pixel-crisp and smear-free at 115+ m under 6.7× spyglass (`final_spyglass_night.png`, `final_spyglass_day.png`) and drawn bow (`after_bow_day.png`) with crisp night torches/lanterns.
- **Spectacular fire, firelight & FluidNinja water:** Preserved; off-screen FluidNinja/Niagara effects pause cleanly outside the view cone and resume seamlessly before entering view (`fx.Niagara.SystemSimulation.MaxTickSubsteps=1` prevents substep death spirals while keeping full 60 Hz simulation at ≥60 fps). New `07c75b3f` FluidNinja demo water shading & shoreline taper verified intact in `final_pkg_valley2_overhead.png` and `final_pkg_highcliff_bay_fp.png`.
- **Grass coverage:** 100% of grass instances retained (including build areas); `L_ValleyV2` sub-pixel cull distance trimmed `400–440 m → 240–260 m` (still >2.2× Highcliff's 110 m) and WPO sway disable distance `60 → 45 m`.
- **Windows-only trade-off (approved by owner):** 76 strictly no-collision Nanite scenery/foliage meshes trimmed to 2% fallback triangles to reclaim ~1 GB VRAM; macOS `r.Nanite=0` is deprecated, while colliding meshes retain 100% fallback triangles for exact complex collision.
- **Lumen / Volumetric Fog:** Small decorative props & baked wheat skip Lumen surface cache card capture (`CardCaptureRefreshFraction` `0.125 → 0.02`, atlas `2048²`), and High volumetric fog froxel grid set to `12 px / 64 slices` — no visible difference at High, ~900 MB VRAM saved.

### Left for Later
1. **Overhead 200-troop Game Thread (`21.5–25.3 ms`):** Now that RT (`8.5–15.1 ms`) and GPU (`4.5–9.9 ms`) are well below 16.67 ms across every view, overhead 200-troop battles are 100% CPU Game-Thread bound — primarily `CharacterMovement` (`6–8 ms`), `TickActors` (`3.5–4.5 ms`), `WorldTickMisc` (`2.5–3.5 ms`), and `Tickables` (`2.5–3.0 ms`). Pushing heavy 200-troop overhead battles to locked 60 fps (`<16.67 ms`) would require a deeper simulation architecture pass (e.g., replacing UE `UCharacterMovementComponent` on AI troops with a lightweight grid-height kinematic mover, or batching `AVLKing::Tick` in a single manager).
2. **Match-start `L_NinjaSetups` stream-in spike (~420–580 ms at `t ≈ 0.5 s`):** Seen once right after map load when FluidNinja streams its template sublevel; could be hidden behind the existing `VLLoadingScreen` warm-up gate.
3. **Multiplayer live 2-client soak test:** `ServerReportView` and union-of-views `UpdateMoveLod` are compiled, protocol-bumped (`Protocol = 9`), and audited by code path, but were not tested live across two networked instances during this single-machine pass.











