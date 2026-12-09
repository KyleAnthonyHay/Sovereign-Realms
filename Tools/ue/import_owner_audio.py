"""The owner's sounds of 9 Dec 2026 -> /Game/Voxel/Audio/Owner (run inside the editor):

    python3 Tools/ue_py.py Tools/ue/import_owner_audio.py

  SourceArt/Audio/Owner/*.wav    made by Tools/audio/prep_owner_audio.py from the owner's files: S_BoatLoop,
                                 S_CatapultRollLoop, S_CatapultLoad, S_CoastLoop, S_RiverLoop, S_NightLoop
Loops (*Loop) loop. The long beds (coast, river, night) stream from disk as they play (LoadOnDemand); the units' loops
keep their first chunk in memory (RetainOnLoad: no wait when a ship casts off); the click is kept decoded-ready
(ForceInline). The folder is under /Game/Voxel, which is always cooked (DefaultGame.ini); the game loads them by path
(VLSoundscape.cpp).
"""
import glob
import os

import unreal

ROOT = os.path.abspath(unreal.Paths.project_dir())
DST = "/Game/Voxel/Audio/Owner"
eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()

STREAM = ("S_CoastLoop", "S_RiverLoop", "S_NightLoop")
RETAIN = ("S_BoatLoop", "S_CatapultRollLoop")
# compression quality (1..100, the engine's default 40): the beds are background, the click wants its edge
QUALITY = {"S_NightLoop": 30, "S_CoastLoop": 35, "S_RiverLoop": 35, "S_CatapultLoad": 60}

files = sorted(glob.glob(os.path.join(ROOT, "SourceArt", "Audio", "Owner", "*.wav")))
tasks = []
for p in files:
    t = unreal.AssetImportTask()
    t.filename = p
    t.destination_path = DST
    t.automated = True
    t.replace_existing = True
    t.save = False
    tasks.append(t)
tools.import_asset_tasks(tasks)
n = 0
LB = unreal.SoundWaveLoadingBehavior
for p in files:
    name = os.path.splitext(os.path.basename(p))[0]
    s = eal.load_asset(DST + "/" + name)
    if not s:
        print("missing after import:", name)
        continue
    s.set_editor_property("looping", name.endswith("Loop"))
    s.set_editor_property("loading_behavior", LB.LOAD_ON_DEMAND if name in STREAM else LB.RETAIN_ON_LOAD if name in RETAIN else LB.FORCE_INLINE)
    if name in QUALITY:
        try:
            s.set_editor_property("compression_quality", QUALITY[name])
        except Exception as e:
            print("compression_quality not set on", name, e)
    eal.save_loaded_asset(s, False)
    print("%-20s %.1f s looping=%s loading=%s quality=%s" % (name, s.get_editor_property("duration"), s.get_editor_property("looping"),
          s.get_editor_property("loading_behavior"), s.get_editor_property("compression_quality")))
    n += 1
print("owner audio imported:", n)
