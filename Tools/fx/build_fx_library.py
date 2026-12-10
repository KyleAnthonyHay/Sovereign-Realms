#!/usr/bin/env python3
"""Builds the Niagara systems of the effects library, /Game/FX/vfx/NS_* (VLFX.h lists them), from the recipes below.

    (the editor closed: delete the NS_*.uasset files that are to be built again. A system is only ever made where
     there is none: one emptied or deleted and made again at its path in one editor session is saved broken)
    Tools/.venv/Scripts/python -I Tools/fx/build_fx_library.py [NS_Dust_Puff ...]     (without names: all of them)

It drives the engine's Niagara toolset over the editor's MCP server, so the editor must be open on the project and
started with  -EnablePlugins=NiagaraToolsets  (UE_MCP_URL if the server is not on http://127.0.0.1:8000/mcp). The
materials must exist (Tools/ue/build_fx_materials.py). Afterwards save each system, close the editor, and load each in a
process of its own (UnrealEditor-Cmd -run=pythonscript -nullrhi) to prove it loads.

The water's systems, /Game/FX/water/NS_* (VLWaterFX.h; their materials: Tools/ue/build_water_fx.py), are recipes
here too (WATER below):  build_fx_library.py water   builds all of them, or name them.
The second-generation maps' water, /Game/FX/water2/NS_W2_* (VLWaterGen2.h; WATER2 below; their effect type:
Tools/ue/build_water2_fx.py):  build_fx_library.py water2

THE LOOK (the owner, 2026-12-03, second word: "the niagara effects dont have to be blocky they can look more realistic";
still restrained: a building's fire is a few licking sheets of flame, smoke and some sparks, not a fireball):
  what is gas     flame, smoke, dust: soft camera-facing sprites that play a flipbook over their life (S(...): the
                  engine's template emitter "OmnidirectionalBurst", only its inputs set; M_FX_Fire, M_FX_Smoke)
  sparks, embers  tiny bright sprites stretched along their velocity (M_FX_Spark), with drag and a little lift
  what is solid   chips, clods, rubble: still small cubes (E(...): "UpwardMeshBurst" with the engine's cube, M_FX_Cube);
                  that is the art style
  the water's     spray and mist: the smoke's soft puffs in white; drops: small streaks along their fall; foam: flat
                  patches of lace lying on the water that thin to threads and go (P(...): a mesh emitter whose mesh is
                  the engine's plane, M_Water_Foam); a ripple: one such patch drawn as a ring, widening
A looping emitter is its burst again every so often (EmitterState: Loop Behavior Infinite), so no module is ever
added or taken out of a template's stack: only inputs are set. A new effect of the game should be a recipe here.
"""
import json
import os
import sys
import time
import urllib.request

URL = os.environ.get("UE_MCP_URL", "http://127.0.0.1:8000/mcp")
DIR = "/Game/FX/vfx"
TOOLSET = "NiagaraToolsets.NiagaraToolset_System"
TEMPLATE_SYSTEM = "/Niagara/DefaultAssets/DefaultSystem.DefaultSystem"
TEMPLATE_EMITTER = "/Niagara/DefaultAssets/Templates/Emitters/UpwardMeshBurst.UpwardMeshBurst"
CUBE = "/Engine/BasicShapes/Cube.Cube"          # 100 cm: a particle's size in cm is its scale times 100
TEMPLATE_SPRITES = "/Niagara/DefaultAssets/Templates/Emitters/OmnidirectionalBurst.OmnidirectionalBurst"
LIB = "/Game/FX/vfx"
MATT, GLOW = LIB + "/M_FX_Cube.M_FX_Cube", LIB + "/M_FX_CubeGlow.M_FX_CubeGlow"
FIRE, FIRE_TORCH = LIB + "/M_FX_Fire.M_FX_Fire", LIB + "/MI_FX_Fire_Torch.MI_FX_Fire_Torch"
SMOKE_MAT, SMOKE_FIRE, SPARK = LIB + "/M_FX_Smoke.M_FX_Smoke", LIB + "/MI_FX_Smoke_Fire.MI_FX_Smoke_Fire", LIB + "/M_FX_Spark.M_FX_Spark"
PLANE = "/Engine/BasicShapes/Plane.Plane"       # 100 cm, lying flat (its normal +Z)
WATER_DIR = "/Game/FX/water"
MIST_MAT, DROP_MAT = WATER_DIR + "/MI_Water_Mist.MI_Water_Mist", WATER_DIR + "/M_Water_Drop.M_Water_Drop"
FOAM_MAT, RING_MAT = WATER_DIR + "/M_Water_Foam.M_Water_Foam", WATER_DIR + "/MI_Water_Ring.MI_Water_Ring"
WAKE_MAT = WATER_DIR + "/M_Water_Wake.M_Water_Wake"
WATER_TYPE = WATER_DIR + "/FXT_Water.FXT_Water"
RANDOM_VECTOR = "/Niagara/DynamicInputs/UniformRange/V2/RandomRangeVector.RandomRangeVector"
# the sprite materials that are smoke (translucent puffs: drawn back to front). A caller with a smoke material of its
# own adds it here (Tools/fx/build_catapult_fx.py: the fire dust)
SORTED = {SMOKE_MAT, SMOKE_FIRE, MIST_MAT}

# colours (linear). The cubes' are dark on purpose: the maps are exposed for their dark textures, and a cube of albedo
# 0.7 in the sun comes out pure white. The sprites are unlit: their colour is what is seen (times the puff's shading)
WOOD = (0.30, 0.18, 0.09)
STONE = (0.34, 0.335, 0.32)
ROOF = (0.10, 0.20, 0.07)               # the green tiles
EARTH = (0.22, 0.15, 0.09)
# (the maps are exposed for their dark textures: an unlit 0.5 comes out white, so these are low)
DUST = (0.17, 0.14, 0.105)              # warm tan
DUST_STONE = (0.17, 0.165, 0.15)
DUST_EARTH = (0.13, 0.10, 0.065)
SOOT = (0.03, 0.028, 0.027)             # a fire's smoke: dark, sooty
DAMAGE = (0.05, 0.048, 0.047)           # a damaged building's: dark grey
HEARTH = (0.33, 0.33, 0.34)             # a chimney's: white (unlit, under the maps' exposure, this is a soft white), thin
WHITE = (1.0, 1.0, 1.0)
EMBER = (4.0, 1.5, 0.22)                # (additive: what a spark gives off)
FIREFLY = (2.4, 3.9, 0.7)
MIST = (0.36, 0.39, 0.42)               # spray: white (unlit, and the maps' exposure makes 0.5 pure white)
DROP = (0.50, 0.55, 0.60)
FOAM = (0.56, 0.60, 0.63)

# a cube's size over its life
HOLD = [(0.0, 1.0), (0.7, 1.0), (1.0, 0.0)]              # a chip: whole until it is nearly gone
SOLID = [(0.0, 1.0), (1.0, 1.0)]
# a sprite's size over its life
SWELL = [(0.0, 0.45), (0.25, 0.85), (1.0, 1.5)]          # dust: bursts out, goes on spreading as it thins
BILLOW = [(0.0, 0.4), (0.3, 0.9), (1.0, 2.2)]            # smoke: grows all the way up
LICK = [(0.0, 0.7), (0.5, 1.0), (1.0, 1.15)]             # a flame
# how much of it is seen over its life
THIN = [(0.0, 0.0), (0.06, 0.52), (0.35, 0.36), (1.0, 0.0)]       # dust
LAZY = [(0.0, 0.0), (0.12, 0.62), (0.5, 0.36), (1.0, 0.0)]        # a chimney's smoke: thin, but seen
WISP = [(0.0, 0.0), (0.12, 0.8), (0.5, 0.5), (1.0, 0.0)]        # smoke: thinner the higher it is
BURN = [(0.0, 0.0), (0.08, 1.0), (0.75, 1.0), (1.0, 0.0)]         # a flame (the flipbook kindles and dies by itself)
GLINT = [(0.0, 1.0), (0.5, 1.0), (1.0, 0.0)]                      # a spark
# the water's
SPRAY_GROW = [(0.0, 0.5), (0.3, 1.0), (1.0, 1.7)]                 # a puff of spray
SPRAY_FADE = [(0.0, 0.0), (0.1, 0.6), (0.5, 0.36), (1.0, 0.0)]
FOAM_GROW = [(0.0, 0.55), (0.2, 0.9), (1.0, 1.7)]                 # foam spreads as it thins
FOAM_FADE = [(0.0, 0.0), (0.06, 1.0), (0.45, 0.75), (1.0, 0.0)]     # (its alpha is how much of the lace is left: M_Water_Foam)
# a wake's foam: laid thin, spreading a little, going by growing fainter all the way (M_Water_Wake: its alpha is both
# how much of the lace is left and how much of it shows, so it never ends as a few white lumps)
WAKE_GROW = [(0.0, 0.9), (0.3, 1.05), (1.0, 1.45)]
WAKE_FADE = [(0.0, 0.0), (0.06, 1.0), (0.5, 0.8), (1.0, 0.0)]
RING_GROW = [(0.0, 0.25), (0.4, 0.7), (1.0, 1.0)]                 # a ripple widens
RING_FADE = [(0.0, 0.0), (0.1, 0.9), (0.4, 0.65), (1.0, 0.0)]


def E(name, count=0, rate=0.0, life=(0.5, 1.0), color=STONE, value=(0.85, 1.0), hue=None, size=(10, 20), radius=0.0, flat=1.0,
      cone=40.0, speed=(100, 200), gravity=(0, 0, -980), drag=1.0, spin=1.0, curve=HOLD, fade=SOLID, material=MATT, tint=None, mesh=CUBE, lie=False,
      axis=None, box=None, each=1, scaled=False):
    """One emitter of CUBES (what is solid): count at once, or rate a second for a loop. size and radius in cm, speeds
    in cm/s. value: each cube's brightness, at random in that range; hue: a random shift of its hue. radius: the
    sphere they appear in (flat < 1 squashes it). cone: degrees round +Z. curve: the cube's size over its life; fade:
    how much of it is drawn over its life. tint: the system's user colour ("Tint", "Tint2") the cubes take in place of
    color (color is then what it is until the game sets it: UVLFX::BurstTinted). mesh: another mesh than the cube;
    lie: it lies flat as it is put, turned at random about the vertical only (foam on the water: the plane). axis: the
    cone's axis in the system's own axes (X ahead; default up). box: (lo, hi), a box in the system's own axes each
    appears in (instead of radius). scaled: its size and speed are times the system's User.Scale (a wake's foam: the
    game sets it by the hull's beam, UVLWaterFX)."""
    return dict(kind="cube", name=name, count=count, rate=rate, life=life, color=color, value=value, hue=hue, size=size, radius=radius, flat=flat, cone=cone,
                speed=speed, gravity=gravity, drag=drag, spin=spin, curve=curve, fade=fade, material=material, tint=tint, mesh=mesh, lie=lie, axis=axis, box=box,
                each=each, scaled=scaled)


def P(name, material=FOAM_MAT, size=(100, 160), life=(1.5, 2.5), curve=FOAM_GROW, fade=FOAM_FADE, speed=(0, 0), **kw):
    """One emitter of flat PATCHES lying on the water (foam, a ripple): E(...) with the plane, still unless thrown."""
    return E(name, mesh=PLANE, lie=True, material=material, color=FOAM, value=(0.85, 1.0), size=size, life=life, curve=curve, fade=fade, spin=0.0, speed=speed,
             gravity=(0, 0, 0), **dict(dict(cone=4.0, drag=0.6), **kw))


def S(name, material, count=0, rate=0.0, life=(0.5, 1.0), color=WHITE, value=None, size=(40, 80), stretch=None, radius=0.0, flat=1.0,
      cone=40.0, speed=(100, 200), gravity=(0, 0, 0), drag=1.0, grow=SWELL, fade=THIN, turn=True, flip=False, each=1, scaled=False, axis=None, box=None,
      local=False, upright=False):
    """One emitter of SPRITES (what is gas, and sparks): count at once, or rate a second for a loop (`each` at a time).
    size: the sprite's side in cm, least and most; stretch (width, length least, length most): a spark, drawn along its
    velocity. turn: each sprite turned at random (not a flame: it stands up); flip: mirrored at random. grow: its
    size over its life; fade: its alpha over its life (a flame's heat, a puff's density). scaled: its size and speed
    are times the system's User.Scale (1 unless the game sets it: UVLFX::StartLoop; a big building's smoke). axis, box:
    as E's. local: simulated in the system's own frame (carried with what holds it, never left behind as a trail);
    upright: drawn along its velocity, so a rising lick stands along the system's up and leans when the system is
    turned (a torch's flame: UVLTorch::SwayFlame)."""
    return dict(kind="sprite", name=name, material=material, count=count, rate=rate, life=life, color=color, value=value, size=size, stretch=stretch, radius=radius,
                flat=flat, cone=cone, speed=speed, gravity=gravity, drag=drag, grow=grow, fade=fade, turn=turn, flip=flip, each=each, scaled=scaled, axis=axis, box=box,
                local=local, upright=upright)


def sparks(rate, radius, speed, width=3.0, length=(9, 20), life=(0.8, 1.6), cone=26):
    """Fine sparks thrown up off a fire: bright streaks that slow in the air, drift with it and go out."""
    return S("Sparks", SPARK, rate=rate, life=life, color=EMBER, value=(0.5, 1.0), stretch=(width, length[0], length[1]), radius=radius, cone=cone,
             speed=(speed, speed * 2.2), gravity=(35, 12, 55), drag=0.9, grow=SOLID, fade=GLINT, turn=False)


def flames(size, radius, speed, rate, spark_rate, material=FIRE, life=(0.7, 1.1), spark=None, local=False):
    """A fire: sheets of flame licking up (each a sprite that plays the lick's flipbook), smaller hotter ones inside,
    sparks. local: a carried flame (a torch's): all of it simulated in its own frame, so it is one flame that goes where
    it is carried and never leaves a trail of licks behind, each lick drawn along its rise so the flame leans when it is
    turned (S's local and upright)."""
    s0, s1 = size
    out = [
        S("Flames", material, rate=rate, life=life, size=(s0, s1), radius=radius, flat=0.35, cone=9, speed=(speed * 0.5, speed), gravity=(0, 0, speed * 0.9), drag=0.5,
          grow=LICK, fade=BURN, turn=False, flip=True, local=local, upright=local),
        S("Core", material, rate=rate * 0.7, life=(life[0] * 0.6, life[1] * 0.65), size=(s0 * 0.55, s1 * 0.6), radius=radius * 0.5, flat=0.35, cone=7,
          speed=(speed * 0.3, speed * 0.6), gravity=(0, 0, speed * 0.6), drag=0.5, grow=LICK, fade=BURN, turn=False, flip=True, local=local, upright=local)]
    if spark_rate > 0:
        out.append(dict(spark or sparks(spark_rate, radius * 0.7, speed * 1.6), local=local))
    return out


def dust(count, size, life, radius, speed, color=DUST, flat=1.0, cone=75, lift=-20, drag=2.6, name="Dust"):
    return S(name, SMOKE_MAT, count=count, life=life, color=color, value=(0.8, 1.0), size=size, radius=radius, flat=flat, cone=cone, speed=speed, gravity=(0, 0, lift),
             drag=drag, grow=SWELL, fade=THIN)


# name -> (the half size of its fixed bounds in cm (x = y, z down, z up), its emitters)
SYSTEMS = {
    "NS_Dust_Puff": ((300, 100, 360), [
        dust(5, (45, 85), (0.7, 1.2), 22, (50, 150))]),
    "NS_Dust_Burst": ((1500, 150, 900), [
        dust(12, (150, 270), (1.6, 2.8), 240, (240, 600), flat=0.15, cone=88, lift=22, drag=2.4),
        dust(5, (90, 160), (1.0, 1.7), 160, (120, 380), flat=0.3, cone=60, lift=60, drag=2.0, name="Rising"),
        E("Clods", count=6, life=(0.6, 1.0), color=EARTH, value=(0.7, 1.0), size=(10, 22), radius=200, flat=0.2, cone=50, speed=(340, 680), drag=0.3, spin=2.0, curve=HOLD)]),
    "NS_Smoke_Column": ((700, 150, 1500), [
        S("Smoke", SMOKE_MAT, rate=4.5, life=(3.0, 4.4), color=DAMAGE, value=(0.7, 1.0), size=(150, 240), radius=35, cone=14, speed=(150, 240), gravity=(60, 18, 34),
          drag=0.35, grow=BILLOW, fade=WISP, scaled=True)]),
    "NS_Fire_Small": ((260, 100, 420), flames(size=(115, 170), radius=34, speed=60, rate=7.0, spark_rate=2.0, life=(0.65, 0.95))),
    "NS_Fire_Medium": ((420, 140, 700), flames(size=(200, 285), radius=85, speed=85, rate=10.0, spark_rate=6.0, life=(0.8, 1.2)) + [
        S("Soot", SMOKE_FIRE, rate=2.2, life=(1.6, 2.4), color=SOOT, value=(0.7, 1.0), size=(110, 170), radius=45, cone=14, speed=(140, 220), gravity=(50, 15, 60),
          drag=0.4, grow=BILLOW, fade=WISP)]),
    "NS_Embers": ((600, 100, 1100), [
        sparks(6.0, 90, 200, life=(1.2, 2.2), cone=24),
        S("Embers", SPARK, rate=3.0, life=(1.6, 2.8), color=EMBER, value=(0.4, 1.0), size=(5, 9), radius=110, cone=30, speed=(90, 220), gravity=(40, 14, 45), drag=0.7,
          grow=SOLID, fade=GLINT, turn=False)]),
    # a FluidNinja blaze's embers (UVLNinja, the second-generation maps; the owner's picture, 2026-12-09: "heavy
    # embers"): many, thrown high and wide off a burning building, a fireball, a burning shot, a burning collapse
    "NS_Blaze_Embers": ((1100, 200, 1900), [
        sparks(34.0, 240, 420, life=(1.2, 2.4), cone=36),
        S("Embers", SPARK, rate=24.0, life=(1.8, 3.4), color=EMBER, value=(0.5, 1.0), size=(6, 12), radius=300, cone=40, speed=(160, 460), gravity=(60, 20, 90), drag=0.6,
          grow=SOLID, fade=GLINT, turn=False)]),
    "NS_Impact_Wood": ((360, 240, 360), [
        E("Chips", count=7, life=(0.5, 0.85), color=WOOD, value=(0.6, 1.0), size=(8, 18), radius=10, cone=45, speed=(220, 480), drag=0.3, spin=3.0, curve=HOLD),
        dust(3, (40, 70), (0.5, 0.85), 12, (50, 140))]),
    "NS_Impact_Stone": ((360, 240, 360), [
        E("Chips", count=7, life=(0.5, 0.85), color=STONE, value=(0.6, 1.0), size=(8, 18), radius=10, cone=45, speed=(220, 480), drag=0.3, spin=3.0, curve=HOLD),
        dust(3, (40, 70), (0.5, 0.85), 12, (50, 140), color=DUST_STONE)]),
    "NS_Impact_Dirt": ((460, 240, 460), [
        E("Clods", count=9, life=(0.55, 0.95), color=EARTH, value=(0.6, 1.0), size=(10, 22), radius=22, cone=40, speed=(280, 560), drag=0.3, spin=3.0, curve=HOLD),
        dust(5, (70, 120), (0.7, 1.2), 28, (70, 200), color=DUST_EARTH, cone=65)]),
    # (its lumps take the building's own colours: Tint its walls', Tint2 its roof's; UVLDestruction::StoneHit)
    "NS_Debris_Burst": ((1100, 500, 950), [
        E("Rubble", count=12, life=(0.95, 1.5), color=STONE, value=(0.6, 1.0), size=(20, 46), radius=60, cone=55, speed=(420, 880), drag=0.25, spin=2.5, curve=HOLD, tint="Tint"),
        E("Roof", count=7, life=(0.9, 1.4), color=ROOF, value=(0.6, 1.0), size=(16, 36), radius=60, cone=50, speed=(380, 800), drag=0.25, spin=2.5, curve=HOLD, tint="Tint2"),
        dust(7, (100, 180), (1.2, 2.0), 100, (160, 440), color=DUST_STONE, cone=80, lift=14, drag=2.2)]),
    # the everyday smoke of a chimney (UVLDestruction's table of the meshes that have one): one quiet white plume,
    # soft and thin, rising lazily and leaning with the wind (the owner, 2026-12-03: "a white smoke coming out of chimneys")
    "NS_Chimney_Smoke": ((600, 120, 800), [
        S("Smoke", SMOKE_MAT, rate=1.9, life=(4.2, 5.6), color=HEARTH, value=(0.85, 1.0), size=(55, 90), radius=8, cone=9, speed=(45, 75), gravity=(-32, 22, 6),
          drag=0.25, grow=BILLOW, fade=LAZY)]),
}



# ------------------------------------------------------------------------------------------------- the water's (VLWaterFX.*)
# The wake and the sinking foam are drawn for a hull of these sizes (cm); the game scales the component to the ship's own
# (UVLWaterFX: X by its length, Y by its beam). A wake's emitters are at the stem, X ahead, Y to starboard.
WAKE_LENGTH, WAKE_BEAM = 2200.0, 300.0
SINK_LENGTH, SINK_BEAM = 1000.0, 300.0


def spray(name, size, life, speed, count=0, rate=0.0, radius=20.0, cone=20.0, axis=None, gravity=-550.0, drag=1.4, box=None, each=1):
    """Soft white puffs of spray thrown up, falling back as they thin."""
    return S(name, MIST_MAT, count=count, rate=rate, each=each, life=life, color=MIST, value=(0.85, 1.0), size=size, radius=radius, cone=cone, speed=speed,
             gravity=(0, 0, gravity), drag=drag, grow=SPRAY_GROW, fade=SPRAY_FADE, axis=axis, box=box)


def drops(name, speed, count=0, rate=0.0, life=(0.5, 0.9), radius=15.0, cone=30.0, axis=None, width=3.5, length=(14, 30), each=1):
    """Drops: small pale streaks along their flight, thrown up and falling."""
    return S(name, DROP_MAT, count=count, rate=rate, each=each, life=life, color=DROP, value=(0.7, 1.0), stretch=(width, length[0], length[1]), radius=radius, cone=cone,
             speed=speed, gravity=(0, 0, -980), drag=0.3, grow=SOLID, fade=GLINT, turn=False, axis=axis)


def splash(mist, crown, drop, foam, ring, up, size, reach):
    """A splash: a soft column of spray, a low crown of it, drops, foam left on the water and a ripple going out."""
    s0, s1 = size
    return [
        spray("Column", (s0, s1), (0.6, 1.0), up, count=mist, radius=reach * 0.2, cone=12),
        spray("Crown", (s0 * 0.75, s1 * 0.75), (0.5, 0.8), (up[0] * 0.4, up[1] * 0.42), count=crown, radius=reach * 0.35, cone=60, gravity=-400, drag=2.0),
        drops("Drops", (up[0] * 1.1, up[1] * 1.15), count=drop, radius=reach * 0.25, cone=32),
        P("Foam", count=foam, size=(s1 * 1.6, s1 * 2.8), life=(1.3, 2.2), radius=reach, flat=0.01),
        P("Ripple", RING_MAT, count=ring, size=(reach * 3.2, reach * 4.2), life=(0.9, 1.3), curve=RING_GROW, fade=RING_FADE, radius=reach * 0.15, flat=0.01)]


def wake(spray_rate, drop_rate, vee_rate, trail_rate, throw, out, vee_size, trail_size, vee_life, trail_life, strength=1.0):
    """A ship under way: from each side of the bow a line of foam runs out and aft (what is left on the water stays
    where it was put while the ship sails on, so the two lines are the V of a wake), a little spray and drops are
    thrown out there, and a band of churned foam is left astern.
    The foam is many small soft-edged patches of fine lace, each laid half over the one before it, thin and going
    fainter all the way (M_Water_Wake): a continuous lacy line, not a chain of white puffs (2026-12-03: the first soft
    wake was fewer, larger patches of M_Water_Foam, which wore down to separate white lumps). strength: how much of
    it shows at its most (a ship making little way: less). Sizes and the throw are times User.Scale (the hull's beam)."""
    fade = [(t, a * strength) for t, a in WAKE_FADE]
    em = []
    for side, y in (("Port", -1.0), ("Starboard", 1.0)):
        em += [
            spray("Spray" + side, (45, 85), (0.5, 0.8), throw, rate=spray_rate, radius=30, cone=22, axis=(-0.25, y, 0.6), gravity=-500),
            drops("Drops" + side, (throw[0] * 1.1, throw[1] * 1.25), rate=drop_rate, life=(0.4, 0.75), radius=30, cone=24, axis=(-0.25, y, 0.8)),
            # (hardly any scatter: each patch laid next to the one before it, moving out at the same speed)
            P("Vee" + side, WAKE_MAT, rate=vee_rate, size=vee_size, life=vee_life, speed=out, axis=(-0.2, y, 0.0), cone=3.0, drag=0.35, curve=WAKE_GROW, fade=fade,
              scaled=True, box=((-270.0, y * 90.0 - 14.0, 0.0), (-150.0, y * 90.0 + 14.0, 0.0)))]
    em.append(P("Trail", WAKE_MAT, rate=trail_rate, size=trail_size, life=trail_life, curve=WAKE_GROW, fade=[(t, a * 0.8) for t, a in fade], scaled=True,
                box=((-WAKE_LENGTH - 140.0, -WAKE_BEAM * 0.42, 0.0), (-WAKE_LENGTH + 120.0, WAKE_BEAM * 0.42, 0.0))))
    return em


SINK_BOX = ((-SINK_LENGTH, -SINK_BEAM, 0.0), (SINK_LENGTH, SINK_BEAM, 0.0))
WATER = {
    # a cannonball in the water, a mast coming down
    "NS_Splash": ((700, 100, 800), splash(7, 5, 12, 4, 1, (380.0, 720.0), (60.0, 110.0), 85.0)),
    # a hull going under
    "NS_SplashBig": ((1300, 100, 1200), splash(12, 8, 20, 8, 2, (450.0, 950.0), (110.0, 200.0), 240.0)),
    # a gangplank laid, a piece of wreck falling in
    "NS_SplashSmall": ((400, 100, 400), splash(3, 2, 6, 1, 1, (180.0, 340.0), (30.0, 55.0), 35.0)),
    # one burst over the bow as it meets a swell
    "NS_BowSpray": ((900, 150, 800), [
        spray("Spray", (70, 130), (0.6, 1.0), (300.0, 620.0), count=8, radius=40, cone=38, axis=(0.55, 0, 1), gravity=-600, drag=1.2),
        drops("Drops", (350.0, 700.0), count=12, radius=40, cone=36, axis=(0.55, 0, 1))]),
    # a ship under full sail, and one making little way
    "NS_Wake": ((7000, 100, 500), wake(5.0, 7.0, 36.0, 20.0, (200.0, 400.0), (640.0, 700.0), (160, 220), (210, 300), (2.8, 3.8), (3.2, 4.6))),
    "NS_WakeSlow": ((5000, 100, 400), wake(1.5, 2.5, 18.0, 11.0, (120.0, 240.0), (300.0, 340.0), (120, 170), (160, 230), (2.2, 3.0), (2.6, 3.6), strength=0.8)),
    # a unit wading: drops kicked up, a wisp of spray, ripples going out from its legs
    "NS_Wade": ((500, 100, 300), [
        drops("Drops", (140.0, 270.0), rate=12.0, each=2, life=(0.3, 0.5), radius=14, cone=50, width=2.5, length=(8, 16)),
        spray("Spray", (28, 48), (0.35, 0.55), (60.0, 130.0), rate=3.0, radius=14, cone=55, gravity=-200, drag=2.0),
        P("Ripple", RING_MAT, rate=2.4, size=(60, 90), life=(0.8, 1.1), curve=RING_GROW, fade=RING_FADE, radius=22, flat=0.01)]),
    # a hull sinking: spray and foam welling up over its length
    "NS_Sink": ((2600, 100, 500), [
        spray("Bubbles", (60, 120), (0.6, 1.0), (80.0, 220.0), rate=14.0, cone=35, gravity=-300, drag=2.0, box=SINK_BOX),
        P("Foam", rate=12.0, size=(150, 300), life=(1.6, 2.8), box=SINK_BOX)]),
}

# ---------------------------------------------------------------------------------------------- second-generation water
# The second-generation maps' own systems, /Game/FX/water2 (UVLWaterGen2, VLWaterGen2.h; the owner, 2026-12-09:
# "subtle ripples and splashes around moving troops, scaling effects with camera distance", "Niagara particles for
# spray and splashes"). Restrained and sparse, soft. They use /Game/FX/water's materials as they are and their own
# effect type (FXT_Water2: Tools/ue/build_water2_fx.py). The troops' are ONE-SHOTS from Niagara's pool, left where the
# foot fell; UVLWaterGen2 picks one by the camera's distance and scales the far ones up:
WATER2_DIR = "/Game/FX/water2"
WATER2_TYPE = WATER2_DIR + "/FXT_Water2.FXT_Water2"
RIPPLE_FADE = [(0.0, 0.0), (0.12, 0.7), (0.45, 0.45), (1.0, 0.0)]          # a troop's ripple: fainter than a splash's
FAR_FADE = [(0.0, 0.0), (0.2, 0.55), (0.6, 0.35), (1.0, 0.0)]
MIST_RISE = [(0.0, 0.6), (0.4, 1.2), (1.0, 2.1)]
MIST_FADE = [(0.0, 0.0), (0.2, 0.34), (0.6, 0.22), (1.0, 0.0)]             # a fall's standing mist: thin
FALL_BOX = ((-40.0, -280.0, 0.0), (140.0, 280.0, 0.0))                    # the foot of a fall 6 m wide (X: the way the water runs)
WATER2 = {
    # near the camera, a stride through the water: a ripple, a few drops kicked ahead, a wisp of spray
    "NS_W2_Step": ((260, 60, 220), [
        P("Ripple", RING_MAT, count=1, size=(55, 80), life=(0.8, 1.1), curve=RING_GROW, fade=RIPPLE_FADE, radius=6, flat=0.01),
        drops("Drops", (110.0, 230.0), count=4, life=(0.28, 0.46), radius=10, cone=48, axis=(0.45, 0, 1), width=2.2, length=(7, 14)),
        spray("Spray", (22, 38), (0.3, 0.5), (50.0, 110.0), count=1, radius=10, cone=50, gravity=-200, drag=2.2)]),
    # further off: the ripple alone (drawn up to 2.4 times as large by the game: it stays a mark of a few pixels)
    "NS_W2_Ripple": ((300, 40, 60), [
        P("Ripple", RING_MAT, count=1, size=(70, 95), life=(0.9, 1.3), curve=RING_GROW, fade=RIPPLE_FADE, radius=8, flat=0.01)]),
    # the RTS view: one faint wide ring (drawn 2 to 4.5 times as large)
    "NS_W2_RippleFar": ((500, 40, 60), [
        P("Ripple", RING_MAT, count=1, size=(80, 105), life=(1.2, 1.7), curve=RING_GROW, fade=FAR_FADE, radius=10, flat=0.01)]),
    # a unit steps into the water: a small splash thrown ahead, foam left behind, a ripple
    "NS_W2_Enter": ((320, 60, 320), [
        spray("Spray", (30, 52), (0.4, 0.65), (110.0, 220.0), count=3, radius=14, cone=42, axis=(0.5, 0, 1), gravity=-380, drag=1.8),
        drops("Drops", (170.0, 330.0), count=7, life=(0.32, 0.55), radius=12, cone=40, axis=(0.5, 0, 1), width=2.6, length=(9, 18)),
        P("Foam", count=1, size=(60, 90), life=(1.0, 1.5), radius=14, flat=0.01),
        P("Ripple", RING_MAT, count=1, size=(95, 125), life=(1.0, 1.3), curve=RING_GROW, fade=RING_FADE, radius=6, flat=0.01)]),
    # the foot of a fall (drawn for one a metre high and 6 m wide; the game scales it to the fall's width and height):
    # spray welling up along its foot, drops, foam carried off by the current. A loop
    "NS_W2_FallSpray": ((700, 100, 500), [
        spray("Spray", (55, 100), (0.6, 1.0), (60.0, 190.0), rate=5.0, cone=40, axis=(0.35, 0, 1), gravity=-260, drag=1.9, box=FALL_BOX),
        drops("Drops", (120.0, 300.0), rate=7.0, life=(0.3, 0.55), cone=42, axis=(0.4, 0, 1), width=2.6, length=(8, 18)),
        P("Foam", rate=4.0, size=(90, 160), life=(1.6, 2.6), speed=(40.0, 90.0), axis=(1.0, 0, 0), cone=14.0, drag=0.5, box=FALL_BOX)]),
    # under a great fall: a standing cloud of thin mist drifting up and off (the same footprint, scaled by the game). A loop
    "NS_W2_FallMist": ((1800, 200, 2200), [
        S("Mist", MIST_MAT, rate=2.6, life=(2.6, 4.2), color=MIST, value=(0.8, 1.0), size=(260, 420), cone=50, speed=(40.0, 120.0), gravity=(0, 0, 26), drag=0.7,
          grow=MIST_RISE, fade=MIST_FADE, axis=(0.3, 0, 1), box=FALL_BOX),
        spray("Burst", (90, 170), (0.8, 1.3), (150.0, 420.0), rate=3.0, cone=34, axis=(0.3, 0, 1), gravity=-300, drag=1.6, box=FALL_BOX)]),
}

# ------------------------------------------------------------------------------------------------------ the editor

_sid = None


def _post(body, sid=None):
    headers = {"Content-Type": "application/json", "Accept": "application/json, text/event-stream"}
    if sid:
        headers["Mcp-Session-Id"] = sid
    req = urllib.request.Request(URL, data=json.dumps(body).encode(), headers=headers, method="POST")
    with urllib.request.urlopen(req, timeout=600) as r:
        raw = r.read().decode("utf-8", "replace")
        if raw.lstrip().startswith(("event:", "data:")):
            data = [line[5:].strip() for line in raw.splitlines() if line.startswith("data:")]
            raw = data[-1] if data else ""
        return r.headers.get("Mcp-Session-Id"), (json.loads(raw) if raw.strip() else None)


class ToolError(Exception):
    pass


def tool(name, **args):
    global _sid
    if not _sid:
        _sid, _ = _post({"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {"protocolVersion": "2025-06-18", "capabilities": {}, "clientInfo": {"name": "build_fx_library", "version": "1"}}})
        _post({"jsonrpc": "2.0", "method": "notifications/initialized"}, _sid)
    for _attempt in range(180):
        _, res = _post({"jsonrpc": "2.0", "id": 2, "method": "tools/call", "params": {"name": "call_tool", "arguments": {"toolset_name": TOOLSET, "tool_name": name, "arguments": args}}}, _sid)
        if res is None:
            return None
        if "error" in res:
            raise ToolError("%s: %s" % (name, json.dumps(res["error"])[:800]))
        r = res.get("result", {})
        text = "\n".join(c.get("text", "") for c in r.get("content", []))
        if r.get("isError") and "slow task" in text:
            time.sleep(1.0)             # (the editor is compiling: the call made no change, so ask again)
            continue
        break
    if r.get("isError"):
        raise ToolError("%s: %s" % (name, text[:800]))
    if "structuredContent" in r:
        return r["structuredContent"].get("returnValue")
    try:
        return json.loads(text).get("returnValue")
    except Exception:
        return text


F = lambda v: {"struct": {"refPath": "/Script/Niagara.NiagaraFloat"}, "value": {"value": float(v)}}
I = lambda v: {"struct": {"refPath": "/Script/Niagara.NiagaraInt32"}, "value": {"value": int(v)}}
B = lambda v: {"struct": {"refPath": "/Script/Niagara.NiagaraBool"}, "value": {"value": -1 if v else 0}}
V3 = lambda x, y, z: {"struct": {"refPath": "/Script/CoreUObject.Vector3f"}, "value": {"x": float(x), "y": float(y), "z": float(z)}}
V2 = lambda x, y: {"struct": {"refPath": "/Script/CoreUObject.Vector2f"}, "value": {"x": float(x), "y": float(y)}}
X = lambda code: {"struct": {"refPath": "/Script/NiagaraEditor.NiagaraExt_StackInputData_HlslExpression"}, "value": {"hlslExpression": code}}
DYN = lambda asset: {"struct": {"refPath": "/Script/NiagaraEditor.NiagaraExt_StackInputData_DynamicInput"}, "value": {"dynamicInputAsset": {"refPath": asset}}}
RGBA = lambda r, g, b, a=1.0: {"struct": {"refPath": "/Script/CoreUObject.LinearColor"}, "value": {"r": float(r), "g": float(g), "b": float(b), "a": float(a)}}


class Emitter:
    def __init__(self, system, name):
        self.system, self.name = system, name

    def ref(self, script=None, module=None, *inputs):
        r = {"system": self.system, "emitterName": self.name}
        if script:
            r["scriptName"] = script
        if module:
            r["moduleName"] = module
        if inputs:
            r["inputNameStack"] = list(inputs)
        return r

    def set(self, script, module, inputs, value):
        inputs = [inputs] if isinstance(inputs, str) else list(inputs)
        return tool("SetStackInputData", stackInputRef=self.ref(script, module, *inputs), inputData=value)

    def enum(self, script, module, name, display):
        ref = self.ref(script, module, name)
        schema = tool("GetStackInputSchema", stackInputRef=ref)
        shown = [e["displayName"] for e in schema.get("enumEntries", [])]
        if display not in shown:
            raise ToolError("%s / %s: no choice %r among %r" % (module, name, display, shown))
        return tool("SetStackInputData", stackInputRef=ref, inputData={"struct": {"refPath": "/Script/NiagaraEditor.NiagaraExt_StackInputData_Enum"},
                                                                         "value": {"enum": schema["type"]["classStructOrEnum"], "displayName": display}})


def curve_json(keys):
    return json.dumps({"Curve": {"keys": [dict(interpMode="RCIM_Linear", tangentMode="RCTM_Auto", tangentWeightMode="RCTWM_WeightedNone", time=float(t), value=float(v),
                                                arriveTangent=0, arriveTangentWeight=0, leaveTangent=0, leaveTangentWeight=0) for t, v in keys]}})


def loop(e, spec):
    """How many: count at once; or, a loop, `each` again every each / rate seconds (the template's own burst)."""
    EU = "EmitterUpdateScript"
    if spec["rate"] > 0:
        each = spec.get("each", 1)
        e.enum(EU, "EmitterState", "Loop Behavior", "Infinite")
        e.set(EU, "EmitterState", "Loop Duration", F(each / float(spec["rate"])))
        e.set(EU, "SpawnBurst_Instantaneous", "Spawn Count", I(each))
    else:
        e.set(EU, "SpawnBurst_Instantaneous", "Spawn Count", I(spec["count"]))


def box_location(e, box):
    """Each particle appears anywhere in a box, in the system's own axes (InitializeParticle's position offset)."""
    PS = "ParticleSpawnScript"
    lo, hi = box
    e.set(PS, "InitializeParticle", "UsePositionOffset", B(True))
    e.set(PS, "InitializeParticle", "Position Offset", DYN(RANDOM_VECTOR))
    e.set(PS, "InitializeParticle", ["Position Offset", "Minimum"], V3(*lo))
    e.set(PS, "InitializeParticle", ["Position Offset", "Maximum"], V3(*hi))
    e.enum(PS, "InitializeParticle", "Position Offset Coordinate Space", "Local")


def curve_input(e, script, module, chain, keys):
    tool("SetStackInputData", stackInputRef=e.ref(script, module, *chain),
         inputData={"struct": {"refPath": "/Script/NiagaraEditor.NiagaraExt_StackInputData_DataInterface"}, "value": {"propertyValues": curve_json(keys)}})


def build_sprites(system, spec):
    top = tool("AddEmitter", system=system, templateEmitter={"refPath": TEMPLATE_SPRITES}, emitterName=spec["name"])
    e = Emitter(system, top["emitterName"])
    EU, PS, PU = "EmitterUpdateScript", "ParticleSpawnScript", "ParticleUpdateScript"
    loop(e, spec)
    # ---- each sprite: its life, its colour, its size
    e.set(PS, "InitializeParticle", "Lifetime Min", F(spec["life"][0]))
    e.set(PS, "InitializeParticle", "Lifetime Max", F(spec["life"][1]))
    e.set(PS, "InitializeParticle", "Color", RGBA(*spec["color"]))
    if spec["value"] is not None:
        e.enum(PS, "InitializeParticle", "Color Mode", "Random Hue/Saturation/Value")
        e.set(PS, "InitializeParticle", "AdjustHue", B(False))
        e.set(PS, "InitializeParticle", "AdjustSaturation", B(False))
        e.set(PS, "InitializeParticle", "AdjustAlpha", B(False))
        e.set(PS, "InitializeParticle", "AdjustValue", B(True))
        e.set(PS, "InitializeParticle", "Value Range", V2(*spec["value"]))
    if spec["stretch"]:
        w, l0, l1 = spec["stretch"]
        e.enum(PS, "InitializeParticle", "Sprite Size Mode", "Random Non-Uniform")
        e.set(PS, "InitializeParticle", "Sprite Size Min", V2(w, l0))
        e.set(PS, "InitializeParticle", "Sprite Size Max", V2(w, l1))
    elif spec["scaled"]:
        e.set(PS, "InitializeParticle", "Uniform Sprite Size Min", X("%.1f * User.Scale" % spec["size"][0]))
        e.set(PS, "InitializeParticle", "Uniform Sprite Size Max", X("%.1f * User.Scale" % spec["size"][1]))
    else:
        e.set(PS, "InitializeParticle", "Uniform Sprite Size Min", F(spec["size"][0]))
        e.set(PS, "InitializeParticle", "Uniform Sprite Size Max", F(spec["size"][1]))
    if not spec["turn"]:
        e.enum(PS, "InitializeParticle", "Sprite Rotation Mode", "Unset")
    if spec["flip"]:
        e.enum(PS, "InitializeParticle", "Sprite UV Mode", "Random X")
    # ---- where it appears, how it is thrown, what pulls at it
    e.set(PS, "ShapeLocation", "Sphere Radius", F(0.1 if spec["box"] else max(spec["radius"], 0.1)))
    if spec["flat"] != 1.0:
        e.set(PS, "ShapeLocation", "Non Uniform Scale", V3(1, 1, spec["flat"]))
    if spec["box"]:
        box_location(e, spec["box"])
    e.enum(PS, "AddVelocity", "Velocity Mode", "In Cone")
    e.set(PS, "AddVelocity", "Cone Axis", V3(*(spec["axis"] or (0, 0, 1))))
    e.set(PS, "AddVelocity", "Cone Angle", F(spec["cone"]))
    if spec["scaled"]:
        e.set(PS, "AddVelocity", ["Velocity Speed", "Minimum"], X("%.1f * User.Scale" % spec["speed"][0]))
        e.set(PS, "AddVelocity", ["Velocity Speed", "Maximum"], X("%.1f * User.Scale" % spec["speed"][1]))
    else:
        e.set(PS, "AddVelocity", ["Velocity Speed", "Minimum"], F(spec["speed"][0]))
        e.set(PS, "AddVelocity", ["Velocity Speed", "Maximum"], F(spec["speed"][1]))
    e.set(PU, "GravityForce", "Gravity", V3(*spec["gravity"]))
    e.set(PU, "Drag", "Drag", F(spec["drag"]))
    # ---- over its life: its alpha, its size
    curve_input(e, PU, "ScaleColor", ["Scale Alpha", "FloatCurve"], spec["fade"])
    curve_input(e, PU, "ScaleSpriteSize", ["Scale Factor", "Value", "FloatCurve"], spec["grow"])
    # ---- drawn with one of the soft materials; a spark along its velocity
    props = {"Material": {"refPath": spec["material"]}, "bCastShadows": False, "SortMode": "ViewDepth" if spec["material"] in SORTED else "None"}
    if spec["stretch"] or spec.get("upright"):
        props["Alignment"] = "VelocityAligned"
    tool("SetRendererData", rendererRef={"system": system, "emitterName": e.name, "rendererIndex": 0}, rendererData={"propertyValues": json.dumps(props)})
    if spec.get("local"):
        tool("SetEmitterData", emitterRef=e.ref(), emitterData={"propertyValues": json.dumps({"bLocalSpace": True})})
    return e


def build_emitter(system, spec):
    if spec.get("kind") == "sprite":
        return build_sprites(system, spec)
    top = tool("AddEmitter", system=system, templateEmitter={"refPath": TEMPLATE_EMITTER}, emitterName=spec["name"])
    e = Emitter(system, top["emitterName"])
    EU, PS, PU = "EmitterUpdateScript", "ParticleSpawnScript", "ParticleUpdateScript"
    loop(e, spec)
    # ---- each cube: its life, its colour, its size
    e.set(PS, "InitializeParticle", "Lifetime Min", F(spec["life"][0]))
    e.set(PS, "InitializeParticle", "Lifetime Max", F(spec["life"][1]))
    if spec["tint"]:
        tool("SetStackInputData", stackInputRef=e.ref(PS, "InitializeParticle", "Color"), inputData={
            "struct": {"refPath": "/Script/NiagaraEditor.NiagaraExt_StackInputData_Linked"},
            "value": {"linkedVariable": {"name": "User." + spec["tint"], "type": {"classStructOrEnum": {"refPath": "/Script/CoreUObject.LinearColor"}, "bIsStatic": False}}}})
    else:
        e.set(PS, "InitializeParticle", "Color", RGBA(*spec["color"]))
    e.set(PS, "InitializeParticle", "AdjustHue", B(spec["hue"] is not None))
    if spec["hue"] is not None:
        e.set(PS, "InitializeParticle", "Hue Shift Range", V2(*spec["hue"]))
    e.set(PS, "InitializeParticle", "AdjustSaturation", B(False))
    e.set(PS, "InitializeParticle", "AdjustAlpha", B(False))
    e.set(PS, "InitializeParticle", "AdjustValue", B(True))
    e.set(PS, "InitializeParticle", "Value Range", V2(*spec["value"]))
    scaled = spec.get("scaled")
    e.set(PS, "InitializeParticle", "Mesh Uniform Scale Min", X("%.3f * User.Scale" % (spec["size"][0] / 100.0)) if scaled else F(spec["size"][0] / 100.0))
    e.set(PS, "InitializeParticle", "Mesh Uniform Scale Max", X("%.3f * User.Scale" % (spec["size"][1] / 100.0)) if scaled else F(spec["size"][1] / 100.0))
    e.enum(PS, "InitializeParticle", "Mesh Renderer Array Visibility Mode", "Unset")
    # ---- where it appears
    if spec["box"]:
        box_location(e, spec["box"])
    elif spec["radius"] > 0:
        m = tool("AddModule", moduleLocationRef=e.ref(PS), moduleAsset={"refPath": "/Niagara/Modules/Spawn/Location/V2/ShapeLocation.ShapeLocation"})
        e.set(PS, m["moduleName"], "Sphere Radius", F(spec["radius"]))
        if spec["flat"] != 1.0:
            e.set(PS, m["moduleName"], "Non Uniform Scale", V3(1, 1, spec["flat"]))       # (its Scale Mode "Default" takes it)
    # ---- how it is thrown, and what pulls at it
    e.set(PS, "AddVelocity", "Cone Angle", F(spec["cone"]))
    if spec["axis"]:
        e.set(PS, "AddVelocity", "Cone Axis", V3(*spec["axis"]))
    e.set(PS, "AddVelocity", ["Velocity Speed", "Minimum"], X("%.1f * User.Scale" % spec["speed"][0]) if scaled else F(spec["speed"][0]))
    e.set(PS, "AddVelocity", ["Velocity Speed", "Maximum"], X("%.1f * User.Scale" % spec["speed"][1]) if scaled else F(spec["speed"][1]))
    e.set(PU, "GravityForce", "Gravity", V3(*spec["gravity"]))
    e.set(PU, "Drag", "Drag", F(spec["drag"]))
    e.set(PU, "UpdateMeshOrientation", "Rotation Rate", F(spec["spin"]))
    if spec["lie"]:
        # it lies as the mesh is modelled (the plane: flat), turned about the vertical only, by a random part of a turn
        schema = tool("GetStackInputSchema", stackInputRef=e.ref(PS, "InitialMeshOrientation", "Mesh Orientation Mode"))
        shown = [c["displayName"] for c in schema.get("enumEntries", [])]
        still = [n for n in shown if n.lower() in ("none", "unset", "default", "default orientation")] or [n for n in shown if n != "Random"]
        if not still:
            raise ToolError("InitialMeshOrientation: no still mode among %r" % shown)
        e.enum(PS, "InitialMeshOrientation", "Mesh Orientation Mode", still[0])
        e.set(PS, "InitialMeshOrientation", "Use Rotation Vector", B(True))
        e.set(PS, "InitialMeshOrientation", "Rotation", DYN(RANDOM_VECTOR))
        e.set(PS, "InitialMeshOrientation", ["Rotation", "Minimum"], V3(0, 0, 0))
        e.set(PS, "InitialMeshOrientation", ["Rotation", "Maximum"], V3(0, 0, 1))
        print("    %s lies flat (orientation mode %r of %r)" % (spec["name"], still[0], shown))
    # ---- over its life: how much of it is drawn (the material dithers the cube away by the particle's alpha), its size
    tool("SetStackInputData", stackInputRef=e.ref(PU, "ScaleColor", "Scale Alpha", "FloatCurve"),
         inputData={"struct": {"refPath": "/Script/NiagaraEditor.NiagaraExt_StackInputData_DataInterface"}, "value": {"propertyValues": curve_json(spec["fade"])}})
    tool("SetStackInputData", stackInputRef=e.ref(PU, "ScaleMeshSize", "Scale Factor", "Value", "FloatCurve"),
         inputData={"struct": {"refPath": "/Script/NiagaraEditor.NiagaraExt_StackInputData_DataInterface"}, "value": {"propertyValues": curve_json(spec["curve"])}})
    # ---- drawn as the engine's cube in one of the two cube materials
    rr = {"system": system, "emitterName": e.name, "rendererIndex": 0}
    tool("SetRendererData", rendererRef=rr, rendererData={"propertyValues": json.dumps({
        "Meshes": [{"mesh": {"refPath": spec["mesh"]}, "scale": {"x": 1, "y": 1, "z": 1}}], "bCastShadows": False,
        "bOverrideMaterials": True, "OverrideMaterials": [{"explicitMat": {"refPath": spec["material"]}}]})})
    return e


def build(name):
    water, water2 = name in WATER, name in WATER2
    where = WATER2_DIR if water2 else (WATER_DIR if water else DIR)        # (DIR: the library's, or what a caller such as build_daynight_fx.py set)
    half, emitters = (WATER2 if water2 else (WATER if water else SYSTEMS))[name]
    system = {"refPath": "%s/%s.%s" % (where, name, name)}
    try:
        summary = tool("GetSystemSummary", system=system)
    except ToolError:
        summary = None
    if summary and summary.get("systemName"):
        # A system DELETED and made again at the same path in one editor session is saved broken (found on 5.9,
        # 2026-12-03: whatever loads the file crashes), so an old one's file is deleted with the editor closed. One
        # that this session made may be emptied and built again (VL_FX_REBUILD=1: a recipe that failed half way).
        if not os.environ.get("VL_FX_REBUILD"):
            raise ToolError("%s exists: close the editor, delete its .uasset, open the editor and run this again" % name)
    else:
        tool("CreateNiagaraSystem", assetName=name, assetPath=where, templateSystem={"refPath": TEMPLATE_SYSTEM})
        summary = tool("GetSystemSummary", system=system)
    for em in summary.get("emitters", []):
        tool("RemoveEmitter", emitterRef={"system": system, "emitterName": em["emitterName"]})
    if any(spec.get("scaled") for spec in emitters):
        tool("AddUserVariables", system=system, variablesToAdd=[
            {"name": "Scale", "type": {"classStructOrEnum": {"refPath": "/Script/Niagara.NiagaraFloat"}, "bIsStatic": False}, "defaultValue": F(1.0)}])
    tints = {spec["tint"]: spec["color"] for spec in emitters if spec.get("tint")}
    if tints:
        tool("AddUserVariables", system=system, variablesToAdd=[
            {"name": k, "type": {"classStructOrEnum": {"refPath": "/Script/CoreUObject.LinearColor"}, "bIsStatic": False}, "defaultValue": RGBA(*c)} for k, c in tints.items()])
    for spec in emitters:
        build_emitter(system, spec)
    xy, down, up = half
    box = {"min": {"x": -xy, "y": -xy, "z": -down}, "max": {"x": xy, "y": xy, "z": up}, "isValid": True}
    # (a property with an edit condition is set after the switch it depends on, in a call of its own)
    # (the second generation's one-shots: a ripple a wading unit, many at once in a big crossing)
    tool("SetSystemData", system=system, systemData={"propertyValues": json.dumps({"bFixedBounds": True, "bOverrideCastShadow": True, "MaxPoolSize": 96 if water2 else 48, "PoolPrimeSize": 0})})
    tool("SetSystemData", system=system, systemData={"propertyValues": json.dumps({"FixedBounds": box, "bCastShadow": False})})
    if water:
        # (the water's effect type: culled beyond 160 m, 48 instances at most; UVLWaterFX caps and pools them besides)
        tool("SetSystemData", system=system, systemData={"propertyValues": json.dumps({"EffectType": {"refPath": WATER_TYPE}})})
    if water2:
        tool("SetSystemData", system=system, systemData={"propertyValues": json.dumps({"EffectType": {"refPath": WATER2_TYPE}})})
    state = tool("GetSystemCompileState", system=system)
    issues = tool("GetStackIssues", system=system)
    bad = [i for i in (issues or {}).get("issues", []) if str(i.get("severity", "")).lower() in ("error", "warning")]
    print("%s: %d emitter(s); compile %s%s" % (name, len(emitters), json.dumps(state)[:200], ("; ISSUES " + json.dumps(bad)[:600]) if bad else ""))


def main(argv):
    bad = 0
    names = []
    for a in (argv or list(SYSTEMS)):
        names += list(WATER) if a == "water" else (list(WATER2) if a == "water2" else [a])
    for name in names:
        try:
            build(name)
        except ToolError as ex:
            bad += 1
            print("%s: FAILED %s" % (name, ex))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
