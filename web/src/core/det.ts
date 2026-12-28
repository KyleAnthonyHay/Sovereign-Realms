// Sines and roots that come out the same to the last bit in every browser. Players of one battle each run it for
// themselves from the same orders, so nothing in src/sim or src/core/nav.ts may call Math.sin and its kin: only
// + - * / and Math.sqrt are exact by the standard.
const PI = Math.PI, TAU = PI * 2, H = PI / 2
export const sq = (a: number) => a * a
export const hyp = (a: number, b: number, c = 0) => Math.sqrt(a * a + b * b + c * c)
export function sin(a: number): number {
  a -= Math.floor(a / TAU + 0.5) * TAU                          // -pi .. pi
  if (a > H) a = PI - a; else if (a < -H) a = -PI - a
  const s = a * a
  return a * (1 + s * (-1 / 6 + s * (1 / 120 + s * (-1 / 5040 + s * (1 / 362880 + s * (-1 / 39916800 + s / 6227020800))))))
}
export const cos = (a: number) => sin(a + H)
export function atan2(y: number, x: number): number {
  const ax = Math.abs(x), ay = Math.abs(y), hi = Math.max(ax, ay)
  if (hi === 0) return 0
  let t = Math.min(ax, ay) / hi, add = 0
  if (t > 0.41421356237309503) { t = (t - 1) / (t + 1); add = PI / 4 }          // |t| <= tan(pi/8)
  const s = t * t
  let r = add + t * (1 + s * (-1 / 3 + s * (1 / 5 + s * (-1 / 7 + s * (1 / 9 + s * (-1 / 11 + s * (1 / 13 + s * (-1 / 15 + s * (1 / 17 - s / 19)))))))))
  if (ay > ax) r = H - r
  if (x < 0) r = PI - r
  return y < 0 ? -r : r
}
