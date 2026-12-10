"""A second Python inbox for THIS editor alone (10 Dec 2026).

Tools/ue_py.py drops scripts into Saved/PyInbox, and every editor-binary process of the checkout serves that folder:
the editor, but also every `-game` test another agent has running. Whichever takes a file first runs it, so an editor
script can land in a game. Run this once in the editor (through the shared inbox: it refuses to run in a game, so send
it again until the editor has taken it):

    python Tools/ue_py.py -c "INBOX='PyInbox_refresh'; exec(open(r'<abs>/Tools/ue_py_private.py', encoding='utf-8').read())"

and from then on send that editor's scripts with the inbox named:

    VL_PY_INBOX=PyInbox_refresh python Tools/ue_py.py <script.py> [timeout]

No game listens there. The bridge is Tools/ue_py_bridge.py's, on another folder.
"""
import unreal

if unreal.get_editor_subsystem(unreal.LevelEditorSubsystem) is None:
    raise RuntimeError("the editor's, not a game's")


def _make(name):
    # (everything the tick needs is in this closure: the shared bridge clears a script's globals when it has run)
    import contextlib
    import gc
    import glob
    import io
    import os
    import sys
    import traceback
    import unreal

    inbox = os.path.join(os.path.abspath(unreal.Paths.project_saved_dir()), name)
    os.makedirs(inbox, exist_ok=True)
    state = {"t": 0.0}

    def tick(dt):
        state["t"] += dt
        if state["t"] < 0.2:
            return
        state["t"] = 0.0
        for path in sorted(glob.glob(os.path.join(inbox, "*.py"))):
            try:
                with open(path, encoding="utf-8") as f:
                    src = f.read()
                os.remove(path)
            except OSError:
                continue
            buf = io.StringIO()
            status = "OK"
            ns = {"__name__": "__main__", "__file__": path, "unreal": unreal}
            try:
                with contextlib.redirect_stdout(buf):
                    exec(compile(src, path, "exec"), ns)
            except BaseException:
                status = "ERR"
                buf.write(traceback.format_exc())
            ns.clear()
            sys.last_traceback = sys.last_value = sys.last_type = None
            gc.collect()
            tmp = path[:-3] + ".tmp"
            with open(tmp, "w", encoding="utf-8") as f:
                f.write(status + "\n" + buf.getvalue())
            os.replace(tmp, path[:-3] + ".out")

    return inbox, tick


_name = globals().get("INBOX", "PyInbox_private")
_key = "_sr_py_bridge_" + _name
if getattr(unreal, _key, None) is not None:
    unreal.unregister_slate_post_tick_callback(getattr(unreal, _key))
_inbox, _tick = _make(_name)
setattr(unreal, _key, unreal.register_slate_post_tick_callback(_tick))
print("private inbox:", _inbox)
