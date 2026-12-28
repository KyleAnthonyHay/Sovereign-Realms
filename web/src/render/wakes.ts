// The white water a hull leaves: a V off the bow, a band astern, lace-like and flat on the sea, that spreads and thins with
// age (after UVLWaterFX::TickShips); one mesh for them all.
import * as THREE from 'three'
import type { Ship } from '../sim/fleet.ts'
import { material } from './shade.ts'

const SHIPS = 12, POINTS = 26, AGE = 6.5, STEP = AGE / (POINTS - 2)
const VS = /* glsl */ `attribute vec4 aK; varying vec4 vK; varying vec3 wP;
void main(){ vK = aK; wP = position; gl_Position = projectionMatrix * viewMatrix * vec4(position, 1.); gl_Position.z -= .0003 * gl_Position.w; }`
// aK: across (-1..1), age 0..1, strength, 0 = an arm of the V, 1 = the band astern
const FS = /* glsl */ `varying vec4 vK; varying vec3 wP;
void main(){
  vec2 g = wP.xz; float n = texture2D(uNoise, g * .19).g * .5 + texture2D(uNoise, g * .43 + uTime * .006).r * .5, old = vK.y;
  float e = 1. - abs(vK.x) - (n - .5) * .5, a = smoothstep(0., .45, e);
  float thin = mix(.34, .66, smoothstep(0., .9, old)) - (vK.w < .5 ? .05 * smoothstep(.4, .9, vK.x) : 0.);
  a *= smoothstep(thin, thin + .17, n + .1 * (1. - old)) * vK.z * (1. - old) * smoothstep(0., .03, old + .012);
  if (a < .012) discard;
  vec3 c = vec3(.9, .97, 1.) * (uSunCol * .34 * (.4 + .6 * lit(wP, vec3(0., 1., 0.), 1.)) + uSky * .5);
  gl_FragColor = vec4(finish(c, wP).rgb, a);
}`
interface Trail { x: Float32Array; y: Float32Array; c: Float32Array; s: Float32Array; t: Float32Array; v: Float32Array; n: number; full: number; seen: number }
export class Wakes {
  private trails = new Map<number, Trail>()
  private geo = new THREE.BufferGeometry()
  private mesh: THREE.Mesh
  private pos = new Float32Array(SHIPS * 3 * POINTS * 2 * 3)
  private kin = new Float32Array(SHIPS * 3 * POINTS * 2 * 4)
  private nv = 0
  private strips = 0
  private near: { s: Ship; d: number }[] = []
  constructor(scene: THREE.Scene) {
    const idx: number[] = []
    for (let r = 0; r < SHIPS * 3; r++) for (let i = 0; i + 1 < POINTS; i++) { const v = (r * POINTS + i) * 2; idx.push(v, v + 1, v + 2, v + 1, v + 3, v + 2) }
    this.geo.setAttribute('position', new THREE.BufferAttribute(this.pos, 3).setUsage(THREE.DynamicDrawUsage)); this.geo.setAttribute('aK', new THREE.BufferAttribute(this.kin, 4).setUsage(THREE.DynamicDrawUsage)); this.geo.setIndex(idx)
    this.mesh = new THREE.Mesh(this.geo, material(VS, FS, { transparent: true, depthWrite: false, side: THREE.DoubleSide }).main); this.mesh.frustumCulled = false; this.mesh.visible = false; this.mesh.renderOrder = 2; scene.add(this.mesh)
  }
  clear() { this.trails.clear(); this.mesh.visible = false }
  begin() { this.near.length = 0 }
  /** a ship in sight, and how far off she is */
  offer(s: Ship, d: number) { if (d < 320 && !s.dead) this.near.push({ s, d }) }
  /** picks the nearest dozen; `at` gives where each is drawn */
  update(now: number, dt: number, at: (s: Ship) => { x: number; y: number; yaw: number }) {
    this.nv = this.strips = 0
    this.near.sort((a, b) => a.d - b.d)
    for (let i = 0; i < Math.min(SHIPS, this.near.length); i++) {
      const s = this.near[i].s, p = at(s), c = Math.cos(p.yaw), n = Math.sin(p.yaw)
      let t = this.trails.get(s.id)
      const v = s.dock || s.out || s.landed || s.astern ? 0 : s.speed
      if (!t) { if (v < 1.5) continue; this.trails.set(s.id, (t = { x: new Float32Array(POINTS), y: new Float32Array(POINTS), c: new Float32Array(POINTS), s: new Float32Array(POINTS), t: new Float32Array(POINTS), v: new Float32Array(POINTS), n: 0, full: 0, seen: now })) }
      t.seen = now
      t.full += ((v > (t.full > 0.5 ? 5.4 : 6) ? 1 : v > 1.5 ? 0.42 : 0) - t.full) * Math.min(1, dt * 2.2)
      // the last points, the newest first; while she makes no way the newest stays behind and ages
      while (t.n && now - t.t[t.n - 1] > AGE + STEP) t.n--
      if (v > 1.2) {
        const stem = s.plan.stemX - 0.9, x = p.x + c * stem, y = p.y + n * stem
        if (!t.n || now - t.t[Math.min(1, t.n - 1)] > STEP || t.n < 2) { const m = Math.min(t.n, POINTS - 1); for (const a of [t.x, t.y, t.c, t.s, t.t, t.v]) a.copyWithin(1, 0, m); t.n = m + 1 }
        t.x[0] = x; t.y[0] = y; t.c[0] = c; t.s[0] = n; t.t[0] = now; t.v[0] = t.full
      }
      if (t.n < 3) continue
      const hb = s.plan.hb, w = Math.max(0.7, Math.min(1.2, Math.sqrt(hb / 3))), len = s.plan.stemX - s.plan.sternX
      this.strip(t, now, (age) => hb * 0.32 + hb * 0.62 * Math.min(1, age * 1.5) + 1.5 * age, 0.55 * w, 0.85 * w, 0, 0, 1)
      this.strip(t, now, (age) => -(hb * 0.32 + hb * 0.62 * Math.min(1, age * 1.5) + 1.5 * age), 0.55 * w, 0.85 * w, 0, 0, -1)
      // (the band begins where her stern has gone by)
      this.strip(t, now, () => 0, hb * 0.62, 0.38, 1, len, 1)
    }
    for (const [id, t] of this.trails) if (now - t.seen > AGE || now < t.seen - 1) this.trails.delete(id)
    this.mesh.visible = this.strips > 0; this.geo.setDrawRange(0, this.strips * (POINTS - 1) * 6)
    if (!this.strips) return
    const P = this.geo.attributes.position as THREE.BufferAttribute, K = this.geo.attributes.aK as THREE.BufferAttribute
    P.clearUpdateRanges(); P.addUpdateRange(0, this.nv * 3); P.needsUpdate = true; K.clearUpdateRanges(); K.addUpdateRange(0, this.nv * 4); K.needsUpdate = true
  }
  private strip(t: Trail, now: number, off: (age: number) => number, w0: number, grow: number, kind: number, skip: number, turn: number) {
    let way = 0
    for (let i = 0; i < POINTS; i++) {
      const j = Math.min(i, t.n - 1), age = now - t.t[j]
      if (i && i < t.n) way += Math.hypot(t.x[j] - t.x[j - 1], t.y[j] - t.y[j - 1])
      const o = off(age), w = w0 + grow * age * 0.62, on = i >= t.n ? 0 : kind ? Math.min(1, Math.max(0, (way - skip) / 2.5)) : 1
      for (const q of [-1, 1]) {
        const e = o + q * w * turn, k = this.nv * 3, m = this.nv * 4; this.nv++
        this.pos[k] = t.x[j] + t.s[j] * e; this.pos[k + 1] = 0.05; this.pos[k + 2] = -(t.y[j] - t.c[j] * e)
        this.kin[m] = q; this.kin[m + 1] = Math.min(1, age / AGE); this.kin[m + 2] = t.v[j] * on * (kind ? 0.8 : 1); this.kin[m + 3] = kind
      }
    }
    this.strips++
  }
}
