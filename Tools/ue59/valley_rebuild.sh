#!/bin/sh
# The Valley from scratch (the 5.9 editor open on the project, Tools/ue_py_bridge.py running): plan, bake, level, forest.
#   sh Tools/ue59/valley_rebuild.sh [steps]      steps: the STEPS of build_valley.py without 'forest' (default all)
set -e
cd "$(dirname "$0")/../.."
PY=${PY:-/c/Dev/SovereignRealms/Tools/.venv/Scripts/python.exe}
R=$(pwd -W 2>/dev/null || pwd)
STEPS=${1:-"'assets','terrain','level'"}
$PY Tools/ue59/valley_plan.py | grep -v "^  "
$PY Tools/ue_py.py -c "STEPS=[$STEPS]; exec(open(r'$R/Tools/ue59/build_valley.py').read())" 3000 | tail -4
$PY Tools/ue_py.py -c "PHASE='generate'; exec(open(r'$R/Tools/ue59/valley_forest.py').read())" 600 | tail -1
for i in 1 2 3 4 5 6 7 8 9 10 11 12; do                     # (the graph runs over the editor's ticks)
  sleep 30
  $PY Tools/ue_py.py -c "PHASE='count'; exec(open(r'$R/Tools/ue59/valley_forest.py').read())" 600 | grep -q SM_Tree && break
done
sleep 30
$PY Tools/ue_py.py -c "PHASE='bake'; exec(open(r'$R/Tools/ue59/valley_forest.py').read())" 1800 | tail -3
$PY Tools/ue_py.py -c "MODE='river'; exec(open(r'$R/Tools/ue59/valley_water.py').read())" 600 | tail -1
