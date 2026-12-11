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
| 3. Reusable building destruction, collapse dust | **done** (9 Dec 2026); since 10 Dec the fragments fall as a Chaos Geometry Collection (see "Destruction on FluidNinja's destructibles logic") |
| 4. Shoreline wading, rivers, waterfalls, boats | **done** (9 Dec 2026); boats verified by numbers only: no second-generation map has a harbour |
| 5. Extend across applicable content; battle and water validation; packaged build | **done** (10 Dec 2026): both maps, the battle validation; the water validation is milestone 4's; see "Milestone 5" |
| Later asks: FluidNinja waterfalls, spectacular fire, light from the fire, the catapult's fire ball, destructibles | **built** (10 Dec 2026); the owner tests the look: "What to test, and how to trigger it" |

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
- **Waterfalls** (as first built; since 10 Dec each great fall has a whole FluidNinja setup, see "Waterfalls" below):
  a great fall (4 m and more) within `FallMistDistance` (140 m) of the camera has a standing cloud of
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

## Waterfalls: a FluidNinja setup at each great fall (10 Dec 2026)

The owner, 9 Dec: "waterfalls must use FluidNinja too ... the fall itself, its plunge pool, the mist and spray, and the
churn where it hits the river. Keep the existing Niagara fall systems only as the cheap distant fallback."

- `UVLWaterGen2::ListFalls()` gives every great fall of the map (`FVLFall`: its foot, the way it faces, its height and
  width). `UVLNinja::TickWater` chooses, twice a second, the falls nearest the camera within `FallMistDistance`
  (150 m): `MaxFalls` (2) in the overhead view, `MaxFallsOnFoot` (1) on foot. Each chosen fall gets a **setup**
  (`FFallSetup`): `FallFace`, the falling sheet (the product's river demo `Waterfall1base`, 16 x 8 x 4 m, stood on the
  face); `FallPool`, the churn on the plunge pool and where it meets the river (`Waterfall1splashbottom`, 12 x 8 x 2 m,
  flat at the foot); and the mist, a `Smoke` container in the mist's colours. The game feeds them points every frame
  along the crest (falling) and along the foot (thrown out and up), `FallAmount` scaling how many.
- Both water containers show through `MI_VLNinja_FallWater` (white water; the product's own `MI_Waterfall2` read as a
  dark pane over our water).
- **The Niagara fall systems are the distant fallback**: `UVLWaterGen2` leaves a fall's own particle sheet and foam off
  while `UVLNinja::HasFall(foot)` is true, and shows them again when the setup is let go (out of reach, over the
  budget, `vl.Ninja.Water 0`). A setup's two or three simulations come out of the same shared budget as everything
  else, so near a fall fewer are left for fires.
- **Not confirmed by eye after the material change.** The setups start and run (the smoke run: "falls with a setup 2
  now (2 started)", their probes hold fluid), but the last picture taken of the great fall was of fogged ground. On
  the owner's list below.

## Fire: the blaze, a shot's trail, the fireball, embers and light (9 and 10 Dec 2026)

The owner's picture (`References/FluidNinja/fire_reference.png`) is the specification for battle and destruction
fire: big rolling flames with bright cores, a flame trailing off a burning shot, fire streaming off the falling pieces
of a burning building, heavy embers. Torches are untouched (one coherent flame, no trail). Impacts that are not fire
stay dust only.

- **The `Blaze` template** (the product's `BonfireSim2`, 12 m, 512 x 512, facing the camera; six pooled). Whatever
  points are written inside it burn. `ParticleBrushSize` 3.5, `BrushStrength` 0.32, `DensityAccumulation` 1.0.
  (`BrushStrength` 0.6 burnt out to a white ball; it is live, `vl.Ninja set Blaze BrushStrength <x>` tries a value on
  the running blazes.)
- **A burning building is one simulation**: its blaze. Every burning place on it (the game's existing patches of
  flame) feeds the blaze three points a frame (`UVLDestruction::TickPatches`), so the flames stand as wide as the
  fire and roll together. Its dark smoke over the flames is the sprite column as before (it costs nothing of the
  budget). A building that only smokes has the fluid `Smoke` column as in milestone 2. Before this a burning building
  took two simulations and the budget ran out at two or three buildings.
- **Who gets the fluid**: fires are refused over the budget (and burn in sprites, asking again every 2 s). A fire a
  good deal nearer the camera (1.35 times) than the farthest one that has a simulation or a blaze takes its place.
- **A burning shot** (catapult and Catapult Tower; `VLCatapult.cpp` calls into `UVLNinja`): in flight
  `UVLNinja::Trail` moves a blaze with the ball and feeds it eight points a frame; the product keeps fluid where it
  is in the world, so what was fed a moment ago stays behind as the trailing flame. `MaxTrails` (2) at once; farther
  shots keep the old sprite fire. On impact `UVLNinja::Fireball`: a burst of fire thrown up out of the point, burning
  on for half of `FireballSeconds` (5). At the throw `UVLNinja::Flash`: a brief warm glow at the arm (0.7 s).
  The catapult's older Niagara Fluids fire ball (`vl.Catapult.Fluids`) was left as it is.
- **A burning shot breaks apart into red fire dust** (the owner, 10 Dec 2026; `UVLSiege::Shatter`, README: *The shot
  breaks apart*). `UVLNinja::FireDust` after the stone's own `Impact`: the `Dust` simulation of that blow is tinted
  the fire's red where it is dense (0.46, 0.055, 0.012) and a dark red-brown where it thins (0.20, 0.05,
  0.03; inside the screen's range, as the output adds up where the dust is dense), whether the simulation was just started or joined (the stone's own dust is in it and takes the colour),
  and two more bursts are written into it: most of it out low over the surface (up share 0.16), a smaller bloom up
  through the middle fed for 0.3 s. It lasts three quarters of an impact's time. The shot's burning pieces
  (`UVLSiege`'s own, not Chaos bodies) each feed a point a frame for their first 1.6 s, so fire streams off them
  wherever they are inside the fireball's blaze. Over the budget there is no fluid dust and the Niagara burst
  (`NS_Cat_Shatter`), which is on every map, stands alone. `vl.Ninja firedust X Y Z [big]` is the dust by itself.
- **A burning building that falls** keeps its own blaze through the fall (`UVLNinja::HoldFlame`), the blaze goes down
  with the middle of its pieces (`MoveSim`), and every piece feeds it two points a frame where it is: fire off the
  pieces in the air and on the ground, for `FireballSeconds`.
- **Embers**: every blaze that burns has `NS_Blaze_Embers` over it (a new recipe in `Tools/fx/build_fx_library.py`:
  34 sparks and 24 embers a second, thrown high and wide), at most `MaxEmbers` (4) at once, moved with the blaze and
  stopped as it dies down. They are Niagara sprites, not driven by the fluid's velocity.
- **Light comes from the fire** ("the ambient lighting comes from the fluid effects"). LIVE-2 has no light output of
  its own (its output is an unlit emissive material), so the game's pooled fire lights (`UVLFX`, `vl.FX.FireLights`
  16) are **driven by the fire**: a building's light sits over the middle of its burning places and grows with how
  many burn; a trail's light goes with the ball; a fireball's and a falling building's flare up and settle to the glow
  of what burns on; all die down with the blaze's fade. `MaxFluidLights` (4) caps the ones that are not a building's
  own. Hue **(1, 0.66, 0.36)** and 1.35 times the usual strength: `vl.DN.Set FluidFireG | FluidFireB | FluidFireLight`.
  The troops' sun and moon rim light is untouched. On water the lights give highlights; the flames themselves are
  translucent and appear in the water only where its screen-space reflection catches them (not looked at).
  **Cost**: not measured on its own; it is inside the battle numbers below (the lights are the existing pooled ones,
  no new kind).
- **A found fault**: a burning fire's containers were kept at 2 s of life, which is inside the 3 s fade, so every
  fire ran in its fade-out (`DensityAccumulation` 0.9) the whole time. They are now kept above it.

Seen (dusk and day, Lanternwick Falls, overhead): the castle and a farm in a rolling blaze; a burning farm falling in
a ball of fire with a flare on the ground; a catapult's ball trailing a long flame from the throw, with the glow at the
arm. The falling building's fire was toned down once after that (fewer, smaller points) and not looked at again.

## Destruction on FluidNinja's destructibles logic (10 Dec 2026)

The owner, 9 Dec: base the breaking on FluidNinja's own destructibles logic; then, 10 Dec: the notes are intent, take
the better route where there is one and record why.

### How the product does it (studied in the demo and the engine source)

The demo is `Fire_Smoke_Explosive`, Stage 16 "Explosive Block" (and `Sand_Destructibles`, `Misc/Destructibles_as_*`):

- **The destructible**: a `GeometryCollectionActor` (`FracturedMesh_136chunks`, fractured ahead of time in the Fracture
  editor, `MaxClusterLevel` 10), with **Notify Breaks, Collisions and Trailing on**, tagged `GeometryCollection`. A
  radial force breaks it.
- **Two ways a NinjaLive container reads it** (the tooltips: "set up one method exclusively"):
  1. **As a field**: `EnableGeometryCollection...` + `GetGeometryCollectionFromTaggedActor`. Niagara's Geometry
     Collection data interface (`User.GeometryCollectionActor`) gives the chunks' shapes as an SDF. One collection per
     simulation area; it is dropped `StopReadingActiveGeoCollectionAfterNSeconds` (3) after it breaks and the next is
     picked up; a placeholder collection is fed in afterwards to stop a memory leak in the engine's reader. The demo's
     airborne smoke (`ExplosiveSmokeAirborne`, 10 x 10 x 3 m, facing the camera) does this.
  2. **As points**: `DestructiblePointReaderEnabled` (on by default) -> `Painter.DestructiblePointReaderEnabled`;
     Niagara's Chaos Destruction data interface (`User.TrackedDestructiblesChaos`, source **Trailing**, sorted by mass,
     50 entries) gives each moving chunk's position and velocity, painted as brush strokes scaled by
     `DestructibleBrushSize`. No tagging: every chunk in the volume. The demo's ground smoke (`ExplosiveSmokeGround`,
     15 x 15 x 1 m, flat) does this.
- **What the engine's reader accepts** (`NiagaraDataInterfaceChaosDestruction::HandleTrailingEvents`): the solver's
  trailing data, but only of a body that belongs to a **Geometry Collection component with Notify Trailing on and a
  physical material**, moving faster than 50 cm/s. Plain rigid bodies are ignored: the milestone-3 fragments (boxes)
  could never feed it. Tested: a whole tower falling in boxes through a container that had nothing else: 0.0 % fluid.

### What was built

- **The fracture stays ahead of time and by rule** (`Tools/fx/building_grid.py`, milestone 3): cells on the 0.5 m block
  grid, the chunk size and per-building overrides in the tool, 9 to 14 fragments a building. Not Voronoi, and not at
  run time: block-aligned pieces, the same on every machine, no cost when a building falls.
- **Each building's fragments are one Chaos Geometry Collection**: `/Game/FX/vfx/Break/GC_<mesh>` (14 of them), made by
  the editor command **`vl.FX.Break.Collections`** (`VLDestruction.cpp`, editor only): a piece per fragment in the
  fragments' order under one root, a box for each piece's collision (20 % smaller than the piece, so they drop and
  turn instead of standing as a wall). Run it again whenever the fragments are rebuilt.
- **At run time** (`UVLDestruction::BeginCollapse`, where FluidNinja runs and `vl.FX.Break.Chaos` is 1): the building
  is hidden and its collection stands in its place in the building's own materials, with Notify Breaks, Collisions and
  Trailing on and the rubble's physical material; `CrumbleActiveClusters` lets Chaos break it; a moment later each
  piece gets its push (the foot kicked out, the top turning over). The pieces lie as rubble until
  `vl.FX.Break.Grid.Seconds` (3.0), then let go of the ground and go under, and the actor is destroyed. What does not
  fall (`_GrdBase`) sinks as before. Each map makes and breaks one collection out of sight as it loads its first,
  because the first use cost a frame of half a second (after: the first fall's worst frame 26 ms).
- **The chunks into the simulations**: `UVLDestruction::TickRubbles` reads every piece's place each frame and writes it
  to FluidNinja's point input (the data channel): a moving piece trails dust in the `Dust` and `GroundDust` containers
  at the fall, throws up a burst where it strikes the ground (`UVLNinja::Debris`), and feeds the blaze if the building
  burned.
- **Gameplay is the server's as before**: the building's death, its footprint and when the troops get it back
  (`CollapseSeconds`, the same on every machine) are `UVLBattle`'s. The collection is each machine's own picture of
  it and is not replicated. The trigger, the damage and burn states and the Catapult Tower's sections are unchanged.
- **Caps**: a building's pieces count against `vl.FX.Break.Grid.MaxBodies` (44); beyond `vl.FX.Break.Distance` a
  building slumps without pieces. `vl.FX.Break.Chaos 0` (or a map where FluidNinja is off) gives milestone 3's boxes;
  `vl.FX.Break.Grid 0` the old few sections.

### Where the demo's logic did not fit, and what was kept

**FluidNinja's own Chaos reader paints nothing from our collections**, and the reason was not found. What is known:
the containers have the point reader on and both their Chaos interfaces in Trailing mode (`vl.Ninja probe` prints
them); our collection meets everything the engine's reader asks for; the solver hands out the trailing data
(`vl.Ninja probe`: 432 to 504 entries every 0.7 s during a fall, every one a Geometry Collection's); and a container
fed by nothing else stayed at 0.0 % through a castle's whole fall. The product's Niagara graph could not be read
further. It may be 5.9 (the manual names 5.6 to 5.8; the demo's Stage 16 was not run on 5.9), or the pooled, moved
containers. The reader is left on (it costs nothing and will add to the picture if it starts to work), and the
**chunk-to-simulation feeding is done by the game through the product's other point input**, the same data (each
chunk's position and velocity, every frame) by another door. The field method was not used: one collection per
simulation area and a known leak, against several buildings falling at once.

## Milestone 5: the second-generation maps, validation, the packaged build

- Everything above is keyed on `VLMaps::IsSecondGen` and so runs on Lanternwick Falls, Highcliff Reach and the Quarry
  Look Test, and nowhere else (an old map logs "ninja: off: not a second-generation map").
- **Battle validation** (`Tools/ninja_probe.py battle --map valley2 | highcliff`; the map's Test World, the enemy's
  town of 24 buildings burning, a catapult's stone every 1.5 s, two buildings falling, in the overhead view and on
  foot; `vl.Perf`, FluidNinja on / off / on again; Radeon RX 9070, a 1672 x 941 window; run with the Geometry
  Collections and one blaze a building, before the falling fire was toned down):

| Map, view | Frame ms on / off / on | GPU ms on / off / on |
|---|---|---|
| Lanternwick Falls, overhead | 21.4 / 18.5 / 19.5 | 5.7 / 5.3 / 6.6 |
| Lanternwick Falls, on foot | 32.2 / 28.9 / 31.5 | 20.3 / 19.1 / 21.0 |
| Highcliff Reach, overhead | 22.6 / 17.7 / 18.5 | 7.2 / 4.6 / 4.9 |
| Highcliff Reach, on foot | 18.0 / 17.0 / 18.2 | 5.8 / 4.7 / 5.3 |

  So a full battle's FluidNinja is 1 to 5 ms of frame overhead and 1 to 3 ms on foot (the first "on" reading of each
  set includes the effects starting). The Lanternwick on-foot view is heavy with or without it. Navigation and cleanup:
  the footprints came back and no rubble was left (`vl.FX`: 0 falling, 0 sinking at the end); no errors or ensures in
  the logs.
- **Water validation**: milestone 4's table. Not run again alongside combat (the owner, 10 Dec: keep testing
  conservative).
- **Multiplayer**: run on 9 Dec with a host and a joining game, before the Geometry Collections (fires 4 of 4, dust 4
  of 4, grid collapses 3 of 3 reproduced in the joining game from the host's events, no errors). Not run again since;
  what changed is cosmetic and local to each machine.
- **Smoke run** (10 Dec, Lanternwick Falls, the editor binary with `-game`): a stone, a fireball, a tower falling, the
  town burning, a catapult's burning shot, the great fall in reach. No error, no ensure. The first fall's worst frame
  25.8 ms.

- **The packaged build** (10 Dec; `sr_build59.ps1 -Root C:\Dev\SRW-ue59 -Package Development`, `VLOnlineKeys.h`
  present, so it is online-ready): `Builds\Windows\SovereignRealms-Development`, 6.22 GB (2.52 GB before FluidNinja:
  the product's content, and 226 MB of collections). **The first package had no FluidNinja at all**: a level is only
  cooked if it is in `MapsToCook` (`/Game/FX` being always cooked covers its assets, not its level), so the template
  level was missing and the game said so and ran without. `/Game/FX/ninja/L_NinjaSetups` is now in `MapsToCook`
  (`Config/DefaultGame.ini`). Checked in the packaged game on Lanternwick Falls: the template level in, 25 containers
  pooled, two buildings in a blaze, a burning tower falling in its pieces (in the building's own materials) with fire
  off them and dust at its foot, two falls with a setup, no error and no ensure in its log.

## What to test, and how to trigger it

Maps: **Lanternwick Falls** and **Highcliff Reach** (their Test Worlds have both towns built out and the dev panel).
Console, in the game: `vl.Ninja` prints what runs (containers, fires, trails, falls, lights); `vl.Ninja.Enable 0 | 1`
switches all of it off and on for a comparison. From a shell, `Tools/ninja/session.py start valley2 | highcliff`
keeps a game open and `send "<console line>"`, `view`, `shot <name>` drive it.

| Look at | How |
|---|---|
| Impact dust, by surface | `vl.FX stone X Y Z` (a catapult's stone strikes there), or a catapult: `vl.SpawnUnit Catapult 1`, `vl.Catapult fire X Y` |
| A burning building | `vl.FX health 0.04 mine` (or `enemy`, `all`); flames after about 10 s. Builders repair, so look soon. `vl.FX list` gives every building's place |
| Fire light and its hue | The same at dusk or night: `vl.Time dusk`, `vl.Time scale 0` holds the clock. `vl.DN.Set FluidFireG 0.66`, `FluidFireB 0.36`, `FluidFireLight 1.35` |
| A catapult's fire ball | `vl.SpawnUnit Catapult 1`, `vl.Catapult fire X Y` some 40 m off; `slomo 0.15` to watch the trail, the glow at the arm and the impact. `vl.Ninja fireball X Y Z` is the impact alone. `vl.Catapult land X Y Z [big]` is a whole shot landing, seen only: the fireball, the pieces, the red fire dust, the flash (`big` 1: a catapult's; else the tower's boulder) |
| A building falling | `vl.FX collapse 1 mine X Y` (never a castle). `vl.FX.Break.Chaos 0` for the boxes, `vl.FX.Break.Grid 0` for the old sections, to compare |
| A burning building falling | Set it burning as above, wait for flames, then collapse it |
| Embers | Any blaze, from close (the on-foot view, key V) |
| Wading | Order troops through a ford (Lanternwick's west arm): foam trails behind each man; `vl.Ninja.Water 0` for the particles alone |
| The wading limit | Order troops into deep water: they stop at the shore. `vl.Wade.Info X Y` |
| Waterfalls | Go within 150 m of Lanternwick's great fall, overhead and on foot: the sheet on the face, the churn on the pool, the mist. `vl.Ninja.Water 0` shows the Niagara fallback |
| Boats | No second-generation map has a harbour. On Haven Sound's Test World `vl.Ninja.AnyMap 1` before the map opens runs the simulations, but that map's water shows nothing of them |
| Both cameras | Tab / `vl.HeroOrder mode on` is the overhead view (8 simulations), V first person (6) |
| Multiplayer | Host and join on a second-generation map; burn and destroy buildings on the host; `vl.Ninja` and `vl.FX` in each game count the same fires, dust and falls |
| Readability | Units and health bars near a blaze and in collapse dust, in both cameras |

## Tuning controls

- **Project Settings > Game > VL Ninja** (`UVLNinjaSettings`, `DefaultGame.ini`): the budget (`MaxSims` 8,
  `MaxSimsOnFoot` 6, `KeptForBursts` 2, `Distance` 260 m); dust (`ImpactSize`, `ImpactIntensity`, `ImpactSeconds`,
  `ImpactVariation`, the six `Surfaces` with their colours, amount and linger, `BurstPoints`, `BurstSpeed`,
  `BurstPointSize`, `CollapseAmount`, `CollapseSeconds`, `DebrisAmount`, `DebrisPerSecond`); fire (`SmokeAmount`,
  `FlameAmount`, `BlazeAmount`, `FlamePointSize`, `SmokeFade`, `SmokeDense`, `SmokeThin`, `MaxTrails`,
  `FireballSeconds`, `MaxFluidLights`, `MaxEmbers`); water (`MaxWaterSims`, `WadeDistance`, `BoatDistance`,
  `WaterStrength`, `WadePointSize`, `BoatPointSize`, `WaterLinger`, `FallMistDistance`, `MaxFalls`, `MaxFallsOnFoot`,
  `FallAmount`, `MistDense`, `MistThin`).
- **Console variables**: `vl.Ninja.Enable`, `vl.Ninja.Sims` (scales the budget), `vl.Ninja.Distance` (scales the
  reach), `vl.Ninja.Dust.Size | .Intensity | .Seconds | .Variation`, `vl.Ninja.NightDim`, `vl.Ninja.Water`,
  `vl.Ninja.Water.Strength`, `vl.FX.Break.Chaos`, `vl.FX.Break.Grid`, `vl.FX.Break.Grid.MaxBodies | .Push | .Seconds`,
  `vl.FX.Break.Distance`, `vl.FX.FireLights`, `vl.DN.Set FluidFireG | FluidFireB | FluidFireLight`.
- **The templates' own numbers** (resolution, size, brush size and strength, persistence, pool sizes):
  `Tools/ninja/build_setups.py`, then the template level is rebuilt with the editor open. `vl.Ninja set <template>
  <property> <value>` tries a number on the running containers first.
- **The fracture**: `Tools/fx/building_grid.py` (cell size, per-building overrides, the cap of fragments), then
  `Tools/ue/import_fx_breaks.py`, then `vl.FX.Break.Collections` in the editor.

## 10 Dec 2026, after the owner's first test: the water, the shore, lamps, grass

- **The water did not react to the hero**: a regression of 9 Dec. A water simulation woken for the first time was not
  initialised again (only "dirty" ones were) and kept its plane 300 m under the map, so it took no point. Fixed
  (`UVLNinja::Wake`: a simulation that lies on the ground is initialised again at every new height); the hero's way is
  also read from where he was a frame ago; three points a wader; the wake shows plainly in `M_W2_Water`.
  `Docs/UE59/WATER_GEN2.md`, "10 Dec 2026", has the whole of it with the river's continuous surface, the shore's taper,
  the wash, the wet sand and the light on the bed.
- **"Light Functions Atlas: 25 light(s) will skip light functions"**: the redesign's lanterns each had a flicker light
  function of their own (an instance a lamp, for its phase), some forty of them against an atlas of sixteen. The game
  now takes the function off every lamp it adopts and lays the same flicker on the lamp's strength itself, for the
  lamps within 90 m of the camera (`UVLDayNight::TickLamps`, `vl.DN.Set LampFlicker`). Only the sun's cloud shadows
  are a light function now.
- **Grass on building ground** (Lanternwick Falls' slice, Highcliff Reach): the dressing kept everything off the
  bases' building ground; now only stones and shrubs do (`rddress.scatter`'s `allow_soft`). Shrubs cast no shadow and
  have a low ragged skirt of leaves at the foot (`rdassets.build_bush`; Highcliff's `NO_SHADOW`, a group of their own
  in the slice).
- A build break left by another commit of the day was fixed on the way (two console commands named `CmdMode` in one
  unity file: `VLGraphics.cpp`'s is `CmdGfxMode`).

## 10 Dec 2026, later: the water shaded as the demo's, walking the beach

The owner: "I still don't see the water looking like it does in the demo. Are we using the same patch or the same
mesh for the water?" No: the demo's water is its own material (`MF_NinjaOutput_BaseFunction_WATER` in
`M_NinjaOutput_BaseMaterial_SURFACE`, Single Layer Water) on its own planes; ours is `M_W2_Water` on the plan's mesh.
What was done, the comparison with the demo and where it still differs: `Docs/UE59/WATER_GEN2.md`, "third pass".
In short, for this file:

- `M_W2_Water` now reads the product's textures directly: `T_foam2` (every foam), `T_Caustics_Animated_02_VolumeTexture`
  (the light on the bed), and two wave maps made from `T_sandheight1b` and `T_CrumpleMega`
  (`Tools/ue59/water2_waves.py`). An update of the product that renames them needs the material built again.
- The product is still never edited, and still only simulates: no simulation was added, the budget is as it was.
- New tools to read the product: `Tools/ninja/fnl_matdump.py` (an instance's parameters up its parents, a material's
  or a function's graph as text, textures as .png), `t3d_graph.py` (that graph: what feeds what), `demo_session.py`
  (a demo level of the test copy kept running: a free camera, the demo's character walked by command, pictures).
- `UVLNinja::TickWater`: a unit on the wash's sand disturbs the water (`ShoreStep`, `ShoreStepDistance`); the shore's
  lapping is taken round the played hero's feet and a simulation's middle is its waders'.

## 11 Dec: characters in the water as the demo

The owner, playing Baal-Perazim: "The water doesn't splash, move around, and react to the character like it does in
the Fluid Ninja demo." Then: "use Fluid Ninja's library for making the water interactable and splash like it does in
the demo ... you shouldn't have to programmatically recreate it", and: Baal-Perazim only, the other maps exactly as
they are.

**What was wrong on Baal-Perazim (the diagnosis).** The map is Gen 2 and wades (`perazim`, `bWade`), its water body
and sheet are as the Ninja code expects (`vl.Water`: 1 sheet, 2 Water System bodies; `vl.Water2Info`: on). But:

1. **The template level could come in too late and was then dropped for the whole match.** `UVLNinja::Tick` gave up
   after 60 s ("the template level did not come in within a minute: no FluidNinja effects"). On Baal-Perazim, a large
   map whose shaders and assets were still coming in, that happened in the first test run and in two of the map
   agents' runs (`Saved/Logs/maprefresh_lead_perazim.log`, `maprefresh_p2c_perazim.log`): **no FluidNinja at all**, the
   water reacting only with the old particle rings. On the DemoWaterMaps it is now waited for as long as it takes
   (looked for once a second after the first minute; logged when it comes).
2. **Where it did run, it was not the demo's setup.** The waders' water was the ship demo's sea made small, fed only by
   three points per wader that the game wrote; no splash system, no bubbles.
3. **The product's own interaction could not see our units**: AVLKing turns its capsule's overlap events off (nothing
   listened, and it costs every move a query), and a NinjaLive actor finds who disturbs it by those overlaps.

**What was built (glue only; the product's setups as they are).**

- **The template level** (`Tools/ninja/build_setups.py`, ue59 c943bbed and the whitewater donor commit) holds three
  new things copied whole out of the product's demos:
  - `WadeArea`: `NinjaLive_Area_Water` of `Water_Sparse_Sea_Quiet` (the demo's character-in-the-sea), **with its two
    sim-driven systems** `NS_WaterSplash_Area` and `NS_WaterBubbles_Area`. 24 m at 512^2 (80 m at 2048^2 in the demo).
  - `Wade`: `NinjaLive_Niagara` of the same level, the 20 m splash the demo parents to its character, with
    `NS_WaterSplash_Local`.
  - `VLNinjaFx.Whitewater`: a donor, `NinjaLive_Water_100m` of `Water_Dense_Sea` (the beach the owner walked). Only its
    `SurfaceAlignedParticles` "whitewater" component is used: copied with all the demo's settings onto each WadeArea
    as it wakes; the donor is switched off when the level comes in (its sim is 32^2 meanwhile).
  - Changed on the copies, and why: the height field, the distance-field reader and the fixed sim Z are off (they read
    the demo's Landscape; our ground is static blocks, our water a Water System body at the plan's levels).
- **`UVLNinja` (C++, branch `wt59/waterfx`)**, on the maps in `UVLNinjaSettings::DemoWaterMaps` (default `perazim`):
  - the waders' water is `WadeArea` instead of `Water` (same budget: `MaxWaterSims` 2, the same places in
    `M_W2_Water`, which reads its velocity/density target as before: **no shared material changed**);
  - **waders are registered as the demo's character is** (`RegisterWaders`): the played hero first, then the nearest
    waders within `WadeDistance`, at most `MaxInteractingWaders` (24), have overlap events on while they wade, so the
    product's own interaction volume finds them and brushes the water with them; the rest are let go again. The game's
    own points for waders are off there (`vl.Ninja.Demo.Points 1` adds them back);
  - the setups' Niagara systems wake and sleep with their container, get the water's height (`WaterHeight`) and the
    simulation's targets (`UNiagaraFunctionLibrary::SetTextureObject`: in a copy of a demo setup the level's binding of
    its render targets is gone); the whitewater copy is told where its simulation is every frame;
  - `TickWadeSplash`: a `Wade` follows the played hero, then the nearest waders (`MaxWadeSplash`,
    `MaxWadeSplashOverhead`, `WadeSplashDistance`, `WadeSplashShare`). **Off by default (0 / 0)**: wired and fed, it
    threw no particles on our water (`vl.Ninja` counts them), so it would take two simulations of the budget for nothing.
  - `vl.Ninja` prints the demo water's state, each system's particle count and what it was fed; `vl.Ninja fxset
    <template> <UserParameter> <value>`, `fxmat`, `wwset` try values on the running systems.
- Every other map: unchanged (no WadeArea, no overlap registration, the 60 s give-up as before).

**Checked** (Baal-Perazim, the river by the ford bridge, 15 to 18 troops and the hero; the side copy's editor binary
with `-game`): `vl.Ninja probe` with the game's points OFF: the area water holds the waders' wakes (24 % of its
texels, the densest 0.99), so the product's own overlap does the work; the splash and bubble systems and the whitewater
run fed with the simulation's targets. Frame (`vl.Perf`, capped 60, Radeon RX 9070, 1672 x 941, about 15 waders in
view): 60 fps with it on and off; GPU 4.7 to 8.8 ms either way (the views moved with the troops: within the noise).

**Pictures** (`SourceArt/Redesign/Previews/waterfx/`): `SIDE_BY_SIDE_demo_vs_perazim.jpg`, `demo/` (the demo's two
seas, walked), `perazim_river_before.jpg` (`vl.Ninja.Water 0`: what the map showed when the template level was
dropped), `perazim_river_after.jpg`, `perazim_river_wake.jpg`, `perazim_river_troops.jpg`, `perazim_legs_close.png`.

**Where it still differs from the demo.** The demo's water surface is the simulation's own mesh, displaced
(`SurfaceAlignedMeshes`); ours is `M_W2_Water`, which takes the simulation's foam and slope but no height, so a wave
does not rise round the legs. The spray thrown up at the demo character's legs reads much stronger there than the
product's splash systems do on our water: their droplets are small and refractive against the bright stylised water,
and the local character splash threw nothing at all. The demo's character is a skeletal mesh whose calves and hands
are its brushes; ours are capsules (one brush each).

**Open**: test in a packaged build that the template level comes in on Baal-Perazim; whether the owner wants the
surface displaced near the camera (a change to `M_W2_Water`, shared by every new map, or a Perazim instance of it).

## Known limits and open items

- FluidNinja's own Chaos reader paints nothing from our collections (above); the game feeds the chunks instead.
- A building falls in its 9 to 14 grid fragments, whole; the cut faces are dark. Finer pieces mean a smaller cell in
  the grid tool and more bodies.
- The collapse dust is thin at midday and pale at dusk; the falling fire and the impact fireball were sized by eye in
  a few runs and may want `FlamePointSize`, `BlazeAmount` or the blaze's `BrushStrength` changed.
- At most six blazes exist and the budget is 8 simulations (6 on foot): with a fall's setup in reach, three or four
  buildings burn in fluid and the rest in sprites.
- The waterfall setups' look was not confirmed after the white-water material; boat wakes are unseen for want of a
  harbour on a second-generation map.
- Embers are sprites, not carried by the fluid. The flames are not reflected in water as such.
- The ground of the redesign slice is one material, so every ground impact there is "dirt" dust.
- `Tools/ninja_probe.py battle` prints the first fall's line twice (for "on" and "off"); the table above is from
  `vl.Perf` and is not affected.
- The product is 672 MB of Git LFS in a repository that may be shared: a licence question for the owner.

## Decisions

- **No Heterogeneous Volumes** (cost, the SM5 compiler crash above, and they need Lumen translucency). Smoke, dust and
  fire use camera-facing or ground simulations with surface output materials.
- **The product folder is never edited.** Game-side assets live in `/Game/FX/ninja`.
- **The Chaos Vehicles plugin stays off.**
- **Fracture ahead of time, by rule, on the block grid; break at run time with Chaos** (10 Dec). The pieces are
  block-aligned and the same on every machine, and a fall costs no fracturing. The Geometry Collection is built from
  those fragments, not cut again in the Fracture editor.
- **The chunks are fed to the simulations by the game, through the data channel**, not by the product's Chaos reader,
  which paints nothing from our collections (10 Dec). Same data, a door that works.
- **Destruction lives in `UVLDestruction` (C++)**, effects in `UVLNinja` (C++), the product's Blueprints and Niagara
  are used as they are (pooled template containers); nothing of the game's is a Blueprint. One place for the rules,
  the caps and the budget, and nothing to merge when the product is updated.
- **A burning building is one simulation (its blaze) with sprite smoke**, not a blaze and a fluid smoke column: twice
  as many buildings burn in fluid for the same budget, and the flames hide most of the column anyway (10 Dec).
- **The fire's light is the game's pooled lights driven by the fire**, since LIVE-2 has no light output (10 Dec).
- **The collection is cosmetic and local**: not replicated; the server's rules decide the building's death and its
  footprint.
