"""Imports the maps' sky-view pictures into /Game/Voxel/UI/MapThumbs (cooked with the rest of /Game/Voxel):

    SourceArt/UI/MapThumbs/T_MapThumb_<key>.png  ->  /Game/Voxel/UI/MapThumbs/T_MapThumb_<key>

Tools/windows/map_thumbnails.ps1 takes the pictures and runs this (in the open editor through Tools/ue_py.py, or in a
headless editor). By hand:  python Tools/ue_py.py Tools/ue/import_map_thumbs.py
The menus draw them (VLMaps::ThumbObjectPath): the cards small, the enlarged map view (AVLHUD::DrawMapView) at up to
80% of the screen. 1024 square (2026-12-10; 512 before), BC7 (near lossless, a quarter of the uncompressed size, so the
fifteen pictures take about what the 512 ones did), with mips (the cards draw them far smaller), smooth filtered, clamped,
never streamed. Re-running re-imports in place. Only the pictures named in the environment
variable VL_MAP_THUMBS (comma separated keys) when it is set, else all of them.
"""
import glob
import os
import unreal

ROOT = os.path.abspath(unreal.Paths.project_dir())
DST = "/Game/Voxel/UI/MapThumbs"
eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()

only = [k.strip().lower() for k in os.environ.get("VL_MAP_THUMBS", "").split(",") if k.strip()]
paths = sorted(glob.glob(os.path.join(ROOT, "SourceArt", "UI", "MapThumbs", "T_MapThumb_*.png")))
if only:
    paths = [p for p in paths if os.path.splitext(os.path.basename(p))[0][len("T_MapThumb_"):].lower() in only]
tasks = []
for path in paths:
    t = unreal.AssetImportTask()
    t.filename = path
    t.destination_path = DST
    t.automated = True
    t.replace_existing = True
    t.save = False
    t.factory = unreal.TextureFactory()
    tasks.append(t)
if tasks:
    tools.import_asset_tasks(tasks)
for path in paths:
    name = os.path.splitext(os.path.basename(path))[0]
    tex = eal.load_asset(DST + "/" + name)
    if tex is None:
        print("FAILED", name)
        continue
    tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_BC7)
    tex.set_editor_property("srgb", True)
    tex.set_editor_property("filter", unreal.TextureFilter.TF_TRILINEAR)
    tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
    tex.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE)
    tex.set_editor_property("never_stream", True)
    tex.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
    tex.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
    eal.save_loaded_asset(tex, False)
    print("imported", DST + "/" + name, tex.blueprint_get_size_x(), tex.blueprint_get_size_y())
print("map thumbs: %d imported" % len(paths))
