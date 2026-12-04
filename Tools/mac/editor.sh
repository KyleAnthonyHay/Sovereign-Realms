#!/bin/sh
# Editor lifecycle for scripted work on macOS (Live Coding does not work there).
#   Tools/mac/editor.sh quit [--force]   save dirty packages, quit, wait until the process and the MCP port are gone
#   Tools/mac/editor.sh build [target]   build SovereignRealmsEditor (editor must be closed); log: Saved/Logs/editor_build.log
#   Tools/mac/editor.sh start            launch on the project and wait for the MCP server (port 8000)
#   Tools/mac/editor.sh rebuild          quit + build + start (stops at the first step that fails)
#   Tools/mac/editor.sh pid              the process id of this project's editor, if it is open
# "The editor" is the UnrealEditor process whose command line holds THIS checkout's .uproject and no -game: a game
# probe in the editor binary (Tools/perf_game.py and friends) and an editor open on another project are never
# touched. quit stops, leaving the editor open, when the dirty packages could not be saved; --force quits anyway
# (unsaved work is lost). The exit status is the step's own: build returns the compiler's.
. "$(dirname "$0")/_env.sh"
PROJECT="$ROOT/SovereignRealms.uproject"
FORCE=0
[ "$2" = "--force" ] && FORCE=1
editor_pid() {
    # (ps prints the whole command line; the path may hold spaces, so it is matched as one fixed string)
    ps -axo pid=,command= | grep -F "UnrealEditor.app/Contents/MacOS/UnrealEditor" | grep -F "$PROJECT" \
        | grep -v -e " -game" -e "grep -F" | awk '{print $1}' | head -1
}
alive() { [ -n "$1" ] && kill -0 "$1" 2>/dev/null; }
listening() { lsof -nP -iTCP:8000 -sTCP:LISTEN >/dev/null 2>&1; }
quit() {
    PID="$(editor_pid)"
    [ -n "$PID" ] || { echo "editor closed (this project's editor was not open)"; return 0; }
    # unsaved packages put up a save dialog that blocks the quit: save them through the Python bridge first, and
    # carry on only when that worked
    if ! python3 "$ROOT/Tools/ue_py.py" -c "import unreal
if not unreal.EditorLoadingAndSavingUtils.save_dirty_packages(True, True):
    raise RuntimeError('save_dirty_packages failed')" 60 >/dev/null 2>&1; then
        if [ $FORCE -ne 1 ]; then
            echo "the editor (pid $PID) could not save its dirty packages (or its Python bridge did not answer): not quitting." >&2
            echo "Save in the editor and run this again, or lose the unsaved work: sh Tools/mac/editor.sh quit --force" >&2
            return 1
        fi
        echo "warning: the dirty packages were not saved; quitting anyway (--force)" >&2
    fi
    # ask this editor to close: through its own bridge (no other editor can hear it), else a plain TERM to its pid
    python3 "$ROOT/Tools/ue_py.py" -c "import unreal; unreal.SystemLibrary.quit_editor()" 10 >/dev/null 2>&1 || kill -TERM "$PID" 2>/dev/null
    i=0
    while alive "$PID"; do
        i=$((i + 1))
        [ $i -eq 20 ] && kill -TERM "$PID" 2>/dev/null
        [ $i -eq 40 ] && kill -KILL "$PID" 2>/dev/null
        [ $i -gt 90 ] && { echo "editor (pid $PID) did not quit" >&2; return 1; }
        sleep 1
    done
    # its crash reporter (a child of the editor, never another editor's) can hold the MCP port for a while
    k=0
    while listening && [ $k -lt 45 ]; do
        k=$((k + 1))
        [ $k -eq 15 ] && pkill -f "CrashReportClient.*$PID" 2>/dev/null
        sleep 1
    done
    listening && echo "warning: port 8000 is still held by another process (lsof -nP -iTCP:8000)" >&2
    echo "editor closed"
}
build() {
    TARGET="${1:-SovereignRealmsEditor}"
    PID="$(editor_pid)"
    [ -z "$PID" ] || { echo "the editor is open (pid $PID): close it first (editor.sh quit), or use rebuild" >&2; return 1; }
    LOG="$ROOT/Saved/Logs/editor_build.log"
    mkdir -p "$ROOT/Saved/Logs"
    # everything the build prints goes to the log; the status is Build.sh's own (a pipe would return the filter's)
    "$UE/Engine/Build/BatchFiles/Mac/Build.sh" "$TARGET" Mac Development -Project="$PROJECT" -WaitMutex > "$LOG" 2>&1
    STATUS=$?
    grep -E "error|warning: |Result:|Total execution|Undefined symbols|ld:" "$LOG" | tail -40
    if [ $STATUS -ne 0 ]; then
        echo "build FAILED (exit $STATUS): $LOG" >&2
    else
        echo "build ok: $TARGET (log: $LOG)"
    fi
    return $STATUS
}
start() {
    PID="$(editor_pid)"
    [ -z "$PID" ] || { echo "the editor is already open (pid $PID)"; return 0; }
    # The OS keeps the MCP port in TIME_WAIT for a while after an editor quits, during which the new editor's MCP
    # server fails to bind (silently). Wait for it first.
    k=0
    while lsof -nP -iTCP:8000 >/dev/null 2>&1 && [ $k -lt 40 ]; do k=$((k + 1)); sleep 1; done
    lsof -nP -iTCP:8000 -sTCP:LISTEN >/dev/null 2>&1 && { echo "port 8000 is held by another process (another editor?): lsof -nP -iTCP:8000" >&2; return 1; }
    sleep 3
    # (-n: a new instance even when an editor is open on another project)
    open -n -a "$UE/Engine/Binaries/Mac/UnrealEditor.app" --args "$PROJECT"
    i=0
    until listening; do
        i=$((i + 1)); [ $i -gt 240 ] && { echo "editor did not start (or its MCP server could not bind port 8000: quit it and start again). If it sits at a macOS prompt ('UnrealEditor.app would like to access files in your Documents folder': asked once per engine release), answer it on the screen." >&2; return 1; }
        sleep 1
    done
    # the port opens before the editor ticks: wait until the Python bridge (Content/Python/init_unreal.py) answers
    j=0
    until python3 "$ROOT/Tools/ue_py.py" -c "print('ok')" 15 >/dev/null 2>&1; do
        rm -f "$ROOT"/Saved/PyInbox/*.py 2>/dev/null
        j=$((j + 1)); [ $j -gt 30 ] && { echo "bridge did not answer" >&2; return 1; }
    done
    echo "editor up (pid $(editor_pid), port after ${i}s, bridge after $((j * 15))s more)"
}
case "$1" in
    quit) quit ;;
    build) build "$2" ;;
    start) start ;;
    rebuild) quit && build && sleep 30 && start ;;
    pid) editor_pid ;;
    *) sed -n 2,12p "$0" ;;
esac
