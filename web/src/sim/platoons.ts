// Platoons, after VLCommand.cpp and UVLBattle::TickCohesion: six a side, each with a leader, one formation and one stance;
// those who lead a played hero's platoon, the recruits' flag, and how a platoon keeps together.
import { hyp, sq } from '../core/det.ts'
import type { Stance } from '../core/rules.ts'
import type { Shape } from './command.ts'
import type { Unit, World } from './world.ts'

export const PLATOONS = 6
/** the recruits' flag calls no more than this many together */
const FULL = 24
const BODY = 15, NEAR = 20, APART = 30, FAR = 50
export interface Platoon { leader: number; shape: Shape; stance: Stance; together: boolean; had: number }
interface Bond { n: number; apart: boolean; sent: boolean; at: number; x: number; y: number }

export class Platoons {
  private w: World
  readonly of: [Platoon[], Platoon[]]
  /** the platoon whose flag the recruits go to (0: none) */
  readonly flag: [number, number] = [0, 0]
  /** the platoon the King and Jonathan fell from */
  private fell: [number, number][] = [[0, 0], [0, 0]]
  /** heroes whose player has told his platoon to stay: side * 2 + 1 for Jonathan */
  private held = new Set<number>()
  private bonds = new Map<number, Bond>()
  /** those the player sent somewhere himself: the played hero does not call them back until they follow again */
  private away = new Set<number>()
  constructor(w: World) { this.w = w; const make = () => Array.from({ length: PLATOONS + 1 }, (): Platoon => ({ leader: 0, shape: 0, stance: 'aggressive', together: true, had: 0 })); this.of = [make(), make()] }

  private hero(u: Unit) { return u.kind === 'king' || u.kind === 'jonathan' }
  members(team: number, n: number) { const out: Unit[] = []; if (n > 0) for (const u of this.w.units) if (u.platoon === n && u.team === team && !u.dead) out.push(u); return out }
  leader(team: number, n: number): Unit | null { const l = this.w.unit(this.of[team][n]?.leader ?? 0); return l && l.team === team && l.platoon === n ? l : null }
  /** the first of these who leads a platoon */
  leaderOf(us: Unit[]) { return us.find((u) => this.leads(u)) ?? null }
  leads(u: Unit) { return u.platoon > 0 && u.platoon <= PLATOONS && this.of[u.team][u.platoon].leader === u.id }
  /** the platoon these all belong to, or 0 */
  common(us: Unit[]) { const n = us[0]?.platoon ?? 0; return n > 0 && us.every((u) => u.platoon === n) ? n : 0 }
  shapeOf(us: Unit[]): Shape { const n = this.common(us); return n ? this.of[us[0].team][n].shape : 0 }
  isHeld(u: Unit) { return this.held.has(u.team * 2 + +(u.kind === 'jonathan')) }
  /** the King leads whatever platoon he is in, Jonathan his unless the King is there; a played Jonathan also then */
  private heroIn(l: Unit[]) { const k = l.find((u) => u.kind === 'king') ?? null, j = l.find((u) => u.kind === 'jonathan') ?? null; return k && j?.ctrl ? j : k ?? j }
  private pick(l: Unit[]) { return (l.find((u) => u.kind === 'king') ?? l.find((u) => u.kind === 'jonathan') ?? l.filter((u) => u.kind !== 'builder').sort((a, b) => a.id - b.id)[0] ?? l[0])?.id ?? 0 }

  // ---------------------------------------------------------------- what a player does with them
  /** they join platoon n (0: none); make: it is these and nobody else */
  join(us: Unit[], n: number, make = false) {
    us = us.filter((u) => !u.r.mount)
    if (!us.length || n < 0 || n > PLATOONS) return
    const team = us[0].team
    if (make) for (const u of this.members(team, n)) if (!us.includes(u)) u.platoon = 0
    const P = this.of[team][n], fresh = !n || !this.members(team, n).length
    for (const u of us) {
      if (u.platoon && u.platoon !== n && u.platoon <= PLATOONS) { const o = this.of[team][u.platoon]; if (o.leader === u.id) o.leader = 0 }
      u.platoon = n
      if (n) u.stance = P.stance
    }
    if (!n) return
    if (fresh || (make && !this.leader(team, n))) P.leader = this.pick(us)
    else { const h = this.heroIn(this.members(team, n)); if (h && us.some((u) => this.hero(u))) P.leader = h.id }
    P.had = this.members(team, n).length
  }
  disband(team: number, n: number) {
    if (!(n > 0 && n <= PLATOONS)) return
    for (const u of this.members(team, n)) u.platoon = 0
    const P = this.of[team][n]; P.leader = P.had = 0
    for (let i = 0; i < 2; i++) if (this.fell[team][i] === n) this.fell[team][i] = 0
    if (this.flag[team] === n) this.flag[team] = 0
  }
  /** this one leads his platoon from now on, and it falls in behind him; nobody takes the lead from a hero */
  lead(u: Unit): boolean {
    const n = u.platoon, w = this.w
    if (!(n > 0 && n <= PLATOONS)) return false
    const l = this.members(u.team, n), h = this.heroIn(l)
    if (h && h !== u) return false
    this.of[u.team][n].leader = u.id
    const us = l.filter((m) => m !== u && w.command.following(m) !== u.id && !m.rider && !m.under && !m.ctrl && !m.praying && !m.working && m.order.t !== 'build' && m.order.t !== 'fell' && !this.away.has(m.id) && m.kind !== 'king' && !w.unit(m.target) && m.order.t !== 'attack')
    if (us.length) w.command.follow(us, u.id, this.of[u.team][n].shape)
    return true
  }
  setFlag(team: number, n: number) { this.flag[team] = n > 0 && n <= PLATOONS && this.members(team, n).length ? n : 0 }
  /** which platoon takes the next recruit under its flag */
  flagFor(team: number) { const n = this.flag[team], k = n ? this.members(team, n).length : 0; return k && k < FULL ? n : 0 }
  setShape(team: number, n: number, s: Shape) { if (!(n > 0 && n <= PLATOONS)) return; this.of[team][n].shape = s; const l = this.members(team, n); this.w.command.formUp(l, s, l.find((u) => u.ctrl && u.r.hero) ?? null) }
  setStance(team: number, n: number, s: Stance) { if (!(n > 0 && n <= PLATOONS)) return; this.of[team][n].stance = s; for (const u of this.members(team, n)) { u.stance = s; if (u.kind !== 'builder') { u.homeX = u.x; u.homeY = u.y } } }
  /** one whom another platoon guards: its leader, else (first asked) the one nearest its middle, else the one nearest the guard */
  ward(team: number, n: number, by: Unit | null): Unit | null {
    const l = this.leader(team, n)
    if (l) return l
    const us = this.members(team, n)
    if (!us.length) return null
    const x = by ? by.x : us.reduce((s, u) => s + u.x, 0) / us.length, y = by ? by.y : us.reduce((s, u) => s + u.y, 0) / us.length
    return us.reduce((a, b) => (sq(b.x - x) + sq(b.y - y) < sq(a.x - x) + sq(a.y - y) ? b : a))
  }
  /** the played hero calls (or lets go) those with him: the ones named, else the platoon he leads, else for Jonathan the fallen King's */
  call(h: Unit, us: Unit[], on: boolean) {
    const key = h.team * 2 + +(h.kind === 'jonathan'), w = this.w
    if (!on) { this.held.add(key); w.command.unfollow(h.id); return }
    this.held.delete(key)
    if (!us.length) us = this.theirs(h)
    for (const u of us) this.away.delete(u.id)
    us = us.filter((u) => u.kind !== 'king' && u !== h && !u.rider && !u.under && !u.praying)
    if (us.length) w.command.follow(us, h.id, h.platoon ? this.of[h.team][h.platoon].shape : this.shapeOf(us))
  }
  theirs(h: Unit) {
    const n = this.leads(h) || this.heroIn(this.members(h.team, h.platoon)) === h ? h.platoon : 0
    const us = n ? this.members(h.team, n).filter((u) => u !== h) : []
    // (while the King is fallen, those he fell among are Jonathan's too)
    if (h.kind === 'jonathan' && !this.w.units.some((u) => u.kind === 'king' && u.team === h.team && !u.dead)) for (const u of this.members(h.team, this.fell[h.team][0])) if (!us.includes(u)) us.push(u)
    return us
  }
  /** an order of the player's own: some of a platoon sent away are apart on purpose, the whole of it is together again */
  ordered(us: Unit[], follows = false) {
    const s = new Set(us)
    for (const u of us) {
      if (follows) this.away.delete(u.id); else this.away.add(u.id)
      const b = u.platoon ? this.bonds.get(u.id) : null
      if (b) { b.apart = !this.members(u.team, u.platoon).every((m) => s.has(m) || m.ctrl !== null); b.sent = false }
    }
  }
  /** a hero has risen: he goes back to the platoon he fell from and leads it */
  risen(u: Unit) {
    const i = u.kind === 'jonathan' ? 1 : 0, n = this.fell[u.team][i]
    this.fell[u.team][i] = 0
    if (n && this.members(u.team, n).length) { this.join([u], n); const h = this.heroIn(this.members(u.team, n)); if (h) this.of[u.team][n].leader = h.id }
  }

  // ---------------------------------------------------------------- each step
  tick() {
    const w = this.w
    if (w.tick % 5 !== 2) return
    for (let t = 0; t < 2; t++) for (let n = 1; n <= PLATOONS; n++) {
      const P = this.of[t][n]
      if (!P.had && !w.units.some((u) => u.platoon === n && u.team === t)) continue
      const l = this.members(t, n), L = P.leader ? w.unit(P.leader) : null
      if (!l.length) {
        if (P.had) { this.lost(t, n); w.emit({ e: 'note', team: t, text: `Platoon ${n} has fallen`, bad: true }) }
        P.had = P.leader = 0
        continue
      }
      if (P.leader && !L) { this.lost(t, n); w.emit({ e: 'note', team: t, text: `The leader of platoon ${n} has fallen`, bad: true }); P.leader = 0 } else if (L && L.platoon !== n) P.leader = 0
      P.had = l.length
      const h = this.heroIn(l)
      if (h) P.leader = h.id
      // the hero his player plays: those of his platoon who come free fall in behind him
      const p = this.leader(t, n)
      if (p?.ctrl && this.hero(p) && !this.isHeld(p)) { const free = l.filter((u) => u !== p && this.free(u)); if (free.length) w.command.follow(free, p.id, P.shape) }
      if (w.tick % 10 === 2) this.keep(l, P, n)
    }
    if (w.tick % 200 === 2) for (const id of this.bonds.keys()) if (!w.unit(id)) this.bonds.delete(id)
    if (w.tick % 200 === 2) for (const id of this.away) if (!w.unit(id)) this.away.delete(id)
  }
  /** which heroes' last platoon this was */
  private lost(t: number, n: number) { for (const u of this.w.units) if (u.dead && u.platoon === n && u.team === t && this.hero(u) && this.w.time - u.dead < 1) this.fell[t][u.kind === 'jonathan' ? 1 : 0] = n }
  private free(u: Unit) { const w = this.w; return u.kind !== 'king' && !u.ctrl && !u.rider && !u.under && !u.praying && !u.working && !u.aimAt && (u.order.t === 'idle' || (u.order.t === 'move' && !!u.order.home)) && !w.mark(u.target) && !w.command.standing(u) && !this.away.has(u.id) }
  /** every half second: whoever stands idle far from the platoon's fight runs to it, far from its body walks back to it */
  private keep(l: Unit[], P: Platoon, n: number) {
    const w = this.w, us = l.filter((u) => u.kind !== 'builder' && u.kind !== 'spy' && !u.rider && !u.praying)
    if (us.length < 2) return
    const fights = (u: Unit) => w.mark(u.target) !== null || (u.order.t === 'attack' && w.time - u.struckAt < 3) || (u.order.t === 'attack' && u.swing >= 0), idle = (u: Unit) => u.order.t === 'idle'
    const B = us.map((u) => { let b = this.bonds.get(u.id); const fresh = !b || b.n !== n; if (fresh) this.bonds.set(u.id, (b = { n, apart: false, sent: false, at: -99, x: 0, y: 0 })); return { u, b: b!, fresh, fights: fights(u) } })
    let body = -1, most = -1
    B.forEach((p, i) => { if (p.b.apart) return; let k = 0; for (const q of B) if (q !== p && !q.b.apart && sq(q.u.x - p.u.x) + sq(q.u.y - p.u.y) < BODY * BODY) k++; if (k > most || (k === most && p.u.id === P.leader)) { most = k; body = i } })
    if (body < 0) return
    const A = B[body].u
    for (const p of B) {
      const u = p.u, b = p.b, d = hyp(u.x - A.x, u.y - A.y)
      if (p.fresh && d > APART) b.apart = true
      else if (b.apart && idle(u) && !p.fights && B.some((q) => q !== p && !q.b.apart && hyp(q.u.x - u.x, q.u.y - u.y) < NEAR)) b.apart = false
      if (b.sent) { if (w.command.following(u)) b.sent = false; else { u.homeX = b.x; u.homeY = b.y; if (idle(u) && !p.fights) b.sent = false } }
    }
    for (const p of B) {
      const u = p.u, b = p.b
      if (b.apart || p.fights || !idle(u) || u.stance !== 'aggressive' || u.kind === 'king' || u.ctrl || w.time - b.at < 2 || u.aimAt || w.command.standing(u)) continue
      let to: Unit | null = null, bd = 1e9
      for (const q of B) if (q !== p && q.fights && !q.b.apart) { const d = hyp(q.u.x - u.x, q.u.y - u.y); if (d < bd) { bd = d; to = q.u } }
      if (to) {
        if (bd <= NEAR) continue
        const k = bd > FAR ? FAR / bd : 1, x = u.x + (to.x - u.x) * k, y = u.y + (to.y - u.y) * k
        b.at = w.time; b.sent = true; b.x = u.x; b.y = u.y
        w.give(u, { t: 'amove', x, y, f: w.wayTo(u, x, y) })
      } else if (u !== A && hyp(u.x - A.x, u.y - A.y) > APART) { b.at = w.time; w.give(u, { t: 'move', x: A.x, y: A.y, f: w.wayTo(u, A.x, A.y), walk: true }) }
    }
  }
  sum(f: (x: number) => void) {
    for (let t = 0; t < 2; t++) { f(this.flag[t]); for (const p of this.of[t]) { f(p.leader); f(p.shape); f(p.had); f(p.stance.length) } f(this.fell[t][0]); f(this.fell[t][1]) }
    f(this.held.size); f(this.away.size); let k = 0; for (const b of this.bonds.values()) k += +b.apart + 2 * +b.sent; f(k)
  }
}
