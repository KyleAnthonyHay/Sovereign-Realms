// The panels over a battle. What changes often is written in place; a panel is built again only when its shape changes.
import type { Game } from '../game.ts'
import { GROUPS } from '../game.ts'
import { MOUNT } from '../sim/mounts.ts'
import { BUILDABLE, BUILDINGS, RULES, TROOPS, type BuildingKind, type UnitKind } from '../core/rules.ts'
import { FLEET, SHIPS } from '../core/ships.ts'
import type { Harbour, Ship } from '../sim/fleet.ts'
import type { Building } from '../sim/world.ts'
import { DevPanel } from './dev.ts'
import { ShipUi, harbourKey, harbourPanel, mendTitle } from './shipui.ts'
import { I, clock, h, icon, portrait, set } from './dom.ts'
import { TroopPanels } from './troops.ts'
import { cornerRow, flashed, glow, recruitTitle } from './cards.ts'
import { WorksHud, autoTabs, countOf, describe, limitOf, lockOf, queueOf, siteText, turnTitle } from './works.ts'
import { HeroHud } from './herohud.ts'
import { Alerts } from './alerts.ts'
import { TopBar } from './chips.ts'
import { emptyQueue, recruitKey, recruitState, underName, upgradeButton, workOf } from './gains.ts'
import { MiniMap } from './minimap.ts'
import { NetBanner } from './netbanner.ts'
import type { Room } from '../net/link.ts'
import './panels.css'

const GROUP_TABS = ['Economy', 'Military', 'Defence'] as const
const show = (e: HTMLElement, on: boolean) => { if (e.hidden === on) e.hidden = !on }
/** the harbour's card, while Alt is held */
const PORT = `\nClick it: build a new ship (launched into a free slip here when it is done) or repair your ships lying by it.\nA troop ship costs ${SHIPS.troopship.gold} gold + ${SHIPS.troopship.food} food and takes ${SHIPS.troopship.time} s to build; ${FLEET.max} ships at most, those being built included.`
/** what a tower's order to shoot at the ground does */
const AIM = 'Then click a spot, a foe or a foe\'s building: it shoots there until given another order, within its reach.\nNo friendly fire: it never shoots at your own, and its shots never hurt them.\nS, or a right click on the building itself: it shoots by itself again.'
const cost = (gold: number, food: number, R: { gold: number; food: number }) => h('span', null, gold ? h('span.cost' + (R.gold < gold ? '.no' : ''), null, icon(I.coin, 14), String(gold)) : null, food ? h('span.cost' + (R.food < food ? '.no' : ''), null, icon(I.food, 14), String(food)) : null)

function shortcuts(...pairs: string[]) {
  return pairs.map(pair => {
    const [key, ...label] = pair.split(' ')
    return h('span', null, h('kbd', null, key), label.join(' '))
  })
}

export class Hud {
  private g: Game
  readonly root = h('div', { style: 'position:absolute;inset:0;pointer-events:none' })
  private top: TopBar; private alerts: Alerts; private map: MiniMap
  private hint = h('div.hint.panel'); private tip = h('div.tip.panel')
  private tab: HTMLElement; private build = h('div.build.panel'); private sel = h('div.sel.panel'); private groups = h('div.groups.panel')
  private hero: HeroHud
  private fps = h('div.fps'); private corner: HTMLElement; private ban = new NetBanner(); set net(r: Room | null) { this.ban.net = r }
  private wait = h('div.hint.panel', { style: 'top:120px;bottom:auto' }, 'Waiting for the other players')
  private dev: DevPanel; private works: WorksHud; private over: BuildingKind | null = null; private about = h('div.what.panel')
  private men: TroopPanels
  private ships: ShipUi
  private group: (typeof GROUP_TABS)[number] = 'Economy'
  private keys = { sel: '', build: '' }
  private live: (() => void)[] = []
  private at = 0; showFps = false; private fr = { n: 0, t: 0, v: 0 }

  constructor(g: Game, thumb: string, act: { help: () => void; pause: () => void }) {
    this.g = g; this.top = new TopBar(g); this.alerts = new Alerts(g); this.map = new MiniMap(g, thumb); g.onMap = () => this.map.toggle()
    this.corner = h('div.corner', null, h('button.sq.panel', { title: 'Controls\nEvery key and mouse command (F1).', onclick: act.help }, icon(I.help, 20)), h('button.sq.panel', { title: 'Pause\nPause menu: restart, settings, back to the title (Esc).', onclick: act.pause }, icon(I.pause, 20)))
    this.tab = h('button.tab.panel', { onclick: () => { g.buildOpen = !g.buildOpen; g.sound.play('click', 0.4) } }, h('kbd', null, 'B'), icon(I.hammer, 48), 'Build'); this.tab.title = 'Build   [B]\nFarms, mines, barracks, ranges and towers.\nBuildings are paid for in gold. Near the Temple they rise by themselves; farther out only Builders raise them.'
    this.hero = new HeroHud(g)
    // (a pressed button does not keep the keys: Space and Enter are the battle's)
    this.root.addEventListener('click', () => { const a = document.activeElement; if (a instanceof HTMLButtonElement) a.blur() })
    this.root.append(this.top.bar, this.top.list, this.corner, this.ban.root, this.alerts.root, this.hint, this.wait, this.map.root, this.tab, this.build, this.sel, this.groups, ...this.hero.parts, this.tip, this.fps); this.men = new TroopPanels(g, this.root); this.root.append(this.men.list, this.map.big); { const was = g.closeList; g.closeList = () => this.map.toggle(false) || was() || this.top.close() } this.dev = new DevPanel(g); this.root.append(this.dev.root); show(this.dev.root, false)
    for (const e of this.root.children) if (!['alerts', 'hint', 'tip', 'fps', 'csign', 'hkeys', 'fell', 'hbottom', 'hleft'].some((c) => e.classList.contains(c))) (e as HTMLElement).style.pointerEvents = 'auto'
    this.works = new WorksHud(g, this.root, this.corner)
    this.ships = new ShipUi(g); this.root.prepend(this.ships.root); this.root.append(this.ships.top)
    g.onBuildKey = (n) => { const k = BUILDABLE.filter((b) => BUILDINGS[b].group === this.group)[n - 1]; if (k) this.pick(k) }
  }
  private pick(k: BuildingKind) { if (this.g.try(lockOf(this.g, k))) { this.g.buildOpen = false; this.g.startPlacing(k); this.g.sound.play('click', 0.6) } }

  update(now: number, dt: number) {
    const g = this.g
    this.fr.n++; this.fr.t += dt; if (this.fr.t > 0.5) { this.fr.v = this.fr.n / this.fr.t; this.fr.n = this.fr.t = 0 }
    this.root.classList.toggle('hero', g.hero); this.root.classList.toggle('cmd', g.cmd); this.root.classList.toggle('scoped', g.hero && g.eye.glass > 0.5 || !!g.eye.card)
    // (what follows the pointer is moved every frame)
    const m = g.hoverMine, port = g.hoverPort, ship = g.hover && 'plan' in g.hover ? g.hover : null, aboard = ship && ship.team === g.team && g.sel.length > 0
    show(this.tip, (m >= 0 || !!port || !!aboard) && !g.hero && !g.placing && g.mode !== 'unload')
    if (port && !g.placing) { set(this.tip, (port.team === g.team ? 'Harbour. Click: build or repair ships' : 'Enemy Harbour. The enemy builds and mends its ships here') + ((g.keys.has('AltLeft') || g.keys.has('AltRight')) && port.team === g.team ? PORT : '')); this.place(this.tip) }
    if (aboard) { set(this.tip, ship.landed ? `Right-click: go aboard (${ship.plan.cap - g.world.fleet.soldiers(ship)} places left)` : 'Its gangplank is not out: land it first'); this.place(this.tip) }
    if (m >= 0) { const L = BUILDINGS.mine.levels[0]; set(this.tip, `Free gold mine: a Builder can claim it for ${L.gold} gold`); this.place(this.tip) }
    const say = m < 0 && !port && !aboard ? this.works.says() : null
    this.tip.dataset.c = say ? say[1] : ''; if (say) { show(this.tip, true); set(this.tip, say[0]); this.place(this.tip) }
    this.works.follow()
    this.ships.frame(now); this.map.update(now)
    if (now - this.at < 90) return
    this.at = now
    this.top.update(); if (this.ban.net) this.root.classList.toggle('banned', this.ban.update(this.ban.net.paused, !!g.setup.players.find((p) => p.id === g.link.me)?.host, g.world.over >= 0)); this.alerts.update(now); this.hints(); this.builds(); this.chosen(); this.men.platoons(this.groups); show(this.groups, !g.hero || g.eye.glass < 0.5); this.men.update(); this.hero.update()
    show(this.dev.root, g.dev && g.orders.dev && !g.hero); if (g.dev && g.orders.dev) this.dev.update()
    this.works.update(now, this.dev.root)
    show(this.wait, g.stalled > 0 && now - g.stalled > 700)
    show(this.fps, this.showFps); if (this.showFps) { const i = g.view.gl.info.render; set(this.fps, `${this.fr.v.toFixed(0)} fps  ${(i.triangles / 1e6).toFixed(2)} M triangles  ${i.calls} draws${g.link.online ? `  ${((g.link as unknown as { ping: number }).ping).toFixed(0)} ms` : ''}`) }
    document.body.style.cursor = g.mode || (g.hover && g.hover.team !== g.team && (g.sel.length || g.ships[0]?.team === g.team)) ? 'crosshair' : g.hover || port || m >= 0 ? 'pointer' : ''
  }
  private place(e: HTMLElement) { const u = this.g.set.scale || 1; e.style.left = `${Math.max(-10, Math.min(this.g.mouse.x / u, innerWidth / u - e.offsetWidth - 24))}px`; e.style.top = `${Math.min(this.g.mouse.y / u, innerHeight / u - e.offsetHeight - 22)}px` }

  /** what a click does now: its name, and its keys */
  private hints() {
    const g = this.g, n = g.draft.length, sea = g.ships.length > 0, mode = g.hero ? '' : g.placing ? 'build' + g.placing.kind : g.mode ? g.mode + sea + n + !!g.bld : ''
    show(this.hint, !!mode)
    if (mode === this.hint.dataset.mode) return
    this.hint.dataset.mode = mode
    const [ic, name, ...keys] = g.placing ? [I.hammer, `Placing  ·  ${BUILDINGS[g.placing.kind].name}`, 'Click Place', 'Shift+click Place more', 'T Rotate', 'Ctrl Plan for free', 'Esc Cancel']
      : g.mode === 'ground' ? [I.bow, 'Attack ground', 'Click Shoot there', ...(g.bld ? [] : ['A Attack-move']), 'Esc Cancel'] : g.mode === 'guard' ? [I.shield, 'Guard', 'Click A building or unit of yours', 'Esc Cancel']
      : g.mode === 'retreat' ? [I.shield, 'Retreat', 'Click Set retreat point', 'Esc Keep current destination'] : g.mode === 'unload' ? [I.down, 'Unload', 'Click Land there', 'Esc Cancel']
      : g.mode === 'patrol' ? (sea ? [I.patrol, 'Patrol', 'Click One more point', 'Esc Done'] : [I.patrol, `Patrol  ·  ${n} ${n === 1 ? 'point' : 'points'}`, `Click Point ${n + 1}`, ...(n ? ['Enter Start'] : []), 'Esc Cancel'])
      : [I.swords, 'Attack-move', 'Click Go there', 'Shift+click More points', 'Esc Cancel']
    this.hint.replaceChildren(h('b', null, icon(ic as number, 16), String(name)), ...shortcuts(...keys as string[]))
  }

  private builds() {
    const g = this.g, open = g.buildOpen && !g.hero
    show(this.build, open); this.tab.classList.toggle('on', open)
    if (!open) { this.keys.build = ''; return }
    const list = BUILDABLE.filter((k) => BUILDINGS[k].group === this.group), R = g.realm, key = this.group + list.map((k) => (lockOf(g, k) ?? '') + countOf(g, k) + (R.gold >= BUILDINGS[k].levels[0].gold)).join() + R.castleLevel
    if (key === this.keys.build) return
    this.keys.build = key
    const about = h('div.about', { style: 'min-height:0;display:flex;gap:14px' }, ...shortcuts(`1-${list.length} Pick`, 'Esc Close'))
    const tell = (k: BuildingKind | null) => { this.over = k; if (k) this.about.replaceChildren(...describe(g, k)); show(this.about, !!k) }
    tell(this.over && list.includes(this.over) ? this.over : null)
    this.build.replaceChildren(h('div.tabs', null, ...GROUP_TABS.map((t) => h('button' + (t === this.group ? '.on' : ''), { onclick: () => { this.group = t; g.sound.play('click', 0.4) } }, t))), h('div.row', null, ...list.map((k, i) => {
      const r = BUILDINGS[k], why = lockOf(g, k), max = limitOf(g, k), need = r.needsCastle && R.castleLevel < r.needsCastle, n = countOf(g, k)
      return h('button.cell' + (why ? '.off' : ''), { onclick: () => this.pick(k), onpointerenter: () => tell(k), onpointerleave: () => tell(null) }, h('kbd.k', null, String(i + 1)), h('span.n' + (max && n >= max ? '.bad' : ''), null, max ? `${n}/${max}` : n ? String(n) : ''), portrait(r.portrait, 66), h('b', null, r.name), need ? h('span.why', null, `Temple level ${r.needsCastle}`) : null, cost(r.levels[0].gold, r.levels[0].food, R))
    })), about, this.about)
  }

  private chosen() {
    const g = this.g, w = g.world, b = g.bld, us = g.sel
    const m = g.mineAt, ss = g.ships, q = g.port, foe = g.foe, any = us.length > 0 || !!foe || !!b || m >= 0 || ss.length > 0 || !!q, on = !g.hero && any
    this.sel.classList.toggle('shift', g.buildOpen && any)
    show(this.sel, on)
    if (!on) { this.keys.sel = ''; return }
    let key: string
    if (us.length) key = this.men.key(us); else if (foe) key = this.men.foeKey(foe); else if (ss.length) { const s = ss[0], w1 = ss.length === 1; key = 's' + ss.map((x) => x.id).join() + g.mode + (g.sure > performance.now()) + (w1 ? `${s.team}|${s.landed}|${w.fleet.aboard(s).map((u) => u.kind).sort().join()}|${s.team === g.team && w.fleet.canMend(s)}|${g.helm.berths.has(s.id)}` : '') } else if (q) key = 'h' + q.team + (q.team === g.team ? harbourKey(g, q) : '') ; else if (b) key = `b${b.id}|${b.level}|${b.done}|${b.up > 0}|${b.queue.join()}|${b.auto}${b.mending}${g.sites.asked(b)}|${b.team === g.team ? (BUILDINGS[b.kind].trains ?? []).map((k) => recruitKey(g, b, k)).join() + w.canUpgrade(b) + (b.aim ? 'aim' : '') + g.mode + b.feed + '|' + b.corners.map((c) => (c.paid ? 'p' : c.hp < w.cornerMax(b) - 0.5 ? 'h' : '')).join() + (w.cornerCost(b) > g.realm.gold) + (b.kind === 'castle' ? `${w.mounts.whyNot(g.team)}${w.mounts.altar[g.team].wait > 0}${!!g.lion}` : '') : ''}` ; else key = 'm' + m + g.realm.gold
    if (key !== this.keys.sel) { this.keys.sel = key; this.live = []; this.sel.replaceChildren(...(us.length ? this.men.card(us, this.live) : foe ? this.men.foe(foe, this.live) : ss.length ? this.fleet(ss) : q ? this.harbour(q) : b ? this.house(b) : this.vein(m))) }
    for (const f of this.live) f()
  }
  private health(hp: () => number, max: () => number) { const t = h('div.hpn'), i = h('i'); this.live.push(() => { set(t, `${Math.ceil(hp())} / ${max()}`); const f = hp() / max(); i.style.width = `${f * 100}%`; i.style.background = f < 0.35 ? 'var(--red)' : f < 0.6 ? 'var(--gold)' : '' }); return h('div', null, t, h('div.bar', null, i)) }
  private act(name: string, ic: number, key: string, title: string, run: () => void, on = false, cls = '') { return h('button.act' + (on ? '.on' : '') + cls, { title, onclick: () => run() }, key ? h('kbd', null, key) : null, icon(ic, 22), name) }

  private fleet(ss: Ship[]): HTMLElement[] {
    const g = this.g, F = g.world.fleet, one = ss.length === 1 ? ss[0] : null, own = ss[0].team === g.team, acts = h('div.acts')
    const sure = g.sure > performance.now(), away = () => { const n = ss.reduce((k, s) => k + F.aboard(s).length, 0), king = ss.some((s) => F.aboard(s).some((u) => u.kind === 'king')), it = one ? 'it' : 'them'; return this.act(sure ? 'Sure?' : 'Dismiss', I.cancel, 'K', [one ? 'Dismiss the ship   [K]' : 'Dismiss the ships   [K]', ...(king ? [`King David is aboard${one ? '' : ' one of them'}: put him ashore first. He cannot be dismissed.`] : []), one ? 'Send the ship away for good: it sinks where it lies. No refund.' : `Send all ${ss.length} ships away for good: they sink where they lie. No refund.`, n ? `The ${n} aboard go down with ${it}: a warning asks first. Unload them first to keep them.` : 'Nobody is aboard: click (or K) again to confirm.'].join('\n'), () => g.dismiss(), sure, king ? '.no' : '.danger') }
    const patrol = () => this.act('Patrol', I.patrol, 'P', 'Patrol   [P]\nThen left click the points (one after another), Enter starts: it sails them round and round until given another order. Esc / right click cancels.', () => g.patrolMode(), g.mode === 'patrol')
    const assign = () => this.men.number()
    const stop = () => this.act('Stop', I.stop, 'S', 'Stop   [S]\nHeave to where it is.', () => g.stop())
    if (!one) {
      acts.append(assign(), patrol(), stop(), away())
      const sum = h('div.sub'); this.live.push(() => set(sum, `${ss.reduce((n, s) => n + F.aboard(s).length, 0)} aboard of ${ss.reduce((n, s) => n + s.plan.cap, 0)} places. ${ss.some((s) => s.kind === 'galleon') ? 'Right-click the water: they sail there. A foe: the Galleons fire on it.' : 'Right-click the water: they sail there, spread out (Shift: more points). P: patrol.'}`))
      return [h('div', null, h('h3', null, `${ss.length} Ships`), sum, h('div.kinds', { style: 'margin-top:7px;max-width:440px' }, ...ss.slice(0, 7).map((s) => { const n = h('b'), i = h('i'); this.live.push(() => { set(n, String(F.aboard(s).length)); i.style.width = `${(s.hp / s.plan.hp) * 100}%` }); return h('button', { title: `${s.plan.name}\nHull ${Math.ceil(s.hp)} / ${s.plan.hp}.  ${F.aboard(s).length} of ${s.plan.cap} aboard.\nClick: this ship alone (its Unload, Dock).  Shift + click: let it go.`, onclick: (e: MouseEvent) => (e.shiftKey ? (g.ships = g.ships.filter((x) => x !== s)) : g.chooseShips([s])) }, portrait(s.plan.portrait, 44), n, h('span.bar', { style: 'position:absolute;left:3px;right:3px;bottom:3px;height:4px;width:auto' }, i)) }))), acts]
    }
    const s = one, p = s.plan, state = h('div.sub')
    this.live.push(() => {
      const n = s.queue.length, t = s.dead ? 'Going down' : s.dock ? 'Docking' : s.patrol ? `On patrol (${s.patrol.length} points)` : s.sailing ? (n ? `Under sail (${n} more points)` : 'Under sail') : s.landed ? 'Moored: the gangplank is out' : g.helm.berths.has(s.id) ? 'At sea: a berth is in reach' : 'At sea, off the shore'
      set(state, s.mend > 0 && own ? (g.world.time - s.hurtAt < FLEET.calm ? 'Under fire: the repair waits' : 'Being repaired') : t)
    })
    const who = h('div.who', null, portrait(p.portrait, 64), h('div', null, h('h3', null, (own ? '' : 'Enemy ') + p.name), state, this.health(() => s.hp, () => p.hp)))
    if (!own) return [who]
    const men = F.aboard(s).filter((u) => u.team === s.team), kinds = new Map<UnitKind, number>()
    for (const u of men) kinds.set(u.kind, (kinds.get(u.kind) ?? 0) + 1)
    const n = h('div.hpn'), fill = h('i'); fill.style.background = 'var(--gold)'
    this.live.push(() => { const k = F.soldiers(s), c = s.seats.reduce((a, id) => a + (id && !g.world.unit(id)?.rider ? 1 : 0), 0); set(n, `${k} / ${p.cap} aboard${c ? `, ${c} coming` : ''}`); fill.style.width = `${(k / p.cap) * 100}%` })
    const heroes = men.filter((u) => u.r.hero).map((u) => u.r.name).join(', '), guns = s.kind === 'galleon' ? h('div.sub', { style: 'margin-top:6px;max-width:330px;min-height:32px' }) : null
    if (guns) this.live.push(() => set(guns, `${F.describeGuns(s)} ${F.describeMark(s) || 'Right-click a foe: fire on it; the water: sail.'}`))
    const hold = h('div', { style: 'min-width:190px' }, n, h('div.bar', null, fill), heroes ? h('div.sub', { style: 'margin-top:5px;color:var(--gold)' }, `Aboard: ${heroes}`) : null, men.length ? h('div.kinds', { style: 'margin-top:7px' }, ...[...kinds].map(([k, c]) => h('button', { title: TROOPS[k].plural, style: 'cursor:default' }, portrait(TROOPS[k].portrait, 36), h('b', null, String(c))))) : h('div.sub', { style: 'margin-top:7px;max-width:200px' }, s.landed ? 'Choose troops and right-click the ship: they go aboard. Right-click the water to sail (Shift: more points). P: patrol.' : 'Right-click the water to sail (Shift: more points); a shore or a quay to dock. P: patrol.'), guns)
    if (g.helm.berths.has(s.id)) acts.append(this.act('Dock', I.down, '', 'Dock here\nThe ship swings its side to the land and slides into this berth; its gangplank drops.\nShown while a berth is within 30 m of the ship.', () => g.helm.dock(s), true))
    if (men.length) acts.append(this.act('Unload', I.down, 'L', [`Unload   [L]`, `${p.name}: ${F.soldiers(s)} of ${p.cap} soldiers aboard.`, ...(s.landed ? [] : ['Land it first.']), p.stern.length ? `It carries ${p.cap} soldiers; King David and Jonathan stand on its stern castle and take no soldier's place.` : `It carries ${p.cap}; King David or Jonathan aboard takes one of those places.`, 'Board: select troops and right-click the ship while its gangplank is out.', 'Sail: with the ship selected, right-click the water; a shore or a quay to land there.', 'Click, then click the ground: everyone goes down the gangplank and on to that spot, in formation (Esc / right click: not now).'].join('\n'), () => g.unload(s), g.mode === 'unload', s.landed ? '' : '.no'))
    acts.append(assign(), patrol(), stop())
    const why = F.canMend(s); if (s.hp < p.hp - 0.5 && why !== 'Being repaired') { acts.append(this.act('Repair', I.hammer, '', mendTitle(g, s), () => g.mend(s), false, why ? '.no' : '')) }
    acts.append(away())
    return [who, hold, acts]
  }
  private harbour(q: Harbour): HTMLElement[] { return harbourPanel(this.g, q, this.live, cost) }
  private house(b: Building): HTMLElement[] {
    const g = this.g, w = g.world, r = BUILDINGS[b.kind], own = b.team === g.team
    const state = h('div.sub'), who = h('div.who', null, portrait(r.portrait, 64), h('div', null, h('h3', null, `${own ? '' : 'Enemy '}${r.name}`), state, this.health(() => b.hp, () => w.maxHp(b))))
    if (!b.done) return this.site(b, who, state)
    this.live.push(() => set(state, b.mending && b.hp < w.maxHp(b) ? 'Under repair: out of action until it is mended' : underName(g, b)))
    const work = workOf(g, b, this.live); if (work) who.lastElementChild!.append(work)
    if (!own) return b.kind === 'castle' && b.corners.length ? [who, cornerRow(g, b, this.live)] : [who]
    const out = [who], tabs = autoTabs(g, b)
    if (tabs) out.push(tabs)
    if (r.trains && b.done) {
      const fill = h('i.p')
      this.live.push(() => { fill.style.width = `${b.train * 100}%` })
      out.push(h('div', null, h('div.row', null, ...r.trains.map((k) => { const t = TROOPS[k], why = w.canTrain(b, k), s = h('span.why'), G = glow(b, k), btn = h('button.cell' + (why ? '.off' : ''), { title: recruitTitle(g, b, k), onclick: (e: MouseEvent) => flashed(b, k, g.train(b, k, e.ctrlKey || e.altKey ? 10 : e.shiftKey ? 5 : 1)) }, G.e, portrait(t.portrait, 50), h('b', null, t.name), cost(t.gold, t.food, g.realm), s); let at = performance.now(); this.live.push(G.live, () => { const [x, c] = recruitState(g, b, k); set(s, x); s.className = `why ${c || 'soft'}`; if (performance.now() - at > 500) { at = performance.now(); btn.title = recruitTitle(g, b, k) } }); return btn })), b.queue.length ? queueOf(g, b, fill) : b.kind === 'castle' ? null : h('div.sub.eq', null, emptyQueue(b), h('br'), 'RMB on the ground: rally point')))
      if (b.kind === 'castle') out[out.length - 1].firstElementChild!.append(this.temple())
    }
    if (b.kind === 'castle' && b.corners.length) out.push(cornerRow(g, b, this.live))
    if (b.kind === 'stable' && b.done) out.push(h('div', null, h('div.sub', { style: 'max-width:120px' }, 'Shift beside a horse to ride.')))
    else if (r.trains && b.done && b.kind !== 'castle') out.push(h('div', null, h('div.hpn', { style: 'margin-top:0' }, 'Recruits join'), h('div', { style: 'display:flex;gap:3px;margin-top:4px' }, h('button', { title: 'Recruits join no platoon\nThey join the platoon flagged in the platoon panel, else go to the rally point, else wait in the yard.\nShift / Alt + 1 to 6 with this building selected sets it too.', style: `height:21px;padding:0 5px;border-radius:4px;font-weight:700;font-size:11px;border:1px solid ${b.feed ? 'var(--edge2)' : 'var(--ink, #f5e2b4)'};background:${b.feed ? 'none' : 'rgba(255,255,255,.14)'}`, onclick: () => { if (b.feed) g.group(b.feed, true, false) } }, 'none'), ...[1, 2, 3, 4, 5, 6].map((i) => h('button', { title: `Recruits join platoon ${i}\nEach new troop from here joins the platoon and marches to it.\nShift / Alt + 1 to 6 with this building selected sets it too.`, style: `width:21px;height:21px;border-radius:4px;font-weight:700;border:1px solid ${b.feed === i ? GROUPS[i] : 'var(--edge2)'};color:${GROUPS[i]};background:${b.feed === i ? 'rgba(255,255,255,.12)' : 'none'}`, onclick: () => g.group(i, true, false) }, String(i))))))
    const acts = h('div.acts')
    if (w.canAim(b)) acts.append(this.act('Ground', I.bow, '', `Attack ground   [${b.kind === 'castle' ? 'Ctrl + right click' : 'right click'}]\n${AIM}`, () => { g.mode = g.mode === 'ground' ? null : 'ground' }, g.mode === 'ground' || !!b.aim))
    if (b.aim) acts.append(this.act('Stop aiming', I.stop, 'S', `Stop: it shoots by itself again   [S]\n${AIM}`, () => g.release(b)))
    const up = upgradeButton(g, b, this.live, cost); if (up) acts.prepend(up)
    if (b.kind !== 'castle') {
      const t = this.act('Rotate', I.patrol, 'T', '', () => g.turn(b)), asked = g.sites.asked(b), a = this.act(asked ? `Again: +${w.works.refund(b).gold}` : 'Demolish', I.disband, 'Del', `Demolish   [Delete, twice]\nPull it down: ${g.sites.back(b)} back (30% of its price and its levels; its training queue in full).\nClick again within 3 s to confirm.`, () => g.demolish(b), false, '.danger')
      let at = 0; this.live.push(() => { if (performance.now() - at < 600) return; at = performance.now(); const why = w.works.whyNoTurn(b); t.title = turnTitle(why); t.classList.toggle('no', !!why) })
      acts.append(t, a)
    }
    out.push(acts)
    return out
  }
  /** a site: how far it has risen and who raises it; Cancel gives part of its price back */
  private site(b: Building, who: HTMLElement, state: HTMLElement): HTMLElement[] {
    who.title = `${b.name}\nIts health rises with the walls.`; const g = this.g, own = b.team === g.team, crew = h('div.sub'), fill = h('i'), back = g.world.works.refund(b); fill.style.background = 'var(--gold)'; who.lastElementChild!.append(h('div.bar', { style: 'margin-top:5px' }, fill), crew)
    this.live.push(() => { const [t, c, bad] = siteText(g, b); set(state, `${b.kind === 'mine' ? 'Being claimed' : 'Being built'}:  ${t}`); set(crew, c); crew.style.color = bad ? 'var(--red)' : ''; fill.style.width = `${b.built * 100}%` })
    return own ? [who, h('div.acts', null, h('button.cell', { title: `Cancel the site [Delete]\nIts walls come down and ${g.sites.back(b)} comes back (75% of its price).`, onclick: () => g.demolish(b) }, h('kbd.k', null, 'Del'), icon(I.cancel, 26), h('b', null, 'Cancel'), h('span.cost', null, icon(I.coin, 14), `+${back.gold}`)))] : [who]
  }
  /** the altar's prayer for the Lion, in the Temple's hall */
  private temple(): HTMLElement {
    const g = this.g, M = g.world.mounts, a = M.altar[g.team], c = M.offering(g.team), why = M.whyNot(g.team), state = h('span.why', { style: 'color:var(--gold)' }), busy = a.wait > 0
    if (busy) this.live.push(() => set(state, `Praying at the altar ${clock(a.wait)}`)); else if (g.lion) set(state, 'Walks with you')
    return h('button.cell' + (why ? '.off' : ''), { title: `Lion of Judah\nTemple, incense altar. Pray for the Lion of Judah: it joins your heroes in ${MOUNT.prayer / 60} minutes.\nThe hero must stay at the altar until prayer ends.`, onclick: () => { if (!busy && !g.lion) g.pray() } }, portrait(TROOPS.lion.portrait, 50), h('b', null, 'Lion of Judah'), busy || g.lion ? state : cost(c.gold, c.food, g.realm), busy || g.lion ? null : h('span.why', { style: why ? '' : 'color:var(--gold)' }, why ? '' : 'Pray at the altar'))
  }
  private vein(i: number): HTMLElement[] {
    const g = this.g, L = BUILDINGS.mine.levels[0], ok = g.realm.gold >= L.gold, why = ok ? [] : ['Not enough gold.']
    return [h('div.who', null, portrait(BUILDINGS.mine.portrait, 64), h('div', null, h('h3', null, 'Free gold mine'), h('div.sub', null, `+${L.yield} gold every ${RULES.payout} s to whoever claims it (${L.yield! * (60 / RULES.payout)} a minute). A Builder walks there and opens it.`))), h('div.acts', null, h('button.cell' + (ok ? '' : '.off'), { title: ['Claim the mine   [Builders: right-click it]', 'Mines are not built: this one is part of the land. Builders claim it for your kingdom.', `Cost ${L.gold} gold${L.food ? ` + ${L.food} food` : ''}  ·  ${L.time} s with one Builder at it, faster with more (up to ${RULES.perSite}).`, 'Or: select Builders and right-click the mine. Until the claim is done it gives nothing.', ...why].join('\n'), onclick: () => g.claim(i) }, icon(I.flag, 26), h('b', null, 'Claim'), cost(L.gold, L.food, g.realm), h('span.why.soft', null, `Builders work it: ${L.time} s`)))]
  }
}
