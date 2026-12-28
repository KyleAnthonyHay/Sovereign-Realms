import assert from 'node:assert/strict'
import test from 'node:test'
import { PAD, Pad } from '../src/input/pad.ts'

test('a gamepad: the dead middle, presses told once, what was held while nobody listened is no press', () => {
  const B = Array.from({ length: 17 }, () => ({ pressed: false, value: 0 })), axes = [0, 0, 0, 0]
  Object.defineProperty(globalThis, 'navigator', { configurable: true, value: { getGamepads: () => [null, { connected: true, mapping: 'standard', buttons: B, axes }] } })
  const p = new Pad(), set = (i: number, v: number) => { B[i] = { pressed: v > 0.1, value: v } }
  axes[0] = 0.2; axes[1] = -1; assert.ok(p.read()); assert.equal(p.lx, 0); assert.equal(p.ly, 1)
  axes[0] = 0.625; p.read(); assert.ok(Math.abs(p.lx - 0.5) < 1e-9)
  set(PAD.RT, 0.3); p.read(); assert.ok(!p.rt); set(PAD.RT, 0.5); p.read(); assert.ok(p.rt)
  set(PAD.A, 1); p.read(); assert.ok(p.hit(PAD.A)); p.read(); assert.ok(!p.hit(PAD.A) && p.is(PAD.A)); set(PAD.A, 0); p.read(); assert.ok(p.let(PAD.A))
  set(PAD.Y, 1); p.read(true); assert.equal(p.lx, 0); p.read(); assert.ok(!p.hit(PAD.Y))
  Object.defineProperty(globalThis, 'navigator', { configurable: true, value: {} }); assert.ok(!p.read()); assert.ok(!p.rt)
})
