// How many frames a second are drawn. The original (UVLGraphics::UpdateFrameCap): 60 at most, 30 while a menu is up, 15 while
// the game's window is not the one in front; the last two save heat and battery, and not in a match between players.
// A page is called once for each picture of the screen and can only leave some of them out: never more than the screen shows,
// never torn (the original's VSync, always on).
export const FRAMES = [30, 60, 120, 0] as const
export type Frames = (typeof FRAMES)[number]

export class Pace {
  /** the player's own limit, 0: every picture of the screen */
  most: number = 60
  private due = 0; private last = -1; private screen = 1000 / 60; private near = 1e9; private seen = 0
  /** how many a second now, 0: all */
  static cap(most: number, menu: boolean, front: boolean, online: boolean) { const at = online ? 0 : !front ? 15 : menu ? 30 : 0; return at && (!most || at < most) ? at : most }
  /** is this one of the screen's pictures (its time, ms) to be drawn? */
  take(t: number, cap: number): boolean {
    // (how long the screen's own picture stands: the shortest gap of the last half a second)
    if (this.last >= 0) { const d = t - this.last; if (d > 2) this.near = Math.min(this.near, d); if (++this.seen >= 30) { if (this.near < 50) this.screen = this.near; this.near = 1e9; this.seen = 0 } }
    this.last = t
    const each = cap ? 1000 / cap : 0
    // (as fast as the screen, or nearly: all of them, or one would be dropped now and then for a hair's breadth)
    if (each <= this.screen * 1.1) { this.due = t; return true }
    if (t < this.due - this.screen / 2) return false
    this.due = Math.max(this.due + each, t + each - this.screen / 2); return true
  }
}
