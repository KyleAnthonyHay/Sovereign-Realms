// Full screen, with the keyboard kept for the game while it lasts: Ctrl + W, T, N (a browser's own), Esc and F5 then reach it as they
// do in the original. The lock is a Chromium browser's; the others go without. Ctrl + 1 to 6 reach a page at any time and are
// refused to the browser by it (tried in Chrome and Edge 159 on Windows); in the installed game's window so are Ctrl + W, T, N.
interface Keys { lock?: (codes?: string[]) => Promise<void>; unlock?: () => void }
const keys = () => (navigator as Navigator & { keyboard?: Keys }).keyboard
export const canFull = () => !!document.documentElement.requestFullscreen
export const isFull = () => !!document.fullscreenElement
export const keepsKeys = () => typeof keys()?.lock === 'function' && isSecureContext
/** the player's last word on it, kept: the original starts in full screen until he chooses the window */
export const wantsFull = () => { try { return localStorage.getItem('sr-window') !== '1' } catch { return true } }
export const choose = (on: boolean) => { try { if (on) localStorage.removeItem('sr-window'); else localStorage.setItem('sr-window', '1') } catch { /* private window */ } return full(on) }
export async function full(on: boolean): Promise<void> {
  try {
    if (!on) { keys()?.unlock?.(); if (isFull()) await document.exitFullscreen(); return }
    if (!isFull()) await document.documentElement.requestFullscreen({ navigationUI: 'hide' })
    if (isSecureContext) await keys()?.lock?.()
  } catch { /* the browser said no: it stays a window */ }
}
