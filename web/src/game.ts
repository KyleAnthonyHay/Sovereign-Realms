// One battle as the player has it: what is chosen, what the mouse and keys mean, what is drawn over the field.
import * as THREE from 'three'
import type { Assets } from './core/assets.ts'
import type { Sound } from './core/audio.ts'
import { ME } from './core/me.ts'
import { BUILDINGS, RULES, TROOPS, type BuildingKind, type Stance, type UnitKind } from './core/rules.ts'
import { SHIPS, type ShipKind } from './core/ships.ts'
import { Eye, type Who } from './input/camera.ts'
import { HIP } from './render/troops.ts'
import { Marks } from './render/marks.ts'
import { RULES_AGE, type Kept } from './core/saves.ts'
import { Solo, type Link, type Setup } from './net/link.ts'
import { Orders, sum, type Cmd } from './net/orders.ts'
import type { View } from './render/view.ts'
import { Commander } from './sim/ai.ts'
import type { Harbour, Ship } from './sim/fleet.ts'
import { SHAPES, type Shape } from './sim/command.ts'
import { MOUNT } from './sim/mounts.ts'
import { house, houses } from './render/seen.ts'
import { Plans } from './ui/plans.ts'
import { clock } from './ui/dom.ts'
import { Sides } from './sides.ts'
import { Signs, type Brush } from './signs.ts'
import { towerSight } from './ui/towersight.ts'
import { TempleHand } from './templehand.ts'
import { Sites, type Placing } from './sites.ts'
import { DT, World, type Event, type Building, type Unit } from './sim/world.ts'

export const GROUPS = ['', '#f0b440', '#4fd3e6', '#e268d8', '#ef7a3a', '#e9e6dc', '#9d86f2']
export interface Settings { quality: 'low' | 'medium' | 'high'; master: number; sfx: number; ambience: number; edge: boolean; scale: number; bars: boolean; night: boolean; lens: 'wide' | 'medium' }
type Mode = 'attack' | 'patrol' | 'guard' | 'unload' | 'retreat' | 'ground' | null
/** how an order is given: after the last one, at the ground itself, at a walk */
interface How { add?: boolean; spot?: boolean; walk?: boolean }
type Under = Unit | Building | Ship
export interface Note { text: string; bad: boolean; at: number; x?: number; y?: number; icon: number }

export class Game {
  readonly world: World
  readonly ais: Commander[]
  readonly orders: Orders
  readonly link: Link
  readonly setup: Setup
  /** the realm this player belongs to (with the DEV tools, the one he acts for: src/sides.ts) */
  team: number
  readonly sites: Sites; readonly sides: Sides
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
  /** a foe looked at: his card, no more */
  foe: Unit | null = null
  /** who was chosen before one kind of them was picked out */
  picked: Unit[] = []
  /** the formation of those in no platoon; in step, or each at his own speed */
  form: Shape = 0; together = true
  readonly plans: Plans
  /** an armed order lapses by itself: which it is, and since when */
  private armed: { mode: Mode; at: number; n: number } = { mode: null, at: 0, n: 0 }
  /** command mode: whom the last order went to and when; a chain of orders is being given with Shift */
  private last: { us: Unit[]; at: number } = { us: [], at: 0 }; private chain = false
  /** the hero whom the player had in hand last: his followers are let go when another is taken */
  private had = 0
  /** a list over a panel is open: puts it away and says so */
  closeList: () => boolean = () => false
  /** the points of a patrol being laid */
  draft: [number, number][] = []
  /** in the hero's view: the crosshair chooses and orders instead of striking (R); his blade is in its sheath (F) */
  cmd = false; sheathed = true; private struckAt = 0
  private downAt = new Map<string, number>()
  placing: Placing | null = null
  private seen: { key: string; at: Float32Array } = { key: '', at: new Float32Array(0) }
  /** the dashed line of how far a tower to be would see over the ground */
  private towerEye(g: CanvasRenderingContext2D, P: (x: number, y: number, z: number) => { x: number; y: number; z: number }, pl: Placing, range: number) {
    const B = BUILDINGS[pl.kind], key = `${pl.kind}|${pl.x}|${pl.y}|${pl.yaw}`, m = this.world.map
    if (this.seen.key !== key) {
      const c = Math.cos(pl.yaw), s = Math.sin(pl.yaw), lx = (B.w[0] + B.w[1]) / 2, lz = (B.d[0] + B.d[1]) / 2, x = pl.x + lx * c + lz * s, y = pl.y + lx * s - lz * c
      this.seen = { key, at: towerSight(m, x, y, m.stand(x, y), pl.yaw, (B.w[1] - B.w[0]) / 2, (B.d[1] - B.d[0]) / 2, range) }
    }
    const q = this.seen.at; let on = false; g.strokeStyle = 'rgba(140,217,255,.55)'; g.lineWidth = 1.6; g.setLineDash([7, 6]); g.beginPath()
    for (let i = 0; i + 3 < q.length; i += 2) for (let j = i ? 1 : 0; j <= 4; j++) { const x = q[i] + (q[i + 2] - q[i]) * j / 4, y = q[i + 1] + (q[i + 3] - q[i + 1]) * j / 4, p = P(x, y, Math.max(0, m.stand(x, y)) + 0.15); if (p.z > 1) { on = false; continue } if (on) g.lineTo(p.x, p.y); else g.moveTo(p.x, p.y); on = true }
    g.stroke(); g.setLineDash([])
  }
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
  private ended = false
  private lastAlert: { x: number; y: number } | null = null
  private marching = 0
  private legs = 0                          // points laid of the patrol under way

  /** a kept battle that is being run again: what to put back when it is there, and how far it is */
  back: Kept | null = null
  get backAt() { const l = this.link; return this.back ? 1 - l.behind / Math.max(1, this.back.steps) : 1 }
  onBack: (same: boolean) => void = () => {}

  constructor(a: Assets, view: View, sound: Sound, set: Settings, over: HTMLCanvasElement, link: Link, setup: Setup, back: Kept | null = null) {
    this.back = back
    this.view = view; this.sound = sound; this.set = set
    this.link = link; this.setup = setup; this.team = ME.team = setup.players.find((p) => p.id === setup.you)?.side ?? 0
    this.world = new World(a.map, { difficulty: setup.difficulty, seed: setup.seed, trees: view.scenery.trees, crowns: view.scenery.crowns, fells: view.scenery.fells, mode: setup.mode, fog: setup.fog, heroes: setup.heroes ?? [setup.players.some((p) => p.side === 0), setup.players.some((p) => p.side === 1)] }); this.orders = new Orders(this.world)
    this.orders.dev = !link.online || (!!setup.mode && setup.mode !== 'normal'); if (link.online) this.orders.host = setup.players.find((p) => p.host)?.id ?? -2
    // (a side with no players is led by the commander)
    this.ais = [0, 1].filter((t) => !setup.players.some((p) => p.side === t)).map((t) => new Commander(this.world, t))
    this.eye = new Eye(a.map); this.marks = (view.marks ??= new Marks(view.scene, a.map))
    this.over2d = over.getContext('2d')!; this.plans = new Plans(this); this.sites = new Sites(this); this.sides = new Sides(this)
    view.fresh(this.world)
    const k = this.king
    if (k) this.eye.go(k.x, k.y, true, 58)
  }
  get king() { return this.world.units.find((u) => u.team === this.team && u.kind === 'king' && !u.dead) ?? null }
  /** the hero this player leads or could lead: the king, or Jonathan when an ally has the king */
  get lead(): Unit | null { const hs = this.mine.filter((u) => u.r.hero), by = this.orders.hands, w = this.world.unit(this.wish); if (w && w.team === this.team && (!w.r.mount || w.kind === 'lion') && (by.get(w.id) ?? this.link.me) === this.link.me) return w; return hs.find((u) => by.get(u.id) === this.link.me) ?? hs.find((u) => !by.has(u.id)) ?? null }
  get mine() { return this.world.units.filter((u) => u.team === this.team && !u.dead) }
  get myShips() { return this.world.ships.filter((s) => s.team === this.team && !s.dead) }
  get realm() { return this.world.realms[this.team] }
  do(c: Cmd) { this.link.send(this.team === this.sides.home ? c : { ...c, t: this.team as 0 | 1 }) }
  send1(c: Cmd) { this.link.send(c) }
  /** Builders among the chosen */
  get crew() { let n = 0; for (const u of this.sel) if (u.kind === 'builder' && !u.dead) n++; return n }

  note(text: string, icon: number, bad = false, at?: { x: number; y: number }) {
    const t = performance.now()
    if (this.notes.some((n) => n.text === text && t - n.at < 4000)) return
    this.notes.push({ text, bad, at: t, icon, ...at }); if (this.notes.length > 4) this.notes.shift()
    if (at) this.lastAlert = at
  }
  /** says why something cannot be done; true if it could */
  try(r: unknown): boolean { if (typeof r === 'string') { this.note(r, 31, true); this.sound.play('error', 0.5); return false } return true }

  // ---------------------------------------------------------------- choosing
  choose(us: Unit[], add = false) { us = us.filter((u) => !u.rider); this.sel = add ? [...new Set([...this.sel, ...us])] : us; if (us.length || !add) { this.bld = null; this.mineAt = -1; this.ships = []; this.port = null } this.mode = null; this.draft = []; this.sure = 0; this.foe = null; this.picked = [] }
  /** only this kind of the chosen (mounted apart); `off`: all but them. The first choice is kept to go back to */
  only(k: UnitKind, on: boolean, off = false) { const was = this.picked.length ? this.picked : this.sel, is = (u: Unit) => u.kind === k && !!u.on === on; this.choose(off ? (this.sel.some(is) ? this.sel.filter((u) => !is(u)) : [...this.sel, ...was.filter(is)]) : was.filter(is)); this.picked = was }
  everyone() { this.choose(this.picked.filter((u) => !u.dead)) }
  chooseBuilding(b: Building | null) { this.sel = []; this.ships = []; this.port = null; this.bld = b; this.mineAt = -1; this.mode = null; this.draft = []; this.sure = 0; this.foe = null; this.picked = [] }
  chooseShips(ss: Ship[], add = false) { const was = this.ships; this.chooseBuilding(null); this.ships = add ? [...new Set([...was, ...ss])] : ss }
  choosePort(h: Harbour) { this.chooseBuilding(null); this.port = h }
  group(n: number, make: boolean, add: boolean) {
    const now = performance.now()
    const fleet = this.myShips.filter((s) => this.fleets.get(s.id) === n)
    if (make && this.ships.length) {
      if (this.ships.every((s) => this.fleets.get(s.id) === n)) { for (const s of this.ships) this.fleets.delete(s.id); this.note(`They leave ships ${n}`, 26); return }
      if (this.mine.some((u) => u.platoon === n)) { this.try(`${n} is a platoon of troops: give the ships a free number`); return }
      for (const s of this.ships) this.fleets.set(s.id, n)
      const k = this.myShips.filter((s) => this.fleets.get(s.id) === n).length
      this.note(`Ships ${n}: ${k} ${k === 1 ? 'ship' : 'ships'} (press ${n} to select)`, 26); this.sound.play('click', 0.5); return
    }
    if (!make && fleet.length) { if (this.lastGroup.n === n && now - this.lastGroup.t < 420) this.eye.go(fleet.reduce((a, s) => a + s.x, 0) / fleet.length, fleet.reduce((a, s) => a + s.y, 0) / fleet.length); this.lastGroup = { t: now, n }; this.chooseShips(fleet, add); return }
    if (make && fleet.length) { this.try(`${n} is a group of ships: give the troops a free number`); return }
    // a yard's number: its recruits go to that platoon (again: to none)
    if (make && this.bld && this.bld.team === this.team && BUILDINGS[this.bld.kind].trains) { const b = this.bld, v = b.feed === n ? 0 : n; this.do({ c: 'feed', b: b.id, n: v }); this.note(v ? `Its recruits join platoon ${n}` : 'Its recruits join no platoon', 26); this.sound.play('click', 0.5); return }
    if (make) { const us = this.sel.filter((u) => !u.r.mount); if (us.length) { this.do({ c: 'platoon', u: ids(us), n }); const k = us.length + this.mine.filter((u) => u.platoon === n && !us.includes(u)).length; this.note(`Platoon ${n}: ${k} ${k === 1 ? 'troop' : 'troops'}`, 26); this.sound.play('click', 0.5) } return }
    const us = this.mine.filter((u) => u.platoon === n)
    if (!us.length) return
    this.choose(us, add); if (!this.hero) this.lookAt(us); this.sound.play('click', 0.35)
  }
  leave(n: number) { const us = this.sel.filter((u) => u.platoon === n); if (!us.length) return; this.do({ c: 'platoon', u: ids(us), n: 0 }); this.note(`${us.length} leave platoon ${n}`, 26); this.sound.play('click', 0.5) }
  /** the platoon these all belong to, or 0 */
  platoonOf(us: Unit[]) { return this.world.platoons.common(us) }
  shape(us = this.sel): Shape { const p = this.platoonOf(us); return p ? this.world.platoons.of[this.team][p].shape : this.form }
  inStep(us = this.sel) { const p = this.platoonOf(us); return p ? this.world.platoons.of[this.team][p].together : this.together }
  /** a formation, else the next: they take it where they stand, and march in it from now on */
  formation(to?: Shape, n = 0) {
    const us = n ? this.world.platoons.members(this.team, n) : this.sel.filter((u) => !u.r.mount), p = n || this.platoonOf(us), s = to ?? (((this.shape(us) + 1) % SHAPES.length) as Shape)
    if (!us.length) return
    if (p) this.do({ c: 'pform', n: p, s }); else { this.form = s; this.do({ c: 'form', u: ids(us), s }) }
    this.sound.play('click', 0.5)
  }
  pace() {
    const us = this.sel.filter((u) => !u.r.mount), p = this.platoonOf(us), on = !this.inStep(us)
    if (us.length < 2) return
    if (!p) this.together = on
    this.do({ c: 'pace', u: ids(us), n: p, on: on ? 1 : 0 })
    this.note(on ? 'March together: the slowest sets the pace' : this.shape(us) !== 5 ? 'In formation they always keep the slowest one\'s pace (march freely: Loose, F)' : 'March freely: each at its own speed', 26); this.sound.play('click', 0.5)
  }
  /** lets a platoon go its ways */
  disband(n: number) { this.do({ c: 'disband', n }); this.note(`Platoon ${n} disbanded`, 40); this.sound.play('click', 0.5) }
  /** the recruits of every yard go to this platoon (again: to none) */
  recruitsTo(n: number) { this.do({ c: 'flag', n: this.world.platoons.flag[this.team] === n ? 0 : n }); this.sound.play('click', 0.5) }
  /** he leads his platoon from now on */
  makeLeader(u: Unit) { this.do({ c: 'lead', id: u.id }); this.note(`${u.r.hero ? u.r.name : `${/^[AEIOU]/.test(u.r.name) ? 'An' : 'A'} ${u.r.name}`} leads platoon ${u.platoon}`, 30); this.sound.play('click', 0.5) }
  /** the chosen keep by a platoon and fight what comes at it */
  guardPlatoon(n: number) { const us = this.sel.filter((u) => u.kind !== 'builder' && !u.r.mount && u.platoon !== n && u !== this.lead); if (!us.length || !this.world.platoons.members(this.team, n).length) { this.try('Nobody of the selection can guard that platoon'); return } this.do({ c: 'guard', u: ids(us), id: 0, n }); this.note(`${us.length} guard platoon ${n}`, 3); this.sound.play('order', 0.45) }
  /** run to the castle's door, obeyed and in formation; for a while a click on the ground sends them there instead */
  retreat(n = 0) {
    if (n) this.choose(this.world.platoons.members(this.team, n))
    if (!this.sel.length) return
    const c = this.realm.castle
    if (c) this.order(c.hx + Math.sin(c.yaw) * 3.4, c.hy - Math.cos(c.yaw) * 3.4, false, false); else this.note('No Temple. Click the ground to choose a retreat point.', 31, true)
    this.draft = []; this.mode = 'retreat'
  }
  private how(us: Unit[], add?: boolean) { const s = this.shape(us); return { ...(s ? { s } : {}), ...(this.inStep(us) || s !== 5 ? {} : { l: 1 as const }), ...(add ? { q: 1 as const } : {}) } }
  roam() { const s = this.sel.filter((u) => u.kind === 'spy'); if (!s.length) { if (this.sel.length) this.try('Only the Spy roams'); return } this.do({ c: 'roam', u: ids(s) }); this.note('The Spy roams by himself', 26); this.sound.play('order', 0.45) }
  guardMode() { const us = this.sel.filter((u) => u.kind !== 'builder' && !u.r.mount); if (!us.length) return; this.mode = this.mode === 'guard' ? null : 'guard'; if (this.mode) this.note('Guard: click one of your buildings or units', 26) }
  guard(us: Unit[], id: number, x: number, y: number) { this.do({ c: 'guard', u: ids(us), id }); this.ping(x, y, [0.45, 0.7, 1]); this.sound.play('order', 0.45) }
  /** whom a patrol being laid is for: in the hero's view his platoon, when nobody is chosen */
  patrollers(): Unit[] { return this.hero ? this.men() : this.sel }
  /** a patrol is laid point by point and starts with Enter */
  startPatrol() { const us = this.patrollers(), p = this.draft; this.draft = []; this.mode = null; if (!us.length || !p.length) return; this.do({ c: 'patrol', u: ids(us), p, ...(this.shape(us) ? { s: this.shape(us) } : {}) }); this.sound.play('order', 0.5); if (this.hero) { for (const u of us) this.plans.planned.add(u.id); this.choose([]) } }
  /** troops of his own that may be ridden or that ride */
  riders() { return this.sel.filter((u) => u.on) }
  dismount(us = this.riders()) { if (us.length) { this.do({ c: 'dismount', u: ids(us) }); this.sound.play('click', 0.4) } }
  get lion() { return this.mine.find((u) => u.kind === 'lion') ?? null }
  pray() { const w = this.world, u = (this.hero && this.lead?.r.hero ? this.lead : null) ?? this.sel.find((q) => q.r.hero) ?? this.mine.filter((q) => q.r.hero && !q.rider && !q.praying).sort((p, q) => +(q.kind === 'king') - +(p.kind === 'king'))[0]; if (!u) { this.try('No hero to pray'); return } if (!this.try(w.mounts.whyNot(this.team))) return; const at = w.temples.byAltar(u); this.do({ c: 'pray', id: u.id, ...(at ? { at: 1 as const } : {}) }); if (!at) this.note(`${u.r.name} goes to the altar in the Temple`, 30); this.sound.play('order', 0.5) }
  lookAt(us: Unit[]) { if (us.length) this.eye.go(us.reduce((s, u) => s + u.x, 0) / us.length, us.reduce((s, u) => s + u.y, 0) / us.length) }

  // ---------------------------------------------------------------- orders
  order(x: number, y: number, attack: boolean, add: boolean, face?: number, walk = false, us = this.sel) {
    if (!us.length) return
    this.do({ c: 'move', u: ids(us), x: r2(x), y: r2(y), ...this.how(us, add), ...(attack ? { a: 1 as const } : {}), ...(walk ? { w: 1 as const } : {}), ...(face !== undefined ? { f: r2(face) } : {}) })
    this.ping(x, y, attack ? [0.95, 0.35, 0.22] : [0.45, 0.95, 0.5]); this.sound.play('order', 0.45)
  }
  ping(x: number, y: number, c: [number, number, number]) { this.pings.push({ x, y, t: 0, c }) }
  stance(s?: Stance, pl = 0) { const all: Stance[] = ['aggressive', 'defensive', 'hold'], p = pl || this.platoonOf(this.sel), us = this.sel.filter((u) => u.kind !== 'builder'); if (!us.length && !p) return; const n = s ?? all[(all.indexOf(p ? this.world.platoons.of[this.team][p].stance : us[0].stance) + 1) % 3]; if (p) this.do({ c: 'pstance', n: p, s: n }); else this.do({ c: 'stance', u: ids(us), s: n }); this.sound.play('click', 0.5) }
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
    if (!ships.length && !us.length) { if (this.sel.length) this.try('King David cannot be dismissed'); return }
    if (ships.some((s) => w.fleet.aboard(s).some((u) => u.kind === 'king'))) { this.try('King David is aboard: put him ashore first'); return }
    if (performance.now() > this.sure) {
      this.sure = performance.now() + 2500
      const lost = ships.reduce((n, s) => n + w.fleet.aboard(s).length, 0)
      this.note(ships.length ? (lost ? `Warning: you have troops on ${ships.length === 1 ? 'this boat' : 'these boats'}. They will also be lost (${lost} ${lost === 1 ? 'troop' : 'troops'}). K again: dismiss` : `K again: ${ships.length === 1 ? 'the ship sinks where it lies' : 'the ships sink where they lie'}. No refund`) : `Press K again to dismiss ${us.length} ${us.length === 1 ? 'troop' : 'troops'} (no refund)`, 18, true)
      this.sound.play('click', 0.5); return
    }
    this.sure = 0
    if (ships.length) for (const s of ships) this.do({ c: 'scuttle', s: s.id }); else { this.do({ c: 'dismiss', u: ids(us) }); this.note(`${us.length} ${us.length === 1 ? 'troop' : 'troops'} dismissed`, 31) }
    this.sound.play('click', 0.5)
  }
  /** X: Builders go to what is hurt; anyone else stops */
  mendOr() { const b = this.sel.filter((u) => u.kind === 'builder'); if (!b.length) { this.stop(); return } this.do({ c: 'repair', u: ids(b) }); this.sound.play('order', 0.45) }
  stop() { if (this.ships.length) { this.do({ c: 'halt', s: ids(this.ships) }); this.sound.play('click', 0.5); return } if (this.sel.length) this.do({ c: 'stop', u: ids(this.sel) }); this.sound.play('click', 0.5) }
  startPlacing(kind: BuildingKind) { if (this.hero) return; this.mode = null; this.placing = this.sites.begin(kind); this.sites.aim(this.placing) }
  /** why it cannot be paid for or built, or null */
  short(gold: number, food: number, b = false): string | null { const R = this.realm; return b && !this.mine.some((u) => u.kind === 'builder') ? 'You need a Builder: train one at the Temple' : R.gold < gold ? `Not enough gold (${gold} needed)` : R.food < food ? `Not enough food (${food} needed)` : null }
  claim(i: number, q?: boolean) {
    const L = BUILDINGS.mine.levels[0]
    if (!this.try(this.world.buildings.some((b) => b.mine === i) ? 'This mine is taken' : this.short(L.gold, L.food, true))) return
    this.do({ c: 'claim', i, u: ids(this.sel.filter((u) => u.kind === 'builder')), ...(q ? { q: 1 as const } : {}) }); this.sound.play('place', 0.7)
  }
  upgrade(b: Building) { if (this.try(this.world.canUpgrade(b))) { this.do({ c: 'upgrade', b: b.id }); this.sound.play('click', 0.6) } }
  train(b: Building, k: UnitKind, n = 1) { if (!this.try(this.world.canTrain(b, k))) return; this.do({ c: 'train', b: b.id, k, ...(n > 1 ? { n } : {}) }); this.sound.play('click', 0.6) }
  auto(b: Building, k: UnitKind) { this.do({ c: 'auto', b: b.id, k }); this.sound.play('click', 0.5) }
  /** T: a finished building a quarter turn, clockwise */
  turn(b: Building) { if (b.team === this.team && this.try(this.world.works.whyNoTurn(b))) { this.do({ c: 'turn', b: b.id }); this.sound.play('place', 0.4) } }
  untrain(b: Building, i: number) { this.do({ c: 'untrain', b: b.id, i }); this.sound.play('click', 0.5) }
  demolish(b: Building) { this.sites.demolish(b) }

  /** a right click, or a click in an order mode */
  private act(e: { x: number; y: number }, attack: boolean, o: How = {}) {
    const g = this.ground(e.x, e.y)
    const hit = this.under(e.x, e.y)
    if (this.ships.length) {
      this.shipsTo(hit, g, !!o.add)
      return
    }
    if (this.sel.length) { if (attack && !(hit && hit.team !== this.team)) { if (g) this.order(g.x, g.y, true, !!o.add) } else this.send(this.sel, hit, g, this.mineUnder(e.x, e.y), o); return }
    const b = this.bld
    if (!b || b.team !== this.team || !g) return
    const yard = !!BUILDINGS[b.kind].trains
    if (this.world.canAim(b) && (!yard || o.spot)) {
      if (hit === b) { if (b.aim) this.release(b); return }
      if (hit && hit.team === this.team) { this.try(`The ${b.name} does not shoot at your own`); return }
      const p = hit ? spotOf(hit) : g
      this.do({ c: 'aim', b: b.id, x: r2(p.x), y: r2(p.y), ...(hit ? { id: hit.id } : {}) })
      if (this.world.inAim(b, p.x, p.y)) { this.ping(p.x, p.y, [1, 0.3, 0.2]); this.sound.play('order', 0.45) }
      return
    }
    if (!yard) return
    if (hit === b) { if (b.rally) { this.do({ c: 'unrally', b: b.id }); this.note('No rally point: its recruits wait in its yard', 26); this.sound.play('click', 0.5) } return }
    this.do({ c: 'rally', b: b.id, x: r2(g.x), y: r2(g.y) }); this.ping(g.x, g.y, [0.95, 0.8, 0.35]); this.sound.play('order', 0.45)
  }
  /** a click on the little map, in an order mode */
  atSpot(x: number, y: number, add: boolean) {
    if (this.mode === 'patrol') { if (this.draft.length < 20) { this.draft.push([r2(x), r2(y)]); this.ping(x, y, [0.72, 0.5, 1]); this.sound.play('click', 0.4) } return }
    if (this.mode === 'attack') { this.order(x, y, true, add); this.armed.at = performance.now(); if (add) return } else if (this.mode === 'retreat') this.order(x, y, false, false); else return
    this.mode = null
  }
  private shipsTo(hit: Under | null, g: { x: number; y: number } | null, add: boolean) {
    const guns = this.ships.filter((s) => s.kind === 'galleon')
    if (hit && hit.team !== this.team) { if (!guns.length) { this.try('Only a Galleon has guns'); return } this.do({ c: 'broadside', s: ids(guns), id: hit.id }); const p = 'level' in hit ? { x: hit.cx, y: hit.cy } : hit; this.ping(p.x, p.y, [1, 0.3, 0.2]); this.sound.play('order', 0.45); return }
    if (g) this.sail(g.x, g.y, add)
  }
  release(b: Building) { this.do({ c: 'aim', b: b.id }); this.note(`The ${b.name} shoots by itself again`, 26); this.sound.play('click', 0.5) }
  /** what these do about the thing or the ground that was clicked, after the original's OrderOn */
  private send(us: Unit[], hit: Under | null, g: { x: number; y: number } | null, mine: number, o: How, at = hit || !us.some((u) => u.kind === 'builder') ? null : this.sites.point(...(this.hero ? [0, 0] as [number, number] : this.ndc(this.mouse.x, this.mouse.y)))) {
    const w = this.world, q = o.add ? { q: 1 as const } : {}, tell = (x: number, y: number, c: [number, number, number]) => { this.ping(x, y, c); this.sound.play('order', 0.45) }
    // (a house that stood there when he last looked, and is gone: they go and see)
    if (hit && 'level' in hit && !w.building(hit.id)) { this.order(hit.cx, hit.cy, true, !!o.add, undefined, false, us); return }
    if (o.spot) {
      const bows = us.filter((u) => u.r.ranged && u.kind !== 'spy')
      if (!bows.length) { this.try('Attack ground: only archers and catapults shoot at the ground'); return }
      if (hit && 'r' in hit && hit.team !== this.team) { this.do({ c: 'attack', u: ids(bows), id: hit.id, ...this.how(bows) }); tell(hit.x, hit.y, [1, 0.3, 0.2]); return }
      if (hit && hit.team === this.team) { this.try('Attack ground: not at your own'); return }
      const p = hit ? spotOf(hit) : g
      if (p) { this.do({ c: 'ground', u: ids(bows), x: r2(p.x), y: r2(p.y) }); tell(p.x, p.y, [1, 0.55, 0.2]) }
      return
    }
    if (hit && 'r' in hit && hit.r.mount && !hit.under && (hit.team === this.team || hit.kind === 'horse')) {
      if (!us.some((u) => w.mounts.canRide(u, hit.kind === 'horse'))) { this.try(hit.kind === 'lion' ? 'Only a hero rides the Lion of Judah' : 'None of them can ride'); return }
      this.do({ c: 'mount', u: ids(us), id: hit.id }); tell(hit.x, hit.y, [0.95, 0.8, 0.35]); return
    }
    if (hit && 'plan' in hit) {
      const men = hit.team === this.team ? us : us.filter((u) => !u.r.mount && !u.r.siege && u.kind !== 'builder'), p = hit.planks[0] ?? hit
      if (hit.team === this.team) { if (!hit.landed) { this.try('The ship must be landed first: its gangplank is not out'); return } this.do({ c: 'board', u: ids(men), s: hit.id }) } else {
        // (they storm her by the gangplank; the engines shoot, and all of them do while she is afloat)
        const rest = hit.landed ? us.filter((u) => !men.includes(u) && u.kind !== 'builder') : us
        if (hit.landed && men.length) this.do({ c: 'storm', u: ids(men), s: hit.id })
        if (rest.length) this.do({ c: 'attack', u: ids(rest), id: hit.id, ...q })
      }
      tell(p.x, p.y, hit.team === this.team ? [0.55, 0.8, 1] : [1, 0.3, 0.2]); return
    }
    if (hit && 'r' in hit && hit.team === this.team && (us.includes(hit) || (hit.kind !== 'king' && hit.kind !== 'builder'))) {
      // one of their own: the others follow him
      const rest = us.filter((u) => u !== hit)
      if (rest.length) { this.do({ c: 'follow', u: ids(rest), id: hit.id, ...(this.shape(us) ? { s: this.shape(us) } : {}) }); tell(hit.x, hit.y, [0.45, 0.95, 0.5]) }
      return
    }
    if (hit && hit.team !== this.team) { const p = spotOf(hit); const k = this.hero && !o.add ? this.lead : null; this.do({ c: 'attack', u: ids(us), id: hit.id, ...this.how(us, o.add), ...(k ? { k: k.id } : {}) }); tell(p.x, p.y, [1, 0.3, 0.2]); return }
    let men = us
    const b = us.filter((u) => u.kind === 'builder')
    if (b.length) {
      let work = false
      if (hit && 'level' in hit && (!hit.done || hit.hp < w.maxHp(hit) || w.cornerCost(hit) || hit.corners.some((c) => c.paid))) { this.do({ c: 'build', u: ids(b), id: hit.id, ...q }); tell(hit.cx, hit.cy, [0.95, 0.75, 0.3]); work = true } else if (mine >= 0) { this.claim(mine, o.add); work = true } else if (!hit && at) { this.do({ c: 'fell', u: ids(b), i: at.i, ...q }); tell(at.k.x, at.k.y, [0.95, 0.75, 0.3]); work = true }
      if (work) { men = us.filter((u) => u.kind !== 'builder'); if (!men.length) return }
    }
    if (hit && !o.add && men.some((u) => u.kind !== 'builder')) { const p = spotOf(hit); this.guard(men.filter((u) => u.kind !== 'builder'), hit.id, p.x, p.y); men = men.filter((u) => u.kind === 'builder') }
    if (men.length && g) this.order(g.x, g.y, false, !!o.add, undefined, !!o.walk, men)
  }

  // ---------------------------------------------------------------- what lies under the pointer
  private ndc(x: number, y: number): [number, number] { return [(x / innerWidth) * 2 - 1, 1 - (y / innerHeight) * 2] }
  ground(x: number, y: number) { return this.eye.pick(...this.ndc(x, y)) }
  under(x: number, y: number): Under | null {
    const w = this.world, W = innerWidth, H = innerHeight, cp = this.eye.cam.position
    let best: Unit | null = null, bd = 1e9
    for (const u of w.units) {
      if (u.dead || u.under || (this.hero && u === this.view.self) || (u.team !== this.team && !w.sees(this.team, u))) continue
      const p = this.eye.project(u.x, u.y, u.z + u.jump + (u.on ? 1.9 : u.r.siege ? 1.2 : 0.9), W, H, this.v)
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
    for (const b of houses(w)) {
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
      if (this.hero) { if (document.pointerLockElement !== cv) void Promise.resolve(cv.requestPointerLock()).catch(() => {}); else this.heroPress(e); return }
      cv.setPointerCapture(e.pointerId)
      if (e.button === 1) { this.pan = { x: e.clientX, y: e.clientY, turn: !e.shiftKey }; e.preventDefault(); return }
      if (e.button === 2) {
        if (this.placing) { this.placing = null; return }
        if (this.mode) { this.mode = null; this.draft = []; return }
        const g = this.ground(e.clientX, e.clientY); if (g) this.drag = { x: e.clientX, y: e.clientY, gx: g.x, gy: g.y }
        return
      }
      if (e.button !== 0) return
      if (this.placing) { this.lay(e.shiftKey, e.ctrlKey); return }
      // (Ctrl and a click: a right click, for one-button mice)
      if (e.ctrlKey && !this.mode && (this.sel.length || this.ships.length)) { this.act({ x: e.clientX, y: e.clientY }, false, { add: e.shiftKey, walk: e.altKey }); return }
      if (this.mode) {
        const g = this.ground(e.clientX, e.clientY)
        if (this.mode === 'guard') { const t = this.under(e.clientX, e.clientY); if (t && t.team === this.team && !('plan' in t)) { const p = spotOf(t), us = this.sel.filter((u) => u.kind !== 'builder' && !u.r.mount), n = 'r' in t && t.kind !== 'king' ? t.platoon : 0; if (n && us.some((u) => u.platoon !== n)) this.guardPlatoon(n); else this.guard(us, t.id, p.x, p.y); this.mode = null } else this.try('Guard: click one of your buildings or units'); return }
        if (this.mode === 'unload') { const s = this.ships[0]; if (g && s) { this.do({ c: 'unload', s: s.id, x: r2(g.x), y: r2(g.y) }); this.ping(g.x, g.y, [0.95, 0.8, 0.35]); this.sound.play('order', 0.45) } this.mode = null; return }
        if (g && this.mode === 'patrol' && this.ships.length) { this.do({ c: 'cruise', s: ids(this.ships), x: r2(g.x), y: r2(g.y), ...(e.shiftKey || this.legs++ ? { q: 1 as const } : {}) }); this.ping(g.x, g.y, [0.72, 0.5, 1]); this.sound.play('order', 0.45); return }
        if (this.mode === 'patrol') { if (g && this.draft.length < 20) { this.draft.push([r2(g.x), r2(g.y)]); this.ping(g.x, g.y, [0.72, 0.5, 1]); this.sound.play('click', 0.4) } return }
        if (this.mode === 'retreat') { if (g) this.order(g.x, g.y, false, false); this.mode = null; return }
        if (this.mode === 'ground') { this.act({ x: e.clientX, y: e.clientY }, false, { spot: true }); this.mode = null; return }
        this.act({ x: e.clientX, y: e.clientY }, this.mode === 'attack', { add: e.shiftKey }); this.armed.at = performance.now()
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
      if (e.button === 2) this.keys.delete('alt')
      if (e.button === 1 || (this.pan && e.button === 2)) { this.pan = null; return }
      if (e.button === 2 && this.drag) {
        const d = this.drag; this.drag = null
        if (Math.hypot(e.clientX - d.x, e.clientY - d.y) > 26 && this.sel.length) { const g = this.ground(e.clientX, e.clientY); if (g) this.order(d.gx, d.gy, false, e.shiftKey, Math.atan2(g.y - d.gy, g.x - d.gx), e.altKey) } else this.act({ x: e.clientX, y: e.clientY }, false, { add: e.shiftKey, spot: e.ctrlKey, walk: e.altKey })
      }
      if (e.button === 0 && this.box) { const b = this.box; this.box = null; if (Math.hypot(e.clientX - b.x, e.clientY - b.y) >= 8) this.boxed(b, { x: e.clientX, y: e.clientY }, e.shiftKey); else this.clicked(e.clientX, e.clientY, e.shiftKey, e.altKey) }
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
    on(window, 'keyup', (e: KeyboardEvent) => { this.keys.delete(e.code); if (this.chain && e.key === 'Shift') { this.chain = false; this.choose([]) } const t = this.downAt.get(e.code); this.downAt.delete(e.code); if (t !== undefined && performance.now() - t < 200 && !this.hero && !this.paused) this.tapped(e.code) })
    on(window, 'blur', () => { this.keys.clear(); this.downAt.clear(); this.box = this.drag = this.pan = null })
  }
  unlisten() { for (const f of this.off) f(); this.off = []; if (document.pointerLockElement) document.exitPointerLock() }

  private clicked(x: number, y: number, shift: boolean, ctrl: boolean) {
    const h = this.under(x, y), now = performance.now()
    // a foe, with fighters chosen: they go for him (Shift: after what they are at); without, his card
    if (h && h.team !== this.team && this.sel.some((u) => u.kind !== 'builder' && !u.r.mount)) { this.act({ x, y }, false, { add: shift }); return }
    if (h) this.sides.follow(h.team)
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
      if (h.team !== this.team) { if (!shift) { this.chooseBuilding(null); this.foe = h; this.sound.play('click', 0.35) } return }
      if (h.rider) { const s = this.world.ship(h.rider.ship); if (s && s.team === this.team) { this.chooseShips([s], shift); this.sound.play('click', 0.35) } return }
      // twice on one: he is taken in hand; Alt: all of his kind in the picture
      const twice = !shift && !ctrl && this.lastClick.kind === `#${h.id}` && now - this.lastClick.t < 400
      this.lastClick = { t: now, kind: `#${h.id}` }
      if (twice) { this.play(h); return }
      if (ctrl) { const W = innerWidth, H = innerHeight; this.choose(this.mine.filter((u) => { if (u.kind !== h.kind) return false; const p = this.eye.project(u.x, u.y, u.z + 1, W, H, this.v); return p.z < 1 && p.x > 0 && p.y > 0 && p.x < W && p.y < H }), shift) } else if (shift && this.sel.includes(h)) this.sel = this.sel.filter((u) => u !== h)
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
    const x0 = Math.min(a.x, b.x) - 6, x1 = Math.max(a.x, b.x) + 6, y0 = Math.min(a.y, b.y) - 6, y1 = Math.max(a.y, b.y) + 6, W = innerWidth, H = innerHeight
    // (everyone of his in it, Builders too; ships and troops are never chosen together)
    const fleet = add && this.ships[0]?.team === this.team, inside = (x: number, y: number, z: number) => { const p = this.eye.project(x, y, z, W, H, this.v); return p.z < 1 && p.x >= x0 && p.x <= x1 && p.y >= y0 && p.y <= y1 }
    const take = () => fleet ? [] : this.mine.filter((u) => !u.rider && !u.under && (inside(u.x, u.y, u.z) || inside(u.x, u.y, u.z + 1.2)))
    let us = take()
    if (!us.length && !fleet && this.sides.control === 2) { this.sides.follow(1 - this.team); us = take() }
    const f = us.filter((u) => !u.r.mount)
    if (!us.length && (!add || !this.sel.length)) { const ss = this.myShips.filter((s) => inside(s.x, s.y, 2)); if (ss.length) { this.chooseShips(ss, add); return } }
    if (fleet) return
    this.choose(f.length ? f : us, add)
  }
  private lay(again: boolean, ctrl: boolean) {
    const p = this.placing!
    this.sites.aim(p)
    if (!p.on || !this.try(p.why)) return
    if (this.sites.planning(p, ctrl)) { if (this.sites.pin(p) && !again) this.placing = null; return }
    this.do({ c: 'place', k: p.kind, x: p.x, y: p.y, r: p.yaw, u: ids(this.sel.filter((u) => u.kind === 'builder')), ...(again ? { q: 1 as const } : {}) }); this.sound.play('place', 0.8)
    if (!again) { if (!this.sel.length) this.wanted = { kind: p.kind, x: p.x, y: p.y }; this.placing = null }
  }

  key(e: KeyboardEvent) {
    if (this.paused || (e.target as HTMLElement)?.tagName === 'INPUT') return
    const c = e.code
    if (['Tab', 'Space', 'F1', 'F6', 'F7', 'F10', 'AltLeft'].includes(c) || ((e.ctrlKey || e.altKey) && /Digit|KeyA/.test(c))) e.preventDefault()
    if (c === 'Escape') { if (this.closeList()) return; if (this.placing) this.placing = null; else if (this.mode) { this.mode = null; this.draft = [] } else if (this.cmd) this.cmd = false; else if (this.buildOpen && !this.hero) this.buildOpen = false; else if (!this.hero && (this.sel.length || this.bld || this.mineAt >= 0 || this.ships.length || this.port || this.foe)) this.chooseBuilding(null); else this.onPause(); return }
    if (e.repeat) return
    this.keys.add(c); this.downAt.set(c, performance.now())
    if (c === 'F7' && this.sides.may) { this.sides.cycle(); return }
    if (c === 'F10' && this.orders.dev) { this.dev = !this.dev; this.sound.play('click', 0.4); return }
    if (c === 'F8' && this.sides.may) { const us = this.sel.length ? this.sel : this.hero && this.lead ? [this.lead] : []; if (us.length) this.do({ c: 'dev', k: 'unstick', u: ids(us) }); return }
    if (c === 'Tab') { this.heroMode(!this.hero); return }
    if (c === 'Enter' || c === 'NumpadEnter') { if (this.mode === 'patrol' && this.patrollers().length) this.startPatrol(); else if (this.mode) this.mode = null; else if (!this.hero && this.sel.length === 1) this.play(this.sel[0]); return }
    if (this.hero) { this.heroKey(e); return }
    const d = /^Digit([1-6])$/.exec(c)
    if (d) {
      const make = e.ctrlKey || e.altKey || e.shiftKey
      if (this.buildOpen && !make) { this.onBuildKey(+d[1]); return }
      this.group(+d[1], make, false); return
    }
    if (e.ctrlKey) { if (c === 'KeyA') this.choose(this.mine.filter((u) => u.kind !== 'builder' && u.kind !== 'spy' && !u.r.mount)); return }
    switch (c) {
      case 'KeyB': this.buildOpen = !this.buildOpen; this.sound.play('click', 0.4); break
      case 'KeyF': this.formation(); break
      case 'KeyM': if (this.sel.length) this.pace(); break
      case 'KeyO': this.roam(); break
      case 'KeyP': this.patrolMode(); break
      case 'KeyV': if (this.sel.length && !(this.sel.length === 1 && this.sel[0].r.hero)) this.guardMode(); else this.firstPerson(true); break
      case 'KeyL': if (this.ships[0]?.team === this.team) this.unload(this.ships[0]); break
      case 'KeyX': this.mendOr(); break
      case 'KeyG': this.stance(); break
      case 'KeyU': { const b = this.bld ?? this.realm.castle; if (b?.team === this.team) this.upgrade(b); break }
      case 'KeyK': this.dismiss(); break
      case 'KeyT': if (this.placing) { this.sites.turn(e.shiftKey); this.sites.aim(this.placing) } else if (this.bld) this.turn(this.bld); break
      case 'KeyC': if (this.realm.castle) { this.chooseBuilding(this.realm.castle); this.eye.go(this.realm.castle.cx, this.realm.castle.cy) } break
      case 'KeyH': { const i = this.mine.filter((u) => u.kind === 'builder').sort((p, q) => +(p.order.t !== 'idle') - +(q.order.t !== 'idle'))[0]; if (i) { this.choose([i]); this.lookAt([i]) } break }
      case 'KeyZ': if (this.riders().length) this.dismount(); else { const l = this.lion; if (l) { this.choose([this.world.unit(l.under) ?? l]); this.lookAt([l]) } } break
      case 'KeyN': this.eye.north(); break
      case 'KeyJ': if (this.lastAlert) this.eye.go(this.lastAlert.x, this.lastAlert.y); break
      case 'Space': case 'Home': if (this.sel.length) this.lookAt(this.sel); else if (this.ships.length) this.eye.go(this.ships.reduce((n, q) => n + q.x, 0) / this.ships.length, this.ships.reduce((n, q) => n + q.y, 0) / this.ships.length); else if (this.bld) this.eye.go(this.bld.cx, this.bld.cy); else if (this.realm.castle) this.eye.go(this.realm.castle.cx, this.realm.castle.cy); break
      case 'Delete': case 'Backspace': if (this.bld) this.demolish(this.bld); else { const p = this.platoonOf(this.sel); if (p) this.disband(p) } break
    }
  }
  /** A and S move the view while they are held; a tap of them is an order */
  private tapped(c: string) {
    if (!this.sel.length && this.ships[0]?.team !== this.team && !(c === 'KeyS' && this.bld?.aim)) return
    if (c === 'KeyA') this.mode = this.mode === 'attack' ? null : 'attack'
    if (c === 'KeyS') { if (this.bld?.aim && !this.sel.length) this.release(this.bld); else this.stop() }
  }
  private held(c: string) { return this.keys.has(c) && (!(this.sel.length || this.ships.length) || performance.now() - (this.downAt.get(c) ?? 0) > 200) }

  // ---------------------------------------------------------------- his keys and his hands
  private heroKey(e: KeyboardEvent) {
    const c = e.code, k = this.lead, w = this.world, d = /^Digit([1-6])$/.exec(c)
    if (!k) return
    if (d) { this.group(+d[1], e.ctrlKey || e.altKey, false); if (!this.sel.length) this.note(`No platoon ${d[1]}`, 26); return }
    switch (c) {
      case 'KeyV': this.firstPerson(!this.first); break
      case 'Space': if (k.ctrl) this.do({ c: 'jump', id: k.id }); break
      case 'KeyF': if (!k.r.ranged) { this.sheathed = !this.sheathed; this.drawnByHand = !this.sheathed; this.sound.play('swing', 0.25, 1.3) } break
      case 'KeyR': if (k.r.hero) { this.cmd = !this.cmd; this.sound.play('click', 0.5) } else this.try('Only King David and Jonathan command troops'); break
      case 'KeyC': this.followMe(k); break
      case 'KeyP': if (this.cmd) { this.mode = this.mode === 'patrol' ? null : 'patrol'; this.draft = [] } break
      case 'KeyZ': if (k.on) { if (!w.mounts.flying(k)) this.do({ c: 'dismount', u: [k.id] }) } else this.do({ c: 'ride', id: k.id, s: 0 }); break
      // (on the ground Shift gets him up and down; in the air it is the lion's dive)
      case 'ShiftLeft': case 'ShiftRight': if (k.on ? !w.mounts.flying(k) : this.mountNear(k)) this.do(k.on ? { c: 'dismount', u: [k.id] } : { c: 'ride', id: k.id, s: 1 }); break
    }
  }
  /** a mount beside him that he may take */
  mountNear(k: Unit): Unit | null {
    const w = this.world
    if (k.on || k.rider || !w.mounts.canRide(k, true)) return null
    let best: Unit | null = null, bd = MOUNT.near
    for (const m of w.around(k.x, k.y, MOUNT.near)) { if (!m.r.mount || m.under || (m.kind === 'lion' && (!k.r.hero || m.team !== k.team))) continue; const q = Math.hypot(m.x - k.x, m.y - k.y); if (q < bd) { bd = q; best = m } }
    return best
  }
  private followMe(k: Unit) {
    if (!k.r.hero) { this.try('Only King David and Jonathan command troops'); return }
    const w = this.world, now = w.command.followers(k.id), sel = this.sel.filter((u) => u !== k && !u.r.mount && u.kind !== 'king')
    if (now.length && sel.every((u) => now.includes(u.id))) { this.do({ c: 'call', id: k.id, u: [], on: 0 }); this.note(`${now.length} stop here`, 14); this.sound.play('order', 0.5); return }
    const us = sel.length ? sel : this.guardOf(k)
    if (!us.length) { this.try('Follow me: select troops first (1-6, or R: command mode, and click one)'); return }
    this.do({ c: 'call', id: k.id, u: ids(sel), on: 1 }); this.note(`${us.length} follow ${k.r.name}`, 26); this.sound.play('order', 0.6)
  }
  /** who takes a hero's orders when nobody is chosen: those he leads; Jonathan's followers, and the fallen King's men */
  guardOf(k: Unit): Unit[] {
    const w = this.world
    let us = k.r.hero ? w.platoons.theirs(k) : []
    if (!us.length && k.kind === 'jonathan') us = w.command.followers(k.id).map((id) => w.unit(id)).filter((u): u is Unit => !!u)
    return us.filter((u) => u !== k && u.kind !== 'king' && !u.rider && !u.under && !u.praying && !u.r.mount)
  }
  private men(): Unit[] { const k = this.lead, us = this.sel.filter((u) => u !== k); return us.length || !k ? us : this.guardOf(k) }
  /** is the crosshair on the hero himself */
  private onSelf(k: Unit) { if (this.first) return false; const H = innerHeight, p = this.eye.project(k.x, k.y, k.z + k.jump + 0.9, innerWidth, H, this.v), c = this.eye.cam.position, s = (H * 0.8) / Math.max(1, Math.hypot(k.x - c.x, k.z + 0.9 - c.y, -k.y - c.z)); return p.z < 1 && Math.abs(p.x - innerWidth / 2) < s * 0.6 && Math.abs(p.y - H / 2) < s * 1.3 }
  /** what lies under the crosshair */
  private crossed() { const x = innerWidth / 2, y = innerHeight / 2; return { hit: this.under(x, y), g: this.eye.pick(0, 0), mine: this.mineUnder(x, y) } }
  private heroPress(e: PointerEvent) {
    const k = this.lead
    if (!k) return
    const add = e.shiftKey && !this.world.mounts.flying(k)
    if (this.cmd && e.button === 0 && !e.ctrlKey) {
      if (this.mode === 'patrol') { const g = this.eye.pick(0, 0); if (g) { this.draft.push([r2(g.x), r2(g.y)]); this.sound.play('click', 0.4) } return }
      const { hit } = this.crossed(), now = performance.now()
      if (hit && 'plan' in hit && hit.team === this.team) { if (add && this.ships.includes(hit)) this.ships = this.ships.filter((s) => s !== hit); else this.chooseShips([hit], add); this.sound.play('click', 0.35); return }
      if (hit && 'r' in hit && hit.team === this.team && !hit.r.mount) {
        if (!add && this.lastClick.kind === `#${hit.id}` && now - this.lastClick.t < 400) { this.play(hit); return }
        this.lastClick = { t: now, kind: `#${hit.id}` }
        if (add && this.sel.includes(hit)) this.sel = this.sel.filter((u) => u !== hit); else this.choose([hit], add)
        this.sound.play('click', 0.35)
      } else if (!add) this.choose([])
      return
    }
    if (e.button === 0 && !e.ctrlKey) { this.keys.add('hit'); if (!k.r.ranged) { this.struckAt = performance.now(); this.sheathed = false } return }
    if (e.button !== 2 && e.button !== 0) return
    if (!this.cmd && (this.temple.hand(k) || k.r.siege)) return
    // the right button: an archer's draw, David's blow from the lion's back; else an order for the chosen
    if (!this.cmd && (k.r.ranged || k.on && this.world.unit(k.on)?.fly)) { this.keys.add('alt'); return }
    if (this.cmd && this.mode && e.button === 2) { this.mode = null; this.draft = []; return }
    const { hit, g, mine } = this.crossed()
    if (!this.cmd && hit && 'r' in hit && hit.r.mount && this.mountNear(k) === hit) { this.do({ c: 'ride', id: k.id, s: 0 }); return }
    if (!k.r.hero) { this.try('Only King David and Jonathan command troops'); return }
    if (this.cmd && this.ships.length) { this.shipsTo(hit, g, add); return }
    // (again at once: the same men, who were let go with the order)
    const now = performance.now(), again = !add && !this.sel.length && now - this.last.at < 350 ? this.last.us.filter((u) => !u.dead) : [], men = again.length ? again : this.men()
    if (!men.length) { if (this.cmd) this.try(k.kind === 'king' ? 'No guard: King David\'s platoon has no troops. Select troops (left click) to command them' : 'No troops to command: select troops (left click), or form a platoon with you in it'); return }
    if (this.cmd && !e.ctrlKey && this.onSelf(k)) this.guard(men, k.id, k.x, k.y); else this.send(men, hit, g, mine, { add, spot: this.cmd && e.ctrlKey, walk: e.altKey })
    this.last = { us: men, at: now }
    if (!this.cmd) return
    for (const u of men) this.plans.planned.add(u.id)
    // the order is given: the next choice starts empty (with Shift, once it is let go)
    if (add) this.chain = true; else this.choose([])
  }
  /** takes one of his own in hand */
  play(u: Unit) { if (u.r.mount && u.kind !== 'lion') { this.try(`The ${u.r.name} cannot be played`); return } if (this.hero) { const was = this.lead; if (was?.ctrl) this.do({ c: 'free', u: [was.id] }); this.hero = false } this.sel = [u]; this.heroMode(true) }
  patrolMode() { if (!this.patrollers().length && this.ships[0]?.team !== this.team) return; this.mode = this.mode === 'patrol' ? null : 'patrol'; this.legs = 0; this.draft = [] }
  onBuildKey: (n: number) => void = () => {}

  // ---------------------------------------------------------------- the king himself
  /** V: through his eyes and back. From the overview the chosen hero (else the king) is taken in hand first, and V returns there. */
  firstPerson(on: boolean, stay = false) {
    if (on === this.first || (on && (this.hero ? this.lead : this.sel.length === 1 ? this.sel[0] : null)?.r.siege)) return
    if (on) {
      const e = this.eye, back = this.hero ? null : { x: e.target.x, y: e.target.y, dist: e.dist, yaw: e.yaw }
      if (!this.hero) { this.heroMode(true); if (!this.hero) return; e.hyaw = back!.yaw + Math.PI / 2 }
      this.first = true; this.from = back; e.through(true)
    } else if (this.from && !stay) { const b = this.from; this.heroMode(false); this.eye.go(b.x, b.y, true, b.dist); this.eye.face(b.yaw) } else { this.first = false; this.from = null; this.eye.through(false) }
  }
  heroMode(on: boolean) {
    if (on) this.wish = (this.sel.length === 1 ? this.sel[0] : this.sel.find((u) => u.r.hero))?.id ?? 0
    const k = this.lead
    if (on && !k) { this.note(this.king ? 'Another player leads him' : 'King David has fallen: he will rise again', 30, true); return }
    this.hero = on; this.first = false; this.from = null; this.led = on && k ? k.id : 0; this.placing = null; this.mode = null; this.keys.clear(); this.sent = ''; this.cmd = false; this.sheathed = true; this.draft = []; this.chain = false; this.foe = null; if (on) this.sel = this.sel.filter((u) => u !== k)
    if (on && k) {
      this.eye.enter(true, k.yaw); this.steerHero(k); this.lock()
      // his platoon falls in behind him by itself (platoons.ts); whoever followed another hero of this player's is let go
      if (this.had && this.had !== k.id && this.world.command.followers(this.had).length) this.do({ c: 'unfollow', id: this.had })
      this.had = k.id
    } else {
      if (k?.ctrl) this.do({ c: 'free', u: [k.id] })
      this.wish = 0
      this.eye.enter(false); this.eye.go(this.eye.x, this.eye.y, true, 52); if (document.pointerLockElement) document.exitPointerLock()
    }
  }
  lock() { void Promise.resolve(document.querySelector<HTMLCanvasElement>('#view')?.requestPointerLock()).catch(() => {}) }
  /** metres to the ground under the crosshair, for an arrow at nobody */
  private aimed(k: Unit) { const g = this.eye.pick(0, 0); return g ? Math.round(Math.min(99, Math.hypot(g.x - k.x, g.y - k.y))) : 99 }
  /** what the keys ask of the hero, told only when it changes */
  private steerHero(k: Unit) {
    const q = this.keys, shift = q.has('ShiftLeft') || q.has('ShiftRight'), f = +q.has('KeyW') + +q.has('ArrowUp') - +q.has('KeyS') - +q.has('ArrowDown'), r = +q.has('KeyD') + +q.has('ArrowRight') - +q.has('KeyA') - +q.has('ArrowLeft'), a = Math.round(this.eye.hyaw * 50) / 50, c = Math.cos(a), s = Math.sin(a)
    const m: Cmd = { c: 'hero', id: k.id, x: r2(f * c + r * s), y: r2(f * s - r * c), r: shift ? 1 : 0, h: q.has('hit') && k.kind !== 'spy' ? 1 : 0, a, ...(k.kind === 'spy' && q.has('hit') ? { g: 1 as const } : {}), ...(q.has('alt') ? { b: 1 as const } : {}), ...((k.r.ranged && q.has('alt')) || (k.r.siege && q.has('hit')) ? { d: this.aimed(k) } : {}), ...(k.on || k.fly ? { k: +q.has('Space') + 2 * +shift } : {}) }, t = JSON.stringify(m)
    if (t !== this.sent) { this.sent = t; this.do(m) }
  }

  // ---------------------------------------------------------------- each frame
  private told = -1
  private step(g: NonNullable<ReturnType<Link['next']>>, heard: boolean) {
    const w = this.w
    for (const { player, cmds } of g) { const p = this.setup.players.find((x) => x.id === player); if (p) for (const c of cmds) this.orders.apply(p.side, player, c) }
    this.orders.step(); w.step(); for (const a of this.ais) a.step(DT)
    if (this.link.online && w.tick % 100 === 0) this.link.check(w.tick, sum(w))
    if (heard) this.hear(); if (this.hero && this.keys.has('hit')) this.struckAt = performance.now()
  }
  /** this battle, to be kept: null in a room, or once it is over */
  kept(id: string): Kept | null {
    const w = this.world, l = this.link, e = this.eye
    if (!(l instanceof Solo) || this.back || w.over >= 0 || w.tick < 100) return null
    return { id, age: RULES_AGE, at: Date.now(), setup: this.setup, log: l.log, steps: l.n, sum: sum(w), platoons: [], forms: [], fleets: [...this.fleets], eye: [e.focus.x, -e.focus.z, e.dist, e.yaw], shift: this.view.shift, about: `Temple level ${this.realm.castleLevel}, ${this.mine.filter((u) => u.r.pop).length} troops, ${clock(w.time)}` }
  }
  /** the kept battle has caught up: what only the screen knows is put back */
  private isBack(b: Kept) {
    const w = this.world, same = sum(w) === b.sum
    this.back = null; this.acc = 0; w.events.length = 0; this.view.changed(w)
    for (const [id, n] of b.fleets) this.fleets.set(id, n)
    this.view.shift = b.shift; this.eye.go(b.eye[0], b.eye[1], true, b.eye[2]); this.eye.face(b.eye[3])
    const held = [...this.orders.hands.keys()]; if (held.length) this.do({ c: 'free', u: held })
    this.onBack(same)
  }
  private get w() { return this.world }
  frame(dt: number) {
    const w = this.world
    if (!this.paused) {
      const link = this.link, late = link.behind, now = performance.now()
      if (this.hero) { const k = this.lead; if (!k || (this.first && k.id !== this.led)) this.heroMode(false); else if (w.tick !== this.told) { this.told = w.tick; this.steerHero(k) } }
      // (a player who fell behind, or came back, runs the missed steps as fast as his machine can)
      if (this.back) { const b = this.back; while (link.behind && performance.now() - now < 60) this.step(link.next()!, false); w.events.length = 0; if (!link.behind) this.isBack(b); this.view.changed(w); this.eye.update(dt, innerWidth / innerHeight, null); return }
      if (late > 25) { while (link.behind > 2 && performance.now() - now < 40) this.step(link.next()!, false); w.events.length = 0; this.view.changed(w) }
      this.acc = Math.min(this.acc + dt * this.speed * (late > 2 ? 1 + Math.min(1, (late - 2) * 0.12) : 1), 0.3)
      while (this.acc >= DT) { const g = link.next(); if (!g) { this.acc = DT; this.stalled ||= now; break } this.stalled = 0; this.acc -= DT; this.step(g, true) }
      if (!this.hero) this.steer(dt)
      if (this.placing) this.sites.aim(this.placing)
    }
    this.sites.update(performance.now()); this.view.scenery.plans = this.sites.drawn
    this.sel = this.sel.filter((u) => !u.dead)
    if (this.bld?.dead) this.bld = null
    // (a foe's house as it is known: live while it is seen, as it was when it is not)
    if (this.bld && this.bld.team !== this.team) this.bld = house(w, this.bld.id)
    if (this.foe && (this.foe.dead || !w.sees(this.team, this.foe))) this.foe = null
    if (this.picked.length) this.picked = this.picked.filter((u) => !u.dead)
    // an armed order ends by itself: ten seconds, shooting at the ground eight; not a patrol being laid, nor a landing
    const A = this.armed; if (A.mode !== this.mode || A.n !== this.draft.length) { A.mode = this.mode; A.n = this.draft.length; A.at = performance.now() } else if (A.mode && A.mode !== 'unload' && !A.n && !this.legs && performance.now() - A.at > (A.mode === 'ground' ? 8000 : 10000)) this.mode = null
    this.sel = this.sel.filter((u) => !u.rider)
    if (this.ships.length) this.ships = this.ships.filter((s) => !s.dead && (s.team === this.team || (this.ships.length === 1 && w.spots1(this.team, s.x, s.y))))
    if (this.mode === 'unload' && !(this.ships[0]?.landed && w.fleet.aboard(this.ships[0]).length)) this.mode = null
    if ((this.mode === 'patrol' || this.mode === 'guard' || this.mode === 'retreat' || this.mode === 'attack') && !this.patrollers().length && !this.ships.length) this.mode = null
    if (this.mineAt >= 0) { const b = w.buildings.find((q) => q.mine === this.mineAt); if (b) { this.mineAt = -1; if (b.team === this.team) this.bld = b } }
    const k = this.acc / DT, king = this.hero ? this.lead : null
    this.view.noon = !this.set.night
    this.eye.lens = this.set.lens === 'medium' ? 56 : 70; this.eye.running = !!king && king.jump <= 0 && Math.hypot(king.vx, king.vy) > (king.r.walk + king.r.run) / 2
    this.eye.blocked = king && !this.first ? this.view.scenery.cameraObstacles(w, king.x, king.y) : undefined
    // his blade goes back into its sheath a while after the last blow
    if (this.hero && !this.sheathed && !this.keys.has('hit') && performance.now() - this.struckAt > 4000 && !this.drawnByHand) this.sheathed = true
    this.view.hand.sheathed = this.sheathed; this.view.troops.own = this.hero ? this.led : -1; this.view.troops.ownDrawn = !this.sheathed
    const glass = king?.kind === 'spy' && this.keys.has('hit') && !this.cmd; this.eye.glass += Math.sign(+!!glass - this.eye.glass) * Math.min(Math.abs(+!!glass - this.eye.glass), dt * 4.5)
    if (this.hero && this.eye.glass > 0.5 && !this.first) { this.first = this.peeping = true; this.eye.through(true) } else if (this.peeping && this.eye.glass < 0.5) { this.peeping = false; if (this.first) { this.first = false; this.eye.through(false) } }
    this.eye.update(dt, innerWidth / innerHeight, king ? this.whose(king, k) : null)
    this.view.self = king
    this.view.hidden = king && this.eye.close ? king.id : 0
    const e = this.sound.ear; e.x = this.eye.focus.x; e.y = -this.eye.focus.z; e.span = this.eye.span; e.yaw = this.eye.yaw
    if (this.view.frames % 6 === 0 && this.mouse.in && !this.hero && !this.box) { this.hover = this.under(this.mouse.x, this.mouse.y); this.hoverPort = this.hover ? null : this.portUnder(this.mouse.x, this.mouse.y); this.hoverMine = this.hover || this.hoverPort ? -1 : this.mineUnder(this.mouse.x, this.mouse.y) }
    if (this.hero) this.hover = this.hoverPort = null
    this.ground3d(dt)
    this.view.draw(w, this.eye, k, this.paused ? 0 : dt, this.placing?.on ? { b: this.placing, ok: !this.placing.why, plan: this.sites.planning(this.placing) } : null)
    this.paint(k, dt)
    if (this.view.frames % 20 === 0) this.voices()
  }
  /** the Temple's door, altar and veil, as the one in hand meets them; the last level it rose to */
  readonly temple = new TempleHand(this); raised: { level: number; at: number } | null = null; private struck = -1e9
  /** the DEV panel is up (F10) */
  dev = false
  readonly signs = new Signs(this)
  private peeping = false; private drawnByHand = false
  /** where his eyes are and how far back the camera hangs: on foot, in the saddle, in the air, aboard */
  private whose(u: Unit, k: number): Who {
    const w = this.world, B = this.view.beasts, at = { x: u.px + (u.x - u.px) * k, y: u.py + (u.y - u.py) * k, z: u.pz + (u.z - u.pz) * k }
    if (u.fly) return { ...at, arm: 8.5 + 4 * B.spread(u.id), free: true, eyes: 1.69, ahead: this.first ? 0.54 : 0, nod: -0.115 * B.pressed(u.id) }
    if (u.r.siege) return { ...at, arm: 9.5, up: 1.2 }
    // (in the Temple the camera keeps close to him, and stops at the masonry)
    if (!u.on && !u.rider) { const t = w.temples.at(u.x, u.y); if (t && Math.abs(t.x) < 10.8 && t.z > -13.5 && t.z < 10.9 && at.z - t.b.z < 11.2) return { ...at, jump: u.jump, arm: 2.7 } }
    if (!u.on) return { ...at, jump: u.jump + (u.rider ? this.view.ships.lift(w, u) : 0) }
    const s = B.seat(u.on), m = w.unit(u.on), lion = m?.kind === 'lion', c = Math.cos(u.yaw), n = Math.sin(u.yaw)
    if (s) { at.x += s.x * c + s.y * n; at.y += s.x * n - s.y * c }
    return { ...at, jump: u.jump, up: (s?.z ?? 1.2) - HIP * (u.r.hero ? 1.12 : 1), arm: lion ? 8.5 + 4 * B.spread(u.on) : 6.5, free: true, nod: lion ? -0.115 * B.pressed(u.on) : 0 }
  }
  private steer(dt: number) {
    const q = this.keys, m = this.mouse, W = innerWidth, H = innerHeight, v = (this.eye.dist * 0.75 + 10) * dt * (q.has('ShiftLeft') ? 1.8 : 1)
    let x = +q.has('KeyD') + +q.has('ArrowRight') - +this.held('KeyA') - +q.has('ArrowLeft'), y = +q.has('KeyW') + +q.has('ArrowUp') - +this.held('KeyS') - +q.has('ArrowDown')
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
        case 'stuck': if (see(e.x, e.y)) fx.stick(e.x, e.y, e.z, e.yaw, e.pitch, e.team); break
        case 'arrowWood': if (see(e.x, e.y)) { S.at('arrowWood', e.x, e.y, 0.35); fx.chips(e.x, e.z, -e.y, 2, [0.5, 0.4, 0.3], 1.4, 0.07) } break
        case 'catapult': S.at('catapult', e.x, e.y, 0.75); S.at('arrowFly', e.x, e.y, 0.5); break
        case 'boom': if (see(e.x, e.y)) { S.at('hitBuilding', e.x, e.y, 0.95); S.at('catapult', e.x, e.y, 0.6); fx.boom(e.x, e.z, -e.y); if (Math.hypot(e.x - this.eye.x, e.y - this.eye.y) < this.eye.span * .52) this.eye.shake = Math.max(this.eye.shake, this.hero ? .76 : .3) } break
        case 'death': if (see(e.x, e.y)) { S.at('death', e.x, e.y, 0.55); fx.dust(e.x, e.z + 0.1, -e.y, 3, 0.6) } break
        case 'collapse': if (see(e.x, e.y)) { S.at('collapse', e.x, e.y, 1); fx.collapse(e.x, e.z, -e.y, 7) } break
        case 'hammer': S.at('hammer', e.x, e.y, 0.4); break
        case 'pay': if (e.team === this.team) this.pops.push({ x: e.x, y: e.y, z: e.z, t: 0, text: `+${e.gold || e.food}`, gold: e.gold > 0 }); break
        case 'removedTree': changed = true; break
        case 'timber': this.view.scenery.topple(e.id, e.yaw!); if (see(e.x, e.y)) S.at('collapse', e.x, e.y, 0.22); break
        case 'rockfall': this.view.scenery.clearRock(e.id); if (see(e.x, e.y)) { S.at('collapse', e.x, e.y, 0.4); fx.collapse(e.x, e.z, -e.y, 2.2) } break
        case 'turned': changed = true; if (e.b.kind === 'mine') this.view.scenery.turnMine(e.b); break
        case 'barred': if (e.team === this.team && this.hero && e.id === this.led) this.temple.barred(); break
        case 'sky': this.view.shift = e.n[0]; this.view.hour = e.n[1] < 0 ? null : e.n[1]; this.view.rate = e.n[2]; break
        case 'placed': changed = true; { const q = this.wanted; if (q && e.team === this.team && e.b.kind === q.kind && Math.hypot(e.b.x - q.x, e.b.y - q.y) < 0.6) { this.wanted = null; if (!this.sel.length) this.bld = e.b } } break
        case 'removed': changed = true; if (see(e.b.cx, e.b.cy)) { fx.fall(e.b); this.view.scenery.fields.fell(w, e.b.id) } break
        case 'built': changed = true; if (e.team === this.team) { this.note(`${e.b.name} finished`, 19, false, { x: e.b.cx, y: e.b.cy }); S.play('built', 0.7) } break
        case 'levelled': if (e.team === this.team && e.b.kind === 'castle') { this.raised = { level: e.b.level, at: performance.now() }; if (e.b.level === 3 && w.heroes[e.team]) this.note(`Jonathan can join you: ${TROOPS.jonathan.gold} gold, ${TROOPS.jonathan.food} food at the Temple`, 30, false, { x: e.b.cx, y: e.b.cy }) }
          if (e.team === this.team) { this.note(`${e.b.name} is now level ${e.b.level}`, 29, false, { x: e.b.cx, y: e.b.cy }); S.play('built', 0.7) } break
        case 'lostBuilding': if (e.team === this.team) this.note(`Your ${e.b.name} has been destroyed`, 18, true, { x: e.b.cx, y: e.b.cy }); else this.note(`The enemy's ${e.b.name} is destroyed`, 16, false, { x: e.b.cx, y: e.b.cy }); break
        case 'trained': if (e.team === this.team) { S.play('ready', 0.35); if (TROOPS[e.kind].hero || e.kind === 'spy' || e.kind === 'builder' || e.kind === 'catapult' || e.kind === 'horse') this.note(`${TROOPS[e.kind].name} is ready`, 26, false, { x: e.u.x, y: e.u.y }) } break
        // (troops only when it happens out of view, and not at every blow)
        case 'attacked': if (e.team === this.team && (e.b || (Math.hypot(e.x - this.eye.focus.x, e.y + this.eye.focus.z) > 30 && performance.now() - this.struck > 15000))) { if (!e.b) this.struck = performance.now(); this.note(e.what, 17, true, { x: e.x, y: e.y }); S.play('alert', 0.6); this.ping(e.x, e.y, [1, 0.25, 0.15]) } break
        case 'fallen': if (e.team === this.team) this.note(e.kind === 'king' ? `King David has fallen! He will rise again at the Temple in ${RULES.respawn} s` : `Jonathan has fallen! He will return to the Temple in ${RULES.respawn} s`, 18, true); else this.note(`The enemy's ${e.kind === 'king' ? 'king' : 'Jonathan'} has fallen`, 16); break
        case 'risen': if (e.team === this.team) { this.note(`${TROOPS[e.kind].name} is back at the Temple`, 30); S.play('ready', 0.6) } break
        case 'note': if (e.team === this.team) { this.note(e.text, e.bad ? 31 : 26, e.bad, e.x !== undefined ? { x: e.x, y: e.y! } : undefined); S.play(e.bad ? 'error' : 'click', 0.4) } break
        case 'cannon': S.at('cannon', e.x, e.y, 0.9, 0.95); if (see(e.x, e.y)) fx.cannon(e.x, e.z, -e.y, e.yaw!); if (Math.hypot(e.x - this.eye.x, e.y - this.eye.y) < 22) this.eye.shake = Math.max(this.eye.shake, this.hero ? 0.5 : 0.16); break
        case 'ball': if (see(e.x, e.y)) { if (e.kind === 'water') { fx.splash(e.x, e.z, -e.y); S.at('arrowGround', e.x, e.y, 0.5) } else { S.at('hitBuilding', e.x, e.y, 0.8); fx.chips(e.x, e.z + 0.4, -e.y, e.kind === 'wood' ? 14 : 10, e.kind === 'wood' ? [0.5, 0.36, 0.22] : [0.46, 0.38, 0.27], 4.2, 0.17); fx.dust(e.x, e.z + 0.3, -e.y, 5, 1.2) } } break
        case 'sunk': if (see(e.x, e.y) || e.team === this.team) { S.at('collapse', e.x, e.y, 1, 0.8); fx.collapse(e.x, 1.5, -e.y, 7); for (let i = 0; i < 5; i++) fx.splash(e.x + (Math.random() - 0.5) * 14, 0, -e.y + (Math.random() - 0.5) * 14, 1.5) } if (e.team !== this.team && see(e.x, e.y)) this.note('Enemy ship sunk', 16, false, { x: e.x, y: e.y }); break
        case 'docked': if (e.team === this.team) S.at('place', e.x, e.y, 0.5); break
        case 'launched': if (e.team === this.team) { S.play('built', 0.7); this.lastAlert = { x: e.x, y: e.y } } fx.splash(e.x, 0, -e.y, 1.6); break
        case 'boarded': if (e.team === this.team) { this.note('Enemies are aboard your ship!', 17, true, { x: e.x, y: e.y }); S.play('alert', 0.6) } break
        case 'captured': if (see(e.x, e.y)) S.at('ready', e.x, e.y, 0.8); break
        case 'beast': this.beast(e, see(e.x, e.y)); break
        case 'wave': if (e.team !== this.team && w.time > 20) this.note('An enemy army is on the march', 20, true); break
        case 'over': if (!this.ended) { this.ended = true; const won = e.winner === this.sides.home; if (this.hero) this.heroMode(false); S.play(won ? 'victory' : 'defeat', 0.9); setTimeout(() => this.onOver(won), 1600) } break
      }
    }
    w.events.length = 0
    if (changed) this.view.changed(w)
    // feet
    if (w.tick % 7 === 0 && this.eye.span < 80) { const f = this.eye.focus; let n = 0, m = 0; for (const u of w.around(f.x, -f.z, this.eye.span * 0.7)) { if (Math.hypot(u.vx, u.vy) < 1.5) continue; m++; if (n < 2 && (u.id + w.tick) % 5 === 0) { n++; S.at('step', u.x, u.y, 0.16) } if (u.running && Math.random() < 0.12) this.view.fx.dust(u.x, u.z + 0.05, -u.y, 1, 0.34, [0.6, 0.55, 0.4], 0.2, 0.2) } this.marching = m }
  }
  /** the lion's voice, wings and paws, and the saddle's */
  private beast(e: Extract<Event, { e: 'beast' }>, seen: boolean) {
    const S = this.sound, own = e.team === this.team, fx = this.view.fx
    if (e.what === 'land') {
      this.view.beasts.landed(e.id, e.drop ?? 0)
      if (!seen) return
      const v = Math.min(1, Math.sqrt(((e.drop ?? 0) * 100) / 2400))
      S.at('thud', e.x, e.y, 0.2 + 0.68 * v, 1.09 - 0.25 * v); if ((e.drop ?? 0) > 1.1) S.at('sand', e.x, e.y, 0.14 + 0.67 * v)
      fx.dust(e.x, e.z + 0.1, -e.y, Math.round(2 + 8 * v), 0.5 + 0.6 * v, [0.62, 0.55, 0.4], 0.5, 1.6)
      if (this.hero && Math.hypot(e.x - this.eye.x, e.y - this.eye.y) < 6) this.eye.shake = Math.max(this.eye.shake, 0.55 * v)
      return
    }
    if (e.what === 'ready') { if (own) { S.play('summon', 0.65); this.ping(e.x, e.y, [1, 0.8, 0.35]) } return }
    if (e.what === 'death') { if (seen || own) S.at('lionDeath', e.x, e.y, 0.76); return }
    if (e.what === 'mount' && own && this.hero && e.id === this.led) this.note(e.kind === 'lion' ? 'Lion of Judah   |   Space jumps, hold to flap. Shift dives, release to pull up. Left click pounces. Shift dismounts. Shift or Z remounts.' : 'Chestnut Horse   |   Space jumps. Shift dismounts. Shift or Z remounts.', 26)
    else if (e.what === 'mount' && own && this.sel.length === 1 && this.sel[0].id === e.id) this.note(`${TROOPS[e.kind!].name}   |   Mounted. Press Z to dismount.`, 26)
    if (!seen) return
    const [n, v] = ({ mount: ['mount', 0.6], dismount: ['dismount', 0.55], pounce: ['growl', 0.42], flap: ['flap', 0.53], growl: ['growl', 0.28], growlB: ['growlB', 0.28], summon: ['summon', 0.65] } as const)[e.what]
    S.at(n, e.x, e.y, v)
  }
  private voices() {
    const e = this.eye, m = this.world.map, x = e.focus.x, y = -e.focus.z, near = Math.min(1, 70 / e.span)
    let sea = 0, riv = 0
    for (let i = 0; i < 12; i++) { const a = (i / 12) * 6.283, r = i & 1 ? 14 : 38, W = m.water(x + Math.cos(a) * r, y + Math.sin(a) * r); if (W > -50) { if (W < 0.2) sea += 1 / 6; else riv += 1 / 5 } }
    this.sound.level('coast', Math.min(1, sea) * 0.55 * near); this.sound.level('river', Math.min(1, riv) * 0.6 * near)
    this.sound.level('wind', Math.min(0.5, e.span / 500 + Math.max(0, m.stand(x, y) - 30) / 250)); const day = this.view.day.light; this.sound.level('ambient', 0.45 * day * Math.min(1, 160 / e.span)); this.sound.level('night', 0.4 * (1 - day) * Math.min(1, 160 / e.span)); this.sound.level('march', Math.min(0.5, this.marching / 40) * near)
    // a hull's timbers and wash, a catapult's wheels: the loudest near by
    let boat = 0, roll = 0
    const near1 = (x1: number, y1: number, R: number) => Math.max(0, 1 - Math.hypot(x1 - x, y1 - y) / R) * near
    for (const s of this.world.ships) if (!s.dead && (s.team === this.team || this.world.spots1(this.team, s.x, s.y))) boat = Math.max(boat, near1(s.x, s.y, 70) * (0.25 + 0.55 * Math.min(1, Math.abs(s.speed) / s.plan.cruise)))
    for (const u of this.world.units) if (u.r.siege && !u.dead && Math.hypot(u.vx, u.vy) > 0.3) roll = Math.max(roll, near1(u.x, u.y, 45) * 0.6)
    this.sound.level('boat', boat); this.sound.level('roll', roll)
    if (Math.random() < 0.05 * day && this.world.over < 0) this.sound.play('birds', 0.12, 1, Math.random() * 1.6 - 0.8)
  }

  private ground3d(dt: number) {
    const M = this.marks, w = this.world
    M.clear()
    // the ground under a building to be: every plate that will not do is red; two rows round it fainter
    if (this.placing?.on) for (const q of this.placing.plates) M.plate(q.x, q.y, q.z + 0.03, 1, q.foot ? (q.ok ? [0.35, 1, 0.45] : [1, 0.25, 0.18]) : q.ok ? [0.95, 0.97, 0.9] : [1, 0.25, 0.18], q.foot ? (q.ok ? (this.placing.why ? 0.24 : 0.32) : 0.62) : q.ok ? 0.13 : 0.32)
    if (this.sites.pointed) { const p = this.sites.pointed; M.ring(p.k.x, p.k.y, p.z + 0.05, p.r, [1, 0.8, 0.3], 0.9, 0, 0.16) }
    for (const u of this.sel) M.ring(u.x, u.y, u.z + u.jump * 0, (u.on ? MOUNT.radius * 1.5 : u.r.r) * 1.55, u.platoon ? hex(GROUPS[u.platoon]) : [0.5, 0.95, 0.42])
    if (this.hover && 'r' in this.hover && !this.sel.includes(this.hover) && !this.hover.dead) M.ring(this.hover.x, this.hover.y, this.hover.z, this.hover.r.r * 1.6, this.hover.team !== this.team ? [1, 0.35, 0.25] : [0.95, 0.92, 0.8], 0.6)
    for (const u of this.sel) { const t = u.order.t === 'attack' ? w.unit(u.order.id) : null; if (t && w.sees(this.team, t)) M.ring(t.x, t.y, t.z, t.r.r * 1.7, [1, 0.3, 0.2], 0.8, 1) }
    // whom they guard, whom they follow, and the ground they shoot at
    const wards = new Set<number>(), aims = new Set<string>()
    for (const u of this.sel) {
      const g = w.command.guarding(u) || w.command.following(u)
      if (g && !wards.has(g)) { wards.add(g); const b = w.building(g), v = w.unit(g); if (b) M.ring(b.cx, b.cy, b.z, Math.max(BUILDINGS[b.kind].w[1], BUILDINGS[b.kind].d[1]) * 1.25, [0.45, 0.7, 1], 0.55, 1, 0.018); else if (v) M.ring(v.x, v.y, v.z, v.r.r * 2.2, [0.45, 0.7, 1], 0.7, 1) }
      if (u.aimAt) { const k = `${Math.round(u.aimAt.x)},${Math.round(u.aimAt.y)}`; if (!aims.has(k)) { aims.add(k); M.ring(u.aimAt.x, u.aimAt.y, w.map.stand(u.aimAt.x, u.aimAt.y), u.r.siege ? 3.75 : 1.4, [1, 0.55, 0.2], 0.8, 1, 0.12) } }
    }
    if (!this.hero) for (const b of w.buildings) if (b.aim && b.team === this.team) M.ring(b.aim.x, b.aim.y, w.map.stand(b.aim.x, b.aim.y), b.kind === 'cattower' ? 6 : 2, [1, 0.55, 0.2], b === this.bld ? 0.9 : 0.5, 1, 0.08)
    if (this.foe) M.ring(this.foe.x, this.foe.y, this.foe.z, this.foe.r.r * 1.6, [1, 0.35, 0.25], 0.95)
    if (this.hero) { const k = this.lead, m = k && this.mountNear(k); if (m) M.ring(m.x, m.y, m.z, MOUNT.radius * 2.2, [0.95, 0.8, 0.35], 0.8, 1) }
    // where each will stand, while a facing is drawn with the right button
    if (this.drag && this.sel.length && Math.hypot(this.mouse.x - this.drag.x, this.mouse.y - this.drag.y) > 26) { const g = this.ground(this.mouse.x, this.mouse.y); if (g) for (const s of w.spots(this.sel, this.drag.gx, this.drag.gy, Math.atan2(g.y - this.drag.gy, g.x - this.drag.gx), this.shape())) M.ring(s.x, s.y, w.map.stand(s.x, s.y), s.u.r.r * 1.3, [0.6, 1, 0.6], 0.8, 0, 0.3) }
    for (let i = this.pings.length - 1; i >= 0; i--) { const p = this.pings[i]; p.t += dt / 0.7; if (p.t >= 1) { this.pings.splice(i, 1); continue } const z = w.map.stand(p.x, p.y); M.ring(p.x, p.y, z, 1.5 - 1.15 * Math.sqrt(p.t), p.c, 1 - 0.6 * p.t, 0, 0.14); M.ring(p.x, p.y, z, 0.22, p.c, 1 - 0.6 * p.t, 0, 0.5) }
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
    this.plans.ground(g, P)
    let low = null as { x: number; y: number } | null
    const lower = (p: { x: number; y: number }) => { if (!low || p.y > low.y) low = { x: p.x, y: p.y } }
    const loop = (cx: number, cy: number, R: number, c: string, dash = [9, 7]) => { low = null; g.strokeStyle = c; g.lineWidth = 1.6; g.setLineDash(dash); g.beginPath(); let on = false; for (let i = 0; i <= 72; i++) { const a = (i / 72) * 6.2832, x = cx + Math.cos(a) * R, y = cy + Math.sin(a) * R, p = P(x, y, Math.max(0, w.map.stand(x, y)) + 0.3); if (p.z > 1) { on = false; continue } lower(p); if (on) g.lineTo(p.x, p.y); else g.moveTo(p.x, p.y); on = true } g.stroke(); g.setLineDash([]) }
    /** a line at one distance from a building's walls: straight sides, round corners */
    const walls = (b: { kind: BuildingKind; x: number; y: number; yaw: number }, R: number, col: string, dash = [9, 7]) => {
      const B = BUILDINGS[b.kind], c = Math.cos(b.yaw), s = Math.sin(b.yaw); low = null; g.strokeStyle = col; g.lineWidth = 1.6; g.setLineDash(dash); g.beginPath(); let on = false
      const pts: [number, number][] = []; for (const [x, z, a0] of [[B.w[1], B.d[1], 0], [B.w[0], B.d[1], 1], [B.w[0], B.d[0], 2], [B.w[1], B.d[0], 3]]) for (let i = 0; i <= 12; i++) { const a = (a0 + i / 12) * Math.PI / 2; pts.push([x + Math.cos(a) * R, z + Math.sin(a) * R]) }
      const all: [number, number][] = []; pts.forEach((p, i) => { const q = pts[(i + 1) % pts.length], n = Math.max(1, Math.ceil(Math.hypot(q[0] - p[0], q[1] - p[1]) / 3)); for (let j = 0; j < n; j++) all.push([p[0] + (q[0] - p[0]) * j / n, p[1] + (q[1] - p[1]) * j / n]) }); all.push(all[0])
      for (const [lx, lz] of all) { const x = b.x + lx * c + lz * s, y = b.y + lx * s - lz * c, p = P(x, y, Math.max(0, w.map.stand(x, y)) + 0.3); if (p.z > 1) { on = false; continue } lower(p); if (on) g.lineTo(p.x, p.y); else g.moveTo(p.x, p.y); on = true }
      g.stroke(); g.setLineDash([])
    }
    const bar = (x: number, y: number, wd: number, f: number, c: string, hh = 4) => { g.fillStyle = 'rgba(10,11,8,.78)'; g.fillRect(x - wd / 2 - 1, y - 1, wd + 2, hh + 2); g.fillStyle = c; g.fillRect(x - wd / 2, y, Math.max(0, wd * f), hh) }
    const B: Brush = { g, P, bar, shade }, pl = this.placing
    if (pl?.on) {
      // (a tower's reach goes from its walls, the catapult tower's from its middle)
      const L = BUILDINGS[pl.kind].levels[0], col = pl.why ? 'rgba(255,77,64,.8)' : 'rgba(240,190,90,.8)'
      if (L.range) { if (pl.kind === 'cattower') loop(pl.x, pl.y, L.range, col, []); else walls(pl, L.range, col, []); this.signs.reach(B, low, L.range, !pl.why); if (w.fog) this.towerEye(g, P, pl, L.range) }
      // near its walls the castle's own workers build
      const C = this.realm.castle; if (C && pl.kind !== 'mine') { walls(C, RULES.zone, `rgba(255,216,120,${pl.zone ? 0.9 : 0.6})`); this.signs.zone(B, low) } }
    const b0 = this.bld
    if (b0 && b0.team === this.team) {
      const L = w.level(b0); if (L.range && b0.done) { if (b0.kind === 'castle') walls(b0, L.range, 'rgba(240,190,90,.55)'); else loop(b0.cx, b0.cy, L.range, 'rgba(240,190,90,.55)'); if (b0.kind === 'cattower') loop(b0.cx, b0.cy, RULES.catMin, 'rgba(240,120,90,.4)') }
      if (b0.rally) { const a = P(b0.hx, b0.hy, w.map.stand(b0.hx, b0.hy) + 0.3), ax = a.x, ay = a.y, az = a.z, q = P(b0.rally.x, b0.rally.y, w.map.stand(b0.rally.x, b0.rally.y) + 0.3); if (az < 1 && q.z < 1) { g.strokeStyle = 'rgba(245,200,100,.85)'; g.lineWidth = 2; g.setLineDash([2, 7]); g.beginPath(); g.moveTo(ax, ay); g.lineTo(q.x, q.y); g.stroke(); g.setLineDash([]); g.fillStyle = '#f0b440'; g.fillRect(q.x - 1, q.y - 22, 2, 22); g.beginPath(); g.moveTo(q.x + 1, q.y - 22); g.lineTo(q.x + 14, q.y - 17); g.lineTo(q.x + 1, q.y - 12); g.fill() } }
    }
    if (b0) { const R = BUILDINGS[b0.kind], c = Math.cos(b0.yaw), s = Math.sin(b0.yaw); if (b0.kind !== 'mine') { g.strokeStyle = b0.team !== this.team ? 'rgba(255,110,80,.9)' : 'rgba(140,235,120,.9)'; g.lineWidth = 2; g.beginPath(); let ok = true; for (const [lx, lz] of [[R.w[0], R.d[0]], [R.w[1], R.d[0]], [R.w[1], R.d[1]], [R.w[0], R.d[1]]]) { const p = P(b0.x + lx * c + lz * s, b0.y + lx * s - lz * c, b0.z + 0.15); if (p.z > 1) ok = false; g.lineTo(p.x, p.y) } g.closePath(); if (ok) g.stroke() } }
    // the glass at the Spy's eye: a round of brass, black outside, gold ticks
    if (this.eye.glass > 0) {
      const q = this.eye.glass, R = H * 0.468 + (Math.hypot(W, H) * 0.56 - H * 0.468) * (1 - q), X = W / 2, Y = H / 2
      g.fillStyle = `rgba(4,4,5,${Math.min(1, q * 1.6)})`; g.beginPath(); g.rect(0, 0, W, H); g.moveTo(X + R, Y); g.arc(X, Y, R, 0, 6.2832, true); g.closePath(); g.fill()
      const b = g.createRadialGradient(X, Y, R * 0.97, X, Y, R * 1.06); b.addColorStop(0, '#2c1d0a'); b.addColorStop(0.3, '#b98a3a'); b.addColorStop(0.55, '#f0cd7e'); b.addColorStop(0.8, '#7d5820'); b.addColorStop(1, '#1b1208')
      g.strokeStyle = b; g.lineWidth = R * 0.075; g.beginPath(); g.arc(X, Y, R * 1.015, 0, 7); g.stroke()
      const v = g.createRadialGradient(X, Y, R * 0.7, X, Y, R); v.addColorStop(0, 'rgba(0,0,0,0)'); v.addColorStop(1, 'rgba(0,0,0,.55)'); g.fillStyle = v; g.beginPath(); g.arc(X, Y, R, 0, 7); g.fill()
      if (q > 0.8) { g.strokeStyle = 'rgba(240,205,126,.75)'; g.lineWidth = 1.5; g.beginPath(); for (let i = -8; i <= 8; i++) { const l = i % 4 ? 5 : 10; if (!i) continue; g.moveTo(X + i * R * 0.1, Y - l); g.lineTo(X + i * R * 0.1, Y + l); g.moveTo(X - l, Y + i * R * 0.1); g.lineTo(X + l, Y + i * R * 0.1) } g.stroke() }
    }
    // health
    const big = this.eye.span
    this.plans.heads(g, P, k)
    for (const u of w.units) if (u.kind === 'king' && !u.dead && big > 70 && !(u.team === this.team && this.plans.tagged(u)) && (u.team === this.team || w.sees(this.team, u))) { const p = P(u.x, u.y, u.z + u.jump + (u.on ? 4.3 : 3)); if (p.z < 1) { g.fillStyle = u.team !== this.team ? '#e4553c' : '#f0b440'; g.beginPath(); g.moveTo(p.x - 8, p.y - 4); g.lineTo(p.x - 8, p.y - 12); g.lineTo(p.x - 4, p.y - 8); g.lineTo(p.x, p.y - 14); g.lineTo(p.x + 4, p.y - 8); g.lineTo(p.x + 8, p.y - 12); g.lineTo(p.x + 8, p.y - 4); g.fill(); g.strokeStyle = 'rgba(0,0,0,.7)'; g.lineWidth = 1; g.stroke() } }
    g.textAlign = 'center'; g.font = '700 12px Roboto'
    for (const b of houses(w)) {
      const f = b.hp / w.maxHp(b), show = b === b0 || b === this.hover || w.time - b.hurtAt < 6 || !b.done || (b.team === this.team && (b.mending || b.up > 0 || b.queue.length > 0))
      if (!show || (b.team !== this.team && !w.sight[this.team][w.seeCell(b.cx, b.cy)] && b !== b0)) continue
      const p = P(b.cx, b.cy, b.z + BUILDINGS[b.kind].h + (b.done ? 1.2 : -BUILDINGS[b.kind].h * (1 - b.built) * 0.7 + 2)); if (p.z > 1) continue
      let y = p.y
      if (b.done || w.time - b.hurtAt < 6) { bar(p.x, y, 66, f, b.team !== this.team ? '#e4553c' : f > 0.5 ? '#7fd04e' : '#e9bb3d', 5); y -= 10 }
      if (b.done && b.corners.length && (b === b0 || b === this.hover || w.time - b.hurtAt < 6)) b.corners.forEach((c, i) => { const q = w.cornerAt(b, i), a = P(q.x, q.y, b.z + 9.4); if (a.z < 1) bar(a.x, a.y, 26, c.down ? 0 : c.hp / w.cornerMax(b), c.paid ? '#6fb2ea' : b.team !== this.team ? '#e4553c' : '#7fd04e', 3) })
      if (!b.done) { const [t, c] = this.signs.site(b); bar(p.x, y, 66, b.built, b.team !== this.team ? '#f2664d' : '#f0b440', 5); shade(g, t, p.x, y - 5, c) } else if (b.team === this.team && b.mending && b.hp < w.maxHp(b)) shade(g, 'repairing', p.x, y - 1); else if (b.team === this.team && b.up > 0) { bar(p.x, y, 66, b.up, '#6fb2ea', 5); shade(g, `Level ${b.level + 1}`, p.x, y - 5, '#cfe6fb') } else if (b.team === this.team && b.queue.length) bar(p.x, y, 50, b.train, '#f0b440', 4)
    }
    if (big < 330) this.signs.paint(B)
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
    if (this.box && Math.hypot(this.mouse.x - this.box.x, this.mouse.y - this.box.y) >= 8) { const x = Math.min(this.box.x, this.mouse.x), y = Math.min(this.box.y, this.mouse.y), a = Math.abs(this.box.x - this.mouse.x), b = Math.abs(this.box.y - this.mouse.y); g.fillStyle = 'rgba(140,235,120,.1)'; g.fillRect(x, y, a, b); g.strokeStyle = 'rgba(160,240,140,.9)'; g.lineWidth = 1.5; g.strokeRect(x + 0.5, y + 0.5, a, b) }
    if (this.drag && this.sel.length && Math.hypot(this.mouse.x - this.drag.x, this.mouse.y - this.drag.y) > 26) { const p = P(this.drag.gx, this.drag.gy, w.map.stand(this.drag.gx, this.drag.gy)); g.strokeStyle = 'rgba(170,240,150,.9)'; g.lineWidth = 2; g.beginPath(); g.moveTo(p.x, p.y); g.lineTo(this.mouse.x, this.mouse.y); g.stroke() }
  }
}
const hex = (c: string): [number, number, number] => [parseInt(c.slice(1, 3), 16) / 255, parseInt(c.slice(3, 5), 16) / 255, parseInt(c.slice(5, 7), 16) / 255]
function shade(g: CanvasRenderingContext2D, t: string, x: number, y: number, c = '#f5e2b4') { g.lineWidth = 3; g.strokeStyle = 'rgba(0,0,0,.75)'; g.lineJoin = 'round'; g.strokeText(t, x, y); g.fillStyle = c; g.fillText(t, x, y) }
const spotOf = (t: Under) => ('level' in t ? { x: t.cx, y: t.cy } : { x: t.x, y: t.y })
const ids = (us: { id: number }[]) => us.map((u) => u.id)
const r2 = (x: number) => Math.round(x * 100) / 100
