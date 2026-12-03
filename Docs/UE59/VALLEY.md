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
| All of it | `sh Tools/ue59/valley_rebuild.sh` | Plan, bake, level, forest, river: about 12 minutes with the editor open. |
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
  neighbour is lower), coplanar faces joined: the playable ground is 2.52 M triangles for 1.64 M columns (heights in quarter slabs). The editor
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
- The hill's path climbs on a raised causeway of stone steps where the slope is steep, rather than the picture's
  earth path lying on the hillside.
- The bridge is small in the hero view, the stream has no falls or foam, the far woods are a leaf blanket rather than
  crowns, and the meadow under the camera is denser with flowers than the picture's.
