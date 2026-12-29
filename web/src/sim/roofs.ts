// What a building is from above: its roofs are ground like any other. One lands on them (the Lion), walks and jumps about on
// them, steps up and down by the height of a step, and goes over their edge. In the original the buildings' own meshes stop
// a body's capsule; here their heights are baked by the half metre (tools/bake-roofs.mjs). Under the Temple's roof, and under
// every arch and awning one can walk beneath, there is room as well: which of the two it is, his own height tells.
import { cos, hyp, sin } from '../core/det.ts'
import { BUILDINGS } from '../core/rules.ts'
import { ROOFS } from './roofs.data.ts'
import { DT, type Building, type Unit, type World } from './world.ts'

/** the highest step he takes in his stride; how thick a roof is with a body's height under it */
const STEP = 0.65, UNDER = 2.8
const TOPS: Record<string, { n: number; h: Float64Array }> = {}
for (const [k, v] of Object.entries(ROOFS)) { const h = new Float64Array(v.s.length / 2); for (let i = 0; i < h.length; i++) h[i] = parseInt(v.s.slice(i * 2, i * 2 + 2), 16) / 10; TOPS[k] = { n: v.n, h } }

/** what bears a body at a point: how high; the building whose roof it is (null: the ground, or a floor); `raw`: it is still being built, none stands on it; `lid`: the feet of one under a roof come no higher */
export interface Under { z: number; b: Building | null; raw: boolean; lid: number }

export class Roofs {
  private readonly w: World
  constructor(w: World) { this.w = w }
  /** how high a building stands there, over its own ground */
  height(b: Building, x: number, y: number): number {
    const r = BUILDINGS[b.kind], T = TOPS[b.model]; if (!T) return r.h * 0.8
    const c = cos(b.yaw), s = sin(b.yaw), dx = x - b.x, dy = y - b.y, i = Math.floor((dx * c + dy * s - r.w[0]) * 2), j = Math.floor((dx * s - dy * c - r.d[0]) * 2)
    return i < 0 || j < 0 || i >= T.n || j * T.n + i >= T.h.length ? 0 : T.h[j * T.n + i]
  }
  /** A walkable cell can still have a lintel, an awning or a roof above it. */
  cover(b: Building, x: number, y: number, z: number) {
    const top = b.z + this.height(b, x, y)
    return z >= top - UNDER && z <= top && top - UNDER >= this.w.floor(x, y)
  }
  /** what is under one whose feet are at height z */
  under(x: number, y: number, z: number): Under {
    const w = this.w, n = w.nav, floor = w.floor(x, y)
    for (const b of w.buildings) {
      if (b.kind === 'mine' || Math.abs(b.cx - x) > 20 || Math.abs(b.cy - y) > 20 || w.gapTo(b, x, y) > 0) continue
      const free = n.free(n.cell(x, y))
      if (!b.done) { if (free) continue; return { z: Math.max(floor, b.z + BUILDINGS[b.kind].h * 0.8 * b.built), b, raw: true, lid: 1e9 } }
      const top = b.z + this.height(b, x, y)
      if (top < floor + 0.75) continue
      if (free && z < top - 0.6) return z <= top - UNDER || top - UNDER < floor ? { z: floor, b: null, raw: false, lid: Math.max(floor, top - UNDER) } : { z: top, b, raw: false, lid: 1e9 }
      return { z: top, b, raw: false, lid: 1e9 }
    }
    return { z: floor, b: null, raw: false, lid: 1e9 }
  }
  /** is a cell shut by a building's plot alone (not the Temple's, whose halls have their own walls), and is it built */
  plot(k: number): boolean {
    const w = this.w, n = w.nav; if (!n.open[k] || n.solid[k] - (w.solids.cells.get(k) ?? 0) !== 1) return false
    const x = n.cx(k), y = n.cy(k)
    for (const b of w.buildings) if (b.kind !== 'mine' && b.kind !== 'castle' && b.done && Math.abs(b.cx - x) < 20 && Math.abs(b.cy - y) < 20 && !b.inner.has(k) && b.cells.includes(k)) return true
    return false
  }
  /** one whom a player leads, on the ground or in a jump, over a plot: only what stands there is in his way, and a fence no higher than his jump he
   *  clears (the buildings' own meshes stop him in the original; the armies' ways go round by the gate). `step`: how high he steps */
  vault(u: Unit, X: number, Y: number, step: number): boolean {
    const dx = X - u.x, dy = Y - u.y, d = hyp(dx, dy); if (d < 1e-6) return true
    const up = u.jump > 0 ? u.jump + 0.1 : step, high = u.z + Math.max(u.jump, 0)
    // (what is before his chest, and what is under his feet)
    for (const f of [0.3, 0]) {
      const x = X + dx / d * f, y = Y + dy / d * f, t = this.under(x, y, high)
      if (t.raw || t.z - u.z > up || t.lid < high) return false
      if (f) continue
      const rise = t.z - u.z
      if (t.b) { u.jump = Math.max(0, u.jump - rise); u.z = t.z; u.pz += rise; u.pj -= rise; u.roof = t.b.id }
      u.x = X; u.y = Y
    }
    return true
  }
  /** one step of him who is on a roof: false if a wall, a parapet or nothing to stand on is before him */
  step(u: Unit, dx: number, dy: number) {
    if (!this.go(u, u.x + dx, u.y + dy)) { const a = Math.abs(dx) > Math.abs(dy); if (!(a ? this.go(u, u.x + dx, u.y) : this.go(u, u.x, u.y + dy))) { if (a) this.go(u, u.x, u.y + dy); else this.go(u, u.x + dx, u.y) } }
  }
  private go(u: Unit, X: number, Y: number): boolean {
    const w = this.w, n = w.nav, t = this.under(X, Y, u.z + Math.max(0, u.jump)), rise = t.z - u.z
    if (t.raw || rise > u.jump + STEP) return false
    // (down to the ground only where there is a way on from it; the rim of the plot is no hindrance)
    if (!t.b) { const k = n.cell(X, Y), q = n.free(k) ? k : n.near(X, Y); if (q < 0 || hyp(n.cx(q) - X, n.cy(q) - Y) > 3 || !w.drops.fine(n.region[q])) return false }
    u.x = X; u.y = Y
    if (rise < -STEP && w.mounts.over(u)) { u.roof = 0; return true }
    if (rise < -STEP || u.jump > 0) { u.jump = Math.max(0, u.jump - rise); u.z = t.z; u.pz += rise; u.pj -= rise }
    u.roof = t.b ? t.b.id : 0
    return true
  }
  /** each step, once he has moved: he follows the roof up and down; should it be gone from under him, he falls */
  settle(u: Unit) {
    const t = this.under(u.x, u.y, u.z + STEP), d = t.z - u.z
    if (t.b && !t.raw && d > -STEP) { u.z += d * Math.min(1, DT * 12); if (u.jump > 0) u.jump = Math.max(0, u.jump - d * Math.min(1, DT * 12)); return }
    u.roof = 0
    if (d < -STEP && !this.w.mounts.over(u)) { u.jump -= d; u.z = t.z }
  }
}
