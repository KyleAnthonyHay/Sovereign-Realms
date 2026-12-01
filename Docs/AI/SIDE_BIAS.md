# Is there a side bias? (2026-11-30)

The troop audit (`Docs/AI/TROOP_BEHAVIOUR_REVIEW.md`, scenario 1 `lines`, proposal P10) saw team 0 win all three
15 v 15 swordsman mirror fights (6, 5 and 4 left) and asked whether one side, or the side processed first, has an edge.
The owner asked for repeated simulations with the sides and the starting positions swapped, and a fix of any
reproducible cause, without rebalancing the troops.

**Answer: no.** In 243 headless fights on the 31a967c code, no side wins more often than chance: team 0 won 51%, the
west side 53%, the side spawned first 47% (all p > 0.3). 32 rendered fights agree on team and spawn order (the west
side's 69% there is borderline and points at the test's spawn facing, not the game; below). The audit's 3 of 3 has a
1-in-8 chance with no bias at all. **Nothing in the game was changed.**

## Setup

- `Tools/side_bias.py` (new): the audit's `lines` scenario exactly (`vl.SpawnTeam` blocks of 15 in rows of five, 30 m
  apart on Realm v2's open south-east pocket at 12400, 18800, no orders, both commanders off, the fog off and the
  match's own troops removed), fought over and over in **four conditions**, taken in turn:

  | | team 0 in the west block | team 0 in the east block |
  |---|---|---|
  | **team 0 spawned first** | the audit's condition | |
  | **team 1 spawned first** | | |

  *Side* separates the ground and the facing: `vl.SpawnTeam` lays every troop out facing east (+X), so the west block
  faces its foes and the east block has its back to them. *Spawn order* separates everything that goes by the order
  of creation: the battle's unit registry (`UVLBattle::AllUnits`, the order of `Living` in `TickAutoCombat`), the
  spatial hash's order (ties in `FindFoeIn`) and the actors' tick order (whose blow lands first in a frame).
  *Team identity* (team 0 the player's side, team 1 "Enemy") is then what is left.
- **Headless, fixed step**: the editor's binary with `-game -nullrhi -benchmark -fps=60`. Every frame is 1/60 s of
  game time, as in the audit's ~60 fps rendered runs, only as fast as the machine goes (a 27 s fight in about 5 s of
  wall time). `vl.TimeScale` was not used: it lengthens the step, which changes the fight. A fresh game every 16
  trials.
- **Rendered check**: the same on a 1280 x 720 window at real time (`--render`), 12 fights.
- Per trial: winner (team, side, spawned first or second), survivors and their health, length (game seconds from the
  frame counter), the first look (each side's targets in its first second), and per side swings, blows taken, "goes
  for" and "turns on" until the fight was decided.
- Build: worktree `wt/sidebias` at `windows` = 31a967c, run through `VL_PROBE_PROJECT=C:\Dev\SRW-sidebias\...`.

## Outcomes (headless, 1/60 s step)

243 fights, all decided. Batch 1: 163 fights on the 31a967c build. Batch 2: 80 fights on a test build whose only
change was a switch (`vl.FairLookout`) set to 0, which runs exactly the 31a967c code path (see the A/B test below).

| condition | fights | team 0 won | winner's survivors (mean) | length (mean) |
|---|---|---|---|---|
| team 0 west, team 0 spawned first (the audit's) | 61 | 31 (51%) | 5.1 | 26.5 s |
| team 0 west, team 1 spawned first | 61 | 35 (57%) | 5.0 | 26.6 s |
| team 0 east, team 0 spawned first | 60 | 27 (45%) | 5.2 | 26.6 s |
| team 0 east, team 1 spawned first | 61 | 31 (51%) | 4.8 | 26.9 s |

| who won | wins | share (95% interval) | exact binomial, two-sided | margin (survivors a fight, + for it) |
|---|---|---|---|---|
| team 0 | 124 / 243 | 51% (45-57%) | p = 0.80 | -0.06 (p = 0.87) |
| the west side | 129 / 243 | 53% (47-59%) | p = 0.37 | +0.45 (p = 0.19) |
| the side spawned first | 114 / 243 | 47% (41-53%) | p = 0.37 | -0.08 (p = 0.81) |

- The fight itself reproduces the audit: 27 s on average (audit: 28 s), 5.0 survivors on average (range 1-11; audit:
  4-6), first deaths at 4.3-5.7 s (mean 5.0; audit: 5.1-6.0 s). **The first look was 5-5-5 against 5-5-5 in every
  fight**: each side's 15 go for the three front men of the other block, the same on both sides.
- Batch 1 alone had the side spawned first winning only 67 of 163 (41%, p = 0.028, with more swings and fewer blows
  taken by the side spawned second, p about 0.07). That did not hold up: in batch 2 the side spawned first won 47 of 80
  (59%), and its swing and blow counts went the other way (p about 0.05 the other way). With three questions asked of
  the same data, p = 0.028 was not significant to begin with (0.08 after Bonferroni). Pooled: 47%, p = 0.37.
- Blows that both fighters land on each other in the same frame (where the tick order decides who strikes first):
  0.8 a fight.

## Rendered check (real time, ~30-60 fps)

32 fights (8 per condition, in two runs of 12 and 20): team 0 won 18 (56%, p = 0.60), the side spawned first 14
(44%, p = 0.60), the west side 22 (69%, p = 0.050; 10 of 12 in the first run, 12 of 20 in the second). The sides'
swings, blows taken and target switches were equal (paired differences all p > 0.8). Blows exchanged in the same
frame: 3.7 a fight (the frame rate is lower).

The west share is borderline (p = 0.05, 0.15 once corrected for the three questions asked) and did not show in the
243 headless fights (53%, 47-59%). If it is real, its likely cause is the test, not the game: `vl.SpawnTeam` sets every
troop down facing east, so the west block starts facing its foes and the east block with its back to them; troops in
a match come out of their halls and are never placed like that. Not pursued further (the owner asked about sides and
processing order, and a real match does not have this start).

## What the code does (and why it is fair)

- **`UVLBattle::TickAutoCombat`** (`VLBattle.cpp` 2752-3100, every 0.25 s): `Living` is built from the registry, so
  the side spawned (or trained) first always looks out first. What a unit decides there reads other units' state:
  `FindFoe` reads only positions (nearest foe), but the striker rules read other units' current targets
  (`bCurrentOnMe`, `bFoeOnMe` through `CombatTarget`), and a side that looks later sees the earlier side's choices of
  this pass. That is a real order dependence, but small: "turns on striker" happens about 7 times a fight a side, and
  the counts did not differ between the sides beyond chance (batch 1: 7.2 v 6.6; batch 2: 7.0 v 6.8).
- **Same-frame blows**: a blow lands in the striker's own actor tick (`AVLKing::Animate` -> `HitDummies` ->
  `UVLBattle::Damage` -> `ReceiveDamage` -> `OnUnitKilled` at once), and a dead unit no longer animates
  (`AVLKing::Tick`: `bDead` returns before `Animate`). So when two killing blows are due in the same frame, the unit
  that ticks first (spawned first) lives and the other's blow is lost. Measured: 0.8 same-frame exchanges a fight
  (both landed), so the lost blows are a fraction of one 29-point blow a fight against 4200 health a side:
  negligible at 60 fps (more at low frame rates: 4.5 exchanges a fight rendered).
- **`FindFoeIn` ties** (`VLBattle.cpp` 2652): strictly nearer wins, so on an exact tie the first in the hash's order
  wins. Exact ties need equal distances to the centimetre; the first look was identical on both sides in all fights.
- **Team index**: no combat rule depends on it. `UVLBattle::Damage` and `AVLKing::ReceiveDamage` treat both teams
  alike (health 280, 29 a swing for both); difficulty only steers the computer commander (off in these runs); team 1
  differs only by the "Enemy " name prefix, its colour and the player's alerts.
- **The swing timer** is randomised per unit (`VLSwordsmanCombat.cpp` 430: the first swing in 0.05 s to one interval;
  475: each next one +-jitter), so neither side strikes in lockstep with the other.
- **`vl.Duel`** (P10's suggestion) cannot separate these: it always spawns team 0 first on the west, and its "sides
  swapped" repeat swaps nothing in a mirror match.

## A/B test of a fix that was not needed

To test the one order dependence the code shows, a switch `vl.FairLookout` was built in: 1 shuffles `Living` every
pass (a Fisher-Yates shuffle, one helper before `TickAutoCombat`), 0 keeps the registry's order. 160 fights, both
arms in turn on the same build (`--arms "vl.FairLookout 0;vl.FairLookout 1"`, 20 per condition and arm):

| arm | fights | team 0 won | west won | spawned first won |
|---|---|---|---|---|
| registry order (as 31a967c) | 80 | 41 (51%) | 41 (51%) | 47 (59%, p = 0.15) |
| shuffled every pass | 80 | 36 (45%) | 36 (45%) | 44 (55%, p = 0.43) |

No difference worth a change, so the shuffle was **not committed**: the game is as on 31a967c. Should a later change
make the look-out order matter (balanced target assignment counts targets as units choose, for example), the same
helper is a ten-line change and this test shows whether it is needed.

## Re-running it

From the checkout to test, after a build (`VL_PROBE_PROJECT` defaults to the checkout the script is in):

    C:\Dev\SovereignRealms\Tools\.venv\Scripts\python.exe Tools\side_bias.py --trials 20 --tag merged

80 fights (20 per condition), about 25-40 minutes on this PC with others building. Results in
`Saved/SideBias/merged.jsonl`, the summary at the end of the output (again: `--report Saved/SideBias/merged.jsonl`).
A change behind a console switch can be A/B tested on one build with `--arms "<cmd A>;<cmd B>"`.

The raw results of this investigation (not committed) are in `C:\Dev\SRW-sidebias\Saved\SideBias\`:
`base_31a967c*.jsonl` (batch 1), `ab_fair.jsonl` (the A/B run), `render_31a967c*.jsonl`, and each game's log.

## Notes

- The game's file inbox (`AVLGameMode`, `-VLInbox=`) now and then takes the file away without running its lines
  (about 1 in 50 sends here, all in a headless game under load). The probe now checks the log and sends again;
  `Tools/troop_probe.py` and the other probes do not, so a step of theirs can be skipped silently.
- A headless game's private memory reached 8-9 GB after a dozen to fifty fights (working set about 2.4 GB); the
  runner starts a fresh game every 16 fights.
