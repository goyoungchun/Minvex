"""Exercise release checks and GitHub CLI decisions with local archives and a fake remote."""

import hashlib
import io
import json
import sys
import tarfile
import tempfile
import unittest
import zipfile
from contextlib import redirect_stdout
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import Release as release


SHA = "a" * 40
TAG = "v2.2.0-rc.2"
WINDOWS = "Minvex-2.2.0-Windows-AMD64-native-MSVC-19.52-Release"
MACOS = "Minvex-2.2.0-Darwin-arm64-native-AppleClang-Release"


def package(root, windows, tag=TAG, sha=SHA, *, copies=1, **changes):
    base = WINDOWS if windows else MACOS
    folder = root / ("Windows" if windows else "macOS")
    folder.mkdir(parents=True, exist_ok=True)
    path = folder / (base + (".zip" if windows else ".tar.gz"))
    info = dict(format="MinvexSdk", version="2.2.0", flavor="native", configuration="Release",
                system="Windows" if windows else "Darwin", processor="AMD64" if windows else "arm64",
                release={"commit": sha, "tag": tag}, msvcToolset="19.52" if windows else "",
                macosDeploymentTarget="" if windows else "14.0",
                components=["graphics", "plugins", "project_profile", "signals", "rules",
                            "data_binding", "behavior", "robotics", "vehicle"])
    info.update(changes)
    data = json.dumps(info).encode()
    names = [f"{base if i == 0 else 'extra'}/{release.MANIFEST}" for i in range(copies)]
    if windows:
        with zipfile.ZipFile(path, "w") as output:
            for name in names:
                output.writestr(name, data)
    else:
        with tarfile.open(path, "w:gz") as output:
            for name in names:
                entry = tarfile.TarInfo(name)
                entry.size = len(data)
                output.addfile(entry, io.BytesIO(data))
    checksum(path)
    return path


def checksum(path):
    sidecar = path.with_name(path.name + ".sha256")
    digest = hashlib.sha256(path.read_bytes()).hexdigest()
    sidecar.write_bytes(f"{digest}  {path.name}\n".encode())
    return digest


class ReleaseTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name) / "release assets"
        self.notes = Path(temp.name) / "notes.txt"
        self.win = package(self.root, True)
        self.mac = package(self.root, False)
        self.args = ["--assets", str(self.root), "--tag", TAG, "--sha", SHA, "--notes", str(self.notes),
                     "--windows-sha256", checksum(self.win), "--macos-sha256", checksum(self.mac)]
        self.capture = io.StringIO()
        self.enterContext(redirect_stdout(self.capture))
        self.gh = self.enterContext(patch.object(release, "gh"))
        self.git = self.enterContext(patch.object(release.subprocess, "check_output"))

    def rejected(self, message):
        with self.assertRaisesRegex(ValueError, message):
            release.main(self.args + ["--mode", "publish"])
        self.git.assert_not_called()
        self.gh.assert_not_called()
        self.assertFalse(self.notes.exists())

    def test_offline_default(self):
        release.main(self.args)
        self.assertIn(TAG + " (Release Candidate)", self.notes.read_text(encoding="utf-8"))
        self.assertIn("minvex::data_binding", self.capture.getvalue())
        self.git.assert_not_called()
        self.gh.assert_not_called()

    def test_missing_archive_or_checksum(self):
        for item in (self.win, self.mac, *self.root.rglob("*.sha256")):
            content = item.read_bytes()
            item.unlink()
            self.rejected("exactly two")
            item.write_bytes(content)

    def test_duplicate_package_in_separate_downloads(self):
        self.mac.unlink()
        self.mac.with_name(self.mac.name + ".sha256").unlink()
        package(self.root / "another job", True)
        self.rejected("Expected one")

    def test_sidecar_must_be_adjacent_and_name_the_archive_once(self):
        path = self.win.with_name(self.win.name + ".sha256")
        original = path.read_bytes()
        for wrong in (original.replace(self.win.name.encode(), b"../other.zip"), original * 2,
                      b"0" * 64 + original[64:]):
            path.write_bytes(wrong)
            self.rejected("Incorrect SHA-256")
        path.rename(self.root / path.name)
        self.rejected("Missing checksum")

    def test_corruption_including_replaced_sidecar(self):
        for item in (self.win, self.mac):
            original = item.read_bytes()
            item.write_bytes(original + b"changed")
            self.rejected("differs from the build")
            checksum(item)
            self.rejected("differs from the build")
            item.write_bytes(original)
            checksum(item)

    def test_manifest_checks_even_with_matching_digests(self):
        for win in (True, False):
            for change, error in [
                (dict(sha="b"*40), "incorrect release"), (dict(tag="v2.2.0"), "incorrect release"),
                (dict(version="2.0.0"), "incorrect version"), (dict(processor="x86"), "incorrect processor"),
                (dict(configuration="Debug"), "incorrect configuration"), (dict(flavor="cpu"), "incorrect flavor"),
                (dict(components=[]), "Missing release components"), (dict(copies=0), "manifest"),
                (dict(copies=2), "manifest"),
            ]:
                with self.subTest(windows=win, change=change):
                    path = package(self.root, win, **change)
                    self.args[-3 if win else -1] = checksum(path)
                    self.rejected(error)
            path = package(self.root, win)
            self.args[-3 if win else -1] = checksum(path)

    def test_input_and_archive_name_mismatch(self):
        for tag in ("v2.2.0-rc.", "v2.2.0-beta.1", "v2.0.0", "v2.2.0\n"):
            self.args[3] = tag
            self.rejected("tag|Tag")
        self.args[3] = TAG
        self.args[5] = SHA[:8]
        self.rejected("Invalid release")
        self.args[5] = SHA
        other = self.win.rename(self.win.with_name(self.win.name.replace("2.2.0", "2.0.0")))
        self.win.with_name(self.win.name + ".sha256").rename(other.with_name(other.name + ".sha256"))
        self.rejected("filename")

    def test_offline_existing_release_verification_only_reads(self):
        self.gh.return_value = json.dumps(dict(tagName=TAG, isDraft=False, isPrerelease=True))
        release.main(self.args + ["--mode", "verify"])
        self.gh.assert_called_once_with("release", "view", TAG, "--json", "tagName,isDraft,isPrerelease")
        self.git.assert_not_called()

    def test_publication_operations(self):
        for tag in ("v2.2.0", TAG):
            for draft in (False, True):
                with self.subTest(tag=tag, draft=draft):
                    self.args[3] = tag
                    self.args[-3] = checksum(package(self.root, True, tag))
                    self.args[-1] = checksum(package(self.root, False, tag))
                    existing = dict(tag_name=tag, draft=True, author={"login": "owner"}, assets=[])
                    rc = tag == TAG
                    self.git.side_effect = [SHA, "owner" if draft else ""]
                    self.gh.reset_mock()
                    self.gh.side_effect = [json.dumps([[], [existing] if draft else []]),
                                           *([SHA, ""] * (2 if draft else 1)),
                                           json.dumps(dict(tagName=tag, isDraft=False, isPrerelease=rc))]
                    release.main(self.args + ["--mode", "publish"])
                    operations = [call.args for call in self.gh.call_args_list if call.args[0] == "release"]
                    self.assertEqual([op[1] for op in operations],
                                     ["upload", "edit", "view"] if draft else ["create", "view"])
                    self.assertTrue(all(str(p) in operations[0] for p in self.root.rglob("*") if p.is_file()))
                    op = operations[-2]
                    self.assertIn("--verify-tag", op)
                    self.assertIn("--prerelease=" + str(rc).lower(), op)
                    self.assertEqual("--latest=false" in op, rc)
                    self.assertEqual("--draft=false" in op, draft)
                    self.assertEqual(op[op.index("--notes-file")+1], str(self.notes))
                    self.assertEqual("Release Candidate" in self.notes.read_text(encoding="utf-8"), rc)

    def test_no_writes_on_unknown_or_protected_state(self):
        draft = dict(tag_name=TAG, draft=True, author={"login": "owner"}, assets=[])
        for items, author, error in [
            ([dict(draft, draft=False)], "", "published"), ([draft, draft], "", "Ambiguous"),
            ([draft], "someone-else", "author"), ([], "owner", "Expected a draft"),
            ([dict(draft, assets=[{"name": "stale.zip"}])], "", "Unexpected asset"),
        ]:
            self.git.side_effect = [SHA, author]
            self.gh.reset_mock()
            self.gh.return_value = json.dumps([items])
            with self.assertRaisesRegex(ValueError, error):
                release.main(self.args + ["--mode", "publish"])
            self.gh.assert_called_once()
            self.assertEqual(self.gh.call_args.args[0], "api")

    def test_moved_tag_and_api_failure_stop_before_writes(self):
        self.git.side_effect = ["b"*40]
        with self.assertRaisesRegex(ValueError, "tag moved"):
            release.main(self.args + ["--mode", "publish"])
        self.gh.assert_not_called()
        self.git.side_effect = [SHA, "", SHA, ""]
        self.gh.side_effect = [RuntimeError("API error"), "[[]]", "b"*40]
        with self.assertRaisesRegex(RuntimeError, "API error"):
            release.main(self.args + ["--mode", "publish"])
        with self.assertRaisesRegex(ValueError, "Remote release tag"):
            release.main(self.args + ["--mode", "publish"])
        self.assertTrue(all(call.args[0] == "api" for call in self.gh.call_args_list))


if __name__ == "__main__":
    unittest.main()
