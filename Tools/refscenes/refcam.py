"""The reference scenes' camera: a pinhole in the art pipeline's axes (metres, +X east, +Y north, +Z up).

A camera is (x, y, z, pitch_down_deg, bearing_deg clockwise from north, hfov_deg, width_px, height_px). project() and
unproject() turn world points into the reference picture's pixels and back, so a plan can be laid out from the picture
and checked against it without the editor.
"""
import numpy as np


class Cam:
    def __init__(self, pos, pitch, bearing, hfov, w, h):
        self.pos = np.asarray(pos, np.float64)
        self.pitch, self.bearing, self.hfov, self.w, self.h = pitch, bearing, hfov, w, h
        self.f = (w / 2.0) / np.tan(np.radians(hfov) / 2.0)
        p, b = np.radians(pitch), np.radians(bearing)
        self.fwd = np.array([np.sin(b) * np.cos(p), np.cos(b) * np.cos(p), -np.sin(p)])
        self.right = np.array([np.cos(b), -np.sin(b), 0.0])
        self.up = np.cross(self.right, self.fwd)

    def ray(self, u, v):
        u, v = np.asarray(u, np.float64), np.asarray(v, np.float64)
        xn, yn = (u - self.w / 2.0) / self.f, (self.h / 2.0 - v) / self.f
        return xn[..., None] * self.right + self.fwd + yn[..., None] * self.up

    def unproject(self, u, v, z=0.0):
        """Pixel -> the world point at height z (NaN above the horizon)."""
        d = self.ray(u, v)
        t = (z - self.pos[2]) / d[..., 2]
        t = np.where(t > 0, t, np.nan)
        return self.pos + d * t[..., None]

    def project(self, P):
        """World points (n, 3) -> (u, v, depth along the view)."""
        d = np.asarray(P, np.float64) - self.pos
        z = d @ self.fwd
        zs = np.where(z > 1e-3, z, np.nan)
        return self.w / 2.0 + self.f * (d @ self.right) / zs, self.h / 2.0 - self.f * (d @ self.up) / zs, z

    def vfov(self):
        return float(np.degrees(2 * np.arctan((self.h / 2.0) / self.f)))

    def unreal(self):
        """(location cm, pitch, yaw, hfov) as Unreal has them."""
        return [float(self.pos[0] * 100), float(-self.pos[1] * 100), float(self.pos[2] * 100)], -self.pitch, self.bearing - 90.0, self.hfov
