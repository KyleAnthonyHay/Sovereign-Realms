// Day and night: one circle of the sky in twenty minutes, the moon across it from the sun. Only for the eye: the battle does not know the hour.
// The hours, the sun's path and the hand-over from sun to moon are the original's (VLDayNight.cpp).
import * as THREE from 'three'
import { G } from './shade.ts'

export const CYCLE = 1200, DAY = 600
/** the hours by name, seconds after sunrise */
export const HOURS = { Dawn: 14, Noon: 300, Golden: 548, Dusk: 592, Night: 780 } as const
/** a battle begins in the forenoon */
export const START = 210

const smooth = (a: number, b: number, x: number) => { const t = Math.min(1, Math.max(0, (x - a) / (b - a))); return t * t * (3 - 2 * t) }
type C = [number, number, number]
/** what the light is, by the sun's height in degrees; between two rows it eases from one to the other */
interface Row { e: number; sky: C; ground: C; haze: C; zenith: C; cloud: C; veil: C; rimA: C; rimB: C; exp: number; far: number }
const ROWS: Row[] = [
  { e: -7, sky: [0.135, 0.2, 0.37], ground: [0.065, 0.085, 0.13], haze: [0.045, 0.075, 0.14], zenith: [0.009, 0.02, 0.055], cloud: [0.10, 0.14, 0.22], veil: [0.17, 0.22, 0.34], rimA: [0.36, 0.58, 1.02], rimB: [0.17, 0.29, 0.56], exp: 1.12, far: 1500 },
  { e: -2, sky: [0.62, 0.53, 0.7], ground: [0.33, 0.25, 0.26], haze: [0.36, 0.27, 0.32], zenith: [0.05, 0.085, 0.21], cloud: [0.42, 0.32, 0.38], veil: [0.42, 0.4, 0.5], rimA: [0.9, 0.62, 0.55], rimB: [0.2, 0.33, 0.68], exp: 1.05, far: 1400 },
  { e: 3, sky: [0.92, 0.72, 0.72], ground: [0.52, 0.37, 0.25], haze: [0.74, 0.52, 0.38], zenith: [0.13, 0.22, 0.46], cloud: [1.0, 0.68, 0.46], veil: [0.78, 0.7, 0.68], rimA: [1.6, 0.96, 0.4], rimB: [0.26, 0.43, 0.9], exp: 0.98, far: 1400 },
  { e: 12, sky: [0.8, 0.7, 0.76], ground: [0.48, 0.36, 0.22], haze: [0.74, 0.66, 0.58], zenith: [0.15, 0.31, 0.63], cloud: [1.02, 0.86, 0.68], veil: [0.92, 0.89, 0.86], rimA: [1.55, 1.0, 0.46], rimB: [0.29, 0.48, 1.0], exp: 0.95, far: 1400 },
  { e: 30, sky: [0.5, 0.66, 0.92], ground: [0.36, 0.33, 0.22], haze: [0.62, 0.74, 0.84], zenith: [0.16, 0.38, 0.74], cloud: [0.95, 0.97, 1.02], veil: [1, 1, 1], rimA: [1.5, 1.02, 0.5], rimB: [0.3, 0.5, 1.05], exp: 0.92, far: 1400 },
]
const NOON: C = [2.75, 2.3, 1.62], GOLD: C = [3.9, 2.05, 0.86], MOON: C = [0.33, 0.47, 0.76]

export class Day {
  /** seconds after sunrise */
  time = START
  /** 0 by day .. 1 when the night is whole */
  dark = 0
  /** 1 by day .. 0 at night: what the torches go by */
  light = 1
  /** the sun's height, degrees */
  high = 55
  private peak: number
  private noon = new THREE.Vector3()
  private rise = new THREE.Vector3(0, 0, -1)
  private sun = new THREE.Vector3()
  private to = new THREE.Vector3()
  private was = -1e9
  /** `built`: the way to the sun as the map was made */
  constructor(built: THREE.Vector3) {
    this.peak = Math.asin(built.y)
    const side = built.x >= 0 ? 1 : -1
    this.noon.set(side * Math.cos(this.peak), Math.sin(this.peak), 0)
  }
  private place(t: number) {
    const day = t < DAY, x = day ? t / DAY : (t - DAY) / (CYCLE - DAY), P = this.peak
    const up = P * Math.max(0, Math.sin(Math.PI * x)) * (1 + 0.42 * Math.cos(Math.PI * x) ** 2)
    const quarter = Math.asin(Math.min(1, Math.sin(up) / Math.sin(P))), round = (x <= 0.5 ? quarter : Math.PI - quarter) + (day ? 0 : Math.PI)
    return this.sun.copy(this.rise).multiplyScalar(Math.cos(round)).addScaledVector(this.noon, Math.sin(round)).normalize()
  }
  /** sets the light for this hour; true when the shadows must be drawn anew. `step`: how far the sun goes before they are, degrees */
  set(time: number, step: number) {
    const t = this.time = ((time % CYCLE) + CYCLE) % CYCLE
    if (Math.abs(t - this.was) < 0.04) return false
    this.was = t
    const sun = this.place(t), e = this.high = (Math.asin(sun.y) * 180) / Math.PI
    this.dark = 1 - smooth(-5, 1, e); this.light = smooth(-6, 8, e)
    const v = G
    v.uSunAt.value.copy(sun); v.uDark.value = this.dark
    // the sun's own light goes as it touches the horizon, the moon's comes as it climbs away from it
    if (e > -0.8) {
      const k = smooth(-0.8, 4, e) * (0.86 + 0.14 * smooth(6, 30, e)), g = 1 - smooth(7, 27, e)
      v.uSunCol.value.setRGB(...mix(NOON, GOLD, g)).multiplyScalar(k)
    } else v.uSunCol.value.setRGB(...MOON).multiplyScalar(smooth(0.8, 6, -e) * (1.25 - 0.25 * smooth(8, 26, -e)))
    let i = 0; while (i < ROWS.length - 2 && e > ROWS[i + 1].e) i++
    const a = ROWS[i], b = ROWS[i + 1], k = smooth(a.e, b.e, e)
    for (const [u, n] of [[v.uSky, 'sky'], [v.uGround, 'ground'], [v.uHaze, 'haze'], [v.uZenith, 'zenith'], [v.uCloud, 'cloud'], [v.uVeil, 'veil'], [v.uRimA, 'rimA'], [v.uRimB, 'rimB']] as const) u.value.setRGB(...mix(a[n], b[n], k))
    v.uExposure.value = a.exp + (b.exp - a.exp) * k; v.uHazeFar.value = a.far + (b.far - a.far) * k
    // (a light that turned every frame would redraw every shadow every frame)
    this.to.copy(sun); if (e <= -0.8) this.to.negate()
    if (this.to.dot(v.uSun.value) > Math.cos((step * Math.PI) / 180)) return false
    v.uSun.value.copy(this.to)
    return true
  }
}
const mix = (a: C, b: C, k: number): C => [a[0] + (b[0] - a[0]) * k, a[1] + (b[1] - a[1]) * k, a[2] + (b[2] - a[2]) * k]
