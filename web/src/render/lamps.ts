// Fire in the dark: the troops' torches and belt lanterns, the lamps on houses and quays, and the light they all throw.
// However many there are, the ground and what stands on it look their light up in one small picture laid over the field, so an army costs what one man does.
import * as THREE from 'three'
import { G, material } from './shade.ts'

const SIZE = 512, MAX = 700
const POOL_VS = /* glsl */ `
attribute vec4 iA; attribute vec4 iB; varying vec2 vD; varying vec4 vL;
void main(){ vD = position.xy * 2. * iA.w; vL = vec4(iA.y - uLampAt.w, iB.x, iA.w, 0.); gl_Position = vec4((iA.x + vD.x - uLampAt.x) / uLampAt.z, (iA.z + vD.y - uLampAt.y) / uLampAt.z, 0., 1.); }`
// r: how strong; g, b: which way it comes from; a: how high it stands (all by strength, so that many add up)
const POOL_FS = /* glsl */ `varying vec2 vD; varying vec4 vL;
void main(){ float d = length(vD), e = d / vL.z; if (e >= 1.) discard; float f = 1. - e * e, w = vL.y * f * f / (1. + d * d * .16);
  // (no float picture to draw into: a quarter of the strength, and the way and the height as shares of it between 0 and 1, sixteen metres either way)
  if (uLampQ > .5) { w *= .25; gl_FragColor = vec4(w, w * (.5 - vD.x / 32.), w * (.5 - vD.y / 32.), w * clamp(.5 + vL.x / 32., 0., 1.)); return; }
  gl_FragColor = vec4(w, -vD.x * w, -vD.y * w, vL.x * w); }`
const FLAME_VS = /* glsl */ `
attribute vec4 iA; attribute vec4 iB; varying vec2 vU; varying vec2 vS; varying float vK;
void main(){
  vec3 r = vec3(viewMatrix[0][0], viewMatrix[1][0], viewMatrix[2][0]), u = vec3(viewMatrix[0][1], viewMatrix[1][1], viewMatrix[2][1]);
  float d = distance(iA.xyz, cameraPosition); vK = iB.z; vS = vec2(iB.w, iA.w); vU = position.xy * 2.; vec3 p;
  // the flame stands up in the world and leans; the glow round it faces the eye and stays a few points wide from far off
  if (iB.z > .5) { float s = max(iA.w, d * .0034); p = iA.xyz + (r * position.x + u * position.y) * s; }
  else { float h = position.y + .5; p = iA.xyz + r * position.x * iA.w * .62 + vec3(iB.x, 0., iB.y) * h * h * iA.w + vec3(0., 1., 0.) * (h - .14) * iA.w; }
  gl_Position = projectionMatrix * viewMatrix * vec4(p, 1.);
}`
const FLAME_FS = /* glsl */ `varying vec2 vU; varying vec2 vS; varying float vK; uniform sampler2D uNoise;
void main(){
  float d = length(vU);
  if (vK > .5) { float a = max(0., 1. - d); a *= a * a; gl_FragColor = vec4(vec3(1., .56, .22) * a * vS.x, 1.); return; }
  float h = vU.y * .5 + .5, n = texture2D(uNoise, vec2(vU.x * .11 + vS.x, h * .2 - uTime * .55 + vS.x * 3.)).g - .5, m = texture2D(uNoise, vec2(vU.x * .3 - vS.x, h * .45 - uTime * 1.1)).g - .5;
  float wide = mix(.62, .02, pow(h, 1.25)) * smoothstep(0., .16, h), x = abs(vU.x + n * h * .9 + m * h * .35);
  float body = 1. - smoothstep(wide * .35, wide + .03, x), heat = body * (1.15 - h * .8);
  if (body < .02) discard;
  gl_FragColor = vec4(mix(vec3(1., .2, .02), vec3(1., .86, .42), smoothstep(.25, 1., heat)) * body, 1.);
}`
const STICK_VS = /* glsl */ `
attribute vec4 iA; attribute vec4 iB; attribute vec3 color; varying vec3 vC, wP, wN; varying float vG;
void main(){ float c = cos(iB.x), s = sin(iB.x); vec3 p = position * iA.w, n = normal; float t = iB.y, ct = cos(t), st = sin(t);
  p = vec3(p.x, p.y * ct - p.z * st, p.y * st + p.z * ct); n = vec3(n.x, n.y * ct - n.z * st, n.y * st + n.z * ct);
  wP = vec3(p.x * c + p.z * s, p.y, -p.x * s + p.z * c) + iA.xyz; wN = vec3(n.x * c + n.z * s, n.y, -n.x * s + n.z * c); vC = color; vG = iB.z; gl_Position = projectionMatrix * viewMatrix * vec4(wP, 1.); }`
const STICK_FS = /* glsl */ `varying vec3 vC, wP, wN; varying float vG;
void main(){ bool hot = vC.r > .9; vec3 c = hot ? mix(vec3(.12, .09, .06), vec3(2.6, 1.35, .42), vG) : vC * lightOn(normalize(wN), wP, .9); gl_FragColor = finish(c, wP); }`

/** a flame's flicker: smooth, never twice the same, about -.5 .. .5 */
export const flicker = (t: number, seed: number) => 0.24 * Math.sin(t * 10.7 + seed * 91) * Math.sin(t * 3.1 + seed * 17) + 0.16 * Math.sin(t * 27 + seed * 53) * Math.sin(t * 7.3 + seed * 5) + 0.1 * Math.sin(t * 59.7 + seed * 23)

class Many {
  readonly mesh: THREE.Mesh
  readonly a: Float32Array; readonly b: Float32Array
  n = 0
  private geo: THREE.InstancedBufferGeometry
  private at: THREE.InstancedBufferAttribute[]
  constructor(shape: THREE.BufferGeometry, mat: THREE.Material, max: number) {
    const g = this.geo = new THREE.InstancedBufferGeometry(); g.index = shape.index
    for (const k of Object.keys(shape.attributes)) g.setAttribute(k, shape.attributes[k])
    this.a = new Float32Array(max * 4); this.b = new Float32Array(max * 4)
    this.at = [this.a, this.b].map((x) => new THREE.InstancedBufferAttribute(x, 4).setUsage(THREE.DynamicDrawUsage)); g.setAttribute('iA', this.at[0]); g.setAttribute('iB', this.at[1]); g.instanceCount = 0
    this.mesh = new THREE.Mesh(g, mat); this.mesh.frustumCulled = false; this.mesh.visible = false; this.max = max
  }
  private max: number
  add(x: number, y: number, z: number, w: number, p: number, q: number, r: number, s: number) {
    if (this.n >= this.max) return
    const o = this.n++ * 4, a = this.a, b = this.b
    a[o] = x; a[o + 1] = y; a[o + 2] = z; a[o + 3] = w; b[o] = p; b[o + 1] = q; b[o + 2] = r; b[o + 3] = s
  }
  done() { this.geo.instanceCount = this.n; this.mesh.visible = this.n > 0; if (this.n) for (const t of this.at) { t.clearUpdateRanges(); t.addUpdateRange(0, this.n * 4); t.needsUpdate = true } }
}
/** boxes in one shape, each with its colour */
function boxes(list: [number, number, number, number, number, number, number, number, number][]) {
  const pos: number[] = [], nor: number[] = [], col: number[] = [], idx: number[] = []
  for (const [x, y, z, w, h, d, r, g, b] of list) {
    const q = new THREE.BoxGeometry(w, h, d).translate(x, y, z), o = pos.length / 3
    pos.push(...q.attributes.position.array); nor.push(...q.attributes.normal.array); idx.push(...[...q.index!.array].map((i) => i + o))
    for (let i = 0; i < 24; i++) col.push(r, g, b)
  }
  const g = new THREE.BufferGeometry(); g.setIndex(idx)
  g.setAttribute('position', new THREE.Float32BufferAttribute(pos, 3)); g.setAttribute('normal', new THREE.Float32BufferAttribute(nor, 3)); g.setAttribute('color', new THREE.Float32BufferAttribute(col, 3))
  return g
}

export class Lamps {
  private rt: THREE.WebGLRenderTarget; private able: boolean | null = null
  private target(type: THREE.TextureDataType) { return new THREE.WebGLRenderTarget(SIZE, SIZE, { type, format: THREE.RGBAFormat, depthBuffer: false, minFilter: THREE.LinearFilter, magFilter: THREE.LinearFilter, generateMipmaps: false }) }
  private pools: Many; private flames: Many; private torches: Many; private lanterns: Many
  private field = new THREE.Scene()
  private cam = new THREE.Camera()
  private time = 0
  private on = false
  constructor(scene: THREE.Scene) {
    const quad = new THREE.PlaneGeometry(1, 1), add = { transparent: true, depthWrite: false, blending: THREE.AdditiveBlending, side: THREE.DoubleSide }
    const pool = material(POOL_VS, POOL_FS, add).main; pool.depthTest = false; pool.blending = THREE.CustomBlending; pool.blendEquation = THREE.AddEquation; pool.blendSrc = pool.blendDst = THREE.OneFactor
    this.pools = new Many(quad, pool, MAX); this.field.add(this.pools.mesh)
    const flame = material(FLAME_VS, FLAME_FS.replace('uniform sampler2D uNoise;', ''), add).main; flame.blending = THREE.CustomBlending; flame.blendSrc = flame.blendDst = THREE.OneFactor
    this.flames = new Many(quad, flame, MAX * 2); this.flames.mesh.renderOrder = 22; scene.add(this.flames.mesh)
    const stick = material(STICK_VS, STICK_FS, {}).main
    this.torches = new Many(boxes([[0, 0.17, 0, 0.055, 0.62, 0.055, 0.17, 0.095, 0.045], [0, 0.49, 0, 0.11, 0.15, 0.11, 0.05, 0.035, 0.026], [0, 0.42, 0, 0.125, 0.03, 0.125, 0.2, 0.17, 0.13]]), stick, MAX); scene.add(this.torches.mesh)
    this.lanterns = new Many(boxes([[0, -0.1, 0, 0.09, 0.11, 0.09, 1, 0.6, 0.2], [0, -0.03, 0, 0.13, 0.03, 0.13, 0.07, 0.06, 0.055], [0, -0.17, 0, 0.13, 0.03, 0.13, 0.07, 0.06, 0.055], [0.055, -0.1, 0.055, 0.018, 0.13, 0.018, 0.07, 0.06, 0.055], [-0.055, -0.1, 0.055, 0.018, 0.13, 0.018, 0.07, 0.06, 0.055], [0.055, -0.1, -0.055, 0.018, 0.13, 0.018, 0.07, 0.06, 0.055], [-0.055, -0.1, -0.055, 0.018, 0.13, 0.018, 0.07, 0.06, 0.055], [0, 0.01, 0, 0.02, 0.06, 0.02, 0.07, 0.06, 0.055]]), stick, MAX); scene.add(this.lanterns.mesh)
    this.rt = this.target(THREE.HalfFloatType); G.uLamps.value = this.rt.texture
  }
  private crowd: number[] = []
  private cells = new Map<number, number>()
  begin(dt: number) { this.time += dt; this.crowd.length = 0; this.pools.n = this.flames.n = this.torches.n = this.lanterns.n = 0 }
  /** a light on the field (three's axes): how strong (a torch is 1), how far, and which one it is, for its flicker */
  light(x: number, y: number, z: number, power: number, reach: number, seed: number, crowd = false) {
    const f = flicker(this.time, seed)
    if (crowd && this.pools.n < MAX) this.crowd.push(this.pools.n)
    this.pools.add(x + 0.05 * f, y, z - 0.04 * f, reach, power * (1 + 0.42 * f), 0, 0, 0)
  }
  /** a fire standing free: its foot at y, about `size` high */
  flame(x: number, y: number, z: number, size: number, seed: number) { this.flames.add(x, y + 0.14 * size, z, size, 0.07 * Math.sin(this.time * 2.3 + seed * 40), 0.07 * Math.cos(this.time * 1.9 + seed * 23), 0, seed) }
  glow(x: number, y: number, z: number, size: number, k: number) { this.flames.add(x, y, z, size, 0, 0, 1, k) }
  /** a torch by its grip: `up` 0 at the belt .. 1 held up, `burn` 0 .. 1; the flame leans (lx, lz) */
  torch(x: number, y: number, z: number, yaw: number, up: number, burn: number, lx: number, lz: number, seed: number) {
    const s = 0.4 + 0.6 * up, tilt = 0.17 + (1 - up) * 1.9
    this.torches.add(x, y, z, s, yaw, tilt, 0, 0)
    if (burn <= 0.02) return
    const h = 0.56 * s, X = x + Math.sin(yaw) * Math.sin(tilt) * h, Y = y + Math.cos(tilt) * h, Z = z + Math.cos(yaw) * Math.sin(tilt) * h
    this.flames.add(X, Y, Z, 0.5 * burn, lx + 0.09 * Math.sin(this.time * 2.3 + seed * 40), lz + 0.09 * Math.cos(this.time * 1.9 + seed * 23), 0, seed)
    this.glow(X, Y + 0.12, Z, 0.95, 0.34 * burn); this.light(X, Y + 0.15, Z, burn, 11, seed, true)
  }
  /** an open fire: a few flames standing in one another, and their glow */
  fire(x: number, y: number, z: number, size: number, seed: number) { for (let i = 0; i < 3; i++) this.flames.add(x + (i - 1) * size * 0.22, y, z + (i & 1 ? 0.2 : -0.1) * size, size * (1 - 0.22 * (i & 1 ? 0 : 1)), 0.1 * Math.sin(this.time * 2.1 + seed * 40 + i), 0.1 * Math.cos(this.time * 1.7 + seed * 23 + i), 0, seed + i * 0.27); this.glow(x, y + size * 0.4, z, size * 1.9, 0.3) }
  lantern(x: number, y: number, z: number, yaw: number, swing: number, burn: number, seed: number) {
    this.lanterns.add(x, y, z, 1, yaw, swing, burn, 0)
    if (burn > 0.02) { this.glow(x, y - 0.1, z, 0.55, 0.3 * burn); this.light(x, y + 0.05, z, 0.34 * burn, 7.5, seed, true) }
  }
  /** the picture of all of it, before the scene is drawn */
  render(gl: THREE.WebGLRenderer, focus: THREE.Vector3, span: number, dark: number) {
    // a torch among n others within nine metres gives (1 + n)^-.5 of its light, so an army does not blaze (six-metre squares, three by three)
    if (this.crowd.length > 1) {
      const C = this.cells, a = this.pools.a, b = this.pools.b; C.clear()
      for (const i of this.crowd) { const k = Math.floor(a[i * 4] / 6) * 4096 + Math.floor(a[i * 4 + 2] / 6); C.set(k, (C.get(k) ?? 0) + 1) }
      for (const i of this.crowd) { const k = Math.floor(a[i * 4] / 6) * 4096 + Math.floor(a[i * 4 + 2] / 6); let n = -1; for (let u = -1; u <= 1; u++) for (let v = -1; v <= 1; v++) n += C.get(k + u * 4096 + v) ?? 0; if (n > 0) b[i * 4] /= Math.sqrt(1 + n * 0.78) }
    }
    this.pools.done(); this.flames.done(); this.torches.done(); this.lanterns.done()
    const want = this.pools.n > 0
    G.uLampK.value = want ? 1 : 0
    if (!want && !this.on) return
    this.on = want; void dark
    // a machine that cannot draw into a float picture gets one of bytes, with the light packed into it (POOL_FS, and `lamps` in shade.ts)
    if (this.able === null) { this.able = gl.extensions.has('EXT_color_buffer_float') || gl.extensions.has('EXT_color_buffer_half_float'); if (!this.able) { this.rt.dispose(); this.rt = this.target(THREE.UnsignedByteType); G.uLamps.value = this.rt.texture; G.uLampQ.value = 1 } }
    G.uLampAt.value.set(focus.x, focus.z, Math.min(400, Math.max(45, span * 1.5)), focus.y)
    gl.setRenderTarget(this.rt); gl.setClearColor(0, 0); gl.clear(true, false, false); if (want) gl.render(this.field, this.cam); gl.setRenderTarget(null)
  }
  clear() { this.begin(0); this.pools.done(); this.flames.done(); this.torches.done(); this.lanterns.done(); G.uLampK.value = 0 }
}
