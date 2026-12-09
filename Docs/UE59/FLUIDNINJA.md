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
| 2. One catapult impact, one burning building | in progress |
| 3. Reusable building destruction, collapse dust | not started |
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
- `Tools/ninja/`: `fnl_level_check.ps1` (runs demo levels with `-game`, a picture and a log each), `fnl_dump.py`
  (a level and the NinjaLive Blueprints' defaults as text), `t3d_actors.py` (reads those dumps: one actor's tuning).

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

## Decisions

- **No Heterogeneous Volumes** (cost, the SM5 compiler crash above, and they need Lumen translucency). Smoke, dust and
  fire use camera-facing or ground simulations with surface output materials.
- **The product folder is never edited.** Game-side assets live in `/Game/FX/ninja`.
- **The Chaos Vehicles plugin stays off.**
