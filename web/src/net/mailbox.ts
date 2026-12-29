// The one thing a match by code needs from the net: a box where the host's game leaves a sealed note under the code's mark, and
// the friend's game its sealed answer. Nothing of the battle passes through it, and it cannot read what it holds (src/net/meet.ts).
// The same few lines run in server/server.ts and on the website (site/route.ts).

/** where it answers, on the page's own site */
export const AT = '/api/sovereign-realms'
/** a note is kept so long unless it is left anew, seconds; a letter to the box is at most so many bytes */
export const KEEP = 600, MOST = 16_384
/** `token`: only who has it may change the note or take it back */
export interface Note { value: string; until: number; token?: string }
export interface Box { get(id: string): Promise<unknown>; set(id: string, n: Note): Promise<unknown>; delete(id: string): Promise<unknown> }

/** {id}: read it. {id, value, token?}: leave a note, or a new one in the place of one's own. {id, value: '', token}: take it back.
 *  Gives the answer's status and text */
export async function post(data: unknown, box: Box, now = Date.now()): Promise<[number, string]> {
  const { id, value, token } = (typeof data === 'object' && data !== null ? data : {}) as Record<string, unknown>, hex = (v: unknown): v is string => typeof v === 'string' && /^[a-f0-9]{32}$/.test(v)
  if (!hex(id) || token !== undefined && !hex(token)) return [400, '']
  const was = (await box.get(id)) as Note | null | undefined, there = !!was && was.until > now, mine = there && !!was.token && was.token === token
  if (value === undefined) return [200, there ? was.value : '']
  if (value === '') { if (mine) await box.delete(id); return [there && !mine ? 403 : 200, ''] }
  if (typeof value !== 'string' || !/^[A-Za-z0-9+/]{40,16000}={0,2}$/.test(value)) return [400, '']
  if (there && !mine) return [409, '']
  await box.set(id, { value, until: now + KEEP * 1000, ...(token ? { token } : {}) }); return [201, '']
}
