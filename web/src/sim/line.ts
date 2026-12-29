// A bow's line of fire, after VLArcherCombat.cpp (ClearShot, LineOfFire, OnBlocked, FindClearSpot): the arrow's own arc is looked
// along before she reaches for one. Something in the way: she steps to where the way is clear, or lets that foe be for a while.
// Also what an arrow meets besides men and hulls: the ground, any side's walls, trunks, and what stands about on the map.
import { atan2, cos, hyp, sin } from '../core/det.ts'
import { TOPS } from './tops.data.ts'
import { BUILDINGS, type BuildingKind } from '../core/rules.ts'
import type { Mark } from './fleet.ts'
import { DUMMY, dummiesOf } from './dummies.ts'
import { arcOf } from './hands.ts'
import type { Building, Shot, Unit, World } from './world.ts'

export const LINE = {
  /** an arrow strays so far from its arc; what it meets so near its mark is the mark; where the bow is held */
  thick: 0.15, slack: 1, bow: 1.35,
  /** looked at again after so long; on her way; when the string was let down */
  retry: 0.7, walking: 0.4, down: 0.3,
  /** so many walks for a clear line before she has shot again; a foe with none is let be for so long */
  walks: 3, giveUp: 6,
}
/** the steps she tries, nearest first: ahead towards him, across */
const STEPS = [3, 0, 0, 4.5, 0, -4.5, 6, 0, 4.5, 4.5, 4.5, -4.5, 0, 9, 0, -9, 10, 0, 8, 8, 8, -8, -5, 0, 15, 0, 0, 14, 0, -14, 22, 0]
const TURNS = [0, 30, -30, 60, -60], NEARER = [1, 0.75, 0.5]
/** what an arrow met */
export const FREE = 0, GROUND = 1, WALL = 2, TRUNK = 3, THING = 4, POST = 5
/** a watch tower's archers' floor (watch_tower.py: 10.5 m; the slab 8 m across, the shaft under it 6.4) */
export const LOOKOUT = BUILDINGS.tower.muzzle! - 1.35

export class Lines {
  private w: World
  /** the building met last */
  house: Building | null = null
  private near: Building[] = []
  /** the tops of the harbour structures and wells of the map, by the cell */
  readonly tops = new Map<number, number>()
  constructor(w: World) { this.w = w }

  /** makes ready for a stretch of a way: the buildings about it, but the one it comes out of */
  along(x0: number, y0: number, x1: number, y1: number, but = 0) {
    const w = this.w, L = this.near, x = (x0 + x1) / 2, y = (y0 + y1) / 2, R = hyp(x1 - x0, y1 - y0) / 2 + 20
    L.length = 0
    for (const b of w.buildings) if (b.id !== but && b.kind !== 'mine' && Math.abs(b.cx - x) < R && Math.abs(b.cy - y) < R) L.push(b)
  }
  /** a watch tower is open round its lookout: shaft, slab, two rails with air between them, corner piers, roof */
  private lookout(b: Building, x: number, y: number, z: number) {
    const c = cos(b.yaw), s = sin(b.yaw), dx = x - b.x, dy = y - b.y, p = Math.abs(dx * c + dy * s), q = Math.abs(dx * s - dy * c), m = Math.max(p, q), h = z - b.z
    if (h < 4) return m < (h < 1.5 ? 4.5 : 3.8)
    if (h < 9.5) return m < 3.2
    const inner = Math.min(p, q)
    if (inner >= 3.375 && m <= 4.25 && h <= 11.875) return true
    if (h < LOOKOUT) return m <= (h < 9.75 ? 3.2 : 4)
    // watch_tower.py: posts keep the central six metres open under the tie beams.
    if (inner >= 3 && m <= 3.5 && h <= 13.5) return true
    if (h <= 11.75 && m >= 3.625 && m <= 4 && (inner <= 0.125 || inner >= 1.5 && inner <= 1.75)) return true
    if (h <= 11.625 && m <= 3.875 && (m >= 3.625 && h >= 11.375 || m >= 3.75 && h >= 10.875 && h <= 11.125)) return true
    if (h < 13.5) return false
    if (h < 14) return m >= 3 && m <= 3.5
    if (h < 14.25) return m >= 2.75 && m <= 4.25
    if (h < 14.75) return m <= 4.25
    if (h < 17) return m <= 4 - 0.75 * Math.floor((h - 14.5) / 0.5)
    return h < 17.875 ? m <= (h < 17.375 ? 0.625 : 0.5) : h <= 20.625 && m <= (h < 18.125 || h >= 20.25 ? 0.25 : 0.125)
  }
  /** how high a building stands over that spot: a yard's fence is low, over a field there is only air */
  private top(b: Building, x: number, y: number) {
    const r = BUILDINGS[b.kind], T = TOPS[b.model]; if (!T) return r.h
    const c = cos(b.yaw), s = sin(b.yaw), dx = x - b.x, dy = y - b.y, i = Math.max(0, Math.min(T.n - 1, Math.floor(dx * c + dy * s - r.w[0]))), j = Math.max(0, Math.min(T.s.length / T.n - 1, Math.floor(dx * s - dy * c - r.d[0])))
    // (rails, sheaves and troughs: arrows pass over and between them)
    const h = (T.s.charCodeAt(j * T.n + i) - 48) / 4; return h < 1.4 ? Math.min(h, 0.8) : h
  }
  /** First contact with the map, shared by the crosshair, arrows and short sight checks. */
  trace(x: number, y: number, z: number, dx: number, dy: number, dz: number, but = 0, skipInside = false) {
    const w = this.w, n = Math.max(1, Math.ceil(hyp(dx, dy, dz) / 0.22)), p = w.solids.first(x, y, z, dx, dy, dz, skipInside)
    this.along(x, y, x + dx, y + dy, but)
    const posts: number[] = []
    for (const b of this.near) if (b.model === 'SM_BarracksYard') dummiesOf(b, posts)
    let skip = skipInside && !!this.at(x, y, z, 0, false)
    for (let i = 1; i <= n; i++) {
      const f = i / n
      if (p && f >= p.t) return { f: p.t, what: this.material(p.hit), wet: false }
      const X = x + dx * f, Y = y + dy * f, Z = z + dz * f, sea = w.map.water(X, Y)
      for (let j = 0; j < posts.length; j += 2) if (hyp(X - posts[j], Y - posts[j + 1]) < DUMMY.r) {
        const h = Z - w.map.stand(posts[j], posts[j + 1])
        if (h > 0 && h < DUMMY.h) return { f, what: POST, wet: false }
      }
      const what = this.at(X, Y, Z, 0, false), wet = Z < sea && sea > w.map.ground(X, Y)
      if (!what) skip = false
      if (wet || (what && !skip)) return { f, what: wet ? FREE : what, wet }
    }
    return null
  }
  private material(p: { portal: boolean; prop: number; tree: number }) {
    if (p.portal) {
      const [mx, my] = this.w.map.meta.props[p.prop].p
      for (const b of this.w.buildings) if (b.kind === 'mine' && hyp(b.x - mx, b.y - my) < 2) { this.house = b; return WALL }
    }
    return p.tree >= 0 ? TRUNK : THING
  }
  /** what stands at this point of the way */
  at(x: number, y: number, z: number, thick = 0, props = true): number {
    const w = this.w, k = w.nav.cell(x, y)
    if (z - thick <= w.map.ground(x, y)) return GROUND
    const temple = w.temples.at(x, y)
    if (temple && w.temples.panel(temple.b, temple.x, temple.z, z, thick)) { this.house = temple.b; return WALL }
    const over = w.inside.get(k)
    if (over?.done && over.inner.has(k) && this.near.includes(over) && w.roofs.cover(over, x, y, z)) { this.house = over; return WALL }
    if (w.nav.solid[k]) {
      for (const b of this.near) if ((b.kind === 'tower' && b.done ? this.lookout(b, x, y, z) : z < b.z + this.top(b, x, y) * Math.max(0.15, b.built)) && w.gapTo(b, x, y) <= 0) { this.house = b; return WALL }
      const top = this.tops.get(k)
      if (top !== undefined && z < top) return THING
    }
    const p = props && w.solids.ray(x, y, z, thick)
    if (p) return this.material(p)
    return FREE
  }
  /** is the arc from a bow there to that point free, or the first thing on it the mark itself (`from`: the tower she stands on) */
  clear(x: number, y: number, z: number, tx: number, ty: number, tz: number, speed: number, mark = 0, from = 0): boolean {
    const w = this.w, d = hyp(tx - x, ty - y), arc = arcOf(d, Math.max(0.02, d / speed)), n = Math.max(2, Math.ceil(d / 0.5)), b = mark ? w.building(mark) : null
    this.along(x, y, tx, ty, from)
    if (w.solids.ray(x, y, z, LINE.thick)) return false
    for (let i = 1; i < n; i++) {
      const f = i / n, px = x + (tx - x) * f, py = y + (ty - y) * f, pz = z + (tz - z) * f + 4 * arc * f * (1 - f)
      if (b && w.gapTo(b, px, py) <= 0) return true
      const m = this.at(px, py, pz, LINE.thick)
      if (m) return (m === WALL && this.house!.id === mark) || hyp(px - tx, py - ty, pz - tz) <= (m === GROUND ? 2.5 * LINE.slack : LINE.slack)      // (a flat shot at a spot grazes the ground before it)
    }
    return true
  }
  /** from where she stands, or from a spot, to that one */
  from(u: Unit, x: number, y: number, z: number, m: Mark): boolean {
    const p = this.point(m, x, y, this.told(u, m)), d = hyp(p[0] - x, p[1] - y) || 1
    return this.clear(x + ((p[0] - x) / d) * 0.2, y + ((p[1] - y) / d) * 0.2, z + LINE.bow, p[0], p[1], p[2], u.r.arrow, m.id)
  }
  sees(u: Unit, m: Mark) { return this.from(u, u.x, u.y, u.z + (u.on ? 0.5 : 0), m) }
  /** the same, to a spot of ground */
  over(u: Unit, x: number, y: number) { const d = hyp(x - u.x, y - u.y) || 1; return this.clear(u.x + ((x - u.x) / d) * 0.2, u.y + ((y - u.y) / d) * 0.2, u.z + (u.on ? 0.5 : 0) + LINE.bow, x, y, Math.max(0, this.w.map.stand(x, y)), u.r.arrow) }
  /** where an arrow at that one goes */
  private readonly P: [number, number, number] = [0, 0, 0]
  /** (told: ordered at the tower itself, she shoots at its walls; of her own accord, or sent at them, at the archers on it) */
  told(u: Unit, m: Mark) { const o = u.order; return o.t === 'attack' && o.id === m.id && !o.auto && !o.top }
  point(m: Mark, x: number, y: number, told = false) {
    const w = this.w, P = this.P
    if ('plan' in m) { const a = w.fleet.aim(m, x, y); P[0] = a[0]; P[1] = a[1]; P[2] = 1.2 }
    else if ('level' in m) {
      P[0] = m.cx; P[1] = m.cy; P[2] = m.z + Math.min(2.6, BUILDINGS[m.kind].h * 0.4)
      const c = m.kind === 'castle' ? w.nearCorner(m, x, y) : -1, g = c < 0 && !told ? this.guardOf(m, x, y) : -1
      if (c >= 0) { const p = w.cornerAt(m, c); P[0] = p.x; P[1] = p.y; P[2] = m.z + 4.2 }
      else if (g >= 0) { const p = w.guardAt(m, g); P[0] = p.x; P[1] = p.y; P[2] = m.z + LOOKOUT + 1 }
      else if (m.kind !== 'mine') this.face(m, x, y, P)
      else {
        const c = cos(m.yaw), s = sin(m.yaw), post = (x - m.x) * c + (y - m.y) * s < 0 ? -1.87 : 1.87
        P[0] = m.x + c * post; P[1] = m.y + s * post; P[2] = m.z + 1.45
      }
    } else { P[0] = m.x; P[1] = m.y; P[2] = m.z + 1 }
    return P
  }

  /** the wall that faces the bow, a little into it */
  private face(b: Building, x: number, y: number, P: [number, number, number]) {
    const h = this.w.half(b), c = cos(b.yaw), s = sin(b.yaw), dx = x - b.cx, dy = y - b.cy, u = dx * c + dy * s, v = -dx * s + dy * c, a = Math.max(-h.hw, Math.min(h.hw, u)), d = Math.max(-h.hd, Math.min(h.hd, v)), l = hyp(a, d) || 1, k = Math.max(0, 1 - 0.6 / l)
    P[0] = b.cx + (a * c - d * s) * k; P[1] = b.cy + (a * s + d * c) * k
    // (a field or a yard on this side: at its rails and its ground, not through the air over it)
    P[2] = Math.min(P[2], b.z + Math.max(0.5, this.top(b, P[0], P[1])))
  }
  /** the archer on a tower that is nearest */
  private guardOf(b: Building, x: number, y: number) { let g = -1, bd = 1e9; for (let i = 0; i < b.guards.length; i++) { const p = this.w.guardAt(b, i), d = hyp(p.x - x, p.y - y); if (d < bd - 1e-6) { bd = d; g = i } } return g }

  // ---------------------------------------------------------------- an arrow's end
  /** the archer on a foe's tower whose body this stretch of an arrow's way passes through, and where on it */
  guardOn(team: number, ax: number, ay: number, az: number, dx: number, dy: number, dz: number): { b: Building; i: number; f: number } | null {
    const w = this.w, l2 = dx * dx + dy * dy || 1e-9
    let out: { b: Building; i: number; f: number } | null = null
    for (const b of this.near) {
      if (b.team === team || !b.guards.length || Math.max(az, az + dz) < b.z + LOOKOUT - 0.2) continue
      for (let i = 0; i < b.guards.length; i++) {
        const p = w.guardAt(b, i), f = Math.max(0, Math.min(1, ((p.x - ax) * dx + (p.y - ay) * dy) / l2)), z = az + dz * f - b.z - LOOKOUT
        if (hyp(ax + dx * f - p.x, ay + dy * f - p.y) <= 0.6 && z > -0.2 && z < 2.1 && (!out || f < out.f)) out = { b, i, f }
      }
    }
    return out
  }
  hitGuard(s: Shot, b: Building, i: number, x: number, y: number, z: number) {
    const g = b.guards[i]; g.hp -= s.dmg
    if (g.hp <= 0) b.guards.splice(i, 1)
    this.w.touched(b, s.from); this.w.emit({ e: 'arrowHit', x, y, z })
  }
  /** it has struck something that stands: a foe's walls take harm (and what stands about within them), and it sticks there two seconds */
  strike(s: Shot, what: number, x: number, y: number, z: number, pitch: number) {
    const w = this.w, yaw = atan2(s.y1 - s.y0, s.x1 - s.x0)
    let b = what === WALL ? this.house : null
    if (!b) for (const q of this.near) if (q.team !== s.team && z < q.z + BUILDINGS[q.kind].h && w.gapTo(q, x, y) <= 0) { b = q; break }
    if (b && b.team !== s.team) { const c = b.kind === 'castle' ? w.cornerAlong(b, x, y, z, yaw, pitch) : -1; if (c >= 0) { w.hurtCorner(b, c, s.dmg * s.vsB); w.touched(b, s.from) } else w.hurtBuilding(b, s.dmg * s.vsB, s.team, s.from) }
    const wall = what === WALL && b
    w.emit({ e: 'stuck', x, y, z, yaw, pitch, team: s.team, from: s.from, ...(wall ? { b: wall.id } : {}) })
    w.emit({ e: 'arrowWood', x, y, z, kind: what === TRUNK || (wall && !STONE_WALLS.has(wall.kind)) ? 'wall' : 'ground' })
  }

  // ---------------------------------------------------------------- nothing but a wall before her
  /** did she find no line to that one a moment ago */
  blind(u: Unit, id: number) { const B = u.blind; for (let i = 0; i < B.length; i += 2) if (B[i] === id && this.w.time < B[i + 1]) return true; return false }
  private drop(u: Unit, id: number) { const B = u.blind, t = this.w.time; for (let i = B.length - 2; i >= 0; i -= 2) if (B[i + 1] <= t || B[i] === id) B.splice(i, 2); B.push(id, t + LINE.giveUp) }
  /** her line to that one (or that spot of ground) is blocked: she goes somewhere else, waits, or lets go. True: she lets go */
  blocked(u: Unit, m: Mark | null, spot: { x: number; y: number; z?: number } | null, told: boolean): boolean {
    const w = this.w, id = m?.id ?? 0
    u.cool = Math.max(u.cool, LINE.retry)
    if ((told || u.stance !== 'hold') && u.walks < LINE.walks && w.time >= u.lookAt && !(id && !told && this.blind(u, id))) {
      const p = m ? this.point(m, u.x, u.y) : spot ? [spot.x, spot.y, spot.z ?? w.map.stand(spot.x, spot.y)] as const : null, s = p && (this.step(u, p[0], p[1], p[2], id, told) ?? this.round(u, p[0], p[1], p[2], m, told))
      if (s) { u.walks++; u.spot = { x: s[0], y: s[1], on: id, until: w.time + 12 }; u.stuck = 0; u.wayAt = -99; return false }
      u.lookAt = w.time + LINE.giveUp; u.walks = 0
    }
    if (id && !this.blind(u, id)) this.drop(u, id)
    return !!id && !told
  }
  /** may she stand there: in a fight of her own only on the ground she keeps to */
  may(u: Unit, x: number, y: number, told: boolean) {
    const w = this.w
    if (told) return true
    if (w.command.tied(u)) return w.command.mayFight(u, x, y)
    if (u.stance === 'aggressive' && w.time - u.struckAt <= 2) return true
    const a = w.fight.area(u)
    return hyp(x - a.x, y - a.y) <= a.r + 1
  }
  private free(u: Unit, x: number, y: number, tx: number, ty: number, tz: number, id: number) { const d = hyp(tx - x, ty - y) || 1; return this.clear(x + ((tx - x) / d) * 0.2, y + ((ty - y) / d) * 0.2, this.w.map.stand(x, y) + LINE.bow, tx, ty, tz, u.r.arrow, id) }
  /** a few steps: up onto what is before her, aside round it, further on, a little back */
  private step(u: Unit, tx: number, ty: number, tz: number, id: number, told: boolean): [number, number] | null {
    const w = this.w, n = w.nav, d = hyp(tx - u.x, ty - u.y)
    if (d < 0.01) return null
    const ax = (tx - u.x) / d, ay = (ty - u.y) / d, reach = u.r.reach * 0.95, reg = w.regionOf(u)
    let looked = 0
    for (let i = 0; i < STEPS.length; i += 2) {
      const x = u.x + ax * STEPS[i] - ay * STEPS[i + 1], y = u.y + ay * STEPS[i] + ax * STEPS[i + 1], far = hyp(tx - x, ty - y)
      if (far > reach || far < 3) continue
      const k = n.near(x, y, reg, 2)
      if (k < 0) continue
      const X = n.cx(k), Y = n.cy(k)
      if (hyp(X - u.x, Y - u.y) < 1.5 || hyp(X - tx, Y - ty) > reach || !this.may(u, X, Y, told)) continue
      if (this.free(u, X, Y, tx, ty, tz, id)) return [X, Y]
      if (++looked >= 12) break
    }
    return null
  }
  /** else a place at shooting distance: her side of him, round to either side, nearer; at a building one of the places round it */
  private round(u: Unit, tx: number, ty: number, tz: number, m: Mark | null, told: boolean): [number, number] | null {
    const w = this.w, n = w.nav, S = w.siege
    if (m && 'level' in m) for (let i = 0; i < 4; i++) {
      if (i) S.blocked(u)
      const p = S.at(u, m, Math.round(u.r.reach * 0.9))
      if (!p) break
      if (this.may(u, p.x, p.y, told) && this.from(u, p.x, p.y, w.map.stand(p.x, p.y), m)) return [p.x, p.y]
    }
    const d = hyp(tx - u.x, ty - u.y) || 1, ax = (u.x - tx) / d, ay = (u.y - ty) / d, stand = u.r.reach * 0.9 - w.random() * 2
    for (const k of NEARER) for (const t of TURNS) {
      const a = (t * Math.PI) / 180, c = cos(a), s = sin(a), x = tx + (ax * c - ay * s) * stand * k, y = ty + (ax * s + ay * c) * stand * k, q = n.cell(x, y)
      if (!n.free(q) || !w.joined(n.region[q], w.regionOf(u)) || hyp(x - u.x, y - u.y) < 1.5 || !this.may(u, x, y, told)) continue
      if (this.free(u, x, y, tx, ty, tz, m?.id ?? 0)) return [x, y]
    }
    return null
  }
}
/** walls that give stone chips and a dull knock (VLDestruction.cpp, IsStone) */
const STONE_WALLS = new Set<BuildingKind>(['castle', 'tower', 'cattower', 'treasury', 'church', 'mine'])
/** what stands on the map and stops an arrow, metres over the ground */
export const TALL: Record<string, number> = { SM_Port_Warehouse: 8, SM_Port_Crane: 8.5, SM_Well: 3.5 }
