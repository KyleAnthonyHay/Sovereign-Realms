# The Valley (Lanternwick Vale): the UE 5.9 trial's new world

Phase B of `AUDIT.md`: a new, playable map built on 5.9's systems after `References/UE59/valley_reference.png`.
Level `/Game/Maps/L_Valley`, map key `valley` (MenuOrder 80). The old maps and their assets are not changed.

## How it is made

| Step | Where | What |
|---|---|---|
| The plan | `Tools/ue59/valley_plan.py` (the tools' Python, numpy) | The heightfield in blocks of 50 cm (1280 x 1280: 640 m square), the stream, the paths, the terraces, the building sites, the mask of what grows where, the layout (`SourceArt/valley.json`), and the meshes' quads. `--preview out.png` draws the plan from the hero camera; `--walk` floods the walkable ground from the player's start. |
| The camera | `Tools/blender/valley_cam.py` | The hero view: the reference's viewpoint (the same functions as the other maps' `*_cam.py`). |
| The bridge | `Tools/blender/assets/valley_bridge.py` | `SM_ValleyBridge`: a plank deck with rail fences on two stone piers, a lantern post a corner (Blender, voxlib). |
| The level | `Tools/ue59/build_valley.py` (in the 5.9 editor) | Assets, terrain bake, the level. |
| The forest | `Tools/ue59/valley_forest.py` | The PCG graph, then the bake into the level's `AVLForest`. |
| The water | `Tools/ue59/valley_water.py` | The stream as a River of the Water plugin (`MODE='sheet'` goes back to the block sheet). |
| All of it | `sh Tools/ue59/valley_rebuild.sh` (macOS, Git Bash), or `python Tools/ue59/valley_rebuild.py` | Plan, bake, level, forest, river: about 12 minutes with the editor open. One Python driver for both machines (the plan in `Tools/.venv`'s Python, the editor's part through `Tools/ue_py.py`); every step's result is checked and the first failure stops the run with a non-zero exit code (a PCG forest that does not appear within `--forest-timeout`, 420 s, stops it before the bake). The whole output is in `Saved/Logs/valley_rebuild.log`. `--no-plan`, `--no-forest` and a list of steps (`assets,terrain,level`) rebuild a part. |
| Pictures | `python Tools/valley_shots.py [--compare] [--smoke] [names]` | From the game itself; `--compare` writes the hero view beside the reference. |

## The scale

The first plan read the scene off the picture at the buildings' size (a cottage 130 px wide): a bridge 69 m away and a
knoll 19 m high. The owner found it compressed. Units and buildings keep their size, so the land grew round them, 2.5
times: the bridge is 207 m from the camera, the village hill 44 m high, the right hillside 90 m, the valley floor some
150 m wide. Only the meadow under the camera kept its distance, so its flowers, fence and framing trees stay large.
The hill's four cottages are scenery (not buildings of the match) at 1.6 times a farm cottage, so their roofs and
windows read from the camera.

## Slabs: the heights' quarter step

The owner (2 Dec): the land read "like steps everywhere, even the mountain", every step a whole block. The footprint of
a block stays 50 cm, but every height of the ground is now a multiple of a quarter block (`slabs()` in the plan): a
column is whole blocks topped by at most one half slab (25 cm) and one quarter slab (12.5 cm). So a gentle slope is a
stair of shallow slabs, a path climbs in 12.5 and 25 cm steps, and a cliff is still whole-block faces. The lands round
the map step in a quarter of their own block (1 m blocks: 25 cm; 2 m: 50 cm; the far hills' 8 m: 2 m; the snow
range, now 8 m blocks: 2 m). Slab tops are the same top surface and vertex colour as blocks; a low step's side is turf.
The mesher keys heights to the eighth of a metre (faces still joined, hidden faces still never made); the ground is
2.52 M triangles in 64 Nanite chunks (0.93 M with whole-block steps), the scenery 3.8 M in 26.

Units step 58 cm (`UVLGrid::StepHeight`); the plan's `--walk` steps 50 cm, so it is the stricter of the two. A step of
a whole block and a quarter (62.5 cm) no longer passes where whole-block rounding used to give 50: the north mine's path
was cut off by its hillside and now runs on into the mine's floor in a cutting.

## The owner's second pass (2 Dec, evening)

- **The map's edges** (black voids along every edge, under the ring's crowns and the 2 m leaf blanket). The mesher
  never drew a wall where a grid met its hole or its edge: a hole counted as infinitely high. So wherever the land
  beyond was lower (the meadow under the ring's 7 m crowns, the 1 m ring under the 2 m blanket, the ring under the far
  hills), one looked through the missing wall into the void under the tops. Now `seams()` gives every grid (the
  playable ground, both rings, the far hills) its heights padded by a cell a side: a hole's border column and the row
  beyond the edge hold the lowest top of whatever grid really lies there (finest first) less a margin, and
  `mesh_chunk` draws a wall down to it. Every seam is closed from both sides, whichever is higher (a wall that runs
  below the neighbour's top is hidden under it). The 1 m ring's zone is now the 2 m ring's zone cell for cell, and the
  far hills' hole is the ring's square exactly, so no column is in two grids or in none (the slivers where the coarse
  blocks met the fine). The playable ground's edge keeps at least its old 8 m skirt.
- **Gentle slopes** (they read as dark step lines). Where the land is gentle (under a quarter slab in two blocks, the
  terraces, the fields' banks, the crags and the ravine left alone) it is blurred (3 m) before it is quantised, so its
  steps run in long clean lines rather than jagged ripples; and gentle ground steps in **eighth slabs** (6.25 cm):
  twice as many lines, each casting half the shadow, so the slope reads as a grain rather than stripes. A riser of a
  quarter slab or less is now drawn in its top's own surface and colour (97 % to 88 %), a faint line instead of a dark
  turf band. The mesher keys heights to the sixteenth of a metre. The flats take their heights from the ground before
  the blur, so nothing on them moves. (The meadow under the camera is a plane at 9 %: it keeps its step lines, finer.)
- **Slopes from far up** (5 Dec, "banding when zoomed out all the way"). Each low riser faces the horizon and is lit
  as a wall, bright towards the sun and unlit away from it, between treads lit as ground; from the overview that is
  thousands of lines a fifth of a pixel wide and the renderer keeps their moire: broad bands along the contours (the
  direct light alone: there with shadows, AO and Lumen off, gone unlit). `M_ValGround` is `M_Voxel` whose shading
  normal eases to straight up between 200 m and 600 m from the camera; the ground meshes' grass, path, gravel,
  cobble, dirt and mossy stone use instances of it (`Tools/ue59/valley_ground_material.py`; the bake does too). Rock
  and the grass's tall sides keep `M_Voxel`. Close in nothing changes.
- **The river from far up** (5 Dec, "the water breaks when zooming out"). What draws the River is the water zone's
  quadtree mesh (not the river's static mesh: with `r.Water.WaterMesh.Enabled 0` there is no water at all), and its
  tiles grow with the distance: from about 400 m a tile was wider than the stream and it broke into straight-edged
  patches with dry bed between. `r.Water.WaterMesh.LODScaleBias=80` (`Config/DefaultEngine.ini`) keeps the finest
  tiles out to the furthest overview.
- **Paths' banks** (the hill's causeway stood on a sheer wall). Every path in `PATHS` is stamped in the same way:
  the walkway keeps its width and height; beyond its edge the ground may differ from it by at most `SHOULDER`
  (0.75 m a metre, a block per 1.3 blocks), a soft clamp (`tanh`) that eases into the natural ground at the toe and
  fades out with no seam. A raised path stands on a grass bank, a cut path has its sides sloped back; steep banks turn
  to stone as the terraces do. The flats, the towns, the mines and the stream keep their ground; a later path's bank
  never cuts an earlier walkway. Trees and rocks are kept off the walkway only, so the banks carry grass and flowers.
- **Ground cover**: grass, tall grass, then a few flowers (was a flower carpet with a tuft in thirteen). The PCG's
  plants are three kinds now, read from `T_ValleyCover` (R short grass `SM_GrassTuft_A/B/C`, G tall grass
  `SM_TallGrass_A/B`, new in `Tools/blender/assets/nature.py`: thin blades to 0.95 m, three greens, straw tips, B
  flowers `SM_Flowers_A..D`). `ground_cover()` in the plan: where the old plants grew, about 45 % of their number,
  60 / 30 / 10; flowers in small patches (about 6 % of the old flowers); tall grass also along the paths' banks and
  fences, the stream's banks and the woods' rims; a thin sprinkle of short grass on the open grass everywhere. The
  channel holds the share of a kind's points kept (`v = 0.25 / (1 - f)`), so density follows the plan linearly.
  Counts: see the commit.
- **Feathered edges**: the open lands' clearing (the meadow, the lea, the fields, the terraces, the banks) is blurred
  over 8 to 15 m and broken by noise, so woods thin out into scattered trees and the cover fades out irregularly, with
  stray trees, tufts and flowers beyond. Hard edges stay at the walkways, the water, the flats, the mines and the towns.
- **The towns' character** (`TOWNS`): a clear core round the castle (34 m), the farms (17 m) and the start and rally
  points; outside it low rises (a quarter and a half slab) and dips (a quarter) in broad shapes (every 6 m footprint
  of both pads still level within 30 cm), worn lanes of path flush with the ground from the castle to the farms and
  the ways out (the crest's road and the mine for the player; the enemy's road and its mine), copses and lone trees,
  bushes, boulders on the pads' rims only (builders cannot clear a boulder), patches of tall grass and flowers,
  livelier grass tints; landmarks at the pads' edges (a well
  and a ruined arch for the player, a hay stack and a ruin for the enemy). No fallen logs: there is no log mesh yet.

## Building on slabs, and the flats

- **Placement** (`UVLConstruction::CheckPlacementImpl`): a footprint is level when every plate under it is within
  `VLBuild::LevelTolerance` (30 cm) of its middle, so a half or a quarter slab never blocks a building (unchanged).
  New: the building stands at the highest open ground under its footprint, so no slab pokes up through its floor. On
  ground of whole blocks that is the middle's height, as before; on the older maps' smooth slopes a building can stand
  up to 30 cm higher than it did. Mines are left as they were (they stand into their hillside).
- **Flats** (`PADS` `flat_*` in the plan): level ground to build on, each at the median of the ground it covers on a
  quarter slab, no trees, rocks or flowers on it (the plan's mask): the valley floor's meadows `flat_n` (by the north
  bridge, 28 x 22 m), `flat_v`, `flat_e`, `flat_s`, and plateaus on the terraced village hill `flat_k1..3` (walled
  edges). The two towns are flat pads of 110 x 140 and 124 x 110 m. `valley.json`'s `buildable` lists them all.

## The 5.9 systems

- **Geometry Script, baked.** The plan writes each chunk's visible faces only (tops; a side only where the
  neighbour is lower, and down to the next grid at a seam), coplanar faces joined: the playable ground is 3.06 M
  triangles for 1.64 M columns (heights in quarter slabs, eighth slabs on gentle ground). The editor
  appends them to Dynamic Meshes (`append_buffers_to_mesh`, a material a slot, vertex colours for the grass's
  patches, the walls' cool stone and the far lands' relief) and bakes static meshes
  (`create_new_static_mesh_asset_from_mesh`): 64 ground chunks of 80 m with complex-as-simple collision, tagged
  `Ground`, so the path grid, the fog and building placement see exactly the blocks one sees. Terraces, retaining
  walls, steps, the stream's bed and the mines' hill are all this one heightfield. The lands round the map are the
  same mesher at coarser blocks, without collision, tagged `Backdrop`: a ring to 760 m (1 m blocks with every crown a
  dome near the map and in the hero view's sector, 2 m under a leaf blanket elsewhere), far hills to 3.6 km (8 m),
  the snow range 3 to 5.9 km north (8 m). 3.8 M triangles of scenery in 26 meshes.
- **PCG, baked.** `PCG_Valley`: World Ray Hit Query (only actors tagged `Ground`, complex collision) -> a Surface
  Sampler a kind (trees, flowers and grass, bushes, rocks) -> Sample Texture of the plan's mask `T_ValleyMask`
  (R trees, G flowers, B rocks, A bushes: the rules live there: no trees on paths, sites, the meadow, the water, the
  fields; woods and glades; flowers on the meadow, the banks and the terraces; rocks along the ravine) -> density x
  noise -> Density Filter -> Transform Points -> Bounds -> Self Pruning -> Static Mesh Spawner. The result is handed
  to the level's `AVLForest` (trunk and crown a tree, undergrowth) and to rock actors, and the PCG volume is
  removed: nothing generates at run time, felling and clearing work as on every map.
- **Nanite.** Every terrain and scenery mesh is Nanite (all triangles kept; the fallback is the full mesh).
  *Corrected on 4 Dec 2026:* until then none of them was. `bake()` set `enable_nanite`, but 5.9's
  `GeometryScriptCreateNewStaticMeshAssetOptions` also carries a `nanite_settings` struct (`FMeshNaniteSettings`)
  whose `enabled` defaults to False, and `CreateStaticMeshUtil.cpp` copies that struct onto the new mesh when
  `enable_nanite` is set: all 90 meshes were saved with `NaniteEnabled=False`. `bake()` now fills the struct
  (`enabled`, `keep_percent_triangles` 1, fallback target `PERCENT_TRIANGLES` at 1.0, `generate_fallback` enabled)
  and checks each mesh after saving it (Nanite on, valid Nanite data, the fallback's LOD 0 = the source's triangle
  count), raising otherwise. The rebake of 4 Dec: 64 ground chunks (3,113,084 triangles) and 26 scenery meshes
  (3,778,932), 6,892,016 Nanite triangles for 6,892,016 source triangles; the two water sheets are not Nanite, on
  purpose. The PC draws them as Nanite; the Mac's profile keeps `r.Nanite=0` and draws the fallback, every triangle
  of it: measured at a verified 1920 x 1080 in the hero view on an M5 Pro, `r.Nanite 1` cost 1.6 ms of GPU
  (31.2 against 32.7 fps, three back-to-back pairs; the README's *Performance*, "The Mac on the Valley").
- **Lumen and Virtual Shadow Maps** as on every map; the sun's shadows reach 1.2 km.
- **Water plugin** (the owner's later decision). The stream is a `WaterBodyRiver` along the plan's spline with its
  width, depth and flow a point. Findings on block terrain without a Landscape:
  - It cannot carve: there is no Landscape. `affects_landscape` is off; the bed is the plan's.
  - The water zone's own mesh drew nothing here. The river's static mesh mode
    (`set_water_body_static_mesh_enabled`) draws, with the plugin's LOD river material.
  - The game's truth stays the flat sheet `SM_ValleyWater` tagged `Water` (path grid, fog, shores): kept for
    queries, not drawn.

## The match

Two sides out of the hero view's frame: the player's town on a plateau west of the village hill (its watch tower is
the tower on the hill's crest), the enemy's on the highland east of the meadow. A mine in the hillside behind each
town, a neutral one in the right hillside's rock. Two crossings: the wooden bridge in the middle and a small bridge
upstream on the way to the neutral mine. Paths join them all (`PATHS` in the plan); the plan's `--walk` reaches every
one of them from the player's start.

## The look (2 Dec)

- The snow range: 8 m blocks, eleven sharp peaks (`PEAKS`, read off the reference's skyline: the highest a little left
  of the middle, 635 m) carved by ridged noise over a low ridged band; snow above about 250 m and on gentler ground a
  little lower, the steep faces bare rock.
- The far hills keep their height: ridges of 105 m (from 62) were tried and hid the snow range behind one wall.
- Sky: no block clouds (the plan's `sky.clouds` is empty); the level has the engine's `VolumetricCloud` (its default
  material, 3 to 7 km up). It costs GPU time and the real-time sky light's capture (about 3.5 ms measured on an older
  map); remove the `Clouds` actor in the level's Light folder to go back.
- Sun 22 degrees up, warmer; the sky's luminance bluer; a second height fog (`second_fog_data`, dense low, thin 60 m up)
  for the haze between the far ridges.
- The hill's four cottages are twice a farm cottage, with green roofs (`MI_Val_roofgreen` on their roof slot).
- Woods with more glades: the mask's clusters are tighter and the PCG prunes trees 5.6 m apart (was 4.3), so crowns
  stand apart.

## Still off from the reference

- The sky is warmer and hazier than the picture's clear blue; the volumetric clouds are faint, high streaks rather than
  the picture's few white cumulus.
- The hill's path still climbs above the hillside where the slope is steep (now on a grass bank rather than a sheer
  wall), rather than the picture's earth path lying on the hillside.
- The bridge is small in the hero view, the stream has no falls or foam, the far woods are a leaf blanket rather than
  crowns, and the meadow under the camera is denser with flowers than the picture's.

## The paths' landings at the bridges (9 Dec 2026, the owner: "this path should be smooth at this bridge")

The north bridge's east end: troops stood at the foot of the path to the hill's mine. A path climbed from a bridge's
very end at its leg's grade, and the rule that nothing stands up into a deck then cut its first 2.6 m back down to the
deck, so a lip stood where the cut stopped, grade x 2.6 m high: 62 cm there, 50 cm at the wooden bridge's east end, 88
to 100 cm at its west end (the hill's stair). Units step 58 cm. The plan's `--walk` never saw it (it found a way round
over the grass beside the path) and the game's `vl.Bridges` said 2 of 2 for the same reason.

- `valley_plan.landed()`: a path that starts or ends on a bridge's end gets a node `LANDING` (2.4 m) along at the
  deck's height. Rounded, the path lies level with the deck for 1.5 m and then climbs in quarter slabs.
- The deck's rule leaves the walkways alone (`& ~walkway` in `playable()`).
- Steps along the paths within 12 m of a bridge's end are now 12.5 cm, 25 at most (were 62, 50, 100). The legs are a
  little steeper for it: the north bridge's east path 27 % (was 24.5), the hill's stair 39 % (was 33).
- Rebuilt without a whole rebuild: the plan, then only the seven ground chunks it changed
  (`ONLY=['SM_ValleyGround_3_2', ...]`, `STEPS=['terrain']`), then the level's own things that stood on the moved
  ground (130 plants, five trees, eight boulders, three lantern posts) moved by the ground's change. The stream, the
  forest and the rest of the level are as they were. In game: eight swordsmen ran from the west bank over the north
  bridge and up the path without stopping (before, all eight stood at the lip); the wooden bridge is walked straight
  (28.6 m for 28.6 m; was 29.3).

## The player's mine behind its base (9 Dec 2026, the owner: "the mine should be behind the base, just like it is from the opposite side. It keeps it balanced")

The enemy's mine stood 58 m straight behind its castle, on the side away from the foe; the player's 100 m north of its
castle, beside the town. Now the two are mirrored.

- `MINES["mine0"]` is (-288, -30), yaw 90 (was (-215, 72), yaw 0): 58 m west of the castle at (-230, -30), its mouth to
  the east, to the town, its floor at the town's 40 m. The mine's floor and the town's pad are one level: from the
  start to the mouth no step at all (`--walk`: 65 m). Its crag (`ROCKS`) moved with it to (-302, -30), as the enemy's
  at (312, -235): the mound stands against the map's west edge, 18 m beyond the buildable pad (the enemy's 11 m).
- The town's lanes: the one north to the old mine is gone; one runs west from the castle to the mouth (the enemy's
  mirrored), and a short one north-east to the well.
- The old site (north of the town) is a wooded hillside again. With the mine's floor and crag gone a straight scarp of
  3 to 4 m showed across it (the stream's level, which the hills' height starts from, steps where the nearest leg of
  the stream changes): the ground is eased over it there (`heal` in `playable()`). The scarp is still there further
  north-west, in the woods towards the map's corner, as it always was.
- The mine's cart and lamps go with the mine (the layout); `--walk`'s `mine0` is the new mouth. The code knows the
  mines by their tags (`Team:0`, `Mounded`, `Name:Gold Mine`), not by place: nothing in `Source/` changed.
- Rebuilt: the plan; the six ground chunks and the one ring mesh it changed (`SM_ValleyGround_0_3..5`, `_1_3..5`,
  `SM_ValleyRing_1_1`: `STEPS=['terrain']`, `ONLY=[...]`); the masks `T_ValleyMask` / `T_ValleyCover` (they also take
  in the bridges' landings of the same day); then the level, the forest and the river by the driver
  (`valley_rebuild.py level --no-plan`). The PCG gave the same forest elsewhere (1,262 trees and 22,369 plants, were
  1,272 and 22,394; 237 boulders, were 236). In game: six swordsmen ran from the start to the mouth and stood there.
