# Multiplayer over the internet (Epic Online Services)

Two players anywhere, no router set-up: the host presses **HOST ONLINE** and reads out a six-character code
(`K7QM2X`); the other player types it under **JOIN A MATCH** and presses **JOIN**. Home-network play (**HOST ON THIS
NETWORK**, join by address) is unchanged. The match itself is the same listen server as on a home network
(`DESIGN.md`): only how the two games find and reach each other differs. **The host's computer runs the match**; EOS
connects the two games and relays their traffic when it must, but runs no part of the battle.

## How it works (`Source/SovereignRealms/VLOnline.*`)

- **Sign-in, anonymous.** The game asks Epic Online Services (EOS) for a device id for this computer
  (`EOS_Connect_CreateDeviceId`, once) and signs in with it (`EOS_Connect_Login`, `EOS_ECT_DEVICEID_ACCESS_TOKEN`). The
  first time, EOS makes a user for that device. No Epic account, no log-in screen. The sign-in lasts about an hour and is
  renewed with the same device id.
- **The code is a lobby.** The host opens an EOS lobby for two whose id is `SovereignRealms-<code>`
  (`EOS_Lobby_CreateLobby` with a chosen `LobbyId`). The joining game searches for that id (`EOS_LobbySearch_SetLobbyId`)
  and reads the lobby's owner: the host's EOS user id. The lobby stays open for the whole match, so that the joining
  player can rejoin with the same code after leaving or losing the connection (README, *Leaving, rejoining,
  pausing*); it is closed when the match ends or the host leaves (which ends the match for both). Codes use letters
  and digits nobody misreads (no 0/O, 1/I/L).
- **The code alone does not give the seat.** The host binds the joining player's side to the EOS user of the first
  game that took it (the P2P connection's address, `EOS:<product user id>`, which EOS vouches for). While they are away,
  another game with the code is refused (*That side belongs to the player who left the match: only they can rejoin
  it*).
- **The connection is EOS P2P.** The game's net driver is `NetDriverEOS` (`Config/DefaultEngine.ini`). An online host
  listens on EOS P2P sockets; the joining game travels to `[EOS:<host's user id>]`. EOS connects the two directly when
  it can and through Epic's relay servers when it cannot (strict NAT, mobile hotspots). A home-network host travels with
  `?bIsLanMatch`, and an address that is not `EOS:...` is joined over plain UDP: the driver passes both through to
  `IpNetDriver`, as before.
- **No engine online subsystem.** The game talks to the EOS SDK directly (the `EOSShared` plugin starts the SDK; the
  game makes its platform and hands the `SocketSubsystemEOS` plugin its signed-in user). `OnlineSubsystemEOS` is not
  used: it cannot sign in by device id.

## The product's keys

The game needs the five values of the product in Epic's developer portal (dev.epicgames.com/portal, organization
SelahStudios, product Sovereign Realms): Product ID, Sandbox ID and Deployment ID (the Live sandbox), Client ID and
Client Secret (the client with the **Peer2Peer** policy). They are compiled in from
`Source/SovereignRealms/VLOnlineKeys.h`, which is **not in git** (the repository is public):

```cpp
#pragma once
#define VL_EOS_PRODUCT_ID "..."
#define VL_EOS_SANDBOX_ID "..."
#define VL_EOS_DEPLOYMENT_ID "..."
#define VL_EOS_CLIENT_ID "..."
#define VL_EOS_CLIENT_SECRET "..."
```

Each machine that builds the game needs this file. Without it the game builds and plays as before, and **HOST ONLINE**
is greyed out ("Online: not set up in this build"). After adding or changing the file, rebuild `VLOnline.cpp` (touch it:
the build does not notice a header that was missing before). A game client's secret ships inside every build anyway
(Epic's client policies assume so); the file stays out of git so it is not published with the source.

## Testing

**Historical result (2026-11-28, before Mac support was retired):** the Mac hosted online (code M3APYA), the PC joined with the code, forced through Epic's relay
(`ForceRelays`): in the match 6.4 s after the code was typed (`NetworkType=[EOS_NCT_RelayedConnection]`), the match ran
on both, the lobby closed once the PC was in, and when the PC left the Mac was told and won. No error on either side.
Home-network play still passes all eight scripted checks on both machines.

- Two games on **one** computer cannot play online against each other: they share the computer's device id, so they are
  the same EOS user. Test with two Windows computers, on any networks.
- To see the relay at work on one home network, start the joining game with
  `-ini:Engine:[SocketSubsystemEOS]:RelayControl=ForceRelays`: it then connects only through Epic's relay servers, as
  two players in different homes behind strict routers would.
- Console (Development builds): `vl.HostOnline <map>` (the log prints the code), `vl.JoinCode <code>`.
- The log: `online:` lines (sign-in, the code, the lobby), `LogEOSSDK` (the SDK's own), `multiplayer:` as on a home
  network.

## Limits for now

- The host's computer runs the whole battle and sends it to the other player, as on a home network; over the relay,
  a very large battle may show more lag than at home. Untested with players far apart.
- No invites, no list of open matches, no friends: the code is passed on by message or voice.
- The code works until the match ends (or the host leaves): after the other player is in, only for their rejoin (by
  the same EOS user, i.e. the same computer). A new match gets a new code.
