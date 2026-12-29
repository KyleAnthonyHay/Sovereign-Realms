// The room's clock while a player's own page keeps the room: a page in the background has its timers slowed to one a second,
// a worker has not, and the others must get their turns while the host looks at something else.
import { TURN_MS } from './rooms.ts'
setInterval(() => postMessage(0), TURN_MS)
