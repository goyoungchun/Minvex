import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "benchmarks/Minvex"))
from FramePacing import BUDGET, cadence, window


class Pacing(unittest.TestCase):
    def test_unrounded_rank_and_budgets(self):
        self.assertTrue(cadence([16.5] * 57 + [20., 20., 19.5])["meets60Fps"])
        self.assertTrue(cadence([16.] * 90 + [BUDGET] * 10)["meets60Fps"])
        self.assertFalse(cadence([16.5] * 57 + [20., 20., 19.50001])["meets60Fps"])
        self.assertFalse(cadence([BUDGET + .00001] * 60)["meets60Fps"])
        # Exactly five slow intervals in 100 are outside p95. The p99 limit is inclusive.
        self.assertTrue(cadence([16.] * 95 + [20.] * 5)["meets60Fps"])
        self.assertFalse(cadence([16.] * 94 + [17.] * 6)["meets60Fps"])
        self.assertFalse(cadence([16.] * 98 + [20.001] * 2)["meets60Fps"])
        for invalid in [[], [0], [-1], [float("inf")], [float("nan")]]:
            with self.assertRaises(ValueError):
                cadence(invalid)

    def test_adjacent_stalls_in_original_order(self):
        separated = cadence([16.] * 997 + [34., 16., 34.])
        self.assertTrue(separated["meets60Fps"])
        adjacent = cadence([16.] * 998 + [34., 34.])
        self.assertEqual(adjacent["consecutiveOver30Budget"], 1)
        self.assertFalse(adjacent["meets60Fps"])
        self.assertEqual(cadence([34., 2 * BUDGET, 34.])["consecutiveOver30Budget"], 0)

    def test_skip_warmup_and_cache_keep_crossing_interval(self):
        rows = [dict(frameId=i, frame=f, kind=k, submittedMs=t, sceneIntervalMs=dt)
                for i, (f, k, t, dt) in enumerate([
                    (0, "rendered", 1, ""), (1, "rendered", 200, 199),
                    (2, "cached", 207, ""), (2, "skipped", "", ""),
                    (2, "rendered", 216, 16), (3, "rendered", 235, 19),
                    (4, "rendered", 255, 20)], 1)]
        self.assertEqual(window(rows, 1, 30), rows[4:6])
        for changes in [dict(frameId=2), dict(frame=1), dict(sceneIntervalMs=9)]:
            with self.assertRaises(ValueError):
                window(rows[:4] + [dict(rows[4], **changes)] + rows[5:], 1, 30)
        with self.assertRaises(ValueError):
            window(rows, 1, 56)


if __name__ == "__main__":
    unittest.main()
