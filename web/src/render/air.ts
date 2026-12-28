// What moves in the air over the island: five flocks of birds, the petals coming down in the blossom groves, fireflies in the
// dark. All of it is worked out in the vertex shader from the clock, so it costs three draws. Numbers: the original's VLSky.cpp,
// NS_RD_PetalFall and VLDayNight.cpp.
import * as THREE from 'three'
import type { GameMap } from '../core/map.ts'
import { GROVES } from './life.data.ts'
import { material } from './shade.ts'

/** the flocks: where they circle (the map's x, y, height) and how wide */
const FLOCKS = [[0, 0, 70, 60], [-30, 214, 90, 60], [-36, -238, 60, 60], [140, 250, 190, 50], [-200, -100, 50, 70]]
// iA: the middle of the circle (three's axes) and its radius; iB: flock, bird, part (0 body, -1 and 1 the wings)
const BIRD_VS = /* glsl */ `attribute vec4 iA; attribute vec3 iB; varying vec3 wP; varying float vL;
float h1(float n){ return fract(sin(n * 127.1 + 31.7) * 43758.5453); }
void main(){
  float f = iB.x, b = iB.y, T = uTime, h = h1(f + 1.), dir = h1(f + 7.) < .5 ? -1. : 1., R = iA.w, A = dir * T * 15. * (.8 + .4 * h) / R + 6.2832 * h;
  float Rr = R * (1. + .16 * sin(2. * A + f) + .08 * sin(3. * A + 2. * f));
  vec3 at = iA.xyz + vec3(cos(A) * Rr, 6. * sin(2. * A + 1.7 * f) + 3. * sin(.13 * T + f), -.8 * sin(A) * Rr);
  vec3 F = normalize(vec3(-sin(A), 0., -.8 * cos(A))) * dir, S = vec3(-F.z, 0., F.x);
  // a loose V behind the first, each wandering a little
  float row = floor((b + 1.) * .5), side = mod(b, 2.) < .5 ? -1. : 1.;
  at += -F * 4.2 * row + S * 3.6 * row * side + vec3(1.2 * sin(T * .5 + b * 2.1 + f), .8 * sin(T * .61 + b * 3.7), 1.5 * sin(T * .37 + b * 1.3 + f));
  // wings beat or glide
  float a = h1(f * 7. + b), be = h1(f * 3. + b + 11.), de = h1(f * 5. + b + 23.), mode = clamp(2. * sin(T * (.25 + .2 * a) + 6.2832 * be) + .9, 0., 1.);
  float ang = radians(sin(T * (2.6 + 1.2 * de) * 3.1416 + 6.2832 * a) * 38. * mode + 6.), span = 2.6, fw, lat, up;
  if (iB.z == 0.) { fw = position.x * .42 * span; lat = position.z * .12 * span; up = position.y * .09 * span; }
  else { float s = (position.z + .5) * .46 * span; fw = position.x * .2 * span; lat = iB.z * (.06 * span + cos(ang) * s); up = sin(ang) * s + position.y * .035 * span; }
  float bank = radians(22.) * dir, cb = cos(bank), sb = sin(bank);
  wP = at + F * fw + S * (lat * cb - up * sb) + vec3(0., 1., 0.) * (lat * sb + up * cb); vL = normal.y;
  gl_Position = projectionMatrix * viewMatrix * vec4(wP, 1.);
}`
// (dark against the sky, in the haze of their distance; the fog of war does not hide them)
const BIRD_FS = /* glsl */ `varying vec3 wP; varying float vL;
void main(){ vec3 c = vec3(.07, .068, .075) * (uSunCol * (.2 + .14 * vL) + uSky * .7); float d = distance(wP, cameraPosition), h = 1. - exp(-pow(d / uHazeFar, 2.)); gl_FragColor = vec4(film(mix(c, uHaze, h * .85)), 1.); }`

// a petal: iA = its grove's middle (three's axes) and its own number; iB = the grove's width, height, depth and how long it lives
const PETAL_VS = /* glsl */ `attribute vec4 iA; attribute vec4 iB; varying vec3 wP; varying vec3 vC; varying float vN;
float h1(float n){ return fract(sin(n * 91.3458) * 47453.5453); }
void main(){
  float life = iB.w, turn = uTime / life + h1(iA.w), u = fract(turn), id = iA.w + floor(turn) * 17.3, age = u * life;
  // born in the upper half, it falls half a metre a second, drifts, curls and spins; it comes and goes softly
  vec3 p = iA.xyz + vec3((h1(id + 1.) - .5) * iB.x, iB.y * (.5 + .5 * h1(id + 2.)), (h1(id + 3.) - .5) * iB.z);
  p.y -= age * (.42 + .16 * h1(id + 4.));
  p.xz += vec2(.35, .12) * age * (.5 + h1(id + 5.)) + .22 * vec2(sin(age * 1.7 + id), cos(age * 1.3 + id * 1.7));
  float near = 1. - smoothstep(95., 110., distance(p, cameraPosition)), k = smoothstep(0., .04, u) * (1. - smoothstep(.86, 1., u)) * near, s = (.05 + .03 * h1(id + 6.)) * k;
  float a = age * (2. + 3. * h1(id + 7.)) + id, b = age * 1.3 + id * 2.;
  vec3 X = vec3(cos(a), sin(b) * .6, sin(a)), Y = normalize(cross(X, vec3(sin(b), cos(b), .3))); X = normalize(X);
  wP = p + (X * position.x + Y * position.y) * s; vN = abs(normalize(cross(X, Y)).y);
  vC = h1(iA.w + 9.) < .75 ? vec3(.58, .2, .3) : vec3(.52, .46, .48);
  gl_Position = k > .001 ? projectionMatrix * viewMatrix * vec4(wP, 1.) : vec4(2., 2., 2., 1.);
}`
const PETAL_FS = /* glsl */ `varying vec3 wP; varying vec3 vC; varying float vN;
void main(){ gl_FragColor = finish(vC * 1.5 * (uSunCol * (.22 + .2 * vN) + uSky * .62), wP); }`

const POCKETS = 20, DOTS = 20
// a firefly: iA = pocket, its number in it; the pockets' places and how bright they are come as uniforms
const FLY_VS = /* glsl */ `attribute vec2 iA; uniform vec4 uPocket[${POCKETS}]; varying vec2 vU; varying float vA;
float h1(float n){ return fract(sin(n * 78.233) * 43758.5453); }
void main(){
  vec4 P = uPocket[int(iA.x)]; float id = iA.x * 31. + iA.y, T = uTime;
  float r = .4 + 2.4 * h1(id + 1.), a = 6.2832 * h1(id + 2.) + T * (.1 + .25 * h1(id + 3.)) * (h1(id + 4.) < .5 ? -1. : 1.);
  vec3 p = P.xyz + vec3(cos(a) * r, .15 + 2.05 * h1(id + 5.) + .3 * sin(T * (.4 + .5 * h1(id + 6.)) + id), sin(a) * r) + .25 * vec3(sin(T * 1.1 + id), 0., cos(T * .9 + id * 2.));
  float blink = smoothstep(.15, .8, sin(T * (1.1 + 1.6 * h1(id + 7.)) + 6.2832 * h1(id + 8.)));
  vA = P.w * blink; vU = position.xy * 2.;
  float d = distance(p, cameraPosition), s = max(.13, d * .0058);
  vec3 R = vec3(viewMatrix[0][0], viewMatrix[1][0], viewMatrix[2][0]), U = vec3(viewMatrix[0][1], viewMatrix[1][1], viewMatrix[2][1]);
  gl_Position = vA > .004 ? projectionMatrix * viewMatrix * vec4(p + (R * position.x + U * position.y) * s, 1.) : vec4(2., 2., 2., 1.);
}`
const FLY_FS = /* glsl */ `varying vec2 vU; varying float vA; void main(){ float d = length(vU), a = max(0., 1. - d); gl_FragColor = vec4(vec3(.72, 1., .3) * (a * a * a * 2.4 + smoothstep(.35, 0., d)) * vA, 1.); }`

interface Pocket { x: number; y: number; z: number; from: number; to: number; rest: number }

export class Air {
  private petals: THREE.Mesh | null = null
  private flies: THREE.Mesh
  private pockets: (Pocket | null)[] = Array.from({ length: POCKETS }, () => null)
  private places = Array.from({ length: POCKETS }, () => new THREE.Vector4())
  private map: GameMap
  private clock = 0
  private seek = 0
  constructor(scene: THREE.Object3D, map: GameMap) {
    this.map = map
    const mesh = (g: THREE.InstancedBufferGeometry, n: number, m: THREE.Material, order = 0) => { g.instanceCount = n; const q = new THREE.Mesh(g, m); q.frustumCulled = false; q.matrixAutoUpdate = false; q.renderOrder = order; scene.add(q); return q }
    const inst = (g: THREE.InstancedBufferGeometry, k: string, a: number[], n: number) => g.setAttribute(k, new THREE.InstancedBufferAttribute(new Float32Array(a), n))
    // ---- birds: 5 flocks of 6, a body and two wings each
    { const box = new THREE.BoxGeometry(1, 1, 1), g = new THREE.InstancedBufferGeometry(), A: number[] = [], B: number[] = []
      g.index = box.index; g.setAttribute('position', box.attributes.position); g.setAttribute('normal', box.attributes.normal)
      FLOCKS.forEach(([x, y, z, r], f) => { for (let b = 0; b < 6; b++) for (const part of [0, -1, 1]) { A.push(x, z, -y, r); B.push(f, b, part) } })
      inst(g, 'iA', A, 4); inst(g, 'iB', B, 3); mesh(g, A.length / 4, material(BIRD_VS, BIRD_FS, { side: THREE.DoubleSide }).main) }
    // ---- petals: as many as each grove keeps in the air (its rate x twelve seconds), 24 groves at most
    { const quad = new THREE.PlaneGeometry(1, 1), g = new THREE.InstancedBufferGeometry(), A: number[] = [], B: number[] = []
      g.index = quad.index; g.setAttribute('position', quad.attributes.position)
      let id = 0
      for (let i = 0; i < Math.min(24 * 7, GROVES.length); i += 7) { const [x, y, z, rate, w, d, h] = GROVES.slice(i, i + 7); for (let k = 0; k < Math.round(rate * 12); k++) { A.push(x, z, -y, ++id); B.push(w, h, d, 10 + 4 * ((id * 0.6180339) % 1)) } }
      if (id) { inst(g, 'iA', A, 4); inst(g, 'iB', B, 4); this.petals = mesh(g, id, material(PETAL_VS, PETAL_FS, { side: THREE.DoubleSide }).main) } }
    // ---- fireflies
    { const quad = new THREE.PlaneGeometry(1, 1), g = new THREE.InstancedBufferGeometry(), A: number[] = []
      g.index = quad.index; g.setAttribute('position', quad.attributes.position)
      for (let p = 0; p < POCKETS; p++) for (let d = 0; d < DOTS; d++) A.push(p, d)
      inst(g, 'iA', A, 2)
      this.flies = mesh(g, POCKETS * DOTS, material(FLY_VS, FLY_FS, { uniforms: { uPocket: { value: this.places } }, transparent: true, depthWrite: false, blending: THREE.AdditiveBlending }).main, 33); this.flies.visible = false }
  }
  fresh() { this.pockets.fill(null); this.flies.visible = false }

  /** `focus`: where the view meets the ground; `dark`: 1 when the night is whole */
  update(dt: number, focus: THREE.Vector3, eye: THREE.Vector3, dark: number) {
    this.clock += dt
    const now = this.clock, m = this.map, P = this.pockets
    if (this.petals) { let near = false; for (let i = 0; i < GROVES.length && !near; i += 7) near = Math.hypot(GROVES[i] - eye.x, -GROVES[i + 1] - eye.z) < 110 + GROVES[i + 4]; this.petals.visible = near }
    // fireflies only when it is quite dark: pockets of them glow 22 to 48 s, then rest
    if (dark <= 0.97) { if (this.flies.visible) { P.fill(null); this.flies.visible = false } return }
    for (let i = 0; i < POCKETS; i++) { const p = P[i]; if (p && (now > p.rest || Math.hypot(p.x - eye.x, p.z - eye.z) > 170)) P[i] = null }
    if ((this.seek -= dt) < 0) {
      this.seek = 0.5
      for (let t = 0; t < 8; t++) {
        const free = P.indexOf(null); if (free < 0) break
        const a = Math.random() * 6.283, r = 3 + Math.random() * 52, x = focus.x + Math.cos(a) * r, z = focus.z + Math.sin(a) * r, y = m.stand(x, -z)
        if (m.water(x, -z) > y - 0.05 || Math.hypot(x - eye.x, z - eye.z) > 140) continue
        // (not on a steep place: the ground's normal at least 0.7 up)
        if (Math.hypot(m.stand(x + 1, -z) - m.stand(x - 1, -z), m.stand(x, -z + 1) - m.stand(x, -z - 1)) > 2.04) continue
        if (P.some((p) => p && Math.hypot(p.x - x, p.z - z) < 13)) continue
        const from = now + 1 + Math.random() * 12, to = from + 22 + Math.random() * 26
        P[free] = { x, y: y + 1.15, z, from, to, rest: to + 6 + Math.random() * 14 }
      }
    }
    let any = false
    for (let i = 0; i < POCKETS; i++) {
      const p = P[i], k = p ? Math.min(1, Math.max(0, (now - p.from) / 2.5), Math.max(0, (p.to - now) / 2.5)) : 0
      if (p) this.places[i].set(p.x, p.y, p.z, k); else this.places[i].w = 0
      any ||= k > 0
    }
    this.flies.visible = any
  }
}
