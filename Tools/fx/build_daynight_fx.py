#!/usr/bin/env python3
"""Builds the day and night's Niagara systems, /Game/FX/daynight/NS_TorchFlame and NS_FireflyPocket, with the effects
library's builder (Tools/fx/build_fx_library.py: the same soft sprite emitters and materials of /Game/FX/vfx, so a
torch's fire is the library's fire, smaller; delete the .uasset first, the editor closed, as there):

    Tools/.venv/Scripts/python -I Tools/fx/build_daynight_fx.py [NS_TorchFlame | NS_FireflyPocket]

The editor must be open on the project with  -EnablePlugins=NiagaraToolsets  (UE_MCP_URL: its MCP server). Save after.

  NS_TorchFlame      on a torch's head (UVLTorch): a dozen small licks of flame a second (sprites), a few hotter ones
                     inside, a spark or two a second drifting up and away. About 9 sprites alive. All in the torch's own
                     frame (local space): one flame, carried, that the game sways (UVLTorch::SwayFlame).
  NS_FireflyPocket   one pocket of fireflies (UVLDayNight): about eight small yellow-green dots of light (1.2 a second living
                     5 to 8 s; it was 1.5 a second until the owner asked for a fifth fewer, 2026-12-03) drifting slowly in a flat
                     ball 3.6 m across the ground and 1.3 m deep; each BLINKS (its size over its 5 to 8 seconds: out,
                     lit, dim, lit, dim, lit, out) and a pocket switched off lets those in the air finish, so it fades.
"""
import importlib.util
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
LIB = os.environ.get("VL_FX_LIB") or os.path.join(HERE, "build_fx_library.py")
spec = importlib.util.spec_from_file_location("build_fx_library", LIB)
fx = importlib.util.module_from_spec(spec)
spec.loader.exec_module(fx)
S = fx.S

BLINK = [(0.0, 0.0), (0.10, 1.0), (0.24, 0.15), (0.40, 1.0), (0.56, 0.1), (0.72, 1.0), (0.86, 0.3), (1.0, 0.0)]

# (the library's fire, a tenth the size, with the torch's own material: a 2 cm depth fade, it stands on the torch's head)
# (the owner, later the same day: "the fires from the torches should be a bit bigger": 1.4 times what they were first)
# (the owner, 2026-12-07: "it seems to have a dotted trail behind it. I just want it to be one flame ... sway over to the
# left and ... right, similar to how a flower or a grass blade would behave in the wind": its licks lived in the world, so
# a running man left a line of them behind him. Now all of it lives in the torch's frame (local), each lick drawn along
# its rise, and the game leans the whole flame away from the way it is carried, on a spring: UVLTorch::SwayFlame)
TORCH = fx.flames(size=(31, 45), radius=2.6, speed=34, rate=12, spark_rate=1.5, material=fx.FIRE_TORCH, life=(0.34, 0.56),
                  spark=fx.sparks(1.3, 2.0, 55, width=1.0, length=(2.5, 5.0), life=(0.5, 1.0), cone=24), local=True)

fx.DIR = "/Game/FX/daynight"
fx.SYSTEMS = {
    "NS_TorchFlame": ((70, 30, 130), TORCH),
    # (soft dots of light, each blinking: its size over its 5 to 8 seconds is out, lit, dim, lit, dim, lit, out)
    "NS_FireflyPocket": ((700, 200, 320), [
        S("Flies", fx.SPARK, rate=3.0, life=(5.0, 8.0), color=fx.FIREFLY, value=(0.8, 1.0), size=(10.0, 17.0), radius=520, flat=0.2, cone=180, speed=(5, 16),
          gravity=(0, 0, 0), drag=0.15, grow=BLINK, fade=fx.SOLID, turn=False)]),
}

if __name__ == "__main__":
    sys.exit(fx.main(sys.argv[1:]))
