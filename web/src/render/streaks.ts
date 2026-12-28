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

const TVS = /* glsl */ `attribute vec4 color; varying vec4 vC; void main(){ vC = color; gl_Position = projectionMatrix * viewMatrix * vec4(position, 1.); }`
const TFS = /* glsl */ `varying vec4 vC; void main(){ gl_FragColor = vC; }`
const PTS = 28, VERTS = 24 * (PTS - 1) * 6
interface Ribbon { p: Float32Array; n: number; life: number; wide: number; a: number; r: number; g: number; b: number; fed: boolean }

/** ribbons through the places a point has been: fed a place every frame while it leaves one, they fade behind it */
export class Trails {
  private all = new Map<number, Ribbon>()
  private pos = new THREE.BufferAttribute(new Float32Array(VERTS * 3), 3).setUsage(THREE.DynamicDrawUsage)
  private col = new THREE.BufferAttribute(new Float32Array(VERTS * 4), 4).setUsage(THREE.DynamicDrawUsage)
  private geo = new THREE.BufferGeometry()
  private mesh: THREE.Mesh
  constructor(scene: THREE.Object3D) {
    this.geo.setAttribute('position', this.pos); this.geo.setAttribute('color', this.col)
    this.mesh = new THREE.Mesh(this.geo, material(TVS, TFS, { transparent: true, depthWrite: false, side: THREE.DoubleSide, blending: THREE.AdditiveBlending }).main)
    this.mesh.frustumCulled = false; this.mesh.visible = false; this.mesh.renderOrder = 32; scene.add(this.mesh)
  }
  /** the point `key` is now here (three's axes); its ribbon lives `life` seconds, `wide` metres across */
  feed(key: number, x: number, y: number, z: number, life: number, wide: number, a: number, r: number, g: number, b: number) {
    let t = this.all.get(key)
    if (!t) { if (this.all.size >= 24) return; this.all.set(key, (t = { p: new Float32Array(PTS * 4), n: 0, life, wide, a, r, g, b, fed: true })) }
    t.life = life; t.wide = wide; t.a = a; t.r = r; t.g = g; t.b = b; t.fed = true
    const p = t.p
    if (t.n && (p[(t.n - 1) * 4] - x) ** 2 + (p[(t.n - 1) * 4 + 1] - y) ** 2 + (p[(t.n - 1) * 4 + 2] - z) ** 2 > 400) t.n = 0       // (it was set somewhere else: a new ribbon)
    if (t.n === PTS) { p.copyWithin(0, 4); t.n-- }
    const o = t.n++ * 4; p[o] = x; p[o + 1] = y; p[o + 2] = z; p[o + 3] = 0
  }
  clear() { this.all.clear(); this.mesh.visible = false }
  update(dt: number, eye: THREE.Vector3) {
    if (!this.all.size) { this.mesh.visible = false; return }
    const P = this.pos.array as Float32Array, C = this.col.array as Float32Array
    let v = 0
    for (const [key, t] of this.all) {
      const p = t.p
      // the oldest go; all grow older
      let first = 0
      for (let i = 0; i < t.n; i++) { p[i * 4 + 3] += dt; if (p[i * 4 + 3] >= t.life) first = i + 1 }
      if (first) { p.copyWithin(0, first * 4, t.n * 4); t.n -= first }
      if (t.n < 2) { if (!t.fed && !t.n) this.all.delete(key); t.fed = false; continue }
      t.fed = false
      let lx = 0, ly = 0, lz = 0, rx = 0, ry = 0, rz = 0, la = 0
      for (let i = 0; i < t.n; i++) {
        const o = i * 4, a = Math.max(0, i - 1) * 4, b = Math.min(t.n - 1, i + 1) * 4
        const dx = p[b] - p[a], dy = p[b + 1] - p[a + 1], dz = p[b + 2] - p[a + 2], ex = eye.x - p[o], ey = eye.y - p[o + 1], ez = eye.z - p[o + 2]
        let sx = dy * ez - dz * ey, sy = dz * ex - dx * ez, sz = dx * ey - dy * ex; const l = Math.hypot(sx, sy, sz) || 1, k = 1 - p[o + 3] / t.life, w = (t.wide * 0.5 * (0.35 + 0.65 * k)) / l
        sx *= w; sy *= w; sz *= w
        const x0 = p[o] - sx, y0 = p[o + 1] - sy, z0 = p[o + 2] - sz, x1 = p[o] + sx, y1 = p[o + 1] + sy, z1 = p[o + 2] + sz, al = t.a * k * Math.min(1, (t.n - 1 - i) * 0.5 + 0.2)
        if (i && v + 6 <= VERTS) {
          const put = (x: number, y: number, z: number, q: number) => { P[v * 3] = x; P[v * 3 + 1] = y; P[v * 3 + 2] = z; C[v * 4] = t.r; C[v * 4 + 1] = t.g; C[v * 4 + 2] = t.b; C[v * 4 + 3] = q; v++ }
          put(lx, ly, lz, la); put(rx, ry, rz, la); put(x0, y0, z0, al); put(rx, ry, rz, la); put(x1, y1, z1, al); put(x0, y0, z0, al)
        }
        lx = x0; ly = y0; lz = z0; rx = x1; ry = y1; rz = z1; la = al
      }
    }
    this.geo.setDrawRange(0, v); this.mesh.visible = v > 0
    if (v) { this.pos.clearUpdateRanges(); this.pos.addUpdateRange(0, v * 3); this.pos.needsUpdate = true; this.col.clearUpdateRanges(); this.col.addUpdateRange(0, v * 4); this.col.needsUpdate = true }
  }
}
