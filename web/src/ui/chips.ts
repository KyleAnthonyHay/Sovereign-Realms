// The bar at the top and the three lists that hang from it, after VLHUD.cpp (DrawTopBar) and VLHUDBuild.cpp (DrawHeroChips),
// VLHUDGame.cpp (the lists of Heroes, Builders and the Spy). Values are written in place; a list is built again when it changes.
import type { Game } from '../game.ts'
import { DIFFICULTY, RULES, TROOPS, type UnitKind } from '../core/rules.ts'
import type { Unit } from '../sim/world.ts'
import { CYCLE, DAY } from '../render/day.ts'
import { MOUNT } from '../sim/mounts.ts'
import { playable } from '../sim/hands.ts'
import { I, clock, h, icon, portrait, set } from './dom.ts'

export const num = (n: number) => Math.floor(n).toLocaleString('en-US')
type Which = 'heroes' | 'builder' | 'spy'
const show = (e: HTMLElement, on: boolean) => { if (e.hidden === on) e.hidden = !on }
const tint = (f: number) => (f > 0.55 ? '' : f > 0.28 ? 'var(--gold)' : 'var(--red)')
const card = (e: HTMLElement, t: string) => { if (e.title !== t && e.dataset.tip !== t) e.title = t }

/** the hour the sky shows, as a clock: sunrise at six */
export function hour(t: number) { const m = Math.floor(((t < DAY ? t / DAY : 1 + (t - DAY) / (CYCLE - DAY)) * 720 + 360) % 1440); return `${Math.floor(m / 60)}:${String(m % 60).padStart(2, '0')}` }

/** what one of his own is at, in a few words (AVLHUD::UnitDoing) */
export function doing(g: Game, u: Unit): string {
  const w = g.world, C = w.command, o = u.order, name = (id: number) => { const b = w.building(id), v = w.unit(id), s = w.ship(id); return b ? `the ${b.name}` : v ? (v.r.hero ? v.r.name : `the ${v.r.name}`) : s ? `the ${s.name}` : '' }
  if (g.hero && g.led.unit === u) return 'Played by you'
  if (u.kind === 'builder') {
    const more = u.queue.length ? `  ·  +${u.queue.length} queued` : ''
    if (o.t === 'build') {
      const b = w.building(o.id), at = u.working
      if (!b) return 'Idle' + more
      const mine = b.kind === 'mine'
      return (b.done ? (at ? `Repairing the ${b.name}` : `Walking to repair the ${b.name}`) : at ? `${mine ? 'Claiming' : 'Building'} the ${b.name} (${Math.floor(b.built * 100)}%)` : `Walking to ${mine ? 'claim' : 'build'} the ${b.name}`) + more
    }
    if (o.t === 'fell') return (u.working ? (o.i < 0 ? 'Clearing a rock' : 'Felling a tree') : o.i < 0 ? 'Walking to clear a rock' : 'Walking to fell a tree') + more
    return (u.rider ? 'Aboard' : o.t === 'idle' ? 'Idle' : 'Walking') + more
  }
  if (u.aimAt) return 'Attack ground'
  if (u.swing >= 0 || (u.target && w.time - u.foughtAt < 0.5)) return 'Fighting'
  if (u.rider) return 'Aboard'
  const r = C.patrolOf(u), d = C.guardOf(u), f = C.following(u)
  if (r) return `Patrolling (${r.pts.length} points)`
  if (d) return d.n ? `Guarding platoon ${d.n}` : `Guarding ${name(d.ward)}`
  if (C.roaming(u)) return 'Roaming'
  if (f) return `Following ${name(f)}`
  if (o.t === 'attack') return `Attacking ${name(o.id)}`
  if (o.t === 'dummy') return 'At the practice dummy'
  return o.t === 'amove' ? 'Attack-move' : o.t === 'idle' ? 'Idle' : 'Walking'
}

export class TopBar {
  private g: Game
  readonly bar = h('div.top.panel')
  /** what a list shows; it hangs under its chip */
  readonly list = h('div.toplist.panel')
  private e: Record<string, HTMLElement> = {}; private open: Which | null = null
  private keys = { list: '', face: '' }; private live: (() => void)[] = []
  private last: Record<Which, number> = { heroes: 0, builder: 0, spy: 0 }; private rowAt = { id: 0, t: 0 }
  private flashed = { gold: 0, food: 0, pop: 0 }; private paid = { gold: 0, food: 0 }
  constructor(g: Game) {
    this.g = g; const e = this.e
    const cell = (k: string, ic: HTMLElement, name: string) => { e[k] = h('b'); e[k + 's'] = h('small'); e[k + 'i'] = ic; return (e[k + 'c'] = h('div.c.' + k, null, ic, h('div.v', { 'aria-label': name }, e[k], e[k + 's']))) }
    const chip = (k: Which, ic: HTMLElement, face?: HTMLElement) => { e[k] = h('b'); e[k + 's'] = h('small'); return (e[k + 'c'] = h('button.c.chip.' + k, { onclick: () => this.click(k) }, h('span.ci', null, ic, face), e[k], e[k + 's'])) }
    e.jon = h('span.jon')
    this.bar.append(cell('gold', icon(I.coin, 32), 'Gold'), cell('food', icon(I.food, 32), 'Food'), cell('pop', icon(I.pop, 32), 'Population'), chip('heroes', portrait(TROOPS.king.portrait, 30), e.jon), chip('builder', icon(I.builder, 30)), chip('spy', icon(I.spy, 30)),
      (e.timec = h('div.c.time', null, (e.sky = h('i.sky')), (e.time = h('b')))),
      (e.foe = h('div.c.foe', { title: `The enemy\nDifficulty: ${DIFFICULTY[g.world.difficulty]}.\nAttacking: an attack or a raid is on its way.` }, icon(I.flag, 30), h('b', null, 'Enemy attacking!'))))
    this.list.hidden = true
    // (a click elsewhere puts the list away)
    const off = (ev: PointerEvent) => { if (!this.bar.isConnected) { if (this.bar.dataset.on) removeEventListener('pointerdown', off, true); return } this.bar.dataset.on = '1'; if (this.open && !(ev.target as HTMLElement).closest?.('.toplist, .chip')) this.open = null }
    addEventListener('pointerdown', off, true)
  }
  /** Escape puts an open list away */
  close() { if (!this.open) return false; this.open = null; return true }
  private click(k: Which) {
    const g = this.g, now = performance.now(), twice = now - this.last[k] < 350; this.last[k] = now
    g.sound.play('click', 0.4)
    // (twice on Builders or the Spy: the chosen one of them is played, else the first)
    if (twice && k !== 'heroes') { const all = g.mine.filter((u) => u.kind === k), u = g.sel.find((q) => q.kind === k) ?? all[0]; if (u) { this.open = null; if (playable(u)) g.play(u); else { g.choose([u]); g.lookAt([u]) } } return }
    this.open = this.open === k ? null : k
  }
  /** a word was said against it: the store it is short of shakes, red (AVLHUD::FlashGold) */
  private shake(c: HTMLElement, v: HTMLElement) {
    c.animate(Array.from({ length: 9 }, (_, i) => ({ transform: `translateX(${(Math.sin(62 * i * 0.056) * 5 * (1 - i / 8)).toFixed(1)}px)` })), 450)
    v.animate([{ color: '#ff5a40' }, { color: '#ff5a40', offset: 0.6 }, {}], 900)
  }
  private pulse(i: HTMLElement) { i.animate([{ transform: 'scale(1.13)', filter: 'brightness(1.45)' }, { transform: 'none', filter: 'none' }], 380) }

  update() {
    const g = this.g, R = g.realm, e = this.e, w = g.world, F = g.flash, P = g.paid
    set(e.gold, num(R.gold)); set(e.golds, `/ ${num(R.goldCap)}   +${num(R.income)}/min`); set(e.food, num(R.food)); set(e.foods, `/ ${num(R.foodCap)}   +${num(R.foodIncome)}/min`)
    e.goldc.classList.toggle('full', R.gold >= R.goldCap - 0.5); e.foodc.classList.toggle('full', R.food >= R.foodCap - 0.5)
    set(e.pop, `${R.pop} / ${R.popCap}`); e.popc.classList.toggle('full', R.pop >= R.popCap); set(e.pops, R.pop >= R.popCap ? (R.housing < R.ceiling ? 'build a Farm' : 'raise the Temple') : 'troops')
    for (const k of ['gold', 'food', 'pop'] as const) if (F[k] !== this.flashed[k]) { this.flashed[k] = F[k]; this.shake(e[k + 'c'], e[k]) }
    for (const k of ['gold', 'food'] as const) if (P[k] !== this.paid[k]) { this.paid[k] = P[k]; this.pulse(e[k + 'i']) }
    let q = 0; for (const b of w.buildings) if (b.team === g.team) for (const k of b.queue) q += TROOPS[k].pop
    card(e.goldc, `Gold\nPays for raising buildings a level. Dug by Gold Mines.\nYour stores hold ${num(R.goldCap)}; income beyond that is lost.\nRaise the Temple (or a Treasury) to hold more.`)
    card(e.foodc, `Food\nPays for troops. Grown by Farms.\nYour stores hold ${num(R.foodCap)}; income beyond that is lost.\nRaise the Temple (or a Granary) to hold more.`)
    card(e.popc, `Population\n${R.pop - q} in the field, ${q} in training, ${Math.max(0, R.popCap - R.pop)} free.\nA troop takes its place when you pay for it.\nFarms and the Temple house troops.`)
    const t = g.view.day.time, night = t >= DAY
    set(e.time, hour(t)); e.sky.classList.toggle('moon', night)
    card(e.timec, `Time\nThe match has run ${clock(w.played)}.\nA day is 20 minutes: 10 of daylight, 10 of night.`)
    // (told only while an attack or a raid is out; against a player there is no plan to tell of)
    show(e.foe, w.over < 0 && !g.link.online && g.ais.some((a) => a.team !== g.team && a.attacking))
    this.chips(); this.lists()
  }
  private jon(): 'none' | 'locked' | 'buy' | 'up' | 'down' | 'training' {
    const g = this.g, R = g.realm
    if (!g.world.heroes[g.team]) return 'none'
    if (g.mine.some((u) => u.kind === 'jonathan')) return 'up'
    if (R.jonathanAt > 0) return 'down'
    if (R.castle?.queue.includes('jonathan')) return 'training'
    return R.castleLevel >= TROOPS.jonathan.needs!.level ? 'buy' : 'locked'
  }
  private chips() {
    const g = this.g, R = g.realm, e = this.e, w = g.world
    let builders = 0, spies = 0, j: Unit | null = null, king: Unit | null = null, lion = 0
    for (const u of w.units) { if (u.dead || u.team !== g.team) continue; if (u.kind === 'builder') builders++; else if (u.kind === 'spy') spies++; else if (u.kind === 'jonathan') j = u; else if (u.kind === 'king') king = u; else if (u.kind === 'lion') lion++ }
    const jon = this.jon(), hasKing = w.heroes[g.team], A = w.mounts.altar[g.team], k = king as Unit | null, jo = j as Unit | null, bad = !!k && k.hp / k.r.hp < 0.34, down = hasKing && !k
    show(e.heroesc, hasKing || !!jo)
    const owned = (hasKing ? 1 : 0) + (jon === 'up' || jon === 'down' ? 1 : 0) + (lion || A.deaths ? 1 : 0), here = (k ? 1 : 0) + (jo ? 1 : 0) + lion
    set(e.heroes, down ? (R.castle ? clock(Math.max(0, Math.ceil(R.kingAt - w.time))) : 'fallen') : `${here}/${owned}`); e.heroesc.classList.toggle('red', bad || down); set(e.heroess, '')
    if (jon !== this.keys.face) { this.keys.face = jon; e.jon.className = `jon ${jon}`; e.jon.replaceChildren(...(jon === 'none' ? [] : [portrait(TROOPS.jonathan.portrait, 18)])) }
    card(e.heroesc, `Heroes\n${k ? `King David: ${Math.ceil(k.hp)} / ${k.r.hp} health.` : R.castle ? `King David has fallen: he rises again at the Temple in ${clock(Math.max(0, R.kingAt - w.time))}.` : 'Fallen, and his Temple with him.'}${jon === 'up' ? `\nJonathan: ${Math.ceil(jo!.hp)} / ${jo!.r.hp} health.` : jon === 'down' ? `\nJonathan: fallen, back at the Temple in ${clock(Math.max(0, R.jonathanAt - w.time))}.` : jon === 'locked' ? `\nJonathan, the archer prince: locked (unlocks at Temple level ${TROOPS.jonathan.needs!.level}).` : jon === 'buy' ? `\nJonathan, the archer prince: unlocked. Buy him in the list: ${num(TROOPS.jonathan.gold)} gold + ${num(TROOPS.jonathan.food)} food, at the Temple at once.` : ''}\nClick: the list of your heroes (click one to go to him, twice to play him). Tab plays the King, J the other.`)
    const max = RULES.maxBuilders[R.castleLevel - 1], bq = R.castle?.queue.filter((x) => x === 'builder').length ?? 0, sq = R.castle?.queue.includes('spy') ?? false, wait = R.spyAt - w.time
    set(e.builder, `${builders}/${max}`); set(e.builders, bq ? `+${bq}` : ''); e.builderc.classList.toggle('dim', !builders); e.builderc.classList.toggle('full', builders >= max)
    let idle = 0; for (const u of w.units) if (!u.dead && u.team === g.team && u.kind === 'builder' && u.order.t === 'idle' && !u.queue.length) idle++
    card(e.builderc, `Builders\nBuilders / most you may have (${max}; raising the Temple allows more). ${builders - idle} at work${bq ? `, ${bq} in training` : ''}.\nBuilders raise buildings away from the Temple (B; near it they rise by themselves) and repair them (X).\nTrained at the Temple: ${TROOPS.builder.gold} gold + ${TROOPS.builder.food} food. They take no housing.\nClick: the list of them and what each is doing (click one to go to it). Twice: play one. The . key finds an idle one.`)
    const locked = R.castleLevel < TROOPS.spy.needs!.level
    set(e.spy, `${spies}/1`); set(e.spys, sq ? '+1' : !spies && !locked && wait > 0 ? clock(Math.ceil(wait)) : ''); e.spyc.classList.toggle('dim', !spies); e.spyc.classList.toggle('lock', locked)
    card(e.spyc, `Spy\n${locked ? `Locked: raise the Temple to level ${TROOPS.spy.needs!.level} to train one.` : `${spies ? 'Your Spy is in the field. Click: its row (what it is doing; click it to go to it). Twice: play it.' : sq ? 'Your Spy is in training.' : 'No Spy in the field.'}${wait > 0 ? `\nThe next can be trained in ${clock(Math.ceil(wait))}.` : ''}`}\nTrained at the Temple: one at a time. Fast, sees far, hard to notice.`)
    for (const c of ['heroes', 'builder', 'spy'] as const) e[c + 'c'].classList.toggle('on', this.open === c)
  }

  // ---------------------------------------------------------------- the lists
  /** a click on a row: chosen and gone to; the second within a third of a second plays */
  private row(u: Unit) {
    const g = this.g, now = performance.now(), twice = this.rowAt.id === u.id && now - this.rowAt.t < 350
    this.rowAt = { id: u.id, t: now }; g.sound.play('click', 0.4)
    if (twice && playable(u)) { this.open = null; g.play(u); return }
    if (u.rider) { const s = g.world.ship(u.rider.ship); if (s) { g.chooseShips([s]); g.eye.go(s.x, s.y) } return }
    g.choose([u]); g.lookAt([u])
  }
  private lists() {
    const g = this.g, k = this.open
    show(this.list, !!k && !g.hero)
    if (!k || g.hero) { if (this.keys.list) { this.keys.list = ''; g.marked = null } return }
    const at = this.e[k + 'c'], u = g.set.scale || 1, r = at.getBoundingClientRect(), W = this.list.offsetWidth
    this.list.style.left = `${Math.round(Math.max(8, Math.min(innerWidth / u - W - 8, (r.left + r.width / 2) / u - W / 2)))}px`
    const us = g.mine.filter((q) => (k === 'heroes' ? q.r.hero : q.kind === k)), chosen = new Set(g.sel), R = g.realm, A = g.world.mounts.altar[g.team], J = TROOPS.jonathan, c = g.world.mounts.offering(g.team)
    const key = k + us.map((q) => q.id + (chosen.has(q) ? '*' : '')).join() + (k === 'heroes' ? `${this.jon()}${R.gold >= J.gold}${R.food >= J.food}${!!g.lion}${A.wait > 0}${A.deaths}${R.castleLevel >= 3}${c.gold}` : `${R.castleLevel >= 3}`)
    if (key !== this.keys.list) { this.keys.list = key; this.live = []; this.list.className = `toplist panel ${k}`; this.list.replaceChildren(...(k === 'heroes' ? this.heroes(us) : this.men(k, us))) }
    for (const f of this.live) f()
  }
  private head(t: string, s: string) { return h('div.ph', null, h('b', null, t), h('span', null, s)) }
  private line(u: Unit, px: number, state: (e: HTMLElement) => void) {
    const g = this.g, n = h('span.nn'), i = h('i'), s = h('small')
    this.live.push(() => { const f = Math.max(0, u.hp / u.r.hp); set(n, `${Math.ceil(Math.max(0, u.hp))} / ${u.r.hp}`); i.style.width = `${f * 100}%`; i.style.background = tint(f); state(s) })
    return h('button.tr' + (g.sel.includes(u) ? '.on' : ''), { onclick: () => this.row(u), onpointerenter: () => { this.g.marked = u }, onpointerleave: () => { if (this.g.marked === u) this.g.marked = null } }, portrait(u.r.portrait, px), h('div.tx', null, h('b', null, u.r.name), s), h('div.hp', null, n, h('div.bar', null, i)))
  }
  private men(k: 'builder' | 'spy', us: Unit[]): HTMLElement[] {
    const g = this.g, out = [this.head(k === 'spy' ? 'SPY' : 'BUILDERS', `click: go to and select${k === 'spy' ? '  ·  twice: play' : ''}`)]
    for (const u of us) out.push(this.line(u, 34, (s) => { const t = doing(g, u); set(s, t); s.style.color = /^Idle/.test(t) ? '#f0a03c' : t === 'Fighting' ? 'var(--red)' : '' }))
    if (!us.length) out.push(h('div.none', null, k === 'builder' ? 'No Builders: train one at the Temple' : g.realm.castleLevel < 3 ? 'Locked: the Temple at level 3 trains the Spy' : 'No Spy in the field: train one at the Temple'))
    if (k === 'builder' && us.length > 1) out.push(h('button.allb', { onclick: () => { g.choose(us.filter((u) => !u.dead)); g.lookAt(g.sel); g.sound.play('click', 0.4) } }, `All ${us.length} Builders`))
    return out
  }
  private heroes(us: Unit[]): HTMLElement[] {
    const g = this.g, w = g.world, R = g.realm, out = [this.head('HEROES', 'click: go to and select  ·  twice: play')], M = w.mounts, A = M.altar[g.team]
    const state = (u: Unit) => (s: HTMLElement) => { const mine = g.hero && g.led.unit === u, pray = u.praying && A.wait > 0; set(s, pray ? `Praying at the altar for ${clock(Math.ceil(A.wait))}` : mine ? 'Played' : `Alive  ·  ${doing(g, u)}`); s.style.color = pray || mine ? 'var(--gold)' : '' }
    const down = (kind: UnitKind, at: () => number) => { const s = h('small.bad'); this.live.push(() => set(s, R.castle ? `Fallen  ·  back at the Temple in ${clock(Math.max(0, Math.ceil(at() - w.time)))}` : 'Fallen')); return h('div.tr.down', null, portrait(TROOPS[kind].portrait, 40), h('div.tx', null, h('b', null, TROOPS[kind].name), s)) }
    const king = us.find((u) => u.kind === 'king'), jo = us.find((u) => u.kind === 'jonathan'), jon = this.jon(), J = TROOPS.jonathan
    if (king) out.push(this.line(king, 40, state(king))); else if (w.heroes[g.team]) out.push(down('king', () => R.kingAt))
    if (jo) out.push(this.line(jo, 40, state(jo))); else if (jon === 'down') out.push(down('jonathan', () => R.jonathanAt)); else if (jon !== 'none') {
      const lock = jon === 'locked', what = `Jonathan\nThe archer prince: a long, fast bow, quicker on his feet than the King. Takes no housing.\nCost ${num(J.gold)} gold + ${num(J.food)} food, once. No training: he is at the Temple's door at once.\nIf he falls he comes back to the Temple by himself, free.`
      out.push(h('div.tr.offer' + (lock ? '.lock' : ''), { title: what }, portrait(J.portrait, 40), h('div.tx', null, h('b', null, 'Jonathan'), h('small', null, lock ? 'Locked  ·  Unlocks at Temple level 3' : 'Unlocked  ·  no training')),
        lock ? null : h('button.buy' + (R.gold < J.gold || R.food < J.food ? '.no' : ''), { title: what, onclick: () => { const b = R.castle; if (b) g.train(b, 'jonathan') } }, h('b', null, 'Buy'), h('span.cost' + (R.gold < J.gold ? '.no' : ''), null, icon(I.coin, 14), num(J.gold)), h('span.cost' + (R.food < J.food ? '.no' : ''), null, icon(I.food, 14), num(J.food)))))
    }
    const l = g.lion
    if (l) { const s = (e: HTMLElement) => { set(e, !playable(l) ? 'Mounted' : 'V for first person  /  Shift nearby to ride') }; out.push(this.line(l, 40, s)) } else if (A.wait > 0 || A.deaths || R.castleLevel >= 3) {
      const s = h('small'), c = M.offering(g.team)
      this.live.push(() => { set(s, A.wait > 0 ? `Prayer completes in ${clock(Math.ceil(A.wait))}` : `${A.deaths ? 'Pray again' : 'Pray'} at the Temple for ${num(c.gold)} gold and ${num(c.food)} wheat`); s.style.color = A.wait > 0 ? 'var(--gold)' : '' })
      out.push(h('button.tr.offer', { title: `Lion of Judah\nA hero prays ${MOUNT.prayer / 60} minutes at the Temple's altar of incense: the Lion joins your heroes.\nThe hero must stay at the altar until the prayer ends.`, onclick: () => { if (A.wait <= 0) g.pray() } }, portrait(TROOPS.lion.portrait, 40), h('div.tx', null, h('b', null, TROOPS.lion.name), s)))
    }
    return out
  }
}
