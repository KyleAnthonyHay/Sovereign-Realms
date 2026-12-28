// The farmhands: on every finished farm a woman with a sickle and a man with a rake. They belong to no side, cannot be chosen
// or hurt, and go when the farm falls or changes hands. Only for the eye. What they do and how they move is the original's
// (VLFarmer.cpp; FarmSpots and TickFarmhands in VLConstruction.cpp).
import { ME } from '../core/me.ts'
import * as THREE from 'three'
import type { Building, World } from '../sim/world.ts'
import type { Lamps } from './lamps.ts'
import type { Life } from './life.ts'
import { Batch, type Model, type Models } from './models.ts'
import { G, material } from './shade.ts'
import { UNIT_FS, UNIT_VS } from './troops.ts'

const NAMES = ['U_FarmerWoman', 'U_FarmerMan'], RAD = Math.PI / 180, IDLE = 0, WALK = 8, WORK = 24, NW = [24, 48], CYCLE = [1.2, 3.2], REACH = 0.6, TOOL = 0.856
/** the farmhouse doors, in the model's own axes (x, z): the original's GBuildingDoors */
const DOOR: Record<string, [number, number]> = { SM_Farmstead: [0, -2.75], SM_Farmstead_A: [0, -2.75], SM_Farmstead_B: [4.5, -2.75], SM_Farmstead_C: [-6, -2.75] }
const smooth = (x: number) => { x = Math.min(1, Math.max(0, x)); return x * x * (3 - 2 * x) }
const X = new THREE.Vector3(1, 0, 0), Y = new THREE.Vector3(0, 1, 0), Z = new THREE.Vector3(0, 0, 1)
const q = (x: number, y = 0, z = 0) => new THREE.Quaternion().setFromAxisAngle(Y, y).multiply(new THREE.Quaternion().setFromAxisAngle(X, x)).multiply(new THREE.Quaternion().setFromAxisAngle(Z, z))
type Pose = Record<string, THREE.Quaternion | number | undefined>

/** how a hand stands in one row of its picture: turns by bone (about x: forward), `rise` of the whole, `lift` of the rake's head */
function pose(man: boolean, row: number): Pose {
  if (row < WALK) { const b = Math.sin((row / 8) * 6.283) * 0.02; return { Chest: q(0.015 + b), Head: q(-b, Math.sin((row / 8) * 6.283) * 0.1), ArmL: q(b * 2 - 0.02, 0, 0.09), ArmR: q(-b * 2, 0, -0.09), LegL: q(0, 0, 0.05), LegR: q(0, 0, -0.05) } }
  if (row < WORK) {
    const p = ((row - WALK) / 16) * 6.283, l = Math.sin(p) * 0.52, a = Math.sin(p) * 0.42
    return {
      rise: Math.abs(Math.cos(p)) * 0.035 - 0.02, Body: q(0.06, Math.sin(p) * 0.07), Chest: q(0.01, -Math.sin(p) * 0.14), Head: q(-0.04, Math.sin(p) * 0.07),
      LegL: q(-l, 0, 0.03), LegR: q(l, 0, -0.03), ShinL: q(Math.max(0, Math.cos(p + 0.5)) * 0.7 + 0.08), ShinR: q(Math.max(0, -Math.cos(p + 0.5)) * 0.7 + 0.08),
      ArmL: man ? q(-0.14, 0, 0.1) : q(a * 0.6, 0, 0.1), ArmR: man ? q(-a * 0.8, 0, -0.12) : q(-0.06, 0, -0.08), ForeL: q(-0.12), ForeR: q(-0.1),
    }
  }
  const u = (row - WORK) / NW[+man]
  let waist: number, bend: number, raise: number, sweep: number, raiseR = 0, lift = 0
  if (!man) {
    // the sickle: bent over the row, a quick cut from out on her left across to her right, the hand brought back
    const cut = u < 0.3 ? smooth(u / 0.3) : 1 - smooth((u - 0.3) / 0.7)
    waist = 14; bend = 28 + 4 * cut; raise = 48 + 14 * cut; sweep = -32 + 66 * cut
  } else {
    // the rake: a lift and a reach forward, then three short pulls back toward his feet, a little lean into each
    const t = u * CYCLE[1], far = 42, near = 6
    let pull = 0
    if (t < REACH) { const s = t / REACH; raise = near + (far - near) * smooth(s); lift = 0.16 * Math.sin(Math.PI * s) }
    else {
      const stroke = (CYCLE[1] - REACH) / 3, k = Math.min(2, Math.floor((t - REACH) / stroke)), s = (t - REACH - k * stroke) / stroke, drag = smooth(s / 0.6)
      const from = far + (near - far) * (k / 3), to = far + (near - far) * ((k + 1) / 3)
      raise = from + (to - from) * drag; pull = s < 0.6 ? Math.sin((Math.PI * s) / 0.6) : 0
    }
    waist = 12 + 4 * pull; bend = 10 + 6 * pull + 0.15 * raise; sweep = 6; raiseR = 12 + 0.6 * raise
  }
  return { Body: q(waist * RAD), Chest: q(bend * RAD), ArmL: q(-raise * RAD, -sweep * RAD), ...(man ? { ArmR: q(-raiseR * RAD), lift, tool: 1 } : {}), LegL: q(0, 0, 0.05), LegR: q(0, 0, -0.05) }
}

/** the poses of one of them, a row each: idle 8, walk 16, then its work */
function bake(model: Model, man: boolean) {
  const bones = model.bones!, nb = bones.length, W = nb * 3, H = WORK + NW[+man], data = new Float32Array(W * H * 4)
  const M = bones.map(() => new THREE.Matrix4()), R = bones.map(() => new THREE.Quaternion()), v = new THREE.Vector3(), root = new THREE.Matrix4(), one = new THREE.Quaternion(), tool = bones.findIndex((b) => b.name === 'Pitchfork')
  for (let row = 0; row < H; row++) {
    const ps = pose(man, row); root.identity().setPosition(0, (ps.rise as number) ?? 0, 0)
    for (let b = 0; b < nb; b++) {
      // (parents come before their children in the list)
      const k = bones[b], par = k.parent, pp = par >= 0 ? bones[par].pivot : [0, 0, 0], own = ps[k.name] as THREE.Quaternion | undefined
      v.set(k.pivot[0] - pp[0], k.pivot[1] - pp[1], k.pivot[2] - pp[2]).applyMatrix4(par >= 0 ? M[par] : root)
      R[b].copy(par >= 0 ? R[par] : one); if (own) R[b].multiply(own)
      if (b === tool && ps.tool) {
        // the rake about its grip, so that its head rests on the ground ahead, a little in toward his middle
        const drop = Math.min(TOOL * 0.98, Math.max(0, v.y - 0.04 - (ps.lift as number))), ahead = Math.sqrt(TOOL * TOOL - drop * drop)
        R[b].setFromUnitVectors(Y, new THREE.Vector3(-0.22 * ahead, -drop, ahead).normalize())
      }
      M[b].makeRotationFromQuaternion(R[b]).setPosition(v)
      const m = M[b].elements, o = (row * W + b * 3) * 4
      for (let r = 0; r < 3; r++) { data[o + r * 4] = m[r]; data[o + r * 4 + 1] = m[4 + r]; data[o + r * 4 + 2] = m[8 + r]; data[o + r * 4 + 3] = m[12 + r] }
    }
  }
  const tex = new THREE.DataTexture(data, W, H, THREE.RGBAFormat, THREE.FloatType); tex.magFilter = tex.minFilter = THREE.NearestFilter; tex.needsUpdate = true
  return tex
}

const FIELD = 0, STORE = 1, DOORS = 2, WALKS = 0, WORKS = 1, RESTS = 2, ENDS = 3
interface Hand { man: boolean; x: number; y: number; yaw: number; want: number; step: number; where: number; at: number; tx: number; ty: number; until: number; t0: number; rate: number; row: number; phase: number; seed: number }
interface Crew { team: number; b: Building; field: number[]; cx: number; cy: number; door: [number, number]; store: [number, number]; fx: number; fy: number; hands: Hand[] }

export class Farmhands {
  hasCasters = false
  private crews = new Map<number, Crew>()
  private mats: { main: THREE.Material; depth: THREE.Material }[] = []
  private view = new Map<string, Batch>()
  private cast = new Map<string, Batch>()
  private models: Models
  private scene: THREE.Object3D
  private shadow: THREE.Object3D
  private clock = 0
  private tick = 0
  private sp = new THREE.Sphere()
  constructor(models: Models, scene: THREE.Object3D, shadow: THREE.Object3D) {
    this.models = models; this.scene = scene; this.shadow = shadow
    for (const [i, n] of NAMES.entries()) {
      const m = models.index[n]; if (!m?.bones) continue
      this.mats[i] = material(UNIT_VS, UNIT_FS, { uniforms: { uStep: { value: m.step }, uPose: { value: bake(m, i === 1) }, uPivot: { value: m.bones.map((b) => new THREE.Vector3(...b.pivot)) } }, defines: { PIV: m.bones.length } })
    }
  }
  fresh() { this.crews.clear() }
  private batch(set: Map<string, Batch>, i: number, l: number, depth: boolean) {
    const k = i + '|' + l
    let b = set.get(k)
    if (!b) { const m = this.mats[i]; b = new Batch(this.models.geometry(NAMES[i], l), depth ? m.depth : m.main, true); set.set(k, b); (depth ? this.shadow : this.scene).add(b.mesh) }
    return b
  }
  /** where a farm's hands go: its door, the rows of its wheat, the store by the door on the side away from the wheat */
  private crew(b: Building, life: Life): Crew | null {
    const rows = life.propsOf(b), d = DOOR[b.model]; if (!rows || !d) return null
    const c = Math.cos(b.yaw), s = Math.sin(b.yaw), at = (lx: number, lz: number): [number, number] => [b.x + lx * c + lz * s, b.y + lx * s - lz * c]
    const field: number[] = []
    let sx = 0, sy = 0, n = 0, lx = 0
    for (let i = 0, k = 0; i < rows.length; i += 6) { if (rows[i + 5]) continue; sx += rows[i]; sy -= rows[i + 2]; n++; if (k++ % 3 === 0) field.push(rows[i], -rows[i + 2]) }
    if (!n) return null
    sx /= n; sy /= n; lx = (sx - b.x) * c + (sy - b.y) * s
    const door = at(d[0], d[1] + 1.1), store = at(d[0] + (lx > d[0] ? -3 : 3), d[1] + 1.3), side = at(1, 0), hands: Hand[] = []
    for (let i = 0; i < 2; i++) hands.push({ man: i === 1, x: door[0] + (side[0] - b.x) * (i ? 0.6 : -0.6), y: door[1] + (side[1] - b.y) * (i ? 0.6 : -0.6), yaw: Math.atan2(-c, s), want: 0, step: ENDS, where: DOORS, at: -1, tx: 0, ty: 0, until: this.clock + Math.random() * 1.5, t0: 0, rate: 1, row: 0, phase: Math.random(), seed: Math.random() })
    return { team: b.team, b, field, cx: sx, cy: sy, door, store, fx: s, fy: -c, hands }
  }
  private next(k: Crew, h: Hand) {
    const r = Math.random(), F = k.field.length / 2
    let to = FIELD
    if (h.where === FIELD) to = h.man ? (r < 0.4 ? FIELD : r < 0.8 ? STORE : DOORS) : r < 0.62 ? FIELD : r < 0.84 ? STORE : DOORS
    else if (h.where === STORE) to = h.man && r < 0.3 ? DOORS : FIELD
    else to = h.man && r < 0.35 ? STORE : FIELD
    if (to === FIELD) {
      // most often one of the three rows nearest the one it is at
      let pick = Math.floor(Math.random() * F)
      if (h.where === FIELD && h.at >= 0 && F > 1 && Math.random() < 0.7) {
        const fx = k.field[h.at * 2], fy = k.field[h.at * 2 + 1], order: number[] = []
        for (let i = 0; i < F; i++) if (i !== h.at) order.push(i)
        order.sort((a, b) => (k.field[a * 2] - fx) ** 2 + (k.field[a * 2 + 1] - fy) ** 2 - (k.field[b * 2] - fx) ** 2 - (k.field[b * 2 + 1] - fy) ** 2)
        pick = order[Math.floor(Math.random() * Math.min(3, order.length))]
      } else if (pick === h.at && F > 1) pick = (pick + 1) % F
      h.at = pick; h.tx = k.field[pick * 2]; h.ty = k.field[pick * 2 + 1]
    } else { const p = to === STORE ? k.store : k.door; h.tx = p[0] + (h.man ? 0.3 : -0.3) * k.fy; h.ty = p[1] - (h.man ? 0.3 : -0.3) * k.fx }
    h.where = to; h.step = WALKS
  }
  private arrive(k: Crew, h: Hand) {
    let fx = -k.fx, fy = -k.fy
    if (h.where === FIELD) { fx = k.cx - h.x; fy = k.cy - h.y; if (fx * fx + fy * fy < 2.25) { fx = k.fx; fy = k.fy } }
    h.want = Math.atan2(fy, fx) + (h.where === FIELD ? (Math.random() * 70 - 35) * RAD : 0)
    if (h.where === FIELD || (h.man && h.where === STORE)) { h.step = WORKS; h.t0 = this.clock + 0.25; h.rate = 0.9 + Math.random() * 0.2; h.until = this.clock + 5 + Math.random() * 4 }
    else { h.step = RESTS; h.until = this.clock + 2 + Math.random() * 2 }
  }

  update(world: World, life: Life, dt: number, cam: THREE.Camera, fr: THREE.Frustum, sfr: THREE.Frustum, lamps: Lamps, light: number) {
    this.clock += dt; this.hasCasters = false
    for (const b of this.view.values()) b.clear(); for (const b of this.cast.values()) b.clear()
    if (!this.mats.length) return
    // who has hands: every finished farm that stands (looked over once a second)
    if (this.tick++ % 60 === 0) {
      for (const [id, k] of this.crews) if (k.b.dead || k.b.team !== k.team || !k.b.done) this.crews.delete(id)
      for (const b of world.buildings) if (b.kind === 'farm' && b.done && !b.dead && !this.crews.has(b.id)) { const k = this.crew(b, life); if (k) this.crews.set(b.id, k) }
    }
    const cp = cam.position, sp = this.sp, fog = world.sight[ME.team], burn = 1 - smooth((light - 0.25) / 0.4)
    for (const k of this.crews.values()) {
      const b = k.b
      if (b.dead) continue
      const far = Math.hypot(b.cx - cp.x, -b.cy - cp.z)
      if (far > 230 || !b.known[ME.team]) continue
      for (const h of k.hands) {
        const man = +h.man
        let a = IDLE, c = IDLE, mix = 0
        if (h.step === WALKS) {
          const dx = h.tx - h.x, dy = h.ty - h.y, l = Math.hypot(dx, dy), go = 2.4 * dt
          if (l <= go) { h.x = h.tx; h.y = h.ty; this.arrive(k, h) } else { h.x += (dx / l) * go; h.y += (dy / l) * go; h.want = Math.atan2(dy, dx) }
          h.phase = (h.phase + dt * 1.25) % 1
          const f = h.phase * 16; a = WALK + Math.floor(f); c = WALK + ((Math.floor(f) + 1) % 16); mix = f - Math.floor(f)
        } else if (h.step === WORKS) {
          const t = this.clock - h.t0, n = NW[man]
          if (t < 0.45) { c = WORK; mix = smooth(t / 0.45) }
          else { const f = ((((t - 0.45) * h.rate) / CYCLE[man]) % 1) * n; a = WORK + Math.floor(f); c = WORK + ((Math.floor(f) + 1) % n); mix = f - Math.floor(f); h.row = mix > 0.5 ? c : a }
          if (this.clock >= h.until) { h.step = ENDS; h.until = this.clock + 0.35; if (t < 0.45) h.row = WORK }
        } else if (h.step === ENDS) {
          // out of the work, then on
          if (h.row) { a = h.row; mix = smooth(1 - (h.until - this.clock) / 0.35) }
          if (this.clock >= h.until) { h.row = 0; this.next(k, h) }
        } else {
          const f = ((this.clock * 0.33 + h.seed) % 1) * 8; a = Math.floor(f); c = (a + 1) % 8; mix = f - a
          if (this.clock >= h.until) { h.step = ENDS; h.row = 0; h.until = this.clock }
        }
        // (it turns at 300 degrees a second)
        let d = h.want - h.yaw; while (d > Math.PI) d -= 2 * Math.PI; while (d < -Math.PI) d += 2 * Math.PI
        h.yaw += Math.max(-300 * RAD * dt, Math.min(300 * RAD * dt, d))
        if (G.uSightOn.value > 0.5 && !fog[world.seeCell(h.x, h.y)]) continue
        const z = Math.max(b.z, world.map.stand(h.x, h.y))
        sp.center.set(h.x, z + 0.9, -h.y); sp.radius = 1.3
        const seen = fr.intersectsSphere(sp), shade = far < 120 && sfr.intersectsSphere(sp)
        if (!seen && !shade) continue
        const l = this.models.level(NAMES[man], cp.distanceTo(sp.center)), yaw = h.yaw + Math.PI / 2
        const write = (q: Batch) => { const o = q.add(h.x, z, -h.y, yaw, a, c, mix, 0), C = q.c!; C[o] = 1; C[o + 1] = 0; C[o + 2] = 0; C[o + 3] = 0 }
        if (seen) write(this.batch(this.view, man, l, false))
        if (shade) { write(this.batch(this.cast, man, this.models.index[NAMES[man]].lods.length - 1, true)); this.hasCasters = true }
        // by night she carries a torch, and his lantern is lit
        if (burn > 0.02 && seen && far < 150) {
          const s = Math.sin(yaw), co = Math.cos(yaw)
          if (h.man) { lamps.glow(h.x - s * 0.39 + co * 0.32, z + 1.1, -h.y - co * 0.39 - s * 0.32, 0.5, 0.3 * burn); lamps.light(h.x, z + 1.15, -h.y, 0.34 * burn, 7.5, h.seed, true) }
          else lamps.torch(h.x - co * 0.36 + s * 0.12, z + 1.02, -h.y + s * 0.36 + co * 0.12, yaw, h.step === WORKS ? 0.2 : 1, burn, 0, 0, h.seed)
        }
      }
    }
    for (const b of this.view.values()) b.done(); for (const b of this.cast.values()) b.done()
  }
}
