// The frame limit (src/render/pace.ts) and the window's sizes (src/ui/app.ts), after UVLGraphics.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { Pace } from '../src/render/pace.ts'

/** ten seconds of a screen: how many of its pictures are drawn a second, and the longest and shortest gap between two */
const run = (hz: number, cap: number) => { const p = new Pace(); let n = 0, was = -1, lo = 1e9, hi = 0; for (let i = 0; i < hz * 12; i++) { const t = i * 1000 / hz + Math.sin(i * 7) * 0.3; if (!p.take(t, cap)) continue; if (i >= hz * 2) { n++; if (was >= 0) { lo = Math.min(lo, t - was); hi = Math.max(hi, t - was) } } was = t } return { fps: n / 10, lo, hi } }
test('the limit is kept, evenly, and never drops a picture of a screen that is no faster', () => {
  for (const [hz, cap, want] of [[60, 60, 60], [59.94, 60, 59.94], [60, 30, 30], [60, 15, 15], [60, 120, 60], [60, 0, 60], [120, 60, 60], [144, 60, 60], [165, 60, 60], [144, 120, 120], [144, 0, 144], [75, 60, 60], [240, 30, 30]]) {
    const r = run(hz, cap); assert.ok(Math.abs(r.fps - want) < 1.5, `${cap} on ${hz} Hz: ${r.fps}`); assert.ok(r.hi - r.lo < 1000 / hz + 1.5, `${cap} on ${hz} Hz: gaps ${r.lo.toFixed(1)} to ${r.hi.toFixed(1)}`)
  }
})
test('30 in a menu, 15 at the back, neither between players', () => {
  assert.equal(Pace.cap(60, false, true, false), 60); assert.equal(Pace.cap(60, true, true, false), 30); assert.equal(Pace.cap(0, true, true, false), 30); assert.equal(Pace.cap(0, true, false, false), 15); assert.equal(Pace.cap(30, true, false, true), 30); assert.equal(Pace.cap(0, false, false, true), 0)
})
test('the window\'s sizes: what fits on the desktop, one step at a time, round at the ends', async () => {
  for (const [k, v] of Object.entries({ addEventListener: () => {}, document: {}, matchMedia: () => ({ matches: false }) })) Object.defineProperty(globalThis, k, { value: v, configurable: true, writable: true })
  const { stepSize, windowSizes } = await import('../src/ui/app.ts'), l = windowSizes(2560, 1440)
  assert.deepEqual(l, [[1280, 720], [1600, 900], [1920, 1080], [1920, 1200], [2560, 1080]]); assert.deepEqual(windowSizes(1024, 768), [[1280, 720]])
  assert.deepEqual(stepSize(l, [1700, 800], 1), [1920, 1080]); assert.deepEqual(stepSize(l, [1700, 800], -1), [1600, 900]); assert.deepEqual(stepSize(l, [2560, 1080], 1), [1280, 720]); assert.deepEqual(stepSize(l, [1280, 720], -1), [2560, 1080])
})
