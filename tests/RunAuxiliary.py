"""Run auxiliary host checks independently of native SDK release approval."""
import argparse
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
CASES = ("python-graphics", "python-cpu", "web-on", "web-off", "node", "ifc", "step", "iges")


class Unavailable(Exception):
    """Only absent optional prerequisites may skip a check."""


def run(*command, env=None, timeout=120, allow_skip=False):
    result = subprocess.run(command, cwd=ROOT, env=env, capture_output=True, text=True,
                            encoding="utf-8", errors="replace", timeout=timeout)
    if allow_skip and result.returncode == 77:
        raise Unavailable(result.stdout.strip() or "Optional dependency unavailable")
    if result.returncode:
        detail = (result.stdout + result.stderr).strip()[-2000:]
        raise RuntimeError(f"exit {result.returncode}: {detail}")
    return result.stdout.strip()


def consumer(args, name):
    if not args.consumers:
        raise Unavailable(f"Supply --consumers with {name}")
    path = args.consumers.resolve() / (name + (".exe" if os.name == "nt" else ""))
    if not path.is_file():
        raise FileNotFoundError(path)
    return path


def check(case, args):
    if case.startswith("python-"):
        module = getattr(args, case.replace("-", "_"))
        if not module:
            raise Unavailable(f"Supply --{case} with a module directory or 'installed'")
        if sys.implementation.name != "cpython" or sys.version_info[:2] != (3, 12):
            raise Unavailable(f"Requires CPython 3.12, running {sys.version}")
        graphics = case == "python-graphics"
        binding = [sys.executable, "-B", "python/tests/test_binding.py", "--fixtures", "examples/assets"]
        if module != "installed":
            directory = Path(module).resolve()
            if not directory.is_dir():
                raise FileNotFoundError(directory)
            binding.extend(["--module-dir", directory])
        run(*binding, "--expect-graphics", "on" if graphics else "off", "--expect-plugins", "on")
        if graphics and args.desktop:
            run(*binding, "--native", "all")
        return {"cpython": platform.python_version(), "graphics": graphics, "plugins": True,
                "nativeLoop": graphics and args.desktop, "input": "models, rack behavior, error recovery"}

    if case in ("ifc", "step", "iges"):
        exe = consumer(args, "minvex_sdk_exchange")
        with tempfile.TemporaryDirectory(prefix="minvex-exchange-") as tmp:
            result = run(args.exchange_python.absolute(), "-B", "tests/Plugins/ExchangeFixtures.py",
                         "tools/MinvexExchange.py", tmp, exe, "--format", case, timeout=150, allow_skip=True)
        details = json.loads(result.splitlines()[-1])
        if details["format"] != case or not (details["recovered"] and details["cppLoad"]):
            raise RuntimeError("Incomplete conversion check")
        return details

    node = shutil.which("node")
    if not node:
        raise Unavailable("Node.js is not installed")
    version = run(node, "-p", "process.versions.node")
    if case == "node":
        if int(version.split(".")[0]) < 24:
            raise Unavailable(f"Requires Node.js 24 or later, found {version}")
        result = run(node, "tests/Plugins/LiveDataTests.mjs", consumer(args, "minvex_sdk_replay"),
                     "examples/SdkConsumer", timeout=30)
        protocols = ["http", "ws", "mqtt"]
        if not all(f"{p} reconnect and C++ binding passed" in result.splitlines() for p in protocols):
            raise RuntimeError("Incomplete local transport check")
        return {"node": version, "reconnected": protocols, "cppReplay": True}

    mode = case.split("-")[1]
    directory = getattr(args, "web_" + mode)
    if not directory:
        raise Unavailable(f"Supply --{case} with a WebGL2 build directory")
    for file in ("minvex.js", "minvex-native.js", "minvex-native.wasm"):
        if not (directory / file).is_file():
            raise FileNotFoundError(directory / file)
    env = dict(os.environ, MINVEX_WEB_DIR=str(directory.resolve()), MINVEX_EXPECT_PLUGINS=mode,
               MINVEX_BROWSERS=args.browser, MINVEX_TEST_WEB_SCENE="0")
    result = run(node, "web/tests/browser.mjs", env=env, allow_skip=True)
    details = json.loads(result.splitlines()[-1])
    if (details["browser"] != args.browser or details["plugins"] is not (mode == "on")
            or not all(details[key] for key in ("fileInput", "pixelChecks", "contextRestored", "disposed"))):
        raise RuntimeError("Incomplete WebGL2 input, rendering or recovery check")
    return dict(details, node=version)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--report", required=True, type=Path)
    parser.add_argument("--only", nargs="+", choices=CASES, default=CASES)
    parser.add_argument("--strict", action="store_true", help="Also fail if a selected check was skipped")
    parser.add_argument("--python-graphics", help="Directory containing _native or 'installed' for a wheel")
    parser.add_argument("--python-cpu", help="Directory containing _native or 'installed' for a wheel")
    parser.add_argument("--desktop", action="store_true", help="Also exercise the Python graphics window loop")
    parser.add_argument("--web-on", type=Path)
    parser.add_argument("--web-off", type=Path)
    parser.add_argument("--browser", choices=("edge", "chrome", "chromium", "firefox"), default="chromium")
    parser.add_argument("--consumers", type=Path, help="Build directory with minvex_sdk_replay and minvex_sdk_exchange")
    parser.add_argument("--exchange-python", type=Path, default=Path(sys.executable))
    args = parser.parse_args(argv)
    checks = {}
    for case in dict.fromkeys(args.only):
        try:
            checks[case] = {"status": "passed", "details": check(case, args)}
        except Unavailable as exc:
            checks[case] = {"status": "skipped", "reason": str(exc)}
        except (OSError, subprocess.TimeoutExpired, RuntimeError, ValueError, IndexError, KeyError, TypeError) as exc:
            checks[case] = {"status": "failed", "reason": str(exc)}
        print(case, checks[case]["status"], checks[case].get("reason", ""), flush=True)
    counts = {s: sum(item["status"] == s for item in checks.values()) for s in ("passed", "failed", "skipped")}
    report = {"format": "MinvexAuxiliaryChecks", "version": 1, "nativeSdk": "not assessed",
              "system": platform.system(), "machine": platform.machine(), "checks": checks, "counts": counts}
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    return int(bool(counts["failed"] or (args.strict and counts["skipped"])))


if __name__ == "__main__":
    sys.exit(main())
