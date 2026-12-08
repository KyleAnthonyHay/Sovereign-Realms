# Valley V2 (Lanternwick Falls): the Valley's second plan

A new battle map after the owner's concept picture `References/UE59/valley2_concept.png` (the quarries' look:
`References/UE59/valley2_quarry_reference.png`). Level `/Game/Maps/L_ValleyV2`, map key `valley2` (MenuOrder 90).
Valley V1 (`L_Valley`, `VALLEY.md`) is not changed: V2 has its own plan, quads, layout, meshes and level, and uses
V1's bridge, buildings, props, trees and materials as they are.

An oval clearing in a dense forest. In the north a cliff band 13.5 m high, a waterfall pouring into a lake; the river
leaves the lake southward, splits into two arms round a central island (ruins on its knoll), rejoins and leaves through
the south edge between wooded banks. Four bridges: one below the lake (north-west to north-east), one on each arm,
and a short one over the east arm's head from the north-east bank to the island's north tip (the concept's path from
the north bridge onto the island; without it the north-east base was 656 m from the island, the south-west one 400 m). Two bases on a diagonal: south-west (the player) and north-east. Two round
stepped quarries, west and east, a mine in each one's north wall.

## How it is made

| Step | Where | What |
|---|---|---|
| The plan | `Tools/ue59/valley2_plan.py` (the tools' Python: numpy, scipy, Pillow) | The heightfield (1280 x 1280 blocks of 50 cm: 640 m square), the river network, the lake, the terraces, the quarries, the paths, the flats, the ecology and every plant, the layout (`SourceArt/valley2.json`), the record of the ground (`SourceArt/valley2_terrain.npz`, `SourceArt/Valley2/T_Valley2Mask.png`), the meshes' quads and the scatter (`Saved/Valley2`). It imports V1's block mesher, noise and helpers from `valley_plan.py` and writes nothing of V1's. `--preview out.png` draws the plan as the concept is seen (and `out_plan.png` straight down, the unreached ground red); `--walk` only checks the walking; `--no-mesh` skips the quads. It exits non-zero when a start does not reach a quarry, a bridge or the island. |
| The level | `Tools/ue59/build_valley.py` with `VALLEY='Valley2'` (the open 5.9 editor) | V1's builder, parametrised: `VALLEY` unset or `'Valley'` is V1 exactly as before. With `'Valley2'`: the quads of `Saved/Valley2` baked to `/Game/UE59/Valley2/SM_Valley2*` (Nanite, checked), the level `L_ValleyV2` from `valley2.json`. V2 has no `assets` step: it writes none of V1's assets (its one own material is `MI_Val2_water`). |
| The forest | `Tools/ue59/valley2_forest.py` | The plan's scatter handed to the level's `AVLForest` (trunk and crown a tree; bushes, grass, tall grass, flowers, wheat as undergrowth) and to rock actors. No PCG: nothing to wait for (3 s). |
| All of it | `python Tools/ue59/valley2_rebuild.py` (the editor open: `Tools\windows\editor.ps1 start`) | Plan (2.5 min), bake (16 min: 64 ground chunks, 34 scenery meshes, 2 water sheets), level, forest: about 20 minutes. `terrain`, `level`, `light` as steps (a part of the bake: `ONLY=['SM_Valley2Ground','SM_Valley2Water']` before `build_valley.py`, 5 min); `--no-plan`, `--no-forest`. The log: `Saved/Logs/valley2_rebuild.log`. |
| Pictures | `python Tools/valley2_shots.py [--compare] [--smoke] [names]` | From the game itself (`Saved/Screenshots/VL/valley2_*.png`); `--compare` writes the top view beside the concept (`valley2_vs_concept.png`); `--smoke` walks six swordsmen from the player's start into the west quarry. |

The tools' Python on the PC: `Tools/.venv` (made from the engine's Python: `"<UE_5.9>\Engine\Binaries\ThirdParty\Python3\Win64\python.exe" -m venv Tools\.venv`, then `pip install numpy pillow scipy`).

## The plan, step by step

Metres, +X east, +Y north. `P(px, py)` takes a pixel of the concept to the world (0.38 m a pixel across, 0.62 up the
picture), which is how the river's nodes, the bases and the quarries were read off it.

1. **The land's levels** (`LEVELS`, `base()`): about 90 control points (x, y, bench level) and Shepard interpolation
   (weights 1 / (d2 + 22 m squared) squared): flats near the points, smooth saddles between. On top: the island's
   knoll (a Gaussian, 6 m), the falls' scarp (below), 3.2 m of low-frequency noise (70 m, three octaves) so the
   contours wander. The same function continues beyond the square (the lands round the map).
2. **The falls' scarp** (`scarp()`): the land north of the line `SCARP_Y(x)` stands 13.5 m higher behind the lake and
   steps down 4.5 m at a time on either side (at x = -118, -150, -185 and 40, 78, 118): plateaus, not one long ramp
   (a tapering amplitude was tried first: terraced, it became thirty parallel 1.5 m stripes). The face is three tiers
   of 4.5 m with ledges 0 to 4.5 m deep, sheer at the falls; the line wanders 5 m (23 m noise) and 9 m (64 m noise).
   Behind the line the steps widen into ramps, so the wooded plateau over the falls can be walked onto from its flanks.
3. **Terraces** (`STEP` 1.5 m): `h = STEP * (floor(t) + smoothstep(frac(t), 1 - rho, 1))`, `t = base / STEP`.
   `rho`, the riser's share of a bench, is `0.004 + 0.996 * soft^1.6`: where `soft` is 0 the riser is a sheer stone face
   whatever the slope, where it is 1 the natural slope. `soft` is the largest of: noise (48 m, above 0.57: about a third
   of the land), the south basin (0.6), 8 to 24 m from the water (the banks are the river's own), the forest rim, the
   bases, the island (0.2). So cliffs taper into grass banks and ramps, and every terrace can be walked onto somewhere.
   - **Benches in pairs**: `t` is warped (`u = t / 2; t = 2 (u + pair / 2 pi (cos(2 pi u) - 1))`, `pair` up to 0.88 by
     90 m noise) so every second riser is drawn towards the next: two 1.5 m faces with a narrow ledge read as one stepped
     cliff of 3 m, and the benches between are wider.
   - **What did not work**: `rho = 0.07` (the first try) made no cliffs at all: on a 4 % slope a bench is 37 m and 7 %
     of it is a 2.6 m ramp. A face has to be a fixed fraction near zero, not a share of the bench.
4. **Gentle ground** (V1's lesson): blurred (3 m) before it is quantised where the blurred slope is under 10 to 17 %,
   but not within some 5 m of a face (a cliff keeps its edge and its foot). Heights are quarter slabs (12.5 cm), gentle
   ground eighth slabs (6.25 cm).
5. **The quarries** (`QUARRY`): a lobed circle (harmonics 2, 3, 5) cut into its shelf: a floor of 16 m radius 4.5 m
   down, three benches 3.5 m wide and 1.5 m high. The mine (`SM_MineCliff`, V1's code) in the north wall, its mouth to
   the south, its mound 8 m over the floor. Gravel and dirt floor; the benches' tops grass with mossy stone and bare
   stone patches, tall grass and flowers on every ledge. A crane (`SM_Port_Crane`), a shed (a cottage at 0.8), a cart,
   crates. A path ramps down from the main path.
6. **The flats** (`PADS`): the two bases (104 x 84 m, a 22 m margin) and nine `flat_*` (the island's three, the south
   meadows, the banks), each at the median of its ground on a quarter slab; the ruins' two terraces; the bridges' heads.
7. **The river** (below), then **the paths** (below), then slabs, surfaces, ecology, scatter.

## The terrain techniques (and their parameters)

After a study of an MIT-licensed Godot terrain tool (`path_field.h`, `scatter_core.h`): the ideas, written again in
numpy.

1. **Stepped stream bed, pool and drop** (`step_bed()`). Each reach's profile is the land along its centre line less
   `BANK` (1 m), smoothed over 16 m and made downhill from the lake to the mouth (also across the split and the
   confluence: the arms' profiles are capped by the stem's, the south stem's by the arms'). From the mouth upward each
   sample (0.5 m apart) lies at most `REACH_SLOPE` (0.4 %) above the next and never above the profile; where it would
   lie `MAX_STEP` (1.25 m) under the profile, or `MIN_STEP` (0.625 m) with the last fall `FALL_SPACING` (40 m, about
   three widths) away, it jumps back to the profile: a fall, its height floored to a quarter slab. Below each a plunge
   pool half the fall's height deep, three quarters of the width long. Levels are floored to quarter slabs. The lake's
   level is the north stem's head; the waterfall is the marked fall: the upper stream's lip is held at the plateau's
   height over its last 14 m, so the whole cliff is one fall (13.75 m).
   - Result: lake 9.875 m, mouth 4.0 m; four and five falls of 0.6 to 1.25 m on the arms, three on the upper stream.
   - **What did not work**: the source's 1 % reach slope swallowed the whole drop (5.6 m over 400 m is 1.4 %): no falls
     at all. And `MIN_STEP` 0.375 with 27 m spacing gave nine small falls an arm: a staircase. Processing the reaches
     apart let an arm's head stand above the stem's end (water rising 60 cm at the split) until the profiles were capped
     top-down first.
2. **Bends** (`lean`, `sec`). The signed curvature averaged over a width and read half a width upstream; full lean at
   a radius of 2.5 widths. The cross-section is flat to 70 % of the half width; towards the outer bank it is up to
   `SCOUR` 50 % deeper and the bank 30 % steeper; towards the inner bank up to `BAR` 75 % shallower, the bank half as
   long again, and a strip of dry gravel (the point bar) 1 to 4 m wide beyond the water's edge.
3. **Meanders from curl noise** (`curl()`): the curl of two octaves of value noise (120 m and 60 m). The centre line
   is pushed along its normal by `CURL_AMOUNT` 15 m (a quarter of the tiling at most: 30 m) times the flow there, fading
   out over 40 m at a reach's ends (they still meet) and within 30 m of a bridge; each bank by the flow at that bank
   (0.7 to 1.5 of the half width). First tried at 8 m on a 90 m tiling: the island stayed a ring.
4. **Banks laid back**: shoulder = `max(3 m, 1.5 |dh| / tan 36 deg)`, at most 9 m (7 m on the lake), between the water's
   lip (25 cm over the level) and the land, a smoothstep; never under the falls' cliff. Paths: the walkway (3 m) keeps
   its width and height, beyond it the ground may differ by at most `SHOULDER` 0.6 m a metre outwards (V1's soft clamp).
   A path's height is the ground under it smoothed over 12 m, held within `PATH_CUT` 2.5 m of it, then limited to
   `PATH_GRADE` 12 % with its ends pinned (a bridge's deck, a quarry's floor, the earlier path it joins): it climbs a
   1.5 m face on a 12 m ramp, cut into the top and banked at the foot, instead of trenching.
5. **Narrow on steep ground**: width x 1 / (1 + 2 x 4 x grade), the level's grade over 12 m: a fall's channel is up to
   a third narrower.
6. **Landform-aware ecology** (`ecology()`, `scatter()`):
   - Moisture: `0.5 + 0.5 clamp((mean of 16 samples on rings of 12 and 24 m - h) / (0.15 x 24 m))` on the 3 m blurred
     ground, combined with the water's nearness (`0.55 form + 0.6 (1 - smoothstep(3, 42 m))`).
   - Sun: the blurred normal dotted with the ground's direction to the sun (south-east). Drives the grass's four
     tints (with moisture and 26 m noise), moss on stone that is shaded or wet, the sunny meadows' flowers.
   - Clumps: candidates on a 34 m jittered grid, kept by hash against suitability (0.36 + 0.5 wet + 1.3 cliff foot +
     0.45 bank band - 0.9 near a base), radius 8 to 22 m, a lobed outline (harmonics 2, 3, 5 at 0.22, 0.16, 0.10,
     normalised so the area is conserved). Also lines of trees at cliff feet and along the water.
   - Sizes: many small trees, few large (hash^2.4), scaled by how deep the tree stands in its clump or in the forest:
     `Tree2_A/B` only in the middles, `C` further in, `D` everywhere.
   - Edge belts: bushes where the blurred tree density is between 0.06 and 0.7; tall grass there, on the banks, the
     paths' verges and the cliffs' feet.
   - Soft fades by slope (0.45 to 1.1) and by the faces' lips instead of cut-offs.
   - Hash placement: one candidate a cell of a jittered grid (trees 4.4 m, bushes 2.4, grass 1.0, tall grass 1.2,
     flowers 1.3, rocks 4.5), its place and numbers from the cell's hash: a change of the plan moves only the plants
     it touches.
   - Ledges: the quarries' benches and the terraces' brinks carry grass, tall grass and flowers.
7. **Erosion**: none (the owner's decision for the playable ground; the outer hills were left too).

## The water

The game's own block water (`M_VoxWater` on the sheet `SM_Valley2Water`, tagged `Water`): depth colours, shore foam,
flow, and its vertical faces are falls with running streaks, so the waterfall, the lake, the split river and the small
falls are one consistent surface. `MI_Val2_water` is `MI_Vox_water`'s copy, bluer, deep 10 m from the bank (the shared
instance's shallows reach 7 m: a river 12 m wide was all shallows). V1's Water plugin River was not used: a River
cannot fall, split or be a lake with a cliff in it. The river beyond the map (`SM_Valley2WaterFar`) is scenery, not
tagged `Water` (tagged, the game's shore map stretched over 1.5 km), with `MI_Val2_water_far` (the depth colours on by
itself: the game switches them on only for `Water` sheets, and the plain texture is nearly white).

## The lands round the map

`ring()`: the same land rising into wooded hills out to 760 m, the river's valley through it (banks laid back at
45 %), every crown a rounded dome of slabs (`crowns()`: 1 m blocks out to 440 m, 2 m blocks with larger crowns
beyond; many small, few large), both rings casting shadows, their leaves' vertex colours shaded from the gaps to the
tops (`LEAF_SHADES`, matched to the real trees' mean colour in the top view: unshaded, the ring was paler and the
playable square read as a rectangle; a faint square still shows from the concept's height, none from the game's cameras). V1's two faults are avoided: the river leaves between
sloped wooded banks instead of a straight-walled trench, and there is no flat leaf blanket near the map. Far hills
(8 m blocks) and V1's snow range beyond.

## The match

- The player south-west (castle at -240, -174), the enemy north-east (240, 190); a watch tower, two farmsteads, a
  fenced wheat field, a well and hay at each.
- The west quarry's mine is the player's, the east one's the enemy's.
- `--walk` (steps of 50 cm; units step 58): from both starts every quarry, bridge, flat, ruin and the island is
  reached; 99.9 % of the clearing's dry ground is reached (306 m2 left: ledges at cliff feet, the largest 102 m2).
  Walked metres, south-west / north-east start: own quarry 161 / 200, the island 407 / 462, its ruins 448 / 426, the
  north bridge 486 / 326, the nearest arm bridge 251 / 315 (the tip bridge), the other start 812. The east quarry has a
  second ramp (west door) straight from its base: with the south ramp alone it was 254 m.
- The game's own count when the map opens: 489 dead zones (89 traps fenced, 400 ledges left open), the fewest of the
  battle maps. Smoke (`valley2_shots.py --smoke`): the battle comes up, the AI builds and trains, six swordsmen run
  from the start into the west quarry.
- Numbers: ground 1.32 M triangles in 64 Nanite chunks, scenery 5.8 M in 34, 5,119 trees (A 133, B 223, C 1,164,
  D 3,599), 28,117 plants, 267 boulders (before the thinning of 8 Dec 2026, below: 8,103 trees, 45,840 plants).
- Markers: `TeamStart`, `Rally`, `Middle`, `Bridge`, `EastBridge`, `NorthBridge`, `Island`, `Ruins`, `Lake`,
  `QuarryWest`, `QuarryEast`, five `Landmass`.

## Less vegetation (8 Dec 2026)

The owner: "less vegetation overall on Lanternwick Falls". Everything about 35 to 45 % fewer, thinned at the source
(the plan's `ecology()` and the slice's rules) so a rebuild gives the same, and with intent rather than a uniform cull:
open grassland with groves, the forest's edge kept, flowers sparse and on ledges.

| Kind | Before | After |
|---|---|---|
| Trees (`AVLForest`) | 8,103 (A 307, B 448, C 2,154, D 5,194) | 5,119 (A 133, B 223, C 1,164, D 3,599): -37 % |
| Bushes | 4,280 | 2,691: -37 % |
| Grass tufts | 21,592 | 13,300: -38 % |
| Tall grass | 15,588 | 9,419: -40 % |
| Flowers | 4,060 | 2,387: -41 % |
| Slice: grass (and weeds) | 29,240 (287) | 16,695 (167): -43 % (-42 %) |
| Slice: tall grass, ferns | 1,132, 335 | 648, 196: -43 %, -41 % |
| Slice: bluebells, white flowers, poppies | 2,182, 2,079, 706 | 1,203, 1,143, 396: -45 %, -45 %, -44 % |
| Slice: bushes | 212 | 137: -35 % |

How (`Tools/ue59/valley2_plan.py`, `ecology()`):
- **The forest rim** (5,254 of the 8,103 trees stood beyond the clearing's edge): the edge stays a wall; from 12 to 30 m
  behind it `THIN_DEEP` (0.7) of the trees go, and lobed glades open (38 m noise, `glade`) where nearly all go. Within
  22 m of the map's own edge it closes again, so there is no seam against the ring's full canopy. The thinned wood
  still shades its floor (`shadeb`: the unthinned density except in glades), so it grows no edge belts or meadow
  cover, and its trees keep their sizes (`depth` reads the unthinned density).
- **Groves in the clearing**: `GROVES` (0.36) of the suitable sites get a clump, so whole clumps go and the rest keep
  their lobed outlines; the lines of trees at cliff feet and along the water two thirds as strong; strays rarer.
- **Undergrowth**: bushes, tall grass and grass coefficients about 0.6 to 0.7 of the first pass's; the meadows' grass
  in fewer, clearer patches (`gpatch` 0.48 to 0.64); the open ground's flowers halved while the ledges' stay.
- **The slice** (`Tools/redesign/v2slice_plan.py`'s rules; the kit's `rddress.RULES` are unchanged): every plant about
  40 % fewer, wider bare gaps (`gap` 0.44, the kit's 0.36), flowers drawn to the ledges (`ledge_flowers` 1.6).

Rebuilt with `valley2_plan.py --no-mesh` (the terrain, layout and record are byte for byte as before; only
`T_Valley2Mask.png` changes), `valley2_forest.py`, `v2slice_plan.py` and `build_v2slice.py`. The walk flood is unchanged
(it reads the ground only): every quarry, mine, bridge, flat and the island reached from both starts, at the same
distances, 99.9 % of the clearing's dry ground. The game's own grid, which counts the trunks as solids, gained: its
main region 1,397,109 to 1,455,213 nodes, 709 dead zones to 599 (traps 306 to 277). The map thumbnail was taken again.
Pictures (`look_harness.py valley2 --times noon --cams rts120,rts300,eye --no-troops`):
`Saved/Screenshots/VL/harness/valley2before_vs_valley2_noon.png`.

## Still off from the concept

- The concept's cliffs are 8 to 12 m at the map's scale; V2's terraces are 1.5 and 3 m (the brief), the falls' cliff
  13.5 m. From the concept's height they read as lines rather than faces.
- The concept's north bridge stands at the split and carries the island's path itself; V2 has the north bridge on
  the stem and a second short bridge ("tip") 25 m south-east of it.
- No mist at the plunge pool (no looping mist system exists yet; the falls' face and the shore foam are the material's).
- The light is V1's golden hour (the troops' rim light kept), not the concept's noon.

## Left for the redesign (the owner, 7 Dec 2026)

V2 stops after terrain and water: the game is moving to a richer look (`REDESIGN_LOOK.md`), and a 200 m area of V2 is
to be its second look test. Finished here: the heightfield, terraces, quarries' shape, river, lake, falls, bridges,
paths, markers, teams, navigation. Only a basic old-style pass, not tuned further: the forest, cover and rocks
(`ecology()`, `scatter()`), the surfaces (`mat`), the quarries' props, the ruins, the water's colours.

What the dressing tools can read:

- `SourceArt/valley2_terrain.npz` (1280 x 1280, row 0 = south, a cell 0.5 m, cell (j, i) centred at
  x = -320 + 0.5 (i + 0.5), y = -320 + 0.5 (j + 0.5)): `h` (m, quarter and eighth slabs), `mat` (V1's `SLOTS` index:
  0 grass, 1 dirt, 2 stone, 3 gravel, 4 mossy stone, 5 cobble, 9 path), `tint` (grass 0..3, shade to sun), `water`
  (the level, NaN on dry ground), `wet` (0..255: moisture).
- `SourceArt/Valley2/T_Valley2Mask.png` (row 0 = north): R tree density, G cover density, B rock density, A moisture.
- `SourceArt/valley2.json`: `rivers` (a reach: x, y, level, width every 4 m), `lake` (level, shore polygon, plunge),
  `falls` (lip, height), `places.bridges`, `places.quarries` (centre, floor, shelf), `buildable`, `markers`, `teams`.
- In the plan, `playable()` returns more per-cell fields than are saved (`foot`: under a face; `brink`: a ledge's
  edge; `drop3`: the local step; `sunf`: sun-facing; `ledge`: the quarries' benches; `pathd`: metres to a path;
  `dwater`: metres to water; `csd`: metres to the clearing's edge; `pit`; `face`: the falls' cliff band): rubble under
  faces is `foot`, moss in shelter `sunf < 0` or `wet`, plants on edges `brink` and `ledge`. Add them to the `.npz`
  in `main()` when a tool wants them.
- `Saved/Valley2/scatter.json` + `scatter.f32` (not in git; the plan writes them): a mesh's x, y, z, yaw, scale.

## The redesign's slice (phase B, 7 Dec 2026): tried, measured, taken out again

`Tools/redesign/v2slice_plan.py` + `build_v2slice.py` put a slice of V2 into the new look inside this level:
x -320 .. -80, y -240 .. 80 (240 x 320 m: twelve whole 80 m ground chunks, the smallest block of them that holds the
west quarry, the south-west base, the west bridge and the terraces between). The slice's heights are V2's own, so
navigation, pads and the walk flood did not change. What it did: the twelve ground actors took `M_RD_Ground` meshes
(masks at 25 cm from `mat`, `wet`, the paths, the water's banks, the quarry's yard); 5,627 cut blocks faced every
face a metre high or more; 44,108 things were dressed by rule (thinned beside V2's own cover); 2,068 blockers; the
quarry got the kit's crane, shed, cart, pallets and lantern posts (V2's own mine actor kept).

**It failed the frame cap by far and is not in the level.** At the 300 m view at noon in a plain match with 200
troops fighting: with the slice 6.6 fps (GPU 189 ms, render thread 236 ms), and the untouched north-east 10 fps
with it in the level; without it 31 fps (GPU 15.6 ms, render thread 32 ms) and the north-east 52 fps (11.9 / 19).
The cost is the level's as a whole, not the view's, which points at the shadow maps or the Lumen scene taking the
dressing (a million quads of small separate boxes in Nanite: flowers, rubble, facing), not at what is on screen. Not
found yet. `UNDO=True; exec(build_v2slice.py)` took it out; the committed level is V2's own.
Pictures of it while it was in: `Saved/Screenshots/VL/harness/valley2_sheet.png`, `valley2_vs_valley2ne_<time>.png`,
`valley2_vs_valley_<time>.png`.

Not done in the slice: the taller terrace faces (6 to 9 m: they need the plan's terraces and ramps authored again,
with the walk flood), trees into the forest's instances beyond what V2 already has there (V2's trees are already
`AVLForest`'s), taking V2's old cover out of the slice, the bridge's timber, the walk check.

> **Correction (7 Dec 2026, late): the slice did not fail; the measurement did.** The 6.6 fps / 189 ms GPU reading was
> taken while a Shipping package was cooking on the same machine (free memory was down to about 1 GB): every number of
> that hour, with or without the slice, is that cook's. Profiled again with nothing else running, in a plain match
> after a warm-up block (`Tools/redesign/v2slice_profile.py`), the 300 m view at noon with 200 troops is 60 fps: GPU
> 7.3 ms, render thread 12.8 ms, and switching off the virtual shadow maps, Lumen, the distance-field AO or Nanite in
> turn moves the GPU by under a millisecond each (only all shadows off moves the render thread: 12.8 to 3.8 ms). In the
> same level and the same run of the harness: the slice GPU 16.2 ms, render thread 8.9; the untouched north-east GPU
> 17.0, render thread 6.3 (the machine was loaded by another build: both read high alike). **Within the cap: -0.8 ms GPU,
> +2.5 ms render thread.** The slice is in `L_ValleyV2` (alone on the machine: 58 fps, GPU 8.0 ms, render thread 7.3).
> The baked dressing therefore stays as it is (small decor out of the distance fields and the Lumen scene, pebbles culled
> at 60 m, flowers and ferns at 170 m); instancing it is no longer needed for the frame, only for memory on whole maps.
> The slice's grass takes V2's depth of green (`GrassTint` 0.39 / 0.56 / 0.36) so it is no lighter rectangle from 500 m.
> The smoke walk: four swordsmen ran from the south-west town to the quarry's door (120 m) and stood on its floor.
> Sheets: `Saved/Screenshots/VL/harness/valley2s_sheet.png`, `valley2sne_sheet.png`, `valley2s_vs_valley2sne_<time>.png`,
> `valley2s_vs_valley_<time>.png` (taken on a trial copy of the level, before the grass tint).
> Still not done: the taller terrace faces, V2's old cover taken out of the slice, the kit's mine portal, the bridge.
