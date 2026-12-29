// Battles kept in the browser: the state as it was (net/snapshot.ts), and beside it the seed and every order given, from which
// the same battle can be run again should the state not be readable.
import type { Log, Setup } from '../net/link.ts'
import { SNAP, flat, pack, type Snap } from '../net/snapshot.ts'

/** goes up whenever the rules of the battle change: an older one would no longer run the same from its beginning (its state can still be gone on with) */
export const RULES_AGE = 7
export interface Kept {
  id: string; age: number; at: number; setup: Setup; log: Log; steps: number; sum: number
  /** what only this player's screen knows: platoons, formations, where he looked, the hour */
  platoons: [number, number][]; forms: [number, number][]; fleets: [number, number][]; eye: [number, number, number, number]; shift: number
  about: string
  /** what he had, for the list of saves */
  gold?: number; food?: number; troops?: number
  /** the state itself, packed, and the form it is in; `cut`: the orders do not reach back to the beginning (it was gone on with under newer rules) */
  snap?: Uint8Array; form?: number; cut?: boolean
  /** whom he had in hand and how he looked past him, and whom he had chosen */
  mine?: Mine
}
export interface Mine { led: number; last?: number; backPose?: number[]; look: number[]; first: boolean; from: { x: number; y: number; yaw: number; z?: number } | null; sel: number[]; ships: number[]; bld: number }
/** why it cannot be loaded, in the original's words (VLSave.cpp, ProblemOf), or null */
export const problem = (k: Kept): string | null => k.age > RULES_AGE || (k.form ?? 0) > SNAP ? 'Saved by a newer version of the game' : k.age === RULES_AGE && !k.cut || k.snap && k.form === SNAP ? null : 'Saved by an older version: it can no longer be loaded'
let base: Promise<IDBDatabase> | null = null
const open = () => (base ??= new Promise((yes, no) => { const q = indexedDB.open('sovereign-realms', 1); q.onupgradeneeded = () => { q.result.createObjectStore('battles', { keyPath: 'id' }) }; q.onsuccess = () => yes(q.result); q.onerror = () => { base = null; no(q.error ?? new Error('no store')) } }))
const run = async <T>(mode: IDBTransactionMode, f: (s: IDBObjectStore) => IDBRequest<T>) => { const d = await open(); return new Promise<T>((yes, no) => { const t = d.transaction('battles', mode), q = f(t.objectStore('battles')); t.oncomplete = () => yes(q.result); t.onerror = t.onabort = () => no(t.error ?? new Error('not kept')) }) }
/** as the original: five slots, the quicksave, the autosave */
export const AUTO = 'auto', QUICK = 'quick', SLOTS = ['slot1', 'slot2', 'slot3', 'slot4', 'slot5']
/** `now`: the page is being left, there is no time to pack it */
export async function keep(k: Kept, state: Snap | null = null, now = false) {
  if (state) { k.form = state.v; k.snap = now ? flat(state) : await packed(state) }
  await run('readwrite', (s) => s.put(k))
}
let packer: Worker | null | undefined, last: Promise<unknown> = Promise.resolve()
function packed(s: Snap): Promise<Uint8Array> {
  // (a thread of its own does it, one after the other; without one, here)
  if (packer === undefined) try { packer = new Worker(new URL('../net/snapshot.worker.ts', import.meta.url), { type: 'module' }) } catch { packer = null }
  const w = packer; if (!w) return pack(s)
  const mine = last.then(() => new Promise<Uint8Array>((yes) => {
    const here = () => { packer = null; yes(pack(s)) }
    w.onmessage = (e: MessageEvent<Uint8Array | null>) => { if (e.data) yes(e.data); else here() }; w.onerror = here
    if (packer) w.postMessage(s); else here()
  }))
  last = mine.catch(() => {}); return mine
}
export const drop = (id: string) => run('readwrite', (s) => s.delete(id))
/** newest first; those that cannot be loaded any more stay, until he deletes them himself */
export async function kept(): Promise<Kept[]> {
  try {
    const l = await run<Kept[]>('readonly', (s) => s.getAll() as IDBRequest<Kept[]>)
    const out = l.sort((a, b) => b.at - a.at)
    // (kept before there were slots: into the free ones, the newest first)
    for (const k of out) if (/^\d+$/.test(k.id)) { const free = SLOTS.find((s) => !out.some((q) => q.id === s)), old = k.id; if (free) { k.id = free; await keep(k) } void drop(old) }
    return out.filter((k) => !/^\d+$/.test(k.id))
  } catch { return [] }
}
