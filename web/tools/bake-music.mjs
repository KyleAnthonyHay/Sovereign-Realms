// The soundtrack out of the Unreal project's sources -> public/audio/music/<n>.m4a and its list (title, seconds).
// The same encoder as the sounds (tools/bake-ui.mjs): ffmpeg's AAC, here stereo at 112 kbit/s. node tools/bake-music.mjs [new]
import { execFileSync, spawnSync } from 'node:child_process'
import fs from 'node:fs'
import { OUT, SRC, write } from './lib.mjs'

const M = `${SRC}/SourceArt/Audio/Music`
// (the order and the titles shown are the original's: VLGameMode.cpp)
const SONGS = [['Elohim', 'Elohim'], ['He Loves Us', 'He loves us'], ['Holy Lord God', 'Holy Lord God'], ['Open the Scroll', 'Open The Scroll'], ['Room', 'Room'], ['Ruach', 'Ruach'], ['Yahweh Rafa', 'Yahweh Rafa'], ['The Cost', 'the cost'], ['Don\'t Pass Me By', 'Don\'t Pass Me By'], ['Names of God', 'Names of God'], ['Santo', 'Santo']]
fs.mkdirSync(`${OUT}/audio/music`, { recursive: true })
const list = []
let bytes = 0
for (const [i, [title, file]] of SONGS.entries()) {
  const out = `${OUT}/audio/music/${i + 1}.m4a`
  if (!(process.argv[2] === 'new' && fs.existsSync(out))) execFileSync('ffmpeg', ['-y', '-v', 'error', '-i', `${M}/${file}.mp3`, '-vn', '-map_metadata', '-1', '-ac', '2', '-ar', '44100', '-c:a', 'aac', '-b:a', '112k', '-movflags', '+faststart', out])
  const t = /Duration: (\d+):(\d+):([\d.]+)/.exec(spawnSync('ffmpeg', ['-i', out], { encoding: 'utf8' }).stderr)
  list.push({ title, s: Math.round(+t[1] * 3600 + +t[2] * 60 + +t[3]) })
  bytes += fs.statSync(out).size
}
write('audio/music/list.json', Buffer.from(JSON.stringify(list)))
console.log(`music ${(bytes / 1e6).toFixed(1)} MB`)
