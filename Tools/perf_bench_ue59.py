#!/usr/bin/env python3
"""Repeatable UE 5.9 battle performance benchmark for Sovereign Realms.

Measures both new-gen maps (L_ValleyV2 Lanternwick Falls, L_Highcliff Highcliff Reach)
in both camera views (overhead RTS and on-foot hero first-person V-key) during a
scripted battle with 150-200 active troops, burning buildings, catapult impacts,
a building collapse, and FluidNinja water near the camera.

Usage:
    Tools/.venv/Scripts/python.exe Tools/perf_bench_ue59.py --tag baseline
    Tools/.venv/Scripts/python.exe Tools/perf_bench_ue59.py --map valley2 --tag iter1 --editor
    Tools/.venv/Scripts/python.exe Tools/perf_bench_ue59.py --ai-hitch --tag hitch_base
"""
import argparse
import csv
import json
import math
import os
import re
import shutil
import statistics
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "Tools"))
import vl_env  # noqa: E402

OVERHEAT_FLAG = r"C:\Dev\ThermalWatchdog\OVERHEAT.flag"
PKG_APP = os.path.join(ROOT, "Builds", "Windows", "SovereignRealms-Development")
PKG_EXE = os.path.join(PKG_APP, "SovereignRealms", "Binaries", "Win64", "SovereignRealms.exe")
PKG_SAVED = os.path.join(PKG_APP, "SovereignRealms", "Saved")
ED_SAVED = os.path.join(ROOT, "Saved")


def check_thermal():
    if os.path.exists(OVERHEAT_FLAG):
        raise RuntimeError("ThermalWatchdog OVERHEAT.flag is present! Aborting heavy work.")


def parse_csv_full(path):
    """Parse Unreal CSV profiler output including Frame/Game/Draw/GPU/RHIT, 1%-low,
    draw calls, primitives, VRAM/memory, and game-thread breakdowns."""
    with open(path, encoding="utf-8", errors="replace") as f:
        raw_lines = [line.rstrip("\r\n") for line in f if line.strip()]

    meta_lines = [l for l in raw_lines if l.startswith("[")]
    data_lines = [l for l in raw_lines if not l.startswith("[")]
    rows = [l.split(",") for l in data_lines]
    header = next((r for r in rows if "FrameTime" in r and "GameThreadTime" in r), None)
    if header is None:
        raise ValueError("No header with FrameTime in " + path)

    # Resolution from metadata
    res = None
    for ml in meta_lines:
        if "[systemresolution.resx]" in ml:
            mx = re.search(r"\[systemresolution\.resx\],(\d+)", ml)
            my = re.search(r"\[systemresolution\.resy\],(\d+)", ml)
            if mx and my:
                res = (int(mx.group(1)), int(my.group(1)))

    col_idx = {name: i for i, name in enumerate(header)}

    def get_col(*candidates):
        for name in candidates:
            if name in col_idx:
                idx = col_idx[name]
                vals = []
                for r in rows:
                    if r is header or len(r) <= idx:
                        continue
                    try:
                        vals.append(float(r[idx]))
                    except ValueError:
                        pass
                if vals:
                    return name, vals
        return None, []

    _, frames = get_col("FrameTime")
    _, game = get_col("GameThreadTime")
    _, draw = get_col("RenderThreadTime")
    _, gpu = get_col("GPUTime")
    _, rhit = get_col("RHIThreadTime")

    # Skip first 3 frames after csvprofile start if long (command processing jitter)
    if len(frames) > 20:
        frames = frames[2:]
        game = game[2:] if len(game) > 2 else game
        draw = draw[2:] if len(draw) > 2 else draw
        gpu = gpu[2:] if len(gpu) > 2 else gpu
        rhit = rhit[2:] if len(rhit) > 2 else rhit

    mean = lambda v: sum(v) / len(v) if v else 0.0
    def pct(v, p):
        if not v:
            return 0.0
        s = sorted(v)
        return s[min(len(s) - 1, int(round(p * (len(s) - 1))))]

    def worst_1pct_mean(v):
        if not v:
            return 0.0
        s = sorted(v, reverse=True)
        k = max(1, int(math.ceil(len(s) * 0.01)))
        return sum(s[:k]) / k

    total_sec = sum(frames) / 1000.0 if frames else 0.0
    fps = len(frames) / total_sec if total_sec > 0 else 0.0
    low1_ms = worst_1pct_mean(frames)
    low1_fps = 1000.0 / low1_ms if low1_ms > 0 else 0.0

    # Draw calls, primitives, VRAM, and per-pass draw calls from CSV
    dc_name, dc_vals = get_col("RHI/DrawCalls", "DrawCalls", "RenderThread/DrawCalls")
    prim_name, prim_vals = get_col("RHI/PrimitivesDrawn", "PrimitivesDrawn", "RenderThread/PrimitivesDrawn")
    _, vram_used = get_col("GPUMem/LocalUsedMB")
    _, vram_budget = get_col("GPUMem/LocalBudgetMB")

    drawcall_passes = {}
    for col in header:
        if col.startswith("DrawCall/"):
            _, vals = get_col(col)
            m = mean(vals)
            if m >= 1.0:
                drawcall_passes[col.split("/", 1)[1]] = round(m, 1)

    # Memory columns
    mem = {}
    for col in header:
        cl = col.lower()
        if any(k in cl for k in ("gpumem/", "transientmemory", "texturestreaming/", "shadowcache")):
            _, vals = get_col(col)
            if vals:
                mem[col] = round(mean(vals), 2)

    # Top exclusive game thread, render thread, worker & VL/* timers
    gt_breakdown = {}
    rt_breakdown = {}
    worker_breakdown = {}
    vl_breakdown = {}
    for col in header:
        if col.startswith("Exclusive/GameThread/"):
            _, vals = get_col(col)
            m = mean(vals)
            if m >= 0.08:
                gt_breakdown[col.split("/", 2)[-1]] = round(m, 3)
        elif col.startswith("Exclusive/RenderThread/"):
            _, vals = get_col(col)
            m = mean(vals)
            if m >= 0.10:
                rt_breakdown[col.split("/", 2)[-1]] = round(m, 3)
        elif col.startswith("Exclusive/AllWorkers/"):
            _, vals = get_col(col)
            m = mean(vals)
            if m >= 0.20:
                worker_breakdown[col.split("/", 2)[-1]] = round(m, 3)
        elif col.startswith("VL/"):
            _, vals = get_col(col)
            m = mean(vals)
            if m >= 0.01:
                vl_breakdown[col] = round(m, 3)

    return {
        "res": res,
        "frames": len(frames),
        "seconds": round(total_sec, 2),
        "fps": round(fps, 2),
        "frame_ms": round(mean(frames), 3),
        "p50_ms": round(pct(frames, 0.50), 3),
        "p99_ms": round(pct(frames, 0.99), 3),
        "low1_ms": round(low1_ms, 3),
        "low1_fps": round(low1_fps, 2),
        "worst_ms": round(max(frames), 2) if frames else 0.0,
        "game_ms": round(mean(game), 3),
        "draw_ms": round(mean(draw), 3),
        "gpu_ms": round(mean(gpu), 3),
        "rhit_ms": round(mean(rhit), 3),
        "draw_calls": round(mean(dc_vals), 0) if dc_vals else None,
        "primitives": round(mean(prim_vals), 0) if prim_vals else None,
        "vram_used_mb": round(mean(vram_used), 1) if vram_used else None,
        "vram_budget_mb": round(mean(vram_budget), 1) if vram_budget else None,
        "drawcall_passes": dict(sorted(drawcall_passes.items(), key=lambda kv: -kv[1])),
        "gt_top": dict(sorted(gt_breakdown.items(), key=lambda kv: -kv[1])[:15]),
        "rt_top": dict(sorted(rt_breakdown.items(), key=lambda kv: -kv[1])[:15]),
        "worker_top": dict(sorted(worker_breakdown.items(), key=lambda kv: -kv[1])[:15]),
        "vl_stats": dict(sorted(vl_breakdown.items(), key=lambda kv: -kv[1])),
        "mem_csv": mem,
        "csv_columns_count": len(header),
    }


def parse_profilegpu(log_text):
    """Extract all ProfileGPU blocks from a game log."""
    lines = log_text.splitlines()
    blocks = []
    i = 0
    while i < len(lines):
        if "LogRHI: Display:" in lines[i] and "┃" in lines[i]:
            start = i
            while i < len(lines) and ("LogRHI: Display:" in lines[i] and "┃" in lines[i]):
                i += 1
            rows = []
            for l in lines[start:i]:
                parts = l.split("┃")
                if len(parts) < 4:
                    continue
                ms_m = re.findall(r"([\d.]+)\s*ms", parts[2])
                name = parts[3]
                ind = len(name) - len(name.lstrip())
                # Also parse draws/prims if present in later columns
                extra = " | ".join(p.strip() for p in parts[4:] if p.strip())
                if ms_m:
                    rows.append((float(ms_m[-1]), ind, name.strip(), extra))
            if rows:
                blocks.append(rows)
        else:
            i += 1
    return blocks


def format_profilegpu_block(rows, min_ms=0.35):
    if not rows:
        return ""
    inds = sorted(set(r[1] for r in rows))
    out = []
    for ms, ind, name, extra in rows:
        lvl = inds.index(ind)
        if ms >= min_ms and lvl <= 6:
            line = "%6.2f ms  %s%s" % (ms, "  " * lvl, name[:68])
            if extra and lvl <= 2:
                line += "   [" + extra[:60] + "]"
            out.append(line)
    return "\n".join(out)


def parse_rhi_memory_and_stats(log_text):
    """Extract VRAM usage/budget, draw calls, primitives, and key warnings from game log."""
    info = {
        "vsm_overflows": len(re.findall(r"Non-Nanite Marking Job Queue overflow", log_text)),
        "vram_exhausted": re.findall(r"Video memory has been exhausted[^\r\n]*", log_text),
        "nan_warnings": len(re.findall(r"\bNaN\b", log_text)),
        "ensures": len(re.findall(r"Ensure condition failed", log_text)),
        "errors": [],
        "d3d12_vram": [],
        "draw_calls": None,
        "primitives": None,
        "streaming_pool": [],
    }
    for l in log_text.splitlines():
        if re.search(r"Error:|Fatal error", l) and not any(x in l for x in ("HttpListener", "ModelContextProtocol", "LogTemp", "LogStreaming: Error: Couldn't find file")):
            info["errors"].append(l.strip()[:240])
        if any(k in l for k in ("D3D12", "VRAM", "Local Video Memory", "Memory Budget", "Budget:", "UsedPhysical", "PoolSize", "TextureMemory", "RenderTargetMemory")):
            if re.search(r"\d+(\.\d+)?\s*(MB|MiB|GB|GiB|bytes)", l, re.I):
                info["d3d12_vram"].append(l.strip()[:220])
        if "LogStreaming" in l and ("Pool" in l or "MB" in l or "Over budget" in l):
            info["streaming_pool"].append(l.strip()[:220])
    # Parse stat dumpave / stat rhi lines for DrawPrimitive calls & Triangles drawn
    dc_m = re.findall(r"DrawPrimitive calls\s+[\d.]+\s+[\d.]+\s+([\d.]+)", log_text)
    if not dc_m:
        dc_m = re.findall(r"DrawPrimitive calls[^\d]*([\d]+)", log_text)
    if dc_m:
        info["draw_calls"] = [float(x) for x in dc_m]
    prim_m = re.findall(r"Triangles drawn\s+[\d.]+\s+[\d.]+\s+([\d.]+)", log_text)
    if not prim_m:
        prim_m = re.findall(r"Triangles drawn[^\d]*([\d]+)", log_text)
    if prim_m:
        info["primitives"] = [float(x) for x in prim_m]
    return info


class BenchGame:
    def __init__(self, url, res, tag, use_editor=False, trace=False, extra_args=None):
        self.use_editor = use_editor
        self.saved = ED_SAVED if use_editor else PKG_SAVED
        self.inbox_name = "VLBenchCommands.txt"
        self.inbox = os.path.join(self.saved, self.inbox_name)
        self.csv_dir = os.path.join(self.saved, "Profiling", "CSV")
        self.shots_dir = os.path.join(self.saved, "Screenshots", "VL")
        self.log = os.path.join(self.saved, "Logs", "bench_%s.log" % tag)
        os.makedirs(os.path.dirname(self.log), exist_ok=True)
        for p in (self.inbox, self.log):
            if os.path.exists(p):
                os.remove(p)

        w, h = res.split("x")
        if use_editor:
            cmd = [vl_env.editor_binary(), vl_env.PROJECT, url, "-game"]
        else:
            if not os.path.exists(PKG_EXE):
                raise RuntimeError("Packaged Development build missing: " + PKG_EXE)
            cmd = [PKG_EXE, url]

        cmd += [
            "-windowed", "-ResX=" + w, "-ResY=" + h, "-WinX=40", "-WinY=40",
            "-nosplash", "-unattended", "-NoVSync", "-FIXEDSEED", "-VLNoOverlay",
            "-VLInbox=" + self.inbox_name, "-abslog=" + self.log,
        ]
        if trace:
            trace_file = os.path.join(ED_SAVED, "Perf", tag, "trace_%s.utrace" % tag)
            os.makedirs(os.path.dirname(trace_file), exist_ok=True)
            cmd += ["-trace=cpu,gpu,frame,bookmark", "-tracefile=" + trace_file]
        if extra_args:
            cmd += extra_args

        self.before_csv = set(os.listdir(self.csv_dir)) if os.path.isdir(self.csv_dir) else set()
        self.proc = subprocess.Popen(cmd)

    def read_log(self):
        try:
            with open(self.log, encoding="utf-8", errors="replace") as f:
                return f.read()
        except OSError:
            return ""

    def wait_log(self, pattern, timeout=300):
        end = time.time() + timeout
        while time.time() < end:
            check_thermal()
            if self.proc.poll() is not None:
                raise RuntimeError("Game exited (%d) waiting for %s; see %s" % (self.proc.returncode, pattern, self.log))
            if re.search(pattern, self.read_log()):
                return True
            time.sleep(0.5)
        raise RuntimeError("Timed out (%ds) waiting for %s in %s" % (timeout, pattern, self.log))

    def send(self, lines, timeout=60.0):
        tmp = self.inbox + ".tmp"
        with open(tmp, "w", encoding="utf-8") as f:
            f.write("\n".join(lines) + "\n")
        os.replace(tmp, self.inbox)
        end = time.time() + timeout
        while os.path.exists(self.inbox) and time.time() < end:
            if self.proc.poll() is not None:
                raise RuntimeError("Game exited while processing commands; see " + self.log)
            time.sleep(0.05)
        if os.path.exists(self.inbox):
            raise RuntimeError("Game did not consume command inbox within %.0fs" % timeout)

    def collect_csv(self, dst_path):
        end = time.time() + 15.0
        new_files = []
        while time.time() < end:
            if os.path.isdir(self.csv_dir):
                new_files = sorted(
                    (f for f in os.listdir(self.csv_dir) if f.endswith(".csv") and f not in self.before_csv),
                    key=lambda f: os.path.getmtime(os.path.join(self.csv_dir, f)),
                )
                if new_files:
                    break
            time.sleep(0.25)
        if not new_files:
            raise RuntimeError("No CSV capture written to " + self.csv_dir)
        self.before_csv.update(new_files)
        src = os.path.join(self.csv_dir, new_files[-1])
        time.sleep(0.4)
        shutil.copy2(src, dst_path)
        return dst_path

    def shot(self, name, dst_dir):
        src = os.path.join(self.shots_dir, name + ".png")
        if os.path.exists(src):
            os.remove(src)
        self.send(["vl.Shot " + name])
        end = time.time() + 20.0
        while not os.path.exists(src) and time.time() < end:
            time.sleep(0.1)
        if os.path.exists(src):
            time.sleep(0.3)
            dst = os.path.join(dst_dir, name + ".png")
            shutil.copy2(src, dst)
            return dst
        return None

    def quit(self):
        if self.proc.poll() is None:
            try:
                self.send(["quit"], timeout=10.0)
            except Exception:
                pass
            try:
                self.proc.wait(timeout=20)
            except subprocess.TimeoutExpired:
                self.proc.kill()


# Map battle configurations (UE cm coordinates; verified against valley2.json and highcliff.json)
SCENARIOS = {
    "valley2": {
        "name": "Lanternwick Falls",
        "url": "/Game/Maps/L_ValleyV2?Match=1?Difficulty=0?TestWorld=1",
        "wait_ninja": True,
        # Stage a ~180-troop battle across the west river ford right beside the burning SW town (V2 redesign slice!)
        "setup_cmds": [
            "vl.AIForce 1 off",
            "vl.Fog 1",
            "vl.DayNight time 0.5",
            "vl.Time scale 0",
            # Spawn reinforcements on both sides of the west river ford (-13700, 8600) .. (-10800, 7400)
            "vl.SpawnTeam Swordsman 0 -15800 10600 35 -35",
            "vl.SpawnTeam Archer 0 -17200 12000 20 -35",
            "vl.SpawnTeam Swordsman 1 -10200 7200 45 145",
            "vl.SpawnTeam Archer 1 -9000 6200 25 145",
            # Set player's SW town buildings burning (FluidNinja blazes + fire lights)
            "vl.FX health 0.18 mine",
        ],
        "views": [
            {
                "id": "overhead",
                "label": "Lanternwick Falls (Overhead RTS)",
                "cam_cmds": [
                    "vl.FirstPerson 0",
                    "vl.Mode overview",
                    "vl.Look -15600 10200 0.44 135",
                    "vl.FX health 0.18 mine",
                    # March player troops into the ford and across to engage enemy (NOT 'all' so King David stays alive!)
                    "vl.AttackMove troops -10500 7500 run",
                ],
                "impacts": [
                    "vl.Catapult land -14200 9400 700 1",
                    "vl.FX stone -13200 8800 650",
                    "vl.Catapult land -15400 10500 700 1",
                    "vl.FX stone -16800 11800 700",
                ],
                "collapse_cmd": "vl.FX collapse 1 mine -19600 15200",
            },
            {
                "id": "fp",
                "label": "Lanternwick Falls (Hero First-Person V)",
                "cam_cmds": [
                    # King David on dry ground just above the west river bank, looking over ford, troops & burning town
                    "vl.Teleport -17200 13200 950 -35",
                    "vl.Mode hero",
                    "vl.FirstPerson 1",
                    "vl.FirstPerson look -35 -6",
                    "vl.FX health 0.18 mine",
                    # Fresh wave wading right through the river in front of King David's eyes
                    "vl.SpawnTeam Swordsman 0 -14400 9500 20 -35",
                    "vl.SpawnTeam Swordsman 1 -11200 7800 25 145",
                    "vl.AttackMove troops -11000 7600 run",
                ],
                "impacts": [
                    "vl.Catapult land -13600 9200 650 1",
                    "vl.FX stone -14600 9800 650",
                    "vl.Catapult land -12800 8400 650 1",
                    "vl.FX stone -13800 9400 650",
                ],
                "collapse_cmd": "vl.FX collapse 1 mine -20600 18600",
            },
        ],
    },
    # Lanternwick Vale (generation 2 since the map refresh of 2026-12-10; Docs/UE59/MAP_REFRESH.md). No building of
    # the Vale stands by its stream, so the battle and the fires are at the player's town (its east edge, on the new
    # ground and grass) and the water has a view of its own at the wooden bridge's ford, as Highcliff's bay has.
    "valley": {
        "name": "Lanternwick Vale",
        "url": "/Game/Maps/L_Valley?Match=1?Difficulty=0?TestWorld=1",
        "wait_ninja": True,
        "setup_cmds": [
            "vl.AIForce 1 off",
            "vl.Fog 1",
            "vl.DayNight time 0.5",
            "vl.Time scale 0",
            # The fight at the town's east edge, where the crest's road comes in (metres x 100, Unreal's Y = -north)
            "vl.SpawnTeam Swordsman 0 -17600 4000 35 -10",
            "vl.SpawnTeam Archer 0 -19000 5200 20 -10",
            "vl.SpawnTeam Swordsman 1 -13000 3200 45 170",
            "vl.SpawnTeam Archer 1 -11800 2600 25 170",
            # A platoon at the stream's ford by the wooden bridge, for the water's view
            "vl.SpawnTeam Swordsman 0 -1500 10800 12 -10",
            "vl.FX health 0.18 mine",
        ],
        "views": [
            {
                "id": "overhead",
                "label": "Lanternwick Vale (Overhead RTS)",
                "cam_cmds": [
                    "vl.FirstPerson 0",
                    "vl.Mode overview",
                    "vl.Look -17400 3800 0.44 180",
                    "vl.FX health 0.18 mine",
                    "vl.AttackMove troops -13000 3200 run",
                ],
                "impacts": [
                    "vl.Catapult land -16200 3700 4020 1",
                    "vl.FX stone -15200 3500 4000",
                    "vl.Catapult land -17800 4400 4020 1",
                    "vl.FX stone -18800 5000 4020",
                ],
                "collapse_cmd": "vl.FX collapse 1 mine -20000 5000",
            },
            {
                "id": "fp",
                "label": "Lanternwick Vale (Hero First-Person V)",
                "cam_cmds": [
                    "vl.Teleport -18600 4400 4150 -10",
                    "vl.Mode hero",
                    "vl.FirstPerson 1",
                    "vl.FirstPerson look -10 -6",
                    "vl.FX health 0.18 mine",
                    "vl.SpawnTeam Swordsman 0 -17200 4200 20 -10",
                    "vl.SpawnTeam Swordsman 1 -14000 3400 25 170",
                    "vl.AttackMove troops -13500 3300 run",
                ],
                "impacts": [
                    "vl.Catapult land -16400 3900 4020 1",
                    "vl.FX stone -15600 3600 4000",
                    "vl.Catapult land -15000 3300 4000 1",
                    "vl.FX stone -16800 4300 4020",
                ],
                "collapse_cmd": "vl.FX collapse 1 mine -20000 5000",
            },
            {
                "id": "ford_fp",
                "label": "Lanternwick Vale (Stream Ford, Hero First-Person V)",
                "cam_cmds": [
                    # King David on the west bank by the wooden bridge, looking down the ford; a wave wades across to meet another
                    "vl.Teleport -2400 10400 650 -10",
                    "vl.Mode hero",
                    "vl.FirstPerson 1",
                    "vl.FirstPerson look -10 -8",
                    "vl.SpawnTeam Swordsman 0 -1200 10900 20 -10",
                    "vl.SpawnTeam Swordsman 1 2400 12000 20 170",
                    "vl.AttackMove troops 2600 12000 run",
                ],
                "impacts": [
                    "vl.Catapult land -600 11300 340 1",
                    "vl.FX stone 400 11900 360",
                    "vl.Catapult land 1000 11000 300 1",
                    "vl.FX stone -200 12400 230",
                ],
                "collapse_cmd": "",
            },
        ],
    },
    "highcliff": {
        "name": "Highcliff Reach",
        "url": "/Game/Maps/L_Highcliff?Match=1?Difficulty=0?TestWorld=1",
        "wait_ninja": True,
        "setup_cmds": [
            "vl.AIForce 1 off",
            "vl.Fog 1",
            "vl.DayNight time 0.5",
            "vl.Time scale 0",
            # Start troop ship patrolling the bay for FluidNinja Sea simulation
            "vl.Ship #0 patrol -16500 17500",
            # Spawn fighting forces at the NW plateau town edge overlooking the river gorge
            "vl.SpawnTeam Swordsman 0 -13200 -12200 30 45",
            "vl.SpawnTeam Archer 0 -14800 -13800 20 45",
            "vl.SpawnTeam Swordsman 1 -9800 -9200 45 -135",
            "vl.SpawnTeam Archer 1 -8500 -7800 25 -135",
            # Also wade troops along the west beach so FluidNinja water/beach wakes run
            "vl.SpawnTeam Swordsman 0 -19800 10800 12 -60",
            "vl.FX health 0.18 mine",
        ],
        "views": [
            {
                "id": "overhead",
                "label": "Highcliff Reach (Overhead RTS)",
                "cam_cmds": [
                    "vl.FirstPerson 0",
                    "vl.Mode overview",
                    "vl.Look -13500 -12500 0.38 45",
                    "vl.FX health 0.18 mine",
                    "vl.AttackMove troops -9200 -8800 run",
                ],
                "impacts": [
                    "vl.Catapult land -12400 -11400 3250 1",
                    "vl.FX stone -13600 -12800 3250",
                    "vl.Catapult land -11600 -10800 3250 1",
                    "vl.FX stone -14200 -13200 3250",
                ],
                "collapse_cmd": "vl.FX collapse 1 mine -14000 -13200",
            },
            {
                "id": "fp",
                "label": "Highcliff Reach (Hero First-Person V)",
                "cam_cmds": [
                    # King David standing at the NW town overlooking the burning buildings, fighting troops, grass & river gorge
                    "vl.Teleport -16200 -14400 3450 42",
                    "vl.Mode hero",
                    "vl.FirstPerson 1",
                    "vl.FirstPerson look 42 -6",
                    "vl.FX health 0.18 mine",
                    "vl.SpawnTeam Swordsman 0 -13500 -12600 20 45",
                    "vl.SpawnTeam Swordsman 1 -10400 -9800 25 -135",
                    "vl.AttackMove troops -10000 -9400 run",
                ],
                "impacts": [
                    "vl.Catapult land -12800 -11800 3250 1",
                    "vl.FX stone -13800 -12600 3250",
                    "vl.Catapult land -12000 -11200 3250 1",
                    "vl.FX stone -13200 -12200 3250",
                ],
                "collapse_cmd": "vl.FX collapse 1 mine -13800 -18800",
            },
            {
                "id": "bay_fp",
                "label": "Highcliff Reach (Bay/Water First-Person V)",
                "cam_cmds": [
                    # King David standing on the west beach beside the harbour, looking at FluidNinja Sea boat wake + wading troops + sea taper
                    "vl.Teleport -20000 10600 450 65",
                    "vl.Mode hero",
                    "vl.FirstPerson 1",
                    "vl.FirstPerson look 65 -6",
                    "vl.Ship #0 patrol -16500 17500",
                    "vl.SpawnTeam Swordsman 0 -20200 11200 12 45",
                    "vl.Order swordsmen -19200 12400 run",
                ],
                "impacts": [
                    "vl.Catapult land -21200 11800 200 1",
                    "vl.FX stone -20800 11400 200",
                ],
                "collapse_cmd": "",
            },
        ],
    },
    "havensound": {
        "name": "Haven Sound (Old-Gen Smoke)",
        "url": "/Game/Maps/L_HavenSound?Match=1?Difficulty=0?TestWorld=1",
        "wait_ninja": False,
        "setup_cmds": [
            "vl.AIForce 1 off",
            "vl.Fog 1",
            "vl.DayNight time 0.5",
            "vl.Time scale 0",
        ],
        "views": [
            {
                "id": "overview",
                "label": "Haven Sound (Overview)",
                "cam_cmds": ["vl.FirstPerson 0", "vl.View postcard"],
                "impacts": [],
                "collapse_cmd": "",
            }
        ],
    },
}


def run_map(map_key, args, out_dir):
    check_thermal()
    sc = SCENARIOS[map_key]
    map_tag = "%s_%s" % (args.tag, map_key)
    print("\n=== Running %s (%s) [res=%s, %s] ===" % (
        sc["name"], map_key, args.res, "Editor -game" if args.editor else "Packaged Dev"
    ), flush=True)

    g = BenchGame(sc["url"], args.res, map_tag, use_editor=args.editor, trace=args.trace)
    map_results = {"map": map_key, "name": sc["name"], "views": {}, "log_info": {}}
    try:
        t0 = time.time()
        g.wait_log(r"GRID built", timeout=300)
        if sc["wait_ninja"]:
            g.wait_log(r"template level is in", timeout=180)
        up_s = time.time() - t0
        print("  Map ready in %.1fs" % up_s, flush=True)
        time.sleep(4.0)

        # Fixed High preset (3), uncapped frames, no idle throttle
        base_cmds = [
            "vl.Gfx.Mode 3",
            "vl.Gfx.FrameCap 0",
            "t.MaxFPS 0",
            "r.VSync 0",
            "vl.Opt.IdleThrottle 0",
            "vl.Opt.ThermalGuard 0",
            "vl.Menu 0",
            "stat rhi",
        ]
        if args.extra_cmds:
            base_cmds += [c.strip() for c in args.extra_cmds.split(";") if c.strip()]
        g.send(base_cmds)
        time.sleep(2.0)

        g.send(sc["setup_cmds"])
        print("  Battle staged, settling %ds..." % args.settle, flush=True)
        time.sleep(args.settle)

        for v in sc["views"]:
            if args.view and v["id"] != args.view:
                continue
            check_thermal()
            vid = v["id"]
            print("  -- View: %s --" % v["label"], flush=True)
            g.send(["vl.Menu 0"] + v["cam_cmds"])
            time.sleep(6.0)

            # Take a screenshot BEFORE CSV capture (so shot hitch doesn't pollute frame times)
            if not args.no_shots:
                shot_path = g.shot("%s_%s_%s" % (args.tag, map_key, vid), out_dir)
                if shot_path:
                    print("     shot: %s" % shot_path, flush=True)
                time.sleep(1.5)

            # Start CSV + OptTiming
            g.send(["vl.Battle", "vl.Opt.Timing", "csvprofile start"])
            cap_t0 = time.time()
            impacts = v.get("impacts", [])
            collapse_cmd = v.get("collapse_cmd", "")
            collapse_done = False
            impact_idx = 0
            next_impact = cap_t0 + 3.0

            while time.time() - cap_t0 < args.seconds:
                now = time.time()
                elapsed = now - cap_t0
                if collapse_cmd and not collapse_done and elapsed >= args.seconds * 0.42:
                    g.send([collapse_cmd])
                    collapse_done = True
                elif impacts and now >= next_impact:
                    g.send([impacts[impact_idx % len(impacts)]])
                    impact_idx += 1
                    next_impact = now + 4.5
                time.sleep(0.25)

            # Stop CSV & log diagnostics
            diag_cmds = ["csvprofile stop", "vl.Perf", "vl.Opt.Timing", "vl.Battle", "vl.Ninja", "vl.Water2Info"]
            g.send(diag_cmds)
            csv_path = os.path.join(out_dir, "%s_%s.csv" % (map_key, vid))
            g.collect_csv(csv_path)
            stats = parse_csv_full(csv_path)

            # Collect ProfileGPU + stat dumpave + VRAM dump for this view
            if args.profile:
                g.send(["r.ProfileGPU.ShowUI 0", "ProfileGPU", "stat dumpave -num=90 -ms=0.05", "rhi.DumpMemory"])
                time.sleep(5.0)
                if vid == sc["views"][0]["id"]:
                    g.send(["vl.Forest.Show"])
                    time.sleep(1.0)

            map_results["views"][vid] = stats
            res_str = "%dx%d" % stats["res"] if stats["res"] else "?"
            print(
                "     %s [%s]: %.1f fps | frame %.2f ms (1%%-low %.1f fps / %.2f ms, p99 %.2f, worst %.1f) | "
                "game %.2f, draw %.2f, gpu %.2f, rhit %.2f | dc=%s prim=%s vram=%s/%s MB" % (
                    vid, res_str, stats["fps"], stats["frame_ms"], stats["low1_fps"], stats["low1_ms"],
                    stats["p99_ms"], stats["worst_ms"], stats["game_ms"], stats["draw_ms"],
                    stats["gpu_ms"], stats["rhit_ms"], stats["draw_calls"], stats["primitives"],
                    stats["vram_used_mb"], stats["vram_budget_mb"]
                ),
                flush=True,
            )
    finally:
        g.quit()
        if os.path.exists(g.log):
            dst_log = os.path.join(out_dir, "%s_game.log" % map_key)
            shutil.copy2(g.log, dst_log)
            log_text = open(dst_log, encoding="utf-8", errors="replace").read()
            map_results["log_info"] = parse_rhi_memory_and_stats(log_text)
            blocks = parse_profilegpu(log_text)
            for idx, blk in enumerate(blocks):
                pg_path = os.path.join(out_dir, "%s_profilegpu_%d.txt" % (map_key, idx))
                with open(pg_path, "w", encoding="utf-8") as f:
                    f.write(format_profilegpu_block(blk, min_ms=0.25) + "\n")
            print("  Log warnings: VSM overflows=%d, VRAM exhausted=%d, ensures=%d, errors=%d, NaNs=%d" % (
                map_results["log_info"]["vsm_overflows"],
                len(map_results["log_info"]["vram_exhausted"]),
                map_results["log_info"]["ensures"],
                len(map_results["log_info"]["errors"]),
                map_results["log_info"]["nan_warnings"],
            ), flush=True)
    return map_results


def run_ai_hitch(args, out_dir):
    """Measure the AI's first farm placement hitch (~2s into a fresh match on L_ValleyV2)."""
    check_thermal()
    print("\n=== Running AI First-Farm Hitch Test (L_ValleyV2, Difficulty=2) ===", flush=True)
    url = "/Game/Maps/L_ValleyV2?Match=1?Difficulty=2"
    g = BenchGame(url, args.res, args.tag + "_aihitch", use_editor=args.editor)
    stats = None
    try:
        g.wait_log(r"GRID built", timeout=300)
        g.send(["vl.Gfx.Mode 3", "vl.Gfx.FrameCap 0", "t.MaxFPS 0", "r.VSync 0", "vl.Opt.IdleThrottle 0", "vl.Menu 0", "csvprofile start"])
        time.sleep(15.0)
        g.send(["csvprofile stop"])
        csv_path = os.path.join(out_dir, "ai_hitch.csv")
        g.collect_csv(csv_path)
        stats = parse_csv_full(csv_path)
    finally:
        g.quit()
        dst_log = os.path.join(out_dir, "ai_hitch_game.log")
        if os.path.exists(g.log):
            shutil.copy2(g.log, dst_log)
            log_text = open(dst_log, encoding="utf-8", errors="replace").read()
            grid_lines = [l.strip() for l in log_text.splitlines() if "GRID area:" in l or "TREES cleared:" in l or "AI 1: lays" in l]
            if stats:
                print("  AI hitch CSV: mean %.2f ms, p99 %.2f ms, WORST %.1f ms" % (stats["frame_ms"], stats["p99_ms"], stats["worst_ms"]))
            for gl in grid_lines[:10]:
                print("    " + gl[gl.find("LogSovereignRealms:"):][:220] if "LogSovereignRealms:" in gl else gl[:220])
            return {"stats": stats, "grid_lines": grid_lines}
    return {"stats": stats}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--map", default="all", choices=["all", "valley", "valley2", "highcliff", "havensound"])
    ap.add_argument("--view", default="", help="Only capture one view id (overhead, fp, bay_fp, ford_fp)")
    ap.add_argument("--tag", default="bench")
    ap.add_argument("--res", default="1920x1080")
    ap.add_argument("--seconds", type=int, default=25)
    ap.add_argument("--settle", type=int, default=12)
    ap.add_argument("--editor", action="store_true", help="Use Editor -game instead of packaged Development build")
    ap.add_argument("--profile", action="store_true", help="Also capture ProfileGPU, stat dumpave, rhi.DumpMemory")
    ap.add_argument("--trace", action="store_true", help="Enable Unreal Insights -trace=cpu,gpu,frame,bookmark")
    ap.add_argument("--no-shots", action="store_true")
    ap.add_argument("--extra-cmds", default="", help="Semicolon-separated console commands to apply before staging")
    ap.add_argument("--ai-hitch", action="store_true", help="Run the AI first-farm placement hitch test")
    args = ap.parse_args()

    out_dir = os.path.join(ED_SAVED, "Perf", args.tag)
    os.makedirs(out_dir, exist_ok=True)

    summary = {"tag": args.tag, "res": args.res, "editor": args.editor, "maps": {}}
    if args.ai_hitch:
        summary["ai_hitch"] = run_ai_hitch(args, out_dir)
    else:
        maps = ["valley", "valley2", "highcliff"] if args.map == "all" else [args.map]
        for mk in maps:
            summary["maps"][mk] = run_map(mk, args, out_dir)

    json_path = os.path.join(out_dir, "results.json")
    with open(json_path, "w", encoding="utf-8") as f:
        json.dump(summary, f, indent=2)
    print("\nSaved results to " + json_path, flush=True)


if __name__ == "__main__":
    main()
