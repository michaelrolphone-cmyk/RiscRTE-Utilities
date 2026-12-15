#!/usr/bin/env python3
"""Recover Calculator parity through the shared app and real scene providers.

Physical display/input and the Runtime/resident boundary are doubles. The
separate test_calculator_runtime.py suite qualifies actual Runtime ELF loading.
No application profile define or legacy native Calculator adapter is compiled.
"""
import argparse
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import re
import shlex
import signal
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from lifecycle_dependencies import Closure  # noqa: E402

RECOVERED_COMMIT = "042be24c273f6c2b085016c6e184d2975f89e34a"
PROFILES = (
    ("watch_s3", 240, 240, 0),
    ("waveshare_amoled", 410, 502, 0),
    ("waveshare_landscape", 502, 410, 0),
    ("x4_paper", 480, 800, 1),
)
STATE = ("text", "value", "accumulator", "repeat_value", "pending", "repeat",
         "editing", "waiting", "error")
# Exact PR #127 cohort, independent of future additions to the core suite.
# A changed extraction regex must not silently remove recovered coverage.
RECOVERED_VECTORS = (
    ("0.1+0.2=", "0.3"), ("2+3==", "8"), ("2+3*4=", "20"),
    ("12+-3=", "9"), ("2+=", "4"), ("1/3=", "0.333333"),
    ("2/3=", "0.666667"), ("0.000001/2=", "0.000001"),
    ("0.000001*0.5=", "0.000001"), ("0.000001*0.49=", "0"),
    ("999999999.999999*1=", "999999999.999999"),
    ("999999999.999999/1=", "999999999.999999"),
    ("2+3=7", "7"), ("0000000007..1234567", "7.123456"),
    ("1/0=9", "9"), ("9*9===", "6561"),
)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def source_identity(path):
    """Archives still have closure hashes when Git metadata is unavailable."""
    result = subprocess.run(["git", "-C", str(path), "rev-parse", "HEAD"],
                            text=True, capture_output=True)
    status = subprocess.run(["git", "-C", str(path), "status", "--porcelain"],
                            text=True, capture_output=True)
    return {"commit": result.stdout.strip() if result.returncode == 0 else None,
            "worktree_dirty": bool(status.stdout) if status.returncode == 0 else None}


def vectors():
    source = (ROOT / "tests/calculator_core_failures.c").read_text()
    found = re.findall(r'example\("([^"\n]+)",\s*"([^"\n]+)"\)', source)
    assert len(found) == len(set(sequence for sequence, _ in found)), "Duplicate core vector"
    assert all(set(sequence) <= set("0123456789.+-*/=SBC") for sequence, _ in found)
    for pair in RECOVERED_VECTORS:
        assert pair in found, ("Recovered core vector removed or changed", pair)
    assert len(RECOVERED_VECTORS) == 16
    assert sum(len(sequence) for sequence, _ in RECOVERED_VECTORS) == 147
    return {"recovered": RECOVERED_VECTORS,
            "additional_core_sequences": tuple(pair for pair in found if pair not in RECOVERED_VECTORS)}


def execute(command, env, log, *, expect_assertion=False):
    result = subprocess.run(list(map(str, command)), env=env, capture_output=True,
                            text=True, timeout=120)
    log.write_text(result.stdout + result.stderr)
    if expect_assertion:
        # Timeout, loader failure or sanitizer crash is not a detected regression.
        assert result.returncode == -signal.SIGABRT, (command, result.returncode, result.stderr)
        assert "assert" in result.stderr.lower(), result.stderr
    elif result.returncode:
        sys.stderr.write(result.stdout + result.stderr)
        result.check_returncode()
    return result


def run(runtime, system, output, sanitize=False):
    output.mkdir(parents=True, exist_ok=False)
    logs = output / "logs"
    logs.mkdir()
    spec = importlib.util.spec_from_file_location("calculator_scene_sdk", system / "scripts/scene_sdk.py")
    sdk = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(sdk)
    include = sdk.stage_sdk(runtime, system, output / "sdk")
    compiler = shlex.split(os.environ.get("CC", "cc"))
    flags = ["-std=c11", "-O1", "-g", "-Wall", "-Wextra", "-Werror"]
    if sanitize:
        flags += ["-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-fno-omit-frame-pointer"]
    flags += ["-I" + str(include), "-I" + str(system / "Services"), "-I" + str(ROOT / "Apps")]
    env = dict(os.environ)
    env.setdefault("ASAN_OPTIONS", "detect_leaks=0")
    closure = Closure([("Utilities", ROOT), ("Runtime", runtime), ("System", system),
                       ("generated-sdk", output / "sdk"), ("negative-control", output / "mutants")],
                      output / "dependencies.json")
    commands = []

    def build(name, sources, extra=()):
        destination = output / name
        command = [*compiler, *flags, *extra, *map(str, sources), "-o", str(destination)]
        closure.record(command)
        execute(command, env, logs / (name + ".build.log"))
        commands.append(command)
        return destination

    profile = system / "Services/scene_profile/profile.c"
    color = build("color-profile.o", [profile], ["-c", "-Dt5_driver_get=calculator_color_profile_get"])
    paper = build("paper-profile.o", [profile],
                  ["-c", "-DSCENE_PROFILE_PAPER=1", "-Dt5_driver_get=calculator_paper_profile_get"])
    host = build("scene-host.o", [ROOT / "test/shared_calculator/profile_parity/scene_host.c"], ["-c"])
    sources = [ROOT / "tests/calculator_profile_parity.c", host, color, paper]
    binary = build("parity", sources)
    core = build("core", [ROOT / "tests/calculator_core_failures.c"])
    core_result = execute([core], env, logs / "core.log")
    assert "60,000 arithmetic + 30,000 divider oracle cases" in core_result.stdout

    cohorts = vectors()
    report = {
        "schema": 2, "scope": "host-only", "sanitize": sanitize,
        "hardware_tested": False, "installed_device_tested": False,
        "recovered_from": {"pull_request": 127, "commit": RECOVERED_COMMIT},
        "boundary": "Production shared Calculator, scene host, keypad layout, raster, hit testing and navigation; physical display/input and Runtime/resident APIs are deterministic doubles",
        "refresh_semantics": "One check per calculation key: settled production resident policy handoff changes geometry, reopens the same document/navigation, then a second handoff restores geometry; both rendered phases preserve all Calculator state and focus",
        "input_semantics": "Both physical input capability fixtures run on every geometry; this does not assert that every board exposes both input devices",
        "core_regression": {"output": core_result.stdout.strip(), "arithmetic_oracle_cases": 60000,
                            "random_divider_oracle_cases": 30000, "divider_edge_pairs": 121},
        "sources": {"Utilities": source_identity(ROOT), "Runtime": source_identity(runtime),
                    "System": source_identity(system)},
        "profiles": [], "cohorts": {}, "negative_controls": [],
        "badge": {"status": "unknown", "evidence": ["Apps/calculator_scene.json"],
                  "reason": "The current shared Calculator requests optional ui.scene. No Badge installed-provider or product admission receipt is supplied; a geometry test cannot establish ABI/provider admission."},
        "remaining_qualification": ["Installed product/provider admission", "Physical touch/button timing and display refresh", "Physical device orientation and resident controls", "Badge ABI/provider admission"],
    }
    baseline = {}
    totals = {name: {"vectors": len(pairs), "cases": 0, "state_preserving_layout_refreshes": 0}
              for name, pairs in cohorts.items()}
    for name, width, height, paper_mode in PROFILES:
        entry = {"name": name, "geometry": [width, height],
                 "modality": "paper-mono1" if paper_mode else "compact-rgb565", "paths": []}
        for mode in ("touch", "buttons"):
            path = {"input": mode, "cohorts": {}}
            for cohort, pairs in cohorts.items():
                cases = []
                for index, (sequence, expected) in enumerate(pairs):
                    result = execute([binary, width, height, paper_mode, int(mode == "buttons"), sequence, expected],
                                     env, logs / f"{name}-{mode}-{cohort}-{index:02}.log")
                    value = json.loads(result.stdout)
                    assert value["text"] == expected, (name, mode, sequence, value)
                    observed = {key: value[key] for key in STATE}
                    baseline.setdefault(sequence, observed)
                    assert observed == baseline[sequence], (name, mode, sequence, observed)
                    assert value["refreshes"] == len(sequence), (name, mode, sequence, value)
                    assert value["frames"] > 0 and value["draws"] > 0
                    cases.append({"sequence": sequence, "expected": expected, **value})
                    totals[cohort]["cases"] += 1
                    totals[cohort]["state_preserving_layout_refreshes"] += value["refreshes"]
                path["cohorts"][cohort] = {"cases": len(cases),
                    "state_preserving_layout_refreshes": sum(case["refreshes"] for case in cases), "results": cases}
            entry["paths"].append(path)
        report["profiles"].append(entry)
        print(f"{name}: touch/buttons recovered and additional core sequences passed", flush=True)
    assert totals["recovered"] == {"vectors": 16, "cases": 128, "state_preserving_layout_refreshes": 1176}
    report["cohorts"] = totals
    deferred_focus = sum(case["deferred_focus_renders"]
                         for profile in report["profiles"] for path in profile["paths"]
                         for cohort in path["cohorts"].values() for case in cohort["results"])
    report["provider_observations"] = {
        "immediate_focus_redraw": {
            "status": "observed_gap" if deferred_focus else "not_observed",
            "deferred_focus_renders": deferred_focus,
            "description": "Before the tested refresh, an action that leaves the visible document unchanged can move logical focus without repainting its highlight. Both new renders in every change/restore cycle must have correct focus.",
            "boundary": "Existing selected System provider; not repaired or classified as device qualification by this Utilities test port",
        }
    }

    # Temporary test inputs: neither mutation changes the repository or shipped app.
    mutations = (
        ("wrong-key-dispatch", "calc_key(&state,keys[e->action-1]);", "calc_key(&state,'0');"),
        ("reset-on-handoff", "last_event=0;return configure();", "calc_reset(&state);last_event=0;return configure();"),
    )
    original = (ROOT / "Apps/calculator_scene.c").read_text()
    (output / "mutants").mkdir()
    for name, before, after in mutations:
        assert original.count(before) == 1, ("Mutation target changed; review failure control", name)
        changed = output / "mutants" / (name + ".c")
        changed.write_text(original.replace(before, after))
        mutant = build(name, sources, [f'-DCALCULATOR_SCENE_SOURCE="{changed}"'])
        result = execute([mutant, 240, 240, 0, 0, "7+2=", "9"], env,
                         logs / (name + ".log"), expect_assertion=True)
        report["negative_controls"].append({"name": name, "detected": True,
             "returncode": result.returncode, "source_sha256": digest(changed),
             "scope": "temporary production-controller mutation; repository untouched"})
    report["commands"] = commands
    report["binaries_sha256"] = {p.name: digest(p) for p in (binary, core, host, color, paper)}
    report["source_sha256"] = {str(p.relative_to(ROOT)): digest(p) for p in (
        ROOT / "Apps/calculator_scene.c", ROOT / "Apps/calculator_core.h", ROOT / "Apps/calculator_scene.json",
        ROOT / "tests/calculator_core_failures.c", ROOT / "tests/calculator_profile_parity.c",
        ROOT / "tests/test_calculator_profile_parity.py", ROOT / "test/shared_calculator/profile_parity/scene_host.c",
        ROOT / "test/shared_calculator/profile_parity/scene_witness.h")}
    report["dependency_receipt"] = {"file": "dependencies.json", "sha256": digest(output / "dependencies.json")}
    (output / "results.json").write_text(json.dumps(report, indent=2, sort_keys=True) + "\n")
    print(json.dumps({"cohorts": totals, "negative_controls": len(report["negative_controls"]),
                      "provider_observations": report["provider_observations"],
                      "sanitize": sanitize, "report": str(output / "results.json")}, indent=2))
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for argument in ("runtime", "system-apps", "output"):
        parser.add_argument("--" + argument, type=Path, required=True)
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    run(args.runtime.resolve(), args.system_apps.resolve(), args.output.resolve(), args.sanitize)
