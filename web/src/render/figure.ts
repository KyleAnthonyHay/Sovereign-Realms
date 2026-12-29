// The heroes and the Spy, joint by joint each frame, as VLKing.cpp poses them (Animate, PoseFigure, UpdateSword), VLSpy.cpp their
// glass and hood: feet planted by the way gone, the three cuts, the battle stance, the jump and the give of the knees, the seat.
// What comes out is one row of matrices, read by the troops' own shader. Lengths here are the original's centimetres and degrees.
import * as THREE from 'three'
import type { Unit } from '../sim/world.ts'
import { CUTS } from '../sim/hands.ts'
import type { Model } from './models.ts'

type V = THREE.Vector3; type Q = THREE.Quaternion
const D = Math.PI / 180, S = Math.sin, C = Math.cos, TAU = 2 * Math.PI
const clamp = (x: number, a: number, b: number) => Math.min(b, Math.max(a, x))
const mix = (a: number, b: number, t: number) => a + (b - a) * t
const smooth = (x: number) => { x = clamp(x, 0, 1); return x * x * (3 - 2 * x) }
const step = (a: number, b: number, x: number) => smooth((x - a) / (b - a))
const to = (x: number, want: number, by: number) => x + clamp(want - x, -by, by)
const SA = new THREE.Vector3(), SU = new THREE.Vector3(), SC = new THREE.Vector3(), SS = new THREE.Vector3(), SB = new THREE.Vector3(), SH = new THREE.Vector3(), SF = new THREE.Vector3(), SG = new THREE.Vector3(), SP = new THREE.Vector3(), SQ = new THREE.Quaternion()
/** the quiver's mouth is that way from its joint; from an arrow's fist to its point as modelled (VLArcherCombat.h QuiverAxis, VLArrow.h Dir) */
const QUIVER = new THREE.Vector3(-0.32557, 0.94552, 0), ARROW_WAY = new THREE.Vector3(0.044, 0.42, 0.906).normalize()
const UP = new THREE.Vector3(0, 1, 0), AX = new THREE.Vector3(1, 0, 0), AZ = new THREE.Vector3(0, 0, 1)
/** a place or a way in the original's axes (ahead, right, up) in the model's (left, up, ahead) */
const at = (f: number, r: number, u: number, out = new THREE.Vector3()) => out.set(-r, u, f)
const t1 = new THREE.Quaternion(), t2 = new THREE.Quaternion(), t3 = new THREE.Quaternion(), v1 = new THREE.Vector3(), v2 = new THREE.Vector3(), v3 = new THREE.Vector3(), v4 = new THREE.Vector3(), v5 = new THREE.Vector3(), m1 = new THREE.Matrix4()
/** the original's rotator: pitch (nose up), yaw (to the right), roll (right side down) */
const rot = (q: Q, p: number, y: number, r: number) => q.setFromAxisAngle(UP, -y * D).multiply(t1.setFromAxisAngle(AX, -p * D)).multiply(t1.setFromAxisAngle(AZ, r * D))

// ---------------------------------------------------------------- the numbers of a pose
const DROP = 0, SHIFT = 1, PLEAN = 2, PTWIST = 3, PSIDE = 4, CLEAN = 5, CTWIST = 6, CSIDE = 7, HLEAN = 8, HTWIST = 9, LP = 10, LIN = 11, LOUT = 12, LEL = 13, RP = 14, RIN = 15, ROUT = 16, REL = 17
const FLX = 18, FRX = 21, THL = 24, KNL = 25, THR = 26, KNR = 27, TILT = 28, BX = 29, N = 32
const lower = (c: number) => c === DROP || c === SHIFT || (c >= FLX && c < THL)
type P = Float32Array
function guard(p: P) {
  p[DROP] = 8; p[SHIFT] = 0; p[FRX] = 26; p[FRX + 1] = 7; p[FRX + 2] = 0; p[FLX] = -20; p[FLX + 1] = -9; p[FLX + 2] = 0
  p[PLEAN] = 4; p[PTWIST] = -6; p[PSIDE] = 0; p[CLEAN] = 10; p[CTWIST] = -16; p[CSIDE] = 0; p[HLEAN] = 4; p[HTWIST] = -5
  p[RP] = 10; p[RIN] = 12; p[ROUT] = 8; p[REL] = 52; p[LP] = 16; p[LIN] = 10; p[LOUT] = 14; p[LEL] = 45; p[BX] = 0.8; p[BX + 1] = -0.56; p[BX + 2] = 0.2
}
// hip shift, drop, pelvis twist, lean, chest twist, lean, side, head twist, lean | sword arm: pitch, across, out, elbow, the blade's way | the other arm | in the air: right thigh, knee, left thigh, knee, tilt
const KEYS: Record<string, number[]> = {
  sideWind: [-5, 7, 12, 2, 42, 3, -3, 10, 2, 76, -78, 0, 62, -0.55, 0.8, 0.22, 40, 22, 16, 60, 45, 80, -15, 45, -6],
  sideMid: [2, 9, -2, 5, 14, 8, 0, 2, 5, 76, -32, 0, 40, 0.5, 0.85, 0.08, 10, 10, 22, 70, 28, 55, -22, 58, 2],
  sideHit: [7, 9, -12, 7, -22, 12, 2, -8, 7, 78, 6, 0, 14, 0.95, -0.3, 0, -20, 0, 26, 80, 10, 30, -30, 70, 10],
  sideFollow: [8, 9, -18, 8, -52, 14, 4, -24, 8, 72, 58, 0, 42, -0.1, -0.98, -0.1, -36, 0, 30, 60, 5, 25, -26, 60, 12],
  diagWind: [-6, 6, 10, 0, 34, -2, -4, 6, 0, 135, -30, 15, 95, -0.45, 0.4, 0.8, 50, 10, 22, 60, 55, 85, -20, 50, -10],
  diagHit: [8, 10, -12, 8, -26, 20, 3, -8, 10, 55, 12, 4, 12, 0.93, -0.3, -0.2, -28, 0, 28, 70, 15, 30, -35, 75, 16],
  diagFollow: [9, 10, -16, 9, -46, 24, 5, -14, 12, 22, 42, 0, 25, 0.45, -0.65, -0.62, -40, 0, 30, 60, 5, 25, -30, 60, 22],
  lowLeft: [5, 10, -14, 8, -42, 18, 4, -12, 9, 30, 50, 0, 45, 0.2, -0.7, -0.68, -30, 0, 28, 60, 8, 30, -30, 65, 14],
  frontRise: [3, 9, -2, 5, -6, 8, 0, -2, 5, 75, 10, 4, 15, 0.96, -0.1, 0.25, 5, 5, 24, 60, 30, 55, -22, 55, 3],
  highRight: [-4, 6, 10, 0, 30, -3, -4, 6, 0, 135, -30, 15, 70, -0.3, 0.45, 0.84, 45, 10, 20, 55, 50, 80, -15, 45, -8],
}
const PLACE = [SHIFT, DROP, PTWIST, PLEAN, CTWIST, CLEAN, CSIDE, HTWIST, HLEAN, RP, RIN, ROUT, REL, BX, BX + 1, BX + 2, LP, LIN, LOUT, LEL, THR, KNR, THL, KNL, TILT]
/** when each pose is reached, which, and how it is gone into: 0 ease in and out, 1 gathering speed, 2 slowing, 3 even */
const SWINGS = [
  { at: [0, 0.24, 0.36, 0.445, 0.63, 1], pose: ['', 'sideWind', 'sideMid', 'sideHit', 'sideFollow', ''], ease: [0, 0, 1, 3, 2, 0] },
  { at: [0, 0.26, 0.445, 0.63, 1], pose: ['', 'diagWind', 'diagHit', 'diagFollow', ''], ease: [0, 0, 1, 2, 0] },
  { at: [0, 0.26, 0.42, 0.58, 1], pose: ['', 'lowLeft', 'frontRise', 'highRight', ''], ease: [0, 0, 1, 2, 0] },
]
// (the last: the Builder's hammer at his work, up-down-up, three blows in a second: VLKing.cpp Swings[3])
SWINGS.push({ at: [0, 0.1, 0.19, 0.29, 0.43, 0.53, 0.64, 0.75, 1], pose: ['', 'lowLeft', 'frontRise', 'highRight', 'diagHit', 'lowLeft', 'frontRise', 'highRight', ''], ease: [0, 0, 1, 2, 1, 2, 1, 2, 0] })
/** how long each lasts (s), and when its (first) blow lands */
/** a pair of steps at a walk, cm: the original's StrideLength (DA_*: SM_*.json "stride", 1.8 m where it names none) */
const STRIDE: Record<string, number> = { U_Archer: 170, U_Longbowman: 176, U_Spy: 260 }
export const strideOf = (name: string) => STRIDE[name] ?? 180
/** how much further a figure's feet reach than a troop's: only a hero whose pace is not a troop's (VLKing.cpp StrideScale; the troops keep 1 at any pace) */
export const paceOf = (name: string, walk: number) => (name === 'U_Jonathan' ? Math.sqrt(walk / 4.2) : 1)
export const CUT_T = [CUTS[0].T, CUTS[1].T, CUTS[2].T, 1], CUT_HIT = [CUTS[0].hit, CUTS[1].hit, CUTS[2].hit, 0.19]
function key(name: string, p: P) { guard(p); const k = KEYS[name]; if (k) for (let i = 0; i < k.length; i++) p[PLACE[i]] = k[i] }

/** what one of them remembers from picture to picture */
export interface Fig {
  phase: number; gait: number; idle: number; air: number; rise: number; crouch: number; cv: number; left: boolean; fell: number; falling: boolean; guard: number; hold: number; speed: number
  /** the cut: which, seconds into it (-1: none), what was shown, and the pose the last one left off in */
  kind: number; swing: number; was: number; shown: P; carry: P; carried: boolean
  /** how his pace changes (cm/s2); baked: the seconds after which his idling comes round again (0: lived) */
  acc: number; loop: number
  /** the cloak: how far out, and its waves */
  /** each panel's hinge as it was, its way and how that changes, its pitch, roll and yaw and how fast they go (14 a panel); the clock of its
   *  ripples; how far back the legs reach; the way he faced; the hair: two angles and their rates a lock, and the way the head faced */
  shot: number; shotDraw: number; arrow: boolean; cape: Float32Array;
  /** the shot as shown: how far the bow is up and the hand on the arrow (0..1), degrees it is raised; a blow with the bow: seconds into it (-1: none) of so many */
  aimW: number; handW: number; held: number; clock: number; pitch: number; bash: number; bashT: number
  capeT: number; back: number; cyaw: number; hair: Float32Array; hyaw: number
  /** the Spy: his glass, the seconds he stands about, his hood */
  raise: number; still: number; hood: number[]; ax: number; pv: number; yaw: number
  wrist: Q; row: number; fresh: boolean
  /** this picture's footfalls (1 the left, 2 the right), how hard he came down (cm/s), and whether he brakes hard */
  plant: number; landed: number; skid: boolean; down: number
  /** where the blade is, in his own frame (metres): its middle and its tip; whether it leaves a trail */
  mid: V; tip: V; trail: boolean
}
const fig = (row: number): Fig => ({ phase: 0, gait: 0, idle: 0, air: 0, rise: 0, crouch: 0, cv: 0, left: false, fell: 0, falling: false, guard: 0, hold: 0, speed: 0, acc: 0, loop: 0, kind: 2, swing: -1, was: -1, shot: -1, shotDraw: 0.34, aimW: 0, handW: 0, held: 0, clock: 0, pitch: 0, bash: -1, bashT: 0.42, arrow: false, shown: new Float32Array(N), carry: new Float32Array(N), carried: false, cape: new Float32Array(5 * 4 * 14), capeT: 0, back: -20, cyaw: 0, hair: new Float32Array(16), hyaw: 0, raise: 0, still: 0, hood: [0, 0, 0, 0, 0, 0], ax: 0, pv: 0, yaw: 0, wrist: new THREE.Quaternion(), row, fresh: true, plant: 0, landed: 0, skid: false, down: 3, mid: new THREE.Vector3(), tip: new THREE.Vector3(), trail: false })

/** the way the blade and the glass point as modelled (ahead, right, up) */
const BLADE = at(0.841, 0, 0.541).normalize(), GLASS = at(0.83867, -0.05693, 0.54166).normalize()
const p = new Float32Array(N), A = new Float32Array(N), B = new Float32Array(N), leg = { roll: 0, pitch: 0, knee: 0 }

/** a leg from hip to sole: how the thigh turns out and forward, and how the knee bends */
function solveLeg(x: number, y: number, z: number, L: number, K: number) {
  for (let i = 0; i < 2; i++) {
    const h = Math.sqrt(y * y + z * z), d = clamp(Math.sqrt(x * x + h * h), 10, L + K - 0.05)
    leg.roll = Math.atan2(-y, -z) / D; leg.knee = 180 - Math.acos(clamp((L * L + K * K - d * d) / (2 * L * K), -1, 1)) / D
    leg.pitch = (Math.atan2(x, h) + Math.acos(clamp((L * L + d * d - K * K) / (2 * L * d), -1, 1))) / D
    // (the foot is one with the shin: tilted, it is lifted by what its toe or heel would dig in)
    if (!i) { const t = (leg.pitch - leg.knee) * D; z += t > 0 ? 7.5 * S(t) : 17.5 * S(-t) }
  }
}

export class Rig {
  readonly n: number
  private parent: number[]; private off: V[]; private piv: V[]
  private q: Q[]; private w: V[]; private rel: Q[]
  private id: Record<string, number> = {}
  private cols: number[][] = []
  private stride: number
  private elbow: [number, number]; private thigh: number; private shin: number; private hip: number
  private bow: { side: number; arm: number; fore: number; frame: Q; turned: Q; along: V; back: V; mid: V; draw: number; drawFore: number; grip: V } | null = null
  /** each kind's own bow (VLTroop.cpp BeginPlay): seconds to the quiver and as long again to the string; where the quiver's mouth is and how far up it the
   *  hand takes hold (m); how the bow is carried: the arm out and forward (degrees), how much of the gait's swing it takes; the string back in three stages */
  readonly reach: number; private quiver = QUIVER; private mouth = 0.29; private carryOut = 8; private carryPitch = 26; private carrySwing = 0.3; private staged = false
  private pull = [1, 1]; private pullD = [new THREE.Vector3(), new THREE.Vector3()]; private name: string
  private figQ = new THREE.Quaternion()
  /** each bone's size this picture (the bowmen's sleeves: VLArcherCombat.cpp Soften); whether any is not 1; the sleeves that are eased */
  private sc: Float32Array; private scaled = false; private sleeves = false
  /** each panel of the cloak: how long it is and how far it hangs away from him as modelled (cm, degrees); the locks of hair */
  private panel: { len: number; slope: number }[][] = []; private hairs: number[] = []
  readonly sword: boolean; readonly spy: boolean
  /** King David himself (his run, his leap and his landing have more to them); what is swung (a sword, the Builder's hammer: -1 none); a scabbard; the spear */
  private david: boolean; private weapon: number; private sheath: boolean; private spear: boolean; private blade: V
  constructor(name: string, model: Model) {
    this.name = name
    const bones = model.bones!; this.n = bones.length
    bones.forEach((b, i) => (this.id[b.name] = i))
    this.parent = bones.map((b) => b.parent); if (this.id.Sword !== undefined) this.parent[this.id.Sword] = this.id.HandR
    this.piv = bones.map((b) => new THREE.Vector3(...b.pivot)); this.off = bones.map((_, i) => this.piv[i].clone().sub(this.parent[i] >= 0 ? this.piv[this.parent[i]] : v1.set(0, 0, 0)))
    this.sc = new Float32Array(bones.length).fill(1); this.sleeves = this.id.HairBack !== undefined
    this.q = bones.map(() => new THREE.Quaternion()); this.w = bones.map(() => new THREE.Vector3()); this.rel = bones.map(() => new THREE.Quaternion())
    for (let c = 0; c < 5; c++) { const l: number[] = []; for (let r = 0; r < 4; r++) if (this.id[`Cape${c}${r}`] !== undefined) l.push(this.id[`Cape${c}${r}`]); if (l.length) this.cols.push(l) }
    const I = this.id, y = (b: string) => this.piv[I[b]].y * 100
    this.elbow = model.elbow ?? [14, 33]; this.thigh = y('LegL') - y('ShinL'); this.shin = y('ShinL'); this.hip = y('LegL')
    this.sword = I.Sword !== undefined && I.Sheath !== undefined; this.spy = I.Spyglass !== undefined
    this.weapon = I.Sword ?? I.Hammer ?? -1; if (this.weapon >= 0) this.parent[this.weapon] = I.HandR
    this.stride = strideOf(name); this.sheath = I.Sheath !== undefined; this.spear = name === 'U_Spearman'; this.david = name === 'U_KingB'
    this.reach = name === 'U_Jonathan' ? 0.22 : 0.26
    if (name === 'U_Jonathan') { this.quiver = at(0.15643, -0.49384, 0.85543).normalize(); this.mouth = 0.5975; this.carryOut = 16; this.carryPitch = 32; this.staged = true }
    else if (name === 'U_Longbowman') { this.carryOut = 16; this.carryPitch = 52; this.carrySwing = 0.12 }
    else if (name === 'U_Spy') { this.quiver = at(0, -0.37461, 0.92718).normalize(); this.mouth = 0.2825 }
    this.panel = this.cols.map((col) => col.map((b, r) => {
      const at_ = (k: number) => this.piv[k], n = col.length
      let dx = -5, dz = -28
      if (r + 1 < n) { dx = (at_(col[r + 1]).z - at_(b).z) * 100; dz = (at_(col[r + 1]).y - at_(b).y) * 100 } else if (r > 0) { dx = (at_(b).z - at_(col[r - 1]).z) * 115; dz = (at_(b).y - at_(col[r - 1]).y) * 115 }
      return { len: Math.max(5, Math.hypot(dx, dz)), slope: Math.atan2(-dx, -dz) / D }
    }))
    for (const k of ['HairBack', 'HairTips', 'HairLeft', 'HairRight']) if (I[k] !== undefined) this.hairs.push(I[k])
    this.blade = model.blade ? new THREE.Vector3(...model.blade).normalize() : BLADE.clone()
    if (this.weapon >= 0) this.off[this.weapon].copy(this.piv[this.weapon]).sub(this.piv[I.HandR])
    if (I.Bow !== undefined) {
      const fore = this.parent[I.Bow], right = fore === I.ForeR, U = this.piv[I.BowStringU], L = this.piv[I.BowStringL], along = U.clone().sub(L).normalize(), string = U.clone().add(L).multiplyScalar(0.5).sub(this.piv[I.Bow])
      const mid = string.clone(), back = string.clone().addScaledVector(along, -string.dot(along)).normalize(), drawFore = right ? I.ForeL : I.ForeR
      // the bow is turned in the fist, about its own length, until its string lies 32 degrees inside the forearm (towards the body when the
      // forearm points ahead) and not out to the side as it was modelled (VLArcherCombat.cpp Setup: BowCant, GripRest)
      const side = right ? -1 : 1, grip = this.off[I.Bow], toElbow = grip.clone().negate().addScaledVector(along, grip.dot(along)).normalize(), inside = new THREE.Vector3().crossVectors(along, toElbow)
      if (inside.x * side > 0) inside.negate()
      const canted = toElbow.clone().multiplyScalar(C(32 * D)).addScaledVector(inside, S(32 * D)).normalize()
      let cant = Math.atan2(new THREE.Vector3().crossVectors(back, canted).dot(along), back.dot(canted))
      if (back.clone().applyAxisAngle(along, cant).distanceTo(canted) > 0.05) cant = -cant
      this.bow = { side, arm: right ? I.ArmR : I.ArmL, fore, frame: this.hold(new THREE.Quaternion(), along, canted).invert(), turned: new THREE.Quaternion().setFromAxisAngle(along, cant), along, back, mid, draw: right ? I.ArmL : I.ArmR, drawFore, grip: (I.Arrow !== undefined ? this.piv[I.Arrow] : this.piv[drawFore].clone().setY(this.piv[drawFore].y - 0.28)).clone().sub(this.piv[drawFore]) }
    }
  }
  /** the turn of a bow that stands along `up` with its string towards `back` */
  private hold(q: Q, up: V, back: V) { const y = v3.copy(up).normalize(), z = v4.copy(back).addScaledVector(y, -back.dot(y)).normalize(); return q.setFromRotationMatrix(m1.makeBasis(v5.crossVectors(y, z), y, z)) }
  make(row: number) { return fig(row) }

  /** the clocks move on. `now`: how far his cut is (s); `dt` 0: nothing moves. vx, vy: his way ahead and to his right (m/s) */
  private tick(f: Fig, u: Unit, dt: number, cut: number, ahead: number, right: number, scale: number) {
    const up = !!u.on, r = u.r, speed = up ? 0 : Math.hypot(ahead, right) * 100, walk = r.walk * 100, run = r.run * 100, vz = up ? 0 : u.vz * 100
    const falling = !up && (u.jump > (u.perch ?? 0) + 0.002 || u.vz > 0) && !u.dead
    f.plant = 0; f.landed = 0; f.skid = false
    if (falling) { f.fell = Math.max(0, -vz); if (!f.falling && vz > 0) f.left = S(f.phase) > 0 }
    else if (f.falling) { f.landed = f.fell; f.cv += Math.min(0.036 * f.fell * (1 + 0.24 * (u.kind === 'king' ? step(190, 900, f.fell) : 0)), 34); f.fell = 0 }
    f.falling = falling
    const want = falling ? Math.min(f.gait, 1) : speed < 12 ? 0 : (1 + clamp((speed - walk) / Math.max(1, run - walk), 0, 1)) * clamp(speed / (walk * 0.8), 0, 1), ss = paceOf(this.name, r.walk)
    f.gait = up ? 0 : f.gait + (want - f.gait) * Math.min(1, dt * 9)
    // (gone backwards the steps run backwards)
    const stride = this.stride * ss * (1 + 0.35 * clamp(f.gait - 1, 0, 1)), back = ahead < -0.3 * Math.abs(right) - 0.05
    f.phase = ((f.phase + (back ? -1 : 1) * (speed / stride) * dt * TAU) % TAU + TAU) % TAU
    f.idle += dt; f.air = to(f.air, falling ? 1 : 0, dt * (falling ? 9 : 14)); f.rise += (clamp(vz / 616, -1, 1) - f.rise) * Math.min(1, dt * 14)
    for (let left = Math.abs(f.crouch) > 1e-4 || Math.abs(f.cv) > 1e-4 ? dt : 0; left > 0;) { const h = Math.min(left, 1 / 90); left -= h; f.cv += (-169 * f.crouch - 20.8 * f.cv) * h; f.crouch += f.cv * h }
    if (f.crouch > 1) { f.crouch = 1; f.cv = Math.min(f.cv, 0) } f.crouch = Math.max(f.crouch, -0.08)
    // the stance: up with a cut, held a second after it
    if (cut >= 0) f.hold = 1; else f.hold = Math.max(0, f.hold - dt)
    const stance = u.hand && u.ctrl ? u.hand.out && u.hand.guard > 0 : f.hold > 0
    f.guard = to(f.guard, this.weapon >= 0 && stance ? 1 : 0, dt * (stance ? 1 / 0.14 : 2.5))
    // footfalls, read off the stride
    const lift = C(f.phase + 0.3), down = +(lift <= 0) | (+(lift >= 0) << 1)
    if (!falling && speed > 60 && dt > 0) { f.plant = down & ~f.down; if (f.speed > walk && (f.speed - speed) / dt > 1500 * (run / 760)) f.skid = true }
    // (how he gathers pace or loses it, cm/s2: the battle's steps are coarser than the pictures, so it is taken over a moment)
    if (dt > 0) f.acc += (clamp((speed - f.speed) / dt, -8000, 8000) - f.acc) * Math.min(1, dt * 12)
    f.down = down; f.speed = dt > 0 ? speed : f.speed
  }

  /** the whole pose of this moment into f's row. `cut`: seconds into his cut (-1: none), `kind` which; `draw` 0 in its scabbard .. 1 the sword out; `seated` 0..1, `side` whence he came to the saddle; `torch` 0..1 held up in the left fist */
  pose(f: Fig, u: Unit, data: Float32Array, W0: number, dt: number, yaw: number, vx: number, vy: number, cut: number, kind: number, draw: number, seated: number, side: number, scale: number, torch = 0) {
    const cy = C(yaw), sy = S(yaw), ahead = vx * cy + vy * sy, right = vx * sy - vy * cy
    if (cut < 0) f.swing = -1
    else { if (f.swing < 0 || cut < f.swing || kind !== f.kind) { f.carried = f.swing >= 0; if (f.carried) f.carry.set(f.shown); f.kind = kind } f.swing = cut }
    this.tick(f, u, dt, cut, ahead, right, scale)
    const W = clamp(f.gait, 0, 1), R = clamp(f.gait - 1, 0, 1), idle = 1 - W, sw = S(f.phase), cw = C(f.phase), up = !!u.on, breath = up ? 0 : S(f.idle * 1.9), david = this.david
    const G = smooth(f.guard) * smooth(draw), carry = this.weapon >= 0 ? smooth((draw - 0.6) / 0.4) : 0, rise = Math.max(f.rise, 0), fall = Math.max(-f.rise, 0), ss = paceOf(this.name, u.r.walk), air = f.air
    p.fill(0)
    // walking and running: the feet are placed along the way he goes, the pelvis rides lowest when they are furthest apart
    p[DROP] = W * (0.5 + 1.5 * R + (3.4 + 1.6 * R) * ss * ss * ss * sw * sw)
    const lc = C(f.phase + 0.3), reach = W * (23 + 7 * R) * ss, lift = W * (6 + 10 * R) * Math.sqrt(ss)
    let fl = reach * sw, fr = -reach * sw, zl = lc > 0 ? lift * lc ** 1.2 : 0, zr = lc < 0 ? lift * (-lc) ** 1.2 : 0
    p[PLEAN] = W * (2 + 4 * R); p[PTWIST] = sw * (5 + 3 * R) * W; p[CLEAN] = W * mix(5, 21, R) + breath * 0.8 * idle; p[CTWIST] = -sw * (6 + 6 * R) * W; p[CSIDE] = cw * 2 * W
    p[HLEAN] = p[CLEAN] * 0.35 + breath * 0.5 * idle; p[HTWIST] = S(f.idle * (f.loop ? TAU / f.loop : 0.45)) * 5 * idle
    const swing = W * (22 + 14 * R), back = W * R * 14, pump = W * (6 + 10 * R), fold = W * mix(28, 92, R)
    p[LP] = -sw * swing - back; p[RP] = sw * swing - back; p[LOUT] = p[ROUT] = 2 + breath * 1.2 * idle + 5 * W * R; p[LIN] = p[RIN] = 8 * W * R; p[LEL] = idle * 16 + fold - pump * sw; p[REL] = idle * 22 + fold + pump * sw
    p[RP] = mix(p[RP], -8 + sw * swing * 0.6 - W * R * 10, carry); p[REL] = mix(p[REL], 10 + W * (8 + 40 * R), carry); p[ROUT] = mix(p[ROUT], 4, carry); p[RIN] = mix(p[RIN], 0, carry)
    p[BX] = 1; p[BX + 1] = 0.22; p[BX + 2] = -0.42 + 0.27 * W * R
    if (david && R > 0) {
      const run = R * (1 - air), heel = run * lc * lc, drive = S(f.phase - 0.26), lag = S(f.phase - 0.52), hz = heel * (7 - 5 * Math.sign(lc) * sw)
      if (lc > 0) { zl += hz; fl -= 6 * heel } else { zr += hz; fr -= 6 * heel }
      p[PSIDE] -= 3 * run * cw; p[CSIDE] += 2 * run * cw; p[CTWIST] -= run * (16 * drive - 12 * sw); p[HTWIST] += 3 * drive * run; p[CLEAN] += run * (2 * S(2 * f.phase - 0.4) + 4 * clamp(f.acc / 2700, -1, 1))
      const pu = (42 * drive - 36 * sw) * run, be = (20 * lag - 16 * sw) * run
      p[LP] -= pu; p[RP] += pu * (1 - carry); p[LEL] -= be; p[REL] += be * (1 - carry)
    }
    { // (sideways and backwards the feet go that way too)
      const n = Math.hypot(ahead, right), a = n > 0.2 ? Math.abs(ahead) / n : 1, b = n > 0.2 ? right / n * (ahead < -0.3 * Math.abs(right) - 0.05 ? -1 : 1) : 0
      p[FLX] = fl * a; p[FLX + 1] = fl * b * 0.8; p[FLX + 2] = zl; p[FRX] = fr * a; p[FRX + 1] = fr * b * 0.8; p[FRX + 2] = zr
    }
    // in the air: rising with the leading knee up, opening out over the top, reaching down for the ground
    const hi = f.rise > 0, th = hi ? mix(40, 50, rise) : mix(40, 18, fall), kn = hi ? mix(65, 75, rise) : mix(65, 22, fall), tt = hi ? mix(5, -12, rise) : mix(5, -8, fall), tk = hi ? mix(55, 30, rise) : mix(55, 28, fall)
    p[THL] = f.left ? th : tt; p[KNL] = f.left ? kn : tk; p[THR] = f.left ? tt : th; p[KNR] = f.left ? tk : kn
    if (air > 0) {
      const ap = hi ? mix(10, 32, rise) : mix(10, -6, fall), ao = hi ? mix(30, 18, rise) : mix(30, 42, fall), el = hi ? mix(45, 55, rise) : mix(45, 35, fall), armed = air * (1 - 0.6 * carry)
      p[LP] = mix(p[LP], ap + 6, air); p[LOUT] = mix(p[LOUT], ao, air); p[LEL] = mix(p[LEL], el, air); p[RP] = mix(p[RP], ap - 6, armed); p[ROUT] = mix(p[ROUT], ao, armed); p[REL] = mix(p[REL], el, armed)
      p[CLEAN] = mix(p[CLEAN], hi ? mix(4, -2, rise) : mix(4, 9, fall), air); p[CTWIST] *= 1 - air; p[PTWIST] *= 1 - air; p[HLEAN] = mix(p[HLEAN], 10 * fall, air)
      if (david) {
        const q = (f.left ? 1 : -1) * (1 - smooth(fall)) * air
        p[LP] -= 26 * q; p[RP] += 26 * q * (1 - carry); p[CTWIST] -= 11 * q; p[PTWIST] += 6 * q; p[f.left ? THL : THR] += 12 * (1 - fall); p[f.left ? KNR : KNL] += 23 * (1 - fall); p[CLEAN] += air * (7 * rise + 3 * fall)
      }
    }
    // the battle stance: the feet less so while he walks
    const feet = 1 - 0.6 * W
    if (G > 0) { A.set(p); guard(A); for (let c = 0; c < N; c++) p[c] = mix(p[c], A[c], lower(c) ? G * feet : G) }
    // the cut: hips first, the chest after them, then the arm
    let sway = 0; f.trail = false
    if (f.swing >= 0) {
      const now = SWINGS[f.kind], T = clamp(f.swing / CUT_T[f.kind], 0, 1), last = now.at.length - 1
      let k = 0; while (k < last - 1 && T >= now.at[k + 1]) k++
      const e = now.ease[k + 1]; let a = clamp((T - now.at[k]) / (now.at[k + 1] - now.at[k]), 0, 1)
      a = e === 1 ? a ** 1.8 : e === 2 ? 1 - (1 - a) ** 1.8 : e === 3 ? a : smooth(a)
      A.set(p); B.set(p); key(now.pose[k], A); key(now.pose[k + 1], B)
      // (David's hips begin the arc, his chest follows, then the arm)
      for (let c = 0; c < N; c++) f.shown[c] = mix(A[c], B[c], a + (!david ? 0 : c === SHIFT || c === PTWIST ? 0.72 : c === CTWIST || c === CLEAN ? 0.43 : c === HTWIST || c === LEL ? -0.36 : 0) * a * (1 - a))
      v1.set(A[BX], A[BX + 1], A[BX + 2]).normalize(); v2.set(B[BX], B[BX + 1], B[BX + 2]).normalize()
      const an = Math.acos(clamp(v1.dot(v2), -1, 1)); if (an < 0.02 || an > 3.1) v1.lerp(v2, a).normalize(); else v1.multiplyScalar(S((1 - a) * an) / S(an)).addScaledVector(v2, S(a * an) / S(an))
      f.shown[BX] = v1.x; f.shown[BX + 1] = v1.y; f.shown[BX + 2] = v1.z
      if (david && !up) {
        const hit = CUT_HIT[f.kind], load = smooth(T / 0.21) * (1 - smooth((T - 0.21) / (hit - 0.21))), drive = smooth((T - 0.25) / (hit - 0.25)) * (1 - smooth((T - hit) / 0.32)), s = f.shown
        s[SHIFT] += (4 * drive - 2 * load) * (1 - W); s[DROP] += 3 * load + 2 * drive; s[CLEAN] += 4 * drive - 2 * load; s[CTWIST] += (f.kind === 2 ? -1 : 1) * (6 * load - 5 * drive)
      }
      const into = smooth(f.swing / 0.07)
      if (f.carried) { for (let c = 0; c < N; c++) f.shown[c] = mix(f.carry[c], f.shown[c], into); sway = 1 } else sway = into
      for (let c = 0; c < N; c++) p[c] = mix(p[c], f.shown[c], lower(c) ? sway * feet : sway)
      f.trail = draw > 0.9 && T >= now.at[1] && T < now.at[last - 1]
    }
    { // the landing: knees, a bow of the chest, the arms down and out
      const c = f.crouch, free = 1 - 0.7 * Math.max(G, sway)
      if (david && !up && c > 0) { const st = clamp(-f.cv * 0.12, 0, 1); p[CLEAN] += 5 * st; p[HLEAN] += 4 * st; p[LP] += free * (21 * c - 8 * st); p[RP] += free * (21 * c - 8 * st) * (1 - carry); p[PSIDE] += (f.left ? 3 : -3) * c }
      p[DROP] += 15 * c; p[PLEAN] += 6 * c; p[CLEAN] += 15 * c; p[HLEAN] += 3 * c; p[LP] -= 12 * c * free; p[LOUT] += 10 * c * free; p[LEL] += 22 * c * free; p[RP] -= 12 * c * free; p[ROUT] += 10 * c * free; p[REL] += 22 * c * free
    }
    // drawing, the chest turns the sword's shoulder towards the hip
    if (this.sheath) { const go = smooth((draw - 0.42) / 0.48), re = Math.min(smooth((draw - 0.05) / 0.33), 1 - smooth((draw - 0.82) / 0.18)) * (1 - go); p[CTWIST] -= 24 * re; p[CLEAN] += 5 * re }

    // ---------------------------------------------------------------- the bones
    const q = this.q, w = this.w, rel = this.rel, I = this.id, vault = seated > 0 && seated < 1 ? S(Math.PI * seated) : 0
    for (const r of rel) r.identity()
    if (this.bow) rel[I.Bow].copy(this.bow.turned)
    if (seated > 0) {
      p[PTWIST] *= 1 - seated; p[PSIDE] *= 1 - seated; p[PLEAN] *= 1 - seated
      if (f.swing < 0 && draw < 0.5) {
        const reins = this.sheath ? seated * (1 - draw) : 0
        for (const c of [LP, RP]) p[c] = mix(p[c], mix(23, 39, reins), seated) + 33 * vault
        for (const c of [LEL, REL]) p[c] = mix(p[c], mix(46, 69, reins), seated)
        for (const c of [LIN, RIN]) p[c] = mix(p[c], 29, reins)
        for (const c of [LOUT, ROUT]) p[c] = mix(p[c], 3, reins)
        p[CTWIST] = mix(p[CTWIST], 0, seated) - 18 * side * vault; p[CSIDE] = mix(p[CSIDE], 0, seated) + 12 * side * vault; p[CLEAN] = mix(p[CLEAN], 8, seated) + 21 * vault
      }
    }
    // the spear: the shield braced before him, the shaft upright; a thrust levels it first, then the elbow goes out (VLKing.cpp, bSpear)
    let level = 0
    if (this.spear) {
      let drive = 0
      if (f.swing >= 0) { const T = f.swing / CUT_T[f.kind], hit = CUT_HIT[f.kind]; level = smooth(T / 0.29) * (1 - smooth((T - 0.66) / 0.34)); drive = smooth((T - 0.19) / (hit - 0.19)) * (1 - smooth((T - hit) / 0.38)) }
      p[CTWIST] = -8 * drive; p[CLEAN] = 6 * drive; p[CSIDE] = p[HTWIST] = p[HLEAN] = 0
      p[LP] = 3; p[LEL] = this.elbow[0] - 3; p[LIN] = p[LOUT] = 0
      p[RP] = 5 + 4 * W * sw - 14 * level + 84 * drive; p[RIN] = 0; p[ROUT] = 9 + 6 * seated; p[REL] = 90 - p[RP]
    }
    // a shot: his chest comes round until his bow arm's side is to the foe (VLArcherCombat.cpp Pose: ChestTwist, RaiseSeconds)
    // (the bow comes up in RaiseSeconds and goes down as fast; the hand is on the arrow in 0.8 of ReachSeconds and off it in 0.28 s)
    if (f.shot >= 0) { f.aimW = Math.min(1, f.shot / 0.24); f.handW = Math.min(1, f.shot / (this.reach * 0.8)) } else { f.aimW = Math.max(0, f.aimW - dt / 0.24); f.handW = Math.max(0, f.handW - dt / 0.28) }
    const aimW = this.bow ? smooth(f.aimW) : 0; if (aimW > 0) p[CTWIST] += this.bow!.side * 48 * aimW
    // a blow with the bow: wound back to the bow's side, swept across his front, and back to the carry (the Longbowman jabs straight out)
    let bashW = 0, bashYaw = 0, jab = 0
    if (this.bow && f.bash >= 0) {
      const U = clamp(f.bash / Math.max(f.bashT, 0.05), 0, 1), long = this.name === 'U_Longbowman'
      bashYaw = long ? 0 : this.bow.side * (U < 0.3 ? mix(0, -65, smooth(U / 0.3)) : mix(-65, 60, 1 - (1 - clamp((U - 0.3) / 0.3, 0, 1)) ** 2))
      bashW = Math.min(smooth(U / 0.2), 1 - smooth((U - 0.7) / 0.3)); jab = long ? clamp(1 - Math.abs(U - 0.45) * 3, 0, 1) : -1
      p[CTWIST] += bashYaw * 0.5 * bashW
    }
    const tilt = p[TILT] * air, drop = p[DROP] * (1 - air) * (1 - seated), shift = p[SHIFT] * (1 - air) * (1 - seated)
    const root = rot(this.figQ, -tilt, 0, 0), rx = shift - this.hip * S(tilt * D), rz = -drop + this.hip * (1 - C(tilt * D))        // (tipped about the hips)
    const pelvis = rot(rel[I.Body], -p[PLEAN], p[PTWIST], p[PSIDE]), chest = rot(rel[I.Chest], -p[CLEAN], p[CTWIST], p[CSIDE]), head = rot(rel[I.Head], -p[HLEAN], p[HTWIST], 0)
    head.premultiply(t3.copy(chest).invert()); chest.premultiply(t3.copy(pelvis).invert())
    rot(rel[I.ArmL], p[LP], p[LIN], p[LOUT]); rot(rel[I.ForeL], p[LEL] - this.elbow[0], 0, 0); rot(rel[I.ArmR], p[RP], -p[RIN], -p[ROUT]); if (torch > 0) { rel[I.ArmL].slerp(TORCH_ARM, torch); rel[I.ForeL].slerp(TORCH_FORE, torch) } rot(rel[I.ForeR], p[REL] - this.elbow[1], 0, 0)
    for (let s = 0; s < 2; s++) {
      const L = s ? I.LegR : I.LegL, K = s ? I.ShinR : I.ShinL, F = s ? FRX : FLX, o = s ? -1 : 1
      solveLeg(p[F] - shift, p[F + 1], p[F + 2] + drop - this.hip, this.thigh, this.shin)
      let roll = mix(leg.roll, 4 * o, air), pitch = mix(leg.pitch, p[s ? THR : THL], air), knee = mix(leg.knee, p[s ? KNR : KNL], air)
      // astride; getting there, the leg on the side he came from swings over the back
      if (seated > 0) { const over = side === o; roll = mix(roll, o * 52, seated) + o * vault * (over ? 47 : 10); pitch = mix(pitch, 40, seated) + vault * (over ? -42 : 32); knee = mix(knee, 57, seated) + vault * (over ? 22 : 45) }
      rel[L].setFromAxisAngle(AZ, roll * D).multiply(t1.setFromAxisAngle(AX, -pitch * D)); rel[K].setFromAxisAngle(AX, knee * D)
    }
    this.locks(f, u, dt, ahead * 100, right * 100, yaw, p[CTWIST] + p[HTWIST])
    if (this.spy) this.hood(f, u, dt, ahead * 100, right * 100, yaw)

    const solve = (b: number) => { const a = this.parent[b]; if (a < 0) { q[b].copy(root).multiply(rel[b]); w[b].copy(this.off[b]).applyQuaternion(root); w[b].z += rx / 100; w[b].y += rz / 100 } else { q[b].copy(q[a]).multiply(rel[b]); w[b].copy(this.off[b]).applyQuaternion(q[a]).add(w[a]) } }
    for (let b = 0; b < this.n; b++) if (b !== I.Sword) solve(b)
    this.cloak(f, u, dt, ahead * 100, right * 100, yaw, rx, p[CLEAN] + tilt, p[CTWIST])
    const B0 = this.bow
    if (B0) {
      // the bow is one with the fist: upright before his hip, leaning a little forward, its string towards his body
      const s = B0.side, right_ = s < 0, lean = (4 + 14 * clamp((f.speed - u.r.walk * 100) / Math.max(1, (u.r.run - u.r.walk) * 100), 0, 1)) * D, turn = 26 * D
      rel[B0.arm].copy(rot(t2, this.carryPitch + this.carrySwing * p[right_ ? RP : LP], 0, s * (this.carryOut + 0.3 * p[right_ ? ROUT : LOUT])))
      solve(B0.arm)
      this.hold(t2, at(S(lean), 0, C(lean), v1), at(-C(turn), s * S(turn), 0, v2)).multiply(B0.frame)
      rel[B0.fore].copy(q[B0.arm]).invert().multiply(t2); for (let b = B0.fore; b < this.n; b++) if (this.under(b, B0.fore)) solve(b)
      this.pull[0] = this.pull[1] = 1; f.arrow = false
      if (this.scaled) { this.sc.fill(1); this.scaled = false }
      if (bashW > 0) {
        // the bow held out like a staff, level, pointing where the swipe has got to
        const fq = this.figQ, ya = bashYaw * D, out = at(C(ya) * 0.97, S(ya) * 0.97, 0.24, v1).applyQuaternion(fq), down = at(0, 0, -1, v2).applyQuaternion(fq), chest = q[I.Chest]
        t3.copy(chest).multiply(rot(t2, jab >= 0 ? 30 + 58 * jab : 58, bashYaw * 0.45, s * 14)); q[B0.arm].slerp(t3, bashW); rel[B0.arm].copy(chest).invert().multiply(q[B0.arm])
        this.hold(t2, out, down).multiply(B0.frame); t3.copy(q[B0.fore]).slerp(t2, bashW); rel[B0.fore].copy(q[B0.arm]).invert().multiply(t3)
        for (let b = B0.arm; b < this.n; b++) if (b === B0.arm || this.under(b, B0.arm)) solve(b)
      }
      if (aimW > 0) {
        // ---- the shot (VLArcherCombat.cpp Pose): the bow raised upright in the line of the shot, its grip so far out that the string comes
        // back to the cheek; the other hand goes to the quiver, brings an arrow round to the string, draws it to the cheek and lets go
        // (the shot is raised by the aim's pitch: the bow stands in the plane of the shot, the head tips by 0.4 of it)
        const fq = this.figQ, P = f.pitch * D, aim = at(C(P), 0, S(P), SA).applyQuaternion(fq), up = at(0, 0, 1, SU).applyQuaternion(fq), chest = q[I.Chest], long = this.name === 'U_Longbowman'
        up.addScaledVector(aim, -up.dot(aim)).normalize()
        rel[I.Head].slerp(t2.copy(chest).invert().multiply(fq).multiply(rot(t3, f.pitch * 0.4, 0, 0)), aimW); for (let b = I.Head; b < this.n; b++) if (b === I.Head || this.under(b, I.Head)) solve(b)
        const cheek = at(0.06, s * 0.1, 0.065, SC).applyQuaternion(fq).add(w[I.Head])
        const foreAim = this.hold(SQ, up, v1.copy(aim).negate()).multiply(B0.frame), c0 = v1.copy(cheek).addScaledVector(up, -0.08).sub(v2.copy(this.off[I.Bow]).applyQuaternion(foreAim)).sub(w[B0.arm])
        const bb = c0.dot(aim), under = bb * bb - c0.lengthSq() + this.off[B0.fore].lengthSq(), elbow = c0.addScaledVector(aim, -bb + (under > 0 ? Math.sqrt(under) : 0)).normalize()
        t2.setFromUnitVectors(v2.copy(this.off[B0.fore]).normalize().applyQuaternion(chest), elbow).multiply(chest)
        q[B0.arm].slerp(t2, aimW); rel[B0.arm].copy(chest).invert().multiply(q[B0.arm]); t2.copy(q[B0.fore]).slerp(foreAim, aimW)
        // (the Spy's bow arm trembles while the string is held: two uneven shakes, up and across, coming on over a moment; HoldTremble)
        f.held = this.name === 'U_Spy' && f.shot > 2 * this.reach + 0.97 * f.shotDraw && f.shot < 2 * this.reach + f.shotDraw ? f.held + dt : 0
        if (f.held > 0) { const c = (f.clock += dt), k = 1.2 * D * smooth(f.held / 0.35) * aimW; t2.premultiply(t3.setFromAxisAngle(v1.copy(up), k * (S(c * 33 + 1.3) * 0.6 + S(c * 19 + 0.4) * 0.4))).premultiply(t3.setFromAxisAngle(v1.copy(up).cross(aim), k * (S(c * 41) * 0.62 + S(c * 27) * 0.38))) }
        rel[B0.fore].copy(q[B0.arm]).invert().multiply(t2)
        for (let b = B0.arm; b < this.n; b++) if (b === B0.arm || this.under(b, B0.arm)) solve(b)
        // the bow as it now stands: where the string rests, where the arrow lies, how far back the string can come
        const K = I.Bow, bq = q[K], shotWay = SS.copy(B0.back).applyQuaternion(bq).negate(), brace = SB.copy(B0.mid).addScaledVector(B0.along, 0.08).applyQuaternion(bq).add(w[K]), shelf = SH.copy(B0.along).multiplyScalar(0.08).applyQuaternion(bq).add(w[K])
        const len = clamp(v1.copy(brace).sub(cheek).dot(shotWay), 0.1, Math.max(0.75 * (long ? 1.2 : 1) - B0.mid.dot(B0.back) - 0.06, 0.11)), full = SF.copy(brace).addScaledVector(shotWay, -len)
        const T = f.shot, RS = this.reach, draw0 = 2 * RS, loose = draw0 + f.shotDraw, DA = B0.draw, DF = B0.drawFore, Q = I.Quiver
        const quiver = Q !== undefined ? v1.copy(this.quiver).multiplyScalar(this.mouth).applyQuaternion(q[Q]).add(w[Q]) : at(-0.3, 0, 0.08, v1).applyQuaternion(fq).add(w[DA]), goal = SG, pole = SP, pr = at(0.3, s * 0.8, 0.6, v3), pd = long ? at(-0.78, s * 0.76, -0.28, v4) : at(-0.5, s * 0.85, 0.05, v4)
        let held = false
        if (T < 0) { goal.copy(full); pole.copy(pd) }
        else if (T < RS) { goal.copy(quiver); pole.copy(pr) }
        else if (T < draw0) { const k = smooth((T - RS) / RS), round = v5.copy(quiver).add(brace).multiplyScalar(0.5).addScaledVector(at(0, 1, 0, v2).applyQuaternion(fq), s * 0.14).addScaledVector(up, 0.06); goal.copy(quiver).lerp(round, k).lerp(round.lerp(brace, k), k); pole.copy(pr).lerp(pd, k) }       // (round the head, not through it)
        else if (T < loose) { const P = clamp((T - draw0) / f.shotDraw, 0, 1); goal.copy(brace).lerp(full, this.staged ? mix(mix(0.45 * smooth(P / 0.2), 0.78, smooth((P - 0.65) / 0.12)), 1, smooth((P - 0.9) / 0.1)) : smooth(P)); pole.copy(pd); held = true }
        else { goal.copy(full).addScaledVector(shotWay, -0.04); pole.copy(pd) }                // (the hand comes off the string, back past the cheek)
        pole.applyQuaternion(fq)
        { // the arm that draws: its elbow out to the side the pole shows
          const U0 = this.off[DF], G0 = B0.grip, L1 = U0.length(), L2 = G0.length(), to = v1.copy(goal).sub(w[DA]), d = clamp(to.length(), Math.abs(L1 - L2) + 0.005, L1 + L2 - 0.005), dir = to.normalize()
          const ca = clamp((L1 * L1 + d * d - L2 * L2) / (2 * L1 * d), -1, 1), sa = Math.sqrt(Math.max(0, 1 - ca * ca)), sd = pole.addScaledVector(dir, -pole.dot(dir)).normalize()
          const el = v2.copy(dir).multiplyScalar(L1 * ca).addScaledVector(sd, L1 * sa), fist = v3.copy(dir).multiplyScalar(d).sub(el).normalize()
          const uq = t2.setFromUnitVectors(v4.copy(U0).normalize().applyQuaternion(chest), v5.copy(el).normalize()).multiply(chest), fq2 = t3.setFromUnitVectors(v4.copy(G0).normalize().applyQuaternion(uq), fist).multiply(uq)
          const H = smooth(f.handW)
          q[DA].slerp(uq, H); rel[DA].copy(chest).invert().multiply(q[DA]); fq2.copy(t1.copy(q[DF]).slerp(fq2, H)); rel[DF].copy(q[DA]).invert().multiply(fq2)
          for (let b = DA; b < this.n; b++) if (b === DA || this.under(b, DA)) solve(b)
        }
        const hand = v1.copy(B0.grip).applyQuaternion(q[DF]).add(w[DF])
        if (held) for (let i = 0; i < 2; i++) {
          // each half of the string turns about its limb's tip and stretches to the hand
          const b = i ? I.BowStringL : I.BowStringU, end = v2.copy(this.piv[b]).sub(this.piv[K]), now = v3.copy(hand).sub(w[K]).applyQuaternion(t2.copy(bq).invert()).sub(end), rest = v4.copy(B0.mid).sub(end), l0 = rest.length(), l1 = now.length()
          this.pullD[i].copy(rest.divideScalar(l0)); this.pull[i] = Math.max(0.05, l1 / l0); rel[b].setFromUnitVectors(rest, now.divideScalar(l1)); solve(b)
        }
        if (T >= RS && T < loose && I.Arrow !== undefined) {
          const way = v2.copy(shelf).sub(hand).normalize()
          if (T < draw0 && Q !== undefined) way.lerpVectors(v3.copy(this.quiver).applyQuaternion(q[Q]).negate(), way, smooth((T - RS) / (RS * 0.7))).normalize()
          q[I.Arrow].setFromUnitVectors(ARROW_WAY, way); w[I.Arrow].copy(hand).addScaledVector(way, long ? 0.3 : 0.25); f.arrow = true
        }
        // the chunky sleeves overstate a bent elbow: it is eased towards the line from shoulder to wrist, the two pieces made
        // smaller so that the joints stay closed, the fist and the bow where they were (VLArcherCombat.cpp Soften: 0.58 and 0.20)
        if (this.sleeves && f.handW > 0) {
          const blend = aimW * smooth(f.handW)
          this.soften(B0.arm, B0.fore, K, 0.58 * blend); this.soften(DA, DF, DF === I.ForeR ? I.HandR : I.HandL, 0.2 * blend)
        }
      }
    }
    if (this.spy) this.look(f, u, dt)
    if (this.weapon >= 0) { const K = this.weapon; this.wrist(f, dt, draw, level); solve(I.HandR); solve(K); v1.copy(this.blade).applyQuaternion(q[K]); f.mid.copy(w[K]).addScaledVector(v1, 0.29); f.tip.copy(w[K]).addScaledVector(v1, 0.69) }
    f.fresh = false
    const hide = f.arrow ? -1 : I.Arrow ?? -1, o0 = f.row * W0 * 4, SU_ = I.BowStringU ?? -2, SL_ = I.BowStringL ?? -2
    for (let b = 0; b < this.n; b++) {
      const o = o0 + b * 12, { x, y, z, w: s } = q[b], t = w[b], k = b === hide ? 0 : this.sc[b], xx = x * x, yy = y * y, zz = z * z, xy = x * y, xz = x * z, yz = y * z, wx = s * x, wy = s * y, wz = s * z
      data[o] = (1 - 2 * (yy + zz)) * k; data[o + 1] = 2 * (xy - wz) * k; data[o + 2] = 2 * (xz + wy) * k; data[o + 3] = t.x
      data[o + 4] = 2 * (xy + wz) * k; data[o + 5] = (1 - 2 * (xx + zz)) * k; data[o + 6] = 2 * (yz - wx) * k; data[o + 7] = t.y
      data[o + 8] = 2 * (xz - wy) * k; data[o + 9] = 2 * (yz + wx) * k; data[o + 10] = (1 - 2 * (xx + yy)) * k; data[o + 11] = t.z
      if (b === SU_ || b === SL_) {
        // (a drawn string is longer: stretched along itself)
        const i = b === SL_ ? 1 : 0, e = this.pull[i] - 1, d = this.pullD[i]
        if (e) for (let r = 0; r < 3; r++) { const p0 = o + r * 4, along = (data[p0] * d.x + data[p0 + 1] * d.y + data[p0 + 2] * d.z) * e; data[p0] += along * d.x; data[p0 + 1] += along * d.y; data[p0 + 2] += along * d.z }
      }
    }
  }
  /** the cloak, panel by panel (VLKing.cpp UpdateCape): each hangs from the one above and wants to lie where his pace streams it, his
   *  starts and stops throw it and a fall lifts it, with a ripple running down and across; a spring takes it there. It may not pass
   *  into his back, nor behind his legs, nor into the ground. Lengths in cm, angles in degrees; ahead, right: his way (cm/s) */
  private cloak(f: Fig, u: Unit, dt: number, ahead: number, right: number, yaw: number, shift: number, lean: number, twist: number) {
    const cols = this.cols, nc = cols.length; if (!nc) return
    const q = this.q, w = this.w, I = this.id, c0 = f.cape, mantle = this.spear, go = dt > 1e-5 && !f.fresh
    let turn = 0; if (go) { turn = yaw - f.cyaw; turn = Math.atan2(S(turn), C(turn)) / dt }          // (to his left, a second)
    f.cyaw = yaw
    if (go) {
      f.capeT += dt
      // (the rearmost knee or heel: a heel kicked up pushes the cloth out at once, it comes back in more slowly)
      let kb = 1000
      for (const K of [I.ShinL, I.ShinR]) { const kx = w[K].z * 100 - shift; v1.set(0, -this.shin / 100, -0.09).applyQuaternion(q[K]); kb = Math.min(kb, kx - 8, kx + v1.z * 100) }
      const lower = Math.min(-14, kb - 5); f.back = lower < f.back ? lower : Math.min(lower, f.back + 90 * dt)
    }
    const vz = u.on ? 0 : u.vz * 100, share = clamp(Math.hypot(ahead, right, vz) / (u.r.run * 100), 0, 1.2), T = f.capeT, L = f.loop
    // (baked into a clip the ripples must come round with it)
    const wq = (x: number) => (L ? (Math.max(1, Math.round((x * L) / TAU)) * TAU) / L : x), w9 = wq(9), w7 = wq(7), w1 = L && L < 3 ? 0 : wq(1.3)
    const va = go ? 1 - Math.exp(-dt * 18) : 0, aa = go ? 1 - Math.exp(-dt * 10) : 0, ct = C(twist * D), st = S(twist * D)
    for (let c = 0; c < nc; c++) {
      let above = twist
      const rows = cols[c].length
      for (let r = 0; r < rows; r++) {
        const b = cols[c][r], a = this.parent[b], o = (c * 4 + r) * 14, N = this.panel[c][r]
        w[b].copy(this.off[b]).applyQuaternion(q[a]).add(w[a])
        const hx = w[b].z * 100, hy = -w[b].x * 100, hz = w[b].y * 100
        if (go) {
          const deep = (r + 1) / rows
          // the hinge's way through the world: his own, its way within him, and what a turn gives it
          const Vx = ahead + (hx - c0[o]) / dt + turn * hy, Vy = right + (hy - c0[o + 1]) / dt - turn * hx, Vz = vz + (hz - c0[o + 2]) / dt
          const wx = c0[o + 3], wy = c0[o + 4]
          c0[o + 3] += (Vx - wx) * va; c0[o + 4] += (Vy - wy) * va; c0[o + 5] += (Vz - c0[o + 5]) * va
          c0[o + 6] += ((c0[o + 3] - wx) / dt - c0[o + 6]) * aa; c0[o + 7] += ((c0[o + 4] - wy) / dt - c0[o + 7]) * aa
          const Vf = c0[o + 3], Vr = c0[o + 4], Vu = c0[o + 5], Af = clamp(c0[o + 6], -3000, 3000), Ar = clamp(c0[o + 7], -3000, 3000)
          let wp = 0.04 * Vf * (0.55 + 0.45 * deep) + 0.007 * Af * deep + (Vu < 0 ? -0.03 * Vu : -0.012 * Vu) * deep + 4.5 * share * S(T * w9 - r * 1.1 + c * 0.9) * (0.4 + 0.6 * deep) + (w1 ? 1.2 * S(T * w1 + c * 0.7 - r * 0.5) * deep : 0)
          let wr = (0.035 * Vr + 0.004 * Ar) * deep + 0.4 * 4.5 * share * S(T * w7 - r * 0.9 + c * 1.7) * deep
          wp = 60 * Math.tanh(wp / 60); wr = clamp(wr, -25, 25)
          // (it is one cloth: drawn towards its neighbours)
          wp += 0.3 * (0.5 * ((c > 0 ? c0[o - 56 + 8] : c0[o + 8]) + (c + 1 < nc ? c0[o + 56 + 8] : c0[o + 8])) - c0[o + 8])
          if (mantle) { wp = lean + wp * 0.28; wr *= 0.33 }          // (the short mantle follows the chest)
          const k = mix(13, 8, deep)
          for (let left = Math.min(dt, 0.25); left > 0;) {
            const h = Math.min(left, 1 / 90); left -= h
            c0[o + 9] += (k * k * (wp - c0[o + 8]) - 0.84 * k * c0[o + 9]) * h; c0[o + 8] += c0[o + 9] * h
            c0[o + 11] += (k * k * (wr - c0[o + 10]) - 0.84 * k * c0[o + 11]) * h; c0[o + 10] += c0[o + 11] * h
          }
          let dy = above - c0[o + 12]; dy -= 360 * Math.round(dy / 360); c0[o + 12] += dy * (1 - Math.exp(-dt * mix(25.6, 16, deep)))
        } else if (f.fresh) { c0.fill(0, o + 3, o + 12); c0[o + 12] = above }
        {
          // (measured the way the chest faces: when he twists, the cloth's edges come round with his shoulders)
          const Hx = hx * ct + hy * st - shift, Hz = hz - 3, back = !mantle && r * 2 >= rows ? f.back : -17
          let least = Math.min(Math.asin(clamp((Hx - back) / N.len, -1, 1)) / D - N.slope, 50)
          if (Hz < N.len) least = Math.max(least, Math.acos(clamp(Hz / N.len, 0, 1)) / D - N.slope)
          least = Math.min(least, 85)
          if (c0[o + 8] < least) { c0[o + 8] = least; c0[o + 9] = Math.max(c0[o + 9], 0) }
          c0[o + 8] = Math.min(c0[o + 8], 88)
        }
        rot(q[b], 0, c0[o + 12], 0).multiply(rot(t3, 0, 0, c0[o + 10])).multiply(rot(t3, -c0[o + 8], 0, 0))
        c0[o] = hx; c0[o + 1] = hy; c0[o + 2] = hz; above = c0[o + 12]
      }
    }
  }
  /** her hair (VLKing.cpp UpdateHair): the breeze and her own way through it, in the head's frame; a turn pulls the ends sideways, a run lifts them back */
  private locks(f: Fig, u: Unit, dt: number, ahead: number, right: number, yaw: number, twist: number) {
    const H = this.hairs; if (!H.length) return
    const h = f.hair, face = yaw - twist * D, reset = f.fresh || dt <= 1e-5 || dt > 0.2
    let turn = 0; if (!reset) { turn = face - f.hyaw; turn = clamp(-Math.atan2(S(turn), C(turn)) / D / dt, -220, 220) }
    f.hyaw = face
    if (dt <= 1e-5 && !f.fresh) { for (let i = 0; i < H.length; i++) rot(this.rel[H[i]], -h[i * 4], 0, h[i * 4 + 1]); return }
    const T = f.capeT, L = f.loop, wq = (x: number) => (L ? (Math.round((x * L) / TAU) * TAU) / L : x), gust = 1 + 0.35 * S(T * wq(1.73)) + 0.17 * S(T * wq(3.41)), w7 = L ? Math.max(wq(7), TAU / L) : 7
    // (the island's breeze, VLAmbience: -90, 60 cm/s on the map)
    const cf = C(face), sf = S(face), tw = twist * D, wx = -90 * gust, wy = 60 * gust
    const fx = wx * cf + wy * sf - (ahead * C(tw) + right * S(tw)), fy = wx * sf - wy * cf - (right * C(tw) - ahead * S(tw)), fz = -(u.on ? 0 : u.vz * 100), strength = Math.min(Math.hypot(fx, fy, fz) / 300, 1)
    for (let i = 0; i < H.length; i++) {
      const tips = i === 1, ripple = strength * S(T * w7 - i * 1.9), weight = tips ? 0.54 : i === 0 ? 1 : i === 2 ? 0.74 : 0.48, o = i * 4
      const tx = weight * clamp(-0.054 * fx + 0.024 * fz + 2.8 * ripple, -1.5, 31), ty = weight * clamp(-0.056 * fy - 0.05 * turn + 3.8 * ripple, -13, 13), k = tips ? 9 : i === 0 ? 13 : 15
      if (reset) { h[o] = tx; h[o + 1] = ty; h[o + 2] = h[o + 3] = 0 }
      else for (let left = dt; left > 0;) { const e = Math.min(left, 1 / 90); left -= e; h[o + 2] += ((tx - h[o]) * k - h[o + 2] * 1.35) * (k * e); h[o + 3] += ((ty - h[o + 1]) * k - h[o + 3] * 1.35) * (k * e); h[o] += h[o + 2] * e; h[o + 1] += h[o + 3] * e }
      rot(this.rel[H[i]], -h[o], 0, h[o + 1])
    }
  }
  /** an elbow eased: `amount` of the way to the straight line from the upper arm's joint to `end`, which stays where and as it is */
  private soften(upper: number, fore: number, end: number, amount: number) {
    if (end === undefined || amount <= 0) return
    const w = this.w, q = this.q, A = w[upper], U = v1.copy(w[fore]).sub(A), V = v2.copy(w[end]).sub(w[fore]), l1 = U.length(), l2 = V.length(); if (l1 < 0.01 || l2 < 0.01) return
    const shift = v3.copy(w[end]).sub(A).multiplyScalar(l1 / (l1 + l2)).sub(U).multiplyScalar(amount), su = v4.copy(U).add(shift), sv = v5.copy(V).sub(shift)
    this.sc[upper] = su.length() / l1; this.sc[fore] = sv.length() / l2; this.scaled = true
    q[upper].premultiply(t2.setFromUnitVectors(U.normalize(), t3v.copy(su).normalize())); q[fore].premultiply(t2.setFromUnitVectors(V.normalize(), t3v.copy(sv).normalize()))
    w[fore].copy(A).add(su)
  }
  private under(b: number, a: number) { while (b >= 0) { if (b === a) return true; b = this.parent[b] } return false }

  /** the sword is one with the fist: the forearm turns as far as it takes, the wrist bends as far as a wrist bends */
  private wrist(f: Fig, dt: number, draw: number, level: number) {
    // (the spear's grip turns in the palm from upright to level: a sword's wrist would tip its long butt through the ground)
    if (this.spear) { this.rel[this.id.HandR].copy(this.q[this.id.ForeR]).invert().multiply(this.figQ).multiply(rot(t2, -90 * level, 0, 0)); return }
    const I = this.id, axis = v5.copy(this.off[I.HandR]).normalize(), want = at(p[BX], p[BX + 1], p[BX + 2], v1).normalize().applyQuaternion(this.q[I.Chest]).applyQuaternion(t1.copy(this.q[I.ForeR]).invert())
    if (this.sheath && draw <= 0 && f.swing < 0) t2.identity()          // (the empty fist rests in the forearm's frame)
    else {
      const b0 = v2.copy(this.blade).addScaledVector(axis, -this.blade.dot(axis)).normalize(), b1 = v3.copy(want).addScaledVector(axis, -want.dot(axis)); if (b1.lengthSq() < 1e-4) b1.copy(b0); else b1.normalize()
      const turn = Math.atan2(v4.crossVectors(b0, b1).dot(axis), b0.dot(b1)), bend = clamp(Math.asin(clamp(want.dot(axis), -1, 1)), -25 * D, 50 * D)
      t2.setFromAxisAngle(axis, turn); t3.setFromUnitVectors(b1, v4.copy(b1).multiplyScalar(C(bend)).addScaledVector(axis, S(bend)).normalize()); t2.premultiply(t3)
    }
    if (f.fresh) f.wrist.copy(t2); else f.wrist.slerp(t2, 1 - Math.exp(-dt * 28))
    this.rel[I.HandR].copy(f.wrist)
  }

  // ---------------------------------------------------------------- the Spy
  /** standing with nothing to do he looks through his glass for a while, lowers it, looks again; in a player's hand while the button is held */
  private look(f: Fig, u: Unit, dt: number) {
    const still = !u.ctrl && f.speed < 5 && !u.on && u.swing < 0 && u.order.t === 'idle' && !u.target
    f.still = still ? f.still + dt : 0
    f.raise = clamp(f.raise + ((u.ctrl ? u.ctrl.look : still && f.still > 2.5 && (f.still - 2.5) % 9.6 < 6) ? 1 : -1) * dt * 4.5, 0, 1)
    const h = smooth(f.raise); if (h <= 0) return
    // the tube along the head's line of sight, its eyepiece just before the right eye, the elbow down and out
    const I = this.id, q = this.q, w = this.w, hq = q[I.Head], aim = AIM.set(0, 0, 1).applyQuaternion(hq), grip = GRIP.copy(at(16.25, 7.5, 20, v1)).multiplyScalar(0.01).applyQuaternion(hq).add(w[I.Head]).addScaledVector(aim, 0.1575)
    const level = LEVEL.setFromUnitVectors(GLASS, aim), Lu = this.off[I.ForeR].length(), Lf = this.off[I.HandR].length(), gripOff = v2.copy(this.piv[I.Spyglass]).sub(this.piv[I.HandR])
    const sh = w[I.ArmR]; let roll = Math.PI
    for (let i = 0; i < 3; i++) {
      HAND.setFromAxisAngle(aim, roll).multiply(level)
      const wrist = WRIST.copy(gripOff).applyQuaternion(HAND).negate().add(grip), dir = v3.copy(wrist).sub(sh), d = clamp(dir.length(), Math.abs(Lu - Lf) + 0.02, Lu + Lf - 0.003); dir.normalize()
      const pole = at(-0.2, 0.75, -1, v4); pole.addScaledVector(dir, -pole.dot(dir)).normalize()
      const c = (d * d + Lu * Lu - Lf * Lf) / (2 * d * Lu); ELBOW.copy(sh).addScaledVector(dir, c * Lu).addScaledVector(pole, Math.sqrt(Math.max(0, 1 - c * c)) * Lu)
      // the fist turns about the tube until its wrist faces the elbow
      const have = v1.copy(this.off[I.HandR]).negate().applyQuaternion(level); have.addScaledVector(aim, -have.dot(aim)).normalize()
      const need = v4.copy(ELBOW).sub(wrist); need.addScaledVector(aim, -need.dot(aim)).normalize()
      roll = Math.atan2(v5.crossVectors(have, need).dot(aim), have.dot(need))
    }
    const bone = (b: number, rest: V, dir: V) => { t2.setFromUnitVectors(v5.copy(rest).applyQuaternion(q[I.Chest]).normalize(), v1.copy(dir).normalize()).multiply(q[I.Chest]); q[b].slerp(t2, h) }
    bone(I.ArmR, this.off[I.ForeR], v4.copy(ELBOW).sub(sh)); w[I.ForeR].copy(this.off[I.ForeR]).applyQuaternion(q[I.ArmR]).add(sh)
    bone(I.ForeR, this.off[I.HandR], v4.copy(WRIST).sub(ELBOW)); w[I.HandR].copy(this.off[I.HandR]).applyQuaternion(q[I.ForeR]).add(w[I.ForeR])
    q[I.HandR].slerp(HAND, h); q[I.Spyglass].copy(q[I.HandR]); w[I.Spyglass].copy(this.off[I.Spyglass]).applyQuaternion(q[I.HandR]).add(w[I.HandR])
  }
  /** the loose tail of his hood: streamed back by his pace, thrown by a start or a stop, lifted in a fall */
  private hood(f: Fig, u: Unit, dt: number, ahead: number, right: number, yaw: number) {
    const h = f.hood, T = f.idle, I = this.id
    if (dt > 0 && !f.fresh) {
      const vz = u.on ? 0 : u.vz * 100; let turn = yaw - f.yaw; turn = Math.atan2(S(turn), C(turn))
      f.ax += (clamp((ahead - f.pv) / dt, -6000, 6000) - f.ax) * (1 - Math.exp(-dt * 10))
      const flutter = 2.5 + 6 * clamp(Math.hypot(ahead, right) / (u.r.run * 100), 0, 1.2)
      for (let i = 0; i < 2; i++) {
        const deep = i ? 1 : 0.6, want = 62 * Math.tanh(Math.max(0, deep * (0.04 * Math.max(ahead, 0) + 0.006 * clamp(f.ax, -3000, 3000) + (vz < 0 ? -0.03 * vz : 0) + flutter * (0.5 + 0.5 * S(T * (i ? 7.1 : 5.3) - i * 1.3) * S(T * 1.7 + i)))) / 62), k = 9 * (i ? 0.8 : 1)
        for (let left = Math.min(dt, 0.1); left > 0;) { const s = Math.min(left, 1 / 90); left -= s; h[2 + i] += (k * k * (want - h[i]) - 0.9 * k * h[2 + i]) * s; h[i] += h[2 + i] * s }
        const least = i ? -6 : 0; if (h[i] < least) { h[i] = least; h[2 + i] = Math.max(0, h[2 + i]) } h[i] = Math.min(h[i], 80)
      }
      // (a turn throws it to the side, as far as it has lifted clear of the head)
      const want = clamp(0.03 * right + 0.035 * (turn / D) / dt + 0.6 * flutter * S(T * 4.1), -22, 22)
      for (let left = Math.min(dt, 0.1); left > 0;) { const s = Math.min(left, 1 / 90); left -= s; h[5] += (81 * (want - h[4]) - 8.1 * h[5]) * s; h[4] += h[5] * s }
      h[4] = clamp(h[4], -22, 22) * clamp(h[0] / 12 + 0.25, 0, 1)
    }
    f.pv = ahead; f.yaw = yaw
    if (I.HoodA !== undefined) rot(this.rel[I.HoodA], -h[0], 0, h[4]); if (I.HoodB !== undefined) rot(this.rel[I.HoodB], -h[1], 0, h[4] * 0.6)
  }
}
/** the left arm with a torch in the fist (rig.ts has the same) */
const TORCH_ARM = new THREE.Quaternion().setFromEuler(new THREE.Euler(-0.63, 0, 0.35)), TORCH_FORE = new THREE.Quaternion().setFromEuler(new THREE.Euler(-0.91, 0, 0))
const t3v = new THREE.Vector3()
const AIM = new THREE.Vector3(), GRIP = new THREE.Vector3(), WRIST = new THREE.Vector3(), ELBOW = new THREE.Vector3(), LEVEL = new THREE.Quaternion(), HAND = new THREE.Quaternion()
