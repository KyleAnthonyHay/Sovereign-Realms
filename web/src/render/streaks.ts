// The pale streak behind an arrow in flight (VLArrow.cpp, UpdateTrails): the last 0.4 s of its way, 5 cm wide at the arrow
// and tapering to nothing; it lives on for as long once the arrow has struck. One mesh, bent to each flight in the shader.
import * as THREE from 'three'
import type { Shot } from '../sim/world.ts'
import { material } from './shade.ts'

const MAX = 256, POINTS = 9, LASTS = 0.4
const VS = /* glsl */ `attribute vec4 iA; attribute vec4 iB; attribute vec4 iC; varying float vN; uniform vec2 uPx;
vec3 on(float t){ return iA.xyz + iB.xyz * t + vec3(0., 4. * iA.w * t * (1. - t), 0.); }
void main(){ float ago = position.x * ${LASTS}, w = 1. - ago / ${LASTS}, t = clamp(iC.x - ago, 0., iC.y) / iB.w;
  vec3 p = on(t), q = on(t + .01), e = normalize(cameraPosition - p), s = normalize(cross(q - p, e) + vec3(1e-5));
  float px = distance(cameraPosition, p) * uPx.x; vN = w;
  gl_Position = projectionMatrix * viewMatrix * vec4(p + s * position.y * w * clamp(.025, px * .8, px * 2.), 1.); }`
const FS = /* glsl */ `varying float vN; void main(){ gl_FragColor = vec4(vec3(1., .93, .7) * (.35 + .65 * clamp(dot(uSunCol, vec3(.33)), 0., 1.)), .6 * smoothstep(0., .25, vN)); }`

interface Trail { x: number; y: number; z: number; arc: number; dx: number; dy: number; dz: number; T: number; t: number; end: number; seen: number; dark: boolean }

export class Streaks {
  private mesh: THREE.Mesh; private geo = new THREE.InstancedBufferGeometry()
  private at: THREE.InstancedBufferAttribute[]
  private of = new Map<number, Trail>(); private pool: Trail[] = []; private turn = 0
  private px = { value: new THREE.Vector2() }
  constructor(scene: THREE.Scene) {
    const p = new Float32Array(POINTS * 6), ix: number[] = []
    for (let i = 0; i < POINTS; i++) { p.set([i / (POINTS - 1), -1, 0, i / (POINTS - 1), 1, 0], i * 6); if (i) ix.push(i * 2 - 2, i * 2 - 1, i * 2, i * 2, i * 2 - 1, i * 2 + 1) }
    this.geo.setAttribute('position', new THREE.BufferAttribute(p, 3)); this.geo.setIndex(ix)
    this.at = ['iA', 'iB', 'iC'].map((k) => { const a = new THREE.InstancedBufferAttribute(new Float32Array(MAX * 4), 4).setUsage(THREE.DynamicDrawUsage); this.geo.setAttribute(k, a); return a })
    this.geo.instanceCount = 0
    this.mesh = new THREE.Mesh(this.geo, material(VS, FS, { uniforms: { uPx: this.px }, transparent: true, depthWrite: false, side: THREE.DoubleSide }).main)
    this.mesh.frustumCulled = false; this.mesh.visible = false; this.mesh.renderOrder = 31; scene.add(this.mesh)
  }
  /** how large a pixel is, a metre away */
  lens(cam: THREE.PerspectiveCamera) { this.px.value.set((2 * Math.tan((cam.fov * Math.PI) / 360)) / Math.max(1, innerHeight), 0) }
  clear() { this.of.clear(); this.mesh.visible = false; this.geo.instanceCount = 0 }
  /** an arrow in the air at `t` seconds of its flight; `off`: how far from its place it is seen to leave */
  fly(s: Shot, t: number, dark: boolean, off: THREE.Vector3 | null) {
    let q = this.of.get(s.id)
    if (!q) { q = this.pool.pop() ?? ({} as Trail); q.x = s.x0; q.y = s.z0; q.z = -s.y0; q.dx = s.x1 - s.x0; q.dy = s.z1 - s.z0; q.dz = s.y0 - s.y1; q.arc = s.arc; q.T = s.T; q.end = -1; this.of.set(s.id, q); if (off) { q.x += off.x; q.y += off.y; q.z += off.z; q.dx -= off.x; q.dy -= off.y; q.dz -= off.z } }
    q.t = t; q.dark = dark; q.seen = this.turn
  }
  update(dt: number) {
    const turn = this.turn++
    if (!this.of.size) { if (this.mesh.visible) this.mesh.visible = false; return }
    const [A, B, C] = this.at.map((a) => a.array as Float32Array); let n = 0
    for (const [id, q] of this.of) {
      if (q.seen !== turn) { if (q.end < 0) q.end = q.t; q.t += dt; if (q.t - q.end > LASTS) { this.of.delete(id); this.pool.push(q); continue } }
      if (q.dark || n >= MAX) continue
      const o = n++ * 4
      A[o] = q.x; A[o + 1] = q.y; A[o + 2] = q.z; A[o + 3] = q.arc; B[o] = q.dx; B[o + 1] = q.dy; B[o + 2] = q.dz; B[o + 3] = q.T; C[o] = q.t; C[o + 1] = q.end < 0 ? q.t : q.end
    }
    this.geo.instanceCount = n; this.mesh.visible = n > 0
    if (n) for (const a of this.at) { a.clearUpdateRanges(); a.addUpdateRange(0, n * 4); a.needsUpdate = true }
  }
}
