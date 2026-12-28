// Models drawn loose: a part of one cut out by a box and turned about the box's middle (a wall coming down), or the whole of it
// tipped, squashed and browned (a felled tree, withering wheat). One draw for each model and level, however many there are.
import * as THREE from 'three'
import { MODEL_FS, UNPACK, type Models } from './models.ts'
import { material } from './shade.ts'

// iA: place and yaw; iB: scale, team, squash (height), brown; iC: the box's low corner (the model's axes) and the sway of its top;
// iD: its high corner and whether it is a broken piece; iE: how far it has gone from its place; iQ: how it has turned
const VS = UNPACK + /* glsl */ `
attribute vec4 iA, iB, iC, iD, iE, iQ;
varying vec3 wP, wN, oP, oN, vLo, vHi; varying vec4 vT; varying vec4 vI; varying float vF; varying vec2 vX;
vec3 turn(vec4 q, vec3 v){ return v + 2. * cross(q.xyz, cross(q.xyz, v) + q.w * v); }
void main(){
  vec3 p = vPos(), n = vNor(); int f = vFlag();
  oP = p; oN = n; vF = float(f); vec3 t = vTint(); vT = vec4(f >= 2 ? t : t * t, vSlot());
  vI = vec4(iB.x, iB.y, 1., 0.); vLo = iC.xyz; vHi = iD.xyz; vX = vec2(iB.w, iD.w);
  vec3 mid = (iC.xyz + iD.xyz) * .5, r = (p - mid) * iB.x, m = mid * iB.x; r.y *= iB.z;
  float c = cos(iA.w), s = sin(iA.w);
  r = turn(iQ, vec3(r.x * c + r.z * s, r.y, -r.x * s + r.z * c)); n = turn(iQ, vec3(n.x * c + n.z * s, n.y, -n.x * s + n.z * c));
  vec3 q = iA.xyz + vec3(m.x * c + m.z * s, m.y, -m.x * s + m.z * c) + iE.xyz + r;
  q.xz += iC.w * p.y * iB.z * vec2(sin(uTime * 1.5 + q.x * .23 + q.z * .11), cos(uTime * 1.2 + q.z * .27)) * (.7 + .3 * sin(uTime * .37 + q.x * .02));
  wP = q; wN = n; gl_Position = projectionMatrix * viewMatrix * vec4(q, 1.);
}`
const FS = MODEL_FS
  .replace('void main(){', 'varying vec3 vLo, vHi; varying vec2 vX;\nvoid main(){\n  if (any(lessThan(oP, vLo)) || any(greaterThan(oP, vHi))) discard;')
  .replace('vec3 c = tex * tint;', 'vec3 c = mix(tex * tint, vec3(.40, .27, .13) * (.55 + tex), vX.x);\n  if (vX.y > .5 && !gl_FrontFacing) c = vec3(.085, .066, .05);      // (a broken wall is dark within)')
const N = 24
const WHOLE = [-1e4, -1e4, -1e4, 1e4, 1e4, 1e4]

class Lot {
  n = 0
  data: Float32Array
  buf: THREE.InstancedInterleavedBuffer
  readonly geo = new THREE.InstancedBufferGeometry()
  readonly mesh: THREE.Mesh
  constructor(src: THREE.BufferGeometry, mat: THREE.Material) {
    for (const [k, v] of Object.entries(src.attributes)) this.geo.setAttribute(k, v)
    this.geo.setIndex(src.index)
    this.data = new Float32Array(0); this.buf = new THREE.InstancedInterleavedBuffer(this.data, N); this.grow(16)
    this.mesh = new THREE.Mesh(this.geo, mat); this.mesh.frustumCulled = false; this.mesh.matrixAutoUpdate = false; this.mesh.visible = false; this.mesh.renderOrder = 1
  }
  grow(n: number) {
    const d = new Float32Array(n * N); d.set(this.data); this.data = d
    this.buf = new THREE.InstancedInterleavedBuffer(d, N); this.buf.setUsage(THREE.DynamicDrawUsage)
    ;(this.geo as { _maxInstanceCount?: number })._maxInstanceCount = undefined
    for (const [i, k] of ['iA', 'iB', 'iC', 'iD', 'iE', 'iQ'].entries()) this.geo.setAttribute(k, new THREE.InterleavedBufferAttribute(this.buf, 4, i * 4))
  }
}

export class Loose {
  private lots = new Map<string, Lot>()
  private mats = new Map<number, THREE.Material>()
  private models: Models
  private scene: THREE.Object3D
  /** where the last one was written: its numbers can still be set (`data`, `at`) */
  data: Float32Array = new Float32Array(N)
  at = 0
  constructor(models: Models, scene: THREE.Object3D) { this.models = models; this.scene = scene }
  begin() { for (const l of this.lots.values()) l.n = 0 }
  /** one more of a model: whole and upright where it stands, until told otherwise */
  put(name: string, lod: number, x: number, y: number, z: number, yaw: number, scale = 1, team = 2) {
    const key = name + '|' + lod
    let l = this.lots.get(key)
    if (!l) {
      const step = this.models.index[name].step
      let m = this.mats.get(step)
      if (!m) this.mats.set(step, (m = material(VS, FS, { uniforms: { uStep: { value: step } }, defines: { ...this.models.defines(), TEAM: 1 }, side: THREE.DoubleSide }).main))
      this.lots.set(key, (l = new Lot(this.models.geometry(name, lod), m))); this.scene.add(l.mesh)
    }
    if ((l.n + 1) * N > l.data.length) l.grow(l.n * 2)
    const d = this.data = l.data, o = this.at = l.n++ * N
    d[o] = x; d[o + 1] = y; d[o + 2] = z; d[o + 3] = yaw; d[o + 4] = scale; d[o + 5] = team; d[o + 6] = 1; d[o + 7] = 0
    d[o + 8] = d[o + 9] = d[o + 10] = -1e4; d[o + 11] = 0; d[o + 12] = d[o + 13] = d[o + 14] = 1e4; d[o + 15] = 0
    d[o + 16] = d[o + 17] = d[o + 18] = d[o + 19] = 0; d[o + 20] = d[o + 21] = d[o + 22] = 0; d[o + 23] = 1
    return this
  }
  /** only what is in this box of it (six numbers from `i` on), turning about the box's middle */
  cut(box: number[] = WHOLE, i = 0, piece = true) { const d = this.data, o = this.at; d[o + 8] = box[i] - 0.004; d[o + 9] = box[i + 1] - 0.004; d[o + 10] = box[i + 2] - 0.004; d[o + 12] = box[i + 3] + 0.004; d[o + 13] = box[i + 4] + 0.004; d[o + 14] = box[i + 5] + 0.004; d[o + 15] = piece ? 1 : 0; return this }
  moved(x: number, y: number, z: number) { const d = this.data, o = this.at; d[o + 16] = x; d[o + 17] = y; d[o + 18] = z; return this }
  turned(x: number, y: number, z: number, w: number) { const d = this.data, o = this.at; d[o + 20] = x; d[o + 21] = y; d[o + 22] = z; d[o + 23] = w; return this }
  /** tipped over by `a` about the level line across the way (dx, dz) it falls */
  tipped(dx: number, dz: number, a: number) { const s = Math.sin(a / 2); return this.turned(dz * s, 0, -dx * s, Math.cos(a / 2)) }
  look(squash: number, brown: number, sway = 0) { const d = this.data, o = this.at; d[o + 6] = squash; d[o + 7] = brown; d[o + 11] = sway; return this }
  end() {
    for (const l of this.lots.values()) {
      l.geo.instanceCount = l.n; l.mesh.visible = l.n > 0
      if (l.n) { l.buf.clearUpdateRanges(); l.buf.addUpdateRange(0, l.n * N); l.buf.needsUpdate = true }
    }
  }
}
