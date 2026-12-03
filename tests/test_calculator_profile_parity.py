#!/usr/bin/env python3
"""Host-only shared Calculator input/layout parity; no installed-device claim."""
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
PROFILES = [
    ("watch_s3", 240, 240, 0),
    ("waveshare_amoled", 410, 502, 0),
    ("waveshare_landscape", 502, 410, 0),
    ("x4_paper", 480, 800, 1),
]
STATE = ("text", "value", "accumulator", "repeat_value", "pending", "repeat",
         "editing", "waiting", "error")
def run(argv):
    return subprocess.run(argv, check=True, capture_output=True, text=True, timeout=120).stdout

def main():
    compiler = shlex.split(os.environ.get("CC", "cc"))
    vectors = re.findall(r'example\("([0-9.+*/=\-]+)",\s*"([^"]+)"\)',
                         (ROOT / "tests/calculator_core_failures.c").read_text())
    assert len(vectors) >= 10, "Expected existing arithmetic vectors"
    report = {"scope": "host-only", "hardware_tested": False,
              "boundary": "Real shared Calculator controller/core/layout/paper input; mocked rendering providers, not external System Apps adapter",
              "profiles": [], "vectors": len(vectors),
              "badge": {"status": "unknown",
                        "reason": "Calculator manifest requires portable-riscrte-v1, display.output and input.touch.raw. This checkout supplies no Badge admission/installed-provider receipt; geometry acceptance alone cannot establish ABI support.",
                        "evidence": ["Apps/calculator.json", "scripts/test_calculator_native.py"]}}
    with tempfile.TemporaryDirectory(prefix="calculator-parity-") as directory:
        binary = str(Path(directory) / "parity")
        flags = ["-std=c11", "-O1", "-g", "-Wall", "-Wextra", "-Werror"]
        run(compiler + flags + ["-I" + str(ROOT / "tests/calculator_profile_stubs"),
                               "-I" + str(ROOT / "lib/NativeApps/include"),
                               str(ROOT / "tests/calculator_profile_parity.c"), "-o", binary])
        core = str(Path(directory) / "core")
        run(compiler + flags + [str(ROOT / "tests/calculator_core_failures.c"), "-o", core])
        report["core_regression"] = run([core]).strip()
        baseline = {}
        for name, width, height, paper in PROFILES:
            entry = {"name": name, "geometry": [width, height], "paths": []}
            for mode in ("touch", "buttons"):
                refreshes = 0
                for sequence, expected in vectors:
                    result = json.loads(run([binary, str(width), str(height), str(paper),
                                             str(int(mode == "buttons")), sequence, expected]))
                    assert result["text"] == expected
                    state = {key: result[key] for key in STATE}
                    if sequence not in baseline:
                        baseline[sequence] = state
                    assert state == baseline[sequence], (name, mode, sequence, state)
                    assert result["refreshes"] == len(sequence)
                    assert result["frames"] > 0 and result["draws"] > 0
                    refreshes += result["refreshes"]
                entry["paths"].append({"input": mode, "cases": len(vectors),
                                       "state_preserving_layout_refreshes": refreshes})
            report["profiles"].append(entry)
    paths = ["Apps/calculator.c", "Apps/calculator_nova.inc", "Apps/calculator_native.inc",
             "Apps/calculator_paper.inc", "Apps/calculator_core.h", "Apps/utility_paper.h",
             "Apps/utility_frame.h", "Apps/calculator.json", "tests/calculator_core_failures.c",
             "tests/calculator_profile_parity.c", "tests/test_calculator_profile_parity.py"]
    paths += [str(p.relative_to(ROOT)) for p in sorted((ROOT / "tests/calculator_profile_stubs").glob("*.h"))]
    report["source_sha256"] = {p: hashlib.sha256((ROOT / p).read_bytes()).hexdigest() for p in paths}
    print(json.dumps(report, indent=2, sort_keys=True))
if __name__ == "__main__":
    main()
