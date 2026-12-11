"""Second-generation water: a map's drawn surface (SM_<Name>Water2) baked again from Saved/<Name>/SM_<Name>Water2.bin
(Tools/ue59/water2_plan.py), THE MESH ONLY: no level is opened or saved (the Water System's body holds the mesh by its
path), so it can run headless beside other agents' editors:

    echo Valley2 > Saved/Water3/bake_name.txt            # Valley2 | Highcliff | Valley
    UnrealEditor-Cmd.exe <uproject> -run=pythonscript -script=<abs>/Tools/ue59/water2_bake_surface.py -unattended -nullrhi

No session may have that map open (a -game run holds the .uasset: the save then fails with "Error Code 32" in the log
while this prints success). Check the .uasset's time afterwards. Tools/ue59/water2_bodies.py (BAKE=True) does the same
and makes the level's bodies and fall markers again: use that when the falls themselves moved.
"""
import os

import unreal

ROOT = os.path.abspath(unreal.Paths.project_dir())
name = open(os.path.join(ROOT, "Saved", "Water3", "bake_name.txt")).read().strip()
mat = unreal.EditorAssetLibrary.load_asset("/Game/Materials/water2/MI_W2_Water")
assert mat is not None
V = {"VALLEY": name, "STEPS": ["-"], "__name__": "build_valley"}
exec(open(os.path.join(ROOT, "Tools", "ue59", "build_valley.py")).read(), V)
unreal.log("W3BAKE baked SM_%sWater2: %s triangles" % (name, V["bake"]("SM_%sWater2" % name, False, False, mat)))
