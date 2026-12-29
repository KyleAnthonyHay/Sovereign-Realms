import assert from 'node:assert/strict'
import test from 'node:test'
import { SHIPS } from '../src/core/ships.ts'
import { Orders } from '../src/net/orders.ts'
import { World, type Unit } from '../src/sim/world.ts'
import { loadMap } from './load.ts'

const make = () => { const w = new World(loadMap(), { difficulty: 1, seed: 5 }); return { w, o: new Orders(w), F: w.fleet } }
const run = (w: World, o: Orders, until: () => boolean, most: number) => { const t = w.time; while (!until() && w.time - t < most) { o.step(); w.step(); w.events.length = 0 } return until() }
const troops = (w: World, team: number, n: number, x: number, y: number) => Array.from({ length: n }, (_, i): Unit => w.spawn(i % 3 ? 'swordsman' : 'archer', team, x + (i % 4) - 2, y + (i >> 2)))

test('troops go aboard, sail over, land and march on', () => {
  const { w, o, F } = make(), s = w.ships.find((q) => q.team === 0)!, p = s.planks[0]
  const c = w.nav.near(p.x, p.y, w.region), us = troops(w, 0, 26, w.nav.cx(c), w.nav.cy(c))
  o.apply(0, 1, { c: 'board', u: [...us, w.units.find((u) => u.team === 0 && u.kind === 'king')!].map((u) => u.id), s: s.id })
  assert.ok(run(w, o, () => F.soldiers(s) === 24 && us.filter((u) => u.rider?.st === 'seat').length === 24, 90), 'twenty-four take their places')
  assert.equal(us.filter((u) => u.rider).length, 24, 'the two without a place stay ashore')
  const foe = w.fleet.harbour(1)!
  o.apply(0, 1, { c: 'sail', s: [s.id], x: foe.x, y: foe.y })
  assert.ok(run(w, o, () => s.landed && !s.sailing, 220), 'she lands at the far wharf')
  for (const u of us.filter((q) => q.rider)) assert.ok(F.dist(s, u.x, u.y) < 0.2, 'each still aboard')
  o.apply(0, 1, { c: 'unload', s: s.id })
  assert.ok(run(w, o, () => F.aboard(s).length === 0, 60), 'all ashore')
  assert.ok(us.every((u) => u.dead || w.nav.region[w.nav.cell(u.x, u.y)] === w.region), 'on ground that leads on')
})

test('a landed ship is stormed and changes sides', () => {
  const { w, o } = make(), s = w.ships.find((q) => q.team === 1)!, p = s.planks[0], c = w.nav.near(p.x, p.y, w.region)
  const us = Array.from({ length: 8 }, (_, i) => w.spawn('swordsman', 0, w.nav.cx(c) + (i % 3), w.nav.cy(c) + (i >> 1)))
  o.apply(0, 1, { c: 'storm', u: us.map((u) => u.id), s: s.id })
  assert.ok(run(w, o, () => s.team === 0, 60))
})

test('a harbour builds a galleon and her guns sink a ship', () => {
  const { w, o, F } = make(), R = w.realms[0]
  R.goldCap = R.foodCap = R.gold = R.food = 5000
  o.apply(0, 1, { c: 'launch', k: 'galleon' })
  assert.equal(R.gold, 5000 - SHIPS.galleon.gold)
  assert.ok(run(w, o, () => w.ships.some((s) => s.kind === 'galleon'), 80))
  const g = w.ships.find((s) => s.kind === 'galleon')!, at = F.sea.nearestOpen(g.x, g.y, g.x - 60, g.y, 60)!, prey = F.add('scout', 1, at.x, at.y, 0)
  prey.hp = 400
  o.apply(0, 1, { c: 'broadside', s: [g.id], id: prey.id })
  assert.ok(run(w, o, () => prey.dead > 0, 120))
  R.gold = 200; R.food = 200; o.apply(0, 1, { c: 'launch', k: 'scout' }); const left = R.gold
  o.apply(0, 1, { c: 'unlaunch', i: 0 }); assert.equal(Math.round(R.gold - left), SHIPS.scout.gold, 'all of the price back before it is begun')
})

test('a ship lands on the open beaches, where the first steps are waded, and boards there again', () => {
  for (const [x, y] of [[-206, 30], [238, 18], [-10, -325]]) {
    const { w, o, F } = make(), s = w.ships.find((q) => q.team === 0)!, p = s.planks[0], c = w.nav.near(p.x, p.y, w.region), us = troops(w, 0, 12, w.nav.cx(c), w.nav.cy(c)), ids = us.map((u) => u.id)
    o.apply(0, 1, { c: 'board', u: ids, s: s.id })
    assert.ok(run(w, o, () => us.every((u) => u.rider?.st === 'seat'), 90))
    // (straight to the waters before it: the sail itself is another test's)
    const at = F.sea.nearestOpen(s.x, s.y, x, y, 40)!
    assert.ok(at, `water by ${x}, ${y}`)
    o.apply(0, 1, { c: 'sail', s: [s.id], x, y })
    assert.ok(run(w, o, () => s.landed && !s.sailing && Math.hypot(s.x - x, s.y - y) < 45, 260), `lands by ${x}, ${y} (lies at ${s.x.toFixed(0)}, ${s.y.toFixed(0)})`)
    o.apply(0, 1, { c: 'unload', s: s.id })
    assert.ok(run(w, o, () => F.aboard(s).length === 0, 60), 'all ashore')
    assert.ok(us.every((u) => !u.dead && w.nav.region[w.nav.cell(u.x, u.y)] === w.region))
    o.apply(0, 1, { c: 'board', u: ids, s: s.id })
    assert.ok(run(w, o, () => us.every((u) => u.rider?.st === 'seat'), 90), 'and aboard again')
  }
})
