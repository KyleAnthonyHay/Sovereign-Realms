#!/usr/bin/env python3
"""Builds the day and night's Niagara systems, /Game/FX/daynight/NS_TorchFlame and NS_FireflyPocket, with the effects
library's builder (Tools/fx/build_fx_library.py: the same cube emitters, the same two cube materials of /Game/FX/vfx, so a
torch's fire is the library's fire, smaller):

    Tools/.venv/Scripts/python -I Tools/fx/build_daynight_fx.py [NS_TorchFlame | NS_FireflyPocket]

The editor must be open on the project with  -EnablePlugins=NiagaraToolsets  (UE_MCP_URL: its MCP server). Save after.

  NS_TorchFlame      on a torch's head (UVLTorch): a dozen small cubes of flame a second rising 15 cm, a few hotter ones
                     inside, an ember or two a second drifting up and away. About 9 cubes alive.
  NS_FireflyPocket   one pocket of fireflies (UVLDayNight): about eight small yellow-green cubes (1.2 a second living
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
E = fx.E

FIREFLY = (1.1, 1.8, 0.4)         # (what the cube gives off: M_FX_CubeGlow, Brightness 1)
BLINK = [(0.0, 0.0), (0.10, 1.0), (0.24, 0.15), (0.40, 1.0), (0.56, 0.1), (0.72, 1.0), (0.86, 0.3), (1.0, 0.0)]

TORCH = fx.flames(size=(4.5, 8.5), radius=3.0, speed=42, rate=10, sparks=1.3)
for e in TORCH:
    e["gravity"] = tuple(g * 0.5 for g in e["gravity"])
    if e["name"] == "Sparks":
        e["size"] = (1.2, 2.2)

fx.DIR = "/Game/FX/daynight"
fx.SYSTEMS = {
    # (the library's fire, a tenth the size: dim red tips, orange, a small yellow-white core; only the core is bright,
    # a bright red bleaches to salmon under the tone mapper)
    "NS_TorchFlame": ((60, 30, 110), TORCH),
    "NS_FireflyPocket": ((520, 200, 320), [
        E("Flies", rate=1.2, life=(5.0, 8.0), color=FIREFLY, value=(0.8, 1.0), size=(3.0, 5.5), radius=360, flat=0.36, cone=180, speed=(5, 16), gravity=(0, 0, 0), drag=0.15,
          spin=0.3, curve=BLINK, material=fx.GLOW)]),
}

if __name__ == "__main__":
    sys.exit(fx.main(sys.argv[1:]))
