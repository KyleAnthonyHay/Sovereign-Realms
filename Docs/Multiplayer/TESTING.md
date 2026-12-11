# Multiplayer: Windows testing

Sovereign Realms supports two Windows players over LAN or online through Epic Online Services.
Mac support was retired on 11 Dec 2026. Historical Mac test results remain in git history at `03cc944f`.
The protocol and game behavior are described in `DESIGN.md`; online setup and limits are in `ONLINE.md`.

## Use the same build

Package the same tested commit for both players with the shared lock:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File C:\Dev\SR-batch-1201\sr_build59.ps1 -Root C:\Dev\SRW-pkg -Package Development
```

Development writes logs and provides test commands. Shipping is the release build: it has no console or command
inbox. The packaging checkout needs its ignored `Source/SovereignRealms/VLOnlineKeys.h` for online play.
Confirm that the expected product ID is compiled into the inner Shipping executable with a UTF-16 `Contains()`
check; print only its boolean result. Never publish keys or raw executable string dumps.

## LAN test with two Windows computers

1. Host: title > MULTIPLAYER > choose a map > HOST ON THIS NETWORK. Allow Private networks in the Windows firewall
   prompt if one appears. The map waits for the joining player and shows the host's IPv4 address (normally port 7777).
2. Joiner: MULTIPLAYER > enter the host's address > JOIN. Both computers must be on the same reachable network;
   guest Wi-Fi can isolate them. Ctrl+V pastes the address.
3. The joining player takes the red kingdom. Try the following on both sides, then swap which computer hosts.

| Action | Expected result |
| --- | --- |
| Move troops, patrol, guard and Shift-queue orders | Both screens agree on the units and orders. |
| Play the King, a swordsman and Jonathan | Control transfers correctly; walking, drawing and firing agree. |
| Assign platoons, flag recruits and train | Correct side pays; recruits join the intended platoon. |
| Build and upgrade | Sites, progress, stores and castle level agree. |
| Board, sail, dock and unload a troop ship | Ship and passengers agree throughout. |
| Fight and destroy a building or castle | Health, deaths, collapse, victory and defeat agree. |
| Walk out of enemy sight | Each side's fog hides the appropriate enemies. |
| Listen with different music volume settings | Match song and position agree; local volume remains local. |
| Open Esc; host pauses/resumes | Esc alone does not pause multiplayer. Host pause affects both. |
| Joiner leaves and rejoins, including while paused | Host is notified; the same player recovers their side and pause state. |
| Another player tries the occupied side's code | The game refuses the replacement player. |
| Host leaves after confirming | Both return to title; the joiner is told the host ended the match. |
| Disconnect and restore the joiner's network | Disconnect is reported; the same player can rejoin. |

If joining fails, check the address, host waiting banner, Windows firewall and network isolation. Report the host
and joiner roles, steps, screenshots and both Development logs. Packaged Development logs are under
`Builds\Windows\SovereignRealms-Development\SovereignRealms\Saved\Logs`. `vl.Net` reports the connection;
`vl.NetDump mine` writes state for comparison when the screens disagree.

## Scripted tests on one PC

```powershell
powershell -ExecutionPolicy Bypass -File Tools\windows\mp_test.ps1 -Editor
powershell -ExecutionPolicy Bypass -File Tools\windows\mp_test_rejoin.ps1 -Editor
```

Omit `-Editor` to use the packaged Development build. The first test drives a host and joining game through join,
state, movement, combat, building, hero control, match end and leaving. The rejoin test checks leaving, rejoining,
host pause, paused rejoin, seat ownership and confirmed host leave. Each check prints PASS or FAIL.
Historical Windows results: eight basic checks passed on 26 Nov 2026; all six rejoin checks passed at `09ed494`
on 30 Nov 2026. These are historical results, not evidence for an untested current commit.

Commands for manual automation: `vl.Host realmv3`, `vl.Join 192.168.1.20`, `vl.Leave`, or launch with
`-VLHost=realmv3` / `-VLJoin=192.168.1.20`.

## Online testing and remaining limits

Two games on one PC share its EOS device ID and cannot be two online players. Use two Windows computers and
HOST ONLINE / JOIN with the code. Development commands: `vl.HostOnline <map>` and `vl.JoinCode <code>`.
Force the relay for a separate network-path test with
`-ini:Engine:[SocketSubsystemEOS]:RelayControl=ForceRelays`. See `ONLINE.md` for setup and historical relay results.

Only the host pauses; no multiplayer saving/loading. The same EOS user owns the rejoin seat. Fog is per player
but all units are replicated, so this is not cheat-proof. A large remote battle, long-distance relay play,
and mixed Shipping/Development games need dedicated testing. A binary keys check and Shipping launch prove
packaging and startup, not a two-computer online match.
