// Draws a battle: owns the renderer and everything in the scene.
import { ME } from '../core/me.ts'
import * as THREE from 'three'
import type { Assets } from '../core/assets.ts'
import type { Eye } from '../input/camera.ts'
import { BUILDINGS } from '../core/rules.ts'
import type { World } from '../sim/world.ts'
import { Fx } from './fx.ts'
import { Batches } from './models.ts'
import type { Marks } from './marks.ts'
import { Rocks } from './rocks.ts'
import { Scenery } from './scenery.ts'
import { G, material, noiseTexture, setSoft } from './shade.ts'
import { Shadows } from './shadow.ts'
import { Terrain } from './terrain.ts'
import { Troops } from './troops.ts'
import { Water } from './water.ts'

export type Quality = 'low' | 'medium' | 'high'
const Q: Record<Quality, { px: number; a: number; b: number; soft: boolean; near: number; detail: number; fx: number }> = {
  low: { px: 0.8, a: 1024, b: 512, soft: false, near: 34, detail: 0.6, fx: 0.4 },
  medium: { px: 1, a: 2048, b: 1024, soft: true, near: 62, detail: 0.85, fx: 0.8 },
  high: { px: 1.5, a: 4096, b: 2048, soft: true, near: 95, detail: 1.15, fx: 1 },
}
const SKY_VS = /* glsl */ `varying vec3 vD; void main(){ vD = position; vec4 p = projectionMatrix * vec4(mat3(viewMatrix) * position, 1.); gl_Position = p.xyww; }`
const SKY_FS = /* glsl */ `varying vec3 vD;
void main(){ vec3 d = normalize(vD); float h = max(d.y, 0.); vec3 c = mix(uHaze, vec3(.16, .38, .74), smoothstep(0., .55, h)); float s = max(dot(d, uSun), 0.);
  c += uSunCol * (.05 * pow(s, 8.) + .9 * smoothstep(.9992, .9996, s));
  vec2 q = floor(d.xz / (d.y + .18) * 26.) / 26.; float n = texture2D(uNoise, q * .16 + uTime * .0012).r * .7 + texture2D(uNoise, q * .5 + uTime * .002).g * .3; float k = smoothstep(.55, .72, n) * smoothstep(.02, .2, h);
  c = mix(c, vec3(.95, .97, 1.02), k * .75); gl_FragColor = vec4(film(c), 1.); }`

export class View {
  readonly gl: THREE.WebGLRenderer
  readonly scene = new THREE.Scene()
  readonly shadows: Shadows
  readonly terrain: Terrain
  readonly scenery: Scenery
  readonly rocks: Rocks
  readonly troops: Troops
  private fixed: Batches
  readonly water: Water
  readonly fx: Fx
  quality: Quality
  private sight: THREE.DataTexture
  private sightPx: Uint8Array
  private smooth: Float32Array
  private fr = new THREE.Frustum()
  private chimneys = 0
  hidden = 0
  marks: Marks | null = null
  frames = 0

  constructor(gl: THREE.WebGLRenderer, a: Assets, quality: Quality) {
    this.gl = gl; this.quality = quality
    const q = Q[quality]
    G.uBlocks.value = a.blocks; G.uPlants.value = a.plants; G.uNoise.value ??= noiseTexture(); G.uHalf.value = a.map.half
    const [az, el] = a.map.meta.sun, A = (az * Math.PI) / 180, E = (el * Math.PI) / 180
    G.uSun.value.set(Math.cos(E) * Math.cos(A), Math.sin(E), -Math.cos(E) * Math.sin(A)).normalize()
    setSoft(q.soft)
    this.shadows = new Shadows(q.a, q.b)
    this.terrain = new Terrain(a.map, a.models.slots, a.paint, a.grain)
    this.scene.add(this.terrain.group); this.shadows.still.add(this.terrain.depth)
    this.water = new Water(a.map); this.scene.add(this.water.group)
    this.fixed = new Batches(a.models, this.scene); this.scenery = new Scenery(a.models, a.map, a.scatter, this.scene, this.shadows.still)
    this.rocks = new Rocks(a.rock.index, a.rock.bytes, a.models.slots, a.grain); this.scene.add(this.rocks.view); this.shadows.still.add(this.rocks.cast)
    for (const [m, k] of [['PZ_Vines', 'card'], ['PZ_Snow', 'plain']] as const) if (a.models.index[m]) { const b = this.fixed.get(m, 0, k); b.add(0, 0, 0, 0, 1, 2, 1, 0) } this.fixed.done()
    a.models.onFine = () => { this.scenery.dirty = true }
    this.troops = new Troops(a.models, this.scene, this.shadows.moving)
    this.fx = new Fx(a.models, this.scene)
    const sky = new THREE.Mesh(new THREE.BoxGeometry(2, 2, 2), material(SKY_VS, SKY_FS, { side: THREE.BackSide, depthWrite: false }).main); sky.frustumCulled = false; sky.renderOrder = 10; this.scene.add(sky)
    this.scene.matrixWorldAutoUpdate = false
    const n = Math.round((a.map.half * 2) / 2)
    this.sightPx = new Uint8Array(n * n * 2); this.smooth = new Float32Array(n * n * 2)
    this.sight = new THREE.DataTexture(this.sightPx, n, n, THREE.RGFormat); this.sight.magFilter = this.sight.minFilter = THREE.LinearFilter; this.sight.unpackAlignment = 1; this.sight.needsUpdate = true
    G.uSight.value = this.sight
    this.set(quality)
  }
  set(quality: Quality) {
    const q = Q[quality]
    if (quality !== this.quality) { setSoft(q.soft); this.shadows.resize(q.a, q.b) }
    this.quality = quality; this.scenery.detail = q.detail; this.troops.detail = this.rocks.detail = q.detail; this.fx.amount = q.fx; this.scenery.dirty = true
    this.resize()
  }
  resize() { this.gl.setPixelRatio(Math.min(window.devicePixelRatio || 1, 2) * (this.quality === 'high' ? Math.min(1, 1.5 / Math.max(1, window.devicePixelRatio)) : Q[this.quality].px / Math.max(1, window.devicePixelRatio))); this.gl.setSize(window.innerWidth, window.innerHeight, false) }

  private look(world: World, dt: number, now: boolean) {
    const S = world.sight[ME.team], E = world.explored[ME.team], s = this.smooth, d = this.sightPx, k = now ? 1 : Math.min(1, dt * 5)
    for (let i = 0, o = 0; i < S.length; i++, o += 2) { const a = S[i] ? 255 : 0, b = E[i] ? 255 : 0; d[o] = s[o] += (a - s[o]) * k; d[o + 1] = s[o + 1] += (b - s[o + 1]) * k }
    this.sight.needsUpdate = true
  }

  /** what a changed building list means for the ground and the shadows */
  changed(world: World) { while (world.felled.length) this.scenery.fell(world.felled.pop()!); this.scenery.covered(world); this.shadows.dirty = true }

  draw(world: World, eye: Eye, k: number, dt: number, placing: Parameters<Scenery['update']>[3]) {
    const cam = eye.cam, q = Q[this.quality], gl = this.gl
    G.uTime.value += dt
    if (this.frames % 2 === 0) this.look(world, dt * 2, this.frames < 2)
    this.frames++
    this.fr.setFromProjectionMatrix(new THREE.Matrix4().multiplyMatrices(cam.projectionMatrix, cam.matrixWorldInverse))
    this.terrain.update(cam, this.fr, q.near, 2)
    this.rocks.update(cam, this.fr)
    this.scenery.update(cam, this.fr, world, placing)
    this.troops.update(world, k, dt, cam, this.fr, this.hidden)
    this.life(world, eye, dt)
    this.fx.update(world, k, dt)
    this.shadows.render(gl, eye.focus, eye.span, (at, r) => { this.terrain.casters(at, r); this.rocks.casters(at, r); this.scenery.casters(at, r, world) })
    gl.render(this.scene, cam)
  }

  /** fires on hurt buildings, smoke from chimneys, mist at the falls */
  private life(world: World, eye: Eye, dt: number) {
    const f = eye.focus, R = eye.span * 1.2
    for (const m of this.water.feet) if (Math.hypot(m[0] - f.x, m[2] - f.z) < R + 30 && (!G.uSightOn.value || world.explored[ME.team][world.seeCell(m[0], -m[2])])) this.fx.mist(m, dt)
    this.chimneys += dt
    const puff = this.chimneys > 0.35; if (puff) this.chimneys = 0
    for (const b of world.buildings) {
      if (!b.known[ME.team] || Math.hypot(b.x - f.x, -b.y - f.z) > R + 20 || !world.sight[ME.team][world.seeCell(b.cx, b.cy)]) continue
      const c = Math.cos(b.yaw), s = Math.sin(b.yaw), at = (lx: number, h: number, lz: number, g: (x: number, y: number, z: number) => void) => g(b.x + lx * c + lz * s, b.z + h, -b.y - lx * s + lz * c)
      const hp = b.hp / world.maxHp(b)
      if (b.done && hp < 0.66 && b.kind !== 'mine') { const n = hp < 0.33 ? 5 : 3, r = BUILDINGS[b.kind], W = r.w[1] - r.w[0]; for (let i = 0; i < n; i++) { const t = ((i * 0.38 + b.id * 0.17) % 1) * 0.8 + 0.1, back = i % 3 === 2; at(r.w[0] + W * t, r.h * (0.28 + 0.14 * ((i * 3 + b.id) % 4)), back ? r.d[0] + 0.2 : r.d[1] - 0.1, (x, y, z) => this.fx.fire(x, y, z, 1.6, dt)) } }
      if (b.done && puff && (b.kind === 'farm' || b.kind === 'castle')) { const p = CHIMNEY[b.model]; if (p) at(p[0], p[1], p[2], (x, y, z) => this.fx.smoke(x, y, z)) }
      if (!b.done && b.workers && Math.random() < dt * 5) { const r = BUILDINGS[b.kind]; at(r.w[0] + Math.random() * (r.w[1] - r.w[0]), Math.max(0.4, b.built * r.h), r.d[0] + Math.random() * (r.d[1] - r.d[0]), (x, y, z) => this.fx.dust(x, y, z, 2, 0.8)) }
    }
  }
  /** a new battle on the same land */
  fresh(world: World) { this.scenery.stand(); this.smooth.fill(0); this.frames = 0; this.changed(world) }
}
/** where smoke leaves a roof, in the model's own axes */
const CHIMNEY: Record<string, [number, number, number]> = {}
