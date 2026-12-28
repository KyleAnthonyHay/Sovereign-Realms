// One battle as the player has it: what is chosen, what the mouse and keys mean, what is drawn over the field.
import * as THREE from 'three'
import type { Assets } from './core/assets.ts'
import type { Sound } from './core/audio.ts'
import { ME } from './core/me.ts'
import { BUILDINGS, RULES, TROOPS, type BuildingKind, type Stance, type UnitKind } from './core/rules.ts'
import { SHIPS, type ShipKind } from './core/ships.ts'
import { Eye } from './input/camera.ts'
import { Marks } from './render/marks.ts'
import type { Link, Setup } from './net/link.ts'
import { Orders, sum, type Cmd } from './net/orders.ts'
import type { View } from './render/view.ts'
import { Commander } from './sim/ai.ts'
import type { Harbour, Ship } from './sim/fleet.ts'
import { DT, World, type Building, type Field, type Unit } from './sim/world.ts'

export const GROUPS = ['', '#f0b440', '#4fd3e6', '#e268d8', '#ef7a3a', '#e9e6dc', '#9d86f2']
export interface Settings { quality: 'low' | 'medium' | 'high'; master: number; sfx: number; ambience: number; edge: boolean; scale: number; bars: boolean; lens: 'wide' | 'medium' }
type Mode = 'attack' | 'patrol' | 'rally' | 'unload' | null
type Under = Unit | Building | Ship
export interface Note { text: string; bad: boolean; at: number; x?: number; y?: number; icon: number }

export class Game {
  readonly world: World
  readonly ais: Commander[]
  readonly orders: Orders
  readonly link: Link
  readonly setup: Setup
  /** the realm this player belongs to */
  readonly team: number
  readonly eye: Eye
  readonly view: View
  readonly sound: Sound
  readonly set: Settings
  readonly marks: Marks
  sel: Unit[] = []
  bld: Building | null = null
  /** ships are never chosen together with troops */
  ships: Ship[] = []
  port: Harbour | null = null
  fleets = new Map<number, number>()         // ship -> its number, 1..6
  sure = 0                                  // K was pressed once: until when the second counts
  mineAt = -1                       // a mine nobody holds, chosen
  mode: Mode = null
  placing: { kind: BuildingKind; yaw: number; x: number; y: number; z: number; why: string | null; again: boolean } | null = null
  notes: Note[] = []
  hero = false
  /** through his own eyes; and the overview to come back to, if it was there that V was pressed */
  first = false; private from: { x: number; y: number; dist: number; yaw: number } | null = null
  private led = 0; private wish = 0; private notch = { n: 0, at: 0 }
  paused = false
  hover: Under | null = null
  hoverPort: Harbour | null = null
  hoverMine = -1
  mouse = { x: 0, y: 0, in: false }
  keys = new Set<string>()
  onOver: (won: boolean) => void = () => {}
  onPause: () => void = () => {}
  buildOpen = false
  private over2d: CanvasRenderingContext2D
  private acc = 0
  private box: { x: number; y: number } | null = null
  private drag: { x: number; y: number; gx: number; gy: number } | null = null
  private pan: { x: number; y: number; turn: boolean } | null = null
  private lastClick = { t: 0, kind: '' }
  private lastGroup = { t: 0, n: 0 }
  private pings: { x: number; y: number; t: number; c: [number, number, number] }[] = []
  private pops: { x: number; y: number; z: number; t: number; text: string; gold: boolean }[] = []
  private path: { pts: [number, number][]; t: number; attack: boolean } | null = null
  private wanted: { kind: BuildingKind; x: number; y: number } | null = null
  private sent = ''
  /** the room has not given the next turn yet: since when */
  stalled = 0
  speed = 1
  private off: (() => void)[] = []
  private v = new THREE.Vector3()
  private _ray = new THREE.Raycaster()
  private _ndc2 = new THREE.Vector2()
  private _box = new THREE.Box3()
  private _hit = new THREE.Vector3()
  private _lray = new THREE.Ray()
  private _selSet = new Set<Unit>()
  private ended = false
  private lastAlert: { x: number; y: number } | null = null
  private marching = 0
  private legs = 0                          // points laid of the patrol under way

  constructor(a: Assets, view: View, sound: Sound, set: Settings, over: HTMLCanvasElement, link: Link, setup: Setup) {
    this.view = view; this.sound = sound; this.set = set
    this.link = link; this.setup = setup; this.team = ME.team = setup.players.find((p) => p.id === setup.you)?.side ?? 0
    this.world = new World(a.map, { difficulty: setup.difficulty, seed: setup.seed, trees: view.scenery.trees }); this.orders = new Orders(this.world)
    // (a side with no players is led by the commander)
    this.ais = [0, 1].filter((t) => !setup.players.some((p) => p.side === t)).map((t) => new Commander(this.world, t))
    this.eye = new Eye(a.map); this.marks = (view.marks ??= new Marks(view.scene, a.map))
    this.over2d = over.getContext('2d')!
    view.fresh(this.world)
    const k = this.king
    if (k) this.eye.go(k.x, k.y, true, 58)
  }
  get king() { return this.world.units.find((u) => u.team === this.team && u.kind === 'king' && !u.dead) ?? null }
  /** the hero this player leads or could lead: the king, or Jonathan when an ally has the king */
  get lead(): Unit | null { const hs = this.mine.filter((u) => u.r.hero), by = this.orders.hands; return hs.find((u) => u.id === this.wish && (by.get(u.id) ?? this.link.me) === this.link.me) ?? hs.find((u) => by.get(u.id) === this.link.me) ?? hs.find((u) => !by.has(u.id)) ?? null }
  get mine() { return this.world.units.filter((u) => u.team === this.team && !u.dead) }
  get myShips() { return this.world.ships.filter((s) => s.team === this.team && !s.dead) }
  get realm() { return this.world.realms[this.team] }
  do(c: Cmd) { this.link.send(c) }

  note(text: string, icon: number, bad = false, at?: { x: number; y: number }) {
    const t = performance.now()
    if (this.notes.some((n) => n.text === text && t - n.at < 4000)) return
    this.notes.push({ text, bad, at: t, icon, ...at }); if (this.notes.length > 4) this.notes.shift()
    if (at) this.lastAlert = at
  }
  /** says why something cannot be done; true if it could */
  try(r: unknown): boolean { if (typeof r === 'string') { this.note(r, 31, true); this.sound.play('error', 0.5); return false } return true }

  // ---------------------------------------------------------------- choosing
  choose(us: Unit[], add = false) { us = us.filter((u) => !u.rider); this.sel = add ? [...new Set([...this.sel, ...us])] : us; if (us.length || !add) { this.bld = null; this.mineAt = -1; this.ships = []; this.port = null } this.mode = null; this.sure = 0 }
  chooseBuilding(b: Building | null) { this.sel = []; this.ships = []; this.port = null; this.bld = b; this.mineAt = -1; this.mode = null; this.sure = 0 }
  chooseShips(ss: Ship[], add = false) { const was = this.ships; this.chooseBuilding(null); this.ships = add ? [...new Set([...was, ...ss])] : ss }
  choosePort(h: Harbour) { this.chooseBuilding(null); this.port = h }
  group(n: number, make: boolean, add: boolean) {
    const now = performance.now()
    const fleet = this.myShips.filter((s) => this.fleets.get(s.id) === n)
    if (make && this.ships.length) {
      if (this.mine.some((u) => u.platoon === n)) { this.try(`${n} is a platoon of troops: give the ships a free number`); return }
      for (const s of this.ships) this.fleets.set(s.id, n)
      const k = this.myShips.filter((s) => this.fleets.get(s.id) === n).length
      this.note(`Ships ${n}: ${k} ${k === 1 ? 'ship' : 'ships'} (press ${n} to select)`, 26); this.sound.play('click', 0.5); return
    }
    if (!make && fleet.length) { if (this.lastGroup.n === n && now - this.lastGroup.t < 420) this.eye.go(fleet.reduce((a, s) => a + s.x, 0) / fleet.length, fleet.reduce((a, s) => a + s.y, 0) / fleet.length); this.lastGroup = { t: now, n }; this.chooseShips(fleet, add); return }
    if (make && fleet.length) { this.try(`${n} is a group of ships: give the troops a free number`); return }
    if (make) { for (const u of this.mine) if (u.platoon === n) u.platoon = 0; for (const u of this.sel) u.platoon = n; if (this.sel.length) { this.note(`Platoon ${n}: ${this.sel.length} ${this.sel.length === 1 ? 'troop' : 'troops'}`, 26); this.sound.play('click', 0.5) } return }
    const us = this.mine.filter((u) => u.platoon === n)
    if (!us.length) return
    if (this.lastGroup.n === n && now - this.lastGroup.t < 420) this.lookAt(us)
    this.lastGroup = { t: now, n }; this.choose(us, add)
  }
  lookAt(us: Unit[]) { if (us.length) this.eye.go(us.reduce((s, u) => s + u.x, 0) / us.length, us.reduce((s, u) => s + u.y, 0) / us.length) }

  // ---------------------------------------------------------------- orders
  order(x: number, y: number, attack: boolean, add: boolean, face?: number) {
    const us = this.sel
    if (!us.length) return
    this.do({ c: 'move', u: ids(us), x: r2(x), y: r2(y), ...(attack ? { a: 1 as const } : {}), ...(add ? { q: 1 as const } : {}), ...(face !== undefined ? { f: r2(face) } : {}) })
    this.ping(x, y, attack ? [0.95, 0.35, 0.22] : [0.45, 0.95, 0.5]); this.sound.play('order', 0.45)
    this.trace(us, x, y, attack)
  }
  private trace(us: Unit[], x: number, y: number, attack: boolean) {
    const o = us.find((u) => u.order.t === 'move' || u.order.t === 'amove') ?? us[0]
    this.path = { pts: [[o.x, o.y], [x, y]], t: 0, attack }; this.waiting = { u: o, x, y, at: performance.now() }
  }
  private waiting: { u: Unit; x: number; y: number; at: number } | null = null
  private tracePath() {
    const w = this.waiting
    if (!w || !this.path) return
    const o = w.u.order, f = 'f' in o ? (o.f as Field | null) : null
    if (performance.now() - w.at > 900) { this.waiting = null; return }
    if (!f?.dist || !('x' in o) || Math.hypot(o.x - w.x, o.y - w.y) > 30) return
    const n = this.world.nav, d = f.dist, pts: [number, number][] = [[w.u.x, w.u.y]], st = [1, n.n, -1, -n.n, n.n + 1, n.n - 1, -n.n - 1, -n.n + 1]
    let c = n.cell(w.u.x, w.u.y)
    for (let i = 0; i < 2600 && d[c] > 0; i++) { let b = d[c], q = -1; for (let r = 0; r < 8; r++) if (n.conn[c] & (1 << r) && d[c + st[r]] < b) { b = d[c + st[r]]; q = c + st[r] } if (q < 0) break; c = q; if (i % 3 === 2) pts.push([n.cx(c), n.cy(c)]) }
    pts.push([w.x, w.y])
    // (rounded a little: each point half way to its neighbours, twice)
    for (let k = 0; k < 2; k++) for (let i = 1; i < pts.length - 1; i++) pts[i] = [(pts[i - 1][0] + pts[i][0] * 2 + pts[i + 1][0]) / 4, (pts[i - 1][1] + pts[i][1] * 2 + pts[i + 1][1]) / 4]
    this.path.pts = pts; this.waiting = null
  }
  ping(x: number, y: number, c: [number, number, number]) { this.pings.push({ x, y, t: 0, c }) }
  stance(s?: Stance) { const all: Stance[] = ['aggressive', 'defensive', 'hold'], us = this.sel.filter((u) => u.kind !== 'builder'); if (!us.length) return; const n = s ?? all[(all.indexOf(us[0].stance) + 1) % 3]; this.do({ c: 'stance', u: ids(us), s: n }); this.sound.play('click', 0.5) }
  // ---------------------------------------------------------------- ships
  sail(x: number, y: number, add: boolean) {
    this.do({ c: 'sail', s: ids(this.ships), x: r2(x), y: r2(y), ...(add ? { q: 1 as const } : {}) })
    this.ping(x, y, [0.55, 0.8, 1]); this.sound.play('order', 0.45)
  }
  unload(s: Ship) { if (!s.landed) { this.try('Land it first'); return } this.mode = this.mode === 'unload' ? null : 'unload' }
  launch(k: ShipKind) { if (this.try(this.world.fleet.canBuy(this.team, k))) { this.do({ c: 'launch', k }); this.sound.play('click', 0.6) } }
  mend(s: Ship) { if (this.try(this.world.fleet.canMend(s))) { this.do({ c: 'mend', s: s.id }); this.sound.play('click', 0.6) } }
  /** K, twice: the chosen are let go for good */
  dismiss() {
    const w = this.world, ships = this.ships, us = this.sel.filter((u) => u.kind !== 'king')
    if (!ships.length && !us.length) return
    if (ships.some((s) => w.fleet.aboard(s).some((u) => u.kind === 'king'))) { this.try('King David is aboard: put him ashore first'); return }
    if (performance.now() > this.sure) {
      this.sure = performance.now() + 4000
      const lost = ships.reduce((n, s) => n + w.fleet.aboard(s).length, 0)
      this.note(ships.length ? (lost ? `Warning: you have troops on ${ships.length === 1 ? 'this boat' : 'these boats'}. They will also be lost (${lost} ${lost === 1 ? 'troop' : 'troops'}). K again: dismiss` : `K again: ${ships.length === 1 ? 'the ship sinks where it lies' : 'the ships sink where they lie'}. No refund`) : `K again: dismiss ${us.length} ${us.length === 1 ? 'troop' : 'troops'}. No refund`, 18, true)
      this.sound.play('click', 0.5); return
    }
    this.sure = 0
    if (ships.length) for (const s of ships) this.do({ c: 'scuttle', s: s.id }); else this.do({ c: 'dismiss', u: ids(us) })
    this.sound.play('click', 0.5)
  }
  stop() { if (this.ships.length) { this.do({ c: 'halt', s: ids(this.ships) }); this.sound.play('click', 0.5); return } if (this.sel.length) this.do({ c: 'stop', u: ids(this.sel) }); this.sound.play('click', 0.5) }
  startPlacing(kind: BuildingKind) { if (this.hero) return; this.mode = null; this.placing = { kind, yaw: this.placing?.yaw ?? 0, x: 0, y: 0, z: 0, why: null, again: false }; this.aim() }
  /** why it cannot be paid for or built, or null */
  private short(gold: number, food: number): string | null { const R = this.realm; return !this.mine.some((u) => u.kind === 'builder') ? 'You need a Builder: train one at the castle' : R.gold < gold ? 'Not enough gold' : R.food < food ? 'Not enough food' : null }
  claim(i: number) {
    const L = BUILDINGS.mine.levels[0]
    if (!this.try(this.world.buildings.some((b) => b.mine === i) ? 'This mine is taken' : this.short(L.gold, L.food))) return
    this.do({ c: 'claim', i, u: ids(this.sel.filter((u) => u.kind === 'builder')) }); this.sound.play('place', 0.7)
  }
  upgrade(b: Building) { if (this.try(this.world.canUpgrade(b))) { this.do({ c: 'upgrade', b: b.id }); this.sound.play('click', 0.6) } }
  train(b: Building, k: UnitKind, n = 1) { for (let i = 0; i < n; i++) if (this.try(this.world.canTrain(b, k))) this.do({ c: 'train', b: b.id, k }); else return; this.sound.play('click', 0.6) }
  untrain(b: Building, i: number) { this.do({ c: 'untrain', b: b.id, i }); this.sound.play('click', 0.5) }
  demolish(b: Building) { if (b.kind !== 'castle' && b.team === this.team) this.do({ c: 'demolish', b: b.id }) }

  /** a right click, or a click in an order mode */
  private act(e: { x: number; y: number }, attack: boolean, add: boolean) {
    const g = this.ground(e.x, e.y)
    const hit = this.under(e.x, e.y)
    if (this.ships.length) {
      const guns = this.ships.filter((s) => s.kind === 'galleon')
      if (hit && hit.team !== this.team) { if (!guns.length) { this.try('Only a Galleon has guns'); return } this.do({ c: 'broadside', s: ids(guns), id: hit.id }); const p = 'level' in hit ? { x: hit.cx, y: hit.cy } : hit; this.ping(p.x, p.y, [1, 0.3, 0.2]); this.sound.play('order', 0.45); return }
      if (g) this.sail(g.x, g.y, add)
      return
    }
    if (hit && 'plan' in hit && this.sel.length) {
      const us = hit.team === this.team ? this.sel : this.sel.filter((u) => !u.r.ranged && !u.r.siege && u.kind !== 'builder' && u.kind !== 'spy')
      if (hit.team === this.team) { if (!hit.landed) { this.try('The ship must be landed first: its gangplank is not out'); return } this.do({ c: 'board', u: ids(us), s: hit.id }) } else {
        // (blades storm her by the gangplank; the rest shoot, and all of them do while she is afloat)
        const rest = hit.landed ? this.sel.filter((u) => !us.includes(u)) : this.sel
        if (hit.landed && us.length) this.do({ c: 'storm', u: ids(us), s: hit.id })
        if (rest.length) this.do({ c: 'attack', u: ids(rest), id: hit.id, ...(add ? { q: 1 as const } : {}) })
      }
      const p = hit.planks[0] ?? hit
      this.ping(p.x, p.y, hit.team === this.team ? [0.55, 0.8, 1] : [1, 0.3, 0.2]); this.sound.play('order', 0.45); this.trace(us.length ? us : this.sel, p.x, p.y, hit.team !== this.team); return
    }
    if (this.sel.length) {
      const builders = this.sel.filter((u) => u.kind === 'builder')
      if (hit && 'level' in hit && hit.team === this.team && builders.length && (!hit.done || hit.hp < this.world.maxHp(hit))) { this.do({ c: 'build', u: ids(builders), id: hit.id, ...(add ? { q: 1 as const } : {}) }); this.ping(hit.cx, hit.cy, [0.95, 0.75, 0.3]); this.sound.play('order', 0.45); return }
      if (hit && hit.team !== this.team) { this.do({ c: 'attack', u: ids(this.sel), id: hit.id, ...(add ? { q: 1 as const } : {}) }); const p = 'level' in hit ? { x: hit.cx, y: hit.cy } : hit; this.ping(p.x, p.y, [1, 0.3, 0.2]); this.sound.play('order', 0.45); this.trace(this.sel, p.x, p.y, true); return }
      const m = this.mineUnder(e.x, e.y)
      if (m >= 0 && builders.length) { this.claim(m); return }
      if (g) this.order(g.x, g.y, attack, add)
    } else if (this.bld && this.bld.team === this.team && BUILDINGS[this.bld.kind].trains && g) { this.do({ c: 'rally', b: this.bld.id, x: r2(g.x), y: r2(g.y) }); this.ping(g.x, g.y, [0.95, 0.8, 0.35]); this.sound.play('order', 0.45) }
  }

  // ---------------------------------------------------------------- what lies under the pointer
  private ndc(x: number, y: number): [number, number] { return [(x / innerWidth) * 2 - 1, 1 - (y / innerHeight) * 2] }
  ground(x: number, y: number) { return this.eye.pick(...this.ndc(x, y)) }
  under(x: number, y: number): Under | null {
    const w = this.world, W = innerWidth, H = innerHeight, cp = this.eye.cam.position
    let best: Unit | null = null, bd = 1e9
    for (const u of w.units) {
      if (u.dead || (u.team !== this.team && !w.sees(this.team, u))) continue
      const p = this.eye.project(u.x, u.y, u.z + (u.r.siege ? 1.2 : 0.9), W, H, this.v)
      if (p.z > 1) continue
      const dist = Math.hypot(u.x - cp.x, u.z - cp.y, -u.y - cp.z)
      const s = (H * (u.r.siege ? 1.9 : 0.95)) / Math.max(0.1, dist), dx = (p.x - x) / Math.max(9, s), dy = (p.y - y) / Math.max(12, s * 1.35), d = dx * dx + dy * dy
      if (d < 1 && d < bd) { bd = d; best = u }
    }
    if (best) return best
    // the walls: a ray through each building's own box
    const [nx, ny] = this.ndc(x, y)
    this._ray.setFromCamera(this._ndc2.set(nx, ny), this.eye.cam)
    const o = this._ray.ray.origin, d = this._ray.ray.direction, box = this._box, hit = this._hit, lray = this._lray
    const g = this.ground(x, y), gd = g ? Math.hypot(g.x - o.x, g.z - o.y, -g.y - o.z) + 1.5 : 1e9
    let found: Building | Ship | null = null, fd = 1e9
    for (const b of w.buildings) {
      if (!b.known[this.team]) continue
      const r = BUILDINGS[b.kind], c = Math.cos(-b.yaw), s = Math.sin(-b.yaw)
      const rx = o.x - b.x, rz = o.z + b.y
      const ox = rx * c + rz * s, oz = -rx * s + rz * c, dx = d.x * c + d.z * s, dz = -d.x * s + d.z * c
      box.min.set(r.w[0], 0, r.d[0]); box.max.set(r.w[1], r.h * 0.92, r.d[1])
      lray.origin.set(ox, o.y - b.z, oz); lray.direction.set(dx, d.y, dz)
      if (lray.intersectBox(box, hit)) { const q = Math.hypot(hit.x - ox, hit.y - (o.y - b.z), hit.z - oz); if (q < fd && q < gd + 14) { fd = q; found = b } }
    }
    for (const s of w.ships) {
      if (s.dead || (s.team !== this.team && !w.spots1(this.team, s.x, s.y))) continue
      const r = s.plan, c = Math.cos(s.yaw), n = Math.sin(s.yaw), rx = o.x - s.x, rz = o.z + s.y
      lray.origin.set(rx * c - rz * n, o.y, rx * n + rz * c); lray.direction.set(d.x * c - d.z * n, d.y, d.x * n + d.z * c)
      // (the hull with its castles; the sails give way to what lies behind them)
      box.min.set(r.sternX, -0.5, -r.hb); box.max.set(r.stemX, r.topZ, r.hb)
      let q = 1e9
      if (lray.intersectBox(box, hit)) q = hit.distanceTo(lray.origin)
      box.min.set(-3.5, r.topZ, -1.2); box.max.set(5, r.mastZ * 0.85, 1.2)
      if (lray.intersectBox(box, hit)) q = Math.min(q, hit.distanceTo(lray.origin))
      if (q < fd && q < gd + 14) { fd = q; found = s }
    }
    return found
  }
  /** a harbour's quay under the pointer */
  portUnder(x: number, y: number): Harbour | null {
    const g = this.ground(x, y)
    return g ? this.world.fleet.harbours.find((h) => Math.hypot(h.x - g.x, h.y - g.y) < 9 && (h.team === this.team || this.world.explored[this.team][this.world.seeCell(h.x, h.y)])) ?? null : null
  }
  mineUnder(x: number, y: number) {
    const g = this.ground(x, y)
    if (!g) return -1
    return this.world.map.meta.mines.findIndex((m, i) => !this.world.buildings.some((b) => b.mine === i) && Math.min(Math.hypot(m.p[0] - g.x, m.p[1] - g.y), Math.hypot(this.world.mineFront(m).x - g.x, this.world.mineFront(m).y - g.y)) < 6)
  }

  // ---------------------------------------------------------------- hands
  listen(cv: HTMLCanvasElement) {
    const on = <K extends keyof WindowEventMap>(t: Window | HTMLElement | Document, k: K | string, f: (e: never) => void, o?: AddEventListenerOptions) => { t.addEventListener(k, f as EventListener, o); this.off.push(() => t.removeEventListener(k, f as EventListener, o)) }
    on(cv, 'contextmenu', (e: MouseEvent) => e.preventDefault())
    on(cv, 'pointerdown', (e: PointerEvent) => {
      if (this.paused) return
      this.mouse = { x: e.clientX, y: e.clientY, in: true }
      if (this.hero) { if (document.pointerLockElement !== cv) void Promise.resolve(cv.requestPointerLock()).catch(() => {}); else if (e.button === 0) this.keys.add('hit'); return }
      cv.setPointerCapture(e.pointerId)
      if (e.button === 1 || (e.button === 2 && e.altKey)) { this.pan = { x: e.clientX, y: e.clientY, turn: e.button === 2 || !e.shiftKey }; e.preventDefault(); return }
      if (e.button === 2) {
        if (this.placing) { this.placing = null; return }
        if (this.mode) { this.mode = null; return }
        const g = this.ground(e.clientX, e.clientY); if (g) this.drag = { x: e.clientX, y: e.clientY, gx: g.x, gy: g.y }
        return
      }
      if (e.button !== 0) return
      if (this.placing) { this.lay(e.shiftKey); return }
      if (this.mode) {
        const g = this.ground(e.clientX, e.clientY)
        if (this.mode === 'unload') { const s = this.ships[0]; if (g && s) { this.do({ c: 'unload', s: s.id, x: r2(g.x), y: r2(g.y) }); this.ping(g.x, g.y, [0.95, 0.8, 0.35]); this.sound.play('order', 0.45) } this.mode = null; return }
        if (g && this.mode === 'patrol' && this.ships.length) { this.do({ c: 'cruise', s: ids(this.ships), x: r2(g.x), y: r2(g.y), ...(e.shiftKey || this.legs++ ? { q: 1 as const } : {}) }); this.ping(g.x, g.y, [0.72, 0.5, 1]); this.sound.play('order', 0.45); return }
        if (g && this.mode === 'patrol') { this.do({ c: 'patrol', u: ids(this.sel), x: r2(g.x), y: r2(g.y) }); this.ping(g.x, g.y, [0.45, 0.7, 1]); this.sound.play('order', 0.45) } else this.act({ x: e.clientX, y: e.clientY }, this.mode === 'attack', e.shiftKey)
        if (!e.shiftKey) this.mode = null
        return
      }
      this.box = { x: e.clientX, y: e.clientY }
    })
    on(window, 'pointermove', (e: PointerEvent) => {
      if (this.hero && document.pointerLockElement === cv && !this.paused) { this.eye.look(e.movementX, e.movementY); return }
      if (this.pan) { const dx = e.clientX - this.pan.x, dy = e.clientY - this.pan.y; if (this.pan.turn) this.eye.turn(-dx * 0.005); else { const k = this.eye.dist / innerHeight; this.eye.pan(-dx * k, dy * k * 1.2) } this.pan.x = e.clientX; this.pan.y = e.clientY }
      this.mouse = { x: e.clientX, y: e.clientY, in: true }
    })
    on(document, 'pointerleave', () => { this.mouse.in = false })
    on(window, 'pointerup', (e: PointerEvent) => {
      if (e.button === 0) this.keys.delete('hit')
      if (e.button === 1 || (this.pan && e.button === 2)) { this.pan = null; return }
      if (e.button === 2 && this.drag) {
        const d = this.drag; this.drag = null
        if (Math.hypot(e.clientX - d.x, e.clientY - d.y) > 26 && this.sel.length) { const g = this.ground(e.clientX, e.clientY); if (g) this.order(d.gx, d.gy, e.ctrlKey, e.shiftKey, Math.atan2(g.y - d.gy, g.x - d.gx)) } else this.act({ x: e.clientX, y: e.clientY }, e.ctrlKey, e.shiftKey)
      }
      if (e.button === 0 && this.box) { const b = this.box; this.box = null; if (Math.hypot(e.clientX - b.x, e.clientY - b.y) > 6) this.boxed(b, { x: e.clientX, y: e.clientY }, e.shiftKey); else this.clicked(e.clientX, e.clientY, e.shiftKey, e.ctrlKey) }
    })
    on(cv, 'wheel', (e: WheelEvent) => {
      e.preventDefault()
      if (this.paused) return
      if (this.hero) {
        // two notches in: his own eyes; two out: behind his shoulder again
        const now = performance.now(), w = this.notch; if (now - w.at > 350 || w.n * e.deltaY < 0) w.n = 0
        w.at = now; w.n += Math.sign(e.deltaY) * Math.min(100, Math.abs(e.deltaY))
        if (Math.abs(w.n) >= 200) { const on = w.n < 0; w.n = 0; if (on !== this.first) this.firstPerson(on, true) }
        return
      }
      const f = Math.exp(Math.sign(e.deltaY) * Math.min(1, Math.abs(e.deltaY) / 100) * 0.16), was = this.ground(e.clientX, e.clientY), d0 = this.eye.dist
      this.eye.zoom(f)
      // (the ground under the pointer stays there as one comes nearer)
      if (f < 1 && was && d0 > Eye.MIN * 1.05) { const t = this.eye.target; this.eye.go(t.x + (was.x - t.x) * (1 - f), t.y + (was.y - t.y) * (1 - f)) }
    }, { passive: false })
    on(window, 'keydown', (e: KeyboardEvent) => this.key(e))
    on(window, 'keyup', (e: KeyboardEvent) => { this.keys.delete(e.code) })
    on(window, 'blur', () => { this.keys.clear(); this.box = this.drag = this.pan = null })
  }
  unlisten() { for (const f of this.off) f(); this.off = []; if (document.pointerLockElement) document.exitPointerLock() }

  private clicked(x: number, y: number, shift: boolean, ctrl: boolean) {
    const h = this.under(x, y), now = performance.now()
    if (h && 'plan' in h) {
      if (h.team !== this.team) { if (!shift) { this.chooseBuilding(null); this.ships = [h] } this.sound.play('click', 0.35); return }
      const twice = this.lastClick.kind === h.kind && now - this.lastClick.t < 380
      this.lastClick = { t: now, kind: h.kind }
      if (twice || ctrl) { const W = innerWidth, H = innerHeight; this.chooseShips([h, ...this.myShips.filter((s) => { if (s.kind !== h.kind || s === h) return false; const p = this.eye.project(s.x, s.y, 2, W, H, this.v); return p.z < 1 && p.x > 0 && p.y > 0 && p.x < W && p.y < H })], shift) }
      else if (shift && this.sel.length) return
      else if (shift && this.ships.includes(h)) this.ships = this.ships.filter((s) => s !== h)
      else this.chooseShips([h], shift)
      this.sound.play('click', 0.35); return
    }
    if (h && 'r' in h) {
      if (h.team !== this.team) return
      if (h.rider) { const s = this.world.ship(h.rider.ship); if (s && s.team === this.team) { this.chooseShips([s], shift); this.sound.play('click', 0.35) } return }
      const twice = this.lastClick.kind === h.kind && now - this.lastClick.t < 380
      this.lastClick = { t: now, kind: h.kind }
      if (twice || ctrl) { const W = innerWidth, H = innerHeight; this.choose(this.mine.filter((u) => { if (u.kind !== h.kind) return false; const p = this.eye.project(u.x, u.y, u.z + 1, W, H, this.v); return p.z < 1 && p.x > 0 && p.y > 0 && p.x < W && p.y < H }), shift) } else if (shift && this.sel.includes(h)) this.sel = this.sel.filter((u) => u !== h)
      else this.choose([h], shift)
      this.sound.play('click', 0.35); return
    }
    if (h && 'level' in h) { this.chooseBuilding(h); this.sound.play('click', 0.35); return }
    const q = this.portUnder(x, y)
    if (q) { this.choosePort(q); this.sound.play('click', 0.35); return }
    const m = this.mineUnder(x, y)
    if (m >= 0 && this.world.explored[this.team][this.world.seeCell(this.world.map.meta.mines[m].p[0], this.world.map.meta.mines[m].p[1])]) { this.chooseBuilding(null); this.mineAt = m; this.sound.play('click', 0.35); return }
    if (!shift) this.chooseBuilding(null)
  }
  private boxed(a: { x: number; y: number }, b: { x: number; y: number }, add: boolean) {
    const x0 = Math.min(a.x, b.x), x1 = Math.max(a.x, b.x), y0 = Math.min(a.y, b.y), y1 = Math.max(a.y, b.y), W = innerWidth, H = innerHeight
    const us = this.mine.filter((u) => { if (u.rider) return false; const p = this.eye.project(u.x, u.y, u.z + 0.9, W, H, this.v); return p.z < 1 && p.x >= x0 && p.x <= x1 && p.y >= y0 && p.y <= y1 })
    // (builders are left at their work when fighters are in the box)
    const f = us.filter((u) => u.kind !== 'builder')
    if (!us.length) { const ss = this.myShips.filter((s) => { const p = this.eye.project(s.x, s.y, 2, W, H, this.v); return p.z < 1 && p.x >= x0 && p.x <= x1 && p.y >= y0 && p.y <= y1 }); if (ss.length) { this.chooseShips(ss, add); return } }
    this.choose(f.length ? f : us, add)
  }
  private lay(again: boolean) {
    const p = this.placing!
    this.aim()
    const L = BUILDINGS[p.kind].levels[0]
    if (!this.try(p.why ?? this.short(L.gold, L.food))) return
    this.do({ c: 'place', k: p.kind, x: p.x, y: p.y, r: p.yaw, u: ids(this.sel.filter((u) => u.kind === 'builder')) }); this.sound.play('place', 0.8)
    if (!again) { if (!this.sel.length) this.wanted = { kind: p.kind, x: p.x, y: p.y }; this.placing = null }
  }
  private aim() {
    const p = this.placing
    if (!p) return
    const g = this.ground(this.mouse.x, this.mouse.y)
    if (!g) { p.why = 'Off the map'; return }
    p.x = Math.round(g.x * 2) / 2; p.y = Math.round(g.y * 2) / 2; p.z = this.world.map.ground(p.x, p.y)
    p.why = this.world.canPlace(p.kind, p.x, p.y, p.yaw, this.team)
  }

  key(e: KeyboardEvent) {
    if (this.paused || (e.target as HTMLElement)?.tagName === 'INPUT') return
    const c = e.code
    if (['Tab', 'Space', 'F1'].includes(c) || (e.ctrlKey && /Digit|KeyA/.test(c))) e.preventDefault()
    if (c === 'Escape') { if (this.placing) this.placing = null; else if (this.mode) this.mode = null; else if (this.buildOpen && !this.hero) this.buildOpen = false; else if (this.sel.length || this.bld || this.mineAt >= 0 || this.ships.length || this.port) this.chooseBuilding(null); else this.onPause(); return }
    if (e.repeat) return
    this.keys.add(c)
    if (c === 'Tab') { this.heroMode(!this.hero); return }
    if (c === 'KeyV') { this.firstPerson(!this.first); return }
    if (this.hero) { if (c === 'Space') { const k = this.lead; if (k?.ctrl) this.do({ c: 'jump', id: k.id }) } if (c === 'Digit1') this.command('follow'); if (c === 'Digit2') this.command('charge'); if (c === 'Digit3') this.command('hold'); return }
    const d = /^Digit([1-6])$/.exec(c)
    if (d) {
      if (this.buildOpen && !e.ctrlKey && !e.shiftKey) { this.onBuildKey(+d[1]); return }
      this.group(+d[1], e.ctrlKey, e.shiftKey); return
    }
    if (e.ctrlKey) { if (c === 'KeyA') this.choose(this.mine.filter((u) => u.kind !== 'builder' && u.kind !== 'spy')); return }
    switch (c) {
      case 'KeyB': this.buildOpen = !this.buildOpen; this.sound.play('click', 0.4); break
      case 'KeyF': if (this.sel.length) this.mode = this.mode === 'attack' ? null : 'attack'; break
      case 'KeyP': this.patrolMode(); break
      case 'KeyL': if (this.ships[0]?.team === this.team) this.unload(this.ships[0]); break
      case 'KeyX': this.stop(); break
      case 'KeyG': this.stance(); break
      case 'KeyT': if (this.placing) { this.placing.yaw += (e.shiftKey ? -1 : 1) * (Math.PI / 4); this.aim() } break
      case 'KeyC': if (this.realm.castle) { this.chooseBuilding(this.realm.castle); this.eye.go(this.realm.castle.cx, this.realm.castle.cy) } break
      case 'KeyH': { const i = this.mine.filter((u) => u.kind === 'builder').sort((a, b) => +(a.order.t !== 'idle') - +(b.order.t !== 'idle'))[0]; if (i) { this.choose([i]); this.lookAt([i]) } break }
      case 'KeyK': if (this.king) { this.choose([this.king]); this.lookAt([this.king]) } break
      case 'KeyN': this.eye.north(); break
      case 'Space': if (this.lastAlert) this.eye.go(this.lastAlert.x, this.lastAlert.y); break
      case 'Delete': if (this.bld) this.demolish(this.bld); break
    }
  }
  patrolMode() { if (!this.sel.length && this.ships[0]?.team !== this.team) return; this.mode = this.mode === 'patrol' ? null : 'patrol'; this.legs = 0 }
  onBuildKey: (n: number) => void = () => {}

  // ---------------------------------------------------------------- the king himself
  /** V: through his eyes and back. From the overview the chosen hero (else the king) is taken in hand first, and V returns there. */
  firstPerson(on: boolean, stay = false) {
    if (on === this.first) return
    if (on) {
      const e = this.eye, back = this.hero ? null : { x: e.target.x, y: e.target.y, dist: e.dist, yaw: e.yaw }
      if (!this.hero) { this.heroMode(true); if (!this.hero) return; e.hyaw = back!.yaw + Math.PI / 2 }
      this.first = true; this.from = back; e.through(true)
    } else if (this.from && !stay) { const b = this.from; this.heroMode(false); this.eye.go(b.x, b.y, true, b.dist); this.eye.face(b.yaw) } else { this.first = false; this.from = null; this.eye.through(false) }
  }
  heroMode(on: boolean) {
    if (on) this.wish = this.sel.find((u) => u.r.hero)?.id ?? 0
    const k = this.lead
    if (on && !k) { this.note(this.king ? 'Another player leads him' : 'King David has fallen: he will rise again', 30, true); return }
    this.hero = on; this.first = false; this.from = null; this.led = on && k ? k.id : 0; this.placing = null; this.mode = null; this.keys.clear(); this.sent = ''
    if (on && k) { this.eye.enter(true, k.yaw); this.steerHero(k); this.lock() } else {
      if (k?.ctrl) this.do({ c: 'free', u: [k.id] })
      this.wish = 0
      this.eye.enter(false); this.eye.go(this.eye.x, this.eye.y, true, 52); if (document.pointerLockElement) document.exitPointerLock()
    }
  }
  lock() { void Promise.resolve(document.querySelector<HTMLCanvasElement>('#view')?.requestPointerLock()).catch(() => {}) }
  command(c: 'follow' | 'charge' | 'hold') {
    const k = this.lead
    if (!k) return
    const us = this.world.around(k.x, k.y, 45, this.team).filter((u) => !u.r.hero && u.kind !== 'builder' && u.kind !== 'spy')
    if (!us.length) { this.note('No troops near enough to hear', 22); return }
    this.sound.play('order', 0.6)
    if (c === 'follow') { this.do({ c: 'follow', id: k.id, u: ids(us) }); this.note(`${us.length} follow ${k.r.name}`, 26) }
    if (c === 'charge') { const a = this.eye.hyaw, g = this.eye.pick(0, 0), d = Math.max(14, g ? Math.min(60, Math.hypot(g.x - k.x, g.y - k.y)) : 40); this.do({ c: 'move', u: ids(us), x: r2(k.x + Math.cos(a) * d), y: r2(k.y + Math.sin(a) * d), a: 1 }); this.note('Charge!', 16) }
    if (c === 'hold') { this.do({ c: 'stop', u: ids(us) }); this.do({ c: 'stance', u: ids(us), s: 'defensive' }); this.note('Hold here', 14) }
  }
  /** metres to the ground under the crosshair, for an arrow at nobody */
  private aimed(k: Unit) { const g = this.eye.pick(0, 0); return g ? Math.round(Math.min(99, Math.hypot(g.x - k.x, g.y - k.y))) : 99 }
  /** what the keys ask of the hero, told only when it changes */
  private steerHero(k: Unit) {
    const q = this.keys, f = +q.has('KeyW') + +q.has('ArrowUp') - +q.has('KeyS') - +q.has('ArrowDown'), r = +q.has('KeyD') + +q.has('ArrowRight') - +q.has('KeyA') - +q.has('ArrowLeft'), a = Math.round(this.eye.hyaw * 50) / 50, c = Math.cos(a), s = Math.sin(a)
    const m: Cmd = { c: 'hero', id: k.id, x: r2(f * c + r * s), y: r2(f * s - r * c), r: q.has('ShiftLeft') || q.has('ShiftRight') ? 1 : 0, h: q.has('hit') ? 1 : 0, a, ...(k.r.ranged && q.has('hit') ? { d: this.aimed(k) } : {}) }, t = JSON.stringify(m)
    if (t !== this.sent) { this.sent = t; this.do(m) }
  }

  // ---------------------------------------------------------------- each frame
  private told = -1
  private step(g: NonNullable<ReturnType<Link['next']>>, heard: boolean) {
    const w = this.w
    for (const { player, cmds } of g) { const p = this.setup.players.find((x) => x.id === player); if (p) for (const c of cmds) this.orders.apply(p.side, player, c) }
    this.orders.step(); w.step(); for (const a of this.ais) a.step(DT)
    if (this.link.online && w.tick % 100 === 0) this.link.check(w.tick, sum(w))
    if (heard) this.hear()
  }
  private get w() { return this.world }
  frame(dt: number) {
    const w = this.world
    if (!this.paused) {
      const link = this.link, late = link.behind, now = performance.now()
      if (this.hero) { const k = this.lead; if (!k || (this.first && k.id !== this.led)) this.heroMode(false); else if (w.tick !== this.told) { this.told = w.tick; this.steerHero(k) } }
      // (a player who fell behind, or came back, runs the missed steps as fast as his machine can)
      if (late > 25) { while (link.behind > 2 && performance.now() - now < 40) this.step(link.next()!, false); w.events.length = 0; this.view.changed(w) }
      this.acc = Math.min(this.acc + dt * this.speed * (late > 2 ? 1 + Math.min(1, (late - 2) * 0.12) : 1), 0.3)
      while (this.acc >= DT) { const g = link.next(); if (!g) { this.acc = DT; this.stalled ||= now; break } this.stalled = 0; this.acc -= DT; this.step(g, true) }
      if (!this.hero) this.steer(dt)
      if (this.placing) this.aim()
    }
    this.sel = this.sel.filter((u) => !u.dead)
    if (this.bld?.dead) this.bld = null
    this.sel = this.sel.filter((u) => !u.rider)
    if (this.ships.length) this.ships = this.ships.filter((s) => !s.dead && (s.team === this.team || (this.ships.length === 1 && w.spots1(this.team, s.x, s.y))))
    if (this.mode === 'unload' && !(this.ships[0]?.landed && w.fleet.aboard(this.ships[0]).length)) this.mode = null
    if (this.mode === 'patrol' && !this.sel.length && !this.ships.length) this.mode = null
    if (this.mineAt >= 0) { const b = w.buildings.find((q) => q.mine === this.mineAt); if (b) { this.mineAt = -1; if (b.team === this.team) this.bld = b } }
    const k = this.acc / DT, king = this.hero ? this.lead : null
    this.eye.lens = this.set.lens === 'medium' ? 56 : 70; this.eye.running = !!king && king.jump <= 0 && Math.hypot(king.vx, king.vy) > (king.r.walk + king.r.run) / 2
    this.eye.blocked = king && !this.first ? this.view.scenery.cameraObstacles(w, king.x, king.y) : undefined
    this.eye.update(dt, innerWidth / innerHeight, king ? { x: king.px + (king.x - king.px) * k, y: king.py + (king.y - king.py) * k, z: king.pz + (king.z - king.pz) * k, jump: king.jump + (king.rider ? this.view.ships.lift(w, king) : 0) } : null)
    this.view.self = king
    this.view.hidden = king && this.eye.close ? king.id : 0
    const e = this.sound.ear; e.x = this.eye.focus.x; e.y = -this.eye.focus.z; e.span = this.eye.span; e.yaw = this.eye.yaw
    if (this.view.frames % 6 === 0 && this.mouse.in && !this.hero && !this.box) { this.hover = this.under(this.mouse.x, this.mouse.y); this.hoverPort = this.hover ? null : this.portUnder(this.mouse.x, this.mouse.y); this.hoverMine = this.hover || this.hoverPort ? -1 : this.mineUnder(this.mouse.x, this.mouse.y) }
    if (this.hero) this.hover = this.hoverPort = null
    this.tracePath()
    this.ground3d(dt)
    this.view.draw(w, this.eye, k, this.paused ? 0 : dt, this.placing ? { b: this.placing, ok: !this.placing.why } : null)
    this.paint(k, dt)
    if (this.view.frames % 20 === 0) this.voices()
  }
  private steer(dt: number) {
    const q = this.keys, m = this.mouse, W = innerWidth, H = innerHeight, v = (this.eye.dist * 0.75 + 10) * dt * (q.has('ShiftLeft') ? 1.8 : 1)
    let x = +q.has('KeyD') + +q.has('ArrowRight') - +q.has('KeyA') - +q.has('ArrowLeft'), y = +q.has('KeyW') + +q.has('ArrowUp') - +q.has('KeyS') - +q.has('ArrowDown')
    if (this.set.edge && m.in && document.hasFocus() && !this.pan && !this.box) { if (m.x < 3) x--; if (m.x > W - 4) x++; if (m.y < 3) y++; if (m.y > H - 4) y-- }
    if (x || y) { const l = Math.hypot(x, y); this.eye.pan((x / l) * v, (y / l) * v) }
    if (q.has('KeyQ')) this.eye.turn(1.7 * dt)
    if (q.has('KeyE')) this.eye.turn(-1.7 * dt)
    if (q.has('Equal') || q.has('NumpadAdd')) this.eye.zoom(1 - dt * 1.4)
    if (q.has('Minus') || q.has('NumpadSubtract')) this.eye.zoom(1 + dt * 1.4)
  }

  /** what happened in the last step: sounds, sparks, news */
  private hear() {
    const w = this.world, fx = this.view.fx, S = this.sound, see = (x: number, y: number) => w.sight[this.team][w.seeCell(x, y)] === 1
    let changed = false
    for (const e of w.events) {
      switch (e.e) {
        case 'swing': if (see(e.x, e.y)) { S.at('swing', e.x, e.y, 0.35); if (this.eye.span < 95) { const u = w.around(e.x, e.y, 0.4)[0]; if (u && u.kind !== 'spearman' && !(this.first && u.id === this.led)) fx.swing(u.x, u.z + u.jump + 1.05, -u.y, u.yaw + Math.PI / 2, u.kind === 'king') } } break
        case 'hit': if (see(e.x, e.y)) { S.at('hit', e.x, e.y, 0.6); fx.chips(e.x, e.z, -e.y, 4, [0.62, 0.5, 0.38], 2.2, 0.07); fx.glow(e.x, e.z, -e.y, 0.7, [1, 0.86, 0.6], 0.09, 0.55); if (this.hero && Math.hypot(e.x - this.eye.x, e.y - this.eye.y) < 3) this.eye.shake = Math.max(this.eye.shake, 0.35) } break
        case 'hitBuilding': if (see(e.x, e.y)) { S.at('hitBuilding', e.x, e.y, 0.5); fx.chips(e.x, e.z, -e.y, 5, [0.55, 0.45, 0.33], 2.4, 0.1); fx.dust(e.x, e.z, -e.y, 1, 0.5) } break
        case 'bow': if (see(e.x, e.y)) S.at('bow', e.x, e.y, 0.4); break
        case 'arrowHit': if (see(e.x, e.y)) { S.at('arrowHit', e.x, e.y, 0.4); fx.chips(e.x, e.z, -e.y, 3, [0.6, 0.5, 0.4], 1.6, 0.06) } break
        case 'arrowWood': if (see(e.x, e.y)) { S.at('arrowWood', e.x, e.y, 0.35); fx.chips(e.x, e.z, -e.y, 2, [0.5, 0.4, 0.3], 1.4, 0.07) } break
        case 'catapult': S.at('catapult', e.x, e.y, 0.75); S.at('arrowFly', e.x, e.y, 0.5); break
        case 'boom': if (see(e.x, e.y)) { S.at('hitBuilding', e.x, e.y, 0.95); S.at('catapult', e.x, e.y, 0.6); fx.boom(e.x, e.z, -e.y); if (Math.hypot(e.x - this.eye.x, e.y - this.eye.y) < this.eye.span * .52) this.eye.shake = Math.max(this.eye.shake, this.hero ? .76 : .3) } break
        case 'death': if (see(e.x, e.y)) { S.at('death', e.x, e.y, 0.55); fx.dust(e.x, e.z + 0.1, -e.y, 3, 0.6) } break
        case 'collapse': if (see(e.x, e.y)) { S.at('collapse', e.x, e.y, 1); fx.collapse(e.x, e.z, -e.y, 7) } break
        case 'hammer': S.at('hammer', e.x, e.y, 0.4); break
        case 'pay': if (e.team === this.team) this.pops.push({ x: e.x, y: e.y, z: e.z, t: 0, text: `+${e.gold || e.food}`, gold: e.gold > 0 }); break
        case 'placed': changed = true; { const q = this.wanted; if (q && e.team === this.team && e.b.kind === q.kind && Math.hypot(e.b.x - q.x, e.b.y - q.y) < 0.6) { this.wanted = null; if (!this.sel.length) this.bld = e.b } } break
        case 'removed': changed = true; if (see(e.b.cx, e.b.cy)) fx.fall(e.b); break
        case 'built': changed = true; if (e.team === this.team) { this.note(`${e.b.name} finished`, 19, false, { x: e.b.cx, y: e.b.cy }); S.play('built', 0.7) } break
        case 'levelled': if (e.team === this.team) { this.note(`${e.b.name} is now level ${e.b.level}`, 29, false, { x: e.b.cx, y: e.b.cy }); S.play('built', 0.7) } break
        case 'lostBuilding': if (e.team === this.team) this.note(`Your ${e.b.name} is lost!`, 18, true, { x: e.b.cx, y: e.b.cy }); else this.note(`Enemy ${e.b.name} destroyed`, 16, false, { x: e.b.cx, y: e.b.cy }); break
        case 'trained': if (e.team === this.team) { S.play('ready', 0.35); if (TROOPS[e.kind].hero || e.kind === 'spy' || e.kind === 'builder' || e.kind === 'catapult') this.note(`${TROOPS[e.kind].name} is ready`, 26, false, { x: e.u.x, y: e.u.y }) } break
        case 'attacked': if (e.team === this.team) { this.note(e.what, 17, true, { x: e.x, y: e.y }); S.play('alert', 0.6); this.ping(e.x, e.y, [1, 0.25, 0.15]) } break
        case 'fallen': if (e.team === this.team) this.note(`${TROOPS[e.kind].name} has fallen! He will rise at the castle in ${RULES.respawn} s`, 18, true); else this.note(`The enemy's ${e.kind === 'king' ? 'king' : 'Jonathan'} has fallen`, 16); break
        case 'risen': if (e.team === this.team) { this.note(`${TROOPS[e.kind].name} has returned to the castle`, 30); S.play('ready', 0.6) } break
        case 'note': if (e.team === this.team) { this.note(e.text, e.bad ? 31 : 26, e.bad); S.play(e.bad ? 'error' : 'click', 0.4) } break
        case 'cannon': S.at('cannon', e.x, e.y, 0.9, 0.95); if (see(e.x, e.y)) fx.cannon(e.x, e.z, -e.y, e.yaw!); if (Math.hypot(e.x - this.eye.x, e.y - this.eye.y) < 22) this.eye.shake = Math.max(this.eye.shake, this.hero ? 0.5 : 0.16); break
        case 'ball': if (see(e.x, e.y)) { if (e.kind === 'water') { fx.splash(e.x, e.z, -e.y); S.at('arrowGround', e.x, e.y, 0.5) } else { S.at('hitBuilding', e.x, e.y, 0.8); fx.chips(e.x, e.z + 0.4, -e.y, e.kind === 'wood' ? 14 : 10, e.kind === 'wood' ? [0.5, 0.36, 0.22] : [0.46, 0.38, 0.27], 4.2, 0.17); fx.dust(e.x, e.z + 0.3, -e.y, 5, 1.2) } } break
        case 'sunk': if (see(e.x, e.y) || e.team === this.team) { S.at('collapse', e.x, e.y, 1, 0.8); fx.collapse(e.x, 1.5, -e.y, 7); for (let i = 0; i < 5; i++) fx.splash(e.x + (Math.random() - 0.5) * 14, 0, -e.y + (Math.random() - 0.5) * 14, 1.5) } if (e.team !== this.team && see(e.x, e.y)) this.note('Enemy ship sunk', 16, false, { x: e.x, y: e.y }); break
        case 'docked': if (e.team === this.team) S.at('place', e.x, e.y, 0.5); break
        case 'launched': if (e.team === this.team) { S.play('built', 0.7); this.lastAlert = { x: e.x, y: e.y } } fx.splash(e.x, 0, -e.y, 1.6); break
        case 'boarded': if (e.team === this.team) { this.note('Enemies are aboard your ship!', 17, true, { x: e.x, y: e.y }); S.play('alert', 0.6) } break
        case 'captured': if (see(e.x, e.y)) S.at('ready', e.x, e.y, 0.8); break
        case 'wave': if (e.team !== this.team && w.time > 20) this.note('An enemy army is on the march', 20, true); break
        case 'over': if (!this.ended) { this.ended = true; const won = e.winner === this.team; if (this.hero) this.heroMode(false); S.play(won ? 'victory' : 'defeat', 0.9); setTimeout(() => this.onOver(won), 2600) } break
      }
    }
    w.events.length = 0
    if (changed) this.view.changed(w)
    // feet
    if (w.tick % 7 === 0 && this.eye.span < 80) { const f = this.eye.focus; let n = 0, m = 0; for (const u of w.around(f.x, -f.z, this.eye.span * 0.7)) { if (Math.hypot(u.vx, u.vy) < 1.5) continue; m++; if (n < 2 && (u.id + w.tick) % 5 === 0) { n++; S.at('step', u.x, u.y, 0.16) } if (u.running && Math.random() < 0.12) this.view.fx.dust(u.x, u.z + 0.05, -u.y, 1, 0.34, [0.6, 0.55, 0.4], 0.2, 0.2) } this.marching = m }
  }
  private voices() {
    const e = this.eye, m = this.world.map, x = e.focus.x, y = -e.focus.z, near = Math.min(1, 70 / e.span)
    let sea = 0, riv = 0
    for (let i = 0; i < 12; i++) { const a = (i / 12) * 6.283, r = i & 1 ? 14 : 38, W = m.water(x + Math.cos(a) * r, y + Math.sin(a) * r); if (W > -50) { if (W < 0.2) sea += 1 / 6; else riv += 1 / 5 } }
    this.sound.level('coast', Math.min(1, sea) * 0.55 * near); this.sound.level('river', Math.min(1, riv) * 0.6 * near)
    this.sound.level('wind', Math.min(0.5, e.span / 500 + Math.max(0, m.stand(x, y) - 30) / 250)); this.sound.level('ambient', 0.45 * Math.min(1, 160 / e.span)); this.sound.level('march', Math.min(0.5, this.marching / 40) * near)
    // a hull's timbers and wash, a catapult's wheels: the loudest near by
    let boat = 0, roll = 0
    const near1 = (x1: number, y1: number, R: number) => Math.max(0, 1 - Math.hypot(x1 - x, y1 - y) / R) * near
    for (const s of this.world.ships) if (!s.dead && (s.team === this.team || this.world.spots1(this.team, s.x, s.y))) boat = Math.max(boat, near1(s.x, s.y, 70) * (0.25 + 0.55 * Math.min(1, Math.abs(s.speed) / s.plan.cruise)))
    for (const u of this.world.units) if (u.r.siege && !u.dead && Math.hypot(u.vx, u.vy) > 0.3) roll = Math.max(roll, near1(u.x, u.y, 45) * 0.6)
    this.sound.level('boat', boat); this.sound.level('roll', roll)
    if (Math.random() < 0.05 && this.world.over < 0) this.sound.play('birds', 0.12, 1, Math.random() * 1.6 - 0.8)
  }

  private ground3d(dt: number) {
    const M = this.marks, w = this.world
    M.clear()
    for (const u of this.sel) M.ring(u.x, u.y, u.z, u.r.r * 1.55, u.platoon ? hex(GROUPS[u.platoon]) : [0.5, 0.95, 0.42])
    if (this.hover && 'r' in this.hover && !this.sel.includes(this.hover) && !this.hover.dead) M.ring(this.hover.x, this.hover.y, this.hover.z, this.hover.r.r * 1.6, this.hover.team !== this.team ? [1, 0.35, 0.25] : [0.95, 0.92, 0.8], 0.6)
    for (const u of this.sel) { const t = u.order.t === 'attack' ? w.unit(u.order.id) : null; if (t && w.sees(this.team, t)) M.ring(t.x, t.y, t.z, t.r.r * 1.7, [1, 0.3, 0.2], 0.8, 1) }
    // where each will stand, while a facing is drawn with the right button
    if (this.drag && this.sel.length && Math.hypot(this.mouse.x - this.drag.x, this.mouse.y - this.drag.y) > 26) { const g = this.ground(this.mouse.x, this.mouse.y); if (g) for (const s of w.spots(this.sel, this.drag.gx, this.drag.gy, Math.atan2(g.y - this.drag.gy, g.x - this.drag.gx))) M.ring(s.x, s.y, w.map.stand(s.x, s.y), s.u.r.r * 1.3, [0.6, 1, 0.6], 0.8, 0, 0.3) } else if (this.path && this.path.t < 1.6) for (const u of this.sel) if (u.order.t === 'move' || u.order.t === 'amove') M.ring(u.order.x, u.order.y, w.map.stand(u.order.x, u.order.y), u.r.r * 1.1, this.path.attack ? [1, 0.42, 0.3] : [0.6, 1, 0.6], 0.7 * (1 - this.path.t / 1.6), 0, 0.25)
    for (let i = this.pings.length - 1; i >= 0; i--) { const p = this.pings[i]; p.t += dt / 0.6; if (p.t >= 1) { this.pings.splice(i, 1); continue } M.ring(p.x, p.y, w.map.stand(p.x, p.y), 0.5 + 1.9 * (1 - (1 - p.t) ** 2), p.c, 1 - p.t, 0, 0.2) }
    w.map.meta.mines.forEach((m, i) => { if (w.buildings.some((b) => b.mine === i)) return; const f = w.mineFront(m); if (w.explored[this.team][w.seeCell(f.x, f.y)] && (this.mineAt === i || this.hoverMine === i || this.sel.some((u) => u.kind === 'builder'))) M.ring(f.x, f.y, w.map.stand(f.x, f.y), 3.4, [1, 0.8, 0.3], this.mineAt === i ? 1 : 0.6, 1, 0.09) })
    // ships: a ring on the water round each chosen hull, the foe's red
    for (const s of w.ships) { if (s.dead) continue; const own = s.team === this.team, on = this.ships.includes(s); if (on || this.hover === s) M.ring(s.x, s.y, 0.15, s.plan.stemX + 1.5, own ? (this.fleets.get(s.id) && on ? hex(GROUPS[this.fleets.get(s.id)!]) : [0.5, 0.95, 0.42]) : [1, 0.35, 0.25], on ? 0.55 : 0.35, 0, 0.018); if (on && s.mark) { const t = w.mark(s.mark); if (t) { const p = 'level' in t ? { x: t.cx, y: t.cy, z: t.z, r: 5 } : 'plan' in t ? { x: t.x, y: t.y, z: 0.15, r: 9 } : { x: t.x, y: t.y, z: t.z, r: 1.2 }; M.ring(p.x, p.y, p.z, p.r, [1, 0.3, 0.2], 0.8, 1, 0.09) } } }
    // the gangplanks' feet, while troops are chosen: that is where they go aboard
    if (this.sel.length) for (const s of w.ships) if (s.landed && (s.team === this.team || this.hover === s)) for (const p of s.planks) M.ring(p.x, p.y, p.z, 1.2, s.team === this.team ? [0.55, 0.8, 1] : [1, 0.35, 0.25], this.hover === s ? 0.95 : 0.45, 1, 0.16)
    for (const h of w.fleet.harbours) if (h === this.port || h === this.hoverPort) M.ring(h.x, h.y, w.map.stand(h.x, h.y), 5.5, h.team === this.team ? [1, 0.8, 0.3] : [1, 0.35, 0.25], h === this.port ? 0.95 : 0.55, 1, 0.07)
    M.done()
  }

  // ---------------------------------------------------------------- drawn over the picture
  private paint(k: number, dt: number) {
    const g = this.over2d, W = innerWidth, H = innerHeight, r = Math.min(2, devicePixelRatio || 1), w = this.world, cv = g.canvas
    if (cv.width !== Math.round(W * r) || cv.height !== Math.round(H * r)) { cv.width = Math.round(W * r); cv.height = Math.round(H * r) }
    g.setTransform(r, 0, 0, r, 0, 0); g.clearRect(0, 0, W, H)
    const P = (x: number, y: number, z: number) => this.eye.project(x, y, z, W, H, this.v)
    // the way an order goes: dots and a head
    if (this.path) {
      this.path.t += dt
      if (this.path.t > 1.8) this.path = null
      else {
        const a = Math.min(1, (1.8 - this.path.t) / 0.6), pts = this.path.pts
        g.strokeStyle = g.fillStyle = this.path.attack ? `rgba(255,118,86,${a})` : `rgba(170,240,150,${a})`; g.lineWidth = 2.5; g.setLineDash([2, 8]); g.lineCap = 'round'; g.lineDashOffset = -this.path.t * 40
        g.beginPath(); let on = false, lx = 0, ly = 0, px = 0, py = 0
        for (const [x, y] of pts) { const p = P(x, y, w.map.stand(x, y) + 0.3); if (p.z > 1) { on = false; continue } if (on) g.lineTo(p.x, p.y); else g.moveTo(p.x, p.y); on = true; if (Math.hypot(p.x - lx, p.y - ly) > 4) { px = lx; py = ly } lx = p.x; ly = p.y }
        g.stroke(); g.setLineDash([]); if (pts.length > 1 && on) { const b = Math.atan2(ly - py, lx - px); g.beginPath(); g.moveTo(lx + Math.cos(b) * 7, ly + Math.sin(b) * 7); g.lineTo(lx + Math.cos(b + 2.5) * 8, ly + Math.sin(b + 2.5) * 8); g.lineTo(lx + Math.cos(b - 2.5) * 8, ly + Math.sin(b - 2.5) * 8); g.fill() }
      }
    }
    const loop = (cx: number, cy: number, R: number, c: string) => { g.strokeStyle = c; g.lineWidth = 1.6; g.setLineDash([9, 7]); g.beginPath(); let on = false; for (let i = 0; i <= 72; i++) { const a = (i / 72) * 6.2832, x = cx + Math.cos(a) * R, y = cy + Math.sin(a) * R, p = P(x, y, Math.max(0, w.map.stand(x, y)) + 0.3); if (p.z > 1) { on = false; continue } if (on) g.lineTo(p.x, p.y); else g.moveTo(p.x, p.y); on = true } g.stroke(); g.setLineDash([]) }
    if (this.placing) { const L = BUILDINGS[this.placing.kind].levels[0]; if (L.range) loop(this.placing.x, this.placing.y, L.range, 'rgba(240,190,90,.8)') }
    const b0 = this.bld
    if (b0 && b0.team === this.team) {
      const L = w.level(b0); if (L.range && b0.done) loop(b0.cx, b0.cy, L.range, 'rgba(240,190,90,.55)')
      if (b0.rally) { const a = P(b0.hx, b0.hy, w.map.stand(b0.hx, b0.hy) + 0.3), ax = a.x, ay = a.y, az = a.z, q = P(b0.rally.x, b0.rally.y, w.map.stand(b0.rally.x, b0.rally.y) + 0.3); if (az < 1 && q.z < 1) { g.strokeStyle = 'rgba(245,200,100,.85)'; g.lineWidth = 2; g.setLineDash([2, 7]); g.beginPath(); g.moveTo(ax, ay); g.lineTo(q.x, q.y); g.stroke(); g.setLineDash([]); g.fillStyle = '#f0b440'; g.fillRect(q.x - 1, q.y - 22, 2, 22); g.beginPath(); g.moveTo(q.x + 1, q.y - 22); g.lineTo(q.x + 14, q.y - 17); g.lineTo(q.x + 1, q.y - 12); g.fill() } }
    }
    if (b0) { const R = BUILDINGS[b0.kind], c = Math.cos(b0.yaw), s = Math.sin(b0.yaw); if (b0.kind !== 'mine') { g.strokeStyle = b0.team !== this.team ? 'rgba(255,110,80,.9)' : 'rgba(140,235,120,.9)'; g.lineWidth = 2; g.beginPath(); let ok = true; for (const [lx, lz] of [[R.w[0], R.d[0]], [R.w[1], R.d[0]], [R.w[1], R.d[1]], [R.w[0], R.d[1]]]) { const p = P(b0.x + lx * c + lz * s, b0.y + lx * s - lz * c, b0.z + 0.15); if (p.z > 1) ok = false; g.lineTo(p.x, p.y) } g.closePath(); if (ok) g.stroke() } }
    // health
    const bar = (x: number, y: number, wd: number, f: number, c: string, hh = 4) => { g.fillStyle = 'rgba(10,11,8,.78)'; g.fillRect(x - wd / 2 - 1, y - 1, wd + 2, hh + 2); g.fillStyle = c; g.fillRect(x - wd / 2, y, Math.max(0, wd * f), hh) }
    const chosen = this._selSet; chosen.clear(); for (let i = 0; i < this.sel.length; i++) chosen.add(this.sel[i])
    const all = this.set.bars, big = this.eye.span
    if (big < 210) for (const u of w.units) {
      if (u.dead || (u.team !== this.team && !w.sees(this.team, u)) || (this.hero && u.ctrl)) continue
      const hurt = w.time - u.hurtAt < 5
      if (!chosen.has(u) && !hurt && u !== this.hover && !(all && u.hp < u.r.hp)) continue
      const p = P(u.px + (u.x - u.px) * k, u.py + (u.y - u.py) * k, u.pz + (u.z - u.pz) * k + (u.r.siege ? 3.4 : 2.2)); if (p.z > 1 || p.x < -20 || p.x > W + 20 || p.y < -20 || p.y > H + 20) continue
      const s = Math.min(1, 75 / Math.max(30, big)) * (u.r.hero ? 1.35 : 1), f = u.hp / u.r.hp
      bar(p.x, p.y, 28 * s, f, u.team !== this.team ? '#e4553c' : f > 0.55 ? '#7fd04e' : f > 0.28 ? '#e9bb3d' : '#e77a35', Math.max(2, 4 * s))
    }
    for (const u of w.units) if (u.kind === 'king' && !u.dead && big > 70 && (u.team === this.team || w.sees(this.team, u))) { const p = P(u.x, u.y, u.z + 3); if (p.z < 1) { g.fillStyle = u.team !== this.team ? '#e4553c' : '#f0b440'; g.beginPath(); g.moveTo(p.x - 8, p.y - 4); g.lineTo(p.x - 8, p.y - 12); g.lineTo(p.x - 4, p.y - 8); g.lineTo(p.x, p.y - 14); g.lineTo(p.x + 4, p.y - 8); g.lineTo(p.x + 8, p.y - 12); g.lineTo(p.x + 8, p.y - 4); g.fill(); g.strokeStyle = 'rgba(0,0,0,.7)'; g.lineWidth = 1; g.stroke() } }
    g.textAlign = 'center'; g.font = '700 12px Roboto'
    for (const b of w.buildings) {
      if (!b.known[this.team]) continue
      const f = b.hp / w.maxHp(b), show = b === b0 || b === this.hover || w.time - b.hurtAt < 6 || !b.done || (b.team === this.team && (b.up > 0 || b.queue.length > 0))
      if (!show || (b.team !== this.team && !w.sight[this.team][w.seeCell(b.cx, b.cy)] && b !== b0)) continue
      const p = P(b.cx, b.cy, b.z + BUILDINGS[b.kind].h + (b.done ? 1.2 : -BUILDINGS[b.kind].h * (1 - b.built) * 0.7 + 2)); if (p.z > 1) continue
      let y = p.y
      if (b.done || w.time - b.hurtAt < 6) { bar(p.x, y, 66, f, b.team !== this.team ? '#e4553c' : f > 0.5 ? '#7fd04e' : '#e9bb3d', 5); y -= 10 }
      if (!b.done) { bar(p.x, y, 66, b.built, '#f0b440', 5); g.fillStyle = '#f5e2b4'; shade(g, `${Math.floor(b.built * 100)}%`, p.x, y - 5) } else if (b.team === this.team && b.up > 0) { bar(p.x, y, 66, b.up, '#6fb2ea', 5); shade(g, `Level ${b.level + 1}`, p.x, y - 5, '#cfe6fb') } else if (b.team === this.team && b.queue.length) bar(p.x, y, 50, b.train, '#f0b440', 4)
    }
    // ships: the hull, who is aboard, the course
    for (const s of w.ships) {
      const own = s.team === this.team, on = this.ships.includes(s)
      if (s.dead || (!own && !w.spots1(this.team, s.x, s.y))) continue
      const p = P(s.px + (s.x - s.px) * k, s.py + (s.y - s.py) * k, s.plan.railZ + 4.2), px = p.x, py = p.y, f = s.hp / s.plan.hp
      if (p.z < 1 && px > -80 && px < W + 80) {
        if (f < 1 || on || w.time - s.hurtAt < 6) bar(px, py - 24, 88, f, !own ? '#e4553c' : f > 0.55 ? '#7fd04e' : f > 0.28 ? '#e9bb3d' : '#e77a35', 6)
        if (own && big < 330) { const men = w.fleet.aboard(s).filter((u) => u.team === s.team), h = s.kind === 'scout' ? 0 : men.filter((u) => u.r.hero).length; if (men.length || on) { g.font = '700 14px Roboto'; shade(g, `${men.length - h} / ${s.plan.cap}${h ? `  +  ${h}` : ''}`, px, py, '#ffd97c') } }
        if (own && s.mend > 0) { g.font = '700 12px Roboto'; shade(g, w.time - s.hurtAt < 6 ? 'Under fire: waits' : 'Repairing...', px, py - 30, '#f0c060') }
      }
      if (!on || !own) continue
      const pts: { x: number; y: number }[] = s.patrol ? [...s.patrol, ...(s.patrol.length > 2 ? [s.patrol[0]] : [])] : s.sailing || s.dock ? [s, ...s.path, ...s.queue] : []
      if (pts.length < 2) continue
      g.strokeStyle = g.fillStyle = s.patrol ? 'rgba(184,140,255,.85)' : 'rgba(140,204,255,.85)'; g.lineWidth = 2; g.setLineDash([7, 7]); g.beginPath(); let on1 = false
      const ends: [number, number][] = []
      for (const q of pts) { const a = P(q.x, q.y, 0.25); if (a.z > 1) { on1 = false; continue } if (on1) g.lineTo(a.x, a.y); else g.moveTo(a.x, a.y); on1 = true; ends.push([a.x, a.y]) }
      g.stroke(); g.setLineDash([]); for (const [x, y] of ends.slice(s.patrol ? 0 : 1)) g.fillRect(x - 3, y - 3, 6, 6)
    }
    for (const h of w.fleet.harbours) {
      if (h.team !== this.team || !(h.queue.length || h === this.port || h === this.hoverPort)) continue
      const p = P(h.x, h.y, w.map.stand(h.x, h.y) + 7); if (p.z > 1) continue
      g.font = '700 13px Roboto'
      if (!h.queue.length) { shade(g, 'Harbour', p.x, p.y, '#ffd97c'); continue }
      bar(p.x, p.y, 88, h.built, '#f0b440', 6); shade(g, h.built >= 1 ? `${SHIPS[h.queue[0]].name}: waits for a berth` : `${SHIPS[h.queue[0]].name} ${Math.floor(h.built * 100)}%${h.queue.length > 1 ? `  +${h.queue.length - 1} queued` : ''}`, p.x, p.y - 6)
    }
    // what the harvest brought
    for (let i = this.pops.length - 1; i >= 0; i--) { const q = this.pops[i]; q.t += dt / 1.5; if (q.t >= 1) { this.pops.splice(i, 1); continue } if (big > 170) continue; const p = P(q.x, q.y, q.z + q.t * 3); if (p.z < 1) { g.globalAlpha = 1 - q.t * q.t; g.font = '700 15px Roboto'; shade(g, q.text, p.x, p.y, q.gold ? '#ffd15c' : '#f3e39a'); g.globalAlpha = 1 } }
    if (this.box && Math.hypot(this.mouse.x - this.box.x, this.mouse.y - this.box.y) > 6) { const x = Math.min(this.box.x, this.mouse.x), y = Math.min(this.box.y, this.mouse.y), a = Math.abs(this.box.x - this.mouse.x), b = Math.abs(this.box.y - this.mouse.y); g.fillStyle = 'rgba(140,235,120,.1)'; g.fillRect(x, y, a, b); g.strokeStyle = 'rgba(160,240,140,.9)'; g.lineWidth = 1.5; g.strokeRect(x + 0.5, y + 0.5, a, b) }
    if (this.drag && this.sel.length && Math.hypot(this.mouse.x - this.drag.x, this.mouse.y - this.drag.y) > 26) { const p = P(this.drag.gx, this.drag.gy, w.map.stand(this.drag.gx, this.drag.gy)); g.strokeStyle = 'rgba(170,240,150,.9)'; g.lineWidth = 2; g.beginPath(); g.moveTo(p.x, p.y); g.lineTo(this.mouse.x, this.mouse.y); g.stroke() }
  }
}
const hex = (c: string): [number, number, number] => [parseInt(c.slice(1, 3), 16) / 255, parseInt(c.slice(3, 5), 16) / 255, parseInt(c.slice(5, 7), 16) / 255]
function shade(g: CanvasRenderingContext2D, t: string, x: number, y: number, c = '#f5e2b4') { g.lineWidth = 3; g.strokeStyle = 'rgba(0,0,0,.75)'; g.lineJoin = 'round'; g.strokeText(t, x, y); g.fillStyle = c; g.fillText(t, x, y) }
const ids = (us: { id: number }[]) => us.map((u) => u.id)
const r2 = (x: number) => Math.round(x * 100) / 100
