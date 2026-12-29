// One of his own in the player's hand: what the keys and buttons ask of him, command mode, what lies under the crosshair,
// and how one goes from view to view. After the original's VLKing (PollInput, HeroCommands, CommandOrder, TakeControlOf).
import type { Game } from '../game.ts'
import { bodyHit, type BowView } from '../sim/arrow.ts'
import { hullOnPath } from '../sim/deckfire.ts'
import type { Cmd } from '../net/orders.ts'
import type { Ship } from '../sim/fleet.ts'
import type { Building, Unit } from '../sim/world.ts'
import { PAD } from './pad.ts'
import { slid } from './wheel.ts'
import { playable } from '../sim/hands.ts'

const ONLY = 'Choose David, Jonathan, a Spy or an unridden Lion of Judah', HEROES = 'Only King David and Jonathan command troops'
const WAYS = ['KeyW', 'KeyA', 'KeyS', 'KeyD', 'ArrowUp', 'ArrowDown', 'ArrowLeft', 'ArrowRight'], PAIR = 350, TURN = 0.7, RUN = 300
const r2 = (x: number) => Math.round(x * 100) / 100, r1 = (x: number) => Math.round(x * 10) / 10, r20 = (x: number) => Math.round(x * 20) / 20
const ids = (us: { id: number }[]) => us.map((u) => u.id)
type Hit = Unit | Building | Ship | null
/** a button: presses not yet told, and what was told last. A press and release between two steps must not be lost */
class Press { n = 0; on = false; tell(down: boolean) { if (this.n && !this.on) { this.n--; return (this.on = true) } return (this.on = !this.n && down) } clear() { this.n = 0; this.on = false } }

export class Lead {
  private g: Game
  /** who is in hand; and who was last */
  id = 0; private last = 0
  /** command mode (R): the crosshair chooses and orders */
  cmd = false
  /** Alt lets the pointer go to the panels */
  freed = false
  /** what a click would do, under the crosshair; and a line on how one commands, for the hero's card */
  hint: { text: string; bad: boolean } | null = null; how = ''
  /** the overview to come back to, if it was there that V was pressed */
  private backPose?: number[]
  private from: { x: number; y: number; yaw: number; z?: number } | null = null
  private sent = ''; private told = -1; private hit = new Press(); private alt = new Press(); private quiet = 0
  private latch = false; private tap = { c: '', t: 0 }
  private notch = { n: 0, at: 0 }; private pull = 0; private drew = -9999; private mid = false; private tele = { a: 0, b: 0, t: 1 }
  private chain = false; private drafted = false; private ordered: Unit[] = []; private orderAt = 0; private click = { id: 0, t: 0 }
  private frames = 0
  /** a gamepad's buttons in the place of the mouse's: the left one (blow, glass), the right one (bow, blow from the lion) */
  private pad = { hit: false, alt: false }
  hold(hit: boolean, alt: boolean) { const p = this.pad; if (hit && !p.hit) this.hit.n++; if (alt && !p.alt && !this.cmd) this.alt.n++; p.hit = hit; p.alt = alt }
  constructor(g: Game) { this.g = g }

  /** he, while he lives */
  get unit(): Unit | null { const u = this.g.world.unit(this.id); return u && !u.dead && u.team === this.g.team ? u : null }
  private free(u: Unit | null | undefined) { return !!u && !u.dead && u.team === this.g.team && playable(u) && (this.g.orders.hands.get(u.id) ?? this.g.link.me) === this.g.link.me }
  get jonathan() { return this.g.mine.find((u) => u.kind === 'jonathan') ?? null }
  /** whom V and Tab take: the one chosen, the one played last, King David, Jonathan */
  choice(): Unit | null {
    const g = this.g, ok = (u: Unit | null | undefined) => (this.free(u) ? u! : null)
    return ok(g.sel.length === 1 ? g.sel[0] : g.sel.find(playable)) ?? ok(g.world.unit(this.last)) ?? ok(g.king) ?? ok(this.jonathan)
  }

  // ---------------------------------------------------------------- in and out
  /** in hand; from one to the next the look, the distance and his eyes stay as they are */
  take(u = this.choice()): boolean {
    const g = this.g, e = g.eye, was = g.hero ? this.unit : null
    if (!u) { g.note(g.king ? 'Another player leads him' : 'King David has fallen: he will rise again', 30, true); return false }
    if (was === u) return true
    if (!playable(u)) { g.try(ONLY); return false }
    if (!this.free(u)) { g.try('Another player leads him'); return false }
    const current = this.last ? g.world.unit(this.last) : g.king
    if (u.rider && current && !current.dead && current !== u) { g.try(`${u.r.name} is aboard the ship: disembark first`); return false }
    if (was) { g.do({ c: 'free', u: [was.id] }); if (was.r.hero && g.world.command.followers(was.id).length) g.do({ c: 'unfollow', id: was.id }) }
    e.show(null)
    g.hero = true; this.id = this.last = u.id; g.placing = null; g.mode = null; g.draft = []; g.keys.clear(); g.ships = []; g.port = null; g.bld = null
    this.sent = ''; this.cmd = this.chain = this.drafted = this.latch = false; this.hit.clear(); this.alt.clear(); this.mid = false; this.quiet = 0
    g.sel = g.sel.filter((q) => q !== u)
    if (was) e.next(); else e.enter(true, u.yaw)
    this.steer(u); this.lock()
    // (the platoon he leads falls in behind him by itself: src/sim/platoons.ts)
    return true
  }
  /** one came to his eyes from above, and goes back there */
  get above() { return !!this.from }
  /** for a battle that is kept: who is in hand, how one looks past him; and all of it again */
  get kept() { const e = this.g.eye; return { led: this.g.hero ? this.id : 0, last: this.last, backPose: this.backPose, look: e.pose, first: e.first, from: this.from } }
  again(k: { led: number; last?: number; backPose?: number[]; look: number[]; first: boolean; from: Lead['from'] }) {
    const g = this.g, u = k.led ? g.world.unit(k.led) : null
    this.last = k.led || k.last || 0
    if (u && !playable(u)) { this.last = 0; return }
    if (!u || !this.take(u)) return
    this.backPose = k.backPose
    if (k.first) g.eye.through(true)
    g.eye.pose = k.look; g.eye.still(); this.from = k.from
  }
  /** back above: over him, looking the way he looked, from as high as before */
  leave() {
    const g = this.g, u = this.unit, e = g.eye
    if (!g.hero) return
    if (u) g.do({ c: 'free', u: [u.id] })
    g.hero = false; this.from = null; this.backPose = undefined; this.cmd = this.chain = this.freed = false; this.hint = null; g.mode = null; g.draft = []; g.keys.clear(); this.tele = { a: 0, b: 0, t: 1 }; e.tele = 0
    e.enter(false); e.go(e.x, e.y, true)
    if (document.pointerLockElement) document.exitPointerLock()
  }
  /** he fell: above his own castle */
  private fell() { const g = this.g, c = g.realm.castle; this.leave(); if (c) g.eye.go(c.cx, c.cy, true); this.last = 0 }
  /** V: through his eyes, and back to where one looked from; `stay`: behind him, whatever was before */
  eyes(on: boolean, stay = false) {
    const g = this.g, e = g.eye
    if (on === e.first) return
    if (on) {
      const back = g.hero ? null : { ...e.target, yaw: e.yaw }
      if (!g.hero) { if (!this.choice()) { g.note('First person: no hero is standing', 30, true); return } if (!this.take()) return; e.hyaw = back!.yaw + Math.PI / 2 }
      this.backPose = back ? undefined : e.pose
      e.show(null); this.from = back; e.through(true)
    } else if (this.from && !stay) {
      const b = this.from; this.leave(); e.go(b.x, b.y, true); e.face(b.yaw); if (b.z !== undefined) e.restoreZoom(b.z)
    } else {
      if (stay) { e.hz = 0; e.calm() } else if (this.backPose) e.pose = this.backPose
      this.from = null; this.backPose = undefined; e.through(false)
    }
  }
  /** J: the other hero, from any view */
  other() { const g = this.g, u = g.hero ? this.unit : null, to = u?.kind === 'jonathan' ? g.king : this.jonathan ?? (g.hero ? null : g.king); if (to) this.take(to) }
  /** N: the map's postcard, and back */
  postcard() { const g = this.g, e = g.eye; if (e.card) { e.show(null); return } if (e.first) this.eyes(false, true); e.show(g.card) }
  lock() { void Promise.resolve(document.querySelector<HTMLCanvasElement>('#view')?.requestPointerLock()).catch(() => {}) }

  // ---------------------------------------------------------------- keys
  direction(c: string) {
    if (!WAYS.includes(c)) return
    const now = performance.now()
    if (this.tap.c === c && now - this.tap.t < RUN) this.latch = true
    this.tap = { c, t: now }
  }
  get fast() { return this.latch }
  key(e: KeyboardEvent): void {
    const g = this.g, c = e.code, k = this.unit, w = g.world, d = /^Digit([1-6])$/.exec(c)
    if (!k) return
    if (d) { g.group(+d[1], e.ctrlKey || e.altKey, false); if (!g.sel.length) g.note(`No platoon ${d[1]}`, 26); return }
    switch (c) {
      case 'KeyV': this.eyes(!g.eye.first); break
      case 'Space': if (k.ctrl) g.do({ c: 'jump', id: k.id }); break
      case 'KeyF': if (!k.r.ranged && !k.fly) g.do({ c: 'draw', id: k.id }); break
      case 'KeyR': if (k.r.hero) this.command(!this.cmd); else { g.try(HEROES) } break
      case 'KeyC': this.follow(k); break
      case 'KeyJ': this.other(); break
      case 'KeyN': this.postcard(); break
      case 'Home': g.eye.level(Math.atan2(g.card.at.z - g.card.to.z, g.card.to.x - g.card.at.x)); break
      case 'KeyP': if (this.cmd) this.patrol(k); else g.onPause(); break
      case 'KeyZ': if (k.on) { if (!w.mounts.flying(k)) g.do({ c: 'dismount', u: [k.id] }) } else g.do({ c: 'ride', id: k.id, s: 0 }); break
      // (on the ground Shift gets him up and down; in the air it is the lion's dive)
      case 'ShiftLeft': case 'ShiftRight': if (!this.cmd && (k.on ? !w.mounts.flying(k) : g.mountNear(k))) g.do(k.on ? { c: 'dismount', u: [k.id] } : { c: 'ride', id: k.id, s: 1 }); break
      // the pointer, for the panels, while Alt is held
      case 'AltLeft': case 'AltRight': this.freed = true; if (document.pointerLockElement) document.exitPointerLock(); break
    }
  }
  up(c: string) { if (this.latch && !WAYS.some((d) => this.g.keys.has(d))) this.latch = false; if ((c === 'AltLeft' || c === 'AltRight') && this.freed) { this.freed = false; if (this.g.hero && !this.g.paused) this.lock() } }
  /** Esc: a patrol's points, then the chosen, then command mode; false: nothing of it was there */
  escape() {
    const g = this.g
    if (g.mode) { this.undraft(); return true }
    if (g.sel.length || g.ships.length) { g.choose([]); return true }
    if (this.cmd) { this.command(false); return true }
    return false
  }
  menu() {
    const g = this.g, k = this.unit
    if (g.hero && k?.r.ranged) g.do({ c: 'lower', id: k.id })
    this.hit.clear(); this.alt.clear(); g.keys.delete('alt'); g.keys.delete('hit'); this.mid = false
  }
  command(on: boolean) {
    const g = this.g, k = this.unit
    if (on === this.cmd) return
    this.cmd = on; this.chain = false; this.click.id = 0; if (g.mode) this.undraft(); if (!on) g.ships = []
    if (on && k?.r.ranged) g.do({ c: 'lower', id: k.id, locked: 1 })
    this.alt.clear(); g.keys.delete('alt'); g.sound.play('click', 0.5)
  }
  private patrol(k: Unit) {
    const g = this.g
    if (g.mode === 'patrol') { this.undraft(); return }
    this.drafted = !this.chosen(k).length
    if (this.drafted) g.choose(this.guard(k).men)
    if (!g.sel.length) { this.drafted = false; g.try(NOBODY(k)); return }
    g.mode = 'patrol'; g.draft = []; g.sound.play('click', 0.4)
  }
  /** he is to go and pray: the keys say nothing until he does */
  hush() { this.quiet = performance.now() + 6000; this.sent = '' }
  private undraft() { const g = this.g; g.mode = null; g.draft = []; if (this.drafted) g.sel = []; this.drafted = false }
  /** Enter: the patrol starts, and those on it are let go */
  start() { const g = this.g, us = g.sel; g.startPatrol(); if (!g.mode) { for (const u of us) g.plans.planned.add(u.id); this.orderAt = performance.now() - PAIR; g.sel = []; this.drafted = false } }

  // ---------------------------------------------------------------- whom he commands
  private chosen(k: Unit) { return this.g.sel.filter((u) => u !== k && !u.dead) }
  /** the King's guard: his platoon. Jonathan's: the platoon he leads, else those who follow him, and the King's once the King has fallen. `whose`: 1 his own, 2 followers */
  guard(k: Unit): { men: Unit[]; whose: 0 | 1 | 2 } {
    const g = this.g, may = (u: Unit) => u !== k && u.kind !== 'king' && !u.rider && !u.under && !u.r.mount && !u.praying && !u.ctrl
    if (!k.r.hero) return { men: [], whose: 0 }
    const men = g.world.platoons.theirs(k).filter(may)
    if (k.kind === 'king') return { men, whose: 0 }
    if (men.length) return { men, whose: men.some((u) => u.platoon === k.platoon) ? 1 : 0 }
    const f = new Set(g.world.command.followers(k.id)), l = g.mine.filter((u) => f.has(u.id) && may(u))
    return { men: l, whose: l.length ? 2 : 0 }
  }
  /** C: the chosen, else his guard, fall in behind him; again: they stop */
  follow(k = this.unit) {
    const g = this.g
    if (!k) return
    if (!k.r.hero) { g.try(HEROES); return }
    const now = g.world.command.followers(k.id), sel = this.chosen(k).filter((u) => !u.r.mount)
    if (now.length && sel.every((u) => now.includes(u.id))) { g.do({ c: 'call', id: k.id, u: [], on: 0 }); g.note(`${now.length} stop here`, 14); g.sound.play('order', 0.5); return }
    const us = sel.length ? sel : this.guard(k).men
    if (!us.length) { g.try('Follow me: select troops first (1-6, or R: command mode, and click one)'); return }
    g.do({ c: 'call', id: k.id, u: ids(sel), on: 1 }); g.note(`${us.length} follow ${k.r.name}`, 26); g.sound.play('order', 0.6)
  }

  // ---------------------------------------------------------------- the crosshair
  private get at() { return { x: innerWidth / 2, y: innerHeight * this.g.eye.cross } }
  /** what lies under it, from level with him on (nothing between the camera and him) */
  private crossed(k: Unit): { hit: Hit; g: { x: number; y: number } | null; mine: number } {
    const g = this.g, { x, y } = this.at, near = this.level(k)
    const hit = g.under(x, y, near), p = g.eye.pick(0, 1 - 2 * g.eye.cross, near)
    return { hit, g: p, mine: hit || !p ? -1 : g.mineUnder(x, y) }
  }
  /** metres along the crosshair's ray to where it is level with him */
  private level(k: Unit) { const e = this.g.eye; if (e.first) return 0; const r = e.through2(0, 1 - 2 * e.cross), o = r.origin, d = r.direction; return Math.max(0, (k.x - o.x) * d.x + (k.z + k.jump + 0.9 - o.y) * d.y + (-k.y - o.z) * d.z) }
  /** is the crosshair on himself? */
  private self(k: Unit) { const g = this.g, e = g.eye; if (e.first) return false; const { x, y } = this.at, H = innerHeight, p = e.project(k.x, k.y, k.z + k.jump + 0.95, innerWidth, H, g.v), s = (H * 0.5) / Math.max(1, Math.tan((e.cam.fov * Math.PI) / 360) * e.cam.position.distanceTo(e.cam.position.clone().set(k.x, k.z + 0.95, -k.y))); return p.z < 1 && Math.abs(p.x - x) < s * 0.5 && Math.abs(p.y - y) < s * 1.05 }
  /** The held bow is local to this camera. Only bounded offsets travel with the aim. */
  private bowView(k: Unit): BowView | undefined {
    const e = this.g.eye, p = e.cam.position, v = e.seeing && this.g.view.hand.bowRest(k.id), z = k.z + k.jump
    return v ? [r2(p.x - k.x), r2(-p.z - k.y), r2(p.y - z), r2(v.x - k.x), r2(-v.z - k.y), r2(v.y - z)] : undefined
  }
  /** the point his arrow is to fly to: the first thing the crosshair's ray meets ahead of him: the ground, a wall, a trunk, a hull, or the middle of a foe's body */
  private aim(k: Unit): [number, number, number] {
    const g = this.g, w = g.world, r = g.eye.through2(0, 1 - 2 * g.eye.cross), ox = r.origin.x, oy = -r.origin.z, oz = r.origin.y, dx = r.direction.x, dy = -r.direction.z, dz = r.direction.y, zero = k.z + k.jump + 0.9
    const from = Math.max(0, (k.x - ox) * dx + (k.y - oy) * dy + (zero - oz) * dz + k.r.r + 0.4), FAR = 600
    const X = ox + dx * from, Y = oy + dy * from, Z = oz + dz * from
    const wall = w.lines.trace(X, Y, Z, dx * FAR, dy * FAR, dz * FAR, 0, true)
    const hull = hullOnPath(w, g.team, X, Y, Z, dx * FAR, dy * FAR, dz * FAR)
    let stop = Math.min(wall?.f ?? 2, hull?.t ?? 2)
    for (const u of w.units) {
      if (u.dead || u.team === g.team || u.under || !w.sees(g.team, u)) continue
      stop = Math.min(stop, bodyHit(u, X, Y, Z, dx * FAR, dy * FAR, dz * FAR, 0))
    }
    const end = from + (stop > 1 ? 30 : FAR * stop)
    let x = ox + dx * end, y = oy + dy * end; const z = oz + dz * end, a = g.eye.hyaw, l = (x - k.x) * Math.cos(a) + (y - k.y) * Math.sin(a)
    if (l < 0.6) { x += Math.cos(a) * (0.6 - l); y += Math.sin(a) * (0.6 - l) }
    return [r1(x), r1(y), r1(z)]
  }

  // ---------------------------------------------------------------- the mouse
  press(e: PointerEvent) {
    const g = this.g, k = this.unit, w = g.world
    if (!k) return
    if (e.button === 1) { this.mid = true; return }
    const add = e.shiftKey
    if (e.button === 0) {
      if (this.cmd) {
        if (g.mode === 'patrol') { const p = this.crossed(k).g; if (p && g.draft.length < 20) { g.draft.push([r2(p.x), r2(p.y)]); g.ping(p.x, p.y, [0.72, 0.5, 1]); g.sound.play('click', 0.4) } return }
        if (e.ctrlKey) { this.order(k, add, false, e.altKey); return }
        if (this.select(k, add)) return
      } else if (e.ctrlKey) { this.send(k, add, e.altKey); return }
      if (this.cmd && (k.fly || g.world.unit(k.on)?.fly)) return
      this.hit.n++; g.keys.add('hit'); return
    }
    if (e.button !== 2) return
    if (this.cmd) { if (g.mode === 'patrol') this.undraft(); else this.order(k, add, e.ctrlKey, e.altKey); return }
    // the Temple's door and its altar, or a mount beside him
    if (g.temple.hand(k)) return
    const lion = !!(k.fly ?? (k.on ? w.unit(k.on)?.fly : null))
    if (!k.on && !k.fly) {
      const m = w.mounts.near(k, false)
      if (m && this.crossed(k).hit === m) { g.do({ c: 'ride', id: k.id, s: 0 }); return }
    }
    // an archer's draw, David's blow from the lion's back; else an order for the chosen
    if (k.r.ranged || lion) { this.alt.n++; g.keys.add('alt'); return }
    this.send(k, add, e.altKey)
  }
  let(button: number) { if (button === 1) this.mid = false }
  /** one of his own under the crosshair, or a ship, is chosen; twice: played. True: another is in hand now */
  private select(k: Unit, add: boolean): boolean {
    const g = this.g, { hit } = this.crossed(k), now = performance.now()
    if (hit && 'r' in hit && hit.team === g.team) {
      if (!add && playable(hit) && this.click.id === hit.id && now - this.click.t < 400) { this.click.id = 0; const id = this.id; this.take(hit); return this.id !== id }
      this.click = { id: hit.id, t: now }
      if (add && g.sel.includes(hit)) g.sel = g.sel.filter((u) => u !== hit); else { g.ships = []; g.choose([hit], add) }
      g.sound.play('click', 0.35); return false
    }
    this.click.id = 0
    if (hit && 'plan' in hit && hit.team === g.team) { if (add && g.ships.includes(hit)) g.ships = g.ships.filter((s) => s !== hit); else g.chooseShips([hit], add); g.sound.play('click', 0.35) }
    return false
  }
  /** out of command mode the right button sends the chosen, and they stay chosen */
  private send(k: Unit, add: boolean, walk: boolean) {
    const g = this.g, us = this.chosen(k)
    if (!us.length) return
    if (!k.r.hero) { g.try(HEROES); return }
    const { hit, g: p, mine } = this.crossed(k); if (hit || p) g.send(us, hit, p, mine, { add, walk })
  }
  /** an order from command mode: for the chosen, else his guard; given, they are let go (with Shift: when Shift is) */
  private order(k: Unit, add: boolean, spot: boolean, walk: boolean) {
    const g = this.g, now = performance.now(), twice = !add && now - this.orderAt < PAIR; this.orderAt = now
    let us = this.chosen(k)
    if (!us.length && g.ships.length) { const { x, y } = this.at; g.act({ x, y }, false, { add }); return }
    // (the second of a quick pair is for those just sent)
    if (!us.length && twice) us = this.ordered.filter((u) => !u.dead)
    if (!us.length) us = this.guard(k).men
    if (!us.length) { g.try(NOBODY(k)); return }
    const { hit, g: p, mine } = this.crossed(k), him = this.self(k)
    if (him) g.guard(us, k.id, k.x, k.y); else if (hit || p) g.send(us, hit, p, mine, { add, spot, walk }); else return
    this.ordered = us; for (const u of us) g.plans.planned.add(u.id)
    this.chain = add; if (!add) g.sel = []
  }
  wheel(e: WheelEvent, pinch: boolean, fingers: boolean, n: number) {
    const g = this.g, eye = g.eye, k = this.unit, now = performance.now(), W = this.notch
    if (!k) return
    if (eye.card) { eye.show(null); return }
    // (a finger never slides quite straight: sideways turns him, along zooms, not both at once)
    if (fingers) { const side = Math.abs(e.deltaX) > Math.abs(e.deltaY); if (side) eye.hyaw -= e.deltaX * 0.12 * Math.PI / 180; n = side ? 0 : slid(e.deltaY) } else if (pinch) n = Math.min(2, Math.max(-2, (e.deltaY * 0.0041) / 0.032))
    if (now - W.at > PAIR || W.n * n < 0) W.n = 0
    W.at = now
    // (the glass up, the view stays the one it is)
    if (eye.glass > 0) { W.n = 0; return }
    // a bow drawn: the wheel draws the lens in, through his eyes and behind him; so does the Spy's own at any time
    const drawing = k.bow > 0 && k.bow < 4 || g.keys.has('alt') && k.r.ranged, turn = fingers ? 0.9 : pinch ? 2.5 : TURN
    if ((drawing || eye.first && k.kind === 'spy') && !(n > 0 && this.pull <= 0)) { this.pull = Math.min(1, Math.max(0, this.pull - 0.25 * n)); W.n = 0; return }
    // one notch past the nearest is through his eyes, one notch back is behind him again
    if (eye.first) { if (!drawing && (W.n = Math.max(0, W.n + n)) >= turn) { W.n = 0; this.eyes(false, true) } return }
    if (n < 0 && eye.nearest) { if (!drawing && (W.n += n) <= -turn) { W.n = 0; this.eyes(true) } return }
    W.n = 0; eye.zoom(n)
  }

  // ---------------------------------------------------------------- each frame
  /** what the keys ask of him, told only when it changes */
  private steer(k: Unit) {
    const g = this.g, q = g.keys, now = performance.now()
    const shift = q.has('ShiftLeft') || q.has('ShiftRight'), pad = g.pad, f = +(q.has('KeyW') || q.has('ArrowUp')) - +(q.has('KeyS') || q.has('ArrowDown')) + r20(pad.ly), r = +(q.has('KeyD') || q.has('ArrowRight')) - +(q.has('KeyA') || q.has('ArrowLeft')) + r20(pad.lx), a = Math.round(g.eye.hyaw * 50) / 50, c = Math.cos(a), s = Math.sin(a)
    const hit = this.hit.tell(q.has('hit') || this.pad.hit), alt = this.alt.tell((q.has('alt') || this.pad.alt) && !this.cmd)
    if (this.quiet) { if (k.praying || now > this.quiet || f || r) this.quiet = 0; else return }
    if (k.praying) return
    const spy = k.kind === 'spy', aims = k.r.ranged && (alt || k.bow > 0 && k.bow < 4)
    const m: Cmd = { c: 'hero', id: k.id, x: r2(f * c + r * s), y: r2(f * s - r * c), r: shift || this.latch || pad.rt ? 1 : 0, h: hit && !spy ? 1 : 0, a, ...(g.eye.first ? { e: 1 as const } : {}), ...(spy && hit ? { g: 1 as const } : {}), ...(alt ? { b: 1 as const } : {}), ...(aims ? { p: this.aim(k), v: this.bowView(k) } : {}), ...(k.on || k.fly ? { k: +(q.has('Space') || pad.is(PAD.A)) + 2 * +(shift || pad.is(PAD.B)) } : {}) }, t = JSON.stringify(m)
    if (t !== this.sent) { this.sent = t; g.do(m) }
  }
  /** before the steps of this frame */
  before() {
    const g = this.g, w = g.world
    if (!g.hero) return
    const k = this.unit
    if (!k) { this.fell(); return }
    if (!this.free(k)) { this.leave(); return }
    if (w.tick !== this.told) { this.told = w.tick; this.steer(k) }
  }
  /** what the picture needs of him: the lens, the glass, the hint */
  frame(dt: number) {
    const g = this.g, e = g.eye, k = g.hero ? this.unit : null, q = g.keys
    if (!k) { e.glass = 0; e.running = false; return }
    if (this.chain && !q.has('ShiftLeft') && !q.has('ShiftRight')) { this.chain = false; g.sel = [] }
    const turn = +q.has('KeyE') - +q.has('KeyQ'); if (turn && !g.paused) e.turn(turn * 1.4 * dt)
    const glass = +(k.kind === 'spy' && (q.has('hit') || this.pad.hit) && !k.praying); e.glass += Math.sign(glass - e.glass) * Math.min(Math.abs(glass - e.glass), dt * 4.5)
    // the lens drawn in: the Spy's on the wheel, everyone's while his bow is drawn; the King's and the Lion's by the middle button
    const spy = k.kind === 'spy', jon = k.kind === 'jonathan', drawing = k.bow > 0 && k.bow < 4, T = this.tele
    // (between two arrows it stays drawn in for a moment)
    if (drawing) this.drew = performance.now()
    const bow = drawing || k.r.ranged && performance.now() - this.drew < 900, to = this.cmd ? 0 : !e.first ? (bow ? this.pull : 0) : jon ? (bow ? (this.mid ? 1 : this.pull) : 0) : this.mid ? 1 : spy || bow ? this.pull : 0
    e.narrow = spy ? 1.2 : 1
    if (to !== T.b) { T.a = e.tele; T.b = to; T.t = 0 }
    if (T.t < 1) { T.t = Math.min(1, T.t + dt / (T.b > T.a ? 0.15 : 0.35)); e.tele = T.a + (T.b - T.a) * T.t * T.t * (3 - 2 * T.t) }
    e.running = k.jump <= 0 && Math.hypot(k.vx, k.vy) > (k.r.walk + k.r.run) / 2
    if (this.frames++ % 4 === 0) this.describe(k)
  }
  /** the line at the crosshair, and the one on how he commands */
  private describe(k: Unit) {
    const g = this.g
    this.hint = null; this.how = ''
    if (!this.cmd) return
    const us = this.chosen(k), n = us.length, G = n ? { men: [], whose: 0 as const } : this.guard(k), jon = k.kind === 'jonathan', shift = g.keys.has('ShiftLeft') || g.keys.has('ShiftRight'), ship = n ? null : g.ships[0] ?? null
    const who = G.whose === 1 ? 'Your platoon' : G.whose === 2 ? 'Following you' : jon ? 'King\'s guard (David\'s)' : 'King\'s guard'
    this.how = g.mode === 'patrol' ? `PATROL for ${n}  ·  Left click: drop point ${g.draft.length + 1} at the crosshair  ·  Enter: start  ·  Right click / Esc: cancel`
      : ship ? (ship.kind === 'galleon' ? `${ship.plan.name} selected  ·  Right click a foe's ship, building or troops: fire on it  ·  the water: sail  ·  Left click a troop: select it instead  ·  R: off` : `${ship.plan.name} selected  ·  Right click: sail there (Shift: queue)  ·  Left click a troop: select it instead  ·  R: off`)
      : n ? `${n} selected  ·  Right click: attack / move  ·  Shift + right click: queue  ·  Left click on a troop: select (Shift adds)  ·  R: off`
      : G.men.length ? `${who}: ${G.men.length}  ·  Right click: attack / move  ·  Left click a troop to select it instead (Shift adds)  ·  R: off`
      : `${jon ? 'No troops of yours' : 'No guard'}: select troops (left click a troop, Shift adds)  ·  R: off`
    const { hit } = this.crossed(k)
    if (!hit) return
    const name = 'plan' in hit ? hit.plan.name : 'level' in hit ? hit.name : hit.r.name, say = (text: string, bad = false) => { this.hint = { text, bad } }
    if ('plan' in hit && hit.team === g.team) say(hit === ship ? `${name} (selected)` : n ? `Right click: board the ${name}` : `Click: select the ${name}`)
    else if (hit.team !== g.team && !('r' in hit && hit.r.mount && !hit.under && hit.kind === 'horse')) {
      if (ship) say(ship.kind === 'galleon' ? `Right click: the ${ship.plan.name} fires on the ${name}` : `The ${ship.plan.name} has no guns  ·  Right click: sail there`, ship.kind === 'galleon')
      else { const by = n ? '' : ` (${who[0].toLowerCase() + who.slice(1)}: ${G.men.length})`; say(!n && !G.men.length ? 'No guard: select troops' : shift ? `Shift + right click: then attack ${name}${by}` : `Right click: attack ${name}${by}  ·  Shift: queue it`, true) }
    } else if ('r' in hit && hit.team === g.team) { const on = us.includes(hit); say(shift ? (on ? `Shift + click: take ${name} out` : `Shift + click: add ${name}`) : on ? `${name} (selected)${playable(hit) ? '  ·  click twice: play it' : ''}` : `Click: select ${name}`) }
  }
}
const NOBODY = (k: Unit) => (k.kind === 'jonathan' ? 'No troops to command: select troops (left click), or form a platoon with you in it (Ctrl + 1-6)' : 'No guard: King David\'s platoon has no troops. Select troops (left click) to command them')
