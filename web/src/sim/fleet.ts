// The ships: sailing, docking, who goes aboard and ashore, fights on deck, the galleon's guns, the harbours
// (after AVLTroopShip, UVLFleet and AVLGalleon). A ship's frame: x to the bow, y to starboard, z over the water.
import { rate } from './motion.ts'
import { atan2, cos, hyp, sin, sq } from '../core/det.ts'
import { FLEET, PLANK, SHIPS, deckClamp, deckLevel, deckWay, deckZ, holdClear, holdDoor, holdZ, type Place, type ShipKind, type ShipRule } from '../core/ships.ts'
import { landing } from './ashore.ts'
import { WADE } from './wade.ts'
import { deckMark } from './deckfire.ts'
import { groupGoals, hullGap, inHull } from './hull.ts'
import { Sea, type Pt, type Slip } from './sea.ts'
import { DT, turn, wrap, type Building, type Unit, type World } from './world.ts'

export interface Plank { gate: number; side: number; x: number; y: number; z: number; last: number }
interface Dock { x0: number; y0: number; a0: number; x1: number; y1: number; a1: number; t: number; T: number; bulge: number; nx: number; ny: number; slip: number; phase: 0 | 1 }
interface Ripple { gun: number; t: number; mark: number; x: number; y: number; troop: boolean }
export interface Ship {
  id: number; team: number; kind: ShipKind; plan: ShipRule; x: number; y: number; z: number; yaw: number; px: number; py: number; pyaw: number; hp: number; dead: number; hurtAt: number
  speed: number; vx: number; vy: number; seats: number[]; planks: Plank[]; landed: boolean; name: string
  path: Pt[]; queue: Pt[]; patrol: Pt[] | null; patrolAt: number; sailing: boolean; dock: Dock | null; out: Dock | null; slip: number; goSlip: number
  legX: number; legY: number; legDock: boolean; aside: boolean; blocked: number; dockTry: number; best: number; ban: number; force: number; escapes: number; lane: number; laneT: number
  /** seconds another hull has held her on end; how long she still slips past one; till she looks again whether her goal is free; the corner behind her */
  shipWait: number; past: number; goalT: number; fromX: number; fromY: number
  /** going astern: 1, from where, how long there has been room to turn; the way she swings round */
  astern: number; asX: number; asY: number; asClear: number; asT: number; swing: number
  /** drawing off a hull she lies in; the slip whose mouth she was sent round to */
  apart: boolean; detour: number
  /** the galleon's mark, whether she goes after it, and her two broadsides: starboard, port (hold: a stand hard by the shore, her plank stays in; holds: no better water) */
  mark: number; pursue: boolean; planT: number; plans: number; hold: boolean; holds: boolean; swingWay: number; markX: number; markY: number; reload: [number, number]; ripple: [Ripple | null, Ripple | null]; awayX: number; awayY: number; lookT: [number, number]
  /** those just put ashore, until each stands in his place */
  landing: { u: number; x: number; y: number; lx: number; ly: number; t: number; n: number }[]; landingT: number
  mend: number; raided: number; landT: number; lastDown: number; scuttled: boolean
}
/** one who stands, walks or fights on a ship, in the ship's frame */
export interface Rider { ship: number; st: 'up' | 'seat' | 'off' | 'raid' | 'hand' | 'down' | 'walk'; x: number; y: number; z: number; yaw: number; path: Place[]; wait: number; goal: Pt | null; plank: number; idle: number; push: number; deck: boolean; /** in the Hulk's cabin (1), in her hold (2) */ hold?: number; /** in a player's hand: his speed in the ship's frame, and how far down a gangplank he is */ vx?: number; vy?: number; gang?: number; /** he went down with a ship let go: no fall, no cry */ quiet?: boolean }
export interface Harbour { team: number; x: number; y: number; ox: number; oy: number; queue: ShipKind[]; built: number; retry: number; /** it has been said that no slip is free */ full: boolean; /** the harbour house */ hut: { x: number; y: number; z: number; yaw: number } | null }
export type Mark = Unit | Building | Ship

const D = Math.PI / 180, clamp = (v: number, a: number, b: number) => Math.max(a, Math.min(b, v)), smooth = (a: number, b: number, v: number) => { const t = clamp((v - a) / (b - a), 0, 1); return t * t * (3 - 2 * t) }
const out3 = (t: number) => { const q = 1 - clamp(t, 0, 1); return 1 - q * q * q }
const glide = (t: number) => { const A = 0.3, k = 2 / (2 - A); t = clamp(t, 0, 1); return t < A ? (k * t * t) / (2 * A) : k * (t - A / 2) }
const settle = (t: number) => { const A = 0.3; t = clamp(t, 0, 1); return t < A ? (t * t) / A : A + 2 * (t - A) - sq(t - A) / (1 - A) }
const LANE = 2 * 3.438 + 4.5, LANES = [LANE, LANE * 0.6], SOON = [0.75, 1.5, 2.5, 3.5, 5], DOCK_RANGE = 30, RANGE = 36
/** seconds he pushes against a ship's side to go over it */
const OVER = 0.25, DECK_TURN = 620 * Math.PI / 180
/** the lowest ground a gangplank goes down to: a beach is waded at its edge (PlankDropFor) */
const FOOT = -WADE - 0.05

export class Fleet {
  readonly sea: Sea
  readonly harbours: Harbour[] = []
  private w: World
  constructor(w: World) {
    this.w = w; this.sea = new Sea(w.map, w.nav, w.shores); this.sea.warm()
    for (const h of w.map.meta.harbours ?? []) {
      let hut: Harbour['hut'] = null, bd = 80
      for (const p of w.map.meta.props) if (p.m === 'SM_Port_Warehouse') { const d = hyp(p.p[0] - h.dock[0], p.p[1] - h.dock[1]); if (d < bd) { bd = d; hut = { x: p.p[0], y: p.p[1], z: p.p[2], yaw: p.y * D } } }
      this.harbours.push({ team: h.team, x: h.dock[0], y: h.dock[1], ox: h.out[0], oy: h.out[1], queue: [], built: 0, retry: 0, full: false, hut })
    }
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
      path: [], queue: [], patrol: null, patrolAt: 0, sailing: false, dock: null, out: null, slip: -1, goSlip: -1, legX: x, legY: y, legDock: false, aside: false, blocked: 0, shipWait: 0, dockTry: 0, best: 1e9, astern: 0, ban: 0, force: 0, escapes: 0, lane: 0, laneT: 0, past: 0, goalT: 0, fromX: x, fromY: y, asX: x, asY: y, asClear: 0, asT: 0, swing: 0, apart: false, detour: -1,
      mark: 0, pursue: false, planT: 9, plans: 0, hold: false, holds: false, swingWay: 0, markX: 0, markY: 0, reload: [0, 0], ripple: [null, null], awayX: 0, awayY: 0, lookT: [0, 0], landing: [], landingT: 0, mend: 0, raided: 0, landT: 0, lastDown: -9, scuttled: false,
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
  private gap(p: ShipRule, x: number, y: number, yaw: number, o: Ship) { return hullGap(p, x, y, yaw, o.plan, o.x, o.y, o.yaw) }
  /** ... and between one and where another lies or is about to lie */
  private gapTo(p: ShipRule, x: number, y: number, yaw: number, o: Ship) { const g = this.gap(p, x, y, yaw, o), d = this.berthOf(o); return d ? Math.min(g, hullGap(p, x, y, yaw, o.plan, d.x, d.y, d.yaw)) : g }
  /** where a docking ship will lie */
  private berthOf(o: Ship) { const d = o.dock; if (!d) return null; if (d.slip >= 0 && !d.phase) { const sl = this.sea.slips[d.slip], l = this.sea.berth(sl, o.plan.stemX, o.plan.hb); return { x: l.x, y: l.y, yaw: d.a1 } } return { x: d.x1, y: d.y1, yaw: d.a1 } }
  private near(s: Ship, r: number) { const out: Ship[] = []; for (const o of this.w.ships) if (o !== s && !o.dead && sq(o.x - s.x) + sq(o.y - s.y) < r * r) out.push(o); return out }
  /** no step takes one hull into another's (one that slips past, does) */
  private clear(s: Ship, x: number, y: number, yaw: number, near: readonly Ship[] = this.near(s, 45)) {
    if (s.past > 0) return true
    for (const o of near) { const g = this.gap(s.plan, x, y, yaw, o); if (g < 2 && g < this.gap(s.plan, s.x, s.y, s.yaw, o) - 0.005) return false }
    return true
  }
  /** is a spot of the water another's: one lies there, comes to lie there, or is on her way to stop by it */
  private shipIn(s: Ship, x: number, y: number, m: number, claims = false) {
    for (const o of this.w.ships) {
      if (o === s || o.dead) continue
      if (!o.sailing || o.dock) { const d = this.berthOf(o); if (inHull(o.plan, o.x, o.y, o.yaw, m, x, y) || (d && inHull(o.plan, d.x, d.y, d.yaw, m, x, y))) return true }
      else if (claims && o.path.length && !o.patrol && !o.queue.length) { const g = o.path[o.path.length - 1]; if (hyp(g.x - x, g.y - y) < o.plan.stemX + m) return true }
    }
    return false
  }
  /** the cells where still ships lie, for the ways round them */
  private taken(s: Ship) {
    const out = new Set<number>(), S = this.sea, m = 3.438 + 1.5, R = Math.ceil((13.125 + m) / 2.5) + 1
    const mark = (p: ShipRule, x: number, y: number, yaw: number) => { const c = S.cell(x, y); if (c < 0) return; for (let j = -R; j <= R; j++) for (let i = -R; i <= R; i++) { const k = c + j * S.n + i; if (k >= 0 && k < S.n * S.n && inHull(p, x, y, yaw, m, S.px(k), S.py(k))) out.add(k) } }
    for (const o of this.w.ships) { if (o === s || o.dead || (o.sailing && !o.dock)) continue; mark(o.plan, o.x, o.y, o.yaw); const d = this.berthOf(o); if (d) mark(o.plan, d.x, d.y, d.yaw) }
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
    const from = S.openNear(s.x, s.y, 8), fx = from < 0 ? s.x : S.px(from), fy = from < 0 ? s.y : S.py(from)          // (no docking move crosses a headland)
    // (a little further is better than a long wade from a bar off the beach)
    const list: { x: number; y: number; yaw: number; nx: number; ny: number; sc: number }[] = [], R = Math.ceil(radius / 2.5), c0 = S.cell(s.x, s.y), i0 = c0 % S.n, j0 = (c0 / S.n) | 0, own = S.sea[Math.max(0, from)]
    for (let j = Math.max(0, j0 - R); j <= Math.min(S.n - 1, j0 + R); j++) for (let i = Math.max(0, i0 - R); i <= Math.min(S.n - 1, i0 + R); i++) {
      const k = j * S.n + i
      if (S.sea[k] !== own || S.room[k] > 4.2) continue
      const x = S.px(k), y = S.py(k)
      if (hyp(x - s.x, y - s.y) > radius || S.inSlipZone(x, y)) continue
      const l = S.landing(x, y, 9.5)
      if (!l || l.z < FOOT || l.z > p.gates[0][2] + 1.2) continue
      const to = atan2(l.y - y, l.x - x)
      for (const side of [1, -1]) for (const sw of [0, 15 * D, -15 * D]) {
        const yaw = wrap(to + side * Math.PI / 2 + sw)
        list.push({ x, y, yaw, nx: cos(to), ny: sin(to), sc: hyp(l.x - px, l.y - py) + 0.5 * l.d + 12 * Math.max(0, -0.3 - l.z) + (2 * Math.abs(wrap(yaw - s.yaw))) / D / 100 + (sw ? 0.6 : 0) })
      }
    }
    list.sort((a, b) => a.sc - b.sc)
    let tried = 0
    for (const q of list) {
      if (this.aground(p, q.x, q.y, q.yaw)) continue
      if (this.near(s, 80).some((o) => this.gapTo(p, q.x, q.y, q.yaw, o) < 2.5) || !S.line(fx, fy, q.x, q.y)) continue
      if (++tried > 24) break
      const c = cos(q.yaw), n = sin(q.yaw), side = q.nx * n - q.ny * c > 0 ? 1 : -1, sx = n * side, sy = -c * side
      let x = q.x, y = q.y
      for (let d = 0; d < 90; d++) {
        const X = x + sx * 0.1, Y = y + sy * 0.1
        let ok = true
        for (const f of [0.75 * p.sternX, 0.4 * p.sternX, 0, 0.35 * p.stemX, 0.6 * p.stemX]) if (!S.wet(X + c * f + sx * (p.hb + PLANK.sideGap + 0.1), Y + n * f + sy * (p.hb + PLANK.sideGap + 0.1), 0)) ok = false
        if (!ok || this.aground(p, X, Y, q.yaw) || this.near(s, 60).some((o) => this.gapTo(p, X, Y, q.yaw, o) < 0.55)) break
        x = X; y = Y
      }
      if ([p.sternX, p.stemX].some((a) => [-p.hb, p.hb].some((b) => S.inSlipZone(x + c * a + n * b, y + n * a - c * b)))) continue
      if (this.gangplanks(p, x, y, q.yaw).length && !this.crossed(s, x, y, q.yaw)) return { x, y, yaw: q.yaw, slip: -1 }
    }
    return null
  }
  /** how far a docking move stands off while it swings, and which way (no end passes through the quay's corner) */
  private bulge(s: Ship, x1: number, y1: number, a1: number) {
    const sw = Math.abs(wrap(a1 - s.yaw)), c = cos(a1), n = sin(a1), off = (x1 - s.x) * n - (y1 - s.y) * c, side = off >= 0 ? 1 : -1, X = s.plan.stemX * 0.9
    return { bulge: clamp(Math.abs(sin(sw)) * X + (sw > Math.PI / 2 ? X : 0) - Math.abs(off), 0, 12), nx: n * side, ny: -c * side }
  }
  /** where she is at T, 0..1, of the eased move to a berth */
  private glide(d: { x0: number; y0: number; a0: number; x1: number; y1: number; a1: number; bulge: number; nx: number; ny: number }, T: number) {
    const c = cos(d.a1), n = sin(d.a1), dx = d.x1 - d.x0, dy = d.y1 - d.y0, a = dx * c + dy * n, b = dx * n - dy * c, i = smooth(0.2, 1, T), o = out3(T), bu = d.bulge * sin(Math.PI * Math.min(T / 0.8, 1)) * (1 - i / 2)
    return { x: d.x0 + c * a * o + n * b * i - d.nx * bu, y: d.y0 + n * a * o - c * b * i - d.ny * bu, yaw: wrap(d.a0 + wrap(d.a1 - d.a0) * out3(T / 0.75)) }
  }
  /** would the docking move there take her through another ship, where that one lies or will have sailed to by then */
  private crossed(s: Ship, x1: number, y1: number, a1: number) {
    const near = this.near(s, 75), d = { x0: s.x, y0: s.y, a0: s.yaw, x1, y1, a1, ...this.bulge(s, x1, y1, a1) }
    if (near.length) for (let i = 1; i <= 10; i++) { const T = i / 10, at = this.glide(d, T); for (const h of near) if (hullGap(s.plan, at.x, at.y, at.yaw, h.plan, h.x + h.vx * 1.25 * T, h.y + h.vy * 1.25 * T, h.yaw) < 0.4) return true }
    return false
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
        if (ly < p.hb - 0.3 || h < Math.min(-1.9 - Math.max(0, gz - 1.5), FOOT - gz) || h > 1.2 || l.d > PLANK.reach) return
        if (got.length && hyp(got[0].P.x - l.x, got[0].P.y - l.y) < 2) return
        got.push({ P: { gate, side, x: l.x, y: l.y, z: l.z, last: -9 }, d: l.d })
      })
      if (got.length && (!best.length || got.length > best.length || (got.length === best.length && got[0].d < best[0].d))) { best.length = 0; best.push(...got) }
    }
    for (const b of best) out.push(b.P)
    void w
    return out
  }
  private land(s: Ship) { s.planks = s.hold ? [] : this.gangplanks(s.plan, s.x, s.y, s.yaw); s.landed = s.planks.length > 0; s.landT = this.w.time; const f = this.sea.slipAt(s.x, s.y, cos(s.yaw), sin(s.yaw), s.plan.stemX, s.plan.sternX); s.slip = f ? f.id : -1 }

  // ---------------------------------------------------------------- orders to a ship
  own(team: number, ids: unknown): Ship[] { if (!Array.isArray(ids)) return []; const out = new Set<Ship>(); for (const i of ids.slice(0, 40)) { const s = this.w.ship(i as number); if (s && s.team === team) out.add(s) } return [...out] }
  sail(s: Ship, x: number, y: number, queue = false) {
    if (s.dead) return
    // (another course ends a galleon's pursuit; her mark is still fired on as it bears)
    s.pursue = s.hold = s.holds = false
    if (queue && s.sailing && !s.patrol) { s.queue.push({ x, y }); s.legDock = false; return }
    s.queue = []; s.patrol = null; s.detour = -1
    if (!this.leg(s, x, y, true)) this.say(s.team, 'The ship cannot sail there', true)
  }
  /** several: each its own place of a line abreast */
  sailAll(list: Ship[], x: number, y: number, queue: boolean) { const g = groupGoals(list, x, y); list.forEach((s, i) => this.sail(s, g[i].x, g[i].y, queue)) }
  patrolAll(list: Ship[], x: number, y: number, extend: boolean) { const g = groupGoals(list, x, y); list.forEach((s, i) => this.patrol(s, g[i].x, g[i].y, extend)) }
  patrol(s: Ship, x: number, y: number, extend = false) {
    if (s.dead) return
    // (from a berth: from its mouth, as she will sail)
    const slip = s.out ? null : this.sea.slipAt(s.x, s.y, cos(s.yaw), sin(s.yaw), s.plan.stemX, s.plan.sternX), at = slip ? this.sea.berth(slip, s.plan.stemX, s.plan.hb, true) : s.out ? { x: s.out.x1, y: s.out.y1 } : s
    const p = this.sea.nearestOpen(at.x, at.y, x, y, 150)
    if (!p) { this.say(s.team, 'The ship cannot patrol there', true); return }
    s.pursue = s.hold = s.holds = false; s.queue = []; s.detour = -1
    if (extend && s.patrol) { s.patrol.push(p); return }
    const k = this.sea.openNear(at.x, at.y, 12)
    s.patrol = [k >= 0 ? { x: this.sea.px(k), y: this.sea.py(k) } : { x: s.x, y: s.y }, p]; s.patrolAt = 1
    if (!this.leg(s, p.x, p.y, false)) { s.patrol = null; this.say(s.team, 'The ship cannot patrol there', true) }
  }
  private unmark(s: Ship) { s.mark = 0; s.pursue = s.holds = false; s.plans = 0; s.swingWay = 0 }
  halt(s: Ship) { if (s.dead) return; s.queue = []; s.patrol = null; s.hold = false; this.unmark(s); if (s.sailing && !s.out) this.finish(s) }
  strike(s: Ship, id: number) {
    const t = this.w.mark(id)
    if (s.dead || s.kind !== 'galleon' || !t || t.team === s.team) return
    this.unmark(s); s.mark = id; s.pursue = true; s.planT = 1e3; s.queue = []; s.patrol = null
    if (s.sailing && !s.dock && !s.out) this.finish(s)
  }
  /** a berth within reach of where she lies (read only: the button over it asks too) */
  berthNear(s: Ship) {
    const b = s.dead || s.landed || s.dock || s.out ? null : this.findBerth(s, DOCK_RANGE, s.x, s.y); if (!b) return null
    const p = this.gangplanks(s.plan, b.x, b.y, b.yaw)[0]
    return { ...b, land: { x: p?.x ?? b.x, y: p?.y ?? b.y, z: p?.z ?? 1 } }
  }
  /** the free berth nearest a point of the land, or none within r of it (the commander's ferry) */
  berthAt(s: Ship, x: number, y: number, r: number): Pt | null { const l = this.freeSlip(-1, x, y, r, s.plan, s); return l && this.sea.berth(l, s.plan.stemX, s.plan.hb) }
  /** straight into the berth in reach */
  dock(s: Ship): boolean {
    const b = this.berthNear(s)
    if (!b) return false
    s.queue = []; s.patrol = null; s.hold = s.pursue = false; s.detour = -1; this.moor(s, b)
    return true
  }

  private finish(s: Ship) { s.sailing = false; s.path = []; s.legDock = false; s.goSlip = -1; s.speed = 0; s.vx = s.vy = 0; s.astern = 0; s.shipWait = s.past = 0; if (!s.landed) this.land(s) }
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
    s.landing = s.landing.filter((l) => !w.unit(l.u)?.rider); s.planks = []; s.landed = false
  }
  /** one of them stands by the gangplank's foot */
  private ashore(u: Unit, s: Ship) {
    const w = this.w, r = u.rider!, p = s.planks[r.plank] ?? s.planks[0]
    // (her plank is in already, she was drawing off another hull: the nearest shore)
    if (!p) { const q = w.nav.near(u.x, u.y, 0, 25); this.unseat(s, u); u.rider = null; if (q < 0) { w.hurt(u, 1e6, 1 - u.team, 0); return } u.x = u.homeX = w.nav.cx(q); u.y = u.homeY = w.nav.cy(q); u.z = w.map.stand(u.x, u.y); u.swing = -1; w.give(u, { t: 'idle' }); return }
    let k = -1
    const [gx, gy] = this.world(s, s.plan.gates[p.gate][0], p.side * s.plan.gates[p.gate][1]), L = hyp(p.x - gx, p.y - gy) || 1, fx = (p.x - gx) / L, fy = (p.y - gy) / L
    for (let i = 0; i < 30 && k < 0; i++) { const a = 0.8 + Math.floor(i / 3) * 1.1, b = ((i % 3) - 1) * 1.1, x = p.x + fx * a - fy * b, y = p.y + fy * a + fx * b, c = w.nav.cell(x, y); if (w.nav.free(c) && w.shores.has(w.nav.region[c]) && !w.units.some((o) => o !== u && !o.dead && !o.rider && sq(o.x - x) + sq(o.y - y) < 0.7)) k = c }
    if (k < 0) k = w.nav.near(p.x, p.y, w.nav.region[w.nav.cell(p.x, p.y)] || w.region)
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
    const by = s.hold && last && !s.patrol, g = this.goalNear(s, goal.x, goal.y, s.legDock ? 7.5 : by ? 11 : 12.5, s.legDock || by ? 12 : 25)
    const start = { x: fx, y: fy }
    let route = S.route(start.x, start.y, g.x, g.y, this.taken(s))
    if (!route) return false
    this.castOff(s)
    s.sailing = true; s.dock = null; s.goSlip = -1; s.blocked = s.shipWait = s.dockTry = s.goalT = s.ban = s.force = s.escapes = s.astern = s.swing = 0; s.best = 1e9; s.aside = false; s.fromX = fx; s.fromY = fy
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
    const S = this.sea, R = Math.ceil(shift / 2.5), k0 = S.cell(x, y), sea = S.seaAt(x, y), m = 13.125 + 2
    let best: Pt = { x, y }, bd = 1e9, roomy: Pt | null = null, rr = -1, rd = 1e9
    if (S.roomAt(x, y) >= want && !this.shipIn(s, x, y, m, true)) return best
    for (let j = -R; j <= R; j++) for (let i = -R; i <= R; i++) {
      const k = k0 + j * S.n + i
      if (!sea || S.sea[k] !== sea) continue
      const X = S.px(k), Y = S.py(k), d = hyp(X - x, Y - y), r = S.roomAt(X, Y)
      if (d > shift || (r < want ? r < rr - 0.01 : d >= bd && r <= rr) || this.shipIn(s, X, Y, m, true)) continue
      if (r >= want && d < bd) { bd = d; best = { x: X, y: Y } }
      if (r > rr + 0.01 || (Math.abs(r - rr) <= 0.01 && d < rd)) { rr = r; rd = d; roomy = { x: X, y: Y } }
    }
    return bd < 1e9 ? best : roomy ?? best
  }

  // ---------------------------------------------------------------- under way
  private left(s: Ship) { let d = 0, x = s.x, y = s.y; for (const p of s.path) { d += hyp(p.x - x, p.y - y); x = p.x; y = p.y } return d }
  /** a point of her way that far on, from level with it */
  private along(s: Ship, d: number): Pt { const q = s.path[0], ux = q.x - s.fromX, uy = q.y - s.fromY, l2 = ux * ux + uy * uy, t = l2 > 1e-4 ? clamp(((s.x - s.fromX) * ux + (s.y - s.fromY) * uy) / l2, 0, 1) : 1; let x = s.fromX + ux * t, y = s.fromY + uy * t; for (const p of s.path) { const l = hyp(p.x - x, p.y - y); if (l >= d) return { x: x + ((p.x - x) * d) / l, y: y + ((p.y - y) * d) / l }; d -= l; x = p.x; y = p.y } return { x, y } }
  private arrive(s: Ship): void {
    if (s.patrol) { s.patrolAt = (s.patrolAt + 1) % s.patrol.length; const p = s.patrol[s.patrolAt]; if (!this.leg(s, p.x, p.y, false)) this.halt(s); return }
    const q = s.queue.shift()
    if (q) { if (!this.leg(s, q.x, q.y, !s.queue.length)) { if (s.queue.length) return this.arrive(s); this.finish(s); this.say(s.team, 'The ship cannot sail there', true) } return }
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
        x1 = m.x; y1 = m.y
        if (s.detour !== b.slip && this.sweeps(s, x1, y1, b.yaw)) {
          // the slide there would sweep her over a pier: round to the slip's mouth first (once)
          if (this.leg(s, m.x, m.y, true)) { s.detour = b.slip; s.legDock = true; s.legX = b.x; s.legY = b.y; return }
        }
      }
    }
    s.detour = -1
    const d = hyp(x1 - s.x, y1 - s.y), sw = Math.abs(wrap(b.yaw - s.yaw)), off = this.bulge(s, x1, y1, b.yaw)
    s.path = []; s.speed = 0; s.sailing = true
    s.dock = { x0: s.x, y0: s.y, a0: s.yaw, x1, y1, a1: b.yaw, t: 0, T: phase ? clamp(d / 7, 2, 4) : clamp(1 + 0.5 * Math.max(d / DOCK_RANGE, sw / Math.PI), 1, 1.5), bulge: b.slip >= 0 ? 0 : off.bulge, nx: off.nx, ny: off.ny, slip: b.slip, phase }
  }
  /** would the eased move to a slip's mouth take her hull over more of a pier than it lies over now */
  private sweeps(s: Ship, x1: number, y1: number, a1: number) {
    const p = s.plan, S = this.sea
    const hits = (x: number, y: number, yaw: number) => {
      const c = cos(yaw), n = sin(yaw), at = (a: number, b: number) => (S.wet(x + c * a + n * b, y + n * a - c * b, 0) ? 0 : 1)
      let k = at(p.stemX - 0.2, 0) + at(p.sternX + 0.2, 0)
      for (let i = 0; i <= 10; i++) { const a = p.sternX + 0.6 + ((p.stemX - 1.2 - p.sternX - 0.6) * i) / 10; k += at(a, p.hb - 0.15) + at(a, 0.15 - p.hb) }
      return k
    }
    const now = hits(s.x, s.y, s.yaw), c = cos(a1), n = sin(a1), dx = x1 - s.x, dy = y1 - s.y, a = dx * c + dy * n, b = dx * n - dy * c
    for (let i = 1; i <= 12; i++) { const T = i / 12, o = out3(T), q = smooth(0.2, 1, T); if (hits(s.x + c * a * o + n * b * q, s.y + n * a * o - c * b * q, s.yaw + wrap(a1 - s.yaw) * out3(T / 0.75)) > now) return true }
    return false
  }
  private tickDock(s: Ship) {
    const d = s.dock!, x = s.x, y = s.y
    d.t = Math.min(d.T, d.t + DT)
    const T = d.t / d.T
    if (d.phase) { const g = settle(T); s.x = d.x0 + (d.x1 - d.x0) * g; s.y = d.y0 + (d.y1 - d.y0) * g; s.yaw = wrap(d.a0 + wrap(d.a1 - d.a0) * out3(T * 2)) }
    else { const at = this.glide(d, T); s.x = at.x; s.y = at.y; s.yaw = at.yaw }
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
    if (s.out) return this.slipOut(s)
    if (!s.path.length) return this.arrive(s)
    const S = this.sea, p = s.plan, x0 = s.x, y0 = s.y, yaw0 = s.yaw, fx = cos(yaw0), fy = sin(yaw0), near = this.near(s, 70)
    // the shore is a wall: no step puts more of the hull over the ground than lies over it now
    const now = this.aground(p, x0, y0, yaw0), wet = S.isWater(x0, y0)
    const fits = (x: number, y: number, a: number) => (S.isWater(x, y) || !wet) && this.aground(p, x, y, a) <= now
    // held by another hull for six seconds on end, he slips past it, until he is clear of it
    if (s.shipWait > 6) s.past = 2
    else if (s.past > 0) s.past = near.some((o) => this.gap(p, x0, y0, yaw0, o) < 0.6) ? Math.max(s.past - DT, 0.5) : s.past - DT
    const clear = (x: number, y: number, a: number) => this.clear(s, x, y, a, near)
    const put = (x: number, y: number, a: number) => { s.vx = (x - x0) / DT; s.vy = (y - y0) / DT; s.x = x; s.y = y; s.yaw = wrap(a) }
    s.vx = s.vy = 0
    if (s.aside) {
      // sideways off the quay, as she lies, to the open water her course starts from
      const q = s.path[0], d = hyp(q.x - x0, q.y - y0), m = Math.min(3.5 * DT, d), X = d ? x0 + ((q.x - x0) / d) * m : x0, Y = d ? y0 + ((q.y - y0) / d) * m : y0
      s.fromX = x0; s.fromY = y0
      if (!fits(X, Y, yaw0)) { s.aside = false; return }
      if (!clear(X, Y, yaw0)) { s.shipWait += DT; return }
      put(X, Y, yaw0); s.shipWait = 0; s.aside = d - m > 0.6
      if (!s.aside && s.path.length > 1) s.path.shift()
      return
    }
    // a corner is passed once she is level with it, or near it
    const stop = !s.patrol && !s.queue.length
    for (let i = 0; i < 8 && s.path.length; i++) {
      const q = s.path[0], ux = q.x - s.fromX, uy = q.y - s.fromY, l = ux * ux + uy * uy, t = l > 1e-4 ? ((x0 - s.fromX) * ux + (y0 - s.fromY) * uy) / l : 1, d = hyp(q.x - x0, q.y - y0), last = s.path.length === 1
      if (!(last ? d < (stop ? 0.4 : 7) : d < 6 || (t >= 1 && d < 25))) break
      if (last) return this.arrive(s)
      s.fromX = q.x; s.fromY = q.y; s.path.shift()
    }
    const q0 = s.path[0], tx = q0.x - x0, ty = q0.y - y0, dist = hyp(tx, ty), left = this.left(s)
    // a berth by where she was sent within reach: in she goes, rather than feeling her way along the shore
    if (stop && s.legDock && s.path.length === 1 && left < 15 && (s.dockTry -= DT) <= 0) { s.dockTry = 0.5; const b = this.findBerth(s, DOCK_RANGE, s.legX, s.legY); if (b) return this.moor(s, b) }
    // another has come to lie where she is to stop: beside it instead, or where she is if there is no room
    if ((s.goalT -= DT) <= 0 && stop && !s.legDock && left < 60) {
      s.goalT = 1
      const g = s.path[s.path.length - 1]
      if (this.shipIn(s, g.x, g.y, p.stemX + 2)) {
        const f = this.goalNear(s, g.x, g.y, 12.5, 40), r = this.shipIn(s, f.x, f.y, p.stemX + 2) ? null : S.route(x0, y0, f.x, f.y, this.taken(s))
        if (r) { this.course(s, r); return }
        if (left < 35) return this.arrive(s)
      }
    }
    // she heads for a point of her way a little ahead
    const room = S.roomAt(x0, y0), cruise = p.cruise, look = clamp(s.speed * 0.9, 5, Math.max(5, Math.min(13, 2 * (room - p.hb))))
    let aim = this.along(s, look)
    if (!S.line(x0, y0, aim.x, aim.y)) aim = q0
    const creep = stop && s.path.length === 1 && dist < 4.5          // the last of the way: straight to the spot, whichever way she heads
    // the other ships, seen five seconds ahead
    let bias = 0, cap = cruise, bow = false
    const v = s.astern ? -s.speed : s.speed
    for (const o of near) {
      const moves = o.path.length > 0 && !o.dock && !o.aside && !o.out, ov = moves ? (o.astern ? -o.speed : o.speed) : 0, ox = cos(o.yaw) * ov, oy = sin(o.yaw) * ov, dx = o.x - x0, dy = o.y - y0, ahead = dx * fx + dy * fy
      const g = this.gap(p, x0, y0, yaw0, o)
      if (g < 3 && ahead > 0) bow = true
      let soon = g
      for (const t of SOON) soon = Math.min(soon, hullGap(p, x0 + fx * v * t, y0 + fy * v * t, yaw0, o.plan, o.x + ox * t, o.y + oy * t, o.yaw))
      if (soon > 6 || soon >= g - 0.01) continue
      const star = dx * fy - dy * fx > 0, rel = Math.abs(wrap(o.yaw - yaw0))
      if (!moves || (rel < 50 * D && ahead > 0)) { s.lane = star ? -1 : 1; s.laneT = 3; cap = Math.min(cap, moves ? Math.max(Math.abs(ov) * 0.9, 1.5) : cruise * 0.5) }
      else if (rel > 135 * D) { s.lane = 1; s.laneT = 3; cap = Math.min(cap, cruise * 0.6) }
      else if (rel >= 50 * D && star) { bias -= 30 * D; cap = Math.min(cap, cruise * 0.25) }
    }
    s.laneT = Math.max(s.laneT - DT, 0)
    if (s.laneT > 0 && !creep) {
      const f = this.along(s, Math.max(look, 15)), l = hyp(f.x - x0, f.y - y0) || 1, ux = (f.x - x0) / l, uy = (f.y - y0) / l
      for (const k of LANES) { const X = f.x + uy * s.lane * k, Y = f.y - ux * s.lane * k; if (S.isOpen(X, Y) && S.roomAt(X, Y) > Math.min(9, S.roomAt(f.x, f.y)) && S.line(x0, y0, X, Y)) { aim = { x: X, y: Y }; break } }
    }
    const want = atan2(aim.y - y0, aim.x - x0) + clamp(bias, -50 * D, 50 * D), err = wrap(want - yaw0), off = Math.abs(err)
    // which way can she swing round where she lies (0: neither)
    const swing = () => {
      const near1 = err >= 0 ? 1 : -1
      if (room > p.stemX + 3) return near1
      for (const d of [near1, -near1]) {
        const need = d * err > 0 ? off : 2 * Math.PI - off
        let ok = true
        for (let a = 30 * D; a < need + 29 * D && ok; a += 30 * D) ok = fits(x0, y0, yaw0 + d * Math.min(a, need))
        if (ok) return d
      }
      return 0
    }
    // no room to swing: astern first
    s.ban = Math.max(s.ban - DT, 0); s.asT -= DT
    if (!s.astern && !creep && s.ban <= 0 && off > 110 * D && s.speed < 2 && s.asT <= 0) { s.asT = 0.3; s.swing = swing(); if (!s.swing) { s.astern = 1; s.asX = x0; s.asY = y0; s.asClear = 0; s.speed = 0 } }
    else if (s.astern) {
      if (s.asT <= 0) { s.swing = swing(); s.asClear = s.swing ? s.asClear + 0.3 : 0 }
      if (off < 70 * D || creep || hyp(x0 - s.asX, y0 - s.asY) > 40 || s.asClear > 1.2) { s.astern = 0; s.ban = 5; s.speed = 0 }
    }
    if (s.asT <= 0) s.asT = 0.3
    if (off <= 60 * D) s.swing = 0
    const e = s.astern ? wrap(want + Math.PI - yaw0) : s.swing ? s.swing * (s.swing * err > 0 ? off : 2 * Math.PI - off) : err, eo = Math.abs(e) / D
    const rate = (p.pivot + (p.turn - p.pivot) * clamp(s.speed / cruise, 0, 1)) * (s.astern ? 0.6 : 1)
    let yaw = creep ? yaw0 : yaw0 + clamp(e, -rate * DT, rate * DT)
    let target = Math.min(cap, s.astern ? 3.2 * clamp(1 - eo / 60, 0.3, 1) : cruise * clamp(1 - (eo - 10) / 45, 0, 1))
    // the corners ahead: slow enough by each to swing round it within the room there
    let ahead = dist
    for (let i = 0; i + 1 < s.path.length && i < 4 && ahead < 60; i++) {
      const ax = i ? s.path[i - 1].x : s.fromX, ay = i ? s.path[i - 1].y : s.fromY, b = s.path[i], c = s.path[i + 1], th = Math.abs(wrap(atan2(c.y - b.y, c.x - b.x) - atan2(b.y - ay, b.x - ax)))
      if (th > 0.1) {
        const R = Math.max(S.roomAt(b.x, b.y) - p.hb, 2) / Math.max(1 / Math.max(cos(th / 2), 0.05) - 1, 0.01), V = Math.max((R * p.pivot) / (1 + (R * Math.max(p.pivot - p.turn, 0)) / cruise), 1.2)
        target = Math.min(target, Math.sqrt(V * V + 3 * p.accel * ahead))
      }
      ahead += hyp(c.x - b.x, c.y - b.y)
    }
    if (stop) target = Math.min(target, Math.sqrt(2 * p.accel * Math.max(left - 0.3, 0)) + 0.5)
    if (s.patrol && s.path.length === 1) target = Math.min(target, Math.sqrt(4 + 3 * p.accel * Math.max(dist - 7, 0)))
    if (s.swing && !s.astern && room <= p.stemX + 3) target = Math.min(target, 0.4)
    if (creep) target = Math.min(target, 1.6)
    s.speed = s.speed < target ? Math.min(s.speed + p.accel * DT, target) : Math.max(s.speed - p.accel * 2.5 * DT, target)
    let nx = x0, ny = y0
    if (creep) { const m = Math.min(s.speed * DT, dist); nx += (tx / (dist || 1)) * m; ny += (ty / (dist || 1)) * m } else { const m = s.speed * DT * (s.astern ? -1 : 1); nx += cos(yaw) * m; ny += sin(yaw) * m }
    let ship = false, shore = false
    const go = (x: number, y: number, a: number) => fits(x, y, a) && clear(x, y, a)
    if (go(nx, ny, yaw)) put(nx, ny, yaw)
    else if (fits(nx, ny, yaw)) { ship = true; s.speed = 0; if (!s.astern && yaw !== yaw0 && go(x0, y0, yaw)) s.yaw = wrap(yaw) }      // another in the way: she waits, turning if she can
    else if (s.astern) { shore = true; s.astern = 0; s.ban = 3; s.speed = 0 }
    else if (creep) return this.arrive(s)
    else {
      // held by the shore: the first of these it leaves her
      shore = true
      const turns = yaw !== yaw0, cx = x0 + cos(yaw) * 1.2 * DT, cy = y0 + sin(yaw) * 1.2 * DT, a = Math.max(s.speed, 1.2) * DT, ax = x0 + fx * a, ay = y0 + fy * a, bx = x0 - fx * DT, by = y0 - fy * DT, l = S.nearestLand(x0, y0, 15), ld = l ? hyp(x0 - l.x, y0 - l.y) || 1 : 1, ox = l ? x0 + ((x0 - l.x) / ld) * 1.2 * DT : x0, oy = l ? y0 + ((y0 - l.y) / ld) * 1.2 * DT : y0
      if (turns && (s.force || go(x0, y0, yaw))) { put(x0, y0, yaw); s.speed = 0 }
      else if (turns && go(cx, cy, yaw)) { put(cx, cy, yaw); s.speed = 1.2 }
      else if (fx * tx + fy * ty > 0 && go(ax, ay, yaw0)) { put(ax, ay, yaw0); s.speed = Math.max(s.speed * 0.9, 1.2) }
      else { s.speed = 0; if (l && go(ox, oy, yaw0)) put(ox, oy, yaw0); else if (turns && go(bx, by, yaw)) put(bx, by, yaw); else if (go(bx, by, yaw0)) put(bx, by, yaw0) }
    }
    const had = s.shipWait
    s.shipWait = ship ? had + DT : 0
    if (ship && s.shipWait > 1.5 && had <= 1.5 && !(stop && left < 35)) {
      // a way round the ship in her way (and to water beside it, if it lies where she was to stop)
      let g = s.path[s.path.length - 1]
      if (stop && this.shipIn(s, g.x, g.y, p.stemX + 2)) g = this.goalNear(s, g.x, g.y, 12.5, 35)
      const r = S.route(s.x, s.y, g.x, g.y, this.taken(s))
      if (r) this.course(s, r)
    }
    // by the end of her course and held there: that is where she stops
    if (stop && ((((ship && s.shipWait > 1) || bow) && left < 35) || (s.path.length === 1 && shore && left < 25 && s.blocked > 1.5))) return this.arrive(s)
    if (left < s.best - 1) { s.best = left; s.blocked = 0; return }
    if (ship || (s.blocked += DT) < 5) return
    s.blocked = 0; s.best = 1e9
    if (s.path.length === 1 && left < 25) return this.arrive(s)
    const d = ++s.escapes <= 2 ? S.nearestDeep(s.x, s.y, 20) : null
    if (d && hyp(d.x - s.x, d.y - s.y) > 0.5) { const g = s.path[s.path.length - 1], r = S.route(d.x, d.y, g.x, g.y, this.taken(s)); if (r) s.path = r; s.path.unshift(d); s.aside = true; return }
    if (!s.force) { s.force = 1; return }
    this.finish(s); this.say(s.team, 'The ship cannot get through there', true)
  }
  /** a new way from where she is */
  private course(s: Ship, r: Pt[]) { s.path = r; s.fromX = s.x; s.fromY = s.y; if (r.length > 1 && hyp(r[0].x - s.x, r[0].y - s.y) < 4) r.shift() }
  /** straight out of the slip, astern, to its mouth */
  private slipOut(s: Ship) {
    const o = s.out!, p = s.plan, x = s.x, y = s.y, g = glide((o.t + DT) / o.T), X = o.x0 + (o.x1 - o.x0) * g, Y = o.y0 + (o.y1 - o.y0) * g
    // (she waits in her slip while another lies across the way out, no longer than any ship waits for another)
    if (s.shipWait <= 6 && this.near(s, 45).some((q) => { const a = this.gap(p, X, Y, s.yaw, q); return a < 1 && a < this.gap(p, x, y, s.yaw, q) - 0.003 })) { s.speed = s.vx = s.vy = 0; s.shipWait += DT; if (o.t) { o.t = 0; o.x0 = x; o.y0 = y } return }
    o.t += DT; s.x = X; s.y = Y; s.vx = (X - x) / DT; s.vy = (Y - y) / DT; s.speed = hyp(s.vx, s.vy)
    if (o.t >= o.T) { s.out = null; s.slip = -1; s.speed = 0; s.shipWait = 0; s.fromX = s.x; s.fromY = s.y }
  }
  /** a hull that lies in another draws off it */
  private apart(s: Ship) {
    const w = this.w, p = s.plan
    if (!s.apart && (w.tick + s.id) % 5) return
    if (w.units.some((u) => u.rider?.ship === s.id && !u.dead && !u.rider.deck && u.rider.path.length > 0)) return          // (not with men on her gangplank)
    const over = this.near(s, 40).filter((o) => {
      if ((o.sailing && !o.dock) || this.gap(p, s.x, s.y, s.yaw, o) >= (s.apart ? 0.4 : 0)) return false
      // who gives way: the one not landed; else the smaller; else the later one
      return !!o.dock || (s.landed !== o.landed ? !s.landed : p.cap !== o.plan.cap ? p.cap < o.plan.cap : s.id > o.id)
    })
    if (!over.length) { s.awayX = s.awayY = 0; if (s.apart) { s.apart = false; this.land(s) } return }
    const gap = (x: number, y: number) => { let g = 1e9; for (const o of over) g = Math.min(g, this.gap(p, x, y, s.yaw, o)); return g }
    const now = this.aground(p, s.x, s.y, s.yaw), step = 1.5 * DT
    let best = gap(s.x, s.y) + 1e-4, X = s.x, Y = s.y
    for (let i = 0; i < 16; i++) { const x = s.x + cos((i * Math.PI) / 8) * step, y = s.y + sin((i * Math.PI) / 8) * step, g = gap(x, y); if (g > best && this.aground(p, x, y, s.yaw) <= now) { best = g; X = x; Y = y } }
    if ((X === s.x && Y === s.y) || s.awayX || s.awayY) {
      // keels crossing, or the shore in the way: the shortest way to where she lies clear, and she keeps to it
      const free = (a: number, b: number, d: number) => this.aground(p, s.x + a * d, s.y + b * d, s.yaw) <= now
      if (!s.apart || !(s.awayX || s.awayY) || !free(s.awayX, s.awayY, step)) {
        let bd = 1e9; s.awayX = s.awayY = 0
        for (let i = 0; i < 16; i++) { const a = cos((i * Math.PI) / 8), b = sin((i * Math.PI) / 8); for (let d = 1; d <= 30 && d < bd && free(a, b, d); d++) if (gap(s.x + a * d, s.y + b * d) >= 0.4) { bd = d; s.awayX = a; s.awayY = b; break } }
      }
      X = s.x + s.awayX * step; Y = s.y + s.awayY * step
    }
    s.apart = true
    if (X !== s.x || Y !== s.y) { s.vx = (X - s.x) / DT; s.vy = (Y - s.y) / DT; s.x = X; s.y = Y; if (s.landed) { s.landed = false; s.planks = [] } }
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
  /** are there foes of the ship's side on her deck, or on their way up */
  raiders(s: Ship) { return this.w.units.some((u) => !u.dead && u.team !== s.team && u.rider?.ship === s.id) }
  /** places left for one more boarder or one more of her side come to throw them out: her soldiers, those on their way and every hand of either side count */
  room(s: Ship) {
    let n = this.soldiers(s)
    for (const u of this.w.units) if (!u.dead && ((u.rider?.ship === s.id && this.seatOf(s, u) < 0) || (u.order.t === 'board' && u.order.id === s.id && u.order.raid))) n++
    return Math.max(0, s.plan.cap - n)
  }
  /** any troop but an engine storms a landed ship, or goes up to throw a foe off his own (own: a fight of his own choice, not an order) */
  storm(us: Unit[], s: Ship, own = false): number {
    const team = us[0]?.team ?? 0
    if (s.dead || s.sailing || !s.landed) { if (!own) this.say(team, 'The boat is not landed: it cannot be boarded', true); return 0 }
    if (s.team === team && !this.raiders(s)) return 0
    let room = this.room(s), n = 0
    const out: Unit[] = []
    if (!own) this.w.command.clear(us)
    for (const u of us) {
      if (u.rider || u.r.mount || u.praying) continue
      if (u.r.siege) { out.push(u); continue }
      if (u.order.t === 'board' && u.order.id === s.id && u.order.raid) { n++; continue }
      if (room-- <= 0) { out.push(u); continue }
      n++; this.w.give(u, { t: 'board', id: s.id, plank: s.planks.length > 1 && hyp(u.x - s.planks[1].x, u.y - s.planks[1].y) < hyp(u.x - s.planks[0].x, u.y - s.planks[0].y) ? 1 : 0, raid: true })
    }
    // (those she has no room for, and the engines, fight her from the shore)
    if (out.length && !own && s.team !== team) this.w.attack(out, s.id, false)
    if (out.length && !n && !own) this.say(team, 'The boat is full: no room aboard to storm it', true)
    return n
  }
  /** can a blade get at a man aboard: his ship lies landed and there is room on her deck */
  open(e: Unit) { const s = this.w.ship(e.rider!.ship); return !!s && s.landed && !s.sailing && e.rider!.deck && this.room(s) > 0 }
  /** a foe who stands on a deck: a bow has him, an engine his ship's hull, a blade goes up to him (null: that, or it cannot be done) */
  reach(u: Unit, e: Unit): Mark | null {
    if (u.r.siege) return this.w.ship(e.rider!.ship)
    if (u.r.ranged) return e.rider!.deck ? e : null
    const s = this.w.ship(e.rider!.ship)
    if (s && !this.w.meek(u) && u.stance !== 'hold') this.storm([u], s, true)
    return null
  }
  /** where one with a boarding errand should go; null: the errand is over */
  errand(u: Unit, id: number, plank: number, raid: boolean): Plank | null {
    const s = this.w.ship(id)
    if (!s || !s.landed || s.sailing) return null
    if (raid ? s.team === u.team && !this.raiders(s) : s.team !== u.team || this.seatOf(s, u) < 0) return null
    const p = s.planks[plank] ?? s.planks[0]
    if (hyp(p.x - u.x, p.y - u.y) < (hyp(u.vx, u.vy) < 0.5 ? PLANK.near : 1.4) && this.w.time - p.last >= (raid ? 0.15 : PLANK.every) && Math.abs(u.z - p.z) < 1.5) {
      p.last = this.w.time
      this.step(u, s, plank < s.planks.length ? plank : 0, !raid ? 'up' : s.team === u.team ? 'hand' : 'raid')
    }
    return p
  }
  /** from the shore onto the gangplank */
  private step(u: Unit, s: Ship, plank: number, st: Rider['st']) {
    if (u.on) this.w.mounts.leave(u)          // (no mount goes up a plank)
    const p = s.planks[plank], [lx, ly] = this.local(s, u.x, u.y), [fx, fy] = this.local(s, p.x, p.y), [gx, gy, gz] = s.plan.gates[p.gate]
    u.rider = { ship: s.id, st, x: lx, y: ly, z: u.z, yaw: wrap(s.yaw - u.yaw), path: [[fx, fy, p.z], [gx, p.side * gy, gz], [gx + (st === 'raid' || st === 'hand' ? (this.w.random() - 0.5) * 1.6 : 0), p.side * (gy - (st === 'raid' || st === 'hand' ? 0.95 + this.w.random() * 0.8 : 0.5)), gz]], wait: 0, goal: null, plank, idle: 0, push: 0, deck: false }
    if (u.ctrl) return
    const ctrl = u.ctrl; this.w.give(u, { t: 'idle' }); u.ctrl = ctrl
  }

  unload(s: Ship, x?: number, y?: number) {
    const w = this.w
    if (s.dead) return
    if (!s.landed || s.sailing) { this.say(s.team, 'The ship lies off the shore: bring it to a quay or a shore to land', true); return }
    const us = this.aboard(s).filter((u) => u.team === s.team && u.rider!.st === 'seat' && !u.ctrl)
    if (!us.length) return
    if (x !== undefined && y !== undefined && !this.canUnloadTo(s, x, y)) { this.say(s.team, 'Unload: click ground the troops can walk to', true); return }
    const p = s.planks[0], [gx, gy] = this.world(s, s.plan.gates[p.gate][0], p.side * s.plan.gates[p.gate][1]), L = hyp(p.x - gx, p.y - gy) || 1
    let ix = (p.x - gx) / L, iy = (p.y - gy) / L, tx = x, ty = y
    let base: Pt = s.planks[1] ? { x: (p.x + s.planks[1].x) / 2, y: (p.y + s.planks[1].y) / 2 } : p
    if (s.slip >= 0) { const sl = this.sea.slips[s.slip]; ix = -sl.ox; iy = -sl.oy; base = { x: sl.hx + sl.lx * (sl.hw + 1.625) - sl.ox * 1.5, y: sl.hy + sl.ly * (sl.hw + 1.625) - sl.oy * 1.5 }; if (tx === undefined) { tx = base.x + ix * 5; ty = base.y + iy * 5 } }
    if (tx === undefined || ty === undefined) { tx = p.x + ix * 6.5; ty = p.y + iy * 6.5 }
    const at = landing(w, us, s.planks, base, ix, iy, { x: tx, y: ty }, x !== undefined, s.landing), spots = us.map((u, i) => ({ u, x: at[i].x, y: at[i].y }))
    if (!s.landing.length) s.landingT = 0
    // (those who go furthest go first)
    spots.sort((a, b) => hyp(b.x - p.x, b.y - p.y) - hyp(a.x - p.x, a.y - p.y))
    const files = [0, 0]
    for (const q of spots) {
      const r = q.u.rider!
      let k = 0
      if (s.planks.length > 1) k = Math.abs(files[0] - files[1]) > 2 ? (files[0] <= files[1] ? 0 : 1) : Math.abs(r.x - s.plan.gates[s.planks[1].gate][0]) < Math.abs(r.x - s.plan.gates[s.planks[0].gate][0]) ? 1 : 0
      r.st = 'off'; r.plank = k; r.wait = files[k]++ * PLANK.every; r.goal = { x: q.x, y: q.y }; r.path = []
      s.landing = s.landing.filter((l) => l.u !== q.u.id); s.landing.push({ u: q.u.id, x: q.x, y: q.y, lx: 1e9, ly: 0, t: 0, n: 0 })
    }
  }
  /** is it ground those aboard can walk to from the gangplank's foot */
  canUnloadTo(s: Ship, x: number, y: number) { const n = this.w.nav, p = s.planks[0], k = n.cell(x, y); return !!p && n.open[k] === 1 && n.region[k] === n.region[n.cell(p.x, p.y)] }
  /** those put ashore: one who stands still short of his place by the plank is sent on again, three times at most */
  private tickLanding(s: Ship) {
    const w = this.w, dt = 10 * DT, p = s.planks[0]
    s.landingT += dt
    let left = 0
    for (const l of s.landing) {
      const u = w.unit(l.u)
      if (!u) continue
      if (u.rider) { if (u.rider.ship === s.id && u.rider.st === 'off') left++; continue }
      if (hyp(u.x - l.x, u.y - l.y) < 1.5) { l.n = 9; continue }
      if (l.n >= 9) continue
      left++
      if (hyp(u.x - l.lx, u.y - l.ly) > 0.3) { l.lx = u.x; l.ly = u.y; l.t = 0; continue }
      if ((l.t += dt) <= 2.5 || l.n >= 3 || !p || u.ctrl || (hyp(u.x - p.x, u.y - p.y) > 3 && u.order.t !== 'idle') || hyp(u.x - p.x, u.y - p.y) > 8 || w.mark(u.target)) continue
      l.t = 0; l.n++; w.give(u, { t: 'move', x: l.x, y: l.y, f: w.fieldTo(l.x, l.y, w.regionOf(u)) })
    }
    if (!left || s.landingT > 90) s.landing = []
  }

  // ---------------------------------------------------------------- a step of one who is aboard
  ride(u: Unit) {
    const w = this.w, r = u.rider!, s = w.ships.find((q) => q.id === r.ship)
    if (!s) { u.rider = null; return }
    const x0 = u.x, y0 = u.y
    u.cool = Math.max(0, u.cool - DT); u.working = false; if (!(u.r.ranged && r.deck && !u.ctrl)) u.target = 0
    if (u.r.hero && w.time - u.hurtAt > 8) u.hp = Math.min(u.r.hp, u.hp + u.r.hp * 0.04 * DT)
    let mx = 0, my = 0
    if (!u.dead && !s.dead) {
      const lx = r.x, ly = r.y
      this.rideStep(u, r, s)
      if (u.rider !== r) return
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
    // (let go of on a gangplank or in the Hulk's hold: he is on the deck again)
    if (r.gang !== undefined) { r.gang = undefined; [r.x, r.y] = deckClamp(s.plan, r.x, r.y, r.x, r.y) }
    if (r.hold) { r.hold = 0; r.x = -5.7; r.y = 0 }
    r.deck = r.st !== 'up' || r.deck
    const mine = s.team === u.team, foes = s.raided > 0 || !mine ? this.foes(u, s) : []
    if (foes.length && r.st !== 'off' && r.st !== 'down') { this.fight(u, r, s, foes); return }
    // the bows aboard, from where they stand (a boarder's as well), landed or under sail
    if (u.r.ranged && !u.r.siege && r.deck && (r.st === 'seat' || r.st === 'raid' || r.st === 'hand') && this.shoot(u, r, s)) { if (r.st === 'raid' && !mine) this.capture(s, u.team); return }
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
        for (const o of [0, -0.85, 0.85]) { const x = p.x + ix * 1.2 - iy * o, y = p.y + iy * 1.2 + ix * o, k = w.nav.cell(x, y); if (!w.nav.free(k) || !w.shores.has(w.nav.region[k])) continue; if (!w.around(x, y, 0.8).length) { at = { x, y }; break } }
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
      if (!w.nav.free(w.nav.cell(x, y))) { const k = w.nav.near(x, y, w.nav.region[w.nav.cell(x, y)]); u.x = w.nav.cx(k); u.y = w.nav.cy(k) }
      if (g && !u.ctrl) w.give(u, { t: 'move', x: g.x, y: g.y, f: w.fieldTo(g.x, g.y, w.regionOf(u)) })
      return
    }
    r.deck = true; r.idle = 0
    if (r.st === 'raid') { s.raided = 4; if (u.r.ranged) u.target = 0; w.emit({ e: 'boarded', team: s.team, x: s.x, y: s.y, z: 2 }) }
  }
  /** from the deck, at whoever is in reach; false: nobody is */
  private shoot(u: Unit, r: Rider, s: Ship): boolean {
    const w = this.w
    if ((w.tick + u.look) % 8 === 0) u.target = deckMark(w, u)
    const m = w.mark(u.target)
    if (!m || 'level' in m || m.team === u.team) { u.target = 0; return false }
    const [x, y] = 'plan' in m ? this.aim(m, u.x, u.y) : [m.x, m.y]
    u.aimYaw = atan2(y - u.y, x - u.x)
    if (u.swing >= 0) w.blow(u, m)
    else { u.yaw = turn(u.yaw, u.aimYaw, 9 * DT); if (u.cool <= 0 && Math.abs(wrap(u.yaw - u.aimYaw)) < 0.5) { u.swing = 0; u.struck = false } }
    r.yaw = wrap(s.yaw - u.yaw)
    return true
  }
  private fight(u: Unit, r: Rider, s: Ship, foes: Unit[]) {
    const w = this.w, p = s.plan
    if (w.meek(u) || u.praying) { r.idle = 0; return }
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
    s.team = team; s.path = []; s.queue = []; s.patrol = null; this.unmark(s); s.ripple = [null, null]; s.sailing = false; s.seats.fill(0); s.raided = 0; s.mend = 0; s.landing = []
    for (const u of this.aboard(s)) { const r = u.rider!; r.st = this.seat(s, u) < 0 ? 'down' : 'up'; r.wait = 0 }
    for (const u of w.units) if (u.order.t === 'board' && u.order.id === s.id) w.give(u, { t: 'idle' })
    this.say(team, 'The boat was captured'); this.say(old, 'Our boat was captured', true)
    w.emit({ e: 'captured', team, x: s.x, y: s.y, z: 2 })
  }
  /** the Hulk's cabin, the stairs behind its bookcase and her hold: one axis at a time, in small steps, no jumping */
  private walkHold(u: Unit, r: Rider, s: Ship, vx: number, vy: number): boolean {
    if (!r.hold) { if (u.jump > 0 || !holdDoor(r.x, r.y, r.x + vx * DT, r.y + vy * DT, vx)) return false; r.hold = 1; r.x = -6.1; r.y = clamp(r.y + vy * DT, -0.34, 0.5); r.push = 0 }
    u.jump = u.vz = 0
    const l = hyp(vx, vy), k = l > 2.7 ? 2.7 / l : 1, n = Math.max(1, Math.ceil((l * k * DT) / 0.1)), dx = (vx * k * DT) / n, dy = (vy * k * DT) / n
    for (let i = 0; i < n; i++) {
      for (const [X, Y] of [[r.x + dx, r.y], [0, r.y + dy]]) { const x = X || r.x; if (!holdClear(x, Y, r.hold === 2)) continue; r.x = x; r.y = Y; if (Y >= 1.4) r.hold = x > -7.9 ? 2 : 1 }
    }
    if (r.hold === 1 && r.x > -5.92) r.hold = 0
    r.z = r.hold ? holdZ(s.plan, r.x, r.y, r.hold === 2) : deckZ(s.plan, r.x, r.y)
    if (u.swing < 0 && l > 0.2) r.yaw = wrap(r.yaw + clamp(wrap(atan2(vy, vx) - r.yaw), -DECK_TURN * DT, DECK_TURN * DT))
    return true
  }
  /** a player's hero walks the deck by his own keys */
  private walkHero(u: Unit, r: Rider, s: Ship) {
    const w = this.w, c = u.ctrl!, p = s.plan, m = hyp(c.x, c.y)
    if (u.jump > 0 || u.vz > 0) { u.vz -= 15.68 * DT; u.jump += u.vz * DT; if (u.jump <= 0) { u.jump = 0; u.vz = 0 } }
    if (s.team !== u.team) s.raided = 4
    w.hands.blow(u)
    r.deck = true
    const aim = w.hands.facing(u)
    if (aim !== null) { r.yaw = wrap(r.yaw + clamp(wrap(s.yaw - aim - r.yaw), -15.7 * DT, 15.7 * DT)); u.yaw = wrap(s.yaw - r.yaw) }
    if (s.team === u.team && this.seatOf(s, u) < 0 && this.seat(s, u) < 0 && !r.idle) { r.idle = 1; this.say(u.team, 'No room aboard', true) }
    if (s.team !== u.team && r.gang === undefined && !r.path.length && !this.foes(u, s).length) { this.capture(s, u.team); return }
    // the stick in the ship's frame, his speed gathered and lost as on the ground
    const fx = cos(s.yaw), fy = sin(s.yaw), a = m <= 0.2 ? 0 : c.x * fx + c.y * fy, b = m <= 0.2 ? 0 : c.x * fy - c.y * fx, v = u.bow && u.bow < 5 ? u.r.walk * 0.2 : c.look ? u.r.walk * 0.6 : c.run ? u.r.run : u.r.walk
    let vx = r.vx ?? 0, vy = r.vy ?? 0
    const dx = a * v - vx, dy = b * v - vy, k = Math.min(1, rate(u, !a && !b) * DT / (hyp(dx, dy) || 1))
    vx += dx * k; vy += dy * k
    if (r.gang !== undefined) { this.walkPlank(u, r, s, vx, vy, aim !== null); return }
    if (s.kind === 'hulk' && this.walkHold(u, r, s, vx, vy)) { r.vx = vx; r.vy = vy; return }
    // out through an entry port onto its gangplank
    if (b && deckLevel(p, r.x) === 0) for (const [i, q] of s.planks.entries()) if (b * q.side > 0.4 && Math.abs(r.x - p.gates[q.gate][0]) < 0.8 && r.y * q.side > p.walk.hy - 0.3) {
      const g = p.gates[q.gate]
      r.plank = i; r.gang = 0; r.push = 0; r.x = g[0]; r.y = q.side * (g[1] - 0.4); r.z = g[2]; r.vx = vx; r.vy = vy
      return
    }
    const tx = r.x + vx * DT, ty = r.y + vy * DT, [nx, ny] = deckClamp(p, r.x, r.y, tx, ty), cut = hyp(tx - nx, ty - ny)
    let ox = 0, oy = 0
    if (cut > 0.0005) {
      // against the side: along it; pushed on into it a while: over it, where there is something to step on
      ox = (tx - nx) / cut; oy = (ty - ny) / cut
      const into = Math.max(0, vx * ox + vy * oy)
      vx -= ox * into; vy -= oy * into
      r.push = m > 0.3 && (a * ox + b * oy) / m > 0.5 ? r.push + DT : 0
    } else r.push = 0
    r.vx = vx; r.vy = vy
    if (aim === null && hyp(vx, vy) > 0.2) r.yaw = wrap(r.yaw + clamp(wrap(atan2(vy, vx) - r.yaw), -DECK_TURN * DT, DECK_TURN * DT))
    r.x = nx; r.y = ny; r.z = deckZ(p, nx, ny)
    if (r.push < OVER) return
    r.push = 0
    const wx0 = fx * ox + fy * oy, wy0 = fy * ox - fx * oy, [wx, wy] = this.world(s, r.x, r.y)
    for (const d of [0.7, 1.2, 1.7, 2.3, 3]) {
      const X = wx + wx0 * d, Y = wy + wy0 * d
      for (const o of this.near(s, 40)) {
        const [lx, ly] = this.local(o, X, Y), [qx, qy] = deckClamp(o.plan, lx, ly, lx, ly), h = deckZ(o.plan, qx, qy)
        if (hyp(lx - qx, ly - qy) > 0.05 || Math.abs(h + o.z - r.z - s.z) > 1.7) continue
        this.join(u, o, qx, qy)
        return
      }
      const k = w.nav.cell(X, Y), z = w.map.stand(X, Y)
      if (w.nav.free(k) && w.shores.has(w.nav.region[k]) && z > r.z + s.z - 2.5 && z < r.z + s.z + 0.7 && z >= w.map.water(X, Y)) {
        ;[r.x, r.y] = this.local(s, X, Y); r.deck = false; r.st = 'walk'; r.goal = null
        this.pathDone(u, r, s); u.yaw = atan2(wy0, wx0); u.jump = u.vz = 0; return
      }
    }
  }
  /** along a gangplank by his own keys, down and up again; off its foot he walks on */
  private walkPlank(u: Unit, r: Rider, s: Ship, vx: number, vy: number, aims: boolean) {
    const p = s.planks[r.plank], W = s.plan.walk
    const back = (x: number, y: number) => { r.gang = undefined; [r.x, r.y] = deckClamp(s.plan, x, y, x, y); r.z = deckZ(s.plan, r.x, r.y); r.vx = vx; r.vy = vy }
    if (!p) return back(s.plan.gates[0][0], (r.y < 0 ? -1 : 1) * (W.hy - 0.2))          // (it is drawn in: he is on the deck by the port)
    const g = s.plan.gates[p.gate], gy = p.side * (g[1] - 0.4), [fx, fy] = this.local(s, p.x, p.y), L = hyp(fx - g[0], fy - gy) || 1, dx = (fx - g[0]) / L, dy = (fy - gy) / L, v = vx * dx + vy * dy, t = r.gang! + v * DT
    r.vx = dx * v; r.vy = dy * v
    if (!aims && Math.abs(v) > 0.2) r.yaw = wrap(r.yaw + clamp(wrap(atan2(r.vy, r.vx) - r.yaw), -DECK_TURN * DT, DECK_TURN * DT))
    if (t < 0) { vx = r.vx; vy = r.vy; return back(g[0], gy - p.side * 0.6) }
    if (t < L) { r.gang = t; r.x = g[0] + dx * t; r.y = gy + dy * t; r.z = g[2] + ((p.z - g[2]) * t) / L; return }
    const [wx, wy] = this.world(s, dx, dy), ux = wx - s.x, uy = wy - s.y
    r.x = fx + dx * 0.4; r.y = fy + dy * 0.4; r.st = 'walk'; r.deck = false; r.goal = null
    this.pathDone(u, r, s); u.yaw = atan2(uy, ux); u.vx = ux * v; u.vy = uy * v; u.jump = u.vz = 0
  }
  /** one in a player's hand comes into a ship's frame: on his own side's a place, on a foe's he storms her, if there is room */
  private join(u: Unit, s: Ship, x: number, y: number, plank = -1, gang = 0): boolean {
    if (u.team === s.team) { if (this.seat(s, u) < 0) { this.say(u.team, 'No room aboard', true); return false } }
    else if (!s.landed || s.sailing || this.room(s) <= 0) { this.say(u.team, s.landed && !s.sailing ? 'The boat is full: no room aboard to storm it' : 'The boat is not landed: it cannot be boarded', true); return false }
    const was = u.rider && this.w.ship(u.rider.ship), c = cos(s.yaw), n = sin(s.yaw)
    if (was) this.unseat(was, u)
    if (u.on) this.w.mounts.leave(u)
    const [X, Y] = deckClamp(s.plan, x, y, x, y)
    u.rider = { ship: s.id, st: 'walk', x: X, y: Y, z: deckZ(s.plan, X, Y), yaw: wrap(s.yaw - u.yaw), path: [], wait: 0, goal: null, plank: Math.max(0, plank), idle: 0, push: 0, deck: true, vx: u.vx * c + u.vy * n, vy: u.vx * n - u.vy * c }
    // RiderJoin places him in the new frame at once, even between two decks.
    u.jump = u.vz = 0; u.roof = 0; u.prop = false
    if (plank >= 0) { u.rider.gang = gang; this.walkPlank(u, u.rider, s, 0, 0, true) }
    ;[u.x, u.y] = this.world(s, u.rider.x, u.rider.y); u.z = s.z + u.rider.z
    if (u.team !== s.team) { s.raided = 4; this.w.emit({ e: 'boarded', team: s.team, x: s.x, y: s.y, z: 2 }) }
    return true
  }
  /** one on foot in the player's hand comes aboard: up a gangplank from its foot, over the side from ground about the deck's height, or down onto it from a jump */
  tryHero(u: Unit) {
    const c = u.ctrl!, m = hyp(c.x, c.y)
    if (u.pushed < 0) { u.pushed = Math.min(0, u.pushed + DT); return }          // (just refused)
    let toward = false
    for (const s of this.w.ships) {
      if (s.dead || sq(s.x - u.x) + sq(s.y - u.y) > 625) continue
      let by = false
      for (const [i, p] of s.planks.entries()) {
        const g = s.plan.gates[p.gate], [gx, gy] = this.world(s, g[0], p.side * (g[1] - 0.4)), dx = gx - p.x, dy = gy - p.y, l = hyp(dx, dy) || 1, d = hyp(p.x - u.x, p.y - u.y)
        if (d < 2.5) by = true
        if (d < 1 && Math.abs(u.z + u.jump - p.z) < 1.2 && m > 0.2 && (c.x * dx + c.y * dy) / l / m > 0.5) { u.pushed = this.join(u, s, g[0], 0, i, Math.max(0, l - 0.01)) ? 0 : -2; return }
      }
      const [lx, ly] = this.local(s, u.x, u.y), [qx, qy] = deckClamp(s.plan, lx, ly, lx, ly), gap = hyp(lx - qx, ly - qy), dz = deckZ(s.plan, qx, qy) + s.z - u.z - u.jump
      if (u.jump > 0 && u.vz <= 0 && gap < 0.05 && dz > -0.6 && dz < 0.2) { if (this.join(u, s, qx, qy)) { u.jump = u.vz = 0; u.pushed = 0 } else u.pushed = -2; return }
      if (by || gap <= 0.005 || gap >= 3 || dz <= -1.5 || dz >= 0.9 || u.jump > 0 || m <= 0.2) continue
      const [ax, ay] = this.world(s, qx, qy)
      if ((c.x * (ax - u.x) + c.y * (ay - u.y)) / gap / m <= 0.6) continue
      toward = true
      if ((u.pushed += DT) < OVER) break
      u.pushed = 0
      if (!this.join(u, s, qx, qy)) u.pushed = -2
      return
    }
    if (!toward) u.pushed = 0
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
    for (const u of w.units) if (u.rider?.ship === s.id && !u.dead) { if (u.team === s.team && s.scuttled) { w.drown(u); continue } if (u.team !== s.team && s.planks.length) this.ashore(u, s); else { u.jump = 0; w.hurt(u, 1e6, by < 0 ? 1 - u.team : by === u.team ? 1 - u.team : by, 0) } }
    s.hp = 0; s.dead = w.time || 0.01; s.path = []; s.sailing = false; s.landed = false; s.planks = []; s.mend = 0; s.dock = s.out = null; s.speed = s.vx = s.vy = 0; s.ripple = [null, null]; s.landing = []
    w.emit({ e: 'sunk', team: s.team, x: s.x, y: s.y, z: 0, id: s.id }); if (by >= 0) this.say(s.team, `Your ${s.name} was sunk`, true)
  }
  /** let go: she goes down, and all aboard with her */
  scuttle(s: Ship) { if (s.dead) return; if (this.aboard(s).some((u) => u.kind === 'king')) { this.say(s.team, 'King David is aboard: put him ashore before the ship is dismissed', true); return } const n = this.aboard(s).filter((u) => u.team === s.team).length; s.scuttled = true; this.sink(s, -1); this.say(s.team, `${s.name} dismissed${n ? `: ${n} troop${n === 1 ? '' : 's'} lost with it` : ''}`) }

  // ---------------------------------------------------------------- the galleon's guns
  /** which broadside bears on a point (1 starboard, -1 port, 0 neither), and how far it is from the row of guns */
  private bears(s: Ship, x: number, y: number, r: number): number {
    const [a, b] = this.local(s, x, y), g = s.plan.guns, off = Math.abs(b) - g[0][1], al = Math.abs(a - clamp(a, g[0][0], g[5][0]))
    return off > 0.6 && hyp(al, off) <= r && al <= off * 1.19175 + 0.8 ? (b > 0 ? 1 : -1) : 0
  }
  private gunDist(s: Ship, x: number, y: number) { const [a, b] = this.local(s, x, y), g = s.plan.guns; return hyp(a - clamp(a, g[0][0], g[5][0]), Math.max(Math.abs(b) - g[0][1], 0)) }
  /** the point of a mark aimed at from a spot: a hull's nearest side, a castle's nearest standing corner, a building's wall */
  private aimFor(t: Mark, x: number, y: number): [number, number, number] {
    if ('plan' in t) { const p = this.aim(t, x, y); return [p[0], p[1], 1] }
    if ('r' in t) return [t.x, t.y, t.z + 0.4]
    const w = this.w
    if (t.kind === 'castle') { const c = w.nearCorner(t, x, y); if (c >= 0) { const p = w.cornerAt(t, c); return [p.x, p.y, t.z + 4.2] } }
    if (t.kind === 'mine') return [t.hx, t.hy, t.z + 1.5]
    const { hw, hd } = w.half(t), c = cos(t.yaw), n = sin(t.yaw), dx = x - t.cx, dy = y - t.cy, u = clamp(dx * c + dy * n, -hw, hw), v = clamp(-dx * n + dy * c, -hd, hd), X = t.cx + u * c - v * n, Y = t.cy + u * n + v * c, l = hyp(t.cx - X, t.cy - Y) || 1
    return [X + ((t.cx - X) / l) * 0.6, Y + ((t.cy - Y) / l) * 0.6, t.z + 2.6]
  }
  private seen(s: Ship, t: Mark) { return 'level' in t ? t.known[s.team] : 'plan' in t ? this.w.spots1(s.team, t.x, t.y) : this.w.sees(s.team, t) }
  /** what one broadside fires at: her ordered mark, else a foe's ship, else the nearest of troops and buildings */
  private findMark(s: Ship, side: number): Mark | null {
    const w = this.w, own = w.mark(s.mark)
    if (own) {
      const [x, y] = this.aimFor(own, s.x, s.y)
      if (this.bears(s, x, y, RANGE) === side) return own
      // (this side waits for it as she swings or closes in, rather than reloading as it comes to bear)
      if (s.pursue && this.local(s, x, y)[1] * side > 0 && this.dist(s, x, y) < RANGE * 1.15) return null
    }
    let best: Mark | null = null, bs = 1e9
    const take = (m: Mark, x: number, y: number, k: number) => { if (this.bears(s, x, y, RANGE) !== side) return; const d = this.gunDist(s, x, y) * k; if (d < bs && this.seen(s, m)) { bs = d; best = m } }
    for (const o of w.ships) if (o.team !== s.team && !o.dead) { const p = this.aim(o, s.x, s.y); take(o, p[0], p[1], 1) }
    if (best) return best
    for (const u of w.around(s.x, s.y, RANGE + 16, 1 - s.team)) take(u, u.x, u.y, 1)
    for (const b of w.buildings) if (b.team !== s.team && w.gapTo(b, s.x, s.y) < RANGE + 12) { const p = this.aimFor(b, s.x, s.y); take(b, p[0], p[1], 0.8) }
    return best
  }
  private guns(s: Ship) {
    const w = this.w
    for (let i = 0; i < 2; i++) {
      const side = i ? -1 : 1, q = s.ripple[i]
      s.reload[i] = Math.max(0, s.reload[i] - DT); s.lookT[i] -= DT
      if (q) {
        for (q.t -= DT; q.t <= 0 && q.gun >= 0; q.t += 0.16) this.fire(s, side, q.gun--, q)          // (from the bow aft)
        if (q.gun < 0) s.ripple[i] = null
        continue
      }
      if (s.reload[i] > 0 || s.lookT[i] > 0) continue
      s.lookT[i] = 0.4
      const m = this.findMark(s, side)
      if (!m) continue
      const [x, y] = this.aimFor(m, s.x, s.y)
      s.reload[i] = 6 + 6 * 0.16; s.ripple[i] = { gun: 5, t: 0, mark: m.id, x, y, troop: 'r' in m }
    }
    void w
  }
  private fire(s: Ship, side: number, gun: number, q: Ripple) {
    const w = this.w, g = s.plan.guns[gun], [x, y] = this.world(s, g[0], side * g[1]), z = s.plan.gunZ, t = w.mark(q.mark)
    let X = q.x, Y = q.y, Z = 0.6
    if (t && t.team !== s.team) {
      // each gun aims afresh, ahead of a mark that moves
      [X, Y, Z] = this.aimFor(t, x, y)
      const vx = 'level' in t ? 0 : t.vx, vy = 'level' in t ? 0 : t.vy
      if (hyp(vx, vy) > 0.2) { const f = hyp(X - x, Y - y) / 34, T = hyp(X + vx * f - x, Y + vy * f - y) / 34, l = hyp(vx * T, vy * T), k = l > 15 ? 15 / l : 1; X += vx * T * k; Y += vy * T * k }
      q.x = X; q.y = Y
    }
    const a = w.random() * 6.283, r = Math.sqrt(w.random()) * (q.troop ? 1.3 : 1.5)
    X += cos(a) * r; Y += sin(a) * r
    const d = hyp(X - x, Y - y)
    w.ball(s.team, x, y, z, X, Y, Z, Math.max(0.25, d / 34), 0.4 + 0.05 * d, s.id)
    w.emit({ e: 'cannon', x, y, z, id: s.id, yaw: atan2(Y - y, X - x) })
  }
  /** what a ball does where it comes down: a foe's hull, else every building of his by it and his troops in the blast */
  land1(team: number, x: number, y: number, z: number, from: number) {
    const w = this.w
    for (const o of w.ships) if (o.team !== team && !o.dead && this.dist(o, x, y) < 1.7) { this.hurt(o, 110, team); w.emit({ e: 'ball', x, y, z: 1, kind: 'wood' }); return }
    let struck = 0
    for (const b of [...w.buildings]) if (b.team !== team && w.gapTo(b, x, y) <= 1.8) { struck++; const c = w.nearCorner(b, x, y, 3); if (c >= 0) { w.hurtCorner(b, c, 100); w.touched(b, 0) } else w.hurtBuilding(b, 100, team, 0) }
    const g = w.map.stand(x, y), wet = w.map.water(x, y) > g + 0.3
    for (const u of w.around(x, y, 2.3, 1 - team)) if (Math.abs(u.z - z) < 3.5) { const d = hyp(u.x - x, u.y - y); w.hurt(u, 70 * (d < 0.9 ? 1 : 1 - ((d - 0.9) / 1.4) * 0.7), team, 0) }
    w.emit({ e: 'ball', x, y, z: struck ? z : wet ? w.map.water(x, y) : g, kind: struck ? 'wood' : wet ? 'water' : 'earth' })
    void from
  }
  /** she goes for her mark: to a stand within reach of it, then the nearer broadside round */
  private pursue(s: Ship) {
    const w = this.w, t = w.mark(s.mark)
    if (!t || t.team === s.team) { this.unmark(s); return }
    if (!s.pursue || s.dock || s.out) return
    const [x, y] = this.aimFor(t, s.x, s.y), d = this.dist(s, x, y), side = this.bears(s, x, y, RANGE), mx = 'level' in t ? t.cx : t.x, my = 'level' in t ? t.cy : t.y, S = this.sea
    s.planT += DT
    if (s.sailing) {
      if (d < RANGE * 0.8 || (side && d < RANGE * 0.9)) { this.finish(s); return }          // near enough: she heaves to
      if ('level' in t || s.planT <= 3 || hyp(mx - s.markX, my - s.markY) <= 12) return
    } else if (side && d <= RANGE) { s.plans = 0; return }
    else if (!s.landed && d <= RANGE * 0.98) {
      // in reach, off her beam: the nearer broadside round, or the other the other way if the shore is in the way of that
      const to = atan2(y - s.y, x - s.x), a = wrap(to - Math.PI / 2 - s.yaw), b = wrap(to + Math.PI / 2 - s.yaw), near = Math.abs(a) < Math.abs(b) ? a : b, far = near === a ? b : a, now = this.aground(s.plan, s.x, s.y, s.yaw)
      for (const v of s.swingWay && Math.sign(far) === s.swingWay ? [far, near] : [near, far]) {
        const yaw = s.yaw + clamp(v, -s.plan.pivot * DT, s.plan.pivot * DT)
        if (this.aground(s.plan, s.x, s.y, yaw) > now || !this.clear(s, s.x, s.y, yaw)) continue
        s.swingWay = Math.sign(v); s.yaw = wrap(yaw); return
      }
    }
    if (s.planT < 1.5) return
    const fail = () => { this.say(s.team, `The galleon cannot reach the ${this.markName(t)}: no open water within its guns' reach`, true); this.unmark(s) }
    if (++s.plans > 5) return fail()
    const p = this.findStand(s, t, mx, my)
    s.planT = 0
    if (!p) { if (d > RANGE) return fail(); s.plans--; s.holds = true; return }          // (in reach, only her swing is stopped: she holds where she lies)
    s.holds = false; s.markX = mx; s.markY = my; s.queue = []; s.patrol = null; s.detour = -1
    // (by the shore: she stops there and keeps her gangplank in, never landed by the foe's shore to be stormed)
    s.hold = p.close
    if (!this.leg(s, p.x, p.y, true)) { s.hold = false; fail() }
    void S
  }
  markName(t: Mark) { return 'r' in t ? t.r.name : t.name }
  /** water within reach of a mark, the nearest to her that she can sail to: first with room all round, last closer to the shore */
  private findStand(s: Ship, t: Mark, mx: number, my: number): { x: number; y: number; close: boolean } | null {
    const S = this.sea, w = this.w, off = (x: number, y: number) => ('plan' in t ? this.dist(t, x, y) : 'level' in t ? w.gapTo(t, x, y) : hyp(t.x - x, t.y - y))
    for (const [within, room] of [[RANGE * 0.8, 15], [RANGE * 0.95, 15], [RANGE * 0.9, 11]]) {
      const all: { x: number; y: number; d: number }[] = []
      for (let r = 9, k = 1; r <= within + 18; r += 3, k ^= 1) {
        const n = clamp(Math.ceil((6.2832 * r) / 6), 8, 48)
        for (let i = 0; i < n; i++) { const a = (6.2832 * (i + 0.5 * k)) / n, x = mx + cos(a) * r, y = my + sin(a) * r; if (S.isOpen(x, y) && S.roomAt(x, y) >= room && off(x, y) <= within) all.push({ x, y, d: hyp(x - s.x, y - s.y) }) }
      }
      all.sort((a, b) => a.d - b.d)
      for (const c of all.slice(0, 8)) { const p = S.nearestOpen(s.x, s.y, c.x, c.y, 3); if (p && hyp(p.x - c.x, p.y - c.y) < 3.6) return { x: c.x, y: c.y, close: room < 14 } }
    }
    return null
  }
  /** "Target: Watch Tower, 31 m: firing." (nothing without a mark) */
  describeMark(s: Ship): string {
    const t = this.w.mark(s.mark)
    if (!t) return ''
    const [x, y] = this.aimFor(t, s.x, s.y), d = this.dist(s, x, y)
    const what = this.bears(s, x, y, RANGE) ? 'firing' : !s.pursue ? 'fired on as it bears' : s.holds ? 'holds where it lies' : d > RANGE || s.sailing ? 'closing in' : 'bringing its guns round'
    return `Target: ${this.markName(t)}, ${Math.round(d)} m: ${what}.`
  }
  describeGuns(s: Ship): string {
    const one = (i: number) => (s.reload[i] > 0.05 ? `${Math.ceil(s.reload[i])} s` : 'ready')
    return `Guns: port ${one(1)}, starboard ${one(0)} (reach ${RANGE} m).`
  }

  // ---------------------------------------------------------------- the harbours
  harbour(team: number) { return this.harbours.find((h) => h.team === team) ?? null }
  /** metres from a point to a harbour: to its house or to its pier */
  harbourDist(h: Harbour, x: number, y: number) {
    const dx = x - h.x, dy = y - h.y, a = dx * h.ox + dy * h.oy, b = Math.abs(-dx * h.oy + dy * h.ox), pier = hyp(Math.max(-0.5 - a, 0, a - 13), Math.max(b - 4.5, 0))
    return h.hut ? Math.min(pier, hyp(Math.max(Math.abs(x - h.hut.x) - 5, 0), Math.max(Math.abs(y - h.hut.y) - 5, 0))) : pier
  }
  inHarbour(h: Harbour, s: Ship) { return this.harbourDist(h, s.x, s.y) <= 30 || (s.slip >= 0 && this.sea.slips[s.slip].team === h.team) }
  /** a side's ships lying in its harbour, the nearest first */
  moored(h: Harbour) { return this.w.ships.filter((s) => s.team === h.team && !s.dead && this.inHarbour(h, s)).sort((a, b) => hyp(a.x - h.x, a.y - h.y) - hyp(b.x - h.x, b.y - h.y) || a.id - b.id) }
  count(team: number) { return this.w.ships.filter((s) => s.team === team && !s.dead).length + (this.harbour(team)?.queue.length ?? 0) }
  canBuy(team: number, k: ShipKind): string | null {
    const h = this.harbour(team), p = SHIPS[k], R = this.w.realms[team]
    return !h || !p ? 'No harbour' : this.count(team) >= FLEET.max ? '7 ships: the most' : h.queue.length >= FLEET.queue ? 'Harbour busy' : R.gold < p.gold ? 'Not enough gold' : R.food < p.food ? 'Not enough food' : null
  }
  buy(team: number, k: ShipKind): string | null {
    const why = this.canBuy(team, k), h = this.harbour(team), p = SHIPS[k]
    if (why || !h) return why
    this.w.pay(team, p.gold, p.food); h.queue.push(k)
    // (built in turn: those before it count)
    let t = 0; for (let i = 0; i < h.queue.length; i++) t += SHIPS[h.queue[i]].time * (i ? 1 : Math.max(0, 1 - h.built))
    this.say(team, `${p.name} ordered: ready in ${Math.round(t)} s`)
    return null
  }
  unbuy(team: number, i: number) {
    const h = this.harbour(team), k = h?.queue[i]
    if (!h || !k) return
    const f = i === 0 && h.built > 0 ? FLEET.cancel : 1, R = this.w.realms[team], p = SHIPS[k], g = Math.round(p.gold * f), o = Math.round(p.food * f)
    R.gold = Math.max(R.gold, Math.min(R.goldCap, R.gold + g)); R.food = Math.max(R.food, Math.min(R.foodCap, R.food + o))
    h.queue.splice(i, 1); if (!i) { h.built = 0; h.retry = 0; h.full = false }
    this.say(team, `${p.name} cancelled: ${g} gold and ${o} wheat back`)
  }
  /** what is not paid for yet: a ship hit again while she is mended is paid for again */
  private lacks(s: Ship) { return s.plan.hp - s.hp - s.mend }
  mendCost(s: Ship) { const n = this.lacks(s); return n < 1 ? 0 : Math.max(FLEET.repairLeast, Math.ceil(n * FLEET.repairGold - 1e-6)) }
  canMend(s: Ship): string | null {
    const h = this.harbour(s.team)
    if (s.hp >= s.plan.hp - 0.5) return 'Hull whole'
    if (this.lacks(s) < 1) return 'Being repaired'
    if (!h || !this.inHarbour(h, s)) return 'Bring it to the harbour'
    return this.w.realms[s.team].gold < this.mendCost(s) ? 'Not enough gold' : null
  }
  mend(s: Ship) {
    if (s.dead || this.canMend(s)) return
    this.w.pay(s.team, this.mendCost(s), 0); s.mend = s.plan.hp - s.hp; this.w.emit({ e: 'mended', team: s.team, x: s.x, y: s.y, z: 0 })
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
    // (open water only off a shore without slips: else she waits for one)
    else if (!this.sea.slips.some((q) => { const b = this.sea.berth(q, p.stemX, p.hb); return hyp(b.x - h.x, b.y - h.y) < 60 })) for (let r = 0; r < 8 && !at; r++) for (let i = 0; i < Math.max(1, r * 6) && !at; i++) {
      const X = x + cos((i / (r * 6 || 1)) * 6.283) * r * 5, Y = y + sin((i / (r * 6 || 1)) * 6.283) * r * 5, yaw = atan2(h.oy, h.ox)
      if (this.sea.isOpen(X, Y) && this.sea.roomAt(X, Y) > 8 && !this.sea.inSlipZone(X, Y) && !this.aground(p, X, Y, yaw) && !this.w.ships.some((o) => !o.dead && this.gap(p, X, Y, yaw, o) < 3)) at = { x: X, y: Y, yaw }
    }
    if (!at) { h.retry = FLEET.retry; if (!h.full) { h.full = true; this.say(h.team, 'Harbour full. Move a boat out to sea to launch the next ship.', true) } return }
    h.queue.shift(); h.built = 0; h.retry = 0; h.full = false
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
      else { s.vx = s.vy = 0; s.speed = 0; this.apart(s); if (!s.landed && !s.apart && (w.tick + s.id) % 40 === 0) this.land(s) }
      if (s.landing.length && (w.tick + s.id) % 10 === 0) this.tickLanding(s)
      if (s.kind === 'galleon') { if (s.mark) this.pursue(s); this.guns(s) }
      if (s.mend > 0) {
        // (held under fire and away from her harbour: what is paid is kept for it)
        const h = this.harbour(s.team)
        if (s.hp >= s.plan.hp) s.mend = 0
        else if (h && w.time - s.hurtAt >= FLEET.calm && this.inHarbour(h, s)) { const a = Math.min(s.mend, FLEET.repair * DT, s.plan.hp - s.hp); s.hp += a; s.mend = s.hp >= s.plan.hp - 0.5 ? 0 : Math.max(0, s.mend - a); if (s.hp > s.plan.hp - 0.01) s.hp = s.plan.hp }
      }
    }
  }
}
