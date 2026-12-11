# Troop behaviour: research, the rules, and the battle simulations (2026-12-10)

The owner's request: "run some simulations with troops, and try and improve the troop combat intelligence ... me and
my friend Prince are getting frustrated, because at some points the troops don't behave as we expect them to." So the
aim here is **predictability first**: a troop should do what a player would guess it does, and the rare automatic
choice should be easy to read.

This document has four parts: what other games do (research), the rules as they stand, every case found where a troop
can surprise a player, and the log of the simulation rounds that changed the rules. It follows on from
`TROOP_BEHAVIOUR_REVIEW.md` (2026-11-30), whose fixes (spread targets, the swordsman keeps his opponent, the response
radius, slots round a foe) are all in the game now.

**Contents:** [What players will notice](#what-players-will-notice) · [Tunables](#tunables) · [Research](#research) ·
[The rules today](#the-rules-today) · [Where a troop can surprise a player](#where-a-troop-can-surprise-a-player) ·
[The simulation harness](#the-simulation-harness) · [The rounds](#the-rounds) · [Still imperfect](#still-imperfect)

## What players will notice

- **Troops no longer stand next to an enemy that is hurting them.** Whatever their stance and wherever their post is,
  a troop hit from close by turns and fights: a swordsman against a blade within 14 m or a shooter at his side, an
  archer against anything her bow reaches.
- **After an attack-move, a patrol or a Shift chain, troops defend the place they ended at.** Before, their "home"
  could be a spot half way along the route, and at the goal they ignored enemies walking up to them.
- **A hero you played and then left fights from where you left him.**
- **Aggressive troops give up a chase 75 m out, then come home.** Archers who shoot while running away can no
  longer pull a group across the map (only troops that have caught their foe and are striking him go on), and
  troops whose fight ends far out walk back instead of standing there.
- **Archers concentrate their arrows.** A group of archers shoots its nearest enemy until enough arrows are on him
  to kill him, then the next nearest, where each archer used to pick a different man. Their arrows do 3 to 34% more.
- **A formation goes back into formation after its fight** (2026-12-10). Troops sent somewhere in a formation (or onto
  a target) that fight on their own then walk back to their places and face the formation's way once the fight is
  over: at their goal, or where they won after an attack order, the survivors closing the gaps of the fallen.
- **Nothing changed in what an order means.** A right click on the ground is still a plain move (walk, no fighting);
  attack-move is the order that fights on the way; an attack order stays on its target; Hold stays put.

## Tunables

Console variables, all on the host (the rules run there; a joining game sees the result). `0` gives the behaviour
of before 2026-12-10, for comparing.

| Variable | Default | What it does |
|---|---|---|
| `vl.Troop.PostAtEnd` | 1 | A troop's post is set where it comes to rest once all its orders are done (0: at its first pause after the order). |
| `vl.Troop.SelfDefence` | 1 | A troop struck from close by fights that foe outside its permitted area too, also on its walk back to its post (0: only inside its area). |
| `vl.Troop.HardLeash` | 1.5 | An Aggressive troop's chase ends at this many times its 50 m leash, struck or not (0: no hard limit). |
| `vl.Troop.WalkHome` | 1 | A troop standing idle outside its permitted area walks back to its post (0: it stands there). |
| `vl.Formation.Reform` | 1 | A formation whose fight is over walks back into its places and faces its way (`UVLCommand::HoldsFormation`; 0: each stands where its fight ended). |
| `vl.Troop.BowFocus` | 1 | Troops that shoot focus with an overkill limit: friends already on a foe only count against him once they are enough to fell him with a shot each (0: the even spread; 2 / 3: only team 0 / team 1, for side-by-side tests). |

Numbers in code (`VLRules`, `VLBattle.h`): `AggressiveLeash` 50 m, `ResponseRadius` 14 m (close, blade to blade),
`SelfDefenceBowClose` 5 m (close, a blade struck by a shooter). The battle recorder: `vl.Sim <script>`.

## Research

How other games handle the same problems. Supercell publishes nothing about its troop logic, and Blizzard little, so
most of this is from fan wikis, players' forums and developers' articles; where a source is a player's own account it is
said so. The fetch of several wikis was refused (Liquipedia, the Fandom wikis), so those are quoted from search
results only.

### Clash of Clans: one preference per troop, then the nearest

- **A favourite target, else the nearest building.** Each troop kind has one fixed preference: Giants, Hog Riders,
  Balloons and Golems go for defences, Goblins for resources, Wall Breakers for walls, most others "anything". It goes
  for the nearest building of that class, and when none is left, for the nearest building of any kind
  ([TV Tropes summary of the troops](https://tvtropes.org/pmwiki/pmwiki.php/Characters/ClashOfClans),
  [AppGamer's unit targets guide](https://www.appgamer.com/clash-of-clans/strategy-guide/unit-targets)).
- **It is greedy and local.** A 2026 preprint that rebuilt the behaviour from observation models it as greedy
  nearest-target selection, obstacle-aware local movement and a priority cost per troop kind; troops do not plan a
  route to the Town Hall ([preprint](https://www.preprints.org/manuscript/202601.2386); the author's model, not
  Supercell's code).
- **Walls are attacked only when they are in the way** of the building already chosen
  ([P.E.K.K.A pathing guide](https://cocmap.com/read/p-e-k-k-a-pathing-how-to-control-and-counter-the-metal-giant));
  a Wall Breaker locks onto a building and then onto the wall on the way to it
  ([Clash of Clans Wiki, Wall Breaker](https://clashofclans.fandom.com/wiki/Wall_Breaker)).
- **Defending troops come first, then back to buildings.** Troops with no favourite target that notice Clan Castle
  troops, heroes or skeletons leave their building and fight them, then take the nearest building from where they
  stand ([Clan Castle, clasher.us](https://www.clasher.us/wiki/units/Clan_Castle),
  [a troop guide on SlideShare](https://www.slideshare.net/slideshow/clash-of-clanes-troops-60944232/60944232)).
  Favourite-target troops ignore the defenders: a rule every player knows and plans round.
- **What it teaches:** the rule fits in one sentence per troop, it never changes mid-fight, and a target is re-picked
  only when the old one is gone. Players do not find it clever; they find it *learnable*.

### Clash Royale: sight range and lock-on

- A troop engages the nearest enemy of its target category that comes inside its sight range, and **once engaged it
  keeps that target for as long as it can** ([Clash Royale Wiki glossary](https://clashroyale.fandom.com/wiki/Glossary),
  from search results). The sight range is a per-troop number that balance changes move by half a tile (the Battle
  Ram's from 5.5 to 6.5 tiles), precisely because it decides how easily a troop is "pulled"
  ([allthings.how on the sight-range change](https://allthings.how/?p=167038)).
- "Kiting" is the players' name for using those rules: a cheap troop walks a big one off its line
  ([Sportskeeda](https://www.sportskeeda.com/esports/what-kiting-clash-royale-and-how-to-do-it)).
- **What it teaches:** lock-on plus one known radius. A pull is fair when the radius is a fixed number.

### StarCraft, Warcraft III, Age of Empires: orders, stances, leashes

- **A move is a move; attack-move is the order that fights.** "Attack Move ... orders selected units to move to the
  target point, fighting nearby enemies along the way"; on Hold Position units do not chase, and a longer-ranged
  enemy can pick them off ([Blizzard's unit control guide](https://news.blizzard.com/en-us/starcraft2/4552956/game-guide-basic-unit-controls)).
- **Threat first, then the nearest.** In Brood War the automatic target is, in order: one attacking within response
  range, one attacking from further, one that can attack, one that cannot
  ([Team Liquid thread](https://tl.net/forum/brood-war/540829-auto-targeting-priorities-in-bw), a player's list);
  StarCraft II likewise ranks units that can attack over those that cannot
  ([SC2Mapster thread](https://sc2mapster.com/forums/development/data/162265-what-makes-a-unit-being-attacked)).
- **No overkill.** StarCraft II's units know a target is about to die from shots already on the way and pick another;
  Brood War's siege tanks did not, and wasted volleys
  ([Team Liquid, "overkill"](https://www.teamliquid.net/blogs/371077-overkill-is-anti-deathball?page=5),
  [Giant Bomb on the siege tank](https://giantbomb.com/wiki/Objects/Siege_Tank)).
- **Call for help is its own radius.** In Warcraft III the range at which a unit notices a foe (acquisition range)
  and the range at which neighbours of a struck unit join in are separate constants
  ([Hive Workshop: call for help range](https://www.hiveworkshop.com/threads/computer-ai-call-for-help-range.292800),
  [stopping combat assist](https://www.hiveworkshop.com/threads/stopping-unit-combat-assist.279579/)).
- **Leash and return.** Creeps chase only a set distance from their camp, then walk back
  ([Warcraft Wiki, Creeps](https://warcraft.wiki.gg/wiki/Creeps)); the editor has a guard distance, a guard return
  distance and a guard return time ([Hive Workshop: guard distance](https://www.hiveworkshop.com/threads/guard-distance.257911/)).
- **Stances are the player's leash.** Age of Empires: Aggressive pursues what it sees with no leash, Defensive fights
  in its local area and returns to its spot, Stand Ground does not move (a blade strikes what touches it, an archer
  shoots what is in range), No Attack does nothing
  ([forum descriptions](https://forums.ageofempires.com/t/where-is-the-defensive-stance/180406)). The complaints are
  telling: stand-ground blades that switch to another foe when theirs cannot be reached
  ([bug report](https://forums.ageofempires.com/t/stand-ground-for-melee-units-is-malfunctioning/260918.md)), and an
  attack-move that picks houses while enemy troops are hitting the army; the players' wish list is "units attacking
  us, then defensive buildings, then other military, then harmless buildings"
  ([Age of Empires IV feature request](https://forums.ageofempires.com/t/feature-request-attack-move-behavior-with-threat-prioritization/289341)).

### Lane and tower-defence games: rules written down

Legion TD 2 documents its targeting in full ([wiki: Pathing & Targeting](https://legiontd2.wiki.gg/wiki/Pathing_%26_Targeting)):

- Acquisition range is a little larger than attack range. A target in attack range is attacked; one only in
  acquisition range is approached; with several in attack range a fixed tie-break decides.
- **The no-run-around rule:** "A unit will never 'run around' a valid target in order to reach a preferred target
  further away. The unit will simply switch to the valid target instead."
- Movement is Boids-style steering that "prioritize[s] smoothness, even if it means having some units walk through
  each other sometimes."

### Techniques from AI writing

- **Hysteresis on the target.** Re-scoring every tick with no bonus for the current target makes similar candidates
  trade places; the fix is a sticky bonus (10 to 20% of a typical score), re-scoring on events (hurt, target died, new
  foe seen) plus a slow timer, and a minimum time committed to an action
  ([StraySpark: threat tables and target selection](https://www.strayspark.studio/blog/ai-threat-tables-target-selection-ue5),
  [fixing utility AI that oscillates](https://bugnet.io/blog/how-to-fix-utility-ai-oscillating-between-actions)).
- **Slots round a melee target.** Each attacker takes its own place on a ring round the foe; an attacker that finds
  the near places taken goes for another foe ([Unity forum thread on surrounding](https://discussions.unity.com/t/how-to-force-units-to-surround-the-enemy/841816),
  [the "battle circle"](https://code.tutsplus.com/battle-circle-ai-let-your-player-feel-like-theyre-fighting-lots-of-enemies--gamedev-13535t)).
- **Coordinated movement.** Dave Pottinger's Age of Empires article: units have a movement priority; in a collision
  the lower one pauses, slows or steps aside, hard collisions are resolved before soft ones, and an avoidance once
  chosen is remembered so it is not undone next update
  ([Coordinated Unit Movement](https://www.gamedeveloper.com/programming/coordinated-unit-movement)).
- **Kiting and micro.** Research bots treat micro as three habits: focus fire, pull the badly hurt out of the front,
  and kite a shorter-ranged enemy (attack, then step away while the weapon reloads), with influence maps choosing
  where to step ([Kiting in RTS Games Using Influence Maps](https://ojs.aaai.org/index.php/AIIDE/article/view/12544),
  [co-evolving RTS micro](https://arxiv.org/pdf/1803.10314)).
- **Predictable beats optimal.** "Players want predictable agents, they don't need optimal agents"
  ([an RTS pathfinding devlog](https://veterannewb.itch.io/neon-marble-rust/devlog/692942/pathfinding-in-rts-why-its-a-challenge)).

### What this game takes from it

| # | Principle | Where it comes from |
|---|---|---|
| P1 | **An explicit order is obeyed to the letter.** Automatic behaviour only fills the time between orders. A move walks, attack-move is the order that fights, an attack order stays on its target. | StarCraft, Age of Empires |
| P2 | **Each stance is one sentence that is always true**, and its limit is one fixed number. | Age of Empires stances, Clash Royale sight range |
| P3 | **Nobody stands beside a foe that is hurting it.** Self-defence at close range is the floor under every other rule. | every game above; the Age of Empires IV complaint |
| P4 | **Lock on.** A target changes only when it dies, leaves, or a new attacker is striking and the old one is not. | Clash Royale lock-on, hysteresis |
| P5 | **Threat first, troops before buildings, the nearest among equals; never run round a valid target to a preferred one.** | Brood War priorities, Legion TD 2 |
| P6 | **Leash, then return; a troop on its way back still answers what catches it.** | Warcraft III creeps |
| P7 | **Shooters do not waste arrows and do not stand in a melee.** | StarCraft II overkill, kiting research |
| P8 | **Readable.** Every automatic choice has a log line (`vl.BattleLog 1`) and, where it matters, a mark on the HUD. | "predictable beats optimal" |

## The rules today

What a troop does, in plain words. "Notices" is 40 m for a swordsman and 42 m for an archer; "bow's reach" is 31 m;
"post" is where the player last put the troop (the end of its last order). Rows marked **new** changed in the rounds
below. The code is `UVLBattle::TickAutoCombat` (`VLBattle.cpp`) unless said.

### Orders (what the player said)

| The player | The troop | Numbers |
|---|---|---|
| Right click on the ground (a plain move) | Walks there and nothing else: no fighting back, no chase, no helping. Archers shoot what their bow reaches as they walk, without stopping. Once there, its stance has it again. | since 2026-12-09 |
| A + click (attack-move) | Marches there fighting what it notices; after each fight it walks on. | |
| Right click on a foe's unit | Stays on him until he falls. Nothing draws it off: not another attacker, not a friend's call. | |
| Right click on a foe's building or ship | Stays on it. Defends itself only against a close threat (a blade striking it; a shooter within its own reach, for a swordsman 14 m), then goes back to the building. | |
| Ctrl + right click (attack ground; archers, catapults, towers) | Shoots that spot: an order like any other, nothing draws it off. | `bbdafec2` |
| A group sent at a target | Marches in formation; each member breaks off when it is itself in range. | blade 7 m, archer 85% of her reach |
| Shift + any of these | On the end of the queue, first in first out. | 8 items |
| Stop, Hold (H) | Stop: drops everything. Hold: see the stances. | |
| Follow me | Fights only near its leader, lets go when he walks off, runs back to its place. | within 11 m; lets go at 16 m |
| Guard a building or a unit | Fights what comes near its ward, then back to its place round it. | 18 m; 1.8x for one that struck it |

### Stances (what it does with no order)

| Stance | The troop | Limit |
|---|---|---|
| Aggressive | Goes for any foe it notices and chases it. Lets a chase go at its leash unless it is being struck; **new: and at the hard leash, struck or not, unless it is at its foe or a blade is on it**. Then walks back to its post. | leash 50 m from its post; **hard leash 75 m** |
| Defensive (Guard) | The same, but only foes inside its guard area round its post; then back to its post. | its view: 34.6 m (archer 39.8 m) |
| Hold ground, a shooter | Stays where it stands and shoots what its bow reaches. | 31 m |
| Hold ground, a blade | Guards half its view round its post, then steps back. | 17.3 m |
| **New: any stance, struck from close by** | Fights that foe wherever its area ends, also on its walk back to its post, and is not called off him while he keeps striking. Close: a blade struck by a blade within 14 m; a shooter, within her bow's reach; a blade struck by a shooter, only within 5 m. | 14 m / 31 m / 5 m |
| **New: any stance, left idle outside its area** | Walks back to its post. (It used to stand there, deaf to every foe round it.) | |
| **New: where the post is** | Where the troop comes to rest once all its orders are done: the end of an attack-move or a patrol, the last item of a Shift chain; where the player left a hero he was playing. (It used to be the first pause on the way.) | |

### Picking and keeping a target (a fight of its own)

| Situation | The troop | Numbers |
|---|---|---|
| Which foe | Troops before ships before buildings. Among troops: the one with the fewest of its side already on it, the nearest among equals; one attacking it or a friend beside it counts one fewer. **New: for a shooter, friends on a foe only count once they are enough to kill him with a shot each**, so archers fill the nearest foe with arrows, then the next. | each friend on a foe counts as 7 m; a fresh swordsman takes 7 arrows |
| A blade in a fight with a troop | Keeps him while he lives, whoever else strikes it. | |
| An archer in a fight | Turns on whoever strikes her, if her bow reaches him, unless her target is attacking her too. | |
| Fighting a building of its own accord | Any troop that comes into sight comes first. | |
| A friend beside it is struck | Idle friends come to help, against that attacker; helpers do not call more helpers. | 14 m; the attacker within what they notice |
| A friend is fighting, nothing in its own reach | Goes for that friend's foe. | up to 10 m beyond its reach |
| A foe it cannot get at | Tries four places round him, then gives him up for a while. | 1.5 s a try; 5 s |
| Its platoon is fighting elsewhere | An idle Aggressive member runs to join; one far from the body walks back to it. | from 20 m; 30 m |
| The enemy commander's troops (Normal, Hard) | As above, plus its micro: focus fire, archers step back behind their swords, the badly hurt pulled out. | below 22% / 30% health |

## Where a troop can surprise a player

Every case found, from the code and from the simulations. **Fixed** means changed in the rounds below; **Kept** means
the rule is the owner's own or the standard one, and is listed so that it is known; **Open** is not solved.

| # | What the player sees | Why | Status |
|---|---|---|---|
| S1 | Troops stand beside an enemy who is shooting or cutting them down and do nothing. | A fight of their own ended outside their permitted area (50 m from their post): every foe near them was "outside the area", and nothing sent them home. In the simulation, four swordsmen stood by an archer with 9 health for 70 s while she shot them. | **Fixed**, round 1 |
| S2 | Troops finish an attack-move, stand at the goal, and ignore enemies that walk up and attack them. | The post was set at their first pause, often a fight half way; at the goal, further than the leash from it, they were outside their own area. Ten swordsmen were killed by five without lifting a sword. | **Fixed**, round 1 |
| S3 | A hero you played and left in the field does not defend himself. | His post stayed where it was before you took him up. | **Fixed**, round 1 |
| S4 | Two archers shooting as they run away pull a whole group of swordsmen 109 m off. | The 50 m leash was switched off for as long as anything struck the chaser. | **Fixed**, round 1: the chase ends at 75 m unless they have caught her |
| S5 | A Defensive or Hold troop turns its back on an enemy blade that is hitting it and walks to its post. | Its foe stood a step outside its area, so it let him go; the walk back answered nothing. | **Fixed**, round 1 |
| S6 | Troops on a plain move walk through arrows without answering, and after arriving run back at the archers. | A plain move is obeyed to the letter (the owner, 2026-12-09), and on arrival the Aggressive stance resumes. | **Kept.** Attack-move is the order that fights; Hold after the move keeps them there. |
| S7 | A group ordered onto a building keeps hacking it while enemy troops shoot it from 20 m. | An attack order on a building is kept; only a close threat is answered (the owner, 2026-12-01). In the simulation the barracks fell in 10 s and the group then took the archers, losing 1 of 10. | **Kept** |
| S8 | A group ordered onto one enemy unit ignores the enemies hitting it on the way. | An attack order on a unit is obeyed until he falls. | **Kept** |
| S9 | Archers end up in the melee. | An archer has no step back: with a blade at her side she shoots on. (A step back behind her swordsmen was tried in round 2 and made her side do worse.) | **Open.** Keep archers behind blades; Hold keeps them where they stand. |
| S10 | Holding blades are shot down by archers 20 to 30 m off. | Hold ground: a blade guards 17.3 m and no further. That is the order. | **Kept** |
| S11 | Idle troops near an enemy building start knocking it down by themselves, also under a tower. | With no troop in reach, an Aggressive troop takes the nearest enemy building within 40 m. | **Kept** (Defensive or Hold stops it) |
| S12 | A troop that cannot reach its attacker (archers on a ledge, across water) stands under fire. | It can only answer what it can get at; it does not step out of the fire. | **Open** |
| S13 | Aggressive troops kite-chased to their leash walk home while the archer follows and shoots them in the back. | At the leash the chase is over; on the walk home only a close attacker is answered. | **Open** (inherent to a leash; an own archer or a Hold order answers it) |
| S14 | Members of a platoon standing far from it when it formed never join its fights. | They are "apart on purpose" until they come within 20 m of the body (the review's R7). | **Open** |
| S15 | After a fight far from home, troops walk back at a walk, in single file. | The walk back is a plain walk for each. | **Open** (cosmetic) |

## The simulation harness

- **In the game** (`VLCombatSim.*`, console `vl.Sim <script>`, command line `-VLSim=<script>`): a script of scenarios
  run on the game's own clock. A scenario spawns its troops, gives its orders at set times through the player's own
  paths (`AVLKing::OrderOn` for a right click, `UVLCommand::OrderAttackMove`, `OrderHold`), and records, four times a
  second, where every one of its units stood, its health, whom it was on and what it was doing (walking, on a move
  order, attack-move, a fight of its own, a saved walk or attack, walking back to its post, in formation, following,
  its stance), plus every blow dealt. It ends on its time limit, or sooner when a side is wiped out, a group has
  fallen, a watched building is razed, or nobody has walked or struck for a few seconds. Everything it spawned is
  removed and the buildings it watched are mended. Not in a Shipping build.
- **The tool** (`Tools/combat_sim.py`): writes the script, runs the editor's binary headless at a fixed step
  (`-game -nullrhi -benchmark -fps=30`: every frame is 1/30 s of game time, as fast as the machine goes, about four
  times real time with other agents building), and turns the records into numbers. Each scenario is repeated three
  times, each repeat with its own random seed. `--set` switches a rule off for a before / after on the same build;
  `--project` runs a source copy with its own build, so nobody's editor is touched.

  ```
  Tools/.venv/Scripts/python Tools/combat_sim.py list
  Tools/.venv/Scripts/python Tools/combat_sim.py run --tag r1 --reps 3
  Tools/.venv/Scripts/python Tools/combat_sim.py run --tag base --set vl.Troop.HardLeash=0,vl.Troop.SelfDefence=0,vl.Troop.WalkHome=0,vl.Troop.PostAtEnd=0
  Tools/.venv/Scripts/python Tools/combat_sim.py report --tag r1 --against base
  Tools/.venv/Scripts/python Tools/combat_sim.py look --tag r1 chase_bait 0 --step 3      (one run, unit by unit)
  ```
- **Where:** Realm v2's open south-east pocket (12400, 18800; level ground 80 m by 50 m), an enemy barracks laid on
  the plateau north of it for the sieges, a watch tower to the south. Both commanders off.
- **Metrics.** *time*: seconds until the scenario ended. *left*: units alive at the end. *idle%*: the share of a
  side's living unit-seconds spent with a foe inside its own weapon's reach and no swing or shot (a unit on a plain
  move is not counted: it is ordered to walk on). *watch%*: standing with no target while a foe is within the 40 m
  it notices. *sw/u*: switches away from a foe still alive, per unit. *gang*: the most units of a side on one foe
  (mean over the fight). *stuck*: unit-seconds on a walk order, not moving, no foe at hand. *a-melee%*: archers'
  share of time with a foe's blade within 4 m. *ok*: the scenario's own check, the share of orders carried out or 1
  when the rule held (each scenario's line in `combat_sim.py list` says what).
- **Caveats.** Headless, so nothing of the picture is tested. Three repeats: a mirror fight's winner is a coin toss,
  so "left" swings from run to run; the checks (*ok*, distances, idle shares) are the steadier numbers. One spawn
  place of the big battle lies in a 2 m hollow at the field's edge, which showed a real problem (round 1, the
  archers' loop) but also makes that scenario's length jump.

### The scenarios

| Scenario | What it sets up | The frustration it stands for |
|---|---|---|
| `melee_line` | 15 swordsmen v 15, 30 m apart, no orders | bunching, target switches |
| `mixed_meet` | 12 swords + 8 archers a side, 36 m apart | archers in the melee, focus |
| `swords_v_archers` | 10 swordsmen v 12 archers | archers' overkill, no step back |
| `amove_mixed` | 20 attack-move through 16 standing 60 m off | attack-move: fight, then walk on to the goal |
| `move_past_archers` | 12 swordsmen on a plain move past 8 holding archers | plain move against attack-move |
| `move_ends_in_range` | a plain move that ends 20 m from 6 holding archers | forgetting to fight after a move |
| `focus_one` | 10 swordsmen ordered onto one of 8 | an attack order, then the rest |
| `chase_bait` | 8 idle swordsmen, 2 archers shoot and run off 110 m | chasing too far; left standing as targets |
| `help_neighbour` | 6 holding swordsmen shot at; 6 more 12 m behind them | not helping an ally next to them |
| `hold_ground` | 6 swords + 6 archers on Hold, 10 swordsmen come | Hold ground's limits |
| `defensive_post` | 8 Defensive swordsmen, 8 foes pass 25 m off | the guard area and the walk back |
| `queue_after_fight` | attack-move with a fight, then a Shift walk | forgetting orders after a fight |
| `attack_unit_through` | an attack order on a far archer, 6 swordsmen in between | which order wins |
| `outranged` | 12 idle troops stoned by a catapult 48 m off | an attacker beyond what they notice |
| `retreat_archers` | 8 archers ordered away from 6 charging swordsmen | a retreat that is obeyed |
| `amove_then_attacked` | an attack-move of 77 m with a fight after 20 m; foes arrive 15 s after its end | not reacting after an order ends |
| `siege_defended` | 16 ordered onto a barracks with 10 defenders | hitting a wall while troops hit them |
| `siege_shot` | 10 swordsmen on a barracks, 6 holding archers 20 m off | hitting a wall while being shot |
| `tower_idle` | 8 idle swordsmen inside a tower's reach, beyond what they notice | an attacker in the fog |
| `big_battle` | 100 v 100, both attack-move | the cost of the troops' thinking; everything at once |
| `big_battle_swapped` | the same with the two sides' ends of the field swapped | is the winner the side, or the ground |
| `bridge_cross` | 20 on a plain move of 70 m over two bridges in a row | stuck on bridges and narrow ways |
| `bridge_fight` | the same 20 attack-move over the bridges into 10 holding the far bank | a fight in a narrow way |
| `reform_hold` | 16 moved into Smart formation, 6 swordsmen attack-move into them from the side | a formation left scattered after a fight |
| `reform_attack` | 14 in Line ordered onto one of 6 swordsmen 40 m off | the same after an attack order |
| `followers` | King David with 12 on Follow me past 6 holding foes | the hero's followers |

Not simulated: ships and docks (they need a harbour and a fleet; the deck has its own probe, `Tools/deck_probe.py`).

## The rounds

Each round: a finding from the simulations, the smallest rule change that answers it, every scenario run again, and
the change kept only if the numbers are better and nothing became less predictable. In the tables "a > b" is before
> after, means of three repeats.

### Round 1: nobody is left standing as a target (kept)

**Found.** Three of the first baseline's results were not a matter of taste:

- `chase_bait`: two archers shooting as they ran drew eight Aggressive swordsmen **109 m**. Their 50 m leash only
  counted while nothing struck them. When one archer fell out there, four swordsmen were left idle, 107 m from their
  post, beside the other archer (9 health, 1 to 4 m away). She shot them for **70 seconds**; they never moved. Every
  foe near them was outside their permitted area, a struck troop only answered foes inside it, and only a Defensive
  troop was ever sent home.
- `amove_then_attacked`: ten swordsmen attack-moved 77 m, with a fight after 20 m. Fifteen seconds after they had
  arrived, five enemy swordsmen walked up and **killed all ten, losing one**. The troop's post was taken at its first
  pause after the order, which was that fight; at the goal, 57 m on, it stood outside its own area.
- `big_battle`: 20 archers took up and let go of one foe they had no clear shot at **about 3,000 times** in 110 s.
  An archer who gives up on a foe is not offered him again for 6 s, but "go for the foe your friend is fighting" had
  no such memory, and her friends were all aiming at him.

**Changed** (`UVLBattle::TickAutoCombat`, `PermittedArea`; each with a switch, see Tunables):

1. **The post is where the orders ended** (`vl.Troop.PostAtEnd`). It is set when the troop comes to rest with no
   order left: the end of an attack-move's or a patrol's way, the last item of a Shift chain. While its orders are
   not done it has no post, and its area for a fight it picks up is round where it took that fight up. A unit the
   player plays takes its post with it.
2. **Self-defence at close range, anywhere** (`vl.Troop.SelfDefence`). A troop struck by a foe's troop from close by
   fights it wherever its area ends, also on its walk back to its post, and is not called off while that foe keeps
   striking. Close is: a blade struck by a blade, within the response radius (14 m); a shooter, within her bow's
   reach; a blade struck by a shooter, only within 5 m, so that an archer backing away as she shoots cannot lead it
   on. Out of its area it follows that foe at most 28 m, then its post has it again. A plain move, an attack order
   and Follow me are untouched: an order is still obeyed to the letter.
3. **A hard leash** (`vl.Troop.HardLeash`, 1.5). At 1.5 times the leash (75 m) from where it took the fight up, an
   Aggressive troop's chase is over, struck or not, unless it is at its foe or a blade is on it.
4. **Stranded troops walk home** (`vl.Troop.WalkHome`). A troop standing idle outside its area, with no order
   pending, walks back to its post, whatever its stance.
5. **An archer's "no clear line" memory also holds for the foe a friend is fighting** (no switch: it only removes the
   loop).

**Result.** The two failures are gone (`chase_bait`: back at their post, 65 m chased on average, 84 m at most;
`amove_then_attacked`: all ten alive, all five attackers dead), `move_ends_in_range` went from 2 of 3 to 3 of 3,
watching-while-foes-are-near fell wherever it was high (`amove_then_attacked` 23% to 0.4%, `followers` 27% to 16%),
and no scenario's own check got worse. The mirror fights (`melee_line`, `mixed_meet`, `big_battle`) are unchanged
within their run-to-run noise. Cost: unchanged (below).

| scenario | time s | t0 left | t1 left | t0 idle% | t1 idle% | t0 watch% | t0 sw/u | t0 a-melee% | ok | its own numbers |
|---|---|---|---|---|---|---|---|---|---|---|
| `melee_line` | 17 > 16 | 2.0 > 5.7 | 4.3 > 3.3 | 2.8 > 2.4 | 2.7 > 2.8 | 2.2 > 1.7 | 0.00 > 0.00 | - > - | - > - |  |
| `mixed_meet` | 24 > 26 | 0.0 > 0.0 | 5.7 > 4.3 | 1.7 > 1.7 | 1.4 > 1.7 | 1.5 > 1.4 | 0.40 > 0.32 | 10.8 > 15.1 | - > - |  |
| `swords_v_archers` | 13 > 13 | 8.3 > 8.0 | 0.0 > 0.0 | 3.0 > 2.7 | 7.3 > 7.1 | 2.6 > 2.6 | 0.00 > 0.00 | - > - | - > - |  |
| `amove_mixed` | 36 > 36 | 15.0 > 16.7 | 0.0 > 0.0 | 0.8 > 1.0 | 1.5 > 1.3 | 0.0 > 0.0 | 0.00 > 0.07 | 3.1 > 4.9 | 1.00 > 1.00 | foes_left 0.0 > 0.0 |
| `move_past_archers` | 41 > 42 | 3.0 > 3.7 | 1.0 > 0.0 | 0.7 > 1.2 | 3.7 > 3.6 | 0.5 > 0.5 | 0.72 > 0.67 | - > - | 1.00 > 1.00 | left 3.0 > 3.7; reached 0.8 > 0.7 |
| `move_ends_in_range` | 44 > 38 | 5.7 > 6.7 | 0.7 > 0.0 | 0.4 > 0.4 | 3.3 > 3.8 | 0.1 > 0.1 | 0.17 > 0.11 | 0.0 > 0.0 | 0.67 > 1.00 | first_blow_s 12.0 > 12.1 |
| `focus_one` | 21 > 21 | 7.3 > 7.7 | 0.0 > 0.0 | 3.4 > 3.0 | 2.0 > 1.6 | 0.0 > 0.0 | 0.00 > 0.00 | - > - | 1.00 > 1.00 | target_fell_s 10.0 > 9.9 |
| `chase_bait` | 48 > 32 | 8.0 > 8.0 | 0.3 > 1.3 | 1.2 > 1.7 | 3.9 > 5.8 | 3.8 > 1.3 | 0.00 > 0.00 | - > - | 0.00 > 1.00 | chased_m 109.6 > 64.7; end_from_post_m 44.8 > 8.7; left 8.0 > 8.0 |
| `help_neighbour` | 15 > 15 | 12.0 > 12.0 | 0.0 > 0.0 | 1.1 > 1.4 | 5.5 > 5.3 | 45.8 > 45.8 | 0.00 > 0.00 | - > - | 1.00 > 1.00 | neighbours_first_blow_s 7.8 > 7.7; neighbours_moved_s 2.0 > 1.9 |
| `hold_ground` | 28 > 30 | 6.7 > 5.7 | 0.0 > 0.0 | 3.0 > 3.3 | 3.8 > 3.8 | 9.5 > 9.3 | 0.25 > 0.33 | 20.9 > 25.8 | 1.00 > 1.00 | archers_moved_m 0.0 > 0.0; blades_moved_m 12.5 > 13.9 |
| `defensive_post` | 39 > 52 | 2.7 > 2.3 | 0.0 > 1.0 | 1.9 > 1.8 | 2.2 > 2.2 | 1.9 > 1.6 | 0.00 > 0.00 | - > - | 1.00 > 1.00 | end_from_post_m 0.2 > 0.1; foes_left 0.0 > 1.0; furthest_m 20.1 > 20.5; left 2.7 > 2.3 |
| `queue_after_fight` | 35 > 35 | 9.0 > 9.0 | 0.0 > 0.0 | 0.4 > 0.4 | 3.6 > 4.3 | 1.3 > 0.8 | 0.50 > 0.53 | - > - | 1.00 > 1.00 | arrived 0.9 > 0.9; foes_left 0.0 > 0.0 |
| `attack_unit_through` | 26 > 26 | 9.7 > 10.0 | 0.0 > 0.0 | 2.9 > 2.9 | 3.6 > 3.2 | 1.2 > 1.2 | 1.00 > 1.00 | - > - | 1.00 > 1.00 | left 9.7 > 10.0; target_fell_s 9.7 > 9.7 |
| `outranged` | 13 > 13 | 12.0 > 12.0 | 0.0 > 0.0 | 1.6 > 1.7 | 100.0 > 100.0 | 0.0 > 0.0 | 0.00 > 0.00 | 0.0 > 0.0 | 1.00 > 1.00 | first_blow_s 10.6 > 10.7; left 12.0 > 12.0 |
| `retreat_archers` | 28 > 28 | 8.0 > 7.7 | 0.0 > 0.0 | 2.4 > 2.8 | 1.1 > 0.4 | 0.9 > 0.9 | 0.67 > 0.96 | 8.1 > 7.6 | 1.00 > 1.00 | first_there_s 13.2 > 13.2; foes_left 0.0 > 0.0; left 8.0 > 7.7 |
| `amove_then_attacked` | 91 > 71 | 0.0 > 10.0 | 4.0 > 0.0 | 11.8 > 0.7 | 1.3 > 2.8 | 23.4 > 0.4 | 0.33 > 0.27 | - > - | 0.00 > 1.00 | answered_after_s 0.1 > 0.2; late_foes_left 4.0 > 0.0; left 0.0 > 10.0 |
| `siege_defended` | 39 > 38 | 12.0 > 12.3 | 0.0 > 0.0 | 3.1 > 2.9 | 3.4 > 4.6 | 0.6 > 0.6 | 2.23 > 2.36 | 4.5 > 8.1 | 1.00 > 1.00 | dealt_to_troops 2373.3 > 2368.7; foes_left 0.0 > 0.0; left 12.0 > 12.3; razed_s 13.1 > 13.8 |
| `siege_shot` | 36 > 36 | 9.0 > 9.0 | 0.0 > 0.0 | 3.2 > 3.3 | 26.2 > 26.2 | 0.0 > 0.0 | 2.40 > 2.40 | - > - | 1.00 > 1.00 | foes_left 0.0 > 0.0; left 9.0 > 9.0; razed_s 10.5 > 10.5 |
| `tower_idle` | 30 > 29 | 6.0 > 7.0 | - > - | 3.2 > 3.0 | - > - | 0.0 > 0.0 | 0.00 > 0.00 | - > - | 1.00 > 1.00 | hits_taken 18.3 > 16.0; left 6.0 > 7.0; razed_s 22.0 > 21.3 |
| `big_battle` | 39 > 46 | 5.7 > 0.0 | 11.7 > 15.7 | 2.7 > 3.0 | 3.9 > 7.3 | 0.0 > 0.0 | 0.60 > 0.54 | 18.8 > 14.7 | - > - |  |
| `followers` | 98 > 75 | 13.0 > 13.0 | 5.3 > 3.0 | 1.6 > 3.4 | 1.5 > 3.3 | 27.1 > 16.0 | 0.00 > 0.13 | 0.0 > 0.0 | 0.92 > 0.97 | foes_left 5.3 > 3.0; followers_left 12.0 > 12.0; king_arrived 1.0 > 1.0 |

The cost in `big_battle` (200 troops, the game thread, headless, a fixed 30 fps step; the machine was shared with other
agents' builds, so read the pairs, not the absolute numbers):

- before: auto-combat 0.483 ms a look (0.060 ms a frame), battle tick 0.148 ms a frame, steering 0.059 ms a frame, whole frame 6.00 ms
- after: auto-combat 0.405 ms a look (0.051 ms a frame), battle tick 0.120 ms a frame, steering 0.042 ms a frame, whole frame 4.07 ms


### Round 2: the archers (one of three kept)

**Found.** With the even spread of targets (2026-11-30) a body of archers gives every foe in reach one arrow: in
`swords_v_archers` twelve archers fell to ten swordsmen having killed fewer than two. And archers spend 4 to 26% of a
mixed fight with a blade at their side (S9). Three rules were tried, each switched on for **one side only** in the
same battle (`vl.Troop.<rule> 2` / `3`), six repeats each, so that a rule shows as that side doing better:

| Rule tried | What it does | `mixed_meet`, left (t0 v t1): neither / t0 only / t1 only | Verdict |
|---|---|---|---|
| In reach first | An archer takes the foes her bow reaches before any she would have to walk to. | 2.3 v 1.3 / 2.3 v 2.2 / 3.3 v 2.3 | **Dropped.** No effect: archers walked 14.3 m a fight without it and 14.4 m with it (the walk into range, nothing more), the same damage. |
| Step back | An archer struck by a blade steps 7.5 m behind her nearest swordsman (the enemy commander's own micro). | 2.3 v 1.3 / 1.7 v 2.7 / 3.3 v 1.3 | **Dropped.** The side that had it did worse both ways round: she runs instead of shooting, the blade follows, and every swordsman of hers is already busy. |
| Focus with an overkill limit | Friends already on a foe only count against him once they are enough to fell him with a shot each (his health over the arrow: seven for a fresh swordsman, four for an archer). | 0.8 v 4.0 / 2.8 v 0.8 / 0.0 v 3.0 | **Kept** (`vl.Troop.BowFocus`). |

**Focus, in numbers** (the side that had it, against the same battle without):

| Scenario | Archers' damage to troops | Foes fallen in the first 12 s | Outcome |
|---|---|---|---|
| `mixed_meet`, team 0 | 2320 > 2627 | 7.5 > 8.7 | 0.8 v 4.0 left > 2.8 v 0.8 |
| `mixed_meet`, team 1 | 2493 > 2660 | 8.3 > 9.2 | 0.8 v 4.0 > 0.0 v 3.0 (unchanged) |
| `big_battle`, team 0 | 12313 > 12660 | 8.5 > 9.8 | 4.2 v 13.0 > 7.0 v 8.3 |
| `big_battle`, team 1 | 12780 > 12993 | 8.0 > 9.0 | 4.2 v 13.0 > 3.0 v 11.0 (unchanged) |
| `siege_defended`, the defenders' 4 archers | 720 > 967 | first attacker falls at 21.1 s > 16.5 s | attackers left 11.7 > 8.3 of 16 |
| `swords_v_archers`, the 12 archers | 1967 > 1947 | 1.7 > 1.5 | swordsmen left 8.3 > 8.5 of 10 (no help: the blades are on them after one volley) |

The side with focus dealt more with its arrows and felled its first foes sooner in every mixed fight, and never did
worse. It does not rescue archers caught alone by swordsmen: that is still the swordsmen's fight (as the balance of
2026-11-22 meant it), and the archers' place is behind blades.

**What changed in play:** a group of archers now shoots its nearest foe until enough arrows are on him to kill him,
then the next nearest, where each archer used to take a different man. Blades keep the even spread. An attack order
(focus fire by hand) is untouched.

### Round 3: loose ends, and where it stopped

- **Running home under fire: tried, dropped.** A troop called off at its leash walks home with the archers it chased
  shooting it in the back. Making it run when struck in the last 3 s changed nothing in `chase_bait` over six
  repeats each way (7.8 of 8 left and 76% health walking, 7.7 and 76% running): the archers keep pace and shoot on
  the move. Not kept.
- **A platoon's regroup moves the post** (kept; a correction to round 1). A platoon member that the cohesion rule
  walks back to the platoon's body kept its old post. With round 1's walk home it would have gone back out to it and
  been fetched again. Its post is now with the body (`UVLBattle::TickCohesion`).
- **The side that wins the big battle is the ground, not the team.** Team 1 won `big_battle` in every batch, which
  looked like a side bias (the joining player is team 1). With the ends of the field swapped (`big_battle_swapped`) and the old rules, the east end won
  again whoever stood there: 0.0 v 18.3 left with team 1 in the east, 16.3 v 0.0 with team 0 in the east. The east
  end is about a metre higher. With the shipped rules team 0 won from either end in three repeats each (12.7 v 8.3,
  14.3 v 4.0); a hundred a side is too chaotic for three repeats to say more than "no steady edge for a team".
- **Enemy commanders, old rules against new.** Four Hard against Hard matches on Realm v2, 30 minutes each, two with
  every switch off and two as shipped: attacks 3 + 7 and 4 + 4 before, 9 + 4 and 5 + 6 after; troops lost 56 / 45
  and 48 / 67 before, 48 / 53 and 61 / 61 after; all four drawn on time, as Hard against Hard has since the balance
  runs. The commander's squads are not upset by the new post and walk-home rules.

Rounds 2 and 3 moved the scenario table little beyond round 1 (below), and the ideas left need a design call rather
than a tuning pass (see *Still imperfect*), so the loop stops here.

### First round against the last

All 24 scenarios, the rules of before 2026-12-10 (every switch at 0) against the shipped ones, three repeats each.

| scenario | time s | t0 left | t1 left | t0 idle% | t1 idle% | t0 watch% | t0 sw/u | t0 a-melee% | ok | its own numbers |
|---|---|---|---|---|---|---|---|---|---|---|
| `melee_line` | 17 > 17 | 2.0 > 3.3 | 4.3 > 6.7 | 2.8 > 2.6 | 2.7 > 3.0 | 2.2 > 1.7 | 0.00 > 0.00 | - > - | - > - |  |
| `mixed_meet` | 24 > 28 | 0.0 > 0.0 | 5.7 > 3.3 | 1.7 > 1.7 | 1.4 > 1.5 | 1.5 > 1.4 | 0.40 > 0.27 | 10.8 > 0.8 | - > - |  |
| `swords_v_archers` | 13 > 13 | 8.3 > 7.7 | 0.0 > 0.0 | 3.0 > 3.0 | 7.3 > 7.6 | 2.6 > 2.6 | 0.00 > 0.00 | - > - | - > - |  |
| `amove_mixed` | 36 > 37 | 15.0 > 14.3 | 0.0 > 0.0 | 0.8 > 0.9 | 1.5 > 1.3 | 0.0 > 0.0 | 0.00 > 0.00 | 3.1 > 0.8 | 1.00 > 1.00 | foes_left 0.0 > 0.0 |
| `move_past_archers` | 41 > 45 | 3.0 > 1.0 | 1.0 > 0.7 | 0.7 > 0.9 | 3.7 > 3.3 | 0.5 > 0.6 | 0.72 > 0.61 | - > - | 1.00 > 1.00 | left 3.0 > 1.0; reached 0.8 > 0.6 |
| `move_ends_in_range` | 44 > 39 | 5.7 > 6.7 | 0.7 > 0.0 | 0.4 > 0.3 | 3.3 > 3.6 | 0.1 > 0.1 | 0.17 > 0.17 | 0.0 > 0.0 | 0.67 > 1.00 | first_blow_s 12.0 > 12.2 |
| `focus_one` | 21 > 22 | 7.3 > 7.7 | 0.0 > 0.0 | 3.4 > 3.7 | 2.0 > 1.6 | 0.0 > 0.0 | 0.00 > 0.00 | - > - | 1.00 > 1.00 | target_fell_s 10.0 > 10.2 |
| `chase_bait` | 48 > 45 | 8.0 > 7.7 | 0.3 > 0.7 | 1.2 > 1.1 | 3.9 > 3.1 | 3.8 > 0.5 | 0.00 > 0.08 | - > - | 0.00 > 1.00 | chased_m 109.6 > 100.9; end_from_post_m 44.8 > 0.1; left 8.0 > 7.7 |
| `help_neighbour` | 15 > 15 | 12.0 > 12.0 | 0.0 > 0.0 | 1.1 > 1.3 | 5.5 > 5.5 | 45.8 > 46.0 | 0.00 > 0.00 | - > - | 1.00 > 1.00 | neighbours_first_blow_s 7.8 > 7.8; neighbours_moved_s 2.0 > 1.9 |
| `hold_ground` | 28 > 29 | 6.7 > 5.0 | 0.0 > 0.0 | 3.0 > 3.3 | 3.8 > 3.4 | 9.5 > 9.6 | 0.25 > 0.11 | 20.9 > 15.8 | 1.00 > 1.00 | archers_moved_m 0.0 > 0.0; blades_moved_m 12.5 > 13.5 |
| `defensive_post` | 39 > 37 | 2.7 > 3.7 | 0.0 > 0.0 | 1.9 > 1.5 | 2.2 > 2.5 | 1.9 > 1.9 | 0.00 > 0.00 | - > - | 1.00 > 1.00 | end_from_post_m 0.2 > 0.1; foes_left 0.0 > 0.0; furthest_m 20.1 > 20.4; left 2.7 > 3.7 |
| `queue_after_fight` | 35 > 35 | 9.0 > 9.0 | 0.0 > 0.0 | 0.4 > 0.3 | 3.6 > 4.3 | 1.3 > 0.8 | 0.50 > 0.53 | - > - | 1.00 > 1.00 | arrived 0.9 > 0.9; foes_left 0.0 > 0.0 |
| `attack_unit_through` | 26 > 26 | 9.7 > 10.0 | 0.0 > 0.0 | 2.9 > 2.7 | 3.6 > 3.2 | 1.2 > 0.9 | 1.00 > 1.00 | - > - | 1.00 > 1.00 | left 9.7 > 10.0; target_fell_s 9.7 > 9.5 |
| `outranged` | 13 > 13 | 12.0 > 12.0 | 0.0 > 0.0 | 1.6 > 1.5 | 100.0 > 100.0 | 0.0 > 0.0 | 0.00 > 0.00 | 0.0 > 0.0 | 1.00 > 1.00 | first_blow_s 10.6 > 10.7; left 12.0 > 12.0 |
| `retreat_archers` | 28 > 28 | 8.0 > 7.3 | 0.0 > 0.3 | 2.4 > 2.5 | 1.1 > 0.6 | 0.9 > 1.2 | 0.67 > 0.62 | 8.1 > 11.5 | 1.00 > 1.00 | first_there_s 13.2 > 13.2; foes_left 0.0 > 0.3; left 8.0 > 7.3 |
| `amove_then_attacked` | 91 > 71 | 0.0 > 10.0 | 4.0 > 0.0 | 11.8 > 0.8 | 1.3 > 2.4 | 23.4 > 0.6 | 0.33 > 0.20 | - > - | 0.00 > 1.00 | answered_after_s 0.1 > 0.2; late_foes_left 4.0 > 0.0; left 0.0 > 10.0 |
| `siege_defended` | 39 > 39 | 12.0 > 7.7 | 0.0 > 0.0 | 3.1 > 3.3 | 3.4 > 2.9 | 0.6 > 0.7 | 2.23 > 2.10 | 4.5 > 14.7 | 1.00 > 1.00 | dealt_to_troops 2373.3 > 2331.0; foes_left 0.0 > 0.0; left 12.0 > 7.7; razed_s 13.1 > 14.5 |
| `siege_shot` | 36 > 37 | 9.0 > 9.0 | 0.0 > 0.0 | 3.2 > 3.2 | 26.2 > 24.5 | 0.0 > 0.0 | 2.40 > 2.40 | - > - | 1.00 > 1.00 | foes_left 0.0 > 0.0; left 9.0 > 9.0; razed_s 10.5 > 10.6 |
| `tower_idle` | 30 > 29 | 6.0 > 6.3 | - > - | 3.2 > 3.1 | - > - | 0.0 > 0.0 | 0.00 > 0.00 | - > - | 1.00 > 1.00 | hits_taken 18.3 > 17.3; left 6.0 > 6.3; razed_s 22.0 > 21.2 |
| `big_battle` | 34 > 34 | 0.0 > 12.7 | 18.3 > 8.3 | 1.7 > 1.7 | 1.6 > 1.4 | 0.0 > 0.0 | 0.56 > 0.37 | 10.3 > 4.3 | - > - |  |
| `bridge_cross` | 26 > 26 | 20.0 > 20.0 | - > - | 0.0 > 0.0 | - > - | 0.0 > 0.0 | 0.00 > 0.00 | 0.0 > 0.0 | 1.00 > 1.00 | first_there_s 14.7 > 14.7 |
| `bridge_fight` | 30 > 30 | 19.0 > 18.0 | 0.0 > 0.0 | 2.5 > 2.2 | 3.3 > 3.1 | 0.1 > 0.0 | 0.37 > 0.27 | 4.3 > 3.9 | 1.00 > 1.00 | foes_left 0.0 > 0.0; left 19.0 > 18.0 |
| `big_battle_swapped` | 36 > 35 | 16.3 > 14.3 | 0.0 > 4.0 | 2.0 > 1.5 | 1.9 > 1.6 | 0.0 > 0.0 | 0.42 > 0.43 | 6.7 > 3.6 | - > - |  |
| `followers` | 98 > 55 | 13.0 > 13.0 | 5.3 > 3.0 | 1.6 > 2.8 | 1.5 > 3.6 | 27.1 > 9.6 | 0.00 > 0.03 | 0.0 > 0.0 | 0.92 > 1.00 | foes_left 5.3 > 3.0; followers_left 12.0 > 12.0; king_arrived 1.0 > 1.0 |

What moved, in a line each:

- `amove_then_attacked`: 0 of 10 alive > all 10; idle with a foe in reach 11.8% > 0.8%, watching 23.4% > 0.6%.
- `chase_bait`: 44.8 m from their post at the end > back at it; standing as targets (watch) 3.8% > 0.5%. Over all
  21 runs of it under the new rules: in 2 the archers fell before they could run; in 12 the chase ended at 82 to
  84 m; in 7 the swordsmen caught the archers and, striking them, followed to where they stopped (about 110 m): the
  hard leash's "unless it is at its foe".
- `followers`: watching 27.1% > 9.6%, all orders carried out (0.92 > 1.00).
- `move_ends_in_range`: 2 of 3 runs ended with the archers dead > 3 of 3.
- Archers in the melee (`a-melee%`) fell where both sides now focus: `mixed_meet` 10.8 > 0.8, `big_battle` 10.3 > 4.3.
- `siege_defended`: the attackers lose more (12.0 left > 7.7 of 16) because the defenders' archers now focus; the
  barracks still falls (13.1 s > 14.5 s). `move_past_archers`: for the same reason a plain move through archers
  costs more (3.0 of 12 left > 1.0). Both are the focus rule doing for the other side what it does for yours.
- Unchanged within noise: the mirror fights, `help_neighbour`, `hold_ground`, `defensive_post`,
  `queue_after_fight`, `attack_unit_through`, `outranged`, `tower_idle`, `siege_shot`, both bridge scenarios (20 of
  20 across; the stuck rule of 2026-12-09 fired once a run and recovered).

**The cost** (`big_battle`, 200 troops, the game thread, headless, a fixed 30 fps step; the old rules and the
shipped ones run in turn on one build because other agents' builds share the machine):

| | auto-combat, ms a look (4 a second) | the battle's tick, ms a frame | the whole frame, ms |
|---|---|---|---|
| every switch off, run 1 / run 2 | 0.460 / 0.448 | 0.132 / 0.128 | 4.33 / 4.20 |
| as shipped, run 1 / run 2 | 0.496 / 0.476 | 0.131 / 0.124 | 4.08 / 3.83 |

So the troops' look is about 0.03 ms dearer four times a second, and the battle's tick and the frame are the same.
(The rules of rounds 1 and 2 alone cost about 0.08 ms a look; working a unit's permitted area out once for each
target pick, `UVLBattle::PickFoe`, instead of once a foe weighed, took most of that back.)



## Still imperfect

- **A foe a troop cannot get at or get a line to** (S12). Blades under archers on a ledge, archers facing a foe in a
  hollow: they give up on him for a few seconds and try again; they do not step out of his reach. In `big_battle` one
  spawn place lies in a hollow and the last fight there can drag on.
- **Kiting still costs** (S13). At the hard leash the chase ends and the troops walk home; an archer who follows
  them shoots them in the back until they are inside their area again. The answer is the player's (an archer of his
  own, Hold, or an attack order), as in any game with a leash.
- **Ships and docks were not simulated.** Troops aboard, boarding and landing parties have rules of their own
  (`VLTroopShip*.cpp`) that this pass did not touch or measure.
- **Archers still have no close-quarters answer** (S9). They shoot on with a blade at their side. The step back
  that the enemy commander uses for its own archers made a side do worse when every troop had it.
- **Mixed armies and the two sides.** `Docs/AI/SIDE_BIAS.md` showed no side bias in 243 swordsman fights. The big
  mixed battle here is decided by the ground (round 3), and its repeats are too few to rule out a small edge for a
  team; a study like that one, for mixed armies on level ground, is still to do.
- **Three repeats per scenario.** Enough to see a rule fail every time, not enough to rank two tunings of a mirror
  fight. The one-side-only switches (`vl.Troop.BowFocus 2` / `3`) are the better tool for that.
- **The enemy commander was checked, not tuned.** Its micro (focus fire, its archers' step back, pulling out the
  hurt) is as it was.

