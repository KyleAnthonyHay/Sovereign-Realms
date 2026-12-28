// The battle: troops, buildings, arrows, economy, sight. Runs at a fixed 20 steps a second, knows nothing of the screen.
import { atan2, cos, hyp, sin, sq } from '../core/det.ts'
import type { GameMap, Mine } from '../core/map.ts'
import { Command, slots, type Shape } from './command.ts'
import { DX, DY, FAR, NavGrid, distances } from '../core/nav.ts'
import { hullOnPath } from './deckfire.ts'
import { Fleet, type Mark, type Rider, type Ship } from './fleet.ts'
import { wadePace } from './wade.ts'
import { cheats, type Cheat } from './dev.ts'
import { MOUNT, Mounts, type Fly } from './mounts.ts'
import { BUILDINGS, RULES, SINGLE, TROOPS, farmLimit, type BuildingKind, type Difficulty, type Level, type Stance, type Troop, type UnitKind } from '../core/rules.ts'

export const DT = 0.05
export type Order =
  | { t: 'idle' } | { t: 'move' | 'amove'; x: number; y: number; f: Field | null; run?: boolean; walk?: boolean; face?: number; way?: [number, number][] }
  | { t: 'attack'; id: number }
  | { t: 'build'; id: number } | { t: 'board'; id: number; plank: number; raid: boolean }
  | { t: 'mount'; id: number } | { t: 'pray' } | { t: 'fell'; i: number }
export interface Field { key: string; goals: number[]; dist: Uint16Array | null; version: number; used: number }

/** seconds a player's archer takes to reach for an arrow, nock it and draw */
export const drawOf = (k: UnitKind) => (k === 'longbowman' ? 1.14 : 0.86)
export interface Unit {
  id: number; team: number; kind: UnitKind; r: Troop; x: number; y: number; z: number; px: number; py: number; pz: number; yaw: number; pyaw: number
  vx: number; vy: number; hp: number; dead: number; order: Order; queue: Order[]; stance: Stance; target: number; homeX: number; homeY: number
  cool: number; swing: number; struck: boolean; aimYaw: number; look: number; stuck: number; hurtAt: number; seenAt: number; working: boolean; running: boolean
  wx: number; wy: number; wayAt: number; platoon: number; ctrl: { x: number; y: number; run: boolean; hit: boolean; alt: boolean; yaw: number; far: number; k: number; look?: boolean } | null; jump: number; vz: number; attackers: number
  /** set while he is on a ship (or on its gangplank) */
  rider: Rider | null; pushed: number
  /** the mount he sits on; a mount's rider; the lion's flight; on his knees at the altar */
  on: number; under: number; fly: Fly | null; praying: boolean
  /** the pace of the march he is on (0: his own); the spot he was told to shoot at; when a guard last let a foe go; the way to face where he stands */
  pace: number; aimAt: { x: number; y: number; on: number } | null; letGo: number; face: number | null
  /** an archer in a player's hand: 1 drawing or drawn, 2 let go before it was drawn (looses when it is), 3 locked, 4 loosed (the button still down), 5 a blow with the bow; the buttons as they were; the crown of a tree a Spy stands in, metres over the ground */
  bow: number; was: number; perch: number
  /** whose way it is just now (0: nobody's to clear; 1 a Builder at a job, 2 a hero, 3 one in a player's hand); one who stepped out of it: his spot, how he faced, how long ago, for whom */
  way: number; aside: { x: number; y: number; yaw: number; t: number; by: number } | null
}
/** a castle's corner turret: its own health, whether its archer is gone, whether its mending is paid; an archer on a tower's lookout */
export interface Corner { hp: number; down: boolean; paid: boolean; yaw: number }
export interface Guard { hp: number; cool: number; yaw: number }
export interface Building {
  id: number; team: number; kind: BuildingKind; model: string; x: number; y: number; z: number; yaw: number; level: number; hp: number; built: number; done: boolean
  up: number; queue: UnitKind[]; train: number; rally: { x: number; y: number } | null; pay: number; cool: number; target: number; hurtAt: number; repair: boolean
  cells: number[]; mine: number; known: [boolean, boolean]; workers: number; hx: number; hy: number; cx: number; cy: number; dead: boolean; name: string
  /** what a player told it to shoot at (on: a foe's id, else the ground) */
  aim: { x: number; y: number; on: number } | null; corners: Corner[]; guards: Guard[]; restock: number; manned: number; feed: number
}
export interface Shot { id: number; kind: 'arrow' | 'stone' | 'ball'; team: number; x0: number; y0: number; z0: number; x1: number; y1: number; z1: number; t: number; T: number; arc: number; target: number; building: boolean; dmg: number; vsB: number; from: number; corner?: number }
export interface Realm {
  gold: number; food: number; goldCap: number; foodCap: number; pop: number; popCap: number; housing: number; ceiling: number; castle: Building | null; castleLevel: number
  kingAt: number; jonathanAt: number; spyAt: number; income: number; foodIncome: number; scale: number; lost: number; killed: number; mined: number; razed: number; trained: number
}
export type Event =
  | { e: 'hit' | 'swing' | 'bow' | 'death' | 'arrowHit' | 'arrowWood' | 'boom' | 'catapult' | 'collapse' | 'hammer' | 'step' | 'hitBuilding'; x: number; y: number; z: number; team?: number; id?: number; kind?: string }
  | { e: 'pay'; team: number; gold: number; food: number; x: number; y: number; z: number }
  | { e: 'built' | 'levelled' | 'placed' | 'removed' | 'lostBuilding'; team: number; b: Building }
  | { e: 'trained'; team: number; kind: UnitKind; u: Unit } | { e: 'attacked'; team: number; x: number; y: number; what: string }
  | { e: 'fallen' | 'risen'; team: number; kind: UnitKind } | { e: 'note'; team: number; text: string; bad?: boolean; x?: number; y?: number }
  | { e: 'beast'; what: 'mount' | 'dismount' | 'ready' | 'pounce' | 'flap' | 'land' | 'growl' | 'growlB' | 'summon' | 'death'; team: number; x: number; y: number; z: number; id: number; kind?: UnitKind; drop?: number } | { e: 'over'; winner: number }
  | { e: 'wave'; team: number } | { e: 'removedTree' }
  | { e: 'docked' | 'boarded' | 'captured' | 'sunk' | 'launched' | 'cannon' | 'ball' | 'splash'; team?: number; x: number; y: number; z: number; id?: number; yaw?: number; kind?: string }

const CORNERS = ['front left', 'front right', 'back left', 'back right']
export const wrap = (a: number) => { while (a > Math.PI) a -= 2 * Math.PI; while (a < -Math.PI) a += 2 * Math.PI; return a }
const HASH = 4
export const SEE = 2          // metres a sight cell

export class World {
  readonly map: GameMap
  readonly nav: NavGrid
  units: Unit[] = []
  buildings: Building[] = []
  shots: Shot[] = []
  ships: Ship[] = []
  readonly fleet: Fleet
  readonly mounts = new Mounts(this)
  readonly command = new Command(this)
  events: Event[] = []
  realms: [Realm, Realm]
  time = 0
  tick = 0
  over = -1
  readonly difficulty: Difficulty
  /** sight, a cell of two metres: [team] 1 = in sight now; explored stays */
  readonly seeN: number
  readonly sight: [Uint8Array, Uint8Array]
  readonly explored: [Uint8Array, Uint8Array]
  sightVersion = 0
  navVersion = 0
  /** the DEV tools in use: src/sim/dev.ts */
  cheat: Cheat | null = null
  private ways: Unit[] = []
  /** men with a place on a ship's deck: marks for bows, towers and corners, not for blades and stones */
  decks: Unit[] = []
  /** trees as [x, y, radius], and whether each still stands */
  trees: Float32Array = new Float32Array(0)
  /** their height and the half width of their crowns */
  crowns: Float32Array = new Float32Array(0)
  treeUp: Uint8Array = new Uint8Array(0)
  felled: number[] = []
  /** Builders' work done on a tree so far, seconds */
  private chop = new Map<number, number>()
  private uid = 1
  private byId = new Map<number, Mark>()
  private fields = new Map<string, Field>()
  private pending: Field[] = []
  private hash = new Map<number, Unit[]>()
  private hashUsed: Unit[][] = []
  private treeCells = new Map<number, number[]>()
  private lastAlert = [-99, -99]
  private rnd: () => number
  readonly region: number

  constructor(map: GameMap, opt: { difficulty?: Difficulty; seed?: number; trees?: Float32Array; crowns?: Float32Array } = {}) {
    this.map = map
    this.nav = NavGrid.build(map)
    this.difficulty = opt.difficulty ?? 1
    let s = (opt.seed ?? 7) >>> 0
    this.rnd = () => { s = (s + 0x6d2b79f5) >>> 0; let t = s; t = Math.imul(t ^ (t >>> 15), t | 1); t ^= t + Math.imul(t ^ (t >>> 7), t | 61); return ((t ^ (t >>> 14)) >>> 0) / 4294967296 }
    this.seeN = Math.round((map.half * 2) / SEE)
    const N = this.seeN * this.seeN
    this.sight = [new Uint8Array(N), new Uint8Array(N)]; this.explored = [new Uint8Array(N), new Uint8Array(N)]
    const realm = (): Realm => ({ gold: RULES.gold, food: RULES.food, goldCap: 0, foodCap: 0, pop: 0, popCap: 0, housing: 0, ceiling: 0, castle: null, castleLevel: 1, kingAt: 0, jonathanAt: 0, spyAt: 0, income: 0, foodIncome: 0, scale: 1, lost: 0, killed: 0, mined: 0, razed: 0, trained: 0 })
    this.realms = [realm(), realm()]
    for (const p of map.meta.props) this.blockProp(p.m, p.p[0], p.p[1], p.s, (p.y * Math.PI) / 180)
    if (opt.trees) this.plantTrees(opt.trees)
    if (opt.crowns) this.crowns = opt.crowns
    const s0 = map.meta.teams[0].start
    this.region = this.nav.region[this.nav.near(s0[0], s0[1])]
    map.meta.teams.forEach((t, team) => {
      this.addBuilding('castle', team, t.castle[0], t.castle[1], (t.yaw * Math.PI) / 180, true)
      for (const b of t.buildings) this.addBuilding(b.m === 'SM_WatchTower' ? 'tower' : 'farm', team, b.p[0], b.p[1], (b.y * Math.PI) / 180, true, b.m)
      const f = atan2(t.rally[1] - t.castle[1], t.rally[0] - t.castle[0]), side = [-sin(f), cos(f)], fwd = [cos(f), sin(f)]
      const put = (k: UnitKind, a: number, b: number) => { const u = this.spawn(k, team, t.start[0] + fwd[0] * a + side[0] * b, t.start[1] + fwd[1] * a + side[1] * b); u.yaw = u.pyaw = f; return u }
      put('king', 5, 0)
      for (let i = 0; i < RULES.swordsmen; i++) put('swordsman', 2, (i - 2) * 1.6)
      for (let i = 0; i < RULES.archers; i++) put('archer', -0.5, (i - 1) * 1.8)
      for (let i = 0; i < RULES.builders; i++) put('builder', -2.5, 3 + i * 1.6)
      this.realms[team].gold = RULES.gold; this.realms[team].food = RULES.food
    })
    this.fleet = new Fleet(this)
    this.census()
    this.look()
  }

  random() { return this.rnd() }
  unit(id: number): Unit | null { const u = this.byId.get(id); return u && 'r' in u && !u.dead ? (u as Unit) : null }
  building(id: number): Building | null { const b = this.byId.get(id); return b && 'level' in b && !(b as Building).dead ? (b as Building) : null }
  ship(id: number): Ship | null { const s = this.byId.get(id); return s && 'plan' in s && !s.dead ? s : null }
  /** anything that can be struck */
  mark(id: number): Mark | null { return this.unit(id) ?? this.building(id) ?? this.ship(id) }
  newId() { return this.uid++ }
  know(s: Mark) { this.byId.set(s.id, s) }
  forget(id: number) { this.byId.delete(id) }
  alert(team: number, x: number, y: number, what: string) { if (this.time - this.lastAlert[team] > 12) { this.lastAlert[team] = this.time; this.emit({ e: 'attacked', team, x, y, what }) } }
  emit(e: Event) { this.events.push(e) }

  // ---------------------------------------------------------------- the ground
  private blockProp(m: string, x: number, y: number, s: number, yaw: number) {
    const n = this.nav
    // (a mine's mouth lies in its rock; the rock is the wall. Big stones and the harbours' houses stand in the way)
    const size: Record<string, [number, number]> = { SM_RD_Boulder_A: [0.7, 0.7], SM_RD_Boulder_B: [1.1, 1], SM_RD_Boulder_C: [1.1, 1.2], SM_Port_Warehouse: [5, 4.2], SM_Port_Crane: [1.6, 1.4], SM_Well: [1.2, 1], SM_RD_GoldCart: [1.4, 0.7] }
    const q = size[m]
    if (q) n.rect(x, y, q[0] * s, q[1] * s, yaw, (k) => { n.solid[k]++ })
  }
  private plantTrees(t: Float32Array) {
    this.trees = t; this.treeUp = new Uint8Array(t.length / 3).fill(1)
    for (let i = 0; i < t.length / 3; i++) {
      const k = this.nav.cell(t[i * 3], t[i * 3 + 1])
      this.nav.slow[k] = Math.min(250, this.nav.slow[k] + 40)
      const c = this.treeCells.get(k); if (c) c.push(i); else this.treeCells.set(k, [i])
    }
  }
  private fell(cells: number[]) {
    for (const k of cells) for (const i of this.treeCells.get(k) ?? []) if (this.treeUp[i]) { this.treeUp[i] = 0; this.felled.push(i); this.nav.slow[k] = Math.max(0, this.nav.slow[k] - 40) }
  }

  /** the way to a set of cells: shared by all who ask for the same; null until it is worked out */
  field(key: string, goals: number[]): Field {
    let f = this.fields.get(key)
    if (f && f.version === this.navVersion) { f.used = this.tick; return f }
    const old = f?.dist ?? null
    f = { key, goals, dist: old, version: this.navVersion, used: this.tick }
    this.fields.set(key, f); this.pending.push(f)
    return f
  }
  private solveFields() {
    // one or two a step: each is some ten milliseconds of the whole map
    let n = 0
    while (this.pending.length && n < 1) { const f = this.pending.shift()!; if (this.fields.get(f.key) !== f) continue; f.dist = distances(this.nav, f.goals); n++ }
    if (this.tick % 40 === 0 && this.fields.size > 20) { const all = [...this.fields.values()].sort((a, b) => a.used - b.used); for (const f of all.slice(0, this.fields.size - 20)) if (f.dist && this.tick - f.used > 60) this.fields.delete(f.key) }
  }
  regionOf(u: Unit) { const n = this.nav; return n.region[n.near(u.x, u.y)] || this.region }
  fieldTo(x: number, y: number, region = this.region) {
    let k = this.nav.near(x, y, region)
    if (k < 0) k = this.nav.near(x, y)
    // (goals a few metres apart share a way)
    const q = this.nav.near(Math.round(this.nav.cx(k) / 3) * 3 + 0.5, Math.round(this.nav.cy(k) / 3) * 3 + 0.5, this.nav.region[k], 3)
    const g = q >= 0 && this.nav.clear(this.nav.cx(q), this.nav.cy(q), this.nav.cx(k), this.nav.cy(k)) ? q : k
    return this.field('p' + g, [g])
  }
  private fieldToBuilding(b: Building) {
    const goals: number[] = [], n = this.nav, seen = new Set<number>()
    if (!this.fields.get('b' + b.id) || this.fields.get('b' + b.id)!.version !== this.navVersion) {
      if (b.kind === 'mine') { const k = n.near(b.hx, b.hy); if (k >= 0) goals.push(k) }
      else for (const k of b.cells) for (let d = 0; d < 4; d++) { const q = k + DX[d] + DY[d] * n.n; if (n.free(q) && !seen.has(q)) { seen.add(q); goals.push(q) } }
      return this.field('b' + b.id, goals)
    }
    return this.field('b' + b.id, goals)
  }

  // ---------------------------------------------------------------- buildings
  level(b: Building): Level { return BUILDINGS[b.kind].levels[b.level - 1] }
  maxHp(b: Building) { return this.level(b).hp }
  /** the realm gives up */
  yield(team: number) { if (this.over < 0) { this.over = 1 - team; this.emit({ e: 'over', winner: this.over }) } }
  /** centre and half sizes of a building's plot */
  plot(kind: BuildingKind, x: number, y: number, yaw: number) {
    const r = BUILDINGS[kind], ox = (r.w[0] + r.w[1]) / 2, oy = -(r.d[0] + r.d[1]) / 2, c = cos(yaw), s = sin(yaw)
    return { x: x + ox * c - oy * s, y: y + ox * s + oy * c, hw: (r.w[1] - r.w[0]) / 2, hd: (r.d[1] - r.d[0]) / 2 }
  }
  canPlace(kind: BuildingKind, x: number, y: number, yaw: number, team: number): string | null {
    const p = this.plot(kind, x, y, yaw), n = this.nav, r = BUILDINGS[kind], R = this.realms[team]
    if (kind === 'stable' && R.castleLevel < 3) return 'Requires Temple level 3, like Jonathan.'
    if (r.needsCastle && R.castleLevel < r.needsCastle) return `Needs a level ${r.needsCastle} castle`
    const mine = this.buildings.filter((b) => b.team === team && b.kind === kind).length
    if (kind === 'farm' && mine >= farmLimit(R.castleLevel)) return 'No more farms at this castle level'
    if (kind === 'tower' && mine >= RULES.maxTowers[R.castleLevel - 1]) return 'No more towers at this castle level'
    if (SINGLE.includes(kind) && mine) return `Only one ${r.name} per kingdom`
    if (kind === 'cattower' && mine >= RULES.maxCatTowers) return 'Two Catapult Towers at most'
    let lo = 1e9, hi = -1e9, bad = '', count = 0
    n.rect(p.x, p.y, p.hw + 0.2, p.hd + 0.2, yaw, (k) => {
      count++
      if (!n.open[k]) bad ||= 'The ground is too rough here'
      else if (n.solid[k]) bad ||= 'Something stands here'
      const X = n.cx(k), Y = n.cy(k)
      if (this.map.water(X, Y) > -50 || this.map.deck(X, Y) !== null) bad ||= 'Not on the water'
      if (!this.explored[team][this.seeCell(X, Y)]) bad ||= 'Not explored yet'
      const h = this.map.raw(X, Y); lo = Math.min(lo, h); hi = Math.max(hi, h)
    })
    if (bad) return bad
    if (!count) return 'Off the map'
    if (hi - lo > 0.8) return 'The ground is too steep here'
    n.rect(p.x, p.y, p.hw + RULES.gap + 0.6, p.hd + RULES.gap + 0.6, yaw, (k) => { if (n.solid[k]) bad ||= 'Too close to another building' })
    if (bad) return bad
    for (const m of this.map.meta.mines) { const f = this.mineFront(m); if (hyp(f.x - p.x, f.y - p.y) < 7 + Math.max(p.hw, p.hd) * 0.8) return 'Keep the mine\'s mouth clear' }
    return null
  }
  mineFront(m: Mine) { const a = (m.yaw * Math.PI) / 180; return { x: m.p[0] + sin(a) * 4, y: m.p[1] - cos(a) * 4 } }

  addBuilding(kind: BuildingKind, team: number, x: number, y: number, yaw: number, done: boolean, model?: string): Building {
    const r = BUILDINGS[kind], n = this.nav, id = this.uid++, same = this.buildings.filter((b) => b.kind === kind && b.team === team).length
    const p = this.plot(kind, x, y, yaw), cells: number[] = []
    let z = 0, c = 0
    n.rect(p.x, p.y, p.hw, p.hd, yaw, (k) => { cells.push(k); z += this.map.raw(n.cx(k), n.cy(k)); c++ })
    // the front door: where its people come out
    const front = r.d[1] + 1.8, fx = x + front * sin(yaw), fy = y - front * cos(yaw)
    const b: Building = {
      id, team, kind, model: model ?? (r.models ? r.models[same % r.models.length] : r.model), x, y, z: kind === 'castle' ? this.map.raw(x, y) : c ? z / c : this.map.raw(x, y), yaw, level: 1,
      hp: 0, built: done ? 1 : 0, done, up: 0, queue: [], train: 0, rally: null, pay: this.rnd() * RULES.payout, cool: 0, target: 0, hurtAt: -99, repair: false, cells, mine: -1,
      known: [team === 0, team === 1], workers: 0, hx: fx, hy: fy, cx: p.x, cy: p.y, dead: false, name: r.name, aim: null, corners: [], guards: [], restock: RULES.restock, manned: 0, feed: 0,
    }
    b.hp = b.kind === 'castle' || done ? r.levels[0].hp : r.levels[0].hp * RULES.siteHealth
    if (kind !== 'mine') { for (const k of cells) n.solid[k]++; this.fell(cells); this.navVersion++ }
    this.buildings.push(b); this.byId.set(id, b)
    // (whoever stands on the plot steps off it)
    for (const u of this.units) if (!u.rider && n.solid[n.cell(u.x, u.y)]) { const k = n.near(u.x, u.y, this.region); if (k >= 0) { u.x = n.cx(k); u.y = n.cy(k) } }
    this.census()
    return b
  }
  pay(team: number, gold: number, food: number) { const R = this.realms[team]; if (R.gold < gold || R.food < food) return false; R.gold -= gold; R.food -= food; return true }

  /** lays a site and sends builders; returns why not, or the building */
  place(team: number, kind: BuildingKind, x: number, y: number, yaw: number, builders: Unit[]): Building | string {
    const why = this.canPlace(kind, x, y, yaw, team)
    if (why) return why
    if (!this.inZone(team, x, y) && !this.hasBuilder(team)) return 'No Builder: build within 25 m of the Temple, or train a Builder'
    const L = BUILDINGS[kind].levels[0]
    if (!this.pay(team, L.gold, L.food)) return this.realms[team].gold < L.gold ? 'Not enough gold' : 'Not enough food'
    const b = this.addBuilding(kind, team, x, y, yaw, false)
    this.emit({ e: 'placed', team, b })
    this.sendBuilders(team, b, builders)
    return b
  }
  claim(team: number, i: number, builders: Unit[]): Building | string {
    const m = this.map.meta.mines[i]
    if (this.buildings.some((b) => b.mine === i)) return 'This mine is taken'
    if (!this.units.some((u) => !u.dead && u.team === team && u.kind === 'builder')) return 'You need a Builder: train one at the castle'
    const L = BUILDINGS.mine.levels[0]
    if (!this.pay(team, L.gold, L.food)) return 'Not enough gold'
    const b = this.addBuilding('mine', team, m.p[0], m.p[1], (m.yaw * Math.PI) / 180, false)
    b.mine = i; b.z = m.p[2]
    const f = this.mineFront(m); b.hx = b.cx = f.x; b.hy = b.cy = f.y
    this.emit({ e: 'placed', team, b })
    this.sendBuilders(team, b, builders)
    return b
  }
  private hasBuilder(team: number) { return this.units.some((u) => !u.dead && u.team === team && u.kind === 'builder') || this.buildings.some((b) => b.team === team && b.queue.includes('builder')) }
  /** within 25 m of the castle's walls its own workers raise a site, at one Builder's pace */
  inZone(team: number, x: number, y: number) { const c = this.realms[team].castle; return !!c && this.gapTo(c, x, y) <= RULES.zone }
  private sendBuilders(team: number, b: Building, builders: Unit[]) {
    let who = builders.filter((u) => u.kind === 'builder' && u.team === team && !u.dead)
    if (!who.length) {
      const all = this.units.filter((u) => !u.dead && u.team === team && u.kind === 'builder'), idle = all.filter((u) => u.order.t !== 'build')
      const near = (idle.length ? idle : all).sort((p, q) => hyp(p.x - b.x, p.y - b.y) - hyp(q.x - b.x, q.y - b.y))[0]
      if (!near) return
      // (a busy one takes it after what he is at)
      if (!idle.length) { near.queue.push({ t: 'build', id: b.id }); return }
      who = [near]
    }
    for (const u of who) this.give(u, { t: 'build', id: b.id })
  }
  upgradeCost(b: Building): Level | null { return BUILDINGS[b.kind].levels[b.level] ?? null }
  canUpgrade(b: Building): string | null {
    const L = this.upgradeCost(b), R = this.realms[b.team]
    if (!L) return 'At its highest level'
    if (!b.done) return 'Not built yet'
    if (b.up > 0) return 'Already being raised'
    if (L.castle && R.castleLevel < L.castle) return `Needs a level ${L.castle} castle`
    return R.gold < L.gold ? 'Not enough gold' : R.food < L.food ? 'Not enough food' : null
  }
  upgrade(b: Building): string | null {
    const why = this.canUpgrade(b)
    if (why) return why
    const L = this.upgradeCost(b)!
    this.pay(b.team, L.gold, L.food); b.up = 1e-6
    return null
  }
  canTrain(b: Building, k: UnitKind): string | null {
    const t = TROOPS[k], R = this.realms[b.team]
    if (!b.done) return 'Not built yet'
    if (t.needs) { const lv = t.needs.b === 'castle' ? R.castleLevel : b.level; if (lv < t.needs.level) return `Needs a level ${t.needs.level} ${BUILDINGS[t.needs.b].name}` }
    if (b.queue.length >= RULES.queue) return 'The queue is full'
    if (t.max || k === 'builder') {
      const have = this.units.filter((u) => !u.dead && u.team === b.team && u.kind === k).length + this.buildings.reduce((s, q) => s + (q.team === b.team ? q.queue.filter((x) => x === k).length : 0), 0)
      if (k === 'builder' && have >= RULES.maxBuilders[R.castleLevel - 1]) return 'No more Builders at this castle level'
      if (t.max && have >= t.max) return `Only one ${t.name}`
      if (k === 'spy' && this.time < R.spyAt) return `A new Spy in ${Math.ceil(R.spyAt - this.time)} s`
      if (k === 'jonathan' && R.jonathanAt > this.time) return 'He will return to the castle'
    }
    if (t.pop && R.pop + t.pop > R.popCap) return R.housing < R.ceiling ? 'No houses left: build a Farm' : 'Raise the castle to house more'
    return R.gold < t.gold ? 'Not enough gold' : R.food < t.food ? 'Not enough food' : null
  }
  train(b: Building, k: UnitKind): string | null {
    const why = this.canTrain(b, k)
    if (why) return why
    this.pay(b.team, TROOPS[k].gold, TROOPS[k].food); b.queue.push(k); this.census()
    return null
  }
  untrain(b: Building, i: number) {
    const k = b.queue[i]; if (!k) return
    b.queue.splice(i, 1); if (i === 0) b.train = 0
    const R = this.realms[b.team]; R.gold = Math.min(R.goldCap, R.gold + TROOPS[k].gold); R.food = Math.min(R.foodCap, R.food + TROOPS[k].food); this.census()
  }
  demolish(b: Building) {
    if (b.kind === 'castle') return
    const L = BUILDINGS[b.kind].levels[0], R = this.realms[b.team], f = b.done ? RULES.demolishRefund : RULES.cancelRefund
    R.gold = Math.min(R.goldCap, R.gold + Math.round(L.gold * f)); R.food = Math.min(R.foodCap, R.food + Math.round(L.food * f))
    this.raze(b, -1)
  }
  private raze(b: Building, by: number) {
    if (b.dead) return
    b.dead = true; b.hp = 0
    if (b.kind !== 'mine') { for (const k of b.cells) this.nav.solid[k]--; this.navVersion++ }
    this.buildings.splice(this.buildings.indexOf(b), 1); this.byId.delete(b.id); this.fields.delete('b' + b.id)
    for (const k of b.queue) { const R = this.realms[b.team]; R.gold += TROOPS[k].gold; R.food += TROOPS[k].food }
    if (by >= 0) { this.realms[by].razed++; this.emit({ e: 'lostBuilding', team: b.team, b }) }
    this.emit({ e: 'removed', team: b.team, b }); this.emit({ e: 'collapse', x: b.cx, y: b.cy, z: b.z, id: b.id })
    this.census()
    if (b.kind === 'castle' && this.over < 0) { this.over = 1 - b.team; this.emit({ e: 'over', winner: this.over }) }
  }

  recount() { this.census() }
  census() {
    for (let t = 0; t < 2; t++) {
      const R = this.realms[t]
      R.castle = this.buildings.find((b) => b.team === t && b.kind === 'castle') ?? null
      R.castleLevel = R.castle?.level ?? 1
      const C = BUILDINGS.castle.levels[R.castleLevel - 1]
      let gold = C.storage!, food = C.storage!, house = C.housing!, gi = 0, fi = 0
      for (const b of this.buildings) {
        if (b.team !== t || !b.done) continue
        const L = this.level(b)
        if (b.kind === 'treasury') gold += L.storage!
        if (b.kind === 'granary') food += L.storage!
        if (b.kind === 'farm') { house += L.housing!; fi += L.yield! }
        if (b.kind === 'mine') gi += L.yield!
      }
      R.goldCap = gold; R.foodCap = food; R.housing = house; R.ceiling = C.ceiling!; R.popCap = Math.min(house, C.ceiling!)
      R.income = Math.round(gi * R.scale) * (60 / RULES.payout); R.foodIncome = Math.round(fi * R.scale) * (60 / RULES.payout)
      let pop = 0
      for (const u of this.units) if (u.team === t && !u.dead) pop += u.r.pop
      for (const b of this.buildings) if (b.team === t) for (const k of b.queue) pop += TROOPS[k].pop
      R.pop = pop
    }
  }

  private stepBuildings() {
    const pay = [0, 0]
    for (const b of [...this.buildings]) {
      const r = BUILDINGS[b.kind], L = this.level(b), R = this.realms[b.team]
      if (!b.done) {
        const crews = Math.min(RULES.perSite, b.workers) + (b.kind !== 'mine' && this.inZone(b.team, b.x, b.y) ? 1 : 0)
        if (crews) {
          const add = (DT / L.time) * crews
          b.built += add; b.hp = Math.min(L.hp, b.hp + add * L.hp * (1 - RULES.siteHealth))
          if (b.built >= 1) { b.done = true; b.built = 1; this.emit({ e: 'built', team: b.team, b }); this.census() }
        }
        b.workers = 0
        continue
      }
      if (b.workers && b.hp < L.hp) b.hp = Math.min(L.hp, b.hp + RULES.repair * DT * Math.min(RULES.perSite, b.workers))
      if (b.kind === 'castle') this.stepCorners(b)
      if (b.kind === 'tower') this.stepGuards(b, L)
      b.workers = 0
      if (b.up > 0) {
        const U = this.upgradeCost(b)!
        b.up += DT / U.time
        if (b.up >= 1) { b.up = 0; b.hp += U.hp - L.hp; b.level++; this.emit({ e: 'levelled', team: b.team, b }); this.census() }
      }
      // the harvest and the ore come in by themselves
      if (b.kind === 'farm' || b.kind === 'mine') {
        b.pay += DT
        if (b.pay >= RULES.payout) {
          b.pay -= RULES.payout
          const n = Math.round(L.yield! * R.scale), gold = b.kind !== 'farm'
          if (gold) { R.gold = Math.max(R.gold, Math.min(R.goldCap, R.gold + n)); R.mined += n } else R.food = Math.max(R.food, Math.min(R.foodCap, R.food + n))
          pay[b.team]++
          this.emit({ e: 'pay', team: b.team, gold: gold ? n : 0, food: gold ? 0 : n, x: b.cx, y: b.cy, z: b.z + r.h * 0.8 })
        }
      }
      if (b.queue.length) {
        b.train += (DT / TROOPS[b.queue[0]].time) * (L.speed ?? 1)
        if (b.train >= 1 && b.queue[0] === 'horse') { b.train = 1; if (this.tick % 10 === 0 && this.mounts.deliver(b)) { b.queue.shift(); b.train = 0; R.trained++; this.census() } }
        else if (b.train >= 1) {
          const k = b.queue.shift()!; b.train = 0
          const c = this.nav.near(b.hx, b.hy, this.region), u = this.spawn(k, b.team, this.nav.cx(c), this.nav.cy(c))
          u.yaw = u.pyaw = atan2(-cos(b.yaw), sin(b.yaw))
          if (k === 'spy') R.spyAt = this.time + RULES.spyCooldown
          R.trained++
          const to = b.rally ?? { x: b.hx + sin(b.yaw) * 5 + (this.rnd() - 0.5) * 7, y: b.hy - cos(b.yaw) * 5 + (this.rnd() - 0.5) * 4 }
          const m = b.rally && k === 'builder' ? this.siteAt(to.x, to.y, b.team) : null
          if (m) this.give(u, { t: 'build', id: m.id }); else this.move([u], to.x, to.y, false)
          if (b.feed && !this.meek(u)) u.platoon = b.feed
          this.emit({ e: 'trained', team: b.team, kind: k, u }); this.census()
        }
      }
      if (L.dmg) this.shootFrom(b, L)
    }
  }
  private siteAt(x: number, y: number, team: number) { return this.buildings.find((b) => b.team === team && hyp(b.cx - x, b.cy - y) < 12 && (!b.done || b.hp < this.maxHp(b))) ?? null }

  /** can it be aimed by hand, and does the spot lie in its reach */
  canAim(b: Building) { return b.done && (b.kind === 'castle' || b.kind === 'tower' || b.kind === 'cattower') }
  inAim(b: Building, x: number, y: number) {
    const L = this.level(b), d = hyp(x - b.cx, y - b.cy)
    return b.kind === 'cattower' ? d >= RULES.catMin && d <= L.range! : b.kind === 'castle' ? this.gapTo(b, x, y) <= L.range! : d <= L.range!
  }
  /** a player aims a building by hand at a spot, a foe or a foe's building; without a spot it shoots by itself again */
  aimBuilding(b: Building, at: { x: number; y: number; on: number } | null) {
    const say = (text: string) => this.emit({ e: 'note', team: b.team, text, bad: true })
    if (!at) { b.aim = null; return }
    if (!this.canAim(b)) return say(b.done ? `The ${b.name} does not shoot` : `The ${b.name} is not finished`)
    const foe = this.mark(at.on)
    if (!foe || foe.team === b.team) at.on = 0; else { at.x = 'cx' in foe ? foe.cx : foe.x; at.y = 'cy' in foe ? foe.cy : foe.y }
    if (!this.inAim(b, at.x, at.y)) return say(b.kind === 'cattower' ? `Out of the ${b.name}'s reach (${RULES.catMin} to ${Math.round(this.level(b).range!)} m)` : `Out of the ${b.name}'s reach (${Math.round(this.level(b).range!)} m)`)
    b.aim = at; b.cool = Math.min(b.cool, 0.3)
  }
  private shootFrom(b: Building, L: Level) {
    b.cool -= DT
    if (b.aim?.on) { const m = this.mark(b.aim.on); if (!m) b.aim = null; else if (!('level' in m)) { b.aim.x = m.x; b.aim.y = m.y } }
    if (b.cool > 0 || b.up > 0 && b.kind !== 'castle') return
    const aim = b.aim && this.inAim(b, b.aim.x, b.aim.y) ? b.aim : null
    if (aim) {
      b.cool = L.every! * (0.9 + this.rnd() * 0.2)
      const foe = aim.on ? this.unit(aim.on) : null
      if (b.kind === 'castle') b.corners.forEach((c, i) => { if (!this.cornerUp(b, i)) return; const p = this.cornerAt(b, i); if (hyp(aim.x - p.x, aim.y - p.y) > L.range! + 7) return; c.yaw = atan2(aim.y - p.y, aim.x - p.x); this.from(b, foe, aim, p.x, p.y, b.z + 6.95, L.dmg!, 0.9) })
      else if (b.kind === 'cattower') { this.from(b, foe, aim, b.x, b.y, b.z + BUILDINGS.cattower.muzzle!, L.dmg!, 0.8); this.emit({ e: 'catapult', x: b.x, y: b.y, z: b.z + BUILDINGS.cattower.muzzle! }) }
      else for (let i = 0; i < L.shots!; i++) this.from(b, foe, aim, b.x, b.y, b.z + BUILDINGS.tower.muzzle!, L.dmg!, 0.9)
      return
    }
    if (b.kind === 'castle') return this.shootCorners(b, L)
    const big = b.kind === 'cattower', min = big ? RULES.catMin : 0
    let best: Unit | Ship | null = null, bd = sq(L.range!), score = 1e18
    for (const u of this.units) {
      if (u.team === b.team || u.dead || (u.rider && (big || !u.rider.deck)) || u.kind === 'horse') continue
      const d = sq((u.x - b.cx)) + sq((u.y - b.cy))
      if (d > bd || d < min * min || !this.sees(b.team, u)) continue
      const s = big ? -this.around(u.x, u.y, 5, u.team).length * 1000 + Math.sqrt(d) : d - (u.id === b.target ? 40 : 0)
      if (s < score) { score = s; best = u }
    }
    if (!best) for (const s of this.ships) { if (s.team === b.team || s.dead || !this.spots1(b.team, s.x, s.y)) continue; const d = this.fleet.dist(s, b.cx, b.cy); if (d < L.range! && d >= min && d < score) { score = d; best = s } }
    b.target = best?.id ?? 0
    if (!best) { b.cool = 0.25; return }
    b.cool = L.every!
    const top = b.z + BUILDINGS[b.kind].muzzle!
    if (big) { this.shoot('stone', b.team, b.x, b.y, top, best, L.dmg!, 2, b.id); this.emit({ e: 'catapult', x: b.x, y: b.y, z: top }) }
    else for (let i = 0; i < L.shots!; i++) {
      const a = this.rnd() * 6.28
      this.shoot('arrow', b.team, b.x + cos(a) * 2.4, b.y + sin(a) * 2.4, top, best, L.dmg!, 1, b.id)
      if (!i) this.emit({ e: 'bow', x: b.x, y: b.y, z: top })
    }
  }
  private from(b: Building, foe: Unit | null, at: { x: number; y: number; on: number }, x: number, y: number, z: number, dmg: number, off: number) {
    const big = b.kind === 'cattower', wall = at.on ? this.building(at.on) ?? this.ship(at.on) : null
    if (foe || wall) this.shoot(big ? 'stone' : 'arrow', b.team, x, y, z, (foe ?? wall)!, dmg, big ? 2 : 1, b.id)
    else { const a = this.rnd() * 6.2832, r = off * Math.sqrt(this.rnd()); this.atGround(big ? 'stone' : 'arrow', b.team, x, y, z, at.x + cos(a) * r, at.y + sin(a) * r, dmg, big ? 2 : 1, b.id) }
    if (!big) this.emit({ e: 'bow', x, y, z })
  }

  // ---------------------------------------------------------------- the castle's corners and the towers' own archers
  /** 0 front left, 1 front right, 2 back left, 3 back right: manned in that order as the castle grows */
  cornerAt(b: Building, i: number) { const lx = i % 2 ? 9.9 : -9.9, ly = i < 2 ? -9.6 : 12.6, c = cos(b.yaw), s = sin(b.yaw); return { x: b.x + lx * c - ly * s, y: b.y + lx * s + ly * c } }
  cornerMax(b: Building) { return RULES.cornerShare * this.maxHp(b) }
  cornerUp(b: Building, i: number) { const c = b.corners[i]; return !!c && !c.down && c.hp > 0 }
  nearCorner(b: Building, x: number, y: number, reach = 1e9) {
    let best = -1, bd = reach
    for (let i = 0; i < b.corners.length; i++) if (this.cornerUp(b, i)) { const p = this.cornerAt(b, i), d = hyp(p.x - x, p.y - y); if (d < bd) { bd = d; best = i } }
    return best
  }
  private stepCorners(b: Building) {
    const n = Math.min(4, this.level(b).shots!), max = this.cornerMax(b)
    if (b.manned !== b.level) { b.manned = b.level; b.corners = Array.from({ length: n }, (_, i) => { const p = this.cornerAt(b, i); return { hp: max, down: false, paid: false, yaw: atan2(p.y - b.y, p.x - b.x) } }) }
    if (b.workers) { const i = b.corners.findIndex((c) => c.paid), c = b.corners[i]; if (c) { c.hp = Math.min(max, c.hp + Math.min(RULES.perSite, b.workers) * RULES.repair * DT); if (c.hp >= max - 0.01) { const p = this.cornerAt(b, i); this.emit({ e: 'note', team: b.team, text: `The castle's ${CORNERS[i]} corner is mended${c.down ? ': its archer is back' : ''}`, x: p.x, y: p.y }); c.hp = max; c.down = c.paid = false } } }
  }
  cornerCost(b: Building) { let l = 0; for (const c of b.corners) if (!c.paid && c.hp < this.cornerMax(b) - 0.5) l += this.cornerMax(b) - c.hp; return l ? Math.max(10, Math.ceil(l * 0.1)) : 0 }
  payCorners(b: Building): boolean {
    const g = this.cornerCost(b)
    if (!g || !this.pay(b.team, g, 0)) return false
    for (const c of b.corners) if (c.hp < this.cornerMax(b) - 0.5) c.paid = true
    this.emit({ e: 'note', team: b.team, text: `Corner repair paid: ${g} gold. Builders at the castle mend it` })
    return true
  }
  hurtCorner(b: Building, i: number, dmg: number) {
    const c = b.corners[i]
    c.hp = Math.max(0, c.hp - dmg)
    if (c.hp > 0 || c.down) return
    c.down = true
    const p = this.cornerAt(b, i)
    this.emit({ e: 'note', team: b.team, text: `The castle's ${CORNERS[i]} corner has fallen: its archer is gone`, bad: true, x: p.x, y: p.y }); this.emit({ e: 'collapse', x: p.x, y: p.y, z: b.z + 5, id: 0 })
  }
  private shootCorners(b: Building, L: Level) {
    const R = L.range! + 7, foes: Unit[] = []
    for (const u of this.units) if (u.team !== b.team && !u.dead && (!u.rider || u.rider.deck) && u.kind !== 'horse' && this.gapTo(b, u.x, u.y) <= L.range! && this.sees(b.team, u)) foes.push(u)
    let any = false
    b.corners.forEach((c, i) => {
      if (!this.cornerUp(b, i)) return
      const p = this.cornerAt(b, i)
      let best: Mark | null = null, bd = R
      for (const u of foes) { const d = hyp(u.x - p.x, u.y - p.y); if (d < bd) { bd = d; best = u } }
      if (!foes.length) for (const s of this.ships) if (s.team !== b.team && !s.dead && this.spots1(b.team, s.x, s.y)) { const d = this.fleet.dist(s, p.x, p.y); if (d < bd) { bd = d; best = s } }
      if (!best) return
      any = true; c.yaw = atan2((best as Unit).y - p.y, (best as Unit).x - p.x)
      this.shoot('arrow', b.team, p.x, p.y, b.z + 6.95, best, L.dmg!, 1, b.id); this.emit({ e: 'bow', x: p.x, y: p.y, z: b.z + 6.95 })
    })
    b.cool = any ? L.every! * (0.9 + this.rnd() * 0.2) : 0.25
  }
  /** where a tower's archer stands: the middle of a side of the lookout, then the next */
  guardAt(b: Building, i: number) { const a = b.yaw - Math.PI / 2 + [0, Math.PI / 2, -Math.PI / 2][i % 3]; return { x: b.x + cos(a) * RULES.lookout, y: b.y + sin(a) * RULES.lookout } }
  private stepGuards(b: Building, L: Level) {
    const want = b.level, A = TROOPS.archer, man = (): Guard => ({ hp: A.hp, cool: this.rnd() * A.every, yaw: b.yaw - Math.PI / 2 })
    if (b.manned < b.level) { b.manned = b.level; b.restock = RULES.restock; while (b.guards.length < want) b.guards.push(man()) }
    else if (b.guards.length >= want) b.restock = RULES.restock
    else if ((b.restock -= DT) <= 0) { b.restock = RULES.restock; b.guards.push(man()) }
    if (!b.guards.some((g) => (g.cool -= DT) <= 0)) return
    const R = L.range! + 3, top = b.z + BUILDINGS.tower.muzzle!, foes: { u: Unit; d: number }[] = []
    for (const u of this.units) if (u.team !== b.team && !u.dead && (!u.rider || u.rider.deck) && u.kind !== 'horse') { const d = hyp(u.x - b.cx, u.y - b.cy); if (d <= R && this.sees(b.team, u)) foes.push({ u, d }) }
    foes.sort((p, q) => p.d - q.d || p.u.id - q.u.id)
    b.guards.forEach((g, i) => {
      if (g.cool > 0) return
      const p = this.guardAt(b, i), foe = b.aim?.on ? this.unit(b.aim.on) : null
      if (b.aim && this.inAim(b, b.aim.x, b.aim.y)) { g.yaw = atan2(b.aim.y - p.y, b.aim.x - p.x); this.from(b, foe, b.aim, p.x, p.y, top, A.dmg, 0.9); g.cool = A.every * (0.92 + this.rnd() * 0.16); return }
      const t = foes.length ? foes[i % Math.min(foes.length, 3)].u : null
      if (!t) { g.cool = 0.3; return }
      g.yaw = atan2(t.y - p.y, t.x - p.x); g.cool = A.every * (0.92 + this.rnd() * 0.16)
      this.shoot('arrow', b.team, p.x, p.y, top, t, A.dmg, A.vsBuilding, b.id); this.emit({ e: 'bow', x: p.x, y: p.y, z: top })
    })
  }

  // ---------------------------------------------------------------- arrows and stones
  private shoot(kind: 'arrow' | 'stone', team: number, x: number, y: number, z: number, at: Mark, dmg: number, vsB: number, from: number) {
    const b = 'level' in at, un = at as Unit, bu = at as Building, hull = 'plan' in at
    let x1 = b ? bu.cx : un.x, y1 = b ? bu.cy : un.y
    if (hull) [x1, y1] = this.fleet.aim(at, x, y)
    let z1 = hull ? 1.2 : b ? bu.z + Math.min(3, BUILDINGS[bu.kind].h * 0.4) : un.z + 1, corner: number | undefined
    // an arrow at a castle goes for the standing corner nearest the bow; at a manned tower, for its archers
    if (b && kind === 'arrow' && bu.kind === 'castle') { const c = this.nearCorner(bu, x, y); if (c >= 0) { const p = this.cornerAt(bu, c); corner = c; x1 = p.x; y1 = p.y; z1 = bu.z + 6 } }
    else if (b && kind === 'arrow' && bu.guards.length) { corner = 0; z1 = bu.z + BUILDINGS.tower.muzzle! }
    const d = hyp(x1 - x, y1 - y), T = kind === 'arrow' ? Math.max(0.12, d / 46) : 0.9 + d / 34
    if (!b && un.rider) { const s = this.ship(un.rider.ship); if (s) { x1 += s.vx * T; y1 += s.vy * T } }
    if (!b && !un.rider) { x1 += un.vx * T * (hull ? 1 : 0.9); y1 += un.vy * T * (hull ? 1 : 0.9) }
    if (kind === 'stone') { x1 += (this.rnd() - 0.5) * 1.6; y1 += (this.rnd() - 0.5) * 1.6 }
    else if (b && corner === undefined) { x1 += (this.rnd() - 0.5) * 5; y1 += (this.rnd() - 0.5) * 5 }
    this.shots.push({ id: this.uid++, kind, team, x0: x, y0: y, z0: z, x1, y1, z1, t: 0, T, arc: kind === 'arrow' ? d * 0.09 : 6 + d * 0.26, target: at.id, building: b || hull, dmg, vsB, from, corner })
  }
  /** at a spot of ground: whoever stands where it comes down is struck */
  private atGround(kind: 'arrow' | 'stone', team: number, x: number, y: number, z: number, x1: number, y1: number, dmg: number, vsB: number, from: number) {
    const d = hyp(x1 - x, y1 - y)
    this.shots.push({ id: this.uid++, kind, team, x0: x, y0: y, z0: z, x1, y1, z1: Math.max(0, this.map.stand(x1, y1)), t: 0, T: kind === 'arrow' ? Math.max(0.12, d / 46) : 0.9 + d / 34, arc: kind === 'arrow' ? d * 0.09 : 6 + d * 0.26, target: 0, building: false, dmg, vsB, from })
  }
  ball(team: number, x: number, y: number, z: number, x1: number, y1: number, z1: number, T: number, arc: number, from: number) { this.shots.push({ id: this.uid++, kind: 'ball', team, x0: x, y0: y, z0: z, x1, y1, z1, t: 0, T, arc, target: 0, building: false, dmg: 0, vsB: 0, from }) }
  /** an arrow at nobody: it comes down where he aimed */
  private loose(u: Unit, yaw: number, d: number) {
    const x1 = u.x + cos(yaw) * d, y1 = u.y + sin(yaw) * d
    this.shots.push({ id: this.uid++, kind: 'arrow', team: u.team, x0: u.x, y0: u.y, z0: u.z + 1.4, x1, y1, z1: Math.max(0, this.map.stand(x1, y1)), t: 0, T: Math.max(0.12, d / 46), arc: d * 0.03, target: 0, building: false, dmg: u.r.dmg, vsB: u.r.vsBuilding, from: u.id })
  }
  private stepShots() {
    for (let i = this.shots.length - 1; i >= 0; i--) {
      const s = this.shots[i]
      const t0 = s.t / s.T
      s.t += DT
      if (s.kind === 'arrow' && this.ships.length) {
        // an arrow that meets a foe's hull on its way stops there, whoever it was meant for
        const h = hullOnPath(this, s, t0, Math.min(1, s.t / s.T))
        if (h) { this.shots[i] = this.shots[this.shots.length - 1]; this.shots.pop(); this.fleet.hurt(h.ship, s.dmg, s.team); this.emit({ e: 'arrowWood', kind: 'hull', x: s.x0 + (s.x1 - s.x0) * h.t, y: s.y0 + (s.y1 - s.y0) * h.t, z: s.z0 + (s.z1 - s.z0) * h.t + 4 * s.arc * h.t * (1 - h.t) }); continue }
      }
      if (s.t < s.T) continue
      this.shots[i] = this.shots[this.shots.length - 1]; this.shots.pop()
      if (s.kind === 'ball') { this.fleet.land1(s.team, s.x1, s.y1, s.z1, s.from); continue }
      if (s.kind === 'arrow') {
        const boat = s.building ? this.ship(s.target) : null
        if (boat) { if (this.fleet.dist(boat, s.x1, s.y1) < 2.5) { this.fleet.hurt(boat, s.dmg, s.team); this.emit({ e: 'arrowWood', kind: 'hull', x: s.x1, y: s.y1, z: s.z1 }) } continue }
        const u = s.building ? this.building(s.target) : this.unit(s.target)
        if (u && 'level' in u) { if (s.corner !== undefined && u.kind === 'castle' && this.cornerUp(u, s.corner)) { this.hurtCorner(u, s.corner, s.dmg * s.vsB); this.touched(u, s.from) } else if (s.corner !== undefined && u.guards.length) { const g = u.guards[u.guards.length - 1]; g.hp -= s.dmg; if (g.hp <= 0) u.guards.pop(); this.touched(u, s.from) } else this.hurtBuilding(u, s.dmg * s.vsB, s.team, s.from); this.emit({ e: 'arrowWood', x: s.x1, y: s.y1, z: s.z1 }) }
        else if (u && hyp((u as Unit).x - s.x1, (u as Unit).y - s.y1) < 2.2) { const t = u as Unit; this.hurt(t, s.dmg, s.team, s.from, true); this.emit({ e: 'arrowHit', x: t.x, y: t.y, z: t.z + 1 }) }
        else if (!s.target) {
          let best: Unit | null = null, bd = 1.1
          for (const e of [...this.around(s.x1, s.y1, 1.1, 1 - s.team), ...this.decks]) { const d = hyp(e.x - s.x1, e.y - s.y1); if (d < bd && e.team !== s.team && !e.dead && Math.abs(e.z - s.z1) < 2.5) { bd = d; best = e } }
          if (best) { this.hurt(best, s.dmg, s.team, s.from, true); this.emit({ e: 'arrowHit', x: best.x, y: best.y, z: best.z + 1 }) }
          else { const h = this.buildings.find((q) => q.team !== s.team && this.gapTo(q, s.x1, s.y1) < 0.6); if (h) this.hurtBuilding(h, s.dmg * s.vsB, s.team, s.from); this.emit({ e: 'arrowWood', x: s.x1, y: s.y1, z: s.z1 }) }
        }
        continue
      }
      const z = this.map.stand(s.x1, s.y1), R = s.from && this.building(s.from) ? 6 : 3.75, core = R * 0.4
      this.emit({ e: 'boom', x: s.x1, y: s.y1, z })
      for (const u of this.around(s.x1, s.y1, R + 0.5, 1 - s.team)) { const d = hyp(u.x - s.x1, u.y - s.y1), f = d < core ? 1 : 1 - ((d - core) / (R + 0.5 - core)) * 0.65; if (Math.abs(u.z - z) < 4) this.hurt(u, s.dmg * f, s.team, s.from) }
      for (const b of [...this.buildings]) if (b.team !== s.team && this.gapTo(b, s.x1, s.y1) < 2.5) { const c = this.nearCorner(b, s.x1, s.y1, 3); if (c >= 0) { this.hurtCorner(b, c, s.dmg * s.vsB); this.touched(b, s.from) } else this.hurtBuilding(b, s.dmg * s.vsB, s.team, s.from) }
      for (const q of [...this.ships]) if (q.team !== s.team && !q.dead && this.fleet.dist(q, s.x1, s.y1) < 3) this.fleet.hurt(q, s.dmg * 2, s.team)
    }
  }
  /** metres from a point to a building's walls (0 inside) */
  gapTo(b: Building, x: number, y: number) {
    if (b.kind === 'mine') return Math.max(0, hyp(b.hx - x, b.hy - y) - 1.5)
    const r = BUILDINGS[b.kind], c = cos(b.yaw), s = sin(b.yaw), dx = x - b.cx, dy = y - b.cy
    const u = Math.max(0, Math.abs(dx * c + dy * s) - (r.w[1] - r.w[0]) / 2), v = Math.max(0, Math.abs(-dx * s + dy * c) - (r.d[1] - r.d[0]) / 2)
    return hyp(u, v)
  }

  // ---------------------------------------------------------------- harm
  hurt(u: Unit, dmg: number, by: number, from: number, shot = false) {
    if (u.dead || this.over >= 0) return
    const worn = shot ? dmg * (1 - (u.r.resist ?? 0)) : dmg
    // horse and rider take the blow together: the horse all of it, the rider a fifth less
    const horse = u.on ? this.unit(u.on) : null, pair = horse?.kind === 'horse' && dmg < 1e5
    this.wound(u, pair ? worn * (1 - MOUNT.horseGuard) : worn, by, from)
    if (pair) this.wound(horse!, dmg, by, from)
  }
  private wound(u: Unit, dmg: number, by: number, from: number) {
    if (u.dead) return
    u.hp -= dmg; u.hurtAt = this.time
    this.alert(u.team, u.x, u.y, u.kind === 'king' ? 'King David is under attack!' : 'Your troops are under attack!')
    if (u.hp > 0) {
      if (this.command.roaming(u)) this.command.struck(u)
      // he turns on whoever strikes him, unless he was told to march
      const foe = this.unit(from)
      if (foe && !u.rider && this.canGet(u, foe) && !this.unit(u.target) && !u.ctrl && (u.order.t === 'idle' || u.order.t === 'amove') && !this.meek(u) && !u.praying && !u.aimAt && !this.command.roaming(u) && this.command.mayFight(u, foe.x, foe.y)) { const d = hyp(foe.x - u.x, foe.y - u.y); if (d < (u.stance === 'hold' ? u.r.reach + 1 : 45) && this.sees(u.team, foe)) u.target = foe.id }
      return
    }
    u.hp = 0; u.dead = this.time || 0.01
    if (u.on || u.r.mount) this.mounts.fallen(u)
    u.vx = u.vy = 0; u.ctrl = null; u.praying = false
    const R = this.realms[u.team]
    R.lost++; this.realms[by].killed++
    this.emit({ e: 'death', x: u.x, y: u.y, z: u.z, team: u.team, kind: u.kind })
    if (u.kind === 'king' || u.kind === 'jonathan') { if (u.kind === 'king') R.kingAt = this.time + RULES.respawn; else R.jonathanAt = this.time + RULES.respawn; this.emit({ e: 'fallen', team: u.team, kind: u.kind }) }
    this.census()
  }
  hurtBuilding(b: Building, dmg: number, by: number, from: number) {
    if (b.dead || this.over >= 0) return
    b.hp -= dmg; this.touched(b, from)
    if (b.hp <= 0) this.raze(b, by)
  }
  touched(b: Building, from: number) {
    b.hurtAt = this.time
    // (idle men about the place run to its help)
    const foe = this.unit(from)
    if (foe && this.sees(b.team, foe)) for (const u of this.around(b.cx, b.cy, 45, b.team)) if (this.canGet(u, foe) && u.order.t === 'idle' && u.stance === 'aggressive' && !this.meek(u) && !u.ctrl && !u.aimAt && !this.unit(u.target) && this.command.mayFight(u, foe.x, foe.y)) { u.target = foe.id }
    this.alert(b.team, b.cx, b.cy, `Your ${b.name} is under attack!`)
  }

  /** may he go for him: one on a deck is for bows, and for blades while the ship lies landed with room for one more */
  private canGet(u: Unit, foe: Unit) { return !foe.rider || (u.r.ranged ? foe.rider.deck && !u.r.siege : this.fleet.open(foe)) }
  /** he went down with his ship, on her deck, without a cry; nobody's kill */
  drown(u: Unit) {
    if (u.dead) return
    u.hp = 0; u.dead = this.time || 0.01; u.vx = u.vy = 0; u.ctrl = null; u.swing = -1; if (u.rider) u.rider.quiet = true
    const R = this.realms[u.team]; R.lost++
    if (u.kind === 'king' || u.kind === 'jonathan') { if (u.kind === 'king') R.kingAt = this.time + RULES.respawn; else R.jonathanAt = this.time + RULES.respawn; this.emit({ e: 'fallen', team: u.team, kind: u.kind }) }
    this.census()
  }

  /** those who never strike: Builders and horses */
  meek(u: Unit) { return u.kind === 'builder' || u.kind === 'horse' }

  // ---------------------------------------------------------------- troops
  spawn(kind: UnitKind, team: number, x: number, y: number): Unit {
    const n = this.nav
    if (!n.free(n.cell(x, y))) { const k = n.near(x, y, this.region || 0); if (k >= 0) { x = n.cx(k); y = n.cy(k) } }
    const r = TROOPS[kind], z = this.map.stand(x, y)
    const u: Unit = {
      id: this.uid++, team, kind, r, x, y, z, px: x, py: y, pz: z, yaw: 0, pyaw: 0, vx: 0, vy: 0, hp: r.hp, dead: 0, order: { t: 'idle' }, queue: [], stance: kind === 'builder' || kind === 'spy' ? 'hold' : 'aggressive', target: 0,
      homeX: x, homeY: y, cool: 0, swing: -1, struck: false, aimYaw: 0, look: Math.floor(this.rnd() * 8), stuck: 0, hurtAt: -99, seenAt: -99, working: false, running: false, wx: x, wy: y, wayAt: -99, platoon: 0, ctrl: null, jump: 0, vz: 0, attackers: 0, rider: null, pushed: 0, on: 0, under: 0, fly: null, praying: false, pace: 0, aimAt: null, letGo: -99, bow: 0, was: 0, perch: 0, way: 0, aside: null, face: null,
    }
    this.units.push(u); this.byId.set(u.id, u)
    return u
  }
  /** troops of a team (or either: -1) within r of a point */
  around(x: number, y: number, r: number, team = -1): Unit[] {
    const out: Unit[] = [], r2 = r * r, a = Math.floor((x - r) / HASH), b = Math.floor((x + r) / HASH), c = Math.floor((y - r) / HASH), d = Math.floor((y + r) / HASH)
    for (let j = c; j <= d; j++) for (let i = a; i <= b; i++) {
      const cell = this.hash.get(j * 4096 + i)
      if (!cell || !cell.length) continue
      for (let k = 0; k < cell.length; k++) { const u = cell[k]; if (!u.dead && (team < 0 || u.team === team) && sq(u.x - x) + sq(u.y - y) <= r2) out.push(u) }
    }
    return out
  }
  private forAround(x: number, y: number, r: number, team: number, fn: (u: Unit) => void) {
    const r2 = r * r, a = Math.floor((x - r) / HASH), b = Math.floor((x + r) / HASH), c = Math.floor((y - r) / HASH), d = Math.floor((y + r) / HASH)
    for (let j = c; j <= d; j++) for (let i = a; i <= b; i++) {
      const cell = this.hash.get(j * 4096 + i)
      if (!cell || !cell.length) continue
      for (let k = 0; k < cell.length; k++) { const u = cell[k]; if (!u.dead && (team < 0 || u.team === team) && sq(u.x - x) + sq(u.y - y) <= r2) fn(u) }
    }
  }
  private countAround(x: number, y: number, r: number, team: number) {
    let n = 0
    const r2 = r * r, a = Math.floor((x - r) / HASH), b = Math.floor((x + r) / HASH), c = Math.floor((y - r) / HASH), d = Math.floor((y + r) / HASH)
    for (let j = c; j <= d; j++) for (let i = a; i <= b; i++) {
      const cell = this.hash.get(j * 4096 + i)
      if (!cell || !cell.length) continue
      for (let k = 0; k < cell.length; k++) { const u = cell[k]; if (!u.dead && (team < 0 || u.team === team) && sq(u.x - x) + sq(u.y - y) <= r2) n++ }
    }
    return n
  }
  private rehash() {
    for (let i = 0; i < this.hashUsed.length; i++) this.hashUsed[i].length = 0
    this.hashUsed.length = this.decks.length = 0
    for (let i = 0; i < this.units.length; i++) {
      const u = this.units[i]
      if (u.rider?.deck && !u.dead) this.decks.push(u)
      if (u.dead || u.rider || (u.under && !u.fly)) continue          // (a ridden horse and its rider are one mark)
      const k = Math.floor(u.y / HASH) * 4096 + Math.floor(u.x / HASH)
      let l = this.hash.get(k)
      if (!l) { l = []; this.hash.set(k, l) }
      if (!l.length) this.hashUsed.push(l)
      l.push(u)
    }
  }

  give(u: Unit, o: Order, add = false) {
    if (add && u.order.t !== 'idle') { u.queue.push(o); return }
    if (!add) u.queue.length = 0
    u.order = o; u.target = 0; u.working = false; u.stuck = 0; u.wayAt = -99; u.face = null
    if (o.t === 'move' || o.t === 'amove') { u.homeX = o.x; u.homeY = o.y }
    if (o.t === 'idle') { u.homeX = u.x; u.homeY = u.y }
  }
  private next(u: Unit) {
    const q = u.queue.shift(), face = 'face' in u.order && !u.queue.length ? u.order.face ?? null : null
    if (q) { const rest = u.queue; u.queue = []; this.give(u, q); u.queue = rest } else { u.order = { t: 'idle' }; u.homeX = u.x; u.homeY = u.y; u.face = face }
  }
  /** a body of men to a place, each to his own spot in their formation */
  spots(us: Unit[], x: number, y: number, face?: number, shape: Shape = 0): { u: Unit; x: number; y: number }[] { return this.fit(us, slots(us, x, y, shape, face), x, y).map((p, i) => ({ u: us[i], x: p[0], y: p[1] })) }
  /** places on ground one can stand on: those over a brink or in a wall come to a free one by the middle */
  fit(us: Unit[], S: [number, number][], x: number, y: number): [number, number][] {
    if (!us.length) return []
    const n = this.nav, used = new Set<number>(), reg = this.regionOf(us[0]), near = n.near(x, y, reg), c0 = near >= 0 ? near : n.near(x, y), ox = c0 >= 0 ? n.cx(c0) : x, oy = c0 >= 0 ? n.cy(c0) : y
    return S.map(([X, Y]) => {
      const k = n.cell(X, Y)
      if (n.free(k) && !used.has(k) && n.clear(ox, oy, X, Y)) { used.add(k); return [X, Y] }
      for (let r = 0; r < 9; r++) for (let a = 0; a < Math.max(1, r * 6); a++) { const A = (a / (r * 6 || 1)) * 6.283, p = ox + cos(A) * r * 1.3, q = oy + sin(A) * r * 1.3, c = n.cell(p, q); if (n.free(c) && !used.has(c) && n.clear(ox, oy, p, q)) { used.add(c); return [n.cx(c), n.cy(c)] } }
      return [ox, oy]
    })
  }
  half(b: Building) { const r = BUILDINGS[b.kind]; return { hw: (r.w[1] - r.w[0]) / 2, hd: (r.d[1] - r.d[0]) / 2 } }
  runOf(u: Unit) { return u.on ? MOUNT.speed : u.r.run }
  /** the pace he was ordered to go at */
  speedOf(u: Unit) { return u.on ? MOUNT.speed : 'walk' in u.order && u.order.walk ? u.r.walk : u.r.run }
  /** they go at a run, unless told to walk; together: the slowest sets the pace and they keep their formation on the way */
  move(us: Unit[], x: number, y: number, attack: boolean, add = false, face?: number, shape: Shape = 0, together = true, walk = false) {
    if (!us.length) return
    if (!add) this.command.clear(us)
    const f = this.fieldTo(x, y, this.regionOf(us[0]))
    for (const s of this.spots(us, x, y, face, shape)) this.give(s.u, { t: attack && !this.meek(s.u) && !s.u.r.mount ? 'amove' : 'move', x: s.x, y: s.y, f, face, walk }, add)
    if (!add) this.command.march(us, x, y, shape, together, face)
  }
  attack(us: Unit[], id: number, add = false, shape: Shape = 0, together = true) {
    if (!add) this.command.clear(us)
    const go: Unit[] = []
    for (const u of us) if (u.rider || u.kind === 'horse' || (u.kind === 'lion' && !this.unit(id))) continue; else if (u.kind !== 'builder') { this.give(u, { t: 'attack', id }, add); go.push(u) } else { const b = this.byId.get(id); if (b && !('plan' in b)) this.move([u], b.x, b.y, false, add) }
    if (!add) this.command.approach(go, id, shape, together)
  }
  patrol(us: Unit[], x: number, y: number) { if (us.length) this.command.patrol(us, [[us.reduce((s, u) => s + u.x, 0) / us.length, us.reduce((s, u) => s + u.y, 0) / us.length], [x, y]], 0) }
  build(us: Unit[], id: number, add = false) { if (!add) this.command.clear(us); for (const u of us) if (u.kind === 'builder') this.give(u, { t: 'build', id }, add) }
  stop(us: Unit[]) { this.command.clear(us); for (const u of us) this.give(u, { t: 'idle' }) }

  // ---------------------------------------------------------------- sight
  seeCell(x: number, y: number) { const n = this.seeN; return Math.min(n - 1, Math.max(0, Math.floor((y + this.map.half) / SEE))) * n + Math.min(n - 1, Math.max(0, Math.floor((x + this.map.half) / SEE))) }
  sees(team: number, u: Unit) {
    if (!this.sight[team][this.seeCell(u.x, u.y)]) return false
    return u.kind !== 'spy' || this.time - u.seenAt < 4
  }
  spots1(team: number, x: number, y: number) { return this.sight[team][this.seeCell(x, y)] === 1 }
  private look() {
    const n = this.seeN
    for (let t = 0; t < 2; t++) {
      const S = this.sight[t], E = this.explored[t]
      S.fill(0)
      if (this.cheat?.eyes[t]) { S.fill(1); E.fill(1) }
      const eye = (x: number, y: number, r: number) => {
        const R = r / SEE, cx = (x + this.map.half) / SEE - 0.5, cy = (y + this.map.half) / SEE - 0.5
        for (let j = Math.max(0, Math.ceil(cy - R)); j <= Math.min(n - 1, cy + R); j++) {
          const w = Math.sqrt(R * R - sq((j - cy))), a = Math.max(0, Math.ceil(cx - w)), b = Math.min(n - 1, Math.floor(cx + w))
          if (b >= a) { S.fill(1, j * n + a, j * n + b + 1); E.fill(1, j * n + a, j * n + b + 1) }
        }
      }
      for (const u of this.units) if (u.team === t && !u.dead) eye(u.x, u.y, u.r.sight * 1.35)
      for (const s of this.ships) if (s.team === t && !s.dead) eye(s.x, s.y, s.plan.sight)
      for (const b of this.buildings) if (b.team === t) eye(b.cx, b.cy, b.done ? BUILDINGS[b.kind].sight : 8)
      for (const b of this.buildings) if (!b.known[t] && S[this.seeCell(b.cx, b.cy)]) b.known[t] = true
    }
    // a spy is seen from near at hand
    for (const u of this.units) if (u.kind === 'spy' && !u.dead && this.countAround(u.x, u.y, 7, 1 - u.team)) u.seenAt = this.time
    this.sightVersion++
  }

  // ---------------------------------------------------------------- the step of a troop
  private pickTarget(u: Unit): number {
    const o = u.order, r = u.r
    if (this.meek(u)) return 0
    let reach = r.ranged ? r.reach : r.acquire
    if (u.stance === 'hold') reach = r.ranged ? r.reach : r.reach + 1.2
    else if (u.stance === 'defensive') reach = Math.min(reach, r.ranged ? r.reach : 11)
    if (u.kind === 'spy' && o.t === 'idle' && u.stance === 'hold') return 0
    if (this.time - u.letGo < 2.5) return 0
    const tied = this.command.tied(u)
    let best = 0, bs = 1e9
    this.forAround(u.x, u.y, reach, 1 - u.team, (e) => {
      if (!this.sees(u.team, e) || e.kind === 'horse') return
      if (!r.ranged && e.z - u.z > 3 && this.mounts.flying(e)) return
      const d = hyp(e.x - u.x, e.y - u.y)
      if (d < r.min || (tied && !this.command.mayFight(u, e.x, e.y))) return
      let s = d + (r.ranged ? 0 : e.attackers * 1.6) + (e.id === u.target ? -3 : 0) + (e.kind === 'builder' ? 6 : 0)
      if (!r.ranged && Math.abs(e.z - u.z) > 1.2 && !this.nav.clear(u.x, u.y, e.x, e.y)) s += 18
      if (r.siege) s += 12 - 2 * Math.min(6, this.countAround(e.x, e.y, 4, e.team))
      if (s < bs) { bs = s; best = e.id }
    })
    if (!r.siege) for (const e of this.decks) {
      const d = hyp(e.x - u.x, e.y - u.y)
      if (e.team === u.team || d > reach || !this.sees(u.team, e) || (tied && !this.command.mayFight(u, e.x, e.y)) || (!r.ranged && (o.t !== 'idle' || u.stance !== 'aggressive' || !this.fleet.open(e)))) continue
      const s = d + (e.id === u.target ? -3 : 0) + (r.ranged ? 0 : 3)
      if (s < bs) { bs = s; best = e.id }
    }
    if (!r.ranged && bs > reach + 14) best = 0
    if (best && !r.siege) return best
    // a foe's hull within reach
    if (o.t !== 'build') for (const s of this.ships) { if (s.team === u.team || s.dead || !this.spots1(u.team, s.x, s.y)) continue; const d = this.fleet.dist(s, u.x, u.y); if (d > (r.ranged ? r.reach : 3) || d < r.min) continue; if (d + 4 < bs) { bs = d + 4; best = s.id } }
    if (best && !r.siege) return best
    if (u.stance === 'hold' && !r.ranged) return best
    // no man in reach: the walls
    if (o.t === 'amove' || r.siege || (o.t === 'idle' && u.stance === 'aggressive')) {
      const far = o.t === 'amove' ? Math.max(reach, 26) : reach
      for (const b of this.buildings) {
        if (b.team === u.team || !b.known[u.team]) continue
        const d = this.gapTo(b, u.x, u.y)
        if (d > far || d < r.min || (tied && !this.command.mayFight(u, b.cx, b.cy))) continue
        const s = d + (r.siege ? -10 : 8) + (b.kind === 'tower' || b.kind === 'cattower' ? -5 : b.kind === 'castle' ? 3 : 0)
        if (s < bs) { bs = s; best = b.id }
      }
    }
    return best
  }

  /** heads along a field; true once there is a way to follow */
  private follow(u: Unit, f: Field | null, tx: number, ty: number): [number, number] | null {
    const n = this.nav, k = n.cell(u.x, u.y)
    if (hyp(tx - u.x, ty - u.y) < 60 && n.clear(u.x, u.y, tx, ty)) return [tx, ty]
    if (!f) return [tx, ty]
    if (f.version !== this.navVersion) f = this.field(f.key, f.goals)
    if (!f.dist) return null
    if (this.tick - u.wayAt < 6 && hyp(u.wx - u.x, u.wy - u.y) > 0.8) return [u.wx, u.wy]
    // down the slope of the distances, and as far along it as he can see
    const d = f.dist, step = [1, n.n, -1, -n.n, n.n + 1, n.n - 1, -n.n - 1, -n.n + 1]
    let c = k, far = -1
    if (d[k] === FAR) { let b = FAR; for (let r = 0; r < 8; r++) { const q = k + step[r]; if (d[q] < b) { b = d[q]; far = q } } if (far < 0) return [tx, ty]; u.wx = n.cx(far); u.wy = n.cy(far); u.wayAt = this.tick; return [u.wx, u.wy] }
    for (let i = 0; i < 26; i++) {
      let b = d[c], q = -1
      for (let r = 0; r < 8; r++) { if (!(n.conn[c] & (1 << r))) continue; const e = c + step[r]; if (n.solid[e]) continue; const v = d[e] + (r > 3 ? 4 : 0); if (v < b) { b = v; q = e } }
      if (q < 0) break
      c = q
      if ((i & 1) || i < 3) { if (n.clear(u.x, u.y, n.cx(c), n.cy(c))) far = c; else break }
    }
    if (far < 0) { if (c === k) return d[k] < 30 ? null : [tx, ty]; far = c }
    // (each a little to his own side, so that a column has a breadth)
    const s = ((u.id * 37) % 9) / 9 - 0.44
    u.wx = n.cx(far) + s; u.wy = n.cy(far) + (((u.id * 53) % 9) / 9 - 0.44); u.wayAt = this.tick
    return [u.wx, u.wy]
  }

  private stepUnit(u: Unit) {
    const r = u.r, n = this.nav
    u.cool = Math.max(0, u.cool - DT)
    if ((u.kind === 'king' || u.kind === 'jonathan') && this.time - u.hurtAt > RULES.restDelay) u.hp = Math.min(r.hp, u.hp + r.hp * RULES.restRate * DT)
    const mount = u.on ? this.unit(u.on) : null
    if (u.fly?.air) return this.mounts.fly(u, u)
    if (mount?.fly?.air) { if (u.ctrl) this.heroBlow(u); else if (u.swing >= 0) u.swing = -1; return this.mounts.fly(u, mount) }
    if (u.jump > 0 || u.vz > 0) { u.jump += u.vz * DT; u.vz -= (u.on ? MOUNT.fall : 15.68) * DT; const low = u.kind === 'spy' && u.ctrl && u.vz <= 0 ? this.crown(u, u.jump - u.vz * DT * 2) : 0; u.perch = low; if (u.jump <= low) { u.jump = low; u.vz = 0 } }
    if (u.bow && !u.ctrl) { u.bow = u.was = 0; u.swing = -1 }
    let gx = 0, gy = 0, want = 0          // the way he heads and how fast
    u.working = false
    if (u.praying) { u.vx = u.vy = 0; return }
    if (u.ctrl) return this.stepPlayed(u)
    if (u.aimAt && u.order.t === 'idle') return this.bombard(u)

    let foe: Mark | null = null
    if (!this.meek(u)) {
      const o = u.order
      if (o.t === 'attack') { foe = this.mark(o.id); if (foe && 'r' in foe && foe.rider && this.sees(u.team, foe)) { foe = this.fleet.reach(u, foe); if (!foe && u.order === o) this.next(u) } else if (!foe || ('r' in foe && ((!this.sees(u.team, foe) && this.time - u.hurtAt > 6))) || ('plan' in foe && !this.spots1(u.team, foe.x, foe.y))) { foe = null; this.next(u) } }
      else if (o.t === 'board' || o.t === 'mount' || o.t === 'pray') { /* he goes to the ship, the saddle, the altar */ }
      else if (o.t !== 'move') {
        if ((this.tick + u.look) % 8 === 0) { const had = u.target; u.target = this.pickTarget(u); if (had && !u.target) { const t = this.unit(had); if (t && this.sees(u.team, t) && hyp(t.x - u.x, t.y - u.y) < r.acquire * 1.5 && u.stance === 'aggressive') u.target = had } }
        foe = this.mark(u.target)
        if (foe && 'r' in foe && foe.rider) { foe = this.fleet.reach(u, foe); if (!foe) u.target = 0 }
        // he does not run after them for ever
        if (foe && o.t === 'idle' && u.stance !== 'aggressive' && hyp(u.x - u.homeX, u.y - u.homeY) > 13) { foe = null; u.target = 0 }
        if (foe && o.t === 'idle' && hyp(u.x - u.homeX, u.y - u.homeY) > 50) { foe = null; u.target = 0; this.give(u, { t: 'move', x: u.homeX, y: u.homeY, f: this.fieldTo(u.homeX, u.homeY) }) }
      }
    }
    if (foe) {
      const hull = 'plan' in foe ? foe : null, at = hull ? this.fleet.aim(hull, u.x, u.y) : null
      const isB = !('r' in foe), fx = at ? at[0] : isB ? (foe as Building).cx : (foe as Unit).x, fy = at ? at[1] : isB ? (foe as Building).cy : (foe as Unit).y
      const d = hull ? this.fleet.dist(hull, u.x, u.y) : isB ? this.gapTo(foe as Building, u.x, u.y) : hyp(fx - u.x, fy - u.y) - (foe as Unit).r.r + 0.5
      const reach = hull && !r.ranged ? 3.2 : isB && !r.ranged ? r.reach + 0.4 : r.reach
      const ok = d <= reach && d >= r.min && (r.ranged || isB || Math.abs((foe as Unit).z - u.z) < 2)
      if (!isB) (foe as Unit).attackers++
      if (u.swing >= 0) { /* mid-blow: he stands */ u.aimYaw = atan2(fy - u.y, fx - u.x) }
      else if (ok) { u.aimYaw = atan2(fy - u.y, fx - u.x); if (u.cool <= 0) { u.swing = 0; u.struck = false } }
      else if (u.stance === 'hold' && u.order.t !== 'attack' && u.order.t !== 'amove') { /* he holds */ }
      else if (d < r.min) { gx = u.x - fx; gy = u.y - fy; want = r.walk }
      else {
        const f = hull ? this.fieldTo(fx, fy) : isB ? this.fieldToBuilding(foe as Building) : n.clear(u.x, u.y, fx, fy) ? null : this.fieldTo(fx, fy)
        const w = this.follow(u, f, fx, fy)
        if (w) { gx = w[0] - u.x; gy = w[1] - u.y; want = u.order.t === 'attack' && u.pace ? u.pace : r.run }
      }
      // a mounted bowman on his way shoots from the saddle and rides on
      if (ok && u.on && r.ranged && u.order.t === 'amove') { const o = u.order, w = this.follow(u, o.f, o.x, o.y); if (hyp(o.x - u.x, o.y - u.y) < 1) this.next(u); else if (w) { gx = w[0] - u.x; gy = w[1] - u.y; want = r.run } }
      if (u.swing >= 0) this.blow(u, foe)
      else u.yaw = turn(u.yaw, want ? atan2(gy, gx) : u.aimYaw, 9 * DT)
    } else {
      if (u.swing >= 0) { u.swing += DT; if (u.swing > 0.8) u.swing = -1 }
      const o = u.order
      if (o.t === 'move' || o.t === 'amove') {
        const p = this.way(u, o)
        if (p) { gx = p[0] - u.x; gy = p[1] - u.y; want = u.pace || (o.walk ? r.walk : r.run) } else {
        const d = hyp(o.x - u.x, o.y - u.y)
        if (d < 0.5 || (u.stuck > 14 && d < 5) || u.stuck > 90) this.next(u)
        else { const w = this.follow(u, o.f, o.x, o.y); if (w) { gx = w[0] - u.x; gy = w[1] - u.y; want = Math.min(u.pace || (o.walk ? r.walk : r.run), w[0] === o.x ? Math.max(1.6, d * 3.4) : 99) } }
        }
      } else if (o.t === 'board') {
        const p = this.fleet.errand(u, o.id, o.plank, o.raid)
        if (u.rider) return
        if (!p) this.next(u)
        else if (hyp(p.x - u.x, p.y - u.y) > 0.6) { const w = this.follow(u, this.fieldTo(p.x, p.y), p.x, p.y); if (w) { gx = w[0] - u.x; gy = w[1] - u.y; want = o.raid || hyp(p.x - u.x, p.y - u.y) > 9 ? r.run : r.walk } }
      } else if (o.t === 'fell') {
        const x = this.trees[o.i * 3], y = this.trees[o.i * 3 + 1]
        if (!this.treeUp[o.i]) this.next(u)
        else if (hyp(x - u.x, y - u.y) < 1.5) {
          u.working = true; u.yaw = turn(u.yaw, atan2(y - u.y, x - u.x), 8 * DT)
          const c = (this.chop.get(o.i) ?? 0) + DT
          if ((this.tick + u.look * 3) % 16 === 0) this.emit({ e: 'hammer', x: u.x, y: u.y, z: u.z + 1 })
          if (c >= RULES.fell) { this.chop.delete(o.i); this.treeUp[o.i] = 0; this.felled.push(o.i); const k = n.cell(x, y); n.slow[k] = Math.max(0, n.slow[k] - 40); this.emit({ e: 'collapse', x, y, z: u.z, id: 0 }); this.emit({ e: 'removedTree' }) } else this.chop.set(o.i, c)
        } else { const w = this.follow(u, this.fieldTo(x, y), x, y); if (w) { gx = w[0] - u.x; gy = w[1] - u.y; want = r.run } if (u.stuck > 60) this.next(u) }
      } else if (o.t === 'mount' || o.t === 'pray') {
        const p = o.t === 'mount' ? this.mounts.approach(u, o.id) : this.mounts.errand(u)
        if (u.on || u.praying) return
        if (!p) this.next(u)
        else { const w = this.follow(u, this.fieldTo(p.x, p.y), p.x, p.y); if (w) { gx = w[0] - u.x; gy = w[1] - u.y; want = r.run } if (u.stuck > 60) this.next(u) }
      } else if (o.t === 'build') {
        const b = this.building(o.id)
        if (!b || b.team !== u.team || (b.done && b.hp >= this.maxHp(b) - 0.5 && !b.corners.some((c) => c.paid))) {
          this.next(u)
          // (the next site or wound nearby, without being told)
          if (u.order.t === 'idle') { const q = this.buildings.filter((s) => s.team === u.team && (!s.done || (s.hp < this.maxHp(s) * 0.98 && this.time - s.hurtAt > 6)) && hyp(s.cx - u.x, s.cy - u.y) < 45).sort((a, c) => hyp(a.cx - u.x, a.cy - u.y) - hyp(c.cx - u.x, c.cy - u.y))[0]; if (q) this.give(u, { t: 'build', id: q.id }) }
        } else if (this.gapTo(b, u.x, u.y) < 2.2) {
          u.working = true; b.workers++
          u.yaw = turn(u.yaw, atan2(b.cy - u.y, b.cx - u.x), 8 * DT)
          if ((this.tick + u.look * 3) % 16 === 0) this.emit({ e: 'hammer', x: u.x, y: u.y, z: u.z + 1 })
        } else { const w = this.follow(u, this.fieldToBuilding(b), b.kind === 'mine' ? b.hx : b.cx, b.kind === 'mine' ? b.hy : b.cy); if (w) { gx = w[0] - u.x; gy = w[1] - u.y; want = r.run } }
      } else if (!u.aside && u.stance !== 'aggressive' && hyp(u.homeX - u.x, u.homeY - u.y) > 2.5 && u.kind !== 'builder' && this.time - u.hurtAt > 3) this.give(u, { t: 'move', x: u.homeX, y: u.homeY, f: this.fieldTo(u.homeX, u.homeY) })
      if (want) u.yaw = turn(u.yaw, atan2(gy, gx), 9 * DT)
      else if (u.face !== null) { u.yaw = turn(u.yaw, u.face, 6 * DT); if (Math.abs(wrap(u.yaw - u.face)) < 0.02) u.face = null }
    }
    this.travel(u, gx, gy, want)
  }

  /** the next corner of the march he is on */
  private way(u: Unit, o: { way?: [number, number][]; x: number; y: number }): [number, number] | null {
    const w = o.way, n = this.nav
    while (w?.length) {
      const p = w[0], q = w[1] ?? [o.x, o.y], d = hyp(p[0] - u.x, p[1] - u.y)
      if ((d < 1.2 || (d < 6 && hyp(q[0] - u.x, q[1] - u.y) < hyp(q[0] - p[0], q[1] - p[1]))) && n.clear(u.x, u.y, q[0], q[1])) { w.shift(); continue }
      if (d < 0.5) { w.shift(); continue }
      if (u.stuck > 12 || ((this.tick + u.id) % 10 === 0 && !n.clear(u.x, u.y, p[0], p[1]))) { o.way = undefined; return null }     // (pushed off it: the plain way)
      return p
    }
    return null
  }
  /** shooting at a spot of ground until he is told otherwise */
  private bombard(u: Unit) {
    const a = u.aimAt!, r = u.r, b = a.on ? this.building(a.on) : null
    if (a.on && !b) { u.aimAt = null; return }
    const d = b ? this.gapTo(b, u.x, u.y) : hyp(a.x - u.x, a.y - u.y), yaw = atan2(a.y - u.y, a.x - u.x)
    let gx = 0, gy = 0, want = 0
    if (u.swing >= 0) { u.aimYaw = yaw; this.blow(u, b, a) }
    else if (d < r.min) { gx = u.x - a.x; gy = u.y - a.y; want = r.walk; u.yaw = turn(u.yaw, atan2(gy, gx), 9 * DT) }
    else if (d > r.reach) { const w = this.follow(u, this.fieldTo(a.x, a.y, this.regionOf(u)), a.x, a.y); if (w) { gx = w[0] - u.x; gy = w[1] - u.y; want = r.run; u.yaw = turn(u.yaw, atan2(gy, gx), 9 * DT) } }
    else { u.aimYaw = yaw; u.yaw = turn(u.yaw, yaw, 9 * DT); if (u.cool <= 0 && Math.abs(wrap(u.yaw - yaw)) < 0.3) { u.swing = 0; u.struck = false } }
    u.homeX = u.x; u.homeY = u.y
    this.travel(u, gx, gy, want)
  }

  blow(u: Unit, foe: Mark | null, spot: { x: number; y: number } | null = null) {
    const r = u.r
    u.yaw = turn(u.yaw, u.aimYaw, 14 * DT)
    u.swing += DT
    if (!u.struck && u.swing >= r.hitAt) {
      u.struck = true
      if (!foe && spot) {
        const a = this.rnd() * 6.2832, o = 0.9 * Math.sqrt(this.rnd())
        this.atGround(r.siege ? 'stone' : 'arrow', u.team, u.x + cos(u.yaw) * 0.6, u.y + sin(u.yaw) * 0.6, u.z + (r.siege ? 3 : 1.3), spot.x + cos(a) * o, spot.y + sin(a) * o, r.dmg, r.vsBuilding, u.id)
        this.emit({ e: r.siege ? 'catapult' : 'bow', x: u.x, y: u.y, z: u.z + 1.3 })
      }
      if (foe) {
        const isB = !('r' in foe)
        if (u.kind === 'spy') u.seenAt = this.time
        if (r.siege) { this.shoot('stone', u.team, u.x, u.y, u.z + 3, foe, r.dmg, r.vsBuilding, u.id); this.emit({ e: 'catapult', x: u.x, y: u.y, z: u.z + 2 }) }
        else if (r.ranged) { this.shoot('arrow', u.team, u.x + cos(u.yaw) * 0.6, u.y + sin(u.yaw) * 0.6, u.z + 1.3, foe, r.dmg, r.vsBuilding, u.id); this.emit({ e: 'bow', x: u.x, y: u.y, z: u.z + 1.3 }) }
        else if ('plan' in foe) { this.fleet.hurt(foe, r.dmg, u.team); this.emit({ e: 'hitBuilding', x: u.x + cos(u.yaw), y: u.y + sin(u.yaw), z: u.z + 1.1 }) }
        else if (isB) { const b = foe as Building, c = this.nearCorner(b, u.x, u.y, 3.3); if (c >= 0) { this.hurtCorner(b, c, r.dmg * r.vsBuilding); this.touched(b, u.id) } else this.hurtBuilding(b, r.dmg * r.vsBuilding, u.team, u.id); this.emit({ e: 'hitBuilding', x: u.x + cos(u.yaw), y: u.y + sin(u.yaw), z: u.z + 1.1 }) }
        else if (hyp((foe as Unit).x - u.x, (foe as Unit).y - u.y) < r.reach + 1.3) { this.hurt(foe as Unit, r.dmg, u.team, u.id); this.emit({ e: 'hit', x: (foe as Unit).x, y: (foe as Unit).y, z: u.z + 1.1 }) }
      }
      if (!r.ranged) this.emit({ e: 'swing', x: u.x, y: u.y, z: u.z + 1 })
    }
    if (u.swing >= Math.min(r.every, r.hitAt + 0.4)) { u.swing = -1; u.cool = Math.max(0, r.every - (r.hitAt + 0.4)) * (0.92 + this.rnd() * 0.16) }
  }

  /** a hero led by the player's own hand: he goes where the keys say and strikes where he looks */
  private stepPlayed(u: Unit) {
    const c = u.ctrl!, r = u.r, m = hyp(c.x, c.y)
    if ((!this.heroBlow(u) || u.on) && m > 0.1) u.yaw = turn(u.yaw, atan2(c.y, c.x), 11 * DT)
    this.travel(u, c.x, c.y, m > 0.1 ? (u.bow ? r.walk * (u.on ? 1 : u.bow === 5 ? 0.45 : 0.2) : c.look ? r.walk * 0.6 : (c.run ? r.run : r.walk) * (u.swing >= 0 ? 0.45 : 1)) : 0)
    u.homeX = u.x; u.homeY = u.y
    if (!u.on && !u.fly) this.fleet.tryHero(u)
  }
  /** the crown under a Spy's feet, over the ground there; only those no higher than he is */
  crown(u: Unit, top: number, reach = 0) {
    const T = this.trees, C = this.crowns
    let h = 0
    for (let i = 0; i < C.length / 2; i++) {
      if (!this.treeUp[i]) continue
      const dx = T[i * 3] - u.x, dy = T[i * 3 + 1] - u.y, R = C[i * 2 + 1] * 0.85 + reach
      if (Math.abs(dx) > R || Math.abs(dy) > R) continue
      const d = hyp(dx, dy)
      if (d > R) continue
      const q = C[i * 2] * (1 - 0.45 * sq(Math.min(1, d / C[i * 2 + 1]))) + this.map.ground(T[i * 3], T[i * 3 + 1]) - this.map.stand(u.x, u.y)
      if (q <= top && q > h) h = q
    }
    return h
  }
  /** the second press of the jump in the air: a Spy by a tree goes up to its crown */
  climb(u: Unit) { if (u.kind !== 'spy' || u.jump <= 0 || u.perch) return; const h = this.crown(u, 99, 1.25); if (h > u.jump + 0.05) u.vz = Math.min(21, Math.sqrt(2 * 15.68 * (h - u.jump + 0.72))) }
  /** an archer in a player's hand, after VLArcherCombat: the right button draws and holds, let go it looses (let go early, the
   *  draw is finished first; a Spy looses at once, weaker); the left with it held locks the draw, alone it is a blow with the bow */
  private bowHand(u: Unit, lion: boolean): boolean {
    const c = u.ctrl!, big = u.kind === 'longbowman', spy = u.kind === 'spy', FULL = drawOf(u.kind), hit = c.hit && !(u.was & 1) && !lion && !spy, alt = c.alt && !(u.was & 2)
    u.was = +c.hit + 2 * +c.alt
    if (u.bow === 4 && u.swing < 0 && !c.alt) u.bow = 0
    if (u.swing < 0 && u.bow !== 4) {
      if (c.alt && u.cool <= 0) { u.bow = 1; u.swing = 0; u.struck = false } else if (hit && u.cool <= 0) { u.bow = 5; u.swing = 0; u.struck = false } else { u.bow = 0; return false }
    }
    if (u.swing < 0) return false
    if (!u.on) u.yaw = turn(u.yaw, c.yaw, 14 * DT)
    u.aimYaw = c.yaw; u.swing += DT
    if (u.bow === 5) {
      if (!u.struck && u.swing >= (big ? 0.3 : 0.2)) {
        u.struck = true; this.emit({ e: 'swing', x: u.x, y: u.y, z: u.z + 1 })
        for (const e of this.men(u, 1.9)) if (hyp(e.x - u.x, e.y - u.y) <= 1.9 + e.r.r && cos(atan2(e.y - u.y, e.x - u.x) - c.yaw) > 0.3 && Math.abs(e.z - u.z) < 2) { this.hurt(e, big ? 20 : 10, u.team, u.id); this.emit({ e: 'hit', x: e.x, y: e.y, z: e.z + 1.1 }) }
      }
      if (u.swing > (big ? 0.65 : 0.42)) { u.swing = -1; u.bow = 0; u.cool = 0.1 }
      return true
    }
    if (!u.struck) {
      let go = false, share = 1
      if (u.bow === 1) { if (!c.alt) { if (spy) { share = Math.min(1, u.swing / FULL); if (share < 0.4) { u.bow = 0; u.swing = -1; return false } go = true } else u.bow = 2 } else if (hit) u.bow = 3 } else if (u.bow === 3) { if (hit) { u.bow = 0; u.swing = -1; u.cool = 0.1; return false } if (alt) u.bow = 2 }
      if (u.bow === 2 && u.swing >= FULL) go = true
      if (!go) { u.swing = Math.min(u.swing, FULL); return true }
      u.struck = true; u.swing = FULL; u.bow = 4; this.arrow(u, c.yaw, c.far, share)
    }
    if (u.swing > FULL + 0.24) { u.swing = -1; u.cool = 0 }
    return true
  }
  private men(u: Unit, d: number) { const l = this.around(u.x, u.y, d, 1 - u.team); for (const e of this.decks) if (!e.dead && e.team !== u.team && (e.rider!.ship === u.rider?.ship || hyp(e.x - u.x, e.y - u.y) <= d)) l.push(e); return l }
  /** his arrow: at the foe nearest to the line he looks along, else where the crosshair lies */
  private arrow(u: Unit, yaw: number, far: number, share: number) {
    const r = u.r, R = r.reach * 1.2, z = u.z + u.jump + 1.4
    let best: Mark | null = null, bs = 1e9
    for (const e of this.men(u, R)) { const a = Math.abs(wrap(atan2(e.y - u.y, e.x - u.x) - yaw)), d = hyp(e.x - u.x, e.y - u.y); if (a * d < 1.1 + d * 0.035 && a < 0.5 && Math.abs(d - far) < 6 + d * 0.5 && a * 60 + Math.abs(d - far) * 0.3 < bs && this.sees(u.team, e)) { bs = a * 60 + Math.abs(d - far) * 0.3; best = e } }
    if (!best) for (const b of this.buildings) { if (b.team === u.team) continue; const d = this.gapTo(b, u.x, u.y), a = Math.abs(wrap(atan2(b.cy - u.y, b.cx - u.x) - yaw)); if (d < r.reach && a < 0.3 && d < bs) { bs = d; best = b } }
    if (!best) for (const s of this.ships) { if (s.team === u.team || s.dead) continue; const d = this.fleet.dist(s, u.x, u.y), q = this.fleet.aim(s, u.x, u.y), a = Math.abs(wrap(atan2(q[1] - u.y, q[0] - u.x) - yaw)); if (d < R && a < 0.35 && d < bs) { bs = d; best = s } }
    const dmg = r.dmg * (share < 1 ? 0.4 + 0.6 * share : 1)
    if (best) this.shoot('arrow', u.team, u.x, u.y, z, best, dmg, r.vsBuilding, u.id)
    else this.loose(u, yaw, Math.min(R, Math.max(3, far)))
    this.emit({ e: 'bow', x: u.x, y: u.y, z })
  }
  /** his blow or his shot, if he is at one */
  heroBlow(u: Unit): boolean {
    const c = u.ctrl!, r = u.r, lion = u.fly ?? (u.on ? this.unit(u.on)?.fly : null)
    // on the lion the left button is the lion's, the right the rider's own
    if (lion && c.hit) this.mounts.pounce(u)
    if (u.fly) return false
    if (r.ranged) return this.bowHand(u, !!lion)
    const hit = lion ? c.alt : c.hit
    if (hit && u.swing < 0 && u.cool <= 0) { u.swing = 0; u.struck = false; u.aimYaw = c.yaw }
    if (u.swing >= 0) {
      u.swing += DT
      if (!u.on) u.yaw = turn(u.yaw, c.yaw, 14 * DT)
      if (!u.struck && u.swing >= 0.28) {
        u.struck = true
        let any = false
        for (const e of this.men(u, 2.9)) if (hyp(e.x - u.x, e.y - u.y) < 2.9 && Math.abs(wrap(atan2(e.y - u.y, e.x - u.x) - c.yaw)) < 1.05 && Math.abs(e.z - u.z) < 2) { this.hurt(e, r.dmg, u.team, u.id); this.emit({ e: 'hit', x: e.x, y: e.y, z: e.z + 1.1 }); any = true }
        if (!any) for (const b of [...this.buildings]) if (b.team !== u.team && this.gapTo(b, u.x + cos(c.yaw), u.y + sin(c.yaw)) < 1.6) { this.hurtBuilding(b, r.dmg, u.team, u.id); this.emit({ e: 'hitBuilding', x: u.x + cos(c.yaw), y: u.y + sin(c.yaw), z: u.z + 1.1 }); break }
        if (!any && !u.rider) for (const s of this.ships) if (s.team !== u.team && !s.dead && this.fleet.dist(s, u.x + cos(c.yaw), u.y + sin(c.yaw)) < 2) { this.fleet.hurt(s, r.dmg, u.team); this.emit({ e: 'hitBuilding', x: u.x + cos(c.yaw), y: u.y + sin(c.yaw), z: u.z + 1.1 }); break }
        this.emit({ e: 'swing', x: u.x, y: u.y, z: u.z + 1 })
      }
      if (u.swing > 0.62) { u.swing = -1; u.cool = 0.08 }
      return true
    }
    return false
  }

  /** whose way goes before whose */
  private rank(u: Unit) { return u.ctrl ? 3 : u.r.hero ? 2 : u.kind === 'builder' && (u.order.t === 'build' || u.order.t === 'fell') ? 1 : 0 }
  /** those with a claim to a clear way in this step */
  private clearWays() {
    const l = this.ways; l.length = 0
    for (const u of this.units) { u.way = 0; if (u.dead || u.rider || u.under) continue; const k = this.rank(u); if (k && (k === 3 || u.working || u.order.t === 'move' || u.order.t === 'amove' || u.order.t === 'build' || u.order.t === 'fell')) { u.way = k; l.push(u) } }
  }
  private readonly pushed = { x: 0, y: 0, v: 0, by: 0 }
  /** the push he feels from those whose way he stands in, as the original's MakeWay */
  private pushOf(u: Unit) {
    const P = this.pushed, my = this.rank(u), busy = u.swing >= 0 || this.time - u.hurtAt < 3; P.x = P.y = P.v = P.by = 0
    for (const o of this.ways) {
      const rx = u.x - o.x, ry = u.y - o.y
      if (rx > 6 || rx < -6 || ry > 6 || ry < -6 || o === u || o.on === u.id || Math.abs(u.z - o.z) > 1.6) continue
      const foe = o.team !== u.team
      if (o.way < 3 ? foe || my >= o.way : foe && busy || my === 3) continue
      const v = hyp(o.vx, o.vy), c = o.ctrl, cl = c ? hyp(c.x, c.y) : 0, dx = v > 0.3 ? o.vx / v : cl > 0.1 ? c!.x / cl : 0, dy = v > 0.3 ? o.vy / v : cl > 0.1 ? c!.y / cl : 0
      const look = Math.min(3.2, v * 0.45), touch = (o.on ? MOUNT.radius : o.r.r) + u.r.r + 0.3, d = hyp(rx, ry)
      let px = 0, py = 0, k = 0
      if (dx || dy) {
        const along = rx * dx + ry * dy, side = dx * ry - dy * rx
        if (along > -touch * 0.5 && along < look + touch && Math.abs(side) < touch) { const s = Math.abs(side) > 0.04 ? Math.sign(side) : u.id & 1 ? 1 : -1; px = -dy * s + dx * 0.35; py = dx * s + dy * 0.35; k = Math.min(1, Math.max(0.35, 1.2 - along / (look + touch))) }
      }
      if (!k && d < touch - 0.1 && d > 0.01) { px = rx / d; py = ry / d; k = 0.5 }
      if (!k) continue
      if (busy || foe) k *= 0.5
      const l = hyp(px, py); P.x += (px / l) * k; P.y += (py / l) * k; P.v = Math.max(P.v, v, u.r.walk); P.by = o.id
    }
    return P.by !== 0
  }
  /** the first way near this one that can be walked */
  private openWay(u: Unit, x: number, y: number, turns: boolean): [number, number] | null {
    for (let i = 0; i < (turns ? 7 : 1); i++) { const a = YIELD[i], c = cos(a), s = sin(a), X = x * c - y * s, Y = x * s + y * c; if (this.nav.clear(u.x, u.y, u.x + X * 0.95, u.y + Y * 0.95)) return [X, Y] }
    return null
  }

  private travel(u: Unit, gx: number, gy: number, want: number) {
    if (!u.ctrl && !u.on && !u.r.siege && (this.ways.length || u.aside)) {
      const P = this.pushed, r0 = u.r
      if (this.ways.length && this.pushOf(u)) {
        const l = hyp(P.x, P.y), k = Math.min(1, Math.max(0.25, l))
        if (l > 1e-6) {
          if (want) { const o = this.openWay(u, P.x / l, P.y / l, false), g = hyp(gx, gy); if (o && g > 0.01) { gx = gx / g + o[0] * 0.9; gy = gy / g + o[1] * 0.9 } }
          else if (u.swing < 0) { u.aside ??= { x: u.x, y: u.y, yaw: u.yaw, t: 0, by: 0 }; u.aside.t = 0; u.aside.by = P.by; const o = this.openWay(u, P.x / l, P.y / l, true); if (o) { gx = o[0]; gy = o[1]; want = Math.min(r0.run, Math.max(r0.walk, P.v * 1.1)) * k } }
        }
      } else if (u.aside) {
        const a = u.aside; a.t += DT
        if (want || u.order.t !== 'idle' || a.t > 8 || u.swing >= 0 || u.target) u.aside = null
        else if (a.t >= 0.6) {
          const by = this.unit(a.by), dx = a.x - u.x, dy = a.y - u.y, d = hyp(dx, dy)
          if (by && hyp(by.x - a.x, by.y - a.y) < 1.25) { /* he waits until his spot is free */ }
          else if (d < 0.3) { u.face = a.yaw; u.aside = null }
          else { const o = this.openWay(u, dx / d, dy / d, true); if (o) { gx = o[0]; gy = o[1]; want = r0.walk * Math.min(1, Math.max(0.35, d / 1.2)); u.yaw = turn(u.yaw, atan2(gy, gx), 9 * DT) } else u.aside = null }
        }
      }
    }
    const rank = this.rank(u)
    const L = hyp(gx, gy), r = u.r, rr = u.on ? MOUNT.radius : r.r
    if (u.on && want && (u.ctrl || (!u.pace && want >= r.walk * 0.95))) want = MOUNT.speed
    let vx = 0, vy = 0
    if (want && L > 0.01) { vx = (gx / L) * want; vy = (gy / L) * want }
    if (want && this.map.water(u.x, u.y) > -50) { const k = wadePace(this, u, vx, vy); vx *= k; vy *= k }
    const a = Math.min(1, DT * 9)
    u.vx += (vx - u.vx) * a; u.vy += (vy - u.vy) * a
    if (!want && hyp(u.vx, u.vy) < 0.15) u.vx = u.vy = 0
    u.running = !!u.on || hyp(u.vx, u.vy) > r.walk * 1.2
    let dx = u.vx * DT, dy = u.vy * DT
    // shoulder room
    const near = rr + 1.5
    this.forAround(u.x, u.y, near, -1, (o) => {
      if (o === u || o.id === u.on || o.id === u.under || Math.abs(o.z - u.z) > 3) return
      const ox = u.x - o.x, oy = u.y - o.y, d = hyp(ox, oy), min = (rr + (o.on ? MOUNT.radius : o.r.r)) * (o.team === u.team ? 1.05 : 1)
      if (d >= min) return
      if (o.team === u.team && (o.way > rank || (u.way && u.way > this.rank(o)))) return      // (through one another, while the lesser steps aside)
      const push = (min - d) * (o.r.siege && !r.siege ? 0.5 : r.siege && !o.r.siege ? 0.05 : 0.24) * (u.ctrl ? 0.4 : 1)
      if (d < 0.01) { dx += (((u.id * 7) % 5) - 2) * 0.02; dy += (((u.id * 11) % 5) - 2) * 0.02 } else {
        dx += (ox / d) * push; dy += (oy / d) * push
        if (want && o.vx * u.vx + o.vy * u.vy <= 0) { dx += (-oy / d) * push * 0.6; dy += (ox / d) * push * 0.6 }    // (past one who stands or comes the other way: to the same hand)
      }
    })
    const x0 = u.x, y0 = u.y
    this.shift(u, dx, dy)
    const got = hyp(u.x - x0, u.y - y0)
    if (want && got < want * DT * 0.3) u.stuck++; else u.stuck = Math.max(0, u.stuck - 2)
    if (u.stuck > 0 && u.stuck % 20 === 0) u.wayAt = -99
    if (u.ctrl && this.mounts.flying(u)) return
    const z = this.map.stand(u.x, u.y)
    u.z += (z - u.z) * Math.min(1, DT * 12)
    if (Math.abs(z - u.z) > 1.5) u.z = z
  }
  private shift(u: Unit, dx: number, dy: number) {
    const n = this.nav, k = n.cell(u.x, u.y)
    const go = (X: number, Y: number) => { const q = n.cell(X, Y); if (q !== k && !n.steps(k, q) && !((u.on || u.fly) && this.mounts.hop(u, X, Y))) return false; u.x = X; u.y = Y; return true }
    if (go(u.x + dx, u.y + dy)) return
    if (Math.abs(dx) > Math.abs(dy) ? go(u.x + dx, u.y) || go(u.x, u.y + dy) : go(u.x, u.y + dy) || go(u.x + dx, u.y)) return
    if (n.solid[k]) { const q = n.near(u.x, u.y, this.region); if (q >= 0) { u.x += Math.sign(n.cx(q) - u.x) * 0.15; u.y += Math.sign(n.cy(q) - u.y) * 0.15 } }
  }

  /** a push by his own strength: the lion's spring */
  nudge(u: Unit, dx: number, dy: number, air: boolean) { const x = u.x, y = u.y; if (air) { if (this.map.stand(x + dx, y + dy) < u.z + 0.4) { u.x += dx; u.y += dy } } else this.shift(u, dx, dy); return hyp(u.x - x, u.y - y) > hyp(dx, dy) * 0.4 }

  // ---------------------------------------------------------------- the whole step
  step() {
    this.tick++; this.time += DT
    if (this.over >= 0) { for (const u of this.units) { u.px = u.x; u.py = u.y; u.pz = u.z; u.pyaw = u.yaw }; this.stepShots(); return }
    this.solveFields()
    this.rehash()
    for (const u of this.units) u.attackers = 0
    for (const u of this.units) { const t = this.unit(u.target); if (t && !u.dead) t.attackers++ }
    this.stepBuildings()
    this.command.tick(DT); this.clearWays()
    for (const u of this.units) { u.px = u.x; u.py = u.y; u.pz = u.z; u.pyaw = u.yaw; if (u.rider || u.under) continue; if (!u.dead) this.stepUnit(u) }
    this.mounts.tick()
    this.fleet.tick()
    for (const u of this.units) if (u.rider) this.fleet.ride(u)
    this.stepShots()
    if (this.cheat) cheats(this)
    if (this.tick % 5 === 0) this.look()
    if (this.tick % 20 === 0) {
      for (let i = this.units.length - 1; i >= 0; i--) { const u = this.units[i]; if (u.dead && this.time - u.dead > 14) { this.units.splice(i, 1); this.byId.delete(u.id) } }
      for (let t = 0; t < 2; t++) {
        const R = this.realms[t], c = R.castle
        if (!c) continue
        for (const [k, at] of [['king', 'kingAt'], ['jonathan', 'jonathanAt']] as const) if (R[at] && this.time >= R[at]) { R[at] = 0; this.spawn(k, t, c.hx, c.hy); this.emit({ e: 'risen', team: t, kind: k }) }
      }
      this.census()
    }
  }
}
const YIELD = [0, 35, -35, 70, -70, 110, -110].map((d) => (d * 3.141592653589793) / 180)
export function turn(a: number, b: number, max: number) { const d = wrap(b - a); return wrap(a + Math.max(-max, Math.min(max, d))) }
