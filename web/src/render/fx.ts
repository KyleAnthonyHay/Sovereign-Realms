// Dust, sparks, smoke, arrows, stones and the bright arc of a blade. Few and quiet.
import { ME } from '../core/me.ts'
import * as THREE from 'three'
import type { World } from '../sim/world.ts'
import { Coals, PIECES } from './coals.ts'
import { Batches, type Models } from './models.ts'
import { material } from './shade.ts'
import { Streaks, Trails } from './streaks.ts'

const MAX = 1400
/** a longbow's arrow against a bow's */
const LONG = 1.2
/** the arrow's model points this much upwards by itself */
const LIE = 0.434
const VS = /* glsl */ `
attribute vec3 position2; attribute vec4 iP; attribute vec4 iQ; attribute vec4 iC;
varying vec2 vU; varying vec4 vC; varying vec3 wP; varying float vK;
void main(){
  vU = position.xy * 2.; vC = iC; vK = iQ.y; float a = iQ.x, c = cos(a), s = sin(a);
  vec2 q = position.xy * iP.w; q = vec2(q.x * c - q.y * s, q.x * s + q.y * c);
  vec3 r = vec3(viewMatrix[0][0], viewMatrix[1][0], viewMatrix[2][0]), u = vec3(viewMatrix[0][1], viewMatrix[1][1], viewMatrix[2][1]);
  wP = iP.xyz + r * q.x + u * q.y; gl_Position = projectionMatrix * viewMatrix * vec4(wP, 1.);
}`
const FS = /* glsl */ `
varying vec2 vU; varying vec4 vC; varying vec3 wP; varying float vK;
void main(){
  float a = vC.a, d = length(vU); vec3 c = vC.rgb;
  if (vK < .5) { if (max(abs(vU.x), abs(vU.y)) > .98) discard; c *= uSunCol * .32 + uSky * .5; }                                           // a chip
  else if (vK < 1.5) { float n = texture2D(uNoise, vU * .16 + wP.xz * .02 + uTime * .02).g; a *= smoothstep(1., .25, d + (n - .5) * .9); c *= uSunCol * .3 + uSky * .62; }     // smoke, dust, mist
  else if (vK < 2.5) { a *= smoothstep(1., .0, d); a *= a; }
  else {
    float h = vU.y * .5 + .5;
    float flame = texture2D(uNoise, vec2(vU.x*.09 + wP.x*.2, h*.18 - uTime*.45)).g;
    float radius = length(vec2(vU.x*(1.25+h) + (flame-.5)*h*.65, vU.y));
    float heat = 1. - smoothstep(.0,1.,radius + (flame-.5)*.36);
    c = mix(vec3(1.,.16,.018), vec3(1.,.87,.34), heat);
    a *= heat;
  }
  if (a < .01) discard;
  vec4 f = finish(c, wP); gl_FragColor = vec4(vK > 1.5 ? c : f.rgb, a);
}`
const ARC_VS = /* glsl */ `attribute vec4 iA; attribute vec4 iB; varying vec2 vU; varying float vL; varying float vG;
void main(){ vU = uv; vL = iB.x; vG = iB.y; float a = (uv.x - .5) * 2.5 + .1, r = mix(.86, 1., uv.y) * iB.z; vec3 p = vec3(sin(a) * r, .15 - (uv.x - .5) * 1.1, cos(a) * r);
  float c = cos(iA.w), s = sin(iA.w); gl_Position = projectionMatrix * viewMatrix * vec4(vec3(p.x * c + p.z * s, p.y, -p.x * s + p.z * c) + iA.xyz, 1.); }`
const ARC_FS = /* glsl */ `varying vec2 vU; varying float vL; varying float vG;
void main(){ float head = 1.12 - vL * 1.34, t = smoothstep(head - .54, head, 1. - vU.x) * (1. - smoothstep(head, head + .08, 1. - vU.x)); float e = smoothstep(0., .5, vU.y) * smoothstep(1., .82, vU.y);
  float a = t * e * (1. - vL) * vG; if (a < .004) discard; gl_FragColor = vec4(2.1, 1.68, .89, a); }`

interface P { x: number; y: number; z: number; vx: number; vy: number; vz: number; s: number; ds: number; a: number; r: number; dr: number; t: number; T: number; c: [number, number, number]; k: number; g: number }

const PALE: [number, number, number] = [0.97, 0.96, 0.93]
export class Fx {
  private ps: P[] = []
  private geo: THREE.InstancedBufferGeometry
  private light: THREE.InstancedBufferGeometry
  private geoMesh: THREE.Mesh
  private lightMesh: THREE.Mesh
  private geoAt: [THREE.InstancedBufferAttribute, THREE.InstancedBufferAttribute, THREE.InstancedBufferAttribute]
  private lightAt: [THREE.InstancedBufferAttribute, THREE.InstancedBufferAttribute, THREE.InstancedBufferAttribute]
  private shots: Batches
  readonly streaks: Streaks
  private _p3 = [0, 0, 0]; private _d3 = [0, 0, 0]
  private stuck: { x: number; y: number; z: number; yaw: number; pitch: number; team: number; t: number; k: number; ride?: (o: number[]) => void }[] = []; private _o = [0, 0, 0, 0, 0, 0]
  private _from = new THREE.Vector3()
  private hadShots = false
  private arcs: { x: number; y: number; z: number; yaw: number; t: number; gold: number; r: number }[] = []
  private arc: THREE.InstancedBufferGeometry
  private arcMesh: THREE.Mesh
  private arcA: THREE.InstancedBufferAttribute
  private arcB: THREE.InstancedBufferAttribute
  amount = 1
  /** what glows in burning shot, and its pieces */
  readonly coals: Coals
  constructor(models: Models, scene: THREE.Scene) {
    this.coals = new Coals(scene); this.shots = new Batches(models, scene); this.streaks = new Streaks(scene); this.trails = new Trails(scene)
    const make = (blend: THREE.Blending) => {
      const g = new THREE.InstancedBufferGeometry(); g.setAttribute('position', new THREE.BufferAttribute(new Float32Array([-0.5, -0.5, 0, 0.5, -0.5, 0, 0.5, 0.5, 0, -0.5, 0.5, 0]), 3)); g.setIndex([0, 1, 2, 0, 2, 3])
      const iP = new THREE.InstancedBufferAttribute(new Float32Array(MAX * 4), 4).setUsage(THREE.DynamicDrawUsage)
      const iQ = new THREE.InstancedBufferAttribute(new Float32Array(MAX * 4), 4).setUsage(THREE.DynamicDrawUsage)
      const iC = new THREE.InstancedBufferAttribute(new Float32Array(MAX * 4), 4).setUsage(THREE.DynamicDrawUsage)
      g.setAttribute('iP', iP); g.setAttribute('iQ', iQ); g.setAttribute('iC', iC); g.instanceCount = 0
      const m = new THREE.Mesh(g, material(VS.replace('attribute vec3 position2; ', ''), FS, { transparent: true, depthWrite: false, blending: blend }).main); m.frustumCulled = false; m.visible = false; m.renderOrder = blend === THREE.AdditiveBlending ? 31 : 30; scene.add(m)
      return { g, m, at: [iP, iQ, iC] as [THREE.InstancedBufferAttribute, THREE.InstancedBufferAttribute, THREE.InstancedBufferAttribute] }
    }
    const nrm = make(THREE.NormalBlending), add = make(THREE.AdditiveBlending)
    this.geo = nrm.g; this.geoMesh = nrm.m; this.geoAt = nrm.at
    this.light = add.g; this.lightMesh = add.m; this.lightAt = add.at
    const a = new THREE.PlaneGeometry(1, 1, 14, 1); this.arc = new THREE.InstancedBufferGeometry(); this.arc.index = a.index; this.arc.setAttribute('position', a.attributes.position); this.arc.setAttribute('uv', a.attributes.uv)
    this.arcA = new THREE.InstancedBufferAttribute(new Float32Array(96 * 4), 4).setUsage(THREE.DynamicDrawUsage)
    this.arcB = new THREE.InstancedBufferAttribute(new Float32Array(96 * 4), 4).setUsage(THREE.DynamicDrawUsage)
    this.arc.setAttribute('iA', this.arcA); this.arc.setAttribute('iB', this.arcB); this.arc.instanceCount = 0
    this.arcMesh = new THREE.Mesh(this.arc, material(ARC_VS, ARC_FS, { transparent: true, depthWrite: false, side: THREE.DoubleSide, blending: THREE.AdditiveBlending }).main); this.arcMesh.frustumCulled = false; this.arcMesh.visible = false; this.arcMesh.renderOrder = 32; scene.add(this.arcMesh)
  }
  private p(x: number, y: number, z: number, o: Partial<P>) { if (this.ps.length < MAX - 10) this.ps.push({ x, y, z, vx: 0, vy: 0, vz: 0, s: 0.2, ds: 0, a: 1, r: Math.random() * 6, dr: 0, t: 0, T: 1, c: [1, 1, 1], k: 0, g: 0, ...o }) }
  private r(a: number) { return (Math.random() - 0.5) * 2 * a }

  chips(x: number, y: number, z: number, n: number, c: [number, number, number], v = 2.4, s = 0.1) { for (let i = 0; i < n * this.amount; i++) this.p(x, y, z, { vx: this.r(v), vy: 1 + Math.random() * v, vz: this.r(v), s: s * (0.6 + Math.random() * 0.8), c: [c[0] * (0.8 + Math.random() * 0.4), c[1], c[2]], T: 0.5 + Math.random() * 0.4, g: 11, dr: this.r(8) }) }
  dust(x: number, y: number, z: number, n: number, s = 0.8, c: [number, number, number] = [0.72, 0.62, 0.46], a = 0.35, spread = 0.7) { for (let i = 0; i < n * this.amount; i++) this.p(x + this.r(spread), y + Math.random() * 0.3, z + this.r(spread), { vx: this.r(0.7), vy: 0.35 + Math.random() * 0.5, vz: this.r(0.7), s: s * (0.6 + Math.random() * 0.7), ds: s * 1.1, a, c, k: 1, T: 0.8 + Math.random() * 0.9, dr: this.r(0.5) }) }
  /** the white puffs of a running foot: n of them, thrown along (bx, bz) */
  puffs(x: number, y: number, z: number, bx: number, bz: number, n: number, k: number, c: [number, number, number] = PALE) {
    for (let i = 0; i < n; i++) { const T = 0.55 * (0.75 + Math.random() * 0.5), d = 0.7 * (0.5 + Math.random()), s = 0.16 * k * (0.7 + 0.6 * Math.random()); this.p(x + this.r(0.07 * k), y + 0.05 + Math.random() * 0.05, z + this.r(0.07 * k), { vx: bx * d + this.r(0.3 * k), vz: bz * d + this.r(0.3 * k), vy: 0.55 * (0.5 + Math.random()), s, ds: s * 0.7 / T, c, k: 1, T, a: 0.5, dr: this.r(0.5) }) }
  }
  glow(x: number, y: number, z: number, s: number, c: [number, number, number], T = 0.15, a = 0.8) { this.p(x, y, z, { s, ds: s * 1.5, c, k: 2, T, a }) }
  /** the wake of the king's blade (no other sword leaves one): faint, and fainter through his own eyes */
  swing(x: number, y: number, z: number, yaw: number, first: boolean) { if (this.arcs.length < 90) this.arcs.push({ x, y, z, yaw, t: 0, gold: first ? 0.09 : 0.17, r: 1.9 }) }
  /** smoke off a hurt roof */
  plume(x: number, y: number, z: number, k: number) { this.p(x + this.r(0.3 * k), y, z + this.r(0.3 * k), { vy: 1.7 + Math.random() * 0.6, vx: 0.45 + this.r(0.2), vz: this.r(0.2), s: 1.05 * k, ds: 0.62 * k, c: [0.17, 0.165, 0.165], k: 1, T: 4.2 + Math.random() * 1.8, a: 0.55, dr: this.r(0.4) }) }
  ember(x: number, y: number, z: number) { this.p(x + this.r(0.5), y, z + this.r(0.5), { vy: 1.2 + Math.random() * 1.6, vx: 0.4 + this.r(0.5), vz: this.r(0.5), s: 0.11, ds: -0.02, c: [1, 0.55, 0.18], k: 2, T: 1.2 + Math.random(), a: 0.9 }) }
  /** dust going outwards over the ground */
  ring(x: number, y: number, z: number, n: number, v: number, c: [number, number, number], s = 1.1, a = 0.3, T = 0.55) { for (let i = 0; i < n; i++) { const q = (i / n) * 6.283; this.p(x, y, z, { vx: Math.cos(q) * v, vz: Math.sin(q) * v, vy: 0.2, s, ds: s * 1.45, a, c, k: 1, T }) } }
  /** a burning stone bursts */
  fireball(x: number, y: number, z: number, big = 1) {
    this.glow(x, y + 0.4 * big, z, 5.5 * big, [1, 0.62, 0.25], 0.3, 0.8)
    for (let i = 0; i < 16 * this.amount; i++) this.p(x + this.r(0.6 * big), y + Math.random() * 0.6 * big, z + this.r(0.6 * big), { vx: this.r(2.2 * big), vy: (1.5 + Math.random() * 3.5) * Math.sqrt(big), vz: this.r(2.2 * big), s: 1.7 * big, ds: -1.1 * big, r: this.r(0.2), c: [1, 0.5, 0.12], k: 3, T: 0.5 + Math.random() * 0.6, a: 0.95 })
    for (let i = 0; i < 6; i++) this.p(x + this.r(0.8 * big), y + 0.8 * big, z + this.r(0.8 * big), { vy: 1.6 + Math.random(), vx: 0.4 + this.r(0.5), vz: this.r(0.5), s: 1.2 * Math.min(2, big), ds: 1.3, c: [0.17, 0.16, 0.16], k: 1, T: 2.2 + Math.random(), a: 0.34, dr: this.r(0.4) })
  }
  /** a slow bank of dust that hangs */
  cloud(x: number, y: number, z: number, s: number, T: number, a: number, c: [number, number, number], spread: number) { this.p(x + this.r(spread), y, z + this.r(spread), { vx: this.r(0.45), vy: 0.2 + Math.random() * 0.3, vz: this.r(0.45), s, ds: s * 0.1, a, c, k: 1, T, dr: this.r(0.12) }) }

  boom(x: number, y: number, z: number) {
    this.chips(x, y + 0.4, z, 26, [0.5, 0.42, 0.32], 6.5, 0.24); this.dust(x, y + 0.3, z, 16, 2.4, [0.62, 0.55, 0.44], 0.5, 2.2); this.glow(x, y + 0.7, z, 3.6, [1, 0.72, 0.36], 0.16, 0.6)
    for (let i = 0; i < 14; i++) { const a = (i / 14) * 6.28; this.p(x, y + 0.25, z, { vx: Math.cos(a) * 6.5, vz: Math.sin(a) * 6.5, vy: 0.2, s: 1.1, ds: 1.6, a: 0.3, c: [0.7, 0.62, 0.5], k: 1, T: 0.55 }) }
  }
  clear() { this.ps.length = this.arcs.length = this.stuck.length = 0; this.streaks.clear(); this.trails.clear(); this.geoMesh.visible = this.lightMesh.visible = this.arcMesh.visible = false; this.shots.clear(); this.shots.done(); this.hadShots = false }
  /** an arrow that missed stands in the ground for two seconds (map axes: where its point went in, and its way) */
  /** an arrow stays where it struck; `ride`: what it sticks in rocks (a practice dummy), and it goes with it */
  stick(x: number, y: number, z: number, yaw: number, pitch: number, team: number, ride?: (o: number[]) => void, long = false) { if (this.stuck.length > 119) this.stuck.shift(); this.stuck.push({ x, y, z, yaw, pitch, team, t: 0, k: long ? LONG : 1, ride }) }
  collapse(x: number, y: number, z: number, big: number) { for (let i = 0; i < 5; i++) this.chips(x + this.r(big), y + 1 + Math.random() * 5, z + this.r(big), 10, i & 1 ? [0.5, 0.36, 0.22] : [0.55, 0.53, 0.48], 5, 0.34); this.dust(x, y + 0.5, z, 26, 4.4, [0.66, 0.6, 0.5], 0.5, big); }
  /** what burns on a hurt building: small flames and a thread of smoke */
  fire(x: number, y: number, z: number, s: number, dt: number) {
    if (Math.random() < dt * 19 * this.amount) this.p(x + this.r(0.22 * s), y + Math.random() * 0.3, z + this.r(0.22 * s), { vy: 1.5 + Math.random() * 1.1, s: 1.15 * s, ds: -0.85 * s, r: this.r(.15), c: [1, 0.42 + Math.random() * 0.28, 0.1], k: 3, T: 0.45 + Math.random() * 0.35, a: 0.94, vx: this.r(0.25), vz: this.r(0.25) })
    if (Math.random() < dt * 7) this.p(x, y + 1.2, z, { vy: 1.8, vx: 0.5, s: 0.9 * s, ds: 1.5 * s, c: [0.2, 0.19, 0.19], k: 1, T: 2.6, a: 0.3, dr: this.r(0.4) })
  }
  mist(f: number[], dt: number) { const n = f[3] * 2.4 * dt * this.amount; for (let i = 0; i < Math.floor(n) || Math.random() < n - i; i++) this.p(f[0] + this.r(f[3] * 0.5), f[1] + 0.3, f[2] + 1.6 + this.r(0.9), { vy: 0.9 + Math.random() * 1.3, vx: this.r(0.7), vz: this.r(0.7) + 0.4, s: 1.8, ds: 2.6, c: [0.95, 0.98, 1], k: 1, T: 1.2 + Math.random(), a: 0.31, dr: this.r(0.3) }) }
  /** white water on the sea's face (map axes, with the way it drifts) */
  foam(x: number, y: number, vx: number, vy: number, s: number, a: number) { this.p(x + this.r(0.25), 0.12, -y + this.r(0.25), { vx, vz: -vy, s, ds: s * 0.55, c: [1.15, 1.2, 1.22], k: 1, T: 2 + Math.random() * 1.6, a, dr: this.r(0.3) }) }
  /** a thread of mist off a wing's tip */
  wisp(x: number, y: number, z: number) { this.p(x, y, z, { s: 0.16, ds: 0.5, c: [1.1, 1.14, 1.2], k: 1, T: 0.7, a: 0.2 }) }
  /** told of every splash: the water's own rings and ripples (src/render/seafx.ts) */
  wet: ((x: number, y: number, z: number, k: number) => void) | null = null
  /** a veil of fine spray */
  spray(x: number, y: number, z: number, k: number) { for (let i = 0; i < 6 * this.amount; i++) this.p(x + this.r(0.5), y, z + this.r(0.5), { vx: this.r(1), vz: this.r(1), vy: 1.6 + Math.random() * 1.6, s: 0.5 * k, ds: 0.9, c: [0.95, 0.98, 1], k: 1, T: 0.6 + Math.random() * 0.4, a: 0.26, g: 5 }) }
  /** drops thrown up from the water, with the way they carry */
  drops(x: number, y: number, z: number, n: number, v: number, vx: number, vz: number) { for (let i = 0; i < n * this.amount; i++) this.p(x + this.r(0.12), y, z + this.r(0.12), { vx: vx + this.r(v * 0.55), vz: vz + this.r(v * 0.55), vy: v * (0.7 + Math.random() * 0.8), s: 0.035 + Math.random() * 0.035, c: [1.5, 1.75, 1.9], T: 0.4 + Math.random() * 0.25, g: 9.8, a: 0.8 }) }
  /** a gun speaks: a flash and a roll of powder smoke, away from the side */
  cannon(x: number, y: number, z: number, yaw: number) {
    const c = Math.cos(yaw), q = -Math.sin(yaw)
    this.glow(x + c * 0.5, y, z + q * 0.5, 0.9, [1, 0.74, 0.34], 0.1, 0.9)
    for (let i = 0; i < 7 * this.amount; i++) { const v = 1.5 + Math.random() * 4.5; this.p(x + c * 0.4, y + this.r(0.1), z + q * 0.4, { vx: c * v + this.r(0.5), vz: q * v + this.r(0.5), vy: 0.3 + Math.random() * 0.5, s: 0.45, ds: 1.1, c: [0.78, 0.77, 0.75], k: 1, T: 1 + Math.random() * 1.1, a: 0.3, dr: this.r(0.4) }) }
  }
  /** a ball in the sea: a white column and its ring */
  splash(x: number, y: number, z: number, k = 1) {
    this.wet?.(x, y, z, k)
    for (let i = 0; i < 11 * this.amount * k; i++) this.p(x + this.r(0.25), y + 0.1, z + this.r(0.25), { vx: this.r(1.1), vz: this.r(1.1), vy: 3.5 + Math.random() * 4.5, s: 0.4 * k, ds: 0.7, c: [0.95, 0.98, 1], k: 1, T: 0.55 + Math.random() * 0.45, a: 0.5, g: 9 })
  }
  smoke(x: number, y: number, z: number) { this.p(x, y, z, { vy: 0.9, vx: 0.35, s: 0.45, ds: 0.62, c: [0.72, 0.72, 0.75], k: 1, T: 5, a: 0.2, dr: this.r(0.3) }) }
  petal(x: number, y: number, z: number) { this.p(x, y, z, { vx: 0.6 + this.r(0.5), vy: -0.55, vz: this.r(0.5), s: 0.1, c: [1, 0.66, 0.78], k: 0, T: 6, dr: this.r(3) }) }

  private mine = new Map<number, THREE.Vector3>()
  /** the ribbons off a wing's tip or a paw */
  trails: Trails
  /** `bow`: through whose eyes this is, and where his bow is: his arrows are seen to leave it */
  update(world: World, k: number, dt: number, bow: { id: number; at: THREE.Vector3 } | null = null) {
    if (this.ps.length || this.geoMesh.visible || this.lightMesh.visible) {
      let put0 = 0, put1 = 0
      const p0 = this.geoAt[0].array as Float32Array, q0 = this.geoAt[1].array as Float32Array, c0 = this.geoAt[2].array as Float32Array
      const p1 = this.lightAt[0].array as Float32Array, q1 = this.lightAt[1].array as Float32Array, c1 = this.lightAt[2].array as Float32Array
      for (let i = this.ps.length - 1; i >= 0; i--) {
        const p = this.ps[i]
        p.t += dt
        if (p.t >= p.T) { this.ps[i] = this.ps[this.ps.length - 1]; this.ps.pop(); continue }
        p.vy -= p.g * dt; p.x += p.vx * dt; p.y += p.vy * dt; p.z += p.vz * dt; p.r += p.dr * dt; p.s = Math.max(0.01, p.s + p.ds * dt)
        if (p.g && p.vy < 0 && p.y < world.map.stand(p.x, -p.z)) { p.g = 0; p.y = world.map.stand(p.x, -p.z); p.vx = p.vz = 0; p.vy = 0; p.dr = 0 }
        const f = p.t / p.T, a = p.a * (p.k === 0 ? Math.min(1, (1 - f) * 4) : Math.min(1, f * 6) * (1 - f))
        if (p.k === 2) {
          const o = put1++ * 4
          p1[o] = p.x; p1[o + 1] = p.y; p1[o + 2] = p.z; p1[o + 3] = p.s; q1[o] = p.r; q1[o + 1] = p.k; c1[o] = p.c[0]; c1[o + 1] = p.c[1]; c1[o + 2] = p.c[2]; c1[o + 3] = p.a * (1 - f)
        } else {
          const o = put0++ * 4
          p0[o] = p.x; p0[o + 1] = p.y; p0[o + 2] = p.z; p0[o + 3] = p.s; q0[o] = p.r; q0[o + 1] = p.k; c0[o] = p.c[0]; c0[o + 1] = p.c[1]; c0[o + 2] = p.c[2]; c0[o + 3] = a
        }
      }
      this.geo.instanceCount = put0; this.geoMesh.visible = put0 > 0
      if (put0) for (const a of this.geoAt) { a.clearUpdateRanges(); a.addUpdateRange(0, put0 * 4); a.needsUpdate = true }
      this.light.instanceCount = put1; this.lightMesh.visible = put1 > 0
      if (put1) for (const a of this.lightAt) { a.clearUpdateRanges(); a.addUpdateRange(0, put1 * 4); a.needsUpdate = true }
    }
    // arrows and stones in the air
    if (world.shots.length || this.hadShots || this.stuck.length) {
      this.shots.clear()
      if (this.mine.size) for (const id of this.mine.keys()) if (!world.shots.some((s) => s.id === id)) this.mine.delete(id)
      for (const s of world.shots) {
        // (an arrow that meets nobody at its mark flies on)
        const t = Math.min(s.free ? 99 : s.kind === 'arrow' ? 9 : 1, (s.t - (1 - k) * 0.05) / s.T); if (t < 0) continue
        let x = s.x0 + (s.x1 - s.x0) * t, y = s.y0 + (s.y1 - s.y0) * t, z = s.z0 + (s.z1 - s.z0) * t + 4 * s.arc * t * (1 - t)
        if (bow && s.from === bow.id && !this.mine.has(s.id) && s.t < 0.11) this.mine.set(s.id, bow.at.clone().sub(this._from.set(x, z, -y)))
        const off = this.mine.get(s.id); if (off) { const f = Math.max(0, 1 - t); x += off.x * f; z += off.y * f; y -= off.z * f }
        const dark = !world.sight[ME.team][world.seeCell(x, y)]
        if (s.kind === 'arrow') this.streaks.fly(s, t * s.T, dark, off ?? null)
        if (dark) continue
        const yaw = Math.atan2(s.x1 - s.x0, -(s.y1 - s.y0))
        if (s.kind === 'arrow') {
          const pitch = Math.atan2(s.z1 - s.z0 + 4 * s.arc * (1 - 2 * t), Math.hypot(s.x1 - s.x0, s.y1 - s.y0))
          this.shots.get('P_Arrow', 0).add(x, z, -y, yaw, 1.9 * (world.unit(s.from)?.kind === 'longbowman' ? LONG : 1), s.team === ME.team ? 0 : 1, 1, pitch - LIE)
        } else if (s.kind === 'ball') this.shots.get('P_Ball', 0).add(x, z, -y, yaw, 1, 2, 1, 0)
        else { const big = world.building(s.from) ? 3 : 1, q = Math.sqrt(big); this.coals.put(PIECES, x, z, -y, big > 1 ? 1.74 : 0.55, 0, Math.sin(yaw / 2 + t * 2.5), 0, Math.cos(yaw / 2 + t * 2.5)); this.shots.get('P_Stone', 0).add(x, z, -y, yaw + t * 5, big > 1 ? 2.77 : 0.875, s.team === ME.team ? 0 : 1, 1, 0); if (Math.random() < dt * 34 * this.amount) this.p(x + this.r(0.12 * big), z + this.r(0.12 * big), -y + this.r(0.12 * big), { s: 0.8 * q, ds: -0.9 * q, vy: 0.7, r: this.r(0.3), c: [1, 0.5, 0.12], k: 3, T: 0.3 + Math.random() * 0.25, a: 0.9 }); if (Math.random() < dt * 20 * this.amount) this.p(x, z, -y, { s: 0.45 * q, ds: 0.9, vy: 0.5, c: [0.2, 0.19, 0.18], k: 1, T: 1.1 + Math.random() * 0.7, a: 0.3, dr: this.r(0.4) }) }
      }
      for (let i = this.stuck.length - 1; i >= 0; i--) {
        const a = this.stuck[i]; a.t += dt
        if (a.t >= 2) { this.stuck.splice(i, 1); continue }
        if (!world.sight[ME.team][world.seeCell(a.x, a.y)]) continue
        // (its point a hand deep; in the last half second it shrinks away into it: VLArrow.cpp SetFade)
        const size = a.k * Math.min(1, (2 - a.t) * 2), back = 0.855 * size - 0.09, c = Math.cos(a.pitch) * back
        if (a.ride) {
          // (turned with the dummy about its foot: the point where it struck, and the way the shaft lies)
          const o = this._o; a.ride(o)
          const cp = Math.cos(a.pitch), ux = o[4], uz = -o[3], cs = Math.cos(o[5]), sn = Math.sin(o[5])
          const turn = (x: number, y: number, z: number, at: number[]) => { const d = (ux * x + uz * z) * (1 - cs); at[0] = x * cs + (-uz * y) * sn + ux * d; at[1] = y * cs + (uz * x - ux * z) * sn; at[2] = z * cs + (ux * y) * sn + uz * d }
          const P = this._p3, D = this._d3
          turn(a.x - o[0], a.z - o[1], -a.y - o[2], P); turn(Math.cos(a.yaw) * cp, Math.sin(a.pitch), -Math.sin(a.yaw) * cp, D)
          const yaw = Math.atan2(-D[2], D[0]), pitch = Math.asin(Math.max(-1, Math.min(1, D[1])))
          this.shots.get('P_Arrow', 0).add(o[0] + P[0] - D[0] * back, o[1] + P[1] - D[1] * back, o[2] + P[2] - D[2] * back, yaw + Math.PI / 2, 1.9 * size, a.team === ME.team ? 0 : 1, 1, pitch - LIE)
          continue
        }
        this.shots.get('P_Arrow', 0).add(a.x - Math.cos(a.yaw) * c, a.z - Math.sin(a.pitch) * back, -(a.y - Math.sin(a.yaw) * c), a.yaw + Math.PI / 2, 1.9 * size, a.team === ME.team ? 0 : 1, 1, a.pitch - LIE)
      }
      this.shots.done()
      this.hadShots = world.shots.length > 0 || this.stuck.length > 0
    }
    this.coals.done()
    this.streaks.update(dt)
    if (this.arcs.length || this.arcMesh.visible) {
      let n = 0
      const A = this.arcA, B = this.arcB
      for (let i = this.arcs.length - 1; i >= 0; i--) { const a = this.arcs[i]; a.t += dt / 0.24; if (a.t >= 1) { this.arcs.splice(i, 1); continue } A.setXYZW(n, a.x, a.y, a.z, a.yaw); B.setXYZW(n++, a.t, a.gold, a.r, 0) }
      this.arc.instanceCount = n; this.arcMesh.visible = n > 0
      if (n) { A.clearUpdateRanges(); A.addUpdateRange(0, n * 4); A.needsUpdate = true; B.clearUpdateRanges(); B.addUpdateRange(0, n * 4); B.needsUpdate = true }
    }
  }
}
