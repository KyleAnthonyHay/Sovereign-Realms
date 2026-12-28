// The player's hand on his ships: berths in reach, the question before a ship goes down with men aboard, the harbour's house
// under the pointer, and a played hero's view aboard (it turns with the hull, keeps out of masts, goes below with him).
import * as THREE from 'three'
import type { Game } from './game.ts'
import { SHIPS } from './core/ships.ts'
import type { Harbour, Ship } from './sim/fleet.ts'
import type { Unit } from './sim/world.ts'
import { DeckCam, hides, type Hull } from './input/deckcam.ts'

const wrap = (a: number) => Math.atan2(Math.sin(a), Math.cos(a))
const HUT = { x0: -5, x1: 5, z0: -4, z1: 4.5, h: 8 }      // SM_Port_Warehouse
export class Helm {
  private g: Game
  /** his ships that have a berth within 30 m: the ground their gangplank would go to */
  berths = new Map<number, { x: number; y: number; z: number }>()
  private seen = new Map<number, number>(); private clock = 0
  /** the ships the warning asks about; empty: it is not up */
  ask: Ship[] = []
  private turn = { id: 0, yaw: 0 }
  private cam = new DeckCam(); private hulls: Hull[] = []; private indoors = false
  /** what the crosshair's thing would do with a ship chosen, or be chosen itself (command mode) */
  cross: { text: string; bad: boolean } | null = null
  private box = new THREE.Box3(); private hit = new THREE.Vector3(); private ray = new THREE.Ray()
  constructor(g: Game) { this.g = g }

  // ---------------------------------------------------------------- orders
  dock(s: Ship) { if (!this.berths.has(s.id)) return; this.g.do({ c: 'dock', s: s.id }); this.g.sound.play('order', 0.45); this.berths.delete(s.id) }
  /** the ground a ship's men are told to go to: only where they can walk; else the pick stays armed */
  unload(s: Ship, at: { x: number; y: number }): boolean {
    const g = this.g, r2 = (v: number) => Math.round(v * 100) / 100
    if (!g.world.fleet.canUnloadTo(s, at.x, at.y)) { g.note('Unload: click ground the troops can walk to', 31, true); g.sound.play('error', 0.4); return false }
    g.do({ c: 'unload', s: s.id, x: r2(at.x), y: r2(at.y) }); g.ping(at.x, at.y, [0.95, 0.8, 0.35]); g.sound.play('order', 0.45); return true
  }
  private king(s: Ship) { return this.g.world.fleet.aboard(s).some((u) => u.kind === 'king' && u.team === s.team) }
  lost() { return this.ask.reduce((n, s) => n + this.men(s), 0) }
  private men(s: Ship) { return this.g.world.fleet.aboard(s).filter((u) => u.team === s.team).length }
  /** K: with men aboard a window asks; an empty ship goes at the second press */
  dismiss(ships: Ship[]) {
    const g = this.g; ships = ships.filter((s) => s.team === g.team && !s.dead)
    if (!ships.length || this.ask.length) return
    if (ships.some((s) => this.king(s))) { g.try('King David is aboard: put him ashore before the ship is dismissed'); return }
    if (ships.some((s) => this.men(s))) { g.sure = 0; this.ask = ships; g.sound.play('click', 0.5); return }
    if (performance.now() > g.sure) { g.sure = performance.now() + 2500; g.note(ships.length === 1 ? `Press K again to dismiss the ${ships[0].name} (no refund)` : `Press K again to dismiss ${ships.length} ships (no refund)`, 18, true); g.sound.play('click', 0.5); return }
    g.sure = 0; this.go(ships)
  }
  answer(yes: boolean) { const ss = this.ask; this.ask = []; if (yes && ss.length) this.go(ss); else this.g.sound.play('click', 0.4) }
  private go(ships: Ship[]) { for (const s of ships) this.g.do({ c: 'scuttle', s: s.id }); this.g.chooseBuilding(null); this.g.sound.play('click', 0.4) }

  // ---------------------------------------------------------------- under the pointer
  /** a foe who stands on a deck: only a ray through his body counts, and not one through the ship's own sides */
  man(o: THREE.Vector3, d: THREE.Vector3, far: number): Unit | null {
    const g = this.g, w = g.world; let best: Unit | null = null, bd = far
    for (const u of w.units) {
      const r = u.rider
      if (!r || !r.deck || r.hold || u.dead || u.team === g.team || !w.sees(g.team, u)) continue
      const s = w.ship(r.ship); if (!s || s.dead) continue
      const h = this.hull(s, 1), z = u.z + g.view.ships.lift(w, u), R = 0.42, x = u.x, Z = -u.y
      // (nearest approach of the ray to his upright middle line)
      const wx = o.x - x, wz = o.z - Z, a = d.x * d.x + d.z * d.z, t0 = a > 1e-6 ? -(wx * d.x + wz * d.z) / a : 0
      const y = Math.max(z + R, Math.min(z + 1.85 - R, o.y + d.y * t0)), t = (x - o.x) * d.x + (y - o.y) * d.y + (Z - o.z) * d.z
      if (t < 0 || t > bd) continue
      const px = o.x + d.x * t, py = o.y + d.y * t, pz = o.z + d.z * t
      if (Math.hypot(px - x, py - y, pz - Z) > R || hides(h, o.x, -o.z, o.y, px, -pz, py)) continue
      best = u; bd = t
    }
    return best
  }
  /** the harbour whose house or pier the ray meets */
  port(o: THREE.Vector3, d: THREE.Vector3, ground: { x: number; y: number; z: number } | null): Harbour | null {
    const g = this.g, w = g.world, far = ground ? Math.hypot(ground.x - o.x, ground.z - o.y, -ground.y - o.z) + 1.5 : 1e9
    for (const h of w.fleet.harbours) {
      if (h.team !== g.team && !w.explored[g.team][w.seeCell(h.x, h.y)]) continue
      if (ground && (Math.hypot(h.x - ground.x, h.y - ground.y) < 9 || w.fleet.harbourDist(h, ground.x, ground.y) <= 0)) return h
      const q = h.hut; if (!q) continue
      const c = Math.cos(-q.yaw), s = Math.sin(-q.yaw), rx = o.x - q.x, rz = o.z + q.y
      this.ray.origin.set(rx * c + rz * s, o.y - q.z, -rx * s + rz * c); this.ray.direction.set(d.x * c + d.z * s, d.y, -d.x * s + d.z * c)
      this.box.min.set(HUT.x0, 0, HUT.z0); this.box.max.set(HUT.x1, HUT.h, HUT.z1)
      if (this.ray.intersectBox(this.box, this.hit) && this.hit.distanceTo(this.ray.origin) < far + 10) return h
    }
    return null
  }

  // ---------------------------------------------------------------- each frame
  private hull(s: Ship, k: number): Hull { const yaw = s.pyaw + wrap(s.yaw - s.pyaw) * k; return { kind: s.kind, x: s.px + (s.x - s.px) * k, y: s.py + (s.y - s.py) * k, z: 0, c: Math.cos(yaw), s: Math.sin(yaw), long: s.plan.stemX - s.plan.sternX } }
  frame(k: number, dt: number, hero: Unit | null) {
    const g = this.g, w = g.world, F = w.fleet, V = g.view
    // one costly look for a berth at a time, each ship's every 0.3 s
    this.clock += dt
    const mine = w.ships.filter((s) => s.team === g.team && !s.dead)
    for (const id of this.berths.keys()) { const s = mine.find((q) => q.id === id); if (!s || s.landed || s.dock) this.berths.delete(id) }
    if (!g.hero) for (const s of mine) { if (this.clock - (this.seen.get(s.id) ?? -9) < 0.3) continue; this.seen.set(s.id, this.clock); const b = F.berthNear(s); if (b) this.berths.set(s.id, b.land); else this.berths.delete(s.id); break }
    if (this.ask.length) { this.ask = this.ask.filter((s) => !s.dead && s.team === g.team); if (w.over >= 0 || this.ask.some((s) => this.king(s))) this.ask = [] }
    // aboard: the view turns with the hull
    const r = hero?.rider, s = r?.deck ? w.ship(r.ship) : null
    if (s && !s.dead) { const yaw = s.pyaw + wrap(s.yaw - s.pyaw) * k; if (this.turn.id === s.id) g.eye.hyaw += wrap(yaw - this.turn.yaw); this.turn.id = s.id; this.turn.yaw = yaw } else this.turn.id = 0
    // in the Hulk's cabin and her hold he sees through his own eyes, and she is drawn with her inside
    V.ships.inside = s && s.kind === 'hulk' ? s.id : 0
    if (V.ships.inside) V.ships.wrecks.ask()
    if (r?.hold && !g.first) { g.first = this.indoors = true; g.eye.through(true) } else if (!r?.hold && this.indoors) { this.indoors = false; if (g.first && g.hero) { g.first = false; g.eye.through(false) } }
    // the camera behind him keeps out of every ship near by
    this.hulls.length = 0
    if (hero && !g.first) for (const q of w.ships) if (!q.dead && Math.hypot(q.x - hero.x, q.y - hero.y) < q.plan.stemX - q.plan.sternX + 14) { const h = this.hull(q, k); h.z = V.ships.heave(q); this.hulls.push(h) }
    this.cam.hulls = this.hulls
    if (this.hulls.length) g.eye.bend = this.cam; else { g.eye.bend = undefined; this.cam.off() }
    if (V.frames % 5 === 0) this.cross = hero && g.cmd ? this.hint(hero) : null
  }
  private hint(hero: Unit): { text: string; bad: boolean } | null {
    const g = this.g, h = g.under(innerWidth / 2, innerHeight / 2), men = g.sel.filter((u) => u !== hero).length, s = men ? undefined : g.ships[0]
    if (!h) return null
    const name = 'level' in h ? h.name : 'plan' in h ? h.name : h.r.name
    if ('plan' in h && h.team === g.team) return { text: g.ships.includes(h) && !men ? `${name} (selected)` : men ? `Right click: board the ${name}` : `Click: select the ${name}`, bad: false }
    if (s && h.team !== g.team) { const gun = g.ships.find((q) => q.kind === 'galleon'); return gun ? { text: `Right click: the ${gun.name} fires on the ${name}`, bad: true } : { text: `The ${s.name} has no guns  ·  Right click: sail there`, bad: false } }
    return null
  }

  // ---------------------------------------------------------------- drawn over the picture
  /** the outline and the name of a harbour's house, and the bar of what is built there */
  paint(c: CanvasRenderingContext2D, P: (x: number, y: number, z: number) => THREE.Vector3, shade: (g: CanvasRenderingContext2D, t: string, x: number, y: number, col?: string) => void, bar: (x: number, y: number, wd: number, f: number, col: string, hh?: number) => void) {
    const g = this.g, w = g.world
    for (const h of w.fleet.harbours) {
      const own = h.team === g.team, on = h === g.port, over = h === g.hoverPort, q = h.hut, at = q ?? { x: h.x, y: h.y, z: w.map.stand(h.x, h.y), yaw: 0 }
      if (q && (on || over)) {
        const cs = Math.cos(q.yaw), sn = Math.sin(q.yaw), m = 0.6
        c.strokeStyle = own ? (on ? 'rgba(140,235,120,.95)' : 'rgba(240,235,215,.75)') : `rgba(255,110,80,${on ? 0.95 : 0.6})`; c.lineWidth = on ? 2.5 : 1.5; c.beginPath()
        let ok = true
        for (const [x, z] of [[HUT.x0 - m, HUT.z0 - m], [HUT.x1 + m, HUT.z0 - m], [HUT.x1 + m, HUT.z1 + m], [HUT.x0 - m, HUT.z1 + m]]) { const X = q.x + x * cs + z * sn, Y = q.y + x * sn - z * cs, p = P(X, Y, w.map.stand(X, Y) + 0.15); if (p.z > 1) ok = false; c.lineTo(p.x, p.y) }
        c.closePath(); if (ok) c.stroke()
      }
      const busy = h.queue.length > 0 && (own || w.sight[g.team][w.seeCell(at.x, at.y)] === 1)
      if (!busy && !on && !over) continue
      const p = P(at.x, at.y, at.z + (q ? HUT.h + 1.5 : 7)); if (p.z > 1) continue
      c.textAlign = 'center'; c.font = '700 13px Roboto'
      if (!busy) { shade(c, own ? 'Harbour' : 'Enemy Harbour', p.x, p.y, own ? '#ffd97c' : '#ff8c72'); continue }
      const n = SHIPS[h.queue[0]].name
      bar(p.x, p.y, 110, Math.min(1, h.built), own ? '#f0b440' : '#e4553c', 7); shade(c, h.built >= 1 ? `${n}: waits for a berth` : `${n} ${Math.floor(h.built * 100)}%${h.queue.length > 1 ? `  +${h.queue.length - 1} queued` : ''}`, p.x, p.y - 6, own ? undefined : '#ffb3a2')
    }
    if (this.cross) { c.textAlign = 'center'; c.font = '700 14px Roboto'; shade(c, this.cross.text, innerWidth / 2, innerHeight / 2 + 34, this.cross.bad ? '#ff8c72' : '#ffd97c') }
  }
}
