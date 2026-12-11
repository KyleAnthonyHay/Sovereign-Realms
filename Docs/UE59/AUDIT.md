# UE 5.9 trial: migration, groundwork and audit

> Historical record: Mac support was retired on 11 Dec 2026. Mac build/testing requirements and
> references to removed Mac tools below are superseded by `AGENTS.md` and the README. Shared Windows findings remain applicable.

Date: 2026-12-02. Branch `ue59` (worktree `C:\Dev\SRW-ue59`, made from `windows` at `13dd9177`). The owner's brief is
`Integration-Plan.md` beside this file; the look to aim for is `References/UE59/valley_reference.png`.

This is phase A: move the project to Unreal Engine 5.9, lay the engine groundwork for the new world, and audit the
rest of the plan. Phase B (a Fable agent) builds the new world from the reference on this groundwork. The old worlds
are not changed.

> **Status, 4 Dec 2026.** This document is the record of the trial as it was written on 2 Dec 2026. Since 3 Dec 2026
> UE 5.9 is the main line: `dev` was fast-forwarded to `ue59`, `ue59` is the PC's working branch in place of
> `windows`, and the Mac runs 5.9 on `mac` since 4 Dec 2026 (`AGENTS.md`, the README's *Development workflow*). The
> instruction below, and every later "the Mac stays on 5.8" or "take it into `windows`", is historical: `windows` is
> the 5.8 archive now. One recommendation below needs a correction: baking with `enable_nanite` alone (section
> *Nanite on the voxel meshes*) does not make a Nanite mesh in 5.9, and the Valley's meshes were without Nanite until
> 4 Dec 2026 (`VALLEY.md`, *The 5.9 systems*, Nanite).

*Historical (2 Dec 2026, superseded on 3 Dec 2026):* **The branch is never merged into `windows`, `dev` or `main`.**
The Mac stays on 5.8, and an asset saved by 5.9 cannot be opened by 5.8. Code-only fixes found here can be
cherry-picked into `windows` (see *Worth taking into windows*).

## 1. The engine

- Installed: **UE 5.9.0**, a promoted release (`++UE5+Release-5.9`, CL 60738873), at `C:\Program Files\Epic Games\UE_5.9`.
  The plan quoted the Preview notes; this is the release.
- Plugin maturity in this build, from the `.uplugin` files:

  | Plugin | Version | Status |
  |---|---|---|
  | Geometry Scripting | | runtime, production |
  | PCG | | production |
  | Niagara, MetaSounds | 1.0 | production, on by default |
  | Gameplay Abilities | 1.0 | production |
  | StateTree | 0.1 | production, off by default |
  | Iris | 0.1 | **Beta** |
  | Mass Gameplay, Mass AI | 0.4 | **Experimental** |
  | Mass Characters | 0.1 | **Experimental**; needs Iris, Chooser, AnimToTexture and Game Features |
  | Water | 0.1 | **Experimental** |
  | Unreal MCP (`ModelContextProtocol`) and the toolsets | | **Experimental** |

## 2. The migration: what broke and how it was fixed

| What | Fix | Commit |
|---|---|---|
| `EngineAssociation` 5.8 | 5.9. `Tools/vl_env.py` now reads it from the `.uproject` (it had 5.8 written in). `Tools/windows/_env.ps1` already did. The probes that hard-coded `UE_5.8` (`move_probe`, `ship_maps_probe`, `ship_move_probe`, `deadzone_audit`, `side_bias`) now use `vl_env`. | `8d68c1f0` |
| C++: `UCharacterMovementComponent::GetMovementBase` is deprecated, the only warning of ours | A cast of `GetMovementBaseObject()` (`VLKing.cpp`, the movement sleep). Builds on 5.8 too. | `8d68c1f0` |
| The editor warns about the MCP settings' ini section `[/Script/ModelContextProtocolEngine.ModelContextProtocolSettings]` | Renamed to `/Script/ModelContextProtocol.ModelContextProtocolSettings` (`Config/DefaultEditorPerProjectUserSettings.ini`) | `c58382f2` |
| MCP: 5.9 renamed `describe_toolset` to `describe_toolsets` (a list) and added `describe_tools` | `Tools/ue_mcp.py describe` uses the new one, with 5.8's as a fallback; `ue_mcp.py schema <Toolset.Tool>` added | `c58382f2` |
| Assets | **Nothing had to be converted or resaved.** The editor opened the project with no asset error. Every old map ran in `-game` (section 4). Six `MI_Vox_*` material instances came back dirty after the groundwork session (texture-streaming data) and were reverted, so `Content/` outside `Content/UE59` is byte-for-byte `windows`'s. This keeps a merge of `windows` into `ue59` trivial. | |
| Build tool | `C:\Dev\SR-batch-1201\sr_build59.ps1`: the shared lock, 5.9's `Build.bat`, and `-Package` (it renews the lock every 5 min during a cook) | (outside the repo) |

No API break needed more than that. The game's module, all 110 source files, compiled unchanged otherwise, editor and game targets.
Shaders and distance fields are rebuilt for 5.9 on the first start of each map (a one-time cost of a few minutes).

**Found on the way and fixed (`85eee8ca`, worth taking into `windows`).** One frame of a NaN velocity on one unit
left its stride clock (`AVLKing::Phase`) NaN for good. From then on, every pose of that unit built NaN rotations, and
a Development build dumped a call stack for each one, nine a frame. Realm V3's AI-vs-AI overview ran at
**9.6 fps** (game thread 104 ms) because of a single such unit, and at **35 fps** with the fix. The fix resets the
clock when it is not finite. The NaN velocity itself (one frame, logged by `CharacterMovement` and cleared by it)
still occurs. Its source is a NaN direction somewhere in the steering. It is not chased here.

## 3. Performance: 5.8 against 5.9

Captured by `Tools/perf_game.py` with the editor binary in `-game`, Development. Settings: 1920 x 1080 window,
`-FIXEDSEED`, no frame cap, both sides played by the Hard commander, a 75 s warm-up, 30 s of CSV profiler per view.
The baseline ran on `85eee8ca`: `windows` plus the NaN fix, without the profiling hooks.
- Battle: Realm V3 (Test World) from the postcard camera over the armies.
- Terrain: Realm V3 over plateau A's rim and the pass.
- Sea: Haven Sound's whole sound.

One measured run each. The battle differs from run to run (it is not deterministic), so treat differences under
about 10 % as noise.

| View | Engine | fps | Frame ms (99th) | Game ms | Draw ms | GPU ms | CPU (% of a core) | Working set / private MB |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| Realm V3 battle, before the NaN fix | 5.8 | 9.6 | 104.6 (211.8) | 104.3 | 25.3 | 21.3 | 222 | 7,359 / 11,369 |
| Realm V3 battle | 5.8 | 35.2 | 28.4 (59.4) | 28.4 | 20.4 | 16.3 | 484 | 7,230 / 11,252 |
| Realm V3 terrain (the pass) | 5.8 | 42.2 | 23.7 (30.9) | 16.9 | 23.6 | 13.3 | 421 | 7,282 / 11,577 |
| Haven Sound, the whole sound | 5.8 | 145.8 | 6.9 (9.4) | 4.6 | 6.9 | 5.1 | 586 | 5,040 / 8,390 |
| The same three views | 5.9 | not measured | | | | | | |

**The 5.9 side was not measured.** The owner stopped the map-play tests once the every-map smoke run (section 4)
had passed, so that the world build could start. The 5.8 baseline above is the reference for the first 5.9 run.

**To take it,** close the editor, make sure nothing else is running, and run:
- `python Tools/perf_game.py realmv3 --tag ue59_realmv3`
- `python Tools/perf_game.py havensound --tag ue59_havensound`

Notes for that run:
- **The cache is warm.** The first `-game` start of a map on 5.9 rebuilds its shaders, distance fields and mesh
  cards; the smoke run showed "Preparing ..." on screen for the first minute or two. The smoke run warmed every map,
  so the next run is a fair one.
- **Lumen and VSM.** To measure what Lumen and VSM cost at the RTS camera in the same run, add:
  `--ab "vsm_off=r.Shadow.Virtual.Enable 0|r.Shadow.Virtual.Enable 1;lumen_off=r.DynamicGlobalIlluminationMethod 0,r.ReflectionMethod 0|r.DynamicGlobalIlluminationMethod 1,r.ReflectionMethod 1"`
- **Compare like with like.** Editor `-game` numbers are not the packaged game's: the Windows pass measured 64 fps
  at Realm v2's overview in a packaged Development build (`Docs/Optimization/Windows/RESULTS.md`).

`Saved/Perf/<tag>/` holds the CSVs, logs and pictures. Copies are in `C:\Dev\SR-batch-1202\ue59\perf`.

## 4. Every map on 5.9

`Tools/ue59/map_smoke.py` runs each of the eight maps in `-game`. Both sides are played by the Hard commander for
100 s. Then it reads the log and takes the overview and the base with the HUD.

All eight maps opened, reached their match and played for about 100 s on 5.9. There was no error, no ensure and no
NaN in any log. Every map built buildings (`BUILD`) and trained troops. On the sea maps the ships worked (harbours,
slips and ferries: the `ship:` lines). The fog was on (Flatlands, the sandbox map, has none) and the HUD was drawn.

| Map | Up (s) | Clock reached | BUILD | train | ship | Fog | Warnings | Errors / ensures / NaN |
|---|---:|---|---:|---:|---:|---|---:|---|
| L_Flatlands | 15 | 1:45 | 1 | 5 | 0 | (none on this map) | 30 | 0 / 0 / 0 |
| L_HavenSound | 32 | 1:41 | 3 | 10 | 14 | on | 31 | 0 / 0 / 0 |
| L_Highlands | 39 | 1:41 | 6 | 6 | 0 | on | 27 | 0 / 0 / 0 |
| L_Realm (Kingsford) | 40 | 1:40 | 6 | 6 | 7 | on | 31 | 0 / 0 / 0 |
| L_RealmV2 | 30 | 1:40 | 6 | 6 | 23 | on | 27 | 0 / 0 / 0 |
| L_RealmV3 | 19 | 1:41 | 6 | 6 | 23 | on | 28 | 0 / 0 / 0 |
| L_StonebridgeVale | 17 | 1:32 | 6 | 4 | 25 | on | 27 | 0 / 0 / 0 |
| L_SunderedIsles | 17 | 1:41 | 6 | 6 | 27 | on | 28 | 0 / 0 / 0 |

- **The warnings** are noise from the editor binary in `-game`, the same on every map: `LogEditorDataStorageUI`
  widget factories, `LogTextureGraph`, the MCP licence notice.
- **The pictures** are `smoke_<map>_overview.png`, the overview with the HUD (AI play, buildings, fog, minimap), in
  `Saved/MapSmoke` and in `C:\Dev\SR-batch-1202\ue59\shots\smoke59`.
  - The `_base` pictures are empty sky. With both sides played by the computer, the hero's camera has no hero.
- **First start on 5.9.** A map's distance fields and mesh cards are still being prepared for up to a minute after
  it loads.
- **Not done** (stopped by the owner): longer play, the scripted ship landing (`havensound_shots.py landing`), and
  the two-player test (`mp_test.ps1`).

**The packaged build.** `C:\Dev\SRW-ue59\Builds\Windows\SovereignRealms-Development\`, packaged by
`sr_build59.ps1 -Package Development`: a cook of 23 min, 2.52 GB. The symbols are in `Builds\Windows\Symbols\Development`.
- **It starts.** The inner `SovereignRealms\Binaries\Win64\SovereignRealms.exe` reached the title screen (Kingsford
  behind the menu) with no error in its log. It took its command inbox and quit cleanly. The picture is
  `package59_title.png`.
- **Smart App Control did not block it.** The 5.8 Shipping executable had been blocked in the Windows pass.
- **No Shipping build was made.**

## 5. Groundwork for the new world (phase B)

All of it is under `/Game/UE59`. `Tools/ue59/groundwork.py` makes it again in the open 5.9 editor:
`python Tools/ue_py.py Tools/ue59/groundwork.py`.

### Geometry Script / Dynamic Mesh: block terrain, baked (enabled: `GeometryScripting`)

- **What it makes.** A heightfield in blocks of 50 cm (the game's grid and every ground tile use 50 cm) is turned
  into chunk meshes of 32 x 32 blocks:
  - Each column gets its top face.
  - A side face is made only where the neighbour is lower, so hidden faces are never made.
  - The material is chosen by face: grass on top, the grass's side for the top block of a drop, dirt below it, stone
    where the drop is a cliff of more than 3 blocks.
  - Each chunk is baked to a static mesh with complex-as-simple collision (the collision is exactly the visible faces)
    and placed tagged `Ground`, like the maps' tiles.
- **The test.** 96 x 96 blocks (48 m, heights 1-36 blocks) give 28,992 triangles in 9 chunks. A cube per block would
  be 1.29 M. Six line traces land exactly on the block tops.
- **Pictures:** `geoscript_terrain_rts.png`, `geoscript_terrain_low.png`.
- **Not done (phase B):**
  - the real heightfield;
  - water, paths and mines in hillsides;
  - checking that `UVLGrid` and the fog sample the new meshes as they do the Blender tiles. They should: both trace
    `Ground`-tagged collision.
  - Greedy merging of coplanar faces would cut the triangles further. The game's 50 cm path grid does not need it.

### PCG: trees, rocks and flowers (enabled: `PCG`, `PCGGeometryScriptInterop`)

- **The graph,** `PCG_BlockForest`:
  1. A Mesh Sampler per chunk, with the material slot as an attribute.
  2. Moved to where the chunks stand.
  3. Only grass tops kept.
  4. A 2D Perlin mask, so the trees grow in clusters with clearings between.
  5. Three density bands: trees (`Tree2_B` trunk and crown on the same points), rocks and flowers, each thinned
     at random and self-pruned.
  6. Static Mesh Spawner: instances.
- **The test:** 36 trees, 68 rocks and 270 flowers and grass tufts, all standing on block tops. It is generated
  through 5.9's `PCGEditorSubsystem.execute_graph_instance`, the same call as its MCP `PCGToolset`.
- **Pictures:** `pcg_forest_rts.png`, `pcg_forest_low.png`.
- **For phase B:**
  - the rules for slope, water distance, paths, building sites and resource sites;
  - deliberate clearings;
  - a mix of the four tree kinds.
  - Mind the scale. The game's trees are big: a `Tree2` crown is 13 m across and 19 m tall.
  - `AVLForest` and `UVLTrees` read their HISMs for felling and clearing. PCG output would need to be handed over to
    them, or baked into the level's `AVLForest` before play. Do not leave PCG components generating at run time.

### Water plugin: not enabled

It does not suit this game as it stands:
- **Landscape.** Its water bodies carve and blend into a Landscape. Here the ground is static-mesh blocks, so there
  is no Landscape to carve.
- **A smooth surface.** Its surface is a smooth tessellated mesh with Gerstner waves. The block look wants flat
  water at block heights.
- **The game's own water code relies on things the plugin does not provide:**
  - flat sheets tagged `Water`, which the path grid, the fog's heightfield and the ships' chart (`UVLFleet::EnsureChart`) all sample;
  - `UVLWaterLook`'s depth and foam texture;
  - `UVLShore`'s shore meshes;
  - the ships' deck code, which takes the sea to be one flat level (-500 at Haven Sound).
- **Status.** Water is still Experimental in 5.9.

The reference's stream is better made as stepped sheets of `M_VoxWater` at each terrace's level. Small waterfalls
can be a translucent sheet or a Niagara ribbon. Revisit the plugin only for a single large ocean, if a map ever
needs one.

### Nanite on the voxel meshes

- **The test.** A copy of Realm v3's ground tile 5_5 (88,774 triangles, 3 LODs) with Nanite on:
  `SM_NaniteTest`, every triangle kept, the full mesh as fallback.
- **50 m, the RTS camera's distance.** The captures differ only by single-pixel edge aliasing (no temporal AA in
  offscreen captures).
- **200 m.** Nanite keeps the stepped blocks. The tile's own LOD 2 has smoothed one corner into a green slope, and
  Nanite has not. The silhouette is preserved, and better than with the existing LODs.
- **Pictures:** `nanite_rts_lit.png`, `nanite_rts_triangles.png`, `nanite_cmp_*.png`.
- **Not switched on for the old maps.** `RESULTS.md` (Windows optimization pass) found `r.Nanite=0` made no
  difference to the GPU time, because no mesh used Nanite. The Mac runs `r.Nanite=0`, so it would draw the fallback.
- **For the new world:** bake the chunks with `enable_nanite` (an option of `groundwork.py`'s `bake_terrain`) and
  measure. The chunk meshes are already low in triangles, so expect the gain in shadows (VSM caching of Nanite
  geometry) rather than in triangles.

### Lumen and Virtual Shadow Maps at the RTS camera

**Not measured in the game.** The A/B captures were stopped with the other map-play tests; section 3 has the
command.

What is known:
- Every map already runs Lumen (High) and VSM at every quality level on 5.8, so the 5.8 numbers in section 3
  include them.
- Haven Sound logs the engine's `[VSM] Non-Nanite Marking Job Queue overflow` warning on both 5.8 and 5.9 (many non-Nanite
  meshes under a large shadow area). The engine suggests Nanite
  geometry as the remedy, and the new world's chunks can be Nanite.

**For phase B:** bake the new terrain as Nanite chunks, and make the PCG trees Nanite or HISM. Then run the A/B on
the new map at the RTS camera, before adding volumetric clouds.

## 6. The tools agents have in 5.9

- **Unreal MCP.** The editor's server is on port 8000 at `/mcp` (`bAutoStartServer`, tool search on). It answers
  `list_toolsets`, `describe_toolsets`, `describe_tools` and `call_tool`. 5.9 lists **127 toolsets**. They come through
  the `AllToolsets` plugin, which is on by default. 5.9 ships 50 toolset plugins; 5.8 shipped 27. The ones that matter here:
  - **`SceneCaptureToolset`**: offscreen captures from any camera in any view mode (Lit, Wireframe,
    VisualizeNanite / Triangles, VisualizeVirtualShadowMap, BaseColor, ...). It also captures the game or PIE
    viewport, and records a viewport to MP4. An agent can look at the level without a window in front.
    `Tools/ue59/capture.py` wraps it.
  - **`PCGToolset` / `PCGEditorSubsystem`**: build, inspect and execute PCG graphs.
  - **`GeometryToolset`**: DynamicMesh actors and primitives.
  - **`EditorToolset`**: actors, assets, levels, materials, static meshes, data tables.
  - **`BlueprintToolsets`**: graph editing, including a text DSL.
  - **`ConsoleToolset`**: console variables, commands and logs.
  - **`PerfToolset`**: CSV profiler, GPU profiler, stats.
  - **`NavMeshToolset`**: read-only.
  - **`NiagaraToolsets`, `MetaSoundToolset`, `StateTreeToolset`, `GASToolsets`, `AIModuleToolset`**: Behavior Tree and
    EQS.
  - **`LiveCodingToolset`**: Live Coding.
  - **`AutomationTestToolset`**: automation tests.
  - **`AgentSkillToolset`**: skills that an in-editor agent loads.
- **Python.** `PythonScriptPlugin` works. The project's file-inbox bridge (`Content/Python/init_unreal.py`,
  `Tools/ue_py.py`) works unchanged. 5.9's Python reaches all of Geometry Script (`unreal.GeometryScript_*`) and PCG
  (`PCGGraph.add_node_of_type` / `add_edge`, settings by property).
- **Screenshots.**
  - In the game, `vl.Shot` works as before.
  - In the editor, `SceneCaptureToolset.Capture` (above) replaces moving a viewport and grabbing the window.
- **Not checked:** the MCP-side agent skills (`AgentSkillToolset`), and recording to MP4.

## 7. The rest of the plan: audit and recommendations

The sizes are rough, in working days of one agent, with tests.

### Unreal Insights: **adopted** (done, `35d9b1dd`)

- **Before.** There were no trace or stat scopes. The game had its own `FVLOptTiming` clocks (8 places, logged by
  `vl.Opt.Timing`) and `vl.Perf`.
- **Now:**
  - Each `FVLOptTiming` scope is also an Insights CPU event `VL_<slot>` and a CSV timing stat `VL/<slot>`.
  - CPU events also mark the construction tick, the commander's step, the fog's tick, `FindPath`, `Flood` /
    `FloodFast` (on the worker threads too), `RigLateUpdate` and `DrawHUD`.
- **Cost.** Nothing while the trace channel is off and no CSV capture runs.
- **To use:** run the game with `-trace=cpu,frame,bookmark,gpu` (or `trace.start` in the console), then open the
  `.utrace` from `Saved/Profiling` (or the trace store) in `Engine\Binaries\Win64\UnrealInsights.exe`.
- **Next (small):** CSV custom stats for unit counts, and `TRACE_BOOKMARK`s at match events. Then a networking trace
  (`-trace=net`) of the two-player test before any Iris work.

### Niagara: **prototype** (about 2 days for the first three effects)

- **What exists.** No particle systems at all: no Cascade, no Niagara, no `NS_` / `P_` assets. Every effect is
  instanced cubes driven from C++:
  - foot dust: `UVLFootDust`, a pooled ISM, `VLFootDust.h`;
  - catapult impact dust: `UVLSiege::Puff`, `VLCatapult.cpp:892`;
  - chimney smoke and motes: two ISMs in `AVLAmbience`;
  - rock and tree-fall dust: `VLRocks.cpp:279`, `VLForest.cpp:110`;
  - galleon cannon flash and smoke: `VLGalleon.cpp:561`;
  - arrow streaks: a custom ribbon scene proxy, `VLArrowTrail.cpp`;
  - clouds and birds: ISMs in `AVLSky`.
- **Why nothing was swapped now.** "Swap a handful of particle systems" does not apply, because there are none. And
  the cube puffs are part of the voxel look.
- **The benefit.** GPU simulation, scalability and culling for free. Niagara Data Channels would let one shared
  system take every foot-dust or impact puff of a battle, which is the plan's "no simulation per unit". The pools
  and per-frame ISM updates would go away. It is also the only practical way to new effects: fire on burning
  buildings, ship wakes, healing, waterfalls.
- **The risk.** The cube look has to be kept. Use mesh renderers with the voxel cube, unlit or lit like `M_Voxel`.
  Niagara is cosmetic, so gameplay stays authoritative in C++, which triggers effects from confirmed events (the
  plan's rule). The Mac (Metal SM6) supports Niagara GPU.
- **Recommendation.** Prototype one Data-Channel foot-dust system and the catapult impact, and compare their cost
  with the ISM pools in a battle. Add building fire and ship wakes (new) with Niagara. Keep the arrow ribbon proxy:
  it is cheap and already batched.

### Mass Entity / Mass Gameplay: **prototype, later** (prototype about 2-3 weeks; a full move 2-3 months)

- **What exists.**
  - Every unit is a full `ACharacter` (`AVLKing` / `AVLTroop`, `VLKing.cpp` 5.3 k lines) with
    `CharacterMovementComponent`.
  - Each figure is made of 14-38 rigid static-mesh parts, posed in code (`VLKingRig.cpp`).
  - The game provides its own:
    - path grid (`UVLGrid`, 3.2 k lines);
    - unit registry and 4 m spatial hash (`UVLBattle::UnitsNear`);
    - steering, formations (`UVLCommand`, 5.4 k lines), auto-combat and arrows.
  - There are 60-200 troops a side.
- **Measured** (`RESULTS.md`): after the Windows pass, the game thread is about 15 ms at the 1080p overview, and
  `CharacterMovement` is the largest part (14 ms reduced to 7 ms).
- **What Mass would replace.** The actor per unit, `CharacterMovement` and the per-unit ticks, with batched
  processors over fragments and LOD-driven update rates.
- **The benefit.** It is the plan's main lever for bigger armies. Movement and steering would run as a batched job
  over all units.
- **The risk is high:**
  - Everything holds `AVLKing*` pointers: combat components, `UVLCommand`, the commander AI, the HUD, saves
    (`FVLSavedUnit`), fog hiding (`SetActorHiddenInGame`), ships (attachment) and towers (garrisons).
  - The multiplayer model rides on actor replication.
  - The rig would have to become instanced (it is per-part components today).
  - Mass Gameplay is still Experimental (0.4).
- **Recommendation.** Do not rewrite. Prototype in a sandbox map:
  1. 500 Mass agents walking `UVLGrid` routes with the existing steering as a processor, drawn as instanced parts;
  2. compare the game thread with the same count of `AVLTroop`s.
- **Keep actors** for heroes, the played unit, Builders and ships. A hybrid (Mass for far, idle and marching
  troops; actors near the camera and in combat) is the realistic end state.
- **Prerequisite:** instanced unit parts. That is item FP-15 of the Windows pass, and it pays off without Mass too.

### Mass Characters (5.9): **skip for now** (re-evaluate when it leaves Experimental)

- **What it is.** Version 0.1, Experimental. It is built around skeletal meshes: `AnimToTexture` instanced
  animation, `Chooser`, blend spaces and representation actors. It replicates through Iris
  (`MassCharacterGridFilter` is an Iris filter, and `MassCharacterComponent` hooks Iris's replication start and stop).
- **Why it does not fit.** This game has no skeletal meshes. The figures are rigid parts posed procedurally, which
  is a large part of the look (the cape, the foot solver, the swings). Its interpolation and selective pawn
  replication would only come with Iris and Mass Gameplay, and would mean re-authoring the units as skeletal meshes.
- **Worth reading** for the hybrid above: how it swaps between a Mass entity and a pawn, and its replication grid
  filter. Copying the ideas is likely better than taking the plugin.

### Iris: **prototype** (about 3-5 days to try; no rewrite)

- **What exists.** A listen server with standard actor replication:
  - each unit at 10 Hz, adaptive down to 2 Hz, always relevant, with a few packed bytes of state (`VLKingNet.cpp`);
  - buildings as a fast array on `AVLGameState` (`VLNet.h:341`);
  - 28 RPCs (`VLPlayerController.h`);
  - arrows batched into an unreliable client RPC.
  - EOS is used directly through `IEOSSDKManager` (`VLOnline.cpp`).
  - Fog-based relevancy is listed as the next step (`Docs/Multiplayer/DESIGN.md`).
- **What Iris would replace.** The replication system underneath, not the game's code:
  - the same `UPROPERTY` replication, with push-model and filters;
  - an Iris spatial or custom filter could be the fog-based relevancy.
- **The benefit.** Less server CPU per replicated object, and a cleaner place for fog relevance.
- **The risks.**
  - Iris is still Beta.
  - It is untested with the EOS net driver (`NetDriverEOS`) this game uses.
  - Fast arrays and RPCs work under Iris, but each custom serializer needs checking.
- **How to try it.** Turn it on in config (`net.Iris.UseIrisReplication=1` and `bUseIris` in the target), then run
  `Tools/windows/mp_test.ps1` and `mp_test_rejoin.ps1` and compare bandwidth and server time with a net trace.
- **Recommendation.** Two players with about 400 units is not a load that needs Iris today. Try it after the 5.9
  migration is promoted, and before writing fog relevancy, so that the filter is written once.

### StateTree / Behavior Trees / EQS: **skip** (keep the commander); StateTree only for new unit behaviours

- **What exists.**
  - The commander is a utility-scored planner:
    - perception and an influence map;
    - posture chosen every 3.5 s;
    - squads with roles;
    - economy and siege (`VLEnemyAI.cpp` 2.3 k lines, `VLAISquads.cpp` 1.9 k, the fleet and the ferry about
      0.9 k each).
  - Unit behaviour is per-unit order state machines in the combat components, plus stances and auto-combat over the
    spatial hash.
  - There are no BT, StateTree or EQS assets. `AIModule` is used only for `AAIController`.
- **What they would replace.** Hand-written state machines, with graph assets.
- **The benefit.** Debuggability: the StateTree debugger and the Rewind Debugger.
- **The risk.** A rewrite of tuned, working behaviour (`Docs/AI/TROOP_BEHAVIOUR_REVIEW.md`, `SIDE_BIAS.md`). EQS per
  unit is the per-frame cost the plan warns against. The influence map already answers the tactical questions.
- **Recommendation.** Keep both. If a new behaviour arrives (Mass prototype agents, ship crews), StateTree is the
  candidate: it runs inside Mass (Mass AI uses it) and its debugger is good. About 1 week for the first one.

### Gameplay Ability System: **skip**

- **What exists.**
  - Stats are `constexpr` tables (`VLRules::FTroop`).
  - Damage goes through `UVLBattle::Damage` (host only) and `AVLKing::ReceiveDamage`.
  - Healing is the heroes' rest; cooldowns are plain timers (the swing, the spyglass 300 s, the respawn 100 s).
  - There are no buffs apart from building levels. The code notes the king has no timed ability (`VLBattle.h:146`).
- **The benefit** would be prediction and replication of abilities, and tags and effects for buffs.
- **The cost** is an ability system component per unit (hundreds) and moving combat into effects.
- **Recommendation.** Keep the existing combat. Revisit only if heroes get several timed abilities with buffs and
  debuffs. That would be about 2 weeks to bring in for the heroes alone.

### MetaSounds / Quartz: **prototype the music only** (about 2 days)

- **What exists.**
  - All sound is plain `USoundWave`, with no Sound Cues or MetaSounds.
  - Music (`AVLGameMode`, 11 songs) plays in sequence, loaded asynchronously one at a time. It fades in, the end is
    detected by duration or `!IsPlaying`, and in multiplayer it is synced by server time (`TickNetMusic`).
  - One-shots are `PlaySoundAtLocation` with hand-made distance fades and gap throttling (battle, arrows, swords,
    steps, the march shuffle).
- **The benefit.**
  - Quartz would make song changes and combat stingers land on the beat.
  - A MetaSound for the march and battle beds could crossfade by the battle's intensity (one source instead of
    throttled one-shots).
  - Sound concurrency settings would replace the hand-made throttling.
- **The risk is low.** MetaSounds is on by default and production. It is an audio-only change.
- **Recommendation.** Prototype a music MetaSound with a Quartz clock: crossfades and an intensity layer driven by
  `UVLBattle`. Leave the one-shots.

### The rest of the plan's table, briefly

- **Landscape / Landmass.** Use them only as an authoring aid for the macro heightfield, if at all. The heightfield
  can be authored and fed straight to `bake_terrain`. A Landscape as the renderer would smooth the blocks away.
- **Foliage / ISM / HISM.** Already the game's way (`AVLForest` HISMs, instanced wheat). PCG's output is ISMs too.
- **World Partition / Data Layers.** Not needed at these map sizes (under 1 km). Revisit for a much bigger map.
- **Sky Atmosphere, Volumetric Clouds, Exponential Height Fog.** The maps already use the sky, the fog and volumetric
  fog (`VLGraphics`, the `P` table of `build_level.py`). The reference's distance haze and snow peaks are phase B's
  look work.
- **Recast NavMesh.** Not used. `UVLGrid` is the game's navigation, sampled from collision on 50 cm cells, with
  steps, ramps and multiple floors. The plan's "navigation from collision" is what the grid already does. Replacing
  it is not advised, because formations, the route memo and ships' charts are built on it. `NavMeshToolset` is
  irrelevant here.
- **Animation Blueprints / Control Rig / Animation Sharing.** They do not apply: there are no skeletal meshes.
  Instanced parts (FP-15) are this game's version of "less animation overhead".

## 8. Worth taking into windows (code only, no assets)

- `85eee8ca` the NaN stride clock. It is a real 5.8 bug, costing 70 ms a frame in Development builds while it lasts.
- `35d9b1dd` the Insights and CSV hooks. They compile on 5.8 as they are (same macros). The CSV category `VL` adds
  columns to `perf_csv.py`'s captures.
- `Tools/perf_game.py`. It measures any build of the editor binary, and `UE_ROOT` chooses the engine.

## 9. Rollback

`windows` was never touched. To roll back, delete the branch, or simply stop using `C:\Dev\SRW-ue59`. The 5.8
baseline captures are in `C:\Dev\SR-batch-1202\ue59\perf\ue58_*`.
