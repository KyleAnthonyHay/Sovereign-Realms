# Troop behaviour review (2026-11-30)

The owner's report: "while I've been using them, the troops, the swordsmen in particular, seem to run around and not
really behave intelligently in battles and fights". This is research only: no game code was changed. Eleven battles
were run on the current code (the packaged Development build of 2026-11-29 23:40, which has the batch-1 troop
intelligence work: retaliation, the order stack, stances), measured, and traced back to the code.

## The short version

The swordsmen do run around more than they fight. In a plain 15 v 15 melee a swordsman swings in only about half of
its seconds alive, a quarter of the time it stands next to a foe without swinging, and it changes targets 4 to 5
times in a 28-second fight. Five causes stand out, all in the targeting and melee code rather than in the pathing:

1. **Everyone goes for the nearest foe, and only that one.** There is no spreading of targets. At first contact 15
   swordsmen picked 3 foes (5 each) and left 12 of the 15 enemies alone. In the 60 v 60 battle, 36 units of one side
   (all 24 archers and 12 swordsmen) went for one enemy swordsman. When a target falls, its whole gang retargets in the
   same quarter second to the same next-nearest foe and runs there as a ball. That is the "running around".
2. **"Fight whoever strikes you" pulls swordsmen out of the melee towards archers.** A struck swordsman turns on its
   striker if the striker is "on it" and within 34.6 m. An idle one goes for whoever struck it in the last 3 s if within
   60 m. Its friends within 12 m go for that striker too, at any distance. Archers are always "on" their target, so
   every arrow can drag a swordsman (and his neighbours) 20 to 35 m out of the line, alone.
3. **The melee itself leaks time.** All attackers aim at one point 1.1 m short of the foe, on their own side of it.
   Fighters' capsules block each other. A foe 2.05 to 2.77 m away is neither chased nor struck: the swordsman steps in
   for 2.5 s, then stands for 3 s. Every new target restarts the swing clock at a random 0 to 1.25 s.
4. **On a march, and on an ordered attack, each unit answers a strike alone.** Twelve swordsmen walking past 8 archers
   lost 7 men, each struck man charging alone into the archers while the rest walked on. In total they swung 4 times
   and killed nobody. Sent at a watch tower, the attackers kept hacking the tower while its defenders killed all 8 of
   their archers. The defenders lost 1 man before the tower fell.
5. **A right click that misses a foe's body by a little is a plain move, and a plain move ignores foes.** Ten
   swordsmen in a melee, re-clicked onto the enemy's ground, dropped their fights and walked 3.5 to 3.9 s through the
   enemy. They took their fights up again 6 s after the click.

The ranked fixes are at the end. In short: spread the targets (one change, the biggest effect), give melee units
stickiness and a short leash for answering strikers, close the 2.05-2.77 m dead band, and make a group answer a strike
together. All are small to medium changes in `VLBattle.cpp` and `VLSwordsmanCombat.cpp`.

## How it was measured

- **Tool:** `Tools/troop_probe.py` (new, committed with this report). It starts its own copy of the packaged
  Development build at `C:\Dev\SRProbeBuild` (so the agents building in the checkout did not break the runs). It opens
  Realm v2, turns both commanders and the fog off and removes the match's starting troops. Then, for each scenario, it
  spawns the two sides on the open south-east pocket (12400, 18800) with `vl.SpawnTeam`, gives the orders through the
  console (`vl.AttackMove`, `vl.Order`, `vl.RightClick` over a foe or a building, the command card's Stance button via
  `vl.HUD` / `vl.UIClick`, `vl.Platoon assign`) and samples every unit once a second (`vl.Orders`). It also reads the
  battle log (`vl.BattleLog 1`, `vl.CombatLog 1`: every "goes for", "turns on", "comes to help", "fights back", swing,
  blow and death, with time stamps).
- **Metrics** (per side and kind):
  - **Time share** of alive unit-seconds, in four states:
    - *swinging*: a swing in that second;
    - *moving*: faster than 0.6 m/s;
    - *at a foe, no swing*: a foe within 2.6 m but no swing;
    - *still, foe within 40 m*: standing still, no foe in reach.

    A swordsman swinging non-stop shows a swing in about 80% of seconds (one every 1.25 s), so a *swinging* share of
    52% means about 65% of its possible blows.
  - **Fights per unit** (each new target), and **switches away from a foe still standing**.
  - **Gang**: how many units were on the same foe at the moment each fight started (mean and max).
  - **Seconds from "goes for" to the first swing**, metres walked, and friends within 1.5 m (crowding).
- **Caveats.** These are wall-clock samples of a rendered game at about 60 fps, one run per scenario. The numbers are
  what one run did, not averages. Team 0 won all three 15 v 15 mirror runs (6, 5 and 4 left). That points to a side or
  processing-order bias worth one check (P10); the duels swap sides for the same reason. Raw results (per-second
  positions, every fight, every swing) are in `C:\Dev\SRProbeBuild\probe\results\<scenario>.json` and
  `.events.txt` on this PC (not committed).

## The scenarios

| # | Scenario | Length | Result |
|---|---|---|---|
| 1 | `lines`: 15 swordsmen v 15, 30 m apart, no orders | 28 s | team 0 won, 5 left |
| 2 | `archers`: 10 swordsmen v 12 archers, 30 m apart | 18 s | archers won, 5 left |
| 3 | `mixed`: 12 swords + 8 archers a side, 36 m apart | 23 s | team 0 won, 1 sword + 5 archers left |
| 4 | `attackmove`: 15 swordsmen attack-move (Line) into 15 idle swordsmen | 29 s | attackers won, 7 left |
| 5 | `moveinto`: 10 v 8 swordsmen fighting, then a plain move to the foes' middle | 25 s | team 0 won, 4 left |
| 6 | `focus`: 10 swordsmen right-clicked onto one of 8 idle swordsmen 55 m off | 24 s | team 0 won, 7 left |
| 7 | `platoon`: platoon of 15 in 3 blocks 25 m apart; 10 foes attack-move into one block | 74 s | team 0's 5 idle men left, team 1 3 left |
| 8 | `tower`: 12 swords + 8 archers right-clicked onto the enemy hill tower; 6 swords + 4 archers defend it | 39 s | tower razed at 20 s; 4 swords of 20 left |
| 9 | `march`: 12 swordsmen on a plain move (Line) past 8 archers 22 m off their way | 60 s | 7 swordsmen dead, 0 archers |
| 10 | `stance`: 8 Defensive + 8 Aggressive swordsmen v 12 attack-moving | 19 s | inconclusive (see below) |
| 11 | `big`: 60 v 60 (36 swords + 24 archers a side), team 0 attack-moves | 37 s | team 0 won, 15 archers left, all 72 swordsmen dead |

### 1. Swordsman lines (15 v 15, no orders)

| | swinging | at a foe, no swing | moving | still, foe within 40 m | fights / unit | switched from a living foe | first swing after |
|---|---|---|---|---|---|---|---|
| team 0 | 55% | 25% | 13% | 7% | 5.2 | 7 | 0.93 s |
| team 1 | 52% | 25% | 14% | 8% | 3.7 | 8 | 1.18 s |

- At the first look (0.1 s) each side's 15 picked **3 foes, 5 on each**: the front unit of each spawn column. 12 of
  each side's 15 were not anyone's target.
- The first deaths came at 5.1 to 6.0 s: three men on each side, cut down by their gangs of five. Each gang then
  retargeted in the same tick to the next nearest foe. Team 1's Enemy Swordsman 11 to 15 went together `Swordsman 15`
  -> `18` (5.9 s) -> `13` (9.2 s). Team 0's Swordsman 11 to 14 went together `Enemy 11` -> `Enemy 10` (7.2 s) ->
  `Enemy 19` (9.6 s).
- Gang mean 3.0, max 6. Friends within 1.5 m: **4.5** on average. They fight in a tight clump, not a line.
- Earlier runs of the same scenario (before the probe's sampling was fixed) gave the same picture: 5-5-5 at first look,
  gang max 7 and 10, 24-29% "at a foe, no swing".

### 2. Swordsmen against archers (10 v 12)

| | swinging | moving | at a foe, no swing | still, foe within 40 m | swings | damage dealt |
|---|---|---|---|---|---|---|
| swordsmen | 39% | 36% | 15% | 10% | 41 | 1189 |
| archers | (55% in range) | 0% | 45% (a swordsman at her side) | | | 2800 |

- At the first look **10 of the 12 archers shot the same swordsman** (gang max 12) and the other two shot a second
  one. A volley of 10 x 40 = 400 on a 280-health man is 30% overkill on every volley. The first swordsman fell at 1.8 s,
  before reaching anyone.
- The swordsmen picked 2 archers (5 + 5). They walked 27 m on average and swung 41 times in 18 s. The archers never
  moved: with a swordsman at their side they kept shooting point blank.
- (The README's balance duels at 36 m found about 13 archers hold 10 swordsmen. Here, at 25-30 m, 12 archers won with
  5 left. The archers' focus fire is a large part of their strength.)

### 3. Mixed bodies (12 + 8 a side)

- Team 0's first look: 11 units on one foe, 5 on a second, 4 on a third. Team 1: 10 and 10. Gang max **16**.
- Swordsmen on both sides: 38-42% swinging, **25-32% moving**, 21-23% at a foe without a swing. Each walked about 25 m
  in a 23-second fight on a field 36 m wide.
- The archers spent 33-52% of their time with a swordsman at their side, and kept shooting.

### 4. Attack-move into an idle line (15 v 15)

- The attack-move works: they marched, met, fought. The attackers won with 7 left (the idle side, struck first, got
  its gangs going late).
- 11 "comes to help" on the attackers' side, 12 on the defenders', 10 switches away from a living foe (defenders).
  Gang mean 4.5, max **15**: one foe had the whole attacking line on it for a moment.
- Defenders: 17% of their time "still, no foe near" (stragglers outside every fight's 40 m).

### 5. A plain move into a melee under way (10 v 8)

- `moveinto` as run: the fight had already closed up (the foes' middle was a few metres away), so the move cost little
  (18% moving, 6 m walked).
- The first, accidental version of the `focus` test is the telling one. The probe's right click on a moving foe
  missed his body (`order at ... on None`, `VLKing.cpp:1551`). It gave **10 swordsmen in a melee a plain move** to the
  ground under the foes. Every swordsman dropped his fight (`leaves off ... after 0 swing(s)`). They walked for **3.5
  to 3.9 s** (`arrived ... after 3.6 s`) through and among the enemy, and took fights up again at 5.9 to 6.2 s. Only
  the two that were struck on the way fought back. In play this is any right click that lands beside a foe instead of
  on him.

### 6. An attack order on one foe (10 v 8)

- The order worked: all 10 on `Enemy Swordsman 12`, who fell at 8.6 s ("chain 1: done").
- Then the **ball**: the 8 or 9 free swordsmen went for the same next-nearest foe again and again: `Enemy 11` (8.7 s),
  `13/6` (10.0), `8` (12.7), `7` (15.1, 8 of them), `9` (17.2), `10` (20.7). Meanwhile the other foes struck them from
  the side. Swordsmen moving 32% of the time, 36 m walked each; gang max 10.

### 7. A platoon spread over 50 m

- Three blocks of 5 swordsmen 25 m apart made one platoon (`vl.Platoon assign 1`); 10 foes attack-moved into the
  southern block.
- The south and middle blocks fought (the middle one by the "friend fighting within reach" rule). **The northern block
  never moved**: no fight, no swing, 74 s standing (71% of team 0's unit-seconds were "still, no foe near"), while its
  10 platoon mates died 25-50 m away. **Not one `cohesion:` move was logged.** See root cause R7.

### 8. A mixed army ordered onto a defended watch tower

- 12 swordsmen and 8 archers, right-clicked onto the enemy's hill tower from 70 m. 6 swordsmen and 4 archers stood
  idle on the way, 17 m before the tower.
- The order did what the owner's rules say (an ordered attack is uninterruptible; only a unit that is itself struck
  fights back). The attackers marched past the defenders, and 9 of them fought back when struck. The others hacked
  and shot at the tower (it fell at 20.3 s) **while the defenders killed all 8 of their archers** (13.3 to 21.7 s). The
  attackers' archers landed 4 arrows on troops in the whole fight; the rest went into the tower. The first defender
  fell at 21.9 s, after the tower. In the fight of their own after that, the attackers killed the defenders but lost 6
  more swordsmen: 4 of 20 left.

### 9. Marching past archers (retaliation on a walk)

- The archers stood 22 m from the line of march, within the 40 m at which troops go for each other, so the swordsmen
  had gone for them before the move order. The order then took them off that fight (as a plain move should).
- From then on, **each struck swordsman broke off alone** ("struck on its walk by ... (1703 cm off), fights back"),
  from 12 to 34 m away. The archers, all 8 on one man at a time, killed each lone charger: 7 dead in 17 s, 2 of them
  within 0.4 s of turning. The five that were not struck walked on and arrived.
- Swordsmen: 4 swings in total, 87 damage. Archers: 1960 damage, no losses.

### 10. Defensive against Aggressive

- The Stance button worked (`stance: 8 unit(s) Defensive`). But both groups had already gone for the foes 0.3 s
  after they were spawned (41 m apart is within 40 m once snapped to the grid). The two stances then fought the same
  brawl: 16 v 12, 15 left. **Inconclusive.** The stances are reviewed from the code below (R8). To rerun:
  `sc_stance` with the foes 50 m off.

### 11. The big battle (60 v 60, team 0 attack-moves)

| | swinging | moving | at a foe, no swing | fights / unit | switched from a living foe | turned on striker |
|---|---|---|---|---|---|---|
| team 0 swordsmen | 46% | 30% | 24% | 5.9 | 21 | 14 |
| team 1 swordsmen | 45% | 33% | 22% | 3.8 | 19 | 19 |

- First look: **all 24 of team 0's archers and 12 of its swordsmen (36 units) went for one enemy swordsman** (Enemy
  Swordsman 68). Team 1's archers split 12 / 12 onto two swordsmen. Gang mean 7.5, max 36.
- Team 0's archers: 20 fights each, 26 switches from a living foe, 31 "comes to help". Swordsmen: about 19 m walked in
  37 s. Both sides' 72 swordsmen died; team 0 won with 15 archers.

## Root causes (with file:line)

### R1. Nearest-foe targeting, no spreading, and simultaneous retargeting

- `UVLBattle::FindFoeIn` (`VLBattle.cpp:2652-2678`) returns the nearest living foe within range. Nothing counts how
  many friends are already on that foe or whether he is already busy.
- An idle unit takes, in order: its striker of the last 3 s, else `FindFoe` (nearest), else a friend's foe
  (`VLBattle.cpp:3090-3141`). Units in a block see the same nearest foe, so the block's whole first rank picks one man.
- All units are looked at in the same frame every 0.25 s (`VLBattle.cpp:2754-2759, 2809-2817`). When a target falls,
  `UVLSwordsmanCombat::TickComponent` stops (`VLSwordsmanCombat.cpp:365-368`) and every former attacker re-picks in
  the same tick, from the same spot, and gets the same answer. The gang moves on as one, and the foes not in it fight
  unopposed.
- The archers have the same pick (`UVLArcherCombat` takes its target from `Engage`), so a block of archers volleys
  onto one man with heavy overkill (10-24 arrows of 40 onto 280 health).

### R2. Retaliation pulls melee units off the melee, towards archers

- **Turn on the striker** (`VLBattle.cpp:2908-2934`). In a fight of its own, struck by a foe that is "on it", a unit
  switches if that foe is within `RetaliationView` 34.6 m (`VLBattle.cpp:338`) and its current target is not on it. An
  archer's target is always the man she shoots, so she is always "on" him (`bFoeOnMe`, `CombatTarget`,
  `VLBattle.cpp:340-364`). A swordsman fighting a foe who is busy with someone else leaves him for an archer 30 m off.
- **The idle pick prefers the striker** within `max(Range x 1.5, BowReach)`: 60 m for a swordsman
  (`VLBattle.cpp:3096-3100`). A swordsman whose target just fell, with a foe at his elbow, runs at the archer who hit
  him 2 s ago.
- **The call for help** (`UVLBattle::Damage`, `VLBattle.cpp:1201-1219`). Every idle friend within 12 m (`HelpRadius`)
  of a struck unit `Engage`s the striker, **with no limit on how far the striker is**. One arrow can send three
  neighbours on a 30 m run. The same for buildings (`VLBattle.cpp:1378-1394`, friends within 13 m).
- The balance of the rule is fine for archers (they shoot back from where they stand). For a swordsman every switch is
  a run, a fresh route, and a fresh random first swing.

### R3. The melee mechanics leak time

- **One meeting point per foe.** `UVLSwordsmanCombat::Chase` (`VLSwordsmanCombat.cpp:505-520`) aims at 110 cm short of
  the foe on the line from the attacker. Five attackers coming from one side aim at nearly the same spot. Walking units
  ignore pawn collision (`VLKing.cpp:570-572`), but they block again the moment they stop (`StopOrder`,
  `VLKing.cpp:731`). AutoSteer's 115 cm separation only acts while walking (`VLKing.cpp:846-888`). The result is the
  4.5-friends-within-1.5 m clump, and men behind men.
- **A dead band at 2.05-2.77 m.** A chasing unit stops at `Reach` 205 cm (`VLSwordsmanCombat.cpp:381-385`), but chases
  again only beyond `Reach x 1.35` = 277 cm (`:396`). In between, out of reach, it steps in with `AddMovementInput` for
  `CloseInSeconds` 2.5 s, which fighters' capsules block. Then, if still beyond `BlowReach` 228 cm, it **stands for
  `RetrySeconds` 3 s facing the foe without swinging** (`:450-471`). The foe meanwhile shuffles a little (he is chasing
  his own target). This is most of the 20-34% "at a foe, no swing".
- **The swing clock restarts on every target**: a random 0.05-1.25 s first swing (`VLSwordsmanCombat.cpp:427-441`),
  plus the turn to face (540 deg/s, within 20 deg). With 4-6 targets a fight, that is 2-5 s a man of no swings.
- **Blows land on the first foe in the arc** (`AVLKing::HitDummies`, `VLKing.cpp:1172-1210`: the target if in 240 cm,
  else the nearest in front). That is good and works: 97-99% of swings landed a blow in the melee scenarios.

### R4. A plain move ignores foes; the unit pick is strict

- `AVLKing::OrderAt` -> `PickAt` (`VLKing.cpp:1540-1557, 1413-1435`) takes a foe only when the pointer is inside his
  outline box (about 0.45 x his height on screen, plus 6 px). A foe in the fog cannot be picked at all (`:1415`).
  Zoomed out, in a moving melee, a miss is easy. The miss is a **plain move**, and a plain move ignores every foe that
  does not strike the unit (`VLBattle.cpp:3043-3089`). The fights are dropped at once (`OrderMove` -> `StopAttack`).

### R5. Fighting back is decided per unit, so a group answers piecemeal

- On a walk (`VLBattle.cpp:3043-3089`): each struck swordsman within 34.6 m of his striker saves the walk and charges
  alone. His marching mates are not told (the call for help in `Damage` skips units on an order: `!F->HasOrder()` at
  `VLBattle.cpp:1214`). Against archers who focus one man at a time, this feeds them one victim at a time.
- On an ordered attack (`VLBattle.cpp:2842-2889`): the same, by design ("a unit merely meeting a foe is not drawn
  off"). In the tower run the attackers' archers were cut down while their own swordsmen, 10 m off, hacked the tower.

### R6. Formation and target do not meet

- `StartApproach` (`VLCommand.cpp:3403-3460`) marches a group in formation to a point short of the target. From there
  each swordsman runs his own chase to his own 110-cm point (R3), so the formation dissolves into a column of clumps
  the moment the fight begins. The attack-move's next leg waits for every member to be done (`VLCommand.cpp:4357-4366`),
  which is right, but it means the finished members stand while the gang fights on.

### R7. Platoon cohesion: a member far from the body when the platoon forms is left out for good

- `UVLBattle::TickCohesion`: on its first look, a newcomer more than `RegroupLeash` 30 m from the body is marked "apart
  on purpose" (`VLBattle.cpp:3307-3312`). It is one of the platoon again only once it stands within `CohesionLeash`
  20 m of a member (`:3314-3324`). Members apart on purpose are never sent to the platoon's fight (`:3348`). A block 25
  m from the nearest other block never gets within 20 m, so it never rejoins and never helps. (A wide Line of 30
  troops is about 40 m across, and recruits trickle in from the barracks: the same can happen in play.)

### R8. Stances and the walk back

- After letting go of a chase, an Aggressive unit walks back to its post (`BackToPost`, `VLBattle.cpp:2981-2988,
  3008-3021`). A Defensive unit past its 20 m leash, or with no foe left, does the same (`:2989-2995, 3161-3168`). The
  walk back is an ordinary `OrderMove`, so on the way it **ignores every foe that does not strike it** (R4). In a big
  swirling fight a unit can walk 20-50 m back through the enemy without lifting its sword. Not seen in these runs (no
  chase ran long enough), but a likely source of "running around" in long battles.
- The Defensive leash is measured from the post set when the stance was chosen or the fight was taken up
  (`VLBattle.cpp:2737-2740`). A fight of its own taken up within 6 s keeps the old post.

### R9. Archers have no close-quarters behaviour

- `UVLArcherCombat::TickOrders` (`VLArcherCombat.cpp:756-858`) has a maximum range and a re-approach, but no minimum
  range and no step back. An archer with a swordsman at her side keeps shooting point blank (33-52% of archer time in
  scenarios 2, 3 and 8). The commander's micro has a `bKite`, but troops do not.

## Proposed fixes, ranked

Effort: S = an hour or two, M = a day. Risk: of side effects in play or in balance. Ranked by expected effect on what
the owner sees, against effort.

| Rank | Fix | Where | Effort | Risk | Expected effect |
|---|---|---|---|---|---|
| P1 | **Spread the targets.** Score foes by distance + a penalty per friend already on that foe (melee: from the 2nd or 3rd; archers: once the arrows already aimed at him cover his health) and pick the best within range. Keep a per-tick count of attackers per foe (`CombatTarget` of each living unit, one pass) and update it as units pick. A small bonus for a foe who is fighting a friend (help the man under attack). | `FindFoeIn` / the idle pick in `TickAutoCombat` (`VLBattle.cpp:2652, 3090-3141`), `Engage` | M | low-med (fights last a little longer; the commander's focus fire stays as its own order) | **Largest.** Ends the gangs of 5-36 and the ball rolling from foe to foe; every enemy in reach is engaged; archers stop wasting 30-70% of a volley. |
| P2 | **Melee stickiness + a short leash for answering strikers.** A swordsman with a foe within ~3 m keeps him. "Turns on the striker" and the idle striker priority apply to a melee unit only when the striker is within ~6 m (in practice a blade), not 34.6 / 60 m. The call for help (`Damage`) engages the striker only if he is within the helper's acquire range, and prefers the struck friend's melee attacker over a distant archer. Archers keep the long answer (they shoot from where they stand). | `VLBattle.cpp:2908-2934, 3096-3100, 1201-1219, 1378-1394` | S | low (the owner's retaliation rules stay; their reach for swordsmen shrinks) | **High** on "running around": no more lone runs at archers, fewer switches (the runs show 7-21 switches from a living foe a side). |
| P3 | **Close the dead band and the clump.** Chase again when beyond `BlowReach`, not `Reach x 1.35`; drop the 3 s wait for unit targets (keep it for buildings and dummies); give each attacker of a foe its own approach angle (a ring slot round the foe by attacker index, as `OrderAttack` already does for buildings and dummies) instead of 110 cm short on its own line; let fighting units ignore pawn collision with friends, as walking ones do, or nudge them apart. On a target switch, start the swing within 0.05-0.4 s, not up to 1.25 s. | `VLSwordsmanCombat.cpp:381-413, 427-471, 505-520`; `VLKing.cpp:731` | S-M | low (pass-through while fighting may look odd up close: try the nudge first) | **High**: the "at a foe, no swing" share (20-34%) should halve; more blows a second, so shorter, clearer fights. |
| P4 | **A group answers a strike together.** When a unit of a march (same `MarchId`, platoon or selection order) is struck by a troop within view, the members within ~15 m answer as one: an attack-move on the striker, or, for archers, shoot back. Or simpler: a swordsman on a plain move fights back only against a striker within ~10 m (archers still shoot back), so lone 30 m charges stop. | `VLBattle.cpp:3043-3089` (and `:1214`'s `!F->HasOrder()` for the help call) | M | med (the owner's rule "a plain move is interruptible" is kept but becomes collective; check with the owner) | **High** in the march case: 7 of 12 lost for nothing; with the simple version, 0 lost to lone charges. |
| P5 | **Forgiving right click in a fight.** If the pointer is within ~1.5x a foe's outline box (or within ~25 px of a foe's feet) while the selection is fighting or near foes, take it as an attack on that foe. Optionally, a move click that lands within ~3 m of a visible foe becomes an attack-move to that point. | `AVLKing::PickAt` / `OrderAt` (`VLKing.cpp:1413-1435, 1540-1557`) | S | low-med (player intent: a deliberate retreat click near a foe must still be a move; only widen the box, or use the Alt / attack-move key) | Medium-high: removes the "they walked through the enemy" moments. |
| P6 | **Defend each other on an ordered attack.** Extend rule 2 of the order stack: a unit on an attack order also turns on a troop that is striking a friend of its own order group within ~10 m (not only itself), and an attack order on a building whose defenders are within ~15 m of it fights them first ("troops before buildings" for the group). | `VLBattle.cpp:2842-2889` | S-M | med (a change to the owner's 2026-11-29 rule: a design call) | Medium: the tower run's 8 archers lost while their swordsmen hacked the tower. |
| P7 | **Cohesion: no permanent "apart" for newcomers.** A newcomer far from the body is apart only while it is walking to the body (recruits on the way); a platoon formed by Assign treats everyone as one. Or let an apart member join a platoon fight within `AggressiveLeash`. | `VLBattle.cpp:3307-3324, 3348` | S | low | Medium for spread platoons: the 5 men who stood 74 s would have joined. |
| P8 | **Walk back fighting.** Make `BackToPost` and the Defensive return an attack-move (or keep "fights what strikes it" with P4), so a unit walking back still answers foes in reach. | `VLBattle.cpp:2981-2995, 3008-3021, 3161-3168` | S | low | Low-medium now, more in long battles. |
| P9 | **Archers: a step back.** With a melee foe within ~3 m and room behind, step back 3-5 m (once every few seconds) before the next shot, or bash. Use the commander's `bKite` idea for every archer. | `UVLArcherCombat::TickOrders` | M | med (balance: archers get stronger against swords; retune with `vl.Duel standard`) | Medium; archers look smarter. Weigh against the swordsman being "the wall". |
| P10 | **Check the side bias.** Team 0 won 3 of 3 mirror melees. Run `vl.Duel 10 0 10 0 8` both ways, and if the side that is processed first keeps winning, shuffle the order of `Living` in `TickAutoCombat` each tick. | `VLBattle.cpp:2809-2817` | S | low | Fairness (multiplayer). |

**Suggested order:** P2 and P3 first (small, low risk, they target the swordsmen directly), then P1 (the biggest
single change; it also fixes the archers' overkill), then P4/P6 together with the owner (they change his retaliation
rules), then P5, P7, P8. After each step, rerun `Tools/troop_probe.py lines archers march big`. Targets: "at a foe, no
swing" under 15%, gang mean under 2.5, switches from a living foe near 0 for swordsmen, and no lone deaths in `march`.

## Open questions for the owner (defaults used in this report)

1. Should swordsmen answer archers at all when they are already in a melee? *Default proposed: no; only a striker
   within a few metres draws a fighting swordsman off (P2).*
2. Should a struck marcher's group answer together, or should only archers shoot back on a march? *Default proposed:
   the group answers together (P4); the cheaper version is "swordsmen on a march answer only a striker within ~10 m".*
3. On an attack order on a building with defenders next to it, defenders first? *Default proposed: yes, for defenders
   within ~15 m of the building (P6). Today the order is obeyed to the letter.*
4. Is a slightly larger right-click target in a fight acceptable? *Default proposed: yes, 1.5x the outline box (P5).*

## Rerunning

```
Tools/.venv/Scripts/python Tools/troop_probe.py                      # all 11, about 12 minutes
Tools/.venv/Scripts/python Tools/troop_probe.py lines archers march  # some
```

It needs the packaged Development build copied to `C:\Dev\SRProbeBuild` (`VL_PROBE_BUILD` for another folder, or
`VL_PROBE_EXE` + `VL_PROBE_PROJECT=<copy>\SovereignRealms.uproject` to run the editor's binary with `-game` on a source
copy). One game window at 1280 x 720; it stops if `C:\Dev\ThermalWatchdog\OVERHEAT.flag` appears.
