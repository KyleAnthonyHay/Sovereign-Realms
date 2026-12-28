// The four ships as the Unreal game has them (VLTroopShipDeck.inl, VLFleetKinds.cpp, VLTroopShipBoarding.cpp), in metres.
// A ship's own frame: x to the bow, y to starboard, z over the water.
export type ShipKind = 'troopship' | 'galleon' | 'hulk' | 'scout'
export type Place = [number, number, number]
interface Walk {
  z: number; hy: number; x0: number; x1: number; bowX: number; bowHy: number
  stern?: { front: number; z: number; minX: number; hy: number; stairY: number; lo: number; foot: [number, number]; top: [number, number] }
  fore?: { aft: number; z: number; maxX: number; hy: number; narrowX: number; narrowHy: number; stairY: number; lo: number; foot: [number, number]; top: [number, number] }
  masts: [number, number][]
}
export interface ShipRule {
  name: string; plural: string; model: string; about: string; portrait: number; gold: number; food: number; time: number; hp: number; cap: number
  cruise: number; accel: number; turn: number; pivot: number; sight: number
  sternX: number; stemX: number; hb: number; draught: number; railZ: number; topZ: number; mastZ: number
  /** where the gangplanks go out: [x, half beam at the gate, deck height] */
  gates: Place[]
  main: Place[]; fore: Place[]; stern: Place[]
  guns: [number, number][]; gunZ: number; walk: Walk
}
const grid = (xs: number[], ys: number[], z: number): Place[] => xs.flatMap((x) => ys.map((y): Place => [x, y, z]))
const D = Math.PI / 180
export const SHIPS: Record<ShipKind, ShipRule> = {
  troopship: {
    name: 'Troop Ship', plural: 'Troop Ships', model: 'SM_TroopShip', about: 'A war cog: 24 soldiers and the heroes across the water.', portrait: 7, gold: 300, food: 150, time: 40, hp: 3200, cap: 24,
    cruise: 10.8, accel: 6.24, turn: 45 * D, pivot: 90 * D, sight: 69, sternX: -11.5, stemX: 13.125, hb: 3.438, draught: 1.125, railZ: 2.375, topZ: 4.75, mastZ: 17.375, gates: [[-1.875, 3, 1.5]],
    main: grid([-0.7, -1.9, -3.1, -4.3], [0, -1, 1, -2, 2], 1.5), fore: [[7.95, -1.05, 3.125], [7.95, 1.05, 3.125], [9.1, -0.65, 3.125], [9.1, 0.65, 3.125]], stern: [[-7.3, -0.9, 3.75], [-7.3, 0.9, 3.75], [-8.6, -1.9, 3.75], [-8.6, 1.9, 3.75]], guns: [], gunZ: 0,
    walk: { z: 1.5, hy: 2.45, x0: -5.75, x1: 7.25, bowX: 99, bowHy: 2.45, masts: [[0.87, 0.55]],
      stern: { front: -5.75, z: 3.75, minX: -9.9, hy: 2.5, stairY: -1.65, lo: -4.55, foot: [-4.3, -2.15], top: [-6.1, -2.15] },
      fore: { aft: 7.25, z: 3.125, maxX: 9.6, hy: 1.95, narrowX: 8.5, narrowHy: 1.4, stairY: 1.3, lo: 6.45, foot: [6.25, 1.8], top: [7.55, 1.8] } },
  },
  galleon: {
    name: 'Galleon', plural: 'Galleons', model: 'SM_Galleon', about: 'A troop ship with six guns a side: 28 soldiers aboard, a 4800 hull, broadsides at foes in reach.', portrait: 8, gold: 600, food: 300, time: 75, hp: 4800, cap: 28,
    cruise: 10.8, accel: 6.24, turn: 45 * D, pivot: 90 * D, sight: 69, sternX: -11.75, stemX: 12.75, hb: 3.5, draught: 1.125, railZ: 2.375, topZ: 5.125, mastZ: 22.25, gates: [[-1.875, 3, 1.5]],
    main: grid([-0.4, -1.6, -2.8], [0, -1, 1, -2, 2], 1.5), fore: [...grid([6.3], [0, -1, 1, -2, 2], 1.5), ...grid([5, 3.8, 2.6], [-2.05, 2.05], 1.5), [7.5, -0.65, 1.5], [7.5, 0.65, 1.5]], stern: [[-6.5, -0.9, 4.25], [-6.5, 0.9, 4.25], [-7.6, -1.9, 4.25], [-7.6, 1.9, 4.25]],
    guns: [[-5, 3.875], [-2.75, 3.875], [-0.5, 3.875], [1.75, 3.875], [4, 3.75], [6.25, 3.625]], gunZ: 0.875,
    walk: { z: 1.5, hy: 2.7, x0: -5.5, x1: 8.6, bowX: 7, bowHy: 1.5, masts: [[1.375, 0.6], [-8.75, 0.5]], stern: { front: -5.5, z: 4.25, minX: -10.15, hy: 2.6, stairY: -1.7, lo: -4.05, foot: [-3.8, -2.25], top: [-5.85, -2.25] } },
  },
  hulk: {
    name: 'Hulk', plural: 'Hulks', model: 'SM_Transport', about: 'A heavy transport with two gangplanks: 48 soldiers aboard. Slow, and slow to turn. In hero view, enter the stern cabin and turn at the bookcase to descend to the hold.', portrait: 9, gold: 400, food: 200, time: 50, hp: 4000, cap: 48,
    cruise: 7.56, accel: 4.368, turn: 30 * D, pivot: 60 * D, sight: 69, sternX: -11.75, stemX: 12.75, hb: 3.938, draught: 1.125, railZ: 3.5, topZ: 6, mastZ: 18, gates: [[-1.875, 3.5, 2.625], [4.375, 3.5, 2.625]],
    main: grid([-0.9, -2.1, -3.3, -4.5], [-0.5, 0.5, -1.5, 1.5, -2.5, 2.5], 2.625), fore: grid([5.9, 4.7, 3.5, 2.3], [-0.5, 0.5, -1.5, 1.5, -2.5, 2.5], 2.625), stern: [[-8, -0.9, 4.875], [-8, 0.9, 4.875], [-9.3, -1.9, 4.875], [-9.3, 1.9, 4.875]], guns: [], gunZ: 0,
    walk: { z: 2.625, hy: 2.95, x0: -6.5, x1: 8.2, bowX: 6.8, bowHy: 2, masts: [[0.875, 0.6]], stern: { front: -6.5, z: 4.875, minX: -10.15, hy: 2.8, stairY: -1.95, lo: -5.3, foot: [-5.05, -2.55], top: [-6.85, -2.55] } },
  },
  scout: {
    name: 'Scout Boat', plural: 'Scout Boats', model: 'SM_ScoutBoat', about: 'A small, quick sloop: 5 aboard. It sees far.', portrait: 10, gold: 125, food: 50, time: 25, hp: 1500, cap: 5,
    cruise: 15.12, accel: 9.36, turn: 70 * D, pivot: 130 * D, sight: 110, sternX: -5.25, stemX: 5.875, hb: 1.625, draught: 0.75, railZ: 1.5, topZ: 2.125, mastZ: 9.5, gates: [[-1.125, 1.5, 1]],
    main: [[-0.05, -0.6, 1], [-0.05, 0.6, 1], [-1.25, -0.6, 1], [-1.25, 0.6, 1], [-2.4, 0, 1]], fore: [], stern: [], guns: [], gunZ: 0,
    walk: { z: 1, hy: 1, x0: -4, x1: 0.45, bowX: 99, bowHy: 1, masts: [] },
  },
}
export const SHIP_KINDS = Object.keys(SHIPS) as ShipKind[]
export const PLANK = { length: 4, reach: 6.2, walk: 3.4, drop: 0.3, near: 3.8, every: 0.3, sideGap: 0.55 }
export const FLEET = { max: 7, queue: 3, cancel: 0.75, repairGold: 0.05, repairLeast: 10, repair: 100, calm: 6, retry: 3, sink: 6, sinkDepth: 9, aiAgain: 20 }

export function deckZ(r: ShipRule, x: number, y: number): number {
  const W = r.walk, S = W.stern, F = W.fore
  if (S && x < S.front) return S.z
  if (F && x >= F.aft) return F.z
  if (S && y < S.stairY && x < S.lo) return W.z + (S.z - W.z) * Math.min(1, Math.max(0, (S.lo - x) / (S.lo - S.front)))
  if (F && y > F.stairY && x > F.lo) return W.z + (F.z - W.z) * Math.min(1, Math.max(0, (x - F.lo) / (F.aft - F.lo)))
  return W.z
}
/** 0 the main deck, 1 the forecastle, 2 the sterncastle */
export const deckLevel = (r: ShipRule, x: number) => (r.walk.stern && x < r.walk.stern.front ? 2 : r.walk.fore && x >= r.walk.fore.aft ? 1 : 0)
/** the next point on the way from one place on deck to another: the castles are reached by their stairs alone */
export function deckWay(r: ShipRule, x: number, y: number, tx: number, ty: number): [number, number] {
  const S = r.walk.stern, F = r.walk.fore, a = deckLevel(r, x), b = deckLevel(r, tx)
  if (a === b) return [tx, ty]
  if (a === 2) return y < S!.stairY && x > S!.top[0] - 0.2 ? S!.foot : S!.top
  if (a === 1) return y > F!.stairY && x < F!.top[0] + 0.2 ? F!.foot : F!.top
  if (b === 2) return y < S!.stairY && x < S!.foot[0] + 0.2 ? S!.top : S!.foot
  return y > F!.stairY && x > F!.foot[0] - 0.2 ? F!.top : F!.foot
}
export function deckClamp(r: ShipRule, wx: number, wy: number, x: number, y: number): [number, number] {
  const W = r.walk, S = W.stern, F = W.fore, from = deckLevel(r, wx)
  let to = deckLevel(r, x)
  if (from !== to) {
    const s = from === 2 || to === 2, f = from === 1 || to === 1
    if (!(s && !f ? y < S!.stairY && wy < S!.stairY : f && !s ? y > F!.stairY && wy > F!.stairY : false)) { x = wx; to = from }
  }
  const box = (h: number) => { y = Math.max(-h, Math.min(h, y)) }
  if (to === 2) { x = Math.max(x, S!.minX); box(S!.hy) }
  else if (to === 1) { x = Math.min(x, F!.maxX); box(x < F!.narrowX ? F!.hy : F!.narrowHy) }
  else { x = Math.max(S && y < S.stairY ? -99 : W.x0, Math.min(F && y > F.stairY ? 99 : W.x1, x)); box(x > W.bowX ? W.bowHy : W.hy) }
  for (const [mx, h] of W.masts) if (Math.abs(x - mx) < h && Math.abs(y) < h) y = y >= 0 ? h : -h
  return [x, y]
}

// ---- the Hulk's inside: the cabin under her sterncastle, the stairs behind its bookcase, the hold under the main deck
/** through the cabin's door: from the main deck, walking aft */
export const holdDoor = (x: number, y: number, tx: number, ty: number, vx: number) => x >= -6.5 && tx <= -6.1 && vx < 0 && Math.abs(ty) <= 0.5 && Math.abs(y) <= 0.6
/** may one stand there (below: on the stairs' lower half or in the hold) */
export function holdClear(x: number, y: number, below: boolean): boolean {
  if (!below && x >= -9.98 && x <= -5.4 && y >= -0.34 && y <= 0.5) return true
  if (!below && x >= -9.98 && x <= -9.43 && y >= -0.34 && y <= 2.04) return true
  if (x >= -9.98 && x <= -5.1 && y >= 1.4 && y <= 2.04) return true
  if (!below) return false
  if (x >= -6.04 && x <= -5.1 && y >= -0.97 && y <= 2.04) return true
  if (x < -6.04 || x > 6.25 || Math.abs(y) > 1.06) return false
  return x < -0.12 || x > 1.87 || Math.abs(y) >= 0.95          // (round the mast)
}
export const holdZ = (r: ShipRule, x: number, y: number, below: boolean) => r.walk.z + (0.375 - r.walk.z) * (y >= 1.4 ? Math.min(1, Math.max(0, (x + 9) / 2.25)) : below ? 1 : 0)
