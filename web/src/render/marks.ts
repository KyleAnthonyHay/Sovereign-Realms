// Rings under the chosen, pings where an order lands: flat marks that lie on the slope.
import * as THREE from 'three'
import type { GameMap } from '../core/map.ts'
import { material } from './shade.ts'
const MAX = 1700
const VS = /* glsl */ `attribute vec4 iP; attribute vec4 iC; attribute vec4 iS; varying vec2 vU; varying vec4 vC; varying vec2 vK;
void main(){ vU = position.xy * 2.; vC = iC; vK = iS.zw; vec3 p = iP.xyz + vec3(position.x, 0., position.y) * iP.w * 2.; p.y += dot(vec2(position.x, position.y) * iP.w * 2., iS.xy) + .1; gl_Position = projectionMatrix * viewMatrix * vec4(p, 1.); gl_Position.z -= .0006 * gl_Position.w; }`
const FS = /* glsl */ `varying vec2 vU; varying vec4 vC; varying vec2 vK;
void main(){ float d = length(vU), w = vK.y, a; float aa = fwidth(d) * 1.2;
  if (vK.x > 1.5) { vec2 e = abs(vU); float m = max(e.x, e.y); a = (.7 + .3 * smoothstep(.8, .9, m)) * step(m, .94); }          // a plate of the ground under a building to be
  else if (vK.x < .5) a = smoothstep(1., 1. - aa, d) * smoothstep(1. - w - aa, 1. - w, d) + .1 * step(d, 1. - w);
  else { float s = step(.5, fract((atan(vU.y, vU.x) / 6.2832 + uTime * .12) * 6.)); a = smoothstep(1., 1. - aa, d) * smoothstep(1. - w - aa, 1. - w, d) * s; }
  a *= vC.a; if (a < .01) discard; gl_FragColor = vec4(vC.rgb, a); }`
export class Marks {
  private geo = new THREE.InstancedBufferGeometry()
  private mesh: THREE.Mesh
  private n = 0
  private P: THREE.InstancedBufferAttribute; private C: THREE.InstancedBufferAttribute; private S: THREE.InstancedBufferAttribute
  private map: GameMap
  constructor(scene: THREE.Scene, map: GameMap) {
    this.map = map
    this.geo.setAttribute('position', new THREE.BufferAttribute(new Float32Array([-0.5, -0.5, 0, 0.5, -0.5, 0, 0.5, 0.5, 0, -0.5, 0.5, 0]), 3)); this.geo.setIndex([0, 2, 1, 0, 3, 2])
    const mk = (k: string) => { const a = new THREE.InstancedBufferAttribute(new Float32Array(MAX * 4), 4); a.setUsage(THREE.DynamicDrawUsage); this.geo.setAttribute(k, a); return a }
    this.P = mk('iP'); this.C = mk('iC'); this.S = mk('iS'); this.geo.instanceCount = 0
    this.mesh = new THREE.Mesh(this.geo, material(VS, FS, { transparent: true, depthWrite: false, side: THREE.DoubleSide }).main); this.mesh.frustumCulled = false; this.mesh.visible = false; this.mesh.renderOrder = 15; scene.add(this.mesh)
  }
  clear() { this.n = 0 }
  ring(x: number, y: number, z: number, r: number, c: [number, number, number], a = 0.95, kind = 0, w = 0.14) {
    if (this.n >= MAX) return
    const m = this.map, e = Math.max(0.5, r * 0.7), dx = (m.stand(x + e, y) - m.stand(x - e, y)) / (2 * e), dy = (m.stand(x, y + e) - m.stand(x, y - e)) / (2 * e), k = (v: number) => (Math.abs(v) > 0.8 ? 0 : v)
    this.P.setXYZW(this.n, x, z, -y, r); this.C.setXYZW(this.n, c[0], c[1], c[2], a); this.S.setXYZW(this.n++, k(dx), -k(dy), kind, w)
  }
  /** a square of the ground, `w` metres wide */
  plate(x: number, y: number, z: number, w: number, c: [number, number, number], a: number) { if (this.n >= MAX) return; this.P.setXYZW(this.n, x, z, -y, w / 2); this.C.setXYZW(this.n, c[0], c[1], c[2], a); this.S.setXYZW(this.n++, 0, 0, 2, 0) }
  done() {
    this.geo.instanceCount = this.n; this.mesh.visible = this.n > 0
    if (!this.n) return
    for (const a of [this.P, this.C, this.S]) { a.clearUpdateRanges(); a.addUpdateRange(0, this.n * 4); a.needsUpdate = true }
  }
}
