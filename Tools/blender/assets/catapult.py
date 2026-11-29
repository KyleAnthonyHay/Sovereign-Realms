"""catapult: the Catapult, a siege engine on four wheels (Saved/AgentRefs/catapult_ref.png).

A unit, but built as the buildings and props are (voxlib grids, the tiling wood / stone / iron textures), in the fine
6.25 cm voxels, and cut into the rigid parts the engine moves (UVLCatapultCombat poses them; VLCatapult.*):

  SM_Catapult_Chassis   the frame on its axles: two long side beams, cross beams, a plank deck at the back, the two
                        uprights with their stepped braces, the padded stop bar across their tops with the banner
                        (green, the gold tree: cloth, the enemy's is red), the winch and its handle, stone-grey
                        fittings with gold rivets
  SM_Catapult_Arm       the throwing arm with its bucket, modelled lying level and pointing BACK; its origin is the
                        axle it swings on. The engine lifts it: 30 degrees at ease (as in the picture), pulled down to
                        cock it, thrown up against the stop bar to loose
  SM_Catapult_Stone     the stones heaped in the bucket (hidden while the arm is empty); origin: the arm's axle
  SM_Catapult_Rope      a 1 m length of rope standing on the winch drum; the engine aims it at the arm and stretches it
  SM_Catapult_WheelFL / FR / RL / RR    a wheel each (iron tyre, wooden cross, gold hub); origin: its axle
  SM_CatapultStone      the stone in flight (a boulder of about 45 cm); origin: its middle
  SM_Catapult.json      the rig, in the troops' format (Tools/ue/import_catapult.py reads it): the parts, their
                        pivots and parents, the arm's angles, the rope's two ends

It faces -Y (as every unit is modelled); its origin is the middle of its footprint on the ground. 2.75 m long (3.2 m
with the arm at ease), 2.1 m over the wheels, 2.5 m to the top of the uprights.

Run:  Blender -b --factory-startup --python Tools/blender/assets/catapult.py -- [--no-render] [--views=a,b] [--samples N]
"""
import json
import math
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import numpy as np
import voxlib as V
import voxkit as K
from voxlib import Vox

ARGS = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
NO_RENDER = "--no-render" in ARGS
VIEWS = [n for a in ARGS if a.startswith("--views=") for n in a.split("=", 1)[1].split(",")]
SAMPLES = int(ARGS[ARGS.index("--samples") + 1]) if "--samples" in ARGS else 32
NAME = "SM_Catapult"

U = V.TEXEL                      # 6.25 cm
CX, CY = 20, 30                  # the chassis grid's voxel that is the middle of the footprint
WHEEL_R = 6.5                    # 0.41 m
AXLE_Z = 6.5
AXLE_Y = (16.5, 44.5)            # front, rear
PIVOT = (20.0, 29.0, 26.0)       # the arm's axle (chassis voxels)
ARM_REACH = 28                   # axle -> the middle of the bucket (1.5 m)
DRUM = (20.0, 35.0, 14.0)        # the winch drum's middle
ROPE_LEN = 16                    # the rope part's length (1 m)
ROPE_ON_ARM = 13                 # where the rope is tied, back along the arm from its axle (voxels)
EASE, COCKED, LOOSED = 30.0, -8.0, 78.0     # the arm's angles (degrees up from level, pointing back)
HEIGHT, RADIUS = 2.0, 0.8        # the capsule the engine walks it with (metres)

STONE = "#d8d0c4"                # the fittings: pale dressed stone, as the buildings' footings
STONE_D = "#c4bcb0"
ROPE = "#dcc08a"
ROPE_D = "#b89a62"
BOULDER = ["#f0ece4", "#d6d2ca", "#c2beb6", "#e4e0d8"]


def rivet(v, x, y, z):
    v.set(x, y, z, "gold")


def fitting(v, x0, y0, z0, x1, y1, z1, rivets=()):
    """A stone-grey block clasping a joint, with gold rivets one voxel proud of it."""
    v.box(x0, y0, z0, x1, y1, z1, "stone", STONE)
    for (x, y, z) in rivets:
        rivet(v, x, y, z)


def wheel_grid(side, name):
    """One wheel in its own grid, its axle at the grid's origin. side: -1 the low-x one (its hub stands out to -x)."""
    n = 15
    w = Vox(5, n, n, U, origin=(2.5, n / 2.0, n / 2.0), name=name, seed=3)
    X, Y, Z = w.grid()
    d = np.hypot(Y + 0.5 - n / 2.0, Z + 0.5 - n / 2.0)
    disc = (X >= 1) & (X < 4)
    w.where(disc & (d <= WHEEL_R), "plank", "#e2b684")
    # an open wheel: a cross of two spokes inside the felloe
    spoke = (np.abs(Y + 0.5 - n / 2.0) < 1.6) | (np.abs(Z + 0.5 - n / 2.0) < 1.6)
    w.where(disc & (d <= WHEEL_R - 2.0) & ~spoke, None)
    w.where(disc & (d <= WHEEL_R) & (d > WHEEL_R - 1.1), "metal")                  # the iron tyre
    w.where(disc & (d <= WHEEL_R - 1.1) & (d > WHEEL_R - 2.4), "beam")             # the felloe
    w.where(disc & (d <= WHEEL_R - 2.4) & spoke, "plank", "#eec696")
    out = 0 if side < 0 else 4
    w.where((X == out) & (d <= 2.2), "stone", STONE)                               # the hub, standing out
    w.where((X == out) & (d <= 0.9), "gold")
    for (yy, zz) in ((3, 7), (11, 7), (7, 3), (7, 11)):                            # a rivet on each spoke
        w.set(out, yy, zz, "gold")
    return w


def chassis_grid():
    v = Vox(40, 60, 44, U, origin=(CX, CY, 0), name="chassis", seed=7)
    X, Y, Z = v.grid()
    # ---- the frame: two long side beams, cross beams, a plank deck over the back half
    for (x0, x1) in ((7, 11), (29, 33)):
        v.box(x0, 8, 6, x1, 52, 10, "beam")
    for (y0, y1) in ((8, 12), (48, 52)):
        v.box(7, y0, 6, 33, y1, 10, "beam")
    v.box(11, 26, 6, 29, 30, 9, "beam")                         # under the uprights
    for x in range(11, 29, 3):                                  # the deck's boards, from the uprights back
        v.box(x, 31, 8, min(x + 3, 29), 48, 9, "plank", ["#f0d0a0", "#e2b684", "#eec696"][(x // 3) % 3])
    v.box(11, 12, 7, 29, 14, 9, "plank", "#e2b684")             # a foot board behind the front beam
    # the axles
    for ay in AXLE_Y:
        v.box(6, int(ay - 1.5), 5, 34, int(ay + 1.5), 8, "log")
    # the frame's corners: stone clasps with gold rivets
    for (x0, x1, ox) in ((6, 12, 6), (28, 34, 33)):
        for (y0, y1, oy) in ((7, 13, 7), (47, 53, 52)):
            fitting(v, x0, y0, 5, x1, y1, 11)
            v.box(x0 + 1, y0 + 1, 11, x1 - 1, y1 - 1, 12, "stone", STONE_D)
            rivet(v, ox - 1 if ox == 6 else ox + 1, (y0 + y1) // 2, 8)
            rivet(v, (x0 + x1) // 2, oy - 1 if oy == 7 else oy + 1, 8)
            rivet(v, (x0 + x1) // 2, (y0 + y1) // 2, 12)
    # ---- the uprights, their feet clasped in stone, a block of stone on each head
    for (x0, x1, out) in ((7, 11, -1), (29, 33, 1)):
        v.box(x0, 26, 10, x1, 30, 36, "post")
        fitting(v, x0 - 1, 25, 10, x1 + 1, 31, 14)
        ox = x0 - 2 if out < 0 else x1 + 1
        rivet(v, ox, 27, 12)
        rivet(v, ox, 28, 12)
        fitting(v, x0 - 1, 25, 36, x1 + 1, 31, 41)
        v.box(x0, 26, 41, x1, 30, 42, "stone", STONE_D)
        rivet(v, ox, 28, 38)
        rivet(v, (x0 + x1) // 2, 24, 38)
        rivet(v, (x0 + x1) // 2, 31, 38)
        # a band of stone where the braces come in, with a rivet
        fitting(v, x0 - 1, 25, 24, x1 + 1, 31, 27)
        rivet(v, ox, 28, 25)
        # the stepped braces, front and back, from the side beam up to the upright
        bx0, bx1 = (x0, x1 - 1) if out < 0 else (x0 + 1, x1)
        for k in range(15):
            yf = 12 + int(round(k * 0.95))
            v.box(bx0, yf, 10 + k, bx1, yf + 3, 12 + k, "beam", "#ffffff" if k % 2 else "#e8d8c4")
            yb = 47 - int(round(k * 1.15))
            v.box(bx0, yb - 3, 10 + k, bx1, yb, 12 + k, "beam", "#ffffff" if k % 2 else "#e8d8c4")
        for (y0, y1) in ((11, 16), (43, 48)):                    # the braces' feet
            fitting(v, x0 - 1, y0, 10, x1 + 1, y1, 12)
            rivet(v, ox, (y0 + y1) // 2, 11)
    # ---- the stop bar across the heads (the arm is thrown up against it), padded where the arm strikes
    v.box(5, 24, 32, 35, 28, 36, "beam")
    v.box(4, 23, 31, 6, 29, 37, "stone", STONE)
    v.box(34, 23, 31, 36, 29, 37, "stone", STONE)
    rivet(v, 3, 26, 34)
    rivet(v, 36, 26, 34)
    v.box(16, 27, 31, 24, 29, 37, "paint", ROPE)                 # the pad: rope wound round the bar
    for x in (17, 20, 23):
        v.box(x, 27, 31, x + 1, 29, 37, "paint", ROPE_D)
    # ---- the axle the arm swings on, between the uprights, wound with rope
    d = np.hypot(Y + 0.5 - PIVOT[1], Z + 0.5 - PIVOT[2])
    v.where((X >= 11) & (X < 29) & (d <= 2.1), "log")
    v.where((X >= 15) & (X < 25) & (d <= 2.9), "paint", ROPE)
    for x in (16, 19, 22):
        v.where((X == x) & (d <= 2.9), "paint", ROPE_D)
    # ---- the winch: a drum on two cheeks, rope wound on it, a four-armed handle on the right
    for (x0, x1) in ((11, 13), (27, 29)):
        v.box(x0, 32, 9, x1, 38, 16, "beam")
        v.box(x0, 33, 16, x1, 37, 17, "stone", STONE)
    dd = np.hypot(Y + 0.5 - DRUM[1], Z + 0.5 - DRUM[2])
    v.where((X >= 11) & (X < 35) & (dd <= 1.6), "log")
    v.where((X >= 14) & (X < 26) & (dd <= 2.7), "paint", ROPE)
    for x in range(15, 26, 2):
        v.where((X == x) & (dd <= 2.7), "paint", ROPE_D)
    v.where((X >= 33) & (X < 35) & (dd <= 5.4) & ((np.abs(Y + 0.5 - DRUM[1]) < 1.1) | (np.abs(Z + 0.5 - DRUM[2]) < 1.1)), "beam")
    v.where((X == 35) & (dd <= 1.6), "gold")
    for (yy, zz) in ((30, 14), (40, 14), (35, 9), (35, 19)):     # the handle's grips
        v.box(33, yy - 1, zz - 1, 36, yy + 1, zz + 1, "stone", STONE)
    # a coil of spare rope and two stones on the deck
    v.cylinder(15.5, 44.0, 9, 11, 2.6, "paint", ROPE)
    v.cylinder(15.5, 44.0, 9, 11, 1.0, None)
    v.cylinder(15.5, 44.0, 11, 12, 2.0, "paint", ROPE_D)
    v.cylinder(15.5, 44.0, 11, 12, 0.9, None)
    for (sx, sy, r, c) in ((24.5, 44.5, 2.3, 0), (20.0, 46.0, 1.7, 2)):
        v.ellipsoid(sx, sy, 9 + r * 0.8, r, r, r * 0.85, "stone", BOULDER[c], noise=0.25, noise_scale=3.0, seed=int(sx))
    v.tint("beam", "#f4e2c8", p=0.2, seed=3, cell=3)
    return v


def banner_grid():
    """The banner on the stop bar's front face: the green field, the gold tree (cloth: it sways, the enemy's is red)."""
    b = K.banner("tree", w=14, h=20, notch=4, rod=False, name="banner")
    return b


def arm_grid():
    """The arm, lying level and pointing back (+Y), its axle at the grid's origin; the bucket on its far end."""
    a = Vox(14, 44, 14, U, origin=(7, 6, 2), name="arm", seed=5)
    a.box(5, 3, 0, 9, 38, 4, "beam")
    a.box(5, 3, 0, 9, 38, 1, "beam", "#e8d8c4")
    a.box(4, 2, 0, 10, 4, 5, "stone", STONE)                     # the butt, shod in stone
    a.set(7, 1, 2, "gold")
    a.box(4, 4, 0, 10, 8, 4, "paint", ROPE)                      # lashed to its axle
    a.box(4, 5, 0, 10, 6, 4, "paint", ROPE_D)
    a.box(4, 7, 0, 10, 8, 4, "paint", ROPE_D)
    a.box(4, 4, 4, 10, 8, 5, "paint", ROPE)
    ty = 6 + ROPE_ON_ARM                                         # where the winch's rope is tied
    a.box(4, ty - 2, 0, 10, ty + 2, 5, "paint", ROPE)
    a.box(4, ty - 1, 0, 10, ty, 5, "paint", ROPE_D)
    a.box(4, 26, 0, 10, 28, 5, "stone", STONE)                   # an iron-and-stone band below the bucket
    a.set(3, 26, 2, "gold")
    a.set(10, 26, 2, "gold")
    # the bucket: a box of boards open at the top, gold corners, a gold stud on each side
    by0, by1 = 6 + ARM_REACH - 6, 6 + ARM_REACH + 6
    a.box(1, by0, 3, 13, by1, 10, "plank", "#e2b684")
    a.box(2, by0 + 1, 5, 12, by1 - 1, 10, None)
    a.box(1, by0, 9, 13, by1, 10, "beam")
    a.box(2, by0 + 1, 9, 12, by1 - 1, 10, None)
    for x in (1, 12):
        for y in (by0, by1 - 1):
            a.box(x, y, 3, x + 1, y + 1, 11, "gold")
    for (x, y) in ((0, by0 + 6), (13, by0 + 5), (6, by0 - 1), (7, by1)):
        a.box(x, y, 6, x + 1, y + 1, 8, "gold")
    a.box(1, by0, 3, 13, by1, 4, "beam", "#e8d8c4")
    return a


def stone_grid():
    """The load: three stones heaped in the bucket. The same origin as the arm (it rides on it)."""
    s = Vox(14, 44, 16, U, origin=(7, 6, 2), name="load", seed=9)
    by = 6 + ARM_REACH
    for (x, y, z, r, c) in ((5.2, by - 2.0, 8.2, 3.4, 0), (9.0, by + 1.6, 8.0, 3.1, 1), (6.4, by + 2.2, 10.6, 2.6, 3)):
        s.ellipsoid(x, y, z, r, r, r * 0.9, "stone", BOULDER[c], noise=0.3, noise_scale=3.0, seed=int(x * 7))
    s.box(0, 0, 0, 14, 44, 5, None)
    s.box(0, 0, 0, 2, 44, 16, None)
    s.box(12, 0, 0, 14, 44, 16, None)
    s.box(0, 0, 0, 14, by - 5, 16, None)
    s.box(0, by + 5, 0, 14, 44, 16, None)
    return s


def rope_grid():
    r = Vox(1, 1, ROPE_LEN, U, origin=(0.5, 0.5, 0), name="rope")
    for z in range(ROPE_LEN):
        r.set(0, 0, z, "paint", ROPE if z % 3 else ROPE_D)
    return r


def boulder_grid():
    b = Vox(9, 9, 8, U, origin=(4.5, 4.5, 4), name="boulder", seed=11)
    b.ellipsoid(4.5, 4.5, 4.0, 3.9, 3.7, 3.4, "stone", BOULDER[1], noise=0.35, noise_scale=3.0, seed=4)
    b.tint("stone", BOULDER[0], p=0.3, seed=2, cell=2)
    b.tint("stone", BOULDER[2], p=0.25, seed=5, cell=2)
    return b


def metres(vx, vy, vz):
    """Chassis voxels -> metres from the unit's origin (Blender axes)."""
    return [round((vx - CX) * U, 5), round((vy - CY) * U, 5), round(vz * U, 5)]


def grids():
    """Every part: name -> (its grids, its pivot in metres, its parent)."""
    arm_at = metres(*PIVOT)
    parts = {
        "Chassis": ([chassis_grid(), banner_grid().at(0.0, (24 - CY) * U, 37 * U)], [0.0, 0.0, 0.0], ""),
        "Arm": ([arm_grid()], arm_at, "Chassis"),
        "Stone": ([stone_grid()], arm_at, "Arm"),
        "Rope": ([rope_grid()], metres(DRUM[0], DRUM[1], DRUM[2] + 2.5), "Chassis"),
    }
    for (key, sx, ay) in (("WheelFL", 1, AXLE_Y[0]), ("WheelFR", -1, AXLE_Y[0]), ("WheelRL", 1, AXLE_Y[1]), ("WheelRR", -1, AXLE_Y[1])):
        # (the figure faces -Y: its left is +X)
        parts[key] = ([wheel_grid(sx, key)], metres(CX + sx * 15.5, ay, AXLE_Z), "Chassis")
    return parts


def display_grids(x=0.0, y=0.0, z=0.0, rot=0):
    """The whole machine as grids to join into another model (the siege workshop's yard), its arm level (cocked), with
    its load, turned by quarter turns. x, y, z: where its origin goes (metres)."""
    out = []
    k = rot % 4
    ca, sa = round(math.cos(k * math.pi / 2)), round(math.sin(k * math.pi / 2))
    for key, (gs, pivot, _) in grids().items():
        if key == "Rope":
            continue
        for g in gs:
            ox, oy, oz = g.offset
            px, py = pivot[0] + ox, pivot[1] + oy
            g.at(x + px * ca - py * sa, y + px * sa + py * ca, z + pivot[2] + oz, rot)
            out.append(g)
    return out


def build():
    obs = {}
    meta = {}
    for key, (gs, pivot, parent) in grids().items():
        ob = V.join(gs, "%s_%s" % (NAME, key))
        obs[key] = ob
        meta[key] = dict(mesh=ob.name, pivot=pivot, parent=parent)
        V.export_gltf(ob, collision="none", extra=dict(pivot=pivot, part=key))
        print("  %-8s %6d faces" % (key, ob["voxel_faces"]))
    shot = V.join([boulder_grid()], "SM_CatapultStone")
    V.export_gltf(shot, collision="none")
    shot.hide_render = True
    # The rig. "Body" and "Chest" are bare joints (no mesh): the engine's figure wants them (AVLKing::Animate), and
    # nothing rides on them, so the gait's sway moves no part of the machine.
    rig = dict(height=HEIGHT, radius=RADIUS, voxel=U, mesh_yaw=-90.0, stride=round(2.0 * math.pi * WHEEL_R * U, 4),
               kind="machine",
               parts=dict([("Body", dict(mesh="", pivot=[0.0, 0.0, 0.6], parent="")),
                           ("Chest", dict(mesh="", pivot=[0.0, 0.0, 1.2], parent="Body"))] + list(meta.items())),
               arm=dict(ease=EASE, cocked=COCKED, loosed=LOOSED, reach=round(ARM_REACH * U, 4)),
               rope=dict(length=round(ROPE_LEN * U, 4), on_arm=round(ROPE_ON_ARM * U, 4)),
               wheel_radius=round(WHEEL_R * U, 4), shot="SM_CatapultStone",
               pose=dict(Arm=[EASE, 0.0, 0.0]))
    with open(os.path.join(V.MESHES, NAME + ".json"), "w") as f:
        json.dump(rig, f, indent=1)
    print("wrote %s.json" % NAME)
    return obs, rig


def pose(obs, rig, angle=EASE):
    """Parent and place the parts as the engine does, the arm lifted `angle` degrees, the rope run to it."""
    from mathutils import Vector
    parts = rig["parts"]
    for key, ob in obs.items():
        parent = parts[key]["parent"]
        base = Vector(parts[parent]["pivot"]) if parent in obs else Vector((0, 0, 0))
        if parent in obs:
            ob.parent = obs[parent]
        ob.location = Vector(parts[key]["pivot"]) - base
    obs["Arm"].rotation_euler = (math.radians(angle), 0.0, 0.0)
    a = math.radians(angle)
    tie = Vector(parts["Arm"]["pivot"]) + Vector((0.0, math.cos(a) * ROPE_ON_ARM * U, math.sin(a) * ROPE_ON_ARM * U))
    foot = Vector(parts["Rope"]["pivot"])
    d = tie - foot
    obs["Rope"].rotation_euler = d.to_track_quat("Z", "Y").to_euler()
    obs["Rope"].scale = (1.0, 1.0, d.length / (ROPE_LEN * U))


def preview(tag, **kw):
    if NO_RENDER or (VIEWS and tag not in VIEWS):
        return
    kw.setdefault("samples", SAMPLES)
    V.render(os.path.join(V.PREVIEWS, "catapult_%s.png" % tag), **kw)


def main():
    V.reset_scene()
    obs, rig = build()
    if NO_RENDER:
        return
    pose(obs, rig, EASE)
    preview("ref", target=(0, 0.2, 1.2), az=-142, el=28, dist=13, lens=70, res=(1100, 800))
    preview("front", target=(0, 0.2, 1.2), az=35, el=24, dist=13, lens=70, res=(1100, 800))
    preview("side", target=(0, 0.2, 1.2), az=90, el=8, dist=13, lens=70, res=(1100, 800))
    pose(obs, rig, LOOSED)
    obs["Stone"].hide_render = True
    preview("loosed", target=(0, 0.2, 1.2), az=-142, el=28, dist=13, lens=70, res=(1100, 800))


if __name__ == "__main__":
    main()
