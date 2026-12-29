import { test } from 'node:test'
import assert from 'node:assert/strict'
import { Spring, notches } from '../src/input/wheel.ts'
import { Eye } from '../src/input/camera.ts'
import { loadMap } from './load.ts'

const e = (deltaY: number, wheelDeltaY?: number, deltaX = 0, deltaMode = 0) => ({ deltaX, deltaY, deltaMode, wheelDeltaY })
test('a wheel is told from two fingers, and a fast spin counts every notch', () => {
  assert.equal(notches(e(100, -120)), 1); assert.equal(notches(e(-300, 360)), -3); assert.equal(notches(e(66.66666666666667, -80), 1.5), 1); assert.equal(notches(e(-100, 120), 2), -2)
  assert.equal(notches(e(2000, -2400)), 4); assert.equal(notches(e(25, -30)), 0.25); assert.equal(notches(e(3, undefined, 0, 1)), 1)
  // a Mac's wheel with notches, as Chrome tells of it, turned slowly and fast: each is one
  for (const [d, own] of [[-4.000244140625, 120], [-21.4019775390625, 120], [-52.030029296875, 120], [-89.267578125, 240], [316.5887451171875, -720], [4.000244140625, -12]]) assert.equal(notches(e(d!, own), 1, true), Math.sign(d!))
  // two fingers, or a mouse with a smooth top, slowly and fast
  for (const d of [1, 7, 40, 89, 90, 140, 600]) for (const s of [1, -1]) { assert.equal(notches(e(d * s, -3 * d * s), 1, true), null); assert.equal(notches(e(d * s, -3 * d * s)), null) }
  assert.equal(notches(e(0, 0, 5)), null)
})
test('the spring comes to rest at its goal, never past it, the same at any frame rate', () => {
  const run = (dt: number) => { const s = new Spring(); let x = 0, most = 0; for (let t = 0; t < 0.3 - 1e-9; t += dt) { x = s.step(x, 1, 14, dt); most = Math.max(most, x) } return [x, most] }
  const [a, m] = run(1 / 60), [b] = run(1 / 144); assert.ok(Math.abs(a - b) < 0.02); assert.ok(m <= 1 && a > 0.9)
})
test('from above a notch is the original\'s step, straight in and the same way out; behind a hero none is spent on nothing', () => {
  const eye = new Eye(loadMap()); eye.go(30, -40, true); eye.restoreZoom(0)
  const run = () => { for (let i = 0; i < 120; i++) eye.update(1 / 60, 1.6, null) }
  for (let i = 1; i <= 20; i++) { eye.zoom(1); assert.ok(Math.abs(eye.target.z - i * 0.02528) < 1e-9) } run()
  const far = eye.dist; for (let i = 0; i < 9; i++) eye.zoom(-1); run(); for (let i = 0; i < 9; i++) eye.zoom(1); run()
  assert.ok(Math.abs(eye.dist - far) < 0.01); assert.deepEqual([eye.target.x, eye.target.y], [30, -40]); assert.ok(Math.hypot(eye.x - 30, eye.y + 40) < 1e-6)
  // (behind a hero on a big mount: the arm is never shorter than the mount allows)
  const who = { x: 0, y: 0, z: 40, arm: 12.5 }, see = () => { for (let i = 0; i < 90; i++) eye.update(1 / 60, 1.6, who as never); return eye.arm }
  eye.hero = true; eye.hz = 0; assert.ok(Math.abs(see() - 12.5) < 0.05); assert.ok(eye.nearest)
  eye.zoom(1); assert.ok(!eye.nearest); assert.ok(see() > 13.5); eye.zoom(-1); assert.ok(eye.nearest)
})
