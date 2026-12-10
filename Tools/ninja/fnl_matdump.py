"""Dumps FluidNinja LIVE output materials as text, to read how the product draws a surface (Docs/UE59/WATER_GEN2.md,
"The demo's water"):

    UnrealEditor-Cmd.exe <project> -run=pythonscript -script="<abs>/Tools/ninja/fnl_matdump.py"
      FNL_DUMP_OUT        the folder the files go to
      FNL_DUMP_MATERIALS  comma-separated asset paths: material instances (every parameter that is set, up its parents:
                          <name>.params.txt) and materials or material functions (their graph: <name>.t3d)

A material instance's file lists, parent by parent, the scalars, vectors, textures and static switches it overrides,
then the root material's blend mode, shading model and its own defaults for every parameter.
"""
import os
import unreal

OUT = os.environ.get("FNL_DUMP_OUT") or os.path.join(unreal.Paths.project_saved_dir(), "Dump")
ASSETS = [a for a in (os.environ.get("FNL_DUMP_MATERIALS") or "").split(",") if a]
os.makedirs(OUT, exist_ok=True)
mel = unreal.MaterialEditingLibrary


def export(obj, path):
    task = unreal.AssetExportTask()
    task.object = obj
    task.filename = path
    task.automated = True
    task.prompt = False
    task.replace_identical = True
    task.exporter = unreal.ObjectExporterT3D()
    ok = unreal.Exporter.run_asset_export_task(task)
    unreal.log("fnl_matdump: %s -> %s (%s)" % (obj.get_path_name(), path, ok))


def prop(obj, name):
    try:
        return obj.get_editor_property(name)
    except Exception as e:      # noqa: BLE001
        return "?(%s)" % e


def instance(mi, path):
    lines = []
    cur = mi
    while isinstance(cur, unreal.MaterialInstanceConstant):
        lines.append("== %s" % cur.get_path_name())
        for v in prop(cur, "scalar_parameter_values") or []:
            lines.append("  scalar  %-48s %s" % (v.parameter_info.name, v.parameter_value))
        for v in prop(cur, "vector_parameter_values") or []:
            c = v.parameter_value
            lines.append("  vector  %-48s (%.5g, %.5g, %.5g, %.5g)" % (v.parameter_info.name, c.r, c.g, c.b, c.a))
        for v in prop(cur, "texture_parameter_values") or []:
            lines.append("  texture %-48s %s" % (v.parameter_info.name, v.parameter_value.get_path_name() if v.parameter_value else None))
        try:
            for n in mel.get_static_switch_parameter_names(cur):
                lines.append("  switch  %-48s %s" % (n, mel.get_material_instance_static_switch_parameter_value(cur, n)))
        except Exception as e:      # noqa: BLE001
            lines.append("  (switches: %s)" % e)
        cur = prop(cur, "parent")
    if isinstance(cur, unreal.Material):
        lines.append("== ROOT %s" % cur.get_path_name())
        for p in ("blend_mode", "shading_model", "two_sided", "translucency_lighting_mode", "refraction_method", "tangent_space_normal",
                  "screen_space_reflections", "used_with_water", "translucency_pass", "enable_tessellation", "enable_displacement_fade"):
            lines.append("  %-30s %s" % (p, prop(cur, p)))
        for n in mel.get_scalar_parameter_names(cur):
            lines.append("  scalar  %-48s %s   (now: %s)" % (n, mel.get_material_default_scalar_parameter_value(cur, n), mel.get_material_instance_scalar_parameter_value(mi, n)))
        for n in mel.get_vector_parameter_names(cur):
            c, d = mel.get_material_instance_vector_parameter_value(mi, n), mel.get_material_default_vector_parameter_value(cur, n)
            lines.append("  vector  %-48s (%.5g, %.5g, %.5g, %.5g)   (now: %.5g, %.5g, %.5g, %.5g)" % (n, d.r, d.g, d.b, d.a, c.r, c.g, c.b, c.a))
        for n in mel.get_texture_parameter_names(cur):
            t, d = mel.get_material_instance_texture_parameter_value(mi, n), mel.get_material_default_texture_parameter_value(cur, n)
            lines.append("  texture %-48s %s   (now: %s)" % (n, d.get_path_name() if d else None, t.get_path_name() if t else None))
        for n in mel.get_static_switch_parameter_names(cur):
            lines.append("  switch  %-48s %s   (now: %s)" % (n, mel.get_material_default_static_switch_parameter_value(cur, n), mel.get_material_instance_static_switch_parameter_value(mi, n)))
    with open(path, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")
    unreal.log("fnl_matdump: %s -> %s" % (mi.get_path_name(), path))


for a in ASSETS:
    obj = unreal.load_asset(a)
    name = a.rsplit("/", 1)[-1]
    if not obj:
        unreal.log_warning("fnl_matdump: no asset %s" % a)
    elif isinstance(obj, unreal.MaterialInstanceConstant):
        instance(obj, os.path.join(OUT, name + ".params.txt"))
    else:
        export(obj, os.path.join(OUT, name + ".t3d"))


# FNL_DUMP_TEXTURES: comma-separated texture asset paths, written as .png beside the rest (a volume texture: what it
# was built from, and its size, to <name>.txt)
for a in [t for t in (os.environ.get("FNL_DUMP_TEXTURES") or "").split(",") if t]:
    tex = unreal.load_asset(a)
    name = a.rsplit("/", 1)[-1]
    if not tex:
        unreal.log_warning("fnl_matdump: no texture %s" % a)
        continue
    info = ["%s %s" % (tex.get_class().get_name(), tex.get_path_name())]
    for p in ("source2d_texture", "source2d_tile_size_x", "source2d_tile_size_y", "compression_settings", "srgb", "lod_group", "address_x", "address_y", "address_mode"):
        try:
            info.append("  %s = %s" % (p, tex.get_editor_property(p)))
        except Exception:      # noqa: BLE001
            pass
    try:
        info.append("  size = %s x %s" % (tex.blueprint_get_size_x(), tex.blueprint_get_size_y()))
    except Exception:      # noqa: BLE001
        pass
    with open(os.path.join(OUT, name + ".txt"), "w", encoding="utf-8") as f:
        f.write("\n".join(info) + "\n")
    src = tex
    if isinstance(tex, unreal.VolumeTexture):
        src = prop(tex, "source2d_texture")
    if isinstance(src, unreal.Texture2D):
        task = unreal.AssetExportTask()
        task.object = src
        task.filename = os.path.join(OUT, name + ".png")
        task.automated = True
        task.prompt = False
        task.replace_identical = True
        task.exporter = unreal.TextureExporterPNG()
        unreal.log("fnl_matdump: %s -> %s (%s)" % (a, task.filename, unreal.Exporter.run_asset_export_task(task)))
