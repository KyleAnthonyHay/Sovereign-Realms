// Puts the built game into a Next.js website's folder: node tools/to-site.mjs <the site's app folder>
//   public/products/sovereign-realms/play/   the game (what `npm run build` made; an older one there is replaced)
//   src/app/api/sovereign-realms/            the box where matches find each other (site/route.ts, src/net/mailbox.ts)
// It publishes nothing: that is the website's own commit and push.
import fs from 'node:fs'
import path from 'node:path'

const here = path.resolve(import.meta.dirname, '..'), site = process.argv[2] && path.resolve(process.argv[2]), dist = path.join(here, 'dist')
if (!site || !fs.existsSync(path.join(site, 'package.json')) || !fs.existsSync(path.join(site, 'src/app'))) throw new Error('Give the folder of the Next.js app (the one with package.json and src/app)')
if (!fs.existsSync(path.join(dist, 'index.html'))) throw new Error('Run "npm run build" first')
const play = path.join(site, 'public/products/sovereign-realms/play'), api = path.join(site, 'src/app/api/sovereign-realms')
fs.rmSync(play, { recursive: true, force: true }); fs.cpSync(dist, play, { recursive: true })
fs.mkdirSync(api, { recursive: true })
for (const f of ['site/route.ts', 'src/net/mailbox.ts']) fs.copyFileSync(path.join(here, f), path.join(api, path.basename(f)))
let files = 0, size = 0, most = 0
for (const f of fs.readdirSync(play, { recursive: true })) { const s = fs.statSync(path.join(play, String(f))); if (s.isFile()) { files++; size += s.size; most = Math.max(most, s.size) } }
console.log(`${files} files, ${(size / 1e6).toFixed(1)} MB (the largest ${(most / 1e6).toFixed(1)} MB) in ${play}\nThe game opens at /products/sovereign-realms/play/index.html`)
