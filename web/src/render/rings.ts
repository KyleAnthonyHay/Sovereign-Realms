// Rings and foam that lie flat on the water: strides, drops, what goes in.
import * as THREE from 'three'
import { material } from './shade.ts'

const MAX = 420
const VS = /* glsl */ `attribute vec4 iP; attribute vec4 iC; varying vec2 vU; varying vec4 vC; varying vec3 wP;
void main(){ vU = position.xy * 2.; vC = iC; wP = iP.xyz + vec3(position.x, 0., position.y) * iP.w * 2.; gl_Position = projectionMatrix * viewMatrix * vec4(wP, 1.); gl_Position.z -= .0004 * gl_Position.w; }`
// iC: alpha, how wide the ring is (1: a whole patch), its own noise, age 0..1
const FS = /* glsl */ `varying vec2 vU; varying vec4 vC; varying vec3 wP;
void main(){
  float d = length(vU), n = texture2D(uNoise, vU * .11 + vC.z).g * .5 + texture2D(uNoise, wP.xz * .41 + vC.z).r * .5, e = d + (n - .5) * .34;
  float a = smoothstep(1., .86, e) * smoothstep(1. - vC.y, 1. - vC.y * .45, e);
  a *= smoothstep(.22 + .5 * vC.w * vC.y, .5 + .4 * vC.w * vC.y, n) * vC.x; if (a < .012) discard;
  vec3 c = vec3(.9, .97, 1.) * (uSunCol * .34 * (.4 + .6 * lit(wP, vec3(0., 1., 0.), 1.)) + uSky * .5);
  gl_FragColor = vec4(finish(c, wP).rgb, a);
}`
interface R { x: number; y: number; z: number; r0: number; r1: number; t: number; T: number; a: number; w: number; n: number }
export class Rings {
  private rs: R[] = []
  private geo = new THREE.InstancedBufferGeometry()
  private mesh: THREE.Mesh
  private P: THREE.InstancedBufferAttribute; private C: THREE.InstancedBufferAttribute
  constructor(scene: THREE.Scene) {
    this.geo.setAttribute('position', new THREE.BufferAttribute(new Float32Array([-0.5, -0.5, 0, 0.5, -0.5, 0, 0.5, 0.5, 0, -0.5, 0.5, 0]), 3)); this.geo.setIndex([0, 2, 1, 0, 3, 2])
    const mk = (k: string) => { const a = new THREE.InstancedBufferAttribute(new Float32Array(MAX * 4), 4).setUsage(THREE.DynamicDrawUsage); this.geo.setAttribute(k, a); return a }
    this.P = mk('iP'); this.C = mk('iC'); this.geo.instanceCount = 0
    this.mesh = new THREE.Mesh(this.geo, material(VS, FS, { transparent: true, depthWrite: false, side: THREE.DoubleSide }).main); this.mesh.frustumCulled = false; this.mesh.visible = false; this.mesh.renderOrder = 3; scene.add(this.mesh)
  }
  /** a ring that runs from r0 to r1 metres in T seconds on water at height y (picture axes); w: its share of the radius that is white, 1 = a patch */
  ring(x: number, y: number, z: number, r0: number, r1: number, T: number, a: number, w = 0.3) { if (this.rs.length < MAX) this.rs.push({ x, y: y + 0.03, z, r0, r1, t: 0, T, a, w, n: Math.random() * 7 }) }
  clear() { this.rs.length = 0; this.mesh.visible = false }
  update(dt: number) {
    let n = 0
    for (let i = this.rs.length - 1; i >= 0; i--) {
      const r = this.rs[i]; r.t += dt
      if (r.t >= r.T) { this.rs[i] = this.rs[this.rs.length - 1]; this.rs.pop(); continue }
      const f = r.t / r.T, k = 1 - (1 - f) * (1 - f)
      this.P.setXYZW(n, r.x, r.y, r.z, r.r0 + (r.r1 - r.r0) * k); this.C.setXYZW(n++, r.a * Math.min(1, f * 9) * (1 - f), r.w, r.n, f)
    }
    this.geo.instanceCount = n; this.mesh.visible = n > 0
    if (n) for (const a of [this.P, this.C]) { a.clearUpdateRanges(); a.addUpdateRange(0, n * 4); a.needsUpdate = true }
  }
}
