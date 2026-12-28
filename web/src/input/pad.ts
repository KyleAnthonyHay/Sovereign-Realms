// A gamepad, as the original has it: the left stick goes, the right stick turns and zooms, the right trigger runs, draws the bow or
// lifts the spyglass, Y goes in and out of the hero, A jumps, X draws the sword, B dives, the right shoulder strikes, the left one is
// the bow's other hand. VLKing.cpp:4392-4706, VLArcherCombat.cpp:713-725, VLSpy.cpp:186, VLLion.cpp:451, VLOverviewNavigation.h.
import type { Game } from '../game.ts'

/** the buttons' places in the browser's standard layout */
export const PAD = { A: 0, B: 1, X: 2, Y: 3, LB: 4, RB: 5, RT: 7, START: 9, UP: 12, DOWN: 13 } as const
/** the sticks' dead middle (Config/DefaultInput.ini), and from where the trigger counts */
const DEAD = 0.25, PULL = 0.4
const live = (v: number | undefined) => { const a = Math.abs(v ?? 0); return a > DEAD ? Math.sign(v!) * Math.min(1, (a - DEAD) / (1 - DEAD)) : 0 }

export class Pad {
  /** the sticks: right and up are more */
  lx = 0; ly = 0; rx = 0; ry = 0; private down = 0; private was = 0
  get rt() { return this.is(PAD.RT) }
  is(b: number) { return !!(this.down & (1 << b)) }
  /** pressed since the last look */
  hit(b: number) { return !!(this.down & ~this.was & (1 << b)) }
  let(b: number) { return !!(~this.down & this.was & (1 << b)) }
  /** looks at it, once a frame; `off`: nobody listens, but what is held then is not a press afterwards. False: none is there */
  read(off = false): boolean {
    this.was = this.down; this.down = 0; this.lx = this.ly = this.rx = this.ry = 0
    let p: Gamepad | null = null
    try { for (const q of navigator.getGamepads?.() ?? []) if (q?.connected && q.buttons.length > 9 && (!p || q.mapping === 'standard' && p.mapping !== 'standard')) p = q } catch { /* the page may not (an embedding site's policy) */ }
    if (!p) return false
    for (let i = 0; i < p.buttons.length && i < 17; i++) { const b = p.buttons[i]; if (i === PAD.RT || i === 6 ? b.value > PULL : b.pressed) this.down |= 1 << i }
    if (off) this.was = this.down
    else { this.lx = live(p.axes[0]); this.ly = -live(p.axes[1]); this.rx = live(p.axes[2]); this.ry = -live(p.axes[3]) }
    return true
  }
}

/** 80 degrees, and 0.43 of the way out, a second at the stick's end (VLOverviewNavigation.h:15, 21); a notch of the wheel is 0.032 */
const TURN = (80 * Math.PI) / 180, ZOOM = 0.43 / 0.032
/** what the buttons and the right stick ask in a battle; the left stick is read where the way's keys are (Game.steer, Lead.steer) */
export function playPad(g: Game, dt: number) {
  const p = g.pad, e = g.eye, L = g.led
  if (!p.read(g.paused || g.shut || g.helm.ask.length > 0)) { L.hold(false, false); return }
  if (p.hit(PAD.Y)) g.inOut()
  if (p.rx) e.turn(-p.rx * TURN * dt)
  // (through his eyes the original's stick does nothing up and down; here it looks up and down, for want of a mouse)
  if (p.ry) { if (e.card) e.show(null); else if (e.first) e.hpitch = Math.min(1.4, Math.max(-1.4, e.hpitch - p.ry * TURN * 0.7 * dt)); else e.zoom(-p.ry * ZOOM * dt) }
  const k = g.hero ? L.unit : null
  if (!k) { L.hold(false, false); return }
  if (p.hit(PAD.A) && k.ctrl) g.do({ c: 'jump', id: k.id })
  if (p.hit(PAD.X) && k.kind === 'king') g.do({ c: 'draw', id: k.id })
  // (the mouse's left and right button, by who he is: David strikes from the lion's back with the right one)
  const rb = p.is(PAD.RB), lb = p.is(PAD.LB), up = k.kind === 'king' && !!k.on && !!g.world.unit(k.on)?.fly
  if (k.kind === 'spy') L.hold(p.rt, lb); else if (k.r.siege) L.hold(false, false); else if (k.r.ranged) L.hold(lb, p.rt); else L.hold(rb && !up, rb && up)
}
