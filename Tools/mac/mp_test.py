#!/usr/bin/env python3
"""A multiplayer match played by script on this one Mac: a host and a joining game side by side, driven through their
command inboxes, with what each game holds compared as it goes. The Mac twin of Tools/windows/mp_test.ps1 (the same
eight checks; Docs/Multiplayer/TESTING.md):

    python3 Tools/mac/mp_test.py [--map realmv3] [--keep]

Needs Builds/Mac/SovereignRealms.app from `sh Tools/mac/package.sh Development` (the command inbox and vl.* are a
Development build's). Both games run from that one app; the app is sandboxed, so its Saved folder (the inboxes, the
dumps) and the two logs are in its container, ~/Library/Containers/com.YourCompany.SovereignRealms.
--keep leaves the two games running at the end. Exit code 0: every check passed.
"""
import argparse
import math
import os
import re
import subprocess
import sys
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
APP = os.path.join(ROOT, "Builds", "Mac", "SovereignRealms.app")
EXE = os.path.join(APP, "Contents", "MacOS", "SovereignRealms")
CONTAINER = os.path.expanduser("~/Library/Containers/com.YourCompany.SovereignRealms/Data")
SAVED = os.path.join(CONTAINER, "Library", "Application Support", "Epic", "SovereignRealms", "Saved")
LOGS = os.path.join(CONTAINER, "Library", "Logs", "SovereignRealms")
LOG = {"host": os.path.join(LOGS, "mp_host.log"), "client": os.path.join(LOGS, "mp_client.log")}
INBOX = {"host": os.path.join(SAVED, "VLHost.txt"), "client": os.path.join(SAVED, "VLClient.txt")}
GAME = {}
FAILED = 0


class Stop(Exception):
    pass


def read_text(path):
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            return f.read()
    except OSError:
        return ""


def check_alive(who, why):
    code = GAME[who].poll()
    if code is not None:
        raise Stop(f"the {who} game exited (code {code}){why}: see {LOG[who]}")


def send(who, lines):
    path = INBOX[who]
    with open(path + ".tmp", "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")
    os.replace(path + ".tmp", path)
    for _ in range(200):
        if not os.path.exists(path):
            return
        check_alive(who, "")
        time.sleep(0.05)
    raise Stop(f"the {who} game did not take its commands")


def wait_log(who, pattern, seconds):
    end = time.time() + seconds
    while time.time() < end:
        check_alive(who, f" while waiting for '{pattern}'")
        if re.search(pattern, read_text(LOG[who])):
            return
        time.sleep(0.5)
    raise Stop(f"'{pattern}' did not appear in the {who} game's log within {seconds} s ({LOG[who]})")


def start_one(who, x, last):
    for p in (INBOX[who], LOG[who]):
        try:
            os.remove(p)
        except OSError:
            pass
    args = [EXE, "-windowed", "-ResX=960", "-ResY=540", f"-WinX={x}", "-WinY=40", "-nosplash", "-unattended", "-nosound",
            "-FIXEDSEED", f"-VLInbox={os.path.basename(INBOX[who])}", f"-abslog={LOG[who]}", last]
    GAME[who] = subprocess.Popen(args, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def get_dump(who):
    # this game's units, buildings and kingdoms (vl.NetDump), as a table of "kind key" -> its fields
    table = {}
    for line in read_text(os.path.join(SAVED, f"mp_dump_{who}.txt")).splitlines():
        words = line.split(" ")
        if not words or not words[0]:
            continue
        fields = dict(w.split("=", 1) for w in words[1:] if "=" in w)
        kind = words[0]
        if kind == "unit":
            key = f"unit {fields.get('team')} {fields.get('name')}"
        elif kind == "building":
            key = f"building {fields.get('id')}"
        elif kind == "kingdom":
            key = f"kingdom {fields.get('team')}"
        else:
            key = "match"
        table[key] = fields
    return table


def get_both():
    # both games asked at once (their inboxes are polled twenty times a second: within a tenth of a second of each other)
    for w in ("host", "client"):
        try:
            os.remove(os.path.join(SAVED, f"mp_dump_{w}.txt"))
        except OSError:
            pass
    for w in ("host", "client"):
        with open(INBOX[w] + ".tmp", "w", encoding="utf-8") as f:
            f.write(f"vl.NetDump mp_dump_{w}\n")
    for w in ("host", "client"):
        os.replace(INBOX[w] + ".tmp", INBOX[w])
    for _ in range(100):
        if all(os.path.exists(os.path.join(SAVED, f"mp_dump_{w}.txt")) for w in ("host", "client")):
            break
        time.sleep(0.1)
    time.sleep(0.2)
    return {"host": get_dump("host"), "client": get_dump("client")}


def f(v):
    try:
        return float(v)
    except (TypeError, ValueError):
        return 0.0


def compare_games(both, reach, health_slack):
    # what differs between the two games: units and buildings one has and the other has not, the living and the dead,
    # health further apart than health_slack, places further apart than reach cm, and the kingdoms' numbers
    h, c = both["host"], both["client"]
    diff = [f"only the host has: {k}" for k in h if k not in c]
    diff += [f"only the joining game has: {k}" for k in c if k not in h]
    for k, a in h.items():
        if k not in c:
            continue
        b = c[k]
        if k == "match":
            if a.get("state") != b.get("state") or a.get("winner") != b.get("winner"):
                diff.append(f"match: state {a.get('state')}/{b.get('state')} winner {a.get('winner')}/{b.get('winner')}")
            continue
        if k.startswith("kingdom"):
            for fld in ("gold", "food", "recruited", "lost", "killed", "buildingslost"):
                if abs(f(a.get(fld)) - f(b.get(fld))) > (40 if fld in ("gold", "food") else 2):
                    diff.append(f"{k}: {fld} {a.get(fld)} / {b.get(fld)}")
            continue
        if a.get("alive") != b.get("alive"):
            diff.append(f"{k}: alive {a.get('alive')} / {b.get('alive')}")
            continue
        if abs(f(a.get("health")) - f(b.get("health"))) > health_slack:
            diff.append(f"{k}: health {a.get('health')} / {b.get('health')}")
        if k.startswith("unit") and a.get("alive") == "1":
            far = math.hypot(f(a.get("x")) - f(b.get("x")), f(a.get("y")) - f(b.get("y")))
            if far > reach:
                diff.append(f"{k}: {far:,.0f} cm apart")
        if k.startswith("building") and (a.get("team") != b.get("team") or a.get("level") != b.get("level")
                                         or abs(f(a.get("build")) - f(b.get("build"))) > 0.1):
            diff.append(f"{k}: team {a.get('team')}/{b.get('team')} level {a.get('level')}/{b.get('level')} "
                        f"build {a.get('build')}/{b.get('build')}")
    return diff


def report(name, ok, note):
    global FAILED
    if not ok:
        FAILED += 1
    print(f"  {name:<6} {'PASS' if ok else 'FAIL'}  {note}", flush=True)


def count(table, team, alive):
    return sum(1 for k, v in table.items() if k.startswith(f"unit {team} ") and v.get("alive") == alive)


def first3(diff):
    return "; ".join(diff[:3])


def run(map_name, keep):
    print(f"multiplayer test on {map_name}: {EXE}", flush=True)
    # ---- join
    start_one("host", 0, f"-VLHost={map_name}")
    wait_log("host", r"IpNetDriver listening on port", 240)
    start_one("client", 960, "-VLJoin=127.0.0.1")
    wait_log("host", r"LogSovereignRealms: match started on", 240)
    wait_log("client", r"multiplayer: the match has started", 60)
    time.sleep(4)
    host_log = read_text(LOG["host"])
    report("join", bool(re.search(r"asks to join \(version [^)]*\): let in", host_log)) and "the other player has joined" in host_log,
           "the joining game was let in and the match started in both")

    # ---- state: the two games hold the same match
    both = get_both()
    diff = compare_games(both, 60, 2)
    units = sum(1 for k in both["host"] if k.startswith("unit"))
    buildings = sum(1 for k in both["host"] if k.startswith("building"))
    report("state", not diff and units >= 10 and both["client"].get("match", {}).get("mine") == "1",
           f"{units} units, {buildings} buildings in both; {len(diff)} difference(s) {first3(diff)}")

    # ---- move: the joining player's order is carried out by the host
    king = both["host"].get("unit 1 King_David")
    if not king:
        raise Stop("the host's game has no King_David of team 1")
    tx, ty = f(king["x"]) + 1500, f(king["y"]) + 1500
    send("client", ["vl.Mode overview", "vl.SelectUnits troops", f"vl.Order selection {tx} {ty}"])
    time.sleep(9)
    both = get_both()
    near = sum(1 for k, v in both["host"].items() if k.startswith("unit 1 ") and not re.search("King|Tower", k)
               and math.hypot(f(v.get("x")) - tx, f(v.get("y")) - ty) < 700)
    diff = compare_games(both, 150, 2)
    report("move", near >= 4 and not diff,
           f"{near} of the joining player's troops are at the point in the host's game; {len(diff)} difference(s) {first3(diff)}")

    # ---- fight: swordsmen and archers of both sides
    fx, fy = tx + 1300, ty + 1300
    send("host", [f"vl.SpawnTeam Swordsman 0 {fx} {fy} 12", f"vl.SpawnTeam Archer 0 {fx + 400} {fy + 400} 8",
                  f"vl.SpawnTeam Swordsman 1 {tx - 300} {ty - 300} 12", f"vl.SpawnTeam Archer 1 {tx - 700} {ty - 700} 8"])
    time.sleep(2)
    send("client", ["vl.SelectUnits troops", f"vl.AttackMove selection {fx} {fy}"])
    worst = 0
    for _ in range(4):
        time.sleep(5)
        both = get_both()
        # (mid-fight: a blow lands in one game a moment before the other hears of it)
        worst = max(worst, len([d for d in compare_games(both, 260, 60) if "alive" not in d]))
    time.sleep(12)
    both = get_both()
    diff = compare_games(both, 260, 45)
    lost = int(f(both["host"].get("kingdom 0", {}).get("lost"))) + int(f(both["host"].get("kingdom 1", {}).get("lost")))
    report("fight", lost >= 8 and len(diff) <= 2 and worst <= 6,
           f"{lost} troops fell (host: {count(both['host'], '0', '1')} of team 0 and {count(both['host'], '1', '1')} of team 1 "
           f"alive; joining game: {count(both['client'], '0', '1')} and {count(both['client'], '1', '1')}); differences "
           f"mid-fight at most {worst}, after it {len(diff)} {first3(diff)}")

    # ---- build: the joining player lays a barracks
    gold = both["host"].get("kingdom 1", {}).get("gold")
    send("client", [f"vl.Build barracks {f(king['x']) + 900} {f(king['y']) + 900} 0 enemy near"])
    time.sleep(6)
    both = get_both()
    site_h = [k for k, v in both["host"].items() if k.startswith("building") and v.get("kind") == "Barracks" and v.get("team") == "1"]
    site_c = [k for k, v in both["client"].items() if k.startswith("building") and v.get("kind") == "Barracks" and v.get("team") == "1"]
    report("build", len(site_h) == 1 and len(site_c) == 1 and site_h[0] == site_c[0],
           f"a Barracks of team 1 in the host's game ({len(site_h)}) and in the joining game ({len(site_c)}); "
           f"team 1's gold {gold} -> {both['host'].get('kingdom 1', {}).get('gold')}")

    # ---- hero: the joining player walks its King by hand
    before = both["host"]["unit 1 King_David"]
    send("client", ["vl.Control king", "vl.Mode hero", "vl.Move 1 0 2 run"])
    time.sleep(4)
    both = get_both()
    kh, kc = both["host"]["unit 1 King_David"], both["client"]["unit 1 King_David"]
    walked = math.hypot(f(kh["x"]) - f(before["x"]), f(kh["y"]) - f(before["y"]))
    apart = math.hypot(f(kh["x"]) - f(kc["x"]), f(kh["y"]) - f(kc["y"]))
    report("hero", walked > 500 and apart < 60, f"the King walked {walked:,.0f} cm by hand; the two games have him {apart:,.0f} cm apart")

    # ---- end: the joining player's castle falls
    send("host", ["vl.Kill castle enemy"])
    time.sleep(5)
    both = get_both()
    mh, mc = both["host"].get("match", {}), both["client"].get("match", {})
    report("end", mh.get("state") == "2" and mc.get("state") == "2" and mh.get("winner") == "0" and mc.get("winner") == "0"
           and "VICTORY" in read_text(LOG["host"]) and "DEFEAT" in read_text(LOG["client"]),
           "victory on the host, defeat in the joining game")

    if keep:
        print("  (--keep: the two games are left running)")
        return

    # ---- leave: the joining game quits, then the host
    send("client", ["quit"])
    try:
        GAME["client"].wait(30)
    except subprocess.TimeoutExpired:
        pass
    time.sleep(3)
    told = "multiplayer: the other player has left" in read_text(LOG["host"])
    send("host", ["quit"])
    try:
        GAME["host"].wait(30)
    except subprocess.TimeoutExpired:
        pass
    bad = []
    for w in ("host", "client"):
        code = GAME[w].poll()
        if code is None:
            bad.append(f"the {w} game did not exit")
        elif code != 0:
            bad.append(f"the {w} game exited with code {code}")
        if re.search(r"Fatal error|Unhandled Exception|Ensure condition failed|Assertion failed", read_text(LOG[w])):
            bad.append(f"the {w} game's log has a crash or an ensure")
    report("leave", told and not bad, f"the host was told the other player left; both games exited cleanly {'; '.join(bad)}")


def main():
    global FAILED
    ap = argparse.ArgumentParser()
    ap.add_argument("--map", default="realmv3")
    ap.add_argument("--keep", action="store_true")
    a = ap.parse_args()
    if not os.path.isfile(EXE):
        print(f"no game at {EXE}: run sh Tools/mac/package.sh Development first")
        return 1
    if subprocess.run(["pgrep", "-x", "SovereignRealms"], stdout=subprocess.DEVNULL).returncode == 0:
        print("SovereignRealms is running: close it first")
        return 1
    os.makedirs(SAVED, exist_ok=True)
    os.makedirs(LOGS, exist_ok=True)
    try:
        run(a.map, a.keep)
    except Stop as e:
        print(f"  FAILED: {e}")
        FAILED += 1
    finally:
        if not a.keep:
            for p in GAME.values():
                if p.poll() is None:
                    p.kill()
    print("multiplayer test: all checks passed" if FAILED == 0
          else f"multiplayer test: {FAILED} check(s) FAILED (logs: {LOG['host']}, {LOG['client']})")
    return FAILED


if __name__ == "__main__":
    sys.exit(main())
