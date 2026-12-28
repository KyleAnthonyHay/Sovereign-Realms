// One led by the player's own hand: how he walks and faces, the sword's three cuts, the bow drawn and held, and the arrow that
// flies where the crosshair lies. After the original's VLKing (Attack, HitDummies) and VLArcherCombat.
import { atan2, cos, hyp, sin } from '../core/det.ts'
import type { UnitKind } from '../core/rules.ts'
import { DT, drawOf, turn, type Building, type Shot, type Unit, type World } from './world.ts'
import { BUILDINGS } from '../core/rules.ts'
import { DUMMY, dummiesOf } from './dummies.ts'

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
}

export class Hands {
  private w: World
  constructor(w: World) { this.w = w }

  of(u: Unit): Hand { return (u.hand ??= { cut: 0, more: false, guard: 0, out: false, drawn: 0, rest: 0, face: 0, wait: true, hop: -9, pull: 1, hits: 0 }) }
  /** taken in hand: what the buttons do already is not meant for him */
  take(u: Unit) { u.hand = undefined; this.of(u); u.was = 3; if (u.bow) { u.bow = 0; u.swing = -1 } }
  /** F: the sword out, or away */
  draw(u: Unit) { const h = this.of(u); if (u.r.ranged || u.fly || u.swing >= 0) return; h.out = !h.out; h.rest = 0; h.more = false }
  /** a drawn bow is let down (he turned to commanding, or to the menu) */
  lower(u: Unit) { if (u.bow > 0 && u.bow < 4) { u.bow = 0; u.swing = -1; this.of(u).wait = true } }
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
    if (r.siege) { w.stones.drive(u); return }
    this.blow(u)
    const aim = u.on ? null : this.facing(u)
    if (aim !== null) u.yaw = turn(u.yaw, aim, (u.bow ? BOW_TURN : TURN) * DT)
    else if (m > 0.1) u.yaw = turn(u.yaw, atan2(c.y, c.x), 11 * DT)
    else if (c.look && !u.on) u.yaw = turn(u.yaw, c.yaw, 9.4248 * DT)        // (standing with the glass up he turns with it)
    w.travel(u, c.x, c.y, m > 0.1 ? (u.bow ? r.walk * (u.on ? 1 : u.bow === 5 ? 0.45 : 0.2) : c.look ? r.walk * 0.6 : c.run ? r.run : r.walk) : 0)
    w.rescue(u)
    u.homeX = u.x; u.homeY = u.y
    if (!u.on && !u.fly) w.fleet.tryHero(u)
  }
  /** the way he is to face for his blow, his shot or his eyes (null: the way he goes) */
  facing(u: Unit): number | null { const c = u.ctrl!; return u.bow && u.swing >= 0 ? this.bearing(u) : c.eyes || this.of(u).face > 0 ? c.yaw : null }
  /** his blow or his shot, if he is at one */
  blow(u: Unit): boolean {
    const w = this.w, c = u.ctrl!, h = this.of(u), lion = u.fly ?? (u.on ? w.unit(u.on)?.fly : null)
    if (h.wait && !c.hit && !c.alt) h.wait = false
    h.face = Math.max(0, h.face - DT)
    // on the lion the left button is the lion's, the right the rider's own
    if (lion && c.hit) w.mounts.pounce(u)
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
    const w = this.w, r = u.r, yaw = u.on ? u.ctrl!.yaw : u.yaw, fx = cos(yaw), fy = sin(yaw), reach = REACH + (u.kind === 'spearman' ? 0.9 : 0)
    w.emit({ e: 'blow', x: u.x, y: u.y, z: u.z, id: u.id })      // (every blow can knock a practice dummy too)
    let best: Unit | null = null, bd = reach
    for (const e of this.men(u, reach)) { const dx = e.x - u.x, dy = e.y - u.y, d = hyp(dx, dy); if (d < bd && Math.abs(e.z - u.z) <= 1.5 && (d < 0.6 || (dx * fx + dy * fy) / d >= 0.1)) { bd = d; best = e } }
    if (best) { this.of(u).hits++; w.hurt(best, r.dmg, u.team, u.id); w.emit({ e: 'hit', x: best.x, y: best.y, z: best.z + 1.1 }); return }
    let wall: Building | null = null; bd = WALL
    for (const b of w.buildings) { if (b.team === u.team || b.kind === 'mine' && !b.known[u.team]) continue; const d = w.gapTo(b, u.x, u.y); if (d < bd && (d < 0.4 || w.gapTo(b, u.x + fx * 0.3, u.y + fy * 0.3) < d)) { bd = d; wall = b } }
    if (wall) { this.of(u).hits++; const c = w.nearCorner(wall, u.x, u.y, 3.3); if (c >= 0) { w.hurtCorner(wall, c, r.dmg); w.touched(wall, u.id) } else w.hurtBuilding(wall, r.dmg, u.team, u.id); w.emit({ e: 'hitBuilding', x: u.x + fx, y: u.y + fy, z: u.z + 1.1 }); return }
    if (u.rider) return
    for (const s of w.ships) if (s.team !== u.team && !s.dead) { const d = w.fleet.dist(s, u.x, u.y); if (d < HULL && (d < 0.4 || w.fleet.dist(s, u.x + fx * 0.3, u.y + fy * 0.3) < d)) { w.fleet.hurt(s, r.dmg, u.team); w.emit({ e: 'hitBuilding', x: u.x + fx, y: u.y + fy, z: u.z + 1.1 }); return } }
  }
  /** the foes about him; aboard a ship those on its deck too */
  private men(u: Unit, d: number) { const w = this.w, l = w.around(u.x, u.y, d, 1 - u.team); for (const e of w.decks) if (!e.dead && e.team !== u.team && (e.rider!.ship === u.rider?.ship || hyp(e.x - u.x, e.y - u.y) <= d)) l.push(e); return l }

  // ---------------------------------------------------------------- the bow
  private bearing(u: Unit) { const a = u.ctrl!.aim; if (!a || u.bow === 5) return u.ctrl!.yaw; const x = a[0] - u.x, y = a[1] - u.y; return hyp(x, y) < 0.3 ? u.ctrl!.yaw : atan2(y, x) }
  /** the right button draws and holds, let go it looses (let go early, the draw is finished first; a Spy's string already moving
   *  looses at once, weaker); the left with it held locks the draw, alone it is a blow with the bow */
  private bow(u: Unit, h: Hand, lion: boolean): boolean {
    const w = this.w, c = u.ctrl!, big = u.kind === 'longbowman', spy = u.kind === 'spy', FULL = drawOf(u.kind), hit = c.hit && !(u.was & 1) && !lion && !spy, alt = c.alt && !(u.was & 2)
    u.was = +c.hit + 2 * +c.alt
    if (u.bow === 4 && u.swing < 0 && !c.alt) u.bow = 0
    if (u.swing < 0 && u.bow !== 4) {
      if (c.alt && !h.wait && u.cool <= 0) { u.bow = 1; u.swing = 0; u.struck = false; h.pull = 1 }
      else if (hit && u.cool <= 0) { u.bow = 5; u.swing = 0; u.struck = false; w.emit({ e: 'swing', x: u.x, y: u.y, z: u.z + 1, id: u.id }) } else { u.bow = 0; return false }
    }
    if (u.swing < 0) return false
    u.aimYaw = this.bearing(u); u.swing += DT
    if (u.bow === 5) {
      const T = big ? 0.65 : 0.42
      if (!u.struck && u.swing >= T * 0.45) {
        u.struck = true; w.emit({ e: 'blow', x: u.x, y: u.y, z: u.z, id: u.id, kind: 'bash' })
        for (const e of this.men(u, 1.9)) { const d = hyp(e.x - u.x, e.y - u.y); if (d <= 1.9 && (d < 0.1 || cos(atan2(e.y - u.y, e.x - u.x) - c.yaw) > 0.3) && Math.abs(e.z - u.z) < 2) { w.hurt(e, big ? 20 : 10, u.team, u.id); w.emit({ e: 'hit', x: e.x, y: e.y, z: e.z + 1.1 }); break } }
      }
      if (u.swing > T) { u.swing = -1; u.bow = 0; u.cool = 0.1 }
      return true
    }
    if (!u.struck) {
      let go = false
      if (u.bow === 1) {
        if (!c.alt) { const pull = (u.swing - nockOf(u.kind)) / (FULL - nockOf(u.kind)); if (spy && pull > 0) { h.pull = 0.4 + 0.6 * Math.min(1, pull); go = true } else u.bow = 2 } else if (hit) u.bow = 3
      } else if (u.bow === 3) { if (hit) { u.bow = 0; u.swing = -1; u.cool = 0.1; h.wait = true; return false } if (alt) u.bow = 2 }
      if (u.bow === 2 && u.swing >= FULL) go = true
      if (!go) { u.swing = Math.min(u.swing, FULL); return true }
      u.struck = true; u.swing = FULL; u.bow = 4; this.loose(u, h.pull)
    }
    if (u.swing > FULL + looseOf(u.kind)) { u.swing = -1; u.cool = 0 }
    return true
  }
  /** his arrow, to the very point under the crosshair; it strikes whatever it meets on the way there and beyond */
  private loose(u: Unit, pull: number) {
    const w = this.w, c = u.ctrl!, z0 = u.z + u.jump + (u.on ? 1.9 : 1.4)
    let [x, y, z] = c.aim ?? this.ahead(u, c.yaw, c.far), dx = x - u.x, dy = y - u.y, l = hyp(dx, dy)
    // (too near to aim at: the same way, a little further off)
    if (l < 2) { const a = l > 0.05 ? atan2(dy, dx) : c.yaw; dx = cos(a) * 2; dy = sin(a) * 2; l = 2 }
    const s = 0.0052 * hyp(l, z - z0), a = w.random() * 6.2832, q = w.random() * s
    x = u.x + dx - (dy / l) * cos(a) * q; y = u.y + dy + (dx / l) * cos(a) * q; z += sin(a) * q
    const d = hyp(x - u.x, y - u.y, z - z0), T = Math.max(0.02, d / (arrowSpeed(u.kind) * pull))
    w.shots.push({ id: w.uid++, kind: 'arrow', team: u.team, x0: u.x, y0: u.y, z0, x1: x, y1: y, z1: z, t: 0, T, arc: arcOf(d, T), target: 0, building: false, dmg: u.r.dmg * pull, vsB: u.r.vsBuilding, from: u.id, free: true })
    w.emit({ e: 'bow', x: u.x, y: u.y, z: z0 })
  }
  /** without a point to aim at: a man's height over the ground, so far off */
  private ahead(u: Unit, yaw: number, far: number): [number, number, number] { const x = u.x + cos(yaw) * far, y = u.y + sin(yaw) * far; return [x, y, Math.max(0, this.w.map.stand(x, y)) + 1] }

  /** a free arrow's step: true when it has come to an end */
  fly(s: Shot): boolean {
    const w = this.w, a = Math.max(0, s.t - DT) / s.T, b = s.t / s.T
    const at = (f: number, i: 0 | 1 | 2) => i === 0 ? s.x0 + (s.x1 - s.x0) * f : i === 1 ? s.y0 + (s.y1 - s.y0) * f : s.z0 + (s.z1 - s.z0) * f + s.arc * 4 * f * (1 - f)
    const ax = at(a, 0), ay = at(a, 1), az = at(a, 2), bx = at(b, 0), by = at(b, 1), bz = at(b, 2), dx = bx - ax, dy = by - ay, dz = bz - az, L = hyp(dx, dy, dz)
    let far = 1, foe: Unit | null = null, wall: Building | null = null, hull = 0
    // a foe's body the way passes through
    const men = w.around((ax + bx) / 2, (ay + by) / 2, L / 2 + 1.2, 1 - s.team)
    if (w.ships.length) for (const e of w.units) if (e.rider && !e.dead && e.team !== s.team) men.push(e)
    for (const e of men) {
      if (e.id === s.from) continue
      const R = e.r.mount ? 0.75 : e.r.siege ? 1.1 : Math.max(0.42, e.r.r), z = e.z + e.jump + (e.on ? 1.1 : 0), f2 = dx * dx + dy * dy, f = f2 > 1e-9 ? Math.min(1, Math.max(0, ((e.x - ax) * dx + (e.y - ay) * dy) / f2)) : 0
      const h = az + dz * f
      if (f < far && hyp(ax + dx * f - e.x, ay + dy * f - e.y) <= R && h > z - 0.1 && h < z + (e.r.mount ? 1.75 : 1.95)) { far = f; foe = e }
    }
    // the ground, the walls, the hulls and the trunks, a step at a time
    const n = Math.max(1, Math.ceil(L / 0.3)), mx = (ax + bx) / 2, my = (ay + by) / 2
    const near = w.buildings.filter((q) => q.kind !== 'mine' && w.gapTo(q, mx, my) <= L / 2 && w.gapTo(q, s.x0, s.y0) > 0), hulls = w.ships.filter((q) => !q.dead && q.id !== w.unit(s.from)?.rider?.ship && w.fleet.dist(q, mx, my) <= L / 2 + 0.5)
    const T = w.trees, C = w.crowns, trunks: number[] = []
    for (let i = 0; i < w.treeUp.length; i++) if (w.treeUp[i] && Math.abs(T[i * 3] - mx) < L / 2 + 1.5 && Math.abs(T[i * 3 + 1] - my) < L / 2 + 1.5 && C.length) trunks.push(i)
    // (a practice dummy in a yard: the arrow sticks in it)
    const posts: number[] = []; let post = false
    for (const q of w.buildings) if (q.done && Math.abs(q.cx - mx) < L / 2 + 14 && Math.abs(q.cy - my) < L / 2 + 14) { const at = dummiesOf(q); for (let k = 0; k < at.length; k += 2) posts.push(at[k], at[k + 1], w.map.stand(at[k], at[k + 1])) }
    for (let i = 1; i <= n && i / n < far; i++) {
      const f = i / n, x = ax + dx * f, y = ay + dy * f, z = az + dz * f
      for (let k = 0; k < posts.length; k += 3) if (z > posts[k + 2] && z < posts[k + 2] + DUMMY.h && hyp(posts[k] - x, posts[k + 1] - y) < DUMMY.r) post = true
      if (post) { far = f; foe = null; break }
      if (z <= Math.max(0, w.map.stand(x, y))) { far = f; foe = null; break }
      wall = near.find((q) => z < q.z + (q.kind === 'farm' ? 0.8 : BUILDINGS[q.kind].h) * Math.max(0.15, q.built) && w.gapTo(q, x, y) <= 0) ?? null
      if (wall) { far = f; foe = null; break }
      const boat = hulls.find((q) => z < 2.6 && w.fleet.dist(q, x, y) <= 0)
      if (boat) { far = f; foe = null; hull = boat.id; break }
      if (trunks.some((q) => hyp(T[q * 3] - x, T[q * 3 + 1] - y) < Math.min(0.5, T[q * 3 + 2]) && z < w.map.ground(T[q * 3], T[q * 3 + 1]) + C[q * 2] * 0.7)) { far = f; foe = null; break }
    }
    const x = ax + dx * far, y = ay + dy * far, z = az + dz * far
    if (post) { w.emit({ e: 'arrowWood', x, y, z, kind: 'dummy', id: s.from }); return true }
    if (foe) { w.hurt(foe, s.dmg, s.team, s.from, true); w.emit({ e: 'arrowHit', x, y, z }); return true }
    if (wall) {
      if (wall.team !== s.team) {
        const c = wall.kind === 'castle' ? w.nearCorner(wall, x, y, 3.3) : -1
        if (c >= 0) { w.hurtCorner(wall, c, s.dmg * s.vsB); w.touched(wall, s.from) }
        else if (wall.guards.length && z > wall.z + BUILDINGS.tower.muzzle! - 1.5) { const g = wall.guards[wall.guards.length - 1]; g.hp -= s.dmg; if (g.hp <= 0) wall.guards.pop(); w.touched(wall, s.from) }
        else w.hurtBuilding(wall, s.dmg * s.vsB, s.team, s.from)
      }
      w.emit({ e: 'arrowWood', x, y, z }); return true
    }
    const boat = hull ? w.ship(hull) : null
    if (boat && boat.team !== s.team) w.fleet.hurt(boat, s.dmg, s.team)
    if (far < 1) { w.emit({ e: 'arrowWood', x, y, z }); return true }
    return s.t > 6 || z < -5
  }

  // ---------------------------------------------------------------- the jump
  /** Space. A second press within a moment of the first, in the air by a tree, takes a Spy up towards its crown */
  jump(u: Unit) {
    const w = this.w, h = this.of(u)
    if (u.on || u.fly) { w.mounts.tap(u); return }
    if (u.jump <= u.perch && u.vz <= 0) { u.vz = 6.16; h.hop = w.time; return }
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

