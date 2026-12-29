import assert from 'node:assert/strict'
import test from 'node:test'
import { hyp } from '../src/core/det.ts'
import { Orders } from '../src/net/orders.ts'
import { World, type Unit } from '../src/sim/world.ts'
import { loadMap } from './load.ts'

/** a hero in his player's hand by a landed ship: goes toward a point until `until`, or for a time */
const make = () => {
  const w = new World(loadMap(), { difficulty: 1, seed: 5 }), o = new Orders(w), F = w.fleet, s = w.ships.find((q) => q.team === 0 && q.landed)!, u = w.units.find((q) => q.team === 0 && q.kind === 'king')!
  const p = s.planks[0], g = s.plan.gates[p.gate], [gx, gy] = F.world(s, g[0], p.side * g[1]), L = hyp(p.x - gx, p.y - gy), out = { x: (p.x - gx) / L, y: (p.y - gy) / L }
  u.x = p.x + out.x * 1.5; u.y = p.y + out.y * 1.5; u.z = w.map.stand(u.x, u.y)
  const go = (x: number, y: number, until: () => boolean, most = 6, r = false) => { for (let i = 0; i < most * 20 && !until(); i++) { const l = hyp(x, y) || 1; o.apply(0, 0, { c: 'hero', id: u.id, x: x / l, y: y / l, r: r ? 1 : 0, h: 0, a: u.yaw, d: 0 }); w.step(); w.events.length = 0 } return until() }
  return { w, o, F, s, u, out, go }
}
const plank = (u: Unit) => u.rider?.gang

test('a gangplank is walked by the keys: half way up, a stop, down again, and up onto the deck', () => {
  const { s, u, out, go } = make()
  assert.ok(go(-out.x, -out.y, () => plank(u) !== undefined), 'he steps onto its foot')
  assert.ok(go(-out.x, -out.y, () => plank(u)! < 2.2), 'and goes up it')
  go(0, 0, () => false, 1); const at = plank(u)!
  go(0, 0, () => false, 1); assert.ok(at > 0.3 && Math.abs(plank(u)! - at) < 0.01, 'he stands on it')
  assert.ok(go(out.x, out.y, () => !u.rider), 'and goes back ashore')
  assert.ok(go(-out.x, -out.y, () => !!u.rider && u.rider.gang === undefined), 'then up onto the deck')
  assert.ok(u.rider!.deck && s.seats.includes(u.id), 'with a place of his own')
  assert.ok(go(out.x, out.y, () => !u.rider), 'and by the entry port down again')
})

test('no room aboard: he stays ashore; a foe\'s ship he storms', () => {
  const { w, F, s, u, out, go } = make()
  for (let i = 0; i < s.seats.length; i++) if (!s.seats[i]) { const m = w.units.find((q) => q.team === 0 && q !== u && !q.rider && !s.seats.includes(q.id)) ?? w.spawn('swordsman', 0, u.x + 9, u.y); s.seats[i] = m.id; m.rider = { ship: s.id, st: 'seat', x: 0, y: 0, z: 1.5, yaw: 0, path: [], wait: 0, goal: null, plank: 0, idle: 0, push: 0, deck: true } }
  assert.ok(!go(-out.x, -out.y, () => !!u.rider, 2), 'no room')
  for (const m of w.units) if (m.rider) { m.rider = null; m.hp = 0; m.dead = 1 }
  s.seats.fill(0); s.team = 1
  assert.ok(go(-out.x, -out.y, () => !!u.rider, 4), 'he goes aboard the foe\'s')
  assert.ok(go(-out.x, -out.y, () => s.team === 0, 5), 'and takes her')
  void F
})

test('over the side from a quay, and back', () => {
  const { w, F, s, u, go } = make()
  // ground beside the hull, about the deck's height, away from the plank
  let at: [number, number, number, number] | null = null
  for (const side of [1, -1]) for (let x = s.plan.walk.x0 + 1; x < s.plan.walk.x1 && !at; x += 0.5) for (let d = 0.3; d < 2.6; d += 0.2) {
    const [X, Y] = F.world(s, x, side * (s.plan.walk.hy + d)), k = w.nav.cell(X, Y)
    if (w.nav.free(k) && w.shores.has(w.nav.region[k]) && Math.abs(w.map.stand(X, Y) - s.plan.walk.z) < 0.8 && s.planks.every((p) => hyp(p.x - X, p.y - Y) > 3)) { at = [X, Y, x, side]; break }
  }
  if (!at) return          // (she lies by no such quay here)
  u.x = at[0]; u.y = at[1]; u.z = w.map.stand(u.x, u.y)
  const [dx, dy] = F.world(s, at[2], 0), X = at[0], Y = at[1]
  assert.ok(go(dx - X, dy - Y, () => !!u.rider?.deck && !u.rider.path.length, 4), 'he climbs over the bulwark')
  assert.ok(go(X - dx, Y - dy, () => !u.rider, 6), 'and out over it')
})
