"""Offline contract checks for the plugin scene runner. No graphics device required."""
import sys
import io
from contextlib import redirect_stdout
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "benchmarks/Minvex"))
import PluginScenes as runner


def snapshot(backend="D3D11"):
    os_name, arch, code = runner.PLATFORMS[backend]
    metrics = [
        ("frame", "averageFps", 50, "fps"), ("frame", "averageFrame", 20, "ms"),
        ("frame", "p95Frame", 22, "ms"), ("frame", "p95Cpu", 4, "ms"),
        ("frame", "gpuSampleCount", 0, "count"), ("frame", "drawCalls", 20, "count"),
        ("system", "processResidentMemory", 500000, "bytes"),
        ("gpu", "memoryUsage", None, "bytes"), ("resident", "total", 4000, "bytes"),
    ]
    return {
        "format": "MinvexTelemetry", "version": 1,
        "quality": {"basePreset": 0, "width": 1280, "height": 720, "applied": True, "effective": {"targetFps": 60}},
        "hardware": {"activeGraphicsDevice": True, "os": os_name, "architecture": arch, "backend": code,
                     "osVersion": "test", "cpu": "test", "gpu": "test"},
        "totalRenderedFrames": 270, "sampleCount": 240, "frameWindow": {"gpuSampleCount": 0, "debugRendering": False},
        "metrics": [{"section": section, "name": key, "value": value, "unit": unit, "source": "test",
                     "status": "Unsupported" if value is None else "Estimated" if section == "resident" else "Measured"}
                    for section, key, value, unit in metrics],
    }


class PluginScenes(unittest.TestCase):
    def test_unavailable_gpu_is_not_zero(self):
        row = runner.sample(snapshot("Metal"), "Metal")
        self.assertIsNone(row["p95GpuMs"])
        self.assertIsNone(row["gpuBytes"])
        self.assertEqual(row["engineEstimatedBytes"], 4000)
        self.assertTrue(row["meets30Fps"])
        self.assertFalse(row["meets60Fps"])

    def test_bad_frame_time_fails_even_when_mean_passes(self):
        raw = snapshot()
        raw["metrics"][2]["value"] = 34
        self.assertFalse(runner.sample(raw, "D3D11")["meets30Fps"])

    def test_wrong_preset_sample_count_and_architecture(self):
        for key, value in (("width", 1920), ("basePreset", 1), ("applied", False), ("effective", {"targetFps": 30})):
            raw = snapshot()
            raw["quality"][key] = value
            with self.assertRaises(ValueError):
                runner.sample(raw, "D3D11")
        for key in ("sampleCount", "totalRenderedFrames"):
            raw = snapshot()
            raw[key] -= 1
            with self.assertRaises(ValueError):
                runner.sample(raw, "D3D11")
        raw = snapshot("Metal")
        raw["hardware"]["architecture"] = "x64"
        with self.assertRaises(ValueError):
            runner.sample(raw, "Metal")

    def test_missing_duplicate_or_non_numeric_stat_cannot_pass(self):
        for value in (True, None, float("inf"), -1):
            raw = snapshot()
            raw["metrics"][2]["value"] = value
            with self.assertRaises(ValueError):
                runner.sample(raw, "D3D11")
        raw = snapshot()
        raw["metrics"].append(raw["metrics"][0])
        with self.assertRaises(ValueError):
            runner.sample(raw, "D3D11")
        raw = snapshot()
        raw["metrics"].pop(0)
        with self.assertRaises(KeyError):
            runner.sample(raw, "D3D11")

    def test_checks_need_actual_measurements_and_complete_captures(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            report = {"format": "MinvexSceneResults", "version": 1, "engineVersion": "test", "backend": "D3D11",
                      "width": 1280, "height": 720, "status": "PASS", "checks": []}
            runner.write(root / "results.json", report)
            with self.assertRaises(KeyError):
                runner.scenes(root)
            report["checks"].append({"scene": "rack", "name": "changedPixels", "pass": True,
                                     "min": 1, "max": 20, "actual": 0})
            runner.write(root / "results.json", report)
            with self.assertRaises(ValueError):
                runner.scenes(root)
            path = root / "partial.png"
            path.write_bytes(b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR\x00\x00\x05\x00\x00\x00\x02\xd0")
            with self.assertRaises(ValueError):
                runner.check_image(path)

    def test_partial_run_or_stale_summary_is_rejected(self):
        with tempfile.TemporaryDirectory() as temp, patch.object(runner, "scenes") as scenes:
            scenes.return_value = {"backend": "D3D11", "engineVersion": "test", "checks": []}
            folder = Path(temp)
            for name in runner.CASES:
                runner.write(folder / f"{name}-1.json", snapshot())
            result = runner.summarize(folder, 1)
            runner.write(folder / "summary.json", result)
            self.assertEqual(result, runner.verify(folder))
            with self.assertRaises(FileNotFoundError):
                runner.summarize(folder, 2)
            result["runs"][0]["p95FrameMs"] = 1
            runner.write(folder / "summary.json", result)
            with self.assertRaises(ValueError):
                runner.verify(folder)

    def test_disabled_missing_and_partial_measurements_have_no_verdict(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            runner.write(root / "results.json", {"status": "PASS"})
            disabled = runner.assess([root], requested=False)
            self.assertEqual(disabled["status"], "NOT_REQUESTED")
            self.assertFalse(disabled["requested"])
            self.assertFalse(disabled["executed"])
            missing = runner.assess([root], required=True)
            self.assertEqual(missing["status"], "MISSING")
            self.assertFalse(missing["executed"])
            self.assertIsNone(missing["meets30Fps"])
            runner.write(root / "rack-1.json", snapshot())
            partial = runner.assess([root], required=True)
            self.assertTrue(partial["executed"])
            self.assertEqual(partial["status"], "MISSING")
            self.assertIsNone(partial["meets60Fps"])
            with self.assertRaises(ValueError):
                runner.assess([], requested=False, required=True)

    def test_measured_below_budget_is_reported_with_distinct_exit_status(self):
        with tempfile.TemporaryDirectory() as temp, patch.object(runner, "scenes") as scenes, redirect_stdout(io.StringIO()):
            scenes.return_value = {"backend": "D3D11", "engineVersion": "test", "checks": []}
            root = Path(temp)
            for name in runner.CASES:
                raw = snapshot()
                if name == "cloud":
                    raw["metrics"][2]["value"] = 40
                runner.write(root / f"{name}-1.json", raw)
            runner.write(root / "summary.json", runner.summarize(root, 1))
            for mode, expected in (([], 0), (["--require-baseline"], 2)):
                path = root / f"assessment-{expected}.json"
                self.assertEqual(runner.main(["assess", str(path), str(root), *mode]), expected)
                result = runner.read(path)
                self.assertTrue(result["executed"])
                self.assertFalse(result["meets30Fps"])
                self.assertEqual(result["status"], "BELOW_BASELINE")
            for mismatch in (dict(repeats=3), dict(backend="Metal"), dict(version="other")):
                self.assertEqual(runner.assess([root], **mismatch)["status"], "INVALID")
            self.assertEqual(runner.assess([root, root], pair=True)["status"], "INVALID")
            self.assertEqual(runner.assess([root], pair=True)["status"], "MISSING")
            (root / "cloud-1.json").unlink()
            self.assertEqual(runner.main(["assess", str(root / "incomplete.json"), str(root)]), 1)

    def test_pair_has_independent_budget_and_platform_verdicts(self):
        with tempfile.TemporaryDirectory() as temp, patch.object(runner, "scenes") as scenes:
            roots = [Path(temp) / key for key in ("D3D11", "Metal")]
            scenes.side_effect = lambda root: {"backend": root.name, "engineVersion": "test", "checks": []}
            for root in roots:
                root.mkdir()
                for case in runner.CASES:
                    raw = snapshot(root.name)
                    if root.name == "Metal" and case == "junction":
                        raw["metrics"][2]["value"] = 35
                    runner.write(root / f"{case}-1.json", raw)
                runner.write(root / "summary.json", runner.summarize(root, 1))
            result = runner.assess(roots, pair=True, required=True, version="test", repeats=1)
            self.assertEqual(result["status"], "BELOW_BASELINE")
            self.assertTrue(result["platforms"]["D3D11"]["meets30Fps"])
            self.assertFalse(result["platforms"]["Metal"]["meets30Fps"])
            self.assertEqual(runner.assess(roots + roots[:1], pair=True)["status"], "INVALID")

    def test_compare_requires_both_platforms_and_same_version(self):
        windows = {"backend": "D3D11", "engineVersion": "1", "repeats": 3, "meets30Fps": True, "meets60Fps": False}
        mac = dict(windows, backend="Metal", meets30Fps=False)
        for invalid in (windows, dict(mac, repeats=1), dict(mac, engineVersion="2")):
            with patch.object(runner, "verify", side_effect=[windows, invalid]), self.assertRaises(ValueError):
                runner.compare("one", "two")
        with patch.object(runner, "verify", side_effect=[windows, mac]):
            self.assertFalse(runner.compare("one", "two")["meets30Fps"])


if __name__ == "__main__":
    unittest.main()
