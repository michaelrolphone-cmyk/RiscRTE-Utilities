#!/usr/bin/env python3
"""Check the documented cleanup command and its bounded production-code regression."""
from pathlib import Path
import json
import re
import shlex
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
DOC = ROOT / "docs/shared-text-input-x4-ble.md"


def cleanup_command(document):
    matches = re.findall(r"<!-- cleanup-command -->\s*```sh\n([^\n]+)\n```", document)
    if len(matches) != 1:
        raise ValueError("expected exactly one cleanup command")
    return shlex.split(matches[0])


def validate_command(root, command):
    if len(command) < 2 or command[0] not in ("python", "python3"):
        raise ValueError("expected Python interpreter followed by script path")
    script = (root / command[1]).resolve()
    if not script.is_relative_to(root.resolve()) or not script.is_file():
        raise ValueError("missing checkout-local cleanup script: " + command[1])
    result = subprocess.run([sys.executable, str(script), *command[2:], "--check-only"],
                            cwd=root, capture_output=True, text=True, timeout=15)
    if result.returncode != 0:
        raise ValueError(result.stderr or result.stdout or "entry point failed")
    return script


class QualificationDocsTests(unittest.TestCase):
    def test_documented_command(self):
        command = cleanup_command(DOC.read_text())
        self.assertEqual(validate_command(ROOT, command),
                         ROOT / "scripts/test_ble_cleanup_retry.py")
        self.assertIn("--output", command)

    def test_original_missing_script_rejected(self):
        # The old text's surrounding qualification claims must not bypass absence.
        old = 'python scripts/test_ble_cleanup_retry.py --system-apps "$SYSTEM" --drivers "$DRIVERS" --output build/ble-cleanup'
        with tempfile.TemporaryDirectory() as directory:
            with self.assertRaisesRegex(ValueError, "missing checkout-local"):
                validate_command(Path(directory), shlex.split(old))

    def test_unknown_and_missing_arguments_rejected(self):
        command = cleanup_command(DOC.read_text())
        with self.assertRaises(ValueError):
            validate_command(ROOT, command + ["--unknown-cleanup-option"])
        with self.assertRaises(ValueError):
            validate_command(ROOT, command[:2])
        # The historical dependency flags do not belong to the new bounded runner.
        with self.assertRaises(ValueError):
            validate_command(ROOT, command + ["--system-apps", "missing"])

    def test_syntax_error_and_nonzero_exit_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            script = root / "cleanup.py"
            for source in ("this is invalid python!", "raise SystemExit(7)"):
                script.write_text(source)
                with self.assertRaises(ValueError):
                    validate_command(root, ["python3", "cleanup.py"])

    def test_path_and_marker_fail_closed(self):
        with self.assertRaises(ValueError):
            cleanup_command("Historical qualification completed; 112 cases; external checkout.")
        with tempfile.TemporaryDirectory() as directory:
            with self.assertRaises(ValueError):
                validate_command(Path(directory), ["python3", "../cleanup.py"])

    def test_current_cleanup_runs(self):
        command = cleanup_command(DOC.read_text())
        with tempfile.TemporaryDirectory() as directory:
            # Execute exactly the documented flags, changing only the output location.
            args = command[2:]
            args[args.index("--output") + 1] = directory
            proc = subprocess.run([sys.executable, str(ROOT / command[1]), *args],
                                  cwd=directory, capture_output=True, text=True, timeout=90)
            self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)
            receipt = json.loads((Path(directory) / "results.json").read_text())
            self.assertEqual(receipt["cases_passed"], 11)
            self.assertFalse(receipt["physical_qualification"])
            self.assertFalse(receipt["full_app_qualification"])

    def test_cleanup_retry_regression_is_detected(self):
        source = (ROOT / "Apps/ble_scanner.c").read_text()
        original = "while(!host->close(host->context,token))"
        self.assertEqual(source.count(original), 1)
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            mutant = root / "ble_scanner.c"
            (root / "out").mkdir()
            (root / "out/results.json").write_text('{"cases_passed": 11}')
            # A refused close must be retried, never treated as successful after one wait.
            mutant.write_text(source.replace(original, "if(!host->close(host->context,token))"))
            proc = subprocess.run([sys.executable, str(ROOT / "scripts/test_ble_cleanup_retry.py"),
                                   "--output", str(root / "out"), "--app-source", str(mutant)],
                                  capture_output=True, text=True, timeout=90)
            self.assertNotEqual(proc.returncode, 0)
            self.assertFalse((root / "out/results.json").exists())

    def test_historical_coverage_is_separate(self):
        doc = DOC.read_text()
        self.assertIn("## Recorded historical qualification", doc)
        current, historical = doc.split("## Recorded historical qualification", 1)
        self.assertIn("11 function-level cases", current)
        self.assertIn("does not reproduce the historical 112", current)
        self.assertIn("112 scanner cleanup/retry/fault regressions", historical)
        self.assertIn("No target compiler, PlatformIO build", historical)


if __name__ == "__main__":
    unittest.main()
