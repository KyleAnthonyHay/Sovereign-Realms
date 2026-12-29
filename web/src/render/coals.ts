// The burning pieces of a shot, and the coals that glow in it as it flies (catapult_tower_engine.py: build_fragment, coals_into):
// blocky lumps black with pitch, each with four or five big coals, so that a piece reads as burning and not as a black cube.
import * as THREE from 'three'
import { material } from './shade.ts'

/** the kinds: five pieces, then the coals of a whole ball one metre across */
export const PIECES = 5
const MAX = 96
const LUMPS = [[[0, 0, 0, 0.36], [0.13, 0.08, 0.06, 0.22]], [[0, 0, 0, 0.3], [-0.12, 0.1, -0.05, 0.2], [0.1, -0.08, 0.1, 0.16]], [[0, 0, 0, 0.26], [0.11, 0, 0.08, 0.18]], [[0, 0, 0, 0.22]], [[0, 0, 0, 0.18], [0.08, 0.06, -0.04, 0.12]]]
const COALS = [[0.46, 0.1, 0.1, 0.52], [-0.46, -0.1, 0, 0.46], [0.1, 0.46, -0.1, 0.46], [0, -0.1, 0.46, 0.5], [-0.1, 0.1, -0.46, 0.44]]
const BALL = [[0, -0.33, 0.05, 0.13], [0, 0.34, 0.02, 0.13], [0.34, 0, 0.06, 0.12], [-0.34, 0, 0.04, 0.12], [0.04, 0.02, 0.47, 0.14], [0, 0, -0.44, 0.11], [-0.3, -0.24, 0.24, 0.1], [0.3, 0.26, 0.24, 0.1], [0.22, -0.3, -0.16, 0.1], [-0.22, 0.3, -0.18, 0.1], [-0.14, -0.1, 0.4, 0.09], [0.16, 0.14, 0.38, 0.09]]

const VS = /* glsl */ `
attribute vec4 iA, iQ; attribute vec2 iK; attribute vec3 aC; varying vec3 vC, wP, wN;
vec3 turn(vec4 q, vec3 v){ return v + 2. * cross(q.xyz, cross(q.xyz, v) + q.w * v); }
void main(){ vC = aC; wN = turn(iQ, normal); wP = turn(iQ, position) * iA.w + iA.xyz;
  gl_Position = abs(aC.z - iK.x) < .5 ? projectionMatrix * viewMatrix * vec4(wP, 1.) : vec4(2., 2., 2., 1.); }`
const FS = /* glsl */ `varying vec3 vC, wP, wN;
void main(){ float f = .8 + .2 * sin(uTime * 5. + vC.y * 40.) * sin(uTime * 13. + vC.y * 17.);
  vec3 c = vC.x > .5 ? mix(vec3(1.5, .2, .02), vec3(2.3, .66, .1), vC.y) * f : vec3(.052, .046, .044) * (.7 + .6 * vC.y) * lightOn(normalize(wN), wP, .9); gl_FragColor = finish(c, wP); }`

export class Coals {
  private a = new Float32Array(MAX * 4); private q = new Float32Array(MAX * 4); private k = new Float32Array(MAX * 2); private n = 0
  private geo = new THREE.InstancedBufferGeometry(); private mesh: THREE.Mesh; private at: THREE.InstancedBufferAttribute[]
  constructor(scene: THREE.Object3D) {
    // (aC: 1 a coal, its own shade, its kind)
    const pos: number[] = [], nor: number[] = [], col: number[] = [], idx: number[] = []; let seed = 7
    const r = () => (seed = (seed * 16807) % 2147483647) / 2147483647
    const box = (kind: number, hot: number, x: number, y: number, z: number, w: number, h: number, d: number, turn: number) => { const g = new THREE.BoxGeometry(w, h, d).rotateY(turn).translate(x, y, z), o = pos.length / 3, tint = r(); pos.push(...g.attributes.position.array); nor.push(...g.attributes.normal.array); idx.push(...[...g.index!.array].map((i) => i + o)); for (let i = 0; i < 24; i++) col.push(hot, tint, kind) }
    LUMPS.forEach((L, k) => {
      // (each lump with two of its sides a block less: stepped, not a cube)
      for (const [x, y, z, d] of L) { const a = r() * 1.57, e = d * 0.72; box(k, 0, x, z, y, d, e, e, a); box(k, 0, x, z, y, e, d * 0.92, e, a); box(k, 0, x, z, y, e, e, d, a) }
      const d = L[0][3]; for (const [x, y, z, s] of COALS.slice(0, 4 + (k % 2))) box(k, 1, x * d, z * d, y * d, s * d, s * d, s * d, r() * 1.57)
    })
    for (const [x, y, z, d] of BALL) box(PIECES, 1, x, z, y, d, d, d, r() * 1.57)
    const g = this.geo; g.setIndex(idx); g.setAttribute('position', new THREE.Float32BufferAttribute(pos, 3)); g.setAttribute('normal', new THREE.Float32BufferAttribute(nor, 3)); g.setAttribute('aC', new THREE.Float32BufferAttribute(col, 3)); g.instanceCount = 0
    this.at = ([[this.a, 4, 'iA'], [this.q, 4, 'iQ'], [this.k, 2, 'iK']] as const).map(([d, s, n]) => { const t = new THREE.InstancedBufferAttribute(d, s).setUsage(THREE.DynamicDrawUsage); g.setAttribute(n, t); return t })
    this.mesh = new THREE.Mesh(g, material(VS, FS).main); this.mesh.frustumCulled = false; this.mesh.visible = false; this.mesh.renderOrder = 1; scene.add(this.mesh)
  }
  /** scale: against a boulder one metre across */
  put(kind: number, x: number, y: number, z: number, scale: number, qx: number, qy: number, qz: number, qw: number) {
    if (this.n >= MAX) return
    const i = this.n++, o = i * 4, a = this.a, q = this.q
    a[o] = x; a[o + 1] = y; a[o + 2] = z; a[o + 3] = scale; q[o] = qx; q[o + 1] = qy; q[o + 2] = qz; q[o + 3] = qw; this.k[i * 2] = kind
  }
  /** all of this picture are in: they are drawn, and the next begins */
  done() { const n = this.n; this.n = 0; this.geo.instanceCount = n; this.mesh.visible = n > 0; if (n) for (const t of this.at) { t.clearUpdateRanges(); t.addUpdateRange(0, n * t.itemSize); t.needsUpdate = true } }
}
