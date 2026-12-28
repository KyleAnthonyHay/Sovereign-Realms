// F7 of the DEV tools, after UVLDevTools::SetControl: the whole interface acts for one's own side, the foe's, or for whichever
// side the thing clicked belongs to. The foe's commander is held meanwhile.
import { ME } from './core/me.ts'
import type { Game } from './game.ts'

export type Control = 0 | 1 | 2          // (one's own, the foe's, both)
export class Sides {
  private g: Game
  readonly home: number
  control: Control = 0
  /** the foe's commander stands still */
  held = false
  constructor(g: Game) { this.g = g; this.home = g.team }
  get may() { const g = this.g; return g.orders.dev && (!g.link.online || g.orders.host === g.link.me) }
  set(c: Control) {
    const g = this.g
    if (!this.may && c) return
    if (g.hero) g.heroMode(false)
    this.control = c; this.hold(c !== 0); g.placing = null; g.mode = null; g.draft = []
    this.act(c === 1 ? 1 - this.home : this.home)
    if (c !== 2 || g.sel.some((u) => u.team !== g.team)) g.sel = g.sel.filter((u) => u.team === g.team)
    g.ships = g.ships.filter((s) => s.team === g.team)
  }
  /** the host turned the tools off: everyone is himself again */
  tend() { if (this.control && !this.may) this.set(0) }
  cycle() { this.set(((this.control + 1) % 3) as Control); this.g.sound.play('click', 0.5) }
  hold(on: boolean) {
    const g = this.g, foe = 1 - this.home
    if (g.link.online || !g.ais.length || this.held === on) return
    this.held = on; g.send1({ c: 'dev', k: 'hold', u: [], t: foe as 0 | 1 })
  }
  /** the interface, the fog and the colours become this side's */
  act(t: number) {
    const g = this.g
    if (t === g.team) return
    g.team = ME.team = t; g.hover = g.hoverPort = null; g.hoverMine = -1; g.port = null; g.mineAt = -1; g.view.changed(g.world)
  }
  /** with both in hand the side follows what is clicked */
  follow(t: number) { if (this.control === 2 && t !== this.g.team) { this.act(t); this.g.sel = []; this.g.ships = []; this.g.bld = null } }
}
