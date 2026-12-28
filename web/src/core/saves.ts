// Battles kept in the browser: not the state, but the seed and every order given, from which the same battle runs again.
import type { Log, Setup } from '../net/link.ts'

/** goes up whenever the rules of the battle change: an older one would no longer run the same */
export const RULES_AGE = 1
export interface Kept {
  id: string; age: number; at: number; setup: Setup; log: Log; steps: number; sum: number
  /** what only this player's screen knows: platoons, formations, where he looked, the hour */
  platoons: [number, number][]; forms: [number, number][]; fleets: [number, number][]; eye: [number, number, number, number]; shift: number
  about: string
}
let base: Promise<IDBDatabase> | null = null
const open = () => (base ??= new Promise((yes, no) => { const q = indexedDB.open('sovereign-realms', 1); q.onupgradeneeded = () => { q.result.createObjectStore('battles', { keyPath: 'id' }) }; q.onsuccess = () => yes(q.result); q.onerror = () => { base = null; no(q.error ?? new Error('no store')) } }))
const run = async <T>(mode: IDBTransactionMode, f: (s: IDBObjectStore) => IDBRequest<T>) => { const d = await open(); return new Promise<T>((yes, no) => { const t = d.transaction('battles', mode), q = f(t.objectStore('battles')); t.oncomplete = () => yes(q.result); t.onerror = t.onabort = () => no(t.error ?? new Error('not kept')) }) }
export const AUTO = 'auto', MANY = 6
export const keep = (k: Kept) => run('readwrite', (s) => s.put(k))
export const drop = (id: string) => run('readwrite', (s) => s.delete(id))
/** newest first; those of older rules are thrown away */
export async function kept(): Promise<Kept[]> {
  try {
    const l = await run<Kept[]>('readonly', (s) => s.getAll() as IDBRequest<Kept[]>)
    for (const k of l) if (k.age !== RULES_AGE) void drop(k.id)
    return l.filter((k) => k.age === RULES_AGE).sort((a, b) => b.at - a.at)
  } catch { return [] }
}
