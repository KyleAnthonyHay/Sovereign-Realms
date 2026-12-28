// All that moves on the water's face, in one place: ripples, rings, wakes, wading and what hulls do to the sea.
import * as THREE from 'three'
import type { Ship } from '../sim/fleet.ts'
import type { World } from '../sim/world.ts'
import type { Fx } from './fx.ts'
import { Rings } from './rings.ts'
import { Ripples } from './ripples.ts'
import { Wade } from './wade.ts'
import { Wakes } from './wakes.ts'

/** what the water about one hull remembers */
interface Hull { spray: number; ahead: number; was: number; yaw: number; slop: number; docked: boolean }
export class SeaFx {
  readonly rings: Rings
  readonly ripples: Ripples
  readonly wakes: Wakes
  readonly wade = new Wade()
  private hulls = new Map<number, Hull>()
  private fx: Fx
  private world: World | null = null
  private drawn = new Map<number, { x: number; y: number; yaw: number }>()
  constructor(gl: THREE.WebGLRenderer, scene: THREE.Scene, fx: Fx) {
    this.rings = new Rings(scene); this.ripples = new Ripples(gl); this.wakes = new Wakes(scene); this.fx = fx
    fx.wet = (x, y, z, k) => { this.rings.ring(x, y, z, 0.4 * k, 3 * k, 1.3, 0.7, 0.3); this.rings.ring(x, y, z, 0.2 * k, 1.5 * k, 1.8, 0.5, 1); this.ripples.disc(x, z, 1.1 * k, 0.5 / Math.max(1, k * k), 0.8 / Math.max(1, k)) }
  }
  fresh() { this.rings.clear(); this.ripples.fresh(); this.wakes.clear(); this.wade.fresh(); this.hulls.clear() }
  begin(world: World) { this.world = world; this.wakes.begin(); this.drawn.clear() }
  /** a hull as it is drawn in this picture, d metres off */
  hull(s: Ship, x: number, y: number, yaw: number, d: number, dt: number, sinking: number) {
    if (dt <= 0) return
    let h = this.hulls.get(s.id)
    if (!h) this.hulls.set(s.id, (h = { spray: 2 + Math.random() * 3, ahead: 0, was: 0, yaw, slop: 0, docked: !!s.dock || s.landed }))
    const p = s.plan, R = this.ripples, c = Math.cos(yaw), n = Math.sin(yaw), v = s.dead ? 0 : s.speed, X = (a: number, b: number) => x + c * a + n * b, Z = (a: number, b: number) => -(y + n * a - c * b)
    this.drawn.set(s.id, { x, y, yaw }); this.wakes.offer(s, d)
    // spray off the stem at full way, well clear of the land
    if (v > 5.9 && !s.astern && !s.dock && (h.spray -= dt) <= 0) {
      h.spray = 2.4 + Math.random() * 2.6
      if (d < 200 && !this.world?.fleet.sea.nearestLand(x + c * p.stemX, y + n * p.stemX, 12)) { const a = p.stemX - 0.6; for (const q of [-1, 1]) this.fx.drops(X(a, q * 0.35), 0.25, Z(a, q * 0.35), 9, 3, c * 2 + n * q * 2, -n * 2 + c * q * 2); this.fx.spray(X(a, 0), 0.25, Z(a, 0), 0.6) }
    }
    const docked = !!s.dock || s.landed
    if (docked && !h.docked) h.slop = 1.2
    h.docked = docked
    let turn = (yaw - h.yaw) / dt; if (Math.abs(yaw - h.yaw) > 3) turn = 0
    h.yaw = yaw; h.slop -= dt
    if (h.was > 3 && v < h.was - 0.01 && v < 3) h.ahead = 1.6
    h.ahead -= dt; h.was = v
    if (d > 170 || !R.near(x, -y, p.stemX)) return
    const hb = p.hb, k = dt * 60 / 60
    if (sinking > 0) { for (let i = 0; i < 2; i++) { const a = p.sternX + Math.random() * (p.stemX - p.sternX), b = (Math.random() * 2 - 1) * hb; R.disc(X(a, b), Z(a, b), 1.2 + Math.random(), (Math.random() - 0.4) * 2.2 * k, 7 * k * sinking) } return }
    const w = Math.min(1, v / p.cruise)
    if (v > 0.4) {
      const f = s.astern ? -1 : 1, bow = f > 0 ? p.stemX - 1.2 : p.sternX + 0.6, aft = f > 0 ? p.sternX + 0.6 : p.stemX - 1.2
      for (const q of [-1, 1]) { R.stir(X(bow - f * 0.6, q * hb * 0.35), Z(bow - f * 0.6, q * hb * 0.35), 1.7, 0.75, c, -n, 2.4 * w * k, 2.2 * w * k); R.stir(X(bow - f * 4.5, q * hb * 1.02), Z(bow - f * 4.5, q * hb * 1.02), 2.4, 0.5, c, -n, 1.1 * w * k, 1.3 * w * k) }
      R.stir(X(aft, 0), Z(aft, 0), 1.6, hb * 0.7, c, -n, -2 * w * k, 2.4 * w * k)
    }
    // her ends push the water aside as she swings
    if (Math.abs(turn) > 0.052) { const g = Math.min(1, Math.abs(turn) / 0.7), q = turn > 0 ? -1 : 1; R.stir(X(p.stemX - 3, q * hb), Z(p.stemX - 3, q * hb), 3, 0.6, c, -n, 1.7 * g * k, 1.8 * g * k); R.stir(X(p.sternX + 3, -q * hb), Z(p.sternX + 3, -q * hb), 3, 0.6, c, -n, 1.7 * g * k, 1.8 * g * k) }
    if (h.ahead > 0) R.stir(X(p.stemX + 1 + (1.6 - h.ahead) * 3, 0), Z(p.stemX + 1 + (1.6 - h.ahead) * 3, 0), 0.7, 2.2, c, -n, 1.4 * k * h.ahead, 0.5 * k)
    if (h.slop > 0 && s.landed) { const q = s.planks[0]?.side ?? 1; for (let i = 0; i < 2; i++) { const a = p.sternX * 0.7 + Math.random() * (p.stemX - p.sternX) * 0.7; R.disc(X(a, q * (hb + 0.4)), Z(a, q * (hb + 0.4)), 0.8, 2.4 * k * Math.sin(h.slop * 9), 4 * k) } }
    // (a hull at rest: the sea laps at it)
    if (v < 0.4) { const q = Math.random() < 0.5 ? 1 : -1, a = p.sternX * 0.8 + Math.random() * (p.stemX - p.sternX) * 0.8; R.disc(X(a, q * hb), Z(a, q * hb), 0.5, 0.35 * k * (Math.random() - 0.3) * 8, 0.6 * k) }
  }
  update(gl: THREE.WebGLRenderer, k: number, dt: number, cam: { x: number; y: number; z: number }, focus: THREE.Vector3, span: number, amount: number) {
    const w = this.world!
    this.wade.update(w, k, dt, cam, amount, this.fx, this.rings, this.ripples)
    this.wakes.update(w.time - (1 - k) * 0.05, dt, (s) => this.drawn.get(s.id)!)
    this.rings.update(dt); this.ripples.update(gl, focus, span, dt)
    if (this.hulls.size > w.ships.length + 12) for (const id of this.hulls.keys()) if (!w.ship(id)) this.hulls.delete(id)
  }
}
