# The redesign's look: the style bible

The owner's art direction of 7 Dec 2026 steps away from strict, uniform block styling toward a **natural, richly
detailed voxel world with chunky silhouettes, crisp pixel textures and warm medieval character**. The target is
`References/Redesign/target_mine_quarry.png` (a golden-hour quarry and mine); `References/Redesign/style_*.png` are
four more pictures the later maps are held to.

> **The look's rules are in `References/StyleRefs/STYLE_GUIDE.md` ("The world's look: the redesign"): texel size, palette,
> what may leave the cube grid, roof colours, the one cloud style, the decoration rules, what is judged. That is the one
> source of truth. This file is the technical how-to: how each piece is made and made again.** Where the two differ, the
> guide wins; the sections below on light, sky, clouds and culling are superseded by *Phase A* at the end.

The first look-development test is a small mine entrance: `/Game/Maps/L_LookMine` (map key `lookmine`, "Quarry Look
Test", a Sandbox in New Game). This file is what it established: the rules, the numbers, how every piece is made and
made again, and how it extends to whole maps.

## The direction, verbatim (the spec)

- Blocky construction remains the foundation, with freedom to use irregular stepped forms, angular faceted shapes,
  varied proportions, and smaller details that do not all follow the same cube grid.
- Ground surfaces combine dirt, gravel, embedded cobbles, moss, and grass within the same area, with broken path
  edges, subtle wear, and occasional small pebble meshes adding depth.
- Trees have branching trunks and asymmetric leaf clusters, while ferns, grasses, bushes, and flowers form varied
  layers with natural gaps.
- Stonework includes chipped corners, uneven blocks, recessed joints, and irregular rubble; timber structures have
  layered roofs, weathered beams, and substantial framing.
- Procedural placement follows the environment, with rubble beneath quarry faces, gravel along worn paths, moss in
  sheltered crevices, and vegetation around undisturbed edges.
- The gameplay grid remains reliable for movement and construction, while decorative geometry provides finer visual
  detail without obstructing units.
- The initial test is a small mine entrance evaluated from both first-person and RTS views, establishing the look
  before extending it across the world.

## The rules of the look

| | The old look (`M_Voxel`, voxlib) | The redesign (`/Game/Redesign`, rdkit) |
|---|---|---|
| A texel | 6.25 cm (8 a block) | **3.125 cm (16 a block, 32 a metre)**; tiles of 128 x 128 = 4 m |
| What a thing is made of | voxels of one grid (12.5 cm) | **boxes of any size and any turn**, chipped lumps, pixel cards; sizes in multiples of a texel where it costs nothing |
| A block's joint | painted into the texture on an 8-texel grid | **drawn by the material from the block's own face** (UV1 / UV2): one texel dark, one half dark, a light arris under the top edge, whatever the block's size. No texture has a grid in it |
| Variation | a brightness jitter a cell | **a tint a block** (the vertex colour: brightness +-7 %, a warm-cool drift), and a per-column jitter on the ground |
| Moss | a `mossy_stone` material | **by slope and shelter in the material**: on tops, hanging from an upright face's top edge by a dithered length, and all over by the block's own shelter (the vertex alpha, set where it stands) |
| The ground | one material a face (grass, dirt, path, ...) | **one ground material that carries five surfaces** (dirt, pale path, gravel, cobble, moss over grass) by two masks; a boundary is a broken edge of whole texels, never a blend |
| Small things | on the voxel grid | **off the grid**: turned, sunk, scaled; pebbles, set stones, rubble, cut blocks |
| Plants | voxel tufts | in layers, with gaps. **Flowers are small voxel models** (stems with thickness, blades, heads of 3 to 11 cm voxels: a poppy's cup of four petals round a dark heart, a bluebell's bells down an arching stem, a white spike), never cards: the owner found cards "too two-dimensional" (7 Dec). Grass, ferns, weeds and vines are still pixel cards (crossed, or a rosette of fronds) |
| Trees | a trunk and a puffy crown | **the game's own trees** (`SM_Tree2_D`, `_C`, `_B`: the owner, 7 Dec: "use the original trees"). The oaks tried here (`SM_RD_Oak_*`: a forking trunk, separate leaf heaps) read as flat umbrellas with bare sticks; they stay in the repo, unused |

What does **not** change: everything is still flat faces at right angles in its own frame (no bevels, no curves, no
smooth normals), every texture is nearest-filtered albedo only, the light is the engine's, and **the ground a unit
stands on is the plain block heightfield** (below).

### Proportions and numbers that held up

- Cut blocks in a quarry face: lengths 0.5 to 1.6 m in eighths, course heights 0.5 to 1 m, each block standing out of
  the face by its own 3 to 28 cm, 3.5 % of them missing (the dark rock behind shows), top course level with the ledge
  or 4 to 14 cm proud. Chips: none to three a block, on its front corners and arrises, 12.5 cm cells.
- A bench: a 2.5 m lift, a ledge about 3.3 m deep; its front bitten into (a block or a block and a half taken out of
  a third of its length); its plan drawn in 1 m blocks so its line steps rather than curves.
- Timber: posts 34 to 46 cm, beams 30 to 45 cm, braces 20 to 24 cm, boards 25 to 37 cm wide and 7 cm thick, each
  with its own tint; iron plates and bands at the joints; nothing thinner than 4 cm.
- Roof tiles: courses of 25 cm, slabs 0.5 to 1.25 m long lying on the slope and lapping the course below, every
  other course lifted 3.5 cm, a few slipped; moss by course (more towards the eave).
- Leaves: heaps 3.4 to 5.2 m across and 2.2 to 3.2 m deep on a 37.5 cm grid, eaten by noise; darker below and
  inside (the tint, not the light).
- Grass and ferns are 1 m cards (32 x 32 texels); a tuft's blades are 5 to 14 texels, a fern's frond 24 to 30.
- Flowers: stems 3.5 cm square and 20 to 72 cm tall, a poppy's petals 11.5 x 10 x 3.5 cm, a bluebell's bell 7.5 cm,
  a white blossom 4 to 7.5 cm; two or three to a clump; no under faces. 90 to 160 quads a clump.

## How it is made

Everything outside the editor is plain Python (the tools' `Tools/.venv`: numpy, scipy, pillow); no Blender.

| Step | Where | What |
|---|---|---|
| Textures | `Tools/redesign/rdtex.py [--sheet]` | `SourceArt/Redesign/Textures/T_RD_*.png`: stone, stone_dark, dirt, path, gravel, cobble, grass, moss, wood, plank, wood_end, bark, tile, leaves, metal, rope, glow; `plants` (the cards' atlas, 4 x 4 cells of 1 m), `cloud` (four soft pixel cumulus), `noise` (the materials' dither). `--sheet`: `SourceArt/Redesign/Previews/textures.png` |
| The kit | `Tools/redesign/rdkit.py` | `Mesh`: `box` (any size, any turn, grain along the longer side), `lump` (a block of cells with bites out of it, or a leaf heap, meshed to the fewest rectangles), `card`, `add` (another mesh moved), `block` (what stops a unit), `export` (.glb + .json). One vertex layout for every material: UV0 the pixel texture (32 texels a metre; a turned box's pixels turn with it), UV1 the point on its block's face in metres, UV2 that face's size, colour RGB the tint, A the moss (cards: the wind) |
| Props | `Tools/redesign/rdassets.py [names] [--preview]` | `SourceArt/Redesign/Meshes/SM_RD_*.glb`: MinePortal, Crane, Cart, Pallet_A..C, Crate_A/B, Barrel, Planks, Shed, LanternPost, Fence_A/B, Pickaxe, Shovel; Pebble_A..D, Cobble_A..C, Rubble_A..E, CutBlock_A..D; Oak_A..C (_Trunk, _Leaves), Bush_A/B; Grass_A..C, TallGrass_A/B, Fern_A/B, Bluebell_A/B, Poppy_A/B, WhiteFlower_A/B, Weed, Vine_A/B; Cloud_A..D |
| A look without Unreal | `Tools/redesign/rdpreview.py` | a software renderer (the textures, the joints and the moss as the materials draw them, a sun, no shadows): a contact sheet of props, and the plan's hero and overview pictures in a minute |
| Dressing rules | `Tools/redesign/rddress.py` | `analyse` (the land read: toe, edge, shelter, shade), `ground_layers` (the ground's weights), `scatter` (what lies and grows where). No level in it |
| The level's plan | `Tools/redesign/lookmine_plan.py [--preview]` | the heightfield, the masks, the facing, the dressing baked by chunk, the ring round the map: `SourceArt/Redesign/LookMine/` and `SourceArt/Redesign/lookmine.json` |
| The editor | `Tools/redesign/build_look.py` (through `Tools/ue_py.py`) | STEPS `textures`, `materials`, `meshes`, `level`, `light`: `/Game/Redesign/{Textures,Materials,Meshes,LookMine}` and `/Game/Maps/L_LookMine` |
| Pictures | `Tools/redesign/lookmine_shots.py [names] [--compare] [--walk]` | from the game at `vl.Time golden` (and noon): `Saved/Screenshots/VL/lookmine_*.png` |

Rebuild everything (the editor open on the project, its Python bridge answering):

```sh
Tools/.venv/Scripts/python.exe Tools/redesign/rdtex.py
Tools/.venv/Scripts/python.exe Tools/redesign/rdassets.py
Tools/.venv/Scripts/python.exe Tools/redesign/lookmine_plan.py --preview
python Tools/ue_py.py -c "SAFE_ROOT=''; exec(open(r'<abs>/Tools/redesign/build_look.py').read())" 1800
python Tools/redesign/lookmine_shots.py --compare
```

(`SAFE_ROOT`: the builder refuses to run in an editor whose project folder is not the one named, because the bridge's
inbox may be read by another agent's editor. It was built from a side copy, `SRLookBuild`; `''` runs it anywhere.)

## The materials (`/Game/Redesign/Materials`)

### `M_RD_Block`: everything built of blocks

Base colour = `Tex` (UV0, nearest) x the vertex colour x `Tint`, then:

- **The joint and the arris.** `d` = the distance to the nearest edge of the block's face, in texels (from UV1 and
  UV2). The first `EdgeWidth` texels are multiplied by `EdgeDark` (0.6 stone, 0.66 wood), the next by `EdgeMid`
  (0.84 .. 0.9); on an upright face the texel row under the top edge by `EdgeLight` (1.12): the arris that catches
  the light. A face under 9 texels gets a fainter joint (pebbles are not black-rimmed). Two blocks side by side
  therefore show a recessed joint two texels wide with no geometry spent on it; the real gaps and stand-outs of the
  facing do the rest.
- **Moss** (`MossTex`, `MossTint`). Amount = alpha x `MossAmount` x (0.25 + `MossTop` x up) + up x `MossBase`, plus,
  on upright faces, a drip from the block's top edge whose length is 2 + `MossDrip` x noise texels. A texel is moss
  where the amount beats that texel's dither (`T_RD_noise`): whole texels, never a blend. `up` is the world normal's
  Z: tops gather moss, undersides none. The alpha is the block's **shelter**, written by whatever placed it: the
  quarry's facing reads it from the land (below).
- `Roughness`, `Metallic`, `Specular`; `Emissive` x the colour with `Flicker` (two slow sines and a quick one: a
  firelight's gentle flicker, 12 % on the lamp glass).

Instances `MI_RD_<slot>`, one a slot (`SLOTS` in `build_look.py`): stone, ore, stone_dark, quarry_back, wood,
wood_dark, plank, wood_end, bark, tile, leaves, farleaf, metal, rope, glow, ground_side. `ground_side` is the earth of
a ground column's side with `MossTex` = grass: the turf hangs over every step by the same drip.

### `M_RD_Ground`: five surfaces in one ground

Two masks a level, a texel a quarter metre, bilinear, sampled at the **texel's middle** (the world position snapped to
3.125 cm), so every texel of the ground is one surface:

- `MaskA`: R dirt, G the pale trodden path, B gravel, A cobble.
- `MaskB`: R moss, G lushness (the grass's own light and dark), B shade (the foot of faces, darker), A free.

Each texel starts as grass and takes, in this order, moss, dirt, path, gravel, cobble wherever that layer's weight
beats the texel's dither (60 % a per-texel number, 40 % one shared by 4 x 4 texels, so edges break in small clumps).
`BlockVar` (7 %) is a brightness jitter per 50 cm column: the block grid stays faintly readable in open ground.
`MaskOrigin` = (x0, y0, size) of the masks' square in metres. A level makes one instance (`MI_LookMine_Ground`).

### `M_RD_Plant`, `M_RD_Cloud`

- `M_RD_Plant`: masked, two-sided, the atlas x the vertex tint; the cards' normals point mostly up, so a plant is lit
  as the ground it grows on (no black back faces). Wind: the vertex alpha (0 at the root) x two slow sines, 3 cm,
  off beyond 60 m.
- `M_RD_Cloud`: unlit, translucent cards a few kilometres off: `T_RD_cloud` x `MPC_DayNight.CloudTint` (the day and
  night's own tint: gold at dusk, dark at night) x `Brightness`.

## The gameplay grid stays reliable

`UVLGrid` (50 cm cells, a 58 cm step, a floor is a hit with normal Z > 0.7; buildings need their footprint level
within 30 cm) samples what is tagged `Ground` and treats whatever else blocks a pawn as an obstacle. So:

- **What a unit stands on is one heightfield of 50 cm columns**, tagged `Ground`, collision = its faces. Heights are
  eighth-metre slabs on open ground (the floor's relief is at most 12.5 cm: any footprint is level) and whole or half
  blocks on the benches. It is drawn too: it is the ground's top surface, with `M_RD_Ground` on it.
- **Everything that makes it look irregular has no collision and no tag**: the quarry's facing (the heightfield's own
  wall stands a hand behind the blocks), the tunnel's roof, rubble, pebbles, set stones, cut blocks, plants, vines,
  the fence, the lantern posts, the tools.
- **What a unit should walk round** (the shed, the crane, pallets, crates, barrels, the cart, the planks) has a hidden
  `<name>_Col` actor of a few boxes that blocks pawns only (the level builders' "hidden wall":
  the grid leaves those cells out, clicks and arrows pass). The mine's portal has its own faces as collision,
  because it is clicked; the trees' trunks have theirs, as on every map.
- **The mine** is the portal's actor, tagged `Selectable`, `Name:Gold Mine`, `Team:Neutral`, `Mounded`, as the other
  maps' `SM_MineCliff`. Its tunnel is a slot in the heightfield, so a unit walks into it; the rock over it is dressing.

## Placement follows the environment (`rddress.py`)

`analyse(H)` reads the land: **toe** (metres to the nearest face that rises a metre or more over this ground),
**edge** (metres to the nearest drop), **shelter** (tall faces close by, more in corners), **shade** (what the midday
sun never reaches: a march towards the sun). A plan adds what it knows: where the ground is **worn** (the quarry's
floor), where the **track** runs and how wide, the **yards** round work places.

The ground (`ground_layers`):

| Layer | Rule |
|---|---|
| dirt | worn ground, except its undisturbed margin: grass comes back 1 to 8 m in from the rim (noise) wherever nobody treads (far from the track and the yards), and in islands; a little bare earth under faces elsewhere |
| path | within the track's half width (2.1 m), its edge broken by noise; the yards |
| gravel | the track's shoulders (a band at 82 % of its half width) and ruts, within 2.3 m of a face's toe (scree), patches on worn ground |
| cobble | patches in the track's middle (where it was once paved); thresholds (the mine's mouth) |
| moss | shelter and shade, the foot of faces; never on the track |

The things (`scatter`, densities a square metre in `RULES`; a point every 25 cm is asked):

| Thing | Rule |
|---|---|
| rubble (1.3) | within 2 m of a toe, thinning with distance; not on the track |
| pebbles | 2.6 at toes, 1.4 on gravel and the track, 0.22 on bare earth |
| set stones (1.5) | where the cobble layer is |
| cut blocks | a few on worn ground away from faces |
| short grass (3.4) | undisturbed ground (the grass weight over 0.45 .. 0.8), outside the gaps |
| weeds and tufts (0.5) | along the broken edge of worn ground (grass weight about 0.42) |
| tall grass (0.7) | at toes, at the brink of ledges, round trees, in its own patches |
| ferns (0.36) | shade, shelter, toes, within 8 m of a trunk |
| bluebells (0.55), white flowers (0.3), poppies (0.12) | each in its own patches; bluebells in shade and under trees, poppies in the sun and not on ledges; 1.9 times as many flowers on a bench's ledge, more again at its brink (what one sees from below) |
| bushes | a few on open undisturbed ground |
| vines | one in three or so along the top of a face over 1.4 m, hanging over it |
| gaps | 36 % of undisturbed ground carries no plants (a 3 m noise): the layers have holes |

Moss on **blocks** follows the same reading: a facing block's alpha = 0.12 + 0.55 x shelter (or 0.7 x shade) at its
foot + more in the lowest 1.2 m + 0.45 on the top course.

## Light, sky, post

The level is built as its **midday** (the game's `UVLDayNight` takes what it finds for noon; nothing of
`VLDayNight.cpp` was changed, and the troops' rim light is the system's own, untouched): sun 54 degrees up at bearing
53, 5 lux, a warm white; `vl.Time golden` puts it 62 degrees further round (bearing 115: over the right shoulder of
the eye-level view, raking across the back wall) and 20 degrees up, with a third of the system's gold (a level built
with a lower noon sun gets more gold and went orange).

- **Sky**: blue. Two things had made it grey-brown: the volumetric fog between the eye and the sky (measured: the
  sky's pixel 149 124 114 with it, 33 58 86 without), and the atmosphere's own blue being dim beside sunlit ground at
  this exposure. So the fog is thin and low (density 0.005, falloff 0.22, extinction 1, no height fog on the sky or
  beyond 600 m) and the sky's luminance is raised (`sky_luminance_factor` 2.2, 3.6, 6.2) with the sky light, which
  captures it, lowered to 1.5. Soft pixel cumulus on twenty-two cards round the horizon.
- **God rays**: the price of the blue sky. The sun's volumetric scattering is 6 in that thin fog; shafts show under
  the crowns against dark ground, faintly. The target's bright rays through the canopy are not reached (open
  question below). The crowns shade the ground from the sun but not from the sky, so the forest floor stays bright.
- **Lanterns**: no flame (a Niagara flame sat under the glass, not in it; the owner had it out, 7 Dec). A lantern
  **flickers** instead: its glass is a `glow` box (amber, emissive 3) whose brightness swells and trembles by 20 %
  (three sines: 2.3, 5.9 and 13.7 a second), and its point light does the same through a light function
  (`M_RD_LampFlicker`, dimming by up to 30 %). Each lantern has its own phase (the glass: its vertex alpha and where
  its mesh stands; the lamp: an instance each, `MI_LookMine_Flicker_NN`), so no two pulse together. The game's lamp
  system adopts the point lights as on every map (a broad warm pool, strong at night, 30 % by day). The shed and the
  tunnel have a lamp inside.
- **Post**: manual exposure 0.45, bloom 0.8, saturation 1.0, contrast 1.0, white 5600 K, vignette 0.32: rich but
  not oversaturated. Effects are sparse: no flames, no motes, no smoke, no lens effects.

## Extending it to whole maps

1. **The kit and the materials are not level-specific.** Any map's plan can emit `rdkit` meshes; `M_RD_Block` and
   `M_RD_Ground` only need the vertex layout above. The Valley's mesher (`Tools/ue59/valley_plan.py`) already writes
   quads by slot: give its quads UV1 / UV2 (its tops: none; its sides: the run's face) and a moss alpha, map its
   slots to `MI_RD_*`, and its ground to an instance of `M_RD_Ground` with masks from `ground_layers`.
2. **Masks.** One pair of 25 cm masks covers 112 m at 448 x 448. A 640 m map is 2560 x 2560 a mask (26 MB
   uncompressed each): fine as two textures, or tile them by chunk (a `MaskOrigin` an instance). The rules need only
   the plan's heightfield, its paths (`track_d`) and its worn ground (towns, yards, mines).
3. **Dressing.** `scatter` is a density a square metre times fields: it runs per chunk (`window`) and its output is
   a list of (kind, place, turn, size, tint). Here it is baked into two meshes a 56 m chunk (stone: Nanite; cards:
   masked). For whole maps: bake stone the same way (Nanite takes it), and hand the plants to `AVLForest`'s
   undergrowth (instanced, cleared when a building is placed) or to a PCG Static Mesh Spawner fed from the same
   masks; the kinds exist as single meshes for that (`SM_RD_Grass_A` ...).
4. **Facing.** `wall_runs` + `facing` dress any face of a heightfield a metre high or more: cliffs, terraces,
   retaining walls, river banks. The style of the blocks (cut, rubble, natural rock) is a parameter set to add.
5. **Trees.** The game's `SM_Tree2_*` by the plan's rule (rim ground and meadow, 7 to 9.5 m apart, kept off the way
   in and out of the evening sun's way to the foreground), as actors here; on a map they go to `AVLForest` as now.
   New tree kinds for the redesign are an open question: the owner turned the first oaks down.
6. **Cost.** See the numbers below; what scales with area is the cards (overdraw), so plants thin with distance
   from paths and towns on a big map, and their chunks get a draw distance.

## What the test measured (7 Dec 2026, the PC, 1672 x 941, the game with `-game`)

- Baked: 3,775 facing blocks; 29,330 dressed things (19,839 grass tufts, 1,823 tall grass, 1,242 ferns, 1,409
  bluebell, 930 white-flower and 191 poppy clumps, 2,506 pebbles, 924 rubble, 137 bushes, 132 weeds, 125 vines, 58 set
  stones, 14 cut blocks); 614 k quads in 17 meshes (ground 4, facing 4, stone and flowers 4, cards 4, the ring 1).
  The facing, the scatter and the ring are Nanite; the ground (collision = its faces) and the cards are not.
- Actors: 27 props, 18 hidden blockers, 7 lamps, 95 trees on the map and 458 on the ring (two actors a tree), 22 clouds.
- Frame: 60 fps (capped); GPU 4.4 to 10.7 ms at eye level, 8.6 ms from the overview; game thread 2.2 to 2.8 ms; the
  render thread 5 to 11 ms (the tree actors: on a map they are the forest's instances).
- The grid: 224 x 224 cells, 46,793 nodes, the main region 26,117; 3,905 cells too tight (props, trunks, faces).
- The walk: four swordsmen ran 45 m from the way in up the track to the mine's mouth through the pebbles, set stones
  and rubble without a stop; they halt at the threshold (the mine is a building: units do not walk into its footprint).

## Not reached, and open

- God rays through the canopy as bright as the target's (they cost the blue sky here; a local fog volume under the
  crowns, or the day and night's own haze, would be the way).
- The benches read as one stepped wall at eye level; the target's tiers are deeper and their tops show more green.
- Stone is lighter and warmer than the target's grey; joints fainter.
- Grass, ferns and vines are cards; from very close they are as flat as the flowers were.
- The shed's inside is plain; no pickaxe-and-shovel still life as crisp as the target's; no chain on the big lantern
  worth the name.
- At noon the shaded faces go blue (the raised sky): the sky light's tint wants a look with the day and night.
- `SourceArt/Redesign/LookMine/*.glb` (the level's baked meshes, 170 MB) are not in git: `lookmine_plan.py` makes them
  again in 20 seconds, the same every time.

## Phase A (7 Dec 2026, evening): the look in the day and night, the harness, the rules applied

- **The judging harness**: `python Tools/look_harness.py <map> ...` then `--compare <mapA> <mapB>`. Six cameras
  (rts40, rts120, rts300, rts500, battle, eye) x five times (`vl.Time dawn | noon | golden | dusk | night`), 200 troops
  of two sides fighting at the cameras' point, the frame's cost at rts300 noon. `MAPS` holds a map's level, focus and
  bearing: add a line a map. Sheets in `Saved/Screenshots/VL/harness/`.
- **The light is the day and night's** (`VLDayNight.cpp`, "A LOOK BY NAME"). A level's sun tagged `DayLook:Redesign`
  hands its light over: the level places bare actors (`build_look.py` `lighting()`), and `ApplyLevelLook` sets the
  sun, sky light, atmosphere, fog and post-process from tunables (`vl.DN.Set RdSunLux | RdShafts | RdSky | RdSkyR/G/B |
  RdFog | RdFogFalloff | RdFogExtinction | RdExposure | RdBloom | RdTemp`, read as the level begins). Per frame: shafts
  only for a low camera (`RdShaftFrom` 6 m, `RdShaftTo` 40 m over the ground), the raised sky blue eased to the
  night's own (`RdNightSkyR/G/B`), cloud shadows by camera height (`RdCloudShadeLow` 0.2, `RdCloudShade` 0.7). For
  every level: no depth-of-field (the grade's focal distance 0). The haze agent's behaviour and the rim light are
  untouched.
- **Clouds**: `AVLSky` blocks (the plan's `sky_plan()`), and `M_RD_CloudShadow` on the sun: `T_RD_cloudmap` (8 m a
  texel, 512 m a tile) drifting 2.6 m/s. The cloud cards (`M_RD_Cloud`, `SM_RD_Cloud_*`) are no longer placed.
- **Decoration rules in the plan**: things taller than 15 cm on walkable ground (rubble, cut blocks, bushes) get a box
  in `SM_LookMine_Decor_Col` (hidden, blocks pawns: their cells leave the grid); pebbles are baked in 28 m chunks
  not drawn beyond 60 m, flowers and ferns in 56 m chunks not drawn beyond 170 m; pebbles stamp gravel into `MaskA`,
  ferns and flowers stamp `MaskB`'s alpha, which the ground draws as dark green flecks (`CoverTint`). `GrassTint`
  brings the meadow down to the game's trees.
- **No crowns over the yard** (they hid the troops from the overview; the silhouette pass painted them yellow).

## Phase B (7 Dec 2026, night): the V2 slice, and what it taught

The slice of Valley V2 (`Docs/UE59/VALLEY_V2.md`, "The redesign's slice") was built with this kit and **failed the
frame cap by a wide margin** (6.6 fps against 31 at the 300 m view), so it was taken out again. What scales and what
does not, as far as it was measured:

- The ground material and its masks scale: a 320 m square at 25 cm is two 1280 x 1280 masks; V2's `mat`, `wet`, paths
  and water give the layers with no hand work.
- **Baking the dressing as geometry does not scale as it stands.** 614 k quads were fine on the 112 m test map; 1.1 M
  quads of small separate boxes in a real map cost the whole level its frame rate, whatever the camera looked at.
  Before the next try: the facing as instanced block meshes (a few dozen block shapes, instanced) or merged per face
  into one skin; flowers and stones as the forest's instances with a cull distance; nothing of it in the Lumen scene
  or the distance fields; and the harness's frame cost read on the slice before anything else is built on it.
- The harness's frame cost needs a warm-up block before it (the first block after loading reads several times too
  high) and a plain match (the Test World's own armies fight in the south-west town and confound it).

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
