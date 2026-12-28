// Whom troops go for, how far they chase, when they turn on an attacker or help a friend, and when they go home: after
// UVLBattle::TickAutoCombat (VLBattle.cpp). Looked at four times a second, a whole side at once, those nearest to a foe
// first, so that the front ranks choose before the rest.
import { hyp, sq } from '../core/det.ts'
import type { Mark, Ship } from './fleet.ts'
import type { Building, Order, Unit, World } from './world.ts'

/** a friend already at a foe counts as so many metres more to him */
const SLACK = 7
/** how near a striker is fought for himself; who stands so near one struck comes to his help */
export const RESPONSE = 14
const LEASH = 50, HARD = 75, BOW_CLOSE = 5, GIVE_UP = 5
/** what a man takes in about him on flat ground, metres, for a sight of 16.9 */
const VIEW = 34.6
export const viewOf = (u: Unit) => (VIEW * u.r.sight) / 16.9

export class Fight {
  private w: World
  /** the foes each side sees now */
  readonly seen: [Unit[], Unit[]] = [[], []]
  private busy: Unit[] = []
  private idle: Unit[] = []
  private best: { u: Unit; s: number }[] = [{ u: null!, s: 0 }, { u: null!, s: 0 }, { u: null!, s: 0 }, { u: null!, s: 0 }]
  constructor(w: World) { this.w = w }

  // ---------------------------------------------------------------- what the others ask
  /** whom he fights, or was told to */
  markOf(u: Unit) { return u.target || u.moveTarget || (u.order.t === 'attack' ? u.order.id : 0) }
  /** metres to a thing: to a building's walls, a hull's side */
  dist(m: Mark, x: number, y: number) { return 'level' in m ? this.w.gapTo(m, x, y) : 'plan' in m ? this.w.fleet.dist(m, x, y) : hyp(m.x - x, m.y - y) }
  /** how far he strikes at that one: higher ground lengthens a bow */
  reach(u: Unit, m: Mark) { return u.r.ranged ? this.w.reach(u.r.reach, u.z, 'level' in m ? m.z : 'plan' in m ? 0 : m.z) : u.r.reach }
  /** the ground he keeps to: round his post, or round where he left his way */
  area(u: Unit): { x: number; y: number; r: number } {
    const o = u.order, on = o.t !== 'idle', x = !on ? u.homeX : u.target ? u.turnX : u.x, y = !on ? u.homeY : u.target ? u.turnY : u.y
    return { x, y, r: u.stance === 'aggressive' ? LEASH : u.stance === 'defensive' ? viewOf(u) : u.r.ranged ? 1.5 : viewOf(u) / 2 }
  }
  /** can that one be struck from inside his ground, and is he free to go for it (a guard and a follower are not always) */
  may(u: Unit, m: Mark) {
    const c = this.w.command, x = 'level' in m ? m.cx : m.x, y = 'level' in m ? m.cy : m.y
    if (!c.mayFight(u, x, y, m)) return false
    if (c.tied(u)) return true
    const a = this.area(u)
    return this.dist(m, a.x, a.y) <= a.r + this.reach(u, m)
  }
  /** is there a way on foot from him to that one */
  way(u: Unit, e: Unit) {
    if (u.r.ranged) return true
    // (aboard: up the gangplank, while there is room on her deck)
    if (e.rider) return this.w.fleet.open(e)
    if (Math.abs(e.z - u.z) > 9 || this.w.mounts.flying(e)) return false
    const n = this.w.nav, a = n.region[n.cell(u.x, u.y)], b = n.region[n.cell(e.x, e.y)]
    return !a || !b || this.w.joined(a, b)
  }
  /** goes for that one; self: only to defend himself, outside his ground */
  take(u: Unit, m: Mark, self = false, helping = false) {
    if (u.target === m.id) return
    if (!u.target || self) { u.turnX = u.x; u.turnY = u.y }
    const old = this.w.unit(u.target); if (old) old.attackers--
    if ('r' in m) m.attackers++
    u.target = m.id; u.self = self; u.helping = helping; u.tries = 0; u.tryAt = this.w.time; u.tryX = u.x; u.tryY = u.y; u.foughtAt = this.w.time
    // (a bow taken up afresh waits a moment)
    if (u.r.ranged && !u.r.siege) u.cool = Math.max(u.cool, 0.1 + this.w.random() * 0.4)
  }
  private drop(u: Unit) { const e = this.w.unit(u.target); if (e) e.attackers--; u.target = 0; u.self = u.helping = false; u.letGo = this.w.time }
  /** the troop that struck him within so many seconds, if he can be seen */
  private striker(u: Unit, s: number): Unit | null { if (this.w.time - u.struckAt > s) return null; const e = this.w.unit(u.struckBy); return e && this.w.canGet(u, e) && e.team !== u.team && this.w.sees(u.team, e) && !(u.r.ranged && this.w.lines.blind(u, e.id)) ? e : null }
  private house(u: Unit, s: number): Building | null { if (this.w.time - u.shotAt > s) return null; const b = this.w.building(u.shotBy); return b && b.team !== u.team ? b : null }

  /** the foe he would go for: the nearest, but those with friends already on them count as farther off */
  pick(u: Unit, range: number, inReach = false): Unit | null {
    const w = this.w, r = u.r, mine = this.markOf(u), tied = w.command.tied(u), bow = r.ranged && !r.siege, B = this.best
    const a = tied ? null : this.area(u)
    let n = 0
    for (const e of this.seen[u.team]) {
      const dx = e.x - u.x, dy = e.y - u.y
      if (dx > range || dx < -range || dy > range || dy < -range) continue
      const d = Math.sqrt(dx * dx + dy * dy)
      if (d > (e.kind === 'spy' ? Math.min(range, r.sight * 2.05) * 0.45 : range) || d < r.min || (u.skip === e.id && w.time < u.skipAt) || (bow && w.lines.blind(u, e.id))) continue
      const far = r.ranged ? this.reach(u, e) : r.reach
      if (inReach && d > far) continue
      // (one on a ship's deck: the bows, and those free to storm her)
      if (e.rider && (!w.canGet(u, e) || (!r.ranged && (u.order.t !== 'idle' || u.stance !== 'aggressive')))) continue
      if (r.ranged ? e.z - u.z > 25 : !this.way(u, e)) continue
      if (a ? hyp(e.x - a.x, e.y - a.y) > a.r + far : !w.command.mayFight(u, e.x, e.y, e)) continue
      let s: number
      if (r.siege) s = d - 2 * Math.min(6, w.countAround(e.x, e.y, 4, e.team))
      else {
        let on = e.attackers - (mine === e.id ? 1 : 0)
        // (one who is at him or at a friend beside him counts one friend fewer)
        const v = e.target || (e.order.t === 'attack' ? e.order.id : 0)
        if (v === u.id) on--
        else if (v) { const f = w.unit(v); if (f && f.team === u.team && !f.helping && sq(f.x - u.x) + sq(f.y - u.y) < RESPONSE * RESPONSE) on-- }
        // (as many bows as it takes to fell him with a shot each are not too many)
        if (bow) { let need = Math.ceil(e.hp / (r.dmg * (1 - (e.r.resist ?? 0)))); const horse = e.on ? w.unit(e.on) : null; if (horse) need += Math.ceil(horse.hp / r.dmg); on = Math.max(0, on - need + 1) }
        s = d + SLACK * on
      }
      // the four best, in order
      let i = n < 4 ? n++ : s < B[3].s || (s === B[3].s && e.id < B[3].u.id) ? 3 : -1
      if (i < 0) continue
      for (; i > 0 && (s < B[i - 1].s || (s === B[i - 1].s && e.id < B[i - 1].u.id)); i--) { B[i].u = B[i - 1].u; B[i].s = B[i - 1].s }
      B[i].u = e; B[i].s = s
    }
    if (!n) return null
    // (those in her reach she has a clear line to before the rest; one who may not walk takes no other)
    if (bow) { for (let i = 0; i < n; i++) if (hyp(B[i].u.x - u.x, B[i].u.y - u.y) > this.reach(u, B[i].u) * 1.06 || w.lines.sees(u, B[i].u)) return B[i].u; if (u.stance === 'hold') return null }
    return B[0].u
  }
  /** no clear line to him from anywhere she may go: she lets him be */
  unseen(u: Unit) { if (u.target) this.drop(u) }
  /** a foe's building he would go for */
  private wall(u: Unit, range: number): Building | null {
    const w = this.w, r = u.r
    let best: Building | null = null, bs = 1e9
    for (const b of w.buildings) {
      if (b.team === u.team || !b.known[u.team]) continue
      const d = w.gapTo(b, u.x, u.y)
      if (d > range && d > this.reach(u, b) || d < r.min || (r.ranged && !r.siege && w.lines.blind(u, b.id))) continue
      // (the archers on a tower are troops: a bow takes them before any wall)
      const s = d - (r.ranged && !r.siege && b.guards.length ? 1000 : 0) + (r.siege ? (b.kind === 'tower' || b.kind === 'cattower' ? -5 : b.kind === 'castle' ? 3 : 0) : 0)
      if (s < bs && this.may(u, b)) { bs = s; best = b }
    }
    return best
  }
  private hull(u: Unit, range: number): Ship | null {
    const w = this.w
    let best: Ship | null = null, bd = 1e9
    for (const s of w.ships) { if (s.team === u.team || s.dead || !w.spots1(u.team, s.x, s.y)) continue; const d = w.fleet.dist(s, u.x, u.y); if (d < bd && d >= u.r.min && d <= (u.r.ranged ? range : 3) && this.may(u, s)) { bd = d; best = s } }
    return best
  }

  // ---------------------------------------------------------------- four times a second
  tick() { const t = this.w.tick % 5; if (t === 1) this.side(0); else if (t === 3) this.side(1) }
  private side(team: number) {
    const w = this.w, foes = this.seen[team], busy = this.busy, idle = this.idle
    foes.length = busy.length = idle.length = 0
    for (const u of w.units) {
      if (u.dead || (u.rider && (u.team === team || !u.rider.deck)) || u.kind === 'horse' || (u.under && !u.fly)) continue
      if (u.team !== team) { u.attackers = 0; if (w.sees(team, u)) foes.push(u) } else if (!u.helping && (w.time - u.struckAt < 3 || u.target || u.order.t === 'attack' || u.moveTarget)) busy.push(u)
    }
    for (const u of w.units) if (u.team === team && !u.dead) { const e = w.unit(this.markOf(u)); if (e) e.attackers++ }
    for (const u of w.units) {
      if (u.team !== team || u.dead || u.rider || u.under || w.meek(u)) continue
      if (u.ctrl || u.praying || u.aimAt || u.kind === 'spy' && u.order.t !== 'attack') { u.target = u.moveTarget = 0; continue }
      if (this.mind(u)) { let d = 1e9; for (const e of foes) d = Math.min(d, sq(e.x - u.x) + sq(e.y - u.y)); u.nearest = d; idle.push(u) }
    }
    idle.sort((p, q) => p.nearest - q.nearest || p.id - q.id)
    for (const u of idle) this.seek(u)
  }

  /** looks after what he is at; true: he has nothing to fight and looks about him */
  private mind(u: Unit): boolean {
    const w = this.w, o = u.order, r = u.r, bow = r.ranged && !r.siege, c = w.command
    if (o.t === 'move' || (bow && o.t === 'amove' && (u.on || c.following(u)))) {
      // on a plain way nobody turns aside, but a bow shoots as she goes
      u.moveTarget = bow ? this.passing(u) : 0
      if (o.t === 'move' && o.home && !r.ranged) {
        const e = w.unit(u.target)
        if (e) { if (!w.sees(u.team, e) || this.enough(u, e)) this.drop(u) } else { u.target = 0; const s = this.striker(u, 0.6); if (s && this.close(u, s) && this.way(u, s)) this.take(u, s, true) }
      } else u.target = 0
      return false
    }
    u.moveTarget = 0
    if (o.t === 'attack') { this.ordered(u, o); return false }
    if (o.t !== 'idle' && o.t !== 'amove') { u.target = 0; return false }
    const m = w.mark(u.target)
    if (!m) { u.target = 0; u.helping = u.self = false; return true }
    u.foughtAt = w.time
    if ('r' in m) {
      if (!w.canGet(u, m) || !w.sees(u.team, m)) { this.drop(u); return true }
      // an archer turns on whoever strikes her, unless the one she shoots at is at her too; a blade keeps to his man
      if (bow) { const s = this.striker(u, 0.6); if (s && s !== m && m.target !== u.id && hyp(s.x - u.x, s.y - u.y) <= this.reach(u, s) && this.may(u, s)) { this.take(u, s); return false } }
      if (this.letGo(u, m)) { this.drop(u); return true }
      if (r.siege && w.tick % 40 < 5) return true
      return false
    }
    if ('plan' in m && !w.spots1(u.team, m.x, m.y)) { this.drop(u); return true }
    // at a wall: a troop goes before it, unless he already strikes it
    const at = !r.ranged && this.dist(m, u.x, u.y) <= r.reach + 0.4, s = this.striker(u, 0.6)
    if (at) { if (s && hyp(s.x - u.x, s.y - u.y) <= r.reach + 0.5 && this.may(u, s)) { this.take(u, s); return false } } else {
      const e = this.pick(u, this.range(u), this.still(u))
      if (e) { this.take(u, e); return false }
      const b = bow || r.siege ? null : this.house(u, 0.6)
      if (b && b !== m && w.gapTo(b, u.x, u.y) <= viewOf(u) && this.may(u, b)) { this.take(u, b); return false }
    }
    if (!this.may(u, m) || (this.still(u) && this.dist(m, u.x, u.y) > this.reach(u, m) * 1.25)) { this.drop(u); return true }
    return false
  }
  /** a bow that holds her place, or follows someone: she takes only what is in her reach */
  private still(u: Unit) { return u.r.ranged && (u.stance === 'hold' || this.w.command.following(u) !== 0) }
  private range(u: Unit) { return this.still(u) ? u.r.reach * 1.3 : u.r.siege ? u.r.acquire * 1.3 : u.r.acquire }
  /** is that striker near enough to be fought wherever he himself stands */
  private close(u: Unit, e: Unit) { const d = hyp(e.x - u.x, e.y - u.y); return d <= (u.r.ranged ? this.reach(u, e) : e.r.ranged ? BOW_CLOSE : RESPONSE) }
  /** shot at in passing */
  private passing(u: Unit): number {
    const w = this.w, on = w.unit(u.moveTarget), c = w.command
    const ok = (e: Unit) => hyp(e.x - u.x, e.y - u.y) <= this.reach(u, e) && c.mayFight(u, e.x, e.y, e)
    if (on && w.canGet(u, on) && w.sees(u.team, on) && ok(on)) return on.id
    const s = this.striker(u, 3)
    let e = s && ok(s) ? s : null
    if (!e) {
      let bs = 1e9
      const far = u.r.reach * 1.3
      for (const q of this.seen[u.team]) { const d = hyp(q.x - u.x, q.y - u.y); if (d > far || d >= bs || !ok(q)) continue; bs = d; e = q }
    }
    if (e) u.cool = Math.max(u.cool, 0.1 + w.random() * 0.4)
    return e?.id ?? 0
  }
  /** defending himself outside his ground: until the other is off, or he has gone too far from where he turned */
  private enough(u: Unit, e: Unit) {
    const d = hyp(e.x - u.x, e.y - u.y), R = u.r.ranged ? this.reach(u, e) * 1.15 : e.r.ranged ? BOW_CLOSE : RESPONSE, at = d <= this.reach(u, e) * (u.r.ranged ? 1 : 1.25)
    return !at && (u.r.ranged || d > R * 1.3 || hyp(u.x - u.turnX, u.y - u.turnY) > R * 1.75)
  }
  private letGo(u: Unit, e: Unit): boolean {
    const w = this.w, r = u.r, d = hyp(e.x - u.x, e.y - u.y), reach = this.reach(u, e), at = d <= reach * (r.ranged ? 1 : 1.25), quiet = w.time - u.struckAt, bows = r.ranged ? reach * 1.15 : RESPONSE * 1.15
    if (u.self) return this.enough(u, e)
    if (!w.command.mayFight(u, e.x, e.y, e)) return true
    if (w.command.following(u) && r.ranged) { const l = w.unit(w.command.following(u)); return d > reach * 1.05 || (!!l && hyp(l.vx, l.vy) > 1.5) }
    if (w.command.tied(u)) return false
    // (struck by him just now from close by: he is fought on, whatever the post says)
    const threat = u.struckBy === e.id && quiet < 2 && d <= bows && (r.ranged || !e.r.ranged)
    if (u.stance === 'hold' && r.ranged) return d > reach * 1.25
    const a = this.area(u), from = hyp(u.x - a.x, u.y - a.y), pursue = hyp(e.x - a.x, e.y - a.y) <= a.r + reach
    if (u.stance !== 'aggressive') { if (threat) return false; return !pursue || (!at && from > a.r + 3) }
    const away = (from > LEASH && quiet > 2 && !pursue && !threat) || (!at && from > HARD), lost = d > Math.max(r.acquire * 1.5, reach * 1.2) * (e.kind === 'spy' ? 0.45 : 1) && w.time - u.struckAt > 4
    if (away || lost) u.back = true
    return away || lost
  }
  /** told to attack: at a man nothing draws him off; at a wall he fights off who comes at him close by, and goes on */
  private ordered(u: Unit, o: Extract<Order, { t: 'attack' }>) {
    const w = this.w, r = u.r, m = w.mark(o.id)
    if (!m || 'r' in m || r.siege) { u.target = 0; return }
    const foe = w.unit(u.target), quiet = w.time - u.struckAt
    if (foe) {
      const d = hyp(foe.x - u.x, foe.y - u.y), R = r.ranged ? this.reach(u, foe) * (u.stance === 'hold' ? 1.1 : 1) : RESPONSE
      if (!w.canGet(u, foe) || !w.sees(u.team, foe) || (o.auto ? hyp(u.x - u.turnX, u.y - u.turnY) > LEASH && quiet > 2 || d > r.acquire * 1.5 : (d > R * 1.15 && quiet > 2) || (u.stance === 'hold' && d > R * 1.25) || (hyp(u.x - u.turnX, u.y - u.turnY) > LEASH && quiet > 2))) this.drop(u)
      return
    }
    u.target = 0
    const at = !r.ranged && this.dist(m, u.x, u.y) <= r.reach + 0.4
    if (o.auto) {
      // the commander's: any troop goes before the wall, but he who strikes it stays; storming, only one who comes close
      if (o.siege) {
        const s = this.striker(u, 3)
        if (s && hyp(s.x - u.x, s.y - u.y) <= 15 && this.way(u, s)) { this.take(u, s); return }
        const e = at ? null : this.pick(u, r.ranged ? 12 : 7)
        if (e) this.take(u, e)
        return
      }
      const e = at ? null : this.pick(u, r.acquire)
      if (e) { this.take(u, e); return }
    }
    const s = this.striker(u, 0.6)
    if (!s || this.markOf(s) !== u.id && !s.ctrl) return
    const d = hyp(s.x - u.x, s.y - u.y), R = r.ranged ? this.reach(u, s) * (u.stance === 'hold' ? 1.1 : 1) : RESPONSE
    if (d <= R && this.way(u, s) && w.command.mayFight(u, s.x, s.y, s)) this.take(u, s)
  }

  /** nothing to fight: looks for a foe, then for a friend in need, then goes back to his post */
  private seek(u: Unit) {
    const w = this.w, o = u.order, r = u.r, bow = r.ranged && !r.siege, still = this.still(u), was = w.mark(u.target)
    if (this.w.command.following(u) && r.ranged) { const l = w.unit(w.command.following(u)); if (l && hyp(l.vx, l.vy) > 1.5) return }
    // whoever struck him: a bow within her reach; any, near at hand, even off his own ground
    const s = this.striker(u, 3)
    if (s && s !== was) {
      const d = hyp(s.x - u.x, s.y - u.y), can = this.may(u, s)
      if (bow && can && d <= this.reach(u, s)) { this.take(u, s); return }
      if (!can && this.close(u, s) && this.way(u, s) && w.command.mayFight(u, s.x, s.y, s) && !(still && d > this.reach(u, s))) { this.take(u, s, true); return }
    }
    const range = this.range(u), e = this.pick(u, range, still)
    if (e) { if (e !== was) this.take(u, e); return }
    if (was) return
    const h = this.hull(u, range)
    if (h) { this.take(u, h); return }
    // the tower that shoots at him before the nearest wall
    const shot = this.house(u, 3), b = shot && w.gapTo(shot, u.x, u.y) <= range && this.may(u, shot) ? shot : this.wall(u, range)
    if (b) { this.take(u, b); return }
    if (o.t !== 'idle') return
    if (!(u.stance === 'hold' && r.ranged) && !r.siege) {
      let f: Unit | null = null, bd = range * range
      for (const q of this.busy) { if (q === u || q.dead) continue; const d = sq(q.x - u.x) + sq(q.y - u.y); if (d < bd && this.trouble(q)) { bd = d; f = q } }
      const t = f && this.trouble(f)
      if (t && hyp(t.x - u.x, t.y - u.y) <= range + 10 && this.way(u, t) && this.may(u, t) && !(u.skip === t.id && w.time < u.skipAt)) { this.take(u, t, false, true); return }
    }
    this.home(u)
  }
  /** the foe a friend has to do with */
  private trouble(f: Unit): Unit | null { const w = this.w, e = w.unit(this.markOf(f)) ?? (w.time - f.struckAt < 3 ? w.unit(f.struckBy) : null); return e && e.team !== f.team && !e.rider && w.sees(f.team, e) ? e : null }
  /** back to his post, at a walk */
  private home(u: Unit) {
    const w = this.w, c = w.command
    if (u.aside || c.standing(u) || w.time - u.homeAt < 3) return
    const d = hyp(u.homeX - u.x, u.homeY - u.y), sits = u.stance === 'hold'
    if (d > (sits ? (u.r.siege ? 3 : 1.5) : u.stance === 'defensive' || u.back ? 6 : LEASH + 3)) { u.homeAt = w.time; w.give(u, { t: 'move', x: u.homeX, y: u.homeY, f: w.wayTo(u, u.homeX, u.homeY), walk: true, home: true }) }
    u.back = false
  }
  /** could not get to that one: he is left alone for a while */
  giveUp(u: Unit) { u.skip = u.target; u.skipAt = this.w.time + GIVE_UP; this.drop(u) }

  // ---------------------------------------------------------------- a building or one under guard is struck
  /** its guards come from wherever they stand; those about a building too */
  toHelp(by: Unit | null, ward: number, b: Building | null) {
    const w = this.w
    if (!by) return
    const call = (u: Unit) => { if (u.target || u.ctrl || w.meek(u) || u.r.siege || u.kind === 'spy' || u.aimAt || u.praying || u.rider || u.under || !w.canGet(u, by) || !this.way(u, by) || !w.sees(u.team, by)) return false; return true }
    for (const id of w.command.guardsOf(ward)) { const u = w.unit(id); if (u && u.order.t === 'idle' && call(u) && hyp(by.x - u.x, by.y - u.y) <= Math.max(u.r.acquire, RESPONSE)) this.take(u, by, false, true) }
    if (!b) return
    for (const u of w.around(b.cx, b.cy, RESPONSE + 16, b.team)) {
      if ((u.order.t !== 'idle' && u.order.t !== 'amove') || !call(u) || (u.stance === 'hold' && u.r.ranged) || (u.on && u.r.ranged && u.order.t === 'amove') || w.gapTo(b, u.x, u.y) >= RESPONSE) continue
      if (hyp(by.x - u.x, by.y - u.y) <= u.r.acquire && w.command.mayFight(u, by.x, by.y, by) && (u.stance !== 'hold' || this.may(u, by))) this.take(u, by, false, true)
    }
  }
}
