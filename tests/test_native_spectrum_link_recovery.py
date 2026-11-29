"""Check selective recovery with real subprocesses, without a target toolchain."""
import json
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'scripts'))
from build_native_spectrum_qualification import retained_link


class LinkRecovery(unittest.TestCase):
    def exercise(self, mode, retry, expected, succeeds=False):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            elf = folder/'test.elf'
            elf.write_bytes(b'initial probe')
            fake = """
from pathlib import Path
import sys
out = Path(sys.argv[1])
assert not out.exists()
counter = out.with_suffix('.count')
count = int(counter.read_text()) + 1 if counter.exists() else 1
counter.write_text(str(count))
mode = sys.argv[2]
if mode == 'normal-error':
    print('ld: undefined reference')
    sys.exit(1)
if mode == 'always-abort' or (mode == 'recover' and count == 1):
    # A partial file must not survive to the next attempt.
    out.write_bytes(b'partial')
    print('collect2: fatal error: ld terminated with signal 6 [Aborted], core dumped')
    print('compilation terminated.')
    print('double free or corruption (out)')
    sys.exit(1)
out.write_bytes(b'new')
"""
            command = [sys.executable, '-c', fake, str(elf), mode]
            if succeeds:
                retained_link(command, folder, elf, retry)
                self.assertEqual(elf.read_bytes(), b'new')
            else:
                with self.assertRaises(RuntimeError):
                    retained_link(command, folder, elf, retry)
            receipt = json.loads((folder/'link-attempts.json').read_text())
            self.assertEqual(receipt['command'], command)
            self.assertEqual([a['legacy_linker_abort'] for a in receipt['attempts']], expected)
            for index, attempt in enumerate(receipt['attempts'], 1):
                self.assertEqual(attempt['attempt'], index)
                self.assertTrue((folder/attempt['log']).is_file())

    def test_exact_failure_can_recover_with_fresh_output(self):
        self.exercise('recover', True, [True, False], succeeds=True)

    def test_exact_failure_is_bounded(self):
        self.exercise('always-abort', True, [True, True, True])

    def test_ordinary_link_error_is_never_replayed(self):
        self.exercise('normal-error', True, [False])

    def test_default_does_not_replay(self):
        self.exercise('recover', False, [True])
