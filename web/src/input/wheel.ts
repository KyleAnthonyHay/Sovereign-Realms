// What a wheel event is: notches of a mouse's wheel, or two fingers on a trackpad. Browsers do not say; the numbers tell.

export const isMac = () => /Mac/.test(navigator.userAgent)
/** what a browser has divided its count of the wheel by (a Mac's, and Firefox, leave it as it is) */
export const SCALE = () => /Firefox/.test(navigator.userAgent) || isMac() ? 1 : devicePixelRatio || 1
/** two fingers' way in notches: 50 pixels are one, and a flick is no more than one a frame (as the original takes the wheel) */
export const slid = (d: number) => Math.min(1, Math.max(-1, d / 50))

/** how many notches of a mouse's wheel an event stands for (out is more), or null: two fingers on a trackpad, or on a mouse with a smooth top (no
 *  browser tells those two apart): whole pixels, with three times as many of the old kind, however fast. Windows counts 120 to a notch (a part of
 *  it for the finest wheels), hands over several at once when it is spun fast, and Chrome divides that by the screen's scale (`scale`). A Mac sends
 *  each notch with more pixels, and more notches than there were, the faster it turns: there it is one, as in the original */
export function notches(e: { deltaX: number; deltaY: number; deltaMode: number; wheelDeltaY?: number }, scale = 1, mac = false): number | null {
  const own = e.wheelDeltaY ?? 0, d = e.deltaY, most = (n: number) => Math.min(4, Math.max(-4, n)), slow = Math.abs(d) / 4.000244140625
  if (mac && !e.deltaMode && d && (own && own % 120 === 0 && Math.abs(own + 3 * d) > 1 || !Number.isInteger(d) && Math.abs(slow - Math.round(slow)) < 1e-6)) return Math.sign(d)
  if (e.deltaX || own && !e.deltaMode && Math.abs(own + 3 * d) <= 1) return null
  if (!d) return 0
  if (e.deltaMode) return most(e.deltaMode === 1 ? d / 3 : d)
  return mac ? null : most(own ? Math.sign(d) * Math.abs(own) * scale / 120 : d * scale / 100)
}

/** a value on a spring that never swings past its goal: it sets off gently, and a second push while it moves adds to its speed instead of jerking it */
export class Spring {
  v = 0
  /** from `x` towards `goal`, `w` a second (about 2 / w seconds behind) */
  step(x: number, goal: number, w: number, dt: number) { const d = x - goal, a = this.v + w * d, k = Math.exp(-w * dt); this.v = (this.v - w * a * dt) * k; return goal + (d + a * dt) * k }
}
