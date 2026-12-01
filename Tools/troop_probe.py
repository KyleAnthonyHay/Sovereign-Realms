#!/usr/bin/env python3
"""Watch the troops fight (research for Docs/AI/TROOP_BEHAVIOUR_REVIEW.md, 2026-11-30). Starts its own game (by default
the packaged Development build copied to C:\\Dev\\SRProbeBuild, so the agents building in the checkout do not break the
runs; VL_PROBE_EXE / VL_PROBE_PROJECT for another), opens Realm v2 with both commanders off, the fog off and the
match's own troops gone, and for each scenario spawns the two sides on the open south-east pocket (the tower one: by
the enemy's hill tower), gives the orders, samples every unit each second (vl.Orders, closed by vl.Battle so a sample
is never half written) and reads the battle log (vl.BattleLog 1, vl.CombatLog 1):

    Tools/.venv/Scripts/python Tools/troop_probe.py [scenario ...] [--seconds S] [--keep]
    Tools/.venv/Scripts/python Tools/troop_probe.py --reanalyse <game log> <scenario ...>   (the numbers again)

  scenarios  lines archers mixed attackmove moveinto focus platoon tower march marchloose walkback stance big (default: all, in that order)

For each scenario it prints, and writes to <build>/probe/results/<scenario>.json (+ .events.txt, the log by time): the
outcome (who is left, how long), and per side and kind the share of unit-seconds spent swinging / moving / standing at a
foe without a swing / standing with a foe within 40 m, swings, blows that landed and damage, fights per unit, switches
away from a foe still standing, "comes to help", "turns on striker", fight-backs on orders, seconds from going for a foe
to the first swing, how many went for the same foe at once ("gang"), friends within 1.5 m, deaths in time, and counts
of order events. The log names a target by its actor; the display names are put on by the spawn order (each troop
takes the next actor number, 4 down). A measure, not a check. Thermal: it stops at C:\\Dev\\ThermalWatchdog\\OVERHEAT.flag.
"""
import collections
import json
import math
import os
import re
import statistics
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.environ.get("VL_PROBE_BUILD", r"C:\Dev\SRProbeBuild")
EXE = os.environ.get("VL_PROBE_EXE", os.path.join(BUILD, "SovereignRealms.exe"))
# (the inbox is read from the project's Saved folder: the packaged game's, or the source copy's)
SAVED = os.path.join(os.path.dirname(os.environ["VL_PROBE_PROJECT"]), "Saved") if os.environ.get("VL_PROBE_PROJECT") else os.path.join(BUILD, "SovereignRealms", "Saved")
OUT = os.path.join(BUILD, "probe")

# Realm v2's south-east pocket (open, level ground; the duels' ground) and the enemy's hill tower (for the castle test)
FIELD = (12400.0, 18800.0)
# the enemy's hill tower (tower1b of Tools/blender/realmv2_layout.py: 266, 6 m, the plan's y the other way)
TOWER = (26600.0, -600.0)
CUR = [FIELD]           # the battlefield of the scenario under way

ORDERS = re.compile(r"orders (.+?)\s+team (\d) at\s+(-?\d+)\s+(-?\d+)\s+(.*?)  speed (\d+) \(walk (\d+) run (\d+) pace (\d+)\) stance (\w+)")
LOGLINE = re.compile(r"^\[(\d{4})\.(\d\d)\.(\d\d)-(\d\d)\.(\d\d)\.(\d\d):(\d{3})\]\[\s*\d+\]LogSovereignRealms: (.*)$")
GOES = re.compile(r"^(.+?) (goes for|comes to help against) (\S+)$")
TURNS = re.compile(r"^(.+?) turns on (\S+), who strikes it")
BACK = re.compile(r"^(.+?), struck on its (?:walk|attack on \S+) by (\S+) \(")
SWING = re.compile(r"^(.+?) swings at (\S+) \(\d+\), (\d+) cm")
HIT = re.compile(r"^hit: (.+?) takes (\d+) from (\S+) \((-?\d+) left\)")
GIVEUP = re.compile(r"^(.+?) cannot get at (.+?): gives up the chase")
SPAWNED = re.compile(r"^spawned (\S+) as (.+?) team (\d)")


class Game:
    def __init__(self, name, url):
        self.inbox = os.path.join(SAVED, "VLProbe_%s.txt" % name)
        self.log = os.path.join(OUT, "%s.log" % name)
        self.name = name
        os.makedirs(OUT, exist_ok=True)
        for p in (self.inbox, self.log):
            if os.path.exists(p):
                os.remove(p)
        args = [EXE]
        if os.environ.get("VL_PROBE_PROJECT"):
            args.append(os.environ["VL_PROBE_PROJECT"])
        args += [url]
        if os.environ.get("VL_PROBE_PROJECT"):
            args.append("-game")
        self.proc = subprocess.Popen(args + ["-windowed", "-ResX=1280", "-ResY=720", "-WinX=40", "-WinY=40", "-nosplash", "-unattended",
                                             "-nosound", "-VLInbox=" + os.path.basename(self.inbox), "-abslog=" + self.log])

    def size(self):
        try:
            return os.path.getsize(self.log)
        except OSError:
            return 0

    def text(self, since=0):
        try:
            with open(self.log, encoding="utf-8", errors="replace") as f:
                f.seek(since)
                return f.read()
        except OSError:
            return ""

    def send(self, cmds, timeout=30.0):
        tmp = self.inbox + ".tmp"
        with open(tmp, "w") as f:
            f.write("\n".join(cmds) + "\n")
        os.replace(tmp, self.inbox)
        end = time.time() + timeout
        while os.path.exists(self.inbox) and time.time() < end:
            if self.proc.poll() is not None:
                raise RuntimeError("the game exited (%s)" % self.log)
            time.sleep(0.03)
        if os.path.exists(self.inbox):
            raise RuntimeError("the game did not take its commands")

    def wait(self, pattern, seconds, since=0):
        end = time.time() + seconds
        while time.time() < end:
            if self.proc.poll() is not None:
                raise RuntimeError("the game exited while waiting for %s" % pattern)
            m = re.search(pattern, self.text(since))
            if m:
                return m
            time.sleep(0.5)
        raise RuntimeError("%s did not appear in %s" % (pattern, self.log))

    def sample(self):
        since = self.size()
        # (the log is written a moment later, and may be read half written: the listing is whole once the line of the
        # command after it is there)
        self.send(["vl.Orders", "vl.Battle"])
        end = time.time() + 15.0     # (a loaded machine: the log comes late)
        text = ""
        while time.time() < end:
            time.sleep(0.05)
            text = self.text(since)
            i = text.find("LogSovereignRealms: battle: ")
            if i >= 0:
                text = text[:i]
                break
        else:
            raise RuntimeError("no whole vl.Orders listing in 15 s")
        units = {}
        for m in ORDERS.finditer(text):
            name, t, x, y, what, speed, walk, run, pace, stance = m.groups()
            units[(int(t), name.strip())] = dict(x=float(x), y=float(y), walking="[walking]" in what, speed=float(speed), what=what, stance=stance)
        return units

    def stop(self):
        # (the packaged game's launcher starts the real binary as its child: the whole tree goes)
        subprocess.call(["taskkill", "/PID", str(self.proc.pid), "/T", "/F"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def spawn(kind, team, x, y, n, yaw=None):
    cmds = []
    face = "" if yaw is None else " %.0f" % yaw     # (vl.SpawnTeam's sixth word: the way they face; default east)
    while n > 0:
        c = min(n, 40)
        cmds.append("vl.SpawnTeam %s %d %.0f %.0f %d%s" % (kind, team, x, y, c, face))
        y += 130.0 * math.ceil(c / 5.0)
        n -= c
    return cmds


def block(kind, team, cx, cy, n, cols=5, yaw=None):
    """n troops in rows of five, centred on cx, cy (vl.SpawnTeam lays them out from a corner, 1.3 m apart)."""
    rows = math.ceil(n / 5.0)
    return spawn(kind, team, cx - 2 * 130.0, cy - (rows - 1) * 65.0, n, yaw)


# ---------------------------------------------------------------------------------------------------- the scenarios
# each: (description, setup(cx, cy) -> list of command batches with the delay after each, seconds to watch)

def sc_lines(cx, cy):
    # 15 swordsmen against 15, 30 m apart, no orders: they find each other by themselves (Acquire 40 m)
    # (each side set down facing the other: with all facing east the west block got a head start)
    return [(block("Swordsman", 0, cx - 1500, cy, 15, yaw=0) + block("Swordsman", 1, cx + 1500, cy, 15, yaw=180), 0.0)]


def sc_archers(cx, cy):
    # 10 swordsmen against 12 archers, 30 m apart, no orders
    return [(block("Swordsman", 0, cx - 1500, cy, 10) + block("Archer", 1, cx + 1500, cy, 12), 0.0)]


def sc_mixed(cx, cy):
    # a mixed body against a mixed body (12 swords in front, 8 archers 6 m behind), 36 m apart, no orders
    return [(block("Swordsman", 0, cx - 1800, cy, 12) + block("Archer", 0, cx - 2400, cy, 8)
             + block("Swordsman", 1, cx + 1800, cy, 12) + block("Archer", 1, cx + 2400, cy, 8), 0.0)]


def sc_big(cx, cy):
    # 60 against 60 (36 swords + 24 archers a side), 40 m apart; team 0 attack-moves through team 1, team 1 waits
    t0 = block("Swordsman", 0, cx - 2000, cy - 700, 18) + block("Swordsman", 0, cx - 2000, cy + 700, 18) + block("Archer", 0, cx - 2800, cy - 450, 12) + block("Archer", 0, cx - 2800, cy + 450, 12)
    t1 = block("Swordsman", 1, cx + 2000, cy - 700, 18) + block("Swordsman", 1, cx + 2000, cy + 700, 18) + block("Archer", 1, cx + 2800, cy - 450, 12) + block("Archer", 1, cx + 2800, cy + 450, 12)
    return [(t0 + t1, 1.5), (["vl.AttackMove troops %.0f %.0f" % (cx + 3500, cy)], 0.0)]


def sc_attackmove(cx, cy):
    # 15 swordsmen attack-move (in a Line) into 15 idle swordsmen 55 m off (beyond their 40 m acquire)
    return [(block("Swordsman", 0, cx - 2700, cy, 15) + block("Swordsman", 1, cx + 2700, cy, 15), 1.5),
            (["vl.SelectUnits swordsmen", "vl.Formation line", "vl.AttackMove swordsmen %.0f %.0f" % (cx + 3500, cy)], 0.0)]


def sc_march(cx, cy):
    # retaliation while marching: 12 swordsmen walk (a plain move) past 8 enemy archers 22 m to the side of their way
    return [(block("Swordsman", 0, cx - 3500, cy - 1200, 12) + block("Archer", 1, cx, cy + 1100, 8), 1.5),
            (["vl.SelectUnits swordsmen", "vl.Formation line", "vl.Order swordsmen %.0f %.0f" % (cx + 3500, cy - 1200)], 0.0)]


def sc_marchloose(cx, cy):
    # the same march as loose units (Loose: no formation): those struck fight back, friends within the response radius
    # come to their help, then they walk on (a march in a formation keeps its course instead: sc_march)
    return [(block("Swordsman", 0, cx - 3500, cy - 1200, 12) + block("Archer", 1, cx, cy + 1100, 8), 1.5),
            (["vl.SelectUnits swordsmen", "vl.Formation loose", "vl.Order swordsmen %.0f %.0f" % (cx + 3500, cy - 1200)], 0.0)]


def sc_walkback(cx, cy):
    # the walk back to a post (UVLBattle::ReturnToPost, vl.WalkBack): 8 swordsmen and 4 archers, 45 m east of 6 idle
    # enemy swordsmen and 4 archers, walk back to a post 45 m west of them, straight through them: they must not stop to
    # fight (no swing, no "goes for"); the archers may shoot on the way
    return [(block("Swordsman", 1, cx, cy, 6) + block("Archer", 1, cx - 300, cy + 600, 4)
             + block("Swordsman", 0, cx + 4500, cy, 8) + block("Archer", 0, cx + 4500, cy + 400, 4), 0.3),
            (["vl.WalkBack troops %.0f %.0f" % (cx - 4500, cy)], 0.0)]


def sc_stance(cx, cy):
    # defence vs attack mode: two groups of 8 swordsmen side by side, the left one Defensive (G), 10 enemy swordsmen
    # come at them by an attack-move (team 1 has no selection: an attack-move by name)
    return [(block("Swordsman", 0, cx - 1500, cy - 1100, 8) + block("Swordsman", 0, cx - 1500, cy + 1100, 8)
             + block("Swordsman", 1, cx + 2600, cy, 12), 1.5),
            (["STANCE_LEFT_DEFENSIVE"], 1.0),
            (["ENEMY_ATTACKMOVE %.0f %.0f" % (cx - 3500, cy)], 0.0)]


def sc_moveinto(cx, cy):
    # a plain move (a right click on the ground) into a melee under way: 10 swordsmen fighting 8, sent to the middle
    # of the foes (what a right click that misses a foe's body by a little gives)
    return [(block("Swordsman", 0, cx - 1500, cy, 10) + block("Swordsman", 1, cx + 2600, cy, 8), 2.5),
            (["vl.SelectUnits swordsmen", "MOVE_TO_ENEMY"], 0.0)]


def sc_focus(cx, cy):
    # an attack ORDER on one foe: 10 swordsmen right-clicked onto one of 8 enemy swordsmen standing 55 m off (beyond
    # the 40 m at which they would go for each other by themselves)
    return [(block("Swordsman", 0, cx - 2200, cy, 10) + block("Swordsman", 1, cx + 3300, cy, 8), 1.5),
            (["vl.SelectUnits swordsmen", "RIGHTCLICK_ENEMY"], 0.0)]


def sc_platoon(cx, cy):
    # a platoon spread over 50 m (three blocks of 5, 25 m apart, side by side), 10 enemy swordsmen attack-move into
    # its southern block: the platoon's cohesion (UVLBattle::TickCohesion) brings the others
    return [(block("Swordsman", 0, cx - 1500, cy - 2500, 5) + block("Swordsman", 0, cx - 1500, cy, 5) + block("Swordsman", 0, cx - 1500, cy + 2500, 5)
             + block("Swordsman", 1, cx + 3500, cy - 2500, 10), 1.0),
            (["vl.SelectUnits swordsmen", "vl.Platoon assign 1", "vl.SelectUnits none"], 1.0),
            (["ENEMY_ATTACKMOVE %.0f %.0f" % (cx - 3500, cy - 2500)], 0.0)]


def sc_tower(cx, cy):
    # a mixed army ordered at the enemy's hill tower (a right click on it) from 70 m north of its defenders (the way
    # from there is straight: vl.Path), the defenders idle on that way: 6 swordsmen 17 m before the tower, 4 archers
    # behind them
    return [(block("Swordsman", 1, 24900, 1000, 6) + block("Archer", 1, 25300, 300, 4)
             + block("Swordsman", 0, 23600, 7800, 12) + block("Archer", 0, 23600, 8700, 8), 1.5),
            (["vl.SelectUnits troops", "RIGHTCLICK_AT %.0f %.0f" % (cx, cy)], 0.0)]


SCENARIOS = collections.OrderedDict([
    ("lines", ("15 swordsmen v 15 swordsmen, 30 m apart, no orders", sc_lines, 75)),
    ("archers", ("10 swordsmen v 12 archers, 30 m apart, no orders", sc_archers, 75)),
    ("mixed", ("12 swords + 8 archers a side, 36 m apart, no orders", sc_mixed, 90)),
    ("attackmove", ("15 swordsmen attack-move in a Line into 15 idle swordsmen", sc_attackmove, 75)),
    ("moveinto", ("10 swordsmen fighting 8 get a plain move into the middle of the foes", sc_moveinto, 75)),
    ("focus", ("10 swordsmen right-clicked onto one of 8 idle enemy swordsmen 55 m off", sc_focus, 75)),
    ("platoon", ("a platoon of 15 in three blocks 25 m apart; 10 foes attack-move into one block", sc_platoon, 75)),
    ("tower", ("12 swords + 8 archers right-clicked onto the enemy hill tower, 6 swords + 4 archers defend it", sc_tower, 120, TOWER)),
    ("march", ("12 swordsmen on a plain move past 8 archers", sc_march, 60)),
    ("marchloose", ("12 loose swordsmen (no formation) on a plain move past 8 archers", sc_marchloose, 60)),
    ("walkback", ("8 swords + 4 archers walk back to their post through 6 swords + 4 archers", sc_walkback, 40)),
    ("stance", ("8 Defensive + 8 Aggressive swordsmen v 12 attack-moving swordsmen", sc_stance, 75)),
    ("big", ("60 v 60 (36 swords + 24 archers a side), team 0 attack-moves", sc_big, 120)),
])


# ---------------------------------------------------------------------------------------------------- running one

def clock(m):
    y, mo, d, h, mi, s, ms = (int(v) for v in m.groups()[:7])
    return ((d * 24 + h) * 60 + mi) * 60 + s + ms / 1000.0


def run(game, key, seconds_override=None):
    desc, setup, seconds = SCENARIOS[key][:3]
    seconds = seconds_override or seconds
    CUR[0] = SCENARIOS[key][3] if len(SCENARIOS[key]) > 3 else FIELD
    cx, cy = CUR[0]
    print("==== %s: %s" % (key, desc), flush=True)
    game.send(["vl.Look %.0f %.0f 0.35" % (cx, cy)])
    before = set(game.sample())
    since = game.size()
    t0 = None
    for cmds, delay in setup(cx, cy):
        real = []
        for c in cmds:
            if c == "STANCE_LEFT_DEFENSIVE":
                units = game.sample()
                left = sorted(n for (t, n), u in units.items() if t == 0 and "Swordsman" in n and u["y"] < cy and (t, n) not in before)
                for i, n in enumerate(left):
                    real.append("vl.SelectUnits %s%s" % (n.replace(" ", "_"), " add" if i else ""))
                # (the command card's Stance button: Assign, Patrol, Guard, Stance are buttons 20-23 for swordsmen)
                game.send(real)
                real = []
                time.sleep(0.5)
                at = game.size()
                game.send(["vl.HUD"])
                time.sleep(0.4)
                m = re.search(r"hud button 23 at ([\d.]+) ([\d.]+)", game.text(at))
                if m:
                    game.send(["vl.UIClick %s %s" % m.groups()])
                    time.sleep(0.3)
                    print("  stance: " + (re.search(r"stance: .*", game.text(at)) or re.search("$", "")).group(0))
                real.append("vl.SelectUnits none")
            elif c.startswith("ENEMY_ATTACKMOVE"):
                _, x, y = c.split()
                units = game.sample()
                for (t, n), u in units.items():
                    if t == 1 and "Swordsman" in n and (t, n) not in before:
                        real.append("vl.AttackMove %s %s %s" % (n.replace(" ", "_"), x, y))
            elif c in ("RIGHTCLICK_ENEMY", "MOVE_TO_ENEMY"):
                units = game.sample()
                foes = [(u["x"], u["y"], n) for (t, n), u in units.items() if t == 1 and "Swordsman" in n and (t, n) not in before]
                foes.sort()
                fx, fy, fn = foes[len(foes) // 2] if foes else (cx, cy, "?")
                if c == "MOVE_TO_ENEMY":
                    mx = sum(f[0] for f in foes) / max(len(foes), 1)
                    my = sum(f[1] for f in foes) / max(len(foes), 1)
                    print("  plain move to the foes' middle %.0f %.0f" % (mx, my))
                    real.append("vl.Order selection %.0f %.0f" % (mx, my))
                else:
                    # (the camera over the foe, the click in the middle of the view: an attack order on it)
                    print("  right click on %s at %.0f %.0f" % (fn, fx, fy))
                    game.send(real + ["vl.Mode overview", "vl.Look %.0f %.0f 0.12" % (fx, fy)])
                    real = []
                    time.sleep(0.5)
                    real.append("vl.RightClick 0.5 0.5")
            elif c.startswith("RIGHTCLICK_AT"):
                _, x, y = c.split()
                game.send(real + ["vl.Mode overview", "vl.Look %s %s 0.2" % (x, y)])
                real = []
                time.sleep(0.5)
                real.append("vl.RightClick 0.5 0.5")
            else:
                real.append(c)
        game.send(real)
        if t0 is None:
            t0 = time.time()
        time.sleep(delay)
    series = []
    wiped = 0
    while time.time() - t0 < seconds:
        t = time.time() - t0
        units = game.sample()
        series.append((t, units))
        alive = collections.Counter(k[0] for k, u in on_field(units, 15000.0).items() if k not in before)
        wiped = wiped + 1 if (alive[0] == 0 or alive[1] == 0) else 0
        if len(series) > 5 and wiped >= 2:
            break
        time.sleep(max(0.0, 1.0 - (time.time() - t0 - t)))
    text = game.text(since)
    res = analyse(key, desc, series, text, before)
    clear_field(game)
    return res


def on_field(units, radius=9000.0):
    """The troops on the battlefield (not the match's own at the castles, nor the towers' archers)."""
    return {k: u for k, u in units.items() if ("Swordsman" in k[1] or "Archer" in k[1]) and "Tower" not in k[1]
            and math.hypot(u["x"] - CUR[0][0], u["y"] - CUR[0][1]) < radius}


def clear_field(game):
    """Everyone left on the battlefield falls (and is gone a few seconds later)."""
    for _ in range(5):
        left = on_field(game.sample(), 15000.0)
        if not left:
            break
        game.send(["vl.SelectUnits none"] + ["vl.Kill %s" % n.replace(" ", "_") for (t, n) in sorted(left)])
        time.sleep(1.0)
    time.sleep(4.0)


def analyse(key, desc, series, text, before=()):
    """The numbers of one scenario: from the samples (where each unit was, how fast it went) and the log (who went
    for whom, every swing, every blow, every death), the latter by its time stamps."""
    events = []
    for line in text.splitlines():
        m = LOGLINE.match(line.strip())
        if m:
            events.append((clock(m), m.group(8)))
    if not events or not series:
        return {}
    first = series[0][1]
    troops = {k for k, u in first.items() if ("Swordsman" in k[1] or "Archer" in k[1]) and "Tower" not in k[1] and k not in before
              and math.hypot(u["x"] - CUR[0][0], u["y"] - CUR[0][1]) < 15000.0}
    names = {k[1]: k for k in troops}
    kind = {k: ("S" if "Swordsman" in k[1] else "A") for k in troops}
    T0 = None
    for t, e in events:
        if e.startswith("command: vl.SpawnTeam"):
            T0 = t
            break
    T0 = T0 if T0 is not None else events[0][0]
    # actor name -> display name: a swordsman's own fight is logged "attack: 1 swordsman(men) on <display>" then
    # "<who> goes for <actor>"
    actor = {}
    last_attack_on = None
    for t, e in events:
        m = re.match(r"^attack: 1 swordsman\(men\) on (.+)$", e)
        if m:
            last_attack_on = m.group(1)
            continue
        m = GOES.match(e)
        if m and last_attack_on:
            actor[m.group(3)] = last_attack_on
            last_attack_on = None
    # the rest by the spawn order: each troop vl.SpawnTeam makes takes the next actor number down (by 4: its parts'
    # objects take the others), so one known pair places them all
    order = []
    pool = collections.defaultdict(list)
    for k in troops:
        num = re.search(r"(\d+)$", k[1])
        pool[(k[0], kind[k])].append((int(num.group(1)) if num else 0, k[1]))
    for v in pool.values():
        v.sort()
    for t, e in events:
        m = re.match(r"^command: vl.SpawnTeam (\w+) (\d) \S+ \S+ (\d+)(?: \S+)?$", e)
        if m:
            g = (int(m.group(2)), "S" if m.group(1) == "Swordsman" else "A")
            for _ in range(int(m.group(3))):
                if pool[g]:
                    order.append(pool[g].pop(0)[1])
    tops = collections.Counter()
    for a, d in actor.items():
        if d in order and a.startswith("VLTroop_"):
            tops[int(a[8:]) + 4 * order.index(d)] += 1
    if tops:
        top = tops.most_common(1)[0][0]
        for j, d in enumerate(order):
            actor.setdefault("VLTroop_%d" % (top - 4 * j), d)
    died = {}
    for t, e in events:
        m = re.match(r"^(.+?) \(team (\d)\) falls to (\S+)$", e)
        if m and m.group(1) in names:
            died[m.group(1)] = t - T0
    end = series[-1][0]
    fights = collections.defaultdict(list)
    swings = collections.defaultdict(list)
    dealt = collections.Counter()
    blows = collections.Counter()
    why = collections.Counter()
    gaveup = collections.Counter()
    shotsback = collections.Counter()
    for t, e in events:
        t -= T0
        m = GOES.match(e)
        if m and m.group(1) in names:
            fights[m.group(1)].append((t, actor.get(m.group(3), m.group(3)), "help" if m.group(2).startswith("comes") else "own"))
            continue
        m = TURNS.match(e)
        if m and m.group(1) in names:
            why[(names[m.group(1)][0], kind[names[m.group(1)]], "turns on striker")] += 1
            continue
        m = BACK.match(e)
        if m and m.group(1) in names:
            why[(names[m.group(1)][0], kind[names[m.group(1)]], "fights back on order")] += 1
            continue
        m = SWING.match(e)
        if m and m.group(1) in names:
            swings[m.group(1)].append(t)
            continue
        m = HIT.match(e)
        if m:
            a = actor.get(m.group(3))
            if a in names:
                dealt[a] += int(m.group(2))
                blows[a] += 1
            continue
        m = GIVEUP.match(e)
        if m and m.group(1) in names:
            gaveup[m.group(1)] += 1
            continue
        m = re.match(r"^(.+?) shoots back at", e)
        if m and m.group(1) in names:
            shotsback[m.group(1)] += 1
    # the samples: what each unit was doing each second
    state = collections.defaultdict(collections.Counter)
    walked = collections.Counter()
    crowd = []
    prev = None
    for row in series:
        t, units = row[0], row[1]
        live = {k: u for k, u in units.items() if k in troops}
        sw_now = {n for n, ts in swings.items() if any(t - 1.0 < x <= t for x in ts)}
        for k, u in live.items():
            foes = [v for kk, v in live.items() if kk[0] != k[0]]
            if not foes:
                continue
            nd = min(math.hypot(v["x"] - u["x"], v["y"] - u["y"]) for v in foes)
            if k[1] in sw_now:
                s = "swinging"
            elif u["speed"] > 60.0:
                s = "moving"
            elif nd < 260.0:
                s = "at a foe, no swing"
            elif kind[k] == "A" and nd < 3200.0:
                s = "archer in range"
            elif nd < 4000.0:
                s = "still, foe within 40 m"
            else:
                s = "still, no foe near"
            state[(k[0], kind[k])][s] += 1
            if prev and k in prev:
                walked[k] += math.hypot(u["x"] - prev[k]["x"], u["y"] - prev[k]["y"])
            if kind[k] == "S":
                crowd.append(sum(1 for kk, v in live.items() if kk != k and kk[0] == k[0] and math.hypot(v["x"] - u["x"], v["y"] - u["y"]) < 150.0))
        prev = live
    groups = sorted({(k[0], kind[k]) for k in troops})
    last = {k for k in series[-1][1] if k in troops}
    out = dict(key=key, desc=desc, seconds=round(end, 1))
    out["sides"] = {}
    for g in groups:
        us = [k for k in troops if (k[0], kind[k]) == g]
        n = len(us)
        eng = [len(fights[k[1]]) for k in us]
        switch_alive = 0
        helps = 0
        approach = []
        for k in us:
            f = fights[k[1]]
            for i, (t, tgt, how) in enumerate(f):
                helps += how == "help"
                if i > 0:
                    prev_t = f[i - 1][1]
                    if prev_t in names and not (prev_t in died and died[prev_t] <= t + 0.3) and prev_t != tgt:
                        switch_alive += 1
                nxt = f[i + 1][0] if i + 1 < len(f) else end
                s1 = [x for x in swings[k[1]] if t <= x < nxt]
                if s1:
                    approach.append(s1[0] - t)
        sw = sum(len(swings[k[1]]) for k in us)
        st = state[g]
        tot = max(sum(st.values()), 1)
        out["sides"]["%d%s" % g] = dict(
            n=n, left=sum(1 for k in us if k in last),
            time_share={s: round(v / tot, 3) for s, v in sorted(st.items(), key=lambda x: -x[1])},
            fights_per_unit=round(statistics.mean(eng), 2) if eng else 0,
            switched_from_living_foe=switch_alive, came_to_help=helps,
            turned_on_striker=sum(v for (tt, kk, w), v in why.items() if (tt, kk) == g and w == "turns on striker"),
            fought_back_on_order=sum(v for (tt, kk, w), v in why.items() if (tt, kk) == g and w == "fights back on order"),
            seconds_to_first_swing=round(statistics.median(approach), 2) if approach else None,
            swings=sw, swings_per_unit_second=round(sw / max(n * end, 1), 3) if g[1] == "S" else None,
            blows_landed=sum(blows[k[1]] for k in us), damage=sum(dealt[k[1]] for k in us),
            gave_up_chase=sum(gaveup[k[1]] for k in us), shot_back_walking=sum(shotsback[k[1]] for k in us),
            walked_m=round(statistics.mean(walked[k] / 100.0 for k in us), 1),
        )
    cur = {}
    gangs = []
    for t, n, tgt in sorted((t, n, tgt) for n, f in fights.items() for (t, tgt, how) in f):
        cur[n] = tgt
        gangs.append(sum(1 for x in cur.values() if x == tgt))
    out["gang_on_a_foe"] = dict(mean=round(statistics.mean(gangs), 2) if gangs else 0, max=max(gangs) if gangs else 0)
    out["crowd"] = dict(mean_friends_within_1_5m=round(statistics.mean(crowd), 2) if crowd else 0)
    tally = collections.Counter()
    for t, e in events:
        for label, pat in (("cohesion runs to join", r"^cohesion: .* runs to join"), ("cohesion walks back", r"^cohesion: .* walks back"),
                           ("walks on after fighting back", r"walks on to .* after fighting back"), ("back to its order", r"goes back to its order"),
                           ("struck on its walk, fights back", r"struck on its walk by"), ("struck on its attack, fights back", r"struck on its attack on"),
                           ("route GAVE UP", r" GAVE UP "), ("gives up the chase", r"gives up the chase"), ("could not get to", r"could not get to"),
                           ("attack order", r"^attack: \d+ swordsman\(men\) on \S+ at |^attack: \d+ unit\(s\) march on|^order at .* on (?!None)"),
                           ("right click on nothing", r"^order at .* on None")):
            if re.search(pat, e):
                tally[label] += 1
    out["events"] = dict(tally)
    out["deaths"] = sorted((round(v, 1), n) for n, v in died.items())
    out["series"] = [[round(row[0], 1), [[k[0], kind[k], round(u["x"]), round(u["y"]), int(u["speed"]), k[1]] for k, u in row[1].items() if k in troops]] for row in series]
    out["fights"] = {n: [(round(t, 1), tgt, how) for (t, tgt, how) in f] for n, f in fights.items()}
    out["swing_times"] = {n: [round(x, 1) for x in ts] for n, ts in swings.items()}
    os.makedirs(os.path.join(OUT, "results"), exist_ok=True)
    with open(os.path.join(OUT, "results", key + ".json"), "w") as f:
        json.dump(out, f)
    with open(os.path.join(OUT, "results", key + ".events.txt"), "w", encoding="utf-8") as f:
        f.write("\n".join("%.2f %s" % (t - T0, e) for t, e in events if not e.startswith("sword sound") and not e.startswith("King: ")))
    brief = {k: v for k, v in out.items() if k not in ("series", "fights", "swing_times", "deaths")}
    brief["first_deaths"] = out["deaths"][:6]
    print(json.dumps(brief, indent=1), flush=True)
    return out


def reanalyse(log, keys):
    """The numbers again from a finished run's log and samples (the scenarios in the order they were run)."""
    with open(log, encoding="utf-8", errors="replace") as f:
        text = f.read()
    parts = text.split("command: vl.Look %.0f %.0f 0.35" % FIELD)[1:]
    for key, part in zip(keys, parts):
        with open(os.path.join(OUT, "results", key + ".json")) as f:
            old = json.load(f)
        series = [(t, {(u[0], u[5]): dict(x=u[2], y=u[3], speed=u[4]) for u in us}) for t, us in old["series"]]
        print("==== %s: %s" % (key, old["desc"]))
        analyse(key, old["desc"], series, part)


def main(argv):
    if argv and argv[0] == "--reanalyse":
        reanalyse(argv[1], argv[2:])
        return
    keep = "--keep" in argv
    argv = [a for a in argv if a != "--keep"]
    secs = None
    if "--seconds" in argv:
        i = argv.index("--seconds")
        secs = float(argv[i + 1])
        del argv[i:i + 2]
    keys = argv or list(SCENARIOS)
    flag = r"C:\Dev\ThermalWatchdog\OVERHEAT.flag"
    game = Game("troops", "/Game/Maps/L_RealmV2?Match=1")
    try:
        game.wait(r"match started on", 420)      # (an editor binary on a source copy starts slower than the packaged game)
        time.sleep(4.0)
        game.send(["vl.AIForce 1 off", "vl.BattleLog 1", "vl.CombatLog 1", "vl.Mode overview", "vl.Fog 0"])
        time.sleep(1.0)
        # (the match's own troops would answer a selection of "troops" from the castle: gone)
        own = [n for (t, n) in game.sample() if ("Swordsman" in n or "Archer" in n) and "Tower" not in n]
        game.send(["vl.Kill %s" % n.replace(" ", "_") for n in own])
        time.sleep(5.0)
        for k in keys:
            if os.path.exists(flag):
                print("OVERHEAT.flag: stopping")
                break
            run(game, k, secs)
    finally:
        if not keep:
            game.stop()


if __name__ == "__main__":
    main(sys.argv[1:])
