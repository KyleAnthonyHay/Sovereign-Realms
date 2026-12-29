// Standing orders, as the original has them (VLCommand.cpp): the six formations, marching in step along one route,
// guard posts, following one's own, patrols through several points, the Spy's roaming, shooting at the ground.
import { atan2, cos, hyp, sin, sq } from '../core/det.ts'
import { FAR } from '../core/nav.ts'
import type { Mark } from './fleet.ts'
import type { Building, Unit, World } from './world.ts'

export type Shape = 0 | 1 | 2 | 3 | 4 | 5
/** in the order F goes through them */
export const SHAPES = ['Smart', 'Line', 'Column', 'Wedge', 'Square', 'Loose'] as const
export const LOOSE: Shape = 5
const GAP = 1.25
type P = [number, number]

/** where each stands: the shape's middle on (x, y), facing `face` (else the way they go); lead: he who leads them has the middle of the front among his own kind */
export function slots(us: Unit[], x: number, y: number, shape: Shape, face?: number, lead: Unit | null = null): P[] {
  const n = us.length, out: P[] = us.map(() => [x, y])
  if (n <= 1) return out
  let cx = 0, cy = 0, hx = 0, hy = 0
  for (const u of us) { cx += u.x / n; cy += u.y / n; hx += cos(u.yaw); hy += sin(u.yaw) }
  let fx = face === undefined ? x - cx : cos(face), fy = face === undefined ? y - cy : sin(face)
  if (face === undefined && hyp(fx, fy) < 1.5) { fx = hx; fy = hy }
  const fl = hyp(fx, fy)
  if (fl < 1e-4) { fx = 1; fy = 0 } else { fx /= fl; fy /= fl }
  const rx = -fy, ry = fx, side = (i: number) => us[i].x * rx + us[i].y * ry, ahead = (i: number) => us[i].x * fx + us[i].y * fy
  const bySide = (a: number, b: number) => side(a) - side(b) || us[a].id - us[b].id, byFront = (a: number, b: number) => ahead(b) - ahead(a) || us[a].id - us[b].id
  // catapults in a rank of their own behind everyone else, each with the room of several men
  const engines = us.map((_, i) => i).filter((i) => us[i].r.siege)
  if (engines.length) {
    const men = us.map((_, i) => i).filter((i) => !us[i].r.siege), f = atan2(fy, fx)
    let back = 0.5 * 3.8 * Math.floor((engines.length - 1) / 4)
    if (men.length) {
      const s = slots(men.map((i) => us[i]), x, y, shape, f, lead?.r.siege ? null : lead)
      back = 0
      men.forEach((i, k) => { out[i] = s[k]; back = Math.min(back, (s[k][0] - x) * fx + (s[k][1] - y) * fy) })
      back -= 3.2
    }
    engines.sort(bySide).forEach((i, k) => { const r = Math.floor(k / 4), m = Math.min(4, engines.length - r * 4), a = back - r * 3.8, b = ((k % 4) - (m - 1) / 2) * 3.3; out[i] = [x + fx * a + rx * b, y + fy * a + ry * b] })
    return out
  }
  if (shape === LOOSE) {
    const max = GAP * (0.8 * Math.sqrt(n) + 1)
    let r = 0
    for (const u of us) r = Math.max(r, hyp(u.x - cx, u.y - cy))
    const k = r > max ? max / r : 1
    us.forEach((u, i) => { out[i] = [x + (u.x - cx) * k, y + (u.y - cy) * k] })
    return out
  }
  const ranged = (i: number) => us[i].r.ranged, L = lead ? us.indexOf(lead) : -1
  const ahead4 = (i: number) => { const a = out[i][0] - x, b = out[i][1] - y; return (a * fx + b * fy) * 4 - Math.abs(a * rx + b * ry) }
  const toFront = (own: number[]) => { let best = L, s = -1e9; for (const i of own) { const q = ahead4(i); if (q > s + 0.01) { s = q; best = i } } const p = out[L]; out[L] = out[best]; out[best] = p }
  if (shape === 0) {
    // the heroes ahead, the blades behind them, then the bows; the Spy and the Builders on the flanks of the rear rank
    const wide = GAP * 1.1, deep = GAP * 1.2, heroes: number[] = [], melee: number[] = [], bows: number[] = [], rear: number[] = []
    us.forEach((u, i) => (u.r.hero && u.kind !== 'spy' ? heroes : u.kind === 'spy' || u.kind === 'builder' ? rear : ranged(i) ? bows : melee).push(i))
    const cols = Math.min(10, Math.max(2, Math.ceil(Math.sqrt(Math.max(melee.length + bows.length, 1) * 2.2))))
    const ranks: { who: number[]; d: number }[] = []
    let d = 0
    if (heroes.length) { ranks.push({ who: heroes.sort(bySide), d }); d -= deep * 1.25 }
    const block = (g: number[]) => {
      if (!g.length) return
      g.sort(byFront)
      const m = Math.ceil(g.length / cols)
      let c = 0
      for (let r = 0; r < m; r++) { const k = Math.floor(g.length / m) + (r < g.length % m ? 1 : 0); ranks.push({ who: g.slice(c, c + k).sort(bySide), d }); c += k; d -= deep }
    }
    block(melee)
    if (melee.length && bows.length) d -= deep * 0.2
    block(bows)
    const at: P[] = us.map(() => [0, 0])
    for (const r of ranks) r.who.forEach((i, k) => { at[i] = [r.d, (k - (r.who.length - 1) / 2) * wide] })
    if (rear.length) {
      rear.sort(bySide)
      if (!ranks.length || rear.length > 2) rear.forEach((i, k) => { at[i] = [d, (k - (rear.length - 1) / 2) * wide] })
      else {
        const last = ranks[ranks.length - 1], half = ((Math.max(cols, last.who.length) - 1) / 2) * wide + wide * 1.2, left = rear.length === 2 || side(rear[0]) < cx * rx + cy * ry
        rear.forEach((i, k) => { at[i] = [last.d, (k === 0) === left ? -half : half] })
      }
    }
    let back = 0
    for (const a of at) back = Math.min(back, a[0])
    at.forEach((a, i) => { const q = a[0] - back / 2; out[i] = [x + fx * q + rx * a[1], y + fy * q + ry * a[1]] })
    if (L >= 0 && !heroes.length && !rear.includes(L)) toFront((ranged(L) ? bows : melee).sort((a, b) => a - b))
    return out
  }
  let cols = Math.min(12, Math.max(1, Math.ceil(Math.sqrt(n * 2.2))))
  if (shape === 2) cols = Math.min(3, Math.max(2, Math.ceil(Math.sqrt(n) * 0.5)))
  else if (shape === 4) cols = Math.max(1, Math.ceil(Math.sqrt(n)))
  const ranks: number[][] = []
  for (const g of [us.map((_, i) => i).filter((i) => !ranged(i)), us.map((_, i) => i).filter(ranged)]) {
    if (!g.length) continue
    g.sort(byFront)
    const counts: number[] = []
    if (shape === 3) for (let left = g.length, w = ranks.length * 2 + 1; left > 0; left -= w, w += 2) counts.push(Math.min(w, left))
    else { const m = Math.ceil(g.length / cols); for (let r = 0; r < m; r++) counts.push(Math.floor(g.length / m) + (r < g.length % m ? 1 : 0)) }
    let c = 0
    for (const k of counts) { ranks.push(g.slice(c, c + k).sort(bySide)); c += k }
  }
  const off = ((ranks.length - 1) / 2) * GAP
  ranks.forEach((r, j) => r.forEach((i, k) => { const a = off - j * GAP, b = (k - (r.length - 1) / 2) * GAP; out[i] = [x + fx * a + rx * b, y + fy * a + ry * b] }))
  if (L >= 0) toFront(us.map((_, i) => i).filter((i) => ranged(i) === ranged(L)))
  return out
}

interface March { id: number; us: number[]; shape: Shape; formed: boolean; route: { x: number; y: number; face?: number } | null; since: number; to: { x: number; y: number; face?: number } }
/** n: the platoon that is guarded, whoever of it stands for it now */
interface Guard { n: number; ward: number; ox: number; oy: number; round: boolean; sent: boolean; fx: number; fy: number }
/** loop: round and round, not to and fro */
interface Route { loop: boolean; us: number[]; pts: P[]; next: number; dir: number; shape: Shape; settle: number; tries: number }
interface Hold { us: number[]; at: P[]; x: number; y: number; face: number; shape: Shape; quiet: number; done: number; tries: number; gap: boolean; won: boolean }
interface Follower { id: number; la: number; ls: number; slot: boolean; gx: number; gy: number; sx: number; sy: number; sent: boolean; sentAt: number; plan: number }
interface Band { all: Follower[]; ax: number; ay: number; at: number; hx: number; hy: number; look: number; moving: boolean; init: boolean; dirty: boolean; slots: number; kx: number; ky: number; shape: Shape }

/** orders given with Shift wait their turn: all of a group are done with one before they set out for the next together */
export interface Item { t: 'move' | 'amove' | 'attack'; x: number; y: number; id: number; shape: Shape; together: boolean; walk: boolean; face?: number }
interface Chain { us: number[]; items: Item[]; on: boolean; settle: number; back: number }
/** those who march on a foe in formation, each until he is near enough to go for it by himself */
interface Approach { us: number[]; id: number; top?: boolean; shape: Shape; together: boolean; tx: number; ty: number; born: number; aimed: number }

const LEASH = 18, FOLLOW_LEASH = 16, FOLLOW_ENGAGE = 11

export class Command {
  private w: World
  private marches: March[] = []
  private guards = new Map<number, Guard>()
  private routes: Route[] = []
  private roams = new Map<number, { been: P[]; leg: number }>()
  private holds: Hold[] = []
  private bands = new Map<number, Band>()
  private chains: Chain[] = []
  private approaches: Approach[] = []
  /** follower -> whom he follows; made anew when it was asked for after a change */
  private behind: Map<number, number> | null = null
  private linked = false
  private uid = 1
  /** an order of its own making: it ends nothing that stands */
  private inner = false
  constructor(w: World) { this.w = w }

  // ---------------------------------------------------------------- what the panels ask
  guarding(u: Unit) { return this.guards.get(u.id)?.ward ?? 0 }
  guardsOf(id: number) { const out: number[] = []; for (const [k, g] of this.guards) if (g.ward === id) out.push(k); return out }
  following(u: Unit) { if (!this.behind) { this.behind = new Map(); for (const [k, b] of this.bands) for (const f of b.all) this.behind.set(f.id, k) } return this.behind.get(u.id) ?? 0 }
  chainOf(u: Unit) { return this.chains.find((c) => c.us.includes(u.id)) ?? null }
  approachOf(u: Unit) { return this.approaches.find((a) => a.us.includes(u.id)) ?? null }
  /** under an order that says where he belongs: then he does not go home by himself */
  standing(u: Unit) { return this.guards.has(u.id) || this.following(u) !== 0 || this.roams.has(u.id) || this.patrolOf(u) !== null || this.chainOf(u) !== null || this.approachOf(u) !== null }
  /** what the troops chosen are about, for their lines on the ground: the march they are on */
  marchOf(u: Unit) { return this.marches.find((m) => m.us.includes(u.id)) ?? null }
  guarded(): number[] { const s = new Set<number>(); for (const g of this.guards.values()) s.add(g.ward); return [...s] }
  guardOf(u: Unit) { return this.guards.get(u.id) ?? null }
  followers(id: number) { return this.bands.get(id)?.all.map((f) => f.id) ?? [] }
  roaming(u: Unit) { return this.roams.has(u.id) }
  patrolOf(u: Unit) { return this.routes.find((r) => r.us.includes(u.id)) ?? null }

  /** a new order: whatever these stood under ends */
  clear(us: Unit[]) {
    if (this.inner) return
    const s = new Set(us.map((u) => u.id))
    for (const id of s) { this.guards.delete(id); this.roams.delete(id) }
    const drop = (l: { us: number[] }[]) => { for (let i = l.length - 1; i >= 0; i--) { l[i].us = l[i].us.filter((id) => !s.has(id)); if (!l[i].us.length) l.splice(i, 1) } }
    drop(this.routes); drop(this.marches); drop(this.approaches)
    if (!this.linked) drop(this.chains)
    this.behind = null
    for (let i = this.holds.length - 1; i >= 0; i--) { const h = this.holds[i]; h.at = h.at.filter((_, k) => !s.has(h.us[k])); h.us = h.us.filter((id) => !s.has(id)); if (!h.us.length) this.holds.splice(i, 1) }
    for (const [k, b] of this.bands) { b.all = b.all.filter((f) => !s.has(f.id)); if (!b.all.length) this.bands.delete(k) }
    for (const u of us) { u.pace = 0; u.aimAt = null }
  }

  // ---------------------------------------------------------------- the march
  /** they set out together: one route for their middle, each at his own place along it, the slowest one's pace */
  march(us: Unit[], x: number, y: number, shape: Shape, together: boolean, face?: number) {
    if (us.length < 2 || (shape === LOOSE && !together)) return
    this.marches.push({ id: this.uid++, us: us.map((u) => u.id), shape, formed: shape !== LOOSE, route: shape !== LOOSE ? { x, y, face } : null, since: this.w.tick, to: { x, y, face } })
    if (shape !== LOOSE && !this.inner) this.keep(us, x, y, shape, face)
  }
  private keep(us: Unit[], x: number, y: number, shape: Shape, face?: number) {
    let cx = 0, cy = 0
    for (const u of us) { cx += u.x / us.length; cy += u.y / us.length }
    this.holds.push({ us: us.map((u) => u.id), at: us.map((u) => ('x' in u.order ? [u.order.x, u.order.y] : [u.x, u.y]) as P), x, y, face: face ?? atan2(y - cy, x - cx), shape, quiet: -1, done: -99, tries: 0, gap: false, won: false })
  }
  /** those sent at a foe together form up where they won */
  strike(us: Unit[], shape: Shape) { if (us.length > 1 && shape !== LOOSE) { this.keep(us, us[0].x, us[0].y, shape); this.holds[this.holds.length - 1].won = true } }

  /** at a foe far off: in step, and each breaks off for it within his own reach */
  approach(us: Unit[], id: number, shape: Shape, together: boolean, top = false) {
    if (us.length < 2) return
    this.strike(us, shape)
    if (shape === LOOSE && !together) return
    // (whoever is near it already, or in a fight, goes at once)
    const w = this.w, m = w.mark(id), far = us.filter((u) => u.order.t === 'attack' && w.time - u.foughtAt > 0.4 && this.off(u, id) > this.engage(u) + 8)
    if (far.length < 2 || !m) return
    const a: Approach = { us: far.map((u) => u.id), id, top, shape, together, tx: 0, ty: 0, born: w.time, aimed: 0 }
    this.approaches.push(a); this.aim(a, far, m)
  }
  /** in their formation to a place before it */
  private aim(a: Approach, us: Unit[], m: Mark) {
    const w = this.w, b = 'level' in m ? m : null, X = b ? b.cx : m.x, Y = b ? b.cy : m.y
    let cx = 0, cy = 0, near = 1e9
    for (const u of us) { cx += u.x / us.length; cy += u.y / us.length; near = Math.min(near, this.engage(u)) }
    const [dx, dy] = unit(cx - X, cy - Y), out = (b ? this.edge(b, dx, dy) : 'plan' in m ? 4 : 0) + Math.max(0.7 * near, 3)
    a.tx = X; a.ty = Y; a.aimed = w.time
    const s = new Set(a.us)
    for (const q of this.marches) q.us = q.us.filter((id) => !s.has(id))
    this.own(() => w.move(us, X + dx * out, Y + dy * out, false, false, atan2(-dy, -dx), a.shape, a.together))
  }
  /** metres from a building's middle to its wall that way */
  private edge(b: Building, dx: number, dy: number) { const h = this.w.half(b), c = cos(b.yaw), s = sin(b.yaw), lx = Math.abs(dx * c + dy * s), ly = Math.abs(-dx * s + dy * c); return Math.min(lx > 1e-3 ? h.hw / lx : 1e9, ly > 1e-3 ? h.hd / ly : 1e9) }
  private closeIn() {
    const w = this.w
    for (let i = this.approaches.length - 1; i >= 0; i--) {
      const a = this.approaches[i], m = w.mark(a.id), us: Unit[] = []
      for (const id of a.us) { const u = w.unit(id); if (u && !u.ctrl && !u.rider) us.push(u) }
      if (!m) { this.approaches.splice(i, 1); for (const u of us) if (u.order.t === 'move') { u.pace = 0; w.give(u, { t: 'idle' }) } continue }
      if (w.time - a.born < 0.5) continue
      const old = w.time - a.born > 240, on = us.filter((u) => { if (u.order.t === 'move' && !old && this.off(u, a.id) > this.engage(u)) return true; u.pace = 0; w.give(u, { t: 'attack', id: a.id, ...(a.top ? { top: true } : {}) }); return false })
      a.us = on.map((u) => u.id)
      if (!on.length) { this.approaches.splice(i, 1); continue }
      if (!('level' in m) && hyp(m.x - a.tx, m.y - a.ty) > 7 && w.time - a.aimed > 1.5) this.aim(a, on, m)
    }
  }

  // ---------------------------------------------------------------- one order after another
  /** with Shift: after what they are at. Whoever patrolled, guarded, followed or roamed starts at once */
  append(us: Unit[], it: Item) {
    const w = this.w, all = new Set(us.map((u) => u.id)), free: Unit[] = []
    for (const u of us) { const c = this.chainOf(u); if (!c) free.push(u) }
    for (const c of [...this.chains]) {
      const some = c.us.filter((id) => all.has(id))
      if (!some.length) continue
      if (some.length === c.us.length) { c.items.push(it); continue }
      c.us = c.us.filter((id) => !all.has(id))
      this.chains.push({ us: some, items: [...c.items, it], on: c.on, settle: c.settle, back: c.back })
    }
    if (!free.length) return
    const stand = free.filter((u) => this.guards.has(u.id) || this.following(u) || this.roams.has(u.id) || this.patrolOf(u) || u.aimAt)
    if (stand.length) w.stop(stand)
    this.chains.push({ us: free.map((u) => u.id), items: [it], on: false, settle: 0, back: 0 })
  }
  /** those the played hero sent at a foe fall in behind him again when it is done */
  rejoin(us: Unit[], id: number, hero: number) { this.chains.push({ us: us.map((u) => u.id), items: [{ t: 'attack', x: 0, y: 0, id, shape: 0, together: false, walk: false }], on: true, settle: 0.6, back: hero }) }
  private goOn(dt: number) {
    const w = this.w, busy = (u: Unit) => u.order.t !== 'idle' && !(u.order.t === 'move' && u.order.home)
    for (let i = this.chains.length - 1; i >= 0; i--) {
      const c = this.chains[i], us: Unit[] = []
      for (const id of c.us) { const u = w.unit(id); if (u && !u.ctrl && !u.rider && !u.praying) us.push(u) }
      c.us = us.map((u) => u.id)
      if (!us.length) { this.chains.splice(i, 1); continue }
      if ((c.settle -= dt) > 0) continue
      const it = c.items[0]
      if (c.on) {
        if (it.t === 'attack' ? w.mark(it.id) && us.some((u) => (u.order.t === 'attack' && u.order.id === it.id) || this.approachOf(u)?.id === it.id) : us.some(busy)) continue
        c.items.shift(); c.on = false
      } else if (us.some(busy)) continue
      // (one that has fallen meanwhile is passed over)
      while (c.items.length && c.items[0].t === 'attack' && !w.mark(c.items[0].id)) c.items.shift()
      const next = c.items[0]
      if (!next) {
        this.chains.splice(i, 1)
        const h = c.back ? w.unit(c.back) : null
        if (h?.ctrl) this.follow(us, h.id, this.bands.get(h.id)?.shape ?? w.platoons.shapeOf(us))
        continue
      }
      c.on = true; c.settle = 0.6
      this.linked = true
      if (next.t === 'attack') w.attack(us, next.id, false, next.shape, next.together); else w.move(us, next.x, next.y, next.t === 'amove', false, next.face, next.shape, next.together, next.walk)
      this.linked = false
    }
  }
  private engage(u: Unit) { return u.r.ranged ? u.r.reach * (u.r.siege ? 0.8 : 0.85) : 7 }
  private off(u: Unit, id: number) { const w = this.w, m = w.mark(id); return !m ? 0 : 'level' in m ? w.gapTo(m, u.x, u.y) : hyp(m.x - u.x, m.y - u.y) }
  private setOut(m: March, us: Unit[]): boolean {
    const w = this.w, n = w.nav, R = m.route!, first = us.find((u) => u.order.t === 'move' || u.order.t === 'amove')
    if (!first || !('f' in first.order)) return true
    const f = first.order.f
    if (!f?.dist) return w.tick - m.since > 60
    let cx = 0, cy = 0
    for (const u of us) { cx += u.x / us.length; cy += u.y / us.length }
    if (hyp(R.x - cx, R.y - cy) < 10) return true
    let near = us[0], spread = 0
    for (const u of us) { const d = hyp(u.x - cx, u.y - cy); spread = Math.max(spread, d); if (d < hyp(near.x - cx, near.y - cy)) near = u }
    if (spread > GAP * (2.5 * Math.sqrt(us.length) + 6) || !n.clear(near.x, near.y, cx, cy)) return true
    // the middle's route: down the distances, its corners only
    const step = [1, n.n, -1, -n.n, n.n + 1, n.n - 1, -n.n - 1, -n.n + 1], d = f.dist, C: P[] = [[cx, cy]]
    let c = n.cell(cx, cy), at = C[0], prev: P = at
    if (d[c] === FAR) return true
    for (let i = 0; i < 4000 && d[c] > 0; i++) {
      let b = d[c], q = -1
      for (let r = 0; r < 8; r++) if (n.conn[c] & (1 << r)) { const e = c + step[r]; if (!n.solid[e] && d[e] < b) { b = d[e]; q = e } }
      if (q < 0) return true
      c = q
      const p: P = [n.cx(c), n.cy(c)]
      if (!n.clear(at[0], at[1], p[0], p[1])) { C.push(prev); at = prev }
      prev = p
    }
    if (hyp(prev[0] - R.x, prev[1] - R.y) > 4) return true
    C.push([R.x, R.y])
    const K = C.length, ang = R.face ?? atan2(C[K - 1][1] - C[K - 2][1], C[K - 1][0] - C[K - 2][0]), mx = cos(ang), my = sin(ang)
    const S = slots(us, R.x, R.y, m.shape, ang, w.platoons.leaderOf(us)), fit = w.fit(us, S, R.x, R.y)
    const dir: P[] = []
    for (let k = 0; k < K - 1; k++) {
      const a = unit(C[k + 1][0] - C[k][0], C[k + 1][1] - C[k][1]), b = k ? unit(C[k][0] - C[k - 1][0], C[k][1] - C[k - 1][1]) : a
      dir.push(hyp(a[0] + b[0], a[1] + b[1]) > 1e-3 ? unit(a[0] + b[0], a[1] + b[1]) : a)
    }
    us.forEach((u, i) => {
      const o = u.order
      if (o.t !== 'move' && o.t !== 'amove') return
      const ox = S[i][0] - R.x, oy = S[i][1] - R.y, al = ox * mx + oy * my, si = -ox * my + oy * mx, way: P[] = []
      let p: P = [u.x, u.y], placed = 0
      for (let k = 0; k < K - 1; k++) {
        const [dx, dy] = dir[k], q: P = [C[k][0] + dx * al - dy * si, C[k][1] + dy * al + dx * si], ok = (a: P) => n.free(n.cell(a[0], a[1])) && n.clear(p[0], p[1], a[0], a[1])
        if (ok(q)) { way.push(q); p = q; placed++; continue }
        if (!k) { const on = Math.min(8, 0.4 * hyp(C[1][0] - C[0][0], C[1][1] - C[0][1])), q1: P = [q[0] + dx * on, q[1] + dy * on]; if (ok(q1)) { way.push(q1); p = q1; placed++; continue } }
        way.push(C[k]); p = C[k]
      }
      o.x = fit[i][0]; o.y = fit[i][1]; u.homeX = o.x; u.homeY = o.y
      if (placed) o.way = way
    })
    const h = this.holds.find((q) => q.us.length === us.length && q.us[0] === us[0].id)
    if (h) { h.at = fit; h.face = ang }
    return true
  }
  /** the way each still has to go, metres */
  private left(u: Unit) {
    const o = u.order
    if (o.t === 'attack') return this.off(u, o.id)
    if (o.t !== 'move' && o.t !== 'amove') return 0
    let l = 0, x = u.x, y = u.y
    if (o.way) for (const p of o.way) { l += hyp(p[0] - x, p[1] - y); x = p[0]; y = p[1] }
    else if (o.f?.dist) { const d = o.f.dist[this.w.nav.cell(x, y)]; if (d !== FAR) return Math.max(d / 10, hyp(o.x - x, o.y - y)) }
    return l + hyp(o.x - x, o.y - y)
  }
  private pace() {
    const w = this.w
    for (let i = this.marches.length - 1; i >= 0; i--) {
      const m = this.marches[i], us: Unit[] = []
      for (const id of m.us) { const u = w.unit(id); if (!u) continue; if (u.ctrl || u.rider || (u.order.t !== 'move' && u.order.t !== 'amove' && (u.order.t !== 'attack' || this.off(u, u.order.id) <= this.engage(u)))) { u.pace = 0; continue } us.push(u) }
      m.us = us.map((u) => u.id)
      if (us.length < 2) { for (const u of us) u.pace = 0; this.marches.splice(i, 1); continue }
      const on = us.filter((u) => { if (w.mark(u.target)) { u.pace = 0; return false } return true })
      if (on.length < 2) continue
      let slow = 1e9
      for (const u of on) slow = Math.min(slow, w.speedOf(u))
      const left = on.map((u) => this.left(u)), L = [...left].sort((a, b) => a - b), mid = L.length % 2 ? L[L.length >> 1] : (L[(L.length >> 1) - 1] + L[L.length >> 1]) / 2
      let within = 0
      while (within < L.length && L[within] <= mid + 60) within++
      const rear = Math.max(mid, L[Math.max(0, Math.min(within - 1, Math.ceil(0.9 * (L.length - 1))))]), ref = (mid + rear) / 2
      on.forEach((u, k) => {
        let v = slow
        // (those ahead of the body go slower, those behind it hurry; over the last nine metres each goes to his own place)
        if (mid >= 9 && left[k] > 9) { const a = ref - left[k]; if (a > 2.5) v = slow * (1 - 0.6 * Math.min(1, (a - 2.5) / 8)); else if (a < -2.5) v = slow + (Math.max(slow, w.runOf(u) * 1.12) - slow) * Math.min(1, (-a - 2.5) / 6) }
        u.pace = v
      })
    }
  }

  /** M: a march under way changes at once: all at the slowest one's pace, or each at his own */
  setPace(us: Unit[], on: boolean) {
    const go = us.filter((u) => u.order.t === 'move' || u.order.t === 'amove'), s = new Set(go.map((u) => u.id))
    if (!go.length || go.some((u) => { const m = this.marchOf(u); return m?.formed })) return
    for (const m of this.marches) m.us = m.us.filter((id) => !s.has(id))
    for (const u of go) u.pace = 0
    const o = go[0].order
    if (on && go.length > 1 && 'x' in o) this.marches.push({ id: this.uid++, us: go.map((u) => u.id), shape: LOOSE, formed: false, route: null, since: this.w.tick, to: { x: o.x, y: o.y, face: o.face } })
  }
  // ---------------------------------------------------------------- formed up where they stand
  /** anchor: he round whom they form up; he does not move and they face as he does */
  formUp(us: Unit[], shape: Shape, anchor: Unit | null = null) {
    const w = this.w
    us = us.filter((u) => !u.ctrl && !u.rider && !u.under)
    if (us.length < 2) return
    for (const h of this.holds) if (h.us.some((id) => us.some((u) => u.id === id))) { h.shape = shape; h.gap = true }
    // (those in a fight or on their way form in the new shape after it)
    const free = us.filter((u) => u.order.t === 'idle' && !w.mark(u.target) && !this.guards.has(u.id) && !this.following(u))
    // (those with more than ten metres to go are sent on in the new shape)
    for (const m of [...this.marches]) {
      const on = us.filter((u) => m.us.includes(u.id)), a = on[0]?.order
      if (!a) continue
      m.shape = shape
      if (on.length > 1 && a.t === 'move' && !this.approachOf(on[0]) && on.some((u) => this.left(u) > 10)) { const walk = a.walk, c = this.chainOf(on[0]); this.linked = !!c; w.move(on, m.to.x, m.to.y, false, false, m.to.face, shape, true, walk); this.linked = false }
    }
    for (const a of this.approaches) if (a.us.some((id) => us.some((u) => u.id === id))) a.shape = shape
    for (const b of this.bands.values()) if (b.all.some((f) => us.some((u) => u.id === f.id))) { b.shape = shape; for (const f of b.all) f.slot = false; b.dirty = true }
    if (free.length < 2 || shape === LOOSE) return
    let cx = 0, cy = 0, hx = 0, hy = 0
    for (const u of free) { cx += u.x / free.length; cy += u.y / free.length; hx += cos(u.yaw); hy += sin(u.yaw) }
    // round the played hero, else the one who leads them, else a hero among them
    const lead = anchor ?? free.find((u) => w.platoons.leads(u)) ?? free.find((u) => u.r.hero && u.kind !== 'spy') ?? null
    this.clear(free)
    const face = lead ? lead.yaw : atan2(hy, hx), all = lead && !free.includes(lead) ? [...free, lead] : free
    let raw = slots(all, lead ? lead.x : cx, lead ? lead.y : cy, shape, face, lead)
    if (lead) { const p = raw[all.indexOf(lead)], dx = lead.x - p[0], dy = lead.y - p[1]; raw = raw.map(([x, y]) => [x + dx, y + dy]); cx = lead.x; cy = lead.y }
    const S = w.fit(all, raw, cx, cy).slice(0, free.length)
    free.forEach((u, i) => { if (u !== lead && hyp(u.x - S[i][0], u.y - S[i][1]) > 0.35) w.give(u, { t: 'move', x: S[i][0], y: S[i][1], f: w.wayTo(u, S[i][0], S[i][1]), face, walk: true }) })
    this.keep(free, cx, cy, shape, face); this.holds[this.holds.length - 1].at = S
  }
  /** back into their places once their fight is over */
  private reform() {
    const w = this.w
    for (let i = this.holds.length - 1; i >= 0; i--) {
      const h = this.holds[i], us: Unit[] = [], at: P[] = []
      h.us.forEach((id, k) => { const u = w.unit(id); if (!u) { h.gap = true; return } if (u.ctrl || u.rider || u.praying || this.guards.has(id) || this.following(u) || this.roams.has(id) || u.aimAt) return; us.push(u); at.push(h.at[k]) })
      h.us = us.map((u) => u.id); h.at = at
      if (us.length < 2) { this.holds.splice(i, 1); continue }
      if (us.some((u) => { if (w.mark(u.target) || u.order.t === 'attack' || this.approachOf(u)) { h.tries = 0; return true } return u.order.t !== 'idle' || this.patrolOf(u) || this.chainOf(u) })) { h.quiet = -1; continue }
      const out = h.gap || h.won || us.some((u, k) => hyp(u.x - h.at[k][0], u.y - h.at[k][1]) > 2.5)
      if (!out || (h.tries >= 3 && !h.gap && !h.won)) { h.quiet = -1; continue }
      if (h.quiet < 0) { h.quiet = w.time; continue }
      if (w.time - h.quiet < 1.5 || w.time - h.done < 3) continue
      // (while a foe is left whom one of them would go for they wait, six seconds at most)
      if (w.time - h.quiet < 6 && us.some((u) => !w.meek(u) && w.fight.pick(u, u.r.ranged && u.stance === 'hold' ? u.r.reach : u.r.acquire))) continue
      if (h.won) { h.x = 0; h.y = 0; for (const u of us) { h.x += u.x / us.length; h.y += u.y / us.length } }
      if (h.gap || h.won) h.at = w.fit(us, slots(us, h.x, h.y, h.shape, h.face, w.platoons.leaderOf(us)), h.x, h.y)
      this.own(() => us.forEach((u, k) => { const [x, y] = h.at[k], d = hyp(u.x - x, u.y - y); if (d > 0.9) w.give(u, { t: 'amove', x, y, f: w.wayTo(u, x, y), face: h.face, walk: d <= 30 }) }))
      h.gap = h.won = false; h.quiet = -1; h.done = w.time; h.tries++
    }
  }
  /** an order he gives himself: what he was told to keep to goes on */
  own(f: () => void) { const was = this.inner; this.inner = true; f(); this.inner = was }

  // ---------------------------------------------------------------- patrols through several points
  /** there and back, for ever: 1 2 3 2 1 2 ...; loop: 1 2 3 1 2 3 ... */
  patrol(us: Unit[], pts: P[], shape: Shape, loop = false) {
    if (!us.length || !pts.length) return
    if (pts.length === 1) { this.w.move(us, pts[0][0], pts[0][1], false, false, undefined, shape, true, true); return }
    this.clear(us)
    const r: Route = { loop, us: us.map((u) => u.id), pts, next: 0, dir: 1, shape, settle: 1.5, tries: 0 }
    this.routes.push(r); this.leg(r, us)
  }
  private leg(r: Route, us: Unit[]) { const [x, y] = r.pts[r.next]; this.own(() => this.w.move(us, x, y, true, false, undefined, r.shape, true)); for (const u of us) if (u.order.t === 'amove') u.order.walk = true }
  private rounds(dt: number) {
    const w = this.w
    for (let i = this.routes.length - 1; i >= 0; i--) {
      const r = this.routes[i], us: Unit[] = []
      for (const id of r.us) { const u = w.unit(id); if (u && !u.rider && !u.ctrl) us.push(u) }
      r.us = us.map((u) => u.id)
      if (!us.length) { this.routes.splice(i, 1); continue }
      r.settle -= dt
      if (r.settle > 0 || us.some((u) => (u.order.t !== 'idle' && !(u.order.t === 'move' && u.order.home)) || w.mark(u.target))) continue
      let cx = 0, cy = 0
      for (const u of us) { cx += u.x / us.length; cy += u.y / us.length }
      const there = hyp(cx - r.pts[r.next][0], cy - r.pts[r.next][1]) < 2.8 + 0.9 * Math.sqrt(us.length)
      if (!there && r.tries < 3) { r.tries++; r.settle = 1; this.leg(r, us); continue }
      if (r.loop && r.next === r.pts.length - 1) r.next = -1
      else if (!r.pts[r.next + r.dir]) r.dir = -r.dir
      r.next = Math.max(0, Math.min(r.pts.length - 1, r.next + r.dir)); r.tries = 0; r.settle = 1.5
      this.leg(r, us)
    }
  }

  // ---------------------------------------------------------------- guards
  /** n: whoever stands for that platoon is guarded: its leader, or the one nearest its middle */
  guard(us: Unit[], ward: number, n = 0): number {
    const w = this.w, b = w.building(ward), v = w.unit(ward)
    us = us.filter((u) => u.id !== ward && u.kind !== 'builder' && !u.r.mount && !u.ctrl)
    if (!us.length || (!b && !v)) return 0
    this.clear(us)
    const X = b ? b.cx : v!.x, Y = b ? b.cy : v!.y, box = b ? w.half(b) : null
    us.sort((p, q) => sq(p.x - X) + sq(p.y - Y) - sq(q.x - X) - sq(q.y - Y) || p.id - q.id)
    const round0 = box ? 4 * (box.hw + box.hd) : 0, posts: P[] = []
    for (let put = 0, ring = 0; put < us.length; ring++) {
      const margin = (v ? 2.3 : 1.7) + ring * 1.2, per = v ? 6.2832 * margin : round0 + 6.2832 * margin, k = Math.min(Math.max(4, Math.floor(per / 1.3)), us.length - put), a0 = atan2(us[put].y - Y, us[put].x - X)
      for (let i = 0; i < k; i++) {
        const a = a0 + (6.2832 * i) / k + ring * 0.4, dx = cos(a), dy = sin(a)
        let out = 0
        if (box) { const c = cos(b!.yaw), s = sin(b!.yaw), lx = Math.abs(dx * c + dy * s), ly = Math.abs(-dx * s + dy * c); out = Math.min(lx > 1e-3 ? box.hw / lx : 1e9, ly > 1e-3 ? box.hd / ly : 1e9) }
        posts.push([X + dx * (out + margin), Y + dy * (out + margin)])
      }
      put += k
    }
    this.own(() => us.forEach((u, i) => {
      const [x, y] = posts[i]
      this.guards.set(u.id, { n, ward, ox: v ? x - X : x, oy: v ? y - Y : y, round: !!v, sent: true, fx: X, fy: Y })
      w.move([u], x, y, false, false, undefined, 0, false, hyp(u.x - x, u.y - y) <= 9)
    }))
    return us.length
  }
  /** how far from his ward a guard fights: the bow's reach, farther for a while against one who struck him or his ward */
  private leash(u: Unit, g: Guard, foe: Mark | null, share = 1) {
    const w = this.w, b = w.building(g.ward), v = w.unit(g.ward), t = w.time, id = foe?.id ?? -1
    const struck = (t - u.struckAt < 4 && u.struckBy === id) || (v ? t - v.struckAt < 4 && v.struckBy === id : !!b && t - b.hurtAt < 4)
    return Math.max(LEASH, u.r.ranged ? u.r.reach : 0) * (struck ? 1.8 : share)
  }
  private watch() {
    const w = this.w
    for (const [id, g] of this.guards) {
      const u = w.unit(id), b = w.building(g.ward)
      let v = w.unit(g.ward)
      if (u && !b && !v && g.n) { v = w.platoons.ward(u.team, g.n, u); if (v) { g.ward = v.id; g.sent = false } }
      if (!u || u.ctrl || u.rider || (!b && !v)) { this.guards.delete(id); if (u) { u.homeX = u.x; u.homeY = u.y } continue }
      const X = b ? b.cx : v!.x, Y = b ? b.cy : v!.y, foe = w.mark(u.target)
      if (foe) {
        g.sent = false
        const far = this.leash(u, g, foe), fx = 'level' in foe ? foe.cx : foe.x, fy = 'level' in foe ? foe.cy : foe.y
        if (hyp(fx - X, fy - Y) > far || hyp(u.x - X, u.y - Y) > far * 1.3) { u.target = 0; u.letGo = w.time }
        continue
      }
      const px = g.round ? X + g.ox : g.ox, py = g.round ? Y + g.oy : g.oy
      u.homeX = px; u.homeY = py
      if ((!g.sent && u.order.t === 'idle' && hyp(u.x - px, u.y - py) > 1.2) || (g.round && hyp(X - g.fx, Y - g.fy) > 1.8)) { this.own(() => w.give(u, { t: 'amove', x: px, y: py, f: w.wayTo(u, px, py), walk: hyp(u.x - px, u.y - py) <= 9 })); g.sent = true; g.fx = X; g.fy = Y }
    }
  }

  // ---------------------------------------------------------------- the Spy goes about by himself
  roam(us: Unit[]): number {
    const s = us.filter((u) => u.kind === 'spy' && !u.ctrl)
    this.w.stop(s)
    for (const u of s) { this.roams.set(u.id, { been: [[u.x, u.y]], leg: 0 }); this.wander(u) }
    return s.length
  }
  private wander(u: Unit) {
    const w = this.w, n = w.nav, R = this.roams.get(u.id)!, H = w.map.half - 15, home = n.region[n.near(u.x, u.y)]
    let best: P | null = null, score = -1e9
    for (let i = 0; i < 12; i++) {
      const a = w.random() * 6.2832, d = 20 + w.random() * 50, k = n.near(Math.max(-H, Math.min(H, u.x + cos(a) * d)), Math.max(-H, Math.min(H, u.y + sin(a) * d)), home)
      if (k < 0) continue
      const x = n.cx(k), y = n.cy(k)
      let s = hyp(x - u.x, y - u.y) * 20 + w.random() * 600
      if (!R.been.some((p) => hyp(p[0] - x, p[1] - y) < 25)) s += 4000
      for (const b of w.buildings) { const L = w.level(b); if (b.team !== u.team && L.range && b.known[u.team] && w.gapTo(b, x, y) < L.range + 6) s -= 6000 }
      if (s > score) { score = s; best = [x, y] }
    }
    if (!best) return
    this.own(() => w.give(u, { t: 'move', x: best[0], y: best[1], f: w.fieldTo(best[0], best[1]), walk: true }))
    R.leg = 0; R.been.push(best); if (R.been.length > 24) R.been.shift()
  }
  /** struck while he roams: he drops it and runs home */
  struck(u: Unit) {
    if (!this.roams.delete(u.id)) return
    const c = this.w.realms[u.team].castle
    if (c) this.own(() => this.w.give(u, { t: 'move', x: c.hx, y: c.hy, f: this.w.fieldTo(c.hx, c.hy) }))
    this.w.emit({ e: 'note', team: u.team, text: `Your ${u.r.name} was attacked: running home`, bad: true, x: u.x, y: u.y })
  }

  // ---------------------------------------------------------------- shooting at a spot of ground
  /** archers and catapults: they come within reach of it and shoot there until told otherwise */
  bombard(us: Unit[], x: number, y: number): number {
    const s = us.filter((u) => u.r.ranged && !u.ctrl && u.kind !== 'spy')
    this.w.stop(s)
    const b = this.w.buildings.find((q) => q.team !== s[0]?.team && this.w.gapTo(q, x, y) < 0.6)
    for (const u of s) u.aimAt = { x, y, on: b?.id ?? 0 }
    return s.length
  }

  // ---------------------------------------------------------------- follow me
  follow(us: Unit[], id: number, shape: Shape): number {
    us = us.filter((u) => u.id !== id && !u.r.mount && !u.ctrl)
    if (!us.length) return 0
    this.w.stop(us); this.behind = null
    let b = this.bands.get(id)
    if (!b) this.bands.set(id, (b = { all: [], ax: 0, ay: 0, at: 0, hx: 1, hy: 0, look: 0, moving: false, init: false, dirty: true, slots: 0, kx: 1, ky: 0, shape }))
    b.shape = shape
    for (const u of us) b.all.push({ id: u.id, la: 0, ls: 0, slot: false, gx: u.x, gy: u.y, sx: 0, sy: 0, sent: false, sentAt: -9, plan: 0 })
    return us.length
  }
  unfollow(id: number) { const b = this.bands.get(id); if (!b) return; const us = b.all.map((f) => this.w.unit(f.id)).filter((u): u is Unit => !!u); this.bands.delete(id); this.behind = null; this.w.stop(us) }
  /** does he guard or follow someone: then not every foe is his */
  tied(u: Unit) { return this.guards.has(u.id) || this.following(u) !== 0 }
  /** may he go for that foe, being a guard or a follower? */
  mayFight(u: Unit, x: number, y: number, m: Mark | null = null) {
    const g = this.guards.get(u.id), w = this.w
    // (taken up a little nearer than it is let go)
    if (g) { const b = w.building(g.ward), v = w.unit(g.ward); if (!b && !v) return true; return hyp(x - (b ? b.cx : v!.x), y - (b ? b.cy : v!.y)) <= this.leash(u, g, m, m && m.id === u.target ? 1 : 0.85) }
    const id = this.following(u), l = id ? w.unit(id) : null
    if (!l) return true
    if (hyp(u.x - l.x, u.y - l.y) > FOLLOW_LEASH) return false
    if (u.r.ranged) return hyp(x - u.x, y - u.y) <= (m ? w.fight.reach(u, m) : u.r.reach) && (u.order.t !== 'idle' || hyp(l.vx, l.vy) < 1.5)
    return hyp(x - l.x, y - l.y) <= FOLLOW_ENGAGE || (!!m && u.struckBy === m.id && w.time - u.struckAt < 3 && hyp(x - u.x, y - u.y) <= FOLLOW_ENGAGE)
  }
  private lead(L: Unit, b: Band) {
    const w = this.w, now = w.time, n = w.nav, us: Unit[] = [], keep: Follower[] = []
    for (const f of b.all) { const u = w.unit(f.id); if (u && !u.ctrl && !u.praying) { keep.push(f); us.push(u) } }
    if (keep.length !== b.all.length) this.behind = null
    b.all = keep
    if (!us.length) return
    const seat = L.on ? w.unit(L.on)! : L, vx = seat.vx, vy = seat.vy, speed = hyp(vx, vy), air = w.mounts.flying(L)
    let stopped = false
    if (!b.init) {
      let hx = vx, hy = vy
      if (speed < 0.8) { let mx = 0, my = 0; for (const u of us) { mx += u.x / us.length; my += u.y / us.length } hx = L.x - mx; hy = L.y - my; if (hyp(hx, hy) < 1.5) { hx = cos(L.yaw); hy = sin(L.yaw) } }
      ;[b.hx, b.hy] = unit(hx, hy); b.ax = L.x; b.ay = L.y; b.at = now; b.init = b.dirty = true
    } else if (!air) {
      const sx = L.x - b.ax, sy = L.y - b.ay, s = hyp(sx, sy), c = s > 1e-3 ? (sx * b.hx + sy * b.hy) / s : 1
      if (s > (c > 0.5 ? 3 : c > -0.5 ? 4.5 : 7.2) && now - b.at >= 0.5) {
        if (c <= 0.5) { b.hx = sx / s; b.hy = sy / s }
        else if (c < 0.978) { const t = atan2(b.hx * sy - b.hy * sx, b.hx * sx + b.hy * sy), a = atan2(b.hy, b.hx) + Math.max(-0.698, Math.min(0.698, t)); b.hx = cos(a); b.hy = sin(a) }
        b.ax = L.x; b.ay = L.y; b.at = now; b.moving = speed > 0.8; b.look = b.moving ? Math.min(speed * 1.7, 13) : 0; b.dirty = true
      } else if (b.moving && (speed < 0.4 || now - b.at > 1.2)) { b.moving = false; b.look = 0; b.ax = L.x; b.ay = L.y; b.at = now; b.dirty = stopped = true }
    }
    const hx = b.hx, hy = b.hy, rx = -hy, ry = hx
    if (b.all.some((f) => !f.slot) || (b.slots - us.length) * 4 > b.slots || hx * b.kx + hy * b.ky < -0.17) {
      const S = slots(us, 0, 0, b.shape, atan2(hy, hx))
      let front = -1e9
      b.all.forEach((f, k) => { f.la = S[k][0] * hx + S[k][1] * hy; f.ls = S[k][0] * rx + S[k][1] * ry; f.slot = true; front = Math.max(front, f.la) })
      for (const f of b.all) f.la -= front
      b.slots = us.length; b.kx = hx; b.ky = hy; b.dirty = true
    }
    if (b.dirty) {
      b.dirty = false
      const fx = b.ax + hx * (b.look - GAP * 2.2), fy = b.ay + hy * (b.look - GAP * 2.2), k = n.near(fx, fy, n.region[n.near(us[0].x, us[0].y)])
      const own = k >= 0 && Math.abs(n.cx(k) - fx) <= 0.5 && Math.abs(n.cy(k) - fy) <= 0.5, X = own || k < 0 ? fx : n.cx(k), Y = own || k < 0 ? fy : n.cy(k)
      const S = w.fit(us, b.all.map((f) => [X + hx * f.la + rx * f.ls, Y + hy * f.la + ry * f.ls] as P), X, Y)
      b.all.forEach((f, i) => { f.gx = S[i][0]; f.gy = S[i][1] })
    }
    const dx = b.moving ? L.x - b.ax : 0, dy = b.moving ? L.y - b.ay : 0
    b.all.forEach((f, k) => {
      const u = us[k]
      if (u.rider || w.mark(u.target)) { f.sent = false; u.pace = 0; return }
      const tx = f.gx + dx, ty = f.gy + dy, d = hyp(u.x - tx, u.y - ty), walks = u.order.t === 'amove' || u.order.t === 'move'
      let want: boolean
      if (stopped) f.plan = Math.min(f.plan, now + (k & 1 ? 0.2 : 0))
      if (stopped && d < ((u.x - tx) * hx + (u.y - ty) * hy > 0 ? 1.8 : 1.1)) { if (walks) w.give(u, { t: 'idle' }); f.sx = tx; f.sy = ty; f.sent = true; want = false }
      else if (stopped) want = true
      else if (!f.sent) want = b.moving || d > 1.1
      else if (hyp(tx - f.sx, ty - f.sy) > 1.4) want = b.moving || walks || d > 1.1
      else want = !walks && d > 2.3 && now - f.sentAt > 1.5
      if (want && now >= f.plan) {
        f.sx = tx; f.sy = ty; f.sent = true; f.sentAt = now; f.plan = now + 0.9 + w.random() * 0.4
        const run = b.moving ? speed > L.r.walk + 0.4 || d > 9 + b.look : d > 6
        this.own(() => w.give(u, { t: 'amove', x: tx, y: ty, f: w.wayTo(u, tx, ty), walk: !run }))
      }
      if (u.order.t === 'amove' && f.sent) {
        const fast = w.runOf(u)
        if (b.moving) { const px = tx - hx * b.look, py = ty - hy * b.look, lag = (px - u.x) * hx + (py - u.y) * hy; u.pace = hyp(px - u.x, py - u.y) > 6 ? fast : Math.max(Math.max(speed * 0.6, 1.5), Math.min(fast, speed * (1 + lag / 4))) } else u.pace = d > 6 ? fast : Math.max(1.4, Math.min(u.r.walk, d * 2.2))
      }
    })
  }

  // ---------------------------------------------------------------- each step
  tick(dt: number) {
    const w = this.w
    for (const m of this.marches) if (m.route && w.tick > m.since) { const us = m.us.map((id) => w.unit(id)).filter((u): u is Unit => !!u); if (us.length < 2 || this.setOut(m, us)) m.route = null }
    if (w.tick % 5) return
    this.rounds(dt * 5); this.closeIn(); this.goOn(dt * 5)
    for (const [id, b] of this.bands) { const l = w.unit(id); if (!l || !b.all.length) { const us = b.all.map((f) => w.unit(f.id)).filter((u): u is Unit => !!u); this.bands.delete(id); this.behind = null; for (const u of us) { u.pace = 0; if (u.order.t === 'amove') w.give(u, { t: 'idle' }) } continue } if (!l.rider) this.lead(l, b) }
    this.pace()
    this.watch()
    if (w.tick % 10 === 0) this.reform()
    for (const [id, r] of this.roams) { const u = w.unit(id); if (!u || u.ctrl || u.rider) { this.roams.delete(id); continue } r.leg += dt * 5; if (u.order.t === 'idle' || r.leg > 40) this.wander(u) }
  }
  /** its part of the number two browsers compare */
  sum(f: (x: number) => void) { f(this.approaches.length); for (const c of this.chains) { f(c.us.length); f(c.items.length); f(+c.on) } f(this.marches.length); f(this.routes.length); f(this.holds.length); for (const [k, g] of this.guards) { f(k); f(g.ward) } for (const [k, b] of this.bands) { f(k); f(b.all.length); f(b.ax) } for (const k of this.roams.keys()) f(k) }
}
const unit = (x: number, y: number): P => { const l = hyp(x, y); return l > 1e-6 ? [x / l, y / l] : [1, 0] }
