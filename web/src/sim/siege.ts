// Places for those who attack: rows of them round a building's walls (after VLSiegeSlots.cpp), a ring of them round a man.
// Each has a place of his own, so that a company closes round its mark instead of pushing at the nearest corner.
import { cos, hyp, sin, sq } from '../core/det.ts'
import { BUILDINGS } from '../core/rules.ts'
import type { Building, Unit, World } from './world.ts'

interface Place { x: number; y: number; row: number; by: number; bad: number; ok: boolean }
interface Ring { ps: Place[]; rows: number[]; used: number; at: number; nav: number }
const ROWS = [0.7, 1.7, 2.7], SPACE = 1.1, BOWS = 1.7, ROW_COST = 18, BLOCKED = 8, CHECK = 10, FORGET = 60
// round a man: eight places at a metre and a half, twelve behind them
const ROUND: [number, number][] = []
for (let i = 0; i < 8; i++) ROUND.push([cos((i / 8) * 6.283185) * 1.5, sin((i / 8) * 6.283185) * 1.5])
for (let i = 0; i < 12; i++) ROUND.push([cos(((i + 0.5) / 12) * 6.283185) * 2.15, sin(((i + 0.5) / 12) * 6.283185) * 2.15])

export class Siege {
  private w: World
  private rings = new Map<number, Ring>()
  private men = new Map<number, Int32Array>()
  constructor(w: World) { this.w = w }

  /** a point so many metres along the line that lies `out` from the walls, its corners round */
  private along(b: Building, out: number, s: number): [number, number] {
    const r = BUILDINGS[b.kind], hw = (r.w[1] - r.w[0]) / 2, hd = (r.d[1] - r.d[0]) / 2, arc = 1.5707963 * out, c = cos(b.yaw), n = sin(b.yaw)
    let x = 0, y = 0
    const side = [2 * hw, 2 * hd, 2 * hw, 2 * hd], cx = [hw, hw, -hw, -hw], cy = [-hd, hd, hd, -hd]
    for (let i = 0; ; i = (i + 1) & 3) {
      // (south side going east, east side going north, and so on; then the corner's quarter)
      const dx = [1, 0, -1, 0][i], dy = [0, 1, 0, -1][i], ox = [0, 1, 0, -1][i], oy = [-1, 0, 1, 0][i]
      if (s < side[i]) { x = cx[(i + 3) & 3] + dx * s + ox * out; y = cy[(i + 3) & 3] + dy * s + oy * out; break }
      s -= side[i]
      if (s < arc) { const a = s / out, ca = cos(a), sa = sin(a); x = cx[i] + (ox * ca + dx * sa) * out; y = cy[i] + (oy * ca + dy * sa) * out; break }
      s -= arc
    }
    return [b.cx + x * c - y * n, b.cy + x * n + y * c]
  }
  private make(b: Building, bows: number): Ring {
    const ps: Place[] = [], rows: number[] = [], r = BUILDINGS[b.kind], put = (x: number, y: number, row: number) => ps.push({ x, y, row, by: 0, bad: 0, ok: false })
    const outs = bows ? [bows] : ROWS
    outs.forEach((out, row) => {
      rows.push(ps.length)
      const gap = bows ? BOWS : SPACE, off = row & 1 ? 0.5 : 0
      if (b.kind === 'mine') {
        // (only before its mouth: the rest is rock)
        const R = 1.5 + out, k = Math.max(3, Math.floor((2.4 * R) / gap)), a0 = b.yaw - 1.5707963
        for (let i = 0; i < k; i++) { const a = a0 + ((i + 0.5 + off * 0.5) / k - 0.5) * 2.4; put(b.hx + cos(a) * R, b.hy + sin(a) * R, row) }
        return
      }
      const total = 2 * (r.w[1] - r.w[0] + r.d[1] - r.d[0]) + 6.2831853 * out, k = Math.max(4, Math.floor(total / gap))
      for (let i = 0; i < k; i++) { const p = this.along(b, out, ((i + off) * total) / k); put(p[0], p[1], row) }
    })
    rows.push(ps.length)
    return { ps, rows, used: this.w.time, at: -99, nav: -1 }
  }
  /** which of them can be stood on */
  private check(b: Building, q: Ring, bows: number, u: Unit) {
    const w = this.w, n = w.nav, reg = w.regionOf(u), rise = bows ? 15 : 3.5, snap = bows ? 1.2 : 0.5
    for (const p of q.ps) {
      let k = n.cell(p.x, p.y); p.ok = false
      if (!n.free(k)) { const c = n.near(p.x, p.y, reg, 1); if (c < 0 || Math.abs(n.cx(c) - p.x) > snap + 0.5 || Math.abs(n.cy(c) - p.y) > snap + 0.5) continue; p.x = n.cx(c); p.y = n.cy(c); k = c }
      p.ok = w.joined(n.region[k], reg) && Math.abs(w.map.stand(p.x, p.y) - w.map.raw(b.hx, b.hy)) <= rise
    }
    q.at = w.time; q.nav = w.navVersion
  }
  private held(p: Place, key: number, i: number, me: number) { if (!p.by || p.by === me) return false; const o = this.w.unit(p.by); if (o && o.placeOf === key && o.place === i) return true; p.by = 0; return false }

  /** his place at a building; bows: how far from its walls she shoots from (0 for a blade) */
  at(u: Unit, b: Building, bows = 0): Place | null {
    const w = this.w, key = b.id * 256 + u.team * 128 + Math.round(bows)
    let q = this.rings.get(key)
    if (!q) this.rings.set(key, (q = this.make(b, bows)))
    q.used = w.time
    if (w.time - q.at > CHECK || q.nav !== w.navVersion) this.check(b, q, bows, u)
    let mine = u.placeOf === key && u.place >= 0 ? q.ps[u.place] : null
    if (mine && !mine.ok) mine = null
    // (one who waits behind steps forward when a place at the wall is free)
    if (mine && (mine.row === 0 || (w.tick + u.id) % 20)) return mine
    let best = -1, bs = 1e9
    for (let i = 0; i < q.ps.length; i++) {
      const p = q.ps[i]
      if (!p.ok || p.bad > w.time) continue
      const s = hyp(p.x - u.x, p.y - u.y) + p.row * ROW_COST
      if (s < bs && !this.held(p, key, i, u.id)) { bs = s; best = i }
    }
    if (best < 0) return mine
    if (mine) { if (q.ps[best].row >= mine.row) return mine; mine.by = 0 }
    const p = q.ps[best]
    p.by = u.id; u.place = best; u.placeOf = key; u.placeAt = w.time
    return p
  }
  /** he cannot get there: nobody tries it for a while */
  blocked(u: Unit) { const q = this.rings.get(u.placeOf), p = q?.ps[u.place]; if (p) { p.bad = this.w.time + BLOCKED; p.by = 0 } u.place = -1; u.placeOf = 0 }
  /** the next point of his way there: straight, or round the walls the shorter way */
  way(u: Unit, p: Place): [number, number] | null {
    const n = this.w.nav
    if (n.clear(u.x, u.y, p.x, p.y)) return [p.x, p.y]
    const q = this.rings.get(u.placeOf)
    if (!q) return null
    const row = q.rows.length - 2, a = q.rows[row], m = q.rows[row + 1] - a
    let i = 0, j = 0, bi = 1e9, bj = 1e9
    for (let k = 0; k < m; k++) { const s = q.ps[a + k], d = sq(s.x - u.x) + sq(s.y - u.y), e = sq(s.x - p.x) + sq(s.y - p.y); if (d < bi) { bi = d; i = k } if (e < bj) { bj = e; j = k } }
    const up = (j - i + m) % m, turns = up <= m - up ? [1, -1] : [-1, 1]
    for (const t of turns) {
      let far: Place | null = null
      for (let k = 1, l = t > 0 ? up : m - up; k <= l; k++) { const s = q.ps[a + ((i + t * k + m * 2) % m)]; if (!s.ok) { if (k > 6) break; continue } if (n.clear(u.x, u.y, s.x, s.y)) far = s; else if (far) break }
      if (far && hyp(far.x - u.x, far.y - u.y) > 0.6) return [far.x, far.y]
    }
    return null
  }

  /** his place about a man: the nearest that is free */
  about(u: Unit, e: Pick<Unit, 'id' | 'x' | 'y'>): [number, number] {
    const n = this.w.nav, key = -e.id
    let l = this.men.get(e.id)
    if (!l) this.men.set(e.id, (l = new Int32Array(ROUND.length)))
    const taken = (i: number) => { const by = l![i]; if (!by || by === u.id) return false; const o = this.w.unit(by); return !!o && o.placeOf === key && o.place === i }
    if (u.placeOf !== key || u.place < 0 || (u.place > 7 && (this.w.tick + u.id) % 20 === 0)) {
      let best = -1, bs = 1e9
      const from = u.placeOf === key ? u.place : -1
      for (let i = 0; i < ROUND.length; i++) { if (taken(i)) continue; const x = e.x + ROUND[i][0], y = e.y + ROUND[i][1], s = hyp(x - u.x, y - u.y) + (i > 7 ? 3 : 0); if (s < bs && n.free(n.cell(x, y))) { bs = s; best = i } }
      if (best < 0) best = from
      if (best < 0) return [e.x, e.y]
      if (from >= 0 && best !== from) l[from] = 0
      u.place = best; u.placeOf = key; l[best] = u.id
    }
    const p = ROUND[u.place]
    return [e.x + p[0], e.y + p[1]]
  }
  /** the one he has does not work: another, on the other side of the man */
  other(u: Unit, e: Unit) { const l = this.men.get(e.id), was = u.place; if (!l || was < 0) return; l[was] = 0; const i = was > 7 ? was % 8 : (was + 3) % 8; u.place = -1; if (!l[i] || !this.w.unit(l[i])) { u.place = i; l[i] = u.id } }

  tidy() { const w = this.w; for (const [k, q] of this.rings) if (w.time - q.used > FORGET) this.rings.delete(k); for (const id of this.men.keys()) if (!w.unit(id)) this.men.delete(id) }
  sum(f: (x: number) => void) { f(this.rings.size); f(this.men.size) }
}
