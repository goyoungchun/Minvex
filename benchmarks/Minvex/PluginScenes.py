"""Run and validate native Minvex plugin viewers on a desktop. Python 3.10+, standard library."""
import argparse
import csv
import json
import math
import struct
import subprocess
import sys
from pathlib import Path

# These names also identify the independent scene contracts in QuickStart.
CASES = {
    "rack": ("rack", "--benchmark"),
    "geometry": ("geometry_viewer", "--benchmark"),
    "datacenter": ("datacenter", "--benchmark"),
    "cloud": ("datacenter", "--cloud-benchmark"),
    "site": ("site", "--benchmark"),
    "junction": ("lab", "--benchmark"),
    "thermal": ("lab", "--benchmark-thermal"),
    "smartstop": ("smart_stop", "--benchmark"),
}
PLATFORMS = {"D3D11": ("Windows", "x64", 1), "Metal": ("macOS", "arm64", 2)}
CONTRACT = Path(__file__).resolve().parents[2] / "examples/QuickStart/scenes.json"


def require(condition, message):
    if not condition:
        raise ValueError(message)


def read(path):
    def unique(pairs):
        obj = dict(pairs)
        require(len(obj) == len(pairs), f"Duplicate JSON field in {path}")
        return obj
    return json.loads(path.read_text(encoding="utf-8"), object_pairs_hook=unique)


def write(path, data):
    path.write_text(json.dumps(data, ensure_ascii=False, indent=2, allow_nan=False) + "\n", encoding="utf-8")


def number(value):
    return type(value) in (int, float) and math.isfinite(value)


def check_image(path):
    with path.open("rb") as image:
        header = image.read(24)
        require(header[:16] == b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR" and
                header[16:] == struct.pack(">II", 1280, 720), f"Invalid 720p image: {path}")
        image.seek(-12, 2)
        require(image.read() == b"\0\0\0\0IEND\xaeB\x60\x82", f"Incomplete PNG: {path}")


def scenes(folder):
    """Check the actual rules against the installed contract, not a fixed count of tests."""
    report = read(folder / "results.json")
    require(report["format"] == "MinvexSceneResults" and report["version"] == 1 and
            report["status"] == "PASS" and report["backend"] in PLATFORMS and report["engineVersion"] and
            (report["width"], report["height"]) == (1280, 720), f"Bad scene report in {folder}")
    checks = {}
    for row in report["checks"]:
        key = row["scene"], row["name"]
        require(key not in checks and row["pass"] is True and number(row["actual"]) and
                row["min"] <= row["actual"] <= row["max"], f"Duplicate or failed check: {key}")
        checks[key] = row
    specs = {s["id"]: s for s in read(CONTRACT)["scenes"]}
    for scene in CASES.keys() - {"cloud"}:
        spec = specs[scene]
        for name, rule in spec["measurements"].items():
            row = checks[scene, name]
            require(all(row[k] == rule[k] for k in ("unit", "min", "max")), f"Rule changed: {scene}.{name}")
        for state in spec["states"]:
            row = checks[scene, state]
            require(row["file"] == state + ".png" and row["unit"] == "image" and row["actual"] == 1,
                    f"Bad capture: {state}")
            check_image(folder / row["file"])
    return report


def sample(data, backend):
    hw, q = data["hardware"], data["quality"]
    require(data["format"] == "MinvexTelemetry" and data["version"] == 1 and
            hw["activeGraphicsDevice"] is True and (hw["os"], hw["architecture"], hw["backend"]) == PLATFORMS[backend],
            "Unsupported or inconsistent graphics platform")
    require(q["applied"] is True and q["basePreset"] == 0 and q["effective"]["targetFps"] == 60 and
            (q["width"], q["height"]) == (1280, 720), "Expected Low 1280x720 at target 60 FPS")
    require(data["sampleCount"] == 240 and data["totalRenderedFrames"] == 270, "Incomplete frame window")
    metrics = {}
    for entry in data["metrics"]:
        key = entry["section"], entry["name"]
        require(key not in metrics, f"Duplicate metric: {key}")
        metrics[key] = entry

    def metric(section, name, unit, optional=False, status="Measured"):
        entry = metrics[section, name]
        value = entry["value"]
        require(entry["unit"] == unit, f"Incorrect unit for {name}")
        if optional and entry["status"] in ("Unsupported", "Unavailable") and value is None:
            return None
        require(entry["status"] == status and number(value) and value >= 0, f"Invalid {name}")
        return value

    fps = metric("frame", "averageFps", "fps")
    p95 = metric("frame", "p95Frame", "ms")
    require(fps > 0 and p95 > 0 and math.isclose(fps * metric("frame", "averageFrame", "ms"), 1000),
            "Invalid frame cadence")
    gpu_samples = metric("frame", "gpuSampleCount", "count")
    require(0 <= gpu_samples <= 240 and data["frameWindow"]["gpuSampleCount"] == gpu_samples,
            "Invalid GPU sample count")
    return {
        "averageFps": fps, "p95FrameMs": p95, "p95CpuMs": metric("frame", "p95Cpu", "ms"),
        "gpuSamples": gpu_samples,
        "p95GpuMs": metric("frame", "p95Gpu", "ms", optional=True) if gpu_samples else None,
        "processResidentBytes": metric("system", "processResidentMemory", "bytes", optional=True),
        "gpuBytes": metric("gpu", "memoryUsage", "bytes", optional=True),
        "gpuMemorySource": metrics["gpu", "memoryUsage"]["source"],
        "engineEstimatedBytes": metric("resident", "total", "bytes", status="Estimated"),
        "drawCalls": metric("frame", "drawCalls", "count"),
        "debugRendering": data["frameWindow"]["debugRendering"],
        "meets30Fps": fps >= 30 and p95 <= 1000 / 30,
        "meets60Fps": fps >= 60 and p95 <= 1000 / 60,
    }


def summarize(folder, repeats):
    require(type(repeats) is int and 1 <= repeats <= 10, "Use 1 to 10 repetitions")
    report = scenes(folder)
    rows = []
    hardware = None
    for i in range(1, repeats + 1):
        for name in CASES:
            path = folder / f"{name}-{i}.json"
            raw = read(path)
            try:
                row = sample(raw, report["backend"])
            except (ValueError, KeyError, TypeError) as exc:
                raise ValueError(f"{path}: {exc}") from exc
            device = {k: raw["hardware"][k] for k in ("os", "architecture", "osVersion", "cpu", "gpu")}
            require(hardware is None or hardware == device, "Mixed hardware in one session")
            hardware = device
            rows.append({"scene": name, "run": i, "telemetry": path.name, **row})
    return {
        "format": "MinvexPluginBenchmarks", "version": 1, "engineVersion": report["engineVersion"],
        "hardware": hardware, "backend": report["backend"], "repeats": repeats,
        "quality": "Low", "width": 1280, "height": 720, "targetFps": 60,
        "warmup": 30, "samples": 240, "sceneChecks": len(report["checks"]),
        "meets30Fps": all(row["meets30Fps"] for row in rows),
        "meets60Fps": all(row["meets60Fps"] for row in rows),
        "runs": rows,
    }


def record(binary, output, repeats):
    require(1 <= repeats <= 10, "Use 1 to 10 repetitions")
    binary = binary.resolve()
    output = output.resolve()
    output.mkdir(parents=True, exist_ok=False)

    def launch(name, *args):
        exe = binary / ("minvex_" + name + (".exe" if sys.platform == "win32" else ""))
        print(exe.name, *args, flush=True)
        subprocess.run([exe, *args], check=True, timeout=300)

    launch("scene_check", output)
    scenes(output)
    for viewer in dict.fromkeys(viewer for viewer, _ in CASES.values()):
        launch(viewer, "--exercise")
    for i in range(1, repeats + 1):
        for name, (viewer, mode) in CASES.items():
            launch(viewer, mode, output / f"{name}-{i}.json")
    result = summarize(output, repeats)
    with (output / "summary.csv").open("w", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=result["runs"][0].keys())
        writer.writeheader()
        writer.writerows(result["runs"])
    write(output / "summary.json", result)
    return result


def verify(folder):
    saved = read(folder / "summary.json")
    actual = summarize(folder, saved["repeats"])
    # JSON booleans must not match numeric 0/1 in a stored verdict.
    require(json.dumps(saved, sort_keys=True) == json.dumps(actual, sort_keys=True), f"Stale summary in {folder}")
    return actual


def compare(first, second):
    # Re-read the telemetry and PNGs before combining platform evidence.
    reports = [verify(first), verify(second)]
    require({r["backend"] for r in reports} == set(PLATFORMS), "Need Windows x64 and macOS arm64 results")
    a, b = reports
    require(a["engineVersion"] == b["engineVersion"] and a["repeats"] == b["repeats"],
            "Different SDK versions or repetition counts")
    return {"format": "MinvexPluginComparison", "version": 1, "engineVersion": a["engineVersion"],
            "meets30Fps": all(r["meets30Fps"] for r in reports),
            "meets60Fps": all(r["meets60Fps"] for r in reports),
            "platforms": {r["backend"]: r for r in reports}}


def assess(folders, *, requested=True, required=False, pair=False, repeats=None, backend=None, version=None):
    """Assess saved files independently of process exit codes and SDK installation."""
    require(requested or not required, "A required measurement cannot be disabled")
    result = {"requested": requested, "required": required, "executed": False,
              "status": "NOT_REQUESTED", "meets30Fps": None, "meets60Fps": None}
    if not requested:
        return result
    try:
        # An incomplete collection can contain real samples. Never treat an
        # image-only scene check or a summary alone as a performance run.
        result["executed"] = any((folder / f"{name}-1.json").is_file()
                                 for folder in folders for name in CASES)
        expected = 2 if pair else 1
        if len(folders) < expected:
            raise FileNotFoundError(f"Expected {expected} measurement folders, got {len(folders)}")
        require(len(folders) == expected, "Unexpected extra measurement folder")
        data = compare(*folders) if pair else verify(folders[0])
        reports = data["platforms"] if pair else {data["backend"]: data}
        if repeats is not None:
            require(all(r["repeats"] == repeats for r in reports.values()), "Unexpected repetition count")
        if backend is not None:
            require(backend in reports, f"Expected {backend} measurements")
        if version is not None:
            require(data["engineVersion"] == version, "Measurement SDK version differs from the candidate")
        result.update(status="PASS" if data["meets30Fps"] else "BELOW_BASELINE",
                      executed=True, meets30Fps=data["meets30Fps"], meets60Fps=data["meets60Fps"],
                      engineVersion=data["engineVersion"],
                      platforms={key: {"runs": len(r["runs"]), "meets30Fps": r["meets30Fps"],
                                       "meets60Fps": r["meets60Fps"]} for key, r in reports.items()})
    except FileNotFoundError as error:
        result.update(status="MISSING", reason=str(error))
    except (OSError, ValueError, TypeError, KeyError, OverflowError) as error:
        result.update(status="INVALID", reason=str(error))
    return result


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    run = commands.add_parser("run", help="Run the example binaries and save a new results directory")
    run.add_argument("binary", type=Path)
    run.add_argument("output", type=Path)
    run.add_argument("--repeats", type=int, default=3)
    run.add_argument("--binary-file", action="store_true", help="Read the directory written by VerifySdk QUICKSTART_BIN_FILE")
    check = commands.add_parser("verify", help="Recheck one saved session offline")
    check.add_argument("folder", type=Path)
    pair = commands.add_parser("compare", help="Verify and pair Windows x64 and Apple Silicon sessions")
    pair.add_argument("first", type=Path)
    pair.add_argument("second", type=Path)
    pair.add_argument("output", type=Path)
    status = commands.add_parser("assess", help="Write a verdict even when reports are missing or disabled")
    status.add_argument("output", type=Path)
    status.add_argument("folders", nargs="*", type=Path)
    status.add_argument("--pair", action="store_true", help="Require one Windows and one Apple Silicon report")
    status.add_argument("--not-requested", action="store_true")
    status.add_argument("--repeats", type=int)
    status.add_argument("--version")
    for command in (run, check, pair, status):
        command.add_argument("--require-baseline", action="store_true",
                             help="Fail if any run misses 30 FPS average or exceeds 1000/30 ms at p95")
    args = parser.parse_args(argv)
    if args.command == "assess":
        result = assess(args.folders, requested=not args.not_requested, required=args.require_baseline,
                        pair=args.pair, repeats=args.repeats, version=args.version)
        require(not args.output.exists(), "Choose a new assessment file")
        write(args.output, result)
        print(json.dumps(result, ensure_ascii=False, indent=2))
        if result["status"] in ("MISSING", "INVALID"):
            return 1
        return 2 if args.require_baseline and not result["meets30Fps"] else 0
    if args.command == "run":
        if args.binary_file:
            args.binary = Path(args.binary.read_text(encoding="utf-8").strip())
            require(args.binary.is_absolute(), "Expected an absolute Quick Start binary directory")
        result = record(args.binary, args.output, args.repeats)
    elif args.command == "verify":
        result = verify(args.folder)
    else:
        require(not args.output.exists(), "Choose a new comparison file")
        result = compare(args.first, args.second)
        write(args.output, result)
    print(f"All runs within 30 FPS budget = {result['meets30Fps']}, 60 FPS budget = {result['meets60Fps']}")
    return 2 if args.require_baseline and not result["meets30Fps"] else 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, TypeError, KeyError, subprocess.SubprocessError) as error:
        sys.exit(f"Minvex plugin benchmark failed: {error}")
