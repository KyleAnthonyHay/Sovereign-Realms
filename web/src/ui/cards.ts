// The words on a building's card that take more than a line: what a recruit is, costs and waits for, after DrawBuildingSelection,
// DrawBuilderButton and DrawJonathanOffer; the Temple's corners (DrawCornerRow), a foe's as well.
import { BUILDINGS, RULES, TROOPS, type UnitKind } from '../core/rules.ts'
import type { Game } from '../game.ts'
import { STONE } from '../sim/stones.ts'
import type { Building } from '../sim/world.ts'
import { health } from './bars.ts'
import { I, clock, h, icon, set } from './dom.ts'

/** the 0.22 s in which a recruit's button answers: gold where the order was taken, red where not */
export const flash = { b: 0, k: '' as UnitKind | '', at: -1e9, ok: false }
export const flashed = (b: Building, k: UnitKind, ok: boolean) => { flash.b = b.id; flash.k = k; flash.at = performance.now(); flash.ok = ok }
export const glow = (b: Building, k: UnitKind) => { const e = h('i.glow'); return { e, live: () => { const t = flash.b === b.id && flash.k === k ? (performance.now() - flash.at) / 220 : 1, o = t < 1 ? (0.45 * (1 - t)).toFixed(2) : '0'; if (e.style.opacity !== o) { e.style.opacity = o; e.style.background = flash.ok ? '#ffdb73' : '#f5564a' } } } }

export function recruitTitle(g: Game, b: Building, k: UnitKind): string {
  const w = g.world, t = TROOPS[k], R = g.realm, why = w.canTrain(b, k), housed = !why?.startsWith('Housing'), secs = Math.round(t.time / (w.level(b).speed ?? 1)), low = !!t.needs && t.needs.b === b.kind && b.level < t.needs.level, both = `${t.gold} gold + ${t.food} food`, L: string[] = []
  const cost = (more: string) => L.push(`Cost ${both}  ·  ${more}`), batch = () => L.push('Shift+click: 5 at once  ·  Ctrl / Alt+click: 10')
  if (k === 'builder') {
    const have = w.units.reduce((n, u) => n + +(!u.dead && u.team === b.team && u.kind === k), 0) + w.buildings.reduce((n, q) => n + (q.team === b.team ? q.queue.filter((x) => x === k).length : 0), 0)
    L.push('Raises buildings (away from the Temple only Builders build; near it they speed it up) and repairs them. Never picks a fight.'); cost(`trains in ${secs} s  ·  takes no housing`); L.push(`Builders: ${have} of ${RULES.maxBuilders[R.castleLevel - 1]} (raising the Temple allows more).`); if (why) L.push(`${why}.`)
  } else if (k === 'spy') {
    const lv = t.needs!.level, out = b.queue.includes('spy') ? 'Your Spy is in training.' : w.units.some((u) => u.kind === 'spy' && u.team === b.team && !u.dead) ? 'Your Spy is in the field.' : ''
    L.push('Very fast and far-sighted, hard for foes to notice. Weak in a fight.'); cost(`trains in ${secs} s  ·  ${t.pop} housing`)
    L.push(`One Spy at a time  ·  needs the Temple at level ${lv}`, `A new one can be trained every ${clock(RULES.spyCooldown)}.`)
    if (R.castleLevel < lv) L.push(`Locked: raise the Temple to level ${lv}.`); else if (out) L.push(out); else if (why) L.push(`${why}.`)
    L.push('Play it (Enter): hold the left mouse button to look through its spyglass, the right to draw its bow.')
  } else if (k === 'jonathan') {
    L.push('The archer prince: a long, fast bow, quicker on his feet than the King. Takes no housing.', `Cost ${both}, once. No training: he is at the Temple's door at once.`, 'If he falls he comes back to the Temple by himself, free.'); if (why) L.push(`${why}.`)
  } else if (k === 'horse') {
    L.push('Train a riding horse for either hero. Each new horse costs wheat.', `${t.food} wheat, ${secs} seconds, ${t.pop} housing, ${t.hp} health`); if (why && housed) L.push(why); batch(); if (!housed) L.push(`${why}.`)
  } else if (k === 'catapult') {
    L.push('A siege engine: its stone breaks walls, and whole ranks standing still. Slow, fragile, helpless up close.', `${t.dmg} damage within ${STONE.blast.toFixed(1)} m of where the stone lands (x${t.vsBuilding} against buildings); your own troops there take 0% of it.`, `Reach ${t.min} to ${t.reach} m  ·  a stone every ${t.every} s  ·  it lands where the mark stood: no aim at what moves`)
    cost(`built in ${secs} s  ·  ${t.pop} housing  ·  ${t.hp} health`); batch(); if (!housed) L.push(`${why}.`)
  } else {
    if (k === 'spearman') { L.push(`${t.hp} health, ${t.dmg} damage per thrust. Slow with extra reach.`, `Takes ${Math.round(t.resist! * 100)}% less damage from ranged attacks.`); if (low) L.push(why!) } else if (k === 'longbowman') { L.push(`${t.hp} health, ${t.dmg} damage every ${t.every.toFixed(1)} s, ${t.sight.toFixed(1)} m sight`, 'Automatically jabs for 20 damage in close combat.'); if (low) L.push(why!) } else L.push(k === 'archer' ? 'Light and quick, with a long reach. Weak up close.' : 'Heavy infantry: holds the line and hits hard.')
    L.push(`Cost ${t.food} food  ·  trains in ${secs} s  ·  ${t.pop} housing`); batch(); if (!housed) L.push(`${why}.`)
  }
  return [t.name, ...L].join('\n')
}

const NAMES = ['Front left', 'Front right', 'Back left', 'Back right']
/** "Corners 3/4" with a bar for each, and, for one's own, what their mending costs */
export function cornerRow(g: Game, b: Building, live: (() => void)[]): HTMLElement {
  const w = g.world, r = BUILDINGS.castle, own = b.team === g.team, L = w.level(b), n = Math.min(4, L.shots!), up = h('div.hpn', { style: 'margin-top:0' }), row = h('div', { style: 'display:grid;grid-template-columns:1fr 1fr;gap:4px 8px;width:136px' }), foot = h('div')
  const from = (i: number) => r.levels.findIndex((l) => l.shots! > i) + 1, bars = NAMES.map((t) => { const f = h('i'); row.append(h('div', null, h('div.sub', { style: 'font-size:10.5px' }, t), h('div.bar', { style: 'width:100%' }, f))); return f }), root = h('div', null, h('div', null, up, row), foot), box = root.firstElementChild as HTMLElement
  let at = 0, was = ''
  live.push(() => {
    if (performance.now() - at < 200) return
    at = performance.now()
    const max = w.cornerMax(b), alive = b.corners.reduce((s, c) => s + +(!c.down && c.hp > 0), 0), price = own ? w.cornerCost(b) : 0, paid = own && b.corners.some((c) => c.paid)
    set(up, `Corners ${alive}/${n}`); up.style.color = alive < n ? 'var(--red)' : ''
    bars.forEach((f, i) => { const c = b.corners[i], lost = !!c?.down && !c.paid; f.style.width = `${!c ? 0 : lost ? 100 : (c.hp / max) * 100}%`; f.style.background = !c ? '' : lost ? 'rgba(245,86,74,.55)' : c.paid ? '#6fb2ea' : c.down ? 'var(--gold)' : health(c.hp / max) })
    box.title = ['The Temple\'s corners', `Its archers stand on its corner turrets (4 at most). Each manned corner: ${Math.round(max)} health, an archer shooting ${L.dmg} every ${L.every} s to ${L.range} m.`, ...NAMES.map((t, i) => { const c = b.corners[i]; return c ? `${t}: ${Math.round(c.hp)} / ${Math.round(max)}${c.paid ? ' (being mended)' : c.down ? ' (knocked out: no archer)' : ''}` : `${t}: no archer yet (the Temple's level ${from(i)})` }), 'Blows and arrows that land on a manned corner hurt the corner, not the Temple. At 0 its archer is lost.', 'Repairs cost 0.1 gold a point of health a corner lacks (at least 10); Builders at the Temple mend them.'].join('\n')
    const key = `${price}|${paid}|${paid ? b.workers : 0}|${price > g.realm.gold}`
    if (key === was) return
    was = key
    foot.replaceChildren(...(price ? [h('div.mend', { style: 'min-width:0' }, h('button', { title: `Repair the corners\nPay ${price} gold now; Builders at the Temple mend the damaged corners (${RULES.repair} a second each).\nSends the selected Builders, or the nearest free one. A knocked-out corner's archer is back once it is whole.\nOr: select Builders and right-click the Temple (that pays too).`, onclick: () => mendCorners(g, b) }, 'Repair ', icon(I.coin, 13), h('span', { style: price > g.realm.gold ? 'color:var(--red)' : '' }, String(price))))]
      : paid ? [h('div.sub', { style: `margin-top:5px;color:var(--gold)` }, b.workers ? `Mending  ·  ${b.workers} Builder${b.workers === 1 ? '' : 's'}` : 'Paid: send a Builder')] : []))
  })
  return root
}
/** pays, and sends the chosen Builders, else the nearest that is free */
function mendCorners(g: Game, b: Building) {
  const w = g.world, price = w.cornerCost(b)
  if (g.realm.gold < price) { g.try('Not enough gold'); return }
  let us = g.sel.filter((u) => u.kind === 'builder' && !u.dead)
  if (!us.length) { let best = null as (typeof us)[number] | null, bd = 1e9; for (const u of g.mine) if (u.kind === 'builder' && !u.rider && !u.ctrl) { const d = w.gapTo(b, u.x, u.y) + (u.order.t !== 'idle' ? 1e4 : 0); if (d < bd) { bd = d; best = u } } if (best) us = [best] }
  if (us.length) g.do({ c: 'build', u: us.map((u) => u.id), id: b.id }); else { g.do({ c: 'corners', b: b.id }); g.note('Paid: train a Builder at the Temple to mend the corners', I.info) }
  g.sound.play('click', 0.6)
}
