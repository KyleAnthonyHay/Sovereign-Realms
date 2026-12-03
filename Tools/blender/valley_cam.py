"""The Valley's hero camera: the view of References/UE59/valley_reference.png (the map of the UE 5.9 trial).

World: metres, +X east, +Y north, +Z up (Blender axes). Picture: 1672 x 941 pixels, origin top-left. Unlike the other
maps' postcards this one is a low, long view up the valley: the camera stands 10 m over the meadow of the east bank
and looks north, 9 degrees down, over the bridge to the village knoll, the terraced hill and the mountains.
The same functions as the other maps' *_cam.py (project, unproject).

How it was read from the picture: the far ridges' line gives the horizon (185 px from the top), a lantern post of the
foreground is 2 m and 100 px. The first plan put the cottages (5.9 m) at the picture's 130 px: 80..105 m away, the bridge
69 m, a knoll 19 m high: the owner found that compressed (the hill taller, the valley wider in the picture). The
buildings keep their size, so the land grew round them, 2.5 times: the bridge 172 m away, the water 51 m under the
camera, the village hill 44 m high; the cottages read small. Only the meadow under the camera kept its distance.
"""
import math

W, H = 1672, 941
HFOV = 50.0
FOCAL_PX = W / 2.0 / math.tan(math.radians(HFOV / 2.0))
AZ = 0.0             # the camera stands south of what it looks at
EL = 9.05            # degrees down
POS = (0.0, -300.0, 53.75)

_a, _e = math.radians(AZ), math.radians(EL)
FWD = (-math.sin(_a) * math.cos(_e), math.cos(_a) * math.cos(_e), -math.sin(_e))
RIGHT = (math.cos(_a), math.sin(_a), 0.0)
UP = (RIGHT[1] * FWD[2] - RIGHT[2] * FWD[1], RIGHT[2] * FWD[0] - RIGHT[0] * FWD[2], RIGHT[0] * FWD[1] - RIGHT[1] * FWD[0])
DIST = 400.0
TARGET = tuple(POS[i] + FWD[i] * DIST for i in range(3))


def _dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def project(x, y, z=0.0):
    """World point -> picture pixel (px, py) and its depth along the view. Works on numpy arrays too."""
    d = (x - POS[0], y - POS[1], z - POS[2])
    depth = _dot(d, FWD)
    return (W / 2.0 + FOCAL_PX * _dot(d, RIGHT) / depth, H / 2.0 - FOCAL_PX * _dot(d, UP) / depth, depth)


def unproject(px, py, z=0.0):
    """Picture pixel -> the world point on the horizontal plane at height z."""
    cx, cy = (px - W / 2.0) / FOCAL_PX, (H / 2.0 - py) / FOCAL_PX
    ray = tuple(FWD[i] + RIGHT[i] * cx + UP[i] * cy for i in range(3))
    t = (z - POS[2]) / ray[2]
    return (POS[0] + ray[0] * t, POS[1] + ray[1] * t)


def ue_view():
    """(x, y, z cm, pitch, yaw, fov) for the game's `vl.View free` (Unreal: +Y south)."""
    yaw = math.degrees(math.atan2(-FWD[1], FWD[0]))
    return (POS[0] * 100.0, -POS[1] * 100.0, POS[2] * 100.0, -EL, yaw, HFOV)
