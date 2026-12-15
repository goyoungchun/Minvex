import copy
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "benchmarks/Minvex"))
from ScaleBenchmark import cases, compare, name, p95, trace_metrics


class ScaleComparison(unittest.TestCase):
    def test_cases(self):
        keys = [name(case) for case in cases(False)]
        self.assertEqual(len(set(keys)), 18)
        for size in (1000, 10000):
            for visible in (10, 100):
                for moving in (0, 10, 100):
                    self.assertIn(f"repeat-{size}-v{visible}-m{moving}", keys)
        self.assertEqual(p95(list(range(1, 21))), 19)
        with self.assertRaises(ValueError):
            p95([float("nan")])

    def test_trace(self):
        row = dict(kind="rendered", gpuStatus="valid", gpuMs="1.5")
        for key in ("work", "prepare", "collect", "hash", "cullBatch", "upload", "commit",
                    "present", "opaque", "transparent", "reflection", "sunShadow", "localShadow"):
            row[key + "Ms"] = "0"
        rows = [dict(row, frameId=str(i + 1)) for i in range(3)]
        rows[0]["workMs"] = "200"
        rows[2].update(gpuStatus="discarded", gpuReason="disjoint", gpuMs="")
        metrics, reasons = trace_metrics(rows, 1, 2)
        self.assertEqual((metrics["workMs"], metrics["gpuValid"], reasons), (0, 1, {"disjoint": 1}))
        self.assertNotIn("gpuMs", metrics)
        for broken in (rows[:-1], [rows[0], rows[1], rows[1]], [rows[0], dict(rows[1], kind="cached"), rows[2]]):
            with self.assertRaises(ValueError):
                trace_metrics(broken, 1, 2)

    def test_comparability(self):
        plan = dict(format=1, environment="device", smoke=False, repeats=3, samples=240, warmup=30, fixture="a")
        record = dict(inputs={"camera": 1}, checks={"view0.rgba": "a", "hits": [[1, 3]], "saved.json": "b"},
                      median={"workMs": 4})
        baseline = dict(plan=plan, cases={"fixture": record})
        candidate = copy.deepcopy(baseline)
        candidate["cases"]["fixture"]["median"]["workMs"] = 3
        self.assertEqual(compare(baseline, candidate)["fixture"]["workMs"]["delta"], -1)
        for section, key in (("inputs", "camera"), ("checks", "view0.rgba"),
                             ("checks", "hits"), ("checks", "saved.json")):
            broken = copy.deepcopy(candidate)
            broken["cases"]["fixture"][section][key] = "changed"
            with self.assertRaises(ValueError):
                compare(baseline, broken)
        candidate["plan"]["environment"] = "different"
        with self.assertRaises(ValueError):
            compare(baseline, candidate)


if __name__ == "__main__":
    unittest.main()
