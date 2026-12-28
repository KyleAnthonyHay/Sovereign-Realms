// The Catapult Tower's own engine on its deck, after VLCatapultTower.cpp (Pose, PoseCrew, BreakUp): a turntable that comes
// round to the mark, the arm wound down to its catch, let go, wound down again, loaded and let up to its rest, with its one
// man at the crank, the cradle and the bucket. The movement is one row of poses a thirtieth of a second, not clips.
import * as THREE from 'three'
import type { Pose } from './rig.ts'

type E = [number, number, number]
const RAD = Math.PI / 180, RATE = 30
/** the original's numbers (VLCatapultTower.h, VLBattle.h) */
export const TOWER = {
  deck: 7.5, windUp: 1.5, reload: 6.5, loose: 0.18, rest: 28, cocked: -24, loosed: 78, turns: 5, crew: 1.25, walk: 2.5 * 1.25,
  windFrom: 0.06, windTo: 0.34, pickFrom: 0.45, carryFrom: 0.53, liftFrom: 0.66, loadAt: 0.76, raiseFrom: 0.84, pullFrom: 0.8, fall: 1.4,
  // where the man stands (the engine's frame: metres to its front, to its left): at the crank, at the cradle, at the bucket
  stand: [[-2.02, -1.42], [-0.28, -1.95], [-2.3, -1.32]] as [number, number][],
  // what he faces there (the same frame): the crank, the cradle's stones, the bucket of the cocked arm
  look: [[-1.25, -1.1], [0.95, -1.95], [-2.6, 0]] as [number, number][],
}
const T = TOWER, ramp = (x: number, a: number, b: number) => Math.min(1, Math.max(0, (x - a) / Math.max(b - a, 1e-4))), smooth = (x: number) => { x = Math.min(1, Math.max(0, x)); return x * x * (3 - 2 * x) }, mix = (a: number, b: number, k: number) => a + (b - a) * k
const WIND = Math.round(T.windUp * RATE), LOAD = Math.round(T.reload * RATE), DEAD = Math.round(T.fall * RATE), W0 = 1, L0 = W0 + WIND + 1, D0 = L0 + LOAD + 1
const PIVOT = new THREE.Vector3(0, 2.35, 0.45), TIE = new THREE.Vector3(0, 2.2, -1.6), BUCKET = new THREE.Vector3(0, 3.055, -2.7), ROPE = new THREE.Vector3(0, 1.19, -1.25), PILE = new THREE.Vector3(-1.95, 0.945, 0.95)
const _a = new THREE.Vector3(), _q = new THREE.Quaternion(), _e = new THREE.Euler(), UP = new THREE.Vector3(0, 1, 0), X = new THREE.Vector3(1, 0, 0)
/** a point of the arm when the arm stands at `deg` */
const onArm = (p: THREE.Vector3, deg: number, out = new THREE.Vector3()) => out.copy(p).sub(PIVOT).applyAxisAngle(X, deg * RAD).add(PIVOT)

/** the engine with its arm at `arm` degrees: the crank goes round with the arm both ways, the rope runs from the windlass to its tie */
function at(arm: number, lever: number, load: boolean, rope: boolean, rock = 0): Pose {
  const o: Pose = { Arm: [arm * RAD, 0, 0], Crank: [-(T.loosed - arm) * ((360 * T.turns) / (T.loosed - T.cocked)) * RAD, 0, 0], Lever: [lever * RAD, 0, 0], Chassis: [rock * RAD, 0, 0], Stone: load ? [0, 0, 0] : '-', Shot: '-' }
  onArm(TIE, arm, _a).sub(ROPE); const len = _a.length()
  if (rope && len > 0.01) { _e.setFromQuaternion(_q.setFromUnitVectors(UP, _a.divideScalar(len))); o['Rope@'] = [_e.x, _e.y, _e.z]; o['Rope*'] = [1, len, 1] } else o.Rope = '-'
  return o
}
/** the boulder he carries: from the cradle in his arms to the bucket (t = the share of the reload) */
function carried(t: number): E | null {
  if (t <= T.pickFrom + 0.05 || t >= T.loadAt) return null
  const s = T.crew, [pa, pl] = T.stand[1], [la, ll] = T.stand[2], hold = (a: number, l: number, f: number, k: number) => _a.set(l + (k ? 0.45 * s : 0), 1.05 * s, a + (k ? 0 : 0.45 * s) * f)
  if (t < T.carryFrom) hold(pa, pl, 1, 0).lerp(PILE, 1 - smooth(ramp(t, T.pickFrom + 0.05, T.carryFrom)))
  else if (t < T.liftFrom) { const k = smooth(ramp(t, T.carryFrom, T.liftFrom - 0.03)), a = hold(pa, pl, 1, 0).clone(); hold(la, ll, 1, 1); _a.lerpVectors(a, _a, k) }
  else { const a = hold(la, ll, 1, 1).clone(); _a.lerpVectors(a, onArm(BUCKET, T.cocked), smooth(ramp(t, T.liftFrom, T.loadAt - 0.02))) }
  return [_a.x - PILE.x, _a.y - PILE.y, _a.z - PILE.z]
}
// what is thrown off as the tower falls (BreakUp): the arm, the crank and the lever (way: to its left, to its front; metres a
// second out and up; degrees a second; the height it starts at)
const THROWN: [string, number, number, number, number, number, number][] = [['Arm', -0.3, -1, 2.6, 3.8, 150, 2.35], ['Crank', -1, -0.3, 2.8, 3, 190, 0.98], ['Lever', -1, -0.6, 2.2, 3.4, 120, 0.54]]

/** every row of the engine's picture: at rest; the wind-up; from the throw to the arm at rest again; the break-up */
export function towerRows(): Pose[] {
  const rows: Pose[] = [at(T.rest, -14, true, true)]
  for (let i = 0; i <= WIND; i++) { const w = i / WIND; rows.push(at(mix(T.rest, T.cocked, smooth(ramp(w, 0, T.pullFrom - 0.05))) - 1.5 * ramp(w, T.pullFrom, 1), mix(-14, 10, smooth(ramp(w, T.pullFrom, 0.98))), true, true)) }
  for (let i = 0; i <= LOAD; i++) {
    const s = i / RATE, t = s / T.reload, q = Math.max(0, s - T.loose), quiver = 8 * Math.exp(-4.5 * q) * Math.cos(q * 24), rock = -(30 / 11.1) * Math.exp(-4 * s) * Math.sin(11.1 * s)
    const arm = s < T.loose ? mix(T.cocked, T.loosed, Math.pow(s / T.loose, 1.6)) : t < T.raiseFrom ? mix(T.loosed, T.cocked, smooth(ramp(t, T.windFrom, T.windTo))) + quiver : mix(T.cocked, T.rest, smooth(ramp(t, T.raiseFrom, 0.99)))
    const o = at(arm, t < T.windFrom ? 10 : -14, s < T.loose * 0.6 || t >= T.loadAt, s >= T.loose && t >= T.windFrom, rock), c = carried(t)
    if (c) { o.Shot = undefined; o['Shot>'] = c }
    rows.push(o)
  }
  for (let i = 0; i <= DEAD; i++) {
    const s = i / RATE, f = smooth(s / 0.6), o = at(T.cocked, -14, false, false)
    o.Chassis = [6 * f * RAD, 0, -9 * f * RAD]
    for (const [n, wx, wz, out, up, turn, y0] of THROWN) {
      const l = Math.hypot(wx, wz), own = o[n] as E
      o[n + '>'] = [(wx / l) * out * s, up * s - 4.9 * s * s, (wz / l) * out * s]
      _e.setFromQuaternion(_q.setFromAxisAngle(_a.set(wz / l, 0, -wx / l), turn * s * RAD).multiply(new THREE.Quaternion().setFromEuler(new THREE.Euler(...own))))
      o[n + '@'] = [_e.x, _e.y, _e.z]; void y0
    }
    rows.push(o)
  }
  return rows
}
const OUT: [number, number, number] = [0, 0, 0]
const between = (r: number, n: number) => { const f = Math.min(n - 1e-3, Math.max(0, r)), i = Math.floor(f); OUT[0] = i; OUT[1] = Math.min(n, i + 1); OUT[2] = f - i; return OUT }
/** which two rows and how far between them: `wind` seconds into the wind-up, or `since` seconds after the throw, or `dead` seconds into its fall */
export function towerRow(wind: number, since: number, dead: number) {
  if (dead >= 0) { between(dead * RATE, DEAD); OUT[0] += D0; OUT[1] += D0 }
  else if (wind > 0) { between(wind * RATE, WIND); OUT[0] += W0; OUT[1] += W0 }
  else if (since < T.reload) { between(since * RATE, LOAD); OUT[0] += L0; OUT[1] += L0 }
  else { OUT[0] = OUT[1] = 0; OUT[2] = 0 }
  return OUT
}
/** the man's station (0 the crank, 1 the cradle, 2 the bucket) and whether his hands are at work, by the share of the reload */
export function crewAt(t: number): [number, boolean] {
  return t < T.windFrom ? [0, false] : t < T.windTo ? [0, true] : t < T.pickFrom ? [1, false] : t < T.carryFrom ? [1, true] : t < T.liftFrom ? [2, false] : t < T.loadAt ? [2, true] : t < T.raiseFrom ? [0, false] : [0, true]
}
