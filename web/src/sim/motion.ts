// VLKing, VLTroop and RiderStep. Distances are metres. Only steering by hand takes a fractional stick.
import { hyp } from '../core/det.ts'
import { DT, type Unit } from './world.ts'

export const launch = (u: Unit) => u.r.siege ? 0 : u.r.hero ? 6.16 : 5.92
export const rate = (u: Unit, brake: boolean) => u.kind === 'spy' ? (brake ? 38 : 36) : u.r.hero ? 24 * u.r.run / 7.6 : 24

export function steer(u: Unit, x: number, y: number, stick: number) {
  const air = u.jump > 0, speed = hyp(u.vx, u.vy), wish = hyp(x, y), drag = air ? (u.on ? 0.055 : 0.5) : 8
  if (!wish) {
    if (!speed) return
    const brake = air ? (u.on ? 27.5 : 0) : rate(u, true)
    let v = speed
    for (let i = 0; i < 4; i++) v = Math.max(0, v - (v * drag * 2 + brake) * DT / 4)
    u.vx *= v / speed; u.vy *= v / speed
    return
  }
  const a = x / wish, b = y / wish, limit = wish * stick
  const accel = rate(u, false) * stick * (air && !u.on && speed > 0.25 ? 0.9 : 1)
  u.vx += (a * speed - u.vx) * drag * DT + a * accel * DT
  u.vy += (b * speed - u.vy) * drag * DT + b * accel * DT
  const v = hyp(u.vx, u.vy), max = Math.max(limit, speed - (air ? 0 : (rate(u, true) + speed * drag * 2) * DT))
  if (v > max) { u.vx *= max / v; u.vy *= max / v }
}
