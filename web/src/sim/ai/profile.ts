// The three commanders, and how strong things are in their eyes: FVLAIProfile and the strength functions of VLEnemyAI.cpp.
import type { Difficulty, UnitKind } from '../../core/rules.ts'
import type { Building, Unit, World } from '../world.ts'

export interface Profile {
  /** first wave, odds wanted (his power to the defence), between waves; first wave's size, more per wave, the largest */
  first: number; advantage: number; regroup: number; cap: number; grow: number; max: number
  raids: number; firstRaid: number; raidEvery: number; raidSize: number
  adapt: number; income: number; queue: number; think: number
  /** goes home below so much of the foe's strength; sends the reserve after; goes at last whatever the odds; raises more than the Temple */
  hold: number; reinforce: boolean; impatient: boolean; upgrades: boolean
  builders: number; cadence: number; strategy: number; reaction: number; commit: number; contest: number; expand: number
  patrolMax: number; patrolShare: number; patrolR: number; guardMax: number; guardShare: number; escort: number; picket: number
  flank: boolean; intercept: number; interceptR: number; micro: number; focus: number; kite: boolean; pull: number; push: number
  /** an army so large is carried in a Hulk (0: never) */
  hulk: boolean
}
const NEVER = 1e9
export const PROFILE: Record<Difficulty, Profile> = {
  0: {
    first: 420, advantage: 2.025, regroup: 153, cap: 5, grow: 2, max: 14, raids: 0, firstRaid: NEVER, raidEvery: NEVER, raidSize: 3, adapt: 0, income: 0.6, queue: 1, think: 1.5,
    hold: 0.9, reinforce: false, impatient: false, upgrades: false, builders: 1, cadence: 8, strategy: 6, reaction: 5, commit: 0.2, contest: 0.5, expand: 1,
    patrolMax: 3, patrolShare: 0.3, patrolR: 90, guardMax: 1, guardShare: 0.1, escort: 0, picket: 12, flank: false, intercept: 0, interceptR: 60, micro: 0, focus: 0, kite: false, pull: 0, push: 2400, hulk: false,
  },
  1: {
    first: 240, advantage: 1.5, regroup: 90, cap: 8, grow: 3, max: 24, raids: 1, firstRaid: 360, raidEvery: 120, raidSize: 3, adapt: 0.6, income: 0.9, queue: 2, think: 1,
    hold: 0.7, reinforce: true, impatient: true, upgrades: true, builders: 2, cadence: 4, strategy: 3.5, reaction: 2, commit: 0.12, contest: 1, expand: 1,
    patrolMax: 3, patrolShare: 0.2, patrolR: 130, guardMax: 3, guardShare: 0.12, escort: 1, picket: 10, flank: false, intercept: 1.6, interceptR: 60, micro: 1, focus: 1, kite: true, pull: 0.22, push: 1500, hulk: true,
  },
  2: {
    first: 144, advantage: 1.155, regroup: 40.5, cap: 10, grow: 4, max: 30, raids: 2, firstRaid: 144, raidEvery: 60, raidSize: 4, adapt: 1, income: 1, queue: 2, think: 0.6,
    hold: 0.55, reinforce: true, impatient: true, upgrades: true, builders: 2, cadence: 2, strategy: 2, reaction: 0.6, commit: 0.08, contest: 1.2, expand: 1.1,
    patrolMax: 4, patrolShare: 0.15, patrolR: 150, guardMax: 4, guardShare: 0.12, escort: 2, picket: 9, flank: true, intercept: 1.25, interceptR: 90, micro: 0.5, focus: 2, kite: true, pull: 0.3, push: 1200, hulk: true,
  },
}
/** half of what he believed of the foe's army is forgotten in 240 s: 0.5 to the power of (think / 240) */
export const FORGET: Record<Difficulty, number> = { 0: 0.995677, 1: 0.997116, 2: 0.998269 }

/** his eyes, metres; how long he remembers; foes so near his walls are at home; the least that goes out; the share of a wave below which it ends */
export const EYE = 26, SPY_EYE = 33.8, SHIP_EYE = 69, SCOUT_EYE = 110, MEMORY = 90, NEAR = 32, LEAST = 4, SPENT = 0.3, HELD = 1e6
/** by how much nearer a Spy must be to be noticed */
export const notice = (k: UnitKind) => (k === 'spy' ? 0.45 : 1)

/** a troop's worth in a fight beside a swordsman's (1): the blow and the health of the original's three base troops */
export function worth(k: UnitKind) {
  switch (k) {
    case 'builder': case 'horse': case 'lion': return 0
    case 'spy': return 0.08
    case 'catapult': return 0.6
    case 'king': return 2.579
    case 'archer': case 'longbowman': case 'jonathan': return 1.019
    default: return 1
  }
}
export const share = (u: Unit) => u.hp / u.r.hp
export const power = (u: Unit) => worth(u.kind) * (0.35 + 0.65 * share(u))
export const sum = (us: readonly Unit[]) => { let s = 0; for (const u of us) s += power(u); return s }
/** what a finished tower or Temple is worth in a fight under it */
export function wallPower(w: World, b: Building) {
  if (b.dead || !b.done || (b.kind !== 'tower' && b.kind !== 'castle')) return 0
  const L = w.level(b)
  return (Math.sqrt((Math.min(L.hp, 3000) * 0.33 * L.dmg! * (L.shots ?? 1)) / L.every!) / 80.6) * (0.5 + (0.5 * b.hp) / L.hp)
}
/** how far a building of his strikes; the Catapult Tower's reach is what it was when the rule was made */
export const strikes = (w: World, b: Building) => (b.kind === 'cattower' ? 55 : w.level(b).range ?? 0)
export const clamp = (v: number, a: number, b: number) => (v < a ? a : v > b ? b : v)
/** v from a..b to c..d, held at the ends */
export const map = (v: number, a: number, b: number, c: number, d: number) => c + (d - c) * clamp((v - a) / (b - a), 0, 1)
