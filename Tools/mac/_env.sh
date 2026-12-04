# Shared by the scripts in Tools/mac (source it:  . "$(dirname "$0")/_env.sh").
# Where things are on this machine, said the same way as Tools/vl_env.py and Tools/windows/_env.ps1:
#   ROOT          the repo
#   UE_VERSION    the project's engine release: the .uproject's EngineAssociation, exactly ("5.9")
#   UE            the engine: /Users/Shared/Epic Games/UnrealInstall/UE_<UE_VERSION>, and its Engine/Build/Build.version
#                 must say that release. Nothing else is tried: no other installed release, no default version.
#                 $UE_ROOT replaces it for an intentional comparison (another engine): a different release is then
#                 allowed, with a warning. Never save assets from an editor of another release.
# A script that sources this stops (exit 1) with the reason when the engine cannot be resolved.
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
UE_VERSION="$(sed -n 's/.*"EngineAssociation"[^"]*"\([^"]*\)".*/\1/p' "$ROOT/SovereignRealms.uproject" 2>/dev/null | head -1)"
[ -n "$UE_VERSION" ] || { echo "cannot read EngineAssociation from $ROOT/SovereignRealms.uproject" >&2; exit 1; }
if [ -n "$UE_ROOT" ]; then UE="${UE_ROOT%/}"; else UE="/Users/Shared/Epic Games/UnrealInstall/UE_$UE_VERSION"; fi
[ -f "$UE/Engine/Build/Build.version" ] || {
    echo "no Unreal Engine $UE_VERSION at $UE (install it with the Epic launcher, or set UE_ROOT to an engine's folder)" >&2; exit 1; }
UE_FOUND="$(sed -n 's/.*"MajorVersion"[^0-9]*\([0-9]*\).*/\1/p' "$UE/Engine/Build/Build.version" | head -1).$(sed -n 's/.*"MinorVersion"[^0-9]*\([0-9]*\).*/\1/p' "$UE/Engine/Build/Build.version" | head -1)"
if [ "$UE_FOUND" != "$UE_VERSION" ]; then
    if [ -n "$UE_ROOT" ]; then
        echo "warning: UE_ROOT is Unreal Engine $UE_FOUND, the project is on $UE_VERSION (a comparison: save no assets with it)" >&2
    else
        echo "the engine at $UE is $UE_FOUND, the project is on $UE_VERSION (set UE_ROOT to use another engine on purpose)" >&2; exit 1
    fi
fi
