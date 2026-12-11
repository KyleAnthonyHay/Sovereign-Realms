# Baal-Perazim: the mountain island (11 Dec 2026)

A battle map after the owner's marked concept picture (`References/Redesign/perazim_concept.png`): an island in a teal
sea, twin snow peaks with a gorge between them and a long wooden bridge across it, a waterfall, a river winding
south-west to the sea, a big north meadow and a bigger south plain, a cherry-blossom peninsula, a pier at the south.
Level `/Game/Maps/L_Perazim`, map key `perazim` (Battle, MenuOrder 110, generation 2), the AI's markers
`SourceArt/perazim.json`.

The name: Baal-Perazim, where David first beat the Philistines after he was made king (2 Samuel 5:20: "The LORD hath
broken forth upon mine enemies before me, as the breach of waters"). The breach of waters is the map's great fall.

The work is in three phases (`C:\Dev\SR-batch-1211\PERAZIM_BRIEF.md`): the lead roughs in the whole landform and the
tooling (this document, phase 1), two region agents refine it in parallel (`peaks`, `coast`: **The contract** below),
the lead integrates.

## The owner's brief, in short

- "Make a map that closely resembles this." Pink dots: five mines. Green circle: player one (the upper-left mountain
  plateau). Red circle: player two (the south headland, by the pier).
- "A lot of elevation ... high mountains with flat areas to build ... traversable by troops, but I don't want cliché
  staircases", and no more "straight slopes that go up and down": land that rises and falls naturally.
- "A long bridge in the middle between the two sides of the mountain." "A waterfall on this mountain too."
- The plains "not super flat everywhere", with "plenty of room for the people to build".
- "The scale of this map and the mountain should be that of Storm Crag"; the mountain "even more realistic".

## Scale: Stormcrag measured

`SourceArt/realmv2_terrain.npz` (Stormcrag, `L_RealmV2`): the playable square is 640 m (the table's 780 m is the ground
with its skirt). Its mountain's top stands **180 m** over the plain (184 m over the sea's bed datum); above 20 m its
foot is about 215 x 200 m (30,800 m2, a circle of 198 m), above 60 m 156 m across, above 100 m 69 m: a mean flank of
about 60 degrees, nearly all rock.

Baal-Perazim takes that scale: a **720 m square** (the island about 500 x 660 m, the sea round it; the concept is
taller than wide), the west peak **182 m**, the east peak 150 m, each horn's foot about 190 m across. The whole massif
(both mountains and their shelves) is about 390 x 230 m.

## Real mountains: what makes them read as real

Looked up on the web (sources at the end of this section) and turned into rules of the plan:

| What real mountains do | Numbers | In the plan |
|---|---|---|
| A slope has a profile: a convex shoulder, a free face (cliff), a debris slope at its angle of repose, a concave footslope (King's four elements; any may be missing) | scree 35 to 40 degrees at its top and gentler at its foot; grass holds to about 30 to 35 degrees | `perazim_shared.ease` (a hillside's profile: gentle at the foot and the brow); a knoll is concave at the foot and convex at the brow (`perazim_coast.relief`); cliffs only where two levels come close. Scree fans at the cliffs' feet are NOT built yet (`peaks`) |
| A horn is a peak with three or four concave faces and aretes on the edges between them; spurs are the dividers between bowls, never evenly spaced fins | Matterhorn: four faces | `perazim_peaks.PEAKS`: each peak has four aretes at uneven bearings, its faces scooped between them (`scoop`), its radius wandering |
| Gullies (couloirs) run straight down the fall line; they hold the snow longest, and the shaded sides too | Na Pali's flutes; avalanche tracks | `horns()`: flutes in the bearing, none on the aretes, deeper down the face; the gorge's head is a dry couloir (`GORGE`). The snow line wanders and lies lower in the shade (`perazim_bake.snow_caps`) |
| Snow does not hold on steep rock | it slides off above about 45 degrees and is all but gone by 60 | snow lies on the level tops of the beds only; the faces stay rock |
| Rock stands in beds: ledges where a softer bed weathers back, at irregular spacing, pinching out along the wall | Dolomites: metre-scale bedding, the big ledges irregular | `perazim_shared.strata`: beds of 1.5 to 3.5 m (2.5 to 6 m on the horns) whose levels wander over the land, so no ledge runs round the mountain as a contour |
| The treeline is no contour: trees climb highest on the spurs' shoulders, bare tongues run down the gullies; the forest thins before it ends | Selkirks: about 400 m lower in the gullies | `perazim_peaks.ecology`: the line wanders 16 m either way and the cover thins over the last 22 m. Gully tongues are not built yet (`peaks`) |
| A waterfall wants a hanging valley above its lip and a scoured basin at its foot | | the stream runs in its own gorge from a tarn to the lip (20.5 m) and leaps 12 m into a plunge basin 22 m across (`PK.REACH`, `POOL_FLOOR`) |
| Paths gain height by contouring and winding round shoulders; a sustained trail is 5 to 10 %, 15 % on rock, a mule road 22 % at most; never straight up the fall line; a switchback only where the slope needs one | "half rule": a trail's grade at most half the sideslope's | the spurs (below): curved, 17 to 23 % in the mean, 31 % at the steepest stretch; no switchback anywhere yet |
| What looks fake | constant-angle ramps; parallel walls; terraces of equal height running all the way round; cliffs meeting grass with no scree; a level snow line and treeline; symmetric cones | the rules above; the shelves' levels differ on the two mountains (22 / 36 / 50 and 24 / 36 / 44 / 60) and no shelf runs round a mountain |

Sources read: Wikipedia's *Scree*, *Angle of repose*, *Avalanche*, *U-shaped valley*, *Hanging valley*, *Arête*,
*Krummholz*, *Tree line*; the US Forest Service's *Trail Construction and Maintenance Notebook* (trail grades, the half
rule). From search summaries only: Na Pali's fluted cliffs, the Dolomia Principale's bedding, the Strada delle 52
Gallerie (a mule road of 22 % at most), King's four slope elements.

## The concept read as a plan

A pixel (px, py) of the picture lies at `x = (px - 630) * 0.4`, `y = (870 - py) * 0.4` metres for LOW ground (+X east,
+Y north). High ground stands further south than it is drawn (about 0.8 m a metre of height: the picture looks down at
about 48 degrees). The coast south of the mountains was traced from the picture itself (the land's mask, its outline
every 14 m): `perazim_coast.COAST`.

| In the picture | In the map (m) |
|---|---|
| The west peak (the taller), the east peak | (14, 262) 182 m; (140, 250) 150 m |
| The green circle: player one's plateau | the **home shelf**, 36 m, about 125 x 68 m round (-34, 214) |
| Mine 1, the summit plateau under the west peak | the **summit shelf**, 50 m; the portal at (-17, 284) in the peak's west face |
| The shelf under player one's | the **bench**, 22 m, over the north meadow |
| The long bridge | (44, 193) to (88, 187): 44 m, its deck at 36 m, 15 m over the gorge's stream |
| The east mountain's shelves | **landing** 36 m (the bridge's east end), **mine2** 44 m (mine 2 at (165, 215)), **low** 24 m, **top** 60 m (a pine ledge, not reached) |
| The waterfall and its pools | the great fall at the gorge's mouth (84, 138): 20.5 m down to 8.5 m; the plunge basin; the river's gate at (76, 104) |
| The river | 304 m from the gate to where it parts at (-76, -52), then two arms round the peninsula to the west coast; 8 m down to the sea |
| The plank bridges | four: `mid` (40, -12) and `ford` (-2, -21) between the meadow and the plain, `pen_n` and `pen_s` onto the peninsula |
| Mine 3, the forest edge at the meadow's north-west corner | (-70, 118), cut into the bench's south cliff |
| Mine 4, the cherry-blossom peninsula | (-172, -98), in the peninsula's rock knoll |
| Mine 5, above-left of the red circle | (-86, -178), in the east end of the wooded ridge |
| The red circle: player two | the south headland, 7 m, the castle at (-36, -238) |
| The pier at the south | player two's quay at (30..46, -304..-252), its pier running east into the bay |
| (not in the picture) player one's harbour | the quay on the meadow's north-west shore, (-194..-142, 52..68), its pier running north, by the sea stack at (-190, 162) |

## How the land is made (the answer to "no staircases, no straight ramps")

- **Shelves, spurs, and the mountainside through them.** A shelf is level ground inside a drawn outline
  (`perazim_peaks.SHELVES`). A **spur** is a walkable hillside that climbs from one shelf to the next along a curved
  axis (`SPURS`): its profile is `perazim_shared.ease` (gentle at the foot and the brow, steepest between: 1.175 times
  its mean), it is 12 to 18 m wide and its width wanders, it has a crown of a hand. The mountainside between is the
  smooth surface through every shelf, every spur and `CTRL`'s points (inverse-distance interpolation), so a spur lies
  ON the mountainside and not on a causeway, and a cliff stands only where two levels come close. There is no ramp
  with parallel walls and no stair of rectangles anywhere; a worn track (`PATHS`) is painted on the land and never
  grades it.
- **Rock stands in beds** wherever the land is steeper than 62 to 90 % (`perazim_plan.ROCK_SLOPE`,
  `perazim_shared.strata`): the cliffs between the shelves, the horns, the gorge's walls, the sea cliffs. The beds
  carry the redesign's rock facing (`perazim_bake.rock_facing`, Highcliff's).
- **Slabs.** The ground is still columns of half a metre whose heights are quarter slabs (12.5 cm), as Highcliff's:
  the game's grid and the block look need it. A hillside of 20 % is then a step of 12.5 cm every column or so, and
  `M_RD_Ground` draws a step of half a metre or less as turf all the way down (`TurfStep` 16.5, the map refresh's
  cure for "a ploughed field"), lit as level ground from far off. Finer steps were not needed: no walked slope is
  steeper than 31 %, so no riser on one is higher than a quarter slab. Decision recorded here; if the hillsides read
  as stairs in the game, the next thing to try is a material treatment of the risers, not a finer grid (the path grid
  is 50 cm).
- **The plains** are the datum (a plane 9.5 m at the mountains' foot, 6.5 m in the south) and a relief over it
  (`perazim_coast.relief`): a long swell of 1.2 m and a short one of 0.5 m, seventeen knolls, ridges and hollows
  (1.2 to 9 m), calm inside `FLATS` and the towns' pads. 85,000 m2 of the land is level within a quarter slab over 5 m.
- **The coast**: a beach where `BEACHES` says so (sand rising 8.5 %, the land coming up to the meadow 24 to 52 m from
  the water), a rock cliff everywhere else (its brink 5 to 9 m from the water). No land stands higher than
  `0.6 + 3 x` its distance from the water (the sea cliffs' envelope), so the massif falls into the sea in cliffs.
- **The river** runs in a cut channel (rock banks) for 60 % of its length and between laid-back banks for the rest
  and at every bridge (`CUT_SHARE`); it is wading water from bank to bank (the wading contract), so the laid-back
  stretches are fords and the bridges are the dry way over.

## How it is made

| Step | Where | What |
|---|---|---|
| The contract in code | `Tools/redesign/perazim_shared.py` | the grid, the datum, the seam, the gates, the starts, the mines, the long bridge's ends, the river's gate; `strata`, `ease` |
| The peaks | `Tools/redesign/perazim_peaks.py` | shelves, spurs, the mountainside, the horns, the gorge and the stream, tracks; `props`, `ecology` |
| The coast | `Tools/redesign/perazim_coast.py` | the outline, beaches, stacks, the relief, the river's reaches, the plank bridges, the harbours, tracks; `props`, `ecology` |
| The plan | `Tools/redesign/perazim_plan.py` | puts the regions together; rock, mines, water and beds, bridges, quays, slabs; the walk check; `--walk` writes `SourceArt/Redesign/Perazim/Previews/perazim_plan.png` and `perazim_oblique.png` |
| The props | `Tools/redesign/pzassets.py [--preview]` | `SM_RD_LongBridge`, `SM_RD_PlankBridge` (first builds) |
| The bake | `Tools/redesign/perazim_bake.py` | the ground's layers, the facing, the dressing, trees, snow, props' places, the layout, the water's quads |
| The level | `Tools/redesign/build_perazim.py` in the editor | STEPS `materials`, `props`, `meshes`, `terrain`, `level`, `forest` |
| The water | `Tools/ue59/water2_sheet.py`, `water2_plan.py`, `water2_bodies.py` with `perazim` | the Water System's bodies (generation 2) |
| The harbours | `Tools/ue/dress_harbours.py` | finger piers, slips, the quays' dressing |

Rebuild everything (an editor open on the project with a private inbox, `COMMON_BRIEF.md`):

```sh
Tools/.venv/Scripts/python.exe Tools/redesign/pzassets.py
Tools/.venv/Scripts/python.exe Tools/redesign/perazim_bake.py
python Tools/ue_py.py -c "exec(open(r'C:/Dev/SRW-ue59/Tools/redesign/build_perazim.py', encoding='utf-8').read())" 7200
python Tools/ue_py.py Tools/ue/dress_harbours.py                    # (the level open; a call of its own)
Tools/.venv/Scripts/python.exe Tools/ue59/water2_plan.py perazim
python Tools/ue_py.py -c "MAP='perazim'; BAKE=True; exec(open(r'C:/Dev/SRW-ue59/Tools/ue59/water2_bodies.py', encoding='utf-8').read())" 900
```

## The contract (phase 2: `peaks` and `coast`)

**Who owns what.** A region agent edits its own module and nothing else of the map's tooling.

| | `peaks` | `coast` | the lead |
|---|---|---|---|
| File | `Tools/redesign/perazim_peaks.py` | `Tools/redesign/perazim_coast.py` | `perazim_shared.py`, `perazim_plan.py`, `perazim_bake.py`, `build_perazim.py`, `VLMaps.cpp`, this document's shared sections |
| Props | `SM_RD_LongBridge` and any new prop of the mountains, in a NEW file `Tools/redesign/pzassets_peaks.py` (registered as `pzassets.py` does) | `SM_RD_PlankBridge` and any new prop of the lowlands (the zig-zag pier, blossom trees), in a NEW file `Tools/redesign/pzassets_coast.py` | `pzassets.py` (the two first builds: a region agent copies its builder into its own file and changes it there) |
| Ground | everything north of the seam's strip: the peaks, shelves, spurs, the gorge, the stream down to the river's gate, the plunge basin | the island's whole outline (the massif's sea cliffs too), beaches, stacks; everything south of the seam's strip; the river below the gate, the plank bridges, both harbours | the 16 m strip along the seam (the datum itself), the mines' cuts, the bridges' landings, the wading contract |
| Its section of this document | "Peaks: status" | "Coast: status" | the rest |

**The shared boundaries** (`perazim_shared.py`; a region agent changes none of these: ask the lead in its status section).

- **The grid**: 720 m square, 50 cm columns, quarter slabs; +X east, +Y north; the sea at 0.
- **The datum**: `datum(y) = 6.5 + 3 x smoothstep(y, -120, 100)`: 9.5 m at the mountains' foot, 6.5 m in the south. The
  coast's land is the datum plus `relief()`, the peaks' the datum plus `rise()`; the plan multiplies each by its own
  weight, which is 0 within 8 m of the seam and 1 from 16 m. So **along the seam the land is the datum whatever
  either agent does**, and each has 8 m on its own side over which its land comes down (or up) to it. A spur from a
  gate holds the datum until it is 12 m north of the seam (`spur_line`).
- **The seam** (the massif's foot), west to east: (-300, 104) (-128, 104) (-100, 103) (-60, 107) (-20, 110) (20, 112)
  (48, 110) (76, 104) (104, 106) (140, 102) (176, 92) (212, 86) (300, 86). North of it is `peaks`, south `coast`.
- **The gates**, where the ways cross the seam, the ground there at the datum (9.5 m): `GATE_W` (-112, 104), `GATE_M`
  (40, 111), `GATE_E` (220, 88). `peaks` keeps a spur's foot on each (its axis' first point within 10 m north of
  it); `coast` keeps a track's end on each. Neither moves a gate.
- **The river's gate**: (76, 104), the water at 8.0 m. `peaks`' last reach ends on it at 8.0 m or more; `coast`'s first
  reach starts on it at 8.0 m. The great fall, the plunge pool and everything upstream are `peaks`'; the levels and
  the course downstream are `coast`'s (the sea is 0).
- **The starts**: player one's castle at (-34, 214) on the home shelf at 36 m (`peaks` keeps the home shelf level at
  36 m and at least 6,000 m2); player two's at (-36, -238) on the pad `town1` at 7 m (`coast` keeps it).
- **The mines** (the portal's threshold, its yaw, its floor; the plan cuts the portal, the yard and the tunnel):

  | | Name | At | Yaw | Floor | Its ground is |
  |---|---|---|---|---|---|
  | 1 | `summit` | (-17, 284) | -90 | 50 | `peaks`' (the summit shelf; the peak's face behind it) |
  | 2 | `east` | (165, 215) | 35 | 44 | `peaks`' (the mine2 shelf) |
  | 3 | `meadow` | (-70, 118) | 0 | 9.5 | the yard `coast`'s, the cliff it is cut into `peaks`' (the bench's south face: keep it 9 m and more high within 20 m of the portal) |
  | 4 | `blossom` | (-172, -98) | 135 | 8 | `coast`'s (the peninsula's knoll: keep it 6 m and more over the floor behind the portal) |
  | 5 | `south` | (-86, -178) | 90 | 7 | `coast`'s (the wooded ridge's east end, the same) |

- **The long bridge**: its ends (44, 193) and (88, 187), its deck at 36 m (`LONG_BRIDGE`). `peaks` keeps the home
  shelf's and the landing shelf's rims under its ends at 36 m, and may reshape everything under it.
- **Walkable means**: a spur's steepest 4 m stretch is about 30 % or less (`perazim_plan.py` prints every spur and flags
  one over 34 %; today's steepest are 31 %), and the walk check's last line reads "every place reached from both starts" for both the 50 cm
  walk and the easy walk. A change that breaks either is not finished.
- **The coast keeps clear of the peaks' ground**: the outline stays 15 m and more from every shelf and spur (the plan
  prints `coast clearance` and flags less; today 18 m, at the west spur). `coast` does not move the massif's outline
  inwards; `peaks` does not move a shelf or a spur outwards past that.
- **Hooks of the bake**: `props(G, add)` and `ecology(G, E)` in each module; a region's hook touches only its own side
  (`G["seam"] > 0` is `peaks`'). The mines' and the bridges' props are the lead's (`perazim_bake.props`).

**Previews and builds: how neither clobbers the other.**

1. **The plan's previews are free**: `perazim_plan.py --walk --region peaks` (or `coast`) writes
   `Previews/perazim_plan_peaks.png` and `perazim_oblique_peaks.png` (the region alone, at full resolution) and
   nothing else. No lock, no editor. Do most of the shaping here. (The whole island: `--walk --tag <yours>`.)
2. **A scratch level each.** `PERAZIM_TAG=peaks` (or `coast`) in the environment makes the bake write
   `SourceArt/Redesign/Perazim_peaks/`, `SourceArt/perazim_peaks.json`, `Saved/Perazim_peaks/`, and
   `perazim_bake.py --region peaks` meshes only the 80 m chunks that touch the region. In the editor
   `TAG='peaks'; exec(build_perazim.py)` builds `/Game/Maps/Scratch/L_Perazim_peaks` from `/Game/Redesign/Perazim_peaks`
   and `/Game/UE59/Perazim_peaks`. Screenshots: `Tools/map_refresh_probe.py perazim <script> --url` is the lead's
   level; for a scratch level open it by its path with `vl.View free` lines (the probe's `at`).
3. **`L_Perazim`, `/Game/Redesign/Perazim`, `/Game/UE59/Perazim`, `SourceArt/Redesign/Perazim/` (but for the previews
   above), `SourceArt/perazim.json` and `perazim_terrain.npz` are the lead's alone.** Nobody runs an untagged bake or
   build in phase 2. Scratch folders (`*_peaks`, `*_coast`, `Content/Maps/Scratch`) are never committed.
4. **Commits**: each agent its own module, its own `pzassets_<region>.py`, its props' glbs and json in
   `SourceArt/Redesign/Meshes/`, its previews, its status section here. Private index, `git read-tree HEAD` before
   each commit (`COMMON_BRIEF.md`). The two modules never import each other.
5. **Unreal**: three sessions at most across all agents, 6 GB free before a launch, a private inbox each, editors on
   `/Engine/Maps/Entry` and closed between steps (`COMMON_BRIEF.md`).

SHARED BASE READY: (pending)

## Peaks: status

(the `peaks` agent's)

## Coast: status

(the `coast` agent's)

## Phase 1: what was built, checked and decided (the lead)

**Built.** The tooling above; the map in the table (`VLMaps.cpp`: the row, the size 720 x 720; `Config/DefaultGame.ini`:
`MapsToCook`); the water tools' and the picture tools' entries (`water2_plan.py`, `water2_sheet.py`,
`water2_bodies.py`, `look_harness.py`, `map_refresh_shots.py`: `perazim`); a first `L_Perazim`.

**The plan's numbers** (`perazim_plan.py --walk`, 11 Dec 2026):

- Heights -7 to 182.2 m; the land 214,000 m2 (41 % of the square); 85,000 m2 level within a quarter slab over 5 m.
- The spurs (length, mean, steepest 4 m): ascent 89 m 17 % / 22 %; descent 74 m 20 % / 28 %; west 68 m 21 % / 28 %;
  middle 60 m 24 % / 31 %; mine2 51 m 20 % / 25 %; lower 66 m 22 % / 28 %; east 72 m 24 % / 31 %.
- The water: the stream 112 m from 26.4 m in five falls of a metre to the lip at 20.5 m; the great fall 12 m; the
  river 304 m from 7.6 to 2.6 m in seven low falls; the arms 167 and 223 m to the sea. Decks: the long bridge 36 m
  over water at 21.1 m; the plank bridges 2 to 2.5 m over theirs.
- The walk: every place reached from both starts, by the 50 cm walk and by the easy walk (half-slab steps, clear of
  faces, a file abreast); 97.8 % of the dry ground off the rock reached (the largest piece not reached, 2,450 m2, is the
  col behind the peaks: scenery).

  | Easy metres from | mine 1 summit | mine 2 east | mine 3 meadow | mine 4 blossom | mine 5 south | the middle | own quay | the other start |
  |---|---|---|---|---|---|---|---|---|
  | player one (36 m) | 202 | 236 | 269 | 475 | 596 | 407 | 326 | 683 |
  | player two (7 m) | 752 | 750 | 414 | 285 | 98 | 308 | 118 | 683 |

**Balance, as it stands (an open point for the owner).** The marks give player one three mines within 270 m (the
summit's, the east mountain's over the long bridge, the meadow's under its bench) and player two one at 98 m and the
peninsula's at 285 m; the middle is 100 m nearer to player two, who also has the plain to build on and the harbour at
his door, while player one builds on 6,800 m2 of shelf with two ways down. Nothing was moved from the owner's marks to
even it. The levers, if he wants it evener: the meadow's mine further south-east (towards the river), or a sixth mine
in the south-east headland.

**The bake's numbers**: 81 ground chunks (conformed for Nanite: 2.78 M Nanite triangles), about 150 k rock and 16 k cut
facing blocks, 4,716 snow slabs, 2.9 M baked quads in 505 meshes (4.7 M triangles); 1,095 trees, 150 k plants; 105
props, 119 lamps. The plan
52 s, the bake 4.5 min, the editor's import of the 505 glbs 13 min, the level and the forest 2 min.

**Decisions** (the owner's notes are goals; these are the lead's choices, and why):

1. **720 m, not Stormcrag's 640 m.** The concept is a tall island; at Stormcrag's mountain scale (a horn 190 m across,
   180 m high) it needs 660 m north to south, and room for ships round it.
2. **Shelves at 22 / 36 / 50 m (west) and 24 / 36 / 44 m (east), not higher.** The peaks carry the Stormcrag height
   (182 m); the BUILT levels are low enough that every climb between two of them is 8 to 14.5 m, which a curved
   hillside of 50 to 90 m does at 17 to 23 %. At 60 m and more a shelf would need 300 m of road or a staircase.
3. **Hillsides, not graded roads.** Highcliff's roads were cut at 11.5 % with banks: the "straight slopes" of the
   owner's complaint. Here the track is painted on a hillside that is itself the way.
4. **One stream, one great fall** (the brief's reading: "dropping out of the gorge"). The picture also shows a
   second, smaller cascade down the gorge beside the fall; it is `peaks`' to add if the falls read thin.
5. **The long bridge is 44 m**, the picture's about 55 m: the gorge it crosses is 15 m deep there, and a wider
   gorge at that depth is a valley, not a gorge.
6. **Player one's harbour** (not in the picture; the brief's default): on the meadow's north-west shore by the sea
   stack, its pier running north, 326 m from the castle by the bench and the west spur. **Open question for the owner.**
7. **The harbours' piers are the game's `SM_Dock`** (the side's Dock, as on Highcliff). The picture's zig-zag pier is
   `coast`'s to build as a prop round it.
8. **The map wades** (generation 2, the default): the river from bank to bank where its banks are laid back, the
   shores' strip. The bridges are the dry way; the cut stretches (60 %) are not crossed.
9. **Snow is dressing** (slabs on the beds' tops, `MI_RD_far_snow`), not a layer of `M_RD_Ground`: the shared ground
   material is not touched.
10. **No scenery round the map**: an island; the sea runs to the horizon (`SM_PerazimWaterFar`).

**The first level and what was checked in the game** (11 Dec 2026, 04:08; `C:\Dev\SR-batch-1211\perazim_work\rebuild.sh`
is the whole sequence):

- `L_Perazim` built and saved: the ground, facing, dressing, snow, 105 props, both realms' buildings, both harbours
  (`dress_harbours.py`: two slips at player one's, three at player two's; the game logs all five), the Water
  System's bodies (`W2_Water` on `SM_PerazimWater2`, 21 fall markers), 29 markers. The New Game picture
  (`T_MapThumb_perazim`); the game measures the ground 720 x 720 m.
- **The game's own grid** (`vl.Path`, from each start to every mine's yard, both quays, the middle and the other
  start: 18 routes): all found. From player one: mines 149 / 199 / 195 / 393 / 469 m, own quay 283 m, the other's
  552 m, the middle 232 m, the other start 506 m. From player two: 558 / 541 / 337 / 205 / 72 m, the other's quay
  335 m, own 84 m, the middle 270 m. `vl.Bridges`: 5 of 5 a way over (the long bridge 69.8 m walked for 68.6 m).
- **Not checked**: a ship sailing, docking and unloading (the slips are found; no sail was made); units ordered to
  walk (routes only); the camera at the pan's limit beside the peaks; the frame's cost. Phase 3.
- The pictures (as the judging set of phase 3 will be: `Tools/map_refresh_shots.py`'s `perazim` views, taken with
  `Tools/map_refresh_probe.py perazim <script>`): `SourceArt/Redesign/Perazim/Previews/phase1/`: `concept`, `peaks`,
  `rts_home`, `rts_south`, `bridge`, `falls`, `west_spurs`, `river`, `peninsula`, `eye_bridge`, `eye_plank`, `eye_mine`,
  `eye_pier`, `eye_meadow`; the plan's own: `Previews/perazim_plan.png`, `perazim_oblique.png`.
- The terrain step re-saves the shared `MI_Val2_water` and `MI_Val2_water_far` (build_valley.py's baker, with the same
  numbers): restore them from HEAD after a build, never commit them.

**Where the first build differs from the concept, and who cures it**

| | What | Whose |
|---|---|---|
| 1 | The horns are stacks of rings: beds run round them like a wedding cake, the aretes and gullies are weak, there is no scree at the cliffs' feet. The rock is grey-green with moss; the picture's is warm tan with pale faces | `peaks` (first) |
| 2 | Snow is thin strips on the beds' tops from about 100 m; the picture's caps cover the top third, solid white | `peaks` |
| 3 | The massif is a broad round head (390 x 230 m) with wide green shoulders west and north-east; the picture's mountains rise from a narrower foot and their flanks are stepped shelves and rock down to the sea | `peaks` (the shelves, the flanks), `coast` (the outline north of the seam) |
| 4 | Pines: 1,095 trees on the whole map; the picture's mountains are thick with pines on every ledge and the west flank is a forest | `peaks` (its `ecology`) |
| 5 | The gorge's east wall under the long bridge reads as quarry terraces; the bridge's posts stand through them. The bridge is 44 m for the picture's 55 m | `peaks` |
| 6 | One fall of 12 m; the picture has the great fall beside a second cascade, and several pools below | `peaks` (the cascade), `coast` (the pools below the gate) |
| 7 | The beaches are scalloped (round `BEACHES` spots) and brown; the picture's are pale sand in long clean arcs. The quays are plain pale rectangles and their dredged basins dark rectangles | `coast` |
| 8 | No cherry-blossom trees (there is no such mesh yet): the peninsula and the east cove have the ordinary broadleaf trees | `coast` (a blossom tree prop, `ecology`) |
| 9 | Mines 4 and 5 stand in knolls too low for them: the rock built up over the tunnel shows as a brown stepped box | `coast` (a compact rock knoll of 9 m right behind each portal) |
| 10 | The pier is the game's T pier with finger piers; the picture's is one zig-zag pier | `coast` |
| 11 | The plains' relief is there (1 to 4 m) but hardly reads from the concept's view; the picture shows low rock outcrops along the east coast and the river's cut banks more strongly | `coast` |
| 12 | The sea stack is a plain cone | `coast` |
| 13 | The south plain shows soft square patches of shade at noon (the cloud layer's shadow, as on Highcliff) | the lead (phase 3: the sky) |
