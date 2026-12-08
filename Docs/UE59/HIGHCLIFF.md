# Highcliff Reach: the redesign's first whole battle map

A battle map in the redesign's look (`REDESIGN_LOOK.md`, `References/StyleRefs/STYLE_GUIDE.md`), after the owner's concept
picture of 8 Dec 2026 (`References/Redesign/highcliff_concept.png`): tall layered voxel cliff plateaus, a turquoise river
from a mountain lake and its waterfall down to the sea, two stone arch bridges, a cottage with a smoking chimney, a ruined
watchtower on a far ridge, snow mountains behind, golden hour. Level `/Game/Maps/L_Highcliff`, map key `highcliff`
(Battle, MenuOrder 100), the AI's markers `SourceArt/highcliff.json`.

The owner's brief: elevation first (huge mountains behind, hills, valleys, streams, ruins), love for the little things
(barrels, paths, ruins, bridges), a deeper green than the mine test, mines that sit in the land, not cut-outs.

## The map

560 m square, +X east, +Y north, the sea at level 0. **Mirrored across the diagonal y = x** (the river's line): the two
sides are the same ground, metre for metre (every noise is read at a point's mirror), and the walk check gives the same
distance from either start to its own things.

| Level | What stands there |
|---|---|
| 0 | the sea in the south-west: a beach of pale sand and shingle under the sea cliffs, sea stacks, two rowboats drawn up |
| 1 to 11 | the river's meadows (10), Keep Rock's low ground (11), the bridges' decks (10.4) |
| 16 to 19 | the mountain lake (16) and its shores (18), the terraces between the river and the bases (19) |
| 21 | the top of Keep Rock: the old keep's ruins |
| 32 | the bases' plateaus (north-west, the player; south-east), the west and south mesas (the cottage, the sheepfold) |
| 40 to 130 | the mountain walls of the north and east edges, tiered stone with pines on their ledges (not walkable) |
| up to 400 | the mountains beyond (scenery), snow above about 160 m |

- **The river** leaves the lake at its south-west, falls in pools and small drops (pool and drop, 0.5 to 1 m falls,
  plunge pools), splits round **Keep Rock** (the island: a 10 m sheer rock on a low ring of meadow) and reaches the sea.
  A stone **arch bridge** crosses each arm (three arches, two piers with cutwaters and refuges): both bridges land on
  the island, so the middle is a chokepoint and the island the objective.
- **The waterfall** drops 34 m out of the north wall into an alcove of the lake; a stone **footbridge** crosses the
  alcove's mouth, so the north shore is a way round.
- **Four mines**, each a portal cut into a face with the hill built up over it, cut benches stepping up at its sides,
  a worn yard, a track and a cart, spoil heaps, lantern posts:
  - each base's own, in the mountain wall behind it (124 m from its start);
  - the **Falls Mine** (neutral) at the lake's far corner, reached round either shore (448 m from both starts);
  - the **Keep Mine** (neutral) in Keep Rock's north-east end (322 m from both starts).
- **Ramps** climb every level at 11.5 % or less: the bases' road switchbacks down the terraces to the west bridge (149 m);
  Keep Rock's top is reached by a ledge cut along each of its flanks (82 m each), meeting at its south-west tip.
- **The cottage** (smoke from its chimney) on the west mesa over the sea; **the sheepfold** on the south mesa; **the
  watchtower** ruined on the east mountain's shoulder, outside the map.

## How it is made

| Step | Where | What |
|---|---|---|
| The plan | `Tools/redesign/highcliff_plan.py` | the landform (control points cut into benches with sheer risers, paired so two drops make one taller face), the mountain walls, the coast, the river network (V2's techniques), Keep Rock, the pads, the mines' cuts, the paths, slabs, the walk check. `--walk`: the check alone, with `SourceArt/Redesign/Highcliff/Previews/highcliff_plan.png` (from above, dead ground red) and `highcliff_oblique.png` (as the concept is seen) |
| The props | `Tools/redesign/hcassets.py [--preview]` | the map's own props in the redesign's kit (below) |
| The bake | `Tools/redesign/highcliff_bake.py` | the ground's layers (25 cm masks), the cliffs' facing, the dressing, the trees, the props' places, the layout, the scenery and water quads |
| The level | `Tools/redesign/build_highcliff.py` in the editor | STEPS `materials`, `props`, `meshes`, `terrain`, `level`, `forest` |

Rebuild everything (the editor open on the project, its Python bridge answering):

```sh
Tools/.venv/Scripts/python.exe Tools/redesign/hcassets.py
Tools/.venv/Scripts/python.exe Tools/redesign/highcliff_bake.py
python Tools/ue_py.py -c "SAFE_ROOT=''; exec(open(r'<abs>/Tools/redesign/build_highcliff.py', encoding='utf-8').read())" 7200
python Tools/look_harness.py highcliff
```

## The terrain craft

- **Benches.** `LEVELS` (1, 4.5, 10, 19, 32, then the mountains' tiers). The smooth land is Shepard interpolation of
  control points (each a third of the way up its bench, so the noise keeps it there); where it crosses a level the
  riser is a sheer face (`rho` 0.006), or a slope where `soft` is 1 (the river's banks, a fifth of the land by noise).
  Every second riser is drawn towards the next (`pair`, up to 0.45 on the map, 0.9 on the mountain walls), so the 13 m
  face of the bases' plateaus and the 9 m one under the terraces come close in places as one stepped cliff of 22 m.
- **The mountain walls** rise from a foot that wanders round the north and east edges, 84 m in the first 46 m and on
  to 400 m, ridged noise and eleven peaks (to 720 m, snow above about 160 m) from 60 m beyond the foot; benched like
  the map, pair 0.6: tiers of 6 to 10 m faces with ledges deep enough for pines.
- **The river**: V2's network (`Docs/UE59/VALLEY_V2.md`): a stepped bed from each reach's profile (reach slope 0.4 %,
  falls of a slab multiple 0.5 to 1 m, plunge pools half a fall deep, three quarters of the width long), bends (outer
  scour, inner bars), curl meanders on the stems (not the arms: they keep the island's shape), banks laid back
  (shoulder = max(3 m, 1.5 |dh| / tan 34)), narrower on steep stretches, never rising downstream.
- **Paths** keep their 3 m walkway and a grade of 11.5 %; beyond it the ground eases to them at 0.6 m a metre (slab-stepped
  banks, never a sheer wall), except the ledges cut along Keep Rock (`LEDGE`), which are cut into the face.
- **Mines** (`MINES`): a 4 x 6.5 m slot into the face for the tunnel (ground a unit walks on; its roof is the baked
  `TunnelRoofs` and the portal's lagging), the rock built up 5 to 7.5 m over the mouth, a level yard 18 m out, cut
  benches of 1.5 m stepping up at its sides; cut-stone facing (`lookmine_plan.facing`) on every face within 19 m.
- **Rock facing** (`highcliff_bake.rock_facing`): natural columns over every other face a metre or more high: columns
  0.6 to 1.5 m wide, each standing out by its own 4 to 42 cm, blocks taller than wide, the top flush, a hand proud or a
  step low (a broken lip); pale by the sea; bigger and plainer on the mountain walls (1 to 2.5 m columns, blocks to 4 m).
- **Ecology** (`highcliff_bake.ecology`): moisture from the landform and the water, the slope's aspect to the noon sun,
  lobed groves where the land suits them (wet hollows, cliff feet, banks, the mountains' ledges), lines of trees under
  cliffs and along water, single trees on the plateaus; conifers (the redesign's pines) high and on cold shaded slopes,
  the game's broadleaf trees in the valleys; nothing on the bases' pads, paths, yards, bridges' ends, beaches or Keep
  Rock's top.
- **Dressing** (`rddress`): the ground's layers and every small thing by rule; plants thin away from paths, water and
  woods. Plants go to the level's `AVLForest` (instanced, cleared under a new building, culled: grass 110 m, tall grass
  150 m, ferns and flowers 170 m); stone (rubble, cut blocks, set stones) is baked in 80 m chunks, pebbles in 28 m
  chunks drawn to 60 m; decor taller than 15 cm has its cell blocked (`SM_Highcliff_Decor_Col`).

## The props (`hcassets.py`)

- `SM_RD_ArchBridge`: three segmental arches (voussoirs alternating long and short), two piers with cutwaters both
  ways and a refuge over each, spandrels in courses, a string course, a deck of set stones flush within a centimetre,
  parapets in courses with lifted and gapped coping, end posts, ivy. Collision = its faces (the deck is walked on).
- `SM_RD_FootBridge`: one wide arch, low parapets.
- `SM_RD_Cottage`: stone walls in courses with quoins, a plank door with iron straps under a heavy lintel, a stone step,
  lit windows with mullions, open shutters and a flower box, a terracotta roof with moss, barge boards, ridge tiles, a
  chimney stack with two pots (its smoke: the game's `NS_Chimney_Smoke`), a woodpile under a lean-to, a bench, barrels,
  a water butt, a cart wheel against the wall, a lantern on a bracket.
- `SM_RD_KeepRuin`: four broken walls in courses (ragged tops, holes, a fallen stretch spilling out), a gateway arch, a
  corner tower's octagonal stump with arrow slits, rubble heaps, a fallen column, an old well's ring, ivy; blockers on
  every standing wall.
- `SM_RD_WatchtowerRuin`, `SM_RD_Sheepfold`, `SM_RD_Signpost` (carved boards), `SM_RD_Rails`, `SM_RD_Spoil_A/B`,
  `SM_RD_Pine_A..C` (trunk and tiers), `SM_RD_Boulder_A..C`, `SM_RD_Rowboat`, `SM_RD_Woodpile`.

## Numbers (8 Dec 2026)

- The plan: 1120 x 1120 columns of 50 cm, heights -8 to 127 m in the map; the bake: 49 ground chunks (673 k quads,
  collision = their faces), 110 k rock and 7 k cut facing blocks in 54 chunks, 181 k things dressed (stone baked: 42
  chunks of 80 m, 294 pebble chunks of 28 m; plants 135 k in the forest), 433 vines, 12.5 k decor blockers, 2.5 M baked
  quads in 466 meshes; the scenery 1.2 M quads in 20 Nanite meshes (2.4 M triangles); 2,132 trees (the
  game's `SM_Tree2_*` and the redesign's pines); 149 props, 93 lamps.
- **The walk** (`highcliff_plan.py --walk`, steps of 50 cm): every mine, bridge, the ruins, the mesas and both beaches
  from both starts; 98.8 % of the dry ground below the mountain walls reached; 722 dead zones of 2,692 m2 in all, the
  largest 317 m2 (small ledges and pockets). Walked metres, either start: own mine 124, Keep Mine 339 / 339, Falls Mine
  448 / 448, own bridge 258, the ruins 449 / 449, the other start 674. The game's own count when the map opens: 1,031
  dead zones (449 traps fenced, 582 ledges left open), 1,006,549 grid nodes, the main region 857,738.
- **Smoke** (`Tools/ue59/map_smoke.py L_Highcliff --seconds 120`): up in 13 s, both commanders built 6 and trained
  18 in two minutes, no errors or ensures.
- **The frame** (`Tools/look_harness.py`, 300 m view at noon, 200 troops fighting, a plain match after a warm-up,
  nothing else running): Highcliff GPU 4.53 ms, draw 7.25, game 3.74, 60 fps (capped); the Valley in a plain match
  (`valleyp`) GPU 5.45 ms, draw 5.71, game 3.53, 60 fps. **-0.9 ms GPU against the Valley** (the render thread +1.5 ms).
  No "[VSM] Non-Nanite Marking Job Queue overflow" in the logs.
- Building it: the plan 30 s, the bake 3 min, the editor's import of the 474 glbs 15 to 30 min, the scenery's bake 4
  min, the level and the forest 2 min.

## Lessons

- **A level list fine enough to follow every control point makes contour lines, not cliffs.** The first plan (levels
  every 3 to 4 m) gave thin risers everywhere and no face over 4 m from 300 m; five playable levels (1, 4.5, 10, 19,
  32) with the risers sheer make the plateaus and the tall faces the concept has.
- **The riser pairing (`pair`) sinks a bench under the one below it** when it is strong: at 0.95 the whole west shelf
  (control points at 32 m) came out at 19 and the cottage's mesa stood alone as a pillar. 0.45 on the map is safe with
  control points a third of the way up their bench.
- **Mirror the noise, not only the control points**: read every noise at (min(x, y), max(x, y)) and the coast's angle
  from the diagonal, and the two sides walk the same to the metre.
- **Slab steps on a slope are stripes from the RTS cameras** when their risers are drawn as upright earth: risers of
  half a metre or less are now the ground's own material, lit as level ground (`highcliff_bake.terrain`).
- **Plants handed to an `AVLForest` need their material's instanced-mesh usage**: `M_RD_Plant` had none (the mine test
  baked its cards) and every grass card drew as a grey square (set on 8 Dec).
- **Open land is brighter than a quarry**: the same `GrassTint` read neon in the open; the deep green here is
  `GrassTint` (0.14, 0.24, 0.055) and the cards' own instance `MI_HC_plants`; the cut stone read white beside it, so
  the cliffs take `MI_HC_rock` (a mid grey, a little warm) and the paths a warmer earth (`T_HC_path`).
- **Put the golden-hour sun across the judging cameras, not behind them**: the level's midday sun (`SUN_NOON`) is
  what `UVLDayNight` turns to the golden hour (62 degrees further round, 20 degrees up). With the midday at bearing 170
  the low sun stood behind the harness's cameras (looking north-north-east) and the long shadows fell away from them,
  hidden; at 230 the golden sun comes from the west-north-west across every view.
- **A harness focus needs ground at or under its own height behind it**: the battle and eye cameras stand 15 to 24 m
  back at the focus's height plus 1.7 m, and from the meadow under the terraces they were inside the slope. The hero's
  park is dropped from 22 m: a park on the 32 m plateau put him under the ground and the camera went back to him in
  the dusk and night blocks.
- **The import is the slow part**: 474 glbs through Interchange took up to half an hour; re-import only what changed
  (`ONLY=['SM_Highcliff_Ground']`).

## Open

- Keep Rock's river ring still reads a little round from 500 m (the arms wander with the curl now, but are near mirror images).
- The golden hour is the day and night's redesign look: warmer than noon but nowhere near the concept's orange gold; the
  grass is a cool deep green (asked for), the concept's a warm yellow-green.
- The mountain wall inside the map is a tall tiered face with pines on its ledges; the peaks beyond only show from the
  low, far views (the RTS cameras look down past them).
- The eye-level views are a bonus and were not tuned beyond the grass and the stripes.
- The waterfall has no mist (no looping mist system yet).
