"""Offline startup evidence tests. No installed SDK or interactive desktop needed."""
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "benchmarks/Minvex"))
import Startup as runner


def player(root, role, version):
    directory = root / role
    payload = directory / "player"
    (payload / "assets").mkdir(parents=True)
    (payload / "licenses").mkdir()
    for name in ("LICENSE", "NOTICE", "licenses/versions.json", *("assets/" + m for m in runner.MODELS)):
        (payload / name).write_text(name, encoding="utf-8")
    (payload / runner.PLAYER).write_bytes(version.encode())
    runner.write(directory / "sdk.json", dict(format="MinvexSdk", version=version, system="Windows", processor="AMD64",
                 pointerBytes=8, flavor="native", configuration="Release", runtime="MultiThreadedDLL",
                 components=["viewer", "graphics", "assets"], msvcToolset="19.52", compiler="MSVC-19.52.1"))
    files = runner.inventory(payload)
    runner.write(directory / "files.json", files)
    runner.write(directory / "deployment.json", dict(format="MinvexDeployment", version=1, engine="Minvex",
                 prerequisites=runner.PREREQUISITES, fileCount=len(files), totalBytes=sum(f["bytes"] for f in files.values()),
                 files=[dict(path=k.replace("/", "\\"), bytes=f["bytes"]) for k, f in files.items()]))


def sample(directory, model, role, version, tick):
    directory.mkdir(parents=True)
    image = bytearray(54 + 320 * 180 * 4)
    image[:2] = b"BM"
    struct.pack_into("<IIiiHHI", image, 10, 54, 40, 320, -180, 1, 32, 0)
    image[54 + 320 * 4:54 + 320 * 12] = bytes([64]) * (320 * 8)
    (directory / "model.bmp").write_bytes(image)
    meshes, triangles = runner.MODELS[model]
    runner.write(directory / "launch.json", dict(launch=tick, role=role, model=model,
                 previewSha256=runner.sha(directory / "model.bmp")))
    runner.write(directory / "probe.json", dict(format="MinvexStartupProbe", version=1, engineVersion=version,
                 compiler="MSVC-19.52.2", ticksPerSecond=1000, entry=tick + 10, importStart=tick + 11,
                 importEnd=tick + 14, firstCallback=tick + 150, observed=tick + 200, changedPixels=640, meshes=meshes))
    runner.write(directory / "telemetry.json", dict(format="MinvexTelemetry", version=1, live=True, totalRenderedFrames=1,
                 hardware=dict(os="Windows", osVersion="10", architecture="x64", activeGraphicsDevice=True,
                               backend=1, cpu="cpu", gpu="gpu", gpuDeviceId=9),
                 quality=dict(applied=True, basePreset=0, width=1280, height=720, effective=dict(targetFps=0)),
                 metrics=[dict(name=name, section="frame", status="Measured", value=value)
                          for name, value in (("drawCalls", 1), ("triangles", triangles))]))


class StartupEvidenceTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="minvex-startup-")
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        versions = dict(baseline="2.1.0", candidate="2.2.3")
        for role, version in versions.items():
            player(self.root, role, version)
        self.runs = []
        for index, (model, role, name) in enumerate(runner.order(2), start=1):
            directory = self.root / "runs" / name
            sample(directory, model, role, versions[role], 1000 * index)
            self.runs.append(directory)

    def test_compare_same_input_reverses_order_and_never_approves_budgets(self):
        report = runner.summarize(self.root, 2)
        self.assertEqual([role for _, role, _ in runner.order(2)], list(runner.ROLES) * 2 + list(runner.ROLES[::-1]) * 2)
        self.assertEqual(report["status"], "MEASURED")
        self.assertIsNone(report["deploymentBytes"]["budget"])
        for model in runner.MODELS:
            timings = report["timings"][model]
            for metric, ms in (("importMs", 3), ("firstCallbackMs", 150), ("firstVisibleMs", 200)):
                self.assertEqual(timings[metric]["candidate"]["median"], ms)
                self.assertIsNone(timings[metric]["budget"])
        with self.assertRaises(ValueError):
            runner.summarize(self.root, 1)
        with self.assertRaises(ValueError):
            runner.summarize(self.root, 4)

    def test_callback_is_not_visible_and_stale_runs_are_rejected(self):
        path = self.runs[0] / "probe.json"
        data = runner.read(path)
        runner.write(path, dict(data, observed=data["firstCallback"]))
        with self.assertRaisesRegex(ValueError, "clock"):
            runner.summarize(self.root, 2)
        runner.write(path, data)
        path = self.runs[1] / "launch.json"
        runner.write(path, dict(runner.read(path), launch=data["observed"]))
        with self.assertRaisesRegex(ValueError, "clock"):
            runner.summarize(self.root, 2)

    def test_blank_preview_or_no_geometry_cannot_confirm_display(self):
        path = self.runs[0] / "model.bmp"
        bitmap = path.read_bytes()
        path.write_bytes(bitmap[:54] + bytes(len(bitmap) - 54))
        with self.assertRaisesRegex(ValueError, "pixels"):
            runner.check_preview(path, 0)
        path.write_bytes(bitmap)
        path = self.runs[0] / "telemetry.json"
        snapshot = runner.read(path)
        snapshot["metrics"][1]["value"] = 0
        runner.write(path, snapshot)
        with self.assertRaisesRegex(ValueError, "telemetry"):
            runner.summarize(self.root, 2)

    def test_mixed_gpu_or_player_compiler_is_invalid(self):
        path = self.runs[1] / "telemetry.json"
        original = runner.read(path)
        runner.write(path, dict(original, hardware=dict(original["hardware"], gpu="other")))
        with self.assertRaisesRegex(ValueError, "Machine"):
            runner.summarize(self.root, 2)
        runner.write(path, original)
        path = self.runs[1] / "probe.json"
        runner.write(path, dict(runner.read(path), compiler="MSVC-19.52.3"))
        with self.assertRaisesRegex(ValueError, "Machine"):
            runner.summarize(self.root, 2)

    def test_deployment_counts_every_file_and_rejects_different_models(self):
        directory = self.root / "candidate"
        path = directory / "player/assets/MorphRibbon.gltf"
        path.write_bytes(b"x" * path.stat().st_size)
        with self.assertRaisesRegex(ValueError, "deployment"):
            runner.pair(self.root)
        runner.write(directory / "files.json", runner.inventory(directory / "player"))
        with self.assertRaisesRegex(ValueError, "identical models"):
            runner.pair(self.root)
        path = directory / "deployment.json"
        runner.write(path, dict(runner.read(path), totalBytes=5))
        with self.assertRaisesRegex(ValueError, "deployment"):
            runner.pair(self.root)
        (directory / "player/NOTICE").unlink()
        with self.assertRaisesRegex(ValueError, "Missing"):
            runner.pair(self.root)


if __name__ == "__main__":
    unittest.main()
