#!/bin/sh
# Package a standalone Mac build:  sh Tools/mac/package.sh [Shipping|Development]
# Result: Builds/Mac/SovereignRealms.app (double-click it; first time: right-click > Open, it is unsigned);
# Development: Builds/Mac/SovereignRealms-Development.app, so that the two builds stay side by side (as on Windows).
#   Shipping (the default)   the build to play: no console, no log, no test hooks (the command inbox Saved/VLCommands.txt
#                            and vl.Record are compiled out), no debug files, its symbols stripped
#   Development              for tests: the ~ console, the log, the command inbox; about 200 MB bigger
# VL_STRIP=0 leaves the Shipping executable's symbols in (crash reports with names; about 100 MB more).
# The engine's own -archive step copies an app without its game data on this setup, so the complete staged app is
# copied instead: into a temporary app beside the destination, checked (the executable, the cooked data), and only
# then put in the old build's place. A failed copy or an incomplete app leaves the old build as it was, and the
# script exits 1. Close the editor first (the game and the editor fight over the audio device otherwise), and quit
# the game: a build that is running is not replaced.
. "$(dirname "$0")/_env.sh"
CONFIG="${1:-Shipping}"
case "$CONFIG" in
    Shipping) EXTRA="-nodebuginfo" ;;
    Development) EXTRA="" ;;
    *) echo "usage: sh Tools/mac/package.sh [Shipping|Development]"; exit 2 ;;
esac
if [ "$CONFIG" = "Shipping" ]; then RUNNING="$ROOT/Builds/Mac/SovereignRealms.app"; else RUNNING="$ROOT/Builds/Mac/SovereignRealms-$CONFIG.app"; fi
if ps -axo command= | grep -F "$RUNNING/Contents/MacOS/" | grep -v "grep -F" >/dev/null; then
    echo "the game is running from $RUNNING: quit it first"; exit 1
fi
mkdir -p "$ROOT/Saved"
"$UE/Engine/Build/BatchFiles/RunUAT.sh" BuildCookRun -project="$ROOT/SovereignRealms.uproject" -platform=Mac \
    -clientconfig="$CONFIG" -specifiedarchitecture=arm64 -build -cook -stage -pak -noP4 -utf8output $EXTRA > "$ROOT/Saved/package.log" 2>&1 \
    || { echo "packaging failed: see Saved/package.log"; exit 1; }
# (a Shipping build stages as SovereignRealms-Mac-Shipping.app on some setups: take whichever app was staged last)
STAGED="$ROOT/Saved/StagedBuilds/Mac/SovereignRealms.app"
[ "$CONFIG" = "Shipping" ] && [ -d "$ROOT/Saved/StagedBuilds/Mac/SovereignRealms-Mac-Shipping.app" ] \
    && [ "$ROOT/Saved/StagedBuilds/Mac/SovereignRealms-Mac-Shipping.app" -nt "$STAGED" ] && STAGED="$ROOT/Saved/StagedBuilds/Mac/SovereignRealms-Mac-Shipping.app"
[ -d "$STAGED" ] || { echo "packaging failed: no staged app at $STAGED (see Saved/package.log)"; exit 1; }
if [ "$CONFIG" = "Shipping" ]; then DEST="$ROOT/Builds/Mac/SovereignRealms.app"; else DEST="$ROOT/Builds/Mac/SovereignRealms-$CONFIG.app"; fi
mkdir -p "$ROOT/Builds/Mac" || { echo "packaging failed: cannot make $ROOT/Builds/Mac"; exit 1; }
# the new app is put together beside the destination (the same volume: the swap at the end is two renames)
APP="$ROOT/Builds/Mac/.$(basename "$DEST").new.$$"
OLD="$ROOT/Builds/Mac/.$(basename "$DEST").old.$$"
trap 'rm -rf "$APP"' EXIT
rm -rf "$APP"
ditto "$STAGED" "$APP" || { echo "packaging failed: could not copy $STAGED to $APP (the old build is untouched)"; exit 1; }
# no debug files in the app (a .dSYM would be kept beside it, in Builds/Mac/Symbols, never inside)
find "$APP" -name "*.dSYM" -prune -print 2>/dev/null | while read -r D; do
    mkdir -p "$ROOT/Builds/Mac/Symbols" && rm -rf "$ROOT/Builds/Mac/Symbols/$(basename "$D")" && mv "$D" "$ROOT/Builds/Mac/Symbols/"
done
if [ "$CONFIG" = "Shipping" ] && [ "${VL_STRIP:-1}" != "0" ]; then
    # the executable's symbol table goes (the copy in Builds only: the staged app keeps it), then the app is signed
    # again as it was: ad hoc, with the same entitlements (the sandbox: it is where the saved settings live)
    EXE="$APP/Contents/MacOS/$(/usr/libexec/PlistBuddy -c 'Print :CFBundleExecutable' "$APP/Contents/Info.plist" 2>/dev/null || echo SovereignRealms)"
    ENT="$ROOT/Saved/package.entitlements.plist"
    if [ -f "$EXE" ] && codesign -d --entitlements "$ENT" --xml "$APP" 2>/dev/null; then
        BEFORE=$(stat -f %z "$EXE"); BAK="$ROOT/Saved/package.unstripped"     # (outside the app: a file left in the bundle fails the signature)
        cp "$EXE" "$BAK"
        if xcrun strip -x "$EXE" 2>>"$ROOT/Saved/package.log" \
            && { if [ -s "$ENT" ]; then codesign --force --sign - --entitlements "$ENT" --timestamp=none --generate-entitlement-der "$APP"; else codesign --force --sign - --timestamp=none "$APP"; fi; } >>"$ROOT/Saved/package.log" 2>&1 \
            && codesign --verify --strict "$APP" >>"$ROOT/Saved/package.log" 2>&1; then
            rm -f "$BAK"
            echo "stripped: executable $((BEFORE / 1048576)) MB -> $(($(stat -f %z "$EXE") / 1048576)) MB"
        else
            # anything went wrong: the executable as it was staged, signed as it was
            mv -f "$BAK" "$EXE"
            ditto "$STAGED/Contents/_CodeSignature" "$APP/Contents/_CodeSignature" 2>/dev/null
            echo "warning: the symbols could not be stripped (see Saved/package.log); the app is as staged"
        fi
    else
        echo "warning: the symbols were not stripped (no executable or no signature to read); the app is as staged"
    fi
fi
# complete? the executable and the cooked data (the pak and its container), before the old build makes way
EXE="$APP/Contents/MacOS/$(/usr/libexec/PlistBuddy -c 'Print :CFBundleExecutable' "$APP/Contents/Info.plist" 2>/dev/null || echo SovereignRealms)"
PAKS="$APP/Contents/UE/SovereignRealms/Content/Paks"
[ -x "$EXE" ] || { echo "packaging failed: no executable at $EXE (the old build is untouched)"; exit 1; }
for F in "$PAKS/SovereignRealms-Mac.pak" "$PAKS/SovereignRealms-Mac.utoc" "$PAKS/SovereignRealms-Mac.ucas"; do
    [ -s "$F" ] || { echo "packaging failed: no cooked data at $F (the old build is untouched)"; exit 1; }
done
# the swap: the old build aside, the new one in, the old one gone; put back if the new one cannot be moved in
if [ -e "$DEST" ]; then
    mv "$DEST" "$OLD" || { echo "packaging failed: could not move the old build $DEST aside"; exit 1; }
fi
if ! mv "$APP" "$DEST"; then
    [ -e "$OLD" ] && mv "$OLD" "$DEST"
    echo "packaging failed: could not move the new build to $DEST (the old build is back in place)"; exit 1
fi
rm -rf "$OLD"
trap - EXIT
echo "built: $DEST ($CONFIG, $(du -sh "$DEST" | cut -f1))"
