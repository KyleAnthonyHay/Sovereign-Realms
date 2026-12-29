// The land: chunks of a height field whose cliffs stand upright and whose hills run smooth, painted by the map's own masks.
import * as THREE from 'three'
import type { GameMap } from '../core/map.ts'
import { BLOCKS } from './models.ts'
import { G, material } from './shade.ts'
import { SHORE } from './shore.ts'

interface Chunk { x: number; z: number; cx: number; cy: number; lo: number; hi: number; box: THREE.Box3; lod: (THREE.BufferGeometry | null)[]; mesh: THREE.Mesh; dep: THREE.Mesh; now: number; sea: boolean }
const CHUNK = 40, BRINK = 0.95
// Reusable corner dedup tables for Terrain.build (generation-stamped, O(1) clear, zero Map garbage).
const _stamp = new Int32Array(84 * 84 * 16)
const _val = new Int32Array(84 * 84 * 16)
let _gen = 1
// Reusable scratch arrays for Terrain.build (max 80x80 cells = ~40k verts, ~100k indices).
let _pos = new Float32Array(180_000), _nor = new Int8Array(240_000), _top = new Float32Array(60_000), _idx = new Uint32Array(180_000)
const _growF = (a: Float32Array) => { const b = new Float32Array(a.length * 2); b.set(a); return b }
const _growI8 = (a: Int8Array) => { const b = new Int8Array(a.length * 2); b.set(a); return b }
const _growU32 = (a: Uint32Array) => { const b = new Uint32Array(a.length * 2); b.set(a); return b }
const VS = /* glsl */ `
attribute vec4 aN; attribute float aT;
varying vec3 wP, wN; varying float vA; varying vec2 vS;
void main(){ wP = position; wN = aN.xyz; vA = aN.w; vS = vec2(aT < 0. ? 0. : aT, aT < 0. ? 0. : 1.); gl_Position = projectionMatrix * viewMatrix * vec4(position, 1.); }`
// The ground of the original (Tools/redesign/build_look.py): each texel of 3 cm takes the last layer whose weight beats
// that texel's own chance, so a border is a broken edge of whole texels; a bank shows its turf lip and the soil below it.
const FS = BLOCKS + /* glsl */ `uniform sampler2D uShore;` + SHORE + /* glsl */ `
varying vec3 wP, wN; varying float vA; varying vec2 vS;
uniform sampler2D uPaint1, uPaint2, uGrain;
// the beach a wave runs up and leaves wet, and the light that plays on the sea's floor
vec3 strand(vec3 c, vec3 p){
  vec2 sh = shore(p.xz); float up = -sh.x;
  if (p.y < -.04 && p.y > -4.4) {
    float a = texture2D(uNoise, p.xz * .15 + uTime * vec2(.013, .009)).g, b = texture2D(uNoise, p.xz * .13 - uTime * vec2(.011, -.012) + .4).g;
    c *= 1. + 1.5 * pow(max(0., 1. - abs(a - b) * 7.), 3.) * smoothstep(-4.4, -1., p.y) * smoothstep(-.04, -.3, p.y) * (1. - uDark);
  }
  if (up < -1.2 || up > 3.6 || p.y > .75 || sh.y < .02) return c;
  float l = lace(p.xz, uTime), ph = washAt(p.xz, 0.), ragged = up + (l - .5) * .9;
  c *= mix(1., .6, smoothstep(2.6, 1.9, ragged) * sh.y);
  float run = 2. * smoothstep(0., .26, ph) * (1. - smoothstep(.34, .92, ph));
  float film = smoothstep(run, run - .12, ragged) * step(.01, run) * sh.y, tip = smoothstep(run - .5, run - .06, ragged) * film * (1. - smoothstep(.45, .85, ph));
  c = mix(c, vec3(.16, .30, .28), film * .38);
  return mix(c, vec3(.86, .92, .94), max(tip * smoothstep(.34, .56, l), film * .5 * smoothstep(.6, .72, l)));
}
uniform vec4 uScorch[12]; uniform int uScorchN;
float gW;
vec3 tx(vec2 uv, float s){ return texture(uBlocks, vec3(uv, s)).rgb; }
float over(float th, float w){ return smoothstep(th - gW, th + gW, w); }
void main(){
  vec3 n = normalize(wN); float side = step(.5, vS.y);
  vec2 g = wP.xz - n.xz * .125 * side, uv = side > .5 ? faceUv(wP, n) : g * .25;
  float px = max(length(dFdx(wP)), length(dFdy(wP))) * 32.;
  gW = mix(.015, .42, smoothstep(1., 7., px));
  vec2 m = (floor(g * 32.) + .5) / 32., pu = vec2(m.x + uHalf, uHalf - m.y) / (2. * uHalf);
  vec4 A = texture2D(uPaint1, pu), B = texture2D(uPaint2, pu);      // A: dirt path gravel moss | B: cobble lush shade cover
  // Offset the repeating four-metre grain and turf together, keeping their texels square up close.
  vec2 meadow = texture2D(uNoise, g * .012).rg;
  vec2 turfUv = uv + meadow * .34;
  vec4 r = texture2D(uGrain, turfUv);
  float th = (r.r * .6 + r.a * .4) * .92 + .04;
  vec3 tint = mix(GRASS_WARM, GRASS_COOL, B.g);
  tint = mix(tint, vec3(1.5, .6, 1.2), over(r.b, .14 * clamp(.55 - B.g, 0., 1.)) * step(r.b, .2));
  vec3 turf = tx(turfUv, S_GRASS) * (.89 + .22 * meadow.g) * tint * vec3(.84, 1., .95), moss = tx(uv, S_MOSS) * vec3(.42, .56, .42), path = tx(uv, S_PATH), dirt = tx(uv, S_DIRT), gravel = tx(uv, S_GRAVEL), cobble = tx(uv, S_COBBLE);
  vec3 c = mix(turf, moss, over(th, A.a));
  c = mix(c, dirt, over(th, A.r)); c = mix(c, path, over(th, A.g)); c = mix(c, gravel, over(th, A.b)); c = mix(c, cobble, over(th, B.r));
  c = mix(c, vec3(.045, .13, .02), over(th, B.a * .6) * (1. - max(max(A.r, A.g), max(A.b, B.r))));
  // the sea's floor
  if (wP.y < .1) c = mix(c, path * vec3(1., 1.05, 1.1), smoothstep(.1, -.6, wP.y));
  vec3 rock = tx(faceUv(wP, n), S_STONE) * vec3(.6, .46, .3);
  if (side > .5) {
    // a bank: ragged turf over earth, or a path's packed edge
    float along = abs(n.x) > abs(n.z) ? wP.z : wP.x, col = floor(along * 32.), dt = floor(vS.x * 32.), h1 = fract(sin(col * 12.9898) * 43758.5453), lip = 3. + floor(h1 * 5.);
    vec2 bv = vec2(along * .25, (min(dt, 126.) + .5) / 128.);
    vec3 bank = mix(tx(bv, S_BANK), rock * .8, smoothstep(1.6, 3.4, vS.x)), worn = dt < 1. ? path : tx(bv, S_PATHBANK);
    vec3 s = dt < lip ? turf * (dt < 1. ? 1. : .86) : bank * (dt < lip + 1. ? .8 : 1.);
    s = mix(s, dt < lip ? worn : bank, over(th, max(max(A.g, A.b), B.r)));
    c = mix(s, rock * .82, smoothstep(3., 9., px) * smoothstep(1., 2.5, vS.x));
  } else {
    // where the smooth land stands steeper than turf would hold
    float k = smoothstep(.36, .5, 1. - n.y + (r.g - .5) * .12);
    c = mix(c, mix(rock, moss * .9, over(r.r * .9 + .2, .35 * n.y)), k);
  }
  float j = fract(sin(dot(floor(g * 2.), vec2(12.9898, 78.233))) * 43758.5453);
  c *= (1. - .3 * B.b) * (1. + .07 * (j - .5));
  if (wP.y < .75) c = strand(c, wP);
  // the ground charred round a fire (render/life.ts), embers glowing in it
  for (int i = 0; i < uScorchN; i++) { vec4 s = uScorch[i]; float k = 1. - smoothstep(.3, 1., distance(wP, s.xyz) / max(s.w, .01)); if (k > 0.) { c *= 1. - .8 * k; c += vec3(1.5, .36, .05) * k * k * (.5 + .5 * sin(uTime * 2.7 + s.x * 7. + wP.z * 3.)) * step(.86, texture2D(uNoise, floor(wP.xz * 8.) / 8. * .83).b); } }
  gl_FragColor = finish(c * lightOn(n, wP, vA), wP);
}`

export class Terrain {
  readonly map: GameMap
  readonly group = new THREE.Group()
  readonly depth = new THREE.Group()
  readonly mat: { main: THREE.ShaderMaterial; depth: THREE.ShaderMaterial }
  private chunks: Chunk[] = []
  private soft: Float32Array        // the land smoothed over some metres: what stands round a place darkens it
  private per: number
  tris = 0

  constructor(map: GameMap, slots: string[], paint: THREE.Texture[], grain: THREE.Texture) {
    this.map = map
    const f = (n: string) => `${slots.indexOf(n)}.`
    this.mat = material(VS, FS, { uniforms: { uPaint1: { value: paint[0] }, uPaint2: { value: paint[1] }, uGrain: { value: grain } }, side: THREE.DoubleSide, defines: { GRASS_WARM: 'vec3(.6, .4, .33)', GRASS_COOL: 'vec3(.216, .225, .252)', S_BANK: f('R_bank'), S_PATHBANK: f('R_pathbank'), S_GRASS: f('R_grass'), S_DIRT: f('R_dirt'), S_PATH: f('R_path'), S_GRAVEL: f('R_gravel'), S_COBBLE: f('R_cobble'), S_MOSS: f('R_moss'), S_STONE: f('R_stone') } })
    // blurred heights at a metre
    const n = map.n >> 1, src = new Float32Array(n * n), tmp = new Float32Array(n * n)
    for (let j = 0; j < n; j++) for (let i = 0; i < n; i++) { const o = j * 2 * map.n + i * 2; src[j * n + i] = (map.h[o] + map.h[o + 1] + map.h[o + map.n] + map.h[o + map.n + 1]) / 4 }
    const blur = (a: Float32Array, b: Float32Array, step: number, R: number) => { for (let l = 0; l < n; l++) { const o = step === 1 ? l * n : l; let s = 0; for (let k = -R; k <= R; k++) s += a[o + Math.min(n - 1, Math.max(0, k)) * step]; for (let k = 0; k < n; k++) { b[o + k * step] = s / (2 * R + 1); s += a[o + Math.min(n - 1, k + R + 1) * step] - a[o + Math.max(0, k - R) * step] } } }
    blur(src, tmp, 1, 3); blur(tmp, src, n, 3); blur(src, tmp, 1, 3); blur(tmp, src, n, 3)
    this.soft = src
    this.per = (map.half * 2) / CHUNK
    const H = map.half
    for (let j = 0; j < this.per; j++) for (let i = 0; i < this.per; i++) {
      let lo = 1e9, hi = -1e9
      for (let b = 0; b < CHUNK * 2; b += 2) for (let a = 0; a < CHUNK * 2; a += 2) { const z = map.h[(j * CHUNK * 2 + b) * map.n + i * CHUNK * 2 + a]; lo = Math.min(lo, z); hi = Math.max(hi, z) }
      const g0 = new THREE.BufferGeometry(), mesh = new THREE.Mesh(g0, this.mat.main), dep = new THREE.Mesh(g0, this.mat.depth)
      mesh.frustumCulled = dep.frustumCulled = false; mesh.matrixAutoUpdate = dep.matrixAutoUpdate = false; mesh.visible = dep.visible = false
      this.group.add(mesh); this.depth.add(dep)
      const x0 = i * CHUNK - H, y0 = j * CHUNK - H
      const box = new THREE.Box3(new THREE.Vector3(x0, lo - 1, -y0 - CHUNK), new THREE.Vector3(x0 + CHUNK, hi + 1, -y0))
      this.chunks.push({ x: i, z: j, cx: x0 + CHUNK * 0.5, cy: y0 + CHUNK * 0.5, lo, hi, box, lod: [null, null, null], mesh, dep, now: -1, sea: hi < -4 })
    }
  }

  /** every chunk at its coarse levels, so that the whole land can be shown at once */
  *prepare(): Generator<number> {
    let k = 0
    for (const c of this.chunks) if (!c.sea) {
      c.lod[1] = this.build(c.x, c.z, 1); c.lod[2] = this.build(c.x, c.z, 2)
      if (++k % 12 === 0) yield k / this.chunks.length
    }
    // Pre-build fine chunks near both starting castles so first open has zero terrain-build hitches.
    const starts = this.map.meta.teams.map((t) => t.start)
    for (const c of this.chunks) if (!c.sea && !c.lod[0] && starts.some((s) => Math.hypot(c.cx - s[0], c.cy - s[1]) < 95)) {
      c.lod[0] = this.build(c.x, c.z, 0.5)
    }
  }

  private want: { c: Chunk; d: number }[] = []

  /** picks what is in view and how fine; builds a fine chunk a frame */
  update(cam: THREE.PerspectiveCamera, fr: THREE.Frustum, near: number, budget = 1, explored?: (x: number, y: number, r: number) => boolean) {
    const H = this.map.half, cp = cam.position
    let left = budget; this.tris = 0
    const want = this.want; want.length = 0
    let fineCount = 0
    for (const c of this.chunks) {
      if (c.sea) { c.mesh.visible = false; continue }
      if (c.lod[0]) fineCount++
      const vis = fr.intersectsBox(c.box)
      c.mesh.visible = vis
      let l: number
      if (explored && !explored(c.cx, c.cy, CHUNK * 0.72)) {
        l = 2
      } else {
        const d = c.box.distanceToPoint(cp)
        l = d < near ? 0 : d < near * 3.4 ? 1 : 2
        if (l === 0 && !c.lod[0]) { want.push({ c, d: d + (vis ? 0 : 500) }); l = 1 }
      }
      if (c.now !== l) { c.now = l; c.mesh.geometry = c.lod[l]! }
      if (vis) this.tris += c.mesh.geometry.index!.count / 3
    }
    if (want.length) {
      want.sort((a, b) => a.d - b.d)
      for (let i = 0; i < want.length && left > 0; i++, left--) {
        const c = want[i].c
        // (shown at once: else the letting go below takes this very one, and it is built anew every frame)
        c.lod[0] = this.build(c.x, c.z, 0.5); c.now = 0; c.mesh.geometry = c.lod[0]
        fineCount++
      }
    }
    // (far away fine ones are let go again)
    if (fineCount > 52) {
      let far: Chunk | null = null, fd = -1
      for (const c of this.chunks) if (c.lod[0] && c.now !== 0) { const d = dist(c, cam, H); if (d > fd) { fd = d; far = c } }
      if (far) { far.lod[0]!.dispose(); far.lod[0] = null }
    }
  }
  /** what throws a shadow within the shadow frustum */
  casters(_at: THREE.Vector3, r: number, fr: THREE.Frustum, coarse = false) {
    const lv = coarse || r > 140 ? 2 : 1
    for (const c of this.chunks) {
      const g = c.lod[lv]
      const on = !c.sea && !!g && fr.intersectsBox(c.box)
      c.dep.visible = on
      if (on) c.dep.geometry = g!
    }
  }

  private build(ci: number, cj: number, s: number): THREE.BufferGeometry {
    const map = this.map, H = map.half, M = map.n, cells = CHUNK / s, sub = s * 2, W = cells + 3, x0 = ci * CHUNK - H, y0 = cj * CHUNK - H, soft = this.soft, sn = M >> 1
    // cell heights with a border of one
    const h = new Float32Array(W * W)
    for (let j = 0; j < W; j++) for (let i = 0; i < W; i++) {
      const a = Math.min(M - sub, Math.max(0, (ci * CHUNK + (i - 1) * s) * 2)), b = Math.min(M - sub, Math.max(0, (cj * CHUNK + (j - 1) * s) * 2))
      const o = b * M + a
      if (s === 0.5) h[j * W + i] = map.h[o]
      else if (s === 1) { // (at a brink the lower one: the cliff's stones stand before the wall, never behind it)
        const p = map.h[o], q = map.h[o + 1], r = map.h[o + M], t = map.h[o + M + 1], hi = Math.max(p, q, r, t), lo = Math.min(p, q, r, t)
        h[j * W + i] = hi - lo > BRINK ? lo : (p + q + r + t) / 4
      } else { let t = 0, m = -1e9, l = 1e9, c = 0; for (let y = 0; y < sub; y += 2) for (let x = 0; x < sub; x += 2) { const z = map.h[o + y * M + x]; t += z; c++; m = Math.max(m, z); l = Math.min(l, z) } h[j * W + i] = m - l > BRINK * s ? l * 0.7 + (t / c) * 0.3 : t / c }
    }
    const lim = s === 2 ? 1.5 : BRINK
    const gen = ++_gen, stride = cells + 2
    let nv = 0, ni = 0
    const ensureV = (add: number) => {
      const need = nv + add
      if (need * 3 > _pos.length) _pos = _growF(_pos)
      if (need * 4 > _nor.length) _nor = _growI8(_nor)
      if (need > _top.length) _top = _growF(_top)
    }
    const ensureI = (add: number) => { if (ni + add > _idx.length) _idx = _growU32(_idx) }
    const corner = (i: number, j: number, k: number): number => {           // corner i,j (0..cells) as seen from cell index k
      const o = j * W + i, h0 = h[o], h1 = h[o + 1], h2 = h[o + W], h3 = h[o + W + 1], z = h[k]
      let sum = 0, n = 0, id = 0
      if (Math.abs(h0 - z) < lim) { sum += h0; n++; id |= 1 }
      if (Math.abs(h1 - z) < lim) { sum += h1; n++; id |= 2 }
      if (Math.abs(h2 - z) < lim) { sum += h2; n++; id |= 4 }
      if (Math.abs(h3 - z) < lim) { sum += h3; n++; id |= 8 }
      const key = (j * stride + i) * 16 + id
      if (_stamp[key] === gen) return _val[key]
      const y = sum / n, X = x0 + i * s, Y = y0 + j * s
      ensureV(1)
      const v = nv++; _stamp[key] = gen; _val[key] = v
      const p3 = v * 3, p4 = v * 4
      _pos[p3] = X; _pos[p3 + 1] = y; _pos[p3 + 2] = -Y; _top[v] = -1
      const g0 = id & 1 ? h0 : y, g1 = id & 2 ? h1 : y, g2 = id & 4 ? h2 : y, g3 = id & 8 ? h3 : y
      const dx = (g1 + g3 - g0 - g2) / (2 * s), dy = (g2 + g3 - g0 - g1) / (2 * s), L = Math.hypot(dx, dy, 1)
      const si = Math.min(sn - 1, Math.max(0, Math.round(X + H))), sj = Math.min(sn - 1, Math.max(0, Math.round(Y + H)))
      const ao = Math.min(1, Math.max(0.35, 1 - Math.max(0, soft[sj * sn + si] - y) * 0.13))
      _nor[p4] = (-dx / L) * 127; _nor[p4 + 1] = (1 / L) * 127; _nor[p4 + 2] = (dy / L) * 127; _nor[p4 + 3] = ao * 127
      return v
    }
    const wall = (px: number, pz: number, qx: number, qz: number, nx: number, nz: number, t0: number, t1: number, b0: number, b1: number) => {
      ensureV(4); ensureI(6)
      const v = nv; nv += 4
      const p3 = v * 3, p4 = v * 4, nx8 = nx * 127, nz8 = nz * 127, e8 = 0.5 * 127, f8 = 0.8 * 127
      _pos[p3] = px; _pos[p3 + 1] = b0 - 0.1; _pos[p3 + 2] = pz
      _pos[p3 + 3] = qx; _pos[p3 + 4] = b1 - 0.1; _pos[p3 + 5] = qz
      _pos[p3 + 6] = qx; _pos[p3 + 7] = t1; _pos[p3 + 8] = qz
      _pos[p3 + 9] = px; _pos[p3 + 10] = t0; _pos[p3 + 11] = pz
      _top[v] = t0 - b0 + 0.1; _top[v + 1] = t1 - b1 + 0.1; _top[v + 2] = 0; _top[v + 3] = 0
      _nor[p4] = nx8; _nor[p4 + 1] = 0; _nor[p4 + 2] = nz8; _nor[p4 + 3] = e8
      _nor[p4 + 4] = nx8; _nor[p4 + 5] = 0; _nor[p4 + 6] = nz8; _nor[p4 + 7] = e8
      _nor[p4 + 8] = nx8; _nor[p4 + 9] = 0; _nor[p4 + 10] = nz8; _nor[p4 + 11] = f8
      _nor[p4 + 12] = nx8; _nor[p4 + 13] = 0; _nor[p4 + 14] = nz8; _nor[p4 + 15] = f8
      _idx[ni++] = v; _idx[ni++] = v + 1; _idx[ni++] = v + 2; _idx[ni++] = v; _idx[ni++] = v + 2; _idx[ni++] = v + 3
    }
    const sew = (p: number, q: number, e: number, g: number) => {
      if (p === e && q === g) return
      ensureI(12)
      _idx[ni++] = p; _idx[ni++] = q; _idx[ni++] = g; _idx[ni++] = p; _idx[ni++] = g; _idx[ni++] = e
      _idx[ni++] = p; _idx[ni++] = g; _idx[ni++] = q; _idx[ni++] = p; _idx[ni++] = e; _idx[ni++] = g
    }
    const hem = (p: number, q: number) => {
      ensureV(2); ensureI(6)
      const v = nv; nv += 2
      const v3 = v * 3, v4 = v * 4, p3 = p * 3, q3 = q * 3, p4 = p * 4, q4 = q * 4, drop = 1.2 * s
      _pos[v3] = _pos[p3]; _pos[v3 + 1] = _pos[p3 + 1] - drop; _pos[v3 + 2] = _pos[p3 + 2]
      _pos[v3 + 3] = _pos[q3]; _pos[v3 + 4] = _pos[q3 + 1] - drop; _pos[v3 + 5] = _pos[q3 + 2]
      _top[v] = -1; _top[v + 1] = -1
      _nor[v4] = _nor[p4]; _nor[v4 + 1] = _nor[p4 + 1]; _nor[v4 + 2] = _nor[p4 + 2]; _nor[v4 + 3] = _nor[p4 + 3]
      _nor[v4 + 4] = _nor[q4]; _nor[v4 + 5] = _nor[q4 + 1]; _nor[v4 + 6] = _nor[q4 + 2]; _nor[v4 + 7] = _nor[q4 + 3]
      _idx[ni++] = p; _idx[ni++] = v; _idx[ni++] = v + 1; _idx[ni++] = p; _idx[ni++] = v + 1; _idx[ni++] = q
    }
    for (let j = 1; j <= cells; j++) for (let i = 1; i <= cells; i++) {
      const k = j * W + i, z = h[k]
      const a = corner(i - 1, j - 1, k), b = corner(i, j - 1, k), c = corner(i, j, k), d = corner(i - 1, j, k)
      ensureI(6)
      if (Math.abs(_pos[a * 3 + 1] - _pos[c * 3 + 1]) <= Math.abs(_pos[b * 3 + 1] - _pos[d * 3 + 1])) {
        _idx[ni++] = a; _idx[ni++] = b; _idx[ni++] = c; _idx[ni++] = a; _idx[ni++] = c; _idx[ni++] = d
      } else {
        _idx[ni++] = a; _idx[ni++] = b; _idx[ni++] = d; _idx[ni++] = b; _idx[ni++] = c; _idx[ni++] = d
      }
      const X0 = x0 + (i - 1) * s, X1 = X0 + s, Z0 = -(y0 + (j - 1) * s), Z1 = Z0 - s
      if (Math.abs(z - h[k + 1]) < lim) sew(b, c, corner(i, j - 1, k + 1), corner(i, j, k + 1))
      if (Math.abs(z - h[k + W]) < lim) sew(c, d, corner(i, j, k + W), corner(i - 1, j, k + W))
      if (z - h[k + 1] >= lim) { const e = corner(i, j - 1, k + 1), f = corner(i, j, k + 1); wall(X1, Z0, X1, Z1, 1, 0, _pos[b * 3 + 1], _pos[c * 3 + 1], _pos[e * 3 + 1], _pos[f * 3 + 1]) }
      if (z - h[k - 1] >= lim) { const e = corner(i - 1, j, k - 1), f = corner(i - 1, j - 1, k - 1); wall(X0, Z1, X0, Z0, -1, 0, _pos[d * 3 + 1], _pos[a * 3 + 1], _pos[e * 3 + 1], _pos[f * 3 + 1]) }
      if (z - h[k + W] >= lim) { const e = corner(i, j, k + W), f = corner(i - 1, j, k + W); wall(X1, Z1, X0, Z1, 0, -1, _pos[c * 3 + 1], _pos[d * 3 + 1], _pos[e * 3 + 1], _pos[f * 3 + 1]) }
      if (z - h[k - W] >= lim) { const e = corner(i - 1, j - 1, k - W), f = corner(i, j - 1, k - W); wall(X0, Z0, X1, Z0, 0, 1, _pos[a * 3 + 1], _pos[b * 3 + 1], _pos[e * 3 + 1], _pos[f * 3 + 1]) }
      if (i === 1) hem(d, a); if (i === cells) hem(b, c); if (j === 1) hem(a, b); if (j === cells) hem(c, d)
    }
    const g = new THREE.BufferGeometry()
    const pa = new THREE.BufferAttribute(_pos.slice(0, nv * 3), 3)
    const na = new THREE.BufferAttribute(_nor.slice(0, nv * 4), 4, true)
    const ta = new THREE.BufferAttribute(_top.slice(0, nv), 1)
    const idxArr = nv > 65535 ? _idx.slice(0, ni) : new Uint16Array(_idx.subarray(0, ni))
    const ia = new THREE.BufferAttribute(idxArr, 1)
    g.userData.gpuBytes = pa.array.byteLength + na.array.byteLength + ta.array.byteLength + ia.array.byteLength
    g.setAttribute('position', pa)
    g.setAttribute('aN', na)
    g.setAttribute('aT', ta)
    g.setIndex(ia)
    // Populate bounds before freeing CPU arrays on GPU upload so Three.js never reads empty position buffers.
    g.computeBoundingBox(); g.computeBoundingSphere()
    const ef = new Float32Array(0), ei8 = new Int8Array(0), ei = nv > 65535 ? new Uint32Array(0) : new Uint16Array(0)
    pa.onUploadCallback = function (this: THREE.BufferAttribute) { this.array = ef }
    na.onUploadCallback = function (this: THREE.BufferAttribute) { this.array = ei8 }
    ta.onUploadCallback = function (this: THREE.BufferAttribute) { this.array = ef }
    ia.onUploadCallback = function (this: THREE.BufferAttribute) { this.array = ei }
    return g
  }
}
const dist = (c: { x: number; z: number }, cam: THREE.Camera, H: number) => Math.hypot(c.x * CHUNK - H - cam.position.x, -(c.z * CHUNK - H) - cam.position.z)
void G
