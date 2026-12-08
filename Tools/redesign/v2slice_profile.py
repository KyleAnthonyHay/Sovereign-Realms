#!/usr/bin/env python3
"""Where the V2 slice's frame goes: the 300 m view at noon in a plain match with 200 troops, after a warm-up block, with
one thing switched off at a time (`vl.Perf` after each), then ProfileGPU's heaviest passes.

    python Tools/redesign/v2slice_profile.py [map key of look_harness.MAPS, default valley2s]
"""
import os, re, sys, time
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
import look_harness as H

key = sys.argv[1] if len(sys.argv) > 1 else "valley2s"
m = H.MAPS[key]
TESTS = [("as it is", []), ("no virtual shadow maps", ["r.Shadow.Virtual.Enable 0"]), ("no shadows at all", ["r.Shadow.Virtual.Enable 1", "r.ShadowQuality 0"]),
         ("no Lumen GI or reflections", ["r.ShadowQuality 5", "r.Lumen.DiffuseIndirect.Allow 0", "r.Lumen.Reflections.Allow 0"]),
         ("no distance field AO", ["r.Lumen.DiffuseIndirect.Allow 1", "r.Lumen.Reflections.Allow 1", "r.DistanceFieldAO 0"]),
         ("no Nanite", ["r.DistanceFieldAO 1", "r.Nanite 0"]), ("no static meshes but Nanite", ["r.Nanite 1", "show StaticMeshes"])]
g = H.Game(m["url"], "v2profile")
try:
    assert g.up()
    time.sleep(10)
    g.send(["ShowHUD", "vl.Fog 0", "vl.Time scale 0", "vl.Time dawn"] + H.troops(m) + [H.view(m, "rts120")])
    time.sleep(40)
    g.send(["vl.Time noon", H.view(m, "rts300")])
    time.sleep(25)
    for name, cmds in TESTS:
        g.send(cmds)
        time.sleep(8)
        n0 = len(g.logged(r"LogSovereignRealms: perf:"))
        for _ in range(4):
            g.send(["vl.Perf"])
            time.sleep(1.0)
        rows = [[float(v) for v in re.findall(r"([\d.]+) (?:fps|ms)", l)] for l in g.logged(r"LogSovereignRealms: perf:")[n0:]]
        a = [sum(r[i] for r in rows) / len(rows) for i in range(5)] if rows else [0] * 5
        print("%-28s %5.1f fps  game %6.1f  draw %6.1f  gpu %6.1f ms" % (name, a[0], a[2], a[3], a[4]))
    g.send(["show StaticMeshes", "ProfileGPU"])
    time.sleep(6)
    rows = []
    for l in g.logged(r"^\s*[\d.]+%\s+[\d.]+ms"):
        mm = re.match(r"\s*([\d.]+)%\s+([\d.]+)ms\s+(.*)", l)
        if mm:
            rows.append((float(mm.group(2)), mm.group(3).strip()[:70]))
    for ms, nme in sorted(rows, reverse=True)[:14]:
        print("   %7.2f ms  %s" % (ms, nme))
finally:
    g.quit()
