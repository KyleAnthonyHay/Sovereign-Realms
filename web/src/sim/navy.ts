// The commander's fleet (after VLAIFleet.cpp): what he orders at his harbour, where his galleons and scout boats go.
import { cos, hyp, sin } from '../core/det.ts'
import { FLEET, SHIPS, type ShipKind } from '../core/ships.ts'
import type { Difficulty } from '../core/rules.ts'
import type { Mark, Ship } from './fleet.ts'
import type { Pt } from './sea.ts'
import type { Commander } from './ai/commander.ts'
import type { Building, Unit, World } from './world.ts'

const PLAN: Record<Difficulty, { scout: number; galleon: number; galleons: number; keep: number; retreat: number; again: number }> = {
  0: { scout: 300, galleon: 720, galleons: 1, keep: 400, retreat: 0.5, again: 240 },
  1: { scout: 90, galleon: 300, galleons: 1, keep: 150, retreat: 0.4, again: 120 },
  2: { scout: 45, galleon: 180, galleons: 2, keep: 50, retreat: 0.3, again: 120 },
}
/** an army so large is worth a Hulk */
const BIG = 22
const LOOK = 2, ROOM = 15, HUNT = 300, GUN = 36, FLEE = GUN + 26
interface Task { t: 'none' | 'station' | 'hunt' | 'bombard' | 'escort' | 'patrol' | 'flee' | 'mend'; at: number; since: number; mark: number }

export class Navy {
  private w: World
  private team: number
  private c: Commander
  private clock = 0
  private nextBuy = 0
  private scouts = 0; private galleons = 0; private scoutLost = -999; private galleonLost = -999
  private tasks = new Map<number, Task>()
  /** the foe's ships he knows of, and when he last saw them */
  private seen = new Map<number, number>()
  /** a mark's water to shell it from, or none; looked for again after 90 s */
  private stands = new Map<number, { p: Pt | null; at: number }>()
  /** marks no water was found to shell from: left alone until then */
  private skip = new Map<number, number>()
  private station: Pt | null = null
  private route: Pt[] = []; private routeAt = -999
  private saveSince = -1; private noSave = 0
  /** since when he has had no ship for his troops, on a map of several lands */
  private bare = -1
  /** what his building and recruiting must leave in hand, for a galleon */
  save = { gold: 0, food: 0 }
  constructor(w: World, team: number, c: Commander) { this.w = w; this.team = team; this.c = c }

  step(dt: number, busy: boolean) {
    if ((this.clock += dt) < LOOK) return
    this.clock = 0
    const w = this.w, F = w.fleet, home = F.harbour(this.team)
    if (!home) return
    const own = w.ships.filter((s) => s.team === this.team && !s.dead), n = (k: ShipKind) => own.filter((s) => s.kind === k).length
    for (const id of this.tasks.keys()) if (!own.some((s) => s.id === id)) this.tasks.delete(id)
    if (n('scout') < this.scouts) this.scoutLost = w.time
    if (n('galleon') < this.galleons) this.galleonLost = w.time
    this.scouts = n('scout'); this.galleons = n('galleon')
    for (const s of w.ships) if (s.team !== this.team && !s.dead && w.spots1(this.team, s.x, s.y)) this.seen.set(s.id, w.time)
    for (const [id, at] of this.seen) { const s = w.ship(id); if (!s || s.team === this.team || w.time - at > 90) this.seen.delete(id) }
    const foe = w.realms[1 - this.team].castle, castle = w.realms[this.team].castle
    if (!this.station) {
      const d = foe ? hyp(foe.x - home.x, foe.y - home.y) || 1 : 1, X = home.x + (foe ? ((foe.x - home.x) / d) * 45 : 45), Y = home.y + (foe ? ((foe.y - home.y) / d) * 45 : 0)
      const from = own[0] ?? { x: home.x + home.ox * 40, y: home.y + home.oy * 40 }
      this.station = this.standOff(from, X, Y, (x, y) => hyp(x - X, y - Y), 0, 45, 45) ?? this.standOff(from, home.x, home.y, (x, y) => hyp(x - home.x, y - home.y), 30, 90, 90)
    }
    if (this.station && foe && w.time - this.routeAt > 120) {
      this.routeAt = w.time; this.route = []
      const add = (p: Pt | null) => { if (p && !this.route.some((q) => hyp(q.x - p.x, q.y - p.y) < 30)) this.route.push(p) }, st = this.station
      const mx = ((castle ?? foe).x + foe.x) / 2, my = ((castle ?? foe).y + foe.y) / 2
      add(F.sea.nearestOpen(st.x, st.y, mx, my, 200))
      add(this.standOff(st, foe.x, foe.y, (x, y) => hyp(x - foe.x, y - foe.y), 40, 160, 160))
      const fh = F.harbour(1 - this.team); if (fh) add(this.standOff(st, fh.x, fh.y, (x, y) => hyp(x - fh.x, y - fh.y), 40, 70, 70))
    }
    for (const s of own) {
      const lacks = s.plan.hp - s.hp
      if (lacks < 1 || (s.hp / s.plan.hp > 0.875 && lacks < 400) || F.canMend(s)) continue
      if (w.realms[this.team].gold >= F.mendCost(s) + (this.tasks.get(s.id)?.t === 'mend' ? 0 : 100)) F.mend(s)
    }
    this.buy(own, busy)
    for (const s of own) {
      if (s.kind !== 'galleon' && s.kind !== 'scout') continue
      let t = this.tasks.get(s.id); if (!t) this.tasks.set(s.id, (t = { t: 'none', at: -999, since: 0, mark: 0 }))
      if (s.landed && F.aboard(s).length) F.unload(s)
      if (s.kind === 'galleon') this.galleon(s, t); else this.scout(s, t)
    }
  }

  /** open water with room all round it, near enough to a mark: the nearest to where one sails from */
  private standOff(from: Pt, x: number, y: number, dist: (x: number, y: number) => number, lo: number, hi: number, within: number): Pt | null {
    const S = this.w.fleet.sea, all: { x: number; y: number; d: number }[] = []
    for (let r = lo, k = 0; r <= hi + 0.01; r += 3, k++) {
      const n = Math.min(48, Math.max(8, Math.ceil((6.2832 * Math.max(r, 3)) / 6)))
      for (let i = 0; i < n; i++) {
        const a = (6.2832 * (i + 0.5 * (k & 1))) / n, X = x + cos(a) * r, Y = y + sin(a) * r
        if (!S.isOpen(X, Y) || S.roomAt(X, Y) < ROOM || dist(X, Y) > within) continue
        all.push({ x: X, y: Y, d: hyp(X - from.x, Y - from.y) })
      }
    }
    all.sort((a, b) => a.d - b.d)
    for (const c of all.slice(0, 8)) { const p = S.nearestOpen(from.x, from.y, c.x, c.y, 3); if (p && hyp(p.x - c.x, p.y - c.y) < 3.6) return { x: c.x, y: c.y } }
    return null
  }

  private buy(own: Ship[], busy: boolean) {
    const w = this.w, F = w.fleet, P = PLAN[this.c.level], R = w.realms[this.team], h = F.harbour(this.team)!, was = this.save.gold
    if (w.time < this.nextBuy) return
    this.save = { gold: 0, food: 0 }
    if (own.length + h.queue.length >= FLEET.max) return
    const need = (k: ShipKind, keep: number) => ({ gold: Math.max(SHIPS[k].gold, Math.min(SHIPS[k].gold + keep, Math.floor(R.goldCap * 0.95))), food: SHIPS[k].food })
    const spare = (k: ShipKind, keep: number) => { const n = need(k, keep); return R.gold >= n.gold && R.food >= n.food }
    const order = (k: ShipKind) => { const ok = !F.buy(this.team, k); this.nextBuy = w.time + (ok ? 12 : 6); return ok }
    // his ferry's transport before all, on a map of several lands: his attacks go by it
    const c = this.c, sea = c.chart.several, n = (k: ShipKind) => own.filter((s) => s.kind === k).length + h.queue.filter((q) => q === k).length
    const big = sea && c.p.hulk && c.army.filter((u) => u.kind !== 'king' && !u.rider && !c.over(c.home!, u)).length >= BIG
    if (sea) {
      if (!n('troopship') && !n('hulk')) {
        if (this.bare < 0) this.bare = w.time
        if (w.time - this.bare >= 20 && !(big && spare('hulk', 0) && order('hulk'))) order('troopship')
        return
      }
      this.bare = -1
    }
    if (busy || h.queue.length) return
    if (!this.scouts && w.time >= P.scout && w.time - this.scoutLost >= P.again) { if (!spare('scout', P.keep >> 1) || order('scout')) return }
    if (this.galleons < P.galleons && w.time >= P.galleon && w.time - this.galleonLost >= 60 && this.warship(was, spare, need, order)) return
    // a Hulk besides the troop ship, for his big landing waves
    if (big && !n('hulk') && c.clock >= c.p.first && spare('hulk', P.keep)) order('hulk')
  }
  /** true: ordered, or saved for */
  private warship(was: number, spare: (k: ShipKind, keep: number) => boolean, need: (k: ShipKind, keep: number) => { gold: number; food: number }, order: (k: ShipKind) => boolean): boolean {
    const w = this.w, P = PLAN[this.c.level]
    // only with something for her guns: a ship of the foe's, or a building of his by the shore
    const ships = w.ships.some((s) => s.team !== this.team && !s.dead)
    if (!ships && !(this.station && w.buildings.some((b) => b.team !== this.team && this.shore(b, this.station!)))) return false
    if (spare('galleon', P.keep)) { if (!order('galleon')) return false; this.saveSince = -1; return true }
    if (w.time < this.noSave) return false
    if (was > 0 && this.saveSince >= 0 && w.time - this.saveSince > 360) { this.noSave = w.time + 150; this.saveSince = -1; return false }
    if (!was || this.saveSince < 0) this.saveSince = w.time
    this.save = need('galleon', P.keep)
    return true
  }

  private shore(b: Building, from: Pt): Pt | null {
    const w = this.w, reach = GUN * 0.82
    let s = this.stands.get(b.id)
    if (!s || w.time - s.at > 90) this.stands.set(b.id, (s = { p: this.standOff(from, b.cx, b.cy, (x, y) => w.gapTo(b, x, y), 15, reach + 18, reach), at: w.time }))
    return s.p
  }
  private set(t: Task, k: Task['t'], mark = 0) { if (t.t === k && t.mark === mark) return; t.t = k; t.mark = mark; t.since = this.w.time; t.at = -999 }
  private sail(s: Ship, t: Task, x: number, y: number) { const m = s.mark; if (m) this.w.fleet.halt(s); this.w.fleet.sail(s, x, y); t.at = this.w.time }
  private home(s: Ship, t: Task) {
    const h = this.w.fleet.harbour(this.team)!
    if (this.w.fleet.canMend(s) !== 'Bring it to the harbour' || ((s.sailing || s.dock) && this.w.time - t.at < 20)) return
    // (within reach of the quay: into the free berth nearest, whoever else lies there)
    if (hyp(h.x - s.x, h.y - s.y) < 30 && this.w.fleet.dock(s)) { t.at = this.w.time; return }
    this.sail(s, t, h.x, h.y)
  }
  /** metres from a point to a mark: to a hull's side, a wall, a man */
  private off(m: Mark, x: number, y: number) { return 'level' in m ? this.w.gapTo(m, x, y) : 'plan' in m ? this.w.fleet.dist(m, x, y) : hyp(m.x - x, m.y - y) }
  /** false: there is no water to fire at it from (it is left alone for 20 s) */
  private engage(s: Ship, t: Task, k: 'hunt' | 'bombard', m: Mark, stand?: Pt | null): boolean {
    this.set(t, k, m.id)
    const w = this.w, still = 'level' in m
    // (within reach: the fleet's own way of bringing a broadside round)
    if (this.off(m, s.x, s.y) <= GUN * 0.85) { if (s.sailing && !s.mark) w.fleet.halt(s); if (s.mark !== m.id || !s.pursue) w.fleet.strike(s, m.id); return true }
    if ((s.sailing || s.dock) && w.time - t.at < (still ? 20 : 6)) return true
    const p = stand ?? this.standOff(s, still ? m.cx : m.x, still ? m.cy : m.y, (x, y) => this.off(m, x, y), 15, GUN * 0.82 + 12, GUN * 0.82)
    if (!p) { this.skip.set(m.id, w.time + 20); return false }
    this.sail(s, t, p.x, p.y)
    return true
  }
  /** the best of the four nearest troops of the foe by the shore, seen in the last four seconds */
  private ashore(s: Ship, by: Pt = s, r = GUN + 30): Unit | null {
    const w = this.w, c = this.c, near = w.around(by.x, by.y, r, 1 - this.team).filter((u) => c.clock - (c.seen.get(u.id)?.time ?? -99) < 4 && !u.rider && !((this.skip.get(u.id) ?? 0) > w.time))
    return near.sort((a, b) => hyp(a.x - s.x, a.y - s.y) - hyp(b.x - s.x, b.y - s.y) || a.id - b.id)[0] ?? null
  }
  private galleon(s: Ship, t: Task) {
    const w = this.w, P = PLAN[this.c.level], f = s.hp / s.plan.hp
    if (t.t === 'mend' && f < 0.95) { this.home(s, t); return }
    if (f < P.retreat) { if (s.mark) w.fleet.halt(s); this.set(t, 'mend'); this.home(s, t); return }
    let prey: Ship | null = null, pd = HUNT
    for (const [id, at] of this.seen) { const o = w.ship(id); if (!o || w.time - at > 30 || (this.skip.get(id) ?? 0) > w.time) continue; const d = hyp(o.x - s.x, o.y - s.y); if (d < pd) { pd = d; prey = o } }
    if (prey && this.engage(s, t, 'hunt', prey)) return
    // his ferry on its way: what stands by the shore where it lands, else along with it
    const ferry = this.c.ferry, she = ferry.crossing
    if (she) {
      if (this.shell(s, t, ferry.land)) return
      this.set(t, 'escort')
      if (hyp(she.x - s.x, she.y - s.y) > 45 && w.time - t.at > 8) {
        const p = this.standOff(s, she.x, she.y, (x, y) => hyp(x - she.x, y - she.y), 15, 50, 50)
        if (p) this.sail(s, t, p.x, p.y); else t.at = w.time
      }
      return
    }
    if (this.shell(s, t, null)) return
    if (s.mark) w.fleet.halt(s)
    this.set(t, 'station')
    if (this.station && hyp(this.station.x - s.x, this.station.y - s.y) > 25 && !s.sailing && w.time - t.at > 10) this.sail(s, t, this.station.x, this.station.y)
  }
  /** at what of the foe's stands by the shore, within reach of her or about a point; false: nothing */
  private shell(s: Ship, t: Task, by: Pt | null): boolean {
    const w = this.w
    let best: Building | null = null, bs = 1e9, at: Pt | null = null
    for (const b of w.buildings) {
      if (b.team === this.team || (by ? hyp(b.cx - by.x, b.cy - by.y) > 90 : hyp(b.cx - s.x, b.cy - s.y) > HUNT)) continue
      const p = this.shore(b, s); if (!p) continue
      const v = hyp(p.x - s.x, p.y - s.y) * (b.kind === 'castle' ? 1.3 : b.kind === 'tower' ? 1.4 : 1)
      if (v < bs) { bs = v; best = b; at = p }
    }
    if (best) { this.engage(s, t, 'bombard', best, at); return true }
    // no wall to shell from the water: his troops on the shore
    for (let i = 0; i < 4; i++) { const u = by ? this.ashore(s, by, 90) : this.ashore(s); if (!u) break; if (this.engage(s, t, 'bombard', u)) return true }
    return false
  }
  private scout(s: Ship, t: Task) {
    const w = this.w, F = w.fleet, f = s.hp / s.plan.hp, back = Math.min(PLAN[this.c.level].retreat + 0.1, 0.6)
    if (t.t === 'mend' && f < 0.95) { this.home(s, t); return }
    if (f < back) { this.set(t, 'mend'); this.home(s, t); return }
    let gun: Ship | null = null, gd = FLEE
    for (const [id, at] of this.seen) { const o = w.ship(id); if (!o || o.kind !== 'galleon' || w.time - at > 8) continue; const d = hyp(o.x - s.x, o.y - s.y); if (d < gd) { gd = d; gun = o } }
    if (gun) {
      this.set(t, 'flee')
      if (w.time - t.at > 5) {
        const ax = (s.x - gun.x) / (gd || 1), ay = (s.y - gun.y) / (gd || 1), h = this.station
        let x = s.x + ax * 90, y = s.y + ay * 90
        if (h) { const d = hyp(h.x - s.x, h.y - s.y) || 1; if (((h.x - s.x) * ax + (h.y - s.y) * ay) / d >= -0.2 || !F.sea.isOpen(x, y)) { x = h.x; y = h.y } }
        this.sail(s, t, x, y)
      }
      return
    }
    if (t.t === 'flee' && w.time - t.since < 12) return
    if (!this.route.length) { this.set(t, 'station'); return }
    if ((t.t !== 'patrol' || !s.patrol) && w.time - t.at > 5) { this.set(t, 'patrol'); t.at = w.time; this.route.forEach((p, i) => F.patrol(s, p.x, p.y, i > 0)) }
  }
}
