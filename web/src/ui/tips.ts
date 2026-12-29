// The card of a button: its name bold, a rule, then its lines, as the original draws it while Alt is held. Here it also
// comes by itself after a moment (a page's own rule); Alt brings it at once. It takes the place of the browser's `title`
// boxes for the whole interface: the first line of a title is the card's name.
import { h } from './dom.ts'

const LATE = 380
export class Tips {
  private readonly root = h('div.tipc', { hidden: true })
  private on: HTMLElement | null = null; private timer = 0; private alt = false; private text = ''
  constructor(ui: HTMLElement) {
    ui.append(this.root)
    addEventListener('pointerover', (e) => { this.over((e.target as Element | null)?.closest?.<HTMLElement>('[title], [data-tip]') ?? null) }, { passive: true })
    addEventListener('pointerdown', () => { this.hide(); clearTimeout(this.timer) }, { passive: true, capture: true })
    addEventListener('keydown', (e) => { if (e.code === 'AltLeft' || e.code === 'AltRight') { this.alt = true; if (this.on && ui.contains(this.on)) { e.preventDefault(); this.show() } } }, true)
    addEventListener('keyup', (e) => { if (e.code === 'AltLeft' || e.code === 'AltRight') this.alt = false }, true); addEventListener('blur', () => { this.alt = false; this.hide() })
    // (the pointer is gone: into the hero's eyes)
    document.addEventListener('pointerlockchange', () => { if (document.pointerLockElement) this.over(null) })
    // (what a card says may change while it is up, and its button may be gone)
    setInterval(() => { if (this.root.hidden || !this.on) return; if (!this.on.isConnected || !this.on.offsetParent) { this.on = null; this.hide() } else { this.take(this.on); if (this.on.dataset.tip !== this.text) this.show() } }, 250)
  }
  /** the browser's own box never comes up: the words move over */
  private take(e: HTMLElement) { const t = e.title; if (t) { e.dataset.tip = t; e.removeAttribute('title'); if (!e.getAttribute('aria-label') && !e.textContent?.trim()) e.setAttribute('aria-label', t.split('\n')[0]) } }
  private over(e: HTMLElement | null) {
    if (e) this.take(e)
    if (e === this.on) return
    this.on = e; clearTimeout(this.timer); this.hide()
    if (e) { if (this.alt) this.show(); else this.timer = window.setTimeout(() => { if (this.on === e) this.show() }, LATE) }
  }
  private hide() { this.root.hidden = true }
  private show() {
    const e = this.on; if (!e?.dataset.tip || !e.isConnected) return
    this.text = e.dataset.tip; const [first, ...rest] = this.text.split('\n'), alone = !rest.length && first.length > 34
    this.root.replaceChildren(...(alone ? [h('p', null, first)] : [h('b', null, first), ...(rest.length ? [h('hr'), ...rest.map((t) => h('p', null, t))] : [])])); this.root.hidden = false
    // (measured once, when it comes up: right of the button, else left of it, else over it)
    const u = +getComputedStyle(document.documentElement).getPropertyValue('--u') || 1, r = e.getBoundingClientRect(), W = this.root.offsetWidth, H = this.root.offsetHeight, w = innerWidth / u, t = innerHeight / u, L = r.left / u, R = r.right / u, T = r.top / u, B = r.bottom / u
    let x = R + 8, y = T
    if (x + W > w - 6 || R - L > 260) { x = L - W - 8; if (x < 6 || R - L > 260) { x = (L + R - W) / 2; y = T - H - 8; if (y < 6) y = B + 8 } }
    this.root.style.left = `${Math.round(Math.max(6, Math.min(w - W - 6, x)))}px`; this.root.style.top = `${Math.round(Math.max(6, Math.min(t - H - 6, y)))}px`
  }
}
