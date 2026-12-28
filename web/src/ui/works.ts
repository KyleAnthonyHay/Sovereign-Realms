// The panels of the building side of a battle, after VLHUDBuild.cpp, VLHUDGame.cpp and VLTemplePrayer.cpp: what a card of the
// build menu is for, the buttons over free plans, the card of a raised Temple, the altar's card, the veil's warning, and whose side is in hand.
import * as THREE from 'three'
import { BUILDINGS, RULES, SINGLE, TROOPS, farmLimit, type BuildingKind, type UnitKind } from '../core/rules.ts'
import type { Game } from '../game.ts'
import type { Plan } from '../sites.ts'
import { siteRate } from '../signs.ts'
import { MOUNT } from '../sim/mounts.ts'
import { STONE } from '../sim/stones.ts'
import type { Building } from '../sim/world.ts'
import { autoText } from '../sim/works.ts'
import { I, asset, clock, h, icon, portrait, set } from './dom.ts'

const show = (e: HTMLElement, on: boolean) => { if (e.hidden === on) e.hidden = !on }
const num = (n: number) => n.toLocaleString('en-US')
const BLURB: Partial<Record<BuildingKind, string>> = {
  farm: 'Grows food for troops and houses them.', treasury: 'Holds gold on top of the Temple\'s stores.', granary: 'Holds food on top of the Temple\'s stores, so no harvest is lost.',
  church: 'A sanctuary for the town. Troop research and healing are not yet available.', barracks: 'Trains swordsmen. They wait in its yard.', range: 'Trains archers. They wait in its yard.',
  stable: 'Trains riding horses for wheat. Each horse uses one troop space.', workshop: 'Builds catapults: slow, fragile siege engines that break walls from afar.', tower: 'Shoots at foes in reach; archers can man its lookout.',
  cattower: 'Its catapult throws burning shot at foes far off: a blast that hurts all who stand in it.',
}
const money = (g: number, f: number) => [g ? `${g} gold` : '', f ? `${f} food` : ''].filter(Boolean).join(' + ')

/** how many a realm may have; 0: as many as it likes */
export const limitOf = (g: Game, k: BuildingKind) => { const c = g.realm.castleLevel; return k === 'farm' ? farmLimit(c) : k === 'tower' ? RULES.maxTowers[c - 1] : k === 'cattower' ? RULES.maxCatTowers : SINGLE.includes(k) ? 1 : 0 }
export const countOf = (g: Game, k: BuildingKind) => { let n = 0; for (const b of g.world.buildings) if (b.team === g.team && b.kind === k && g.world.counts(b)) n++; return n }
/** why its card is locked; being short of gold locks nothing: it can be planned for free */
export function lockOf(g: Game, k: BuildingKind): string | null {
  const need = BUILDINGS[k].needsCastle, max = limitOf(g, k)
  if (need && g.realm.castleLevel < need) return k === 'stable' ? 'Requires Temple level 3, like Jonathan' : `Needs the Temple at level ${need}`
  if (!max || countOf(g, k) < max) return null
  return SINGLE.includes(k) ? `Only one ${BUILDINGS[k].name} per kingdom` : k === 'cattower' ? 'Two Catapult Towers at most' : k === 'farm' ? 'No more Farms at this Temple level' : 'No more Watch Towers at this Temple level'
}
/** the card over the build menu while the pointer is on one of its buildings */
export function describe(g: Game, k: BuildingKind): HTMLElement[] {
  const r = BUILDINGS[k], L = r.levels[0], have = countOf(g, k), max = limitOf(g, k), why = lockOf(g, k), out: string[] = [], C = TROOPS.catapult
  if (k === 'farm') out.push(`+${L.yield} food every ${RULES.payout} s, houses ${L.housing}; upgrade it for more.`, `Farms raised: ${have} of ${max} (each Temple level allows 1 more).`)
  if (k === 'barracks' || k === 'range') { const t = TROOPS[k === 'barracks' ? 'swordsman' : 'archer']; out.push(k === 'range' ? 'Unlocks Longbowmen at level 3.' : 'Unlocks Spearmen at level 3.', `${t.name}: ${t.food} food, ${t.time} s each. With no rally point set they wait in its yard.`) }
  if (k === 'workshop') out.push(`Catapult: ${money(C.gold, C.food)}, ${C.time} s each, ${C.pop} housing. Its stone hurts everything within ${STONE.blast} m of where it lands.`, `${C.dmg} damage (x${C.vsBuilding} against buildings), reach ${C.min} to ${C.reach} m, a stone every ${C.every} s; ${C.hp} health, slow.`)
  if (k === 'cattower') out.push(`Its crew throws burning boulders by itself: ${L.dmg} damage to every foe within ${STONE.towerBlast} m of where one lands (full within ${STONE.towerCore} m).`, `Reach ${RULES.catMin} to ${L.range} m, a shot every ${L.every} s; it picks where the most foes stand, ships and buildings. Raised: ${have} of ${max}.`)
  if (k === 'tower') out.push(`${L.dmg} damage every ${L.every} s, reach ${Math.round(L.range!)} m; 1 archer of its own on the lookout (free; +1 a level).`, `Towers raised: ${have} of ${max} (Temple levels allow ${RULES.maxTowers.join(', ')}).`)
  if (k === 'granary' || k === 'treasury') out.push(`Holds ${L.storage} ${k === 'granary' ? 'food' : 'gold'} on top of the Temple's stores (${r.levels[1].storage} / ${r.levels[2].storage} at levels 2 / 3, with the Temple at level ${r.levels[1].castle} / ${r.levels[2].castle}).`)
  out.push(`Cost ${money(L.gold, L.food)}  ·  ${L.time} s with one Builder, half with two (or by itself within ${RULES.zone} m of the Temple)  ·  ${num(L.hp)} health`)
  out.push(k === 'stable' ? 'One per kingdom. Requires Temple level 3, like Jonathan.' : k === 'workshop' ? 'Rule: a Temple of level 4; level, dry, open ground. Trees in the way are cleared.' : k === 'cattower' ? 'Rule: a Temple of level 4, where catapults are made; level, dry, open ground. Trees in the way are cleared.' : 'Rule: level, dry, open ground. Trees in the way are cleared.')
  if (!why) out.push(g.realm.gold >= L.gold ? 'Ctrl+click on the ground to plan without spending.' : 'Place a free blueprint now. Pay when you build.')
  return [h('div.dn', null, portrait(r.portrait, 24), h('b.gold', null, r.name), h('span.cost', null, icon(I.coin, 18), String(L.gold))), h('p', null, BLURB[k] ?? r.about), ...out.map((t) => h('small', null, t)), ...(why ? [h('small.no', null, `${why}.`)] : [])]
}

/** the tabs on the top edge of a building that trains: one line of production that never stops */
export function autoTabs(g: Game, b: Building): HTMLElement | null {
  if (!b.done) return null
  const two = b.kind === 'castle' || ((b.kind === 'barracks' || b.kind === 'range') && b.level >= 3)
  const all: UnitKind[] = b.kind === 'castle' ? ['spy', 'builder'] : (BUILDINGS[b.kind].trains ?? []).slice(0, two ? 2 : 1)
  if (!all.length) return null
  return h('div.autos', null, ...all.map((k) => h('button' + (b.auto === k ? '.on' : ''), { title: [`Auto-train ${TROOPS[k].name}`, ...autoText, ...(b.kind === 'castle' ? ['Choose either Spy or Builder for this Temple.'] : [])].join('\n'), onclick: () => g.auto(b, k) }, `Auto ${two ? TROOPS[k].name : 'train'}  ${b.auto === k ? 'ON' : 'OFF'}`)))
}
/** those in training: the one at work, then the rest in runs of a kind; a click takes the last of a run back */
export function queueOf(g: Game, b: Building, fill: HTMLElement): HTMLElement {
  const runs: { k: UnitKind; n: number; last: number }[] = []
  b.queue.forEach((k, i) => { const r = runs[runs.length - 1]; if (i > 1 && r.k === k) { r.n++; r.last = i } else runs.push({ k, n: 1, last: i }) })
  return h('div.queue', null, ...runs.slice(0, 9).map((r, i) => h('button', { title: `${TROOPS[r.k].name}${r.n > 1 ? ` x${r.n}` : ''}: click to cancel${r.n > 1 ? ' the last' : ''}. Its price comes back`, onclick: () => g.untrain(b, r.last) }, portrait(TROOPS[r.k].portrait, 32), r.n > 1 ? h('b', null, `x${r.n}`) : null, i === 0 ? fill : null)))
}
/** a site: how far, how long yet, and who is at it */
export function siteText(g: Game, b: Building): [string, string, boolean] {
  const r = siteRate(g, b), t = BUILDINGS[b.kind].levels[0].time, own = b.team === g.team, zone = r > Math.min(RULES.perSite, b.workers), n = b.workers, s = n === 1 ? '' : 's'
  return [`${Math.floor(b.built * 100)}%  ·  ${r ? `${clock(((1 - b.built) * t) / r)} left` : 'waiting'}`,
    n ? (zone ? `The Temple's workers and ${n} Builder${s} at its walls` : `${n} Builder${s} at its walls`) + ` (up to ${RULES.perSite}, each as fast as the first)` : zone ? `Near the Temple: its workers raise it${own ? ' (Builders speed it up)' : ''}` : own ? 'No Builder at work: select Builders and right-click it' : 'No Builder at work', !n && !zone]
}
export const turnTitle = (why: string | null) => ['Turn it a quarter turn clockwise where it stands: its gate and yard, its props and whoever waits in it turn with it.', 'Free. It must fit the new way round, as when it was placed.', ...(why ? [`${why}.`] : [])].join('\n')

/** what a raised Temple brings (AVLHUD::CastleUnlocks) */
function unlocks(from: number, to: number): [number, string, boolean][] {
  const a = BUILDINGS.castle.levels[from - 1], n = BUILDINGS.castle.levels[to - 1], out: [number, string, boolean][] = [[I.pop, `Troop ceiling ${a.ceiling} > ${n.ceiling}  ·  the Temple houses ${a.housing} > ${n.housing}`, false]]
  if (n.shots !== a.shots || n.dmg !== a.dmg) out.push([I.bow, `Archers on its walls ${a.shots} > ${n.shots}  ·  arrows ${a.dmg} > ${n.dmg}`, false])
  out.push([I.coin, `Stores hold ${num(a.storage!)} > ${num(n.storage!)} gold and food`, false], [I.castle, `Walls ${num(a.hp)} > ${num(n.hp)}`, false])
  BUILDINGS.granary.levels.forEach((L, i) => { if (L.castle && L.castle > from && L.castle <= to) out.push([46, `Granary and Treasury upgrade to level ${i + 1}`, true]) })
  return out
}

export class WorksHud {
  private g: Game
  private v = new THREE.Vector3()
  private over = h('div.plans'); private pins: { b: HTMLButtonElement; p: Plan | null; t: HTMLElement; k: string }[] = []
  private level = h('div.level.panel'); private levelAt = 0; private life = h('i')
  private pray = h('div.veil.pray'); private prayKey = ''; private prayLive: (() => void) | null = null
  private kneel = h('div.kneel'); private holy = h('div.holy', null, h('u', null, h('i', { style: `mask-image:url(${asset('sanctuary.webp')})` })), h('b', null, '(You must not enter the Holy of Holies)'))
  private frame = h('div.side1'); private tag = h('div.side2.panel', null, h('b'), h('span')); private chip: HTMLElement
  constructor(g: Game, root: HTMLElement, corner: HTMLElement) {
    this.g = g
    this.chip = h('button.devc.panel', { title: g.link.online ? 'Dev tools (F10)\nThe host can switch sides with F7 and adjust resources, builds, healing and time for both kingdoms.' : 'Dev tools (F10)\nTime of day, resources, instant builds, fog, healing, unsticking the selection (F8), and which side you control (F7).', onclick: () => { g.dev = !g.dev; g.sound.play('click', 0.4) } }, h('b', null, 'DEV'), h('kbd', null, 'F10'))
    corner.append(this.chip)
    root.prepend(this.over); root.append(this.level, this.kneel, this.holy, this.frame, this.tag, this.pray)
    for (const e of [this.level, this.kneel, this.holy, this.frame, this.tag, this.pray]) e.hidden = true
    // (the altar's card has the keys while it is up)
    const keys = (e: KeyboardEvent) => {
      if (!root.isConnected) { if (root.dataset.on) removeEventListener('keydown', keys, true); return }
      root.dataset.on = '1'
      if (!g.temple.asking || g.paused) return
      e.preventDefault(); e.stopImmediatePropagation()
      if (e.code === 'Escape') g.temple.close(); else if (e.code === 'Enter' || e.code === 'NumpadEnter') (this.pray.querySelector('button.go') as HTMLElement | null)?.click()
    }
    addEventListener('keydown', keys, true)
    // (a click off the build menu puts it away; the click itself is still the usual one)
    const off = (e: PointerEvent) => { if (!root.isConnected) { if (root.dataset.on) removeEventListener('pointerdown', off, true); return } root.dataset.on = '1'; if (e.button === 0 && g.buildOpen && !(e.target as HTMLElement).closest?.('.build, .tab')) g.buildOpen = false }
    addEventListener('pointerdown', off, true)
  }
  /** what follows the pointer while something is placed, or lies under the Builders' pointer; null: nothing to say */
  says(): [string, 'bad' | 'gold' | 'blue'] | null {
    const g = this.g, p = g.placing
    if (p) return p.on ? (p.why ? [p.why, 'bad'] : [g.sites.says(p), g.sites.planning(p) ? 'blue' : 'gold']) : null
    return g.sites.pointed && !g.hero ? [g.sites.clears(g.sites.pointed), 'gold'] : null
  }
  /** every frame: what hangs over the land */
  follow() {
    const g = this.g, on = !g.hero && !g.placing && !g.paused, all = on ? g.sites.drawn : [], u = g.set.scale || 1
    while (this.pins.length < all.length) {
      const t = h('span'), b = h('button.plan', null, t, icon(I.coin, 16)) as HTMLButtonElement, pin = { b, p: null as Plan | null, t, k: '' }
      b.onclick = () => { if (pin.p) g.sites.build(pin.p) }
      b.oncontextmenu = (e) => { e.preventDefault(); if (pin.p) g.sites.drop(pin.p) }
      this.over.append(b); this.pins.push(pin)
    }
    this.pins.forEach((q, i) => {
      const p = all[i]; q.p = p ?? null
      if (!p) { show(q.b, false); return }
      const a = g.eye.project(p.cx, p.cy, p.z + 1.8, innerWidth, innerHeight, this.v), ok = a.z < 1 && a.x > -60 && a.y > -20 && a.x < innerWidth + 60 && a.y < innerHeight + 20
      show(q.b, ok)
      if (!ok) return
      const gold = BUILDINGS[p.kind].levels[0].gold, k = `${p.kind}${g.realm.gold >= gold}`
      if (q.k !== k) { q.k = k; set(q.t, `Build ${gold}`); q.b.title = `${BUILDINGS[p.kind].name}  ·  Right-click to remove plan`; q.b.classList.toggle('no', g.realm.gold < gold) }
      q.b.style.transform = `translate(${Math.round(a.x / u - 51)}px,${Math.round(a.y / u - 15)}px)`
    })
  }
  update(now: number, dev: HTMLElement | null) {
    const g = this.g
    g.sides.tend()
    show(this.chip, g.orders.dev && (g.link.online || (g.setup.mode ?? 'normal') !== 'normal')); this.chip.classList.toggle('on', g.dev)
    this.levelCard(now); this.altar(); this.veil(now); this.side(dev)
  }
  private levelCard(now: number) {
    const r = this.g.raised, L = this.level, LIFE = 14000
    if (r && r.at !== this.levelAt) {
      this.levelAt = r.at
      L.replaceChildren(h('div.lh', null, icon(I.crown, 44), h('div', null, h('h3', null, `Temple level ${r.level}`), h('p', null, 'Your kingdom grows. Now available:'))),
        ...unlocks(r.level - 1, r.level).map(([ic, t, fresh]) => h('div.ln' + (fresh ? '.new' : ''), null, icon(ic, 24), fresh ? h('em', null, 'NEW') : null, t)),
        h('div.lf', null, h('div.bar', null, this.life), h('button.big', { onclick: () => { this.g.raised = null; this.g.sound.play('click', 0.5) } }, 'Onward')))
    }
    const age = r ? now - r.at : LIFE
    show(L, age < LIFE)
    if (age < LIFE) { L.style.opacity = String(Math.min(1, age / 250) * Math.min(1, (LIFE - age) / 800)); this.life.style.width = `${100 - (age / LIFE) * 100}%` }
  }
  /** the hint by the altar, how long he has to kneel, and the card itself */
  private altar() {
    const g = this.g, T = g.temple, M = g.world.mounts, a = M.altar[g.team], k = g.lead, kneels = g.hero && !!k?.praying && a.wait > 0 && !T.asking
    const near = !!k && g.hero && g.world.temples.byAltar(k)
    if (T.asking && !near) T.close()
    const hint = !T.asking && !kneels && T.ready ? 'hint' : kneels ? 'wait' : ''
    show(this.kneel, !!hint)
    if (hint && this.kneel.dataset.k !== hint) { this.kneel.dataset.k = hint; this.kneel.replaceChildren(...(hint === 'hint' ? [h('kbd', null, 'RMB'), 'Pray at the incense altar'] : [h('b')])) }
    if (hint === 'wait') set(this.kneel.firstElementChild!, `Praying at the altar   ${clock(Math.ceil(a.wait))}`)
    show(this.pray, T.asking)
    if (!T.asking) { this.prayKey = ''; return }
    g.keys.clear()
    const c = M.offering(g.team), R = g.realm, pay = R.gold >= c.gold && R.food >= c.food, state = g.lion ? 'done' : a.wait > 0 ? 'wait' : `ask${pay}${R.gold >= c.gold}${R.food >= c.food}${c.gold}`
    if (state !== this.prayKey) {
      this.prayKey = state; this.prayLive = null
      const btn = (t: string, f: () => void, cls = '', off = false) => h('button.big' + cls, { disabled: off, onclick: () => { g.sound.play('click', 0.6); f() } }, t), close = () => T.close()
      let body: HTMLElement[]
      if (state === 'done') body = [h('p', { style: 'margin:26px 0;font-size:19px' }, 'The Lion has joined your heroes.'), h('div.foot', null, btn('CLOSE', close, '.go'))]
      else if (state === 'wait') { const t = h('h3'), i = h('i'); this.prayLive = () => { set(t, clock(Math.ceil(a.wait))); i.style.width = `${(1 - a.wait / MOUNT.prayer) * 100}%` }; body = [h('p', null, 'Prayer in progress'), t, h('div.bar', null, i), h('div.foot', null, btn('CLOSE', close, '.go'))] } else body = [h('p', null, `Pray for the Lion to join your heroes in ${MOUNT.prayer / 60} minutes.`),
        h('div.offer', null, h('b' + (R.gold < c.gold ? '.no' : ''), null, icon(I.coin, 28), `${num(c.gold)} gold`), h('b' + (R.food < c.food ? '.no' : ''), null, icon(I.food, 28), `${num(c.food)} wheat`)),
        h('small' + (pay ? '' : '.no'), null, pay ? 'This hero must stay at the altar until prayer ends.' : 'Gather the full offering to begin.'),
        h('div.foot', null, btn('CANCEL', close), btn('PRAY', () => T.pray(), pay ? '.go' : '', !pay))]
      this.pray.replaceChildren(h('div.sheet.panel', null, h('small.over', null, 'TEMPLE  /  INCENSE ALTAR'), h('h2', null, 'Lion of Judah'), h('hr'), ...body))
    }
    this.prayLive?.()
  }
  private veil(now: number) {
    const t = (now - this.g.temple.warnedAt) / 1000, on = t >= 0 && t < 3.8, s = (x: number) => { x = Math.max(0, Math.min(1, x)); return x * x * (3 - 2 * x) }
    show(this.holy, on); this.holy.parentElement!.classList.toggle('barred', on); if (on) this.holy.style.opacity = String(s(t / 0.35) * (1 - s(t - 2.8)))
  }
  private side(dev: HTMLElement | null) {
    const g = this.g, S = g.sides, on = S.control !== 0
    show(this.frame, on); show(this.tag, on)
    if (!on) return
    const both = S.control === 2, home = g.team === S.home
    this.frame.classList.toggle('both', both); this.tag.classList.toggle('both', both)
    set(this.tag.firstElementChild!, both ? 'CONTROLLING: BOTH SIDES' : `CONTROLLING: ${g.link.online ? 'VISITOR' : 'ENEMY'}`)
    set(this.tag.lastElementChild!, g.link.online ? `Acting for ${home ? 'host' : 'visitor'}  /  F7` : `${both ? (home ? 'showing yours  ·  ' : 'showing the enemy\'s  ·  ') : ''}enemy AI ${S.held ? 'held' : 'running'}  ·  F7`)
    this.tag.style.top = `${dev && !dev.hidden ? dev.offsetTop + dev.offsetHeight + 8 : 60}px`
  }
}
