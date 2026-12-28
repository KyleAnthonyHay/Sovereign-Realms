// Two browsers given the same orders must end with the same battle, and a late one must catch up to it.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { FAR, NavGrid, distances } from '../src/core/nav.ts'
import { Orders, sum, type Cmd } from '../src/net/orders.ts'
import { Commander } from '../src/sim/ai.ts'
import { World } from '../src/sim/world.ts'
import { loadMap } from './load.ts'

const map = loadMap()
class Seat {
  w = new World(map, { difficulty: 1, seed: 77 }); o = new Orders(this.w); foe = new Commander(this.w, 1)
  step(cmds: Cmd[]) { for (const c of cmds) this.o.apply(0, 0, JSON.parse(JSON.stringify(c)) as Cmd); this.o.step(); this.w.step(); this.foe.step(0.05); this.w.events.length = 0 }
}
const orders = (w: World, i: number): Cmd[] => {
  const mine = w.units.filter((u) => u.team === 0 && !u.dead), ids = mine.map((u) => u.id), king = mine.find((u) => u.kind === 'king'), house = w.buildings.find((b) => b.team === 0 && b.kind === 'castle')
  if (i === 10) return [{ c: 'claim', i: 0, u: mine.filter((u) => u.kind === 'builder').map((u) => u.id) }]
  if (i === 200 && house) return [{ c: 'train', b: house.id, k: 'builder' }]
  if (i === 400) return [{ c: 'move', u: ids, x: -40, y: 150, a: 1 }]
  if (i === 900 && king) return [{ c: 'follow', id: king.id, u: ids }]
  if (i > 900 && i < 1500 && king && i % 3 === 0) return [{ c: 'hero', id: king.id, x: 0.4, y: -0.8, r: 1, h: i % 30 === 0 ? 1 : 0, a: 1.1 }]
  if (i === 1600) return [{ c: 'move', u: ids, x: -36, y: -200, a: 1, q: 1 }]
  // what a broken or dishonest browser might send
  if (i === 1700) return [{ c: 'move', u: ['x', null, 1e9], x: NaN, y: 0 }, { c: 'demolish', b: 1e9 }, { c: 'nothing' }, { c: 'place', k: 'constructor', x: 0, y: 0, r: 0, u: [] }] as unknown as Cmd[]
  return []
}
test('the same orders make the same battle, also for one who joins late', () => {
  const a = new Seat(), b = new Seat(), log: Cmd[][] = []
  for (let i = 0; i < 9000; i++) {
    const c = orders(a.w, i); log.push(c); a.step(c); b.step(c)
    if (i % 100 === 0) assert.equal(sum(a.w), sum(b.w), `step ${i}`)
  }
  const late = new Seat(); for (const c of log) late.step(c)
  assert.equal(sum(late.w), sum(a.w))
  assert.ok(a.w.tick >= 9000 || a.w.over >= 0)
})
test('every mine and the enemy castle can be reached on foot', () => {
  const g = NavGrid.build(map), [a, b] = map.meta.teams.map((t) => g.near(t.start[0], t.start[1])), d = distances(g, [a])
  assert.ok(d[b] < FAR, 'the other castle')
  for (const m of map.meta.mines) { const y = (m.yaw * Math.PI) / 180; assert.ok(d[g.near(m.p[0] + Math.sin(y) * 6, m.p[1] - Math.cos(y) * 6)] < FAR, m.key) }
})
