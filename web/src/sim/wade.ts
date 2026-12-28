// Going through water (after VLWading.cpp): nothing in a hand of it, then ever slower the deeper it is.
import { hyp } from '../core/det.ts'
import type { Unit, World } from './world.ts'

/** the deepest bed a troop stands on */
export const WADE = 1.1
/** metres of water over the ground he stands on; 0 on a bridge, a pier or a deck */
export function wadeDepth(w: World, x: number, y: number) { const l = w.map.water(x, y); return l < -50 || w.map.deck(x, y) !== null ? 0 : Math.max(0, l - w.map.ground(x, y)) }
/** what is left of his pace there; one a player leads is slowed to a stand before water too deep to stand in */
export function wadePace(w: World, u: Unit, vx: number, vy: number): number {
  const d = wadeDepth(w, u.x, u.y)
  if (d <= 0.15) return 1
  let k = 1 - 0.28 * Math.min(1, (d - 0.15) / (WADE - 0.15))
  const l = hyp(vx, vy)
  if (u.ctrl && l > 0.01) {
    let deep = 0
    for (let i = 1; i <= 3; i++) {
      const x = u.x + (vx / l) * 0.6 * i, y = u.y + (vy / l) * 0.6 * i, t = Math.min(1, Math.max(0, (wadeDepth(w, x, y) - (WADE - 0.05)) / 0.45))
      deep += t * t * (3 - 2 * t)
    }
    k *= Math.max(0.1, 1 - 0.3 * deep)
  }
  return k
}
