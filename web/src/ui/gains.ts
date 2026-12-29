// What a level brings and how a building is doing, after DrawUpgradeButton, UpgradeGain and DrawBuildingSelection of
// VLHUDGame.cpp. All numbers from core/rules.ts.
import type { Game } from '../game.ts'
import { BUILDINGS, RULES, TROOPS, type Level, type UnitKind } from '../core/rules.ts'
import { STONE } from '../sim/stones.ts'
import type { Building } from '../sim/world.ts'
import { num } from './chips.ts'
import { I, clock, h, icon, set } from './dom.ts'

type Live = (() => void)[]
const one = (n: number) => n.toFixed(1)
/** the recruit whose time stands for the building's */
const first = (b: { kind: Building['kind'] }): UnitKind | null => (b.kind === 'castle' ? null : BUILDINGS[b.kind].trains?.[0] ?? null)
const every = (k: UnitKind, L: Level) => TROOPS[k].time / (L.speed ?? 1)

/** the one line under the price: "troops 60 > 80" */
export function gainOf(b: Building, A: Level, B: Level): string {
  const k = first(b)
  if (b.kind === 'castle') return `troops ${A.ceiling} > ${B.ceiling}`
  if (b.kind === 'tower' || b.kind === 'cattower') return `damage ${A.dmg} > ${B.dmg}`
  if (k) return `trains in ${one(every(k, A))} > ${one(every(k, B))} s`
  if (b.kind === 'mine') return `+${A.yield} > +${B.yield} gold`
  if (b.kind === 'farm') return `+${A.yield} > +${B.yield} food`
  return B.storage ? `holds ${num(A.storage!)} > ${num(B.storage)} ${b.kind === 'treasury' ? 'gold' : 'food'}` : `health ${num(A.hp)} > ${num(B.hp)}`
}
/** what a raise does for the Temple's own archers: only what it changes */
export const wallsOf = (a: Level, n: Level) => [...(a.shots !== n.shots ? [`Archers on its walls ${a.shots} > ${n.shots}`] : []), ...(a.dmg !== n.dmg ? [`${a.shots !== n.shots ? 'arrows' : 'Its archers\' arrows'} ${a.dmg} > ${n.dmg}`] : [])].join('  ·  ')
/** all it brings, for its card */
export function gainsOf(g: Game, b: Building, A: Level, B: Level): string[] {
  const hp = `ealth ${num(A.hp)} > ${num(B.hp)}`, k = first(b), n = b.level + 1, R = g.realm
  if (b.kind === 'castle') return [`Troop ceiling ${A.ceiling} > ${B.ceiling}  ·  the Temple houses ${A.housing} > ${B.housing}`, `Stores hold ${num(A.storage!)} > ${num(B.storage!)} gold and food  ·  h${hp}`, ...(A.shots !== B.shots || A.dmg !== B.dmg ? [wallsOf(A, B)] : []), `Farms ${n + 1} > ${n + 2}  ·  Watch Towers ${RULES.maxTowers[n - 2]} > ${RULES.maxTowers[n - 1]}  ·  Builders ${RULES.maxBuilders[n - 2]} > ${RULES.maxBuilders[n - 1]}`]
  if (b.kind === 'tower') return [`Damage ${A.dmg} > ${B.dmg}  ·  a shot every ${A.every} > ${B.every} s`, `Reach ${Math.round(A.range!)} > ${Math.round(B.range!)} m  ·  h${hp}`, `Its own archers ${n - 1} > ${n} (one more on the lookout at once)`]
  if (k) return [...(n === 3 && b.kind === 'barracks' ? ['Unlocks Spearmen alongside Swordsmen.'] : n === 3 && b.kind === 'range' ? ['Unlocks Longbowmen alongside regular Archers.'] : []), `${/^[AEIOU]/.test(TROOPS[k].name) ? 'An' : 'A'} ${TROOPS[k].name} every ${one(every(k, A))} > ${one(every(k, B))} s (${Math.round((A.speed ?? 1) * 100)}% > ${Math.round((B.speed ?? 1) * 100)}% speed)`, `H${hp}  ·  it keeps training while it is upgraded`]
  if (b.kind === 'mine') return [`Each delivery ${A.yield} > ${B.yield} gold (every ${RULES.payout} s)  ·  h${hp}`]
  if (b.kind === 'farm') return [`Each harvest ${A.yield} > ${B.yield} food (every ${RULES.payout} s)`, `Houses ${A.housing} > ${B.housing} troops  ·  h${hp}`]
  if (B.storage) { const gold = b.kind === 'treasury', cap = gold ? R.goldCap : R.foodCap; return [`Holds ${num(A.storage!)} > ${num(B.storage)} ${gold ? 'gold' : 'food'}  ·  h${hp}`, `Your kingdom's ${gold ? 'gold' : 'food'} stores: ${num(cap)} > ${num(cap + B.storage - A.storage!)}`] }
  return [`H${hp}`]
}
type Cost = (gold: number, food: number, R: { gold: number; food: number }) => HTMLElement
/** "Upgrade to level n", what it brings, its price; while it is raised its bar and the time left */
export function upgradeButton(g: Game, b: Building, live: Live, cost: Cost): HTMLElement | null {
  const r = BUILDINGS[b.kind], A = r.levels[b.level - 1], B = r.levels[b.level], w = g.world
  if (r.levels.length < 2) return null
  if (!B) return h('div.upg.top1', { title: `${r.name}\nAt its highest level.` }, icon(I.up, 24), h('div', null, h('b', null, `Level ${b.level} (top)`)))
  if (b.up > 0) {
    const i = h('i'), t = h('small'); live.push(() => { i.style.width = `${b.up * 100}%`; set(t, `${Math.floor(b.up * 100)}%  ·  ${clock(Math.ceil((1 - b.up) * B.time))} left`) })
    return h('div.upg.busy', { title: `Upgrade the ${r.name}\n${gainsOf(g, b, A, B).join('\n')}\nBeing raised.` }, icon(I.up, 24), h('div', null, h('b', null, `To level ${b.level + 1}`), h('div.bar', null, i), t))
  }
  const why = w.canUpgrade(b), lock = !!B.castle && g.realm.castleLevel < B.castle
  return h('button.upg' + (why ? '.off' : ''), { title: [`Upgrade the ${r.name}   [U]`, ...gainsOf(g, b, A, B), `Cost ${num(B.gold)} gold${B.food ? ` + ${num(B.food)} food` : ''}  ·  ${B.time} s.`, ...(lock ? [`Needs the Temple at level ${B.castle} first.`] : [])].join('\n'), onclick: () => g.upgrade(b) }, h('kbd', null, 'U'), icon(I.up, 24),
    h('div', null, h('b', null, `Upgrade to level ${b.level + 1}`), h('small.gain', null, gainOf(b, A, B)), lock ? h('small.bad', null, `Temple level ${B.castle}`) : cost(B.gold, B.food, g.realm)))
}
/** the second line of its card: whose, which level, how many it houses, how badly hurt */
export function underName(g: Game, b: Building): string {
  const L = g.world.level(b), r = BUILDINGS[b.kind], own = b.team === g.team
  return [own ? (g.team === g.sides.home ? 'Your kingdom' : 'Enemy kingdom  ·  yours to command (dev)') : 'Enemy kingdom', ...(r.levels.length > 1 ? [`level ${b.level} of ${r.levels.length}`] : []), ...(own && L.housing ? [`houses ${L.housing}`] : []), ...(b.hp < g.world.maxHp(b) * 0.5 ? ['badly damaged'] : [])].join('  ·  ')
}
/** what it is at, by its kind: the next harvest, how full the stores are, who stands on the lookout, the engine */
export function workOf(g: Game, b: Building, live: Live): HTMLElement | null {
  const w = g.world, L = w.level(b), own = b.team === g.team, R = g.world.realms[b.team], line = (cls = '') => h('div.wl' + cls), out: (HTMLElement | null)[] = []
  if (!own && b.kind === 'castle') return h('div.wk', null, h('div.wl', null, "The enemy's seat. Bring it down to win."))
  if ((b.kind === 'farm' || b.kind === 'mine') && b.done) {
    const i = h('i'); live.push(() => { i.style.width = `${Math.min(1, b.pay / RULES.payout) * 100}%`; i.style.background = 'var(--gold)' })
    out.push(h('div.wl', null, icon(b.kind === 'farm' ? I.food : I.coin, 16), `+${Math.round(L.yield! * R.scale)} ${b.kind === 'farm' ? 'food' : 'gold'} every ${RULES.payout} s`), h('div.bar', null, i), !own && L.housing ? h('div.wl', null, `Houses ${L.housing} troops`) : null)
  } else if (!own && L.storage) out.push(h('div.wl', null, icon(b.kind === 'treasury' ? I.coin : I.food, 16), `Holds ${num(L.storage)} ${b.kind === 'treasury' ? 'gold' : 'food'}`))
  else if (b.kind === 'treasury' || b.kind === 'granary') {
    const gold = b.kind === 'treasury', i = h('i'), t = line(); live.push(() => { const a = gold ? R.gold : R.food, c = gold ? R.goldCap : R.foodCap; i.style.width = `${Math.min(1, a / c) * 100}%`; i.style.background = 'var(--gold)'; set(t, `Kingdom: ${num(a)} / ${num(c)}`); t.classList.toggle('amber', a >= c - 0.5) })
    out.push(h('div.wl', null, icon(gold ? I.coin : I.food, 16), `Holds ${num(L.storage!)} ${gold ? 'gold' : 'food'}`), t, h('div.bar', null, i))
  } else if (b.kind === 'tower') {
    const t = line(); if (own) live.push(() => { const s = `Lookout  ·  ${b.guards.length} of ${b.level} posts manned\nThe tower's own archers (one per level, 3 at most) stay up there: free, and replaced when they fall.\nUpgrade the tower (U) for one more archer up there.\nTrained archers cannot be sent up.`; if (t.title !== s && t.dataset.tip !== s) t.title = s })
    live.push(() => set(t, `Level ${b.level}: ${L.dmg} damage every ${L.every} s  ·  archers ${b.guards.length} / ${b.level}${b.guards.length < b.level ? ` (next in ${Math.ceil(b.restock)} s)` : ''}`))
    out.push(t, h('div.wl', null, `Base reach ${Math.round(L.range!)} m (+30% max downhill)`), own && b.level < 3 ? h('div.wl', null, 'Upgrades add archers') : null)
  } else if (b.kind === 'cattower') {
    const t = line(); live.push(() => set(t, `Burning boulders: ${L.dmg} in a ${STONE.towerBlast} m blast every ${L.every} s   ·   ${b.mending ? 'out of action' : b.wind > 0 ? 'winding down' : b.cool > 0.3 ? 'reloading' : b.target || b.aim ? 'taking aim' : 'ready, no foe in reach'}`))
    out.push(t, h('div.wl', null, `Base reach ${RULES.catMin} to ${L.range} m (+30% max downhill)`), h('div.wl', null, 'It throws by itself, never at its own side.'))
  } else if (b.kind === 'castle') out.push(h('div.wl', null, icon(I.bow, 16), `${L.shots} on its corners: ${L.dmg} damage every ${L.every} s, reach ${L.range} m`))
  else if (!own && BUILDINGS[b.kind].trains) { const t = line(); live.push(() => set(t, b.queue.length ? `${b.queue.length} in training` : '')); out.push(h('div.wl', null, `Trains ${TROOPS[BUILDINGS[b.kind].trains![0]].plural}.`), t) }
  else if (b.kind === 'church') out.push(h('div.wl', null, 'Research and healing are not yet available.'))
  return out.length ? h('div.wk', null, ...out) : null
}
/** under a recruit's price: how long it takes, or what stands in its way */
export function recruitState(g: Game, b: Building, k: UnitKind): [string, 'bad' | 'gold' | ''] {
  const w = g.world, t = TROOPS[k], R = g.realm, why = w.canTrain(b, k), time = `${k === 'catapult' ? 'Built' : 'Trains'} in ${+(t.time / (w.level(b).speed ?? 1)).toFixed(1)} s`
  if (k === 'spy') {
    if (R.castleLevel < 3) return ['Temple level 3', 'bad']
    if (b.queue.includes('spy')) return ['In training', 'gold']
    const wait = R.spyAt - w.time, left = wait > 0 ? clock(Math.ceil(wait)) : ''
    if (w.units.some((u) => u.kind === 'spy' && u.team === b.team && !u.dead)) return [left ? `In the field  ·  ${left}` : 'In the field', 'gold']
    if (left) return [`Ready in ${left}`, 'gold']
  }
  if (k === 'jonathan') { if (R.castleLevel < 3) return ['Temple level 3', 'bad']; if (R.jonathanAt > 0) return [`Back in ${clock(Math.max(0, Math.ceil(R.jonathanAt - w.time)))}`, 'gold']; return why && /one/.test(why) ? ['In the field', 'gold'] : ['No training', ''] }
  if (t.needs && b.level < t.needs.level) return [`Unlocks at level ${t.needs.level}`, 'bad']
  if (k === 'builder' && why && /^Builders/.test(why)) return [why.split(':')[0], 'gold']
  return why && /^Housing/.test(why) ? ['Housing full', 'bad'] : [time, '']
}
/** the state without what runs by the second: the card is built again when it changes */
export const recruitKey = (g: Game, b: Building, k: UnitKind) => { const [t, c] = recruitState(g, b, k); return t.replace(/\d+:\d+/, '') + c + (g.realm.gold >= TROOPS[k].gold) + (g.realm.food >= TROOPS[k].food) }
export const emptyQueue = (b: Building) => (b.kind === 'stable' ? 'Train horses for wheat.' : b.kind === 'workshop' ? 'Build catapults for gold and food.' : b.kind === 'castle' ? '' : 'Recruit troops for food.')
