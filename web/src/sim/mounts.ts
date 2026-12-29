// The Lion of Judah and the chestnut horses, after the Unreal game's VLLion.cpp and VLLionUnit.cpp: who rides what, how the
// lion jumps, flaps, glides and dives, its pounce, the prayer that brings it, and the horses the stable sends out.
import { atan2, cos, hyp, sin, sq } from '../core/det.ts'
import { type UnitKind } from '../core/rules.ts'
import { TEMPLE } from './temple.ts'
import { spotIn } from './works.ts'
import { DT, wrap, type Building, type Unit, type World } from './world.ts'
import type { Under } from './roofs.ts'

export const MOUNT = {
  /** every mount runs at the Scout's pace, ridden or led */
  speed: 11, radius: 0.73, near: 3.4, horseGuard: 0.2,
  jump: 10.5, horseJump: 5.4 * 1.0954451150103321, fall: 9.8, step: 0.95, flaps: 7, beat: 0.67, sink: 2, air: 1.035,
  pounce: 1.25, contact: 0.36, reach: 2.75, travel: 2.05, stop: 1.45, damage: 150,
  gold: 2000, food: 1000, more: 200, prayer: 420,
}
/** the lion in the air; `up`, `down`: Space and Shift as the rider holds them */
export interface Fly {
  air: boolean; vz: number; clock: number; tap: number; flaps: number; stroke: number; queued: boolean; powered: boolean
  diving: boolean; top: number; dive: number; boost: number; age: number; relBoost: number; relVz: number; turn: number; climb: number; pull: number
  peak: number; wet: number; sx: number; sy: number; beat: number
  /** the swipe: which way it goes from straight ahead, and the ground still to cover */
  swipe: number; tx: number; ty: number; scan: number
}
const smooth = (a: number, b: number, x: number) => { const t = Math.min(1, Math.max(0, (x - a) / (b - a))); return t * t * (3 - 2 * t) }
const mix = (a: number, b: number, t: number) => a + (b - a) * t
// e^(-rate * step), written out so that every browser has the same
const DIVE = 1 - 0.8521437889662113, UP = 1 - 0.6703200460356393, DOWN = 1 - 0.794533602503334

export class Mounts {
  private w: World
  /** a side's prayer: seconds left, who kneels; and its lion */
  readonly altar = [0, 1].map(() => ({ wait: 0, hero: 0, lion: 0, deaths: 0 }))
  constructor(w: World) { this.w = w }

  mountOf(u: Unit): Unit | null { return u.on ? this.w.unit(u.on) : null }
  flying(u: Unit): boolean { const l = u.fly ? u : this.mountOf(u); return !!l?.fly?.air }
  canRide(u: Unit, horse: boolean) { return !u.r.mount && !u.praying && (!!u.r.hero || (horse && u.kind !== 'builder' && !u.r.siege)) }
  offering(team: number) { const m = this.altar[team].deaths * MOUNT.more; return { gold: MOUNT.gold + m, food: MOUNT.food + m } }

  // ---------------------------------------------------------------- the prayer
  /** before the altar of incense in the Temple's hall: that is where he kneels */
  altarAt(team: number) { const c = this.w.realms[team].castle; return c ? { ...this.w.temples.kneel(c), b: c } : null }
  whyNot(team: number): string | null {
    const a = this.altar[team], c = this.offering(team), R = this.w.realms[team]
    if (this.w.unit(a.lion)) return 'The Lion of Judah already walks with you'
    if (a.wait > 0) return 'Prayer in progress'
    return R.gold < c.gold || R.food < c.food ? 'Gather the full offering to begin.' : null
  }
  /** sends a hero to the altar; he begins when he is there */
  sendToPray(u: Unit) {
    const why = !u.r.hero ? 'Only a hero can pray for the Lion' : this.whyNot(u.team)
    if (why) { this.w.emit({ e: 'note', team: u.team, text: why, bad: true }); return }
    this.w.command.clear([u]); this.w.give(u, { t: 'pray' })
  }
  begin(u: Unit): boolean {
    const c = this.offering(u.team), a = this.altar[u.team]
    if (this.whyNot(u.team) || !this.w.pay(u.team, c.gold, c.food)) { this.w.emit({ e: 'note', team: u.team, text: this.whyNot(u.team) ?? '', bad: true }); return false }
    if (u.on) this.leave(u)
    a.hero = u.id; a.wait = MOUNT.prayer; u.praying = true; u.vx = u.vy = 0; u.swing = -1
    { const b = this.w.realms[u.team].castle!, p = spotIn(b, TEMPLE.altar.x, TEMPLE.altar.z); u.yaw = atan2(p.y - u.y, p.x - u.x) }
    this.w.emit({ e: 'note', team: u.team, text: 'This hero will stay at the altar. Track prayer in Heroes.' })
    return true
  }
  /** his way to the altar: where to go next, or null once he kneels */
  errand(u: Unit): { x: number; y: number } | null {
    const a = this.altarAt(u.team)
    if (!a) { this.w.give(u, { t: 'idle' }); return null }
    if (hyp(a.x - u.x, a.y - u.y) > 0.9) return a
    this.w.give(u, { t: 'idle' }); this.begin(u)
    return null
  }
  private prayers() {
    const w = this.w
    for (let t = 0; t < 2; t++) {
      const a = this.altar[t]
      if (a.lion && !w.unit(a.lion)) { a.lion = 0; a.wait = 0; a.deaths++; const c = this.offering(t); w.emit({ e: 'note', team: t, text: `The Lion has fallen. Pray again for ${c.gold} gold and ${c.food} food.`, bad: true }) }
      if (a.wait <= 0) continue
      const u = w.unit(a.hero)
      if (!u) {
        const c = this.offering(t), R = w.realms[t]
        a.wait = 0; a.hero = 0; R.gold += c.gold; R.food += c.food
        w.emit({ e: 'note', team: t, text: 'Prayer interrupted by the hero\'s death. Your offering was returned.', bad: true })
        continue
      }
      a.wait = Math.max(0, a.wait - DT)
      if (a.wait > 0) continue
      u.praying = false; a.hero = 0
      const c = w.realms[t].castle
      if (!c) continue
      const l = this.bring('lion', t, c.hx + sin(c.yaw) * 5, c.hy - cos(c.yaw) * 5, atan2(-cos(c.yaw), sin(c.yaw)))
      a.lion = l.id
      w.emit({ e: 'beast', what: 'ready', team: t, x: l.x, y: l.y, z: l.z, id: l.id })
      w.emit({ e: 'note', team: t, text: 'The Lion of Judah awaits you outside the Temple. Press Shift nearby to ride.', x: l.x, y: l.y })
    }
  }
  bring(kind: 'lion' | 'horse', team: number, x: number, y: number, yaw: number): Unit {
    const u = this.w.spawn(kind, team, x, y)
    u.yaw = u.pyaw = yaw; u.stance = 'hold'
    if (kind === 'lion') u.fly = { air: false, vz: 0, clock: 0, tap: -1, flaps: MOUNT.flaps, stroke: 2, queued: false, powered: false, diving: false, top: 0, dive: 0, boost: 0, age: 0, relBoost: 0, relVz: 0, turn: 0, climb: 0, pull: 0, peak: u.z, wet: 0, sx: u.x, sy: u.y, beat: 0, swipe: 0, tx: 0, ty: 0, scan: 0 }
    return u
  }
  /** a horse from the stable: a clear place, wider and wider round its door; false while there is none */
  deliver(b: Building): boolean {
    const w = this.w, n = w.nav, x0 = b.hx + sin(b.yaw) * 3, y0 = b.hy - cos(b.yaw) * 3, f = atan2(-cos(b.yaw), sin(b.yaw))
    for (let ring = 0; ring <= 12; ring++) for (let i = 0, m = Math.max(1, ring * 6); i < m; i++) {
      const a = f + (6.283185307179586 * i) / m, k = n.near(x0 + cos(a) * ring * 2.8, y0 + sin(a) * ring * 2.8, w.region, 2)
      if (k < 0) continue
      const x = n.cx(k), y = n.cy(k)
      if (w.map.water(x, y) > -50 && w.map.deck(x, y) === null) continue
      if (w.units.some((u) => !u.dead && sq(u.x - x) + sq(u.y - y) < 7.56)) continue
      const h = this.bring('horse', b.team, x, y, f)
      if (b.rally) w.move([h], b.rally.x, b.rally.y, false)
      w.emit({ e: 'trained', team: b.team, kind: 'horse', u: h })
      return true
    }
    return false
  }

  // ---------------------------------------------------------------- up and down
  /** riders to the mounts of one kind near the one that was clicked, each to the nearest */
  order(us: Unit[], at: Unit) {
    const w = this.w, horse = at.kind === 'horse'
    const men = us.filter((u) => this.canRide(u, horse) && !u.on && !u.rider), free = (m: Unit) => !m.under && !m.dead && !m.ctrl && m.kind === at.kind
    if (!men.length || !free(at)) return
    const herd = [at, ...(horse ? w.units.filter((m) => m !== at && free(m) && (m.team === at.team) && hyp(m.x - at.x, m.y - at.y) < 24).sort((a, b) => hyp(a.x - at.x, a.y - at.y) - hyp(b.x - at.x, b.y - at.y) || a.id - b.id) : [])]
    let n = 0
    w.command.clear(men)
    for (const m of herd) {
      if (!men.length) break
      let b = 0
      for (let i = 1; i < men.length; i++) if (hyp(men[i].x - m.x, men[i].y - m.y) < hyp(men[b].x - m.x, men[b].y - m.y)) b = i
      const u = men.splice(b, 1)[0]
      if (m.team === u.team) w.give(m, { t: 'idle' })
      w.give(u, { t: 'mount', id: m.id }); n++
    }
    if (n && men.length) w.emit({ e: 'note', team: us[0].team, text: `${n} mounting, ${men.length} remaining on foot` })
  }
  /** where the mount he was sent to stands, or null when he is up or it is taken */
  approach(u: Unit, id: number): { x: number; y: number } | null {
    const m = this.w.unit(id)
    if (!m || m.under || m.ctrl || u.on || u.rider) return null
    const dx = m.x - u.x, dy = m.y - u.y, dz = m.z + m.jump - u.z
    if (!u.jump && u.vz <= 0 && hyp(dx, dy, dz) <= MOUNT.near && !this.w.lines.trace(u.x, u.y, u.z + 0.85, dx, dy, dz)) { if (!this.deepFor(u, m)) this.board(u, m); return null }
    return m
  }
  /** Shift or Z beside a mount: the nearest he may take; with Shift a hero may take the seat of one of his own troops */
  near(u: Unit, shift: boolean) {
    if (u.on || u.rider || !this.canRide(u, true)) return null
    let best: Unit | null = null, d = MOUNT.near
    for (const m of this.w.units) {
      if (!m.r.mount || m.dead || m.ctrl || (m.kind === 'lion' && (!u.r.hero || m.team !== u.team))) continue
      const r = this.w.unit(m.under)
      if (r && !(shift && m.kind === 'horse' && u.r.hero && m.team === u.team && r.team === u.team && !r.r.hero && !r.ctrl && !r.jump)) continue
      const dx = m.x - u.x, dy = m.y - u.y, dz = m.z + m.jump - u.z - u.jump, q = hyp(dx, dy, dz)
      if (q <= d && !this.w.lines.trace(u.x, u.y, u.z + u.jump + 0.85, dx, dy, dz)) { d = q; best = m }
    }
    return best
  }
  interact(u: Unit, shift: boolean) {
    const best = this.near(u, shift)
    if (!best || this.deepFor(u, best)) return
    const r = this.w.unit(best.under)
    if (r && !this.down(r)) return
    this.board(u, best)
  }
  /** too deep to get up, or his feet off the ground: he is told so (a horse can be saddled where one can wade, the Lion on dry land) */
  private deepFor(u: Unit, m: Unit): boolean {
    const map = this.w.map, deep = (x: number, y: number) => (map.deck(x, y) !== null ? 0 : Math.max(0, map.water(x, y) - map.ground(x, y))), horse = m.kind === 'horse'
    const text = u.jump > 0 || deep(u.x, u.y) > (horse ? 1.2 : 0.15) ? (horse ? 'Stand on solid ground or in shallow water to ride.' : 'Choose a hero on dry ground to ride.') : horse && deep(m.x, m.y) > 1.2 ? 'Lead the horse into shallower water first.' : ''
    if (text) this.w.emit({ e: 'note', team: u.team, text, bad: true })
    return !!text
  }
  board(u: Unit, m: Unit): boolean {
    const w = this.w
    if (u.on || u.rider || m.ctrl || m.under || m.dead || u.dead || !this.canRide(u, m.kind === 'horse') || (m.team !== u.team && m.kind !== 'horse')) return false
    if (m.team !== u.team) { w.emit({ e: 'note', team: m.team, text: 'A horse was stolen by the enemy.', bad: true }); w.emit({ e: 'note', team: u.team, text: 'Enemy horse captured.' }); m.team = u.team; m.platoon = 0; w.recount() }
    const c = u.ctrl
    w.give(m, { t: 'idle' }); w.give(u, { t: 'idle' }); u.ctrl = c; m.ctrl = null
    u.on = m.id; m.under = u.id; u.x = m.x; u.y = m.y; u.z = m.z; u.roof = m.roof; u.prop = m.prop; u.yaw = m.yaw; u.vx = u.vy = 0; m.swing = -1; u.jump = u.vz = 0
    if (m.fly) { m.fly.clock = 0; m.fly.tap = -1 }
    w.emit({ e: 'beast', what: 'mount', team: u.team, x: m.x, y: m.y, z: m.z, id: u.id, kind: m.kind })
    return true
  }
  /** a clear place at its flank to step down to */
  /** Cross at clearance height, then lower the rider. Sample the floor under the capsule's rounded ends. */
  private clearExit(u: Unit, x: number, y: number, z: number) {
    const w = this.w, dx = x - u.x, dy = y - u.y, d = hyp(dx, dy), r = 0.4, h = 1.7
    const feet = z + 0.03, high = Math.max(feet, u.z) + 0.04
    if (w.solids.blocked(u.x, u.y, x, y, high, r, 0, h) || w.solids.blocked(x, y, x, y, feet, r, 0, high - feet + h)) return false
    for (const o of w.around(u.x, u.y, d + 2)) {
      if (o === u || o.id === u.on) continue
      const a = o.x - u.x, b = o.y - u.y, t = Math.max(0, Math.min(1, (a * dx + b * dy) / (d * d)))
      const radius = r + (o.on ? MOUNT.radius : o.r.r), bottom = o.z + o.jump
      if (bottom + 1.7 > high && bottom < high + h && hyp(a - dx * t, b - dy * t) < radius) return false
      if (bottom + 1.7 > feet && bottom < high + h && hyp(o.x - x, o.y - y) < radius) return false
    }
    const n = Math.ceil(d / 0.18)
    for (let i = 1; i <= n; i++) {
      const X = u.x + dx * i / n, Y = u.y + dy * i / n, gate = w.temples.at(X, Y)
      if (gate && w.temples.panel(gate.b, gate.x, gate.z, high + h / 2, r)) return false
      for (const side of [0, -0.32, 0.32]) {
        const t = w.roofs.under(X + side * dy / d, Y - side * dx / d, high), round = side ? 0.16 : 0
        if (t.z > (i === n ? feet : high) + round || t.lid < high + h - round) return false
      }
    }
    return true
  }
  private exit(u: Unit) {
    const w = this.w, n = w.nav, c = cos(u.yaw), s = sin(u.yaw)
    for (const lat of [1.55, 1.3]) for (const al of [0, -0.55, 0.55, -1, 1]) for (const side of [1, -1]) {
      const x = u.x + s * side * lat + c * al, y = u.y - c * side * lat + s * al, k = n.cell(x, y)
      const floor = w.roofs.under(x, y, u.z), prop = w.solids.above(x, y, u.z + 0.48, 0.4).top
      const z = Math.max(prop, floor.z)
      if (floor.raw || z - u.z > 0.48 || z - u.z < -0.78 || w.map.water(x, y) - z > 1.1 || z + 1.7 > floor.lid) continue
      if (!floor.b && prop < z && !n.free(k)) continue
      if (!this.clearExit(u, x, y, z)) continue
      return { x, y, z, roof: floor.b?.id ?? 0, prop: prop > floor.z }
    }
    return null
  }
  down(u: Unit): boolean {
    if (!u.on || u.jump > 0 || this.flying(u)) return false
    const at = this.exit(u)
    if (!at) { this.w.emit({ e: 'note', team: u.team, text: 'No room to dismount. Move to a clear spot.', bad: true }); return false }
    this.leave(u); u.x = at.x; u.y = at.y; u.z = at.z; u.roof = at.roof; u.prop = at.prop; u.homeX = u.x; u.homeY = u.y
    if (!u.ctrl) this.w.give(u, { t: 'idle' })
    return true
  }
  /** parts the two where they are: a fall, a gangplank, a death */
  leave(u: Unit) {
    const w = this.w, m = this.mountOf(u)
    u.on = 0; u.vx = u.vy = 0
    if (!m) return
    m.under = 0; m.roof = u.roof; m.prop = u.prop; u.peak = undefined; m.x = u.x; m.y = u.y; m.z = u.z; m.yaw = u.yaw; m.vx = m.vy = 0; m.homeX = m.x; m.homeY = m.y; m.jump = 0; m.vz = 0; w.give(m, { t: 'idle' })
    w.emit({ e: 'beast', what: 'dismount', team: u.team, x: u.x, y: u.y, z: u.z, id: u.id, kind: m.kind })
  }
  /** someone fell: a rider leaves an empty saddle, a mount drops its rider on his feet */
  fallen(u: Unit) {
    const w = this.w
    if (u.on) this.leave(u)
    if (u.under) {
      const r = w.unit(u.under), was = u.fly?.air
      u.under = 0
      if (r) {
        r.on = 0; r.vx = r.vy = 0
        const t = w.roofs.under(r.x, r.y, r.z), g = t.z, k = w.nav.cell(r.x, r.y)
        r.roof = t.b && !t.raw ? t.b.id : 0
        if (was && r.z > g) { r.jump = r.z - g; r.vz = Math.min(0, u.fly!.vz) }
        if (r.roof) r.z = g
        else if (!w.nav.free(k) || w.nav.region[k] !== w.region) { const q = w.nav.near(r.x, r.y, w.region); if (q >= 0) { r.x = w.nav.cx(q); r.y = w.nav.cy(q) } }
        if (!r.roof) r.z = w.map.stand(r.x, r.y); r.homeX = r.x; r.homeY = r.y
      }
    }
    if (u.kind === 'lion') w.emit({ e: 'beast', what: 'death', team: u.team, x: u.x, y: u.y, z: u.z, id: u.id })
  }

  // ---------------------------------------------------------------- the lion in the air
  /** Space: a leap from the ground, a wingbeat in the air. Horses only leap. */
  tap(u: Unit) {
    const m = u.r.mount ? u : this.mountOf(u), f = m?.fly
    if (!m) return
    if (!f) { if (u.jump <= 0) { u.peak = u.z; u.vz = MOUNT.horseJump; u.jump = 1e-6 } return }
    if (!f.air) { f.air = true; f.vz = MOUNT.jump; f.peak = u.z; f.flaps = MOUNT.flaps; f.tap = f.clock; f.powered = false; f.stroke = 2; f.queued = false } else if (f.flaps > 0) { f.powered = true; if (f.stroke >= MOUNT.beat) f.stroke = 0; else f.queued = true }
  }
  /** over a brink: true if the lion may go there (and it falls, if there is nothing under it) */
  hop(u: Unit, x: number, y: number): boolean {
    const l = u.fly ? u : this.mountOf(u), f = l?.fly, n = this.w.nav, k = n.cell(x, y)
    if (!f || !u.ctrl || n.solid[k]) return false
    const dz = this.w.map.stand(x, y) - u.z
    if (dz > MOUNT.step) return false
    if (dz >= -MOUNT.step) return n.free(k)
    return this.over(u)
  }
  winged(u: Unit) { return !!(u.fly || this.mountOf(u)?.fly) }
  /** the ground ends under the Lion's paws: it is in the air (false: he has no wings under him) */
  over(u: Unit): boolean {
    const f = (u.fly ? u : this.mountOf(u))?.fly
    if (!f) return false
    f.air = true; f.vz = 0; f.tap = -1; f.powered = false; f.peak = u.z; f.stroke = 2; u.jump = 0
    return true
  }
  /** one step of flight; `u` drives (the rider, or the lion by itself) */
  fly(u: Unit, l: Unit) {
    const w = this.w, f = l.fly!, c = u.ctrl, up = !!c && (c.k & 1) !== 0, down = !!c && (c.k & 2) !== 0
    const held = f.clock - f.tap
    if (up && !down && !f.powered && f.tap >= 0 && held >= 0.27) this.tap(u)
    f.peak = Math.max(f.peak, u.z)
    // the leap keeps its arc to the top, then the wings open; off a ledge it falls until it is told to fly
    if (down || (f.tap >= 0 && f.vz <= 0)) f.powered = true
    const was = this.limit(f), z0 = u.z, top = (x: number, y: number) => w.roofs.under(x, y, z0)
    u.roof = 0; u.prop = false
    let brake = 27.5
    if (f.powered) {
      if (down) { f.queued = false; f.stroke = 2 }
      if (f.flaps > 0 && f.stroke >= MOUNT.beat && (f.queued || (up && !down))) { f.stroke = 0; f.queued = false }
      if (f.stroke === 0) { f.flaps--; w.emit({ e: 'beast', what: 'flap', x: u.x, y: u.y, z: u.z, id: l.id, team: u.team }) }
      f.stroke += DT
      const p = smooth(0.04, 0.24, f.stroke) - smooth(0.38, MOUNT.beat, f.stroke)
      const to = up && (f.flaps > 0 || f.stroke < MOUNT.beat) ? 4.5 + 4.05 * p : mix(-MOUNT.sink, 7.9, p)
      if (down) {
        if (!f.diving) { f.top = u.z; f.dive = 0 }
        f.top = Math.max(f.top, u.z); f.pull = 0
        f.vz += (-21.275 - f.vz) * DIVE
        if (f.vz < -MOUNT.sink) f.dive = Math.min(2, f.dive + DT)
      }
      const charge = 1 - sq(1 - f.dive / 2)
      if (down) {
        // the fall is turned into speed along the ground
        f.boost = Math.max(f.boost, charge); brake = 0
        const gain = this.limit(f) - was, v = hyp(u.vx, u.vy)
        if (gain > 0 && v > 0.01) { u.vx += (u.vx / v) * gain; u.vy += (u.vy / v) * gain }
      } else {
        if (f.diving) {
          f.age = 0; f.relBoost = f.boost; f.relVz = f.vz
          if (f.relVz < -MOUNT.sink && charge > 0) {
            const carry = Math.min(1, hyp(u.vx, u.vy) / was), drop = Math.max(0, f.top - u.z)
            f.turn = 0.26 + 0.36 * charge; f.climb = 0.4 + 1.3 * charge
            f.pull = Math.min(37.5 * charge, (2 * drop * mix(0.53, 0.72, carry)) / (f.turn + f.climb))
          }
        }
        const coast = 0.85 + 1.75 * f.relBoost
        f.age = Math.min(f.age + DT, coast)
        f.boost = f.relBoost * (1 - smooth(0, coast, f.age))
        brake = mix(27.5, 0.9, smooth(0, 0.25, f.relBoost) * (1 - smooth(0.45 * coast, coast, f.age)))
        if (f.stroke < MOUNT.beat) f.pull = 0
        if (f.pull > 0) {
          const t = f.age - 0.5 * DT
          f.vz = t < f.turn ? mix(f.relVz, f.pull, smooth(0, f.turn, t)) : mix(f.pull, -MOUNT.sink, smooth(f.turn, f.turn + f.climb, t))
          if (f.age >= f.turn + f.climb) f.pull = 0
        } else f.vz += (to - f.vz) * (to > f.vz ? UP : DOWN)
      }
      f.diving = down
    } else f.vz -= MOUNT.fall * DT

    // along the ground: pushed the way he steers, braked when he lets go
    const m = c ? hyp(c.x, c.y) : 0, most = this.limit(f)
    let v = hyp(u.vx, u.vy)
    if (m > 0.2) {
      u.vx += c!.x * 24 * DT; u.vy += c!.y * 24 * DT
      const n = hyp(u.vx, u.vy), cap = Math.max(most, v - brake * DT)
      if (n > cap) { u.vx *= cap / n; u.vy *= cap / n }
      u.yaw = wrap(u.yaw + Math.max(-7 * DT, Math.min(7 * DT, wrap(atan2(u.vy, u.vx) - u.yaw))))
    } else if (v > 0) { const n = Math.max(0, v - brake * DT); u.vx *= n / v; u.vy *= n / v; v = n }
    const H = w.map.half - 8, go = (x: number, y: number) => {
      // (his shoulders keep off a wall, not only his middle)
      const s = 0.8 / Math.max(1e-6, hyp(x - u.x, y - u.y))
      if (Math.abs(x) > H || Math.abs(y) > H || w.solids.blocked(u.x, u.y, x, y, u.z, MOUNT.radius) || top(x, y).z > u.z + 0.5 || top(x + (x - u.x) * s, y + (y - u.y) * s).z > u.z + 1) return false
      u.x = x; u.y = y; return true
    }
    const dx = u.vx * DT, dy = u.vy * DT
    if ((dx || dy) && !go(u.x + dx, u.y + dy)) { if (go(u.x + dx, u.y)) u.vy = 0; else if (go(u.x, u.y + dy)) u.vx = 0; else u.vx = u.vy = 0 }
    const t = top(u.x, u.y)
    const a = w.solids.above(u.x, u.y, u.z, MOUNT.radius)
    if (a.top > t.z) { t.z = a.top; t.b = null }
    t.lid = Math.min(t.lid, a.lid - 1.9)
    u.z += (f.vz + (f.powered ? 0 : MOUNT.fall * DT / 2)) * DT; if (u.z > t.lid && f.vz > 0) { u.z = Math.max(z0, t.lid); f.vz = 0 }
    if (u.z <= t.z && f.vz <= 0 && a.top === t.z) { u.z = t.z; u.prop = true; this.ground(u, l, f, f.peak - t.z) }
    else this.land(u, l, f, t)
    u.homeX = u.x; u.homeY = u.y
  }
  private limit(f: Fly) { return f.air ? MOUNT.speed * MOUNT.air * mix(1.2, 1.8, f.boost) : MOUNT.speed }
  private land(u: Unit, l: Unit, f: Fly, t: Under) {
    const w = this.w, n = w.nav, k = n.cell(u.x, u.y)
    if (!n.free(k) && !t.b && w.map.deck(u.x, u.y) === null) {
      const lv = w.map.water(u.x, u.y)
      if (lv > -50 && u.z <= lv - 0.2) {
        // in deep water: after a moment it is back on the last dry ground it stood on
        if (f.wet === 0) w.emit({ e: 'splash', x: u.x, y: u.y, z: lv, team: u.team })
        u.z = lv - 0.2; f.vz = Math.max(0, f.vz); f.wet += DT
        if (f.wet >= 0.7) { u.x = f.sx; u.y = f.sy; u.z = w.map.stand(f.sx, f.sy); u.vx = u.vy = 0; this.ground(u, l, f, 0) }
        return
      }
    }
    f.wet = 0
    if (u.z > t.z || f.vz > 0) return
    const drop = f.peak - t.z
    u.z = t.z
    // (a roof bears it; what is still being built does not)
    if (t.b && !t.raw) { u.roof = t.b.id; this.ground(u, l, f, drop); return }
    if (t.b) { const a = u.x - t.b.cx, b = u.y - t.b.cy, d = Math.max(0.1, hyp(a, b)); u.x += (a / d) * 6 * DT; u.y += (b / d) * 6 * DT; f.vz = 0; return }
    if (n.free(k)) { this.ground(u, l, f, drop); return }
    // among a cliff's stones: it slides to the nearest clear ground no higher than it is
    for (let d = 0.6; d < 5; d += 0.6) for (let i = 0; i < 12; i++) {
      const X = u.x + cos(i * 0.5235987755982988) * d, Y = u.y + sin(i * 0.5235987755982988) * d
      if (!n.free(n.cell(X, Y)) || w.map.stand(X, Y) > t.z + 0.6) continue
      const s = Math.min(1, 0.3 / d); u.x += (X - u.x) * s; u.y += (Y - u.y) * s; f.vz = -1; return
    }
    // a slope too steep to stand on: it slides to the lowest side
    let lo = t.z - 0.05, x = 0, y = 0
    for (let i = 0; i < 8; i++) { const a = i * 0.7853981633974483, X = u.x + cos(a) * 0.9, Y = u.y + sin(a) * 0.9, z = w.roofs.under(X, Y, u.z).z; if (z < lo) { lo = z; x = X; y = Y } }
    if (lo < t.z - 0.05) { u.x += (x - u.x) * 0.35; u.y += (y - u.y) * 0.35; f.vz = -3 } else this.ground(u, l, f, drop)
  }
  private ground(u: Unit, l: Unit, f: Fly, drop: number) {
    f.air = f.powered = f.diving = f.queued = false; f.vz = 0; f.dive = f.boost = f.relBoost = f.pull = 0; f.tap = -1; f.stroke = 2; f.wet = 0; f.flaps = MOUNT.flaps
    this.w.emit({ e: 'beast', what: 'land', x: u.x, y: u.y, z: u.z, id: l.id, team: u.team, drop: Math.max(0, drop) })
  }

  // ---------------------------------------------------------------- the pounce
  /** the rider's left hand: it springs at what stands before it */
  pounce(u: Unit) { const l = u.fly ? u : this.mountOf(u); if (l && l.cool <= 0 && l.swing < 0) this.spring(l, u, 0, MOUNT.travel) }
  private spring(l: Unit, u: Unit, swipe: number, travel: number) {
    const f = l.fly!
    f.swipe = swipe; l.swing = 0; l.struck = false; l.cool = MOUNT.pounce
    const e = this.prey(l, u, true)
    if (e) travel = Math.min(travel, Math.max(0, hyp(e.x - u.x, e.y - u.y) - MOUNT.stop))
    f.tx = cos(u.yaw) * travel; f.ty = sin(u.yaw) * travel
    this.w.emit({ e: 'beast', what: 'pounce', x: u.x, y: u.y, z: u.z, id: l.id, team: u.team })
  }
  private prey(l: Unit, u: Unit, ahead: boolean): Unit | null {
    let best: Unit | null = null, d = MOUNT.reach
    const a = u.yaw + l.fly!.swipe, c = cos(a), s = sin(a)
    for (const e of this.w.around(u.x, u.y, MOUNT.reach, 1 - l.team)) {
      const x = e.x - u.x, y = e.y - u.y, z = e.z + e.jump - u.z - u.jump, q = hyp(x, y, z), flat = hyp(x, y)
      if (q > d || Math.abs(z) > 1.4 || (ahead && (x * c + y * s) < 0.64 * flat)) continue
      if (this.w.lines.trace(u.x, u.y, u.z + u.jump + 0.85, x, y, z)) continue
      d = q; best = e
    }
    return best
  }
  /** the ridden lion's own claws, and its voice */
  private claws(l: Unit, u: Unit) {
    const f = l.fly!, w = this.w
    if (l.under) l.cool = Math.max(0, l.cool - DT)
    f.scan -= DT
    if (!l.ctrl && l.swing < 0 && f.scan <= 0 && l.cool <= 0) { f.scan = 0.2; const e = this.prey(l, u, false); if (e) this.spring(l, u, wrap(atan2(e.y - u.y, e.x - u.x) - u.yaw), 0) }
    if (l.swing >= 0) {
      const old = l.swing; l.swing += DT
      if (old < MOUNT.contact && (f.tx || f.ty)) { const s = smooth(0.105, MOUNT.contact, l.swing) - smooth(0.105, MOUNT.contact, old); if (!w.nudge(u, f.tx * s, f.ty * s, f.air)) f.tx = f.ty = 0 }
      if (!l.struck && l.swing >= MOUNT.contact) { l.struck = true; const e = this.prey(l, u, true); if (e) { w.hurt(e, MOUNT.damage, l.team, l.id); w.emit({ e: 'hit', x: e.x, y: e.y, z: e.z + 1.1 }) } }
      if (l.swing > 1) l.swing = -1
    }
  }

  // ---------------------------------------------------------------- each step, after the troops
  tick() {
    const w = this.w
    this.prayers()
    for (const l of w.units) {
      if (!l.r.mount || l.dead) continue
      const u = l.under ? w.unit(l.under) : null, d = u ?? l, f = l.fly
      if (l.under && !u) l.under = 0
      if (f) {
        if (u || l.ctrl) {
          this.claws(l, d)
          if (f.clock < 0.22 && f.clock + DT >= 0.22) w.emit({ e: 'beast', what: 'summon', x: d.x, y: d.y, z: d.z, id: l.id, team: l.team })
          f.clock += DT
        }
        if (!f.air) { const k = w.nav.cell(d.x, d.y); if (w.nav.free(k) && w.nav.region[k] === w.region) { f.sx = d.x; f.sy = d.y } }
      }
      if (u && !f && u.peak !== undefined) {
        u.peak = Math.max(u.peak, u.z + u.jump)
        if (!u.jump) { w.emit({ e: 'beast', what: 'land', x: u.x, y: u.y, z: u.z, id: l.id, team: u.team, drop: u.peak - u.z }); u.peak = undefined }
      }
      if (u) { l.x = u.x; l.y = u.y; l.z = u.z; l.yaw = u.yaw; l.vx = u.vx; l.vy = u.vy; l.jump = u.jump; l.vz = u.vz; l.roof = u.roof; l.homeX = l.x; l.homeY = l.y }
    }
  }
}
export const isMount = (k: UnitKind) => k === 'horse' || k === 'lion'
