#!/usr/bin/env python3
"""Check current Waterfall originals, resident UI ownership and Runtime loading.

This calls the unchanged System cohort gate and selected production Runtime
ELF validator. It does not assemble a product or execute target instructions.
"""
import argparse
import json
import os
import subprocess
import sys
from pathlib import Path

from build_resident_sdr import PINS, ROOT, head, sha

COHORT_SYSTEM = "aa9b0db30c4c265e480f62b7b193fb2ffe8f10c4"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("shared", "runtime", "canvas-system", "cohort-system", "output"):
        parser.add_argument("--"+name, type=Path, required=True)
    parser.add_argument("--allow-dirty", action="store_true", help="Development only; recorded in the receipt")
    args = parser.parse_args()
    for name in ("shared", "runtime", "canvas_system", "cohort_system", "output"):
        setattr(args, name, getattr(args, name).resolve())
    for name, expected in (("runtime", PINS["runtime"]), ("canvas_system", PINS["canvas_system"]),
                           ("cohort_system", COHORT_SYSTEM)):
        if head(getattr(args, name))[0] != expected:
            raise ValueError("Exact source differs: "+name)
    source, dirty = head(ROOT, args.allow_dirty)
    build = json.loads((args.shared/"build.json").read_text())
    if build.get("profile") != "resident-only" or build["source_pins"] != PINS:
        raise ValueError("Current resident target build required")
    if not args.allow_dirty and (build["source_dirty"] or build["source"] != source):
        raise ValueError("Target must match the clean current source")
    for name, digest in build["dependencies"].items():
        if sha(name) != digest:
            raise ValueError("Native dependency changed: "+name)
    compact, original = args.shared/"waterfall.elf", args.shared/"waterfall.full.elf"
    if sha(compact) != build["sha256"] or sha(original) != build["original"]["sha256"]:
        raise ValueError("Target or original changed")

    args.output.mkdir(parents=True, exist_ok=False)
    sys.path.insert(0, str(args.cohort_system/"scripts"))
    from check_resident_ui_cohort import elf_file, quick_ownership, resident_descriptor
    from compact_current_elf import evidence

    compact_bytes, original_bytes = compact.read_bytes(), original.read_bytes()
    role = resident_descriptor(elf_file(compact_bytes, "Waterfall"), "Waterfall")
    if role != 2 or evidence(compact_bytes) != evidence(original_bytes):
        raise ValueError("Foreground role or original equivalence differs")
    ownership = quick_ownership(compact_bytes, role, "Waterfall", {sha(compact): original_bytes})
    record = {"schema": 1, "scope": __doc__, "source": source, "source_dirty": dirty,
              "build": str(args.shared/"build.json"), "build_source": build["source"],
              "build_source_dirty": build["source_dirty"], "runtime": PINS["runtime"],
              "canvas_system": PINS["canvas_system"], "cohort_system": COHORT_SYSTEM,
              "sha256": sha(compact), "original_sha256": sha(original),
              "resident_role": role, "original_equivalence": True, "quick_ownership": ownership,
              "checker_inputs": {}, "commands": [], "admissions": [],
              "target_execution": False, "hardware_tested": False,
              "product_selection_qualified": False, "status": "running"}
    inputs = [args.cohort_system/"scripts"/name for name in
              ("check_resident_ui_cohort.py", "compact_current_elf.py", "compose_shared_app_cohort.py")]
    inputs += [ROOT/"Apps/shared_sdr/shared_sdr_elf_admission.cpp",
               args.runtime/"lib/elf_loader/src/esp_elf_validate.c",
               args.canvas_system/"test/files_products/native/cohort_elf_admission.h"]
    record["checker_inputs"] = {str(path): sha(path) for path in inputs}
    receipt = args.output/"receipt.json"

    def save():
        receipt.write_text(json.dumps(record, indent=2)+"\n")

    def run(command, log):
        command = list(map(str, command))
        result = subprocess.run(command, capture_output=True, text=True,
            env={**os.environ, "ASAN_OPTIONS": "detect_leaks=0:halt_on_error=1",
                 "UBSAN_OPTIONS": "halt_on_error=1"})
        log.write_text(result.stdout+result.stderr)
        record["commands"].append({"argv": command, "log": str(log), "log_sha256": sha(log),
                                    "returncode": result.returncode})
        save()
        if result.returncode:
            raise ValueError("Command failed: "+str(log))
        return result.stdout

    save()
    fixtures = args.canvas_system/"test/files_products/native"
    inc = ["-I"+str(args.runtime/name) for name in
           ("src", "sdk/app", "sdk/driver", "sdk/hardware", "lib/ArduinoJson/src",
            "lib/elf_loader/include", "test/native_bank_stubs")]
    for mode in ("normal", "sanitized"):
        out = args.output/mode
        out.mkdir()
        san = ["-fsanitize=address,undefined", "-fno-sanitize-recover=all",
               "-fno-omit-frame-pointer", "-no-pie"] if mode == "sanitized" else []
        validator, executable = out/"validator.o", out/"elf-admission"
        run(["cc", "-std=c11", *san, *inc, "-c",
             args.runtime/"lib/elf_loader/src/esp_elf_validate.c", "-o", validator], out/"validator.log")
        run(["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-Wno-misleading-indentation",
             "-Wno-unused-function", *san, *inc, "-I"+str(fixtures),
             ROOT/"Apps/shared_sdr/shared_sdr_elf_admission.cpp", validator, "-o", executable], out/"compile.log")
        for name, path in (("compact", compact), ("original", original)):
            stdout = run([executable, path], out/(name+".log"))
            record["admissions"].append({"artifact": name, "mode": mode, "sha256": sha(path),
                                        "positive_admission": True,
                                        "missing_runtime_import_rejected": True,
                                        "unsafe_state_rejected": True, "corrupt_header_rejected": True,
                                        "stdout": stdout})
            save()
    record["status"] = "passed"
    save()
    print(json.dumps({"status": "passed", "role": role, "quick_ownership": ownership,
                      "selected_runtime_admissions": len(record["admissions"]),
                      "product_selection_qualified": False}), flush=True)


if __name__ == "__main__":
    main()
