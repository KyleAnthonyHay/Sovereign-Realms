// All that moves on the water's face, in one place: ripples, rings, wakes, wading and what hulls do to the sea.
import * as THREE from 'three'
import type { Ship } from '../sim/fleet.ts'
import type { World } from '../sim/world.ts'
import type { Fx } from './fx.ts'
import { Rings } from './rings.ts'
import type { GameMap } from '../core/map.ts'
import type { Eye } from '../input/camera.ts'
import { G } from './shade.ts'
import { Fluid } from './fluid.ts'
import { Wade } from './wade.ts'
import { Wakes } from './wakes.ts'

/** what the water about one hull remembers */
interface Hull { spray: number; ahead: number; was: number; yaw: number; slop: number; docked: boolean }
export class SeaFx {
  readonly rings: Rings
  readonly ripples: Fluid
  /** the foot of every fall: x, level, z, cells, height (src/render/water.ts) */
  falls: number[][] = []
  readonly wakes: Wakes
  readonly wade = new Wade()
  private hulls = new Map<number, Hull>()
  private fx: Fx
  private world: World | null = null
  private drawn = new Map<number, { x: number; y: number; yaw: number }>()
  private wide = 48; private want = 48; private since = 0
  private shore: { d: Uint16Array; n: number } | null = null; private noise: Uint8Array | null = null
  private _v = new THREE.Vector3(); private _f = { x: 0, z: 0 }
  constructor(gl: THREE.WebGLRenderer, scene: THREE.Scene, fx: Fx, map: GameMap, height: THREE.Texture) {
    this.rings = new Rings(scene); this.ripples = new Fluid(gl, map, height); this.wakes = new Wakes(scene); this.fx = fx
    fx.wet = (x, y, z, k) => { this.rings.ring(x, y, z, 0.4 * k, 3 * k, 1.3, 0.7, 0.3); this.rings.ring(x, y, z, 0.2 * k, 1.5 * k, 1.8, 0.5, 1); this.ripples.disc(x, z, 0.5 + 0.45 * k, -0.16 * Math.min(2, k), 0.5); this.ripples.disc(x, z, 0.25 + 0.2 * k, 0, 0.9) }
  }
  fresh() { this.rings.clear(); this.ripples.fresh(); this.wakes.clear(); this.wade.fresh(); this.hulls.clear() }
  begin(world: World) { this.world = world; this.wakes.begin(); this.drawn.clear() }
  /** a hull as it is drawn in this picture, d metres off */
  hull(s: Ship, x: number, y: number, yaw: number, d: number, dt: number, sinking: number) {
    if (dt <= 0) return
    let h = this.hulls.get(s.id)
    if (!h) this.hulls.set(s.id, (h = { spray: 2 + Math.random() * 3, ahead: 0, was: 0, yaw, slop: 0, docked: !!s.dock || s.landed }))
    const p = s.plan, R = this.ripples, c = Math.cos(yaw), n = Math.sin(yaw), v = s.dead ? 0 : s.speed, X = (a: number, b: number) => x + c * a + n * b, Z = (a: number, b: number) => -(y + n * a - c * b)
    this.drawn.set(s.id, { x, y, yaw }); this.wakes.offer(s, d)
    // spray off the stem at full way, well clear of the land
    if (v > 5.9 && !s.astern && !s.dock && (h.spray -= dt) <= 0) {
      h.spray = 2.4 + Math.random() * 2.6
      if (d < 200 && !this.world?.fleet.sea.nearestLand(x + c * p.stemX, y + n * p.stemX, 12)) { const a = p.stemX - 0.6; for (const q of [-1, 1]) this.fx.drops(X(a, q * 0.35), 0.25, Z(a, q * 0.35), 9, 3, c * 2 + n * q * 2, -n * 2 + c * q * 2); this.fx.spray(X(a, 0), 0.25, Z(a, 0), 0.6) }
    }
    const docked = !!s.dock || s.landed
    if (docked && !h.docked) h.slop = 1.2
    h.docked = docked
    let turn = (yaw - h.yaw) / dt; if (Math.abs(yaw - h.yaw) > 3) turn = 0
    h.yaw = yaw; h.slop -= dt
    if (h.was > 3 && v < h.was - 0.01 && v < 3) h.ahead = 1.6
    h.ahead -= dt; h.was = v
    // the water about her answers within 170 m (BoatDistance); each is a point of the hull and the way it pushes the water there
    if (d > 170 || !R.near(x, -y, p.stemX)) return
    const hb = p.hb, r = 0.92, P = (a: number, b: number, va: number, vb: number, sc: number) => R.point(X(a, b), Z(a, b), r * sc, c * va + n * vb, -(n * va - c * vb), dt, 0.4, 0.6)
    if (sinking > 0) {
      // going down: the water over her length churns and is thrown out from it, less as she goes (7 s, five points a frame)
      const K = Math.max(0, 1 - (1 - sinking) * 8 / 7); if (K <= 0) return
      for (let i = 0; i < 5; i++) { const g = Math.random() * 6.283, v = (0.9 + Math.random() * 2.3) * (0.35 + 0.65 * K), a = p.sternX + Math.random() * (p.stemX - p.sternX), b = (Math.random() * 2 - 1) * hb; P(a, b, Math.cos(g) * v, Math.sin(g) * v, 1.3); if (i < 2) R.disc(X(a, b), Z(a, b), 1.1, (Math.random() - 0.5) * 2.4 * dt * K, 2.5 * dt * K) }
      return
    }
    const f = s.astern ? -1 : 1, V = v * f, lead = f > 0 ? p.stemX : p.sternX, trail = f > 0 ? p.sternX : p.stemX
    if (v > 0.25) {
      // under way: the stem parts the water and throws it out to either side, the shoulders push it aside, astern it closes in, churned
      P(lead - f * 0.4, 0, V * 0.9, 0, 0.9)
      for (const q of [1, -1]) { P(lead - f * 0.7, q * hb * 0.45, V * 0.55, q * v, 1.1); P(lead * 0.45, q * hb, V * 0.3, q * v * 0.4, 0.9) }
      const j = Math.random() - 0.5
      P(trail, hb * 0.45, V * -0.18, -v * (0.22 + 0.2 * j), 1.15); P(trail, -hb * 0.45, V * -0.18, v * (0.22 - 0.2 * j), 1.15)
    }
    // turning (3 degrees a second and more): the bow swings one way and the stern the other, each pushing the water on that side
    if (Math.abs(turn) >= 0.0524) for (const a of [p.stemX * 0.8, p.sternX * 0.8]) { const sw = Math.max(-6, Math.min(6, -turn * a)); P(a, Math.sign(sw) * hb * 0.9, V * 0.3, sw * 1.2, 1) }
    // losing her way: the wave she carried runs on past the bow and out from her sides (1.6 s)
    if (h.ahead > 0) { const K = h.ahead / 1.6; P(lead + f * 0.4, 0, f * 3.3 * K, 0, 1); for (const q of [1, -1]) P((p.sternX + Math.random() * (p.stemX - p.sternX)) * 0.9, q * hb, f * 0.5 * 2.6 * K, q * 0.85 * 2.6 * K, 0.9) }
    // settled in her berth: the water caught between hull and land slops along that side (1.2 s)
    if (h.slop > 0 && s.landed) { const K = h.slop / 1.2, q = s.planks[0]?.side ?? 1; for (let i = 0; i < 3; i++) { const al = Math.random() * 2 - 1; P(p.sternX + (p.stemX - p.sternX) * (0.5 + 0.4 * al), q * (hb + 0.3), al * 2.4 * K, q * 0.6 * 2.4 * K, 0.8) } }
  }
  /** where the patch of live water lies: about the hero in his views (24 m for a man on foot, the boats' 48 m by a ship), else about
   *  what the view looks at, as wide as it shows */
  private patch(eye: Eye, dt: number): [number, number, number] {
    let x = eye.focus.x, z = eye.focus.z, wide: number
    if (eye.hero) {
      let ship = false; for (const d of this.drawn.values()) if ((d.x - eye.x) ** 2 + (d.y - eye.y) ** 2 < 1600) { ship = true; break }
      wide = eye.first && !ship ? 24 : 48
      x = eye.x + (eye.focus.x - eye.x) / 18 * wide * 0.1; z = -eye.y + (eye.focus.z + eye.y) / 18 * wide * 0.1
    } else wide = eye.span < 45 ? 48 : eye.span < 110 ? 96 : 160
    // (a width is kept until another has been asked for a while: the zoom may hover about a step)
    if (wide !== this.want) { this.want = wide; this.since = 0 } else if ((this.since += dt) > 0.35 || !this.ripples.awake) this.wide = wide
    return [x, z, this.wide]
  }
  /** the lion's wings low over water press it down and drive it out at every beat; gliding low it draws a furrow */
  private wings(w: World, k: number, dt: number) {
    const R = this.ripples
    for (const u of w.units) {
      const f = u.fly; if (!f?.air || u.dead) continue
      const lv = w.map.water(u.x, u.y); if (lv < -50) continue
      const x = u.px + (u.x - u.px) * k, y = u.py + (u.y - u.py) * k, up = u.pz + (u.z - u.pz) * k - lv
      if (up > 7 || up < 0.2 || !R.near(x, -y, 4)) continue
      const low = 1 - up / 7, c = Math.cos(u.yaw), n = Math.sin(u.yaw), beat = f.stroke < 0.3 ? 1 : 0.12
      for (const q of [-1, 1]) for (const a of [1.5, 3.2]) { const g = 4.5 * low * low * beat; R.point(x + n * q * a, -(y - c * q * a), 1.1, (n * q * 0.8 - c * 0.5) * g, -(-c * q * 0.8 - n * 0.5) * g, dt, 0.5 * low) ; R.disc(x + n * q * a, -(y - c * q * a), 1.8, -2.5 * low * low * beat * dt, 3 * low * low * beat * dt) }
    }
  }
  /** where a fall meets its pool the water churns (the original's FallPool, within 150 m of the eye) */
  private pools(dt: number, cam: { x: number; y: number; z: number }, fr: THREE.Frustum) {
    const R = this.ripples
    for (const m of this.falls) {
      if (!R.near(m[0], m[2], 3) || Math.hypot(m[0] - cam.x, m[1] - cam.y, m[2] - cam.z) > 150 || !fr.containsPoint(this._v.set(m[0], m[1], m[2]))) continue
      const wide = Math.max(1.5, m[3] * 0.5), cur = R.current(m[0], m[2], this._f), big = Math.min(1.6, 0.6 + m[4] * 0.12)
      for (let i = 0; i < 3; i++) { const x = m[0] + (Math.random() * 2 - 1) * wide, z = m[2] + (Math.random() * 2 - 1) * wide; R.disc(x, z, 0.5 + Math.random() * 0.6, (Math.random() - 0.5) * 3.2 * big * dt, 1.3 * dt); R.point(x, z, 0.8, cur.x * 1.5 + (Math.random() - 0.5) * 2, cur.z * 1.5 + (Math.random() - 0.5) * 2, dt, 0.4) }
    }
  }
  /** in the hero's views the sea's wash laps in the live water too: eight places a frame within 8 m of his feet, up to 3.3 m
   *  from the shore, as each wave comes in there, driven shorewards at 1.1 m/s (ShoreLap) */
  private lap(eye: Eye, dt: number) {
    const R = this.ripples, sh = G.uShore.value, half = G.uHalf.value
    if (!sh) return
    if (!this.shore) { const im = sh.image as { data: Uint16Array; width: number }; if (!im?.data) return; this.shore = { d: im.data, n: im.width }; this.noise = (G.uNoise.value?.image as { data: Uint8Array } | undefined)?.data ?? null }
    const S = this.shore, D = THREE.DataUtils.fromHalfFloat, t = G.uTime.value
    const at = (x: number, z: number) => { const i = Math.floor((x + half) / (2 * half) * S.n), j = Math.floor((half - z) / (2 * half) * S.n); return i < 0 || j < 0 || i >= S.n || j >= S.n ? 40 : D(S.d[(j * S.n + i) * 2]) }
    for (let i = 0; i < 8; i++) {
      const a = Math.random() * 6.283, r = 8 * Math.sqrt(Math.random()), x = eye.x + Math.cos(a) * r, z = -eye.y + Math.sin(a) * r, d = at(x, z)
      if (d < 0.15 || d > 3.3 || !R.near(x, z)) continue
      const cur = R.current(x, z, this._f); if (cur.x * cur.x + cur.z * cur.z > 0.02) continue
      // (the wave that breaks there now, in step with the wash the sea draws: src/render/shore.ts washAt)
      let ns = 0.5; if (this.noise) { const u = ((x * 0.011 % 1) + 1) % 1 * 256 | 0, v = ((z * 0.011 % 1) + 1) % 1 * 256 | 0; ns = this.noise[(v * 256 + u) * 4] / 255 }
      const ph = (t / 5.5 + d / 5.2 + (ns - 0.5) * 1.3) % 1
      if (ph > 0.3) continue
      const gx = at(x + 1.3, z) - at(x - 1.3, z), gz = at(x, z + 1.3) - at(x, z - 1.3), l = Math.hypot(gx, gz); if (l < 1e-3) continue
      R.point(x, z, 0.7, -gx / l * 1.1, -gz / l * 1.1, dt, 0.6, 18)
    }
  }
  update(gl: THREE.WebGLRenderer, k: number, dt: number, cam: THREE.Camera, eye: Eye, fr: THREE.Frustum, amount: number) {
    const w = this.world!, R = this.ripples
    this.wade.update(w, k, dt, cam.position, amount, this.fx, this.rings, R)
    if (R.on && R.able) { this.wings(w, k, dt); this.pools(dt, cam.position, fr); if (eye.hero) this.lap(eye, dt) }
    this.wakes.update(w.time - (1 - k) * 0.05, dt, (s) => this.drawn.get(s.id)!)
    const [x, z, wide] = this.patch(eye, dt)
    this.rings.update(dt); R.update(gl, x, z, wide, dt)
    if (this.hulls.size > w.ships.length + 12) for (const id of this.hulls.keys()) if (!w.ship(id)) this.hulls.delete(id)
  }
}
