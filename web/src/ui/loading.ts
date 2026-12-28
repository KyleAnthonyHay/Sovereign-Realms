// The loading screen: King David runs while the land is made ready (ui/run.ts), a battle alone waits for Enter, then it fades
// from the living world. After VLLoadingScreen.cpp and VLRunnerOverlay.cpp.
import { Stage, type Say } from './run.ts'
import { asset, h } from './dom.ts'
import { PAD, Pad } from '../input/pad.ts'

const BEST = 'sr-runner-best', LEAST = 1000, FADE = 250, JUMPS = ['Space', 'ArrowUp', 'KeyW'], DUCKS = ['ArrowDown', 'KeyS']
const best = () => { try { return Number(localStorage.getItem(BEST)) || 0 } catch { return 0 } }
const kept = (n: number) => { try { localStorage.setItem(BEST, String(n)) } catch { /* private window */ } }

export class Loading {
  private worker: Worker | null = null; private stage: Stage | null = null; private box: HTMLElement | null = null; private since = 0; private go: (() => void) | null = null; private asked = 0
  get up() { return !!this.box }
  private say(m: Say, give: Transferable[] = []) { if (this.worker) this.worker.postMessage(m, give); else this.stage?.hear(m) }
  private size() { const r = Math.min(2, devicePixelRatio || 1); return { w: Math.max(1, Math.round(innerWidth * r)), h: Math.max(1, Math.round(innerHeight * r)) } }
  show() {
    if (this.box) return
    const cv = document.createElement('canvas'), { w, h: tall } = this.size(), at = (n: string) => new URL(asset(n), location.href).href, urls = ['run.webp', 'crouch.webp', 'props.webp', 'emblem.webp'].map(at)
    this.box = h('div.runner', { role: 'status', 'aria-label': 'Loading' }, cv); document.body.append(this.box); this.since = performance.now(); this.go = null
    if (!this.worker && !this.stage) {
      try { if (!('transferControlToOffscreen' in cv) || !new OffscreenCanvas(1, 1).getContext('2d')) throw 0; this.worker = new Worker(new URL('./run.worker.ts', import.meta.url), { type: 'module' }); this.worker.onmessage = (e: MessageEvent<number>) => kept(e.data) }
      catch { this.stage = new Stage(kept, (a, b) => { const e = document.createElement('canvas'); e.width = a; e.height = b; return e }) }
    }
    if (this.worker) { const off = cv.transferControlToOffscreen(); this.say({ t: 'open', canvas: off, urls, fonts: [at('Roboto-Regular.ttf'), at('Roboto-Bold.ttf')], best: best(), w, h: tall }, [off]) } else void this.stage!.open(cv, urls, [], best(), w, tall)
    addEventListener('keydown', this.key, true); addEventListener('keyup', this.key, true); addEventListener('resize', this.fit); this.pad.read(true); requestAnimationFrame(this.look); for (const e of ['pointerdown', 'wheel', 'contextmenu']) this.box.addEventListener(e, this.press)
  }
  /** how far it is, 0..1 */
  done(f: number) { this.say({ t: 'done', f }) }
  /** all is ready: at least a second has it been up; `ask`: nobody else waits, so it holds until Enter */
  async ready(ask: boolean) {
    const box = this.box; if (!box) return
    const left = LEAST - (performance.now() - this.since); if (left > 0) await new Promise((r) => setTimeout(r, left))
    if (ask && this.box === box) { this.say({ t: 'words', words: 'enter' }); this.asked = performance.now(); await new Promise<void>((r) => { this.go = r }); this.say({ t: 'words', words: 'starting' }) }
    this.hide()
  }
  /** away at once, with a short fade */
  hide() {
    const box = this.box; if (!box) return
    this.box = null; const g = this.go; this.go = null; g?.()
    removeEventListener('keydown', this.key, true); removeEventListener('keyup', this.key, true); removeEventListener('resize', this.fit)
    box.classList.add('gone'); setTimeout(() => { if (!this.box) this.say({ t: 'close' }); box.remove() }, FADE)
  }
  private fit = () => this.say({ t: 'size', ...this.size() })
  private enter() { if (this.go && performance.now() - this.asked > 250) { const g = this.go; this.go = null; g() } }
  // (the keys are his while he runs; the game behind does not hear them)
  private key = (e: KeyboardEvent) => {
    if (/^F\d+$/.test(e.code) || e.ctrlKey || e.metaKey) return
    e.preventDefault(); e.stopImmediatePropagation(); const on = e.type === 'keydown'
    if (DUCKS.includes(e.code)) this.say({ t: 'down', on }); else if (on && !e.repeat && JUMPS.includes(e.code)) this.say({ t: 'jump' }); else if (on && !e.repeat && (e.code === 'Enter' || e.code === 'NumpadEnter')) this.enter()
  }
  // (a pad: up or X jumps, down ducks, A or Start goes on: VLLoadingScreen.cpp:738-793)
  private pad = new Pad()
  private look = () => { if (!this.box) return; const p = this.pad; requestAnimationFrame(this.look); p.read(); if (p.hit(PAD.UP) || p.hit(PAD.X)) this.say({ t: 'jump' }); if (p.hit(PAD.DOWN)) this.say({ t: 'down', on: true }); else if (p.let(PAD.DOWN)) this.say({ t: 'down', on: false }); if (p.hit(PAD.A) || p.hit(PAD.START)) this.enter() }
  // (a finger has no Enter: a touch jumps, and once it is ready it begins)
  private press = (e: Event) => { e.stopPropagation(); if (e.type === 'contextmenu') e.preventDefault(); if (e.type === 'pointerdown' && (e as PointerEvent).pointerType !== 'mouse') { if (this.go) this.enter(); else this.say({ t: 'jump' }) } }
}
