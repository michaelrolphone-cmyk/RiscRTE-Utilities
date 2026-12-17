#!/usr/bin/env python3
"""CLI/composition regressions. Real rendering requires the documented dependencies."""
import contextlib
import io
import os
import shutil
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
import test_ble_paper_renderer as paper


class PaperCommandTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.system = self.root / 'System'
        self.drivers = self.root / 'RiscRTE-Drivers'
        # These are validation stubs only, not claimed as rendering dependencies.
        for label, root in [('System-Apps', self.system), ('Drivers', self.drivers)]:
            for name in paper.REQUIRED[label]:
                path = root / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.touch()
        self.summary = self.root / 'summary.json'
        self.summary.write_text('old success')
        p = patch.object(paper, 'SUMMARY', self.summary)
        p.start()
        self.addCleanup(p.stop)

    def invoke(self, *extra):
        with contextlib.redirect_stderr(io.StringIO()):
            return paper.main(['--system-apps', str(self.system), *extra])

    def test_composes_real_paper_path_with_sibling_drivers(self):
        with patch.dict(os.environ, {}, clear=True), \
             patch.object(paper, 'shared_renderer', return_value=['case']) as run, \
             patch.object(paper, 'write_receipt') as receipt:
            self.assertEqual(self.invoke(), 0)
            run.assert_called_once_with(self.system, self.drivers, paper=True)
            receipt.assert_called_once_with(self.system, self.drivers, ['case'])

    def test_explicit_drivers_override_environment(self):
        with patch.dict(os.environ, {'DRIVERS': '/missing'}), \
             patch.object(paper, 'shared_renderer', return_value=['case']) as run, \
             patch.object(paper, 'write_receipt'):
            self.assertEqual(self.invoke('--drivers', str(self.drivers)), 0)
            self.assertEqual(run.call_args.args[1], self.drivers)

    def test_environment_drivers(self):
        with patch.dict(os.environ, {'DRIVERS': str(self.drivers)}), \
             patch.object(paper, 'shared_renderer', return_value=['case']), \
             patch.object(paper, 'write_receipt'):
            self.assertEqual(self.invoke(), 0)

    def test_invalid_dependency_fails_before_rendering(self):
        with patch.object(paper, 'shared_renderer') as run:
            self.assertEqual(self.invoke('--drivers', str(self.root / 'missing')), 1)
            run.assert_not_called()
            self.assertFalse(self.summary.exists())

    def test_failed_child_is_failure_negative_control(self):
        # Produce a real failing child and feed its error through the CLI boundary.
        with self.assertRaises(subprocess.CalledProcessError) as caught:
            subprocess.run([sys.executable, '-c', 'raise SystemExit(17)'], check=True)
        with patch.object(paper, 'shared_renderer', side_effect=caught.exception), \
             patch.object(paper, 'write_receipt') as receipt:
            self.assertEqual(self.invoke('--drivers', str(self.drivers)), 1)
            receipt.assert_not_called()
            self.assertFalse(self.summary.exists())

    def test_frame_assertion_is_failure(self):
        with patch.object(paper, 'shared_renderer', side_effect=AssertionError('bad frame')):
            self.assertEqual(self.invoke('--drivers', str(self.drivers)), 1)
            self.assertFalse(self.summary.exists())

    def test_no_frames_cannot_produce_receipt(self):
        with self.assertRaisesRegex(ValueError, 'no frame evidence'):
            paper.write_receipt(self.system, self.drivers, [])

    def test_actual_cli_reports_missing_checkout_nonzero(self):
        scripts = self.root / 'scripts'
        scripts.mkdir()
        for name in ['test_ble_paper_renderer.py', 'test_ble_shared_renderer.py', 'ble_test_support.py']:
            shutil.copyfile(ROOT / 'scripts' / name, scripts / name)
        result = subprocess.run([sys.executable, str(scripts / 'test_ble_paper_renderer.py'),
                                 '--system-apps', str(self.root / 'missing')],
                                capture_output=True, text=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('System-Apps checkout', result.stderr)
        self.assertNotIn('Traceback', result.stderr)

    def test_help_documents_supported_dependency_inputs(self):
        result = subprocess.run([sys.executable, str(ROOT / 'scripts/test_ble_paper_renderer.py'),
                                 '--help'], capture_output=True, text=True, check=True)
        self.assertIn('--drivers', result.stdout)
        self.assertIn('DRIVERS', result.stdout)


if __name__ == '__main__':
    unittest.main()
