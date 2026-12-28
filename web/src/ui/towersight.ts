// How far a tower to be would see over the ground, drawn while it is placed (VLFog.cpp TowerPreview, ComputeRays): an eye as
// high as its reach falls at 30 degrees, looking down all round from its walls until the slope meets the land.
import type { GameMap } from '../core/map.ts'

const DIRS = 48, TAN = Math.tan(Math.PI / 6), STEP = 2, FARTHEST = 90
/** pairs x, y round it, the first again at the end */
export function towerSight(map: GameMap, x: number, y: number, z: number, yaw: number, hw: number, hd: number, range: number): Float32Array {
  const out = new Float32Array((DIRS + 1) * 2), up = Math.max(1, range * TAN), c = Math.cos(yaw), s = Math.sin(yaw)
  for (let d = 0; d < DIRS; d++) {
    const a = (d / DIRS) * Math.PI * 2, dx = Math.cos(a), dy = Math.sin(a), wall = Math.abs(dx * c + dy * s) * hw + Math.abs(dy * c - dx * s) * hd
    let was = up, R = wall + FARTHEST
    for (let q = STEP; q <= FARTHEST; q += STEP) {
      const X = x + dx * (wall + q), Y = y + dy * (wall + q), gap = z + up - q * TAN - (Math.abs(X) < map.half && Math.abs(Y) < map.half ? Math.max(map.ground(X, Y), map.water(X, Y)) : -9)
      if (gap <= 0) { R = wall + q - (STEP * gap) / Math.min(gap - was, -1e-3); break }
      was = gap
    }
    out[d * 2] = x + dx * R; out[d * 2 + 1] = y + dy * R
  }
  out[DIRS * 2] = out[0]; out[DIRS * 2 + 1] = out[1]
  return out
}
