#!/usr/bin/env python3
"""A picture of the open editor level through a reference scene's camera, offscreen (the editor's MCP scene capture:
Tools/ue59/capture.py's way), and the side-by-side with the reference.

    python Tools/refscenes/refshot.py <scene> <out.png> [--view x y z pitch_down bearing hfov] [--size WxH] [--compare out.png]

Default: the scene's RefCam (SourceArt/RefScenes/<scene>.json) at the reference's size.
"""
import argparse
import base64
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "Tools"))
sys.path.insert(0, os.path.join(ROOT, "Tools", "ue59"))
import ue_mcp  # noqa: E402
import capture as cap  # noqa: E402


def shoot(out, loc, pitch, yaw, hfov, w, h, mode="Lit"):
    worlds = json.loads(cap._text(ue_mcp.rpc("tools/call", {"name": "call_tool", "arguments": {
        "toolset_name": "SceneCaptureToolset.SceneCaptureToolset", "tool_name": "ListWorlds", "arguments": {}}})))["returnValue"]
    world = next(wd["world"] for wd in worlds if wd["worldType"] == "Editor")
    args = {"world": world, "mode": mode,
            "camera": {"location": {"x": loc[0], "y": loc[1], "z": loc[2]}, "rotation": {"pitch": pitch, "yaw": yaw, "roll": 0}, "fOV": hfov},
            "options": {"width": w, "height": h, "screenPercentage": 1.0, "visualizationSubMode": ""}}
    res = ue_mcp.rpc("tools/call", {"name": "call_tool", "arguments": {
        "toolset_name": "SceneCaptureToolset.SceneCaptureToolset", "tool_name": "Capture", "arguments": args}})
    data = cap._image(res)
    if not data:
        raise RuntimeError("no image: " + json.dumps(res)[:2000])
    with open(out, "wb") as f:
        f.write(base64.b64decode(data))
    return out


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("scene")
    ap.add_argument("out")
    ap.add_argument("--view", type=float, nargs=6)
    ap.add_argument("--size")
    ap.add_argument("--compare")
    a = ap.parse_args()
    lay = json.load(open(os.path.join(ROOT, "SourceArt", "RefScenes", a.scene + ".json")))["camera"]
    w, h = lay["width"], lay["height"]
    loc, pitch, yaw, hfov = lay["location"], lay["pitch"], lay["yaw"], lay["hfov"]
    if a.view:
        x, y, z, pd, bearing, hfov = a.view
        loc, pitch, yaw = [x * 100.0, -y * 100.0, z * 100.0], -pd, bearing - 90.0
    if a.size:
        w, h = (int(v) for v in a.size.split("x"))
    print("saved", shoot(a.out, loc, pitch, yaw, hfov, w, h))
    if a.compare:
        sys.path.insert(0, HERE)
        import refland
        refland.side_by_side(os.path.join(ROOT, "SourceArt", "RefScenes", "Reference", a.scene + "_target.png"), a.out, a.compare)
        print("compare", a.compare)
