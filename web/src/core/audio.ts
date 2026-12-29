// Sounds: short ones placed on the field by where the eye looks, the island's own voices looping under them, and the soundtrack.
import { Music } from './music.ts'
const BASE = import.meta.env.BASE_URL
export interface Volumes { master: number; sfx: number; ambience: number; music: number }
/** how far each sound carries, metres (the original's fade distances; 45 where it names none) */
/** the panel's own sounds are as loud as the original's wherever they are asked for */
const PANEL: Record<string, number> = { click: 0.4, order: 0.6, error: 0.5 }
const REACH: Record<string, number> = { arrowHit: 35, hitBuilding: 40, catapult: 70, load: 60, collapse: 90, place: 60, built: 90, cannon: 120, coin: 35, grain: 35, ready: 60, growl: 60, growlB: 60, lionDeath: 70, summon: 70, thud: 60, sand: 60, flap: 60 }
/** the least time between two of a kind, seconds */
const GAP: Record<string, number> = { bowDraw: 0.22, swing: 0.12, hit: 0.06, hitBuilding: 0.25, collapse: 0.3, hammer: 0.06, wood: 0.06, cannon: 0.07, death: 0.15, coin: 0.5, grain: 0.5, load: 0.1, arrowFly: 0.08 }
const LOOPS = ['ambient', 'river', 'coast', 'boat', 'night', 'roll']
interface Loop { g: GainNode; p: StereoPannerNode; rate: number; src: Set<AudioBufferSourceNode> }

export class Sound {
  private ctx: AudioContext | null = null
  private bufs = new Map<string, AudioBuffer[]>()
  private master!: GainNode; private sfx!: GainNode; private amb!: GainNode
  private loops = new Map<string, Loop>()
  private last = new Map<string, number>()
  private took = new Map<string, number>()
  private live = 0
  private voices = new Map<string, number>()
  readonly music = new Music()
  vol: Volumes = { master: 1, sfx: 1, ambience: 1, music: 0.5 }
  /** where the listener is: the view's focus, how far the camera is pulled back beyond its usual place, and which way it looks */
  ear = { x: 0, y: 0, span: 60, yaw: 0, pull: 0 }

  /** browsers only let sound start after a click or a key */
  async wake() {
    if (this.ctx) { if (this.ctx.state === 'suspended') void this.ctx.resume(); this.music.attach(this.ctx); return }
    const c = (this.ctx = new AudioContext())
    this.master = c.createGain(); this.sfx = c.createGain(); this.amb = c.createGain()
    const lim = c.createDynamicsCompressor(); lim.threshold.value = -14; lim.ratio.value = 6
    this.sfx.connect(this.master); this.amb.connect(this.master); // (the limiter lets a blow's first milliseconds through: what would pass full scale is bent under it; below 0.8 nothing is touched)
    const half = c.createGain(), soft = c.createWaveShaper(), bend = new Float32Array(2049); half.gain.value = 0.5
    for (let i = 0; i < 2049; i++) { const x = (i - 1024) / 512, m = Math.abs(x); bend[i] = Math.sign(x) * (m < 0.8 ? m : 0.8 + 0.2 * Math.tanh((m - 0.8) / 0.2)) }
    soft.curve = bend
    this.master.connect(lim); lim.connect(half); half.connect(soft); soft.connect(c.destination); this.apply()
    this.music.attach(c)
    const list = (await (await fetch(BASE + 'audio/list.json')).json()) as Record<string, number>
    await Promise.all(Object.entries(list).map(async ([n, k]) => {
      const all = await Promise.all(Array.from({ length: k }, async (_, i) => { try { return await c.decodeAudioData(await (await fetch(`${BASE}audio/${n}${i + 1}.m4a`)).arrayBuffer()) } catch { return null } }))
      const ok = all.filter((b): b is AudioBuffer => !!b)
      if (ok.length) this.bufs.set(n, ok)
    }))
    for (const n of LOOPS) this.loop(n)
  }
  set(v: Partial<Volumes>) { Object.assign(this.vol, v); this.apply() }
  private apply() { this.music.volume(this.vol.master, this.vol.music); if (!this.ctx) return; const t = this.ctx.currentTime; this.master.gain.setTargetAtTime(this.vol.master, t, 0.05); this.sfx.gain.setTargetAtTime(this.vol.sfx, t, 0.05); this.amb.gain.setTargetAtTime(this.vol.ambience, t, 0.05) }
  private loop(n: string) {
    const b = this.bufs.get(n)?.[0], c = this.ctx
    if (!b || !c) return
    // (a hull's timbers and a catapult's wheels are sound effects; the rest is the island's air)
    const g = c.createGain(), p = c.createStereoPanner(), l: Loop = { g, p, rate: 1, src: new Set() }; g.gain.value = 0; g.connect(p); p.connect(n === 'boat' || n === 'roll' ? this.sfx : this.amb); this.loops.set(n, l)
    // (two copies half a length apart fade into each other: no seam)
    const L = b.duration, F = Math.min(2, L / 4)
    const go = (at: number) => { const s = c.createBufferSource(), e = c.createGain(); s.buffer = b; s.loop = true; s.playbackRate.value = l.rate; s.connect(e); e.connect(g); e.gain.setValueAtTime(0, at); e.gain.linearRampToValueAtTime(1, at + F); e.gain.setValueAtTime(1, at + L - F); e.gain.linearRampToValueAtTime(0, at + L); s.start(at); s.stop(at + L + 0.02); l.src.add(s); s.onended = () => { l.src.delete(s); e.disconnect() }; setTimeout(() => go(at + L - F), Math.max(0, (at + L - F - c.currentTime - 0.5) * 1000)) }
    go(c.currentTime + 0.05)
  }
  /** how loud a loop is, where it lies (-1 left .. 1 right) and how high it sounds; `glide`: seconds to get there */
  level(n: string, v: number, pan = 0, rate = 1, glide = 0.6) {
    const l = this.loops.get(n), c = this.ctx; if (!l || !c) return
    l.g.gain.setTargetAtTime(v, c.currentTime, glide); l.p.pan.setTargetAtTime(Math.max(-1, Math.min(1, pan)), c.currentTime, 0.45)
    if (Math.abs(rate - l.rate) > 0.004) { l.rate = rate; for (const s of l.src) s.playbackRate.setTargetAtTime(rate, c.currentTime, 0.3) }
  }
  /** every loop falls silent (the battle is left) */
  hush() { for (const s of this.calls.values()) s.stop(); this.calls.clear(); for (const n of this.loops.keys()) this.level(n, 0, 0, 1, 0.15) }

  private calls = new Map<number, AudioBufferSourceNode>()
  /** One voice per Lion. Let a death call cut through even in the thick of a battle. */
  call(id: number, clip: string, gain: number) {
    const s = this.play(clip, gain, 1, 0, false, true); if (!s) return
    this.calls.get(id)?.stop(); this.calls.set(id, s)
    s.addEventListener('ended', () => { if (this.calls.get(id) === s) this.calls.delete(id) })
  }

  /** `air`: it belongs to the island's air (the ambience slider), not to the effects */
  play(n: string, v = 1, rate = 1, pan = 0, air = false, voice = false) {
    const c = this.ctx, l = this.bufs.get(n)
    v = PANEL[n] ?? v
    if (!c || !l || c.state !== 'running' || !voice && this.live >= 24) return
    const t = c.currentTime, was = this.last.get(n) ?? -9
    const count = this.voices.get(n) ?? 0
    const battle = /^(hit|swing|bow|arrow|death|collapse|hammer|catapult|cannon)/.test(n)
    if (!voice && (t - was < (GAP[n] ?? (battle ? .085 : .035)) || count >= (battle ? 3 : 5) || (battle && this.live >= 18))) return
    this.voices.set(n, count + 1)
    this.last.set(n, t)
    const s = c.createBufferSource(), g = c.createGain(), p = c.createStereoPanner()
    // (never the same take twice running)
    let k = Math.floor(Math.random() * l.length); if (l.length > 1 && k === this.took.get(n)) k = (k + 1 + Math.floor(Math.random() * (l.length - 1))) % l.length
    this.took.set(n, k)
    s.buffer = l[k]; s.playbackRate.value = voice ? rate : rate * (0.94 + Math.random() * 0.12); g.gain.value = battle ? v / Math.sqrt(1 + count * .65) : v; p.pan.value = Math.max(-0.8, Math.min(0.8, pan))
    s.connect(g); g.connect(p); p.connect(air ? this.amb : this.sfx); this.live++; s.onended = () => { this.live--; this.voices.set(n, this.voices.get(n)! - 1); p.disconnect() }; s.start(); return s
  }
  private lastStep = new Map<string, number>(); private steps = 0
  /** a footfall: never the same clip twice running; one's own is always heard */
  step(n: string, v: number, rate: number, own: boolean, pan = 0) {
    const c = this.ctx, l = this.bufs.get(n) ?? this.bufs.get('step')
    if (!c || !l || c.state !== 'running' || (!own && this.steps >= 8)) return
    let i = Math.floor(Math.random() * l.length); if (i === this.lastStep.get(n) && l.length > 1) i = (i + 1 + Math.floor(Math.random() * (l.length - 1))) % l.length
    this.lastStep.set(n, i)
    const s = c.createBufferSource(), g = c.createGain(); s.buffer = l[i]; s.playbackRate.value = rate; g.gain.value = v
    let out: AudioNode = g; if (pan) { const p = c.createStereoPanner(); p.pan.value = Math.max(-0.8, Math.min(0.8, pan)); g.connect(p); out = p }
    s.connect(g); out.connect(this.sfx); this.steps++; s.onended = () => { this.steps--; out.disconnect() }; s.start()
  }
  /** how much of a sound at a place reaches the ear: full within a fifth of `reach`, then down to 0 at `reach`, squared (VLBattle.cpp PlayAt) */
  heard(x: number, y: number, reach: number) { const e = this.ear, t = (Math.hypot(x - e.x, y - e.y, e.pull) - 0.2 * reach) / (0.8 * reach); return t <= 0 ? 1 : t >= 1 ? 0 : (1 - t) ** 2 }
  /** to the left or the right of the view, -1 .. 1 */
  side(x: number, y: number, wide = 30) { const e = this.ear; return Math.max(-1, Math.min(1, ((x - e.x) * Math.cos(e.yaw) + (y - e.y) * Math.sin(e.yaw)) / wide)) }
  /** a sound at a place of the field; `reach`: how far it carries, if not its usual */
  at(n: string, x: number, y: number, v = 1, rate = 1, reach = REACH[n] ?? 45) {
    const f = this.heard(x, y, reach)
    if (v * f < 0.004) return
    this.play(n, v * f, rate, this.side(x, y, Math.max(14, reach * 0.5)))
  }
}
