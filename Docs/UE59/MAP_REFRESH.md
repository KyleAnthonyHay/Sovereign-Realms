# The map refresh: the best of each new map on all three (10 Dec 2026)

SHARED BASE READY: 68ba8511

(The Vale's work in progress, handed to its agent: ba20f39c. Start from HEAD.)

The owner: "For the new gen maps, I'd like you to take the best visual things from each and incorporate them in each ...
I like the vegetation from one map, like we got it down. Let's translate it to the others. If the river looks really nice
in one ... If the water looks really nice in one ... If the landscape gen really works in one, then let's translate it to
the others. It's kind of like a refresh of the three maps."

The three maps: **Lanternwick Vale** (`valley`, `L_Valley`), **Lanternwick Falls** (`valley2`, `L_ValleyV2`),
**Highcliff Reach** (`highcliff`, `L_Highcliff`). Each keeps its layout, bases, mines, paths, bridges, build space and
AI data. Three agents work in parallel in the one checkout: the lead (Lanternwick Falls, the shared base, the last
integration), one for the Vale, one for Highcliff. **Rules for all three are at the end of the next section.**

## The audit: which map does what best

Toured on `e96a3104` with `Tools/map_refresh_shots.py before` (16 to 18 fixed views a map, overhead and eye level, noon
and golden hour): `Saved/MapRefresh/before/`, a contact sheet a map (`<map>_sheet.jpg`). The "best of" pictures:
`Saved/MapRefresh/audit/` (file names below, without `.png`).

| Category | Best | What the others lack | Pictures |
|---|---|---|---|
| Vegetation and grass | **Highcliff** (Foliage Type 1: crossed-card grass in layers with gaps, voxel flowers in patches, deep natural greens warmed by the lush mask) | Vale: one flat, saturated green, old voxel tufts and flower dots. Falls: the same outside its south-west slice | `vegetation_best_highcliff_eye_meadow`, `vegetation_best_highcliff_rts_meadow`, `vegetation_vale_rts_meadow`, `vegetation_falls_rts_meadow` |
| Trees | **Highcliff** (groves by landform, pines high and cold, lines under cliffs); the three share the same broadleaf trees | Vale and Falls have no conifers; their trees stand where their own plans put them, which is kept | `trees_best_highcliff_pines` |
| Rivers | **Falls** (pool and drop, point bars, clear water, waded bank to bank), Highcliff level with it | Vale: the Water plugin's opaque River, no falls, no foam, banks that are walls | `rivers_best_falls_island`, `rivers_highcliff`, `rivers_vale_bridge` |
| Lakes and sea | **Highcliff** (the mountain lake's wash and foam, the sea's turquoise shelf) | Falls' lake is the same water, smaller. Vale has none | `lakes_best_highcliff_lake`, `sea_best_highcliff_coast` |
| Waterfalls | **Highcliff** (34 m into a rock alcove) | Falls: the sheet shows a jagged dark hole and hangs on a flat grey wall of old stone blocks. Vale has none (its stream steps half a metre at a time) | `waterfalls_falls_sheet_defect` |
| Shorelines | **Highcliff** (the tapered beach, wet sand, the wash) | Falls' lake has the taper; its river banks are the old flat blocks outside the slice | `shorelines_best_highcliff_beach`, `shorelines_best_highcliff_seabed` |
| Terrain shaping | **Highcliff** for the landform (benches, paired risers, forested shelf); **Vale** for gentle slopes (eighth slabs, risers in the turf's own colour: a slope reads as a green slope) | Highcliff's gentle slopes were brown-striped (every 25 cm riser showed soil); Falls' terraces outside the slice are flat grey lines | `terrain_best_vale_gentle_slopes`, `fix_highcliff_slopes_green` |
| Ground material and risers | **Highcliff** (`M_RD_Ground`: five layers by mask, turf lip over soil on real banks) | Vale and Falls: `M_ValGround`, one colour a surface | `vegetation_best_highcliff_rts_meadow` |
| Cliffs and mountains | **Highcliff** (natural rock columns over every face, snow peaks, the wooded shelf) | Falls: flat stone-block faces outside the slice. Vale: the same, and its far woods are a flat leaf blanket with a square hole | `cliffs_best_highcliff_low300`, `lighting_vale_golden` |
| Props and details | **Highcliff** (mine portals in the rock, carts, spoil, signposts, lantern posts, the cottage); the **Vale's** village (lit cottages, fences with lanterns, the wooden bridge) has its own charm and is kept | Falls: the west quarry has the kit, the east one the old props | `props_best_highcliff_mine`, `props_vale_village`, `bridges_vale_wooden_bridge` |
| Lighting and fog | **Highcliff** (the warm gold of its second pass, 56ce084a) | Vale and Falls: a yellow-green golden hour | `lighting_best_highcliff_golden_with_streak_defect`, `lighting_vale_golden`, `lighting_falls_golden` |
| Sky | **Vale** and Falls (soft volumetric clouds, birds) | Highcliff: flat white block clouds overhead (open: see Highcliff's list) | `sky_best_vale_clouds` |
| Paths and bridges | **Highcliff** for paths (worn earth with gravel shoulders and set stones) and stone arch bridges; the **Vale's** wooden bridge with its lantern posts is kept | Vale and Falls: paths of one bright tan | `paths_best_highcliff_bridge`, `bridges_vale_wooden_bridge` |

**A defect found on the way (fixed in the shared base).** From 500 m and further Highcliff's slopes were hatched with
**white streaks** (`lighting_best_highcliff_golden_with_streak_defect`). Since the performance pass made the ground Nanite,
its far clusters are simplified: a stair of slab steps becomes sloped triangles whose normals and UVs are blends of the
tops' and the risers'. `M_RD_Ground` read such a blend as a riser and looked the bank's texture up hundreds of texels
down, in its pale stone strata. Proved with `r.Nanite 0` (gone). Fixed in the material (below);
`fix_highcliff_wide_golden_no_white_streaks`. **Still there, smaller:** under a low sun from 600 m and more the same
slopes show thin black slivers (a simplified cluster lying under the real steps' shadow). Not seen at noon or from the
game's cameras at 300 and 500 m at noon; golden hour at 300 to 500 m is still to be checked (the lead, on Falls).

## Decisions (and why)

1. **Highcliff's look is the target for ground, cliffs and plants; it is put on the other two by shared code, not by
   hand.** `Tools/redesign/refresh_plan.py` reads an older Valley plan's own record (`SourceArt/<map>_terrain.npz`) and
   makes Highcliff's ground mesh, masks, rock facing and Type 1 scatter from it with Highcliff's own functions
   (`rddress`, `highcliff_bake.terrain / rock_facing / RULES`). Heights are not touched, so navigation, pads and build
   space are as they were. A later map of the old plans is one `CFG` line.
2. **Plants, stones and vines are instances of a second `AVLForest` (`ForestRD`)**, not baked chunks: the kit's meshes
   already exist (`/Game/Redesign/Meshes`), a building clears them like any undergrowth, and a 640 m map needs about
   120 baked meshes (ground, rock, cut stone) instead of 500 or more. The level's first forest keeps its trees and wheat
   untouched; only its old cover (`SM_GrassTuft`, `SM_TallGrass`, `SM_Flowers`, `SM_Bush_*`) is emptied.
3. **The baked meshes' glb files are not in git** (`Saved/MapRefresh/<Name>/`): Highcliff's are 520 MB in LFS; these
   are made again from the record in three minutes. The masks and the json are in git, and the imported assets.
4. **Slopes: a step of half a metre or less is turf all the way down** (`TurfStep` 16.5 texels on the three maps'
   ground instances; `M_RD_Ground`'s default stays 6.5, the mine test's look). The Vale's slopes always read green;
   Highcliff's 25 cm steps showed a line of soil each and a hillside read as a ploughed field
   (`fix_highcliff_slopes_green`, `fix_highcliff_eye_meadow`).
5. **Lanternwick Falls keeps its lower density** (the owner, 8 Dec: "less vegetation overall"): every Type 1 rule times
   0.62 together, gaps 0.44. The Vale takes Type 1 at Highcliff's density.
6. **Lanternwick Vale becomes generation 2** (`VLMaps.cpp`): the Water System's water, FluidNinja, **and wading in
   its stream, as on Lanternwick Falls**. Why wading: the owner's water brief gives every second-generation map
   rivers that are waded, and only Highcliff was excepted by name; without it the Vale would show the new water and
   never its wake. Its two bridges stay the dry and faster way. **A question for the owner** (one flag back:
   `bWade` false in the Vale's row shuts the stream at its waterline as before).
7. **The Vale's stream bed is re-cut to the wading contract** (25 cm at the edge, 75 cm in the middle; the bank's lip
   25 cm over the water, easing up to the old bank within 2 m). It was 50 cm and 1 m deep under a bank that stood 0.7
   to 2 m over the water at its very edge.
8. **No spray at the Vale's half-metre steps** (`fall_min` 0.6 in `water2_bodies.py`): thirty-two of them; the
   material's white water by slope marks them. (The owner: effects sparse and restrained.)
9. **The lands round the Lanternwick maps take the redesign's far ground** (`MI_RD_far_*` on the ring's grass, earth
   and stone slots; the crowns keep their leaves), so the map's edge is no seam of two greens.
10. **The three maps share Highcliff's whole day light** (superseded at 17:40, see "Requests to the lead"): the
    Lanternwick maps' suns are tagged `DayLook:Redesign`, stand at Highcliff's midday (bearing 230, 55 degrees up)
    and carry its `DN:` numbers (`build_refresh.py`, `STEPS=['daylook']`); each keeps its own clouds and birds. The
    first try, only the golden hour's `DN:` tags over the old Valley light, left the refreshed ground olive at noon
    and brown at golden hour: `M_RD_Ground`'s greens are tuned to Highcliff's light.

## The shared base (what is in HEAD for all three)

| What | Where | Notes |
|---|---|---|
| The ground material's fixes | `Tools/redesign/build_look.py` (`GROUND_CODE`, `SIDE_CODE`, `m_ground`), `/Game/Redesign/Materials/M_RD_Ground` | `SIDE_CODE`: a face is a side only with a side's own UVs (`UV2.y` 20 m at most; a top carries 1000) and fades into its column's top from `SideNear` 220 m to `SideFar` 420 m. `TurfStep` (texels). Make it again: `STEPS=['ground']` of `build_refresh.py` |
| Highcliff's instance | `/Game/Redesign/Highcliff/MI_Highcliff_Ground` | `TurfStep` 16.5 set (decision 4). Highcliff's agent owns it from here: `build_highcliff.py`'s `ground_mi()` does not set it yet |
| The generator | `Tools/redesign/refresh_plan.py` | `valley`, `valley2`; `--quick` (fields and layers only), `--no-ground`, `--no-facing`, `--dz <old record>` |
| The level's contents | `Tools/redesign/refresh_export.py` (editor) | trunks, boulders, buildings -> `Saved/MapRefresh/<map>_level.json` |
| The builder | `Tools/redesign/build_refresh.py` (editor) | `STEPS`: `ground`, `materials`, `meshes`, `level`, `light`, `reseat` (written, NOT yet run) |
| Pictures | `Tools/map_refresh_shots.py` | `before` / `after` / any stage; `--compare`; `--only view,view`; `--times noon,golden` |
| A game for a few commands | `Tools/map_refresh_probe.py <map> <script.txt>` | console lines, `view`, `at`, `eye`, `rts`, `wait`, `shot`, `log`; pictures in `Saved/MapRefresh/probe/` |
| A private editor inbox | `Tools/ue_py_private.py`, `VL_PY_INBOX` in `Tools/ue_py.py` | below |
| The water tools know the Vale | `Tools/ue59/water2_plan.py`, `water2_bodies.py`, `water2_sheet.py` | a plan with one `stream` and no `rivers`; `fall_min` a map. Falls' and Highcliff's entries are untouched |

### How to run things (every agent)

```sh
# free memory first: at least 12 GB, and at most one other UnrealEditor process (the owner's rule; an editor reaches 19 GB)
powershell -NoProfile -Command "(Get-Counter '\Memory\Available MBytes').CounterSamples.CookedValue; (Get-Process UnrealEditor -ErrorAction SilentlyContinue).Count"

# the editor, and an inbox only it serves (the shared Saved/PyInbox is served by every -game test of the checkout)
powershell -NoProfile -ExecutionPolicy Bypass -File Tools\windows\editor.ps1 start     # ("editor up" comes at once when a game holds the port: do not trust it)
# send this until it prints "private inbox:" (a game that takes it answers "the editor's, not a game's"); pick your own name
Tools/.venv/Scripts/python.exe Tools/ue_py.py -c "INBOX='PyInbox_<yours>'; exec(open(r'C:/Dev/SRW-ue59/Tools/ue_py_private.py', encoding='utf-8').read())" 30
export VL_PY_INBOX=PyInbox_<yours>            # from here every Tools/ue_py.py call of this shell goes to your editor
powershell -NoProfile -ExecutionPolicy Bypass -File Tools\windows\editor.ps1 quit -Force   # when done (it quits THIS checkout's editors: say so in your status first if another agent's is open)
```

- **Never delete files in `Saved/PyInbox`** (they may be another agent's).
- **Before a level or an asset is saved, no game may have it open**: the save fails with "Error Code 32" in the log
  while the script prints success. List the `UnrealEditor.exe -game` processes; afterwards check the file's time.
- **Two editors must not save the same level.** Vale's agent saves only `L_Valley` and `/Game/Redesign/Valley`,
  Highcliff's only `L_Highcliff` and its folders, the lead `L_ValleyV2` and `/Game/Redesign/Valley2`.
- **Shared things are the lead's**: `M_RD_Ground`, `M_RD_Block`, `M_RD_Plant`, `M_W2_Water` and `MI_W2_Water`,
  `MI_RD_*` (the far set too), `MI_HC_plants`, `MI_HC_rock`, `MI_HC_stone`, `T_HC_path` (the three maps read them
  now), `build_look.py`, `rddress.py`, `water2_plan.py`'s `surface()`, `water2_materials.py`. Want one changed: write
  it under **Requests to the lead** below; a map's own copy (an instance in its own folder) needs no asking.
  In `refresh_plan.py` and `build_refresh.py` a map's own `CFG` entry and branches are its agent's; stage only your
  hunks (from `git show HEAD:<file>` plus your edits).
- Builds: `C:\Dev\SR-batch-1201\sr_build59.ps1` holds the lock; with an editor open the module needs a suffix
  (`-ModuleWithSuffix=SovereignRealms,<n>`), which that script does not pass: take the lock the same way
  (`C:\Dev\SR-build.lock`, a folder with `owner.txt`) round your own `Build.bat` line.
- Commit on `ue59` only, never push. Put your status in your map's section below.

## Lanternwick Falls (the lead): work list

From Highcliff: ground, rock, plants, paths, light. From its own slice: the west quarry's kit to the east quarry.

1. Ground, rock, cut stone, plants (DONE up to the level step at the handoff): `refresh_plan.py valley2` (182 k
   plants, 27 k stones and vines, 19,777 rock and 3,803 cut blocks, 6,741 blockers), `build_refresh.py` `ground`,
   `materials`, `meshes` (119 meshes, 1.65 M Nanite triangles). Next: `STEPS=['level']`.
2. The slice's own dressing chunks and `MI_V2Slice_Ground` go (the `level` step); its quarry props, lamps and prop
   blockers stay. The east quarry gets the same kit (crane, shed, cart, pallets, lantern posts).
3. The waterfall: rock facing behind it (the generator's), and the sheet's dark hole (`water2_plan.surface()`,
   shared: Highcliff's agent is told here when its surface should be baked again).
4. Light: `STEPS=['light']`; judge golden hour before and after.
5. Checks: `--walk`, the grid's regions before and after (the blockers), `vl.Bridges`, `vl.Path` base to base and
   through the fords, the AI's first farm, both mines; the golden-hour slivers at 300 and 500 m.
6. Compare pictures, the close-up audit (vines, rubble, nothing floating), `Tools/perf_bench_ue59.py`.

**Status:** see the end of this file.

## Lanternwick Vale: work list

From Highcliff: ground, rock, plants, paths, light. From Falls: the water, wading, the ring of crowns.

1. **Ground, rock, plants.**
   ```sh
   Tools/.venv/Scripts/python.exe Tools/redesign/refresh_plan.py valley          # about 3 min (machine quiet)
   python Tools/ue_py.py -c "MAP='valley'; exec(open(r'C:/Dev/SRW-ue59/Tools/redesign/build_refresh.py', encoding='utf-8').read())" 5400
   ```
   (`materials`, `meshes` about 12 min, `level`.) The plan's `cut_zones()` makes the village hill's terrace faces cut
   stone; judge it. The old voxel mines (`SM_MineCliff`) keep their own block: no facing inside it.
2. **Re-seat what stood on the banks** (the bed's cut lowered them by up to 2.1 m): `STEPS=['reseat']`
   (`Saved/MapRefresh/Valley/dz.f32` is written). The step is NEW AND NOT YET RUN: read it, run it, look at the
   boulders and lantern posts along the stream.
3. **The water.**
   ```sh
   Tools/.venv/Scripts/python.exe Tools/ue59/water2_plan.py valley --check       # passes: 16,600 cells, all 25 to 75 cm
   Tools/.venv/Scripts/python.exe Tools/ue59/water2_plan.py valley               # done at the handoff: 19,453 quads, 32 falls of 0.5 m
   python Tools/ue_py.py -c "MAP='valley'; BAKE=True; exec(open(r'C:/Dev/SRW-ue59/Tools/ue59/water2_bodies.py', encoding='utf-8').read())" 900
   Tools/.venv/Scripts/python.exe Tools/ue59/water2_sheet.py valley --compare Saved/MapRefresh/valley_before/quads/SM_ValleyWater.bin   # expect no change: the same cells are wet
   ```
   `water2_bodies.py` takes the old River and its zone out (`clear()`), bakes `SM_ValleyWater2`, makes `W2_Water`
   and `W2_WaterFar`, hides the block sheet.
4. **The code.** `VLMaps.cpp` is done (generation 2, both rows). Build, then in a game: wade the stream both ways
   near the wooden bridge, `vl.Bridges` (2 of 2), `vl.Path` from start to start, the hero's wake (`vl.Ninja`), the AI's
   first farm, the three mines.
5. **Light:** `STEPS=['light']`, golden hour before and after.
6. **The lands round the map** (the biggest thing left in the wide views): the far woods are a flat leaf blanket
   2 m over the ground with the playable square a hole in it. Falls' plan has crowns as domes out to 760 m
   (`valley2_plan.py`, `ring()`, `crowns()`): bring that to `valley_plan.ring()` and bake the ring again
   (`build_valley.py`, `STEPS=['terrain']`, `ONLY=['SM_ValleyRing']`), then the performance pass's rules for new
   scenery meshes (`Tools/ue59/trim_nanite_fallbacks.py`: add the Vale's prefixes).
7. Checks and pictures as the lead's 5 and 6. The village, its fences and lanterns, the wooden bridge, the wheat: kept.

### Vale: state at handoff (the lead, 10 Dec 2026, 15:20)

**Done and in the WIP commit:**
- `Tools/ue59/valley_plan.py`: the bed and the bank (the block after `# (10 Dec 2026, the map refresh`). `--walk`
  passes: every mine, bridge and start reached, the same metres as before (mine0 65, enemy start 644).
- `SourceArt/valley_terrain.npz`, `SourceArt/valley.json`, `SourceArt/Valley/T_ValleyMask.png`, `T_ValleyCover.png`:
  the plan run again with `--no-mesh`. Against the old record: 26,419 cells changed (15,556 under water, 10,863 dry
  bank cells), heights -2.12 to +1.25 m; the same cells are wet at the same levels; surfaces and tints unchanged;
  in the layout only two rocks' heights (+25 cm).
- `Source/SovereignRealms/VLMaps.cpp`: `valley` and `testvalley` generation 2. **Compiles? NOT YET BUILT.**
- `Tools/ue59/water2_plan.py`, `water2_bodies.py`, `water2_sheet.py`: the Vale's entries (shared-base commit).
- `SourceArt/Water2/valley_water2.json`: the falls' list.

**In flight (files that exist only in `Saved/`, the shared checkout's):**
- `Saved/MapRefresh/valley_level.json`: the level's trunks (1,262), boulders and buildings, exported 14:47 from the
  level as committed. Good as it is for the plan (positions only).
- `Saved/MapRefresh/valley_before/`: the record, layout, masks and `quads/` (`Saved/Valley`) from before the cut.
- `Saved/MapRefresh/Valley/dz.f32`: the ground's change, for `reseat`.
- `Saved/Valley/SM_ValleyWater2.bin`, `.vn.bin`: the water's surface, ready for `water2_bodies.py`.
- `Saved/MapRefresh/before/valley_*.png`: the "before" tour (32 pictures).

**NOT done (the level is still the old one):** `L_Valley` has its old ground meshes (old bed), the old River, the old
cover. Until step 1 to 3 above are run the record and the level disagree, and with generation 2 in the code the
level's water has no bodies of the new kind: **do not judge or ship the Vale from HEAD until its agent says so.**

**Status (Vale's agent writes here):**

**Vale: done** (10 Dec 2026, 17:55). Commits: `3a994ee5` (the conform tool and the generator's Vale options), then
the level's own commit (this file's commit).

*What changed, by category:*
- **Vegetation and grass.** The old cover is emptied (22,149 tufts, tall grass, flower clumps and bushes).
  `ForestRD` holds 309,300 Type 1 plants (grass 261 k, tall grass 17.9 k, bluebells 9.9 k, white flowers 8.1 k, ferns
  7.4 k, poppies 3.4 k, shrubs 0.7 k, weeds 0.5 k) and 13,074 stones and vines, at Highcliff's density, on the towns'
  building ground and on the stepped slopes too (`highcliff_bake.slope_plants`). Trees untouched (1,262 trunks).
- **Water.** The Water plugin's River is gone. `W2_Water` (a Custom body on `SM_ValleyWater2`, 38,906 triangles, the
  lead's fixed sheet) and `W2_WaterFar`, both `MI_W2_Water`: clear over a pale gravel bed, the wet film on the banks'
  edge blocks, white water by slope at the 32 half-metre steps. Wading on (16,236 nodes of the grid in the water),
  FluidNinja on (generation 2). The game's own sheet `SM_ValleyWater` is cell for cell what it was
  (`water2_sheet.py valley --compare`: 0 cells differ), so it was not baked again.
- **Terrain.** Heights as the lead's WIP left them (only the bed and its banks moved). 64 ground chunks in
  `M_RD_Ground` (`MI_ValleyRD_Ground`, `TurfStep` 16.5), conformed for Nanite and with a skirt under every chunk's
  border: 4.78 M triangles (2.92 M as the mesher makes them). 28,448 blocks of natural rock over every face a metre
  high or more (the mines' crags and notches, the fields' banks), 3,769 of cut stone on the village hill's terrace
  walls. No decor blockers (the lead's decision of 16:00).
- **The lands round the map.** Both rings are crowns as domes (4.22 M Nanite triangles, 1.78 M as a blanket), shaded
  from the gaps to the tops; the woods thin towards the map's sides and carry on its own woods and glades; the
  ring's grass is the Vale's own `MI_ValleyRD_far_grass` (tint 0.82 / 0.49 / 0.5, Highcliff's reading: the shared one
  was a lime beside the map); both rings cast shadows. The 26 scenery meshes' fallbacks trimmed to 2 %.
- **Light.** The sun's eight `DN:` tags (Highcliff's golden hour). Sky, clouds and birds are the Vale's own.
- **Props, paths, bridges.** Paths are the ground material's worn earth with gravel shoulders and set stones. Both
  bridges, the village, its fences and lanterns, the wheat: kept. New: 21 kit props with their blockers (5 spoil
  heaps, 6 barrels, 3 crates of ore and 2 stacks of planks at the mines' yards; 5 signposts where the roads part).
  `reseat` ran once: 42 props, 4 lamps and 12 trees went down with the re-cut banks.
- **Code.** `VLMaps.cpp` (the lead's WIP): generation 2. Built (`sr_build59.ps1`, exit 0).

*Decisions of the Vale's own (and why):*
1. **`far` 0.6** (`refresh_plan.CFG`): the share of plants kept far from every path, water and wood. Highcliff's 0.35
   left the Vale's wide meadows a plant in 3 m2, bare turf at eye level.
2. **The ground is conformed** (`conform=True`, `glb_conform.py`, the note under Requests) **and skirted** (`border_skirts`,
   1.5 m under every chunk's border): the first closes the gaps Nanite tore along every tread, the second the
   hairline that was left between two chunks.
3. **No pines, no new trees:** the Vale's trees stand where its own plan put them (the audit's row). **No boats:** the
   stream is 5 m wide and 75 cm deep at most. **No spray:** no fall reaches `fall_min` 0.6 m.
4. **Cut stone on the village hill** (the lead's `cut_zones`): kept, it reads as the retaining walls the plan meant.
5. **The ring's edge is feathered** (`valley_plan.EDGE_FADE` 110 m) rather than a forest wall on the square's sides,
   and which column is in which ring is unchanged, so no mesh or actor was added.
6. **Props are few and by rule** (`refresh_plan.props`): each seated on the lowest ground under it, none on a walkway
   (the plan's own paths: a first signpost stood on the hill's stone stair, found in the close-up audit and moved),
   on building ground or on something of the level's. Left out by those rules: the neutral mine's second heap and
   planks (its yard is a cutting), the north bridge's signpost.
7. **`reseat` runs once only** (a tag on the world settings): a second run would move everything again.

*Checks:*
- **The path grid** (the game's own, before / after): 1,584,916 / 1,598,005 nodes (16,236 of them wading), main region
  1,559,479 / 1,572,968, "too tight" 44,128 / 46,838, inside solids 28,536 / 28,538, dead zones 454 / 418 (traps
  132 / 39, fenced blind drops 221 / 202).
- `vl.Bridges`: 2 of 2 a way over. `vl.Path`: start to start 503.8 m (it wades now: 644 m by the bridge in the plan's
  dry walk), each start to its own mine 67.7 m, to the neutral mine 465.8 / 468.4 m, the ford bank to bank 31.3 m.
- Twelve swordsmen sent over the ford below the wooden bridge and back: all stood on the far bank, then on the near
  one (`vl.Water2Info`: 12 wading at once, 30 near and 13 mid ripples shown). King David through the stream: one
  FluidNinja water simulation running, 2,052 points written. The enemy laid its first farm in the first minute.
- The plan's `--walk`: every mine, bridge and start, the same metres. `water2_plan.py valley --check`: 16,600 cells,
  all 25 to 75 cm.
- **The camera at the map's sides** (the overview panned to each side and turned back, zoom 0.75 and 1): above and
  in front of the crowns from all four (`Saved/MapRefresh/compare/vale_camera_edges.jpg`).
- **The close-up audit** (22 views: bridges' ends, the three mines and their props, the signposts, cottages, the
  wheat, the well, ruins, hay, the stream's boulders, the terrace walls: `vale_audit_1..3.jpg`): everything seated;
  the one fault was the crest's signpost on the stair (moved). Risers: turf on low steps, soil under a turf lip on
  real banks.
- **Before and after:** `Saved/MapRefresh/compare/valley_<view>_<time>.jpg` and the same as `vale_*` (16 views, noon
  and golden hour, ten overhead and six first person); wading: `vale_wading.jpg`.
- **Performance** (17:50, `perf_bench_ue59.py --map valley --tag vale_refresh --editor`, 1920 x 1080, High,
  uncapped; the editor's game, NOT a packaged build, and ANOTHER AGENT'S BENCH RAN AT THE SAME TIME on the
  machine): the battle and the fires at the player's town from overhead 33.1 fps, frame 30.24 ms (game 30.14,
  draw 15.07, GPU 6.96, RHI 5.11; 3,970 draw calls, 247 k primitives, VRAM 3,688 MB; 1 % low 14.7 fps); no VSM
  overflow, no VRAM warning, no ensure, error or NaN. Against the performance pass's own editor runs on a quiet
  machine (`Saved/Perf/p8_ed`, `p8b_ed`): Falls overhead 28.7 to 32.2 ms (GPU 12.2 to 16.5), Highcliff 24.5 ms
  (GPU 9.6). So the frame is the game thread's, level with Falls' even with the second bench running, and the
  GPU is under both. The first-person and the ford views were NOT measured: the run stopped when the two
  benches' capture files collided in `Saved/Profiling/CSV`. A quiet run of the three views is the lead's last
  integration (`--map all` runs the three maps now; the Vale's scenario: its town's battle from overhead and
  in first person, its stream's ford in first person).

*How to make it again* (after a change of the plan): `valley_plan.py` (the record; `--ring` for the rings alone),
`refresh_plan.py valley [--no-ground]`, then in the editor `build_refresh.py` with `MAP='valley'`: `materials`,
`meshes`, `level`, then ALWAYS `scenery` (`RING_SHADOWS=True`; `level` puts the shared far grass back), `props` and
`perf`; the rings: `build_valley.py` `STEPS=['terrain']` `ONLY=['SM_ValleyRing']` with the level NOT open (the baker
deletes the old asset), then `trim_nanite_fallbacks.py` with `ONLY=['/Game/UE59/Valley/']`; the water:
`water2_plan.py valley`, `water2_bodies.py` (`BAKE=True`), then `perf` again.

*Not done, left open:*
- **Performance is measured in one view only, on a busy machine** (above): the first-person and ford views and a
  quiet run are owed. The new costs are the ground's 4.78 M Nanite triangles (2.92 M), the rings' 4.22 M
  (1.78 M), 309 k plant instances (Highcliff's rules and cull distances) and one Single Layer Water body.
- The wide views were retaken WITH the chunks' skirts (17:47): the ground is whole, no gaps and no hairline grid,
  at noon and at the golden hour (`Saved/MapRefresh/compare/vale_wide_*.jpg`). The other 13 views of the tour
  are from just before the skirts (they change nothing a camera of the game sees).
- `T_MapThumb_valley` and the style guide's pictures: the lead's last integration.
- The old ground's 64 meshes (`/Game/UE59/Valley/SM_ValleyGround_*`) are no longer in the level and are left in the
  repository. `valley_rebuild.py` / `build_valley.py`'s `level` step would put the OLD ground, River and cover back:
  after it every step of "How to make it again" has to be run.
- `VLMaps.h`'s comment on `Gen` and `WATER_GEN2.md`'s table still call the Vale generation 0 (the header was not
  touched, to spare everyone a rebuild); `VALLEY.md` does not tell the refresh (it is told here).
- The neutral mine has four of the six props (its yard is a cutting); the north bridge has no signpost.
- Low risers under a low sun: the slopes read grainier at the golden hour than the old ground's did (each eighth
  slab's riser is lit as the little wall it is within 40 to 120 m). Judge it in the game.
- A boulder standing in the stream shows the water's contact line all round it from close (`vale_audit_2.jpg`).
- **The day's light is still the Vale's own** (its sun's arc and sky, plus the eight `DN:` tags). The lead found on
  Falls that the refreshed ground reads olive at noon and brown at the golden hour under the old Valley light and
  gave Falls Highcliff's whole day look (`build_refresh.py`, `STEPS=['daylook']`, c13fb343). The Vale's "after"
  pictures show the same olive at noon; it would take the step the same way (one editor call, then judge the tour).
  Not done: it came in after the owner's call to wrap up.
- The chunks' skirts (`border_skirts`) are the Vale's so far; a map with `conform=True` gets them at its next plan run.
- Not run with two players; not packaged.
- **Questions for the owner:** wading in the Vale's stream (the lead's decision 6: one flag back); the 21 kit props
  at the mines and the roads' partings (kept few on purpose: more, or none?); the meadows' fullness (`far` 0.6).

## Highcliff Reach: work list

It is the reference for most things; what it takes from the others, and its own loose ends.

1. **Slopes (from the Vale).** `TurfStep` 16.5 is set on `MI_Highcliff_Ground` in the shared base (decision 4;
   `fix_highcliff_slopes_green`). Add it to `build_highcliff.py`'s `ground_mi()` so a rebuild keeps it; tour the map
   and tune it if a bank that should show soil lost it.
2. **The lands round the map.** Beyond the south-west and south-east corners the ring's grass is a flat neon lime
   beside the map's deep green (`lighting_best_highcliff_golden_with_streak_defect`, bottom corners). `MI_RD_far_grass`
   is shared (the Lanternwick rings use it now): give the ring's grass slot a Highcliff instance in its own folder,
   or ask the lead to change the shared one.
3. **The sky (from the Vale).** Highcliff's block clouds are flat white slabs overhead at eye level
   (`vegetation_best_highcliff_eye_meadow`); the Vale's engine `VolumetricCloud` reads softer (`sky_best_vale_clouds`).
   Try it (`build_valley.py`'s `clouds()`), measure it (`Tools/perf_bench_ue59.py`, within 10 % of
   `Docs/Optimization/PERF_PASS_2026-12.md`), and keep whichever is better; say which and why.
4. **The far slivers under a low sun** (the audit's defect, the part still there): if it shows from the game's own
   cameras at golden hour, find the bias or the LOD setting that cures it and tell the lead (the cure is shared).
5. **The waterfall.** The lead is working on the sheet's dark hole in `water2_plan.surface()`; when "Requests to the
   lead" says the fix is in, bake Highcliff's surface again (`water2_plan.py highcliff`, `water2_bodies.py` with
   `BAKE=True`) and look at the 34 m fall.
6. **Its own open items** (`HIGHCLIFF.md` "Open", the style guide's): the props' pale stone cool at noon; every prop
   seated (`Tools/redesign/prop_audit.py`, close-up pictures); grass up to the walls of placed buildings; nothing
   bare that should be grass.
7. Before and after pictures (`Tools/map_refresh_shots.py`: the "before" tour is `Saved/MapRefresh/before/highcliff_*`,
   taken at `e96a3104`), gameplay checks if terrain or water changes (the sheet after any bed cut), the perf bench.

**Status (Highcliff's agent writes here):**

- 15:30: tools (`ab23095e`): `highcliff_bake.slope_plants`, `--plants-only`. The level not yet touched (no memory
  for an editor).
- 16:17: the level has the slopes' plants (249,051, were 189,777), `MI_HC_far_grass` on the lands round the map, the
  soft cloud layer (on trial), the water's surface baked again with the lead's sheet. NOT committed yet: a first look
  in the game showed two things to settle first. (1) The soft clouds as the Vale has them are all but invisible under
  this map's light (the Redesign look raises the sky's luminance and the sun is half the Vale's). (2) From the wide
  view (700 m) the slopes' slivers are white again at golden hour and pale at noon, where the lead's fix picture has
  them black: being tracked down (`Saved/MapRefresh/highcliff_tools/hc_probe_streaks.txt`). From the game's own
  cameras (300 and 500 m, noon and golden hour) the slopes are clean. The path grid is to the node what it was
  (1,029,403 nodes, 7,121 regions; 2,334 wading nodes; the water wall 6,130 cells).
- 17:15: (2) is the Vale's finding (holes in the ground at Nanite's coarse levels; white or black by what the fog
  behind them does). Highcliff takes the cure: `highcliff_bake.conform_ground` (`glb_conform.py`, once a chunk;
  `--conform` for the glbs as they lie, and every later bake): its 49 ground chunks go from 1,169,456 to 1,892,574
  triangles, 341,844 T-junctions given a vertex. `build_highcliff.py`'s `meshes` step now gives a ground chunk the
  performance pass's Nanite itself (`nanite_ground`), so an import needs no second script. The import and the
  clouds' second try (`CLOUD_LIGHT`: the sun's light on the clouds times 4.2 / 4.0 / 3.5, the ratio of the two
  maps' suns and skies) wait for memory in one scripted session (`Saved/MapRefresh/highcliff_tools/session2.sh`).
- 17:30: **the level is refreshed and committed** (the commit after `33744d40`). The 49 ground chunks are imported
  watertight (1,892,574 triangles, all Nanite, the fallback every triangle); the clouds are lit. Seen in the game
  (`Saved/MapRefresh/probe/hc2_*`): the wide view at golden hour and at noon has no sliver left, white or black; the
  sky has soft cream clouds at noon and peach ones at golden hour where it was empty. The path grid: 1,029,403 nodes
  in 7,121 regions, the main one 854,783, the same rejections, 5,826 hops, 2,334 wading nodes, 6,130 cells of water
  wall, the edge wall's 201 boxes: all as before. Two numbers moved and why: the grid is 1120 x 1120 cells (it was
  1122 x 1122: the old chunks' bounds stood up to a metre outside the map's square on three sides, these end on it),
  and with the grid's corner a cell or two over, the same 6,130 wall cells are merged into 2,222 boxes in 131 pieces
  (2,227 in 133). Left: the bench, the gameplay probe, the "after" tour, the close-up audit (running, one game after
  another: `session3.sh`).

### Highcliff: done (17:50, 10 Dec 2026; the level is `91683c70`)

Wrapped up at the owner's word (17:30): the gameplay check and the close-up audit are run, the bench is not (the
lead measures the packaged build), and what is left is listed at the end.

**What changed, by category** (heights, pads, paths, the four mines, the arch bridges, the harbours, the build space
and `AIData` are untouched; the plan's walk check prints the same metres as before):
- *Vegetation and grass:* grass, ferns and flowers on every stepped slope (`slope_plants`): 249,051 plants, they
  were 189,777. Grassy ground with no plant within a 5 m square: 30,271 m2 before, 460 after
  (`Saved/MapRefresh/compare/highcliff_grass_cover_before.png`, `_after.png`). Building ground was covered already.
  Nothing that blocks a cell was added.
- *Terrain, ground, risers:* the same heights. The 49 ground chunks are watertight for Nanite (the Vale's
  `glb_conform.py`): no sliver in the far slopes from any distance, at noon or at golden hour. The lead's `TurfStep`
  16.5 is in `ground_mi()`, so a rebuild keeps the green slopes.
- *The lands round the map:* their grass is `MI_HC_far_grass` (this map's own): the lime corners are the meadows'
  green.
- *Sky (from the Vale):* the engine's volumetric cloud layer, lit for this map's light; the block clouds are gone,
  the birds stay. **Kept, and why:** at eye level the block clouds were flat white slabs overhead; these are soft
  cream clouds at noon and peach at golden hour and take the day's colours by themselves. Its cost is not measured
  (below); `STEPS=['sky']` with `SKY='blocks'` puts the old sky back in one step if the packaged numbers say so.
- *Water:* the second generation's water as `07c75b3f` has it, on all of it (the sea, the bay and both harbours,
  the rivers, the lake: looked at in `hc1_lake_noon`, `hcg_harbour`, `hc2_eye_beach_noon`, the audit's bridge views).
  The surface is baked again with the lead's sheet: the 34 m fall has no dark stripe and no curtain beside it.
  The beds were not cut, so the game's water sheet was not baked again; the rivers and the lake stay shut at the
  waterline, the wading rule is as it was.
- *Cliffs, props, paths, bridges, light:* as they were (Highcliff is the reference for them).

**Gameplay checks** (the editor's game, 17:32 to 17:46; `Saved/MapRefresh/highcliff_tools/hc_probe_game.txt`,
`hc_probe_wade.txt`; logs `Saved/Logs/maprefresh_hcgame_highcliff.log`, `maprefresh_hcwade_highcliff.log`):
- the path grid: 1,029,403 nodes in 7,121 regions, the main one 854,783; rejected 129,377 under water, 108,832 too
  tight, 36,309 inside solids; 5,826 hops: every number as before the refresh;
- `vl.Bridges`: 4 of 4 a way over;
- `vl.Path`, all found: each start to the island's middle 270 and 277 m, start to start 548 m, the south bridge
  from bank to bank, each start to its own mine 90 and 91 m, to the Falls mine 396 and 397 m, to the Keep mine 270
  and 282 m, to its harbour's quay 369 and 366 m;
- the build grid: `vl.Build` laid a farm on the player's plateau and a tower on a build flat;
- the AI: the enemy commander laid a barracks and an archery range in its first minutes; "it has a harbour: it buys
  and sails ships";
- the harbours: 2 harbours, 6 slips; the player's troop ship sailed out into the bay and came back to its slip
  ("Moored: the gangplank is out", pier hits 0);
- wading and the water wall: 2,334 wading nodes and 6,130 wall cells, as before. Twelve swordsmen and the hero
  ordered from the beach east of the player's quay out to water 1.4 m deep waded in and stood in water 25 to 75 cm
  deep, none deeper (`hcg_wading_sea2`, `hcg_wading_hero`); `vl.Water2Info`: 13 wading, their ripples shown.
- **Found on the way, not from this refresh:** the strip of beach WEST of the player's quay (x under -256) and its
  mirror south of the enemy's are not joined to the land since the harbours were built over the old waterline: 836
  of the sea's 3,179 wading columns and 109 of its 649 edge columns are reached by nobody (the path grid drops
  them: its 2,334 wading nodes are the joined ones). A first wading test spawned there and proved only that.

**The close-up audit** (73 pictures at noon: every kind of prop, the placed buildings, the four mine yards, both
ends of the four bridges; `Saved/MapRefresh/compare/highcliff_audit_1.jpg` .. `_9.jpg`, the pictures themselves
`Saved/MapRefresh/probe/hca_*`): nothing floats and nothing clips; lanterns lit; grass up to the walls of the castle,
the tower, the farmsteads' fences, the cottage and the sheepfold; the bridges' landings level with their roads.
`prop_audit.py`: 0 floating groups in 30 props. Seen and left: the two rowboats lie on the 10 m terrace at the head
of each harbour's ramp (they were drawn up on the beach before the quays were built there); the signpost at
(68.9, -72.9) stands on a stepped bank with its foot sunk into the step (the bake reports 13 cm under its boards'
edge: it is the boards' overhang, not the post).

**Before and after** (`Saved/MapRefresh/compare/highcliff_*.jpg`, 13 pairs of the tour's views): `wide`, `low300`,
`eye_meadow` at noon and at golden hour and `eye_beach` at noon are the final level; `eye_bridge`, `eye_cliff`,
`rts_meadow`, `rts_town`, `pines`, `lake` at noon were taken at 16:20, before the clouds were lit and the ground
made watertight (what they show of the slopes, the plants and the fall is final; their sky has no cloud yet).

**Performance: NOT measured.** The bench was stopped at the owner's wrap-up. What the measurer should know: 59,274
more plant instances (+31 %; culled from 110 to 170 m as before), the ground's triangles +62 % (all Nanite; the
collision's surface is the same), one volumetric cloud layer. This morning's numbers for the level before the
refresh: packaged 46.4 / 68.6 / 92.0 fps (overhead, first person, bay), the editor's game 40.9 / 55.8 / 68.9
(`Saved/Perf/p8_ed`). If the clouds cost too much: `SKY='blocks'`; if the plants do: `--no-slopes` in the bake
(then `--plants-only`, `STEPS=['own','forest']`).

**Not done, honestly:**
1. The performance bench (above).
2. The full "after" tour in the final state: 13 of the 36 pairs exist, six of them from before the clouds.
3. The tour's `eye_town` view stands inside the watchtower (its "before" pictures show a wall): the view wants moving
   (`map_refresh_shots.py` is the lead's).
4. The beach pockets beside the quays and the rowboats on the terrace (above): the harbours' leftovers; a plan change
   (a path down, or the boats moved to the beach east of each quay) and a level step.
5. The props' pale stone, cool at noon (`HIGHCLIFF.md`, "Open"): `MI_HC_stone` is read by three maps now, so not
   touched; say if Highcliff should have its own.
6. The fall still reads pale and even from 150 m; the lead's `FallGlow` (33744d40, the shared material) is not yet
   looked at on Highcliff.
7. The cloud shadows on the ground are still the Redesign look's drifting block shapes (`M_RD_CloudShadow`) under
   clouds that are soft now; the clouds at night are faint.
8. From eye level a slope's steps still draw as lines of shade (they are steps); the hairline between two chunks at
   Nanite's coarsest levels (the Vale's note) is not seen at the game's own level of detail.

**Questions for the owner:** (1) the soft clouds on Highcliff: keep them, or the block clouds as on the older maps?
(2) Should the beach west of the player's quay (and its mirror) be joined to the land, or is it scenery?

## Requests to the lead

(An agent adds a line: who, what shared thing, why. The lead answers here.)

- **Highcliff, 15:30, for `water2_plan.surface()` (the fall's sheet; no change asked beyond what you are on, this
  is what Highcliff's 34 m fall shows in the mesh itself).** Read from the surface as baked
  (`SM_HighcliffWater2.bin` and `.vn.bin`, the cells round (160, 246 .. 252)):
  1. **The vertex normals at the sheet's two sides are straight up.** `inner = minimum_filter(cw, 3) > 0` zeroes the
     gradient at every corner beside a dry corner, so in the two edge columns of the sheet (the channel under the
     lip is 8 to 9 cells wide) the outer vertices have normal (0, 0, 1) on a face that stands at 85 degrees. The
     material's white water is by slope, so a strip half a cell to a cell wide down each side draws as level clear
     water over the dark rock, stepped where the bank steps: a jagged dark shape. A one-sided gradient among the wet
     corners (or the wet neighbour's normal copied outwards) would keep the edge as steep as the sheet.
  2. **The skirts are curtains 34 m tall.** A skirt goes from the sheet's edge down to the pool's level (15.9 m)
     wherever the next cell is dry: under the lip that is 12 cells a side, each an upright quad of up to 33.8 m,
     flat, facing east or west. The alcove there is a V notch, 4 m wide at the pool and 18 m at the lip, so the
     curtains stand in the open between the sheet and the rock and are what the fall shows from either side
     (`Saved/MapRefresh/before/highcliff_pines_noon.png`: the pale slab is the west skirt).
  Highcliff waits for your word below before it bakes its surface again.
- **Highcliff, 15:30, `rddress.scatter` (no change asked; for the Lanternwick maps).** Its `flat` rule puts no plant on
  a column whose neighbours differ by 20 cm or more, so every slope that comes down a quarter metre a column had no
  grass cards at all: on Highcliff 30 % of the grassy ground (55,000 m2) carried one plant in 8 m2 against seven on
  level ground. Highcliff's dressing has a second pass for exactly that ground, `highcliff_bake.slope_plants()`
  (plants only, nothing that blocks; 30,271 m2 of grassy ground with no plant within 5 m became 460). It takes the
  same arguments as `rddress.scatter`, so `refresh_plan.dress()` can call it for the Vale and the Falls
  (`things += HB.slope_plants(H, CELL, M.X0, M.Y0, F, L, MF, seed, rules=rules, keep_out=G["keep_out"],
  tree_d=G["tree_d"], window=win, allow_soft=allow_soft)`), if their slopes look bare beside their meadows.

- **The lead, 15:50, to Highcliff: the fall's sheet is fixed in `water2_plan.surface()`** (in HEAD with this note; thank
  you for the reading, both points were right). (1) The slope at a corner is taken from the wet corners only (both
  neighbours where both are wet, the one that is where only one is): no level normal on a sheet's edge any more.
  (2) A skirt goes down no further than `SKIRT` (1.2 m) under the sheet's own edge, never under the top of the dry
  ground beside it, and to the pool at most. Checked in numbers on Falls' surface (246 steep sheet quads: no vertex
  normal with z over 0.95, it was every edge vertex; 178 skirts, 7 over 1.3 m, the tallest 2.9 m where the edge
  itself drops 1.7 m in a cell). NOT yet looked at in a game (my editor waits for memory): bake Highcliff's surface
  again when you like (`water2_plan.py highcliff`, `water2_bodies.py` with `BAKE=True`) and say here what the 34 m
  fall shows. On Falls the dark shape at noon turned out to be the alcove wall's shadow on the white water (the sheet
  is whole at golden hour); if a fall in shadow should read less dark, that is `M_W2_Water`'s (mine): say so.
- **The lead, 15:50, to both: `refresh_plan.py` has three changes in HEAD with this note.** Run your plan again to take
  them (the Vale), or not. (1) `HB.slope_plants` is called for every chunk (Highcliff's second pass: grass on the
  stepped slopes; thank you). (2) The walls of the notch a mine's block stands in are faced like any face (they were
  left bare: flat earth walls round both of Falls' mines); only a face whose top is inside the notch (16 x 11 m) is
  not. (3) Beds under water: a river's is pale gravel with set stones and little earth, a lake's pale sand with
  shingle (clear water over the first, browner bed read green).

- **The lead, 16:00, to the Vale: no decor blockers on the Lanternwick maps** (`NO_BLOCKERS` in `refresh_plan.py`, in
  HEAD with this note). Measured on Falls with the first build's 6,741 blockers of rubble and shrubs: the path grid
  lost 2 % of its nodes (1,550,845 to 1,520,092), traps went from 225 to 699 and the fenced blind drops from 17 to
  254 (units could no longer come down those terraces). Without them the ground's collision is the old ground's,
  cell for cell, so the grid's count after your level step should be the count before it: use that as your check.
  Run your plan again to take it (your json's `chunks.blockers` becomes empty and the `meshes` step deletes the old
  `SM_ValleyRD_Decor_Col`).

- **Highcliff, 16:30, to the lead: what the 34 m fall shows with your sheet** (surface made again and baked, 16:17;
  looked at in a game at noon, the tour's `lake` and `pines` views against `Saved/MapRefresh/before/`). In the mesh:
  82 steep sheet quads at the fall, none with a vertex normal z over 0.95 (the largest 0.71); 24 skirts there, the
  tallest 6.5 m (it was 33.8 m). In the picture: the dark blue stripe down the sheet's west edge is gone, the flat
  curtain between the sheet and the rock is gone, and from the side the fall is a white sheet where it was a blue
  slab with a dark lower half. It still reads pale and even from 150 m (little streak in it): that is the material's,
  and good enough here; no change asked.
- **Highcliff, 16:30, to the lead, a thing `water2_bodies.py` undoes (yours to decide where it belongs).** Every run
  makes the bodies again, so the performance pass's flag on the water's mesh component is lost each time
  (`Tools/ue59/enable_voxel_nanite.py`, part 3: no Lumen card capture on the Single Layer Water sheets): after my
  bake `W2_Water`'s `CustomMeshComponent` had `affect_dynamic_indirect_lighting` True again. I set it back on
  Highcliff with `Saved/MapRefresh/highcliff_tools/hc_perf_flags.py` (it re-applies that part of the pass to the open
  level and says what it found). Falls' `W2_Water` will be the same after your bake; one line in
  `water2_bodies.body()` would keep it for all three.

- **The lead, 16:37, to both: memory.** (1) An editor started by `editor.ps1 start` opens the project's startup map,
  `L_RealmV2`, and stands at 15 GB before it has done anything. Start it on an empty map instead and it stands at
  about 7: `Start-Process "C:\Program Files\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor.exe" -ArgumentList
  '"C:\Dev\SRW-ue59\SovereignRealms.uproject"', '/Engine/Maps/Entry'` (then the private inbox as before), or as its
  first script `les.load_level('/Engine/Maps/Entry')` and `unreal.SystemLibrary.collect_garbage()`. (2) An editor that
  has imported a map's meshes holds 20 to 30 GB until it is closed: close it between steps when you will not send it
  anything for a few minutes (`unreal.SystemLibrary.quit_editor()` through your inbox quits only yours), or the other
  two cannot open a game. (3) `map_refresh_shots.py` and `map_refresh_probe.py` now wait 20 s before the first view:
  one sent while the level still streams in is undone, and the whole tour then shows the hero at his start.

- **The Vale, 16:50, to both: the far slivers are HOLES in the ground, and `Tools/redesign/glb_conform.py` closes
  them** (in HEAD with this note; it changes no shared file, a map takes it or not). What they are, measured on the
  Vale (whose slopes are stepped everywhere, so it shows worst: blue streaks over every hillside from the wide view):
  - with `ShowFlag.Fog 0` they turn black, with `r.Nanite 0` they are gone, with `r.Shadow.Virtual.Enable 0` and
    `ShowFlag.DynamicShadows 0` they stay: one looks THROUGH the ground at the fog. Not shadow, not the bank's texture;
  - the same holes with a plain engine material on the ground, with every attribute the material does not read made
    continuous (UV0, UV1.x, UV2.x, the vertex alpha; the tops' 500 / 1000 made small), with Nanite's
    `shape_preservation` PRESERVE_AREA, with `lerp_u_vs` off, and with the chunk baked through Geometry Script
    instead of the glb importer. The old Vale's ground tears too (less: its quads are smaller);
  - `r.Nanite.MaxPixelsPerEdge 12` in the editor shows it at once: every stepped ground falls to pieces, flats hold
    (`Saved/MapRefresh/vale_ed/gaps_coarse12b.png`: the one whole band is the conformed one).
  Why: the ground's mesh is a soup of quads (each level's top the fewest rectangles, every riser its own quad), so
  nearly every edge has a neighbour's corner in the middle of it and is shared by nobody. Nanite reads a mesh by its
  positions; an unshared edge is an open border, and simplification may slide a quad's corners along its own borders
  until the quad is gone. Whatever coarse level is on screen (from 700 m and more, and while the pages stream in:
  the black shards of an editor picture taken right after a level opens are the same thing) is torn along the treads.
  The cure: `glb_conform.py <chunk.glb>` (or `--folder <dir> --prefix <SM_..._Ground_>`) gives every T-junction a
  vertex and draws those quads as fans, so every edge is shared corner to corner. Nothing moves, the attributes are
  the edge's own; the Vale's ground goes from 2.92 M to about 4.7 M triangles. A map of `refresh_plan.py` takes it
  with `conform=True` in its `CFG` (the Vale has it; Falls' line is the lead's to decide), then `meshes` for its
  ground chunks and `level`. Highcliff: run it over `Saved/Highcliff`'s ground glbs before the import
  (`--prefix SM_Highcliff_Ground`). Still open at the coarsest levels: a hairline between two chunks (they are
  separate meshes); not seen at the game's own level of detail.

- **The lead, 17:25, to both: `M_W2_Water` has a new term, `FallGlow` (0.22), in HEAD with this note.** A fall's white
  carries a share of the sun's own light as its own (emissive, by the sun's illuminance: it follows the day's colour
  and is the moon's at night), so a fall in a cliff's shadow reads as white water in shade and not as a dark hole in
  the sheet (Lanternwick Falls at noon: `Saved/MapRefresh/probe/glow_falls_noon.png`; before:
  `Saved/MapRefresh/audit/waterfalls_falls_sheet_defect.png`). Nothing else of the water changed; look at your own
  falls and say here if 0.22 is too much (it is a parameter of `MI_W2_Water`; at night the great fall is a little
  bright). Thank you, the Vale, for `glb_conform.py`: Falls' ground is conformed too (359,844 T-junctions closed,
  1.88 M triangles).

- **The lead, 17:40: decision 10 is changed. Falls takes Highcliff's WHOLE light** (`build_refresh.py`,
  `STEPS=['daylook']`, in HEAD with this note): the sun tagged `DayLook:Redesign`, standing at Highcliff's midday
  (bearing 230, 55 degrees up), Highcliff's `DN:` numbers, the old look's second fog layer off; its volumetric clouds
  and sky stay. Why: `M_RD_Ground`'s greens are tuned to that light, and under the old Valley light Falls read olive
  at noon and brown at golden hour (`Saved/MapRefresh/compare/valley2_rts_meadow_noon.jpg`, the "after" half, against
  `Saved/MapRefresh/probe/dl_wide_noon.png`, `dl_wide_golden.png`, `dl_eye_town_night.png`). **The Vale: the same
  one step will do the same for `L_Valley`** (`MAP='valley'; STEPS=['daylook']`); its ground has the same greens.
  Not done on Falls: the masks' warm and cool sides and the moss's shade were worked out for the old midday sun
  (bearing 90); `CFG`'s `sun` should become (230, 55) at the next run of the plan.

## The last integration (the lead, when the three have committed)

**Done (10 Dec 2026, 18:05).**

- **The Vale takes the shared day light too** (the lead, one step on top of the Vale's own commit `3c2e360e`, at the
  owner's word "one consistent look"): `MAP='valley'; STEPS=['daylook']`. Seen in the game:
  `Saved/MapRefresh/probe/vale_dl_rts_meadow_noon.png`, `vale_dl_rts_bridge_noon.png`, `vale_dl_eye_bank_noon.png`,
  `vale_dl_wide_golden.png`. The Vale's own "after" tour and comparison sheets were taken before it and show the old
  light.
- **The New Game pictures**: `T_MapThumb_valley`, `_valley2`, `_highcliff` taken again
  (`Tools\windows\map_thumbnails.ps1 -Maps ... -NoImport`, then `-ImportOnly`: 1024 x 1024, whole and square) and
  imported. No HUD code touched.
- **The style guide**: Foliage Type 1's thirteen pictures taken again on the refreshed Highcliff
  (`Saved/MapRefresh/probe/styleguide.txt`, `styleguide2.txt`; `4297d8e1`), its two open items closed in the text.
  The published artifact is NOT updated.
- **Before and after**: `Saved/MapRefresh/compare/` (`valley2_*`: 36 pairs, the lead's; `valley_*` and `vale_*`: the
  Vale's; `highcliff_*`: Highcliff's), the tours in `Saved/MapRefresh/before/` and `after/`.
- **The frame** (`Tools/perf_bench_ue59.py --map <map> --editor`, one run a map, 17:53 to 18:00, nothing else
  running; the editor's game, 1920 x 1080, High, uncapped; the scripted battle). A first run at 17:46 overlapped the
  Vale's own bench and is thrown away (game thread 42 ms on Falls' overhead view).

  | Map and view | fps | frame ms | game | draw | GPU | draw calls | The packaged build of `e96a3104` (fps; game / draw / GPU) |
  |---|---:|---:|---:|---:|---:|---:|---|
  | Lanternwick Falls, overhead | 32.1 | 31.16 | 31.12 | 14.02 | 15.32 | 4,565 | 39.5; 25.27 / 15.08 / 9.90 |
  | Lanternwick Falls, first person | 68.7 | 14.55 | 14.53 | 9.21 | 5.82 | 2,086 | 72.5; 13.76 / 8.98 / 6.37 |
  | Highcliff Reach, overhead | 41.5 | 24.13 | 24.09 | 11.33 | 10.82 | 3,923 | 46.4; 21.53 / 12.78 / 8.27 |
  | Highcliff Reach, first person | 64.8 | 15.44 | 15.42 | 9.46 | 5.82 | 2,948 | 68.6; 14.55 / 9.46 / 6.00 |
  | Highcliff Reach, the bay, first person | 80.3 | 12.46 | 12.45 | 8.25 | 4.97 | 1,061 | 92.0; 10.82 / 8.50 / 4.50 |
  | Lanternwick Vale, overhead | 44.5 | 22.45 | 22.41 | 11.51 | 9.34 | 3,839 | (never measured) |
  | Lanternwick Vale, first person | 57.3 | 17.45 | 17.43 | 9.68 | 6.17 | 3,018 | |
  | Lanternwick Vale, the ford, first person | 32.8 | 30.47 | 30.41 | 10.23 | 12.91 | 3,049 | |

  No VSM overflow, no "video memory exhausted", no ensure, no error on any of the three.
  **How to read it:** these are the editor's game against the packaged build's numbers, so the game thread is not
  comparable (the editor's is slower, and every view is game-thread bound). The render thread is at or under the
  packaged numbers everywhere. **The GPU is NOT within 10 % on the two overhead views**: Falls 15.3 ms against 9.9,
  Highcliff 10.8 against 8.3 (one reading each; a first-person view costs what it did). What was added there: the
  day look's cloud shadows and fog on Falls, the volumetric clouds on Highcliff, grass on the slopes, 60 % more
  ground triangles (the watertight chunks). The packaged build must be measured before this is called done; if the
  overhead GPU is over the budget there too, the first things to try are the clouds (`STEPS=['sky']`, `SKY='blocks'`
  on Highcliff) and `vl.DN.Set RdCloudShade 0`.

## Status: Lanternwick Falls (the lead)

- 15:20: shared base committed; Falls' meshes imported; next the level step.
- 16:15: **the level is refreshed and committed (f4a60d3e).** What changed, by category:
  - *Vegetation and grass:* the old cover (30,744 tufts, flower clumps and bushes) is emptied; `ForestRD` holds
    193,319 Type 1 plants (grass 143 k, tall grass 17 k, ferns 8 k, bluebells 6.5 k, white flowers 4.3 k, poppies 1.8 k,
    shrubs 0.9 k) at 0.62 of Highcliff's density, on building ground and on the stepped slopes too.
  - *Trees:* untouched (5,122 trunks).
  - *Rivers, lake, waterfall:* the same water (it was already the newest); the surface baked again with the edge
    and skirt fixes; the lake's bed pale sand, the rivers' pale gravel with set stones (it was the old blocks' grey).
  - *Terrain, ground, risers:* the same heights; 64 ground chunks in `M_RD_Ground` (masks at 25 cm, turf lip over
    soil on real banks, steps of half a metre and less turf all the way down), paths of worn earth with gravel
    shoulders and set stones.
  - *Cliffs:* 19,775 blocks of natural rock over every face a metre high or more (the falls' 13.5 m cliff, every
    terrace), 4,602 of cut stone on the quarries' benches and round their mines; 9,400 pebbles, set stones and rubble
    at their feet, vines over their brinks.
  - *Lands round the map:* the ring's grass, earth and stone take `MI_RD_far_*`.
  - *Light:* the sun's `DN:` tags (Highcliff's golden hour).
  - *Removed:* the redesign slice's own ground and dressing chunks and its decor blockers (its quarry props stay).
- **Gameplay checks (16:08, the editor's game, `Saved/MapRefresh/probe/falls_gameplay.txt`):**
  - the path grid: 1,559,740 nodes in 22,535 regions, the main one 1,512,400 (before: 1,550,845 / 1,502,511; the
    gain is the slice's old blockers); "too tight" 104,673 (before 113,675); 223 dead zones, 44 traps and 1 blind
    drop fenced (before 431, 225 and 17);
  - `vl.Bridges`: 4 of 4 a way over;
  - `vl.Path`: start to start 606 m, each start to its quarry's door 147 and 184 m, to the island 274 and 334 m,
    the west ford bank to bank 31.5 m;
  - twelve swordsmen ordered across the west arm: eight stood on the far bank after 25 s, four still walking 10 m short;
  - the enemy commander set three buildings going in the first minute ("Enemy Builder 1 goes to work on ...");
  - the build space: no new collision anywhere (no blockers), pads and flats as they were.
  - Seen and not mine: "Farmer Man 8 GAVE UP ... from its goal" (five times in this morning's bench log too).
- 17:25: the ground watertight for Nanite (`conform=True`), `FallGlow` built and seen (`33744d40`).
- 17:40: Highcliff's whole day light (`c13fb343`). The "after" tour and the 36 comparison sheets
  (`Saved/MapRefresh/compare/valley2_*`) were taken at 17:28, BEFORE the day light: their "after" halves show the
  olive ground of the old light. With the light: `Saved/MapRefresh/probe/dl_*.png` (seven pictures) and the New Game
  picture.
- 18:05: done. What is left is in "Leftovers and questions" at the end.

## Leftovers and questions (the lead, at the wrap-up, 10 Dec 2026, 18:05)

**Not done, or done less than the brief asked:**
- **The frame is not proven within 10 %**: the editor's game shows the GPU of the two overhead views over the
  packaged numbers (table above). Not packaged, as told; the packaged build is still to be measured.
- **The comparison sheets of the two Lanternwick maps show their "after" under the old light** (taken before the day
  light went in). The probe pictures named above show them as they are now; the sheets were not taken again.
- **The close-up audit of the Lanternwick maps is the tours' eye-level views only** (`eye_*`: meadow, bank, bridge,
  town, river, lake, ruins). No prop-by-prop check was run on the instanced stones and vines of Falls
  (`prop_audit.py` checks a prop's own parts, not where an instance stands). Seen in those views: nothing floating.
  Not looked at close: the vines' turn on the faces, rubble on the quarries' benches.
- **Stones and shrubs do not block on the Lanternwick maps** (decision at 16:00): troops walk through knee-high
  rubble at the cliffs' feet and through shrubs, as through the old bushes. Highcliff blocks them.
- **The masks' warm and cool sides on the Lanternwick maps** (the grass's warmth, the moss's shade, ferns and
  poppies by shade) were worked out for the old midday sun (bearing 90). `refresh_plan.py`'s `CFG` still says
  `sun=(90.0, 48.0)` for both: make it (230, 55) and run plan, `materials` and `level` again.
- **Falls' east quarry keeps its old props** (the west one has the redesign kit); both read alike from the cameras.
- **Dead assets not deleted**: the old ground meshes of the two Lanternwick maps (`/Game/UE59/Valley*/SM_Valley*Ground_*`),
  the slice's (`/Game/Redesign/V2Slice`): no level uses them now.
- **`FallGlow` at night**: the great fall is a little bright under the moon (the term follows whichever light is the
  atmosphere's first).
- **No conifers on the Lanternwick maps**: their trees are untouched, by decision 1 (positions are gameplay: trunks
  are solids of the path grid).
- **Not run with two players.** Nothing here replicates, but the Vale's generation 2 (wading, FluidNinja) is new
  to that map in multiplayer.
- **The style guide's published artifact** still shows the old pictures; the files are in `Docs/StyleGuide/`.
- Seen and not ours: "Farmer Man N GAVE UP ... from its goal" in every map's log, before and after.
- One slip to own: a thumbnail game was launched while two other sessions ran (a third, against the rule); nothing
  crashed. And the packaged game that had stood open since 14:05 was closed at about 15:30 to free 6 GB.

**Questions for the owner:**
1. **Wading in Lanternwick Vale's stream** is on, as on Lanternwick Falls (decision 6). Keep it, or shut the stream
   at its waterline as it was (`bWade` false in the Vale's row of `VLMaps.cpp`)?
2. **The three maps now share one light and one sun** (Highcliff's: midday from the south-west, the same golden
   hour). The Lanternwick maps lose their own, yellower light. Is one light for all three what you want?
3. **Highcliff's sky** has the Vale's soft clouds instead of its flat block clouds. Keep, if the packaged frame allows?
4. **Blockers**: should Highcliff's stones and shrubs be walked through too (as on the other two), or the other
   two block as Highcliff does (it costs terraces their way down: 237 more fenced drops on Falls)?
5. May the dead assets above be deleted (about 250 MB of the repository's working set)?

## The bridges' decks and the walkways (after the refresh, 10 Dec 2026, evening)

The owner, with two pictures of Lanternwick Falls' west bridge: "The pathway and bridge mesh is glitching", then
"idk why u put two lights IN the pathway please remove".

**What was wrong, and where.**

| What was seen | The cause | Where |
|---|---|---|
| The road's cobbles flicker through the planks at both ends of the deck | A plan makes the ground at a bridge's ends level with the deck (its landings), and a bridge's first two metres lie OVER that ground: two surfaces at one height, drawn through each other in patches that move with the camera. Not from the refresh's heights (they are the old ones); the refresh made it plain, a cobbled road under warm planks | all ten bridges: Falls 4, the Vale's wooden bridge, Highcliff 4 (its set stones lie within 8 mm of the road: grass and road showed in wedges between them). The Vale's old footbridge has always stood 4 cm up and did not |
| A lantern in the middle of the deck, on a heap of grey stone | `valley2_plan.py` put a lantern post 2.2 m east and north of each end of every bridge, whichever way the bridge runs. On the west bridge that is the middle of the deck 3 m in, the post standing on the bank 87 cm under the planks: its stone foot and plinth were the "heap" | Falls: on the deck at 3 of 4 bridges |
| A lantern on a brick plinth in the middle of the road past the far end | the same rule, the other end | Falls: on the road at 3 of 4 bridges, beside it at the fourth |
| (not reported) a lantern post on the road at a bridge's end | the road is 4.5 m wide where it meets a bridge and turns there; the post stood 3 m off the bridge's line | Highcliff: west bridge's east end, east bridge's west end |
| (not reported) a signpost on the road | put 2.5 m east and north of a hub, on its road | Falls: both towns' hubs |
| Bright green flecks on the planks | NOT plants (no plant, stone or vine of the scatter lies on any deck: counted): the wooden bridge's own moss, painted on its planks by `Tools/blender/assets/valley_bridge.py` (`scatter("plank", "moss", p=0.02)`) since the Vale was made | left as it is: a question below |

**The rules** (`Tools/redesign/walkways.py`, shared by the three maps' generators):

1. **A bridge stands 3 cm over its landings** (`LIFT`): `valley_plan.py`, `valley2_plan.py`, `highcliff_bake.py`.
   The step at the deck's end is not seen and not felt; the path grid joins over it as before.
2. **The ground's mesh has no surface within 25 cm of a deck's top under the deck** (`under_decks`: the cells wholly
   under its walkway are taken down in the MESH; the record's heights, and with them every pad and height the game
   knows, are not touched): `refresh_plan.py bake` (the Vale and Falls: baked and imported), `highcliff_bake.py
   bake_ground` (in the code; Highcliff's ground was NOT baked again, see below). The ragged rim of half cells that
   stays level with the deck is what rule 1 covers.
3. **No small thing stands on a walkway** (a deck, a path, the ground within 4 m of a deck's end in its line): Falls'
   lanterns at the bridges' ends are no longer made (a bridge has its own four on its corner pillars), its signposts
   and Highcliff's posts go to the nearest level spot beside the walkway (`walkways.beside`), `refresh_plan.props`
   refuses a spot on a deck.

**Tools.** `Tools/redesign/walkway_audit.py [maps]`: the check from the records (bridges lifted, no post on a walkway),
exit code 1 if not; `--fix` puts a record right without running its plan again (the Vale's and Highcliff's were done
so; Falls' plan was run again, `--no-mesh`, and gave the same record but for these things); `--ops HEAD` writes what
changed for the level. `Tools/redesign/walkway_level.py` (the editor) does exactly that to the level: moves, removes,
each with its own lamp light and blocker, and the motes of a removed lamp; it stops with NOT SAVED if the level's file
is held by a `-game` run (it was, once: Highcliff). `Tools/bridge_shots.py <stage> [maps]`: three close-ups a bridge,
the docks, `vl.Bridges` and `vl.Path` over each bridge.

**What was done to the levels.** Falls: 8 lantern posts out with their 8 lights and 4 mote swarms, 2 signposts moved
off the hubs' roads, 4 bridges 3 cm up, 6 ground chunks imported again (2_2, 3_5, 4_2, 4_4, 4_5, 5_2). The Vale: its
wooden bridge 3 cm up, 2 ground chunks (4_2, 5_6). Highcliff: 4 bridges 3 cm up, 2 lantern posts moved off the road
with their lights. Nothing else of the three levels was touched.

**Checks.** Pictures before and after: `Saved/BridgeFix/before/`, `Saved/BridgeFix/after/`
(`<map>_<bridge>_a.png`, `_b.png` from each end, `_top.png` from above; Highcliff's two docks `highcliff_dock0.png`
.. `dock1_sea.png`). `vl.Bridges` after: Falls 4 of 4, the Vale 2 of 2, Highcliff 4 of 4 a way over (Falls' west
bridge 31.9 m walked where it was 33.8 m: the post on its deck is gone). `vl.Path` after: the Vale's start to the
enemy's town 503.2 m, over its wooden bridge 36.7 m (36.6 straight, on the deck at 4.53), over the footbridge 34.0 m;
Falls' start to the enemy's town 618.8 m, straight over each bridge (39.3 to 39.8 m). Highcliff's routes were not
asked (its run was before the tool had them); its four bridges are walked by `vl.Bridges`. `walkway_audit.py`: the
three maps pass.

**Not done.**
- **Highcliff's ground was not baked again** (its bake writes 520 MB of meshes into LFS and a water agent was working
  on the same map): its decks are clear by rule 1 alone, the ground 3 cm under the set stones. Rule 2 is in
  `highcliff_bake.py` and takes 149 cells down at its next bake.
- The docks and quays (Highcliff's two harbours; the other two maps have none): looked at in the pictures, nothing
  through their planks, nothing changed.
- Set stones and pebbles of the scatter lie ON the roads at the bridges' ends, by the roads' own design (Highcliff's
  "worn earth with set stones"); they are a hand high and walked over. Left.
- The Vale's fences run 55 cm off its paths' edges with a lantern post every few pieces: beside the walkway, left.

**Questions for the owner.**
1. The bright green moss flecks on the wooden bridges' planks are part of the bridge's model (five bridges share it).
   Take them off the planks (the model made again in Blender and imported), keep them, or make them duller?
2. Lanternwick Falls' bridges now have only their own four pillar lanterns. Should a lantern post stand BESIDE the
   road a few metres before each bridge, as on Highcliff, or is none right?
