// The text two players hand each other to meet without a server (src/net/direct.ts): what a browser says of its connection
// (WebRTC's SDP), packed. Written in A-Z and 2-7 alone, so that no chat, mail or phone changes a sign of it.

/** `c`: the match's code, `n`: who sends it, `v`: his build, `s`: the connection, `h`: the address helper he uses (src/net/direct.ts) */
export interface Invite { c: string; n: string; v: string; s: string; h?: string }
export type Kind = 'invite' | 'reply'
const MARK = { invite: 'SRINVITE', reply: 'SRREPLY' } as const, SIGNS = 'ABCDEFGHIJKLMNOPQRSTUVWXYZ234567', MOST = 12000

const through = async (b: Uint8Array, by: CompressionStream | DecompressionStream) => new Uint8Array(await new Response(new Blob([b as Uint8Array<ArrayBuffer>]).stream().pipeThrough(by as unknown as ReadableWritablePair<Uint8Array, Uint8Array<ArrayBuffer>>)).arrayBuffer())
const letters = (b: Uint8Array) => { let out = '', acc = 0, n = 0; for (const x of b) { acc = (acc << 8 | x) & 0xffff; n += 8; while (n >= 5) { n -= 5; out += SIGNS[acc >> n & 31] } } return n ? out + SIGNS[acc << (5 - n) & 31] : out }
const bytes = (t: string) => { const out = new Uint8Array(t.length * 5 >> 3); let acc = 0, n = 0, i = 0; for (const c of t) { acc = (acc << 5 | SIGNS.indexOf(c)) & 0xffff; n += 5; if (n >= 8) { n -= 8; out[i++] = acc >> n & 255 } } return out }
/** what the other side has no use for: a page can only call out by TCP, and two that call never meet */
export const trim = (sdp: string) => sdp.split(/\r?\n/).filter((l) => l && !/^a=candidate:\S+ \d+ tcp /i.test(l) && !/^a=(extmap-allow-mixed|msid-semantic|end-of-candidates)/.test(l)).map((l) => l.replace(/ generation \d+| network-(id|cost) \d+/g, '')).join('\r\n') + '\r\n'

export async function seal(kind: Kind, i: Invite): Promise<string> { return MARK[kind] + letters(await through(new TextEncoder().encode(JSON.stringify(i)), new CompressionStream('deflate'))) }
/** which of the two a text (or a link with one in it) holds, if any */
export const kindOf = (t: string): Kind | null => { const s = t.replace(/\s+/g, '').toUpperCase(); return s.includes(MARK.invite) ? 'invite' : s.includes(MARK.reply) ? 'reply' : null }
/** reads it, however a chat broke its lines; throws a line for the player */
export async function unseal(kind: Kind, t: string): Promise<Invite> {
  const s = t.replace(/\s+/g, '').toUpperCase(), has = kindOf(t)
  if (!has) throw new Error(kind === 'invite' ? 'That is no invite: it begins with SRINVITE' : 'That is no reply: it begins with SRREPLY')
  if (has !== kind) throw new Error(kind === 'invite' ? 'That is a reply. The host puts it in, under the invite it answers' : 'That is an invite. Your friend\'s reply to it goes in here, it begins with SRREPLY')
  const body = /^[A-Z2-7]*/.exec(s.slice(s.indexOf(MARK[kind]) + MARK[kind].length))![0]
  try {
    if (body.length > MOST) throw 0
    const i = JSON.parse(new TextDecoder().decode(await through(bytes(body), new DecompressionStream('deflate')))) as Invite
    if (![i.c, i.n, i.v, i.s].every((x) => typeof x === 'string') || !i.s.startsWith('v=0') || i.h !== undefined && typeof i.h !== 'string') throw 0
    return { ...i, n: i.n.slice(0, 18) }
  } catch { throw new Error(`The ${kind} is not whole: copy all of it, to its last letter`) }
}
