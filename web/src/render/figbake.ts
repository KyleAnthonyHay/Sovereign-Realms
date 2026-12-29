// The troops' clips, made with the same joints as the heroes are posed with (figure.ts, which is VLKing.cpp's PoseFigure): a
// figure is walked, run, stood, sat and made to cut for a moment, and what it showed is written down, a row a picture.
// In the original every troop is posed like this each frame; here many share the rows, which costs nothing while they are drawn.
import * as THREE from 'three'
import type { Unit } from '../sim/world.ts'
import type { Model } from './models.ts'
import { CUT_T, Rig, paceOf, strideOf } from './figure.ts'
import { AIM_DOWN, AIM_UP } from './rig.ts'

/** four breaths: after so long a standing figure is where it began */
export const IDLE_LOOP = (4 * 2 * Math.PI) / 1.9
/** seconds he takes to topple, and how far over and up (VLKing.cpp TickDeath: stiffly, as a wooden toy, on to his left side) */
export const FALL = 0.55
const ROLL = (84 * Math.PI) / 180, LIFT = 0.18
const ease = (t: number) => t * t * (3 - 2 * t)

export interface Pace { walk: number; run: number; scale: number; draw?: number }
/** what a clip's rows are: `frames` of them a clip; `torch` 1 for the set with the left fist up */
export function figureRows(name: string, model: Model, r: Pace, frames: number, torch: number, put: (clip: string, frame: number, row: Float32Array) => void) {
  const rig = new Rig(name, model), W0 = model.bones!.length * 3, row = new Float32Array(W0 * 4)
  const u = { on: 0, r, vz: 0, jump: 0, perch: 0, dead: 0, kind: name === 'U_KingB' ? 'king' : 'swordsman', hand: undefined, ctrl: null, swing: -1, order: { t: 'idle' }, target: 0 } as unknown as Unit
  const builder = name === 'U_Builder', armed = model.bones!.some((b) => b.name === 'Sword' || b.name === 'Hammer')
  const pair = (strideOf(name) / 100) * paceOf(name, r.walk)     // (a pair of steps, m; a loop is two)
  /** a figure that has gone on like this for a while, then `frames` pictures of it `dt` apart */
  const take = (clip: string, dt: number, o: { v?: number; gait?: number; guard?: number; draw?: number; seated?: number; cut?: (i: number) => number; kind?: number; loop?: number; shot?: boolean; pitch?: number; bash?: number }, warm = 2) => {
    const f = rig.make(0), v = o.v ?? 0, draw = o.draw ?? 0, seated = o.seated ?? 0
    f.pitch = o.pitch ?? 0; if (o.bash) f.bashT = o.bash
    f.gait = o.gait ?? 0; f.guard = o.guard ?? 0; f.hold = o.guard ? 9 : 0; f.loop = o.loop ?? 0; f.speed = v * 100
    for (let i = -warm * frames; i < frames; i++) {
      const cut = o.cut && i >= 0 ? o.cut(i) : -1
      if (o.guard) f.hold = 9
      if (o.bash && i >= 0) f.bash = (o.bash * i) / (frames - 1)
      if (o.shot && i >= 0) { const t = i / (frames - 1), all = r.draw ?? 0.86; f.shotDraw = all - 2 * rig.reach; f.shot = t <= 0.64 ? (t / 0.64) * all : all + ((t - 0.64) / 0.36) * 0.24 }
      rig.pose(f, u, row, W0, i === 0 && o.cut ? 0 : dt, 0, v, 0, cut, o.kind ?? 0, draw, seated, 1, r.scale, torch)
      if (i >= 0) put(clip, i, row)
    }
  }
  take('idle', IDLE_LOOP / frames, { loop: IDLE_LOOP })
  // (two pairs of steps a clip, so that the cloak's ripples come round with it)
  const wl = (2 * pair) / r.walk, rl = (2 * pair * 1.35) / r.run
  take('walk', wl / frames, { v: r.walk, gait: 1, loop: wl })
  take('run', rl / frames, { v: r.run, gait: 2, loop: rl })
  take('ride', IDLE_LOOP / frames, { loop: IDLE_LOOP, seated: 1 })
  if (name === 'U_KingB') take('carry', IDLE_LOOP / frames, { loop: IDLE_LOOP, draw: 1 }, 0)        // (where the drawn sword is carried: the draw ends there, rig.ts)
  if (armed) {
    // the cuts, each from the battle stance and back to it; the Builder's third is his hammer's up-down-up, which is his work too
    const kinds = builder ? [0, 1, 3] : [0, 1, 2]
    kinds.forEach((k, n) => take(n ? `attack${n + 1}` : 'attack', CUT_T[k] / (frames - 1), { guard: 1, draw: 1, kind: k, cut: (i) => (CUT_T[k] * i) / (frames - 1) * 0.9999 }, 1))
    if (builder) take('work', 1 / frames, { guard: 1, draw: 1, kind: 3, cut: (i) => i / frames }, 1)
    else take('rideAttack', CUT_T[0] / (frames - 1), { guard: 1, draw: 1, kind: 0, seated: 1, cut: (i) => (CUT_T[0] * i) / (frames - 1) * 0.9999 }, 1)
  }
  // a shot: to the quiver, to the string, the draw, and 0.24 s of letting go (the rows up to 0.64 of the clip are the time to the loosing)
  if (model.bones!.some((b) => b.name === 'Bow')) {
    take('attack', 0.03, { shot: true }, 1); take('rideAttack', 0.03, { shot: true, seated: 1 }, 1)
    // (the same shot raised and lowered: the rows between are mixed as they are drawn; a blow with the bow, the Longbowman's a longer jab)
    for (let k = 1; k < 3; k++) { take('aimU' + k, 0.03, { shot: true, pitch: AIM_UP[k] }, 1); take('aimD' + k, 0.03, { shot: true, pitch: AIM_DOWN[k] }, 1) }
    const T = name === 'U_Longbowman' ? 0.65 : 0.42; take('bash', T / (frames - 1), { bash: T }, 1)
  }
  // he falls as he stood
  const f0 = new Float32Array(W0 * 4), m = new THREE.Matrix4(), t = new THREE.Matrix4(), out = new Float32Array(W0 * 4)
  { const keep = put; put = (_c, i, rw) => { if (!i) f0.set(rw) }; take('', IDLE_LOOP / frames, { loop: IDLE_LOOP }, 0); put = keep }
  for (let i = 0; i < frames; i++) put('stand', i, f0)
  for (let i = 0; i < frames; i++) {
    const e = ease(i / (frames - 1)); t.makeRotationZ(-ROLL * e).setPosition(0, LIFT * e, 0)
    for (let b = 0; b < W0 / 3; b++) {
      const o = b * 12
      m.set(f0[o], f0[o + 1], f0[o + 2], f0[o + 3], f0[o + 4], f0[o + 5], f0[o + 6], f0[o + 7], f0[o + 8], f0[o + 9], f0[o + 10], f0[o + 11], 0, 0, 0, 1).premultiply(t)
      const q = m.elements; for (let k = 0; k < 3; k++) { out[o + k * 4] = q[k]; out[o + k * 4 + 1] = q[4 + k]; out[o + k * 4 + 2] = q[8 + k]; out[o + k * 4 + 3] = q[12 + k] }
    }
    put('dead', i, out)
  }
}
