# Multiplayer, stage one: what is replicated and how

Two players, head to head, on a home network. Stage one of the plan agreed on 2026-11-26: the conventional Unreal
set-up (a listen server and the engine's replication), nothing custom underneath, no backend. How to test it:
`TESTING.md` beside this file.

## The shape of it

- **One player's game hosts: the host's computer runs the match.** Hosting opens the map with `?listen`: that game
  is a *listen server*. It runs every rule exactly as the single-player game does (the battle, the economy, orders,
  fights, construction). It is the only game that decides anything. Online, Epic Online Services only finds the host
  and carries (or relays) the traffic between the two games (`ONLINE.md`); it runs no part of the battle.
- **The other player's game joins** by address (`ip:7777`) and is a plain Unreal client. It runs no rules. It shows
  what the host sends, and asks the host for whatever its player does.
- **Teams.** The host is team 0 (green, the single-player side). The joining player is team 1 (red, the side the
  commander plays in single player). The enemy commander is off in a multiplayer match.
- **Behind a switch.** All of it hangs on the net mode. A single-player game is `NM_Standalone`: every unit has
  authority, `UVLBattle::Mine()` is team 0, no RPC is sent, and the code paths below are not entered.

The code: `VLNet.h / VLNet.cpp` (the session, the game state, the shared types), `VLKingNet.cpp` (a unit's
replication), `VLPlayerController.*` (the RPCs), and small, marked edits where the single-player code had to ask "whose
is this?" or "am I the copy?".

## What is replicated

| What | How | Where |
| --- | --- | --- |
| A unit's place and motion | the engine's replicated movement (`SetReplicatingMovement`), 10 updates a second, lowered by the engine for a unit that is not changing (adaptive net update frequency, down to 2 a second); the joining game's `CharacterMovementComponent` simulates between updates | `AVLKing` constructor |
| A unit's side, kind, name | replicated properties (kind and name once, with the unit) | `AVLKing::GetLifetimeReplicatedProps` |
| Health, death, stance | replicated properties with `OnRep` functions: a drop in health shows the white flash, death shows the fall | `OnRep_Health`, `OnRep_Dead` |
| Sword swings | a small counter + the swing's kind (`NetSwing`), `ForceNetUpdate` at each swing; the joining game starts the same swing | `AVLKing::StartSwing`, `OnRep_NetSwing` |
| The bow | one byte (drawing, bow up, quick shot, a count of shots), what it aims at (an actor, else a point); the joining game runs the same draw animation and lets go when the count changes | `UVLArcherCombat::NetFill / NetMirror` |
| Arrows | not actors: each arrow loosed on the host is sent as a small struct (tip, velocity, gravity, side), a frame's worth in one unreliable Client RPC; the joining game flies and lands it with the same code, harmless | `UVLArrows::NetTell / NetShow`, `ClientArrows` |
| Buildings | the battle's building list as a **fast array** (`FFastArraySerializer`) on the game state: only entries that changed are sent. The joining game keeps its own copy of every building and raises, finishes, fells or re-sides it from that list, through the same code that restores a saved game | `AVLGameState::Buildings`, `UVLConstruction::NetApplyBuilding` |
| Gold, food, the counts, the match's state and clock | plain replicated structs on the game state | `AVLGameState::Kingdoms`, `Match` |
| Alerts, 2D sounds, the battle's 3D sounds, "+14" payout numbers | Client RPCs to the player they concern | `UVLBattle::PushAlertTo`, `Play2DTo`, `PlayAt`; `ClientAlert`, `ClientSound`, `ClientPopup` |
| Rocks cleared by Builders | a reliable Client RPC naming the level's rock | `ClientRockCleared` |
| Troop ships | the ship actor replicates (always relevant, 20 Hz): its pose (eased toward in the joining game, carried on by its velocity), its state (landed, docking, under sail, patrol, a berth in reach, the gangplank's foot, its course) and its seats (who is aboard or coming); the units aboard ride its hull by the engine's attachment replication | `AVLTroopShip::NetPush`, `NetTickCopy`, `OnRep_NetState`, `OnRep_NetSeats` |
| What the joining player's units are doing, for that player's screen | one replicated struct per unit, filled by the host for the joining player's units only (none for its own): its route (a patrol's or an attack-move's points), what it guards, whom it follows, its order chain, the corners and legs of its way, a Builder's job and queue. The joining game's `UVLCommand` answers the HUD's questions from it (`GetRoute`, `GetChains`, `GuardWardOf`, `GetGuardedUnits`, `GetGuards`, `IsRoaming`, `FollowedBy`, `GetFollowers`, `HasChain`, `GetGarrison`), and `AVLKing::GetPathway` and a Builder's `UVLBuilderWork` (`NetMirror`) likewise: so the HUD itself is unchanged | `AVLKing::NetOrders` (`FVLNetUnitOrders`), `UVLCommand::NetFillOrders`, `AVLKing::PreReplication` |
| A recruit joining the joining player's platoon | one byte (`NetPlatoon`, the platoon's number in that player's game), set by the host when it trains the recruit | `UVLBattle::SpawnRecruit`, `UVLCommand::NetRemoteJoin`, `NetTickGuard` |
| The music | the match's soundtrack, kept by the host: the song (`MusicSong`) and the server's world time it began (`MusicStartedAt`). The host steps to the next song when one has played out (by real time, its length known from the asset), **whether or not its own music is on**; each game with its music on plays that song from where it is now (the joining game seeks to it on arrival; either game turning its music on mid-song does the same). Every new song starts both games afresh, so a drift of the world's clock (long frames) never builds up | `AVLGameState::MusicSong`, `MusicStartedAt`; `AVLGameMode::TickNetMusic`, `HostNextSong`, `StartSong` |

Not replicated, on purpose: the farms' hands (scenery; each game has its own), the selection, the cameras, the
platoons themselves (each player's game keeps its own; the joining game tells the host its platoons, see *The hero*),
the fog of war (each game works out its own player's from the units it has).

### Why these tools

- **Units are `ACharacter`s and a battle has hundreds**, so each is cheap rather than clever: 10 Hz, adaptive
  frequency, no per-frame RPCs, state packed into a few bytes. 185 units fighting were smooth on one PC with both
  games. `MaxClientRate` is raised to 400 kB/s in `DefaultEngine.ini` for a home network.
- **Every unit is always relevant.** The minimap and the fog need all of them, and with two players there is nobody to
  cull for. (Fog-based relevancy is the natural next step, and would also stop a cheat seeing through fog.)
- **Net dormancy is not used for units**: an idle unit's cost is already near nothing under adaptive frequency, and
  dormancy needs a flush at every state change, which is easy to get wrong. Buildings need none either: they are not
  actors on the wire at all, only entries of the fast array, which sends nothing while nothing changes.
- **The fast array is used for buildings, not troops**: buildings are records in `UVLBattle` already (not replicated
  actors), few, and change slowly. Troops are real pawns the engine already knows how to move and smooth.
- **Smoothing.** The engine smooths a simulated character by offsetting its skeletal mesh; this game's figures are
  voxel parts, so `AVLKing::NetEase` applies the same offset (and eases the turn) to the figure.

## Orders: how the joining player does anything

Every function that gives an order or spends something (`UVLCommand::OrderMove`, `OrderChain`, `OrderAttackMove`,
`OrderGuard`, `OrderPatrolRoute` ..., `UVLBattle::Train`, `Upgrade`, `SetRally`, `BuyJonathan`,
`UVLConstruction::PlaceBuilding`, `CancelSite`, `Demolish`, `Rotate`, `OrderWork`, `ClaimMine`, `UVLRocks::OrderClear`)
starts with a few lines: *in the joining player's game, send this to the host and return*. So the input code and the
HUD are untouched: they call the same functions as ever.

The RPCs are on `AVLPlayerController`: `ServerOrder` (one struct for every unit order), `ServerBuilding`,
`ServerPlace`. **The host validates**: the units are alive and that player's own, the building is theirs, the target
is a foe, the numbers are finite; then it calls the very same function. Prices, housing, placement and limits are
checked on the host by the single-player code (the joining game also checks what it can see, so most refusals are
immediate and local).

## The hero

The joining player possesses its own King David, an *autonomous proxy*: `CharacterMovementComponent`'s built-in client
prediction moves him at once and the host confirms. Around that:

- his pace (walk / run / a march's / held down while an archer draws) goes with each of his moves (`UVLMovement`,
  `VLMovement.h`: the move data and the saved moves carry `MaxWalkSpeed`), so the host moves each move at the pace it
  was made at and a correction replays each at its own; `ServerSetPace` is only the fallback. (Until 2026-12-09 the
  pace went by itself, unreliable, once per change: online, every draw of Jonathan's bow cut his pace to a fifth and
  the host's moves and the corrections' replays ran at the wrong pace, pulling the joining player's Jonathan back and
  forth; at home with no lag it did not show);
- the draw of the archer it plays (Jonathan, the Spy) is sent to its game at once when it starts or ends
  (`ForceNetUpdate`), not at the unit's next update;
- a click of the sword swings locally at once and asks the host (`ServerSwing`); the host's swing is the one that
  deals damage;
- when he is given a walk by the host (an order in the overview, the approach to a fight), the path is sent to his
  own game (`ClientFollowPath`), which walks it with prediction and reports the end (`ServerOrderDone`);
- which view he is played in is told to the host (`ServerSetHero`): in the overview he takes orders and fights by
  himself, as the host's own King does.

**Any unit, not only the King.** `AVLKing::TakeControlOf` in the joining game (Enter, a double click, command mode's
double click, `vl.Control`) hands its camera to the new unit and asks the host (`ServerTakeControl`); the host moves
the possession exactly as in single player, and the unit's `PawnClientRestart` takes the controls when it arrives. A
played troop that falls goes back to the King on the host, and the joining game follows the possession. The played
archer (Jonathan, the Spy) reads its buttons and its crosshair's aim in the joining game and sends them
(`ServerBowInput`: unreliable, ten times a second while drawing, with a running count of left clicks); the host's
`UVLArcherCombat::TickHands` draws, locks and looses from them, and the joining game shows the shot as the host has
it (`NetMirror`), facing its own aim. A played swordsman or Builder swings through `ServerSwing` as the King does.

**The catapult** (`UVLCatapultCombat`, `VLCatapult.*`) needs no words of its own: the host runs its marks, its shots and
their damage, and tells the joining game through the bow's replicated words, which a catapult has no other use for
(`AVLKing::NetBow`: the shots' count in bits 2..7, bit 0 "winding", bit 1 "a stone in the bucket"; `NetBowAim`: where the
stone lands). The joining game's copy winds and looses from them (`NetMirror`), throws a stone that does no damage
(`UVLSiege::Launch`, not real) and shows its blast. The joining player orders its catapults as its troops
(`ServerOrder`), lays the Siege Workshop and builds them there by the same RPCs as any building and troop. One thing
is the host's player's only: the left-click throw of a catapult played by hand (the joining player drives it, and
orders it from command mode or the overview).

**The joining player's platoons** are its own game's (`UVLCommand` there). Its platoon 1 is formed there at the start
(King David and the starting army, `UVLBattle::NetFormKingsGuard`), so command mode's king's guard and Follow me work.
The platoon of the unit it plays, when that unit leads it, is told to the host (`ServerGuard`), and the host keeps it
with its played leader as it keeps its own (`UVLCommand::TickPlatoonLeads`). Taking control of a unit makes it its
platoon's leader there, and its idle members fall in behind it (Follow orders, sent to the host).

**Its recruits join its platoons.** Twice a second the joining game compares its platoons (members, leader, stance)
and the platoon flagged for recruits with what it last told the host, and sends them when they differ
(`ServerPlatoons`, from `UVLCommand::NetTickGuard`); a building's Joins row goes as a building ask (`FeedPlatoon`).
The host keeps that copy (`UVLCommand::NetRemoteJoin`), and when it trains a recruit of that player's it does what it
does for its own: the building's Joins platoon, else the flagged one unless it is full (24); the recruit takes the
platoon's stance and falls in behind its leader (else walks to where the platoon stands), and its `NetPlatoon` byte
tells the joining game, which puts it in that platoon when it comes. A group order to a platoon marches together on
the host as any group order does (one march id, the slowest's pace).

**What its units are doing** shows on its screen as on the host's: route lines and numbered plates, guard shields,
the selection panel's line ("Patrolling", "Guarding King David", "Following ..."), a Builder's row (its job, its
percentage, its queue), a watch tower's panel listing who is on it (from each unit's `NetGarrison`). See the table
above (`AVLKing::NetOrders`).

## The joining game's world

- `UVLBattle` there does not tick the rules (`TickNetClient`): its building list and kingdoms are filled by
  `AVLGameState::Tick` from what arrived, so the HUD reads `UVLBattle` exactly as in single player.
- Units there are *copies* (`AVLKing::IsNetCopy()`): animated and shown, never ordered, never dealing damage.
- A client has no game mode. `AVLGameMode::Local()` returns a local stand-in there (spawned by `UVLBattle`) that does
  only a game mode's local work: music, ambience, the marching shuffle, the command inbox.
- `UVLBattle::Mine()` is 1 there: "the player's" in the HUD, the selection and the fog means this game's own player.
  On the host, alerts and refusals for team 1 go to the joining player (`IsHuman`, `PushAlertTo`).

## Hosting, joining, versions

`UVLNetSession` (a game-instance subsystem) is the only code that knows how two games find each other: `Host(map)`
travels to `map?listen?MP=1`, `Join(address)` travels to `address:7777?VLVer=<version>?VLId=<token>`, `Leave()` goes
back to the title. Online play (`UVLOnline`, `ONLINE.md`) finds the host by its code and joins `[EOS:<host's user>]`
through the same `Join`.

**Who the joining player is.** The seat of the joining player belongs to the first game that takes it
(`AVLGameMode::SeatOwner`, set in `PostLogin`): online, the EOS user its connection comes from (the P2P address
`EOS:<product user id>`, which EOS vouches for); on a home network, a secret token its game makes once and keeps
(`VLNet::PlayerToken`, `GameUserSettings.ini` [SovereignRealms.Multiplayer] PlayerToken; `-VLPlayerId=` overrides it
for tests) and sends as `?VLId=` (`AVLGameMode::JoinerIdentity`). While that player is away, `PreLogin` lets in that
identity only; the code or the address alone is not enough. If they come back before the host has noticed that their
old connection is gone, the old one is closed and they come in.

The host compares versions in `AVLGameMode::PreLogin` and refuses another build with a readable message, which the
joining game shows on its title screen. The version is `<ProjectVersion>-mp<VLNet::Protocol>`; **bump
`VLNet::Protocol` (VLNet.h) whenever what the two games send each other changes.**

## Rules decided for multiplayer (defaults: change any of them)

- The match **starts when the joining player is in** (the host waits on a banner showing its address or code). Nobody
  new can join a match that has started; the joining player can come back to it (below).
- Each side starts as in single player: its castle, 3 swordsmen, 2 archers, a Builder, its King David.
- **The host leaving ends the match for both** (owner, 2026-11-30). Leave the match and Quit game first ask *"Are you
  sure? Leaving will end the match for both players."* (LEAVE / CANCEL); the joining player is sent back to the title
  with *The host ended the match* (`UVLNetSession::Leave`, `QuittingGame`, `ClientMatchClosed`).
- **The joining player leaving does not end it**: Leave the match, Quit game, or a dropped connection alike
  (`AVLGameMode::Logout`, `IsRejoinPending`). The host is told (an alert and a banner with the code; *left the match*
  when they said so through `ServerLeaving`, else *disconnected*); their side stands as it is (their troops keep to
  their orders and defend themselves, the unit they played is kept standing: `AVLPlayerController::PawnLeavingGame`;
  no AI takes over); and they may come back **until the match ends**, with no deadline (`RestartPlayer` gives them
  their unit again, `ClientRejoined` their platoons and the rocks cleared). Their title screen keeps a **REJOIN**
  button with the code (`UVLNetSession::GetRejoin`, kept in `GameUserSettings.ini` across a restart of the game).
- **Only the host pauses**, for both games (`UVLNetSession::SetMatchPaused`, the engine's pause, whose pauser
  replicates; `AVLGameMode::AllowPausing` refuses the joining game). Esc > PAUSE THE MATCH; putting the menu away (or
  RESUME THE MATCH) goes on. It works while the other player is away; a player who rejoins a paused match comes in
  paused. The joining game shows its menu titled *Host paused the game* while the match is paused (opened as the pause
  begins, closed as it ends; a banner if they put it away). Otherwise the menu opens over the running match.
- **No saves**, no restart from inside a match.
- **Troop ships**: each side has the ships the map gives it, as in single player (they are spawned on the host by
  `UVLFleet::SpawnShips` and replicate to the joining game, which adds each to its fleet as it comes). The host runs
  them; what the joining player asks of its own (board, unload, sail, patrol, dock; the clicks, the panel's buttons and
  the minimap all come through `AVLTroopShip`'s order functions) goes to the host (`ServerShip`), which checks the
  ship and the units are that player's. The joining player's own played unit aboard is held on its place of the deck
  in its own game (its predicted movement is off).
- **Jonathan**: each player may buy theirs at castle level 3.
- Both sides' troops carry plain names (no "Enemy" prefix); each player's own units are the ones outlined through
  walls on their own screen.
- The frame-rate throttle for an unfocused window or an open menu is off in a multiplayer match (the other player
  depends on the host's pace).

## Limits and what is next

See *Known limits of stage one* in `TESTING.md`. In code terms the larger ones are:

- **Platoons live in `UVLCommand` once per game**: the joining game's are its own, and the host holds a copy of them
  only to place recruits (see *The hero*). Two separate orders to members of one of the joining player's platoons do
  not share a pace on the host (each march keeps its own); one order to the platoon does.
- **The order summary is capped** (16 route points, 8 chain items, 8 queued Builder tasks, 24 corners of a way): more
  are carried out but not drawn on the joining player's screen.
- **Troop ships in the joining game**: the units on its gangplank move in the host's 10 Hz steps (the walk is not
  simulated there).
- **Relevancy by fog**, then **EOS** for internet play (`TESTING.md`, *Next steps*).

## Testing hooks

- `Tools\windows\mp_test.ps1`, `Tools/mac/mp_test.py [--editor]`: host + joining game on one machine, driven through
  their inboxes, compared step by step (`TESTING.md`, section 6).
- `-VLInbox=<file>`: a game's own command inbox, so two games can run from one folder.
- `Tools\windows\mp_test_rejoin.ps1`: the joining player leaves and rejoins its side, the host pauses (also while
  they are away, and they rejoin into the paused match), another player with the code is refused, the host leaves.
- `vl.NetPause [1|0]` (the host pauses / resumes), `vl.Menu leave` / `vl.Menu yes` (the pause menu's Leave question and
  its answer), `-VLPlayerId=<text>` / `vl.NetPlayerId <text>` (this game joins as another player).
- `vl.Host <map>`, `vl.Join <address>`, `vl.Leave`, `vl.Net` (one line of state), `vl.NetDump <name>` (this game's
  units, buildings, kingdoms, ships and music to `Saved/<name>.txt`; a unit's line says whether a player plays it,
  whether it is aboard a ship, its arrows, its platoon in this game and what this game's panel says it is doing),
  `-VLHost=`, `-VLJoin=`, `-VLFakeVersion=` (pretend to be another build, to see the refusal).
- For the scripted test: `vl.Jonathan spawn|castle|buy enemy` (the other side's, on the host), `vl.FinishSite <name>
  [enemy]`, `vl.Platoon recruits N`, `vl.Ship` (this game's own ship), `vl.Bow draw|aim` (in the joining game they
  go to the host as the mouse's buttons would).
