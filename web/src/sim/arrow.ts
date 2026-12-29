// The same closest approach to a vertical capsule for the crosshair and every arrow (VLArrow::UnitOnPath).
import { hyp } from '../core/det.ts'
import type { P3 } from '../core/map.ts'
import type { Unit, World } from './world.ts'
import { arcOf } from './hands.ts'

const clamp = (f: number) => Math.max(0, Math.min(1, f))
export function bodyHit(u: Unit, x: number, y: number, z: number, dx: number, dy: number, dz: number, extra = 0.14) {
  const a = u.x - x, b = u.y - y, half = u.r.mount ? 0.85 : u.r.siege ? 1.1 : 0.9
  const h = u.z + u.jump + half - z, r = u.r.r + extra, l = dx * dx + dy * dy, dot = dx * a + dy * b
  const low = h - half * 0.9, high = h + half * 0.9
  let t = l ? clamp(dot / l) : 0
  const p = dz * t
  if (p < low || p > high) t = clamp((dot + dz * (p < low ? low : high)) / (l + dz * dz || 1))
  const X = a - t * dx, Y = b - t * dy, Z = Math.max(0, low - dz * t, dz * t - high)
  return X * X + Y * Y + Z * Z <= r * r ? t : 2
}

/** Eye and bow rest relative to the archer's feet. They arrive together with the aim point. */
export type BowView = [number, number, number, number, number, number]
export function validView(v: BowView) {
  return Array.isArray(v) && v.length === 6 && v.every(Number.isFinite) && hyp(v[0], v[1], v[2] - 0.9) <= 3 && hyp(v[3], v[4], v[5] - 0.9) <= 3 && hyp(v[0] - v[3], v[1] - v[4], v[2] - v[5]) < 1.6
}
export function flightOf(flat: number, rise: number, speed: number, pull: number) {
  const d = Math.max(0.05, flat), nominal = Math.max(0.02, d / speed), T = Math.max(0.02, hyp(d, rise) / (speed * pull))
  return { T, arc: arcOf(d, nominal) * (T / nominal) ** 2 }
}
export function launchPoint(w: World, u: Unit, v: BowView, x: number, y: number, z: number, speed: number, pull: number): P3 {
  const feet = u.z + u.jump, ax = u.x + v[0], ay = u.y + v[1], az = feet + v[2]
  const dx = x - ax, dy = y - ay, dz = z - az, d = Math.max(0.001, hyp(dx, dy, dz)), slack = Math.max(0.3, 0.02 * d)
  const depth = Math.max(0.1, ((v[3] - v[0]) * dx + (v[4] - v[1]) * dy + (v[5] - v[2]) * dz) / d) / d
  const rx = ax + depth * dx, ry = ay + depth * dy, rz = az + depth * dz
  // First try the rest itself. Near a doorway come halfway back to the eye's ray, then onto it.
  for (const t of [1, 0.5]) {
    const X = rx + (u.x + v[3] - rx) * t, Y = ry + (u.y + v[4] - ry) * t, Z = rz + (feet + v[5] - rz) * t
    if (w.lines.trace(ax, ay, az, X - ax, Y - ay, Z - az)) continue
    const l = hyp(x - X, y - Y), { arc } = flightOf(l, z - Z, speed, pull), n = Math.min(6, Math.max(1, Math.ceil(l / 5)))
    let a = X, b = Y, c = Z, good = true
    for (let i = 1; i <= n; i++) {
      const f = i / n, A = X + (x - X) * f, B = Y + (y - Y) * f, C = Z + (z - Z) * f + 4 * arc * f * (1 - f)
      const hit = w.lines.trace(a, b, c, A - a, B - b, C - c)
      if (hit) { good = hyp(x - a - (A - a) * hit.f, y - b - (B - b) * hit.f, z - c - (C - c) * hit.f) <= slack; break }
      a = A; b = B; c = C
    }
    if (good) return [X, Y, Z]
  }
  return [rx, ry, rz]
}
