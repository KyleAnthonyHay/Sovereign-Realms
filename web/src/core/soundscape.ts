// The island's standing voices by where the eye is (the original's VLSoundscape.cpp: levels, distances, pans), and the sounds
// that come of watching the troops rather than of an event: a bowstring drawn, a catapult's winch and latch. Only for the ear.
import type { Sound } from './audio.ts'
import type { GameMap } from './map.ts'
import type { World } from '../sim/world.ts'

const CELL = 4
const smooth = (a: number, b: number, x: number) => { const t = Math.min(1, Math.max(0, (x - a) / (b - a))); return t * t * (3 - 2 * t) }
/** 1 within `a` metres, 0 at `b`, squared */
const fade = (a: number, b: number, d: number) => { const t = Math.min(1, Math.max(0, (b - d) / (b - a))); return t * t }

export class Soundscape {
  private n: number
  private half: number
  /** for every 4 m cell: the nearest cell of the sea's shore, and of a river */
  private sea: Int32Array
  private river: Int32Array
  private drawing = new Set<number>()
  private siege = new Map<number, { cool: number; top: number; creak: number; swing: boolean }>()
  private towers = new Map<number, { cool: number; top: number; creak: number }>()
  constructor(map: GameMap) {
    const n = this.n = Math.ceil((map.half * 2) / CELL), H = this.half = map.half
    // sea: the low water that reaches the map's edge; every other water is a river
    const kind = new Uint8Array(n * n)
    for (let j = 0; j < n; j++) for (let i = 0; i < n; i++) { const w = map.water((i + 0.5) * CELL - H, (j + 0.5) * CELL - H); kind[j * n + i] = w < -50 ? 0 : w < 0.2 ? 1 : 2 }
    const near = (want: number, shore: boolean) => {
      const at = new Int32Array(n * n).fill(-1), d = new Float32Array(n * n).fill(1e9)
      for (let j = 0; j < n; j++) for (let i = 0; i < n; i++) { const k = j * n + i; if (kind[k] !== want) continue; if (shore && !((i > 0 && !kind[k - 1]) || (i < n - 1 && !kind[k + 1]) || (j > 0 && !kind[k - n]) || (j < n - 1 && !kind[k + n]))) continue; at[k] = k; d[k] = 0 }
      const take = (k: number, i: number, j: number, q: number) => { const s = at[q]; if (s < 0) return; const dd = Math.hypot(i - (s % n), j - Math.floor(s / n)); if (dd < d[k]) { d[k] = dd; at[k] = s } }
      for (let j = 0; j < n; j++) for (let i = 0; i < n; i++) { const k = j * n + i; if (i > 0) take(k, i, j, k - 1); if (j > 0) { take(k, i, j, k - n); if (i > 0) take(k, i, j, k - n - 1); if (i < n - 1) take(k, i, j, k - n + 1) } }
      for (let j = n - 1; j >= 0; j--) for (let i = n - 1; i >= 0; i--) { const k = j * n + i; if (i < n - 1) take(k, i, j, k + 1); if (j < n - 1) { take(k, i, j, k + n); if (i < n - 1) take(k, i, j, k + n + 1); if (i > 0) take(k, i, j, k + n - 1) } }
      return at
    }
    this.sea = near(1, true); this.river = near(2, false)
  }
  private to(grid: Int32Array, x: number, y: number) {
    const n = this.n, i = Math.min(n - 1, Math.max(0, Math.floor((x + this.half) / CELL))), j = Math.min(n - 1, Math.max(0, Math.floor((y + this.half) / CELL))), s = grid[j * n + i]
    if (s < 0) return null
    const sx = ((s % n) + 0.5) * CELL - this.half, sy = (Math.floor(s / n) + 0.5) * CELL - this.half
    return { x: sx, y: sy, d: Math.hypot(sx - x, sy - y) }
  }
  /** the loops' levels, a few times a second. `dark`: 0 by day .. 1 at night */
  voices(S: Sound, world: World, team: number, dark: number) {
    // (only the coast and the river fade as the view is pulled back, eased over 300 m down to 0.3: VLSoundscape.cpp ZoomFade)
    const e = S.ear, far = 1 - 0.7 * smooth(0, 300, e.pull)
    S.level('ambient', 0.15, 0, 1, 0.9)
    const c = this.to(this.sea, e.x, e.y), r = this.to(this.river, e.x, e.y)
    S.level('coast', c ? 0.2 * fade(25, 90, c.d) * far : 0, c ? S.side(c.x, c.y, 40) * 0.7 : 0, 1, 0.5)
    S.level('river', r ? 0.21 * fade(10, 45, r.d) * far : 0, r ? S.side(r.x, r.y, 20) * 0.7 : 0, 1, 0.5)
    S.level('night', 0.14 * smooth(0.1, 0.85, dark), 0, 1, 1.2)
    // a hull's timbers and wash, a catapult's wheels: the three nearest, silent when still
    const sum = (l: number[]) => { l.sort((a, b) => b - a); return Math.min(1, (l[0] ?? 0) + (l[1] ?? 0) * 0.6 + (l[2] ?? 0) * 0.4) }
    const boats: number[] = [], rolls: number[] = []
    let bs = 0, rs = 0, bx = 0, rx = 0, bw = 0, rw = 0
    for (const s of world.ships) {
      if (s.dead || !(s.team === team || world.spots1(team, s.x, s.y))) continue
      const k = smooth(0.4, 6.5, Math.abs(s.speed)), v = k * fade(15, 70, Math.hypot(s.x - e.x, s.y - e.y, e.pull)); if (v <= 0.002) continue
      boats.push(v); bs = Math.max(bs, k); bx += S.side(s.x, s.y, 40) * v; bw += v
    }
    for (const u of world.units) {
      if (!u.r.siege || u.dead || u.rider || !(u.team === team || world.sight[team][world.seeCell(u.x, u.y)])) continue
      const k = smooth(0.12, 1.1, Math.hypot(u.vx, u.vy)), v = k * fade(9, 45, Math.hypot(u.x - e.x, u.y - e.y, e.pull)); if (v <= 0.002) continue
      rolls.push(v); rs = Math.max(rs, k); rx += S.side(u.x, u.y, 25) * v; rw += v
    }
    S.level('boat', 0.3 * sum(boats), bw ? (bx / bw) * 0.7 : 0, 0.92 + 0.12 * bs, 0.4)
    S.level('roll', 0.28 * sum(rolls), rw ? (rx / rw) * 0.7 : 0, 0.9 + 0.15 * rs, 0.4)
  }
  /** once a step of the battle: a bow is drawn (a creak), a catapult is wound (woodwork) and its arm latches (a click) */
  step(S: Sound, world: World, team: number, dt: number) {
    const e = S.ear
    if (e.pull > 70) { this.drawing.clear(); return }
    for (const u of world.around(e.x, e.y, 62)) {
      if (!u.r.ranged || u.dead || !(u.team === team || world.sight[team][world.seeCell(u.x, u.y)])) continue
      if (u.r.siege) {
        let q = this.siege.get(u.id); if (!q) this.siege.set(u.id, (q = { cool: 0, top: 1, creak: 0, swing: false }))
        const winding = u.swing >= 0
        if (winding && !q.swing) S.at('wood', u.x, u.y, 0.45)
        q.swing = winding
        // (reloading: the winch creaks for the first four fifths, the arm drops onto its latch at .6)
        if (u.cool > 0) {
          if (u.cool > q.cool + 0.5) q.top = u.cool
          const was = 1 - q.cool / q.top, now = 1 - u.cool / q.top
          if (q.cool > 0 && was < 0.6 && now >= 0.6) S.at('load', u.x, u.y, 0.35, 0.95 + Math.random() * 0.1)
          if ((q.creak -= dt) <= 0 && now < 0.8) { q.creak = 1.7; S.at('wood', u.x, u.y, 0.3, 1, 35) }
        }
        q.cool = u.cool
      } else {
        const on = u.swing >= 0
        if (on && !this.drawing.has(u.id)) { this.drawing.add(u.id); S.at('bowDraw', u.x, u.y, 0.35) } else if (!on) this.drawing.delete(u.id)
      }
    }
    // the Catapult Towers' engines (VLCatapultTower.cpp): a creak every 1.5 s while the arm is wound down (6 .. 34 % of the reload) and let
    // up again (from 84 %), the first 0.8 s after the throw; the latch's click, lower and 15 % louder than a catapult's, as it locks at 34 %
    for (const b of world.buildings) {
      if (b.kind !== 'cattower' || !b.done || Math.abs(b.x - e.x) > 62 || Math.abs(b.y - e.y) > 62 || !(b.team === team || world.spots1(team, b.cx, b.cy))) continue
      let q = this.towers.get(b.id); if (!q) this.towers.set(b.id, (q = { cool: b.cool, top: 6.5, creak: 0 }))
      if (b.cool > 0 && !b.mending) {
        if (b.cool > q.cool + 0.5) q.creak = 0.8
        q.top = Math.max(1, (world.level(b).every ?? 8) - 1.5)          // (the reload: what is left of its interval after the wind-up, STONE.towerWind)
        const was = 1 - q.cool / q.top, now = 1 - b.cool / q.top
        if (q.cool > b.cool && q.cool - b.cool < 0.3 && was < 0.34 && now >= 0.34) { const v = 0.35 * 1.15 * fade(9, 60, Math.hypot(b.x - e.x, b.y - e.y, e.pull)) * (0.85 + 0.15 * Math.random()); if (v > 0.004) S.play('load', v, 0.85 * (0.95 + Math.random() * 0.1), S.side(b.x, b.y, 30)) }
        if ((q.creak -= dt) <= 0 && ((now > 0.06 && now < 0.34) || now > 0.84)) { q.creak = 1.5; S.at('wood', b.x, b.y, 0.35, 1, 40) }
      }
      q.cool = b.cool
    }
    if (this.siege.size > 40) for (const id of this.siege.keys()) if (!world.unit(id)) this.siege.delete(id)
  }
}
