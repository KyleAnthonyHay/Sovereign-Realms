// Troops, horses and heroes in the water: what each stride throws up, near and far (after UVLWaterGen2::TickTroops).
import { ME } from '../core/me.ts'
import type { World } from '../sim/world.ts'
import type { Fx } from './fx.ts'
import type { Rings } from './rings.ts'
import type { Ripples } from './ripples.ts'

const clamp = (v: number, a: number, b: number) => Math.max(a, Math.min(b, v))
interface Feet { next: number; dry: number; wet: boolean }
/** so many a second, so many at once */
class Tap { private n: number; private rate: number; private top: number; constructor(rate: number, top: number) { this.rate = rate; this.top = this.n = top } tick(dt: number) { this.n = Math.min(this.top, this.n + this.rate * dt) } take() { if (this.n < 1) return false; this.n--; return true } }

export class Wade {
  private feet = new Map<number, Feet>()
  private near = new Tap(30, 12); private mid = new Tap(36, 14); private far = new Tap(24, 10); private into = new Tap(8, 4)
  fresh() { this.feet.clear() }
  update(world: World, k: number, dt: number, cam: { x: number; y: number; z: number }, amount: number, fx: Fx, rings: Rings, rip: Ripples) {
    if (dt <= 0) return
    this.near.tick(dt * amount); this.mid.tick(dt * amount); this.far.tick(dt * amount); this.into.tick(dt)
    const m = world.map, now = world.time
    for (const u of world.units) {
      if (u.dead || u.rider || u.on || u.jump > 0.3) continue
      const lv = m.water(u.x, u.y); if (lv < -50) { const f = this.feet.get(u.id); if (f?.wet) { f.wet = false; f.dry = now } continue }
      const x = u.px + (u.x - u.px) * k, y = u.py + (u.y - u.py) * k, z = u.pz + (u.z - u.pz) * k, deep = lv - z
      const d = Math.hypot(x - cam.x, z - cam.y, -y - cam.z)
      if (d > 340) continue
      let f = this.feet.get(u.id); if (!f) this.feet.set(u.id, (f = { next: 0, dry: -9, wet: deep >= 0.05 }))
      if (deep < 0.05 || deep > 1.4) { if (f.wet) { f.wet = false; f.dry = now } continue }
      if (u.team !== ME.team && !world.sees(ME.team, u)) continue
      const v = Math.hypot(u.vx, u.vy), size = 0.85 + 0.35 * clamp((deep - 0.2) / 0.55, 0, 1), big = u.r.mount ? 1.5 : 1, fresh = !f.wet && now - f.dry > 1.2
      f.wet = true
      // the water itself answers, while it is looked at from near by: a push before the legs, a trail of foam behind
      if (d < 75 && rip.near(x, -y)) {
        if (v > 0.45) { const c = u.vx / v, s = -u.vy / v, side = Math.sin(now * 9 + u.id) * 0.13; rip.stir(x + c * 0.25 - s * side, -y + s * 0.25 + c * side, 0.3 * big, 0.26 * big, c, s, Math.min(2.4, v) * 0.55 * dt * size, 2.6 * dt * size); rip.disc(x - c * 0.35, -y - s * 0.35, 0.34 * big, -0.5 * dt * v * 0.4, 0.95 * dt) }
        // (one who stands in a current parts it)
        else if (lv > 0.13 && d < 30) rip.disc(x, -y, 0.34 * big, 0.25 * dt * Math.sin(now * 7 + u.id), 0.7 * dt)
      }
      if (fresh && d <= 150 && v > 0.45 && this.into.take()) { this.enter(fx, rings, rip, x, lv, -y, size * big, d); f.next = now + 0.3; continue }
      if (v <= 0.45 || now < f.next) continue
      const pace = clamp(3.3 / v, 0.7, 1.8) * (0.85 + Math.random() * 0.35)
      if (d <= 45) {
        f.next = now + 0.38 * pace
        if (!this.near.take()) continue
        const s = size * big, a = Math.atan2(-u.vy, u.vx), px = x + Math.cos(a) * 0.2, pz = -y + Math.sin(a) * 0.2
        rings.ring(px, lv, pz, 0.18 * s, 0.85 * s, 0.75, 0.55, 0.34)
        fx.drops(px, lv + 0.05, pz, 4, 1.5 * s, Math.cos(a) * v * 0.35, Math.sin(a) * v * 0.35); if (v > 2.2) fx.wisp(px, lv + 0.16, pz)
      } else if (d <= 150) { f.next = now + 0.8 * pace; if (this.mid.take()) rings.ring(x, lv, -y, 0.25, 0.9 * size * big * clamp(d / 55, 1, 2.4), 1.1, 0.5, 0.4) }
      else { f.next = now + 1.5 * pace; if (this.far.take()) rings.ring(x, lv, -y, 0.4, 0.8 * size * clamp(d / 70, 2, 4.5), 1.6, 0.32, 0.6) }
    }
    if (this.feet.size > world.units.length + 60) for (const id of this.feet.keys()) if (!world.unit(id)) this.feet.delete(id)
  }
  private enter(fx: Fx, rings: Rings, rip: Ripples, x: number, y: number, z: number, s: number, d: number) {
    rings.ring(x, y, z, 0.3 * s, 1.5 * s * clamp(d / 55, 1, 2), 0.95, 0.7, 0.36); rip.disc(x, z, 0.55 * s, 0.16, 0.5)
    if (d < 70) { fx.drops(x, y + 0.05, z, 8, 2.3 * s, 0, 0); fx.wisp(x, y + 0.2, z) }
  }
}
