#pragma once

#include "CoreMinimal.h"

class AActor;
class UVLBattle;

/**
 * THE BATTLE SIMULATION RECORDER (a test aid: Tools/combat_sim.py, Docs/AI/TROOP_BEHAVIOUR.md). Runs a script of
 * scenarios in the game itself, on the game's own clock, so that a headless run at a fixed step (-game -nullrhi
 * -benchmark -fps=30, as Tools/aivsai.py's) gives every order at the same moment of every run, and writes for each
 * scenario what every one of its units did four times a second (where it stood, its health, whom it was on, what it
 * was doing) and every blow dealt, to Saved/CombatSim/<name>.json. The numbers (time to kill, damage, idle time with a
 * foe in reach, target switches, distance strayed, time stuck, orders carried out) are worked out by the tool.
 *
 *   vl.Sim <script file>      run it (a path, or a name under Saved/CombatSim/scripts); or -VLSim=<file> on the command line:
 *                             it starts 3 s after the match has
 *   vl.Sim stop               end the run
 *
 * The script, a line each ('#' a comment):
 *   scenario <name> <seconds> [wiped] [dead=<group>] [razed] [quiet] [seed=<n>]
 *                                                                a scenario: it ends after that long, or sooner once a side
 *                                                                of it has nobody left / that group has fallen / a watched
 *                                                                building is razed / nobody has walked or struck for a while;
 *                                                                seed: the random numbers start from it
 *   <t> <directive>                                              at t seconds of the scenario (in the order written)
 *   quit                                                         the game quits once the script is through
 * Directives (G, H: groups, named by the script):
 *   spawn G <Kind> <team> X Y <n> [yaw] [cols]   n troops in rows of cols (5), their middle at X Y
 *   adopt G <display name>                       a unit already in the match (King David) joins group G
 *   order G X Y [run] [queue]                    a right click on the ground (AVLKing::OrderOn: the player's own path)
 *   attack G H [i]                               a right click on a foe: H's member nearest its middle (or its i-th)
 *   attackb G <team> X Y                         a right click on that side's building nearest X Y
 *   needb <team> X Y <kind>                      a finished building of that side there (barracks, tower, farm ...), laid now if none stands
 *   amove G X Y [run] [queue]                    an attack-move (A + click)
 *   hold G | stop G                              the Hold and Stop orders
 *   stance G aggressive|defensive|hold           their stance (the post: where they stand)
 *   form G <shape>                               their formation (smart line column wedge square loose)
 *   platoon G <n>                                they become platoon n
 *   follow G H                                   G follow H's first member (Follow me)
 *   sel G                                        select them (for a console command on "selection")
 *   watch <team> X Y                             that side's building nearest X Y: mended, its health recorded ("razed" looks at it)
 *   cmd <console command>                        any console command
 * Everything a scenario spawned is removed when it ends, and the buildings it watched are mended.
 */
struct SOVEREIGNREALMS_API FVLCombatSim
{
	/** A scenario is being recorded (UVLBattle::Damage tells OnDamage only then). */
	static bool bOn;
	static void OnDamage(const UVLBattle* Battle, const AActor* Target, const AActor* By, float Amount);
	static void Tick(UVLBattle* Battle, float Dt);
};
