// Troops, horses and heroes in the water: what each stride throws up, near and far (after UVLWaterGen2::TickTroops).
import { ME } from '../core/me.ts'
import type { World } from '../sim/world.ts'
import type { Fx } from './fx.ts'
import type { Rings } from './rings.ts'
import type { Fluid } from './fluid.ts'

const clamp = (v: number, a: number, b: number) => Math.max(a, Math.min(b, v))
const RING = [1, 0, 0.7071, 0.7071, 0, 1, -0.7071, 0.7071, -1, 0, -0.7071, -0.7071, 0, -1, 0.7071, -0.7071]
interface Feet { next: number; dry: number; wet: boolean }
/** so many a second, so many at once */
class Tap { private n: number; private rate: number; private top: number; constructor(rate: number, top: number) { this.rate = rate; this.top = this.n = top } tick(dt: number) { this.n = Math.min(this.top, this.n + this.rate * dt) } take() { if (this.n < 1) return false; this.n--; return true } }

export class Wade {
  private feet = new Map<number, Feet>(); private _f = { x: 0, z: 0 }
  private near = new Tap(30, 12); private mid = new Tap(36, 14); private far = new Tap(24, 10); private into = new Tap(8, 4)
  fresh() { this.feet.clear() }
  update(world: World, k: number, dt: number, cam: { x: number; y: number; z: number }, amount: number, fx: Fx, rings: Rings, rip: Fluid) {
    if (dt <= 0) return
    this.near.tick(dt * amount); this.mid.tick(dt * amount); this.far.tick(dt * amount); this.into.tick(dt)
    const m = world.map, now = world.time
    for (const u of world.units) {
      if (u.dead || u.rider || u.on || u.jump > 0.3) continue
      const lv = m.water(u.x, u.y), x = u.px + (u.x - u.px) * k, y = u.py + (u.y - u.py) * k, z = u.pz + (u.z - u.pz) * k
      if (lv < -50) { const f = this.feet.get(u.id); if (f?.wet) { f.wet = false; f.dry = now } this.wash(world, u, x, y, z, cam, dt, rip); continue }
      const deep = lv - z
      const d = Math.hypot(x - cam.x, z - cam.y, -y - cam.z)
      if (d > 340) continue
      let f = this.feet.get(u.id); if (!f) this.feet.set(u.id, (f = { next: 0, dry: -9, wet: deep >= 0.05 }))
      if (deep < 0.05 || deep > 1.4) { if (f.wet) { f.wet = false; f.dry = now } this.wash(world, u, x, y, z, cam, dt, rip); continue }
      if (u.team !== ME.team && !world.sees(ME.team, u)) continue
      const v = Math.hypot(u.vx, u.vy), size = 0.85 + 0.35 * clamp((deep - 0.2) / 0.55, 0, 1), big = u.r.mount ? 1.5 : 1, fresh = !f.wet && now - f.dry > 1.2
      f.wet = true
      // the water itself answers within 60 m (WadeDistance): the legs are a point that goes through it, a horse's a greater one. A river
      // runs past one who stands in it, parts round his legs and closes behind them (near by, in water over the ankle)
      if (d < 60 && rip.near(x, -y)) {
        const cur = rip.current(x, -y, this._f), still = v <= 0.22, rx = (still ? 0 : u.vx) - cur.x, rz = (still ? 0 : -u.vy) - cur.z
        // (one leg, then the other)
        const side = still ? 0 : Math.sin(now * 8.3 + u.id) * 0.16 * big / v
        if (!still || (d < 30 && deep >= 0.15)) rip.point(x + u.vy * side, -y + u.vx * side, 0.28 * big * (still ? 0.8 : 1), rx, rz, dt, 0.7 + 0.5 * size, still ? 1 : 0.6)
      }
      if (fresh && d <= 150 && v > 0.45 && this.into.take()) { this.enter(fx, rings, rip, x, lv, -y, size * big, d); f.next = now + 0.3; continue }
      if (v <= 0.45 || now < f.next) continue
      const pace = clamp(3.3 / v, 0.7, 1.8) * (0.85 + Math.random() * 0.35)
      if (d <= 45) {
        f.next = now + 0.38 * pace
        if (!this.near.take()) continue
        const s = size * big, a = Math.atan2(-u.vy, u.vx), px = x + Math.cos(a) * 0.2, pz = -y + Math.sin(a) * 0.2
        rings.ring(px, lv, pz, 0.18 * s, 0.85 * s, 0.75, 0.55, 0.34); rip.disc(px, pz, 0.3 * s, -0.06 * s, 0.3)
        fx.drops(px, lv + 0.05, pz, 4, 1.5 * s, Math.cos(a) * v * 0.35, Math.sin(a) * v * 0.35); if (v > 2.2) fx.wisp(px, lv + 0.16, pz)
      } else if (d <= 150) { f.next = now + 0.8 * pace; if (this.mid.take()) rings.ring(x, lv, -y, 0.25, 0.9 * size * big * clamp(d / 55, 1, 2.4), 1.1, 0.5, 0.4) }
      else { f.next = now + 1.5 * pace; if (this.far.take()) rings.ring(x, lv, -y, 0.4, 0.8 * size * clamp(d / 70, 2, 4.5), 1.6, 0.32, 0.6) }
    }
    if (this.feet.size > world.units.length + 60) for (const id of this.feet.keys()) if (!world.unit(id)) this.feet.delete(id)
  }
  /** on the sand the waves run over (the original's ShoreStep): one who walks within 2.2 m of water that lies about level with his feet
   *  (22 cm under them to 95 over), within 40 m of the eye, stirs that water too, with a smaller point. Our water lives only where the bed
   *  lies under it, so the point is set where that water begins, not under his feet */
  private wash(world: World, u: World['units'][number], x: number, y: number, z: number, cam: { x: number; y: number; z: number }, dt: number, rip: Fluid) {
    if (Math.abs(x - cam.x) > 40 || Math.abs(-y - cam.z) > 40 || !rip.near(x, -y, 2.2) || (u.team !== ME.team && !world.sees(ME.team, u))) return
    const v2 = u.vx * u.vx + u.vy * u.vy; if (v2 <= 0.0484 || Math.hypot(x - cam.x, z - cam.y, -y - cam.z) >= 40) return
    const m = world.map; let best = 1e9, bx = 0, by = 0
    for (let n = 0; n < 16; n++) {
      const r = n < 8 ? 1.1 : 2.2, px = x + RING[(n & 7) * 2] * r, py = y + RING[(n & 7) * 2 + 1] * r, W = m.water(px, py); if (W < -50) continue
      const e = W - z; if (e > -0.22 && e < 0.95 && Math.abs(e) < Math.abs(best) - 1e-6 && m.ground(px, py) < W - 0.07) { best = e; bx = px; by = py }
    }
    if (best > 1e8) return
    rip.point(bx, -by, 0.28 * (u.r.mount ? 1.5 : 1) * (best < 0.05 ? 0.7 : 1), u.vx, -u.vy, dt, 0.7, 0.6)
  }
  private enter(fx: Fx, rings: Rings, rip: Fluid, x: number, y: number, z: number, s: number, d: number) {
    rings.ring(x, y, z, 0.3 * s, 1.5 * s * clamp(d / 55, 1, 2), 0.95, 0.7, 0.36); rip.disc(x, z, 0.5 * s, -0.07, 0.45)
    if (d < 70) { fx.drops(x, y + 0.05, z, 8, 2.3 * s, 0, 0); fx.wisp(x, y + 0.2, z) }
  }
}
