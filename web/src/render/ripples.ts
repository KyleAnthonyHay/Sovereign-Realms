// Water that answers: a field of ripples and foam about the focus, stirred by legs, hulls and what falls in, run on the
// graphics card (the browser's stand-in for the original's fluid patches, VLNinja.cpp TickWater).
import * as THREE from 'three'
import { G } from './shade.ts'

const N = 512, MAX = 160
/** GLSL: slope (xy), foam (z) of the water about a point; nothing outside the field */
export const RIPPLE = /* glsl */ `
uniform sampler2D uRip; uniform vec4 uRipAt;
vec4 rip(vec2 g){
  if (uRipAt.w < .5) return vec4(0.);
  vec2 uv = (g - uRipAt.xy) / uRipAt.z + .5, e = abs(uv - .5); float k = smoothstep(.5, .43, max(e.x, e.y));
  if (k <= 0.) return vec4(0.);
  const float o = 1. / 512.;
  vec4 c = texture2D(uRip, uv);
  float x = texture2D(uRip, uv + vec2(o, 0.)).r - texture2D(uRip, uv - vec2(o, 0.)).r, y = texture2D(uRip, uv + vec2(0., o)).r - texture2D(uRip, uv - vec2(0., o)).r;
  return vec4(vec2(x, y) * 5.2, c.b, c.r) * k;
}
`
const QUAD = /* glsl */ `varying vec2 vU; void main(){ vU = position.xy * .5 + .5; gl_Position = vec4(position.xy, 0., 1.); }`
// r: height, g: height one step ago, b: foam
const STEP = /* glsl */ `precision highp float; varying vec2 vU; uniform sampler2D uT; uniform vec2 uMove; uniform float uKeep, uFade;
void main(){
  vec2 u = vU + uMove; const float o = 1. / 512.;
  if (max(abs(u.x - .5), abs(u.y - .5)) > .498) { gl_FragColor = vec4(0.); return; }
  vec4 c = texture2D(uT, u);
  float a = texture2D(uT, u + vec2(o, 0.)).r, b = texture2D(uT, u - vec2(o, 0.)).r, d = texture2D(uT, u + vec2(0., o)).r, e = texture2D(uT, u - vec2(0., o)).r;
  float lap = a + b + d + e - 4. * c.r, edge = smoothstep(.5, .46, max(abs(vU.x - .5), abs(vU.y - .5)));
  float h = (c.r + (c.r - c.g) * uKeep + lap * .22) * edge;
  float f = max(0., c.b * uFade - .0012); f += (texture2D(uT, u + vec2(1.5 * o, 0.)).b + texture2D(uT, u - vec2(1.5 * o, 0.)).b + texture2D(uT, u + vec2(0., 1.5 * o)).b + texture2D(uT, u - vec2(0., 1.5 * o)).b - 4. * c.b) * .035;
  gl_FragColor = vec4(clamp(h, -1.5, 1.5), c.r, clamp(f, 0., 1.4), 1.);
}`
// iA: middle and half sizes in metres, iB: heading (cos, sin), push, foam
const STAMP_VS = /* glsl */ `attribute vec4 iA; attribute vec4 iB; varying vec2 vU; varying vec2 vK; uniform vec4 uAt;
void main(){ vU = position.xy; vK = iB.zw; vec2 p = position.xy * iA.zw, q = iA.xy + vec2(p.x * iB.x - p.y * iB.y, p.x * iB.y + p.y * iB.x); gl_Position = vec4((q - uAt.xy) / uAt.z * 2., 0., 1.); }`
const STAMP_FS = /* glsl */ `precision highp float; varying vec2 vU; varying vec2 vK;
void main(){ float d = dot(vU, vU); if (d > 1.) discard; float k = (1. - d) * (1. - d); gl_FragColor = vec4(vK.x * k, 0., vK.y * k, 0.); }`

export class Ripples {
  /** is there a card that can do it, and is it wanted */
  readonly able: boolean
  on = true
  private a: THREE.WebGLRenderTarget
  private b: THREE.WebGLRenderTarget
  private cam = new THREE.OrthographicCamera(-1, 1, 1, -1, 0, 1)
  private step: THREE.Mesh<THREE.BufferGeometry, THREE.ShaderMaterial>
  private stamp: THREE.Mesh<THREE.InstancedBufferGeometry, THREE.ShaderMaterial>
  private A: THREE.InstancedBufferAttribute
  private B: THREE.InstancedBufferAttribute
  private n = 0
  private at = new THREE.Vector4(1e9, 0, 64, 0)
  private acc = 0
  /** seconds the water still has to come to rest */
  private live = 0
  private clear = true
  private _c = new THREE.Color()
  constructor(gl: THREE.WebGLRenderer) {
    this.able = gl.extensions.has('EXT_color_buffer_float') || gl.extensions.has('EXT_color_buffer_half_float')
    const mk = () => new THREE.WebGLRenderTarget(N, N, { type: THREE.HalfFloatType, format: THREE.RGBAFormat, depthBuffer: false, magFilter: THREE.LinearFilter, minFilter: THREE.LinearFilter, generateMipmaps: false })
    this.a = mk(); this.b = mk()
    const g = new THREE.BufferGeometry(); g.setAttribute('position', new THREE.BufferAttribute(new Float32Array([-1, -1, 0, 3, -1, 0, -1, 3, 0]), 3))
    this.step = new THREE.Mesh(g, new THREE.ShaderMaterial({ vertexShader: QUAD, fragmentShader: STEP, depthTest: false, depthWrite: false, uniforms: { uT: { value: null }, uMove: { value: new THREE.Vector2() }, uKeep: { value: 0.985 }, uFade: { value: 0.99 } } })); this.step.frustumCulled = false
    const s = new THREE.InstancedBufferGeometry(); s.setAttribute('position', new THREE.BufferAttribute(new Float32Array([-1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0]), 3)); s.setIndex([0, 1, 2, 0, 2, 3])
    this.A = new THREE.InstancedBufferAttribute(new Float32Array(MAX * 4), 4).setUsage(THREE.DynamicDrawUsage); this.B = new THREE.InstancedBufferAttribute(new Float32Array(MAX * 4), 4).setUsage(THREE.DynamicDrawUsage)
    s.setAttribute('iA', this.A); s.setAttribute('iB', this.B); s.instanceCount = 0
    this.stamp = new THREE.Mesh(s, new THREE.ShaderMaterial({ vertexShader: STAMP_VS, fragmentShader: STAMP_FS, depthTest: false, depthWrite: false, transparent: true, blending: THREE.CustomBlending, blendSrc: THREE.OneFactor, blendDst: THREE.OneFactor, uniforms: { uAt: { value: this.at } } })); this.stamp.frustumCulled = false
  }
  /** metres across the field */
  get span() { return this.at.z }
  near(x: number, z: number, m = 0) { return this.on && this.able && Math.abs(x - this.at.x) < this.at.z / 2 + m && Math.abs(z - this.at.y) < this.at.z / 2 + m }
  /** stirs the water: an oval of half sizes a (along the heading) and b at a place of the picture's axes; push in metres, foam 0..1 */
  stir(x: number, z: number, a: number, b: number, c: number, s: number, push: number, foam: number) {
    if (this.n >= MAX || !this.near(x, z, a)) return
    this.A.setXYZW(this.n, x, z, a, b); this.B.setXYZW(this.n++, c, s, push, foam)
  }
  disc(x: number, z: number, r: number, push: number, foam: number) { this.stir(x, z, r, r, 1, 0, push, foam) }
  update(gl: THREE.WebGLRenderer, focus: THREE.Vector3, span: number, dt: number) {
    const on = this.on && this.able
    G.uRipAt.value.w = 0
    if (!on) { this.n = 0; return }
    // the field lies about what one looks at, as wide as the picture asks, and moves by whole texels
    const wide = span < 45 ? 48 : span < 110 ? 96 : 160, px = wide / N, x = Math.round(focus.x / px) * px, z = Math.round(focus.z / px) * px, S = this.step.material.uniforms
    if (this.at.z !== wide || Math.hypot(x - this.at.x, z - this.at.y) > wide * 0.6) this.clear = true
    const mx = (x - this.at.x) / wide, mz = (z - this.at.y) / wide
    this.at.set(x, z, wide, 1)
    if (this.n) this.live = 5; else this.live -= dt
    if (this.live <= 0 && !this.clear) { this.clear = true; return }
    const old = gl.getRenderTarget(), auto = gl.autoClear; gl.autoClear = false
    if (this.clear) { gl.getClearColor(this._c); const al = gl.getClearAlpha(); gl.setClearColor(0, 0); for (const t of [this.a, this.b]) { gl.setRenderTarget(t); gl.clear(true, false, false) } gl.setClearColor(this._c, al); this.clear = false; S.uMove.value.set(0, 0) } else S.uMove.value.set(mx, mz)
    if (this.live > 0) {
      this.acc = Math.min(this.acc + dt, 0.05)
      let steps = Math.floor(this.acc * 60 + 1e-3); this.acc -= steps / 60
      if (!steps && (mx || mz || this.n)) steps = 1
      S.uFade.value = Math.exp(-1 / 60 / 1.7)
      // (first the field is brought along to its new middle, then stirred)
      for (let i = 0; i < Math.max(1, steps); i++) {
        if (steps) { S.uT.value = this.a.texture; gl.setRenderTarget(this.b); gl.render(this.step, this.cam); const t = this.a; this.a = this.b; this.b = t; S.uMove.value.set(0, 0) }
        if (i || !this.n) continue
        for (const a of [this.A, this.B]) { a.clearUpdateRanges(); a.addUpdateRange(0, this.n * 4); a.needsUpdate = true }
        this.stamp.geometry.instanceCount = this.n; gl.setRenderTarget(this.a); gl.render(this.stamp, this.cam)
      }
    }
    gl.setRenderTarget(old); gl.autoClear = auto; this.n = 0
    G.uRip.value = this.a.texture; G.uRipAt.value.copy(this.at)
  }
  fresh() { this.clear = true; this.n = 0; this.live = 0 }
}
