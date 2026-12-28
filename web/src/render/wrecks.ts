// A ship sunk in a fight breaks up: her hull with a hole in it goes down, two pieces of her break off to one side, bob and
// sink (after UVLWaterFX::BeginSink and TickDebris). One let go for good goes down whole.
import { fetchFine } from '../core/assets.ts'
import type { Ship } from '../sim/fleet.ts'
import type { World } from '../sim/world.ts'
import type { Fx } from './fx.ts'
import type { Model, Models } from './models.ts'

interface Piece { model: string; big: boolean; c: number[]; x: number; y: number; z: number; vx: number; vy: number; vz: number; yaw: number; roll: number; pitch: number; vr: number; vp: number; t: number; wet: boolean; next: number; team: number }
export class Wrecks {
  private pieces: Piece[] = []
  private broken = new Set<number>()
  private models: Models
  private asked = false
  ready = false
  constructor(models: Models) { this.models = models }
  /** their shapes: fetched once a ship is about to need them */
  ask() {
    if (this.asked) return
    this.asked = true
    void Promise.all([fetch(import.meta.env.BASE_URL + 'models/wrecks.json').then((r) => r.json() as Promise<Record<string, Model>>), fetchFine('models/wrecks.bin')]).then(([ix, b]) => { this.models.more(ix, b); this.ready = true }, (e) => { console.warn('wrecks', e); this.asked = false })
  }
  fresh() { this.pieces.length = 0; this.broken.clear() }
  /** her hull's shape: as built, or holed */
  hull(s: Ship) { return s.dead && this.broken.has(s.id) ? s.plan.model + '_Wreck' : s.plan.model }
  /** the first picture of a sinking: her pieces break away to one side */
  part(s: Ship, x: number, y: number, z: number, yaw: number, team: number) {
    if (this.broken.has(s.id) || s.scuttled || !this.ready) return
    this.broken.add(s.id)
    const side = Math.random() < 0.5 ? 1 : -1, c = Math.cos(yaw), n = Math.sin(yaw), k = Math.PI / 180
    for (const w of ['A', 'B']) {
      const model = `${s.plan.model}_Wreck${w}`, m = this.models.index[model]; if (!m) continue
      const mid = [(m.lo[0] + m.hi[0]) / 2, (m.lo[1] + m.hi[1]) / 2, (m.lo[2] + m.hi[2]) / 2], big = w === 'A'
      const out = side * (big ? 2.3 : 4.2) * (0.85 + Math.random() * 0.3), back = -(0.4 + Math.random() * 1.2)
      // (mid: x to the bow, y up, z to starboard)
      this.pieces.push({ model, big, c: mid, x: x + c * mid[0] + n * mid[2], y: y + n * mid[0] - c * mid[2], z: z + mid[1], vx: c * back + n * out, vy: n * back - c * out, vz: big ? 1.2 : 3.2, yaw, roll: 0, pitch: 0, vr: side * (34 + Math.random() * 18) * k * (big ? 1 : 1.8), vp: (Math.random() - 0.5) * 24 * k, t: 0, wet: false, next: 0, team })
    }
  }
  update(world: World, dt: number, fx: Fx, put: (model: string, x: number, y: number, z: number, yaw: number, pitch: number, roll: number, team: number, size: number) => void) {
    for (let i = this.pieces.length - 1; i >= 0; i--) {
      const p = this.pieces[i], lv = Math.max(0, world.map.water(p.x, p.y)), g = world.map.ground(p.x, p.y), dry = g > lv + 0.05, wet = !dry && p.z < lv + 0.4
      p.t += dt
      if (p.t > 13 || p.z < -25) { this.pieces.splice(i, 1); continue }
      const lin = wet ? 2.2 : 0.15, ang = wet ? 3 : 0.6, e = Math.max(0, 1 - lin * dt), a = Math.max(0, 1 - ang * dt)
      p.vz -= 9.8 * dt
      if (wet && p.t < 5.5) p.vz += (9.8 + 15 * Math.min(1.3, Math.max(0, (lv + 0.4 - p.z) / 1.2))) * dt; else if (wet) p.vz += 7.4 * dt
      p.vx *= e; p.vy *= e; p.vz *= e; p.vr *= a; p.vp *= a
      p.x += p.vx * dt; p.y += p.vy * dt; p.z += p.vz * dt; p.roll += p.vr * dt; p.pitch += p.vp * dt
      if (dry && p.z < g + 0.6) { p.z = g + 0.6; p.vz = 0; p.vx *= 1 - Math.min(1, 4 * dt); p.vy *= 1 - Math.min(1, 4 * dt); p.vr = p.vp = 0 }
      if (wet && !p.wet) { p.wet = true; p.next = 0.9; fx.splash(p.x, lv, -p.y, p.big ? 2 : 1.3) }
      if (wet && p.t < 7 && (p.next -= dt) <= 0) { p.next = 0.9 + Math.random() * 0.6; fx.wet?.(p.x + (Math.random() - 0.5) * 3, lv, -p.y + (Math.random() - 0.5) * 3, 0.45) }
      // (turned about its own middle: where the model's origin comes to lie)
      const [cx, cy, cz] = p.c, cr = Math.cos(p.roll), sr = Math.sin(p.roll), cp = Math.cos(p.pitch), sp = Math.sin(p.pitch), c = Math.cos(p.yaw), n = Math.sin(p.yaw)
      const y1 = cy * cr - cz * sr, z1 = cy * sr + cz * cr, x2 = cx * cp - y1 * sp, y2 = cx * sp + y1 * cp
      put(p.model, p.x - (x2 * c + z1 * n), p.z - y2, -p.y - (-x2 * n + z1 * c), p.yaw, p.pitch, p.roll, p.team, dry ? Math.min(1, (13 - p.t) * 2) : 1)
    }
    if (this.broken.size > 40) this.broken.clear()
  }
}
