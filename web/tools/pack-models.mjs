// Lossless vertex byte-transposition + zigzag-delta index packing for models.bin & models/hd/*.bin.
// Cuts gzipped model downloads by >50% with bit-for-bit identical unpacked buffers.
import fs from 'node:fs'
import path from 'node:path'
import zlib from 'node:zlib'

export function packLod(vb, ib, vCount, iCount, wide) {
  const vt = Buffer.allocUnsafe(vCount * 16)
  for (let b = 0; b < 16; b++) {
    const base = b * vCount
    for (let i = 0; i < vCount; i++) vt[base + i] = vb[i * 16 + b]
  }
  const isz = wide ? 4 : 2
  const padLen = (iCount * isz + 3) & ~3
  const it = Buffer.alloc(padLen)
  let prev = 0
  if (wide) {
    for (let i = 0; i < iCount; i++) {
      const v = ib.readUInt32LE(i * 4)
      const diff = (v - prev) | 0
      prev = v
      const zz = ((diff << 1) ^ (diff >> 31)) >>> 0
      it[i] = zz & 0xff
      it[iCount + i] = (zz >>> 8) & 0xff
      it[iCount * 2 + i] = (zz >>> 16) & 0xff
      it[iCount * 3 + i] = (zz >>> 24) & 0xff
    }
  } else {
    for (let i = 0; i < iCount; i++) {
      const v = ib.readUInt16LE(i * 2)
      const diff = ((v - prev) << 16) >> 16
      prev = v
      const zz = ((diff << 1) ^ (diff >> 31)) & 0xffff
      it[i] = zz & 0xff
      it[iCount + i] = (zz >>> 8) & 0xff
    }
  }
  return { vt, it }
}

function unpackLodCheck(buf, o, vCount, iCount, wide) {
  const vb = Buffer.allocUnsafe(vCount * 16)
  for (let b = 0; b < 16; b++) {
    const base = o + b * vCount
    for (let i = 0; i < vCount; i++) vb[i * 16 + b] = buf[base + i]
  }
  const io = o + vCount * 16, isz = wide ? 4 : 2
  const ib = Buffer.allocUnsafe(iCount * isz)
  let prev = 0
  if (wide) {
    for (let i = 0; i < iCount; i++) {
      const zz = (buf[io + i] | (buf[io + iCount + i] << 8) | (buf[io + iCount * 2 + i] << 16) | (buf[io + iCount * 3 + i] << 24)) >>> 0
      const diff = (zz >>> 1) ^ -(zz & 1)
      prev = (prev + diff) >>> 0
      ib.writeUInt32LE(prev, i * 4)
    }
  } else {
    for (let i = 0; i < iCount; i++) {
      const zz = buf[io + i] | (buf[io + iCount + i] << 8)
      const diff = (zz >>> 1) ^ -(zz & 1)
      prev = (prev + diff) & 0xffff
      ib.writeUInt16LE(prev, i * 2)
    }
  }
  return { vb, ib }
}

// Run directly to losslessly repack public/models/{models.bin, models.json, hd/*.bin}
if (process.argv[1] && path.resolve(process.argv[1]) === path.resolve(import.meta.filename)) {
  const dir = path.resolve(import.meta.dirname, '../public/models')
  const jsonPath = path.join(dir, 'models.json')
  const mj = JSON.parse(fs.readFileSync(jsonPath, 'utf8'))
  if (mj.packed) { console.log('Already packed!'); process.exit(0) }

  const binPath = path.join(dir, 'models.bin')
  const origBinSize = fs.statSync(binPath).size
  const rawMain = zlib.gunzipSync(fs.readFileSync(binPath))
  const mainOut = Buffer.alloc(rawMain.length)

  let hdOrig = 0, hdNew = 0, lodCount = 0
  for (const [name, m] of Object.entries(mj.models)) {
    const hdPath = path.join(dir, 'hd', `${name}.bin`)
    let rawHd = null, hdOut = null
    if (m.hd) {
      hdOrig += fs.statSync(hdPath).size
      rawHd = zlib.gunzipSync(fs.readFileSync(hdPath))
      hdOut = Buffer.alloc(rawHd.length)
    }
    for (const l of m.lods) {
      const src = l.hd ? rawHd : rawMain
      const dst = l.hd ? hdOut : mainOut
      const isz = l.wide ? 4 : 2
      const vb = src.subarray(l.o, l.o + l.v * 16)
      const ib = src.subarray(l.o + l.v * 16, l.o + l.v * 16 + l.i * isz)
      const { vt, it } = packLod(vb, ib, l.v, l.i, l.wide)
      vt.copy(dst, l.o)
      it.copy(dst, l.o + l.v * 16)
      // Verify 100% bit-for-bit lossless round-trip!
      const chk = unpackLodCheck(dst, l.o, l.v, l.i, l.wide)
      if (!chk.vb.equals(vb) || !chk.ib.equals(ib)) throw new Error(`Round-trip mismatch on ${name} lod ${l.o}`)
      lodCount++
    }
    if (m.hd) {
      const gzHd = zlib.gzipSync(hdOut, { level: 9 })
      fs.writeFileSync(hdPath, gzHd)
      hdNew += gzHd.length
    }
  }
  const gzMain = zlib.gzipSync(mainOut, { level: 9 })
  fs.writeFileSync(binPath, gzMain)
  mj.packed = 1
  fs.writeFileSync(jsonPath, JSON.stringify(mj))
  console.log(`Verified ${lodCount} LODs bit-for-bit lossless!`)
  console.log(`models.bin: ${(origBinSize / 1e6).toFixed(2)} MB -> ${(gzMain.length / 1e6).toFixed(2)} MB`)
  console.log(`models/hd/*.bin: ${(hdOrig / 1e6).toFixed(2)} MB -> ${(hdNew / 1e6).toFixed(2)} MB`)
}
