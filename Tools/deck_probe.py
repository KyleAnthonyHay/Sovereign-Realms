#!/usr/bin/env python3
"""The deck frame, measured in a running game (2026-12-02, the owner: "them and the boat are one entity, and then
they're moving on top of the boat"). One standalone game (Tools/ship_move_probe.py's Game: the editor's binaries,
-game, its own inbox and log; VL_PROBE_PROJECT picks the checkout). vl.Deck track takes the units aboard (and the
camera of the unit played) in the ship's own space every frame: standing, a unit's feet must not move there however
the ship moves, turns and bobs (VLTroopShipDeckFrame.cpp).

    Tools/.venv/Scripts/python Tools/deck_probe.py [map] [--tag NAME] [--only a,b,...] [--shots DIR]

Scenarios (--only): ride (the heroes and troops seated, the ship sails out and turns sharply, the King played in the
hero view), walk (the King walked on the deck in the hero view while it sails and turns), plank (off by the
gangplank and back on), side (over the side onto the pier), storm (boarders, the hero fights them), capture, sink,
kinds (a galleon, a Hulk and a scout boat: seated, sailing and turning, landing at a pier).
"""
import math
import os
import re
import shutil
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ship_move_probe as smp  # noqa: E402

TRACK = re.compile(r"deck track: (.*?) on (.*?): frames (\d+) \(standing (\d+)\), the ship went ([\d.]+) m and turned (\d+) deg; feet in the ship's space while standing: max ([\d.]+) cm a frame \(mean ([\d.]+)\), drift ([\d.]+) cm; camera in the ship's space: (.*)")
RIDER = re.compile(r"deck: (.*)")


class Probe:
    def __init__(self, tag, shots):
        self.g = smp.Game("deck_" + tag)
        self.tag = tag
        self.shots = shots
        self.results = []
        os.makedirs(shots, exist_ok=True)

    def shot(self, name, ui=False):
        self.g.send("vl.Shot deck_%s_%s%s" % (self.tag, name, " ui" if ui else ""))
        time.sleep(0.6)
        src = os.path.join(smp.SAVED, "Screenshots", "VL", "deck_%s_%s.png" % (self.tag, name))
        for _ in range(20):
            if os.path.exists(src):
                break
            time.sleep(0.25)
        if os.path.exists(src):
            shutil.copy(src, os.path.join(self.shots, "%s_%s.png" % (self.tag, name)))

    def tracks(self, since):
        out = []
        for m in TRACK.finditer(self.g.text(since)):
            out.append(dict(unit=m.group(1), ship=m.group(2), frames=int(m.group(3)), standing=int(m.group(4)), went=float(m.group(5)), turned=float(m.group(6)),
                            max=float(m.group(7)), mean=float(m.group(8)), drift=float(m.group(9)), cam=m.group(10)))
        return out

    def ship(self, team=0, kind=None):
        for s in self.g.ships():
            if s["team"] == team and (kind is None or kind in s["name"]):
                return s
        return None

    def refresh(self, s):
        return next((c for c in self.g.ships() if c["name"] == s["name"]), s)


def open_map(p, key):
    g = p.g
    if not g.wait(r"LogSovereignRealms", 240):
        raise RuntimeError("the game did not start")
    time.sleep(4.0)
    g.send(["vl.Opt.IdleThrottle 0"])
    since = g.size()
    g.send("vl.Map %s" % key, 120)
    if not g.wait(r"match started on", 240, since):
        raise RuntimeError("no match")
    time.sleep(5.0)
    g.map = key
    g.send(["vl.AIForce 1 off", "vl.Fog 0", "vl.Ship.Log 1", "vl.Deck.Log 1"])
    time.sleep(0.5)


import deck_scenarios  # noqa: E402

SCENARIOS = deck_scenarios.SCENARIOS


def main(argv):
    key = "sunderedisles"
    tag = "run"
    only = list(SCENARIOS)
    shots = os.path.join(r"C:\Dev\SR-batch-1202\shots\deckframe")
    args = list(argv)
    if "--tag" in args:
        tag = args[args.index("--tag") + 1]
    if "--only" in args:
        only = args[args.index("--only") + 1].split(",")
    if "--shots" in args:
        shots = args[args.index("--shots") + 1]
    if args and not args[0].startswith("--"):
        key = args[0]
    p = Probe(tag, shots)
    try:
        open_map(p, key)
        for name in only:
            print("==== %s" % name)
            SCENARIOS[name](p)
    finally:
        p.g.stop()
    errs = [ln for ln in p.g.text(0).splitlines() if re.search(r"Error:|Ensure|Assertion|Fatal|Warning: .*SovereignRealms", ln) and "LogPython" not in ln and "LogAssetRegistry" not in ln]
    print("log errors/ensures: %d" % len(errs))
    for ln in errs[:20]:
        print("  " + ln[:240])
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
