"""Long Viewer pacing check. Build the source examples with MINVEX_ENABLE_FRAME_PROFILING=ON."""
import argparse
import csv
import math
import os
from pathlib import Path
import subprocess
import sys

from PluginScenes import CASES, PLATFORMS, read, require, write

WARMUP, TOTAL, DURATION_MS = 120, 3780, 60000
BUDGET = 1000 / 60


def cadence(intervals):
    """Nearest rank on unrounded intervals, preserving order for adjacent stalls."""
    require(intervals and all(math.isfinite(t) and t > 0 for t in intervals), "Invalid intervals")
    ordered = sorted(intervals)
    fps = 1000 * len(intervals) / math.fsum(intervals)
    p95 = ordered[math.ceil(.95 * len(intervals)) - 1]
    p99 = ordered[math.ceil(.99 * len(intervals)) - 1]
    pairs = sum(min(x, y) > 2 * BUDGET for x, y in zip(intervals, intervals[1:]))
    return dict(intervals=len(intervals), averageFps=fps, p95FrameMs=p95, p99FrameMs=p99,
                consecutiveOver30Budget=pairs, meets30Fps=fps >= 30 and p95 <= 2 * BUDGET,
                meets60Fps=fps >= 60 and p95 <= BUDGET and p99 <= 20 and pairs == 0)


def window(rows, warmup=WARMUP, duration=DURATION_MS):
    """Discard the warmup and include the entire interval that crosses 60 seconds."""
    previous = start = None
    frames = []
    rendered = 0
    for index, row in enumerate(rows, 1):
        require(int(row["frameId"]) == index, "Missing or duplicate tick")
        kind = row["kind"]
        require(kind in ("rendered", "cached", "skipped"), "Unknown tick type")
        if kind != "rendered":
            require(not row["sceneIntervalMs"], "Cached tick counted as a scene")
            continue
        require(int(row["frame"]) == rendered, "Missing or duplicate rendered frame")
        rendered += 1
        now = float(row["submittedMs"])
        require(math.isfinite(now) and now >= 0, "Invalid submit time")
        if previous is not None:
            dt = float(row["sceneIntervalMs"])
            require(dt > 0 and math.isclose(now - previous, dt, rel_tol=0, abs_tol=1e-5),
                    "Interval differs from adjacent scene submission timestamps")
        if rendered == warmup + 1:
            start = now
        elif start is not None:
            frames.append(row)
            if now - start >= duration:
                return frames
        previous = now
    raise ValueError("Incomplete scene submission window")


def analyze(path):
    metadata = read(path)
    hw, q = metadata["hardware"], metadata["quality"]
    require(metadata["format"] == "MinvexTelemetry" and metadata["totalRenderedFrames"] == TOTAL and
            metadata["sampleCount"] == 240 and hw["activeGraphicsDevice"] is True and
            (hw["os"], hw["architecture"], hw["backend"]) in PLATFORMS.values(), "Wrong Viewer or frame count")
    require(q["applied"] is True and q["basePreset"] == 0 and q["effective"]["targetFps"] == 60 and
            (q["width"], q["height"]) == (1280, 720), "Expected Low 1280x720 at target 60 FPS")
    with path.with_suffix(".csv").open(encoding="utf-8", newline="") as stream:
        frames = window(csv.DictReader(stream))
    intervals = [float(row["sceneIntervalMs"]) for row in frames]
    worst = frames[intervals.index(max(intervals))]
    result = cadence(intervals)
    result.update(durationMs=math.fsum(intervals), worstFrameId=int(worst["frameId"]),
                  worstMs=max(intervals), gpuMeasured=sum(r["gpuStatus"] == "valid" for r in frames))
    return {key: hw[key] for key in ("os", "architecture", "osVersion", "cpu", "gpu", "backend")}, result


def evaluate(folder, binary=None):
    if binary:
        folder.mkdir(parents=True, exist_ok=False)
    hardware, runs = None, []
    for trial in range(1, 4):
        for scene in (reversed(CASES) if trial == 2 else CASES):
            path = folder / f"{scene}-{trial}.json"
            if binary:
                viewer, option = CASES[scene]
                exe = binary / ("minvex_" + viewer + (".exe" if sys.platform == "win32" else ""))
                env = dict(os.environ, MINVEX_VIEWER_PROBE="long", MINVEX_FRAME_TRACE=str(path.with_suffix(".csv")))
                subprocess.run([exe, option, path], env=env, check=True, timeout=300)
            device, metrics = analyze(path)
            require(hardware is None or hardware == device, "Mixed devices in a session")
            hardware = device
            runs.append(dict(scene=scene, run=trial, **metrics))
            print(path.name, "PASS" if metrics["meets60Fps"] else "MISS", flush=True)
    return dict(hardware=hardware, warmup=WARMUP, durationMs=DURATION_MS,
                meets60Fps=all(row["meets60Fps"] for row in runs), runs=runs)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path, help="New output directory, or existing captures for offline analysis")
    parser.add_argument("--bin", type=Path, help="Launch the seven profiling-enabled examples three times")
    parser.add_argument("--require-60", action="store_true")
    args = parser.parse_args()
    report = evaluate(args.folder.resolve(), args.bin.resolve() if args.bin else None)
    write(args.folder / "summary.json", report)
    with (args.folder / "summary.csv").open("w", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=report["runs"][0].keys())
        writer.writeheader()
        writer.writerows(report["runs"])
    print("All long sessions meet 60 FPS:", report["meets60Fps"])
    sys.exit(2 if args.require_60 and not report["meets60Fps"] else 0)
