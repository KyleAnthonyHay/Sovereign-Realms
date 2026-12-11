#!/usr/bin/env python3
"""Battle simulations for the troops' behaviour (Docs/AI/TROOP_BEHAVIOUR.md). Each scenario is a little battle that
reproduces something players found surprising; the game itself runs it (VLCombatSim.*, `vl.Sim`: orders given on the
game's own clock, every unit recorded four times a second, every blow), headless at a fixed step (the editor's binary,
-game -nullrhi -benchmark -fps=30, as Tools/aivsai.py: a minute of battle in a few seconds), and this tool turns the
records into numbers.

    Tools/.venv/Scripts/python Tools/combat_sim.py list
    Tools/.venv/Scripts/python Tools/combat_sim.py run --tag r0 [--reps 3] [--project <uproject>] [--set cvar=value,...] [scenario ...]
    Tools/.venv/Scripts/python Tools/combat_sim.py report --tag r0 [--against base] [--md]
    Tools/.venv/Scripts/python Tools/combat_sim.py look --tag r0 <scenario> [rep]      (one run, unit by unit)

  run      one game per map, every scenario `reps` times (each repeat with its own random seed, the same seeds for
           every tag, so two tags are compared run for run); results in <project>/Saved/CombatSim/<tag>/
  report   the table of a tag (means over the repeats), or of two tags side by side
  --set    console variables set before the scenarios (vl.Troop.HardLeash=0,vl.Troop.SelfDefence=0: a rule switched off,
           for a before / after with one build)
  --project  another project folder's .uproject (a source copy with its own build: the one under test). Default: this
           checkout's. The game's Saved folder, and so the results, are that project's.

Metrics (per scenario; "t0" the player's side, "t1" the enemy's):
  time       seconds until the scenario's end (a side wiped out, the target razed, or its time limit)
  left       units alive at the end / at the start;   hp: their health left, as a share of the side's at the start
  dealt      damage dealt to troops (to buildings: bld)
  idle%      share of its units' living seconds spent with a foe inside its own weapon's reach and no swing or shot
             (not counted: a unit on a plain move, which is ordered to walk on)
  watch%     share spent standing with no target while a foe is within what it notices (40 m)
  sw/u       target switches away from a foe still alive, per unit
  gang       the most units of one side on one foe at once (mean over the fight)
  stuck      unit-seconds on a walk order without moving and without a foe at hand
  a-melee%   archers' share of time with a foe's blade within 4 m
  ok         the scenario's own check: orders carried out (a share, 1 = all), see each scenario
A measure, not a pass/fail test. Thermal: stops at C:\\Dev\\ThermalWatchdog\\OVERHEAT.flag.
"""
import collections
import json
import math
import os
import shutil
import statistics
import subprocess
import sys
import time

import vl_env

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FLAG = r"C:\Dev\ThermalWatchdog\OVERHEAT.flag"

# Realm v2's south-east pocket (open, level ground: the duels' and the troop probe's)
FX, FY = 12400.0, 18800.0

# the plateau north of it (level, 80 m x 50 m): an enemy barracks for the sieges; a watch tower far to the south
BX, BY = 18500.0, 26000.0
TX, TY = 12400.0, 10800.0

F_ORDER, F_AMOVE, F_MOVEORDER, F_AUTO, F_HOLD, F_GARRISON, F_SAVEDWALK, F_SAVEDATTACK, F_RETURNING, F_MARCH, F_APPROACH, F_FOLLOW, F_ATTACKING, F_DEFENSIVE, F_DEAD = (1 << i for i in range(15))
MELEE = ("Swordsman", "King")
REACH = {"Swordsman": 260.0, "King": 260.0, "Archer": 3120.0, "Jonathan": 3120.0, "Spy": 3120.0, "Catapult": 5000.0}
ATTACK_WINDOW = {"Swordsman": 1.8, "King": 1.8, "Archer": 4.4, "Jonathan": 4.4, "Spy": 4.4, "Catapult": 10.5}
NOTICE = 4000.0


# ------------------------------------------------------------------------------------------------ the scenarios
# Each: name -> dict(map, seconds, end ("wiped", "dead=<group>", "razed" or ""), lines [(t, directive)], about, check)
# check(run) -> {metric: value}: the scenario's own numbers ("ok": orders carried out, 0..1)

def S(group, kind, team, x, y, n, yaw=None, cols=5):
    return "spawn %s %s %d %.0f %.0f %d %s %d" % (group, kind, team, x, y, n, ("%.0f" % yaw) if yaw is not None else ("0" if team == 0 else "180"), cols)


def near(run, group, x, y, r):
    """The share of a group's starting units that are alive and within r of a point at the end."""
    us = [u for u in run.units if u["group"] == group]
    if not us:
        return 0.0
    last = run.last
    return sum(1 for u in us if u["i"] in last and math.hypot(last[u["i"]][0] - x, last[u["i"]][1] - y) <= r) / len(us)


def reached(run, group, x, y, r):
    """The share of a group's starting units that came within r of a point at some time."""
    us = [u for u in run.units if u["group"] == group]
    return sum(1 for u in us if any(math.hypot(p[0] - x, p[1] - y) <= r for p in run.track.get(u["i"], ()))) / max(len(us), 1)


def left_the_way(run, group, x0, y0, x1, y1, slack=1200.0):
    """The share of a group's units that went more than slack off the straight way while still on their move order (slack: a Line of twelve is 15 m wide)."""
    dx, dy = x1 - x0, y1 - y0
    L = math.hypot(dx, dy) or 1.0
    ids = {u["i"] for u in run.units if u["group"] == group}
    off = set()
    for row in run.rows:
        if row[1] in ids and (row[8] & F_ORDER) and (row[8] & F_MOVEORDER) and abs((row[2] - x0) * dy - (row[3] - y0) * dx) / L > slack:
            off.add(row[1])
    return len(off) / max(len(ids), 1)


def alive_share(run, group):
    us = [u for u in run.units if u["group"] == group]
    return sum(1 for u in us if u["i"] in run.last) / max(len(us), 1)


def max_from_start(run, group):
    """How far the group's units went from where they stood at the start (m): the mean of each one's furthest, and the furthest of all."""
    far = []
    for u in run.units:
        if u["group"] != group or u["i"] not in run.first:
            continue
        x0, y0 = run.first[u["i"]][:2]
        far.append(max(math.hypot(r[0] - x0, r[1] - y0) for r in run.track[u["i"]]) / 100.0)
    return (round(statistics.mean(far), 1), round(max(far), 1)) if far else (0.0, 0.0)


def off_line(run, group, x0, y0, x1, y1):
    """How far the group's units went from the straight way x0 y0 -> x1 y1 (m): mean of each one's furthest, and the furthest."""
    dx, dy = x1 - x0, y1 - y0
    L = math.hypot(dx, dy) or 1.0
    far = []
    for u in run.units:
        if u["group"] != group or u["i"] not in run.track:
            continue
        far.append(max(abs((r[0] - x0) * dy - (r[1] - y0) * dx) / L for r in run.track[u["i"]]) / 100.0)
    return (round(statistics.mean(far), 1), round(max(far), 1)) if far else (0.0, 0.0)


def end_from_start(run, group):
    """How far from where it started each survivor of the group stands at the end (m, mean)."""
    d = [math.hypot(run.last[u["i"]][0] - run.first[u["i"]][0], run.last[u["i"]][1] - run.first[u["i"]][1]) / 100.0
         for u in run.units if u["group"] == group and u["i"] in run.last and u["i"] in run.first]
    return round(statistics.mean(d), 1) if d else 0.0


def first_hit_by(run, group):
    """When the group first dealt damage (s), None if never."""
    ids = {u["i"] for u in run.units if u["group"] == group}
    ts = [d[0] for d in run.damage if d[1] in ids]
    return round(min(ts), 1) if ts else None


def first_hit_on(run, group):
    ids = {u["i"] for u in run.units if u["group"] == group}
    ts = [d[0] for d in run.damage if d[2] in ids]
    return round(min(ts), 1) if ts else None


def response(run, group):
    """Seconds from the first blow the group took to the first blow it dealt (None: it never answered)."""
    a, b = first_hit_on(run, group), None
    if a is None:
        return None
    ids = {u["i"] for u in run.units if u["group"] == group}
    ts = [d[0] for d in run.damage if d[1] in ids and d[0] >= a]
    return round(min(ts) - a, 1) if ts else None


SCEN = collections.OrderedDict()


def scenario(name, about, seconds, end="wiped", map="L_RealmV2"):
    def wrap(fn):
        lines, check = fn()
        SCEN[name] = dict(name=name, about=about, seconds=seconds, end=end, map=map, lines=lines, check=check)
        return fn
    return wrap


@scenario("melee_line", "15 swordsmen v 15, 30 m apart, no orders: bunching, target switches, standing at a foe", 70)
def _():
    return [(0, S("a", "Swordsman", 0, FX - 1500, FY, 15)), (0, S("b", "Swordsman", 1, FX + 1500, FY, 15))], lambda r: {}


@scenario("mixed_meet", "12 swords + 8 archers a side, 36 m apart, no orders: archers in the melee, focus", 90)
def _():
    return [(0, S("a", "Swordsman", 0, FX - 1800, FY, 12)), (0, S("aa", "Archer", 0, FX - 2500, FY, 8)),
            (0, S("b", "Swordsman", 1, FX + 1800, FY, 12)), (0, S("ba", "Archer", 1, FX + 2500, FY, 8))], lambda r: {}


@scenario("swords_v_archers", "10 swordsmen v 12 archers, 30 m apart, no orders: archers' focus and overkill, no step back", 60)
def _():
    return [(0, S("a", "Swordsman", 0, FX - 1500, FY, 10)), (0, S("b", "Archer", 1, FX + 1500, FY, 12))], lambda r: {}


@scenario("amove_mixed", "12 swords + 8 archers attack-move through 10 swords + 6 archers standing 60 m off: do they fight, then walk on to the goal", 120, end="quiet")
def _():
    gx = FX + 5000

    def check(r):
        return {"ok": near(r, "a", gx, FY, 1500) / max(alive_share(r, "a"), 1e-6) if not r.alive_team(1) and alive_share(r, "a") else 0.0, "foes_left": r.alive_team(1)}
    return [(0, S("a", "Swordsman", 0, FX - 3000, FY, 12)), (0, S("a", "Archer", 0, FX - 3600, FY, 8)),
            (0, S("b", "Swordsman", 1, FX + 3000, FY, 10)), (0, S("b", "Archer", 1, FX + 3700, FY, 6)),
            (1.0, "form a smart"), (1.5, "amove a %.0f %.0f" % (gx, FY))], check


@scenario("move_past_archers", "12 swordsmen on a plain move past 8 holding archers 22 m off their way: the move is obeyed (nobody leaves the way), those who live arrive", 60, end="quiet")
def _():
    x0, y0, x1 = FX - 3500, FY - 1200, FX + 3500

    def check(r):
        return {"ok": 1.0 - left_the_way(r, "a", x0, y0, x1, y0), "reached": reached(r, "a", x1, y0, 900), "left": r.alive_team(0)}
    return [(0, S("a", "Swordsman", 0, x0, y0, 12)), (0, S("b", "Archer", 1, FX, FY + 1100, 8)), (0, "hold b"),
            (1.0, "form a line"), (1.5, "order a %.0f %.0f" % (x1, y0))], check


@scenario("move_ends_in_range", "8 swordsmen + 4 archers ordered to a point 20 m from 6 holding enemy archers: once there, do they answer", 60, end="dead=b")
def _():
    def check(r):
        t = first_hit_by(r, "a")
        return {"ok": 1.0 if not r.alive_group("b") else 0.0, "first_blow_s": t}
    return [(0, S("a", "Swordsman", 0, FX - 4500, FY, 8)), (0, S("a", "Archer", 0, FX - 5000, FY, 4)),
            (0, S("b", "Archer", 1, FX + 1500, FY, 6)), (0, "hold b"), (1.0, "order a %.0f %.0f" % (FX - 500, FY))], check


@scenario("focus_one", "10 swordsmen ordered onto one of 8 idle enemy swordsmen 55 m off: he falls, then they take the rest", 80)
def _():
    def check(r):
        tgt = [e for e in r.events if e[1].startswith("target ")]
        i = int(tgt[0][1].split()[1]) if tgt else -1
        died = r.died.get(i)
        return {"ok": 1.0 if died is not None else 0.0, "target_fell_s": died}
    return [(0, S("a", "Swordsman", 0, FX - 2200, FY, 10)), (0, S("b", "Swordsman", 1, FX + 3300, FY, 8)), (1.5, "attack a b")], check


@scenario("chase_bait", "8 idle aggressive swordsmen; 2 enemy archers shoot them from 28 m, then run off 110 m shooting: the chase ends (75 m at most), nobody is left standing as a target, they end at their post", 110, end="quiet")
def _():
    def check(r):
        mean, far = max_from_start(r, "a")
        back = end_from_start(r, "a")
        # (back at their post; or they never left their area: both archers fell before they ran, and an Aggressive troop stays where its fight ended inside it)
        return {"ok": 1.0 if back < 8.0 or far <= 52.0 else 0.0, "chased_m": far, "end_from_post_m": back, "left": r.alive_team(0)}
    return [(0, S("a", "Swordsman", 0, FX - 3000, FY, 8)), (0, S("b", "Archer", 1, FX - 200, FY, 2)),
            (5.0, "order b %.0f %.0f run" % (FX + 8000, FY))], check


@scenario("help_neighbour", "6 swordsmen shot by 6 holding archers 30 m off; 6 more swordsmen stand 12 m behind them (43 m from the archers): do the neighbours help", 60, end="dead=b")
def _():
    def check(r):
        t = first_hit_by(r, "n")
        ids = {u["i"] for u in r.units if u["group"] == "n"}
        t_move = min((row[0] for row in r.rows if row[1] in ids and row[6] > 60), default=None)
        return {"ok": 1.0 if t is not None else 0.0, "neighbours_moved_s": t_move, "neighbours_first_blow_s": t}
    return [(0, S("a", "Swordsman", 0, FX - 1500, FY, 6, cols=6)), (0, S("n", "Swordsman", 0, FX - 2800, FY, 6, cols=6)),
            (0, "stance a hold"), (0, S("b", "Archer", 1, FX + 1500, FY, 6, cols=6)), (0, "hold b")], check


@scenario("hold_ground", "6 swordsmen + 6 archers on Hold ground; 10 enemy swordsmen attack-move into them from 60 m: the archers stay put, the blades keep within 17 m", 80)
def _():
    def check(r):
        am, af = max_from_start(r, "aa")
        sm, sf = max_from_start(r, "a")
        return {"ok": 1.0 if af <= 2.5 and sf <= 20.0 else 0.0, "archers_moved_m": af, "blades_moved_m": sf}
    return [(0, S("a", "Swordsman", 0, FX - 1500, FY, 6, cols=6)), (0, S("aa", "Archer", 0, FX - 2100, FY, 6, cols=6)),
            (0.2, "hold a"), (0.2, "hold aa"), (0, S("b", "Swordsman", 1, FX + 4500, FY, 10)), (1.5, "amove b %.0f %.0f" % (FX - 5000, FY))], check


@scenario("defensive_post", "8 Defensive swordsmen; 8 enemy swordsmen attack-move past 25 m to their side: they keep inside their guard area (34.6 m) and the survivors end back at their post", 100, end="quiet")
def _():
    def check(r):
        back = end_from_start(r, "a")
        mean, far = max_from_start(r, "a")
        return {"ok": 1.0 if back < 3.0 and far <= 38.0 else 0.0, "end_from_post_m": back, "furthest_m": far, "left": r.alive_team(0), "foes_left": r.alive_team(1)}
    return [(0, S("a", "Swordsman", 0, FX - 1500, FY, 8)), (0.2, "stance a defensive"),
            (0, S("b", "Swordsman", 1, FX + 4500, FY + 2500, 8)), (1.5, "amove b %.0f %.0f" % (FX - 6000, FY + 2500))], check


@scenario("queue_after_fight", "10 swordsmen: attack-move to A (6 foes on the way), Shift: walk to B. After the fight they must go on to B", 120, end="quiet")
def _():
    bx, by = FX + 3500, FY + 3000

    def check(r):
        return {"ok": near(r, "a", bx, by, 1200) / max(alive_share(r, "a"), 1e-6) if alive_share(r, "a") else 0.0, "arrived": near(r, "a", bx, by, 1200), "foes_left": r.alive_team(1)}
    return [(0, S("a", "Swordsman", 0, FX - 3500, FY, 10)), (0, S("b", "Swordsman", 1, FX + 500, FY, 6)),
            (1.0, "amove a %.0f %.0f" % (FX + 3500, FY)), (1.3, "order a %.0f %.0f queue" % (bx, by))], check


@scenario("attack_unit_through", "10 swordsmen ordered onto an enemy archer 70 m off, 6 enemy swordsmen in between who fall on them: the order is obeyed; what it costs", 80, end="quiet")
def _():
    def check(r):
        tgt = [e for e in r.events if e[1].startswith("target ")]
        i = int(tgt[0][1].split()[1]) if tgt else -1
        died = r.died.get(i)
        return {"ok": 1.0 if died is not None else 0.0, "target_fell_s": died, "left": r.alive_team(0)}
    return [(0, S("a", "Swordsman", 0, FX - 3500, FY, 10)), (0, S("b", "Swordsman", 1, FX, FY, 6)), (0, S("t", "Archer", 1, FX + 3500, FY, 1)),
            (0, "hold t"), (1.5, "attack a t")], check


@scenario("outranged", "8 swordsmen + 4 archers idle, an enemy catapult stones them from 48 m (beyond what they notice): do they react at all", 70, end="dead=c")
def _():
    def check(r):
        return {"ok": 1.0 if not r.alive_group("c") else 0.0, "first_blow_s": first_hit_by(r, "a"), "left": r.alive_team(0)}
    return [(0, S("a", "Swordsman", 0, FX - 2400, FY, 8)), (0, S("a", "Archer", 0, FX - 2900, FY, 4)), (0, S("c", "Catapult", 1, FX + 2400, FY, 1))], check


@scenario("retreat_archers", "8 archers, 6 enemy swordsmen charging from 25 m: ordered away 60 m (a plain move). Do they get away, and how fast", 60, end="quiet")
def _():
    gx = FX - 3300

    def check(r):
        ids = {u["i"] for u in r.units if u["group"] == "a"}
        ts = [p[2] for i in ids for p in r.track.get(i, ()) if math.hypot(p[0] - gx, p[1] - FY) <= 900]
        return {"ok": reached(r, "a", gx, FY, 900), "first_there_s": round(min(ts), 1) if ts else None, "left": r.alive_team(0), "foes_left": r.alive_team(1)}
    return [(0, S("a", "Archer", 0, FX + 2700, FY, 8)), (0, S("b", "Swordsman", 1, FX + 5200, FY, 6)), (1.0, "order a %.0f %.0f" % (gx, FY))], check


@scenario("amove_then_attacked", "10 swordsmen attack-move 77 m, with a fight after 20 m; 15 s after they arrive 5 enemy swordsmen fall on them: they must fight (their post is where the order ended)", 110, end="quiet")
def _():
    gx = FX + 4400

    def check(r):
        c = {u["i"] for u in r.units if u["group"] == "c"}
        a = {u["i"] for u in r.units if u["group"] == "a"}
        t_c = min((d[0] for d in r.damage if d[1] in c), default=None)
        t_a = min((d[0] for d in r.damage if d[1] in a and d[2] in c), default=None)
        return {"ok": 1.0 if r.alive_group("c") == 0 and t_c is not None and t_a is not None and t_a - t_c < 6.0 else 0.0,
                "answered_after_s": round(t_a - t_c, 1) if t_a is not None and t_c is not None else None, "left": r.alive_group("a"), "late_foes_left": r.alive_group("c")}
    return [(0, S("a", "Swordsman", 0, FX - 3300, FY, 10)), (0, S("b", "Swordsman", 1, FX - 900, FY, 4)), (1.0, "amove a %.0f %.0f" % (gx, FY)),
            (55, S("c", "Swordsman", 1, gx, FY + 2300, 5, yaw=-90)), (56, "amove c %.0f %.0f" % (gx, FY - 3000))], check


# (the barracks may have been razed by the scenario before: laid again, tried three times while the rubble clears)
SITE = [(0, "needb 1 %.0f %.0f barracks" % (BX, BY)), (4, "needb 1 %.0f %.0f barracks" % (BX, BY)), (8, "needb 1 %.0f %.0f barracks" % (BX, BY)), (8.8, "watch 1 %.0f %.0f" % (BX, BY))]


@scenario("siege_defended", "10 swordsmen + 6 archers ordered onto an enemy barracks; 6 enemy swordsmen + 4 archers stand before it: the order is kept (the barracks falls) and they still defend themselves", 150, end="quiet")
def _():
    def check(r):
        razed = next((t - 11.0 for t, us, w in r.samples if t > 9.5 and w and w[0] <= 0), None)
        ids = {u["i"] for u in r.units if u["team"] == 0}
        to_units = sum(d[3] for d in r.damage if d[1] in ids and isinstance(d[2], int))
        return {"ok": 1.0 if razed is not None else 0.0, "razed_s": razed, "left": r.alive_team(0), "foes_left": r.alive_team(1), "dealt_to_troops": to_units}
    return SITE + [(9, S("a", "Swordsman", 0, BX - 5000, BY, 10)), (9, S("a", "Archer", 0, BX - 5600, BY, 6)),
                   (9, S("d", "Swordsman", 1, BX - 1400, BY, 6, cols=6)), (9, S("d", "Archer", 1, BX - 900, BY + 900, 4, cols=4)), (9.2, "stance d defensive"),
                   (10.5, "form a smart"), (11, "attackb a 1 %.0f %.0f" % (BX, BY))], check


@scenario("siege_shot", "10 swordsmen ordered onto an enemy barracks while 6 holding enemy archers shoot them from 20 m: they keep at the walls (the order), then take the archers", 120, end="quiet")
def _():
    def check(r):
        razed = next((t - 11.0 for t, us, w in r.samples if t > 9.5 and w and w[0] <= 0), None)
        return {"ok": 1.0 if razed is not None and not r.alive_team(1) else 0.0, "razed_s": razed, "left": r.alive_team(0), "foes_left": r.alive_team(1)}
    return SITE + [(9, S("a", "Swordsman", 0, BX - 5000, BY, 10)), (9, S("d", "Archer", 1, BX - 600, BY - 2000, 6, cols=6)), (9.2, "hold d"),
                   (11, "attackb a 1 %.0f %.0f" % (BX, BY))], check


@scenario("tower_idle", "8 idle swordsmen stand 43 m from an enemy watch tower, inside its reach and beyond what they notice: they must not just stand and die", 70, end="quiet")
def _():
    def check(r):
        razed = next((t for t, us, w in r.samples if w and w[0] <= 0), None)
        hits = sum(1 for d in r.damage if isinstance(d[2], int))
        return {"ok": 1.0 if razed is not None or r.alive_team(0) == 8 else 0.0, "razed_s": razed, "left": r.alive_team(0), "hits_taken": hits}
    return [(0, "needb 1 %.0f %.0f tower" % (TX, TY)), (4, "needb 1 %.0f %.0f tower" % (TX, TY)), (6, "watch 1 %.0f %.0f" % (TX, TY)),
            (6, S("a", "Swordsman", 0, TX, TY + 4350, 8, yaw=-90, cols=8))], check


@scenario("big_battle", "100 v 100 (60 swords + 40 archers a side): both attack-move into each other. The cost of the troops' thinking", 150)
def _():
    lines = []
    cx = FX + 600       # (6 m east of the field's middle: a spawn place at its west edge lies in a 2 m hollow)
    for team, sx in ((0, -1), (1, 1)):
        g = "a" if team == 0 else "b"
        for k in range(3):
            lines.append((0, S(g, "Swordsman", team, cx + sx * 2600, FY + (k - 1) * 1500, 20, cols=10)))
        for k in range(2):
            lines.append((0, S(g, "Archer", team, cx + sx * 3300, FY + (k - 0.5) * 2000, 20, cols=10)))
    lines += [(1.5, "amove a %.0f %.0f" % (cx + 4000, FY)), (1.5, "amove b %.0f %.0f" % (cx - 4000, FY))]
    return lines, lambda r: {}


# two bridges in a row over the river west of the field (Realm v2: SM_Bridge at 6350, 13500 and 4850, 13500)
RX0, RY0, RX1, RY1 = 9500.0, 14500.0, 2800.0, 13500.0


@scenario("bridge_cross", "12 swordsmen + 8 archers on a plain move of 70 m over two bridges in a row: all arrive, nobody stuck", 120, end="quiet")
def _():
    def check(r):
        return {"ok": reached(r, "a", RX1, RY1, 1500), "first_there_s": min((p[2] for u in r.units for p in r.track.get(u["i"], ()) if math.hypot(p[0] - RX1, p[1] - RY1) <= 1500), default=None)}
    return [(0, S("a", "Swordsman", 0, RX0, RY0, 12)), (0, S("a", "Archer", 0, RX0 + 600, RY0, 8)), (1.0, "form a smart"), (1.5, "order a %.0f %.0f" % (RX1, RY1))], check


@scenario("bridge_fight", "the same 20 attack-move over the bridges; 6 enemy swordsmen + 4 archers hold the far bank: they fight in the narrow way, then arrive", 150, end="quiet")
def _():
    def check(r):
        return {"ok": near(r, "a", RX1, RY1, 1800) / max(alive_share(r, "a"), 1e-6) if alive_share(r, "a") and not r.alive_team(1) else 0.0, "left": r.alive_team(0), "foes_left": r.alive_team(1)}
    return [(0, S("a", "Swordsman", 0, RX0, RY0, 12)), (0, S("a", "Archer", 0, RX0 + 600, RY0, 8)),
            (0, S("b", "Swordsman", 1, RX1 + 800, RY1, 6, cols=3)), (0, S("b", "Archer", 1, RX1 + 200, RY1, 4, cols=2)), (0.2, "hold b"),
            (1.0, "form a smart"), (1.5, "amove a %.0f %.0f" % (RX1, RY1))], check


@scenario("big_battle_swapped", "the same 100 v 100 with the sides swapped (team 0 in the east): is the winner the side, or the ground", 150)
def _():
    lines = []
    cx = FX + 600
    for team, sx in ((0, 1), (1, -1)):
        g = "a" if team == 0 else "b"
        yaw = 180 if team == 0 else 0
        for k in range(3):
            lines.append((0, S(g, "Swordsman", team, cx + sx * 2600, FY + (k - 1) * 1500, 20, yaw=yaw, cols=10)))
        for k in range(2):
            lines.append((0, S(g, "Archer", team, cx + sx * 3300, FY + (k - 0.5) * 2000, 20, yaw=yaw, cols=10)))
    lines += [(1.5, "amove a %.0f %.0f" % (cx - 4000, FY)), (1.5, "amove b %.0f %.0f" % (cx + 4000, FY))]
    return lines, lambda r: {}


def spread(run, group):
    """The survivors of a group at the end: their middle (x, y) and the furthest of them from it (m)."""
    ps = [run.last[u["i"]] for u in run.units if u["group"] == group and u["i"] in run.last]
    if not ps:
        return (0.0, 0.0), 0.0
    cx, cy = sum(p[0] for p in ps) / len(ps), sum(p[1] for p in ps) / len(ps)
    return (cx, cy), round(max(math.hypot(p[0] - cx, p[1] - cy) for p in ps) / 100.0, 1)


@scenario("reform_hold", "10 swords + 6 archers moved into Smart formation; 6 enemy swordsmen attack-move into them from the side: once the fight is over they re-form at their goal (vl.Formation.Reform)", 110, end="quiet")
def _():
    gx, gy = FX - 1500, FY

    def check(r):
        (cx, cy), far = spread(r, "a")
        off = round(math.hypot(cx - gx, cy - gy) / 100.0, 1)
        # (a Smart formation of 16 is about 6 m from its middle to its corners)
        return {"ok": 1.0 if not r.alive_team(1) and far <= 8.0 and off <= 4.0 else 0.0, "spread_m": far, "middle_from_goal_m": off, "left": r.alive_group("a")}
    return [(0, S("a", "Swordsman", 0, FX - 4000, FY, 10)), (0, S("a", "Archer", 0, FX - 4600, FY, 6)), (0.5, "form a smart"), (1.0, "order a %.0f %.0f" % (gx, gy)),
            (0, S("b", "Swordsman", 1, FX - 1500, FY + 5000, 6)), (0.2, "hold b"), (16.0, "amove b %.0f %.0f" % (FX - 1500, FY - 5000))], check


@scenario("reform_attack", "10 swords + 4 archers in Line ordered onto one of 6 enemy swordsmen 40 m off: once the foes are down the survivors re-form where they stand (vl.Formation.Reform)", 100, end="quiet")
def _():
    def check(r):
        _c, far = spread(r, "a")
        return {"ok": 1.0 if not r.alive_team(1) and far <= 8.0 else 0.0, "spread_m": far, "left": r.alive_group("a")}
    return [(0, S("a", "Swordsman", 0, FX - 2200, FY, 10)), (0, S("a", "Archer", 0, FX - 2800, FY, 4)), (0.5, "form a line"),
            (0, S("b", "Swordsman", 1, FX + 2000, FY, 6)), (0.2, "hold b"), (1.5, "attack a b")], check


# (last: King David and his guard stay on the field once it is over)
@scenario("followers", "King David with 8 swordsmen + 4 archers on Follow me walks 90 m past 6 enemy swordsmen 9 m off his way: they fight near him and end with him", 100, end="quiet")
def _():
    gx = FX + 4500

    def check(r):
        king = [u["i"] for u in r.units if u["group"] == "k"]
        if not king or king[0] not in r.last:
            return {"ok": 0.0}
        kx, ky = r.last[king[0]][:2]
        return {"ok": near(r, "f", kx, ky, 1500) / max(alive_share(r, "f"), 1e-6) if alive_share(r, "f") else 0.0,
                "king_arrived": 1.0 if math.hypot(kx - gx, ky - FY) < 600 else 0.0, "followers_left": r.alive_group("f"), "foes_left": r.alive_team(1)}
    return [(0, "cmd vl.Teleport %.0f %.0f" % (FX - 4500, FY)), (0.2, "adopt k King David"), (0.2, S("f", "Swordsman", 0, FX - 4800, FY, 8)), (0.2, S("f", "Archer", 0, FX - 5200, FY, 4)),
            (0.5, "follow f k"), (0.5, S("b", "Swordsman", 1, FX, FY + 900, 6)), (0.6, "hold b"), (3.0, "order k %.0f %.0f" % (gx, FY))], check


# ------------------------------------------------------------------------------------------------ a record

class Run:
    def __init__(self, path):
        with open(path, encoding="utf-8") as f:
            d = json.load(f)
        self.d = d
        self.name = d["name"]
        self.seconds = d["seconds"]
        self.limit = d["limit"]
        self.units = d["units"]
        self.kind = {u["i"]: u["kind"] for u in self.units}
        self.team = {u["i"]: u["team"] for u in self.units}
        self.events = d["events"]
        self.damage = d["damage"]
        self.perf = d["perf"]
        self.watch = d["watch"]
        self.samples = d["samples"]
        # rows: (t, i, x, y, z, hp, speed, target, flags, since, to_target); track: i -> [(x, y, t)]; died: i -> t
        self.rows = []
        self.track = collections.defaultdict(list)
        self.died = {}
        self.first = {}
        self.last = {}
        for t, us, _w in self.samples:
            for u in us:
                i = u[0]
                if u[7] & F_DEAD:
                    self.died.setdefault(i, t)
                    continue
                self.rows.append((t, i, u[1], u[2], u[3], u[4], u[5], u[6], u[7], u[8], u[9]))
                self.track[i].append((u[1], u[2], t))
                self.first.setdefault(i, (u[1], u[2]))
        end_alive = {u[0] for u in self.samples[-1][1] if not (u[7] & F_DEAD)} if self.samples else set()
        for i in end_alive:
            self.last[i] = self.track[i][-1][:2]
        for i in self.kind:
            if i not in end_alive and i not in self.died and i in self.track:
                self.died[i] = self.track[i][-1][2]

    def alive_team(self, team):
        return sum(1 for i in self.last if self.team[i] == team)

    def alive_group(self, group):
        return sum(1 for u in self.units if u["group"] == group and u["i"] in self.last)

    def metrics(self):
        m = {"time": round(self.seconds, 1), "ended": self.seconds < self.limit - 0.5}
        by_t = collections.defaultdict(list)
        for row in self.rows:
            by_t[row[0]].append(row)
        hp0 = collections.Counter()
        for u in self.units:
            hp0[u["team"]] += u["maxhp"]
        acc = {t: collections.Counter() for t in (0, 1)}
        gang = {0: [], 1: []}
        switches = collections.Counter()
        prev_target = {}
        stuck_run = collections.Counter()
        stuck_max = collections.Counter()
        for t in sorted(by_t):
            rows = by_t[t]
            pos = {r[1]: (r[2], r[3]) for r in rows}
            alive = set(pos)
            foes = {tm: [(pos[i], self.kind[i]) for i in alive if self.team[i] != tm] for tm in (0, 1)}
            on = {0: collections.Counter(), 1: collections.Counter()}
            for (_t, i, x, y, z, hp, speed, target, flags, since, td) in rows:
                tm = self.team[i]
                if tm not in (0, 1):
                    continue
                k = self.kind[i]
                a = acc[tm]
                a["n"] += 1
                nearest = min((math.hypot(p[0] - x, p[1] - y) for p, _k in foes[tm]), default=1e9)
                nearest_blade = min((math.hypot(p[0] - x, p[1] - y) for p, kk in foes[tm] if kk in MELEE), default=1e9)
                attacking = since <= ATTACK_WINDOW.get(k, 2.0)
                obeying = (flags & F_MOVEORDER) and (flags & F_ORDER)
                in_reach = nearest <= REACH.get(k, 260.0) or (isinstance(target, str) and target.startswith("B:") and td <= REACH.get(k, 260.0) + 150)
                if attacking:
                    a["attacking"] += 1
                elif speed > 60:
                    a["moving"] += 1
                if not attacking and in_reach and not obeying:
                    a["idle"] += 1
                if not attacking and speed <= 60 and not (flags & F_ORDER) and target is None and nearest <= NOTICE:
                    a["watch"] += 1
                if k not in MELEE:
                    a["archer_n"] += 1
                    if nearest_blade <= 400:
                        a["archer_melee"] += 1
                if k in MELEE and isinstance(target, int) and not attacking and speed <= 60 and 260 < td <= 600:
                    a["behind"] += 1
                if (flags & F_ORDER) and speed < 20 and since > 2.0 and nearest > 300:
                    a["stuck"] += 1
                    stuck_run[i] += 1
                    stuck_max[i] = max(stuck_max[i], stuck_run[i])
                else:
                    stuck_run[i] = 0
                if isinstance(target, int):
                    on[tm][target] += 1
                p = prev_target.get(i)
                if p is not None and target is not None and target != p and (not isinstance(p, int) or p in alive):
                    switches[i] += 1
                if target is not None:
                    prev_target[i] = target
            for tm in (0, 1):
                if on[tm]:
                    gang[tm].append(max(on[tm].values()))
        dealt = collections.Counter()
        bld = collections.Counter()
        for (t, by, to, amount) in self.damage:
            if isinstance(by, int):
                if isinstance(to, int):
                    dealt[self.team[by]] += amount
                else:
                    bld[self.team[by]] += amount
        for tm in (0, 1):
            a = acc[tm]
            n = max(a["n"], 1)
            us = [u for u in self.units if u["team"] == tm]
            if not us:
                continue
            p = "t%d_" % tm
            m[p + "start"] = len(us)
            m[p + "left"] = self.alive_team(tm)
            m[p + "hp"] = round(sum(self.d["samples"][-1][1][j][4] for j in range(len(self.d["samples"][-1][1])) if self.team.get(self.d["samples"][-1][1][j][0]) == tm
                                    and not (self.d["samples"][-1][1][j][7] & F_DEAD)) / max(hp0[tm], 1), 3)
            m[p + "dealt"] = round(dealt[tm])
            m[p + "bld"] = round(bld[tm])
            m[p + "idle"] = round(100.0 * a["idle"] / n, 1)
            m[p + "watch"] = round(100.0 * a["watch"] / n, 1)
            m[p + "attacking"] = round(100.0 * a["attacking"] / n, 1)
            m[p + "moving"] = round(100.0 * a["moving"] / n, 1)
            m[p + "behind"] = round(100.0 * a["behind"] / n, 1)
            m[p + "sw"] = round(sum(switches[u["i"]] for u in us) / len(us), 2)
            m[p + "gang"] = round(statistics.mean(gang[tm]), 1) if gang[tm] else 0
            m[p + "stuck"] = round(a["stuck"] * 0.25, 1)
            m[p + "stuck_longest"] = round(max((stuck_max[u["i"]] for u in us), default=0) * 0.25, 1)
            m[p + "amelee"] = round(100.0 * a["archer_melee"] / a["archer_n"], 1) if a["archer_n"] else None
        for k in ("frame_ms", "auto_combat_ms_call", "auto_combat_ms_frame", "battle_tick_ms_frame", "steer_ms_frame"):
            m["perf_" + k] = round(self.perf.get(k, 0.0), 4)
        try:
            m.update(SCEN[self.name.rsplit("_r", 1)[0]]["check"](self))
        except Exception as e:      # (a check that cannot be worked out is said, not hidden)
            m["check_error"] = repr(e)
        return m


# ------------------------------------------------------------------------------------------------ running

def write_script(path, names, reps, sets=()):
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("# written by Tools/combat_sim.py\n")
        f.write("scenario _init 4\n0 cmd vl.AIForce 1 off\n0 cmd vl.AIForce 0 off\n0 cmd vl.Stuck 1\n")
        for kv in sets:
            f.write("0 cmd %s %s\n" % tuple(kv.split("=", 1)))
        for name in names:
            sc = SCEN[name]
            for rep in range(reps):
                f.write("scenario %s_r%d %g %s seed=%d\n" % (name, rep, sc["seconds"], sc["end"], 1000 + rep))
                for t, line in sorted(sc["lines"], key=lambda x: x[0]):
                    f.write("%g %s\n" % (t, line))
        f.write("quit\n")


def run(args):
    tag = opt(args, "--tag", "run")
    reps = int(opt(args, "--reps", "3"))
    project = os.path.abspath(opt(args, "--project", vl_env.PROJECT))
    sets = [kv for kv in opt(args, "--set", "").split(",") if kv]
    names = args or list(SCEN)
    saved = os.path.join(os.path.dirname(project), "Saved", "CombatSim")
    out = os.path.join(saved, tag)
    os.makedirs(os.path.join(saved, "scripts"), exist_ok=True)
    os.makedirs(out, exist_ok=True)
    ue = vl_env.editor_cmd_binary()
    by_map = collections.OrderedDict()
    for n in names:
        by_map.setdefault(SCEN[n]["map"], []).append(n)
    for mapname, ns in by_map.items():
        if os.path.exists(FLAG):
            print("OVERHEAT.flag: stopping")
            return
        script = os.path.join(saved, "scripts", "%s_%s.txt" % (tag, mapname))
        write_script(script, ns, reps, sets)
        log = os.path.join(out, "%s.log" % mapname)
        for n in ns:
            for rep in range(reps):
                p = os.path.join(saved, "%s_r%d.json" % (n, rep))
                if os.path.exists(p):
                    os.remove(p)
        cmd = [ue, project, "/Game/Maps/%s?Match=1" % mapname, "-game", "-nullrhi", "-nosound", "-unattended", "-nosplash", "-benchmark", "-fps=30",
               "-VLSim=" + script, "-VLSimQuit", "-VLInbox=VLSim_%s.txt" % tag, "-abslog=" + log]
        t0 = time.time()
        print("%s: %d scenario(s) x %d on %s" % (tag, len(ns), reps, mapname), flush=True)
        p = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        limit = 600 + sum(SCEN[n]["seconds"] for n in ns) * reps * 4
        while p.poll() is None and time.time() - t0 < limit:
            time.sleep(2)
            if os.path.exists(FLAG):
                p.kill()
                print("OVERHEAT.flag: the game is stopped")
                return
        if p.poll() is None:
            p.kill()
            print("  killed after %.0f s (see %s)" % (time.time() - t0, log))
        print("  %.0f s of wall time" % (time.time() - t0), flush=True)
        for n in ns:
            for rep in range(reps):
                src = os.path.join(saved, "%s_r%d.json" % (n, rep))
                if os.path.exists(src):
                    shutil.move(src, os.path.join(out, "%s_r%d.json" % (n, rep)))
                else:
                    print("  no record of %s_r%d" % (n, rep))
    report(["--tag", tag, "--project", project])


def load_tag(saved, tag):
    out = collections.OrderedDict()
    d = os.path.join(saved, tag)
    for name in SCEN:
        ms = []
        rep = 0
        while os.path.exists(os.path.join(d, "%s_r%d.json" % (name, rep))):
            ms.append(Run(os.path.join(d, "%s_r%d.json" % (name, rep))).metrics())
            rep += 1
        if ms:
            out[name] = ms
    return out


def mean(ms, key):
    vs = [m[key] for m in ms if m.get(key) is not None and not isinstance(m.get(key), bool)]
    if not vs:
        return None
    return sum(vs) / len(vs)


def fmt(v, digits=1):
    if v is None:
        return "-"
    return ("%." + str(digits) + "f") % v


COLS = [("time", "time", 0), ("t0_left", "t0 left", 1), ("t1_left", "t1 left", 1), ("t0_hp", "t0 hp", 2), ("t0_idle", "t0 idle%", 1), ("t1_idle", "t1 idle%", 1), ("t0_watch", "t0 watch%", 1),
        ("t0_sw", "t0 sw/u", 2), ("t1_sw", "t1 sw/u", 2), ("t0_gang", "t0 gang", 1), ("t0_behind", "t0 behind%", 1), ("t0_stuck", "t0 stuck", 1), ("t0_amelee", "t0 a-melee%", 1), ("ok", "ok", 2)]


def report(args):
    tag = opt(args, "--tag", "run")
    against = opt(args, "--against", None)
    project = os.path.abspath(opt(args, "--project", vl_env.PROJECT))
    md = "--md" in args
    saved = os.path.join(os.path.dirname(project), "Saved", "CombatSim")
    cur = load_tag(saved, tag)
    old = load_tag(saved, against) if against else None
    summary = {}
    head = ["scenario"] + [c[1] for c in COLS] + ["extra"]
    rows = []
    for name, ms in cur.items():
        row = [name]
        summary[name] = {}
        for key, _label, digits in COLS:
            v = mean(ms, key)
            summary[name][key] = v
            cell = fmt(v, digits)
            if old is not None and name in old:
                cell = "%s > %s" % (fmt(mean(old[name], key), digits), cell)
            row.append(cell)
        extra = []
        for k in sorted({k for m in ms for k in m}):
            if k in dict((c[0], 1) for c in COLS) or k.startswith(("t0_", "t1_", "perf_")) or k in ("time", "ended"):
                continue
            v = mean(ms, k)
            summary[name][k] = v
            if v is None:
                vals = [str(m.get(k)) for m in ms]
                extra.append("%s=%s" % (k, "/".join(vals)))
            else:
                e = "%s=%s" % (k, fmt(v, 1))
                if old is not None and name in old:
                    e = "%s=%s>%s" % (k, fmt(mean(old[name], k), 1), fmt(v, 1))
                extra.append(e)
        for k in ("perf_auto_combat_ms_call", "perf_battle_tick_ms_frame", "perf_steer_ms_frame", "perf_frame_ms", "t0_dealt", "t1_dealt", "t0_bld", "t0_attacking", "t1_attacking", "t1_gang", "t1_amelee", "t1_hp", "t1_watch", "t0_stuck_longest", "t0_moving"):
            summary[name][k] = mean(ms, k)
        row.append(" ".join(extra))
        rows.append(row)
    widths = [max(len(str(r[i])) for r in [head] + rows) for i in range(len(head))]
    if md:
        print("| " + " | ".join(head) + " |")
        print("|" + "|".join("---" for _ in head) + "|")
        for r in rows:
            print("| " + " | ".join(str(c) for c in r) + " |")
    else:
        for r in [head] + rows:
            print("  ".join(str(c).ljust(widths[i]) for i, c in enumerate(r)))
    if "big_battle" in cur:
        ms = cur["big_battle"]
        print("\nperf (big_battle, per frame of the fixed 30 fps step, game thread, headless): auto-combat %.3f ms a look (%.3f ms a frame), the battle's tick %.3f ms, steering %.3f ms, the whole frame %.2f ms" % (
            mean(ms, "perf_auto_combat_ms_call"), mean(ms, "perf_auto_combat_ms_frame"), mean(ms, "perf_battle_tick_ms_frame"), mean(ms, "perf_steer_ms_frame"), mean(ms, "perf_frame_ms")))
        if old and "big_battle" in old:
            mo = old["big_battle"]
            print("  before (%s): auto-combat %.3f ms a look (%.3f ms a frame), the battle's tick %.3f ms, steering %.3f ms, the whole frame %.2f ms" % (
                against, mean(mo, "perf_auto_combat_ms_call"), mean(mo, "perf_auto_combat_ms_frame"), mean(mo, "perf_battle_tick_ms_frame"), mean(mo, "perf_steer_ms_frame"), mean(mo, "perf_frame_ms")))
    with open(os.path.join(saved, tag, "summary.json"), "w") as f:
        json.dump(summary, f, indent=1)


def look(args):
    tag = opt(args, "--tag", "run")
    project = os.path.abspath(opt(args, "--project", vl_env.PROJECT))
    saved = os.path.join(os.path.dirname(project), "Saved", "CombatSim")
    name = args[0]
    rep = int(args[1]) if len(args) > 1 else 0
    r = Run(os.path.join(saved, tag, "%s_r%d.json" % (name, rep)))
    print(json.dumps(r.metrics(), indent=1))
    for e in r.events:
        print("  %6.2f %s" % (e[0], e[1]))
    step = float(opt(args, "--step", "5"))
    by_t = collections.defaultdict(list)
    for row in r.rows:
        by_t[row[0]].append(row)
    nxt = 0.0
    for t in sorted(by_t):
        if t + 1e-6 < nxt:
            continue
        nxt = t + step
        print("t=%.2f" % t)
        for (_t, i, x, y, z, hp, speed, target, flags, since, td) in by_t[t]:
            u = r.units[i]
            fl = "".join(c for c, b in zip("oamAhgwWrMpfXd", (F_ORDER, F_AMOVE, F_MOVEORDER, F_AUTO, F_HOLD, F_GARRISON, F_SAVEDWALK, F_SAVEDATTACK, F_RETURNING, F_MARCH, F_APPROACH, F_FOLLOW, F_ATTACKING, F_DEFENSIVE)) if flags & b)
            print("   %-3d %-2s %-20s (%6.0f %6.0f) hp %3d v %3d -> %-6s %5.0f cm  since %4.1f  %s" % (i, u["group"], u["name"], x - FX, y - FY, hp, speed, target, td, since, fl))


def opt(args, name, default):
    if name in args:
        i = args.index(name)
        v = args[i + 1]
        del args[i:i + 2]
        return v
    return default


def main(argv):
    if not argv or argv[0] == "list":
        for n, sc in SCEN.items():
            print("%-22s %-18s %s" % (n, sc["map"], sc["about"]))
        return
    cmd, args = argv[0], argv[1:]
    {"run": run, "report": report, "look": look}[cmd](args)


if __name__ == "__main__":
    main(sys.argv[1:])
