# Sovereign Realms on the web

The game remade for the browser: TypeScript and three.js (WebGL 2), no engine. It is the whole PC game on one map, **Baal-Perazim**,
alone against the commander or with friends; the other maps follow.

## Run it

    npm install
    npm run dev          # http://localhost:5199, for working on it
    npm run build && npm run serve   # http://localhost:8787, the built game with its rooms

`npm run dev` needs `npm run serve` beside it for multiplayer only. `npm test` runs the checks.

## Multiplayer

One player hosts a match and shares its six-letter code or link. Up to six players sit on two sides, drawn by lot or set
by the host; players of one side share a realm, and a side with nobody on it is led by the commander. Only the host
pauses; the match ends when the host leaves. Both sides need the same build: the lobby says so if a page is older.
There are two ways to serve it, and the page finds out by itself which it is on:

- **`npm run serve`**: this server gives out the page and keeps the rooms. On a home network friends open the address it prints
  (the firewall must let node through). `PORT` sets the port. `VITE_SERVER=wss://...` at build time points the page at a server
  elsewhere. Deploy page and server together.
- **On a website, the host's computer is the server**: the host's own page keeps the room, and orders go straight between the
  browsers (WebRTC). The site only needs one small address, `/api/sovereign-realms` (`site/route.ts`), where the host's game leaves
  a note, sealed with the code, for ten minutes at a time, and a friend's game its answer (`src/net/meet.ts`, `mailbox.ts`).
  `node tools/to-site.mjs <the Next.js app's folder>` puts the built game and that address into the site's files.
  `ROOMS=0 npm run serve` is the same at home, to try it. There is no relay: between some strict routers no line comes about,
  and the game says so. The PC game goes through Epic's relay then.

**Without the server**: Multiplayer > Host on this network. The host's own page keeps the room (`src/net/rooms.ts`, the same code
as the server's) and friends join by an invite (`src/net/direct.ts`, `invite.ts`). The match ends when the host leaves.

Only orders travel. The server (`server/server.ts`) gathers them ten times a second and gives every browser the same
turn; each browser works the battle out alone (`src/net`, `src/sim`). So **nothing in `src/sim`, `src/net/orders.ts`,
`src/core/nav.ts`, `map.ts` or `ships.ts` may use** `Math.sin/cos/atan2/hypot/pow`, `**`, `Math.random`, clocks, or the
camera and picture: engines round those differently and the battles would part. Use `src/core/det.ts` and `world.rnd()`.
`tests/lockstep.test.ts` holds this up. A browser that drops out comes back by itself or with the code: it replays the
orders it missed, or after two minutes away takes the battle's state from another player (`MISSED` on the server, in turns).

## Where things are

| | |
|---|---|
| `src/sim` | the battle, 20 steps a second: troops, buildings, ships, siege, the Temple |
| `src/sim/ai` | the enemy commander: what his side has seen, six postures, squads, raids, siege, fleet, ferrying |
| `src/net` | orders, rooms, snapshots |
| `src/render` | ground, water and its simulation (`fluid.ts`), props, troops, effects, shadows |
| `src/input` | camera, the hero in hand, gamepad |
| `src/game.ts` | mouse, keys, what is chosen; every action goes out as an order |
| `src/ui`, `src/main.ts` | panels, menus, the loop |
| `tools` | the bake: turns the Unreal project's Blender exports and map data into `public/` |

The baked files are kept in the repo, so the game runs without the bake. To bake again, `tools/lib.mjs` names the source
checkout (read only); then `npm run bake`, and after it `node tools/bake-models.mjs --own` (our own small models),
`--extra "^U_CatTower$"` (the tower's engine), `bake-sway.mjs` (cloth), `bake-tops.mjs` (how high buildings stand, for
arrows; needed after any change of a building's model) and `hallcam.mjs` (the Temple's walls for the camera).

## Playing

F1 lists all keys. The ones worth knowing:

- **Overview**: left click chooses, twice plays the unit; Alt+click takes all of a kind; right click orders, Shift queues,
  X stops (Builders: repair); Ctrl or Shift+1-6 makes a platoon; H opens the big map, `.` the next free Builder, `,` the
  last alert; N the postcard; holding Alt shows a button's card at once.
- **Hero**: a battle opens behind King David. V first person, Tab between hero and overview, F draws the sword, R commands, Shift mounts, a right click works
  the Temple's doors; decks and gangplanks are walked with the keys; the Lion of Judah comes after a prayer at the altar.
- **Building**: free plans, T turns, Shift lays several, Builders clear trees and boulders, yards train by themselves with Auto.
- **Ships**: buy at the dock, right click boards, L unloads, archers shoot from the decks, an enemy's landed ship is stormed.
- **Gamepad**: left stick walks or pans, right turns and zooms, Y hero or overview, A jump, X sword, RB strike, RT bow, LB lock.
- **Saves**: five slots, F5 and F9, and one by itself every three minutes and on leaving. A save is the battle's whole state
  (`src/net/snapshot.ts`, format `SNAP`) with its orders beside it. Raise `RULES_AGE` in `src/core/saves.ts` whenever a
  rule in `src/sim` changes; older saves still open from their state.
- **Settings**: graphics (Smart holds 60 frames a second by itself), resolution, camera angle, look speed, sounds, songs, fog.
- **As an app**: "Install the game" on the title (Chrome, Edge; https or localhost) gives it a window of its own.
- **DEV MODE**: New Game > Standard switches to Dev Blank or Dev Max; F10 opens the panel, F7 takes the other side.

## Not possible in a browser

- Ctrl+W, T and N in an ordinary tab belong to the browser. They reach the game in the installed window, or in full screen in
  Chrome and Edge (F11 or Alt+Enter). Ctrl+1-6 work in Chrome and Edge tabs too; Shift or Alt+1-6 everywhere.
- Telling a trackpad from a mouse with a smooth top (a Magic Mouse): both send the very same. So two fingers zoom from above, where the
  original moves the map; Settings > Two fingers on a trackpad brings that back.
- Turning the view by a two-finger twist: only Safari tells a page of it. Elsewhere Shift and a two-finger swipe turn it.
- Quit where the page may not close itself: it shows in the installed game, or in a tab opened straight on it.
- Changing the monitor's own resolution (Settings changes the points drawn, and the installed window's size), and frames faster than the screen.
- Hosting on this network with no server at all needs an invite and a reply passed by hand: a page cannot look round the network.
  By code (above) nothing but the code is passed along.

The commander claims a mine first: this map starts both sides without one, and the PC game's order of building waits for gold there.
