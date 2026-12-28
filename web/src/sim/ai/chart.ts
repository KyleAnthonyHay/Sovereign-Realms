// The land as the commander reads it (FVLAIMap, FVLInfluence of VLAIWorld.cpp): the points worth holding, who is strong
// where, and the ways between places with what stands along them.
import { cos, hyp, sin, sq } from '../../core/det.ts'
import { FAR } from '../../core/nav.ts'
import type { World } from '../world.ts'

export interface Pt { x: number; y: number }
/** a point of the map: how much it is worth, how far along the line between the Temples (0: team 0's) and beside it; a
 *  bridge's two ends (that of team 0 first); a vein's number */
export interface Place { kind: 'crown' | 'vein' | 'crossing' | 'flank' | 'middle'; x: number; y: number; value: number; along: number; off: number; end: [Pt, Pt]; mine: number }

export class Chart {
  private w: World
  readonly castle: [Pt, Pt]
  readonly gap: number
  readonly places: Place[] = []
  /** lands that no way on foot joins: his attacks go by ship */
  readonly several: boolean
  constructor(w: World) {
    this.w = w
    const T = w.map.meta.teams, B = w.map.meta.bridges
    this.castle = [{ x: T[0].castle[0], y: T[0].castle[1] }, { x: T[1].castle[0], y: T[1].castle[1] }]
    this.gap = hyp(this.castle[1].x - this.castle[0].x, this.castle[1].y - this.castle[0].y)
    const add = (kind: Place['kind'], p: Pt, value: number, more: Partial<Place> = {}) => this.places.push({ kind, x: p.x, y: p.y, value, along: this.along(p), off: this.off(p), end: [p, p], mine: -1, ...more })
    w.map.meta.mines.forEach((m, i) => add('vein', this.snap({ x: m.p[0], y: m.p[1] }, 30), 0.55, { mine: i }))
    // bridges close together are one crossing: near the line between the Temples one to hold, off to the side a way round
    const all = Object.keys(B).map((k) => {
      const { a, b } = B[k], x = (a[0] + b[0]) / 2, y = (a[1] + b[1]) / 2, dx = Math.abs(a[0] - b[0]) / 2, dy = Math.abs(a[1] - b[1]) / 2
      const e = dx >= dy ? { x: dx + 3.5, y: 0 } : { x: 0, y: dy + 3.5 }, p = { x: x - e.x, y: y - e.y }, q = { x: x + e.x, y: y + e.y }
      return { x, y, end: (this.d2(p, 0) > this.d2(q, 0) ? [q, p] : [p, q]) as [Pt, Pt] }
    })
    const taken = new Set<number>()
    all.forEach((m, i) => {
      if (taken.has(i)) return
      const g = all.filter((o, j) => j >= i && !taken.has(j) && (j === i || hyp(o.x - m.x, o.y - m.y) < 30) && (taken.add(j), true))
      const end: [Pt, Pt] = [m.end[0], m.end[1]], c = { x: 0, y: 0 }
      for (const o of g) { c.x += o.x / g.length; c.y += o.y / g.length; for (const t of [0, 1] as const) if (this.d2(o.end[t], t) < this.d2(end[t], t)) end[t] = o.end[t] }
      const near = this.off(c) < this.gap * 0.24
      add(near ? 'crossing' : 'flank', this.snap(c, 20), near ? 0.65 : 0.3, { end: [this.snap(end[0], 20), this.snap(end[1], 20)] })
    })
    if (!this.places.some((p) => p.kind === 'crossing')) add('middle', this.snap({ x: (this.castle[0].x + this.castle[1].x) / 2, y: (this.castle[0].y + this.castle[1].y) / 2 }, 60), 0.4)
    this.several = !this.same(this.castle[0], this.castle[1]) || w.map.meta.mines.some((m) => !this.same(this.castle[0], w.mineFront(m)))
  }
  private d2(p: Pt, t: 0 | 1) { return sq(p.x - this.castle[t].x) + sq(p.y - this.castle[t].y) }
  along(p: Pt) { const [a, b] = this.castle, dx = b.x - a.x, dy = b.y - a.y; return ((p.x - a.x) * dx + (p.y - a.y) * dy) / (dx * dx + dy * dy || 1) }
  off(p: Pt) { const [a, b] = this.castle, dx = b.x - a.x, dy = b.y - a.y; return Math.abs(dx * (p.y - a.y) - dy * (p.x - a.x)) / (hyp(dx, dy) || 1) }
  /** the ground on foot about a point */
  land(p: Pt) { const n = this.w.nav, k = n.near(p.x, p.y); return k < 0 ? 0 : n.region[k] }
  /** can one walk from the one to the other */
  same(a: Pt, b: Pt) { const p = this.land(a), q = this.land(b); return !p || !q || this.w.joined(p, q) }
  /** nothing lies over the sea on a map of one land */
  over(a: Pt, b: Pt) { return this.several && !this.same(a, b) }
  /** the nearest ground to stand on, of the main land */
  snap(p: Pt, r = 40, region = this.w.region): Pt { const n = this.w.nav, k = n.near(p.x, p.y, region, r); return k < 0 ? { x: p.x, y: p.y } : { x: n.cx(k), y: n.cy(k) } }
  /** the highest ground near by that is worth the walk */
  high(p: Pt, r: number, region?: number): Pt {
    const m = this.w.map, z = m.stand(p.x, p.y)
    let best = p, bs = 0
    for (let ring = 1; ring <= 3; ring++) for (let k = 0; k < 12; k++) {
      const a = (6.283185 * k) / 12 + ring * 0.26, q = { x: p.x + (cos(a) * r * ring) / 3, y: p.y + (sin(a) * r * ring) / 3 }, at = this.snap(q, 3, region), rise = m.stand(at.x, at.y) - z
      if (rise < -0.6 || rise > 4.5 || hyp(at.x - q.x, at.y - q.y) > 3) continue
      const s = rise - 0.04 * hyp(at.x - p.x, at.y - p.y)
      if (s > bs + 0.4) { bs = s; best = at }
    }
    return best
  }
}

/** who is strong where: two layers of cells of ten metres, laid anew at each look */
export class Influence {
  private half: number
  readonly n: number
  readonly own: Float64Array
  readonly foe: Float64Array
  constructor(half: number) { this.half = half; this.n = Math.ceil((half * 2) / 10); this.own = new Float64Array(this.n * this.n); this.foe = new Float64Array(this.n * this.n) }
  clear() { this.own.fill(0); this.foe.fill(0) }
  private c(v: number) { return Math.max(0, Math.min(this.n - 1, Math.floor((v + this.half) / 10))) }
  stamp(L: Float64Array, x: number, y: number, p: number, r: number) {
    if (p <= 0) return
    const R = Math.ceil(r / 10), X = this.c(x), Y = this.c(y), n = this.n
    for (let j = Math.max(0, Y - R); j <= Math.min(n - 1, Y + R); j++) for (let i = Math.max(0, X - R); i <= Math.min(n - 1, X + R); i++) {
      const v = 1 - hyp((i + 0.5) * 10 - this.half - x, (j + 0.5) * 10 - this.half - y) / r
      if (v > 0) L[j * n + i] += p * v
    }
  }
  at(L: Float64Array, x: number, y: number) { return L[this.c(y) * this.n + this.c(x)] }
  most(L: Float64Array, x: number, y: number, r: number) {
    const R = Math.ceil(r / 10), X = this.c(x), Y = this.c(y), n = this.n
    let m = 0
    for (let j = Math.max(0, Y - R); j <= Math.min(n - 1, Y + R); j++) for (let i = Math.max(0, X - R); i <= Math.min(n - 1, X + R); i++) m = Math.max(m, L[j * n + i])
    return m
  }
  /** what of the foe lies along a way: all of it, and the worst */
  risk(way: readonly Pt[], step: number) {
    let all = 0, peak = 0
    for (let i = 1; i < way.length; i++) {
      const a = way[i - 1], dx = way[i].x - a.x, dy = way[i].y - a.y, l = hyp(dx, dy), n = Math.max(1, Math.ceil(l / step))
      for (let k = 0; k < n; k++) { const v = this.at(this.foe, a.x + (dx * k) / n, a.y + (dy * k) / n); all += (v * (l / n)) / 10; if (v > peak) peak = v }
    }
    return { all, peak }
  }
}

export interface Way { pts: Pt[]; len: number; there: boolean }
/** ways he has looked at: the world works a field of distances out in one of its next steps, so a new one is there only at a later
 *  look. Kept by places of eight metres; one that is known is asked for again only when it is old and the land has changed */
export class Ways {
  private w: World
  private kept = new Map<string, Way & { version: number; at: number; used: number }>()
  constructor(w: World) { this.w = w }
  /** null: not worked out yet */
  find(a: Pt, b: Pt): Way | null {
    const w = this.w, q = (v: number) => Math.floor(v / 8), key = `${q(a.x)},${q(a.y)},${q(b.x)},${q(b.y)}`, old = this.kept.get(key)
    if (old && (old.version === w.navVersion || w.time - old.at < 45)) { old.used = w.time; return old }
    const n = w.nav, k0 = n.near(a.x, a.y), f = w.fieldTo(b.x, b.y, n.region[Math.max(0, k0)] || w.region), d = f.dist
    if (!d) return old ?? null
    const pts: Pt[] = [{ x: a.x, y: a.y }], step = [1, n.n, -1, -n.n, n.n + 1, n.n - 1, -n.n - 1, -n.n + 1]
    let k = k0, len = 0, there = k0 >= 0 && d[k0] !== FAR
    if (there) {
      let i = 0
      for (; i < 4000; i++) {
        let best = d[k], to = -1, r = 0
        for (let s = 0; s < 8; s++) {
          const e = k + step[s]
          if (!(n.conn[k] & (1 << s)) && !(s < 4 && n.ledge(k, e))) continue
          if (n.solid[e]) continue
          const v = d[e] + (s > 3 ? 4 : 0)
          if (v < best) { best = v; to = e; r = s }
        }
        if (to < 0) break
        k = to; len += r > 3 ? 1.41421356 : 1
        if (i % 8 === 7) pts.push({ x: n.cx(k), y: n.cy(k) })
      }
      pts.push({ x: n.cx(k), y: n.cy(k) })
    } else { pts.push({ x: b.x, y: b.y }); len = hyp(b.x - a.x, b.y - a.y) * 1.3; there = false }
    const v = { pts, len, there, version: w.navVersion, at: w.time, used: w.time }
    this.kept.set(key, v)
    if (this.kept.size > 64) { let o = '', t = 1e9; for (const [k, e] of this.kept) if (e.used < t) { t = e.used; o = k } this.kept.delete(o) }
    return v
  }
}
