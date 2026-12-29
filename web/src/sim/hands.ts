// One led by the player's own hand: how he walks and faces, the sword's three cuts, the bow drawn and held, and the arrow that
// flies where the crosshair lies. After the original's VLKing (Attack, HitDummies) and VLArcherCombat.
import { atan2, cos, hyp, sin } from '../core/det.ts'
import type { UnitKind } from '../core/rules.ts'
import { DT, drawOf, turn, type Building, type Unit, type World } from './world.ts'
import { flightOf, launchPoint } from './arrow.ts'
import { launch } from './motion.ts'

/** The same choices for the cards, the mouse and commands from another player. */
export const playable = (u: Unit) => !!u.r.hero || u.kind === 'spy' || (u.kind === 'lion' && !u.under)

/** the three cuts, one after the other: how long, when the blow lands, from when the next may follow on (shares of it) */
export const CUTS = [{ T: 0.46, hit: 0.445, chain: 0.8 }, { T: 0.46, hit: 0.445, chain: 0.8 }, { T: 0.72, hit: 0.42, chain: 0.62 }] as const
/** seconds the battle stance is held after a cut; from the scabbard into the hand; at rest until it goes back */
export const STANCE = 1, UNSHEATHE = 0.5, SHEATHE = 4
/** seconds he goes on facing where he struck, and how fast he turns to it; an archer turns to his aim (rad/s) */
const FACE = 1.5, TURN = 15.708, BOW_TURN = 10.821
const REACH = 2.4, WALL = 4.1, HULL = 3.2
/** seconds a bow needs from the hand on the arrow until the string moves, and to loose; how fast its arrows fly (m/s) */
export const nockOf = (k: UnitKind) => (k === 'jonathan' ? 0.44 : k === 'longbowman' ? 0.72 : 0.52)
export const looseOf = (k: UnitKind) => (k === 'jonathan' ? 0.18 : 0.24)
export const arrowSpeed = (k: UnitKind) => (k === 'jonathan' ? 121 : k === 'spy' ? 57.2 : 68.31)
/** the top of an arrow's way over the straight line: half a metre at 20, in step with the distance, but never pulled harder than by its weight */
export const arcOf = (d: number, T: number) => Math.min(0.025 * d, 1.225 * T * T)

/** what his hands remember while a player has him */
export interface Hand {
  /** which cut, one more asked for, and seconds left of the stance */
  cut: number; more: boolean; guard: number
  /** the sword: is it wanted out, how far it is (0..1), seconds at rest */
  out: boolean; drawn: number; rest: number
  /** seconds he still faces where he struck; the button must first be let go; when the jump was last pressed */
  face: number; wait: boolean; hop: number
  /** how strongly the bow was drawn when he let go; how many of his blows have landed */
  pull: number; hits: number
  /** a short click: the whole draw takes seven tenths of its time */
  quick?: boolean
  /** while the last arrow leaves: the button held again (1), pressed and let go (2: one more shot), locked (3) */
  next?: number
  /** seconds a drawn arrow has waited for him to face its mark */
  late?: number
}
/** let go within so many seconds of the hand's way to the quiver; how long the draw then takes (VLArcherCombat.cpp, QuickScale) */
const TAP = 0.12, QUICK = 0.7
/** he faces his mark when he is within six degrees of it */
const FACING = 0.10472

export class Hands {
  private w: World
  constructor(w: World) { this.w = w }

  of(u: Unit): Hand { return (u.hand ??= { cut: 0, more: false, guard: 0, out: false, drawn: 0, rest: 0, face: 0, wait: true, hop: -9, pull: 1, hits: 0 }) }
  /** taken in hand: what the buttons do already is not meant for him */
  take(u: Unit) { u.hand = undefined; this.of(u); u.was = 3; if (u.fly) { u.fly.clock = 0; u.fly.tap = -1 } if (u.bow) { u.bow = 0; u.swing = -1 } }
  /** F: the sword out, or away */
  draw(u: Unit) { const h = this.of(u); if (u.r.ranged || u.fly || u.swing >= 0) return; h.out = !h.out; h.rest = 0; h.more = false }
  /** On a deck or in flight the usual ground tick won't clear a player's draw. */
  free(u: Unit) {
    u.ctrl = null
    if (u.bow) { u.bow = u.was = 0; u.swing = -1; u.hand = undefined }
  }
  /** The menu cancels even the next shot. Command mode only lets down a locked bow. */
  lower(u: Unit, locked = false) {
    if (!u.r.ranged) return
    const h = this.of(u)
    if (locked && u.bow !== 3 && h.next !== 3) return
    h.next = 0; h.wait = true
    if (u.bow > 0 && u.bow < 4) { u.bow = 0; u.swing = -1 }
  }
  /** 0..1 how soon the next click follows on, or how far the bow is drawn; -1: nothing to show */
  fill(u: Unit): number {
    const h = u.hand
    if (!h) return -1
    if (u.r.ranged) return u.bow > 0 && u.bow < 4 && !u.struck ? (u.swing >= drawOf(u.kind) - 1e-6 ? 1 : Math.min(0.99, u.swing / drawOf(u.kind))) : -1
    if (u.fly || !h.out) return -1
    if (u.swing >= 0) { const c = CUTS[h.cut]; return Math.min(1, u.swing / (c.T * c.chain)) }
    return h.guard > STANCE - 0.5 ? 1 : -1
  }

  /** he goes where the keys say, and faces his way; where he struck for a while after a blow; through his own eyes always where he looks */
  played(u: Unit) {
    const w = this.w, c = u.ctrl!, r = u.r, m = hyp(c.x, c.y)
    if (w.temples.guard(u)) return
    this.blow(u)
    const o = u.order, route = m <= 0.2 && (o.t === 'move' || o.t === 'amove') ? w.walkOrder(u, o) : null
    const d = route && hyp(route.x, route.y), x = route && d ? route.x / d : c.x, y = route && d ? route.y / d : c.y
    const aim = u.on && u.r.ranged && !this.turnsHorse(u) ? null : this.facing(u)
    if (aim !== null) u.yaw = turn(u.yaw, aim, (u.bow && u.bow < 5 ? BOW_TURN : TURN) * DT)
    else if (m > 0.2 || route?.v) u.yaw = turn(u.yaw, atan2(y, x), 620 * Math.PI / 180 * DT)
    else if (c.look && !u.on) u.yaw = turn(u.yaw, c.yaw, 9.4248 * DT)        // (standing with the glass up he turns with it)
    let speed = route ? route.v : m <= 0.2 ? 0 : c.look ? r.walk * 0.6 : c.run ? r.run : r.walk
    if (speed && !u.on && u.bow && u.bow < 5) speed = r.walk * 0.2
    w.travel(u, x, y, speed)
    w.rescue(u)
    u.homeX = u.x; u.homeY = u.y
    if (!u.on && !u.fly) w.fleet.tryHero(u)
  }
  /** the way he is to face for his blow, his shot or his eyes (null: the way he goes) */
  facing(u: Unit): number | null { const c = u.ctrl!; return u.bow && u.bow < 5 && u.swing >= 0 ? this.bearing(u) : c.eyes ? c.yaw : this.of(u).face > 0 ? u.aimYaw : null }
  /** a horse that stands turns with the bow drawn on its back; one that runs goes on where it is going */
  private turnsHorse(u: Unit) { return u.bow > 0 && u.bow < 5 && u.swing >= 0 && !u.fly && !this.w.unit(u.on)?.fly && hyp(u.vx, u.vy) < 1.5 }
  /** his blow or his shot, if he is at one */
  blow(u: Unit): boolean {
    const w = this.w, c = u.ctrl!, h = this.of(u), lion = u.fly ?? (u.on ? w.unit(u.on)?.fly : null)
    if (h.wait && !c.alt && (u.r.ranged || !c.hit)) h.wait = false
    h.face = Math.max(0, h.face - DT)
    // on the lion the left button is the lion's, the right the rider's own
    if (lion && c.hit && !(u.was & 1)) w.mounts.pounce(u)
    if (u.fly) { u.was = +c.hit + 2 * +c.alt; return false }
    return u.r.ranged ? this.bow(u, h, !!lion) : this.sword(u, h, !!lion)
  }

  // ---------------------------------------------------------------- the sword
  private sword(u: Unit, h: Hand, lion: boolean): boolean {
    const c = u.ctrl!, bit = lion ? 2 : 1, press = (lion ? c.alt : c.hit) && !(u.was & bit)
    u.was = +c.hit + 2 * +c.alt
    if (press) {
      h.face = FACE; u.aimYaw = c.yaw
      // (out with it first; the cut follows)
      if (!h.out || h.drawn < 1) { h.out = true; h.more = true } else if (u.swing < 0) this.cut(u, h, h.guard > 0 ? (h.cut + 1) % 3 : 0); else h.more = true
    }
    h.drawn = h.out ? Math.min(1, h.drawn + DT / UNSHEATHE) : Math.max(0, h.drawn - DT / UNSHEATHE)
    if (h.out && u.swing < 0 && h.more && h.drawn >= 1) this.cut(u, h, 0)
    else if (u.swing >= 0) {
      const k = CUTS[h.cut]
      u.swing += DT
      if (!u.struck && u.swing >= k.T * k.hit) { u.struck = true; this.land(u) }
      if (h.more && u.swing >= k.T * k.chain) this.cut(u, h, (h.cut + 1) % 3)
      else if (u.swing >= k.T) u.swing = -1
    }
    if (u.swing >= 0 || h.more) h.guard = STANCE; else h.guard = h.out ? Math.max(0, h.guard - DT) : 0
    if (h.out && h.drawn >= 1 && u.swing < 0 && !h.guard) { h.rest += DT; if (h.rest >= SHEATHE) h.out = false } else h.rest = 0
    return u.swing >= 0
  }
  private cut(u: Unit, h: Hand, k: number) { h.cut = k; h.more = false; u.swing = 0; u.struck = false; u.cool = 0; this.w.emit({ e: 'swing', x: u.x, y: u.y, z: u.z + u.jump + 1, id: u.id }) }
  /** the blow falls: on the nearest foe before him, else on a wall, else on a ship */
  private land(u: Unit) {
    const w = this.w, r = u.r, yaw = u.yaw, fx = cos(yaw), fy = sin(yaw), reach = REACH + (u.kind === 'spearman' ? 0.9 : 0)
    w.emit({ e: 'blow', x: u.x, y: u.y, z: u.z, id: u.id })      // (every blow can knock a practice dummy too)
    let best: Unit | null = null, bd = reach
    for (const e of this.men(u, reach)) { const dx = e.x - u.x, dy = e.y - u.y, d = hyp(dx, dy); if (d < bd && Math.abs(e.z + e.jump - u.z - u.jump) <= 1.5 && (d < 0.6 || (dx * fx + dy * fy) / d >= 0.1)) { bd = d; best = e } }
    if (best) { this.of(u).hits++; w.hurt(best, r.dmg, u.team, u.id); w.emit({ e: 'hit', x: best.x, y: best.y, z: best.z + 1.1 }); return }
    let wall: Building | null = null; bd = WALL
    for (const b of w.buildings) { if (b.team === u.team || b.kind === 'mine' && !b.known[u.team]) continue; const d = w.gapTo(b, u.x, u.y); if (d < bd && (d < 0.4 || w.gapTo(b, u.x + fx * 0.3, u.y + fy * 0.3) < d)) { bd = d; wall = b } }
    if (wall) { this.of(u).hits++; const c = w.cornerBy(wall, u.x, u.y); if (c >= 0) { w.hurtCorner(wall, c, r.dmg); w.touched(wall, u.id) } else w.hurtBuilding(wall, r.dmg, u.team, u.id); w.emit({ e: 'hitBuilding', x: u.x + fx, y: u.y + fy, z: u.z + 1.1 }); return }
    for (const s of w.ships) if (s.team !== u.team && !s.dead && Math.abs(s.z - u.z - u.jump) < 4.5) { const d = w.fleet.dist(s, u.x, u.y); if (d < HULL && (d < 0.4 || w.fleet.dist(s, u.x + fx * 0.3, u.y + fy * 0.3) < d)) { w.fleet.hurt(s, r.dmg, u.team); w.emit({ e: 'hitBuilding', x: u.x + fx, y: u.y + fy, z: u.z + 1.1 }); return } }
  }
  /** the foes about him; aboard a ship those on its deck too */
  private men(u: Unit, d: number) { const w = this.w, l = w.around(u.x, u.y, d, 1 - u.team); for (const e of w.decks) if (!e.dead && e.team !== u.team && (e.rider!.ship === u.rider?.ship || hyp(e.x - u.x, e.y - u.y) <= d)) l.push(e); return l }

  // ---------------------------------------------------------------- the bow
  private bearing(u: Unit) { const a = u.ctrl!.aim; if (!a) return u.ctrl!.yaw; const x = a[0] - u.x, y = a[1] - u.y; return hyp(x, y) < 0.3 ? u.ctrl!.yaw : atan2(y, x) }
  /** the right button draws and holds, let go it looses (let go early, the draw is finished first; a Spy's string already moving
   *  looses at once, weaker); the left with it held locks the draw, alone it is a blow with the bow */
  private bow(u: Unit, h: Hand, lion: boolean): boolean {
    const w = this.w, c = u.ctrl!, big = u.kind === 'longbowman', spy = u.kind === 'spy', FULL = drawOf(u.kind), hit = c.hit && !(u.was & 1) && !lion && !spy, alt = c.alt && !(u.was & 2)
    u.was = +c.hit + 2 * +c.alt
    if (u.swing < 0) {
      if (c.alt && !h.wait) this.reach(u, h, 1)
      else if (hit) { u.bow = 5; u.swing = 0; u.struck = false; w.emit({ e: 'swing', x: u.x, y: u.y, z: u.z + 1, id: u.id }) } else { u.bow = 0; return false }
    }
    if (u.bow === 5) {
      // (a blow with the bow, the way he faces; he walks on as he was)
      const T = big ? 0.65 : 0.42
      u.aimYaw = u.yaw; u.swing += DT
      if (!u.struck && u.swing >= T * 0.45) {
        u.struck = true; w.emit({ e: 'blow', x: u.x, y: u.y, z: u.z, id: u.id, kind: 'bash' })
        for (const e of this.men(u, 1.9)) { const d = hyp(e.x - u.x, e.y - u.y); if (d <= 1.9 && (d < 0.1 || cos(atan2(e.y - u.y, e.x - u.x) - u.yaw) > 0.3) && Math.abs(e.z - u.z) < 2) { w.hurt(e, big ? 20 : 10, u.team, u.id); w.emit({ e: 'hit', x: e.x, y: e.y, z: e.z + 1.1 }); break } }
      }
      if (u.swing > T) { u.swing = -1; u.bow = 0 }
      return true
    }
    // (seen before this step is added: the button is up again before the hand has got to the quiver)
    if (u.bow === 1 && !c.alt && !u.struck && u.swing < TAP && !h.quick) { h.quick = true; u.swing /= QUICK }
    u.aimYaw = this.bearing(u); u.swing += h.quick && u.bow < 3 && !u.struck ? DT / QUICK : DT
    if (!u.struck) {
      let go = false
      if (u.bow === 1) {
        if (!c.alt) { const pull = (u.swing - nockOf(u.kind)) / (FULL - nockOf(u.kind)); if (spy && pull > 0) { h.pull = 0.4 + 0.6 * Math.min(1, pull); go = true } else u.bow = 2 } else if (hit) u.bow = 3
      } else if (u.bow === 3) { if (hit) { u.bow = 0; u.swing = -1; h.wait = true; return false } if (alt) { u.bow = 2; h.wait = true } }
      else if (h.pull < 1) go = true
      if (u.bow === 2 && u.swing >= FULL) go = true
      // (not before he faces it; but he does not wait for ever)
      if (go && !(u.on && !this.turnsHorse(u)) && Math.abs(turn(u.yaw, u.aimYaw, FACING) - u.aimYaw) > 1e-6 && (h.late = (h.late ?? 0) + DT) <= 0.7) { if (u.bow === 1) u.bow = 2; go = false }
      if (!go) { u.swing = Math.min(u.swing, FULL); return true }
      u.struck = true; u.swing = FULL; u.bow = 4; h.next = 0; this.loose(u, h.pull)
      return true
    }
    // the string is let go: what the button does meanwhile is the next shot's
    if (h.next === 3) { if (hit) { h.next = 0; h.wait = true } else if (alt) { h.next = 2; h.wait = true } }
    else if (c.alt && !h.wait) h.next = hit ? 3 : 1
    else if (h.next === 1) h.next = 2
    if (u.swing > FULL + looseOf(u.kind)) { if (h.next) this.reach(u, h, h.next); else { u.swing = -1; u.bow = 0 } }
    return true
  }
  /** a hand goes to the quiver: for as long as the button is held (1), for one shot (2), with the draw locked (3) */
  private reach(u: Unit, h: Hand, how: number) { u.bow = how; u.swing = 0; u.struck = h.quick = false; h.pull = 1; h.next = 0; h.late = 0 }
  /** his arrow, to the very point under the crosshair; it strikes whatever it meets on the way there and beyond */
  private loose(u: Unit, pull: number) {
    const w = this.w, c = u.ctrl!, speed = arrowSpeed(u.kind)
    let [x, y, z] = c.aim ?? this.ahead(u, c.yaw, c.far)
    if (hyp(x - u.x, y - u.y) < 0.05) { x = u.x + cos(c.yaw) * 0.05; y = u.y + sin(c.yaw) * 0.05 }
    const [x0, y0, z0] = c.view && c.eyes ? launchPoint(w, u, c.view, x, y, z, speed, pull) : [u.x, u.y, u.z + u.jump + (u.on ? 1.9 : 1.4)]
    // off by up to 0.3 degrees: on the ground a point of the ground so far from it (a flat arrow turned by that much would come down
    // metres beyond), else across the shot
    const dx = x - u.x, dy = y - u.y, l = hyp(dx, dy), a = w.random() * 6.2832, q = 0.005236 * hyp(l, z - z0) * Math.sqrt(w.random()), g = w.map.stand(x, y)
    if (q > 0.005) {
      if (Math.abs(z - g) < 0.12) { x += cos(a) * q; y += sin(a) * q; z += w.map.stand(x, y) - g }
      else { x -= (dy / l) * cos(a) * q; y += (dx / l) * cos(a) * q; z += sin(a) * q }
    }
    // (one loosed early is slower, under the pull of a full one: it flies in a higher bow)
    const { T, arc } = flightOf(hyp(x - x0, y - y0), z - z0, speed, pull)
    w.shots.push({ id: w.uid++, kind: 'arrow', team: u.team, x0, y0, z0, x1: x, y1: y, z1: z, t: 0, T, arc, target: 0, building: false, dmg: u.r.dmg * pull, vsB: u.r.vsBuilding, from: u.id, free: true })
    w.emit({ e: 'bow', x: u.x, y: u.y, z: z0 })
  }
  /** without a point to aim at: a man's height over the ground, so far off */
  private ahead(u: Unit, yaw: number, far: number): [number, number, number] { const x = u.x + cos(yaw) * far, y = u.y + sin(yaw) * far; return [x, y, Math.max(0, this.w.map.stand(x, y)) + 1] }

  /** Space. A second press within a moment of the first, in the air by a tree, takes a Spy up towards its crown */
  jump(u: Unit) {
    const w = this.w, h = this.of(u)
    if (u.r.siege || u.rider && (u.rider.gang !== undefined || u.rider.hold)) return
    if (u.on || u.fly) { w.mounts.tap(u); return }
    if (u.jump <= u.perch && u.vz <= 0) { u.vz = launch(u); h.hop = w.time; return }
    if (u.kind !== 'spy') return
    if (w.time - h.hop > 0.36 + 1e-6) { h.hop = w.time; return }
    h.hop = -9
    const top = this.canopy(u)
    if (top > u.jump + 0.05) u.vz = Math.min(11.4, Math.sqrt(2 * 15.68 * (top - u.jump + 0.72)))
  }
  /** the highest foothold in the trees within his reach, over the ground he is above */
  private canopy(u: Unit) {
    const w = this.w, T = w.trees, C = w.crowns, z = w.map.stand(u.x, u.y)
    let h = 0
    for (let i = 0; i < C.length / 2; i++) {
      if (!w.treeUp[i]) continue
      const dx = T[i * 3] - u.x, dy = T[i * 3 + 1] - u.y, R = C[i * 2 + 1] * 0.85
      if (Math.abs(dx) > R + 2.5 || Math.abs(dy) > R + 2.5) continue
      const d = Math.max(0, hyp(dx, dy) - (hyp(dx, dy) < 2.1 ? 2.5 : 1.25))
      if (d <= R) { const f = d / C[i * 2 + 1]; h = Math.max(h, C[i * 2] * (1 - 0.45 * f * f) + w.map.ground(T[i * 3], T[i * 3 + 1]) - z) }
    }
    return h
  }
}

