# Sovereign Realms: voxel style guide

For prompting AI image generators so new art matches the game. Attach two or three of the PNGs in this folder as image
references (a character three-quarter view plus a building three-quarter view works best) and use the prompt template
below. The renders come from `Tools/blender/render_style_refs.py`; the scene we match is `References/village.png`.

## The look in one line
A warm, cosy, Minecraft-like **voxel diorama**: everything is built from cubes with crisp pixel-art textures, seen from
a high three-quarter RTS angle under a low golden sun. Chunky and a little toy-like, never realistic and never smooth.

## The world's look: the redesign (DRAFT, 7 Dec 2026; finalised after the look tests)

The owner's direction for the world (terrain, nature, world structures): **a natural, richly detailed voxel world with
chunky silhouettes, crisp pixel textures and warm medieval character**. The target picture is
`References/Redesign/target_mine_quarry.png`; the other `References/Redesign/style_*.png` are biome and lighting
kits (alpine, lakeside, paddies, meadow), not map plans: **maps still come from top-down concepts**. This section is
the one source of truth for the look; how it is built is `Docs/UE59/REDESIGN_LOOK.md`.

**What is judged.** The RTS view wins wherever it and eye level disagree. A look passes on the RTS rows of the
harness (`Tools/look_harness.py`: oblique from 40, 120, 300 and 500 m and the shallow battle view, at dawn, noon,
golden hour, dusk and night, with some 200 troops on screen, beside today's map). First person is not a shipping
view: at most a fifth of the effort goes to detail only it sees.

**Texel size.**
- Units and buildings: **6.25 cm** (8 texels a block). Unchanged.
- The world (ground, rock, world structures, plants): **3.125 cm** (32 a metre), on trial: it stays only if troops
  standing on it read right beside it in the harness's sheets. If it fails, the world goes back to 6.25 cm and keeps
  everything else below.

**What may leave the cube grid, and what may not.**
- May: the *size* of a block (cut stone 0.5 to 2 m long, courses 0.6 to 1.25 m, timber by its section), its *stand-out*
  from a face (3 to 40 cm), its *turn* (a brace, a boom, a leaning post, rubble thrown down), small things lying on
  the ground (pebbles, set stones), plants, and the plan of a cliff or bench (stepped in 1 m, never a curve).
- May not: the ground a unit stands on (50 cm columns, heights in eighth-metre slabs: the path grid's truth), the
  units and the buildings of the match (their own voxel grid), faces (always flat, at right angles in the thing's own
  frame: no bevels, no curves, no smooth normals), textures (nearest filtering, albedo only).

**Palette** (world): warm light-grey cut stone (`#c0baad`, joints a texel darker), weathered brown timber (`#9c6634`,
dark `#5f4630`), earth `#8d6541`, pale trodden path `#b08a5c`, gravel greys and tans, deep meadow green (the grass
texture times 0.74 / 0.82 / 0.66, so it sits with the game's trees), moss `#7ea52e`, amber lamp glass `#fca832`.
Flowers are the only strong accents: poppy red `#d83a22`, bluebell `#4a5fd0`, cream white `#f6f2e4`. Rich, not
oversaturated; nothing neon.

**Roofs.** Two colours, by whose the building is:
- **The realm's buildings** (what a side builds or owns in a match: castle, barracks, farms, towers): **green** tiles,
  as before. It is the realm's colour, with the capes and banners, and it tells a side's town from the land at 300 m.
- **The world's structures** (mines, sheds, mills, ruins, cottages that belong to nobody): **terracotta** clay tiles
  (`#b3523a`, `#c25f41`, `#a04632`) in layered courses with moss towards the eaves, as in the target.

**Clouds: one style.** Blocky clouds (the game's `AVLSky` boxes, tinted by the day and night), to match the troops;
their blocky shadows drift over the ground (the sun's light function), plain from 120 to 500 m, faint at eye level.
No soft or volumetric clouds, no cloud cards.

**The ground.** One material carries dirt, pale path, gravel, cobble and moss over grass, driven by a painted map at
**25 cm a texel** and decided texel by texel against a noise: a boundary is a ragged edge of whole texels, never a
smooth fade. Wear follows use: bare earth where it is worked, grass back in from undisturbed margins, gravel on a
track's shoulders and under faces, cobbles in a track's middle and at thresholds, moss in shelter and shade.

**Decoration rules.**
- On walkable ground, what has no collision is **under 15 cm** (pebbles, set stones, flowers' feet, grass). Anything
  taller is in the heightfield or has its cell blocked in the plan (rubble, cut blocks, bushes, props, trunks).
  Decoration is never tagged `Ground`.
- **No crown over ground where units fight or work**: from the overview it hides them.
- Flowers are small voxel models (never cards). Grass and ferns are pixel cards for now, and must not read flat from
  the RTS views.
- Culling: pebbles are not drawn beyond 60 m, ferns and flowers beyond 170 m. What they cover is in the ground map
  (gravel where pebbles lie, dark green flecks where ferns and flowers stand), so nobody sees them go.
- Lanterns have no flame; their glass and their light flicker gently, each on its own phase.

**Cost is part of the look** (learned on the V2 slice, 7 Dec): dressing is instanced, not baked as loose geometry; a map
in the look may cost at most 2 ms of GPU over today's at the 300 m view with a battle on, and that is measured first.

**Light.** One look for every map that takes it, in the day and night system (a level's sun tagged
`DayLook:Redesign`): a blue sky at every daytime hour, a warm low sun at dawn and golden hour, the night dark blue
with warm lamp pools. Light shafts only for a camera within a few metres of the ground; no depth-of-field blur in any
view; the troops' sun and moon rim light as it is. Effects stay sparse.

## Blocks and shapes
- **Mixed block sizes.** Big structural blocks (a 50 cm "block" made of 12.5 cm voxels) carry small detail blocks:
  6 cm pixel pieces for emblems, trim, studs, flowers and faces. It is *not* a uniform grid of tiny cubes and *not*
  one big blocky mesh: large readable masses with small stepped detail on top.
- **Real depth everywhere.** Frames stand proud of walls, sills and eaves overhang, beams cross, roofs step out in
  terraced rows, stone walls swell with blocks sticking out irregularly, footings are wider than walls.
- **Stepped silhouettes.** Curves and slopes are staircases of cubes (roof edges, capes, tree crowns, the windmill cap).
- **Lived-in detail.** Ivy and leaf voxels creeping up walls, moss specks on stone and roofs, tiny pixel flowers at
  the base, lanterns by doors, barrels, crates, hay, awnings, banners.

## Palette
- **Olive and leaf greens**: the realm's roof tiles, capes, banners, foliage (`#2f6b25` banner green, `#4f861c`-`#a4d23c` leaves).
  (World structures' roofs are terracotta: see *The world's look*.)
- **Warm timber**: orange-brown planks and beams (`#a8682a`, dark `#6a4220`, light `#c88a3c`).
- **Grey stone**: warm light-grey cut and rubble stone with mossy specks.
- **Gold trim**: crowns, buckles, emblems, trim edges (`#e9b62c`, light `#f8d75a`).
- **Cream cloth**: tunics, awnings, sails, fur, canvas (`#eadfc0`, `#e6d7a6`).
- Accents: amber glowing windows and lanterns (`#ffb347`), iron/charcoal (`#4c4a50`, `#2a2622`), warm brown skin
  (`#b06a3a`), white wool, red-and-white targets.
- Saturated and warm overall, with no neon, no cold blues except water and steel.

## Materials
Each cube face carries a small pixel-art texture (nearest-neighbour, visible texels, a little noise and edge variation)
multiplied by a flat tint, plus baked corner shading in the creases. Wood has grain lines, stone has mortar joints and
chips, roofs have tile rows with lighter mossy patches, cloth is flat and soft. Glass is glowing amber panes. Metals are
flat iron grey; gold is a flat warm yellow-orange. There are no glossy or reflective surfaces.

## Architecture
- **Roofs**: (the realm's buildings; the world's structures have terracotta tiles) steep green tiled roofs in stepped rows with lighter moss patches, edged with **stepped timber barge
  boards and timber trim with dark iron studs**; ridge beams, flag poles and stone chimneys on top.
- Walls: stone or rubble footings, cream plaster or timber boarding above, a dark timber frame, glowing amber windows
  with timber frames and flower boxes, heavy plank doors with iron bands.
- **Banners**: hanging green banners with a swallow-tail or notched bottom and a **gold tree emblem** (the realm's
  sign); unit buildings use gold crossed swords or crossed arrows on the same green.
- Small square plots: fenced yards, wheat fields, vegetable beds, cobbled paths, lantern posts on stone feet.

## Characters
- **Chunky heads** (large, square, about a quarter of the height), **stocky bodies**, short thick legs, big blocky
  hands and boots. Simple pixel faces: dark square eyes with a white highlight, a block nose, heavy brows.
- Layered clothing built from blocks: a dark tunic or jerkin, green cape stepping down in panels with gold-trimmed edges,
  cream fur or cloth collars, brown leather belts and straps, gold buckles and studs.
- King David: gold crown, cream fur mantle, green cape, sword. Swordsman: curly dark hair and beard, cream padded tunic, brown leather, green cape, sword.
  Archer: green shoulder mantle and cape, cream tunic, bushy hair, longbow and a quiver of white-fletched arrows.

## Lighting and mood
Warm **golden-hour** light: a low warm sun with long soft shadows, cool soft fill, glowing amber windows and lanterns,
a little haze. In the game it is a cosy late-afternoon diorama; the reference renders here use an even warm studio
light on a grey backdrop so the colours read truthfully.

## Camera
High RTS three-quarter view: about 35 degrees down, from the front-left, slight perspective. Characters: full figure,
three-quarter front view.

---

## Prompt template (paste and fill the brackets)

```
[SUBJECT, e.g. "a blacksmith's forge with an open workshop and anvil"], in the style of a cozy Minecraft-like voxel
diorama. Built entirely from cubes of mixed sizes: large chunky blocks with small pixel-sized detail blocks on top,
crisp pixel-art textures on every face, stepped blocky silhouettes, real depth (overhanging eaves, protruding beams,
uneven stone blocks). Palette: olive and leaf greens, warm orange-brown timber, warm light-grey stone, gold trim,
cream cloth, glowing amber windows and lanterns. Steep green tiled roof in stepped rows with moss patches, stepped
timber barge boards and timber trim with dark iron studs, stone footing, cream plaster walls with dark timber frames,
green banner with a gold tree emblem, ivy and moss creeping up the walls, small pixel flowers, barrels and crates.
[For characters: chunky oversized square head, stocky short body, blocky hands and boots, simple pixel face, layered
blocky clothing with a green cape and gold trim.] High three-quarter isometric RTS view about 35 degrees down from the
front-left, warm golden-hour sunlight, soft long shadows, cosy fantasy medieval village mood, game asset, centred on a
plain light-grey background, whole subject in frame.
```

## Negative prompt

```
smooth surfaces, realistic, photorealistic, high-poly, rounded edges, bevels, curved geometry, uniform tiny cubes,
micro-voxels, low-detail flat blocks, blurry or smooth textures, painterly brush strokes, anime, cel-shaded outlines,
glossy plastic, metallic reflections, neon colours, cold blue lighting, night, dark gloomy, sci-fi, modern, cluttered
background, text, watermark, cropped, cut off, multiple views, tilted horizon, fisheye
```
