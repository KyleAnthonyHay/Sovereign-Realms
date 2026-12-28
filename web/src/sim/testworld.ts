// The Test World: both realms raised to the utmost, after UVLBattle::SetupTestWorld (VLBattle.cpp).
import { atan2, cos, hyp, sin } from '../core/det.ts'
import { BUILDINGS, RULES, TROOPS, farmLimit, type BuildingKind, type UnitKind } from '../core/rules.ts'
import { quarter } from './works.ts'
import type { Building, Unit, World } from './world.ts'

/** what stands on which ring about the Temple: how many, how far, where the first lies from its front (radians) */
const RINGS: [BuildingKind, number, number, number][] = [
  ['barracks', 2, 42, 0.9], ['range', 2, 42, 2.2], ['granary', 1, 34, 1.57], ['treasury', 1, 34, -1.57], ['workshop', 1, 50, -0.75], ['cattower', 1, 62, 0.45], ['farm', 0, 56, 0.35], ['tower', 0, 70, 0], ['stable', 1, 49, -2.4],
]
/** a building on the free spot nearest to where it was meant to stand */
function lay(w: World, team: number, kind: BuildingKind, home: Building, x: number, y: number): Building | null {
  const face = quarter(atan2(x - home.x, home.y - y)), side = quarter(face + Math.PI / 2)          // (its front away from the Temple)
  const at = (cx: number, cy: number, r: number, yaw: number) => {
    for (let ring = 0; ring * 2 <= r; ring++) for (let i = 0, m = Math.max(1, ring * 6); i < m; i++) {
      const a = (6.283185307179586 * i) / m, X = Math.round((cx + cos(a) * ring * 2) * 2) / 2, Y = Math.round((cy + sin(a) * ring * 2) * 2) / 2
      if (w.nav.region[w.nav.cell(X, Y)] === w.region && !w.canPlace(kind, X, Y, yaw, team, { bare: true })) return w.addBuilding(kind, team, X, Y, yaw, true)
    }
    return null
  }
  return at(x, y, 50, face) ?? at(home.cx, home.cy, 110, face) ?? at(home.cx, home.cy, 155, side)
}
export function testWorld(w: World) {
  w.map.meta.teams.forEach((T, team) => {
    const R = w.realms[team], home = R.castle!
    home.level = 7; w.census()
    const front = atan2(-cos(home.yaw), sin(home.yaw))
    for (const [kind, n0, ring, first] of RINGS) {
      if (kind === 'stable' && !w.hosted) continue
      const have = w.buildings.filter((b) => b.team === team && b.kind === kind).length
      const n = kind === 'farm' ? farmLimit(7) - have : kind === 'tower' ? RULES.maxTowers[6] - have : n0
      for (let i = 0; i < n; i++) { const a = front + first + (6.283185307179586 * i) / n; lay(w, team, kind, home, home.cx + cos(a) * ring, home.cy + sin(a) * ring) }
    }
    for (const b of w.buildings) if (b.team === team) { b.level = BUILDINGS[b.kind].levels.length; b.hp = w.maxHp(b); b.raised = false }
    w.census()
    R.gold = R.goldCap; R.food = R.foodCap
    // the army: in a block before the start point, rank after rank
    const f = atan2(T.rally[1] - T.castle[1], T.rally[0] - T.castle[0]), fx = cos(f), fy = sin(f), sx = -fy, sy = fx, n = w.nav, men: Unit[] = []
    const put = (k: UnitKind, fwd: number, side: number, loose = true): Unit | null => {
      const x = T.start[0] + fx * fwd + sx * side, y = T.start[1] + fy * fwd + sy * side, k0 = n.near(x, y, w.region)
      if (k0 < 0 || (!loose && (hyp(n.cx(k0) - x, n.cy(k0) - y) > 1.5 || w.buildings.some((b) => b.kind !== 'mine' && w.gapTo(b, x, y) < 1)))) return null
      const u = w.spawn(k, team, x, y); u.yaw = u.pyaw = f; return u
    }
    put('king', 5, 0)
    const door = w.spawn('jonathan', team, home.hx, home.hy); door.yaw = door.pyaw = front
    for (let i = 0; i < RULES.maxBuilders[6]; i++) put('builder', -2, 5.2 + i * 1.3)
    put('spy', -2, -5.2); put('catapult', 4, 13.5); put('catapult', 4, -13.5)
    const room = R.popCap - 2 * TROOPS.catapult.pop - TROOPS.spy.pop
    for (let slot = 0; men.length < room && slot < room * 6; slot++) { const u = put(men.length % 5 < 3 ? 'swordsman' : 'archer', 7 + Math.floor(slot / 14) * 1.5, ((slot % 14) - 6.5) * 1.5, false); if (u) men.push(u) }
    men.forEach((u, i) => { u.platoon = 1 + Math.floor((i * 6) / men.length) })
    // between players also a lion and a horse for each
    if (!w.hosted) return
    const c = { x: home.hx + fx * 6, y: home.hy + fy * 6 }
    w.mounts.altar[team].lion = w.mounts.bring('lion', team, c.x + sx * 4, c.y + sy * 4, f).id
    w.mounts.bring('horse', team, c.x - sx * 4, c.y - sy * 4, f)
  })
  w.census()
}
