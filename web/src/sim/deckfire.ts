// Bows aboard: an archer with a place on a deck shoots as one on a watch tower's lookout does, under sail as well; and an
// arrow whose way crosses a foe's hull strikes the hull (after UVLBattle::FindFoeIn and AVLTroopShip::HullOnPath).
import { hyp, sq } from '../core/det.ts'
import type { Ship } from './fleet.ts'
import type { Shot, Unit, World } from './world.ts'

/** a lookout's reach; the height is counted from the water, so a deck adds nothing to it */
export const DECK_BOW = 54.6
/** whom he shoots at from where he stands on a deck: the nearest foe, else the nearest of their ships, never a building */
export function deckMark(w: World, u: Unit): number {
  let best = 0, bs = DECK_BOW
  const take = (e: Unit) => { if (e.kind === 'horse' || !w.sees(u.team, e)) return; const d = hyp(e.x - u.x, e.y - u.y); if (d > DECK_BOW) return; const s = d - (e.id === u.target ? 3 : 0); if (s < bs) { bs = s; best = e.id } }
  for (const e of w.around(u.x, u.y, DECK_BOW, 1 - u.team)) take(e)
  for (const e of w.decks) if (e.team !== u.team && !e.dead) take(e)
  if (best) return best
  for (const s of w.ships) { if (s.team === u.team || s.dead || !w.spots1(u.team, s.x, s.y)) continue; const d = w.fleet.dist(s, u.x, u.y); if (d < bs) { bs = d; best = s.id } }
  return best
}
const L0 = [0, 0, 0], L1 = [0, 0, 0]
/** the foe's hull an arrow meets on this step of its way, and where on it (0..1): its sides up to a little under the rail */
export function hullOnPath(w: World, s: Shot, a: number, b: number): { ship: Ship; t: number } | null {
  let best: Ship | null = null, bt = 2
  const at = (t: number, o: number[], q: Ship) => { const x = s.x0 + (s.x1 - s.x0) * t, y = s.y0 + (s.y1 - s.y0) * t, l = w.fleet.local(q, x, y); o[0] = l[0]; o[1] = l[1]; o[2] = s.z0 + (s.z1 - s.z0) * t + 4 * s.arc * t * (1 - t) }
  const mx = s.x0 + (s.x1 - s.x0) * (a + b) / 2, my = s.y0 + (s.y1 - s.y0) * (a + b) / 2, half = hyp(s.x1 - s.x0, s.y1 - s.y0) * (b - a) / 2
  for (const q of w.ships) {
    if (q.dead || q.team === s.team || sq(q.x - mx) + sq(q.y - my) > sq(16 + half)) continue
    at(a, L0, q); at(b, L1, q)
    const p = q.plan, lo = [p.sternX, -p.hb, -p.draught], hi = [p.stemX, p.hb, p.railZ - 0.4]
    let t0 = 0, t1 = 1
    for (let i = 0; i < 3 && t0 <= t1; i++) {
      const d = L1[i] - L0[i]
      if (Math.abs(d) < 1e-8) { if (L0[i] < lo[i] || L0[i] > hi[i]) t0 = 2; continue }
      const u = (lo[i] - L0[i]) / d, v = (hi[i] - L0[i]) / d
      t0 = Math.max(t0, Math.min(u, v)); t1 = Math.min(t1, Math.max(u, v))
    }
    if (t0 <= t1 && t0 < bt) { bt = t0; best = q }
  }
  return best && { ship: best, t: a + (b - a) * bt }
}
