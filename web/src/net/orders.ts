// Everything a player can do to a battle, as plain messages. Every browser of a battle applies the same messages in the
// same step, so this and the simulation are all that must agree; nothing else may touch the world.
import { cos, hyp, sin } from '../core/det.ts'
import { BUILDINGS, TROOPS, type BuildingKind, type Stance, type UnitKind } from '../core/rules.ts'
import { SHIPS, type ShipKind } from '../core/ships.ts'
import { World, type Building, type Unit } from '../sim/world.ts'

export type Cmd =
  | { c: 'move'; u: number[]; x: number; y: number; a?: 1; q?: 1; f?: number }
  | { c: 'attack' | 'build'; u: number[]; id: number; q?: 1 }
  | { c: 'patrol'; u: number[]; x: number; y: number }
  | { c: 'stop' | 'free' | 'dismiss'; u: number[] }
  | { c: 'stance'; u: number[]; s: Stance }
  | { c: 'place'; k: BuildingKind; x: number; y: number; r: number; u: number[] }
  | { c: 'claim'; i: number; u: number[] }
  | { c: 'upgrade' | 'demolish'; b: number }
  | { c: 'train'; b: number; k: UnitKind } | { c: 'untrain'; b: number; i: number }
  | { c: 'rally'; b: number; x: number; y: number }
  | { c: 'hero'; id: number; x: number; y: number; r: 0 | 1; h: 0 | 1; a: number; d?: number; b?: 0 | 1; k?: number } | { c: 'jump'; id: number }
  | { c: 'follow'; id: number; u: number[] }
  | { c: 'board' | 'storm'; u: number[]; s: number }
  | { c: 'unload'; s: number; x?: number; y?: number }
  | { c: 'sail'; s: number[]; x: number; y: number; q?: 1 } | { c: 'cruise'; s: number[]; x: number; y: number; q?: 1 }
  | { c: 'halt'; s: number[] } | { c: 'broadside'; s: number[]; id: number }
  | { c: 'launch'; k: ShipKind } | { c: 'unlaunch'; i: number } | { c: 'mend' | 'scuttle'; s: number }
  | { c: 'mount'; u: number[]; id: number } | { c: 'dismount'; u: number[] } | { c: 'ride'; id: number; s: 0 | 1 } | { c: 'pray'; id: number }
  | { c: 'yield' } | { c: 'away' }
const num = (...v: unknown[]) => v.every((x) => typeof x === 'number' && Number.isFinite(x) && Math.abs(x) < 1e6)
const STANCES: Stance[] = ['aggressive', 'defensive', 'hold']

export class Orders {
  private w: World
  /** hero -> who walks behind him */
  private trail = new Map<number, Set<number>>()
  /** hero -> the player who has him in hand */
  readonly hands = new Map<number, number>()
  constructor(w: World) { this.w = w }

  private own(team: number, ids: unknown): Unit[] { if (!Array.isArray(ids)) return []; const out = new Set<Unit>(); for (const i of ids.slice(0, 500)) { const u = this.w.unit(i as number); if (u && u.team === team) out.add(u) } return [...out] }
  private site(team: number, id: number): Building | null { const b = this.w.building(id); return b && b.team === team ? b : null }

  apply(team: number, player: number, m: Cmd): void {
    const w = this.w
    if (w.over >= 0) return
    // (a hero in someone's hand hears no orders)
    const us = 'u' in m ? this.own(team, m.u).filter((u) => m.c === 'free' || m.c === 'dismount' || (!u.ctrl && !u.rider && !u.under && !u.praying)) : []
    if (m.c !== 'follow' && m.c !== 'stance') for (const t of this.trail.values()) for (const u of us) t.delete(u.id)
    switch (m.c) {
      case 'move': if (num(m.x, m.y) && us.length) w.move(us, m.x, m.y, !!m.a, !!m.q, num(m.f) ? m.f : undefined); break
      case 'attack': { const t = w.mark(m.id); if (t && t.team !== team) w.attack(us, m.id, !!m.q); break }
      case 'build': if (this.site(team, m.id)) w.build(us, m.id, !!m.q); break
      case 'patrol': if (num(m.x, m.y)) w.patrol(us, m.x, m.y); break
      case 'stop': w.stop(us); break
      case 'dismiss': for (const u of us) if (u.kind !== 'king') w.hurt(u, 1e6, 1 - team, 0); break
      case 'free': for (const u of us) if (this.hands.get(u.id) === player) { u.ctrl = null; this.hands.delete(u.id) } break
      case 'stance': if (STANCES.includes(m.s)) for (const u of us) { u.stance = m.s; u.homeX = u.x; u.homeY = u.y } break
      case 'place': if (num(m.x, m.y, m.r) && BUILDINGS[m.k]?.group) w.place(team, m.k, m.x, m.y, m.r, us); break
      case 'claim': if (w.map.meta.mines[m.i]) w.claim(team, m.i, us); break
      case 'upgrade': { const b = this.site(team, m.b); if (b) w.upgrade(b); break }
      case 'demolish': { const b = this.site(team, m.b); if (b && b.kind !== 'castle') w.demolish(b); break }
      case 'train': { const b = this.site(team, m.b); if (b && TROOPS[m.k]) w.train(b, m.k); break }
      case 'untrain': { const b = this.site(team, m.b); if (b && num(m.i)) w.untrain(b, m.i | 0); break }
      case 'rally': { const b = this.site(team, m.b); if (b && num(m.x, m.y)) b.rally = { x: m.x, y: m.y }; break }
      case 'hero': {
        const u = w.unit(m.id), by = u && this.hands.get(u.id)
        if (!u || u.team !== team || (!u.r.hero && !(u.fly && !u.under)) || u.praying || !num(m.x, m.y, m.a) || (by !== undefined && by !== player)) break
        if (!u.ctrl) { if (!u.rider) w.give(u, { t: 'idle' }); this.hands.set(u.id, player) }
        const l = hyp(m.x, m.y), k = l > 1 ? 1 / l : 1
        u.ctrl = { x: m.x * k, y: m.y * k, run: !!m.r, hit: !!m.h, alt: !!m.b, yaw: m.a, far: num(m.d) ? m.d! : 36, k: num(m.k) ? m.k! & 3 : 0 }; break
      }
      case 'jump': { const u = w.unit(m.id); if (!u?.ctrl || this.hands.get(u.id) !== player) break; if (u.on || u.fly) w.mounts.tap(u); else if (u.jump <= 0) u.vz = 6.16; break }
      case 'follow': { const h = w.unit(m.id); if (h && h.team === team && h.r.hero) this.trail.set(h.id, new Set(us.filter((u) => u !== h && !u.r.mount).map((u) => u.id))); break }
      case 'board': { const s = w.ship(m.s); if (s && s.team === team && us.length) w.fleet.board(us, s); break }
      case 'storm': { const s = w.ship(m.s); if (s && s.team !== team && us.length) w.fleet.storm(us, s); break }
      case 'unload': { const s = w.ship(m.s); if (s && s.team === team) { if (num(m.x, m.y)) w.fleet.unload(s, m.x, m.y); else w.fleet.unload(s) } break }
      case 'sail': if (num(m.x, m.y)) w.fleet.sailAll(w.fleet.own(team, m.s), m.x, m.y, !!m.q); break
      case 'cruise': if (num(m.x, m.y)) for (const s of w.fleet.own(team, m.s)) w.fleet.patrol(s, m.x, m.y, !!m.q); break
      case 'halt': for (const s of w.fleet.own(team, m.s)) w.fleet.halt(s); break
      case 'broadside': for (const s of w.fleet.own(team, m.s)) w.fleet.strike(s, m.id); break
      case 'launch': if (SHIPS[m.k]) w.fleet.buy(team, m.k); break
      case 'unlaunch': if (num(m.i)) w.fleet.unbuy(team, m.i | 0); break
      case 'mend': { const s = w.ship(m.s); if (s && s.team === team) w.fleet.mend(s); break }
      case 'scuttle': { const s = w.ship(m.s); if (s && s.team === team) w.fleet.scuttle(s); break }
      case 'mount': { const t = w.unit(m.id); if (t?.r.mount && us.length) w.mounts.order(us, t); break }
      case 'dismount': for (const u of us) if (u.on && (!u.ctrl || this.hands.get(u.id) === player)) w.mounts.down(u); break
      case 'ride': { const u = w.unit(m.id); if (u?.ctrl && u.team === team && this.hands.get(u.id) === player) w.mounts.interact(u, !!m.s); break }
      case 'pray': { const u = w.unit(m.id); if (u && u.team === team && !u.rider && !u.praying && (!u.ctrl || this.hands.get(u.id) === player)) { if (u.ctrl) { u.ctrl = null; this.hands.delete(u.id) } w.mounts.sendToPray(u) } break }
      case 'yield': w.yield(team); break
      case 'away': this.drop(player); break
    }
  }
  /** a player went away: his hero is his own man again */
  drop(player: number) { for (const [id, p] of this.hands) if (p === player) { const u = this.w.unit(id); if (u) u.ctrl = null; this.hands.delete(id) } }

  /** each step, before the world's own: those who follow a hero keep up with him */
  step() {
    const w = this.w
    for (const id of this.hands.keys()) if (!w.unit(id)) this.hands.delete(id)
    if (w.tick % 16) return
    for (const [id, set] of this.trail) {
      const k = w.unit(id)
      if (!k) { this.trail.delete(id); continue }
      const us: Unit[] = []
      for (const i of set) { const u = w.unit(i); if (!u) set.delete(i); else if (!w.unit(u.target) && !u.rider) us.push(u) }
      if (!us.length) continue
      const bx = k.x - cos(k.yaw) * 4, by = k.y - sin(k.yaw) * 4, far = new Set(us.filter((u) => hyp(u.x - bx, u.y - by) > 5 + Math.sqrt(us.length)))
      if (far.size) for (const s of w.spots(us, bx, by, k.yaw)) if (far.has(s.u)) w.give(s.u, { t: 'amove', x: s.x, y: s.y, f: w.fieldTo(bx, by), run: true })
    }
  }
}

const F = new Float64Array(1), I = new Uint32Array(F.buffer)
/** one number for the whole state: two browsers that differ in it have parted ways */
export function sum(w: World): number {
  let h = 2166136261
  const f = (x: number) => { F[0] = x; h = Math.imul(h ^ I[0], 16777619); h = Math.imul(h ^ I[1], 16777619) }
  f(w.tick); for (const u of w.units) { f(u.id); f(u.x); f(u.y); f(u.hp); f(u.yaw); f(u.on); if (u.fly) { f(u.z); f(u.fly.vz); f(u.fly.flaps) } }
  for (const b of w.buildings) { f(b.id); f(b.hp); f(b.built); f(b.level) }
  for (const s of w.ships) { f(s.id); f(s.team); f(s.x); f(s.y); f(s.yaw); f(s.hp); for (const i of s.seats) f(i) }
  for (const a of w.mounts.altar) { f(a.wait); f(a.hero); f(a.deaths) }
  for (const r of w.realms) { f(r.gold); f(r.food) }
  return h >>> 0
}
