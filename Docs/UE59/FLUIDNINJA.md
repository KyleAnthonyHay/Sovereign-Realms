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
| 3. Reusable building destruction, collapse dust | in progress |
| 4. Shoreline wading, rivers, waterfalls, boats | not started |
| 5. Extend across applicable content; battle and water validation; packaged build | not started |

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
is put over the point and two sources burst there: `Burst` along the ground and a smaller `Puff` thrown up. The
existing solid fragments stay (`NS_Debris_Burst`'s lumps in the building's colours, the chips, the clods on open
ground): they are the solid part of the same blow. A stone in water throws no dust. The burning shot's fire is
untouched: it is the existing behaviour of an attack that burns.

- **The surface** gives the dust its colour, amount and how long it hangs (`UVLNinjaSettings::Surfaces`): a building
  by its kind (stone: castle, towers, treasury, town hall; thatch: farm, granary; timber: the rest); open ground by
  the name of the material under the point (the terrain's collision is its own faces, so a trace knows the face's
  material): sand, stone, grass, wood, else dirt. **Limit:** the redesign slice's ground is one material
  (`MI_V2Slice_Ground`), so everything there is "dirt".
- **Controls** (Project Settings > Game > Sovereign Realms: FluidNinja, `[/Script/SovereignRealms.VLNinjaSettings]`):
  `ImpactSize`, `ImpactIntensity`, `ImpactSeconds`, `ImpactVariation`, a `Dense` / `Thin` colour, `Amount` and
  `Linger` per surface, and `SourceValues` (the sources' user parameters: the burst's `SpawnRate` 900,
  `VeloMultiplier` 1.3, `LifeTime` 0.7, `EmitSphereRadius` 40; the puff's 500, 1.5, 0.9, `Cone Angle` 38). The console
  scales them: `vl.Ninja.Dust.Size`, `.Intensity`, `.Seconds`, `.Variation`.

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
`vl.Ninja show <template> X Y Z [seconds]`, `vl.Ninja src <Fire|Smoke|Burst|Puff> X Y Z [seconds] [scale] [amount]`,
`vl.Ninja srcset <source> <UserParameter> <value>`, `vl.Ninja impact X Y Z [surface] [big]`, `vl.Ninja fire X Y Z`,
`vl.Ninja set <template> <Property> <value>`, `vl.Ninja clear`. With the existing `vl.FX stone X Y Z` and
`vl.FX health 0.25 all` the real paths are driven. `Tools/ninja/session.py` keeps a game open across calls
(`start`, `send`, `shot`, `log`, `quit`).

## Decisions

- **No Heterogeneous Volumes** (cost, the SM5 compiler crash above, and they need Lumen translucency). Smoke, dust and
  fire use camera-facing or ground simulations with surface output materials.
- **The product folder is never edited.** Game-side assets live in `/Game/FX/ninja`.
- **The Chaos Vehicles plugin stays off.**
