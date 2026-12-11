# Sovereign Realms — Unreal Engine integration plan

> Historical record: Mac support was retired on 11 Dec 2026. Mac build/testing requirements and
> references to removed Mac tools below are superseded by `AGENTS.md` and the README. Shared Windows findings remain applicable.

Date: December 2, 2026
Status: proposed implementation brief (the owner's, written with another assistant); not yet an applied project change.

## 1. Objective

Upgrade Sovereign Realms toward Unreal Engine 5.9 and take advantage of native Unreal systems rather than unnecessarily
recreating engine functionality. Preserve the existing RTS gameplay, art direction, and working systems. Audit the actual
project before choosing replacements.

## 2. Engine migration

Epic's published UE 5.9 notes currently describe a Preview release. Target 5.9, but first confirm the installed build,
platform support, plugin maturity, and compatibility with the project. Do not assume preview features are production-ready.

- Create a migration branch and back up project assets, configuration, and maps. Keep the current engine version and a
  working baseline available.
- Record current editor and packaged-build performance on Mac and Windows, including a representative battle and terrain scene.
- Open a copy in 5.9, resolve C++ and Blueprint changes, verify plugins, shaders, assets, maps, navigation, and gameplay.
- Test packaged client builds and a dedicated server if multiplayer is in scope. Promote the migration only after
  regressions are resolved; retain a rollback path.
- Evaluate 5.9's native Unreal MCP, Python/editor scripting, and screenshot tooling so coding agents can inspect and
  author engine assets rather than only changing source code. Verify the exact installed tool capabilities before relying on them.

## 3. Terrain and visual direction

The supplied reference establishes an aesthetic, not measurable world dimensions: block-shaped terrain with convincing
geographical scale, layered elevations, hills, mountains, valleys, forests, and atmospheric depth. The desired result is a
believable landscape expressed in a block-based visual language, not a flat block grid with isolated decorative hills.

### Terrain generation approach

- Inspect existing unit and building dimensions, camera framing, placement grid, map boundaries, movement capabilities,
  and terrain implementation. Derive scale from these relationships; do not invent fixed heights, block sizes, or map dimensions.
- Design the macro geography first using an authored heightfield or multi-scale procedural elevation data: mountain
  ranges, ridgelines, valleys, foothills, plains, water basins, and strategic routes. Maintain deliberate control over the
  playable map rather than generating an infinite world.
- Translate the elevation field into real stepped/block-shaped mesh geometry. Preserve the broad landforms, with coherent
  terraces and exposed rock faces. Use chunked, optimized meshes rather than an actor per block; remove hidden faces where
  appropriate. Evaluate Geometry Script/Dynamic Mesh for editor-time generation and bake stable geometry to static meshes where suitable.
- Keep terrain physically meaningful. Collision should faithfully represent the visible walkable surfaces and obstacles.
  Generate navigation from collision; do not place a disconnected smooth movement surface over or under block geometry.
  Recast's navigation representation may be simplified, but unit grounding, traversable steps, slopes, cliffs, and routes
  must agree with the actual terrain. Test foot contact, pathfinding and formation movement.
- Use PCG to distribute cohesive block-style trees, rocks and foliage with rules for elevation, slope, water proximity,
  paths, construction areas and resource sites. Preserve deliberate strategic clearings and avoid uniformly scattered vegetation.
- Integrate water, lighting, materials, shadows and atmosphere to produce depth while maintaining readable RTS gameplay.
  Keep terrain elevations relevant to movement, building placement and strategic routes; evaluate combat elevation rules
  separately rather than inventing them.

### Map design constraints

- Preserve purposeful, balanced starting areas, accessible and contested resources, and meaningful routes/choke points.
- Integrate mines physically into hillsides, earth mounds or mountains rather than leaving them freestanding on flat ground.
- Keep the existing building-placement rules and map-specific constraints unless a change is explicitly approved.
- Compare gameplay-camera screenshots and close-up views with the reference. Iterate on macro landforms and relative
  proportions before adding decorative detail. Check that hills, valleys and mountains read clearly even without vegetation.

## 4. Native Unreal systems to evaluate and integrate

Priorities are proposed, not blanket requirements to replace functioning code. Confirm availability, target-platform
support and performance on the actual project.

| System | Intended role | Priority |
|---|---|---|
| Geometry Script / Dynamic Mesh | Author and generate physical block terrain; bake optimized meshes where appropriate | High |
| Landscape / Landmass | Heightfield authoring and macro terrain shaping; not the sole final renderer if it smooths away block geometry | Supporting |
| PCG Framework | Terrain-aware forests, rocks, foliage, and environmental detail | High |
| Foliage / ISM / HISM | Efficient repeated environmental geometry where appropriate | High |
| Water System | Rivers, lakes, oceans, waves and shore integration; evaluate compatibility with custom terrain | High |
| World Partition / Data Layers | Streaming and organization if the map scale warrants it | Conditional |
| Niagara | Default candidate for particle effects: marching dust, arrow trails, impacts, fire, smoke, healing, ship wakes | High |
| Niagara Fluids | Selective advanced smoke/fire/fluid effects when performance permits | Conditional |
| Nanite | Virtualized geometry for compatible terrain meshes, cliffs, buildings and vegetation; preserve block silhouette and benchmark platform support | High evaluation |
| Lumen | Dynamic indirect lighting and reflections where target hardware supports the required performance | High evaluation |
| Virtual Shadow Maps | Detailed shadows; benchmark alongside vegetation and moving armies | Supporting |
| Sky Atmosphere / Volumetric Clouds / Exponential Height Fog | Atmospheric depth, skies and restrained clouds | Supporting |
| Recast NavMesh | Navigation from physical terrain collision; validate steps, slopes, cliffs and formations | High |
| Mass Entity / Mass Gameplay | Data-oriented simulation for large numbers of units and NPCs | High evaluation |
| Mass Characters (5.9) | Character interpolation, visualization and selective pawn replication | High evaluation |
| Iris | Evaluate network replication efficiency and compatibility with Mass and the existing networking model | High evaluation |
| StateTree / Behavior Trees | Structured AI; choose per use case rather than running duplicate decision systems | Supporting |
| Environment Query System (EQS) | Tactical location queries when appropriate; avoid expensive per-unit queries every frame | Supporting |
| Gameplay Ability System | Evaluate for hero abilities, damage, healing, buffs and cooldowns; keep existing combat logic if suitable | Conditional |
| Animation Blueprints / Control Rig | Character locomotion, combat animation and rigging | Supporting |
| Animation Sharing | Evaluate reducing animation overhead for similar units | Supporting |
| MetaSounds / Quartz | Dynamic sound and precisely timed music transitions | Supporting |
| Unreal Insights | CPU/GPU, memory and network profiling for migration and scale testing | High |

## 5. NPCs, large armies and multiplayer servers

Investigate UE 5.9's Mass Characters plugin alongside Mass Entity and Mass Gameplay. Epic's preview notes describe
character interpolation, visualization, selective pawn replication and a setup game feature action. These are promising
for an RTS but do not automatically provide a complete multiplayer architecture or guarantee lower server costs.

- Audit current soldier, worker, hero and enemy representations, AI updates, movement, animation, collision, replication and combat systems.
- Prototype Mass using a representative group of units before replacing the existing architecture. Preserve selection,
  commands, formations, orders, combat, death and resource interactions.
- Evaluate data-oriented simulation, batched processing and update frequency based on relevance. Keep simulation
  correctness independent of visual LOD. Consider retaining conventional actors for heroes or other complex interactions if justified.
- Investigate Mass Characters interpolation and selective pawn replication; verify how its actual API and replication path
  interact with Iris or other project networking systems. Do not assume automatic compatibility.
- Keep authoritative movement, damage, resources and command validation on the server. Clients handle presentation and
  interpolation. Relevance must account for strategic information and fog-of-war rules, not merely camera distance.
- Profile server tick time, CPU, memory, bandwidth per client, unit simulation throughput, client frame times and visual
  smoothness. Test representative large battles, multiple clients, latency and packet loss. Set acceptance targets from the
  existing baseline and gameplay needs, not arbitrary unit counts.

## 6. VFX and rendering practices

Use Niagara as the first candidate for particle effects. Keep damage, projectile hits and healing authoritative in gameplay
code; trigger cosmetic effects from confirmed gameplay events. Evaluate GPU emitters, pooling, scalability settings,
culling and Niagara Data Channels for frequently repeated effects. Avoid one expensive simulation per unit when a shared
system is suitable. Use advanced fluid effects sparingly.

Nanite is a rendering system, not terrain generation. Test it on baked block terrain and static environmental assets;
check silhouette preservation and compare it against conventional LODs and instancing. Do not assume every mesh, animated
unit or target platform benefits. Maintain appropriate rendering fallbacks for Mac and Windows. Evaluate Lumen, shadows,
foliage overdraw, and water together under real RTS camera conditions.

## 7. Implementation sequence and validation

1. Audit and baseline: inventory engine version, enabled plugins, native/custom equivalents, dependencies, gameplay
   features, platform targets and bottlenecks. Identify what already works and should remain.
2. 5.9 migration branch: validate compatibility and preview risks before committing production assets to the new engine.
3. Terrain vertical slice: generate a representative area with mountains, valleys, terraces, physical collision,
   navigation, foliage and water. Compare to the reference at gameplay scale.
4. VFX and rendering slice: integrate Niagara for representative combat/environment effects and benchmark Nanite, lighting and shadow options.
5. Mass/networking slice: prototype existing unit behavior in Mass Characters/Mass Gameplay and measure against the
   current implementation, including server tests where applicable.
6. Incremental rollout: adopt proven systems, document tradeoffs and keep regressions covered. Do not perform a wholesale
   rewrite simply to use a native feature.

For every integration, record the existing implementation, proposed native alternative, why it improves the project,
compatibility risks, before/after measurements, tests, and rollback steps. Use real editor captures and gameplay tests;
successful compilation alone is not acceptance.

## 8. Scope and sources

Distant Horizons is intentionally excluded. References (verified December 2, 2026 by the plan's author): Unreal Engine 5.9
Preview release notes; Mass Gameplay overview; Multiplayer programming quick start. Note (2026-12-02, Windows): the
installed engine is UE 5.9.0, a promoted release build (changelist 60738873, `++UE5+Release-5.9`).
