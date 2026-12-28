// The ships: sailing, docking, who goes aboard and ashore, fights on deck, the galleon's guns, the harbours
// (after AVLTroopShip, UVLFleet and AVLGalleon). A ship's frame: x to the bow, y to starboard, z over the water.
import { atan2, cos, hyp, sin, sq } from '../core/det.ts'
import { FLEET, PLANK, SHIPS, deckClamp, deckLevel, deckWay, deckZ, type Place, type ShipKind, type ShipRule } from '../core/ships.ts'
import { Sea, type Pt, type Slip } from './sea.ts'
import { DT, turn, wrap, type Building, type Unit, type World } from './world.ts'

export interface Plank { gate: number; side: number; x: number; y: number; z: number; last: number }
interface Dock { x0: number; y0: number; a0: number; x1: number; y1: number; a1: number; t: number; T: number; bulge: number; nx: number; ny: number; slip: number; phase: 0 | 1 }
interface Off { u: number; wait: number; x: number; y: number }
export interface Ship {
  id: number; team: number; kind: ShipKind; plan: ShipRule; x: number; y: number; z: number; yaw: number; px: number; py: number; pyaw: number; hp: number; dead: number; hurtAt: number
  speed: number; vx: number; vy: number; seats: number[]; planks: Plank[]; landed: boolean; name: string
  path: Pt[]; queue: Pt[]; patrol: Pt[] | null; patrolAt: number; sailing: boolean; dock: Dock | null; out: Dock | null; slip: number; goSlip: number
  legX: number; legY: number; legDock: boolean; aside: boolean; blocked: number; shipWait: number; dockTry: number; best: number; bestT: number; astern: number; ban: number; force: number; escapes: number; lane: number; laneT: number; held: number; past: number
  mark: number; planT: number; plans: number; hold: boolean; reload: [number, number]; ripple: { side: number; gun: number; t: number; mark: number } | null; lookT: number; status: string
  mend: number; raided: number; landT: number; lastDown: number; scuttled: boolean
}
/** one who stands, walks or fights on a ship, in the ship's frame */
export interface Rider { ship: number; st: 'up' | 'seat' | 'off' | 'raid' | 'hand' | 'down' | 'walk'; x: number; y: number; z: number; yaw: number; path: Place[]; wait: number; goal: Pt | null; plank: number; idle: number; push: number; deck: boolean }
export interface Harbour { team: number; x: number; y: number; ox: number; oy: number; queue: ShipKind[]; built: number; retry: number }
export type Mark = Unit | Building | Ship

const D = Math.PI / 180, clamp = (v: number, a: number, b: number) => Math.max(a, Math.min(b, v)), smooth = (a: number, b: number, v: number) => { const t = clamp((v - a) / (b - a), 0, 1); return t * t * (3 - 2 * t) }
const out3 = (t: number) => { const q = 1 - clamp(t, 0, 1); return 1 - q * q * q }
const glide = (t: number) => { const A = 0.3, k = 2 / (2 - A); t = clamp(t, 0, 1); return t < A ? (k * t * t) / (2 * A) : k * (t - A / 2) }
const settle = (t: number) => { const A = 0.3; t = clamp(t, 0, 1); return t < A ? (t * t) / A : A + 2 * (t - A) - sq(t - A) / (1 - A) }
const LANE = 2 * 3.438 + 4.5, DOCK_RANGE = 30

export class Fleet {
  readonly sea: Sea
  readonly harbours: Harbour[] = []
  private w: World
  private landings = new Map<number, Off[]>()
  constructor(w: World) {
    this.w = w; this.sea = new Sea(w.map, w.nav, w.region)
    for (const h of w.map.meta.harbours ?? []) this.harbours.push({ team: h.team, x: h.dock[0], y: h.dock[1], ox: h.out[0], oy: h.out[1], queue: [], built: 0, retry: 0 })
    for (const p of w.map.meta.ports) {
      if (!this.harbours.some((h) => h.team === p.team)) continue
      const r = SHIPS.troopship, s = this.freeSlip(p.team, p.ship[0], p.ship[1], 60, r)
      if (s) { const at = this.sea.berth(s, r.stemX, r.hb); this.add('troopship', p.team, at.x, at.y, atan2(-s.oy, -s.ox)) }
    }
  }
  private say(team: number, text: string, bad = false) { this.w.emit({ e: 'note', team, text, bad }) }

  // ---------------------------------------------------------------- the hull
  add(kind: ShipKind, team: number, x: number, y: number, yaw: number): Ship {
    const plan = SHIPS[kind]
    const s: Ship = {
      id: this.w.newId(), team, kind, plan, x, y, z: 0, yaw, px: x, py: y, pyaw: yaw, hp: plan.hp, dead: 0, hurtAt: -99, speed: 0, vx: 0, vy: 0, seats: Array(plan.main.length + plan.fore.length + plan.stern.length).fill(0), planks: [], landed: false, name: plan.name,
      path: [], queue: [], patrol: null, patrolAt: 0, sailing: false, dock: null, out: null, slip: -1, goSlip: -1, legX: x, legY: y, legDock: false, aside: false, blocked: 0, shipWait: 0, dockTry: 0, best: 1e9, bestT: 0, astern: 0, ban: 0, force: 0, escapes: 0, lane: 0, laneT: 0, held: 0, past: 0,
      mark: 0, planT: 9, plans: 0, hold: false, reload: [0, 0], ripple: null, lookT: 0, status: '', mend: 0, raided: 0, landT: 0, lastDown: -9, scuttled: false,
    }
    this.w.ships.push(s); this.w.know(s); this.land(s)
    return s
  }
  local(s: Ship, x: number, y: number): [number, number] { const dx = x - s.x, dy = y - s.y, c = cos(s.yaw), n = sin(s.yaw); return [dx * c + dy * n, dx * n - dy * c] }
  world(s: Ship, x: number, y: number): [number, number] { const c = cos(s.yaw), n = sin(s.yaw); return [s.x + c * x + n * y, s.y + n * x - c * y] }
  /** metres from a point to the hull (0 inside) */
  dist(s: Ship, x: number, y: number) { const [a, b] = this.local(s, x, y), p = s.plan; return hyp(Math.max(p.sternX - a, 0, a - p.stemX), Math.max(Math.abs(b) - p.hb, 0)) }
  /** the point of the hull nearest to one who shoots at it */
  aim(s: Ship, x: number, y: number): [number, number] { const [a, b] = this.local(s, x, y), p = s.plan; return this.world(s, clamp(a, p.sternX * 0.7, p.stemX * 0.7), clamp(b, -p.hb, p.hb)) }
  place(s: Ship, i: number): Place { const p = s.plan, m = p.main.length, f = p.fore.length; return i < m ? p.main[i] : i < m + f ? p.fore[i - m] : p.stern[i - m - f] }

  private aground(p: ShipRule, x: number, y: number, yaw: number) {
    const c = cos(yaw), n = sin(yaw), q = p.hb - 0.4
    let bad = 0
    const at = (a: number, b: number) => { if (!this.sea.wet(x + c * a + n * b, y + n * a - c * b, p.draught)) bad++ }
    at(p.sternX + 0.4, 0); at(p.stemX - 0.7, 0)
    for (const a of [0.55 * p.sternX, 0, 0.5 * p.stemX]) for (let b = -1; b <= 1; b++) at(a, b * q)
    return bad
  }
  /** the water between two hulls (below 0: they overlap) */
  private gap(p: ShipRule, x: number, y: number, yaw: number, o: Ship) {
    const q = o.plan, ma = (p.sternX + p.stemX) / 2, mb = (q.sternX + q.stemX) / 2, la = (p.stemX - p.sternX) / 2, lb = (q.stemX - q.sternX) / 2
    const c = cos(yaw), n = sin(yaw), oc = cos(o.yaw), on = sin(o.yaw), dx = o.x + oc * mb - (x + c * ma), dy = o.y + on * mb - (y + n * ma)
    const cc = Math.abs(c * oc + n * on), sc = Math.abs(c * on - n * oc)
    return Math.max(Math.abs(dx * c + dy * n) - la - lb * cc - q.hb * sc, Math.abs(-dx * n + dy * c) - p.hb - q.hb * cc - lb * sc, Math.abs(dx * oc + dy * on) - lb - la * cc - p.hb * sc, Math.abs(-dx * on + dy * oc) - q.hb - p.hb * cc - la * sc)
  }
  private near(s: Ship, r: number) { const out: Ship[] = []; for (const o of this.w.ships) if (o !== s && !o.dead && sq(o.x - s.x) + sq(o.y - s.y) < r * r) out.push(o); return out }
  private clear(s: Ship, x: number, y: number, yaw: number) {
    if (s.past > 0) return true
    for (const o of this.near(s, 45)) { const g = this.gap(s.plan, x, y, yaw, o); if (g < 2 && g < this.gap(s.plan, s.x, s.y, s.yaw, o) - 0.005) return false }
    return true
  }
  /** the cells where still ships lie, for the ways round them */
  private taken(s: Ship) {
    const out = new Set<number>(), S = this.sea
    for (const o of this.w.ships) {
      if (o === s || o.dead || o.sailing) continue
      const c = cos(o.yaw), n = sin(o.yaw), m = s.plan.hb + 1.5, p = o.plan
      for (let a = p.sternX - m; a <= p.stemX + m; a += 1.2) for (let b = -p.hb - m; b <= p.hb + m; b += 1.2) { const k = S.cell(o.x + c * a + n * b, o.y + n * a - c * b); if (k >= 0) out.add(k) }
    }
    return out
  }

  // ---------------------------------------------------------------- the slips and berths
  slipFree(sl: Slip, but?: Ship) {
    for (const o of this.w.ships) {
      if (o === but || o.dead) continue
      if (o.goSlip === sl.id || o.slip === sl.id || o.dock?.slip === sl.id || o.out?.slip === sl.id) return false
      const dx = o.x - sl.hx, dy = o.y - sl.hy, a = dx * sl.ox + dy * sl.oy
      if (a > -4 && a < sl.len + 8 && Math.abs(-dx * sl.oy + dy * sl.ox) < sl.hw + 2) return false
    }
    return true
  }
  private freeSlip(team: number, x: number, y: number, reach: number, r: ShipRule, but?: Ship): Slip | null {
    let best: Slip | null = null, bd = reach
    for (const s of this.sea.slips) { if ((team >= 0 && s.team !== team) || s.hw < r.hb + 0.3 || !this.slipFree(s, but)) continue; const at = this.sea.berth(s, r.stemX, r.hb), d = hyp(at.x - x, at.y - y); if (d < bd) { bd = d; best = s } }
    return best
  }
  private findBerth(s: Ship, radius: number, px: number, py: number): { x: number; y: number; yaw: number; slip: number } | null {
    const S = this.sea, p = s.plan
    let pick: Slip | null = null, bs = 1e9
    for (const sl of S.slips) {
      if (sl.hw < p.hb + 0.3 || !this.slipFree(sl, s)) continue
      const lie = S.berth(sl, p.stemX, p.hb), m = S.berth(sl, p.stemX, p.hb, true)
      if (Math.min(hyp(lie.x - s.x, lie.y - s.y), hyp(m.x - s.x, m.y - s.y)) > radius || !S.isWater(m.x, m.y)) continue
      const a = S.openNear(s.x, s.y, 8), b = S.openNear(m.x, m.y, 3)
      if (hyp(m.x - s.x, m.y - s.y) > 6 && (a < 0 || b < 0 || !S.line(S.px(a), S.py(a), S.px(b), S.py(b)))) continue
      const sc = Math.min(hyp(lie.x - px, lie.y - py), hyp(m.x - px, m.y - py)) + 2 * Math.abs(wrap(atan2(-sl.oy, -sl.ox) - s.yaw)) / D / 100
      if (sc < bs) { bs = sc; pick = sl }
    }
    if (pick) { const l = S.berth(pick, p.stemX, p.hb); return { x: l.x, y: l.y, yaw: atan2(-pick.oy, -pick.ox), slip: pick.id } }
    // else alongside a shore or a quay
    const list: { x: number; y: number; yaw: number; nx: number; ny: number; sc: number }[] = [], R = Math.ceil(radius / 2.5), c0 = S.cell(s.x, s.y), i0 = c0 % S.n, j0 = (c0 / S.n) | 0, own = S.sea[Math.max(0, S.openNear(s.x, s.y, 8))]
    for (let j = Math.max(0, j0 - R); j <= Math.min(S.n - 1, j0 + R); j++) for (let i = Math.max(0, i0 - R); i <= Math.min(S.n - 1, i0 + R); i++) {
      const k = j * S.n + i
      if (S.sea[k] !== own || S.room[k] > 4.2) continue
      const x = S.px(k), y = S.py(k)
      if (hyp(x - s.x, y - s.y) > radius || S.inSlipZone(x, y)) continue
      const l = S.landing(x, y, 9.5)
      if (!l || l.z < -0.3 || l.z > p.gates[0][2] + 1.2) continue
      const to = atan2(l.y - y, l.x - x)
      for (const side of [1, -1]) for (const sw of [0, 15 * D, -15 * D]) {
        const yaw = wrap(to + side * Math.PI / 2 + sw)
        list.push({ x, y, yaw, nx: cos(to), ny: sin(to), sc: hyp(l.x - px, l.y - py) + 0.5 * l.d + (2 * Math.abs(wrap(yaw - s.yaw))) / D / 100 + (sw ? 0.6 : 0) })
      }
    }
    list.sort((a, b) => a.sc - b.sc)
    let tried = 0
    for (const q of list) {
      if (this.aground(p, q.x, q.y, q.yaw)) continue
      if (this.near(s, 80).some((o) => this.gap(p, q.x, q.y, q.yaw, o) < 2.5)) continue
      if (++tried > 24) break
      const c = cos(q.yaw), n = sin(q.yaw), side = q.nx * n - q.ny * c > 0 ? 1 : -1, sx = n * side, sy = -c * side
      let x = q.x, y = q.y
      for (let d = 0; d < 90; d++) {
        const X = x + sx * 0.1, Y = y + sy * 0.1
        let ok = true
        for (const f of [0.75 * p.sternX, 0.4 * p.sternX, 0, 0.35 * p.stemX, 0.6 * p.stemX]) if (!S.wet(X + c * f + sx * (p.hb + PLANK.sideGap + 0.1), Y + n * f + sy * (p.hb + PLANK.sideGap + 0.1), 0)) ok = false
        if (!ok || this.aground(p, X, Y, q.yaw) || this.near(s, 60).some((o) => this.gap(p, X, Y, q.yaw, o) < 0.55)) break
        x = X; y = Y
      }
      if ([p.sternX, p.stemX].some((a) => [-p.hb, p.hb].some((b) => S.inSlipZone(x + c * a + n * b, y + n * a - c * b)))) continue
      if (this.gangplanks(p, x, y, q.yaw).length) return { x, y, yaw: q.yaw, slip: -1 }
    }
    return null
  }
  /** where the gangplanks of a ship lying so reach the land */
  private gangplanks(p: ShipRule, x: number, y: number, yaw: number): Plank[] {
    const c = cos(yaw), n = sin(yaw), out: Plank[] = [], w = this.w
    const best: { P: Plank; d: number }[] = []
    for (const side of [1, -1]) {
      const got: { P: Plank; d: number }[] = []
      p.gates.forEach(([gx, gy, gz], gate) => {
        const X = x + c * gx + n * side * (gy + 1.2), Y = y + n * gx - c * side * (gy + 1.2)
        const l = this.sea.landing(X, Y, PLANK.reach)
        if (!l) return
        // (its foot a little way onto the land, so that he who steps down stands on it)
        const dx = l.x - x, dy = l.y - y, ly = (dx * n - dy * c) * side, h = l.z - gz
        if (ly < p.hb - 0.3 || h < -1.9 - (gz - 1.5) - 0.3 || h > 1.2 || l.d > PLANK.reach) return
        if (got.length && hyp(got[0].P.x - l.x, got[0].P.y - l.y) < 2) return
        got.push({ P: { gate, side, x: l.x, y: l.y, z: l.z, last: -9 }, d: l.d })
      })
      if (got.length && (!best.length || got.length > best.length || (got.length === best.length && got[0].d < best[0].d))) { best.length = 0; best.push(...got) }
    }
    for (const b of best) out.push(b.P)
    void w
    return out
  }
  private land(s: Ship) { s.planks = this.gangplanks(s.plan, s.x, s.y, s.yaw); s.landed = s.planks.length > 0; s.landT = this.w.time; const f = this.sea.slipAt(s.x, s.y, cos(s.yaw), sin(s.yaw), s.plan.stemX, s.plan.sternX); s.slip = f ? f.id : -1 }

  // ---------------------------------------------------------------- orders to a ship
  own(team: number, ids: unknown): Ship[] { if (!Array.isArray(ids)) return []; const out = new Set<Ship>(); for (const i of ids.slice(0, 40)) { const s = this.w.ship(i as number); if (s && s.team === team) out.add(s) } return [...out] }
  sail(s: Ship, x: number, y: number, queue = false) {
    if (s.dead) return
    s.mark = 0; s.hold = false; s.status = ''
    if (queue && s.sailing && !s.patrol) { s.queue.push({ x, y }); s.legDock = false; return }
    s.queue = []; s.patrol = null
    if (!this.leg(s, x, y, true)) this.say(s.team, 'The ship cannot sail there', true)
  }
  /** several in line abreast */
  sailAll(list: Ship[], x: number, y: number, queue: boolean) {
    if (list.length < 2) { for (const s of list) this.sail(s, x, y, queue); return }
    const cx = list.reduce((a, s) => a + s.x, 0) / list.length, cy = list.reduce((a, s) => a + s.y, 0) / list.length, f = atan2(y - cy, x - cx), c = cos(f), n = sin(f)
    const land = !this.sea.isWater(x, y)
    const sorted = [...list].sort((a, b) => (a.x * n - a.y * c) - (b.x * n - b.y * c)), step = 1.5 * 24.6
    sorted.forEach((s, i) => { const row = (i / 4) | 0, m = Math.min(4, list.length - row * 4), a = ((i % 4) - (m - 1) / 2) * (land ? 26 : step), b = -row * step; this.sail(s, x + n * a + c * b, y - c * a + n * b, queue) })
  }
  patrol(s: Ship, x: number, y: number, extend = false) {
    if (s.dead) return
    const p = this.sea.nearestOpen(s.x, s.y, x, y, 60)
    if (!p) { this.say(s.team, 'The ship cannot patrol there', true); return }
    s.mark = 0; s.hold = false; s.queue = []; s.status = 'On patrol'
    if (extend && s.patrol) { s.patrol.push(p); return }
    const k = this.sea.openNear(s.x, s.y, 10)
    s.patrol = [k >= 0 ? { x: this.sea.px(k), y: this.sea.py(k) } : { x: s.x, y: s.y }, p]; s.patrolAt = 1
    if (!this.leg(s, p.x, p.y, false)) { s.patrol = null; this.say(s.team, 'The ship cannot patrol there', true) }
  }
  halt(s: Ship) { if (s.dead) return; s.queue = []; s.patrol = null; s.mark = 0; s.hold = false; s.status = ''; if (s.sailing && !s.out) this.finish(s) }
  strike(s: Ship, id: number) {
    const t = this.w.mark(id)
    if (s.dead || s.kind !== 'galleon' || !t || t.team === s.team) return
    s.mark = id; s.planT = 9; s.plans = 0; s.queue = []; s.patrol = null
  }

  private finish(s: Ship) { s.sailing = false; s.path = []; s.legDock = false; s.goSlip = -1; s.speed = 0; s.vx = s.vy = 0; s.astern = 0; if (!s.landed) this.land(s) }
  /** the planks come in: whoever is on one goes back, a foe's boarders and the ship's own hands leap ashore */
  private castOff(s: Ship) {
    const w = this.w
    for (const u of w.units) {
      const r = u.rider
      if (!r || r.ship !== s.id || u.dead) continue
      if (r.st === 'raid' || r.st === 'hand' || r.st === 'down') this.ashore(u, s)
      else if (r.st === 'up' && !r.deck) this.ashore(u, s)
      else if (r.st === 'off') { if (r.deck) { r.st = 'up'; r.path = []; if (this.seatOf(s, u) < 0) this.seat(s, u) } else this.ashore(u, s) }
    }
    this.landings.delete(s.id); s.planks = []; s.landed = false
  }
  /** one of them stands by the gangplank's foot */
  private ashore(u: Unit, s: Ship) {
    const w = this.w, r = u.rider!, p = s.planks[r.plank] ?? s.planks[0]
    if (!p) { this.unseat(s, u); u.rider = null; w.hurt(u, 1e6, 1 - u.team, 0); return }
    let k = -1
    const [gx, gy] = this.world(s, s.plan.gates[p.gate][0], p.side * s.plan.gates[p.gate][1]), L = hyp(p.x - gx, p.y - gy) || 1, fx = (p.x - gx) / L, fy = (p.y - gy) / L
    for (let i = 0; i < 30 && k < 0; i++) { const a = 0.8 + Math.floor(i / 3) * 1.1, b = ((i % 3) - 1) * 1.1, x = p.x + fx * a - fy * b, y = p.y + fy * a + fx * b, c = w.nav.cell(x, y); if (w.nav.free(c) && w.nav.region[c] === w.region && !w.units.some((o) => o !== u && !o.dead && !o.rider && sq(o.x - x) + sq(o.y - y) < 0.7)) k = c }
    if (k < 0) k = w.nav.near(p.x, p.y, w.region)
    this.unseat(s, u); u.rider = null; u.safeAt = w.time
    u.x = w.nav.cx(k); u.y = w.nav.cy(k); u.z = w.map.stand(u.x, u.y); u.homeX = u.x; u.homeY = u.y; u.swing = -1; u.vx = u.vy = 0
    w.give(u, { t: 'idle' })
  }

  private leg(s: Ship, x: number, y: number, last: boolean): boolean {
    const S = this.sea, p = s.plan
    let fx = s.x, fy = s.y, slip: Slip | null = null
    if (!s.out) slip = S.slipAt(s.x, s.y, cos(s.yaw), sin(s.yaw), p.stemX, p.sternX)
    if (slip) { const m = S.berth(slip, p.stemX, p.hb, true); fx = m.x; fy = m.y } else if (s.out) { fx = s.out.x1; fy = s.out.y1 }
    // back into the very slip it lies in, or to the shore it is at: nothing to do
    const goal = S.nearestOpen(fx, fy, x, y, 150)
    if (!goal) return false
    const near = S.landing(goal.x, goal.y, 14), land = !S.isWater(x, y) || (!!near && near.z < p.gates[0][2] + 1.2)
    s.legX = x; s.legY = y; s.legDock = last && !s.hold && !s.patrol && land
    const g = this.goalNear(s, goal.x, goal.y, s.legDock ? 7.5 : s.hold ? 11 : 12.5, s.legDock || s.hold ? 12 : 25)
    const start = { x: fx, y: fy }
    let route = S.route(start.x, start.y, g.x, g.y, this.taken(s))
    if (!route) return false
    this.castOff(s)
    s.sailing = true; s.dock = null; s.goSlip = -1; s.blocked = s.shipWait = s.dockTry = s.bestT = s.ban = s.force = s.escapes = s.laneT = 0; s.astern = 0; s.best = 1e9; s.aside = false
    if (slip) {
      const d = hyp(fx - s.x, fy - s.y)
      if (d > 0.3) { s.out = { x0: s.x, y0: s.y, a0: s.yaw, x1: fx, y1: fy, a1: s.yaw, t: 0, T: clamp(d / 7, 2, 4), bulge: 0, nx: 0, ny: 0, slip: slip.id, phase: 0 }; s.slip = slip.id }
    } else if (!s.out) {
      const l = S.nearestLand(s.x, s.y, 15), k = S.cell(s.x, s.y)
      if (k >= 0 && !S.deep[k] && l) {
        // off the shore sideways, before it turns
        const c = cos(s.yaw), n = sin(s.yaw), side = (l.x - s.x) * n - (l.y - s.y) * c > 0 ? -1 : 1
        for (const o of [11, 8, 5]) {
          const X = s.x + n * side * o, Y = s.y - c * side * o
          if (!S.isOpen(X, Y) || this.aground(p, X, Y, s.yaw) || !this.clear(s, X, Y, s.yaw)) continue
          const r2 = S.route(X, Y, g.x, g.y, this.taken(s))
          if (r2) { route = r2; route.unshift({ x: X, y: Y }); s.aside = true }
          break
        }
      }
      if (!s.aside && route.length > 1 && hyp(route[0].x - s.x, route[0].y - s.y) < 4) route.shift()
    }
    s.path = route
    return true
  }
  /** a place to lie near a point: room for the hull, nobody else's */
  private goalNear(s: Ship, x: number, y: number, want: number, shift: number): Pt {
    const S = this.sea, R = Math.ceil(shift / 2.5), k0 = S.cell(x, y), sea = S.seaAt(x, y), free = (X: number, Y: number) => !this.w.ships.some((o) => { if (o === s || o.dead) return false; const g = o.sailing && o.path.length ? o.path[o.path.length - 1] : o; return hyp(g.x - X, g.y - Y) < s.plan.stemX + 2 + o.plan.hb })
    let best: Pt = { x, y }, bd = 1e9, roomy: Pt | null = null, rr = -1
    if (S.roomAt(x, y) >= want && free(x, y)) return best
    for (let j = -R; j <= R; j++) for (let i = -R; i <= R; i++) {
      const k = k0 + j * S.n + i, d = hyp(i, j) * 2.5
      if (d > shift || S.sea[k] !== sea || !sea) continue
      const X = S.px(k), Y = S.py(k), r = S.roomAt(X, Y)
      if (!free(X, Y)) continue
      if (r >= want && d < bd) { bd = d; best = { x: X, y: Y } }
      if (r > rr + 0.01) { rr = r; roomy = { x: X, y: Y } }
    }
    return bd < 1e9 ? best : roomy ?? best
  }

  // ---------------------------------------------------------------- under way
  private left(s: Ship) { let d = 0, x = s.x, y = s.y; for (const p of s.path) { d += hyp(p.x - x, p.y - y); x = p.x; y = p.y } return d }
  private along(s: Ship, d: number): Pt { let x = s.x, y = s.y; for (const p of s.path) { const l = hyp(p.x - x, p.y - y); if (l >= d) return { x: x + ((p.x - x) * d) / l, y: y + ((p.y - y) * d) / l }; d -= l; x = p.x; y = p.y } return { x, y } }
  private arrive(s: Ship) {
    if (s.patrol) { s.patrolAt = (s.patrolAt + 1) % s.patrol.length; const p = s.patrol[s.patrolAt]; if (!this.leg(s, p.x, p.y, false)) this.halt(s); return }
    const q = s.queue.shift()
    if (q) { const rest = s.queue; if (!this.leg(s, q.x, q.y, !rest.length)) { this.finish(s); this.say(s.team, 'The ship cannot sail there', true) } s.queue = rest; return }
    if (s.legDock) {
      const b = this.findBerth(s, DOCK_RANGE, s.legX, s.legY)
      if (b) { this.moor(s, b); return }
      this.finish(s); if (!s.landed && !this.sea.isWater(s.legX, s.legY)) this.say(s.team, 'No clear landing here. Try another stretch of shore.', true)
      return
    }
    this.finish(s)
  }
  private moor(s: Ship, b: { x: number; y: number; yaw: number; slip: number }) {
    const S = this.sea, p = s.plan
    let x1 = b.x, y1 = b.y, phase: 0 | 1 = 0
    if (b.slip >= 0) {
      const sl = S.slips[b.slip], m = S.berth(sl, p.stemX, p.hb, true), dx = s.x - m.x, dy = s.y - m.y, across = Math.abs(-dx * sl.oy + dy * sl.ox)
      s.goSlip = b.slip
      if (across < 0.6 && Math.abs(wrap(b.yaw - s.yaw)) < 8 * D && dx * sl.ox + dy * sl.oy < 6) phase = 1
      else {
        if (hyp(dx, dy) > 9 && s.escapes < 5) {
          // round to the slip's mouth first
          const r = S.route(s.x, s.y, m.x, m.y, this.taken(s))
          if (r && hyp(r[r.length - 1].x - m.x, r[r.length - 1].y - m.y) < 9) { s.path = r; s.sailing = true; s.best = 1e9; s.bestT = 0; s.escapes = 5; return }
        }
        x1 = m.x; y1 = m.y
      }
    }
    const d = hyp(x1 - s.x, y1 - s.y), sw = Math.abs(wrap(b.yaw - s.yaw)), c = cos(b.yaw), n = sin(b.yaw), off = (x1 - s.x) * n - (y1 - s.y) * c, side = off >= 0 ? 1 : -1
    s.path = []; s.speed = 0; s.sailing = true
    s.dock = { x0: s.x, y0: s.y, a0: s.yaw, x1, y1, a1: b.yaw, t: 0, T: phase ? clamp(d / 7, 2, 4) : (1 + 0.5 * Math.max(d / 30, sw / Math.PI)) * (d > 12 ? 1.6 : 1), bulge: b.slip >= 0 ? 0 : clamp(Math.abs(sin(sw)) * p.stemX * 0.9 + (sw > Math.PI / 2 ? p.stemX * 0.9 : 0) - Math.max(Math.abs(off), 0), 0, 12), nx: n * side, ny: -c * side, slip: b.slip, phase }
  }
  private tickDock(s: Ship) {
    const d = s.dock!, x = s.x, y = s.y
    d.t = Math.min(d.T, d.t + DT)
    const T = d.t / d.T
    if (d.phase) { const g = settle(T); s.x = d.x0 + (d.x1 - d.x0) * g; s.y = d.y0 + (d.y1 - d.y0) * g; s.yaw = wrap(d.a0 + wrap(d.a1 - d.a0) * out3(T * 2)) }
    else {
      const c = cos(d.a1), n = sin(d.a1), dx = d.x1 - d.x0, dy = d.y1 - d.y0, a = dx * c + dy * n, b = dx * n - dy * c, i = smooth(0.2, 1, T), o = out3(T), bu = d.bulge * sin(Math.PI * Math.min(T / 0.8, 1)) * (1 - i / 2)
      s.x = d.x0 + c * a * o + n * b * i - d.nx * bu; s.y = d.y0 + n * a * o - c * b * i - d.ny * bu; s.yaw = wrap(d.a0 + wrap(d.a1 - d.a0) * out3(T / 0.75))
    }
    s.vx = (s.x - x) / DT; s.vy = (s.y - y) / DT; s.speed = hyp(s.vx, s.vy)
    if (T < 1) return
    if (d.slip >= 0 && !d.phase) {
      const l = this.sea.berth(this.sea.slips[d.slip], s.plan.stemX, s.plan.hb), D2 = hyp(l.x - s.x, l.y - s.y)
      s.dock = { x0: s.x, y0: s.y, a0: s.yaw, x1: l.x, y1: l.y, a1: d.a1, t: 0, T: clamp(D2 / 7, 2, 4), bulge: 0, nx: 0, ny: 0, slip: d.slip, phase: 1 }
      return
    }
    s.x = d.x1; s.y = d.y1; s.yaw = d.a1; s.dock = null; this.finish(s); this.land(s)
    this.w.emit({ e: 'docked', team: s.team, x: s.x, y: s.y, z: 1 })
  }
  private tickSail(s: Ship) {
    const S = this.sea, p = s.plan
    // held by other hulls for long: it slips past them
    if (s.past > 0 && (s.past -= DT) <= 0 && this.near(s, 45).some((o) => this.gap(p, s.x, s.y, s.yaw, o) < 0.6)) s.past = DT
    if (s.held > 6) { s.held = 0; s.past = 2 }
    if (s.out) {
      const o = s.out, x = s.x, y = s.y
      // (it waits in its slip while another lies across the way out)
      const g = glide((o.t + DT) / o.T), X = o.x0 + (o.x1 - o.x0) * g, Y = o.y0 + (o.y1 - o.y0) * g
      if (this.near(s, 45).some((q) => { const a = this.gap(p, X, Y, s.yaw, q); return a < 1 && a < this.gap(p, s.x, s.y, s.yaw, q) - 0.003 })) { s.speed = s.vx = s.vy = 0; s.held += DT; if (o.t) { o.t = 0; o.x0 = s.x; o.y0 = s.y } if (s.past <= 0) return }
      o.t += DT; s.x = X; s.y = Y; s.vx = (X - x) / DT; s.vy = (Y - y) / DT; s.speed = hyp(s.vx, s.vy)
      if (o.t >= o.T) { s.out = null; s.slip = -1; s.speed = 0 }
      return
    }
    if (!s.path.length) return this.arrive(s)
    const fx = cos(s.yaw), fy = sin(s.yaw)
    if (s.aside) {
      const q = s.path[0], d = hyp(q.x - s.x, q.y - s.y)
      if (d < 0.6) { s.path.shift(); s.aside = false; return }
      const X = s.x + ((q.x - s.x) / d) * 3.5 * DT, Y = s.y + ((q.y - s.y) / d) * 3.5 * DT
      if (this.clear(s, X, Y, s.yaw)) { s.vx = (X - s.x) / DT; s.vy = (Y - s.y) / DT; s.x = X; s.y = Y; s.blocked = 0 } else if ((s.held += DT, s.blocked += DT) > 4) { s.path.shift(); s.aside = false }
      return
    }
    const go = s.queue.length > 0 || !!s.patrol, cruise = p.cruise
    while (s.path.length > 1) { const q = s.path[0], dx = q.x - s.x, dy = q.y - s.y, d = hyp(dx, dy); if (d < 6 || (d < 25 && dx * fx + dy * fy <= 0)) s.path.shift(); else break }
    const left = this.left(s)
    if (s.path.length === 1 && left < (go ? 7 : 0.4)) return this.arrive(s)
    if (s.legDock && !go && s.path.length === 1 && left < 15 && (s.dockTry -= DT) <= 0) { s.dockTry = 0.5; const b = this.findBerth(s, DOCK_RANGE, s.legX, s.legY); if (b) return this.moor(s, b) }
    // progress, or a way out of a corner
    if (left < s.best - 1) { s.best = left; s.bestT = 0 } else if ((s.bestT += DT) > 5) {
      s.bestT = 0; s.best = 1e9
      if (s.path.length === 1 && left < 25) return this.arrive(s)
      if (++s.escapes <= 2 || (s.escapes > 5 && s.escapes <= 7)) { const d = S.nearestDeep(s.x, s.y, 20), r = S.route(d?.x ?? s.x, d?.y ?? s.y, s.path[s.path.length - 1].x, s.path[s.path.length - 1].y, this.taken(s)); if (r) { s.path = r; if (d && hyp(d.x - s.x, d.y - s.y) > 3 && this.clear(s, d.x, d.y, s.yaw)) { r.unshift(d); s.aside = true } } }
      else if (s.escapes === 3 || s.escapes === 8) s.force = 4
      else { this.finish(s); this.say(s.team, 'The ship cannot get through there', true); return }
    }
    const room = S.roomAt(s.x, s.y), look = clamp(s.speed * 0.9, 5, Math.max(5, Math.min(13, 2 * (room - p.hb))))
    let aim = this.along(s, look), cap = cruise, bias = 0
    // the other ships
    s.laneT -= DT
    for (const o of this.near(s, 70)) {
      const dx = o.x - s.x, dy = o.y - s.y, rvx = o.vx - s.vx, rvy = o.vy - s.vy
      if (dx * rvx + dy * rvy >= 0) continue
      let soon = false
      for (const t of [0.75, 1.5, 2.5, 3.5, 5]) { const sx = o.x, sy = o.y; o.x += o.vx * t; o.y += o.vy * t; const g = this.gap(p, s.x + s.vx * t, s.y + s.vy * t, s.yaw, o); o.x = sx; o.y = sy; if (g < 6) { soon = true; break } }
      if (!soon) continue
      const a = Math.abs(wrap(o.yaw - s.yaw)), right = dx * fy - dy * fx > 0
      if (o.speed < 0.5 || a < 50 * D) { if (s.laneT <= 0) { s.lane = right ? -1 : 1; s.laneT = 3 } cap = Math.min(cap, o.speed < 0.5 ? cruise / 2 : Math.max(o.speed * 0.9, 1.5)) }
      else if (a > 135 * D) { s.lane = 1; s.laneT = 3; cap = Math.min(cap, cruise * 0.6) }
      else if (right) { bias = -30 * D; cap = Math.min(cap, cruise * 0.25) }
    }
    if (s.laneT > 0) {
      const q = this.along(s, Math.max(look, 15)), l = hyp(q.x - s.x, q.y - s.y) || 1, ux = (q.x - s.x) / l, uy = (q.y - s.y) / l
      for (const f of [1, 0.6]) { const X = q.x + uy * s.lane * LANE * f, Y = q.y - ux * s.lane * LANE * f; if (S.isOpen(X, Y) && S.roomAt(X, Y) > p.hb && S.line(s.x, s.y, X, Y)) { aim = { x: X, y: Y }; break } }
    }
    const end = s.path.length === 1 && !go
    let off = wrap(atan2(aim.y - s.y, aim.x - s.x) + bias - s.yaw)
    const aOff = Math.abs(off)
    // no room to swing: astern first
    s.ban -= DT
    if (s.astern > 0) { s.astern -= DT; if (aOff < 70 * D || s.astern <= 0) { s.astern = 0; s.ban = 5 } }
    else if (aOff > 110 * D && s.speed < 2 && s.ban <= 0 && room < p.stemX + 3 && !this.swing(s, off)) { if (this.swing(s, off > 0 ? off - 2 * Math.PI : off + 2 * Math.PI)) off = off > 0 ? off - 2 * Math.PI : off + 2 * Math.PI; else s.astern = 6 }
    let target = cruise * clamp(1 - (aOff / D - 10) / 45, 0, 1)
    // slower for the corners ahead, and for the end
    let ahead = hyp(s.path[0].x - s.x, s.path[0].y - s.y)
    for (let i = 0; i < Math.min(4, s.path.length - 1) && ahead < 60; i++) {
      const a = i ? s.path[i - 1] : s, b = s.path[i], c = s.path[i + 1], th = Math.abs(wrap(atan2(c.y - b.y, c.x - b.x) - atan2(b.y - a.y, b.x - a.x))), sp = Math.max(0.5, S.roomAt(b.x, b.y) - p.hb), R = sp / Math.max(0.02, 1 / Math.max(0.1, cos(th / 2)) - 1)
      const V = Math.max((R * p.pivot) / (1 + (R * Math.max(p.pivot - p.turn, 0)) / cruise), 1.2)
      target = Math.min(target, Math.sqrt(V * V + 2 * p.accel * 1.5 * Math.max(0, ahead - 6)))
      ahead += hyp(c.x - b.x, c.y - b.y)
    }
    if (end) { target = Math.min(target, Math.sqrt(2 * p.accel * Math.max(0, left - 0.3)) + 0.5); if (left < 4.5) target = Math.min(target, 1.6) }
    if (s.patrol && s.path.length === 1) target = Math.max(target, aOff < 30 * D ? 2 : 0)
    if (aOff > 25 * D && room < p.stemX) target = Math.min(target, 0.4)
    target = Math.min(target, cap)
    if (s.astern > 0) target = -3.2
    s.speed += clamp(target - s.speed, -p.accel * 2.5 * DT, p.accel * DT)
    const rate = (p.pivot + (p.turn - p.pivot) * clamp(Math.abs(s.speed) / cruise, 0, 1)) * (s.astern > 0 ? 0.6 : 1), da = clamp(off, -rate * DT, rate * DT), now = this.aground(p, s.x, s.y, s.yaw), wet = S.isWater(s.x, s.y)
    const fits = (x: number, y: number, a: number) => s.force > 0 || ((S.isWater(x, y) || !wet) && this.aground(p, x, y, a) <= now)
    s.force -= DT
    const step = (v: number, a: number, sx = 0, sy = 0): boolean => {
      const yaw = wrap(s.yaw + a), x = s.x + cos(yaw) * v * DT + sx, y = s.y + sin(yaw) * v * DT + sy
      if (!fits(x, y, yaw) || !this.clear(s, x, y, yaw)) return false
      s.vx = (x - s.x) / DT; s.vy = (y - s.y) / DT; s.x = x; s.y = y; s.yaw = yaw
      return true
    }
    if (step(s.speed, da)) { s.blocked = Math.max(0, s.blocked - DT); s.shipWait = Math.max(0, s.shipWait - DT * 0.5); s.held = Math.max(0, s.held - DT * 0.5); return }
    s.blocked += DT
    const yaw = wrap(s.yaw + da), held = fits(s.x + cos(yaw) * s.speed * DT, s.y + sin(yaw) * s.speed * DT, yaw)
    s.speed *= 0.8
    if (held) {
      // another ship is in the way: he waits, then goes round
      s.shipWait += DT; s.held += DT; s.bestT = Math.max(0, s.bestT - DT * 0.7)
      if (end && left < 35 && s.shipWait > 1) { s.shipWait = 0; return this.arrive(s) }
      if (s.shipWait > 1.5) { s.shipWait = -1.5; const g = s.path[s.path.length - 1], r = S.route(s.x, s.y, g.x, g.y, this.taken(s)); if (r) s.path = r }
      if (step(0, da)) return
      if (s.blocked > 2 && step(-1.5, 0)) return
      s.vx = s.vy = 0; return
    }
    const l = S.nearestLand(s.x, s.y, 15), ld = l ? hyp(l.x - s.x, l.y - s.y) || 1 : 1, side = l ? ((l.x - s.x) * fy - (l.y - s.y) * fx > 0 ? -1 : 1) : 0
    void ld
    if (step(0, da) || step(1.2, da) || step(1.2, 0) || (side && step(0, 0, fy * side * 1.2 * DT, -fx * side * 1.2 * DT)) || step(-1.6, da) || step(-1.6, 0)) return
    s.vx = s.vy = 0; s.speed = 0
  }
  /** can it turn on the spot that far */
  private swing(s: Ship, off: number) { const m = Math.ceil(Math.abs(off) / (30 * D)), now = this.aground(s.plan, s.x, s.y, s.yaw); for (let i = 1; i <= m; i++) { const a = s.yaw + (off * i) / m; if (this.aground(s.plan, s.x, s.y, a) > now || !this.clear(s, s.x, s.y, a)) return false } return true }
  /** two still hulls that overlap drift apart */
  private apart(s: Ship) {
    for (const o of this.near(s, 40)) {
      if (o.sailing || this.gap(s.plan, s.x, s.y, s.yaw, o) >= 0) continue
      if (s.landed && !o.landed) continue
      if (s.landed === o.landed && s.id < o.id) continue
      let best = this.gap(s.plan, s.x, s.y, s.yaw, o), bx = 0, by = 0
      const now = this.aground(s.plan, s.x, s.y, s.yaw)
      for (let i = 0; i < 16; i++) { const X = s.x + cos((i * Math.PI) / 8) * 1.5 * DT, Y = s.y + sin((i * Math.PI) / 8) * 1.5 * DT, g = this.gap(s.plan, X, Y, s.yaw, o); if (g > best + 1e-6 && this.aground(s.plan, X, Y, s.yaw) <= now) { best = g; bx = X - s.x; by = Y - s.y } }
      if (bx || by) { if (s.landed) this.castOff(s); s.x += bx; s.y += by; if (best >= 0) this.land(s) }
      return
    }
  }

  // ---------------------------------------------------------------- who is aboard
  seatOf(s: Ship, u: Unit) { return s.seats.indexOf(u.id) }
  unseat(s: Ship, u: Unit) { const i = s.seats.indexOf(u.id); if (i >= 0) s.seats[i] = 0 }
  /** a place for him: heroes on the sterncastle, bowmen on the forecastle first */
  private seat(s: Ship, u: Unit): number {
    const p = s.plan, m = p.main.length, f = p.fore.length, n = s.seats.length, had = this.seatOf(s, u)
    if (had >= 0) return had
    const from = (a: number, b: number) => { for (let i = a; i < b; i++) if (!s.seats[i]) return i; return -1 }
    let i = -1
    if (u.r.siege) return -1
    if (u.r.hero && n > m + f) i = from(m + f, n)
    if (i < 0 && u.r.ranged) i = from(m, m + f)
    if (i < 0) i = from(0, m)
    if (i < 0) i = from(m, m + f)
    if (i >= 0) s.seats[i] = u.id
    return i
  }
  aboard(s: Ship): Unit[] { const out: Unit[] = []; for (const u of this.w.units) if (u.rider?.ship === s.id && !u.dead) out.push(u); return out }
  soldiers(s: Ship) { let n = 0; const m = s.plan.main.length + s.plan.fore.length; for (let i = 0; i < m; i++) if (s.seats[i]) n++; return n }

  board(us: Unit[], s: Ship) {
    if (s.sailing || s.dead) { this.say(s.team, 'The ship is under way: nobody boards it', true); return }
    if (!s.landed) { this.say(s.team, 'The ship lies off the shore: bring it to a quay or a shore to board it', true); return }
    let out = 0
    this.w.command.clear(us)
    const list = us.filter((u) => !u.rider && !u.r.mount).sort((a, b) => (sq(a.x - s.planks[0].x) + sq(a.y - s.planks[0].y)) - (sq(b.x - s.planks[0].x) + sq(b.y - s.planks[0].y)))
    for (const u of list) {
      const i = this.seat(s, u)
      if (i < 0) { out++; continue }
      const at = this.place(s, i)
      let k = 0
      if (s.planks.length > 1 && Math.abs(at[0] - s.plan.gates[s.planks[1].gate][0]) < Math.abs(at[0] - s.plan.gates[s.planks[0].gate][0])) k = 1
      this.w.give(u, { t: 'board', id: s.id, plank: k, raid: false })
    }
    if (out) this.say(s.team, `The ship is full: ${out} stay${out === 1 ? 's' : ''} ashore`, true)
  }
  storm(us: Unit[], s: Ship) {
    const team = us[0]?.team ?? 0
    if (s.dead || s.sailing || !s.landed) { this.say(team, 'The boat is not landed: it cannot be boarded', true); return }
    const own = this.w.units.filter((u) => !u.dead && u.team === team && (u.rider?.ship === s.id || (u.order.t === 'board' && u.order.id === s.id && u.order.raid))).length
    let room = s.plan.cap - own
    const out: Unit[] = []
    this.w.command.clear(us)
    for (const u of us) { if (u.rider || u.r.mount) continue; if (u.r.siege || room-- <= 0) { out.push(u); continue } this.w.give(u, { t: 'board', id: s.id, plank: s.planks.length > 1 && hyp(u.x - s.planks[1].x, u.y - s.planks[1].y) < hyp(u.x - s.planks[0].x, u.y - s.planks[0].y) ? 1 : 0, raid: true }) }
    // (those she has no room for fight her from the shore)
    if (out.length) this.w.attack(out, s.id, false)
  }
  /** where one with a boarding errand should go; null: the errand is over */
  errand(u: Unit, id: number, plank: number, raid: boolean): Plank | null {
    const s = this.w.ship(id)
    if (!s || !s.landed || s.sailing) return null
    if (raid ? s.team === u.team : s.team !== u.team || this.seatOf(s, u) < 0) return null
    const p = s.planks[plank] ?? s.planks[0]
    if (hyp(p.x - u.x, p.y - u.y) < (hyp(u.vx, u.vy) < 0.5 ? PLANK.near : 1.4) && this.w.time - p.last >= (raid ? 0.15 : PLANK.every) && Math.abs(u.z - p.z) < 1.5) {
      p.last = this.w.time
      this.step(u, s, plank < s.planks.length ? plank : 0, raid ? 'raid' : 'up')
    }
    return p
  }
  /** from the shore onto the gangplank */
  private step(u: Unit, s: Ship, plank: number, st: Rider['st']) {
    if (u.on) this.w.mounts.leave(u)          // (no mount goes up a plank)
    const p = s.planks[plank], [lx, ly] = this.local(s, u.x, u.y), [fx, fy] = this.local(s, p.x, p.y), [gx, gy, gz] = s.plan.gates[p.gate]
    u.rider = { ship: s.id, st, x: lx, y: ly, z: u.z, yaw: wrap(s.yaw - u.yaw), path: [[fx, fy, p.z], [gx, p.side * gy, gz], [gx + (st === 'raid' ? (this.w.random() - 0.5) * 1.6 : 0), p.side * (gy - (st === 'raid' ? 0.95 + this.w.random() * 0.8 : 0.5)), gz]], wait: 0, goal: null, plank, idle: 0, push: 0, deck: false }
    if (u.ctrl) return
    const ctrl = u.ctrl; this.w.give(u, { t: 'idle' }); u.ctrl = ctrl
  }

  unload(s: Ship, x?: number, y?: number) {
    const w = this.w
    if (s.dead) return
    if (!s.landed || s.sailing) { this.say(s.team, 'The ship lies off the shore: bring it to a quay or a shore to land', true); return }
    const us = this.aboard(s).filter((u) => u.team === s.team && u.rider!.st === 'seat' && !u.ctrl)
    if (!us.length) return
    const p = s.planks[0], [gx, gy] = this.world(s, s.plan.gates[p.gate][0], p.side * s.plan.gates[p.gate][1]), L = hyp(p.x - gx, p.y - gy) || 1
    let ix = (p.x - gx) / L, iy = (p.y - gy) / L, tx = x, ty = y
    if (s.slip >= 0) { const sl = this.sea.slips[s.slip]; ix = -sl.ox; iy = -sl.oy; if (tx === undefined) { const q = { x: sl.hx + sl.lx * (sl.hw + 1.625) - sl.ox * 1.5, y: sl.hy + sl.ly * (sl.hw + 1.625) - sl.oy * 1.5 }; tx = q.x + ix * 5; ty = q.y + iy * 5 } }
    if (tx === undefined || ty === undefined) { tx = p.x + ix * 6.5; ty = p.y + iy * 6.5 }
    const spots = w.spots(us, tx, ty, x === undefined ? atan2(iy, ix) : undefined)
    // (those who go furthest go first)
    spots.sort((a, b) => hyp(b.x - p.x, b.y - p.y) - hyp(a.x - p.x, a.y - p.y))
    const files = [0, 0]
    for (const q of spots) {
      const r = q.u.rider!
      let k = 0
      if (s.planks.length > 1) k = Math.abs(files[0] - files[1]) > 2 ? (files[0] <= files[1] ? 0 : 1) : Math.abs(r.x - s.plan.gates[s.planks[1].gate][0]) < Math.abs(r.x - s.plan.gates[s.planks[0].gate][0]) ? 1 : 0
      r.st = 'off'; r.plank = k; r.wait = files[k]++ * PLANK.every; r.goal = { x: q.x, y: q.y }; r.path = []
    }
  }

  // ---------------------------------------------------------------- a step of one who is aboard
  ride(u: Unit) {
    const w = this.w, r = u.rider!, s = w.ships.find((q) => q.id === r.ship)
    if (!s) { u.rider = null; return }
    const x0 = u.x, y0 = u.y
    u.cool = Math.max(0, u.cool - DT); u.working = false; u.target = 0
    if (u.r.hero && w.time - u.hurtAt > 8) u.hp = Math.min(u.r.hp, u.hp + u.r.hp * 0.04 * DT)
    let mx = 0, my = 0
    if (!u.dead && !s.dead) {
      const lx = r.x, ly = r.y
      this.rideStep(u, r, s)
      if (!u.rider) return
      mx = (r.x - lx) / DT; my = (r.y - ly) / DT
    }
    const [x, y] = this.world(s, r.x, r.y)
    u.x = x; u.y = y; u.z = r.z + s.z
    if (u.swing < 0 && !u.dead) u.yaw = wrap(s.yaw - r.yaw); else r.yaw = wrap(s.yaw - u.yaw)
    // (what the legs see: his own steps, not the ship's way)
    const c = cos(s.yaw), n = sin(s.yaw)
    u.vx = c * mx + n * my; u.vy = n * mx - c * my; u.homeX = u.x; u.homeY = u.y
    void x0; void y0
  }
  private walkTo(r: Rider, s: Ship, x: number, y: number, z: number, v: number, near = 0.05): boolean {
    const dx = x - r.x, dy = y - r.y, d = hyp(dx, dy)
    void s
    if (d <= near) { r.z += (z - r.z) * 0.5; return true }
    const k = Math.min(1, (v * DT) / d)
    r.x += dx * k; r.y += dy * k; r.z += (z - r.z) * k
    r.yaw = wrap(r.yaw + clamp(wrap(atan2(dy, dx) - r.yaw), -11 * DT, 11 * DT))
    return d * (1 - k) <= near
  }
  private walkDeck(r: Rider, s: Ship, x: number, y: number, v: number, near = 0.05): boolean {
    const p = s.plan, [tx, ty] = deckWay(p, r.x, r.y, x, y), last = tx === x && ty === y, dx = tx - r.x, dy = ty - r.y, d = hyp(dx, dy)
    if (d <= (last ? near : 0.12)) { if (last) return true }
    const k = d > 1e-6 ? Math.min(1, (v * DT) / d) : 1
    let nx = r.x + dx * k, ny = r.y + dy * k
    // (round a mast)
    for (const [mx, h] of p.walk.masts) if (deckLevel(p, mx) === deckLevel(p, nx) && Math.abs(nx - mx) < h && Math.abs(ny) < h) { ny = r.y + (r.y >= 0 ? 1 : -1) * v * DT; if (Math.abs(ny) > h) ny = r.y >= 0 ? h : -h; nx = r.x }
    r.x = nx; r.y = ny; r.z = deckZ(p, nx, ny)
    if (d > 0.02) r.yaw = wrap(r.yaw + clamp(wrap(atan2(dy, dx) - r.yaw), -11 * DT, 11 * DT))
    return last && d * (1 - k) <= near
  }
  private foes(u: Unit, s: Ship): Unit[] { return this.w.units.filter((o) => !o.dead && o.team !== u.team && o.rider?.ship === s.id && (o.rider.deck || o.rider.st === 'seat')) }

  private rideStep(u: Unit, r: Rider, s: Ship) {
    const w = this.w
    if (r.path.length) {
      const q = r.path[0], v = u.ctrl?.run || r.st === 'raid' || r.st === 'hand' ? 4.8 : PLANK.walk
      if (this.walkTo(r, s, q[0], q[1], q[2], v)) { r.path.shift(); if (!r.path.length) this.pathDone(u, r, s) }
      return
    }
    if (u.ctrl) { if (r.st === 'seat' || r.st === 'up') { r.st = 'walk' } return this.walkHero(u, r, s) }
    r.deck = r.st !== 'up' || r.deck
    const mine = s.team === u.team, foes = s.raided > 0 || !mine ? this.foes(u, s) : []
    if (foes.length && r.st !== 'off' && r.st !== 'down') { this.fight(u, r, s, foes); return }
    if (u.swing >= 0) { u.swing += DT; if (u.swing > 0.8) u.swing = -1 }
    switch (r.st) {
      case 'walk': case 'up': case 'seat': {
        if (!mine) { r.st = 'raid'; break }
        let i = this.seatOf(s, u); if (i < 0) i = this.seat(s, u)
        if (i < 0) { r.st = 'down'; break }
        const p = this.place(s, i)
        if (this.walkDeck(r, s, p[0], p[1], PLANK.walk)) { r.st = 'seat'; r.z = p[2]; r.yaw = wrap(r.yaw + clamp(wrap(-r.yaw), -5 * DT, 5 * DT)) }
        break
      }
      case 'raid': r.idle += DT; if (!mine && r.idle > 0.2) this.capture(s, u.team); break
      case 'hand': r.idle += DT; if (r.idle > 3) r.st = 'down'; break
      case 'off': case 'down': {
        if (!s.landed) { r.st = 'up'; break }
        if ((r.wait -= DT) > 0) break
        const p = s.planks[r.plank] ?? s.planks[0], g = s.plan.gates[p.gate], L = this.world(s, g[0], p.side * g[1])
        if (!this.walkDeck(r, s, g[0], p.side * (g[1] - 0.5), PLANK.walk, 0.3)) break
        if (w.time - s.lastDown < 0.2) break
        // (nobody still at the foot: those before him have walked on)
        const ln = hyp(p.x - L[0], p.y - L[1]) || 1, ix = (p.x - L[0]) / ln, iy = (p.y - L[1]) / ln
        let at: Pt | null = null
        for (const o of [0, -0.85, 0.85]) { const x = p.x + ix * 1.2 - iy * o, y = p.y + iy * 1.2 + ix * o, k = w.nav.cell(x, y); if (!w.nav.free(k) || w.nav.region[k] !== w.region) continue; if (!w.around(x, y, 0.8).length) { at = { x, y }; break } }
        if (!at && !w.around(p.x, p.y, 0.7).length) at = { x: p.x, y: p.y }
        if (!at) { r.idle += DT; if (r.idle > 3) at = { x: p.x, y: p.y }; else break }
        r.idle = 0; s.lastDown = w.time
        const [fx, fy] = this.local(s, p.x, p.y), [ax, ay] = this.local(s, at.x, at.y)
        r.deck = false; r.path = [[g[0], p.side * g[1], g[2]], [fx, fy, p.z], [ax, ay, w.map.stand(at.x, at.y)]]
      }
    }
  }
  private pathDone(u: Unit, r: Rider, s: Ship) {
    const w = this.w
    if (r.st === 'off' || r.st === 'down' || (r.st === 'walk' && !r.deck)) {
      const [x, y] = this.world(s, r.x, r.y), g = r.goal
      this.unseat(s, u); u.rider = null; u.x = x; u.y = y; u.z = w.map.stand(x, y); u.vx = u.vy = 0; u.homeX = x; u.homeY = y; u.safeAt = w.time
      if (!w.nav.free(w.nav.cell(x, y))) { const k = w.nav.near(x, y, w.region); u.x = w.nav.cx(k); u.y = w.nav.cy(k) }
      if (g && !u.ctrl) w.give(u, { t: 'move', x: g.x, y: g.y, f: w.fieldTo(g.x, g.y) })
      return
    }
    r.deck = true; r.idle = 0
    if (r.st === 'raid') { s.raided = 4; w.emit({ e: 'boarded', team: s.team, x: s.x, y: s.y, z: 2 }) }
  }
  private fight(u: Unit, r: Rider, s: Ship, foes: Unit[]) {
    const w = this.w, p = s.plan
    let e: Unit | null = null, bd = 1e9
    for (const f of foes) { const q = f.rider!, d = hyp(q.x - r.x, q.y - r.y) + (deckLevel(p, q.x) !== deckLevel(p, r.x) ? 4 : 0); if (d < bd) { bd = d; e = f } }
    if (!e) return
    r.idle = 0; if (s.team !== u.team) s.raided = 4
    const q = e.rider!, d = hyp(q.x - r.x, q.y - r.y), aim = atan2(e.y - u.y, e.x - u.x), level = Math.abs(q.z - r.z) < 1
    u.target = e.id
    if (u.r.ranged) { u.aimYaw = aim; if (u.swing >= 0) w.blow(u, e); else { u.yaw = turn(u.yaw, aim, 9 * DT); r.yaw = wrap(s.yaw - u.yaw); if (u.cool <= 0) { u.swing = 0; u.struck = false } } return }
    if (u.swing >= 0) { u.aimYaw = aim; w.blow(u, e); return }
    if (level && d <= 1.7) {
      u.yaw = turn(u.yaw, aim, 9 * DT); r.yaw = wrap(s.yaw - u.yaw)
      if (u.cool <= 0 && Math.abs(wrap(aim - u.yaw)) < 30 * D) { u.swing = 0; u.struck = false; u.aimYaw = aim }
      if (d <= 1.25) return
    }
    if (r.st === 'seat') r.st = 'up'
    this.walkDeck(r, s, q.x, q.y, 3.3, 1.25)
    // elbow room
    for (const o of w.units) { if (o === u || o.dead || o.rider?.ship !== s.id) continue; const a = r.x - o.rider!.x, b = r.y - o.rider!.y, l = hyp(a, b); if (l < 0.75 && l > 0.01) { const [x, y] = deckClamp(p, r.x, r.y, r.x + (a / l) * (0.75 - l) * 0.3, r.y + (b / l) * (0.75 - l) * 0.3); r.x = x; r.y = y } }
    r.z = deckZ(p, r.x, r.y)
  }
  private capture(s: Ship, team: number) {
    const w = this.w
    if (this.aboard(s).some((u) => u.team === s.team)) return
    const old = s.team
    s.team = team; s.path = []; s.queue = []; s.patrol = null; s.mark = 0; s.ripple = null; s.sailing = false; s.seats.fill(0); s.raided = 0; s.mend = 0; s.status = ''
    for (const u of this.aboard(s)) { const r = u.rider!; r.st = this.seat(s, u) < 0 ? 'down' : 'up'; r.wait = 0 }
    for (const u of w.units) if (u.order.t === 'board' && u.order.id === s.id) w.give(u, { t: 'idle' })
    this.say(team, 'The boat was captured'); this.say(old, 'Our boat was captured', true)
    w.emit({ e: 'captured', team, x: s.x, y: s.y, z: 2 })
  }
  /** a player's hero walks the deck by his own keys */
  private walkHero(u: Unit, r: Rider, s: Ship) {
    const w = this.w, c = u.ctrl!, p = s.plan, m = hyp(c.x, c.y)
    if (u.jump > 0 || u.vz > 0) { u.jump += u.vz * DT; u.vz -= 15.68 * DT; if (u.jump <= 0) { u.jump = 0; u.vz = 0 } }
    if (s.team !== u.team) s.raided = 4
    w.hands.blow(u)
    r.deck = true
    const aim = w.hands.facing(u)
    if (aim !== null) { r.yaw = wrap(r.yaw + clamp(wrap(s.yaw - aim - r.yaw), -15.7 * DT, 15.7 * DT)); u.yaw = wrap(s.yaw - r.yaw) }
    if (s.team === u.team && this.seatOf(s, u) < 0 && this.seat(s, u) < 0 && !r.idle) { r.idle = 1; this.say(u.team, 'No room aboard', true) }
    if (m < 0.1) { r.push = 0; if (s.team !== u.team && !this.foes(u, s).length) this.capture(s, u.team); return }
    const fx = cos(s.yaw), fy = sin(s.yaw), a = c.x * fx + c.y * fy, b = c.x * fy - c.y * fx, v = u.bow ? u.r.walk * 0.2 : c.run ? u.r.run : u.r.walk
    const [nx, ny] = deckClamp(p, r.x, r.y, r.x + a * v * DT, r.y + b * v * DT)
    const moved = hyp(nx - r.x, ny - r.y)
    if (aim === null) r.yaw = wrap(r.yaw + clamp(wrap(atan2(b, a) - r.yaw), -11 * DT, 11 * DT))
    r.x = nx; r.y = ny; r.z += (deckZ(p, nx, ny) - r.z) * 0.6
    if (s.landed) for (const [i, k] of s.planks.entries()) { const g = p.gates[k.gate]; if (b * k.side > 0.4 && Math.abs(r.x - g[0]) < 0.9 && r.y * k.side > p.walk.hy - 0.35 && deckLevel(p, r.x) === 0) { const [fx2, fy2] = this.local(s, k.x, k.y); r.plank = i; r.deck = false; r.st = 'walk'; r.goal = null; r.path = [[g[0], k.side * g[1], g[2]], [fx2, fy2, k.z]]; return } }
    // pushing at the rail: over the side, where there is something to step on
    if (moved < v * DT * 0.35) r.push += DT; else r.push = 0
    if (r.push < 0.25) return
    r.push = 0
    const ux = (c.x / m), uy = (c.y / m), [wx, wy] = this.world(s, r.x, r.y)
    for (const d of [0.7, 1.2, 1.7, 2.3, 3]) {
      const X = wx + ux * d, Y = wy + uy * d
      for (const o of this.near(s, 40)) {
        const [lx, ly] = this.local(o, X, Y), h = deckZ(o.plan, lx, ly)
        if (o.sailing || lx < o.plan.walk.x0 - 4 || lx > o.plan.walk.x1 || Math.abs(ly) > o.plan.walk.hy || Math.abs(h - r.z) > 1.7) continue
        this.unseat(s, u); u.rider = { ship: o.id, st: 'walk', x: r.x, y: r.y, z: r.z, yaw: r.yaw, path: [], wait: 0, goal: null, plank: 0, idle: 0, push: 0, deck: true }
        const q = u.rider, [sx, sy] = this.local(o, wx, wy); q.x = sx; q.y = sy; q.path = [[lx, ly, h]]; q.yaw = wrap(o.yaw - u.yaw)
        return
      }
      const k = w.nav.cell(X, Y), z = w.map.stand(X, Y)
      if (w.nav.free(k) && w.nav.region[k] === w.region && z > r.z - 2.5 && z < r.z + 0.7) { const [lx, ly] = this.local(s, X, Y); r.deck = false; r.st = 'walk'; r.goal = null; r.path = [[lx, ly, z]]; return }
    }
  }
  /** a hero on foot in the player's hand comes to a gangplank or a deck's edge */
  tryHero(u: Unit) {
    const c = u.ctrl!, m = hyp(c.x, c.y), w = this.w
    if (m < 0.3) { u.pushed = 0; return }
    for (const s of w.ships) {
      if (s.dead || s.sailing || sq(s.x - u.x) + sq(s.y - u.y) > 900) continue
      for (const [i, p] of s.planks.entries()) {
        const g = s.plan.gates[p.gate], [gx, gy] = this.world(s, g[0], p.side * g[1]), dx = gx - u.x, dy = gy - u.y, l = hyp(dx, dy) || 1
        if (hyp(p.x - u.x, p.y - u.y) < 1.1 && Math.abs(u.z - p.z) < 1.2 && (c.x * dx + c.y * dy) / l > 0.4) { this.step(u, s, i, 'walk'); u.rider!.deck = true; return }
      }
      // from a quay straight over the rail
      const [lx, ly] = this.local(s, u.x + (c.x / m) * 1.6, u.y + (c.y / m) * 1.6), W = s.plan.walk
      if (this.dist(s, u.x, u.y) < 3 && hyp(u.vx, u.vy) < u.r.walk * 0.5) {
        u.pushed += DT
        const [dx2, dy2] = deckClamp(s.plan, lx, ly, clamp(lx, W.x0, W.x1), clamp(ly, -W.hy, W.hy)), h = deckZ(s.plan, dx2, dy2)
        if (u.pushed > 0.25 && h - u.z < 1.7 && h - u.z > -2.5 && deckLevel(s.plan, dx2) === 0) { this.step(u, s, 0, 'walk'); u.rider!.deck = true; u.rider!.path = [[dx2, dy2, h]]; u.pushed = 0; return }
        return
      }
    }
    u.pushed = 0
  }

  // ---------------------------------------------------------------- harm
  hurt(s: Ship, dmg: number, by: number) {
    const w = this.w
    if (s.dead || by === s.team || by < 0) return
    s.hp -= dmg; s.hurtAt = w.time
    w.alert(s.team, s.x, s.y, `Your ${s.name} is under attack!`)
    if (s.hp > 0) return
    this.sink(s, by)
  }
  private sink(s: Ship, by: number) {
    const w = this.w
    for (const u of w.units) if (u.rider?.ship === s.id && !u.dead) { if (u.team !== s.team && s.planks.length) this.ashore(u, s); else { u.jump = 0; w.hurt(u, 1e6, by < 0 ? 1 - u.team : by === u.team ? 1 - u.team : by, 0) } }
    s.hp = 0; s.dead = w.time || 0.01; s.path = []; s.sailing = false; s.landed = false; s.planks = []; s.mend = 0; s.dock = s.out = null; s.speed = s.vx = s.vy = 0; s.ripple = null
    w.emit({ e: 'sunk', team: s.team, x: s.x, y: s.y, z: 0, id: s.id }); if (by >= 0) this.say(s.team, `Your ${s.name} was sunk`, true)
  }
  /** let go: she goes down, and all aboard with her */
  scuttle(s: Ship) { if (s.dead) return; if (this.aboard(s).some((u) => u.kind === 'king')) { this.say(s.team, 'King David is aboard', true); return } s.scuttled = true; this.sink(s, -1) }

  // ---------------------------------------------------------------- the galleon's guns
  private bears(s: Ship, x: number, y: number, r: number): number {
    const [a, b] = this.local(s, x, y), g = s.plan.guns, c = clamp(a, g[0][0], g[5][0]), off = Math.abs(b) - 3.6, al = Math.abs(a - c)
    return off > 0.6 && hyp(a - c, off) <= r && al <= off * 1.19175 + 0.8 ? (b > 0 ? 1 : -1) : 0
  }
  private markAt(t: Mark): [number, number] { return 'level' in t ? [t.cx, t.cy] : [t.x, t.y] }
  private seen(s: Ship, t: Mark) { return 'level' in t ? t.known[s.team] : 'plan' in t ? this.w.spots1(s.team, t.x, t.y) : this.w.sees(s.team, t) }
  private guns(s: Ship) {
    const w = this.w
    s.reload[0] -= DT; s.reload[1] -= DT
    if (s.ripple) {
      const q = s.ripple
      if ((q.t -= DT) <= 0) {
        const t = w.mark(q.mark)
        if (t) this.fire(s, q.side, q.gun, t)
        q.gun--; q.t = 0.16
        if (q.gun < 0) s.ripple = null
      }
    }
    if ((s.lookT -= DT) > 0 || s.dock || s.out) return
    s.lookT = 0.4
    const R = 36
    for (const side of [1, -1]) {
      if (s.reload[side > 0 ? 0 : 1] > 0 || s.ripple) continue
      let best: Mark | null = null, bs = 1e9
      const own = w.mark(s.mark)
      if (own) { const [x, y] = this.markAt(own); if (this.bears(s, x, y, R) === side) best = own; else if (s.sailing) { const [, b] = this.local(s, x, y); if (b * side > 0 && hyp(x - s.x, y - s.y) < R * 1.15) continue } }
      if (!best) {
        for (const o of w.ships) if (o.team !== s.team && !o.dead && this.seen(s, o) && this.bears(s, o.x, o.y, R + 3) === side) { const d = hyp(o.x - s.x, o.y - s.y); if (d < bs) { bs = d; best = o } }
        if (!best) {
          for (const u of w.around(s.x, s.y, R + 9, 1 - s.team)) { if (!w.sees(s.team, u) || this.bears(s, u.x, u.y, R) !== side) continue; const d = hyp(u.x - s.x, u.y - s.y); if (d < bs) { bs = d; best = u } }
          for (const b of w.buildings) { if (b.team === s.team || !b.known[s.team] || this.bears(s, b.cx, b.cy, R) !== side) continue; const d = hyp(b.cx - s.x, b.cy - s.y) * 0.8; if (d < bs) { bs = d; best = b } }
        }
      }
      if (best) { s.reload[side > 0 ? 0 : 1] = 6 + 6 * 0.16; s.ripple = { side, gun: 5, t: 0, mark: best.id }; break }
    }
  }
  private fire(s: Ship, side: number, gun: number, t: Mark) {
    const w = this.w, g = s.plan.guns[gun], [x, y] = this.world(s, g[0], side * g[1]), z = s.plan.gunZ
    let [X, Y] = this.markAt(t)
    const v = 'level' in t ? [0, 0] : [t.vx, t.vy], troop = 'r' in t
    if ('plan' in t) { const along = (gun - 2.5) * 2; X += cos(t.yaw) * along; Y += sin(t.yaw) * along }
    let d = hyp(X - x, Y - y), T = Math.max(0.25, d / 34)
    const lx = v[0] * T, ly = v[1] * T, l = hyp(lx, ly), k = l > 15 ? 15 / l : 1
    X += lx * k; Y += ly * k
    const a = w.random() * 6.283, q = Math.sqrt(w.random()) * (troop ? 1.3 : 1.5)
    X += cos(a) * q; Y += sin(a) * q
    d = hyp(X - x, Y - y); T = Math.max(0.25, d / 34)
    const Z = 'plan' in t ? 1 : 'level' in t ? t.z + 1.5 : t.z + 0.6
    w.ball(s.team, x, y, z, X, Y, Z, T, 0.4 + 0.05 * d, s.id)
    w.emit({ e: 'cannon', x, y, z, id: s.id, yaw: atan2(Y - y, X - x) })
  }
  /** what a ball does where it comes down */
  land1(team: number, x: number, y: number, z: number, from: number) {
    const w = this.w
    for (const o of w.ships) if (o.team !== team && !o.dead && this.dist(o, x, y) < 1.7) { this.hurt(o, 110, team); w.emit({ e: 'ball', x, y, z: 1, kind: 'wood' }); return }
    for (const b of [...w.buildings]) if (b.team !== team && w.gapTo(b, x, y) < 1.8) { w.hurtBuilding(b, 100, team, 0); w.emit({ e: 'ball', x, y, z, kind: 'wood' }); return }
    const g = w.map.stand(x, y), wet = w.map.water(x, y) > g + 0.3
    for (const u of w.around(x, y, 2.3, 1 - team)) if (Math.abs(u.z - z) < 3.5) { const d = hyp(u.x - x, u.y - y); w.hurt(u, 70 * (d < 0.9 ? 1 : 1 - ((d - 0.9) / 1.4) * 0.7), team, 0) }
    w.emit({ e: 'ball', x, y, z: wet ? w.map.water(x, y) : g, kind: wet ? 'water' : 'earth' })
    void from
  }
  private pursue(s: Ship) {
    const w = this.w, t = w.mark(s.mark)
    if (!t || t.team === s.team) { s.mark = 0; s.hold = false; s.status = ''; if (s.sailing && !s.dock && !s.out) this.finish(s); return }
    const [x, y] = this.markAt(t), d = hyp(x - s.x, y - s.y), R = 36, side = this.bears(s, x, y, R)
    const name = 'level' in t ? t.name : 'plan' in t ? t.name : t.r.name
    s.planT += DT
    if ((d < R * 0.8 && this.sea.isOpen(s.x, s.y)) || (side && d < R * 0.9)) {
      if (s.sailing && !s.dock && !s.out) { s.sailing = false; s.path = []; s.speed *= 0.9 }
      s.plans = 0
      if (side) { s.status = `Target: ${name}, ${Math.round(d)} m: firing.`; return }
      s.status = `Target: ${name}, ${Math.round(d)} m: bringing its guns round.`
      // the nearer broadside comes round
      if (s.landed) this.castOff(s)
      const to = atan2(y - s.y, x - s.x), a = wrap(to - Math.PI / 2 - s.yaw), b = wrap(to + Math.PI / 2 - s.yaw), off = Math.abs(a) < Math.abs(b) ? a : b, da = clamp(off, -s.plan.pivot * DT, s.plan.pivot * DT), now = this.aground(s.plan, s.x, s.y, s.yaw)
      if (this.aground(s.plan, s.x, s.y, s.yaw + da) <= now && this.clear(s, s.x, s.y, s.yaw + da)) s.yaw = wrap(s.yaw + da)
      return
    }
    s.status = `Target: ${name}, ${Math.round(d)} m: closing in.`
    const moved = !('level' in t) && hyp(s.legX - x, s.legY - y) > 12
    if (s.sailing ? !(moved && s.planT > 3) : s.planT < 1.5) return
    if (s.plans >= 5) { this.say(s.team, `The galleon cannot reach the ${name}: no open water within its guns' reach`, true); s.mark = 0; s.hold = false; s.status = ''; return }
    s.planT = 0; s.plans++
    // a stand off the mark: open water, room to lie, the nearest way
    const S = this.sea, own = S.sea[Math.max(0, S.openNear(s.x, s.y, 8))]
    for (const [within, room] of [[0.8, 15], [0.95, 15], [0.9, 11]]) {
      let best: Pt | null = null, bd = 1e9
      for (let r = 9; r <= R * within; r += 3) { const n = clamp(Math.round(r * 1.2), 8, 48); for (let i = 0; i < n; i++) { const X = x + cos((i / n) * 6.283) * r, Y = y + sin((i / n) * 6.283) * r; if (S.seaAt(X, Y) !== own || S.roomAt(X, Y) < room) continue; const q = hyp(X - s.x, Y - s.y) + (R * within - r) * 0.3; if (q < bd) { bd = q; best = { x: X, y: Y } } } }
      if (!best) continue
      s.hold = true
      const m = s.mark
      if (this.leg(s, best.x, best.y, true)) { s.mark = m; s.legX = x; s.legY = y; s.legDock = false }
      return
    }
    if (s.plans >= 3) s.plans = 5
  }

  // ---------------------------------------------------------------- the harbours
  harbour(team: number) { return this.harbours.find((h) => h.team === team) ?? null }
  count(team: number) { return this.w.ships.filter((s) => s.team === team && !s.dead).length + (this.harbour(team)?.queue.length ?? 0) }
  canBuy(team: number, k: ShipKind): string | null {
    const h = this.harbour(team), p = SHIPS[k], R = this.w.realms[team]
    return !h || !p ? 'No harbour' : this.count(team) >= FLEET.max ? '7 ships: the most' : h.queue.length >= FLEET.queue ? 'Harbour busy' : R.gold < p.gold ? 'Not enough gold' : R.food < p.food ? 'Not enough food' : null
  }
  buy(team: number, k: ShipKind): string | null {
    const why = this.canBuy(team, k), h = this.harbour(team), p = SHIPS[k]
    if (why || !h) return why
    this.w.pay(team, p.gold, p.food); h.queue.push(k)
    this.say(team, `${p.name} ordered: ready in ${p.time} s`)
    return null
  }
  unbuy(team: number, i: number) {
    const h = this.harbour(team), k = h?.queue[i]
    if (!h || !k) return
    const f = i === 0 && h.built > 0 ? FLEET.cancel : 1, R = this.w.realms[team], p = SHIPS[k], g = Math.round(p.gold * f), o = Math.round(p.food * f)
    R.gold = Math.max(R.gold, Math.min(R.goldCap, R.gold + g)); R.food = Math.max(R.food, Math.min(R.foodCap, R.food + o))
    h.queue.splice(i, 1); if (!i) h.built = 0
    this.say(team, `${p.name} cancelled: ${g} gold and ${o} wheat back`)
  }
  mendCost(s: Ship) { return Math.max(FLEET.repairLeast, Math.round((s.plan.hp - s.hp) * FLEET.repairGold)) }
  canMend(s: Ship): string | null {
    const h = this.harbour(s.team)
    if (s.hp >= s.plan.hp - 0.5) return 'Hull whole'
    if (s.mend > 0) return 'Being repaired'
    if (!h || (hyp(h.x - s.x, h.y - s.y) > 30 && !(s.slip >= 0 && this.sea.slips[s.slip].team === s.team))) return 'Bring it to the harbour'
    return this.w.realms[s.team].gold < this.mendCost(s) ? 'Not enough gold' : null
  }
  mend(s: Ship) {
    if (s.dead || this.canMend(s)) return
    this.w.pay(s.team, this.mendCost(s), 0); s.mend = s.plan.hp - s.hp
    if (this.w.time - s.hurtAt < FLEET.calm) this.say(s.team, 'Repair paid: it starts once the ship is out of the fight')
  }
  /** the DEV tools: what is on the slip is done */
  hurry(team: number) { const h = this.harbour(team); if (h?.queue.length && h.built < 1) { h.built = 1; h.retry = 0 } }
  private stepHarbour(h: Harbour) {
    const k = h.queue[0]
    if (!k) return
    const p = SHIPS[k]
    h.built += DT / p.time
    if (h.built < 1) return
    h.built = 1
    if ((h.retry -= DT) > 0) return
    const x = h.x + h.ox * 66, y = h.y + h.oy * 66, sl = this.freeSlip(h.team, h.x, h.y, 60, p)
    let at: { x: number; y: number; yaw: number } | null = null
    if (sl) at = { ...this.sea.berth(sl, p.stemX, p.hb), yaw: atan2(-sl.oy, -sl.ox) }
    else for (let r = 0; r < 8 && !at; r++) for (let i = 0; i < Math.max(1, r * 6) && !at; i++) {
      const X = x + cos((i / (r * 6 || 1)) * 6.283) * r * 5, Y = y + sin((i / (r * 6 || 1)) * 6.283) * r * 5, yaw = atan2(h.oy, h.ox)
      if (this.sea.isOpen(X, Y) && this.sea.roomAt(X, Y) > 8 && !this.sea.inSlipZone(X, Y) && !this.aground(p, X, Y, yaw) && !this.w.ships.some((o) => !o.dead && this.gap(p, X, Y, yaw, o) < 3)) at = { x: X, y: Y, yaw }
    }
    if (!at) { if (h.retry <= 0) { h.retry = FLEET.retry; this.say(h.team, 'Harbour full. Move a boat out to sea to launch the next ship.', true) } return }
    h.queue.shift(); h.built = 0; h.retry = 0
    const s = this.add(k, h.team, at.x, at.y, at.yaw)
    this.w.emit({ e: 'launched', team: h.team, x: s.x, y: s.y, z: 0, id: s.id }); this.say(h.team, `A new ${p.name} is launched at the harbour`)
  }

  // ---------------------------------------------------------------- the step
  tick() {
    const w = this.w
    for (const h of this.harbours) if (w.realms[h.team].castle) this.stepHarbour(h)
    for (const s of w.ships) { s.px = s.x; s.py = s.y; s.pyaw = s.yaw }
    for (let i = w.ships.length - 1; i >= 0; i--) {
      const s = w.ships[i]
      if (s.dead) { const t = clamp((w.time - s.dead) / FLEET.sink, 0, 1); s.z = -FLEET.sinkDepth * t * t; if (t >= 1) { w.ships.splice(i, 1); w.forget(s.id); for (const u of w.units) if (u.rider?.ship === s.id) u.dead = -1e3 } continue }
      s.raided = Math.max(0, s.raided - DT)
      // (a place is kept only for one who is aboard or on his way)
      if ((w.tick + s.id) % 10 === 0) for (let k = 0; k < s.seats.length; k++) { const u = s.seats[k] && w.unit(s.seats[k]); if (s.seats[k] && !(u && u.team === s.team && (u.rider?.ship === s.id || (u.order.t === 'board' && u.order.id === s.id)))) s.seats[k] = 0 }
      if (s.dock) this.tickDock(s)
      else if (s.sailing) this.tickSail(s)
      else { s.vx = s.vy = 0; s.speed = 0; if ((w.tick + s.id) % 4 === 0) this.apart(s); if (!s.landed && !s.mark && (w.tick + s.id) % 40 === 0) this.land(s) }
      if (s.kind === 'galleon') { if (s.mark) this.pursue(s); this.guns(s) }
      if (s.mend > 0) {
        if (this.harbour(s.team) && w.time - s.hurtAt >= FLEET.calm) { const a = Math.min(s.mend, FLEET.repair * DT, s.plan.hp - s.hp); s.hp += a; s.mend -= Math.max(a, 1e-3); if (s.hp >= s.plan.hp - 0.01) { s.hp = s.plan.hp; s.mend = 0 } }
      }
    }
  }
}
