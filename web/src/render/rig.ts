// The troops' movements: poses worked out for every bone, written into one picture per kind, read back by the vertex shader.
import * as THREE from 'three'
import type { Model } from './models.ts'
import { crewCrank, towerRows } from './towerengine.ts'
import { figureRows, type Pace } from './figbake.ts'

export const FRAMES = 24
// ('stand': one still row, what a walk's steps grow out of; 'bash': a blow with the bow; 'aim..': the shot raised 25 and 50 degrees, lowered 20 and 40)
export const CLIPS = ['idle', 'walk', 'run', 'attack', 'work', 'dead', 'ride', 'rideAttack', 'pray', 'attack2', 'attack3', 'stand', 'bash', 'aimU1', 'aimU2', 'aimD1', 'aimD2'] as const
/** the shot's pitches, degrees: the level clip, then those above; the level clip, then those below */
export const AIM_UP = [0, 25, 50], AIM_DOWN = [0, -20, -40]
export type Clip = (typeof CLIPS)[number]
type E = [number, number, number]
/** turns about x (forward / back), y, z in radians, by bone; '@' = held to the world, not to the parent; '>' = moved by so much
 *  (metres, the model's axes); '*' = stretched by so much along its own axes; '-' = not there */
export type Pose = Record<string, E | '-' | undefined> & { root?: E; rootAt?: E }

const S = Math.sin, C = Math.cos, TAU = Math.PI * 2
const ease = (t: number) => { t = Math.min(1, Math.max(0, t)); return t * t * (3 - 2 * t) }
const key = (t: number, ks: [number, ...number[]][]): number[] => {
  let i = 0; while (i < ks.length - 2 && t > ks[i + 1][0]) i++
  const [a, b] = [ks[i], ks[i + 1]], k = ease((t - a[0]) / Math.max(1e-6, b[0] - a[0]))
  return a.slice(1).map((v, c) => v + (b[c + 1] - v) * k)
}

function legs(p: number, k: number, lift: number): Pose {
  const l = S(p) * k, r = -l
  return { LegL: [-l, 0, 0.03], LegR: [-r, 0, -0.03], ShinL: [Math.max(0, C(p + 0.5)) * lift + 0.08, 0, 0], ShinR: [Math.max(0, -C(p + 0.5)) * lift + 0.08, 0, 0] }
}
function cape(p: number, out: number, wave: number): Pose {
  const o: Pose = { Cape: [out * 0.5, 0, 0] }
  for (let c = 0; c < 5; c++) for (let s = 0; s < 4; s++) o[`Cape${c}${s}`] = [out * 0.2 + wave * S(p - s * 0.85 + c * 0.5) * (0.4 + 0.3 * s), 0, wave * 0.35 * S(p * 1 + c)]
  o.HairBack = [out * 0.5 + wave * S(p), 0, 0]; o.HairTips = [wave * S(p - 1) * 1.4, 0, 0]; o.HoodA = [out * 0.3, 0, 0]
  return o
}

/** astride: thighs out over the flanks and forward, knees bent */
const astride = (side: number): E => { const e = new THREE.Euler().setFromQuaternion(new THREE.Quaternion().setFromAxisAngle(new THREE.Vector3(0, 0, 1), side * 0.9076).multiply(new THREE.Quaternion().setFromAxisAngle(new THREE.Vector3(1, 0, 0), -0.698))); return [e.x, e.y, e.z] }
const SEAT = { LegL: astride(1), LegR: astride(-1), ShinL: [0.995, 0, 0] as E, ShinR: [0.995, 0, 0] as E }

const bowman = (k: string) => /Archer|Longbowman|Jonathan|Spy/.test(k)
function pose(kind: string, clip: Clip, t: number): Pose {
  if (clip === 'attack2' || clip === 'attack3' || clip === 'bash' || clip.startsWith('aim')) clip = 'attack'
  if (clip === 'stand') clip = 'idle'
  const p = t * TAU, spear = kind === 'U_Spearman', bow = bowman(kind), left = kind === 'U_Jonathan'           // (Jonathan holds his bow in the right hand)
  const B = left ? 'R' : 'L', D = left ? 'L' : 'R', sg = left ? -1 : 1
  if (clip === 'dead') {
    const f = ease(t * 1.7), g = ease(t * 2.4 - 0.2)
    return { ...cape(p, 0.1, 0), root: [-1.5 * f, 0.25 * f, 0], rootAt: [0, 0.2 * f + .06 * S(Math.PI * Math.min(1, Math.max(0, (t - .59) * 5))), -0.3 * f], ArmL: [-0.5 * g, 0, 1.1 * g], ArmR: [-0.4 * g, 0, -1.2 * g], LegL: [-0.35 * g, 0, 0.12], LegR: [-0.05, 0, -0.16 * g], ShinL: [0.6 * g, 0, 0], ShinR: [0.2 * g, 0, 0], Head: [0.15 * g, 0.5 * g, 0], Arrow: '-' }
  }
  // (a builder never rides: those rows of his are the Catapult Tower's man at the crank, one turn of it)
  if (clip === 'rideAttack' && kind === 'U_Builder') return crewCrank(t)
  if (clip === 'rideAttack') { const a = pose(kind, 'attack', t), lean = Array.isArray(a.Body) ? a.Body : [0, 0, 0]; return { ...a, Body: [lean[0] * 0.6, lean[1], 0], ...SEAT, root: undefined, rootAt: undefined } }
  const base: Pose = { Arrow: '-', Spyglass: kind === 'U_Spy' ? '-' : undefined }
  // both hands low before him, at the reins
  if (clip === 'ride') {
    const b = S(p) * 0.04
    return { ...base, ...cape(p, 0.45, 0.09), ...SEAT, Body: [0.05 + b, 0, 0], Chest: [0.04, 0, 0], Head: [-0.07 - b, 0, 0], ArmL: [-0.6 + b, 0, 0.1], ForeL: [-0.75, 0, 0], ArmR: [spear ? -0.35 : -0.55 + b, 0, -0.1], ForeR: [spear ? -0.4 : -0.75, 0, 0], ...(spear ? { 'Sword@': [0.1, 0, 0] as E } : {}), ...(bow ? { 'Bow@': [0.2, 0, 0] as E } : {}) }
  }
  // on one knee, head bowed
  if (clip === 'pray') {
    const b = S(p) * 0.015
    return { ...base, ...cape(p, 0.06, 0.02), rootAt: [0, -0.3, 0], Body: [0.16 + b, 0, 0], Chest: [0.1, 0, 0], Head: [0.42 + b, 0, 0], ArmL: [-0.49, -1.12, 0.35], ForeL: [-0.73, 0, 0], ArmR: [-0.49, 1.12, -0.35], ForeR: [-0.73, 0, 0], LegL: [-1.35, 0, 0.05], ShinL: [1.35, 0, 0], LegR: [0.12, 0, -0.05], ShinR: [1.45, 0, 0], ...(bow ? { 'Bow@': [0.3, 0, 0] as E } : {}) }
  }
  if (clip === 'idle') {
    const b = S(p) * 0.02
    return { ...base, ...cape(p, 0.12, 0.03), Chest: [0.015 + b, 0, 0], Head: [-b, S(p * 1) * 0.12, 0], ArmL: [b * 2 - 0.02, 0, 0.09], ArmR: [-b * 2, 0, -0.09], LegL: [0, 0, 0.05], LegR: [0, 0, -0.05], ...(spear ? { 'Sword@': [0.02, 0, 0] as E } : {}), ...(bow ? { 'Bow@': [0, 0, 0] as E } : {}) }
  }
  if (clip === 'walk' || clip === 'run') {
    const run = clip === 'run', k = run ? 0.86 : 0.52, a = S(p) * (run ? 0.85 : 0.42)
    return {
      ...base, ...legs(p, k, run ? 1.35 : 0.7), ...cape(p * 2, run ? 0.85 : 0.35, run ? 0.13 : 0.06),
      rootAt: [0, Math.abs(C(p)) * (run ? 0.075 : 0.035) - (run ? 0.05 : 0.02), 0], Body: [run ? 0.2 : 0.06, S(p) * 0.07, 0], Chest: [run ? 0.06 : 0.01, -S(p) * 0.14, 0], Head: [run ? -0.17 : -0.04, S(p) * 0.07, 0],
      ArmL: [bow && !left ? -0.12 - a * 0.25 : spear ? -0.1 : a, 0, 0.12], ArmR: [spear ? -0.08 : bow && left ? -0.12 + a * 0.25 : -a * 0.8, 0, -0.12], ForeL: [run ? -0.7 : -0.12, 0, 0], ForeR: [spear ? 0 : run ? -0.55 : -0.1, 0, 0],
      ...(spear ? { 'Sword@': [run ? 0.5 : 0.12, 0, 0] as E } : {}), ...(bow ? { 'Bow@': [0.5, 0, 0] as E } : {}),
    }
  }
  if (clip === 'work') {
    const [arm, fore, lean] = key(t, [[0, -0.5, -0.3, 0.32], [0.38, -2.5, -0.9, 0.02], [0.56, -2.55, -0.9, 0], [0.7, -0.75, -0.15, 0.42], [1, -0.5, -0.3, 0.32]])
    return { ...base, ...cape(p, 0.15, 0.04), Body: [lean, 0, 0], Chest: [lean * 0.4, 0.15, 0], Head: [-0.1, 0, 0], ArmR: [arm, 0, -0.12], ForeR: [fore, 0, 0], ArmL: [-0.7 + lean * 0.4, 0, 0.2], ForeL: [-0.5, 0, 0], LegL: [-0.3 - lean, 0, 0.1], ShinL: [0.45, 0, 0], LegR: [0.22 - lean, 0, -0.1], ShinR: [0.2, 0, 0] }
  }
  // attack: t = 0..1 over the wind-up, the blow (at `hit` of the way) and what follows
  if (bow) {
    const [up, draw, let_] = key(t, [[0, 0.25, 0, 0], [0.24, 1, 0.1, 0], [0.62, 1, 1, 0], [0.66, 1, 1, 1], [0.74, 1, 0.5, 1], [1, 0.35, 0, 1]])
    return {
      ...base, ...cape(p, 0.15, 0.04), Arrow: let_ > 0.5 || up < 0.6 ? '-' : [0, 0, 0], Body: [0, sg * -0.75 * up, 0], Chest: [0, sg * -0.5 * up, 0], Head: [0, sg * 1.2 * up, 0],
      [`Arm${B}`]: [-1.42 * up, sg * 0.0, sg * 0.75 * up], [`Fore${B}`]: [(left ? 0.72 : 0.72) * up, 0, 0], [`Arm${D}`]: [-1.3 * up, sg * (0.9 * up - 0.9 * draw), -sg * 0.35 * draw], [`Fore${D}`]: [-1.5 * up * (0.4 + 0.6 * draw), sg * 0.5 * up, 0],
      'Bow@': [0, 0, 0], LegL: [-0.22, 0, 0.12], LegR: [0.22, 0, -0.12], ShinL: [0.12, 0, 0], ShinR: [0.12, 0, 0],
    }
  }
  if (spear) {
    const [lv, th] = key(t, [[0, 0.5, 0], [0.3, 1, -0.5], [0.46, 1, 0.3], [0.54, 1, 1], [0.72, 1, 0.2], [1, 0.5, 0]])
    return { ...base, ...cape(p, 0.15, 0.04), Body: [0.1 + 0.12 * th, 0, 0], Chest: [0.05, 0.35 * th - 0.2, 0], Head: [-0.12, -0.3 * th + 0.2, 0], ArmR: [-0.45 - 0.8 * th, 0, -0.1], ForeR: [0.55 * th + 0.1, 0, 0], ArmL: [-0.35, 0, 0], 'Sword@': [1.5 * lv, 0, 0], LegL: [-0.42 - 0.12 * th, 0, 0.08], ShinL: [0.45, 0, 0], LegR: [0.35 + 0.1 * th, 0, -0.08], ShinR: [0.15, 0, 0] }
  }
  const [ax, az, fx, cy, bx] = key(t, [[0, -0.6, -0.2, -0.3, 0, 0.05], [0.32, -2.55, -0.55, -0.75, -0.5, -0.06], [0.44, -2.35, -0.45, -0.55, -0.35, 0], [0.55, -0.7, 0.35, 0.3, 0.5, 0.26], [0.7, -0.25, 0.45, 0.2, 0.6, 0.24], [1, -0.4, -0.1, -0.2, 0.1, 0.06]])
  return { ...base, ...cape(p, 0.3, 0.1), Body: [bx, cy * 0.3, 0], Chest: [bx * 0.5, cy, 0], Head: [-bx, -cy * 1.1, 0], ArmR: [ax, 0, az], ForeR: [fx, 0, 0], ArmL: [0.15 - cy * 0.5, 0, 0.35], ForeL: [-0.5, 0, 0], LegL: [-0.4, 0, 0.1], ShinL: [0.4, 0, 0], LegR: [0.38, 0, -0.1], ShinR: [0.15, 0, 0] }
}
function engine(clip: Clip, t: number): Pose {
  const p = t * TAU
  if (clip === 'walk' || clip === 'run') { const w: E = [p, 0, 0]; return { WheelFL: w, WheelFR: w, WheelRL: w, WheelRR: w, Chassis: [S(p * 2) * 0.012, 0, C(p) * 0.01] } }
  if (clip === 'attack') { const [a, s] = key(t, [[0, 0, 0], [0.56, -0.05, 0], [0.64, 1.45, 1], [0.7, 1.36, 1], [1, 0.9, 1]]); return { Arm: [a, 0, 0], Stone: s > 0.4 ? '-' : [0, 0, 0], Chassis: [t > 0.6 && t < 0.85 ? S((t - 0.6) * 25) * 0.05 : 0, 0, 0] } }
  if (clip === 'work') { const [a] = key(t, [[0, 0.9], [1, 0]]); return { Arm: [a, 0, 0], Stone: t < 0.9 ? '-' : [0, 0, 0], Crank: [p * 3, 0, 0] } }
  if (clip === 'dead') {
    // it breaks apart (VLCatapult.cpp BreakUp): the arm, two wheels, the crank and the pennant are thrown off and lie where they
    // fall; what is left tips over and goes into the ground. (way: to its left, to its front; metres a second out and up; degrees a second)
    const f = ease(t * 1.5), o: Pose = { Chassis: [0, 0, 0.22 * f], root: [0, 0, 0], rootAt: [0, -0.5 * f, 0], Stone: '-', Rope: '-' }
    for (const [n, wx, wz, out, up, turn, y0, rest] of BROKEN) {
      const tau = t * BREAK, l = Math.hypot(wx, wz), land = (up + Math.sqrt(up * up + 19.6 * (y0 - rest))) / 9.8, a = Math.min(tau, land), slide = tau > land ? (1 - Math.exp(-4 * (tau - land))) * 0.12 : 0
      o[n + '>'] = [(wx / l) * out * (a + slide), Math.max(rest - y0, up * a - 4.9 * a * a) + 0.5 * f, (wz / l) * out * (a + slide)]
      const q = new THREE.Quaternion().setFromAxisAngle(_v.set(wz / l, 0, -wx / l), (turn * a * Math.PI) / 180), e = new THREE.Euler().setFromQuaternion(q)
      o[n + '@'] = [e.x, e.y, e.z]
    }
    return o
  }
  return {}
}
/** how long the engine's break-up plays, seconds */
export const BREAK = 1.4
const _v = new THREE.Vector3()
const BROKEN: [string, number, number, number, number, number, number, number][] = [
  ['Arm', -0.25, -1, 2.3, 4.2, 150, 1.6, 0.25], ['WheelFL', 1, 0.5, 3.3, 1.8, 200, 0.4, 0.12], ['WheelRR', -1, -0.5, 3, 1.6, 170, 0.4, 0.12], ['Crank', -1, -0.4, 2.6, 3, 190, 1.02, 0.12], ['Pennant', 1, 0.3, 1.5, 2.6, 110, 2.34, 0.2],
]

/** the left arm with a torch in the fist: over the shoulder's side, the forearm level before him (rows FRAMES * CLIPS.length on) */
const TORCH: Pose = { ArmL: [-0.63, 0, 0.35], ForeL: [-0.91, 0, 0] }
export const carries = (name: string) => /King|Swordsman|Spearman|Builder/.test(name)
/** where a torch's grip sits on the forearm bone */
export const FIST: E = [0.01, -0.27, 0.03]

/** the king's scabbard: where the sheathed sword's grip is and how the sword is turned in it (the original's own figures, SM_KingB.json) */
const SHEATH_AT = new THREE.Vector3(0.23381, 0.88677, 0.31716)
const SHEATH_TURN = new THREE.Quaternion().setFromRotationMatrix(new THREE.Matrix4().set(0.975369, 0.039224, 0.217064, 0, 0.128349, -0.90124, -0.413876, 0, 0.179393, 0.431542, -0.884076, 0, 0, 0, 0, 1))
export const DRAWS = 24
export const sheathes = (name: string) => name === 'U_KingB'
/** the hand goes to the hilt, closes on it, and the sword comes out along the scabbard and round to the carry; in the hips' frame */
function drawRows(bones: { name: string; pivot: number[] }[], carry: (n: string) => THREE.Matrix4, put: (f: number, bone: string, m: THREE.Matrix4) => void) {
  type V = THREE.Vector3
  const V3 = THREE.Vector3, Q4 = THREE.Quaternion, at = (n: string) => new V3(...(bones.find((b) => b.name === n)!.pivot as E)), one = new V3(1, 1, 1)
  const hip = carry('Body').clone().invert(), rel = (n: string) => { const p = new V3(), q = new Q4(); hip.clone().multiply(carry(n)).decompose(p, q, new V3()); return { p, q } }
  const arm = rel('ArmR'), sword = rel('Sword'), sheath = SHEATH_AT.clone().sub(at('Body'))
  const upper = at('ForeR').sub(at('ArmR')), low = at('HandR').sub(at('ForeR')), grip = at('Sword').sub(at('HandR')), Lu = upper.length(), Lf = low.length()
  const flat = (v: V, d: V) => v.clone().addScaledVector(d, -v.dot(d)).normalize()
  // (the turn that lays a bone along `to` with its bend towards `bend`)
  const frame = (y: V, z: V) => { const x = new V3().crossVectors(y, z).normalize(); return new Q4().setFromRotationMatrix(new THREE.Matrix4().makeBasis(x, y, new V3().crossVectors(x, y))) }
  for (let f = 0; f < DRAWS; f++) {
    const d = f / (DRAWS - 1), travel = ease((d - 0.42) / 0.48), along = new V3(0.25882, -0.82796, -0.49749)
    const g = sheath.clone().lerp(sword.p, travel).add(along.multiplyScalar(-0.34).add(new V3(0, 0.1, 0.46)).multiplyScalar(Math.sin(travel * Math.PI)))
    const q = SHEATH_TURN.clone().slerp(sword.q, travel), wrist = g.clone().sub(grip.clone().applyQuaternion(q)), to = wrist.clone().sub(arm.p)
    const D = Math.min(Lu + Lf - 0.003, Math.max(Math.abs(Lu - Lf) + 0.02, to.length())), dir = to.normalize(), pole = flat(new V3(-0.6, -0.74, -0.3), dir)
    const c = (D * D + Lu * Lu - Lf * Lf) / (2 * D * Lu), el = dir.clone().multiplyScalar(c * Lu).addScaledVector(pole, Math.sqrt(Math.max(0, 1 - c * c)) * Lu), end = dir.clone().multiplyScalar(D)
    const u = el.clone().normalize(), l = end.clone().sub(el).normalize(), Z = new V3(0, 0, 1), rest = (v: V) => { const n = v.clone().normalize(); return frame(n, flat(Z, n)).invert() }
    const front = pole.clone().negate(), qa = frame(u, flat(front, u)).multiply(rest(upper)), qf = frame(l, flat(front, l)).multiply(rest(low))
    const p1 = arm.p.clone().add(el), p2 = arm.p.clone().add(end), out = (b: string, p: V, t: THREE.Quaternion) => put(f, b, new THREE.Matrix4().compose(p, t, one))
    // (at both ends the arm is the walk's own: the shader blends it in and out)
    out('ArmR', arm.p, qa); out('ForeR', p1, qf); out('HandR', p2, q)
    const taken = ease(travel / 0.12), held = p2.clone().add(grip.clone().applyQuaternion(q))
    out('Sword', sheath.clone().lerp(held, taken), q)
  }
}

export function bakeRig(name: string, model: Model, pace?: Pace) {
  const bones = model.bones!.map((b) => ({ ...b })), nb = bones.length, W = nb * 3, sets = carries(name) ? 2 : 1, draws = sheathes(name) ? DRAWS : 0, rows = name === 'U_CatTower' ? towerRows() : null, Hh = rows ? rows.length : FRAMES * CLIPS.length * sets + draws, data = new Float32Array(W * Hh * 4)
  const id = (n: string) => bones.findIndex((b) => b.name === n)
  if (id('Sword') >= 0 && id('HandR') >= 0) bones[id('Sword')].parent = id('HandR')
  const M = bones.map(() => new THREE.Matrix4()), R = bones.map(() => new THREE.Quaternion()), T = new THREE.Matrix4(), Q = new THREE.Quaternion(), e = new THREE.Euler(), v = new THREE.Vector3()
  // one row of the picture: every bone's place in the pose `ps`
  const row = (ps: Pose, at: number, first: boolean) => {
    {
      const root = new THREE.Matrix4(), rq = new THREE.Quaternion()
      if (ps.root) { rq.setFromEuler(e.set(...ps.root)); root.makeRotationFromQuaternion(rq) }
      if (ps.rootAt) root.setPosition(...ps.rootAt)
      const done = new Set<number>()
      const solve = (b: number) => {
        if (done.has(b)) return
        done.add(b)
        const k = bones[b], par = k.parent
        if (par >= 0) solve(par)
        const pm = par >= 0 ? M[par] : root, pr = par >= 0 ? R[par] : rq, pp = par >= 0 ? bones[par].pivot : [0, 0, 0]
        v.set(k.pivot[0] - pp[0], k.pivot[1] - pp[1], k.pivot[2] - pp[2]).applyMatrix4(pm)
        const held = ps[k.name + '@'], own = ps[k.name], off = ps[k.name + '>']
        if (off && off !== '-') { v.x += off[0]; v.y += off[1]; v.z += off[2] }
        if (held && held !== '-') Q.setFromEuler(e.set(...held)); else { Q.copy(pr); if (own && own !== '-') Q.multiply(new THREE.Quaternion().setFromEuler(e.set(...own))) }
        R[b].copy(Q); T.makeRotationFromQuaternion(Q); T.setPosition(v); M[b].copy(T)
        const big = ps[k.name + '*']; if (big && big !== '-') M[b].scale(new THREE.Vector3(...big))
      }
      for (let b = 0; b < nb; b++) solve(b)
      if (first) drawRows(bones, (n) => M[id(n)], (i, n, mat) => { const m = mat.elements, o = ((Hh - draws + i) * W + id(n) * 3) * 4; for (let r = 0; r < 3; r++) for (let c = 0; c < 4; c++) data[o + r * 4 + c] = m[c * 4 + r] })
      for (let b = 0; b < nb; b++) {
        const m = M[b].elements, o = (at * W + b * 3) * 4, hide = ps[bones[b].name] === '-' ? 0 : 1
        for (let r = 0; r < 3; r++) { data[o + r * 4] = m[r] * hide; data[o + r * 4 + 1] = m[4 + r] * hide; data[o + r * 4 + 2] = m[8 + r] * hide; data[o + r * 4 + 3] = m[12 + r] }
      }
    }
  }
  if (rows) rows.forEach((ps, i) => row(ps, i, false))
  else for (let set = 0; set < sets; set++) CLIPS.forEach((clip, c0) => {
    const ci = c0 + set * CLIPS.length
    for (let f = 0; f < FRAMES; f++) {
      const once = clip === 'attack' || clip === 'attack2' || clip === 'attack3' || clip === 'bash' || clip.startsWith('aim') || clip === 'dead' || (name === 'U_Catapult' && clip === 'work') || (name === 'U_Builder' && clip === 'rideAttack')
      const t = f / (once ? FRAMES - 1 : FRAMES), ps = name === 'U_Catapult' ? engine(clip, t) : pose(name, clip, t)
      if (set && clip !== 'dead') Object.assign(ps, TORCH)
      row(ps, ci * FRAMES + f, draws > 0 && !set && clip === 'idle' && !f)
    }
  })
  // the men's own movements are the original's, joint by joint (figbake.ts); what is left above: prayer, the bowmen's shot, the crank
  if (pace && !rows && name !== 'U_Catapult') for (let set = 0; set < sets; set++) figureRows(name, model, pace, FRAMES, set, (clip, f, r) => {
    if (clip === 'carry') { if (!set && !f && draws) { const mat = (n: string) => { const o = id(n) * 12; return new THREE.Matrix4().set(r[o], r[o + 1], r[o + 2], r[o + 3], r[o + 4], r[o + 5], r[o + 6], r[o + 7], r[o + 8], r[o + 9], r[o + 10], r[o + 11], 0, 0, 0, 1) }; drawRows(bones, mat, (i, n, m4) => { const m = m4.elements, o = ((Hh - draws + i) * W + id(n) * 3) * 4; for (let q = 0; q < 3; q++) for (let c = 0; c < 4; c++) data[o + q * 4 + c] = m[c * 4 + q] }) } return }
    const c0 = (CLIPS as readonly string[]).indexOf(clip); if (c0 >= 0) data.set(r, ((c0 + set * CLIPS.length) * FRAMES + f) * W * 4)
  })
  const tex = new THREE.DataTexture(data, W, Hh, THREE.RGBAFormat, THREE.FloatType)
  tex.magFilter = tex.minFilter = THREE.NearestFilter; tex.needsUpdate = true
  return tex
}
