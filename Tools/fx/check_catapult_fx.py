"""Loads ONE of the catapult's Niagara systems, to prove its file is sound (a system saved broken crashes whatever
loads it). One process a system:

    set VL_FX_CHECK=NS_Cat_FluidFire
    UnrealEditor-Cmd <project> -run=pythonscript -script=<abs>/Tools/fx/check_catapult_fx.py -nullrhi -unattended

Writes Saved/FXCheck/<name>.txt: "OK <class> <emitters>" (no file: the process died loading it).
"""
import os

import unreal

name = os.environ.get("VL_FX_CHECK", "NS_Cat_FluidFire")
out = os.path.join(os.path.abspath(unreal.Paths.project_saved_dir()), "FXCheck")
os.makedirs(out, exist_ok=True)
asset = unreal.load_asset("/Game/FX/catapult/%s" % name)
with open(os.path.join(out, name + ".txt"), "w") as f:
    f.write("OK %s\n" % asset.get_class().get_name() if asset else "MISSING\n")
