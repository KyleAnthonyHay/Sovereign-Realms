#!/usr/bin/env python3
"""Try a look in the running game of a reference scene (Tools/refscenes/gameshot.py start), without the editor: the
same names as Tools/refscenes/looks.json, applied to the live lights, sky, fog, clouds, grade and materials.

    python Tools/refscenes/gamelook.py <scene> "<python dict>" [--save]

--save: the numbers are also merged into looks.json (the editor's `light` / `instances` steps then build them in).
What is applied live: sun_*, sky_*, fog_*, vol_*, cloud_* (the cloud's material through a dynamic instance), exposure,
bloom, saturation, contrast, gain, temp, vignette, shadows_tint, toe, and terrain / water / scrub {scalars, vectors}.
Not live (they need the editor's `light` step): mist volumes' places, cloud_cap's place.
"""
import ast
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
NAMES = dict(seacliff="SeaCliff", canyon="Canyon")

IN_GAME = r'''
import math, unreal
NAME = %(name)r
P = %(look)r
world = unreal.find_object(None, "/Game/RefScenes/L_Ref_%%s.L_Ref_%%s" %% (NAME, NAME))
GS = unreal.GameplayStatics
def first(cls):
    a = GS.get_all_actors_of_class(world, cls)
    return a[0] if a else None
def lc(c):
    return unreal.LinearColor(c[0], c[1], c[2], c[3] if len(c) > 3 else 1.0)
def mid(comp, index=0):
    m = comp.get_material(index)
    if isinstance(m, unreal.MaterialInstanceDynamic):
        return m
    return comp.create_dynamic_material_instance(index, m)
def apply(m, d):
    for k, v in (d.get("scalars") or {}).items():
        m.set_scalar_parameter_value(k, v)
    for k, v in (d.get("vectors") or {}).items():
        m.set_vector_parameter_value(k, lc(v))
sun = [a for a in GS.get_all_actors_of_class(world, unreal.DirectionalLight) if str(a.get_folder_path()) or True][0]
for a in GS.get_all_actors_of_class(world, unreal.DirectionalLight):
    if a.get_component_by_class(unreal.DirectionalLightComponent).intensity > 0.0:
        sun = a
sc = sun.get_component_by_class(unreal.DirectionalLightComponent)
if "sun_lux" in P: sc.set_intensity(P["sun_lux"])
if "sun_color" in P: sc.set_light_color(lc(P["sun_color"]))
if "sun_shafts" in P: sc.set_volumetric_scattering_intensity(P["sun_shafts"])
if "sun_bearing" in P or "sun_elevation" in P:
    r = sun.get_actor_rotation()
    elev = P.get("sun_elevation", -r.pitch)
    if "sun_bearing" in P:
        b, e = math.radians(P["sun_bearing"]), math.radians(elev)
        yaw = math.degrees(math.atan2(math.cos(b) * math.cos(e), -math.sin(b) * math.cos(e)))
    else:
        yaw = r.yaw
    sun.set_actor_rotation(unreal.Rotator(roll=0, pitch=-elev, yaw=yaw), False)
if "cloud_lum" in P: sc.set_editor_property("cloud_scattered_luminance_scale", lc(P["cloud_lum"]))
sky = first(unreal.SkyLight)
if sky:
    kc = sky.get_component_by_class(unreal.SkyLightComponent)
    if "sky_intensity" in P: kc.set_intensity(P["sky_intensity"])
    if "sky_color" in P: kc.set_light_color(lc(P["sky_color"]))
fog = first(unreal.ExponentialHeightFog)
if fog:
    fc = fog.get_component_by_class(unreal.ExponentialHeightFogComponent)
    if "fog_density" in P: fc.set_fog_density(P["fog_density"])
    if "fog_falloff" in P: fc.set_fog_height_falloff(P["fog_falloff"])
    if "fog_start" in P: fc.set_start_distance(P["fog_start"])
    if "fog_max_opacity" in P: fc.set_fog_max_opacity(P["fog_max_opacity"])
    if "fog_inscatter" in P: fc.set_fog_inscattering_color(lc(P["fog_inscatter"]))
    if "fog_dir" in P: fc.set_directional_inscattering_color(lc(P["fog_dir"]))
    if "fog_dir_exp" in P: fc.set_directional_inscattering_exponent(P["fog_dir_exp"])
    if "vol_extinction" in P: fc.set_volumetric_fog_extinction_scale(P["vol_extinction"])
    if "vol_g" in P: fc.set_volumetric_fog_scattering_distribution(P["vol_g"])
    if "vol_albedo" in P: fc.set_volumetric_fog_albedo(unreal.Color(int(P["vol_albedo"][2] * 255), int(P["vol_albedo"][1] * 255), int(P["vol_albedo"][0] * 255), 255))
    if "vol_distance" in P: fc.set_volumetric_fog_distance(P["vol_distance"])
    if "fog_cutoff" in P: fc.set_editor_property("fog_cutoff_distance", P["fog_cutoff"])
    if "fog_z" in P: fog.set_actor_location(unreal.Vector(0, 0, P["fog_z"] * 100.0), False, False)
cl = first(unreal.VolumetricCloud)
if cl:
    cc = cl.get_component_by_class(unreal.VolumetricCloudComponent)
    if "cloud_bottom" in P: cc.set_layer_bottom_altitude(P["cloud_bottom"])
    if "cloud_height" in P: cc.set_layer_height(P["cloud_height"])
    if "cloud_samples" in P: cc.set_view_sample_count_scale(P["cloud_samples"])
    keys = dict(cloud_tile="Tile", cloud_block="Block", cloud_thresh="Thresh", cloud_density="Density", cloud_radius="Radius", cloud_open="Open",
                cloud_rough="Rough", cloud_heap="Heap", cloud_cap_h="CapH", cloud_cap_density="CapDensity", cloud_deck_cm="Bottom", cloud_top_cm="Top")
    if any(k in P for k in list(keys) + ["cloud_bottom", "cloud_height", "cloud_albedo", "cloud_ambient", "cloud_wind", "cloud_centre", "cloud_capv", "cloud_cap_bottom"]):
        m = cc.get_editor_property("material")
        if not isinstance(m, unreal.MaterialInstanceDynamic):
            m = unreal.MaterialLibrary.create_dynamic_material_instance(world, m)
            cc.set_material(m)
        for k, n in keys.items():
            if k in P: m.set_scalar_parameter_value(n, P[k])
        if ("cloud_bottom" in P or "cloud_height" in P) and "cloud_deck_cm" not in P:
            b = cc.get_editor_property("layer_bottom_altitude")
            h = cc.get_editor_property("layer_height")
            m.set_scalar_parameter_value("Bottom", b * 100000.0)
            m.set_scalar_parameter_value("Top", (b + h) * 100000.0)
        if "cloud_albedo" in P: m.set_vector_parameter_value("Albedo", lc(P["cloud_albedo"]))
        if "cloud_ambient" in P: m.set_vector_parameter_value("Ambient", lc(P["cloud_ambient"]))
        if "cloud_wind" in P: m.set_vector_parameter_value("Wind", lc((P["cloud_wind"][0], P["cloud_wind"][1], 0.0)))
        if "cloud_centre" in P: m.set_vector_parameter_value("Centre", lc((P["cloud_centre"][0] * 100.0, -P["cloud_centre"][1] * 100.0, 0.0)))
        if "cloud_capv" in P: m.set_vector_parameter_value("Cap", lc((P["cloud_capv"][0] * 100.0, -P["cloud_capv"][1] * 100.0, P["cloud_capv"][2] * 100.0, P["cloud_capv"][3])))
        if "cloud_cap_bottom" in P: m.set_scalar_parameter_value("CapBottom", P["cloud_cap_bottom"] * 100.0)
for i, lf in enumerate(GS.get_all_actors_of_class(world, unreal.LocalFogVolume)):
    d = (P.get("mist_live") or {})
    c = lf.get_component_by_class(unreal.LocalFogVolumeComponent)
    if "ext" in d: c.set_radial_fog_extinction(d["ext"]); c.set_height_fog_extinction(d.get("hext", d["ext"]))
    if "albedo" in d: c.set_fog_albedo(lc(d["albedo"]))
    if "r" in d: lf.set_actor_scale3d(unreal.Vector(d["r"][0] / 10.0, d["r"][1] / 10.0, d["r"][2] / 10.0))      # (radii in metres)
    if "pos" in d: lf.set_actor_location(unreal.Vector(d["pos"][0] * 100.0, -d["pos"][1] * 100.0, d["pos"][2] * 100.0), False, False)
    if "falloff" in d: c.set_height_fog_falloff(d["falloff"])
    if "offset" in d: c.set_height_fog_offset(d["offset"])
ppvs = [a for a in GS.get_all_actors_of_class(world, unreal.PostProcessVolume)]
for ppv in ppvs:
    s = ppv.get_editor_property("settings")
    def sp(**kw):
        for k, v in kw.items():
            s.set_editor_property(k, v)
    if "exposure" in P: sp(override_auto_exposure_bias=True, auto_exposure_bias=P["exposure"])
    if "bloom" in P: sp(override_bloom_intensity=True, bloom_intensity=P["bloom"])
    if "vignette" in P: sp(override_vignette_intensity=True, vignette_intensity=P["vignette"])
    if "temp" in P: sp(override_white_temp=True, white_temp=P["temp"])
    if "saturation" in P: sp(override_color_saturation=True, color_saturation=unreal.Vector4(P["saturation"][0], P["saturation"][1], P["saturation"][2], 1.0))
    if "contrast" in P: sp(override_color_contrast=True, color_contrast=unreal.Vector4(P["contrast"], P["contrast"], P["contrast"], 1.0))
    if "gain" in P: sp(override_color_gain=True, color_gain=unreal.Vector4(P["gain"][0], P["gain"][1], P["gain"][2], 1.0))
    if "shadows_tint" in P: sp(override_color_gain_shadows=True, color_gain_shadows=unreal.Vector4(P["shadows_tint"][0], P["shadows_tint"][1], P["shadows_tint"][2], 1.0))
    if "toe" in P: sp(override_film_toe=True, film_toe=P["toe"])
    ppv.set_editor_property("settings", s)
for a in GS.get_all_actors_of_class(world, unreal.StaticMeshActor):
    comp = a.static_mesh_component
    sm = comp.static_mesh
    if not sm:
        continue
    n = sm.get_name()
    for i in range(comp.get_num_materials()):
        base = comp.get_material(i)
        bn = base.get_name() if base else ""
        par = base.get_editor_property("parent").get_name() if isinstance(base, unreal.MaterialInstanceDynamic) and base.get_editor_property("parent") else bn
        for key, tag in (("terrain", "_Terrain"), ("water", "_Water"), ("scrub", "_Scrub")):
            if key in P and tag in par:
                apply(mid(comp, i), P[key])
print("look applied:", sorted(P))
'''


def main(argv):
    scene, look = argv[0], eval(argv[1], {"__builtins__": {}, "dict": dict})          # (a dict literal or dict(...): numbers only)
    code = IN_GAME % dict(name=NAMES[scene], look=look)
    r = subprocess.run([sys.executable, os.path.join(ROOT, "Tools", "ue_py.py"), "-c", code, "120"], capture_output=True, text=True)
    print((r.stdout + r.stderr).strip())
    if "--save" in argv and r.returncode == 0:
        p = os.path.join(HERE, "looks.json")
        L = json.load(open(p))
        for k, v in look.items():
            if k in ("terrain", "water", "scrub") and isinstance(L[scene].get(k), dict):
                for kk in ("scalars", "vectors"):
                    if kk in v:
                        L[scene][k].setdefault(kk, {}).update(v[kk])
            elif k in ("cloud_capv", "cloud_cap_bottom", "mist_live"):
                continue
            else:
                L[scene][k] = v
        json.dump(L, open(p, "w"), indent=1)
        print("saved to looks.json")
    return r.returncode


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
