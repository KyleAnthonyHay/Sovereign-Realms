// What the ground is at a place, from the map's own paint and shape, and the dust each kind gives (the original's
// VLNinja.cpp surfaces: dense colour, thin colour, how much, how long it hangs).
import type { GameMap } from '../core/map.ts'

type C3 = [number, number, number]
export const DIRT = 0, GRASS = 1, SAND = 2, ROCK = 3, WOOD = 4, THATCH = 5
// dry brown earth; the same, a little darker and less of it, under grass; pale, fine and long in the air off a beach;
// grey, heavy and quick to settle off masonry; pale tan off timber; straw off a thatched roof
export const DUSTS: { dense: C3; thin: C3; amount: number; linger: number }[] = [
  { dense: [0.34, 0.26, 0.17], thin: [0.52, 0.44, 0.33], amount: 1, linger: 1 },
  { dense: [0.27, 0.23, 0.14], thin: [0.44, 0.4, 0.29], amount: 0.75, linger: 0.85 },
  { dense: [0.62, 0.54, 0.38], thin: [0.78, 0.72, 0.58], amount: 1.1, linger: 1.3 },
  { dense: [0.36, 0.36, 0.35], thin: [0.6, 0.6, 0.58], amount: 1.2, linger: 0.9 },
  { dense: [0.38, 0.29, 0.2], thin: [0.58, 0.5, 0.4], amount: 0.9, linger: 1 },
  { dense: [0.5, 0.42, 0.2], thin: [0.68, 0.61, 0.38], amount: 0.9, linger: 1.15 },
]
/** the paint a quarter as fine (core/assets.ts): 1 = gravel or cobble, 2 = bare earth or a path, 0 = turf; row 0 = south */
export interface Floor { n: number; data: Uint8Array }
/** a bridge's planks, laid stone, bare earth, rock where the land is too steep for turf, the strand, else grass */
export function groundAt(map: GameMap, f: Floor | null, x: number, y: number): number {
  if (map.deck(x, y) !== null) return WOOD
  if (f) {
    const h = map.half, i = Math.floor(((x + h) / (2 * h)) * f.n), j = Math.floor(((y + h) / (2 * h)) * f.n), k = i >= 0 && j >= 0 && i < f.n && j < f.n ? f.data[j * f.n + i] : 0
    if (k) return k === 1 ? ROCK : DIRT
  }
  if (Math.max(Math.abs(map.ground(x + 0.6, y) - map.ground(x - 0.6, y)), Math.abs(map.ground(x, y + 0.6) - map.ground(x, y - 0.6))) > 1.7) return ROCK
  return map.ground(x, y) < 0.75 ? SAND : GRASS
}
