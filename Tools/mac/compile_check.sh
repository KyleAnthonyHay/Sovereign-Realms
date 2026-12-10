#!/bin/sh
# Does the code compile with Clang on this Mac? A source-only compile in a temporary copy (Source/, Config/ and the
# .uproject): the live project, its Binaries and an open editor are never touched (AGENTS.md, "Sync with dev" step 6).
#   sh Tools/mac/compile_check.sh [--rev <commit>] [--editor-only | --game-only] [--no-unity] [--keep]
#     (no --rev)     the working tree as it is, uncommitted changes included
#     --rev <commit> that commit's files (git archive): the candidate for dev, whatever is checked out or dirty
#     --no-unity     also proves every .cpp compiles on its own (-DisableUnity: a missing #include that a unity
#                    blob hid; slower). The default is the build the editor and the packaging do.
#     --keep         leave the copy in place (its path is printed): a look at the intermediate files
# Both targets by default: SovereignRealmsEditor and SovereignRealms (the game), Mac Development. The whole output
# of each is in Saved/Logs/compile_check_<target>.log. Then Tools/check_stats.py (every troop, ship and building has
# its Stats card). Exit code 0 only when every target compiled and that check passed.
# This is the Clang half of the gate before dev moves (AGENTS.md "Push to dev" step 3); the MSVC half is
# Tools\windows\compile_check.ps1 on the PC.
. "$(dirname "$0")/_env.sh"
REV=""; TARGETS="SovereignRealmsEditor SovereignRealms"; UNITY=""; KEEP=0
while [ $# -gt 0 ]; do
    case "$1" in
        --rev) REV="$2"; [ -n "$REV" ] || { echo "--rev needs a commit" >&2; exit 2; }; shift ;;
        --editor-only) TARGETS="SovereignRealmsEditor" ;;
        --game-only) TARGETS="SovereignRealms" ;;
        --no-unity) UNITY="-DisableUnity" ;;
        --keep) KEEP=1 ;;
        *) sed -n 2,14p "$0"; exit 2 ;;
    esac
    shift
done
# The copy goes under /private/tmp (or $VL_CHECK_TMP), by its real path: not under $TMPDIR. UE 5.9's build
# accelerator (UBA) treats the process's own temporary folder (/var/folders/..., a symlink into /private) specially and
# loses the precompiled header it has just written there ("unable to read PCH file": every .cpp then fails).
BASE="${VL_CHECK_TMP:-/private/tmp}"
COPY="$(mktemp -d "$BASE/sr_compile_check.XXXXXX")" && COPY="$(cd "$COPY" && pwd -P)" || { echo "cannot make a temporary folder in $BASE" >&2; exit 1; }
cleanup() { [ $KEEP -eq 1 ] && echo "the copy is kept: $COPY" || rm -rf "$COPY"; }
trap cleanup EXIT
trap 'exit 130' INT TERM
if [ -n "$REV" ]; then
    SHA="$(git -C "$ROOT" rev-parse --verify --short "$REV^{commit}" 2>/dev/null)" || { echo "no such commit: $REV" >&2; exit 2; }
    git -C "$ROOT" archive "$SHA" Source Config SovereignRealms.uproject > "$COPY/src.tar" && tar -xf "$COPY/src.tar" -C "$COPY" && rm -f "$COPY/src.tar" \
        || { echo "could not read the files of $SHA" >&2; exit 1; }
    WHAT="commit $SHA"
else
    cp -R "$ROOT/Source" "$ROOT/Config" "$ROOT/SovereignRealms.uproject" "$COPY/" || { echo "could not copy the sources" >&2; exit 1; }
    WHAT="the working tree ($(git -C "$ROOT" rev-parse --short HEAD 2>/dev/null)$(git -C "$ROOT" diff --quiet HEAD -- Source Config SovereignRealms.uproject 2>/dev/null || echo ' + uncommitted changes'))"
fi
mkdir -p "$ROOT/Saved/Logs"
echo "compile check: $WHAT, Unreal Engine $UE_VERSION, Clang${UNITY:+, no unity}"
FAILED=""
for T in $TARGETS; do
    LOG="$ROOT/Saved/Logs/compile_check_$T.log"
    START=$(date +%s)
    "$UE/Engine/Build/BatchFiles/Mac/Build.sh" "$T" Mac Development -Project="$COPY/SovereignRealms.uproject" $UNITY > "$LOG" 2>&1
    STATUS=$?
    grep -E "error|Result:|Total execution|Undefined symbols|ld:" "$LOG" | tail -25
    if [ $STATUS -eq 0 ]; then
        echo "$T: ok ($(( $(date +%s) - START )) s; $LOG)"
    else
        echo "$T: FAILED (exit $STATUS; $LOG)"
        FAILED="$FAILED $T"
    fi
done
# the Stats screen: a card and a picture for every troop, ship and building (Tools/check_stats.py, on the working
# tree's files whatever --rev is: a unit added without its card stops dev moving; README: Stats)
python3 "$ROOT/Tools/check_stats.py" || FAILED="$FAILED stats"
[ -z "$FAILED" ] || { echo "compile check FAILED:$FAILED"; exit 1; }
echo "compile check passed: $WHAT"
