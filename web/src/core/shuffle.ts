// The sound of troops on the march, as the original makes it (VLGameMode.cpp TickShuffle): no loop, but single soft takes of a step.
// Those walking are gathered into groups (each joins the first group whose first member is within 7 m); a group of N makes
// min(2.2 sqrt N, 6.5) steps a second (1.3 times as many, and as loud, at a run), each 0.1 loud at most, full within 9 m of where
// the player looks and silent at 45 m. They are sound effects (the effects slider). Only for the ear.
import type { Sound } from './audio.ts'
import type { Unit, World } from '../sim/world.ts'

const VOLUME = 0.1, RATE = 2.2, MAX = 6.5, RUN = 1.3, NEAR = 9, RANGE = 45, RADIUS = 7
interface Group { first: Unit; us: Unit[]; running: number }

export class Shuffle {
  private timers = new Map<number, number>()
  private next = new Map<number, number>()
  private groups: Group[] = []
  step(S: Sound, world: World, team: number, dt: number) {
    const e = S.ear, G = this.groups; let n = 0
    if (e.pull < RANGE) for (const u of world.around(e.x, e.y, RANGE + RADIUS)) {
      // (the heroes have their own footfalls, an engine its wheels; one aboard, in a saddle or in the air makes none)
      if (u.dead || u.r.hero || u.r.siege || u.rider || u.on || u.kind === 'horse' || u.kind === 'lion' || u.jump > 0.02 || !(u.team === team || world.sight[team][world.seeCell(u.x, u.y)])) continue
      const v = Math.hypot(u.vx, u.vy); if (v < 0.4) continue
      let g: Group | null = null
      for (let i = 0; i < n; i++) { const q = G[i].first, dx = q.x - u.x, dy = q.y - u.y; if (dx * dx + dy * dy < RADIUS * RADIUS) { g = G[i]; break } }
      if (!g) { g = G[n] ?? (G[n] = { first: u, us: [], running: 0 }); n++; g.first = u; g.us.length = 0; g.running = 0 }
      g.us.push(u); if (v > (u.r.walk + u.r.run) * 0.5) g.running++
    }
    const next = this.next; next.clear()
    for (let i = 0; i < n; i++) {
      const g = G[i], N = g.us.length, run = g.running * 2 > N, rate = Math.min(RATE * Math.sqrt(N), MAX) * (run ? RUN : 1), gap = 1 / Math.max(rate, 0.1), had = this.timers.get(g.first.id)
      let left = (had !== undefined ? Math.min(had, gap * 1.3) : Math.random() * gap * 0.5) - dt
      if (left <= 0) {
        left = gap * (0.75 + 0.5 * Math.random())
        const from = g.us[Math.floor(Math.random() * N)], d = Math.hypot(from.x - e.x, from.y - e.y, e.pull), f = Math.min(1, Math.max(0, (RANGE - d) / (RANGE - NEAR)))
        // (a few sound thinner than a company)
        const vol = VOLUME * f * f * (0.7 + 0.3 * Math.min(1, Math.max(0, (N - 1) / 5))) * (run ? RUN : 1) * (0.8 + 0.2 * Math.random())
        if (vol > 0.004) S.step('shuffle', vol, (run ? 1.06 : 1) * (0.9 + 0.2 * Math.random()), false, S.side(from.x, from.y, 22))
      }
      next.set(g.first.id, left)
    }
    this.next = this.timers; this.timers = next
  }
}
