// What the HUD shows of ships: the DOCK button over a berth, the warning before men go down with one, the Unload pointer,
// and the harbour's panel.
import * as THREE from 'three'
import type { Game } from '../game.ts'
import { FLEET, SHIPS, SHIP_KINDS } from '../core/ships.ts'
import type { Harbour, Ship } from '../sim/fleet.ts'
import { I, clock, h, icon, portrait, set } from './dom.ts'

type Cost = (gold: number, food: number, R: { gold: number; food: number }) => HTMLElement
const DOCK = 'Dock here\nThe ship swings its side to the land and slides into this berth; its gangplank drops.\nShown while a berth is within 30 m of the ship.'
export class ShipUi {
  private g: Game
  /** under the panels: the buttons over the sea; over them: the pointer and the warning */
  readonly root = h('div.shipui'); readonly top = h('div.shipui')
  private docks = new Map<number, HTMLElement>()
  private dialog: HTMLElement | null = null; private count: (() => void) | null = null
  private pointer = h('canvas.unloadp', { width: 168, height: 184 }) as HTMLCanvasElement; private over = false; private v = new THREE.Vector3()
  constructor(g: Game) { this.g = g; this.top.append(this.pointer); this.pointer.hidden = true; g.view.gl.domElement.style.cursor = '' }

  frame(now: number) {
    const g = this.g, B = g.helm.berths, u = g.set.scale || 1, t = now / 1000
    for (const [id, e] of this.docks) if (g.hero || !B.has(id)) { e.remove(); this.docks.delete(id) }
    if (!g.hero) for (const [id, l] of B) {
      let e = this.docks.get(id)
      if (!e) { e = h('div.dock', null, h('button', { title: DOCK, onclick: () => { const s = g.world.ship(id); if (s) g.helm.dock(s) } }, icon(I.down, 28), h('b', null, 'DOCK')), h('i')); this.docks.set(id, e); this.root.prepend(e) }
      const p = g.eye.project(l.x, l.y, l.z + 2.6, innerWidth, innerHeight, this.v), on = p.z < 1 && p.x > -40 && p.x < innerWidth + 40 && p.y > -20 && p.y < innerHeight + 90
      if (e.hidden === on) e.hidden = !on
      if (on) e.style.transform = `translate(${(p.x / u - 27).toFixed(1)}px, ${(p.y / u - 54 + 3 * Math.sin(4 * t)).toFixed(1)}px)`
    }
    this.warning(); this.unload(t, u)
  }
  /** "Dismiss the Galleon?": the men aboard go down with her */
  private warning() {
    const g = this.g, H = g.helm, up = H.ask.length > 0
    if (!up) { if (this.dialog) { this.dialog.remove(); this.dialog = null; this.count = null; if (g.hero) g.led.lock() } return }
    if (!this.dialog) {
      const title = h('h2'), lost = h('span'), warn = h('span'), what = h('p')
      this.count = () => { const ss = H.ask, one = ss.length === 1, n = H.lost(); set(title, one ? `Dismiss the ${ss[0].name}?` : `Dismiss ${ss.length} ships?`); set(warn, `Warning: you have troops on ${one ? 'this boat' : 'these boats'}.`); set(lost, `They will also be lost (${n} ${n === 1 ? 'troop' : 'troops'}).`); set(what, ss.some((s) => s.landed) ? 'Docked: Unload first to keep them. No refund.' : one ? 'It sinks where it lies. No refund.' : 'They sink where they lie. No refund.') }
      this.dialog = h('div.veil.shipask', null, h('div.sheet.panel', null, title, h('div.band', null, warn, lost), what, h('p.soft', null, 'Enter: dismiss  ·  Esc: cancel'), h('div.foot', null, h('button.big', { onclick: () => H.answer(false) }, 'CANCEL'), h('button.big', { onclick: () => H.answer(true) }, 'DISMISS'))))
      this.top.append(this.dialog)
    }
    this.count!()
  }
  /** in the pointer's place while the ground for the men is picked: a gangplank coming down on a ring; red where they cannot walk */
  private unload(t: number, u: number) {
    const g = this.g, view = g.view.gl.domElement, on = g.mode === 'unload' && !g.hero && g.mouse.in
    const over = on && document.elementFromPoint(g.mouse.x, g.mouse.y) === view
    if (over !== this.over) { this.over = over; view.style.cursor = over ? 'none' : ''; this.pointer.hidden = !over }
    if (!over) return
    const s = g.ships[0], at = g.ground(g.mouse.x, g.mouse.y), ok = !!s && !!at && g.world.fleet.canUnloadTo(s, at.x, at.y)
    this.pointer.style.transform = `translate(${(g.mouse.x / u - 42).toFixed(1)}px, ${(g.mouse.y / u - 70).toFixed(1)}px)`
    const c = this.pointer.getContext('2d')!; c.setTransform(2, 0, 0, 2, 0, 0); c.clearRect(0, 0, 84, 92); c.translate(42, 70)
    const main = ok ? '#ffd97c' : '#ec5a3e', deep = ok ? '#f0b440' : '#a82c1c', dark = 'rgba(12,13,10,.92)'
    const ring = (k: number, col: string, w: number) => { c.strokeStyle = col; c.lineWidth = w; c.beginPath(); c.ellipse(0, 0, 25 * k, 11.5 * k, 0, 0, 7); c.stroke() }
    if (ok) { const k = (t / 1.15) % 1; ring(1 + 0.55 * k, `rgba(255,217,124,${0.75 * (1 - k) * (1 - k)})`, 1.5) }
    ring(1, dark, 5); ring(1, main, 2.5)
    const tip = -6 - (ok ? 2.5 + 2.5 * Math.sin(t * 5) : 9), neck = tip - 17, top = neck - 22, W = 6.5, tri = (x0: number, x1: number, y: number, y1: number, col: string) => { c.fillStyle = col; c.beginPath(); c.moveTo(x0, y); c.lineTo(x1, y); c.lineTo(0, y1); c.fill() }
    c.globalAlpha = ok ? 1 : 0.8
    c.fillStyle = dark; c.fillRect(-W - 2.2, top - 2.2, 2 * W + 4.4, neck - top + 2.2); tri(-19, 19, neck - 2.2, tip + 3.7, dark)
    c.fillStyle = deep; c.fillRect(-W, top, 2 * W, neck - top + 1); c.fillStyle = main; c.fillRect(-W, top, W * 0.65, neck - top + 1)
    tri(-14, 14, neck, tip, main); tri(0, 14, neck, tip, deep)
    c.fillStyle = dark; for (let i = 0; i < 3; i++) c.fillRect(-W, top + 4 + 6.5 * i, 2 * W, 1.8)
    c.globalAlpha = 1
    if (ok) for (const [r, col] of [[3.6, dark], [2, '#ece4cf']] as const) { c.fillStyle = col; c.beginPath(); c.moveTo(-r, 0); c.lineTo(0, -r); c.lineTo(r, 0); c.lineTo(0, r); c.fill() }
    else for (const [w, col] of [[6, dark], [3, main]] as const) { c.strokeStyle = col; c.lineWidth = w; c.beginPath(); c.moveTo(-9, -7); c.lineTo(9, 7); c.moveTo(-9, 7); c.lineTo(9, -7); c.stroke() }
  }
}

/** changes when the harbour's panel must be built again */
export function harbourKey(g: Game, q: Harbour): string {
  const F = g.world.fleet
  return q.queue.join() + (q.built >= 1) + (q.built > 0) + F.moored(q).slice(0, FLEET.max).map((s) => `${s.id}${F.canMend(s)}${g.world.time - s.hurtAt < FLEET.calm}`).join() + SHIP_KINDS.map((k) => F.canBuy(g.team, k)).join() + (F.count(g.team) === q.queue.length)
}
/** its fleet, the ships that lie there, those on order, and what it builds */
export function harbourPanel(g: Game, q: Harbour, live: (() => void)[], cost: Cost): HTMLElement[] {
  const F = g.world.fleet, own = q.team === g.team, sub = h('div.sub'), pips = h('div.pips', null, ...Array.from({ length: FLEET.max }, () => h('i'))), fleet = h('b.fleet')
  if (!own) { set(sub, 'The enemy builds and mends its ships here'); return [h('div.who', null, portrait(SHIPS.troopship.portrait, 64), h('div', null, h('h3', null, 'Enemy Harbour'), sub))] }
  live.push(() => {
    const m = q.queue.length, n = F.count(g.team) - m
    ;[...pips.children].forEach((e, i) => { const c = i < n ? 'on' : i < n + m ? 'due' : ''; if (e.className !== c) e.className = c })
    set(sub, m ? `${n} afloat  ·  ${m} on order` : `${n} afloat`); set(fleet, `Fleet ${n + m} / ${FLEET.max}`); fleet.classList.toggle('amber', n + m >= FLEET.max)
  })
  // what lies here, the nearest first
  const ships = F.moored(q).slice(0, FLEET.max), dim = (t: string) => h('div.sub', null, t)
  const lie = h('div.harb', null, h('div.hcap', null, 'IN HARBOUR', h('small', null, 'repairs within 30 m')), ...(ships.length ? ships.map((s) => berthed(g, s, live)) : [dim('No ship of yours lies here.'), dim('Sail one within 30 m to repair it.')]))
  // what is being built, one at a time
  const left = (i: number) => { let t = 0; for (let j = 0; j <= i; j++) t += SHIPS[q.queue[j]].time * (j ? 1 : Math.max(0, 1 - q.built)); return t }
  const due = h('div.harb', null, h('div.hcap', null, 'ON ORDER', q.queue.length > 1 ? h('small', null, 'built one at a time') : null), ...(q.queue.length ? q.queue.map((k, i) => {
    const p = SHIPS[k], begun = i === 0 && q.built > 0, f = begun ? FLEET.cancel : 1, fill = h('i'), at = h('span.at' + (i ? '.soft' : ''))
    live.push(() => { if (q.queue[i] !== k) return; const stuck = q.built >= 1; fill.style.width = `${i ? 0 : Math.min(1, q.built) * 100}%`; at.classList.toggle('amber', !i && stuck); set(at, !i && stuck ? 'Blocked' : i ? `in ${clock(Math.ceil(left(i)))}` : clock(Math.ceil(left(0)))) })
    const off = h('button', { onclick: () => { g.do({ c: 'unlaunch', i }); g.sound.play('click', 0.5) } }, 'Cancel')
    live.push(() => { if (q.queue[i] !== k) return; const s = Math.ceil(left(i)), t = `Cancel this ship\n${i ? `Waits its turn: done in ${s} s.` : q.built >= 1 ? 'Move a boat out to sea to free a berth. This ship will launch automatically.' : `Being built: done in ${s} s.`}\n${Math.round(p.gold * f)} gold + ${Math.round(p.food * f)} food back (${begun ? '75%: its building has begun' : 'all of it: it has not begun'}).`; if (off.title !== t && off.dataset.tip !== t) off.title = t })
    return h('div.mend', null, h('span.nm', null, p.name), h('div.bar', null, fill), at, off)
  }) : [dim('Nothing on order.'), dim('A ship bought is built here, then launched.')]))
  const no = SHIP_KINDS.map((k) => F.canBuy(g.team, k)), all = no.every((w) => w && w === no[0] && !/enough/.test(w)) ? (F.count(g.team) >= FLEET.max ? `Fleet full: ${F.count(g.team)} of ${FLEET.max}, afloat or on order` : no[0] === 'Harbour busy' ? `Harbour busy: ${q.queue.length} on order here` : no[0]) : null
  const buy = h('div', null, h('div.hcap', null, 'BUILD A SHIP', h('small' + (all ? '.amber' : ''), null, all ?? 'paid now, built in turn')), h('div.pb', null, ...SHIP_KINDS.map((k, i) => { const s = SHIPS[k], why = no[i]; return h('button.cell' + (why ? '.off' : ''), { title: [k === 'troopship' && F.count(g.team) === q.queue.length ? 'Replace your troop ship' : `Buy a ${s.name.toLowerCase()}`, ...(why ? [F.count(g.team) >= FLEET.max ? `Not now: ${F.count(g.team)} ships afloat or on order, the most a side may have.` : `Not now: ${why.toLowerCase()}.`] : []), s.about, `${s.gold} gold + ${s.food} food, paid now. It is built here in ${s.time} s, one ship at a time (more wait their turn), then launched into a free slip (all taken: off the harbour, on open water).`, `A side has ${FLEET.max} ships at most, every kind together (the one it starts with and those on order included); ${FLEET.max} of this kind.`, `Cancel one on order: all of its price back while it waits, ${FLEET.cancel * 100}% once it is being built.`].join('\n'), onclick: () => g.launch(k) }, portrait(s.portrait, 34), h('b', null, s.name, h('small', null, `${s.time} s`)), cost(s.gold, s.food, g.realm)) })))
  return [h('div.port', null, h('div.pt', null, h('h3', null, 'Harbour'), pips, fleet, sub), h('div.pc', null, lie, due, buy))]
}
/** what mending a hull costs and asks */
export function mendTitle(g: Game, s: Ship): string {
  const F = g.world.fleet, why = F.canMend(s)
  return ['Repair the hull', ...(why ? [`Not now: ${why.toLowerCase()}.`] : []), `${s.plan.name}: hull ${Math.ceil(s.hp)} of ${s.plan.hp}.`, `Pay ${F.mendCost(s)} gold now (${FLEET.repairGold} gold a point it lacks, at least ${FLEET.repairLeast}): the hull is mended ${FLEET.repair} a second while it lies here, never while it is under fire.`, 'Only for a ship lying within 30 m of the harbour.'].join('\n')
}
function berthed(g: Game, s: Ship, live: (() => void)[]): HTMLElement {
  const F = g.world.fleet, why = F.canMend(s), fire = g.world.time - s.hurtAt < FLEET.calm, fill = h('i'), bar = h('div.bar', null, fill)
  live.push(() => { const f = s.hp / s.plan.hp; fill.style.width = `${f * 100}%`; fill.style.background = f < 0.35 ? 'var(--red)' : f < 0.6 ? 'var(--gold)' : ''; bar.title = `${s.name}: hull ${Math.ceil(s.hp)} of ${s.plan.hp}` })
  return h('div.mend', null, h('span.nm', { onclick: () => g.chooseShips([s]), title: 'Click: choose it', style: 'cursor:pointer' }, s.name), bar, why === 'Being repaired' ? h('b' + (fire ? '.amber' : ''), { title: `Being repaired\n${s.name}: hull ${Math.ceil(s.hp)} of ${s.plan.hp}.\nMended ${FLEET.repair} a second while it lies here, not while it is under fire (struck in the last ${FLEET.calm} s).` }, fire ? 'Under fire: waits' : 'Repairing...') : why === 'Hull whole' ? h('span.soft', null, icon(I.check, 12), ' Hull whole')
    : h('button' + (why ? '.no' : ''), { title: mendTitle(g, s), onclick: () => g.mend(s) }, 'Repair ', icon(I.coin, 13), String(F.mendCost(s))))
}
