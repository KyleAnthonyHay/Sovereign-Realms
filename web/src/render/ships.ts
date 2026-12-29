// The ships on the water: hulls that heave, roll and go down, and their gangplanks.
import * as THREE from 'three'
import { ME } from '../core/me.ts'
import type { Ship } from '../sim/fleet.ts'
import type { Unit, World } from '../sim/world.ts'
import { Batch, MODEL_FS, UNPACK, WIND, type Models } from './models.ts'
import type { Fx } from './fx.ts'
import type { SeaFx } from './seafx.ts'
import { Wrecks } from './wrecks.ts'
import { material } from './shade.ts'

// iA: place and heading; iB: pitch (bow up), roll (starboard down), team, stretch along x
const VS = UNPACK + WIND + /* glsl */ `
attribute vec4 iA; attribute vec4 iB;
varying vec3 wP, wN, oP, oN; varying vec4 vT; varying vec4 vI; varying float vF;
vec3 spin(vec3 p){
  float a = cos(iB.y), b = sin(iB.y); p = vec3(p.x, p.y * a - p.z * b, p.y * b + p.z * a);
  a = cos(iB.x); b = sin(iB.x); p = vec3(p.x * a - p.y * b, p.x * b + p.y * a, p.z);
  a = cos(iA.w); b = sin(iA.w); return vec3(p.x * a + p.z * b, p.y, -p.x * b + p.z * a);
}
void main(){
  vec3 p = vPos(), n = vNor(); int f = vFlag();
  oP = p; oN = n; vF = 0.; vec3 t = vTint(); vT = vec4(f >= 2 ? t : t * t, vSlot()); vI = vec4(1., iB.z, 1., 0.);
  p.x *= iB.w; vec3 q = spin(p) + iA.xyz;
  // her sails and pennants in the wind, from the yards they hang on
  float sw = vSway(); if (sw > 0. && vSlot() == S_CLOTH) { float w = sw * .09 * (1. - smoothstep(45., 60., distance(q, cameraPosition))); if (w > 0.) q = waved(q, w, sw); }
  wP = q; wN = spin(n);
  gl_Position = projectionMatrix * viewMatrix * vec4(q, 1.);
}`
const D = Math.PI / 180, DROP = 0.3
interface Pose { x: number; y: number; yaw: number; heave: number; pitch: number; roll: number; calm: number; plank: number; landed: boolean; side: number; foam: number; gone: number; sunk?: boolean }

export class ShipsView {
  private models: Models
  private view = new Map<string, Batch>()
  private cast = new Map<string, Batch>()
  private mats = new Map<number, { main: THREE.ShaderMaterial; depth: THREE.ShaderMaterial }>()
  private scene: THREE.Scene
  private shadow: THREE.Scene
  private poses = new Map<number, Pose>()
  private sp = new THREE.Sphere()
  hasCasters = false
  sea: SeaFx | null = null
  readonly wrecks: Wrecks
  /** the ship whose inside a hero walks: she is drawn whole */
  inside = 0
  constructor(models: Models, scene: THREE.Scene, shadow: THREE.Scene) {
    this.models = models; this.scene = scene; this.shadow = shadow; this.wrecks = new Wrecks(models)
    for (const n of ['SM_TroopShip', 'SM_Galleon', 'SM_Transport', 'SM_ScoutBoat', 'SM_TroopShip_Gangplank']) { const l = models.index[n].lods.length - 1; this.batch(false, n, l); this.batch(true, n, l) }
  }
  private batch(depth: boolean, n: string, l: number) {
    const set = depth ? this.cast : this.view, k = n + l
    let b = set.get(k)
    if (!b) {
      const step = this.models.index[n].step
      let m = this.mats.get(step)
      if (!m) this.mats.set(step, (m = material(VS, MODEL_FS, { uniforms: { uStep: { value: step } }, defines: { ...this.models.defines(), TEAM: 1 }, side: THREE.DoubleSide })))
      b = new Batch(this.models.geometry(n, l), depth ? m.depth : m.main); set.set(k, b); (depth ? this.shadow : this.scene).add(b.mesh)
    }
    return b
  }
  fresh() { this.poses.clear(); this.wrecks.fresh() }

  /** how high she rides just now */
  heave(s: Ship) { return this.poses.get(s.id)?.heave ?? 0 }
  /** how the deck under a rider's feet stands off its still place, in metres up */
  lift(world: World, u: Unit) {
    const r = u.rider, p = r && this.poses.get(r.ship), s = r && (world.ship(r.ship) ?? world.ships.find((q) => q.id === r.ship))
    if (!r || !p || !s) return 0
    const off = Math.max(0, Math.abs(r.y) - s.plan.hb + 0.3), w = r.deck ? 1 : Math.max(0, 1 - off / 3)
    return (p.heave + r.x * Math.sin(p.pitch) - r.y * Math.sin(p.roll)) * w
  }

  /** her lamps, for the dark */
  lights(world: World, put: (x: number, y: number, z: number, seed: number) => void) {
    for (const s of world.ships) {
      if (s.dead || (s.team !== ME.team && !world.spots1(ME.team, s.x, s.y))) continue
      const p = this.poses.get(s.id); if (!p) continue
      // Match spin() in the hull shader, including the order of the rotations.
      const c = Math.cos(p.yaw), q = Math.sin(p.yaw), a = Math.cos(p.roll), b = Math.sin(p.roll), h = Math.cos(p.pitch), t = Math.sin(p.pitch)
      ;(this.models.index[s.plan.model].lights ?? []).forEach(([x, y, z], i) => {
        const up = y * a - z * b, side = y * b + z * a, along = x * h - up * t
        put(p.x + along * c + side * q, p.heave + x * t + up * h, -p.y - along * q + side * c, (s.id * 0.23 + i * 0.173) % 1)
      })
    }
  }

  private pose(s: Ship, now: number, dt: number): Pose {
    let p = this.poses.get(s.id)
    if (!p) this.poses.set(s.id, (p = { x: s.x, y: s.y, yaw: s.yaw, heave: 0, pitch: 0, roll: 0, calm: 100, plank: s.landed ? 1 : 0, landed: s.landed, side: 1, foam: 0, gone: 0 }))
    if (s.landed && !p.landed) { p.calm = 0; p.plank = 0; p.gone = 0 }
    p.landed = s.landed; p.calm += dt; p.plank += dt; if (s.planks[0]) p.side = s.planks[0].side
    const t = now + ((s.id % 97) * 0.37) % 6, way = Math.min(1, Math.abs(s.speed) / s.plan.cruise), set = Math.exp(-3.2 * p.calm)
    p.heave = 0.05 * Math.sin(t * 0.9) + 0.03 * way * Math.sin(t * 1.7) - 0.09 * set * Math.cos(p.calm * 8)
    p.roll = ((0.8 + 0.9 * way) * Math.sin(t * 0.7 + 1) + 2.6 * set * Math.cos(p.calm * 9) * p.side) * D
    p.pitch = (0.35 + 0.5 * way) * Math.sin(t * 0.55) * D
    if (s.dead) { const q = Math.min(1, Math.max(0, (now - s.dead) / 6)); p.pitch -= 18 * D * q; p.roll += 9 * D * q; p.heave = -9 * q * q }
    return p
  }

  update(world: World, k: number, dt: number, cam: THREE.PerspectiveCamera, fr: THREE.Frustum, detail: number, shadowFr: THREE.Frustum, fx: Fx) {
    for (const b of this.view.values()) b.clear()
    for (const b of this.cast.values()) b.clear()
    this.hasCasters = false
    const now = world.time - (1 - k) * 0.05, sp = this.sp, cp = cam.position
    for (const s of world.ships) {
      const p = this.pose(s, now, dt)
      if (s.team !== ME.team && !world.spots1(ME.team, s.x, s.y)) continue
      const x = s.px + (s.x - s.px) * k, y = s.py + (s.y - s.py) * k
      let dy = s.yaw - s.pyaw; if (dy > Math.PI) dy -= 2 * Math.PI; if (dy < -Math.PI) dy += 2 * Math.PI
      const yaw = s.pyaw + dy * k, z = p.heave, team = s.team === ME.team ? 0 : 1, n = s.plan.model
      p.x = x; p.y = y; p.yaw = yaw
      sp.center.set(x, 7, -y); sp.radius = s.plan.stemX + 7
      const d = cp.distanceTo(sp.center), vis = fr.intersectsSphere(sp)
      if (s.hp < s.plan.hp * 0.7 && !s.dead) this.wrecks.ask()
      if (s.hp < s.plan.hp * 0.35 && d < 130 && this.wrecks.ready) for (const w of ['', 'A', 'B']) this.models.need(`${n}_Wreck${w}`, d)
      if (s.dead && !p.sunk) { p.sunk = true; if (d < 300 && now - s.dead < 1) this.wrecks.part(s, x, y, z, yaw, team) }
      let m = this.wrecks.hull(s); if (this.inside === s.id && m === 'SM_Transport' && this.models.index.SM_Transport_Whole) m = 'SM_Transport_Whole'
      if (vis) this.batch(false, m, this.models.level(m, d / detail)).add(x, z, -y, yaw, p.pitch, p.roll, team, 1)
      if (shadowFr.intersectsSphere(sp)) { this.batch(true, n, this.models.index[n].lods.length - 1).add(x, z, -y, yaw, p.pitch, p.roll, team, 1); this.hasCasters = true }
      const c = Math.cos(yaw), q = Math.sin(yaw)
      // (the gangplank slaps down: a little water, outside her side)
      if (s.planks.length && !p.gone && p.plank > DROP * 0.8) { p.gone = 1; if (d < 200 && dt > 0 && p.calm < 2) for (const g of s.planks) { const [gx, gy] = s.plan.gates[g.gate], ly = g.side * (gy + 0.7); if (world.map.water(x + c * gx + q * ly, y + q * gx - c * ly) > -50) fx.splash(x + c * gx + q * ly, 0.05, -(y + q * gx - c * ly), 0.45) } }
      for (const g of s.planks) {
        const [gx, gy, gz] = s.plan.gates[g.gate], ly = g.side * (gy - 0.25)
        const sx = x + c * gx + q * ly, sy = y + q * gx - c * ly, sz = gz + 0.03 + z + gx * Math.sin(p.pitch) - ly * Math.sin(p.roll)
        const ex = g.x - sx, ey = g.y - sy, ez = g.z + 0.04 - sz, flat = Math.hypot(ex, ey), len = Math.max(0.6, Math.hypot(flat, ez)), up = 1 - Math.min(1, p.plank / DROP)
        const at = [sx, sz, -sy, Math.atan2(ey, ex), Math.atan2(ez, flat) + 75 * D * up * up, 0, team, len / 4] as const
        if (vis) this.batch(false, 'SM_TroopShip_Gangplank', this.models.level('SM_TroopShip_Gangplank', d / detail)).add(...at)
        if (d < 120) this.batch(true, 'SM_TroopShip_Gangplank', this.models.index.SM_TroopShip_Gangplank.lods.length - 1).add(...at)
      }
      if (dt <= 0) continue
      const age = s.dead ? now - s.dead : 0
      if (!s.dead || age < 8) this.sea?.hull(s, x, y, yaw, d, dt, s.dead ? 1 - age / 8 : 0)
      if (!s.dead || age > 8 || d > 320) continue
      // as she goes down: bubbles and foam over her for eight seconds; the sea closes over her stern, her waist, her bow
      const hl = (s.plan.stemX - s.plan.sternX) / 2, mid = (s.plan.stemX + s.plan.sternX) / 2
      p.foam += dt * 13 * (1 - age / 8)
      while (p.foam > 1) { p.foam--; const a = mid + (Math.random() * 2 - 1) * hl * 0.85, b = (Math.random() * 2 - 1) * s.plan.hb * 0.9, X = x + c * a + q * b, Y = y + q * a - c * b; if (Math.random() < 0.4) this.sea?.rings.ring(X, 0.02, -Y, 0.3, 1.3 + Math.random(), 1.6, 0.7, 1); else fx.drops(X, 0.05, -Y, 2, 1.6, 0, 0) }
      const T = [[0.5, -0.75, 2.2], [2.6, 0, 1.4], [4.4, 0.6, 2.2]]
      while (p.gone < 10 || p.gone - 10 < T.length) { if (p.gone < 10) p.gone = 10; const e = T[p.gone - 10]; if (age < e[0]) break; p.gone++; fx.splash(x + c * (mid + hl * e[1]), 0.05, -(y + q * (mid + hl * e[1])), e[2]) }
    }
    if (dt > 0) this.wrecks.update(world, dt, fx, (m, x, y, z, yaw, pitch, roll, team, size) => {
      sp.center.set(x, y, z); sp.radius = 12
      if (fr.intersectsSphere(sp)) this.batch(false, m, this.models.level(m, cp.distanceTo(sp.center) / detail)).add(x, y, z, yaw, pitch, roll, team, size)
      if (shadowFr.intersectsSphere(sp)) { this.batch(true, m, this.models.index[m].lods.length - 1).add(x, y, z, yaw, pitch, roll, team, size); this.hasCasters = true }
    })
    for (const b of this.view.values()) b.done()
    for (const b of this.cast.values()) b.done()
    if (this.poses.size > world.ships.length + 12) for (const id of this.poses.keys()) if (!world.ships.some((s) => s.id === id)) this.poses.delete(id)
  }
}
