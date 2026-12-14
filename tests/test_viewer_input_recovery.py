"""Exact-input custody tests; no replacement products or relaxed admission."""
import ast
import copy
import hashlib
import json
from pathlib import Path
import stat
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
import warnings
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'scripts'))
import recover_viewer_inputs as recovery


def sha(data):
    return hashlib.sha256(data).hexdigest()


class PinnedContract(unittest.TestCase):
    def test_package_inspection_and_recovery_keep_the_original_input_hashes(self):
        lock = json.loads(recovery.DEFAULT_LOCK.read_bytes())
        # Read the literal input contracts without importing the optional ELF
        # tooling used by packaging. Repository-wide contract suites use only
        # the Python standard library.
        for script in ('package_shared_viewer.py', 'inspect_viewer_products.py'):
            tree = ast.parse((recovery.DEFAULT_LOCK.parents[1] / 'scripts' / script).read_text())
            contracts = [ast.literal_eval(node.value) for node in tree.body
                         if isinstance(node, ast.Assign) and any(
                             isinstance(target, ast.Name) and target.id == 'INPUTS'
                             for target in node.targets)]
            self.assertEqual(contracts, [recovery.INPUTS], script)
        self.assertEqual(recovery.INPUTS, {
            name: item['sha256'] for name, item in lock['inputs'].items()})

    def test_recovery_import_needs_no_optional_site_packages(self):
        scripts = recovery.DEFAULT_LOCK.parents[1] / 'scripts'
        subprocess.run([sys.executable, '-S', '-c',
                        'import sys; sys.path.insert(0, ' + repr(str(scripts)) +
                        '); import recover_viewer_inputs'], check=True)


class Recovery(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.archive = self.root / 'retained.zip'
        self.output = self.root / 'restored'
        originals = {name: ('original:' + name).encode() for name in recovery.INPUTS}
        self.hashes = {name: sha(data) for name, data in originals.items()}
        self.patch = patch.object(recovery, 'INPUTS', self.hashes)
        self.patch.start()
        self.addCleanup(self.patch.stop)
        self.lock = copy.deepcopy(json.loads(recovery.DEFAULT_LOCK.read_bytes()))
        self.lock['artifact']['id'] = 1
        self.lock['source_heads'] = {'utilities': self.lock['artifact']['head_sha'], 'System': 'a' * 40}
        self.lock['inputs'] = {name: {'member': 'inputs/' + name,
                                     'bytes': len(data), 'sha256': sha(data)}
                               for name, data in originals.items()}
        self.entries = {'inputs/' + name: data for name, data in originals.items()}
        self.entries.update({'source/' + name + '.head': (revision + '\n').encode()
                             for name, revision in self.lock['source_heads'].items()})
        self.receipt = {'inputs': self.hashes, 'products': {'watch': {}, 'wave': {}, 'x4': {}}}
        self.set_receipt()
        self.entries['products/watch/after/model_viewer.elf'] = b'historical ELF must not be restored'
        self.artifact = {
            'id': 1, 'name': self.lock['artifact']['name'], 'expired': False,
            'url': 'https://api.github.com/repos/' + self.lock['artifact']['repository'] + '/actions/artifacts/1',
            'workflow_run': {'id': self.lock['artifact']['run_id'],
                             'repository_id': self.lock['artifact']['repository_id'],
                             'head_repository_id': self.lock['artifact']['repository_id'],
                             'head_sha': self.lock['artifact']['head_sha'],
                             'head_branch': self.lock['artifact']['head_branch']},
        }
        self.run = {key: self.lock['artifact'][source] for key, source in (
            ('id', 'run_id'), ('workflow_id', 'workflow_id'), ('path', 'workflow_path'),
            ('head_sha', 'head_sha'), ('head_branch', 'head_branch'))}
        self.run.update(status='completed', conclusion='success', repository={
            'id': self.lock['artifact']['repository_id'],
            'full_name': self.lock['artifact']['repository']})
        self.repack()

    def set_receipt(self):
        data = json.dumps(self.receipt, sort_keys=True).encode()
        self.entries['products/receipt.json'] = data
        self.lock['product_receipt_sha256'] = sha(data)

    def repack(self, extra=()):
        with warnings.catch_warnings():
            warnings.simplefilter('ignore', UserWarning)
            with zipfile.ZipFile(self.archive, 'w') as archive:
                for name, data in [*self.entries.items(), *extra]:
                    archive.writestr(name, data)
        data = self.archive.read_bytes()
        self.lock['artifact'].update(bytes=len(data), sha256=sha(data))
        self.artifact.update(size_in_bytes=len(data), digest='sha256:' + sha(data))

    def recover(self):
        return recovery.recover(self.archive, self.output, self.lock, self.artifact, self.run)

    def reject(self, message):
        with self.assertRaisesRegex(ValueError, message):
            self.recover()
        self.assertFalse(self.output.exists())

    def test_restores_only_all_four_originals_and_claims_no_current_qualification(self):
        receipt = self.recover()
        self.assertEqual({p.name: sha(p.read_bytes()) for p in self.output.iterdir()}, self.hashes)
        self.assertFalse(receipt['current_source_qualified'])
        self.assertFalse(receipt['resident_product_qualified'])
        self.assertFalse(receipt['target_instructions_executed'])

    def test_existing_output_is_never_overwritten(self):
        self.output.mkdir()
        sentinel = self.output / 'keep'
        sentinel.write_text('original')
        with self.assertRaisesRegex(ValueError, 'Output already exists'):
            self.recover()
        self.assertEqual(sentinel.read_text(), 'original')

    def test_dangling_output_symlink_is_rejected(self):
        self.output.symlink_to(self.root / 'missing')
        self.reject('Output already exists')
        self.assertTrue(self.output.is_symlink())

    def test_archive_bytes_must_match_the_recorded_digest(self):
        data = bytearray(self.archive.read_bytes())
        data[-1] ^= 1
        self.archive.write_bytes(data)
        self.reject('archive bytes differ')

    def test_expired_artifact_is_rejected(self):
        self.artifact['expired'] = True
        self.reject('metadata differs or is expired')

    def test_boolean_id_does_not_alias_integer_id(self):
        self.artifact['id'] = True
        self.reject('metadata differs or is expired')

    def test_other_artifact_id_is_rejected(self):
        self.artifact['id'] += 1
        self.reject('metadata differs or is expired')

    def test_foreign_head_repository_is_rejected(self):
        self.artifact['workflow_run']['head_repository_id'] += 1
        self.reject('owning run differs')

    def test_different_or_unsuccessful_run_is_rejected(self):
        for key, value in (('head_sha', 'b' * 40), ('path', '.github/workflows/other.yml'),
                           ('status', 'in_progress'), ('conclusion', 'failure')):
            with self.subTest(key=key):
                saved = self.run[key]
                self.run[key] = value
                self.reject('workflow differs or did not succeed')
                self.run[key] = saved

    def test_lock_cannot_replace_the_packager_original_hashes(self):
        self.lock['inputs']['watch.zip']['sha256'] = 'f' * 64
        self.reject('Original input contract differs')

    def test_missing_original_publishes_no_partial_directory(self):
        del self.entries['inputs/x4-sd.zip']
        self.repack()
        self.reject('input missing or size differs')

    def test_changed_original_is_rejected_even_if_archive_identity_is_rebound(self):
        data = self.entries['inputs/watch.zip']
        self.entries['inputs/watch.zip'] = bytes([data[0] ^ 1]) + data[1:]
        self.repack()
        self.reject('Original input bytes differ')

    def test_duplicate_path_is_rejected(self):
        self.repack([('inputs/watch.zip', self.entries['inputs/watch.zip'])])
        self.reject('Duplicate ZIP path')

    def test_unsafe_paths_are_rejected_before_publication(self):
        for name in ('../escape', '/absolute', 'inputs/./watch.zip', 'inputs//watch.zip', 'a\\b'):
            with self.subTest(name=name):
                self.repack([(name, b'bad')])
                self.reject('Unsafe ZIP path')

    def test_symlink_archive_member_is_rejected(self):
        info = zipfile.ZipInfo('link')
        info.create_system = 3
        info.external_attr = (stat.S_IFLNK | 0o777) << 16
        self.repack([(info, b'inputs/watch.zip')])
        self.reject('Unsupported ZIP member')

    def test_file_directory_collision_is_rejected(self):
        self.repack([('inputs', b'file')])
        self.reject('file/directory collision')

    def test_source_head_must_match_its_receipt(self):
        self.entries['source/utilities.head'] = b'b' * 40 + b'\n'
        self.repack()
        self.reject('source head differs')

    def test_product_receipt_bytes_cannot_drift(self):
        self.entries['products/receipt.json'] += b'\n'
        self.repack()
        self.reject('product receipt bytes differ')

    def test_receipt_must_bind_exact_input_hashes(self):
        self.receipt['inputs'] = {**self.hashes, 'watch.zip': 'e' * 64}
        self.set_receipt()
        self.repack()
        self.reject('receipt input lineage differs')

    def test_receipt_must_include_all_three_product_lanes(self):
        del self.receipt['products']['wave']
        self.set_receipt()
        self.repack()
        self.reject('receipt input lineage differs')


if __name__ == '__main__':
    unittest.main()
