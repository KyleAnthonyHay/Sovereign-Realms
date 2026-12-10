# FluidNinja LIVE-2 in Sovereign Realms (started 9 Dec 2026)

The owner's brief (9 Dec 2026): "Preserve the existing block-style art. I like FluidNinja's realistic water, fire,
smoke, and dust; those effects can complement the blocky environment." Catapult impact dust, building fire and smoke,
collapse dust with a reusable block-style destruction workflow, and water interaction (rivers, waterfalls, shorelines,
boats), budgeted together and correct in multiplayer. Work in five milestones. **New-generation maps only**
(`FVLMap::Gen == 2`: Lanternwick Falls `L_ValleyV2`, Highcliff Reach `L_Highcliff`, the Quarry Look Test). Old maps
look and behave as before.

This file is the successor log: milestone status, decisions, console variables, measurements. Keep it current and
committed after each milestone.

## Status

| Milestone | State |
|---|---|
| 1. Installation and UE 5.9 compatibility | **done** (9 Dec 2026) |
| 2. One catapult impact, one burning building | **done** (9 Dec 2026) |
| 3. Reusable building destruction, collapse dust | **done** (9 Dec 2026) |
| 4. Shoreline wading, rivers, waterfalls, boats | **done** (9 Dec 2026); boats verified by numbers only: no second-generation map has a harbour |
| 5. Extend across applicable content; battle and water validation; packaged build | in progress |

## Where things are

- `Content/FluidNinjaLive`: the product, copied whole from the Fab project (1,806 files, 672 MB, all `.uasset` /
  `.umap`, so all Git LFS). **Never edit anything in it**: the game's own setups, materials and presets go in
  `/Game/FX/ninja` (always cooked with `/Game/FX`), so an update of the product is a folder swap.
- `C:\Dev\FNL59-Test`: the stand-alone test copy of the Fab project (not in git; safe to delete). The Fab download is at
  `C:\Users\hayky\OneDrive\Documents\Unreal Projects\FluidNinjaLIVE` (OneDrive syncs it: do no work there).
- The manual: https://majorsmash.github.io/fnl-docs-v2/manual/ninjalive2-manual (revision 2.07, 19 Nov 2026).
  Chapter 3 is the install procedure used here. The manual names UE 5.6 to 5.8; it does not mention 5.9.
- `Tools/ninja/`: `build_setups.py` (the template level), `session.py` (a game kept open to try effects), `fnl_level_check.ps1` (runs demo levels with `-game`, a picture and a log each), `fnl_dump.py`
  (a level and the NinjaLive Blueprints' defaults as text), `t3d_actors.py` (reads those dumps: one actor's tuning).
  `Tools/ninja_probe.py`: the pictures and the measurements of each milestone.

## Milestone 1: installation and UE 5.9 compatibility (done)

**Verdict: LIVE-2 (2.0.0.56) works on UE 5.9.0.** Nothing in the product had to be changed.

Tested first in the separate copy (`C:\Dev\FNL59-Test`, UE 5.9.0, Radeon RX 9070, D3D12), then inside the game project.

| Check | Result |
|---|---|
| Every Blueprint compiled headless (`-run=CompileAllBlueprints`) | 0 errors. 56 FluidNinja Blueprints compile. 35 warnings, all the old demo characters' legacy input bindings (`Meshes/BlueprintsLegacy`): harmless |
| The core Niagara system (`NinjaLiveCore`) compiles | Yes, once mesh distance fields are on (below) |
| Eight demo levels, 75 s each in `-game` (Tutorial01, Fire_Smoke_Explosive, Sand_Destructibles, Water_Sparse_River, Water_Dense_Creek1, Water_Sparse_Sea_Quiet, Misc/Water_Sparse_Sea_Ship, Misc/Destructibles_as_Points_WorldAligned) | No crash, no Niagara or Blueprint error. Simulations run and draw: flames, sand tracks, the ship's wake and foam |
| The same in the game project (Fire_Smoke_Explosive, Misc/Water_Sparse_Sea_Ship, Water_Sparse_River) | They run and draw. The game's title menu is over them (its HUD is the project's default) |

**What breaks or warns, and what was done:**

1. **The Fab download's `Config/DefaultEngine.ini` is nearly empty** (no renderer settings at all). With mesh distance
   fields off, `NinjaLiveCore` fails to compile ("The mesh distance field generation is currently not enabled ...",
   then a cascade of Niagara node errors) and nothing simulates. This is a project setting, not a 5.9 break: with
   `r.GenerateMeshDistanceFields=True` there is no error. The game already has it on (Lumen).
2. **Heterogeneous Volume materials (`OutputMaterials/HVOLniagara`, the `MI_HVOL_*`)**: for the SM5 shader format the
   engine's own HLSL compiler crashes on the first attempt ("internal error: l-value expected" in the engine's
   `PathTracingRandomSequence.ush`) and the engine recovers by cross-compiling. They still draw. The game does not use
   HVOL (it is also the costliest renderer): see *Decisions*.
3. **The demo player character (`Meshes/ThirdPersonCharacter`) does not compile in the game project**: it uses the
   Chaos Vehicles plugin, which the manual calls "not essential" and the game does not enable. Only the demo levels'
   pawn is affected. Nothing of the game loads it.
4. `LogNiagara: Could not find index of variable "NinjaPaintBuffer"` in `Water_Sparse_Sea_Quiet`: a demo actor whose
   user parameter is unused there. Harmless.
5. Some demo levels open on an empty backdrop in `-game` (their camera utility expects the editor's Play mode).

**Installed into the game** (the manual's chapter 3):

- `Content/FluidNinjaLive` copied with the editor closed (never Migrate). `/Game/FluidNinjaLive/NinjaLive` exists.
- `Config/DefaultEngine.ini`: `r.GenerateMeshDistanceFields=True` was already set; added
  `[/Script/Engine.PhysicsSettings] SolverOptions=(bGenerateCollisionData=True,bGenerateBreakData=True,bGenerateTrailingData=True)`.
- **Not enabled: `ChaosVehiclesPlugin`** (only the demo vehicles need it).
- `.gitattributes` already sends `*.uasset` and `*.umap` to LFS; the folder has no other file type.

## How FluidNinja is built (what the game relies on)

- `NinjaLive` (Blueprint actor) holds a `NinjaLiveComponent` (a Blueprint subclass of `UNiagaraComponent`, 323
  parameters) that runs `NinjaLiveCore` (the Niagara system that simulates). A simulation is a 2D grid over a
  finite area (`ExtentsXYZ` in metres, `ResolutionX/Y`), either **world facing** (flat on the ground or the water) or
  **camera facing** (a pane that turns to the camera: flames, smoke columns, bursts).
- Inputs: points (actors that overlap the Interaction Volume, by collision type or tag; particles that write to the
  Niagara Data Channel `NinjaDataChannel1_Global`; Chaos destructibles), fields (mesh distance fields of tagged meshes,
  height fields, splines, bitmaps).
- Outputs: its own visualization mesh with an output material, external renderers (`SurfaceAlignedMeshes`, volumes),
  and render targets (velocity + density, pressure + divergence, the paint buffer) any material can read.
- A demo "setup" is a NinjaLive actor tuned in place plus its sources. `Tools/ninja/fnl_dump.py` writes a level as
  text; `t3d_actors.py <level.t3d> --actor <label>` prints one actor's tuning.
- **Not replicated** (the manual, 14.10): client-side VFX that needs only a transform per interacting actor.

## How the game uses it (`UVLNinja`, `VLNinja.*`)

**The template level, `/Game/FX/ninja/L_NinjaSetups`.** The manual ports a setup by copying it out of a demo level and
pasting it into a level of the game. `Tools/ninja/build_setups.py` does exactly that (in the open editor:
`python Tools/ue_py.py Tools/ninja/build_setups.py 900`) into a level that is never played. On a second-generation
map `UVLNinja` streams that level in beside the map, 300 m under it, and its NinjaLive actors are the **pool**: when an
effect is wanted, an idle container of the right kind is moved to the place and switched on, and one of the
product's particle sources (a Niagara system that writes to its data channel) is played there. When the effect is over,
the container goes back under the map, hidden, its tick off and its simulation paused.

- Nothing of the product is edited, and no asset of it is named in C++: what the level references is cooked with it
  (`/Game/FX` is always cooked).
- A look is retuned in the level (open it in the editor, change a template's Details, save) or in the script's
  table (`SETUPS`: the demo actor it comes from and what is changed on the copy). `vl.Ninja set <kind> <Property>
  <value>` tries a value on the running containers first.
- The count of simulations is bounded by the level's contents and the budget, never by the battle.

| Template (tag `VLNinja.<name>`) | From (demo level `Fire_Smoke_Explosive`) | What | Size, grid | In the pool |
|---|---|---|---|---|
| `Fire` | stage 2, `BonfireSim2` | a flame and its smoke; faces the camera | 4 m, 368² | 4 |
| `Smoke` | stage 6, `BonfireSmoke2`, its smoke volume off, `MI_VLNinja_Smoke` | a column of smoke; faces the camera | 16 m, 384² | 3 |
| `Dust` | the same actor, made to hang and keep its density (`DirectVelocityZ` 0.06, `DensityAccumulation` 0.992, `SimSpeed` 0.7, `ParticleBrushSize` 0.7, `BrushStrength` 0.14), `MI_VLNinja_Dust` | a burst of dust in the air; faces the camera | 10 m, 256² | 3 |
| `GroundDust` | the same actor laid flat (`CameraFacing` off), `MI_VLNinja_GroundDust` | dust rolling out over the ground | 15 m, 384² | 2 |
| `Water` | `Misc/Water_Sparse_Sea_Ship`, `NinjaLive_Area_Water`, made small; its own mesh hidden, never paused | the water round wading troops and boats, drawn by the game's water material | 24 m, 512² | 2 |

Sources (tag `VLNinjaSrc.<name>`): `Fire` = `NS_WriteDataCh_GPU_Bonfire`, `Smoke` = `NS_WriteDataCh_GPU_BonfireSmoke`,
`Burst` = `NS_WriteDataCh_GPU_Source_BurstRadial`, `Puff` = `NS_WriteDataCh_GPU_Source_Burst`. The game plays them
hidden (their sprites are the product's demo aid; only what they write to the data channel is wanted).

The three `MI_VLNinja_*` are the game's instances of the product's `MI_SimOutput_DetailMappedSmoke` (unlit,
translucent). `UVLNinja::Tint` sets their `Color 1` (dense) and `Color 2` (thin) at run time, dimmed at night
(`vl.Ninja.NightDim`), because an unlit material knows nothing of the hour.

**Tried and left** (so nobody tries them again): the demo's `ExplosiveSmokeAirborne` and `ExplosiveSmokeGround`
(stage 16) stay empty once their heterogeneous volume is off and no demo pawn is near, even with
`ComponentActivatedByPawnProximity` and `DisableBlueprint` off. Spawning a NinjaLive actor at run time was not
used either: its component is made by the Blueprint's construction script and reads its tuning at BeginPlay, so a
spawned copy cannot be given a template's values in time. Level-placed actors that are moved are what the product
is built for (its pawn-attached setups).

## Milestone 2: one catapult impact, one burning building (done)

**Catapult impact dust** (`UVLDestruction::StoneHit` -> `UVLNinja::Impact`). Where a stone lands, a `Dust` container
is put over the point and a burst of points is thrown out there (`UVLNinja::Burst`: most of it out over the surface, a
third thrown up). The existing solid fragments stay (`NS_Debris_Burst`'s lumps in the building's colours, the chips,
the clods on open ground): they are the solid part of the same blow. A stone in water throws no dust. The burning
shot's fire is untouched: it is the existing behaviour of an attack that burns.

- **The surface** gives the dust its colour, amount and how long it hangs (`UVLNinjaSettings::Surfaces`): a building
  by its kind (stone: castle, towers, treasury, town hall; thatch: farm, granary; timber: the rest); open ground by
  the name of the material under the point (the terrain's collision is its own faces, so a trace knows the face's
  material): sand, stone, grass, wood, else dirt. **Limit:** the redesign slice's ground is one material
  (`MI_V2Slice_Ground`), so everything there is "dirt".
- **Controls** (Project Settings > Game > Sovereign Realms: FluidNinja, `[/Script/SovereignRealms.VLNinjaSettings]`):
  `ImpactSize`, `ImpactIntensity`, `ImpactSeconds` (9), `ImpactVariation`, a `Dense` / `Thin` colour, `Amount` and
  `Linger` per surface, and the burst itself: `BurstPoints` (60 a frame), `BurstSpeed` (520 cm/s), `BurstSeconds`
  (0.45), `BurstPointSize` (10). The console scales them: `vl.Ninja.Dust.Size`, `.Intensity`, `.Seconds`,
  `.Variation`.

**Building fire and smoke** (`UVLDestruction::StartBurn` / `TickStates` -> `UVLNinja::StartFire`). Gameplay is
untouched: a building smokes below 66 % of its health and burns below 33 %, as before. On a second-generation map the
smoke of its first roof is a `Smoke` container with the `Smoke` source at the roof, and while it burns a `Fire`
container with the `Fire` source at its foot. The flames that creep over the surface, the scorch, the embers and the
fire's one light are the existing ones. When the fire is out or the building falls, the sources stop and the smoke
already in the air is simulated for `SmokeFade` (7 s) more: it thins and drifts off.

- A building that gets no simulation (too far, over the budget) shows its sprite column as before, and asks again
  every two seconds, the nearest buildings first. One whose simulation was taken back (the camera left it out of
  reach, the view changed to the hero's smaller budget, `vl.Ninja.Enable 0`) shows its sprite column again.
- Controls: `SmokeAmount`, `FlameAmount`, `SmokeFade`, `SmokeDense`, `SmokeThin`.

**The budget.** `MaxSims` 8 in the overhead view, `MaxSimsOnFoot` 6 in the hero's views, `KeptForBursts` 2 (fires
never take the last two), `Distance` 260 m; `vl.Ninja.Sims` and `vl.Ninja.Distance` scale them; `vl.Ninja.Enable 0`
puts everything away at once.

**Measured** (`Tools/ninja_probe.py m2`: Lanternwick Falls, the player's town, every building at 25 % health so three
have fluid fires, a stone landing every two seconds; UE 5.9 Development, the editor binary with `-game`, 1672 x 941,
Radeon RX 9070, the frame capped at 60; `vl.Perf`'s smoothed numbers, the median of three readings, the same scene
with `vl.Ninja.Enable` 1, 0 and 1 again):

| View | Simulations | Game thread ms | GPU ms |
|---|---|---|---|
| Overhead, FluidNinja on | 7 (3 fires, 1 dust) | 5.95 / 5.79 | 7.58 / 8.64 |
| Overhead, off (the sprite effects) | 0 | 5.16 | 6.56 |
| On foot, 17 m from the burning farm, on | 6 | 5.73 / 6.96 | 9.66 / 10.78 |
| On foot, off | 0 | 4.71 | 6.54 |

So about **1 to 2 ms of GPU and 0.7 ms of game thread** in the overhead view, and **3 to 4 ms of GPU and 1 to 2 ms
of game thread** on foot close to a fire, for six or seven simulations. The frame stayed at 60 in both.

**Console:** `vl.Ninja` (what is pooled and running, each source's user parameters with the product's defaults),
`vl.Ninja probe` (each running simulation's density read back), `vl.Ninja burst X Y Z [size] [amount] [up share]`,
`vl.Ninja collapse X Y Z [surface]`,
`vl.Ninja show <template> X Y Z [seconds]`, `vl.Ninja src <Fire|Smoke|Burst|Puff> X Y Z [seconds] [scale] [amount]`,
`vl.Ninja srcset <source> <UserParameter> <value>`, `vl.Ninja impact X Y Z [surface] [big]`, `vl.Ninja fire X Y Z`,
`vl.Ninja set <template> <Property> <value>`, `vl.Ninja clear`. With the existing `vl.FX stone X Y Z` and
`vl.FX health 0.25 all` the real paths are driven. `Tools/ninja/session.py` keeps a game open across calls
(`start`, `send`, `shot`, `log`, `quit`).

## Bursts, reuse and fading: three things found the hard way (9 Dec 2026)

Milestone 3's first collapses showed their dust only now and then. `vl.Ninja probe` was written to settle it: it reads
each running simulation's density target back from the GPU (the share of its texels that hold fluid, the densest, the
mean), so "did the effect reach its simulation?" has a number. What it showed, and what was done:

1. **The product's "burst" sources never stop.** `NS_WriteDataCh_GPU_Source_BurstRadial` and `..._Source_Burst` are
   demo emitters that pulse for ever. Played once per impact, each stayed alive and went on feeding whatever
   container was later put near it (one burst: density still arriving 25 s later). **The game no longer plays them.**
   A burst is written by the game itself, straight into the product's data channel
   (`NinjaDataChannel1_Global`: `Position`, `PositionPrevious`, `VelocityAndSize`), for `BurstSeconds`, from
   `FWorldDelegates::OnWorldTickStart` (the channel takes its last writes in the first tick group): a deterministic
   spray of points that slow as they go. The looping sources that are still played (`Fire`, `Smoke`) all have an end:
   `UVLNinja::Source` always registers one.
2. **A container that is put away keeps what it held.** It is only paused. Taken again, the old fluid was still
   there (3 % of its texels, the densest 0.62, before anything was written). `Wake` now calls Niagara's
   `ReinitializeSystem` and clears the component's three render targets: every use starts from nothing
   (probe: 0.0 % before each burst, and the same density from one burst at three different places).
3. **How long dust hangs is `DensityAccumulation`, and it is touchy.** One burst into the 10 m dust container:
   at 1.0 and below the dust is gone in three seconds whatever else is set; at 1.02 it spreads and halves in about
   seven; at 1.04 and above it feeds on itself and fills the container. The templates use **1.02**. The property is
   live: the Blueprint hands it to the simulation as it runs. That is also how a container fades: in its last three
   seconds `UVLNinja` sets it to 0.9, so the fluid thins out by itself and nothing pops off when the container is
   put away (probe: 0.038 -> 0.0003 -> 0 over those seconds).

The Blueprint's own `RePlay`, `Restart Sim` and `Shutdown` were tried for the reset and do not clear the buffers
(and are not callable by name from C++ without arguments in every case). Hiding a source by `SetVisibility(false)`
works and does not stop it writing; `vl.Ninja.SrcHide` switches between the ways (measured: no difference in what
arrives).

## Milestone 3: reusable block-style destruction and collapse dust (done)

**The workflow.** `Tools/fx/building_grid.py` cuts ANY building mesh into chunky fragments on a grid, by rule, with
no table of cuts per building:

1. What falls is the building's masses (a height map in half-metre cells, cells higher than 2.6 m joined, masses of
   at least 14 m2). The rest (yard, fences, crops) is the base.
2. A grid of `--size` metres (2.5 by default: five voxels) is laid over each mass on the half-metre voxel grid, so
   that a cut never splits a face. One cell is one fragment.
3. A fragment of fewer than 120 triangles joins a neighbour.
4. More than `--max` fragments (14): the grid grows by half a metre and the cut is made again. **The count is
   bounded per building**, which is what keeps the simulation small.
5. Where two fragments were one, both get a dark cap over the cut, so that no fragment is an open shell.

Building-specific overrides are a short table (`OVERRIDES`: `size`, `max`, `min_tris`, `min_h`, `min_area`): the
castle (4 m, 16), the towers (3 m), the town hall (3 m). A new building needs no entry.

```sh
Tools/.venv/Scripts/python.exe -I Tools/fx/building_grid.py --src C:/Dev/SovereignRealms --preview   # the glTFs are in the archive checkout (read only)
python Tools/ue_py.py -c "KIND='Grd'; exec(open(r'<abs>/Tools/ue/import_fx_breaks.py').read())" 1800
```

It writes `Saved/FXBreak/<mesh>_Grd<n>.gltf` (and `_GrdBase`), `SourceArt/FX/vfx/Break/<mesh>.grid.json` (kept in git)
and, with `--preview`, a picture of the fragments in colours. The import makes `/Game/FX/vfx/Break/<mesh>_Grd*`
(188 assets for the 14 building meshes). What came out: 9 to 14 fragments a building on a 3 to 6 m grid.
`building_breaks.py`'s hand-placed sections (2 to 4 a building) are untouched: the first-generation maps use them, and
they are the fallback.

**At run time** (`UVLDestruction::BeginCollapse`, second-generation maps only, `vl.FX.Break.Grid`):

- Each fragment is a rigid body (Chaos) with a box, from the same pool of actors as the sections. The box is 80 % of
  the fragment and slides easily (a physical material of little friction): a stack of full-size boxes let go
  together just stands. The foot of the building is kicked out along the ground and what is over it comes down
  turning.
- **Budget:** `vl.FX.Break.Grid.MaxBodies` (44 fragments at once), `vl.FX.Break.MaxCollapses` (5 buildings),
  `vl.FX.Break.Distance` (300 m). A building that would go over it falls in its few sections instead, or slumps
  as before. `vl.FX.Break.Grid.Push` scales the push.
- **Rubble, navigation and cleanup.** Fragments strike the ground, the other buildings and each other, never a
  unit, an arrow or the camera. They lie as rubble until `vl.FX.Break.Grid.Seconds` (3.0 s), then let go of the
  ground and fall through it (never stopped in the air), and their actors go back to the pool. The battle gives the
  footprint back to the troops 0.6 s after that (`UVLDestruction::CollapseSeconds`: 3.6 s instead of the old
  2.6 s, by the map and the building's mesh alone, so every machine of a match agrees). Checked: six swordsmen
  ordered onto a fallen tower's place walk onto it.
- **Collapse dust** (`UVLNinja::Collapse`): a `GroundDust` container at the building's foot with a burst from the
  middle of each wall, and a `Dust` container over the rubble with a burst thrown up, in the colour of what the
  building is made of. **Debris dust** (`UVLNinja::Debris`): a fragment that strikes the ground (it was falling
  fast and now it is not) throws a small burst into the dust that is already simulated there, at most
  `DebrisPerSecond` (10). A collapse that gets no simulation shows the sprite bursts as before.
- Controls: `CollapseAmount`, `CollapseSeconds` (12), `DebrisAmount`, `DebrisPerSecond`.

**Measured** (`Tools/ninja_probe.py m3`: Lanternwick Falls' Test World, four of the enemy's buildings falling at
once; `vl.FX`'s own account of the fall; no picture is taken while it is measured):

| | Calm GPU ms | Frame while they fell, ms (average) | Worst frame in the first 2.3 s | Bodies |
|---|---|---|---|---|
| Overhead, grid fragments + FluidNinja dust | 4.88 | 20.2 | 31.7 | 36 |
| Overhead, sections + sprite dust (as before) | 4.66 | 17.6 | 48.8 | 12 |
| On foot, grid fragments + FluidNinja dust | 7.76 | 18.0 | 22.5 | 41 |
| On foot, sections + sprite dust (as before) | 7.66 | 17.2 | 17.0 | 11 |

The frame is capped at 60 (16.7 ms), so the averages are the cap plus what the fall adds: **about 2.6 ms a frame more
than before in the overhead view and under 1 ms on foot**, for three times the bodies. The one long frame of every
run (about 150 ms, at the moment the footprints are given back) is the battle re-reading the path grid, as before
this work.

**Limits.** Seen from the overview at midday the collapse's dust is thin against bright grass (it was tuned down
to stay out of the way of the troops). The fragments' source meshes (glTF) of thirteen buildings are only in the
archived 5.8 checkout (`C:\Dev\SovereignRealms\SourceArt\Meshes`, read with `--src`); the catapult tower's is
in this one.

## Milestone 4: shoreline wading, rivers, waterfalls, boats (done; boats by numbers only)

**What draws the water is unchanged**: the second generation's own surface (`M_W2_Water`, a Water System body on the
plan's water mesh: `WATER_GEN2.md`), the inexpensive animated surface of the open water. FluidNinja simulates only
small areas of it, and what it simulates is shown **through that same material**, so there is no second water and no
seam.

- **The simulation** is the `Water` template: 24 m, 512 x 512, flat on the water, its own mesh hidden. `UVLNinja::TickWater`
  keeps at most `MaxWaterSims` (2: the material has two places) of them where something disturbs the water near the
  camera, the nearest first. A simulation follows what it holds (its middle goes to theirs at up to 9 m/s; the
  product keeps the fluid where it is in the world while its container moves), several disturbers within 17 m share
  one, and one that holds nothing for `WaterLinger` (4 s) fades and is put away.
- **What disturbs it**, as points written to the data channel every frame (`UVLNinja::Point`: where it is, where it was
  a frame ago, its size to the brush): a **wading unit** on the move (water over its feet, as deep as wading goes;
  within `WadeDistance` 60 m), and a **boat under way** (its stem, both beams and its stern; within `BoatDistance`
  170 m; a ship's way is taken from where it was a frame ago, since the fleet moves it, not a movement component).
- **How it shows**: `M_W2_Water` got a second kind of simulation place (`SimKind` 1; `Tools/ue59/water2_materials.py`).
  Inside a round patch that fades to nothing over its outer two thirds, the simulation's density is foam (broken into
  the lace's threads, so a wake is foam and not a white sheet) and the surface tilts along its gradient
  (`NinjaFoam` 1.4, `NinjaSlope` 1.6, `NinjaTexel`). The patch's place is the Blueprint's own `SimulationPosition`.
  Niagara Fluids' old patch (`vl.Water2.Fluids`, the hard-edged blue square) stands down where FluidNinja's water runs.
- **Distant boats and troops** keep what they had: `UVLWaterFX`'s particle wakes and bow spray, `UVLWaterGen2`'s
  ripples and splashes. Nothing of those was changed.
- **Waterfalls**: a great fall (4 m and more) within `FallMistDistance` (140 m) of the camera has a standing cloud of
  fluid mist at its foot: a `Smoke` container with the `Smoke` source, in the mist's colours (`MistDense`,
  `MistThin`), one at a time, the nearest. The spray and foam particles of every fall are as before.
- **Wading and its limit are the game's own rules, untouched** (the `wading` work of 9 Dec): the path grid has a
  floor only under water up to `vl.Wade.Depth` (85 cm), and none under deeper water, so a unit cannot be routed or
  walk there; the boundary is the bed's own shape along the shore. Boats use the fleet's chart of open water and
  know nothing of the wading depth. FluidNinja adds looks only: no buoyancy, no swimming.
- Controls: `MaxWaterSims`, `WadeDistance`, `BoatDistance`, `WaterStrength`, `WadePointSize`, `BoatPointSize`,
  `WaterLinger`, `FallMistDistance`, `MistDense`, `MistThin`; `vl.Ninja.Water 0|1`, `vl.Ninja.Water.Strength`.

**Checked** (`Tools/ninja_probe.py m4`, and by hand with `Tools/ninja/session.py`):

| What | Result |
|---|---|
| A platoon of twelve wading the west arm's ford, Lanternwick Falls | A simulation starts under them, follows them across (probe: its container at X -12407, then -11547), holds their wakes (6.4 % of its texels, the densest 0.99) and is let go after they leave. In the picture: foam trails behind each man, no patch edge |
| The wading limit, the lake's shore | The grid: dry to Y -13000, 25 cm of water with a floor at -13200, no floor from -13300 on. Six archers ordered to a point in the deep stop at the shore: three stand in 23 cm of water, none deeper |
| The great fall | A swirl of mist at its foot with the simulation on (7.6 % of its texels, the densest 0.95), the particles alone with it off |
| Boats | **No second-generation map has a harbour** (`vl.Harbour list`: none on Lanternwick Falls and Highcliff Reach), so no boat sails there. Verified on Haven Sound's Test World with the test switch `vl.Ninja.AnyMap 1`: three ships under way, the two simulations (the cap) took them, followed them, held their wakes (5 to 14 % of their texels, the densest 0.99), faded when the ships stopped, and a ship that sailed off got the next free one. **Not seen**: Haven Sound's water is the old material, which shows no simulation |

**Measured** (the same run; the frame capped at 60; `vl.Perf`, the median of four readings while the platoon wades):

| View | FluidNinja water | Game thread ms | GPU ms |
|---|---|---|---|
| Overhead over the ford | on / off / on | 7.08 / 6.18 / 7.02 | 4.50 / 4.57 / 5.52 |
| On foot at the bank | on / off / on | 6.83 / 6.15 / 6.49 | 9.32 / 9.37 / 9.20 |
| At the great fall, mist | on / off | 4.87 / 5.14 | 6.93 / 6.68 |

So one water simulation is **under 1 ms of GPU and about 0.5 to 0.9 ms of game thread** (the Blueprint's tick and
the points), and the fall's mist a quarter of a millisecond.

## Decisions

- **No Heterogeneous Volumes** (cost, the SM5 compiler crash above, and they need Lumen translucency). Smoke, dust and
  fire use camera-facing or ground simulations with surface output materials.
- **The product folder is never edited.** Game-side assets live in `/Game/FX/ninja`.
- **The Chaos Vehicles plugin stays off.**
