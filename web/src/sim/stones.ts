// The stone throwers, after VLCatapult.cpp, VLCatapultTower.cpp and VLSiege.cpp: a catapult never goes looking for a fight,
// it turns slowly, holds its stone until it faces its mark, and what it throws takes its time and does not lead.
import { atan2, cos, hyp, sin } from '../core/det.ts'
import { BUILDINGS, RULES, type Level } from '../core/rules.ts'
import type { Mark } from './fleet.ts'
import { DT, turn, wrap, type Building, type Unit, type World } from './world.ts'

const RAD = Math.PI / 180
export const STONE = {
  /** degrees a second it turns, and how far off its mark it may be when it looses */
  turn: 75 * RAD, towerTurn: 70 * RAD, facing: 6 * RAD, towerFacing: 5 * RAD, towerWind: 1.5,
  /** rolling into reach it halts at this share of it (a troop may walk on; a wall does not); backing off, so far beyond its least distance */
  near: 0.9, nearWall: 0.93, beyond: 1, scatter: 1.6,
  blast: 3.75, core: 1.5, towerBlast: 6, towerCore: 2.4, towerWalls: 2, rise: 4.5,
}
export const flight = (d: number) => 1.4 + d / 28
export const arcOf = (d: number) => 2.2 + 0.26 * d

export class Stones {
  private w: World
  /** those rolling into reach of a mark, those backing off from one too near */
  private coming = new Set<number>(); private away = new Set<number>()
  constructor(w: World) { this.w = w }

  private gap(u: Unit, m: Mark) { return 'plan' in m ? this.w.fleet.dist(m, u.x, u.y) : 'level' in m ? this.w.gapTo(m, u.x, u.y) : hyp(m.x - u.x, m.y - u.y) }
  /** how far it throws at that one: farther downhill */
  private far(u: Unit, m: Mark) { return this.w.reach(u.r.reach, u.z, 'plan' in m ? 0 : m.z) }
  private can(u: Unit, m: Mark) { const d = this.gap(u, m); return d >= u.r.min && d <= this.far(u, m) && ('plan' in m ? this.w.spots1(u.team, m.x, m.y) : 'level' in m ? m.known[u.team] : !m.rider && this.w.sees(u.team, m)) }
  /** who struck it last, else the nearest building, ship or troop it can throw at from where it stands */
  find(u: Unit): number {
    const w = this.w
    if (u.stance === 'hold' && u.order.t === 'idle' && u.aimAt) return 0
    const by = w.time - u.hurtAt < 4 ? w.mark(u.hurtBy) : null
    if (by && by.team !== u.team && this.can(u, by)) return by.id
    let best = 0, bd = 1e9
    for (const b of w.buildings) if (b.team !== u.team && this.can(u, b)) { const d = this.gap(u, b); if (d < bd) { bd = d; best = b.id } }
    if (best) return best
    for (const s of w.ships) if (s.team !== u.team && !s.dead && this.can(u, s)) { const d = this.gap(u, s); if (d < bd) { bd = d; best = s.id } }
    if (best) return best
    for (const e of w.around(u.x, u.y, u.r.reach * 1.3, 1 - u.team)) if (e.kind !== 'horse' && e.z - u.z <= 15 && this.can(u, e)) { const d = hyp(e.x - u.x, e.y - u.y) + (hyp(e.vx, e.vy) > 0.6 ? 15 : 0); if (d < bd) { bd = d; best = e.id } }
    return best
  }
  /** its step while it has something to throw at; false: it has not, and goes about its orders */
  step(u: Unit): boolean {
    const w = this.w, r = u.r, o = u.order, winding = u.swing >= 0 && !u.struck
    let mark: Mark | null = null, spot: { x: number; y: number } | null = null, told = false
    if (u.aimAt && o.t === 'idle') {
      const a = u.aimAt, b = a.on ? w.mark(a.on) : null
      if (a.on && !b) { u.aimAt = null; return false }
      mark = b; spot = b ? null : a; told = true
    } else if (o.t === 'dummy') {
      spot = w.practice.spot(o.b, o.i); told = true
      if (!spot) { u.swing = -1; w.next(u); return false }
    } else if (o.t === 'attack') {
      mark = w.mark(o.id); told = !!mark && !('r' in mark)
      if (!mark || mark.team === u.team || ('r' in mark && (mark.rider || !w.sees(u.team, mark))) || ('plan' in mark && !w.spots1(u.team, mark.x, mark.y))) { u.swing = -1; w.next(u); return false }
    } else if (o.t === 'idle' || o.t === 'amove') {
      if ((w.tick + u.look) % 8 === 0) u.target = this.find(u)
      mark = w.mark(u.target)
      // (of its own accord it never moves for a mark; one it is already winding for gets its stone)
      if (mark && !winding && !this.can(u, mark)) { mark = null; u.target = 0 }
    }
    if (!mark && !spot) { if (u.swing >= 0) u.swing = -1; this.away.delete(u.id); this.coming.delete(u.id); return false }
    const at = spot ?? this.point(u, mark!), d = spot ? hyp(at.x - u.x, at.y - u.y) : this.gap(u, mark!), yaw = atan2(at.y - u.y, at.x - u.x)
    const far = spot ? w.reach(r.reach, u.z, w.map.stand(spot.x, spot.y)) : this.far(u, mark!)
    let gx = 0, gy = 0, want = 0
    if (!winding) {
      if (d < r.min) { this.coming.delete(u.id); if (told) this.away.add(u.id) } else if (d >= r.min + STONE.beyond || !told) this.away.delete(u.id)
      if (o.t !== 'attack' && !spot && !u.aimAt) this.coming.delete(u.id); else if (d > far) this.coming.add(u.id); else if (d <= far * (told ? STONE.nearWall : STONE.near)) this.coming.delete(u.id)
      if (this.away.has(u.id)) { u.swing = -1; gx = u.x - at.x; gy = u.y - at.y; want = r.walk } else if (this.coming.has(u.id)) {
        // (at a catapult's pace, whoever it marches with)
        u.swing = -1
        const v = w.follow(u, w.wayToMark(mark, at.x, at.y, u), at.x, at.y)
        if (v) { gx = v[0] - u.x; gy = v[1] - u.y; want = r.walk }
      } else if (d < r.min) { w.travel(u, 0, 0, 0); return true }      // (a troop come this close: it holds, and throws again once he is off)
    }
    if (want) u.yaw = turn(u.yaw, atan2(gy, gx), STONE.turn * DT)
    else {
      u.yaw = turn(u.yaw, yaw, STONE.turn * DT); u.aimYaw = yaw
      const faces = Math.abs(wrap(u.yaw - yaw)) < STONE.facing
      if (u.swing < 0) { if (faces && u.cool <= 0 && d >= r.min) { u.swing = 0; u.struck = false } } else {
        if (!u.struck && u.swing + DT >= r.hitAt && !faces) { /* it waits until it faces it again */ } else u.swing += DT
        if (!u.struck && u.swing >= r.hitAt) { u.struck = true; this.throwAt(u, at.x, at.y, d) }
        if (u.swing > r.hitAt + 0.4) { u.swing = -1; u.cool = r.every - r.hitAt - 0.4 }
      }
    }
    if (o.t !== 'amove') { u.homeX = u.x; u.homeY = u.y }
    w.travel(u, gx, gy, want)
    return true
  }
  /** a building is struck a little inside its nearest wall */
  private point(u: Unit, m: Mark): { x: number; y: number } {
    if ('plan' in m) { const p = this.w.fleet.aim(m, u.x, u.y); return { x: p[0], y: p[1] } }
    if (!('level' in m)) return m
    const d = hyp(m.cx - u.x, m.cy - u.y), g = this.w.gapTo(m, u.x, u.y), k = d > 0.01 ? Math.min(1, (g + 4.5) / d) : 1
    return { x: u.x + (m.cx - u.x) * k, y: u.y + (m.cy - u.y) * k }
  }
  private throwAt(u: Unit, x: number, y: number, d: number) {
    const w = this.w, a = w.random() * 6.283185307179586, off = STONE.scatter * (0.5 + 0.5 * Math.min(1, d / u.r.reach)) * Math.sqrt(w.random())
    w.stone(u.team, u.x + cos(u.yaw) * 0.6, u.y + sin(u.yaw) * 0.6, u.z + 3, x + cos(a) * off, y + sin(a) * off, u.r.dmg, u.r.vsBuilding, u.id)
    w.emit({ e: 'catapult', x: u.x, y: u.y, z: u.z + 2 })
  }

  /** in a player's hands: it turns toward where he drives it, and a click throws one stone where he looks */
  drive(u: Unit) {
    const w = this.w, c = u.ctrl!, r = u.r, m = hyp(c.x, c.y)
    if (c.hit && u.swing < 0 && u.cool <= 0) { u.swing = 0; u.struck = false; u.aimYaw = c.yaw; const z = c.aim?.[2] ?? w.map.stand(u.x + cos(c.yaw) * c.far, u.y + sin(c.yaw) * c.far); u.aimFar = Math.min(w.reach(r.reach, u.z, z), Math.max(r.min, c.far)) }
    if (u.swing >= 0) {
      u.yaw = turn(u.yaw, u.aimYaw, STONE.turn * DT)
      const faces = Math.abs(wrap(u.yaw - u.aimYaw)) < STONE.facing
      if (u.struck || u.swing + DT < r.hitAt || faces) u.swing += DT
      if (!u.struck && u.swing >= r.hitAt) { u.struck = true; this.throwAt(u, u.x + cos(u.aimYaw) * u.aimFar, u.y + sin(u.aimYaw) * u.aimFar, u.aimFar) }
      if (u.swing > r.hitAt + 0.4) { u.swing = -1; u.cool = r.every - r.hitAt - 0.4 }
    } else if (m > 0.1) u.yaw = turn(u.yaw, atan2(c.y, c.x), STONE.turn * DT)
    // (it rolls the way it faces; until it has come round it only turns)
    const k = m > 0.1 && u.swing < 0 ? Math.max(0, cos(wrap(atan2(c.y, c.x) - u.yaw))) : 0
    w.travel(u, cos(u.yaw), sin(u.yaw), k > 0.2 ? (c.run ? r.run : r.walk) * k : 0)
    u.homeX = u.x; u.homeY = u.y
  }

  // ---------------------------------------------------------------- the Catapult Tower
  /** worth the most: a crowd (three men together outweigh a building), a ship, a building or a site */
  private towerMark(b: Building, L: Level): number {
    const w = this.w, near: Unit[] = []
    for (const u of w.units) if (u.team !== b.team && !u.dead && !u.rider && u.kind !== 'horse' && hyp(u.x - b.cx, u.y - b.cy) <= L.range! * 1.3 && w.sees(b.team, u)) near.push(u)
    let best = 0, bs = 0
    for (const u of near) {
      const d = hyp(u.x - b.cx, u.y - b.cy)
      if (d < RULES.catMin || d > w.reach(L.range!, b.z, u.z)) continue
      let n = 0
      for (const q of near) if (hyp(q.x - u.x, q.y - u.y) <= STONE.towerBlast * 0.7) n++
      const s = 100 * Math.min(8, n) - 0.4 * d - (hyp(u.vx, u.vy) > 0.6 ? 15 : 0) + (u.id === b.target ? 60 : 0)
      if (s > bs) { bs = s; best = u.id }
    }
    for (const s of w.ships) { if (s.team === b.team || s.dead || !w.spots1(b.team, s.x, s.y)) continue; const d = w.fleet.dist(s, b.cx, b.cy), q = 250 - 0.4 * d; if (d >= RULES.catMin && d <= w.reach(L.range!, b.z, 0) && q > bs) { bs = q; best = s.id } }
    for (const q of w.buildings) { if (q.team === b.team || !q.known[b.team]) continue; const d = w.gapTo(q, b.cx, b.cy), s = 220 - 0.4 * d; if (d >= RULES.catMin && d <= w.reach(L.range!, b.z, q.z) && s > bs) { bs = s; best = q.id } }
    return best
  }
  tower(b: Building, L: Level) {
    const w = this.w, forced = b.aim && w.inAim(b, b.aim.x, b.aim.y) ? b.aim : null
    if (!forced && (((w.tick + b.id) % 10 === 0 && b.wind <= STONE.towerWind * 0.5) || (b.target && !w.mark(b.target)))) b.target = this.towerMark(b, L)
    const m = forced ? (forced.on ? w.mark(forced.on) : null) : w.mark(b.target)
    if (!m && !forced) { b.target = 0; b.wind = 0; return }      // (a wind-up given up: the arm is let up again)
    let x = forced?.x ?? 0, y = forced?.y ?? 0
    if (m && 'level' in m) { const d = hyp(m.cx - b.cx, m.cy - b.cy), k = Math.min(1, (w.gapTo(m, b.cx, b.cy) + 4.5) / Math.max(d, 0.01)); x = b.cx + (m.cx - b.cx) * k; y = b.cy + (m.cy - b.cy) * k } else if (m) { x = m.x; y = m.y }
    const yaw = atan2(y - b.y, x - b.x)
    b.face = turn(b.face, yaw, STONE.towerTurn * DT)
    // come round to it, the arm is wound down to its catch (CatTowerWindUp), then let go: a shot every 8 s
    const faces = Math.abs(wrap(b.face - yaw)) <= STONE.towerFacing
    if (b.cool > 0) return
    if (!b.wind) { if (!faces) return; w.emit({ e: 'winding', x: b.x, y: b.y, z: b.z + BUILDINGS.cattower.muzzle! }) }
    b.wind += DT
    if (b.wind < STONE.towerWind || !faces) return
    let d = hyp(x - b.x, y - b.y)
    if (m && 'r' in m) { const T = flight(d), l = hyp(m.vx, m.vy) * T, k = l > 26 ? 26 / l : 1; x += m.vx * T * k; y += m.vy * T * k; d = hyp(x - b.x, y - b.y); if (d < RULES.catMin && d > 0.01) { x = b.x + ((x - b.x) / d) * RULES.catMin; y = b.y + ((y - b.y) / d) * RULES.catMin; d = RULES.catMin } }
    const a = w.random() * 6.283185307179586, off = STONE.scatter * (0.5 + 0.5 * Math.min(1, d / L.range!)) * Math.sqrt(w.random()), z = b.z + BUILDINGS.cattower.muzzle!
    w.stone(b.team, b.x, b.y, z, x + cos(a) * off, y + sin(a) * off, L.dmg!, STONE.towerWalls, b.id)
    w.emit({ e: 'catapult', x: b.x, y: b.y, z }); b.cool = L.every! - STONE.towerWind; b.wind = 0
  }
}
