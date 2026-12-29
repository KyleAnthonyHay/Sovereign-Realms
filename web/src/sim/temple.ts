// The Temple one can walk into (the castle), after Tools/blender/assets/temple.py, VLCastleGate.cpp, VLTemplePrayer.cpp and
// VLKing.cpp GuardSanctuary: its floors and walls, the two leaves of its door, and the Holy of Holies nobody may enter.
// The castle's own axes: x left +, z front +, the threshold at z 5.85, 1.5 m over the ground.
import { atan2, cos, hyp, sin } from '../core/det.ts'
import { BACK, CELL, DEEP, LEFT, ROWS, WIDE } from './temple-cells.ts'
import { localOf, spotIn } from './works.ts'
import { DT, turn, wrap, type Building, type Unit, type World } from './world.ts'

export const TEMPLE = {
  door: 5.85, half: 1.8, floor: 1.5, court: 0.6,
  /** the altar of incense: its middle and the height of its top; where a hero kneels */
  altar: { x: 0, z: -3.075, h: 2.25 }, kneel: { x: 0, z: -1.35 }, near: 2.8,
  /** the veil: from here on the Holy of Holies begins */
  veil: -4.45,
}
const BITS = ROWS.split(' ').map((r) => { const out = new Uint8Array(WIDE); for (let i = 0; i < WIDE; i++) out[i] = (parseInt(r[i >> 2], 16) >> (i & 3)) & 1; return out })
const free = (x: number, z: number) => { const i = Math.floor((x - LEFT) / CELL), j = Math.floor((z - BACK) / CELL); return j >= 0 && j < DEEP && i >= 0 && i < WIDE && BITS[j][i] === 1 }
/** the floor's height over the ground the castle stands on */
export const floorOf = (x: number, z: number) => (z >= 11.4 ? 0 : z > 10.2 ? (11.4 - z) / 2 : z <= TEMPLE.door ? 1.5 : Math.abs(x) < 3.45 && z < 8.7 ? Math.min(1.5, 0.6 + ((8.7 - z) * 6) / 11) : 0.6)
export const smoothstep = (t: number) => { t = Math.min(1, Math.max(0, t)); return t * t * (3 - 2 * t) }

export class Temples {
  private w: World
  /** the door of each side's Temple: how far open (0..1), seconds it is still held, and which way its leaves swing */
  readonly gates = [0, 1].map(() => ({ travel: 0, hold: 0, swing: 0 }))
  /** when a hero in someone's hand was last turned back from the Holy of Holies */
  private warned = [-99, -99]
  constructor(w: World) { this.w = w }

  /** the cells of the plot troops can be sent across: court, hall and side rooms, not what lies behind the veil */
  cells(b: Building): Set<number> {
    const out = new Set<number>(), n = this.w.nav
    for (const k of b.cells) { const l = localOf(b, n.cx(k), n.cy(k)); if (l.z > TEMPLE.veil + 0.3 && free(l.x, l.z)) out.add(k) }
    return out
  }
  floor(b: Building, x: number, y: number) { const l = localOf(b, x, y); return b.z + floorOf(l.x, l.z) }
  /** the castle a point lies in, and there in its own axes */
  at(x: number, y: number): { b: Building; x: number; z: number } | null {
    for (const R of this.w.realms) { const b = R.castle; if (!b) continue; const dx = x - b.x, dy = y - b.y; if (dx > 19 || dx < -19 || dy > 19 || dy < -19) continue; const l = localOf(b, x, y); if (l.x > -11.5 && l.x < 11.5 && l.z > -15 && l.z < 11.5) return { b, x: l.x, z: l.z } }
    return null
  }
  shut(b: Building) { return this.gates[b.team].travel < 0.5 }
  /** Both leaves pivot with their boxes (VLCastleGate::Position). */
  panel(b: Building, x: number, y: number, z: number, r = 0) {
    if (Math.abs(x) > 2.2 + r || Math.abs(y - TEMPLE.door) > 2.2 + r || z < b.z + TEMPLE.floor || z > b.z + TEMPLE.floor + 4.8) return false
    const g = this.gates[b.team], angle = g.swing * Math.PI / 2 * smoothstep(g.travel)
    for (const side of [-1, 1]) {
      const c = cos(angle), s = -side * sin(angle), a = x - side * 1.725, d = y - 5.775
      const u = Math.max(0, Math.abs(a * c + d * s + side * 0.825) - 0.9), v = Math.max(0, Math.abs(d * c - a * s - 0.075) - 0.15)
      if (u * u + v * v <= r * r + 1e-12) return true
    }
    return false
  }
  /** may he set foot there: null where no Temple stands */
  steps(u: Unit, X: number, Y: number): boolean | null {
    const t = this.at(X, Y)
    if (!t) return null
    const was = localOf(t.b, u.x, u.y)
    if (u.ctrl) {
      const z = u.z + u.jump + 0.85, r = u.on || u.fly ? 0.73 : 0.4
      if (this.panel(t.b, t.x, t.z, z, r) && !this.panel(t.b, was.x, was.z, z, r)) return false
    } else if (this.shut(t.b) && Math.abs(t.x) < 2.3 && Math.abs(t.z - TEMPLE.door) < 0.35 && Math.abs(t.z - TEMPLE.door) < Math.abs(was.z - TEMPLE.door)) { this.push(u, t.b, was.z); return false }
    return free(t.x, t.z) || !free(was.x, was.z)
  }
  /** a man of the house whose way leads through opens the door himself; so does anyone for a hero on his way out to a mount */
  private push(u: Unit, b: Building, z: number) { if (u.team === b.team && !u.ctrl && (u.order.t !== 'idle' || u.aside)) this.open(b, z) }
  open(b: Building, z: number) { const g = this.gates[b.team]; if (g.travel === 0) g.swing = z >= TEMPLE.door ? -1 : 1; g.hold = 3 }
  /** is he near enough to its door to lay his hand on it */
  reach(u: Unit): Building | null {
    for (const R of this.w.realms) { const b = R.castle; if (!b || hyp(b.x - u.x, b.y - u.y) > 14) continue; const l = localOf(b, u.x, u.y); if (Math.abs(l.z - TEMPLE.door) <= 3.2 && Math.abs(l.x) <= 1.96 && Math.abs(u.z - b.z - TEMPLE.floor) <= 1) return b }
    return null
  }
  /** a hand on the door, by one in a player's hands: either side's man may open either Temple */
  touch(u: Unit) { const b = this.reach(u); if (b) this.open(b, localOf(b, u.x, u.y).z) }
  /** may this hero kneel where he stands */
  byAltar(u: Unit) {
    const b = this.w.realms[u.team].castle
    if (!b || !u.r.hero || u.on || u.rider) return false
    const l = localOf(b, u.x, u.y), h = u.z - b.z
    return l.z >= -4.4 && h >= 1.25 && h <= 2.15 && hyp(l.x - TEMPLE.altar.x, l.z - TEMPLE.altar.z) <= TEMPLE.near
  }
  kneel(b: Building) { return spotIn(b, TEMPLE.kneel.x, TEMPLE.kneel.z) }

  tick() {
    for (let t = 0; t < 2; t++) {
      const g = this.gates[t], b = this.w.realms[t].castle
      if (!b) { g.travel = g.hold = 0; continue }
      if (g.travel === 0 && g.hold <= 0) continue
      const was = g.travel
      g.hold = Math.max(0, g.hold - DT)
      if (g.hold <= 0) for (const u of this.w.units) {
        // (it does not close on one who stands in it)
        if (u.dead || u.rider || Math.abs(u.x - b.x) > 14 || Math.abs(u.y - b.y) > 14) continue
        const l = localOf(b, u.x, u.y), y = l.z - TEMPLE.door, along = y * g.swing, x = Math.abs(l.x), dz = u.z - b.z - TEMPLE.floor
        if (x < 2.05 && Math.abs(dz) < 2.4 && (Math.abs(y) < 1.05 || (along >= 0 && (1.725 - x) * (1.725 - x) + along * along < 6.0025))) { g.hold = 0.45; break }
      }
      g.travel = Math.min(1, Math.max(0, g.travel + DT * (g.hold > 0 ? 1.55 : -1.25)))
      if ((was === 0 && g.travel > 0) || (was > 0 && g.travel === 0)) { const p = spotIn(b, 0, TEMPLE.door); this.w.emit({ e: 'door', x: p.x, y: p.y, z: b.z + 2, team: t, id: g.travel > 0 ? 1 : 0 }) }
    }
  }
  /** one in a player's hands who comes to the veil of either Temple is turned about and led out; true while it lasts */
  guard(u: Unit): boolean {
    const t = u.roof ? null : this.at(u.x, u.y)
    if (!t) { u.barred = false; return false }
    const h = u.z - t.b.z
    if (Math.abs(t.x) <= 4.95 && t.z > -12 && t.z < TEMPLE.veil && h > 1.1 && h < 9.7) {
      u.barred = true
      if (this.w.time - this.warned[u.team] >= 4.5) { this.warned[u.team] = this.w.time; this.w.emit({ e: 'barred', x: u.x, y: u.y, z: u.z, team: u.team, id: u.id }) }
    }
    if (!u.barred) return false
    if (t.z > (Math.abs(t.x) < 1.1 ? -4.1 : -3.3)) { u.barred = false; return false }
    // toward the hall, round the altar's side
    const side = Math.abs(t.x) < 1.35 ? (t.x < 0 ? -1.6 : 1.6) : t.x, to = spotIn(t.b, side, -3), yaw = atan2(to.y - u.y, to.x - u.x), off = Math.abs(wrap(yaw - u.yaw))
    u.yaw = turn(u.yaw, yaw, (105 + 165 * smoothstep(off / 3.14)) * 0.017453292519943295 * DT)
    const f = Math.min(1, Math.max(0, (cos(off) - 0.15) / 0.81)), k = 0.56 * smoothstep(f) * u.r.walk
    this.w.travel(u, cos(u.yaw), sin(u.yaw), k > 0.05 ? k : 0)
    u.swing = -1; u.homeX = u.x; u.homeY = u.y
    return true
  }
}
