#!/usr/bin/env python3
"""Run bounded cleanup-function regressions; not the historical 112-case suite."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]


def extract_cleanup(source):
    """Use the production functions verbatim; fail closed if their layout changes."""
    active = re.findall(r"^static bool active\(void\)\{[^\n]*\}", source, re.M)
    suspend = re.findall(r"^bool portable_radio_suspend\(void\)\{\n.*?^\}", source, re.M | re.S)
    if len(active) != 1 or len(suspend) != 1:
        raise ValueError("expected exactly one active() and portable_radio_suspend() definition")
    return active[0] + "\n" + suspend[0] + "\n"


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--cc", default="cc", help="C11 compiler executable (default: cc)")
    parser.add_argument("--app-source", type=Path, default=ROOT / "Apps/ble_scanner.c")
    parser.add_argument("--check-only", action="store_true",
                        help="validate arguments and source/fixture availability without compiling")
    args = parser.parse_args(argv)
    try:
        if not args.check_only:
            args.output.resolve().mkdir(parents=True, exist_ok=True)
            (args.output.resolve() / "results.json").unlink(missing_ok=True)
        functions = extract_cleanup(args.app_source.read_text())
        fixture = (ROOT / "test/native_apps/ble_cleanup_function_test.c").read_text()
        if fixture.count("/* PRODUCTION_CLEANUP */") != 1:
            raise ValueError("cleanup fixture must contain one production insertion marker")
        if args.check_only:
            print("Cleanup entry point, arguments and sources: OK (no C tests run)")
            return 0
        compiler = shutil.which(args.cc)
        if not compiler:
            raise ValueError("C11 compiler unavailable: " + args.cc)
        out = args.output.resolve()
        out.mkdir(parents=True, exist_ok=True)
        source = out / "cleanup-function.c"
        source.write_text(fixture.replace("/* PRODUCTION_CLEANUP */", functions))
        exe = out / "cleanup-function"
        subprocess.run([compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
                        str(source), "-o", str(exe)], check=True, timeout=60)
        completed = subprocess.run([str(exe)], capture_output=True, text=True, timeout=10)
        (out / "run.log").write_text(completed.stdout + completed.stderr)
        print(completed.stdout, end="")
        print(completed.stderr, end="", file=sys.stderr)
        completed.check_returncode()
        (out / "results.json").write_text(json.dumps({
            "scope": "cleanup function with host doubles",
            "cases_passed": 11,
            "app_source_sha256": hashlib.sha256(args.app_source.read_bytes()).hexdigest(),
            "fixture_sha256": hashlib.sha256(fixture.encode()).hexdigest(),
            "full_app_qualification": False,
            "physical_qualification": False,
        }, indent=2) + "\n")
        return 0
    except (OSError, ValueError, subprocess.SubprocessError) as exc:
        print("Cleanup regression failed: " + str(exc), file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
