// Which build this page is. Two pages can share a battle only when both work it out alike, so the room lets in only those of
// its host's build (server/server.ts; the original: VLNet::Version, AVLGameMode::PreLogin).
import { RULES_AGE } from '../core/saves.ts'
declare const __RULES__: string | undefined
/** the rules' age and a mark over all that decides a battle, made when the page is built (vite.config.ts) */
export const VERSION = `${RULES_AGE}-${typeof __RULES__ === 'string' ? __RULES__ : 'dev'}`
