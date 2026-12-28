// The Temple one walks into: its rooms behind the walls, the two leaves of its door, the fire on the great altar and the
// thread of incense, after VLCastleGate.cpp. The rooms are drawn only for eyes near its door.
import * as THREE from 'three'
import { ME } from '../core/me.ts'
import { smoothstep } from '../sim/temple.ts'
import type { Building, World } from '../sim/world.ts'
import type { Fx } from './fx.ts'
import type { Lamps } from './lamps.ts'
import { Batches, type Models } from './models.ts'

/** the fires on the altar before the porch: x, front, height, size */
const FIRES = [[-6.75, 8.55, 3.25, 3.5], [-7.2, 8.24, 3.06, 2.3], [-6.28, 8.9, 3.1, 2.1]]
const HINGE = 1.725, LEAF = 0.825
export class Hall {
  private models: Models; private batch: Batches; private sp = new THREE.Sphere(); private used = false; private puff = 0
  /** how far the eye is under its roof, 0..1 */
  inside = 0
  constructor(models: Models, scene: THREE.Scene) { this.models = models; this.batch = new Batches(models, scene) }
  /** where the eye stands in a castle's own axes */
  static local(b: Building, x: number, z: number) { const c = Math.cos(b.yaw), s = Math.sin(b.yaw), dx = x - b.x, dy = -z - b.y; return { x: dx * c + dy * s, z: dx * s - dy * c } }
  update(world: World, cam: THREE.Camera, fr: THREE.Frustum, dt: number, fx: Fx, lamps: Lamps, dark: number) {
    const V = this.batch, p = cam.position; let under = 0, any = false
    V.clear(); this.puff += dt; const puff = this.puff > 0.55; if (puff) this.puff = 0
    for (const R of world.realms) {
      const b = R.castle
      if (!b || !b.known[ME.team]) continue
      const sp = this.sp; sp.center.set(b.x, b.z + 5, -b.y); sp.radius = 19
      const d = p.distanceTo(sp.center); if (d > 170 || !fr.intersectsSphere(sp)) continue
      const c = Math.cos(b.yaw), s = Math.sin(b.yaw), team = b.team === ME.team ? 0 : 1
      const at = (lx: number, lz: number): [number, number] => [b.x + lx * c + lz * s, -(b.y + lx * s - lz * c)]
      // the door: each leaf about its outer edge
      const g = world.temples.gates[b.team], a = g.swing * (Math.PI / 2) * smoothstep(g.travel)
      for (const k of [-1, 1]) {
        const t = -k * a, x0 = -k * LEAF, z0 = 0.075, [x, z] = at(k * HINGE + x0 * Math.cos(t) - z0 * Math.sin(t), 5.775 + x0 * Math.sin(t) + z0 * Math.cos(t)), m = k < 0 ? 'SM_TempleDoor_L' : 'SM_TempleDoor_R'
        V.get(m, this.models.level(m, d)).add(x, b.z + 3.9, z, b.yaw - t, 1, team, 1, 0)
      }
      any = true
      const l = Hall.local(b, p.x, p.z), h = p.y - b.z, room = l.z > -13 && l.z < 5.7 && h < 11.4 && Math.abs(l.x) < 9
      if (room) under = 1
      if (d < 34 || room) {
        // (inside, the castle itself is wanted at its finest too, however plain the picture is set)
        this.models.always.add('SM_Castle').add('SM_TempleHall')
        V.get('SM_TempleHall', this.models.level('SM_TempleHall', 10)).add(b.x, b.z - 0.02, -b.y, b.yaw, 1, team, 1, 0)
      }
      if (!world.sight[ME.team][world.seeCell(b.x, b.y)] && d > 30) continue
      FIRES.forEach(([lx, lz, y, size], i) => { const [x, z] = at(lx, lz); lamps.fire(x, b.z + y, z, size * 0.36, i * 0.31 + b.id * 0.17); if (!i) lamps.light(x, b.z + y + 0.7, z, Math.max(0.35, 1.7 * dark), 12, b.id * 0.13) })
      if (puff && d < 60) { const [x, z] = at(0, -3.075); fx.wisp(x, b.z + 2.95, z) }
      // the lamps in its rooms burn by day as well
      if (room || d < 30) for (const q of this.models.index.SM_Castle.lights ?? []) if (q[2] < 5.5) { const [x, z] = at(q[0], q[2]); lamps.light(x, b.z + q[1], z, 0.75 * (0.25 + 0.75 * this.inside), 8, (q[0] * 0.37 + q[2] * 0.11) % 1) }
    }
    this.inside += (under - this.inside) * (1 - Math.exp(-dt * 6))
    if (any || this.used) V.done(); this.used = any
  }
}
