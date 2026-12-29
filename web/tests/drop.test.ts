import assert from 'node:assert/strict'
import test from 'node:test'
import { DX, DY } from '../src/core/nav.ts'
import { World } from '../src/sim/world.ts'
import { loadMap } from './load.ts'

/** every brink of the home ground with no way on: whether a run over it ends well, and how far down */
const w = new World(loadMap(), { difficulty: 1, seed: 5 }), n = w.nav, N = n.n, u = w.units.find((q) => q.team === 0 && q.kind === 'king')!
const good: number[][] = [], traps: number[][] = [], D = w.drops as unknown as { land(b: object, vx: number, vy: number): number }
for (let k = N; k < N * N - N; k++) for (let d = 0; d < 4; d++) {
  if (!n.free(k) || !w.joined(n.region[k], w.region) || n.conn[k] & (1 << d) || n.ledge(k, k + DX[d] + DY[d] * N)) continue
  const b = { x: n.cx(k), y: n.cy(k), z: 0, jump: 0, vz: 0 }; b.z = w.map.stand(b.x, b.y); const z = b.z, r = D.land(b, DX[d] * 4.4, DY[d] * 4.4)
  if (z - b.z > 2) (w.drops.fine(r) ? good : r ? traps : []).push([n.cx(k), n.cy(k), d, z - b.z])
}
const run = ([x, y, d]: number[], played: boolean) => {
  u.x = u.px = x; u.y = u.py = y; u.z = u.pz = w.map.stand(x, y); u.vx = u.vy = u.jump = u.vz = 0; u.over = undefined; w.give(u, { t: 'idle' })
  u.ctrl = played ? { x: DX[d], y: DY[d], run: true, yaw: 0 } as never : null
  if (!played) w.give(u, { t: 'move', x: x + DX[d] * 6, y: y + DY[d] * 6 } as never)
  let most = 0; const z = u.z
  for (let i = 0; i < 80; i++) { w.step(); most = Math.max(most, z - u.z - u.jump); if (played && most > 1.5 && !u.over) break }
  return most
}
test('a hero in hand goes over a brink and comes to stand on the map', () => {
  assert.ok(good.length > 200)
  for (let i = 0; i < good.length; i += Math.ceil(good.length / 12)) { assert.ok(run(good[i], true) > 1.5, String(good[i])); assert.ok(w.drops.fine(n.region[n.cell(u.x, u.y)])) }
})
test('no way over a brink that ends in a trap', () => {
  assert.ok(traps.length > 50)
  for (let i = 0; i < traps.length; i += Math.ceil(traps.length / 12)) { run(traps[i], true); assert.ok(!n.region[n.cell(u.x, u.y)] || w.drops.fine(n.region[n.cell(u.x, u.y)])) }
})
