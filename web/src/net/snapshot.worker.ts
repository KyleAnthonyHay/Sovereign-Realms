// Packs a kept battle beside the game, so that keeping it is not felt.
import { pack, type Snap } from './snapshot.ts'
addEventListener('message', (e: MessageEvent<Snap>) => { void pack(e.data).then((b) => (postMessage as (m: unknown, t: Transferable[]) => void)(b, [b.buffer as ArrayBuffer]), () => postMessage(null)) })
