// Sounds: short ones placed on the field by where the eye looks, and the island's own voices looping under them.
const BASE = import.meta.env.BASE_URL
export interface Volumes { master: number; sfx: number; ambience: number }
export class Sound {
  private ctx: AudioContext | null = null
  private bufs = new Map<string, AudioBuffer[]>()
  private master!: GainNode; private sfx!: GainNode; private amb!: GainNode
  private loops = new Map<string, GainNode>()
  private last = new Map<string, number>()
  private live = 0
  private voices = new Map<string, number>()
  vol: Volumes = { master: 0.8, sfx: 0.9, ambience: 0.6 }
  ear = { x: 0, y: 0, span: 60, yaw: 0 }

  /** browsers only let sound start after a click or a key */
  async wake() {
    if (this.ctx) { if (this.ctx.state === 'suspended') void this.ctx.resume(); return }
    const c = (this.ctx = new AudioContext())
    this.master = c.createGain(); this.sfx = c.createGain(); this.amb = c.createGain()
    const lim = c.createDynamicsCompressor(); lim.threshold.value = -14; lim.ratio.value = 6
    this.sfx.connect(this.master); this.amb.connect(this.master); this.master.connect(lim); lim.connect(c.destination); this.apply()
    const list = (await (await fetch(BASE + 'audio/list.json')).json()) as Record<string, number>
    await Promise.all(Object.entries(list).map(async ([n, k]) => {
      const all = await Promise.all(Array.from({ length: k }, async (_, i) => { try { return await c.decodeAudioData(await (await fetch(`${BASE}audio/${n}${i + 1}.m4a`)).arrayBuffer()) } catch { return null } }))
      const ok = all.filter((b): b is AudioBuffer => !!b)
      if (ok.length) this.bufs.set(n, ok)
    }))
    for (const n of ['ambient', 'wind', 'river', 'coast', 'march', 'boat', 'night', 'roll']) this.loop(n)
  }
  set(v: Partial<Volumes>) { Object.assign(this.vol, v); this.apply() }
  private apply() { if (!this.ctx) return; const t = this.ctx.currentTime; this.master.gain.setTargetAtTime(this.vol.master, t, 0.05); this.sfx.gain.setTargetAtTime(this.vol.sfx, t, 0.05); this.amb.gain.setTargetAtTime(this.vol.ambience, t, 0.05) }
  private loop(n: string) {
    const b = this.bufs.get(n)?.[0], c = this.ctx
    if (!b || !c) return
    const g = c.createGain(); g.gain.value = 0; g.connect(this.amb); this.loops.set(n, g)
    // (two copies half a length apart fade into each other: no seam)
    const L = b.duration, F = Math.min(2, L / 4)
    const go = (at: number) => { const s = c.createBufferSource(), e = c.createGain(); s.buffer = b; s.connect(e); e.connect(g); e.gain.setValueAtTime(0, at); e.gain.linearRampToValueAtTime(1, at + F); e.gain.setValueAtTime(1, at + L - F); e.gain.linearRampToValueAtTime(0, at + L); s.start(at); s.onended = () => e.disconnect(); setTimeout(() => go(at + L - F), Math.max(0, (at + L - F - c.currentTime - 0.5) * 1000)) }
    go(c.currentTime + 0.05)
  }
  level(n: string, v: number) { const g = this.loops.get(n); if (g && this.ctx) g.gain.setTargetAtTime(v, this.ctx.currentTime, 0.6) }

  play(n: string, v = 1, rate = 1, pan = 0) {
    const c = this.ctx, l = this.bufs.get(n)
    if (!c || !l || c.state !== 'running' || this.live >= 24) return
    const t = c.currentTime, was = this.last.get(n) ?? -9
    const count = this.voices.get(n) ?? 0
    const battle = /^(hit|swing|bow|arrow|death|collapse|hammer|catapult|cannon)/.test(n)
    if (t - was < (battle ? .085 : .035) || count >= (battle ? 3 : 5) || (battle && this.live >= 18)) return
    this.voices.set(n, count + 1)
    this.last.set(n, t)
    const s = c.createBufferSource(), g = c.createGain(), p = c.createStereoPanner()
    s.buffer = l[Math.floor(Math.random() * l.length)]; s.playbackRate.value = rate * (0.94 + Math.random() * 0.12); g.gain.value = battle ? v / Math.sqrt(1 + count * .65) : v; p.pan.value = Math.max(-0.8, Math.min(0.8, pan))
    s.connect(g); g.connect(p); p.connect(this.sfx); this.live++; s.onended = () => { this.live--; this.voices.set(n, this.voices.get(n)! - 1); p.disconnect() }; s.start()
  }
  private lastStep = new Map<string, number>(); private steps = 0
  /** a footfall: never the same clip twice running; one's own is always heard */
  step(n: string, v: number, rate: number, own: boolean) {
    const c = this.ctx, l = this.bufs.get(n) ?? this.bufs.get('step')
    if (!c || !l || c.state !== 'running' || (!own && this.steps >= 8)) return
    let i = Math.floor(Math.random() * l.length); if (i === this.lastStep.get(n) && l.length > 1) i = (i + 1 + Math.floor(Math.random() * (l.length - 1))) % l.length
    this.lastStep.set(n, i)
    const s = c.createBufferSource(), g = c.createGain(); s.buffer = l[i]; s.playbackRate.value = rate; g.gain.value = v
    s.connect(g); g.connect(this.sfx); this.steps++; s.onended = () => { this.steps--; g.disconnect() }; s.start()
  }
  at(n: string, x: number, y: number, v = 1, rate = 1) {
    const e = this.ear, dx = x - e.x, dy = y - e.y, d = Math.hypot(dx, dy), R = 40 + e.span * 0.8
    if (d > R) return
    const f = (1 - d / R) ** 1.4 * Math.min(1, 75 / (e.span + 15))
    if (f < 0.03) return
    this.play(n, v * f, rate, (dx * Math.cos(e.yaw) + dy * Math.sin(e.yaw)) / R)
  }
}
