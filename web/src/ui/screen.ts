// Full screen, with the keyboard kept for the game while it lasts: Ctrl + 1 to 6 (a browser's tabs), Ctrl + W, Esc and F5 then
// reach it as they do in the original. The lock is a Chromium browser's; the others go without.
interface Keys { lock?: (codes?: string[]) => Promise<void>; unlock?: () => void }
const keys = () => (navigator as Navigator & { keyboard?: Keys }).keyboard
export const canFull = () => !!document.documentElement.requestFullscreen
export const isFull = () => !!document.fullscreenElement
export const keepsKeys = () => typeof keys()?.lock === 'function' && isSecureContext
export async function full(on: boolean): Promise<void> {
  try {
    if (!on) { keys()?.unlock?.(); if (isFull()) await document.exitFullscreen(); return }
    if (!isFull()) await document.documentElement.requestFullscreen({ navigationUI: 'hide' })
    if (isSecureContext) await keys()?.lock?.()
  } catch { /* the browser said no: it stays a window */ }
}
