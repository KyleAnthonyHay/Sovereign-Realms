// The enemy commander, after FVLCommander (VLEnemyAI.cpp, VLAISquads.cpp, VLAIFerry.cpp). At each look he takes in what his men,
// walls and ships see, remembers it, raises buildings and troops, weighs six postures, and gives his squads their tasks.
// The work of one look is spread over the steps that follow it, so that no step grows long. Everything here runs in every
// browser of a battle and once more when a kept one is run again: only the world, its dice and src/core/det.ts are asked.
import { atan2, cos, hyp, sin } from '../../core/det.ts'
import type { Difficulty } from '../../core/rules.ts'
import type { Building, Unit, World } from '../world.ts'
import { Navy } from '../navy.ts'
import { Chart, Influence, Ways, type Place, type Pt } from './chart.ts'
import { PROFILE, clamp, power, share, strikes, sum, wallPower, type Profile } from './profile.ts'
import { observe, reckon, track, type Group, type Loss, type Sighting } from './watch.ts'
import { build, recruit, runSearch, siege, spy, upgrades, type Search } from './economy.ts'
import { choose } from './strategy.ts'
import { manage, run, type Squad } from './squads.ts'
import { micro } from './micro.ts'
import { Ferry } from './ferry.ts'

export const POSTURES = ['expand', 'defend', 'contest', 'harass', 'attack', 'regroup'] as const
export type Posture = (typeof POSTURES)[number]

export class Commander {
  readonly w: World
  readonly team: 0 | 1
  readonly foe: 0 | 1
  readonly p: Profile
  readonly level: Difficulty
  readonly navy: Navy
  readonly chart: Chart
  readonly field: Influence
  readonly ways: Ways
  readonly ferry: Ferry
  clock = 0
  private thinkAt: number
  private microAt = 0
  private stage = 0
  strategyAt = 1

  // ---- what he knows (watch.ts)
  readonly seen = new Map<number, Sighting>()
  foeBows = 0.5
  /** what he takes the foe's whole army to be worth */
  estimate = 5 + 3 * 1.019
  groups: Group[] = []
  threat = 0; threatAt: Pt; atHome = false; threatSince = -1; lastFoe = -1000; foeAttacks = 0
  raided = -1000; raidedAt: Pt = { x: 0, y: 0 }
  losses: Loss[] = []
  readonly hits = new Map<number, number>()
  readonly roll = new Map<number, number>()

  // ---- what he makes of it (strategy.ts)
  army: Unit[] = []; pool: Unit[] = []
  strength = 0; ratio = 1
  posture: Posture = 'expand'; postureSince = 0
  readonly worth: Record<Posture, number> = { expand: 0, defend: 0, contest: 0, harass: 0, attack: 0, regroup: 0 }
  contested = -1; veins = 0
  /** a way he wants to know is not worked out yet: he weighs it all again at the next look */
  asked = false

  // ---- his squads (squads.ts, attack.ts, micro.ts)
  squads: Squad[] = []; squadId = 1
  readonly stuck = new Map<number, Pt>()
  readonly moved = new Map<number, { x: number; y: number; t: number }>()
  readonly turned = new Map<number, number>()
  readonly kited = new Map<number, number>()
  nextWave: number; nextRaid: number; waves = 0; raids = 0; reinforced = -100
  /** how often he did what: for the tests */
  readonly did = { attacks: 0, raids: 0, ended: 0, intercepts: 0, focus: 0, kites: 0, pulled: 0, recalled: 0, crossings: 0 }
  /** what his attacks and raids ended by */
  readonly ends: Record<string, number> = {}

  // ---- his realm (economy.ts)
  blades = 0.55; buildAt = 2; buildStep = 0; readonly blocked = new Map<string, number>(); siegeAt = 0; spyAt = 0
  search: Search | null = null
  private places = { version: -1, muster: { x: 0, y: 0 } as Pt }

  constructor(w: World, team: number, level: Difficulty = w.difficulty) {
    this.w = w; this.team = team as 0 | 1; this.foe = (1 - team) as 0 | 1; this.level = level; this.p = PROFILE[level]
    this.chart = new Chart(w); this.field = new Influence(w.map.half); this.ways = new Ways(w); this.ferry = new Ferry(this); this.navy = new Navy(w, team, this)
    w.led[team] = true
    this.thinkAt = w.random() * this.p.think
    this.nextWave = this.jitter(this.p.first); this.nextRaid = this.p.firstRaid
    this.threatAt = this.muster()
    w.realms[team].scale = this.p.income
  }

  step(dt: number) {
    const w = this.w
    if (w.cheat?.hold[this.team]) return
    if (w.over >= 0 || !this.home) return          // (once it is decided he gives no more orders)
    this.clock += dt; this.thinkAt -= dt; this.microAt -= dt
    // (no scout boat nor galleon before a mine, a Barracks and a Range are laid: where a realm starts without a mine the boat's
    // price is the Barracks')
    this.navy.step(dt, (this.posture === 'defend' && this.atHome) || this.ferry.saves || !this.count('mine') || !this.count('barracks') || !this.count('range'))
    if (this.stage) { this.think(); return }
    if (this.thinkAt <= 0) { this.thinkAt += this.p.think; this.stage = 1; this.think(); return }
    if (this.p.micro && this.microAt <= 0) { this.microAt = this.p.micro; micro(this); return }
    if (this.search) runSearch(this)
  }
  /** one part of a look */
  private think() {
    const w = this.w
    switch (this.stage++) {
      case 1: this.rally(); this.strength = sum(this.army); observe(this); break
      case 2: track(this); reckon(this); break
      case 3: upgrades(this); recruit(this); spy(this); siege(this); break
      case 4: build(this); break
      case 5:
        if (this.clock < this.strategyAt) { this.stage = 7; this.stand(); break }
        this.strategyAt = this.clock + this.p.strategy; this.asked = false
        choose(this)
        if (this.asked) this.strategyAt = this.clock
        break
      default: this.stand()
    }
    if (w.over >= 0) this.stage = 0
  }
  private stand() {
    this.stage = 0
    this.rally(); this.ferry.step(); manage(this); run(this)
    const f = this.squad('field')
    // (a clock set far off while an attack was out, and the attack gone by some other way)
    if (this.nextWave - this.clock > Math.max(this.p.first, this.p.regroup) * 1.5 && !this.attacking && !(f && f.departs > 0)) this.nextWave = this.clock + this.jitter(this.p.regroup)
  }
  /** who serves: the army, and those of it free for the squads */
  private rally() {
    const w = this.w
    this.army = []; this.pool = []
    for (const u of w.units) {
      if (u.dead || u.team !== this.team || u.kind === 'builder' || u.kind === 'spy' || u.r.siege || u.r.mount) continue
      this.army.push(u)
      const s = this.stuck.get(u.id)
      if (s) { if (hyp(u.x - s.x, u.y - s.y) > 3) this.stuck.delete(u.id); else continue }
      if (!u.rider && u.order.t !== 'board' && !u.ctrl) this.pool.push(u)
    }
    for (const m of [this.stuck, this.moved, this.turned, this.kited]) for (const id of m.keys()) if (!w.unit(id)) m.delete(id)
  }

  // ---------------------------------------------------------------- his realm and the foe's
  get home(): Building | null { return this.w.realms[this.team].castle }
  get theirs(): Building | null { return this.w.realms[this.foe].castle }
  get realm() { return this.w.realms[this.team] }
  count(k: Building['kind'], team: number = this.team) { let n = 0; for (const b of this.w.buildings) if (b.team === team && b.kind === k) n++; return n }
  jitter(x: number) { return x * (0.55 + this.w.random() * 0.95) }
  squad(role: Squad['role']) { return this.squads.find((s) => s.role === role) }
  /** an attack or a raid is out: what the HUD tells */
  get attacking() { return this.squads.some((s) => (s.task === 'attack' || s.task === 'raid') && s.units.length > 0) }
  /** his land's share of the way between the Temples: 0 his own, 1 the foe's */
  along(p: Pt) { const a = this.chart.along(p); return this.team ? 1 - a : a }
  forward(): { x: number; y: number } { const h = this.home ?? this.chart.castle[this.team], f = this.theirs ?? this.chart.castle[this.foe], dx = f.x - h.x, dy = f.y - h.y, l = hyp(dx, dy) || 1; return { x: dx / l, y: dy / l } }
  freeVein(i: number) { return i >= 0 && !this.w.buildings.some((b) => b.mine === i) }
  get region() { const h = this.home; return h ? this.chart.land({ x: h.hx, y: h.hy }) || this.w.region : this.w.region }
  snap(p: Pt, r = 40) { return this.chart.several ? this.chart.snap(p, r, this.region) : this.chart.snap(p, r) }
  over(a: Pt, b: Pt) { return this.chart.over(a, b) }

  // ---------------------------------------------------------------- strength
  /** all of the foe's within so many metres, seen or not, and the walls that strike there */
  against(p: Pt, r: number) {
    const w = this.w
    let s = 0
    for (const u of w.around(p.x, p.y, r, this.foe)) if (!u.under) s += power(u)
    for (const b of w.buildings) if (b.team === this.foe && b.done && (b.kind === 'tower' || b.kind === 'castle') && w.gapTo(b, p.x, p.y) < strikes(w, b) + 3) s += wallPower(w, b)
    return s
  }
  /** what he expects to meet at a place */
  defence(p: Pt, seenOnly: boolean) {
    const w = this.w, c = this.theirs
    let s = 0, known = 0
    for (const g of this.seen.values()) {
      const d = hyp(g.x - p.x, g.y - p.y); known += g.power
      s += g.power * (seenOnly ? (d < 30 ? 1 : 0) : 1 - 0.85 * clamp((d - 25) / 65, 0, 1))
    }
    if (!seenOnly && c) s += Math.max(0, this.estimate - known) * (0.9 - 0.65 * clamp((hyp(c.x - p.x, c.y - p.y) - 20) / 70, 0, 1))
    for (const b of w.buildings) if (b.team === this.foe && b.done && (b.kind === 'tower' || b.kind === 'castle') && w.gapTo(b, p.x, p.y) < strikes(w, b) + 4) s += wallPower(w, b)
    return s
  }
  /** the foe's wall that strikes there, or null */
  reach(p: Pt, margin: number): Building | null {
    const w = this.w
    for (const b of w.buildings) if (b.team === this.foe && b.done && (b.kind === 'tower' || b.kind === 'castle' || b.kind === 'cattower') && w.gapTo(b, p.x, p.y) < strikes(w, b) + margin) return b
    return null
  }
  /** back toward home until no wall of the foe's strikes there */
  clearOf(p: Pt): Pt {
    const h = this.home
    let q = p
    for (let i = 0; h && i < 14 && this.reach(q, 3.5); i++) { const d = hyp(h.x - q.x, h.y - q.y) || 1; q = { x: q.x + ((h.x - q.x) / d) * 7, y: q.y + ((h.y - q.y) / d) * 7 } }
    return q === p ? p : this.snap(q, 30)
  }

  // ---------------------------------------------------------------- places
  /** before a building's door; and five metres out from its plot */
  door(b: Building): Pt { return this.snap({ x: b.hx, y: b.hy }, 20) }
  front(b: Building): Pt { return this.snap({ x: b.hx + sin(b.yaw) * 3.4, y: b.hy - cos(b.yaw) * 3.4 }) }
  /** where he gathers: the map's place for it, on open ground */
  muster(): Pt {
    if (this.places.version !== this.w.navVersion) {
      const s = this.w.map.meta.teams[this.team].start
      this.places = { version: this.w.navVersion, muster: this.open({ x: s[0], y: s[1] }) }
    }
    return this.places.muster
  }
  /** a spot with a metre of room about every plot */
  open(p: Pt): Pt {
    const w = this.w, ok = (q: Pt) => !w.buildings.some((b) => w.gapTo(b, q.x, q.y) < 1 && b.kind !== 'mine')
    if (ok(p)) return this.snap(p)
    for (let r = 1.5; r <= 30; r += 1.5) for (let k = 0; k < 12; k++) { const a = (6.283185 * k) / 12, q = { x: p.x + cos(a) * r, y: p.y + sin(a) * r }; if (ok(q) && w.nav.free(w.nav.cell(q.x, q.y)) && w.nav.region[w.nav.cell(q.x, q.y)] === this.region) return q }
    return this.snap(p)
  }
  /** his own end of the crossing, or his forward ground: where the army stands while nothing else calls */
  outpost(): Pt {
    const h = this.home ?? this.chart.castle[this.team], far = this.chart.castle[this.foe]
    let best: Place | null = null
    for (const q of this.chart.places) if (q.kind === 'crossing' && (!best || q.off < best.off)) best = q
    let p = (best as Place | null)?.end[this.team]
    if (!p || hyp(p.x - h.x, p.y - h.y) > this.chart.gap * 0.62) p = this.snap({ x: h.x + (far.x - h.x) * 0.33, y: h.y + (far.y - h.y) * 0.33 })
    p = this.snap(this.toward(p, h, 7), 20)
    p = this.chart.high(p, 9, this.region)
    if (this.chart.several && this.over(h, p)) { const r = this.w.map.meta.teams[this.team].rally; return this.snap({ x: r[0], y: r[1] }, 20) }
    return this.open(this.clearOf(p))
  }
  toward(p: Pt, q: Pt, d: number): Pt { const l = hyp(q.x - p.x, q.y - p.y) || 1; return { x: p.x + ((q.x - p.x) / l) * d, y: p.y + ((q.y - p.y) / l) * d } }
  /** under his tower nearest the muster, on the foe's side of it: where the beaten gather */
  shelter(): Pt {
    const m = this.muster(), f = this.forward()
    let best: Building | null = null, bd = 70
    for (const b of this.w.buildings) if (b.team === this.team && b.done && b.kind === 'tower') { const d = hyp(b.cx - m.x, b.cy - m.y); if (d < bd) { bd = d; best = b } }
    return best ? this.snap({ x: best.cx + f.x * 9, y: best.cy + f.y * 9 }, 30) : m
  }
  /** the best point of the map to hold with so much strength */
  contest(strength: number): { i: number; at: Pt; score: number } {
    const h = this.home, crown = this.chart.places.some((p) => p.kind === 'crown'), out = { i: -1, at: { x: 0, y: 0 } as Pt, score: 0 }
    if (!h) return out
    this.chart.places.forEach((p, i) => {
      if (p.kind === 'flank' || this.over(h, p)) return
      let v = p.value, at: Pt = p
      if (p.kind === 'crown') at = this.chart.high(this.snap(this.toward(p, h, 8), 12), 9, this.region)
      else if (p.kind === 'crossing') { if (crown) at = p.end[this.team] }
      else if (p.kind === 'vein') { at = this.snap(this.toward(p, h, 14), 20); const b = this.w.buildings.find((q) => q.mine === p.mine); if (b) v *= b.team === this.team ? 1.15 : 0.4 }
      if (this.reach(at, 4)) return
      const odds = strength / (this.field.most(this.field.foe, at.x, at.y, 25) * 1.2 + 0.5), a = this.along(p)
      const s = (v * clamp((odds - 0.6) / 0.8, 0, 1) * (a > 0.66 ? 0.35 : a > 0.55 ? 0.75 : 1)) / (1 + hyp(h.x - at.x, h.y - at.y) / 300)
      if (s > out.score) { out.score = s; out.i = i; out.at = at }
    })
    return out
  }
  /** the round of the patrol: before each of his buildings near the Temple, by their bearing from it */
  beat(): Pt[] {
    const h = this.home, w = this.w
    if (!h) return []
    const all: { a: number; p: Pt }[] = [], add = (p: Pt) => { if (!all.some((q) => hyp(q.p.x - p.x, q.p.y - p.y) < 15)) all.push({ a: atan2(p.y - h.y, p.x - h.x), p }) }
    add(this.muster())
    for (const b of w.buildings) {
      if (b.team !== this.team || b.kind === 'castle' || w.gapTo(b, h.x, h.y) > this.p.patrolR || this.over(h, { x: b.hx, y: b.hy })) continue
      const p = this.clearOf(this.front(b))
      if (hyp(p.x - h.x, p.y - h.y) > 12) add(p)
    }
    if (all.length < 2) { const f = this.outpost(); add(this.snap({ x: h.x + (f.x - h.x) * 0.45, y: h.y + (f.y - h.y) * 0.45 }, 30)) }
    all.sort((a, b) => a.a - b.a || a.p.x - b.p.x)
    while (all.length > 7) all.splice(all.length >> 1, 1)
    return all.map((q) => q.p)
  }
  /** fights, or goes at what he was told to strike */
  engaged(u: Unit) { return !!this.w.mark(u.target) || (u.order.t === 'attack' && !!this.w.mark(u.order.id)) }
  busy(u: Unit) { return (u.order.t !== 'idle' && !(u.order.t === 'move' && !!u.order.home)) || u.queue.length > 0 || this.w.command.chainOf(u) !== null }
  idle(u: Unit) { return !this.engaged(u) && !this.busy(u) }
  men(ids: readonly number[]) { const out: Unit[] = []; for (const i of ids) { const u = this.w.unit(i); if (u) out.push(u) } return out }
  /** the healthiest first */
  fit(us: Unit[]) { return us.sort((a, b) => share(b) - share(a) || a.id - b.id) }
}
export const middle = (us: readonly { x: number; y: number }[]): Pt => { let x = 0, y = 0; for (const u of us) { x += u.x; y += u.y } return us.length ? { x: x / us.length, y: y / us.length } : { x: 0, y: 0 } }
