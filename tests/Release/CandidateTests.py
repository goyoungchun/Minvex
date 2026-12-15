"""Offline regression tests for the native SDK matrix."""

import json
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import CheckCandidate as check


SHA = "b" * 40
TAG = "v2.2.1-rc.1"


def suite(names, extra=""):
    tests = "".join(f'<testcase name="{n}" status="run"/>' for n in names)
    return f'<testsuite tests="{len(names)+bool(extra)}" skipped="{int(bool(extra))}">{tests}{extra}</testsuite>'


class CandidateTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        for os, (system, arch) in check.PLATFORMS.items():
            for config, plugins in check.VARIANTS:
                folder = self.root / f"Minvex-evidence-{os}-{config}-{plugins}"
                folder.mkdir()
                enabled = plugins == "ON"
                info = dict(system=system, processor=arch, configuration=config, flavor="native", pointerBytes=8,
                            version="2.2.1", compiler="test", macosDeploymentTarget="14.0",
                            release=dict(commit=SHA, tag=TAG), components=["plugins"] if enabled else [],
                            pluginCatalog={} if enabled else None)
                (folder/"sdk-manifest.json").write_text(json.dumps(info))
                (folder/"contracts.xml").write_text(suite(check.CONTRACTS | check.PLUGIN_CONTRACTS))
                if enabled:
                    (folder/"plugins.xml").write_text(suite({"plugins.minvex_sdk_replay"}))
                if config == "Release":
                    (folder/"archive.sha256").write_text("c"*64 + "  sample.zip\n")
        self.job = self.root/"Minvex-evidence-macOS-Release-ON"

    def test_complete_matrix(self):
        rows, digests = check.collect(self.root, TAG, SHA)
        self.assertEqual(len(rows), 6)
        self.assertEqual(set(digests), {"Windows", "macOS"})

    def test_wrong_revision_platform_or_variant(self):
        path = self.job/"sdk-manifest.json"
        info = json.loads(path.read_text())
        for key, wrong in [("release", dict(commit="a"*40, tag=TAG)), ("version", "2.0.0"),
                           ("processor", "AMD64"), ("configuration", "Debug"), ("components", []),
                           ("macosDeploymentTarget", "15.0")]:
            with self.subTest(key=key), self.assertRaises(ValueError):
                path.write_text(json.dumps({**info, key: wrong}))
                check.collect(self.root, TAG, SHA)

    def test_wrong_job_set(self):
        self.job.rename(self.root/"duplicate")
        with self.assertRaisesRegex(ValueError, "six distinct"):
            check.collect(self.root, TAG, SHA)

    def test_missing_or_failed_consumer(self):
        for data in (suite(set()), suite({"plugins.minvex_sdk_replay"}).replace('status="run"', 'status="fail"'),
                     suite(["plugins.minvex_sdk_replay"]*2)):
            (self.job/"plugins.xml").write_text(data)
            with self.assertRaises(ValueError):
                check.collect(self.root, TAG, SHA)

    def test_only_no_audio_device_can_skip(self):
        path = self.job/"contracts.xml"
        case = '<testcase name="plugins.device"><skipped/><system-out>No 48000 Hz output device</system-out></testcase>'
        path.write_text(suite(check.CONTRACTS | check.PLUGIN_CONTRACTS, case))
        rows, _ = check.collect(self.root, TAG, SHA)
        self.assertTrue(any("plugins.device" in row["contracts"]["skipped"] for row in rows))
        path.write_text(suite(check.CONTRACTS | check.PLUGIN_CONTRACTS, case.replace("No 48000 Hz output device", "")))
        with self.assertRaises(ValueError):
            check.collect(self.root, TAG, SHA)


if __name__ == "__main__":
    unittest.main()
