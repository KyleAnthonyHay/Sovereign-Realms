// How far everyone sees, after VLFog.cpp: an eye 20 metres over the feet that looks 30 degrees down all round. Where that
// cone meets the ground his sight ends: from a height one sees farther, a ridge or a cliff blocks. What is seen from one
// cell of two metres is worked out once and kept.
import { atan2, cos, hyp, sin } from '../core/det.ts'
import { BUILDINGS, TROOPS } from '../core/rules.ts'
import type { Building, Unit, World } from './world.ts'

/** metres a sight cell */
export const SEE = 2
const DIRS = 48, TAN = 0.5773502691896257, EYE = 20, FARTHEST = 90, SHIP = 2, WALL = 4
/** cells an eye may see at most, one way */
const R0 = 98, W0 = R0 * 2 + 1
/** the part of an eye's reach within which it makes out a Spy */
export const NOTICE = 0.45
const DC = Array.from({ length: DIRS }, (_, d) => cos((d / DIRS) * Math.PI * 2)), DS = Array.from({ length: DIRS }, (_, d) => sin((d / DIRS) * Math.PI * 2))
// for each cell round the eye: which two rays it lies between, how far between them, how far away
const SEC = new Uint8Array(W0 * W0), PART = new Float32Array(W0 * W0), DIST = new Float32Array(W0 * W0)
for (let j = -R0; j <= R0; j++) for (let i = -R0; i <= R0; i++) {
  const o = (j + R0) * W0 + i + R0, a = ((atan2(j, i) / (Math.PI * 2)) * DIRS + DIRS) % DIRS, s = Math.floor(a) % DIRS
  SEC[o] = s; PART[o] = a - Math.floor(a); DIST[o] = hyp(i, j) * SEE
}
/** what one eye sees: the reach of its rays, and the runs of cells [first, last + 1, first, ...] */
interface Look { r: Float32Array; runs: Int32Array }

export class Sight {
  private w: World
  private n: number
  /** the ground (or the water on it) in the middle of each cell */
  private h: Float32Array
  private kept = new Map<number, Look>()
  private houses = new Map<number, { level: number; look: Look }>()
  private done = new Set<number>()
  private tmp: number[] = []
  constructor(w: World) {
    this.w = w; const n = this.n = w.seeN, m = w.map; this.h = new Float32Array(n * n)
    for (let j = 0; j < n; j++) for (let i = 0; i < n; i++) { const x = (i + 0.5) * SEE - m.half, y = (j + 0.5) * SEE - m.half; this.h[j * n + i] = Math.max(m.ground(x, y), m.water(x, y)) }
  }
  private ray(x: number, y: number, eye: number, dx: number, dy: number, wall: number, scale: number) {
    const h = this.h, n = this.n, half = this.w.map.half
    let was = EYE
    for (let s = SEE; s <= FARTHEST; s += SEE) {
      const i = Math.floor((x + dx * (wall + s) + half) / SEE), j = Math.floor((y + dy * (wall + s) + half) / SEE)
      const gap = eye - s * TAN - (i < 0 || j < 0 || i >= n || j >= n ? -9 : h[j * n + i])
      if (gap <= 0) return wall + (s - (SEE * gap) / Math.min(gap - was, -1e-3)) * scale
      was = gap
    }
    return wall + FARTHEST * scale
  }
  private cast(x: number, y: number, eye: number, scale: number, wall: (d: number) => number): Look {
    const r = new Float32Array(DIRS + 1), n = this.n, half = this.w.map.half, out = this.tmp; out.length = 0
    let far = 0
    for (let d = 0; d < DIRS; d++) { r[d] = this.ray(x, y, eye, DC[d], DS[d], wall(d), scale); far = Math.max(far, r[d]) }
    r[DIRS] = r[0]
    const ci = Math.floor((x + half) / SEE), cj = Math.floor((y + half) / SEE), R = Math.min(R0, Math.ceil(far / SEE))
    for (let j = Math.max(-R, -cj); j <= R && cj + j < n; j++) {
      let from = -1
      const row = (cj + j) * n, i1 = Math.min(R, n - 1 - ci)
      for (let i = Math.max(-R, -ci); i <= i1; i++) {
        const o = (j + R0) * W0 + i + R0, s = SEC[o], f = PART[o], on = DIST[o] <= r[s] + (r[s + 1] - r[s]) * f
        if (on) { if (from < 0) from = row + ci + i } else if (from >= 0) { out.push(from, row + ci + i); from = -1 }
      }
      if (from >= 0) out.push(from, row + ci + i1 + 1)
    }
    return { r, runs: Int32Array.from(out) }
  }
  /** the eye of a man or a hull: one for each cell, each height of eye and each height in the air */
  private at(x: number, y: number, up: number, scale: number, wall: number, key: number): Look {
    const c = this.w.seeCell(x, y), id = key * 1048576 + c
    let l = this.kept.get(id)
    if (l) return l
    // (a few thousand places are remembered; it is the same whether they are or not)
    if (this.kept.size > 6000) this.kept.clear()
    const n = this.n, m = this.w.map, X = ((c % n) + 0.5) * SEE - m.half, Y = (Math.floor(c / n) + 0.5) * SEE - m.half
    this.kept.set(id, (l = this.cast(X, Y, Math.max(m.stand(X, Y), 0) + up, scale, () => wall)))
    return l
  }
  /** a longer sight is an eye held higher */
  private eyeOf(u: Unit) { return (EYE * u.r.sight) / TROOPS.swordsman.sight }
  private unit(u: Unit) { const air = u.fly?.air || u.on && this.w.unit(u.on)?.fly?.air ? Math.max(0, Math.round((u.z - this.w.map.stand(u.x, u.y)) / 4)) : 0; return this.at(u.x, u.y, this.eyeOf(u) + air * 4, 1, 0, Math.round(u.r.sight * 10) * 64 + Math.min(31, air)) }
  private house(b: Building): Look | null {
    const w = this.w, tower = b.kind === 'tower' || b.kind === 'cattower'
    if (tower && !b.done) return null
    const was = this.houses.get(b.id)
    if (was?.level === b.level) return was.look
    // from its walls; a tower as far as it shoots
    const r = BUILDINGS[b.kind], hw = (r.w[1] - r.w[0]) / 2, hd = (r.d[1] - r.d[0]) / 2, c = cos(b.yaw), s = sin(b.yaw)
    const look = this.cast(b.cx, b.cy, tower ? b.z + w.level(b).range! * TAN : w.map.stand(b.cx, b.cy) + EYE, 1, (d) => Math.abs(DC[d] * c + DS[d] * s) * hw + Math.abs(-DC[d] * s + DS[d] * c) * hd)
    this.houses.set(b.id, { level: b.level, look })
    return look
  }
  /** how far a man sees all round him, for the line drawn about him (the first ray again at the end) */
  rays(u: Unit): Float32Array { return this.unit(u).r }
  /** the same for a house, from its walls; a tower's only once it stands */
  wallRays(b: Building): Float32Array | null { return this.house(b)?.r ?? null }
  private spot(l: Look, ex: number, ey: number, x: number, y: number) {
    const dx = x - ex, dy = y - ey, d = hyp(dx, dy), a = ((atan2(dy, dx) / (Math.PI * 2)) * DIRS + DIRS) % DIRS, s = Math.floor(a) % DIRS
    return d <= (l.r[s] + (l.r[s + 1] - l.r[s]) * (a - Math.floor(a))) * NOTICE
  }
  /** fills what a side sees now */
  look(team: number, S: Uint8Array) {
    const w = this.w, done = this.done; done.clear()
    const put = (l: Look) => { const q = l.runs; for (let i = 0; i < q.length; i += 2) S.fill(1, q[i], q[i + 1]) }
    for (const u of w.units) {
      if (u.team !== team || u.dead || u.kind === 'horse') continue
      // (men on one cell see the same)
      const id = w.seeCell(u.x, u.y) * 64 + (Math.round(u.r.sight) & 63)
      if (!u.fly && !u.on) { if (done.has(id)) continue; done.add(id) }
      put(this.unit(u))
    }
    for (const s of w.ships) if (s.team === team && !s.dead) put(this.at(s.x, s.y, EYE, SHIP * (s.kind === 'scout' ? 1.6 : 1), WALL, s.kind === 'scout' ? 1 : 2))
    for (const b of w.buildings) if (b.team === team) { const l = this.house(b); if (l) put(l) }
    if (this.houses.size > w.buildings.length + 20) for (const id of this.houses.keys()) if (!w.building(id)) this.houses.delete(id)
  }
  /** is this Spy near enough to one of the foe's eyes to be made out */
  noticed(u: Unit): boolean {
    const w = this.w
    for (const e of w.units) if (e.team !== u.team && !e.dead && e.kind !== 'horse' && Math.abs(e.x - u.x) < 45 && Math.abs(e.y - u.y) < 45 && this.spot(this.unit(e), e.x, e.y, u.x, u.y)) return true
    for (const b of w.buildings) if (b.team !== u.team && Math.abs(b.cx - u.x) < 60 && Math.abs(b.cy - u.y) < 60) { const l = this.house(b); if (l && this.spot(l, b.cx, b.cy, u.x, u.y)) return true }
    return false
  }
}
