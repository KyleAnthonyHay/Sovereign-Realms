// Where a fresh recruit goes (UVLBattle::SpawnRecruit, UVLConstruction::YardSlots): to the platoon his building feeds, to
// the one with the recruits' flag, to the rally point, or into the ranks in the building's own yard. All at a walk.
import { cos, hyp, sin } from '../core/det.ts'
import type { BuildingKind } from '../core/rules.ts'
import type { Building, Unit, World } from './world.ts'

/** the open yard in front of a hall, in its own frame: from left to right, from the hall to the gate; the gate itself */
export const YARDS: Partial<Record<BuildingKind, { x0: number; x1: number; y0: number; y1: number }>> = { barracks: { x0: -8, x1: 1.5, y0: 0.8, y1: 7.4 }, range: { x0: -8, x1: 8, y0: -0.6, y1: 5.2 } }
const FILE = 1.25, RANK = 1.3
const at = (b: Building, x: number, y: number): [number, number] => { const c = cos(b.yaw), s = sin(b.yaw); return [b.x + x * c + y * s, b.y + x * s - y * c] }

/** is that spot in the open part of its plot: the yard, or the way through the gate in the middle of its front */
export function inYard(b: { kind: BuildingKind; x: number; y: number; yaw: number }, X: number, Y: number): boolean {
  const o = YARDS[b.kind]
  if (!o) return false
  const c = cos(b.yaw), s = sin(b.yaw), dx = X - b.x, dy = Y - b.y, x = dx * c + dy * s, y = dx * s - dy * c
  return (x > o.x0 - 0.5 && x < o.x1 + 0.5 && y > o.y0 - 0.3 && y < o.y1 + 0.8) || (x > -1.6 && x < 1.6 && y > o.y1)
}
/** the ranks: the first against the hall */
export function yardOf(b: Building): [number, number][] {
  const Y = YARDS[b.kind], out: [number, number][] = []
  if (!Y) return out
  const cols = Math.floor((Y.x1 - Y.x0) / FILE) + 1, rows = Math.floor((Y.y1 - Y.y0) / RANK) + 1, x0 = (Y.x0 + Y.x1) / 2 - ((cols - 1) * FILE) / 2
  for (let r = 0; r < rows; r++) for (let c = 0; c < cols; c++) out.push(at(b, x0 + c * FILE, Y.y0 + r * RANK))
  return out
}
/** the way out of the front */
const facing = (b: Building) => { let a = b.yaw - Math.PI / 2; while (a < -Math.PI) a += Math.PI * 2; return a }

export function recruit(w: World, b: Building, u: Unit) {
  const P = w.platoons, fits = u.kind !== 'spy' && u.kind !== 'builder', n = fits && b.feed && b.feed <= 6 ? b.feed : fits && !u.r.siege ? P.flagFor(u.team) : 0
  const go = (x: number, y: number, face?: number) => w.give(u, { t: 'move', x, y, f: w.fieldTo(x, y, w.regionOf(u), w.hops(u)), face, walk: true })
  if (n) {
    const was = P.members(u.team, n)
    P.join([u], n)
    const l = P.leader(u.team, n)
    if (l && l !== u) { w.command.follow([u], l.id, P.of[u.team][n].shape); return }
    if (was.length) { go(was.reduce((s, m) => s + m.x, 0) / was.length, was.reduce((s, m) => s + m.y, 0) / was.length); return }
  }
  if (!b.rally) {
    // in the yard: the first place that nobody holds
    const S = yardOf(b), face = facing(b)
    for (const [x, y] of S) {
      if (!w.nav.free(w.nav.cell(x, y))) continue
      if (w.units.some((m) => m !== u && !m.dead && m.team === u.team && (m.order.t === 'move' || m.order.t === 'amove' ? hyp(m.order.x - x, m.order.y - y) < 0.6 : hyp(m.x - x, m.y - y) < 0.9))) continue
      go(x, y, face); return
    }
  } else if (u.kind === 'builder') { const s = w.buildings.find((q) => q.team === u.team && hyp(q.cx - b.rally!.x, q.cy - b.rally!.y) < 12 && (!q.done || q.hp < w.maxHp(q))); if (s) { w.give(u, { t: 'build', id: s.id }); return } }
  // rows of five across the front, one behind the other, three of them and then over again
  const N = b.out++, k = u.r.siege ? 2.6 : 1, across = ((N % 5) - 2) * 1.25 * k, back = (Math.floor(N / 5) % 3) * 1.3 * k, c = cos(b.yaw), s = sin(b.yaw), o = b.rally ?? { x: b.hx + s * 3.4, y: b.hy - c * 3.4 }
  const x = o.x + across * c - back * s, y = o.y + across * s + back * c, free = w.fit([u], [[x, y]], o.x, o.y)[0]
  go(free[0], free[1])
}
