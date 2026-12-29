export type Kid = Node | string | null | undefined | false
/** h('div.card', {onclick}, ...kids) */
export function h(sel: string, props?: Record<string, unknown> | null, ...kids: Kid[]): HTMLElement {
  const [tag, ...cls] = sel.split('.'), e = document.createElement(tag || 'div')
  if (cls.length) e.className = cls.join(' ')
  if (props) for (const [k, v] of Object.entries(props)) {
    if (k.startsWith('on')) e.addEventListener(k.slice(2), v as EventListener)
    else if (k === 'style') e.style.cssText = v as string
    else if (k in e && k !== 'list') (e as unknown as Record<string, unknown>)[k] = v
    else if (v !== false && v != null) e.setAttribute(k, String(v))
  }
  for (const c of kids) if (c) e.append(c)
  return e
}
const U = import.meta.env.BASE_URL + 'ui/'
/** a pixel icon of the game's own atlas (18 px cells, 8 across; the second half in red) */
export function icon(i: number, px = 18, red = false) { const k = px / 18, x = i % 8, y = Math.floor(i / 8) + (red ? 7 : 0); return h('i.ic', { style: `width:${px}px;height:${px}px;background:url(${U}icons.webp) ${-x * px}px ${-y * px}px/${144 * k}px ${252 * k}px` }) }
/** a portrait of the stats screen's atlas (6 across, 5 down) */
export function portrait(i: number, px = 56) { return h('i.pt', { style: `width:${px}px;height:${px}px;background:url(${U}portraits.webp) ${-(i % 6) * px}px ${-Math.floor(i / 6) * px}px/${6 * px}px ${5 * px}px` }) }
export const I = { coin: 0, food: 1, pop: 2, shield: 3, bow: 4, farm: 5, mine: 6, tower: 7, line: 8, aggressive: 12, defensive: 13, hold: 14, stop: 15, swords: 16, fire: 17, skull: 18, done: 19, wave: 20, houses: 21, info: 22, clock: 23, pause: 24, help: 25, flag: 26, castle: 27, down: 28, up: 29, crown: 30, cancel: 31, check: 34, vein: 35, hammer: 38, patrol: 39, disband: 40, builder: 45, spy: 48 }
export const set = (e: Element, t: string) => { if (e.textContent !== t) e.textContent = t }
export const clock = (s: number) => `${Math.floor(s / 60)}:${String(Math.floor(s % 60)).padStart(2, '0')}`
/** to the clipboard; a page that came by plain http (an address in the house) has only the old way */
export async function copied(t: string): Promise<boolean> {
  try { if (navigator.clipboard) { await navigator.clipboard.writeText(t); return true } } catch { /* the old way */ }
  const e = h('textarea', { value: t, style: 'position:fixed;opacity:0' }) as HTMLTextAreaElement; document.body.append(e); e.select()
  try { return document.execCommand('copy') } catch { return false } finally { e.remove() }
}
export const asset = (f: string) => U + f
