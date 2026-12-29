// What a wheel event is: notches of a mouse's wheel, or two fingers on a trackpad. Browsers do not say; the numbers tell.

/** what a browser has divided its count of the wheel by (Firefox leaves it as it is) */
export const SCALE = () => /Firefox/.test(navigator.userAgent) ? 1 : devicePixelRatio || 1

/** how many notches of a mouse's wheel an event stands for (out is more), or null: two fingers. Windows counts 120 to a notch (a part of it for the
 *  finest wheels), hands over several at once when it is spun fast, and Chrome divides that by the screen's scale (`scale`); a Mac's wheel comes in
 *  steps of 4.000244, more of them the faster it turns; its trackpad in whole pixels, with three times as many of the old kind */
export function notches(e: { deltaX: number; deltaY: number; deltaMode: number; wheelDeltaY?: number }, scale = 1): number | null {
  const own = e.wheelDeltaY ?? 0, d = e.deltaY, most = (n: number) => Math.min(4, Math.max(-4, n))
  if (e.deltaX) return null
  if (!d) return 0
  if (e.deltaMode) return most(e.deltaMode === 1 ? d / 3 : d)
  const mac = Math.abs(d) / 4.000244140625
  if (!Number.isInteger(d) && Math.abs(mac - Math.round(mac)) < 1e-6) return Math.sign(d) * Math.min(3, 0.75 * Math.sqrt(mac))
  if (own === -3 * d && Math.abs(d) < 90) return null
  return most(own ? Math.sign(d) * Math.abs(own) * scale / 120 : d * scale / 100)
}

/** a value on a spring that never swings past its goal: it sets off gently, and a second push while it moves adds to its speed instead of jerking it */
export class Spring {
  v = 0
  /** from `x` towards `goal`, `w` a second (about 2 / w seconds behind) */
  step(x: number, goal: number, w: number, dt: number) { const d = x - goal, a = this.v + w * d, k = Math.exp(-w * dt); this.v = (this.v - w * a * dt) * k; return goal + (d + a * dt) * k }
}
