import { test } from 'node:test'
import assert from 'node:assert/strict'
import { Spring, notches } from '../src/input/wheel.ts'
import { Eye, NOTCH } from '../src/input/camera.ts'
import { loadMap } from './load.ts'

const e = (deltaY: number, wheelDeltaY?: number, deltaX = 0, deltaMode = 0) => ({ deltaX, deltaY, deltaMode, wheelDeltaY })
test('a wheel is told from two fingers, and a fast spin counts every notch', () => {
  assert.equal(notches(e(100, -120)), 1); assert.equal(notches(e(-300, 360)), -3); assert.equal(notches(e(66.66666666666667, -80), 1.5), 1); assert.equal(notches(e(-100, 120), 2), -2)
  assert.equal(notches(e(2000, -2400)), 4); assert.equal(notches(e(25, -30)), 0.25); assert.equal(notches(e(3, undefined, 0, 1)), 1)
  const slow = notches(e(4.000244140625, -12))!, fast = notches(e(-80.0048828125, 240))!
  assert.ok(slow > 0.5 && slow < 1.1); assert.ok(fast < -2 && fast >= -3)
  assert.equal(notches(e(7, -21)), null); assert.equal(notches(e(0, 0, 5)), null)
})
test('the spring comes to rest at its goal, never past it, the same at any frame rate', () => {
  const run = (dt: number) => { const s = new Spring(); let x = 0, most = 0; for (let t = 0; t < 0.3 - 1e-9; t += dt) { x = s.step(x, 1, 14, dt); most = Math.max(most, x) } return [x, most] }
  const [a, m] = run(1 / 60), [b] = run(1 / 144); assert.ok(Math.abs(a - b) < 0.02); assert.ok(m <= 1 && a > 0.9)
})
test('every notch is the same share of the way, near and far, and none is spent on nothing', () => {
  const eye = new Eye(loadMap()); eye.go(0, 0, true, 24)
  let was = eye.aimed; for (let i = 0; i < 26; i++) { eye.zoom(1); assert.ok(Math.abs(eye.aimed / was - NOTCH) < 1e-3 || i > 24, `notch ${i}: ${eye.aimed / was}`); was = eye.aimed }
  for (let i = 0; i < 30; i++) eye.zoom(-1); assert.ok(eye.aimed < 24.01)
  // (behind a hero on a big mount: the arm is never shorter than the mount allows)
  const who = { x: 0, y: 0, z: 40, arm: 12.5 }, see = () => { for (let i = 0; i < 90; i++) eye.update(1 / 60, 1.6, who as never); return eye.arm }
  eye.hero = true; eye.hz = 0; assert.ok(Math.abs(see() - 12.5) < 0.05); assert.ok(eye.nearest)
  eye.zoom(1); assert.ok(!eye.nearest); assert.ok(Math.abs(see() / 12.5 - NOTCH) < 0.01); eye.zoom(-1); assert.ok(eye.nearest)
})
