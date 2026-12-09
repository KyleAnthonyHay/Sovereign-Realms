"""The owner's sounds of 9 Dec 2026 -> import-ready wavs in SourceArt/Audio/Owner (then Tools/ue/import_owner_audio.py).

    Tools/.venv/Scripts/python.exe -I Tools/audio/prep_owner_audio.py [<folder of the owner's wavs>]

The originals (as the owner gave them: SourceArt/Audio/Raw/Owner, gitignored, ~96 MB) are named <use>__<library name>.wav;
each is cut, made seamless where it loops, brought to one loudness and written 16-bit:

  S_BoatLoop          boat_move      a ship under way (3D loop, mono 48 kHz): 1..40 s, the ends crossfaded
  S_CatapultRollLoop  catapult_roll  a mobile catapult rolling (3D loop, mono 48 kHz): its steady middle, crossfaded
  S_CatapultLoad      catapult_load  the arm caught on its latch (one-shot, mono 48 kHz): the click and the latch only
  S_CoastLoop         amb_coast      waves and gulls by the sea's shore (3D loop, stereo 44.1 kHz)
  S_RiverLoop         amb_river      a stream (3D loop, stereo 48 kHz; it is a loop as given)
  S_NightLoop         amb_night      the forest at night (2D bed, stereo 44.1 kHz): brought up from its -56 dBFS

Loudness: the beds at about -26 dBFS RMS (as S_AmbientLoop), the unit loops at -24, the click peaks at 0.7; no peak
over 0.89. The game's volumes are in VLSoundscape.cpp.
"""
import glob
import os
import sys
import wave

import numpy as np
from scipy.signal import resample_poly

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SRC = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "SourceArt", "Audio", "Raw", "Owner")
DST = os.path.join(ROOT, "SourceArt", "Audio", "Owner")

# prefix: (asset, mono, rate, cut from, cut to (None: the end), crossfade s (0: no loop made), rms dBFS or None, peak)
PLAN = {
    "boat_move": ("S_BoatLoop", True, 48000, 1.0, 40.0, 2.0, -24.0, None),
    "catapult_roll": ("S_CatapultRollLoop", True, 48000, 1.2, 5.6, 0.6, -24.0, None),
    "catapult_load": ("S_CatapultLoad", True, 48000, 1.0, 1.55, 0.0, None, 0.7),
    "amb_coast": ("S_CoastLoop", False, 44100, 0.0, None, 3.0, -26.0, None),
    "amb_river": ("S_RiverLoop", False, 48000, 0.0, None, 0.0, -26.0, None),
    "amb_night": ("S_NightLoop", False, 44100, 0.0, None, 4.0, -26.0, None),
}


def read(path):
    w = wave.open(path)
    n, ch, sw, sr = w.getnframes(), w.getnchannels(), w.getsampwidth(), w.getframerate()
    b = np.frombuffer(w.readframes(n), dtype=np.uint8)
    if sw == 3:
        a = b.reshape(-1, 3).astype(np.int32)
        v = a[:, 0] | (a[:, 1] << 8) | (a[:, 2] << 16)
        v = np.where(v >= 1 << 23, v - (1 << 24), v)
        x = v / float(1 << 23)
    elif sw == 2:
        x = np.frombuffer(b.tobytes(), dtype="<i2") / 32768.0
    else:
        raise ValueError("%s: %d-byte samples" % (path, sw))
    return x.reshape(-1, ch).astype(np.float64), sr


def write(path, x, sr):
    y = np.clip(np.round(x * 32767.0), -32768, 32767).astype("<i2")
    w = wave.open(path, "wb")
    w.setnchannels(x.shape[1])
    w.setsampwidth(2)
    w.setframerate(sr)
    w.writeframes(y.tobytes())
    w.close()


def loop(x, sr, seconds):
    """The last `seconds` laid over the first with an equal-power crossfade: the end runs on into the start."""
    f = int(seconds * sr)
    if f <= 0 or 2 * f >= len(x):
        return x
    t = np.linspace(0.0, 1.0, f)[:, None]
    head = x[:f] * np.sin(t * np.pi / 2) + x[-f:] * np.cos(t * np.pi / 2)
    return np.concatenate([head, x[f:-f]])


def main():
    os.makedirs(DST, exist_ok=True)
    for path in sorted(glob.glob(os.path.join(SRC, "*.wav"))):
        prefix = os.path.basename(path).split("__")[0]
        if prefix not in PLAN:
            print("skipped (no plan):", os.path.basename(path))
            continue
        name, mono, rate, t0, t1, xf, rms_db, peak = PLAN[prefix]
        x, sr = read(path)
        x = x[int(t0 * sr):(int(t1 * sr) if t1 else len(x))]
        if mono:
            x = x.mean(axis=1, keepdims=True)
        if sr != rate:
            g = np.gcd(sr, rate)
            x = resample_poly(x, rate // g, sr // g, axis=0)
            sr = rate
        x = x - x.mean(axis=0)
        if xf:
            x = loop(x, sr, xf)
        else:
            e = int(0.005 * sr)         # (a cut: 5 ms in, 60 ms out, no click)
            x[:e] *= np.linspace(0, 1, e)[:, None]
            o = min(int(0.06 * sr), len(x) // 4)
            x[-o:] *= np.linspace(1, 0, o)[:, None]
        if rms_db is not None:
            g = 10 ** (rms_db / 20) / max(np.sqrt((x ** 2).mean()), 1e-9)
        else:
            g = peak / max(np.abs(x).max(), 1e-9)
        g = min(g, 0.89 / max(np.abs(x).max(), 1e-9))
        x = x * g
        out = os.path.join(DST, name + ".wav")
        write(out, x, sr)
        print("%-20s %5.1f s %s %d Hz gain %+.1f dB rms %.1f dBFS peak %.2f  <- %s" % (
            name, len(x) / sr, "mono" if x.shape[1] == 1 else "stereo", sr, 20 * np.log10(g),
            20 * np.log10(np.sqrt((x ** 2).mean()) + 1e-9), np.abs(x).max(), os.path.basename(path)))


if __name__ == "__main__":
    main()
