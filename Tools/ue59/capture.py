#!/usr/bin/env python3
"""Offscreen captures of the open 5.9 editor's level through the editor's own MCP server (SceneCaptureToolset.Capture):
no viewport, no window in front, any view mode (Lit, Wireframe, VisualizeNanite, VisualizeVirtualShadowMap, ...).

    python Tools/ue59/capture.py <out.png> <target x y z> <distance> <pitch> <yaw> [--mode Lit] [--sub triangles]
                                 [--fov 60] [--size 1600x900]
The camera looks at the target from `distance` cm, `pitch` degrees down, facing `yaw` (0 = +X, 90 = +Y).
"""
import argparse
import base64
import json
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import ue_mcp  # noqa: E402


def capture(out, target, distance, pitch, yaw, mode="Lit", sub="", fov=60.0, size="1600x900"):
    w, h = (int(v) for v in size.split("x"))
    p, y = math.radians(pitch), math.radians(yaw)
    loc = (target[0] - math.cos(p) * math.cos(y) * distance, target[1] - math.cos(p) * math.sin(y) * distance, target[2] + math.sin(p) * distance)
    worlds = json.loads(_text(ue_mcp.rpc("tools/call", {"name": "call_tool", "arguments": {
        "toolset_name": "SceneCaptureToolset.SceneCaptureToolset", "tool_name": "ListWorlds", "arguments": {}}})))["returnValue"]
    world = next(wd["world"] for wd in worlds if wd["worldType"] == "Editor")
    args = {"world": world, "mode": mode,
            "camera": {"location": {"x": loc[0], "y": loc[1], "z": loc[2]}, "rotation": {"pitch": -pitch, "yaw": yaw, "roll": 0}, "fOV": fov},
            "options": {"width": w, "height": h, "screenPercentage": 1.0, "visualizationSubMode": sub}}
    res = ue_mcp.rpc("tools/call", {"name": "call_tool", "arguments": {
        "toolset_name": "SceneCaptureToolset.SceneCaptureToolset", "tool_name": "Capture", "arguments": args}})
    data = _image(res)
    if not data:
        raise RuntimeError("no image: " + json.dumps(res)[:2000])
    with open(out, "wb") as f:
        f.write(base64.b64decode(data))
    print("saved", out)


def _text(res):
    if res is None or "error" in res:
        raise RuntimeError(json.dumps(res)[:2000])
    return "".join(c.get("text", "") for c in res["result"].get("content", []))


def _image(res):
    """the PNG, whether it came as an MCP image block or inside the JSON result"""
    if res is None or "error" in res:
        raise RuntimeError(json.dumps(res)[:2000])
    # (5.9 sends the PNG as an MCP image block; the JSON result names it by a urn:toolresult: reference)
    for c in res["result"].get("content", []):
        if c.get("type") == "image" and c.get("data"):
            return c["data"]
    for c in res["result"].get("content", []):
        if c.get("type") == "text":
            try:
                d = json.loads(c["text"])
            except ValueError:
                continue
            img = (d.get("returnValue") or {}).get("image")
            if isinstance(img, dict):
                img = img.get("data")
            if img:
                return img
    sc = res["result"].get("structuredContent") or {}
    img = (sc.get("returnValue") or {}).get("image")
    return img.get("data") if isinstance(img, dict) else img


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("out")
    ap.add_argument("x", type=float)
    ap.add_argument("y", type=float)
    ap.add_argument("z", type=float)
    ap.add_argument("distance", type=float)
    ap.add_argument("pitch", type=float)
    ap.add_argument("yaw", type=float)
    ap.add_argument("--mode", default="Lit")
    ap.add_argument("--sub", default="")
    ap.add_argument("--fov", type=float, default=60.0)
    ap.add_argument("--size", default="1600x900")
    a = ap.parse_args()
    capture(a.out, (a.x, a.y, a.z), a.distance, a.pitch, a.yaw, a.mode, a.sub, a.fov, a.size)
