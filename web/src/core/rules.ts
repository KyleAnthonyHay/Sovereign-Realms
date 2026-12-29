// The game's numbers, as the Unreal game has them (VLBattle.cpp, VLConstruction.cpp): metres, seconds, gold and food.
export type UnitKind = 'king' | 'jonathan' | 'swordsman' | 'spearman' | 'archer' | 'longbowman' | 'builder' | 'spy' | 'catapult' | 'horse' | 'lion'
export type BuildingKind = 'castle' | 'farm' | 'mine' | 'treasury' | 'granary' | 'barracks' | 'range' | 'workshop' | 'stable' | 'tower' | 'cattower' | 'church'

export interface Troop {
  name: string; plural: string; hp: number; dmg: number; vsBuilding: number; every: number; hitAt: number; reach: number; min: number
  acquire: number; sight: number; pop: number; gold: number; food: number; time: number; walk: number; run: number; r: number
  ranged: boolean; hero?: boolean; siege?: boolean; mount?: boolean; needs?: { b: BuildingKind; level: number }; at?: BuildingKind; max?: number; resist?: number
  model: string; portrait: number; about: string
  /** metres a second of his arrow */
  arrow: number
}
const T = (t: Partial<Troop> & Pick<Troop, 'name' | 'hp' | 'dmg' | 'model' | 'portrait' | 'about'>): Troop => ({
  plural: t.name + 's', vsBuilding: 1, every: 1.25, hitAt: 0.42, reach: 1.7, min: 0, acquire: 40, sight: 16.9, arrow: 68.31, pop: 1, gold: 0, food: 0, time: 0, walk: 4.2, run: 7.6, r: 0.5, ranged: false, ...t,
})
export const TROOPS: Record<UnitKind, Troop> = {
  king: T({ name: 'King David', hp: 600, dmg: 90, every: 1.1, reach: 2.1, pop: 0, model: 'U_KingB', portrait: 0, hero: true, plural: 'King David', about: 'The king himself. Rises again at the Temple if he falls. Tab: play him.' }),
  jonathan: T({ name: 'Jonathan', hp: 450, dmg: 168, vsBuilding: 0.5, every: 2.6, hitAt: 0.75, reach: 36, acquire: 42, sight: 19.5, arrow: 121, ranged: true, pop: 0, gold: 1125, food: 500, time: 0.05, walk: 5.2, run: 10, model: 'U_Jonathan', portrait: 1, hero: true, plural: 'Jonathan', at: 'castle', max: 1, needs: { b: 'castle', level: 3 }, about: 'David\'s friend and the best bow in the realm. One only.' }),
  swordsman: T({ name: 'Swordsman', plural: 'Swordsmen', hp: 280, dmg: 29, food: 125, time: 18, model: 'U_Swordsman', portrait: 2, at: 'barracks', about: 'The line of battle. Strong against archers and walls.' }),
  spearman: T({ name: 'Spearman', plural: 'Spearmen', hp: 380, dmg: 29, food: 180, time: 26, walk: 3.15, run: 5.7, reach: 2.55, resist: 0.2, model: 'U_Spearman', portrait: 26, at: 'barracks', needs: { b: 'barracks', level: 3 }, about: 'Slow and steady behind a tall shield: arrows do a fifth less.' }),
  archer: T({ name: 'Archer', hp: 150, dmg: 48, vsBuilding: 0.42, every: 2.4, hitAt: 0.7, reach: 31.2, acquire: 42, sight: 19.5, ranged: true, food: 105, time: 16, model: 'U_Archer', portrait: 3, at: 'range', about: 'Strikes from afar, and falls fast to a sword.' }),
  longbowman: T({ name: 'Longbowman', plural: 'Longbowmen', hp: 210, dmg: 80, vsBuilding: 0.35, every: 3.2, hitAt: 0.9, reach: 39, acquire: 52.5, sight: 24.4, ranged: true, food: 170, time: 24, model: 'U_Longbowman', portrait: 25, at: 'range', needs: { b: 'range', level: 3 }, about: 'A heavier bow that carries a quarter further.' }),
  builder: T({ name: 'Builder', hp: 110, dmg: 8, acquire: 0, pop: 0, gold: 150, food: 100, time: 28, model: 'U_Builder', portrait: 5, at: 'castle', about: 'Builds, repairs and claims mines.' }),
  spy: T({ name: 'Spy', plural: 'Spies', hp: 90, dmg: 18, vsBuilding: 0.2, every: 3.4, reach: 22, acquire: 0, arrow: 57.2, sight: 33.8, ranged: true, gold: 440, food: 250, time: 24, walk: 8.75, run: 11, model: 'U_Spy', portrait: 4, at: 'castle', max: 1, needs: { b: 'castle', level: 3 }, about: 'Unseen until he is close or strikes. Sees twice as far as any troop.' }),
  catapult: T({ name: 'Catapult', hp: 450, dmg: 150, vsBuilding: 4, every: 6, hitAt: 0.75, reach: 50, min: 12, acquire: 50, ranged: true, siege: true, pop: 3, gold: 325, food: 175, time: 45, walk: 3.78, run: 6.84, r: 1.5, model: 'U_Catapult', portrait: 6, at: 'workshop', about: 'Breaks buildings and bodies of men. Helpless up close.' }),
  horse: T({ name: 'Chestnut Horse', hp: 700, dmg: 0, food: 200, time: 60, walk: 11, run: 11, r: 0.73, mount: true, model: 'U_Horse', portrait: 24, at: 'stable', about: 'Heroes, swordsmen, spearmen and archers ride it at 11 metres a second. It takes the blows meant for its rider, and the rider a fifth less.' }),
  lion: T({ name: 'Lion of Judah', plural: 'Lion of Judah', hp: 1200, dmg: 150, vsBuilding: 0, hitAt: 0.36, reach: 2.75, acquire: 2.75, pop: 0, walk: 11, run: 11, r: 0.73, mount: true, model: 'U_Lion', portrait: 27, about: 'Given to a hero who prays seven minutes at the altar. Runs, leaps, flies on seven wingbeats, dives and pounces.' }),
}
/** an archer of a Watch Tower's own, up on its lookout (VLTroop.cpp, MakeTowerGuard): lighter than one trained */
export const GUARD = { hp: 125, dmg: 40, vsBuilding: 0.5 }
export const TROOP_KINDS = Object.keys(TROOPS) as UnitKind[]

export interface Level {
  gold: number; food: number; time: number; hp: number; castle?: number
  housing?: number; ceiling?: number; storage?: number; shots?: number; dmg?: number; every?: number; range?: number; yield?: number; speed?: number
}
export interface BuildingRule {
  name: string; model: string; models?: string[]; portrait: number; group?: 'Economy' | 'Military' | 'Defence'; w: [number, number]; d: [number, number]; h: number; sight: number
  needsCastle?: number; levels: Level[]; trains?: UnitKind[]; about: string; muzzle?: number; icon: number
}
const priced = (g: number) => Math.round((g * 1.25) / 5) * 5
const L = (gold: number, food: number, time: number, hp: number, more: Partial<Level> = {}): Level => ({ gold: priced(gold), food: priced(food), time: time * 2, hp, ...more })

// w = [left, right] along the building's own x; d = [back, front] along its front axis (map yaw 0: the front faces south)
export const BUILDINGS: Record<BuildingKind, BuildingRule> = {
  castle: {
    name: 'Temple', model: 'SM_Castle', portrait: 11, w: [-11.5, 11.5], d: [-15, 11.5], h: 13.5, sight: 40, icon: 27, muzzle: 12, trains: ['builder', 'spy', 'jonathan'], about: 'The heart of the realm. Lose it and the battle is lost.',
    levels: ([[0, 0, 0, 13, 60, 8400, 600, 1, 36], [300, 0, 80, 27, 80, 10500, 1000, 2, 36], [550, 150, 90, 40, 100, 12600, 1500, 2, 40], [850, 300, 110, 53, 125, 14700, 2200, 3, 40], [1200, 450, 130, 70, 150, 16800, 3000, 3, 44], [1650, 650, 150, 87, 175, 18900, 4000, 4, 44], [2200, 900, 180, 109, 200, 21000, 5500, 4, 48]] as number[][])
      .map(([g, f, s, housing, ceiling, hp, storage, shots, dmg]) => L(g, f, s, hp, { housing, ceiling, storage, shots, dmg, every: 1.4, range: 10, yield: 10 })),
  },
  farm: {
    name: 'Farm', model: 'SM_Farmstead_A', models: ['SM_Farmstead_A', 'SM_Farmstead_B', 'SM_Farmstead_C'], portrait: 16, group: 'Economy', w: [-11.5, 11.5], d: [-9, 10], h: 7.5, sight: 18, icon: 5, about: 'Brings in food and houses troops.',
    levels: [L(90, 0, 28, 1000, { yield: 14, housing: 7 }), L(200, 0, 60, 1300, { yield: 20, housing: 10 }), L(340, 60, 80, 1600, { yield: 27, housing: 13 })],
  },
  mine: {
    name: 'Gold Mine', model: 'SM_RD_MinePortal', portrait: 17, w: [-2.6, 2.6], d: [-6, 0.8], h: 4, sight: 20, icon: 6, about: 'Claimed from the rock: brings in gold.',
    levels: [L(140, 0, 32, 1250, { yield: 10 }), L(220, 0, 60, 1600, { yield: 16 }), L(360, 100, 80, 2000, { yield: 23 })],
  },
  treasury: {
    name: 'Treasury', model: 'SM_Treasury', portrait: 20, group: 'Economy', w: [-6.5, 6.5], d: [-5, 4.5], h: 9.5, sight: 16, icon: 47, about: 'Holds more gold.',
    levels: [L(140, 0, 32, 1100, { storage: 400 }), L(200, 0, 60, 1450, { storage: 900, castle: 2 }), L(340, 80, 80, 1800, { storage: 1600, castle: 3 })],
  },
  granary: {
    name: 'Granary', model: 'SM_Granary', portrait: 19, group: 'Economy', w: [-7, 7], d: [-5.5, 5.5], h: 10.5, sight: 16, icon: 46, about: 'Holds more food.',
    levels: [L(120, 0, 28, 900, { storage: 400 }), L(180, 0, 60, 1200, { storage: 900, castle: 2 }), L(320, 80, 80, 1500, { storage: 1600, castle: 3 })],
  },
  barracks: {
    name: 'Barracks', model: 'SM_BarracksYard', portrait: 13, group: 'Military', w: [-9.5, 10], d: [-9, 10], h: 9.5, sight: 18, icon: 36, trains: ['swordsman', 'spearman'], about: 'Trains Swordsmen, and Spearmen at level 3.',
    levels: [L(110, 0, 32, 1600, { speed: 1 }), L(200, 100, 60, 1920, { speed: 1.35 }), L(380, 180, 80, 2240, { speed: 1.8 })],
  },
  range: {
    name: 'Archery Range', model: 'SM_ArcheryHall', portrait: 14, group: 'Military', w: [-10, 10], d: [-7, 7.5], h: 7.5, sight: 18, icon: 37, trains: ['archer', 'longbowman'], about: 'Trains Archers, and Longbowmen at level 3.',
    levels: [L(125, 0, 32, 1400, { speed: 1 }), L(200, 100, 60, 1680, { speed: 1.35 }), L(380, 180, 80, 1960, { speed: 1.8 })],
  },
  workshop: {
    name: 'Siege Workshop', model: 'SM_SiegeWorkshop', portrait: 15, group: 'Military', w: [-9, 9], d: [-7.5, 7.5], h: 7, sight: 18, icon: 44, needsCastle: 4, trains: ['catapult'], about: 'Builds Catapults.',
    levels: [L(220, 0, 44, 1500, { speed: 1 }), L(260, 120, 60, 1800, { speed: 1.35 }), L(440, 220, 80, 2100, { speed: 1.8 })],
  },
  stable: {
    name: 'Horse Stable', model: 'SM_HorseStable', portrait: 23, group: 'Military', w: [-7.9, 7.9], d: [-6.4, 6.4], h: 9.75, sight: 18, icon: 36, needsCastle: 3, trains: ['horse'], about: 'Trains riding horses for food. Each horse uses one troop space.',
    levels: [L(160, 0, 32, 1500, { speed: 1 })],
  },
  tower: {
    name: 'Watch Tower', model: 'SM_WatchTower', portrait: 18, group: 'Defence', w: [-5.5, 5.5], d: [-5.5, 7.5], h: 20.7, sight: 48, icon: 7, muzzle: 11.85, about: 'Shoots at foes and sees far.',
    levels: [L(160, 0, 54, 1800, { dmg: 35, every: 1.2, range: 43.2, shots: 1 }), L(250, 0, 60, 2300, { dmg: 60, every: 0.95, range: 48.6, shots: 1 }), L(370, 0, 80, 2800, { dmg: 85, every: 0.8, range: 54, shots: 1 })],
  },
  cattower: {
    name: 'Catapult Tower', model: 'SM_CatapultTower', portrait: 22, group: 'Defence', w: [-6.5, 6], d: [-6.5, 7], h: 9, sight: 48, icon: 42, needsCastle: 4, muzzle: 9.5, about: 'Hurls great stones at massed foes.',
    levels: [L(440, 0, 60, 2600, { dmg: 150, every: 8, range: 60, shots: 1 })],
  },
  church: {
    name: 'Church', model: 'SM_Church', portrait: 12, group: 'Economy', w: [-4.4, 4.4], d: [-4, 4], h: 14, sight: 16, icon: 27, about: 'A sanctuary for the town. Troop research and healing are not yet available.',
    levels: [L(140, 0, 32, 1500)],
  },
}
export const BUILDABLE: BuildingKind[] = ['farm', 'treasury', 'granary', 'barracks', 'range', 'workshop', 'stable', 'tower', 'cattower', 'church']

export const RULES = {
  gold: 400, food: 300, swordsmen: 5, archers: 3, builders: 1, payout: 6, respawn: 100, restDelay: 8, restRate: 0.04,
  maxBuilders: [2, 3, 3, 4, 4, 5, 6], maxTowers: [3, 3, 4, 4, 5, 5, 6], maxCatTowers: 2, perSite: 4, repair: 28, cancelRefund: 0.75, demolishRefund: 0.3, siteHealth: 0.15, gap: 1, spyCooldown: 300,
  // a tree of size 1 (kind A or B), a rock, with one Builder; trees this near a plot go; the ground under a plot is this level; a Builder looks this far for work
  fell: 12, rock: 10, margin: 1.5, level: 0.3, look: 26, atWork: 1.7, hammer: 23,
  // the castle's workers build this far from its walls; the catapult tower's nearest shot; the corners' share of its health; a tower's archers
  zone: 25, catMin: 15, cornerShare: 0.12, restock: 40, lookout: 3,
  // a building's own arrows: metres a second, and what they do to walls
  arrow: 57.2, arrowWall: 0.5,
  // where a building fell nobody walks for this long; one that lies as rubble first, a second more (3 s of rubble + 0.6)
  fall: 2.6, fallGrid: 3.6,
}
/** one of each in a realm */
export const SINGLE: BuildingKind[] = ['treasury', 'granary', 'stable']
export const farmLimit = (castle: number) => 2 + castle
/** how a battle begins: as always; both sides raised to the utmost (the original's Test World); as always, with the DEV tools */
export type Mode = 'normal' | 'max' | 'blank'
export type Stance = 'aggressive' | 'defensive' | 'hold'
export type Difficulty = 0 | 1 | 2
export const DIFFICULTY = ['Easy', 'Normal', 'Hard'] as const
