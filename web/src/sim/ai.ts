// The enemy commander: what he builds, whom he trains, when he comes. Timings and odds as FVLAIProfile has them.
import { atan2, cos, hyp, sin } from '../core/det.ts'
import { BUILDINGS, RULES, TROOPS, farmLimit, type BuildingKind, type Difficulty, type UnitKind } from '../core/rules.ts'
import { Navy } from './navy.ts'
import type { Building, Unit, World } from './world.ts'

interface Profile {
  first: number; advantage: number; regroup: number; cap: number; grow: number; max: number; raids: boolean; firstRaid: number; raidEvery: number; raidSize: number
  income: number; queue: number; think: number; retreat: number; upgrades: boolean; builders: number; cadence: number; reaction: number; guard: number; pull: number; push: number
}
const PROFILE: Record<Difficulty, Profile> = {
  0: { first: 420, advantage: 2, regroup: 153, cap: 5, grow: 2, max: 14, raids: false, firstRaid: 1e9, raidEvery: 1e9, raidSize: 0, income: 0.6, queue: 1, think: 1.5, retreat: 0.9, upgrades: false, builders: 1, cadence: 8, reaction: 5, guard: 1, pull: 0, push: 2400 },
  1: { first: 240, advantage: 1.5, regroup: 90, cap: 8, grow: 3, max: 24, raids: true, firstRaid: 360, raidEvery: 120, raidSize: 3, income: 0.9, queue: 2, think: 1, retreat: 0.7, upgrades: true, builders: 2, cadence: 4, reaction: 2, guard: 3, pull: 0.22, push: 1500 },
  2: { first: 144, advantage: 1.15, regroup: 40, cap: 10, grow: 4, max: 40, raids: true, firstRaid: 144, raidEvery: 60, raidSize: 4, income: 1, queue: 2, think: 0.6, retreat: 0.55, upgrades: true, builders: 3, cadence: 2, reaction: 0.6, guard: 3, pull: 0.3, push: 1200 },
}
export const power = (u: Unit) => (u.kind === 'builder' ? 0 : u.kind === 'spy' ? 0.08 : (Math.sqrt((u.r.hp * u.r.dmg) / u.r.every) * (u.r.ranged ? 1.5 : 1)) / 80.6) * (0.35 + (0.65 * u.hp) / u.r.hp)

export class Commander {
  readonly w: World
  readonly team: number
  readonly p: Profile
  private clock = 0
  private laid = -99
  private nextWave: number
  private nextRaid: number
  private waves = 0
  private attack: number[] = []
  private raid: number[] = []
  private goal: Building | null = null
  private alarm = 0
  private lostMines = new Map<number, number>()
  private defending = false
  readonly navy: Navy

  constructor(w: World, team: number) {
    this.w = w; this.team = team; this.p = PROFILE[w.difficulty]; this.navy = new Navy(w, team)
    this.nextWave = this.p.first * (0.9 + w.random() * 0.2); this.nextRaid = this.p.firstRaid
    w.realms[team].scale = this.p.income
  }

  step(dt: number) {
    if (this.w.cheat?.hold[this.team]) return
    if (this.w.over < 0 && this.w.realms[this.team].castle) this.navy.step(dt, this.defending)
    if ((this.clock += dt) < this.p.think || this.w.over >= 0) return          // (once it is decided he gives no more orders)
    this.clock = 0
    const w = this.w, mine = w.units.filter((u) => u.team === this.team && !u.dead), home = w.realms[this.team].castle
    if (!home) return
    this.economy(home, mine)
    this.recruit(home, mine)
    this.war(home, mine)
  }

  private count(k: BuildingKind) { return this.w.buildings.filter((b) => b.team === this.team && b.kind === k).length }

  private economy(home: Building, mine: Unit[]) {
    const w = this.w, R = w.realms[this.team], p = this.p
    const builders = mine.filter((u) => u.kind === 'builder'), sites = w.buildings.filter((b) => b.team === this.team && !b.done)
    if (builders.length < Math.min(p.builders, RULES.maxBuilders[R.castleLevel - 1]) && !home.queue.includes('builder')) w.train(home, 'builder')
    for (const s of sites) if (!builders.some((u) => u.order.t === 'build' && u.order.id === s.id)) { const f = builders.find((u) => u.order.t !== 'build'); if (f) w.build([f], s.id) }
    for (const b of w.buildings) if (b.team === this.team && b.done && b.hp < w.maxHp(b) * 0.7 && w.time - b.hurtAt > 8 && !builders.some((u) => u.order.t === 'build')) { const f = builders.find((u) => u.order.t === 'idle'); if (f) w.build([f], b.id) }
    if (w.time - home.hurtAt > 10 && w.cornerCost(home) && R.gold >= w.cornerCost(home) + 100) w.payCorners(home)
    if (home.corners.some((c) => c.paid) && !builders.some((u) => u.order.t === 'build' && u.order.id === home.id)) { const f = builders.find((u) => u.order.t !== 'build'); if (f) w.build([f], home.id) }
    if (!builders.length || sites.length >= builders.length || w.time - this.laid < p.cadence) return
    const has = (k: BuildingKind) => this.count(k), pay = (k: BuildingKind) => { const L = BUILDINGS[k].levels[0]; return R.gold >= L.gold + this.navy.save.gold && R.food >= L.food + this.navy.save.food }
    // first gold, then men, then bread, then the rest: what is wanted next is saved for
    const want: (BuildingKind | 'up')[] = []
    const mines = has('mine'), farms = has('farm')
    if (mines < 1) want.push('mine')
    if (!has('barracks')) want.push('barracks')
    if (mines < 2) want.push('mine')
    if (farms < 3) want.push('farm')
    if (!has('range')) want.push('range')
    if (farms < 4 || (R.pop > R.popCap - 4 && farms < farmLimit(R.castleLevel) && R.housing < R.ceiling)) want.push('farm')
    if (w.time > 260 && has('tower') < (w.difficulty === 0 ? 1 : 3)) want.push('tower')
    if (p.upgrades && w.time > 200) want.push('up')
    if (mines < 3 && w.difficulty > 0 && w.time > 420) want.push('mine')
    if (R.castleLevel >= 4 && !has('workshop')) want.push('workshop')
    if (R.gold > R.goldCap * 0.8 && has('treasury') < 1) want.push('treasury')
    if (R.food > R.foodCap * 0.8 && has('granary') < 1) want.push('granary')
    const k = want[0]
    if (!k) { if (p.upgrades) this.raise(home); return }
    if (k === 'up') { this.raise(home); if (want[1] && want[1] !== 'up' && pay(want[1])) this.lay(want[1], home, builders); return }
    if (pay(k)) this.lay(k, home, builders)
  }

  private raise(home: Building) {
    const w = this.w, R = w.realms[this.team], own = w.buildings.filter((b) => b.team === this.team && b.done && !b.up)
    const list: Building[] = [...own.filter((b) => b.kind === 'mine'), ...(R.pop > R.popCap - 8 || w.time > 500 ? [home] : []), ...own.filter((b) => b.kind === 'farm'), ...own.filter((b) => b.kind === 'barracks' || b.kind === 'range'), home]
    for (const b of list) if (!w.canUpgrade(b) && w.upgradeCost(b)!.gold < (R.gold - this.navy.save.gold) * 0.85) { w.upgrade(b); return }
  }

  private lay(k: BuildingKind, home: Building, builders: Unit[]) {
    const w = this.w, idle = builders.filter((u) => u.order.t !== 'build'), who = idle.length ? [idle[0]] : []
    if (k === 'mine') {
      const free = w.map.meta.mines.map((m, i) => ({ i, d: hyp(m.p[0] - home.x, m.p[1] - home.y) + 160 * (this.lostMines.get(i) ?? 0) })).filter((m) => !w.buildings.some((b) => b.mine === m.i)).sort((a, b) => a.d - b.d)[0]
      if (free && typeof w.claim(this.team, free.i, who) !== 'string') { this.laid = w.time; this.lostMines.set(free.i, (this.lostMines.get(free.i) ?? 0) + 1) }
      return
    }
    // round the castle, wider and wider; its towers toward the foe
    const foe = w.realms[1 - this.team].castle, toFoe = foe ? atan2(foe.y - home.y, foe.x - home.x) : 0
    for (let t = 0; t < 40; t++) {
      const r = 24 + t * 1.1 + w.random() * 8, a = k === 'tower' ? toFoe + (w.random() - 0.5) * 2.4 : w.random() * 6.283
      const x = Math.round((home.cx + cos(a) * r) * 2) / 2, y = Math.round((home.cy + sin(a) * r) * 2) / 2, yaw = (Math.round(w.random() * 3) * Math.PI) / 2
      if (w.canPlace(k, x, y, yaw, this.team)) continue
      const c = w.nav.cell(x, y)
      if (w.nav.region[c] !== w.region) continue
      if (typeof w.place(this.team, k, x, y, yaw, who) !== 'string') { this.laid = w.time; return }
    }
  }

  private recruit(home: Building, mine: Unit[]) {
    const w = this.w, R = w.realms[this.team], p = this.p, S = this.navy.save
    // (while he saves for a galleon only what is over is spent)
    if (S.gold && (R.gold < S.gold || R.food < S.food + 60)) return
    const count = (k: UnitKind) => mine.filter((u) => u.kind === k).length
    // (what the next building costs is not eaten by the barracks' food: they spend food, buildings gold)
    const foes = w.units.filter((u) => u.team !== this.team && !u.dead && w.sees(this.team, u)), bows = foes.filter((u) => u.r.ranged).length / Math.max(1, foes.length)
    const share = 0.58 + (bows - 0.4) * 0.3
    for (const b of w.buildings) {
      if (b.team !== this.team || !b.done || b.queue.length >= p.queue) continue
      if (b.kind === 'barracks') { const m = count('swordsman') + count('spearman'), a = count('archer') + count('longbowman'); if (m <= (m + a + 1) * share || !this.count('range')) { if (b.level < 3 || w.random() < 0.6 || w.train(b, 'spearman')) w.train(b, 'swordsman') } }
      if (b.kind === 'range') { const m = count('swordsman') + count('spearman'), a = count('archer') + count('longbowman'); if (a <= (m + a + 1) * (1 - share)) { if (b.level < 3 || w.random() < 0.5 || w.train(b, 'longbowman')) w.train(b, 'archer') } }
      if (b.kind === 'workshop' && count('catapult') < 3) w.train(b, 'catapult')
    }
    if (w.heroes[this.team] && w.difficulty > 0 && R.castleLevel >= 3 && R.gold > 1700 && !count('jonathan')) w.train(home, 'jonathan')
  }

  private war(home: Building, mine: Unit[]) {
    const w = this.w, p = this.p, army = mine.filter((u) => u.kind !== 'builder' && u.kind !== 'spy')
    const foes = w.units.filter((u) => u.team !== this.team && !u.dead && u.kind !== 'builder' && w.sees(this.team, u))
    const own = w.buildings.filter((b) => b.team === this.team)
    const inRaid = new Set(this.raid), inWave = new Set(this.attack)
    const rest = army.filter((u) => !inWave.has(u.id) && !inRaid.has(u.id))
    // foes at home
    const near = foes.filter((f) => own.some((b) => hyp(b.cx - f.x, b.cy - f.y) < 34))
    if (near.length) {
      this.alarm += p.think
      if (this.alarm >= p.reaction) {
        const at = near[0], danger = near.reduce((s, u) => s + power(u), 0), here = rest.reduce((s, u) => s + power(u), 0)
        this.defending = true
        for (const u of rest) if (u.order.t !== 'attack' && !w.unit(u.target) && hyp(u.x - at.x, u.y - at.y) > 10) w.move([u], at.x + (w.random() - 0.5) * 6, at.y + (w.random() - 0.5) * 6, true)
        if (danger > here * 1.2 && this.attack.length && hyp(at.x - home.x, at.y - home.y) < 60) { const back = army.filter((u) => inWave.has(u.id)); w.move(back, at.x, at.y, true); this.attack = [] }
      }
    } else {
      this.alarm = 0
      if (this.defending) { this.defending = false; const q = this.gather(home); w.move(rest.filter((u) => u.kind !== 'king'), q.x, q.y, true) }
      const q = this.gather(home), lost = rest.filter((u) => u.order.t === 'idle' && !w.unit(u.target) && hyp(u.x - q.x, u.y - q.y) > 28)
      if (lost.length) w.move(lost, q.x, q.y, true)
    }
    // the hurt go home
    if (p.pull) for (const u of army) if (u.hp < u.r.hp * p.pull && u.order.t !== 'move' && !u.r.siege && hyp(u.x - home.x, u.y - home.y) > 50 && w.time - u.hurtAt < 3 && w.random() < 0.25) { w.move([u], home.hx, home.hy, false); this.attack = this.attack.filter((i) => i !== u.id) }

    this.attack = this.attack.filter((i) => w.unit(i)); this.raid = this.raid.filter((i) => w.unit(i))
    const foeCastle = w.realms[1 - this.team].castle
    if (!foeCastle) return
    if (this.attack.length) {
      const us = army.filter((u) => this.attack.includes(u.id)), cx = us.reduce((s, u) => s + u.x, 0) / us.length, cy = us.reduce((s, u) => s + u.y, 0) / us.length
      const strong = us.reduce((s, u) => s + power(u), 0), against = foes.filter((f) => hyp(f.x - cx, f.y - cy) < 38).reduce((s, u) => s + power(u), 0)
      if (against > 1.5 && strong < against * p.retreat && w.time < p.push * 1.4) { const q = this.gather(home); w.move(us, q.x, q.y, false); this.attack = []; this.nextWave = w.time + p.regroup; return }
      if (!this.goal || this.goal.dead) this.goal = this.pickGoal(cx, cy)
      // (those who have come to a stand go on; the head waits for the tail)
      const g = this.goal, idle = us.filter((u) => u.order.t === 'idle' && !w.unit(u.target) && !w.building(u.target))
      const tail = us.filter((u) => hyp(u.x - cx, u.y - cy) > 45).length
      if (idle.length && (idle.length > us.length * 0.5 || !tail)) w.attack(idle.filter((u) => hyp(u.x - g.cx, u.y - g.cy) < 30), g.id, false, 0, false, { auto: true }), w.move(idle.filter((u) => hyp(u.x - g.cx, u.y - g.cy) >= 30), g.hx, g.hy, true)
      return
    }
    if (w.time < this.nextWave || near.length) { this.sendRaid(rest, near.length > 0); return }
    const guard = rest.filter((u) => u.kind === 'king').concat(rest.filter((u) => u.kind !== 'king').slice(0, p.guard)), able = rest.filter((u) => !guard.includes(u))
    const cap = Math.min(p.max, p.cap + p.grow * this.waves), have = able.reduce((s, u) => s + power(u), 0)
    const theirs = Math.max(4, w.units.filter((u) => u.team !== this.team && !u.dead).reduce((s, u) => s + power(u), 0)) * (0.55 + 0.1 * this.p.advantage)
    const waited = w.time - this.nextWave
    if (able.length >= Math.min(cap, 4 + this.waves * 2) && (have > theirs * p.advantage * 0.6 || waited > 75 || w.time > p.push)) {
      const us = able.sort((a, b) => power(b) - power(a)).slice(0, cap)
      this.attack = us.map((u) => u.id); this.waves++; this.nextWave = w.time + p.regroup + 60
      this.goal = this.pickGoal(home.x, home.y)
      for (const u of us) u.stance = 'aggressive'
      w.move(us, this.goal.hx, this.goal.hy, true)
      w.emit({ e: 'wave', team: this.team })
    } else this.sendRaid(rest, false)
  }

  private sendRaid(rest: Unit[], busy: boolean) {
    const w = this.w, p = this.p
    if (!p.raids || busy || this.raid.length || w.time < this.nextRaid) return
    const able = rest.filter((u) => u.kind !== 'king' && !u.r.siege), soft = w.buildings.filter((b) => b.team !== this.team && (b.kind === 'mine' || b.kind === 'farm')), t = soft.length ? soft[Math.floor(w.random() * soft.length)] : undefined
    if (able.length < p.raidSize + p.guard || !t) return
    const us = able.slice(0, p.raidSize)
    this.raid = us.map((u) => u.id); this.nextRaid = w.time + p.raidEvery
    w.move(us, t.hx, t.hy, true)
  }

  private gather(home: Building) {
    const foe = this.w.realms[1 - this.team].castle, m = this.w.map.meta.teams[this.team].rally
    return foe ? { x: m[0], y: m[1] } : { x: home.hx, y: home.hy }
  }
  private pickGoal(x: number, y: number): Building {
    const all = this.w.buildings.filter((b) => b.team !== this.team)
    const f = (b: Building) => hyp(b.cx - x, b.cy - y) + (b.kind === 'castle' ? (this.w.time > this.p.push ? -400 : 30) : b.kind === 'tower' ? 45 : 0)
    return all.sort((a, b) => f(a) - f(b))[0]
  }
}
export const cost = (k: UnitKind) => TROOPS[k]
