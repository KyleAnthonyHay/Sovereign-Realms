#!/usr/bin/env python3
"""The day and night's proof: where the sun and the moon stand, and that nothing steps (the owner, 2026-12-08: the sun
rises in the north and sets in the south, the moon across the sky from it, "a smooth transition between day and night").

    python Tools/dn_curves.py <map> [--no-curve] [--no-dusk] [--no-top] [--scale 10]

    <map>   a key of look_harness.MAPS (valley, highcliff ...): its level, focus and bearing

One game (look_harness's Game), four things, all into Saved/Screenshots/VL/sunpath/ of the project the script runs from:
    <map>_path.txt            `vl.DN.Path 16`: the sun's and the moon's compass bearing (0 north as the minimap's N, 90
                              east) and height, every sixteenth of the cycle
    <map>_curves.csv / .png   `vl.DN.Curve 1` with the cycle run --scale times as fast from the 300 m view: what the game
                              SET, a row for every second of the 1200 (the sun's and the moon's strength, the sky light,
                              the exposure, the fog's density and colour, the troops' rim, the clouds, the stars, the
                              lamps), plotted over the whole cycle and, wider, round sunset and sunrise. Each curve is
                              then searched for a step: a second whose change is over 4 % of the curve's range AND over
                              three times the change of the seconds beside it. None is the pass.
    <map>_dusk_<t>.png        the battle view with a troop standing in it every 5 s from 30 s before sunset to 60 s after, and the night
                              (780 s) to hold them against; <map>_dusk_sheet.png every 20 s; <map>_dusk_light.txt the
                              mean linear luminance of the ground in them beside the night's (dusk must not be darker
                              than the night)
    <map>_top_<t>.png         straight down from 500 m, north up, at 120 s (morning) and 480 s (evening): the shadows
                              point away from the sun, so they show which way it went
"""
import math
import os
import re
import shutil
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "Tools"))
import look_harness as H  # noqa: E402

OUT = os.path.join(ROOT, "Saved", "Screenshots", "VL", "sunpath")
CURVES = [("sunlux", "sun, lux (lit ground while 'sunlit'; the sky's glow after)"), ("moonlux", "moon, lux"), ("moonfill", "moon without shadows, lux"), ("sky", "sky light"),
          ("exposure", "exposure bias"), ("fog", "fog density"), ("foglum", "fog inscatter luminance"), ("rim", "troops' rim light"),
          ("cloud", "cloud tint"), ("stars", "stars"), ("lamps", "lamps"), ("sunup", "sun, degrees up")]


def shot(g, name):
    """A picture into OUT (look_harness's Game.shot puts them in the harness folder)."""
    src = os.path.join(H.SHOTS, name + ".png")
    if os.path.exists(src):
        os.remove(src)
    g.send(["vl.Shot " + name])
    end = time.time() + 40
    while not os.path.exists(src) and time.time() < end:
        time.sleep(0.1)
    time.sleep(0.6)
    if os.path.exists(src):
        shutil.move(src, os.path.join(OUT, name + ".png"))
        return True
    print("no picture: " + name)
    return False


def luminance(path, box=(0.0, 0.45, 0.42, 1.0)):
    """Mean linear luminance of the GROUND in a picture, 0..1: its lower left (in the battle view the grass and the path
    beside the troops: not the sky or the far haze, which stay light when the land does not, nor the torches' pool)."""
    import numpy as np
    from PIL import Image
    im = Image.open(path).convert("RGB")
    w, h = im.size
    a = np.asarray(im.crop((int(box[0] * w), int(box[1] * h), int(box[2] * w), int(box[3] * h))).resize((200, 120)), dtype=np.float64) / 255.0
    lin = np.where(a <= 0.04045, a / 12.92, ((a + 0.055) / 1.055) ** 2.4)
    return float((lin * (0.2126, 0.7152, 0.0722)).sum(axis=2).mean())


def parse(lines):
    rows = {}
    for l in lines:
        d = dict((k, float(v)) for k, v in re.findall(r"(\w+)=(-?[\d.]+)", l.split("dncurve:")[1]))
        rows[int(d["t"])] = d
    return [rows[k] for k in sorted(rows)]


def steps(rows, key):
    """The seconds at which a curve steps: (t, change, share of the range)."""
    v = [r[key] for r in rows]
    t = [r["t"] for r in rows]
    rng = max(v) - min(v)
    if rng <= 1e-9:
        return [], 0.0
    # (the change a second of the cycle: a row may be missing where a frame was long)
    d = [(v[i + 1] - v[i]) / max(t[i + 1] - t[i], 0.5) for i in range(len(v) - 1)]
    out = []
    for i, x in enumerate(d):
        near = max(abs(d[i - 1]) if i > 0 else 0.0, abs(d[i + 1]) if i + 1 < len(d) else 0.0)
        if abs(x) > 0.04 * rng and abs(x) > 3.0 * near:
            out.append((t[i + 1], x, abs(x) / rng))
    return out, max(abs(x) for x in d) / rng


def plot(rows, path, t0, t1, title):
    """The curves from t0 to t1 seconds (t1 may run past 1200: round the sunrise), each in its own band."""
    from PIL import Image, ImageDraw
    W, band, left, top = 1500, 92, 300, 44
    img = Image.new("RGB", (W, top + band * len(CURVES) + 30), (250, 250, 247))
    d = ImageDraw.Draw(img)
    d.text((12, 12), title, fill=(20, 20, 20))
    pts = [(r["t"] + (1200.0 if r["t"] < t0 and t1 > 1200.0 else 0.0), r) for r in rows]
    pts = sorted((t, r) for t, r in pts if t0 <= t <= t1)
    colours = [(214, 120, 20), (60, 100, 200), (100, 130, 220), (40, 150, 170), (120, 60, 160), (110, 110, 110), (150, 120, 90), (200, 60, 90), (90, 140, 60),
               (40, 40, 90), (190, 150, 30), (0, 0, 0)]

    def X(t):
        return left + (W - left - 20) * (t - t0) / (t1 - t0)

    for i, (key, label) in enumerate(CURVES):
        y0, y1 = top + band * i + 8, top + band * (i + 1) - 8
        v = [r[key] for _, r in pts]
        lo, hi = min(v), max(v)
        d.rectangle([left, y0, W - 20, y1], outline=(205, 205, 200))
        # (sunrise, noon, sunset, midnight)
        for mark in (0.0, 300.0, 600.0, 900.0, 1200.0):
            if t0 <= mark <= t1:
                d.line([X(mark), y0, X(mark), y1], fill=(225, 205, 205))
        d.text((12, y0 + 4), label, fill=(20, 20, 20))
        d.text((12, y0 + 24), "%.4g .. %.4g" % (lo, hi), fill=(110, 110, 110))
        if hi - lo > 1e-9:
            line = [(X(t), y1 - 3 - (y1 - y0 - 6) * (r[key] - lo) / (hi - lo)) for t, r in pts]
            d.line(line, fill=colours[i], width=2)
        if key == "sunlux":                                  # (where the sun lights the ground: a bar under its curve)
            for (t, r), (t2, _) in zip(pts, pts[1:]):
                if r["sunlit"] > 0:
                    d.line([X(t), y1 - 1, X(t2), y1 - 1], fill=(214, 120, 20), width=3)
    yb = top + band * len(CURVES) + 6
    n = 13 if t1 - t0 > 400 else 11
    for k in range(n):
        t = t0 + (t1 - t0) * k / (n - 1)
        d.text((X(t) - 12, yb), "%.0f s" % (t % 1200.0 if t != 1200.0 else 1200.0), fill=(70, 70, 70))
    img.save(path)
    print(path)


def top_view(m, height=500.0, fov=50.0):
    fx, fy, fz = m["focus"]
    return "vl.View free %.0f %.0f %.0f -89.90 -90.00 %.0f" % (fx * 100, -fy * 100, (fz + height) * 100, fov)


def main(argv):
    key = argv[0]
    m = H.MAPS[key]
    scale = float(argv[argv.index("--scale") + 1]) if "--scale" in argv else 10.0
    os.makedirs(OUT, exist_ok=True)
    g = H.Game(m["url"], "sunpath_" + key)
    try:
        if not g.up():
            print("%s did not come up (%s)" % (key, g.log))
            return 1
        time.sleep(10)
        g.send(["ShowHUD", "vl.Fog 0", "vl.Time scale 0"] + (["vl.Teleport %.0f %.0f 2200" % (m["park"][0] * 100, -m["park"][1] * 100)] if m.get("park") else [])
               + ["vl.Time noon", H.view(m, "rts300")])
        time.sleep(40)                                       # (the first minute after loading: shaders, Nanite, Lumen)
        # ---- where they stand
        g.send(["vl.DN.Path 16"])
        time.sleep(1.0)
        table = [l.split("dnpath:")[1].rstrip() for l in g.logged(r"dnpath:")]
        with open(os.path.join(OUT, key + "_path.txt"), "w") as f:
            f.write("\n".join(table) + "\n")
        print("\n".join(table))
        # ---- what is set through a whole cycle
        if "--no-curve" not in argv:
            g.send(["vl.Time 1195", "vl.DN.Curve 1", "vl.Time scale %g" % scale])
            time.sleep(1215.0 / scale + 3.0)
            g.send(["vl.DN.Curve 0", "vl.Time scale 0"])
            rows = parse(g.logged(r"dncurve:"))
            names = list(rows[0])
            with open(os.path.join(OUT, key + "_curves.csv"), "w") as f:
                f.write(",".join(names) + "\n")
                for r in rows:
                    f.write(",".join("%g" % r[n] for n in names) + "\n")
            plot(rows, os.path.join(OUT, key + "_curves.png"), 0.0, 1200.0, "%s: the day and night, what the game sets, a point a second (0 sunrise, 300 noon, 600 sunset, 900 midnight)" % key)
            plot(rows, os.path.join(OUT, key + "_curves_dusk.png"), 540.0, 680.0, "%s: round sunset (600 s)" % key)
            plot(rows, os.path.join(OUT, key + "_curves_dawn.png"), 1120.0, 1260.0, "%s: round sunrise (1200 s = 0 s)" % key)
            report = ["%s: %d of 1200 seconds read" % (key, len(rows))]
            bad = 0
            for name, label in CURVES:
                found, worst = steps(rows, name)
                bad += len(found)
                report.append("%-9s greatest change in a second %5.1f %% of its range; steps: %s" % (
                    name, worst * 100.0, ", ".join("%.0f s (%.1f %%)" % (t, s * 100.0) for t, _, s in found) or "none"))
            report.append("STEPS: %d" % bad)
            with open(os.path.join(OUT, key + "_curves.txt"), "w") as f:
                f.write("\n".join(report) + "\n")
            print("\n".join(report))
        # ---- straight down, morning and evening
        if "--no-top" not in argv:
            for t in (120, 480):
                g.send(["vl.Time %d" % t, top_view(m)])
                time.sleep(14)
                shot(g, "%s_top_%d" % (key, t))
        # ---- through the dusk, the battle view
        if "--no-dusk" not in argv:
            times = list(range(570, 661, 5)) + [780]
            # (one side only, standing: two would fight, and be gone from the view before the sun is down)
            g.send(["vl.Time 570", "vl.SpawnTeam Swordsman 0 %.0f %.0f 16 0" % (m["focus"][0] * 100, -m["focus"][1] * 100), H.view(m, "battle")])
            time.sleep(20)
            light = {}
            for t in times:
                g.send(["vl.Time %d" % t])
                time.sleep(12 if t == 780 else 6)
                if shot(g, "%s_dusk_%d" % (key, t)):
                    light[t] = luminance(os.path.join(OUT, "%s_dusk_%d.png" % (key, t)))
            night = light.get(780, 0.0)
            lines = ["%s, the battle view: mean linear luminance of the ground (the night at 780 s: %.4f)" % (key, night)]
            for t in times:
                if t in light:
                    lines.append("%4d s (%+4d s of sunset)  %.4f  %.2f of the night%s" % (t, t - 600, light[t], light[t] / max(night, 1e-6),
                                                                                    "   DARKER THAN THE NIGHT" if light[t] < night * 0.97 and t != 780 else ""))
            with open(os.path.join(OUT, key + "_dusk_light.txt"), "w") as f:
                f.write("\n".join(lines) + "\n")
            print("\n".join(lines))
            from PIL import Image
            seq = [t for t in (570, 590, 610, 630, 650, 780) if t in light]
            w = 640
            h = int(w * 941 / 1672)
            out = Image.new("RGB", (3 * (w + 4), 2 * (h + 4)), (16, 16, 16))
            for i, t in enumerate(seq):
                im = Image.open(os.path.join(OUT, "%s_dusk_%d.png" % (key, t))).convert("RGB").resize((w, h), Image.LANCZOS)
                H._label(im, "%s %d s (%+d s of sunset)" % (key, t, t - 600) if t != 780 else "%s 780 s (the night)" % key)
                out.paste(im, ((i % 3) * (w + 4), (i // 3) * (h + 4)))
            out.save(os.path.join(OUT, key + "_dusk_sheet.png"))
            print(os.path.join(OUT, key + "_dusk_sheet.png"))
    finally:
        g.quit()
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
