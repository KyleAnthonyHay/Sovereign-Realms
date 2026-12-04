#!/bin/sh
# The Valley from scratch (the 5.9 editor open on the project, Tools/ue_py_bridge.py running): plan, bake, level,
# forest, river. A thin wrapper of Tools/ue59/valley_rebuild.py for sh on macOS and Git Bash on Windows:
#   sh Tools/ue59/valley_rebuild.sh [steps] [--forest-timeout 420] [--no-plan] [--no-forest]
# The Python: $PY if set, else the checkout's Tools/.venv, else python3 / python on PATH. The exit code is the
# driver's (non-zero: a step failed and the run stopped there).
cd "$(dirname "$0")/../.." || exit 1
if [ -n "$PY" ]; then :
elif [ -x Tools/.venv/bin/python ]; then PY=Tools/.venv/bin/python
elif [ -x Tools/.venv/Scripts/python.exe ]; then PY=Tools/.venv/Scripts/python.exe
elif command -v python3 >/dev/null 2>&1; then PY=python3
else PY=python
fi
exec "$PY" Tools/ue59/valley_rebuild.py "$@"
