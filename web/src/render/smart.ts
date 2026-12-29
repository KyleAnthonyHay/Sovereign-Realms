// Graphics "Smart", after UVLGraphics::UpdateSmart: one ladder of rungs, a tier and a share of the resolution each; down
// after 3 s slower than 60 a second by 12 % (two after 2 s slower by 60 %), up after 10 s in time. A rung that failed within
// 30 s is left alone for a minute, then two, four ... ten. Overhead and on foot keep a rung each.
// (A page cannot ask how busy the graphics card is: the original's "GPU under 62 %" for going up falls to that patience.)
import type { Quality } from './view.ts'

export const RUNGS: readonly (readonly [Quality, number])[] = [['high', 1], ['high', 0.85], ['medium', 0.85], ['medium', 0.7], ['low', 0.7], ['low', 0.6], ['low', 0.5]]
const NAME = { high: 'High', medium: 'Medium', low: 'Low' }, GOAL = (most: number) => 1000 / (most > 0 ? Math.min(60, most) : 60)
export class Smart {
  /** [overhead, on foot] */
  readonly rung: [number, number]
  private best: number; private foot = 0; private slow = 0; private crawl = 0; private good = 0; private rest = 4
  private sum = 0; private busy = 0; private n = 0
  private readonly shut = RUNGS.map(() => ({ until: 0, wait: 60 })); private rose = -1e9; private clock = 0
  /** the settings say what it runs at */
  told: () => void = () => {}
  /** the player's own limit of frames, 0: none; it aims no higher (UpdateSmart) */
  most = 60
  private readonly apply: (q: Quality, share: number) => void
  constructor(guess: Quality, kept: [number, number] | null, apply: (q: Quality, share: number) => void) {
    this.apply = apply; const at = guess === 'high' ? 0 : guess === 'medium' ? 2 : 4; this.best = at
    // (as it ended last time, a step better, and never more than a step under the guess)
    const start = (k: number) => Math.min(at + 1, Math.max(at, k - 1))
    this.rung = kept ? [start(kept[0]), start(kept[1])] : [at, Math.min(RUNGS.length - 1, at + 1)]
  }
  get summary() { const [q, s] = RUNGS[this.rung[this.foot]]; return `${NAME[q]}, ${Math.round(s * 100)} %` }
  put() { const [q, s] = RUNGS[this.rung[this.foot]]; this.apply(q, s); this.rest = 4; this.slow = this.crawl = this.good = 0 }
  /** a frame of the battle: how long since the last, and how long the page itself worked at it, ms; true if the rung changed */
  frame(ms: number, work: number, foot: boolean): boolean {
    if (+foot !== this.foot) { const a = this.rung[this.foot]; this.foot = +foot; if (this.rung[this.foot] !== a) { this.put(); return true } }
    if (ms > 250) return false
    this.sum += ms; this.busy += work; this.n++
    if (this.sum < 1000) return false
    const t = this.sum / 1000, avg = this.sum / this.n, mine = this.busy / this.n, k = this.rung[this.foot]; this.sum = this.busy = this.n = 0; this.clock += t
    if (this.rest > 0) { this.rest -= t; return false }
    // (a battle held up by the page's own work would not run faster with a poorer picture)
    const goal = GOAL(this.most), held = mine > goal
    this.slow = avg > goal * 1.12 && !held ? this.slow + t : 0; this.crawl = avg > goal * 1.6 && !held ? this.crawl + t : 0; this.good = avg < goal * 1.03 ? this.good + t : 0
    const down = this.crawl >= 2 ? 2 : this.slow >= 3 ? 1 : 0
    if (down && k < RUNGS.length - 1) {
      if (this.clock - this.rose < 30) { const s = this.shut[k]; s.until = this.clock + s.wait; s.wait = Math.min(600, s.wait * 2) }
      this.rung[this.foot] = Math.min(RUNGS.length - 1, k + down); this.put(); return true
    }
    if (this.good >= 10 && k > this.best && this.clock >= this.shut[k - 1].until) { this.rung[this.foot] = k - 1; this.rose = this.clock; this.put(); return true }
    return false
  }
}
