#!/usr/bin/env python3
"""A multiplayer match played by script on this one Mac: a host and a joining game side by side, driven through their
command inboxes, with what each game holds compared as it goes. The Mac twin of Tools/windows/mp_test.ps1 (the same
checks; Docs/Multiplayer/TESTING.md):

    python3 Tools/mac/mp_test.py [--map realmv3] [--editor] [--keep] [--app <path>]

Needs Builds/Mac/SovereignRealms-Development.app from `sh Tools/mac/package.sh Development` (the command inbox and
vl.* are a Development build's; --app <path> runs another app). Both games run from that one app; the app is sandboxed, so its Saved folder (the inboxes, the
dumps) and the two logs are in its container, ~/Library/Containers/com.YourCompany.SovereignRealms.
--editor runs the two games from the editor's binaries instead (UnrealEditor <project> -game, after
`sh Tools/mac/editor.sh build`: no package needed); then the inboxes, dumps and logs are in the project's Saved folder.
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
APP = os.path.join(ROOT, "Builds", "Mac", "SovereignRealms-Development.app")
EXE = os.path.join(APP, "Contents", "MacOS", "SovereignRealms")
CONTAINER = os.path.expanduser("~/Library/Containers/com.YourCompany.SovereignRealms/Data")
SAVED = os.path.join(CONTAINER, "Library", "Application Support", "Epic", "SovereignRealms", "Saved")
LOGS = os.path.join(CONTAINER, "Library", "Logs", "SovereignRealms")
LOG = {"host": os.path.join(LOGS, "mp_host.log"), "client": os.path.join(LOGS, "mp_client.log")}
INBOX = {"host": os.path.join(SAVED, "VLHost.txt"), "client": os.path.join(SAVED, "VLClient.txt")}
GAME = {}
FIRST = []
FAILED = 0
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import vl_env  # noqa: E402  (the engine: $UE_ROOT, else the release in the .uproject's EngineAssociation)
UE = vl_env.engine_root()


def use_editor():
    # the two games from the editor's binaries (UnrealEditor <project> -game): the project's own Saved folder
    global EXE, SAVED, LOGS, LOG, INBOX, FIRST
    EXE = os.path.join(UE, "Engine", "Binaries", "Mac", "UnrealEditor.app", "Contents", "MacOS", "UnrealEditor")
    SAVED = os.path.join(ROOT, "Saved")
    LOGS = os.path.join(SAVED, "Logs")
    LOG = {"host": os.path.join(LOGS, "mp_host.log"), "client": os.path.join(LOGS, "mp_client.log")}
    INBOX = {"host": os.path.join(SAVED, "VLHost.txt"), "client": os.path.join(SAVED, "VLClient.txt")}
    FIRST = [os.path.join(ROOT, "SovereignRealms.uproject"), "-game"]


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
    args = [EXE] + FIRST + ["-windowed", "-ResX=960", "-ResY=540", f"-WinX={x}", "-WinY=40", "-nosplash", "-unattended", "-nosound",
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
        elif kind == "ship":
            key = f"ship {fields.get('team')} {fields.get('n')}"
        elif kind == "music":
            key = "music"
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
        if k == "music":
            continue
        if k.startswith("ship"):
            far = math.hypot(f(a.get("x")) - f(b.get("x")), f(a.get("y")) - f(b.get("y")))
            if far > max(reach, 300) or a.get("aboard") != b.get("aboard") or a.get("landed") != b.get("landed"):
                diff.append(f"{k}: {far:,.0f} cm apart, aboard {a.get('aboard')}/{b.get('aboard')}, landed {a.get('landed')}/{b.get('landed')}")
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

    king = both["host"].get("unit 1 King_David")
    if not king:
        raise Stop("the host's game has no King_David of team 1")

    # ---- recruits: the joining player flags its platoon 1 (the king's guard) for recruits; two swordsmen trained at
    # its barracks join it in its game and fall in behind King David in the host's
    kx, ky = f(king["x"]), f(king["y"])
    send("host", [f"vl.Build barracks {kx + 1800:.0f} {ky - 1800:.0f} 0 enemy near"])
    time.sleep(2)
    send("host", ["vl.FinishSite Barracks enemy", "vl.Give gold 3000 enemy", "vl.Give food 3000 enemy"])
    send("client", ["vl.Platoon recruits 1"])
    time.sleep(2)
    both = get_both()
    old_units = {k for k in both["host"] if k.startswith("unit 1 ")}
    send("host", ["vl.TrainAt Barracks enemy 2"])
    new = []
    for _ in range(45):
        time.sleep(2)
        both = get_both()
        new = sorted(k for k, v in both["host"].items() if k.startswith("unit 1 ") and k not in old_units and v.get("kind") == "Swordsman")
        if len(new) >= 2 and all(both["client"].get(k, {}).get("platoon") == "0" for k in new):
            break
    time.sleep(6)
    both = get_both()
    kh = both["host"].get("unit 1 King_David", {})
    joined = [k for k in new if both["client"].get(k, {}).get("platoon") == "0"]
    near = [k for k in new if math.hypot(f(both["host"][k].get("x")) - f(kh.get("x")), f(both["host"][k].get("y")) - f(kh.get("y"))) < 2500]
    following = [k for k in new if both["client"].get(k, {}).get("doing", "").startswith("Following")]
    told = len(re.findall(r"joins the joining player's platoon 1", read_text(LOG["host"])))
    report("recruits", len(new) >= 2 and len(joined) == len(new) and len(near) == len(new) and told >= 2,
           f"{len(new)} recruit(s); in the joining game's platoon 1: {len(joined)}; by King David in the host's game: {len(near)}; "
           f"the joining game's panel says Following: {len(following)}")
    # ---- orders: what the joining player's units are doing shows on its own screen (the host's word: AVLKing::NetOrders)
    doing_c = {}
    if len(new) >= 2:
        r1, r2 = new[0].split(" ", 2)[2], new[1].split(" ", 2)[2]
        send("client", [f"vl.Patrol {r1} {kx + 600:.0f} {ky + 600:.0f} {kx - 600:.0f} {ky + 600:.0f}", f"vl.Guard {r2} king"])
        time.sleep(4)
        both = get_both()
        doing_c = {k: both["client"].get(k, {}).get("doing", "") for k in new[:2]}
    report("orders", doing_c.get(new[0] if new else "", "").startswith("Patrolling") and doing_c.get(new[1] if len(new) > 1 else "", "").startswith("Guarding"),
           "the joining game's panel: " + "; ".join(f"{k.split(' ', 2)[2]} {v.replace('_', ' ')}" for k, v in doing_c.items()))
    barracks_before = sum(1 for k, v in both["host"].items() if k.startswith("building") and v.get("kind") == "Barracks" and v.get("team") == "1")

    # ---- move: the joining player's order is carried out by the host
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
    report("build", len(site_h) == barracks_before + 1 and site_h == site_c,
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

    # ---- control: the joining player takes control of one of its swordsmen and walks it by hand
    both = get_both()
    sword = next((k for k, v in sorted(both["host"].items()) if k.startswith("unit 1 ") and v.get("kind") == "Swordsman"
                  and v.get("alive") == "1" and v.get("aboard") == "0"), None)
    if not sword:
        raise Stop("the joining player has no swordsman left to play")
    name = sword.split(" ", 2)[2]
    before = both["host"][sword]
    send("client", [f"vl.Control {name}", "vl.Mode hero"])
    time.sleep(2)
    send("client", ["vl.Move 1 0 2 run"])
    time.sleep(4)
    both = get_both()
    uh, uc = both["host"].get(sword, {}), both["client"].get(sword, {})
    walked = math.hypot(f(uh.get("x")) - f(before["x"]), f(uh.get("y")) - f(before["y"]))
    apart = math.hypot(f(uh.get("x")) - f(uc.get("x")), f(uh.get("y")) - f(uc.get("y")))
    report("control", uh.get("played") == "1" and uc.get("played") == "1" and both["host"]["unit 1 King_David"].get("played") == "0"
           and walked > 400 and apart < 80,
           f"{name}: played in both games ({uh.get('played')}/{uc.get('played')}), the King let go "
           f"({both['host']['unit 1 King_David'].get('played')}); walked {walked:,.0f} cm by hand, {apart:,.0f} cm apart")

    # ---- jonathan: the joining player's Jonathan comes (bought on the host), is played, walks and looses an arrow
    send("host", ["vl.Jonathan spawn enemy"])
    time.sleep(3)
    both = get_both()
    jon = next((k for k, v in both["host"].items() if k.startswith("unit 1 ") and v.get("kind") == "Jonathan" and v.get("alive") == "1"), None)
    if not jon:
        raise Stop("no Jonathan of team 1 in the host's game after vl.Jonathan spawn enemy")
    jname = jon.split(" ", 2)[2]
    before = both["host"][jon]
    send("client", [f"vl.Control {jname}", "vl.Mode hero"])
    time.sleep(2)
    send("client", ["vl.Move 1 0 1.5 run"])
    time.sleep(3)
    both = get_both()
    jh = both["host"].get(jon, {})
    ax, ay = f(jh.get("x")) + 1500, f(jh.get("y")) + 300
    send("client", [f"vl.Bow aim {ax:.0f} {ay:.0f}", "vl.Bow draw 1"])
    time.sleep(3)
    send("client", ["vl.Bow draw 0"])
    time.sleep(2.5)
    both = get_both()
    jh, jc = both["host"].get(jon, {}), both["client"].get(jon, {})
    walked = math.hypot(f(jh.get("x")) - f(before["x"]), f(jh.get("y")) - f(before["y"]))
    apart = math.hypot(f(jh.get("x")) - f(jc.get("x")), f(jh.get("y")) - f(jc.get("y")))
    loosed = len(re.findall(r"multiplayer: \S+ looses arrow \d+ by the joining player's hands", read_text(LOG["host"])))
    report("jonathan", jh.get("played") == "1" and jc.get("played") == "1" and walked > 300 and apart < 80 and int(f(jh.get("shots"))) >= 1 and loosed >= 1,
           f"{jname} played in both games ({jh.get('played')}/{jc.get('played')}), walked {walked:,.0f} cm, {apart:,.0f} cm apart; "
           f"{int(f(jh.get('shots')))} arrow(s) loosed on the host by the joining player's hands")
    send("client", ["vl.Control king"])
    time.sleep(2)

    # ---- ship: the joining player's troop ship takes troops aboard, sails out, comes back, docks and lands them
    both = get_both()
    ship = both["host"].get("ship 1 0")
    if not ship:
        raise Stop("the host's game has no troop ship of team 1 (the map has none?)")
    sx, sy = f(ship["x"]), f(ship["y"])
    report_ship = []
    # (six fresh swordsmen by its quay; the landward side of a ship lying at Realm v3's west port is to the east)
    send("host", [f"vl.SpawnTeam Swordsman 1 {sx + 1000:.0f} {sy - 100:.0f} 6"])
    time.sleep(3)
    send("client", ["vl.Ship board near 25 run"])
    aboard = 0
    for _ in range(30):
        time.sleep(2)
        both = get_both()
        aboard = int(f(both["host"].get("ship 1 0", {}).get("aboard")))
        if aboard >= 5:
            break
    time.sleep(1)
    both = get_both()
    ah, ac = both["host"].get("ship 1 0", {}), both["client"].get("ship 1 0", {})
    on_h = sorted(k for k, v in both["host"].items() if k.startswith("unit 1 ") and v.get("aboard") == "1")
    on_c = sorted(k for k, v in both["client"].items() if k.startswith("unit 1 ") and v.get("aboard") == "1")
    boarded = int(f(ah.get("aboard"))) >= 5 and ah.get("aboard") == ac.get("aboard") and on_h == on_c
    report_ship.append(f"boarded {ah.get('aboard')}/{ac.get('aboard')} (units aboard agree: {on_h == on_c})")
    # out to sea (the mirror of the dock test's far point off Realm v3's east port)
    far = (-27300.0, -6600.0) if sx < 0 else (27300.0, 6600.0)
    send("client", [f"vl.Ship sail {far[0]:.0f} {far[1]:.0f}"])
    worst = 0.0
    sailed = False
    for _ in range(40):
        time.sleep(2)
        both = get_both()
        h1, c1 = both["host"].get("ship 1 0", {}), both["client"].get("ship 1 0", {})
        worst = max(worst, math.hypot(f(h1.get("x")) - f(c1.get("x")), f(h1.get("y")) - f(c1.get("y"))))
        sailed = sailed or h1.get("sailing") == "1"
        if math.hypot(f(h1.get("x")) - far[0], f(h1.get("y")) - far[1]) < 1500 and h1.get("sailing") == "0":
            break
    h1, c1 = both["host"].get("ship 1 0", {}), both["client"].get("ship 1 0", {})
    out = math.hypot(f(h1.get("x")) - sx, f(h1.get("y")) - sy)
    riders = [math.hypot(f(both["host"][k].get("x")) - f(both["client"].get(k, {}).get("x")),
                         f(both["host"][k].get("y")) - f(both["client"].get(k, {}).get("y"))) for k in on_h if k in both["host"]]
    rode = bool(riders) and max(riders) < 300 and all(math.hypot(f(both["host"][k].get("x")) - f(h1.get("x")),
                                                                 f(both["host"][k].get("y")) - f(h1.get("y"))) < 1500 for k in on_h)
    report_ship.append(f"sailed {out:,.0f} cm (the two games' ships at most {worst:,.0f} cm apart; those aboard rode it, "
                       f"{max(riders) if riders else 0:,.0f} cm apart at most)")
    # back to its quay: it docks, and lands them
    quay = (sx + 750, sy) if sx < 0 else (sx - 750, sy)
    send("client", [f"vl.Ship sail {quay[0]:.0f} {quay[1]:.0f}"])
    for _ in range(40):
        time.sleep(2)
        both = get_both()
        if both["host"].get("ship 1 0", {}).get("landed") == "1" and both["host"].get("ship 1 0", {}).get("sailing") == "0":
            break
    time.sleep(1)
    send("client", ["vl.Ship unload"])
    for _ in range(20):
        time.sleep(2)
        both = get_both()
        if int(f(both["host"].get("ship 1 0", {}).get("aboard"))) == 0:
            break
    time.sleep(3)
    both = get_both()
    h2, c2 = both["host"].get("ship 1 0", {}), both["client"].get("ship 1 0", {})
    ashore = [k for k in on_h if both["host"].get(k, {}).get("aboard") == "0" and both["client"].get(k, {}).get("aboard") == "0"]
    apart = max([math.hypot(f(both["host"][k].get("x")) - f(both["client"][k].get("x")), f(both["host"][k].get("y")) - f(both["client"][k].get("y")))
                 for k in ashore] or [0])
    landed = h2.get("landed") == "1" and c2.get("landed") == "1" and len(ashore) == len(on_h) and apart < 150
    report_ship.append(f"docked ({h2.get('landed')}/{c2.get('landed')}) and landed {len(ashore)} of {len(on_h)} ({apart:,.0f} cm apart at most)")
    report("ship", boarded and sailed and out > 3000 and worst < 600 and rode and landed, "; ".join(report_ship))

    # ---- music: both games play the same song from the same point
    both = get_both()
    mh, mc = both["host"].get("music", {}), both["client"].get("music", {})
    gap = abs(f(mh.get("pos")) - f(mc.get("pos")))
    # (pos: where each game's own playback is; netpos: the match's clock, the server's world time since the song began.
    # The two players hear the same thing if their pos agree; the clock is shown for information: the host's world
    # time falls behind real time by its long frames, two games on one Mac, and each new song starts both afresh)
    report("music", mh.get("net") not in (None, "-1") and mh.get("song") == mh.get("net") and mc.get("song") == mh.get("net") and gap < 1.5,
           f"the match's song {mh.get('net')}: the host plays {mh.get('song')} at {f(mh.get('pos')):.1f} s, the joining game "
           f"{mc.get('song')} at {f(mc.get('pos')):.1f} s ({gap:.2f} s apart; the match's clock {f(mh.get('netpos')):.1f} / {f(mc.get('netpos')):.1f} s)")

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
    ap.add_argument("--editor", action="store_true")
    ap.add_argument("--keep", action="store_true")
    ap.add_argument("--app", default="", help="another packaged app than Builds/Mac/SovereignRealms-Development.app")
    a = ap.parse_args()
    if a.app:
        global APP, EXE
        APP = os.path.abspath(a.app)
        EXE = os.path.join(APP, "Contents", "MacOS", "SovereignRealms")
    if a.editor:
        use_editor()
    if not os.path.isfile(EXE):
        print(f"no game at {EXE}: run sh Tools/mac/package.sh Development first (or pass --editor)")
        return 1
    # (another project's editor may be open: only a game of this project is in the way)
    busy = ["pgrep", "-f", os.path.join(ROOT, "SovereignRealms.uproject")] if a.editor else ["pgrep", "-x", "SovereignRealms"]
    if subprocess.run(busy, stdout=subprocess.DEVNULL).returncode == 0:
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
