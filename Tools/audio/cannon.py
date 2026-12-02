"""The galleon's guns: S_CannonFire, S_CannonFire_2, S_CannonFire_3 (SourceArt/Audio/*.wav), three takes of one
synthesised boom: a low thump that falls in pitch, a crack of filtered noise on its front and a rumbling tail.

    Tools/.venv/Scripts/python Tools/audio/cannon.py

Then, in the editor (or headless: UnrealEditor-Cmd <project> -run=pythonscript -script=...), import those three only:
    ONLY=['S_CannonFire']; exec(open(r'<abs>/Tools/ue/import_audio.py').read())   (import_audio.py imports every sound)
or the snippet at the foot of this file (IMPORT), which touches no other asset. UVLBattle::PlayAt("S_CannonFire") finds
them by name (AVLGalleon, VLGalleon.cpp).
"""
import os
import wave

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.path.join(ROOT, "SourceArt", "Audio")
SR = 44100


def lowpass(x, hz):
    a = 1.0 - np.exp(-2.0 * np.pi * hz / SR)
    y = np.empty_like(x)
    acc = 0.0
    for i, v in enumerate(x):
        acc += a * (v - acc)
        y[i] = acc
    return y


def boom(seed, f0=95.0, f1=38.0, length=1.5):
    rng = np.random.default_rng(seed)
    n = int(SR * length)
    t = np.arange(n) / SR
    freq = f1 + (f0 - f1) * np.exp(-t * 9.0)
    thump = np.sin(2 * np.pi * np.cumsum(freq) / SR) * np.exp(-t * 4.2)
    thump += 0.5 * np.sin(2 * np.pi * np.cumsum(freq * 0.5) / SR) * np.exp(-t * 2.6)
    crack = lowpass(rng.standard_normal(n), 2600.0) * np.exp(-t * 34.0) * 1.6
    tail = lowpass(rng.standard_normal(n), 240.0) * np.exp(-t * 3.2) * 2.2 * np.minimum(t * 40.0, 1.0)
    x = thump * 0.95 + crack + tail
    x *= np.minimum(t * 900.0, 1.0)                 # (no click at its start)
    x = np.tanh(x * 1.5)                            # the powder's hard edge
    return x / np.abs(x).max() * 0.92


def main():
    os.makedirs(OUT, exist_ok=True)
    for i, (seed, f0, f1) in enumerate(((11, 95.0, 38.0), (23, 104.0, 42.0), (37, 88.0, 35.0))):
        name = "S_CannonFire" if i == 0 else "S_CannonFire_%d" % (i + 1)
        pcm = (boom(seed, f0, f1) * 32767.0).astype("<i2")
        with wave.open(os.path.join(OUT, name + ".wav"), "wb") as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(SR)
            w.writeframes(pcm.tobytes())
        print("wrote", name)


IMPORT = r'''
import glob, os, unreal
ROOT = os.path.abspath(unreal.Paths.project_dir())
eal = unreal.EditorAssetLibrary
tasks = []
for p in sorted(glob.glob(os.path.join(ROOT, "SourceArt", "Audio", "S_CannonFire*.wav"))):
    t = unreal.AssetImportTask()
    t.filename = p; t.destination_path = "/Game/Voxel/Audio"; t.automated = True; t.replace_existing = True; t.save = False
    tasks.append(t)
unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
for t in tasks:
    name = os.path.splitext(os.path.basename(t.filename))[0]
    s = eal.load_asset("/Game/Voxel/Audio/" + name)
    s.set_editor_property("looping", False)
    s.set_editor_property("loading_behavior", unreal.SoundWaveLoadingBehavior.FORCE_INLINE)
    print("imported", name, eal.save_loaded_asset(s, False))
'''

if __name__ == "__main__":
    main()
