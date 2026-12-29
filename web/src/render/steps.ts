// Footsteps: a sound each time a foot is planted, by what lies under it, and the white dust of a run, a hard stop and a landing.
// After VLKing.cpp (PlayFootstep, SurfaceUnder) and VLFootDust.
import { DUSTS, ROCK, WOOD, groundAt } from './ground.ts'
import type { Sound } from '../core/audio.ts'
import { ME } from '../core/me.ts'
import type { Unit, World } from '../sim/world.ts'
import type { Fx } from './fx.ts'

/** one foot down (r: 0 walking .. 1 running), a landing (fall: how fast, cm/s) or a skid */
interface Step { u: Unit; x: number; y: number; z: number; r: number; fall: number; skid: boolean; paw: boolean }
/** full this near to where one looks, gone this far off (metres) */
const NEAR = 9, FAR = 45, VOICES = 6

export class Steps {
  private list: Step[] = []; private n = 0
  /** bare stone and gravel of the ground, a byte a cell (assets.ts) */
  floor: { n: number; data: Uint8Array } | null = null
  /** the ground under the last step asked about (ground.ts) */
  kind = 0
  private tint: [number, number, number] = [1, 1, 1]
  private skids = new Map<number, number>()
  add(u: Unit, x: number, y: number, z: number, r: number, fall = 0, skid = false, paw = false) {
    const s = this.list[this.n] ?? (this.list[this.n] = { u, x, y, z, r, fall, skid, paw }); if (this.n < 95) this.n++
    s.u = u; s.x = x; s.y = y; s.z = z; s.r = r; s.fall = fall; s.skid = skid; s.paw = paw
  }
  private under(w: World, s: Step): 'step' | 'stepStone' | 'stepWood' {
    if (s.u.rider || w.map.deck(s.x, s.y) !== null) return 'stepWood'
    // (the Temple's steps and hall and the Church are laid stone; the yards are earth, as the original's)
    for (const b of w.buildings) if ((b.kind === 'castle' || b.kind === 'church') && Math.abs(b.x - s.x) < 40 && Math.abs(b.y - s.y) < 40 && w.gapTo(b, s.x, s.y) < 0.3) return 'stepStone'
    const g = this.kind = groundAt(w.map, this.floor, s.x, s.y)
    return g === ROCK ? 'stepStone' : g === WOOD ? 'stepWood' : 'step'
  }
  /** `own`: the one in the player's hand, always heard in full; the others the fainter the further from (x, y) */
  play(w: World, S: Sound, fx: Fx, own: number, x: number, y: number, span: number) {
    const now = w.time
    let voices = 0
    for (let i = 0; i < this.n; i++) {
      const s = this.list[i], u = s.u, mine = u.id === own
      // dust: the king and the one in a player's hand
      if (u.kind === 'king' || u.ctrl) {
        const seen = u.team === ME.team || w.sees(ME.team, u), v = Math.hypot(u.vx, u.vy) || 1, bx = -u.vx / v, by = -u.vy / v
        if (seen && !s.paw && !u.rider) {
          // (pale dust, tinted by what he walks on: earth, grass, sand, stone, planks)
          const D = DUSTS[groundAt(w.map, this.floor, s.x, s.y)].thin, c = this.tint; c[0] = 0.5 * (0.97 + D[0]); c[1] = 0.5 * (0.96 + D[1]); c[2] = 0.5 * (0.93 + D[2])
          if (s.fall > 320) { const k = Math.min(1, Math.max(0, (s.fall - 190) / 710)), e = k * k * (3 - 2 * k); fx.puffs(s.x, s.z, -s.y, bx, -by, 9 + Math.round(3 * e), 1.6 + 0.55 * e, c) }
          else if (s.skid) { if (now - (this.skids.get(u.id) ?? -1) > 0.07) { this.skids.set(u.id, now); fx.puffs(s.x - bx * 0.14, s.z, -(s.y - by * 0.14), -bx, by, 2, 1.2, c) } continue }
          else if (s.r > 0.5) fx.puffs(s.x, s.z, -s.y, bx, -by, 4, 1, c)
        }
      }
      if (s.skid || (s.fall && s.fall <= 150)) continue
      // (only the heroes and the beasts have footfalls of their own, VLTroop.cpp: the troops' steps are the shuffle, core/shuffle.ts)
      if (!u.r.hero && !s.paw) continue
      let fade = 1; if (!mine) { const d = Math.hypot(s.x - x, s.y - y); fade = 1 - Math.min(1, Math.max(0, (d - NEAR) / (FAR - NEAR))); fade *= fade * Math.min(1, 60 / (span + 1)); if (fade < 0.02 || voices >= VOICES) continue; voices++ }
      const r = s.fall ? 1 : Math.min(1, s.r)
      S.step(this.under(w, s), fade * (0.09 + 0.08 * r) * (1 - 0.15 * Math.random()), (1 + 0.1 * r) * (0.94 + 0.12 * Math.random()) * (s.paw ? 0.78 : 1), mine)
    }
    this.n = 0; if (this.skids.size > 50) this.skids.clear()
  }
}
