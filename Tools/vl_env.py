"""Where things are on this machine, for the tools that run on both macOS and Windows.

    ROOT                the repo
    engine_root()       the Unreal install of the project's release, and no other: the .uproject's EngineAssociation
                        ("5.9") is looked up exactly (macOS: /Users/Shared/Epic Games/UnrealInstall/UE_<version>;
                        Windows: the launcher's registry entry, else C:/Program Files/Epic Games/UE_<version>) and
                        its Engine/Build/Build.version must say that release. Not installed, or another release
                        there: EngineNotFound (the tool stops with the reason); no newer install is picked instead.
                        $UE_ROOT replaces the lookup for an intentional comparison on another engine: a different
                        release is then allowed, with a warning (never save assets from it).
    engine_version(dir) "5.9" from an engine's Build.version (None when there is none)
    tools_python()      the Python of the offline tools: the checkout's Tools/.venv if it is there (numpy, pillow,
                        scipy: Tools/requirements.txt), else the one running
    editor_binary()     UnrealEditor (the windowed one), editor_cmd_binary() the one for headless runs
    editor_log()        the editor's log of this project
    blender_binary()    $BLENDER if set, else the platform's usual place

The shell side says the same thing: Tools/mac/_env.sh (UE_ROOT, BLENDER) and Tools/windows/_env.ps1.
`python Tools/vl_env.py` prints what was found.
"""
import glob
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PROJECT = os.path.join(ROOT, "SovereignRealms.uproject")
WINDOWS = sys.platform.startswith("win")
MAC = sys.platform == "darwin"


class EngineNotFound(SystemExit):
    """The project's engine could not be resolved. A SystemExit: a tool that does not catch it stops with the reason."""


def _association():
    try:
        with open(PROJECT, encoding="utf-8") as f:
            m = re.search(r'"EngineAssociation"\s*:\s*"([^"]+)"', f.read())
        return m.group(1) if m else None
    except OSError:
        return None


PREFERRED = _association()      # the project's EngineAssociation (None: unreadable; engine_root() then says so)
_warned = set()


def engine_version(root):
    """'5.9' from <root>/Engine/Build/Build.version, None when the file is missing or unreadable."""
    try:
        with open(os.path.join(root, "Engine", "Build", "Build.version"), encoding="utf-8") as f:
            v = json.load(f)
        return "%d.%d" % (v["MajorVersion"], v["MinorVersion"])
    except (OSError, ValueError, KeyError, TypeError):
        return None


def _candidates(want):
    if WINDOWS:
        try:      # the launcher records each install here
            import winreg
            with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"SOFTWARE\EpicGames\Unreal Engine\%s" % want) as key:
                yield winreg.QueryValueEx(key, "InstalledDirectory")[0]
        except (ImportError, OSError):
            pass
        yield os.path.join(os.environ.get("ProgramFiles", r"C:\Program Files"), "Epic Games", "UE_" + want)
    elif MAC:
        yield "/Users/Shared/Epic Games/UnrealInstall/UE_" + want
    else:
        yield os.path.expanduser("~/UnrealEngine")


def engine_root():
    want = PREFERRED
    env = os.environ.get("UE_ROOT")
    if env:
        env = env.rstrip("/\\") or env
        have = engine_version(env)
        if have is None:
            raise EngineNotFound("UE_ROOT is set to '%s' but there is no engine there (no Engine/Build/Build.version)" % env)
        if have != want and env not in _warned:
            _warned.add(env)
            sys.stderr.write("warning: UE_ROOT is Unreal Engine %s, the project is on %s (a comparison: save no assets with it)\n" % (have, want))
        return env
    if not want:
        raise EngineNotFound("cannot read EngineAssociation from %s (set UE_ROOT to use an engine on purpose)" % PROJECT)
    seen = []
    for root in _candidates(want):
        root = root.rstrip("/\\")
        have = engine_version(root)
        if have == want:
            return root
        seen.append("%s (%s)" % (root, "Unreal Engine " + have if have else "no engine"))
    raise EngineNotFound("Unreal Engine %s, the project's release, is not installed: looked at %s. Install it with the Epic "
                         "launcher, or set UE_ROOT to use another engine on purpose." % (want, "; ".join(seen)))


def tools_python():
    for rel in (("Scripts", "python.exe"), ("bin", "python")):
        venv = os.path.join(ROOT, "Tools", ".venv", *rel)
        if os.path.isfile(venv):
            return venv
    return sys.executable


def editor_binary():
    ue = engine_root()
    if WINDOWS:
        return os.path.join(ue, "Engine", "Binaries", "Win64", "UnrealEditor.exe")
    if MAC:
        return os.path.join(ue, "Engine", "Binaries", "Mac", "UnrealEditor.app", "Contents", "MacOS", "UnrealEditor")
    return os.path.join(ue, "Engine", "Binaries", "Linux", "UnrealEditor")


def editor_cmd_binary():
    """Headless runs: on Windows UnrealEditor-Cmd.exe (a console program: its exit is waited for); elsewhere the editor's own."""
    if WINDOWS:
        return os.path.join(engine_root(), "Engine", "Binaries", "Win64", "UnrealEditor-Cmd.exe")
    return editor_binary()


def editor_log():
    if MAC:      # (the editor's log is outside the project there)
        return os.path.expanduser("~/Library/Logs/Unreal Engine/SovereignRealmsEditor/SovereignRealms.log")
    return os.path.join(ROOT, "Saved", "Logs", "SovereignRealms.log")


def blender_binary():
    env = os.environ.get("BLENDER")
    if env:
        return env
    if WINDOWS:
        base = os.path.join(os.environ.get("ProgramFiles", r"C:\Program Files"), "Blender Foundation")
        found = sorted(glob.glob(os.path.join(base, "Blender*", "blender.exe")))
        return found[-1] if found else "blender"
    if MAC:
        return "/Applications/Blender.app/Contents/MacOS/Blender"
    return "blender"


if __name__ == "__main__":
    try:
        ue = engine_root()
    except EngineNotFound as e:
        print("engine      NOT RESOLVED: %s" % e)
        sys.exit(1)
    print("%-11s %s (Unreal Engine %s; the project: %s)" % ("engine", ue, engine_version(ue), PREFERRED))
    for name, value in (("root", ROOT), ("editor", editor_binary()), ("editor log", editor_log()), ("python", tools_python()), ("blender", blender_binary())):
        print("%-11s %s%s" % (name, value, "" if os.path.exists(value) else "   (not found)"))
