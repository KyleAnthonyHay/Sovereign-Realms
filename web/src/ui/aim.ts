// What stands round the crosshair of one played by hand: its ticks, the bar of the draw or the blow, the line of command
// mode, and the Spy's glass. After the original's VLHUDGame (DrawHeroBits) and VLSpyScope.
import type { Game } from '../game.ts'
import type { Unit } from '../sim/world.ts'
import { asset } from './dom.ts'

const ring = new Image(); ring.src = asset('scope.webp')
const smooth = (t: number) => { t = Math.min(1, Math.max(0, t)); return t * t * (3 - 2 * t) }

/** `k`: how far between two steps */
export function drawAim(c: CanvasRenderingContext2D, g: Game, u: Unit, W: number, H: number, k: number) {
  const U = g.set.scale || 1, glass = g.eye.glass, x = W / 2, y = H * g.eye.cross, first = g.eye.first
  if (g.eye.card) return
  if (glass > 0) scope(c, W, H, glass)
  if (glass < 0.5 && !g.led.freed) {
    const L = Math.max(3, Math.round((first ? 6 : 7) * U)), G = Math.max(2, Math.round((first ? 5 : 4) * U)), T = Math.max(1, Math.round((first ? 1.5 : 2) * U)), X = Math.round(x), Y = Math.round(y), h = Math.floor(T / 2)
    const all = [[X - G - L, Y - h, L, T], [X + G, Y - h, L, T], [X - h, Y - G - L, T, L], [X - h, Y + G, T, L]]
    if (first) { c.fillStyle = 'rgba(0,0,0,.4)'; for (const [a, b, w, d] of all) c.fillRect(a - 1, b - 1, w + 2, d + 2) }
    c.fillStyle = 'rgba(255,247,224,.85)'; for (const [a, b, w, d] of all) c.fillRect(a, b, w, d)
  }
  // how far the bow is drawn, or how soon the next blow follows on
  const now = g.world.hands.fill(u), was = fills.u === u.id ? fills.was : now
  if (fills.tick !== g.world.tick || fills.u !== u.id) { fills.was = fills.u === u.id ? fills.now : now; fills.now = now; fills.tick = g.world.tick; fills.u = u.id }
  if (now >= 0 && glass < 0.5) {
    const full = now >= 1, f = full ? 1 : was >= 0 && was < now ? was + (now - was) * k : now, w = Math.round(64 * U), h = Math.max(3, Math.round(5 * U)), X = Math.round(x - w / 2), Y = Math.round(y + 11 * U + 8 * U), p = full ? 0.5 + 0.5 * Math.sin(performance.now() * 0.009) : 0
    const ready = `rgb(${Math.round(127 + 31 * p)},${Math.round(197 + 58 * p)},${Math.round(82 + 58 * p)})`
    c.fillStyle = 'rgba(0,0,0,.55)'; c.fillRect(X - 1, Y - 1, w + 2, h + 2)
    c.fillStyle = full ? ready : 'rgba(255,255,255,.92)'; c.fillRect(X, Y, Math.round(w * f), h)
    c.strokeStyle = full ? (u.bow === 3 ? '#ece4cf' : '#7fc552') : 'rgba(169,161,139,.9)'; c.lineWidth = 1; c.strokeRect(X - 0.5, Y - 0.5, w + 1, h + 1)
    const T = Math.max(1, Math.round(2 * U)); c.fillStyle = full ? ready : 'rgba(255,255,255,.6)'; c.fillRect(X + w - T, Y - 3 * U, T, h + 6 * U)
    if (full) { const s = Math.max(2, 2 * U), t = Y + h + 5 * U; for (let i = 0; i < 3; i++) c.fillRect(x - s * (4 - i), t + s * i, s, s); for (let i = 0; i < 5; i++) c.fillRect(x - s * (1 - i), t + s * (3 - i), s, s) }
  }
  const m = g.led.hint
  if (m && glass < 0.5) {
    c.font = `400 ${13 * U}px Roboto`; c.textAlign = 'center'; const w = c.measureText(m.text).width + 16 * U, h = 22 * U, Y = y + 34 * U
    c.fillStyle = 'rgba(17,18,14,.78)'; c.beginPath(); c.roundRect(x - w / 2, Y, w, h, 5 * U); c.fill(); c.strokeStyle = 'rgba(196,152,66,.4)'; c.lineWidth = 1; c.stroke()
    c.fillStyle = m.bad ? '#ec9a86' : '#f0b440'; c.fillText(m.text, x, Y + 15.5 * U)
  }
  // at the altar, a third of the way up
  const line = u.praying ? '' : g.led.altar ? 'Pray at the incense altar' : ''
  if (line) {
    c.font = `700 ${14 * U}px Roboto`; c.textAlign = 'left'; const w = c.measureText(line).width, all = w + 62 * U, X = x - all / 2, Y = H * 0.68
    c.fillStyle = 'rgba(17,18,14,.82)'; c.beginPath(); c.roundRect(X, Y, all, 30 * U, 7 * U); c.fill(); c.strokeStyle = 'rgba(196,152,66,.55)'; c.lineWidth = 1; c.stroke()
    c.beginPath(); c.roundRect(X + 9 * U, Y + 6 * U, 34 * U, 18 * U, 3 * U); c.stroke(); c.fillStyle = '#f0b440'; c.font = `700 ${11 * U}px Roboto`; c.fillText('RMB', X + 14 * U, Y + 19 * U)
    c.fillStyle = '#ece4cf'; c.font = `700 ${14 * U}px Roboto`; c.fillText(line, X + 52 * U, Y + 20 * U)
  }
}
const fills = { u: 0, tick: -1, was: -1, now: -1 }

/** the glass at his eye: the ring comes in from outside the screen, black round it, fine gold marks once it is there */
function scope(c: CanvasRenderingContext2D, W: number, H: number, raise: number) {
  const q = smooth(raise), far = Math.max(0.5 * Math.hypot(W / H, 1) * 1.02, 0.468), R = (far + (0.468 - far) * (1 - (1 - q) ** 2)) * H, X = W / 2, Y = H / 2, S = R * 0.5 / 0.468
  c.fillStyle = '#000'
  if (X - S > 0) { c.fillRect(0, 0, X - S + 0.5, H); c.fillRect(X + S - 0.5, 0, X - S + 1, H) }
  if (Y - S > 0) { c.fillRect(X - S, 0, S * 2, Y - S + 0.5); c.fillRect(X - S, Y + S - 0.5, S * 2, Y - S + 1) }
  if (ring.complete && ring.naturalWidth) for (const [a, b] of [[1, 1], [-1, 1], [1, -1], [-1, -1]]) { c.save(); c.translate(X, Y); c.scale(a, b); c.drawImage(ring, -0.25, -0.25, S + 0.25, S + 0.25); c.restore() }
  // a little dark towards the rim, and the colours just parting there, as in any old lens
  const v = c.createRadialGradient(X, Y, R * 0.62, X, Y, R); v.addColorStop(0, 'rgba(0,0,0,0)'); v.addColorStop(0.86, 'rgba(8,4,0,.2)'); v.addColorStop(1, 'rgba(0,0,0,.42)'); c.fillStyle = v; c.beginPath(); c.arc(X, Y, R, 0, 7); c.fill()
  const A = Math.min(1, Math.max(0, (q - 0.7) / 0.3))
  if (A <= 0) return
  const T = Math.max(1, Math.round(H / 540)), h = Math.floor(T / 2), i = Math.round(R * 0.895), o = Math.round(R * 0.965), G = Math.max(2, Math.round(H * 0.0055)), L = Math.max(3, Math.round(H * 0.0125)), x = Math.round(X), y = Math.round(Y)
  const all = [[x - h, y - o, T, o - i], [x - h, y + i, T, o - i], [x - o, y - h, o - i, T], [x + i, y - h, o - i, T], [x - h, y - G - L, T, L], [x - h, y + G, T, L], [x - G - L, y - h, L, T], [x + G, y - h, L, T]]
  c.fillStyle = `rgba(0,0,0,${0.28 * A})`; for (const [a, b, w, d] of all) c.fillRect(a - 1, b - 1, w + 2, d + 2)
  c.fillStyle = `rgba(245,199,77,${0.92 * A})`; for (const [a, b, w, d] of all) c.fillRect(a, b, w, d)
}
