"""Check both native SDKs and prepare a Minvex release. The default mode is offline."""

import argparse
import hashlib
import json
import re
import subprocess
import tarfile
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = "share/minvex/sdk-manifest.json"
MAX_MANIFEST = 1024 * 1024


def require(condition, message):
    if not condition:
        raise ValueError(message)


def unique_keys(pairs):
    result = {}
    for key, value in pairs:
        require(key not in result, f"Duplicate JSON key: {key}")
        result[key] = value
    return result


def manifest(archive, base):
    # Inspect the packaged bytes, never a sibling manifest or an extracted tree.
    expected = f"{base}/{MANIFEST}"
    if archive.suffix == ".zip":
        with zipfile.ZipFile(archive) as package:
            entries = [e for e in package.infolist() if e.filename.endswith("/" + MANIFEST)]
            require(len(entries) == 1 and entries[0].filename == expected and
                    entries[0].file_size <= MAX_MANIFEST, f"Invalid SDK manifest in {archive}")
            data = package.read(entries[0])
    else:
        data = None
        with tarfile.open(archive, "r|gz") as package:
            for entry in package:
                if entry.name.endswith("/" + MANIFEST):
                    require(data is None and entry.name == expected and entry.isfile() and
                            entry.size <= MAX_MANIFEST, f"Invalid SDK manifest in {archive}")
                    data = package.extractfile(entry).read()
        require(data is not None, f"Missing SDK manifest in {archive}")
    return json.loads(data, object_pairs_hook=unique_keys)


def verify_package(archive, tag, sha, version, build_digest):
    windows = archive.suffix == ".zip"
    extension = ".zip" if windows else ".tar.gz"
    base = archive.name.removesuffix(extension)
    platform = r"Windows-AMD64-native-MSVC-(19\.[0-9]+)" if windows else "Darwin-arm64-native-AppleClang"
    match = re.fullmatch(rf"Minvex-{re.escape(version)}-{platform}-Release", base)
    require(match, f"Incorrect release filename: {archive.name}")
    sidecar = archive.with_name(archive.name + ".sha256")
    with archive.open("rb") as stream:
        digest = hashlib.file_digest(stream, "sha256").hexdigest()
    require(digest == build_digest, f"SHA-256 differs from the build output: {archive.name}")
    require(sidecar.stat().st_size < 512 and sidecar.read_bytes() in
            [(digest + "  " + archive.name + ending).encode() for ending in ("\n", "\r\n", "")],
            f"Incorrect SHA-256 or filename: {sidecar}")
    info = manifest(archive, base)
    expected = {
        "format": "MinvexSdk", "version": version, "flavor": "native", "configuration": "Release",
        "system": "Windows" if windows else "Darwin", "processor": "AMD64" if windows else "arm64",
        "release": {"commit": sha, "tag": tag},
    }
    if windows:
        expected["msvcToolset"] = match[1]
    else:
        expected["macosDeploymentTarget"] = "14.0"
    for key, value in expected.items():
        require(info.get(key) == value, f"{archive.name}: incorrect {key}, expected {value}")
    required = {"graphics", "plugins", "project_profile", "signals", "rules",
                "data_binding", "behavior", "robotics", "vehicle"}
    require(required.issubset(info.get("components", [])), f"Missing release components in {archive.name}")
    print(f"Verified {archive.name} SHA-256 {digest}")


def verify_assets(root, tag, sha, windows_digest, macos_digest):
    match = re.fullmatch(r"v([0-9]+\.[0-9]+\.[0-9]+)(-rc\.[0-9]+)?", tag)
    require(match and re.fullmatch("[0-9a-f]{40}", sha), "Invalid release tag or commit")
    version = match[1]
    project = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
    require(f"project(Minvex VERSION {version} " in project, "Tag differs from the source version")
    files = sorted(p for p in root.rglob("*") if not p.is_dir())
    require(len(files) == 4 and all(p.is_file() and not p.is_symlink() for p in files),
            "Expected exactly two native SDK archives and their two checksums")
    for suffix, digest in ((".zip", windows_digest), (".tar.gz", macos_digest)):
        archives = [p for p in files if p.name.endswith(suffix)]
        require(len(archives) == 1, f"Expected one {suffix} archive")
        archive = archives[0]
        require(archive.with_name(archive.name + ".sha256") in files, f"Missing checksum for {archive.name}")
        verify_package(archive, tag, sha, version, digest)
    return files


def write_notes(tag, path):
    text = (ROOT / "tools/ReleaseNotes.txt").read_text(encoding="utf-8")
    title = f"Minvex {tag}"
    if "-rc." in tag:
        title += " (Release Candidate)"
    path.write_text(title + "\n\n" + text, encoding="utf-8")
    return title


def commands(tag, title, notes, assets, existing, draft_author=""):
    """Return the operations only after checking the complete remote state."""
    rc = "-rc." in tag
    flags = ["--verify-tag", "--title", title, "--notes-file", str(notes),
             "--prerelease=" + str(rc).lower()]
    if rc:
        flags.append("--latest=false")
    paths = [str(p) for p in assets]
    if existing is None:
        require(not draft_author, f"Expected a draft by {draft_author}")
        return [["release", "create", tag, *paths, *flags]]
    require(existing["tag_name"] == tag and existing["draft"] is True,
            "A published release cannot be modified")
    require(not draft_author or existing["author"]["login"] == draft_author, "Unexpected draft author")
    names = {p.name for p in assets}
    require(all(item["name"] in names for item in existing["assets"]), "Unexpected asset on the draft")
    return [["release", "upload", tag, *paths, "--clobber"],
            ["release", "edit", tag, "--draft=false", *flags]]


def gh(*args):
    return subprocess.check_output(["gh", *args], text=True).strip()


def publish(tag, sha, title, notes, assets):
    ref = f"refs/tags/{tag}"
    commit = subprocess.check_output(["git", "rev-parse", ref + "^{commit}"], text=True).strip()
    require(commit == sha, "The release tag moved after SDK verification")
    author = subprocess.check_output(
        ["git", "for-each-ref", "--format=%(contents:trailers:key=Release-Draft-Author,valueonly)", ref],
        text=True).strip()
    # A failed request must never be mistaken for a missing release.
    pages = json.loads(gh("api", "--paginate", "--slurp", "repos/{owner}/{repo}/releases?per_page=100"))
    matching = [item for page in pages for item in page if item["tag_name"] == tag]
    require(len(matching) <= 1, "Ambiguous release state")
    for args in commands(tag, title, notes, assets, matching[0] if matching else None, author):
        require(gh("api", "repos/{owner}/{repo}/commits/" + tag, "--jq", ".sha") == sha,
                "Remote release tag no longer points to this candidate")
        gh(*args)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tag", required=True)
    parser.add_argument("--sha", required=True)
    parser.add_argument("--windows-sha256", required=True)
    parser.add_argument("--macos-sha256", required=True)
    parser.add_argument("--assets", type=Path, required=True)
    parser.add_argument("--notes", type=Path, default=Path("release-notes.txt"))
    parser.add_argument("--mode", choices=["rehearse", "verify", "publish"], default="rehearse")
    args = parser.parse_args(argv)
    assets = verify_assets(args.assets, args.tag, args.sha, args.windows_sha256, args.macos_sha256)
    title = write_notes(args.tag, args.notes)
    print(f"{title} at {args.sha} ({args.mode})")
    if args.mode == "rehearse":
        print(args.notes.read_text(encoding="utf-8"))
        return
    if args.mode == "publish":
        publish(args.tag, args.sha, title, args.notes, assets)
    state = json.loads(gh("release", "view", args.tag, "--json", "tagName,isDraft,isPrerelease"))
    require(state == {"tagName": args.tag, "isDraft": False, "isPrerelease": "-rc." in args.tag},
            "Release is missing or has the wrong publication status")


if __name__ == "__main__":
    main()
