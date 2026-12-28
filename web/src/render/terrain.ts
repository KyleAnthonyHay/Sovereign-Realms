// The land: chunks of a height field whose cliffs stand upright and whose hills run smooth, painted by the map's own masks.
import * as THREE from 'three'
import type { GameMap } from '../core/map.ts'
import { BLOCKS } from './models.ts'
import { G, material } from './shade.ts'

interface Chunk { x: number; z: number; lo: number; hi: number; lod: (THREE.BufferGeometry | null)[]; mesh: THREE.Mesh; dep: THREE.Mesh; now: number; sea: boolean }
const CHUNK = 40, BRINK = 0.95
const VS = /* glsl */ `
attribute vec4 aN; attribute float aT;
varying vec3 wP, wN; varying float vA; varying vec2 vS;
void main(){ wP = position; wN = aN.xyz; vA = aN.w; vS = vec2(aT < 0. ? 0. : aT, aT < 0. ? 0. : 1.); gl_Position = projectionMatrix * viewMatrix * vec4(position, 1.); }`
// The ground of the original (Tools/redesign/build_look.py): each texel of 3 cm takes the last layer whose weight beats
// that texel's own chance, so a border is a broken edge of whole texels; a bank shows its turf lip and the soil below it.
const FS = BLOCKS + /* glsl */ `
varying vec3 wP, wN; varying float vA; varying vec2 vS;
uniform sampler2D uPaint1, uPaint2, uPaint3, uGrain;
float gW;
vec3 tx(vec2 uv, float s){ return texture(uBlocks, vec3(uv, s)).rgb; }
float over(float th, float w){ return smoothstep(th - gW, th + gW, w); }
void main(){
  vec3 n = normalize(wN); float side = step(.5, vS.y);
  vec2 g = wP.xz - n.xz * .125 * side, uv = side > .5 ? faceUv(wP, n) : g * .25;
  float px = max(length(dFdx(wP)), length(dFdy(wP))) * 32.;
  gW = mix(.015, .42, smoothstep(1., 7., px));
  vec2 m = (floor(g * 32.) + .5) / 32., pu = vec2(m.x + uHalf, uHalf - m.y) / (2. * uHalf);
  vec3 A = texture2D(uPaint1, pu).rgb, B = texture2D(uPaint2, pu).rgb, C = texture2D(uPaint3, pu).rgb;      // dirt path gravel | cobble lush shade | moss cover
  // Offset the repeating four-metre grain and turf together, keeping their texels square up close.
  vec2 meadow = texture2D(uNoise, g * .012).rg;
  vec2 turfUv = uv + meadow * .34;
  vec4 r = texture2D(uGrain, turfUv);
  float th = (r.r * .6 + r.a * .4) * .92 + .04;
  vec3 tint = mix(GRASS_WARM, GRASS_COOL, B.g);
  tint = mix(tint, vec3(1.5, .6, 1.2), over(r.b, .14 * clamp(.55 - B.g, 0., 1.)) * step(r.b, .2));
  vec3 turf = tx(turfUv, S_GRASS) * (.89 + .22 * meadow.g) * tint * vec3(.84, 1., .95), moss = tx(uv, S_MOSS) * vec3(.42, .56, .42), path = tx(uv, S_PATH), dirt = tx(uv, S_DIRT), gravel = tx(uv, S_GRAVEL), cobble = tx(uv, S_COBBLE);
  vec3 c = mix(turf, moss, over(th, C.r));
  c = mix(c, dirt, over(th, A.r)); c = mix(c, path, over(th, A.g)); c = mix(c, gravel, over(th, A.b)); c = mix(c, cobble, over(th, B.r));
  c = mix(c, vec3(.045, .13, .02), over(th, C.g * .6) * (1. - max(max(A.r, A.g), max(A.b, B.r))));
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
  gl_FragColor = finish(c * lightOn(n, wP, vA), wP);
}`

export class Terrain {
  readonly map: GameMap
  readonly group = new THREE.Group()
  readonly depth = new THREE.Group()
  private mat: { main: THREE.ShaderMaterial; depth: THREE.ShaderMaterial }
  private chunks: Chunk[] = []
  private soft: Float32Array        // the land smoothed over some metres: what stands round a place darkens it
  private per: number
  tris = 0

  constructor(map: GameMap, slots: string[], paint: THREE.Texture[], grain: THREE.Texture) {
    this.map = map
    const f = (n: string) => `${slots.indexOf(n)}.`
    this.mat = material(VS, FS, { uniforms: { uPaint1: { value: paint[0] }, uPaint2: { value: paint[1] }, uPaint3: { value: paint[2] }, uGrain: { value: grain } }, side: THREE.DoubleSide, defines: { GRASS_WARM: 'vec3(.6, .4, .33)', GRASS_COOL: 'vec3(.216, .225, .252)', S_BANK: f('R_bank'), S_PATHBANK: f('R_pathbank'), S_GRASS: f('R_grass'), S_DIRT: f('R_dirt'), S_PATH: f('R_path'), S_GRAVEL: f('R_gravel'), S_COBBLE: f('R_cobble'), S_MOSS: f('R_moss'), S_STONE: f('R_stone') } })
    // blurred heights at a metre
    const n = map.n >> 1, src = new Float32Array(n * n), tmp = new Float32Array(n * n)
    for (let j = 0; j < n; j++) for (let i = 0; i < n; i++) { const o = j * 2 * map.n + i * 2; src[j * n + i] = (map.h[o] + map.h[o + 1] + map.h[o + map.n] + map.h[o + map.n + 1]) / 4 }
    const blur = (a: Float32Array, b: Float32Array, step: number, R: number) => { for (let l = 0; l < n; l++) { const o = step === 1 ? l * n : l; let s = 0; for (let k = -R; k <= R; k++) s += a[o + Math.min(n - 1, Math.max(0, k)) * step]; for (let k = 0; k < n; k++) { b[o + k * step] = s / (2 * R + 1); s += a[o + Math.min(n - 1, k + R + 1) * step] - a[o + Math.max(0, k - R) * step] } } }
    blur(src, tmp, 1, 3); blur(tmp, src, n, 3); blur(src, tmp, 1, 3); blur(tmp, src, n, 3)
    this.soft = src
    this.per = (map.half * 2) / CHUNK
    for (let j = 0; j < this.per; j++) for (let i = 0; i < this.per; i++) {
      let lo = 1e9, hi = -1e9
      for (let b = 0; b < CHUNK * 2; b += 2) for (let a = 0; a < CHUNK * 2; a += 2) { const z = map.h[(j * CHUNK * 2 + b) * map.n + i * CHUNK * 2 + a]; lo = Math.min(lo, z); hi = Math.max(hi, z) }
      const g0 = new THREE.BufferGeometry(), mesh = new THREE.Mesh(g0, this.mat.main), dep = new THREE.Mesh(g0, this.mat.depth)
      mesh.frustumCulled = dep.frustumCulled = false; mesh.matrixAutoUpdate = dep.matrixAutoUpdate = false; mesh.visible = dep.visible = false
      this.group.add(mesh); this.depth.add(dep)
      this.chunks.push({ x: i, z: j, lo, hi, lod: [null, null, null], mesh, dep, now: -1, sea: hi < -4 })
    }
  }

  /** every chunk at its coarse levels, so that the whole land can be shown at once */
  *prepare(): Generator<number> { let k = 0; for (const c of this.chunks) if (!c.sea) { c.lod[1] = this.build(c.x, c.z, 1); c.lod[2] = this.build(c.x, c.z, 2); if (++k % 12 === 0) yield k / this.chunks.length } }

  /** picks what is in view and how fine; builds a few fine chunks a frame */
  update(cam: THREE.PerspectiveCamera, fr: THREE.Frustum, near: number, budget = 2) {
    const box = new THREE.Box3(), H = this.map.half
    let left = budget; this.tris = 0
    const want: { c: Chunk; d: number }[] = []
    for (const c of this.chunks) {
      if (c.sea) { c.mesh.visible = false; continue }
      const x0 = c.x * CHUNK - H, y0 = c.z * CHUNK - H
      box.min.set(x0, c.lo - 1, -y0 - CHUNK); box.max.set(x0 + CHUNK, c.hi + 1, -y0)
      const vis = fr.intersectsBox(box), d = box.distanceToPoint(cam.position)
      c.mesh.visible = vis
      let l = d < near ? 0 : d < near * 3.4 ? 1 : 2
      if (l === 0 && !c.lod[0]) { want.push({ c, d: d + (vis ? 0 : 500) }); l = 1 }
      if (c.now !== l) { c.now = l; c.mesh.geometry = c.lod[l]! }
      if (vis) this.tris += c.mesh.geometry.index!.count / 3
    }
    want.sort((a, b) => a.d - b.d)
    for (const w of want) { if (left-- <= 0) break; w.c.lod[0] = this.build(w.c.x, w.c.z, 0.5) }
    // (far away fine ones are let go again)
    if (this.chunks.filter((c) => c.lod[0]).length > 60) { const far = this.chunks.filter((c) => c.lod[0] && c.now !== 0).sort((a, b) => dist(b, cam, H) - dist(a, cam, H))[0]; if (far) { far.lod[0]!.dispose(); far.lod[0] = null } }
  }
  /** what throws a shadow within a circle */
  casters(at: THREE.Vector3, r: number) {
    const H = this.map.half
    for (const c of this.chunks) {
      const x = c.x * CHUNK - H + CHUNK / 2, z = -(c.z * CHUNK - H + CHUNK / 2)
      const g = c.lod[1], on = !c.sea && !!g && Math.hypot(x - at.x, z - at.z) < r * 1.5 + 60 + c.hi
      c.dep.visible = on
      if (on) c.dep.geometry = c.now === 0 && c.lod[0] ? c.lod[0]! : g!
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
    const pos: number[] = [], nor: number[] = [], top: number[] = [], idx: number[] = [], lim = s === 2 ? 1.5 : BRINK
    // the four cells about a corner fall into groups that hang together; a group shares one height there
    const at = new Map<number, number>()
    const corner = (i: number, j: number, k: number): number => {           // corner i,j (0..cells) as seen from cell index k
      const o = j * W + i, q = [o, o + 1, o + W, o + W + 1], z = h[k]
      let sum = 0, n = 0, id = 0
      for (let c = 0; c < 4; c++) if (Math.abs(h[q[c]] - z) < lim) { sum += h[q[c]]; n++; id |= 1 << c }
      const key = (j * 256 + i) * 16 + id
      let v = at.get(key)
      if (v !== undefined) return v
      const y = sum / n, X = x0 + i * s, Y = y0 + j * s
      v = pos.length / 3; at.set(key, v)
      pos.push(X, y, -Y); top.push(-1)
      // the lie of the land here, by its own group's cells
      const g = (c: number) => (id & (1 << c) ? h[q[c]] : y)
      const dx = (g(1) + g(3) - g(0) - g(2)) / (2 * s), dy = (g(2) + g(3) - g(0) - g(1)) / (2 * s), L = Math.hypot(dx, dy, 1)
      const si = Math.min(sn - 1, Math.max(0, Math.round(X + H))), sj = Math.min(sn - 1, Math.max(0, Math.round(Y + H)))
      const ao = Math.min(1, Math.max(0.35, 1 - Math.max(0, soft[sj * sn + si] - y) * 0.13))
      nor.push((-dx / L) * 127, (1 / L) * 127, (dy / L) * 127, ao * 127)
      return v
    }
    // a wall between two cells: from (px,pz) to (qx,qz) looking out along (nx,nz)
    const wall = (px: number, pz: number, qx: number, qz: number, nx: number, nz: number, t0: number, t1: number, b0: number, b1: number) => {
      const v = pos.length / 3
      pos.push(px, b0 - 0.1, pz, qx, b1 - 0.1, qz, qx, t1, qz, px, t0, pz); top.push(t0 - b0 + 0.1, t1 - b1 + 0.1, 0, 0)
      const e = 0.5, f = 0.8
      nor.push(nx * 127, 0, nz * 127, e * 127, nx * 127, 0, nz * 127, e * 127, nx * 127, 0, nz * 127, f * 127, nx * 127, 0, nz * 127, f * 127)
      idx.push(v, v + 1, v + 2, v, v + 2, v + 3)
    }
    const P = (v: number) => pos[v * 3 + 1]
    for (let j = 1; j <= cells; j++) for (let i = 1; i <= cells; i++) {
      const k = j * W + i, z = h[k]
      const a = corner(i - 1, j - 1, k), b = corner(i, j - 1, k), c = corner(i, j, k), d = corner(i - 1, j, k)
      // (the diagonal that bends least)
      if (Math.abs(P(a) - P(c)) <= Math.abs(P(b) - P(d))) idx.push(a, b, c, a, c, d); else idx.push(a, b, d, b, c, d)
      const X0 = x0 + (i - 1) * s, X1 = X0 + s, Z0 = -(y0 + (j - 1) * s), Z1 = Z0 - s
      // two cells of one slope whose shared corners were blended with different company: sew them together
      const sew = (p: number, q: number, e: number, g: number) => { if (p !== e || q !== g) idx.push(p, q, g, p, g, e, p, g, q, p, e, g) }
      if (Math.abs(z - h[k + 1]) < lim) sew(b, c, corner(i, j - 1, k + 1), corner(i, j, k + 1))
      if (Math.abs(z - h[k + W]) < lim) sew(c, d, corner(i, j, k + W), corner(i - 1, j, k + W))
      // walls are given by the higher cell, down to the lower one's own corners
      if (z - h[k + 1] >= lim) { const e = corner(i, j - 1, k + 1), f = corner(i, j, k + 1); wall(X1, Z0, X1, Z1, 1, 0, P(b), P(c), P(e), P(f)) }
      if (z - h[k - 1] >= lim) { const e = corner(i - 1, j, k - 1), f = corner(i - 1, j - 1, k - 1); wall(X0, Z1, X0, Z0, -1, 0, P(d), P(a), P(e), P(f)) }
      if (z - h[k + W] >= lim) { const e = corner(i, j, k + W), f = corner(i - 1, j, k + W); wall(X1, Z1, X0, Z1, 0, -1, P(c), P(d), P(e), P(f)) }
      if (z - h[k - W] >= lim) { const e = corner(i - 1, j - 1, k - W), f = corner(i, j - 1, k - W); wall(X0, Z0, X1, Z0, 0, 1, P(a), P(b), P(e), P(f)) }
      // a hem at the chunk's border hides the joint between fine and coarse
      const hem = (p: number, q: number) => { const v = pos.length / 3; for (const w of [p, q]) { pos.push(pos[w * 3], pos[w * 3 + 1] - 1.2 * s, pos[w * 3 + 2]); top.push(-1); nor.push(nor[w * 4], nor[w * 4 + 1], nor[w * 4 + 2], nor[w * 4 + 3]) } idx.push(p, v, v + 1, p, v + 1, q) }
      if (i === 1) hem(d, a); if (i === cells) hem(b, c); if (j === 1) hem(a, b); if (j === cells) hem(c, d)
    }
    const g = new THREE.BufferGeometry()
    g.setAttribute('position', new THREE.BufferAttribute(new Float32Array(pos), 3))
    g.setAttribute('aN', new THREE.BufferAttribute(Int8Array.from(nor), 4, true))
    g.setAttribute('aT', new THREE.BufferAttribute(new Float32Array(top), 1))
    g.setIndex(new THREE.BufferAttribute(pos.length / 3 > 65535 ? new Uint32Array(idx) : new Uint16Array(idx), 1))
    return g
  }
}
const dist = (c: { x: number; z: number }, cam: THREE.Camera, H: number) => Math.hypot(c.x * CHUNK - H - cam.position.x, -(c.z * CHUNK - H) - cam.position.z)
void G
