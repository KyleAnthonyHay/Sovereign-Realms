// The soundtrack: eleven songs, one after another, streamed by one audio element (a song decoded whole would be 80 MB).
// The rules are the original's (VLGameMode.cpp NextSong, SetMusicPick, StartSong): Auto begins at a song picked by chance and
// goes down the list; Select song plays the chosen one, can be paused and sought, and goes on down the list from it.
const BASE = import.meta.env.BASE_URL
export interface Song { title: string; s: number }
/** how loud a song is at a setting of 1 (the original's MusicVolume) */
const LOUD = 0.32

export class Music {
  songs: Song[] = []
  /** 0 = off: nothing plays, nothing is fetched */
  setting = 0.5
  select = false
  /** Select song: the song chosen (the one kept) */
  choice = 0
  /** the song playing or on its way; before the first one: the one before it */
  song = -1
  /** a song has begun (it may be paused) */
  playing = false
  paused = false
  loading = false
  /** told when anything the panel shows has changed */
  onChange: () => void = () => {}
  /** told when the mode or the song chosen is to be kept */
  onKeep: () => void = () => {}
  /** a room's own song: which, and when it began by this page's clock (performance.now()) */
  private room: { song: number; at: number } | null = null
  private shared = false
  private el: HTMLAudioElement | null = null
  private ctx: AudioContext | null = null
  private gain: GainNode | null = null
  private master = 1
  private fails = 0
  private held = false          // (the browser would not let it start yet: the next click does)

  constructor() {
    void fetch(BASE + 'audio/music/list.json').then((r) => r.json()).then((l: Song[]) => { this.songs = l; if (this.song < 0) this.song = Math.floor(Math.random() * l.length) - 1; this.onChange(); if (this.ctx) this.next() }).catch(() => { /* no soundtrack in this build */ })
  }
  get count() { return this.songs.length }
  title(i: number) { return this.songs[i]?.title ?? `Song ${i + 1}` }
  length(i: number) { const d = this.el && this.playing && i === this.song ? this.el.duration : NaN; return Number.isFinite(d) && d > 1 ? d : this.songs[i]?.s ?? 0 }
  /** the one the panel shows: the song playing, or the chosen one on its way */
  get shown() { return this.playing || this.loading ? Math.max(0, this.song) : this.select ? this.choice : Math.max(0, this.song) }
  get position() { return this.el && this.playing ? this.el.currentTime : 0 }

  /** the page may sound now (a click or a key came) */
  attach(ctx: AudioContext) {
    if (this.ctx) { if (this.held) { this.held = false; this.go() } return }
    this.ctx = ctx
    const el = this.el = new Audio(); el.preload = 'none'
    const g = this.gain = ctx.createGain(); g.gain.value = 0
    // (past the battle's limiter: a volley must not make the song pump)
    ctx.createMediaElementSource(el).connect(g); g.connect(ctx.destination)
    el.addEventListener('ended', () => this.over())
    el.addEventListener('error', () => { if (!el.getAttribute('src')) return; this.loading = this.playing = false; if (++this.fails < Math.max(1, this.count)) { if (this.select) this.choice = (this.choice + 1) % this.count; this.next() } this.onChange() })
    el.addEventListener('playing', () => { if (this.loading) { this.loading = false; this.playing = true; this.fails = 0; this.onChange() } })
    if (this.count) this.next()
  }
  /** the master volume, and the music's own (0..1) */
  volume(master: number, setting: number) {
    this.master = master
    const was = this.setting; this.setting = Math.min(1, Math.max(0, setting))
    if (this.setting <= 0) { if (was > 0) this.stop(); return }
    if (this.playing || this.loading) this.level(0.05)
    else if (this.ctx) this.next(true)         // (turned on: a song starts now)
  }
  private level(tau: number) { if (this.gain && this.ctx) this.gain.gain.setTargetAtTime(LOUD * this.setting * this.master, this.ctx.currentTime, tau) }
  private stop() {
    const el = this.el; this.playing = this.loading = this.paused = this.held = false
    if (el) { el.pause(); el.removeAttribute('src'); el.load() }
    this.onChange()
  }
  private over() {
    if (this.setting <= 0 || this.paused) return
    this.playing = false
    if (this.shared && !this.select) { this.onChange(); return }       // (the room's next song is told by the room)
    if (this.select) { this.choice = (Math.max(0, this.song) + 1) % this.count; this.onKeep() }
    this.next()
  }
  /** the next song: at once and with a short fade when the player asked for it */
  private next(now = false) {
    if (this.setting <= 0 || !this.el || !this.count) return
    let from = 0
    if (!this.select && this.shared) {
      const r = this.room; if (!r) return                               // (until the room has told its song: nothing)
      this.song = r.song; from = Math.max(0, (performance.now() - r.at) / 1000)
      if (from >= this.length(r.song) - 1) from = 0
    } else this.song = this.select ? Math.min(this.count - 1, Math.max(0, this.choice)) : (this.song + 1) % this.count
    this.start(now ? 0.35 : from > 1 ? 1 : 3, from)
  }
  private start(fade: number, from: number) {
    const el = this.el!, g = this.gain!, t = this.ctx!.currentTime
    this.paused = false; this.playing = false; this.loading = true
    el.src = `${BASE}audio/music/${this.song + 1}.m4a`
    if (from > 0) el.currentTime = from
    g.gain.cancelScheduledValues(t); g.gain.setValueAtTime(0, t); g.gain.linearRampToValueAtTime(LOUD * this.setting * this.master, t + fade)
    this.go(); this.onChange()
  }
  private go() { void this.el?.play().catch((e: unknown) => { if ((e as { name?: string })?.name === 'NotAllowedError') this.held = true }) }

  /** Auto (-1) or a song of the list */
  pick(i: number) {
    const was = this.select
    this.select = i >= 0
    if (this.select) this.choice = Math.min(this.count - 1, Math.max(0, i))
    this.onKeep()
    if (!this.select) {
      // the song playing goes on and the soundtrack follows it in turn; in a room: back to the room's song
      this.pause(false)
      if (this.shared && this.room && (this.room.song !== this.song || !this.playing)) this.next()
      this.onChange(); return
    }
    if (this.setting <= 0) { this.onChange(); return }                   // (off: the choice is kept for when it is turned on)
    if (this.choice === this.song && this.playing) {
      if (was) { if (this.paused) this.pause(false); else this.seek(0) }   // (the row of the song playing: from its start)
      this.onChange(); return
    }
    this.fails = 0; this.next(true)
  }
  step(dir: number) { const n = this.count; if (n) this.pick((((this.select ? this.choice : Math.max(this.song, 0)) + (dir < 0 ? -1 : 1)) % n + n) % n) }
  pause(on: boolean) {
    on = on && this.select && this.playing
    if (on === this.paused || !this.el) return
    this.paused = on
    if (on) this.el.pause(); else this.go()
    this.onChange()
  }
  seek(s: number) {
    if (!this.playing || !this.select || !this.el) return
    const L = this.length(this.song)
    this.el.currentTime = Math.min(Math.max(0, s), L > 1 ? L - 0.5 : 0)
    this.onChange()
  }
  /** a room shares one soundtrack: its song and how long ago it began; null when the room is left */
  net(r: { song: number; ago: number } | null) {
    this.shared = !!r; this.room = r ? { song: r.song, at: performance.now() - r.ago } : null
    if (!r || this.select || this.setting <= 0 || !this.ctx) return
    if (r.song !== this.song || !this.playing || Math.abs(this.position - r.ago / 1000) > 3) this.next()
  }
}
