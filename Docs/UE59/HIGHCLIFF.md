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
| 13, 16.5 | Keep Rock's rock steps and its shelf half way up |
| 21 | the top of Keep Rock: the old keep's ruins |
| 32 | the bases' plateaus (north-west, the player; south-east), the west and south mesas (the cottage, the sheepfold) |
| 39 to 52 | the wooded shelf of the north and east edges: a 7 to 10 m rock band at the foot, then low ledges with pines (not walkable), level for 330 to 510 m behind the foot (third pass) |
| up to 560 | the slopes and the snow peaks beyond the shelf (scenery, from about 400 m outside the map's side), snow above about 118 m |

- **The river** leaves the lake at its south-west, falls in pools and small drops (pool and drop, 0.5 to 1 m falls,
  plunge pools), splits round **Keep Rock** (the island: a lobed rocky outcrop with a shelf and rock steps on its
  sides, on rolling low ground with groves; the arms a long lens pointed where they part and meet) and reaches the sea.
  A stone **arch bridge** crosses each arm (three arches, two piers with cutwaters and refuges): both bridges land on
  the island, so the middle is a chokepoint and the island the objective. A third, the **south bridge** (third pass),
  crosses the south stem where the meadow roads of both sides meet it, 160 m down the river from the island.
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
- **The mountains** (second pass, `mountain()`, `wild_steps()`): from a foot that wanders round the north and east
  edges (9 m quickly, 16 m in long lobes: spurs and gullies), a rock band of 7 to 10 m (the plateau's edge), then 30 m
  over the next 85 m and 26 m more by 170 m: ledges, and in patches (`soft` up to 0.95 above the band) risers laid back
  into grassy slopes; pair 0.3 to 0.5 (many low ledges). Pines climb all of it below 110 m. Crags round the falls'
  lip and over the home mines. The peaks (`PEAKS`, the first five close, 60 to 200 m behind the foot, up to 560 m)
  rise from low ridged saddles; the scenery lays them back (soft from 95 m up) instead of benching them, and their
  snow starts about 118 m. The falls' stream runs in a V gorge cut to its own level (sides 0.8).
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

## Second pass (8 Dec 2026, the owner's critique)

"It reads as a canyon", "the colour is off", "Keep Rock reads as a round moat", the stretched riser textures, a shed
with a floating roof. What changed:

- **The ground's sides** (`build_look.py` GROUND_CODE / TEXUV / BANKUV / FLAT): M_RD_Ground draws a face whose normal
  is under 0.7 up as the ground's side, mapped on the face's own axis at 32 texels a metre: under grass a turf lip of
  2 to 4 texels over soil with roots and stones and earth and stone strata deeper (`T_RD_bank`, read from the face's top
  edge by UV1 / UV2), under a path the packed edge (`T_RD_pathbank`); a step of 20 cm or less is turf all the way
  down. The mask is read 12.5 cm into the column above the face (its own layers). The normal is the face's own close
  by and eases to straight up from 40 to 120 m (`FlatNear`, `FlatFar`: M_ValGround's cure for riser moire). Every riser
  of the map's ground is in the ground's slot (`highcliff_bake.terrain`), and slabs are quarter slabs everywhere. The
  mine test and the V2 slice share M_RD_Ground: their tops are as before (their risers are block faces of their own).
- **The grass**: `MI_Highcliff_Ground` Warm 1: the lush mask (`highcliff_bake.layers`) is the grass's warmth, sun-facing
  slopes and dry brinks a warm yellow-green (`GRASS_WARM`), wet, wooded and shaded ground a cool deep green
  (`GRASS_TINT`), straw tufts where driest (`GRASS_DRY`), in broad patches. The first pass's tint took red and blue out
  of the texture (neon).
- **The light** (`build_highcliff.LOOK`): the map's own numbers of the day and night as its sun's tags
  `DN:<name>=<value>` (UVLDayNight reads them for this level only): the gold from 14 to 40 degrees of sun (the harness's
  golden hour, 20 degrees, was a quarter gold), GoldR/G/B 1 / 0.62 / 0.32, GoldBoost 1.2, GoldHaze 1.4, LowSunBlue 0.4,
  a warmer midday sun (RdSunG 234, RdSunB 198). The troops' rim light and the night are untouched.
- **Stone**: the cliffs' `MI_HC_rock` darker and browner (0.43 / 0.37 / 0.30); the props' cut stone `MI_HC_stone`
  (0.84 / 0.76 / 0.64) instead of the kit's cool grey; the scenery's stone 0.5 / 0.45 / 0.38.
- **Props** (`Tools/redesign/prop_audit.py`: every box and lump of a prop as a turned box; a part touching the ground
  or a grounded part within 2 cm is held; 0 floating groups in the 30 props Highcliff places): the sheepfold's lean-to
  rebuilt (posts, plates, rafters, boards; coping on the wall's top; hay stacked under it; a trough), `ore_heap` stacks
  lumps on a stepped core, the pallets' layers, the bridges' coping, the cottage's woodpile and wall plates, the shed's
  shelves and lantern, the crane's rope. Props are seated on the lowest ground under their footprint (`seat`), small
  posts step off banks, and dressing stones on a step's edge go down to the lower tread.
- **Harness**: Highcliff's extra cameras (`MAPS["highcliff"]["extra"]`): `concept` (720 m from over the sea, 24 degrees
  down: the concept's view) and `low300` (the Battlefield camera's far zoom).

## Third pass (9 Dec 2026, the owner: a bridge nobody could leave, a bridge missing, the camera inside the mountains)

- **"This path is not traversable ... not as easily accessible on the enemy side"** (the east bridge's island end).
  The game's grid gave the enemy 805 m from its base to the island's middle and the player 294 m (`vl.Path`): the east
  bridge's landing was cut off. Three faults of the plan, on both arms and elsewhere:
  - the island's path started 3.8 m from the bridge's end, outside the 3 m a path's end is pinned within, 1.4 m over the
    deck: the landing was a pit with a sheer step up to the path (the notch in the owner's picture). Now the path
    starts at the bridge's end, at the deck's level;
  - the river's laid-back bank ran through the landing's pad, 50 to 70 cm under the deck at the bridge's very end (over
    the 58 cm a unit steps on the east arm, just under it on the west). A landing is now the deck's level, whole: 2.8 m
    round a point 1.2 m beyond the end, its sides eased down as a path's are (all four bridges);
  - a pad (a town, a yard, a build flat, a landing) held its level ground AND its eased margin against a path, so a
    road left a pad over whatever the margin was: full-block stairs of 50 to 62 cm a column where each base's road
    leaves the plateau, a 2.9 m step where the lake's lower road crosses a build flat, 1 m where the meadow road crossed
    the base's road. Now only a pad's level ground is held, the path takes the pad's height there and climbs to it at
    the paths' grade (`path_profile`'s `level`), and a path takes an earlier path's height where it crosses it.
  A road is 4.5 m wide over its last metres to a bridge (`BRIDGE_ROAD`). The cottage's and the sheepfold's mesas, which
  the old road down never joined (it left the pad's margin 4.7 m under the mesa), have a road of 210 m winding down
  across the 19 m terrace to the meadow road, and the 19 m bench under each mesa a track down to the beach's road.
- **The easy walk** (`highcliff_plan.walk`, a second flood): the first flood takes any step of 50 cm, so a stair of
  full blocks beside a broken road passed it. The second takes half-slab steps only (25 cm a column), no column 72 cm
  higher beside (the grid's capsule test), and wants the columns either side within a half slab (a file abreast);
  every mine, bridge, the ruins, the mesas and the other start must be reached that way from both starts. Easy metres
  from either start: own bridge 288, the south bridge 419 / 430, the ruins 479 / 478, the other start 740.
- **"At the bottom of that same map, also needs a bridge."** `BRIDGE_AT["south"]`: a third `SM_RD_ArchBridge` on the
  south stem at (-114, -114), deck 6.12 m over water at 3.88; the stem runs on the diagonal under it, so its two ends
  are mirrors. The meadow roads of both sides come down to its ends (they stopped on banks 10 m over the water). The
  thin lines across the river in the owner's picture are the river's own falls (pool and drop: half-metre steps of the
  water every 30 m, with the cut banks' rock at their ends), not walls or ropes; they are left.
- **"Increase the distance between the edge of the map and any mountain elevations."** The overview camera's focus
  pans to the map's side, 52 m behind the mountains' foot, and its eye stands up to 365 m behind the focus (zoom 0.75),
  which was inside the slopes and peaks at every zoom when the view was turned to look back into the map
  (`highcliff_plan.py --camera`: the land 28 to 313 m over the sight line; now +4 to -11 m, what
  `UVLCameraGround` rides over). `SHELF` (420 m, its far edge wandering 330 to 510): behind the foot's rock band the
  land stays a low wooded shelf (`SHELF_RISE` 9 m) and the slopes, the peaks and the far range stand that much
  further out; the falls' stream crosses the shelf on a low swell of the land (1.2 % up to the mountains, then its
  gorge). The 2 m ring of the scenery goes to 1200 m (`RING2`, was 900) so the first peaks stay in 2 m blocks. The
  map's edge walls (`rim()`) are where they were. The watchtower's ruin stands on the shelf east of the map.
- **Checked in the game** (9 Dec, `vl.Path`, the game's own grid): from either base to the island's middle 295 / 294 m
  (was 294 / 805), bank to bank at the south bridge 46 m (was 984), base to base 555 m (was 768). Troops ordered from
  the north-west base crossed the south bridge, came back over the east bridge's landing and climbed Keep Rock; troops
  from the south-east base crossed the south bridge the other way; none gave up.
- **Numbers**: 487 baked meshes (1.93 M quads), 143 props, 2,933 trees, 178 k plants; the scenery 3.2 M quads in 25
  Nanite meshes (6.5 M triangles; was 1.93 M quads). The frame was NOT measured against the second pass's 4.59 ms
  (other games were running on the machine): measure it alone before trusting it (`Tools/look_harness.py highcliff`).

## The harbours (10 Dec 2026)

The owner wanted boats in the second generation's water and no such map had a harbour: the bay has one a side now
(`highcliff_plan.py`: `PORTS`; why here and not the new water on the boat maps: `WATER_GEN2.md`, "Boats in the new
water"). The player's on the north shore at (-256 .. -204, -126 .. -110), the enemy's its mirror on the east shore.
Each: a quay at 1 m (a pad, `port0` / `port1`; set stone, nothing grows on it), the T pier at its edge with two finger
piers and three slips (`Tools/ue/dress_harbours.py`, run after the level step), the harbour house and a crane, the
side's troop ship; the bay dredged 3 m deep before it; a ramp 45 m long along the quay's back up to the 10 m terrace.
The level step places `SM_Dock` as the side's `Dock` (`L["SELECTABLE"]`) and the ship's mark with its tag.
After `STEPS=['level']`: `dress_harbours.py`, then `water2_bodies.py` (the level step takes both away).

## Numbers (8 Dec 2026, second pass)

- The plan: 1120 x 1120 columns of 50 cm, heights -8 to 72 m in the map; the bake: 49 ground chunks (718 k quads,
  collision = their faces), 90 k rock and 8 k cut facing blocks, 178 k things dressed, 311 vines, 7 k decor blockers,
  2.2 M baked quads in 475 meshes; the scenery 1.93 M quads in 20 Nanite meshes (4.6 M triangles); 2,616 trees (1,295
  pines, 1,321 broadleaf), 147 k plants; 149 props, 93 lamps.
- **The walk** (`highcliff_plan.py --walk`): every mine, bridge, the ruins, the mesas and both beaches from both
  starts; 99.0 % of the dry ground below the mountains reached; 717 dead zones of 2,254 m2, the largest 297 m2. Walked
  metres from either start: own mine 124, Keep Mine 347 / 345, Falls Mine 448 / 448, own bridge 266, the ruins 384 /
  385, the other start 692.
- **The frame** (`Tools/look_harness.py`, 300 m view at noon, 200 troops fighting, plain match, nothing else running):
  Highcliff GPU 4.59 ms, draw 4.74, game 3.87; the Valley (`valleyp`) GPU 5.46, draw 5.85, game 3.59: **-0.9 ms GPU**.
- Building it: the plan 30 s, the bake 4 min, the editor's import of the 475 glbs about 25 min (re-import only what
  changed: compare the glbs' hashes and pass ONLY), the scenery 5 min, the level and the forest 2 min.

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
- **A riser needs its own mapping and its own normal** (second pass): a top's mapping from above draws a riser as its
  column's texel smeared down the face, and a normal straight up hides that the face is a face; the Valley's way (the
  face's own UVs and normal, the normal eased up only far off) is the right one.
- **A steep camera cannot see what is behind the map's edge**: what stands at the edge fills the top of the frame, so
  the edge must be low and broken (forest, ledges) and the big mountains are for the low views.
- **Benching a steep peak makes a wall**: levels 30 to 50 m apart on a flank of slope 2 to 4 are one sheer face with
  ledges a block wide. Lay the peaks back.
- **Golden-hour gold depends on the sun's height at the judging time**: the harness's golden (548 s) has the sun 20
  degrees up, where the game's gold (9 to 27 degrees) was a quarter strength.
- **Falling off the world** (8 Dec, the owner): the ground was whole (49 chunks, collision = their faces; 1.25 M downward traces at every column, 0 holes), but the map's edge walls were the old builder's, tagged Barrier (no collision since batch 4) and only 30 m high under 50 to 72 m ground, so the hero ran off the S and W plateaus and the N and E slopes into the scenery (no collision). Now `rim()` (STEPS `rim`): hidden, untagged walls, pawns only, -30 to 160 m; and any unit 5 m under the ground's bottom is put back on the nearest ground of the map (`AVLKing::UpdateSafety`, every map). Every map now also gets a working edge at play (`UVLGrid::BuildEdgeWall`, vl.EdgeWall): hidden pawn-only boxes filling the void between the grid's sides and its ground, none where water meets the side (ships, decks).

## Open

- **Peaks in the steep RTS views.** The judging cameras look 45 to 60 degrees down: the top edge of the 300 m view meets
  the ground about 120 m beyond its point, the 500 m view's about 200 m (just past the map's edge), so a peak can
  only show there as a slope running out of the top of the frame (the first pass's "canyon" walls were exactly that).
  The slopes are now low and forested at the edge, and the snow peaks read from the battle, eye, Battlefield and
  concept views; from the steep Classic overview they stay out of frame.
- Keep Rock still has a sheer face most of the way round (the keep needs a level top and the ledge paths a face to be
  cut into); from 140 m it reads as a rock with shelves and groves, the river a lens round it.
- The props' pale stone reads a little cool at noon under the blue sky light.
- The eye-level views are a bonus; the waterfall has no mist (no looping mist system yet).
