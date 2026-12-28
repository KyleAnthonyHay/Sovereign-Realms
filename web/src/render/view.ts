// Draws a battle: owns the renderer and everything in the scene.
import { ME } from '../core/me.ts'
import { houses } from './seen.ts'
import * as THREE from 'three'
import type { Assets } from '../core/assets.ts'
import type { Eye } from '../input/camera.ts'
import { BUILDINGS } from '../core/rules.ts'
import type { Unit, World } from '../sim/world.ts'
import { Day, START } from './day.ts'
import { Ground } from './clearing.ts'
import { Hall } from './hall.ts'
import { Fx } from './fx.ts'
import { Lamps } from './lamps.ts'
import { Hand } from './hand.ts'
import { Batches, type Models } from './models.ts'
import { Marks } from './marks.ts'
import { Rocks } from './rocks.ts'
import { Scenery } from './scenery.ts'
import { G, material, noiseTexture, setSoft } from './shade.ts'
import { Shadows } from './shadow.ts'
import { Scope } from './scope.ts'
import { ShipsView } from './ships.ts'
import { SeaFx } from './seafx.ts'
import { Beasts } from './beasts.ts'
import { Terrain } from './terrain.ts'
import { Steps } from './steps.ts'
import { Troops } from './troops.ts'
import { Villagers } from './villagers.ts'
import { Water } from './water.ts'

export type Quality = 'low' | 'medium' | 'high'
const Q: Record<Quality, { px: number; a: number; b: number; soft: boolean; near: number; detail: number; fx: number }> = {
  low: { px: 0.8, a: 1024, b: 512, soft: false, near: 34, detail: 0.6, fx: 0.4 },
  medium: { px: 1, a: 2048, b: 1024, soft: true, near: 62, detail: 0.85, fx: 0.8 },
  high: { px: 1.5, a: 4096, b: 2048, soft: true, near: 95, detail: 1.15, fx: 1 },
}
const SKY_VS = /* glsl */ `varying vec3 vD; void main(){ vD = position; vec4 p = projectionMatrix * vec4(mat3(viewMatrix) * position, 1.); gl_Position = p.xyww; }`
const SKY_FS = /* glsl */ `varying vec3 vD;
void main(){ vec3 d = normalize(vD); float h = max(d.y, 0.); vec3 c = mix(uHaze, uZenith, smoothstep(0., .55, h)); float s = max(dot(d, uSunAt), 0.), low = 1. - smoothstep(.1, .5, abs(uSunAt.y)), day = 1. - uDark;
  c += vec3(2.75, 2.1, 1.35) * day * (.05 * pow(s, 8.) + .9 * smoothstep(.9992, .9996, s)) + vec3(1., .42, .12) * low * smoothstep(-.18, .02, uSunAt.y) * (.5 * pow(s, 6.) * (1. - smoothstep(0., .5, h)) + .7 * pow(s, 60.));
  if (uDark > .01) {
    // the stars, square as everything here, and the moon with its light about it
    vec3 a = abs(d); vec2 f = a.y > a.x && a.y > a.z ? d.xz / a.y : a.x > a.z ? d.yz / a.x + 3. : d.xy / a.z + 7.; vec2 g = floor(f * 150.), k2 = fract(f * 150.) - .5; float r = hash1(vec3(g, 3.7));
    c += vec3(.78, .87, 1.) * step(.9965, r) * (.35 + 260. * (r - .9965)) * step(max(abs(k2.x), abs(k2.y)), .24) * (.75 + .25 * sin(uTime * 1.7 + r * 9000.)) * smoothstep(.02, .3, h) * uDark;
    vec3 M = -uSunAt, X = normalize(cross(vec3(0., 1., 0.), M)), Y = cross(M, X); vec2 m = vec2(dot(d, X), dot(d, Y)); float ms = max(dot(d, M), 0.), box = ms > 0. ? step(max(abs(m.x), abs(m.y)), .034) : 0.;
    vec2 mc = floor(m * 118.) ; float spots = .8 + .2 * step(.42, hash1(vec3(mc, 1.)));
    c = mix(c, vec3(1.15, 1.28, 1.45) * spots, box * uDark) + vec3(.2, .3, .5) * uDark * (.5 * pow(ms, 60.) + .16 * pow(ms, 8.));
  }
  vec2 q = floor(d.xz / (d.y + .18) * 26.) / 26.; float n = texture2D(uNoise, q * .16 + uTime * .0012).r * .7 + texture2D(uNoise, q * .5 + uTime * .002).g * .3; float k = smoothstep(.55, .72, n) * smoothstep(.02, .2, h);
  c = mix(c, uCloud, k * mix(.75, .5, uDark)); gl_FragColor = vec4(film(c), 1.); }`

export class View {
  readonly gl: THREE.WebGLRenderer
  readonly scene = new THREE.Scene()
  readonly shadows: Shadows
  readonly terrain: Terrain
  readonly scenery: Scenery
  /** the land made up under buildings */
  private pads: Ground
  /** the Temples' rooms and doors */
  readonly hall: Hall
  readonly rocks: Rocks
  readonly troops: Troops
  readonly ships: ShipsView
  readonly beasts: Beasts
  readonly folk: Villagers
  private models: Models
  private fixed: Batches
  readonly water: Water
  readonly fx: Fx
  /** what moves on the water's face */
  readonly sea: SeaFx
  readonly hand: Hand
  readonly day: Day
  private scope = new Scope()
  /** the feet that came down in this picture (game.ts plays them) */
  readonly steps = new Steps()
  readonly lamps: Lamps
  /** the hour runs with the battle; `shift` seconds on from it, or held at `hour` */
  shift = 0
  hour: number | null = null
  /** the hour as the battle's own clock has it; `rate`: how fast it goes (DEV) */
  rate = 1
  /** no night: it stays noon */
  noon = false
  clock(world: World, back = 0) { return START + world.time - back + this.shift }
  /** the hero whose eyes these are */
  self: Unit | null = null
  quality: Quality
  adaptive = true
  resScale = 1
  private emaMs = 10
  private slowFrames = 0
  private fastFrames = 0
  private lastScaleAt = 0
  private sight: THREE.DataTexture
  private sightPx: Uint8Array
  private smooth: Float32Array
  private sightVer = -1
  private sightSettled = false
  private expGrid: Uint8Array
  private expN: number
  private expCell: number
  private expVer = -1
  private expTeam = -1
  private half: number
  private fr = new THREE.Frustum()
  private vp = new THREE.Matrix4()
  private chimneys = 0
  hidden = 0
  marks: Marks | null = null
  frames = 0

  constructor(gl: THREE.WebGLRenderer, a: Assets, quality: Quality) {
    this.gl = gl; this.quality = quality; this.half = a.map.half; this.models = a.models
    const q = Q[quality]
    G.uBlocks.value = a.blocks; G.uPlants.value = a.plants; G.uNoise.value ??= noiseTexture(); G.uHalf.value = a.map.half
    const [az, el] = a.map.meta.sun, A = (az * Math.PI) / 180, E = (el * Math.PI) / 180
    G.uSun.value.set(Math.cos(E) * Math.cos(A), Math.sin(E), -Math.cos(E) * Math.sin(A)).normalize()
    this.day = new Day(G.uSun.value); this.day.set(START, 0)
    setSoft(q.soft)
    this.shadows = new Shadows(q.a, q.b)
    this.terrain = new Terrain(a.map, a.models.slots, a.paint, a.grain)
    this.scene.add(this.terrain.group); this.shadows.still.add(this.terrain.depth)
    this.pads = new Ground(this.terrain.mat); this.scene.add(this.pads.mesh); this.shadows.still.add(this.pads.dep)
    this.water = new Water(a.map); this.scene.add(this.water.group)
    this.fixed = new Batches(a.models, this.scene); this.scenery = new Scenery(a.models, a.map, a.scatter, this.scene, this.shadows.still)
    this.rocks = new Rocks(a.rock.index, a.rock.bytes, a.models.slots, a.grain, a.map); this.scene.add(this.rocks.view); this.shadows.still.add(this.rocks.cast)
    for (const [m, k] of [['PZ_Vines', 'card'], ['PZ_Snow', 'plain']] as const) if (a.models.index[m]) {
      const info = a.models.index[m]
      const b = this.fixed.get(m, 0, k); b.add(0, 0, 0, 0, 1, 2, 1, 0)
      // Give fixed world-space meshes real bounding volumes so snow peaks are frustum-culled when out of view.
      const box = new THREE.Box3(new THREE.Vector3(info.lo[0], info.lo[1], info.lo[2]), new THREE.Vector3(info.hi[0], info.hi[1], info.hi[2]))
      b.geo.boundingBox = box; b.geo.boundingSphere = box.getBoundingSphere(new THREE.Sphere()); b.mesh.frustumCulled = true
    }
    this.fixed.done()
    this.scenery.onKnown = () => { this.shadows.dirty = true }
    a.models.onFine = () => { this.scenery.dirty = this.scenery.bldsDirty = true }
    this.troops = new Troops(a.models, this.scene, this.shadows.moving); this.ships = new ShipsView(a.models, this.scene, this.shadows.moving); this.folk = new Villagers(this.scenery, this.scene, this.shadows.moving); this.beasts = new Beasts(a.models, this.scene, this.shadows.moving)
    this.fx = new Fx(a.models, this.scene); this.sea = new SeaFx(gl, this.scene, this.fx); this.ships.sea = this.sea; this.hand = new Hand(a.models); this.lamps = new Lamps(this.scene); this.hall = new Hall(a.models, this.scene)
    this.marks = new Marks(this.scene, a.map)
    this.steps.floor = a.floor; this.troops.steps = this.beasts.steps = this.steps
    // Pre-create representative model shaders (plain, card, ghost, arrow + depth) so warm() compiles every program before gameplay.
    const warmBatch = new Batches(a.models, this.scene), warmDepth = new Batches(a.models, this.shadows.still, true)
    for (const [n, k] of [['SM_Castle', 'plain'], ['SM_RD_Grass_A', 'card'], ['SM_Castle', 'ghost'], ['SM_Castle', 'plan'], ['SM_RD_Pine_A', 'fall'], ['P_Arrow', 'plain']] as const) {
      if (a.models.index[n]) { warmBatch.get(n, a.models.index[n].lods.length - 1, k); if (k === 'plain' || k === 'card') warmDepth.get(n, a.models.index[n].lods.length - 1, k) }
    }
    const sky = new THREE.Mesh(new THREE.BoxGeometry(2, 2, 2), material(SKY_VS, SKY_FS, { side: THREE.BackSide, depthWrite: false }).main); sky.frustumCulled = false; sky.renderOrder = 10; this.scene.add(sky)
    this.scene.matrixWorldAutoUpdate = false
    const n = Math.round((a.map.half * 2) / 2)
    this.sightPx = new Uint8Array(n * n * 2); this.smooth = new Float32Array(n * n * 2)
    this.sight = new THREE.DataTexture(this.sightPx, n, n, THREE.RGFormat); this.sight.magFilter = this.sight.minFilter = THREE.LinearFilter; this.sight.unpackAlignment = 1; this.sight.needsUpdate = true
    G.uSight.value = this.sight
    this.expCell = 16; this.expN = Math.ceil((a.map.half * 2) / this.expCell); this.expGrid = new Uint8Array(this.expN * this.expN)
    this.set(quality)
  }
  set(quality: Quality) {
    const q = Q[quality]
    if (quality !== this.quality) { setSoft(q.soft); this.shadows.resize(q.a, q.b) }
    this.quality = quality; this.resScale = 1; this.slowFrames = this.fastFrames = 0
    this.models.allowFine = quality !== 'low'
    this.scenery.detail = q.detail; this.troops.detail = this.rocks.detail = q.detail; this.fx.amount = q.fx; this.scenery.dirty = this.scenery.bldsDirty = true
    this.resize()
  }
  resize() {
    const dpr = Math.min(window.devicePixelRatio || 1, 2)
    const ceiling = this.quality === 'high' ? Math.min(dpr, 1.5) : Q[this.quality].px
    const pr = Math.max(0.5, ceiling * this.resScale)
    this.gl.setPixelRatio(pr)
    this.gl.setSize(window.innerWidth, window.innerHeight, false)
  }
  /** dynamic internal resolution scaling without flicker; HUD and 2D overlay stay crisp at native DPR */
  adapt(frameMs: number, now: number) {
    if (!this.adaptive || frameMs <= 0 || frameMs > 150) return
    this.emaMs = this.emaMs * 0.92 + frameMs * 0.08
    if (now - this.lastScaleAt < 1500) return
    if (this.emaMs > 24 && this.resScale > 0.65) {
      this.slowFrames++; this.fastFrames = 0
      if (this.slowFrames >= 45) {
        this.resScale = Math.max(0.65, +(this.resScale - 0.07).toFixed(2))
        this.slowFrames = 0; this.lastScaleAt = now; this.resize()
      }
    } else if (this.emaMs < 13 && this.resScale < 1) {
      this.fastFrames++; this.slowFrames = 0
      if (this.fastFrames >= 120) {
        this.resScale = Math.min(1, +(this.resScale + 0.05).toFixed(2))
        this.fastFrames = 0; this.lastScaleAt = now; this.resize()
      }
    } else {
      this.slowFrames = Math.max(0, this.slowFrames - 1)
      this.fastFrames = Math.max(0, this.fastFrames - 1)
    }
  }

  private look(world: World, dt: number, now: boolean) {
    if (!now && this.sightSettled && world.sightVersion === this.sightVer) return
    this.sightVer = world.sightVersion
    const S = world.sight[ME.team], E = world.explored[ME.team], s = this.smooth, d = this.sightPx, k = now ? 1 : Math.min(1, dt * 5)
    let moved = false
    for (let i = 0, o = 0; i < S.length; i++, o += 2) {
      const a = S[i] ? 255 : 0, b = E[i] ? 255 : 0
      const da = a - s[o], db = b - s[o + 1]
      if (da > 0.4 || da < -0.4) { s[o] += da * k; moved = true } else s[o] = a
      if (db > 0.4 || db < -0.4) { s[o + 1] += db * k; moved = true } else s[o + 1] = b
      d[o] = s[o]; d[o + 1] = s[o + 1]
    }
    this.sightSettled = !moved
    this.sight.needsUpdate = true
  }

  private syncExplored(world: World) {
    if (world.sightVersion === this.expVer && ME.team === this.expTeam) return
    this.expVer = world.sightVersion; this.expTeam = ME.team
    const E = world.explored[ME.team], sn = world.seeN, g = this.expGrid, en = this.expN, step = this.expCell / 2
    g.fill(0)
    // Mark coarse 16m cells (dilated by 1 cell = 16m safety margin around explored area for noise/bilinear fog edges).
    for (let j = 0; j < sn; j++) {
      const row = j * sn, ej = Math.min(en - 1, (j / step) | 0)
      for (let i = 0; i < sn; i++) {
        if (!E[row + i]) continue
        const ei = Math.min(en - 1, (i / step) | 0)
        const j0 = ej > 0 ? ej - 1 : 0, j1 = ej + 1 < en ? ej + 1 : en - 1
        const i0 = ei > 0 ? ei - 1 : 0, i1 = ei + 1 < en ? ei + 1 : en - 1
        for (let y = j0; y <= j1; y++) { const r = y * en; for (let x = i0; x <= i1; x++) g[r + x] = 1 }
      }
    }
  }

  private readonly gait = (id: number) => this.beasts.gait(id)
  private readonly isExplored = (x: number, y: number, r: number): boolean => {
    const H = this.half, c = this.expCell, en = this.expN, g = this.expGrid
    const i0 = Math.max(0, Math.floor((x - r + H) / c)), i1 = Math.min(en - 1, Math.floor((x + r + H) / c))
    const j0 = Math.max(0, Math.floor((y - r + H) / c)), j1 = Math.min(en - 1, Math.floor((y + r + H) / c))
    for (let j = j0; j <= j1; j++) { const row = j * en; for (let i = i0; i <= i1; i++) if (g[row + i]) return true }
    return false
  }

  /** what a changed building list means for the ground and the shadows */
  changed(world: World) { this.scenery.settle(world); if (this.pads.update(world, this.terrain.map)) this.scenery.regrow(world); this.scenery.covered(world); this.shadows.dirty = true }

  draw(world: World, eye: Eye, k: number, dt: number, placing: Parameters<Scenery['update']>[3]) {
    const cam = eye.cam, q = Q[this.quality], gl = this.gl
    this.models.tick()
    G.uTime.value += dt
    if (this.rate !== 1 && this.hour === null) this.shift += dt * (this.rate - 1)
    if (this.day.set(this.noon ? 300 : this.hour ?? this.clock(world, (1 - k) * 0.05), this.quality === 'low' ? 1 : 0.5)) this.shadows.dirty = true
    this.lamps.begin(dt)
    if (this.frames % 2 === 0) this.look(world, dt * 2, this.frames < 2)
    this.frames++
    const sightOn = G.uSightOn.value
    let explored: ((x: number, y: number, r: number) => boolean) | undefined
    if (sightOn > 0.5) { this.syncExplored(world); explored = this.isExplored }
    // Screen-size-aware LOD factor normalized to 1080p @ 42 deg FOV (so hero 58 deg FOV and smaller windows scale LODs naturally).
    const tanHalf = Math.tan((cam.fov * Math.PI) / 360)
    const vh = Math.max(360, window.innerHeight || 1080)
    const pxPerM = vh / (2 * tanHalf)
    const projScale = Math.min(2.6, Math.max(0.55, pxPerM / 1406.7))
    const effDetail = q.detail * projScale

    this.vp.multiplyMatrices(cam.projectionMatrix, cam.matrixWorldInverse)
    this.fr.setFromProjectionMatrix(this.vp)
    this.terrain.update(cam, this.fr, q.near * projScale, 1, explored)
    this.rocks.update(cam, this.fr, effDetail, explored)
    this.scenery.fall(world, dt, this.fx)
    this.scenery.update(cam, this.fr, world, placing, effDetail, pxPerM, sightOn, explored, Math.max(1, Math.min(1.9, projScale)), eye.hero ? 0 : cam.position.distanceTo(eye.focus))
    G.uFar.value = Math.max(1, (eye.hero ? 0 : eye.dist) / 520); eye.cut(this.self, G.uCut.value)
    this.shadows.aimMoving(eye.focus, eye.span)
    // Full detail keeps the troops' finest shapes as far out as everything else; the lighter settings switch earlier.
    const troopDetail = this.quality === 'high' ? q.detail * Math.max(1, projScale) : (this.quality === 'medium' ? 0.68 : 0.44) * projScale
    const me = eye.seeing ? this.self : null, held = this.hand.update(me, eye, dt, k, world.time)
    this.hand.gait = this.gait; this.beasts.under = me?.on ?? 0; this.beasts.close = !!me
    this.troops.clear = me ? { x: cam.position.x, y: -cam.position.z, r: 1.2 } : null
    this.sea.begin(world); this.sea.ripples.on = this.quality !== 'low'
    this.ships.update(world, k, dt, cam, this.fr, effDetail, this.shadows.b.frustum, this.fx)
    this.beasts.update(world, k, dt, cam, this.fr, this.hidden, effDetail, this.shadows.b.frustum, this.fx)
    this.troops.seat = (id) => this.beasts.seat(id)
    this.troops.lift = (u) => this.ships.lift(world, u)
    this.troops.lamps = this.lamps; this.troops.light = this.day.light
    this.troops.update(world, k, dt, cam, this.fr, this.hidden, troopDetail, this.shadows.b.frustum)
    this.folk.update(world, k, dt, cam, this.fr, this.shadows.b.frustum)
    this.life(world, eye, dt)
    this.fx.streaks.lens(eye.cam); this.fx.update(world, k, dt, me?.r.ranged ? { id: me.id, at: this.hand.rest } : null)
    if (dt > 0) this.sea.update(gl, k, dt, cam.position, eye.focus, eye.span, q.fx)
    this.hall.update(world, cam, this.fr, dt, this.fx, this.lamps, this.day.dark)
    this.lit(world, eye); this.lamps.render(gl, eye.focus, eye.span, this.day.dark)
    const low = this.quality === 'low', coarse = this.quality !== 'high'
    this.shadows.render(
      gl,
      eye.focus,
      eye.span,
      (at, r, sfr) => {
        this.terrain.casters(at, r, sfr, coarse)
        this.rocks.casters(at, r, sfr, low)
        this.scenery.casters(at, r, sfr, world, low)
      },
      this.troops.hasCasters || this.ships.hasCasters || this.beasts.hasCasters || this.folk.hasCasters,
      low ? 2 : 1,
    )
    gl.render(this.scene, cam)
    if (held) { gl.autoClear = false; gl.clearDepth(); gl.render(this.hand.scene, this.hand.cam); gl.autoClear = true }
    if (eye.hero) this.scope.draw(gl, eye.glass)
  }

  /** the lamps on houses, quays and ships */
  private lit(world: World, eye: Eye) {
    const k = this.day.dark; if (k < 0.02) return
    const f = eye.focus, R = Math.min(400, Math.max(45, eye.span * 1.5)) + 8, L = this.lamps
    const put = (x: number, y: number, z: number, p: number, reach: number, s: number) => { if (Math.abs(x - f.x) > R || Math.abs(z - f.z) > R) return; L.light(x, y, z, p * k, reach, s); L.glow(x, y, z, 1.1, 0.2 * k) }
    for (const l of this.scenery.lights) if (!this.scenery.fields.dark.has(l)) put(l.x, l.y, l.z, 0.62, 9, (l.id * 0.137) % 1)
    for (const b of houses(world)) {
      const l = b.done ? this.models.index[b.model].lights : undefined; if (!l) continue
      const c = Math.cos(b.yaw), s = Math.sin(b.yaw)
      for (let i = 0; i < l.length; i++) put(b.x + l[i][0] * c + l[i][2] * s, b.z + l[i][1], -b.y - l[i][0] * s + l[i][2] * c, 0.8, 10, (b.id * 0.31 + i * 0.173) % 1)
    }
    this.ships.lights(world, (x, y, z, s) => put(x, y, z, 0.4, 8, s))
  }
  /** fires on hurt buildings, smoke from chimneys, mist at the falls */
  private life(world: World, eye: Eye, dt: number) {
    const f = eye.focus, R = eye.span * 1.2
    for (const m of this.water.feet) if (Math.hypot(m[0] - f.x, m[2] - f.z) < R + 30 && (!G.uSightOn.value || world.explored[ME.team][world.seeCell(m[0], -m[2])])) this.fx.mist(m, dt)
    this.chimneys += dt
    const puff = this.chimneys > 0.35; if (puff) this.chimneys = 0
    for (const b of houses(world)) {
      if (Math.hypot(b.x - f.x, -b.y - f.z) > R + 20 || !world.sight[ME.team][world.seeCell(b.cx, b.cy)]) continue
      const c = Math.cos(b.yaw), s = Math.sin(b.yaw), at = (lx: number, h: number, lz: number, g: (x: number, y: number, z: number) => void) => g(b.x + lx * c + lz * s, b.z + h, -b.y - lx * s + lz * c)
      const hp = b.hp / world.maxHp(b)
      if (b.done && hp < .66 && b.kind !== 'mine') {
        for (let i = 0; i < (hp < .33 ? 5 : 3); i++) {
          const roof = this.scenery.roof(b.model, (i * .382 + b.id * .17) % 1)
          if (roof) at(roof[0], roof[1], roof[2], (x, y, z) => { this.fx.fire(x, y, z, 1.6, dt); if (this.day.dark > 0.02) this.lamps.light(x, y + 0.8, z, 2.2 * this.day.dark, 15, (i * 0.37 + b.id * 0.11) % 1) })
        }
      }
      if (b.done && puff && (b.kind === 'farm' || b.kind === 'castle')) { const p = CHIMNEY[b.model]; if (p) at(p[0], p[1], p[2], (x, y, z) => this.fx.smoke(x, y, z)) }
      if (!b.done && b.workers && Math.random() < dt * 5) { const r = BUILDINGS[b.kind]; at(r.w[0] + Math.random() * (r.w[1] - r.w[0]), Math.max(0.4, b.built * r.h), r.d[0] + Math.random() * (r.d[1] - r.d[0]), (x, y, z) => this.fx.dust(x, y, z, 2, 0.8)) }
    }
  }
  /** precompile every shader program during loading so first-seen objects never hitch */
  warm(cam: THREE.Camera) {
    const toggle = (sc: THREE.Scene, on: boolean, prev: Map<THREE.Object3D, boolean>) => {
      sc.traverse((o) => {
        if ((o as THREE.Mesh).isMesh) {
          if (on) { prev.set(o, o.visible); o.visible = true }
          else { const v = prev.get(o); if (v !== undefined) o.visible = v }
        }
      })
    }
    const p0 = new Map<THREE.Object3D, boolean>(), p1 = new Map<THREE.Object3D, boolean>(), p2 = new Map<THREE.Object3D, boolean>(), p3 = new Map<THREE.Object3D, boolean>()
    toggle(this.hand.scene, true, p0); this.gl.compile(this.hand.scene, this.hand.cam); toggle(this.hand.scene, false, p0); this.gl.compile(this.scope.scene, this.scope.cam)
    toggle(this.scene, true, p1); this.gl.compile(this.scene, cam); toggle(this.scene, false, p1)
    toggle(this.shadows.still, true, p2); this.gl.compile(this.shadows.still, this.shadows.a.cam); toggle(this.shadows.still, false, p2)
    toggle(this.shadows.moving, true, p3); this.gl.compile(this.shadows.moving, this.shadows.b.cam); toggle(this.shadows.moving, false, p3)
  }

  /** a new battle on the same land */
  fresh(world: World) { this.fx.clear(); this.ships.fresh(); this.sea.fresh(); this.beasts.fresh(); this.folk.fresh(); this.scenery.stand(); this.smooth.fill(0); this.shift = 0; this.rate = 1; this.hour = null; this.frames = 0; this.sightSettled = false; this.sightVer = -1; this.expVer = -1; this.changed(world) }
}
/** where smoke leaves a roof, in the model's own axes */
const CHIMNEY: Record<string, [number, number, number]> = {}
