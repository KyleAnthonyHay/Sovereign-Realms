// The roofs (src/sim/roofs.ts): they bear a body, end in a drop, and there is room under the Temple's.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { World, type Unit } from '../src/sim/world.ts'
import { spotIn } from '../src/sim/works.ts'
import { loadMap } from './load.ts'

const world = () => { const w = new World(loadMap()), c = w.realms[0].castle!, u = w.units.find((q) => q.kind === 'king' && q.team === 0)!; u.ctrl ??= { x: 0, y: 0, k: 0 } as unknown as Unit['ctrl']; return { w, c, u } }
const at = (w: World, u: Unit, x: number, y: number, z: number) => { u.x = u.px = x; u.y = u.py = y; u.z = u.pz = z; u.vx = u.vy = 0; void w }
const ride = (w: World, u: Unit) => { const m = w.mounts.bring('lion', 0, u.x, u.y, 0); m.x = u.x; m.y = u.y; m.z = u.z; w.mounts.board(u, m); return m }
const drop = (w: World, u: Unit, m: Unit, steps = 200) => { const f = m.fly!; f.air = true; f.vz = 0; f.powered = false; f.tap = -1; f.peak = u.z; let low = 1e9; for (let i = 0; i < steps && f.air; i++) { w.step(); w.events.length = 0; low = Math.min(low, u.z) } return low }

test('the Lion lands on the Temple from any height and never falls through', () => {
  const { w, c, u } = world(), m = ride(w, u)
  for (const [x, z] of [[0, 0], [0, 3], [-3, -8], [8, 0], [-8, 2]]) for (const h of [16, 40, 90]) {
    const p = spotIn(c, x, z); at(w, u, p.x, p.y, c.z + h); drop(w, u, m)
    assert.ok(!m.fly!.air && u.roof === c.id && u.z > c.z + 5, `${x},${z} from ${h}: ${(u.z - c.z).toFixed(1)} roof ${u.roof}`)
  }
})
test('on foot: down off the lion, about the roof, and over its edge to the ground', () => {
  const { w, c, u } = world(), m = ride(w, u), p = spotIn(c, 0, 0); at(w, u, p.x, p.y, c.z + 20); drop(w, u, m)
  assert.ok(w.mounts.down(u)); assert.ok(u.roof === c.id && m.roof === c.id && Math.abs(u.z - c.z - 13.3) < 0.8)
  const k = u.ctrl as unknown as { x: number; y: number }; let seen = 0, last = u.z + u.jump
  k.x = Math.cos(c.yaw); k.y = Math.sin(c.yaw)
  for (let i = 0; i < 400; i++) { if (i % 30 === 5) w.hands.jump(u); w.step(); w.events.length = 0; const now = u.z + u.jump; assert.ok(now - last < 0.7 && last - now < 2, `a leap of ${(now - last).toFixed(2)} at step ${i}`); last = now; if (!u.roof) seen++; if (seen > 60 || seen && u.jump === 0 && w.nav.free(w.nav.cell(u.x, u.y))) break }
  assert.ok(seen > 0 && u.jump === 0 && w.nav.free(w.nav.cell(u.x, u.y)) && Math.abs(u.z - w.floor(u.x, u.y)) < 0.9, `roof ${u.roof} height ${(u.z - c.z).toFixed(1)}`)
})
test('in the hall there is room, and a ceiling', () => {
  const { w, c, u } = world(), p = spotIn(c, 0, 2), t = w.roofs.under(p.x, p.y, c.z + 1.5)
  assert.equal(t.b, null); assert.ok(Math.abs(t.z - c.z - 1.5) < 0.05 && t.lid > c.z + 8 && t.lid < c.z + 12)
  void u
})
test('left on a roof, he is down again after a moment; a roof that goes lets him fall', () => {
  const { w, c, u } = world(), m = ride(w, u), p = spotIn(c, 0, 0); at(w, u, p.x, p.y, c.z + 20); drop(w, u, m); w.mounts.down(u); u.ctrl = null
  for (let i = 0; i < 80; i++) { w.step(); w.events.length = 0 }
  assert.equal(u.roof, 0); assert.ok(u.z < c.z + 3)
})
