#!/usr/bin/env python3
"""Waterfall startup with the full Contexts service and simulated Runtime grants."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]
MODES = ("startup", "checkpoint-first", "retained-load", "denied-policy")
FIXTURES = ("rf_deployed_startup_test.c", "rf_deployed_startup_adapter.c",
            "rf_deployed_startup_service.c")

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("shared", "system-apps", "driver-sdk", "watch", "output"):
        parser.add_argument("--" + name, required=True, type=Path)
    args = parser.parse_args()
    shared, system, drivers, watch, output = (
        p.resolve() for p in (args.shared, args.system_apps, args.driver_sdk,
                              args.watch, args.output))
    output.mkdir(parents=True, exist_ok=True)
    build = json.loads((shared / "build.json").read_text())
    commands = [cmd for cmd in build["commands"]
                if any(part.endswith("/Apps/waterfall.c") for part in cmd)]
    if build.get("profile") != "resident-only" or len(commands) != 1:
        raise ValueError("Expected one resident Waterfall compile command")
    flags = [part for part in commands[0] if part.startswith("-D")]
    if not {"-DPORTABLE_RF_SHARED_CANVAS", "-DPORTABLE_CONTEXTS_CLIENT",
            "-DPORTABLE_NATIVE_CUSTODY_FENCE"} <= set(flags):
        raise ValueError("Waterfall receipt lacks full Contexts/custody flags")
    # Flatten headers like the product builder. Quoted nested includes must
    # resolve through one SDK, rather than picking a second provider ABI
    # header from the driver's checkout.
    sdk = output / "include"
    sdk.mkdir(exist_ok=True)
    for folder in (drivers, shared / "include"):
        for header in folder.glob("*.h"):
            shutil.copyfile(header, sdk / header.name)
    if "-DPORTABLE_RF_LABELED_CAPTURE" in flags:
        shutil.copytree(shared / "include/rf_identity", sdk / "rf_identity", dirs_exist_ok=True)
    shutil.copytree(shared / "time", output / "time", dirs_exist_ok=True)
    includes = ["-I" + str(path) for path in (
        sdk, ROOT / "Apps",
        system / "lib/NativeApps/include", system / "lib/PortableApps/src",
        watch / "include", shared / "adapter", ROOT / "Apps/shared_sdr",
        system / "Apps", watch / "apps/clock")]
    env = {**os.environ, "ASAN_OPTIONS": "detect_leaks=0:halt_on_error=1",
           "UBSAN_OPTIONS": "halt_on_error=1"}
    rows = []
    sources = [ROOT / "test/native_apps" / name for name in FIXTURES]
    sources.append(ROOT / "Services/contexts/service.c")
    for sanitized in (False, True):
        label = "asan-ubsan" if sanitized else "normal"
        common = [os.environ.get("CC", "cc"), "-std=c11", "-O1", "-g",
                  "-ffunction-sections", "-fdata-sections"]
        if sanitized:
            common += ["-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                       "-fno-omit-frame-pointer", "-no-pie"]
        objects = []
        for index, source in enumerate(sources):
            obj = output / f"{source.stem}-{label}.o"
            selected = flags if index < 2 else ["-DCONTEXTS_RF_ONLY=0"]
            subprocess.run([*common, *includes, *selected, "-c", str(source),
                            "-o", str(obj)], check=True, timeout=120)
            objects.append(str(obj))
        exe = output / ("startup-" + label)
        subprocess.run([*common, *objects, "-Wl,--gc-sections", "-lm", "-o", str(exe)],
                       check=True, timeout=120)
        for mode in MODES:
            run = subprocess.run([str(exe), mode], capture_output=True, text=True,
                                 timeout=15, env=env)
            (output / f"{mode}-{label}.log").write_text(run.stdout + run.stderr)
            rows.append({"mode": mode, "sanitized": sanitized, "returncode": run.returncode})
            print(f"Waterfall full Contexts {label} {mode}: "
                  f"{'PASS' if run.returncode == 0 else 'FAIL'}", flush=True)
            if run.returncode != 0:
                print(run.stdout + run.stderr, flush=True)
    (output / "evidence.json").write_text(json.dumps({
        "runs": rows, "full_contexts_service": True, "hardware_verified": False,
    }, indent=2) + "\n")
    return int(any(row["returncode"] for row in rows))


if __name__ == "__main__":
    raise SystemExit(main())
