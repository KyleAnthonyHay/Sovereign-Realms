// Everything a player can do to a battle, as plain messages. Every browser of a battle applies the same messages in the
// same step, so this and the simulation are all that must agree; nothing else may touch the world.
import { playable } from '../sim/hands.ts'
import { validView, type BowView } from '../sim/arrow.ts'
import { hyp } from '../core/det.ts'
import { BUILDINGS, TROOPS, type BuildingKind, type Stance, type UnitKind } from '../core/rules.ts'
import { SHIPS, type ShipKind } from '../core/ships.ts'
import type { Shape } from '../sim/command.ts'
import { dev, type DevTool } from '../sim/dev.ts'
import { World, type Building, type Unit } from '../sim/world.ts'

export type Cmd = Act & { t?: 0 | 1 }          // (t: the side it is given for, with the DEV tools' control of the foe)
export type Act =
  // (s: the formation; l: each at his own speed; w: at a walk)
  | { c: 'move'; u: number[]; x: number; y: number; a?: 1; q?: 1; f?: number; s?: Shape; l?: 1; w?: 1 }
  // (k: the played hero who sends them: they fall in behind him again afterwards; g: at the archers on that tower, not at its walls)
  | { c: 'attack' | 'build'; u: number[]; id: number; q?: 1; s?: Shape; l?: 1; k?: number; g?: 1 }
  // (at a practice dummy: the i-th in the yard of the Barracks b, whoever owns it)
  | { c: 'dummy'; u: number[]; b: number; i: number }
  | { c: 'patrol'; u: number[]; p: [number, number][]; s?: Shape }
  | { c: 'fell'; u: number[]; i: number; q?: 1 } | { c: 'form'; u: number[]; s: Shape } | { c: 'guard'; u: number[]; id: number; n?: number } | { c: 'roam'; u: number[] } | { c: 'ground'; u: number[]; x: number; y: number }
  | { c: 'aim'; b: number; x?: number; y?: number; id?: number } | { c: 'corners' | 'unrally'; b: number } | { c: 'feed'; b: number; n: number }
  | { c: 'stop' | 'free' | 'dismiss' | 'unqueue'; u: number[] }
  | { c: 'stance'; u: number[]; s: Stance }
  | { c: 'place'; k: BuildingKind; x: number; y: number; r: number; u: number[]; q?: 1 }
  | { c: 'claim'; i: number; u: number[]; q?: 1 }
  // platoons 1 to 6 (0: none): who is in one (m: these and nobody else), who leads, whose flag the recruits go to, its formation and stance, its pace; a played hero calls his own or lets them go
  | { c: 'platoon'; u: number[]; n: number; m?: 1 } | { c: 'lead'; id: number } | { c: 'flag' | 'disband'; n: number } | { c: 'pform'; n: number; s: Shape } | { c: 'pstance'; n: number; s: Stance }
  | { c: 'pace'; u: number[]; n: number; on: 0 | 1 } | { c: 'call'; id: number; u: number[]; on: 0 | 1 }
  | { c: 'upgrade' | 'demolish' | 'turn'; b: number } | { c: 'auto'; b: number; k?: UnitKind } | { c: 'repair'; u: number[] } | { c: 'door'; id: number }
  | { c: 'train'; b: number; k: UnitKind; n?: number } | { c: 'untrain'; b: number; i: number }
  | { c: 'rally'; b: number; x: number; y: number }
  | { c: 'hero'; id: number; x: number; y: number; r: 0 | 1; h: 0 | 1; a: number; d?: number; b?: 0 | 1; k?: number; g?: 1; e?: 1; v?: BowView; p?: [number, number, number] } | { c: 'jump' | 'draw'; id: number } | { c: 'lower'; id: number; locked?: 1 }
  | { c: 'follow'; id: number; u: number[]; s?: Shape } | { c: 'unfollow'; id: number }
  | { c: 'board' | 'storm'; u: number[]; s: number }
  | { c: 'unload'; s: number; x?: number; y?: number }
  | { c: 'sail'; s: number[]; x: number; y: number; q?: 1 } | { c: 'cruise'; s: number[]; x: number; y: number; q?: 1 }
  | { c: 'dock'; s: number } | { c: 'halt'; s: number[] } | { c: 'broadside'; s: number[]; id: number }
  | { c: 'launch'; k: ShipKind } | { c: 'unlaunch'; i: number } | { c: 'mend' | 'scuttle'; s: number }
  | { c: 'mount'; u: number[]; id: number } | { c: 'dismount'; u: number[] } | { c: 'ride'; id: number; s: 0 | 1 } | { c: 'pray'; id: number; at?: 1 }
  | { c: 'dev'; k: DevTool | 'on' | 'off'; u: number[]; v?: number[] } | { c: 'yield' } | { c: 'away' }
const num = (...v: unknown[]) => v.every((x) => typeof x === 'number' && Number.isFinite(x) && Math.abs(x) < 1e6)
const STANCES: Stance[] = ['aggressive', 'defensive', 'hold']
/** orders that send troops somewhere: a part of a platoon that gets one is apart from the rest on purpose */
const SENDS = new Set(['move', 'attack', 'dummy', 'build', 'patrol', 'fell', 'guard', 'roam', 'ground', 'stop', 'board', 'storm', 'mount'])

export class Orders {
  private w: World
  /** hero -> the player who has him in hand */
  readonly hands = new Map<number, number>()
  /** whom each player who went away had in hand: he comes back to that one (AVLGameMode::RestartPlayer) */
  readonly was = new Map<number, number>()
  /** may the DEV tools be used: alone, or in a room set up for them (there by its host only, for both sides at once) */
  dev = false; host = -1
  constructor(w: World) { this.w = w }

  private own(team: number, ids: unknown): Unit[] { if (!Array.isArray(ids)) return []; const out = new Set<Unit>(); for (const i of ids.slice(0, 500)) { const u = this.w.unit(i as number); if (u && u.team === team) out.add(u) } return [...out] }
  private site(team: number, id: number): Building | null { const b = this.w.building(id); return b && b.team === team ? b : null }

  apply(team: number, player: number, m: Cmd): void {
    const w = this.w
    if (this.dev && (this.host < 0 || player === this.host) && (m.t === 0 || m.t === 1)) team = m.t
    // (a hero in someone's hand hears no orders)
    const us = 'u' in m ? this.own(team, m.u).filter((u) => m.c === 'free' || m.c === 'dismount' || (!u.ctrl && !u.rider && !u.under && !u.praying)) : []
    // (what refused an order that a player's own browser had let pass)
    const said = (r: unknown) => { if (typeof r === 'string') w.emit({ e: 'note', team, text: r, bad: true }) }
    const shape = ('s' in m && Number.isInteger(m.s) && (m.s as number) >= 0 && (m.s as number) <= 5 ? m.s : 0) as Shape
    // (those at sea cannot be sent anywhere)
    if ((m.c === 'move' || m.c === 'attack' || m.c === 'patrol') && this.own(team, m.u).some((u) => u.rider?.st === 'seat' && !u.ctrl && !w.ship(u.rider.ship)?.landed)) w.emit({ e: 'note', team, text: 'They are aboard the ship at sea: bring it to a quay or a shore to land them', bad: true })
    const slot = 'n' in m && Number.isInteger(m.n) && m.n! >= 0 && m.n! <= 6 ? m.n! : -1, P = w.platoons
    if (SENDS.has(m.c) || m.c === 'follow') P.ordered(us, m.c === 'follow')
    switch (m.c) {
      case 'move': if (num(m.x, m.y) && us.length) w.move(us, m.x, m.y, !!m.a, !!m.q, num(m.f) ? m.f : undefined, shape, !m.l, !!m.w); break
      case 'attack': { const t = w.mark(m.id); if (!t || t.team === team) break; const h = num(m.k) ? w.unit(m.k!) : null; w.attack(us, m.id, !!m.q, shape, !m.l, m.g && 'level' in t && t.guards.length ? { top: true } : {}); if (h?.ctrl && h.team === team && !m.q) w.command.rejoin(us, m.id, h.id); break }
      case 'dummy': if (num(m.b, m.i)) w.practice.send(us, m.b, m.i); break
      // (Builders sent to a castle with hurt corners: their mending is paid for)
      case 'build': { const b = this.site(team, m.id); if (!b) break; if (us.some((u) => u.kind === 'builder') && w.cornerCost(b)) w.payCorners(b); w.build(us, m.id, !!m.q); break }
      case 'patrol': if (Array.isArray(m.p) && m.p.length && m.p.length <= 24 && m.p.every((p) => Array.isArray(p) && num(p[0], p[1]))) w.command.patrol(us, m.p.map((p) => [p[0], p[1]]), shape); break
      case 'fell': if (Number.isInteger(m.i) && w.works.thing(m.i)) { const b = us.filter((u) => u.kind === 'builder'); if (!m.q) w.command.clear(b); for (const u of b) w.give(u, { t: 'fell', i: m.i }, !!m.q) } break
      case 'form': w.command.formUp(us, shape, this.own(team, m.u).find((u) => u.ctrl && u.r.hero) ?? null); break
      case 'guard': { if (slot > 0) { const g = us.filter((u) => u.platoon !== slot), t = P.ward(team, slot, null); if (t) w.command.guard(g, t.id, slot); break } const t = w.mark(m.id); if (t && t.team === team) w.command.guard(us, m.id); break }
      case 'roam': w.command.roam(us); break
      case 'ground': if (num(m.x, m.y)) w.command.bombard(us, m.x, m.y); break
      case 'aim': { const b = this.site(team, m.b); if (b) w.aimBuilding(b, num(m.x, m.y) ? { x: m.x!, y: m.y!, on: num(m.id) ? m.id! : 0 } : null); break }
      case 'corners': { const b = this.site(team, m.b); if (b?.kind === 'castle') w.payCorners(b); break }
      case 'unrally': { const b = this.site(team, m.b); if (b) b.rally = null; break }
      case 'feed': { const b = this.site(team, m.b); if (b && num(m.n)) b.feed = Math.max(0, Math.min(9, m.n | 0)); break }
      case 'stop': w.stop(us); break
      case 'unqueue': for (const u of us) if (u.kind === 'builder') u.queue.length = 0; break
      case 'platoon': if (slot >= 0) P.join(this.own(team, m.u), slot, !!m.m); break
      case 'lead': { const u = w.unit(m.id); if (u?.team === team) P.lead(u); break }
      case 'flag': if (slot >= 0) P.setFlag(team, slot); break
      case 'disband': P.disband(team, slot); break
      case 'pform': P.setShape(team, slot, shape); break
      case 'pstance': if (STANCES.includes(m.s)) P.setStance(team, slot, m.s); break
      case 'pace': if (slot > 0) P.of[team][slot].together = !!m.on; w.command.setPace(us, !!m.on); break
      case 'call': { const h = w.unit(m.id); if (h && h.team === team && h.r.hero && h.kind !== 'spy') P.call(h, us, !!m.on); break }
      case 'dismiss': for (const u of us) w.dismiss(u); break
      case 'free': for (const u of us) if (this.hands.get(u.id) === player) { w.hands.free(u); this.hands.delete(u.id) } break
      case 'stance': if (STANCES.includes(m.s)) for (const u of us) { u.stance = m.s; u.homeX = u.x; u.homeY = u.y } break
      case 'place': if (num(m.x, m.y, m.r) && BUILDINGS[m.k]?.group) said(w.place(team, m.k, m.x, m.y, m.r, us, !!m.q)); break
      case 'claim': if (w.map.meta.mines[m.i]) said(w.claim(team, m.i, us, !!m.q)); break
      case 'upgrade': { const b = this.site(team, m.b); if (b) w.upgrade(b); break }
      case 'demolish': { const b = this.site(team, m.b); if (b && b.kind !== 'castle') w.demolish(b); break }
      case 'turn': { const b = this.site(team, m.b); if (b) said(w.works.turn(b)); break }
      case 'auto': { const b = this.site(team, m.b); if (b) w.works.setAuto(b, m.k && TROOPS[m.k] ? m.k : null); break }
      case 'repair': w.works.repair(us); break
      // (the door of either Temple, by the one he has in hand)
      case 'door': { const u = w.unit(m.id); if (u?.ctrl && u.team === team && this.hands.get(u.id) === player) w.temples.touch(u); break }
      case 'train': { const b = this.site(team, m.b); if (b && TROOPS[m.k] && BUILDINGS[b.kind].trains?.includes(m.k)) for (let i = Math.min(10, num(m.n) ? Math.max(1, m.n! | 0) : 1); i > 0; i--) if (w.train(b, m.k)) break; break }
      case 'untrain': { const b = this.site(team, m.b); if (b && num(m.i)) w.untrain(b, m.i | 0); break }
      case 'rally': { const b = this.site(team, m.b); if (b && num(m.x, m.y)) b.rally = { x: m.x, y: m.y }; break }
      case 'hero': {
        const u = w.unit(m.id), by = u && this.hands.get(u.id)
        if (!u || u.team !== team || !playable(u) || u.praying || !num(m.x, m.y, m.a) || (by !== undefined && by !== player)) break
        const l = hyp(m.x, m.y), k = l > 1 ? 1 / l : 1
        if (!u.rider && (!u.ctrl || l > 0.2)) {
          const walking = u.order.t === 'move' || u.order.t === 'amove' || w.command.chainOf(u) || w.command.patrolOf(u)
          if (walking ? l > 0.2 : !u.ctrl) w.stop([u])
        }
        if (!u.ctrl) { this.hands.set(u.id, player); w.hands.take(u) }
        u.ctrl = { x: m.x * k, y: m.y * k, run: !!m.r, hit: !!m.h, alt: !!m.b, yaw: m.a, far: num(m.d) ? m.d! : 36, k: num(m.k) ? m.k! & 3 : 0, look: !!m.g, eyes: !!m.e, view: m.e && u.r.ranged && m.v && validView(m.v) ? [...m.v] : undefined, aim: Array.isArray(m.p) && m.p.length === 3 && num(...m.p) && hyp(m.p[0] - u.x, m.p[1] - u.y, m.p[2] - u.z) < 900 ? [m.p[0], m.p[1], m.p[2]] : null }; break
      }
      case 'jump': { const u = w.unit(m.id); if (u?.ctrl && this.hands.get(u.id) === player) w.hands.jump(u); break }
      case 'draw': case 'lower': { const u = w.unit(m.id); if (u?.ctrl && this.hands.get(u.id) === player) { if (m.c === 'lower') w.hands.lower(u, !!m.locked); else w.hands.draw(u) } break }
      case 'follow': { const h = w.unit(m.id); if (h && h.team === team && !h.r.mount) { w.command.follow(us, h.id, shape); if (h.platoon && us.some((u) => u.platoon === h.platoon)) P.lead(h) } break }
      case 'unfollow': { const h = w.unit(m.id); if (h?.team === team) w.command.unfollow(h.id); break }
      case 'board': { const s = w.ship(m.s); if (s && s.team === team && us.length) w.fleet.board(us, s); break }
      case 'storm': { const s = w.ship(m.s); if (s && us.length) w.fleet.storm(us, s); break }
      case 'unload': { const s = w.ship(m.s); if (s && s.team === team) { if (num(m.x, m.y)) w.fleet.unload(s, m.x, m.y); else w.fleet.unload(s) } break }
      case 'sail': if (num(m.x, m.y)) w.fleet.sailAll(w.fleet.own(team, m.s), m.x, m.y, !!m.q); break
      case 'cruise': if (num(m.x, m.y)) w.fleet.patrolAll(w.fleet.own(team, m.s), m.x, m.y, !!m.q); break
      case 'dock': { const s = w.ship(m.s); if (s && s.team === team) w.fleet.dock(s); break }
      case 'halt': for (const s of w.fleet.own(team, m.s)) w.fleet.halt(s); break
      case 'broadside': for (const s of w.fleet.own(team, m.s)) w.fleet.strike(s, m.id); break
      case 'launch': if (SHIPS[m.k]) w.fleet.buy(team, m.k); break
      case 'unlaunch': if (num(m.i)) w.fleet.unbuy(team, m.i | 0); break
      case 'mend': { const s = w.ship(m.s); if (s && s.team === team) w.fleet.mend(s); break }
      case 'scuttle': { const s = w.ship(m.s); if (s && s.team === team) w.fleet.scuttle(s); break }
      case 'mount': { const t = w.unit(m.id); if (t?.r.mount && us.length) w.mounts.order(us, t); break }
      case 'dismount': for (const u of us) if (u.on && (!u.ctrl || this.hands.get(u.id) === player)) w.mounts.down(u); break
      case 'ride': { const u = w.unit(m.id); if (u?.ctrl && u.team === team && this.hands.get(u.id) === player) w.mounts.interact(u, !!m.s); break }
      case 'pray': { const u = w.unit(m.id); if (u && u.team === team && !u.rider && !u.praying && (!u.ctrl || this.hands.get(u.id) === player)) { const near = !!m.at && w.temples.byAltar(u); if (u.ctrl) { w.hands.free(u); this.hands.delete(u.id) } if (near) { w.stop([u]); w.mounts.begin(u) } else w.mounts.sendToPray(u) } break }
      // (a room's host may turn the tools on and off while the battle runs)
      case 'dev':
        if (this.host >= 0 && player !== this.host) break
        if (m.k === 'on' || m.k === 'off') { if (this.host < 0 || this.dev === (m.k === 'on')) break; this.dev = m.k === 'on'; if (!this.dev) w.cheat = null; for (let t = 0; t < 2; t++) w.emit({ e: 'note', team: t, text: this.dev ? 'Host enabled Dev Mode. F10 opens the panel.' : 'Host disabled Dev Mode.' }) } else if (this.dev) { if (m.k === 'sky') { if (Array.isArray(m.v) && m.v.length === 3 && num(...m.v)) w.emit({ e: 'sky', n: m.v }) } else dev(w, team, m.k, this.own(team, m.u), this.host >= 0) }
        break
      case 'yield': w.yield(team); break
      case 'away': this.drop(player); break
    }
  }
  /** a player went away: his hero is his own man again */
  drop(player: number) { for (const [id, p] of this.hands) if (p === player) { const u = this.w.unit(id); if (u) { this.w.hands.free(u); this.was.set(player, id) } this.hands.delete(id) } }

  /** each step, before the world's own */
  step() { for (const id of this.hands.keys()) if (!this.w.unit(id)) this.hands.delete(id) }
}

const F = new Float64Array(1), I = new Uint32Array(F.buffer)
/** one number for the whole state: two browsers that differ in it have parted ways */
export function sum(w: World): number {
  let h = 2166136261
  const f = (x: number) => { F[0] = x; h = Math.imul(h ^ I[0], 16777619); h = Math.imul(h ^ I[1], 16777619) }
  f(w.tick); for (const u of w.units) { f(u.id); f(u.x); f(u.y); f(u.hp); f(u.yaw); f(u.on); f(u.pace); f(u.target); f(u.moveTarget); f(u.platoon); f(u.place); f(u.jump); f(u.walks); if (u.spot) f(u.spot.x); if (u.ride) f(u.ride.x); if (u.aside) f(u.aside.t); if (u.hand) { f(u.hand.cut); f(u.hand.guard); f(u.hand.drawn); f(u.hand.face); f(u.swing) } if (u.fly) { f(u.z); f(u.fly.vz); f(u.fly.flaps) } }
  for (const b of w.buildings) { f(b.id); f(b.hp); f(b.built); f(b.level); f(b.yaw); f(b.queue.length); f(b.auto ? 1 : 0); for (const c of b.corners) f(c.hp); for (const g of b.guards) f(g.hp) }
  w.command.sum(f); w.platoons.sum(f); w.siege.sum(f)
  for (const s of w.ships) { f(s.id); f(s.team); f(s.x); f(s.y); f(s.yaw); f(s.hp); f(s.speed); f(s.reload[0]); f(s.reload[1]); for (const i of s.seats) f(i) }
  for (const a of w.mounts.altar) { f(a.wait); f(a.hero); f(a.deaths) }
  for (const g of w.temples.gates) f(g.travel)
  for (const r of w.realms) { f(r.gold); f(r.food) }
  f(w.falls.length)
  return h >>> 0
}
