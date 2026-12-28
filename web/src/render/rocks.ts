// The cliffs' own stones, the rubble at their feet and the pebbles: each a box with its place, size, turn and tint.
// A box shows three faces at most, so three are drawn, turned to whoever looks.
import * as THREE from 'three'
import { BLOCKS } from './models.ts'
import { material } from './shade.ts'

export interface RockIndex { total: number; cell: number; per: number; chunks: { c: number; at: number; n: number; far: number[]; lo: number[]; hi: number[] }[] }
const VS = /* glsl */ `
attribute vec3 aC; attribute uvec4 iR; attribute uint iT;
varying vec3 wP, wN, oP, oN; varying vec4 vT, vF; 
vec3 turn(vec4 q, vec3 v){ return v + 2. * cross(q.xyz, cross(q.xyz, v) + q.w * v); }
float s8(uint x){ return float(int(x << 24) >> 24) / 127.; }
void main(){
  vec3 c = vec3(float(iR.x & 65535u) / 91. - 360., float(iR.y & 65535u) / 256. - 10., float(iR.x >> 16) / 91. - 360.);
  vec3 h = vec3(float(iR.z & 1023u), float((iR.z >> 10) & 2047u), float(iR.z >> 21)) * .005;
  vec4 q = normalize(vec4(s8(iR.w), s8(iR.w >> 8), s8(iR.w >> 16), s8(iR.w >> 24)));
  #ifdef DEPTH
  vec3 to = uSun;
  #else
  vec3 to = cameraPosition - c;
  #endif
  vec3 s = turn(vec4(-q.xyz, q.w), to); s = vec3(s.x < 0. ? -1. : 1., s.y < 0. ? -1. : 1., s.z < 0. ? -1. : 1.);
  vec2 k = aC.yz * 2. - 1.; vec3 p, n;
  if (aC.x < .5) { p = vec3(s.x, k.y, k.x); n = vec3(s.x, 0., 0.); vF = vec4(aC.yz * 2. * h.zy, 2. * h.zy); }
  else if (aC.x < 1.5) { p = vec3(k.x, s.y, k.y); n = vec3(0., s.y, 0.); vF = vec4(aC.yz * 2. * h.xz, 2. * h.xz); }
  else { p = vec3(k.x, k.y, s.z); n = vec3(0., 0., s.z); vF = vec4(aC.yz * 2. * h.xy, 2. * h.xy); }
  oP = p * h + vec3(float(iR.x & 127u), float((iR.x >> 7) & 127u), float((iR.x >> 16) & 127u)) * .3125; oN = n;
  vec3 t = vec3(float(iT & 255u), float((iT >> 8) & 255u), float((iT >> 16) & 255u)) / 255.;
  vT = vec4(t * t, float((iR.y >> 16) & 255u) / 255.);
  wP = c + turn(q, p * h); wN = turn(q, n);
  gl_Position = projectionMatrix * viewMatrix * vec4(wP, 1.);
}`
// (the block material of the original: a dark joint, a worn edge, the arris under a top catching the light, moss by shelter)
const FS = BLOCKS + /* glsl */ `
varying vec3 wP, wN, oP, oN; varying vec4 vT, vF;
uniform sampler2D uGrain;
void main(){
  vec3 n = normalize(wN); vec2 uv = faceUv(oP, oN);
  vec3 c = texture(uBlocks, vec3(uv, S_STONE)).rgb * vT.rgb * vec3(.6, .46, .3);
  vec4 g = texture2D(uGrain, uv);
  vec2 d2 = min(vF.xy, vF.zw - vF.xy); float d = min(d2.x, d2.y), px = max(fwidth(vF.x), fwidth(vF.y)) * 32., small = clamp((min(vF.z, vF.w) * 32. - 3.) / 6., 0., 1.);
  float dt = floor(d * 32. + .01), e = dt < 1. ? mix(1., .5, small) : dt < 2. ? mix(1., .8, small) : 1.;
  float side = 1. - clamp(abs(n.y) * 2., 0., 1.), drip = (vF.w - vF.y) * 32.;
  if (floor(drip + .01) == 1. && dt >= 1. && side > .5) e *= 1.35;
  // (from afar the joint is thinner than a pixel: its share of the darkness stays)
  float far = smoothstep(1.2, 4., px); e = mix(e, 1. - small * .7 * clamp(2.2 / (min(vF.z, vF.w) * 32.), 0., .5), far);
  c *= e;
  float up = clamp(n.y, 0., 1.), amt = vT.a * .6 * (.25 + 1.2 * up) + up * .05;
  amt += side * clamp(1. - drip / (2. + 6. * g.a), 0., 1.) * vT.a * 1.2;
  float th = g.r * .9 + .12, w = .02 + .3 * far;
  c = mix(c, texture(uBlocks, vec3(uv, S_MOSS)).rgb * vec3(.4, .56, .36), smoothstep(th - w, th + w, amt));
  // Splash zones at the main fall and the smaller one upstream.
  float spray = min(length((wP.xz - vec2(84.,-138.)) * vec2(.48,1.)), length(wP.xz - vec2(72.,-247.)));
  c *= mix(vec3(.38,.49,.54), vec3(1.), smoothstep(1.,5.8,spray + (g.g-.5)*1.4));
  gl_FragColor = finish(c * lightOn(n, wP, .62 + .38 * clamp(.5 + n.y, 0., 1.)), wP);
}`

import type { GameMap } from '../core/map.ts'

export class Rocks {
  readonly view = new THREE.Group()
  readonly cast = new THREE.Group()
  private map: GameMap
  private list: { far: number[]; n: number; cx: number; cy: number; rad: number; box: THREE.Box3; mesh: THREE.Mesh; geo: THREE.InstancedBufferGeometry; dep: THREE.Mesh; dgeo: THREE.InstancedBufferGeometry }[] = []
  detail = 1
  drawn = 0
  constructor(ix: RockIndex, bytes: Uint8Array, slots: string[], grain: THREE.Texture, map: GameMap) {
    this.map = map
    const N = ix.total, raw = new Uint8Array(N * 20)
    for (let b = 0; b < 20; b++) for (let k = 0, o = b * N; k < N; k++) raw[k * 20 + b] = bytes[o + k]
    const words = new Uint32Array(raw.buffer), corner = new THREE.BufferAttribute(new Float32Array([0, 1, 2].flatMap((f) => [f, 0, 0, f, 1, 0, f, 1, 1, f, 0, 1])), 3), tri = new THREE.BufferAttribute(new Uint16Array([0, 1, 2].flatMap((f) => [0, 1, 2, 0, 2, 3].map((i) => i + f * 4))), 1)
    const mat = material(VS, FS, { uniforms: { uGrain: { value: grain } }, defines: { S_STONE: `${slots.indexOf('R_stone')}.`, S_MOSS: `${slots.indexOf('R_moss')}.` }, side: THREE.DoubleSide })
    // Subdivide 60m chunks into tighter 40m spatial cells (re-sorted largest-first within each cell)
    // for sharper frustum, fog, and terrain-ridge culling without bloating far draw calls.
    const SUB = 40, H = map.half, SPER = Math.round((H * 2) / SUB)
    const subs = new Map<number, { k: number; big: number }[]>()
    for (const c of ix.chunks) {
      for (let k = c.at, end = c.at + c.n; k < end; k++) {
        const w0 = words[k * 5], w2 = words[k * 5 + 2]
        const rx = (w0 & 65535) / 91 - 360, rz = (w0 >>> 16) / 91 - 360
        const sx = (w2 & 1023) * 0.01, sy = ((w2 >>> 10) & 2047) * 0.01, sz = (w2 >>> 21) * 0.01
        const big = sx * sy + sy * sz + sx * sz
        const si = Math.min(SPER - 1, Math.max(0, Math.floor((rx + H) / SUB)))
        const sj = Math.min(SPER - 1, Math.max(0, Math.floor((-rz + H) / SUB)))
        const key = sj * SPER + si
        let list = subs.get(key)
        if (!list) { list = []; subs.set(key, list) }
        list.push({ k, big })
      }
    }
    const packed = new Uint32Array(N * 5)
    let cursor = 0
    for (const ks of subs.values()) {
      ks.sort((a, b) => b.big - a.big)
      const n = ks.length
      const lo = [1e9, 1e9, 1e9], hi = [-1e9, -1e9, -1e9]
      let f0 = n, f1 = n, f2 = n
      const start = cursor
      for (let i = 0; i < n; i++) {
        const entry = ks[i], src = entry.k * 5, dst = cursor * 5
        const w0 = words[src], w1 = words[src + 1], w2 = words[src + 2]
        packed[dst] = w0; packed[dst + 1] = w1; packed[dst + 2] = w2; packed[dst + 3] = words[src + 3]; packed[dst + 4] = words[src + 4]
        cursor++
        const rx = (w0 & 65535) / 91 - 360, rz = (w0 >>> 16) / 91 - 360, ry = (w1 & 65535) / 256 - 10
        const sx = (w2 & 1023) * 0.01, sy = ((w2 >>> 10) & 2047) * 0.01, sz = (w2 >>> 21) * 0.01
        const rad = Math.hypot(sx, sy, sz) * 0.5
        if (rx - rad < lo[0]) lo[0] = rx - rad; if (rx + rad > hi[0]) hi[0] = rx + rad
        if (ry - rad < lo[1]) lo[1] = ry - rad; if (ry + rad > hi[1]) hi[1] = ry + rad
        if (rz - rad < lo[2]) lo[2] = rz - rad; if (rz + rad > hi[2]) hi[2] = rz + rad
        if (f0 === n && entry.big < 2.2) f0 = i
        if (f1 === n && entry.big < 0.7) f1 = i
        if (f2 === n && entry.big < 0.2) f2 = i
      }
      // Give each sub-chunk its own tightly sliced buffer and release CPU RAM right after GPU upload.
      const chunkArr = packed.slice(start * 5, cursor * 5)
      const buf = new THREE.InstancedInterleavedBuffer(chunkArr, 5)
      const emptyU32 = new Uint32Array(0)
      buf.onUploadCallback = function (this: THREE.InstancedInterleavedBuffer) { this.array = emptyU32 }
      const make = (m: THREE.Material, to: THREE.Group, bytes: number) => {
        const g = new THREE.InstancedBufferGeometry(); g.setAttribute('aC', corner); g.setIndex(tri)
        g.setAttribute('iR', new THREE.InterleavedBufferAttribute(buf, 4, 0)); g.setAttribute('iT', new THREE.InterleavedBufferAttribute(buf, 1, 4)); g.instanceCount = n
        g.userData.gpuBytes = bytes
        const q = new THREE.Mesh(g, m); q.frustumCulled = false; q.matrixAutoUpdate = false; q.visible = false; to.add(q); return { g, q }
      }
      const a = make(mat.main, this.view, chunkArr.byteLength), b = make(mat.depth, this.cast, 0)
      const box = new THREE.Box3(new THREE.Vector3(lo[0], lo[1], lo[2]), new THREE.Vector3(hi[0], hi[1], hi[2]))
      const cx = (lo[0] + hi[0]) * 0.5, cy = -((lo[2] + hi[2]) * 0.5), rad = Math.hypot(hi[0] - lo[0], hi[2] - lo[2]) * 0.5
      this.list.push({ far: [f0, f1, f2], n, cx, cy, rad, box, mesh: a.q, geo: a.g, dep: b.q, dgeo: b.g })
    }
  }
  /** conservative terrain-ridge check: returns true only if all 5 top points of box (+2.5m margin) are blocked by terrain */
  private occluded(cam: THREE.Vector3, box: THREE.Box3): boolean {
    const cx = cam.x, cy = cam.y, cz = cam.z
    const ty = box.max.y + 2.5
    if (ty > cy + 25) return false
    const x0 = box.min.x, x1 = box.max.x, z0 = box.min.z, z1 = box.max.z
    const mx = (x0 + x1) * 0.5, mz = (z0 + z1) * 0.5
    const map = this.map
    // test 5 top points (4 corners + center); if ANY point has clear line of sight, not occluded
    const pts = [x0, z0, x1, z0, x0, z1, x1, z1, mx, mz]
    for (let p = 0; p < 10; p += 2) {
      const tx = pts[p], tz = pts[p + 1]
      const dx = tx - cx, dy = ty - cy, dz = tz - cz
      let blocked = false
      for (let s = 1; s <= 5; s++) {
        const t = 0.16 + s * 0.14
        const h = map.raw(cx + dx * t, -(cz + dz * t))
        if (h > cy + dy * t + 2.2) { blocked = true; break }
      }
      if (!blocked) return false
    }
    return true
  }
  update(cam: THREE.PerspectiveCamera, fr: THREE.Frustum, effDetail = this.detail, explored?: (x: number, y: number, r: number) => boolean) {
    this.drawn = 0
    const cp = cam.position
    for (const c of this.list) {
      if (!fr.intersectsBox(c.box)) { c.mesh.visible = false; continue }
      const rawD = c.box.distanceToPoint(cp)
      if (rawD > 28 && this.occluded(cp, c.box)) { c.mesh.visible = false; continue }
      c.mesh.visible = true
      if (explored && !explored(c.cx, c.cy, c.rad)) {
        c.geo.instanceCount = c.far[0]
      } else {
        const d = rawD / effDetail
        c.geo.instanceCount = d < 46 ? c.n : d < 92 ? c.far[2] : d < 185 ? c.far[1] : c.far[0]
      }
      this.drawn += c.geo.instanceCount
    }
  }
  casters(_at: THREE.Vector3, _r: number, fr: THREE.Frustum, skip = false) {
    for (const c of this.list) {
      if (skip || !fr.intersectsBox(c.box)) { c.dep.visible = false; continue }
      c.dep.visible = true
      c.dgeo.instanceCount = c.far[0]
    }
  }
}
