// Water that answers: a small simulation of our own that follows the view. Waves and the flow under them (height and the
// water's way, on a staggered grid), white water carried along, the rivers' current, the shore that stops and throws
// back what runs at it. Legs, hulls, wings and what falls in stir it; the water's own material reads it for its slope,
// its height and its foam (the browser's stand-in for the original's FluidNinja patches: VLNinja.cpp TickWater, whose
// sizes, reach and strengths these are: 24 m about waders, 48 m about boats, 512 x 512, a round patch that fades).
import * as THREE from 'three'
import type { GameMap } from '../core/map.ts'
import { G } from './shade.ts'

const MAX = 224
/** metres a second a wave runs (the waders' fine patch can hold 1.9: there the ripples are small and slow); seconds a wave and the white water last; seconds it stays after the last touch (WaterLinger) */
const SPEED = 3.2, CALM = 2.6, FOAM_S = 2.5, LINGER = 4
/** the rivers run this fast (what the river's own ripples slide at: water.ts) */
export const CURRENT = 1.44
/** how the patch shows (after M_W2_Water's NinjaSlope, NinjaMax, NinjaFoam, NinjaFoamFloor) */
const SLOPE = 3, FOAM = 2.5, FLOOR = 0.05
/** a point's way (m/s) into the water's own (sim units a second), and how fast that carries foam (m/s for one unit) */
const PUSH = 0.033, CARRY = 3.2

/** GLSL: slope (xy), foam (z) and height (w, metres) of the stirred water about a point, and in ripCrest how sharply it is bent
 *  there (above 0 on a crest, which gathers the light); nothing outside the patch */
export const RIPPLE = /* glsl */ `
uniform sampler2D uRip; uniform vec4 uRipAt, uRipK; float ripCrest;
vec4 rip(vec2 g){
  ripCrest = 0.;
  if (uRipAt.w <= 0.) return vec4(0.);
  vec2 uv = (g - uRipAt.xy) / uRipAt.z + .5; float k = clamp((.5 - length(uv - .5)) * uRipK.w, 0., 1.);
  if (k <= 0.) return vec4(0.);
  k = k * k * (3. - 2. * k) * uRipAt.w;
  vec4 c = texture2D(uRip, uv);
  float e = texture2D(uRip, uv + vec2(uRipK.x, 0.)).r, w = texture2D(uRip, uv - vec2(uRipK.x, 0.)).r, n = texture2D(uRip, uv + vec2(0., uRipK.x)).r, s_ = texture2D(uRip, uv - vec2(0., uRipK.x)).r;
  vec2 s = vec2(e - w, n - s_) * .5; ripCrest = (4. * c.r - e - w - n - s_) * uRipK.y * uRipK.y * .09 * k;
  return vec4(clamp(s * uRipK.y, -.34, .34), clamp((c.a - ${FLOOR}) * uRipK.z, 0., 1.), c.r) * k;
}
`
const QUAD = /* glsl */ `varying vec2 vU; void main(){ vU = position.xy * .5 + .5; gl_Position = vec4(position.xy, 0., 1.); }`
// r: height, g and b: the water's way through this texel's east and north faces, a: white water
// uAt: the patch's middle, its width, one texel; uFrom: where the old patch lay in the new (shift, scale); uK: Courant
// number, what a wave keeps a step, what foam keeps, seconds a step
const STEP = /* glsl */ `precision highp float; varying vec2 vU; uniform sampler2D uT, uHeight, uFlow; uniform vec4 uAt, uFrom, uK; uniform float uHalf;
// is there water here (1), and which way the river runs
float wet(vec2 p, out vec2 cur){
  vec2 uv = vec2(p.x + uHalf, uHalf - p.y) / (2. * uHalf); vec4 f = texture2D(uFlow, uv);
  cur = (f.rg * 255. - 128.) / 127. * 2.; if (dot(cur, cur) < .0004) cur = vec2(0.);
  if (max(abs(uv.x - .5), abs(uv.y - .5)) > .5) return 1.;
  return max(smoothstep(.35, .65, f.a), smoothstep(-.015, -.07, texture2D(uHeight, uv).r));
}
void main(){
  float o = uAt.w, dx = uAt.z * o; vec2 p = uAt.xy + (vU - .5) * uAt.z, cur, no;
  float wc = wet(p, cur), wr = wet(p + vec2(dx, 0.), no), wl = wet(p - vec2(dx, 0.), no), wu = wet(p + vec2(0., dx), no), wd = wet(p - vec2(0., dx), no);
  // where this water was a step ago: the patch has moved under it, and a river carries it along
  vec2 u = (vU - .5) * uFrom.z + .5 + uFrom.xy - cur * uK.w / uAt.z * uFrom.z;
  if (max(abs(u.x - .5), abs(u.y - .5)) > .5 - o || wc <= 0.) { gl_FragColor = vec4(0.); return; }
  vec4 c = texture2D(uT, u), R = texture2D(uT, u + vec2(o, 0.)), L = texture2D(uT, u - vec2(o, 0.)), U = texture2D(uT, u + vec2(0., o)), D = texture2D(uT, u - vec2(0., o));
  float k = uK.x;
  // the slope sets the water going; land lets none through, so a wave is thrown back from it
  float vx = (c.g - k * (R.r - c.r)) * wc * wr, vy = (c.b - k * (U.r - c.r)) * wc * wu;
  float vl = (L.g - k * (c.r - L.r)) * wl * wc, vd = (D.b - k * (c.r - D.r)) * wd * wc;
  float h = c.r - k * (vx - vl + vy - vd);
  h += ((R.r - c.r) * wr + (L.r - c.r) * wl + (U.r - c.r) * wu + (D.r - c.r) * wd) * .005;
  // (the patch's rim swallows what reaches it: nothing comes back from there)
  float rim = smoothstep(.5, .455, max(abs(vU.x - .5), abs(vU.y - .5))) * uK.y;
  h *= rim * wc; vx *= rim; vy *= rim;
  // white water goes with the water under it, thins, and makes itself where a wave stands steep or slaps at the land
  vec2 way = vec2(c.g + L.g, c.b + D.b) * .5 * ${CARRY} * uK.w / uAt.z; float far = length(way); if (far > 1.5 * o) way *= 1.5 * o / far;
  float f = texture2D(uT, u - way).a;
  f += (R.a + L.a + U.a + D.a - 4. * c.a) * .02;
  f = max(0., f * uK.z - .0009);
  float steep = length(vec2(R.r - L.r, U.r - D.r)) / (2. * dx), land = 1. - min(min(wr, wl), min(wu, wd));
  f += smoothstep(.08, .35, steep) * .02 + land * smoothstep(.012, .09, abs(h)) * .04;
  gl_FragColor = vec4(clamp(h, -1.2, 1.2), clamp(vec2(vx, vy), -2., 2.), clamp(f * rim / uK.y, 0., 1.5));
}`
// iA: middle and half sizes in metres, iB: heading (cos, sin), height, foam, iC: the way it pushes the water
const STAMP_VS = /* glsl */ `attribute vec4 iA; attribute vec4 iB; attribute vec2 iC; varying vec2 vU; varying vec4 vK; uniform vec4 uAt;
void main(){
  // (never smaller than the grid can hold: a far patch still feels a man's legs)
  float least = 1.6 * uAt.z * uAt.w, grow = max(1., least / min(iA.z, iA.w)); vec2 half_ = iA.zw * grow;
  vU = position.xy; vK = vec4(iB.z, iC, iB.w) / (grow * grow);
  vec2 p = position.xy * half_, q = iA.xy + vec2(p.x * iB.x - p.y * iB.y, p.x * iB.y + p.y * iB.x); gl_Position = vec4((q - uAt.xy) / uAt.z * 2., 0., 1.);
}`
const STAMP_FS = /* glsl */ `precision highp float; varying vec2 vU; varying vec4 vK;
void main(){ float d = dot(vU, vU); if (d > 1.) discard; float k = (1. - d) * (1. - d); gl_FragColor = vK * k; }`

/** where the rivers are and how they run, for the card (r, g: the current in the picture's x and z, 128 = none; a: river) and for us */
export function flowMap(map: GameMap) {
  const n = map.n >> 1, H = map.half, d = new Uint8Array(n * n * 4), river = new Uint8Array(n * n), cx = new Float32Array(n * n), cz = new Float32Array(n * n)
  for (let j = 0; j < n; j++) for (let i = 0; i < n; i++) { const o = j * 2 * map.n + i * 2; if (Math.max(map.w[o], map.w[o + 1], map.w[o + map.n], map.w[o + map.n + 1]) > 0.13) river[j * n + i] = 1 }
  const seg: number[][] = []
  for (const r of Object.values(map.meta.rivers)) for (let i = 0; i + 1 < r.length; i++) { const [a, b] = [r[i], r[i + 1]], L = Math.hypot(b[0] - a[0], b[1] - a[1]) || 1; seg.push([(a[0] + b[0]) / 2, (a[1] + b[1]) / 2, (b[0] - a[0]) / L, (b[1] - a[1]) / L]) }
  if (seg.length) for (let k = 0; k < n * n; k++) if (river[k]) {
    const x = (k % n) * map.cell * 2 - H + map.cell, y = Math.floor(k / n) * map.cell * 2 - H + map.cell; let b = 1e9, f = seg[0]
    for (const s of seg) { const q = (s[0] - x) ** 2 + (s[1] - y) ** 2; if (q < b) { b = q; f = s } }
    cx[k] = f[2] * CURRENT; cz[k] = -f[3] * CURRENT
  }
  // (the current reaches a little past the river's own cells: under its banks, and out from its mouth)
  for (let pass = 0; pass < 3; pass++) {
    const ax = cx.slice(), az = cz.slice()
    for (let j = 1; j < n - 1; j++) for (let i = 1; i < n - 1; i++) {
      const k = j * n + i; if (river[k] || ax[k] || az[k]) continue
      let sx = 0, sz = 0, c = 0
      for (const q of [k - 1, k + 1, k - n, k + n]) if (ax[q] || az[q]) { sx += ax[q]; sz += az[q]; c++ }
      if (c) { cx[k] = sx / c * 0.7; cz[k] = sz / c * 0.7 }
    }
  }
  for (let k = 0; k < n * n; k++) { d[k * 4] = Math.round(128 + cx[k] / 2 * 127); d[k * 4 + 1] = Math.round(128 + cz[k] / 2 * 127); d[k * 4 + 3] = river[k] * 255 }
  const t = new THREE.DataTexture(d, n, n, THREE.RGBAFormat); t.magFilter = t.minFilter = THREE.LinearFilter; t.needsUpdate = true
  return { t, n, cx, cz }
}

export class Fluid {
  /** is there a card that can do it (half-float targets to draw into); and is it wanted */
  able: boolean
  on = true
  /** texels a side: 512 as the original's, 256 on the middle setting */
  res = 512
  /** how much is seen of it, 0..1; steps run since the start (for the tests) */
  level = 0; steps = 0
  private a: THREE.WebGLRenderTarget | null = null
  private b: THREE.WebGLRenderTarget | null = null
  private cam = new THREE.OrthographicCamera(-1, 1, 1, -1, 0, 1)
  private step: THREE.Mesh<THREE.BufferGeometry, THREE.ShaderMaterial>
  private stamp: THREE.Mesh<THREE.InstancedBufferGeometry, THREE.ShaderMaterial>
  private A: THREE.InstancedBufferAttribute
  private B: THREE.InstancedBufferAttribute
  private C: THREE.InstancedBufferAttribute
  private n = 0
  private at = new THREE.Vector4(1e9, 0, 48, 1 / 512)
  private acc = 0
  /** seconds since something touched the water; nothing in the targets */
  private idle = 1e9; private blank = true
  private flow: ReturnType<typeof flowMap>
  private half: number
  private _c = new THREE.Color()
  constructor(gl: THREE.WebGLRenderer, map: GameMap, height: THREE.Texture) {
    this.able = gl.capabilities.isWebGL2 !== false && (gl.extensions.has('EXT_color_buffer_float') || gl.extensions.has('EXT_color_buffer_half_float'))
    this.flow = flowMap(map); this.half = map.half
    const g = new THREE.BufferGeometry(); g.setAttribute('position', new THREE.BufferAttribute(new Float32Array([-1, -1, 0, 3, -1, 0, -1, 3, 0]), 3))
    this.step = new THREE.Mesh(g, new THREE.ShaderMaterial({ vertexShader: QUAD, fragmentShader: STEP, depthTest: false, depthWrite: false, uniforms: { uT: { value: null }, uHeight: { value: height }, uFlow: { value: this.flow.t }, uHalf: { value: map.half }, uAt: { value: this.at }, uFrom: { value: new THREE.Vector4(0, 0, 1, 0) }, uK: { value: new THREE.Vector4() } } })); this.step.frustumCulled = false
    const s = new THREE.InstancedBufferGeometry(); s.setAttribute('position', new THREE.BufferAttribute(new Float32Array([-1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0]), 3)); s.setIndex([0, 1, 2, 0, 2, 3])
    const mk = (k: number) => new THREE.InstancedBufferAttribute(new Float32Array(MAX * k), k).setUsage(THREE.DynamicDrawUsage)
    this.A = mk(4); this.B = mk(4); this.C = mk(2)
    s.setAttribute('iA', this.A); s.setAttribute('iB', this.B); s.setAttribute('iC', this.C); s.instanceCount = 0
    this.stamp = new THREE.Mesh(s, new THREE.ShaderMaterial({ vertexShader: STAMP_VS, fragmentShader: STAMP_FS, depthTest: false, depthWrite: false, transparent: true, blending: THREE.CustomBlending, blendSrc: THREE.OneFactor, blendDst: THREE.OneFactor, blendSrcAlpha: THREE.OneFactor, blendDstAlpha: THREE.OneFactor, uniforms: { uAt: { value: this.at } } })); this.stamp.frustumCulled = false
  }
  /** metres across the patch; is it running */
  get span() { return this.at.z }
  get awake() { return !this.blank }
  private get use() { return this.on && this.able }
  near(x: number, z: number, m = 0) { return this.use && Math.abs(x - this.at.x) < this.at.z / 2 + m && Math.abs(z - this.at.y) < this.at.z / 2 + m }
  /** the river's way at a place of the picture's axes (m/s): into `out` */
  current(x: number, z: number, out: { x: number; z: number }) {
    const f = this.flow, i = Math.floor((x + this.half) * f.n / (2 * this.half)), j = Math.floor((this.half - z) * f.n / (2 * this.half))
    if (i < 0 || j < 0 || i >= f.n || j >= f.n) { out.x = out.z = 0; return out }
    out.x = f.cx[j * f.n + i]; out.z = f.cz[j * f.n + i]; return out
  }
  /** stirs the water: an oval of half sizes a (along the heading c, s) and b at a place of the picture's axes; `push` lifts it (metres),
   *  `foam` whitens it, `vx`, `vz` set it going (m/s for the time this stands for: multiply by the frame's seconds) */
  stir(x: number, z: number, a: number, b: number, c: number, s: number, push: number, foam: number, vx = 0, vz = 0) {
    if (this.n >= MAX || !this.near(x, z, Math.max(a, b))) return
    this.A.setXYZW(this.n, x, z, a, b); this.B.setXYZW(this.n, c, s, push, foam); this.C.setXY(this.n++, vx * PUSH, vz * PUSH)
  }
  disc(x: number, z: number, r: number, push: number, foam: number) { this.stir(x, z, r, r, 1, 0, push, foam) }
  /** something that moves through the water for dt seconds (the original's points: a place, its way, a size) */
  point(x: number, z: number, r: number, vx: number, vz: number, dt: number, foam = 1, drive = 1) {
    const v = Math.hypot(vx, vz); if (v < 1e-3) return
    // (what a place has been given when the point has gone over it goes by the point's speed, not by how long it took)
    const k = Math.min(1, v * dt / r) * drive; this.stir(x, z, r, r, 1, 0, 0, 0, vx * k, vz * k)
    // (the white water it leaves lies wider than what drives it)
    if (foam > 0) this.stir(x, z, r * 1.6, r * 1.6, 1, 0, 0, Math.min(1, v / 3) * 6 * foam * dt, 0, 0)
  }
  private targets() {
    if (this.a && this.a.width === this.res) return
    this.a?.dispose(); this.b?.dispose()
    const mk = () => new THREE.WebGLRenderTarget(this.res, this.res, { type: THREE.HalfFloatType, format: THREE.RGBAFormat, depthBuffer: false, magFilter: THREE.LinearFilter, minFilter: THREE.LinearFilter, generateMipmaps: false })
    this.a = mk(); this.b = mk(); this.blank = true; this.dirty = true
  }
  private dirty = true
  /** the patch lies about (x, z) of the picture's axes, `wide` metres across */
  update(gl: THREE.WebGLRenderer, x: number, z: number, wide: number, dt: number) {
    const U = G.uRipAt.value
    if (!this.use) { this.n = 0; U.w = this.level = 0; this.idle = 1e9; if (this.a) { this.a.dispose(); this.b!.dispose(); this.a = this.b = null; this.blank = true } return }
    if (this.n) this.idle = 0; else this.idle += dt
    // asleep: nothing touches the water, and what was there has run out
    this.level = Math.max(0, Math.min(1, this.level + (this.idle < LINGER ? 1.5 : -0.5) * dt))
    if (this.level <= 0 && this.idle >= LINGER) { U.w = 0; this.blank = true; this.dirty = true; this.at.set(x, z, wide, 1 / this.res); return }
    this.targets()
    const N = this.res, px = wide / N, S = this.step.material.uniforms, was = this.at
    x = Math.round(x / px) * px; z = Math.round(z / px) * px
    // woken, or the view has leapt away: it starts from still water
    if (this.blank || Math.hypot(x - was.x, z - was.y) > Math.max(wide, was.z) * 0.6) { this.dirty = true; this.level = Math.min(this.level, dt * 1.5) }
    const old = gl.getRenderTarget(), auto = gl.autoClear; gl.autoClear = false
    if (this.dirty) { gl.getClearColor(this._c); const al = gl.getClearAlpha(); gl.setClearColor(0, 0); for (const t of [this.a!, this.b!]) { gl.setRenderTarget(t); gl.clear(true, false, false) } gl.setClearColor(this._c, al); this.dirty = false; S.uFrom.value.set(0, 0, 1, 0) }
    // (moved by whole texels, so the water stays where it is in the world; a patch of another width is read across)
    else S.uFrom.value.set((x - was.x) / was.z, (z - was.y) / was.z, wide / was.z, 0)
    const moved = S.uFrom.value.x !== 0 || S.uFrom.value.y !== 0 || S.uFrom.value.z !== 1
    was.set(x, z, wide, 1 / N); this.blank = false
    this.acc = Math.min(this.acc + dt, 0.05)
    let steps = Math.floor(this.acc * 60 + 1e-3); this.acc -= steps / 60
    if (!steps && moved) steps = 1
    S.uK.value.set(Math.min(0.68, SPEED / 60 / px), Math.exp(-1 / 60 / CALM), Math.exp(-1 / 60 / FOAM_S), 1 / 60)
    for (let i = 0; i < steps; i++) { S.uT.value = this.a!.texture; gl.setRenderTarget(this.b); gl.render(this.step, this.cam); const t = this.a; this.a = this.b; this.b = t; S.uFrom.value.set(0, 0, 1, 0); this.steps++ }
    if (this.n) {
      for (const a of [this.A, this.B, this.C]) { a.clearUpdateRanges(); a.addUpdateRange(0, this.n * a.itemSize); a.needsUpdate = true }
      this.stamp.geometry.instanceCount = this.n; gl.setRenderTarget(this.a); gl.render(this.stamp, this.cam)
    }
    gl.setRenderTarget(old); gl.autoClear = auto; this.n = 0
    // (the waders' small patch fades from a third of its half width, the wide ones over their last third: never a square)
    G.uRip.value = this.a!.texture; U.set(x, z, wide, this.level); G.uRipK.value.set(1 / N, SLOPE / px, FOAM, wide < 30 ? 3 : 6)
  }
  /** the fields as they are now, for the test scripts: height, way east, way north, foam of every texel */
  peek(gl: THREE.WebGLRenderer): Float32Array | null {
    if (!this.a || this.blank) return null
    const d = new Float32Array(this.res * this.res * 4), old = gl.getRenderTarget(), c = gl.getContext()
    gl.setRenderTarget(this.a); c.readPixels(0, 0, this.res, this.res, c.RGBA, c.FLOAT, d); gl.setRenderTarget(old)
    return d
  }
  fresh() { this.n = 0; this.idle = 1e9; this.level = 0; this.blank = true; this.dirty = true }
}
