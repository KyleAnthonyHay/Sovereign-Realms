#!/usr/bin/env python3
"""The map refresh's fixed tour: the same views of the three new maps, from the game itself (Docs/UE59/MAP_REFRESH.md).

    python Tools/map_refresh_shots.py <stage> [valley] [valley2] [highcliff] [--times noon,golden] [--only name,name]
    python Tools/map_refresh_shots.py --compare [maps]        before | after side by side -> Saved/MapRefresh/compare/
    python Tools/map_refresh_shots.py --sheet <stage> [maps]  a contact sheet a map of a stage's pictures

<stage> is a folder of Saved/MapRefresh/: `before` and `after` for the comparison, `audit` for the tour's "best of".
Every view is taken with no interface, no fog of war and the day held at the time asked. A view is one of
    rts   (fx, fy, distance, degrees down, bearing)    the RTS camera looking at a point of the ground
    at    (cx, cy, cz, tx, ty, tz, fov)                a free camera, metres, +Y north
    eye   (sx, sy, tx, ty)                             standing at s (the eye 1.7 m over the ground or the water there),
                                                        looking at t: what the hero sees in first person
with the category of the audit's table it is judged for. The ground's height comes from the map's own record
(SourceArt/<map>_terrain.npz).
"""
import math
import os
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "Tools"))
from valley_shots import Game, SHOTS  # noqa: E402

OUT = os.path.join(ROOT, "Saved", "MapRefresh")
MAPS = dict(
    valley=dict(
        url="/Game/Maps/L_Valley?Match=1?Difficulty=0", half=320.0, name="Lanternwick Vale",
        views=[
            ("wide", "lighting", "at", (-520.0, -820.0, 760.0, 0.0, 0.0, 20.0, 42.0)),
            ("rts_bridge", "rivers", "rts", (14.0, -99.0, 150.0, 48.0, 20.0)),
            ("rts_meadow", "vegetation", "rts", (7.0, -250.0, 120.0, 45.0, 20.0)),
            ("rts_town", "vegetation", "rts", (-214.0, -30.0, 120.0, 45.0, 300.0)),
            ("rts_forest", "trees", "rts", (-120.0, 150.0, 110.0, 40.0, 330.0)),
            ("low_hills", "cliffs", "at", (-60.0, -330.0, 78.0, 40.0, 40.0, 30.0, 55.0)),
            ("river_low", "rivers", "at", (52.0, -62.0, 14.0, 18.0, -89.0, 4.0, 55.0)),
            ("slabs", "terrain", "at", (62.0, -196.0, 33.0, 42.0, -168.0, 14.0, 55.0)),
            ("mine", "props", "at", (140.0, 110.0, 50.0, 165.0, 206.0, 34.0, 55.0)),
            ("village", "props", "at", (40.0, -120.0, 46.0, -50.0, -50.0, 28.0, 50.0)),
            ("eye_meadow", "vegetation", "eye", (2.0, -262.0, 30.0, -236.0)),
            ("eye_bank", "shorelines", "eye", (30.0, -92.0, 12.0, -100.0)),
            ("eye_bridge", "paths", "eye", (40.0, -104.0, 14.0, -99.0)),
            ("eye_forest", "trees", "eye", (-150.0, 80.0, -170.0, 110.0)),
            ("eye_town", "vegetation", "eye", (-196.0, -58.0, -226.0, -30.0)),
            ("eye_stream_n", "rivers", "eye", (88.0, 178.0, 98.0, 196.0)),
        ]),
    valley2=dict(
        url="/Game/Maps/L_ValleyV2?Match=1?Difficulty=0", half=320.0, name="Lanternwick Falls",
        views=[
            ("wide", "lighting", "at", (-110.0, -560.0, 420.0, -10.0, 0.0, 6.0, 42.0)),
            ("rts_island", "rivers", "rts", (-38.0, -10.0, 170.0, 48.0, 15.0)),
            ("rts_lake", "lakes", "at", (-30.0, 20.0, 120.0, -45.0, 150.0, 10.0, 40.0)),
            ("rts_meadow", "vegetation", "rts", (120.0, 150.0, 120.0, 45.0, 200.0)),
            ("rts_town", "vegetation", "rts", (-224.0, -174.0, 120.0, 45.0, 320.0)),
            ("rts_slice", "terrain", "rts", (-200.0, -92.0, 120.0, 45.0, 0.0)),
            ("falls", "waterfalls", "at", (-70.0, 128.0, 20.0, -55.0, 186.0, 16.0, 55.0)),
            ("quarry", "props", "at", (-196.0, -78.0, 46.0, -243.0, -16.0, 8.0, 50.0)),
            ("quarry_e", "props", "at", (280.0, -40.0, 50.0, 236.0, 18.0, 11.0, 50.0)),
            ("cliffs", "cliffs", "at", (-120.0, -20.0, 70.0, -220.0, 70.0, 14.0, 50.0)),
            ("river_low", "rivers", "at", (-84.0, -128.0, 24.0, -112.0, -93.0, 7.0, 50.0)),
            ("south", "trees", "at", (60.0, -210.0, 40.0, 0.0, -330.0, 2.0, 55.0)),
            ("eye_meadow", "vegetation", "eye", (130.0, 130.0, 150.0, 160.0)),
            ("eye_lake", "shorelines", "eye", (-88.0, 120.0, -70.0, 160.0)),
            ("eye_river", "rivers", "eye", (-139.0, -84.0, -112.0, -76.0)),
            ("eye_bridge", "paths", "eye", (-128.0, -100.0, -111.0, -92.0)),
            ("eye_town", "vegetation", "eye", (-190.0, -200.0, -224.0, -174.0)),
            ("eye_ruins", "props", "eye", (-22.0, -22.0, -38.0, -6.0)),
        ]),
    highcliff=dict(
        url="/Game/Maps/L_Highcliff?Match=1?Difficulty=0", half=280.0, name="Highcliff Reach",
        views=[
            ("wide", "lighting", "at", (-479.0, -479.0, 303.0, 30.0, 30.0, 10.0, 55.0)),
            ("low300", "cliffs", "at", (-108.0, -112.0, 171.0, -20.0, 130.0, 19.0, 50.0)),
            ("rts_river", "rivers", "at", (40.0, -160.0, 150.0, -10.0, 0.0, 6.0, 40.0)),
            ("rts_coast", "lakes", "at", (-140.0, -10.0, 140.0, -200.0, -116.0, 0.0, 40.0)),
            ("rts_meadow", "vegetation", "rts", (-20.0, 130.0, 120.0, 45.0, 20.0)),
            ("rts_town", "vegetation", "rts", (-160.0, 152.0, 120.0, 45.0, 315.0)),
            ("lake", "waterfalls", "at", (110.0, 110.0, 70.0, 165.0, 190.0, 16.0, 50.0)),
            ("mine", "props", "at", (-78.0, 176.0, 46.0, -104.0, 226.0, 33.0, 50.0)),
            ("keep", "props", "at", (-46.0, -60.0, 40.0, -14.0, -14.0, 22.0, 50.0)),
            ("river_low", "rivers", "at", (-70.0, -40.0, 30.0, -40.0, -8.0, 9.0, 50.0)),
            ("seabed", "shorelines", "at", (-188.0, -92.0, 22.0, -206.0, -124.0, 0.0, 50.0)),
            ("pines", "trees", "at", (60.0, 190.0, 60.0, 120.0, 268.0, 44.0, 50.0)),
            ("eye_meadow", "vegetation", "eye", (-30.0, 112.0, -18.0, 136.0)),
            ("eye_beach", "shorelines", "eye", (-198.0, -106.0, -203.0, -118.0)),
            ("eye_river", "rivers", "eye", (-74.0, -44.0, -44.0, -12.0)),
            ("eye_bridge", "paths", "eye", (-52.0, 46.0, -30.0, 30.0)),
            ("eye_town", "vegetation", "eye", (-140.0, 128.0, -160.0, 152.0)),
            ("eye_cliff", "terrain", "eye", (-96.0, 40.0, -120.0, 70.0)),
        ]),
    # Baal-Perazim (11 Dec 2026, Docs/UE59/PERAZIM.md): the fixed judging set. concept: as the owner's picture is seen
    perazim=dict(
        url="/Game/Maps/L_Perazim?Match=1?Difficulty=0", half=360.0, name="Baal-Perazim",
        views=[
            ("concept", "lighting", "at", (10.0, -760.0, 800.0, 10.0, 0.0, 10.0, 46.0)),
            ("peaks", "terrain", "at", (40.0, -40.0, 190.0, 60.0, 220.0, 60.0, 50.0)),
            ("rts_home", "terrain", "rts", (-34.0, 214.0, 300.0, 52.0, 0.0)),
            ("rts_south", "terrain", "rts", (-36.0, -238.0, 300.0, 52.0, 0.0)),
            ("bridge", "props", "at", (30.0, 120.0, 70.0, 66.0, 190.0, 30.0, 50.0)),
            ("falls", "waterfalls", "at", (60.0, 70.0, 40.0, 84.0, 134.0, 14.0, 50.0)),
            ("west_spurs", "terrain", "at", (-190.0, 120.0, 90.0, -100.0, 180.0, 28.0, 50.0)),
            ("river", "rivers", "at", (90.0, -90.0, 110.0, 30.0, 0.0, 6.0, 45.0)),
            ("peninsula", "shorelines", "at", (-150.0, -200.0, 90.0, -170.0, -95.0, 8.0, 50.0)),
            ("eye_bridge", "props", "at", (22.0, 200.0, 38.2, 66.0, 190.0, 36.5, 70.0)),
            ("eye_plank", "props", "eye", (30.0, 6.0, 40.0, -12.0)),
            ("eye_mine", "props", "eye", (-70.0, 96.0, -70.0, 118.0)),
            ("eye_pier", "props", "eye", (41.0, -278.0, 58.0, -287.5)),
            ("eye_meadow", "vegetation", "eye", (-60.0, 10.0, 0.0, 120.0)),
            # phase 3 (the final judging set): the pier, and the two region agents' cameras
            ("pier", "props", "at", (128.0, -356.0, 52.0, 56.0, -296.0, 1.0, 50.0)),
            ("pier_high", "props", "at", (60.0, -380.0, 110.0, 56.0, -292.0, 1.0, 50.0)),
            ("eye_wharf", "props", "eye", (74.5, -322.0, 75.5, -290.0)),
            ("harbour_w", "props", "at", (-230.0, 20.0, 55.0, -170.0, 60.0, 2.0, 50.0)),
            ("gorge", "props", "at", (62.0, 150.0, 52.0, 68.0, 200.0, 26.0, 55.0)),
            ("headfall", "waterfalls", "at", (62.0, 196.0, 40.0, 73.0, 250.0, 36.0, 55.0)),
            ("falls_wide", "waterfalls", "at", (70.0, 40.0, 60.0, 84.0, 140.0, 16.0, 50.0)),
            ("mine1", "props", "at", (-62.0, 262.0, 62.0, -17.0, 284.0, 52.0, 50.0)),
            ("mine2", "props", "at", (182.0, 180.0, 60.0, 165.0, 215.0, 46.0, 50.0)),
            ("mine4", "props", "at", (-120.0, -50.0, 45.0, -176.0, -102.0, 10.0, 50.0)),
            ("mine5", "props", "at", (-30.0, -150.0, 45.0, -90.0, -178.0, 10.0, 50.0)),
            ("eye_mine4", "props", "eye", (-161.0, -87.0, -172.0, -98.0)),
            ("eye_spur", "terrain", "eye", (-112.0, 114.0, -125.0, 134.0)),
            ("eye_ascent", "terrain", "eye", (-80.0, 216.0, -98.0, 244.0)),
            ("east_side", "terrain", "at", (250.0, 60.0, 110.0, 150.0, 200.0, 40.0, 50.0)),
            ("north_west", "terrain", "at", (-170.0, 330.0, 120.0, 0.0, 250.0, 60.0, 50.0)),
            ("rts_east", "terrain", "rts", (110.0, 186.0, 300.0, 52.0, 0.0)),
            ("rts_plain", "terrain", "rts", (50.0, -110.0, 300.0, 52.0, 0.0)),
            ("rts_meadow", "terrain", "rts", (-60.0, 20.0, 300.0, 52.0, 0.0)),
            ("south_half", "lighting", "at", (10.0, -560.0, 470.0, 10.0, -90.0, 6.0, 46.0)),
            ("cascades", "rivers", "at", (40.0, 20.0, 60.0, 80.0, 70.0, 6.0, 50.0)),
            ("cove", "shorelines", "at", (230.0, -210.0, 110.0, 130.0, -90.0, 4.0, 50.0)),
            ("stack", "shorelines", "at", (-270.0, 70.0, 55.0, -190.0, 160.0, 8.0, 50.0)),
            ("eye_blossom", "vegetation", "eye", (-150.0, -84.0, -200.0, -90.0)),
            ("eye_beach", "shorelines", "eye", (150.0, -72.0, 190.0, -30.0)),
        ]),
)
TIMES = ["noon", "golden"]
_rec = {}


def ground(key, x, y):
    """The ground's (or the water's) height at a point, from the map's record."""
    import numpy as np
    if key not in _rec:
        _rec[key] = np.load(os.path.join(ROOT, "SourceArt", key + "_terrain.npz"))
    z, half = _rec[key], MAPS[key]["half"]
    h = z["h"]
    i = min(max(int((x + half) / 0.5), 0), h.shape[1] - 1)
    j = min(max(int((y + half) / 0.5), 0), h.shape[0] - 1)
    w = z["water"][j, i] if "water" in z.files else float("nan")
    return float(max(h[j, i], w)) if w == w else float(h[j, i])


def command(key, kind, v):
    if kind == "rts":
        fx, fy, d, down, bearing = v
        b, p, fz = math.radians(bearing), math.radians(down), ground(key, fx, fy)
        cx, cy, cz = fx - math.sin(b) * math.cos(p) * d, fy - math.cos(b) * math.cos(p) * d, fz + math.sin(p) * d
        return "vl.View free %.0f %.0f %.0f %.2f %.2f %.0f" % (cx * 100, -cy * 100, cz * 100, -down, bearing - 90.0, 50.0)
    if kind == "eye":
        sx, sy, tx, ty = v
        cx, cy, cz, tz, fov = sx, sy, ground(key, sx, sy) + 1.7, ground(key, tx, ty) + 1.0, 75.0
    else:
        cx, cy, cz, tx, ty, tz, fov = v
    dx, dy = tx - cx, ty - cy
    return "vl.View free %.0f %.0f %.0f %.1f %.1f %.0f" % (cx * 100, -cy * 100, cz * 100, math.degrees(math.atan2(tz - cz, math.hypot(dx, dy))),
                                                             math.degrees(math.atan2(-dy, dx)), fov)


def tour(stage, key, times, only):
    m = MAPS[key]
    out = os.path.join(OUT, stage)
    os.makedirs(out, exist_ok=True)
    # (-VLNoOverlay: no loading overlay and no hand-off from it. With it, a first view command that came while the level
    # was still streaming in was undone when the overlay handed the camera to the hero, and every picture of that run
    # showed the hero at the start: Lanternwick Falls' "after" tour, 10 Dec 2026)
    g = Game(url=m["url"], tag="maprefresh_" + key, extra=["-VLNoOverlay"])
    got = 0
    try:
        if not g.up():
            print("%s did not come up (%s)" % (key, g.log))
            return 0
        time.sleep(20)
        views = [v for v in m["views"] if not only or v[0] in only]
        g.send(["ShowHUD", "vl.Fog 0", "vl.Time scale 0", "vl.Time " + times[0], command(key, views[0][2], views[0][3])])
        time.sleep(40)                                           # (shaders, Nanite, Lumen and the shadow maps fill)
        for ti, t in enumerate(times):
            g.send(["vl.Time " + t, command(key, views[0][2], views[0][3])])
            time.sleep(14)
            for name, _cat, kind, v in views:
                g.send([command(key, kind, v)])
                time.sleep(6)
                shot = "mr_%s_%s_%s" % (key, name, t)
                src = g.shot(shot)
                if src:
                    os.replace(src, os.path.join(out, "%s_%s_%s.png" % (key, name, t)))
                    got += 1
                else:
                    print("no picture: %s %s %s" % (key, name, t))
    finally:
        g.quit()
    return got


def _label(img, text):
    from PIL import ImageDraw
    d = ImageDraw.Draw(img)
    d.rectangle([0, 0, 10 + 7 * len(text), 16], fill=(0, 0, 0))
    d.text((4, 2), text, fill=(255, 255, 255))


def sheet(stage, key, times, w=560):
    from PIL import Image
    views = MAPS[key]["views"]
    h = int(w * 941 / 1672)
    img = Image.new("RGB", (len(times) * (w + 4), len(views) * (h + 4)), (16, 16, 16))
    for r, (name, cat, _k, _v) in enumerate(views):
        for q, t in enumerate(times):
            p = os.path.join(OUT, stage, "%s_%s_%s.png" % (key, name, t))
            if os.path.exists(p):
                im = Image.open(p).convert("RGB").resize((w, h), Image.LANCZOS)
                _label(im, "%s %s %s (%s)" % (key, name, t, cat))
                img.paste(im, (q * (w + 4), r * (h + 4)))
    path = os.path.join(OUT, stage, "%s_sheet.jpg" % key)
    img.save(path, quality=88)
    return path


def compare(key, times, w=836):
    from PIL import Image
    h = int(w * 941 / 1672)
    out = os.path.join(OUT, "compare")
    os.makedirs(out, exist_ok=True)
    made = []
    for name, cat, _k, _v in MAPS[key]["views"]:
        for t in times:
            a, b = (os.path.join(OUT, s, "%s_%s_%s.png" % (key, name, t)) for s in ("before", "after"))
            if not (os.path.exists(a) and os.path.exists(b)):
                continue
            img = Image.new("RGB", (2 * w + 4, h), (16, 16, 16))
            for q, (p, tag) in enumerate(((a, "before"), (b, "after"))):
                im = Image.open(p).convert("RGB").resize((w, h), Image.LANCZOS)
                _label(im, "%s %s %s: %s" % (MAPS[key]["name"], name, t, tag))
                img.paste(im, (q * (w + 4), 0))
            path = os.path.join(out, "%s_%s_%s.jpg" % (key, name, t))
            img.save(path, quality=90)
            made.append(path)
    return made


def main(argv):
    def opt(name, default):
        return argv[argv.index(name) + 1].split(",") if name in argv else default

    times, only = opt("--times", TIMES), opt("--only", [])
    skip = {argv[argv.index(n) + 1] for n in ("--times", "--only", "--sheet") if n in argv}
    keys = [a for a in argv if a in MAPS and a not in skip] or list(MAPS)
    if "--compare" in argv:
        for k in keys:
            print("%s: %d pairs" % (k, len(compare(k, times))))
        return 0
    if "--sheet" in argv:
        for k in keys:
            print(sheet(argv[argv.index("--sheet") + 1], k, times))
        return 0
    stage = next((a for a in argv if not a.startswith("--") and a not in MAPS and a not in skip), None)
    if not stage:
        print(__doc__)
        return 1
    for k in keys:
        print("%s: %d pictures in %s" % (k, tour(stage, k, times, only), os.path.join(OUT, stage)))
        print(sheet(stage, k, times))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
