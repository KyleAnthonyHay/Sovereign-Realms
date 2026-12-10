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

**Highcliff Reach does not wade** (the owner, 9 Dec: "disable river travel on that map, so re-add the walls"):
`FVLMap::bWade` is false for it (`VLMaps::Wades`), so its grid has no floor under water, the water wall stands at the
waterline on every shore and the rivers are crossed by the four bridges. The beach strip went with the rivers: one
water sheet carries the sea and the rivers alike and the lower river meets the sea at its level, so the grid cannot
keep one and shut the other cleanly. Its water still looks as below (no unit stands in it, so no ripples).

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
Tools/.venv/Scripts/python.exe Tools/ue59/water2_plan.py valley2            # the falls' places; --check: the contract
python Tools/ue_py.py Tools/ue59/water2_materials.py                         # M_W2_Water, MI_W2_Water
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
