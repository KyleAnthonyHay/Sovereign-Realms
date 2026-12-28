// The enemy commander: ai/commander.ts and the files beside it.
import { TROOPS, type UnitKind } from '../core/rules.ts'
export { Commander } from './ai/commander.ts'
export { power } from './ai/profile.ts'
export const cost = (k: UnitKind) => TROOPS[k]
