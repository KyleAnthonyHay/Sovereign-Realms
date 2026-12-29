// The burning shot breaks apart (VLCatapult.cpp: Shatter, Flash, TickShards): its burning pieces fly out, spring off what
// they strike and burn away, and for a moment the blow lights the ground. A picture only; nothing here touches the battle.
import { ME } from '../core/me.ts'
import type { World } from '../sim/world.ts'
import { Lines, WALL } from '../sim/line.ts'
import type { Day } from './day.ts'
import type { Fx } from './fx.ts'
import type { Lamps } from './lamps.ts'
import { PIECES } from './coals.ts'

/** what a Catapult Tower throws, against a catapult's shot */
export const BIG = 3
/** pieces of a boulder and of a shot, how many in the air at once, seconds they burn (.8 to 1.2 of it), the last of it in which they burn away */
const COUNT = [6, 11], MOST = 48, SECONDS = 2.6, FADE = 0.7, FALL = 15
/** the shot and the boulder, metres across; a piece's half against that */
const SIZE = [0.42 * 1.33, 1.33], HALF = 0.12
/** a flash: up in so many seconds, down by half in a ninth of one */
const RISE = 0.045, DOWN = 0.16
interface Bit { kind: number; x: number; y: number; z: number; vx: number; vy: number; vz: number; q: [number, number, number, number]; ax: number; az: number; spin: number; s: number; r: number; t: number; T: number; hops: number; rest: boolean; flame: number; seed: number }
const rnd = Math.random, between = (a: number, b: number) => a + rnd() * (b - a)

export class Bursts {
  private bits: Bit[] = []
  private flashes: { x: number; y: number; z: number; big: boolean; t: number }[] = []
  private lines: Lines | null = null; private of: World | null = null
  clear() { this.bits.length = this.flashes.length = 0; this.lines = this.of = null }
  /** three's axes; (wx, wz): the way it came */
  throw(x: number, y: number, z: number, wx: number, wz: number, big: boolean) {
    if (this.flashes.length > 2) this.flashes.shift()
    this.flashes.push({ x, y: y + (big ? 4 : 3), z, big, t: 0 })
    const k = big ? 1 : 0, n = Math.min(COUNT[k], MOST - this.bits.length), l = Math.hypot(wx, wz) || 1, from = rnd() * 6.283, soft = big ? 1 : 0.7
    for (let i = 0; i < n; i++) {
      // all round, each its own share of up: most of them low and wide, a few high; and on with the shot
      const a = from + ((i + rnd() * 0.8) * 6.283) / n, sx = Math.cos(a), sz = Math.sin(a), lift = rnd() ** 2, out = 1 - 0.6 * lift, up = 0.45 + 1.1 * lift, v = (between(4.2, 9.8) * soft) / Math.hypot(out, up), on = (between(1.4, 4.6) * soft) / l
      const s = SIZE[k] * between(1, 1.35), r = HALF * s, h = rnd() * 3.14, ux = rnd() - 0.5, uy = rnd() - 0.5, uz = rnd() - 0.5, ul = Math.sin(h) / (Math.hypot(ux, uy, uz) || 1)
      this.bits.push({ kind: i % PIECES, x: x + sx * 0.2 * (big ? 1 : 0.42), y: y + r + 0.12, z: z + sz * 0.2 * (big ? 1 : 0.42), vx: sx * out * v + wx * on, vy: up * v, vz: sz * out * v + wz * on, q: [ux * ul, uy * ul, uz * ul, Math.cos(h)], ax: sz, az: -sx, spin: between(4.5, 11.2), s, r, t: 0, T: SECONDS * between(0.8, 1.2), hops: 0, rest: false, flame: i < (big ? 3 : 1) ? (big ? 0.9 : 0.5) : 0, seed: rnd() })
    }
  }
  update(world: World, lamps: Lamps, fx: Fx, day: Day, fog: boolean, dt: number) {
    for (let i = this.flashes.length - 1; i >= 0; i--) {
      const f = this.flashes[i]; f.t += dt
      if (f.t > 0.9) { this.flashes.splice(i, 1); continue }
      // (the flash itself, and under it the ball of fire's own light, which lasts as long as the ball)
      const k = f.t < RISE ? f.t / RISE : Math.exp(-(f.t - RISE) / DOWN), fire = Math.max(0, 1 - f.t / (f.big ? 0.9 : 0.6)), dark = 0.55 + 0.45 * day.dark
      lamps.light(f.x, f.y, f.z, 7.5 * k * dark * (f.big ? 1 : 0.45) + (f.big ? 1.5 : 0.5) * fire * (0.2 + 0.8 * day.dark), f.big ? 32 : 22, 0.5)
    }
    if (!this.bits.length) return
    if (this.of !== world) { this.of = world; this.lines = new Lines(world) }
    const W = this.lines!, map = world.map, d = Math.min(dt, 0.05)
    for (let i = this.bits.length - 1; i >= 0; i--) {
      const b = this.bits[i]; b.t += dt
      if (b.t >= b.T) { this.bits[i] = this.bits[this.bits.length - 1]; this.bits.pop(); continue }
      if (!b.rest) {
        b.vy -= FALL * d
        const nx = b.x + b.vx * d, ny = b.y + b.vy * d, nz = b.z + b.vz * d, g = map.stand(nx, -nz) + b.r
        let ax = 0, ay = 0, az = 0
        if (ny <= g && b.vy < 0) { ay = 1; b.x = nx; b.z = nz; b.y = g } else {
          W.along(b.x, -b.z, nx, -nz)
          if (W.at(nx, -nz, ny - b.r) === WALL && W.at(b.x, -b.z, b.y) !== WALL) { if (W.at(b.x, -b.z, ny - b.r) === WALL) ay = b.vy < 0 ? 1 : 0; if (!ay) { const v = Math.hypot(b.vx, b.vz) || 1; ax = -b.vx / v; az = -b.vz / v } } else { b.x = nx; b.y = ny; b.z = nz }
        }
        const into = b.vx * ax + b.vy * ay + b.vz * az
        if (into < 0) {
          // a third of its speed back off what it struck, half of what it had along it, and it rolls that way
          const sx = b.vx - ax * into, sy = b.vy - ay * into, sz = b.vz - az * into, sl = Math.hypot(sx, sy, sz)
          b.vx = sx * 0.5 - ax * into * 0.3; b.vy = sy * 0.5 - ay * into * 0.3; b.vz = sz * 0.5 - az * into * 0.3
          if (ay && sl > 0.05) { b.ax = sz / sl; b.az = -sx / sl }
          b.spin = Math.min(b.spin * 0.6, sl / Math.max(b.r, 0.04)); b.hops++
          if (b.hops >= 3 || (ay && Math.hypot(b.vx, b.vy, b.vz) < 1.5)) b.rest = true
        }
        const h = b.spin * d * 0.5, sn = Math.sin(h), cs = Math.cos(h), px = b.ax * sn, pz = b.az * sn, [x, y, z, w] = b.q
        b.q[0] = cs * x + px * w - pz * y; b.q[1] = cs * y + pz * x - px * z; b.q[2] = cs * z + pz * w + px * y; b.q[3] = cs * w - px * x - pz * z
        // (into the water: it is out, and gone under)
        if (map.water(b.x, -b.z) > b.y + b.r) b.T = Math.min(b.T, b.t + 0.05)
      }
      const left = Math.min(1, (b.T - b.t) / FADE)
      if (fog && !world.spots1(ME.team, b.x, -b.z)) continue
      fx.coals.put(b.kind, b.x, b.y - b.r * 0.6 * (1 - left), b.z, b.s * Math.sqrt(left), b.q[0], b.q[1], b.q[2], b.q[3])
      if (b.flame && left >= 1) { lamps.flame(b.x, b.y + b.r * 0.5, b.z, b.flame, b.seed); if (rnd() < dt * 10) fx.ember(b.x, b.y, b.z) }
    }
  }
}
