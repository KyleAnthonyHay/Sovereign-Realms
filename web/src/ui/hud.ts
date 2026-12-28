// The panels over a battle. What changes often is written in place; a panel is built again only when its shape changes.
import type { Game } from '../game.ts'
import { GROUPS } from '../game.ts'
import { MOUNT } from '../sim/mounts.ts'
import { BUILDABLE, BUILDINGS, RULES, TROOPS, type BuildingKind, type UnitKind } from '../core/rules.ts'
import { FLEET, SHIPS, SHIP_KINDS } from '../core/ships.ts'
import type { Harbour, Ship } from '../sim/fleet.ts'
import type { Building, Unit } from '../sim/world.ts'
import { houses } from '../render/seen.ts'
import { DevPanel } from './dev.ts'
import { I, clock, h, icon, portrait, set } from './dom.ts'
import { TroopPanels } from './troops.ts'
import { WorksHud, autoTabs, countOf, describe, limitOf, lockOf, queueOf, siteText, turnTitle } from './works.ts'

const GROUP_TABS = ['Economy', 'Military', 'Defence'] as const
const show = (e: HTMLElement, on: boolean) => { if (e.hidden === on) e.hidden = !on }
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
  private top: Record<string, HTMLElement> = {}
  private bar = h('div.top.panel'); private alerts = h('div.alerts'); private hint = h('div.hint.panel'); private tip = h('div.tip.panel')
  private map = h('canvas', { width: 428, height: 428 }) as HTMLCanvasElement; private thumb = new Image(); private fog = document.createElement('canvas')
  private north = h('div.n', { title: 'Turn to north' }, 'N')
  private tab: HTMLElement; private build = h('div.build.panel'); private sel = h('div.sel.panel'); private groups = h('div.groups.panel')
  private hero = h('div.heroc.panel'); private heroHelp = h('div.heroh.panel'); private cross = h('div.cross')
  private fps = h('div.fps'); private corner: HTMLElement; private wait = h('div.hint.panel', { style: 'top:120px;bottom:auto' }, 'Waiting for the other players')
  private dev: DevPanel; private works: WorksHud; private over: BuildingKind | null = null; private about = h('div.what.panel')
  private men: TroopPanels
  private group: (typeof GROUP_TABS)[number] = 'Economy'
  private keys = { sel: '', build: '', alerts: '' }
  private live: (() => void)[] = []
  private at = 0; private mapAt = 0; showFps = false; private fr = { n: 0, t: 0, v: 0 }
  private fogImg: ImageData | null = null; private fogU32: Uint32Array | null = null
  private fogVer = -1; private fogTeam = -1; private mapKey = ''

  constructor(g: Game, thumb: string, act: { help: () => void; pause: () => void }) {
    this.g = g; this.thumb.src = thumb
    const cell = (k: string, ic: HTMLElement, title: string, big = true) => { const b = h('b'), s = h('small'); this.top[k] = b; this.top[k + 's'] = s; return (this.top[k + 'c'] = h('div.c', { title }, ic, big ? h('div.v', null, b, s) : b)) }
    const hp = h('i'); this.top.hp = hp
    this.bar.append(cell('gold', icon(I.coin, 32), 'Gold, what your stores hold, and what comes in'), cell('food', icon(I.food, 32), 'Food, what your stores hold, and what comes in'), cell('pop', icon(I.pop, 32), 'Troops and room for them. Farms and Temple levels make room'),
      (this.top.king = h('button.c', { title: 'King David: click to choose him', onclick: () => { const k = g.king; if (k) { g.choose([k]); g.lookAt([k]) } } }, portrait(TROOPS.king.portrait, 30), h('div.v', null, (this.top.kingt = h('small')), h('div.bar.hp', null, hp)))),
      (this.top.men = h('button.c', { title: 'Builders: click for a free one (H)', onclick: () => g.key(new KeyboardEvent('keydown', { code: 'KeyH' })) }, icon(I.builder, 30), (this.top.build = h('b')))), cell('time', icon(I.clock, 26), 'Time', false))
    this.corner = h('div.corner', null, h('button.sq.panel', { title: 'Controls (F1)', onclick: act.help }, icon(I.help, 20)), h('button.sq.panel', { title: 'Pause (Esc)', onclick: act.pause }, icon(I.pause, 20)))
    const map = h('div.map.panel', null, this.map, this.north)
    this.north.style.cursor = 'pointer'; this.north.onclick = () => g.eye.north()
    const spot = (e: PointerEvent) => { const r = this.map.getBoundingClientRect(), H = g.world.map.half; return { x: ((e.clientX - r.left) / r.width) * 2 * H - H, y: H - ((e.clientY - r.top) / r.height) * 2 * H } }
    this.map.onpointerdown = (e) => { const p = spot(e); if (e.button === 2) { if (g.sel.length) g.order(p.x, p.y, e.ctrlKey, e.shiftKey); else if (g.ships[0]?.team === g.team) g.sail(p.x, p.y, e.shiftKey) } else if (e.button === 0) { if (g.mode && !g.ships.length && g.mode !== 'guard') g.atSpot(p.x, p.y, e.shiftKey); else { this.map.setPointerCapture(e.pointerId); g.eye.go(p.x, p.y) } } }
    this.map.onpointermove = (e) => { if (e.buttons & 1) { const p = spot(e); g.eye.go(p.x, p.y) } }
    this.map.oncontextmenu = (e) => e.preventDefault()
    this.tab = h('button.tab.panel', { onclick: () => { g.buildOpen = !g.buildOpen; g.sound.play('click', 0.4) } }, h('kbd', null, 'B'), icon(I.hammer, 48), 'Build'); this.tab.title = 'Farms, mines, barracks, ranges and towers.\nBuildings are paid for in gold. Near the Temple they rise by themselves; farther out only Builders raise them.'
    this.root.append(this.bar, this.corner, this.alerts, this.hint, this.wait, map, this.tab, this.build, this.sel, this.groups, this.hero, this.heroHelp, this.cross, this.tip, this.fps); this.men = new TroopPanels(g, this.root); this.root.append(this.men.list); this.dev = new DevPanel(g); this.root.append(this.dev.root); show(this.dev.root, false)
    for (const e of this.root.children) if (!['alerts', 'hint', 'tip', 'fps', 'cross', 'heroh'].some((c) => e.classList.contains(c))) (e as HTMLElement).style.pointerEvents = 'auto'
    this.works = new WorksHud(g, this.root, this.corner)
    g.onBuildKey = (n) => { const k = BUILDABLE.filter((b) => BUILDINGS[b].group === this.group)[n - 1]; if (k) this.pick(k) }
  }
  private pick(k: BuildingKind) { if (this.g.try(lockOf(this.g, k))) { this.g.buildOpen = false; this.g.startPlacing(k); this.g.sound.play('click', 0.6) } }

  update(now: number, dt: number) {
    const g = this.g
    this.fr.n++; this.fr.t += dt; if (this.fr.t > 0.5) { this.fr.v = this.fr.n / this.fr.t; this.fr.n = this.fr.t = 0 }
    this.root.classList.toggle('hero', g.hero); this.root.classList.toggle('eyes', g.hero && g.first)
    // (what follows the pointer is moved every frame)
    const m = g.hoverMine, port = g.hoverPort, ship = g.hover && 'plan' in g.hover ? g.hover : null, aboard = ship && ship.team === g.team && g.sel.length > 0
    show(this.tip, (m >= 0 || !!port || !!aboard) && !g.hero && !g.placing)
    if (port && !g.placing) { set(this.tip, port.team === g.team ? 'Harbour. Click: build or repair ships' : 'Enemy Harbour. The enemy builds and mends its ships here'); this.place(this.tip) }
    if (aboard) { set(this.tip, ship.landed ? `Right-click: go aboard (${ship.plan.cap - g.world.fleet.soldiers(ship)} places left)` : 'Its gangplank is not out: land it first'); this.place(this.tip) }
    if (m >= 0) { const L = BUILDINGS.mine.levels[0]; set(this.tip, `Free gold mine: a Builder can claim it for ${L.gold} gold`); this.place(this.tip) }
    const say = m < 0 && !port && !aboard ? this.works.says() : null
    this.tip.dataset.c = say ? say[1] : ''; if (say) { show(this.tip, true); set(this.tip, say[0]); this.place(this.tip) }
    this.works.follow()
    if (now - this.at < 90) return
    this.at = now
    this.topbar(); this.news(now); this.hints(); this.builds(); this.chosen(); this.men.platoons(this.groups); show(this.groups, !g.hero || !g.first); this.men.update(); this.heroes()
    show(this.dev.root, g.dev && g.orders.dev && !g.hero); if (g.dev && g.orders.dev) this.dev.update()
    this.works.update(now, this.dev.root)
    if (now - this.mapAt > 180) { this.mapAt = now; this.drawMap() }
    show(this.wait, g.stalled > 0 && now - g.stalled > 700)
    show(this.fps, this.showFps); if (this.showFps) { const i = g.view.gl.info.render; set(this.fps, `${this.fr.v.toFixed(0)} fps  ${(i.triangles / 1e6).toFixed(2)} M triangles  ${i.calls} draws${g.link.online ? `  ${((g.link as unknown as { ping: number }).ping).toFixed(0)} ms` : ''}`) }
    document.body.style.cursor = g.mode || (g.hover && g.hover.team !== g.team && (g.sel.length || g.ships[0]?.team === g.team)) ? 'crosshair' : g.hover || port || m >= 0 ? 'pointer' : ''
  }
  private place(e: HTMLElement) { const u = this.g.set.scale || 1; e.style.left = `${Math.max(-10, Math.min(this.g.mouse.x / u, innerWidth / u - e.offsetWidth - 24))}px`; e.style.top = `${Math.min(this.g.mouse.y / u, innerHeight / u - e.offsetHeight - 22)}px` }

  private topbar() {
    const g = this.g, R = g.realm, t = this.top, w = g.world
    set(t.gold, String(Math.floor(R.gold))); set(t.golds, `/ ${R.goldCap}  +${R.income}/min`); set(t.food, String(Math.floor(R.food))); set(t.foods, `/ ${R.foodCap}  +${R.foodIncome}/min`)
    t.goldc.classList.toggle('full', R.gold >= R.goldCap); t.foodc.classList.toggle('full', R.food >= R.foodCap)
    set(t.pop, `${R.pop} / ${R.popCap}`); set(t.pops, R.pop >= R.popCap ? (R.housing < R.ceiling ? 'build a Farm' : 'raise the Temple') : 'troops')
    const k = g.king
    set(t.kingt, k ? `${Math.ceil(k.hp)} / ${k.r.hp}` : `rises in ${Math.max(0, Math.ceil(R.kingAt - w.time))} s`); t.hp.style.width = `${k ? (k.hp / k.r.hp) * 100 : 0}%`; t.hp.style.background = k && k.hp < k.r.hp * 0.35 ? 'var(--red)' : ''
    let builders = 0, free = 0
    for (const u of w.units) if (!u.dead && u.team === g.team && u.kind === 'builder') { builders++; if (u.order.t === 'idle') free++ }
    set(t.build, `${builders}/${RULES.maxBuilders[R.castleLevel - 1]}`); t.men.classList.toggle('full', free > 0); t.men.title = `Builders${free ? `, ${free} free` : ''}: click for one (H)`
    set(t.time, clock(w.time))
  }
  private news(now: number) {
    const g = this.g; g.notes = g.notes.filter((n) => now - n.at < 6500)
    const key = g.notes.map((n) => n.at + n.text).join('|')
    if (key !== this.keys.alerts) { this.keys.alerts = key; this.alerts.replaceChildren(...g.notes.map((n) => h('div.alert.panel' + (n.bad ? '.bad' : ''), { onclick: () => { if (n.x !== undefined) g.eye.go(n.x, n.y!) } }, icon(n.icon, 16), n.text))) }
  }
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
    if (us.length) key = this.men.key(us); else if (foe) key = this.men.foeKey(foe); else if (ss.length) { const s = ss[0], w1 = ss.length === 1; key = 's' + ss.map((x) => x.id).join() + g.mode + (g.sure > performance.now()) + (w1 ? `${s.team}|${s.landed}|${w.fleet.aboard(s).map((u) => u.kind).sort().join()}|${s.team === g.team && w.fleet.canMend(s)}` : '') } else if (q) key = 'h' + q.team + (q.team === g.team ? q.queue.join() + SHIP_KINDS.map((k) => w.fleet.canBuy(g.team, k)).join() + this.moored(q).map((s) => s.id + (w.fleet.canMend(s) ?? '') + (w.time - s.hurtAt < FLEET.calm)).join() : '') ; else if (b) key = `b${b.id}|${b.level}|${b.done}|${b.up > 0}|${b.queue.join()}|${b.auto}${b.mending}${g.sites.asked(b)}|${b.team === g.team ? (BUILDINGS[b.kind].trains ?? []).map((k) => w.canTrain(b, k)).join() + w.canUpgrade(b) + (b.aim ? 'aim' : '') + g.mode + b.feed + '|' + b.corners.map((c) => (c.paid ? 'p' : c.hp < w.cornerMax(b) - 0.5 ? 'h' : '')).join() + (w.cornerCost(b) > g.realm.gold) + (b.kind === 'castle' ? `${w.mounts.whyNot(g.team)}${w.mounts.altar[g.team].wait > 0}${!!g.lion}` : '') : ''}` ; else key = 'm' + m + g.realm.gold
    if (key !== this.keys.sel) { this.keys.sel = key; this.live = []; this.sel.replaceChildren(...(us.length ? this.men.card(us, this.live) : foe ? this.men.foe(foe, this.live) : ss.length ? this.fleet(ss) : q ? this.harbour(q) : b ? this.house(b) : this.vein(m))) }
    for (const f of this.live) f()
  }
  private health(hp: () => number, max: () => number) { const t = h('div.hpn'), i = h('i'); this.live.push(() => { set(t, `${Math.ceil(hp())} / ${max()}`); const f = hp() / max(); i.style.width = `${f * 100}%`; i.style.background = f < 0.35 ? 'var(--red)' : f < 0.6 ? 'var(--gold)' : '' }); return h('div', null, t, h('div.bar', null, i)) }
  private act(name: string, ic: number, key: string, title: string, run: () => void, on = false, cls = '') { return h('button.act' + (on ? '.on' : '') + cls, { title, onclick: () => run() }, key ? h('kbd', null, key) : null, icon(ic, 22), name) }

  private fleet(ss: Ship[]): HTMLElement[] {
    const g = this.g, F = g.world.fleet, one = ss.length === 1 ? ss[0] : null, own = ss[0].team === g.team, acts = h('div.acts')
    const sure = g.sure > performance.now(), away = () => this.act(sure ? 'Sure?' : 'Dismiss', I.cancel, 'K', 'Send it away for good: it sinks where it lies. No refund', () => g.dismiss(), sure, '.danger')
    const patrol = () => this.act('Patrol', I.patrol, 'P', 'Sail round the points you click, again and again', () => g.patrolMode(), g.mode === 'patrol')
    const assign = () => this.men.number()
    const stop = () => this.act('Stop', I.stop, 'S', 'Heave to', () => g.stop())
    if (!one) {
      acts.append(assign(), patrol(), stop(), away())
      const sum = h('div.sub'); this.live.push(() => set(sum, `${ss.reduce((n, s) => n + F.aboard(s).length, 0)} aboard of ${ss.reduce((n, s) => n + s.plan.cap, 0)} places. ${ss.some((s) => s.kind === 'galleon') ? 'Right-click the water: they sail there. A foe: the Galleons fire on it.' : 'Right-click the water: they sail there, spread out.'}`))
      return [h('div', null, h('h3', null, `${ss.length} Ships`), sum, h('div.kinds', { style: 'margin-top:7px;max-width:440px' }, ...ss.slice(0, 7).map((s) => { const n = h('b'), i = h('i'); this.live.push(() => { set(n, String(F.aboard(s).length)); i.style.width = `${(s.hp / s.plan.hp) * 100}%` }); return h('button', { title: `${s.plan.name}: click for this one only`, onclick: (e: MouseEvent) => (e.shiftKey ? (g.ships = g.ships.filter((x) => x !== s)) : g.chooseShips([s])) }, portrait(s.plan.portrait, 44), n, h('span.bar', { style: 'position:absolute;left:3px;right:3px;bottom:3px;height:4px;width:auto' }, i)) }))), acts]
    }
    const s = one, p = s.plan, state = h('div.sub')
    this.live.push(() => {
      const n = s.queue.length, t = s.dead ? 'Going down' : s.dock ? 'Docking' : s.patrol ? `On patrol (${s.patrol.length} points)` : s.sailing ? (n ? `Under sail (${n} more points)` : 'Under sail') : s.landed ? 'Moored: the gangplank is out' : 'At sea, off the shore'
      set(state, s.mend > 0 && own ? (g.world.time - s.hurtAt < FLEET.calm ? 'Under fire: the repair waits' : 'Being repaired') : own && s.status ? s.status : t)
    })
    const who = h('div.who', null, portrait(p.portrait, 64), h('div', null, h('h3', null, (own ? '' : 'Enemy ') + p.name), state, this.health(() => s.hp, () => p.hp)))
    if (!own) return [who]
    const men = F.aboard(s).filter((u) => u.team === s.team), kinds = new Map<UnitKind, number>()
    for (const u of men) kinds.set(u.kind, (kinds.get(u.kind) ?? 0) + 1)
    const n = h('div.hpn'), fill = h('i'); fill.style.background = 'var(--gold)'
    this.live.push(() => { const k = F.soldiers(s), c = s.seats.reduce((a, id) => a + (id && !g.world.unit(id)?.rider ? 1 : 0), 0); set(n, `${k} / ${p.cap} aboard${c ? `, ${c} coming` : ''}`); fill.style.width = `${(k / p.cap) * 100}%` })
    const hold = h('div', { style: 'min-width:190px' }, n, h('div.bar', null, fill), men.length ? h('div.kinds', { style: 'margin-top:7px' }, ...[...kinds].map(([k, c]) => h('button', { title: TROOPS[k].plural, style: 'cursor:default' }, portrait(TROOPS[k].portrait, 36), h('b', null, String(c))))) : h('div.sub', { style: 'margin-top:7px;max-width:200px' }, s.landed ? 'Choose troops and right-click the ship: they go aboard.' : 'Right-click a shore or a quay: it lands there.'))
    if (men.length) acts.append(this.act('Unload', I.down, 'L', s.landed ? 'Click, then click the ground: everyone goes down the gangplank and on to that spot' : 'Land it first', () => g.unload(s), g.mode === 'unload', s.landed ? '' : '.no'))
    acts.append(assign(), patrol(), stop())
    if (s.hp < p.hp - 0.5 && s.mend <= 0) { const why = F.canMend(s); acts.append(this.act('Repair', I.hammer, '', why ?? `Mend the hull for ${F.mendCost(s)} gold`, () => g.mend(s), false, why ? '.no' : '')) }
    acts.append(away())
    return [who, hold, acts]
  }
  /** the ships lying by a harbour, near enough to be mended */
  private moored(q: Harbour) { return this.g.world.ships.filter((s) => !s.dead && s.team === q.team && s.hp < s.plan.hp - 0.5 && this.g.world.fleet.canMend(s) !== 'Bring it to the harbour') }
  private harbour(q: Harbour): HTMLElement[] {
    const g = this.g, F = g.world.fleet, own = q.team === g.team, sub = h('div.sub')
    const who = h('div.who', { style: 'min-width:180px' }, portrait(SHIPS.troopship.portrait, 64), h('div', null, h('h3', null, own ? 'Harbour' : 'Enemy Harbour'), sub))
    if (!own) { set(sub, 'The enemy builds and mends its ships here'); return [who] }
    this.live.push(() => set(sub, `Fleet ${F.count(g.team)} / ${FLEET.max}${q.queue.length ? `, ${q.queue.length} on order` : ''}`))
    const row = h('div.row', null, ...SHIP_KINDS.map((k) => { const s = SHIPS[k], why = F.canBuy(g.team, k); return h('button.cell' + (why ? '.off' : ''), { title: `${s.about} Built in ${s.time} s`, onclick: () => g.launch(k) }, portrait(s.portrait, 50), h('b', null, s.name), cost(s.gold, s.food, g.realm), why && !/enough/.test(why) ? h('span.why', null, why) : null) }))
    const list = h('div.queue'), fill = h('i.p')
    this.live.push(() => { fill.style.width = `${Math.min(1, q.built) * 100}%` })
    q.queue.forEach((k, i) => list.append(h('button', { title: `${SHIPS[k].name}: click to cancel${i || !q.built ? '' : ', three quarters of its price back'}`, onclick: () => { g.do({ c: 'unlaunch', i }); g.sound.play('click', 0.5) } }, portrait(SHIPS[k].portrait, 32), i === 0 ? fill : null)))
    const hurt = this.moored(q), out = [who, h('div', null, row, q.queue.length ? list : null)]
    if (hurt.length) out.push(h('div', null, h('div.hpn', { style: 'margin-top:0' }, 'In harbour'), ...hurt.slice(0, 4).map((s) => { const n = h('span'), why = F.canMend(s), fire = g.world.time - s.hurtAt < FLEET.calm; this.live.push(() => set(n, `${s.plan.name} ${Math.ceil(s.hp)} / ${s.plan.hp}`)); return h('div.mend', null, n, s.mend > 0 ? h('b', null, fire ? 'Under fire: waits' : 'Repairing...') : h('button', { title: why ?? 'Mended 100 a second while it lies here, not while it is under fire', onclick: () => g.mend(s) }, 'Repair ', icon(I.coin, 13), String(F.mendCost(s)))) })))
    return out
  }
  private house(b: Building): HTMLElement[] {
    const g = this.g, w = g.world, r = BUILDINGS[b.kind], own = b.team === g.team, L = w.level(b), N = w.upgradeCost(b), facts: string[] = []
    if (L.yield && b.kind !== 'castle') facts.push(`+${L.yield * (60 / RULES.payout)} ${b.kind === 'farm' ? 'food' : 'gold'} a minute`)
    if (L.housing) facts.push(`houses ${L.housing}`); if (L.storage) facts.push(`stores ${L.storage}`); if (L.dmg) facts.push(`${(L.shots ?? 1) * L.dmg} damage a volley, ${L.range} m${b.kind === 'cattower' ? '. Right-click: aim at a spot' : ''}`)
    const state = h('div.sub'), who = h('div.who', null, portrait(r.portrait, 64), h('div', null, h('h3', null, `${own ? '' : 'Enemy '}${r.name}${r.levels.length > 1 ? `, level ${b.level}` : ''}`), state, this.health(() => b.hp, () => w.maxHp(b))))
    if (!b.done) return this.site(b, who, state)
    this.live.push(() => set(state, b.mending && b.hp < w.maxHp(b) ? 'Under repair: out of action until it is mended' : b.up > 0 ? `Being raised to level ${b.level + 1}: ${Math.floor(b.up * 100)}%` : facts.join(', ') || r.about))
    if (!own) return [who]
    const out = [who], tabs = autoTabs(g, b)
    if (tabs) out.push(tabs)
    if (r.trains && b.done) {
      const fill = h('i.p')
      this.live.push(() => { fill.style.width = `${b.train * 100}%` })
      out.push(h('div', null, h('div.row', null, ...r.trains.map((k) => { const t = TROOPS[k], why = w.canTrain(b, k); return h('button.cell' + (why ? '.off' : ''), { title: `${t.about}\n${why ? `${why}.` : `${t.hp} health, ${(t.time / (w.level(b).speed ?? 1)).toFixed(1)} s each.`} Shift: 5, Ctrl or Alt: 10.`, onclick: (e: MouseEvent) => g.train(b, k, e.ctrlKey || e.altKey ? 10 : e.shiftKey ? 5 : 1) }, portrait(t.portrait, 50), h('b', null, t.name), cost(t.gold, t.food, g.realm), why && !/enough/.test(why) ? h('span.why', null, why.split(':')[0]) : null) })), b.queue.length ? queueOf(g, b, fill) : null))
      if (b.kind === 'castle') out[out.length - 1].firstElementChild!.append(this.temple())
    }
    if (b.kind === 'castle' && b.corners.length) {
      const row = h('div', { style: 'display:grid;grid-template-columns:1fr 1fr;gap:4px 8px;width:136px' }), max = w.cornerMax(b), price = w.cornerCost(b), names = ['Front left', 'Front right', 'Back left', 'Back right']
      b.corners.forEach((c, i) => { const f = h('i'); this.live.push(() => { const q = b.corners[i]; f.style.width = `${q ? (q.down ? 0 : (q.hp / max) * 100) : 0}%`; f.style.background = q?.paid ? '#6fb2ea' : '' }); row.append(h('div', { title: `${names[i]} tower${c.down ? ': its archer has fallen' : ''}` }, h('div.sub', { style: 'font-size:10.5px' }, names[i]), h('div.bar', { style: 'width:100%' }, f))) })
      out.push(h('div', null, h('div.hpn', { style: 'margin-top:0' }, 'Corner towers'), row, b.corners.some((c) => c.paid) ? h('div.sub', { style: 'margin-top:5px' }, 'Being mended') : price ? h('div.mend', { style: 'min-width:0' }, h('button', { title: 'Builders put the towers and their archers back', onclick: () => { if (g.realm.gold < price) g.try('Not enough gold'); else { g.do({ c: 'corners', b: b.id }); g.sound.play('click', 0.6) } } }, 'Repair ', icon(I.coin, 13), String(price))) : null))
    }
    if (r.trains && b.done && b.kind !== 'castle') out.push(h('div', null, h('div.hpn', { style: 'margin-top:0' }, 'Recruits join'), h('div', { style: 'display:flex;gap:3px;margin-top:4px' }, ...[1, 2, 3, 4, 5, 6].map((i) => h('button', { title: b.feed === i ? 'Join no platoon' : `Join platoon ${i} (Shift+${i})`, style: `width:21px;height:21px;border-radius:4px;font-weight:700;border:1px solid ${b.feed === i ? GROUPS[i] : 'var(--edge2)'};color:${GROUPS[i]};background:${b.feed === i ? 'rgba(255,255,255,.12)' : 'none'}`, onclick: () => g.group(i, true, false) }, String(i))))))
    const acts = h('div.acts')
    if (w.canAim(b)) acts.append(this.act('Ground', I.bow, '', 'Attack ground: then click a spot or a foe in its reach, and it shoots there until told otherwise', () => { g.mode = g.mode === 'ground' ? null : 'ground' }, g.mode === 'ground' || !!b.aim))
    if (b.aim) acts.append(this.act('Stop aiming', I.stop, 'S', 'It shoots by itself again', () => g.release(b)))
    if (N && b.done && !(b.up > 0)) { const why = w.canUpgrade(b); acts.append(h('button.cell' + (why ? '.off' : ''), { title: `Raise to level ${b.level + 1}`, onclick: () => g.upgrade(b) }, icon(I.up, 26), h('b', null, `Level ${b.level + 1}`), cost(N.gold, N.food, g.realm), why && !/enough/.test(why) ? h('span.why', null, why) : null)) }
    if (b.kind !== 'castle') {
      const t = this.act('Rotate', I.patrol, 'T', '', () => g.turn(b)), asked = g.sites.asked(b), a = this.act(asked ? `Again: +${w.works.refund(b).gold}` : 'Demolish', I.disband, 'Del', `Pull it down: ${g.sites.back(b)} back (30% of its price and its levels; its training queue in full).\nClick again within 3 s to confirm.`, () => g.demolish(b), false, '.danger')
      let at = 0; this.live.push(() => { if (performance.now() - at < 600) return; at = performance.now(); const why = w.works.whyNoTurn(b); t.title = turnTitle(why); t.classList.toggle('no', !!why) })
      acts.append(t, a)
    }
    out.push(acts)
    return out
  }
  /** a site: how far it has risen and who raises it; Cancel gives part of its price back */
  private site(b: Building, who: HTMLElement, state: HTMLElement): HTMLElement[] {
    const g = this.g, own = b.team === g.team, crew = h('div.sub'), fill = h('i'), back = g.world.works.refund(b); fill.style.background = 'var(--gold)'; who.lastElementChild!.append(h('div.bar', { style: 'margin-top:5px' }, fill), crew)
    this.live.push(() => { const [t, c, bad] = siteText(g, b); set(state, `${b.kind === 'mine' ? 'Being claimed' : 'Being built'}:  ${t}`); set(crew, c); crew.style.color = bad ? 'var(--red)' : ''; fill.style.width = `${b.built * 100}%` })
    return own ? [who, h('div.acts', null, h('button.cell', { title: `Cancel the site [Delete]\nIts walls come down and ${g.sites.back(b)} comes back (75% of its price).`, onclick: () => g.demolish(b) }, h('kbd.k', null, 'Del'), icon(I.cancel, 26), h('b', null, 'Cancel'), h('span.cost', null, icon(I.coin, 14), `+${back.gold}`)))] : [who]
  }
  /** the altar's prayer for the Lion, in the Temple's hall */
  private temple(): HTMLElement {
    const g = this.g, M = g.world.mounts, a = M.altar[g.team], c = M.offering(g.team), why = M.whyNot(g.team), state = h('span.why', { style: 'color:var(--gold)' }), busy = a.wait > 0
    if (busy) this.live.push(() => set(state, `Praying at the altar ${clock(a.wait)}`)); else if (g.lion) set(state, 'Walks with you')
    return h('button.cell' + (why ? '.off' : ''), { title: `Temple, incense altar. Pray for the Lion of Judah: it joins your heroes in ${MOUNT.prayer / 60} minutes. The hero must stay at the altar until prayer ends.`, onclick: () => { if (!busy && !g.lion) g.pray() } }, portrait(TROOPS.lion.portrait, 50), h('b', null, 'Lion of Judah'), busy || g.lion ? state : cost(c.gold, c.food, g.realm), busy || g.lion ? null : h('span.why', { style: why ? '' : 'color:var(--gold)' }, why ? '' : 'Pray at the altar'))
  }
  private vein(i: number): HTMLElement[] {
    const g = this.g, L = BUILDINGS.mine.levels[0], ok = g.realm.gold >= L.gold
    return [h('div.who', null, portrait(BUILDINGS.mine.portrait, 64), h('div', null, h('h3', null, 'Free gold mine'), h('div.sub', null, `Claimed, it brings ${L.yield! * (60 / RULES.payout)} gold a minute. A Builder walks there and opens it.`))), h('div.acts', null, h('button.cell' + (ok ? '' : '.off'), { onclick: () => g.claim(i) }, icon(I.flag, 26), h('b', null, 'Claim'), cost(L.gold, L.food, g.realm)))]
  }

  private heroes() {
    const g = this.g, k = g.lead
    for (const e of [this.hero, this.heroHelp, this.cross]) show(e, g.hero)
    if (!g.hero || !k) return
    if (!this.hero.childElementCount || this.hero.dataset.k !== k.kind) { this.hero.dataset.k = k.kind; const t = h('b'), i = h('i'); this.hero.replaceChildren(portrait(k.r.portrait, 44), h('div', null, h('b', null, k.r.name + ' '), t, h('div.bar', { style: 'margin-top:6px' }, i))); (this.hero as unknown as { up: (u: Unit) => void }).up = (u) => { set(t, `${Math.ceil(u.hp)} / ${u.r.hp}`); i.style.width = `${(u.hp / u.r.hp) * 100}%` } }
    (this.hero as unknown as { up: (u: Unit) => void }).up(k)
    const M = g.world.mounts, m = k.fly ? k : M.mountOf(k), fly = M.flying(k), by = !m && g.mountNear(k), glass = g.eye.glass
    this.cross.hidden = glass > 0.5
    this.cross.style.background = g.cmd ? '#f0b440' : ''
    const run = m?.kind === 'lion' ? `Lion of Judah    Flaps ${m.fly!.flaps}/${MOUNT.flaps}` : m ? 'Chestnut Horse' : ''
    const help = `${k.id}|${run}|${fly}|${!!by && by.kind}|${g.first}|${g.cmd}|${g.sheathed}|${g.sel.length}|${g.mode}|${g.world.command.followers(k.id).length}|${k.rider ? 1 : 0}`
    if (this.heroHelp.dataset.k === help) return
    this.heroHelp.dataset.k = help
    const view = g.first ? 'V Third person' : 'V First person', lead = k.r.hero ? [`C ${g.world.command.followers(k.id).length ? 'Stop following' : 'Follow me'}`, 'R Command'] : []
    const line = g.cmd ? [g.mode === 'patrol' ? 'Click Patrol point' : 'Click Choose', ...(g.mode === 'patrol' ? ['Enter Start'] : ['Right-click Order', '1-6 Platoon', 'P Patrol']), 'C Follow me', 'R Back']
      : fly ? ['Space Flap', 'Shift Dive', 'Click Pounce', ...(k.fly ? [] : [k.r.ranged ? 'Right-hold Bow' : 'Right-click Strike']), view]
      : m ? [m.kind === 'lion' ? 'Click Pounce' : k.r.ranged ? 'Right-hold Bow' : 'Click Strike', 'Space Jump', ...(k.fly ? [] : ['Shift Dismount']), ...lead, view, 'Tab Overview']
      : k.r.siege ? ['WASD Drive', 'Shift Faster', 'Click Throw a stone', view, 'Tab Overview']
      : ['WASD Walk', 'Shift Run', 'Space Jump', ...(k.kind === 'spy' ? ['Click Spyglass', 'Right-hold Shoot'] : k.r.ranged ? ['Right-hold Shoot'] : ['Click Strike', g.sheathed ? 'F Draw' : 'F Sheathe']), ...(by ? [`Shift Ride the ${by.kind === 'lion' ? 'Lion' : 'horse'}`] : []), ...lead, view, 'Tab Overview']
    this.heroHelp.replaceChildren(...(run ? [h('b', { style: 'color:var(--gold)' }, run)] : []), ...(g.cmd ? [h('b', { style: 'color:var(--gold)' }, g.sel.length ? `${g.sel.length} chosen` : 'Command')] : []), ...shortcuts(...line))
  }

  private drawMap() {
    const g = this.g, w = g.world, e = g.eye
    const thumbOk = this.thumb.complete && this.thumb.naturalWidth > 0
    const key = `${w.tick}|${w.sightVersion}|${e.x.toFixed(1)},${e.y.toFixed(1)},${e.dist.toFixed(1)},${e.yaw.toFixed(2)},${e.hero ? 1 : 0}|${thumbOk ? 1 : 0}`
    if (key === this.mapKey) return
    this.mapKey = key
    const c = this.map.getContext('2d')!, S = this.map.width, H = w.map.half, X = (x: number) => ((x + H) / (2 * H)) * S, Y = (y: number) => ((H - y) / (2 * H)) * S
    if (thumbOk) c.drawImage(this.thumb, 0, 0, S, S); else { c.fillStyle = '#28483a'; c.fillRect(0, 0, S, S) }
    const n = w.seeN, F = this.fog
    if (F.width !== n) { F.width = F.height = n; this.fogImg = null; this.fogVer = -1 }
    if (this.fogVer !== w.sightVersion || this.fogTeam !== g.team) {
      this.fogVer = w.sightVersion; this.fogTeam = g.team
      const fc = F.getContext('2d')!
      if (!this.fogImg) { this.fogImg = fc.createImageData(n, n); this.fogU32 = new Uint32Array(this.fogImg.data.buffer) }
      const u32 = this.fogU32!, se = w.sight[g.team], ex = w.explored[g.team]
      // Little-endian RGBA (10, 12, 14, alpha): alpha 0 = visible, 70 = explored, 150 = unexplored
      const C_VIS = 0x000e0c0a, C_EXP = 0x460e0c0a, C_HID = 0x960e0c0a
      for (let j = 0; j < n; j++) {
        const srcRow = j * n, dstRow = (n - 1 - j) * n
        for (let i = 0; i < n; i++) {
          const a = srcRow + i
          u32[dstRow + i] = se[a] ? C_VIS : ex[a] ? C_EXP : C_HID
        }
      }
      fc.putImageData(this.fogImg, 0, 0)
    }
    c.imageSmoothingEnabled = true; c.drawImage(F, 0, 0, S, S)
    // (the houses as they were last seen)
    const known = houses(w)
    w.map.meta.mines.forEach((m, i) => { if (known.some((b) => b.mine === i)) return; c.fillStyle = '#f0b440'; c.strokeStyle = '#1b1508'; c.lineWidth = 2; c.beginPath(); const x = X(m.p[0]), y = Y(m.p[1]); c.moveTo(x, y - 8); c.lineTo(x + 7, y); c.lineTo(x, y + 8); c.lineTo(x - 7, y); c.closePath(); c.fill(); c.stroke() })
    for (const b of known) { const r = b.kind === 'castle' ? 9 : 5; c.fillStyle = b.team === g.team ? '#8be36b' : '#ef5a40'; c.strokeStyle = 'rgba(0,0,0,.8)'; c.lineWidth = 2; c.fillRect(X(b.cx) - r, Y(b.cy) - r, r * 2, r * 2); c.strokeRect(X(b.cx) - r, Y(b.cy) - r, r * 2, r * 2) }
    for (const u of w.units) { if (u.dead || (u.team !== g.team && !w.sees(g.team, u))) continue; const r = u.r.hero ? 5 : 2.6; c.fillStyle = u.team === g.team ? (u.r.hero ? '#ffe08a' : '#c5ffae') : '#ff7a5e'; c.beginPath(); c.arc(X(u.x), Y(u.y), r, 0, 7); c.fill() }
    for (const q of w.fleet.harbours) { if (q.team !== g.team && !w.explored[g.team][w.seeCell(q.x, q.y)]) continue; const x = X(q.x), y = Y(q.y); c.strokeStyle = q.team === g.team ? '#a8d8ff' : '#ef5a40'; c.lineWidth = 2.5; c.beginPath(); c.arc(x, y - 5, 2.5, 0, 7); c.moveTo(x, y - 2.5); c.lineTo(x, y + 7); c.moveTo(x - 6, y + 2); c.quadraticCurveTo(x, y + 12, x + 6, y + 2); c.stroke() }
    for (const s of w.ships) {
      if (s.dead || (s.team !== g.team && !w.spots1(g.team, s.x, s.y))) continue
      const x = X(s.x), y = Y(s.y), a = Math.cos(s.yaw), b = -Math.sin(s.yaw), l = s.kind === 'scout' ? 7 : 10, on = g.ships.includes(s)
      c.beginPath(); c.moveTo(x + a * l, y + b * l); c.lineTo(x - a * l * 0.7 - b * 4.5, y - b * l * 0.7 + a * 4.5); c.lineTo(x - a * l * 0.7 + b * 4.5, y - b * l * 0.7 - a * 4.5); c.closePath()
      c.fillStyle = s.team === g.team ? (on ? '#fff' : '#a8d8ff') : '#ff7a5e'; c.strokeStyle = 'rgba(0,0,0,.8)'; c.lineWidth = 2; c.fill(); c.stroke()
    }
    // what the eye takes in
    c.strokeStyle = '#fff'; c.lineWidth = 2.5; c.beginPath(); let k = 0
    for (const [a, b] of [[-1, -1], [1, -1], [1, 0.9], [-1, 0.9]]) { const p = g.eye.pick(a, b); if (p) { if (k++) c.lineTo(X(p.x), Y(p.y)); else c.moveTo(X(p.x), Y(p.y)) } }
    c.closePath(); if (k > 2) c.stroke()
    this.north.style.transform = `translateX(-50%) rotate(${g.eye.yaw}rad)`
  }
}
