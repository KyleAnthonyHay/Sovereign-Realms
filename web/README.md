# Sovereign Realms on the web

The game remade for the browser: TypeScript and three.js (WebGL 2), no engine. First pass: one map, **Baal-Perazim**,
alone against the commander or with friends.

## Run it

    npm install
    npm run dev          # http://localhost:5199, for working on it
    npm run build && npm run serve   # http://localhost:8787, the built game with its rooms

`npm run dev` needs `npm run serve` beside it for multiplayer only. `npm test` runs the checks.

## Multiplayer

One player opens a room and shares its four-letter code or link. Up to six players sit on two sides; players of one
side share a realm, and a side with nobody on it is led by the commander. On a home network friends open the address
`npm run serve` prints. To play over the internet the same server has to run on a public machine (`PORT` sets the port;
put it behind https and the page uses `wss` by itself). `VITE_SERVER=wss://...` at build time points the page at a server
elsewhere.

Only orders travel. The server (`server/server.ts`) gathers them ten times a second and gives every browser the same
turn; each browser works the battle out alone (`src/net`, `src/sim`). So **nothing in `src/sim`, `src/net/orders.ts`,
`src/core/nav.ts` or `src/core/map.ts` may use** `Math.sin/cos/atan2/hypot/pow`, `**`, `Math.random`, clocks, or the
camera and picture: engines round those differently and the battles would part. Use `src/core/det.ts` and `world.random()`.
`tests/lockstep.test.ts` holds this up. A browser that drops out rejoins by itself and replays the battle.

## Where things are

| | |
|---|---|
| `src/sim` | the battle: 20 steps a second, commander in `ai.ts` |
| `src/net` | orders, rooms |
| `src/render` | ground, cliffs, water, props, troops, effects, shadows |
| `src/game.ts` | mouse, keys, what is chosen; every action goes out as an order |
| `src/ui`, `src/main.ts` | panels, menus, the loop |
| `tools` | the bake: turns the Unreal project's Blender exports and map data into `public/` |

The baked files are kept in the repo, so the game runs without the bake. To bake again, `tools/lib.mjs` names the source
checkout (read only); then `npm run bake`.

## What was ported from the PC game

Rules, numbers and behaviour come from `Source/SovereignRealms`; where a web file follows an original one it says so.

- **Ships**: troop ship, galleon and scout boat; boarding, sailing, landing, unloading, storming, broadsides, harbour repairs.
- **The Lion of Judah and horses**: the prayer at the altar (seven minutes), riding, flight, the pounce, the stable.
- **Heroes in hand**: third and first person, the bows held and let go, the Spy's spyglass and tree climbing, the king's
  sword drawn from its scabbard.
- **Command**: formations, control groups, stances, patrol, guard, roam, aimed shots, aimed catapult towers, troops who
  make way for heroes and Builders.
- **Day and night**: a 20 minute day with the original's hours, torches, belt lanterns, lamplight, villagers who flee to
  their doors. "Day and night" in Settings holds it at noon.
- **Saved battles**: a battle is kept as its list of orders in the browser and replayed on Continue; saved by itself every
  minute and on leaving. Raise `RULES_AGE` in `src/core/saves.ts` whenever a rule in `src/sim` changes.
- **DEV tools**: F10, when playing alone only.

## Differences from the PC game

- Left out: the walkable temple (the prayer is ordered at the castle), the commander ferrying troops by ship, wreck
  pieces, Builders clearing boulders, wandering fireflies, F7 (playing the other side), Alt tooltips (details show on
  hover), songs, touch controls.
- Only the king and Jonathan have hands in first person.
- F3 shows frame rate and triangle counts.
