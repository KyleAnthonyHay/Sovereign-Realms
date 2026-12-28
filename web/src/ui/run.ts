// King David's run on the loading screen: the original's own rules and paint, step for step (VLRunnerGdi.inl: FRunner, FPainter;
// VLLoadingArt.inl). Nothing here knows the page: a worker draws it (run.worker.ts), so that it runs on while the land is made ready.

/** sheet places of the things in his way: rock, barrel, stakes, arrow, crow (two wing beats) */
const PROPS = [[0, 26, 18], [28, 22, 28], [52, 30, 32], [84, 32, 10], [118, 30, 20], [150, 30, 20]] as const
const ROCK = 0, BARREL = 1, STAKES = 2, ARROW = 3, CROW = 4
/** his box a frame, in sheet pixels from his place: behind, ahead, from, to; running and crouched */
const HIT = [[44, 23, 2, 111], [36, 19, 2, 109], [27, 20, 2, 111], [32, 17, 10, 113], [45, 22, 1, 110], [35, 20, 1, 108], [32, 20, 1, 111], [34, 17, 6, 114]]
const LOW = [[13, 14, 0, 76], [23, 19, 0, 73], [14, 9, 0, 73], [23, 16, 0, 73], [8, 19, 0, 73], [14, 6, 0, 71], [8, 0, 0, 72], [19, 1, 0, 73]]
const BASE = 140, TOP = 320, GAIN = 4.5, JUMP = 365, PULL = 1110, DIVE = 3, BUFFER = 0.12, STUMBLE = 1, CROW_Y = 56, ARROW_Y = 9, CROW_V = 45, ARROW_V = 120, STEP = 1 / 120, CELL = 128, PIVOT = [84, 120]

interface Thing { kind: number; x: number; y: number; v: number }

export class Runner {
  things: Thing[] = []; scroll = 0; score = 0; best = 0; y = 0; stumble = 0; ducking = false
  /** the player has the reins: his first jump took them */
  player = false
  kingK = 2 / 3; propK = 5 / 6
  private last = -1; private run = 0; private phase = 0; private next = 0; private vy = 0; private asked = 0; private waiting = -1; private seed: number
  constructor(seed = 1, best = 0) { this.seed = seed >>> 0; this.best = best }
  private rand(a = 0, b = 1) { this.seed = (Math.imul(this.seed, 196314165) + 907633515) >>> 0; return a + (b - a) * ((this.seed >>> 8) / 16777216) }
  private w(k: number) { return PROPS[k][1] * this.propK }
  get frame() { return this.y > 0 ? 3 : Math.floor(this.phase) % 8 }
  advance(now: number, jumps: number, down: boolean, width: number, kx: number) {
    if (this.last < 0) { this.last = now; this.next = width * 0.45 }
    let left = Math.min(0.25, Math.max(0, now - this.last)); this.last = now
    if (jumps > 0) { if (!this.player) { this.player = true; this.score = 0 } this.asked = BUFFER }
    const auto = !this.player
    for (; left > 0; left -= STEP) this.step(Math.min(left, STEP), !auto && down, auto, width, kx)
  }
  private step(dt: number, down: boolean, auto: boolean, width: number, kx: number) {
    this.run += dt
    const v = Math.min(BASE + GAIN * this.run, TOP), T = this.things
    this.scroll += v * dt; this.score += v * dt * 0.1; this.phase = (this.phase + dt * 12 * Math.sqrt(v / BASE)) % 8
    this.stumble = Math.max(this.stumble - dt, 0); this.asked = Math.max(this.asked - dt, 0)
    for (let i = T.length - 1; i >= 0; i--) { const o = T[i]; o.x -= (v + o.v) * dt; if (o.x + this.w(o.kind) < -8) T.splice(i, 1) }
    this.next -= v * dt; if (this.next <= 0) this.spawn(v, width)
    let duck = down
    // (until a player takes the reins he sees to it himself)
    if (auto) for (const o of T) {
      const gap = o.x + this.w(o.kind) * 0.5 - (kx - 3)
      if (o.kind === CROW) duck ||= o.x < kx + 40 && o.x + this.w(o.kind) > kx - 35
      else if (this.y <= 0 && gap > -4 && gap <= (v + o.v) * (JUMP / PULL) + 2) this.asked = BUFFER
    }
    this.ducking = duck && this.y <= 0 && this.asked <= 0
    if (this.y <= 0 && this.asked > 0) { this.asked = 0; this.vy = JUMP; this.y = 0.01 }
    if (this.y > 0) { this.vy -= PULL * (duck ? DIVE : 1) * dt; this.y += this.vy * dt; if (this.y <= 0) this.y = this.vy = 0 }
    if (this.stumble <= 0) {
      const [back, front, foot, head] = (this.ducking ? LOW : HIT)[this.frame], K = this.kingK
      if (T.some((o) => o.x + 2 < kx + front * K && o.x + this.w(o.kind) - 2 > kx - back * K && o.y + 2 < this.y + head * K && o.y + PROPS[o.kind][2] * this.propK - 2 > this.y + foot * K)) {
        this.stumble = STUMBLE; if (this.player) this.best = Math.max(this.best, Math.floor(this.score)); this.score = 0; this.run = 0
      }
    } else if (this.player) this.score = 0
    if (this.player) this.best = Math.max(this.best, Math.floor(this.score))
  }
  private spawn(v: number, width: number) {
    const o: Thing = { kind: this.waiting, x: width + 8, y: 0, v: 0 }, r = this.waiting < 0 ? this.rand() : 0
    if (o.kind < 0) o.kind = r < 0.3 ? ROCK : r < 0.56 ? BARREL : r < 0.76 ? STAKES : r < 0.89 ? ARROW : CROW
    this.waiting = -1
    if (o.kind >= ARROW) {
      o.v = o.kind === ARROW ? ARROW_V : CROW_V; o.y = o.kind === ARROW ? ARROW_Y : CROW_Y + this.rand(0, 6)
      // (a fast thing does not reach him together with one before it)
      let room = 1e9; for (const q of this.things) room = Math.min(room, o.x - (q.x + this.w(q.kind)) - (o.v - q.v) * width / (v + o.v))
      if (room < v * 0.9) { this.waiting = o.kind; this.next = v * 0.9 - room + 1; return }
    }
    this.things.push(o); let wide = this.w(o.kind)
    if (o.kind === BARREL && this.rand() < 0.3) { this.things.push({ ...o, x: o.x + wide + 1 }); wide += wide + 1 }
    this.next = wide + v * this.rand(0.9, 2)
  }
}

export type Words = 'loading' | 'enter' | 'starting'
export interface Art { run: CanvasImageSource; crouch: CanvasImageSource; red: CanvasImageSource; redLow: CanvasImageSource; props: CanvasImageSource; emblem: CanvasImageSource }
type Ctx = CanvasRenderingContext2D | OffscreenCanvasRenderingContext2D
const hash = (x: number) => { x ^= x >>> 16; x = Math.imul(x, 0x7feb352d); x ^= x >>> 15; x = Math.imul(x, 0x846ca68b); return (x ^ (x >>> 16)) >>> 0 }
const clamp = (x: number, a: number, b: number) => Math.min(b, Math.max(a, x)), GRASS = 'rgb(107,143,46)', TURF = 'rgb(79,110,31)', SOIL = 'rgb(64,36,15)', DEEP = 'rgb(38,24,14)'

/** moves him on to `t` (seconds) and paints the picture, in the screen's own pixels. `wordsT`: since when the words are these; `done`: how far the loading is (0..1) */
export function paint(c: Ctx, W: number, H: number, art: Art, r: Runner, t: number, jumps: number, down: boolean, words: Words, wordsT: number, done: number) {
  const S = clamp(Math.round(H / 360), 1, 8), KS = clamp(Math.round(H / 540), 1, 8), PS = clamp(Math.round(H / 216), 1, 20) * 0.5, wide = W / S, ground = Math.round(H * 0.72), kx = Math.round(Math.max(wide * 0.25, 110))
  r.kingK = KS / S; r.propK = PS / S; r.advance(t, jumps, down, wide, kx)
  const box = (x: number, y: number, w: number, h: number, col: string) => { const X = Math.round(x), Y = Math.round(y); c.fillStyle = col; c.fillRect(X, Y, Math.round(x + w) - X, Math.round(y + h) - Y) }
  c.globalAlpha = 1; box(0, 0, W, H, 'rgb(11,18,32)')
  const band = Math.round(H * 0.3); box(0, band, W, ground - band, 'rgb(14,23,40)')
  for (let i = 0; i < 40; i++) {
    const h = hash((Math.imul(i, 2654435761) + 17) | 0)
    c.globalAlpha = ((h >>> 20) + Math.floor(t * 1.5)) % 7 === 0 ? 0.55 : 0.22
    box(Math.floor((h & 1023) / 1023 * wide * 0.5) * 2 * S, band + Math.floor((h >>> 10 & 255) / 255 * (ground - band - 60 * S) / (2 * S)) * 2 * S, 2 * S, 2 * S, 'rgb(120,140,180)')
  }
  c.globalAlpha = 1; c.imageSmoothingEnabled = true; c.imageSmoothingQuality = 'high'
  const E = Math.round(H * 0.21); c.drawImage(art.emblem, Math.round((W - E) / 2), Math.round(H * 0.055), E, E)
  // the ground goes by, its tufts with it
  const Z = 2 * S, at = Math.floor(r.scroll), first = Math.floor(at / 2), shift = (at % 2) * S
  box(0, ground, W, Z, TURF); box(0, ground + Z, W, Z, SOIL); box(0, ground + 2 * Z, W, H, DEEP)
  for (let i = 0; i <= Math.ceil(W / Z) + 1; i++) {
    const h = hash((first + i + 7919) | 0), x = i * Z - shift
    if (!(h & 7)) box(x, ground, Z, Z, GRASS)
    if (!(h >>> 3 & 15)) box(x, ground - Z, Z, Z, h >>> 20 & 1 ? GRASS : TURF)
    if (!(h >>> 7 & 7)) box(x, ground + Z, Z, Z, DEEP)
    if (!(h >>> 10 & 7)) box(x, ground + 2 * Z, Z, Z, SOIL)
  }
  c.imageSmoothingEnabled = false
  for (const o of r.things) { const [px, w, h] = PROPS[o.kind === CROW && (t * 6) % 2 >= 1 ? CROW + 1 : o.kind]; c.drawImage(art.props, px, 0, w, h, Math.floor(o.x * S / PS) * PS, ground - Math.round(o.y * S) - h * PS, w * PS, h * PS) }
  if (!(r.stumble > 0 && r.stumble < STUMBLE - 0.15 && r.stumble % 0.16 < 0.07)) {
    const red = r.stumble > STUMBLE - 0.15, sheet = r.ducking ? (red ? art.redLow : art.crouch) : red ? art.red : art.run
    c.drawImage(sheet, r.frame * CELL, 0, CELL, CELL, Math.round(kx * S) - PIVOT[0] * KS, ground - Math.round(r.y * S) - PIVOT[1] * KS, CELL * KS, CELL * KS)
  }
  // the words
  const line = Math.max(Math.round(H * 0.03), 10), y = ground + Z * 3 + H * 0.045
  const text = (s: string, px: number, bold: boolean, x: number, y: number, al: CanvasTextAlign, col: string, as = s) => {
    c.font = `${bold ? 700 : 400} ${Math.max(5, Math.round(px))}px Roboto, sans-serif`; c.textBaseline = 'top'; c.textAlign = 'left'; c.fillStyle = col
    c.fillText(s, Math.round(x - (al === 'left' ? 0 : c.measureText(as).width * (al === 'center' ? 0.5 : 1))), Math.round(y))
  }
  const gold = 'rgb(219,168,66)', dim = 'rgb(153,156,158)'
  if (words === 'loading') text('LOADING' + '...'.slice(0, Math.floor(t * 2.5) % 4), line, true, W / 2, y, 'center', gold, 'LOADING')
  else { if (words === 'enter') c.globalAlpha = 0.55 + 0.45 * Math.abs(Math.sin((t - wordsT) * 2.6)); text('PRESS ENTER TO PLAY', line * 1.15, true, W / 2, y, 'center', gold); c.globalAlpha = 1 }
  text(r.player ? 'Space / Up: jump      Down: duck' : 'Space or Up: take the reins. Jump what is on the ground, duck the crows.', line * 0.62, false, W / 2, y + line * 1.9, 'center', dim)
  const right = W - H * 0.045, top = band + H * 0.022, five = (n: number) => String(Math.floor(n)).padStart(5, '0')
  text(five(r.score), line * 1.1, true, right, top, 'right', r.player ? 'rgb(237,227,199)' : dim); if (r.best > 0) text(`BEST ${five(r.best)}`, line * 0.62, false, right, top + line * 1.5, 'right', dim)
  // (how far it is, a thin line at the foot: the web's own, for the first visit has much to fetch)
  if (done > 0 && done < 1 && words === 'loading') { const w = Math.round(H * 0.3), b = Math.max(2, Math.round(H * 0.003)); box((W - w) / 2, y + line * 3.4, w, b, 'rgb(38,44,58)'); box((W - w) / 2, y + line * 3.4, w * done, b, gold) }
}

/** the pictures made ready: his sheets again in red, for the moment he stumbles */
export function dress(run: ImageBitmap, crouch: ImageBitmap, props: ImageBitmap, emblem: ImageBitmap, blank: (w: number, h: number) => HTMLCanvasElement | OffscreenCanvas): Art {
  const red = (b: ImageBitmap) => { const e = blank(b.width, b.height), c = e.getContext('2d') as Ctx; c.drawImage(b, 0, 0); c.globalCompositeOperation = 'multiply'; c.fillStyle = 'rgb(255,89,77)'; c.fillRect(0, 0, b.width, b.height); c.globalCompositeOperation = 'destination-in'; c.drawImage(b, 0, 0); return e }
  return { run, crouch, props, emblem, red: red(run), redLow: red(crouch) }
}

/** the run itself, wherever it is drawn: told what the page tells it, it tells back the best score */
export type Say = { t: 'open'; canvas: OffscreenCanvas; urls: string[]; fonts: string[]; best: number; w: number; h: number } | { t: 'size'; w: number; h: number } | { t: 'jump' } | { t: 'down'; on: boolean } | { t: 'words'; words: Words } | { t: 'done'; f: number } | { t: 'close' }
export class Stage {
  private cv: OffscreenCanvas | HTMLCanvasElement | null = null; private c: Ctx | null = null; private art: Art | null = null; private r = new Runner(); private t0 = 0; private jumps = 0; private down = false; private words: Words = 'loading'; private wordsT = 0; private f = 0; private told = 0
  private tell: (best: number) => void; private blank: (w: number, h: number) => HTMLCanvasElement | OffscreenCanvas; private loop = 0
  constructor(tell: (best: number) => void, blank: (w: number, h: number) => HTMLCanvasElement | OffscreenCanvas) { this.tell = tell; this.blank = blank }
  async open(cv: OffscreenCanvas | HTMLCanvasElement, urls: string[], faces: string[], best: number, w: number, h: number) {
    const id = ++this.loop
    this.cv = cv; cv.width = w; cv.height = h; this.c = cv.getContext('2d') as Ctx; this.r = new Runner((Date.now() ^ (performance.now() * 1000)) >>> 0, best); this.told = best; this.t0 = performance.now(); this.jumps = 0; this.down = false; this.words = 'loading'; this.f = 0
    this.c.fillStyle = 'rgb(11,18,32)'; this.c.fillRect(0, 0, w, h)
    if (!this.art) {
      const fonts = (self as unknown as { fonts?: FontFaceSet }).fonts
      if (fonts) faces.forEach((u, i) => void new FontFace('Roboto', `url(${u})`, { weight: i ? '700' : '400' }).load().then((f) => fonts.add(f)).catch(() => { /* another face serves */ }))
      const [a, b, p, e] = await Promise.all(urls.map(async (u) => createImageBitmap(await (await fetch(u)).blob())))
      this.art = dress(a, b, p, e, this.blank)
    }
    const go = () => { if (this.loop !== id) return; this.frame(); requestAnimationFrame(go) }
    go()
  }
  private frame() {
    const t = (performance.now() - this.t0) / 1000, cv = this.cv!; paint(this.c!, cv.width, cv.height, this.art!, this.r, t, this.jumps, this.down, this.words, this.wordsT, this.f); this.jumps = 0
    if (this.r.best > this.told) { this.told = this.r.best; this.tell(this.told) }
  }
  hear(m: Say) {
    if (m.t === 'open') void this.open(m.canvas, m.urls, m.fonts, m.best, m.w, m.h)
    else if (m.t === 'size' && this.cv) { this.cv.width = m.w; this.cv.height = m.h } else if (m.t === 'jump') this.jumps++; else if (m.t === 'down') this.down = m.on
    else if (m.t === 'words') { this.words = m.words; this.wordsT = (performance.now() - this.t0) / 1000 } else if (m.t === 'done') this.f = m.f; else if (m.t === 'close') this.loop++
  }
}
