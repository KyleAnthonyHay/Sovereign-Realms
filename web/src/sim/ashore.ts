// Where troops coming off a gangplank form up (after AVLTroopShip::PlanLanding and UVLGrid::GroundAhead).
import { atan2, cos, hyp, sin } from '../core/det.ts'
import { DX, DY } from '../core/nav.ts'
import { slots } from './command.ts'
import type { Pt } from './sea.ts'
import type { Unit, World } from './world.ts'

/** ground as near `want` metres along a way as a short walk can reach, off its line as little as can be, with room round it */
export function groundAhead(w: World, x: number, y: number, dx: number, dy: number, want: number): Pt | null {
  const n = w.nav, s = n.free(n.cell(x, y)) ? n.cell(x, y) : n.near(x, y, n.region[n.cell(x, y)] || w.region, 6)
  if (s < 0) return null
  const max = want * 1.34 + 2, walk = new Map<number, number>([[s, 0]]), ring: number[][] = [[s]]
  // the walk to each cell nearby, in tenths of a metre
  for (let d = 0; d < ring.length; d++) for (const k of ring[d] ?? []) {
    if (walk.get(k) !== d) continue
    for (let i = 0; i < 8; i++) {
      if (!(n.conn[k] & (1 << i))) continue
      const q = k + DX[i] + DY[i] * n.n, e = d + (i < 4 ? 10 : 14)
      if (n.solid[q] || e > max * 10 || e >= (walk.get(q) ?? 1e9)) continue
      walk.set(q, e); (ring[e] ??= []).push(q)
    }
  }
  const wide = (k: number) => { if (n.conn[k] !== 255) return false; for (let i = 0; i < 8; i++) if (n.solid[k + DX[i] + DY[i] * n.n]) return false; return true }
  let best: Pt | null = null, bs = -1e9
  for (const [k, d] of walk) {
    const X = n.cx(k), Y = n.cy(k), rx = X - x, ry = Y - y
    if (!wide(k) || d / 10 > hyp(rx, ry) * 1.34 + 2) continue
    const sc = -Math.abs(rx * dx + ry * dy - want) - 0.6 * Math.abs(rx * dy - ry * dx)
    if (sc <= bs) continue
    let ok = true
    for (let i = 0; i < 8 && ok; i++) ok = wide(k + DX[i] + DY[i] * n.n)
    if (ok) { bs = sc; best = { x: X, y: Y } }
  }
  return best
}
/** a place for each: round the spot picked, else a block whose nearest rank stands 4 m beyond the plank's foot; none where an earlier landing goes */
export function landing(w: World, us: Unit[], feet: readonly Pt[], base: Pt, ix: number, iy: number, goal: Pt, picked: boolean, taken: readonly Pt[]): Pt[] {
  const l = hyp(goal.x - feet[0].x, goal.y - feet[0].y), face = picked && l > 0.1 ? atan2(goal.y - feet[0].y, goal.x - feet[0].x) : atan2(iy, ix)
  const S = slots(us, goal.x, goal.y, 0, face)
  let gx = goal.x, gy = goal.y
  if (!picked) {
    let near = 1e9
    for (const q of S) for (const f of feet) near = Math.min(near, (q[0] - f.x) * ix + (q[1] - f.y) * iy)
    const a = groundAhead(w, base.x, base.y, ix, iy, (gx - base.x) * ix + (gy - base.y) * iy + Math.max(4 - near, 0)), m = Math.max(4 - near, 0), mx = a ? a.x - gx : ix * m, my = a ? a.y - gy : iy * m
    for (const q of S) { q[0] += mx; q[1] += my }
    gx += mx; gy += my
  }
  const out: Pt[] = []
  for (const [X, Y] of w.fit(us, S, gx, gy)) {
    const held = (x: number, y: number) => taken.some((t) => hyp(t.x - x, t.y - y) < 1) || out.some((t) => hyp(t.x - x, t.y - y) < 0.6)
    let p: Pt = { x: X, y: Y }
    for (let r = 1; r <= 5 && held(p.x, p.y); r++) for (let i = 0; i < 8; i++) { const a = ((i * 45 + r * 20) * Math.PI) / 180, x = X + cos(a) * r * 1.2, y = Y + sin(a) * r * 1.2; if (!held(x, y) && w.nav.free(w.nav.cell(x, y)) && w.nav.clear(gx, gy, x, y)) { p = { x, y }; break } }
    out.push(p)
  }
  return out
}
