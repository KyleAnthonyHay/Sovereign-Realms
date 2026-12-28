// The live water's chart of the rivers: where they are and which way they run (src/render/fluid.ts).
import { test } from 'node:test'
import assert from 'node:assert/strict'
import { loadMap } from './load.ts'
import { CURRENT, flowMap } from '../src/render/fluid.ts'

test('the rivers run downstream at their speed, and the sea has no current', () => {
  const m = loadMap(), f = flowMap(m), d = f.t.image.data as Uint8Array
  const at = (x: number, y: number) => { const i = Math.floor((x + m.half) * f.n / (2 * m.half)), j = Math.floor((y + m.half) * f.n / (2 * m.half)), k = j * f.n + i; return { k, river: d[k * 4 + 3] === 255, cx: f.cx[k], cz: f.cz[k] } }
  let seen = 0
  for (const r of Object.values(m.meta.rivers)) for (let i = 0; i + 1 < r.length; i++) {
    const a = r[i], b = r[i + 1], x = (a[0] + b[0]) / 2, y = (a[1] + b[1]) / 2, L = Math.hypot(b[0] - a[0], b[1] - a[1])
    if (m.water(x, y) <= 0.13) continue
    const c = at(x, y); if (!c.river) continue
    seen++
    // (the picture's z is the map's -y)
    assert.ok((c.cx * (b[0] - a[0]) - c.cz * (b[1] - a[1])) / L > CURRENT * 0.7, `the current at ${x.toFixed(0)},${y.toFixed(0)} runs with the river`)
    assert.ok(Math.abs(Math.hypot(c.cx, c.cz) - CURRENT) < 1e-6)
  }
  assert.ok(seen > 100, 'most of the rivers were looked at')
  const sea = at(-250, 60)
  assert.equal(sea.river, false); assert.equal(sea.cx, 0); assert.equal(sea.cz, 0)
  // (no current is the byte 128 exactly: the water there must not creep)
  assert.equal(d[sea.k * 4], 128); assert.equal(d[sea.k * 4 + 1], 128)
})
