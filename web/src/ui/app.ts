// The game as an app of its own: installed from the browser it runs in a window without tabs or address (app.webmanifest), where
// it may be quit and its window sized as the original's. There is no service worker: browsers no longer ask for one, and so
// no old build can be kept by it.
interface Prompt extends Event { prompt(): Promise<{ outcome: string }> }
let asks: Prompt | null = null
/** told when the browser begins or ceases to offer it */
export const app = { onOffer: () => {} }
addEventListener('beforeinstallprompt', (e) => { e.preventDefault(); asks = e as Prompt; app.onOffer() })
addEventListener('appinstalled', () => { asks = null; app.onOffer() })
export const canInstall = () => !!asks
/** the browser's own question; true if the player said yes */
export async function install(): Promise<boolean> { const a = asks; asks = null; if (!a) return false; try { return (await a.prompt()).outcome === 'accepted' } catch { return false } finally { app.onOffer() } }

const shown = (m: string) => matchMedia(`(display-mode: ${m})`).matches
/** in a window of its own, without tabs */
// (asked at once: once the page itself is in full screen every window says "fullscreen")
export const apart = !document.fullscreenElement && (shown('standalone') || shown('minimal-ui') || shown('window-controls-overlay') || shown('fullscreen'))
/** may the page shut its window? What a script opened, and what has been nowhere else (HTML: "script-closable") */
export const canQuit = () => !!window.opener || history.length === 1
export function quitGame(cannot: () => void) { window.close(); setTimeout(cannot, 600) }

/** the original's window sizes (DisplaySizes: the usual ones that fit on the desktop with the title bar), in the screen's points */
const USUAL = [[1280, 720], [1600, 900], [1920, 1080], [1920, 1200], [2560, 1080], [2560, 1440], [2560, 1600], [3200, 1800], [3440, 1440], [3840, 2160], [5120, 1440], [5120, 2880]] as const
export const windowSizes = (w: number, h: number): (readonly [number, number])[] => { const l = USUAL.filter(([x, y]) => x <= w && y <= h - 100); return l.length ? l : [USUAL[0]] }
/** the next larger or smaller of them, from the size it has now; past the end the other end (StepResolution) */
export function stepSize(all: readonly (readonly [number, number])[], now: readonly [number, number], d: number): readonly [number, number] {
  const less = (a: readonly [number, number], b: readonly [number, number]) => (a[0] !== b[0] ? a[0] < b[0] : a[1] < b[1])
  return d > 0 ? all.find((s) => less(now, s)) ?? all[0] : [...all].reverse().find((s) => less(s, now)) ?? all[all.length - 1]
}
/** only a window without tabs lets itself be sized */
export const canSize = () => apart && !document.fullscreenElement
/** the size inside the frame, in the screen's points */
export const size = (): [number, number] => [Math.round(innerWidth * devicePixelRatio), Math.round(innerHeight * devicePixelRatio)]
export function sizeTo([w, h]: readonly [number, number]) { const k = devicePixelRatio; resizeTo(Math.round(w / k) + outerWidth - innerWidth, Math.round(h / k) + outerHeight - innerHeight) }
export const desktop = (): [number, number] => [Math.round(screen.width * devicePixelRatio), Math.round(screen.height * devicePixelRatio)]
