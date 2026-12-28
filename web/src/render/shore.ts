// How far every spot of the sea lies from the shore, and whether that shore is a beach: what the sea's colour, its wash and
// the wet sand go by (the original's shore map, VLWaterLook.cpp). Small rocks are left out: water does not turn pale about them.
import * as THREE from 'three'
import type { GameMap } from '../core/map.ts'

const FAR = 40, ROCK = 480          // (land of fewer cells than this is a rock: 120 square metres)
/** squared distances (in cells) to the nearest marked cell along both axes, and which cell that is */
function nearest(n: number, seed: Uint8Array): { d: Float32Array; at: Int32Array } {
  const INF = 1e12, d = new Float32Array(n * n), at = new Int32Array(n * n), v = new Int32Array(n), z = new Float64Array(n + 1), f = new Float64Array(n), a = new Int32Array(n)
  for (let k = 0; k < n * n; k++) { d[k] = seed[k] ? 0 : INF; at[k] = k }
  const pass = (o: number, st: number) => {
    let k = 0, any = false
    for (let i = 0; i < n; i++) { f[i] = d[o + i * st]; a[i] = at[o + i * st]; if (f[i] < INF) any = true }
    if (!any) return
    let q0 = 0; while (f[q0] >= INF) q0++
    v[0] = q0; z[0] = -1e20; z[1] = 1e20
    for (let q = q0 + 1; q < n; q++) {
      if (f[q] >= INF) continue
      let s = (f[q] + q * q - f[v[k]] - v[k] * v[k]) / (2 * q - 2 * v[k])
      while (s <= z[k]) { k--; s = (f[q] + q * q - f[v[k]] - v[k] * v[k]) / (2 * q - 2 * v[k]) }
      v[++k] = q; z[k] = s; z[k + 1] = 1e20
    }
    k = 0
    for (let q = 0; q < n; q++) { while (z[k + 1] < q) k++; d[o + q * st] = (q - v[k]) * (q - v[k]) + f[v[k]]; at[o + q * st] = a[v[k]] }
  }
  for (let i = 0; i < n; i++) pass(i, n)
  for (let j = 0; j < n; j++) pass(j * n, 1)
  return { d, at }
}
/** r: metres to the shore, below 0 on land; g: 1 where that shore is a beach, 0 at a wall or a cliff */
export function shoreTexture(map: GameMap): THREE.DataTexture {
  const n = map.n, land = new Uint8Array(n * n), sea = new Uint8Array(n * n), stack: number[] = [], seen = new Uint8Array(n * n)
  for (let k = 0; k < n * n; k++) { sea[k] = map.w[k] > -50 && map.w[k] < 0.2 && map.h[k] < 0.02 ? 1 : 0; land[k] = 1 - sea[k] }
  // the rocks out in the water
  for (let k = 0; k < n * n; k++) {
    if (!land[k] || seen[k]) continue
    const isle: number[] = []; let big = false
    stack.push(k); seen[k] = 1
    while (stack.length) { const c = stack.pop()!, x = c % n; if (isle.length < ROCK) isle.push(c); else big = true; if (x > 0 && land[c - 1] && !seen[c - 1]) { seen[c - 1] = 1; stack.push(c - 1) } if (x < n - 1 && land[c + 1] && !seen[c + 1]) { seen[c + 1] = 1; stack.push(c + 1) } if (c >= n && land[c - n] && !seen[c - n]) { seen[c - n] = 1; stack.push(c - n) } if (c < n * n - n && land[c + n] && !seen[c + n]) { seen[c + n] = 1; stack.push(c + n) } }
    if (!big) for (const c of isle) { land[c] = 0; sea[c] = 1 }
  }
  const out = nearest(n, land), px = new Uint16Array(n * n * 2), half = THREE.DataUtils.toHalfFloat, beach = new Map<number, number>()
  const isBeach = (k: number) => {
    let b = beach.get(k)
    if (b === undefined) { const x = k % n, y = (k / n) | 0; let hi = -9; for (let j = -4; j <= 4; j++) for (let i = -4; i <= 4; i++) { const X = Math.min(n - 1, Math.max(0, x + i)), Y = Math.min(n - 1, Math.max(0, y + j)), q = Y * n + X; if (land[q]) hi = Math.max(hi, map.h[q]) } b = hi < 1.15 && map.h[k] < 0.6 ? 1 : 0; beach.set(k, b) }
    return b
  }
  // (on land only a few metres count: from each cell of the shore outwards)
  const inner = new Float32Array(n * n).fill(9), R = 7
  for (let k = 0; k < n * n; k++) if (sea[k] && out.d[k] <= 2) { const x = k % n, y = (k / n) | 0; for (let j = Math.max(0, y - R); j <= Math.min(n - 1, y + R); j++) for (let i = Math.max(0, x - R); i <= Math.min(n - 1, x + R); i++) { const q = j * n + i; if (land[q]) { const e = Math.sqrt((i - x) * (i - x) + (j - y) * (j - y)); if (e < inner[q]) inner[q] = e } } }
  for (let k = 0; k < n * n; k++) {
    const m = sea[k] ? Math.min(FAR, (Math.sqrt(out.d[k]) - 0.5) * map.cell) : -Math.min(4, (inner[k] - 0.5) * map.cell)
    px[k * 2] = half(m); px[k * 2 + 1] = half(m > -4 && m < 12 ? isBeach(sea[k] ? out.at[k] : k) : 0)
  }
  const t = new THREE.DataTexture(px, n, n, THREE.RGFormat, THREE.HalfFloatType)
  t.magFilter = t.minFilter = THREE.LinearFilter; t.needsUpdate = true
  return t
}
/** GLSL: the shore about a point (map metres), softened over a metre so that the cells do not show */
export const SHORE = /* glsl */ `
vec2 shore(vec2 g){
  vec2 uv = vec2(g.x + uHalf, uHalf - g.y) / (2. * uHalf); if (max(abs(uv.x - .5), abs(uv.y - .5)) > .4995) return vec2(40., 0.);
  float e = .55 / (2. * uHalf);
  return (texture2D(uShore, uv + vec2(e, e)).rg + texture2D(uShore, uv + vec2(-e, e)).rg + texture2D(uShore, uv + vec2(e, -e)).rg + texture2D(uShore, uv - vec2(e, e)).rg) * .25;
}
// one wave each 5.5 s, 5.2 m from one to the next: 0 as it breaks here
float washAt(vec2 g, float dist){ return fract(uTime / 5.5 + dist / 5.2 + (texture2D(uNoise, g * .011).r - .5) * 1.3); }
float lace(vec2 g, float t){ float a = texture2D(uNoise, g * .21 + vec2(t * .011, 0.)).g, b = texture2D(uNoise, g * .47 - vec2(0., t * .016)).r; return a * .55 + b * .45; }
`
