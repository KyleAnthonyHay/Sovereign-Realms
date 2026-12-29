// The panels of one played by hand: who he is and how he fares, his mount, the keys that matter now, whom he commands,
// the other hero, and the sign of command mode. After the original's VLHUDHero.
import type { Game } from '../game.ts'
import { RULES, TROOPS } from '../core/rules.ts'
import { MOUNT } from '../sim/mounts.ts'
import type { Unit } from '../sim/world.ts'
import { clock, h, portrait, set } from './dom.ts'

const show = (e: HTMLElement, on: boolean) => { if (e.hidden === on) e.hidden = !on }
const tint = (f: number) => (f > 0.55 ? '' : f > 0.28 ? '#e9bb3d' : 'var(--red)')
type Key = readonly [string, string]
const keys = (l: readonly Key[]) => l.map(([k, t]) => h('span', null, h('kbd', null, k), t))
const OPEN = 'sr-herocard'

export class HeroHud {
  private g: Game
  readonly parts: HTMLElement[]
  private chip = h('button.hchip.panel', ); private card = h('div.hcard.panel'); private others = h('div.hothers'); private left: HTMLElement
  private sign = h('div.csign', null, 'COMMAND MODE'); private bottom: HTMLElement; private hints = h('div.hkeys'); private sys = h('div.hkeys.hsys')
  private name = h('b'); private hp = h('b'); private fill = h('i'); private face = h('span'); private pill: HTMLElement
  private mount: HTMLElement; private mname = h('span'); private mhp = h('span'); private mfill = h('i')
  private call: HTMLElement; private fell = h('div.fell.panel')
  private open = false; private was: Record<string, string> = {}
  constructor(g: Game) {
    this.g = g; try { this.open = localStorage.getItem(OPEN) === '1' } catch { /* closed */ }
    const tip = () => { this.chip.title = `${this.open ? 'Close the card' : 'Whom you command'}\nClick: who follows you, your platoon and how to command them.\n(Hold Alt for the pointer in the mouse-look view.)` }; tip()
    this.chip.onclick = () => { this.open = !this.open; try { localStorage.setItem(OPEN, this.open ? '1' : '0') } catch { /* fine */ } tip(); g.sound.play('click', 0.4) }
    this.left = h('div.hleft', null, this.chip, this.card, this.others)
    this.mount = h('div.hmount.panel', null, h('div', null, this.mname, this.mhp), h('div.bar', null, this.mfill))
    this.pill = h('div.hpill.panel', null, this.face, h('div', null, h('div.hn', null, this.name, this.hp), h('div.bar', null, this.fill)))
    this.call = h('button.hcall.panel', { onclick: () => g.led.follow() })
    this.bottom = h('div.hbottom', null, this.mount, h('div.hrow', null, this.pill, this.call), this.hints)
    this.parts = [this.left, this.sign, this.bottom, this.sys, this.fell]
  }
  /** built again only when what it says changes */
  private put(e: HTMLElement, k: string, key: string, make: () => (Node | string)[]) { if (this.was[k] === key) return; this.was[k] = key; e.replaceChildren(...make()) }

  update() {
    const g = this.g, w = g.world, R = g.realm, u = g.hero ? g.led.unit : null, glass = g.eye.glass > 0.5 || !!g.eye.card
    const wait = Math.max(0, Math.ceil(R.kingAt - w.time)), down = !g.king && R.kingAt > 0
    show(this.fell, down && !g.hero); if (down) set(this.fell, `King David has fallen: he rises again in ${wait} s`)
    show(this.left, !!u && !glass); show(this.sign, !!u && g.cmd && !glass); show(this.bottom, !!u && !g.eye.card); show(this.sys, !!u && !g.eye.card)
    if (!u) return
    const M = w.mounts, C = w.command, first = g.first, m = M.mountOf(u), lion = u.fly ?? m?.fly ?? null, drawing = u.r.ranged && u.bow > 0 && u.bow < 4, hero = !!u.r.hero, G = g.led.guard(u), follow = hero ? C.followers(u.id).length : 0, sel = g.sel.filter((q) => q !== u)
    // ---- his health, red for a moment when he is struck
    const f = Math.max(0, u.hp / u.r.hp), hit = Math.max(0, 1 - (w.time - u.hurtAt) / 0.4)
    this.put(this.face, 'face', u.kind, () => [portrait(u.r.portrait, 42)]); set(this.name, u.r.name); set(this.hp, `${Math.ceil(u.hp)} / ${u.r.hp}`); this.hp.style.color = f < 0.28 ? 'var(--red)' : ''
    this.fill.style.width = `${f * 100}%`; this.fill.style.background = hit > 0 ? `color-mix(in srgb, var(--red) ${Math.round(hit * 70)}%, ${tint(f) || 'var(--green)'})` : tint(f)
    show(this.mount, !!m)
    if (m) { set(this.mname, m.kind === 'lion' ? `Lion of Judah   [LMB] Pounce    Flaps ${m.fly!.flaps}/${MOUNT.flaps}` : 'Chestnut Horse   [Space] Jump'); set(this.mhp, `${Math.ceil(m.hp)} / ${m.r.hp}`); this.mfill.style.width = `${(m.hp / m.r.hp) * 100}%`; this.mfill.style.background = tint(m.hp / m.r.hp) }
    // ---- "Follow me", a switch
    const would = sel.length || G.men.length, on = follow > 0
    show(this.call, hero && (would > 0 || on) && !glass)
    this.put(this.call, 'call', `${on}`, () => [...(on ? [h('i.dot')] : []), h('b', null, on ? 'Following' : 'Follow me'), h('kbd', null, 'C')]); this.call.classList.toggle('on', on)
    const says = `${on ? 'Following you  ·  click or C: they stop and stand' : `Follow me  ·  ${would} would fall in behind you`}\nOn / off. The selection falls in behind you; nobody selected: the platoon you lead.\nAgain: they stop following and stand where they are. Any other order to them ends it too.\nKing David\'s guard is his; Jonathan calls it only once the King has fallen.\nClick (hold Alt for the pointer in the mouse-look view), or press C.`; if (this.call.title !== says && this.call.dataset.tip !== says) this.call.title = says
    // ---- the keys that matter now
    const by = !m && !u.fly ? g.mountNear(u) : null, wheel: Key[] = first && !g.cmd && (u.kind !== 'jonathan' || drawing) ? [u.kind === 'jonathan' || u.kind === 'spy' ? ['Wheel', 'Zoom'] : ['Hold MMB', 'Zoom']] : []
    const list: Key[] = u.praying ? [] : u.r.siege && !g.cmd ? [['WASD', 'Drive'], ['Shift', 'Faster'], ['LMB', 'Throw a stone']] : g.cmd ? (g.mode === 'patrol' ? [['LMB', 'Drop point'], ['Enter', 'Start'], ['Esc', 'Cancel']] : [['LMB', 'Select'], ['RMB', 'Attack / move'], ['P', 'Patrol'], ['R', 'Done']])
      : u.fly ? [['LMB', 'Pounce'], ['Space', `Fly ${u.fly.flaps}/${MOUNT.flaps}`], ['Shift', 'Dive']]
      : lion ? [['LMB', 'Pounce'], u.r.ranged ? [drawing ? 'Release RMB' : 'Hold RMB', drawing ? 'Shoot' : 'Draw bow'] : ['RMB', 'Attack'], ['R', 'Command']]
      : drawing && u.kind !== 'spy' ? (u.bow === 3 ? [['RMB', 'Shoot'], ['LMB', 'Let down']] : [['Release RMB', 'Shoot'], ['LMB', 'Lock draw']])
      : u.kind === 'king' ? [['LMB', 'Attack'], ['F', u.hand?.out ? 'Sheathe' : 'Draw sword'], ['R', 'Command']]
      : u.kind === 'jonathan' ? [['Hold RMB', 'Draw bow'], ['LMB', 'Bash'], ['R', 'Command']]
      : [[drawing ? 'Release RMB' : 'Hold RMB', drawing ? 'Shoot' : 'Draw bow'], ['Hold LMB', 'Spyglass']]
    if (by) list.push(['Shift', by.kind === 'lion' ? 'Ride the Lion' : 'Ride']); else if (m && !M.flying(u)) list.push(['Shift', 'Dismount'])
    const all = [...list, ...wheel], altar = u.praying ? M.altar[g.team].wait : 0
    this.put(this.hints, 'hints', all.join('|') + (u.praying ? `pray${Math.ceil(altar)}` : ''), () => (u.praying ? [h('span', null, altar > 0 ? 'He stays until the prayer ends' : 'On his way to the altar')] : keys(all)))
    this.put(this.sys, 'sys', `${first}${u.r.siege}`, () => keys([...(u.r.siege ? [] : first ? [['V', 'Third person'] as const] : [['V', 'First person'] as const]), ['Tab', 'Overview'], ['Esc', 'Menu']])); this.sys.classList.toggle('low', first)
    // ---- whom he commands
    this.put(this.chip, 'chip', `${u.r.name}${this.open}`, () => [h('b.gold', null, 'HERO'), h('span.soft', null, '·'), h('b', null, u.r.name), h('i.chev' + (this.open ? '.up' : ''))])
    const lines: [string, string][] = []
    if (this.open) {
      if (u.kind === 'king' && u.hand?.out) lines.push(['Sword drawn', ''])
      if (sel.length) lines.push([`Selected: ${sel[0].r.name}${sel.length > 1 ? `  + ${sel.length - 1} more` : ''}`, 'gold'])
      if (hero) {
        const jon = u.kind === 'jonathan', own = G.whose === 1 || !jon, his = jon && G.whose === 1 ? G.men.filter((q) => q.platoon === u.platoon).length : 0, guard = his || G.men.length
        if (w.platoons.leads(u)) lines.push([`Leader of platoon ${u.platoon}`, ''])
        for (const t of sel.length ? [`Commanding ${sel.length}`, 'right click: attack / move', 'R: command mode', 'C: follow me', 'Esc: let go'] : follow ? [`${follow} follow you`, 'R: command mode', 'C: stop them'] : guard ? [`${own ? 'Your platoon' : G.whose === 2 ? 'Following you' : 'King\'s guard (David\'s)'} (${guard})`, 'R: command mode', 'C: follow me'] : jon ? ['R: command mode, to select troops and order them', 'Ctrl + 1-6: a platoon of yours'] : ['R: command mode, to select troops with the mouse and order them (or 1-6)']) lines.push([t, ''])
        // (King David fallen: C calls his guard behind Jonathan as well as his own)
        if (jon && !sel.length && (his ? G.men.length > his : follow > 0 && G.whose === 0 && guard > follow)) lines.push(['C: the King\'s guard (David\'s) too', ''])
      }
      if (g.cmd) for (const t of g.led.how.split('  ·  ')) if (t) lines.push([t, 'soft'])
      if (!lines.length) lines.push(['Nobody to command', 'soft'])
    }
    show(this.card, lines.length > 0); this.put(this.card, 'card', lines.join('|'), () => lines.map(([t, c]) => h('div' + (c ? `.${c}` : ''), null, t)))
    // ---- the other hero: J plays him; fallen, how long until he is back
    const k = g.king, j = g.led.jonathan, come = j || R.jonathanAt > 0, rows: { who: 'king' | 'jonathan'; u: Unit | null; at: number }[] = []
    if (come) { if (u.kind !== 'king') rows.push({ who: 'king', u: k, at: R.kingAt }); if (u.kind !== 'jonathan') rows.push({ who: 'jonathan', u: j, at: R.jonathanAt }) }
    this.put(this.others, 'others', rows.map((q) => `${q.who}${q.u ? Math.round((q.u.hp / q.u.r.hp) * 60) : `-${Math.ceil(q.at - w.time)}`}`).join(), () => rows.map((q) => {
      const T = TROOPS[q.who], live = q.u, F = live ? live.hp / live.r.hp : 0, left = Math.max(0, Math.min(RULES.respawn, q.at - w.time))
      return h('button.hother.panel' + (live ? '' : '.down'), { title: `${T.name}\n` + (live ? `${Math.ceil(live.hp)} / ${live.r.hp} health. Click or J: play him.` : `Fallen: back at the Temple in ${clock(left)}.`), onclick: () => { if (live) g.play(live); else g.sound.play('error', 0.4) } }, portrait(T.portrait, 24), h('i.dot' + (live ? '' : '.red')), h('span', null, T.name, live ? h('i.hair', { style: `width:${F * 100}%;background:${tint(F) || 'var(--green)'}` }) : null), live ? h('kbd', null, 'J') : h('b.bad', null, clock(left)))
    }))
  }
}
