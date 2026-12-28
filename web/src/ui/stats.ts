// The Stats screen, after VLHUDStats.cpp: a card for every troop, ship and building of the game, its picture and its
// numbers, and the picked one's own panel. Over a battle's pause menu it also counts the player's own, raises a
// building's level and finds a unit or a building. All numbers from core/rules.ts, core/ships.ts and the sim's own.
import { BUILDINGS, RULES, TROOPS, farmLimit, type BuildingKind, type Level, type UnitKind } from '../core/rules.ts'
import { FLEET, SHIPS, SHIP_KINDS } from '../core/ships.ts'
import type { Game } from '../game.ts'
import { DECK_BOW } from '../sim/deckfire.ts'
import { MOUNT } from '../sim/mounts.ts'
import { NOTICE } from '../sim/sight.ts'
import { STONE } from '../sim/stones.ts'
import type { Building } from '../sim/world.ts'
import { num } from './chips.ts'
import { I, asset, clock, h, icon } from './dom.ts'
import './stats.css'

// the screen's own pixel glyphs, row by row
const GLYPH = {
  heart: '..XX...XX.. .XXXX.XXXX. XXXXXXXXXXX XXXXXXXXXXX XXXXXXXXXXX .XXXXXXXXX. ..XXXXXXX.. ...XXXXX... ....XXX.... .....X.....', eye: '...XXXXX... .XX.....XX. X...XXX...X X..XXXXX..X X..XXXXX..X X...XXX...X .XX.....XX. ...XXXXX...',
  speed: 'XX...XX.... .XX...XX... ..XX...XX.. ...XX...XX. ....XX...XX ...XX...XX. ..XX...XX.. .XX...XX... XX...XX....', house: '.....X..... ....XXX.... ...XXXXX... ..XXXXXXX.. .XXXXXXXXX. XXXXXXXXXXX .XXXXXXXXX. .XXX...XXX. .XXX...XXX. .XXX...XXX.',
  search: '..XXXX..... .X....X.... X......X... X......X... X......X... X......X... .X....X.... ..XXXXXX... .......XX.. ........XX. .........XX', foot: 'XXX.....XXX X.........X X.........X ........... ....XXX.... ....XXX.... ....XXX.... ........... X.........X X.........X XXX.....XXX',
  range: '....XXX.... ..XX...XX.. .X.......X. .X..XXX..X. X..X...X..X X..X.X.X..X X..X...X..X .X..XXX..X. .X.......X. ..XX...XX.. ....XXX....',
}
type Glyph = keyof typeof GLYPH
const drawn = new Map<string, string>()
export function glyph(g: Glyph, px = 16, colour = '#dbcca8'): HTMLElement {
  let url = drawn.get(g + colour)
  if (!url) {
    const rows = GLYPH[g].split(' '), c = document.createElement('canvas'), k = c.getContext('2d')!; c.width = Math.max(...rows.map((r) => r.length)); c.height = rows.length; k.fillStyle = colour
    rows.forEach((r, y) => [...r].forEach((p, x) => { if (p === 'X') k.fillRect(x, y, 1, 1) })); url = c.toDataURL(); drawn.set(g + colour, url)
  }
  return h('i.gl', { style: `width:${px}px;height:${px}px;background-image:url(${url})` })
}
type Pic = Glyph | number
const pic = (p: Pic, px = 16) => (typeof p === 'number' ? icon(p, px) : glyph(p, px))

interface Column { icon: Pic; label: string; dec: number; unit: string; v: number[] }
export interface Entry {
  name: string; cls: string; filter: number; cell: number; hp: number; blurb: string; stats: [Pic, string, string][]
  unit?: UnitKind; house?: BuildingKind; ship?: boolean; note?: string; cols: Column[]; costs: Level[]; levels: number
}
/** as the original writes a number: no tail of noughts, thousands apart */
const N = (v: number, dec = 1) => { const s = v.toFixed(dec).replace(/\.?0+$/, (t) => (t.includes('.') ? '' : t)), [a, b] = s.split('.'); return num(+a) + (b ? '.' + b : '') }
const m = (v: number) => `${N(v)} m`, sec = (v: number) => `${N(v, 2)} s`, pct = (v: number) => `${Math.round(v * 100)}%`
const money = (g: number, f: number) => (g && f ? `${num(g)} gold + ${num(f)} food` : g ? `${num(g)} gold` : f ? `${num(f)} food` : 'Free')
const TROOP_TABS = ['All', 'Heroes', 'Infantry', 'Ranged', 'Support', 'Siege', 'Ships'], HOUSE_TABS = ['All', 'Military', 'Economy', 'Defence']

export function troopEntries(): Entry[] {
  const out: Entry[] = []
  const add = (unit: UnitKind, name: string, cls: string, filter: number, blurb: string, stats: Entry['stats']) => out.push({ name, cls, filter, cell: TROOPS[unit].portrait, hp: TROOPS[unit].hp, blurb, stats, unit, cols: [], costs: [], levels: 0 })
  const common = (k: UnitKind, per: string, reach?: string, every = true): Entry['stats'] => { const t = TROOPS[k]; return [[I.swords, 'Damage', `${N(t.dmg)} ${per}`], ['eye', 'Sight', m(t.sight)], ['speed', 'Speed (walk / run)', `${N(t.walk)} / ${N(t.run)} m/s`], ['house', 'Housing', t.pop ? N(t.pop) : 'None'], ['range', 'Attack range', reach ?? m(t.reach)], ...(every ? [[I.clock, 'Attack every', sec(t.every)] as [Pic, string, string]] : []), [I.hammer, 'Against buildings', pct(t.vsBuilding)]] }
  const bought = (k: UnitKind): Entry['stats'] => { const t = TROOPS[k]; return [[I.coin, 'Cost', money(t.gold, t.food)], [I.clock, 'Training', `${sec(t.time)} at the ${BUILDINGS[t.at!].name}`]] }
  const J = TROOPS.jonathan, long = TROOPS.longbowman.reach / TROOPS.archer.reach, lookout = DECK_BOW
  add('king', 'King David', 'HERO', 1, 'Your king, and yours to play. He fights with his men, heals at rest, and rises again at the Temple when he falls.', [...common('king', 'a blow', 'Melee', false), [I.coin, 'Cost', 'Free: he is the kingdom'], [I.crown, 'Returns', `${sec(RULES.respawn)} after he falls`], ['heart', 'Heals at rest', `${pct(RULES.restRate)} a second, after ${sec(RULES.restDelay)}`]])
  add('jonathan', 'Jonathan', 'HERO', 1, 'The archer prince. A hard bow, a fast stride and a long reach; he joins once the Temple is raised.', [...common('jonathan', 'an arrow'), [I.coin, 'Cost', money(J.gold, J.food)], [I.castle, 'Requires', `Temple level ${J.needs!.level}`], [I.crown, 'Returns', `${sec(RULES.respawn)} after he falls`], [I.tower, 'From a lookout', m(lookout)]])
  add('horse', 'Chestnut Horse', 'MOUNT', 4, 'The horse takes the full hit. Its rider takes reduced damage. Loose horses can be captured.', [['house', 'Housing', N(TROOPS.horse.pop)], ['speed', 'Gallop', `${N(TROOPS.horse.run)} m/s`], ['heart', 'Rider resistance', pct(MOUNT.horseGuard)], ...bought('horse')])
  add('lion', 'Lion of Judah', 'MOUNT', 4, 'Pray at the Temple to call the Lion. Ride him into battle or take flight above the field.', [[I.clock, 'Prayer at the altar', sec(MOUNT.prayer)], [I.coin, 'First offering', money(MOUNT.gold, MOUNT.food)], [I.coin, 'After each loss', `+${MOUNT.more} gold and wheat`], ['speed', 'Run speed', `${N(MOUNT.speed)} m/s`]])
  add('swordsman', 'Swordsman', 'INFANTRY', 2, 'The backbone of your army. Holds the front line and fights at close range.', [...common('swordsman', 'a blow'), ...bought('swordsman')])
  add('spearman', 'Spearman', 'INFANTRY', 2, 'A slow shield bearer with a long thrust. Holds the line under ranged fire.', [...common('spearman', 'a thrust'), ...bought('spearman'), [36, 'Requires', `Barracks level ${TROOPS.spearman.needs!.level}`], ['heart', 'Ranged resistance', pct(TROOPS.spearman.resist!)]])
  add('archer', 'Archer', 'RANGED', 3, 'Strikes from afar and mans the watch towers. Frail up close: keep her behind the line.', [...common('archer', 'an arrow'), ...bought('archer'), [I.tower, 'From a lookout', m(lookout)]])
  add('longbowman', 'Longbowman', 'RANGED', 3, "Heavy arrows reach beyond a regular archer's line. Jab with the bow when enemies close in.", [...common('longbowman', 'an arrow'), ...bought('longbowman'), [37, 'Requires', `Archery Range level ${TROOPS.longbowman.needs!.level}`], [I.swords, 'Bow jab', '20'], [I.tower, 'From a lookout', m(lookout * long)]])
  add('spy', 'Spy', 'SUPPORT', 4, "Your eyes in the enemy's land. Fast, far-sighted and hard to notice; a weak bow, and no fights of its own.", [...common('spy', 'an arrow'), ...bought('spy'), [I.castle, 'Requires', `Temple level ${TROOPS.spy.needs!.level}`], [I.pop, 'Limit', `${TROOPS.spy.max}, ${clock(RULES.spyCooldown)} apart`], ['eye', 'Noticed from', `${pct(NOTICE)} of the usual distance`]])
  add('builder', 'Builder', 'SUPPORT', 4, 'Raises and repairs your buildings and claims the mines. No fighter: keep him guarded.', [...common('builder', 'a blow', 'Melee', false), ...bought('builder'), [I.pop, 'Limit', `${RULES.maxBuilders[0]} to ${RULES.maxBuilders[6]}, by Temple level`], ['heart', 'Repairs', `${N(RULES.repair)} health a second`]])
  const C = TROOPS.catapult
  add('catapult', 'Catapult', 'SIEGE', 5, 'A torsion engine and its crewman: burning shot that breaks walls from afar. Slow, dear and fragile; its stone lands where its mark stood.', [...common('catapult', 'a stone', `${N(C.min)} to ${N(C.reach)} m`), ...bought('catapult'), ['foot', 'Blast', `${m(STONE.blast)}, full within ${m(STONE.core)}`], [I.castle, 'Requires', `Temple level ${BUILDINGS.workshop.needsCastle}`]])
  for (const k of SHIP_KINDS) {
    const s = SHIPS[k]
    out.push({ name: s.name, cls: 'SHIP', filter: 6, cell: s.portrait, hp: s.hp, blurb: s.about, ship: true, cols: [], costs: [], levels: 0, stats: [[I.pop, 'Carries', s.cap ? `${s.cap} soldiers` : 'Nobody'], ['speed', 'Speed', `${N(s.cruise)} m/s`], [I.patrol, 'Turns', `${N(s.turn * 180 / Math.PI)} degrees a second`], [I.coin, 'Cost', money(s.gold, s.food)], [I.clock, 'Built in', `${clock(s.time)} at the Harbour`], [I.castle, 'Fleet limit', `${FLEET.max} ships including orders`],
      ...(k === 'galleon' ? [[I.swords, 'A ball does', '70 troop, 110 hull, 100 wall'], ['range', 'Gun range', '36 m'], [I.clock, 'Broadside every', '6 s']] as Entry['stats'] : []), ...(k === 'scout' ? [['eye', 'Sight', `${N(s.sight / SHIPS.troopship.sight)} times a ship's`]] as Entry['stats'] : [])] })
  }
  return out
}
export function houseEntries(): Entry[] {
  const out: Entry[] = []
  const size = (k: BuildingKind) => { const r = BUILDINGS[k]; return `${N(r.w[1] - r.w[0])} x ${N(r.d[1] - r.d[0])} m` }
  const add = (house: BuildingKind, cls: string, filter: number, blurb: string, note: string | undefined, ...more: Entry['stats']) => {
    const r = BUILDINGS[house], stats: Entry['stats'] = [], cols: Column[] = [], n = r.levels.length
    // (a number that changes from level to level is a column of the table; one that stays is one of the fixed ones)
    const col = (icon: Pic, label: string, dec: number, unit: string, get: (L: Level, i: number) => number, always = false) => { const v = r.levels.map(get); if (n > 1 && (always || v.some((x) => Math.abs(x - v[0]) > 1e-6))) cols.push({ icon, label, dec, unit, v }); else if (!always && v.some((x) => x)) stats.push([icon, label, N(v[0], dec) + unit]) }
    col('heart', 'Health', 0, '', (L) => L.hp, true); col('house', 'Housing', 0, '', (L) => L.housing ?? 0); col(I.pop, 'Troop cap', 0, '', (L) => L.ceiling ?? 0); col(house === 'granary' ? 46 : 47, 'Storage', 0, '', (L) => L.storage ?? 0)
    col(house === 'farm' ? I.food : I.coin, house === 'farm' ? 'Food' : 'Gold', 0, '', (L) => L.yield ?? 0); col(I.bow, 'Archers', 0, '', (L, i) => (house === 'castle' ? L.shots ?? 0 : house === 'tower' ? i + 1 : 0)); col(I.swords, 'Damage', 0, '', (L) => L.dmg ?? 0); col(I.clock, 'Reload', 2, ' s', (L) => L.every ?? 0); col('range', 'Range', 1, ' m', (L) => L.range ?? 0)
    if (house === 'barracks' || house === 'range' || house === 'workshop') { const t = TROOPS[r.trains![0]]; col(I.clock, 'Trains in', 1, ' s', (L) => t.time / (L.speed ?? 1)); stats.push([I.flag, 'Trains', t.plural]) }
    col(I.castle, 'Temple lvl', 0, '', (L) => L.castle ?? 0)
    if (house !== 'castle') stats.push([I.hammer, house === 'mine' ? 'Claimed in' : 'Built in', `${clock(r.levels[0].time)}, one Builder`])
    stats.push(['foot', 'Footprint', size(house)], ...more); out.push({ name: r.name, cls, filter, cell: r.portrait, hp: r.levels[0].hp, blurb, note, stats, cols, costs: r.levels, levels: n, house })
  }
  add('castle', 'KINGDOM SEAT', 3, 'The Temple houses troops and stores gold and food. Archers guard its corner towers. Builders can repair them. If the Temple falls, you lose.', `Storage is for each of gold and food. Builders allowed, by level: ${RULES.maxBuilders.join(' / ')}.`, [I.flag, 'Trains', 'Builders, the Spy'], [I.clock, 'Lion prayer', `Hero stays ${Math.round(MOUNT.prayer / 60)} min at altar`], [I.coin, 'First offering', money(MOUNT.gold, MOUNT.food)], [I.coin, 'Each Lion death', `+${MOUNT.more} gold and wheat`])
  add('barracks', 'MILITARY', 1, 'Trains swordsmen. They wait in its yard.', 'The time to train one swordsman. It keeps training while it is raised.')
  add('range', 'MILITARY', 1, 'Trains archers. They wait in its yard.', 'The time to train one archer. It keeps training while it is raised.')
  add('workshop', 'MILITARY', 1, 'Builds catapults: slow, fragile siege engines that break walls from afar.', 'The time to build one catapult.', [I.castle, 'Requires', `Temple level ${BUILDINGS.workshop.needsCastle}`])
  add('farm', 'ECONOMY', 2, 'Grows food for troops and houses them.', 'Food is what one harvest brings in.', [I.clock, 'Harvest', `Every ${sec(RULES.payout)}`], [I.castle, 'Limit', `${farmLimit(1)}, +${farmLimit(2) - farmLimit(1)} a Temple level`])
  add('mine', 'ECONOMY', 2, 'Digs gold. Claimed, not built: order Builders onto a free mine.', 'Gold is what one delivery brings in.', [I.clock, 'Delivery', `Every ${sec(RULES.payout)}`])
  add('granary', 'ECONOMY', 2, "Holds food on top of the Temple's stores, so no harvest is lost.", "Storage is food, on top of the Temple's stores. Temple lvl: the Temple level that level needs.")
  add('treasury', 'ECONOMY', 2, "Holds gold on top of the Temple's stores.", "Storage is gold, on top of the Temple's stores. Temple lvl: the Temple level that level needs.")
  add('tower', 'DEFENCE', 3, 'Shoots at foes in reach; archers can man its lookout.', 'Range is from its walls. Archers: its own, on the lookout; more can man it.', [I.castle, 'Limit', `${RULES.maxTowers[0]} to ${RULES.maxTowers[6]}, by Temple level`])
  add('cattower', 'DEFENCE', 3, 'Its engine and crewman throw by themselves, at where the most foes stand in one blast. Range is from its walls.', undefined, ['range', 'Nothing nearer than', m(RULES.catMin)], ['foot', 'Blast', `${m(STONE.towerBlast)}, full within ${m(STONE.towerCore)}`], [I.hammer, 'Against buildings', pct(STONE.towerWalls)], [I.castle, 'Limit', `${RULES.maxCatTowers} a side`], [I.castle, 'Requires', `Temple level ${BUILDINGS.cattower.needsCastle} (as catapults)`])
  add('stable', 'MILITARY', 1, 'Unlocks with Jonathan. Trains horses for wheat. Auto-train continues while wheat and housing last.', undefined)
  add('church', 'CIVIC', 2, 'A sanctuary for the town. Troop research and healing are not yet available.', undefined)
  out.push({ name: 'Town Hall', cls: 'CIVIC', filter: 2, cell: BUILDINGS.church.portrait, hp: 1500, blurb: 'The town\'s hall. It does no work of its own, but the enemy can burn it.', stats: [], cols: [], costs: [], levels: 1 })
  out.push({ name: 'Harbour', cls: 'MILITARY', filter: 1, cell: 21, hp: 0, blurb: `The hut by the pier. It builds your ships, one at a time (${SHIP_KINDS.map((k) => SHIPS[k].name).join(', ')}), and mends the ones lying off it.`, cols: [], costs: [], levels: 0, stats: [[I.flag, 'Builds', `${SHIP_KINDS.length} kinds of ship`], [I.castle, 'Fleet limit', `${FLEET.max} ships including orders`], [I.clock, 'Orders waiting', `Up to ${FLEET.queue}`], [I.coin, 'Repairs', `${N(FLEET.repairGold, 2)} gold a point of hull`]] })
  return out
}

/** kept while the page lives: where the player was in it */
const at = { tab: 0, filter: [0, 0], page: [0, 0], pick: [0, 0], find: '', open: true, level: 0 }
let lists: [Entry[], Entry[]] | null = null
export const statsList = () => (lists ??= [troopEntries(), houseEntries()])

/** the screen; `g`: the battle it lies over, `close`: back to where it was opened, `play`: shut all menus */
export function statsScreen(g: Game | null, tabs: HTMLElement, close: () => void, play: () => void, click: () => void): HTMLElement {
  const root = h('div.cdx'), asked = new Set<number>()
  const cell = (i: number, cls = '') => h('div.cp' + cls, { style: `background-image:url(${asset('codex.webp')});background-position:${(i % 6) * 20}% ${Math.floor(i / 6) * 25}%` })
  const heart = () => glyph('heart', 15), bar = (f: number) => h('div.bar', null, h('i', { style: `width:${f * 100}%` }))
  const mine = (e: Entry) => (g && e.unit ? g.mine.filter((u) => u.kind === e.unit && !u.dead) : [])
  /** the one its panel is about: the chosen building if it is of the kind, else the one raised highest */
  const own = (e: Entry): { n: number; best: Building | null } => { let n = 0, best: Building | null = null; if (g && e.house) for (const b of g.world.buildings) { if (b.team !== g.team || b.kind !== e.house || b.hp <= 0) continue; n++; if (!best || b === g.bld || (best !== g.bld && b.level > best.level)) best = b } return { n, best } }
  const shown = () => { const q = at.find.trim().toLowerCase(), f = at.filter[at.tab]; return statsList()[at.tab].map((e, i) => ({ e, i })).filter(({ e }) => (!f || e.filter === f) && (!q || e.name.toLowerCase().includes(q) || e.cls.toLowerCase().includes(q))) }
  const per = () => (at.tab ? 4 : 6)
  const stat = ([p, label, v]: Entry['stats'][number]) => h('div.st', null, pic(p, 18), h('div', null, h('small', null, label), h('b', null, v)))
  const find = h('input.cf', { value: at.find, maxLength: 24, spellcheck: false, 'aria-label': 'Find', oninput: () => { at.find = (find as HTMLInputElement).value; at.page[at.tab] = 0; draw() } }) as HTMLInputElement

  const card = (e: Entry, i: number, on: boolean) => {
    const o = own(e), b = o.best, max = b ? g!.world.maxHp(b) : e.hp, now = b ? b.hp : e.hp
    const badge = at.tab === 0 ? (g && e.unit ? `x${mine(e).length}` : '') : b ? [o.n > 1 ? `x${o.n}` : '', e.levels > 1 ? `LEVEL ${b.level} / ${e.levels}` : ''].filter(Boolean).join('   ') : e.levels > 1 ? `${e.levels} LEVELS` : ''
    return h('button.cc' + (on ? '.on' : ''), { onclick: () => { click(); if (at.pick[at.tab] !== i) at.level = 0; at.pick[at.tab] = i; at.open = true; draw() } }, cell(e.cell), h('div.cn', null, h('b', null, e.name), badge ? h('em', null, badge) : null), h('small.cl', null, e.cls), max ? h('div.ch', null, heart(), bar(now / max), h('span', null, now < max - 0.5 ? `${num(Math.ceil(now))} / ${num(max)}` : num(max))) : h('div.ch'))
  }
  const troop = (e: Entry): HTMLElement[] => {
    const us = mine(e)
    return [h('div.dh1', null, h('h3', null, e.name), h('small.cl', null, e.cls), g && e.unit ? h('div.cnt', null, h('i' + (us.length ? '.y' : '')), us.length ? `${us.length} in your army` : 'None in your army') : null), cell(e.cell, '.large'),
      h('div.hr', null, h('span', null, heart(), 'Health'), h('span', null, num(e.hp))), bar(1), h('div.sts', null, ...e.stats.slice(0, 12).map(stat)), h('hr'), h('p', null, e.blurb),
      g && e.unit ? h('div.cfoot', null, h('button.big.go', { disabled: !us.length, onclick: () => { click(); play(); g.eye.go(us[0].x, us[0].y); g.choose([us[0]]) } }, 'Find unit')) : null].filter((x) => x) as HTMLElement[]
  }
  const house = (e: Entry): HTMLElement[] => {
    const { n, best: b } = own(e), cur = b?.level ?? 0, lv = Math.min(e.levels || 1, Math.max(1, at.level || (cur ? Math.min(cur + 1, e.levels) : 1))), out: (HTMLElement | null)[] = [], w = g?.world, max = b ? w!.maxHp(b) : 0
    const busy = !!b && (b.up > 0 || asked.has(b.id * 10 + b.level)), state = !b ? '' : !b.done ? 'Being built' : b.up > 0 ? `Raised in ${clock(Math.ceil((1 - b.up) * e.costs[b.level].time))}` : b.mending ? 'Under repair' : b.hp < max * 0.5 ? 'Badly damaged' : 'Operational'
    const side = g ? (e.house || e.levels ? h('div.cs', null, h('span', null, !b ? 'Not built' : e.levels > 1 ? 'Current level' : 'In your kingdom'), b ? h('b', null, e.levels > 1 ? String(cur) : `x${n}`) : null, b ? h('div.cnt', null, h('i' + (state === 'Operational' ? '.y' : '.a')), state) : null) : null)
      : e.levels ? h('div.cs', null, h('span', null, e.levels > 1 ? 'Levels' : 'One level'), e.levels > 1 ? h('b', null, String(e.levels)) : null, e.hp ? h('div.cnt', null, heart(), num(e.costs[lv - 1]?.hp ?? e.hp)) : null) : null
    out.push(h('div.dh1', null, h('h3', null, e.name), h('small.cl', null, e.cls)), h('div.cw', null, cell(e.cell, '.wide1'), side), h('hr'))
    const pick = (i: number) => () => { click(); at.level = i; draw() }
    if (e.levels > 1) {
      out.push(h('h4', null, 'Building levels'), h('div.lvs', null, ...e.costs.map((_, k) => { const i = k + 1, tag = i === cur ? 'Current' : i === lv && cur ? 'Preview' : ''; return h('button' + (i === lv ? '.on' : i === cur ? '.cur' : ''), { onclick: pick(i) }, h('b', null, String(i)), tag ? h('small', null, tag) : null) })))
      const T = h('table.lt' + (e.cols.length >= 6 ? '.tight' : ''), null, h('tr', null, h('th', null, 'Level'), ...e.cols.map((c) => h('th', null, h('span', null, pic(c.icon, 13), c.label)))), ...e.costs.map((_, k) => h('tr' + (k + 1 === lv ? '.on' : ''), { onclick: pick(k + 1) }, h('td', null, h('b', null, String(k + 1)), k + 1 === cur ? h('em', null, 'Current') : null), ...e.cols.map((c) => h('td', null, !c.v[k] && !c.dec ? '-' : N(c.v[k], c.dec) + c.unit)))))
      out.push(T, e.note ? h('p.nt', null, e.note) : null, h('hr'))
      if (lv > 1) out.push(h('h4', null, `Level ${lv - 1}  →  Level ${lv}`), h('div.gains', null, ...e.cols.map((c) => { const d = c.v[lv - 1] - c.v[lv - 2]; return Math.abs(d) < 1e-6 ? null : c.label === 'Temple lvl' ? h('span.need', null, pic(c.icon, 16), `needs Temple level ${c.v[lv - 1]}`) : h('span', null, pic(c.icon, 16), `${d > 0 ? '+' : '-'}${N(Math.abs(d), c.dec)}${c.unit} ${c.label.toLowerCase()}`) })), h('hr'))
    }
    const c = e.costs[lv - 1]
    if (c && (lv > 1 || e.house !== 'castle')) out.push(h('div.price', null, h('span', null, lv > 1 ? 'Upgrade cost:' : e.house === 'mine' ? 'Claim cost:' : 'Build cost:'), c.gold ? h('span', null, icon(I.coin, 20), `${num(c.gold)} gold`) : null, c.food ? h('span', null, icon(I.food, 20), `${num(c.food)} food`) : null, h('span', null, icon(I.clock, 20), clock(c.time))), h('hr'))
    else if (e.house === 'castle') out.push(h('p.nt', null, 'Level 1 is the Temple a kingdom begins with.'), h('hr'))
    out.push(h('div.sts.three', null, ...e.stats.map(stat)), h('p', null, e.blurb))
    if (b && g) {
      const top = b.level >= e.levels, why = top || busy ? null : g.world.canUpgrade(b)
      out.push(h('div.cfoot', null, why && e.levels > 1 ? h('small.no', null, why) : null, e.levels > 1 ? h('button.big' + (top || busy || why ? '' : '.go'), { disabled: top || busy || !!why, onclick: () => { asked.add(b.id * 10 + b.level); g.upgrade(b); at.level = 0; draw() } }, top ? 'At its top level' : busy ? 'Being raised' : `Upgrade to level ${b.level + 1}`) : null, h('button.big', { onclick: () => { click(); play(); g.eye.go(b.cx, b.cy); g.chooseBuilding(b) } }, 'Find building')))
    }
    return out.filter((x) => x) as HTMLElement[]
  }
  let move = 0
  const draw = () => {
    const S = shown(), T = at.tab, P = per()
    if (S.length && !S.some((s) => s.i === at.pick[T])) { at.pick[T] = S[0].i; at.level = 0 }
    if (move && S.length) { const was = Math.max(0, S.findIndex((s) => s.i === at.pick[T])), to = Math.min(S.length - 1, Math.max(0, was + move)); if (to !== was) { click(); at.level = 0 } at.pick[T] = S[to].i; at.page[T] = Math.floor(to / P); at.open = true }
    move = 0
    const pages = Math.max(1, Math.ceil(S.length / P)), page = (at.page[T] = Math.min(pages - 1, Math.max(0, at.page[T]))), here = S.slice(page * P, page * P + P), pick = S.find((s) => s.i === at.pick[T])?.e, detail = at.open && !!pick
    const units = g ? g.mine.length : 0, houses = g ? g.world.buildings.filter((b) => b.team === g.team && b.hp > 0).length : 0, L = statsList(), focus = document.activeElement === find
    find.placeholder = T ? 'Find a building...' : 'Find a unit...'
    const go = (p: number) => () => { click(); at.page[T] = p; draw() }
    root.className = 'cdx' + (T ? ' houses' : '') + (detail ? '' : ' alone')
    root.replaceChildren(h('div.panel.cl1', null, h('div.ct', null, h('div.crest', null, h('i', { style: `background-image:url(${asset('emblem.webp')})` }), 'SOVEREIGN REALMS'), tabs, h('button.x', { title: 'Back   [Esc]', onclick: () => { click(); close() } }, '×')),
      h('div.ch1', null, h('div', null, h('h2', null, T ? 'Your kingdom' : 'Your army'), h('p', null, T ? 'Build. Strengthen. Endure.' : 'Every unit. At your command.')), h('span', null, g ? `${units} units   |   ${houses} buildings` : `${L[0].length} troops and ships   |   ${L[1].length} buildings`)),
      h('div.cb', null, ...['Troops', 'Buildings'].map((t, i) => h('button.pill' + (T === i ? '.on' : ''), { onclick: () => { click(); at.tab = i; at.level = 0; draw() } }, t)), h('label.cfb', null, glyph('search', 17), find, at.find ? h('button', { title: 'Clear', onclick: () => { click(); at.find = ''; find.value = ''; draw() } }, '×') : null)),
      h('div.cfl', null, ...(T ? HOUSE_TABS : TROOP_TABS).map((t, i) => h('button.pill.chp' + (at.filter[T] === i ? '.sel1' : ''), { onclick: () => { click(); at.filter[T] = i; at.page[T] = 0; draw() } }, t))),
      h('div.grid', null, ...(here.length ? here.map(({ e, i }) => card(e, i, detail && i === at.pick[T])) : [h('p.empty', null, `Nothing is called "${at.find}" here.`)])),
      h('div.cpg', null, h('span', null, `Showing ${here.length} of ${S.length} ${T ? 'building types' : 'troop types'}`), h('div', null, h('button', { disabled: page === 0, onclick: go(page - 1) }, '‹'), ...Array.from({ length: pages }, (_, i) => h('button' + (i === page ? '.on' : ''), { onclick: go(i) }, String(i + 1))), h('button', { disabled: page >= pages - 1, onclick: go(page + 1) }, '›')))),
      ...(detail ? [h('div.panel.cd', null, h('button.x', { title: 'Close this panel   [Enter]', onclick: () => { click(); at.open = false; draw() } }, '×'), ...(T ? house(pick!) : troop(pick!)))] : []))
    if (focus) find.focus()
  }
  const key = (e: KeyboardEvent) => {
    if (!root.isConnected) { removeEventListener('keydown', key, true); return }
    const c = e.code, T = at.tab, cols = T ? 2 : 3
    if (e.ctrlKey || e.metaKey || e.altKey) return
    const eat = () => { e.preventDefault(); e.stopImmediatePropagation() }
    if (c === 'Escape') { eat(); if (at.find) { at.find = ''; find.value = ''; draw() } else close(); return }
    if (c === 'Tab') { eat(); click(); at.tab = 1 - T; at.level = 0; draw(); return }
    if (c.startsWith('Arrow')) { eat(); move = { ArrowRight: 1, ArrowLeft: -1, ArrowDown: cols, ArrowUp: -cols }[c] ?? 0; draw(); return }
    if (c === 'PageDown' || c === 'PageUp') { eat(); at.page[T] += c === 'PageDown' ? 1 : -1; draw(); return }
    if (c === 'Enter' || c === 'NumpadEnter') { eat(); click(); at.open = !at.open; draw(); return }
    if (T && /^Digit[1-7]$/.test(c)) { eat(); at.level = +c.slice(5); draw(); return }
    if (c === 'Delete') { eat(); at.find = ''; find.value = ''; draw(); return }
    if (/^F\d/.test(c)) return
    // (letters go into the search, wherever the pointer is)
    if (document.activeElement !== find) { if (c === 'Backspace') { eat(); at.find = at.find.slice(0, -1) } else if (/^[a-z]$/i.test(e.key) || (e.key === ' ' && at.find)) { eat(); if (at.find.length < 24) at.find += at.find ? e.key : e.key.toUpperCase() } else { e.stopImmediatePropagation(); return } find.value = at.find; at.page[T] = 0; draw() } else e.stopPropagation()
  }
  addEventListener('keydown', key, true)
  root.addEventListener('wheel', (e) => { if ((e.target as HTMLElement).closest('.cd')) return; at.page[at.tab] += e.deltaY > 0 ? 1 : -1; draw() }, { passive: true })
  draw(); return root
}
