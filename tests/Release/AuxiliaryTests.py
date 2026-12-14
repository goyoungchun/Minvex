"""Auxiliary reporting must distinguish absence, failure and a verified run."""
from contextlib import redirect_stdout
import io
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import RunAuxiliary as auxiliary


class AuxiliaryTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.report = self.root / "checks.json"

    def invoke(self, *args):
        with redirect_stdout(io.StringIO()):
            status = auxiliary.main(["--report", str(self.report), *map(str, args)])
        data = json.loads(self.report.read_text(encoding="utf-8"))
        self.assertEqual(data["nativeSdk"], "not assessed")
        return status, data

    def test_absent_builds_have_reasons_and_strict_rejects_skips(self):
        with patch.object(auxiliary.shutil, "which", return_value=None):
            status, data = self.invoke()
            self.assertEqual(status, 0)
            self.assertEqual(data["counts"], {"passed": 0, "failed": 0, "skipped": 8})
            self.assertTrue(all(result["reason"] for result in data["checks"].values()))
            self.assertEqual(self.invoke("--only", "node", "--strict")[0], 1)

    def test_missing_declared_consumer_is_a_failure(self):
        status, data = self.invoke("--only", "ifc", "--consumers", self.root)
        self.assertEqual(status, 1)
        self.assertIn("minvex_sdk_exchange", data["checks"]["ifc"]["reason"])

    def test_missing_module_isolated_from_other_formats(self):
        exe = "minvex_sdk_exchange" + (".exe" if os.name == "nt" else "")
        (self.root / exe).touch()
        outputs = [auxiliary.Unavailable("ifcopenshell missing"), RuntimeError("bad STEP model"),
                   json.dumps({"format": "iges", "cppLoad": True, "recovered": True})]
        with patch.object(auxiliary, "run", side_effect=outputs):
            status, data = self.invoke("--only", "ifc", "step", "iges", "--consumers", self.root)
        self.assertEqual(status, 1)
        self.assertEqual(data["counts"], {"passed": 1, "failed": 1, "skipped": 1})
        self.assertEqual(data["checks"]["ifc"]["reason"], "ifcopenshell missing")
        self.assertEqual(data["checks"]["step"]["reason"], "bad STEP model")
        self.assertEqual(data["checks"]["iges"]["status"], "passed")

    def test_incorrect_web_variant_and_missing_recovery_fail(self):
        for file in ("minvex.js", "minvex-native.js", "minvex-native.wasm"):
            (self.root / file).touch()
        for plugins, restored in [(True, True), (False, False), (False, True)]:
            result = json.dumps(dict(browser="chromium", plugins=plugins, contextRestored=restored,
                                     fileInput=True, disposed=True, pixelChecks=True))
            with patch.object(auxiliary.shutil, "which", return_value="node"), \
                    patch.object(auxiliary, "run", side_effect=["24.0", result]):
                status, data = self.invoke("--only", "web-off", "--web-off", self.root)
            self.assertEqual(status, int(plugins or not restored))
            self.assertEqual(data["counts"]["skipped"], 0)

    def test_skip_code_is_opt_in(self):
        command = [sys.executable, "-c", "print('dependency missing'); raise SystemExit(77)"]
        with self.assertRaisesRegex(auxiliary.Unavailable, "dependency missing"):
            auxiliary.run(*command, allow_skip=True)
        with self.assertRaisesRegex(RuntimeError, "exit 77"):
            auxiliary.run(*command)


if __name__ == "__main__":
    unittest.main()
