// King David's run on the loading screen: he keeps himself safe until a player takes the reins, then it is the player's
import test from 'node:test'
import assert from 'node:assert/strict'
import { Runner } from '../src/ui/run.ts'

const WIDE = 640, KX = 160
const go = (r: Runner, from: number, secs: number, down = false) => { let hits = 0, was = r.stumble; for (let t = from; t < from + secs; t += 1 / 60) { r.advance(t, 0, down, WIDE, KX); if (r.stumble > was) hits++; was = r.stumble } return hits }

test('until somebody jumps he jumps and ducks by himself, and sets no best', () => {
  let hits = 0
  for (let seed = 1; seed <= 12; seed++) { const r = new Runner(seed * 7919); hits += go(r, 0, 60); assert.equal(r.player, false); assert.equal(r.best, 0); assert.ok(r.score > 0) }
  assert.ok(hits <= 2, `${hits} stumbles in twelve minutes`)
})

test('the first jump takes the reins: the score starts again, and what he then runs into costs it', () => {
  const r = new Runner(7919); go(r, 0, 6); assert.ok(r.score > 50) // (a pair of barrels right at the slow start trips him: so it does in the original, hence this seed)
  r.advance(6.02, 1, false, WIDE, KX); assert.equal(r.player, true); assert.ok(r.score < 1); assert.ok(r.y > 0)
  assert.ok(go(r, 6.04, 20) > 0, 'nobody jumps for him now'); assert.ok(r.best > 0); assert.ok(r.score < r.best + 400)
})

test('down makes him duck on the ground and come down sooner in the air', () => {
  const air = (down: boolean) => { const r = new Runner(3); r.advance(0, 0, false, WIDE, KX); r.advance(0.01, 1, false, WIDE, KX); let t = 0.01; do { t += 1 / 60; r.advance(t, 0, down && t > 0.2, WIDE, KX) } while (r.y > 0 && t < 3); if (down) { r.advance(t + 0.02, 0, true, WIDE, KX); assert.equal(r.ducking, true) } return t }
  assert.ok(air(true) < air(false) - 0.05)
})
