// The words and bars over work in hand, after DrawBuildFeedback (VLHUDBuild.cpp): a site's share and who raises it, a tree or
// a rock being cleared, the corners being mended, how far a tower to be would reach. Painted over the picture.
import { BUILDINGS, RULES, TROOPS } from './core/rules.ts'
import type { Game } from './game.ts'
import { hopOf, type Building, type Unit } from './sim/world.ts'
import { I, asset, clock } from './ui/dom.ts'

export interface Brush {
  g: CanvasRenderingContext2D
  P: (x: number, y: number, z: number) => { x: number; y: number; z: number }
  bar: (x: number, y: number, w: number, f: number, c: string, h?: number) => void
  shade: (g: CanvasRenderingContext2D, t: string, x: number, y: number, c?: string) => void
}
const RED = '#ff8a6e', PALE = '#f5e2b4', GOLD = '#ffdb73'

export class Signs {
  private g: Game
  private at = -1
  /** what stands in the Builders' orders after what they are at: "queued: Builder 2, #3"; what they are at now */
  private later = new Map<number | string, string>(); private now = new Set<number | string>()
  private faces = new Image()
  constructor(g: Game) { this.g = g; this.faces.src = asset('portraits.webp') }
  /** a bar with its hammer at the left and its words at the right (WorkBar) */
  private work(B: Brush, x: number, y: number, w: number, f: number, col: string, t: string, c: string) {
    const X = x + 9; this.g.plans.icon(I.hammer, X - w / 2 - 22, y - 7, 18); B.bar(X, y, w, f, col, 6)
    B.g.textAlign = 'left'; B.g.font = '700 12px Roboto'; B.shade(B.g, t, X + w / 2 + 6, y + 7, c); B.g.textAlign = 'center'
  }
  /** what is over a house: a site and who raises it, a mending, the next level, the recruit at work */
  over(B: Brush, b: Building, x: number, y: number) {
    const own = b.team === this.g.team, w = this.g.world, L = w.level(b)
    if (!b.done) { const [t, c] = this.site(b); this.work(B, x, y, 84, b.built, own ? '#f0b440' : '#f2664d', t, c); return }
    if (own && b.mending && b.hp < w.maxHp(b)) { this.work(B, x, y, 84, b.hp / w.maxHp(b), '#7fd04e', 'repairing', PALE); return }
    if (b.queue.length) {
      const t = TROOPS[b.queue[0]], left = ((1 - b.train) * t.time) / (L.speed ?? 1), n = b.queue.length, S = 26, c = B.g, X = x - 55 + S / 2
      const Y = Math.round(y), F = Math.round(X - 60 - S), T = Math.round(Y + 4.5 - S / 2)
      c.fillStyle = own ? 'rgba(10,11,8,.82)' : 'rgba(77,8,5,.92)'; c.fillRect(F - 2, T - 2, S + 4, S + 4)
      if (this.faces.complete && this.faces.naturalWidth) c.drawImage(this.faces, (t.portrait % 6) * 160, Math.floor(t.portrait / 6) * 160, 160, 160, F, T, S, S)
      if (!own) { c.fillStyle = 'rgba(190,30,16,.34)'; c.fillRect(F, T, S, S) }
      B.bar(X, Y, 110, b.train, GOLD, 9); c.textAlign = 'left'
      let r = X + 61; if (n > 1) { c.font = '700 16px Roboto'; B.shade(c, `x${n}`, r, Y + 10, PALE); r += c.measureText(`x${n}`).width + 6 }
      // (the time left is the web's own, for one's own)
      if (own) { c.font = '700 12px Roboto'; B.shade(c, clock(Math.ceil(left)), r, Y + 9, PALE) }
      c.textAlign = 'center'; c.font = '700 12px Roboto'; y -= 26
    }
    if (own && b.up > 0) { const U = BUILDINGS[b.kind].levels[b.level], X = x + 12, Y = Math.round(y), c = B.g; this.g.plans.icon(I.crown, X - 84, Y - 8, 24); B.bar(X, Y, 110, b.up, GOLD, 9); c.textAlign = 'left'; c.font = '700 14px Roboto'; B.shade(c, `level ${b.level + 1}  ${clock(Math.ceil((1 - b.up) * U.time))}`, X + 61, Y + 10, PALE); c.textAlign = 'center'; c.font = '700 12px Roboto' }
  }
  /** the arrow over the one whose row in a list the pointer is on (DrawUnitHighlight) */
  mark(B: Brush, u: Unit, k: number) {
    const p = B.P(u.px + (u.x - u.px) * k, u.py + (u.y - u.py) * k, u.pz + (u.z - u.pz) * k + hopOf(u, k) + (u.on ? 3.4 : 2.1)), t = performance.now() / 1000; if (p.z > 1) return
    const c = B.g, y = p.y - 6 - 6 * (0.5 + 0.5 * Math.sin(7 * t)); c.fillStyle = '#ffcf5c'; c.strokeStyle = 'rgba(0,0,0,.75)'; c.lineWidth = 2; c.lineJoin = 'round'; c.beginPath()
    c.moveTo(p.x, y); c.lineTo(p.x - 12, y - 14); c.lineTo(p.x - 4, y - 14); c.lineTo(p.x - 4, y - 26); c.lineTo(p.x + 4, y - 26); c.lineTo(p.x + 4, y - 14); c.lineTo(p.x + 12, y - 14); c.closePath(); c.stroke(); c.fill()
  }
  private read() {
    const g = this.g, w = g.world
    if (this.at === w.tick) return
    this.at = w.tick; this.later.clear(); this.now.clear()
    let n = 0
    for (const u of w.units) {
      if (u.kind !== 'builder' || u.dead || u.team !== g.team) continue
      n++
      let place = 0
      const see = (o: (typeof u)['order']) => {
        const k = o.t === 'build' ? o.id : o.t === 'fell' ? `t${o.i}` : null
        if (!place++) { if (k !== null) this.now.add(k); else if (o.t === 'idle') place = 0; return }
        if (k !== null && !this.later.has(k)) this.later.set(k, `queued: Builder ${n}, #${place}`)
      }
      see(u.order)
      for (const q of u.queue) see(q)
    }
  }
  /** what stands over a site: its share, how many are at it; or that nobody is */
  site(b: Building): [string, string] {
    const w = this.g.world, share = `${Math.floor(b.built * 100)}%`
    if (b.team !== this.g.team) return [share, PALE]
    this.read()
    if (b.workers || (b.kind !== 'mine' && w.inZone(b.team, b.x, b.y))) return [share + (b.workers > 1 ? `  x${b.workers}` : ''), PALE]
    const q = this.later.get(b.id)
    return q ? [q, PALE] : ['needs a Builder', RED]
  }
  /** trees and rocks being cleared, or to be; the castle's corners being mended; what is under repair */
  paint(B: Brush) {
    const g = this.g, w = g.world, { P } = B
    this.read(); B.g.textAlign = 'center'; B.g.font = '700 12px Roboto'
    const jobs = new Set<string>(); for (const k of this.now) if (typeof k === 'string') jobs.add(k); for (const k of this.later.keys()) if (typeof k === 'string') jobs.add(k)
    for (const k of jobs) {
      const i = +k.slice(1), t = w.works.thing(i)
      if (!t) continue
      const c = w.works.chop.get(i), n = c && w.tick - c.tick <= 1 ? c.n : 0, q = this.later.get(k), f = c ? c.t / t.time : 0
      const p = P(t.x, t.y, w.map.ground(t.x, t.y) + (t.rock ? w.works.rocks[-1 - i].r * 1.5 : g.view.scenery.crowns[i * 2]) + 0.6)
      if (p.z > 1) continue
      this.work(B, p.x, p.y, 84, f, '#f0b440', n || !q ? `${Math.floor(f * 100)}%${n > 1 ? `  x${n}` : ''}` : q, PALE)
    }
    for (const b of w.buildings) {
      if (b.team !== g.team || !b.done || b.dead) continue
      b.corners.forEach((c, i) => {
        if (!c.paid) return
        const q = w.cornerAt(b, i), a = P(q.x, q.y, b.z + 10.6); if (a.z > 1) return
        const l = this.later.get(b.id)
        this.work(B, a.x, a.y, 46, c.hp / w.cornerMax(b), '#7fd04e', b.workers ? `mending${b.workers > 1 ? `  x${b.workers}` : ''}` : l ?? 'needs a Builder', b.workers || l ? PALE : RED)
      })
    }
  }
  /** at the lowest point of the line round the castle, while something is placed */
  zone(B: Brush, low: { x: number; y: number } | null) { if (low) { B.g.textAlign = 'center'; B.g.font = '700 13px Roboto'; B.shade(B.g, 'Temple\'s zone: no Builder needed', low.x, low.y + 16, '#ffd152') } }
  reach(B: Brush, low: { x: number; y: number } | null, r: number, ok: boolean) { if (low) { B.g.textAlign = 'center'; B.g.font = '700 13px Roboto'; B.shade(B.g, `Base reach ${Math.round(r)} m  |  +30% max downhill`, low.x, low.y + 16, ok ? '#f0be5a' : RED) } }
}
/** how long a site has to go at the rate it rises now; 0: it waits */
export const siteRate = (g: Game, b: Building) => Math.min(RULES.perSite, b.workers) + (b.kind !== 'mine' && g.world.inZone(b.team, b.x, b.y) ? 1 : 0)
