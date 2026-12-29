// What is said and asked of the chosen troops: their card with its orders, the lists over its buttons (stance, formation,
// platoon), the panel of the platoons, and the card of a foe. After VLHUDGame.cpp (DrawTroopSelection, DrawPicker,
// DrawAssignPicker, DrawPlatoonPanel). The Hud calls it; what changes often is written in place through `live`.
import { GROUPS, type Game } from '../game.ts'
import { TROOPS, type Stance, type UnitKind } from '../core/rules.ts'
import { SHAPES, type Shape } from '../sim/command.ts'
import { playable } from '../sim/hands.ts'
import type { Unit } from '../sim/world.ts'
import { I, clock, h, icon, portrait, set } from './dom.ts'

export const STANCES: readonly Stance[] = ['aggressive', 'defensive', 'hold']
const STANCE = { aggressive: ['Aggressive', 'Go for any foe in sight, and chase it.'], defensive: ['Defensive', 'Fight foes near their post, then go back to it.'], hold: ['Hold', 'Archers stay put; swordsmen guard their post.'] } as const
const SHAPE_IC = [8, 8, 9, 10, 11, 2]
const SHAPE = ['Heroes lead, swordsmen front, archers behind.', 'Ranks wider than deep, archers behind.', 'Two or three abreast.', 'A point in front: 1, 3, 5 ... from it back.', 'As many ranks as files.', 'No formation: each keeps its place, own pace.'] as const
/** the recruits' flag calls no more together (as the platoons' rules have it) */
const FULL = 24
const six = [1, 2, 3, 4, 5, 6]
type Lists = 'stance' | 'form' | 'assign'
const keep = (k: string, on: boolean) => { try { localStorage.setItem(k, on ? '1' : '') } catch { /* not kept */ } }
const a = (n: string) => (/^[AEIOU]/.test(n) ? 'an ' : 'a ') + n
const kept = (k: string) => { try { return !!localStorage.getItem(k) } catch { return false } }
const health = (f: number) => (f < 0.35 ? 'var(--red)' : f < 0.6 ? 'var(--gold)' : '')

export class TroopPanels {
  private g: Game
  private root: HTMLElement
  /** the list that is open over a button: of the chosen (n 0) or of platoon n */
  readonly list = h('div.pick.panel')
  private on: { k: Lists; n: number } | null = null
  private listKey = ''; private rowKey = ''
  private low = kept('sr-card'); private wide = kept('sr-platoons')
  private rows: (() => void)[] = []
  private away = (e: PointerEvent) => { const t = e.target as Element | null; if (!t?.closest?.('.pick') && !t?.closest?.('[data-list]')) this.close() }
  constructor(g: Game, root: HTMLElement) { this.g = g; this.root = root; this.list.hidden = true; g.closeList = () => { if (!this.on) return false; this.close(); return true } }

  // ---------------------------------------------------------------- the lists
  close() { if (!this.on) return; this.on = null; this.list.hidden = true; this.listKey = ''; removeEventListener('pointerdown', this.away, true) }
  private open(k: Lists, n = 0) {
    this.g.sound.play('click', 0.4)
    if (this.on && this.on.k === k && this.on.n === n) { this.close(); return }
    this.close(); this.on = { k, n }; addEventListener('pointerdown', this.away, true)
    if (k === 'assign') this.g.buildOpen = false
    this.lists()
  }
  private anchor() { const o = this.on; return o ? this.root.querySelector<HTMLElement>(`[data-list="${o.k}${o.n}"]`) : null }
  private lists() {
    const o = this.on, g = this.g, a = this.anchor()
    if (!o) return
    if (!a || !a.getClientRects().length) { this.close(); return }
    const P = g.world.platoons, us = g.sel, n = o.n
    let key = o.k + n
    if (o.k === 'assign') key += six.map((i) => this.count(i)).join() + '|' + this.common()
    else if (o.k === 'stance') key += n ? P.of[g.team][n].stance : this.stance(us)
    else key += n ? P.of[g.team][n].shape : g.shape(us)
    if (key !== this.listKey) { this.listKey = key; this.list.classList.toggle('assign', o.k === 'assign'); this.list.replaceChildren(...(o.k === 'assign' ? this.chips() : this.states(o.k, n))) }
    this.list.hidden = false
    const u = g.set.scale || 1, r = a.getBoundingClientRect(), p = a.closest('.panel')!.getBoundingClientRect(), W = this.list.offsetWidth, wide = innerWidth / u
    this.list.style.left = `${Math.max(8, Math.min(wide - W - 8, (r.left + r.width / 2) / u - W / 2))}px`
    this.list.style.bottom = `${(innerHeight - p.top) / u + 6}px`
  }
  private states(k: 'stance' | 'form', n: number): HTMLElement[] {
    const g = this.g, P = g.world.platoons, stance = k === 'stance', now = stance ? (n ? P.of[g.team][n].stance : this.stance(g.sel)) : String(n ? P.of[g.team][n].shape : g.shape())
    const row = (id: string, ic: HTMLElement, name: string, line: string, run: () => void) => h('button.st' + (id === now ? '.on' : ''), { onclick: () => { this.close(); run() } }, ic, h('div', null, h('b', null, name), h('small', null, line)))
    return [h('div.ph', null, h('b', null, (stance ? 'STANCE' : 'FORMATION') + (n ? `  ·  PLATOON ${n}` : '')), h('span', null, now === 'mixed' ? h('i.mix', null, 'Mixed   ·   ') : null, n ? 'right click: the next' : stance ? 'G: the next' : 'F: the next')),
      ...(stance ? [...STANCES.map((s) => row(s, icon(I[s], 30), STANCE[s][0], STANCE[s][1], () => g.stance(s, n))), row('retreat', icon(I.shield, 30), 'Retreat', 'Run to the Temple or click a retreat point.', () => g.retreat(n))]
        : SHAPES.map((s, i) => row(String(i), this.shapeIcon(i as Shape, 30), s, SHAPE[i], () => g.formation(i as Shape, n))))]
  }
  /** Smart has the heroes' crown at its front */
  private shapeIcon(s: Shape, px: number) { const e = h('span.shp', { style: `width:${px}px;height:${px}px` }, icon(SHAPE_IC[s], px)); if (s === 0) { const c = icon(I.crown, Math.round(px * 0.45)); c.classList.add('cr'); e.append(c) } return e }
  private common() { const g = this.g; if (!g.ships.length) return g.platoonOf(g.sel); const n = g.fleets.get(g.ships[0].id) ?? 0; return n && g.ships.every((s) => g.fleets.get(s.id) === n) ? n : 0 }
  private count(n: number) { const g = this.g; let k = 0; if (g.ships.length) { for (const s of g.myShips) if (g.fleets.get(s.id) === n) k++ } else for (const u of g.world.units) if (u.platoon === n && u.team === g.team && !u.dead) k++; return k }
  private chips(): HTMLElement[] {
    const g = this.g, all = this.common(), ships = g.ships.length > 0, what = ships ? 'ships' : 'troops'
    return [h('div.ph', null, h('b', null, ships ? 'NUMBER THESE SHIPS' : 'ASSIGN TO PLATOON'), h('span', null, 'or Shift + 1-6')), h('div.chips', null, ...six.map((n) => {
      const k = this.count(n), here = all === n, left = k - (ships ? g.ships.length : g.sel.length)
      const say = here ? (left > 0 ? `Leave platoon ${n}\nThe selected ${what} are taken out of it: its other ${left} stay.` : `Leave platoon ${n}\nThe selected ${what} are taken out of it: nobody is left, so it is disbanded.`) : k ? `Join platoon ${n}   [Shift + ${n}]\nThe selected ${what} join its ${k}: nobody is put out of it.\nA ${what.slice(0, -1)} already in another platoon leaves that one.` : `Form platoon ${n}   [Shift + ${n}]\nThe selected ${what} become this platoon.\nA ${what.slice(0, -1)} already in another platoon leaves that one.`
      return h('button' + (here ? '.on' : ''), { style: `--gc:${GROUPS[n]}`, title: say, onclick: () => { this.close(); if (here && !ships) g.leave(n); else g.group(n, true, false) } }, h('b', null, String(n)), h('small', null, here ? 'leave' : k ? `${k} in it` : 'new'))
    }))]
  }

  // ---------------------------------------------------------------- the chosen
  private stance(us: Unit[]): Stance | 'mixed' { const g = this.g, p = g.platoonOf(us); if (p) return g.world.platoons.of[g.team][p].stance; const f = us.filter((u) => u.kind !== 'builder'); return !f.length ? 'defensive' : f.every((u) => u.stance === f[0].stance) ? f[0].stance : 'mixed' }
  private fights(u: Unit) { const w = this.g.world; return u.swing >= 0 || (u.target !== 0 && w.time - u.foughtAt < 0.5) || !!u.aimAt }
  private named(us: Unit[]) { let s = 0, a = 0, k = 0, o = 0; for (const u of us) { if (u.kind === 'king') k++; else if (u.kind === 'swordsman') s++; else if (u.r.ranged && !u.r.hero && !u.r.siege && u.kind !== 'spy') a++; else o++ } const same = us.length > 0 && us.every((u) => u.kind === us[0].kind); return k ? 'King\'s guard' : same ? us[0].r.plural : o || (s && a) ? 'Mixed host' : a ? 'Archers' : 'Swordsmen' }
  /** what they are at, in a word or two */
  private doing(us: Unit[]): string {
    const w = this.g.world, C = w.command, u = us[0], name = (id: number) => { const b = w.building(id), v = w.unit(id); return b ? `the ${b.name}` : v ? (v.r.hero ? v.r.name : a(v.r.name)) : '' }
    if (u.praying) { const l = w.mounts.altar[u.team].wait; return `Praying at the altar${l > 0 ? ` ${clock(l)}` : ''}` }
    const ground = us.reduce((n, x) => n + (x.aimAt ? 1 : 0), 0)
    if (ground) return ground === us.length ? 'Attack ground' : `Attack ground (${ground} of ${us.length})`
    const r = C.patrolOf(u), g = C.guardOf(u), f = C.following(u), c = C.chainOf(u)
    if (r) return `Patrolling (${r.pts.length} points)`
    if (c) { const k = c.items.length; if (k > 1) return `${k} orders, one after another` }
    if (u.kind === 'builder') { const k = u.queue.length; if (k) return `${k} ${k === 1 ? 'order' : 'orders'} queued (Esc clears)` }
    return u.order.t === 'amove' ? 'Attack-move' : g ? (g.n ? `Guarding platoon ${g.n}` : `Guarding ${name(g.ward)}`) : C.roaming(u) ? 'Roaming' : f ? `Following ${name(f)}` : u.on ? 'Mounted' : u.kind === 'lion' && !u.under ? 'V for first person / Shift nearby to ride' : ''
  }
  private line(us: Unit[]): string {
    const g = this.g, P = g.world.platoons, p = g.platoonOf(us), s = this.stance(us), st = s === 'mixed' ? 'Mixed' : STANCE[s][0]
    if (us.every((u) => u.kind === 'builder' || u.r.mount) && !p) return ''
    if (us.length === 1 && P.leads(us[0])) return `Leader of platoon ${p}  ·  Stance: ${st}`
    if (!p) return `Stance: ${st}  ·  Shift + 1-6 joins a platoon`
    const l = P.leader(g.team, p)
    return `Platoon ${p}  ·  ${l ? `led by ${l.r.hero ? l.r.name : a(l.r.name)}` : 'no leader'}  ·  ${SHAPES[g.shape(us)]}  ·  ${st}`
  }
  private canGround(us: Unit[]) { return us.some((u) => (u.r.ranged || u.r.siege) && u.kind !== 'spy') }
  /** the card is built again when this changes */
  key(us: Unit[]) {
    const g = this.g, c = new Map<string, number>(); for (const u of us) { const k = u.kind + (u.on ? '+' : ''); c.set(k, (c.get(k) ?? 0) + 1) }
    const p = g.platoonOf(us), one = us.length === 1 ? us[0] : null, C = g.world.command, was = g.picked.length ? g.picked.map((u) => u.kind + (u.on ? '+' : '')).sort().join() : ''
    return 'u' + [...c].join() + '|' + p + (p ? g.world.platoons.of[g.team][p].leader : '') + this.stance(us) + g.shape(us) + g.inStep(us) + g.mode + (g.sure > performance.now()) + (one ? `${one.id}${g.world.platoons.leads(one)}${one.platoon}` : '') + (C.guardOf(us[0]) ? 'g' : '') + C.roaming(us[0]) + !!us[0].aimAt + this.low + was + (this.on ? this.on.k + this.on.n : '')
  }
  private act(name: string, ic: HTMLElement | number, key: string, title: string, run: () => void, on = false, more: Record<string, unknown> = {}, cls = '') { return h('button.act' + (on ? '.on' : '') + cls, { title, onclick: () => run(), ...more }, key ? h('kbd', null, key) : null, typeof ic === 'number' ? icon(ic, 22) : ic, name) }
  /** a button whose click opens its list, and whose right click takes the next */
  private more(k: Lists, n: number, next: () => void) { return { 'data-list': k + n, onclick: (e: MouseEvent) => { e.stopPropagation(); this.open(k, n) }, oncontextmenu: (e: MouseEvent) => { e.preventDefault(); e.stopPropagation(); this.close(); next() } } }
  private lit(k: Lists, n: number) { return this.on?.k === k && this.on.n === n }
  private fold() { const b = h('button.fold', { title: this.low ? 'Selection\nClick: the selection\'s panel (its numbers and buttons).' : 'Fold\nClick: put the selection\'s panel away (one line stays).', onclick: () => { this.low = !this.low; keep('sr-card', this.low); this.g.sound.play('click', 0.4) } }, icon(this.low ? I.up : I.down, 16)); return b }

  card(us: Unit[], live: (() => void)[]): HTMLElement[] {
    const g = this.g, w = g.world, P = w.platoons, one = us.length === 1 ? us[0] : null, p = g.platoonOf(us), kinds = new Map<string, Unit[]>()
    for (const u of us) { const k = u.kind + (u.on ? '+' : ''); kinds.set(k, [...(kinds.get(k) ?? []), u]) }
    // (those a kind was picked out of stay in the row, to be taken in again)
    if (g.picked.length) for (const u of g.picked) if (!u.dead) { const k = u.kind + (u.on ? '+' : ''); if (!kinds.has(k)) kinds.set(k, []) }
    const max = us.reduce((s, u) => s + u.r.hp, 0), num = h('span'), bar = h('i'), war = h('span.war')
    live.push(() => { let hp = 0, f = 0; for (const u of us) { hp += u.dead ? 0 : u.hp; if (this.fights(u)) f++ } const q = hp / max; set(num, one ? `${Math.ceil(one.hp)} / ${one.r.hp}` : `Health ${Math.round(q * 100)}%`); bar.style.width = `${q * 100}%`; bar.style.background = health(q); war.hidden = !f; set(war.lastChild as Element, one ? 'fighting' : `${f} fighting`) })
    war.append(icon(I.swords, 14), h('span'))
    const name = one ? one.r.name : p ? this.named(us) : kinds.size === 1 && !g.picked.length ? `${us.length} ${us[0].r.plural}` : `${us.length} Troops`
    const title = h('h3', null, name, one && P.leads(one) ? icon(I.crown, 18) : null, this.fold())
    if (this.low) return [h('div.who.low', null, title, h('div.hpn', null, num, war), h('div.bar', null, bar))]
    const lead = P.leader(g.team, p), at = h('div.do'), line = h('div.sub')
    live.push(() => { set(at, this.doing(us) || (one ? one.r.about : '')); set(line, this.line(us)); line.hidden = !line.textContent })
    const row = one ? null : h('div.kinds', null, ...[...kinds].map(([k, l]) => { const kind = k.replace('+', '') as UnitKind, on = k.endsWith('+'), lion = on && [...l, ...g.picked].some((u) => u.kind === kind && w.unit(u.on)?.kind === 'lion'); return h('button' + (l.length ? '' : '.no'), { title: `${TROOPS[kind].name}${lion ? ' on the Lion' : on ? ' on horseback' : ''}\nClick to select this type. Shift-click to add or remove it.`, onclick: (e: MouseEvent) => { g.only(kind, on, e.shiftKey); g.sound.play('click', 0.35) } }, portrait(TROOPS[kind].portrait, 40), on ? h('span.hrs', null, portrait(TROOPS[lion ? 'lion' : 'horse'].portrait, 20)) : null, lead && l.includes(lead) ? h('span.crw', null, icon(I.crown, 16)) : null, h('b', null, l.length ? String(l.length) : '')) }),
      g.picked.length ? h('button.all', { title: 'All troops\nRestore the original selection.', onclick: () => { g.everyone(); g.sound.play('click', 0.35) } }, 'All') : null)
    const range = this.canGround(us), circles = h('div.key', null, h('i.dash'), 'sight', range ? h('i.solid') : null, range ? 'range' : null)
    const who = h('div.who' + (one ? '' : '.many'), null, one ? portrait(one.r.portrait, 64) : null, h('div', null, title, at, line, row, h('div.hpn', null, num, war), h('div.bar', null, bar), circles))
    return [who, this.orders(us, one, p)]
  }
  private orders(us: Unit[], one: Unit | null, p: number): HTMLElement {
    const g = this.g, acts = h('div.acts.many'), A = (...x: Parameters<TroopPanels['act']>) => acts.append(this.act(...x)), C = g.world.command
    const foot = us.filter((u) => !u.r.mount), fight = foot.some((u) => u.kind !== 'builder'), mode = (m: typeof g.mode) => { g.mode = g.mode === m ? null : m }
    if (foot.length) A('Assign', I.flag, '', 'Assign to a platoon   [Shift + 1-6]\nPick a platoon: the selected troops join it and its members stay (an empty slot: they form it). A troop in another platoon leaves that one.', () => {}, this.lit('assign', 0), { 'data-list': 'assign0', onclick: () => this.open('assign') })
    if (us.some((u) => u.on)) A('Dismount', I.down, 'Z', 'Dismount   [Z]\nSelected riders step down beside their horses. Troops on foot keep their orders.', () => g.dismount())
    if (foot.length && !fight) { A('Build', I.hammer, 'B', 'Build   [B]\nFarms, mines, barracks, ranges and towers.\nBuildings are paid for in gold. Near the Temple they rise by themselves; farther out only Builders raise them.', () => { g.buildOpen = true }); A('Stop', I.stop, 'S', 'Stop   [S]\nThey drop every order, the queued ones too.', () => g.stop()) }
    if (fight) {
      const s = this.stance(us), f = g.shape(us), step = g.inStep(us)
      A('Patrol', I.patrol, 'P', 'Patrol   [P]\nThen left click the points (one after another), Enter starts: they go to the first, then walk to the last and back again, fighting what they meet, until given another order. Esc / right click cancels.', () => g.patrolMode(), g.mode === 'patrol' || !!C.patrolOf(us[0]))
      A('Guard', I.shield, one?.r.hero ? '' : 'V', `Guard${one?.r.hero ? '' : '   [V]'}\nThen click one of your buildings or units: stay by it and fight what comes near (a troop in a platoon: the whole platoon). Or right-click a building, a Builder or King David.`, () => g.guardMode(), g.mode === 'guard' || !!C.guardOf(us[0]))
      if (this.canGround(us)) A('Ground', I.bow, '', 'Attack ground   [Ctrl + right click]\nThen click a spot or a foe\'s building: the archers and catapults shoot there until given another order, walking into reach first. No friendly fire: your own troops and buildings are never hurt. Swordsmen take no part.', () => mode('ground'), g.mode === 'ground' || !!us[0].aimAt)
      if (us.some((u) => u.kind === 'spy')) A('Roam', I.spy, 'O', 'Roam   [O]\nThe Spy wanders on its own, to ground it has not been to lately, clear of foes\' towers. If it is attacked it runs home to the Temple.', () => g.roam(), us.some((u) => u.kind === 'spy' && C.roaming(u)))
      A(s === 'mixed' ? 'Mixed' : STANCE[s][0], icon(I[s === 'mixed' ? 'defensive' : s], 22), 'G', `Stance: ${s === 'mixed' ? 'mixed' : STANCE[s][0]}   [G]\nClick to choose a stance or retreat. G or right click: the next, Aggressive > Defensive > Hold ground. Hold ground: archers stay put and shoot what is in reach; swordsmen fight only within half their view of their post, then step back.`, () => {}, this.lit('stance', 0), this.more('stance', 0, () => g.stance()))
      A(SHAPES[f], this.shapeIcon(f, 22), 'F', `Formation: ${SHAPES[f]}   [F]\nClick: the list of shapes, to pick one; they form up in it now. F or right click: the next. Smart (heroes lead, swordsmen in front, archers behind, the Spy on the flanks) > Line > Column > Wedge > Square > Loose (no formation).`, () => {}, this.lit('form', 0), this.more('form', 0, () => g.formation()))
      if (foot.length > 1) A(step ? 'Together' : 'Free', I.pop, 'M', 'March together   [M]\n' + (f !== 5 ? 'In formation they always keep the slowest one\'s pace (King David\'s, the Spy\'s are quicker), so the formation holds. Loose (F) lets each march at its own speed.' : step ? 'On: on the march everyone keeps the slowest one\'s pace, so they arrive together. Click for each at its own speed.' : 'Off: each marches at its own speed. Click to keep them together at the slowest one\'s pace.'), () => g.pace(), step)
    }
    if (one && one.platoon && !g.world.platoons.leads(one) && fight) A('Lead', I.crown, '', `Lead platoon ${one.platoon}\nThis one leads it from now on: the formation forms up on it.`, () => g.makeLeader(one))
    if (p) A('Disband', I.disband, 'Del', 'Disband platoon   [Delete]\nBreak up the platoon. The troops stay selected.', () => g.disband(p))
    if (us.some((u) => u.kind !== 'king')) { const sure = g.sure > performance.now(); A(sure ? 'Sure?' : 'Dismiss', I.cancel, 'K', 'Dismiss   [K]\n' + (sure ? 'Click (or K) again to dismiss the selected troops. They are gone for good: no refund.' : 'Send the selected troops away (one that is stuck, say). Asks first. No refund (Jonathan too: buy him again). King David stays.'), () => g.dismiss(), sure, {}, '.danger') }
    if (one && playable(one)) A('Control', I.crown, 'Enter', 'Take control   [Enter]\n' + (one.kind === 'lion' ? 'V for first person. Space to fly, Shift to dive, left click to pounce. Tab returns to the overview.' : 'Play this one yourself (or double-click it). Tab: the overview again.'), () => g.play(one))
    if (!foot.length) A('Stop', I.stop, 'S', 'Stop   [S]\nStand still.', () => g.stop())
    return acts
  }
  /** the ships' own number, by the same list */
  number() { return this.act('Number', I.flag, '', 'Number these ships   [Shift + 1-6]\nThen the number alone selects them.', () => {}, this.lit('assign', 0), { 'data-list': 'assign0', onclick: () => this.open('assign') }) }
  foeKey(u: Unit) { return `f${u.id}` }
  /** a foe that was clicked with nobody to send */
  foe(u: Unit, live: (() => void)[]): HTMLElement[] {
    const t = h('div.hpn'), i = h('i'); live.push(() => { const q = u.hp / u.r.hp; set(t, `${Math.ceil(u.hp)} / ${u.r.hp}`); i.style.width = `${q * 100}%`; i.style.background = 'var(--red)' })
    return [h('div.who', null, portrait(u.r.portrait, 64), h('div', null, h('h3', { style: 'color:#ff8c73' }, `Enemy ${u.r.name}`), h('div.sub', null, 'Enemy troops: right-click to attack'), t, h('div.bar', null, i)))]
  }

  // ---------------------------------------------------------------- the platoons
  platoons(box: HTMLElement) {
    const g = this.g, w = g.world, P = w.platoons, us: Unit[][] = [[], [], [], [], [], [], []], ss: number[] = [0, 0, 0, 0, 0, 0, 0], chosen = new Set(g.sel)
    for (const u of w.units) if (u.team === g.team && !u.dead && u.platoon > 0 && u.platoon <= 6) us[u.platoon].push(u)
    for (const s of g.myShips) { const n = g.fleets.get(s.id) ?? 0; if (n) ss[n]++ }
    const all = (n: number) => (us[n].length ? us[n].every((u) => chosen.has(u)) : ss[n] > 0 && g.ships.length === ss[n] && g.ships.every((s) => g.fleets.get(s.id) === n))
    const key = `${this.wide}${P.flag[g.team]}` + six.map((n) => { const l = us[n], Q = P.of[g.team][n]; return l.length ? `${l.map((u) => u.kind[0] + u.kind[1]).join('')}${Q.leader}${Q.shape}${Q.stance}${all(n)}${this.lit('stance', n)}${this.lit('form', n)}` : ss[n] ? `s${ss[n]}${all(n)}` : '' }).join('|')
    if (key !== this.rowKey) { this.rowKey = key; this.rows = []; box.classList.toggle('open', this.wide); box.replaceChildren(...(this.wide ? this.table(us, ss, all) : this.strip(us, ss, all))) }
    for (const f of this.rows) f()
  }
  private go(n: number, e: MouseEvent) { const g = this.g; if (e.altKey && g.sel.length && g.platoonOf(g.sel) !== n) g.guardPlatoon(n); else g.group(n, false, e.shiftKey) }
  private wound(n: number, us: Unit[], bar: HTMLElement, box: HTMLElement, says: (pct: number, war: boolean) => string) {
    const g = this.g
    // (a platoon's health: the mean of its members'; ships': of their hulls)
    this.rows.push(() => { let q = 0, k = 0, f = false; if (us.length) for (const u of us) { q += u.hp / u.r.hp; k++; f ||= this.fights(u) } else for (const s of g.myShips) if (g.fleets.get(s.id) === n) { q += s.hp / s.plan.hp; k++ } q = k ? q / k : 0; bar.style.width = `${q * 100}%`; bar.style.background = health(q); box.classList.toggle('war', f); const t = says(Math.round(q * 100), f); if (box.title !== t && box.dataset.tip !== t) box.title = t })
  }
  private strip(us: Unit[][], ss: number[], all: (n: number) => boolean): HTMLElement[] {
    const cells = six.filter((n) => us[n].length || ss[n]).map((n) => {
      const i = h('i'), l = us[n], e = h('button.num' + (all(n) ? '.on' : ''), { style: `--gc:${GROUPS[n]}`, onclick: (ev: MouseEvent) => this.go(n, ev) }, String(n), h('span.bar', null, i))
      this.wound(n, l, i, e, (q, war) => `${l.length ? `Platoon ${n}  ·  ${this.named(l)}\n${l.length} troops` : `Ships ${n}\n${ss[n]} ${ss[n] === 1 ? 'ship' : 'ships'}`}  ·  ${q}% health${war ? '  ·  fighting' : ''}\nClick or press ${n} to select. Shift-click to add.${l.length ? ' Alt-click: the selection guards it.' : ''}`); return e
    })
    return [...(cells.length ? cells : [icon(I.pop, 18)]), h('button.chev', { title: `Platoons  ·  ${cells.length} of 6\nClick: the platoons' panel (formation, stance, recruits, disband).\nShift + 1-6 forms a platoon of the selection.`, onclick: () => this.unfold(true) }, icon(I.up, 18))]
  }
  private unfold(on: boolean) { this.wide = on; keep('sr-platoons', on); this.close(); this.g.sound.play('click', 0.4) }
  private table(us: Unit[][], ss: number[], all: (n: number) => boolean): HTMLElement[] {
    const g = this.g, P = g.world.platoons, formed = six.filter((n) => us[n].length || ss[n])
    const small = (e: HTMLElement, title: string, run: (ev: MouseEvent) => void, on: boolean, more: Record<string, unknown> = {}) => h('button.sm' + (on ? '.on' : ''), { title, onclick: (ev: MouseEvent) => { ev.stopPropagation(); run(ev) }, ...more }, e)
    const row = (n: number) => {
      const l = us[n], bar = h('i')
      if (!l.length) { const s = g.myShips.find((q) => g.fleets.get(q.id) === n)!, e = h('div.prow' + (all(n) ? '.on' : ''), { style: `--gc:${GROUPS[n]}`, onclick: (ev: MouseEvent) => this.go(n, ev) }, h('b.no', null, String(n)), h('span.face', null, portrait(s.plan.portrait, 32)), h('div.txt', null, h('b', null, 'Ships'), h('div', null, String(ss[n])), h('div.bar', null, bar))); this.wound(n, l, bar, e, (q) => `Ships ${n}\n${ss[n]} ${ss[n] === 1 ? 'ship' : 'ships'}  ·  ${q}% health\nClick or press ${n} to select. Shift-click to add.`); return e }
      const Q = P.of[g.team][n], lead = P.leader(g.team, n), flag = P.flag[g.team] === n, full = flag && l.length >= FULL, same = l.every((u) => u.kind === l[0].kind), king = l.some((u) => u.kind === 'king')
      let sw = 0, ar = 0, he = 0, ot = 0; for (const u of l) if (u.r.hero) he++; else if (u.kind === 'swordsman') sw++; else if (u.r.ranged && !u.r.siege && u.kind !== 'spy') ar++; else ot++
      const tally = (ic: number, k: number) => (k ? h('span', null, icon(ic, 14), String(k)) : null), dim = icon(I.flag, 20); dim.style.opacity = flag ? '1' : '.4'
      const e = h('div.prow' + (all(n) ? '.on' : ''), { style: `--gc:${GROUPS[n]}`, onclick: (ev: MouseEvent) => this.go(n, ev) },
        h('b.no', null, String(n)), h('span.face', null, king ? portrait(TROOPS.king.portrait, 32) : same ? portrait(l[0].r.portrait, 32) : icon(I.pop, 30), lead ? h('span.crw', null, icon(I.crown, 16)) : null),
        h('div.txt', null, h('b', null, this.named(l)), h('div', null, tally(I.shield, sw), tally(I.bow, ar), tally(I.crown, he), tally(I.pop, ot), h('span.sw', null, icon(I.swords, 14))), h('div.bar', null, bar)),
        small(this.shapeIcon(Q.shape, 20), `Formation: ${SHAPES[Q.shape]}\nClick: the list of shapes, to pick one; the platoon forms up in it now. Right click (or F with it selected): the next.\nSmart: King David / Jonathan lead at the front, swordsmen, then archers, the Spy on the flanks.`, () => {}, this.lit('form', n), this.more('form', n, () => g.formation(((Q.shape + 1) % 6) as Shape, n))),
        small(icon(I[Q.stance], 20), `Stance: ${STANCE[Q.stance][0]}\nClick to choose a stance or retreat. Right click (or G with it selected): the next.`, () => {}, this.lit('stance', n), this.more('stance', n, () => g.stance(undefined, n))),
        small(dim, `${flag ? `Recruits join here${full ? ' (full)' : ''}` : 'Recruits do not join'}\nNew troops from your barracks and ranges join this platoon and march to it.\nOne platoon at a time; up to ${FULL} troops (then they wait in the yard).\nA building's own Joins choice comes first. Click again to clear.`, () => g.recruitsTo(n), flag),
        small(icon(I.disband, 20), 'Disband\nBreak up the platoon (the troops stay).\nA platoon whose troops all fall disbands itself.', () => g.disband(n), false))
      this.wound(n, l, bar, e, (q) => `${this.named(l)}\n${l.length} troops  ·  ${q}% health  ·  ${SHAPES[Q.shape]}  ·  ${STANCE[Q.stance][0]}\n${lead ? `Led by ${g.hero && g.led.unit === lead ? 'you' : lead.r.hero ? lead.r.name : a(lead.r.name)}: the formation forms up on it` : 'No leader: take control of a member, or have the others follow one (right-click it)'}\nClick or press ${n} to select. Shift-click to add. Alt-click: the selection guards it.`); return e
    }
    return [h('button.ptop', { title: 'Fold this panel away', onclick: () => this.unfold(false) }, h('b', null, 'PLATOONS'), h('span', null, `${formed.length} / 6`), icon(I.down, 18)), ...formed.map(row), formed.length < 6 ? h('div.pend', null, formed.length ? 'Shift + 1-6: one more of the selection' : 'Shift + 1-6: a platoon of the selection') : h('span')]
  }

  /** the list goes with its button, every turn of the panels */
  update() { if (this.on) this.lists() }
}
