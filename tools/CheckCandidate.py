"""Combine native CI evidence from one checkout. Never creates a tag or release."""

import argparse
import json
import re
import xml.etree.ElementTree as ET
from pathlib import Path

from Release import require, unique_keys, verify_assets, write_notes

PLATFORMS = {"Windows": ("Windows", "AMD64"), "macOS": ("Darwin", "arm64")}
VARIANTS = (("Debug", "ON"), ("Release", "ON"), ("Release", "OFF"))
CONTRACTS = {"release.metadata", "release.tags", "phase3.viewer", "phase4.document"}
PLUGIN_CONTRACTS = {"plugins.registry", "plugins.editor", "plugins.data"}


def check_tests(path, required):
    suite = ET.parse(path).getroot()
    cases = suite.findall("testcase")
    require(suite.tag == "testsuite" and len(cases) == int(suite.attrib["tests"]) and
            not any(int(suite.get(key, "0")) for key in ("errors", "failures", "disabled")),
            f"Incomplete or failing suite: {path}")
    passed, skipped = set(), {}
    for case in cases:
        name = case.attrib["name"]
        require(name not in passed and name not in skipped, f"Duplicate test: {name}")
        require(case.find("failure") is None and case.find("error") is None, f"Failed: {name}")
        if case.find("skipped") is not None:
            reason = case.findtext("system-out", "").strip()
            require(name == "plugins.device" and "No 48000 Hz output device" in reason,
                    f"Unexpected skipped test: {name}")
            skipped[name] = reason
        else:
            require(case.get("status") == "run", f"Did not run: {name}")
            passed.add(name)
    require(len(skipped) == int(suite.get("skipped", "0")), f"Inconsistent skip count: {path}")
    require(required <= passed, f"Missing required tests in {path}: {sorted(required - passed)}")
    return {"passed": len(passed), "skipped": skipped}


def collect(evidence, tag, sha):
    rows = []
    expected = {f"Minvex-evidence-{os}-{config}-{plugins}"
                for os in PLATFORMS for config, plugins in VARIANTS}
    require({p.name for p in evidence.iterdir()} == expected, "Expected six distinct native SDK jobs")
    digests = {}
    for os, (system, arch) in PLATFORMS.items():
        for config, plugins in VARIANTS:
            job = f"Minvex-evidence-{os}-{config}-{plugins}"
            folder = evidence / job
            info = json.loads((folder/"sdk-manifest.json").read_bytes(), object_pairs_hook=unique_keys)
            require(info["release"] == {"commit": sha, "tag": tag} and info["version"] == tag[1:].split("-")[0],
                    f"Wrong revision or version: {job}")
            require((info["system"], info["processor"], info["configuration"], info["flavor"]) ==
                    (system, arch, config, "native") and info["pointerBytes"] == 8, f"Wrong SDK: {job}")
            if os == "macOS":
                require(info["macosDeploymentTarget"] == "14.0", f"Wrong deployment target: {job}")
            enabled = plugins == "ON"
            require(("plugins" in info["components"]) == enabled and
                    (info["pluginCatalog"] is not None) == enabled, f"Wrong plugin configuration: {job}")
            required = CONTRACTS | PLUGIN_CONTRACTS if enabled else CONTRACTS
            row = {"system": system, "architecture": arch, "configuration": config, "plugins": enabled,
                   "compiler": info["compiler"], "contracts": check_tests(folder/"contracts.xml", required)}
            if enabled:
                row["installedExamples"] = check_tests(folder/"plugins.xml", {"plugins.minvex_sdk_replay"})
            else:
                require(not (folder/"plugins.xml").exists(), "Unexpected plugin consumer results")
            if config == "Release":
                digest, filename = (folder/"archive.sha256").read_text(encoding="ascii").strip().split("  ")
                require(re.fullmatch("[a-f0-9]{64}", digest), f"Invalid archive digest: {job}")
                row.update(archive=filename, sha256=digest)
                if enabled:
                    digests[os] = digest
            rows.append(row)
    return rows, digests


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("tag", "sha"):
        parser.add_argument("--" + name, required=True)
    for name in ("assets", "evidence", "output"):
        parser.add_argument("--" + name, type=Path, required=True)
    args = parser.parse_args()
    rows, digests = collect(args.evidence, args.tag, args.sha)
    verify_assets(args.assets, args.tag, args.sha, digests["Windows"], digests["macOS"])
    args.output.mkdir(parents=True, exist_ok=False)
    write_notes(args.tag, args.output/"release-notes.txt")
    result = {"revision": args.sha, "tag": args.tag, "nativeSdk": rows,
              "scope": "Build, CPU contracts and relocated SDK consumers. Desktop and minimum hardware require separate evidence."}
    report = json.dumps(result, indent=2)
    (args.output/"native-sdk.json").write_text(report + "\n", encoding="utf-8")
    print(report)


if __name__ == "__main__":
    main()
