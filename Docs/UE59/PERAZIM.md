# Baal-Perazim: the mountain island (11 Dec 2026)

A battle map after the owner's marked concept picture (`References/Redesign/perazim_concept.png`): an island in a teal
sea, twin snow peaks with a gorge between them and a long wooden bridge across it, a waterfall, a river winding
south-west to the sea, a big north meadow and a bigger south plain, a cherry-blossom peninsula, a pier at the south.
Level `/Game/Maps/L_Perazim`, map key `perazim` (Battle, MenuOrder 110, generation 2), the AI's markers
`SourceArt/perazim.json`.

The name: Baal-Perazim, where David first beat the Philistines after he was made king (2 Samuel 5:20: "The LORD hath
broken forth upon mine enemies before me, as the breach of waters"). The breach of waters is the map's great fall.

The work was done in three phases (`C:\Dev\SR-batch-1211\PERAZIM_BRIEF.md`): the lead roughed in the whole landform
and the tooling (phase 1), two region agents refined it in parallel (`peaks`, `coast`: **The contract** below), the
lead integrated it. **The map as it stands is "Phase 3: the map as handed over"**; the sections before it are the plan,
the contract and the regions' own reports, kept as they were written (where phase 3 changed a thing, that section says
so).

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
| The pier at the south | player two's zig-zag pier (phase 3): a landing on the headland's east shore (28..44, -284..-262), three legs of timber deck over the water to a wharf at (72..79, -328..-276), the game's dock and slips on the wharf's east side |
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
| The props | `Tools/redesign/pzassets.py`, `pzassets_peaks.py`, `pzassets_coast.py` `[--preview]` | the lead's `SM_RD_PlankBridge`, `SM_RD_ZigPier`, `SM_RD_Wharf`; the peaks' long bridge and snow; the coast's blossom trees, shore rocks, boardwalk and lintel |
| The bake | `Tools/redesign/perazim_bake.py` | the ground's layers, the facing, the dressing, trees, snow, props' places, the layout, the water's quads |
| The level | `Tools/redesign/build_perazim.py` in the editor | STEPS `materials`, `props`, `meshes`, `terrain`, `level`, `forest` |
| The water | `Tools/ue59/water2_sheet.py`, `water2_plan.py`, `water2_bodies.py` with `perazim` | the Water System's bodies (generation 2) |
| The harbours | `Tools/ue/dress_harbours.py` | finger piers, slips, the quays' dressing |

Rebuild everything (an editor open on the project with a private inbox, `COMMON_BRIEF.md`):

```sh
Tools/.venv/Scripts/python.exe Tools/redesign/pzassets.py           # (and pzassets_peaks.py, pzassets_coast.py when a prop of theirs changes)
Tools/.venv/Scripts/python.exe Tools/redesign/perazim_bake.py       # (it writes the two snow caps' glbs too: the editor's `props` step comes after it)
Tools/.venv/Scripts/python.exe Tools/ue59/water2_sheet.py perazim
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

SHARED BASE READY: 75cf73d9

PERAZIM FINAL: 2719e646

## Phase 3: the map as handed over (the lead, 11 Dec 2026)

`L_Perazim` is now the real map: both regions' work in one bake and one level, the leftovers finished, the audit and
the smoke checks done. The judging pictures are in `SourceArt/Redesign/Perazim/Previews/final/` (the list is below).

### Integration (the brief's seven steps)

| | Step | What was done | Where |
|---|---|---|---|
| 1 | The peaks' props | `SM_RD_LongBridge` is out of `pzassets.KINDS` (the first build is kept in the file for reference only); the bake imports `pzassets_peaks` so the kit knows the bridge on its stone piers. The four snow meshes are in `PZ_PROPS`; the `props` step is in the default steps and so runs after every bake | `pzassets.py`, `perazim_bake.py`, `build_perazim.py` |
| 2 | The rock's colour | `ROCK_TINT` default `(0.60, 0.46, 0.30)`. And `MI_PZ_rock`'s `MossAmount` 0.6 (`ROCK_MOSS`; it was 0.85): with the tan rock the lowland's bluffs and crags still read grey-green, from the moss on every block's top | `build_perazim.py` |
| 3 | The coast's props | The eleven names are in `PZ_PROPS`. `SM_RD_CragLintel` now takes the cliffs' own rock (`ROCK_PROPS`: `MI_PZ_rock`, its blocks tinted and mossed as the facing beside it): it was a dark grey panel over the portals of mines 4 and 5 | `build_perazim.py`, `pzassets_coast.py` |
| 4 | The hooks | **Kept as wrappers** (`perazim_peaks._wrap_layers`, `perazim_coast._hook`): the two regions were judged with exactly these, they wrap in a fixed order (peaks first, then coast, each on its own side of the seam), and folding them in changes no pixel. One thing was folded the other way: the peaks' `want / stand` (more cover asked for where the bake would take it off again) is gone, because the bake itself now lets a tree stand on level ground by a wall (below) | `perazim_bake.ecology`, `perazim_peaks.ecology` |
| 5 | Water and harbours | The untagged bake, `build_perazim.py` with all six steps, `dress_harbours.py`, `water2_plan.py`, `water2_sheet.py`, `water2_bodies.py`: `C:\Dev\SR-batch-1211\lead_work\build.sh` is the whole sequence | |
| 6 | `MI_Val2_water`, `MI_Val2_water_far` | Put back to HEAD after every editor run; not in any commit | |
| 7 | The path layer is sand | The mountains' tracks and yards are moved to the dirt layer too (`tracks_earth`), as the coast's are: earth tracks on the shelves, no ribbon of beach sand | `perazim_bake.py` |

### The leftovers

1. **Player two's zig-zag pier, walked over the water** (`perazim_plan.PIER1`, `port_pier`; `pzassets.py`
   `SM_RD_ZigPier`, `SM_RD_Wharf`). The 52 x 16 m sand quay is gone. In its place:
   - a **landing** on the headland's east shore (16 x 22 m at 1 m, the harbour house on it, a sea wall of piles);
   - the **pier**: three legs of plank deck 4.4 m wide on pile bents, (43, -279) to (58, -287) to (53, -302) to
     (73, -311), 54 m, a square landing over each corner, the piles standing up past the deck as mooring posts, no
     rail. Its deck is collision and is what a unit walks on, over open water (no ground under it: the grid takes any
     walkable surface, as it does a bridge's deck; it needs no `Name:Bridge` tag, which would make the enemy's AI count
     it as a crossing);
   - the **wharf** at its end, 52 x 7 m, running north to south 28 m off the shore: this one IS ground (at 1 m, tagged
     `Ground` as all terrain), under a finger of planks, with sheet planking, piles and a fender beam round it. That
     is the design's one compromise and its reason: the game's harbour (`SM_Dock`, `Team:1`) and
     `Tools/ue/dress_harbours.py` (which lays the finger piers and the slips' marks only on `Ground` at the dock's
     height) work on it exactly as on Highcliff's quay. `dress_harbours.py` laid two finger piers and **three slips**
     on it. The sea's bed does not shelve up to the wharf (the bed's shallows are the shore's only), and the water
     round its piles is deep.
   - The plan's walk takes the pier's deck as a bridge's (`perazim_plan.walk`); the plan's picture draws it.
   - Five rocks of the coast's `STACKS` stood in the two harbours' water (three in player one's basin, where a ship
     lines up for a slip; two where the wharf and its lanes now are): moved.
2. **The tunnel roofs** (`perazim_bake.tunnel_roofs`): rows of chipped blocks of the facing's own stone, mossed, their
   tops uneven, in place of the dark `quarry_back` slabs with a top of the ground's material. All five mines. With the
   lintel's rock (above) no portal has a dark or a pale panel over it.
3. **The dredged basins** (`perazim_plan.playable`, `BASIN_TAPER` 14 m): full depth before the quay's wall and to its
   ends, then coming up to the sea's own bed over 14 m beyond the ends and the far side, the edge wandering 5 m either
   way. Player two's basin is out in deep water now and does not show at all; player one's reads as the bay's own
   deep.
4. **The foot ditch** (`perazim_shared.strata`): no column of a face within 2 m of lower ground that no rock stands in
   is taken down under that ground.
5. **The peaks' small items:**
   - rock over the tunnel roofs: 2 above;
   - bare faces by a bridge: only the long bridge keeps 4 m (behind its stone abutments); by a plank bridge the rock
     stands up to 0.9 m beside the deck (`facing_all`);
   - trees by a tall wall: north of the seam a tree stands wherever the ground itself is level over 3 m
     (`perazim_bake.ecology`), so the ledges under 5 m wide carry pines.
6. **Optional, not done:** a second cascade beside the great fall (the plan's reaches are one chain, `ORDER`; a
   second stream is a second network), and taller drops on the river below the gate (the river's gate at 8.0 m is the
   contract's; `HP.step_bed` allows a fall of half a metre every 30 m). The head fall between the peaks (11.9 m) and
   the great fall (12.4 m) stand.
7. **Natural traversal** (the owner's main point). Looked at from eye level and from the RTS views
   (`final/eye_spur.jpg`, `eye_ascent.jpg`, `west_spurs.jpg`, `rts_home.jpg`). The spurs are curved hillsides with
   eased profiles and no parallel walls (phase 2), but from 40 to 120 m every quarter-slab tread was hatched with its
   riser: the riser's face was lit as a wall and drawn a fifth darker than the turf. A material treatment, on this
   map's own instance only (`build_perazim.py` `FLAT`, `SIDE`: `MI_Perazim_Ground`'s `FlatNear / FlatFar` 7 / 28 m for
   the material's 40 / 120, `SideNear / SideFar` 9 / 32 m for 220 / 420): a riser is a little wall only close by and
   is the turf of its own column from about 30 m. **From every RTS view and from 30 m on foot a hillside is now one
   smooth green slope** (`west_spurs.jpg` beside `phase2_peaks/west_spurs.jpg`). Within about 10 m on foot the
   treads are still blocks an eighth of a metre high: the game's block world, and the path grid's 50 cm columns;
   finer steps were not tried.
8. **The sky** (phase 1's note 13): the Redesign look's block cloud shadows (8 m texels) lay on the open meadows as
   hard rectangles of shade from the overview. This level's own numbers (`LOOK`: `RdCloudShade` 0.2,
   `RdCloudShadeLow` 0.12, on its sun's tags) make them faint; no other map changes.

### Decisions (the lead's, phase 3)

1. **The wharf is ground, the pier is not** (leftover 1): the harbour's code and tools are untouched and proven; only
   the walk to it is new.
2. **The harbour house stands on the landing**, 43 m from the dock (the game takes a house within 80 m); the crane at
   the wharf's south end.
3. **The hooks stay wrappers** (integration 4).
4. **The peaks' heights stay 169.5 and 136.5 m** (the peaks' decision 2: the sea cliffs' envelope). Stormcrag's top is
   180 m over its plain; these are 160 and 127 m over this one, the west the taller by 33 m. Higher needs the massif's
   coast moved north, which moves the whole outline.
5. **One snow**: the bake's slabs under the peaks' mantle are kept (the patches below the cap's edge).
6. **The far overview's pictures** (`concept`, `south_half`) are taken with `r.Nanite.MaxPixelsPerEdge 0.25`: from a
   kilometre the 80 m ground chunks' seams show as dark hairlines at Nanite's coarsest levels (as on the other new
   maps: `MAP_REFRESH.md`, open point 8). They are thinner with it, not gone; the game's own cameras do not show them
   but for the farthest zoom.

### Checked in the game (the final build)

- **Routes** (`vl.Path`, 18): all found. From player one: mines 160 / 202 / 217 / 396 / 488 m, own quay 259 m, the
  other's wharf 690 m, the middle 341 m, the other start 543 m. From player two: 587 / 583 / 337 / 202 / 71 m, the
  other's quay 328 m, own wharf 151 m (over the pier), the middle 265 m.
- **Bridges** (`vl.Bridges`): 5 of 5 a way over (the long bridge 70.1 m walked for 68.6 m).
- **Units ordered** (`vl.Spawn`, `vl.Order`): five swordsmen from the west gate (9.5 m) and the five of the home
  garrison ran to the long bridge's west end on the home shelf (36 m) by the west spur, the bench and the descent
  spur: all ten there in under two minutes; then over the long bridge to the landing shelf: all ten across.
- **Ships**: five slips (two at player one's quay, three at the wharf). The player's troop ship took five archers
  aboard at its own quay, left its slip, sailed out, docked in its slip again and unloaded: 5 of 5 landed. Put off
  the wharf it docked in slip 3 and unloaded: 5 of 5 landed on the wharf, and they walked the zig-zag pier to the
  landing in under half a minute (`final/smoke_ship_s_docked.jpg`, `smoke_pier_walk.jpg`).
- **The camera**: the game's overview camera over ten points on and beside the peaks, at its nearest and its farthest
  zoom (`vl.Look`, `vl.Cam.Log 1`). It is never inside a mountain: the camera ground holds it 1.5 m over the terrain
  under it (the log: "lifted ... cm"). At the nearest zoom on a horn it looks at a rock wall from a metre and a
  half; that is the zoom's reach, not a fault of the map.
- **The detail audit**: 329 props seated, none over a drop of more than 2 cm; eye-level pictures of every structure
  type (`eye_bridge`, `eye_plank`, `eye_pier`, `eye_wharf`, `eye_mine`, `eye_mine4`, and the mines from above); no
  ground texture smeared on a riser (a riser past 32 m is its column's own top texel, under a pixel wide).
- **The picture and the table**: `T_MapThumb_perazim` taken again and imported (`Tools/windows/map_thumbnails.ps1
  -Maps perazim`).
- Not done here: the Shipping build (the coordinator's), any play against the AI.

### The judging pictures (`SourceArt/Redesign/Perazim/Previews/final/`, noon)

`concept` (as the owner's picture is seen), `south_half`; `rts_home`, `rts_south` (the 300 m RTS view of each base),
`rts_plain`, `rts_meadow`, `rts_east`; `peaks`, `bridge`, `gorge`, `eye_bridge`, `falls`, `falls_wide`, `headfall`;
`pier`, `pier_high`, `eye_pier`, `eye_wharf`, `harbour_w`; `eye_spur`, `eye_ascent`, `west_spurs` (the spurs);
`mine1`, `mine2`, `mine4`, `mine5`, `eye_mine`, `eye_mine4`; `river`, `cascades`, `eye_plank`, `peninsula`, `cove`,
`stack`, `east_side`, `north_west`, `eye_blossom`, `eye_beach`, `eye_meadow`; and the smoke checks' own
(`smoke_*`). They are `Tools/map_refresh_shots.py`'s `perazim` views (`Tools/map_refresh_probe.py perazim
<script>`).

### Where the map still differs from the concept

| | What | Why |
|---|---|---|
| 1 | The peaks are 170 and 137 m; the brief's scale is Stormcrag's 180 m | decision 4 |
| 2 | One great fall and a head fall; the picture has a second cascade beside the great fall and stepped pools below it | leftover 6 |
| 3 | The dock at the pier's end runs north to south with the game's finger piers; the picture's runs east with posts | ships line up from the open bay in the east; the harbour is the game's |
| 4 | Player one has a harbour (the west beach); the picture has none | the brief's default, an open question |
| 5 | The lowland's rock is still greener than the picture's tan (moss on the blocks' tops) | the redesign's rock; `ROCK_MOSS` is the lever |
| 6 | On foot, within 10 m, a hillside's treads are blocks | leftover 7 |
| 7 | From a kilometre the ground chunks' seams are hairlines | decision 6 |

### What to try (the owner)

1. New Game, NEW MAPS, Baal-Perazim. From the home shelf walk troops down the west spur to the meadow and back up;
   look at the spurs from the RTS camera and on foot (V).
2. Send troops over the long bridge to mine 2; look down at the head fall from it.
3. Buy a troop ship at the west quay, sail round to the south, dock at the wharf, unload, and walk the zig-zag pier.
4. Play player two's side of it: the pier from the landing to the ships.
5. Zoom right in on the peaks and pan to the map's north edge.

## The owner's notes of 11 Dec: the south a tableland behind sea cliffs (p2cliffs)

The owner: "I want the enemy base to have elevated cliffs so that it can't be flanked as easily", then "this entire
area is what I mean", then the slopes, wading, streams, gold carts, sunken mines, seams, petals, and twice, emphatic,
natural ascents ("This is still a classic stairwell. You just made it wider. Take a look at how our mountain looks on
the good guy side"). The tooling is `b465bb7a` (Fable) and this pass (Opus); the pictures are
`SourceArt/Redesign/Perazim/Previews/p2cliffs/` (`before_*` from the 09:24 level, `after_*` from the final one).

### What the land is now

- **The tableland**: the whole south (`perazim_coast.TABLE`) stands `S.TABLE_Z` 18 m over the sea. Along the sea it
  ends in sea cliffs behind the beaches (a face 2.5 to 6.5 m wide in beds, a ledge part way up along some stretches,
  talus at the foot); the beaches stay as sand strips below. Towards the plain it ends in the escarpment.
- **The ways up are spurs, player one's kind** (`perazim_coast.ASCENTS`, `ascents()`, `ascent_line()`). Decision: the
  first cut's `LOBES` (broad ramps of one grade between two walls of the scarp) and the pier's `DELL` (a chute down
  through the sea cliff) are gone, both read as stairwells. Each ascent now is made the way `perazim_peaks` makes a
  spur, with the same code where it can be the same:
  - the profile is the spurs' own (`perazim_shared.profile`, moved there from `perazim_peaks`, which now uses it from
    there: no pixel of the mountain changes): gentle foot, steeper, slack shoulder, steeper, gentle brow, each ascent
    with its shoulder somewhere else (0.44 west, 0.58 east);
  - the walked ground on a bending axis, its width wandering, a crown of a hand, leaning to one side then the other
    and a swell every few metres (`perazim_peaks.rise`'s spur code), going into the land over 14 m at both ends;
  - round it a smooth hillside, an inverse-distance surface through the axis and the plain and upland round about
    (as `perazim_peaks.massif`), with a soft roll: the contours bend round the way (a shoulder where it stands out on
    the plain, a hollow where it reaches into the upland). No wall stands beside it;
  - the scarp gives way to it over 12 to 20 m more on each side (`taper`), so the cliff dies away towards the way.
  - **West** (from the plain by the river's south arm to the pine wood and mine 5) and **east** (from the plain by
    the east cove's head): 88 and 81 m, 7.9 -> 17.8 and 7.5 -> 17.8 m, steepest 4 m 19 % on both (player one's spurs:
    22 to 28 %). They cross the scarp 120 m apart; between them the scarp stands as a face for 40 m and more, so there
    are two chokes, not one broad slope (the coordinator's gate passed them).
- **The pier's way is a BANK** (`ASCENTS["pier"]["bank"]`, `bank_profile()`): the sea cliff over the bay gives way,
  along about 100 m of the coast, to a hillside from the strand's back up to the upland, 46 to 62 m deep. Its
  contours follow the coast; it has a spur's character: a gentle foot, a BENCH part way up (where along it wanders, and
  it sits at the way's turn), a short steeper stretch over it, an eased brow; a lateral warp of its contours (nothing
  at the foot and the brow), a low swell and two shallow hollows on it (`rolls`). Its depth is taken at the nearest
  point of the strand and smoothed, so it comes back to the cliff ALONG the coast and never in a wall running inland
  (an earlier try had one). The way crosses the strand from the landing, runs east along the bank's foot, turns on the
  bench and climbs back west aslant to the brow nearest the town: 186 m, 0.9 -> 17.0 m, steepest 4 m 28 %. Across a
  bank the walked ground is NOT levelled (that cut terraces, a step face above and below the way: tried and dropped);
  where the bank is steeper along the way than 22 % (`ASC_GRADE`) the bank itself is eased round the way over 12 m.
  Decision: a bank and not a spur because a spur must stand over lower ground on both flanks, and at the landing that
  is the beach; a spur out over the strand would have cut the beach in two.
- **The building room** (`relief()`): on the tableland the low knolls and swales (under 4 m) and the low rock scarps
  are gone (their rims took 4,000 m2 of the base's level ground); the wooded ridge (4.5 m) stays. Level building ground
  (flat within a quarter slab over 5.5 m, off rock and water) south of the scarp band: 20,535 m2 south of y -130
  (17,164 -> 17,800 m2 south of y -150) against 20,237 before; over the whole block from y -100 it is 22,538 against
  24,060, the difference being the escarpment's own band, which was plain and is now scarp and ascents. On the
  tableland at 16.5 m and over: 34,600 m2 level. The `town1` pad: 18.00 m everywhere under it.
- **The bake crash** (`TypeError: float32 is not JSON serializable`): the bake's json now writes numpy scalars as
  numbers (`perazim_bake.py`, the `json.dump` of the layout).
- **Gold** (`pzassets.gold_heap`, `build_gold_cart`, `build_gold_ore`): the owner again: "the cart should have more
  gold ... it still has some other little rocks in there. Please remove that". Gold only (the core too: no host rock),
  a full heaped load 0.68 m over the bed (0.5 m over the rim), 160 lumps tried, every lump's whole footprint inside the
  boards' inner faces (checked: gold x within +-0.85 of 0.905, y within +-0.43 of 0.48; the heap from 0.57 so a tilted
  lump's corner stays in the planks); the portal piles gold only. NOTE for a rebuild: the level's actors had kept the
  old `MI_PZ_stone` override on the cart's slot 2 (now its wood): `p2cliffs_work/fix_gold_slots.py` cleared the gold
  props' overrides; a full `level` step lays them right from the start.

### Checked

- The plan: walk and easy walk reach every place from both starts. The flank: with the two ascents and the pier's
  bank shut, no beach (west, south, the bay, the south-east, the cove, the south-west cove, the landing) reaches
  player two's start; with them open they do, only through them.
- In the game (`vl.Path`, 18 routes, all found): from player two: summit 579, east 590, meadow 333, blossom 221,
  south 71 m (mine 5), west harbour 322, own wharf 169, middle 277, player one 528 m. From player one: 165, 202, 221,
  396, 495 m, own harbour 259, the south wharf 681, middle 344, player two 535 m. `vl.Bridges`: 5 of 5.
- The flank in the game: from the west beach under the cliffs to the castle 249 m for 95 m straight (east along the
  beach, the landing, the bank), from the south beach 160 m for 85, from the bay 118 m (up the bank's west end), from
  the south-east 214 m, from the cove 311 m (round by the plain and the east ascent). Five swordsmen sent from the
  west beach reached the town by the landing and the bank.
- The harbour: a troop ship docked in slip 3 of the south wharf and unloaded: 5 of 5 landed.
- Wading: four swordsmen ordered into the sea off the west beach stand 0.6 to 0.85 m deep (`after_wade`).

### What to try (the owner)

1. From player two's town walk troops down the pier's bank to the wharf and back; and down each ascent to the plain.
2. Send troops along the beaches under the cliffs to the town: they go round by the landing.
3. Look at the bank and the two ascents from the RTS camera at near and mid zoom, day and night.
4. Wade troops off a beach; look into a mine cart.

P2CLIFFS DONE: 5bd193b9

## Peaks: status

PEAKS DONE: 94bbb4dc

(the `peaks` agent's, phase 2, 11 Dec 2026. Files: `Tools/redesign/perazim_peaks.py`, `Tools/redesign/pzassets_peaks.py`,
`SourceArt/Redesign/Meshes/SM_RD_LongBridge*`, `SM_RD_PzSnow_A/B*`, `SM_RD_PzSnowCap_W/E*`, the previews in
`SourceArt/Redesign/Perazim/Previews/phase2_peaks/`. Nothing of the lead's or of `coast`'s was edited; no shared
boundary was moved.)

**What phase 1 looked like and why.** Thin spikes on a smooth green dome, rings round the horns, quarry terraces in
the gorge. One cause for all three: the plan stands every slope between 62 % and about 200 % in beds
(`perazim_shared.strata`), and phase 1's land was full of such slopes (a cone, a dome's flanks, a gorge cut at 140 %).
A bed on a cone is a ring.

**The rule of phase 2: the land is either level or a wall** (`perazim_peaks.py`'s head). Nothing is left at a bedded
slope but talus, which is kept just under the plan's rock threshold (58 %).

| | What | Where |
|---|---|---|
| The mountainside | The smooth surface through the shelves, spurs and `CTRL` (as phase 1) is broken into **mesas**: plateaus of about 44 m with ragged outlines (cells of 13 m), each at the level of its own middle and up to 7 m off it, sheer walls between, a ledge 3 m down or up along them here and there. Green tops, rock walls, pines | `rise()`, `MESA`, `_cells` |
| The massif's foot | No wall within about 22 m of the seam: the ground rises 36 % to the walls' feet | `APRON` |
| The horns | Each mountain is several summits (`PEAKS`: the west peak, its east shoulder, the buttress between the two plateaus, its north shoulder; the east peak and its east and north shoulders), every one a horn with four uneven aretes and three or four gullies to a face, then broken into **pillars** (cells of 5 and 12 m, each at the horn's height at its own middle, a few metres off it). No bed runs round a horn; a face is a stack of blocks with level tops | `horns()`, `PILLAR` |
| The horns and the shelves | A horn comes down to a shelf's back in buttresses and bays (6 m at the rim, then 2.2 to 4.6 m a metre), and the west peak's foot is narrower towards player one's plateau (`ecc`): its south face tapers from the rim to the top. No drum | `rise()` |
| Talus | At the foot of every wall, debris at 58 % against its lowest 5 to 13 m, more under the gullies (fans), none along some stretches; bare (the ground's layers read it as rock), boulders on it | `_talus`, `ecology`, `props` |
| The gorge | Cut here, sheer: a slot of 12 to 19 m between the peaks, a **chasm 42 m wide and 13 m deep under the long bridge**, a mouth of 24 m; a talus floor, a ledge half way up along some stretches; rims 5 m and more over the water all the way (the great fall's headwall). The plan's own cut keeps only the stream's slot (`GORGE_WALL` 3) | `rise()`, `GORGE_HALF` |
| The water | A **head fall of 11.9 m** between the peaks (the stream now rises 22 m further north, at 40.5 m), then 8 m down in steps of a metre under the bridge (the water 13.75 m under the deck), the **great fall 12.4 m** and 9.5 m wide (it was 6) over a sheer headwall into a plunge basin 36 m across. The dry couloir above the head fall runs up between the peaks with old snow in it | `REACH`, `PROFILE`, `GORGE`, `BASIN` |
| The long bridge | `SM_RD_LongBridge` (52.5 m): a plank deck on a Howe truss, **two braced trestle towers on coursed stone piers** that stand on the gorge's floor (two pads level the ground under them: nothing stands through rock), strut fans, **stone abutments** 12.6 m wide in both walls (the bake stands no rock within 4 m of a bridge: the wall under each end is masonry, not bare earth), rails, a gate of posts at each end | `pzassets_peaks.py`, `PADS` |
| The spurs | The same seven, three lengthened (west 73 m, middle 68 m, east 77 m: mean 20, 20 and 23 %). The profile eases at the foot and the brow AND on a shoulder half way (`profile()`); the walked ground leans a little to one side and then the other and has a hand of swell (so the quarter-slab steps run as contours and not straight across the way); beside it a shoulder of gentle ground 2.5 to 5.5 m wide, then whatever the mountain is (a wall, or more hillside): no bank of one grade along a way. Each opens where it meets a shelf | `SPURS`, `spur_line`, `rise()` |
| The spurs' ground | On a spur the way is turf with a trodden line of earth, not the pale paved track: every quarter-slab step of the track drew a pale tread over a dark riser, a stone stair (eye level, `phase2_peaks/eye_spur_first.jpg`). The tracks on the level shelves are as they were | `_wrap_layers` |
| The mines | Mine 1: the north shoulder stands back over the portal (7 m of rock over the tunnel, then 1.7 m a metre and steeper). Mine 2: the shelf's north-west rim now runs through the portal, square to the tunnel, the east shoulder behind it. Mine 3: the bench's south rim was brought as near as the seam's band lets a shelf stand at its full height, 7 m behind the portal (the cliff is the bench's own, 12.5 m; the rock over the tunnel in front of it is the plan's hood) | `SHELVES`, `rise()` |
| Pines | On every ledge (cover 0.8 to 1), rim groves on the shelves with open middles, thinning from 54 to 88 m (the line wanders 14 m and comes 34 m lower in the gullies); a second, finer cast of pines north of the seam (414 more) | `ecology`, `_wrap_layers` |
| Snow | `SM_RD_PzSnowCap_W / _E`: a mantle over each peak's top third, WRITTEN BY THE BAKE from the plan's own heights (`perazim_peaks.snow_cap`, called from `props`): a hand on every top, the steps between the pillars filled high on the peak, thinning to its edge, lower in the gullies and the shade. `SM_RD_PzSnow_A / _B`: drifts of old snow in the gullies, on shaded ledges and down the couloir | `snow_cap`, `props`, `pzassets_peaks.py` |

**Numbers** (`perazim_plan.py --walk --region peaks`, with `coast`'s module as it stood at 2ffb10bd): heights to 169.5 m
(the west peak; the east 136.5 m: see the open points). Spurs, length / mean / steepest 4 m: ascent 89 m 17 % / 22 %;
descent 74 m 20 % / 28 %; west 73 m 20 % / 25 %; middle 68 m 20 % / 25 %; mine2 51 m 20 % / 25 %; lower 66 m 22 % / 28 %;
east 77 m 23 % / 28 % (phase 1's steepest was 31 %). Coast clearance 17 m. **Both walks: every place reached from both
starts.** Level building ground 73,700 m2 on the whole map; the home shelf is unchanged (level at 36 m, 6,800 m2).
The scratch bake (`--region peaks`): 2.75 M quads in 246 meshes, about 960 trees north of the seam (phase 1: 430),
321 props (40 boulders, 20 drifts, the two caps), 0 props over a drop.

**Checked in the game** (the scratch level `/Game/Maps/Scratch/L_Perazim_peaks`, not committed): the pictures in
`SourceArt/Redesign/Perazim/Previews/phase2_peaks/` beside phase 1's in `Previews/phase1/` (the same cameras: `concept`,
`peaks`, `rts_home`, `bridge`, `falls`, `west_spurs`, `eye_bridge`; and `gorge`, `headfall`, `falls_wide`, `mine1`,
`mine2`, `eye_spur`, `eye_ascent`, `east_side`, `rts_east`, `north_west`). The water was built in the scratch level too
(the head fall draws as a fall: 21 fall markers). NOT checked: `vl.Path` in the game (the scratch level is not in the
maps' table; the plan's two walks stand for it), ships, the camera at the pan's limit beside the peaks.

**Decisions** (and why):

1. **Mesas and pillars instead of smoother slopes.** The concept's mountains ARE stepped plateaus and stacked blocks,
   and the plan's beds turn any middling slope into terraces. Level-or-wall gives the concept's look and leaves the
   lead's `strata` nothing to ring.
2. **The peaks moved, and are a little lower than the brief's 182 / 150 m.** The plan's sea-cliff envelope (no land
   higher than 3 x its distance from the water) shaved phase 1's east peak to a plain cone (it stood 40 m from the
   sea). West (22, 272), east (116, 242): as far inland as the massif allows. Their tops are 169.5 and 136.5 m, held
   under 2.95 x the distance so that the envelope never cuts them. The west is the taller by 33 m. Higher needs a
   deeper massif (the coast further north) or shelves further south: the lead's and the owner's call.
3. **One stream, two falls.** The second cascade beside the great fall was optional; a head fall between the peaks
   (seen from the bridge and from the concept's view) was worth more than a second sheet at the mouth. The plan's
   `ORDER` of reaches is fixed, so a second stream is the lead's to add.
4. **The bridge stays 52.5 m** (the contract's ends); the chasm under it was widened to its ends instead.
5. **The ways are turf.** See the table. Readability from the RTS camera: the tongue of grass between rock walls is
   the way, and the tracks on the shelves lead to it. If the owner wants a drawn track on the slopes, it should be
   the ground material's to draw without risers, not a paved layer.
6. **Three things reach into the bake from this module**, as `coast` does for its beaches (all in `ecology()`, north
   of the seam only, printed in the bake's log): `layers()` wrapped (the spurs' turf), `place_trees()` wrapped (the
   second cast of pines), and `G["rock"]` raised on the talus (so the layers paint it as scree). The lead may fold
   them into `perazim_bake.py` and delete `_wrap_layers`.

**What the lead must do in phase 3** (in this order):

1. `Tools/.venv/Scripts/python.exe Tools/redesign/pzassets_peaks.py` AFTER any run of `pzassets.py` (which still
   holds the first long bridge and would write it over this one). Better: take `SM_RD_LongBridge` out of
   `pzassets.KINDS`.
2. `build_perazim.py`: `PZ_PROPS += ["SM_RD_PzSnow_A", "SM_RD_PzSnow_B", "SM_RD_PzSnowCap_W", "SM_RD_PzSnowCap_E"]`
   (they are in the redesign json's props; the level step needs them in `/Game/Redesign/Meshes`). The two caps' glbs
   are written by `perazim_bake.py` itself, so run the `props` step AFTER the bake, every time.
3. `build_perazim.py`: `ROCK_TINT` default `(0.60, 0.46, 0.30)` (the concept's warm tan; the pictures were taken with
   it, passed as a global; `perazim_peaks.ROCK_TINT` is not read by anything and may go).
4. Nothing else: the untagged bake takes this module as it is. The long bridge's uasset in
   `Content/Redesign/Meshes` is this one already.
5. Judge with `peaks`' cameras too (`C:\Dev\SR-batch-1211\peaks_work\pk_probe.py` lists them).

**Open points** (requests; none blocks integration):

- `perazim_bake.tunnel_roofs` draws a dark slab (`quarry_back`) up to the height of the rock beside the tunnel; with
  this module's cap it is 4 m at most, but it is still a dark panel over each portal. Rock facing over it would be
  better.
- `perazim_bake.facing_all` leaves faces within 4 m of a bridge's line bare. The long bridge's abutments cover it;
  the plank bridges have none.
- The bake's `stand` lets no tree grow within about 2.5 m of a tall wall; the ledges under 5 m wide stay bare.
- `perazim_bake.snow_caps` (the slabs on level tops from about 95 m) is kept under the mantle: it gives the patches
  below the cap's edge. If the lead wants one snow only, drop it and lower `snow_cap`'s `share`.
- The peaks' heights (decision 2).
- The scratch content (`Content/Maps/Scratch`, `/Game/Redesign/Perazim_peaks`, `/Game/UE59/Perazim_peaks`,
  `SourceArt/Redesign/Perazim_peaks`, `SourceArt/perazim_peaks*`, `Saved/Perazim_peaks`) is not committed and may be
  deleted after phase 3.

## Coast: status

COAST DONE: 897f8454 (the first pass: `2ffb10bd`)

Phase 2, the `coast` agent (11 Dec 2026). Everything is in `Tools/redesign/perazim_coast.py` and
`Tools/redesign/pzassets_coast.py`; no file of the lead's or of `peaks` was edited. Built and looked at in the scratch
level `/Game/Maps/Scratch/L_Perazim_coast` (never committed); `L_Perazim` was not touched.

**What was built** (the owner's words first, the coordinator's order):

| | Asked | Done | Where |
|---|---|---|---|
| 1 | "The plains are cut into a grid by long straight dirt paths": open, unbroken meadow | No road crosses a plain. Thirteen short worn stubs are left (8 to 20 m, each an S): one at each end of the four plank bridges, one at each gate of the mountain, one at each quay. They are earth (the dirt layer), not gravel | `paths()`, `ground()` |
| 1 | "not super flat everywhere ... but plenty of room to build"; relief that reads from the RTS camera | Fifteen broad knolls and swales (1.2 to 3 m) and the wooded ridge (8 m), eleven SCARPS (a gentle back and a rock face of 2.6 to 5 m that looks south, to the RTS camera), 22 rock OUTCROPS by the coasts (3 to 4.6 m, two or three lumps each, stony tops), and the relief's TONE in the ground's masks (see Decisions 3). Level building ground: 73,700 m2 (phase 1: 84,700; the four `FLATS` and player two's pad are as they were) | `KNOLLS`, `SCARPS`, `OUTCROPS`, `relief()`, `ground()` |
| 2 | Pale sand beaches in long clean arcs, turquoise shallows | Six `BEACH_RUNS` along the outline itself (not round spots): sand 13 to 21 m wide rising 8.5 %; the path layer alone and whole on it (no gravel blotches, no shingle line, no grass tufts, one pebble in twelve); the sand's colour is this map's own `T_HC_path` (`sand_texture`, mean 186 / 152 / 94) | `BEACH_RUNS`, `shore()`, `ground()`, `stones()`, `sand_texture()` |
| 2 | Brown rocky low cliffs and boulder bands between the grass and the sand | Behind every beach a rock bluff of 3.75 to 6 m (the plan's own bedded rock and facing), open in fourteen named `GAPS` (a grassy dune slope: the way down to the beach and a landing's way up); 148 shore rocks (`SM_RD_SeaRock_A..C`) at the feet of the bluffs, cliffs, scarps and outcrops, each bedded a hand under the lowest ground beneath it; two rowboats drawn up on the sand | `BLUFF_H`, `GAPS`, `props()` |
| 2 | Rocks in the shallows; the sea stack a rugged rock, not a cone | 34 rocks (14 in phase 1), each a sheer column with a broken top on a low skirt; the sea stack is five columns of different heights (21 m the tallest) grown together | `STACKS`, `stacks()` |
| 2 | The east cove's sandy beach | One run from the east coast round the cove's west and south shore, the bluff behind it, blossom over it | `BEACH_RUNS[1]` |
| 3 | Cherry-blossom trees in the kit's style, west peninsula, east coast, south; round trees and pine clusters where the picture has them | `SM_RD_Blossom_A..C` (trunk and leaves, 5 / 6.5 / 8 m; the crown is the kit's `paint` slot tinted by the vertices in four pinks: no new material). 121 of them in twelve groves (`BLOSSOM`); they are trees of the level's `AVLForest` like any other (trunk collision, crown). The plains are open (the bake's own groves thinned to a lone tree); nine pine woods (`PINES`), ten broadleaf groves at the meadows' edges (`GROVES`) | `ecology()`, `trees()`, `pzassets_coast.py` |
| 4 | Player two's zig-zag wooden pier and dock, still the game's harbour; player one's harbour | The game's harbour is untouched in what it does (the quay, `SM_Dock`, the basin: `PORT0`, `PORT1` as phase 1 had them; `dress_harbours.py` lays its finger piers on it as before: 92 pieces). On each quay `SM_RD_PierWalk`: a zig-zag plank boardwalk from the quay's landward corner to the pier's root, mooring posts at its corners, a row of piles and a fender beam along the sea wall; the quay itself is a sand hard, not a pale stone rectangle. See Open points 1 | `props()`, `ground()`, `pzassets_coast.py` |
| 5 | The river: a meandering channel cut into the plain, rocky banks, small pools and cascades, the plank bridges | Narrower (about 6 m for 12, 10 m at a pool), 84 % of it in a cut with rock banks (60 % in phase 1), the plain 2.5 to 3.5 m over the water; six pools on the river and four on the arms where the channel opens out under a fall; the decks 2.25 to 2.75 m over the water, so a bridge crosses the cut nearly at the plain's level; a few more bends. The falls are low (four of 0.5 m on the river, eight of 0.5 to 1.25 m on the arms): see Open points 3 | `REACH`, `Width`, `PROFILE`, `CUT_SHARE`, `BRIDGES` |
| 5 | Mines 4 and 5 in proper rock knolls (the brown stepped box) | `CRAGS`: a rock crag 10.75 m over each mine's floor, a wall over the portal, a lower shoulder round the block over the tunnel, an irregular outline. It stands over everything the plan would build up over the tunnel, so the box is gone. `SM_RD_CragLintel` covers the tunnel's dark roof blocks over the portal | `crags()`, `props()` |

**Decisions** (and why):

1. **Beaches are runs of the outline, with a bluff.** A beach's weight is the distance to a stretch of `COAST`, so it is
   an arc as long as the stretch; the bluff is what the concept shows between grass and sand all round the island. The
   bluff never stands higher than the plain behind it, and where it is lower the plain comes down to its brink over
   22 m. No beach shapes the land within 26 m of the seam or 44 m of a gate, and none north of the seam (the contract).
2. **Four more places where a region speaks to the bake.** The bake has two hooks (`props`, `ecology`). This region
   also needs: which KIND a tree is (`trees(G, SC)`), the ground's layers (`ground(G, L, mf)`), the stones on the sand
   (`stones(G, things)`), the sand's texture (`sand_texture(path)`). They are plain functions; until the bake calls
   them, `ecology()` wraps the bake's own `place_trees`, `layers`, `dress` and `path_texture` with them once
   (`_hook`, switched off by `COAST_HOOKS = True` in the bake or `HOOK_BAKE = False` here). So a tagged or an untagged
   bake gives the same coast with no line of the lead's changed. `peaks` did the same for its spurs and pines; the two
   wrap in turn and each keeps to its side of the seam.
3. **The relief's tone is in the masks.** `M_RD_Ground` lights a far hillside as level ground (so slab steps do not
   read as stairs), which also takes away the shading a gentle rise is seen by: the plain was one flat green from the
   RTS camera whatever its relief. `ground()` puts it back in the `shade` and `lush` masks: the side of a rise turned
   from the noon sun shaded and cool, the side turned to it warm, the swales lush (`TONE`). Only this side of the seam.
4. **The path layer is sand; the tracks are earth.** The path layer's texture is this map's own copy, so the sand's
   colour costs no shared asset. On this side of the seam the worn tracks and yards are moved to the dirt layer.
   **`peaks`' tracks are still the path layer and now take the sand's colour**: they are paler than in phase 1. If the
   lead wants them as they were: the same two lines for the whole map (`ground()`: `track`, `L["dirt"]`, `L["path"]`
   without `* coast`), or a second texture.
5. **Player two's pad** is `(-42, -240, 40, 28)` (was `(-42, -246, 40, 32)`): its south edge stood on the bluff's
   brink as a straight terrace. The castle, the start and every building of the layout are on it as before.
6. **The quays are sand hards.** The concept has no stone quay; the pale cobble rectangle was the lead's note 7.

**Checked** (the scratch level, 11 Dec 2026, 06:20):

- The plan: "every place reached from both starts" for the 50 cm walk and the easy walk; the spurs and the coast
  clearance as `peaks` has them (no line of them is the coast's). Easy metres from player two: mines 3 / 4 / 5
  415 / 285 / 98, own quay 118, the bridges 271 / 216 / 300 / 203; from player one to its quay 357, to mine 3 281.
- The bake: 311 props seated, none over a drop of more than 2 cm.
- The game's own grid (`vl.Path` from player two's start; the mountain's ground is not in this scratch level): mines
  3, 4 and 5, both quays, the middle, the three gates and both peninsula bridges: 11 of 11 found. `vl.Bridges`: 5 of 5.
- NOT checked: a ship sailing, docking and unloading; units ordered to walk; anything from player one's start. Phase 3.
- **A scratch level is not in the maps' table, so the game takes it for a first-generation map and `UVLShore` builds
  its own beaches at play start**: white bands on every beach and white rings round the rocks. They are not in the
  level. Send `vl.Shore clear` first when taking pictures of a scratch level (the pictures below did).

**Pictures** (the game, noon): `SourceArt/Redesign/Perazim/Previews/coast/`: `concept`, `south_half`, `rts_south`,
`rts_plain`, `rts_meadow`, `rts_east`, `river`, `cascades`, `peninsula`, `cove`, `stack`, `pier`, `harbour_w`,
`mine4`, `mine5`, `eye_blossom`, `eye_pier`, `eye_beach`. Before: `Previews/phase1/` (`concept`, `rts_south`,
`river`, `peninsula`, `eye_pier`). The plan's own: `Previews/perazim_plan_coast.png`, `perazim_oblique_coast.png`;
the props': `SourceArt/Redesign/Previews/pz_Blossom.png`, `pz_PierWalk.png`, `pz_SeaRock.png`.

**Phase 3: what the lead does to take this in.**

1. `build_perazim.py`, `PZ_PROPS`: add `pzassets_coast.PROPS` (eleven names: `SM_RD_Blossom_A..C_Trunk` and
   `_Leaves`, `SM_RD_SeaRock_A..C`, `SM_RD_PierWalk`, `SM_RD_CragLintel`). Their glbs and jsons are committed
   (`Tools/.venv/Scripts/python.exe Tools/redesign/pzassets_coast.py` makes them again); their `.uasset`s in
   `/Game/Redesign/Meshes` are committed too, from the scratch build. Without this the level step prints `MISSING`
   for them and the forest step "missing mesh" for the blossom trees.
2. The bake: nothing to do (Decisions 2). To call the four functions in the open instead: `COAST_HOOKS = True` in
   `perazim_bake.py`, then `SC = CO.trees(G, place_trees(G))`, `L = CO.ground(G, L, MF)` after `layers()`,
   `things = CO.stones(G, dress(G, F, L))`, `CO.sand_texture(os.path.join(P.RD_OUT, "T_HC_path.png"))` after
   `path_texture()`.
3. The rest of the rebuild as in "How it is made": `dress_harbours.py` and the water tools need nothing new.
4. `layout()` reads `CO.FLATS` and `P.PADS["town1"]`: both still there (the pad's numbers changed: Decisions 5).
5. Decide about `peaks`' tracks (Decisions 4).

**Open points and requests to the lead** (none of them could be done in this region's files):

1. **The pier is still the game's T pier.** The concept's pier IS the zig-zag; here the zig-zag is a boardwalk on the
   quay that leads to the T pier. A walked zig-zag pier over the water would need the plan's quay (`HP.port`: a
   52 x 16 m pad at `DOCK_Z`) to be a narrower shape, and the plan's beach taper (`beachy`: everything within 7.5 m of
   the sea and under 2.6 m, but for the quay) to leave a pier's deck alone. Default taken: the harbour works as on
   Highcliff, the zig-zag is dressing.
2. **The dredged basins are still dark rectangles** (`dep = max(dep, PORT_BASIN)` inside `basin`, the plan). A taper of
   the depth over the basin's last 8 m would round them.
3. **The river's falls are low.** `HP.step_bed` gives the levels from the sea upwards at 0.4 % and lets a fall of half a
   metre stand only every 30 m, so the three cascades asked for right under the gate became part of the pool's last
   fall (the pool reach, `peaks`', ends 8.12 to 7.00 m at the gate) and the river starts at 7.00 m, not 8.0. A cascade
   of several metres below the great fall needs the gate's level or the datum there raised: a contract change.
4. **The mines' cut** (`perazim_plan.playable`, the lead's): the yard's side benches and the open slot of the tunnel
   are as they were; on a crag the slot's roof blocks (`tunnel_roofs`, `quarry_back`) show dark on the crag's top
   behind the lintel. A top of `rock` there would hide them.
5. **The foot of every rock face has a ditch one column wide** where `strata` takes the first column of the face down
   to the bed below (0.75 m for sand at 1.6 m at the bluffs' feet). It reads as a shadow line; a shore rock within 3 m of it is bedded on
   its floor. A `np.maximum(hq, h_foot)` in `strata` would close it. The lead's file.
6. The scratch build's first run imported the two first-build bridges again (`SM_RD_LongBridge`, `SM_RD_PlankBridge`;
   the later runs imported this region's props only). The plank bridge's was put back to HEAD; the long bridge's is
   `peaks`' and was committed by `peaks` afterwards. Nothing of them is in this region's commits. `MI_Val2_water*` were
   put back to HEAD after each build. `SM_RD_PlankBridge` itself is the lead's first build, unchanged.
7. Player one's harbour is where phase 1 put it (the meadow's north-west shore, by the sea stack): still an open
   question for the owner.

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
