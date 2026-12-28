// What a player's own screen knows about building, after VLConstruction.cpp and VLHUDBuild.cpp: the ghost at the pointer with
// the ground under it, free plans in blue, trees and rocks pointed at, and the second press that pulls a building down.
import * as THREE from 'three'
import { BUILDINGS, RULES, type BuildingKind } from './core/rules.ts'
import type { Game } from './game.ts'
import { QUARTER, quarter, type Thing } from './sim/works.ts'
import type { Building } from './sim/world.ts'

export interface Plate { x: number; y: number; z: number; ok: boolean; foot: boolean }
/** `trees`: how many it would fell; `zone`: near the Temple; `plan`: it could not be paid for when it was picked; `on`: the pointer is on the land */
export interface Placing { kind: BuildingKind; model: string; yaw: number; x: number; y: number; z: number; why: string | null; again: boolean; plates: Plate[]; trees: number; zone: boolean; plan: boolean; on: boolean }
export interface Plan { kind: BuildingKind; model: string; x: number; y: number; z: number; yaw: number; team: number; cx: number; cy: number; hw: number; hd: number }
/** a tree (its number) or a rock (-1 less its number) under the pointer */
export interface Pointed { i: number; k: Thing; z: number; r: number }

export class Sites {
  private g: Game
  plans: Plan[] = []
  /** what the view draws of them */
  private shown: Plan[] = []; private none: Plan[] = []
  private last: BuildingKind | null = null; private turns = 0; private key = ''; private at = 0
  private ask = 0; private askAt = 0
  pointed: Pointed | null = null
  private _o = new THREE.Vector3(); private _d = new THREE.Vector3(); private _b = new THREE.Box3(); private _r = new THREE.Ray(); private _h = new THREE.Vector3()
  constructor(g: Game) { this.g = g }

  // ---------------------------------------------------------------- the ghost
  begin(kind: BuildingKind): Placing {
    // (another kind faces the view again; the same one keeps the turn it was given)
    if (kind !== this.last) { this.last = kind; this.turns = 0 }
    const g = this.g, L = BUILDINGS[kind].levels[0]
    this.key = ''
    return { kind, model: g.world.look1(kind, g.team), yaw: 0, x: 0, y: 0, z: 0, why: null, again: false, plates: [], trees: 0, zone: false, plan: !!g.short(L.gold, L.food), on: false }
  }
  /** T: a quarter turn, clockwise */
  turn(back = false) { this.turns = (this.turns + (back ? 3 : 1)) % 4; this.g.sound.play('click', 0.4) }
  aim(p: Placing) {
    const g = this.g, w = g.world, at = g.mouse.in ? g.ground(g.mouse.x, g.mouse.y) : null
    p.on = !!at
    if (!at) { p.why = null; p.plates.length = 0; this.key = ''; return }
    // (its front to the view)
    p.yaw = quarter(g.eye.yaw - this.turns * QUARTER)
    p.x = Math.round(at.x * 2) / 2; p.y = Math.round(at.y * 2) / 2
    const key = `${p.kind}${p.x},${p.y},${p.yaw}|${w.tick >> 3}|${w.navVersion}`
    if (key === this.key) return
    this.key = key; p.plates.length = 0; p.model = w.look1(p.kind, g.team)
    p.why = w.canPlace(p.kind, p.x, p.y, p.yaw, g.team, { plates: p.plates })
    p.z = -1e9; for (const q of p.plates) if (q.foot) p.z = Math.max(p.z, q.z)
    p.trees = w.works.trunks(w.plot(p.kind, p.x, p.y, p.yaw), p.yaw).length; p.zone = w.inZone(g.team, p.x, p.y)
    if (!p.why && this.meets(p)) p.why = 'Leave room for your blueprint'
  }
  planning(p: Placing, ctrl = this.g.keys.has('ControlLeft') || this.g.keys.has('ControlRight')) { const L = BUILDINGS[p.kind].levels[0]; return p.plan || ctrl || !!this.g.short(L.gold, L.food) }
  /** what the pointer says while the ground will do */
  says(p: Placing): string {
    if (this.planning(p)) return 'Click to plan for free  ·  Shift to repeat'
    return `${p.trees ? `${p.trees} ${p.trees === 1 ? 'tree' : 'trees'} cleared  ·  ` : ''}${p.zone ? 'Near the Temple: it rises by itself (Builders speed it up)' : 'A Builder will walk here and build it'}  ·  Ctrl+click to plan`
  }

  // ---------------------------------------------------------------- free plans
  private meets(p: { kind: BuildingKind; x: number; y: number; yaw: number }) {
    const q = this.g.world.plot(p.kind, p.x, p.y, p.yaw), side = Math.abs(Math.sin(p.yaw)) > 0.5, hw = side ? q.hd : q.hw, hd = side ? q.hw : q.hd
    return this.plans.some((o) => o.team === this.g.team && Math.abs(o.cx - q.x) < o.hw + hw + RULES.gap && Math.abs(o.cy - q.y) < o.hd + hd + RULES.gap)
  }
  pin(p: Placing): boolean {
    const g = this.g
    if (this.meets(p)) return g.try('Leave room for your blueprint')
    const q = g.world.plot(p.kind, p.x, p.y, p.yaw), side = Math.abs(Math.sin(p.yaw)) > 0.5
    this.plans.push({ kind: p.kind, model: p.model, x: p.x, y: p.y, z: p.z, yaw: p.yaw, team: g.team, cx: q.x, cy: q.y, hw: side ? q.hd : q.hw, hd: side ? q.hw : q.hd })
    this.key = ''; g.sound.play('place', 0.5); return true
  }
  /** paid for and begun, by the Builders chosen; it stays while it is refused, and goes once the building stands there */
  build(p: Plan) {
    const g = this.g, L = BUILDINGS[p.kind].levels[0], why = g.world.canPlace(p.kind, p.x, p.y, p.yaw, p.team) ?? g.short(L.gold, L.food)
    if (!g.try(why)) return
    g.do({ c: 'place', k: p.kind, x: p.x, y: p.y, r: p.yaw, u: g.sel.filter((u) => u.kind === 'builder').map((u) => u.id) }); g.sound.play('place', 0.8)
  }
  drop(p: Plan) { this.plans = this.plans.filter((q) => q !== p); this.key = ''; this.g.sound.play('click', 0.4) }
  /** what lies in blue on the land; nothing in the hero's view */
  get drawn() { return this.g.hero ? this.none : this.shown }

  // ---------------------------------------------------------------- each frame
  update(now: number) {
    if (now - this.at < 90) return
    this.at = now
    const g = this.g, w = g.world
    if (this.plans.length) this.plans = this.plans.filter((p) => !w.buildings.some((b) => { const H = w.half(b), dx = p.x - b.cx, dy = p.y - b.cy, c = Math.cos(b.yaw), s = Math.sin(b.yaw); return b.kind !== 'mine' && Math.abs(dx * c + dy * s) < H.hw && Math.abs(-dx * s + dy * c) < H.hd }))
    this.shown = this.plans.filter((p) => p.team === g.team)
    this.pointed = !g.hero && !g.placing && !g.mode && !g.hover && g.mouse.in && g.crew > 0 ? this.point((g.mouse.x / innerWidth) * 2 - 1, 1 - (g.mouse.y / innerHeight) * 2) : null
  }
  /** the tree or the rock a point of the screen (-1..1) is on, before the ground behind it */
  point(nx: number, ny: number): Pointed | null {
    const g = this.g, w = g.world, cam = g.eye.cam, o = this._o.copy(cam.position), d = this._d.set(nx, ny, 0.5).unproject(cam).sub(o).normalize(), at = g.eye.pick(nx, ny), far = at ? Math.hypot(at.x - o.x, at.z - o.y, -at.y - o.z) + 0.6 : 400
    const r = this._r, b = this._b, h = this._h; r.origin.copy(o); r.direction.copy(d)
    let best: Pointed | null = null, bd = far
    const box = (x: number, y: number, z0: number, z1: number, q: number) => { b.min.set(x - q, z0, -y - q); b.max.set(x + q, z1, -y + q); return r.intersectBox(b, h) ? h.distanceTo(o) : 1e9 }
    // (only what stands near the line the eye looks along)
    const near = (x: number, y: number, m: number) => { const a = x - o.x, c = -y - o.z, k = d.x * d.x + d.z * d.z, t = k > 1e-6 ? Math.max(0, Math.min(far, (a * d.x + c * d.z) / k)) : 0; return Math.abs(a - d.x * t) < m && Math.abs(c - d.z * t) < m }
    const T = w.trees, C = g.view.scenery.crowns
    for (let i = 0; i < w.treeUp.length; i++) {
      const x = T[i * 3], y = T[i * 3 + 1]
      if (!w.treeUp[i] || !near(x, y, 7)) continue
      const z = w.map.ground(x, y), top = C[i * 2], q = Math.min(box(x, y, z, z + top * 0.6, 0.35), box(x, y, z + top * 0.38, z + top * 0.92, C[i * 2 + 1] * 0.62))
      if (q < bd) { bd = q; best = { i, k: w.works.thing(i)!, z, r: Math.max(0.7, Math.min(1.6, T[i * 3 + 2] / 0.6 * 1.1)) } }
    }
    w.works.rocks.forEach((k, i) => {
      if (!k.up || !near(k.x, k.y, 5)) return
      const z = w.map.ground(k.x, k.y), q = box(k.x, k.y, z, z + k.r * 1.5, k.r)
      if (q < bd) { bd = q; best = { i: -1 - i, k: w.works.thing(-1 - i)!, z, r: k.r + 0.4 } }
    })
    return best
  }
  /** what the pointer says about it */
  clears(p: Pointed): string {
    const g = this.g, n = g.crew, left = p.k.time - (g.world.works.chop.get(p.i)?.t ?? 0)
    return `${p.k.rock ? 'Clear the rock' : 'Fell the tree'}  ·  about ${Math.max(1, Math.round(left / Math.min(n, RULES.perSite)))} s with ${n} Builder${n === 1 ? '' : 's'}  ·  right-click (Shift: queue it)`
  }

  // ---------------------------------------------------------------- pulling down
  asked(b: Building) { return this.ask === b.id && performance.now() < this.askAt }
  back(b: Building) { const r = this.g.world.works.refund(b); return [r.gold ? `${r.gold} gold` : '', r.food ? `${r.food} food` : ''].filter(Boolean).join(', ') || 'nothing' }
  demolish(b: Building) {
    const g = this.g
    if (b.team !== g.team || b.dead) return
    if (b.kind === 'castle') { g.try('The Temple cannot be pulled down'); return }
    if (!b.done || this.asked(b)) { this.ask = 0; g.do({ c: 'demolish', b: b.id }); g.sound.play('click', 0.5); return }
    this.ask = b.id; this.askAt = performance.now() + 3000
    g.note(`Demolish the ${b.name}? Again to confirm: ${this.back(b)} back`, 38, true)
  }
}
