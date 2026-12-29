// The sea, the rivers and the great fall.
import * as THREE from 'three'
import type { GameMap } from '../core/map.ts'
import { G, material } from './shade.ts'
import { SHORE, shoreTexture } from './shore.ts'
import { RIPPLE } from './fluid.ts'

const COMMON = /* glsl */ `
uniform sampler2D uHeight, uShore;` + SHORE + RIPPLE + /* glsl */ `
float bed(vec2 g, float level){ vec2 uv = vec2(g.x + uHalf, uHalf - g.y) / (2. * uHalf); vec2 e = abs(uv - .5); return mix(textureLod(uHeight, clamp(uv, 0., 1.), level).r, -7., smoothstep(.44, .495, max(e.x, e.y))); }
float froth(vec2 p, float t){ return texture2D(uNoise, p * 1.37 + vec2(t * .013, 0.)).g * .55 + texture2D(uNoise, p * .61 - vec2(0., t * .017)).r * .45; }
float ripple(vec2 p, float t){ return texture2D(uNoise, p * .06 + t * vec2(.016, .009)).g * .5 + texture2D(uNoise, p * .11 - t * vec2(.012, -.017)).r * .5; }
`
const SEA_VS = /* glsl */ `varying vec3 wP; void main(){ wP = position; gl_Position = projectionMatrix * viewMatrix * vec4(position, 1.); }`
const SEA_FS = COMMON + /* glsl */ `
varying vec3 wP;
void main(){
  vec2 g = wP.xz; float far = distance(wP, cameraPosition), near = smoothstep(420., 90., far), t = uTime;
  float w = ripple(g, t), w2 = ripple(g * 2.7 + 31., t * 1.6), slow = texture2D(uNoise, g * .013).r - .32;
  // (the live water about the view: its slope, its foam, and its height, which moves the line where the sea touches things)
  vec4 r = rip(g);
  vec2 sh = shore(g); float dist = sh.x, real = -bed(g, 0.) + r.w;
  // the colour goes by the way to the shore; about a lone rock the water stays as deep to the eye as it is all round
  float d = max(real, min(4.6, min(dist * .26, 1.) + max(0., dist - 4.) * .24) * smoothstep(1.5, 5., dist));
  float q = dist + slow * 9. * smoothstep(2., 14., dist) + (w - .5) * 3.;
  vec3 c = mix(vec3(.05, .30, .27), vec3(.018, .19, .205), smoothstep(0., 7., q));
  c = mix(c, vec3(.008, .118, .168), smoothstep(6., 18., q)); c = mix(c, vec3(.005, .074, .142), smoothstep(17., 40., q));
  c *= .84 + .36 * w + clamp(r.w * 2.2, -.16, .3);
  float a = 1. - exp(-max(d, 0.) * mix(.62, 1.5, smoothstep(0., 16., dist))); a = mix(a, 1., smoothstep(2.6, 3.9, d));
  // long swells, lighter on their backs
  float sw = sin(dot(g, vec2(.11, .19)) + (texture2D(uNoise, g * .004).r - .5) * 26. + (w - .5) * 5. + t * .55);
  c += vec3(.02, .07, .075) * smoothstep(.55, 1., sw) * (.4 + .6 * w2) * (.25 + .75 * near) * smoothstep(3., 14., dist);
  // the waves that come in: a low back, a broken white front, and the line where water touches what stands in it
  float ph = washAt(g, dist), in_ = smoothstep(6.6, 1.6, dist) * sh.y, l = lace(g, t);
  float front = smoothstep(0., .035, ph) * smoothstep(.23, .05, ph);
  c += vec3(.03, .085, .08) * smoothstep(.5, .06, ph) * in_;
  float foam = front * in_ * smoothstep(.40, .62, l + front * .14) * .85;
  foam = max(foam, smoothstep(.75, .06, dist) * sh.y * smoothstep(.42, .66, l) * .55);
  foam = max(foam, smoothstep(.3, .03, real + (w2 - .5) * .16) * smoothstep(.30, .62, l) * .7);
  // (its white water is fine threads: broken by a smaller grain than the sea's own lace)
  if (r.z > 0.) foam = clamp(max(foam, min(1., r.z * 2.5) * smoothstep(.74 - .42 * r.z, .86 - .36 * r.z, froth(g, t))), 0., 1.);
  vec3 n = normalize(vec3((w - .5) * .5 - r.x, 1., (w2 - .5) * .5 - r.y));
  float s = lit(wP, vec3(0., 1., 0.), 1.);
  vec3 v = normalize(cameraPosition - wP);
  float fr = pow(1. - max(dot(n, v), 0.), 5.);
  vec3 L = uSunCol * .33 * (.35 + .65 * s) + uSky * .42;
  c = mix(c * L * 1.5 * (1. + clamp(dot(vec2(r.x, r.y), uSun.xz) * 2.6, -.4, .8)), vec3(.9, .97, 1.) * (uSunCol * .34 * (.4 + .6 * s) + uSky * .5), foam);
  // (a stirred face shows even where the water is clear: what leans from the eye mirrors the sky, what leans to it lets one see down)
  float lean = dot(r.xy, normalize(v.xz + 1e-4)), sheen = smoothstep(.04, .3, lean), deep = clamp(-lean * 3., 0., 1.), crest = smoothstep(.12, 1., ripCrest) * (.3 + 1.1 * smoothstep(.3, .7, w2));
  c = mix(c * (1. - .3 * deep), uHaze * 1.05, max(fr * .7, sheen * .2));
  // (and a crest gathers the light into a bright line, as the sea's own ripples do on the bed)
  c += vec3(1., .96, .84) * (uSunCol * .2 * s + uSky * .15) * crest * (1. - foam);
  float gl = pow(max(dot(reflect(-uSun, normalize(vec3((w2 - .5) * 1.1 - r.x * 2., 1., (w - .5) * 1.1 - r.y * 2.))), v), 0.), 130.);
  c += uSunCol * gl * s * mix(.08, .3, smoothstep(140., 30., far));
  a = max(max(a, foam), max(max(fr * .7, min(1., gl * s)), max(max(sheen * .25, crest * .4), deep * .3)));
  gl_FragColor = vec4(finish(c, wP).rgb, a);
}`
const RIV_VS = /* glsl */ `attribute vec3 aF; varying vec3 wP; varying vec3 vF; void main(){ wP = position; vF = aF; gl_Position = projectionMatrix * viewMatrix * vec4(position, 1.); }`
// aF: which way it runs, and how much it falls (1 = a sheet of falling water)
const RIV_FS = COMMON + /* glsl */ `
varying vec3 wP; varying vec3 vF; uniform vec4 uFeet[6];
void main(){
  float s = lit(wP, vec3(0., 1., 0.), 1.), t = uTime; vec3 c; float foam;
  if (vF.z > .5) {
    vec2 side = normalize(vec2(-vF.y, vF.x) + 1e-4);
    float a = dot(wP.xz, side);
    float f1 = texture2D(uNoise, vec2(a * .16, wP.y * .022 + t * .34)).g, f2 = texture2D(uNoise, vec2(a * .41 + 3., wP.y * .05 + t * .62)).r;
    foam = smoothstep(.34, .72, f1 * .6 + f2 * .5);
    c = mix(vec3(.035, .21, .22), vec3(.64, .79, .85), foam) * (uSunCol * .28 * (.5 + .5 * s) + uSky * .55);
  } else {
    // Average quantised bed heights away from the waterline, preserving narrow banks.
    float edge = max(0., wP.y - bed(wP.xz, 0.));
    float d = mix(edge, max(.42, wP.y - bed(wP.xz, 2.2)), smoothstep(.18, .65, edge));
    vec2 f = vF.xy;
    // two looks at the ripples sliding downstream, blended so neither ever stretches
    float p1 = fract(t * .16), p2 = fract(t * .16 + .5), k = abs(p1 * 2. - 1.);
    vec2 g = wP.xz;
    float a = texture2D(uNoise, (g - f * p1 * 9.) * .085).g, b = texture2D(uNoise, (g - f * p2 * 9.) * .085 + .37).g, w = mix(b, a, 1. - k);
    float a2 = texture2D(uNoise, (g - f * p1 * 11.) * .23).r, b2 = texture2D(uNoise, (g - f * p2 * 11.) * .23 + .61).r, w2 = mix(b2, a2, 1. - k);
    float depth = d * (1. + .38 * (w - .5) + .32 * (texture2D(uNoise, g * .017).g - .5));
    c = mix(vec3(.19,.27,.18) * (.75 + .48*w2), vec3(.019,.164,.142), smoothstep(.0,.58,depth));
    c = mix(c, vec3(.006,.064,.083), smoothstep(.48,1.28,depth));
    c *= .76 + .43 * w + .12 * w2;
    float fine = texture2D(uNoise, (g - f * p1 * 12.) * .55).g * (1. - k) + texture2D(uNoise, (g - f * p2 * 12.) * .55 + .23).g * k;
    foam = (1. - smoothstep(.01,.29,edge)) * smoothstep(.32,.78,fine*.65 + w2*.35) * .48;
    for (int i = 0; i < 6; i++) if (uFeet[i].w > 0.) {
      vec3 delta = wP - uFeet[i].xyz;
      delta.x = max(0., abs(delta.x) - uFeet[i].w * .45);
      float r = length(delta) + (w - .5) * 1.8;
      float churn = 1. - smoothstep(.6, 6., r);
      foam = max(foam, churn * smoothstep(.23,.86, w2*.42 + fine*.58 + churn*.21) * .82);
      foam = max(foam, smoothstep(.74,1.,sin(r*2.7 - t*3.)) * churn * fine * .45);
    }
    vec4 r = rip(wP.xz); c *= 1. + clamp(r.w * 2.2, -.16, .3); if (r.z > 0.) foam = max(foam, min(1., r.z * 2.5) * smoothstep(.74 - .42 * r.z, .86 - .36 * r.z, froth(wP.xz - f * t * 1.44, t))); float crest = smoothstep(.12, 1., ripCrest) * (.3 + 1.1 * smoothstep(.3, .7, fine)); c *= 1. + clamp(dot(vec2(r.x, r.y), uSun.xz) * 2.6, -.4, .8);
    c = mix(c * (uSunCol * .48 * (.35 + .65 * s) + uSky * .62), vec3(.92, .98, 1.) * (uSunCol * .32 * (.4 + .6 * s) + uSky * .5), foam);
    vec3 v = normalize(cameraPosition - wP);
    { float lean = dot(r.xy, normalize(v.xz + 1e-4)); c = mix(c * (1. - .28 * clamp(-lean * 3., 0., 1.)), uHaze * 1.05, smoothstep(.04, .3, lean) * .2 * (1. - foam)); c += vec3(1., .96, .84) * (uSunCol * .18 * s + uSky * .14) * crest * (1. - foam); }
    c += vec3(.032,.052,.058) * smoothstep(.58,.89, fine*.52 + w2*.33 + w*.15) * (.4+.6*s);
    c += uSunCol * .45 * s * pow(max(dot(reflect(-uSun, normalize(vec3((w2 - .5), 1., (w - .5)))), v), 0.), 80.);
  }
  gl_FragColor = finish(c, wP);
}`
// The great falls hang in three curtains, one before the other. iU: along the lip, down from it (metres), its whole
// height, which curtain. Every strand keeps to blocks, as the land does.
const FALL_VS = /* glsl */ `attribute vec4 iU; varying vec4 vU; varying vec3 wP; void main(){ vU = iU; wP = position; gl_Position = projectionMatrix * viewMatrix * vec4(position, 1.); }`
const FALL_FS = /* glsl */ `
varying vec4 vU; varying vec3 wP;
void main(){
  float k = vU.w, t = uTime, a = (floor(vU.x * 5.) + .5) / 5., h = vU.y / vU.z;
  // water gathers speed as it falls: strands grow longer towards the foot
  float drop = sqrt(vU.y * .8 + .15), y = floor((drop * 2.6 - t * (1.15 + .12 * k)) * 7.) / 7.;
  float lane = texture2D(uNoise, vec2(a * .068, .11 + k * .015)).g;
  float s1 = texture2D(uNoise, vec2(a * .19 + k * .3, y * .045)).g, s2 = texture2D(uNoise, vec2(a * .47 + k * .7, y * .11)).r, s3 = texture2D(uNoise, vec2(a * 1.1, y * .21 + k)).g;
  float w = s1 * .45 + s2 * .35 + s3 * .2 + (lane - .5) * .72;
  float foot = smoothstep(1.7, .0, vU.z - vU.y + (s2 - .5) * 1.6), lip = smoothstep(.9, .0, vU.y);
  // (the curtains before the first are torn, so the ones behind show)
  if (k > .5 && w + foot * .15 - lip * .2 < .53 + .055 * k) discard;
  if (lane + .28*s1 < .22 && h > .08) discard;
  float white = smoothstep(.51, .93, w + foot * .26 - lip * .25 + k * .022);
  vec3 c = mix(vec3(.012, .105, .113), vec3(.075, .265, .28), smoothstep(.3, .5, w)); c = mix(c, vec3(.66, .82, .85), floor(white * 4. + .5) / 4.);
  float s = lit(wP, normalize(vec3(0., .5, .5)), 1.);
  c *= (uSunCol * .34 * (.35 + .65 * s) + uSky * .62) * (.80 + .10 * k);
  gl_FragColor = finish(c, wP);
}`

export function heightTexture(map: GameMap) {
  const d = new Uint16Array(map.n * map.n)
  for (let k = 0; k < d.length; k++) d[k] = THREE.DataUtils.toHalfFloat(map.h[k])
  const t = new THREE.DataTexture(d, map.n, map.n, THREE.RedFormat, THREE.HalfFloatType)
  // (the smaller pictures are made here: a machine that cannot draw into float pictures cannot make them of one either, and would read no heights at all)
  const mips: { data: Uint16Array | null; width: number; height: number }[] = [{ data: d, width: map.n, height: map.n }], H = THREE.DataUtils.toHalfFloat
  for (let src: Float32Array = map.h, n = map.n; n > 1;) {
    const m = n >> 1, f = new Float32Array(m * m), o = new Uint16Array(m * m)
    for (let j = 0; j < m; j++) for (let i = 0; i < m; i++) { const k = 2 * j * n + 2 * i, v = (src[k] + src[k + 1] + src[k + n] + src[k + n + 1]) / 4; f[j * m + i] = v; o[j * m + i] = H(v) }
    mips.push({ data: o, width: m, height: m }); src = f; n = m
  }
  t.mipmaps = mips as unknown as THREE.DataTexture['mipmaps']
  t.magFilter = THREE.LinearFilter; t.minFilter = THREE.LinearMipmapLinearFilter; t.generateMipmaps = false; t.needsUpdate = true
  let freed = false
  t.onUpdate = () => { if (freed) return; freed = true; (t.image as { data: Uint16Array | null }).data = null; for (const m of mips) m.data = null; t.onUpdate = null }
  return t
}

export class Water {
  readonly group = new THREE.Group()
  /** the foot of every sheet of falling water, for its mist: x, y, z, width */
  readonly feet: number[][] = []
  /** the bed, as the water's materials read it (and the live water: src/render/fluid.ts) */
  readonly height: THREE.Texture
  constructor(map: GameMap) {
    const uniforms = { uHeight: { value: (this.height = heightTexture(map)) } }
    const sea = new THREE.PlaneGeometry(5200, 5200, 1, 1).rotateX(-Math.PI / 2)
    G.uShore.value ??= shoreTexture(map)
    // (clear water: the bed is drawn under it; before anything else that is seen through)
    const m = new THREE.Mesh(sea, material(SEA_VS, SEA_FS, { uniforms, transparent: true }).main); m.frustumCulled = false; m.renderOrder = -5
    this.group.add(m)
    // the rivers: a skin over every wet cell above the sea's own level
    const n = map.n >> 1, H = map.half, lv = new Float32Array(n * n).fill(-100)
    for (let j = 0; j < n; j++) for (let i = 0; i < n; i++) { const o = j * 2 * map.n + i * 2; const w = Math.max(map.w[o], map.w[o + 1], map.w[o + map.n], map.w[o + map.n + 1]); if (w > 0.13) lv[j * n + i] = w }
    const seg: number[][] = []
    for (const r of Object.values(map.meta.rivers)) for (let i = 0; i + 1 < r.length; i++) { const [a, b] = [r[i], r[i + 1]], L = Math.hypot(b[0] - a[0], b[1] - a[1]) || 1; seg.push([(a[0] + b[0]) / 2, (a[1] + b[1]) / 2, (b[0] - a[0]) / L, (b[1] - a[1]) / L]) }
    const flow = (x: number, y: number) => { let b = 1e9, f = [0, -1]; for (const s of seg) { const d = (s[0] - x) ** 2 + (s[1] - y) ** 2; if (d < b) { b = d; f = [s[2], s[3]] } } return f }
    const pos: number[] = [], af: number[] = [], idx: number[] = [], key = new Map<string, number>()
    const vert = (i: number, j: number, k: number) => {
      let s = 0, c = 0
      for (const q of [(j - 1) * n + i - 1, (j - 1) * n + i, j * n + i - 1, j * n + i]) if (lv[q] > -99 && Math.abs(lv[q] - lv[k]) < 0.7) { s += lv[q]; c++ }
      const y = s / c, id = `${i},${j},${Math.round(y * 8)}`
      let v = key.get(id)
      if (v === undefined) { v = pos.length / 3; key.set(id, v); const X = i - H, Y = j - H, f = flow(X, Y); pos.push(X, y - 0.06, -Y); af.push(f[0], -f[1], 0) }
      return v
    }
    const foot = new Map<string, number[]>(), high: { x: number; y: number; nx: number; ny: number; top: number; low: number }[] = []
    for (let j = 1; j < n - 1; j++) for (let i = 1; i < n - 1; i++) {
      const k = j * n + i
      if (lv[k] < -99) continue
      const a = vert(i, j, k), b = vert(i + 1, j, k), c = vert(i + 1, j + 1, k), d = vert(i, j + 1, k)
      idx.push(a, b, c, a, c, d)
      for (const [q, p0, p1] of [[k + 1, b, c], [k - 1, d, a], [k + n, c, d], [k - n, a, b]] as const) {
        const low = lv[q] > -99 ? lv[q] : -100
        if (low < -99 || lv[k] - low < 0.7) continue
        if (lv[k] - low > 2) {
          high.push({ x: (i + (q % n) + 1) / 2 - H, y: (j + Math.floor(q / n) + 1) / 2 - H, nx: (q % n) - i, ny: Math.floor(q / n) - j, top: lv[k], low })
          const x = (q % n) + 0.5 - H, y = Math.floor(q / n) + 0.5 - H, id = `${Math.round(x / 6)},${Math.round(y / 6)}`, e = foot.get(id); if (e) { e[0] += x; e[1] += y; e[3]++ } else foot.set(id, [x, y, low, 1, lv[k] - low])
          continue
        }
        const v = pos.length / 3, f = flow((q % n) - H, Math.floor(q / n) - H), lean = Math.min(0.9, (lv[k] - low) * 0.09)
        const nx = q === k + 1 ? 1 : q === k - 1 ? -1 : 0, nz = q === k + n ? -1 : q === k - n ? 1 : 0
        for (const [p, dn] of [[p0, 0], [p1, 0], [p1, 1], [p0, 1]] as const) { pos.push(pos[p * 3] + nx * (dn ? lean : 0.02), dn ? low - 0.15 : pos[p * 3 + 1], pos[p * 3 + 2] + nz * (dn ? lean : 0.02)); af.push(f[0], -f[1], 1) }
        idx.push(v, v + 2, v + 1, v, v + 3, v + 2)
      }
    }
    this.group.add(this.curtains(high))
    for (const f of foot.values()) this.feet.push([f[0] / f[3], f[2], -f[1] / f[3], f[3], f[4]])
    const g = new THREE.BufferGeometry()
    g.setAttribute('position', new THREE.BufferAttribute(new Float32Array(pos), 3)); g.setAttribute('aF', new THREE.BufferAttribute(new Float32Array(af), 3)); g.setIndex(idx)
    g.computeBoundingBox(); g.computeBoundingSphere()
    const r = new THREE.Mesh(g, material(RIV_VS, RIV_FS, { uniforms: { ...uniforms, uFeet: { value: Array.from({ length: 6 }, (_, i) => { const m = this.feet[i]; return m ? new THREE.Vector4(m[0], m[1], m[2], Math.max(3, m[3] * 0.8)) : new THREE.Vector4() }) } }, side: THREE.DoubleSide }).main); r.frustumCulled = true; r.matrixAutoUpdate = false
    this.group.add(r)
  }

  /** the brinks of a fall, taken together, become curtains that arch out from the lip */
  private curtains(high: { x: number; y: number; nx: number; ny: number; top: number; low: number }[]) {
    const falls: (typeof high)[] = []
    for (const e of high) { const near = falls.filter((f) => f.some((q) => Math.hypot(q.x - e.x, q.y - e.y) < 3.2)); const one = [e, ...near.flat()]; for (const f of near) falls.splice(falls.indexOf(f), 1); falls.push(one) }
    const pos: number[] = [], u: number[] = [], idx: number[] = []
    for (const f of falls) {
      let nx = 0, ny = 0; for (const e of f) { nx += e.nx; ny += e.ny }
      const l = Math.hypot(nx, ny)
      if (l < 0.5) continue
      nx /= l; ny /= l
      const top = Math.max(...f.map((e) => e.top)), low = Math.min(...f.map((e) => e.low)), H = top - low + 0.3
      const S = f.map((e) => -e.x * ny + e.y * nx), s0 = Math.min(...S) - 0.6, s1 = Math.max(...S) + 0.6, front = Math.max(...f.map((e) => e.x * nx + e.y * ny))
      for (let k = 0; k < 3; k++) {
        const cols = Math.max(2, Math.ceil((s1 - s0) / 0.6)), rows = Math.max(8, Math.ceil(H / 0.7)), v = pos.length / 3
        for (let j = 0; j <= rows; j++) for (let i = 0; i <= cols; i++) {
          // (thrown outward, so it arches; the curtain bows a little in the middle and spreads at its foot)
          const h = j / rows, side = (i / cols) * 2 - 1, out = -1.3 + 1.3 * Math.min(1, h * 6) + (0.7 + 0.45 * k) * Math.sqrt(h) + (1 - side * side) * 0.5 + 0.12 * k
          const a = (s0 + s1) / 2 + side * ((s1 - s0) / 2) * (1 + 0.1 * h * h), o = front + out + Math.sqrt(h) * (0.26 * Math.sin(a * 2.8) + 0.16 * Math.sin(a * 6 + k))
          pos.push(o * nx - a * ny, top + 0.05 * k - h * H, -(o * ny + a * nx)); u.push(a, h * H, H, k)
          if (i < cols && j < rows) { const q = v + j * (cols + 1) + i; idx.push(q, q + cols + 1, q + 1, q + 1, q + cols + 1, q + cols + 2) }
        }
      }
    }
    const g = new THREE.BufferGeometry()
    g.setAttribute('position', new THREE.BufferAttribute(new Float32Array(pos), 3)); g.setAttribute('iU', new THREE.BufferAttribute(new Float32Array(u), 4)); g.setIndex(idx)
    g.computeBoundingBox(); g.computeBoundingSphere()
    const m = new THREE.Mesh(g, material(FALL_VS, FALL_FS, { uniforms: {}, side: THREE.DoubleSide }).main); m.frustumCulled = true; m.matrixAutoUpdate = false
    return m
  }
}
