// Health bars as the original's (DrawHealthBars, VLStyle::Health): green, amber or red by the health on both sides, a light line on the
// upper third, the frame alone telling a foe's.
const mix = (a: readonly number[], b: readonly number[], t: number) => `rgb(${a.map((v, i) => Math.round((v + (b[i] - v) * t) * 255)).join()})`
const RED = [0.9, 0.12, 0.08], AMBER = [0.95, 0.75, 0.1], GREEN = [0.2, 0.9, 0.25]
const SHADES = Array.from({ length: 101 }, (_, i) => (i > 50 ? mix(AMBER, GREEN, (i - 50) / 50) : mix(RED, AMBER, i / 50)))
export const health = (f: number) => SHADES[Math.max(0, Math.min(100, Math.round(f * 100)))]
/** its lower edge at y, its middle at x */
export function healthBar(g: CanvasRenderingContext2D, x: number, y: number, w: number, h: number, f: number, foe: boolean) {
  const X = Math.round(x - w / 2), Y = Math.round(y - h), W = Math.round(w * Math.max(0, Math.min(1, f)))
  g.fillStyle = foe ? 'rgba(77,8,5,.92)' : 'rgba(5,8,18,.92)'; g.fillRect(X - 1, Y - 1, w + 2, h + 2)
  g.fillStyle = 'rgba(26,26,28,.9)'; g.fillRect(X, Y, w, h)
  g.fillStyle = health(f); g.fillRect(X, Y, W, h)
  g.fillStyle = 'rgba(255,255,255,.25)'; g.fillRect(X, Y, W, Math.max(1, Math.round(h * 0.3)))
}
