// The website's half of a match by code (Next.js on Vercel): the box where the host's game and his friends' games find each
// other. tools/to-site.mjs puts it, with src/net/mailbox.ts beside it, under app/api/sovereign-realms/. The match itself runs
// on the host's computer, and its orders go straight between the browsers.
import { getCache } from '@vercel/functions'
import { MOST, post, type Note } from './mailbox'

// both halves of a handshake have to meet in one region's cache
export const preferredRegion = 'iad1'
export const dynamic = 'force-dynamic'
const cache = getCache({ namespace: 'sovereign-realms-v1' })
// (the cache drops a note by itself a little after its time)
const box = { get: (id: string) => cache.get(id), set: (id: string, n: Note) => cache.set(id, n, { ttl: Math.max(1, Math.ceil((n.until - Date.now()) / 1000)) }), delete: (id: string) => cache.delete(id) }
const say = (status: number, text = '') => new Response(text || null, { status, headers: { 'Cache-Control': 'private, no-store', 'Content-Type': 'text/plain' } })

/** what the page finds here: matches by code, kept by their hosts (a server of its own answers 'rooms') */
export function GET() { return say(200, 'codes') }

export async function POST(q: Request) {
  const from = q.headers.get('origin')
  if (!from || !URL.canParse(from) || new URL(from).host !== q.headers.get('host') || q.headers.get('sec-fetch-site') !== 'same-origin' || q.headers.get('content-type') !== 'application/json') return say(403)
  const size = Number(q.headers.get('content-length'))
  if (!Number.isInteger(size) || size < 1 || size > MOST) return say(413)
  return say(...await post(await q.json().catch(() => null), box))
}
