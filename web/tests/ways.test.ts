import { test } from 'node:test'
import assert from 'node:assert/strict'
import { loadMap } from './load.ts'
import { World } from '../src/sim/world.ts'
import { Commander } from '../src/sim/ai.ts'
import { Orders, sum, type Cmd } from '../src/net/orders.ts'
import { Solo } from '../src/net/link.ts'

const map = loadMap()
const field = () => {
  const w = new World(map, { seed: 5 }), o = new Orders(w), c = w.realms[0].castle!
  const x = c.hx + Math.sin(c.yaw) * 30, y = c.hy - Math.cos(c.yaw) * 30
  for (const u of [...w.units]) if (u.team === 0 && Math.hypot(u.x - x, u.y - y) < 25) w.hurt(u, 1e6, 1, 0)
  const run = (s: number) => { for (let i = 0; i < Math.round(s * 20); i++) { o.step(); w.step(); w.events.length = 0 } }
  return { w, o, x, y, run }
}
test('troops step out of the way of the one a player plays, and go back to their places', () => {
  const { w, o, x, y, run } = field(), j = w.spawn('jonathan', 0, x - 8, y), wall = Array.from({ length: 7 }, (_, i) => w.spawn('swordsman', 0, x, y + (i - 3) * 1.1))
  run(0.5); const at = wall.map((u) => [u.x, u.y])
  o.apply(0, 1, { c: 'hero', id: j.id, x: 1, y: 0, r: 1, h: 0, a: 0 }); run(1.4)
  assert.ok(j.x > x + 2, `through the line at ${(j.x - x).toFixed(1)}`)
  assert.ok(wall.some((u, i) => Math.hypot(u.x - at[i][0], u.y - at[i][1]) > 0.5), 'someone stepped aside')
  run(1); o.apply(0, 1, { c: 'hero', id: j.id, x: 0, y: 0, r: 0, h: 0, a: 0 }); run(6)
  wall.forEach((u, i) => assert.ok(Math.hypot(u.x - at[i][0], u.y - at[i][1]) < 0.6, `${i} is ${Math.hypot(u.x - at[i][0], u.y - at[i][1]).toFixed(2)} m off its place`))
})
test('a foe in a fight does not make way; the DEV tools work only where they may', () => {
  const { w, o, x, y } = field(), g = w.realms[0].gold
  o.apply(0, 0, { c: 'dev', k: 'gold', u: [] }); assert.equal(w.realms[0].gold, g, 'not in a room')
  o.dev = true; o.apply(0, 0, { c: 'dev', k: 'gold', u: [] }); assert.equal(w.realms[0].gold, g + 1000)
  o.apply(0, 0, { c: 'dev', k: 'quick', u: [] }); o.apply(0, 0, { c: 'dev', k: 'rich', u: [] })
  w.step(); let b: unknown = 'none'; for (let r = 0; r < 30 && typeof b === 'string'; r++) b = w.place(0, 'barracks', x + r * 2, y, 0, [])
  assert.notEqual(typeof b, 'string', String(b)); w.step(); assert.ok((b as { done: boolean }).done)
  o.apply(0, 0, { c: 'dev', k: 'lion', u: [] }); const k = w.units.find((u) => u.kind === 'king' && u.team === 0 && !u.dead); if (k) assert.equal(w.unit(k.on)?.kind, 'lion')
  o.apply(0, 0, { c: 'dev', k: 'eyes', u: [] }); for (let i = 0; i < 6; i++) w.step(); assert.ok(w.sight[0].every((s) => s === 1)); assert.ok(!w.sight[1].every((s) => s === 1))
})
test('a kept battle, run again from its orders, ends as the same battle', () => {
  const play = (s: Solo, steps: number, orders: (w: World, i: number, send: (c: Cmd) => void) => void) => {
    const w = new World(map, { seed: 77 }), o = new Orders(w), ai = new Commander(w, 1); o.dev = true
    for (let i = 0; i < steps; i++) { orders(w, i, (c) => s.send(c)); for (const g of s.next()) for (const c of g.cmds) o.apply(0, 0, c); o.step(); w.step(); ai.step(0.05); w.events.length = 0 }
    return sum(w)
  }
  const a = new Solo(), one = play(a, 2400, (w, i, send) => {
    const us = w.units.filter((u) => u.team === 0 && !u.dead && u.kind === 'swordsman').map((u) => u.id), c = w.realms[0].castle!, k = w.units.find((u) => u.kind === 'king' && u.team === 0)!
    if (i === 40) send({ c: 'move', u: us, x: c.hx + 20, y: c.hy - 12 }); if (i === 300) send({ c: 'dev', k: 'gold', u: [] }); if (i === 320) send({ c: 'train', b: c.id, k: 'builder' })
    if (i > 500 && i < 900) send({ c: 'hero', id: k.id, x: 0.6, y: -0.7, r: 1, h: (i >> 4) & 1 ? 1 : 0, a: i * 0.013 }); if (i === 900) send({ c: 'free', u: [k.id] })
  })
  const b = new Solo(JSON.parse(JSON.stringify({ log: a.log, steps: 2400 }))); assert.equal(b.behind, 2400)
  assert.equal(play(b, 2400, (_w, _i, send) => send({ c: 'yield' })), one); assert.equal(b.behind, 0); assert.equal(b.log.length, a.log.length)
})
