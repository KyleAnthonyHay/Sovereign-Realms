"""Dumps FluidNinja LIVE demo levels (and the NinjaLive Blueprints' defaults) to text, to read how each setup is made:

    UnrealEditor-Cmd.exe <project> -run=pythonscript -script="<abs>/Tools/ninja/fnl_dump.py" -- (levels and the out folder: the environment)
      FNL_DUMP_OUT     the folder the .t3d / .txt files go to
      FNL_DUMP_LEVELS  comma-separated level names under /Game/FluidNinjaLive/Levels (Misc/Water_Sparse_Sea_Ship ...)

A level's .t3d lists every actor with each property that differs from its class's defaults: a setup's tuning.
"""
import os
import unreal

OUT = os.environ.get("FNL_DUMP_OUT") or os.path.join(unreal.Paths.project_saved_dir(), "Dump")
LEVELS = [l for l in (os.environ.get("FNL_DUMP_LEVELS") or "").split(",") if l]
os.makedirs(OUT, exist_ok=True)


def export(obj, path, exporter):
    task = unreal.AssetExportTask()
    task.object = obj
    task.filename = path
    task.automated = True
    task.prompt = False
    task.replace_identical = True
    task.exporter = exporter
    ok = unreal.Exporter.run_asset_export_task(task)
    unreal.log("fnl_dump: %s -> %s (%s)" % (obj.get_path_name(), path, ok))
    return ok


for name in ("NinjaLive", "NinjaLiveComponent"):
    bp = unreal.load_asset("/Game/FluidNinjaLive/%s" % name)
    if bp:
        export(bp, os.path.join(OUT, "BP_%s.t3d" % name), unreal.ObjectExporterT3D())
        gen = unreal.load_object(None, "/Game/FluidNinjaLive/%s.%s_C" % (name, name))
        if gen:
            cdo = unreal.get_default_object(gen)
            export(cdo, os.path.join(OUT, "CDO_%s.t3d" % name), unreal.ObjectExporterT3D())

for lv in LEVELS:
    world = unreal.load_asset("/Game/FluidNinjaLive/Levels/%s" % lv)
    if not world:
        unreal.log_warning("fnl_dump: no level %s" % lv)
        continue
    export(world, os.path.join(OUT, lv.replace("/", "_") + ".t3d"), unreal.LevelExporterT3D())
