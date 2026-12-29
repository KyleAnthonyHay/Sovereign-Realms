// The troops on the field: one draw a kind and level of detail, posed on the graphics card.
import { ME } from '../core/me.ts'
import { houses } from './seen.ts'
import * as THREE from 'three'
import { RULES, TROOPS } from '../core/rules.ts'
import { drawOf, hopOf, type World, type Unit, type Building } from '../sim/world.ts'
import { BLOCKS, Batch, UNPACK, type Models } from './models.ts'
import { AIM_DOWN, AIM_UP, BREAK, CLIPS, DRAWS, FIST, FRAMES, bakeRig, carries, sheathes, type Clip } from './rig.ts'
import type { Lamps } from './lamps.ts'
import { material } from './shade.ts'
import { CUT_HIT, CUT_T, Rig, paceOf, strideOf, type Fig } from './figure.ts'
import { FALL, IDLE_LOOP } from './figbake.ts'
import { GOLD, GOLD_FAR, UNITS, goldOf } from './gold.ts'
import type { Steps } from './steps.ts'
import { Trail } from './trail.ts'
import { CUTS, arrowSpeed, looseOf } from '../sim/hands.ts'
import { LINE } from '../sim/line.ts'
import { EMBERS, TOWER, bucketAt, crankTurn, crewAt, towerArm, towerLoaded, towerRow } from './towerengine.ts'

export const UNIT_VS = UNPACK + /* glsl */ `
attribute vec4 iA; attribute vec4 iB; attribute vec4 iC;
uniform highp sampler2D uPose; uniform vec3 uPivot[PIV];
#ifdef LIVE
// (rows from 1000 on are posed anew each picture: figure.ts)
uniform highp sampler2D uLive;
#define POSE(x, f) (f >= 1000 ? texelFetch(uLive, ivec2(x, f - 1000), 0) : texelFetch(uPose, ivec2(x, f), 0))
#else
#define POSE(x, f) texelFetch(uPose, ivec2(x, f), 0)
#endif
varying vec3 wP, wN, oP, oN; varying vec4 vT; varying vec4 vC;
mat4x3 frame(int b, int f){ vec4 a = POSE(b * 3, f), c = POSE(b * 3 + 1, f), d = POSE(b * 3 + 2, f); return mat4x3(a.x, c.x, d.x, a.y, c.y, d.y, a.z, c.z, d.z, a.w, c.w, d.w); }
#ifdef ARM
int held(int f){ return f >= 1000 ? f : f + TORCH; }
#endif
#ifdef MIXED
// each of the two rows may have another mixed in, so many rows off (iD: rows off and its share, for the one row and for the other):
// a walk's steps grown out of a stand or lengthened into a run, a shot raised or lowered (the original poses each of these anew)
attribute vec4 iD;
mat4x3 rowAt(int b, int f, vec2 o){ mat4x3 m = frame(b, f); if (o.y > 0. && f < 1000) m = m * (1. - o.y) + frame(b, f + int(o.x)) * o.y; return m; }
#define ROW0(b, f) rowAt(b, f, iD.xy)
#define ROW1(b, f) rowAt(b, f, iD.zw)
#else
#define ROW0(b, f) frame(b, f)
#define ROW1(b, f) frame(b, f)
#endif
void main(){
  vec3 p = vPos(), n = vNor(); int b = vBone();
  oP = p + uPivot[b]; oN = n; vec3 t = vTint(); vT = vec4(t * t, vSlot()); vC = iC;
  mat4x3 m = ROW0(b, int(iB.x)) * (1. - iB.z) + ROW1(b, int(iB.y)) * iB.z;
  #ifdef LEGA
  // shooting on his way: the legs walk theirs, whatever the bow points at (iC.w: row, share of the next, turn)
  if (iC.w > .5 && (b == LEGA || b == LEGA + 1 || b == LEGB || b == LEGB + 1)) {
    int q = int(iC.w), r = q >> 14, r1 = (r / FRAMES) * FRAMES + (r - (r / FRAMES) * FRAMES + 1) % FRAMES; float h = float((q >> 8) & 63) / 64., A = (float(q & 255) - 128.) / 40., ca = cos(A), sa = sin(A);
    m = frame(b, r) * (1. - h) + frame(b, r1) * h;
    m = mat3(ca, 0., -sa, 0., 1., 0., sa, 0., ca) * m;
  }
  #endif
  #ifdef ARM
  // the left arm goes up with the torch
  float up = fract(iC.y) * 2.;
  if (up > 0. && (b == ARM || b == FORE)) m = m * (1. - up) + (ROW0(b, held(int(iB.x))) * (1. - iB.z) + ROW1(b, held(int(iB.y))) * iB.z) * up;
  #endif
  #ifdef SWORD
  // the sword from the scabbard into the hand (the fraction says how far from drawn), carried by the hips
  float un = fract(iB.x) / .998;
  if (un > .001 && (b == SWORD || b == ARMR || b == FORER || b == HANDR)) {
    float d = 1. - un, w = 1. - smoothstep(.82, 1., d); if (b != SWORD) w = min(w, smoothstep(.05, .38, d));
    float at = d * float(DRAWS - 1), i = floor(at); int r = DRAW + int(i);
    mat4x3 D = frame(b, r) * (1. - at + i) + frame(b, min(r + 1, DRAW + DRAWS - 1)) * (at - i), H = ROW0(0, int(iB.x)) * (1. - iB.z) + ROW1(0, int(iB.y)) * iB.z;
    m = m * (1. - w) + H * mat4(vec4(D[0], 0.), vec4(D[1], 0.), vec4(D[2], 0.), vec4(D[3], 1.)) * w;
  }
  #endif
  p = m * vec4(p, 1.); n = mat3(m[0], m[1], m[2]) * n;
  // in the saddle he leans with his mount, about his hips
  if (iB.w > .5) { float P = floor(iB.w / 4096.), A = (P - 2048.) / 652., B = (iB.w - P * 4096. - 2048.) / 652., ca = cos(A), sa = sin(A), cb = cos(B), sb = sin(B); mat3 R = mat3(1., 0., 0., 0., ca, -sa, 0., sa, ca) * mat3(cb, sb, 0., -sb, cb, 0., 0., 0., 1.); p = R * (p - vec3(0., .68, 0.)) + vec3(0., .68, 0.); n = R * n; }
  float c = cos(iA.w), s = sin(iA.w); p *= iC.x;
  // A short recoil about the feet, leaving the simulation and foot position alone.
  p.z -= min(2., max(0., p.y)) * iC.z * .095;
  wP = vec3(p.x * c + p.z * s, p.y, -p.x * s + p.z * c) + iA.xyz;
  wN = vec3(n.x * c + n.z * s, n.y, -n.x * s + n.z * c);
  #ifdef GOLD
  wP += normalize(cameraPosition - wP) * .3;
  #endif
  gl_Position = projectionMatrix * viewMatrix * vec4(wP, 1.);
}`
// iC: scale, team, flash, fade into the ground
export const UNIT_FS = BLOCKS + /* glsl */ `
varying vec3 wP, wN, oP, oN; varying vec4 vT; varying vec4 vC;
void main(){
  vec3 n = normalize(wN); float slot = floor(vT.w + .5);
  vec3 tex = texture(uBlocks, vec3(faceUv(oP * 2., oN), slot)).rgb, tint = vT.rgb;
    if (vC.y > .5 && tint.g > tint.r * 1.25 && tint.g > tint.b * 1.15) tint = vec3(tint.g * 2.1 + .02, tint.r * .5, tint.b * .55);
  vec3 c = mix(vec3(1.), tex, .75) * tint * 1.22; { float lu = dot(c, vec3(.3, .59, .11)); c = mix(vec3(lu), c, .88); }
  float ao = .66 + .34 * smoothstep(0., 1.1, oP.y);
  vec3 L = lightOn(n, wP, ao);
  // the rim: warm on the sun's side, blue on the other
  vec3 v = normalize(cameraPosition - wP);
  float rim = pow(1. - max(dot(n, v), 0.), 2.6), side = dot(n, normalize(vec3(uSun.x, .25, uSun.z)));
  c = c * L + rim * (.05 + c) * mix(uRimB, uRimA, smoothstep(-.4, .5, side)) * .85;
  // (struck: a white layer over the whole figure, .92 at its height, the original's HitFlashStrength)
  c = mix(c, vec3(1.), vC.z * .92);
  gl_FragColor = finish(c, wP);
}`

const RIGS_MORE = ['U_CatTower']
const KEYS = { king: 'U_KingB', jonathan: 'U_Jonathan', swordsman: 'U_Swordsman', spearman: 'U_Spearman', archer: 'U_Archer', longbowman: 'U_Longbowman', builder: 'U_Builder', spy: 'U_Spy', catapult: 'U_Catapult' } as const
const RIGS: string[] = [...Object.values(KEYS), ...RIGS_MORE]
const CLIP_ID: Record<Clip, number> = { idle: 0, walk: 1, run: 2, attack: 3, work: 4, dead: 5, ride: 6, rideAttack: 7, pray: 8, attack2: 9, attack3: 10, stand: 11, bash: 12, aimU1: 13, aimU2: 14, aimD1: 15, aimD2: 16 }
const AIM_ROWS = [[CLIP_ID.attack, CLIP_ID.aimU1, CLIP_ID.aimU2], [CLIP_ID.attack, CLIP_ID.aimD1, CLIP_ID.aimD2]], BOWMEN = new Set<string>(['U_Archer', 'U_Longbowman', 'U_Jonathan', 'U_Spy'])
const CUT_CLIP: Clip[] = ['attack', 'attack2', 'attack3'], CUTTERS = new Set<string>(['king', 'swordsman', 'spearman', 'builder'])
const BK: [number, number, number] = [0, 0, 0]
const wrap = (a: number) => Math.atan2(Math.sin(a), Math.cos(a))
/** where in the walk's loop a foot comes down, and on which side: two pairs of steps a loop, the left first (the clip begins a twelfth of a pair in; down when cos(phase + 0.3) turns negative) */
const FALLS = [[0.06, 0.11], [0.31, -0.11], [0.56, 0.11], [0.81, -0.11]]
/** a pair of steps at a walk, m */
const pairOf = (name: string, walk: number) => (strideOf(name) / 100) * paceOf(name, walk)
interface Look { clip: number; t: number; f: number; from: number; mix: number; on: number; ax: number; ay: number; az: number; lx: number; ly: number; lz: number; up: number
  /** the torch: 0 at the belt .. 1 held up; seconds until it is thought of; how the flame leans, and where it was */
  torch: number; wait: number; out: boolean; fx: number; fz: number; tx: number; tz: number; tw: number; leg: number
  /** the sword: 0 in its scabbard .. 1 drawn; when it was last wanted */
  draw: number; armed: number
  /** a blow that struck him holds him for a moment: seconds he is behind; into or out of the saddle: how far (s), of how long, from where, and on which side */
  owed: number; dur: number; ayaw: number; side: number; sx: number; sy: number; sz: number; syaw: number
  /** posed live (figure.ts); the AI's cuts: which, and when it began */
  fig: Fig | null; of: Live | null; cut: number; was: number; began: number
  /** when he last cut (the stance is held a while after); the seconds this change of movement takes */
  swung: number; mt: number
  /** his gait: 0 standing .. 1 walking .. 2 running (VLKing.cpp Animate); the rows mixed in and their share, now and where he came from; degrees his shot is raised */
  gait: number; o: number; ow: number; fo: number; fw: number; pitch: number }
/** the white of one who is struck: full for the first 40 % of its time, then eased away (VLKing.cpp, HitFlashHold) */
export const flashOf = (t: number) => { if (t < 0.4) return 1; if (t >= 1) return 0; const s = (t - 0.4) / 0.6; return 1 - s * s * (3 - 2 * s) }
/** seconds from the ground into the saddle, and down from it */
const UPON = 0.54, OFF = 0.44
const ease = (a: number, b: number, x: number) => { x = Math.min(1, Math.max(0, (x - a) / (b - a))); return x * x * (3 - 2 * x) }
/** rows for those posed live, a kind; more than these take the baked clips */
const ROWS = 24
interface Live { rig: Rig; data: Float32Array; tex: THREE.DataTexture; width: number; free: number[]; chest: number; used: boolean }
export const HIP = 0.68

/** the floors the archers stand on, over the building's foot */
const CORNER = 5.6, LOOKOUT = 10.5

export class Troops {
  private stand = { id: 0, team: 0, kind: 'archer' } as Unit
  /** the Catapult Towers' engines: the way each faced a tick ago and now, and where its man is (the engine's frame) */
  private engines = new Map<number, { pf: number; face: number; tick: number; a: number; l: number; yaw: number }>()
  private posts = new Map<number, { cool: number; shot: number }>()
  private models: Models
  private view = new Map<string, Batch>()
  private cast = new Map<string, Batch>()
  private mats = new Map<string, { main: THREE.ShaderMaterial; depth: THREE.ShaderMaterial }>()
  private looks = new Map<number, Look>()
  private scene: THREE.Scene
  private shadow: THREE.Scene
  private sp = new THREE.Sphere(new THREE.Vector3(), 2)
  private live = new Set<number>()
  detail = 1
  /** what a ship's heave adds under a rider's feet */
  lift: (u: Unit) => number = () => 0
  /** the saddle of a mount: where a rider's hips go, over its feet, and its tilt */
  seat: (mount: number) => { x: number; y: number; z: number; pitch: number; roll: number } | null = () => null
  /** through the hero's eyes: his own side is not drawn this near to them (map axes, metres) */
  clear: { x: number; y: number; r: number } | null = null
  private cleared = new Set<number>()
  lamps: Lamps | null = null
  private figs = new Map<string, Live>()
  private gold = new Map<string, Batch>(); private golds = new Map<string, THREE.ShaderMaterial>()
  steps: Steps | null = null
  private trails = new Map<number, Trail>(); private tip = new THREE.Vector3(); private mid = new THREE.Vector3()
  /** 1 by day .. 0 at night */
  light = 1
  private arms = new Map<string, { data: Float32Array; width: number; fore: number }>()
  tris = 0
  hasCasters = false
  constructor(models: Models, scene: THREE.Scene, shadow: THREE.Scene) {
    this.models = models; this.scene = scene; this.shadow = shadow
    for (const n of RIGS) {
      const m = models.index[n], piv = m.bones!.map((b) => new THREE.Vector3(...b.pivot)), kind = (Object.keys(KEYS) as (keyof typeof KEYS)[]).find((q) => KEYS[q] === n), rig = bakeRig(n, m, kind && kind !== 'catapult' ? { walk: TROOPS[kind].walk, run: TROOPS[kind].run, draw: drawOf(kind), scale: kind === 'king' || kind === 'jonathan' ? 1.12 : 1 } : undefined), bone = (k: string) => m.bones!.findIndex((b) => b.name === k)
      if (carries(n)) this.arms.set(n, { data: rig.image.data as Float32Array, width: rig.image.width, fore: bone('ForeL') })
      let live: Live | null = null
      if (n === 'U_KingB' || n === 'U_Jonathan' || n === 'U_Spy') {
        const width = piv.length * 3, data = new Float32Array(width * ROWS * 4), tex = new THREE.DataTexture(data, width, ROWS, THREE.RGBAFormat, THREE.FloatType); tex.magFilter = tex.minFilter = THREE.NearestFilter; tex.needsUpdate = true
        this.figs.set(n, (live = { rig: new Rig(n, m), data, tex, width, free: Array.from({ length: ROWS }, (_, i) => ROWS - 1 - i), chest: bone('Chest'), used: false }))
      }
      const uniforms = { uStep: { value: m.step }, uPose: { value: rig }, uPivot: { value: piv }, ...(live ? { uLive: { value: live.tex } } : {}) }, defines = { PIV: piv.length, FRAMES, MIXED: 1, LEGA: bone('LegL'), LEGB: bone('LegR'), ...(live ? { LIVE: 1 } : {}), ...(carries(n) ? { ARM: bone('ArmL'), FORE: bone('ForeL'), TORCH: FRAMES * CLIPS.length } : {}), ...(sheathes(n) ? { SWORD: bone('Sword'), ARMR: bone('ArmR'), FORER: bone('ForeR'), HANDR: bone('HandR'), DRAW: FRAMES * CLIPS.length * 2, DRAWS } : {}) }
      this.mats.set(n, material(UNIT_VS, UNIT_FS, { uniforms, defines, side: THREE.DoubleSide })); this.golds.set(n, goldOf(UNIT_VS, uniforms, defines))
    }
    // (every batch made now, so that the first battle does not stop to build them)
    for (const n of RIGS) for (let l = 2; l < 4; l++) { this.batch(this.view, n, l, false); this.batch(this.cast, n, l, true); if (l === 3 && n !== 'U_CatTower') this.golden(n, l) }
  }
  private batch(set: Map<string, Batch>, n: string, l: number, depth: boolean) {
    const k = n + l
    let b = set.get(k)
    if (!b) { const m = this.mats.get(n)!; b = new Batch(this.models.geometry(n, l), depth ? m.depth : m.main, true, true); set.set(k, b); if (!depth) b.mesh.renderOrder = UNITS; (depth ? this.shadow : this.scene).add(b.mesh) }
    return b
  }
  private golden(n: string, l: number) {
    const k = n + l; let b = this.gold.get(k)
    if (!b) { b = new Batch(this.models.geometry(n, l), this.golds.get(n)!, true, true); b.mesh.renderOrder = GOLD; this.gold.set(k, b); this.scene.add(b.mesh) }
    return b
  }

  private clipOf(u: Unit, now: number, late = 0): [Clip, number] {
    const swing = u.swing < 0 ? -1 : Math.max(0, u.swing - late)
    if (u.dead && !u.rider?.quiet) return ['dead', Math.min(1, (now - u.dead) / (u.kind === 'catapult' ? BREAK : FALL))]
    if (u.kind === 'catapult') {
      if (swing >= 0) return ['attack', Math.min(1, swing / 1.35)]
      if (u.cool > 0) return ['work', Math.min(1, 1 - u.cool / 4.8)]
      const v = Math.hypot(u.vx, u.vy); return v > 0.2 ? ['walk', -v / (Math.PI * 2 * 0.42)] : ['idle', -0.3]
    }
    if (swing >= 0 && u.bow) { const DRAW = drawOf(u.kind), on = u.on ? 'rideAttack' : 'attack'; return u.bow === 5 ? ['bash', Math.min(1, swing / (u.kind === 'longbowman' ? 0.65 : 0.42))] : [on, swing < DRAW || !u.struck ? Math.min(1, swing / DRAW) * 0.64 : 0.64 + 0.36 * Math.min(1, (swing - DRAW) / looseOf(u.kind))] }
    if (swing >= 0) { const every = u.ctrl ? (u.r.ranged ? u.r.hitAt + 0.3 : 0.62) : u.r.hitAt + 0.4, hit = u.ctrl ? (u.r.ranged ? u.r.hitAt * 0.7 : 0.28) : u.r.hitAt, at = u.r.ranged ? 0.64 : 0.52; return [u.on ? 'rideAttack' : 'attack', swing < hit ? (swing / hit) * at : at + ((swing - hit) / Math.max(0.05, every - hit)) * (1 - at)] }
    if (u.on) return ['ride', -1 / IDLE_LOOP]
    if (u.praying) return ['pray', -0.25]
    if (u.working) return ['work', -1]            // (the hammer's three blows take a second)
    const v = Math.hypot(u.vx, u.vy)
    if (v < 0.35) return ['idle', -1 / IDLE_LOOP]
    // (a pair of steps is the figure's own stride, 1.8 m for most, and up to 35 % longer at a run: VLKing.cpp Animate)
    const stride = pairOf((KEYS as Record<string, string>)[u.kind] ?? '', u.r.walk) * (1 + 0.35 * Math.min(1, Math.max(0, (v - u.r.walk) / Math.max(0.01, u.r.run - u.r.walk))))
    return [v > (u.r.walk + u.r.run) * 0.5 ? 'run' : 'walk', -v / (2 * stride)]
  }

  /** degrees a shot from there to there is raised: the arrow's own arc as the battle flies it (VLArcherCombat.cpp: SolveArc, -40 .. 50) */
  private raised(x0: number, y0: number, z0: number, x: number, y: number, z: number, speed: number) {
    const d = Math.hypot(x - x0, y - y0), T = Math.max(0.05, d / speed), arc = Math.min(0.025 * d, 1.225 * T * T)
    return d < 0.3 ? 0 : Math.min(50, Math.max(-40, (Math.atan2(z - z0 + 4 * arc, d) * 180) / Math.PI))
  }
  /** what he aims at, as far as it is known here: the point under his crosshair, his mark, the ground he is told to shoot at */
  private pitchOf(w: World, u: Unit) {
    const c = u.ctrl
    if (c) {
      const z0 = u.z + u.jump + (u.on ? 1.9 : 1.4), a = c.aim, x = a ? a[0] : u.x + Math.cos(c.yaw) * c.far, y = a ? a[1] : u.y + Math.sin(c.yaw) * c.far
      return this.raised(u.x, u.y, z0, x, y, a ? a[2] : Math.max(0, w.map.stand(x, y)) + 1, arrowSpeed(u.kind))
    }
    const z0 = u.z + LINE.bow + (u.on ? 0.5 : 0), v = u.r.arrow ?? RULES.arrow, id = u.target || (u.order.t === 'attack' ? u.order.id : 0), t = id ? w.unit(id) : null
    if (t) return this.raised(u.x, u.y, z0, t.x, t.y, t.z + t.jump + 1, v)
    const b = id ? w.building(id) : u.aimAt?.on ? w.building(u.aimAt.on) : null
    if (b) return this.raised(u.x, u.y, z0, b.cx, b.cy, b.z + 1.5, v)
    if (u.aimAt) return this.raised(u.x, u.y, z0, u.aimAt.x, u.aimAt.y, Math.max(0, w.map.stand(u.aimAt.x, u.aimAt.y)), v)
    return 0
  }
  /** through the hero's eyes his own torch or lantern is not seen, but it shines (VLKingFirstPerson.cpp: FPLight, FPFill): how far it burns, which it is, and where it is held */
  readonly held = { burn: 0, lantern: false, at: new THREE.Vector3(), seed: 0 }
  private eyesId = 0; private eyesCam: THREE.Camera | null = null
  /** the mark of one who has no battle of his own (the archers on the towers): degrees his shot is raised, or null */
  private aimP: number | null = null

  /** his light in the dark: a torch from the belt into the left fist, or for the bowmen a lantern at the hip */
  private fire(l: Look, u: Unit, name: string, x: number, y: number, z: number, yaw: number, scale: number, f: number, clip: Clip, id: number, dt: number, unseen: boolean, riding: boolean) {
    const back = u.kind === 'spy', lantern = back || u.kind === 'archer' || u.kind === 'longbowman' || u.kind === 'jonathan', arm = this.arms.get(name)
    if ((!lantern && !arm) || u.kind === 'catapult') return
    // (each has his own dusk and his own moment, so that an army does not light up as one)
    const seed = ((id * 0.61803) % 1 + 1) % 1, at = 0.3 + 0.12 * seed, want = !u.dead && clip !== 'pray' && this.light < (l.out ? at + 0.22 : at)
    if (want !== l.out) { l.wait -= dt; if (l.wait <= 0 || u.dead || clip === 'pray') { l.out = want; l.wait = 0.4 + 3 * ((seed * 7.3) % 1) } }
    l.torch = Math.min(1, Math.max(0, l.torch + (l.out ? dt : -dt) / (u.dead ? 0.3 : 1.2)))
    if (l.torch <= 0 && !lantern) return
    const s = Math.sin(yaw), c = Math.cos(yaw), L = this.lamps!
    // (ahead, to the left, up) in his own frame -> the field
    const put = (a: number, b: number, h: number) => [x + (a * c - b * s) * scale, z + h * scale, -(y + (a * s + b * c) * scale)] as const
    if (lantern) {
      if (u.dead || (this.light > 0.75 && !l.torch)) return
      if (back) {
        // (the lantern hangs on his back and is modelled there: only its light is wanted)
        const V = this.figs.get(name)!, on = f >= 1000, B = on ? V.data : (this.mats.get(name)!.main.uniforms.uPose.value as THREE.DataTexture).image.data as Float32Array, q = ((on ? f - 1000 : f) * V.width + V.chest * 3) * 4, ox = -0.5375, oy = 0.075, oz = -0.3875
        const [X, Y, Z] = put(B[q + 8] * ox + B[q + 9] * oy + B[q + 10] * oz + B[q + 11], B[q] * ox + B[q + 1] * oy + B[q + 2] * oz + B[q + 3], B[q + 4] * ox + B[q + 5] * oy + B[q + 6] * oz + B[q + 7])
        if (l.torch > 0) { L.light(X, Y, Z, 0.42 * l.torch, 6.2, seed); if (!unseen) L.glow(X, Y, Z, 0.5, 0.26 * l.torch) }
        return
      }
      const go = Math.hypot(u.vx, u.vy), [X, Y, Z] = put(0.1, 0.21, riding ? 0.86 : 0.72)
      // (his own, through his eyes: from where it hangs at his left hip, a wider and softer pool: 1.8 times the reach, TorchEyesReach)
      if (u.id === this.eyesId) { const H = this.held; H.burn = l.torch; H.lantern = true; H.seed = seed; H.at.set(X, Y, Z); if (l.torch > 0) L.light(X, Y, Z, 0.34 * l.torch, 7.5 * 1.8, seed); return }
      if (unseen) { if (l.torch > 0) L.light(X, Y, Z, 0.34 * l.torch, 7.5, seed) } else L.lantern(X, Y, Z, yaw + Math.PI / 2, 0.16 * Math.min(1, go / 3) * Math.sin(l.f * 0.52), l.torch, seed)
      return
    }
    const e = l.torch * l.torch * (3 - 2 * l.torch), A = arm!, now = f >= 1000, o = ((now ? f - 1000 : f + FRAMES * CLIPS.length) * A.width + A.fore * 3) * 4, d = now ? this.figs.get(name)!.data : A.data, [px, py, pz] = FIST
    const mx = d[o] * px + d[o + 1] * py + d[o + 2] * pz + d[o + 3], my = d[o + 4] * px + d[o + 5] * py + d[o + 6] * pz + d[o + 7], mz = d[o + 8] * px + d[o + 9] * py + d[o + 10] * pz + d[o + 11]
    const [X, Y, Z] = put(mz * e, 0.36 + (mx - 0.36) * e, 0.66 + (my - 0.66) * e)
    // the flame leans away from the way it is carried
    if (dt > 0) { const q = Math.min(1, dt * 6), vx = Math.max(-6, Math.min(6, (X - l.tx) / dt)), vz = Math.max(-6, Math.min(6, (Z - l.tz) / dt)); l.fx += (-vx * 0.085 - l.fx) * q; l.fz += (-vz * 0.085 - l.fz) * q }
    l.tx = X; l.tz = Z
    const burn = Math.min(1, Math.max(0, (l.torch - 0.55) / 0.35))
    // (through his own eyes the torch is in his left hand, out of view: its light from there, 30 cm ahead of the eyes, 45 to their left and 5 below)
    if (u.id === this.eyesId && this.eyesCam) { const H = this.held; H.burn = burn; H.lantern = false; H.seed = seed; H.at.set(-0.45, -0.05, -0.3).applyMatrix4(this.eyesCam.matrixWorld); if (burn) L.light(H.at.x, H.at.y, H.at.z, burn, 11 * 1.8, seed); return }
    if (unseen) { if (burn) L.light(X, Y + 0.6, Z, burn, 11, seed) } else L.torch(X, Y, Z, yaw + Math.PI / 2, e, burn, l.fx, l.fz, seed)
  }

  update(world: World, k: number, dt: number, cam: THREE.PerspectiveCamera, fr: THREE.Frustum, hidden: number, effDetail = this.detail, shadowFr?: THREE.Frustum) {
    const now = world.time - (1 - k) * 0.05, sp = this.sp, cp = cam.position
    for (const b of this.view.values()) b.clear()
    for (const b of this.cast.values()) b.clear()
    for (const b of this.gold.values()) b.clear()
    this.tris = 0; this.hasCasters = false; this.eyesId = hidden; this.eyesCam = cam; this.held.burn = 0
    const live = this.live; live.clear()
    let big = 0      // (a figure larger than its kind: the Catapult Tower's man)
    const put = (u: Unit, name: string, x: number, y: number, z: number, yaw: number, fade: number, flash: number, id: number, clipOverride?: [Clip, number], unseen = false, tilt = 0, seated = 0) => {
      sp.center.set(x, z + 1, -y)
      const vis = !unseen && fr.intersectsSphere(sp)
      const inShadow = !fade && (shadowFr ? shadowFr.intersectsSphere(sp) : cp.distanceTo(sp.center) < 150)
      // (a torch's light reaches on to the screen before its bearer does)
      let near = false
      if (!vis && !unseen && this.light < 0.7 && !u.dead) { sp.radius = 13; near = fr.intersectsSphere(sp); sp.radius = 2 }
      if (!vis && !inShadow && !near && !unseen) return
      live.add(id)
      let l = this.looks.get(id)
      if (l && dt > 0) l.owed = now - u.hurtAt < 0.07 && !u.dead ? l.owed + dt : Math.max(0, l.owed - 0.5 * dt)
      const late = l ? l.owed : 0, step = dt <= 0 ? 0 : !late ? dt : now - u.hurtAt < 0.07 ? 0 : 1.5 * dt
      let [clip, rate] = clipOverride ?? this.clipOf(u, now, late)
      const fresh = !l
      if (!l) this.looks.set(id, (l = { clip: -1, t: ((u.id * 37) % 100) / 100, f: 0, from: 0, mix: 1, on: 0, ax: x, ay: y, az: z, lx: x, ly: y, lz: z, up: 9, torch: 0, wait: 0, out: false, fx: 0, fz: 0, tx: x, tz: -y, draw: 0, armed: -99, owed: 0, dur: UPON, ayaw: yaw, side: 1, sx: x, sy: y, sz: z, syaw: yaw, fig: null, of: null, cut: 2, was: -1, began: -99, tw: 0, leg: -1, swung: -99, mt: 0.14, gait: 0, o: 0, ow: 0, fo: 0, fw: 0, pitch: 0 }))
      // the heroes and the Spy are posed joint by joint, but for what they do with both hands or lying down
      const F = this.figs.get(name), free = F && !u.dead && clip !== 'pray' && clip !== 'work' && (l?.fig || F.free.length)
      // those who share the clips cut as the heroes do: the side slash, the diagonal cut, the rising cut, one after the other while the
      // fight lasts, each landing when the blow does; the battle stance is held a second after the last (VLKing.cpp: Attack, GuardSeconds)
      if (!free && !clipOverride && CUTTERS.has(u.kind) && !u.dead) {
        if ((clip === 'attack' || clip === 'rideAttack') && u.swing >= 0) {
          const h = u.ctrl ? u.hand : undefined, s = Math.max(0, u.swing - late)
          if (l.was < 0 || u.swing < l.was) { l.cut = now - l.began < 2.6 ? (l.cut + 1) % 3 : 0; l.began = now }
          if (h) l.cut = h.cut
          const k = clip === 'rideAttack' ? 0 : u.kind === 'builder' && l.cut === 2 ? 3 : l.cut, at = CUT_T[k] * CUT_HIT[k], cut = h ? s : s < u.r.hitAt ? (s / u.r.hitAt) * at : at + s - u.r.hitAt
          rate = Math.min(1, cut / CUT_T[k]); if (clip === 'attack') clip = CUT_CLIP[l.cut]
          l.swung = now
        } else if (clip === 'idle' && now - l.swung < 1) { clip = CUT_CLIP[l.cut]; rate = 1 }
      }
      // the gait: his steps grow with his pace up to a walk and lengthen into a run, and take a moment to change (VLKing.cpp Animate: Gait, 9 a second)
      const moving = !free && (clip === 'walk' || clip === 'run') && name !== 'U_Catapult', bowman = BOWMEN.has(name)
      let gait = 0
      if (moving) {
        if (clipOverride) gait = clip === 'run' ? 2 : 1
        else { const v = Math.hypot(u.vx, u.vy), wk = u.r.walk; gait = (1 + Math.min(1, Math.max(0, (v - wk) / Math.max(0.01, u.r.run - wk)))) * Math.min(1, v / (wk * 0.8)) }
        clip = 'walk'
      }
      l.gait = fresh ? gait : l.gait + (gait - l.gait) * Math.min(1, dt * 9)
      if (moving && !clipOverride) rate = -Math.hypot(u.vx, u.vy) / (2 * pairOf(name, u.r.walk) * (1 + 0.35 * Math.min(1, Math.max(0, l.gait - 1))))
      // a bowman's shot is raised to reach its mark (VLArcherCombat.cpp AimPitch: there in a tenth of a second, level again a little more slowly)
      if (bowman) {
        const aims = !u.dead && (this.aimP !== null || (u.swing >= 0 && u.bow !== 5 && u !== this.stand)), want = !aims ? 0 : this.aimP ?? this.pitchOf(world, u)
        l.pitch = fresh ? want : l.pitch + (want - l.pitch) * Math.min(1, dt * (aims ? 10 : 6)); if (Math.abs(l.pitch) < 0.01 && !aims) l.pitch = 0
      }
      const ci = free ? 99 : CLIP_ID[clip]
      if (fresh) l.clip = ci
      // a bowman shooting as he walks: his trunk turns to the foe, his legs go on
      const v = u.dead || tilt || !u.r?.ranged || u.r.siege ? 0 : Math.hypot(u.vx, u.vy), shoots = u.swing >= 0 && v > 0.35 && clip === 'attack', want = shoots && !u.ctrl ? wrap(u.aimYaw - u.yaw) : 0
      l.tw += Math.max(-9 * dt, Math.min(9 * dt, want - l.tw)); yaw += l.tw
      let legs = 0
      if (l.leg >= 0 && l.clip !== ci && !shoots && (clip === 'walk' || clip === 'run')) { l.from = l.f; l.fo = l.o; l.fw = l.ow; l.mix = 0; l.t = l.leg; l.clip = ci }
      if (!free && (shoots || (Math.abs(l.tw) > 0.03 && v > 0.35))) {
        let to = wrap(Math.atan2(u.vy, u.vx) - yaw), way = 1; if (Math.abs(to) > 1.8) { to = wrap(to + Math.PI); way = -1 }
        l.leg = ((((l.leg < 0 ? (l.clip === 1 || l.clip === 2 ? l.t : 0) : l.leg) + (way * dt * v) / (2 * pairOf(name, u.r.walk))) % 1) + 1) % 1
        const at = l.leg * FRAMES, i = Math.min(FRAMES - 1, Math.floor(at)); legs = (((CLIP_ID.walk * FRAMES + i) * 64 + Math.floor((at - i) * 63.9)) * 256) + Math.round(128 + to * 40)
      } else l.leg = -1
      // (the stance is let down more slowly than it is taken up: 0.4 s against 0.14)
      if (l.clip !== ci) { l.mt = (l.clip === 3 || l.clip >= 9) && l.clip !== 99 && rate < 0 ? 0.4 : 0.14; l.from = l.f; l.fo = l.o; l.fw = l.ow; l.mix = 0; if (rate >= 0) l.t = 0; l.clip = ci }
      l.mix = Math.min(1, l.mix + dt / l.mt)
      const t0 = l.t; if (rate >= 0) l.t = rate; else l.t = (l.t - rate * step) % 1
      // the rows mixed in: the stand or the run into the walk; the next pitch into the shot
      let cr = ci, off = 0, ow = 0
      if (moving) { const g = l.gait; if (g < 1) { off = (CLIP_ID.stand - CLIP_ID.walk) * FRAMES; ow = 1 - g } else { off = (CLIP_ID.run - CLIP_ID.walk) * FRAMES; ow = Math.min(1, g - 1) } }
      else if (bowman && !free && clip === 'attack' && l.pitch) {
        const P = Math.abs(l.pitch), ids = AIM_ROWS[l.pitch > 0 ? 0 : 1], at = l.pitch > 0 ? AIM_UP : AIM_DOWN, n = P >= Math.abs(at[1]) ? 1 : 0
        cr = ids[n]; off = (ids[n + 1] - ids[n]) * FRAMES; ow = Math.min(1, (P - Math.abs(at[n])) / (Math.abs(at[n + 1]) - Math.abs(at[n])))
      }
      const ff = rate >= 0 ? l.t * (FRAMES - 1) : l.t * FRAMES, i = Math.floor(ff), a = cr * FRAMES + (i % FRAMES), b = cr * FRAMES + (rate >= 0 ? Math.min(FRAMES - 1, i + 1) : (i + 1) % FRAMES)
      l.f = ff - i > 0.5 ? b : a
      const scale = big || (u.kind === 'king' || u.kind === 'jonathan' ? 1.12 : 1), S = this.steps
      if (free) {
        if (!l.fig) { l.fig = F!.rig.make(F!.free.pop()!); l.of = F! }
        const g = l.fig, h = u.ctrl ? u.hand : undefined
        l.f = 1000 + g.row
        // which cut, and how far: his own hand's, or for the others one after the other, each landing when the blow does
        let cut = -1
        if (F!.rig.sword && u.swing >= 0) {
          const s = Math.max(0, u.swing - (1 - k) * 0.05 - late)
          if (h) { l.cut = h.cut; cut = s } else {
            if (l.was < 0 || u.swing < l.was) { l.cut = now - l.began < 2.6 ? (l.cut + 1) % 3 : 0; l.began = now }
            const c = CUTS[l.cut], at = c.T * c.hit; cut = s < u.r.hitAt ? (s / u.r.hitAt) * at : at + s - u.r.hitAt
          }
          if (cut >= CUTS[l.cut].T) cut = -1
        }
        l.was = u.swing
        const e = l.torch * l.torch * (3 - 2 * l.torch), draw = h ? h.drawn : l.draw
        // his shot and his blow with the bow, by the same clocks as the clips are drawn with
        if (bowman) {
          const all = drawOf(u.kind); g.shotDraw = all - 2 * F!.rig.reach; g.pitch = l.pitch
          g.shot = rate >= 0 && (clip === 'attack' || clip === 'rideAttack') ? (rate <= 0.64 ? (rate / 0.64) * all * 0.999 : all + ((rate - 0.64) / 0.36) * 0.24) : -1
          g.bash = clip === 'bash' ? rate * 0.42 : -1
        }
        F!.rig.pose(g, u, F!.data, F!.width, step, yaw, u.vx, u.vy, cut, l.cut, draw, seated, l.side, scale, this.arms.has(name) ? e : 0); F!.used = true
        if (S && step > 0) {
          const s = Math.sin(yaw), c = Math.cos(yaw), r = Math.min(1, Math.max(0, g.gait - 1))
          if (g.landed > 0) S.add(u, x, y, z, 1, g.landed)
          else if (g.plant) { const o = 0.11 * (g.plant & 1 ? 1 : -1); S.add(u, x - o * s, y + o * c, z, r) }
          if (g.skid) S.add(u, x, y, z, 1, 0, true)
        }
        if (F!.rig.sword && (g.trail || this.trails.has(u.id))) {
          let T = this.trails.get(u.id); if (!T) this.trails.set(u.id, (T = new Trail(this.scene)))
          const s = Math.sin(yaw), c = Math.cos(yaw), put = (v: THREE.Vector3, p: THREE.Vector3) => v.set(x + (p.z * c - p.x * s) * scale, z + p.y * scale, -(y + (p.z * s + p.x * c) * scale))
          T.sweep(dt, put(this.tip, g.tip), put(this.mid, g.mid), g.trail && !unseen)
        }
      } else {
        l.was = u.swing
        if (S && step > 0 && (clip === 'walk' || clip === 'run') && u.kind !== 'catapult' && u !== this.stand) for (const [at, o] of FALLS) if (t0 < at ? l.t >= at || l.t < t0 : l.t < t0 && l.t >= at) S.add(u, x - o * Math.sin(yaw), y + o * Math.cos(yaw), z, l.gait > 1.5 ? 1 : 0)
      }
      const f0 = l.mix < 1 ? l.from : free ? l.f : a, f1 = l.mix < 1 || free ? l.f : b, w = l.mix < 1 ? l.mix : free ? 0 : ff - i
      if (free) off = ow = 0
      const o0 = l.mix < 1 ? l.fo : off, w0 = l.mix < 1 ? l.fw : ow; l.o = off; l.ow = ow
      if (this.lamps) this.fire(l, u, name, x, y, z, yaw, scale, f1, clip, id, dt, unseen, tilt !== 0)
      const raise = this.arms.has(name) ? Math.min(0.499, l.torch * l.torch * (3 - 2 * l.torch) * 0.5) : 0
      // the king draws for a fight and puts the sword away a while after it; a blow does not wait for a slow hand
      let un = 0
      if (sheathes(name)) {
        if (u.swing >= 0 || (u.target && !u.ctrl)) l.armed = now
        const out = !!u.dead || u.swing >= 0 || (clip !== 'pray' && now - l.armed < 5)
        l.draw = Math.min(1, Math.max(0, l.draw + (out ? dt / (u.swing >= 0 ? 0.14 : 0.5) : -dt / 0.5))); if (u.ctrl && u.hand && !u.dead) l.draw = u.hand.drawn; un = (1 - l.draw) * 0.998
      }
      const write = (q: Batch) => { const o = q.add(x, z - fade * 1.3, -y, yaw + Math.PI / 2, f0 + un, f1, w, tilt), c = q.c!; c[o] = scale; c[o + 1] = (u.team === ME.team ? 0 : 1) + raise; c[o + 2] = flash; c[o + 3] = legs; const d = q.d!; d[o] = o0; d[o + 1] = w0; d[o + 2] = off; d[o + 3] = ow }
      if (vis) {
        const d = cp.distanceTo(sp.center)
        const lod = this.models.level(name, d / effDetail)
        const q = this.batch(this.view, name, lod, false); write(q); this.tris += q.geo.index!.count / 3
        if (u.team === ME.team && !u.dead && u !== this.stand && !u.rider && !this.clear && d < GOLD_FAR) write(this.golden(name, d < 40 ? 2 : 3))
      }
      if (inShadow) { write(this.batch(this.cast, name, this.detail > 1 && cp.distanceTo(sp.center) < 45 ? 2 : 3, true)); this.hasCasters = true }
    }
    for (const u of world.units) {
      if (u.team !== ME.team && !u.dead && !world.sees(ME.team, u)) continue
      if (u.dead && u.team !== ME.team && !world.sight[ME.team][world.seeCell(u.x, u.y)]) continue
      if (u.dead && u.kind !== 'catapult' && now - u.dead >= 2.4) continue
      let x = u.px + (u.x - u.px) * k, y = u.py + (u.y - u.py) * k, z = u.pz + (u.z - u.pz) * k + hopOf(u, k) + (u.rider ? this.lift(u) : 0)
      let dy = u.yaw - u.pyaw; if (dy > Math.PI) dy -= 2 * Math.PI; if (dy < -Math.PI) dy += 2 * Math.PI
      const yaw = u.pyaw + dy * k
      // into the saddle and out of it he swings over in an arc; seated, his hips are where the saddle is
      let tilt = 0
      let turned = yaw, seated = u.on ? 1 : 0
      const seat = u.on ? this.seat(u.on) : null, l = this.looks.get(u.id)
      if (seat) { const c = Math.cos(yaw), s = Math.sin(yaw), big = u.r.hero ? 1.12 : 1; x += seat.x * c + seat.y * s; y += seat.x * s - seat.y * c; z += seat.z - HIP * big }
      if (l && !u.dead) {
        // up: the hips rise, then cross the flank, the leg on the far side over the back; down the same way backwards
        if (l.on !== u.on) {
          l.dur = u.on ? UPON : OFF; l.on = u.on; const gx = u.on ? l.lx : x, gy = u.on ? l.ly : y, hx = u.on ? x : l.lx, hy = u.on ? y : l.ly, far = Math.hypot(gx - hx, gy - hy)
          l.up = far > 0.45 && far < 3.45 ? 0 : 9
          if (u.on) { l.ax = l.lx; l.ay = l.ly; l.az = l.lz; l.ayaw = l.syaw; l.side = (gx - hx) * Math.sin(yaw) - (gy - hy) * Math.cos(yaw) < 0 ? -1 : 1 } else { l.sx = l.lx; l.sy = l.ly; l.sz = l.lz }
        }
        if (l.up < l.dur) {
          l.up += dt; const t = Math.min(1, l.up / l.dur), p = u.on ? t : 1 - t, across = ease(0.2, 0.94, p), up = ease(0.07, 0.67, p); seated = ease(0.12, 0.94, p)
          const [gx, gy, gz, hx, hy, hz] = u.on ? [l.ax, l.ay, l.az, x, y, z] : [x, y, z, l.sx, l.sy, l.sz], from = u.on ? l.ayaw : yaw, to = u.on ? yaw : l.ayaw
          x = gx + (hx - gx) * across; y = gy + (hy - gy) * across; z = gz + (hz - gz) * up + 0.25 * Math.sin(Math.PI * seated) - 0.07 * Math.sin(Math.PI * Math.min(1, p / 0.18))
          turned = from + Math.atan2(Math.sin(to - from), Math.cos(to - from)) * seated
        }
        if (l.up >= l.dur) l.ayaw = yaw
        l.lx = x; l.ly = y; l.lz = z; l.syaw = turned
      }
      if (seat) tilt = (Math.round(2048 + seat.pitch * seated * 652) & 4095) * 4096 + (Math.round(2048 + seat.roll * seated * 652) & 4095)
      // (he lies a moment, goes into the ground at 0.6 m/s for the last 0.8 s, and is gone after 2.4 s: VLKing.cpp TickDeath, CorpseSeconds)
      const fade = !u.dead ? 0 : u.kind === 'catapult' ? Math.max(0, (now - u.dead - 2.4) / 0.6) : (Math.max(0, now - u.dead - 1.6) * 0.6) / 1.3, flash = u.dead ? 0 : flashOf((now - u.hurtAt) / 0.16)
      let unseen = u.id === hidden
      if (!unseen && this.clear && u.team === ME.team && !u.dead) { const c = this.clear; unseen = Math.hypot(x - c.x, y - c.y) < c.r + (this.cleared.has(u.id) ? 0.3 : 0); if (unseen) this.cleared.add(u.id); else this.cleared.delete(u.id) }
      if (u.kind === 'horse' || u.kind === 'lion') continue
      put(u, KEYS[u.kind], x, y, z, turned, Math.min(1, fade), flash, u.id, undefined, unseen, tilt, seated)
      if (u.kind === 'catapult' && !u.dead) {
        // its one man (as the original's): he hauls the lever and winds the arm down at the crank, walks round behind, lifts and lays the stone
        const v = Math.hypot(u.vx, u.vy), f = u.cool > 0 ? 1 - u.cool / u.r.every : 1, c = Math.cos(yaw), s = Math.sin(yaw)
        let bx = -2.05, by = 0, turn = 0, go: [Clip, number] = ['idle', -1 / IDLE_LOOP]
        if (v > 0.2) go = ['walk', -v / 3.6]
        else if (u.cool > 0 && u.swing < 0) {
          if (f < 0.55) { bx = -1.35; by = 1.25; turn = -1.2; go = ['work', -1.1] }
          else if (f < 0.75) { const k = (f - 0.55) / 0.2; bx = -1.35 - 0.7 * k; by = 1.25 * (1 - k); turn = -2.08; go = ['walk', -0.9] }
          else go = ['work', -1.1]
        }
        { const X = x + bx * c - by * s, Y = y + bx * s + by * c; put(u, 'U_Builder', X, Y, world.map.stand(X, Y), yaw + turn, 0, flash, u.id + 1e6, go) }
      }
    }
    // the archers on the castle's corner towers and on the watch tower's lookout
    for (const b of houses(world)) {
      if (!b.done || !(b.corners.length || b.guards.length) || !b.known[ME.team] || (b.team !== ME.team && !world.spots1(ME.team, b.cx, b.cy))) continue
      const man = (i: number, x: number, y: number, z: number, yaw: number, cool: number, every: number) => {
        const id = 4e6 + b.id * 8 + i, g = this.stand; g.team = b.team; g.id = id
        let t = this.posts.get(id); if (!t) this.posts.set(id, (t = { cool, shot: -9 }))
        if (cool > t.cool + 1) t.shot = now
        t.cool = cool
        const since = now - t.shot, mark = b.target ? world.unit(b.target) : null
        // (he shoots down from his floor: the shot is lowered to his mark)
        this.aimP = mark && (since < 0.5 || cool < 0.75) ? this.raised(x, y, z + LINE.bow, mark.x, mark.y, mark.z + mark.jump + 1, TROOPS.archer.arrow) : null
        put(g, 'U_Archer', x, y, z, yaw, 0, 0, id, since < 0.5 ? ['attack', 0.64 + 0.72 * since] : cool < 0.75 && since < every + 0.4 ? ['attack', 0.64 * (1 - Math.max(0, cool) / 0.75)] : ['idle', -0.3])
        this.aimP = null
      }
      b.corners.forEach((c, i) => { if (world.cornerUp(b, i)) { const p = world.cornerAt(b, i); man(i, p.x, p.y, b.z + CORNER, c.yaw, b.cool, 2.4) } })
      b.guards.forEach((c, i) => { const p = world.guardAt(b, i); man(4 + i, p.x, p.y, b.z + LOOKOUT, c.yaw, c.cool, TROOPS.archer.every) })
    }
    // the Catapult Towers' engines on their decks, each with its one man (towerengine.ts); one that falls breaks up
    const engine = (b: Building, dead: number) => {
      const T = TOWER, clear = dead < 0 && (b.team === ME.team || world.spots1(ME.team, b.cx, b.cy)), id = 5e6 + b.id, z = b.z + T.deck - (dead > 0.6 ? Math.min(T.deck - 1, 4.9 * (dead - 0.6) * (dead - 0.6)) : 0)
      let e = this.engines.get(b.id); if (!e) this.engines.set(b.id, (e = { pf: b.face, face: b.face, tick: world.tick, a: T.stand[0][0], l: T.stand[0][1], yaw: 0 }))
      if (e.tick !== world.tick) { e.pf = e.face; e.face = b.face; e.tick = world.tick }
      const face = e.pf + wrap(e.face - e.pf) * k, c = Math.cos(face), s = Math.sin(face), since = clear ? T.reload - b.cool + k * 0.05 : 99, wind = clear ? b.wind : 0, reloads = since < T.reload && wind <= 0
      sp.center.set(b.x, z + 1.5, -b.y); sp.radius = 5
      const vis = fr.intersectsSphere(sp), dark = shadowFr ? shadowFr.intersectsSphere(sp) : cp.distanceTo(sp.center) < 150, d = cp.distanceTo(sp.center); sp.radius = 2
      if (!vis && !dark) return
      const r = towerRow(wind, since, dead), f0 = r[0], f1 = r[1], w = r[2], team = b.team === ME.team ? 0 : 1
      const write = (q: Batch) => { const o = q.add(b.x, z, -b.y, face + Math.PI / 2, f0, f1, w, 0), cc = q.c!; cc[o] = 1; cc[o + 1] = team; cc[o + 2] = 0; cc[o + 3] = 0; q.d!.fill(0, o, o + 4) }
      if (vis) { const q = this.batch(this.view, 'U_CatTower', this.models.level('U_CatTower', d / effDetail), false); write(q); this.tris += q.geo.index!.count / 3 }
      if (dark) { write(this.batch(this.cast, 'U_CatTower', this.detail > 1 && d < 45 ? 2 : 3, true)); this.hasCasters = true }
      // his station: at the crank, round to the cradle for a boulder, with it to the bucket, back to the crank (he turns with the engine)
      const [at, busy] = dead >= 0 ? [0, false] : wind > 0 ? [0, true] : reloads ? crewAt(since / T.reload) : [0, false], [ta, tl] = T.stand[at], da = ta - e.a, dl = tl - e.l, off = Math.hypot(da, dl), step = dead >= 0 ? 0 : T.walk * dt
      const walks = off > 0.01 && dead < 0, arm = towerArm(wind, since)
      // (both hands on the crank while it turns, and while the engine waits on a mark; at the lever for the last of the wind-up)
      const cranks = dead < 0 && at === 0 && (wind > 0 ? wind / T.windUp < T.pullFrom - 0.04 : busy || (!reloads && b.aim != null))
      // the boulder burns in the bucket from the moment it lies there (TendFire): its coals, its flame, its light on the deck
      if (dead < 0 && this.lamps && d < 170 && towerLoaded(wind, since)) {
        const L = this.lamps, [fa, fl, fu] = bucketAt(arm, BK), bx = b.x + fa * c - fl * s, by = b.y + fa * s + fl * c, sd = (b.id * 0.37) % 1
        if (d < 60) for (const [ex, ey, eu, es] of EMBERS) L.glow(bx + ey * c - ex * s, z + fu + eu - 0.38, -(by + ey * s + ex * c), es * 3, 0.7 + 0.3 * Math.sin(now * 3.1 + ex * 40 + ey * 23))
        L.fire(bx, z + fu + 0.3, -by, 1.5, sd); L.light(bx, z + fu + 0.7, -by, 1.1 * (0.15 + 0.85 * (1 - this.light)), 12, sd)
      }
      if (walks) { const m = Math.min(1, step / off); e.a += da * m; e.l += dl * m }
      const want = walks && off > 0.2 ? Math.atan2(dl, da) : Math.atan2(T.look[at][1] - e.l, T.look[at][0] - e.a); e.yaw += Math.max(-8.7 * dt, Math.min(8.7 * dt, wrap(want - e.yaw)))
      const g = this.stand; g.team = b.team; g.id = id; big = T.crew
      put(g, 'U_Builder', b.x + e.a * c - e.l * s, b.y + e.a * s + e.l * c, z, face + e.yaw, 0, 0, id, dead >= 0 ? ['dead', Math.min(1, dead / 0.9)] : walks ? ['walk', -T.walk / (3.6 * T.crew)] : cranks ? ['rideAttack', crankTurn(arm)] : busy ? ['work', -1.1] : ['idle', -1 / IDLE_LOOP])
      big = 0
    }
    for (const b of houses(world)) if (b.kind === 'cattower' && b.done && b.known[ME.team] && b.hp > 0) engine(b, -1)
    for (const f of world.falls) { const b = f.b, dead = world.time + k * 0.05 - (f.at - RULES.fallGrid); if (b.kind === 'cattower' && b.done && dead < 2 && (b.team === ME.team || world.spots1(ME.team, b.cx, b.cy))) engine(b, Math.max(0, dead)) }
    for (const b of this.view.values()) b.done()
    for (const b of this.cast.values()) b.done()
    for (const b of this.gold.values()) b.done()
    let few = false; for (const F of this.figs.values()) { if (F.used) F.tex.needsUpdate = true; F.used = false; few ||= F.free.length < 6 }
    for (const [id, T] of this.trails) if (!live.has(id)) T.clear()
    if (few || this.looks.size > live.size + 80) for (const [id, l] of this.looks) if (!live.has(id)) { if (l.fig) l.of!.free.push(l.fig.row); this.looks.delete(id) }
  }
}
