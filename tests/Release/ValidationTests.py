"""Regression checks for evidence failures and incomplete release gates."""
import json
import io
import sys
import tarfile
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import RunTests as validation


def lifecycle():
    samples = [{"phase": "after-shutdown", "rssBytes": 1000000, "logicalBytes": 0, "seconds": i / 4}
               for i in range(100)]
    samples += [{"phase": "soak", "rssBytes": 2000000, "logicalBytes": 512, "seconds": 25 + i}
                for i in range(1800)]
    samples.append({"phase": "soak-shutdown", "rssBytes": 1000000, "logicalBytes": 0, "seconds": 1825})
    return {"format": "MinvexLifecycleProbe", "cycles": 100, "soakSeconds": 1800, "elapsedSeconds": 1826,
            "failures": 0, "samples": samples}


class EvidenceTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="minvex-validation-")
        self.output = Path(self.temp.name).resolve()
        self.assertEqual(self.output.parent, Path(tempfile.gettempdir()).resolve())

    def tearDown(self):
        self.assertEqual(self.output.parent, Path(tempfile.gettempdir()).resolve())
        self.temp.cleanup()

    def write(self, name, value):
        (self.output / name).write_text(json.dumps(value), encoding="utf-8")

    def assess(self, results, **kwargs):
        return validation.assess(self.output, results, kwargs.get("minimum", True), True, kwargs.get("unchanged", True), kwargs.get("manual", {}))

    def test_plan_contains_every_automatic_followup(self):
        steps, _ = validation.plan(self.output)
        by_name = {s.name: s for s in steps}
        self.assertIn("--no-tests=error", by_name["debug-tests"].command)
        self.assertTrue(by_name["debug-variants"].validation)
        self.assertIn("-DRUN_PLUGIN_BENCHMARKS=OFF", by_name["release-sdk"].command)
        self.assertEqual(by_name["plugin-scenes"].requires, ["release-sdk"])
        self.assertNotEqual(by_name["plugin-scenes"].gate, "G9")
        for option in ("RENDERER", "PLUGINS", "SIMULATION", "EXAMPLES"):
            self.assertIn(f"-DMINVEX_BUILD_{option}=ON", by_name["release-configure"].command)
        self.assertNotIn("-DRUN_PLUGIN_BENCHMARKS=ON", by_name["debug-sdk"].command)
        self.assertIn("18000", by_name["p01-continuous"].command)
        self.assertIn("1800", by_name["g8-lifecycle"].command)
        self.assertIn("100", by_name["g8-lifecycle"].command)
        self.assertTrue(by_name["p02-morph-1"].command[-1] == "--animate")
        self.assertEqual(sum(s.name.startswith("p01-") and s.name not in ("p01-trace", "p01-continuous") for s in steps), 15)

    def test_three_suites_cover_the_full_plan_on_both_platforms(self):
        for system in ("Darwin", "Windows"):
            complete, _ = validation.plan(self.output, system=system)
            divided = [validation.plan(self.output, system=system, suite=suite)[0] for suite in ("contracts", "graphics", "release")]
            self.assertEqual({s.name for s in complete}, {s.name for suite in divided for s in suite})
            for suite in divided:
                available = set()
                for step in suite:
                    self.assertTrue(set(step.requires) <= available, step.name)
                    available.add(step.name)
            self.assertNotIn("profile-configure", {s.name for s in complete})

    def test_optional_measurements_off_keeps_sdk_and_required_performance(self):
        for system in ("Windows", "Darwin"):
            steps, _ = validation.plan(self.output, system=system, suite="release", plugin_benchmarks="off")
            by_name = {s.name: s for s in steps}
            self.assertNotIn("plugin-scenes", by_name)
            self.assertIn("p03-lighting-3", by_name)
            for name in ("debug-sdk", "release-sdk"):
                self.assertIn("-DPACKAGE=ON", by_name[name].command)
                self.assertIn("-DRUN_PLUGIN_BENCHMARKS=OFF", by_name[name].command)
                self.assertIn("cmake/VerifySdk.cmake", by_name[name].command)

    def test_plugin_measurement_cannot_change_sdk_gate(self):
        results = {name: {"gate": "G9", "status": "PASS"} for name in ("release-sdk", "debug-sdk")}
        disabled = self.assess(results)
        self.assertEqual(disabled["pluginBenchmarks"]["status"], "NOT_REQUESTED")
        self.assertFalse(disabled["measurements"]["executed"])
        required = validation.assess(self.output, results, True, True, True, {}, plugin_benchmarks="required")
        self.assertEqual(required["pluginBenchmarks"]["status"], "NOT_RUN")
        self.assertEqual(required["gates"]["G7"], "FAIL")
        self.assertEqual(required["gates"]["G9"], "PASS")
        results["plugin-scenes"] = {"gate": "PLUGIN", "status": "PASS"}
        missing = self.assess(results)
        self.assertEqual(missing["pluginBenchmarks"]["status"], "MISSING")
        self.assertEqual(missing["gates"]["G9"], "PASS")
        self.assertEqual(missing["gates"]["G7"], "FAIL")

    def test_invalid_lighting_cases_are_not_measurements(self):
        name = "p03-lighting-1"
        self.write(name + ".json", dict(format="MinvexLightingBenchmark", version=1, width=1280, height=720,
                   cubeInstances=100, pointLights=4, rectLights=4, shadowFaceSize=512, frames=600,
                   cases=[{"name": "one-moving-point", "completedMeanMs": 1}] * 4))
        report = self.assess({name: {"gate": "G7", "status": "PASS"}})
        self.assertEqual(report["measurements"]["issues"][name], "INVALID")
        self.assertEqual(report["gates"]["G7"], "FAIL")

    def test_windows_plan_contains_no_macos_tools_or_flags(self):
        steps, _ = validation.plan(self.output, system="Windows")
        for step in steps:
            self.assertNotIn(step.command[0], ("file", "otool", "xcrun", "leaks"))
            self.assertFalse(any("CMAKE_OSX" in arg for arg in step.command))
            self.assertFalse(step.validation)
        by_name = {s.name: s for s in steps}
        self.assertTrue(by_name["release-variants"].command[0].endswith(".exe"))
        self.assertIn("--inspect-pe", by_name["debug-architecture"].command)

    def test_cpu_and_desktop_tests_are_disjoint(self):
        steps, _ = validation.plan(self.output)
        by_name = {s.name: s for s in steps}
        for config in ("debug", "release"):
            self.assertIn("-DMINVEX_ENABLE_EXTENDED_TESTS=ON", by_name[config + "-configure"].command)
        self.assertIn("-LE", by_name["debug-tests"].command)
        self.assertIn("-L", by_name["debug-metal"].command)
        self.assertEqual(by_name["debug-metal"].command[by_name["debug-metal"].command.index("--parallel") + 1], "1")

    def test_mac_minimum_machine_is_not_a_windows_requirement(self):
        self.assertEqual(validation.POLICY["architectures"], {"Windows": "x64", "Darwin": "arm64"})
        steps, _ = validation.plan(self.output, system="Windows")
        results = {s.name: {"gate": s.gate, "status": "PASS"} for s in steps}
        report = validation.assess(self.output, results, False, True, True, {}, system="Windows")
        self.assertEqual(report["gates"]["G0"], "PASS")
        self.assertEqual(report["gates"]["G9"], "PASS")

    def test_failure_does_not_stop_independent_work(self):
        failed = validation.run_step(validation.Step("bad", "G1", [sys.executable, "-c", "raise SystemExit(7)"]), self.output, {})
        self.assertEqual(failed["status"], "FAIL")
        passed = validation.run_step(validation.Step("good", "G2", [sys.executable, "-c", "print('independent')"]), self.output, {"bad": failed})
        blocked = validation.run_step(validation.Step("blocked", "G1", [sys.executable], ["bad"]), self.output, {"bad": failed})
        self.assertEqual(passed["status"], "PASS")
        self.assertEqual(blocked["status"], "PENDING")

    def test_missing_registered_test_cannot_pass(self):
        with patch.object(validation, "capture", return_value={"exitCode": 0, "output": '{"tests": []}' } ):
            result = validation.run_step(validation.Step("debug-metal", "G3", ["ctest", "--test-dir", "unused"]), self.output, {})
        self.assertEqual(result["status"], "FAIL")

    def test_unexecuted_checks_stay_pending(self):
        report = self.assess({})
        self.assertEqual(report["conclusion"], "PENDING")
        self.assertEqual(report["gates"]["G8"], "PENDING")
        self.assertEqual(report["gates"]["G10"], "N/A")

    def test_partial_success_does_not_complete_a_gate(self):
        report = self.assess({"debug-tests": {"gate": "G1", "status": "PASS"}})
        self.assertEqual(report["gates"]["G1"], "PENDING")

    def test_metadata_failure_is_not_downgraded_by_missing_machine(self):
        report = self.assess({"metadata": {"gate": "G0", "status": "FAIL"}}, minimum=False)
        self.assertEqual(report["gates"]["G0"], "FAIL")
        self.assertEqual(report["conclusion"], "FAIL")

    def test_source_changes_fail_even_if_programs_pass(self):
        report = self.assess({"metadata": {"gate": "G0", "status": "PASS"}}, unchanged=False)
        self.assertEqual(report["gates"]["G0"], "FAIL")

    def test_stall_is_not_erased_by_focus_event(self):
        self.write("p01-dense-dynamic-1.json", {"ui": "dense-dynamic", "animation": False, "width": 1280, "height": 720,
                                                "frames": 6000, "over33ms": 3, "maxMs": 1043.513, "inputInterruptions": 1})
        report = self.assess({"p01-dense-dynamic-1": {"gate": "G7", "status": "PASS"}}, manual={"P01-foreground": {"status": "PASS", "evidence": "operator"}})
        self.assertEqual(report["gates"]["G7"], "FAIL")

    def test_invalid_or_missing_performance_data_fails(self):
        morph = {"frames": 6000, "width": 1280, "height": 720, "animation": True, "ui": "none", "meanMs": 5, "p95Ms": 7}
        for name, data in (("p02-morph-1", dict(morph, meanMs=float("nan"))), ("p02-morph-1", ["bad report"]),
                           ("p02-morph-1", dict(morph, animation=1)), ("p02-cubes-1", morph),
                           ("p02-equipment-1", dict(morph, quality="low", vsync=False, targetFps=0)),
                           ("p01-static-1", dict(morph, maxMs=20, over33ms=0))):
            with self.subTest(name=name, data=data):
                self.write(name + ".json", data)
                report = self.assess({name: {"gate": "G7", "status": "PASS"}})
                self.assertEqual(report["gates"]["G7"], "FAIL")

    def test_matching_but_incomplete_gpu_reports_cannot_pass(self):
        for prefix in ("p04-", "baseline-"):
            for run in (1, 2, 3):
                self.write(prefix + f"near-{run}.json", {"completedMeanMs": 1})
        self.assertEqual(self.assess({})["comparisons"]["near"]["status"], "PENDING")

    def test_manual_performance_failures_are_not_downgraded(self):
        report = self.assess({}, manual={"P05": {"status": "FAIL"}, "G8-thermal": {"status": "FAIL"}})
        self.assertEqual(report["gates"]["G7"], "FAIL")
        self.assertEqual(report["gates"]["G8"], "FAIL")

    def test_short_probe_does_not_complete_long_stability_gate(self):
        self.write("g8-lifecycle.json", dict(lifecycle(), soakSeconds=2, elapsedSeconds=30))
        report = self.assess({"g8-lifecycle": {"gate": "G8", "status": "PASS"}})
        self.assertEqual(report["gates"]["G8"], "PENDING")

    def test_stability_limit_applies_to_each_phase_and_excludes_final_shutdown(self):
        allowance = validation.POLICY["stability"]["rssGrowthAllowanceBytes"]
        self.assertEqual(allowance, 16 * 1024 * 1024)
        for phase, end in (("after-shutdown", 100), ("soak", 1900)):
            with self.subTest(phase=phase):
                evidence = lifecycle()
                tail = evidence["samples"][end - 10:end]
                for row in tail:
                    row["rssBytes"] += allowance
                tail[0]["rssBytes"] *= 2  # A single outlier cannot change the median.
                self.write("g8-lifecycle.json", evidence)
                report = self.assess({"g8-lifecycle": {"gate": "G8", "status": "PASS"}})
                self.assertEqual(report["stability"]["phases"][phase]["growthBytes"], allowance)
                self.assertEqual(report["stability"]["status"], "PASS")
                self.assertEqual(report["gates"]["G8"], "PENDING")  # Thermal review still required.
                for row in tail:
                    row["rssBytes"] += 1
                self.write("g8-lifecycle.json", evidence)
                report = self.assess({})
                self.assertEqual(report["stability"]["status"], "FAIL")
                self.assertEqual(report["gates"]["G8"], "FAIL")

    def test_lifecycle_requires_ordered_complete_samples_and_stable_allocations(self):
        for index, key, value in ((0, "rssBytes", True), (200, "rssBytes", None), (101, "seconds", 25),
                                  (0, "logicalBytes", None), (-1, "phase", "soak")):
            with self.subTest(index=index, key=key):
                evidence = lifecycle()
                evidence["samples"][index][key] = value
                self.assertEqual(validation.assess_lifecycle(evidence)["status"], "PENDING")
        evidence = lifecycle()
        for sample in evidence["samples"][100:-1]:
            sample["seconds"] = 25 + (sample["seconds"] - 25) * .5
        self.assertEqual(validation.assess_lifecycle(evidence)["status"], "PENDING")
        for index in (0, 100, -1):
            evidence = lifecycle()
            evidence["samples"][index]["logicalBytes"] += 1
            self.assertEqual(validation.assess_lifecycle(evidence)["status"], "FAIL")
        self.assertEqual(validation.assess_lifecycle(dict(lifecycle(), failures=1))["status"], "FAIL")

    def test_metal_step_failure_survives_missing_variant_report(self):
        report = self.assess({"debug-metal": {"gate": "G3", "status": "FAIL"}})
        self.assertEqual(report["gates"]["G3"], "FAIL")

    def test_baseline_extraction_rejects_traversal_and_links(self):
        for name, link in (("../escape", False), ("link", True)):
            archive = self.output / "unsafe.tar"
            with tarfile.open(archive, "w") as tar:
                member = tarfile.TarInfo(name)
                if link: member.type = tarfile.SYMTYPE; member.linkname = "../escape"
                else: member.size = 1
                tar.addfile(member, None if link else io.BytesIO(b"x"))
            with self.assertRaises(ValueError): validation.extract_baseline(archive, self.output / "extracted")
            self.assertFalse((self.output / "extracted").exists())

    def test_complete_evidence_can_pass_after_human_review(self):
        steps, _ = validation.plan(self.output, plugin_benchmarks="off")
        results = {s.name: {"gate": s.gate, "status": "PASS", "validationRequested": s.validation} for s in steps}
        for step in steps:
            name = step.name
            if name.startswith("p01-") and name != "p01-trace":
                self.write(name + ".json", {"frames": int(step.command[3]), "ui": step.command[2], "animation": False,
                                            "width": 1280, "height": 720, "over33ms": 0, "maxMs": 20})
            if name.startswith("p02-cubes-"):
                self.write(name + ".json", {"format": "MinvexBenchmark", "version": 2, "engine": "Minvex",
                    "scenario": "shared-cubes-v2-unbatched", "objects": 1000, "warmupFrames": 120, "measuredFrames": 6000,
                    "width": 1280, "height": 720, "vsync": False, "msaa": 1, "shadows": False, "lod": False,
                    "instancing": False, "frustumCulling": True, "postProcessing": False, "compression": "none",
                    "cadenceMeanMs": 5, "cadenceP95Ms": 7})
            if name.startswith("p02-equipment-"):
                self.write(name + ".json", {"format": "MinvexEquipmentProfile", "version": 1, "samples": 6000,
                    "width": 1280, "height": 720, "meanFrameMs": 5, "p95FrameMs": 7, "quality": "low", "vsync": False, "targetFps": 0})
            if name.startswith("p02-morph-"):
                self.write(name + ".json", {"frames": 6000, "width": 1280, "height": 720, "meanMs": 5, "p95Ms": 7,
                                            "animation": True, "ui": "none"})
            if name.startswith("p03-lighting-"):
                self.write(name + ".json", dict(format="MinvexLightingBenchmark", version=1, width=1280, height=720,
                           cubeInstances=100, pointLights=4, rectLights=4, shadowFaceSize=512, frames=600,
                           cases=[{"name": case, "completedMeanMs": 1} for case in
                                  ("no-local-shadows", "static-cached", "one-moving-point", "four-moving-points")]))
        for config in ("debug", "release"):
            self.write(config + "-variants.json", {"caseCount": 160, "unsupported": 0, "failures": 0, "cases": [{"status": "PASS"} for _ in range(160)]})
            (self.output / (config + "-metal.log")).write_text("Metal API Validation Enabled\nMetal GPU Validation Enabled\n", encoding="utf-8")
        for mode in ("near", "far-lod", "overdraw", "instancing"):
            for run in (1, 2, 3):
                for prefix in ("p04-", "baseline-"): self.write(prefix + mode + "-" + str(run) + ".json", {"format": "MinvexGpuCacheProbe", "version": 2, "mode": mode, "width": 1280, "height": 720, "frames": 1200 if mode == "instancing" else 6000, "objects": 1000 if mode == "instancing" else 1, "completedMeanMs": 1})
        self.write("g8-lifecycle.json", lifecycle())
        self.write("g8-observation.json", {"phase": "late", "elapsedSeconds": 1800, "leaks": {"exitCode": 0, "output": "0 leaks for 0 total leaked bytes"}})
        manual = {name: {"status": "PASS", "evidence": "fixture evidence", "assessor": "test operator", "date": "2026-11-16"} for name in validation.POLICY["manualChecks"]}
        report = self.assess(results, manual=manual)
        self.assertEqual(report["conclusion"], "PASS", report)
        self.assertEqual(report["measurements"]["expectedRuns"], 52)
        self.assertEqual(report["measurements"]["executedRuns"], 52)
        results["plugin-scenes"] = {"gate": "PLUGIN", "status": "PASS"}
        with patch.object(validation.PluginScenes, "assess", side_effect=lambda *a, **kw: {
                "requested": True, "required": kw["required"], "executed": True, "status": "BELOW_BASELINE"}):
            for mode, expected in (("report", "PASS"), ("required", "FAIL")):
                verdict = validation.assess(self.output, results, True, True, True, manual, plugin_benchmarks=mode)
                self.assertEqual(verdict["gates"]["G9"], "PASS")
                self.assertEqual(verdict["conclusion"], expected)
        del results["plugin-scenes"]
        for name in ("p03-lighting-2", "baseline-near-2", "p04-overdraw-3"):
            path = self.output / (name + ".json")
            content = path.read_bytes()
            path.unlink()
            verdict = self.assess(results, manual=manual)
            self.assertEqual(verdict["measurements"]["issues"][name], "MISSING")
            self.assertEqual(verdict["conclusion"], "FAIL")
            path.write_bytes(content)


if __name__ == "__main__":
    unittest.main()
