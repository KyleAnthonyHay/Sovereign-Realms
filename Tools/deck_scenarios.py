"""The scenarios of Tools/deck_probe.py (the deck frame, VLTroopShipDeckFrame.cpp): each drives a running game through
its console (vl.Deck steer: the walk keys toward a way of the deck; vl.Deck riders: who is where in which ship's
frame) and prints what it found."""
import math
import re
import time

import ship_move_probe as smp

PLAYED = re.compile(r"deck: played (\S+) at ([-\d]+),([-\d]+),([-\d]+) yaw ([-\d]+), hero view (\d), on (\S+) riding (\d), local ([-\d]+),([-\d]+),([-\d]+) yaw ([-\d]+), movement (\d+) ticking (\d), health ([-\d.]+), cam yaw ([-\d.]+)")
SHIPR = re.compile(r"deck: ship (\S+) \((.*?), team (\d)\) at ([-\d]+),([-\d]+),([-\d]+) yaw ([-\d.]+): (\d+) in its frame, (\d+) aboard, (\d+) riders, (\d+) hands, (\d+) fallen; room (\d+); landed (\d) side ([-\d]+), planks (\d), can storm (\d), main half ([\d.]+)")
PLANK = re.compile(r"deck: ship (\S+) plank (\d) gate ([-\d]+),([-\d]+),([-\d]+) foot ([-\d]+),([-\d]+),([-\d]+) world foot ([-\d]+),([-\d]+),([-\d]+)")
HAND = re.compile(r"deck: ship (\S+) hand (.*?) team (\d) stage (\d) local ([-\d]+),([-\d]+) health ([-\d.]+)")
MOVES = r"deck: [^\n]*(?:comes onto|steps off|steps over|steps from|rides|no longer)[^\n]*"


def state(p):
    t = p.g.ask("vl.Deck riders", 0.4)
    out = {"played": None, "ships": {}, "hands": []}
    m = PLAYED.search(t)
    if m:
        g = m.groups()
        out["played"] = dict(name=g[0], x=float(g[1]), y=float(g[2]), z=float(g[3]), hero=g[5] == "1", on=g[6], riding=g[7] == "1", lx=float(g[8]), ly=float(g[9]), lz=float(g[10]),
                             lyaw=float(g[11]), mode=int(g[12]), ticking=g[13] == "1", health=float(g[14]), cam=float(g[15]))
    for m in SHIPR.finditer(t):
        g = m.groups()
        out["ships"][g[0]] = dict(name=g[0], kind=g[1], team=int(g[2]), x=float(g[3]), y=float(g[4]), z=float(g[5]), yaw=float(g[6]), inframe=int(g[7]), aboard=int(g[8]), riders=int(g[9]),
                                  hands=int(g[10]), fallen=int(g[11]), room=int(g[12]), landed=g[13] == "1", side=int(g[14]), planks=int(g[15]), storm=g[16] == "1", half=float(g[17]), plank=[])
    for m in PLANK.finditer(t):
        g = m.groups()
        if g[0] in out["ships"]:
            out["ships"][g[0]]["plank"].append(dict(gate=(float(g[2]), float(g[3])), foot=(float(g[5]), float(g[6])), world=(float(g[8]), float(g[9]), float(g[10]))))
    for m in HAND.finditer(t):
        g = m.groups()
        out["hands"].append(dict(ship=g[0], name=g[1], team=int(g[2]), stage=int(g[3]), lx=float(g[4]), ly=float(g[5]), health=float(g[6])))
    return out


def goto(p, x, y, local=True, tol=45.0, max_s=14.0, run=False):
    """Steers the played unit to a point (the hull's space of its ship, or the world) with the walk keys (vl.Deck steer)."""
    end = time.time() + max_s
    st = state(p)
    while time.time() < end:
        pl = st["played"]
        if not pl or (local and pl["on"] == "ground"):
            return st
        cx, cy = (pl["lx"], pl["ly"]) if local else (pl["x"], pl["y"])
        dx, dy = x - cx, y - cy
        d = math.hypot(dx, dy)
        if d < tol:
            return st
        step = 0.3 if d > 150 else 0.15
        p.g.send("vl.Deck steer %.3f %.3f %.2f%s%s" % (dx / d, dy / d, step, " run" if run else "", "" if local else " world"))
        time.sleep(step)
        st = state(p)
    return st


def push(p, dx, dy, seconds, local=True):
    n = math.hypot(dx, dy) or 1.0
    p.g.send("vl.Deck steer %.3f %.3f %.2f%s" % (dx / n, dy / n, seconds, "" if local else " world"))
    time.sleep(seconds + 0.3)
    return state(p)


def log_since(p, since, pat=MOVES):
    return re.findall(pat, p.g.text(since))


def own_ship(p):
    st = state(p)
    s = p.ship(0)
    return s, st["ships"].get(s["name"]), st


def walk_up(p, ship, start_off=300.0):
    """The played unit put a few metres inland of the ship's (first) gangplank foot, then walked up it."""
    g = p.g
    foot = ship["plank"][0]["world"]
    inland = (foot[0] - ship["x"], foot[1] - ship["y"])
    n = math.hypot(*inland) or 1.0
    g.send(["vl.Mode hero", "vl.Teleport %.0f %.0f %.0f" % (foot[0] + inland[0] / n * start_off, foot[1] + inland[1] / n * start_off, foot[2] + 150.0)])
    time.sleep(1.5)
    st = goto(p, foot[0], foot[1], local=False, tol=60.0, max_s=8.0)
    for _ in range(4):
        st = push(p, ship["x"] - st["played"]["x"], ship["y"] - st["played"]["y"], 0.8, local=False)
        if st["played"]["on"] != "ground":
            break
    return st


def walk_down(p, name):
    """The played unit on a deck walked to the entry port and down the gangplank."""
    st = state(p)
    ship = st["ships"][name]
    if not ship["plank"]:
        return st
    gate = ship["plank"][0]["gate"]
    st = goto(p, gate[0], gate[1] - ship["side"] * 70.0, tol=40.0, max_s=10.0)
    for _ in range(8):
        pl = st["played"]
        if pl["on"] == "ground":
            break
        sh = st["ships"][name]
        f = sh["plank"][0]["foot"] if sh["plank"] else (pl["lx"], pl["ly"] + sh["side"] * 300.0)
        st = push(p, f[0] - pl["lx"], f[1] - pl["ly"], 0.7)
    return st


def plank(p):
    """The King ashore in the hero view walks up his ship's gangplank, about its deck (to the stern castle by its
    stairs and back), down again and up again."""
    s, sh, st = own_ship(p)
    print("ship %s landed %s planks %d side %d" % (s["name"], sh["landed"], sh["planks"], sh["side"]))
    if not sh["planks"]:
        print("plank: the ship has no gangplank out: skipped")
        return
    since = p.g.size()
    st = walk_up(p, sh)
    print("up the gangplank: on %s riding %s local %.0f,%.0f,%.0f" % (st["played"]["on"], st["played"]["riding"], st["played"]["lx"], st["played"]["ly"], st["played"]["lz"]))
    p.shot("plank_up")
    st = goto(p, 300.0, 0.0, max_s=8.0)
    p.shot("plank_deck")
    print("to the mast: local %.0f,%.0f,%.0f" % (st["played"]["lx"], st["played"]["ly"], st["played"]["lz"]))
    # a hop (Space): up over the deck and down onto it again, still in its frame
    p.g.send("vl.Jump")
    time.sleep(0.22)
    t = p.g.ask("vl.Deck riders", 0.05)
    hop = re.search(r"deck: ship \S+ rider \S+(?: \S+)? team \d local [-\d]+,[-\d]+ yaw [-\d]+ plank [-\d]+ t [-\d]+ hop ([-\d]+)", t)
    time.sleep(1.0)
    st = state(p)
    print("a hop: %s cm over the deck in the air; after it: on %s local z %.0f" % (hop.group(1) if hop else "?", st["played"]["on"], st["played"]["lz"]))
    # up the stern castle's stairs (on the -Y side) and onto it
    st = goto(p, -380.0, -215.0, max_s=8.0)
    st = goto(p, -700.0, -215.0, max_s=8.0)
    st = goto(p, -800.0, 0.0, max_s=6.0)
    print("on the stern castle: local %.0f,%.0f,%.0f" % (st["played"]["lx"], st["played"]["ly"], st["played"]["lz"]))
    p.shot("plank_castle")
    st = goto(p, -700.0, -215.0, max_s=6.0)
    st = goto(p, -380.0, -215.0, max_s=8.0)
    st = walk_down(p, s["name"])
    pl = st["played"]
    print("down the gangplank: on %s at %.0f,%.0f,%.0f movement %d ticking %d" % (pl["on"], pl["x"], pl["y"], pl["z"], pl["mode"], pl["ticking"]))
    p.shot("plank_down")
    st = walk_up(p, st["ships"][s["name"]], 200.0)
    print("on again: on %s riding %s" % (st["played"]["on"], st["played"]["riding"]))
    for ln in log_since(p, since):
        print("  " + ln)


def side(p):
    """From the deck over the side onto the quay, and back over the side."""
    s, sh, st = own_ship(p)
    if st["played"]["on"] == "ground":
        print("side: the King is not aboard: skipped")
        return
    since = p.g.size()
    sd = sh["side"]
    print("side: the land's side %d, its gangplank(s) %s" % (sd, sh["plank"]))
    gate = sh["plank"][0]["gate"] if sh["plank"] else (0.0, 0.0)
    st = goto(p, gate[0] + 400.0, sd * (sh["half"] - 30.0), max_s=8.0)
    st = push(p, 0.0, sd, 1.2)
    pl = st["played"]
    print("over the side: on %s at %.0f,%.0f,%.0f" % (pl["on"], pl["x"], pl["y"], pl["z"]))
    p.shot("side_over")
    if pl["on"] == "ground":
        ship = st["ships"][s["name"]]
        st = push(p, ship["x"] - pl["x"], ship["y"] - pl["y"], 1.4, local=False)
        print("back over the side: on %s riding %s local %.0f,%.0f" % (st["played"]["on"], st["played"]["riding"], st["played"]["lx"], st["played"]["ly"]))
        p.shot("side_back")
    for ln in log_since(p, since):
        print("  " + ln)


def sail_turn(p, s, shots_prefix=None, walk=None):
    """Out to open water, then a sharp turn (a point astern)."""
    g = p.g
    chart = smp.Chart(g.ask("vl.Ship #%d chart 120" % s["i"], 2.0), (s["x"], s["y"]))
    t = smp.pick_targets(chart, (s["x"], s["y"]))
    r = smp.order(g, s["i"], "sail %.0f %.0f" % tuple(t["open"]), s["name"], 150)
    s = p.refresh(s)
    yaw0 = s["yaw"]
    back = None
    for d in (5000.0, 4000.0, 3000.0, 2000.0):
        q = (s["x"] - d * math.cos(math.radians(yaw0)), s["y"] - d * math.sin(math.radians(yaw0)))
        if chart.at(*chart.cell(*q)) in " o":
            back = q
            break
    back = back or (s["x"] - 3000.0 * math.cos(math.radians(yaw0)), s["y"] - 3000.0 * math.sin(math.radians(yaw0)))
    since = g.size()
    smp.order(g, s["i"], "sail %.0f %.0f" % back, s["name"], 60, wait_end=False)
    if walk:
        walk()
    if shots_prefix:
        for k in range(6):
            time.sleep(0.5)
            p.shot("%s_turn%d" % (shots_prefix, k))
    m = g.wait(r"shiplog: end %s what=\S+ how=\S+[^\n]*" % re.escape(s["name"]), 60, since)
    return r, (smp.parse_end(m.group(0)) if m else None)


def ride(p):
    """Troops and the King aboard; the ship sails out and turns sharply; the King walked on the deck meanwhile."""
    g = p.g
    s = p.ship(0)
    print("ship %s at %.0f %.0f landed %s" % (s["name"], s["x"], s["y"], s["landed"]))
    g.send(["vl.SpawnUnit Swordsman 6", "vl.SpawnUnit Archer 3"])
    time.sleep(1.5)
    g.ask(["vl.Ship #%d put heroes" % s["i"], "vl.Ship #%d put all" % s["i"]], 1.0)
    g.send(["vl.Mode hero"])
    time.sleep(1.5)
    p.shot("ride_aboard")
    since = g.size()
    g.send("vl.Deck track aboard 70")
    time.sleep(0.5)

    def walk():
        # the King walks toward the bow and back while it turns (the camera turns with the ship: the keys hold their way)
        g.send("vl.Deck steer 1 0 2.0")
        time.sleep(2.3)
        g.send("vl.Deck steer -1 0.2 1.5")
    out, turn = sail_turn(p, s, "ride", walk=walk)
    g.send("vl.Deck stop")
    time.sleep(0.8)
    tr = p.tracks(since)
    for t in tr:
        print("track: %(unit)s on %(ship)s: frames %(frames)d standing %(standing)d, ship went %(went).1f m turned %(turned).0f; body max %(max).3f cm/frame drift %(drift).3f; cam %(cam)s" % t)
    print("the sail out: %s; the turn: %s" % (smp.summary(dict(out, arrived=True)) if out else "?", smp.summary(dict(turn, arrived=True)) if turn else "?"))
    st = state(p)
    print("after: played on %s riding %s local %.0f,%.0f" % (st["played"]["on"], st["played"]["riding"], st["played"]["lx"], st["played"]["ly"]))


FRAME = re.compile(r"deck track f: (.*?) t=([\d.]+) ship=([-\d]+),([-\d]+) yaw=([-\d.]+) local=([-\d.]+),([-\d.]+),([-\d.]+) d=([\d.]+) still=(\d) cam=([-\d.]+),([-\d.]+),([-\d.]+)")


def camera(p):
    """The King standing on the deck in the hero view, out in open water, while the ship makes a sharp turn: every
    frame of his body and the camera in the ship's own space (vl.Deck track played ... verbose)."""
    g = p.g
    s, sh, st = own_ship(p)
    if st["played"]["on"] != s["name"]:
        g.ask(["vl.Ship #%d put heroes" % s["i"]], 0.8)
    g.send(["vl.Mode hero"])
    chart = smp.Chart(g.ask("vl.Ship #%d chart 120" % s["i"], 2.0), (s["x"], s["y"]))
    tg = smp.pick_targets(chart, (s["x"], s["y"]))
    smp.order(g, s["i"], "sail %.0f %.0f" % tuple(tg["open"]), s["name"], 150)
    s = p.refresh(s)
    since = g.size()
    g.send("vl.Deck track played 14 verbose")
    time.sleep(1.0)
    yaw0 = s["yaw"]
    back = (s["x"] - 3000.0 * math.cos(math.radians(yaw0)), s["y"] - 3000.0 * math.sin(math.radians(yaw0)))
    smp.order(g, s["i"], "sail %.0f %.0f" % back, s["name"], 30, wait_end=False)
    for k in range(4):
        time.sleep(0.6)
        p.shot("camera_turn%d" % k)
    time.sleep(10.0)
    rows = [m.groups() for m in FRAME.finditer(g.text(since))]
    prev = None
    worst = (0.0, None)
    body = 0.0
    turned = 0.0
    for r in rows:
        cam = (float(r[10]), float(r[11]), float(r[12]))
        if prev:
            d = math.dist(cam, prev[0])
            turned += abs((float(r[4]) - prev[1] + 180.0) % 360.0 - 180.0)
            if d > worst[0]:
                worst = (d, r[1])
            if r[9] == "1":
                body = max(body, float(r[8]))
        prev = (cam, float(r[4]))
    print("camera: %d frames, the ship turned %.0f deg; the King standing: body max %.3f cm a frame; camera in the ship's space: max %.2f cm a frame (at t=%s)" % (len(rows), turned, body, worst[0], worst[1]))
    for t in p.tracks(since):
        print("track: %(unit)s: frames %(frames)d standing %(standing)d, turned %(turned).0f; body max %(max).3f drift %(drift).3f; cam %(cam)s" % t)


def cross(p):
    """Two ships of the player's lying side by side at sea: the King walks over the side from one deck onto the other,
    and back."""
    g = p.g
    s, sh, st = own_ship(p)
    if st["played"]["on"] != s["name"]:
        g.ask(["vl.Ship #%d put heroes" % s["i"]], 0.8)
        g.send(["vl.Mode hero"])
        time.sleep(1.0)
    if sh["landed"]:
        chart = smp.Chart(g.ask("vl.Ship #%d chart 120" % s["i"], 2.0), (s["x"], s["y"]))
        tg = smp.pick_targets(chart, (s["x"], s["y"]))
        smp.order(g, s["i"], "sail %.0f %.0f" % tuple(tg["open"]), s["name"], 150)
    st = state(p)
    sh = st["ships"][s["name"]]
    yaw = sh["yaw"]
    side = (-math.sin(math.radians(yaw)), math.cos(math.radians(yaw)))       # starboard (+Y of the hull)
    off = 344.0 + 350.0 + 55.0
    t = g.ask("vl.Ship spawn galleon 0 %.0f %.0f %.0f" % (sh["x"] + side[0] * off, sh["y"] + side[1] * off, yaw), 1.5)
    m = re.search(r"vl.Ship spawn: (\S+) \((.*?)\)[^\n]*", t)
    print("cross: alongside %s: %s" % (s["name"], m.group(0) if m else "none"))
    if not m:
        return
    since = g.size()
    st = goto(p, 0.0, sh["half"] - 30.0, max_s=8.0)
    st = push(p, 0.0, 1.0, 1.0)
    print("cross: over the side: on %s riding %s local %.0f,%.0f" % (st["played"]["on"], st["played"]["riding"], st["played"]["lx"], st["played"]["ly"]))
    p.shot("cross_over")
    if st["played"]["on"] == m.group(1):
        st = goto(p, 0.0, -(st["ships"][m.group(1)]["half"] - 30.0), max_s=8.0)
        st = push(p, 0.0, -1.0, 1.0)
        print("cross: and back: on %s riding %s" % (st["played"]["on"], st["played"]["riding"]))
    for ln in log_since(p, since):
        print("  " + ln)


def castoff(p):
    """Foes on the deck of a landed ship (the player's, nobody of its side aboard to fight them... a defender holds it):
    the ship sails; THE RULE: the boarders leap ashore, nobody rides along."""
    g = p.g
    s, sh, st = own_ship(p)
    if not sh["landed"]:
        dock_home(p, s)
        s, sh, st = own_ship(p)
    if not sh["plank"]:
        print("castoff: not landed: skipped")
        return
    foot = sh["plank"][0]["world"]
    g.send(["vl.SpawnUnit Archer 2"])
    time.sleep(1.0)
    g.ask(["vl.Ship #%d put all" % s["i"]], 0.6)
    g.send(["vl.SpawnTeam Archer 1 %.0f %.0f 2" % (foot[0], foot[1])])
    time.sleep(1.0)
    since = g.size()
    g.ask("vl.Ship #%d storm near 20" % s["i"], 0.5)
    t0 = time.time()
    while time.time() - t0 < 15:
        st = state(p)
        if len([h for h in st["hands"] if h["ship"] == s["name"] and h["stage"] == 2]) >= 1:
            break
        time.sleep(0.5)
    print("castoff: %d boarder(s) on the deck" % len([h for h in st["hands"] if h["ship"] == s["name"] and h["stage"] == 2]))
    chart = smp.Chart(g.ask("vl.Ship #%d chart 120" % s["i"], 2.0), (s["x"], s["y"]))
    tg = smp.pick_targets(chart, (s["x"], s["y"]))
    smp.order(g, s["i"], "sail %.0f %.0f" % tuple(tg["open"]), s["name"], 10, wait_end=False)
    time.sleep(3.0)
    st = state(p)
    print("castoff: under sail: %d deck hand(s) left on it" % len([h for h in st["hands"] if h["ship"] == s["name"]]))
    for ln in log_since(p, since, r"(?:ship|deck): [^\n]*(?:leap|casts off|is on the deck)[^\n]*")[:6]:
        print("  " + ln)
    g.send("vl.Ship #%d stop" % s["i"])


def dock_home(p, s):
    if s["land"] and s["land"] != (0.0, 0.0):
        r = smp.order(p.g, s["i"], "sail %.0f %.0f" % s["land"], s["name"], 150)
        print("dock home: %s" % (smp.summary(dict(r, arrived=r["landed"] > 0)) if r else "no record"))


def storm(p):
    """Foes storm the King's ship at its pier; the King (played, on its deck) fights them."""
    g = p.g
    s, sh, st = own_ship(p)
    if not sh["landed"]:
        dock_home(p, s)
        s, sh, st = own_ship(p)
    if st["played"]["on"] != s["name"] and sh["plank"]:
        st = walk_up(p, sh)
    foot = sh["plank"][0]["world"] if sh["plank"] else None
    if not foot:
        print("storm: not landed: skipped")
        return
    print("storm: the King on %s riding %s" % (st["played"]["on"], st["played"]["riding"]))
    since = g.size()
    g.send(["vl.Draw 1", "vl.SpawnTeam Swordsman 1 %.0f %.0f 3" % (foot[0], foot[1])])
    time.sleep(1.0)
    print("  " + (re.findall(r"ship: storm [^\n]*", g.ask("vl.Ship #%d storm near 20" % s["i"], 0.5)) or ["?"])[0])
    t0 = time.time()
    hp0 = st["played"]["health"]
    shot_at = 0.0
    while time.time() - t0 < 45:
        st = state(p)
        foes = [h for h in st["hands"] if h["ship"] == s["name"] and h["team"] == 1 and h["stage"] == 2 and h["health"] > 0]
        if not foes and time.time() - t0 > 14:
            break
        pl = st["played"]
        if foes and pl and pl["on"] == s["name"]:
            f = min(foes, key=lambda h: math.hypot(h["lx"] - pl["lx"], h["ly"] - pl["ly"]))
            d = math.hypot(f["lx"] - pl["lx"], f["ly"] - pl["ly"])
            if d > 130:
                g.send("vl.Deck steer %.3f %.3f 0.25" % ((f["lx"] - pl["lx"]) / d, (f["ly"] - pl["ly"]) / d))
            else:
                g.send("vl.Attack")
            if time.time() - shot_at > 4.0:
                shot_at = time.time()
                p.shot("storm_%02d" % int(time.time() - t0))
        time.sleep(0.3)
    st = state(p)
    print("storm: the King's health %.0f -> %.0f, on %s; deck hands now %d" % (hp0, st["played"]["health"], st["played"]["on"], len([h for h in st["hands"] if h["ship"] == s["name"]])))
    for ln in log_since(p, since, r"(?:deck|ship): [^\n]*(?:storm|is on the deck|fights|CAPTURED|leap|deck hands)[^\n]*")[:16]:
        print("  " + ln)


def capture(p):
    """The King walks up an enemy ship's gangplank alone: nobody aboard, it is his; then off it again."""
    g = p.g
    t = g.ask("vl.Ship spawn troop 1", 1.5)
    print("spawn: %s" % (re.findall(r"vl.Ship spawn: [^\n]*", t) or ["?"])[0])
    time.sleep(1.0)
    st = state(p)
    foes = [sh for sh in st["ships"].values() if sh["team"] == 1 and sh["planks"]]
    if not foes:
        print("capture: no enemy ship landed: skipped")
        return
    fs = foes[-1]
    since = g.size()
    st = walk_up(p, fs, 120.0)
    time.sleep(1.0)
    st = state(p)
    p.shot("capture")
    sh = st["ships"].get(fs["name"])
    print("capture: the King on %s riding %s; %s is team %s" % (st["played"]["on"], st["played"]["riding"], fs["name"], sh["team"] if sh else "?"))
    st = walk_down(p, fs["name"])
    print("capture: off again: on %s" % st["played"]["on"])
    for ln in log_since(p, since, r"(?:deck|ship): [^\n]*(?:comes onto|steps off|CAPTURED)[^\n]*"):
        print("  " + ln)


def sink(p):
    """The King walked on his ship at sea with troops aboard: the hull is holed and it goes down with them (a free
    camera off its side watches: the bodies must go down with the deck, not hang in the air)."""
    g = p.g
    s, sh, st = own_ship(p)
    g.send(["vl.SpawnUnit Swordsman 4"])
    time.sleep(1.0)
    g.ask(["vl.Ship #%d put heroes" % s["i"], "vl.Ship #%d put all" % s["i"]], 0.8)
    g.send(["vl.Mode hero"])
    chart = smp.Chart(g.ask("vl.Ship #%d chart 120" % s["i"], 2.0), (s["x"], s["y"]))
    tg = smp.pick_targets(chart, (s["x"], s["y"]))
    smp.order(g, s["i"], "sail %.0f %.0f" % tuple(tg["open"]), s["name"], 12, wait_end=False)
    time.sleep(6.0)
    g.send("vl.Deck steer 1 0 1.0")
    time.sleep(0.5)
    st = state(p)
    sh = st["ships"][s["name"]]
    side = (-math.sin(math.radians(sh["yaw"])), math.cos(math.radians(sh["yaw"])))
    cam = (sh["x"] + side[0] * 2600.0, sh["y"] + side[1] * 2600.0, sh["z"] + 700.0)
    view = "vl.View free %.0f %.0f %.0f -14 %.0f 55" % (cam[0], cam[1], cam[2], math.degrees(math.atan2(-side[1], -side[0])))
    since = g.size()
    g.send(["vl.Ship #%d stop" % s["i"], "vl.Harbour hurt 99999 0"])
    time.sleep(0.2)
    g.send(view)
    for k in range(6):
        g.send(view)
        time.sleep(0.15)
        p.shot("sink_%d" % k)
    st = state(p)
    pl = st["played"]
    print("sink: played %s health %.0f on %s movement %d ticking %d" % (pl["name"], pl["health"], pl["on"], pl["mode"], pl["ticking"]))
    for ln in log_since(p, since, r"(?:ship|deck)[^\n]*(?:sinks|leap|fell|rides|no longer)[^\n]*")[:6]:
        print("  " + ln)
    g.send("vl.View follow")


def kinds(p):
    """A galleon, a Hulk and a scout boat of the player's: troops aboard, out and a sharp turn, measured; home, unload."""
    g = p.g
    for kind in ("transport", "galleon", "scout"):
        t = g.ask("vl.Ship spawn %s 0" % kind, 1.5)
        m = re.search(r"vl.Ship spawn: (\S+) \((.*?)\)[^\n]*", t)
        print("spawn %s: %s" % (kind, m.group(0) if m else "none"))
        if not m:
            continue
        s = next((c for c in g.ships() if c["name"] == m.group(1)), None)
        if not s:
            continue
        g.send(["vl.SpawnUnit Swordsman 4", "vl.SpawnUnit Archer 2"])
        time.sleep(1.2)
        g.ask(["vl.Ship #%d put all" % s["i"]], 1.0)
        since = g.size()
        g.send(["vl.Mode overview", "vl.Look %.0f %.0f 0.25" % (s["x"], s["y"]), "vl.Deck track aboard 60"])
        time.sleep(0.4)
        out, turn = sail_turn(p, s, "kind_%s" % kind)
        g.send("vl.Deck stop")
        time.sleep(0.6)
        tr = [t for t in p.tracks(since) if s["name"] in t["ship"]]
        if tr:
            print("%s: %d aboard tracked, ship went %.1f m turned %.0f deg; body max %.3f cm/frame, drift %.3f cm; the turn: %s" % (kind, len(tr), tr[0]["went"], tr[0]["turned"],
                  max(x["max"] for x in tr), max(x["drift"] for x in tr), smp.summary(dict(turn, arrived=True)) if turn else "?"))
        dock_home(p, s)
        s2 = p.refresh(s)
        since = g.size()
        n = g.ask("vl.Ship #%d unload" % s2["i"], 0.5)
        m2 = g.wait(r"ship: landing done: [^\n]*", 60, since)
        print("%s: unload: %s" % (kind, m2.group(0) if m2 else "NO RECORD (%s)" % (re.findall(r"ship: (?:unload|[^\n]*by two)[^\n]*", n) or ["?"])[0]))
        for ln in re.findall(r"ship: [^\n]*by two gangplanks[^\n]*", g.text(since)):
            print("  " + ln)


def heroes(p):
    """Jonathan and the Spy, each played, up the gangplank, about the deck, down and up again."""
    g = p.g
    for who in ("Jonathan", "Spy"):
        if who == "Jonathan":
            g.send(["vl.Jonathan spawn"])
            time.sleep(1.5)
            g.send(["vl.Jonathan play"])
        else:
            g.send(["vl.SpawnUnit Spy 1"])
            time.sleep(1.5)
            names = re.findall(r"vl.SpawnUnit: (Spy[^\n]*?) at", g.text(0))
            if names:
                g.send("vl.Control %s" % names[-1].replace(" ", "_"))
        time.sleep(1.2)
        g.send("vl.Mode hero")
        time.sleep(1.0)
        st = state(p)
        print("%s: played %s" % (who, st["played"]["name"] if st["played"] else "?"))
        plank(p)
        p.shot("hero_%s" % who.lower())


SCENARIOS = {"plank": plank, "side": side, "ride": ride, "camera": camera, "cross": cross, "castoff": castoff, "storm": storm, "capture": capture, "sink": sink, "kinds": kinds, "heroes": heroes}


def ridecam(p):
    """As ride, the camera of the King played taken every frame (verbose): where in the trip its biggest jumps in the
    ship's space come (at the quay, its buildings close by: the camera arm's own collision; at sea: none)."""
    g = p.g
    s, sh, st = own_ship(p)
    if st["played"]["on"] != s["name"]:
        g.ask(["vl.Ship #%d put heroes" % s["i"]], 0.8)
    g.send(["vl.Mode hero"])
    time.sleep(1.5)
    since = g.size()
    g.send("vl.Deck track played 70 verbose")
    time.sleep(0.5)

    def walk():
        g.send("vl.Deck steer 1 0 2.0")
        time.sleep(2.3)
        g.send("vl.Deck steer -1 0.2 1.5")
    sail_turn(p, s, None, walk=walk)
    g.send("vl.Deck stop")
    time.sleep(0.8)
    rows = [m.groups() for m in FRAME.finditer(g.text(since))]
    jumps = []
    prev = None
    for r in rows:
        cam = (float(r[10]), float(r[11]), float(r[12]))
        if prev:
            d = math.dist(cam, prev[0])
            moved = math.hypot(float(r[2]) - prev[1][0], float(r[3]) - prev[1][1])
            jumps.append((d, r[1], r[9], moved, float(r[2]), float(r[3])))
        prev = (cam, (float(r[2]), float(r[3])))
    jumps.sort(reverse=True)
    print("ridecam: %d frames; the biggest camera steps in the ship's space (cm, t, standing, ship moved cm that frame, ship at):" % len(rows))
    for j in jumps[:8]:
        print("  %.1f cm at t=%s standing=%s ship moved %.1f at %.0f,%.0f, %.0f m from where it lay" % (j[0], j[1], j[2], j[3], j[4], j[5], math.hypot(j[4] - s["x"], j[5] - s["y"]) / 100.0))
    big = [j for j in jumps if j[0] > 10.0]
    print("ridecam: %d frames with a step over 10 cm; of those %d within 40 m of the quay" % (len(big), len([j for j in big if math.hypot(j[4] - s["x"], j[5] - s["y"]) < 4000.0])))


SCENARIOS["ridecam"] = ridecam


def mastcam(p):
    """(2026-12-02, shipfix) The hero camera by the mast and the stern castle, the King standing on his ship's deck:
    shots with the ship's camera boxes off (vl.Deck.CamBoxes 0, as before) and on; then the view swung slowly round
    past the mast with them on, every frame of the camera in the ship's space (its biggest steps: no jitter)."""
    g = p.g
    s, sh, st = own_ship(p)
    if st["played"]["on"] != s["name"]:
        g.ask(["vl.Ship #%d put heroes" % s["i"]], 0.8)
    g.send(["vl.Mode hero"])
    time.sleep(1.5)
    st = goto(p, -700.0, -215.0, max_s=8.0)
    st = goto(p, -380.0, -215.0, max_s=8.0)
    yaw = state(p)["ships"][s["name"]]["yaw"]

    def views(prefix, offs, pitch, dist):
        for cb in (0, 1):
            g.send("vl.Deck.CamBoxes %d" % cb)
            for off in offs:
                g.send("vl.Orbit %.1f %.1f %.0f" % (yaw + off, pitch, dist))
                time.sleep(0.7)
                p.shot("%s_cb%d_%+04d" % (prefix, cb, off))
    # aft of the mast (it stands at x 0.4..1.4 m), looking aft: the arm reaches forward past the mast
    st = goto(p, -150.0, 0.0, max_s=8.0)
    print("mastcam: the King at local %.0f,%.0f,%.0f" % (st["played"]["lx"], st["played"]["ly"], st["played"]["lz"]))
    views("mast", (150, 170, 180, 190, 210), -12.0, 480.0)
    # before the stern castle (its front wall at x -5.75 m), looking forward: the arm reaches into the castle
    st = goto(p, -430.0, 60.0, max_s=8.0)
    print("mastcam: the King at local %.0f,%.0f,%.0f" % (st["played"]["lx"], st["played"]["ly"], st["played"]["lz"]))
    views("castle", (-25, 0, 25), -14.0, 480.0)
    # the sweep: by the mast again, the view swung from 120 to 240 degrees off the bow in 6 s, every frame tracked
    st = goto(p, -150.0, 0.0, max_s=8.0)
    for cb in (0, 1):
        g.send(["vl.Deck.CamBoxes %d" % cb, "vl.Orbit %.1f -12 480" % (yaw + 120.0)])
        time.sleep(0.8)
        since = g.size()
        g.send("vl.Deck track played 8 verbose")
        t0 = time.time()
        while time.time() - t0 < 6.0:
            a = 120.0 + 120.0 * (time.time() - t0) / 6.0
            g.send("vl.Orbit %.1f -12 480" % (yaw + a))
            time.sleep(0.04)
        time.sleep(2.5)
        rows = [m.groups() for m in FRAME.finditer(g.text(since))]
        steps = []
        prev = None
        for r in rows:
            cam = (float(r[10]), float(r[11]), float(r[12]))
            if prev:
                steps.append(math.dist(cam, prev))
            prev = cam
        steps.sort(reverse=True)
        print("mastcam sweep, camera boxes %d: %d frames; the camera's biggest steps in the ship's space (cm): %s; frames over 40 cm: %d" % (
            cb, len(rows), ", ".join("%.0f" % x for x in steps[:6]), len([x for x in steps if x > 40.0])))
    g.send("vl.Deck.CamBoxes 1")


SCENARIOS["mastcam"] = mastcam


FIG = re.compile(r"deck track figure: (.*?) on (.*?): standing (\d+) frames, (\d+) seen; the figure as drawn in the ship's space: max ([\d.]+) cm a frame \(mean ([\d.]+)\), drift ([\d.]+) cm, frames it moved over 1 cm (\d+); the camera (\d+) m off")


def figures(p, since):
    return [dict(unit=m.group(1), ship=m.group(2), standing=int(m.group(3)), seen=int(m.group(4)), max=float(m.group(5)), mean=float(m.group(6)), drift=float(m.group(7)),
                 hops=int(m.group(8)), eye=float(m.group(9))) for m in FIG.finditer(p.g.text(since))]


def jitter(p):
    """2026-12-07, the owner: the troops aboard "glitching when you look at them while the boat's moving" (the heroes do
    not). Not the capsules (they ride the hull exactly) but the figures as drawn, taken in the ship's space every frame
    while it sails out and turns, in turns of a few seconds: the rig's carried fix off (vl.Opt.RigCarried 0, as before)
    and on; with every troop counted 'far' (vl.Opt.RigFarDist 1 m, none culled) and as the game is, the overview camera
    over the ship at its usual zoom (beyond 75 m: the far troops were posed 20-30 times a second)."""
    g = p.g
    s = p.ship(0)
    print("ship %s at %.0f %.0f landed %s" % (s["name"], s["x"], s["y"], s["landed"]))
    g.send(["vl.SpawnUnit Swordsman 8", "vl.SpawnUnit Archer 4"])
    time.sleep(1.5)
    g.ask(["vl.Ship #%d put heroes" % s["i"], "vl.Ship #%d put all" % s["i"]], 1.0)
    g.send(["vl.Mode overview", "vl.Look %.0f %.0f 0.4" % (s["x"], s["y"])])
    time.sleep(2.0)
    p.shot("jitter_aboard")
    chart = smp.Chart(g.ask("vl.Ship #%d chart 120" % s["i"], 2.0), (s["x"], s["y"]))
    deep = chart.nearest_open(s["x"], s["y"], deep=True)       # (from a harbour's slip: its water is not 'open')
    t = smp.pick_targets(chart, chart.world(*deep) if deep else (s["x"], s["y"]))
    rows = []
    modes = [("far", 0), ("far", 1), ("game", 0), ("game", 1)]
    k = 0

    def segment(mode, carried, secs, shots=None):
        s2 = p.refresh(s)
        far = mode == "far"
        g.send(["vl.Opt.RigCarried %d" % carried, "vl.Opt.RigFarDist %d" % (100 if far else 7500), "vl.Opt.RigCullMargin %d" % (10000000 if far else 900),
                "vl.Look %.0f %.0f 0.4" % (s2["x"], s2["y"])])
        time.sleep(0.6)
        since = g.size()
        g.send("vl.Deck track aboard %.1f" % secs)
        if shots:
            for n in range(6):
                time.sleep(secs / 7.0)
                p.shot("%s%d" % (shots, n))
        elif far:
            time.sleep(secs + 0.2)
        else:
            # as a player watches it: the overview camera kept over the ship (each look glides there)
            end = time.time() + secs + 0.2
            while time.time() < end:
                s3 = p.refresh(s)
                g.send("vl.Look %.0f %.0f 0.4" % (s3["x"], s3["y"]))
                time.sleep(0.3)
        time.sleep(0.6)
        fs = [f for f in figures(p, since) if f["seen"] > 10 and "King" not in f["unit"] and "Jonathan" not in f["unit"]]
        tr = p.tracks(since)
        if fs:
            row = dict(mode=mode, carried=carried, n=len(fs), max=max(f["max"] for f in fs), mean=sum(f["mean"] for f in fs) / len(fs), hops=sum(f["hops"] for f in fs),
                       frames=sum(f["seen"] for f in fs), eye=sum(f["eye"] for f in fs) / len(fs), body=max((x["max"] for x in tr), default=-1.0),
                       went=max((x["went"] for x in tr), default=0.0), turned=max((x["turned"] for x in tr), default=0.0))
            rows.append(row)
            print("  %-4s carried=%d: %2d troops, %5d frames seen, camera %3.0f m, ship went %5.1f m turned %3.0f deg; figure in the ship's space max %6.2f cm/frame mean %.3f, frames over 1 cm %4d; capsule max %.3f" % (
                mode, carried, row["n"], row["frames"], row["eye"], row["went"], row["turned"], row["max"], row["mean"], row["hops"], row["body"]))

    for leg, goal in (("out", t["open"]), ("turn", None)):
        s = p.refresh(s)
        if goal is None:
            yaw0 = s["yaw"]
            goal = None
            chart = smp.Chart(g.ask("vl.Ship #%d chart 120" % s["i"], 2.0), (s["x"], s["y"]))
            for d in (15000.0, 12000.0, 9000.0, 6000.0, 4000.0):
                q = (s["x"] - d * math.cos(math.radians(yaw0)), s["y"] - d * math.sin(math.radians(yaw0)))
                if chart.at(*chart.cell(*q)) in " o":
                    goal = q
                    break
            goal = goal or (s["x"] - 3000.0 * math.cos(math.radians(yaw0)), s["y"] - 3000.0 * math.sin(math.radians(yaw0)))
        print("leg %s: sail to %.0f %.0f" % (leg, goal[0], goal[1]))
        since = smp.order(g, s["i"], "sail %.0f %.0f" % tuple(goal), s["name"], 0, wait_end=False)
        end = time.time() + 120
        while time.time() < end and not re.search(r"shiplog: end %s what=" % re.escape(s["name"]), g.text(since)):
            mode, carried = modes[k % 4]
            shots = ("jitter_%s_%s%d_" % (leg, mode, carried)) if leg == "turn" and mode == "game" and k < 8 else None
            segment(mode, carried, 4.0, shots)
            k += 1
    g.send(["vl.Opt.RigCarried 1", "vl.Opt.RigFarDist 7500", "vl.Opt.RigCullMargin 900"])
    for mode in ("far", "game"):
        for carried in (0, 1):
            rr = [r for r in rows if r["mode"] == mode and r["carried"] == carried]
            if rr:
                print("SUMMARY %-4s carried=%d: %d segments, %d troop-frames; figure in the ship's space max %.2f cm/frame, mean %.3f; frames over 1 cm %d (%.1f%%); camera %.0f m" % (
                    mode, carried, len(rr), sum(r["frames"] for r in rr), max(r["max"] for r in rr), sum(r["mean"] for r in rr) / len(rr), sum(r["hops"] for r in rr),
                    100.0 * sum(r["hops"] for r in rr) / max(1, sum(r["frames"] for r in rr)), sum(r["eye"] for r in rr) / len(rr)))


def unload(p):
    """Home, docked, unloaded: everyone off the ship's frame, walking on the ground again."""
    g = p.g
    s = p.refresh(p.ship(0))
    dock_home(p, s)
    s = p.refresh(s)
    since = g.size()
    g.ask("vl.Ship #%d unload" % s["i"], 0.5)
    m = g.wait(r"ship: landing done: [^\n]*", 90, since)
    print("unload: %s" % (m.group(0) if m else "NO RECORD"))
    time.sleep(3.0)
    st = state(p)
    for name, sh in st["ships"].items():
        print("after unload: ship %s: %d in its frame, %d aboard, %d riders" % (name, sh["inframe"], sh["aboard"], sh["riders"]))
    p.shot("unloaded")


SCENARIOS["jitter"] = jitter
SCENARIOS["unload"] = unload


def herofp(p):
    """The King played aboard in the hero view, third person then first person (V), walked on the deck while the ship
    sails out and turns: his body, figure and camera in the ship's space (vl.Deck track played)."""
    g = p.g
    s = p.refresh(p.ship(0))
    st = state(p)
    if not st["played"] or st["played"]["on"] != s["name"]:
        g.ask(["vl.Ship #%d put heroes" % s["i"]], 1.0)
    for view in ("third", "first"):
        g.send(["vl.Mode hero", "vl.FirstPerson %d" % (1 if view == "first" else 0)])
        time.sleep(1.5)
        since = g.size()
        g.send("vl.Deck track played 40")
        time.sleep(0.3)

        def walk():
            g.send("vl.Deck steer 1 0 2.0")
            time.sleep(2.3)
            g.send("vl.Deck steer -1 0.2 1.5")
        sail_turn(p, p.refresh(s), "hero_%s" % view, walk=walk)
        g.send("vl.Deck stop")
        time.sleep(0.8)
        for t in p.tracks(since):
            print("%s person: %s: frames %d standing %d, ship went %.1f m turned %.0f; body max %.3f cm/frame drift %.3f; cam %s" % (
                view, t["unit"], t["frames"], t["standing"], t["went"], t["turned"], t["max"], t["drift"], t["cam"]))
        for f in figures(p, since):
            print("%s person: %s figure max %.3f cm/frame mean %.4f, over 1 cm %d" % (view, f["unit"], f["max"], f["mean"], f["hops"]))
        st = state(p)
        print("%s person after: on %s riding %s local %.0f,%.0f" % (view, st["played"]["on"], st["played"]["riding"], st["played"]["lx"], st["played"]["ly"]))
    g.send(["vl.FirstPerson 0", "vl.Mode overview"])


SCENARIOS["herofp"] = herofp
