// How far apart two hulls are, how a group of ships shares out its places (after HullGap in VLTroopShip.cpp and
// GroupGoals in VLTroopShipSelect.cpp). Metres; a hull is a capsule along its keel, as wide as its beam.
import { atan2, cos, hyp, sin } from '../core/det.ts'
import type { ShipRule } from '../core/ships.ts'

const clamp = (v: number, a: number, b: number) => Math.max(a, Math.min(b, v))
const ptSeg = (x: number, y: number, ax: number, ay: number, bx: number, by: number) => {
  const dx = bx - ax, dy = by - ay, l = dx * dx + dy * dy, t = l > 1e-4 ? clamp(((x - ax) * dx + (y - ay) * dy) / l, 0, 1) : 0
  return hyp(x - ax - dx * t, y - ay - dy * t)
}
/** metres between two hulls lying so (below 0: they overlap) */
export function hullGap(p: ShipRule, x: number, y: number, a: number, q: ShipRule, X: number, Y: number, A: number): number {
  const c = cos(a), n = sin(a), C = cos(A), N = sin(A), p0 = p.sternX + p.hb, p1 = p.stemX - p.hb, q0 = q.sternX + q.hb, q1 = q.stemX - q.hb
  const ax = x + c * p0, ay = y + n * p0, bx = x + c * p1, by = y + n * p1, cx = X + C * q0, cy = Y + N * q0, dx = X + C * q1, dy = Y + N * q1
  const ux = bx - ax, uy = by - ay, vx = dx - cx, vy = dy - cy
  const d1 = ux * (cy - ay) - uy * (cx - ax), d2 = ux * (dy - ay) - uy * (dx - ax), d3 = vx * (ay - cy) - vy * (ax - cx), d4 = vx * (by - cy) - vy * (bx - cx)
  const g = d1 > 0 !== d2 > 0 && d3 > 0 !== d4 > 0 ? 0 : Math.min(ptSeg(ax, ay, cx, cy, dx, dy), ptSeg(bx, by, cx, cy, dx, dy), ptSeg(cx, cy, ax, ay, bx, by), ptSeg(dx, dy, ax, ay, bx, by))
  return g - p.hb - q.hb
}
/** is a point within a hull's box grown by a margin */
export function inHull(q: ShipRule, X: number, Y: number, A: number, m: number, x: number, y: number): boolean {
  const c = cos(A), n = sin(A), dx = x - X, dy = y - Y, a = dx * c + dy * n
  return a > q.sternX - m && a < q.stemX + m && Math.abs(dx * n - dy * c) < q.hb + m
}
interface Lies { x: number; y: number; yaw: number; plan: ShipRule }
/** several sent to one point: a line abreast across their way, four at most to a row, no courses crossing */
export function groupGoals(ships: readonly Lies[], x: number, y: number): { x: number; y: number }[] {
  const N = ships.length, out = ships.map(() => ({ x, y }))
  if (N < 2) return out
  let mx = 0, my = 0, len = 0, beam = 0
  for (const s of ships) { mx += s.x / N; my += s.y / N; len = Math.max(len, s.plan.stemX - s.plan.sternX); beam = Math.max(beam, 2 * s.plan.hb) }
  const far = hyp(x - mx, y - my), f = far > 0.01 ? atan2(y - my, x - mx) : ships[0].yaw, c = cos(f), n = sin(f)
  const across = Math.max(len * 1.15, beam + 12), along = len + 9, cols = Math.min(N, 4)
  const A = (i: number) => (ships[i].x - mx) * c + (ships[i].y - my) * n, R = (i: number) => (ships[i].x - mx) * n - (ships[i].y - my) * c
  // the foremost to the front row, each row in the order they lie across
  const order = ships.map((_, i) => i).sort((a, b) => A(b) - A(a) || a - b)
  for (let row = 0; row * cols < N; row++) {
    const at = order.slice(row * cols, row * cols + cols).sort((a, b) => R(a) - R(b) || a - b)
    at.forEach((i, k) => { const r = (k - (at.length - 1) / 2) * across; out[i] = { x: x + n * r - c * row * along, y: y - c * r - n * row * along } })
  }
  return out
}
