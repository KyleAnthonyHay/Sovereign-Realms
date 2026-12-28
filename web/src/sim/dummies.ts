// The practice dummies in the Barracks' yard (the original's actors tagged Dummy, VLConstruction.cpp): a hero's own arrow
// sticks in one, a blade or a bow's swipe knocks it (VLKing::HitDummies, VLArrow.cpp). They take no harm and stop no one.
import { cos, sin } from '../core/det.ts'
import type { Building } from './world.ts'

/** where they stand by the building's model: metres to its right and to its front (render/life.data.ts PROPS, kind 4) */
const YARD: Record<string, number[]> = { SM_BarracksYard: [3.75, 1.75, 5.75, 3.5, 7, 5.75] }
/** its trunk for an arrow (radius, height); how far a blade (230 cm) and a bow's swipe (BashReach 190 cm) find it */
export const DUMMY = { r: 0.45, h: 1.9, blade: 2.3, bash: 1.9 }
/** the dummies of a finished building: x, y on the map, one after the other */
export function dummiesOf(b: Building, out: number[] = []) {
  const src = b.done ? YARD[b.model] : undefined; if (!src) return out
  const c = cos(b.yaw), s = sin(b.yaw)
  for (let i = 0; i < src.length; i += 2) out.push(b.x + src[i] * c + src[i + 1] * s, b.y + src[i] * s - src[i + 1] * c)
  return out
}
