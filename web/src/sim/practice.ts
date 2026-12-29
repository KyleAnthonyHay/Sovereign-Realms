// Fighters sent at a practice dummy (VLKing.cpp ClickAt, VLCommand.cpp OrderAttack: "a dummy is anybody's"): blades stand
// round it and strike, bows and engines come within reach and shoot, on and on until they are told otherwise.
import { atan2, cos, hyp, sin } from '../core/det.ts'
import { dummiesOf } from './dummies.ts'
import { arcOf } from './hands.ts'
import { LINE } from './line.ts'
import { turn, wrap, DT, type Order, type Unit, type World } from './world.ts'

/** the height of its chest; arrows scatter about it by so many metres a metre of the way */
const CHEST = 1.15, SCATTER = 0.0052
export class Practice {
  private w: World
  private readonly at: number[] = []
  constructor(w: World) { this.w = w }
  /** may he be sent at one: whoever fights, but no mount */
  can(u: Unit) { return u.kind !== 'builder' && !u.r.mount && !this.w.meek(u) }
  /** where that one stands; null: it is gone with its building */
  spot(b: number, i: number): { x: number; y: number } | null {
    const q = this.w.building(b), a = this.at; a.length = 0
    if (q) dummiesOf(q, a)
    return i * 2 + 1 < a.length ? { x: a[i * 2], y: a[i * 2 + 1] } : null
  }
  send(us: Unit[], b: number, i: number) {
    const men = us.filter((u) => this.can(u))
    if (!men.length || !Number.isInteger(i) || i < 0 || !this.spot(b, i)) return
    this.w.command.clear(men); for (const u of men) { u.pace = 0; this.w.give(u, { t: 'dummy', b, i }) }
  }
  /** a step of one who is at it (the engines: Stones.step) */
  step(u: Unit, o: Order & { t: 'dummy' }) {
    const w = this.w, r = u.r, n = w.nav, p = this.spot(o.b, o.i)
    if (!p) { u.swing = -1; w.next(u); return }
    const d = hyp(p.x - u.x, p.y - u.y), yaw = atan2(p.y - u.y, p.x - u.x)
    let gx = 0, gy = 0, want = 0
    const to = (x: number, y: number, v: number) => { const q = n.clear(u.x, u.y, x, y) ? [x, y] : w.follow(u, w.wayTo(u, x, y), x, y); if (q) { gx = q[0] - u.x; gy = q[1] - u.y; want = v } }
    if (u.swing >= 0) {
      const was = u.struck
      u.aimYaw = yaw; w.blow(u, null)
      if (!was && u.struck) if (r.ranged) this.loose(u, p); else w.emit({ e: 'blow', x: u.x, y: u.y, z: u.z + 1, id: u.id })
    } else if (r.ranged) {
      const S = u.spot, z = w.map.stand(p.x, p.y) + CHEST, far = w.reach(r.reach, u.z, z)
      if (S && (S.on || w.time > S.until || u.stuck > 20 || hyp(S.x - u.x, S.y - u.y) < 0.6)) u.spot = null
      if (d > far) u.closing = true; else if (d <= far * 0.9 || u.stuck > 10) u.closing = false
      if (u.spot) to(u.spot.x, u.spot.y, r.run)
      else if (d < r.min) { gx = u.x - p.x; gy = u.y - p.y; want = r.walk }
      else if (u.closing) to(p.x, p.y, r.run)
      else {
        u.aimYaw = yaw
        if (u.cool <= 0 && Math.abs(wrap(u.yaw - yaw)) < 0.3) { if (w.lines.clear(u.x + cos(yaw) * 0.2, u.y + sin(yaw) * 0.2, u.z + (u.on ? 0.5 : 0) + LINE.bow, p.x, p.y, z, r.arrow)) { u.swing = 0; u.struck = u.mob = false; u.walks = 0 } else w.lines.blocked(u, null, { x: p.x, y: p.y, z }, true) }
      }
    } else {
      // (a place of his own in the ring round it)
      const q = w.siege.about(u, { id: 1e7 + o.b * 8 + o.i, x: p.x, y: p.y }), off = hyp(q[0] - u.x, q[1] - u.y)
      if (d <= r.reach && (off < 0.4 || u.stuck > 8)) { u.aimYaw = yaw; if (u.cool <= 0 && Math.abs(wrap(u.yaw - yaw)) < 0.5) { u.swing = 0; u.struck = u.mob = false } } else if (off > 0.3) to(q[0], q[1], off < 2 ? r.walk : r.run)
    }
    if (u.swing < 0) u.yaw = turn(u.yaw, want ? atan2(gy, gx) : yaw, 9 * DT)
    u.homeX = u.x; u.homeY = u.y
    w.travel(u, gx, gy, want)
  }
  /** her arrow flies as a hero's does: it sticks in the dummy, or in whatever comes between */
  private loose(u: Unit, p: { x: number; y: number }) {
    const w = this.w, z0 = u.z + LINE.bow + (u.on ? 0.5 : 0), l = hyp(p.x - u.x, p.y - u.y) || 1, a = w.random() * 6.2832, q = w.random() * SCATTER * l
    const x = p.x - ((p.y - u.y) / l) * cos(a) * q, y = p.y + ((p.x - u.x) / l) * cos(a) * q, z = w.map.stand(p.x, p.y) + CHEST + sin(a) * q, d = hyp(x - u.x, y - u.y, z - z0), T = Math.max(0.02, d / u.r.arrow)
    w.shots.push({ id: w.uid++, kind: 'arrow', team: u.team, x0: u.x, y0: u.y, z0, x1: x, y1: y, z1: z, t: 0, T, arc: arcOf(d, T), target: 0, building: false, dmg: u.r.dmg, vsB: u.r.vsBuilding, from: u.id, free: true })
    w.emit({ e: 'bow', x: u.x, y: u.y, z: z0 })
  }
}
