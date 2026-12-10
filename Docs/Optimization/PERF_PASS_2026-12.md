# Sovereign Realms — UE 5.9 Performance Pass (2026-12)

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

