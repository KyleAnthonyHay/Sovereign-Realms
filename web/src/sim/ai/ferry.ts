// The commander at sea (VLAIFerry.cpp). On a map of several lands no way on foot leads to the foe: his attacks go aboard his
// troop ship or Hulk, cross, land and fight on over there; and with his economy standing a Builder and a few guards go to claim
// the veins of a land between. On a map of one land all of it stays idle.
import { hyp } from '../../core/det.ts'
import { BUILDINGS, RULES } from '../../core/rules.ts'
import type { Ship } from '../fleet.ts'
import type { Building, Unit } from '../world.ts'
import type { Pt } from './chart.ts'
import { middle, type Commander } from './commander.ts'
import { LEAST, clamp, share } from './profile.ts'
import { LINE } from './squads.ts'
import { wanted } from './strategy.ts'

export type Stage = 'idle' | 'boarding' | 'crossing' | 'landing' | 'returning'
const DOCK = 30, NONE = -100

export class Ferry {
  private c: Commander
  stage: Stage = 'idle'
  ship = 0
  /** the water of his own berth */
  private home: Pt | null = null
  /** those for the ship; those landed over the sea; the guards of his Builders there */
  party: number[] = []; ashore: number[] = []; escort: number[] = []
  target = 0; land: Pt = { x: 0, y: 0 }
  expedition = false; trips = 0; expeditions = 0
  /** shores that would not do */
  private been: Pt[] = []
  private since = 0; private tries = 0; private tried = 0; private ordered = NONE; private looked = NONE
  private nextTrip = 0; private nextExpedition = 0
  private ward = 0; private posted = 0
  private wants = false; private envoyWants = false
  constructor(c: Commander) { this.c = c }

  /** he keeps the price of a mine over the sea in hand */
  get saves() { return this.wants || this.envoyWants }
  /** under way with troops or putting them ashore: his galleons go with it */
  get crossing(): Ship | null { return this.stage === 'crossing' || this.stage === 'landing' ? this.c.w.ship(this.ship) : null }

  private set(s: Stage) {
    if (s === 'idle' && this.expedition) { this.expedition = false; this.nextExpedition = this.c.clock + 45 }
    this.stage = s; this.since = this.tried = this.c.clock; this.tries = 0; this.been = []
  }
  private transports() { return this.c.w.ships.filter((s) => s.team === this.c.team && !s.dead && (s.kind === 'troopship' || s.kind === 'hulk')) }
  private lies(s: Ship) { const h = this.c.home; return !!h && s.landed && !!s.planks[0] && !this.c.over(h, s.planks[0]) }
  /** the ship for so many: a big party takes the larger, a small one the quicker */
  private best(n: number): Ship | null {
    let best: Ship | null = null, bs = -1
    for (const s of this.transports()) {
      const home = this.lies(s)
      if (n && !home) continue
      const v = (home ? 10 : 0) + (n > 24 ? s.plan.cap / 10 : s.kind === 'troopship' ? 2 : 1) + (s.id === this.ship ? 0.5 : 0)
      if (v > bs) { bs = v; best = s }
    }
    return best
  }
  /** off the squads' hands, or back to them */
  private take(ids: readonly number[]) { const c = this.c, s = new Set(ids); if (!s.size) return; c.pool = c.pool.filter((u) => !s.has(u.id)); for (const q of c.squads) q.units = q.units.filter((id) => !s.has(id)) }
  private release() { for (const u of this.c.men(this.party)) if (u.order.t === 'board' && u.order.id === this.ship) this.c.w.stop([u]); this.party = [] }
  private sail(s: Ship, p: Pt) { this.tried = this.c.clock; this.c.w.fleet.sail(s, p.x, p.y); return s.sailing || !!s.dock }
  private back(s: Ship) { const h = this.home, F = this.c.w.fleet; this.tried = this.c.clock; if (h && !(hyp(s.x - h.x, s.y - h.y) < DOCK && F.dock(s))) this.sail(s, h) }

  step() {
    const c = this.c, w = c.w, home = c.home
    if (!c.chart.several || !home) return
    const over = (p: Pt) => c.over(home, p), live = (l: number[]) => l.filter((id) => !!w.unit(id))
    let ship = w.ship(this.ship)
    if (ship && ship.team !== c.team) ship = null
    if (!ship) { ship = this.stage === 'idle' ? this.best(0) : null; this.ship = ship?.id ?? 0 }
    if (!this.home) {
      const h = w.fleet.harbour(c.team)
      if (ship && this.lies(ship)) this.home = { x: ship.x, y: ship.y }
      else if (h && c.clock > 20) this.home = { x: h.x, y: h.y }
    }
    // ---- those over the sea are not the squads'
    const back = (id: number) => { const u = w.unit(id)!; return !u.rider && !over(u) }
    this.party = live(this.party)
    this.ashore = live(this.ashore).filter((id) => !back(id))
    this.escort = live(this.escort).filter((id) => !back(id))
    const all = w.units.filter((u) => u.team === c.team && !u.dead && u.kind === 'builder'), near = all.filter((u) => !u.rider && !this.party.includes(u.id) && !over(u)), envoys = all.filter((u) => !u.rider && !this.party.includes(u.id) && over(u))
    for (const u of c.pool) if (over(u) && !this.party.includes(u.id) && !this.ashore.includes(u.id) && !this.escort.includes(u.id)) (envoys.some((e) => !c.over(e, u)) ? this.escort : this.ashore).push(u.id)
    this.take([...this.party, ...this.ashore, ...this.escort])
    this.envoys(envoys)
    this.fight()
    this.wants = false
    if (!ship) { if (this.stage !== 'idle') { this.release(); this.set('idle') } return }
    if (this.stage !== 'idle' && c.clock - this.since > 600) { this.release(); this.set('idle'); this.nextTrip = c.clock + c.p.regroup }
    const at = this.lies(ship)
    switch (this.stage) {
      case 'idle': this.rest(ship, at, near, envoys, all.length); break
      case 'boarding': this.boards(ship, at); break
      case 'crossing': this.crosses(ship, at); break
      case 'landing': this.lands(ship); break
      default: {
        if (ship.sailing || ship.dock) break
        if (at) {
          if (w.fleet.aboard(ship).length) w.fleet.unload(ship)
          const was = this.expedition
          this.party = []; this.trips++; this.set('idle')
          this.nextTrip = was ? Math.max(this.nextTrip, c.clock + 15) : c.clock + c.p.regroup
        } else if (c.clock - this.tried > 8) this.back(ship)
      }
    }
  }

  // ---------------------------------------------------------------- at home: whom to take, and where to
  private rest(ship: Ship, at: boolean, near: Unit[], envoys: Unit[], crew: number) {
    const c = this.c, w = c.w, home = c.home!, p = c.p
    if (!at) { if (!ship.sailing && !ship.dock && c.clock - this.tried > 12) this.back(ship); return }
    if (w.fleet.aboard(ship).length) { if (c.clock - this.tried > 6) { this.tried = c.clock; w.fleet.unload(ship) } return }
    if (c.posture === 'defend' || c.atHome || !this.home) return
    const body: Unit[] = []
    for (const s of c.squads) if (s.role === 'field' || s.role === 'reserve' || s.role === 'picket') for (const u of c.men(s.units)) if (!u.rider && !c.engaged(u) && share(u) > 0.5 && !c.over(home, u)) body.push(u)
    c.fit(body)
    // a mine over the sea first, when one is due: the economy standing, a Builder to spare, the price in hand, home kept defended
    const vein = c.clock >= Math.max(clamp(p.first * 0.6, 150, 300), this.nextExpedition) ? this.vein(envoys) : null
    if (vein) {
      const ready = c.count('farm') > 0 && c.count('barracks') > 0 && c.count('range') > 0, gold = this.pays(), n = clamp(p.escort + 1, 1, 3)
      const spare = near.length >= 2 || (p.builders <= 1 && near.length === 1 && crew < RULES.maxBuilders[c.realm.castleLevel - 1]), h = this.home
      const go = near.filter((u) => !(u.order.t === 'build' && w.building(u.order.id)?.done === false) && !u.queue.length && u.order.t !== 'board').sort((a, b) => hyp(a.x - h.x, a.y - h.y) - hyp(b.x - h.x, b.y - h.y) || a.id - b.id)[0]
      this.wants = ready && !gold && spare && !!go
      if (ready && gold && spare && go && body.length >= n + LEAST) {
        if (this.embark(ship, [go, ...body.slice(0, n)]) && this.party.includes(go.id)) { this.expedition = true; this.expeditions++; this.target = 0; this.land = vein; this.set('boarding'); return }
        this.release(); this.nextExpedition = c.clock + 30
      }
    }
    if (c.clock < Math.max(p.first, this.nextTrip)) return
    const better = this.best(body.length)
    if (better && better !== ship && !w.fleet.aboard(better).length) { ship = better; this.ship = better.id }
    if (body.length < clamp(wanted(c), LEAST, ship.plan.cap)) return
    // where to: a building of the foe's on a land that is not his Temple's first, the nearest; else his harbour
    const foe = c.theirs
    let target: Building | null = null, bd = 1e9
    for (const b of w.buildings) {
      const q = { x: b.hx, y: b.hy }
      if (b.team !== c.foe || !c.over(home, q) || (foe && !c.over(foe, q))) continue
      const d = hyp(b.cx - this.home.x, b.cy - this.home.y)
      if (d < bd) { bd = d; target = b }
    }
    const h = w.fleet.harbour(c.foe), to = target ? { x: (target as Building).hx, y: (target as Building).hy } : h ? { x: h.x, y: h.y } : foe ? { x: foe.x, y: foe.y } : null
    if (!to) return
    if (!this.embark(ship, body.slice(0, ship.plan.cap))) { this.nextTrip = c.clock + 20; return }
    this.target = (target as Building | null)?.id ?? 0; this.land = to
    c.did.crossings++
    this.set('boarding')
  }
  private pays() { const L = BUILDINGS.mine.levels[0], R = this.c.realm; return R.gold >= L.gold && R.food >= L.food }
  private embark(ship: Ship, us: Unit[]) {
    this.ordered = this.c.clock
    this.c.w.fleet.board(us, ship)
    this.party = us.filter((u) => u.order.t === 'board' && u.order.id === ship.id).map((u) => u.id)
    this.take(this.party)
    return this.party.length > 0
  }
  /** the best free vein on a land that is neither his own nor the foe's, with none of his Builders there */
  private vein(envoys: readonly Unit[]): Pt | null {
    const c = this.c, w = c.w, home = c.home!, foe = c.theirs, from = this.home ?? home
    let best: Pt | null = null, bs = -1
    w.map.meta.mines.forEach((m, i) => {
      const p = w.mineFront(m)
      if (!c.freeVein(i) || !c.over(home, p) || (foe && !c.over(foe, p)) || envoys.some((e) => !c.over(e, p))) return
      const f = c.field.at(c.field.foe, p.x, p.y)
      if (f >= c.field.at(c.field.own, p.x, p.y) + 1 && f >= 0.6) return
      const s = 1 / (1 + hyp(p.x - from.x, p.y - from.y) / 120)
      if (s > bs) { bs = s; best = p }
    })
    return best
  }

  // ---------------------------------------------------------------- the way over
  private boards(ship: Ship, at: boolean) {
    const c = this.c, w = c.w, F = w.fleet, aboard = (u: Unit) => u.rider?.ship === ship.id
    if (!at || (c.posture === 'defend' && c.atHome)) { if (ship.landed) F.unload(ship); this.release(); this.set('idle'); this.nextTrip = c.clock + 60; return }
    const us = c.men(this.party)
    if (c.clock - this.ordered > 12) {
      this.ordered = c.clock
      // (one whom a fight took off his errand)
      const again = us.filter((u) => !u.rider && !(u.order.t === 'board' && u.order.id === ship.id) && !c.engaged(u))
      if (again.length) F.board(again, ship)
    }
    const on = us.filter((u) => aboard(u) && u.rider!.st === 'seat'), all = on.length >= us.length, late = c.clock - this.since > (this.expedition ? 150 : 240)
    const enough = this.expedition ? on.some((u) => u.kind === 'builder') : on.length >= LEAST
    if ((all && us.length > 0) || (late && enough)) {
      for (const u of us) if (!aboard(u) && u.order.t === 'board') w.stop([u])
      this.party = us.filter(aboard).map((u) => u.id)
      if (this.sail(ship, this.land)) this.set('crossing')
      else { F.unload(ship); this.release(); this.set('idle'); this.nextTrip = c.clock + c.p.regroup }
    } else if (late || !us.length) { F.unload(ship); this.release(); this.set('idle'); this.nextTrip = c.clock + 60 }
  }
  private crosses(ship: Ship, at: boolean) {
    const c = this.c, F = c.w.fleet
    if (ship.sailing || ship.dock) return
    if (ship.landed && !at) { F.unload(ship); this.set('landing'); return }
    if (c.clock - this.tried <= 6) return
    // off the shore: a berth in reach, else one further along it, else the course again; after three tries home with them
    this.tried = c.clock
    if (F.dock(ship)) return
    let b = this.tries < 3 ? F.berthAt(ship, this.land.x, this.land.y, 60) : null
    if (b && hyp(b.x - ship.x, b.y - ship.y) > DOCK / 2 && this.sail(ship, b)) { this.tries++; return }
    // (a cliff there: the nearest open shore of that land)
    this.been.push({ x: ship.x, y: ship.y })
    b = this.tries < 3 ? F.beachAt(ship, this.land.x, this.land.y, 200, (p) => !c.over(this.land, p), this.been) : null
    if (b && this.sail(ship, b)) { this.tries++; return }
    if (++this.tries > 3 || !this.sail(ship, this.land)) { this.set('returning'); this.back(ship) }
  }
  private lands(ship: Ship) {
    const c = this.c, w = c.w, F = w.fleet
    if (F.aboard(ship).length && c.clock - this.since < 45) { if (ship.landed && c.clock - this.tried > 8) { this.tried = c.clock; F.unload(ship) } return }
    for (const u of c.men(this.party)) if (u.rider?.ship !== ship.id && u.kind !== 'builder') (this.expedition ? this.escort : this.ashore).push(u.id)
    this.party = this.party.filter((id) => w.unit(id)?.rider?.ship === ship.id)
    if (this.expedition) { this.looked = NONE; this.ward = 0 } else { this.ordered = NONE; c.waves++; w.emit({ e: 'wave', team: c.team }) }
    this.set('returning'); this.back(ship)
  }

  // ---------------------------------------------------------------- over there
  /** the landed go for the foe's nearest building on their land, one after another */
  private fight() {
    const c = this.c, w = c.w, us = c.men(this.ashore).filter((u) => !u.rider)
    if (!us.length || c.clock - this.ordered < 4) return
    this.ordered = c.clock
    const at = middle(us)
    let b = w.building(this.target)
    if (!b || b.team !== c.foe || c.over(at, { x: b.hx, y: b.hy })) {
      b = null
      let bd = 1e9
      for (const q of w.buildings) if (q.team === c.foe && !c.over(at, { x: q.hx, y: q.hy })) { const d = hyp(q.cx - at.x, q.cy - at.y) * (q.kind === 'castle' ? 1.5 : q.kind === 'tower' ? 1.25 : 1); if (d < bd) { bd = d; b = q } }
      this.target = b?.id ?? 0
    }
    if (!b) return
    const goal = c.chart.snap({ x: b.hx, y: b.hy }, 20, c.chart.land(at)), blades: Unit[] = [], bows: Unit[] = [], far: Unit[] = []
    for (const u of us) if (c.idle(u)) (hyp(u.x - goal.x, u.y - goal.y) < 6 + 0.6 * us.length || w.gapTo(b, u.x, u.y) < (u.r.ranged ? u.r.reach * 0.9 : 15) ? (u.r.ranged ? bows : blades) : far).push(u)
    for (const u of us) u.stance = 'aggressive'
    if (blades.length) w.attack(blades, b.id, false, 0, false, { auto: true, siege: b === c.theirs })
    if (bows.length) w.attack(bows, b.id, false, 0, false, { auto: true })
    if (far.length) w.move(far, goal.x, goal.y, true, false, undefined, LINE)
  }
  /** his Builders there claim the free veins of their land one after another; the guards keep by them */
  private envoys(us: readonly Unit[]) {
    const c = this.c, w = c.w
    if (c.clock - this.looked < 4) return
    this.looked = c.clock; this.envoyWants = false
    for (const e of us) {
      if (e.order.t !== 'idle' || e.queue.length) continue
      let best = -1, bd = 1e9
      w.map.meta.mines.forEach((m, i) => { const p = w.mineFront(m); if (!c.freeVein(i) || c.over(e, p)) return; const d = hyp(p.x - e.x, p.y - e.y); if (d < bd) { bd = d; best = i } })
      if (best < 0) continue
      if (!this.pays()) { this.envoyWants = true; continue }
      w.claim(c.team, best, [e])
    }
    const guards = c.men(this.escort).filter((u) => !u.rider)
    if (!guards.length) return
    const at = middle(guards)
    let ward: Unit | Building | null = null, bd = 1e9
    for (const e of us) { const d = hyp(e.x - at.x, e.y - at.y); if (!c.over(e, at) && d < bd) { bd = d; ward = e } }
    if (!ward) for (const b of w.buildings) if (b.team === c.team && !c.over({ x: b.hx, y: b.hy }, at)) { const d = hyp(b.cx - at.x, b.cy - at.y); if (d < bd) { bd = d; ward = b } }
    if (!ward) { this.ashore.push(...this.escort); this.escort = []; this.ward = 0; this.ordered = NONE; return }
    const W = ward as Unit | Building
    if (W.id !== this.ward || guards.length !== this.posted || guards.some((u) => c.idle(u) && hyp(u.x - W.x, u.y - W.y) > 25)) { w.command.guard(guards, W.id); this.ward = W.id; this.posted = guards.length }
  }
}
