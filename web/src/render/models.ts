// The baked models: 16-byte vertices read as four whole numbers, drawn in batches of instances.
import * as THREE from 'three'
import { material } from './shade.ts'
import { Cloth } from './cloth.ts'

export interface Lod { v: number; i: number; o: number; wide: boolean; hd?: number }
export interface Bone { name: string; parent: number; pivot: [number, number, number] }
export interface Model { step: number; lo: number[]; hi: number[]; lods: Lod[]; hd?: number; far?: number[]; lights?: number[][]; bones?: Bone[]; height?: number; own?: Uint8Array; elbow?: [number, number]; blade?: [number, number, number] }

export const UNPACK = /* glsl */ `
attribute uvec4 aV;
uniform float uStep;
vec3 vPos(){ return vec3(float(int(aV.x << 16) >> 16), float(int(aV.x) >> 16), float(int(aV.y << 16) >> 16)) * uStep; }
int vBone(){ return int((aV.y >> 16) & 255u); }
float vSlot(){ return float(aV.y >> 24); }
vec3 vNor(){ return normalize(vec3(float(int(aV.z << 24) >> 24), float(int(aV.z << 16) >> 24), float(int(aV.z << 8) >> 24))); }
int vFlag(){ return int(aV.z >> 24); }
float vSway(){ return float(aV.w >> 24) / 255.; }
vec3 vTint(){ vec3 t = vec3(float(aV.w & 255u), float((aV.w >> 8) & 255u), float((aV.w >> 16) & 255u)) / 255.; return t; }
`
/** the wind on cloth and stalks, after the original's M_VoxSway: a gust that crosses the village and a faster flutter running
 *  through the cloth, down the wind (0.55, 0.83 on the map); `w` metres at most, `a` how free the corner is (it sags a little too) */
export const WIND = /* glsl */ `
vec3 waved(vec3 q, float w, float a){
  float gust = sin(uTime * 1.1 + q.x * .31 - q.z * .43) * .6 + sin(uTime * .47 - q.z * .19) * .4, flutter = sin(uTime * 3.4 + q.y * 4.5 + q.x * 3. - q.z * 2.1);
  float push = (.35 + .65 * (gust * .5 + .5)) * (.55 + .45 * flutter) + .25 * gust;
  return q + vec3(.55 * push * w, -abs(push) * w * a * .18, -.83 * push * w);
}
`
/** picks the block texture's place by which way a face looks: 4 m a layer */
export const BLOCKS = /* glsl */ `
uniform sampler2DArray uBlocks;
vec2 faceUv(vec3 p, vec3 n){ vec3 a = abs(n); return a.y > .6 ? p.xz * .25 : a.x > a.z ? vec2(p.z, -p.y) * .25 : vec2(p.x, -p.y) * .25; }
`
const VS = UNPACK + WIND + /* glsl */ `
attribute vec4 iA; attribute vec4 iB;
varying vec3 wP, wN, oP, oN; varying vec4 vT; varying vec4 vI; varying float vF;
void main(){
  vec3 p = vPos(), n = vNor(); int f = vFlag();
  oP = p; oN = n; vF = float(f);
  vec3 t = vTint(); vT = vec4(f >= 2 ? t : t * t, vSlot());
  vI = iB;
  float c = cos(iA.w), s = sin(iA.w), k = iB.x;
  #ifdef ARROW
    float cp = cos(iB.w), sp = sin(iB.w);
    mat2 tilt = mat2(cp, -sp, sp, cp);
    p.yz = tilt * p.yz; n.yz = tilt * n.yz;
    vI.w = 0.;
  #endif
  p *= k;
  #ifdef FALL
    // (iB.z under 1: wheat that withers, brown first, then flat)
    float dry = 1. - iB.z; vT.rgb *= mix(vec3(1.), vec3(.4, .27, .13), smoothstep(0., .45, dry)); p.y *= mix(1., .05, smoothstep(.3, 1., dry)); vI.z = 1.;
    // (a tree on its way down: about its foot, toward iB.y)
    vec3 e = vec3(p.x * c + p.z * s, p.y, -p.x * s + p.z * c), dr = vec3(cos(iB.y), 0., -sin(iB.y)); float al = dot(e, dr), cf = cos(iB.w), sf = sin(iB.w);
    e += dr * (al * cf + e.y * sf - al) + vec3(0., e.y * cf - al * sf - e.y, 0.);
    p = vec3(e.x * c - e.z * s, e.y, e.x * s + e.z * c); vI.y = 2.; vI.w = 0.; f = 0;
  #endif
  vec3 q = vec3(p.x * c + p.z * s, p.y, -p.x * s + p.z * c) + iA.xyz;
  if (f > 0 && f < 3) {
    float w = f == 2 ? p.y * .22 : (vF > 0. ? smoothstep(1., 9., p.y) * .11 + (p.y < 2. ? p.y * .06 : 0.) : 0.);
    q.xz += w * vec2(sin(uTime * 1.5 + q.x * .23 + q.z * .11), cos(uTime * 1.2 + q.z * .27)) * (.7 + .3 * sin(uTime * .37 + q.x * .02));
  }
  #ifdef S_WHEAT
  // wheat leans in the gusts by its height; flags, banners and sails wave from the pole or yard they hang on: the share of
  // each corner goes by its place, so the cubes hold together (the original's M_VoxSway: a gust that crosses the village and a
  // faster flutter through the cloth, down the wind; amplitude 9 cm for cloth, 17 for wheat)
  float sl = vSlot();
  if (f == 0 && (sl == S_WHEAT || sl == S_WHEATTOP)) { float h = clamp(p.y / .95, 0., 1.), w = h * h * .17 * (1. - smoothstep(34., 45., distance(q, cameraPosition))); if (w > 0.) q = waved(q, w, h * h); }
  else if (f == 0 && sl == S_CLOTH) { float a = vSway(), w = a * .09 * (1. - smoothstep(45., 60., distance(q, cameraPosition))); if (w > 0.) q = waved(q, w, a); }
  #endif
  wP = q; wN = vec3(n.x * c + n.z * s, n.y, -n.x * s + n.z * c);
  gl_Position = projectionMatrix * viewMatrix * vec4(q, 1.);
}`
// iB: scale, team (0 own, 1 enemy, 2 none), how much of it is built (1 = whole), flash of a blow
export const MODEL_FS = BLOCKS + /* glsl */ `
uniform vec4 uScorch[12]; uniform int uScorchN;
varying vec3 wP, wN, oP, oN; varying vec4 vT; varying vec4 vI; varying float vF;
#ifdef CARD
uniform sampler2D uPlants;
#endif
void main(){
  #ifdef CARD
  vec4 a = texture2D(uPlants, vec2(vT.x, vT.y));
  if (a.a < .42) discard;
  #ifndef DEPTH
  vec3 c = a.rgb; c = mix(vec3(dot(c, vec3(.3, .6, .1))), c, .92) * vec3(.42, .46, .4);
  float g = texture2D(uNoise, wP.xz * .012).r;
  c *= mix(vec3(1.12, 1.06, .72), vec3(.8, 1.02, .85), g);
  // (blades over charred ground are burnt with it)
  for (int i = 0; i < uScorchN; i++) { vec4 s = uScorch[i]; c *= .16 + .84 * smoothstep(.3, 1., distance(wP, s.xyz) / max(s.w, .01)); }
  gl_FragColor = finish(c * lightOn(vec3(0., 1., 0.), wP, .72 + .28 * clamp(oP.y * 1.6, 0., 1.)), wP);
  #endif
  #else
  if (vI.z < 1. && oP.y > vI.w) discard;
  #ifndef DEPTH
  // (a tree or a bush in the way of the view, iB.w = 1, thins out to a sixth)
  if (uCut.w > 0. && vI.z >= 1. && vI.w > .5) {
    vec3 way = uCut.xyz - cameraPosition, to = wP - cameraPosition; float t = dot(to, way) / dot(way, way);
    if (t > 0. && t < .95) { float keep = mix(.15, 1., smoothstep(.7, 1., distance(to, way * t) / (uCut.w * t))); if (fract(52.9829189 * fract(dot(floor(gl_FragCoord.xy), vec2(.06711056, .00583715)))) > keep) discard; }
  }
  #endif
  #ifndef DEPTH
  vec3 n = normalize(wN);
  if (!gl_FrontFacing) n = -n;
  float slot = floor(vT.w + .5);
  vec3 tex = texture(uBlocks, vec3(faceUv(oP, oN), slot)).rgb, tint = vT.rgb;
  float glow = 0.;
  #ifdef TEAM
  // the realm's green cloth is red on the foe's side; the roofs' shingle stays as it is
  bool cloth = slot == S_CLOTH || slot == S_RCLOTH || slot == S_SWAY || slot == S_PAINT;
  if (vI.y > .5 && vI.y < 1.5 && cloth && tint.g > tint.r * 1.35 && tint.g > tint.b * 1.2) tint = vec3(tint.g * 1.75, tint.r * .55, tint.b * .6);
  #endif
  if (slot == S_GLOW || slot == S_RGLOW || slot == S_WINDOW || slot == S_EMBER) glow = slot == S_WINDOW ? mix(.85, 2.1, uDark) : mix(1.9, 2.6, uDark);
  vec3 c = tex * tint;
  if (vF < .5) { float lu = dot(c, vec3(.3, .59, .11)); c = mix(vec3(lu), c, .84) * mix(.94, .8, smoothstep(.5, 1., lu)); }
  float ao = .74 + .26 * smoothstep(0., 2.2, oP.y * vI.x);
  if (vF > .5) { c = mix(vec3(dot(c, vec3(.3, .6, .1))), c, .86) * vec3(.92, .9, .98); ao = .62 + .38 * smoothstep(1., 8., oP.y); }
  if (n.y < -.3) ao *= .7;
  #ifdef INDOOR
  // (under the Temple's roof the sky does not light it: nave, then the side rooms)
  float ax = abs(oP.x), inn = max(step(ax, 5.15) * step(oP.y, 11.5), step(ax, 8.7) * step(oP.y, 5.9)) * step(1.35, oP.y) * step(-12.7, oP.z) * smoothstep(5.9, 3.2, oP.z);
  ao *= mix(1., .4, inn);
  #endif
  vec3 L = lightOn(n, wP, ao);
  if (vF > .5) L += uSunCol * .1 * max(0., dot(-n, uSun));      // (leaves let some light through)
  c = c * L + c * glow * vec3(1.25, 1., .72);
  // where fire has been at it: black, with embers that come and go
  for (int i = 0; i < uScorchN; i++) { vec4 s = uScorch[i]; float k = 1. - smoothstep(.3, 1., distance(wP, s.xyz) / max(s.w, .01)); if (k > 0.) { c *= 1. - .84 * k; c += vec3(1.5, .36, .05) * k * k * (.5 + .5 * sin(uTime * 2.7 + s.x * 7. + wP.y * 3.)) * step(.8, texture2D(uNoise, wP.xz * .83 + wP.y * .61).b); } }
  if (vI.z < 1.) { float e = smoothstep(.35, 0., vI.w - oP.y); c += vec3(.9, .62, .22) * e * .5; }
  gl_FragColor = finish(c, wP);
  #ifdef GHOST
  gl_FragColor = vec4(mix(gl_FragColor.rgb, uGhost.rgb, .62), uGhost.a);
  #endif
  #endif
  #endif
}`

const EMPTY_U32 = new Uint32Array(0), EMPTY_U16 = new Uint16Array(0)
function freeOnUpload(a: THREE.BufferAttribute, empty: THREE.TypedArray) {
  a.onUploadCallback = function (this: THREE.BufferAttribute) { this.array = empty }
}

function unpackLod(raw: Uint8Array, o: number, vCount: number, iCount: number, wide: boolean) {
  const vb = new Uint8Array(vCount * 16)
  for (let b = 0; b < 16; b++) {
    const base = o + b * vCount
    for (let i = 0; i < vCount; i++) vb[i * 16 + b] = raw[base + i]
  }
  const io = o + vCount * 16
  let prev = 0
  if (wide) {
    const ib = new Uint32Array(iCount)
    const o1 = io + iCount, o2 = io + iCount * 2, o3 = io + iCount * 3
    for (let i = 0; i < iCount; i++) {
      const zz = (raw[io + i] | (raw[o1 + i] << 8) | (raw[o2 + i] << 16) | (raw[o3 + i] << 24)) >>> 0
      prev = (prev + ((zz >>> 1) ^ -(zz & 1))) >>> 0
      ib[i] = prev
    }
    return { v: new Uint32Array(vb.buffer), idx: ib }
  }
  const ib = new Uint16Array(iCount)
  const o1 = io + iCount
  for (let i = 0; i < iCount; i++) {
    const zz = raw[io + i] | (raw[o1 + i] << 8)
    prev = (prev + ((zz >>> 1) ^ -(zz & 1))) & 0xffff
    ib[i] = prev
  }
  return { v: new Uint32Array(vb.buffer), idx: ib }
}

export class Models {
  readonly index: Record<string, Model>
  readonly slots: string[]
  private packed: boolean
  private buf: ArrayBuffer
  private rawBytes: Uint8Array
  private geos = new Map<string, THREE.BufferGeometry>()
  private fine = new Map<string, Uint8Array>()
  private loadedFine = new Set<string>()
  private wanted = new Map<string, number>()     // name -> nearest distance requested
  private inflight = new Set<string>()
  private ready: { name: string; bytes: Uint8Array }[] = []
  private fetcher: ((url: string) => Promise<Uint8Array>) | null = null
  private active = 0
  /** how free each piece of cloth is to wave (render/cloth.ts) */
  readonly cloth = new Cloth()
  allowFine = true
  /** models that get their fine level whatever the setting */
  readonly always = new Set<string>()
  /** called when a model's fine levels have come */
  onFine: (name: string) => void = () => {}
  private mats = new Map<string, { main: THREE.ShaderMaterial; depth: THREE.ShaderMaterial }>()
  constructor(json: { slots: string[]; packed?: number; models: Record<string, Model> }, bin: ArrayBuffer) {
    this.index = json.models; this.slots = json.slots; this.packed = !!json.packed
    this.buf = bin; this.rawBytes = new Uint8Array(bin)
  }

  /** models of a file of their own, come later */
  more(ix: Record<string, Model>, bin: Uint8Array) { for (const k in ix) { ix[k].own = bin; this.index[k] = ix[k] } }
  defines() {
    const f = (n: string) => `${this.slots.indexOf(n)}.`
    return { S_CLOTH: f('V_cloth'), S_RCLOTH: f('R_cloth'), S_SWAY: f('V_sway'), S_PAINT: f('V_paint'), S_GLOW: f('V_glow'), S_RGLOW: f('R_glow'), S_WINDOW: f('V_window'), S_EMBER: f('R_ember'), S_WHEAT: f('V_wheat'), S_WHEATTOP: f('V_wheat_top') }
  }
  /** request a model's fine level by nearness; favours closest visible objects */
  need(name: string, d: number) {
    if (!this.allowFine && !this.always.has(name)) return
    const m = this.index[name]
    if (!m?.hd || this.loadedFine.has(name) || this.fine.has(name) || this.inflight.has(name)) return
    const prev = this.wanted.get(name)
    if (prev === undefined || d < prev) this.wanted.set(name, d)
    this.pump()
  }
  /** the level that serves at this distance, as far as it is here yet */
  level(name: string, d: number) {
    const m = this.index[name], n = m.lods.length, far = m.far
    let l = 0
    while (l < n - 1 && d > (far?.[l] ?? 1e9)) l++
    if (m.hd && (this.allowFine || this.always.has(name)) && !this.loadedFine.has(name)) {
      const prefetch = (far?.[m.hd - 1] ?? 1e9) * 1.45
      if (d < prefetch) this.need(name, d)
    }
    while (m.lods[l].hd && !this.loadedFine.has(name)) l++
    return l
  }
  /** number of currently requested/in-flight/queued fine models not yet active */
  get fineLeft() { return this.wanted.size + this.inflight.size + this.ready.length }
  /** register fine-level fetcher and start pumping any requested models */
  stream(get: (url: string) => Promise<Uint8Array>) {
    this.fetcher = get
    this.pump()
  }
  private pump() {
    const get = this.fetcher
    if (!get || (!this.allowFine && !this.always.size)) return
    while (this.active < 3 && this.wanted.size > 0) {
      let best = '', bd = Infinity
      for (const [k, d] of this.wanted) if (d < bd) { bd = d; best = k }
      if (!best) break
      this.wanted.delete(best)
      if (this.loadedFine.has(best) || this.fine.has(best) || this.inflight.has(best)) continue
      this.inflight.add(best)
      this.active++
      void get(`models/hd/${best}.bin`).then(
        (bytes) => { this.inflight.delete(best); this.active--; this.ready.push({ name: best, bytes }); this.pump() },
        (e) => { this.inflight.delete(best); this.active--; console.warn('fine level', best, e); this.pump() },
      )
    }
  }
  /** activate at most one downloaded fine model per frame to avoid upload hitches */
  tick() {
    const item = this.ready.shift()
    if (!item) return
    this.fine.set(item.name, item.bytes)
    this.loadedFine.add(item.name)
    // Pre-build its HD BufferGeometries now (1 model/frame slice) and drop the raw ArrayBuffer immediately.
    const m = this.index[item.name]
    for (let l = 0; l < (m.hd ?? 0); l++) this.geometry(item.name, l)
    this.fine.delete(item.name)
    this.onFine(item.name)
  }
  /** the shared vertex and index buffers of one model's level (instances add their own attributes to a copy) */
  geometry(name: string, lod: number) {
    const m = this.index[name]; lod = Math.min(lod, m.lods.length - 1)
    const key = name + lod
    let g = this.geos.get(key)
    if (!g) {
      const l = m.lods[lod]
      let v: Uint32Array, idx: Uint16Array | Uint32Array
      if (this.packed) {
        const src = l.hd ? this.fine.get(name)! : m.own ?? this.rawBytes
        const u = unpackLod(src, l.o, l.v, l.i, l.wide)
        v = u.v; idx = u.idx
      } else {
        const buf = l.hd ? this.fine.get(name)!.buffer : this.buf, io = l.o + l.v * 16
        v = new Uint32Array(buf, l.o, l.v * 4)
        idx = l.wide ? new Uint32Array(buf, io, l.i) : new Uint16Array(buf, io, l.i)
      }
      // (cloth near enough to be seen waving: its shares, its sheets in pieces)
      if (this.cloth.has(name) && (lod < 2 || (m.far?.[lod - 1] ?? 1e9) < 60)) { const u = this.cloth.weigh(name, m.step, this.slots.indexOf('V_cloth'), v, idx); v = u.v; idx = u.idx }
      g = new THREE.BufferGeometry()
      const va = new THREE.BufferAttribute(v, 4), ia = new THREE.BufferAttribute(idx, 1)
      g.userData.gpuBytes = v.byteLength + idx.byteLength
      // Keep CPU arrays ONLY for coarsest building/prop LODs read by Scenery.shell(); free all other static LODs on GPU upload.
      const keepCpu = lod === m.lods.length - 1 && !name.startsWith('U_')
      if (!keepCpu) { freeOnUpload(va, EMPTY_U32); freeOnUpload(ia, l.wide ? EMPTY_U32 : EMPTY_U16) }
      g.setAttribute('aV', va)
      g.setIndex(ia)
      this.geos.set(key, g)
    }
    return g
  }
  material(name: string, kind: Kind) {
    const m = this.index[name], indoor = kind === 'plain' && (name === 'SM_Castle' || name === 'SM_TempleHall'), key = kind + m.step + (name === 'P_Arrow' ? 'arrow' : indoor ? 'in' : '')
    let q = this.mats.get(key)
    if (!q) {
      const glass = kind === 'ghost' || kind === 'plan'
      q = material(VS, glass ? MODEL_FS.replace('uniform sampler2DArray', 'uniform vec4 uGhost;\nuniform sampler2DArray') : MODEL_FS, {
        uniforms: { uStep: { value: m.step }, uGhost: { value: kind === 'plan' ? PLAN : GHOST } }, defines: { ...this.defines(), TEAM: 1, ...(indoor ? { INDOOR: 1 } : {}), ...(name === 'P_Arrow' ? { ARROW: 1 } : {}), ...(kind === 'card' ? { CARD: 1 } : {}), ...(glass ? { GHOST: 1 } : {}), ...(kind === 'fall' ? { FALL: 1 } : {}) },
        side: THREE.DoubleSide, cut: true, transparent: glass,
      })
      this.mats.set(key, q)
    }
    return q
  }
}
export const GHOST = new THREE.Vector4(0.3, 0.95, 0.5, 0.62)
/** free plans on the land */
export const PLAN = new THREE.Vector4(0.08, 0.65, 1, 0.38)
export type Kind = 'plain' | 'card' | 'ghost' | 'plan' | 'fall'

/** one model at one level, many times: iA = place and yaw, iB = four numbers of the material's */
export class Batch {
  readonly mesh: THREE.Mesh
  readonly geo: THREE.InstancedBufferGeometry
  n = 0
  private cap = 0
  a!: Float32Array; b!: Float32Array; c: Float32Array | null = null; d: Float32Array | null = null
  private third: boolean; private fourth: boolean
  constructor(src: THREE.BufferGeometry, mat: THREE.Material, third = false, fourth = false) {
    this.geo = new THREE.InstancedBufferGeometry(); this.third = third; this.fourth = fourth
    for (const [k, v] of Object.entries(src.attributes)) this.geo.setAttribute(k, v)
    this.geo.setIndex(src.index)
    if (src.userData.gpuBytes) this.geo.userData.srcGeo = src
    this.grow(16)
    this.mesh = new THREE.Mesh(this.geo, mat); this.mesh.frustumCulled = false; this.mesh.matrixAutoUpdate = false; this.mesh.visible = false
  }
  private grow(n: number) {
    const mk = (old: Float32Array | null, name: string) => { const x = new Float32Array(n * 4); if (old) x.set(old); const at = new THREE.InstancedBufferAttribute(x, 4); at.setUsage(THREE.DynamicDrawUsage); this.geo.setAttribute(name, at); return x }
    (this.geo as { _maxInstanceCount?: number })._maxInstanceCount = undefined          // (three keeps the first count it saw)
    this.a = mk(this.a ?? null, 'iA'); this.b = mk(this.b ?? null, 'iB'); if (this.third) this.c = mk(this.c, 'iC'); if (this.fourth) this.d = mk(this.d, 'iD')
    this.cap = n
  }
  clear() { this.n = 0 }
  add(x: number, y: number, z: number, w: number, p: number, q: number, r: number, s: number) {
    if (this.n >= this.cap) this.grow(this.cap * 2)
    const o = this.n++ * 4, a = this.a, b = this.b
    a[o] = x; a[o + 1] = y; a[o + 2] = z; a[o + 3] = w; b[o] = p; b[o + 1] = q; b[o + 2] = r; b[o + 3] = s
    return o
  }
  done() {
    this.geo.instanceCount = this.n; this.mesh.visible = this.n > 0
    if (!this.n) return
    for (const k of this.fourth ? ['iA', 'iB', 'iC', 'iD'] : this.third ? ['iA', 'iB', 'iC'] : ['iA', 'iB']) { const at = this.geo.getAttribute(k) as THREE.InstancedBufferAttribute; at.clearUpdateRanges(); at.addUpdateRange(0, this.n * 4); at.needsUpdate = true }
  }
}

/** batches made as they are asked for, all in one scene */
export class Batches {
  readonly scene: THREE.Object3D
  private all = new Map<string, Batch>()
  private models: Models
  private depth: boolean
  constructor(models: Models, scene: THREE.Object3D, depth = false) { this.models = models; this.scene = scene; this.depth = depth }
  get(name: string, lod: number, kind: Kind = 'plain') {
    const key = `${name}|${lod}|${kind}`
    let b = this.all.get(key)
    if (!b) {
      const m = this.models.material(name, kind)
      b = new Batch(this.models.geometry(name, lod), this.depth ? m.depth : m.main)
      if (kind === 'ghost' || kind === 'plan') b.mesh.renderOrder = 20
      this.all.set(key, b); this.scene.add(b.mesh)
    }
    return b
  }
  clear() { for (const b of this.all.values()) b.clear() }
  done() { for (const b of this.all.values()) b.done() }
  get drawn() { let t = 0; for (const b of this.all.values()) t += b.n * (b.geo.index!.count / 3); return t }
}
