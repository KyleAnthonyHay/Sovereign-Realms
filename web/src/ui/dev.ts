// The original's DEV panel (F10), after VLHUDDev.cpp: the hour, whose side is in hand, stores, builds, the map. Between players
// it is the host's and serves both kingdoms alike; the others read what is on.
import type { Game } from '../game.ts'
import { CYCLE, DAY, HOURS } from '../render/day.ts'
import type { Control } from '../sides.ts'
import type { DevTool } from '../sim/dev.ts'
import { h, set } from './dom.ts'

export class DevPanel {
  readonly root = h('div.dev.panel')
  private live: (() => void)[] = []; private g: Game; private kind = ''
  constructor(g: Game) { this.g = g }
  private make(mine: boolean) {
    const g = this.g, v = g.view, w = g.world, S = g.sides, net = g.link.online, does = (k: DevTool) => { g.do({ c: 'dev', k, u: g.sel.length ? g.sel.map((u) => u.id) : g.lead ? [g.lead.id] : [] }) }
    this.live = []
    const btn = (t: string, f: () => void, on?: () => boolean, name?: () => string) => { const b = h('button', { onclick: () => { f(); g.sound.play('click', 0.4); this.update() } }, t); if (on || name) this.live.push(() => { if (on) b.classList.toggle('on', on()); if (name) set(b, name()) }); return b }
    const row = (...b: HTMLElement[]) => h('div.seg', null, ...b), head = (t: string, say?: () => string) => { const s = h('span'); if (say) this.live.push(() => set(s, say())); return h('div.dh', null, h('b', null, t), s) }
    const flag = (k: 'rich' | 'quick' | 'eyes') => !!w.cheat?.[k][g.team]
    // (between players the hour is an order, so that all see the same)
    const sky = (shift: number, hour: number | null, rate: number) => { v.shift = shift; v.hour = hour; v.rate = rate; if (net) g.do({ c: 'dev', k: 'sky', u: [], v: [shift, hour ?? -1, rate] }) }
    const now = () => v.hour ?? v.clock(w) % CYCLE
    const hour = () => { const t = v.day.time, m = Math.floor(((t < DAY ? t / DAY : 1 + (t - DAY) / (CYCLE - DAY)) * 720 + 360) % 1440); return `${String(Math.floor(m / 60)).padStart(2, '0')}:${String(m % 60).padStart(2, '0')}` }
    const hide = () => { document.querySelector<HTMLElement>('#ui')!.style.visibility = 'hidden' }
    const mode = !net ? (g.setup.mode === 'max' ? 'TEST WORLD' : '') : g.setup.mode === 'max' ? 'DEV MAX' : g.setup.mode === 'blank' ? 'DEV BLANK' : 'DEV MODE'
    const title = (t: string) => h('div.dh', null, h('b.gold', null, t), h('span', null, mode + ' ', h('kbd', null, 'F10')))
    if (!mine) this.root.replaceChildren(title('HOST SETTINGS'), head('Time', hour), head('Infinite resources', () => (flag('rich') ? 'On' : 'Off')), head('Instant build', () => (flag('quick') ? 'On' : 'Off')), h('small', null, 'Host settings apply to both kingdoms'))
    else {
      const names = net ? ['Host', 'Visitor', 'Both'] : ['Player', 'Enemy', 'Both'], k = () => g.lead, riding = () => !!k()?.on
      this.root.replaceChildren(title('DEV TOOLS'),
        head('Time', hour),
        row(...Object.entries(HOURS).map(([n, t]) => btn(n, () => { if (v.hour !== null) sky(v.shift, t, v.rate); else sky(v.shift + t - now(), null, v.rate) }))),
        row(btn('Pause', () => { if (v.hour === null) sky(v.shift, now(), v.rate); else sky(v.shift + v.hour - v.clock(w) % CYCLE, null, v.rate) }, () => v.hour !== null, () => (v.hour !== null ? 'Resume' : 'Pause')), ...[1, 10, 60].map((n) => btn(`${n}x`, () => sky(v.shift, v.hour, n), () => v.hour === null && v.rate === n))),
        head('Control', () => (net ? `${g.team === S.home ? 'Host' : 'Visitor'}  /  F7` : `acting for ${g.team === S.home ? 'you' : 'the enemy'}  ·  F7`)),
        row(...names.map((n, i) => btn(n, () => S.set(i as Control), () => S.control === i))),
        ...(net ? [] : [row(btn('', () => { if (S.control === 1) S.hold(!S.held) }, () => S.held, () => (S.control === 2 ? 'Both AI commanders held' : S.control === 0 ? 'Enemy AI: runs (you play your side)' : S.held ? 'Enemy AI: HELD while you control it' : 'Enemy AI: running')))]),
        head('Resources', () => (net ? 'both kingdoms' : `${g.team === S.home ? '' : 'enemy: '}${Math.floor(g.realm.gold)} gold  ${Math.floor(g.realm.food)} food`)),
        row(btn('+1,000 gold', () => does('gold')), btn('+1,000 food', () => does('food'))), row(btn('', () => does('rich'), () => flag('rich'), () => `Infinite resources: ${flag('rich') ? 'ON' : 'off'}`)),
        head('Builds'), row(btn('', () => does('quick'), () => flag('quick'), () => `Instant build: ${flag('quick') ? 'ON' : 'off'}`)), row(btn('Finish all builds now', () => does('finish'))),
        head('Map', net ? () => 'both kingdoms' : undefined),
        ...(net ? [row(btn('Heal & repair', () => does('heal')), btn('Hide UI (F6)', hide))] : [
          row(btn('', () => { if (riding()) g.do({ c: 'dismount', u: [k()!.id] }); else does('lion') }, riding, () => (riding() ? 'Dismount' : 'Ride Lion of Judah')), btn('Ride Horse', () => { if (!riding()) does('horse') })),
          row(btn('', () => does('eyes'), () => w.fog && !flag('eyes'), () => (w.fog && !flag('eyes') ? 'Fog: ON' : 'Fog: off')), btn('Heal & repair', () => does('heal'))),
          row(btn('Hide UI   (F6 to restore)', hide)), row(btn('Unstick selected  (F8)', () => does('unstick')))]),
        ...(net ? [h('small', null, 'Changes apply to both kingdoms')] : []))
    }
  }
  update() {
    const mine = this.g.sides.may, k = `${mine}`
    if (k !== this.kind) { this.kind = k; this.make(mine) }
    for (const f of this.live) f()
  }
}
