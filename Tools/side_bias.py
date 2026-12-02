#!/usr/bin/env python3
"""Is there a side bias in an even fight? (Docs/AI/SIDE_BIAS.md, 2026-11-30; the audit's P10.)

Runs the troop audit's scenario 1 (`lines` of Tools/troop_probe.py: 15 swordsmen against 15, 30 m apart on Realm v2's
open south-east pocket, no orders: they find each other by themselves) over and over with the two things that could
favour one side taken apart:

    side   which team stands in the WEST block (vl.SpawnTeam lays every troop out facing +X, east: the west block
           faces its foes, the east block has its back to them, and the ground under each block differs)
    first  which team is SPAWNED first (and so comes first in the battle's unit registry, UVLBattle::TickAutoCombat's
           look-out order, and the actor tick order: who strikes first when two blows land in the same frame)

Four conditions (team 0 west / east x team 0 / team 1 first), taken in turn, N trials each. Headless and on a fixed
step (the editor's binary with -game -nullrhi -benchmark -fps=60: every frame is 1/60 s of game time, as in the
audit's ~60 fps rendered runs, only as fast as the machine goes: a 27 s fight in ~5 s); a fresh game every 16 trials
(a long headless run's memory grows); --render for a window at real time instead (its "seconds" are not game time).
Time dilation (vl.TimeScale) is NOT used: it lengthens the step and changes the fight.

    Tools/.venv/Scripts/python Tools/side_bias.py [--trials N] [--fps 60] [--render] [--seconds 120] [--tag name]
                                                   [--arms "<command A>;<command B>"] [--axis ns] [--no-face]
    Tools/.venv/Scripts/python Tools/side_bias.py --report <results .jsonl> [...]     (the statistics again)
    Tools/.venv/Scripts/python Tools/side_bias.py --relog <game .log> [...]          (the same from the games' logs)
    Tools/.venv/Scripts/python Tools/side_bias.py --duel [N]       (vl.Duel 10 v 10 N times: the sides FACING each other)

  --axis ns         the sides south and north instead of west and east, the blocks turned a quarter; "west" then
                    means south (--relog reads only the west/east runs)
  --no-face         the old layout: every troop set down facing east (the west block faces its foes, the east block
                    has its back to them: a head start for the west). By default each side faces the other
                    (vl.SpawnTeam's sixth word, the yaw)
  --arms            an A/B test on one build: every trial is fought once per arm, the arm's console command sent just
                    before the spawn (e.g. "vl.SomeCVar 0;vl.SomeCVar 1"); the report is per arm
  VL_PROBE_PROJECT  the .uproject to run (default: this checkout's); VL_PROBE_EXE the binary (default: the engine's
                    UnrealEditor-Cmd.exe headless, UnrealEditor.exe with --render)

For each trial: who won (team, side, spawned first or second), how many were left and their health, how long it took
(game seconds, from the frame counter), the first look (the targets each side picked in its first second: how many
foes, the biggest gang on one), and per side the swings, blows taken, "goes for" and "turns on" until the fight was
decided. Written to Saved/SideBias/<tag>.jsonl (one line a trial) and the games' logs beside it (<tag>_<n>.log); at
the end the tallies with two-sided exact binomial tests (wins by team, by side, by spawn order), the margins
(survivors, + for the side named), a per-condition table and the paired difference of the side spawned second and
first. A command the game drops (it now and then takes the inbox away without running it) is sent again once the log
shows it was not run. Thermal: it waits at C:\\Dev\\ThermalWatchdog\\OVERHEAT.flag and while RAM is under 6 GB.
"""
import collections
import faulthandler
import json
import math
import os
import re
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PROJECT = os.environ.get("VL_PROBE_PROJECT", os.path.join(ROOT, "SovereignRealms.uproject"))
SAVED = os.path.join(os.path.dirname(PROJECT), "Saved")
OUT = os.path.join(SAVED, "SideBias")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import vl_env  # noqa: E402
ENGINE = os.path.join(vl_env.engine_root(), "Engine", "Binaries", "Win64")
FLAG = r"C:\Dev\ThermalWatchdog\OVERHEAT.flag"

FIELD = (12400.0, 18800.0)      # Realm v2's south-east pocket (troop_probe.FIELD)
N_SIDE = 15

LOGLINE = re.compile(r"^\[(\d{4})\.(\d\d)\.(\d\d)-(\d\d)\.(\d\d)\.(\d\d):(\d{3})\]\[\s*(\d+)\]LogSovereignRealms: (.*)$")
FALLS = re.compile(r"^(.+?) \(team (\d)\) falls to (\S+)$")
GOES = re.compile(r"^(.+?) (goes for|comes to help against) (\S+)$")
HIT = re.compile(r"^hit: (.+?) takes (\d+) from (\S+) \((-?\d+) left\)")
# what each side did: swings, target picks ("goes for"), turns on a striker (and "struck" from the hits)
ACT = re.compile(r"^(.+?) (?:(swings) at |(goes for) |(?:(turns on) ))")
ORDERS = re.compile(r"orders (.+?)\s+team (\d) at\s+(-?\d+)\s+(-?\d+)")


FACE = [True]       # each side faces the other (vl.SpawnTeam's yaw); --no-face for the old layout, all facing east
AXIS = ["we"]       # "we": the sides west and east (the audit's); "ns": south and north (--axis ns)


def spawn_column(team, cx, cy, n=N_SIDE, yaw=None):
    """--axis ns: the same block turned a quarter (five deep along Y, three across), one vl.SpawnTeam a troop. Every
    troop still faces east, now across the line between the sides: both start side-on to their foes."""
    face = "" if yaw is None else " %.0f" % yaw
    return ["vl.SpawnTeam Swordsman %d %.0f %.0f 1%s" % (team, cx + (i // 5 - 1) * 130.0, cy + (i % 5 - 2) * 130.0, face) for i in range(n)]


def spawn_block(team, cx, cy, n=N_SIDE, yaw=None):
    """vl.SpawnTeam as troop_probe.block: rows of five along X (the line between the sides), 1.3 m apart, centred."""
    rows = math.ceil(n / 5.0)
    face = "" if yaw is None else " %.0f" % yaw
    return "vl.SpawnTeam Swordsman %d %.0f %.0f %d%s" % (team, cx - 2 * 130.0, cy - (rows - 1) * 65.0, n, face)


class Game:
    def __init__(self, tag, render, fps):
        self.inbox = os.path.join(SAVED, "VLSideBias_%s.txt" % tag)
        self.log = os.path.join(OUT, "%s.log" % tag)
        os.makedirs(OUT, exist_ok=True)
        for p in (self.inbox, self.log):
            if os.path.exists(p):
                os.remove(p)
        exe = os.environ.get("VL_PROBE_EXE") or os.path.join(ENGINE, "UnrealEditor.exe" if render else "UnrealEditor-Cmd.exe")
        args = [exe, PROJECT, "/Game/Maps/L_RealmV2?Match=1", "-game", "-nosplash", "-unattended", "-nosound",
                "-VLInbox=" + os.path.basename(self.inbox), "-abslog=" + self.log]
        if render:
            args += ["-windowed", "-ResX=1280", "-ResY=720", "-WinX=40", "-WinY=40"]
        else:
            args += ["-nullrhi", "-benchmark", "-fps=%d" % fps]
        self.proc = subprocess.Popen(args, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.pos = 0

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

    def send(self, cmds, timeout=60.0):
        # (now and then the game takes the inbox away without its lines, a read that came to nothing: then again)
        for attempt in range(4):
            since = self.size()
            self.send_once(cmds, timeout)
            end = time.time() + 8.0
            want = "command: " + cmds[0].strip()
            while time.time() < end:
                if want in self.text(since):
                    return
                time.sleep(0.1)
            print("  (the game lost a command, sent again: %s)" % cmds[0], flush=True)
        raise RuntimeError("the game did not take its commands (4 tries)")

    def send_once(self, cmds, timeout=60.0):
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
            time.sleep(0.25)
        raise RuntimeError("%s did not appear in %s" % (pattern, self.log))

    def troops(self):
        """The living troops (team, name) on the field, by vl.Orders (closed by vl.Battle's line)."""
        since = self.size()
        self.send(["vl.Orders", "vl.Battle"])
        end = time.time() + 10.0
        while time.time() < end:
            time.sleep(0.05)
            text = self.text(since)
            i = text.find("LogSovereignRealms: battle: ")
            if i >= 0:
                out = []
                for m in ORDERS.finditer(text[:i]):
                    name, t, x, y = m.group(1).strip(), int(m.group(2)), float(m.group(3)), float(m.group(4))
                    if ("Swordsman" in name or "Archer" in name) and "Tower" not in name:
                        out.append((t, name, x, y))
                return out
        raise RuntimeError("no whole vl.Orders listing")

    def stop(self):
        subprocess.call(["taskkill", "/PID", str(self.proc.pid), "/T", "/F"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def events(text):
    """(frame, wall seconds, message) of each of the game's lines, the frame counter (logged mod 1000) unwrapped."""
    out = []
    base = 0
    last = None
    for line in text.splitlines():
        m = LOGLINE.match(line.strip())
        if not m:
            continue
        f = int(m.group(8))
        if last is not None and f + base < last - 500:
            base += 1000
            while f + base < last - 500:
                base += 1000
        last = f + base
        d, h, mi, s, ms = (int(v) for v in m.groups()[2:7])
        out.append((last, (((d * 24 + h) * 60 + mi) * 60 + s + ms / 1000.0), m.group(9)))
    return out


def trial(game, west_team, first_team, fps, max_seconds, render, arm=None):
    cx, cy = FIELD
    pos = {west_team: -1500.0, 1 - west_team: 1500.0}
    # (FACE[0]: each side set down facing the other, vl.SpawnTeam's yaw; --no-face: the old all-face-east layout)
    def yaw(t, toward_low, toward_high):
        return None if not FACE[0] else (toward_high if pos[t] < 0 else toward_low)
    if AXIS[0] == "ns":
        # ("west" is then the south side, the lower Y)
        cmds = spawn_column(first_team, cx, cy + pos[first_team], yaw=yaw(first_team, 270, 90)) +             spawn_column(1 - first_team, cx, cy + pos[1 - first_team], yaw=yaw(1 - first_team, 270, 90))
    else:
        cmds = [spawn_block(first_team, cx + pos[first_team], cy, yaw=yaw(first_team, 180, 0)),
                spawn_block(1 - first_team, cx + pos[1 - first_team], cy, yaw=yaw(1 - first_team, 180, 0))]
    if arm:
        cmds.insert(0, arm)         # (an A/B arm: a console command before the spawn, e.g. the cvar of a change under test)
    since = game.size()
    game.send(cmds)
    t_wall = time.time()
    deaths = {0: 0, 1: 0}
    done_frame = None
    while True:
        if game.proc.poll() is not None:
            raise RuntimeError("the game exited")
        evs = events(game.text(since))
        start = next((f for f, w, e in evs if e.startswith("command: vl.SpawnTeam")), None)
        deaths = {0: 0, 1: 0}
        last_frame = evs[-1][0] if evs else 0
        for f, w, e in evs:
            m = FALLS.match(e)
            if m and "Swordsman" in m.group(1):
                deaths[int(m.group(2))] += 1
                if deaths[int(m.group(2))] >= N_SIDE and done_frame is None:
                    done_frame = f
        if max(deaths.values()) >= N_SIDE:
            break
        if start is None and time.time() - t_wall > 30:
            raise RuntimeError("the spawn was not taken in 30 s")
        if start is not None and render and time.time() - t_wall > max_seconds:
            break
        if start is not None and not render and (last_frame - start) / float(fps) > max_seconds and time.time() - t_wall > 5:
            break
        if time.time() - t_wall > max_seconds * (1.5 if render else 6.0) + 60:
            raise RuntimeError("the trial did not end in %.0f s of wall time" % (time.time() - t_wall))
        time.sleep(0.5)
    time.sleep(0.3)
    text = game.text(since)
    res = analyse(events(text), west_team, first_team, fps, done_frame)
    res["arm"] = arm
    res["axis"] = AXIS[0]
    # clear the field: the survivors fall, and are gone before the next trial
    for _ in range(6):
        left = game.troops()
        if not left:
            break
        game.send(["vl.Kill %s" % n.replace(" ", "_") for (t, n, x, y) in left])
        time.sleep(1.0 if not render else 2.0)
    time.sleep(1.0 if not render else 4.0)
    return res


def analyse(evs, west_team, first_team, fps, done_frame):
    start = next((f for f, w, e in evs if e.startswith("command: vl.SpawnTeam")), evs[0][0] if evs else 0)
    deaths = {0: [], 1: []}
    health = {}
    first_look = {0: collections.Counter(), 1: collections.Counter()}
    same_frame_mutual = 0
    hits_by_frame = collections.defaultdict(list)
    actor_of = {}
    last_attack_on = None
    acts = {0: collections.Counter(), 1: collections.Counter()}
    for f, w, e in evs:
        if done_frame is not None and f > done_frame:
            break
        m = ACT.match(e)
        if m and "Swordsman" in m.group(1):
            acts[1 if m.group(1).startswith("Enemy ") else 0][m.group(2) or m.group(3) or m.group(4)] += 1
        m = FALLS.match(e)
        if m and "Swordsman" in m.group(1):
            deaths[int(m.group(2))].append(((f - start) / float(fps), m.group(1), m.group(3)))
            continue
        m = re.match(r"^attack: 1 swordsman\(men\) on (.+)$", e)
        if m:
            last_attack_on = m.group(1)
            continue
        m = GOES.match(e)
        if m:
            if last_attack_on:
                actor_of[m.group(3)] = last_attack_on
                last_attack_on = None
            team = 1 if m.group(1).startswith("Enemy ") else 0
            if (f - start) <= fps:      # the first second: the first look
                first_look[team][m.group(3)] += 1
            continue
        m = HIT.match(e)
        if m:
            health[m.group(1)] = int(m.group(4))
            acts[1 if m.group(1).startswith("Enemy ") else 0]["struck"] += 1
            hits_by_frame[f].append((m.group(3), m.group(1)))
    # blows exchanged in the same frame (A on B and B on A): where the tick order could decide who strikes first
    for f, hs in hits_by_frame.items():
        pairs = {(actor_of.get(a, a), v) for a, v in hs}
        same_frame_mutual += sum(1 for (a, v) in pairs if (v, a) in pairs) // 2 if pairs else 0
    n0, n1 = len(deaths[0]), len(deaths[1])
    if n1 >= N_SIDE and n0 < N_SIDE:
        winner = 0
    elif n0 >= N_SIDE and n1 < N_SIDE:
        winner = 1
    else:
        winner = -1
    end_frame = done_frame if done_frame is not None else (evs[-1][0] if evs else start)
    survivors = N_SIDE - (n0 if winner == 0 else n1) if winner >= 0 else None
    dead_names = {d[1] for t in deaths for d in deaths[t]}
    left_hp = None
    if winner >= 0:
        # (a survivor never struck is at full health: 280)
        struck = {n: h for n, h in health.items() if n not in dead_names and (n.startswith("Enemy ") == (winner == 1))}
        left_hp = sum(struck.values()) + 280 * (survivors - len(struck))
    fl = {}
    for t in (0, 1):
        c = first_look[t]
        fl[t] = dict(foes=len(c), gang_max=max(c.values()) if c else 0, split="-".join(str(v) for v in sorted(c.values(), reverse=True)))
    return dict(west=west_team, first=first_team, winner=winner,
                winner_side=("west" if winner == west_team else "east") if winner >= 0 else None,
                winner_spawned=("first" if winner == first_team else "second") if winner >= 0 else None,
                survivors=survivors, survivors_hp=left_hp, seconds=round((end_frame - start) / float(fps), 1),
                first_death=round(min([d[0] for t in deaths for d in deaths[t]] or [0]), 1),
                deaths0=n0, deaths1=n1, first_look=fl, same_frame_mutual_blows=same_frame_mutual,
                acts={t: dict(acts[t]) for t in (0, 1)})


# (the commands the trials send themselves; any other one before a spawn is an A/B arm's)
KNOWN = {"vl.SpawnTeam", "vl.Orders", "vl.Battle", "vl.Kill", "vl.AIForce", "vl.BattleLog", "vl.CombatLog", "vl.Fog", "vl.Mode", "vl.Look"}


def binom_two_sided(k, n, p=0.5):
    """Exact two-sided binomial test (the sum of the probabilities no more likely than the one seen)."""
    if n == 0:
        return 1.0
    probs = [math.comb(n, i) * p ** i * (1 - p) ** (n - i) for i in range(n + 1)]
    pk = probs[k]
    return min(1.0, sum(q for q in probs if q <= pk * (1 + 1e-9)))


def report(rows):
    for r in rows:
        if not r.get("arm") and r.get("fair") is not None:
            r["arm"] = "vl.FairLookout %d" % r["fair"]      # (the records of the 2026-11-30 A/B run)
    arms = sorted({r.get("arm") or "" for r in rows})
    if len(arms) > 1:
        return "\n\n".join(report_one([r for r in rows if (r.get("arm") or "") == a], a or "(no arm command)") or "" for a in arms)
    return report_one(rows)


def report_one(rows, title=None):
    if title:
        print("==== " + title)
    rows = [r for r in rows if r.get("winner", -1) >= 0]
    n = len(rows)
    if not n:
        print("no decided trials")
        return
    out = []
    t0 = sum(1 for r in rows if r["winner"] == 0)
    west = sum(1 for r in rows if r["winner_side"] == "west")
    first = sum(1 for r in rows if r["winner_spawned"] == "first")
    out.append("decided trials: %d" % n)
    for label, k in (("team 0 won", t0), ("the WEST side won", west), ("the side SPAWNED FIRST won", first)):
        out.append("  %-28s %3d / %d  (%.0f%%)  two-sided exact binomial p = %.3f" % (label, k, n, 100.0 * k / n, binom_two_sided(k, n)))
    # the margin too (a finer measure than the win): the winner's survivors, + for the side named, - against it
    for label, fav in (("team 0", lambda r: r["winner"] == 0), ("the west side", lambda r: r["winner_side"] == "west"),
                       ("the side spawned first", lambda r: r["winner_spawned"] == "first")):
        m = [r["survivors"] if fav(r) else -r["survivors"] for r in rows]
        mean = sum(m) / n
        sd = math.sqrt(sum((x - mean) ** 2 for x in m) / max(n - 1, 1))
        z = mean / (sd / math.sqrt(n)) if sd > 0 else 0.0
        p = math.erfc(abs(z) / math.sqrt(2))
        out.append("  margin for %-24s %+.2f survivors a fight (sd %.1f, z %.2f, p = %.3f)" % (label, mean, sd, z, p))
    out.append("")
    out.append("  %-30s %6s %10s %14s %16s %10s" % ("condition", "trials", "team 0 won", "survivors (w)", "seconds (mean)", "1st look"))
    cond = collections.OrderedDict()
    for r in rows:
        cond.setdefault((r["west"], r["first"]), []).append(r)
    for (w, f), rs in sorted(cond.items()):
        k = sum(1 for r in rs if r["winner"] == 0)
        surv = sorted(r["survivors"] for r in rs)
        looks = collections.Counter("%s|%s" % (r["first_look"]["0"]["split"] if "0" in r["first_look"] else r["first_look"][0]["split"],
                                               r["first_look"]["1"]["split"] if "1" in r["first_look"] else r["first_look"][1]["split"]) for r in rs)
        out.append("  team 0 %s, team %d spawned first %6d %10s %14s %16.1f   %s" % ("west" if w == 0 else "east", f, len(rs), "%d" % k,
                   "%.1f" % (sum(surv) / len(surv)), sum(r["seconds"] for r in rs) / len(rs), looks.most_common(1)[0][0]))
    withacts = [r for r in rows if "acts" in r]
    if withacts:
        out.append("")
        out.append("  per fight, the side spawned first / second (paired: second - first, z, p):")
        for k in ("swings", "struck", "goes for", "turns on"):
            d = []
            a1 = a2 = 0
            for r in withacts:
                acts = {int(t): v for t, v in r["acts"].items()}
                x1, x2 = acts[r["first"]].get(k, 0), acts[1 - r["first"]].get(k, 0)
                a1 += x1
                a2 += x2
                d.append(x2 - x1)
            m = sum(d) / len(d)
            sd = math.sqrt(sum((x - m) ** 2 for x in d) / max(len(d) - 1, 1))
            z = m / (sd / math.sqrt(len(d))) if sd > 0 else 0.0
            out.append("    %-9s %7.1f / %7.1f   %+6.2f  z %5.2f  p = %.3f" % (k, a1 / len(withacts), a2 / len(withacts), m, z, math.erfc(abs(z) / math.sqrt(2))))
    surv_all = [r["survivors"] for r in rows]
    out.append("")
    out.append("  survivors of the winner: mean %.1f, range %d-%d; same-frame exchanges of blows a fight: mean %.1f"
               % (sum(surv_all) / n, min(surv_all), max(surv_all), sum(r["same_frame_mutual_blows"] for r in rows) / n))
    text = "\n".join(out)
    print(text, flush=True)
    return text


def main(argv):
    def opt(name, default):
        if name in argv:
            i = argv.index(name)
            v = argv[i + 1]
            del argv[i:i + 2]
            return v
        return default
    if argv and argv[0] == "--report":
        rows = []
        for p in argv[1:]:
            with open(p) as f:
                rows += [json.loads(l) for l in f if l.strip()]
        report(rows)
        return
    if argv and argv[0] == "--relog":
        # the trials again from the games' logs (headless runs: the 1/60 s step), e.g. for the counts of an older run
        rows = []
        for p in argv[1:]:
            with open(p, encoding="utf-8", errors="replace") as f:
                evs = events(f.read())
            arm = None
            cur = []
            spawns = []
            for ev in evs + [(None, None, "END")]:
                e = ev[2]
                m = re.match(r"command: (vl\.\w+.*)$", e)
                if m and m.group(1).split()[0] not in KNOWN:
                    arm = m.group(1).strip()        # (an A/B arm's command)
                m = re.match(r"command: vl.SpawnTeam Swordsman (\d) (\d+)", e)
                if (m and len(spawns) == 2) or e == "END":
                    if len(spawns) == 2:
                        first, x = spawns[0]
                        west = first if x < FIELD[0] else 1 - first
                        dead = {0: 0, 1: 0}
                        done = None
                        for f, w, ee in cur:
                            mm = FALLS.match(ee)
                            if mm and "Swordsman" in mm.group(1) and not ee.endswith("falls to -"):
                                dead[int(mm.group(2))] += 1
                                if dead[int(mm.group(2))] >= N_SIDE and done is None:
                                    done = f
                        r = analyse(cur, west, first, 60, done)
                        r["arm"] = cur_arm
                        rows.append(r)
                    cur, spawns = [], []
                if m:
                    if not spawns:
                        cur_arm = arm
                    spawns.append((int(m.group(1)), int(m.group(2))))
                if spawns:
                    cur.append(ev)
        report(rows)
        return
    if argv and argv[0] == "--duel":
        duels(int(argv[1]) if len(argv) > 1 else 20, opt("--tag", time.strftime("duel_%Y%m%d_%H%M%S")))
        return
    trials = int(opt("--trials", "12"))
    fps = int(opt("--fps", "60"))
    secs = float(opt("--seconds", "120"))
    tag = opt("--tag", time.strftime("run_%Y%m%d_%H%M%S"))
    render = "--render" in argv
    AXIS[0] = opt("--axis", "we")
    FACE[0] = "--no-face" not in argv
    arms = opt("--arms", None)
    arms = [a.strip() for a in arms.split(";")] if arms else [None]
    conds = [(0, 0), (1, 1), (0, 1), (1, 0)]      # (west team, first team): taken in turn
    os.makedirs(OUT, exist_ok=True)
    path = os.path.join(OUT, tag + ".jsonl")
    print("side bias: %d trials x %d conditions, %s, results %s" % (trials, len(conds), "rendered" if render else "headless 1/%d s step" % fps, path), flush=True)
    # (a stuck run says where it is stuck)
    faulthandler.dump_traceback_later(3600, repeat=True)
    rows = []
    todo = [(i, w, f, a) for i in range(trials) for (w, f) in conds for a in arms]
    chunk = 0
    # a fresh game every RESTART_EVERY trials (a long run of spawns and deaths grows the game's memory) or after a
    # failure (the trial under way is fought again)
    while todo:
        chunk += 1
        while os.path.exists(FLAG) or free_mb() < 6000:
            print("OVERHEAT.flag or RAM short: waiting", flush=True)
            time.sleep(30)
        game = Game("%s_%d" % (tag, chunk), render, fps)
        try:
            game.wait(r"match started on", 600)
            time.sleep(3.0)
            game.send(["vl.AIForce 0 off", "vl.AIForce 1 off", "vl.BattleLog 1", "vl.CombatLog 1", "vl.Fog 0", "vl.Mode overview",
                       "vl.Look %.0f %.0f 0.35" % FIELD])
            time.sleep(1.0)
            for _ in range(4):
                own = game.troops()
                if not own:
                    break
                game.send(["vl.Kill %s" % n.replace(" ", "_") for (t, n, x, y) in own])
                time.sleep(3.0)
            for _ in range(RESTART_EVERY):
                if not todo:
                    break
                if os.path.exists(FLAG):
                    break
                i, w, f, a = todo[0]
                r = trial(game, w, f, fps, secs, render, a)
                todo.pop(0)
                r["i"] = i
                rows.append(r)
                with open(path, "a") as fo:
                    fo.write(json.dumps(r) + "\n")
                print(("  #%-3d " + ("[%s] " % a if a else "") + "team 0 %s, team %d first: %s, %s left (%s hp), %.1f s; first look %s | %s; same-frame exchanges %d")
                      % (len(rows), "west" if w == 0 else "east", f,
                         "team %d won (%s, spawned %s)" % (r["winner"], r["winner_side"], r["winner_spawned"]) if r["winner"] >= 0 else "no winner",
                         r["survivors"], r["survivors_hp"], r["seconds"], r["first_look"][0]["split"], r["first_look"][1]["split"],
                         r["same_frame_mutual_blows"]), flush=True)
        except RuntimeError as e:
            print("  (game %d: %s; a fresh game)" % (chunk, e), flush=True)
        finally:
            game.stop()
            time.sleep(3.0)
    report(rows)


RESTART_EVERY = 16


def duels(n, tag):
    """--duel N: the game's own vl.Duel 10 0 10 0 N on the same ground (10 swordsmen a side, 36 m apart, FACING each
    other; team 0 always the west side and spawned first, so it cannot tell those apart, but it has no facing
    artefact), headless; the duels' lines are tallied."""
    game = Game(tag, False, 60)
    try:
        game.wait(r"match started on", 900)
        time.sleep(3.0)
        game.send(["vl.AIForce 0 off", "vl.AIForce 1 off", "vl.Fog 0"])
        for _ in range(4):
            own = game.troops()
            if not own:
                break
            game.send(["vl.Kill %s" % nm.replace(" ", "_") for (t, nm, x, y) in own])
            time.sleep(3.0)
        game.send(["vl.Duel at %.0f %.0f" % FIELD, "vl.Duel 10 0 10 0 %d 120" % n])
        game.wait(r"duel: all done", 60 * n + 600)
    finally:
        game.stop()
    res = re.findall(r"duel: team 0 \S+ against team 1 \S+: (.+?) in (\d+) s; left team 0 (\d+)s\+\d+a \(\d+ hp\), team 1 (\d+)s", game.text())
    w = sum(1 for r in res if r[0] == "team 0 wins")
    print("%d duels (vl.Duel 10 v 10): team 0 (west, spawned first) won %d (%.0f%%), two-sided exact binomial p = %.3f"
          % (len(res), w, 100.0 * w / max(len(res), 1), binom_two_sided(w, len(res))))
    print("  left (team 0 v team 1): " + ", ".join("%s-%s" % (r[2], r[3]) for r in res))


def free_mb():
    try:
        out = subprocess.run(["powershell", "-NoProfile", "-Command", "(Get-Counter '\\Memory\\Available MBytes').CounterSamples.CookedValue"],
                             capture_output=True, text=True, timeout=30).stdout
        return float(out.strip().replace(",", "."))
    except Exception:
        return 1e9


if __name__ == "__main__":
    main(sys.argv[1:])
