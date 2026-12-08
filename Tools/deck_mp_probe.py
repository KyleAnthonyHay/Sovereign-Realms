#!/usr/bin/env python3
"""The deck frame in a multiplayer match (2026-12-07): a host and a joining game on this PC (the editor's binaries,
-game; VL_PROBE_PROJECT picks the checkout). The host puts troops aboard its troop ship and sails it out and round;
the joining game, its overview camera kept over that ship, takes the troops aboard in the ship's own space every frame
(vl.Deck track aboard): their capsules and their figures as drawn there (VLTroopShipDeckFrame.cpp, VLKingRig.cpp).

    Tools/.venv/Scripts/python Tools/deck_mp_probe.py [map]
"""
import os
import re
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ship_move_probe as smp  # noqa: E402
import deck_scenarios as ds  # noqa: E402


class NetGame(smp.Game):
    def __init__(self, name, extra, x):
        self.inbox = os.path.join(smp.SAVED, "VLProbe_deckmp_%s.txt" % name)
        self.log = os.path.join(smp.SAVED, "Logs", "deck_mp_%s.log" % name)
        self.name = name
        os.makedirs(os.path.dirname(self.log), exist_ok=True)
        for p in (self.inbox, self.log):
            if os.path.exists(p):
                os.remove(p)
        self.proc = subprocess.Popen([smp.EXE, smp.PROJECT, "-game", "-windowed", "-ResX=960", "-ResY=540", "-WinX=%d" % x, "-WinY=40", "-nosplash", "-unattended",
                                      "-nosound", "-VLInbox=" + os.path.basename(self.inbox), "-abslog=" + self.log, extra])


class P:
    def __init__(self, g):
        self.g = g


def main(argv):
    key = argv[0] if argv else "sunderedisles"
    host = NetGame("host", "-VLHost=%s" % key, 0)
    client = None
    try:
        if not host.wait(r"IpNetDriver listening on port", 300):
            raise RuntimeError("the host did not listen")
        client = NetGame("client", "-VLJoin=127.0.0.1", 960)
        if not host.wait(r"match started on", 900) or not client.wait(r"multiplayer: the match has started", 300):
            raise RuntimeError("no match")
        time.sleep(6.0)
        host.send(["vl.AIForce 1 off", "vl.Fog 0", "vl.Ship.Log 1"])
        client.send(["vl.Fog 0"])
        ships = host.ships()
        s = next((c for c in ships if c["team"] == 0), None)
        print("host's ship: %s at %.0f %.0f" % (s["name"], s["x"], s["y"]))
        host.send(["vl.SpawnUnit Swordsman 8", "vl.SpawnUnit Archer 4"])
        time.sleep(1.5)
        host.ask(["vl.Ship #%d put all" % s["i"]], 1.0)
        time.sleep(3.0)
        chart = smp.Chart(host.ask("vl.Ship #%d chart 120" % s["i"], 2.0), (s["x"], s["y"]))
        deep = chart.nearest_open(s["x"], s["y"], deep=True)
        t = smp.pick_targets(chart, chart.world(*deep) if deep else (s["x"], s["y"]))
        client.send(["vl.Mode overview", "vl.Look %.0f %.0f 0.4" % (s["x"], s["y"])])
        since = host.size()
        smp.order(host, s["i"], "sail %.0f %.0f" % tuple(t["open"]), s["name"], 0, wait_end=False)
        time.sleep(4.0)
        p = P(client)
        for carried in (0, 1, 0, 1):
            client.send(["vl.Opt.RigCarried %d" % carried])
            csince = client.size()
            client.send("vl.Deck track aboard 5")
            end = time.time() + 5.4
            while time.time() < end:
                sh = next((c for c in host.ships() if c["name"] == s["name"]), s)
                client.send("vl.Look %.0f %.0f 0.4" % (sh["x"], sh["y"]))
                time.sleep(0.3)
            time.sleep(0.8)
            fs = [f for f in ds.figures(p, csince) if f["seen"] > 10 and "King" not in f["unit"]]
            if fs:
                print("joining game, carried=%d: %d troops, %d frames seen, camera %.0f m; figure in the ship's space max %.2f cm/frame mean %.3f, frames over 1 cm %d" % (
                    carried, len(fs), sum(f["seen"] for f in fs), sum(f["eye"] for f in fs) / len(fs), max(f["max"] for f in fs), sum(f["mean"] for f in fs) / len(fs), sum(f["hops"] for f in fs)))
            else:
                print("joining game, carried=%d: no troop seen aboard (%s)" % (carried, re.findall(r"deck track: \d+ unit\(s\)[^\n]*", client.text(csince))))
            client.send("vl.Shot deck_mp_client_%d" % carried)
        for ln in re.findall(r"deck track: [^\n]*", client.text(0))[-3:]:
            print("  " + ln[:260])
    finally:
        for g in (client, host):
            if g:
                g.stop()
    for g in (host, client):
        if g:
            errs = [ln for ln in g.text(0).splitlines() if re.search(r"Ensure|Assertion|Fatal", ln)]
            print("%s: ensures/asserts %d" % (g.name, len(errs)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
