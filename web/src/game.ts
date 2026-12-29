// One battle as the player has it: what is chosen, what the mouse and keys mean, what is drawn over the field.
import * as THREE from 'three'
import type { Assets } from './core/assets.ts'
import type { Sound } from './core/audio.ts'
import { Soundscape } from './core/soundscape.ts'
import { Shuffle } from './core/shuffle.ts'
import { ME } from './core/me.ts'
import { BUILDINGS, GUARD, RULES, TROOPS, type BuildingKind, type Stance, type UnitKind } from './core/rules.ts'
import type { ShipKind } from './core/ships.ts'
import { Eye, type Angle, type Who } from './input/camera.ts'
import { HallCam } from './input/hallcam.ts'
import { Lead } from './input/lead.ts'
import { playable } from './sim/hands.ts'
import { Pad, playPad } from './input/pad.ts'
import { POSTCARD } from './input/postcard.ts'
import { HIP } from './render/troops.ts'
import { Marks } from './render/marks.ts'
import { RULES_AGE, type Kept } from './core/saves.ts'
import { put, take, type Snap } from './net/snapshot.ts'
import { Solo, type Link, type Setup } from './net/link.ts'
import { Orders, sum, type Cmd } from './net/orders.ts'
import type { View } from './render/view.ts'
import { Commander } from './sim/ai.ts'
import type { Harbour, Ship } from './sim/fleet.ts'
import { SHAPES, type Shape } from './sim/command.ts'
import { dummiesOf } from './sim/dummies.ts'
import { LOOKOUT } from './sim/line.ts'
import { MOUNT } from './sim/mounts.ts'
import { house, houses, inView, memory } from './render/seen.ts'
import { Plans } from './ui/plans.ts'
import { drawAim } from './ui/aim.ts'
import { healthBar } from './ui/bars.ts'
import { FOES, NOT, REACH, reachRing, sightRing } from './ui/rings.ts'
import { Helm } from './helm.ts'
import { I, clock } from './ui/dom.ts'
import { Sides } from './sides.ts'
import { Signs, type Brush } from './signs.ts'
import { towerSight } from './ui/towersight.ts'
import { TempleHand } from './templehand.ts'
import { Sites, type Placing } from './sites.ts'
import { SCALE, isMac, notches, slid } from './input/wheel.ts'
import { DT, World, hopOf, type Event, type Building, type Unit } from './sim/world.ts'

export const GROUPS = ['', '#f0b440', '#4fd3e6', '#e268d8', '#ef7a3a', '#e9e6dc', '#9d86f2']
export interface Settings { quality: 'low' | 'medium' | 'high'; master: number; sfx: number; ambience: number; music: number; musicSelect: boolean; song: number; edge: boolean; scale: number;
  /** the player's own scale of the panels (scale: that times the window's), and Graphics: Smart, or a fixed tier */
  size: number; gfx: 'smart' | 'low' | 'medium' | 'high'; bars: boolean; night: boolean; lens: 'wide' | 'medium'; angle: Angle; look: number; invert: number; /** what two fingers on a trackpad, or on a mouse with a smooth top, do from above */ slide: 'zoom' | 'move'
  /** the share of the picture's points a fixed tier draws (Smart has its own) */
  share: number
  /** frames drawn a second at most, 0: as the screen shows */
  frames: number }
type Mode = 'attack' | 'patrol' | 'guard' | 'unload' | 'retreat' | 'ground' | null
/** how an order is given: after the last one, at the ground itself, at a walk */
interface How { add?: boolean; spot?: boolean; walk?: boolean }
type Under = Unit | Building | Ship
export interface Note { text: string; bad: boolean; at: number; x?: number; y?: number; icon: number }

/** how far a landing of the Lion bows the view behind it, for each centimetre it goes down (UVLLion::CameraPitch: 0.115 of a degree, most of it eased away again) */
const NOD = 0.08 * Math.PI / 180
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
  readonly helm = new Helm(this)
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
  /** a list over a panel is open: puts it away and says so */
  closeList: () => boolean = () => false
  /** the points of a patrol being laid */
  draft: [number, number][] = []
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
  /** the one in the player's hand */
  readonly led = new Lead(this)
  readonly pad = new Pad()
  get first() { return this.eye.first }
  get cmd() { return this.led.cmd }
  paused = false
  /** a menu lies over it: keys and the screen's edge are not for the battle, which may run on between players */
  shut = false
  private hoverCache = { matrix: new THREE.Matrix4(), fov: 0, x: 0, y: 0, frame: -10 }
  hover: Under | null = null
  /** the pointer is on this archer of the tower under it */
  post = -1; private hoverPost = -1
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
  private lastClick = { t: 0, kind: '' }; private lastHit = 0
  private lastGroup = { t: 0, n: 0 }
  private pings: { x: number; y: number; t: number; c: [number, number, number] }[] = []
  flash = { gold: 0, food: 0, pop: 0 }; paid = { gold: 0, food: 0 }
  /** the unit whose row in a list lies under the pointer: marked in the field */
  marked: Unit | null = null
  private pops: { x: number; y: number; z: number; t: number; text: string; gold: boolean }[] = []
  private wanted: { kind: BuildingKind; x: number; y: number } | null = null
  /** the room has not given the next turn yet: since when */
  stalled = 0
  speed = 1
  private off: (() => void)[] = []
  readonly v = new THREE.Vector3()
  private _ray = new THREE.Raycaster()
  private _ndc2 = new THREE.Vector2()
  private _box = new THREE.Box3()
  private _hit = new THREE.Vector3()
  private _lray = new THREE.Ray()
  private ended = false
  private lastAlert: { x: number; y: number } | null = null
  private shuffle = new Shuffle()
  private scape0: Soundscape | null = null
  private get scape() { return (this.scape0 ??= new Soundscape(this.world.map)) }
  private legs = 0                          // points laid of the patrol under way

  /** a kept battle that is being run again: what to put back when it is there, and how far it is */
  back: Kept | null = null
  get backAt() { const l = this.link; return this.back ? 1 - l.behind / Math.max(1, this.back.steps) : 1 }
  onBack: (same: boolean) => void = () => {}
  /** its state was put back as it was; else it is run again from its beginning */
  private there = false

  constructor(a: Assets, view: View, sound: Sound, set: Settings, over: HTMLCanvasElement, link: Link, setup: Setup, back: Kept | null = null, state: Snap | null = null, sent = 0) {
    this.back = back; this.there = !!state
    this.view = view; this.sound = sound; this.set = set
    view.scenery.felling.thud = (x, y) => { if (this.world.sight[this.team][this.world.seeCell(x, y)] === 1) this.sound.at('collapse', x, y, 0.22, 1, 50) }
    this.link = link; this.setup = setup; this.team = ME.team = setup.players.find((p) => p.id === setup.you)?.side ?? 0
    this.world = new World(a.map, { difficulty: setup.difficulty, seed: setup.seed, trees: view.scenery.trees, crowns: view.scenery.crowns, fells: view.scenery.fells, mode: setup.mode, fog: setup.fog, heroes: setup.heroes ?? [setup.players.some((p) => p.side === 0), setup.players.some((p) => p.side === 1)] }); this.orders = new Orders(this.world)
    this.orders.dev = !link.online || (!!setup.mode && setup.mode !== 'normal'); if (link.online) this.orders.host = setup.players.find((p) => p.host)?.id ?? -2
    // (a side with no players is led by the commander)
    this.ais = [0, 1].filter((t) => !setup.players.some((p) => p.side === t)).map((t) => new Commander(this.world, t))
    this.eye = new Eye(a.map); this.marks = (view.marks ??= new Marks(view.scene, a.map))
    this.over2d = over.getContext('2d')!; this.plans = new Plans(this); this.sites = new Sites(this); this.sides = new Sides(this)
    this.eye.roof = (x, y) => { let z = -1; for (const b of this.world.buildings) if (b.kind !== 'mine' && b.known[this.team] && Math.abs(b.cx - x) < 40 && Math.abs(b.cy - y) < 40 && this.world.gapTo(b, x, y) <= 0) z = Math.max(z, b.z + BUILDINGS[b.kind].h * Math.max(0.1, b.built)); return z }
    view.fresh(this.world)
    // (back in a match: the battle as it stands at another player's, but not what he has seen of it)
    if (state && !back) { const { w, o, ais } = this.roots; put(state, { w, o, ais }); if (sum(w) !== sent) throw new Error('the state is not whole'); w.events.length = 0; view.changed(w); const c = this.king ?? this.realm.castle; if (c) this.eye.go('cx' in c ? c.cx : c.x, 'cy' in c ? c.cy : c.y, true); return }
    if (state) { put(state, this.roots, back!.age !== RULES_AGE); if (back!.age === RULES_AGE && sum(this.world) !== back!.sum) throw new Error('the kept state is not whole'); view.changed(this.world); return }
    const k = this.king
    if (k) this.eye.go(k.x, k.y, true)
    // King David and those he starts with are platoon 1: his guard. (On every side led by players, in every player's
    // browser alike, and again when a kept battle is run from its beginning: it is part of the battle)
    for (const u of this.world.units) if (setup.players.some((p) => p.side === u.team) && u.kind !== 'builder' && !u.r.mount && !u.r.siege) u.platoon ||= 1
  }
  get king() { return this.world.units.find((u) => u.team === this.team && u.kind === 'king' && !u.dead) ?? null }
  /** the hero this player leads or could lead: the king, or Jonathan when an ally has the king */
  get lead(): Unit | null { return this.hero ? this.led.unit : this.led.choice() }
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
    this.notes.push({ text, bad, at: t, icon, ...at }); if (this.notes.length > 5) this.notes.shift()
    const k = bad && (/^Not enough gold/.test(text) ? 'gold' : /^Not enough food/.test(text) ? 'food' : /^Housing full/.test(text) ? 'pop' : null); if (k) this.flash[k] = t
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
  /** whom a patrol being laid is for (in the hero's view his platoon was chosen for it: src/input/lead.ts) */
  patrollers(): Unit[] { return this.sel }
  /** a patrol is laid point by point and starts with Enter */
  startPatrol() { const us = this.patrollers(), p = this.draft; this.draft = []; this.mode = null; if (!us.length || !p.length) return; this.do({ c: 'patrol', u: ids(us), p, ...(this.shape(us) ? { s: this.shape(us) } : {}) }); this.sound.play('order', 0.5); }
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
  launch(k: ShipKind) { const no = this.world.fleet.canBuy(this.team, k); if (this.try(no && !/enough/.test(no) ? `No ship bought: ${no.toLowerCase()}` : no)) { this.do({ c: 'launch', k }); this.sound.play('click', 0.6) } }
  mend(s: Ship) { if (this.try(this.world.fleet.canMend(s))) { this.do({ c: 'mend', s: s.id }); this.sound.play('click', 0.6) } }
  /** K, twice: the chosen are let go for good */
  dismiss() {
    if (this.ships.length) { this.helm.dismiss(this.ships); return }
    const us = this.sel.filter((u) => u.kind !== 'king')
    if (!us.length) { if (this.sel.length) this.try('King David cannot be dismissed'); return }
    if (performance.now() > this.sure) { this.sure = performance.now() + 2500; this.note(`Press K again to dismiss ${us.length} ${us.length === 1 ? 'troop' : 'troops'} (no refund)`, 18, true); this.sound.play('click', 0.5); return }
    this.sure = 0; this.do({ c: 'dismiss', u: ids(us) }); this.note(`${us.length} ${us.length === 1 ? 'troop' : 'troops'} dismissed`, 31); this.sound.play('click', 0.5)
  }
  /** X: Builders go to what is hurt; anyone else stops */
  mendOr() { const b = this.sel.filter((u) => u.kind === 'builder'); if (!b.length) { this.stop(); return } this.do({ c: 'repair', u: ids(b) }); this.sound.play('order', 0.45) }
  /** Esc: the chosen Builders' queues go; the job each is on goes on */
  private unqueue() { const b = this.sel.filter((u) => u.kind === 'builder' && u.queue.length); if (!b.length) return false; this.do({ c: 'unqueue', u: ids(b) }); this.note('The Builders\' queued orders are cleared', I.info); this.sound.play('click', 0.4); return true }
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
  train(b: Building, k: UnitKind, n = 1): boolean { if (!this.try(this.world.canTrain(b, k))) return false; this.do({ c: 'train', b: b.id, k, ...(n > 1 ? { n } : {}) }); this.sound.play('click', 0.6); return true }
  auto(b: Building, k: UnitKind) { this.do({ c: 'auto', b: b.id, k }); this.sound.play('click', 0.5) }
  /** T: a finished building a quarter turn, clockwise */
  turn(b: Building) { if (b.team === this.team && this.try(this.world.works.whyNoTurn(b))) { this.do({ c: 'turn', b: b.id }); this.sound.play('place', 0.4) } }
  untrain(b: Building, i: number) { this.do({ c: 'untrain', b: b.id, i }); this.sound.play('click', 0.5) }
  demolish(b: Building) { this.sites.demolish(b) }

  /** a right click, or a click in an order mode */
  act(e: { x: number; y: number }, attack: boolean, o: How = {}) {
    const g = this.ground(e.x, e.y)
    const hit = this.under(e.x, e.y)
    if (this.ships.length) {
      // (Ctrl: galleons fire on a foe's thing there; ships have no fire at the bare ground, and are not sent sailing by it)
      if (o.spot && !(hit && hit.team !== this.team && this.ships.some((s) => s.kind === 'galleon'))) { this.try("Attack ground: ships fire only on a foe's ship, building or troops (galleons)"); return }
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
    this.rally(b, g.x, g.y)
  }
  rally(b: Building, x: number, y: number) { this.do({ c: 'rally', b: b.id, x: r2(x), y: r2(y) }); this.ping(x, y, [0.95, 0.8, 0.35]); this.sound.play('order', 0.45) }
  /** a click on the little map, in an order mode */
  atSpot(x: number, y: number, add: boolean) {
    if (this.mode === 'patrol') { if (this.draft.length < 20) { this.draft.push([r2(x), r2(y)]); this.ping(x, y, [0.72, 0.5, 1]); this.sound.play('click', 0.4) } return }
    if (this.mode === 'attack') { this.order(x, y, true, add); this.armed.at = performance.now(); if (add) return } else if (this.mode === 'retreat') this.order(x, y, false, false); else return
    this.mode = null
  }
  private shipsTo(hit: Under | null, g: { x: number; y: number } | null, add: boolean) {
    const guns = this.ships.filter((s) => s.kind === 'galleon')
    if (hit && hit.team !== this.team) { if (!guns.length) { this.sail('level' in hit ? hit.cx : hit.x, 'level' in hit ? hit.cy : hit.y, add); return } this.do({ c: 'broadside', s: ids(guns), id: hit.id }); const p = 'level' in hit ? { x: hit.cx, y: hit.cy } : hit; this.ping(p.x, p.y, [1, 0.3, 0.2]); this.sound.play('order', 0.45); return }
    if (g) this.sail(g.x, g.y, add)
  }
  release(b: Building) { this.do({ c: 'aim', b: b.id }); this.note(`The ${b.name} shoots by itself again`, 26); this.sound.play('click', 0.5) }
  /** what these do about the thing or the ground that was clicked, after the original's OrderOn */
  send(us: Unit[], hit: Under | null, g: { x: number; y: number } | null, mine: number, o: How, at = hit || !us.some((u) => u.kind === 'builder') ? null : this.sites.point(...(this.hero ? [0, 0] as [number, number] : this.ndc(this.mouse.x, this.mouse.y)))) {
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
    if (hit && 'r' in hit && hit.r.mount && !hit.under && !hit.ctrl && (hit.team === this.team || hit.kind === 'horse')) {
      if (!us.some((u) => w.mounts.canRide(u, hit.kind === 'horse'))) { this.try(hit.kind === 'lion' ? 'Only a hero rides the Lion of Judah' : 'None of them can ride'); return }
      this.do({ c: 'mount', u: ids(us), id: hit.id }); tell(hit.x, hit.y, [0.95, 0.8, 0.35]); return
    }
    if (hit && 'plan' in hit) {
      const foes = hit.team === this.team && w.fleet.raiders(hit), men = hit.team === this.team && !foes ? us : us.filter((u) => !u.r.siege && !u.r.mount), p = hit.planks[0] ?? hit
      if (hit.team === this.team) { if (!hit.landed) { this.try('The ship must be landed first: its gangplank is not out'); return } this.do({ c: foes ? 'storm' : 'board', u: ids(men), s: hit.id }) } else {
        // (all but engines and mounts storm her by the gangplank; they shoot, all of them, while she is afloat)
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
    if (hit && hit.team !== this.team) { const top = this.post >= 0 && 'level' in hit, p = top ? w.guardAt(hit, this.post) : spotOf(hit); const k = this.hero && !o.add ? this.lead : null; this.do({ c: 'attack', u: ids(us), id: hit.id, ...this.how(us, o.add), ...(top ? { g: 1 as const } : {}), ...(k ? { k: k.id } : {}) }); tell(p.x, p.y, [1, 0.3, 0.2]); return }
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
  private hoverAtPointer() {
    const { x, y } = this.mouse, a = this.hoverCache, cam = this.eye.cam
    if (this.hero || !this.mouse.in || this.box || this.shut || document.elementFromPoint(x, y) !== this.view.gl.domElement) {
      this.hover = this.hoverPort = null; this.hoverMine = this.hoverPost = -1; a.frame = -10; return
    }
    if (!this.hover?.dead && x === a.x && y === a.y && cam.fov === a.fov && this.view.frames - a.frame < 4 && a.matrix.equals(cam.matrixWorld)) return
    a.frame = this.view.frames; a.x = x; a.y = y; a.fov = cam.fov; a.matrix.copy(cam.matrixWorld)
    this.hover = this.under(x, y); this.hoverPost = this.post
    this.hoverPort = this.hover ? null : this.portUnder(x, y); this.hoverMine = this.hover || this.hoverPort ? -1 : this.mineUnder(x, y)
  }
  /** `near`: metres along the way before anything counts */
  under(x: number, y: number, near = 0): Under | null {
    const w = this.world, W = innerWidth, H = innerHeight, cp = this.eye.cam.position, tan = Math.tan((this.eye.cam.fov * Math.PI) / 360)
    const k = this.acc / DT
    let best: Unit | null = null, bd = 1e9, direct = false
    this.post = -1
    for (const u of w.units) {
      if (u.dead || u.under || u.rider || (this.hero && u === this.view.self) || (u.team !== this.team && !w.sees(this.team, u))) continue
      const X = u.px + (u.x - u.px) * k, Y = u.py + (u.y - u.py) * k, Z = u.pz + (u.z - u.pz) * k + hopOf(u, k)
      const half = u.r.mount ? 0.85 : u.r.siege ? 1.1 : 0.9, dist = Math.hypot(X - cp.x, Z + half - cp.y, -Y - cp.z)
      if (dist < near - 1) continue
      const foot = this.eye.project(X, Y, Z, W, H, this.v); if (foot.z > 1) continue
      const fy = foot.y, head = this.eye.project(X, Y, Z + half * 2 + (u.on && !w.unit(u.on)?.fly ? 0.9 : 0), W, H, this.v)
      if (head.z > 1) continue
      const tall = Math.abs(head.y - fy), wide = Math.max(tall, 18) * 0.45 + 6, dx = Math.abs(x - head.x), dy = Math.abs(y - (head.y + fy) / 2), h = tall / 2 + 8
      // Any direct hit wins over an enemy's extra margin. Within either, take the nearest to the eye.
      const on = dx < wide && dy < h, foe = !this.hero && u.team >= 0 && u.team !== this.team
      if ((on || foe && dx < wide * 1.2 && dy < h * 1.2) && (on === direct ? dist < bd : on)) { bd = dist; best = u; direct = on }
    }
    // (the archers on a tower are pointed at like troops; what is done about them is done about the tower)
    if (!best) for (const b of w.buildings) if (b.guards.length && (b.team === this.team || w.spots1(this.team, b.cx, b.cy))) for (let i = 0; i < b.guards.length; i++) {
      const g = w.guardAt(b, i), p = this.eye.project(g.x, g.y, b.z + LOOKOUT + 0.9, W, H, this.v); if (p.z > 1) continue
      const dist = Math.hypot(g.x - cp.x, b.z + LOOKOUT - cp.y, -g.y - cp.z), s = (H * 0.95 * 0.3839) / Math.max(0.1, dist * tan), dx = (p.x - x) / Math.max(9, s), dy = (p.y - y) / Math.max(12, s * 1.35)
      if (dist > near && dx * dx + dy * dy < (b.team === this.team || this.hero ? 1 : 1.44)) { this.post = i; return b }
    }
    const [nx, ny] = this.ndc(x, y)
    this._ray.setFromCamera(this._ndc2.set(nx, ny), this.eye.cam)
    // (one's own men on a deck leave the ship to be chosen; a foe there is taken by a ray through his body)
    const man = this.helm.man(this._ray.ray.origin, this._ray.ray.direction, direct ? bd : 1e9)
    if (man ?? best) return man ?? best
    // the walls: a ray through each building's own box
    const o = this._ray.ray.origin, d = this._ray.ray.direction, box = this._box, hit = this._hit, lray = this._lray
    if (near > 0) o.addScaledVector(d, near)
    const g = near > 0 ? this.eye.pick(nx, ny, near) : this.ground(x, y), gd = g ? Math.hypot(g.x - o.x, g.z - o.y, -g.y - o.z) + 1.5 : 1e9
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
      if (s.dead || (s.team !== this.team && !w.spots1(this.team, s.x, s.y)) || (this.hero && this.view.self?.rider?.ship === s.id)) continue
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
  /** the practice dummy under the pointer, by its outline on the screen; the nearest one (UVLCommand::DummyAt) */
  dummyAt(x: number, y: number): { b: number; i: number; x: number; y: number } | null {
    const w = this.world, W = innerWidth, H = innerHeight, cp = this.eye.cam.position, g = this.ground(x, y)
    let best: { b: number; i: number; x: number; y: number } | null = null, bd = 1e9
    if (g) for (const b of houses(w)) {
      if (Math.abs(b.cx - g.x) > 40 || Math.abs(b.cy - g.y) > 40 || !w.building(b.id)) continue
      const at = dummiesOf(b)
      for (let i = 0; i < at.length; i += 2) {
        const z = w.map.stand(at[i], at[i + 1]), f = this.eye.project(at[i], at[i + 1], z, W, H, this.v)
        if (f.z > 1) continue
        const fy = f.y, p = this.eye.project(at[i], at[i + 1], z + 1.9, W, H, this.v), high = Math.max(18, Math.abs(fy - p.y)), wide = high * 0.4 + 6
        if (x <= p.x - wide || x >= p.x + wide || y <= Math.min(p.y, fy) - 8 || y >= Math.max(p.y, fy) + 8) continue
        const d = Math.hypot(at[i] - cp.x, z - cp.y, -at[i + 1] - cp.z)
        if (d < bd) { bd = d; best = { b: b.id, i: i / 2, x: at[i], y: at[i + 1] } }
      }
    }
    return best
  }
  /** a harbour's quay under the pointer */
  portUnder(x: number, y: number): Harbour | null {
    this._ray.setFromCamera(this._ndc2.set(...this.ndc(x, y)), this.eye.cam)
    return this.helm.port(this._ray.ray.origin, this._ray.ray.direction, this.ground(x, y))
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
      if (this.hero) { if (this.led.freed) return; if (document.pointerLockElement !== cv) { this.led.lock(); return } e.preventDefault(); this.led.press(e); return }
      if (this.eye.card) { this.eye.show(null); return }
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
        if (this.mode === 'unload') { const s = this.ships[0]; if (!s || (g && this.helm.unload(s, g))) this.mode = null; return }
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
      if (this.pan) { const dx = e.clientX - this.pan.x, dy = e.clientY - this.pan.y; if (this.pan.turn) this.eye.turn(-dx * 0.005); else { const k = this.eye.perPixel; this.eye.pan(-dx * k, dy * k * 1.2) } this.pan.x = e.clientX; this.pan.y = e.clientY }
      this.mouse = { x: e.clientX, y: e.clientY, in: true }
      // (with nobody chosen a drag of the right button turns the view)
      if (this.drag && !this.sel.length && !this.ships.length && !(this.bld?.team === this.team && (BUILDINGS[this.bld.kind].trains || this.world.canAim(this.bld))) && Math.hypot(e.clientX - this.drag.x, e.clientY - this.drag.y) >= 6) { this.pan = { x: e.clientX, y: e.clientY, turn: true }; this.drag = null }
    })
    // (only for a lock this battle had itself: the last one's may be let go just after another was loaded)
    let had = false
    on(document, 'pointerlockchange', () => { const was = had; had = document.pointerLockElement === cv; if (!was || document.pointerLockElement || !this.hero || this.paused || this.led.freed || this.temple.asking || !document.hasFocus()) return; if (!this.led.escape()) this.onPause() })
    on(document, 'pointerleave', () => { this.mouse.in = false })
    on(window, 'pointerup', (e: PointerEvent) => {
      if (e.button === 0) this.keys.delete('hit')
      if (e.button === 2) this.keys.delete('alt')
      if (this.hero) { this.led.let(e.button); return }
      if (e.button === 1 || (this.pan && e.button === 2)) { this.pan = null; return }
      if (e.button === 2 && this.drag) {
        const d = this.drag; this.drag = null
        if (Math.hypot(e.clientX - d.x, e.clientY - d.y) > 26 && this.sel.length) { const g = this.ground(e.clientX, e.clientY); if (g) this.order(d.gx, d.gy, false, e.shiftKey, Math.atan2(g.y - d.gy, g.x - d.gx), e.altKey) } else this.act({ x: e.clientX, y: e.clientY }, false, { add: e.shiftKey, spot: e.ctrlKey, walk: e.altKey })
      }
      if (e.button === 0 && this.box) { const b = this.box; this.box = null; if (Math.hypot(e.clientX - b.x, e.clientY - b.y) >= 8) this.boxed(b, { x: e.clientX, y: e.clientY }, e.shiftKey); else this.clicked(e.clientX, e.clientY, e.shiftKey, e.altKey) }
    })
    on(cv, 'wheel', (ev: WheelEvent) => {
      ev.preventDefault()
      if (this.paused) return
      // (with Shift a browser lays the wheel on its side: a notch is stood up again; two fingers' swipe turns the view, for their twist is
      // told by Safari alone)
      const lie = (ev as unknown as { wheelDeltaX?: number }).wheelDeltaX ?? 0, notch = ev.shiftKey && !ev.deltaY && !!lie && Math.round(lie * SCALE()) % 120 === 0 && lie !== -3 * ev.deltaX
      const e = notch ? { deltaX: 0, deltaY: ev.deltaX, deltaMode: ev.deltaMode, ctrlKey: ev.ctrlKey, clientX: ev.clientX, clientY: ev.clientY } as WheelEvent : ev
      if (ev.shiftKey && !ev.ctrlKey && !this.hero && !this.eye.card && !notch && (ev.deltaX || (ev as unknown as { wheelDeltaY?: number }).wheelDeltaY === -3 * ev.deltaY)) { this.eye.turn(-(Math.abs(ev.deltaX) > Math.abs(ev.deltaY) ? ev.deltaX : ev.deltaY) * 0.12 * Math.PI / 180); return }
      // (a trackpad: two fingers spread or slide; a wheel: notches)
      const pinch = e.ctrlKey, count = notch ? -lie * SCALE() / 120 : notches(ev, SCALE(), isMac())
      const fingers = !pinch && count === null
      if (this.hero) { this.led.wheel(e, pinch, fingers, count ?? 0); return }
      if (this.eye.card) { this.eye.show(null); return }
      // (the original moves the land by two fingers. A mouse with a smooth top sends the very same, and its hand means to zoom)
      if (fingers && this.set.slide === 'zoom') { if (Math.abs(e.deltaY) >= Math.abs(e.deltaX)) this.eye.zoom(slid(e.deltaY)); return }
      if (fingers) { const k = this.eye.perPixel * 1.5; this.eye.pan(e.deltaX * k, -e.deltaY * k); return }
      this.eye.zoom(pinch ? Math.min(2, Math.max(-2, (e.deltaY * 0.0041) / 0.02528)) : count ?? 0)
    }, { passive: false })
    // (Safari tells of two fingers' twist and spread itself, where others send a wheel: the twist turns the view in both modes, the
    // ground following the fingers; the spread zooms as a pinch does. VLKing.cpp: Turn += Twist, Step -= Pinch * 0.41)
    let twist = 0, spread = 1
    on(cv, 'gesturestart', (e: UIEvent) => { e.preventDefault(); twist = 0; spread = 1 })
    on(cv, 'gesturechange', (e: UIEvent & { rotation?: number; scale?: number }) => {
      e.preventDefault()
      if (this.paused) return
      const r = e.rotation ?? 0, k = Math.max(0.01, e.scale ?? 1), dy = -Math.log(k / spread) * 100
      this.eye.turn(((r - twist) * Math.PI) / 180); twist = r; spread = k
      if (this.hero) this.led.wheel({ deltaX: 0, deltaY: dy } as WheelEvent, true, false, 0); else if (!this.eye.card) this.eye.zoom((dy * 0.0041) / 0.02528)
    }, { passive: false })
    on(window, 'keydown', (e: KeyboardEvent) => this.key(e))
    on(window, 'keyup', (e: KeyboardEvent) => { this.keys.delete(e.code); this.led.up(e.code); const t = this.downAt.get(e.code); this.downAt.delete(e.code); if (t !== undefined && performance.now() - t < 200 && !this.hero && !this.paused) this.tapped(e.code) })
    on(window, 'blur', () => { this.keys.clear(); this.led.up('AltLeft'); this.downAt.clear(); this.box = this.drag = this.pan = null })
  }
  unlisten() { for (const f of this.off) f(); this.off = []; if (document.pointerLockElement) document.exitPointerLock() }

  private clicked(x: number, y: number, shift: boolean, ctrl: boolean) {
    const h = this.under(x, y), now = performance.now()
    // a foe, with fighters chosen: they go for him (Shift: after what they are at); without, his card
    if (h && h.team !== this.team && this.sel.some((u) => u.kind !== 'builder' && !u.r.mount)) { this.act({ x, y }, false, { add: shift }); return }
    // a practice dummy, whosever it is: the fighters chosen go at it (a troop before it is still a troop to choose)
    const D = h && 'r' in h ? null : this.dummyAt(x, y), at = D && this.sel.filter((u) => this.world.practice.can(u))
    if (D && at!.length) { this.do({ c: 'dummy', u: ids(at!), b: D.b, i: D.i }); this.ping(D.x, D.y, [1, 0.3, 0.2]); this.sound.play('order', 0.45); return }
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
      // (twice: he is played; those who cannot be, and Alt with a click: all of the kind in view)
      const twice = this.lastClick.kind === h.kind && now - this.lastClick.t < 380 && !(playable(h) && this.lastHit !== h.id)
      this.lastClick = { t: now, kind: h.kind }; this.lastHit = h.id
      if (twice && !shift && !ctrl && playable(h)) { this.lastClick.t = 0; this.play(h); return }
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
    if (!p.on) { if (this.mouse.in) this.try('It cannot go there'); return }
    if (!this.try(p.why)) return
    if (this.sites.planning(p, ctrl)) { if (this.sites.pin(p) && !again) this.placing = null; return }
    this.do({ c: 'place', k: p.kind, x: p.x, y: p.y, r: p.yaw, u: ids(this.sel.filter((u) => u.kind === 'builder')), ...(again ? { q: 1 as const } : {}) }); this.sound.play('place', 0.8)
    if (!again) { if (!this.sel.length) this.wanted = { kind: p.kind, x: p.x, y: p.y }; this.placing = null }
  }

  key(e: KeyboardEvent) {
    if (this.paused || this.shut || (e.target as HTMLElement)?.tagName === 'INPUT') return
    const c = e.code
    if (this.helm.ask.length) { e.preventDefault(); if (!e.repeat && (c === 'Escape' || c === 'Enter' || c === 'NumpadEnter')) this.helm.answer(c !== 'Escape'); return }
    if (['Tab', 'Space', 'F1', 'F6', 'F7', 'F10', 'AltLeft'].includes(c) || ((e.ctrlKey || e.altKey) && /Digit|KeyA/.test(c))) e.preventDefault()
    if (c === 'Escape') { if (this.closeList()) return; if (this.placing) this.placing = null; else if (this.buildOpen && !this.hero) this.buildOpen = false; else if (this.mode && !this.hero) { this.mode = null; this.draft = [] } else if (this.eye.card) this.eye.show(null); else if (!this.mode && this.unqueue()) { /* cleared */ } else if (this.hero && this.led.escape()) this.sound.play('click', 0.4); else this.onPause(); return }
    if (e.repeat) return
    this.keys.add(c); this.led.direction(c); this.downAt.set(c, performance.now())
    if (c === 'F7' && this.sides.may) { this.sides.cycle(); return }
    if (c === 'F10' && this.orders.dev) { this.dev = !this.dev; this.sound.play('click', 0.4); return }
    if (c === 'F8' && this.sides.may) { const us = this.sel.length ? this.sel : this.hero && this.lead ? [this.lead] : []; if (us.length) this.do({ c: 'dev', k: 'unstick', u: ids(us) }); return }
    if (c === 'Tab') { this.inOut(); return }
    if (c === 'Enter' || c === 'NumpadEnter') { if (this.hero && this.mode === 'patrol') this.led.start(); else if (this.mode === 'patrol' && this.patrollers().length) this.startPatrol(); else if (this.mode) this.mode = null; else if (!this.hero && this.sel.length === 1) this.play(this.sel[0]); return }
    if (this.hero) { if (c === 'KeyH') this.onMap(); else this.led.key(e); return }
    const d = /^Digit([1-6])$/.exec(c)
    if (d) {
      const make = e.ctrlKey || e.altKey || e.shiftKey
      if (this.buildOpen && !make) { this.onBuildKey(+d[1]); return }
      this.group(+d[1], make, false); return
    }
    if (e.ctrlKey) { if (c === 'KeyA') this.choose(this.mine.filter((u) => u.kind !== 'builder' && u.kind !== 'spy' && !u.r.mount)); return }
    switch (c) {
      case 'KeyH': this.onMap(); break
      case 'KeyB': this.buildOpen = !this.buildOpen; this.sound.play('click', 0.4); break
      case 'KeyF': this.formation(); break
      case 'KeyM': if (this.sel.length) this.pace(); break
      case 'KeyO': this.roam(); break
      case 'KeyP': this.patrolMode(); break
      case 'KeyV': if (this.sel.some((u) => u.kind !== 'builder' && !playable(u))) this.guardMode(); else this.led.eyes(true); break
      case 'KeyL': if (this.ships[0]?.team === this.team) this.unload(this.ships[0]); break
      case 'KeyX': this.mendOr(); break
      case 'KeyG': this.stance(); break
      case 'KeyU': { const b = this.bld ?? (this.sel.length || this.ships.length ? null : this.realm.castle);      // (nothing chosen: the Temple, as the original's)
        if (b?.team === this.team) this.upgrade(b); break }
      case 'KeyK': this.dismiss(); break
      case 'KeyT': if (this.placing) { this.sites.turn(e.shiftKey); this.sites.aim(this.placing) } else if (this.bld) this.turn(this.bld); break
      case 'KeyC': if (this.realm.castle) { this.chooseBuilding(this.realm.castle); this.eye.go(this.realm.castle.cx, this.realm.castle.cy) } break
      case 'Period': { const i = this.mine.filter((u) => u.kind === 'builder').sort((p, q) => +(p.order.t !== 'idle') - +(q.order.t !== 'idle'))[0]; if (i) { this.choose([i]); this.lookAt([i]) } break }
      case 'KeyZ': if (this.riders().length) this.dismount(); else { const l = this.lion; if (l) { this.choose([this.world.unit(l.under) ?? l]); this.lookAt([l]) } } break
      case 'KeyN': this.led.postcard(); break
      case 'KeyR': this.eye.north(); break
      case 'KeyJ': this.led.other(); break
      case 'Comma': if (this.lastAlert) this.eye.go(this.lastAlert.x, this.lastAlert.y); break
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

  // ---------------------------------------------------------------- one of his own in hand (src/input/lead.ts)
  /** a mount beside him that he may take */
  mountNear(k: Unit): Unit | null {
    return this.world.mounts.near(k, true)
  }
  /** takes one of his own in hand */
  play(u: Unit) { this.led.take(u) }
  patrolMode() { if (!this.patrollers().length && this.ships[0]?.team !== this.team) { this.onPause(); return } this.mode = this.mode === 'patrol' ? null : 'patrol'; this.legs = 0; this.draft = [] }
  onBuildKey: (n: number) => void = () => {}
  /** H: the big map */
  onMap: () => void = () => {}

  /** Tab: into the hero and out; from his eyes, had one gone to them from above, back to that very view (as V does) */
  inOut() { if (this.hero && this.first && this.led.above) this.led.eyes(false); else this.heroMode(!this.hero) }
  heroMode(on: boolean) { if (on) this.led.take(); else this.led.leave() }
  firstPerson(on: boolean) { this.led.eyes(on) }

  // ---------------------------------------------------------------- each frame
  private step(g: NonNullable<ReturnType<Link['next']>>, heard: boolean) {
    const w = this.w
    for (const { player, cmds } of g) { const p = this.setup.players.find((x) => x.id === player); if (p) for (const c of cmds) this.orders.apply(p.side, player, c) }
    this.orders.step(); w.step(); for (const a of this.ais) a.step(DT)
    if (this.link.online && w.tick % 100 === 0) this.link.check(w.tick, sum(w))
    if (heard) this.hear()
  }
  private get roots() { return { w: this.world, o: this.orders, ais: this.ais, more: memory(this.world) } }
  /** can it be kept: not in a room, nor once it is over */
  get keeps() { return this.link instanceof Solo && !this.back && this.world.over < 0 && this.world.tick >= 100 }
  /** the whole state as it is now */
  get state(): Snap { return take(this.roots) }
  /** the battle for another player who comes back to it */
  get shared() { const { w, o, ais } = this.roots; return { snap: take({ w, o, ais }), sum: sum(w) } }
  /** this battle, to be kept, but for its state: null if it cannot be */
  kept(id: string): Kept | null {
    const w = this.world, l = this.link, e = this.eye
    if (!this.keeps || !(l instanceof Solo)) return null
    return { ...(this.cut ? { cut: true } : {}), mine: { ...this.led.kept, sel: ids(this.sel), ships: ids(this.ships), bld: this.bld?.id ?? 0 }, id, age: RULES_AGE, at: Date.now(), setup: this.setup, log: l.log, steps: l.n, sum: sum(w), platoons: [], forms: [], fleets: [...this.fleets], eye: [e.focus.x, -e.focus.z, e.dist, e.yaw], shift: this.view.shift, gold: Math.floor(this.realm.gold), food: Math.floor(this.realm.food), troops: this.mine.filter((u) => u.r.pop).length, about: `Temple level ${this.realm.castleLevel}, ${this.mine.filter((u) => u.r.pop).length} troops, ${clock(w.time)}` }
  }
  /** the kept battle has caught up: what only the screen knows is put back */
  private cut = false
  private isBack(b: Kept) {
    const w = this.world, same = this.there || sum(w) === b.sum, m = b.mine
    this.cut = !!b.cut || b.age !== RULES_AGE; if (this.cut && this.link instanceof Solo) this.link.log.length = 0
    this.back = null; this.acc = 0; w.events.length = 0; this.view.changed(w)
    for (const [id, n] of b.fleets) this.fleets.set(id, n)
    this.view.shift = b.shift; this.eye.go(b.eye[0], b.eye[1], true, b.eye[2]); this.eye.face(b.eye[3])
    const held = [...this.orders.hands.keys()].filter((id) => id !== m?.led); if (held.length) this.do({ c: 'free', u: held })
    // (where he was: the one in his hand, the way he looked past him, whom he had chosen)
    if (m) {
      const on = m.sel.map((id) => w.unit(id)).filter((u): u is Unit => !!u && u.team === this.team)
      this.led.again(m)
      if (on.length) this.sel = on; else if (!this.hero) { this.ships = m.ships.map((id) => w.ship(id)).filter((s): s is Ship => !!s && s.team === this.team); this.bld = house(w, m.bld) }
    }
    this.onBack(same)
  }
  private get w() { return this.world }
  /** steps missed, as many as go into a frame, unseen */
  private hurry() { const l = this.link, w = this.world, t = performance.now(); while (l.behind > 2 && performance.now() - t < 40) this.step(l.next()!, false); w.events.length = 0; this.view.changed(w); if (w.over >= 0) this.decided(w.over) }
  /** a player's battle opens in the hero's view; back in a match under way, behind the one he had in hand, else the king */
  begin() { if (this.link.behind < 25) this.opened(); else this.opens = true }
  private opens = false
  private opened() {
    this.opens = false; if (this.hero || this.world.over >= 0) return
    const L = this.link, u = this.world.unit(this.orders.was.get(L.me) ?? 0), mine = u && !u.dead && u.team === this.team && playable(u) && !u.rider ? u : null
    // (of several on one side the first has the king)
    const who = mine ?? (this.setup.players.find((p) => p.side === this.team)?.id === L.me ? this.king : null)
    if (who && (this.orders.hands.get(who.id) ?? L.me) === L.me && this.led.take(who)) { this.eye.level(); this.eye.still() }        // (looking north, as the map's own camera: AVLKing::BeginPlay HomeYaw)
  }
  /** the end is told once, also to one who was away when it came */
  private decided(winner: number) { if (this.ended) return; this.ended = true; const won = winner === this.sides.home; if (this.hero) this.heroMode(false); this.sound.play(won ? 'victory' : 'defeat', 0.7); setTimeout(() => this.onOver(won), 1600) }
  frame(dt: number) {
    const w = this.world
    playPad(this, dt)
    // (stopped by the host: nobody is waited for; one who came back meanwhile still runs up to where it stands)
    if (this.paused) { this.stalled = 0; if (this.link.online && this.link.behind > 2) this.hurry() }
    if (!this.paused) {
      const link = this.link, late = link.behind, now = performance.now()
      this.led.before()
      // (a player who fell behind, or came back, runs the missed steps as fast as his machine can)
      if (this.back) { const b = this.back; while (link.behind && performance.now() - now < 60) this.step(link.next()!, false); w.events.length = 0; if (!link.behind) this.isBack(b); this.view.changed(w); this.eye.update(dt, innerWidth / innerHeight, null); return }
      if (late > 25) this.hurry()
      if (this.opens && link.behind < 3) this.opened()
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
    this.eye.lens = this.set.lens === 'medium' ? 56 : 70; this.eye.angle = this.set.angle; this.eye.speed = this.set.look * 2; this.eye.invert = this.set.invert
    this.led.frame(this.paused ? 0 : dt)
    this.helm.frame(k, this.paused ? 0 : dt, king)
    this.eye.update(dt, innerWidth / innerHeight, king ? this.whose(king, k) : null)
    if (king && !this.paused) this.lionCall(king)
    this.view.self = king
    this.view.hidden = king && this.eye.close ? king.id : 0
    const e = this.sound.ear; e.x = king ? king.px + (king.x - king.px) * k : this.eye.focus.x; e.y = king ? king.py + (king.y - king.py) * k : -this.eye.focus.z; e.span = this.eye.span; e.yaw = this.eye.yaw; e.pull = this.hero ? 0 : Math.max(0, 656 * (this.eye.z ** 2 - 0.18 ** 2))
    this.hoverAtPointer()
    this.ground3d(dt, k)
    this.view.draw(w, this.eye, k, this.paused ? 0 : dt, this.placing?.on ? { b: this.placing, ok: !this.placing.why, plan: this.sites.planning(this.placing) } : null)
    this.view.steps.play(w, this.sound, this.view.fx, king?.id ?? 0, this.eye.focus.x, -this.eye.focus.z, this.eye.span)
    this.paint(k, dt)
    if (this.view.frames % 20 === 0) this.voices()
  }
  /** the Temple's door, altar and veil, as the one in hand meets them; the last level it rose to */
  readonly temple = new TempleHand(this); raised: { level: number; at: number } | null = null; private struck = -1e9
  /** the map's postcard (N) */
  readonly card = POSTCARD
  /** the DEV panel is up (F10) */
  dev = false
  readonly signs = new Signs(this)
  /** where his eyes are and how far back the camera hangs: on foot, in the saddle, in the air, aboard */
  private hallcam = new HallCam()
  private whose(u: Unit, k: number): Who {
    const w = this.world, B = this.view.beasts, at = { x: u.px + (u.x - u.px) * k, y: u.py + (u.y - u.py) * k, z: u.pz + (u.z - u.pz) * k }
    if (u.fly) return { ...at, arm: 8.5 + 4 * B.spread(u.id), free: true, eyes: 1.69, ahead: this.first ? 0.54 : 0, nod: this.first ? 0 : NOD * B.pressed(u.id) }
    // (in the Temple the camera keeps close to him, and stops at the masonry)
    if (!u.on && !u.rider && !u.roof) { const t = w.temples.at(at.x, at.y), jump = hopOf(u, k); if (t && Math.hypot(t.x, t.z) <= 16 && Math.abs(t.x) < 10.8 && t.z > -13.5 && t.z < 10.9 && at.z + jump - t.b.z < 11.2) { this.hallcam.b = t.b; this.hallcam.gates = w.temples; return { ...at, jump, most: 2.7, hold: this.hallcam.keep } } }
    if (!u.on) return { ...at, jump: hopOf(u, k) + (u.rider ? this.view.ships.lift(w, u) : 0) }
    const s = B.seat(u.on), m = w.unit(u.on), lion = m?.kind === 'lion', c = Math.cos(u.yaw), n = Math.sin(u.yaw)
    if (s) { at.x += s.x * c + s.y * n; at.y += s.x * n - s.y * c }
    return { ...at, jump: hopOf(u, k), up: (s?.z ?? 1.2) - HIP * (u.r.hero ? 1.12 : 1), arm: 8.5 + 4 * B.spread(u.on), free: true, nod: lion && !this.first ? NOD * B.pressed(u.on) : 0 }
  }
  private steer(dt: number) {
    const q = this.keys, m = this.mouse, W = innerWidth, H = innerHeight, v = this.eye.pace * dt * (q.has('ShiftLeft') || q.has('ShiftRight') || this.led.fast || this.pad.rt ? 1.8 : 1)
    let x = +q.has('KeyD') + +q.has('ArrowRight') - +this.held('KeyA') - +q.has('ArrowLeft') + this.pad.lx, y = +q.has('KeyW') + +q.has('ArrowUp') - +this.held('KeyS') - +q.has('ArrowDown') + this.pad.ly
    if (this.set.edge && !this.shut && m.in && document.hasFocus() && !this.pan && !this.box) { if (m.x < 3) x--; if (m.x > W - 4) x++; if (m.y < 3) y++; if (m.y > H - 4) y-- }
    if (x * x + y * y > 0.04) { const l = Math.max(1, Math.hypot(x, y)); this.eye.pan((x / l) * v, (y / l) * v) }
    if (q.has('KeyQ')) this.eye.turn(-1.4 * dt)      // (the original's: Q turns the view clockwise, E the other way, 80 degrees a second, as in the hero view)
    if (q.has('KeyE')) this.eye.turn(1.4 * dt)
  }

  /** what happened in the last step: sounds, sparks, news */
  private hear() {
    const w = this.world, fx = this.view.fx, S = this.sound, see = (x: number, y: number) => w.sight[this.team][w.seeCell(x, y)] === 1
    let changed = false
    for (const e of w.events) {
      switch (e.e) {
        case 'swing': if (see(e.x, e.y)) { const u = w.around(e.x, e.y, 0.4)[0]; S.at('swing', e.x, e.y, u?.r.hero ? 0.3 : 0.195) } break
        case 'hit': if (see(e.x, e.y)) { S.at('hit', e.x, e.y, 0.55, 1, 35); fx.chips(e.x, e.z, -e.y, 4, [0.62, 0.5, 0.38], 2.2, 0.07); fx.glow(e.x, e.z, -e.y, 0.7, [1, 0.86, 0.6], 0.09, 0.55) } break
        case 'hitBuilding': if (see(e.x, e.y)) { S.at('hitBuilding', e.x, e.y, 0.45); this.view.life.struck(w, e.x, e.y, e.z) } break
        case 'bow': if (see(e.x, e.y)) { S.at('bow', e.x, e.y, 0.3); S.at('arrowFly', e.x, e.y, 0.1, 1.6) } break
        case 'arrowHit': if (see(e.x, e.y)) { S.at('arrowHit', e.x, e.y, 0.4); fx.chips(e.x, e.z, -e.y, 3, [0.6, 0.5, 0.4], 1.6, 0.06) } break
        case 'stuck': if (see(e.x, e.y)) { fx.stick(e.x, e.y, e.z, e.yaw, e.pitch, e.team, undefined, w.unit(e.from)?.kind === 'longbowman'); if (e.b) this.view.life.nicked(w, e.b, e.x, e.y, e.z) } break
        case 'splash': if (see(e.x, e.y)) { S.at('arrowGround', e.x, e.y, 0.3); fx.splash(e.x, e.z, -e.y, 0.5) } break
        case 'arrowWood': if (see(e.x, e.y)) { if (e.kind === 'dummy') { const u = w.unit(e.id!); this.view.life.knock(w, e.x, e.y, u ? e.x - u.x : 1, u ? e.y - u.y : 0, 0.9, 24, -2); if (u) fx.stick(e.x, e.y, e.z, Math.atan2(e.y - u.y, e.x - u.x), Math.atan2(e.z - (u.z + 1.45), Math.hypot(e.x - u.x, e.y - u.y)), u.team, this.view.life.riding(w, e.x, e.y) ?? undefined, u.kind === 'longbowman') } if (e.kind === 'hull') S.at('hitBuilding', e.x, e.y, 0.45, 1, 45); else S.at(e.kind === 'ground' ? 'arrowGround' : 'arrowWood', e.x, e.y, 0.26); if (e.kind === 'hull') fx.chips(e.x, e.z, -e.y, 2, [0.5, 0.4, 0.3], 1.4, 0.07) } break
        case 'catapult': if (w.buildings.some((b) => b.x === e.x && b.y === e.y)) { S.at('catapult', e.x, e.y, 0.95, 1, 90); S.at('arrowFly', e.x, e.y, 0.6, 1, 70) } else { S.at('catapult', e.x, e.y, 0.75); S.at('arrowFly', e.x, e.y, 0.5, 1, 60) } break
        case 'winding': if (see(e.x, e.y)) S.at('wood', e.x, e.y, 0.45, 1, 45); break
        case 'blow': { const u = w.unit(e.id!), bash = e.kind === 'bash'; if (u && see(e.x, e.y)) { const yaw = u.on && u.ctrl ? u.ctrl.yaw : bash ? u.aimYaw : u.yaw; if (this.view.life.knock(w, e.x, e.y, Math.cos(yaw), Math.sin(yaw), bash ? 1.9 : 2.3, bash ? 7 : 24, bash ? 0.3 : 0.2)) S.at(bash ? 'arrowWood' : 'hitBuilding', e.x, e.y, bash ? 0.28 : 0.4) } break }
        case 'boom': if (see(e.x, e.y)) { S.at('hitBuilding', e.x, e.y, this.view.life.boom(w, e.x, e.y, e.z, e.yaw, e.kind === 'big') ? 0.95 : 0.7, 1, 90); S.at('catapult', e.x, e.y, 0.6, 1, 60) } break
        case 'death': if (see(e.x, e.y)) { if (e.kind === 'catapult') { S.at('hitBuilding', e.x, e.y, 0.8, 1, 80); fx.chips(e.x, e.z + 1.5, -e.y, 12, [0.5, 0.36, 0.22], 3.4, 0.14); fx.chips(e.x, e.z + 0.9, -e.y, 14, [0.3, 0.18, 0.09], 4.2, 0.2); fx.chips(e.x, e.z + 0.9, -e.y, 8, [0.16, 0.1, 0.06], 3.6, 0.16); fx.dust(e.x, e.z + 0.4, -e.y, 7, 1.6) } else S.at('death', e.x, e.y, 0.5); fx.dust(e.x, e.z + 0.1, -e.y, 3, 0.6) } break
        case 'collapse': if (see(e.x, e.y)) { if (e.kind === 'corner') { S.at('hitBuilding', e.x, e.y, 0.7, 1, 50); fx.collapse(e.x, e.z, -e.y, 3) } else S.at('collapse', e.x, e.y, 0.8) } break
        case 'hammer': if (e.kind === 'chop') S.at('arrowWood', e.x, e.y, 0.34, 1, 45); else S.at(e.kind !== 'rock' && Math.random() < 0.15 ? 'wood' : 'hammer', e.x, e.y, 0.34); break
        case 'pay': if (e.team === this.team) this.pops.push({ x: e.x, y: e.y, z: e.z, t: 0, text: `+${e.gold || e.food}`, gold: e.gold > 0 }); if (e.team === this.team) this.paid[e.gold ? 'gold' : 'food'] = performance.now(); if (e.team === this.team) S.at(e.gold ? 'coin' : 'grain', e.x, e.y, 0.22); break
        case 'removedTree': changed = true; break
        case 'timber': this.view.scenery.topple(e.id, e.yaw!); if (see(e.x, e.y)) S.at('arrowWood', e.x, e.y, 0.6, 1, 50); break        // (the crack as it goes; the thud when it lies: felling.thud)
        case 'rockfall': this.view.scenery.clearRock(e.id); if (see(e.x, e.y)) { S.at('collapse', e.x, e.y, 0.4, 1, 60); const r = w.works.rocks.find((q) => q.prop === e.id)?.r ?? 1.5; for (let q = 0; q < 24; q++) { const a = q * 2.399963 + Math.random() * 0.6; fx.dust(e.x + Math.cos(a) * r * 0.8, e.z + r * (0.15 + 1.1 * Math.random()), -(e.y + Math.sin(a) * r * 0.8), 1, 1.1, [0.72, 0.68, 0.6], 0.4, 0.15) } } break
        case 'turned': changed = true; this.view.life.turned(e.b.id); if (e.b.kind === 'mine') this.view.scenery.turnMine(e.b); break
        case 'barred': if (e.team === this.team && this.hero && e.id === this.led.id) this.temple.barred(); break
        case 'sky': this.view.shift = e.n[0]; this.view.hour = e.n[1] < 0 ? null : e.n[1]; this.view.rate = e.n[2]; break
        case 'placed': changed = true; if (e.team === this.team || see(e.b.cx, e.b.cy)) S.at('place', e.b.cx, e.b.cy, 0.55); { const q = this.wanted; if (q && e.team === this.team && e.b.kind === q.kind && Math.hypot(e.b.x - q.x, e.b.y - q.y) < 0.6) { this.wanted = null; if (!this.sel.length) this.bld = e.b } } break
        case 'removed': changed = true; { const s = see(e.b.cx, e.b.cy); this.view.life.fall(w, e.b, s); if (s) this.view.scenery.fields.fell(w, e.b.id) } break
        case 'built': changed = true; if (e.team === this.team) this.note(`${e.b.name} completed`, 19, false, { x: e.b.cx, y: e.b.cy }); if (e.team === this.team || see(e.b.cx, e.b.cy)) S.at('built', e.b.cx, e.b.cy, 0.6); break
        case 'levelled': if (e.team === this.team && e.b.kind === 'castle') { this.raised = { level: e.b.level, at: performance.now() }; if (e.b.level === 3 && w.heroes[e.team]) this.note(`Prince Jonathan is unlocked: buy him in the hero list (top bar) for ${TROOPS.jonathan.gold} gold + ${TROOPS.jonathan.food} food`, 30, false, { x: e.b.cx, y: e.b.cy }) }
          if (e.team === this.team) { this.note(`${e.b.name} raised to level ${e.b.level}`, 29, false, { x: e.b.cx, y: e.b.cy }); S.play('ready', 0.4) } break
        case 'lostBuilding': if (e.team === this.team) this.note(`Your ${e.b.name} has been destroyed`, 18, true, { x: e.b.cx, y: e.b.cy }); else this.note(`The enemy's ${e.b.name} is destroyed`, 16, false, { x: e.b.cx, y: e.b.cy }); break
        case 'trained': if (e.team === this.team) { S.play('ready', e.kind === 'jonathan' || e.kind === 'horse' ? 0.5 : 0.45); if (TROOPS[e.kind].hero || e.kind === 'spy' || e.kind === 'builder' || e.kind === 'catapult' || e.kind === 'horse') this.note(e.kind === 'jonathan' ? 'Prince Jonathan, the archer, has come to your Temple (J: play him)' : e.kind === 'horse' ? 'Horse ready. Press Shift nearby to ride.' : `${TROOPS[e.kind].name} ready`, 26, false, { x: e.u.x, y: e.u.y }) } break
        // (troops only when it happens out of view, and not at every blow)
        case 'attacked': if (e.team === this.team && (e.b || (Math.hypot(e.x - this.eye.focus.x, e.y + this.eye.focus.z) > 30 && performance.now() - this.struck > 15000))) { if (!e.b) this.struck = performance.now(); this.note(e.what, 17, true, { x: e.x, y: e.y }); S.play('alert', e.b ? 0.55 : 0.5); this.ping(e.x, e.y, [1, 0.25, 0.15]) } break
        case 'fallen': if (e.team === this.team) S.play('alert', 0.6); if (e.team === this.team) this.note(e.kind === 'king' ? `King David has fallen! He will rise again at the Temple in ${RULES.respawn} s` : `Jonathan has fallen! He will return to the Temple in ${RULES.respawn} s`, 18, true); else this.note(`The enemy's ${e.kind === 'king' ? 'king' : 'Jonathan'} has fallen`, 16); break
        case 'risen': if (e.team === this.team) { this.note(`${TROOPS[e.kind].name} has returned to the Temple${e.kind === 'jonathan' ? ' (J: play him)' : ''}`, 30); S.play('ready', 0.5) } break
        case 'note': if (e.team === this.team) { this.note(e.text, e.bad ? 31 : 26, e.bad, e.x !== undefined ? { x: e.x, y: e.y! } : undefined); S.play(e.bad ? 'error' : 'click', 0.4) } break
        case 'cannon': S.at('cannon', e.x, e.y, 0.9, 0.95); if (see(e.x, e.y)) fx.cannon(e.x, e.z, -e.y, e.yaw!); break
        case 'ball': if (see(e.x, e.y)) { if (e.kind === 'water') { fx.splash(e.x, e.z, -e.y); S.at('arrowGround', e.x, e.y, 0.5, 1, 90) } else { S.at('hitBuilding', e.x, e.y, 0.8, 1, 90); fx.chips(e.x, e.z + 0.4, -e.y, e.kind === 'wood' ? 14 : 10, e.kind === 'wood' ? [0.5, 0.36, 0.22] : [0.46, 0.38, 0.27], 4.2, 0.17); fx.dust(e.x, e.z + 0.3, -e.y, 5, 1.2) } } break
        case 'sunk': if (see(e.x, e.y) || e.team === this.team) { S.at('collapse', e.x, e.y, 1, 0.8); fx.chips(e.x, 2, -e.y, 26, [0.42, 0.29, 0.17], 5, 0.2) } if (e.team !== this.team && see(e.x, e.y)) this.note('Enemy ship sunk', 16, false, { x: e.x, y: e.y }); break
        case 'mended': if (e.team === this.team || see(e.x, e.y)) S.at('hitBuilding', e.x, e.y, 0.3, 1, 45); break
        case 'docked': if (e.team === this.team) S.at('place', e.x, e.y, 0.5); break
        case 'launched': if (e.team === this.team) { S.play('built', 0.7); this.lastAlert = { x: e.x, y: e.y } } fx.splash(e.x, 0, -e.y, 1.6); break
        case 'boarded': if (e.team === this.team) { this.note('Enemies are aboard your ship!', 17, true, { x: e.x, y: e.y }); S.play('alert', 0.6) } break
        case 'captured': if (see(e.x, e.y)) S.at('ready', e.x, e.y, 0.8); break
        case 'beast': this.beast(e, see(e.x, e.y)); break
        case 'over': this.decided(e.winner); break
      }
    }
    w.events.length = 0
    if (changed) this.view.changed(w)
    this.scape.step(S, w, this.team, DT); this.shuffle.step(S, w, this.team, DT)
  }
  /** the lion's voice, wings and paws, and the saddle's */
  // The distance of the camera is local. Calls must never consume a battle random number.
  private calls = new WeakMap<Unit, { at: number; second: boolean }>()
  private lionCall(u: Unit) {
    const l = u.on ? this.world.unit(u.on) : u, f = l?.fly
    if (!l || !f || f.air || f.clock <= 15 || this.eye.arm >= 16.5) return
    const q = this.calls.get(l)
    if (q && f.clock <= q.at) return
    this.sound.call(l.id, q?.second ? 'growlB' : 'growl', 0.28)
    this.calls.set(l, { at: f.clock + 23 + Math.random() * 19, second: !q?.second })
  }
  private beast(e: Extract<Event, { e: 'beast' }>, seen: boolean) {
    const S = this.sound, own = e.team === this.team, fx = this.view.fx
    if (e.what === 'land') {
      this.view.beasts.landed(e.id, e.drop ?? 0)
      if (!seen) return
      const v = Math.min(1, Math.sqrt(((e.drop ?? 0) * 100) / 2400))
      S.at('thud', e.x, e.y, 0.2 + 0.68 * v, 1.09 - 0.25 * v); if ((e.drop ?? 0) > 1.1) S.at('sand', e.x, e.y, 0.14 + 0.67 * v, 1.13 - 0.24 * v)
      fx.ring(e.x, e.z + 0.15, -e.y, Math.round(8 + 54 * v), 1.15 + 3.05 * v, [0.83, 0.65, 0.42], 0.5 + 0.5 * v, 0.3, 0.7)          // (a ring of dust going outwards)
      return
    }
    if (e.what === 'ready') { if (own) { S.play('summon', 0.65); this.ping(e.x, e.y, [1, 0.8, 0.35]) } return }
    if (e.what === 'death') { if (seen || own) S.call(e.id, 'lionDeath', 0.76); return }
    if (e.what === 'mount' && own && this.hero && e.id === this.led.id) this.note(e.kind === 'lion' ? 'Lion of Judah   |   Space jumps, hold to flap. Shift dives, release to pull up. Left click pounces. Shift dismounts. Shift or Z remounts.' : 'Chestnut Horse   |   Space jumps. Shift dismounts. Shift or Z remounts.', 26)
    else if (e.what === 'mount' && own && !this.hero && !this.orders.hands.has(e.id) && this.sel.length === 1 && this.sel[0].id === e.id && this.sel[0].r.hero) this.play(this.sel[0])        // (sent to a mount alone, he is taken in hand as he sits)
    else if (e.what === 'mount' && own && this.sel.length === 1 && this.sel[0].id === e.id) this.note(`${TROOPS[e.kind!].name}   |   Mounted. Press Z to dismount.`, 26)
    if (e.what === 'summon' || e.what === 'pounce') {
      const l = this.world.unit(e.id)
      if (!l || l.dead) return
      if (e.what === 'summon') this.calls.delete(l)
      if (seen || own) S.call(e.id, e.what === 'summon' ? 'summon' : 'growl', e.what === 'summon' ? 0.65 : 0.42)
      return
    }
    if (!seen) return
    const [n, v] = ({ mount: ['mount', 0.6], dismount: ['dismount', 0.55], flap: ['flap', 0.53] } as const)[e.what]
    S.at(n, e.x, e.y, v)
  }
  private voices() {
    this.scape.voices(this.sound, this.world, this.team, this.view.day.dark)
  }

  private ground3d(dt: number, k: number) {
    const M = this.marks, w = this.world
    M.clear()
    // (one who moves has his ring under him as he is drawn, between two steps)
    const ring = (u: Unit, r: number, c: [number, number, number], ...more: number[]) => M.ring(u.px + (u.x - u.px) * k, u.py + (u.y - u.py) * k, u.pz + (u.z - u.pz) * k, r, c, ...more)
    // the ground under a building to be: every plate that will not do is red; two rows round it fainter
    if (this.placing?.on) for (const q of this.placing.plates) M.plate(q.x, q.y, q.z + 0.03, 1, q.foot ? (q.ok ? [0.35, 1, 0.45] : [1, 0.25, 0.18]) : q.ok ? [0.95, 0.97, 0.9] : [1, 0.25, 0.18], q.foot ? (q.ok ? (this.placing.why ? 0.24 : 0.32) : 0.62) : q.ok ? 0.13 : 0.32)
    if (this.sites.pointed) { const p = this.sites.pointed; M.ring(p.k.x, p.k.y, p.z + 0.05, p.r, [1, 0.8, 0.3], 0.9, 0, 0.16) }
    for (const u of this.sel) ring(u, (u.on ? MOUNT.radius * 1.5 : u.r.r) * 1.55, u.platoon ? hex(GROUPS[u.platoon]) : [0.5, 0.95, 0.42])
    if (this.hover && 'r' in this.hover && !this.sel.includes(this.hover) && !this.hover.dead) ring(this.hover, this.hover.r.r * 1.6, this.hover.team !== this.team ? [1, 0.35, 0.25] : [0.95, 0.92, 0.8], 0.6)
    if (this.hoverPost >= 0 && this.hover && 'level' in this.hover && this.hoverPost < this.hover.guards.length) { const b = this.hover, p = w.guardAt(b, this.hoverPost); M.ring(p.x, p.y, b.z + LOOKOUT, 0.75, b.team !== this.team ? [1, 0.35, 0.25] : [0.95, 0.92, 0.8], 0.6) }
    for (const u of this.sel) { const t = u.order.t === 'attack' ? w.unit(u.order.id) : null; if (t && w.sees(this.team, t)) ring(t, t.r.r * 1.7, [1, 0.3, 0.2], 0.8, 1) }
    // whom they guard, whom they follow (the ground they shoot at: Plans.aims)
    const wards = new Set<number>()
    for (const u of this.sel) {
      const g = w.command.guarding(u) || w.command.following(u)
      if (g && !wards.has(g)) { wards.add(g); const b = w.building(g), v = w.unit(g); if (b) M.ring(b.cx, b.cy, b.z, Math.max(BUILDINGS[b.kind].w[1], BUILDINGS[b.kind].d[1]) * 1.25, [0.45, 0.7, 1], 0.55, 1, 0.018); else if (v) ring(v, v.r.r * 2.2, [0.45, 0.7, 1], 0.7, 1) }
    }
    if (this.marked) { const u = this.marked, p = 0.5 + 0.5 * Math.sin(performance.now() * 0.007); if (u.dead || this.hero) this.marked = null; else { ring(u, 0.7 + 0.14 * p, [1, 0.85, 0.4], 0.95, 0, 0.16); ring(u, 1.1 + 0.2 * p, [1, 0.85, 0.4], 0.7, 0, 0.1) } }
    if (this.foe) ring(this.foe, this.foe.r.r * 1.6, [1, 0.35, 0.25], 0.95)
    if (this.hero) { const k = this.lead, m = k && this.mountNear(k); if (m) ring(m, MOUNT.radius * 2.2, [0.95, 0.8, 0.35], 0.8, 1) }
    // where each will stand, while a facing is drawn with the right button
    if (this.drag && this.sel.length && Math.hypot(this.mouse.x - this.drag.x, this.mouse.y - this.drag.y) > 26) { const g = this.ground(this.mouse.x, this.mouse.y); if (g) for (const s of w.spots(this.sel, this.drag.gx, this.drag.gy, Math.atan2(g.y - this.drag.gy, g.x - this.drag.gx), this.shape())) M.ring(s.x, s.y, w.map.stand(s.x, s.y), s.u.r.r * 1.3, [0.6, 1, 0.6], 0.8, 0, 0.3) }
    for (let i = this.pings.length - 1; i >= 0; i--) { const p = this.pings[i]; p.t += dt / 0.7; if (p.t >= 1) { this.pings.splice(i, 1); continue } const z = w.map.stand(p.x, p.y); M.ring(p.x, p.y, z, 1.5 - 1.15 * Math.sqrt(p.t), p.c, 1 - 0.6 * p.t, 0, 0.14); M.ring(p.x, p.y, z, 0.22, p.c, 1 - 0.6 * p.t, 0, 0.5) }
    w.map.meta.mines.forEach((m, i) => { if (w.buildings.some((b) => b.mine === i)) return; const f = w.mineFront(m); if (w.explored[this.team][w.seeCell(f.x, f.y)] && (this.mineAt === i || this.hoverMine === i || this.sel.some((u) => u.kind === 'builder'))) M.ring(f.x, f.y, w.map.stand(f.x, f.y), 3.4, [1, 0.8, 0.3], this.mineAt === i ? 1 : 0.6, 1, 0.09) })
    // ships: a ring on the water round each chosen hull, the foe's red
    for (const s of w.ships) { if (s.dead) continue; const own = s.team === this.team, on = this.ships.includes(s); if (on || this.hover === s) M.ring(s.px + (s.x - s.px) * k, s.py + (s.y - s.py) * k, 0.15, s.plan.stemX + 1.5, own ? (this.fleets.get(s.id) && on ? hex(GROUPS[this.fleets.get(s.id)!]) : [0.5, 0.95, 0.42]) : [1, 0.35, 0.25], on ? 0.55 : 0.35, 0, 0.018); if (on && s.mark) { const t = w.mark(s.mark); if (t) { const p = 'level' in t ? { x: t.cx, y: t.cy, z: t.z, r: 5 } : 'plan' in t ? { x: t.x, y: t.y, z: 0.15, r: 9 } : { x: t.x, y: t.y, z: t.z, r: 1.2 }; M.ring(p.x, p.y, p.z, p.r, [1, 0.3, 0.2], 0.8, 1, 0.09) } } }
    // the gangplanks' feet, while troops are chosen: that is where they go aboard
    if (this.sel.length) for (const s of w.ships) if (s.landed && (s.team === this.team || this.hover === s)) for (const p of s.planks) M.ring(p.x, p.y, p.z, 1.2, s.team === this.team ? [0.55, 0.8, 1] : [1, 0.35, 0.25], this.hover === s ? 0.95 : 0.45, 1, 0.16)
    for (const h of w.fleet.harbours) if (!h.hut && (h === this.port || h === this.hoverPort)) M.ring(h.x, h.y, w.map.stand(h.x, h.y), 5.5, h.team === this.team ? [1, 0.8, 0.3] : [1, 0.35, 0.25], h === this.port ? 0.95 : 0.55, 1, 0.07)
    M.done()
  }

  // ---------------------------------------------------------------- drawn over the picture
  private paint(k: number, dt: number) {
    const g = this.over2d, W = innerWidth, H = innerHeight, r = Math.min(2, devicePixelRatio || 1), w = this.world, cv = g.canvas
    if (cv.width !== Math.round(W * r) || cv.height !== Math.round(H * r)) { cv.width = Math.round(W * r); cv.height = Math.round(H * r) }
    g.setTransform(r, 0, 0, r, 0, 0); g.clearRect(0, 0, W, H)
    const P = (x: number, y: number, z: number) => this.eye.project(x, y, z, W, H, this.v)
    this.plans.ground(g, P, k)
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
      const L = BUILDINGS[pl.kind].levels[0]
      if (L.range) { this.signs.reach(B, reachRing(g, P, w, pl, L.range, w.map.stand(pl.x, pl.y), pl.why ? NOT : REACH), L.range, !pl.why); if (w.fog) this.towerEye(g, P, pl, L.range) }
      // near its walls the castle's own workers build
      const C = this.realm.castle; if (C && pl.kind !== 'mine') { walls(C, RULES.zone, `rgba(255,216,120,${pl.zone ? 0.9 : 0.6})`); this.signs.zone(B, low) } }
    const b0 = this.bld
    // (a tower's, the Temple's or a Catapult Tower's reach, a foe's in red; round one's own also how far it sees)
    if (b0) { const R = w.level(b0).range; if (R && !this.hero) { reachRing(g, P, w, b0, R, b0.z, b0.team === this.team ? REACH : FOES); if (b0.team === this.team && w.fog) { const r = w.eyes.wallRays(b0); if (r) sightRing(g, P, w, b0.cx, b0.cy, r) } if (b0.team === this.team && b0.kind === 'cattower') loop(b0.cx, b0.cy, RULES.catMin, 'rgba(240,120,90,.4)') } }
    if (b0 && b0.team === this.team && BUILDINGS[b0.kind].trains && (b0.rally || b0.kind === 'castle')) {
      // (the Temple's also when no point was set: to where its recruits gather)
      const to = b0.rally ?? { x: b0.hx + Math.sin(b0.yaw) * 5, y: b0.hy - Math.cos(b0.yaw) * 5 }, a = P(b0.hx, b0.hy, w.map.stand(b0.hx, b0.hy) + 0.3), ax = a.x, ay = a.y, az = a.z, q = P(to.x, to.y, w.map.stand(to.x, to.y) + 0.3)
      if (az < 1 && q.z < 1) { g.strokeStyle = 'rgba(245,200,100,.85)'; g.lineWidth = 2; g.setLineDash([2, 7]); g.beginPath(); g.moveTo(ax, ay); g.lineTo(q.x, q.y); g.stroke(); g.setLineDash([]); g.fillStyle = '#f0b440'; if (!b0.rally) g.fillRect(q.x - 4, q.y - 4, 8, 8); else { g.fillRect(q.x - 1, q.y - 22, 2, 22); g.beginPath(); g.moveTo(q.x + 1, q.y - 22); g.lineTo(q.x + 14, q.y - 17); g.lineTo(q.x + 1, q.y - 12); g.fill() } }
    }
    // (the one under the pointer a pale line round it, the chosen green, a foe's red)
    const over = this.hover && 'level' in this.hover && this.hover !== b0 && !this.hero && !pl ? this.hover : null
    for (const b1 of [over, b0]) if (b1) { const b0 = b1, R = BUILDINGS[b0.kind], c = Math.cos(b0.yaw), s = Math.sin(b0.yaw); if (b0.kind !== 'mine') { g.strokeStyle = b0.team !== this.team ? `rgba(255,110,80,${over === b0 ? 0.55 : 0.9})` : over === b0 ? 'rgba(245,238,215,.6)' : 'rgba(140,235,120,.9)'; g.lineWidth = 2; g.beginPath(); let ok = true; for (const [lx, lz] of [[R.w[0], R.d[0]], [R.w[1], R.d[0]], [R.w[1], R.d[1]], [R.w[0], R.d[1]]]) { const p = P(b0.x + lx * c + lz * s, b0.y + lx * s - lz * c, b0.z + 0.15); if (p.z > 1) ok = false; g.lineTo(p.x, p.y) } g.closePath(); if (ok) g.stroke() } }
    if (this.view.self) drawAim(g, this, this.view.self, W, H, k)
    // health
    const big = this.eye.span
    this.plans.heads(g, P, k)
    for (const u of w.units) if (u.kind === 'king' && !u.dead && big > 70 && !(u.team === this.team && this.plans.tagged(u)) && (u.team === this.team || w.sees(this.team, u))) { const p = P(u.px + (u.x - u.px) * k, u.py + (u.y - u.py) * k, u.pz + (u.z - u.pz) * k + hopOf(u, k) + (u.on ? 4.3 : 3)); if (p.z < 1) { g.fillStyle = u.team !== this.team ? '#e4553c' : '#f0b440'; g.beginPath(); g.moveTo(p.x - 8, p.y - 4); g.lineTo(p.x - 8, p.y - 12); g.lineTo(p.x - 4, p.y - 8); g.lineTo(p.x, p.y - 14); g.lineTo(p.x + 4, p.y - 8); g.lineTo(p.x + 8, p.y - 12); g.lineTo(p.x + 8, p.y - 4); g.fill(); g.strokeStyle = 'rgba(0,0,0,.7)'; g.lineWidth = 1; g.stroke() } }
    g.textAlign = 'center'; g.font = '700 12px Roboto'
    for (const b of houses(w)) {
      // (a foe's as it is remembered has nothing at work and was struck at no time)
      if (!inView(w, b)) continue
      const own = b.team === this.team, f = b.hp / w.maxHp(b), hurt = b.done && f < 0.9999 && (w.time - b.hurtAt < 3 || b === b0 || b === this.hover), most = b.corners.length ? w.cornerMax(b) : 0, lately = w.time - b.hurtAt < 3, corner = b.done && b.corners.some((c) => c.down || c.paid || (lately && c.hp < most)), rows = b.done ? +(b.queue.length > 0) + +(own && b.up > 0) : 0
      if (!hurt && !corner && !rows && b.done && !(own && b.mending)) continue
      const p = P(b.cx, b.cy, b.z + BUILDINGS[b.kind].h + (b.done ? 1.2 : -BUILDINGS[b.kind].h * (1 - b.built) * 0.7 + 2)); if (p.z > 1) continue
      const x = p.x, y = p.y
      this.signs.over(B, b, x, y)
      if (hurt && !(own && b.mending)) healthBar(g, x, y - (rows ? rows * 26 - 4 : 0), 110, 8, f, !own)
      // the Temple's corners: with its own bar, or where one was struck, is down or is being mended
      if (b.done) b.corners.forEach((c, i) => { if (!(hurt || c.down || c.paid || (lately && c.hp < most))) return; const q = w.cornerAt(b, i), a = P(q.x, q.y, b.z + 9.4); if (a.z < 1) healthBar(g, a.x, a.y + 5, 44, 5, c.down ? 0 : c.hp / most, !own) })
      if (b === this.hover && this.hoverPost >= 0 && this.hoverPost < b.guards.length) { const q = w.guardAt(b, this.hoverPost), a = P(q.x, q.y, b.z + LOOKOUT + 2.3); if (a.z < 1) healthBar(g, a.x, a.y, 44, 5, b.guards[this.hoverPost].hp / GUARD.hp, !own) }
    }
    if (big < 330) this.signs.paint(B)
    if (this.marked && !this.marked.dead) this.signs.mark(B, this.marked, k)
    // ships: the hull, who is aboard, the course
    for (const s of w.ships) {
      const own = s.team === this.team, on = this.ships.includes(s)
      if (s.dead || (!own && !w.spots1(this.team, s.x, s.y))) continue
      const p = P(s.px + (s.x - s.px) * k, s.py + (s.y - s.py) * k, s.plan.railZ + 4.2), px = p.x, py = p.y, f = s.hp / s.plan.hp
      if (p.z < 1 && px > -80 && px < W + 80) {
        if (f < 1 || on || w.time - s.hurtAt < 3) healthBar(g, px, py - 26, 110, 8, f, !own)
        if (own && big < 330) { const men = w.fleet.aboard(s).filter((u) => u.team === s.team), h = s.kind === 'scout' ? 0 : men.filter((u) => u.r.hero).length; if (men.length || on || s.seats.some((id) => id)) { g.font = '700 14px Roboto'; shade(g, `${men.length - h} / ${s.plan.cap}${h ? `  +  ${h}` : ''}`, px, py, '#ffd97c') } }
        if (own && s.mend > 0) { g.font = '700 12px Roboto'; shade(g, w.time - s.hurtAt < 6 ? 'Under fire: waits' : 'Repairing...', px, py - 38, '#f0c060') }
      }
      if (!on || !own) continue
      const pts: { x: number; y: number }[] = s.patrol ? [...s.patrol, ...(s.patrol.length > 2 ? [s.patrol[0]] : [])] : s.sailing || s.dock ? [s, ...s.path, ...s.queue] : []
      if (pts.length < 2) continue
      g.strokeStyle = g.fillStyle = s.patrol ? 'rgba(184,140,255,.85)' : 'rgba(140,204,255,.85)'; g.lineWidth = 2; g.setLineDash([7, 7]); g.beginPath(); let on1 = false
      const ends: [number, number][] = []
      for (const q of pts) { const a = P(q.x, q.y, 0.25); if (a.z > 1) { on1 = false; continue } if (on1) g.lineTo(a.x, a.y); else g.moveTo(a.x, a.y); on1 = true; ends.push([a.x, a.y]) }
      g.stroke(); g.setLineDash([]); for (const [x, y] of ends.slice(s.patrol ? 0 : 1)) g.fillRect(x - 3, y - 3, 6, 6)
    }
    this.helm.paint(g, P, shade, bar)
    // what the harvest brought
    for (let i = this.pops.length - 1; i >= 0; i--) { const q = this.pops[i]; q.t += dt / 1.5; const t = q.t; if (t >= 1) { this.pops.splice(i, 1); continue }
      // (24 and its coin or ear beside it: it pops in, rises 1.3 m fast and then slowly, and fades over the last third)
      const p = P(q.x, q.y, q.z + 1.3 * (1 - (1 - t) ** 2)); if (p.z > 1) continue
      const s = Math.round(24 * (t < 0.12 ? 1 + 0.4 * (1 - t / 0.12) : 1)); g.globalAlpha = t > 0.66 ? 1 - (t - 0.66) / 0.34 : 1; g.font = `700 ${s}px Roboto`; g.textAlign = 'left'
      const wd = g.measureText(q.text).width, X = p.x - (wd + 5 + s) / 2; shade(g, q.text, X, p.y + s * 0.25, q.gold ? '#ffdb73' : '#edcc5c'); this.plans.icon(q.gold ? I.coin : I.food, X + wd + 5, p.y - s * 0.6, s); g.globalAlpha = 1; g.textAlign = 'center' }
    if (this.box && Math.hypot(this.mouse.x - this.box.x, this.mouse.y - this.box.y) >= 8) { const x = Math.min(this.box.x, this.mouse.x), y = Math.min(this.box.y, this.mouse.y), a = Math.abs(this.box.x - this.mouse.x), b = Math.abs(this.box.y - this.mouse.y); g.fillStyle = 'rgba(140,235,120,.1)'; g.fillRect(x, y, a, b); g.strokeStyle = 'rgba(160,240,140,.9)'; g.lineWidth = 1.5; g.strokeRect(x + 0.5, y + 0.5, a, b) }
    if (this.drag && this.sel.length && Math.hypot(this.mouse.x - this.drag.x, this.mouse.y - this.drag.y) > 26) { const p = P(this.drag.gx, this.drag.gy, w.map.stand(this.drag.gx, this.drag.gy)); g.strokeStyle = 'rgba(170,240,150,.9)'; g.lineWidth = 2; g.beginPath(); g.moveTo(p.x, p.y); g.lineTo(this.mouse.x, this.mouse.y); g.stroke() }
  }
}
const hex = (c: string): [number, number, number] => [parseInt(c.slice(1, 3), 16) / 255, parseInt(c.slice(3, 5), 16) / 255, parseInt(c.slice(5, 7), 16) / 255]
function shade(g: CanvasRenderingContext2D, t: string, x: number, y: number, c = '#f5e2b4') { g.lineWidth = 3; g.strokeStyle = 'rgba(0,0,0,.75)'; g.lineJoin = 'round'; g.strokeText(t, x, y); g.fillStyle = c; g.fillText(t, x, y) }
const spotOf = (t: Under) => ('level' in t ? { x: t.cx, y: t.cy } : { x: t.x, y: t.y })
const ids = (us: { id: number }[]) => us.map((u) => u.id)
const r2 = (x: number) => Math.round(x * 100) / 100
