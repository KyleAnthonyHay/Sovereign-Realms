# Second-generation water (9 Dec 2026)

The owner's brief: "Water updates for second-generation maps ... clear, realistic-looking oceans and rivers that complement
the voxel style, using Unreal's Water System for the main surfaces, animated materials for shoreline foam and gentle wave
wash, Niagara particles for spray and splashes, and localized Niagara Fluids simulations for nearby interactions ...
visible seabeds and riverbeds in shallow areas and natural transitions into deeper water ... troops wade approximately one
metre outward from beach shorelines, with a firm movement boundary beyond that strip ... enter and walk through rivers ...
subtle ripples and splashes around moving troops, scaling effects with camera distance".

## Which maps

`FVLMap::Gen` in the map table (`VLMaps.cpp`; `VLMaps::GenOf(World)`, `VLMaps::IsSecondGen(World)`):

| Gen | Maps | What happens to them |
|---|---|---|
| 1, first generation | the maps older than Haven Sound: Kingsford, Crownfall, Stormcrag (and its Test World), Twinhold Isle, Stonebridge Vale, Sundered Isles, the Proving Grounds | nothing: `M_VoxWater`, `UVLShore`, `UVLWaterFX` as before |
| 0, neither | Haven Sound, Lanternwick Vale (and its Test World) | nothing |
| 2, second generation | the maps made after Lanternwick Vale: **Lanternwick Falls** (`L_ValleyV2`), **Highcliff Reach** (`L_Highcliff`), the Quarry Look Test (`L_LookMine`: no water, so nothing to do) | everything below |

Everything new is gated on `Gen == 2` or lives in assets only those levels use (`/Game/Materials/water2`,
`/Game/FX/water2`, the levels' `Water2` folder). No shared material, texture, system or mesh was edited: the second
generation reads `/Game/FX/water`'s lace texture and particle materials as they are.

**Highcliff Reach wades in its sea only** (`FVLMap::WadeTop`, the second pass of 10 Dec below): its rivers and lake
stay shut, the owner's 9 Dec decision ("disable river travel on that map, so re-add the walls"), and are crossed by the
four bridges. It is also the second-generation map with **harbours** (10 Dec, "Boats in the new water" below).

## The parts

| Part | What | Where |
|---|---|---|
| The surface | A body of Unreal's Water System (`AWaterBodyCustom` `W2_Water`, a `WaterZone`) on the plan's own water, `SM_<Map>Water2`: every pool flat at its level, the lake, the sea, the falls' faces; a step of level of 30 cm or less (a reach comes down by many of 12.5 cm) is a slope, not a face (as faces they drew as white lines across the river). A second body, `W2_WaterFar`, for the water beyond the map | `Tools/ue59/water2_plan.py` (the quads), `water2_bodies.py` (the bake, the bodies) |
| The water | `M_W2_Water`: Single Layer Water. Clear: the bed is seen through the shallows and goes as the water deepens (absorption and scattering per cm), so shallow-to-deep is the real bed's depth | `Tools/ue59/water2_materials.py` |
| Foam and wash | The same material's top layer (lit by the sun and the moon): a lace line wherever the water meets anything (the scene's depth), a soft band along the shore, thin sheets of foam running in to the shore one after another on open water, streaks carried by a river's current, white water down the falls' faces | the same |
| What kind of water | `UVLWaterLook`'s shore map (distance to the shore, how open the water is, the way a river runs), measured when the map opens from the game's own block sheet, handed to the bodies' material | `VLWaterLook.cpp` |
| The beds | The ordinary ground, shaped for wading: `WATER_CONTRACT` below | `Tools/ue59/valley2_plan.py`, `Tools/redesign/highcliff_plan.py` |
| Spray | Niagara: spray, drops and foam at the foot of every fall of half a metre and more, a standing mist under a great fall | `NS_W2_FallSpray`, `NS_W2_FallMist`; `UVLWaterGen2` |
| Troops | Niagara one-shots by the camera's distance: a stride's splash near, a ripple further off, a faint wide ring in the RTS view; a splash where a unit steps in | `NS_W2_Step`, `NS_W2_Ripple`, `NS_W2_RippleFar`, `NS_W2_Enter`; `UVLWaterGen2` |
| Nearby | Niagara Fluids' shallow water (the engine's `Grid2D_SW_Pool`) on an 8 m patch round troops wading near the camera, pushed by their legs, seen through the water's own material | `NS_W2_FluidRipples`; `UVLWaterGen2::TickSims` |
| The rules | Wading: the path grid's floor under shallow water, the water wall at the wading strip's edge, the pace | the `wading` agent: `UVLGrid`, `VLWading.h` |

**The game's truth is unchanged**: the block sheet actor tagged `Water` (`SM_Valley2Water`, `SM_HighcliffWater`) stays in the
level with its collision for the grid's, the fog's and the shore map's queries, and is only not drawn (as `L_Valley`'s).
The Water System's bodies have no collision and no tag.

**Silhouettes.** A unit hidden by something shows through as a silhouette (`M_Silhouette`: the scene's depth before the
unit's custom depth). Clear water over a wading unit's legs is not hiding them, so on a second-generation map the
bodies write custom depth too, with the stencil that is never shown (2): no silhouette under the water, everything
over it as before (`UVLWaterLook::Build`). `M_Silhouette` itself is untouched.

**Why a Custom body** and not River / Lake / Ocean bodies (tried first): a spline river cannot be a stair of flat pools
with falls, a lake cannot have a cliff in it, and with no Landscape the zone's water mesh draws nothing while a body's
own static mesh came out as 60 triangles (a river) or empty (the lake). A Custom body is the same Water System (zone,
water body component, the Single Layer Water path) on the mesh the plan already makes, so the water is exactly where
the game says it is.

## 10 Dec 2026: one continuous surface, the shore's taper, the wake

The owner, after the first builds: "the water still looks blocky ... where the river drops it should run as a continuous
sloped surface"; "the shore doesn't have that tapered off vibe"; "I didn't see the water reacting to my character".
What changed (the game's truth, the block sheet tagged `Water`, the beds and the wading rule are as they were):

- **The surface is one continuous mesh** (`water2_plan.py`, `surface()`): no upright face anywhere. A fall (a step of
  the level of more than 30 cm) is a sheet that leaves the lip and comes down to the lower pool in an arc over the
  lower pool's own cells (`FALL_ARC`: a 1.25 m drop lands 2.2 m out, a rapid; the great waterfalls within `RUN_MAX`
  4.5 m); every corner of the grid has one height, so a fall across the blocks' diagonal is a slope and not a zigzag
  of faces; where a sheet stands over its pool beside a bank it has a skirt down to the pool. The vertex normals are
  the surface's own (a file beside the quads, `SM_<Map>Water2.vn.bin`, which `build_valley.py`'s baker reads). The
  spray's markers moved to where the sheets meet their pools (`run` in the falls' json).
- **White water by slope**: `M_W2_Water` lays streaks of foam running down wherever the surface is steep (`SlopeLo`,
  `SlopeHi`, `FallSize`, `FallRate`, `FallFoam`): rapids, cascades and the great falls are the same water as the river.
- **A river runs**: short ripples carried down the current in two phases that fade into each other (`FlowRipple`,
  `RippleLen`, `FlowLen`, `FlowRun`), laid in the world's own directions so the map's 8-bit direction of flow makes no
  creases.
- **The taper** (`TaperDist` 6.5 m, `ShoreScatter`, `ShoreAbsorb`, `DeepDist`, `DeepAbsorb`): by the shore the water
  scatters and absorbs little whatever its bed, so it is nearly clear at the waterline, turquoise over the shallows and
  deep blue far out on open water. The surface's specular and its ripples fade to nothing where the water is thinner
  than `EdgeSoft` (22 cm): no hard line where water meets sand.
- **The wash** (the sea and lakes): waves come in to the shore; the surface near it rises and falls with them (world
  position offset, `WashAmp` 5 cm, `WashPeriod`, `WashLen`, `WashBand`), each front is a line of foam, and thin water
  is lace (`WashThin`).
- **Wet sand**: the dry blocks at the water's level or just over it, within 1.6 m of the water (a bank that stands
  higher: its edge block only), carry a film of the same material (the mesh's quads with vertex colour red 0): it
  darkens the sand (`WetDark`), gives it a sheen (`WetRough`) and each wave's lace runs over the lowest of it.
- **Light on the bed**: what is seen through shallow water is brightened in a drifting net (`Caustics`,
  `CausticDepth`), with the engine's own refraction.
- **Not a decal**: the wet sand and the caustics were first a decal over the map; the project runs with `r.DBuffer`
  off (on purpose) and that decal drew nothing, so both are in the water's own mesh and material.
- **The bed was not re-cut.** The shore's bed is still the wading contract's (two columns of 25 and 50 cm, then the
  drop to 1.25 m and a shelf): changing it moves the wading strip and means baking both maps' ground again. The taper
  is the water's (by distance from the shore, not by the bed's depth), so it reads gradual over several metres anyway.
- **The wake** (`UVLNinja`): a FluidNinja water simulation woken for the first time kept the plane it was parked on,
  300 m under the map, and took no point at all (since the 9 Dec change that re-initialises a pooled simulation only
  when it holds old fluid): that is why nothing reacted. A simulation that lies on the ground is now initialised again
  whenever it wakes at another height. A wader's way is its velocity or, if that says more, where it was a frame ago
  (the hero under the player's hand); each wader writes three points a frame (two legs and the water pushed ahead);
  the material shows the simulation plainly (`NinjaSlope` 3.2, `NinjaMax` 0.55, `NinjaFoam` 1.5 over
  `NinjaFoamFloor`). Seen: King David wading mid-river with a white wake behind him, 10 to 12 % of the simulation's
  texels holding fluid (0 % before).
- Highcliff Reach does not wade, so there the hero stops at the waterline and there is no wake to see. (Until the second pass, below: it wades its sea now.)

## 10 Dec 2026, second pass: the taper in the ground, Highcliff wades its sea, the wash made plain

The owner's decisions after the first pass (relayed 10 Dec): re-cut the seabed; wading on at Highcliff's shores; the
wet sand and the foam line clearly visible, the lapping near the camera from the FluidNinja simulation; first-person
wading not washed out; stronger streaks on the falls.

- **The bed is re-cut** (`highcliff_plan.py`, `valley2_plan.py`: `SHORE_BED`, `shore_depth`). Still water's bed, a column
  of half a metre after another from the waterline: 12.5, 12.5, 25, 25, 37.5, 50, 62.5, 75 cm, then on down a quarter
  slab a column to 1.25 m and (the sea) its shelf. **No strip and drop any more.** The wading water is therefore
  **4 m wide** (it was 1 m), on Highcliff's sea coast and both maps' lakes; under the great falls the lakes are deep as
  they were. This replaces the contract's "a wading strip of two columns, then a drop to 1.25 m" for still water;
  rivers are as they were. `water2_plan.py --check` still counts "between" depths: on still water they are now meant.
- **The beach over the water** (Highcliff, `beach_rise`): its first metre lies at the sea's own level, a quarter slab
  more at 1.5 and at 2.5 m, and from 3 m a half slab a column (1 in 2) up to the land behind, 7.5 m from the water (it
  was a half slab a column from the waterline: the "tall stair blocks stepping into flat water"). **A first cut rose
  too slowly and left a step of a metre where the beach met the land: every beach was shut off** (48 % of the sea's
  edge reached on foot from the castle, none of the shallows). Checked now with a flood on foot from the castle over
  the plan's heights: 1186 of 1212 columns at the sea's edge, all 4776 wading columns of the sea. The cove at
  (-114, -195) is ringed by cliffs and was never joined to the land.
- **Highcliff Reach wades in its sea** (`FVLMap::WadeTop`, `UVLGrid::WadeFor`): only water whose surface is at or under
  10 cm (the sea lies at 0). **Its rivers and its lake stay shut**, the owner's 9 Dec decision ("disable river travel
  on that map"): they lie higher, so the wall stands at their waterline as before; and the sea within 12 m of where the
  river comes down into it is deep from bank to bank, so the inlet is no ford. Why not the lake: it is the plateau's,
  between the bases' sides, and wading it was never asked.
- **The wash runs over the sand**: where a beach's sand lies at the water's own level the water's surface goes on over
  it as a sheet of its own (`water2_plan.py`: `APRON`, 2 m; vertex colour blue 0, green how far inland). The sheet
  does not rise and fall: each wave's **front travels up it and draws back** (`WashRun` 2 m, `WashPeriod` 5.5 s),
  ragged along the shore. Behind the front a thin clear sheet with a little lace, at the front a narrow broken line
  of foam, beyond it nothing. (A first try lifted a uniform thin sheet over the sand: from the RTS view it was a
  solid white staircase.) The water proper still rises and falls near a still shore (`WashAmp` 5 cm, resting 1.5 cm
  low), is lace where it is a hand deep (`WashThin`), and **at its very edge, where it is a finger deep, a thin
  broken white line** (`EdgeFoam` 3.2 cm, `EdgeLine`: on every shore, at just over half strength on a river's).
- **Wet sand**: the film (the dry blocks up to a quarter of a metre over the water, within 2.6 m of it on a beach) is
  darker and glossier (`WetDark` 0.4, `WetRough` 0.3) and breathes with the wash: darkest as each wave has drawn
  back. Its specular is kept low: at 0.1 roughness the blocks' tops were mirrors at the first-person view's angle.
- **The lapping near the camera is the simulation's** (`UVLNinja::TickWater`, `ShoreLap` 8 points a frame within
  `ShoreLapDistance` 13 m, in the hero's views): points of the still water within 3 m of the shore are written to a
  FluidNinja water simulation as each wave comes in there (the material's own phase: `WashPeriod`, `WashLen`), moving
  shorewards, so the simulation's foam laps in and the hero's feet disturb the same water. From the overhead view and
  further off it is the material's wash alone; the simulation's patch fades at its edge as before.
- **First person**: within 4 m of the eye the foam thins out and the specular is lower (`NearFoam`, `NearSpec`); the
  hero's wake is a modest one (`NinjaSlope` 2.2, `NinjaMax` 0.34, `NinjaFoam` 0.85 over a floor of 0.32); the light on
  the bed and the river's streaks are fainter.
- **The falls' streaks**: three layers of the lace drawn long down the sheet at three speeds (`FallSize` 190,
  `FallRate` 0.85). The two broad ones (a repeat 5 m and 2.3 m across) are read at fixed fine mips: the lace is
  stretched thirty times longer than wide, so at the mip the screen asked for it was one even grey from any
  distance, the "curtain". Between the streaks a fall keeps a body of white (`FallBase` 0.4); a rapid's gentle slope
  does not (0.12), or the river above a weir is milk.
- **Lanternwick's lake** has the same bed and the same shore (seen from above: clear at the edge, turquoise, then
  deep); its rivers are as they were (they wade from bank to bank already).
- **Seen and left** (not this pass's): from a low camera looking along the water, a lake or a river mirrors the sky
  (pale at midday, orange at sunset): Single Layer Water's own reflection at a grazing angle, no foam in it
  (`r.BufferVisualizationTarget Roughness` shows the water even). From the RTS camera's angle it is not there.

## Boats in the new water (10 Dec 2026)

The owner: "we want the boats to be able to integrate and interact with this new water system": a bow wave and a wake
from FluidNinja near the camera with the cheap wake further out, ripples when they turn or stop, a disturbance when
docking, a sinking ship churning the water; hulls sitting right on the new surface; for both players in multiplayer;
inside the shared budget and the Graphics presets.

**Where the owner sees it: Highcliff Reach has a harbour a side** (`highcliff_plan.py`: `PORTS`, `port()`). No
second-generation map had one and the boat maps keep the older water. Why this route and not the new water on the boat
maps: it is the smaller change by far and it stays inside "second-generation maps only". Haven Sound is generation 0,
"left as it is" by the owner's own table; giving it the new water means a new surface mesh, the Water System's bodies,
the shore map and the runtime beach maker (`UVLShore`, which the second generation does not have) all at once, on the
map every sea test so far was made on. What a later sea map of the second generation needs is exactly what was built
here, so nothing is lost by it.

- **The harbours.** The north-west side's on the bay's north shore, the south-east's its mirror on the east shore: a
  stone quay 52 m by 16 m at 1 m over the sea, built out over the old waterline, Haven Sound's pieces on it (`SM_Dock`
  the T pier, `SM_Port_Warehouse` the harbour house, `SM_Port_Crane`), the side's troop ship (`TroopShip:<team>`), and
  `Tools/ue/dress_harbours.py`'s finger piers: **three slips each**. Before the quay the bay is dredged 3 m deep for
  64 m (`PORT_BASIN`): the tapered shore is 12 cm deep at the waterline and a hull draws 1.1 m.
- **The way down.** The shore there is a 10 m terrace that falls to the water in a few metres. Each quay has a ramp cut
  along its back, 7 m wide, 45 m long at 1 in 5, up to the terrace and the beach's road (`RAMP_*`). The road's old spur
  to the water ("beach2") fell off the terrace's edge (183 % at its end) and is gone. The plan's walk check reaches
  both quays from both castles, also by the "easy" walk (half-slab steps, clear of faces).
- **Gameplay this adds** (not asked for as such; the owner should say if it is wanted): each side starts with a troop
  ship and can buy the others at its harbour; the bay is a second way between the two sides' shores besides the south
  bridge; and the enemy commander, which buys and sails ships on any map where it has a harbour (`VLAIFleet.cpp`), now
  does so here (scout boats, galleons against what stands by the shore; no ferry: the map is one land).
- **What a hull does to the water** (`UVLNinja::TickWater`, the ships' loop; `FShipWater`). Points of the hull written
  to a water simulation each frame, with the way the water is pushed there:
  - under way: the stem's water thrown out to either side and ahead (the bow wave), the shoulders pushing it aside, the
    stern's closing in churned behind (the wake); going astern the same from the other end;
  - turning (`BoatTurnFrom`, 3 degrees a second): the bow and the stern each push the water on the side they swing to;
  - losing its way (`BoatStopSeconds`): the wave it carried runs on past the bow and out from the sides;
  - come to rest in a berth (`BoatDockSeconds`, as its gangplank goes out): the water between hull and land slops;
    the glide into a slip is "under way" and "turning" at low speed;
  - going down (`BoatSinkSeconds`, `BoatChurn`): the water over the hull's length churns and is thrown outward, for a
    hull sunk in battle and one dismissed alike (both are `!IsAfloat()`).
- **The Sea simulation** (`EVLNinjaSim::Sea`; `build_setups.py`, `Sea`): the waders' water container made 48 m (it is
  24), the same 512 texels, two pooled. A hull is 25 m: in the 24 m one its bow and stern were outside. `TickWater`
  starts a Sea for a boat's point and a Water for a wader's; a Sea follows the hulls it holds a little astern of them.
  The water's material draws it as `SimKind` 2: whole to two thirds of its half side and faded over the last third,
  foam from a lower floor and more of it (`SeaFoam` 3.2, `SeaFoamFloor` 0.05), a steeper tilt (`SeaSlope`). Measured
  under a ship at full sail: 8 to 11 % of its texels hold fluid.
- **Near and far.** A ship well inside a simulation (`UVLNinja::WaterHeldAt` over 0.6, back under 0.3) has its bow wave
  and wake from it, and its particle wake (`UVLWaterFX`: `NS_Wake`, `NS_WakeSlow`) stands down; what that laid lives
  out its seconds and the simulation's patch fades at its edge, so one gives way to the other over a few metres. The
  bow's spray bursts stay. Further than `BoatDistance` (170 m by the preset's share), over the budget, or with
  `vl.Ninja.Water 0`: the particle wakes alone, as before. `vl.Water.FX.SimWakes 1`: both at once.
- **The hull on the surface.** A ship lies at the fleet's sea level, which is the new surface's own (the swell is in
  the normals only; near a still shore the surface rises and falls 5 cm with the wash). Nothing was changed: looked at
  under way, in a slip and alongside the quay, no water inside a hull and none over a deck. The ships' own bob is as it
  was. A hull going down goes through the bed in shallow water (it always did; the old sheets hid it): in the
  dredged harbour, 3 m, that is seen through the clear water for its last second or two. Left.
- **Multiplayer.** Everything above is read from each game's own copy of a ship: where it was a frame ago (way, turn),
  `IsLanded`, `IsAfloat`. The joining game does the same from the host's replicated ships; nothing new replicates.
  **Not run with two players.**
- **Budget and presets.** A Sea is one simulation of FluidNinja's shared budget, as a Water is (`Show` refuses it when
  the budget is spent: the particle wake then stays). Water simulations at once: `MaxWaterSims` (2) by `vl.Ninja.Sims`
  (High 2, Medium 2, Low 1); the waders', boats' and shore's reach by `vl.Ninja.Distance` (1 / 0.85 / 0.7).
- **Seen** (the editor's game, Highcliff, overhead view, 1672 x 941, other agents' work running beside it): 48 to 52
  fps with a ship under way in a Sea simulation.

## 10 Dec 2026, third pass: the demo's water, walking the beach

The owner, after the second pass: "We should be able to traverse the beach just like in the FluidNinja demo with the
water. Also, I still don't see the water looking like it does in the demo. Are we using the same patch or the same, I
guess, mesh for the water? It looks good, don't get me wrong, but it still doesn't really look as nice and realistic."

**The answer to the question: no.** The demo draws its water with its own material on its own meshes; the game draws it
with `M_W2_Water` on the plan's mesh and only takes the simulation's foam from FluidNinja. This pass closes the gap by
bringing the demo's shading into `M_W2_Water`, with the product's own textures.

### How the demo draws its water (studied in the product, UE 5.9 test copy `C:\Dev\FNL59-Test`)

The beach the owner walked is `Water_Dense_Sea` (the playable demo's "Simulated coastline + tracks"); the creek is
`Water_Dense_Creek1`, the open sea `Water_Sparse_Sea_Quiet`. `Tools/ninja/fnl_dump.py` writes a level as text,
`fnl_matdump.py` a material instance's every parameter and a material function's graph, `t3d_graph.py` reads that
graph, `demo_session.py` keeps a demo level running with a free camera and a character that walks on command.

| | The demo | The game before this pass |
|---|---|---|
| Mesh | flat planes cut fine: a Niagara grid of them that follows the camera (`SurfaceAlignedMeshes`), or `SM_plane_400x400` placed by hand in the creek | the plan's own surface, a quad a half-metre cell (kept) |
| Material | `M_NinjaOutput_BaseMaterial_SURFACE` with `MF_NinjaOutput_BaseFunction_WATER`; the beach's instance is `MI_Water_DENSE_Coast_shiny_cyan_wavetile_v2`. **Single Layer Water too** | `M_W2_Water`, Single Layer Water |
| Colour | clear: absorption 0.0048 a cm of (1, 0.17, 0.23), scattering 0.0005. The sand shows, turning turquoise then green with depth | scattering four times that: blue milk over the bed |
| Waves | the slope of two height tiles, `T_sandheight1b` (combed ripples) and `T_CrumpleMega` (a net of creases), worked out in the shader; roughness 0.03 | a sum of six sines: even bands in every reflection |
| Light on the bed | `T_Caustics_Animated_02_VolumeTexture` (16 frames, drawn in a prism's colours) laid on the bed where the line of sight meets it, added to the colour behind the water; plus the simulation's own | two lace samples multiplied, at the surface's place |
| Foam | the simulation's density through a flow-mapped sea-foam texture (`T_foam2`) | a lace texture |
| The waterline | the simulation IS the water there ("dense"): it runs up the landscape, the mesh is masked where there is none, the sand's material reads its wetness | the wash: a sheet over the sand and a film, drawn |
| Moves | vertices displaced by the simulation's pressure and the tiles | the wash's rise and fall only |

### What was chosen, and why

**The demo's shading, ported into `M_W2_Water`; our mesh and our Water System body kept.** Not the demo's material on
a patch near the camera: its material wants the simulation to be the water (a mask, a height), and a second water
blended into ours at some distance is a seam the RTS camera would look straight at. Not a dense simulation as the
water: it finds its own level over a landscape, and ours lies at the plan's levels on blocks, by the path grid's rules,
over a whole map. One material, whose every term fades with distance, is the same water near and far.

What `M_W2_Water` does now (`Tools/ue59/water2_materials.py`; every number is a parameter):

- **Colour**: the demo's coefficients by the shore (`Absorption`, `Scattering`). Out on open water both rise
  (`DeepAbsorb`, `DeepScatter`) and from 18 to 40 m the sea goes over to a deep blue of its own (`AbsorptionFar`,
  `ScatteringFar`): turquoise by the land, blue beyond, as the demo's sea is from its beach. A river and a lake absorb
  and scatter more (`InlandAbsorb` 2, `InlandScatter` 1): 75 cm of the coast's water over pale cobbles is the pale
  cobbles. The body's colour follows the waves (`WaveTint`), so the sea is not one flat colour from the RTS camera.
- **Waves**: the product's two height tiles, their slope worked out ahead of time (`Tools/ue59/water2_waves.py` ->
  `T_W2_Swell`, `T_W2_Chop`: one sample a layer where the demo takes several). Two layers of the chop crossing and the
  swell under them; in a river the chop is carried by the current in two phases. Open water heaves with the swell
  (world position offset, a few cm: the height that goes with that slope).
- **The light on the bed**: the product's caustics volume texture, laid on the bed itself, in its colours. Near the eye
  at the demo's size; from 9 to 30 m a broader net takes over, so the RTS camera sees a net too. Fades with the sun's
  height, in deep water and in a film of water.
- **Foam**: the product's sea foam for every kind (the shore's band, the wash, the wake, a river's strings). A wave of
  the wash is a front with its foam trailing to seaward (`WashTail`, `WashBody`, `WashRagged`), not a thin even line.
- **The hero's water**: the simulation's foam from a low floor (`NinjaFoam` 2.5 over 0.06; it was 0.85 over 0.32 and
  showed next to nothing against clear water), also on the wash's sheet over the sand. The boats' sea shows what it did
  (`SeaFoam` and `SeaSlope` scaled back by the same factors).
- `vl.Water2.Set <Parameter> <value | r g b>` tries a value on the running game (until the map is left).

### The sheet and the bed must agree (found on the way)

The second pass cut the shores' beds again and baked the ground and the drawn surface, **but not the game's own water
sheet** (`SM_<Map>Water`, the actor tagged `Water`: what the path grid, the wading rule and the shore map ask). Every
column the cut had newly put under water was dry land to the game: off Highcliff's beach beside the harbour the first
three and a half metres of water had no wading pace, no wake, no splash, and read "0 cm from the shore"; beds deeper
than a unit wades were walked on as ground. This was most of "the water does not react when I walk in".
`Tools/ue59/water2_sheet.py` makes the sheet again from the map's record alone (the plan's own quads: byte for byte
what `valley2_plan.py` wrote) and bakes that one mesh; both maps' sheets are baked again. **Whenever a bed is cut,
bake the sheet too.**

### Walking the beach (`VLNinja.cpp`, `VLWading.cpp`, `VLKingFirstPerson.cpp`)

- **The water reacts from the wash on.** A unit on the sand the waves run over (within `ShoreStep` 2.2 m of the water,
  its feet about at the water's level; looked for within `ShoreStepDistance` 40 m of the camera) disturbs the water as
  a wader does, with a smaller point. The shore's lapping points are taken round the played hero's feet (they were
  taken round the camera, started both simulations some way along the shore and kept them: his own steps had none),
  and a simulation's middle is its waders', the lapping only rides along.
- **No sudden stop at the wading limit** (`AVLKing::GetShelfPace`, `vl.Wade.Shelf`): a unit a PLAYER plays slows as it
  wades out towards water too deep to wade: 0.7, 0.4, 0.1 of its pace over the last 1.8 m, so the hero comes to a
  stand in the deepening water (measured: 420 cm/s on the sand, 270, 146, 34, then the wall). Back towards the shore
  or along it: its pace at once. Worked out from where the unit is and the way it is pushed, the move's own
  acceleration, the same on the host and in the joining player's game (`UVLWadeMovement::GetMaxSpeed`); nothing
  replicates. **Troops are not slowed and their rules are as they were**: the wading depth, the wall and the strip are
  untouched (the strip is where the bed says, now that the sheet agrees with it).
- **No steps in first person**: the eye had no lag, so a bed that goes down a quarter slab every half metre jolted the
  view eight times a second at a walk. A step taken on foot is ridden over: the eye eases to its new height
  (`FirstPersonStepRate` 11 a second). The player's view only.
- Highcliff's rivers and lake stay shut at their waterline (the owner's 9 Dec decision); the hero meets the wall there
  as before.

### Boats

Nothing of theirs was changed but the two scales above. Seen under way on Highcliff after the change: bow wave and
wake in foam on the new surface, a Sea simulation following (6.5 % of its texels holding fluid).

### Cost

Radeon RX 9070, 1672 x 941, Highcliff at noon, `vl.Perf`, the same three views with the old material and the new:
GPU 4.3 / 4.9 / 4.3 ms before, 4.45 / 5.2 / 4.35 ms after (the sea from the RTS camera, the coast from it, eye level
on the beach). About a fifth of a millisecond. The material takes about as many samples as it did (the two lace
samples and four streak samples went; the waves, the foam and the caustics came). No simulation was added; the
budget, the substep cap and `vl.Ninja.ViewCull` are as they were.

### The pictures

`Saved/WaterCompare/`: `COMPARE_1` .. `COMPARE_8` (the demo, the game before, the game after, side by side: eye
level, first person, overhead, the RTS camera, the hero wading, the river, the falls, the coast), and every picture
by itself (`demo_*`, `highcliff_*_before|after`, `lanternwick_*_before|after`).

### Where it still differs from the demo

- **The waterline is drawn, not simulated.** The demo's water runs up the sand and drains back as a fluid; ours is the
  wash's sheet and fronts by the clock, with the simulation's foam over them. Near the hero it laps, but it does not
  pool or run round his feet.
- **The bed is blocks.** The demo's beach is a smooth dune; ours steps down a quarter slab a column, and clear water
  shows every step. The caustics and the waves break the lines up; they are still there. (Kept on purpose.)
- **No footprints or wet sand from the simulation**: the demo's sand has a simulation of its own for tracks and reads
  the water's wetness. Ours has the drawn wet film.
- **The sky**: at eye level most of what water shows is the sky it mirrors. The demo's is a deep blue with clouds;
  ours is pale at the horizon at midday, so the far water reads paler than the demo's.
- **Mesh**: the demo's planes are cut to a few cm near the camera and move with the simulation's pressure; ours is a
  half-metre grid that heaves a few cm with the swell. A wave does not rise round the hero's legs.
- The caustics are the texture's alone (the demo adds the simulation's divergence to them), and they do not know
  shadow: they show under a pier.
- The falls' sheet shows a jagged dark shape in its middle from some angles (it did before; the mesh's own).

## 10 Dec 2026, fourth pass: the head of a waterfall (nobody stands on the falling water)

The owner's picture: King David standing on top of the water at the head of Lanternwick Falls' great waterfall, the
sheet running under his feet. "If possible, I would love for this water to be interactable. I see you put an invisible
wall on top of it." And of the same picture: "the edge is also cut off, at the bottom right ... the water should expand
and react naturally."

**What it was.** No wall on the water. The pool above the fall is waded like any river (25 to 75 cm, bank to bank),
but **the water wall looked only 3 m up from a water's surface for ground to guard**, so a fall of 13.75 m had no wall
at its lip at all. Past the lip stand the tops of the rock that faces the fall (the map refresh's facing: columns up
to 45 cm proud of the face, level with the upper bed and, at the sides, with the bank), in cells the game counts as
the lake 14 m below. The hero waded to the lip and stepped out onto them, or from the bank onto the ones at the
sides, and stood there with the drawn sheet falling under and round his feet; in mid-channel he walked off the drop.
(Measured: dropped on the first cells past the lip he came to rest at the upper bed's height in 60 of 96 places.)

**What was chosen: the pool stays waded to its lip, and the lip is the limit.** Not a shallower bed (it is wading
water already), not swimming (the game has none). `UVLGrid::MarkFalls` (second-generation maps, `vl.FallWall`):

- **The foot of a tall fall**: water with water 2 m or more higher right beside it (the lip), and the lower water
  within 4.5 m of that through the water (as far as the drawn sheet comes down, `RUN_MAX`). Lanternwick Falls: 324
  cells (the great waterfall). Highcliff Reach: 569 (the 34 m fall, and the 2.1 m drop of the river into the sea).
  Lanternwick Vale: none (its steps are half a metre and are waded).
- **No floor there** up to the lip's height (`SampleFloors`): the path grid gives nobody a place on the rock under the
  sheet. A bridge's deck over such water is a floor as ever (`Name:Bridge`).
- **The water wall stands round it** (`BuildWaterWall`): a post in every such cell beside the upper pool's bed or the
  bank, however high over the lower water; and no look for "something solid in the cell" there (that rule is for
  crates on a quay; here the solid thing is the rock nobody is to step onto). 53 cells on Falls, 2 on Highcliff.
- So a unit **wades to the lip and stops in the water** (the hero by hand: at 73 cm of water in mid-channel, 48 cm
  by the bank, half a pace from the edge; a played hero slows as he comes to it, `vl.Wade.Shelf`), and on the bank
  beside the sheet stops at the bank's edge. Nobody stands on the sheet and nobody walks off the fall.
- `vl.Wade.Audit` logs the falls found and every kind of thing the grid lets a unit stand on over a wet cell. On the
  three maps: bridges, the harbour's piers, and a few boulders and fallen trunks in the streams (meant). No ground
  and no rock facing.

**A unit standing in a current disturbs the water** (`UVLNinja::TickWater`): until now only a wader on the move wrote
to the FluidNinja simulation, so the hero stopped at the lip stood in dead water. Near the camera (30 m), in water
over the ankle where the shore map knows a current, a standing unit writes a wader's points pushed the way the river
runs, a little smaller: the water parts round its legs and closes behind. Still water (a lake, the sea) stays still.
Cosmetic, each game's own, inside the two water simulations of the budget; nothing replicates.

**The sheet's sides** (`water2_plan.py`, `surface()`, "the shoulders"). Where a falling sheet stands over its pool
beside a bank no more than 1.2 m under it, its edge was level with an upright quad under it (the skirt): a flat pale
face with straight edges at every fall of the rivers (59 on Falls, 149 on Highcliff, 127 small ones on the Vale; the
tall curtains beside the great falls went earlier the same day, 92c90cb2). Now the sheet's edge comes down to the
bank's top within its own last cell: white water rounding down onto the bank. What is left of a skirt is a 7 cm strip
inside the bank and one small triangle at each end of a lip. A sheet more than 1.2 m over its bank keeps its skirt
(Highcliff's 34 m fall where the alcove opens, and the river's 2.1 m drop into the sea: seen and left). The three
surfaces are baked again (`Tools/ue59/water2_bake_surface.py`: the mesh alone, headless, no level touched). No bed was
cut, so the game's sheets are as they were.

**Kept as it was.** Highcliff's rivers and lake stay shut at their waterline (the owner's 9 Dec decision): its units
stop at the bank there, which is the other allowed answer. The wading depth (85 cm) and every bed.

**Checked** (a side build, the editor's game): Falls' grid 1,559,801 nodes (1,559,740 before; the main region 1,512,458),
`vl.Bridges` 4 of 4, a route start to start found; Highcliff 1,029,402 nodes (one fewer), the wall's 6,130 cells as
before, 4 of 4; the Vale 1,598,006 nodes, its main region the same 1,572,968, 2 of 2. Pictures:
`Saved/Water3/shots/` (`w3_before_spot_*`, `w3_after_spot_*`: the same five views of the pictured spot;
`w3_after_armw_fall`: a river fall's sides; `w3_stand_current`, `w3_wake_2`). Not run with two players (the wall and
the grid are built on each machine from the level, as the water wall always was). Not packaged.

### Later the same day: the surface meets its banks (no cut edge)

The owner's build already had the tall curtains gone; what was still seen at the great fall's head was the sheet's own
upright side beside the pillar and the surface's rim along the paved bank. `water2_plan.py`, `surface()`:

- **The tuck** (`TUCK` 0.3 m): beside ground that stands over it, the surface goes on 30 cm into that ground at its own
  height, on every bank, quay, cliff and pillar of the three maps (6,648 quads on Falls, 5,366 on Highcliff, 3,291 on
  the Vale). Its edge lies inside the bank and the rock that faces it and is never seen.
- **A sheet's flank**: a falling sheet near a bank that lies under it (no more than `FLANK_MAX` 2.5 m) comes down to
  that bank as it nears it, over a width that grows with the height (0.5 to 2 m): every river fall, and the river's
  2.1 m drop into Highcliff's sea. The shoulders finish it at the very edge.
- **Beside rock that stands over it** (the pillars at Lanternwick's fall head) the sheet's last cell hangs a little
  lower, raggedly cell by cell, and is tucked into the rock: an edge that clings, not a cut plane.
- **A great fall's free edge** (Highcliff's 34 m fall, whose alcove opens upwards so the ground beside the sheet is far
  under it): no skirt any more (it was a cut plane 1.2 m tall down each side), the edge cells ragged, and a few strands
  a cell further out. A skirt is kept only where it reaches its pool or bank within 1.2 m and its top is not steep:
  the small triangles at a lip's ends (68 cm at most on Falls, 1 m at Highcliff's river mouth).
- Baked again on the three maps (the mesh alone). Nothing of the game changed: no bed, no sheet, no code.
- **Seen and left**: at Lanternwick's fall head the first metre of the sheet still reads as a steep clear face from
  behind (it is the fall itself, over the stone lip); Highcliff's river mouth still shows the bank's own block steps
  through the thin water of the flank. Pictures: `Saved/Water3/shots/w3_tuck_*` (before: `w3_after_*`, `w3_hc_after_*`).

## The wading contract (the beds)

`depth = the Water sheet's surface - the ground under it`. **80 cm or less is wading water; deeper is not.**

- Beds are on quarter slabs (12.5 cm). A river's wading water is 25 to 75 cm deep and what is not is 1.25 m or deeper, nothing between; still water's bed tapers (below).
- **A river**: 25 cm at the water's edge, 75 cm in the middle, from bank to bank (the bank's lip stands 25 cm over the
  water: a 50 cm step into it, banks laid back in slab steps). Deep only in the **plunge pool** under each fall.
- **A lake or sea shore** (since the second pass of 10 Dec 2026): the bed goes down from the waterline a column of
  half a metre after another, 12.5, 12.5, 25, 25, 37.5, 50, 62.5, 75 cm, then on by quarter slabs to 1.25 m and
  deeper: **wading water 4 m wide** and no drop. The wall `wading` puts at the far edge of the wading water stands
  where the bed passes 80 cm. Under a great fall (within 14 m of its plunge) a lake is deep at once.
- **A beach** (Highcliff's coast) comes down to the waterline (`beach_rise`): within 7.5 m of the water, ground no
  higher than 2.6 m lies at the sea's own level for its first metre, a quarter slab higher at 1.5 and at 2.5 m, and
  from 3 m a half slab a column (1 in 2) up to the land; cliffs are left. Past the wading water the seabed is a shelf
  (22 cm a metre from 1.25 m) before it is deep, so the shallows read turquoise and darken outwards.
- `Tools/ue59/water2_plan.py <map> --check` measures a map's record against this.
  Lanternwick Falls: 44,627 wading cells, 17,640 deep, none between; the lake's strip edge 1.00 m out.
  Highcliff Reach: 23,263 wading, 113,964 deep, none between; the sea's and the lake's strip edges 1.00 m out.
- Checked in the game with the `wading` agent's rules (its commit on a local test branch): a platoon of twelve crossed
  Lanternwick Falls' west arm and Highcliff's lower river from bank to bank; sent into Highcliff's sea from its west
  beach it stopped in the strip at the waterline.

## Building it

```sh
# the bed (the plan), then only the ground meshes that changed (compare Saved/<Map>/*.bin's hashes; ONLY=[...])
Tools/.venv/Scripts/python.exe Tools/ue59/valley2_plan.py
python Tools/ue_py.py -c "VALLEY='Valley2'; STEPS=['terrain']; ONLY=[...]; exec(open(r'<abs>/Tools/ue59/build_valley.py').read())" 2400
# (Valley V2's redesign slice has its own ground meshes: v2slice_plan.py, then Tools/ue59/water2_slice_ground.py)
Tools/.venv/Scripts/python.exe Tools/ue59/water2_sheet.py valley2           # the game's own water sheet from the record (after ANY cut of a bed) ...
python Tools/ue_py.py -c "MAP='valley2'; exec(open(r'<abs>/Tools/ue59/water2_sheet.py', encoding='utf-8').read())" 900     # ... and its bake (no game open on the map: the file is in use)
Tools/.venv/Scripts/python.exe Tools/ue59/water2_plan.py valley2            # the falls' places; --check: the contract
Tools/.venv/Scripts/python.exe Tools/ue59/water2_waves.py                   # T_W2_Swell, T_W2_Chop .png from the product's wave tiles (only if those change)
python Tools/ue_py.py Tools/ue59/water2_materials.py                         # M_W2_Water, MI_W2_Water (imports the two wave maps)
python Tools/ue_py.py -c "MAP='valley2'; exec(open(r'<abs>/Tools/ue59/water2_bodies.py', encoding='utf-8').read())" 900
python Tools/ue_py.py Tools/ue/build_water2_fx.py                            # FXT_Water2, NS_W2_FluidRipples (never over an existing one)
Tools/.venv/Scripts/python.exe -I Tools/fx/build_fx_library.py water2        # the particle systems (the editor with -EnablePlugins=NiagaraToolsets)
python Tools/water2_probe.py valley2 [--wade] [--stat]                        # pictures from the game, the wading check
```

`MODE='clear'` of `water2_bodies.py` takes the bodies out and draws the block sheet again.

## Open (9 Dec)

- **The nearby simulation is off by default** (`vl.Water2.Fluids 0`; 1 or 2 turns it on). It runs and is right inside:
  `vl.Water2Info` reads its normals' target back (128 x 128 unit normals facing up, nearly all tilted while troops
  wade). But at eye level its patch still shows as a hard-edged blue square on the river. Two causes were taken out
  and it is still there: the water's material now takes the normals in a round patch that fades over its outer two
  thirds, bounded in slope; and `UVLWaterGen2` asks the component not to render (`SetRenderingEnabled(false)`), since
  the template's own water plane (`DebugWaterMaterial` on a mesh renderer) is what a square that size would be. Next
  to try: take the mesh renderer out of `NS_W2_FluidRipples` itself (the builder's `SetRendererData` did not).
- **Done since the first report** (9 Dec, later): the thin white lines down Highcliff's river were creases, not foam:
  the material ran two ripple trains along the map's direction of flow, whose phase jumped wherever that 8-bit
  direction stepped. The ripples are now the same swell, quicker and steeper with the current, and the streaks are
  carried by the flow in two blended phases. The two dry pits beside Highcliff's beaches are sea (a flood from the
  sea in the plan's coast block). `vl.Bridges` on Highcliff: 4 of 4 a way over.
- The far water (`SM_<Map>WaterFar`) has the block sheet's small steps still (beyond the map: scenery).

## The budget (big battles)

- **The surface**: one Single Layer Water draw a body; the foam is the same pixel shader (three lace samples and the
  shore map on a top face), no second pass.
- **Troops' ripples**: one-shots from Niagara's pool, a single flat ring (near: plus four drops and one puff). Counted a
  second per step: near 30, mid 36, far 24, stepping in 8 (`vl.Water2.Rate` scales them), so a column of 200 crossing a
  river draws what a patrol of 30 does. Nothing beyond `vl.Water2.Far` (340 m); the far ring is drawn larger the
  further off (it stays a mark of a few pixels). `FXT_Water2` culls again at 550 m, 160 instances, 64 of one system.
- **Falls**: a looping system a marked fall, on within `vl.Water2.FallDist` (260 m; a great fall's mist twice that).
- **Simulations**: `vl.Water2.Fluids` at most (2; the material has two places), 128 x 128 cells each, only within
  `vl.Water2.Sim` (32 m) of the camera, let go 2.5 s after the last wader leaves the patch. In the RTS view there is
  none: the particles are the fallback. `vl.Water2.Fluids 0`: never.
- `vl.Water2 0` switches all of it off (the surface stays); `vl.Water2Info` logs what was drawn.
- **Measured** (`Tools/water2_probe.py valley2 --wade --stat`, the RTS view 110 m over Lanternwick Falls' west arm, 1672 x
  941, twelve swordsmen crossing, nothing else running on the machine): with `vl.Water2 1` **60 fps: game 2.94 ms, draw
  5.43 ms, GPU 5.45 ms**; with `vl.Water2 0` game 2.84, draw 5.70, GPU 4.96. So the troops' ripples, the falls' spray
  and the rest cost about half a millisecond of GPU and a tenth of game thread there. By count the caps (near 30, mid 36,
  far 24 a second, lives about a second) allow some 90 live one-shots and 250 particles however large the army.
