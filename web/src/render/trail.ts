// The light the king's blade leaves in the air: a thin ribbon between its tip and its middle, after VLWingWake.cpp (SweepBlade).
import * as THREE from 'three'
import { material } from './shade.ts'

const VS = /* glsl */ `
attribute vec2 aAt; varying vec2 vA; varying vec3 wP;
void main(){ vA = aAt; wP = position; gl_Position = projectionMatrix * viewMatrix * vec4(position, 1.); }`
const FS = /* glsl */ `
uniform float uFade; varying vec2 vA; varying vec3 wP;
void main(){ float a = uFade * (1. - vA.y) * smoothstep(0., .25, vA.x) * (1. - smoothstep(.55, 1., vA.x)); if (a < .003) discard; gl_FragColor = vec4(finish(vec3(2.1, 1.68, .89), wP).rgb, min(1., a * 2.2)); }`
const MAX = 400
interface Sample { tip: THREE.Vector3; mid: THREE.Vector3; age: number }

export class Trail {
  private list: Sample[] = []; private pool: Sample[] = []
  private pos = new Float32Array(MAX * 6); private at = new Float32Array(MAX * 4)
  private geo = new THREE.BufferGeometry(); readonly mesh: THREE.Mesh; private mat: THREE.ShaderMaterial
  private on = false; private life: number; private strength: number
  constructor(scene: THREE.Scene, life = 0.135, strength = 0.17) {
    this.life = life; this.strength = strength
    const ix = new Uint16Array((MAX - 1) * 6); for (let i = 0; i < MAX - 1; i++) ix.set([i * 2, i * 2 + 1, i * 2 + 2, i * 2 + 1, i * 2 + 3, i * 2 + 2], i * 6)
    this.geo.setIndex(new THREE.BufferAttribute(ix, 1)); this.geo.setAttribute('position', new THREE.BufferAttribute(this.pos, 3).setUsage(THREE.DynamicDrawUsage)); this.geo.setAttribute('aAt', new THREE.BufferAttribute(this.at, 2).setUsage(THREE.DynamicDrawUsage))
    this.mat = material(VS, FS, { uniforms: { uFade: { value: 0 } }, transparent: true, depthWrite: false, side: THREE.DoubleSide }).main
    this.mesh = new THREE.Mesh(this.geo, this.mat); this.mesh.frustumCulled = false; this.mesh.visible = false; this.mesh.renderOrder = 30; scene.add(this.mesh)
  }
  clear() { this.pool.push(...this.list); this.list.length = 0; this.on = false; this.mesh.visible = false }
  /** where the blade is now, while it cuts */
  sweep(dt: number, tip: THREE.Vector3, mid: THREE.Vector3, cuts: boolean) {
    const L = this.list, life = this.life
    if (dt <= 0 || (!cuts && !L.length)) return
    for (const s of L) s.age += dt
    while (L.length && L[0].age >= life) this.pool.push(L.shift()!)
    if (cuts) {
      if (!this.on || (L.length && L[L.length - 1].tip.distanceToSquared(tip) > 4.84)) { this.pool.push(...L); L.length = 0 }
      let s = L.length > 1 && L[L.length - 2].age < 0.009 ? L[L.length - 1] : null
      if (!s) L.push(s = this.pool.pop() ?? { tip: new THREE.Vector3(), mid: new THREE.Vector3(), age: 0 })
      s.tip.copy(tip); s.mid.copy(mid); s.age = 0
    }
    this.on = cuts
    // the samples are joined by a smooth line, a point every 8 cm
    let n = 0; const P = this.pos, A = this.at, first = L.length ? L[0].age : 0, sm = (a: number, b: number, x: number) => { x = Math.min(1, Math.max(0, (x - a) / (b - a))); return x * x * (3 - 2 * x) }
    const c = (a: number, b: number, z: number, y: number, t: number) => { const m = (b - z) / 2, q = (y - a) / 2, t2 = t * t, t3 = t2 * t; return (2 * t3 - 3 * t2 + 1) * a + (t3 - 2 * t2 + t) * m + (t3 - t2) * q + (3 * t2 - 2 * t3) * b }
    for (let i = 1; i < L.length; i++) {
      const a = L[i - 1], b = L[i], z = L[Math.max(i - 2, 0)], y = L[Math.min(i + 1, L.length - 1)], steps = Math.min(16, Math.max(1, Math.ceil(a.tip.distanceTo(b.tip) / 0.08)))
      for (let k = i === 1 ? 0 : 1; k <= steps && n < MAX; k++) {
        const t = k / steps, age = a.age + (b.age - a.age) * t, w = sm(0, 0.036, first - age) * (1 - sm(0.01, life, age)), o = n * 6
        const ex = c(a.tip.x, b.tip.x, z.tip.x, y.tip.x, t), ey = c(a.tip.y, b.tip.y, z.tip.y, y.tip.y, t), ez = c(a.tip.z, b.tip.z, z.tip.z, y.tip.z, t)
        P[o] = ex; P[o + 1] = ey; P[o + 2] = ez
        P[o + 3] = ex + (c(a.mid.x, b.mid.x, z.mid.x, y.mid.x, t) - ex) * w; P[o + 4] = ey + (c(a.mid.y, b.mid.y, z.mid.y, y.mid.y, t) - ey) * w; P[o + 5] = ez + (c(a.mid.z, b.mid.z, z.mid.z, y.mid.z, t) - ez) * w
        A[n * 4] = 0.25; A[n * 4 + 2] = 1; A[n * 4 + 1] = A[n * 4 + 3] = age / life; n++
      }
    }
    this.mesh.visible = n > 1; if (n < 2) return
    this.geo.setDrawRange(0, (n - 1) * 6); this.mat.uniforms.uFade.value = this.strength * (1 - sm(0, life, L[L.length - 1].age))
    for (const [k, w] of [['position', 6], ['aAt', 4]] as const) { const at = this.geo.getAttribute(k) as THREE.BufferAttribute; at.clearUpdateRanges(); at.addUpdateRange(0, n * w); at.needsUpdate = true }
  }
}
