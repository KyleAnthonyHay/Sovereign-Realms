# Multiplayer: how to test it on the PC and the Mac

Stage one of multiplayer is a two-player match over your home network: one computer hosts, the other joins by typing
the host's address. This page is the test to run on the Windows PC and the Mac together, what to look for, and what
to send back. How it is built is in `DESIGN.md` beside this file.

**Status (2026-11-28).** Each machine passes the scripted two-game test on its own: the PC with
`Tools\windows\mp_test.ps1` (2026-11-26) and the Mac with `Tools/mac/mp_test.py` (2026-11-28, Development build of
`59354b43`, version `1.0.0.0-mp1`): all eight checks on both. **Not yet tried: the PC and the Mac in one match over the
network**, which is this page's test.

## 1. Get the same build on both machines

Both games must be the same build, or the host refuses the other one (the message says so).

1. **PC**: say "sync with dev" to the agent there, then package the Development build
   (`powershell -ExecutionPolicy Bypass -File Tools\windows\package.ps1 Development`), so it holds the latest commit.
2. **Mac**: say "sync with dev" to the agent there (or `git checkout mac && git fetch origin && git merge origin/dev`),
   then build and package:

   ```sh
   sh Tools/mac/editor.sh build          # compiles; a compile error here is the first thing to report
   sh Tools/mac/package.sh Development   # Builds/Mac/SovereignRealms-Development.app, with the ~ console and a log
   ```

3. On each machine start the game and open **MULTIPLAYER** on the title screen. The small line at the bottom of that
   panel reads `This game: version 1.0.0.0-mp3` (mp3 since 2026-11-29: any unit for the joiner, its platoons and
   recruits, its orders on its screen, ships, music). It must be the same text on both.

Use the **Development** build on both machines for the first test (it writes a log and has the `~` console). Shipping
with Shipping should work the same; Shipping on one and Development on the other is untested.

## 2. Host on the PC

The PC should host first: the host's game runs the whole battle for both players, and the PC is the faster machine.

1. PC: title screen > **MULTIPLAYER** > pick a map (Realm v3 is the smallest and loads quickest) > **HOST**.
2. The first time, Windows asks whether to allow the game through the firewall: tick **Private networks** and press
   **Allow access**. (If that box was dismissed earlier: Windows Security > Firewall & network protection > Allow an
   app through firewall > find `SovereignRealms` > tick Private.)
3. The map opens with a banner: **WAITING FOR THE OTHER PLAYER** and the line
   `They choose Multiplayer > Join and type: 192.168.x.x`. That number is the PC's address on your network. Nothing
   in the match moves until the other player is in.

If the banner shows two addresses, use the one that starts like the Mac's own address (usually `192.168.` or `10.`).
To look the address up by hand: Windows key, type `cmd`, Enter, type `ipconfig`, read **IPv4 Address**.

## 3. Join from the Mac

1. Both computers must be on the same network (the same Wi-Fi, or one on Wi-Fi and one on cable to the same router).
2. Mac: title screen > **MULTIPLAYER** > type the PC's address into the box under **JOIN A MATCH** (digits and dots;
   Cmd + V pastes) > **JOIN** (or Enter). Leave the port alone: it is 7777 unless the host's log says otherwise.
3. The first time, macOS may ask **"SovereignRealms would like to find and connect to devices on your local
   network"**: press **Allow**. If you pressed Don't Allow, the join fails with "No game answered": turn it on in
   System Settings > Privacy & Security > Local Network, then try again.
4. The Mac shows "Connecting to ...", loads the host's map, and the match starts on both. The Mac's player is the
   **red** kingdom on the far side of the map, with its own King David, troops, gold and fog of war.

If it sits on "Connecting ..." for more than about twenty seconds, press **CANCEL** and check: the PC is still on its
waiting banner, the address was typed right, the firewall box on the PC was allowed, both are on the same network.
(A guest Wi-Fi network often blocks computers from seeing each other.)

**The other way round** (Mac hosts, PC joins) is the second test. To find the Mac's address: it is on the Mac's
waiting banner, or System Settings > Network > Wi-Fi > Details > IP address, or in Terminal `ipconfig getifaddr en0`.
When the Mac hosts for the first time macOS may ask whether the app may accept incoming connections: Allow.

## 4. What to try

Play a few minutes on both machines, in this order (each line is something that was built for this stage):

| Try | What should happen |
| --- | --- |
| Both: look at the top bar | each player sees their own gold, food and housing; the clock runs the same on both |
| Mac (red): select troops, right-click the ground | they walk there; the PC sees them walk too (once in its sight) |
| Mac: Tab into the hero view, WASD, Shift, Space, left click | King David moves at once under your hands, no rubber-banding; the PC sees him move and swing |
| Mac: select a troop and press Enter (or double-click it) | you play that troop in the hero view, as in single player; its platoon falls in behind it; Tab / the King's portrait goes back to King David |
| Mac: castle to level 3, buy Jonathan, play him (J), right button to draw, let go to loose | he draws and looses where your crosshair is; the PC sees the arrow fly and land |
| Mac: command mode (hold the command key in the hero view) | King David's guard (platoon 1) takes the orders; Follow me brings them behind him |
| Mac: flag a platoon for recruits (the platoon panel's flag), train at a barracks | the new troops join that platoon on the Mac and march to it; a building's Joins row works too |
| Mac: give a patrol (P), a guard (V), Shift-queued attacks, a Builder a queue | the route lines, numbered plates, guard shields, the panel's line ("Patrolling", "Guarding ...") and the Builder's row show on the Mac as they do on the host |
| Both: right-click your troop ship with troops selected, then select the ship and right-click the water, then a shore | they board, it sails, docks and (Unload) lands them; the other screen shows the ship sail with them aboard |
| Both: listen | the same song at the same moment on both (even if the host has its music off) |
| Both: build a Barracks (B), train swordsmen and archers | the site rises on both screens as the Builder works; gold is taken from the right player |
| Both: upgrade the castle (U) | the level and the stores change for that player only |
| Send an army at the other player | both screens show the same fight: the same troops fall, health bars agree, arrows fly on both |
| Attack a watch tower and a building | it takes damage and collapses on both; each player gets the right alert ("Your ... has been destroyed" / "The enemy's ...") |
| Walk troops out of sight of the other player | they vanish into that player's fog, and stay visible to their owner |
| Esc on either machine | the menu opens but the match keeps going; Save, Load, Restart are greyed out |
| Host: Esc > PAUSE THE MATCH | both games stop; the joiner's screen shows its menu titled "Host paused the game" (Settings, Leave, Quit work); the host's RESUME (or Esc) goes on for both and the joiner's pause screen goes away |
| Joiner: Esc > LEAVE THE MATCH | the host is told "The other player has left the match" with the code; the match goes on, the joiner's troops stand as they were; the joiner's title screen shows Multiplayer with REJOIN |
| Joiner: REJOIN | back on the red side, playing the unit they played, its platoons as they were |
| Joiner leaves, host pauses, joiner REJOINs | the joiner comes into the paused match and sees "Host paused the game" |
| Joiner leaves, a third game types the code | it is refused: "That side belongs to the player who left the match: only they can rejoin it" |
| Destroy a castle | VICTORY on one machine, DEFEAT on the other |
| New match: host picks Esc > LEAVE THE MATCH | "Are you sure? Leaving will end the match for both players." LEAVE / CANCEL; CANCEL goes back to the match; LEAVE sends both to the title, the joiner with "The host ended the match" |
| New match: pull the network cable / turn Wi-Fi off on the joiner | within about 30 seconds the host is told "The other player has disconnected"; the match goes on; the joiner can REJOIN once back on the network |

## 5. What to report back

For anything that looks wrong, note **which machine was the host**, what you did, and what each screen showed. Then:

- **Screenshots or a phone photo of both screens** at the same moment are the most useful thing.
- **The logs** of both machines from that session:
  - PC, Development build: `Builds\Windows\SovereignRealms-Development\SovereignRealms\Saved\Logs\SovereignRealms.log`
  - Mac, Development build: `~/Library/Containers/com.YourCompany.SovereignRealms/Data/Library/Logs/SovereignRealms/SovereignRealms.log`
    (the app is sandboxed; in Finder: Go > Go to Folder and paste that path)
- If the two screens **disagree** (a troop alive on one and dead on the other, a building missing): on both machines
  press `~`, type `vl.NetDump mine` and Enter. Each game writes what it holds to `Saved/mine.txt` next to its log
  folder. Send both files: comparing them shows exactly what differs.
- `vl.Net` in the `~` console prints one line: host or joining game, the version, how many units and buildings.

Things worth saying even if nothing broke: how smooth the other player's troops look (they are sent ten times a second
and smoothed in between), whether the joiner's hero ever snaps back while walking, and how a big fight (100+ troops)
runs on the Mac.

## 6. The scripted test (one machine)

`powershell -ExecutionPolicy Bypass -File Tools\windows\mp_test.ps1` on the PC, or `python3 Tools/mac/mp_test.py` on
the Mac, starts a host and a joining game side by side from the Development build, has the joining player move troops,
fight a battle of swordsmen and archers, lay a barracks and walk its King, fells a castle, and compares what the two
games hold at every step. It prints PASS or FAIL per step. Results: all eight pass (join, state, move, fight, build,
hero, end, leave) on the PC (2026-11-26) and on the Mac (2026-11-28). On the Mac the app is sandboxed: the two logs
(`mp_host.log`, `mp_client.log`) are in `~/Library/Containers/com.YourCompany.SovereignRealms/Data/Library/Logs/SovereignRealms/`.

`python3 Tools/mac/mp_test.py --editor` runs the same two games from the editor's binaries (`UnrealEditor <project>
-game`, after `sh Tools/mac/editor.sh build`: no package; logs and dumps in the project's `Saved/`). The Mac's script
has six more checks (2026-11-29), all for the joining player:

| Check | What it does |
| --- | --- |
| recruits | flags its platoon 1 for recruits; two swordsmen trained at its barracks join that platoon in its game and fall in behind King David in the host's |
| orders | a patrol and a guard given to them read "Patrolling" and "Guarding King David" on its own panel (the host's word: `AVLKing::NetOrders`) |
| control | it takes control of a swordsman (`vl.Control`), walks it by hand: played in both games, the King let go, no gap between them |
| jonathan | its Jonathan (brought in on the host) is played the same way, walks, draws and looses an arrow from its hands |
| ship | six troops board its troop ship, it sails 70 m out and back, docks and lands them: the ship and those aboard agree in both games throughout |
| music | both games play the same song within a second and a half of each other |

Result (2026-11-29, Mac, `--editor`, commit RESULT_COMMIT): RESULT_LINE

To drive a match by hand from scripts or the console: `vl.Host realmv3`, `vl.Join 192.168.1.20`, `vl.Leave`; or start
the game with `-VLHost=realmv3` / `-VLJoin=192.168.1.20`.

**Leaving, rejoining and pausing** have their own short script: `powershell -ExecutionPolicy Bypass -File
Tools\windows\mp_test_rejoin.ps1 [-Editor]` (a host and one joining game; the joining game is restarted as another
player for the refusal). It checks: the joiner leaves (Leave the match) and the host is told while the match goes on;
it rejoins to its own side; the host pauses and the joiner sees "Host paused the game"; the joiner leaves and rejoins
while the match is paused and comes in paused; a game with another player token is refused; the host asks to leave,
answers yes, and both are back on the title (the joiner told "The host ended the match").

Result (2026-11-30, PC, `-Editor`, commit 09ed494): all six pass (leave, rejoin, pause, paused, owner, hostleave).

## Known limits of stage one

- **Internet play is by code** (HOST ONLINE / JOIN with the code: `ONLINE.md`). No invites, no list of matches.
- **The joining player plays as the host does** (since 2026-11-29): any of its units (Enter, a double click,
  Jonathan with J), its platoons with their leaders, Follow me, the king's guard of command mode, recruits joining a
  platoon (the flag, a building's Joins row), and its own orders shown on its screen. What is left: two separate
  orders to members of one of its platoons do not share a pace on the host (one order to the platoon does), and its
  screen draws at most 16 points of a route, 8 queued attacks and 8 queued Builder orders of a unit (more are carried
  out, not drawn).
- **Troop ships** work for both players (board, sail, a course, patrol, dock, unload). On the joining player's screen
  the troops on the gangplank step in the host's 10-a-second updates rather than walking smoothly.
- Only the host pauses (for both). No saving or loading. The joining player can come back into the match until it
  ends (the same player only); the host leaving ends it.
- **The music** is the match's, kept by the host whether or not the host's own music is on: each player hears it
  with their own music setting. Turning it on mid-song picks the song up where it is.
- The joining player's troops step aside for its hero a moment later than in single player (the host moves them).
- Training dummies of a barracks built during the match cannot be attacked by the joining player.
- **Fog of war is per player but not enforced**: both games are sent every unit, and each hides what its player cannot
  see. Fine between friends; it is not cheat-proof.
- **Not yet tested**: a real network (so far two games on one machine, on the PC and on the Mac), a very large battle
  over Wi-Fi (185 units was fine on one machine), Shipping against Development.

## Next steps

1. **This test**, both ways round (PC hosts, then Mac hosts), and the fixes it turns up.
2. **A full match** on both machines from start to castle, for balance and feel with a human on the red side.
3. **Internet play through Epic Online Services**: built (2026-11-28), see `ONLINE.md`. The product is set up in
   Epic's developer portal (SelahStudios > Sovereign Realms); each machine that builds the game needs the keys file
   `Source/SovereignRealms/VLOnlineKeys.h` (not in git).
4. The limits above, in the order they annoy most. (Done 2026-11-29: the joiner plays any unit, its platoons, king's
   guard and recruits, its orders shown on its screen, troop ships for both sides, the music shared.)
