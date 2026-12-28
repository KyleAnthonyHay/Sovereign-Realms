// What the battle does not know of but the eye sees: houses that smoke, burn and fall in pieces, their wheat, beasts and
// practice dummies, the smoke of their hearths, trees going over, what a blow or a stone throws up. Numbers: the original's
// VLDestruction.cpp, VLConstruction.cpp (SpawnProps, TickWither), VLTrees.cpp.
import { ME } from '../core/me.ts'
import type * as THREE from 'three'
import type { Sound } from '../core/audio.ts'
import type { GameMap } from '../core/map.ts'
import { BUILDINGS } from '../core/rules.ts'
import type { Eye } from '../input/camera.ts'
import type { Building, World } from '../sim/world.ts'
import type { Day } from './day.ts'
import type { Fx } from './fx.ts'
import type { Lamps } from './lamps.ts'
import { PIECES, PROPS, PROP_MODELS } from './life.data.ts'
import { Loose } from './loose.ts'
import type { Models } from './models.ts'
import type { Scenery } from './scenery.ts'
import { G } from './shade.ts'

const RAD = Math.PI / 180, rnd = Math.random, clamp = (x: number, a: number, b: number) => Math.min(b, Math.max(a, x)), ease = (x: number) => { x = clamp(x, 0, 1); return x * x * (3 - 2 * x) }
type C3 = [number, number, number]
const STONE: C3 = [0.55, 0.53, 0.48], WOOD: C3 = [0.5, 0.36, 0.22], ROOF: C3 = [0.42, 0.2, 0.14], DUST: C3 = [0.66, 0.6, 0.5]
const stone = (m: string) => /Castle|Tower|Treasury|Church|TownHall|Mine/.test(m)
/** where smoke leaves a roof, in the model's own axes, 12 cm over the pot */
const CHIMNEY: Record<string, C3> = {
  SM_BarracksYard: [-6.75, 8.12, -6.25], SM_Farmstead: [-2.5, 6.25, -4.25], SM_Farmstead_A: [-2.5, 6.25, -4.25], SM_Farmstead_B: [5.94, 7.25, -5.25], SM_Farmstead_C: [-4.75, 7.12, -8.44],
  SM_Port_Warehouse: [2.19, 8, -1.19], SM_TownHall: [-3.38, 9.25, -3.25], SM_Barracks: [-3.94, 6.5, 0.81],
}
/** the scorch marks the model shader draws: the nearest of them */
export const SCORCH = 12

interface Patch { x: number; y: number; z: number; s: number; t: number; out: number; seed: number; at: number }
interface Burn { pts: Float32Array; roofs: number; used: Uint8Array; lit: Patch[]; next: number; most: number; k: number; top: C3; seen: number }
interface Piece { bi: number; ox: number; oy: number; oz: number; vx: number; vy: number; vz: number; qx: number; qy: number; qz: number; qw: number; ax: number; az: number; w: number; wait: number; rest: number; gx: number; gy: number; gz: number; down: boolean }
interface Wreck { b: Building; lod: number; t: number; boxes: number[]; pieces: Piece[]; lie: number; sink: number; team: number; puff: number }
interface Slump { b: Building; t: number; T: number; top: number; team: number }
interface Wither { rows: Float32Array; t: number; T: number; x: number; z: number }
interface Timber { m: string; x: number; y: number; z: number; yaw: number; s: number; h: number; dx: number; dz: number; t: number; S: Sound | null }

export class Life {
  readonly loose: Loose
  private models: Models
  private map: GameMap
  private scenery: Scenery
  private fx: Fx
  private lamps: Lamps
  private day: Day
  private feet: number[][]
  private burns = new Map<number, Burn>()
  private embers: { x: number; y: number; z: number; t: number; T: number; s: number; seed: number }[] = []
  private wrecks: Wreck[] = []
  private slumps: Slump[] = []
  private withers: Wither[] = []
  private timber: Timber[] = []
  private gone: number[] = []
  private cut = new Set<number>()
  private eyeX = 0
  private eyeZ = 0
  private props = new Map<number, Float32Array>()
  private stacks: C3[] = []
  private clock = 0
  private puffAt = 0
  private patches = 0
  private near: Patch[] = []
  constructor(models: Models, map: GameMap, scenery: Scenery, fx: Fx, lamps: Lamps, day: Day, feet: number[][], scene: THREE.Scene) {
    this.models = models; this.map = map; this.scenery = scenery; this.fx = fx; this.lamps = lamps; this.day = day; this.feet = feet
    this.loose = new Loose(models, scene)
    // (the map's own houses with a hearth)
    for (const p of map.meta.props) { const c = CHIMNEY[p.m]; if (c) { const a = p.y * RAD, co = Math.cos(a), si = Math.sin(a); this.stacks.push([p.p[0] + (c[0] * co + c[2] * si) * p.s, p.p[2] + c[1] * p.s, -p.p[1] + (c[2] * co - c[0] * si) * p.s]) } }
  }
  fresh() { this.burns.clear(); this.embers.length = this.wrecks.length = this.slumps.length = this.withers.length = this.timber.length = this.gone.length = 0; this.cut.clear(); this.props.clear(); G.uScorchN.value = 0; this.loose.begin(); this.loose.end() }

  /** a building's props where they stand (three's axes): x, y, z, yaw, scale, kind */
  propsOf(b: Building) {
    let rows = this.props.get(b.id)
    if (!rows) {
      const src = PROPS[b.model]; if (!src) return null
      const c = Math.cos(b.yaw), s = Math.sin(b.yaw)
      rows = new Float32Array(src.length)
      for (let i = 0; i < src.length; i += 6) {
        const x = b.x + src[i + 1] * c + src[i + 3] * s, z = -b.y - src[i + 1] * s + src[i + 3] * c
        rows[i] = x; rows[i + 1] = Math.max(b.z + (src[i] ? src[i + 2] : 0), this.map.stand(x, -z)) - 0.02; rows[i + 2] = z; rows[i + 3] = b.yaw - src[i + 4] * RAD; rows[i + 4] = src[i + 5]; rows[i + 5] = src[i]
      }
      this.props.set(b.id, rows)
    }
    return rows
  }

  update(world: World, eye: Eye, dt: number, cam: THREE.PerspectiveCamera, fr: THREE.Frustum) {
    const f = eye.focus, R = eye.span * 1.2, fx = this.fx, L = this.loose, team = ME.team, see = world.sight[team], fog = G.uSightOn.value > 0.5, cp = cam.position
    this.clock += dt; this.eyeX = cp.x; this.eyeZ = cp.z
    for (const m of this.feet) if (Math.hypot(m[0] - f.x, m[2] - f.z) < R + 30 && (!fog || world.explored[team][world.seeCell(m[0], -m[2])])) fx.mist(m, dt)
    const puff = this.clock - this.puffAt > 0.35; if (puff) this.puffAt = this.clock
    if (puff) for (const s of this.stacks) if (Math.hypot(s[0] - cp.x, s[2] - cp.z) < 300 && (!fog || world.explored[team][world.seeCell(s[0], -s[2])])) fx.smoke(s[0], s[1], s[2])
    L.begin()
    // a catapult's stone burns as it flies
    for (const s of world.shots) if (s.kind === 'stone') { const t = Math.min(1, s.t / s.T), x = s.x0 + (s.x1 - s.x0) * t, y = s.y0 + (s.y1 - s.y0) * t, z = s.z0 + (s.z1 - s.z0) * t + 4 * s.arc * t * (1 - t); if (fog && !see[world.seeCell(x, y)]) continue; this.lamps.flame(x, z - 0.1, -y, 1.15, (s.id * 0.37) % 1); this.lamps.glow(x, z + 0.2, -y, 2.6, 0.5); this.lamps.light(x, z, -y, 1.4 * (0.12 + 0.88 * this.day.dark), 14, (s.id * 0.37) % 1) }
    let burning = 0
    this.patches = 0; this.near.length = 0
    for (const b of world.buildings) {
      if (!b.known[team]) continue
      const d = Math.hypot(b.cx - cp.x, -b.cy - cp.z), now = !fog || !!see[world.seeCell(b.cx, b.cy)], c = Math.cos(b.yaw), s = Math.sin(b.yaw)
      if (b.done) {
        // what stands about it: wheat, beasts, dummies
        const rows = d < 190 + 17 ? this.propsOf(b) : null
        if (rows && sphere(fr, b.cx, b.z + 2, -b.cy, 17)) this.dress(rows, d, 0, 0, 0, 0)
        const p = puff && now && d < 300 ? CHIMNEY[b.model] : undefined
        if (p) fx.smoke(b.x + p[0] * c + p[2] * s, b.z + p[1], -b.y - p[0] * s + p[2] * c)
      } else if (b.workers && now && d < R + 60 && rnd() < dt * 5) { const r = BUILDINGS[b.kind], lx = r.w[0] + rnd() * (r.w[1] - r.w[0]), lz = r.d[0] + rnd() * (r.d[1] - r.d[0]); fx.dust(b.x + lx * c + lz * s, b.z + Math.max(0.4, b.built * r.h), -b.y - lx * s + lz * c, 2, 0.8) }
      // smoke under two thirds, fire under one, on the nearest fourteen
      const hp = b.hp / world.maxHp(b), st = this.burns.get(b.id)
      if (b.done && b.kind !== 'mine' && (hp < 0.66 || st?.lit.length) && d < 400 && burning < 14) { burning++; this.burn(b, st, hp, now && d < R + 140, dt) } else if (st && hp >= 0.66) this.burns.delete(b.id)
    }
    if (this.burns.size > 40) for (const id of this.burns.keys()) if (!world.buildings.some((b) => b.id === id)) this.burns.delete(id)
    this.wreckage(dt, cp)
    // the nearest scorch marks, for the walls' own shader
    const near = this.near, U = G.uScorch.value
    if (near.length > SCORCH) { for (const p of near) p.at = (p.x - cp.x) ** 2 + (p.z - cp.z) ** 2; near.sort((a, b) => a.at - b.at) }
    const n = Math.min(SCORCH, near.length)
    for (let i = 0; i < n; i++) { const p = near[i]; U[i].set(p.x, p.y, p.z, p.s * 0.62 * (0.2 + 0.8 * Math.min(1, p.t / 9)) * (p.out < 0 ? 1 : Math.max(0, 1 - p.out / 1.5))) }
    G.uScorchN.value = n
    L.end()
  }

  /** the props of one building, or of one that is going (`f`: how far gone, of `T` seconds; it stood at x, z) */
  private dress(rows: Float32Array, d: number, t: number, T: number, bx: number, bz: number) {
    const L = this.loose, M = this.models, wheat = d < 130 + 17, lw = wheat ? M.level('SM_Wheat', d * 1.4) : 0, sway = d < 62 ? 0.075 : 0
    for (let i = 0, k = 0; i < rows.length; i += 6, k++) {
      const kind = rows[i + 5]; if (!kind && !wheat) continue
      const name = PROP_MODELS[kind]
      L.put(name, kind ? M.level(name, d) : lw, rows[i], rows[i + 1], rows[i + 2], rows[i + 3], rows[i + 4])
      if (!kind) L.look(1, 0, sway)
      if (!T) continue
      const u = clamp((t - (k % 5) * 0.09) / (T - 0.36), 0, 1)
      if (!kind) { const q = ease((u - 0.45) / 0.55); L.look(1 - 0.95 * q, Math.min(1, u / 0.45), sway * (1 - u)).moved(0, -0.35 * q, 0) }           // wheat browns, is flattened, goes under
      else if (kind < 4) L.look(1 - 0.95 * u, 0).moved(0, -0.3 * u, 0)                                                                         // a beast sinks away
      else { const a = Math.min(1, (Math.max(0, t - (k % 5) * 0.09) / 0.55) ** 2), dx = rows[i] - bx, dz = rows[i + 2] - bz, l = Math.hypot(dx, dz) || 1; L.tipped(dx / l, dz / l, 84 * RAD * Math.max(0, a)).moved(0, -0.9 * ease((u - 0.3) / 0.7), 0) }   // a dummy topples from the house
    }
  }

  /** the points of a building that can catch: up to 22 on its roofs, 9 on its walls */
  private kindle(b: Building): Burn {
    const r = BUILDINGS[b.kind], area = (r.w[1] - r.w[0]) * (r.d[1] - r.d[0]), gap = clamp(0.2 * Math.sqrt(area), 2.1, 3.6), c = Math.cos(b.yaw), s = Math.sin(b.yaw), pts: number[] = []
    const put = (lx: number, h: number, lz: number) => pts.push(b.x + lx * c + lz * s, b.z + h, -b.y - lx * s + lz * c)
    const local: number[] = []
    for (let i = 0; i < 90 && local.length < 66; i++) {
      const p = this.scenery.roof(b.model, (i * 0.618 + b.id * 0.173) % 1); if (!p) break
      let ok = true; for (let j = 0; j < local.length; j += 3) if (Math.hypot(local[j] - p[0], local[j + 1] - p[1], local[j + 2] - p[2]) < gap) { ok = false; break }
      if (ok) { local.push(p[0], p[1], p[2]); put(p[0], p[1] + 0.1, p[2]) }
    }
    const roofs = pts.length / 3, W = r.w[1] - r.w[0], D = r.d[1] - r.d[0], round = 2 * (W + D)
    for (let i = 0; i < 9; i++) {
      let u = ((i + 0.37 + (b.id % 7) * 0.11) / 9) * round, h = r.h * (0.22 + 0.3 * (((i * 7 + b.id) % 5) / 4))
      if (u < W) put(r.w[0] + u, h, r.d[0] - 0.15); else if ((u -= W) < D) put(r.w[1] + 0.15, h, r.d[0] + u); else if ((u -= D) < W) put(r.w[1] - u, h, r.d[1] + 0.15); else put(r.w[0] - 0.15, h, r.d[1] - (u - W))
    }
    const st: Burn = { pts: new Float32Array(pts), roofs, used: new Uint8Array(pts.length / 3), lit: [], next: 0, most: clamp(Math.round(0.8 * Math.sqrt(area)), 5, 13), k: clamp(Math.sqrt(area) / 11.5, 0.6, 1.7), top: [b.x, b.z + r.h + 2.3, -b.y], seen: 0 }
    this.burns.set(b.id, st)
    return st
  }
  private burn(b: Building, st: Burn | undefined, hp: number, seen: boolean, dt: number) {
    st ??= this.kindle(b)
    const fx = this.fx, P = st.pts, n = P.length / 3, lit = st.lit
    const want = hp < 0.33 ? Math.round(Math.max(3, 0.35 * st.most) + (st.most - Math.max(3, 0.35 * st.most)) * clamp((0.33 - hp) / 0.27, 0, 1)) : 0
    let alight = 0; for (const p of lit) if (p.out < 0) alight++
    st.next -= dt
    if (alight < want && st.next <= 0 && this.patches + alight < 96 && n) {
      // the first on the roof; each next the nearest free point to those alight (now and then the second nearest)
      let best = -1, second = -1, bd = 1e9, sd = 1e9
      if (!alight) best = st.roofs ? Math.floor(rnd() * st.roofs) : Math.floor(rnd() * n)
      else for (let i = 0; i < n; i++) {
        if (st.used[i]) continue
        let d = 1e9; for (const p of lit) if (p.out < 0) d = Math.min(d, Math.hypot(P[i * 3] - p.x, P[i * 3 + 1] - p.y, P[i * 3 + 2] - p.z))
        if (d < bd) { second = best; sd = bd; best = i; bd = d } else if (d < sd) { second = i; sd = d }
      }
      if (second >= 0 && rnd() < 0.3) best = second
      if (best >= 0 && !st.used[best]) { st.used[best] = 1; lit.push({ x: P[best * 3], y: P[best * 3 + 1], z: P[best * 3 + 2], s: lit.length % 4 === 3 ? 2.9 : 1.8 * (0.85 + 0.3 * rnd()), t: 0, out: -1, seed: rnd(), at: best }); alight++ }
      st.next = alight < 2 ? 0 : 1.1 + rnd() * 1.1
    } else if (alight > want && st.next <= 0) {
      // mended: the last one lit goes out
      for (let i = lit.length - 1; i >= 0; i--) if (lit[i].out < 0) { lit[i].out = 0; break }
      st.next = 0.6
    }
    for (let i = lit.length - 1; i >= 0; i--) { const p = lit[i]; p.t += dt; if (p.out >= 0 && (p.out += dt) > 1.5) { st.used[p.at] = 0; lit.splice(i, 1) } }
    this.patches += lit.length
    if (!seen) return
    if (hp < 0.66 && st.roofs) for (let i = 0; i < Math.min(2, st.roofs); i++) if (rnd() < dt * 3.2) { const j = Math.floor(((i * 0.47 + (b.id % 9) * 0.13) % 1) * st.roofs) * 3; fx.plume(P[j], P[j + 1] + 0.4, P[j + 2], st.k) }
    this.flames(lit, dt, 1)
    if (alight) this.lamps.light(st.top[0], st.top[1], st.top[2], 2.6 * (0.12 + 0.88 * this.day.dark) * Math.min(1, alight / 3), 21, (b.id * 0.31) % 1)
  }
  private flames(lit: Patch[], dt: number, k: number) {
    const thin = Math.min(1, 26 / Math.max(1, this.patches)) * dt
    for (const p of lit) {
      const g = ease(p.t / 1.2) * (p.out < 0 ? 1 : Math.max(0, 1 - p.out / 0.6)) * k
      this.near.push(p)
      if (g <= 0.02) continue
      this.lamps.flame(p.x, p.y + 0.05, p.z, p.s * g, p.seed); this.lamps.glow(p.x, p.y + 0.5 * p.s, p.z, 2.6 * p.s, 0.2 * g)
      this.fx.fire(p.x, p.y + 0.2, p.z, 0.62 * p.s * g, thin)
      if (rnd() < thin * 2.4) this.fx.ember(p.x, p.y + 0.5, p.z)
    }
  }

  /** a blow on a wall: stone or wood by what it is */
  struck(world: World, x: number, y: number, z: number) {
    const b = this.house(world, x, y, 2.2), c = b && stone(b.model) ? STONE : WOOD
    this.fx.chips(x, z, -y, 5, c, 2.4, 0.1); this.fx.dust(x, z, -y, 1, 0.5, b && stone(b.model) ? [0.7, 0.68, 0.64] : [0.72, 0.62, 0.46])
  }
  private house(world: World, x: number, y: number, r: number) { let best: Building | null = null, bd = r; for (const b of world.buildings) { if (Math.abs(b.cx - x) > 30 || Math.abs(b.cy - y) > 30) continue; const d = world.gapTo(b, x, y); if (d < bd) { bd = d; best = b } } return best }
  /** a catapult's burning stone comes down: what flies up is what it struck. True on a building. */
  boom(world: World, x: number, y: number, z: number) {
    const fx = this.fx, m = this.map, wet = m.water(x, y) > m.stand(x, y) + 0.05, night = 1 - 0.28 * this.day.dark
    if (wet) { fx.splash(x, m.water(x, y), -y, 1.7); return false }
    const b = this.house(world, x, y, 1.2)
    if (b) {
      // the house's own wall and roof, and the dust of its roof
      const wall = stone(b.model) ? STONE : WOOD
      fx.chips(x, z + 0.4, -y, 16, wall, 6.5, 0.24); fx.chips(x, z + 0.6, -y, 10, ROOF, 5.5, 0.2); fx.dust(x, z + 0.8, -y, 10, 2.2, [0.6, 0.55, 0.5], 0.45 * night, 2)
    } else {
      const h = m.stand(x, y), c: C3 = h < 2.2 ? [0.78, 0.72, 0.55] : h > 34 ? [0.6, 0.6, 0.6] : [0.56, 0.5, 0.36]       // sand by the sea, stone on the heights, earth between
      fx.chips(x, z + 0.4, -y, 39, [c[0] * 0.7, c[1] * 0.66, c[2] * 0.6], 6.5, 0.24); fx.dust(x, z + 0.3, -y, 16, 2.4, c, 0.5 * night, 2.2); fx.ring(x, z + 0.25, -y, 14, 6.5, c)
    }
    // the fireball, the fire it leaves five seconds, and the dust that hangs after
    fx.fireball(x, z + 0.6, -y)
    this.embers.push({ x, y: z + 0.1, z: -y, t: 0, T: 5, s: 1.5, seed: rnd() })
    for (let i = 0; i < 12; i++) fx.cloud(x, z + 0.6 + rnd() * 1.5, -y, 2 + rnd() * 3, 5 + rnd() * 4, (0.12 + 0.08 * rnd()) * night, DUST, 3.2)
    return !!b
  }

  /** a tree is cut through: it goes over, away from the man who cut it */
  felled(world: World, i: number, x: number, y: number, S: Sound | null) {
    const t = this.scenery.tree(i); if (!t) return
    const k = this.gone.indexOf(i); if (k >= 0) this.gone.splice(k, 1); else this.cut.add(i)
    let dx = rnd() - 0.5, dy = rnd() - 0.5, bd = 36
    for (const u of world.units) { const d = (u.x - t.x) ** 2 + (u.y - t.y) ** 2; if (d < bd && !u.dead) { bd = d; dx = t.x - u.x; dy = t.y - u.y } }
    const l = Math.hypot(dx, dy) || 1
    this.timber.push({ m: t.m, x: t.x, y: t.z, z: -t.y, yaw: t.yaw, s: t.s, h: t.h, dx: dx / l, dz: -dy / l, t: 0, S })
    void x; void y
  }
  /** a tree is no longer there (the view's list of them): if nobody felled it, a house was set on it */
  cleared(i: number) { if (!this.cut.delete(i)) this.gone.push(i) }

  /** a building is gone: its pieces, its props, what still burns in it */
  fall(world: World, b: Building, seen: boolean) {
    const st = this.burns.get(b.id); this.burns.delete(b.id)
    const rows = this.props.get(b.id); this.props.delete(b.id)
    if (!seen || b.kind === 'mine') return
    const team = b.team === ME.team ? 0 : 1, info = this.models.index[b.model], r = BUILDINGS[b.kind], c = Math.cos(b.yaw), s = Math.sin(b.yaw), fx = this.fx
    if (!b.done) { this.slumps.push({ b, t: 0, T: 1.6, top: 0.35 + (info.hi[1] + 0.2) * Math.min(1, b.built), team }); fx.dust(b.cx, b.z + 0.5, -b.cy, 8, 2.2, DUST, 0.4, 4); return }
    if (rows) this.withers.push({ rows, t: 0, T: 4.5, x: b.x, z: -b.y })
    // dust from the middle of all four walls
    for (const [lx, lz] of [[r.w[0], (r.d[0] + r.d[1]) / 2], [r.w[1], (r.d[0] + r.d[1]) / 2], [(r.w[0] + r.w[1]) / 2, r.d[0]], [(r.w[0] + r.w[1]) / 2, r.d[1]]]) fx.dust(b.x + lx * c + lz * s, b.z + r.h * 0.4, -b.y - lx * s + lz * c, 7, 2.8, DUST, 0.45, 2.4)
    fx.chips(b.cx, b.z + r.h * 0.5, -b.cy, 14, stone(b.model) ? STONE : WOOD, 5, 0.3)
    const far = Math.hypot(b.cx - this.eyeX, -b.cy - this.eyeZ) > 300
    let loose = 0; for (const w of this.wrecks) loose += w.pieces.length
    let boxes = PIECES[b.model]
    const grid = !!boxes && this.wrecks.length < 5 && loose + boxes.length / 6 <= 44 && !far
    if (!grid) {
      if (this.wrecks.length >= 8 || loose > 70) { this.slumps.push({ b, t: 0, T: 0.82, top: 1e4, team }); return }
      // too many at once, too far, or no pieces made for it: two to four sections across its longer side
      const n = 2 + Math.floor(rnd() * 3), wide = info.hi[0] - info.lo[0] > info.hi[2] - info.lo[2], a = wide ? 0 : 2
      boxes = []
      for (let i = 0; i < n; i++) { const q = [info.lo[0] - 0.1, -0.2, info.lo[2] - 0.1, info.hi[0] + 0.1, info.hi[1] + 0.2, info.hi[2] + 0.1]; const lo = info.lo[a] - 0.1, d = (info.hi[a] - info.lo[a] + 0.2) / n; q[a] = lo + i * d; q[a + 3] = lo + (i + 1) * d; boxes.push(...q) }
    }
    const pieces: Piece[] = []
    for (let i = 0; i < boxes.length; i += 6) {
      const mx = (boxes[i] + boxes[i + 3]) / 2, my = (boxes[i + 1] + boxes[i + 4]) / 2, mz = (boxes[i + 2] + boxes[i + 5]) / 2, H = clamp(my / r.h, 0, 1), foot = boxes[i + 1] < 0.3
      let dx = mx * c + mz * s, dz = -mx * s + mz * c; const l = Math.hypot(dx, dz)
      if (l < 0.4) { const a = rnd() * 6.283; dx = Math.cos(a); dz = Math.sin(a) } else { dx /= l; dz /= l }
      const v = grid ? (foot ? 3.3 + 1.3 * rnd() : 1.5 + 1.7 * H + 0.8 * rnd()) : 1.1 + 4.2 * H + 0.8 * rnd(), j = (rnd() - 0.5) * 0.7
      pieces.push({
        bi: i, ox: 0, oy: 0, oz: 0, vx: dx * v, vy: grid ? -0.4 + rnd() : (0.4 + 2.2 * H) * (0.6 + 0.4 * rnd()), vz: dz * v, qx: 0, qy: 0, qz: 0, qw: 1, ax: dz + dx * j, az: -dx + dz * j,
        w: (grid ? 45 + 60 * H + 40 * rnd() : 25 + 100 * H) * RAD, wait: grid ? 0.1 * rnd() + 0.1 * H : 0.08 * rnd(),
        rest: Math.max(0.35, Math.min(boxes[i + 3] - boxes[i], boxes[i + 4] - boxes[i + 1], boxes[i + 5] - boxes[i + 2]) * 0.5), gx: b.x + mx * c + mz * s, gy: b.z + my, gz: -b.y - mx * s + mz * c, down: false,
      })
    }
    this.wrecks.push({ b, lod: info.lods.length - 1, t: 0, boxes, pieces, lie: grid ? 3 : 1.8, sink: grid ? 1.2 : 1.4, team, puff: 0 })
    // what burned in it burns on in the wreck some seconds (in four wrecks at most)
    if (st?.lit.length && this.embers.length < 12) for (const p of st.lit.slice(0, 4)) this.embers.push({ x: p.x, y: this.map.stand(p.x, -p.z) + 0.2, z: p.z, t: -1.2, T: 7, s: p.s * 0.7, seed: p.seed })
  }

  private static BASE = [-1e3, -1e3, -1e3, 1e3, 1.1, 1e3]
  private wreckage(dt: number, cp: THREE.Vector3) {
    const L = this.loose, fx = this.fx, map = this.map
    for (let i = this.wrecks.length - 1; i >= 0; i--) {
      const w = this.wrecks[i], b = w.b; w.t += dt
      if (w.t > w.lie + w.sink) { this.wrecks.splice(i, 1); continue }
      const under = ease((w.t - w.lie) / w.sink)
      // its foot goes into the ground from half a second on
      if (w.t < 2.5) L.put(b.model, w.lod, b.x, b.z - 0.02, -b.y, b.yaw, 1, w.team).cut(Life.BASE, 0, false).moved(0, -1.7 * ease((w.t - 0.5) / 2), 0)
      if ((w.puff -= dt) < 0 && w.t < 3.4) { w.puff = 0.3; fx.cloud(b.cx, b.z + 1 + rnd() * 3, -b.cy, 3 + rnd() * 3, 7 + rnd() * 5, 0.13 + 0.06 * rnd(), DUST, 5) }
      for (const p of w.pieces) {
        if (w.t > p.wait && !(p.down && p.vx === 0 && p.vz === 0 && p.vy === 0 && p.w < 0.02)) {
          p.vy -= 9.8 * dt; p.ox += p.vx * dt; p.oy += p.vy * dt; p.oz += p.vz * dt
          const floor = map.stand(p.gx + p.ox, -(p.gz + p.oz)) + p.rest
          if (p.gy + p.oy <= floor) {
            p.oy = floor - p.gy
            if (!p.down) { p.down = true; if (p.vy < -2) fx.dust(p.gx + p.ox, floor - p.rest + 0.2, p.gz + p.oz, 3, 1.6, DUST, 0.34, p.rest + 0.4) }
            p.vy = p.vy < -1.5 ? -p.vy * 0.12 : 0
            const v = Math.hypot(p.vx, p.vz), k = v > 0.05 ? Math.max(0, v - (2.2 + 2.5 * v) * dt) / v : 0; p.vx *= k; p.vz *= k; p.w *= Math.exp(-3.2 * dt)
          }
          const h = p.w * dt * 0.5, sn = Math.sin(h), cs = Math.cos(h), l = Math.hypot(p.ax, p.az) || 1, ax = (p.ax / l) * sn, az = (p.az / l) * sn, { qx, qy, qz, qw } = p
          p.qx = cs * qx + ax * qw - az * qy; p.qy = cs * qy + az * qx - ax * qz; p.qz = cs * qz + az * qw + ax * qy; p.qw = cs * qw - ax * qx - az * qz
        }
        L.put(b.model, w.lod, b.x, b.z - 0.02, -b.y, b.yaw, 1, w.team).cut(w.boxes, p.bi).moved(p.ox, p.oy - under * (2 * p.rest + 0.8), p.oz).turned(p.qx, p.qy, p.qz, p.qw)
      }
    }
    for (let i = this.slumps.length - 1; i >= 0; i--) {
      const w = this.slumps[i], b = w.b; w.t += dt
      if (w.t >= w.T) { this.slumps.splice(i, 1); continue }
      const k = w.t / w.T, info = this.models.index[b.model]
      L.put(b.model, info.lods.length - 1, b.x, b.z - 0.02, -b.y, b.yaw, 1, w.team).cut([-1e3, -1e3, -1e3, 1e3, w.top, 1e3], 0, false).moved(0, -Math.min(w.top, info.hi[1]) * k * k, 0)
    }
    for (let i = this.withers.length - 1; i >= 0; i--) {
      const w = this.withers[i]; w.t += dt
      if (w.t >= w.T) { this.withers.splice(i, 1); continue }
      this.dress(w.rows, Math.hypot(w.x - cp.x, w.z - cp.z), w.t, w.T, w.x, w.z)
    }
    // trees going over: 1.1 s, sinking a third of their height at the last
    for (let i = this.timber.length - 1; i >= 0; i--) {
      const t = this.timber[i]; t.t += dt
      const u = t.t / 1.1
      if (u >= 1) {
        for (let k = 0; k < 4; k++) { const a = t.h * (0.4 + 0.2 * k); fx.dust(t.x + t.dx * a, map.stand(t.x + t.dx * a, -(t.z + t.dz * a)) + 0.3, t.z + t.dz * a, 3, 1.6, [0.7, 0.66, 0.52], 0.34, 1) }
        t.S?.at('collapse', t.x, -t.z, 0.22, 1.1, 50)
        this.timber.splice(i, 1); continue
      }
      L.put(t.m, this.models.level(t.m, Math.hypot(t.x - cp.x, t.z - cp.z)), t.x, t.y, t.z, t.yaw, t.s).tipped(t.dx, t.dz, 86 * RAD * Math.min(1, 1.15 * u * u)).moved(0, -0.35 * t.h * clamp((u - 0.6) / 0.4, 0, 1), 0)
    }
    while (this.gone.length) { const t = this.scenery.tree(this.gone.pop()!); if (t && Math.hypot(t.x - cp.x, -t.y - cp.z) < 260) fx.dust(t.x, t.z + 1, -t.y, 6, 2, [0.7, 0.66, 0.52], 0.4, 1.4) }
    for (let i = this.embers.length - 1; i >= 0; i--) {
      const e = this.embers[i]; e.t += dt
      if (e.t >= e.T) { this.embers.splice(i, 1); continue }
      if (e.t < 0) continue
      const g = Math.min(1, e.t * 2, (e.T - e.t) / 1.5), s = e.s * g
      this.lamps.flame(e.x, e.y, e.z, s, e.seed); fx.fire(e.x, e.y + 0.15, e.z, 0.6 * s, dt * 0.6)
      this.lamps.light(e.x, e.y + 1.2, e.z, 1.5 * g * (0.12 + 0.88 * this.day.dark) * 0.7, 14, e.seed)
    }
  }
}
const _s = { center: { x: 0, y: 0, z: 0 }, radius: 0 }
function sphere(fr: THREE.Frustum, x: number, y: number, z: number, r: number) { _s.center.x = x; _s.center.y = y; _s.center.z = z; _s.radius = r; return fr.intersectsSphere(_s as unknown as THREE.Sphere) }
