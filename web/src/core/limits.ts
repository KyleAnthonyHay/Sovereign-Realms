// Why one more building of a kind may not be had, in the original's words (UVLConstruction::BuildRefusal): how many a kingdom may raise,
// and the Temple's level it needs.
import { BUILDINGS, RULES, SINGLE, farmLimit, type BuildingKind } from './rules.ts'

/** how many at this level of the Temple; 0: as many as one likes */
export const limitAt = (k: BuildingKind, castle: number) => (k === 'farm' ? farmLimit(castle) : k === 'tower' ? RULES.maxTowers[castle - 1] : k === 'cattower' ? RULES.maxCatTowers : SINGLE.includes(k) ? 1 : 0)
export function refusal(k: BuildingKind, castle: number, have: number): string | null {
  const max = limitAt(k, castle), r = BUILDINGS[k], need = r.needsCastle ?? 0
  if (max && have >= max) return k === 'stable' ? 'Only one Horse Stable per kingdom' : k === 'granary' || k === 'treasury' ? `Only one ${r.name} per kingdom: raise it a level to hold more` : k === 'cattower' ? `Catapult Tower limit ${max} reached` : SINGLE.includes(k) ? `Only one ${r.name} per kingdom` : `${r.name} limit ${max} reached: raise the Temple for another`
  return castle < need ? (k === 'cattower' ? `The Catapult Tower needs a Temple of level ${need}, where catapults are made` : `The ${r.name} needs a Temple of level ${need}`) : null
}
