// The original's DEV panel (F10): the hour, stores, builds, healing. Only in a battle played alone.
import type { Game } from '../game.ts'
import { CYCLE, DAY, HOURS } from '../render/day.ts'
import type { DevTool } from '../sim/dev.ts'
import { h, set } from './dom.ts'

export class DevPanel {
  readonly root = h('div.dev.panel')
  private live: (() => void)[] = []
  constructor(g: Game) {
    const v = g.view, w = g.world, does = (k: DevTool) => { g.do({ c: 'dev', k, u: g.sel.length ? g.sel.map((u) => u.id) : g.lead ? [g.lead.id] : [] }); g.sound.play('click', 0.5) }
    const btn = (t: string, f: () => void, on?: () => boolean, name?: () => string) => { const b = h('button', { onclick: () => { f(); g.sound.play('click', 0.4); this.update() } }, t); if (on || name) this.live.push(() => { if (on) b.classList.toggle('on', on()); if (name) set(b, name()) }); return b }
    const row = (...b: HTMLElement[]) => h('div.seg', null, ...b), head = (t: string, say?: () => string) => { const s = h('span'); if (say) this.live.push(() => set(s, say())); return h('div.dh', null, h('b', null, t), s) }
    const flag = (k: 'rich' | 'quick' | 'eyes') => !!w.cheat?.[k][g.team]
    this.root.append(h('div.dh', null, h('b.gold', null, 'DEV TOOLS'), h('kbd', null, 'F10')),
      head('Time', () => { const t = v.day.time, m = Math.floor(((t < DAY ? t / DAY : 1 + (t - DAY) / (CYCLE - DAY)) * 720 + 360) % 1440); return `${String(Math.floor(m / 60)).padStart(2, '0')}:${String(m % 60).padStart(2, '0')}` }),
      row(...Object.entries(HOURS).map(([n, t]) => btn(n, () => { if (v.hour !== null) v.hour = t; else v.shift += t - v.day.time }))),
      row(btn('Hold', () => { if (v.hour === null) v.hour = v.day.time; else { v.shift += v.hour - (v.day.time = v.clock(w)); v.hour = null } }, () => v.hour !== null), ...[1, 10, 60].map((n) => btn(`${n}x`, () => { v.rate = n }, () => v.rate === n))),
      head('Stores'), row(btn('+1,000 gold', () => does('gold')), btn('+1,000 food', () => does('food'))), row(btn('Without end', () => does('rich'), () => flag('rich'))),
      head('Builds'), row(btn('At once', () => does('quick'), () => flag('quick')), btn('Finish all now', () => does('finish'))),
      head('Map'), row(btn('Ride the Lion', () => does('lion')), btn('Ride a horse', () => does('horse'))), row(btn('No fog', () => does('eyes'), () => flag('eyes')), btn('Heal, repair', () => does('heal'))), row(btn('Unstick the chosen (F8)', () => does('unstick'))))
    this.update()
  }
  update() { for (const f of this.live) f() }
}
