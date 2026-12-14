#!/usr/bin/env python3
"""Shared Windows/macOS test runner. Use the three scripts in tests/<platform>."""
import argparse
import hashlib
import json
import math
import os
import platform
import re
import shutil
import signal
import statistics
import subprocess
import sys
import tarfile
import time
from dataclasses import asdict, dataclass, field
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
POLICY = json.loads((ROOT / "tests/Acceptance.json").read_text(encoding="utf-8"))
sys.path.insert(0, str(ROOT / "benchmarks/Minvex"))
import PluginScenes


@dataclass
class Step:
    name: str
    gate: str
    command: list
    requires: list = field(default_factory=list)
    timeout: int = 1200
    validation: bool = False


def plan(output, baseline=None, system="Darwin", suite="all", trace=False, plugin_benchmarks=POLICY["pluginBenchmarks"]):
    mac = system == "Darwin"
    prefix = "macos" if mac else "windows"
    suffix = "" if mac else ".exe"
    builds = {c: ROOT / "out/build" / (prefix + "-" + c) for c in ("debug", "release", "core", "profile")}
    builds["baseline"] = output / "baseline-build"
    steps = []
    def add(name, gate, command, requires=(), timeout=1200, validation=False):
        steps.append(Step(name, gate, list(map(str, command)), list(requires), timeout, validation))
    add("metadata", "G0", ["cmake", "-DEXPECTED_VERSION=" + POLICY["release"], "-P", "cmake/VerifyReleaseVersion.cmake"])
    for config in ("debug", "release", "core") + (("profile",) if trace else ()):
        configure = ["cmake", "-S", ROOT, "-B", builds[config], "-G", "Ninja", "-DCMAKE_BUILD_TYPE=" + ("Debug" if config in ("debug", "core") else "Release"),
                     "-DBUILD_TESTING=ON"]
        if mac: configure += ["-DCMAKE_OSX_ARCHITECTURES=arm64", "-DCMAKE_OSX_DEPLOYMENT_TARGET=" + POLICY["deploymentTarget"]]
        if config == "core":
            configure += ["-DMINVEX_BUILD_RENDERER=OFF", "-DMINVEX_BUILD_EXAMPLES=OFF", "-DMINVEX_BUILD_EDITOR=OFF"]
        else:
            configure += ["-DMINVEX_ENABLE_RENDER_SMOKE_TEST=ON", "-DMINVEX_ENABLE_EXTENDED_TESTS=ON",
                          "-DMINVEX_BUILD_BENCHMARKS=ON", "-DMINVEX_ENABLE_FRAME_PROFILING=" + ("ON" if config == "profile" else "OFF")]
            if config == "release":
                configure += ["-DMINVEX_BUILD_RENDERER=ON", "-DMINVEX_BUILD_PLUGINS=ON",
                              "-DMINVEX_BUILD_SIMULATION=ON", "-DMINVEX_BUILD_EXAMPLES=ON"]
        gate = "DIAGNOSTIC" if config == "profile" else "G2" if config == "core" else "G1"
        add(config + "-configure", gate, configure)
        build = ["cmake", "--build", builds[config], "--parallel", "4"]
        if config == "profile": build += ["--target", "minvex_ui_frame_probe"]
        add(config + "-build", gate, build, [config + "-configure"])
        if config != "profile":
            add(config + "-tests", "G2" if config == "core" else "G1", ["ctest", "--test-dir", builds[config], "-LE", "desktop", "--parallel", "4", "--no-tests=error", "--output-on-failure", "--output-junit", output / (config + ".xml")], [config + "-build"])
        if config in ("debug", "release"):
            binaries = [builds[config] / "bin" / (name + suffix) for name in ("minvex_editor", "minvex_standalone", "minvex_embedded_host")]
            add(config + "-architecture", "G0", (["file"] if mac else [sys.executable, Path(__file__).resolve(), "--inspect-pe"]) + binaries, [config + "-build"])
            if mac: add(config + "-deployment", "G0", ["otool", "-l"] + binaries, [config + "-build"])
            add(config + "-metal", "G3", ["ctest", "--test-dir", builds[config], "-L", "desktop", "--parallel", "1", "--no-tests=error", "--verbose", "--output-junit", output / (config + "-desktop.xml")], [config + "-build"], validation=mac)
            add(config + "-variants", "G3", [builds[config] / ("minvex_lighting_pixels" + suffix), "--shader-variants", output / (config + "-variants.json")], [config + "-build"], validation=mac)
            sdk = ["cmake", "-DBUILD_DIR=" + str(builds[config]), "-DCONFIG=" + config.title(),
                   "-DPACKAGE=ON", "-DRUN_DESKTOP=ON", "-DRUN_BENCHMARK=ON"]
            sdk.append("-DRUN_PLUGIN_BENCHMARKS=OFF")
            if config == "release" and plugin_benchmarks != "off":
                sdk.append("-DQUICKSTART_BIN_FILE=" + str(output / "quickstart-bin.txt"))
            add(config + "-sdk", "G9", sdk + ["-P", "cmake/VerifySdk.cmake"], [config + "-build"])
            if config == "release" and plugin_benchmarks != "off":
                # Keep the installation result even if collection or the budget fails.
                add("plugin-scenes", "PLUGIN", [sys.executable, ROOT / "benchmarks/Minvex/PluginScenes.py",
                    "run", output / "quickstart-bin.txt", output / "plugin-scenes", "--binary-file",
                    "--repeats", POLICY["performance"]["repetitions"]], ["release-sdk"])
    release = builds["release"]
    baseline_requires = []
    if baseline is None:
        baseline = builds["baseline"]
        source = output / "baseline-source"
        add("baseline-archive", "G7", ["git", "archive", POLICY["baselineRevision"], "--output=" + str(output / "baseline.tar")])
        add("baseline-extract", "G7", [sys.executable, Path(__file__).resolve(), "--extract-baseline", output / "baseline.tar", source], ["baseline-archive"])
        add("baseline-configure", "G7", ["cmake", "-S", source, "-B", baseline, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release", "-DBUILD_TESTING=ON", "-DMINVEX_BUILD_EDITOR=OFF", "-DMINVEX_BUILD_EXAMPLES=OFF"] + (["-DCMAKE_OSX_ARCHITECTURES=arm64", "-DCMAKE_OSX_DEPLOYMENT_TARGET=" + POLICY["deploymentTarget"]] if mac else []), ["baseline-extract"])
        add("baseline-build", "G7", ["cmake", "--build", baseline, "--target", "minvex_gpu_efficiency_tests", "--parallel", "4"], ["baseline-configure"])
        baseline_requires = ["baseline-build"]
    probe = release / ("benchmarks/Minvex/minvex_ui_frame_probe" + suffix)
    for mode in ("none", "static", "dynamic", "dense-static", "dense-dynamic"):
        for run in range(1, POLICY["performance"]["repetitions"] + 1):
            add("p01-" + mode + "-" + str(run), "G7", [probe, "cube", mode, POLICY["performance"]["frames"], output / ("p01-" + mode + "-" + str(run) + ".json")], ["release-build"])
    add("p01-continuous", "G7", [probe, "cube", "dense-dynamic", POLICY["performance"]["continuousFrames"], output / "p01-continuous.json"], ["release-build"])
    if trace: add("p01-trace", "DIAGNOSTIC", [builds["profile"] / ("benchmarks/Minvex/minvex_ui_frame_probe" + suffix), "cube", "dense-dynamic", "6000", output / "p01-trace.json"], ["profile-build"])
    frames = POLICY["performance"]["frames"]
    for run in range(1, POLICY["performance"]["repetitions"] + 1):
        add("p02-cubes-" + str(run), "G7", [release / ("benchmarks/Minvex/minvex_benchmark" + suffix), "--objects", "1000", "--warmup", "120", "--frames", frames, "--output", output / ("p02-cubes-" + str(run) + ".json")], ["release-build"])
        add("p02-equipment-" + str(run), "G7", [release / ("bin/minvex_equipment" + suffix), "--exercise", "--quality", "low", "--no-vsync", "--target-fps", "0", "--frames", frames + 30, "--profile", output / ("p02-equipment-" + str(run) + ".json")], ["release-build"])
        add("p02-morph-" + str(run), "G7", [probe, ROOT / "tests/Fixtures/MorphRibbon.gltf", "none", frames, output / ("p02-morph-" + str(run) + ".json"), "--animate"], ["release-build"])
        add("p03-lighting-" + str(run), "G7", [release / ("minvex_lighting_pixels" + suffix), output / ("p03-lighting-" + str(run) + ".json")], ["release-build"])
        for mode in ("near", "far-lod", "overdraw", "instancing"):
            add("p04-" + mode + "-" + str(run), "G7", [release / ("minvex_gpu_efficiency_tests" + suffix), mode, output / ("p04-" + mode + "-" + str(run) + ".json")], ["release-build"])
            add("baseline-" + mode + "-" + str(run), "G7", [baseline / ("minvex_gpu_efficiency_tests" + suffix), mode, output / ("baseline-" + mode + "-" + str(run) + ".json")], baseline_requires)
    add("g8-lifecycle", "G8", [release / ("minvex_native_lifecycle" + suffix), "--cycles", POLICY["stability"]["cycles"], "--soak-seconds", POLICY["stability"]["soakSeconds"], "--output", output / "g8-lifecycle.json"], ["release-build"], timeout=3600)
    if suite != "all":
        common = {c + s for c in ("debug", "release") for s in ("-configure", "-build")}
        def included(step):
            if step.name in common: return True
            if suite == "contracts": return step.name == "metadata" or step.name.startswith("core-") or step.name in ("debug-tests", "release-tests")
            if suite == "graphics": return step.name.endswith(("-architecture", "-deployment", "-metal", "-variants"))
            return step.name == "metadata" or step.name.endswith("-sdk") or step.gate in ("G7", "G8", "PLUGIN", "DIAGNOSTIC")
        steps = [step for step in steps if included(step)]
    return steps, builds


def capture(command):
    try:
        result = subprocess.run(command, cwd=ROOT, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=False, timeout=90)
        return {"command": command, "exitCode": result.returncode, "output": result.stdout}
    except (OSError, subprocess.TimeoutExpired) as error:
        return {"command": command, "exitCode": None, "output": str(error)}


def fingerprint():
    paths = subprocess.check_output(["git", "ls-files", "-co", "--exclude-standard", "-z"], cwd=ROOT).split(b"\0")
    result = {}
    for raw in paths:
        if not raw: continue
        name = os.fsdecode(raw)
        path = ROOT / name
        if path.is_file() and not name.lower().endswith(".md"):
            result[name] = hashlib.sha256(path.read_bytes()).hexdigest()
    return result


def clean_source():
    changed = subprocess.check_output(["git", "diff", "--name-only", "HEAD", "-z"], cwd=ROOT)
    untracked = subprocess.check_output(["git", "ls-files", "--others", "--exclude-standard", "-z"], cwd=ROOT)
    # Markdown remains a local draft under AGENTS.md; it is not candidate code.
    return not any(raw and not os.fsdecode(raw).lower().endswith(".md") for raw in (changed + b"\0" + untracked).split(b"\0"))


def stop_process(process):
    if process is None or process.poll() is not None: return
    posix = platform.system() != "Windows"
    if posix: os.killpg(process.pid, signal.SIGTERM)
    else: process.terminate()
    try: process.wait(timeout=10)
    except subprocess.TimeoutExpired:
        if posix: os.killpg(process.pid, signal.SIGKILL)
        else: process.kill()
        process.wait()


def run_step(step, output, prior):
    if any(prior.get(name, {}).get("status") != "PASS" for name in step.requires):
        return {"status": "PENDING", "reason": "prerequisite failed or did not run", "command": step.command}
    env = os.environ.copy()
    env["LC_ALL"] = "C"
    for name in list(env):
        if name.startswith(("MTL_DEBUG_LAYER", "MTL_SHADER_VALIDATION")) or name in ("MINVEX_FRAME_TRACE", "METAL_DEVICE_WRAPPER_TYPE"):
            env.pop(name, None)
    if step.validation:
        env.update(MTL_DEBUG_LAYER="1", MTL_SHADER_VALIDATION="1", MTL_SHADER_VALIDATION_REPORT_TO_STDERR="1", MTL_SHADER_VALIDATION_ABORT_ON_FAULT="1")
    if step.name == "p01-trace": env["MINVEX_FRAME_TRACE"] = str(output / "frame-trace.csv")
    started = time.monotonic()
    observed = set()
    result = {"command": step.command, "validationRequested": step.validation}
    process = None
    try:
        if step.command[0] == "ctest":
            folder = step.command[step.command.index("--test-dir") + 1]
            selection = ["-L", "desktop"] if "-L" in step.command else ["-LE", "desktop"]
            inventory = capture(["ctest", "--test-dir", folder, "--show-only=json-v1"] + selection)
            required = {"phase2.asset", "phase2.scene", "phase3.result"} if step.name.endswith("-tests") else {"lighting.pixels", "optimization.gpu", "ui.pixels", "native.lifecycle", "integration.embedded", "integration.editor", "ui.editor.advanced"}
            try: registered = {t["name"] for t in json.loads(inventory["output"])["tests"]}
            except (ValueError, KeyError, TypeError): registered = set()
            if inventory["exitCode"] != 0 or not required <= registered:
                return dict(result, status="FAIL", reason="Required tests absent: " + ", ".join(sorted(required - registered)))
        with (output / (step.name + ".log")).open("w", encoding="utf-8") as log:
            process = subprocess.Popen(step.command, cwd=ROOT, env=env, stdout=log, stderr=subprocess.STDOUT, start_new_session=platform.system() != "Windows")
            result["pid"] = process.pid
            while process.poll() is None:
                elapsed = time.monotonic() - started
                if elapsed > step.timeout:
                    stop_process(process)
                    result.update(status="FAIL", reason="timeout", exitCode=process.returncode)
                    break
                observation = "late" if elapsed >= POLICY["stability"]["soakSeconds"] - 30 else "early" if elapsed >= 60 else None
                if platform.system() == "Darwin" and step.name == "g8-lifecycle" and observation and observation not in observed:
                    observed.add(observation)
                    evidence = {"leaks": capture(["leaks", str(process.pid)]), "thermal": capture(["pmset", "-g", "therm"])}
                    evidence.update(elapsedSeconds=elapsed,phase=observation)
                    (output / ("g8-observation.json" if observation == "late" else "g8-observation-early.json")).write_text(json.dumps(evidence, indent=2), encoding="utf-8")
                time.sleep(.5)
            else:
                result.update(status="PASS" if process.returncode == 0 else "FAIL", exitCode=process.returncode)
        if result.get("status") == "PASS" and step.name.endswith("-architecture") and step.command[0] == "file":
            content = (output / (step.name + ".log")).read_text(encoding="utf-8", errors="replace")
            if len(re.findall(r"Mach-O.*arm64", content)) != 3 or "x86_64" in content:
                result.update(status="FAIL", reason="Expected three native arm64 executables")
        if result.get("status") == "PASS" and step.name.endswith("-deployment"):
            content = (output / (step.name + ".log")).read_text(encoding="utf-8", errors="replace")
            versions = re.findall(r"\bminos\s+([\d.]+)", content)
            def version(value):
                numbers = tuple(map(int, value.split(".")))
                return numbers + (0,) * (3 - len(numbers))
            if len(versions) != 3 or any(version(v) != version(POLICY["deploymentTarget"]) for v in versions):
                result.update(status="FAIL", reason="Executable deployment target differs from policy")
    except OSError as error:
        stop_process(process)
        result.update(status="FAIL", reason=str(error))
    except KeyboardInterrupt:
        stop_process(process)
        raise
    result["elapsedSeconds"] = time.monotonic() - started
    return result


def read_json(path):
    try:
        value = json.loads(path.read_text(encoding="utf-8"))
        return value if isinstance(value, dict) else None
    except (OSError, ValueError): return None


def lock_builds():
    """OS lock is released even if a test process is interrupted or crashes."""
    directory = ROOT / "out"
    directory.mkdir(exist_ok=True)
    handle = (directory / ".minvex-tests.lock").open("a+b")
    if not handle.tell(): handle.write(b"0"); handle.flush()
    handle.seek(0)
    try:
        if os.name == "nt":
            import msvcrt
            msvcrt.locking(handle.fileno(), msvcrt.LK_NBLCK, 1)
        else:
            import fcntl
            fcntl.flock(handle.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
    except OSError:
        handle.close()
        raise RuntimeError("Another Minvex test suite is using the shared build directories.")
    return handle


def extract_baseline(archive, destination):
    destination = destination.resolve()
    with tarfile.open(archive) as source:
        members = source.getmembers()
        for member in members:
            relative = Path(member.name)
            target = (destination / relative).resolve()
            if relative.is_absolute() or ".." in relative.parts or destination not in target.parents or not (member.isfile() or member.isdir()):
                raise ValueError("Unsafe baseline archive member: " + member.name)
        if destination.exists():
            expected = {m.name.rstrip("/") for m in members if m.isfile()}
            actual = {p.relative_to(destination).as_posix() for p in destination.rglob("*") if p.is_file()}
            if actual != expected: raise ValueError("Existing baseline source differs from archive")
            for member in members:
                if member.isfile() and (destination / member.name).read_bytes() != source.extractfile(member).read():
                    raise ValueError("Existing baseline file differs: " + member.name)
            return
        destination.mkdir(parents=True)
        for member in members:
            target = destination / member.name
            if member.isdir(): target.mkdir(parents=True, exist_ok=True)
            else:
                target.parent.mkdir(parents=True, exist_ok=True)
                with source.extractfile(member) as stream, target.open("wb") as output:
                    shutil.copyfileobj(stream, output)


def warning_summary(output, results):
    patterns = {
        "unused-uniform-binding": r"unused.*(?:vertex|fragment).*bind|(?:vertex|fragment).*bind.*(?:unused|not used)",
        "redundant-state": r"redundant.*(?:stencil|depthbias|cull|blend|winding|depthstencil)",
        "redundant-buffer": r"redundant.*buffer",
        "unused-viewport-scissor": r"(?:viewport|scissor).*(?:unused|not used)",
        "validation-dontcare-clear": r"dontcare.*(?:clear|magenta)",
        "missing-field-initializers": r"Wmissing-field-initializers",
        "duplicate-libraries": r"ignoring duplicate librar",
        "unused-parameter": r"Wunused-parameter",
        "missing-braces": r"Wmissing-braces",
        "range-loop-copy": r"Wrange-loop-construct",
        "enum-conversion": r"Wdeprecated.*enum.*conversion",
    }
    summary = {"apiValidationSeen": False, "gpuValidationSeen": False, "categories": {k: 0 for k in patterns}, "unclassifiedCount": 0, "unclassifiedExamples": [], "requiresSourceAttributionReview": True}
    for name, result in results.items():
        path = output / (name + ".log")
        if not path.is_file(): continue
        with path.open(encoding="utf-8", errors="replace") as log:
            for line in log:
                if result.get("validationRequested"):
                    summary["apiValidationSeen"] |= bool(re.search(r"Metal API Validation.*Enabled", line, re.I))
                    summary["gpuValidationSeen"] |= bool(re.search(r"Metal (?:GPU|Shader) Validation.*Enabled", line, re.I))
                if not re.search(r"warning|unused.*bind|redundant|dontcare.*clear", line, re.I): continue
                matches = [k for k, regex in patterns.items() if re.search(regex, line, re.I)]
                for key in matches: summary["categories"][key] += 1
                if not matches:
                    summary["unclassifiedCount"] += 1
                    if len(summary["unclassifiedExamples"]) < 40: summary["unclassifiedExamples"].append({"log": path.name, "line": line.strip()})
    return summary


def matches_fields(report, expected):
    # Python equates True and 1. The benchmark schemas distinguish them.
    return all(type(report.get(key)) is type(value) and report[key] == value for key, value in expected.items())


def cadence_metrics(name, report):
    """Require the producer's own fields so a different scene cannot stand in for a missing run."""
    display = POLICY["display"]
    fields = {"width": display["width"], "height": display["height"]}
    frames = POLICY["performance"]["frames"]
    if name.startswith("p02-cubes-"):
        fields.update(format="MinvexBenchmark", version=2, engine="Minvex", scenario="shared-cubes-v2-unbatched",
                      objects=1000, warmupFrames=120, measuredFrames=frames, vsync=False, msaa=1, shadows=False,
                      lod=False, instancing=False, frustumCulling=True, postProcessing=False, compression="none")
        keys = "cadenceMeanMs", "cadenceP95Ms"
    elif name.startswith("p02-equipment-"):
        fields.update(format="MinvexEquipmentProfile", version=1, samples=frames,
                      quality=display["quality"].lower(), vsync=display["vsync"], targetFps=display["targetFps"])
        keys = "meanFrameMs", "p95FrameMs"
    elif name.startswith("p02-morph-"):
        fields.update(frames=frames, ui="none", animation=True)
        keys = "meanMs", "p95Ms"
    else:
        return None, None
    if not matches_fields(report, fields): return None, None
    return report.get(keys[0]), report.get(keys[1])


def positive(value):
    return type(value) in (int, float) and math.isfinite(value) and value > 0


def measurement(name, data):
    """Validate the workload before applying its budget. P03 records timings only."""
    limits = POLICY["performance"]
    if name.startswith("p01-"):
        continuous = name == "p01-continuous"
        fields = {"ui": "dense-dynamic" if continuous else name[4:].rsplit("-", 1)[0],
                  "width": POLICY["display"]["width"], "height": POLICY["display"]["height"],
                  "animation": False, "frames": limits["continuousFrames" if continuous else "frames"]}
        maximum, stalls = data.get("maxMs"), data.get("over33ms")
        if not matches_fields(data, fields) or not positive(maximum) or type(stalls) is not int or stalls < 0:
            return "INVALID"
        return "PASS" if not stalls and maximum <= limits["uiMaximumMs"] else "BELOW_BASELINE"
    if name.startswith("p02-"):
        mean, p95 = cadence_metrics(name, data)
        if not positive(mean) or not positive(p95):
            return "INVALID"
        return "PASS" if 1000 / mean >= limits["minimumAverageFps"] and p95 <= limits["p95LimitMs"] else "BELOW_BASELINE"
    if name.startswith("p03-"):
        fields = {"format": "MinvexLightingBenchmark", "version": 1, "width": 1280, "height": 720,
                  "cubeInstances": 100, "pointLights": 4, "rectLights": 4, "shadowFaceSize": 512, "frames": 600}
        cases = data.get("cases")
        names = ["four-moving-points", "no-local-shadows", "one-moving-point", "static-cached"]
        if (not matches_fields(data, fields) or not isinstance(cases, list)
                or not all(isinstance(c, dict) and isinstance(c.get("name"), str)
                           and positive(c.get("completedMeanMs")) for c in cases)
                or sorted(c["name"] for c in cases) != names):
            return "INVALID"
        return "MEASURED"
    mode = name.split("-", 1)[1].rsplit("-", 1)[0]
    fields = {"format": "MinvexGpuCacheProbe", "version": 2, "mode": mode, "width": 1280, "height": 720,
              "frames": 1200 if mode == "instancing" else 6000, "objects": 1000 if mode == "instancing" else 1}
    return "MEASURED" if matches_fields(data, fields) and positive(data.get("completedMeanMs")) else "INVALID"


def assess_measurements(output, results, expected):
    names = [s.name for s in expected if s.gate == "G7" and str(output / (s.name + ".json")) in s.command]
    timings, issues = {}, {}
    executed = 0
    for name in names:
        step = results.get(name, {})
        if step.get("status") == "PASS" or step.get("pid"):
            executed += 1
        if step.get("status") != "PASS":
            issues[name] = "FAILED" if step.get("status") == "FAIL" else "NOT_RUN"
            continue
        path = output / (name + ".json")
        data = read_json(path)
        status = measurement(name, data) if data else ("INVALID" if path.exists() else "MISSING")
        if status not in ("PASS", "MEASURED"):
            issues[name] = status
        elif name.startswith(("p04-", "baseline-")):
            timings[name] = data["completedMeanMs"]

    comparisons = {}
    runs = range(1, POLICY["performance"]["repetitions"] + 1)
    for mode in ("near", "far-lod", "overdraw", "instancing"):
        target = [timings.get(f"p04-{mode}-{i}") for i in runs]
        baseline = [timings.get(f"baseline-{mode}-{i}") for i in runs]
        if None in target + baseline:
            comparisons[mode] = {"status": "PENDING", "reason": "missing or invalid target or baseline"}
            continue
        ratio = statistics.median(target) / statistics.median(baseline)
        comparisons[mode] = {"status": "PASS" if ratio <= POLICY["performance"]["gpuRegressionRatio"] else "FAIL", "ratio": ratio}
        if comparisons[mode]["status"] == "FAIL":
            issues["p04-" + mode] = "BELOW_BASELINE"
    requested = any(name in results for name in names)
    status = next((v for v in ("FAILED", "INVALID", "MISSING", "BELOW_BASELINE", "NOT_RUN") if v in issues.values()), "PASS")
    return {"required": True, "requested": requested, "executed": bool(executed),
            "expectedRuns": len(names), "executedRuns": executed,
            "status": status if requested else "NOT_REQUESTED", "issues": issues if requested else {}}, comparisons


def assess_lifecycle(data):
    """Assess probe samples only. Process exit, thermal review and macOS leaks remain separate G8 checks."""
    policy = POLICY["stability"]
    allowance = policy["rssGrowthAllowanceBytes"]
    window = 10
    report = {"status": "PENDING", "rssGrowthAllowanceBytes": allowance, "windowSamples": window, "phases": {}}

    def incomplete(reason):
        return dict(report, reason=reason)

    if not isinstance(data, dict) or data.get("format") != "MinvexLifecycleProbe":
        return incomplete("Missing lifecycle probe")
    if type(data.get("failures")) is not int or data["failures"] < 0:
        return incomplete("Missing failure count")
    if data["failures"]:
        return dict(report, status="FAIL", reason="Lifecycle assertions failed")
    cycles, seconds, elapsed = (data.get(key) for key in ("cycles", "soakSeconds", "elapsedSeconds"))
    if (type(cycles) is not int or cycles < policy["cycles"] or type(seconds) is not int or
            seconds < policy["soakSeconds"] or not positive(elapsed) or elapsed < seconds):
        return incomplete("Insufficient duration or cycles")
    samples = data.get("samples")
    if not isinstance(samples, list) or len(samples) < cycles + int(seconds * .8) + 1:
        return incomplete("Insufficient cycle or soak samples")
    previous = -1
    for index, sample in enumerate(samples):
        phase = "after-shutdown" if index < cycles else "soak-shutdown" if index == len(samples) - 1 else "soak"
        if not isinstance(sample, dict) or sample.get("phase") != phase:
            return incomplete("Missing or unordered lifecycle phases")
        tick = sample.get("seconds")
        if type(tick) not in (int, float) or not 0 <= tick <= elapsed or tick <= previous:
            return incomplete("Invalid or repeated sample timestamp")
        previous = tick
        if type(sample.get("logicalBytes")) is not int or sample["logicalBytes"] < 0:
            return incomplete("Missing logical GPU allocation")
        if type(sample.get("rssBytes")) is not int or sample["rssBytes"] <= 0:
            return incomplete("Missing resident memory sample")
    soak = samples[cycles:-1]
    if soak[-1]["seconds"] - soak[0]["seconds"] < seconds - 5:
        return incomplete("Soak samples do not cover the requested duration")
    logical = soak[0]["logicalBytes"]
    restored = (logical > 0 and all(s["logicalBytes"] == logical for s in soak)
                and all(s["logicalBytes"] == 0 for s in samples[:cycles]) and samples[-1]["logicalBytes"] == 0)
    report.update(logicalRestored=restored, soakLogicalBytes=logical, cycles=cycles, soakSeconds=seconds,
                  elapsedSeconds=elapsed)
    for name, rows in (("after-shutdown", samples[:cycles]), ("soak", soak)):
        rss = [row["rssBytes"] for row in rows]
        first, last = statistics.median(rss[:window]), statistics.median(rss[-window:])
        report["phases"][name] = {"samples": len(rss), "spanSeconds": rows[-1]["seconds"] - rows[0]["seconds"],
                                  "firstMedianBytes": first, "lastMedianBytes": last, "growthBytes": last - first,
                                  "withinAllowance": last - first <= allowance}
    report["status"] = "PASS" if restored and all(p["withinAllowance"] for p in report["phases"].values()) else "FAIL"
    return report


def assess(output, results, minimum_environment, clean_source, unchanged, manual, external_baseline=False,
           system="Darwin", plugin_benchmarks=None):
    def manual_status(names):
        rows = [manual.get(name, {}) for name in names]
        if any(row.get("status") == "FAIL" for row in rows): return "FAIL"
        return "PASS" if all(row.get("status") == "PASS" and row.get("evidence") and row.get("assessor") and row.get("date") for row in rows) else "PENDING"
    gates = {}
    expected, _ = plan(output, Path(".") if external_baseline else None, system)
    for gate in ("G0", "G1", "G2", "G3", "G4", "G5", "G6", "G7", "G8", "G9", "G10"):
        required = {s.name for s in expected if s.gate == gate}
        statuses = [results.get(name, {}).get("status", "PENDING") for name in required]
        statuses += [v["status"] for name, v in results.items() if v.get("gate") == gate and name not in required]
        gates[gate] = "FAIL" if "FAIL" in statuses else "PASS" if statuses and all(s == "PASS" for s in statuses) else "PENDING"
    if gates["G0"] != "FAIL" and (not clean_source or system == "Darwin" and not minimum_environment): gates["G0"] = "PENDING"
    if unchanged is False: gates["G0"] = "FAIL"
    elif unchanged is None and gates["G0"] != "FAIL": gates["G0"] = "PENDING"
    if system == "Darwin" and not minimum_environment and gates["G9"] == "PASS": gates["G9"] = "PENDING"
    variants = [read_json(output / (c + "-variants.json")) for c in ("debug", "release")]
    if any(v and v.get("failures") for v in variants): gates["G3"] = "FAIL"
    elif gates["G3"] != "FAIL" and not all(v and v.get("caseCount") == 160 and len(v.get("cases", [])) == 160 and all(c.get("status") == "PASS" for c in v["cases"]) for v in variants): gates["G3"] = "PENDING"
    # Validation must be observed in logs, and warning attribution is a review.
    review = manual_status(["G3-validation-review"])
    if review == "FAIL": gates["G3"] = "FAIL"
    elif gates["G3"] == "PASS":
        warnings = warning_summary(output, results)
        gates["G3"] = review if system != "Darwin" or warnings["apiValidationSeen"] and warnings["gpuValidationSeen"] else "PENDING"
    pixel_steps = [results.get(c + "-metal", {}).get("status") for c in ("debug", "release")]
    gates["G4"] = "FAIL" if "FAIL" in pixel_steps else "PASS" if all(s == "PASS" for s in pixel_steps) else "PENDING"
    gates["G5"] = manual_status(["U03", "U04"])
    gates["G6"] = manual_status(["G6-debug", "G6-release"])
    if gates["G5"] == "PASS" and not all(s == "PASS" for s in pixel_steps): gates["G5"] = "PENDING"
    if gates["G6"] == "PASS" and not all(results.get(c + "-tests", {}).get("status") == "PASS" for c in ("debug", "release")): gates["G6"] = "PENDING"
    measurements, comparisons = assess_measurements(output, results, expected)
    if plugin_benchmarks is None:
        plugin_benchmarks = POLICY["pluginBenchmarks"] if "plugin-scenes" in results else "off"
    plugin_step = results.get("plugin-scenes", {})
    collected = plugin_step.get("status") == "PASS"
    plugins = PluginScenes.assess([output / "plugin-scenes"] if collected else [], requested=plugin_benchmarks != "off",
                                  required=plugin_benchmarks == "required", repeats=POLICY["performance"]["repetitions"],
                                  backend="Metal" if system == "Darwin" else "D3D11", version=POLICY["release"])
    if plugins["requested"] and not collected:
        plugins.update(status="FAILED" if plugin_step.get("status") == "FAIL" else "NOT_RUN",
                       reason=plugin_step.get("reason", "No successful collection step"),
                       executed=bool(plugin_step.get("pid")), meets30Fps=None, meets60Fps=None)
    performance_review = manual_status(["P01-foreground", "P05"])
    if (performance_review == "FAIL" or measurements["status"] in ("FAILED", "INVALID", "MISSING", "BELOW_BASELINE")
            or plugins["status"] in ("FAILED", "MISSING", "INVALID")
            or plugins["required"] and plugins["status"] != "PASS"):
        gates["G7"] = "FAIL"
    elif gates["G7"] != "FAIL" and (measurements["status"] != "PASS" or plugins["status"] == "NOT_RUN" or performance_review != "PASS"
                                     or system == "Darwin" and not minimum_environment):
        gates["G7"] = "PENDING"
    stability = assess_lifecycle(read_json(output / "g8-lifecycle.json"))
    observation = read_json(output / "g8-observation.json")
    if manual_status(["G8-thermal"]) == "FAIL" or stability["status"] == "FAIL": gates["G8"] = "FAIL"
    if gates["G8"] != "FAIL":
        if stability["status"] != "PASS" or manual_status(["G8-thermal"]) != "PASS": gates["G8"] = "PENDING"
        elif system == "Darwin" and (not observation or observation.get("phase") != "late" or observation.get("elapsedSeconds", 0) < POLICY["stability"]["soakSeconds"] - 60 or observation.get("leaks", {}).get("exitCode") != 0 or not re.search(r"\b0 leaks for\b", observation.get("leaks", {}).get("output", ""))): gates["G8"] = "PENDING"
    gates["G10"] = "N/A"
    review = manual_status(["release-review"])
    conclusion = "FAIL" if "FAIL" in gates.values() or review == "FAIL" else "PENDING" if "PENDING" in gates.values() or review != "PASS" else "PASS"
    return {"gates": gates, "measurements": measurements, "pluginBenchmarks": plugins, "comparisons": comparisons,
            "stability": stability,
            "releaseReview": review, "conclusion": conclusion, "auxiliaryReason": POLICY["auxiliaryGate"]}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plan", action="store_true")
    parser.add_argument("--execute", action="store_true")
    parser.add_argument("--suite", choices=("contracts", "graphics", "release", "all"), default="all")
    parser.add_argument("--platform", choices=("windows", "macos"), help="target platform (also checked before execution)")
    parser.add_argument("--trace", action="store_true", help="add a separate instrumented build; never replace normal performance evidence")
    parser.add_argument("--plugin-benchmarks", choices=("off", "report", "required"),
                        help="Release plugin scenes: disable, report both budgets, or require the 30 FPS baseline")
    parser.add_argument("--assess", type=Path, help="reassess collected evidence after completing manual-results.json")
    parser.add_argument("--assess-lifecycle", type=Path, help="check a lifecycle JSON's RSS and logical allocations only")
    parser.add_argument("--extract-baseline", nargs=2, type=Path, help=argparse.SUPPRESS)
    parser.add_argument("--inspect-pe", nargs="+", type=Path, help=argparse.SUPPRESS)
    parser.add_argument("--output", type=Path, help="shared evidence directory for all three suites; defaults to a source-specific directory")
    parser.add_argument("--baseline-dir", type=Path, help="matching baseline GPU probe executable directory on this same Mac")
    args = parser.parse_args(argv)
    if args.assess_lifecycle:
        report = assess_lifecycle(read_json(args.assess_lifecycle))
        print(json.dumps(report, indent=2))
        return 0 if report["status"] == "PASS" else 1
    if args.extract_baseline:
        extract_baseline(*args.extract_baseline); return 0
    if args.inspect_pe:
        for path in args.inspect_pe:
            data = path.read_bytes()
            offset = int.from_bytes(data[60:64], "little")
            if data[:2] != b"MZ" or data[offset:offset + 6] != b"PE\0\0\x64\x86": parser.error("Expected Windows x64 PE: " + str(path))
            print(str(path) + ": PE x64")
        return 0
    if args.assess:
        output = args.assess.resolve()
        environment = read_json(output / "environment.json")
        results = read_json(output / "exit-codes.json")
        if not environment or not results: parser.error("Collected environment.json and exit-codes.json are required.")
        recorded = environment.get("pluginBenchmarks")
        if recorded not in (None, "off", "report", "required"):
            parser.error("Invalid recorded plugin benchmark mode.")
        if args.plugin_benchmarks and recorded and args.plugin_benchmarks != recorded and args.plugin_benchmarks != "required":
            parser.error("Cannot relax or replace the recorded plugin benchmark mode during reassessment.")
        minimum = environment.get("minimumEnvironment", False)
        unchanged = None if "sourceUnchanged" not in environment else environment["sourceUnchanged"] and environment.get("policy") == POLICY and environment.get("sourceHashes") == fingerprint()
        report = assess(output, results, minimum, environment.get("sourceClean", False), unchanged,
                        read_json(output / "manual-results.json") or {}, environment.get("baseline", {}).get("external", False),
                        environment.get("system", "Darwin"), args.plugin_benchmarks or recorded)
        report.update(assessor="Automated reassessment of collected evidence and named manual reviews",recordedAtUtc=datetime.now(timezone.utc).isoformat())
        (output / "warning-summary.json").write_text(json.dumps(warning_summary(output, results), indent=2), encoding="utf-8")
        (output / "approval.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
        print(json.dumps(report, indent=2)); return 0 if report["conclusion"] == "PASS" else 1
    system = {"windows": "Windows", "macos": "Darwin"}.get(args.platform, platform.system())
    if system not in ("Windows", "Darwin"): parser.error("Select --platform windows or macos to inspect a plan on another host.")
    source = fingerprint()
    head = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT).decode().strip()
    source_id = hashlib.sha256(json.dumps([head, source], sort_keys=True).encode()).hexdigest()[:16]
    platform_name = "macos" if system == "Darwin" else "windows"
    output = (args.output or ROOT / "out/test-results" / platform_name / source_id).resolve()
    args.plugin_benchmarks = args.plugin_benchmarks or POLICY["pluginBenchmarks"]
    steps, builds = plan(output, args.baseline_dir.resolve() if args.baseline_dir else None, system, args.suite,
                         args.trace, args.plugin_benchmarks)
    if args.plan or not args.execute:
        print(json.dumps({"platform": platform_name, "suite": args.suite, "output": str(output), "policy": POLICY,
                          "pluginBenchmarks": args.plugin_benchmarks if args.suite in ("release", "all") else "off",
                          "steps": [asdict(s) for s in steps]}, indent=2)); return 0
    if platform.system() != system or platform.machine().lower() not in (("arm64",) if system == "Darwin" else ("amd64", "x86_64")):
        parser.error("Execution requires native Windows x64 or Apple Silicon macOS; --plan works on either host.")
    required_tools = ("git", "cmake", "ctest", "ninja") + (("xcrun", "leaks", "file", "otool") if system == "Darwin" else ("cl",))
    missing = [name for name in required_tools if not shutil.which(name)]
    if missing: parser.error("Missing required tools: " + ", ".join(missing))
    try: build_lock = lock_builds()
    except RuntimeError as error: parser.error(str(error))
    output.mkdir(parents=True, exist_ok=True)
    old_environment = read_json(output / "environment.json")
    if old_environment and (old_environment.get("sourceHashes") != source or old_environment.get("system") != system or old_environment.get("head") != head or old_environment.get("policy") != POLICY):
        parser.error("Evidence belongs to different source/platform/policy. Choose a new --output.")
    if old_environment and (old_environment.get("host") != platform.node() or old_environment.get("osVersion") != (platform.mac_ver()[0] if system == "Darwin" else platform.version())):
        parser.error("Evidence belongs to another machine/OS. Choose a new --output.")
    if (output / (args.suite + ".json")).exists(): parser.error("This suite already ran. Preserve it and choose a new --output for a complete rerun.")
    results = read_json(output / "exit-codes.json") or {}
    commands = {
        "cmake": ["cmake", "--version"], "ninja": ["ninja", "--version"], "git": ["git", "rev-parse", "HEAD"], "changes": ["git", "status", "--porcelain"]}
    if system == "Darwin": commands.update({
        "version": ["sw_vers"], "model": ["sysctl", "-n", "hw.model"], "ram": ["sysctl", "-n", "hw.memsize"], "rosetta": ["sysctl", "-in", "sysctl.proc_translated"], "power": ["pmset", "-g", "batt"], "powerSettings": ["pmset", "-g", "custom"], "display": ["system_profiler", "SPDisplaysDataType", "-json"], "thermal": ["pmset", "-g", "therm"], "xcode": ["xcodebuild", "-version"], "clang": ["xcrun", "clang", "--version"], "cmake": ["cmake", "--version"], "ninja": ["ninja", "--version"], "git": ["git", "rev-parse", "HEAD"], "changes": ["git", "status", "--porcelain"]})
    environment = old_environment or {name: capture(command) for name, command in commands.items()}
    environment.update(system=system,host=platform.node(),head=head,architecture=platform.machine(),osVersion=platform.mac_ver()[0] if system == "Darwin" else platform.version(),sourceHashes=source,sourceClean=clean_source(),policy=POLICY)
    if args.suite in ("release", "all"):
        environment["pluginBenchmarks"] = args.plugin_benchmarks
    baseline_directory=args.baseline_dir.resolve() if args.baseline_dir else builds["baseline"]
    environment["baseline"]={"directory":str(baseline_directory),"revision":POLICY["baselineRevision"] if not args.baseline_dir else "user-supplied; review provenance","external":bool(args.baseline_dir)}
    (output / "environment.json").write_text(json.dumps(environment, indent=2), encoding="utf-8")
    (output / "source.patch").write_bytes(subprocess.check_output(["git", "diff", "--binary", "HEAD"], cwd=ROOT))
    manual = {name: {"status": "PENDING", "evidence": "", "assessor": "", "date": "", "instruction": text} for name, text in POLICY["manualChecks"].items()}
    if not (output / "manual-results.json").exists(): (output / "manual-results.json").write_text(json.dumps(manual, indent=2), encoding="utf-8")
    print("Evidence: " + str(output), flush=True)
    selected = {}
    for step in steps:
        print(step.name, flush=True)
        cached_build = step.name.endswith(("-configure", "-build")) and results.get(step.name, {}).get("status") == "PASS"
        if not cached_build: results[step.name] = dict(run_step(step, output, results), gate=step.gate)
        selected[step.name] = results[step.name]
        (output / "exit-codes.json").write_text(json.dumps(results, indent=2), encoding="utf-8")
    os_version = environment["osVersion"].split(".")
    minimum = system == "Darwin" and environment["model"]["output"].strip() == POLICY["minimumMachine"]["model"] and environment["ram"]["output"].strip() == str(POLICY["minimumMachine"]["memoryBytes"]) and os_version[:2] == [str(POLICY["minimumMachine"]["osMajor"]), str(POLICY["minimumMachine"]["osMinor"])] and environment["rosetta"]["output"].strip() != "1"
    environment.update(minimumEnvironment=minimum,sourceUnchanged=source == fingerprint())
    binary=baseline_directory/("minvex_gpu_efficiency_tests" + (".exe" if system == "Windows" else ""))
    environment["baseline"]["probeSha256"]=hashlib.sha256(binary.read_bytes()).hexdigest() if binary.is_file() else None
    (output / "environment.json").write_text(json.dumps(environment, indent=2), encoding="utf-8")
    report = assess(output, results, minimum, environment["sourceClean"], environment["sourceUnchanged"],
                    read_json(output / "manual-results.json") or {}, bool(args.baseline_dir), system, environment.get("pluginBenchmarks"))
    (output / "warning-summary.json").write_text(json.dumps(warning_summary(output, results), indent=2), encoding="utf-8")
    report.update(assessor="Minvex automated evidence and named manual reviews",recordedAtUtc=datetime.now(timezone.utc).isoformat(),minimumEnvironment=minimum)
    (output / "approval.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(json.dumps(report, indent=2))
    suite_status = "FAIL" if any(r["status"] == "FAIL" for r in selected.values()) or not environment["sourceUnchanged"] else "PENDING" if any(r["status"] != "PASS" for r in selected.values()) else "PASS"
    if args.suite in ("release", "all") and any(report["gates"][gate] == "FAIL" for gate in ("G7", "G8", "G9")): suite_status = "FAIL"
    if args.suite == "graphics" and any(report["gates"][gate] == "FAIL" for gate in ("G3", "G4")): suite_status = "FAIL"
    summary = {"suite": args.suite, "status": suite_status, "approval": report["conclusion"], "output": str(output),
               "measurements": report["measurements"], "pluginBenchmarks": report["pluginBenchmarks"],
               "stability": report["stability"], "steps": selected}
    (output / (args.suite + ".json")).write_text(json.dumps(summary, indent=2), encoding="utf-8")
    print("Suite: " + suite_status + "; overall approval: " + report["conclusion"])
    build_lock.close()
    return 0 if suite_status == "PASS" else 1


if __name__ == "__main__":
    sys.exit(main())
