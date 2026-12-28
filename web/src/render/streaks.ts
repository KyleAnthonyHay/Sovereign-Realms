// Thin light in the air: the pale line an arrow draws behind it, and the ribbons off a wing's tip or a paw.
import * as THREE from 'three'
import { material } from './shade.ts'

// an arrow's last 0.4 s of flight, worked out from where it left and where it lands: nothing is kept
// iA: from, and how far along it is (0 .. 1); iB: to, and its arc; iC: 0.4 s as a share of the flight, how bright
const VS = /* glsl */ `attribute vec4 iA, iB, iC; varying float vA;
void main(){
  float u = position.x, t = iA.w - u * iC.x; vA = iC.y * (1. - u) * step(0., t); t = max(t, 0.);
  vec3 P = mix(iA.xyz, iB.xyz, t) + vec3(0., 4. * iB.w * t * (1. - t), 0.), D = iB.xyz - iA.xyz + vec3(0., 4. * iB.w * (1. - 2. * t), 0.);
  float d = distance(P, cameraPosition), w = clamp(.05, d * .00114, d * .0028) * (1. - u);      // 5 cm, but 1.6 to 4 points on the screen
  gl_Position = projectionMatrix * viewMatrix * vec4(P + normalize(cross(D, cameraPosition - P)) * position.y * w, 1.);
}`
const FS = /* glsl */ `varying float vA; void main(){ gl_FragColor = vec4(vec3(1., .9, .62), vA); }`
const MAX = 256

export class Streaks {
  private geo = new THREE.InstancedBufferGeometry()
  private mesh: THREE.Mesh
  private at: THREE.InstancedBufferAttribute[]
  private n = 0
  constructor(scene: THREE.Object3D) {
    const p = new THREE.PlaneGeometry(1, 1, 6, 1).translate(0.5, 0, 0)
    this.geo.index = p.index; this.geo.setAttribute('position', p.attributes.position)
    this.at = ['iA', 'iB', 'iC'].map((k) => { const a = new THREE.InstancedBufferAttribute(new Float32Array(MAX * 4), 4).setUsage(THREE.DynamicDrawUsage); this.geo.setAttribute(k, a); return a })
    this.mesh = new THREE.Mesh(this.geo, material(VS, FS, { transparent: true, depthWrite: false, side: THREE.DoubleSide, blending: THREE.AdditiveBlending }).main)
    this.mesh.frustumCulled = false; this.mesh.visible = false; this.mesh.renderOrder = 32; scene.add(this.mesh)
  }
  begin() { this.n = 0 }
  /** (three's axes) */
  add(x0: number, y0: number, z0: number, x1: number, y1: number, z1: number, arc: number, t: number, share: number, a = 0.5) {
    if (this.n >= MAX) return
    const o = this.n++ * 4, A = this.at[0].array, B = this.at[1].array, C = this.at[2].array
    A[o] = x0; A[o + 1] = y0; A[o + 2] = z0; A[o + 3] = t; B[o] = x1; B[o + 1] = y1; B[o + 2] = z1; B[o + 3] = arc; C[o] = share; C[o + 1] = a
  }
  end() { this.geo.instanceCount = this.n; this.mesh.visible = this.n > 0; if (this.n) for (const a of this.at) { a.clearUpdateRanges(); a.addUpdateRange(0, this.n * 4); a.needsUpdate = true } }
}

const TVS = /* glsl */ `attribute vec4 color; varying vec4 vC; void main(){ vC = color; gl_Position = projectionMatrix * viewMatrix * vec4(position, 1.); }`
const TFS = /* glsl */ `varying vec4 vC; void main(){ gl_FragColor = vC; }`
const PTS = 28, VERTS = 24 * (PTS - 1) * 6
interface Trail { p: Float32Array; n: number; life: number; wide: number; a: number; r: number; g: number; b: number; fed: boolean }

/** ribbons through the places a point has been: fed a place every frame while it leaves one, they fade behind it */
export class Trails {
  private all = new Map<number, Trail>()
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
