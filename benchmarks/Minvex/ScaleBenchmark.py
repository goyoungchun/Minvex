"""Run from the source tree with profiling and benchmark targets enabled.

python ScaleBenchmark.py --bin BUILD/benchmarks/Minvex --output NEW_DIRECTORY
python ScaleBenchmark.py --summarize DIRECTORY [--baseline OTHER_DIRECTORY]
"""
import argparse
import csv
import gzip
import hashlib
import json
import math
import os
from pathlib import Path
from statistics import median
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
FIXTURE = HERE.parents[1] / "tests/Fixtures/AnimatedRibbon.gltf"


def require(condition, message):
    if not condition:
        raise ValueError(message)


def cases(smoke):
    for count in (1000, 10000):
        for visible in (10, 100):
            for moving in (0, 10, 100):
                if not smoke or (visible, moving) == (10, 10):
                    yield "repeat", count, visible, moving
        yield "mixed", count, 100, 0
        if not smoke or count == 1000:
            yield "edit", count, 100, 0
    yield "cloud", 65536, 100, 0
    yield "terrain", 131072, 100, 0


def name(case):
    kind, count, visible, moving = case
    return f"{kind}-{count}" + (f"-v{visible}-m{moving}" if kind == "repeat" else "")


def write(path, data):
    path.write_text(json.dumps(data, indent=2, allow_nan=False) + "\n", encoding="utf8")


def read(path):
    return json.loads(path.read_text(encoding="utf8"))


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(binary, dest, smoke, environment):
    exe = ".exe" if os.name == "nt" else ""
    scale = (binary / ("minvex_scale_benchmark" + exe)).resolve(strict=True)
    scene = (binary / ("minvex_scene_benchmark" + exe)).resolve(strict=True)
    dest.mkdir(parents=True)
    plan = list(cases(smoke))
    repeats, warmup, samples = (1, 2, 6) if smoke else (3, 30, 240)
    write(dest / "plan.json", dict(format=1, smoke=smoke, repeats=repeats, warmup=warmup,
                                   samples=samples, environment=environment, fixture=digest(FIXTURE),
                                   scaleBinary=digest(scale), sceneBinary=digest(scene)))
    for r in range(repeats):
        for case in (reversed(plan) if r % 2 else plan):
            kind, count, visible, moving = case
            output = dest / name(case) / str(r + 1)
            output.mkdir(parents=True)
            print(f"{r+1}/{repeats} {name(case)}", flush=True)
            cmd = [scene, FIXTURE] if kind == "terrain" else [
                scale, *map(str, (kind, count, visible, moving, warmup, samples))]
            # Each process has a fresh device, scene, trace and private output directory.
            with tempfile.TemporaryDirectory(dir=output) as directory:
                env = dict(os.environ, MINVEX_FRAME_TRACE="frames.csv")
                proc = subprocess.run(cmd, cwd=directory, env=env, check=True,
                                      stdout=subprocess.PIPE, timeout=300)
                raw = json.loads(proc.stdout)
                temp = Path(directory)
                if kind not in ("terrain", "cloud"):
                    (temp / "frames.csv").replace(output / "frames.csv")
                if kind in ("repeat", "mixed", "edit"):
                    files = ["saved.json"] if kind == "edit" else [f"view{i}.rgba" for i in range(3)]
                    for filename in files:
                        source = temp / "scene" / filename
                        raw["checks"][filename] = digest(source)
                        if not r:
                            (output / (filename + ".gz")).write_bytes(gzip.compress(source.read_bytes(), 1))
                write(output / "raw.json", raw)
    require(digest(scale) == read(dest / "plan.json")["scaleBinary"] and
            digest(scene) == read(dest / "plan.json")["sceneBinary"], "Binary changed during measurement")


def p95(values):
    require(values and all(math.isfinite(x) and x >= 0 for x in values), "Invalid sample")
    return sorted(values)[math.ceil(.95 * len(values)) - 1]


def trace_metrics(rows, first, samples):
    require(len(rows) >= first + samples and all(int(row["frameId"]) == i + 1
            and row["kind"] == "rendered" for i, row in enumerate(rows)), "Incomplete frame sequence")
    measured = rows[first:first + samples]
    metrics = {}
    for key in ("workMs", "prepareMs", "collectMs", "hashMs", "cullBatchMs", "uploadMs", "commitMs",
                "presentMs", "opaqueMs", "transparentMs", "reflectionMs", "sunShadowMs", "localShadowMs"):
        metrics[key] = p95([float(row[key]) for row in measured])
    metrics["uploadFrames"] = sum(float(row["uploadMs"]) > 0 for row in measured)
    valid = []
    reasons = {}
    for row in measured:
        if row["gpuStatus"] == "valid":
            valid.append(float(row["gpuMs"]))
        else:
            reason = row["gpuReason"]
            require(reason and not row["gpuMs"] and row["gpuStatus"] in ("missing", "discarded"),
                    "Ambiguous GPU result")
            reasons[reason] = reasons.get(reason, 0) + 1
    metrics["gpuValid"] = len(valid)
    if len(valid) == samples:
        metrics["gpuMs"] = p95(valid)
        for stage in ("sunShadow", "localShadow", "reflection", "opaque", "water", "transparent"):
            if all(row[stage + "GpuStatus"] == "valid" for row in measured):
                key = stage + "GpuMs"
                metrics[key] = p95([float(row[key]) for row in measured])
    return metrics, reasons


def analyze(folder, case, plan):
    raw = read(folder / "raw.json")
    kind, count, visible, moving = case
    if kind == "terrain":
        require(raw["format"] == "MinvexSceneBenchmark" and raw["terrainTriangles"] == count
                and raw["samples"] == 60, "Unexpected terrain test")
        return ({"asset": raw["modelContentHash"], "samples": 60}, {},
                {"terrainFirstPickMs": raw["terrainPick"]["firstMs"],
                 "terrainPickMs": raw["terrainPick"]["p95Ms"]}, {})
    inputs = raw["input"]
    require((inputs["kind"], inputs["count"], inputs["visible"], inputs["moving"]) == case
            and inputs["warmup"] == plan["warmup"] and inputs["samples"] == plan["samples"]
            and (inputs["width"], inputs["height"]) == (1280, 720), "Different workload")
    signature = dict(input=inputs, hardware=raw.get("hardware"), compiler=raw["compiler"],
                     configuration=raw["configuration"])
    metrics = {k: v for k, v in raw.items() if k.endswith(("Ms", "Bytes")) and isinstance(v, (float, int))}
    checks = raw["checks"]
    reasons = {}
    if kind in ("mixed", "repeat"):
        n = plan["samples"]
        start = plan["warmup"] + (2 if kind == "mixed" else 1)
        require(raw["sampleBegin"] == start and len(checks["hits"]) == 3 and len(raw["views"]) == 3
                and len(raw["maxRgbErrors"]) == (7 if kind == "mixed" else 3)
                and max(raw["maxRgbErrors"]) <= 20, "Incomplete or different views")
        require(all(v["fullDraws"] >= count and 0 < v["draws"] < v["fullDraws"]
                    for v in raw["views"]), "Incomplete individual draws")
        if kind == "repeat":
            require(all(v["instances"] == count * visible // 100 for v in raw["views"]), "Visibility mismatch")
        else:
            require(len(set(inputs["models"])) == 100 and all(raw["firstShadowDraws"]), "Missing mixed assets")
        with (folder / "frames.csv").open(encoding="utf8", newline="") as f:
            rows = list(csv.DictReader(f))
        phases, reasons = trace_metrics(rows, start, n)
        signature["gpuScope"] = sorted({row["gpuScope"] for row in rows[start:start + n]})
        metrics.update(phases)
        metrics.update(peakBuffers=raw["peakBuffers"], centerDraws=raw["views"][0]["draws"],
                       batchFrameMs=raw["batchMs"] / n, maxRgbError=max(raw["maxRgbErrors"]))
        arrays = {"newCalls": n, "newBytes": n, "updateRenderMs": n, "pickMs": 3}
        files = [f"view{i}.rgba" for i in range(3)]
    elif kind == "edit":
        require(len(checks["hits"]) == 32 and checks["saveBytes"] > 0, "Missing Editor checks")
        arrays = dict(searchMs=32, clickMs=32, clickThroughFrameMs=32, pickMs=32, editMs=32, undoMs=32, reopenMs=3)
        files = ["saved.json"]
    else:
        require(checks["cloud"][0] == count, "Wrong cloud size")
        arrays, files = {"cloudPickMs": 32}, []
    for label, size in arrays.items():
        require(len(raw[label]) == size, "Wrong sample count for " + label)
        metrics[label] = p95(raw[label])
    for filename in files:
        require(len(checks[filename]) == 64, "Missing artifact fingerprint")
        if folder.name == "1":
            data = gzip.decompress((folder / (filename + ".gz")).read_bytes())
            require(hashlib.sha256(data).hexdigest() == checks[filename], "Changed artifact " + filename)
    return signature, checks, metrics, reasons


def summary(directory):
    plan = read(directory / "plan.json")
    require(plan["format"] == 1 and (plan["repeats"], plan["warmup"], plan["samples"]) ==
            ((1, 2, 6) if plan["smoke"] else (3, 30, 240)), "Unexpected measurement plan")
    table = {}
    for case in cases(plan["smoke"]):
        key = name(case)
        runs, missing = [], []
        for i in range(plan["repeats"]):
            folder = directory / key / str(i + 1)
            inputs, checks, values, reasons = analyze(folder, case, plan)
            if i == 0:
                table[key] = dict(inputs=inputs, checks=checks, runs=runs, gpuReasons=missing)
            require(table[key]["inputs"] == inputs and table[key]["checks"] == checks,
                    f"{folder}: workload, device, reference image, pick or archive mismatch")
            runs.append(values)
            missing.append(reasons)
        common = set.intersection(*(set(run) for run in runs))
        table[key]["median"] = {k: median(run[k] for run in runs) for k in sorted(common)}
    return dict(plan=plan, cases=table)


def compare(reference, candidate):
    for key in ("format", "environment", "smoke", "repeats", "samples", "warmup", "fixture"):
        require(reference["plan"][key] == candidate["plan"][key], "Different " + key)
    require(reference["cases"].keys() == candidate["cases"].keys(), "Different cases")
    changes = {}
    for name_, test in candidate["cases"].items():
        baseline = reference["cases"][name_]
        require(test["inputs"] == baseline["inputs"], "Changed hardware or inputs: " + name_)
        require(test["checks"] == baseline["checks"], "Changed reference pixels, picks or archive: " + name_)
        before = baseline["median"]
        require(test["median"].keys() == before.keys(), "Incomparable metrics: " + name_)
        changes[name_] = {key: dict(before=before[key], after=value, delta=value - before[key])
                          for key, value in test["median"].items()}
    return changes


def summarize(directory, baseline):
    result = summary(directory)
    if baseline:
        write(directory / "comparison.json", compare(summary(baseline), result))
    write(directory / "summary.json", result)
    table = result["cases"]
    columns = sorted(set.union(*(set(case["median"]) for case in table.values())))
    with (directory / "median.csv").open("w", encoding="utf8", newline="") as output:
        writer = csv.DictWriter(output, fieldnames=["case"] + columns)
        writer.writeheader()
        for key, record in table.items():
            writer.writerow({"case": key, **record["median"]})
    print(f'{len(table)} cases, {result["plan"]["repeats"]} runs each. Times from arrays are nearest-rank p95.')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--smoke", action="store_true")
    parser.add_argument("--environment", default="unspecified")
    parser.add_argument("--summarize", type=Path)
    parser.add_argument("--baseline", type=Path)
    args = parser.parse_args()
    if args.summarize:
        summarize(args.summarize, args.baseline)
    elif args.bin and args.output:
        run(args.bin, args.output, args.smoke, args.environment)
        summarize(args.output, args.baseline)
    elif args.bin and args.smoke:
        with tempfile.TemporaryDirectory() as tmp:
            output = Path(tmp) / "smoke"
            run(args.bin, output, True, args.environment)
            summarize(output, None)
    else:
        parser.error("provide --bin with --output or --smoke, or --summarize")


if __name__ == "__main__":
    main()
