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

## The wading contract (the beds)

`depth = the Water sheet's surface - the ground under it`. **80 cm or less is wading water; deeper is not.**

- Beds are on quarter slabs (12.5 cm). Wading water is 25 to 75 cm deep; what is not is 1.25 m or deeper; nothing between.
- **A river**: 25 cm at the water's edge, 75 cm in the middle, from bank to bank (the bank's lip stands 25 cm over the
  water: a 50 cm step into it, banks laid back in slab steps). Deep only in the **plunge pool** under each fall.
- **A lake or sea shore**: a wading strip of two 50 cm columns (25 cm, then 50 cm deep), **1.0 m wide**, then a drop to
  1.25 m at once and on down to the deep. The drop is more than a unit's step, so the ground agrees with the wall
  `wading` puts there.
- **A beach** (Highcliff's coast) comes down to the waterline: within 5 m of the water, ground no higher than 2.6 m is at
  most 25 cm over the sea at the waterline and a quarter slab more a column inland (1 in 2, in slab steps); cliffs are
  left. Off the strip the seabed is a shelf (22 cm a metre from 1.25 m) before it is deep, so the shallows read
  turquoise and darken outwards.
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

- **The simulation's picture is not confirmed.** `NS_W2_FluidRipples` runs (made near the camera, two at most, let go
  when the waders leave; `vl.Water2Info` counts them) and its normals' target is handed to the water's material. The
  first try drew the patch as a dark square (the target held something other than a calm surface's normals), so the
  material now takes only unit normals that face up and bounds their slope (`SimSlope`, `SimMax`); no close picture
  since shows the square, and none shows its waves beyond doubt either. To look at: a first-person walk through a
  river; `vl.Water2.Fluids 0` is the particles alone.
- **Two dry pits beside Highcliff's west and south beaches** (round -188, -118 and -119, -187 m; about 150 m2 each,
  up to 8 m under the sea's level, joined to the sea): the plan's third pass left them dry. They should be sea: in
  `highcliff_plan.py`'s coast block take every dry column under the sea's level that is joined to the sea (a flood
  from it), not only those within 3 m, then bake and build again.
- **The frame was measured on a busy machine** (other agents' games on the same GPU): see the budget.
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
- **Measured** (`Tools/water2_probe.py valley2 --wade --stat`, the RTS view 110 m over the west arm's ford, 1672 x 941):
  with the new surface and its ten falls running and nobody in the water **60 fps: game 3.0 to 3.5 ms, draw 6.8 to
  7.3 ms, GPU 4.9 ms** (the one reading taken while nothing else ran on the machine). Every later reading, with the
  effects on or off alike, was taken while other agents' games shared the GPU (5 to 15 fps, GPU 50 to 190 ms in the same
  view with `vl.Water2 0` too), so the troops' effects could not be told apart from the noise. By count: twelve
  swordsmen crossing drew 13 near splashes, 51 ripples and 20 step-in splashes in about 12 s, each a one-shot of one
  to nine particles; at the caps (near 30, mid 36, far 24 a second, lives about a second) that is at most some 90 live
  one-shots and 250 particles however large the army. To be measured again alone.
