import { createHash } from 'node:crypto'
import fs from 'node:fs'
import path from 'node:path'
import { defineConfig } from 'vite'
/** a mark over all that decides a battle: the simulation, its orders and the maps (src/net/version.ts) */
function rules() {
  const at = import.meta.dirname, h = createHash('sha1'), files: string[] = []
  const all = (d: string) => { for (const e of fs.readdirSync(path.join(at, d), { withFileTypes: true })) if (e.isDirectory()) all(`${d}/${e.name}`); else files.push(`${d}/${e.name}`) }
  all('src/sim'); all('src/core'); all('public/maps')
  for (const f of [...files, 'src/net/orders.ts'].sort()) if (/\.ts$|map\.json$|(height|water)\.bin$/.test(f) && !/core\/(assets|audio|music|saves|soundscape|me)\.ts$/.test(f)) { h.update(f); const b = fs.readFileSync(path.join(at, f)); h.update(/\.(ts|json)$/.test(f) ? b.toString('utf8').replaceAll('\r\n', '\n') : b) }
  return h.digest('hex').slice(0, 6)
}
export default defineConfig({
  base: './', build: { target: 'es2022', chunkSizeWarningLimit: 1200, assetsInlineLimit: 0 },
  define: { __RULES__: JSON.stringify(rules()) },
  // (npm run serve keeps the rooms; in development the page asks it through here)
  server: { port: 5199, proxy: { '/ws': { target: 'ws://localhost:8787', ws: true }, '/api': 'http://localhost:8787' } },
})
