// The runner on a thread of its own: decoding the land and compiling shaders do not hold him up (as in the original).
import { Stage, type Say } from './run.ts'
const stage = new Stage((best) => postMessage(best), (w, h) => new OffscreenCanvas(w, h))
onmessage = (e: MessageEvent<Say>) => stage.hear(e.data)
