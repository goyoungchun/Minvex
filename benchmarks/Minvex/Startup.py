"""Compare fresh Windows player processes built against two installed native SDKs."""
import argparse
import ctypes
import hashlib
import json
import os
from pathlib import Path
import shutil
import statistics
import struct
import subprocess
import sys

HERE = Path(__file__).resolve().parent
ROLES = ("baseline", "candidate")
PLAYER = "minvex_startup_probe.exe"
PREREQUISITES = "Windows x64, D3D11 driver, Microsoft Visual C++ x64 redistributable (/MD)"
# Self-contained assets. Match both the imported model and submitted geometry.
MODELS = {"MaintenanceGearbox.glb": (5, 1280), "MorphRibbon.gltf": (1, 8)}


def require(condition, message):
    if not condition:
        raise ValueError(message)


def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def write(path, data):
    path.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def check_sdk(manifest):
    required = {"format": "MinvexSdk", "system": "Windows", "processor": "AMD64", "pointerBytes": 8,
                "flavor": "native", "configuration": "Release", "runtime": "MultiThreadedDLL"}
    require(all(manifest[k] == v for k, v in required.items()) and
            {"viewer", "graphics", "assets"} <= set(manifest["components"]) and
            manifest["compiler"].startswith("MSVC-" + manifest["msvcToolset"] + "."),
            "Expected a Windows x64 native Release /MD viewer SDK")


def inventory(player):
    files = {}
    for path in [player, *player.rglob("*")]:
        info = path.lstat()
        require(not path.is_symlink() and not getattr(info, "st_file_attributes", 0) & 0x400,
                f"Deployment contains a link: {path}")
        if path.is_file():
            files[path.relative_to(player).as_posix()] = {"bytes": info.st_size, "sha256": sha(path)}
    required = {PLAYER, "LICENSE", "NOTICE", "licenses/versions.json", *("assets/" + m for m in MODELS)}
    require(required <= files.keys() and all(row["bytes"] > 0 for row in files.values()),
            "Missing or empty player files")
    return files


def prepare(sdk, directory):
    directory.mkdir()
    manifest = sdk / "share/minvex/sdk-manifest.json"
    check_sdk(read(manifest))
    shutil.copyfile(manifest, directory / "sdk.json")
    build = directory / "build"
    subprocess.run(["cmake", "-S", HERE, "-B", build, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
                    "-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL", "-DCMAKE_TRY_COMPILE_CONFIGURATION=Release",
                    "-DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF", "-DMinvex_DIR=" + (sdk / "lib/cmake/Minvex").as_posix()],
                   check=True)
    subprocess.run(["cmake", "--build", build, "--target", "minvex_startup_probe", "--parallel", "4"], check=True)
    player = directory / "player"
    (player / "assets").mkdir(parents=True)
    shutil.copyfile(build / PLAYER, player / PLAYER)
    for model in MODELS:
        shutil.copyfile(sdk / "share/minvex/examples/assets" / model, player / "assets" / model)
    for name in ("LICENSE", "NOTICE"):
        shutil.copyfile(sdk / name, player / name)
    shutil.copytree(sdk / "share/minvex/licenses", player / "licenses", symlinks=True)
    write(directory / "files.json", inventory(player))
    subprocess.run(["pwsh", "-NoProfile", "-File", HERE.parent / "MeasureDeployment.ps1", "-Engine", "Minvex",
                    "-Root", player, "-Output", directory / "deployment.json", "-Prerequisites", PREREQUISITES],
                   check=True)


def deployment(directory):
    sdk = read(directory / "sdk.json")
    check_sdk(sdk)
    files = inventory(directory / "player")
    report = read(directory / "deployment.json")
    require(report["format"] == "MinvexDeployment" and report["version"] == 1 and report["engine"] == "Minvex"
            and report["prerequisites"] == PREREQUISITES and files == read(directory / "files.json")
            and report["fileCount"] == len(report["files"]) == len(files)
            and {row["path"].replace("\\", "/"): row["bytes"] for row in report["files"]} ==
            {name: item["bytes"] for name, item in files.items()}
            and report["totalBytes"] == sum(item["bytes"] for item in files.values()),
            f"Invalid or changed deployment: {directory}")
    return {"version": sdk["version"], "compiler": sdk["compiler"], "toolset": sdk["msvcToolset"],
            "totalBytes": int(report["totalBytes"]), "fileCount": len(files), "playerSha256": files[PLAYER]["sha256"],
            "models": {model: files["assets/" + model]["sha256"] for model in MODELS}}


def pair(root):
    baseline, candidate = [deployment(root / role) for role in ROLES]
    supported = {"2.0.0": ("2.1.", "2.2."), "2.1.0": ("2.2.",)}
    require(candidate["version"].startswith(supported.get(baseline["version"], ()))
            and baseline["toolset"] == candidate["toolset"] and baseline["models"] == candidate["models"],
            "Expected a supported SDK upgrade with the same MSVC toolset and identical models")
    return dict(zip(ROLES, (baseline, candidate)))


def check_rounds(rounds):
    require(type(rounds) is int and 2 <= rounds <= 100 and rounds % 2 == 0, "Expected 2..100 even rounds")


def order(rounds):
    check_rounds(rounds)
    for index in range(rounds):
        for model in MODELS:
            for role in (ROLES if index % 2 == 0 else ROLES[::-1]):
                yield model, role, f"{index + 1:02d}-{model}-{role}"


def collect(root, rounds):
    # QueryPerformanceCounter is shared across processes on this Windows host.
    # No SDK or build directory in PATH. The launched app must run from the payload.
    windows = Path(os.environ["SystemRoot"])
    env = dict(os.environ, PATH=os.pathsep.join(map(str, (windows / "System32", windows))))
    for model, role, name in order(rounds):
        player = root / role / "player"
        sample = root / "runs" / name
        sample.mkdir(parents=True)
        command = [player / PLAYER, "assets/" + model, sample]
        start = ctypes.c_longlong()
        require(ctypes.windll.kernel32.QueryPerformanceCounter(ctypes.byref(start)), "Cannot read launch clock")
        subprocess.run(command, cwd=player, env=env, check=True, timeout=30)
        write(sample / "launch.json", {"launch": start.value, "model": model, "role": role,
                                       "previewSha256": sha(sample / "model.bmp")})


def check_preview(path, expected):
    bitmap = path.read_bytes()
    require(len(bitmap) == 54 + 320 * 180 * 4 and bitmap[:2] == b"BM"
            and struct.unpack_from("<IIiiHHI", bitmap, 10) == (54, 40, 320, -180, 1, 32, 0),
            "Expected a 320x180 foreground client preview")
    blue, green, red = bitmap[54:57]
    changed = sum(max(abs(b - blue), abs(g - green), abs(r - red)) >= 16
                  for b, g, r in struct.iter_unpack("BBBx", bitmap[54:]))
    require(changed == expected and changed >= 576, "Missing model pixels")


def sample_data(directory, model, role, version, previous):
    launch = read(directory / "launch.json")
    probe = read(directory / "probe.json")
    snapshot = read(directory / "telemetry.json")
    require(launch["model"] == model and launch["role"] == role and
            launch["previewSha256"] == sha(directory / "model.bmp"), "Wrong run or missing preview")
    check_preview(directory / "model.bmp", probe["changedPixels"])
    require(probe["format"] == "MinvexStartupProbe" and probe["version"] == 1 and
            probe["engineVersion"] == version and probe["meshes"] == MODELS[model][0], "Wrong SDK or import")
    frequency = probe["ticksPerSecond"]
    ticks = [launch["launch"]] + [probe[k] for k in ("entry", "importStart", "importEnd", "firstCallback", "observed")]
    require(all(type(t) is int and t > 0 for t in ticks + [frequency]) and
            previous < ticks[0] < ticks[1] <= ticks[2] < ticks[3] < ticks[4] < ticks[5] <= ticks[0] + 30 * frequency,
            "Invalid or repeated startup clock samples")
    hw, quality = snapshot["hardware"], snapshot["quality"]
    metrics = {m["name"]: m["value"] for m in snapshot["metrics"]
               if m["section"] == "frame" and m["status"] == "Measured"}
    require(snapshot["format"] == "MinvexTelemetry" and snapshot["version"] == 1 and snapshot["live"] is True
            and snapshot["totalRenderedFrames"] > 0 and metrics["drawCalls"] > 0
            and metrics["triangles"] == MODELS[model][1] and hw["os"] == "Windows" and hw["architecture"] == "x64"
            and hw["activeGraphicsDevice"] is True and hw["backend"] == 1 and quality["applied"] is True
            and (quality["basePreset"], quality["width"], quality["height"], quality["effective"]["targetFps"])
            == (0, 1280, 720, 0), "Expected live Low 720p D3D11 model telemetry")
    machine = {k: hw[k] for k in ("os", "osVersion", "architecture", "cpu", "gpu", "gpuDeviceId")}
    require(all(machine.values()), "Missing hardware identity")
    machine.update(ticksPerSecond=frequency, playerCompiler=probe["compiler"])
    return machine, ticks[-1], {"importMs": (ticks[3] - ticks[2]) * 1000 / frequency,
                                "firstCallbackMs": (ticks[4] - ticks[0]) * 1000 / frequency,
                                "firstVisibleMs": (ticks[5] - ticks[0]) * 1000 / frequency}


def compare(baseline, candidate):
    delta = candidate - baseline
    return {"delta": delta, "deltaPercent": 100 * delta / baseline, "budget": None}


def summarize(root, rounds):
    packages = pair(root)
    samples = {model: {role: [] for role in ROLES} for model in MODELS}
    machine, previous = None, 0
    schedule = list(order(rounds))
    require({p.name for p in (root / "runs").iterdir()} == {name for _, _, name in schedule},
            "Missing or unexpected startup runs")
    for model, role, name in schedule:
        current, previous, values = sample_data(root / "runs" / name, model, role, packages[role]["version"], previous)
        require(current["playerCompiler"].startswith("MSVC-" + packages[role]["toolset"] + "."),
                "Player compiler does not match the SDK toolset")
        require(machine is None or machine == current, "Machine or clock changed during the comparison")
        machine = current
        samples[model][role].append(values)
    timings = {}
    for model, runs in samples.items():
        timings[model] = {}
        for metric in runs["baseline"][0]:
            stats = {}
            for role, rows in runs.items():
                values = [row[metric] for row in rows]
                stats[role] = {"median": statistics.median(values), "min": min(values), "max": max(values)}
            stats.update(compare(*(stats[role]["median"] for role in ROLES)))
            timings[model][metric] = stats
    return {"format": "MinvexStartupComparison", "version": 1, "status": "MEASURED", "rounds": rounds,
            "machine": machine, "deployments": packages, "prerequisites": PREREQUISITES,
            "deploymentBytes": compare(*(packages[role]["totalBytes"] for role in ROLES)),
            "timings": timings, "import": "First AssetRegistry.LoadModel in a fresh process, OS caches retained",
            "display": "Launch to first observed foreground model after DwmFlush and client readback (upper bound)"}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--baseline", type=Path, help="Extracted Windows native 2.0.0 or 2.1.0 SDK prefix")
    parser.add_argument("--candidate", type=Path, help="Extracted Windows native 2.2.x SDK prefix")
    parser.add_argument("--rounds", type=int, default=6, help="Even repetitions per model per SDK")
    parser.add_argument("--output", type=Path, required=True, help="Fresh evidence directory")
    parser.add_argument("--verify", action="store_true", help="Check an existing report offline without launching apps")
    args = parser.parse_args()
    root = args.output.resolve()
    try:
        if args.verify:
            report = read(root / "comparison.json")
            require(report == summarize(root, report["rounds"]), "Comparison does not match evidence")
        else:
            require(sys.platform == "win32" and args.baseline and args.candidate,
                    "Run in an x64 Visual Studio developer shell with --baseline and --candidate")
            check_rounds(args.rounds)
            root.mkdir(parents=True)
            for role, sdk in zip(ROLES, (args.baseline, args.candidate)):
                prepare(sdk.resolve(), root / role)
            pair(root)
            collect(root, args.rounds)
            report = summarize(root, args.rounds)
            write(root / "comparison.json", report)
        print(json.dumps(report, ensure_ascii=False, indent=2))
    except (OSError, ValueError, KeyError, TypeError, AttributeError, subprocess.SubprocessError) as error:
        parser.exit(1, f"Minvex startup: {error}\n")


if __name__ == "__main__":
    main()
