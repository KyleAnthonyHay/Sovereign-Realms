// Battles kept in the browser: not the state, but the seed and every order given, from which the same battle runs again.
import type { Log, Setup } from '../net/link.ts'

/** goes up whenever the rules of the battle change: an older one would no longer run the same */
export const RULES_AGE = 1
export interface Kept {
  id: string; age: number; at: number; setup: Setup; log: Log; steps: number; sum: number
  /** what only this player's screen knows: platoons, formations, where he looked, the hour */
  platoons: [number, number][]; forms: [number, number][]; fleets: [number, number][]; eye: [number, number, number, number]; shift: number
  about: string
  /** what he had, for the list of saves */
  gold?: number; food?: number; troops?: number
}
let base: Promise<IDBDatabase> | null = null
const open = () => (base ??= new Promise((yes, no) => { const q = indexedDB.open('sovereign-realms', 1); q.onupgradeneeded = () => { q.result.createObjectStore('battles', { keyPath: 'id' }) }; q.onsuccess = () => yes(q.result); q.onerror = () => { base = null; no(q.error ?? new Error('no store')) } }))
const run = async <T>(mode: IDBTransactionMode, f: (s: IDBObjectStore) => IDBRequest<T>) => { const d = await open(); return new Promise<T>((yes, no) => { const t = d.transaction('battles', mode), q = f(t.objectStore('battles')); t.oncomplete = () => yes(q.result); t.onerror = t.onabort = () => no(t.error ?? new Error('not kept')) }) }
/** as the original: five slots, the quicksave, the autosave */
export const AUTO = 'auto', QUICK = 'quick', SLOTS = ['slot1', 'slot2', 'slot3', 'slot4', 'slot5']
export const keep = (k: Kept) => run('readwrite', (s) => s.put(k))
export const drop = (id: string) => run('readwrite', (s) => s.delete(id))
/** newest first; those of older rules are thrown away */
export async function kept(): Promise<Kept[]> {
  try {
    const l = await run<Kept[]>('readonly', (s) => s.getAll() as IDBRequest<Kept[]>)
    for (const k of l) if (k.age !== RULES_AGE) void drop(k.id)
    const out = l.filter((k) => k.age === RULES_AGE).sort((a, b) => b.at - a.at)
    // (kept before there were slots: into the free ones, the newest first)
    for (const k of out) if (/^\d+$/.test(k.id)) { const free = SLOTS.find((s) => !out.some((q) => q.id === s)), old = k.id; if (free) { k.id = free; await keep(k) } void drop(old) }
    return out.filter((k) => !/^\d+$/.test(k.id))
  } catch { return [] }
}
